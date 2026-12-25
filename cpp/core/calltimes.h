// Where the title's threads spend their time inside the layer
// (VICIOUS_CALL_TIMES=1, off by default): a few lines every five seconds. Per
// frame: how long each thread was inside our calls, how much of that it was
// waiting (for the card, a lock found held, a frame event, a sleep), its five
// heaviest groups of calls, and its whole processor time beside it. With the
// game tick timed at the tick hook, the update thread's part of it inside the
// layer: what is left of the tick is the game's own work (or its waits on its
// other threads).
//
// Also the title's blocking waits (WaitForSingleObject(Ex),
// WaitForMultipleObjects) by object, for the thread that runs the game tick
// and the two other title threads that waited longest: how long a frame on
// each of their objects, and who set each object last (the title's SetEvent
// or ReleaseSemaphore on which thread, or the layer setting a title fence's
// completion event). And the process's busiest threads by processor time,
// whether they call the layer or not.
//
// Calls are timed where the title comes in: its command lists', queues',
// fences' and device's methods (`Timed` in their tables), the frame-event
// wait, Reflex's sleep before the tick, the title's Sleep, XMem, the audio
// coprocessor's calls and the file calls. Waits are marked (`Waiting`) where
// the code knows it blocks. A call inside another counts in the outer one
// only; a wait outside a call counts nowhere.
//
// Off: one relaxed load a hook. On: two clock reads a call into this thread's
// own slot (only the thread writes it, no lock); a thread of ours reads the
// slots every five seconds.
#pragma once

#include <atomic>
#include <cstdint>

namespace vicious::core::calltimes {

// A group of the title's calls into the layer (the lines' names in
// calltimes.cpp).
enum class Group : uint32_t {
    Record,      // a command list's state, draws and dispatches
    ListOther,   // a command list's barriers, copies, clears, queries, reset, close
    Execute,     // a queue's ExecuteCommandLists
    QueueSignal, // a queue's Signal
    QueueWait,   // a queue's Wait
    Present,     // the present
    FrameWait,   // the device's wait for a frame event
    Fence,       // a fence's SetEventOnCompletion and Signal
    Views,       // views, samplers and descriptor copies made by the device
    Resources,   // resources and heaps made by the device, and Map
    Pipelines,   // pipelines made by the device
    ReflexSleep, // Reflex's sleep before the game tick
    Sleep,       // the title's Sleep
    GuardFault,  // our handler of the title's write to a guarded block
    Memory,      // XMem's allocations, frees and mappings
    Audio,       // the audio coprocessor's and the DSP's calls
    Files,       // file calls (opens and reads)
    Count,
};

// 0: not looked at yet; 1: off; 2: on.
extern std::atomic<uint8_t> STATE;
bool look();

inline bool on() {
    const uint8_t s = STATE.load(std::memory_order_relaxed);
    return s == 0 ? look() : s == 2;
}

bool opened(Group group);
void closed();
bool wait_began();
void wait_ended();

// The title's call of `group` on this thread: timed until it goes.
class Call {
public:
    explicit Call(Group group) : on_(on() && opened(group)) {}
    ~Call() {
        if (on_) closed();
    }
    Call(const Call&) = delete;
    Call& operator=(const Call&) = delete;

private:
    bool on_;
};

// This thread blocks until it goes: counted as waiting in the call it is in.
class Waiting {
public:
    Waiting() : on_(on() && wait_began()) {}
    ~Waiting() {
        if (on_) wait_ended();
    }
    Waiting(const Waiting&) = delete;
    Waiting& operator=(const Waiting&) = delete;

private:
    bool on_;
};

// The update thread begins (true) or ends a game tick (the tick hook).
void tick(bool begin);

// The title's blocking wait on `object` (a handle; of several, the one that
// ended the wait, else the first) that lasted `ns`: counted for this thread
// by object (the wait lines).
void waited_on(uintptr_t object, uint64_t ns);

// Who set an object last, for the wait lines: the title's SetEvent or
// ReleaseSemaphore, or the layer setting the event the title gave a fence's
// SetEventOnCompletion (FenceAsked marks such an event when it is given).
enum class Signal : uint8_t { TitleSet = 1, TitleRelease = 2, FenceAsked = 3, FenceSet = 4 };
void signalled(uintptr_t object, Signal how);
// The title presents a frame: counted, and the lines' thread started once.
void frame();

// A method of the title's tables timed as `G` (`timed<&f, Group::X>`).
template <auto F, Group G>
struct Timed;
template <typename R, typename... A, R (*F)(A...), Group G>
struct Timed<F, G> {
    static R call(A... a) {
        Call c(G);
        return F(a...);
    }
};
template <auto F, Group G>
inline constexpr auto timed = &Timed<F, G>::call;
// For a table made as the run starts: with the timing off, `F` itself.
template <auto F, Group G>
auto method() {
    return on() ? timed<F, G> : F;
}

}  // namespace vicious::core::calltimes
