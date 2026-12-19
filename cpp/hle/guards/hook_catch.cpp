// VICIOUS_HOOK_CATCH=report|1 (off by default): a failure inside our part of
// a hook in the title's code is caught where it happens, named and counted,
// instead of running into the hook's boundary (which ends the process).
//
// The wrappers sit around OUR part of a hook only, never around a call into
// title code. The hooks use guard() (guards.h) around C++ exceptions, which
// reports here.
//
// What happens on a caught failure, by mode:
// - unset: it goes on and ends the process at the hook's boundary exactly as
//   before; one line names the hook first.
// - report: the same, and the line says report.
// - 1: one line per hook (the first time), the count, and the hook falls back
//   to the title's own behaviour (our part skipped, the title's function
//   still called). A function we replace whole has no title behaviour to
//   fall back to: it is named and counted, then goes on in every mode.
//
// Must be zero in a healthy run: hook_panics_caught (the `hook guard:`
// summary line, every 60 s while the switch is set, at exit, and in crash
// reports). Non-zero is a bug to fix, not to hide.
//
// Also the guards' shared helpers (guards.h).
#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>

#include "hle/guards/guards.h"
#include "hle/input/input.h"
#include "bridge/gpustall.h"
#include "hle/threadname.h"

namespace vicious::hle::guards {

// ---- shared helpers ----

uint64_t tsc_per_us() {
    const uint64_t t0 = tsc();
    const auto i0 = std::chrono::steady_clock::now();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const uint64_t us = uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - i0).count());
    const uint64_t per = (tsc() - t0) / (us ? us : 1);
    return per ? per : 1;
}

std::string ex(uint64_t a, uint64_t base, uint64_t size) {
    return a >= base && a < base + size ? hex(a - base + kPreferred) : hex(a);
}

std::string hex_bytes(const uint8_t* b, size_t n) {
    std::string out;
    char t[4];
    for (size_t i = 0; i < n; ++i) {
        std::snprintf(t, sizeof t, "%02x", b[i]);
        if (i) out += ' ';
        out += t;
    }
    return out;
}

std::string list_bytes(const uint8_t* b, size_t n) {
    std::string out = "[";
    char t[4];
    for (size_t i = 0; i < n; ++i) {
        std::snprintf(t, sizeof t, "%02x", b[i]);
        if (i) out += ", ";
        out += t;
    }
    return out + "]";
}

bool safe_read(uint64_t at, void* out, size_t n) {
    SIZE_T got = 0;
    // The kernel reads; an unmapped page fails the call, not us.
    const BOOL ok = ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), out, n, &got);
    return ok != 0 && got == n;
}

std::optional<std::string> env_raw(const char* name) {
    const std::wstring wide_name(name, name + std::strlen(name));
    const DWORD need = GetEnvironmentVariableW(wide_name.c_str(), nullptr, 0);
    if (need == 0) return std::nullopt;
    std::wstring value(need, L'\0');
    const DWORD got = GetEnvironmentVariableW(wide_name.c_str(), value.data(), need);
    if (got >= need) return std::nullopt;
    value.resize(got);
    // Not Unicode (an unpaired surrogate): as if unset.
    for (size_t i = 0; i < value.size(); ++i) {
        const wchar_t c = value[i];
        if (c >= 0xD800 && c <= 0xDBFF) {
            if (i + 1 < value.size() && value[i + 1] >= 0xDC00 && value[i + 1] <= 0xDFFF) {
                ++i;
                continue;
            }
            return std::nullopt;
        }
        if (c >= 0xDC00 && c <= 0xDFFF) return std::nullopt;
    }
    return utf8(value);
}

std::string trimmed_copy(std::string_view s) {
    const auto space = [](char c) { return c == ' ' || (c >= '\t' && c <= '\r'); };
    size_t a = 0, b = s.size();
    while (a < b && space(s[a])) ++a;
    while (b > a && space(s[b - 1])) --b;
    return std::string(s.substr(a, b - a));
}

