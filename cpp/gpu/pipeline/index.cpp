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
// waves of 32), the graphics driver (a new one refuses the entries made
// before it), every VICIOUS_ switch set but those that only steer the run
// (RUN_ONLY: the launcher's picks, the memory limits, logging), and the
// replacement shaders' files. An index of another stamp is not used (the log
// names what differs), and the next Prepare names every pipeline afresh and
// writes a new one. A name that is wrong anyway costs a compile at the first
// draw, nothing more: the draw names its pipeline itself.
#include "gpu/pipeline/shared.h"

#include <dxgi1_6.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>

#include "vicious_blake3_names.h"
#include "blake3.h"

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::index";

// The first line of the file: the format and, after it, the stamp. The lines
// after it that begin with PART are what the stamp was made of, each by name
// with a hash of its own (stamp_parts); the rest are the pipelines' names.
constexpr std::string_view HEADER = "vicious pipeline index v2";
constexpr std::string_view PART = "= ";

// A pipeline's key and the name its entry has (both are 32 hex digits in the
// file, in small letters: their order there is the numbers').
using Name = std::pair<Key, Key>;

// Names found in this run, by key.
std::mutex FOUND_LOCK;
std::unordered_map<Key, Key, KeyHash> FOUND;
// Pipelines passed over by their name in the index.
std::atomic<uint64_t> USED{0};

// The key of the pipeline this thread makes, and the first name it was
// asked for under it (the one its entry is looked for by).
thread_local std::optional<std::pair<Key, std::optional<Key>>> T_MAKING;

