// The game with another window in front of it (a chat, a browser, a recorder
// on the second screen): it runs on as if its own were. Two things would
// slow it down there:
//
// - DLSS frame generation. Streamline (sl.common.dll) asks Windows which
//   window is in front and generates nothing while it is not the game's: the
//   shown rate falls to half. Its question gets the game's window for an
//   answer here, as long as that is on screen (not minimized).
// - Windows' power saving, which may move a program without the focus to a
//   lower clock: the process opts out (hle/runtime.cpp).
//
// The log says each time the game's window goes behind another and comes
// back.
#include <windows.h>

#include <atomic>
#include <bit>
#include <cstring>
#include <string_view>

#include "bridge/gpupresent.h"
#include "gpu/common.h"

namespace {

using namespace vicious::gpu;
constexpr std::string_view TARGET = "vicious_gpu::infront";

// The window the picture is shown in; 0: none yet.
std::atomic<size_t> SHOWN{0};

HWND WINAPI in_front() {
    const HWND front = GetForegroundWindow();
    DWORD process = 0;
    if (front) GetWindowThreadProcessId(front, &process);
    if (process == GetCurrentProcessId()) return front;
    const HWND shown = reinterpret_cast<HWND>(SHOWN.load(std::memory_order_acquire));
    return shown && IsWindowVisible(shown) && !IsIconic(shown) ? shown : front;
}

// Points `module`'s import of `name` at `to`: whether it has one.
bool import_to(HMODULE module, const char* name, void* to) {
    auto* base = reinterpret_cast<uint8_t*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (dir.VirtualAddress == 0) return false;
    for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
        if (!d->OriginalFirstThunk) continue;
        const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + d->OriginalFirstThunk);
        auto* places = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++places) {
            if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal)) continue;
            const auto* by = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (std::strcmp(by->Name, name) != 0) continue;
            DWORD was = 0;
            if (!VirtualProtect(&places->u1.Function, sizeof(uint64_t), PAGE_READWRITE, &was)) return false;
            std::atomic_ref(places->u1.Function).store(reinterpret_cast<uint64_t>(to), std::memory_order_release);
            VirtualProtect(&places->u1.Function, sizeof(uint64_t), was, &was);
            return true;
        }
    }
    return false;
}

}  // namespace

extern "C" {

void vicious_gpu_infront_streamline(void) {
    const HMODULE common = GetModuleHandleW(L"sl.common.dll");
    const bool done = common && import_to(common, "GetForegroundWindow", reinterpret_cast<void*>(&in_front));
    logf(done ? Level::Info : Level::Warn, TARGET,
         "in front: frame generation goes on with another window in front on={}", done);
}

void vicious_gpu_infront_present(void* hwnd) {
    SHOWN.store(reinterpret_cast<size_t>(hwnd), std::memory_order_release);
    // Presents come one at a time.
    static uint64_t presents = 0, behind = 0, changes = 0;
    static bool was = true;
    const HWND front = GetForegroundWindow();
    const bool is = front == static_cast<HWND>(hwnd);
    ++presents;
    if (!is) ++behind;
    if (is == was) return;
    was = is;
    ++changes;
    if (changes <= 64 || std::has_single_bit(changes))
        logf(Level::Info, TARGET, "in front: the game's window {} presents={} of them behind={}",
             is ? "is in front again" : "went behind another", presents, behind);
}

}  // extern "C"
