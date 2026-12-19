// Step switches (steps.h).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mutex>
#include <string>
#include <unordered_map>

#include "core/log.h"
#include "core/steps.h"

namespace vicious::core {

namespace {

constexpr std::string_view TARGET = "vicious::steps";

// On unless the variable is set to 0 or off (any case, spaces around ignored).
bool switch_on(const std::string& name) {
    char value[16] = {};
    const DWORD got = GetEnvironmentVariableA(name.c_str(), value, DWORD(sizeof value));
    if (got == 0 || got >= sizeof value) return true;  // unset, or too long to be 0 / off
    std::string v(value, got);
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!v.empty() && space(v.back())) v.pop_back();
    size_t a = 0;
    while (a < v.size() && space(v[a])) ++a;
    v.erase(0, a);
    for (char& c : v)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return v != "0" && v != "off";
}

// "8.7r" -> "VICIOUS_STEP_8_7R".
std::string step_switch(std::string_view step) {
    std::string name = "VICIOUS_STEP_";
    for (const char c : step) name += c == '.' ? '_' : (c >= 'a' && c <= 'z') ? char(c - 'a' + 'A') : c;
    return name;
}

}  // namespace

bool step_on(std::string_view step, std::string_view piece, std::string_view what) {
    static std::mutex lock;
    static std::unordered_map<std::string, bool> known;
    std::string key(piece);
    std::lock_guard g(lock);
    if (const auto it = known.find(key); it != known.end()) return it->second;
    const std::string step_name = step_switch(step);
    const bool step_set = switch_on(step_name);
    const bool piece_set = switch_on(key);
    const bool on = step_set && piece_set;
    known.emplace(std::move(key), on);
    if (what.empty()) return on;
    std::string line = "step ";
    line += step;
    line += ": ";
    line += what;
    line += " (";
    line += piece;
    line += ", all of the step: ";
    line += step_name;
    line += ") on=";
    line += on ? "true" : "false";
    if (!step_set) line += " (the step's switch is off)";
    log_line(Area::Full, 3, TARGET, line);
    return on;
}

}  // namespace vicious::core
