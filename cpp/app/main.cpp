// vicious.exe: the program.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winver.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "app/cli.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/pc.h"
#include "core/text.h"
#include "tools/tools.h"

// Sniff by D3D12 loader: it hauls this moult of Agility SDK living spirit (D3D12Core.dll, d3d12SDKLayers.dll) from
// bundle named, relative to exe, in skin of sky law's. Without that bundle no fire pit knapped. (Number is no stone:
// `runtime_number` scratches over it before loader wakes, and loader wakes at first shout to it, /DELAYLOAD.)
extern "C" {
__declspec(dllexport) UINT D3D12SDKVersion = 621;
__declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";
}

#pragma comment(lib, "version.lib")

namespace {

namespace fs = std::filesystem;
using vicious::core::exe_path;
using vicious::core::project_folder;
using vicious::core::utf16;

// Sets an environment variable that is unset or empty; one the user set is
// left alone. The parts read the process environment, not the CRT's copy.
void set_when_unset(const wchar_t* name, const std::wstring& value) {
    wchar_t probe[2];
    if (GetEnvironmentVariableW(name, probe, 2) == 0) {
        SetEnvironmentVariableW(name, value.c_str());
    }
}

// The settings this PC plays with, for a benchmark run whose harness handed
// none: each title folder of this PC's saves gives the run's data folder its
// settings.ini (the graphics settings and the layer's options),
// storage\settings and the profile settings (saves\*\*\SettingsProfileSettings~*),
// never a save. A title folder the harness filled (its settings.ini is there)
// is left as it is.
void bench_settings(const fs::path& data) {
    const fs::path project = project_folder();
    if (project.empty()) {
        return;
    }
    std::error_code ec;
    const fs::path saves = project / L"saves";
    for (fs::directory_iterator it(saves, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_directory(ec) || !fs::exists(it->path() / L"settings.ini", ec)) {
            continue;
        }
        const fs::path from = it->path();
        const fs::path to = data / from.filename();
        if (fs::exists(to / L"settings.ini", ec)) {
            continue;
        }
        std::error_code step;
        fs::create_directories(to, step);
        fs::copy_file(from / L"settings.ini", to / L"settings.ini", step);
        if (fs::is_directory(from / L"storage" / L"settings", step)) {
            fs::create_directories(to / L"storage" / L"settings", step);
            fs::copy(from / L"storage" / L"settings", to / L"storage" / L"settings",
                     fs::copy_options::recursive | fs::copy_options::skip_existing, step);
        }
        for (fs::directory_iterator user(from / L"saves", step), done; !step && user != done; user.increment(step)) {
            std::error_code inner;
            for (fs::directory_iterator box(user->path(), inner), last; !inner && box != last; box.increment(inner)) {
                std::error_code one;
                for (fs::directory_iterator file(box->path(), one), stop; !one && file != stop; file.increment(one)) {
                    if (!file->path().filename().wstring().starts_with(L"SettingsProfileSettings~")) {
                        continue;
                    }
                    std::error_code put;
                    const fs::path target = to / fs::relative(file->path(), from, put);
                    if (put) {
                        continue;
                    }
                    fs::create_directories(target.parent_path(), put);
                    fs::copy_file(file->path(), target, fs::copy_options::skip_existing, put);
                }
            }
        }
    }
}

// A benchmark harness names its run's folder (BENCHMARK_RUN_DIR) and makes a
// data folder in it: saves and the profile go there, so a measured run never
// writes into this PC's saves. It starts from the settings the harness gave
// it, or, given none, this PC's (bench_settings). A data folder named outright
// elsewhere (VICIOUS_DATA_DIR) wins and is left as it is.
void bench_saves() {
    const DWORD n = GetEnvironmentVariableW(L"BENCHMARK_RUN_DIR", nullptr, 0);
    if (n <= 1) {
        return;
    }
    std::wstring dir(n, L'\0');
    dir.resize(GetEnvironmentVariableW(L"BENCHMARK_RUN_DIR", dir.data(), n));
    if (dir.empty()) {
        return;
    }
    std::error_code ec;
    const fs::path data = fs::path(dir) / L"data";
    fs::create_directories(data, ec);
    if (ec) {
        return;
    }
    const DWORD m = GetEnvironmentVariableW(L"VICIOUS_DATA_DIR", nullptr, 0);
    if (m > 1) {
        std::wstring named(m, L'\0');
        named.resize(GetEnvironmentVariableW(L"VICIOUS_DATA_DIR", named.data(), m));
        if (!fs::equivalent(fs::path(named), data, ec) || ec) {
            return;
        }
    }
    set_when_unset(L"VICIOUS_DATA_DIR", data);
    bench_settings(data);
}

// Gallop woken without launcher (benchmark harness dawns vicious.exe itself): levers launcher handed this moult's
// tail gallop, from launch\last-env-<moult>.txt (launch.ps1 scratches it as it dawns big beast), so gallop same picks
// and digs out same tongue turned spells. Lever old news lay wins. Launcher's bundle walked off out: no picks scratched
// home to it.
void take_launcher_switches() {
    wchar_t probe[2];
    if (GetEnvironmentVariableW(L"VICIOUS_LAUNCH_DIR", probe, 2) != 0) {
        return;
    }
    const fs::path exe_dir = exe_path().parent_path();
    const fs::path file =
        exe_dir.parent_path().parent_path() / L"launch" / (L"last-env-" + exe_dir.filename().wstring() + L".txt");
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return;
    }
    std::string line;
    for (bool first = true; std::getline(in, line); first = false) {
        if (first && line.starts_with("\xEF\xBB\xBF")) {
            line.erase(0, 3);
        }
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0 || eq + 1 == line.size()) {
            continue;
        }
        const std::string name = line.substr(0, eq);
        const std::string low = vicious::core::lower(name);
        if (!low.starts_with("vicious_") || low == "vicious_launch_dir") {
            continue;
        }
        set_when_unset(utf16(name).c_str(), utf16(line.substr(eq + 1)));
    }
}

