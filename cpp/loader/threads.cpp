// Thread notices for title images (cpp\bridge\loader.h). The prepared
// copies have no entry point and no TLS callbacks, so the Windows loader
// tells them nothing when a thread starts or ends. Our own TLS callback,
// which Windows calls on every thread of the process whoever created it
// (title, host CRT or our runtime), passes each notice on to every attached
// image: its TLS callbacks, then a DLL's DllMain.
#include <windows.h>
#include <tlhelp32.h>
#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "bridge/loader.h"
#include "loader/crash.h"
#include "loader/images.h"
#include "loader/log.h"

namespace vicious::loader {

namespace {

struct Mapped {
    std::shared_ptr<const ImageInfo> image;
    // Its DLL_PROCESS_ATTACH is done; only then does it get thread notices.
    bool attached = false;
    // DisableThreadLibraryCalls: no more DllMain thread notices.
    bool quiet = false;
};

// Every title image we mapped, in load order.
std::mutex images_lock;
std::vector<Mapped> images;

// Set once the process is ending: no more thread notices.
std::atomic<bool> exiting{false};

// How long title images may take to detach before the process ends anyway
// (a thread ended while holding a lock their detach code wants).
constexpr DWORD kDetachDeadlineMs = 5000;

using QueryThread = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
constexpr ULONG kThreadQuerySetWin32StartAddress = 9;

// Whether `thread`'s start routine lies in the module named `module`
// (null: our exe).
bool starts_in(HANDLE thread, const char* module) {
    static const QueryThread query = reinterpret_cast<QueryThread>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread")));
    uintptr_t start = 0;
    if (query(thread, kThreadQuerySetWin32StartAddress, &start, sizeof start, nullptr) != 0) return false;
    HMODULE found = nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              reinterpret_cast<LPCWSTR>(start), &found) &&
           found == GetModuleHandleA(module);
}

// Ends this process when the title images do not detach in time. It does
// not use the heap or any lock: a thread that ended can hold them.
[[noreturn]] void end_process() {
    TerminateProcess(GetCurrentProcess(), 1);
    for (;;) Sleep(INFINITE);
}

// Ends every thread of the process but this one and `keep` (and the ones
// started while doing so), as ExitProcess does first; except the system's
// thread-pool workers, which TerminateThread refuses (the process fails
// fast) and which run no title code (no title image uses that pool).
void end_other_threads(DWORD keep) {
    const DWORD process = GetCurrentProcessId(), me = GetCurrentThreadId();
    std::set<DWORD> ended;
    for (;;) {
        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snapshot == INVALID_HANDLE_VALUE) break;
        THREADENTRY32 entry{};
        entry.dwSize = sizeof entry;
        std::vector<DWORD> others;
        for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry))
            if (entry.th32OwnerProcessID == process && entry.th32ThreadID != me && entry.th32ThreadID != keep)
                others.push_back(entry.th32ThreadID);
        CloseHandle(snapshot);
        std::vector<DWORD> fresh;
        for (const DWORD id : others)
            if (ended.insert(id).second) fresh.push_back(id);
        if (fresh.empty()) break;
        for (const DWORD id : fresh) {
            const HANDLE thread = OpenThread(THREAD_TERMINATE | THREAD_QUERY_INFORMATION, FALSE, id);
            if (thread) {
                if (!starts_in(thread, "ntdll.dll")) TerminateThread(thread, 0);
                CloseHandle(thread);
            }
        }
    }
}

// The watchdog's thread id, set when it runs its own code; 0 until then.
std::atomic<DWORD> watchdog{0};

DWORD WINAPI watch(void*) {
    watchdog.store(GetCurrentThreadId(), std::memory_order_seq_cst);
    Sleep(kDetachDeadlineMs);
    end_process();
}

