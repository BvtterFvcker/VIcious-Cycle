// Where the user's files live, and the guard over them (paths.h).
#include "core/paths.h"

#include <windows.h>

#include <algorithm>
#include <cwchar>
#include <system_error>

#include "core/text.h"

#ifndef VICIOUS_SOURCE_DIR
#define VICIOUS_SOURCE_DIR ""
#endif

namespace vicious::core {

namespace {

namespace fs = std::filesystem;

// The file that marks a source tree's root, and its folders that may hold
// data made from the game.
constexpr const wchar_t* ROOT_MARKER = L".vicious-root";
constexpr const wchar_t* KEPT_INSIDE[] = {L"saves", L"logs", L"cache"};

std::optional<fs::path> env_path(const wchar_t* name) {
    std::wstring v(GetEnvironmentVariableW(name, nullptr, 0), L'\0');
    v.resize(GetEnvironmentVariableW(name, v.data(), DWORD(v.size())));
    if (v.empty()) return std::nullopt;
    return fs::path(std::move(v));
}

bool is_root(const fs::path& dir) {
    std::error_code ec;
    return fs::is_regular_file(dir / ROOT_MARKER, ec);
}

// Whether `path` is `root` or below it: part by part, case aside.
bool below(const fs::path& path, const fs::path& root) {
    auto a = path.begin();
    for (const fs::path& b : root) {
        if (b.empty()) continue;
        if (a == path.end() || _wcsicmp(a->c_str(), b.c_str()) != 0) return false;
        ++a;
    }
    return true;
}

// The source tree this program was built from, where it still is.
std::optional<fs::path> source_tree() {
    const fs::path root(utf16(VICIOUS_SOURCE_DIR));
    if (root.empty() || !is_root(root)) return std::nullopt;
    return root.lexically_normal();
}

std::optional<fs::path> default_folder(const wchar_t* name) {
    std::optional<fs::path> base = env_path(L"LOCALAPPDATA");
    if (base) *base = *base / L"VIcious" / name;
    return base;
}

}  // namespace

std::optional<fs::path> game_folder() { return env_path(L"VICIOUS_GAME_DIR"); }

std::optional<fs::path> cache_folder() {
    if (auto set = env_path(L"VICIOUS_CACHE_DIR")) return set;
    return default_folder(L"cache");
}

std::optional<fs::path> data_folder() {
    if (auto set = env_path(L"VICIOUS_DATA_DIR")) return set;
    if (auto tree = source_tree()) return *tree / L"saves";
    return default_folder(L"data");
}

fs::path exe_path() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
        if (n < path.size()) {
            path.resize(n);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

fs::path project_folder() {
    for (fs::path dir = exe_path().parent_path(); !dir.empty(); dir = dir.parent_path()) {
        if (is_root(dir)) return dir;
        if (dir == dir.root_path()) break;
    }
    return {};
}

std::string refused(const fs::path& path) {
    std::error_code ec;
    // The part that exists resolved by the file system, the rest added.
    const fs::path real = fs::weakly_canonical(fs::absolute(path, ec), ec).lexically_normal();
    if (ec) return "cannot resolve " + utf8(path.native()) + ": " + ec.message();
    const auto holds = [&](const fs::path& root) {
        return is_root(root) && below(real, root) &&
               std::none_of(std::begin(KEPT_INSIDE), std::end(KEPT_INSIDE),
                            [&](const wchar_t* kept) { return below(real, root / kept); });
    };
    const auto inside = [&](const fs::path& root) {
        return "refusing to use " + utf8(path.native()) + " for game-derived data: it is inside the vicious source tree (" +
               utf8(root.native()) + "). Keep game files, caches and outputs outside the repository";
    };
    if (const std::optional<fs::path> tree = source_tree()) {
        const fs::path root = fs::canonical(*tree, ec);
        if (!ec && holds(root)) return inside(root);
    }
    for (fs::path at = real; !at.empty(); at = at.parent_path()) {
        if (holds(at)) return inside(at);
        if (at == at.parent_path()) break;
    }
    return {};
}

std::string make_folder(const fs::path& path) {
    if (std::string why = refused(path); !why.empty()) return why;
    std::error_code ec;
    fs::create_directories(path, ec);
    return ec ? "creating " + utf8(path.native()) + ": " + ec.message() : std::string();
}

}  // namespace vicious::core
