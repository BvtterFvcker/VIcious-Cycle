// Where the user's files live, and the guard that keeps game-derived data out
// of the source tree (Hydrogen phase 7.2).
//
// Each folder comes from its environment variable, else its default
// (vicious_core_dir). The guard: a folder below a directory holding the
// source tree's marker (.vicious-root) is refused for game-derived data
// (caches, converted assets, prepared images, logs with game data), except
// below that directory's saves, logs and cache. The tree this program was
// built from is checked first (its marker is where the build says), then
// every directory above the folder.
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "bridge/core.h"
#include "core/pad.h"

#ifndef VICIOUS_SOURCE_DIR
#define VICIOUS_SOURCE_DIR ""
#endif

namespace vicious::core {

namespace {

namespace fs = std::filesystem;

constexpr const wchar_t* ROOT_MARKER = L".vicious-root";
constexpr const wchar_t* KEPT_INSIDE[] = {L"saves", L"logs", L"cache"};

std::wstring wide(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(std::max(n, 0)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::string narrow(std::wstring_view w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(std::max(n, 0)), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::optional<std::wstring> env_path(const wchar_t* name) {
    const DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (n <= 1) return std::nullopt;
    std::wstring v(n, L'\0');
    const DWORD got = GetEnvironmentVariableW(name, v.data(), n);
    v.resize(got);
    if (v.empty()) return std::nullopt;
    return v;
}

// `.` dropped and `..` taken back, lexically.
fs::path normalized(const fs::path& p) { return p.lexically_normal(); }

bool is_file(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}

// Component by component, case aside (Windows paths).
bool starts_with(const fs::path& path, const fs::path& root) {
    auto a = path.begin();
    for (auto b = root.begin(); b != root.end(); ++b, ++a) {
        if (b->empty()) continue;
        if (a == path.end()) return false;
        if (_wcsicmp(a->c_str(), b->c_str()) != 0) return false;
    }
    return true;
}

// The source tree as built: the project's root, which holds the marker.
std::optional<fs::path> compiled_root() {
    const std::wstring dir = wide(VICIOUS_SOURCE_DIR);
    if (dir.empty()) return std::nullopt;
    const fs::path root(dir);
    if (is_file(root / ROOT_MARKER)) return root;
    return std::nullopt;
}

// Absolute, the part that exists resolved by the file system, the rest
// added lexically; nothing where no part of it can be resolved.
std::optional<fs::path> resolved(const fs::path& path, std::string& why) {
    std::error_code ec;
    fs::path absolute = path.is_absolute() ? path : fs::current_path(ec) / path;
    if (ec) {
        why = "cannot resolve " + narrow(path.native()) + ": " + ec.message();
        return std::nullopt;
    }
    fs::path out = fs::weakly_canonical(absolute, ec);
    if (ec) {
        why = "cannot resolve " + narrow(path.native()) + ": " + ec.message();
        return std::nullopt;
    }
    return normalized(out);
}

std::string inside_text(const fs::path& path, const fs::path& root) {
    return "refusing to use " + narrow(path.native()) +
           " for game-derived data: it is inside the vicious source tree (" + narrow(root.native()) +
           "). Keep game files, caches and outputs outside the repository";
}

// 1 allowed; 0 inside the tree; -1 not resolved. `why` when not 1.
int32_t outside_repo(const fs::path& path, std::string& why) {
    const std::optional<fs::path> r = resolved(path, why);
    if (!r) return -1;
    auto kept = [&](const fs::path& root) {
        return std::any_of(std::begin(KEPT_INSIDE), std::end(KEPT_INSIDE),
                           [&](const wchar_t* d) { return starts_with(*r, root / d); });
    };
    if (const std::optional<fs::path> built = compiled_root()) {
        std::error_code ec;
        const fs::path root = fs::canonical(*built, ec);
        if (!ec && is_file(root / ROOT_MARKER) && starts_with(*r, root) && !kept(root)) {
            why = inside_text(path, root);
            return 0;
        }
    }
    for (fs::path at = *r;; at = at.parent_path()) {
        if (is_file(at / ROOT_MARKER) && !kept(at)) {
            why = inside_text(path, at);
            return 0;
        }
        if (at == at.parent_path() || at.empty()) break;
    }
    return 1;
}

// `%LOCALAPPDATA%\VIcious\<name>` (else the XDG or home cache).
std::optional<fs::path> default_dir(const wchar_t* name) {
    std::optional<std::wstring> base = env_path(L"LOCALAPPDATA");
    if (!base) base = env_path(L"XDG_CACHE_HOME");
    std::optional<fs::path> at;
    if (base)
        at = fs::path(*base);
    else if (const auto home = env_path(L"HOME"))
        at = fs::path(*home) / L".cache";
    if (!at) return std::nullopt;
    return *at / L"VIcious" / name;
}

std::optional<fs::path> source_tree() {
    const std::optional<fs::path> built = compiled_root();
    if (!built) return std::nullopt;
    return normalized(*built);
}

constexpr std::string_view NO_USER_DIR =
    "cannot determine a user directory; set VICIOUS_CACHE_DIR and VICIOUS_DATA_DIR";

size_t give(const std::string& s, char* out, size_t room) {
    if (s.size() <= room && out) std::memcpy(out, s.data(), s.size());
    return s.size();
}

}  // namespace

}  // namespace vicious::core

extern "C" size_t vicious_core_dir(int32_t which, char* out, size_t room) {
    using namespace vicious::core;
    std::optional<fs::path> dir;
    switch (which) {
        case 0:
            if (auto v = env_path(L"VICIOUS_GAME_DIR")) dir = fs::path(*v);
            break;
        case 1:
            if (auto v = env_path(L"VICIOUS_CACHE_DIR"))
                dir = fs::path(*v);
            else
                dir = default_dir(L"cache");
            break;
        case 2:
            if (auto v = env_path(L"VICIOUS_DATA_DIR"))
                dir = fs::path(*v);
            else if (auto tree = source_tree())
                dir = *tree / L"saves";
            else
                dir = default_dir(L"data");
            break;
        default: break;
    }
    if (!dir) return 0;
    return give(narrow(dir->native()), out, room);
}

extern "C" size_t vicious_core_dir_error(char* out, size_t room) {
    return vicious::core::give(std::string(vicious::core::NO_USER_DIR), out, room);
}

extern "C" int32_t vicious_core_outside_repo(const char* path, size_t len, char* why, size_t room, size_t* why_len) {
    using namespace vicious::core;
    std::string text;
    const int32_t r = outside_repo(fs::path(wide(std::string_view(path, len))), text);
    const size_t n = std::min(text.size(), room);
    if (why && n) std::memcpy(why, text.data(), n);
    if (why_len) *why_len = n;
    return r;
}

extern "C" int32_t vicious_core_subdir(const char* root, size_t root_len, const char* sub, size_t sub_len, char* out,
                                      size_t room, size_t* out_len) {
    using namespace vicious::core;
    const fs::path dir = fs::path(wide(std::string_view(root, root_len))) / wide(std::string_view(sub, sub_len));
    std::string text;
    int32_t ok = outside_repo(dir, text) == 1 ? 1 : 0;
    if (ok) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (ec) {
            text = "creating " + narrow(dir.native()) + ": " + ec.message();
            ok = 0;
        } else {
            text = narrow(dir.native());
        }
    }
    const size_t n = std::min(text.size(), room);
    if (out && n) std::memcpy(out, text.data(), n);
    if (out_len) *out_len = n;
    return ok;
}

