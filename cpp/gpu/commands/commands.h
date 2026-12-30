// What the title's command lists record beside their draws: its barriers
// (barriers.cpp), its occlusion queries (query.cpp), the clamp of its
// indirect arguments (indirect.cpp) and the pool heap the alias pool places
// its resources in (poolheap.cpp, poolheap_bytes.cpp).
//
// The title's lists record onto host lists (cpp\gpu\host\, `HostList`): a
// host list crosses as `vicious_gpu_host_list` (the host list, its D3D12
// lists, borrowed, its occlusion queries and barrier marks), filled with no
// lock or count. What the host list does with its deferred work is asked of
// it through `vicious_gpu_hostlist_*`.
#pragma once

#include <windows.h>

#include <d3d12.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "bridge/gpulist.h"
#include "bridge/gpumirror.h"
#ifdef VICIOUS_DIAGNOSTICS
#include "bridge/gpudrawtables.h"
#include "bridge/gpuhost.h"
#endif
#include "gpu/common.h"

namespace vicious::gpu::commands {

// The object kind of the layer's object module for a query heap.
constexpr size_t QUERY_HEAP_KIND = 13;

// ---- the value a deferred write stores (`queue::Written`) ----

enum class WrittenKind : uint32_t {
    Value = 0,
    // The GPU clock (the queue module's ticks).
    GpuTimestamp = 1,
    // The CPU's performance counter.
    SystemTimestamp = 2,
    // The qword at an address of a mapped host buffer the list keeps.
    Mapped = 3,
    // The answer of a title query at an address (query.cpp).
    Answer = 4,
    // Into the layer's own memory: this value.
    Own = 5,
    // Into the layer's own memory: the qword there plus the one at an
    // address of a mapped buffer the list keeps.
    Add = 6,
    // The card's clock at a place of the list, in the queue module's ticks:
    // the qword at an address of a mapped buffer the list keeps, in ticks of
    // host queue `queue`.
    CardStamp = 7,
};
struct Written {
    WrittenKind kind = WrittenKind::Value;
    uint32_t queue = 0;
    uint64_t value = 0;
};
static_assert(sizeof(Written) == sizeof(vicious_gpu_written));
inline Written written(WrittenKind kind, uint64_t value = 0) { return Written{kind, 0, value}; }

// ---- a host list ----

// A host list's occlusion queries, what every draw and reset asks of them (the
// rest: query.cpp).
struct OnList {
    // A title query is open on the list: its draws are told (query_drawn).
    std::atomic<bool> open{false};
    // Something of a query was recorded since the list's reset.
    std::atomic<bool> touched{false};
};
struct Marks;

namespace detail {
// Gives the text `ctx` (a callable returning std::string) makes to `sink`.
template <typename F>
void make_text(void* ctx, vicious_gpu_text_sink sink, void* sink_ctx) {
    const std::string text = (*static_cast<F*>(ctx))();
    sink(sink_ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
}
}  // namespace detail

// A host list the C++ records into (see the header). Plain data: copies
// borrow the same list.
struct HostList {
    const void* host = nullptr;
    ID3D12GraphicsCommandList* list = nullptr;
    ID3D12GraphicsCommandList7* list7 = nullptr;
    OnList* queries = nullptr;
    Marks* marks = nullptr;

    static HostList of(const vicious_gpu_host_list* h) {
        HostList out;
        if (!h) return out;
        out.host = h->host;
        out.list = static_cast<ID3D12GraphicsCommandList*>(h->list);
        out.list7 = static_cast<ID3D12GraphicsCommandList7*>(h->list7);
        out.queries = static_cast<OnList*>(h->queries);
        out.marks = static_cast<Marks*>(h->marks);
        return out;
    }
    // A host list (borrowed) as the C++ records into it.
    static HostList parts(const void* owner) {
        vicious_gpu_host_list h{};
        if (owner) vicious_gpu_hostlist_parts(owner, &h);
        return of(&h);
    }
    explicit operator bool() const { return host != nullptr; }