// Process exit (the CRT's `exit`, which titles call), in ExitProcess's
// order: the title's exit functions have run; every other thread ends
// (title threads and ours); every attached image gets DLL_PROCESS_DETACH,
// DLLs in reverse initialisation order, then the exe's TLS callbacks; then
// the CRT ends the process.
void __cdecl detach_all() {
    std::vector<std::shared_ptr<const ImageInfo>> dlls, exes;
    {
        std::lock_guard<std::mutex> lock(images_lock);
        for (auto it = images.rbegin(); it != images.rend(); ++it) {
            if (!it->attached) continue;
            it->attached = false;
            (it->image->dll ? dlls : exes).push_back(it->image);
        }
    }
    log(Level::Info, "threads",
        "process exit: ending other threads, detaching title images images=" + std::to_string(dlls.size() + exes.size()));
    exiting.store(true, std::memory_order_seq_cst);
    // As on Windows, a lock a thread held when it ended stays taken; detach
    // code that waits for one would hang the exit. The watchdog runs before
    // the other threads end: a thread that ends can hold the heap lock or
    // the loader lock, and a new thread needs both to start. After the
    // deadline it only ends the process; it does not log, because logging
    // needs the heap and the log writer's lock.
    const HANDLE thread = CreateThread(nullptr, 0, watch, nullptr, 0, nullptr);
    if (thread) CloseHandle(thread);
    // Its start (loader notices) is done only when it runs its own code. The
    // loader notices need the loader lock. This thread can hold it, or a
    // thread that waits for this thread can hold it. Then the watchdog does
    // not start, so this wait has the same deadline.
    const auto waiting = std::chrono::steady_clock::now();
    DWORD id;
    while ((id = watchdog.load(std::memory_order_seq_cst)) == 0) {
        if (std::chrono::steady_clock::now() - waiting >= std::chrono::milliseconds(kDetachDeadlineMs)) end_process();
        SwitchToThread();
    }
    end_other_threads(id);
    // Attached images are bound. A non-null third argument tells the entry
    // points the process is ending.
    for (const auto& image : dlls) notify(*image, kProcessDetach, true, reinterpret_cast<void*>(1));
    for (const auto& image : exes) notify(*image, kProcessDetach, true, reinterpret_cast<void*>(1));
}

// The TLS directory the linker emits for our image (the CRT's symbol).
extern "C" const IMAGE_TLS_DIRECTORY64 _tls_used;

// Our own thread_local state on this thread, as copied before title code
// ran: our image's static TLS block from the end of the title's room on
// (tls_home.cpp).
struct OwnTls {
    uint8_t* block;
    std::vector<uint8_t> saved;

    static OwnTls save() {
        // TEB.ThreadLocalStoragePointer; the directory is our image's, and
        // Windows set up its block on this thread before calling TLS
        // callbacks.
        uint8_t* const* array = reinterpret_cast<uint8_t* const*>(__readgsqword(0x58));
        const size_t room = vicious_loader_tls_room();
        uint8_t* block = array[*reinterpret_cast<const uint32_t*>(_tls_used.AddressOfIndex)] + room;
        const size_t len =
            size_t(_tls_used.EndAddressOfRawData - _tls_used.StartAddressOfRawData) + _tls_used.SizeOfZeroFill - room;
        return {block, std::vector<uint8_t>(block, block + len)};
    }

    void restore() const { std::memcpy(block, saved.data(), saved.size()); }
};