void say(Level level, std::string_view target, const std::string& text) {
    std::fprintf(stderr, "%s\n", text.c_str());
    std::fflush(stderr);
    log(level, target, text);
}

std::vector<std::string> differences(uintptr_t base, size_t size, std::span<const Check> checks) {
    std::vector<std::string> bad;
    for (const Check& c : checks) {
        const uint64_t at = uint64_t(c.rva) + kPreferred;
        if (c.rva + c.bytes.size() > size) {
            bad.push_back(hex(at) + " (" + c.what + "): outside the image");
            continue;
        }
        const auto* got = reinterpret_cast<const uint8_t*>(base + c.rva);
        if (std::memcmp(got, c.bytes.data(), c.bytes.size()) != 0)
            bad.push_back(hex(at) + " (" + c.what + "): " + list_bytes(got, c.bytes.size()) + ", wanted " +
                          list_bytes(c.bytes.data(), c.bytes.size()));
    }
    return bad;
}

// ---- the hook guard ----

namespace {

constexpr std::string_view kTarget = "hookguard";

std::atomic<uint64_t> caught_n{0};
std::atomic<uint64_t> fell_back{0};
// Per hook: its name and its count (only touched on the failure path).
std::mutex by_hook_lock;
std::vector<std::pair<std::string, uint64_t>> by_hook;

std::string by_hook_text() {
    std::unique_lock g(by_hook_lock, std::try_to_lock);
    if (!g.owns_lock()) return "(busy)";
    if (by_hook.empty()) return "-";
    std::string out;
    for (const auto& [h, c] : by_hook) {
        if (!out.empty()) out += ", ";
        out += h + " " + std::to_string(c);
    }
    return out;
}

const char* mode_value(CatchMode m) {
    switch (m) {
    case CatchMode::Report: return "report";
    case CatchMode::Act: return "1";
    default: return "unset";
    }
}

void at_crt_exit() {
    try {
        exit_summary();
    } catch (...) {
    }
}

}  // namespace

CatchMode parse_catch(std::string_view v) {
    const std::string t = trimmed_copy(v);
    if (t == "report") return CatchMode::Report;
    if (t == "1" || t == "on") return CatchMode::Act;
    return CatchMode::Off;
}

CatchMode catch_mode() {
    static const CatchMode m = parse_catch(env_raw("VICIOUS_HOOK_CATCH").value_or(""));
    return m;
}