std::string digits_of(const Key& k) { return std::format("{:016x}{:016x}", k.high, k.low); }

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
// keeps the index. The console, the stream budget, the restart code, the
// folders and a benchmark harness's DLLs are set for the game and not for the
// Prepare before it, or can be: with one of them in the stamp the game would
// never take the index its own Prepare wrote.
constexpr std::string_view RUN_ONLY[] = {
    "VICIOUS_AUDIO_LOCK", "VICIOUS_AUDIO_LOCK_MB", "VICIOUS_AUDIO_REPORT", "VICIOUS_DSTORAGE_CACHE_GB",
    "VICIOUS_FAULT_LOOK",  "VICIOUS_FREEZE_LOOK", "VICIOUS_GAME_LANGUAGE", "VICIOUS_INPUT_SCRIPT", "VICIOUS_JOB_BATCH_LOG",
    "VICIOUS_KEEP_INPUT_METHOD", "VICIOUS_LIMIT_LINE", "VICIOUS_PAD_DROP", "VICIOUS_PHASE_TIMES", "VICIOUS_SAME_MONITOR",
    "VICIOUS_SAVE_NEWEST", "VICIOUS_SIM_SAMPLES_HZ", "VICIOUS_SIM_SAMPLES_RECORDERS", "VICIOUS_SIM_SAMPLES_WORKERS",
    "VICIOUS_SPLIT_CHECK", "VICIOUS_STORAGE_READERS", "VICIOUS_STORAGE_WORKERS", "VICIOUS_TRACY_WAIT",
    "VICIOUS_ACHIEVEMENTS", "VICIOUS_BACKGROUND_CAP", "VICIOUS_BOTH_WAYS", "VICIOUS_DRAW_RECORD", "VICIOUS_CAR_TRIGGERS", "VICIOUS_DLSS_PRESET",
    "VICIOUS_PAD_TRACK", "VICIOUS_PAD_TRACK_DB", "VICIOUS_PERF_OVERLAY", "VICIOUS_PICTURE_WATCH", "VICIOUS_SKIP_LOGO", "VICIOUS_SNOW", "VICIOUS_WHEEL",
    "VICIOUS_CAPTURE",             "VICIOUS_CARD_TIMES",          "VICIOUS_CONSOLE",
    "VICIOUS_CRASH_STACK",         "VICIOUS_DATA_DIR",            "VICIOUS_DLSS5_DIR",
    "VICIOUS_DLSS_PATH",           "VICIOUS_DYNAMIC_RES",         "VICIOUS_EXIT_KEEP",
    "VICIOUS_FRAME_CAP",           "VICIOUS_FRAME_GENERATION",    "VICIOUS_FRAME_RATE",
    "VICIOUS_GRAPHICS",            "VICIOUS_HDR_BLACK",           "VICIOUS_HDR_MENU",
    "VICIOUS_HDR_PEAK",            "VICIOUS_HDR_WINDOWS",
    "VICIOUS_LAUNCH_DIR", "VICIOUS_CLEAR_WATER", "VICIOUS_ROUGH_MIRRORS", "VICIOUS_ANTILAG", "VICIOUS_LIGHT",          "VICIOUS_LOAD_DLLS",           "VICIOUS_MEMORY_LEFT", "VICIOUS_MEMORY_LINE",
    "VICIOUS_MFG_UNLOCKER", "VICIOUS_DLSSG_UNLOCK",
    "VICIOUS_MFG_UNLOCKER_DLL",    "VICIOUS_MNK_BINDINGS",        "VICIOUS_OWNED",
    "VICIOUS_PERF_WINDOW",
    "VICIOUS_RAY_TRACING",         "VICIOUS_READ_CACHE_MB",       "VICIOUS_READ_WARM",
    "VICIOUS_READ_WARM_MB",        "VICIOUS_RECORD_POOL",         "VICIOUS_REFLEX",
    "VICIOUS_REFLECTION_SIZE", "VICIOUS_REFL_DIRECT", "VICIOUS_SCENE_DETAIL", "VICIOUS_REFLECTION_SMOOTHING", "VICIOUS_REFLECTION_REACH", "VICIOUS_LEAVE_ROW", "VICIOUS_SKIP_START",
    "VICIOUS_REFLEX_LATENCY",      "VICIOUS_REFLEX_SLEEP",        "VICIOUS_RESOLUTION",
    "VICIOUS_RESTART_CODE",        "VICIOUS_REVERB_LEVEL",        "VICIOUS_RT_SAVED_PLACE",
    "VICIOUS_SLFG_INTERFACE",
    "VICIOUS_SLFG_STILL_CAMERA",   "VICIOUS_STREAMLINE_DIR",      "VICIOUS_STREAM_BUDGET",
    "VICIOUS_SUBRENDER_WORKERS",   "VICIOUS_UI_PLANE_4K",         "VICIOUS_UPSCALER",
    "VICIOUS_UPSCALER_SCALE",      "VICIOUS_VIDEO_MEMORY_MB",     "VICIOUS_VSYNC",
    "VICIOUS_WINDOW_FILE",         "VICIOUS_XMA_CARRY",
    "VICIOUS_PLAY_AS", "VICIOUS_PHONE_SCREEN", "VICIOUS_ADDRESS0_GREY", "VICIOUS_ALIAS_POOL_FULL",
    "VICIOUS_RAY_RECONSTRUCTION", "VICIOUS_RAY_MODEL", "VICIOUS_HUD_SIZE", "VICIOUS_HUD_PLACE", "VICIOUS_SETTINGS_BLOCK", "VICIOUS_LIGHT_TRAILS", "VICIOUS_RAY_FAR", "VICIOUS_CALM_WATER", "VICIOUS_EVEN_FOG", "VICIOUS_EVEN_SHOWN",
    "VICIOUS_LOADING_ART",
    "VICIOUS_VIEWS_APART",
    "VICIOUS_SAME_FLAGS",
    "VICIOUS_SOUND_BLOCKS", "VICIOUS_SOUND_DECODERS",
    "VICIOUS_CLICK_TRIGGERS", "VICIOUS_PAD_LIGHT", "VICIOUS_SPEED_LIMIT", "VICIOUS_STICKS", "VICIOUS_TRIGGER_HOLD", "VICIOUS_VIBRATION",
    "VICIOUS_SOUND_TEST",
    "VICIOUS_KEYS_BY_SEAT",
    "VICIOUS_FAR_CORNERS", "VICIOUS_WEATHER_FIX", "VICIOUS_SEASON_FOLLOWS", "VICIOUS_SLOW_TIME", "VICIOUS_GEOMETRY_WHOLE",
    "VICIOUS_FIRST_PERSON_VIEW", "VICIOUS_FIRST_PERSON_FADE", "VICIOUS_FIRST_PERSON_IDLE",
    "VICIOUS_FIRST_PERSON_CRASH", "VICIOUS_FIRST_PERSON_STRAFE", "VICIOUS_FILM_BARS", "VICIOUS_WEATHER_VARIED",
    "VICIOUS_LOAD_DRAWN", "VICIOUS_SCENE_AHEAD", "VICIOUS_NEW_STILL", "VICIOUS_RAIN",
    "VICIOUS_FEED_LOCKS",
    "VICIOUS_TEXTURE_ONCE",
    "VICIOUS_MOVE_SOONER",
    "VICIOUS_TAKEN_PARTS",
    "VICIOUS_FREE_CAMERA",
    "VICIOUS_FIRST_PERSON_HEAD",
    "VICIOUS_FIRST_PERSON_SEAT",
    "VICIOUS_FIRST_PERSON_SHARP",
    "VICIOUS_FIRST_PERSON_LOOK",
    "VICIOUS_FIRST_PERSON_FEEL",
    "VICIOUS_SANDBOX",
    "VICIOUS_SCENE_RUN",
    "VICIOUS_TIME_OF_DAY", "VICIOUS_WEATHER_PICK",
    "VICIOUS_RAY_MATERIALS", "VICIOUS_RAY_ROOM", "VICIOUS_RT_FEW_AT_ONCE", "VICIOUS_SAMPLER_CHECK", "VICIOUS_RT_WARM_BUILDS",
    "VICIOUS_SHARED_TWINS", "VICIOUS_SOFT_FAR", "VICIOUS_SPLIT_GI_ULTRA", "VICIOUS_STANDIN_CLEAR",
    "VICIOUS_SUN_REACH", "VICIOUS_UNPACK_BEHIND",
    "VICIOUS_MEASURE", "VICIOUS_SIM_SAMPLES", "VICIOUS_CARD_TIMES_CSV",
    "VICIOUS_CARD_TIMES_EVERY", "VICIOUS_LIST_MARKS", "VICIOUS_CRASH_LOGGER", "VICIOUS_LOSE_CARD",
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
        std::string key = core::utf8(name);
        std::string upper = key;
        for (char& c : upper) {
            if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        }
        if (!upper.starts_with("VICIOUS_")) continue;
        if (std::find(std::begin(RUN_ONLY), std::end(RUN_ONLY), upper) != std::end(RUN_ONLY)) continue;
        out.emplace_back(std::move(key), core::utf8(entry.substr(eq + 1)));
    }
    FreeEnvironmentStringsW(block);
    std::sort(out.begin(), out.end());
    return out;
}

