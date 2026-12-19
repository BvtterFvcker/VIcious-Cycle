// The names of the listed pipelines' entries on disk, kept from one Prepare
// to the next (index.txt beside the entries, blobs.cpp).
//
// An entry is named by a hash of the translated shaders' code (blobs_name),
// so finding out whether a listed pipeline has one meant reading back every
// shader's translation from the shader cache first: about 60 s of a Prepare
// with every entry there already (one run: 88,519 listed, 95,687 passed
// over, nothing made). The index maps a pipeline's key (make_key_of: its
// shaders by container hash and its graphics state) to the name its entry
// had, and a graphics pipeline made only for its blob is passed over when
// that entry is on disk, without a translation.
//
// A name holds only while nothing that goes into it changed, so the index
// is tied to a stamp of all of it: this executable's bytes (the translator,
// the rules by hash, the root signatures and states), the translator's
// settings on this host (shader_cache_translator: the view heap's limits,
// waves of 32), every VICIOUS_ switch set but those that only steer the run
// (RUN_ONLY: the launcher's picks, the memory limits, logging), and the
// replacement shaders' files. An index of another stamp is not used, and the next Prepare names
// every pipeline afresh and writes a new one. A name that is wrong anyway
// costs a compile at the first draw, nothing more: the draw names its
// pipeline itself.
#include "gpu/pipeline/shared.h"

#include <dxgi1_6.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>

#include "vicious_blake3_names.h"
#include "blake3.h"

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::index";

// The first line of the file: the format and, after it, the stamp.
constexpr std::string_view HEADER = "vicious pipeline index v1";

// Names found in this run, by key.
std::mutex FOUND_LOCK;
std::unordered_map<std::string, std::string> FOUND;
// Pipelines passed over by their name in the index.
std::atomic<uint64_t> USED{0};

// The key of the pipeline this thread makes, and the first name it was
// asked for under it (the one its entry is looked for by).
thread_local std::optional<std::pair<std::string, std::optional<std::string>>> T_MAKING;

void part(blake3_hasher& h, std::span<const uint8_t> bytes) {
    uint8_t len[8];
    const uint64_t n = bytes.size();
    for (int i = 0; i < 8; i++) len[i] = uint8_t(n >> (8 * i));
    blake3_hasher_update(&h, len, sizeof len);
    blake3_hasher_update(&h, bytes.data(), bytes.size());
}

std::span<const uint8_t> bytes_of(std::string_view s) { return {reinterpret_cast<const uint8_t*>(s.data()), s.size()}; }

// Whether `units` is whole UTF-16 (no unpaired surrogate).
bool whole_utf16(std::wstring_view units) {
    for (size_t i = 0; i < units.size(); i++) {
        const wchar_t c = units[i];
        if (c >= 0xD800 && c <= 0xDBFF) {
            if (i + 1 >= units.size() || units[i + 1] < 0xDC00 || units[i + 1] > 0xDFFF) return false;
            i++;
        } else if (c >= 0xDC00 && c <= 0xDFFF) {
            return false;
        }
    }
    return true;
}

