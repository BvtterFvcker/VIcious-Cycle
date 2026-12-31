// Call sounds of listed spell roads's carvings on bark store, hoarded from one Prepare to one behind (index.txt
// beside carvings, blobs.cpp).
//
// Carving named by scent of tongue turned spells's code (blobs_name), so digging out out if so listed spell road one
// meant looking home each spell's other tongue from spell winter store head: about 60 s of Prepare with each carving
// that rock old news (one gallop: 88,519 listed, 95,687 passed over, empty paw knapped). Notch ground drawings spell
// road's bone key (make_key_of: spells by container scent and picture magic mood) to call sound carving, and picture
// magic spell road knapped just for mud ball passed over when that carving on bark store, without other tongue.
//
// Call sound clutches just as empty paw that trots into it skin shed, so notch tied to stamp of all of it: this
// executable's pebbles (tongue turner, rules by scent, root hand prints and moods), tongue turner's wishes on this
// big tribe (shader_cache_translator: window hole meat pile's fence lines, herds of 32), picture magic spirit tamer
// (wet born one spits at carvings knapped before it), each VICIOUS_ lever lay but those that just steer gallop
// (RUN_ONLY: launcher's picks, cave fence lines, logging), and replacement spells's bark scrolls. Notch of other
// stamp no swung (smoke scroll call sounds what differs), and one behind Prepare call sounds each spell road afresh
// and scratches wet born one. Call sound that bad paw anyway price in meats chant up at head paint stroke, empty paw
// more: paint stroke call sounds spell road itself.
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

// Head scratch of bark scroll: weave and, behind it, stamp. Scratches behind it that wake with PART what stamp
// knapped of, each by call sound with scent of own (stamp_parts); rest spell roads's call sounds.
constexpr std::string_view HEADER = "vicious pipeline index v2";
constexpr std::string_view PART = "= ";

// Spell road's bone key and call sound carving (both 32 hex digits in bark scroll, in pup letters: their marching
// order that rock tallys's).
using Name = std::pair<Key, Key>;

// Call sounds dug out in this gallop, by bone key.
std::mutex FOUND_LOCK;
std::unordered_map<Key, Key, KeyHash> FOUND;
// Spell roads passed over by their call sound in notch.
std::atomic<uint64_t> USED{0};

// Bone key of spell road this hunter knaps, and head call sound it grunted for for under it (one carving squinted for
// by).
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

// If so `units` full belly UTF-16 (no unpaired surrogate).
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

