// Every pipeline the title creates, kept on disk as the title described it
// with the containers of its shaders, so that the next start can make the
// host pipeline of each before the title creates it (make.cpp's listed).
//
// The title creates its whole set while it loads, the same in every run:
// some 60,000 in its first seconds, before its menu (54,474 vertex and pixel
// pipelines, its 2,682 compute, 2,829 with a mesh stage), and some 23,500
// after the start is pressed, about 23 s before its world's first frame
// (21,984 of them with a mesh stage: the world's materials); tens more in
// minutes of play. It never says which of them a place in the world draws
// with: its own are precompiled, so it creates every permutation and binds
// what it needs. Compiled anew the second batch takes minutes (3.5 of them
// on 32 threads) and the title gives it 23 seconds; with this list they are
// compiled while the menu shows.
//
// A record is one creation: its shaders by stage and container hash, then
// the subobjects of its stream that the graphics state reads
// (GraphicsState::read), as the title passed them, with an input layout's
// elements and names written out in place of its pointers. A record
// replayed goes through the same reading as the title's call, so the list
// outlives a change to how those subobjects are read, and a change to the
// translator. A subobject type the reading newly takes is not in the
// records written before: the runs after such a change list those creations
// again, and the files are then to be deleted for a run to write anew.
//
// Three files beside the pipelines' blobs. FILE_NAME: TAG, then each record
// behind its length. SHADERS_FILE: the containers the records name.
// QUADS_FILE: the keys of the pipelines a draw asked a quad mask variant of,
// which the title says only at the draw (created_note_quad). A run appends
// what the files lack; creations are told apart by the key a title pipeline
// has across runs (make_key_of: the title's bytes can differ in their
// padding). A creation on the list since before the run (created_known) is
// nothing to note; the thread that makes another only puts its record aside
// (created_note), and whoever saves writes them (created_save: the blobs'
// writer, and the end). Where the start has not read the files, a run's first
// save does, and works out every record's key. A file's reading ends at the
// first record that does not read (one a kill cut short), and the next
// append writes over it. A record whose body does not read but whose length
// does is passed over and the reading goes on; the next append first checks the file is as this
// run read it (never lengthened with zeros, never a file of another kind or
// one that could not be read written over), and a cut-off tail is copied to
// a file beside it (`<name>.incomplete-<time>`) before it is written over.
#include "gpu/pipeline/shared.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstring>
#include <unordered_map>

#include "hle/zlib.h"

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::blobs";
constexpr const char* FILE_NAME = "created-pipelines.bin";
constexpr std::string_view TAG = "VICPSOS1";
// The containers of the listed creations' shaders, each behind its length.
constexpr const char* SHADERS_FILE = "created-shaders.bin";
constexpr std::string_view SHADERS_TAG = "VICPSHD1";
// The keys of the pipelines a draw asked a quad mask variant of, a line each.
constexpr const char* QUADS_FILE = "quad-pipelines.txt";

// The stages a record names, by their number in it.
constexpr const char* STAGES[8] = {"vertex", "pixel", "domain", "hull", "geometry", "compute", "amplification", "mesh"};

// The input layout's subobject type: the one whose data is pointers.
constexpr uint32_t INPUT_LAYOUT = 12;

void put32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; i++) out.push_back(uint8_t(v >> (8 * i)));
}

void put64(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 0; i < 8; i++) out.push_back(uint8_t(v >> (8 * i)));
}

bool starts_with(std::span<const uint8_t> bytes, std::string_view tag) {
    return bytes.size() >= tag.size() && std::memcmp(bytes.data(), tag.data(), tag.size()) == 0;
}

struct Reader {
    std::span<const uint8_t> rest;

    std::optional<std::span<const uint8_t>> bytes(size_t len) {
        if (len > rest.size()) return std::nullopt;
        const auto taken = rest.first(len);
        rest = rest.subspan(len);
        return taken;
    }
    std::optional<uint8_t> u8() {
        const auto b = bytes(1);
        if (!b) return std::nullopt;
        return (*b)[0];
    }
    std::optional<uint32_t> u32() {
        const auto b = bytes(4);
        if (!b) return std::nullopt;
        uint32_t v = 0;
        for (int i = 3; i >= 0; i--) v = v << 8 | (*b)[size_t(i)];
        return v;
    }
    std::optional<uint64_t> u64() {
        const auto b = bytes(8);
        if (!b) return std::nullopt;
        uint64_t v = 0;
        for (int i = 7; i >= 0; i--) v = v << 8 | (*b)[size_t(i)];
        return v;
    }
};

