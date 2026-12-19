// XPackage: the title's own installation, complete and launchable, with
// every chunk ready; no other package (content, add-ons) is installed. The
// package is the folder of the title's executable (G: to the title).
#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

#include "hle/common.h"
#include "hle/registry.h"
#include "hle/runtime.h"
#include "hle/storage.h"
#include "hle/xasync.h"
#include "hle/xgameruntime.h"

namespace vicious::hle {

namespace {

constexpr const char* kTarget = "xpackage";

constexpr Guid kProvider{0xaf406016, 0xe850, 0x4aa8, {0xa8, 0x8d, 0x2f, 0x3d, 0xcb, 0x9d, 0xac, 0x7e}};
// As the title (2026) asks for it. Its slots up to 0xd0 take the arguments
// the public API lists in the same order; 0x110 uninstalls a package,
// 0x128/0x130 mount one with UI, 0x138 enumerates packages.
constexpr Guid kIid2026{0x0b9d556e, 0xab70, 0x43f4, {0xba, 0xa0, 0x99, 0x99, 0xac, 0x4c, 0xb0, 0x40}};

// The documented "could not resolve an identifier for the package".
constexpr HRESULT kNoPackage = int32_t(0x89245208u);

// Our installation's identifier: the title id in hex (titles keep it in 33
// bytes and hand it back to us).
std::string identifier() {
    char out[16];
    std::snprintf(out, sizeof out, "%08X", title().id);
    return out;
}

bool is_ours(const char* id) {
    const auto t = text(id);
    return t && *t == identifier();
}

// Bytes in the package folder, counted once.
uint64_t package_bytes() {
    static const uint64_t bytes = [] {
        const auto base = main_image();
        if (!base) return uint64_t(0);
        const auto exe = image_path(*base);
        if (!exe) return uint64_t(0);
        const size_t cut = exe->find_last_of(L"\\/");
        if (cut == std::wstring::npos) return uint64_t(0);
        return folder_bytes(exe->substr(0, cut == 2 && (*exe)[1] == L':' ? 3 : cut));
    }();
    return bytes;
}

HRESULT WINAPI current_identifier(const Object*, size_t size, char* buffer) {
    return put_string(identifier(), size, buffer, nullptr);
}

bool WINAPI is_packaged(const Object*) { return true; }

// Installation monitors all watch the same finished installation, so the
// handle is a fixed address.
const uint8_t kMonitor = 0;
const void* monitor() { return &kMonitor; }

HRESULT WINAPI create_monitor(const Object*, const char* id, uint32_t, const void*, uint32_t, const void*, const void** out) {
    if (!is_ours(id)) return kNoPackage;
    return put(out, monitor());
}
void WINAPI close_monitor(const Object*, const void*) {}

struct Progress {
    uint64_t total_bytes;
    uint64_t installed_bytes;
    uint64_t launch_bytes;
    bool launchable;
    bool completed;
};

void WINAPI progress(const Object*, const void*, Progress* out) {
    const uint64_t bytes = package_bytes();
    put(out, Progress{bytes, bytes, bytes, true, true});
}

// The installation is complete, so progress never changes.
HRESULT WINAPI register_progress(const Object*, const void*, void*, const void*, uint64_t* out) { return put(out, token()); }

// 0: ready.
// shortcut: every selector counts as installed, including ones the
// package's layout does not have (the console answers those with an
// invalid-selector error); the title asks only about its own chunks, which a
// full install has.
HRESULT WINAPI find_availability(const Object*, const char* id, uint32_t, const void*, uint32_t* out) {
    if (!is_ours(id)) return kNoPackage;
    return put(out, uint32_t(0));
}

HRESULT WINAPI change_order(const Object*, const char* id, uint32_t, const void*) { return is_ours(id) ? kOk : kNoPackage; }

const uint8_t kInstall = 0;

// Everything is installed: done at once, the result is a monitor.
HRESULT WINAPI install_chunks_async(const Object*, const char* id, uint32_t, const void*, uint32_t, bool, void* block) {
    if (!is_ours(id)) return xasync::finished(block, &kInstall, kNoPackage);
    const void* m = monitor();
    return xasync::finished(block, &kInstall, kOk, &m, sizeof m);
}
HRESULT WINAPI install_chunks_result(const Object*, void* block, const void** out) { return xasync::result(block, &kInstall, out); }

// Nothing to download.
HRESULT WINAPI estimate_download(const Object*, const char* id, uint32_t, const void*, uint64_t* bytes, bool* confirm) {
    if (!is_ours(id)) return kNoPackage;
    if (confirm) *confirm = false;
    return put(bytes, uint64_t(0));
}

// shortcut: accepted but nothing is removed (the package folder is the
// user's), so the chunks stay ready; the title's one call site
// (title+0x293b4b0, its chunk manager) would then see them still installed.
HRESULT WINAPI uninstall_chunks(const Object*, const char* id, uint32_t, const void*) { return is_ours(id) ? kOk : kNoPackage; }

// Mount handles only come from mounting another package, and there is none.
HRESULT WINAPI mount_path(const Object*, const void*, size_t, char*) { return kInvalidArg; }
void WINAPI close_mount(const Object*, const void*) {}

// Only other packages are uninstalled this way, and none is installed.
bool WINAPI uninstall_package(const Object*, const char* id) {
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget, "package uninstall: refused id=" + as_quoted(text(id).value_or("")));
    return false;
}

const uint8_t kMount = 0;

HRESULT WINAPI mount_async(const Object*, const char* id, void* block) {
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget, "package mount: not installed id=" + as_quoted(text(id).value_or("")));
    return xasync::finished(block, &kMount, kNoPackage);
}
HRESULT WINAPI mount_result(const Object*, void* block, const void** out) { return xasync::result(block, &kMount, out); }

