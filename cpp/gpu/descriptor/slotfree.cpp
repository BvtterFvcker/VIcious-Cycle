// The title's view slots go back to its pool only when no list in flight
// can name them, and their host slots keep what they showed until then.
//
// The title gives a view slot back with `desc_view_pool_free`, a lock-free
// push onto a list that is last in, first out, with no frame count and no
// fence: the slot freed last is the next one handed out.
// Two of its paths free a slot
// while frames in flight still pick it by the index in their data (a
// material's parameter change, the mip record's release): lists recorded
// before the free, and for the mip record's release lists of the frame
// being recorded at the free, recorded after it, carry the index (the same
// section). On the console that shows nothing: at most one frame is in
// flight, and a slot handed out again names nothing until its texture's
// reads are complete, then complete memory. Here the slot's next view is of
// a host texture whose bytes are copied in at the next submission, and a
// list sent before reads the texture's piece of the heap as it was left.
//
// So the push waits: `slotfree_defer` (from the detour of
// `desc_view_pool_free`, on the title's thread) queues the slot, and it is
// pushed (`slotfree_send`, and at each later free) when FRAMES frames have
// begun since and every submission started by then has finished. The frames
// counted are the title's submit thread's (the frame count: the frame-begin
// items it has processed), not its render thread's, and a frame's lists are
// all submitted once the submit thread begins the next frame. While the
// render thread records frame M, the last frame whose lists can name the
// slot is M, and the count is M-2 at least: the render thread waits for the
// present before the last, no more.
// Once it has recorded M, that last frame is M+1, which the update thread
// builds then and whose draw data may name the slot, and the count is M-1
// at least. Either way the count rises by three before every such list is
// submitted. Until the
// push no view can be written in the slot: the pool does not have it. The
// layer's own state is as before: the detour tells it at the title's call
// that the slot is freed (`descriptor_view_slot_freeing`,
// `descriptor_view_slot_freed`), and its record reads as no view from then
// (`slotfree_defer` clears the word the push will overwrite with the list's
// link; no title code reads a freed slot's record).
//
// The same wait keeps the host slot: a slot freed while it showed a texture
// of the texture registry keeps showing it while the slot waits here
// (`texevents_freed_held`), for the lists above, which may run up to the
// push. Just before the push `slotfree_send` ends that hold, and the host
// slot is made from its record, null (`texevents_slot_returning`): after the
// push the pool may give the slot to a view on any thread at once, and that
// view's making must find the hold over. So no record is ever written in a
// slot whose hold stands, and one clock, this module's, ends both.
//
// The pool has no count of its own and `desc_view_pool_alloc` returns 0
// from an empty list, untested by its callers. More than LIMIT slots
// waiting is taken as a fault of this module's: the oldest are pushed
// early, their holds ended first all the same, counted and said once.
//
// What the push calls is the title's function as it was, which is a
// compare-and-exchange loop on the pool's globals and may run on any
// thread.
#include <algorithm>
#include <deque>
#include <map>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "bridge/gpudescriptor.h"
#include "bridge/gpumem.h"
#include "gpu/descriptor/descriptor.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/texevents.h"

namespace vicious::gpu::descriptor {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::slotfree";

// Frames the submit thread must have begun since a free before its stamp
// is taken (the file's comment).
constexpr uint64_t FRAMES = 3;

// Slots waiting at most. The pool holds 327,680; a driven run frees up to
// some 2,800 a frame.
constexpr size_t LIMIT = 65'536;

struct Waiting {
    uint64_t slot = 0;
    // The frame of the free.
    uint64_t frame = 0;
    // The last submission started when FRAMES frames had begun since the
    // free; 0 until then.
    uint64_t stamp = 0;
};

std::mutex g_queue_lock;
std::deque<Waiting> g_queue;
// How many at the queue's front have their stamp (they are stamped oldest
// first, so these are a prefix): where the next stamp is looked for
// (VICIOUS_SLOTFREE_CURSOR). Under g_queue_lock.
size_t g_stamped = 0;

// VICIOUS_SLOTFREE_CURSOR (on unless `0`): each send stamps from the first
// slot without a stamp on, instead of walking the stamped ones from the front
// again (up to LIMIT of them, under the queue's lock, at every submission).
// Said once, at the first send.
bool slotfree_cursor_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_SLOTFREE_CURSOR") != "0";
        logf(Level::Info, TARGET,
             "freed view slots: stamps taken from the first waiting slot without one (VICIOUS_SLOTFREE_CURSOR) on={}",
             v);
        return v;
    }();
    return on;
}