bool caught(std::string_view name, std::string_view message, bool can_fall_back) {
    const uint64_t n = caught_n.fetch_add(1, std::memory_order_relaxed) + 1;
    bool first = true;
    {
        std::lock_guard g(by_hook_lock);
        for (auto& [h, c] : by_hook)
            if (h == name) {
                ++c;
                first = false;
                break;
            }
        if (first) by_hook.emplace_back(std::string(name), 1);
    }
    const CatchMode mode = catch_mode();
    const bool falls_back = mode == CatchMode::Act && can_fall_back;
    if (first || !falls_back) {
        const char* what =
            !can_fall_back ? "a function replaced whole has no title behaviour to fall back to: the panic goes on and ends the process"
            : mode == CatchMode::Act
                ? "VICIOUS_HOOK_CATCH=1: our part skipped, the title's own behaviour goes on (said once per hook)"
            : mode == CatchMode::Report
                ? "VICIOUS_HOOK_CATCH=report: the panic goes on and ends the process (as without the switch)"
                : "VICIOUS_HOOK_CATCH unset: the panic goes on and ends the process";
        say(Level::Error, kTarget,
            "hook guard: hook_panics_caught " + std::to_string(n) + ": a panic in hook `" + std::string(name) +
                "`: " + std::string(message) + "; " + what);
    }
    if (falls_back) {
        fell_back.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    return false;
}

std::string catch_text() {
    return "MUST BE 0: hook_panics_caught " + std::to_string(caught_n.load(std::memory_order_relaxed)) +
           " (fell back " + std::to_string(fell_back.load(std::memory_order_relaxed)) + "; by hook: " +
           by_hook_text() + "); after-call routines' panics " +
           std::to_string(vicious_loader_after_routine_panics()) + ", unpaired after-call returns " +
           std::to_string(vicious_loader_after_unpaired()) + " (loader after.cpp) | VICIOUS_HOOK_CATCH=" +
           mode_value(catch_mode());
}

void catch_start() {
    static std::once_flag once;
    std::call_once(once, [] {
        const CatchMode mode = catch_mode();
        if (mode != CatchMode::Off) {
            log(Level::Info, kTarget,
                std::string("hook guard (VICIOUS_HOOK_CATCH=") + (mode == CatchMode::Act ? "1" : "report") +
                    "): panics in hook bodies are caught, named and counted" +
                    (mode == CatchMode::Act ? ", and the hook falls back to the title's own behaviour"
                                            : " (report: then they end the process as before)") +
                    "; a `hook guard:` line every 60 s and at exit");
            std::thread([] {
                vicious::hle::thread_name("vicious-hook-guard", 18);
                while (true) {
                    std::this_thread::sleep_for(std::chrono::seconds(60));
                    log(Level::Info, kTarget, "hook guard: " + catch_text());
                }
            }).detach();
        }
        // A CRT exit (the title's `exit`) runs these; a TerminateProcess end
        // does not (see exit_summary).
        std::atexit(&at_crt_exit);
        // Registered before the loader's exit function (which ends every
        // other thread first), so it runs after it; the graphics side
        // registers one at the first frame, which runs before it, and runs
        // this whole summary.
        vicious_gpu_stall_exit_summary_from([](void*) { at_crt_exit(); }, nullptr);
    });
}

void exit_summary() {
    static std::atomic<bool> done{false};
    if (done.exchange(true, std::memory_order_relaxed)) return;
    log(Level::Info, kTarget, "hook guard: summary at exit: " + catch_text());
    record_guard_at_exit();
    record_set_at_exit();
    jitter_guard_at_exit();
    stall_feed_at_exit();
    input::free_triggers_at_exit();
    vicious_gpu_stall_exit_summaries();
}

void crash_lines(const Line& line) {
    line("  hook guard: " + catch_text());
    record_guard_crash_line(line);
    record_set_crash_lines(line);
    jitter_guard_crash_line(line);
}

}  // namespace vicious::hle::guards

// ---- the C exports ----

extern "C" void vicious_hle_hook_catch_start(void) { vicious::hle::guards::catch_start(); }

extern "C" void vicious_hle_exit_summary(void) {
    try {
        vicious::hle::guards::exit_summary();
    } catch (...) {
    }
}

extern "C" void vicious_hle_hook_crash_lines(void (*each)(void* context, const char* text, size_t len), void* context) {
    vicious::hle::guards::crash_lines([&](const std::string& s) { each(context, s.data(), s.size()); });
}

// The record-set guards on the supported build (`known_build`): the record
// guard (VICIOUS_RECSET_GUARD) and the record-set check (VICIOUS_RECSET_CHECK).
// The record-set check's install also places the upscaler's jitter guard
// (VICIOUS_JITTER_GUARD), with the upscaler off the native path
// (VICIOUS_UPSCALER=off), and the screen effects' hook
// (VICIOUS_SCREEN_EFFECTS), which need the same image and build check.
extern "C" void vicious_hle_record_guard_install(uintptr_t base, size_t size, int32_t known_build) {
    vicious::hle::guards::record_guard_install(base, size, known_build != 0);
}

extern "C" void vicious_hle_record_set_install(uintptr_t base, size_t size, int32_t known_build) {
    vicious::hle::guards::record_set_install(base, size, known_build != 0);
    vicious::hle::guards::jitter_guard_install(base, size, known_build != 0);
    vicious::hle::guards::child_guard_install(base, size, known_build != 0);
    vicious::hle::guards::native_size_install(base, size, known_build != 0);
    vicious::hle::guards::screen_effects_install(base, size, known_build != 0);
    vicious::hle::guards::population_install(base, size, known_build != 0);
    vicious::hle::guards::field_of_view_install(base, size, known_build != 0);
}
