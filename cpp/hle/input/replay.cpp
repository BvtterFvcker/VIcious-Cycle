// Scripted gamepad input, VICIOUS_INPUT_SCRIPT=<path>: timed steps that
// press host pad slot 0's buttons, sticks and triggers, for runs nobody
// plays. Slot 0 is then always connected: the script's state on top of the
// host pad there (buttons added, a stick or trigger the script sets taking
// its value), or the script's alone with none there. The steps run in the
// poll thread, so a reading is made per change of the merged state.
//
// One step a line, `#` starts a comment:
//
//   <when> <what>
//   <when>: <seconds>s since the process started | f<frame> (frames begun)
//   <what>: press <button> [<ms>]   down, held <ms> (150), up
//           down <button> | up <button>
//           stick <l|r> <x> <y>     -1 to 1, up positive; held until the
//                                   next; 0 0 hands it back to the host
//           trigger <l|r> <v>       0 to 1; 0 hands it back to the host
//
// Buttons: A, B, X, Y, MENU, VIEW, UP, DOWN, LEFT, RIGHT, LEFT_SHOULDER,
// RIGHT_SHOULDER, LEFT_STICK, RIGHT_STICK (any case). Each step happens
// once, at the first poll at or after its moment; steps due at the same
// poll happen in file order. A bad line refuses the whole script.
#include <windows.h>

#include <charconv>
#include <chrono>
#include <cmath>
#include <limits>
#include <vector>

#include "bridge/hle.h"
#include "hle/common.h"
#include "hle/input/input.h"
#include "hle/gpuside.h"