void NTAPI on_thread(PVOID, DWORD reason, PVOID) {
    if (reason != kThreadAttach && reason != kThreadDetach) return;
    if (exiting.load(std::memory_order_seq_cst)) return;  // our exit watchdog, or threads ending with the process
    if (reason == kThreadAttach) {
        vicious_loader_tls_home_thread();
        keep_crash_stack();
    }
    // A snapshot: title code may map and attach another DLL from here.
    std::vector<std::pair<std::shared_ptr<const ImageInfo>, bool>> notices;
    {
        std::lock_guard<std::mutex> lock(images_lock);
        for (const Mapped& m : images)
            if (m.attached) notices.emplace_back(m.image, !m.quiet);
    }
    if (notices.empty()) return;
    // Our per-thread state is put back as the thread started, so the title's
    // notices, which may call us (our logging asks for the current thread's
    // id), leave none of it behind: for threads started in
    // our exe (the title's main thread and our runtime's workers, which run
    // title callbacks).
    std::optional<OwnTls> saved;
    if (reason == kThreadAttach && starts_in(GetCurrentThread(), nullptr)) saved = OwnTls::save();
    // Ahead of the title's notices, which may write the watched words (a
    // no-op unless the diagnostics build installed the watch).
    if (reason == kThreadAttach) vicious_loader_tls_watch_arm();
    // Starts in load order, ends in reverse, as the Windows loader does.
    if (reason == kThreadAttach)
        for (const auto& [image, dll_main] : notices) notify(*image, reason, dll_main, nullptr);
    else
        for (auto it = notices.rbegin(); it != notices.rend(); ++it) notify(*it->first, reason, it->second, nullptr);
    if (saved) saved->restore();
}

}  // namespace

std::shared_ptr<const ImageInfo> image_at(uintptr_t base) {
    std::lock_guard<std::mutex> lock(images_lock);
    for (const Mapped& m : images)
        if (m.image->base == base) return m.image;
    return nullptr;
}

void mapped(std::shared_ptr<const ImageInfo> image) {
    std::lock_guard<std::mutex> lock(images_lock);
    std::erase_if(images, [&](const Mapped& m) { return m.image->base == image->base; });
    images.push_back({std::move(image), false, false});
}

// Its DLL_PROCESS_ATTACH is done. The list keeps attach order, which is
// the Windows loader's initialisation order.
void attached(uintptr_t base) {
    {
        std::lock_guard<std::mutex> lock(images_lock);
        const auto it = std::find_if(images.begin(), images.end(), [&](const Mapped& m) { return m.image->base == base; });
        if (it != images.end()) {
            Mapped m = *it;
            images.erase(it);
            m.attached = true;
            images.push_back(std::move(m));
        }
    }
    // Registered before the title's own exit functions, so it runs after
    // them, as ExitProcess follows exit's functions on Windows.
    static std::once_flag at_exit;
    std::call_once(at_exit, [] { std::atexit(detach_all); });
}

void detached(uintptr_t base) {
    std::lock_guard<std::mutex> lock(images_lock);
    for (Mapped& m : images)
        if (m.image->base == base) {
            m.attached = false;
            break;
        }
}

void unmapped(uintptr_t base) {
    std::lock_guard<std::mutex> lock(images_lock);
    std::erase_if(images, [&](const Mapped& m) { return m.image->base == base; });
}

}  // namespace vicious::loader

// Windows calls every pointer between the CRT's markers .CRT$XLA and
// .CRT$XLZ; XLAV sorts ahead of the usual XLB, so ours runs before any
// other callback linked into the exe. Named, so the exe's link keeps it
// (/INCLUDE:vicious_loader_on_thread): from a static library the linker
// takes only what something refers to.
#pragma section(".CRT$XLAV", long, read)
extern "C" __declspec(allocate(".CRT$XLAV")) const PIMAGE_TLS_CALLBACK vicious_loader_on_thread =
    vicious::loader::on_thread;
#pragma comment(linker, "/INCLUDE:vicious_loader_on_thread")

// DisableThreadLibraryCalls for a title image: -1 if `base` is not one, 0
// when it fails (as on Windows, for an image with static TLS), 1 when done.
extern "C" int32_t vicious_loader_disable_thread_calls(uintptr_t base) {
    using namespace vicious::loader;
    std::lock_guard<std::mutex> lock(images_lock);
    for (Mapped& m : images)
        if (m.image->base == base) {
            if (m.image->tls) return 0;
            m.quiet = true;
            return 1;
        }
    return -1;
}