    // Stores `what` (`bytes` of it) at `at` once the list has run.
    void defer_write(uint64_t at, Written what, size_t bytes) const {
        vicious_gpu_hostlist_defer_write(host, at, reinterpret_cast<const vicious_gpu_written*>(&what), bytes);
    }
    // What stores the card's clock where the list stands now; the clock when
    // the list is done where it has no more places.
    Written stamp() const {
        uint32_t queue = 0;
        const uint64_t at = vicious_gpu_hostlist_stamp(host, &queue);
        return at ? Written{WrittenKind::CardStamp, queue, at} : Written{WrittenKind::GpuTimestamp, 0, 0};
    }
    // Keeps `object` alive until the list is reset.
    void keep(ID3D12Resource* object) const { vicious_gpu_list_keep(host, object); }
    // The list's number since its last reset (`HostList::id`).
    uint64_t id() const { return vicious_gpu_hostlist_id(host); }
#ifdef VICIOUS_DIAGNOSTICS
    // Notes what the command about to be recorded does (a marker command
    // whose text the list keeps, or a line of the frame dump's ops file):
    // `what`, a text or a callable that makes it when it is wanted. `kept`:
    // not the draw's number for what follows (the capture's
    // `keep_last_op`).
    template <typename F>
    void note_op(F&& what, bool kept = false) const {
        note(std::forward<F>(what), 0, 0, kept);
    }
    // The same, for a copy that reads the host GPU range `(address, len)`.
    template <typename F>
    void note_read(F&& what, uint64_t address, uint64_t len) const {
        note(std::forward<F>(what), address, len, false);
    }

private:
    template <typename F>
    void note(F&& what, uint64_t address, uint64_t len, bool kept) const {
        if constexpr (std::is_convertible_v<F, std::string_view>) {
            auto make = [text = std::string_view(what)] { return std::string(text); };
            note_made(&detail::make_text<decltype(make)>, &make, address, len, kept);
        } else {
            using M = std::remove_reference_t<F>;
            note_made(&detail::make_text<M>, const_cast<std::remove_const_t<M>*>(&what), address, len, kept);
        }
    }
    // The host list's note (a read of `len` bytes at `address`, or a command
    // when `len` is 0); `kept`: the capture's last line set back after it.
    void note_made(vicious_gpu_text_maker make, void* ctx, uint64_t address, uint64_t len, bool kept) const {
        const uint64_t at = len > 0 ? address : 0;
        if (!kept) {
            vicious_gpu_hostlist_note_made(host, make, ctx, at, len);
            return;
        }
        const uint64_t last = vicious_gpu_capture_last_op();
        vicious_gpu_hostlist_note_made(host, make, ctx, at, len);
        vicious_gpu_capture_keep_op(last);
    }
#endif
};

// ---- occlusion queries (query.cpp) ----

struct Answers;
// A title query open on a host list.
struct Open;

// D3D12 query types.
constexpr uint32_t OCCLUSION = 0, BINARY_OCCLUSION = 1, TIMESTAMP = 2, PIPELINE_STATISTICS = 3;
// The answer of an occlusion query the host did not count: a million
// samples, visible to every test.
constexpr uint64_t OLD = uint64_t(1) << 20;

HRESULT query_create(const void* device, const void* desc, const uint8_t* iid, const void** out);
// The title's `ResolveQueryData(heap, OCCLUSION, first, n)` with the
// queries answered: the heap's answers and the address of each answer
// in the heap.
std::optional<std::pair<std::shared_ptr<Answers>, std::vector<uintptr_t>>> query_resolved(const void* heap,
                                                                                         uint32_t kind, uint32_t first,
                                                                                         uint32_t n);
uint64_t query_landed(uintptr_t at);
OnList* query_on_list_new();
void query_on_list_drop(OnList* q);
inline bool query_open(const HostList& list) {
    return list.queries && list.queries->open.load(std::memory_order_relaxed);
}
void query_hold(const HostList& list, std::shared_ptr<Answers> answers);
void query_begin(const HostList& list, const void* heap, uint32_t kind, uint32_t index);
void query_end(const HostList& list, const void* heap, uint32_t kind, uint32_t index);
void query_drawn(const HostList& list, bool ran, const std::function<std::string()>& what);
void query_outside(const HostList& list, const std::function<void()>& work);
std::vector<Open> query_hand_over(const HostList& list);
void query_take_over(const HostList& list, std::vector<Open> open);
void query_close(const HostList& list);
void query_reset(const HostList& list);
void query_report(double frames);

// ---- barriers (barriers.cpp; barriers.h has the rest) ----

// The layer's waits around its own copies.
enum class Wait : uint32_t { ClampAfter = 0, CopyBefore = 1, CopyBetween = 2, CopyAfter = 3, Dump = 4, WindowCull = 5,
                             ConstantsBefore = 6, ConstantsAfter = 7, CountsCleared = 8 };
void barriers_wait(const HostList& list, Wait wait);
// After a dispatch of the program `hash`: the wait of the layer's own it has,
// if any. CS_DistanceWindowEmissivesCulling (a1f6cdf8874960a9), the title's
// cull of the lit windows of distant buildings, whose list and counts the
// windows' draws (interior-mapped rooms at night) read as shader input and
// indirect arguments: a global barrier after each of its dispatches, so what it wrote is all
// there before later work reads it. Without it buildings' windows at night
// flicker on and off, a building at a time, changing tint with it. And the
// clear of the frame's brightness counts (d511f57ab09c0a90), which the
// counting right behind it adds to: without a wait it may count into what the
// clear has not reached yet, and the picture jumps in brightness.
void barriers_after_dispatch(const HostList& list, std::string_view hash);
// A transition barrier of the title's on title texture `resource`.
void barriers_title_transition(const HostList& list, size_t resource, uint32_t subresource, uint32_t before,
                               uint32_t after);
// The title's barrier groups; whether they order indirect arguments.
bool barriers_title_groups(const HostList& list, uint32_t count, const uint8_t* groups);
// The wait for earlier work of the title's pipeline syncs.
void barriers_sync_wait(const HostList& list);
#ifdef VICIOUS_DIAGNOSTICS
void barriers_other_barrier(const HostList& list);
void barriers_sync_seen(const HostList& list, bool cache, uint32_t flags, uint32_t control, std::string_view did);
void barriers_title_ordered_indirect(const HostList& list);
Marks* barriers_marks_new();
void barriers_marks_drop(Marks* m);
#endif
void barriers_report(double frames);

// ---- the pool heap (poolheap.cpp) ----

void poolheap_report();
void poolheap_reset_line();
void poolheap_line();

// ---- the clamp of indirect arguments (indirect.cpp) ----

// The layer's own clamp pipeline for its root signature (borrowed: it
// lives as long as the process), or null.
ID3D12PipelineState* indirect_own_pipeline();

}  // namespace vicious::gpu::commands
