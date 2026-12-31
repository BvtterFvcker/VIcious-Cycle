// Windows' own store of compiled pipelines (%LOCALAPPDATA%\D3DSCache, a folder
// for each program). Direct3D adds what the driver compiles for this program to
// it and never takes anything out: with every update of the shader translator
// the pipelines of the one before stayed, some 6 GB each time.
//
// A Prepare that has to make its pipelines anew (another translator, another
// graphics driver, or a cache emptied by the player) deletes this program's
// folder first, before the device is made and Direct3D opens it. What is still
// right is in our own entries (blobs.cpp) and comes from there as before. The
// store it was done for is noted beside them, so a Prepare that was stopped
// goes on with what it has made.
//
// Each folder names its programs in a table of an SQLite file (app_id); it is
// read with the SQLite that is part of Windows. A folder that names another
// program, or cannot be read, is left alone.
#include "gpu/pipeline/shared.h"

#include <windows.h>

#include <winsqlite/winsqlite3.h>

#include <cwctype>
#include <filesystem>
#include <fstream>

namespace vicious::gpu::pipeline {

namespace {

namespace fs = std::filesystem;

constexpr const char* TARGET = "vicious_gpu::pipeline::winstore";

std::wstring lowered(std::wstring_view path) {
    std::wstring out(path);
    while (!out.empty() && out.back() == L'\\') out.pop_back();
    for (wchar_t& c : out) c = std::towlower(c);
    return out;
}

// The SQLite of Windows, as far as it is used here.
struct Sqlite {
    decltype(&sqlite3_open_v2) open = nullptr;
    decltype(&sqlite3_close) close = nullptr;
    decltype(&sqlite3_prepare_v2) prepare = nullptr;
    decltype(&sqlite3_step) step = nullptr;
    decltype(&sqlite3_column_text16) text = nullptr;
    decltype(&sqlite3_finalize) finalize = nullptr;

    bool load() {
        const HMODULE m = LoadLibraryExW(L"winsqlite3.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const auto get = [&](auto& f, const char* name) {
            f = m ? reinterpret_cast<std::remove_reference_t<decltype(f)>>(GetProcAddress(m, name)) : nullptr;
            return f != nullptr;
        };
        return get(open, "sqlite3_open_v2") && get(close, "sqlite3_close") && get(prepare, "sqlite3_prepare_v2") &&
               get(step, "sqlite3_step") && get(text, "sqlite3_column_text16") && get(finalize, "sqlite3_finalize");
    }

    // Whether the file at `path` names this program (by its path or its folder's) and no other.
    bool names_only(const fs::path& path, const std::wstring& exe, const std::wstring& folder) const {
        const std::u8string name = path.u8string();
        sqlite3* db = nullptr;
        sqlite3_stmt* rows = nullptr;
        size_t is_ours = 0, others = 0;
        if (open(reinterpret_cast<const char*>(name.c_str()), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK &&
            prepare(db, "SELECT exe_path FROM app_id", -1, &rows, nullptr) == SQLITE_OK) {
            while (step(rows) == SQLITE_ROW) {
                const auto* of = static_cast<const wchar_t*>(text(rows, 0));
                const std::wstring at = lowered(of ? of : L"");
                ++(at == exe || at == folder ? is_ours : others);
            }
        }
        finalize(rows);
        close(db);
        return is_ours != 0 && others == 0;
    }
};

// Deletes the files of `folder`, then the folder; the bytes deleted. A file
// in use ends it.
uint64_t delete_folder(const fs::path& folder) {
    std::error_code ec;
    uint64_t bytes = 0;
    std::vector<fs::path> files;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) files.push_back(it->path());
    for (const fs::path& f : files) {
        std::error_code no_size;
        const uint64_t size = fs::file_size(f, no_size);
        if (!fs::remove(f, ec)) return bytes;
        bytes += no_size ? 0 : size;
    }
    fs::remove(folder, ec);
    return bytes;
}

}  // namespace

void windows_store_renew(const std::string& stamp) {
    const auto* entries = blobs_entries();
    if (!entries || stamp.empty()) return;
    const fs::path note = *entries / "windows-store.txt";
    {
        std::ifstream in(note);
        std::string line;
        if (std::getline(in, line) && line == stamp) return;
    }
    wchar_t exe[32768], local[32768];
    const DWORD exe_len = GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe)));
    const DWORD local_len = GetEnvironmentVariableW(L"LOCALAPPDATA", local, DWORD(std::size(local)));
    Sqlite sqlite;
    if (exe_len == 0 || exe_len >= std::size(exe) || local_len == 0 || local_len >= std::size(local) || !sqlite.load()) {
        logf(Level::Info, TARGET, "windows' pipeline store: not looked for");
        return;
    }
    const std::wstring program = lowered(exe), folder = lowered(fs::path(exe).parent_path().native());
    uint64_t folders = 0, bytes = 0;
    std::error_code ec;
    for (fs::directory_iterator it(fs::path(local) / L"D3DSCache", ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        if (!it->is_directory(e) || it->is_symlink(e)) continue;
        bool ours = false;
        for (fs::directory_iterator f(it->path(), e), last; !e && f != last && !ours; f.increment(e))
            if (f->path().extension() == L".dxcache") ours = sqlite.names_only(f->path(), program, folder);
        if (!ours) continue;
        // (Spirit's half of every kept spear goes away here; those whose own half stays same would be passed over.)
        if (folders == 0) blobs_all_again(stamp, false);
        folders += 1;
        bytes += delete_folder(it->path());
    }
    fs::create_directories(*entries, ec);
    std::ofstream(note, std::ios::trunc) << stamp << "\n";
    logf(Level::Info, TARGET, "windows' pipeline store: the pipelines of an earlier build deleted folders={} mb={}",
         folders, bytes >> 20);
}

}  // namespace vicious::gpu::pipeline