// What the start read of the files (created_known), never changed after: the
// keys of the records whose shaders are all stored, and the stored shaders'
// hashes.
struct Start {
    Keys keys;
    Keys shaders;
};
std::atomic<const Start*> START{nullptr};

bool at_start(Keys Start::*of, const std::string& text) {
    const Start* s = START.load(std::memory_order_acquire);
    if (!s) return false;
    const auto k = key_bytes(text);
    return k && (s->*of).contains(*k);
}

// This run's creations that START lacks: their keys and their shaders'
// hashes, and what of them is not looked up in the files yet (records by key,
// containers by hash); and the pipelines a draw asked a quad mask variant of.
struct Noted {
    std::unordered_set<std::string> keys;
    std::vector<std::pair<std::string, std::vector<uint8_t>>> fresh;
    std::unordered_set<std::string> shaders;
    std::vector<std::pair<std::string, std::vector<uint8_t>>> fresh_shaders;
    std::unordered_set<std::string> quads;
    std::vector<std::string> fresh_quads;
};

std::mutex NOTED_LOCK;
std::optional<Noted> NOTED;

// The files as the saves of this run know them: the keys of the list's
// records and the hashes of the stored containers (those of START not among
// them), how many are listed, each file's length up to its last whole record,
// and the pipelines with a quad mask variant.
struct Disk {
    std::unordered_set<std::string> keys;
    size_t listed = 0;
    uint64_t whole = 0;
    std::unordered_set<std::string> shaders;
    uint64_t shaders_whole = 0;
    std::unordered_set<std::string> quads;
};

std::mutex DISK_LOCK;
std::optional<Disk> DISK;

// Puts `file` (open to read and write) at `whole`, where the next records
// go. Usually it ends there already. A file shorter than that, or one with
// a whole record past it (another process wrote it), or one of another tag
// (or one this run could not read: `whole` 0 for a file of 8 bytes or more)
// is refused, nothing written. Else the tail past `whole` (a record a kill
// cut short) is copied to a file beside it first, then cut.
bool position(HANDLE file, const std::filesystem::path& path, uint64_t whole, std::string_view tag,
              std::string& error) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size)) {
        error = os_error_text(GetLastError());
        return false;
    }
    const uint64_t end = uint64_t(size.QuadPart);
    if (end == whole) {
        LARGE_INTEGER at{};
        at.QuadPart = LONGLONG(whole);
        if (SetFilePointerEx(file, at, nullptr, FILE_BEGIN)) return true;
        error = os_error_text(GetLastError());
        return false;
    }
    if (end < whole) {
        error = "the list was shortened while in use";
        return false;
    }
    if (end - whole > (uint64_t(1) << 30)) {
        error = "the list holds a gigabyte or more past what this run read";
        return false;
    }
    std::vector<uint8_t> tail(size_t(end - whole));
    {
        LARGE_INTEGER at{};
        at.QuadPart = LONGLONG(whole);
        DWORD got = 0;
        if (!SetFilePointerEx(file, at, nullptr, FILE_BEGIN) ||
            !ReadFile(file, tail.data(), DWORD(tail.size()), &got, nullptr) || got != tail.size()) {
            error = std::format("the list's tail cannot be read ({})", os_error_text(GetLastError()));
            return false;
        }
    }
    if (whole == 0) {
        const size_t n = std::min<size_t>(tail.size(), tag.size());
        if (n == tag.size() || std::memcmp(tail.data(), tag.data(), n) != 0) {
            error = "a list of another kind, or one this run could not read: left as it is";
            return false;
        }
    } else if (tail.size() >= 4) {
        const uint32_t len = uint32_t(tail[0]) | uint32_t(tail[1]) << 8 | uint32_t(tail[2]) << 16 |
                             uint32_t(tail[3]) << 24;
        if (uint64_t(len) <= tail.size() - 4) {
            error = "the list grew while in use";
            return false;
        }
    }
    const uint64_t nanos = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                        std::chrono::system_clock::now().time_since_epoch())
                                        .count());
    std::filesystem::path side = path;
    side.replace_extension(std::format("incomplete-{}", nanos));
    const HANDLE backup = CreateFileW(side.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (backup == INVALID_HANDLE_VALUE) {
        error = std::format("the list's tail cannot be set aside ({})", os_error_text(GetLastError()));
        return false;
    }
    DWORD wrote = 0;
    const bool saved = WriteFile(backup, tail.data(), DWORD(tail.size()), &wrote, nullptr) != 0 &&
                       wrote == tail.size() && FlushFileBuffers(backup) != 0;
    const DWORD saved_error = GetLastError();
    CloseHandle(backup);
    if (!saved) {
        error = std::format("the list's tail cannot be set aside ({})", os_error_text(saved_error));
        return false;
    }
    logf(Level::Warn, TARGET, "pipeline list: an incomplete tail set aside tail={} whole={} end={}",
         side.filename().string(), whole, end);
    FILE_END_OF_FILE_INFO cut{};
    cut.EndOfFile.QuadPart = LONGLONG(whole);
    LARGE_INTEGER at{};
    at.QuadPart = LONGLONG(whole);
    if (!SetFileInformationByHandle(file, FileEndOfFileInfo, &cut, sizeof cut) ||
        !SetFilePointerEx(file, at, nullptr, FILE_BEGIN)) {
        error = os_error_text(GetLastError());
        return false;
    }
    return true;
}

