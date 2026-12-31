// Overrides of shared Windows APIs whose console meaning differs; only the
// differences live here, everything else passes through to the host.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <csignal>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "bridge/loader.h"
#include "core/text.h"
#include "hle/common.h"
#include "hle/input/input.h"
#include "hle/lifecycle.h"
#include "hle/registry.h"
#include "hle/runtime.h"
#include "hle/storage.h"

namespace vicious::hle {
namespace {

constexpr DWORD kInsufficientBuffer = 122;
constexpr DWORD kModNotFound = 126;
constexpr DWORD kProcNotFound = 127;

void* as_handle(const vicious_hle_module& m) { return const_cast<vicious_hle_module*>(&m); }

const vicious_hle_module* module_by_handle(void* handle) {
    for (const auto& m : table())
        if (as_handle(m) == handle) return &m;
    return nullptr;
}

// Logs a DLL name the title is refused, once.
void refuse(const std::string& file) {
    static std::mutex lock;
    static std::vector<std::string> refused;
    const std::string lower = core::lower(file);
    std::lock_guard guard(lock);
    for (const auto& r : refused)
        if (r == lower) return;
    log(Level::Info, "kernel", "host DLL: outside the host policy, refused dll=" + as_quoted(lower));
    refused.push_back(lower);
}

bool default_allows(std::string_view dll) {
    return vicious_hle_host_allows(nullptr, nullptr, 0, dll.data(), dll.size()) != 0;
}

// The title's images and our console modules by name; none leaves the name
// to the host, which only DLLs of the pass-through list get (as at import
// binding); others fail. With `load`, a title DLL not mapped yet is mapped.
std::optional<void*> find_module(const std::string& path, bool load) {
    const size_t cut = path.find_last_of("\\/");
    std::string file = cut == std::string::npos ? path : path.substr(cut + 1);
    // As the Windows loader does, a name without extension means a DLL.
    if (file.find('.') == std::string::npos) file += ".dll";
    // Loads go through the title DLL loader first: it waits for a DLL that
    // another thread is still initialising, as the loader lock does.
    if (load) {
        uintptr_t base = 0;
        std::string error;
        const int32_t r = load_title_dll(file, base, error);
        if (r > 0) return reinterpret_cast<void*>(base);
        if (r < 0) {
            // Not the host: it would load the unpatched DLL from the title's folder.
            log(Level::Error, "kernel", "title DLL: mapping failed dll=" + as_quoted(file) + " error=" + error);
            SetLastError(kModNotFound);
            return nullptr;
        }
    }
    if (const auto base = image_named(file)) return reinterpret_cast<void*>(*base);
    // DLLs the host has too are real host modules, whatever strict mode says.
    const bool host_dll = default_allows(file);
    if (!host_dll) {
        for (const auto& m : table()) {
            if (!serves(m, file)) continue;
            if (load) log(Level::Debug, "kernel", "pseudo module: loaded dll=" + as_quoted(file));
            return as_handle(m);
        }
    }
    if (host_dll) return std::nullopt;
    // Any other host DLL (wininet, urlmon, ...) is beyond what we guard, and
    // the console does not have it.
    refuse(file);
    SetLastError(kModNotFound);
    return nullptr;
}

// False for loads as data or resources: those run no code, so a title DLL
// we have not mapped can go to the host.
bool runs_code(DWORD flags) { return (flags & (0x1 | 0x2 | 0x20 | 0x40)) == 0; }

std::optional<std::wstring> title_path(void* module) {
    uintptr_t base;
    if (!module) {
        const auto main = main_image();
        if (!main) return std::nullopt;
        base = *main;
    } else {
        base = reinterpret_cast<uintptr_t>(module);
    }
    return image_path(base);
}

// GetModuleFileName's contract: copy with a NUL; when it does not fit,
// truncate to the buffer, report ERROR_INSUFFICIENT_BUFFER and return the
// buffer's size.
template <class T>
DWORD copy_truncated(std::basic_string_view<T> text, T* out, DWORD size) {
    if (size == 0) {
        SetLastError(kInsufficientBuffer);
        return 0;
    }
    const size_t room = size - 1;
    const size_t n = text.size() < room ? text.size() : room;
    std::copy(text.begin(), text.begin() + n, out);
    out[n] = T{};
    if (n < text.size()) {
        SetLastError(kInsufficientBuffer);
        return size;
    }
    return DWORD(n);
}

HMODULE WINAPI get_module_handle_w(const wchar_t* name) {
    if (!name) return reinterpret_cast<HMODULE>(main_image().value_or(0));
    if (const auto found = find_module(wide(name), false)) return static_cast<HMODULE>(*found);
    return GetModuleHandleW(name);
}

HMODULE WINAPI get_module_handle_a(const char* name) {
    if (!name) return reinterpret_cast<HMODULE>(main_image().value_or(0));
    if (const auto found = find_module(narrow(name), false)) return static_cast<HMODULE>(*found);
    return GetModuleHandleA(name);
}

// A title image's path is its original file, not our cache copy; null
// means the title's exe.
DWORD WINAPI get_module_file_name_w(HMODULE module, wchar_t* out, DWORD size) {
    const auto path = title_path(module);
    if (!path) return GetModuleFileNameW(module, out, size);
    // As the path's lossy text, in UTF-16.
    const std::wstring text = utf16(utf8(*path));
    return copy_truncated<wchar_t>(text, out, size);
}

DWORD WINAPI get_module_file_name_a(HMODULE module, char* out, DWORD size) {
    const auto path = title_path(module);
    if (!path) return GetModuleFileNameA(module, out, size);
    const std::string text = utf8(*path);
    return copy_truncated<char>(text, out, size);
}

// Console-only DLLs we implement load as a pseudo handle (titles load
// xgameruntime.dll this way), the title's DLLs as the images we map (on
// first use if nothing imports them); anything else loads on the host.
HMODULE WINAPI load_library_ex_a(const char* name, HANDLE file, DWORD flags) {
    if (name)
        if (const auto found = find_module(narrow(name), runs_code(flags))) return static_cast<HMODULE>(*found);
    return LoadLibraryExA(name, file, flags);
}

HMODULE WINAPI load_library_ex_w(const wchar_t* name, HANDLE file, DWORD flags) {
    if (name)
        if (const auto found = find_module(wide(name), runs_code(flags))) return static_cast<HMODULE>(*found);
    return LoadLibraryExW(name, file, flags);
}

HMODULE WINAPI load_library_a(const char* name) { return load_library_ex_a(name, nullptr, 0); }
HMODULE WINAPI load_library_w(const wchar_t* name) { return load_library_ex_w(name, nullptr, 0); }

// What a host module's name (or ordinal) is bound to at import binding when
// we override it: a title that looks a function up by name must not get
// past our overrides (the network guard, path rewriting).
std::optional<void*> host_override(HMODULE module, const char* name) {
    if (!module || image_path(reinterpret_cast<uintptr_t>(module))) return std::nullopt;
    const uintptr_t raw = reinterpret_cast<uintptr_t>(name);
    const std::string symbol = raw < 0x10000 ? "#" + std::to_string(raw) : narrow(name);
    wchar_t buffer[260];
    const DWORD len = GetModuleFileNameW(module, buffer, 260);
    const std::string path = utf8(std::wstring_view(buffer, len < 260 ? len : 260));
    const size_t cut = path.rfind('\\');
    const std::string file = cut == std::string::npos ? path : path.substr(cut + 1);
    const auto found = lookup(file, symbol);
    if (!found) return std::nullopt;
    return reinterpret_cast<void*>(*found);
}

// Our implementations behind a pseudo handle; real modules go to the host.
FARPROC WINAPI get_proc_address(HMODULE module, const char* name) {
    // Null is the process's exe, which for the title is its own image.
    if (!module) module = reinterpret_cast<HMODULE>(main_image().value_or(0));
    const vicious_hle_module* m = module_by_handle(module);
    if (!m) {
        if (const auto found = host_override(module, name)) return reinterpret_cast<FARPROC>(*found);
        return GetProcAddress(module, name);
    }
    const std::string module_name(m->name, m->name_len);
    // Values below 0x10000 are ordinals; we export by name only. A miss
    // fails as the host's does, with the last error set.
    const uintptr_t raw = reinterpret_cast<uintptr_t>(name);
    if (raw < 0x10000) {
        log(Level::Warn, "kernel",
            "GetProcAddress: by ordinal, not supported module=" + as_quoted(module_name) + " ordinal=" + std::to_string(raw));
        SetLastError(kProcNotFound);
        return nullptr;
    }
    const std::string wanted = narrow(name);
    for (size_t i = 0; i < m->export_count; ++i)
        if (std::string_view(m->exports[i].name, m->exports[i].name_len) == wanted)
            return reinterpret_cast<FARPROC>(m->exports[i].address);
    log(Level::Warn, "kernel", "GetProcAddress: not implemented module=" + as_quoted(module_name) + " name=" + wanted);
    SetLastError(kProcNotFound);
    return nullptr;
}

// Our pseudo modules and the title's images stay loaded: LoadLibrary took
// no reference on them, so the host's count must not drop.
BOOL WINAPI free_library(HMODULE module) {
    if (module_by_handle(module) || image_path(reinterpret_cast<uintptr_t>(module))) return TRUE;
    return FreeLibrary(module);
}

// Title images hear of thread starts and ends from us, not from the
// Windows loader.
BOOL WINAPI disable_thread_library_calls(HMODULE module) {
    const int32_t r = vicious_loader_disable_thread_calls(reinterpret_cast<uintptr_t>(module));
    if (r < 0) return DisableThreadLibraryCalls(module);
    return r;
}

using core::trim, core::trim_end;

// Title debug output goes to our log (no debugger needs to be attached).
void debug_output(const std::string& text) {
    const std::string_view t = trim(text);
    vicious_loader_note_title_output(t.data(), t.size());
    log(Level::Info, "title", std::string(trim_end(text)));
}

void WINAPI output_debug_string_a(const char* text) {
    if (text) debug_output(narrow(text));
}
void WINAPI output_debug_string_w(const wchar_t* text) {
    if (text) debug_output(wide(text));
}

// VICIOUS_GAME_LANGUAGE=<locale> (off unless set; e.g. es-MX, zh-CN, fr-FR):
// the locale the title is told is the user's (GetUserDefaultLocaleName,
// which it calls at its start, then LocaleNameToLCID, to choose the language
// of its text and subtitles). Empty, auto, default or system: the system's.
// At most 32 letters, digits, `-` and `_` (an `_` taken as `-`); anything
// else is ignored with a warning. Said once, at the title's first call.
std::optional<std::wstring> game_language() {
    static const std::optional<std::wstring> language = []() -> std::optional<std::wstring> {
        const auto v = env_trimmed("VICIOUS_GAME_LANGUAGE");
        std::string tag = v ? *v : std::string();
        const std::string lower = core::lower(tag);
        if (tag.empty() || lower == "auto" || lower == "default" || lower == "system") {
            log(Level::Info, "kernel",
                "game language: the system's locale (VICIOUS_GAME_LANGUAGE unset, or auto) value=" +
                    (tag.empty() ? std::string("unset") : tag));
            return std::nullopt;
        }
        const bool good = tag.size() <= 32 && std::all_of(tag.begin(), tag.end(), [](char c) {
                              return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                     c == '-' || c == '_';
                          });
        if (!good) {
            log(Level::Warn, "kernel",
                "game language: VICIOUS_GAME_LANGUAGE is no locale tag, the system's locale is kept value=" + tag);
            return std::nullopt;
        }
        std::replace(tag.begin(), tag.end(), '_', '-');
        log(Level::Info, "kernel",
            "game language: the title is told the locale " + tag + " in place of the system's (VICIOUS_GAME_LANGUAGE)");
        return std::wstring(tag.begin(), tag.end());
    }();
    return language;
}

// GetUserDefaultLocaleName: VICIOUS_GAME_LANGUAGE's locale when set (the
// UTF-16 units written, the terminating zero counted; 0 with
// ERROR_INSUFFICIENT_BUFFER where it does not fit), else the host's.
int WINAPI get_user_default_locale_name(wchar_t* out, int cap) {
    if (const auto locale = game_language()) {
        const size_t need = locale->size() + 1;
        if (out == nullptr || cap <= 0 || size_t(cap) < need) {
            SetLastError(kInsufficientBuffer);
            return 0;
        }
        std::memcpy(out, locale->c_str(), need * sizeof(wchar_t));
        return int(need);
    }
    return ::GetUserDefaultLocaleName(out, cap);
}

// The CRT's exit, through which the title's entry point returns: the code
// and the caller logged, then the host's exit.
[[noreturn]] void __cdecl title_exit(int code) {
    log(Level::Info, "kernel", "title: exits code=" + std::to_string(code) + " from=" + callers());
    title_exits(true);
    std::exit(code);
}

// The CRT's _exit (no exit functions run): the same.
[[noreturn]] void __cdecl title_exit_now(int code) {
    log(Level::Info, "kernel", "title: exits at once code=" + std::to_string(code) + " from=" + callers());
    title_exits(true);
    core::log_flush();
    std::_Exit(code);
}

// The CRT's abort (also reached from terminate): logged like exit.
[[noreturn]] void __cdecl title_abort() {
    log(Level::Error, "kernel", "title: aborts from=" + callers());
    title_exits(false);
    std::abort();
}

// The CRT's terminate and the STL's invalid-argument exit: logged, then the
// host's abort.
[[noreturn]] void __cdecl title_terminate() {
    log(Level::Error, "kernel", "title: calls terminate from=" + callers());
    title_exits(false);
    std::abort();
}

[[noreturn]] void __cdecl title_invalid_parameter() {
    log(Level::Error, "kernel", "title: passed an invalid parameter from=" + callers());
    title_exits(false);
    std::abort();
}

// The title's unhandled-exception filter. Ours stands in front of it and
// reports the crash first; the title still gets its own back.
std::atomic<uintptr_t> g_title_filter{0};
// A crash was reported: the title's end after it keeps nothing.
std::atomic<bool> g_crashed{false};

// Only the current process is logged, the log written out first: nothing runs
// after it.
BOOL WINAPI terminate_process(HANDLE process, UINT code) {
    if (process == GetCurrentProcess() || GetProcessId(process) == GetCurrentProcessId()) {
        log(Level::Info, "kernel", "title: terminates the process code=" + std::to_string(code) + " from=" + callers());
        core::log_flush();
        // Behind fall just saves handed in squatted for, moment.
        if (!g_crashed.load(std::memory_order_acquire))
            title_exits(true);
        else if (saves_wait_there())
            saves_before_failure("the title ends itself after a crash");
        else
            saves_written(3000);
    }
    return TerminateProcess(process, code);
}

LONG WINAPI report_unhandled(EXCEPTION_POINTERS* info) {
    g_crashed.store(true, std::memory_order_release);
    vicious_loader_report_unhandled(info);
    // (Belly itself torn: nobody leans on it one breath more.)
    constexpr DWORD kHeapDamaged = 0xC0000374u;
    if (info->ExceptionRecord->ExceptionCode != kHeapDamaged) saves_before_failure("a crash");
    const uintptr_t filter = g_title_filter.load(std::memory_order_acquire);
    if (filter == 0) return EXCEPTION_CONTINUE_SEARCH;
    const LONG says = reinterpret_cast<LPTOP_LEVEL_EXCEPTION_FILTER>(filter)(info);
    if (says == EXCEPTION_CONTINUE_EXECUTION) saves_failure_over();
    return says;
}

uintptr_t WINAPI set_unhandled_exception_filter(uintptr_t filter) {
    SetUnhandledExceptionFilter(report_unhandled);
    return g_title_filter.exchange(filter, std::memory_order_acq_rel);
}

// The title's main arguments: what the C runtime's __argc and __argv would
// hold in a process of its own.
std::atomic<int*> g_argc{nullptr};
std::atomic<char***> g_argv{nullptr};

int* __cdecl p_argc() {
    if (int* argc = g_argc.load(std::memory_order_acquire)) return argc;
    static auto host_argc = host<int* (*)()>("ucrtbase.dll", "__p___argc");
    return host_argc();
}

char*** __cdecl p_argv() {
    if (char*** argv = g_argv.load(std::memory_order_acquire)) return argv;
    static auto host_argv = host<char*** (*)()>("ucrtbase.dll", "__p___argv");
    return host_argv();
}

// Taken here and not handed to the host's C runtime, which keeps a single
// callback for the process and ends it at a second (terminate); the host
// program's own start-up may have registered one first. The title's is not
// called: it would run at the title's return from main, where the process
// ends.
void __cdecl register_thread_local_exe_atexit_callback(uintptr_t) {}

void __cdecl on_abort(int) {
    void* frames[40];
    const USHORT n = RtlCaptureStackBackTrace(0, 40, frames, nullptr);
    std::string stack;
    for (USHORT i = 0; i < n; ++i) {
        char name[512];
        const size_t len = vicious_loader_locate(reinterpret_cast<uintptr_t>(frames[i]), name, sizeof name);
        if (i) stack += " < ";
        stack.append(name, len < sizeof name ? len : sizeof name);
    }
    std::string thread = "unnamed";
    PWSTR description = nullptr;
    if (SUCCEEDED(GetThreadDescription(GetCurrentThread(), &description)) && description) {
        if (description[0]) thread = utf8(description);
        LocalFree(description);
    }
    const std::string text = "host abort (the process exits with code 3) on thread ThreadId(" +
                             std::to_string(GetCurrentThreadId()) + ") (" + thread + "): " + stack;
    vicious_loader_log_crash(text.data(), text.size());
    input::leave_windows_as_found();
    saves_before_failure("an abort");
}

}  // namespace

const Module& kernel_module() {
    static const Module m{
        "kernel",
        {"kernel32.dll", "kernelbase.dll", "api-ms-win-core-libraryloader-*", "api-ms-win-core-localization-*",
         "api-ms-win-core-processthreads-*", "api-ms-win-core-debug-*", "api-ms-win-core-errorhandling-*",
         "api-ms-win-crt-runtime-*"},
        {
            exported("GetModuleHandleW", get_module_handle_w),
            exported("GetModuleHandleA", get_module_handle_a),
            exported("GetModuleFileNameW", get_module_file_name_w),
            exported("GetModuleFileNameA", get_module_file_name_a),
            exported("GetUserDefaultLocaleName", get_user_default_locale_name),
            exported("LoadLibraryExA", load_library_ex_a),
            exported("LoadLibraryExW", load_library_ex_w),
            exported("LoadLibraryA", load_library_a),
            exported("LoadLibraryW", load_library_w),
            exported("GetProcAddress", get_proc_address),
            exported("FreeLibrary", free_library),
            exported("DisableThreadLibraryCalls", disable_thread_library_calls),
            exported("OutputDebugStringA", output_debug_string_a),
            exported("OutputDebugStringW", output_debug_string_w),
            exported("exit", title_exit),
            exported("_exit", title_exit_now),
            exported("abort", title_abort),
            exported("terminate", title_terminate),
            exported("_invalid_parameter_noinfo_noreturn", title_invalid_parameter),
            exported("TerminateProcess", terminate_process),
            exported("SetUnhandledExceptionFilter", set_unhandled_exception_filter),
            exported("__p___argc", p_argc),
            exported("__p___argv", p_argv),
            exported("_register_thread_local_exe_atexit_callback", register_thread_local_exe_atexit_callback),
        },
    };
    return m;
}

}  // namespace vicious::hle