const std::string& driver_now();

// Everything a name follows from, each by name with 32 hex digits of its
// BLAKE3 (of a switch, its value's).
using Parts = std::vector<std::pair<std::string, std::string>>;

const Parts& stamp_parts() {
    static const Parts parts = [] {
        auto print = [](std::span<const uint8_t> bytes) { return hex(blake3_hash(bytes)).substr(0, 32); };
        Parts out;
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
        out.emplace_back("build", read ? print(exe) : std::format("unread-{}", GetCurrentProcessId()));
#ifdef VICIOUS_DIAGNOSTICS
        out.emplace_back("diagnostics", "1");
#else
        out.emplace_back("diagnostics", "0");
#endif
        out.emplace_back("translator and its settings", print(shader_cache_translator()));
        out.emplace_back("graphics driver", print(bytes_of(driver_now())));
        const auto fingerprint = shader_replace_fingerprint();
        out.emplace_back("replacement shaders", print(fingerprint));
        for (const auto& [k, v] : switches()) out.emplace_back(k, print(bytes_of(v)));
        return out;
    }();
    return parts;
}

// The stamp: BLAKE3 of all of it, 32 hex digits.
const std::string& stamp() {
    static const std::string s = [] {
        blake3_hasher h;
        blake3_hasher_init(&h);
        for (const auto& [name, print] : stamp_parts()) {
            part(h, bytes_of(name));
            part(h, bytes_of(print));
        }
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

// The switches outside the translator's settings that give most pipelines
// another name: their samplers, their root signatures' form and which programs
// are replaced.
constexpr std::string_view RENAMES[] = {
    "VICIOUS_ANISOTROPY",
    "VICIOUS_SHADER_REPLACE",
    "VICIOUS_SHADER_REPLACE_OFF",
    "VICIOUS_SHADERS",
};

// What this start has other than an index that is not its own.
struct Differs {
    // By name, for the log: the parts of the stamp with another hash, and
    // those only one of the two has.
    std::string what;
    // An update made the difference (a new build, other replacement shaders)
    // and no setting that names most pipelines anew: a pipeline named anew
    // no longer has a use for the entry of its earlier name. A setting's
    // entries are kept, for when it is set back.
    bool update = false;
};

Differs differing(const std::vector<std::string_view>& lines) {
    std::map<std::string_view, std::string_view> was;
    for (size_t i = 1; i < lines.size() && lines[i].starts_with(PART); i++) {
        const std::string_view line = lines[i].substr(PART.size());
        const size_t space = line.rfind(' ');
        if (space != std::string_view::npos) was.insert_or_assign(line.substr(0, space), line.substr(space + 1));
    }
    if (was.empty()) return {"the index's form", false};
    std::string out;
    bool update = false, setting = false;
    auto add = [&](std::string_view name, std::string_view how) {
        if (!out.empty()) out += ", ";
        out += name;
        out += how;
        update |= name == "build" || name == "replacement shaders";
        setting |= name == "diagnostics" || name == "translator and its settings" ||
                   std::find(std::begin(RENAMES), std::end(RENAMES), name) != std::end(RENAMES);
    };
    for (const auto& [name, print] : stamp_parts()) {
        const auto it = was.find(name);
        if (it == was.end()) {
            add(name, " (not set then)");
            continue;
        }
        if (it->second != print) add(name, "");
        was.erase(it);
    }
    for (const auto& [name, print] : was) add(name, " (not set now)");
    return {std::move(out), update && !setting};
}

// The names an index's lines hold, in the order of their keys.
std::vector<Name> names_in(const std::vector<std::string_view>& lines) {
    std::vector<Name> out;
    out.reserve(lines.size());
    for (size_t i = 1; i < lines.size(); i++) {
        if (lines[i].starts_with(PART)) continue;
        const size_t space = lines[i].find(' ');
        if (space != 32 || lines[i].size() != 65) continue;
        const auto key = key_bytes(lines[i].substr(0, space)), name = key_bytes(lines[i].substr(space + 1));
        if (key && name) out.emplace_back(*key, *name);
    }
    std::sort(out.begin(), out.end());
    return out;
}

// The name `names` has for `key`, or null.
const Key* name_of(const std::vector<Name>& names, const Key& key) {
    const auto at = std::lower_bound(names.begin(), names.end(), key, [](const Name& n, const Key& k) { return n.first < k; });
    return at != names.end() && at->first == key ? &at->second : nullptr;
}

// In a Prepare after an update (Differs::update): the names of the index
// before it, and from the end of the Prepare those of them their pipelines no
// longer have (index_write), whose entries are deleted (sweep_replaced).
std::vector<Name> EARLIER;
std::vector<Key> REPLACED;

// The names of the index of this stamp, read once.
const std::vector<Name>& names_read() {
    static const std::vector<Name> names = [] {
        std::vector<Name> out;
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
            const Differs differs = differing(lines);
            logf(Level::Info, TARGET,
                 "pipeline index: not this start's; every listed pipeline is named again, and a Prepare writes a new one "
                 "differs={}",
                 differs.what);
            if (differs.update && prepare_only()) EARLIER = names_in(lines);
            return out;
        }
        out = names_in(lines);
        logf(Level::Info, TARGET,
             "pipeline index: read; listed pipelines with their entry on disk are passed over unnamed names={}", out.size());
        return out;
    }();
    return names;
}

}  // namespace