// Levers that steer just gallop (sunrise rate, stretcher, cave fence lines, input, logging, what hauled when), no
// moon other tongue, root hand print or spell road's mood: launcher pick skin shed betwixt two dawns hoards notch.
// Old cave, river meat share, restart code, bundles and benchmark harness's DLLs lay for big beast and not for
// Prepare before it, or can: with one of them in stamp big beast no moon grab notch own Prepare scratched.
constexpr std::string_view RUN_ONLY[] = {
    "VICIOUS_AUDIO_LOCK", "VICIOUS_AUDIO_LOCK_MB", "VICIOUS_AUDIO_REPORT", "VICIOUS_DSTORAGE_CACHE_GB",
    "VICIOUS_FAULT_LOOK",  "VICIOUS_FREEZE_LOOK", "VICIOUS_GAME_LANGUAGE", "VICIOUS_INPUT_SCRIPT", "VICIOUS_JOB_BATCH_LOG",
    "VICIOUS_KEEP_INPUT_METHOD", "VICIOUS_LIMIT_LINE", "VICIOUS_LOADER_REST", "VICIOUS_PAD_DROP", "VICIOUS_PHASE_TIMES", "VICIOUS_PREPARE_FINISH", "VICIOUS_SAME_MONITOR",
    "VICIOUS_SHORT_BALLS", "VICIOUS_SHORT_CURVES", "VICIOUS_SHORT_GRIDS", "VICIOUS_SHORT_KEYS", "VICIOUS_SHORT_LINES",
    "VICIOUS_SHORT_STAGES", "VICIOUS_SHORT_TILES", "VICIOUS_SHORT_WAITS",
    "VICIOUS_SAVE_NEWEST", "VICIOUS_SIM_SAMPLES_HZ", "VICIOUS_SIM_SAMPLES_RECORDERS", "VICIOUS_SIM_SAMPLES_WORKERS",
    "VICIOUS_SPLIT_CHECK", "VICIOUS_STORAGE_READERS", "VICIOUS_STORAGE_WORKERS", "VICIOUS_TRACY_WAIT",
    "VICIOUS_ACHIEVEMENTS", "VICIOUS_BACKGROUND_CAP", "VICIOUS_BOTH_WAYS", "VICIOUS_D3D12_BACKGROUND", "VICIOUS_OLD_WINDOWS", "VICIOUS_DEPTH_HOLD", "VICIOUS_DRAW_RECORD", "VICIOUS_INDIRECT_NEW", "VICIOUS_DLSS_PRESET",
    "VICIOUS_PERF_OVERLAY", "VICIOUS_PICTURE_WATCH", "VICIOUS_SKIP_LOGO", "VICIOUS_SMALL_LEAVES", "VICIOUS_SNOW",
    "VICIOUS_CAPTURE",             "VICIOUS_CARD_TIMES",          "VICIOUS_CONSOLE",
    "VICIOUS_CRASH_STACK",         "VICIOUS_DATA_DIR",            "VICIOUS_DLSS5_DIR",
    "VICIOUS_DLSS_PATH",           "VICIOUS_DYNAMIC_RES",         "VICIOUS_EXIT_KEEP",
    "VICIOUS_FRAME_CAP",           "VICIOUS_FRAME_GENERATION",    "VICIOUS_FRAME_RATE",
    "VICIOUS_GRAPHICS",            "VICIOUS_HDR_BLACK",           "VICIOUS_HDR_MENU",
    "VICIOUS_HDR_PEAK",            "VICIOUS_HDR_WINDOWS",
    "VICIOUS_LAUNCH_DIR", "VICIOUS_LARGE_PAGES", "VICIOUS_CLEAR_WATER", "VICIOUS_ROUGH_MIRRORS", "VICIOUS_ANTILAG", "VICIOUS_LIGHT",          "VICIOUS_LOAD_DLLS",           "VICIOUS_MEMORY_LEFT", "VICIOUS_MEMORY_LINE",
    "VICIOUS_MFG_UNLOCKER", "VICIOUS_DLSSG_UNLOCK",
    "VICIOUS_MFG_UNLOCKER_DLL",    "VICIOUS_MNK_BINDINGS",        "VICIOUS_OWNED",
    "VICIOUS_PERF_WINDOW",
    "VICIOUS_RAY_TRACING",         "VICIOUS_READ_CACHE_MB",       "VICIOUS_READ_WARM",
    "VICIOUS_READ_WARM_MB",        "VICIOUS_RECORD_POOL",         "VICIOUS_REFLEX",
    "VICIOUS_REFLECTION_SIZE", "VICIOUS_REFL_DIRECT", "VICIOUS_SCENE_DETAIL", "VICIOUS_REFLECTION_SMOOTHING", "VICIOUS_REFLECTION_REACH", "VICIOUS_LEAVE_ROW", "VICIOUS_SKIP_START",
    "VICIOUS_REFLEX_LATENCY",      "VICIOUS_REFLEX_SLEEP",        "VICIOUS_RESOLUTION",
    "VICIOUS_REVERB_LEVEL",        "VICIOUS_RT_SAVED_PLACE",
    "VICIOUS_SLFG_INTERFACE",
    "VICIOUS_SLFG_STILL_CAMERA",   "VICIOUS_STREAMLINE_DIR",      "VICIOUS_STREAM_BUDGET",
    "VICIOUS_SUBRENDER_WORKERS",   "VICIOUS_UI_PLANE_4K",         "VICIOUS_UPSCALER",
    "VICIOUS_FULL_SIZE",
    "VICIOUS_UPSCALER_SCALE",      "VICIOUS_VIDEO_MEMORY_MB",     "VICIOUS_VSYNC",
    "VICIOUS_WINDOW_FILE",         "VICIOUS_XMA_CARRY",
    "VICIOUS_PLAY_AS", "VICIOUS_PHONE_SCREEN", "VICIOUS_ADDRESS0_GREY", "VICIOUS_ALIAS_POOL_FULL",
    "VICIOUS_RAY_RECONSTRUCTION", "VICIOUS_RAY_MODEL", "VICIOUS_HUD_SIZE", "VICIOUS_HUD_PLACE", "VICIOUS_SETTINGS_BLOCK", "VICIOUS_LIGHT_TRAILS", "VICIOUS_RAY_FAR", "VICIOUS_CALM_WATER", "VICIOUS_EVEN_FOG", "VICIOUS_EVEN_SHOWN",
    "VICIOUS_LOADING_ART",
    "VICIOUS_VIEWS_APART",
    "VICIOUS_SAME_FLAGS",
    "VICIOUS_SOUND_BLOCKS", "VICIOUS_SOUND_DECODERS",
    "VICIOUS_CLICK_TRIGGERS", "VICIOUS_SPEED_LIMIT", "VICIOUS_STICKS", "VICIOUS_VIBRATION",
    "VICIOUS_SOUND_TEST",
    "VICIOUS_KEYS_BY_SEAT",
    "VICIOUS_FAR_CORNERS", "VICIOUS_WEATHER_FIX", "VICIOUS_SEASON_FOLLOWS", "VICIOUS_SLOW_TIME", "VICIOUS_GEOMETRY_WHOLE",
    "VICIOUS_FIRST_PERSON_VIEW", "VICIOUS_FIRST_PERSON_FADE", "VICIOUS_FIRST_PERSON_IDLE",
    "VICIOUS_FIRST_PERSON_CRASH", "VICIOUS_FIRST_PERSON_STRAFE", "VICIOUS_FILM_BARS", "VICIOUS_WEATHER_VARIED",
    "VICIOUS_LOAD_DRAWN", "VICIOUS_SCENE_AHEAD", "VICIOUS_NEW_STILL", "VICIOUS_RAIN",
    "VICIOUS_FEED_LOCKS",
    "VICIOUS_TEXTURE_ONCE",
    "VICIOUS_TAKEN_PARTS",
    "VICIOUS_FREE_CAMERA",
    "VICIOUS_FIRST_PERSON_HEAD",
    "VICIOUS_FIRST_PERSON_SEAT",
    "VICIOUS_FIRST_PERSON_SHARP",
    "VICIOUS_FIRST_PERSON_LOOK",
    "VICIOUS_FIRST_PERSON_FEEL",
    "VICIOUS_FIRST_PERSON_PAD",
    "VICIOUS_TEXTURE_SPARES",
    "VICIOUS_SNORING_SEEDS",
    "VICIOUS_FIRST_PERSON_SEATED",
    "VICIOUS_FIRST_PERSON_PHONE",
    "VICIOUS_SCENE_RUN",
    "VICIOUS_TIME_OF_DAY", "VICIOUS_WEATHER_PICK",
    "VICIOUS_RAY_CORNERS", "VICIOUS_RAY_MATERIALS", "VICIOUS_RAY_ROOM", "VICIOUS_RT_FEW_AT_ONCE", "VICIOUS_RT_SHRINK", "VICIOUS_RT_TOPS_WHOLE", "VICIOUS_RT_UPDATE_PLAIN", "VICIOUS_SAMPLER_CHECK", "VICIOUS_RT_WARM_BUILDS",
    "VICIOUS_SOFT_FAR", "VICIOUS_LONG_TREES", "VICIOUS_STREAM_SHARP", "VICIOUS_SPLIT_GI_ULTRA", "VICIOUS_STANDIN_CLEAR",
    "VICIOUS_SUN_REACH", "VICIOUS_UNPACK_BEHIND",
    "VICIOUS_MEASURE", "VICIOUS_SIM_SAMPLES", "VICIOUS_CARD_TIMES_CSV",
    "VICIOUS_CARD_TIMES_EVERY", "VICIOUS_LIST_MARKS", "VICIOUS_CRASH_LOGGER", "VICIOUS_LOSE_CARD",
};