using namespace vicious::hle;

extern "C" {

// Set once, before the title starts; without it the title reads ours from
// the host's C runtime, where its first argument is our subcommand (the
// title compares argv[1] alone with -skipToIIS).
void vicious_hle_set_title_args(const char* const* args, const size_t* lens, size_t count) {
    if (g_argc.load()) return;
    std::vector<char*> strings;
    for (size_t i = 0; i < count; ++i) {
        const std::string_view a(args[i], lens[i]);
        // An argument with a NUL inside is left out.
        if (a.find('\0') != std::string_view::npos) continue;
        char* copy = new char[a.size() + 1];
        std::memcpy(copy, a.data(), a.size());
        copy[a.size()] = '\0';
        strings.push_back(copy);
    }
    int* argc = new int(int(strings.size()));
    // The vector ends with a null pointer, as the C runtime's does.
    char** vector = new char*[strings.size() + 1];
    for (size_t i = 0; i < strings.size(); ++i) vector[i] = strings[i];
    vector[strings.size()] = nullptr;
    char*** argv = new char**(vector);
    g_argv.store(argv, std::memory_order_release);
    g_argc.store(argc, std::memory_order_release);
}

// Logs where the host C runtime's abort was called from: an exit with code 3
// the title's own hooks never see, from inside a host DLL the title passes
// through to or from ours. The handler returns, and the abort goes on.
void vicious_hle_report_host_aborts(void) { std::signal(SIGABRT, on_abort); }

}  // extern "C"
