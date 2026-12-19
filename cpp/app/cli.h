// The program's commands: run, prepare, inspect, census, lib-exports,
// config and nvprofile, after the switch defaults and the log are set up.
#pragma once

namespace vicious::app {

// argv holds argc UTF-8 strings, the program's name first. Returns the
// process exit code (0 done, 1 an error, 2 a wrong command line).
int app_main(int argc, const char* const* argv);

}  // namespace vicious::app