// Switches that steer only the run (the frame rate, the upscaler, the memory
// limits, input, logging, what is loaded when), never a translation, a root
// signature or a pipeline's state: a launcher pick changed between two starts
// keeps the index.
constexpr std::string_view RUN_ONLY[] = {
    "VICIOUS_CAPTURE",          "VICIOUS_CARD_TIMES",       "VICIOUS_COMPILE_MEMORY_GUARD",
    "VICIOUS_DLSS5_DIR",
    "VICIOUS_DLSS_PATH",        "VICIOUS_DYNAMIC_RES",      "VICIOUS_FRAME_CAP",
    "VICIOUS_FRAME_RATE",       "VICIOUS_GRAPHICS",         "VICIOUS_KEEP_DRAWN",
    "VICIOUS_LOAD_ALL",         "VICIOUS_MFG_UNLOCKER_DLL", "VICIOUS_MNK_BINDINGS",
    "VICIOUS_READ_UNKEPT",       "VICIOUS_RT_SAVED_PLACE",
    "VICIOUS_RECORD_POOL",       "VICIOUS_DSTORAGE_STORE_ZLIB",
    "VICIOUS_DSTORAGE_ZLIB_GB",  "VICIOUS_DRIVER_CACHE_WARM",
    "VICIOUS_HDR_PEAK",          "VICIOUS_HDR_BLACK",
    "VICIOUS_HDR_MENU",
    "VICIOUS_SENDS_GATHER",     "VICIOUS_SLFG_STILL_CAMERA", "VICIOUS_SPEED_EXTRAS",
    "VICIOUS_OWNED",            "VICIOUS_RAY_TRACING",      "VICIOUS_READ_WARM",
    "VICIOUS_READ_WARM_MB",     "VICIOUS_REFLEX",
    "VICIOUS_RESOLUTION",       "VICIOUS_SUBRENDER_WORKERS", "VICIOUS_UPSCALER",
    "VICIOUS_UPSCALER_SCALE",   "VICIOUS_VIDEO_MEMORY_MB",  "VICIOUS_WINDOW_FILE",
};

// The VICIOUS_ switches set (any case), name and value, sorted, but those of
// RUN_ONLY; names that are no whole UTF-16 are left out, values taken lossily.
std::vector<std::pair<std::string, std::string>> switches() {
    std::vector<std::pair<std::string, std::string>> out;
    wchar_t* block = GetEnvironmentStringsW();
    if (!block) return out;
    for (const wchar_t* at = block; *at != 0;) {
        const std::wstring_view entry(at);
        at += entry.size() + 1;
        // A name may start with '=' (the drives' folders); the separator
        // is the first '=' after it.
        const size_t eq = entry.find(L'=', 1);
        if (eq == std::wstring_view::npos) continue;
        const std::wstring_view name = entry.substr(0, eq);
        if (!whole_utf16(name)) continue;
        std::string key = utf8_lossy(name);
        std::string upper = key;
        for (char& c : upper) {
            if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        }
        if (!upper.starts_with("VICIOUS_")) continue;
        if (std::find(std::begin(RUN_ONLY), std::end(RUN_ONLY), upper) != std::end(RUN_ONLY)) continue;
        out.emplace_back(std::move(key), utf8_lossy(entry.substr(eq + 1)));
    }
    FreeEnvironmentStringsW(block);
    std::sort(out.begin(), out.end());
    return out;
}

// The stamp: BLAKE3 of everything a name follows from, 32 hex digits.
const std::string& stamp() {
    static const std::string s = [] {
        blake3_hasher h;
        blake3_hasher_init(&h);
        // This executable (an unreadable one makes a stamp no index has).
        std::vector<uint8_t> exe;
        bool read = false;
        std::wstring path(MAX_PATH, L'\0');
        for (;;) {
            const DWORD n = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
            if (n == 0) break;
            if (n < path.size()) {
                path.resize(n);
                uint32_t error = 0;
                read = read_file(path, exe, &error);
                break;
            }
            path.resize(path.size() * 2);
        }
        if (read) {
            const auto hash = blake3_hash(exe);
            part(h, hash);
        } else {
            const uint32_t pid = GetCurrentProcessId();
            const uint8_t le[4] = {uint8_t(pid), uint8_t(pid >> 8), uint8_t(pid >> 16), uint8_t(pid >> 24)};
            part(h, le);
        }
        part(h, shader_cache_translator());
        for (const auto& [k, v] : switches()) {
            part(h, bytes_of(k));
            part(h, bytes_of(v));
        }
        const auto fingerprint = shader_replace_fingerprint();
        part(h, fingerprint);
        std::array<uint8_t, 32> out{};
        blake3_hasher_finalize(&h, out.data(), out.size());
        return hex(out).substr(0, 32);
    }();
    return s;
}

std::optional<std::filesystem::path> path() {
    const auto* entries = blobs_entries();
    if (!entries) return std::nullopt;
    return *entries / "index.txt";
}