// Titles enumerate content packages (kind 1); there are none.
// shortcut: the game kind (0) also lists nothing, not this installation;
// the title enumerates only content (kind 1, title+0x2937bf0).
HRESULT WINAPI enumerate(const Object*, uint32_t kind, uint32_t, void*, const void*) {
    log(Level::Debug, kTarget, "packages: enumerated, none installed kind=" + std::to_string(kind));
    return kOk;
}

template <class F>
const void* m(F* f) {
    return reinterpret_cast<const void*>(f);
}

const void* const kMethods[] = {
    m(&missing_at<0>),
    m(&add_ref),
    m(&add_ref),
    m(&current_identifier),     // 0x18
    m(&is_packaged),            // 0x20
    m(&create_monitor),         // 0x28
    m(&close_monitor),          // 0x30
    m(&progress),               // 0x38
    m(&missing_at<8>),          // 0x40 update a monitor
    m(&register_progress),      // 0x48
    m(&missing_at<10>),         // 0x50 unregister it
    m(&missing_at<11>),         // 0x58 user locale
    m(&find_availability),      // 0x60
    m(&missing_at<13>),         // 0x68 enumerate chunk availability
    m(&change_order),           // 0x70
    m(&missing_at<15>),         // 0x78 install chunks
    m(&install_chunks_async),   // 0x80
    m(&install_chunks_result),  // 0x88
    m(&estimate_download),      // 0x90
    m(&uninstall_chunks),       // 0x98
    m(&missing_at<20>),         // 0xa0
    m(&missing_at<21>),         // 0xa8
    m(&missing_at<22>),         // 0xb0
    m(&missing_at<23>),         // 0xb8 mount (deprecated)
    m(&missing_at<24>),         // 0xc0 mount path size
    m(&mount_path),             // 0xc8
    m(&close_mount),            // 0xd0
    m(&missing_at<27>),         // 0xd8
    m(&missing_at<28>),         // 0xe0 enumerate packages (older)
    m(&missing_at<29>),         // 0xe8
    m(&missing_at<30>),         // 0xf0
    m(&missing_at<31>),         // 0xf8
    m(&missing_at<32>),         // 0x100
    m(&missing_at<33>),         // 0x108
    m(&uninstall_package),      // 0x110
    m(&missing_at<35>),         // 0x118
    m(&missing_at<36>),         // 0x120
    m(&mount_async),            // 0x128
    m(&mount_result),           // 0x130
    m(&enumerate),              // 0x138
};
static_assert(sizeof kMethods / sizeof *kMethods == 40);
const Object kObject{kMethods, "package"};

}  // namespace

std::string xpackage_identifier() { return identifier(); }

std::vector<vicious_hle_interface> xpackage_interfaces() { return {{kProvider, kIid2026, &kObject}}; }

}  // namespace vicious::hle
