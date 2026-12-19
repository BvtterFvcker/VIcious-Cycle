// `VICIOUS_HOST_STALL=report` (hoststall.cpp): the layer's host calls that
// make or destroy kernel objects, timed one by one (report only; off by
// default, then one cached load per hook). For the C++ callers: the switch,
// the thread roles, the kinds and a timed call; the other callers use the
// C exports (bridge/gpustall.h, gpumirror.h,
// gpumem.h) under the same numbers.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>

namespace vicious::gpu::commands {

// What a timed call does (the numbers every caller uses).
enum class Kind : uint8_t {
    // Host::shared_buffer: a committed buffer in the PC's memory.
    SharedCreate = 0,
    // Its map.
    SharedMap = 1,
    // Host::card_mapped_buffer_as: committed in the card's memory, mapped.
    CardMapped = 2,
    // Host::uav_buffer: committed in the card's memory.
    CardBuffer = 3,
    // Host::uav_buffer_in_heap: a heap of its own in the card's memory.
    CardHeap = 4,
    // Host::uav_buffer_from: a buffer placed in such a heap.
    CardPlaced = 5,
    // Host::upload_buffer: upload memory (a first upload's, a list's).
    Upload = 6,
    // The memory module's heaps: a heap of placed buffers (128 MiB).
    PiecesHeap = 7,
    // ... and a buffer placed in one.
    PiecesPlaced = 8,
    // The reaper: one release of a slice.
    ReaperRelease = 9,
    // retire / retire_reaped / bury: what is dropped where it is, as one batch.
    InlineDrop = 10,
    // The mirror's copy made and not stored, dropped.
    CopyLost = 11,
    // The copy slabs: a standing heap and its pieces (off the frame).
    SlabHeap = 12,
};
constexpr size_t HOSTSTALL_KINDS = 13;

// Thread classes: a role a thread says it has (hoststall_set_role), or what
// a frame-path hook saw it do.
constexpr uint8_t C_RECORDING = 0;
constexpr uint8_t C_RENDER = 1;
constexpr uint8_t C_SUBMIT = 2;
constexpr uint8_t C_REAPER = 3;
constexpr uint8_t C_SLAB_WORKER = 4;
constexpr uint8_t C_OTHER_TITLE = 5;
constexpr uint8_t C_OTHER = 6;
constexpr uint8_t C_AHEAD_WORKER = 7;
constexpr size_t HOSTSTALL_CLASSES = 8;

// Whether the report is on (VICIOUS_HOST_STALL=report, or 1); read once.
bool hoststall_on();
// The calling thread is the reaper, the slab worker or the buffer-ahead
// worker (C_*).
void hoststall_set_role(uint8_t role);
// The reaper: a slice of releases begins (the page-fault count its releases
// are read against).
void hoststall_reaper_slice();
// A copy made and dropped by the mirror (counted whether or not the drop is
// timed).
void hoststall_copy_lost();
// A frame-path hook: the calling thread records (0), renders (1), submits
// (2) or is the layer's (6). First word wins.
void hoststall_seen(uint8_t cls);
// Whether the calling thread records, renders or submits the title's frames.
bool hoststall_frame_thread();
// Whether the calling thread is the buffer-ahead worker.
bool hoststall_ahead_worker();

// A timed call: recorded when it ends (destroyed); empty with the switch
// off. Movable, not copyable.
class HostStallTimed {
public:
    HostStallTimed() = default;
    HostStallTimed(HostStallTimed&& other) noexcept { *this = static_cast<HostStallTimed&&>(other); }
    HostStallTimed& operator=(HostStallTimed&& other) noexcept {
        if (this != &other) {
            end();
            kind_ = other.kind_;
            size_ = other.size_;
            began_ = other.began_;
            cycles_ = other.cycles_;
            faults_ = other.faults_;
            has_faults_ = other.has_faults_;
            others_make_ = other.others_make_;
            others_release_ = other.others_release_;
            done_at_ = other.done_at_;
            live_ = other.live_;
            other.live_ = false;
        }
        return *this;
    }
    HostStallTimed(const HostStallTimed&) = delete;
    HostStallTimed& operator=(const HostStallTimed&) = delete;
    ~HostStallTimed() { end(); }

    explicit operator bool() const { return live_; }

    // Records the call now (once); the destructor does it otherwise.
    void end();

private:
    friend HostStallTimed hoststall_begin(Kind kind, uint64_t size);

    Kind kind_ = Kind::SharedCreate;
    uint64_t size_ = 0;
    std::chrono::steady_clock::time_point began_{};
    uint64_t cycles_ = 0;
    uint64_t faults_ = 0;
    bool has_faults_ = false;
    uint32_t others_make_ = 0;
    uint32_t others_release_ = 0;
    uint64_t done_at_ = 0;
    bool live_ = false;
};

// Begins timing a call of `kind` on `size` bytes; empty with the switch off
// (one cached load).
HostStallTimed hoststall_begin(Kind kind, uint64_t size);

}  // namespace vicious::gpu::commands