// ---- the cache sweep ----

namespace {

// Entries' names by their first 32 digits.
using Noted = std::unordered_set<Key, KeyHash>;

// What this run named, kept until it is known that no sweep reads it
// (sweep_wanted), or the sweep is over.
std::atomic<bool> SWEEP_NOTES{true};
std::mutex SWEEP_LOCK;
Noted SWEEP_SHADERS;
Noted SWEEP_BLOBS;

void sweep_note(Noted& noted, std::string_view digits) {
    if (!SWEEP_NOTES.load(std::memory_order_relaxed)) return;
    if (const auto name = key_bytes(digits.substr(0, 32))) {
        std::lock_guard lock(SWEEP_LOCK);
        noted.insert(*name);
    }
}

// The notes so far, and no more of them.
std::pair<Noted, Noted> sweep_notes_taken() {
    SWEEP_NOTES.store(false, std::memory_order_relaxed);
    std::lock_guard lock(SWEEP_LOCK);
    return {std::exchange(SWEEP_SHADERS, {}), std::exchange(SWEEP_BLOBS, {})};
}

// `s` as narrow text if it is hex digits only, else none.
std::optional<std::string> hex_digits(std::wstring_view s) {
    std::string out;
    out.reserve(s.size());
    for (const wchar_t c : s) {
        if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F'))) return std::nullopt;
        out.push_back(char(c));
    }
    return out;
}

// Deletes the entries under `root` (two-digit folders, files named by the rest of a `digits`-digit
// name) not in `kept`; other files (temporaries, the index) are left. Counts and bytes into `n`.
void sweep_folder(const std::filesystem::path& root, size_t digits, const Noted& kept, uint64_t n[3]) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::directory_iterator dir(root, ec), end; !ec && dir != end; dir.increment(ec)) {
        const auto folder = hex_digits(dir->path().filename().native());
        if (!folder || folder->size() != 2 || !dir->is_directory(ec)) continue;
        std::error_code ec2;
        for (fs::directory_iterator file(dir->path(), ec2), end2; !ec2 && file != end2; file.increment(ec2)) {
            const auto rest = hex_digits(file->path().filename().native());
            if (!rest || rest->size() != digits - 2) continue;
            n[0] += 1;
            const auto name = key_bytes(std::string_view(*folder + *rest).substr(0, 32));
            if (!name || kept.contains(*name)) continue;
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

void sweep_note_shader(std::string_view hex64) { sweep_note(SWEEP_SHADERS, hex64); }

void sweep_note_blob(const std::string& name) { sweep_note(SWEEP_BLOBS, name); }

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

void sweep_run(const Noted& shaders, const Noted& blobs);
void sweep_replaced(const Noted& blobs);

// What the last sweep was for: the translator update, and the blob names' sampler places
// (pipeline/host.cpp), which rename every pipeline's entry.
std::string sweep_stamp() {
    return shader_cache_translator_update() + " sampler places";
}

}  // namespace

// The sweep: only after an update of the translator. A Prepare with no
// index of this build names every listed pipeline, reading or making every shader they use, so what
// it did not name belongs to no pipeline of this build; with a translator the last sweep was for
// already, entries keyed apart by a switch or an option stay for the run that sets it again, and
// after another update (a new exe of the same translator, other replacement shaders) the pipeline
// entries it replaced are deleted alone (sweep_replaced). With no sweep saved yet (the first Prepare
// that keeps one) the translator is saved.
bool sweep_wanted() {
    const bool fresh = names_read().empty();
    const std::string saved = swept_read();
    const bool update = !saved.empty() && saved != sweep_stamp();
    const bool wanted = fresh && update;
    logf(Level::Info, TARGET,
         "cache sweep: {} every_listed_pipeline_named={} translator_updated={} "
         "first_saved={}",
         wanted ? "an update of the translator or of the blob names: entries of the earlier one are deleted when "
                  "this Prepare ends"
         : !EARLIER.empty() ? "an update of the build or of the replacement shaders: the pipeline entries it "
                                    "replaces are deleted when this Prepare ends"
                                  : "nothing is deleted after this Prepare",
         fresh, update, saved.empty());
    if (!wanted && EARLIER.empty()) sweep_notes_taken();
    return wanted;
}

// At the end of a Prepare that finished: the sweep when wanted, then the translator saved (when
// swept, or when none was saved yet).
void sweep_end(bool wanted) {
    // (a game started without a Prepare leaves the driver for the next one to find new)
    if (prepare_only()) long_build_saved();
    const std::string saved = swept_read();
    const auto [shaders, blobs] = sweep_notes_taken();
    if (wanted) {
        sweep_run(shaders, blobs);
    } else {
        sweep_replaced(blobs);
    }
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

const std::string& driver_now() {
    static const std::string now = []() -> std::string {
        resource::Com<IDXGIFactory6> factory;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.put())))) return {};
        resource::Com<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                       IID_PPV_ARGS(adapter.put()))))
            return {};
        DXGI_ADAPTER_DESC1 d{};
        LARGE_INTEGER v{};
        if (FAILED(adapter->GetDesc1(&d)) || FAILED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &v))) return {};
        return std::format("{:04x}:{:04x} {}.{}.{}.{}", d.VendorId, d.DeviceId, HIWORD(v.HighPart), LOWORD(v.HighPart),
                           HIWORD(v.LowPart), LOWORD(v.LowPart));
    }();
    return now;
}