std::vector<uint8_t> read_or_empty(const std::filesystem::path& path) {
    std::vector<uint8_t> out;
    uint32_t error = 0;
    if (!read_file(path, out, &error)) out.clear();
    return out;
}

// Writes `bodies`, each behind its length, at `whole` of the file at `path`
// (behind `tag` in a new file); the file's length then.
std::optional<uint64_t> append(const std::filesystem::path& path, uint64_t whole, std::string_view tag,
                               const std::vector<std::pair<std::string, std::vector<uint8_t>>>& bodies,
                               std::string& error) {
    std::vector<uint8_t> out;
    if (whole == 0) out.insert(out.end(), tag.begin(), tag.end());
    for (const auto& [name, body] : bodies) {
        put32(out, uint32_t(body.size()));
        out.insert(out.end(), body.begin(), body.end());
    }
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = os_error_text(GetLastError());
        return std::nullopt;
    }
    if (!position(file, path, whole, tag, error)) {
        CloseHandle(file);
        return std::nullopt;
    }
    bool ok = true;
    size_t at = 0;
    while (ok && at < out.size()) {
        const DWORD chunk = DWORD(std::min<size_t>(out.size() - at, 1u << 30));
        DWORD wrote = 0;
        ok = WriteFile(file, out.data() + at, chunk, &wrote, nullptr) != 0;
        if (ok && wrote == 0) {
            ok = false;
            SetLastError(ERROR_WRITE_FAULT);
        }
        at += wrote;
    }
    if (ok) ok = FlushFileBuffers(file) != 0;
    if (!ok) error = os_error_text(GetLastError());
    CloseHandle(file);
    if (!ok) return std::nullopt;
    return whole + out.size();
}

// The records of a file's bytes behind `tag`, each to `f`; the length up to
// the last whole one (0 for a file of another tag, or none).
template <class F>
uint64_t each_record(std::span<const uint8_t> bytes, std::string_view tag, F&& f) {
    if (!starts_with(bytes, tag)) return 0;
    Reader at{bytes.subspan(tag.size())};
    uint64_t whole = tag.size();
    while (const auto len = at.u32()) {
        const auto body = at.bytes(*len);
        if (!body) break;
        whole += 4 + uint64_t(*len);
        f(*body);
    }
    return whole;
}