namespace vicious::hle::input {
namespace {

constexpr std::string_view kTarget = "gameinput_script";

using Clock = std::chrono::steady_clock;

constexpr std::pair<const char*, uint32_t> kButtons[14] = {
    {"A", A},
    {"B", B},
    {"X", X},
    {"Y", Y},
    {"MENU", MENU},
    {"VIEW", VIEW},
    {"UP", UP},
    {"DOWN", DOWN},
    {"LEFT", LEFT},
    {"RIGHT", RIGHT},
    {"LEFT_SHOULDER", LEFT_SHOULDER},
    {"RIGHT_SHOULDER", RIGHT_SHOULDER},
    {"LEFT_STICK", LEFT_STICK},
    {"RIGHT_STICK", RIGHT_STICK},
};

constexpr uint64_t kPressMs = 150;

enum class Kind { Press, Down, Up, Stick, Trigger };

struct Step {
    // At `seconds` since the process started, or at frame `frame`.
    bool by_frame = false;
    double seconds = 0;
    uint64_t frame = 0;
    Kind kind = Kind::Press;
    uint32_t bit = 0;
    uint64_t held_ms = 0;
    // Left (0) or right (1); x, y or the trigger's level in `x`.
    size_t side = 0;
    float x = 0, y = 0;
};

std::string button_name(uint32_t bit) {
    for (const auto& [name, b] : kButtons)
        if (b == bit) return name;
    return "?";
}

std::string display(float v) { return display_f32(v); }

std::string describe(const Step& s) {
    const char* side = s.side == 0 ? "l" : "r";
    switch (s.kind) {
        case Kind::Press: return "press " + button_name(s.bit) + " " + std::to_string(s.held_ms) + " ms";
        case Kind::Down: return "down " + button_name(s.bit);
        case Kind::Up: return "up " + button_name(s.bit);
        case Kind::Stick: return std::string("stick ") + side + " " + display(s.x) + " " + display(s.y);
        case Kind::Trigger: return std::string("trigger ") + side + " " + display(s.x);
    }
    return "";
}

template <class F>
std::optional<F> parse_float(std::string_view s) {
    if (!s.empty() && s[0] == '+') {
        s.remove_prefix(1);
        if (!s.empty() && (s[0] == '+' || s[0] == '-')) return std::nullopt;
    }
    if (s.empty()) return std::nullopt;
    F v{};
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v, std::chars_format::general);
    if (r.ec != std::errc() || r.ptr != s.data() + s.size()) {
        // "infinity" and "inf" are read too, in any case.
        const std::string lower = ascii_lower(s[0] == '-' ? s.substr(1) : s);
        if (lower == "inf" || lower == "infinity")
            return s[0] == '-' ? -std::numeric_limits<F>::infinity() : std::numeric_limits<F>::infinity();
        if (lower == "nan") return std::numeric_limits<F>::quiet_NaN();
        return std::nullopt;
    }
    return v;
}

// Sets the step's moment, or why the word is none.
std::optional<std::string> when(std::string_view word, Step& step) {
    if (!word.empty() && word[0] == 'f') {
        const auto frame = parse_unsigned(word.substr(1));
        if (!frame) return "bad frame `" + std::string(word) + "`";
        step.by_frame = true;
        step.frame = *frame;
        return std::nullopt;
    }
    if (!word.empty() && word.back() == 's') {
        const auto s = parse_float<double>(word.substr(0, word.size() - 1));
        // Duration::try_from_secs_f64: finite and below 2^64 seconds.
        if (!s || !(*s >= 0.0) || !std::isfinite(*s) || *s >= 18446744073709551616.0)
            return "bad time `" + std::string(word) + "`";
        step.seconds = *s;
        return std::nullopt;
    }
    return "`" + std::string(word) + "` is no time (`<seconds>s` or `f<frame>`)";
}

std::optional<uint32_t> button(std::string_view word, std::string& why) {
    for (const auto& [name, bit] : kButtons)
        if (equal_ignoring_ascii_case(name, word)) return bit;
    why = "unknown button `" + std::string(word) + "`";
    return std::nullopt;
}

std::optional<size_t> side(std::string_view word, std::string& why) {
    if (word == "l" || word == "L") return 0;
    if (word == "r" || word == "R") return 1;
    why = "`" + std::string(word) + "` is neither l nor r";
    return std::nullopt;
}

std::optional<float> level(std::string_view word, float low, std::string& why) {
    const auto v = parse_float<float>(word);
    if (v && *v >= low && *v <= 1.0f) return v;
    why = "`" + std::string(word) + "` is not a number from " + display(low) + " to 1";
    return std::nullopt;
}

// Sets what the step does, or why the words are none.
std::optional<std::string> what(const std::vector<std::string_view>& w, Step& step) {
    std::string why;
    const size_t n = w.size();
    if (n >= 1 && w[0] == "press" && (n == 2 || n == 3)) {
        step.kind = Kind::Press;
        step.held_ms = kPressMs;
        if (n == 3) {
            const auto ms = parse_unsigned(w[2]);
            if (!ms || *ms == 0) return "`" + std::string(w[2]) + "` is no hold in milliseconds";
            step.held_ms = *ms;
        }
        const auto b = button(w[1], why);
        if (!b) return why;
        step.bit = *b;
        return std::nullopt;
    }
    if (n == 2 && (w[0] == "down" || w[0] == "up")) {
        step.kind = w[0] == "down" ? Kind::Down : Kind::Up;
        const auto b = button(w[1], why);
        if (!b) return why;
        step.bit = *b;
        return std::nullopt;
    }
    if (n == 4 && w[0] == "stick") {
        step.kind = Kind::Stick;
        const auto s = side(w[1], why);
        if (!s) return why;
        const auto x = level(w[2], -1.0f, why);
        if (!x) return why;
        const auto y = level(w[3], -1.0f, why);
        if (!y) return why;
        step.side = *s, step.x = *x, step.y = *y;
        return std::nullopt;
    }
    if (n == 3 && w[0] == "trigger") {
        step.kind = Kind::Trigger;
        const auto s = side(w[1], why);
        if (!s) return why;
        const auto v = level(w[2], 0.0f, why);
        if (!v) return why;
        step.side = *s, step.x = *v;
        return std::nullopt;
    }
    return "not a step (press, down, up, stick, trigger)";
}

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }

// The steps of a script, or the first bad line (from 1) and what is wrong.
bool parse(const std::string& text, std::vector<Step>& steps, size_t& bad_line, std::string& why) {
    size_t start = 0, number = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string_view line(text.data() + start, end - start);
        start = end + 1;
        ++number;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        line = line.substr(0, line.find('#'));
        std::vector<std::string_view> words;
        for (size_t i = 0; i < line.size();) {
            while (i < line.size() && is_space(line[i])) ++i;
            const size_t from = i;
            while (i < line.size() && !is_space(line[i])) ++i;
            if (i > from) words.push_back(line.substr(from, i - from));
        }
        if (words.empty()) continue;
        Step step;
        std::optional<std::string> wrong = when(words[0], step);
        if (!wrong) wrong = what(std::vector<std::string_view>(words.begin() + 1, words.end()), step);
        if (wrong) {
            bad_line = number;
            why = *wrong;
            return false;
        }
        steps.push_back(step);
    }
    return true;
}

