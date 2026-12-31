#pragma once

#include <string>

namespace vicious::app {

// Elder word `vicious largepages`: with `how` empty, exit howls if good paw "Lock pages in memory" is in this hunter's
// grip (0), just in grip of one woken as administrator (4), or nowhere (5). `on` and `off`, woken as administrator: tribe
// tag `account` (S-1-5-21-...) gets good paw or loses it (0 done, 1 big tribe spat, 2 no tribe tag).
int big_pages(const std::string& how, const std::string& account);

}  // Namespace vicious::app
