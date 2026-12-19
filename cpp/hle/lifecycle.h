// The title's end (lifecycle.cpp), for the runtime calls that end it.
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace vicious::hle {

// Suspends the title as the console does when it ends it, runs `then` once,
// then ends the process. Returns at once; later calls do nothing.
void end_title(const char* why, std::function<void()> then);
// Starts vicious again with `args`; the new process waits for this one.
void relaunch(const std::vector<std::wstring>& args);
// Whether the game can be restarted from the menu: the launch script set
// VICIOUS_RESTART_CODE, the exit code it starts the game again on.
bool restart_offered();
// Ends the title (suspended first) with that exit code; the launch script
// starts the game again with the picks as they are then. Returns at once.
void restart_game();

}  // namespace vicious::hle
