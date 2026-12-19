// vicious.exe: the program.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <filesystem>
#include <string>
#include <vector>

#include "app/cli.h"
#include "core/log.h"
#include "tools/tools.h"

// Read by the D3D12 loader: it loads this version of the Agility SDK runtime
// (D3D12Core.dll, d3d12SDKLayers.dll) from the folder named, relative to the
// exe, in place of the system's. Without that folder no device is made.
extern "C" {
__declspec(dllexport) extern const UINT D3D12SDKVersion = 620;
__declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";
}

namespace {

namespace fs = std::filesystem;

fs::path exe_path() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (n == 0) {
            return {};
        }
        if (n < path.size()) {
            path.resize(n);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

// PROJECT: the nearest folder at or above the exe's that holds the source
// tree's marker, .vicious-root. Empty when the exe runs from elsewhere.
fs::path project_folder() {
    std::error_code ec;
    for (fs::path dir = exe_path().parent_path(); !dir.empty(); dir = dir.parent_path()) {
        if (fs::is_regular_file(dir / L".vicious-root", ec)) {
            return dir;
        }
        if (dir == dir.root_path()) {
            break;
        }
    }
    return {};
}

// Sets an environment variable that is unset or empty; one the user set is
// left alone. The parts read the process environment, not the CRT's copy.
void set_when_unset(const wchar_t* name, const fs::path& value) {
    wchar_t probe[2];
    if (GetEnvironmentVariableW(name, probe, 2) == 0) {
        SetEnvironmentVariableW(name, value.c_str());
    }
}

// Whether the environment variable `name` is set to exactly `value`.
bool env_is(const wchar_t* name, const wchar_t* value) {
    wchar_t got[8];
    const DWORD n = GetEnvironmentVariableW(name, got, 8);
    return n > 0 && n < 8 && std::wstring(got, n) == value;
}

std::string utf8(const wchar_t* text) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) {
        return {};
    }
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), n, nullptr, nullptr);
    out.pop_back();
    return out;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    // Before any window: the process in the monitor's own pixels (per-monitor
    // DPI awareness, version 2). A process that declares nothing is given a
    // monitor and work area shrunk by Windows display scaling (125%, 150%), its
    // window is fitted to that, and the compositor stretches it back up: a
    // blurry picture. VICIOUS_DPI_AWARE=0 leaves the process as Windows starts
    // it; the window says which it got when it is made.
    if (!env_is(L"VICIOUS_DPI_AWARE", L"0")) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }

    // Saves, caches and the replacement shaders live in PROJECT; set before
    // anything reads them, while this is the only thread.
    if (const fs::path project = project_folder(); !project.empty()) {
        set_when_unset(L"VICIOUS_DATA_DIR", project / L"saves");
        set_when_unset(L"VICIOUS_CACHE_DIR", project / L"cache");
        set_when_unset(L"VICIOUS_SHADER_REPLACE", project / L"build" / L"shader-replace");
    }

    // The offline shader tools: they run here, the log set up first for
    // their lines.
    if (argc >= 2 && (std::wstring(argv[1]) == L"shader-info" || std::wstring(argv[1]) == L"translate")) {
        vicious::core::log_start();
        if (const auto code = vicious::tools::run_tool(argc, argv)) {
            return *code;
        }
    }

    std::vector<std::string> args;
    args.reserve(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        args.push_back(utf8(argv[i]));
    }
    std::vector<const char*> pointers;
    pointers.reserve(args.size() + 1);
    for (const std::string& arg : args) {
        pointers.push_back(arg.c_str());
    }
    pointers.push_back(nullptr);

    return vicious::app::app_main(argc, pointers.data());
}
