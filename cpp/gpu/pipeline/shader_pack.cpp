// The translated shaders packed in one file (step 8.10).
//
// A package carries its translated shaders as `shaders.pack` in the cache's
// shader folder in place of some 24,000 files in 256 folders: one file to
// unpack, move and open. It holds the entries as the folder does, named by
// the same 32-byte keys, so an entry is looked up in the folder first and in
// the pack after it; a shader neither holds is translated into the folder as
// before.
//
// The file: MAGIC; the translator it was made with (32 bytes); the count of
// entries (8 bytes); the entries' rows, by key: key (32 bytes), offset and
// size (8 bytes each, offsets from the file's start); then the entries' bytes.
// A pack of another translator holds no entry this one names: it is deleted
// when the cache opens it. `vicious shader-pack <folder> <file>` makes one.

#include "gpu/pipeline/shared.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <mutex>
#include <vector>

#include "bridge/gpupipeline.h"

namespace vicious::gpu::pipeline {

namespace {

namespace fs = std::filesystem;

constexpr const char* TARGET = "vicious_gpu::shader_cache";
constexpr char MAGIC[8] = {'V', 'C', 'S', 'H', 'P', 'K', '0', '1'};
constexpr size_t KEY = 32;
constexpr size_t HEAD = sizeof MAGIC + KEY + 8;
constexpr size_t ROW = KEY + 16;
constexpr std::string_view FILE_NAME = "shaders.pack";

int hex_value(wchar_t c) {
    if (c >= L'0' && c <= L'9') return c - L'0';
    if (c >= L'a' && c <= L'f') return c - L'a' + 10;
    if (c >= L'A' && c <= L'F') return c - L'A' + 10;
    return -1;
}

// `text`'s hex digits as bytes into `out`; false if any is not one.
bool hex_bytes(std::wstring_view text, uint8_t* out) {
    for (size_t i = 0; i + 1 < text.size(); i += 2) {
        const int hi = hex_value(text[i]), lo = hex_value(text[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i / 2] = uint8_t(hi << 4 | lo);
    }
    return true;
}

uint64_t load64(const uint8_t* p) {
    uint64_t v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

// The pack of the open cache, mapped for the run; `rows` null when there is
// none or it is not usable.
struct Mapped {
    HANDLE file = INVALID_HANDLE_VALUE;
    HANDLE mapping = nullptr;
    const uint8_t* bytes = nullptr;
    uint64_t size = 0;
    const uint8_t* rows = nullptr;
    uint64_t count = 0;
};

Mapped open_pack(const fs::path& root) {
    Mapped m;
    const fs::path path = root / FILE_NAME;
    m.file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                         FILE_FLAG_RANDOM_ACCESS, nullptr);
    if (m.file == INVALID_HANDLE_VALUE) return m;
    LARGE_INTEGER size{};
    const auto close = [&](std::string_view why, bool remove) {
        if (m.bytes) UnmapViewOfFile(m.bytes);
        if (m.mapping) CloseHandle(m.mapping);
        CloseHandle(m.file);
        m = Mapped{};
        std::error_code ec;
        if (remove) fs::remove(path, ec);
        logf(Level::Info, TARGET, "shader cache: the packed shaders not used: {}{}", why,
             remove ? (ec ? " (not deleted)" : " (deleted)") : "");
    };
    if (!GetFileSizeEx(m.file, &size) || uint64_t(size.QuadPart) < HEAD) {
        close("too short to be a pack", false);
        return m;
    }
    m.size = uint64_t(size.QuadPart);
    m.mapping = CreateFileMappingW(m.file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (m.mapping) m.bytes = static_cast<const uint8_t*>(MapViewOfFile(m.mapping, FILE_MAP_READ, 0, 0, 0));
    if (!m.bytes) {
        close("it could not be mapped", false);
        return m;
    }
    if (std::memcmp(m.bytes, MAGIC, sizeof MAGIC) != 0) {
        close("not a pack", false);
        return m;
    }
    const std::array<uint8_t, 32>& now = shader_cache_translator();
    if (std::memcmp(m.bytes + sizeof MAGIC, now.data(), KEY) != 0) {
        close("made by another translator", true);
        return m;
    }
    m.count = load64(m.bytes + sizeof MAGIC + KEY);
    if (m.count > (m.size - HEAD) / ROW) {
        close("its rows run past its end", false);
        return m;
    }
    m.rows = m.bytes + HEAD;
    logf(Level::Info, TARGET, "shader cache: {} translated shaders packed in {} ({} MB)", m.count, FILE_NAME,
         m.size >> 20);
    return m;
}

}  // namespace

std::span<const uint8_t> shader_pack_find(const fs::path& root, const uint8_t* key) {
    static std::once_flag once;
    static Mapped* pack = nullptr;
    std::call_once(once, [&] { pack = new Mapped(open_pack(root)); });
    if (!pack->rows) return {};
    size_t lo = 0, hi = size_t(pack->count);
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        const uint8_t* row = pack->rows + mid * ROW;
        const int c = std::memcmp(row, key, KEY);
        if (c == 0) {
            const uint64_t at = load64(row + KEY), n = load64(row + KEY + 8);
            if (at > pack->size || n > pack->size - at) return {};
            return {pack->bytes + at, size_t(n)};
        }
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return {};
}

}  // namespace vicious::gpu::pipeline

using namespace vicious::gpu::pipeline;

extern "C" {

// The entries of the shader folder `folder` (two-digit folders, files named
// by the key's other 62 digits) packed into `out`, with this build's
// translator. counts: entries packed, bytes. 0 done; 1 the folder holds none;
// 2 `out` could not be written.
int vicious_gpu_shader_pack_write(const uint16_t* folder, size_t folder_len, const uint16_t* out, size_t out_len,
                                  uint64_t counts[2]) {
    namespace fs = std::filesystem;
    const fs::path root(std::wstring(reinterpret_cast<const wchar_t*>(folder), folder_len));
    const fs::path to(std::wstring(reinterpret_cast<const wchar_t*>(out), out_len));
    struct Entry {
        std::array<uint8_t, KEY> key;
        fs::path path;
        uint64_t size;
    };
    std::vector<Entry> entries;
    std::error_code ec;
    for (fs::directory_iterator dir(root, ec), end; !ec && dir != end; dir.increment(ec)) {
        const std::wstring two = dir->path().filename().native();
        std::error_code e2;
        if (two.size() != 2 || !dir->is_directory(e2)) continue;
        for (fs::directory_iterator file(dir->path(), e2), end2; !e2 && file != end2; file.increment(e2)) {
            const std::wstring rest = file->path().filename().native();
            Entry e;
            std::error_code e3;
            if (rest.size() != 2 * KEY - 2 || !hex_bytes(two + rest, e.key.data())) continue;
            e.size = file->file_size(e3);
            if (e3) continue;
            e.path = file->path();
            entries.push_back(std::move(e));
        }
    }
    counts[0] = counts[1] = 0;
    if (entries.empty()) return 1;
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.key < b.key; });
    std::ofstream f(to, std::ios::binary | std::ios::trunc);
    if (!f) return 2;
    const std::array<uint8_t, 32>& translator = shader_cache_translator();
    const uint64_t count = entries.size();
    f.write(MAGIC, sizeof MAGIC);
    f.write(reinterpret_cast<const char*>(translator.data()), KEY);
    f.write(reinterpret_cast<const char*>(&count), 8);
    uint64_t at = HEAD + count * ROW;
    for (const Entry& e : entries) {
        f.write(reinterpret_cast<const char*>(e.key.data()), KEY);
        f.write(reinterpret_cast<const char*>(&at), 8);
        f.write(reinterpret_cast<const char*>(&e.size), 8);
        at += e.size;
    }
    std::vector<char> buf;
    for (const Entry& e : entries) {
        std::ifstream in(e.path, std::ios::binary);
        buf.resize(size_t(e.size));
        if (!in.read(buf.data(), std::streamsize(buf.size()))) return 2;
        f.write(buf.data(), std::streamsize(buf.size()));
        counts[1] += e.size;
    }
    counts[0] = count;
    return f.good() ? 0 : 2;
}

}  // extern "C"