// The host's input with the script's pad on host slot 0.
class Scripted final : public Source {
public:
    Scripted(std::unique_ptr<Source> host, Clock::time_point started, std::vector<Step> steps)
        : host_(std::move(host)), started_(started), pending_(std::move(steps)) {}

    std::optional<PadState> pad(size_t slot) override {
        const std::optional<PadState> host = host_->pad(slot);
        if (slot != 0) return host;
        advance();
        return over(host.value_or(PadState{}));
    }
    Keys keys() override { return host_->keys(); }
    Rumbler rumbler() override { return host_->rumbler(); }

private:
    // Brings the script up to now: releases first, so a press made in this
    // poll is seen down by at least one reading.
    void advance() {
        const Clock::time_point now = Clock::now();
        std::erase_if(releases_, [&](const std::pair<Clock::time_point, uint32_t>& r) {
            const bool due = r.first <= now;
            if (due) buttons_ &= ~r.second;
            return due;
        });
        if (pending_.empty()) return;
        const double elapsed =
            now > started_ ? std::chrono::duration<double>(now - started_).count() : 0.0;
        const uint64_t frame = gpu::frame();
        std::vector<Step> due, left;
        for (const Step& s : pending_) ((s.by_frame ? frame >= s.frame : elapsed >= s.seconds) ? due : left).push_back(s);
        pending_ = std::move(left);
        for (const Step& step : due) {
            log(Level::Debug, kTarget,
                "input script: frame " + std::to_string(frame) + ", " + fixed(elapsed, 1) + " s: " + describe(step));
            switch (step.kind) {
                case Kind::Press:
                    buttons_ |= step.bit;
                    releases_.emplace_back(now + std::chrono::milliseconds(step.held_ms), step.bit);
                    break;
                case Kind::Down: buttons_ |= step.bit; break;
                case Kind::Up: buttons_ &= ~step.bit; break;
                case Kind::Stick:
                    sticks_[step.side] =
                        step.x != 0.0f || step.y != 0.0f ? std::optional(std::pair(step.x, step.y)) : std::nullopt;
                    break;
                case Kind::Trigger:
                    triggers_[step.side] = step.x != 0.0f ? std::optional(step.x) : std::nullopt;
                    break;
            }
        }
    }

    // The host pad with the script's state on top.
    PadState over(const PadState& pad) const {
        const auto [left_x, left_y] = sticks_[0].value_or(std::pair(pad.left_x, pad.left_y));
        const auto [right_x, right_y] = sticks_[1].value_or(std::pair(pad.right_x, pad.right_y));
        PadState out;
        out.buttons = pad.buttons | buttons_;
        out.left_trigger = triggers_[0].value_or(pad.left_trigger);
        out.right_trigger = triggers_[1].value_or(pad.right_trigger);
        out.left_x = left_x;
        out.left_y = left_y;
        out.right_x = right_x;
        out.right_y = right_y;
        return out;
    }

    std::unique_ptr<Source> host_;
    Clock::time_point started_;
    // Steps still to happen, in file order.
    std::vector<Step> pending_;
    uint32_t buttons_ = 0;
    // A press's release: when, and the button.
    std::vector<std::pair<Clock::time_point, uint32_t>> releases_;
    std::optional<std::pair<float, float>> sticks_[2];
    std::optional<float> triggers_[2];
};

// When the process was created; the script's seconds count from it.
Clock::time_point process_start() {
    FILETIME created{}, exited{}, kernel{}, user{};
    const BOOL ok = GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    const Clock::time_point now = Clock::now();
    FILETIME wall{};
    GetSystemTimePreciseAsFileTime(&wall);
    // FILETIME: 100 ns units since 1601.
    const uint64_t c = (uint64_t(created.dwHighDateTime) << 32) | created.dwLowDateTime;
    const uint64_t w = (uint64_t(wall.dwHighDateTime) << 32) | wall.dwLowDateTime;
    if (ok && c != 0 && w >= c) {
        const auto age = std::chrono::nanoseconds((w - c) * 100);
        if (now.time_since_epoch() >= age) return now - std::chrono::duration_cast<Clock::duration>(age);
    }
    log(Level::Warn, kTarget, "input script: no process start time; seconds count from now");
    return now;
}