// The names of the index of this stamp, read once.
const std::unordered_map<std::string, std::string>& names_read() {
    static const std::unordered_map<std::string, std::string> names = [] {
        std::unordered_map<std::string, std::string> out;
        const auto p = path();
        if (!p) return out;
        std::vector<uint8_t> bytes;
        uint32_t error = 0;
        if (!read_file(*p, bytes, &error)) {
            logf(Level::Info, TARGET, "pipeline index: none yet; every listed pipeline is named, and a Prepare writes one");
            return out;
        }
        const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        std::vector<std::string_view> lines;
        size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at);
            if (end == std::string_view::npos) end = text.size();
            std::string_view line = text.substr(at, end - at);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            lines.push_back(line);
            at = end + 1;
        }
        const std::string_view head = lines.empty() ? std::string_view() : lines[0];
        if (head != std::format("{} {}", HEADER, stamp())) {
            logf(Level::Info, TARGET,
                 "pipeline index: written by another build, other switches or other replacement shaders; every listed "
                 "pipeline is named again, and a Prepare writes a new one");
            return out;
        }
        for (size_t i = 1; i < lines.size(); i++) {
            const size_t space = lines[i].find(' ');
            if (space == std::string_view::npos) continue;
            out.insert_or_assign(std::string(lines[i].substr(0, space)), std::string(lines[i].substr(space + 1)));
        }
        logf(Level::Info, TARGET,
             "pipeline index: read; listed pipelines with their entry on disk are passed over unnamed names={}", out.size());
        return out;
    }();
    return names;
}

}  // namespace

// ---- the cache sweep ----

namespace {

std::mutex SWEEP_LOCK;
std::unordered_set<std::string> SWEEP_SHADERS;
std::unordered_set<std::string> SWEEP_BLOBS;

bool hex_digits(std::wstring_view s) {
    return std::all_of(s.begin(), s.end(), [](wchar_t c) {
        return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F');
    });
}

std::string narrow(std::wstring_view s) {
    std::string out;
    out.reserve(s.size());
    for (const wchar_t c : s) out.push_back(char(c >= L'A' && c <= L'F' ? c - L'A' + L'a' : c));
    return out;
}

// Deletes the entries under `root` (two-digit folders, files named by the rest of a `digits`-digit
// name) not in `kept`; other files (temporaries, the index) are left. Counts and bytes into `n`.
void sweep_folder(const std::filesystem::path& root, size_t digits, const std::unordered_set<std::string>& kept,
                  uint64_t n[3]) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::directory_iterator dir(root, ec), end; !ec && dir != end; dir.increment(ec)) {
        const std::wstring folder = dir->path().filename().native();
        if (folder.size() != 2 || !hex_digits(folder) || !dir->is_directory(ec)) continue;
        std::error_code ec2;
        for (fs::directory_iterator file(dir->path(), ec2), end2; !ec2 && file != end2; file.increment(ec2)) {
            const std::wstring rest = file->path().filename().native();
            if (rest.size() != digits - 2 || !hex_digits(rest)) continue;
            n[0] += 1;
            if (kept.contains(narrow(folder) + narrow(rest))) continue;
            std::error_code ec3;
            const uint64_t size = file->file_size(ec3);
            if (fs::remove(file->path(), ec3)) {
                n[1] += 1;
                n[2] += ec3 ? 0 : size;
            }
        }
    }
}

}  // namespace

void sweep_note_shader(std::string_view hex64) {
    std::string name(hex64);
    for (char& c : name) c = char(c >= 'A' && c <= 'F' ? c - 'A' + 'a' : c);
    std::lock_guard lock(SWEEP_LOCK);
    SWEEP_SHADERS.insert(std::move(name));
}

void sweep_note_blob(const std::string& name) {
    std::lock_guard lock(SWEEP_LOCK);
    SWEEP_BLOBS.insert(name);
}