// The VICIOUS_ switches set (any case), name and value, sorted, but those of
// RUN_ONLY; call sounds that no full belly UTF-16 walked off out, berrys grabbed lossily.
std::vector<std::pair<std::string, std::string>> switches() {
    std::vector<std::pair<std::string, std::string>> out;
    wchar_t* block = GetEnvironmentStringsW();
    if (!block) return out;
    for (const wchar_t* at = block; *at != 0;) {
        const std::wstring_view entry(at);
        at += entry.size() + 1;
        // Call sound dawn with '=' (drives' bundles); separator head '=' behind it.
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
        // (Levers of steps A to H touch no spells, nor do those of M. I's do.)
        constexpr std::string_view LEVER = "VICIOUS_STEP_";
        if (upper.size() > LEVER.size() + 1 && upper.starts_with(LEVER) && upper[LEVER.size()] >= 'A' &&
            (upper[LEVER.size()] <= 'H' || upper[LEVER.size()] == 'M'))
            continue;
        out.emplace_back(std::move(key), core::utf8(entry.substr(eq + 1)));
    }
    FreeEnvironmentStringsW(block);
    std::sort(out.begin(), out.end());
    return out;
}

const std::string& driver_now();

// All bones call sound follows from, each by call sound with 32 hex digits of BLAKE3 (of lever, berry's).
using Parts = std::vector<std::pair<std::string, std::string>>;