std::string driver_saved() {
    const auto at = driver_path();
    if (!at) return {};
    std::ifstream in(*at);
    std::string line;
    std::getline(in, line);
    return line;
}

// Asked first before a Prepare makes anything, and kept for the process: its
// end saves the new driver (long_build_saved).
bool driver_is_new() {
    static const bool is_new = [] {
        // (a driver saved before: a cache from before the file has none, and says nothing)
        const std::string was = driver_saved(), &now = driver_now();
        return !was.empty() && !now.empty() && was != now;
    }();
    return is_new;
}

// The driver's own cache was found empty at this Prepare's start (cache_gone).
std::atomic<bool> CACHE_GONE{false};

// What the last try of the driver's cache said (driver-cache.txt beside the index): "remaking" from the
// start of a Prepare that makes everything again for it, "remade" from its end, else the middle time of
// its loads in microseconds. A try makes the same few pipelines each time, and the driver keeps them: of
// a Prepare that was closed halfway only the word tells the next one that the rest is still to do.
std::optional<std::filesystem::path> cache_path() {
    const auto* entries = blobs_entries();
    if (!entries) return std::nullopt;
    return *entries / "driver-cache.txt";
}

}  // namespace

bool cache_gone(uint64_t middle_us) {
    const auto at = cache_path();
    if (!at) return false;
    std::string was;
    {
        std::ifstream in(*at);
        std::getline(in, was);
    }
    uint64_t usual = 0;
    std::from_chars(was.data(), was.data() + was.size(), usual);
    const bool remade = was == "remade", halfway = was == "remaking";
    const bool gone = cache_gone_after(was, usual, middle_us);
    if (gone)
        std::ofstream(*at, std::ios::trunc) << "remaking\n";
    else if (remade || usual == 0)
        std::ofstream(*at, std::ios::trunc) << middle_us << "\n";
    CACHE_GONE.store(gone, std::memory_order_relaxed);
    logf(gone ? Level::Warn : Level::Info, TARGET,
         "driver cache: eight prepared pipelines loaded with their blobs, the middle one in {:.1f} ms ({:.1f} ms "
         "usual here): {}",
         double(middle_us) / 1000, double(usual) / 1000,
         halfway ? "the Prepare that made every pipeline again was closed before its end: every pipeline is gone through now"
         : gone ? "the driver compiles them again, so its cache was emptied: every pipeline is made again now, not in play"
              : "the driver has them");
    return gone;
}