namespace {

// The translator update the last sweep was for (swept-translator.txt beside the index).
std::optional<std::filesystem::path> swept_path() {
    const auto* entries = blobs_entries();
    if (!entries) return std::nullopt;
    return *entries / "swept-translator.txt";
}

std::string swept_read() {
    const auto at = swept_path();
    if (!at) return {};
    std::ifstream in(*at);
    std::string line;
    std::getline(in, line);
    return line;
}

void sweep_run();

// What the last sweep was for: the translator update, and the blob names' sampler places
// (VICIOUS_SAMPLER_ORDER, pipeline/host.cpp), which rename every pipeline's entry.
std::string sweep_stamp() {
    return shader_cache_translator_update() + (env("VICIOUS_SAMPLER_ORDER") != "0" ? " sampler places" : "");
}

}  // namespace

// VICIOUS_CACHE_SWEEP (on unless 0): only after an update of the translator. A Prepare with no
// index of this build names every listed pipeline, reading or making every shader they use, so what
// it did not name belongs to no pipeline of this build; with a translator the last sweep was for
// already (a new exe of the same translator, a switch, an option), nothing is deleted, and entries
// keyed apart by a switch stay for the run that sets it again. With no sweep saved yet (the first
// Prepare that keeps one) the translator is saved and nothing is deleted.
bool sweep_wanted() {
    const bool on = env("VICIOUS_CACHE_SWEEP") != "0";
    const bool fresh = names_read().empty();
    const std::string saved = swept_read();
    const bool update = !saved.empty() && saved != sweep_stamp();
    const bool wanted = on && fresh && update;
    logf(Level::Info, TARGET,
         "cache sweep (VICIOUS_CACHE_SWEEP): {} on={} every_listed_pipeline_named={} translator_updated={} "
         "first_saved={}",
         wanted ? "an update of the translator or of the blob names: entries of the earlier one are deleted when "
                  "this Prepare ends"
                : "nothing is deleted after this Prepare",
         on, fresh, update, saved.empty());
    return wanted;
}

// At the end of a Prepare that finished: the sweep when wanted, then the translator saved (when
// swept, or when none was saved yet).
void sweep_end(bool wanted) {
    long_build_saved();
    const std::string saved = swept_read();
    if (wanted) sweep_run();
    const auto at = swept_path();
    if (!at || (!wanted && !saved.empty())) return;
    std::ofstream out(*at, std::ios::trunc);
    out << sweep_stamp() << "\n";
    if (!out)
        logf(Level::Warn, TARGET, "cache sweep: the translator it was for could not be saved path={}", at->string());
}

namespace {

// The graphics driver Prepare made its pipelines with (prepare-driver.txt beside the index):
// the high-performance card's vendor, device and driver version. A driver of another version
// refuses every pipeline blob made before it, so each is compiled again.
std::optional<std::filesystem::path> driver_path() {
    const auto* entries = blobs_entries();
    if (!entries) return std::nullopt;
    return *entries / "prepare-driver.txt";
}

std::string driver_now() {
    resource::Com<IDXGIFactory6> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.put())))) return {};
    resource::Com<IDXGIAdapter1> adapter;
    if (FAILED(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(adapter.put()))))
        return {};
    DXGI_ADAPTER_DESC1 d{};
    LARGE_INTEGER v{};
    if (FAILED(adapter->GetDesc1(&d)) || FAILED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &v))) return {};
    return std::format("{:04x}:{:04x} {}.{}.{}.{}", d.VendorId, d.DeviceId, HIWORD(v.HighPart), LOWORD(v.HighPart),
                       HIWORD(v.LowPart), LOWORD(v.LowPart));
}

std::string driver_saved() {
    const auto at = driver_path();
    if (!at) return {};
    std::ifstream in(*at);
    std::string line;
    std::getline(in, line);
    return line;
}

}  // namespace

std::string long_build_note() {
    const std::string saved = swept_read();
    if (saved.empty()) return "First start: shaders built once, this takes a while";
    // (a driver saved before: a cache from before this note has none, and says nothing)
    const std::string was = driver_saved();
    const bool driver = !was.empty() && was != driver_now();
    const bool update = saved != sweep_stamp();
    if (driver && update) return "Update and new graphics driver: shaders rebuilt once, this takes a while";
    if (driver) return "New graphics driver: shaders rebuilt once, this takes a while";
    if (update) return "Update: shaders rebuilt once, this takes a while";
    return {};
}

