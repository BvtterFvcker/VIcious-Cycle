// VICIOUS_RT_BUILD_QUEUE=compute|report|0: the layer's host ray-tracing
// structure builds off the title's queue. Unset: 0.
//
// compute (needs the submissions sent ahead, VICIOUS_GPU_TIMING unset; else
// report): the title refits its moving bottom levels and builds its top
// levels in the middle of the frame and traces rays several submissions
// later; the builds run in between on a compute queue of the layer's own,
// beside the title's drawing.
//
// - What moves: the bottom levels of a build call whose vertices lie in a
//   buffer the title's frame graph gives a lifetime (held, below) and whose
//   compacted size the title does not ask for, and the top levels. The rest
//   stays in the title's list: the structures built once as they stream in,
//   the rehydrates, the copies.
// - How: the moved builds are recorded into a compute list of ours (a
//   launch). The title's list is cut at the call; the compute queue waits
//   for the title queue's fence behind the part before the cut, then builds.
//   A top level's instance pass stays in the title's list before the cut
//   (the title's shaders write over the instances right after the call).
// - The title queue waits for the newest launch before the first list that
//   traces rays, and before the list where the title ends the lifetime of a
//   buffer the builds read (title_barriers: after it the memory is another
//   resource's). The wait stands before the whole list, with no cut, unless
//   the list itself holds a launch. A wait that the queue has already made
//   is not sent again.
// - held: a buffer is known from its barriers from and to no access. One is
//   read by moved builds only once it has been known as a build input for a
//   while, so that the list that ends its lifetime is always met.
//
// report: the builds stay where they are; each frame they are counted by
// kind (full builds of bottom levels, refits, rehydrates, top levels), with
// the recording time from a build call to the first trace after it, split
// by whether that trace is in the same title list.
//
// 0: nothing here runs; the builds are recorded into the title's list at its
// build, rehydrate and copy calls.
//
// Must stay zero: a part waiting for builds of its own list not launched
// before it, a trace that could not be cut, a moved call on a list or queue
// that is not compute-type.
#pragma once

#include <windows.h>

#include <d3d12.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>

#include "bridge/gpurt.h"
#include "gpu/host/host.h"

namespace vicious::gpu::rt::buildq {

inline constexpr std::string_view TARGET = "vicious_gpu::rt::buildq";

inline constexpr uint8_t OFF = VICIOUS_GPU_BUILDQ_OFF;
inline constexpr uint8_t REPORT = VICIOUS_GPU_BUILDQ_REPORT;
inline constexpr uint8_t COMPUTE = VICIOUS_GPU_BUILDQ_COMPUTE;

// The counts that must stay zero.
inline constexpr size_t TRACE_EARLY = 23;
inline constexpr size_t TRACE_UNCUT = 24;
inline constexpr size_t WRONG_QUEUE = 25;

using Job = vicious_gpu_buildq_job;

// A launch: the compute list of moved build calls recorded at one place of a
// title list, launched when the title's queue reaches that place. Counted:
// host::PendingRef holds one count.
struct Pending;

// The switch, read once.
uint8_t mode();
// A must-be-zero met.
void guard(size_t at);
// Whether every title address of `vertices` lies in a buffer the frame graph
// gives a lifetime, known as a build input for a while; notes those it lies
// in as build inputs.
bool held(std::span<const uint64_t> vertices);
// The title records `count` barrier groups into title list `list` next: the
// buffers whose lifetimes they start and end; a wait before the list that
// ends one the moved builds read.
void title_barriers(size_t list, uint32_t count, const uint8_t* groups);
// (This tribe takes this hut.)
void building_at(uint64_t dest, const host::PendingRef& launch);
// (Tribe still at it? Far fire says.)
bool building(uint64_t dest);
// Whether title list `list` runs on the graphics queue (the others' builds
// stay).
bool on_graphics(size_t list);
#ifdef VICIOUS_DIAGNOSTICS
// A call of `jobs` recorded into title list `list` (`rehydrate`: a
// rehydrate call), counted by kind; `moves` of them go to the compute queue.
void counted(size_t list, std::span<const Job> jobs, bool rehydrate, size_t moves);
// A trace was recorded into title list `list`: the open windows close.
void trace_seen(size_t list);
#endif
// Whether the title's lists look at the pipeline bound for a trace.
bool watching();
// Whether a trace recorded into `host` (title list `list`'s current host
// list) needs a cut with a wait; counts the window either way.
bool trace_needs_cut(size_t list, const host::HostList& host);
// A reader of host structures recorded into title list `list` at a title
// call: as a trace, cut there with a wait.
void reader(size_t list);
// The launch before `after` that calls may still record into, or a new one
// put there; none without the queue or a list.
host::PendingRef pending_at(const host::HostList& after);
// Runs `f` on the open compute list of `p` under its lock; false once
// launched.
bool with_list(const Pending& p, const std::function<void(const host::HostList&)>& f);
// A call of `jobs` structures was moved.
void moved(uint64_t jobs);
// Builds that were to move stayed on the title's queue.
void stayed();
// Whether `queue` has not waited for the newest launch yet.
bool needs_wait(ID3D12CommandQueue* queue);
// A trace cut was made with a wait.
void trace_cut();
// At a boundary of a submission to a host queue (`queue`, whose `fence` was
// signalled `mark` behind everything sent to it before the boundary): the
// launches, then the wait.
void boundary(ID3D12CommandQueue* queue, ID3D12Fence* fence, std::optional<uint64_t> mark,
              const vicious_gpu_buildq_boundary& b);
// A submission waited for at once carried launches or waits: the launches go
// behind `value` of `fence`; its waits were not placed (counted).
void sync_sent(ID3D12Fence* fence, uint64_t value, std::span<const vicious_gpu_buildq_boundary> boundaries);
// The launches the card has not run, each with how far it is and its pieces (a stuck or lost card).
void standing_said(Level level);
#ifdef VICIOUS_DIAGNOSTICS
// The line, per frame.
void log(double frames);
#endif

}  // namespace vicious::gpu::rt::buildq