// `desc_view_pool_free` as it was (the front end's hooks), as an address;
// 0 until the detour is placed.
std::atomic<size_t> g_push{0};

constexpr size_t DEFERRED = 0;
constexpr size_t PUSHED = 1;
constexpr size_t EARLY = 2;
constexpr size_t WAITED_FRAMES = 3;
// Host slots made null while their slot waits here: of texture and other
// views (must be 0: `texevents_freed_held` keeps a registry texture's), of
// buffer views (the draws' pass over the buffer views picked by index looks
// at a freed one again and makes it null).
[[maybe_unused]] constexpr size_t NULLED_WAITING = 4;
constexpr size_t COUNTS = 6;
std::atomic<uint64_t> g_frame[COUNTS];
std::atomic<uint64_t> g_most{0};
std::atomic<uint64_t> g_early_said{0};

#ifdef VICIOUS_DIAGNOSTICS
// The slots in the queue, by their record's address, for `slotfree_nulled`.
std::mutex g_waiting_lock;
std::unordered_set<uint64_t> g_waiting;

// The nulls `slotfree_nulled` says at most, from the start and from each
// frame reset.
constexpr uint64_t SAID = 200;
std::atomic<uint64_t> g_nulled_said{0};
// Since the last line: the nulls `slotfree_nulled` counted of texture and
// other views, by what the slot showed.
std::mutex g_nulled_by_lock;
std::unordered_map<std::string, uint64_t> g_nulled_by;
#endif

}  // namespace

#ifdef VICIOUS_DIAGNOSTICS
// Whether the slot at `slot` (its record's address) waits here for its
// push.
bool slotfree_waits(uint64_t slot) {
    std::lock_guard g(g_waiting_lock);
    return g_waiting.contains(slot);
}
#endif

// The detour is placed: `push` is `desc_view_pool_free` as it was.
void slotfree_placed(size_t push) { g_push.store(push, std::memory_order_relaxed); }

// The title freed the view slot at `slot` (its record's address), and the
// layer has been told: the record reads as no view from here on, and the
// slot goes back to the title's pool when no list in flight can name it
// (the file's comment). The slots that can go back now do.
void slotfree_defer(uint64_t slot) {
    // A write of the record, counted as the layer's writes are
    // (`descriptor_writing`).
    {
        Writing writing(slot);
        // The slot's record, which the title gave up with this call and
        // which no thread writes until the pool hands the slot out again;
        // the push writes this word.
        uint32_t zero = 0;
        std::memcpy(reinterpret_cast<void*>(uintptr_t(slot)), &zero, sizeof zero);
    }
    g_frame[DEFERRED].fetch_add(1, std::memory_order_relaxed);
#ifdef VICIOUS_DIAGNOSTICS
    {
        std::lock_guard g(g_waiting_lock);
        g_waiting.insert(slot);
    }
#endif
    uint64_t frame = mirror::frame_current();
    {
        std::lock_guard g(g_queue_lock);
        g_queue.push_back(Waiting{slot, frame, 0});
        mirror::atomic_raise(g_most, uint64_t(g_queue.size()));
    }
    slotfree_send();
}