void long_build_saved() {
    const auto at = driver_path();
    const std::string now = driver_now();
    if (!at || now.empty() || now == driver_saved()) return;
    std::ofstream out(*at, std::ios::trunc);
    out << now << "\n";
}

namespace {

void sweep_run() {
    std::unordered_set<std::string> shaders, blobs;
    {
        std::lock_guard lock(SWEEP_LOCK);
        shaders = SWEEP_SHADERS;
        blobs = SWEEP_BLOBS;
    }
    // (nothing noted: something kept the notes from being made, and nothing is deleted)
    if (shaders.empty() || blobs.empty()) {
        logf(Level::Warn, TARGET, "cache sweep: no entries noted (shaders {}, pipelines {}); nothing deleted",
             shaders.size(), blobs.size());
        return;
    }
    uint64_t sh[3] = {}, bl[3] = {};
    if (const auto* root = shader_cache_root()) sweep_folder(*root, 64, shaders, sh);
    if (const auto* dir = blobs_entries()) sweep_folder(*dir, 32, blobs, bl);
    logf(Level::Info, TARGET,
         "cache sweep: shader cache {} entries, {} deleted ({} MB); pipeline blobs {} entries, {} deleted ({} MB)",
         sh[0], sh[1], sh[2] >> 20, bl[0], bl[1], bl[2] >> 20);
}

}  // namespace

const std::string* index_name_of(const std::string& key) {
    const auto& names = names_read();
    const auto it = names.find(key);
    return it == names.end() ? nullptr : &it->second;
}

void index_used() { USED.fetch_add(1, std::memory_order_relaxed); }

void index_making(const std::string& key) { T_MAKING.emplace(key, std::nullopt); }

void index_asked(const std::string& name) {
    if (T_MAKING && !T_MAKING->second) T_MAKING->second = name;
}

void index_done() {
    auto making = std::exchange(T_MAKING, std::nullopt);
    if (!making || !making->second) return;
    auto& [key, name] = *making;
    const auto& names = names_read();
    const auto it = names.find(key);
    if (it != names.end() && it->second == *name) return;
    std::lock_guard g(FOUND_LOCK);
    FOUND.insert_or_assign(std::move(key), std::move(*name));
}

// At the end of a Prepare: the index of this stamp, written again when
// names were found (atomically: a file beside it, then renamed).
void index_write() {
    std::unordered_map<std::string, std::string> found;
    {
        std::lock_guard g(FOUND_LOCK);
        found = std::exchange(FOUND, {});
    }
    const uint64_t used = USED.load(std::memory_order_relaxed);
    const auto p = path();
    if (!p) return;
    if (found.empty()) {
        logf(Level::Info, TARGET, "pipeline index: nothing new to write passed_over_by_the_index={}", used);
        return;
    }
    std::vector<std::pair<std::string_view, std::string_view>> names;
    for (const auto& [k, v] : names_read()) {
        if (!found.contains(k)) names.emplace_back(k, v);
    }
    for (const auto& [k, v] : found) names.emplace_back(k, v);
    std::sort(names.begin(), names.end());
    std::string text;
    text.reserve(names.size() * 66 + 64);
    text += HEADER;
    text += ' ';
    text += stamp();
    text += '\n';
    for (const auto& [key, name] : names) {
        text += key;
        text += ' ';
        text += name;
        text += '\n';
    }
    auto tmp = *p;
    tmp.replace_extension("txt.new");
    std::string error;
    if (write_file(tmp, {bytes_of(text)}, error) && rename_file(tmp, *p, error)) {
        logf(Level::Info, TARGET,
             "pipeline index: written; the next Prepare passes over the listed pipelines with their entry on disk "
             "unnamed names={} new={} passed_over_by_the_index={}",
             names.size(), found.size(), used);
    } else {
        logf(Level::Warn, TARGET, "pipeline index: not written; the next Prepare names every listed pipeline again error={}",
             error);
    }
}

}  // namespace vicious::gpu::pipeline
