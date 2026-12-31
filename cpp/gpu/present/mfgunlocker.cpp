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

std::once_flag START_ONCE;
std::atomic<bool> STARTED{false};
std::atomic<bool> LOADED{false};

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

}  // Namespace
}  // Namespace vicious::gpu::present

using namespace vicious::gpu::present;
using vicious::gpu::Level;

extern "C" int32_t vicious_gpu_mfg_unlocker_loaded(void) { return LOADED.load(std::memory_order_relaxed) ? 1 : 0; }

extern "C" void vicious_gpu_mfg_unlocker_start(int32_t on) {
    if (STARTED.load(std::memory_order_acquire)) return;
    std::call_once(START_ONCE, [on] {
        if (on == 0) {
            vicious::gpu::log(Level::Info, TARGET, "MFG Unlocker: off (the settings menu), not loaded");
        } else if (const auto dll = find(); !dll) {
            if (on > 0)
                vicious::gpu::logf(Level::Warn, TARGET, "MFG Unlocker: on, but there is no {}; running without it",
                                   shown(default_place().value_or(fs::path(L"bin\\mfg") / DLL)));
        } else {
            if (const auto dir = exe_dir()) menu_key(*dir / SETTINGS);
            if (const auto code = load(*dll)) {
                vicious::gpu::logf(Level::Warn, TARGET, "MFG Unlocker: did not load; running without it dll={} code={}",
                                   shown(*dll), *code);
            } else {
                LOADED.store(true, std::memory_order_relaxed);
                vicious::gpu::logf(Level::Info, TARGET,
                                   "MFG Unlocker: loaded; vicious's own RTX 40 unlock stands aside dll={}", shown(*dll));
                const std::string line = std::format("mfg unlocker   loaded ({}); F7 opens its menu\n", shown(*dll));
                std::fputs(line.c_str(), stdout);
                std::fflush(stdout);
            }
        }
        STARTED.store(true, std::memory_order_release);
    });
}

extern "C" void vicious_gpu_mfg_unlocker_ensure_started(void) {
    if (STARTED.load(std::memory_order_acquire)) return;
    // (Streamline wakes before settings file is read: pick comes through the variable.)
    vicious_gpu_mfg_unlocker_start(vicious::gpu::env("VICIOUS_MFG_UNLOCKER") == "on" ? 1 : 0);
}
