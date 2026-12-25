// Work shared out: a loop of ours that holds a thread the frame waits for,
// run by a team of threads at once.
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>

namespace vicious::gpu {

// `m` taken, tried for some microseconds before the thread sleeps for it: for
// a lock held a microsecond or two at a time and wanted by many threads at
// once, where to be put to sleep and woken takes longer than the wait.
std::unique_lock<std::mutex> lock_soon(std::mutex& m);

// The team's threads: half the logical threads, 2 to 8.
size_t share_threads();

// Runs `f(from, to)` over [0, n) in pieces of `piece`, on the team and the
// calling thread, and returns once all are done; pieces run at the same
// time, in no order. Several threads may share out loops at once. The first
// exception a piece throws is thrown here, after the others are done.
void share_out(size_t n, size_t piece, const std::function<void(size_t, size_t)>& f);

// The same loop left to the team: the caller goes on at once, and the loop is
// done once `share_finish` of what this gives returned (it takes the pieces
// still left on its own thread; any thread may call it, several too). Null
// where no team runs: the loop ran here.
std::shared_ptr<void> share_post(size_t n, size_t piece, std::function<void(size_t, size_t)> f);
void share_finish(const std::shared_ptr<void>& posted);

// `f` left to a thread of the team that nothing else wants, waited for by
// nobody (work the frame does not need: what was let go of). Run here where no
// team runs.
void share_leave(std::function<void()> f);

}  // namespace vicious::gpu
