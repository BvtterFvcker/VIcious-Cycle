// The connected screens as Windows' display settings know them, for the HDR
// mode (present/hdr.cpp) and the refresh rate (host/screenbeat.cpp).
#pragma once

#include <windows.h>

#include <vector>

namespace vicious::gpu {

// The active ones, each a way from a desktop to a screen; none where Windows
// gives no answer.
std::vector<DISPLAYCONFIG_PATH_INFO> screen_paths();
// Whether `path` shows the desktop `device` (MONITORINFOEXW's szDevice).
bool screen_shows(const DISPLAYCONFIG_PATH_INFO& path, const wchar_t* device);

}  // namespace vicious::gpu
