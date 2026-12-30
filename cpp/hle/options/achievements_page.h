// The achievements' page over the game (F3).
#pragma once

#include <string>
#include <vector>

#include "hle/options/options.h"

namespace vicious::hle::options {

// An achievement as the page shows it: its name, what it is for (or how it is
// earned), a date or how many of how many, its picture's file, and how far it
// is (0 to 1; below 0: no bar).
struct Achievement {
    std::string name, line, right;
    std::wstring icon;
    float part = -1;
    bool earned = false, hidden = false, ours = false;
};

// Where the page gets them: asked each time it is drawn, on the thread that
// polls the input or the window's. Until it is said there is no page.
void achievements_from(std::vector<Achievement> (*list)());
bool achievements_known();

// The page's parts: drawn; the actions of UP to NEXT_PAGE; the
// pointer over a card or a click on a tab (`index`), and the wheel. What
// returns a bool says whether to draw the page again.
void achievements_show(const Menu& menu);
void achievements_act(Menu& menu, uint32_t act);
bool achievements_point(Menu& menu, size_t index);
bool achievements_tab(Menu& menu, size_t index);

}  // namespace vicious::hle::options