// A whole file's bytes as UTF-8 text, or the error as the log says it.
bool read_text(const std::wstring& path, std::string& text, std::string& error) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = os_error_text(GetLastError());
        return false;
    }
    text.clear();
    char buf[65536];
    DWORD got = 0;
    bool ok = true;
    while (true) {
        if (!ReadFile(file, buf, sizeof buf, &got, nullptr)) {
            error = os_error_text(GetLastError());
            ok = false;
            break;
        }
        if (got == 0) break;
        text.append(buf, got);
    }
    CloseHandle(file);
    if (ok && !text.empty() &&
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), int(text.size()), nullptr, 0) == 0) {
        error = "stream did not contain valid UTF-8";
        ok = false;
    }
    return ok;
}

}  // namespace

std::optional<float> parse_f32(std::string_view s) { return parse_float<float>(s); }
std::optional<double> parse_f64(std::string_view s) { return parse_float<double>(s); }

// The shortest text that reads back the same, never with an exponent.
std::string display_f32(float v) {
    if (std::isnan(v)) return "NaN";
    if (std::isinf(v)) return v < 0 ? "-inf" : "inf";
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed);
    return std::string(buf, r.ptr);
}

// The shortest text that reads back the same, ".0" on a whole number, an
// exponent below 1e-5 and from 1e16.
std::string debug_f64(double v) {
    if (std::isnan(v)) return "NaN";
    if (std::isinf(v)) return v < 0 ? "-inf" : "inf";
    char buf[64];
    const double a = std::fabs(v);
    const bool exp = a != 0.0 && (a < 1e-5 || a >= 1e16);
    const auto r = std::to_chars(buf, buf + sizeof buf, v, exp ? std::chars_format::scientific : std::chars_format::fixed);
    std::string s(buf, r.ptr);
    if (exp) {
        const size_t e = s.find('e');
        std::string mant = s.substr(0, e), ex = s.substr(e + 1);
        bool neg = false;
        if (!ex.empty() && (ex[0] == '+' || ex[0] == '-')) {
            neg = ex[0] == '-';
            ex.erase(0, 1);
        }
        while (ex.size() > 1 && ex[0] == '0') ex.erase(0, 1);
        return mant + "e" + (neg ? "-" : "") + ex;
    }
    if (s.find('.') == std::string::npos) s += ".0";
    return s;
}

// The host's input, with the script VICIOUS_INPUT_SCRIPT names played on
// slot 0; the host's alone when it is unset, unreadable or has a bad line.
std::unique_ptr<Source> script_wrap(std::unique_ptr<Source> host) {
    const std::wstring path = env_wide(L"VICIOUS_INPUT_SCRIPT");
    if (path.empty()) return host;
    const std::string shown = utf8(path);
    std::string text, error;
    if (!read_text(path, text, error)) {
        log(Level::Warn, kTarget, "input script: not read, none is played path=" + shown + " e=" + error);
        return host;
    }
    std::vector<Step> steps;
    size_t line = 0;
    std::string why;
    if (!parse(text, steps, line, why)) {
        log(Level::Warn, kTarget,
            "input script: refused, none is played: " + why + " path=" + shown + " line=" + std::to_string(line));
        return host;
    }
    const Clock::time_point started = process_start();
    log(Level::Info, kTarget,
        "input script: played on pad slot 0, which is connected from now on path=" + shown +
            " steps=" + std::to_string(steps.size()) +
            " process_age_s=" + fixed(std::chrono::duration<double>(Clock::now() - started).count(), 1));
    return std::make_unique<Scripted>(std::move(host), started, std::move(steps));
}

// For the test: a script's steps as the debug line writes each, or the bad
// line and why.
std::string script_parsed(const std::string& text) {
    std::vector<Step> steps;
    size_t line = 0;
    std::string why;
    if (!parse(text, steps, line, why)) return "refused line=" + std::to_string(line) + " " + why;
    std::string out;
    for (const Step& s : steps) {
        out += s.by_frame ? "f" + std::to_string(s.frame) : fixed(s.seconds, 3) + "s";
        out += " " + describe(s) + "; ";
    }
    return out;
}

}  // namespace vicious::hle::input