// An input layout's names and elements from a record's data.
bool input_layout(std::span<const uint8_t> data, std::vector<std::string>& names,
                  std::vector<D3D12_INPUT_ELEMENT_DESC>& elements) {
    Reader at{data};
    const auto count = at.u32();
    if (!count) return false;
    std::vector<std::array<uint32_t, 6>> fields;
    for (uint32_t i = 0; i < *count; i++) {
        const auto len = at.u32();
        if (!len) return false;
        const auto name = at.bytes(*len);
        if (!name) return false;
        // (a name with a NUL in it is no C string)
        if (std::find(name->begin(), name->end(), uint8_t(0)) != name->end()) return false;
        names.emplace_back(reinterpret_cast<const char*>(name->data()), name->size());
        std::array<uint32_t, 6> f{};
        for (auto& v : f) {
            const auto w = at.u32();
            if (!w) return false;
            v = *w;
        }
        fields.push_back(f);
    }
    for (size_t i = 0; i < names.size(); i++) {
        const auto& f = fields[i];
        D3D12_INPUT_ELEMENT_DESC e{};
        e.SemanticName = names[i].c_str();
        e.SemanticIndex = f[0];
        e.Format = DXGI_FORMAT(int32_t(f[1]));
        e.InputSlot = f[2];
        e.AlignedByteOffset = f[3];
        e.InputSlotClass = D3D12_INPUT_CLASSIFICATION(int32_t(f[4]));
        e.InstanceDataStepRate = f[5];
        elements.push_back(e);
    }
    return true;
}

std::unordered_set<std::string> quads_of_disk() {
    std::unordered_set<std::string> out;
    const auto* dir = blobs_dir();
    if (!dir) return out;
    const std::vector<uint8_t> bytes = read_or_empty(*dir / QUADS_FILE);
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = text.substr(at, end - at);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty()) out.emplace(line);
        at = end + 1;
    }
    return out;
}

}  // namespace

// ---- Record ----

Record Record::make(bool stream) {
    Record r;
    if (stream) r.state = std::vector<uint8_t>();
    return r;
}

void Record::shader(const Shader& s) {
    size_t stage = std::size(STAGES);
    for (size_t i = 0; i < std::size(STAGES); i++) {
        if (std::string_view(STAGES[i]) == s.stage) stage = i;
    }
    uint64_t hash = 0;
    const auto r = std::from_chars(s.hash.data(), s.hash.data() + s.hash.size(), hash, 16);
    if (stage == std::size(STAGES) || s.hash.empty() || r.ec != std::errc{} || r.ptr != s.hash.data() + s.hash.size()) {
        return;
    }
    shaders.push_back(uint8_t(stage));
    put64(shaders, hash);
    count += 1;
}

void Record::subobject(uint32_t kind, const uint8_t* at, size_t size) {
    if (!state) return;
    std::vector<uint8_t> data;
    if (kind == INPUT_LAYOUT) {
        // An input layout's description lies at +8; its elements and their
        // names are the title's, alive for the call.
        D3D12_INPUT_LAYOUT_DESC layout;
        std::memcpy(&layout, at + 8, sizeof layout);
        if (layout.pInputElementDescs == nullptr) return;
        put32(data, layout.NumElements);
        for (UINT i = 0; i < layout.NumElements; i++) {
            D3D12_INPUT_ELEMENT_DESC e;
            std::memcpy(&e, layout.pInputElementDescs + i, sizeof e);
            const size_t len = e.SemanticName ? std::strlen(e.SemanticName) : 0;
            put32(data, uint32_t(len));
            data.insert(data.end(), reinterpret_cast<const uint8_t*>(e.SemanticName),
                        reinterpret_cast<const uint8_t*>(e.SemanticName) + len);
            for (const uint32_t field : {uint32_t(e.SemanticIndex), uint32_t(e.Format), uint32_t(e.InputSlot),
                                         uint32_t(e.AlignedByteOffset), uint32_t(e.InputSlotClass),
                                         uint32_t(e.InstanceDataStepRate)}) {
                put32(data, field);
            }
        }
    } else {
        // The subobject's data begins at +4.
        if (size > 4) data.assign(at + 4, at + size);
    }
    put32(*state, kind);
    put32(*state, uint32_t(data.size()));
    state->insert(state->end(), data.begin(), data.end());
}

std::vector<uint8_t> Record::body() const {
    std::vector<uint8_t> out{count};
    out.insert(out.end(), shaders.begin(), shaders.end());
    out.push_back(state ? 1 : 0);
    if (state) out.insert(out.end(), state->begin(), state->end());
    return out;
}

