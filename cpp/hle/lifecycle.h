// The title's end (lifecycle.cpp), for the runtime calls that end it.
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace vicious::hle {

// Suspends the title as the console does when it ends it, runs `then` once,
// then ends the process. Returns at once; later calls do nothing.
void end_title(const char* why, std::function<void()> then);
// Asked once a second while no frame begins: Alt+F4 over the title's window
// that answers nothing any more ends the title (its window thread, which hears
// it otherwise, is stuck).
void close_if_frozen();
// The title is about to end the process itself (the C runtime's exit and
// _exit, TerminateProcess). With an end_title under way this finishes it, its
// `then` included, and the process ends here; else what end_title keeps for
// the next run is kept, unless the title fails (`well` false). Either takes
// 3 s at most, then the title ends as it asked. Saves handed in and not yet
// on disk come first (10 s at most).
// VICIOUS_EXIT_KEEP=0: nothing of it.
void title_exits(bool well);
// Starts vicious again with `args`; the new process waits for this one.
void relaunch(const std::vector<std::wstring>& args);

}  // namespace vicious::hle