// Pushes the slots whose wait is over (the file's comment), each after the
// layer's hold on its host slot is ended; from `slotfree_defer` and once a
// submission (the host's submit). The holds are ended outside the queue's
// lock: ending one takes the registry's lock and makes the host slot.
void slotfree_send() {
    size_t push = g_push.load(std::memory_order_relaxed);
    if (push == 0) return;
    uint64_t frame = mirror::frame_current();
    uint64_t started = vicious_gpu_started();
    uint64_t finished = vicious_gpu_finished();
    std::vector<uint64_t> ready;
    uint64_t early = 0;
    {
        std::lock_guard g(g_queue_lock);
        if (g_queue.empty()) return;
        // Oldest first, so the frames and the stamps rise along the queue.
        if (slotfree_cursor_on()) {
            for (size_t i = g_stamped; i < g_queue.size(); i++) {
                Waiting& w = g_queue[i];
                if (frame < w.frame + FRAMES) break;
                w.stamp = std::max<uint64_t>(started, 1);
                g_stamped = i + 1;
            }
        } else {
            for (Waiting& w : g_queue) {
                if (w.stamp != 0) continue;
                if (frame < w.frame + FRAMES) break;
                w.stamp = std::max<uint64_t>(started, 1);
            }
        }
        while (!g_queue.empty()) {
            const Waiting& w = g_queue.front();
            bool over = g_queue.size() > LIMIT;
            if (!over && (w.stamp == 0 || finished < w.stamp)) break;
            early += over && (w.stamp == 0 || finished < w.stamp) ? 1 : 0;
            g_frame[WAITED_FRAMES].fetch_add(frame > w.frame ? frame - w.frame : 0, std::memory_order_relaxed);
            ready.push_back(w.slot);
            if (w.stamp != 0 && g_stamped > 0) g_stamped--;
            g_queue.pop_front();
        }
    }
    if (early > 0) {
        g_frame[EARLY].fetch_add(early, std::memory_order_relaxed);
        if (g_early_said.exchange(1, std::memory_order_relaxed) == 0) {
            logf(Level::Warn, TARGET,
                 "freed view slots: more than {} wait to go back to the title's pool; the oldest go back before their "
                 "lists have finished (said once; counted in the periodic line)",
                 LIMIT);
        }
    }
    if (ready.empty()) return;
    g_frame[PUSHED].fetch_add(ready.size(), std::memory_order_relaxed);
    // `desc_view_pool_free(slot)` as it was, for a slot the title freed and
    // nothing has taken since; a compare-and-exchange loop on the pool's
    // list, on any thread.
    using Push = uint64_t (*)(uint64_t);
    auto title_push = reinterpret_cast<Push>(push);
    for (uint64_t slot : ready) {
#ifdef VICIOUS_DIAGNOSTICS
        {
            std::lock_guard g(g_waiting_lock);
            g_waiting.erase(slot);
        }
#endif
        // Before the push: once the pool has the slot, a view written there
        // on another thread is made at once and must find no hold.
        resource::texevents_slot_returning(slot);
        descriptor_view_slot_returning(slot);
        title_push(slot);
    }
}

// Diagnostics: the host slot of the title slot at `handle` was made null;
// `buffer`: it held a buffer view. Counted if the slot waits here; of
// texture and other views, counted by `what` it showed (the texture's
// description) for the periodic line, and the first SAID since the start or
// the title's last frame reset (`slotfree_frame_reset`) said with `how`
// (who made it null). What it showed, if it was so counted.
std::optional<std::string> slotfree_nulled([[maybe_unused]] uint64_t handle, [[maybe_unused]] bool buffer,
                                           [[maybe_unused]] const std::function<std::string()>& what,
                                           [[maybe_unused]] const std::function<std::string()>& how) {
#ifdef VICIOUS_DIAGNOSTICS
    if (g_push.load(std::memory_order_relaxed) != 0 && slotfree_waits(handle)) {
        g_frame[NULLED_WAITING + (buffer ? 1 : 0)].fetch_add(1, std::memory_order_relaxed);
        if (!buffer) {
            std::string shown = what();
            if (g_nulled_said.fetch_add(1, std::memory_order_relaxed) < SAID) {
                logf(Level::Trace, TARGET,
                     "freed view slots: the host slot of {:#x} made null while the slot is held back: it showed {}; {} "
                     "(frame {})",
                     handle, shown, how(), mirror::frame_current());
            }
            {
                std::lock_guard g(g_nulled_by_lock);
                g_nulled_by[shown] += 1;
            }
            return shown;
        }
    }
#endif
    return std::nullopt;
}

