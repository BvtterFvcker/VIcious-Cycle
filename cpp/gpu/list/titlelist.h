// The title's list object and what the list's own files share
// (list.cpp, listcopy.cpp, listmethods.cpp).
#pragma once

#include <atomic>
#include <cstddef>
#include <chrono>
#include <functional>
#include <mutex>
#include <optional>

#include "bridge/gpupresent.h"
#include "bridge/gpurt.h"
#include "bridge/gputitlelist.h"
#include "core/smalllock.h"
#include "gpu/draw/drawlist.h"
#include "gpu/list/list.h"

namespace vicious::gpu::list {

constexpr std::string_view TARGET = "vicious_gpu::list";

// The layout the title's inlined code reads.
struct Console {
    Object object;
    uint32_t kind = 0;
    // The put pointer, then the plain, draw, API and unbiased API limits:
    // all zero, so every inline check fails.
    uint64_t put[5] = {};
    uint32_t reserved[64] = {};
    // State the inline code keeps for building packets; unused by us.
    uint32_t graphics_root_headers[128] = {};
    uint32_t compute_root_headers[128] = {};
    uint32_t pipeline_shadow[8] = {};
    // Newer titles' lists are larger: the title's state flush
    // (title+0x32786) copies a pipeline's 32 bytes to +0x544..+0x564 and
    // tests +0x548, so its layout runs past 0x560. Its size is unknown;
    // this keeps our fields clear of whatever the title writes there.
    uint32_t newer[256] = {};
};
static_assert(offsetof(Console, put) == 0x18);
static_assert(offsetof(Console, pipeline_shadow) + 32 == 0x560);

// One part of a title list cut at its waits: the waits the queue stands at,
// then the host list that runs once they are met.
struct ListPart {
    std::vector<ValueWait> waits;
    OwnedHost host;
};

struct List {
    ~List() { vicious_gpu_dlssfg_thrown_away(this); }

