// MFG Unlocker (github.com/dashdogy/MFG-Unlocker, MIT; someone else's mod,
// not part of vicious and not shipped with it): DLSS multi frame generation
// on RTX 40, DLSS frame generation on RTX 30 and 20, and XeSS multi frame
// generation on other cards, through the title's Streamline frame
// generation. The player puts its release's MFGUnlocker.dll in bin\mfg; it is
// loaded here under its own name, before the title makes its device or
// Streamline loads, as Windows would load it in place of winmm.dll beside a
// game.
//
// Loaded, it does what mfgunlock.cpp (vicious's own RTX 40 unlock) does and
// more, so that one stands aside: two changes to the same branch of NVIDIA's
// model would not agree.
//
// It keeps its settings and logs beside vicious.exe (RTX40MFG-UI.ini,
// RTXMFG-*.log). Its menu key is Backspace, a key of the keyboard layout
// (bindings.ini), so where the player has not picked one it is set to F7
// before the load (mfgparts.h, with its test).
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "bridge/gpupresent.h"
#include "gpu/common.h"
#include "gpu/host/sidecar.h"
#include "gpu/present/mfgparts.h"

namespace vicious::gpu::present {
namespace {

using vicious::gpu::Level;
namespace fs = std::filesystem;

constexpr std::string_view TARGET = "vicious_gpu::mfg_unlocker";

// The release's file name.
constexpr const wchar_t* DLL = L"MFGUnlocker.dll";
// Its settings file, beside the program that loads it.
constexpr const wchar_t* SETTINGS = L"RTX40MFG-UI.ini";

// What became of it at the start.
enum class Start {
    Off,      // turned off (the settings menu, MFG Unlocker)
    Missing,  // not in bin\mfg (at: where it was looked for)
    Loaded,   // at: the DLL
    Failed,   // at: the DLL; code: Windows' error code
};

struct Started {
    Start kind;
    fs::path at;
    uint32_t code = 0;
};

std::once_flag START_ONCE;
std::atomic<bool> STARTED{false};
Started START{Start::Off, {}, 0};
std::atomic<bool> LOADED{false};

// The menu's choice since the start, for the next one: 0 none made, 1 off, 2
// on, 3 default.
std::atomic<uint8_t> NEXT{0};

std::wstring widen(std::string_view text) {
    if (text.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    std::wstring out(size_t(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), out.data(), n);
    return out;
}

std::string narrow(std::wstring_view text) {
    if (text.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::string shown(const fs::path& path) { return narrow(path.native()); }

bool is_file(const fs::path& path) {
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}

// The folder of the program.
std::optional<fs::path> exe_dir() {
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD got = GetModuleFileNameW(nullptr, buffer.data(), DWORD(buffer.size()));
        if (got == 0) return std::nullopt;
        if (got < buffer.size()) {
            buffer.resize(got);
            const fs::path exe(buffer);
            if (!exe.has_parent_path()) return std::nullopt;
            return exe.parent_path();
        }
        if (buffer.size() >= 32768) return std::nullopt;
        buffer.resize(buffer.size() * 2);
    }
}

// bin\mfg\MFGUnlocker.dll, beside the program.
std::optional<fs::path> default_place() {
    const auto dir = exe_dir();
    if (!dir) return std::nullopt;
    return *dir / L"mfg" / DLL;
}

// The DLL: VICIOUS_MFG_UNLOCKER_DLL, else mfg\ beside the program, else
// beside its folder (the profiling build runs from bin\tracy).
std::optional<fs::path> find() {
    const std::string named = vicious::gpu::env("VICIOUS_MFG_UNLOCKER_DLL");
    if (!named.empty()) {
        const fs::path p(widen(named));
        return is_file(p) ? std::optional<fs::path>(p) : std::nullopt;
    }
    const auto dir = exe_dir();
    if (!dir) return std::nullopt;
    const fs::path here = *dir / L"mfg" / DLL;
    if (is_file(here)) return here;
    if (dir->has_parent_path() && dir->parent_path() != *dir) {
        const fs::path up = dir->parent_path() / L"mfg" / DLL;
        if (is_file(up)) return up;
    }
    return std::nullopt;
}

// Loads it for good; Windows' error code if not.
std::optional<uint32_t> load(const fs::path& dll) {
    // A full path; the module stays loaded for the run.
    HMODULE module = LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module) return uint32_t(GetLastError());
    return std::nullopt;
}

// Sets its menu key to F7 in `ini` where no key is there yet (Backspace, its
// default, is a key of the keyboard layout). A key the player picked in its
// menu stays.
void menu_key(const fs::path& ini) {
    std::string text;
    {
        std::ifstream in(ini, std::ios::binary);
        if (in) text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    const auto changed = vicious::gpu::present::mfg::with_menu_key(text);
    if (!changed) return;
    // Made anew (or emptied) and written whole, as std::fs::write does.
    DWORD error = 0;
    HANDLE file = CreateFileW(ini.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = GetLastError();
    } else {
        DWORD wrote = 0;
        if (!WriteFile(file, changed->data(), DWORD(changed->size()), &wrote, nullptr) || wrote != changed->size())
            error = GetLastError();
        CloseHandle(file);
    }
    if (error == 0) {
        vicious::gpu::logf(Level::Info, TARGET, "MFG Unlocker: its menu key set to F7 in {}", shown(ini));
    } else {
        vicious::gpu::logf(Level::Warn, TARGET, "MFG Unlocker: {} not written ({}); its menu key stays Backspace", shown(ini),
                           vicious::gpu::host::os_error_text(error));
    }
}

// How it stands in this run.
std::string now_status() {
    if (!STARTED.load(std::memory_order_acquire)) return {};
    switch (START.kind) {
    case Start::Off: return "Off: not loaded in this run.";
    case Start::Missing:
        return std::format(
            "Not there: put MFGUnlocker.dll from its releases (github.com/dashdogy/MFG-Unlocker) at {}, then start again.",
            shown(START.at));
    case Start::Loaded:
        if (!vicious_gpu_streamline_active()) {
            std::string why;
            const int32_t has = vicious_gpu_streamline_status(
                [](void* ctx, const uint8_t* text, size_t len) {
                    static_cast<std::string*>(ctx)->assign(reinterpret_cast<const char*>(text), len);
                },
                &why);
            return std::format("Loaded ({}), but Streamline is not set up ({}): it has nothing to work through.",
                               shown(START.at), has ? why : std::string("not yet"));
        }
        return "Loaded: Frame generator dlss, then 3x and up in Frame generation. F7 opens its own menu.";
    case Start::Failed:
        return std::format("{} did not load (Windows error {}); see the run's log.", shown(START.at), START.code);
    }
    return {};
}

void say(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx, std::string_view text) {
    if (sink) sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

}  // namespace
}  // namespace vicious::gpu::present

using namespace vicious::gpu::present;
using vicious::gpu::Level;

extern "C" int32_t vicious_gpu_mfg_unlocker_loaded(void) { return LOADED.load(std::memory_order_relaxed) ? 1 : 0; }

extern "C" void vicious_gpu_mfg_unlocker_start(int32_t on) {
    if (STARTED.load(std::memory_order_acquire)) {
        NEXT.store(on == 0 ? 1 : on > 0 ? 2 : 3, std::memory_order_relaxed);
        return;
    }
    std::call_once(START_ONCE, [on] {
        Started s{Start::Off, {}, 0};
        if (on == 0) {
            vicious::gpu::log(Level::Info, TARGET, "MFG Unlocker: off (the settings menu), not loaded");
        } else if (const auto dll = find(); !dll) {
            const fs::path at = default_place().value_or(fs::path(L"bin\\mfg") / DLL);
            if (on > 0)
                vicious::gpu::logf(Level::Warn, TARGET, "MFG Unlocker: on, but there is no {}; running without it",
                                   shown(at));
            s = Started{Start::Missing, at, 0};
        } else {
            if (const auto dir = exe_dir()) menu_key(*dir / SETTINGS);
            if (const auto code = load(*dll)) {
                vicious::gpu::logf(Level::Warn, TARGET, "MFG Unlocker: did not load; running without it dll={} code={}",
                                   shown(*dll), *code);
                s = Started{Start::Failed, *dll, *code};
            } else {
                LOADED.store(true, std::memory_order_relaxed);
                vicious::gpu::logf(Level::Info, TARGET,
                                   "MFG Unlocker: loaded; vicious's own RTX 40 unlock stands aside dll={}", shown(*dll));
                const std::string line = std::format("mfg unlocker   loaded ({}); F7 opens its menu\n", shown(*dll));
                std::fputs(line.c_str(), stdout);
                std::fflush(stdout);
                s = Started{Start::Loaded, *dll, 0};
            }
        }
        START = std::move(s);
        STARTED.store(true, std::memory_order_release);
    });
}

extern "C" void vicious_gpu_mfg_unlocker_ensure_started(void) {
    if (STARTED.load(std::memory_order_acquire)) return;
    // (Streamline wakes before settings file is read: pick comes through the variable.)
    vicious_gpu_mfg_unlocker_start(vicious::gpu::env("VICIOUS_MFG_UNLOCKER") == "on" ? 1 : 0);
}

extern "C" void vicious_gpu_mfg_unlocker_status(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx) {
    const std::string now = now_status();
    switch (NEXT.load(std::memory_order_relaxed)) {
    case 0: say(sink, ctx, now); break;
    case 1: say(sink, ctx, std::format("{} Next start: off.", now)); break;
    default: say(sink, ctx, std::format("{} Next start: loaded if it is in bin\\mfg.", now)); break;
    }
}