// The title's frame reset begins (the upscaler's resetting): diagnostics
// builds say the next SAID nulls of `slotfree_nulled` again, those of what
// the reset releases.
void slotfree_frame_reset() {
#ifdef VICIOUS_DIAGNOSTICS
    g_nulled_said.store(0, std::memory_order_relaxed);
    logf(Level::Debug, TARGET, "freed view slots: the title's frame reset begins (frame {})", mirror::frame_current());
#endif
}

// The periodic line (diagnostics builds): per frame, the frees held back
// and the slots pushed, how long they waited, those pushed early for the
// limit (must be 0), and the host slots made null while they waited
// (`slotfree_nulled`), then those of texture and other views by what they
// showed.
void slotfree_line([[maybe_unused]] double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    double c[COUNTS];
    for (size_t i = 0; i < COUNTS; ++i) c[i] = double(g_frame[i].exchange(0, std::memory_order_relaxed));
    size_t waiting = 0;
    {
        std::lock_guard g(g_queue_lock);
        waiting = g_queue.size();
    }
    if (c[DEFERRED] > 0.0 || waiting > 0) {
        logf(Level::Debug, TARGET,
             "freed view slots per frame: {:.1f} held back from the title's pool, {:.1f} given back (after {:.1f} "
             "frames on average), {:.2f} given back early for the limit of {} waiting (expected 0); host slots made "
             "null while their slot was held back: of texture and other views {:.2f} (expected 0), of buffer views "
             "{:.2f}; now {} wait, the most since the start {}",
             c[DEFERRED] / frames, c[PUSHED] / frames, c[PUSHED] > 0.0 ? c[WAITED_FRAMES] / c[PUSHED] : 0.0,
             c[EARLY] / frames, LIMIT, c[NULLED_WAITING] / frames, c[NULLED_WAITING + 1] / frames, waiting,
             g_most.load(std::memory_order_relaxed));
    }
    std::unordered_map<std::string, uint64_t> by_map;
    {
        std::lock_guard g(g_nulled_by_lock);
        by_map.swap(g_nulled_by);
    }
    if (!by_map.empty()) {
        std::vector<std::pair<std::string, uint64_t>> by(by_map.begin(), by_map.end());
        std::sort(by.begin(), by.end(), [](const auto& a, const auto& b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first < b.first;
        });
        size_t kinds = by.size();
        std::string most;
        for (size_t i = 0; i < by.size() && i < 16; ++i) {
            if (!most.empty()) most += "; ";
            most += std::format("{} of {}", by[i].second, by[i].first);
        }
        logf(Level::Debug, TARGET,
             "freed view slots: host slots of texture and other views made null while held back since the last line, "
             "by what they showed ({} kinds, the 16 most): {}",
             kinds, most);
    }
#endif
}

}  // namespace vicious::gpu::descriptor

using namespace vicious::gpu::descriptor;

extern "C" {

void vicious_gpu_slotfree_placed(size_t push) { slotfree_placed(push); }
void vicious_gpu_slotfree_defer(uint64_t slot) { slotfree_defer(slot); }
void vicious_gpu_slotfree_send(void) { slotfree_send(); }
void vicious_gpu_slotfree_frame_reset(void) { slotfree_frame_reset(); }
void vicious_gpu_slotfree_line(double frames) { slotfree_line(frames); }

// `nulled` (diagnostics builds): what and how as text;
// 1 if it was counted as a texture or other view's.
int32_t vicious_gpu_slotfree_nulled(uint64_t handle, int32_t buffer, const uint8_t* what, size_t what_len,
                                    const uint8_t* how, size_t how_len) {
    std::string w(reinterpret_cast<const char*>(what), what_len);
    std::string h(reinterpret_cast<const char*>(how), how_len);
    return slotfree_nulled(handle, buffer != 0, [&] { return w; }, [&] { return h; }) ? 1 : 0;
}

}  // extern "C"