// VICIOUS_MEASURE=1 (off by default): the card's time by what ran and where
// the title's threads stand, both for this one session, into the log and
// logs\card-times.csv (one window of 5 s a minute, about 17 MB an hour, a new
// file each start). Without the project's folder nothing is measured: the
// file would land beside the saves.
void measure_session(const fs::path& project) {
    wchar_t on[3] = {};
    if (GetEnvironmentVariableW(L"VICIOUS_MEASURE", on, 3) != 1 || on[0] != L'1') {
        return;
    }
    std::error_code ec;
    const fs::path logs = project / L"logs";
    if (!fs::is_directory(logs, ec)) {
        return;
    }
    set_when_unset(L"VICIOUS_CARD_TIMES_CSV", logs / L"card-times.csv");
    set_when_unset(L"VICIOUS_CARD_TIMES_EVERY", L"12");
    set_when_unset(L"VICIOUS_CARD_TIMES", L"all");
    set_when_unset(L"VICIOUS_SIM_SAMPLES", L"1");
}

// Moult of living spirit that lies in bundle is one loader's told of: told of other one it knaps no fire pit at all
// (0x887E0003), and bundle of older camp may lie under newer chant. Bark scroll's own number: 1.621.0.0.
void runtime_number() {
    const std::wstring core = (exe_path().parent_path() / L"D3D12" / L"D3D12Core.dll").wstring();
    std::vector<uint8_t> words(GetFileVersionInfoSizeW(core.c_str(), nullptr));
    VS_FIXEDFILEINFO* told = nullptr;
    UINT n = 0;
    if (words.empty() || !GetFileVersionInfoW(core.c_str(), 0, DWORD(words.size()), words.data()) ||
        !VerQueryValueW(words.data(), L"\\", reinterpret_cast<void**>(&told), &n) || n < sizeof *told)
        return;
    if (HIWORD(told->dwFileVersionMS) == 1 && LOWORD(told->dwFileVersionMS) >= 600)
        D3D12SDKVersion = LOWORD(told->dwFileVersionMS);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    runtime_number();

    // A run: a benchmark harness's own data folder, and, started without the
    // launcher, the launcher's last switches; first, so everything below
    // reads them.
    if (argc >= 2 && std::wstring(argv[1]) == L"run") {
        bench_saves();
        take_launcher_switches();
        vicious::core::play_as_start();
    }

    // Before any window: the process in the monitor's own pixels (per-monitor
    // DPI awareness, version 2). A process that declares nothing is given a
    // monitor and work area shrunk by Windows display scaling (125%, 150%), its
    // window is fitted to that, and the compositor stretches it back up: a
    // blurry picture. The window says which it got when it is made.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // Saves, caches and the replacement shaders live in PROJECT; set before
    // anything reads them, while this is the only thread.
    if (const fs::path project = project_folder(); !project.empty()) {
        set_when_unset(L"VICIOUS_DATA_DIR", project / L"saves");
        set_when_unset(L"VICIOUS_CACHE_DIR", project / L"cache");
        set_when_unset(L"VICIOUS_SHADER_REPLACE", project / L"build" / L"shader-replace");
        if (argc >= 2 && std::wstring(argv[1]) == L"run") {
            measure_session(project);
        }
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
        args.push_back(vicious::core::utf8(argv[i]));
    }
    std::vector<const char*> pointers;
    pointers.reserve(args.size() + 1);
    for (const std::string& arg : args) {
        pointers.push_back(arg.c_str());
    }
    pointers.push_back(nullptr);

    return vicious::app::app_main(argc, pointers.data());
}