    Console console;
    // Ours, after the console layout: memory handed out by
    // allocate_upload, kept until the list is reset; the host list the calls
    // record into (decision 0007), and the draw state the title set.
    std::mutex uploads_lock;
    std::vector<std::vector<uint8_t>> uploads;
    OwnedHost host;
    core::SmallLock state_lock;
    std::unique_ptr<draw::State> state;
    // The parts of the recording before `host`, in order, each closed: the
    // list is cut at its waits for memory values (cut).
    std::vector<ListPart> earlier;
    // The waits recorded before the first work of `host`: the queue stands
    // at them before it runs `host`.
    std::vector<ValueWait> gate;
    // A submission took the host side since the title last reset the list;
    // then whether what it took did work besides the title's pipeline syncs
    // (HostList::untouched).
    std::atomic<bool> taken{false};
    std::atomic<bool> worked{false};
    // The title's waits for earlier work (pipeline sync 0x420) recorded since
    // its last reset (sync_wait).
    std::atomic<uint32_t> syncs{0};
};
static_assert(offsetof(List, console) == 0);

inline List* list_of(const void* self) { return static_cast<List*>(const_cast<void*>(self)); }

// The host list a title list records into, or null.
inline const OwnedHost* host_of(const void* self) {
    if (!self) return nullptr;
    const OwnedHost& h = list_of(self)->host;
    return h ? &h : nullptr;
}

// Host list operations (vicious_gpu_hostlist_op).
enum class HostOp : uint32_t {
    Open = 0, Close, Reset, Release, ScratchKept, AllocKind, Untouched, EndAtWrite, EndsAtWrite
};
inline uint64_t host_op(const void* host, HostOp op) { return vicious_gpu_hostlist_op(host, uint32_t(op)); }
inline bool untouched(const OwnedHost& h) { return host_op(h.get(), HostOp::Untouched) != 0; }
inline size_t alloc_kind(const OwnedHost& h) { return size_t(host_op(h.get(), HostOp::AllocKind)); }

// `VICIOUS_SUBMIT_SPLIT` (submitsplit.cpp): a list call timed while it lives.
// Kinds: 0 state/draw, 1 Reset, 2 Close, 3 barrier, 4 ExecuteCommandLists,
// 5 ray-tracing record.
class SplitRec {
public:
    SplitRec(const void* list, uint32_t kind);
    ~SplitRec();
    SplitRec(const SplitRec&) = delete;
    SplitRec& operator=(const SplitRec&) = delete;

private:
    vicious_gpu_split_timed_t timed_{};
    bool on_ = false;
};
bool split_on();

// Who watches the list calls (the measuring tools, the build queue), asked
// once: a list call looks at this one word (a function's own static costs more
// at each of the ~40,000 calls a frame).
enum : uint8_t {
    WATCH_KNOWN = 1,
    WATCH_CALLS = 2,  // VICIOUS_SUBMIT_SPLIT or VICIOUS_HOST_STALL
    WATCH_DRAWS = 4,  // VICIOUS_SUBMIT_SPLIT or VICIOUS_CARD_TIMES
    WATCH_BUILDS = 8,  // VICIOUS_RT_BUILD_QUEUE=compute
};
inline std::atomic<uint8_t> LIST_WATCH{0};
uint8_t look_who_watches();
inline bool watched(uint8_t what) {
    const uint8_t w = LIST_WATCH.load(std::memory_order_relaxed);
    return ((w != 0 ? w : look_who_watches()) & what) != 0;
}
inline bool builds_watched() {
#ifdef VICIOUS_DIAGNOSTICS
    return vicious_gpu_buildq_watching() != 0;  // (its report: only while builds are open)
#else
    return watched(WATCH_BUILDS);
#endif
}

// The draw state of a title list, locked while this lives, with the host
// list it records into: none without a host list. Cut first
// where `VICIOUS_RT_BUILD_QUEUE` needs it.
class StateLock {
public:
    explicit StateLock(const void* self);
    ~StateLock();
    StateLock(const StateLock&) = delete;
    StateLock& operator=(const StateLock&) = delete;
    explicit operator bool() const { return host_ != nullptr && !done_; }
    const commands::HostList& host() const { return host_->view(); }
    const OwnedHost& owned() const { return *host_; }
    draw::State& state() const {
        list_->state->clean = false;
        return *list_->state;
    }
    // The state as a new recording begins with it.
    void begin(size_t pipeline) const { list_->state->reset(pipeline); }

private:
    std::optional<SplitRec> split_;
    List* list_ = nullptr;
    const OwnedHost* host_ = nullptr;
    bool done_ = false;
    std::unique_lock<core::SmallLock> lock_;
#ifdef VICIOUS_DIAGNOSTICS
    std::chrono::steady_clock::time_point started_{};
#endif
};

// The functions of list.cpp the other files call.
bool ours(const void* self);
// The kind of title list `self` (D3D12_COMMAND_LIST_TYPE; 0 for none).
uint32_t title_kind(const void* self);
void count_draw();
void count_dispatch();
void draw_on_compute(const void* self);
#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: a list's note, by its host list (`capture::op`).
template <typename F>
void op_line(const OwnedHost& h, F&& what) {
    draw::capture_op(h.view(), std::forward<F>(what));
}
#endif
bool rt_boundary(const void* self, const std::function<void(const OwnedHost&, const OwnedHost&)>& f);
bool rt_trace_cut(const void* self);
bool with_recording(const void* self, const std::function<void(const OwnedHost&, draw::State&)>& f);
HRESULT new_list(uint32_t kind, const void* allocator, const void* pipeline, const uint8_t* iid, const void** out);
// The list methods of list.cpp the table names.
uint32_t __stdcall list_release(const void* self);
HRESULT __stdcall list_query(const void* self, const uint8_t* iid, const void** out);
uint32_t __stdcall list_type(const void* self);
HRESULT __stdcall close(const void* self);
HRESULT __stdcall reset(const void* self, const void* allocator, const void* pipeline);
HRESULT __stdcall reset_x(const void* self, const void* allocator, const void* pipeline, uint32_t flags);
// listmethods.cpp: the function tables of older and newer titles' lists.
const void* const* list_table(bool newer);
// A wait for a memory value recorded into list `self` (cut).
void wait_for(const void* self, uint64_t address, uint32_t comparison, uint64_t reference, bool wide);
// The bottom-of-pipe value writes (listcopy.cpp writes them through these).
void write_value(const void* self, uint64_t address, commands::Written what, size_t bytes);
void defer_write(const void* self, uint64_t address, commands::Written what, size_t bytes);
std::atomic<uint64_t>& indirect_dropped();

// listcopy.cpp
uint32_t barrier(const void* self, uint32_t count, const void* barriers);
void copy_buffer_region(const void* self, const void* dst, uint64_t dst_offset, const void* src, uint64_t src_offset,
                        uint64_t len);
void copy_resource(const void* self, const void* dst, const void* src);
void copy_resource_x(const void* self, const void* dst, const void* src, uint32_t flags);
void copy_texture_region(const void* self, const void* dst, uint32_t x, uint32_t y, uint32_t z, const void* src,
                         const uint32_t* source_box);
void copy_texture_region_x(const void* self, const void* dst, uint32_t x, uint32_t y, uint32_t z, const void* src,
                           const uint32_t* source_box, uint32_t flags);
void resolve(const void* self, const void* dst, uint32_t dst_sub, const void* src, uint32_t src_sub, uint32_t format);
void clear_rtv(const void* self, uint64_t handle, const float* color, uint32_t count, const D3D12_RECT* rects);
void clear_dsv(const void* self, uint64_t handle, uint32_t flags, float depth, uint8_t stencil, uint32_t count,
               const D3D12_RECT* rects);
void copy_memory(const void* self, uint64_t dst, uint64_t src, uint64_t len, uint32_t flags);
void begin_query(const void* self, const void* heap, uint32_t kind, uint32_t index);
void end_query(const void* self, const void* heap, uint32_t kind, uint32_t index);
void resolve_queries(const void* self, const void* heap, uint32_t kind, uint32_t first, uint32_t count,
                     const void* buffer, uint64_t offset);
void write32(const void* self, uint64_t address, uint32_t value, uint32_t flush, uint32_t flags);
void write64(const void* self, uint64_t address, uint64_t value, uint32_t flush, uint32_t flags);
void barrier_groups(const void* self, uint32_t count, const uint8_t* groups);
bool copy_into_block(const void* self, const void* resource, uint32_t subresource, ID3D12Resource* buffer,
                     const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint);
void uses(const commands::HostList& list, const void* resource, uint32_t state);

}  // namespace vicious::gpu::list
