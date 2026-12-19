// PIX on Windows (`VICIOUS_PIX=1`): Microsoft's capture libraries loaded
// before the host device is made.
//
// PIX takes a GPU capture (a frame's D3D12 calls, each timed when it is
// replayed) or a timing capture of a program it launched, or of one that
// loaded `WinPixGpuCapturer.dll` and `WinPixTimingCapturer.dll` itself
// before its first D3D12 call: PIX then attaches to the running process.
// They are loaded from the newest version folder of PIX's installation
// (`%ProgramFiles%\Microsoft PIX\<version>`), as Microsoft's
// `PIXLoadLatestWinPixGpuCapturerLibrary` does. Nothing is loaded without
// the switch: the capturer hooks the device's calls.
#include "gpu/common.h"

#include <filesystem>
#include <optional>
#include <system_error>

namespace {

namespace fs = std::filesystem;

// Whether the GPU capture library is in this process. The host then takes
// only compiled pipelines that were made with it there, and without it only
// those made without (the pipelines' blob folder).
std::atomic<bool> g_capturing{false};

// The newest version folder of PIX's installation.
std::optional<fs::path> installed() {
    const wchar_t* files = _wgetenv(L"ProgramFiles");
    if (!files) return std::nullopt;
    std::error_code ec;
    fs::path root = fs::path(files) / L"Microsoft PIX";
    std::optional<fs::path> best;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        fs::path p = it->path();
        if (!fs::is_regular_file(p / L"WinPixGpuCapturer.dll", ec)) continue;
        if (!best || p > *best) best = p;
    }
    return best;
}

}  // namespace

extern "C" {

int32_t vicious_gpu_pix_capturing(void) {
    return g_capturing.load(std::memory_order_relaxed) ? 1 : 0;
}

// Loads the capture libraries if the switch is set; says which, or why not.
void vicious_gpu_pix_load(void) {
    using namespace vicious::gpu;
    constexpr std::string_view target = "vicious_gpu::pix";
    if (!env_set("VICIOUS_PIX")) return;
    auto folder = installed();
    if (!folder) {
        log(Level::Warn, target,
            "PIX (VICIOUS_PIX): no WinPixGpuCapturer.dll under %ProgramFiles%\\Microsoft PIX; not loaded");
        return;
    }
    for (const wchar_t* name : {L"WinPixGpuCapturer.dll", L"WinPixTimingCapturer.dll"}) {
        fs::path path = *folder / name;
        std::string shown = path.string();
        HMODULE module = LoadLibraryW(path.c_str());
        if (!module) {
            std::string error = std::system_category().message(int(GetLastError()));
            logf(Level::Warn, target, "PIX (VICIOUS_PIX): a capture library did not load path={} error={}", shown,
                 error);
        } else {
            if (std::wstring_view(name) == L"WinPixGpuCapturer.dll") g_capturing.store(true, std::memory_order_relaxed);
            logf(Level::Debug, target, "PIX (VICIOUS_PIX): capture library loaded; PIX can attach to the process path={}",
                 shown);
        }
    }
}

}  // extern "C"
