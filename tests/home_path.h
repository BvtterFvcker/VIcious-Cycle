// A path read from a per-PC file may start with %USERPROFILE% (the user's own
// folder, so the file names no account): expanded here.
#pragma once

#include <cstdlib>
#include <string>

inline std::string home_expanded(const std::string& p) {
    static const std::string KEY = "%USERPROFILE%";
    if (p.compare(0, KEY.size(), KEY) != 0) return p;
    char* home = nullptr;
    size_t n = 0;
    if (_dupenv_s(&home, &n, "USERPROFILE") != 0 || !home) return p;
    std::string out = std::string(home) + p.substr(KEY.size());
    std::free(home);
    return out;
}