// ---- Listed ----

std::optional<Listed> created_record(std::span<const uint8_t> body) {
    Reader at{body};
    Listed out;
    const auto count = at.u8();
    if (!count) return std::nullopt;
    for (uint8_t i = 0; i < *count; i++) {
        const auto stage = at.u8();
        if (!stage || *stage >= std::size(STAGES)) return std::nullopt;
        const auto hash = at.u64();
        if (!hash) return std::nullopt;
        out.shaders.emplace_back(STAGES[*stage], std::format("{:016x}", *hash));
    }
    const auto stream = at.u8();
    if (!stream) return std::nullopt;
    // 0 only at the body's end, 1 a stream: any other byte is no record this
    // layer wrote.
    if (!((*stream == 0 && at.rest.empty()) || *stream == 1)) return std::nullopt;
    if (*stream != 0) {
        out.state.emplace();
        while (!at.rest.empty()) {
            const auto kind = at.u32();
            if (!kind) return std::nullopt;
            const auto len = at.u32();
            if (!len) return std::nullopt;
            const auto data = at.bytes(*len);
            if (!data) return std::nullopt;
            out.state->emplace_back(*kind, *data);
        }
    }
    return out;
}

const KnownState* Listed::graphics() const {
    if (!state) return nullptr;
    GraphicsState g;
    for (const auto& [kind, data] : *state) {
        if (kind == INPUT_LAYOUT) {
            std::vector<std::string> names;
            std::vector<D3D12_INPUT_ELEMENT_DESC> elements;
            if (!input_layout(data, names, elements)) continue;
            D3D12_INPUT_LAYOUT_DESC layout{elements.data(), UINT(elements.size())};
            // The layout fits at +8 of the 24 bytes; the state copies the
            // elements and their names.
            uint64_t subobject[3] = {kind, 0, 0};
            std::memcpy(reinterpret_cast<uint8_t*>(subobject) + 8, &layout, sizeof layout);
            g.read(kind, reinterpret_cast<const uint8_t*>(subobject));
        } else {
            // The type, then the data as the title had it at +4; the room of
            // the largest subobject, so a short record reads zeros.
            alignas(8) uint8_t subobject[4 + 336] = {};
            std::memcpy(subobject, &kind, 4);
            const size_t len = std::min<size_t>(data.size(), 336);
            if (len) std::memcpy(subobject + 4, data.data(), len);
            g.read(kind, subobject);
        }
    }
    return state_known(std::move(g));
}

std::string Listed::key(const KnownState* graphics) const {
    std::vector<std::pair<std::string_view, std::string_view>> named;
    named.reserve(shaders.size());
    for (const auto& [stage, hash] : shaders) named.emplace_back(stage, hash);
    return make_key_of(named, graphics);
}

// ---- the lists ----

bool created_listed(const std::string& key) { return at_start(&Start::keys, key); }

void created_note(const std::string& key, const Record& record, std::span<const ShaderRef> shaders) {
    if (!blobs_dir()) return;
    std::lock_guard g(NOTED_LOCK);
    if (!NOTED) NOTED.emplace();
    Noted& noted = *NOTED;
    if (!noted.keys.insert(key).second) return;
    noted.fresh.emplace_back(key, record.body());
    for (const auto& s : shaders) {
        if (at_start(&Start::shaders, s->hash) || !noted.shaders.insert(s->hash).second) continue;
        const Code c = s->container.get();
        noted.fresh_shaders.emplace_back(s->hash, std::vector<uint8_t>(c.span().begin(), c.span().end()));
    }
}

void created_note_quad(const std::string& key) {
    if (!blobs_dir()) return;
    std::lock_guard g(NOTED_LOCK);
    if (!NOTED) NOTED.emplace();
    if (NOTED->quads.insert(key).second) NOTED->fresh_quads.push_back(key);
}

bool created_waiting() {
    std::lock_guard g(NOTED_LOCK);
    return NOTED && (!NOTED->fresh.empty() || !NOTED->fresh_shaders.empty() || !NOTED->fresh_quads.empty());
}

