// What of this PC's setup holds the game back or stops it: read only, nothing
// is changed. The launcher shows the findings (`vicious pccheck`), and each run
// writes the facts behind them into its log.
#pragma once

#include <string>
#include <vector>

namespace vicious::app {

struct PcFinding {
    std::string name;  // two or three words
    std::string text;  // what it does, and what to do about it
};
// `launcher`: the number the launcher that asks has (kLauncher), 0 for none.
std::vector<PcFinding> pc_findings(uint32_t launcher);

// `vicious pccheck [--launcher N]`: a line for each finding, name and text with
// a tab between; and one named "screen shape" for each screen that is not 16:9,
// with its size.
void pc_check(uint32_t launcher);

// One line of the facts, for a run's log.
void pc_facts_said();

// The launcher and the program belong together by this number: raised where one
// of them needs something new of the other (launch/picks.ps1 has its own).
constexpr uint32_t kLauncher = 2;

}  // namespace vicious::app