std::string prepare_stamp() { return driver_now().empty() ? std::string{} : sweep_stamp() + " " + driver_now(); }

bool prepare_for_new_driver() {
    return prepare_only() && (driver_is_new() || CACHE_GONE.load(std::memory_order_relaxed));
}

std::string long_build_note() {
    const std::string saved = swept_read();
    const bool driver = driver_is_new();
    if (saved.empty()) return "First start: shaders built once, this takes a while";
    const bool update = saved != sweep_stamp();
    if (driver && update) return "Update and new graphics driver: shaders rebuilt once, this takes a while";
    if (driver) return "New graphics driver: shaders rebuilt once, this takes a while";
    if (update) return "Update: shaders rebuilt once, this takes a while";
    return {};
}

void long_build_saved() {
    if (const auto tried = cache_path(); tried && CACHE_GONE.load(std::memory_order_relaxed))
        std::ofstream(*tried, std::ios::trunc) << "remade\n";
    const auto at = driver_path();
    const std::string& now = driver_now();
    if (!at || now.empty() || now == driver_saved()) return;
    std::ofstream out(*at, std::ios::trunc);
    out << now << "\n";
}

namespace {

void sweep_run(const Noted& shaders, const Noted& blobs) {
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

// Deletes the entries of the names an update took from their pipelines (REPLACED), but those another
// pipeline of this Prepare has.
void sweep_replaced(const Noted& blobs) {
    const auto* dir = blobs_entries();
    if (!dir || REPLACED.empty()) return;
    uint64_t deleted = 0, bytes = 0;
    for (const Key& name : REPLACED) {
        if (blobs.contains(name)) continue;
        const std::string digits = digits_of(name);
        const auto at = *dir / digits.substr(0, 2) / digits.substr(2);
        std::error_code ec;
        const uint64_t size = std::filesystem::file_size(at, ec);
        if (ec || !std::filesystem::remove(at, ec)) continue;
        deleted += 1;
        bytes += size;
    }
    logf(Level::Info, TARGET, "cache sweep: pipeline blobs the update replaced: {} deleted ({} MB) of {} renamed", deleted,
         bytes >> 20, REPLACED.size());
    REPLACED = {};
}

}  // namespace

std::optional<std::string> index_name_of(const std::string& key) {
    const auto k = key_bytes(key);
    const Key* name = k ? name_of(names_read(), *k) : nullptr;
    if (!name) return std::nullopt;
    return digits_of(*name);
}

bool index_has(const std::string& key) {
    const auto k = key_bytes(key);
    return k && name_of(names_read(), *k);
}

bool index_none() { return names_read().empty(); }

void index_used() { USED.fetch_add(1, std::memory_order_relaxed); }

void index_making(const std::string& key) {
    T_MAKING.reset();
    if (const auto k = key_bytes(key)) T_MAKING.emplace(*k, std::nullopt);
}

void index_asked(const std::string& name) {
    if (T_MAKING && !T_MAKING->second) T_MAKING->second = key_bytes(name);
}

// `there`: it was made, or passed over with its entry on disk. One that could
// not be made has no entry, and no name in the index: a start then tries it
// on the workers, not at its first draw (left_on_disk, make.cpp).
void index_done(bool there) {
    const auto making = std::exchange(T_MAKING, std::nullopt);
    if (!there || !making || !making->second) return;
    const auto& [key, name] = *making;
    const Key* had = name_of(names_read(), key);
    if (had && *had == *name) return;
    std::lock_guard g(FOUND_LOCK);
    FOUND.insert_or_assign(key, *name);
}

// At the end of a Prepare: the index of this stamp, written again when
// names were found (atomically: a file beside it, then renamed).
void index_write() {
    std::unordered_map<Key, Key, KeyHash> found;
    {
        std::lock_guard g(FOUND_LOCK);
        found = std::exchange(FOUND, {});
    }
    // (an earlier name whose pipeline has another now; one not named in this run is left)
    for (const auto& [key, name] : EARLIER) {
        const auto now = found.find(key);
        if (now != found.end() && now->second != name) REPLACED.push_back(name);
    }
    EARLIER = {};
    const uint64_t used = USED.load(std::memory_order_relaxed);
    const auto p = path();
    if (!p) return;
    if (found.empty()) {
        logf(Level::Info, TARGET, "pipeline index: nothing new to write passed_over_by_the_index={}", used);
        return;
    }
    std::vector<Name> names;
    names.reserve(names_read().size() + found.size());
    for (const Name& n : names_read()) {
        if (!found.contains(n.first)) names.push_back(n);
    }
    names.insert(names.end(), found.begin(), found.end());
    std::sort(names.begin(), names.end());
    std::string text;
    text.reserve(names.size() * 66 + 4096);
    text += HEADER;
    text += ' ';
    text += stamp();
    text += '\n';
    for (const auto& [name, print] : stamp_parts()) {
        text += PART;
        text += name;
        text += ' ';
        text += print;
        text += '\n';
    }
    for (const auto& [key, name] : names) {
        text += digits_of(key);
        text += ' ';
        text += digits_of(name);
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