// Appends what was put aside and the files lack: the containers first, so
// that the list names no shader the store has not. How many creations it
// wrote and how many the list holds then; nothing with no cache folder or
// nothing put aside. What a failed write leaves unwritten is put aside
// again.
std::optional<CreatedSave> created_save() {
    const auto* dir = blobs_dir();
    if (!dir) return std::nullopt;
    // Held over the writes: one save at a time.
    std::lock_guard held(DISK_LOCK);
    std::vector<std::pair<std::string, std::vector<uint8_t>>> fresh, fresh_shaders;
    std::vector<std::string> fresh_quads;
    {
        std::lock_guard g(NOTED_LOCK);
        if (!NOTED) return std::nullopt;
        fresh = std::exchange(NOTED->fresh, {});
        fresh_shaders = std::exchange(NOTED->fresh_shaders, {});
        fresh_quads = std::exchange(NOTED->fresh_quads, {});
    }
    if (fresh.empty() && fresh_shaders.empty() && fresh_quads.empty()) return std::nullopt;
    if (!DISK) {
        Disk d;
        {
            const CreatedList list = created_list();
            for (const auto body : list.records) {
                if (const auto r = created_record(body)) d.keys.insert(r->key(r->graphics()));
            }
            d.whole = list.whole;
        }
        d.listed = d.keys.size();
        const CreatedContainers stored = created_containers();
        for (const auto& [hash, bytes] : stored.of) d.shaders.insert(hash);
        d.shaders_whole = stored.whole;
        d.quads = quads_of_disk();
        DISK = std::move(d);
    }
    Disk& disk = *DISK;
    std::vector<std::pair<std::string, std::vector<uint8_t>>> new_shaders, fresh_new;
    for (auto& e : fresh_shaders) {
        if (!disk.shaders.contains(e.first) && !at_start(&Start::shaders, e.first)) new_shaders.push_back(std::move(e));
    }
    for (auto& e : fresh) {
        if (!disk.keys.contains(e.first) && !at_start(&Start::keys, e.first)) fresh_new.push_back(std::move(e));
    }
    std::vector<std::string> new_quads;
    for (auto& k : fresh_quads) {
        if (!disk.quads.contains(k)) new_quads.push_back(std::move(k));
    }
    auto put_back = [](std::vector<std::pair<std::string, std::vector<uint8_t>>> s,
                       std::vector<std::pair<std::string, std::vector<uint8_t>>> n, std::vector<std::string> q) {
        std::lock_guard g(NOTED_LOCK);
        if (!NOTED) return;
        for (auto& e : s) NOTED->fresh_shaders.push_back(std::move(e));
        for (auto& e : n) NOTED->fresh.push_back(std::move(e));
        for (auto& e : q) NOTED->fresh_quads.push_back(std::move(e));
    };
    CreatedSave result;
    if (!new_shaders.empty()) {
        if (const auto whole = append(*dir / SHADERS_FILE, disk.shaders_whole, SHADERS_TAG, new_shaders, result.error)) {
            disk.shaders_whole = *whole;
            for (auto& [hash, bytes] : new_shaders) disk.shaders.insert(hash);
        } else {
            put_back(std::move(new_shaders), std::move(fresh_new), std::move(new_quads));
            result.ok = false;
            return result;
        }
    }
    if (!fresh_new.empty()) {
        if (const auto whole = append(*dir / FILE_NAME, disk.whole, TAG, fresh_new, result.error)) {
            disk.whole = *whole;
        } else {
            put_back({}, std::move(fresh_new), std::move(new_quads));
            result.ok = false;
            return result;
        }
    }
    result.written = fresh_new.size();
    for (auto& [key, body] : fresh_new) disk.listed += disk.keys.insert(key).second ? 1 : 0;
    if (!new_quads.empty()) {
        std::string text;
        for (const auto& key : new_quads) text += key + "\n";
        bool ok = false;
        const HANDLE file = CreateFileW((*dir / QUADS_FILE).c_str(), FILE_APPEND_DATA,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            // Every byte, however many calls it takes.
            size_t done = 0;
            ok = true;
            while (ok && done < text.size()) {
                DWORD wrote = 0;
                if (WriteFile(file, text.data() + done, DWORD(text.size() - done), &wrote, nullptr) == 0) {
                    result.error = os_error_text(GetLastError());
                    ok = false;
                } else if (wrote == 0) {
                    result.error = "nothing written";
                    ok = false;
                }
                done += wrote;
            }
            CloseHandle(file);
        } else {
            result.error = os_error_text(GetLastError());
        }
        if (ok) {
            for (auto& k : new_quads) disk.quads.insert(std::move(k));
        } else {
            put_back({}, {}, std::move(new_quads));
            result.ok = false;
            return result;
        }
    }
    result.ok = true;
    result.listed = disk.listed;
    return result;
}

