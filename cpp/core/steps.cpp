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
#include "core/text.h"

namespace vicious::core {

namespace {

constexpr std::string_view TARGET = "vicious::steps";

// On unless the variable is set to 0 or off (case and the spaces around aside).
bool switch_on(const std::string& name) {
    char value[16] = {};
    const DWORD got = GetEnvironmentVariableA(name.c_str(), value, DWORD(sizeof value));
    if (got == 0 || got >= sizeof value) return true;  // unset, or too long to be 0 / off
    const std::string v = trimmed_lower({value, got});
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

bool step_on(std::string_view step) {
    static std::mutex lock;
    static std::unordered_map<std::string, bool> known;
    std::string key(step);
    std::lock_guard g(lock);
    if (const auto it = known.find(key); it != known.end()) return it->second;
    const std::string lever = step_switch(step);
    const bool on = switch_on(lever);
    known.emplace(std::move(key), on);
    if (!on) log_line(Area::Full, 3, TARGET, "step " + std::string(step) + " is off for this run (" + lever + ")");
    return on;
}

bool step_asked(std::string_view step) {
    const std::string lever = step_switch(step);
    char value[16] = {};
    const DWORD got = GetEnvironmentVariableA(lever.c_str(), value, DWORD(sizeof value));
    const std::string v = got == 0 || got >= sizeof value ? std::string() : trimmed_lower({value, got});
    const bool on = v == "1" || v == "on";
    if (on) log_line(Area::Full, 3, TARGET, "step " + std::string(step) + " is on for this run (" + lever + ")");
    return on;
}

}  // namespace vicious::core
