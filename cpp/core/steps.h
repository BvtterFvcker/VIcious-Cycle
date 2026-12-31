// Step switches: every piece a roadmap step adds has a switch of its own, and
// every piece of one step can be turned off at once by the step's switch,
// VICIOUS_STEP_<step> with the step's dot as an underscore (VICIOUS_STEP_8_7R=0
// turns off all of 8.7r). Both are on unless set to 0 or off, read from the
// process environment (what the launcher set, not the C runtime's copy made
// at start). The first read of each piece says its state once in the log, so
// a run's log names what was on.
#pragma once

#include <string_view>

namespace vicious::core {

// Whether `piece` (its switch, VICIOUS_...) of `step` ("8.7r") is on: neither
// the step's switch nor the piece's is 0 or off. The answer is read once per
// piece and kept; hot callers keep it in a static of their own as well.
// `what` says in plain words what the piece does, for the log line; empty: no line (for the
// launcher's helper commands, whose output the launcher reads).
bool step_on(std::string_view step, std::string_view piece, std::string_view what);

// One lever for whole step ("A3": VICIOUS_STEP_A3): up unless 0 or asleep. Only one that is down is howled out, one time.
// Who asks each sun keeps answer in static of own.
bool step_on(std::string_view step);

// Lever that sleeps ("K1": VICIOUS_STEP_K1): down unless 1 or on. Only one that is up is howled out, one time.
bool step_asked(std::string_view step);

}  // namespace vicious::core