CreatedList created_list() {
    CreatedList out;
    const auto* dir = blobs_dir();
    if (!dir) return out;
    out.bytes = read_or_empty(*dir / FILE_NAME);
    out.whole = each_record(out.bytes, TAG, [&](std::span<const uint8_t> body) { out.records.push_back(body); });
    if (out.whole != 0 && out.whole != out.bytes.size())
        logf(Level::Warn, TARGET, "pipeline list: its end does not read, the next record goes there tail_bytes={}",
             out.bytes.size() - out.whole);
    return out;
}

CreatedContainers created_containers() {
    CreatedContainers out;
    const auto* dir = blobs_dir();
    if (!dir) return out;
    out.bytes = read_or_empty(*dir / SHADERS_FILE);
    out.whole = each_record(out.bytes, SHADERS_TAG, [&](std::span<const uint8_t> container) {
        out.of.insert_or_assign(hex(blake3_hash(container)).substr(0, 16), container);
    });
    return out;
}

void created_known(std::vector<Key> keys, const std::vector<std::string>& others, uint64_t whole,
                   const CreatedContainers& stored, std::unordered_set<std::string> quads) {
    std::vector<Key> shaders;
    shaders.reserve(stored.of.size());
    for (const auto& [hash, bytes] : stored.of) {
        if (const auto k = key_bytes(hash)) shaders.push_back(*k);
    }
    std::lock_guard held(DISK_LOCK);
    if (START.load(std::memory_order_relaxed)) return;
    const auto* start = new Start{Keys(std::move(keys)), Keys(std::move(shaders))};  // (for the run)
    START.store(start, std::memory_order_release);
    // (a save before this one read the files itself)
    if (DISK) return;
    Disk d;
    d.keys.insert(others.begin(), others.end());
    d.listed = start->keys.size() + d.keys.size();
    d.whole = whole;
    d.shaders_whole = stored.whole;
    d.quads = std::move(quads);
    DISK = std::move(d);
}

std::unordered_set<std::string> created_quads() { return quads_of_disk(); }

