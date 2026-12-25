// Process-wide state the implementations need: where the title's images are
// mapped and the files they came from, the title's manifest values, and the
// console's millisecond timers.
#include "hle/runtime.h"

#include <windows.h>
#include <timeapi.h>

#include <atomic>
#include <cstring>
#include <mutex>

#pragma comment(lib, "winmm.lib")

#include "hle/common.h"

namespace vicious::hle {
namespace {

std::atomic<uintptr_t> g_main_image{0};

std::mutex g_paths_lock;
std::vector<std::pair<uintptr_t, std::wstring>>& paths() {
    static std::vector<std::pair<uintptr_t, std::wstring>> p;
    return p;
}

std::mutex g_title_lock;
Title& stored_title() {
    static Title t;
    return t;
}

// `path` made absolute against the current folder, as the system does;
// unchanged when that fails.
std::wstring absolute(const std::wstring& path) {
    if (path.empty()) return path;
    const DWORD n = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (n == 0) return path;
    std::wstring out(n, L'\0');
    const DWORD m = GetFullPathNameW(path.c_str(), n, out.data(), nullptr);
    if (m == 0 || m >= n) return path;
    out.resize(m);
    return out;
}

// The last component of a path (none for one ending in a separator or
// in `..`).
std::wstring_view file_name(std::wstring_view path) {
    while (!path.empty() && (path.back() == L'\\' || path.back() == L'/')) path.remove_suffix(1);
    const size_t at = path.find_last_of(L"\\/");
    std::wstring_view last = at == std::wstring_view::npos ? path : path.substr(at + 1);
    if (last.empty() || last == L"..") return {};
    if (last == L".") return {};
    return last;
}

std::string replace_all(std::string s, std::string_view from, std::string_view to) {
    size_t at = 0;
    while ((at = s.find(from, at)) != std::string::npos) {
        s.replace(at, from.size(), to);
        at += to.size();
    }
    return s;
}

std::string_view trim(std::string_view s) {
    // Unicode white space at both ends, as a trim makes it; the manifest's
    // is ASCII.
    auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

}  // namespace

std::optional<uintptr_t> main_image() {
    const uintptr_t base = g_main_image.load(std::memory_order_acquire);
    if (base == 0) return std::nullopt;
    return base;
}

std::optional<std::wstring> image_path(uintptr_t base) {
    std::lock_guard lock(g_paths_lock);
    for (const auto& [b, p] : paths())
        if (b == base) return p;
    return std::nullopt;
}

std::optional<uintptr_t> image_named(std::string_view file) {
    std::lock_guard lock(g_paths_lock);
    for (const auto& [b, p] : paths()) {
        const std::wstring_view name = file_name(p);
        if (!name.empty() && equal_ignoring_ascii_case(utf8(name), file)) return b;
    }
    return std::nullopt;
}

namespace {
std::once_flag g_loader_once;
TitleDllLoader g_loader;
std::atomic<bool> g_loader_set{false};
}  // namespace

void set_title_dll_loader(TitleDllLoader loader) {
    std::call_once(g_loader_once, [&] {
        g_loader = std::move(loader);
        g_loader_set.store(true, std::memory_order_release);
    });
}

int32_t load_title_dll(std::string_view file, uintptr_t& base, std::string& error) {
    if (!g_loader_set.load(std::memory_order_acquire)) return 0;
    return g_loader(file, base, error);
}

Title title() {
    std::lock_guard lock(g_title_lock);
    return stored_title();
}

// Each element of an XML text as its path from the root (`Game/TitleId`)
// and its trimmed text up to its first child, the predefined entities
// decoded; comments, CDATA sections, declarations and attributes skipped.
std::vector<std::pair<std::string, std::string>> elements(std::string_view text) {
    std::vector<std::pair<std::string, std::string>> out;
    std::vector<std::string_view> path;
    std::string_view rest = text;
    for (;;) {
        const size_t open = rest.find('<');
        if (open == std::string_view::npos) break;
        rest = rest.substr(open);
        size_t end;
        if (rest.starts_with("<!--")) {
            end = rest.find("-->");
            if (end != std::string_view::npos) end += 3;
        } else if (rest.starts_with("<![CDATA[")) {
            end = rest.find("]]>");
            if (end != std::string_view::npos) end += 3;
        } else {
            end = rest.find('>');
            if (end != std::string_view::npos) end += 1;
        }
        if (end == std::string_view::npos) break;
        const std::string_view tag = rest.substr(1, end - 2);
        rest = rest.substr(end);
        if (!tag.empty() && (tag[0] == '!' || tag[0] == '?')) continue;
        if (!tag.empty() && tag[0] == '/') {
            const std::string_view name = trim(tag.substr(1));
            for (size_t i = path.size(); i-- > 0;)
                if (path[i] == name) {
                    path.resize(i);
                    break;
                }
            continue;
        }
        const bool closed = !tag.empty() && tag.back() == '/';
        std::string_view bare = tag;
        while (!bare.empty() && bare.back() == '/') bare.remove_suffix(1);
        // The first word.
        size_t from = 0;
        while (from < bare.size() && (bare[from] == ' ' || bare[from] == '\t' || bare[from] == '\n' ||
                                      bare[from] == '\r' || bare[from] == '\f' || bare[from] == '\v'))
            ++from;
        size_t to = from;
        while (to < bare.size() && !(bare[to] == ' ' || bare[to] == '\t' || bare[to] == '\n' || bare[to] == '\r' ||
                                     bare[to] == '\f' || bare[to] == '\v'))
            ++to;
        path.push_back(bare.substr(from, to - from));
        const size_t next = rest.find('<');
        std::string body(trim(rest.substr(0, next == std::string_view::npos ? rest.size() : next)));
        body = replace_all(body, "&lt;", "<");
        body = replace_all(body, "&gt;", ">");
        body = replace_all(body, "&quot;", "\"");
        body = replace_all(body, "&apos;", "'");
        body = replace_all(body, "&amp;", "&");
        std::string joined;
        for (size_t i = 0; i < path.size(); ++i) {
            if (i) joined += '/';
            joined += path[i];
        }
        out.emplace_back(std::move(joined), std::move(body));
        if (closed) path.pop_back();
    }
    return out;
}

Title from_manifest(std::string_view text) {
    const auto found = elements(text);
    auto get = [&](std::string_view path) -> std::optional<std::string_view> {
        for (const auto& [p, t] : found)
            if (p == path) return std::string_view(t);
        return std::nullopt;
    };
    Title t;
    if (const auto id = get("Game/TitleId")) {
        // Hex, an optional '+' first.
        std::string_view s = *id;
        if (!s.empty() && s[0] == '+') s.remove_prefix(1);
        uint64_t v = 0;
        bool ok = !s.empty();
        for (char c : s) {
            int d;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
            else {
                ok = false;
                break;
            }
            v = v * 16 + uint64_t(d);
            if (v > UINT32_MAX) {
                ok = false;
                break;
            }
        }
        if (ok) t.id = uint32_t(v);
    }
    if (const auto store = get("Game/StoreId")) t.store_id = std::string(*store);
    if (const auto mb = get("Game/PersistentLocalStorage/SizeMB")) {
        std::string_view s = *mb;
        if (!s.empty() && s[0] == '+') s.remove_prefix(1);
        uint64_t v = 0;
        bool ok = !s.empty();
        for (char c : s) {
            if (c < '0' || c > '9' || v > (UINT64_MAX - uint64_t(c - '0')) / 10) {
                ok = false;
                break;
            }
            v = v * 10 + uint64_t(c - '0');
        }
        if (ok) t.storage_bytes = v << 20;
    }
    return t;
}

Title or_known(Title t, std::wstring_view exe_file) {
    constexpr std::wstring_view known = L"game_scarlett_master.exe";
    if (t.id != 0 || exe_file.size() != known.size() ||
        CompareStringOrdinal(exe_file.data(), int(exe_file.size()), known.data(), int(known.size()), TRUE) != CSTR_EQUAL)
        return t;
    t.id = 0x7952987A;
    if (t.store_id.empty()) t.store_id = "9NL3WWNZLZZN";
    if (t.storage_bytes == 0) t.storage_bytes = uint64_t(2048) << 20;
    log(Level::Warn, "runtime", "the title's description (MicrosoftGame.config) is missing or has no id: the known build's id is used");
    return t;
}

}  // namespace vicious::hle

using namespace vicious::hle;

namespace {
vicious_hle_title c_title(const Title& t) {
    return {t.id, t.store_id.data(), t.store_id.size(), reinterpret_cast<const uint16_t*>(t.storage.data()),
            t.storage.size(), t.storage_bytes};
}
}  // namespace

extern "C" {

void vicious_hle_set_main_image(uintptr_t base) { g_main_image.store(base, std::memory_order_release); }

uintptr_t vicious_hle_main_image(void) { return g_main_image.load(std::memory_order_acquire); }

void vicious_hle_set_image_path(uintptr_t base, const uint16_t* path, size_t len) {
    const std::wstring full = absolute(std::wstring(reinterpret_cast<const wchar_t*>(path), len));
    std::lock_guard lock(g_paths_lock);
    std::erase_if(paths(), [&](const auto& e) { return e.first == base; });
    paths().emplace_back(base, full);
}

void vicious_hle_forget_image(uintptr_t base) {
    std::lock_guard lock(g_paths_lock);
    std::erase_if(paths(), [&](const auto& e) { return e.first == base; });
}

void vicious_hle_set_title(const vicious_hle_title* t) {
    Title copy;
    copy.id = t->id;
    copy.store_id.assign(t->store_id, t->store_id_len);
    copy.storage.assign(reinterpret_cast<const wchar_t*>(t->storage), t->storage_len);
    copy.storage_bytes = t->storage_bytes;
    std::lock_guard lock(g_title_lock);
    stored_title() = std::move(copy);
}

void vicious_hle_title_from_manifest(const char* text, size_t len, void (*each)(void*, const vicious_hle_title*),
                                     void* context) {
    const Title t = from_manifest({text, len});
    const vicious_hle_title c = c_title(t);
    each(context, &c);
}

// Gives the process the console's millisecond timers. Titles pace themselves
// with short waits (the title's audio mixer sleeps about 4 ms per 5.3 ms
// block) and cannot tune the timer on the console; a desktop process waits
// in 15.6 ms ticks unless it asks for finer ones, and Windows 11 drops that
// request while the window is hidden unless the process opts out. The same
// for the clock: Windows may run a program whose window is not in front in
// its power saving mode, unless the process says it wants the full speed.
void vicious_hle_use_console_timers(void) {
    PROCESS_POWER_THROTTLING_STATE keep{};
    keep.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    keep.ControlMask = PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION | PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    keep.StateMask = 0;
    const bool kept = SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &keep, sizeof keep) != 0;
    log(kept ? Level::Info : Level::Warn, "runtime",
        std::string("the process runs at full speed with another window in front on=") + (kept ? "true" : "false"));
    timeBeginPeriod(1);
}

}  // extern "C"