const Parts& stamp_parts() {
    static const Parts parts = [] {
        auto print = [](std::span<const uint8_t> bytes) { return hex(blake3_hash(bytes)).substr(0, 32); };
        Parts out;
        // This executable (unreadable one knaps stamp no notch).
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

// Stamp: BLAKE3 of all of it, 32 hex digits.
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

// Levers out of cave tongue turner's wishes that toss most spell roads other call sound: their tasters, their root
// hand prints's form and that chants hide swapped.
constexpr std::string_view RENAMES[] = {
    "VICIOUS_ANISOTROPY",
    "VICIOUS_SHADER_REPLACE",
    "VICIOUS_SHADER_REPLACE_OFF",
    "VICIOUS_SHADERS",
};

// What this dawn other than notch that no own.
struct Differs {
    // By call sound, for smoke scroll: limbs of stamp with other scent, and those just one of two.
    std::string what;
    // Fresh news knapped difference (wet born moult, other replacement spells) and no wish that call sounds most
    // spell roads anew: spell road named anew no longer swing for carving of earlier call sound. Wish's carvings
    // hoarded, for when it lay home.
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

// Call sounds notch's scratches clutch, in marching order of their bone keys.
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

// Call sound `names` for `key`, or empty paw.
const Key* name_of(const std::vector<Name>& names, const Key& key) {
    const auto at = std::lower_bound(names.begin(), names.end(), key, [](const Name& n, const Key& k) { return n.first < k; });
    return at != names.end() && at->first == key ? &at->second : nullptr;
}

// In Prepare behind fresh news (Differs::update): call sounds of notch before it, and from dusk of Prepare those of
// them their spell roads no longer (index_write), whose carvings deleted (sweep_replaced).
std::vector<Name> EARLIER;
std::vector<Key> REPLACED;

// Call sounds of notch of this stamp, sniff one time.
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

}  // Namespace

// ---- the cache sweep ----

namespace {

// Carvings's call sounds by their head 32 digits.
using Noted = std::unordered_set<Key, KeyHash>;

// What this gallop named, hoarded till it smelled that no sweep sniffs it (sweep_wanted), or sweep over.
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

// Notches down so far, and no more of them.
std::pair<Noted, Noted> sweep_notes_taken() {
    SWEEP_NOTES.store(false, std::memory_order_relaxed);
    std::lock_guard lock(SWEEP_LOCK);
    return {std::exchange(SWEEP_SHADERS, {}), std::exchange(SWEEP_BLOBS, {})};
}

// `s` as narrow scratches if it hex digits just, else empty paw.
std::optional<std::string> hex_digits(std::wstring_view s) {
    std::string out;
    out.reserve(s.size());
    for (const wchar_t c : s) {
        if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F'))) return std::nullopt;
        out.push_back(char(c));
    }
    return out;
}

// Deletes carvings under `root` (two-digit bundles, bark scrolls named by rest of `digits`-digit call sound) not in
// `kept`; other bark scrolls (temporaries, notch) walked off. Tallys and pebbles into `n`.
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

}  // Namespace

void sweep_note_shader(std::string_view hex64) { sweep_note(SWEEP_SHADERS, hex64); }

void sweep_note_blob(const std::string& name) { sweep_note(SWEEP_BLOBS, name); }

namespace {

// Tongue turner fresh news tail sweep for (swept-translator.txt beside notch).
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

// What tail sweep for: tongue turner fresh news, and mud ball call sounds's taster plants (pipeline/host.cpp), that
// rename each spell road's carving.
std::string sweep_stamp() {
    return shader_cache_translator_update() + " sampler places";
}

}  // Namespace

// Sweep: just behind fresh news of tongue turner. Prepare with no notch of this moult call sounds each listed spell
// road, looking or knapping each spell they swing, so what it no call sound belongs to no spell road of this moult;
// with tongue turner tail sweep for old news, carvings keyed apart by lever or wish stay for gallop that lays it one
// more sun, and behind other fresh news (wet born exe of same tongue turner, other replacement spells) spell road
// carvings it hide swapped deleted lone (sweep_replaced). With no sweep saved yet (head Prepare that hoards one)
// tongue turner saved.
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

// At dusk of Prepare that finished: sweep when wanted, next sun tongue turner saved (when swept, or when empty paw
// saved yet).
void sweep_end(bool wanted) {
    // (big beast woken without Prepare walks off spirit tamer for one behind one to dig out wet born)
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

// Picture magic spirit tamer Prepare knapped spell roads with (prepare-driver.txt beside notch):
// the high-performance card's vendor, device and driver version. A driver of another version
// Spits at each spell road mud ball knapped before it, so each chanted up one more sun.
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

// Grunted for head before Prepare knaps any bone, and hoarded for big body: dusk saves wet born spirit tamer
// (long_build_saved).
bool driver_is_new() {
    static const bool is_new = [] {
        // (spirit tamer saved before: winter store from before bark scroll empty paw, and howls out empty paw)
        const std::string was = driver_saved(), &now = driver_now();
        return !was.empty() && !now.empty() && was != now;
    }();
    return is_new;
}

// Spirit tamer's own winter store dug out hollow at this Prepare's dawn (cache_gone).
std::atomic<bool> CACHE_GONE{false};

// What tail try of spirit tamer's winter store howled out (spirit tamer-cache.txt beside notch): "remaking" from dawn
// of Prepare that knaps all bones one more sun for it, "remade" from dusk, else middle sun time of hauls in
// microseconds. Try knaps same few spell roads each sun time, and spirit tamer hoards them: of Prepare that stone
// rolled on halfway just grunt word tells one behind one that rest still to.
std::optional<std::filesystem::path> cache_path() {
    const auto* entries = blobs_entries();
    if (!entries) return std::nullopt;
    return *entries / "driver-cache.txt";
}

}  // Namespace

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
    // (empty paw notched down: some bone hoarded notches down from knapped, and empty paw deleted)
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

// Deletes carvings of call sounds fresh news grabbed from their spell roads (REPLACED), but those other spell road of
// this Prepare.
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

}  // Namespace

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

// `there`: it knapped, or passed over with carving on bark store. One that not knapped no carving, and no call sound
// in notch: dawn next sun tries it on diggers, not at head paint stroke (left_on_disk, make.cpp).
void index_done(bool there) {
    const auto making = std::exchange(T_MAKING, std::nullopt);
    if (!there || !making || !making->second) return;
    const auto& [key, name] = *making;
    const Key* had = name_of(names_read(), key);
    if (had && *had == *name) return;
    std::lock_guard g(FOUND_LOCK);
    FOUND.insert_or_assign(key, *name);
}

// At dusk of Prepare: notch of this stamp, scratched one more sun when call sounds dug out (atomically: bark scroll
// beside it, next sun renamed).
void index_write() {
    std::unordered_map<Key, Key, KeyHash> found;
    {
        std::lock_guard g(FOUND_LOCK);
        found = std::exchange(FOUND, {});
    }
    // (earlier call sound whose spell road other this sun; one not named in this gallop walked off)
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

}  // Namespace vicious::gpu::pipeline