// Gives Prepare its list of pipelines on a PC where the game has never run.
// The package carries the list (the descriptions alone: LIST_PACKED, a zlib
// stream of FILE_NAME's bytes, beside QUADS_FILE and the drawn pipelines'
// keys), and the shaders it names come out of the game's own archive. They
// join the cache's files as a run's creations do (created_save), so a list
// half filled by a short run is completed too. Done once per package list
// (FILLED_FILE holds its hash); a cache that is cleared loses that as well.
void created_fill(const std::filesystem::path& folder, const std::filesystem::path& game) {
    constexpr const char* LIST_PACKED = "created-pipelines.z";
    constexpr const char* DRAWN_FILE = "drawn-pipelines.txt";
    constexpr const char* FILLED_FILE = "package-list.txt";
    constexpr size_t LIST_ROOM = size_t(512) << 20;
    const auto* dir = blobs_dir();
    if (!dir) return;
    const std::vector<uint8_t> packed = read_or_empty(folder / LIST_PACKED);
    if (packed.empty()) {
        logf(Level::Warn, TARGET, "pipeline list: the package has none; only what earlier runs listed is prepared");
        return;
    }
    std::error_code ec;
    const std::string mark = hex(blake3_hash(packed));
    const std::vector<uint8_t> filled = read_or_empty(*dir / FILLED_FILE);
    if (std::string_view(reinterpret_cast<const char*>(filled.data()), filled.size()) == mark &&
        std::filesystem::is_regular_file(*dir / FILE_NAME, ec) && std::filesystem::is_regular_file(*dir / SHADERS_FILE, ec))
        return;
    const auto began = std::chrono::steady_clock::now();
    // (Not cleared: only the pages the list fills take memory.)
    auto room = std::make_unique_for_overwrite<uint8_t[]>(LIST_ROOM);
    const auto got = hle::zlib::inflate(packed.data(), packed.size(), room.get(), LIST_ROOM);
    if (!got || !starts_with(std::span<const uint8_t>(room.get(), *got), TAG)) {
        logf(Level::Warn, TARGET, "pipeline list: the package's does not read; only what earlier runs listed is prepared");
        return;
    }
    const std::span<const uint8_t> bytes(room.get(), *got);
    // The shaders both lists name, less those stored.
    std::unordered_set<std::string> wanted;
    const auto want = [&](const Listed& r) {
        for (const auto& [stage, hash] : r.shaders) wanted.insert(hash);
    };
    std::vector<std::pair<std::string, std::vector<uint8_t>>> records;
    each_record(bytes, TAG, [&](std::span<const uint8_t> body) {
        const auto record = created_record(body);
        if (!record) return;
        want(*record);
        records.emplace_back(record->key(record->graphics()), std::vector<uint8_t>(body.begin(), body.end()));
    });
    {
        const CreatedList list = created_list();
        for (const auto body : list.records) {
            if (const auto record = created_record(body)) want(*record);
        }
        const CreatedContainers stored = created_containers();
        for (const auto& [hash, container] : stored.of) wanted.erase(hash);
    }
    const size_t wanted_n = wanted.size(), records_n = records.size();
    std::unordered_map<std::string, std::vector<uint8_t>> found;
    if (!wanted.empty()) {
        std::string error;
        auto in_archive = game_shaders(game / "shaders.rpf", wanted, error);
        if (!in_archive) {
            logf(Level::Warn, TARGET, "pipeline list: the game's shader archive cannot be read error={}", error);
            return;
        }
        found = std::move(*in_archive);
        for (const auto& [hash, container] : found) wanted.erase(hash);
        // The few left are in the title's program.
        for (const auto& entry : std::filesystem::directory_iterator(game, ec)) {
            if (wanted.empty()) break;
            if (entry.path().extension() != L".exe") continue;
            if (auto in_program = game_shaders(entry.path(), wanted, error)) {
                for (auto& [hash, container] : *in_program) {
                    wanted.erase(hash);
                    found.try_emplace(hash, std::move(container));
                }
            }
        }
    }
    const size_t found_n = found.size();
    {
        std::lock_guard g(NOTED_LOCK);
        if (!NOTED) NOTED.emplace();
        for (auto& [hash, container] : found) NOTED->fresh_shaders.emplace_back(hash, std::move(container));
        for (auto& record : records) NOTED->fresh.push_back(std::move(record));
        const std::vector<uint8_t> quads = read_or_empty(folder / QUADS_FILE);
        std::string key;
        for (const uint8_t c : quads) {
            if (c != '\n' && c != '\r') {
                key.push_back(char(c));
            } else if (!key.empty()) {
                NOTED->fresh_quads.push_back(std::exchange(key, {}));
            }
        }
    }
    const auto saved = created_save();
    if (saved && !saved->ok) {
        logf(Level::Warn, TARGET, "pipeline list: the package's was not written error={}", saved->error);
        return;
    }
    if (!std::filesystem::exists(*dir / DRAWN_FILE, ec))
        std::filesystem::copy_file(folder / DRAWN_FILE, *dir / DRAWN_FILE, ec);
    if (const HANDLE file = CreateFileW((*dir / FILLED_FILE).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
        file != INVALID_HANDLE_VALUE) {
        DWORD wrote = 0;
        WriteFile(file, mark.data(), DWORD(mark.size()), &wrote, nullptr);
        CloseHandle(file);
    }
    logf(Level::Info, TARGET,
         "pipeline list: the package's joined the cache's records={} new={} listed={} shaders_missing={} "
         "found_in_the_game={} ms={}",
         records_n, saved ? saved->written : 0, saved ? saved->listed : 0, wanted_n, found_n,
         std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count());
}

}  // namespace vicious::gpu::pipeline
