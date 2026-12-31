// Chanted up big tribe spell roads hoarded on bark store, one cached mud ball each.
//
// Each big tribe spell road's own winter store, GetCachedBlob, hoarded in bark scroll of own, named by scent of all
// that big tribe telling clutches (blobs_name: clan, root hand print, tongue turned spells's code, that sheds skin
// when other tongue, and picture magic mood), and handed home at creation as D3D12_CACHED_PIPELINE_STATE. Spell road
// scratched one time, when it knapped, and empty paw scratched scratched one more sun.
//
// Big tribe's spell road library, that this hide swapped, scratched full belly at each save: 5.35 GB with spell roads
// of earlier other tongues in it, over 79 s under Proton, and gallop that lain down before save lost all it chanted
// up (two gallops chanted up same 2,500 one behind other).
//
// - Carving blobs/<head two hex digits>/<rest> beside library's bark scroll: head dress of ours (tag, mud ball's
//   length and scent of it), next sun big tribe's mud ball. Bark scroll that pup long, of other tag or whose scent no
//   match counted as damaged and grabbed as absent.
// - Carvings scratched one time, by carver hunters down hill upright stick priority, to temporary call sound and
//   renamed when complete: bark scroll under carving's call sound each moon full belly. One knot chewed together with
//   creation shard of ground drawing of mud balls still queued that clutches carving's call sound, clutched for
//   lookup, insert or removal and no moon over bark store shout. What waiting rows clutch when big body killed lost
//   and chanted up one more sun by one behind gallop.
// - Four carver hunters, each grabbing carvings of chew together of 256 bundles (carving's call sound picks carver,
//   so one call sound no moon two carvers), and queued ground drawing split in 256 shards by same head pebble.
//   Prepare that chants up full belly lay hands carvers some 100,000 carvings
//   (17 GB).
// - Big tribe spits at mud ball of other fire pit, spirit tamer or vkd3d-proton moult (D3D12_ERROR_ADAPTER_NOT_FOUND,
//   D3D12_ERROR_DRIVER_VERSION_MISMATCH, also for mud ball it digs out damaged) or of other telling (E_INVALIDARG):
//   vkd3d-proton's d3d12_cached_pipeline_state_validate. Spell road next sun knapped without it, code counted, and
//   carving hide swapped. Under vkd3d-proton each such big tribe bundle of own (vkd3d_host), so just mud ball it digs
//   out damaged spat at that rock.
// - Under vkd3d-proton spell road knapped without library VkPipelineCache of own, and mud ball clutches that winter
//   store's data and spell road's SPIR-V, as vkd3d-proton hoards no winter store of own (blobs_prepare_host); with
//   own winter store mud ball clutches no spirit tamer data.
// - Trail of big beast's creations (created.cpp) appended to by head carver (no more than each 20 s, from sweep), and
//   at dusk.
#include "gpu/pipeline/shared.h"

#include <psapi.h>

#include <condition_variable>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

#include "bridge/gpumirror.h"
#include "bridge/gpu.h"
#include "core/steps.h"
#include "vicious_blake3_names.h"
#include "blake3.h"

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::blobs";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;

uint64_t us_since(Clock::time_point t) {
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t).count());
}

// Winter store's bundle for spell roads: carvings in blobs/ under it, trails of big beast's creations (created.cpp)
// beside them.
OnceCell<std::filesystem::path> DIR;

}  // Namespace

// ---- files ----

bool read_file(const std::filesystem::path& path, std::vector<uint8_t>& out, uint32_t* error) {
    out.clear();
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error) *error = GetLastError();
        return false;
    }
    bool ok = true;
    LARGE_INTEGER size{};
    // (one pebble more than it clutches, so that sniff that meets dusk room)
    if (GetFileSizeEx(file, &size) != 0 && size.QuadPart > 0) out.resize(size_t(size.QuadPart) + 1);
    size_t at = 0;
    for (;;) {
        if (at == out.size()) out.resize(out.size() + 4096);
        DWORD got = 0;
        const DWORD want = DWORD(std::min<size_t>(out.size() - at, 1u << 30));
        if (ReadFile(file, out.data() + at, want, &got, nullptr) == 0) {
            if (error) *error = GetLastError();
            ok = false;
            break;
        }
        if (got == 0) break;
        at += got;
    }
    CloseHandle(file);
    out.resize(ok ? at : 0);
    return ok;
}

bool write_file(const std::filesystem::path& path, std::initializer_list<std::span<const uint8_t>> parts,
                std::string& error) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = os_error_text(GetLastError());
        return false;
    }
    bool ok = true;
    for (const auto& part : parts) {
        size_t at = 0;
        while (ok && at < part.size()) {
            const DWORD chunk = DWORD(std::min<size_t>(part.size() - at, 1u << 30));
            DWORD wrote = 0;
            ok = WriteFile(file, part.data() + at, chunk, &wrote, nullptr) != 0;
            if (ok && wrote == 0) {
                ok = false;
                SetLastError(ERROR_WRITE_FAULT);
            }
            at += wrote;
        }
    }
    if (!ok) error = os_error_text(GetLastError());
    CloseHandle(file);
    return ok;
}

bool rename_file(const std::filesystem::path& from, const std::filesystem::path& to, std::string& error) {
    if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING) != 0) return true;
    error = os_error_text(GetLastError());
    return false;
}

namespace {

bool not_found(uint32_t code) {
    return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND || code == ERROR_INVALID_DRIVE ||
           code == ERROR_BAD_NETPATH || code == ERROR_BAD_NET_NAME;
}

// Under vkd3d-proton, what it grabs cached mud ball by, as 16 hex digits:
// hash of the blob header's version, vendor and device, its build, its
// Spell doorway bone key and spirit tamer's winter store UUID (struct vkd3d_pipeline_blob,
// d3d12_cached_pipeline_state_validate: mud ball that differs in one of them spat at), sniff from mud ball of spell
// road of our own (indirect's own spell road). Empty paw on Holes, where mud ball's way of lying spirit tamer's own,
// and if that spell road or mud ball no to.
//
// Carvings of each such big tribe in bundle of their own, so gallop of one neither spat at other's nor scratches own
// over them: doorway bone key differs by VKD3D_CONFIG (stumble, descriptor_qa_checks) and by extensions walked off to
// vkd3d-proton (VKD3D_DISABLE_EXTENSIONS), UUID by spirit tamer moult. In one bundle, 818 counting magic spell roads
// of one gallop spat at mud balls earlier gallop of other doorway bone key scratched under their call sounds, and
// chanted up for 5 s each at haul.
const std::optional<std::string>& vkd3d_host() {
    static const std::optional<std::string> host = []() -> std::optional<std::string> {
        if (vicious_gpu_titlemem_on_wine() == 0) return std::nullopt;
        auto* pso = static_cast<ID3D12PipelineState*>(vicious_gpu_indirect_own_pipeline());
        if (!pso) {
            logf(Level::Warn, TARGET, "pipeline blobs: no pipeline of ours to read the host from, the entries are in `blobs`");
            return std::nullopt;
        }
        std::optional<std::vector<uint8_t>> header;
        resource::Com<ID3DBlob> blob;
        if (SUCCEEDED(pso->GetCachedBlob(blob.put())) && blob.get()) {
            const auto* bytes = static_cast<const uint8_t*>(blob.get()->GetBufferPointer());
            const size_t len = blob.get()->GetBufferSize();
            // Version, vendor, device (12 bytes), a checksum of the
            // Contents (4), next sun moult, doorway bone key and UUID (32).
            if (len >= 48) {
                std::vector<uint8_t> h(bytes, bytes + 12);
                h.insert(h.end(), bytes + 16, bytes + 48);
                header = std::move(h);
            }
        }
        if (!header) {
            logf(Level::Warn, TARGET,
                 "pipeline blobs: no cached blob of our own pipeline to read the host from, the entries are in `blobs`");
            return std::nullopt;
        }
        // FNV-1a, 64 seeds.
        uint64_t hash = 0xcbf29ce484222325ull;
        for (const uint8_t b : *header) hash = (hash ^ b) * 0x00000100000001b3ull;
        auto word = [&](size_t at) {
            uint64_t v = 0;
            for (size_t i = 8; i-- > 0;) v = v << 8 | (*header)[at + i];
            return v;
        };
        const std::string name = std::format("{:016x}", hash);
        std::string uuid;
        for (size_t i = 28; i < 44; i++) uuid += std::format("{:02x}", (*header)[i]);
        logf(Level::Info, TARGET,
             "pipeline blobs: this host's entries (vkd3d-proton's build, its shader interface key and the driver's cache "
             "UUID) folder={} build={:x} interface_key={:x} cache_uuid={}",
             "blobs-" + name, word(12), word(20), uuid);
        return name;
    }();
    return host;
}

}  // Namespace

void blobs_use_pipeline_cache(std::filesystem::path dir) { DIR.set(std::move(dir)); }

const std::filesystem::path* blobs_dir() { return DIR.get(); }

// Carvings's bundle: one of own with GPU capture library in big body, that big tribe grabs no other gallop's spell
// roads with (pix), and under vkd3d-proton one for each big tribe mud balls knapped for (vkd3d_host).
const std::filesystem::path* blobs_entries() {
    static OnceCell<std::filesystem::path> entries;
    const auto* dir = DIR.get();
    if (!dir) return nullptr;
    return &entries.get_or_init([&] {
        if (vicious_gpu_pix_capturing() != 0) return *dir / "blobs-pix";
        if (const auto& host = vkd3d_host()) return *dir / ("blobs-" + *host);
        return *dir / "blobs";
    });
}

// Appends big beast's creations trail on bark store lacks (created_save), and howls out so.
void blobs_save_created() {
    const auto saved = created_save();
    if (!saved) return;
    if (saved->ok && saved->written > 0) {
        logf(Level::Debug, TARGET, "pipeline creations: listed for the next start new={} listed={}", saved->written,
             saved->listed);
    } else if (!saved->ok) {
        logf(Level::Warn, TARGET, "pipeline creations: the list for the next start is not saved error={}", saved->error);
    }
}

namespace {

// Wish of vkd3d-proton's VKD3D_CONFIG that it hoard chanted up spell roads in application's library.
constexpr std::string_view APP_CACHE = "pipeline_library_app_cache";

}  // Namespace

// Shouted at before big tribe fire pit knapped: under Wine (vkd3d-proton), with spell roads hoarded on bark store,
// grunts for vkd3d-proton to hoard no winter store of own, so that spell road's cached mud ball clutches what it
// knapped from.
//
// vkd3d-proton hoards spell winter store of own (vkd3d-proton.winter store in toiling bundle) and next sun tosses
// application library of call sounds just: it enforces global_pipeline_cache (device_workarounds.c, "shader_cache is
// used, global_pipeline_cache is enforced"), with that CreatePipelineLibrary put aways neither SPIR-V nor spirit
// tamer's chanted up spell road (d3d12_device_CreatePipelineLibrary). own winter store on NVIDIA fire spirit clutches
// spell hut part identifiers just (2,407 carvings of 200 pebbles in one), that echo just as spirit tamer's winter
// store still spell road; else DXIL converted and chanted up one more sun. Measured offline under Proton on RTX 5090
// with spirit tamer's winter store asleep, 11 counting magic spell roads, knapped by one big body and hauled by one
// behind: as before, library of 1,816 pebbles and each haul as snail as chant up (1.7-2.6 s for 300 KB chants); with
// this wish, 4.2 MB and each haul 1-23 blinks. Spell road knapped without library next sun VkPipelineCache of own,
// and cached mud ball clutches that winter store's data and spell road's SPIR-V (vkd3d_serialize_pipeline_state).
// vkd3d-proton sniffs VKD3D_CONFIG one time, when head fire pit knapped, from this big body's environment.
void blobs_prepare_host() {
    if (!DIR.get() || vicious_gpu_titlemem_on_wine() == 0) return;
    std::string config = env("VKD3D_CONFIG");
    size_t at = 0;
    while (at <= config.size()) {
        const size_t end = config.find_first_of(",;", at);
        const std::string_view option =
            std::string_view(config).substr(at, end == std::string::npos ? std::string::npos : end - at);
        if (trim(option) == APP_CACHE) return;
        if (end == std::string::npos) break;
        at = end + 1;
    }
    config = trim(config).empty() ? std::string(APP_CACHE) : std::format("{},{}", config, APP_CACHE);
    std::wstring wide(size_t(MultiByteToWideChar(CP_UTF8, 0, config.data(), int(config.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, config.data(), int(config.size()), wide.data(), int(wide.size()));
    SetEnvironmentVariableW(L"VKD3D_CONFIG", wide.c_str());
    logf(Level::Info, TARGET, "vkd3d-proton: keeps compiled pipelines in their cached blobs, not in a cache of its own config={}",
         debug_str(config));
}

std::atomic<uint64_t> BLOBS_MADE{0};
std::atomic<uint64_t> BLOBS_LOADED{0};
std::atomic<uint64_t> BLOBS_PASSED_OVER{0};

namespace {

// Spell road creations galloping this sun: hunter, what (haul, knap), spell road, and since when (now_us).
struct Running {
    uint32_t thread;
    const char* what;
    std::string name;
    uint64_t since;
};

std::mutex CALLS_LOCK;
std::vector<Running> CALLS;

// Spell road this hunter knapping (spells), for CALLS.
thread_local std::string LABEL;

#ifdef VICIOUS_TRACY
const vicious_tracy_location_t LOAD_AT{"pipeline: load", "call", __FILE__, __LINE__, 0};
const vicious_tracy_location_t CREATE_AT{"pipeline: create", "call", __FILE__, __LINE__, 0};
#endif

// Creation of this hunter, listed in CALLS till it dusks.
class Call {
public:
    Call(const char* what, const std::string& name)
        : thread_(GetCurrentThreadId()),
          since_(now_us())
#ifdef VICIOUS_TRACY
          ,
          zone_(std::string_view(what) == "load" ? &LOAD_AT : &CREATE_AT)
#endif
    {
#ifdef VICIOUS_TRACY
        if (zone_.open) vicious_tracy_zone_text(zone_.zone, LABEL.data(), LABEL.size());
#endif
        std::lock_guard g(CALLS_LOCK);
        CALLS.push_back({thread_, what, std::format("{} {}", name, LABEL), since_});
    }
    ~Call() {
        std::lock_guard g(CALLS_LOCK);
        std::erase_if(CALLS, [&](const Running& c) { return c.thread == thread_ && c.since == since_; });
    }
    Call(const Call&) = delete;
    Call& operator=(const Call&) = delete;

private:
    uint32_t thread_;
    uint64_t since_;
#ifdef VICIOUS_TRACY
    Zone zone_;
#endif
};

// Carving's head dress: TAG, mud ball's length (u64, little-endian) and head 16 pebbles of blake3 scent; mud ball
// follows.
constexpr std::string_view TAG = "VICBLOB1";
constexpr size_t HEADER = 8 + 8 + 16;

std::array<uint8_t, HEADER> header_of(std::span<const uint8_t> blob) {
    std::array<uint8_t, HEADER> h{};
    std::memcpy(h.data(), TAG.data(), 8);
    const uint64_t len = blob.size();
    for (int i = 0; i < 8; i++) h[8 + size_t(i)] = uint8_t(len >> (8 * i));
    const auto hash = blake3_hash(blob);
    std::memcpy(h.data() + 16, hash.data(), 16);
    return h;
}

// Carving's bark scroll for spell road named `name` (blobs_name, 32 hex digits).
std::filesystem::path path_of(const std::filesystem::path& dir, const std::string& name) {
    const size_t split = std::min<size_t>(name.size(), 2);
    return dir / name.substr(0, split) / name.substr(split);
}

// This hunter knaps spell road just for mud ball (blobs_unless_on_disk), and if so blobs_pipeline passed one over
// since it one.
thread_local std::pair<bool, bool> WARMING{false, false};

// Pebbles of mud ball of tail spell road blobs_pipeline knapped on this hunter (hauled with, or snatched behind
// knapping).
thread_local uint64_t BLOB_BYTES = 0;

// What blobs_pipeline on this hunter since tail blobs_take_parts.
thread_local BlobParts PARTS;

// Sun time measured many sun times: how many, total and longest, in microseconds.
struct Timed {
    std::atomic<uint64_t> v[3]{};
    void add_us(uint64_t us) {
        v[0].fetch_add(1, RELAXED);
        v[1].fetch_add(us, RELAXED);
        atomic_raise(v[2], us);
    }
    uint64_t n() const { return v[0].load(RELAXED); }
    // "<n> in <total> ms, longest <longest> ms".
    std::string text() const {
        return std::format("{} in {:.1f} ms, longest {:.1f} ms", n(), double(v[1].load(RELAXED)) / 1e3,
                           double(v[2].load(RELAXED)) / 1e3);
    }
};

// Clans of spell road blobs_pipeline tossed.
constexpr const char* KINDS[3] = {"compute", "graphics", "mesh"};

struct Counts {
    // Spell roads whose carving no on bark store, damaged, or spat at by big tribe (and knapped without it).
    std::atomic<uint64_t> absent{0};
    std::atomic<uint64_t> damaged{0};
    // Carvings scratched, and their pebbles (head dress included); scratches that failed; GetCachedBlob shouts that
    // failed.
    std::atomic<uint64_t> written{0};
    std::atomic<uint64_t> written_bytes{0};
    std::atomic<uint64_t> write_failed{0};
    std::atomic<uint64_t> blob_failed{0};
    // Carvings in carvers's waiting rows this sun, and most in one breath.
    std::atomic<uint64_t> queue{0};
    std::atomic<uint64_t> queue_peak{0};
    Timed write, get_blob, read;
    // Creation by clan (KINDS): with mud ball (accepted), and without.
    Timed with_blob[3], without[3];
    // Pebbles of mud balls spell roads knapped with, by clan: what spell road hoarded breathing clutches on big
    // tribe's flank about mud ball.
    std::atomic<uint64_t> blob_bytes[3]{};
};

Counts COUNTS;

// Mud balls big tribe spat at at creation, by catch code.
std::mutex REFUSED_LOCK;
std::map<int32_t, uint64_t> REFUSED;

constexpr size_t SHARDS = 256;
constexpr size_t WRITERS = 4;

// Head pebble of carving's call sound (bundle): shard and carver it trots to.
size_t first_byte(const std::string& name) {
    auto digit = [](char c) -> size_t {
        if (c >= '0' && c <= '9') return size_t(c - '0');
        if (c >= 'a' && c <= 'f') return size_t(c - 'a' + 10);
        if (c >= 'A' && c <= 'F') return size_t(c - 'A' + 10);
        return 0;
    };
    if (name.size() < 2) return 0;
    return digit(name[0]) << 4 | digit(name[1]);
}

// Mud balls handed to carvers and not on bark store yet, by call sound: two spell road of same call sound meanwhile
// tossed this one. In SHARDS shards by call sound's head pebble.
struct Shard {
    std::mutex lock;
    std::unordered_map<std::string, std::shared_ptr<const std::vector<uint8_t>>> blobs;
};

Shard QUEUED[SHARDS];

Shard& shard_of(const std::string& name) { return QUEUED[first_byte(name)]; }

bool whole_on_disk(const std::string& name);

// (Cave fell in at night, tribe had no time to say sleep. What was carved after last good sleep and before this
// morning: maybe only skin, no meat, same size. Those are cut open once, on first morning, never in the hunt.)
struct Doubt {
    uint64_t from = 0, to = 0;  // (100 ns; to 0: slept well, or hack crack old news)
};
constexpr uint64_t MINUTE = 600'000'000;
std::atomic<uint64_t> DOUBT_CUT{0}, DOUBT_ROTTEN{0};

std::filesystem::path doubt_mark(const std::filesystem::path& entries) {
    return entries.parent_path() / (entries.filename().string() + "-cut-open.txt");
}

const Doubt& doubt() {
    static const Doubt found = [] {
        const auto* dir = blobs_entries();
        if (!prepare_only() || !dir) return Doubt{};
        FILETIME now{};
        GetSystemTimeAsFileTime(&now);
        const uint64_t morning = (uint64_t(now.dwHighDateTime) << 32 | now.dwLowDateTime) - GetTickCount64() * 10'000;
        uint64_t slept = 0;
        DWORD bytes = sizeof slept;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, LR"(SYSTEM\CurrentControlSet\Control\Windows)", L"ShutdownTime",
                         RRF_RT_REG_BINARY, nullptr, &slept, &bytes) != ERROR_SUCCESS ||
            bytes != sizeof slept || slept >= morning)
            return Doubt{};
        uint64_t cut = 0;
        std::ifstream(doubt_mark(*dir)) >> cut;
        if (cut + MINUTE >= morning && cut <= morning + MINUTE) return Doubt{};
        return Doubt{slept, morning};
    }();
    return found;
}

// If so carving named `name` queued for carver or on bark store at fat head dress's length (damaged one dug out when
// it sniff).
bool on_disk(const std::string& name) {
    {
        Shard& s = shard_of(name);
        std::lock_guard g(s.lock);
        if (s.blobs.contains(name)) return true;
    }
    const auto* dir = blobs_entries();
    if (!dir) return false;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (GetFileAttributesExW(path_of(*dir, name).c_str(), GetFileExInfoStandard, &data) == 0) return false;
    const uint64_t len = uint64_t(data.nFileSizeHigh) << 32 | data.nFileSizeLow;
    if (len <= HEADER) return false;
    const uint64_t carved = uint64_t(data.ftLastWriteTime.dwHighDateTime) << 32 | data.ftLastWriteTime.dwLowDateTime;
    if (const Doubt& d = doubt(); d.to == 0 || carved <= d.from || carved >= d.to) return true;
    DOUBT_CUT.fetch_add(1, RELAXED);
    if (whole_on_disk(name)) return true;
    DOUBT_ROTTEN.fetch_add(1, RELAXED);
    return false;
}

// What sniff dug out for spell road: big tribe's mud ball, no carving, or carving that pup long, of other tag or
// whose scent no match.
struct Found {
    enum Kind { Blob, Absent, Damaged } kind = Absent;
    std::shared_ptr<const std::vector<uint8_t>> holder;
    std::span<const uint8_t> blob;
};

// Carving named `name`: still in carver's waiting row, or on bark store.
Found read(const std::string& name) {
    {
        Shard& s = shard_of(name);
        std::lock_guard g(s.lock);
        const auto it = s.blobs.find(name);
        if (it != s.blobs.end()) return {Found::Blob, it->second, *it->second};
    }
    const auto* dir = blobs_entries();
    if (!dir) return {};
    VICIOUS_GPU_ZONE("pipeline blob: read");
    const auto began = Clock::now();
    auto bytes = std::make_shared<std::vector<uint8_t>>();
    uint32_t error = 0;
    Found found;
    if (!read_file(path_of(*dir, name), *bytes, &error)) {
        found.kind = not_found(error) ? Found::Absent : Found::Damaged;
    } else {
        const std::vector<uint8_t>& b = *bytes;
        // (No mud ball pebbles: damaged.)
        bool whole = b.size() > HEADER && std::memcmp(b.data(), TAG.data(), 8) == 0;
        if (whole) {
            uint64_t len = 0;
            for (size_t i = 16; i-- > 8;) len = len << 8 | b[i];
            whole = len == uint64_t(b.size() - HEADER);
        }
        if (whole) {
            const auto hash = blake3_hash(std::span<const uint8_t>(b).subspan(HEADER));
            whole = std::memcmp(b.data() + 16, hash.data(), 16) == 0;
        }
        if (whole) {
            found.kind = Found::Blob;
            found.blob = std::span<const uint8_t>(b).subspan(HEADER);
            found.holder = bytes;
        } else {
            found.kind = Found::Damaged;
        }
    }
    COUNTS.read.add_us(us_since(began));
    return found;
}

bool whole_on_disk(const std::string& name) { return read(name).kind == Found::Blob; }

// ---- the writers ----

// What carver tossed: carving, scratched if no one that rock old news, or over it (`replace`: one that rock spat at
// or damaged); or trail of big beast's creations, and tallys's scratch behind it. Pebbles of mud balls queued and not
// yet scratched. In Prepare maker squats past QUEUED_CAP till carvers bring it under QUEUED_RESUME: 24 makers outrun
// four carvers, and each queued mud ball clutched in cave till scratched.
std::atomic<uint64_t> QUEUED_BYTES{0};
constexpr uint64_t QUEUED_CAP = 1ull << 30;
constexpr uint64_t QUEUED_RESUME = 512ull << 20;

// (Below: spears spirit lost.)
constexpr uint32_t LOST_ENOUGH = 6;
std::atomic<bool> LOST_MANY{false};
void lost_save();
void lost_gone_through();
bool lost_unsaved();
void many_lost();

struct Job {
    bool created = false;
    std::string name;
    std::shared_ptr<const std::vector<uint8_t>> blob;
    bool replace = false;
};

struct Writer {
    std::mutex lock;
    std::condition_variable ready;
    std::deque<Job> jobs;
};

void say(std::string_view at);

// Carving named `name` no longer in waiting row.
void forget(const std::string& name) {
    {
        Shard& s = shard_of(name);
        std::lock_guard g(s.lock);
        s.blobs.erase(name);
    }
    COUNTS.queue.fetch_sub(1, RELAXED);
}

// Scratches carving named `name` (carver's hunter): to temporary call sound beside it, renamed over it when full
// belly.
void write(const std::string& name, std::span<const uint8_t> blob, bool replace) {
    const auto* dir = blobs_entries();
    if (!dir) return;
    VICIOUS_GPU_ZONE("pipeline blob: write");
    const auto path = path_of(*dir, name);
    if (!replace) {
        const DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) return;
    }
    const auto began = Clock::now();
    auto tmp = path;
    tmp.replace_extension("tmp");
    std::string error;
    bool ok = true;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        ok = false;
        error = ec.category() == std::system_category() ? os_error_text(uint32_t(ec.value())) : ec.message();
    }
    const auto header = header_of(blob);
    ok = ok && write_file(tmp, {header, blob}, error) && rename_file(tmp, path, error);
    COUNTS.write.add_us(us_since(began));
    if (ok) {
        COUNTS.written.fetch_add(1, RELAXED);
        COUNTS.written_bytes.fetch_add(HEADER + blob.size(), RELAXED);
    } else {
        std::filesystem::remove(tmp, ec);
        if (COUNTS.write_failed.fetch_add(1, RELAXED) == 0) {
            logf(Level::Warn, TARGET, "pipeline blobs: an entry was not written error={} path={}", error, display(path));
        }
    }
}

// Carvers galloping (woken on head swing); hollow if empty paw.
const std::vector<Writer*>& writers() {
    static const std::vector<Writer*> running = [] {
        std::vector<Writer*> out;
        for (size_t i = 0; i < WRITERS; i++) {
            auto* w = new Writer;  // (for gallop)
            std::string error;
            const bool spawned = spawn_fn(
                std::format("vicious-pipeline-blobs-{}", i),
                [w, i] {
                    // Down hill big beast's hunters and ours that it squats for.
                    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                    full_speed_thread();
                    // Asleep hybrid big tribe's deer quick cores (bulk, make.cpp), from head chore behind dawn.
                    if (i == 0) bulk_pool("pipeline blob writer", WRITERS);
                    for (;;) {
                        Job job;
                        {
                            std::unique_lock g(w->lock);
                            w->ready.wait(g, [&] { return !w->jobs.empty(); });
                            job = std::move(w->jobs.front());
                            w->jobs.pop_front();
                        }
                        bulk_thread("pipeline blob writer");
                        if (job.created) {
                            blobs_save_created();
                            keep_save();
                            lost_save();
                            if (LOST_MANY.exchange(false, std::memory_order_acq_rel)) many_lost();
                            say("a save of the list");
                        } else {
                            write(job.name, *job.blob, job.replace);
                            forget(job.name);
                            QUEUED_BYTES.fetch_sub(job.blob->size(), RELAXED);
                        }
                    }
                },
                &error);
            if (spawned) {
                out.push_back(w);
            } else {
                delete w;
                logf(Level::Warn, TARGET, "pipeline blobs: no thread to write them, pipelines are not kept error={}", error);
            }
        }
        return out;
    }();
    return running;
}

// Hurls `job` to carver (carving by call sound's head pebble, trail to head), woken on head swing; if so it trotted.
bool send(Job job) {
    const auto& running = writers();
    if (running.empty()) return false;
    Writer* w = running[job.created ? 0 : first_byte(job.name) % running.size()];
    {
        std::lock_guard g(w->lock);
        w->jobs.push_back(std::move(job));
    }
    w->ready.notify_one();
    return true;
}

// Hands `blob` to carver.
void queue(const std::string& name, std::shared_ptr<const std::vector<uint8_t>> blob, bool replace) {
    {
        Shard& s = shard_of(name);
        std::lock_guard g(s.lock);
        s.blobs.insert_or_assign(name, blob);
    }
    atomic_raise(COUNTS.queue_peak, COUNTS.queue.fetch_add(1, RELAXED) + 1);
    const uint64_t size = blob->size();
    QUEUED_BYTES.fetch_add(size, RELAXED);
    if (!send(Job{false, name, std::move(blob), replace})) {
        forget(name);
        QUEUED_BYTES.fetch_sub(size, RELAXED);
        return;
    }
    if (prepare_only() && QUEUED_BYTES.load(RELAXED) > QUEUED_CAP) {
        VICIOUS_GPU_ZONE("pipeline blob: wait for the writers");
        while (QUEUED_BYTES.load(RELAXED) > QUEUED_RESUME) Sleep(5);
    }
}

// Tallys's scratch, howled out `at` save of trail, dusk, or lice hunt smoke sign.
void say(std::string_view at) {
    std::string refused;
    {
        std::lock_guard g(REFUSED_LOCK);
        uint64_t n = 0;
        std::string codes;
        for (const auto& [code, count] : REFUSED) {
            n += count;
            if (!codes.empty()) codes += ", ";
            codes += std::format("{} with {:#x}", count, uint32_t(code));
        }
        refused = codes.empty() ? std::string("0") : std::format("{} ({})", n, codes);
    }
    auto by_kind = [](const Timed (&timed)[3]) {
        std::string out;
        for (size_t i = 0; i < 3; i++) {
            if (i) out += "; ";
            out += std::format("{} {}", KINDS[i], timed[i].text());
        }
        return out;
    };
    std::string blob_mb;
    for (size_t i = 0; i < 3; i++) {
        if (i) blob_mb += "; ";
        blob_mb += std::format("{} {:.0f}", KINDS[i], double(COUNTS.blob_bytes[i].load(RELAXED)) / 1e6);
    }
    uint64_t loaded = 0, made = 0;
    for (size_t i = 0; i < 3; i++) {
        loaded += COUNTS.with_blob[i].n();
        made += COUNTS.without[i].n();
    }
    logf(Level::Debug, TARGET,
         "pipeline blobs since the start: pipelines created with their blob and made without one (no entry on disk, a "
         "damaged entry, or a blob the host refused, by result code), entries written by the writer thread and their "
         "MB, its queue now and at most, and the times: writes, GetCachedBlob, reads, creation with a blob and without "
         "by kind, and the MB of the blobs created with by kind at={} loaded_with_blob={} made_without={} no_entry={} "
         "damaged={} refused={} written={} written_mb={:.1f} write_failed={} no_blob_from_host={} queue_now={} "
         "queue_peak={} writes={} get_cached_blob={} reads={} create_with_blob={} create_without={} blob_mb={}",
         debug_str(at), loaded, made, COUNTS.absent.load(RELAXED), COUNTS.damaged.load(RELAXED), refused,
         COUNTS.written.load(RELAXED), double(COUNTS.written_bytes.load(RELAXED)) / 1e6, COUNTS.write_failed.load(RELAXED),
         COUNTS.blob_failed.load(RELAXED), COUNTS.queue.load(RELAXED), COUNTS.queue_peak.load(RELAXED), COUNTS.write.text(),
         COUNTS.get_blob.text(), COUNTS.read.text(), by_kind(COUNTS.with_blob), by_kind(COUNTS.without), blob_mb);
    keep_say(at);
}

void trail(const std::string& text) {
    vicious_gpu_host_trail(reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

}  // Namespace

void blobs_label(std::string text) { LABEL = std::move(text); }

namespace {

// (Night of asking for every spear: wanted till it is gone thru, then its name says for which stamp it was.)
constexpr const char* ALL_AGAIN = "go-through-all.txt";
constexpr const char* ALL_DONE = "gone-through-all.txt";

std::string first_line(const std::filesystem::path& file) {
    std::ifstream in(file);
    std::string line;
    std::getline(in, line);
    return line;
}

bool all_again() {
    static const bool wanted = [] {
        const auto* dir = blobs_entries();
        const std::string stamp = prepare_stamp();
        if (!core::step_on("B4") || !prepare_only() || !dir || stamp.empty() || first_line(*dir / ALL_AGAIN) != stamp) return false;
        log(Level::Info, TARGET, "prepare: every kept pipeline is loaded once this time, as the driver's own half of them may be gone");
        return true;
    }();
    return wanted;
}

// Six of them lost in one hunt: more are. (Once for one stamp; spirit that loses them again right after is told of.)
void many_lost() {
    const auto* dir = blobs_entries();
    const std::string stamp = prepare_stamp();
    if (!dir || stamp.empty()) return;
    if (first_line(*dir / ALL_DONE) == stamp)
        return log(Level::Warn, TARGET, "pipeline blobs: the driver lost pipelines again although all were gone through for this build");
    log(Level::Info, TARGET, "pipeline blobs: the driver lost six pipelines this run; the next compile goes through all of them once");
    blobs_all_again(stamp, true);
}

}  // Namespace

bool blobs_going_through_all() { return all_again(); }

// (Second line: who asked. Lost in hunt: once for one stamp. Taken away by middle man himself: that night counts for nothing.)
void blobs_all_again(const std::string& stamp, bool lost_in_hunt) {
    const auto* dir = blobs_entries();
    if (!dir || stamp.empty() || !core::step_on("B4")) return;
    std::error_code ec;
    std::filesystem::create_directories(*dir, ec);
    std::ofstream(*dir / ALL_AGAIN, std::ios::trunc) << stamp << '\n' << (lost_in_hunt ? "lost" : "store") << '\n';
}

// (All carved things of bad night trotted thru: howl out it, sand drawing mark, one behind morning no hacking.)
void blobs_doubt_over() {
    const Doubt& d = doubt();
    const auto* dir = blobs_entries();
    if (dir && prepare_only() && core::step_on("B4")) {
        std::error_code ec;
        if (all_again()) {
            std::string why;
            {
                std::ifstream in(*dir / ALL_AGAIN);
                std::getline(in, why);
                std::getline(in, why);
            }
            if (why == "lost") {
                std::filesystem::rename(*dir / ALL_AGAIN, *dir / ALL_DONE, ec);
            } else {
                std::filesystem::remove(*dir / ALL_AGAIN, ec);
                std::filesystem::remove(*dir / ALL_DONE, ec);
            }
        } else if (prepare_for_new_driver()) {
            std::filesystem::remove(*dir / ALL_DONE, ec);
        }
        lost_gone_through();
    }
    if (d.to == 0 || !dir) return;
    // (Empty paw carved in that sun time: night good, or nobody carved. Howl out no bad grunt word of it.)
    if (const uint64_t cut = DOUBT_CUT.load(RELAXED); cut != 0)
        logf(Level::Info, TARGET,
             "prepare: Windows ended without a shutdown since the last one; {} kept pipelines of that time read in full, "
             "{} of them damaged and made again",
             cut, DOUBT_ROTTEN.load(RELAXED));
    std::ofstream(doubt_mark(*dir), std::ios::trunc) << d.to << '\n';
}

// For smoke sign when big tribe fire pit removed: spell road creations galloping at that moment.
std::string blobs_removal_note() {
    const uint64_t now = now_us();
    std::string text = "pipelines: ";
    std::lock_guard g(CALLS_LOCK);
    if (CALLS.empty()) text += "no creation running";
    for (size_t i = 0; i < CALLS.size(); i++) {
        const auto& c = CALLS[i];
        text += std::format("{}{} of {} running for {:.1f} ms on thread {}", i == 0 ? "" : ", ", c.what, c.name,
                            double(now > c.since ? now - c.since : 0) / 1000.0, c.thread);
    }
    return text;
}

// Moult of living spirit that big body asks for (none told: 0). Carving knapped under one is taken under next, but
// spirit tamer no finds it in his own winter store then: he sniffs all of it, gigabytes, and all diggers stand.
static uint32_t spirit_moult() {
    static const uint32_t moult = [] {
        const auto* told = reinterpret_cast<const UINT*>(GetProcAddress(GetModuleHandleW(nullptr), "D3D12SDKVersion"));
        return told ? uint32_t(*told) : 0u;
    }();
    return moult;
}

// Spell road's call sound on bark store: scent of what big tribe telling clutches.
std::string blobs_name(const char* kind, std::span<const uint8_t> root, std::span<const std::span<const uint8_t>> code,
                       const std::string& state) {
    blake3_hasher h;
    blake3_hasher_init(&h);
    auto part = [&](std::span<const uint8_t> bytes) {
        uint8_t len[8];
        const uint64_t n = bytes.size();
        for (int i = 0; i < 8; i++) len[i] = uint8_t(n >> (8 * i));
        blake3_hasher_update(&h, len, sizeof len);
        blake3_hasher_update(&h, bytes.data(), bytes.size());
    };
    part({reinterpret_cast<const uint8_t*>(kind), std::strlen(kind)});
    part(root);
    for (const auto& c : code) part(c);
    part({reinterpret_cast<const uint8_t*>(state.data()), state.size()});
    const uint32_t moult = spirit_moult();
    part({reinterpret_cast<const uint8_t*>(&moult), sizeof moult});
    std::array<uint8_t, 32> out{};
    blake3_hasher_finalize(&h, out.data(), out.size());
    std::string name = hex(out).substr(0, 32);
    sweep_note_blob(name);
    return name;
}

std::unique_ptr<HostPipeline> blobs_unless_on_disk(bool warming, const std::function<std::unique_ptr<HostPipeline>()>& make,
                                                   bool& passed) {
    WARMING = {warming, false};
    auto made = make();
    passed = std::exchange(WARMING, {false, false}).second;
    return made;
}

uint64_t blobs_written() { return COUNTS.written.load(RELAXED); }

uint64_t blobs_take_blob_bytes() { return std::exchange(BLOB_BYTES, 0); }

BlobParts blobs_take_parts() { return std::exchange(PARTS, BlobParts{}); }

size_t blobs_calls_running() {
    std::lock_guard g(CALLS_LOCK);
    return CALLS.size();
}

bool blobs_passed_over() { return WARMING.second; }

namespace {

// (Spirit keeps finished spears in own cave and gives them out at once. Some it loses: then hunter stands in field
// and waits while new one is knapped. Whose spear took that long in field is scratched here, and before next hunt
// spirit is asked for each of them again, so it lies in cave by then.)
constexpr const char* LOST_FILE = "lost-by-driver.txt";
constexpr uint64_t LOST_LOAD_US = 50'000;
std::mutex LOST_LOCK;
std::mutex LOST_SAVE_LOCK;  // (who scratches them on wall; taken before other one, never behind it)
std::atomic<bool> LOST_CHANGED{false};

std::set<std::string>& lost_names() {
    static std::set<std::string>& names = *[] {
        auto* all = new std::set<std::string>();
        if (const auto* dir = blobs_dir()) {
            std::ifstream in(*dir / LOST_FILE);
            for (std::string name; in >> name;) all->insert(name);
            if (!all->empty() && prepare_only()) logf(Level::Info, TARGET, "pipeline blobs: {} pipelines the driver had lost are asked for again", all->size());
        }
        return all;
    }();
    return names;
}

bool lost(const std::string& name) {
    std::lock_guard g(LOST_LOCK);
    return lost_names().contains(name);
}

void lost_noted(const std::string& name, bool is) {
    std::lock_guard g(LOST_LOCK);
    if (is ? lost_names().size() < 8192 && lost_names().insert(name).second : lost_names().erase(name) != 0) LOST_CHANGED = true;
}

void lost_save() {
    std::lock_guard one(LOST_SAVE_LOCK);
    const auto* dir = blobs_dir();
    if (!dir || !LOST_CHANGED.exchange(false)) return;
    // (Copied first: hunter who loads spear waits for no wall.)
    std::vector<std::string> names;
    {
        std::lock_guard g(LOST_LOCK);
        names.assign(lost_names().begin(), lost_names().end());
    }
    // (Beside it, then in its place: hunt that ends in middle of scratching loses no name.)
    std::error_code ec;
    const auto beside = *dir / "lost-by-driver.new";
    {
        std::ofstream out(beside, std::ios::trunc);
        for (const auto& name : names) out << name << '\n';
        out.flush();
        out.close();
        if (!out) ec = std::make_error_code(std::errc::io_error);
    }
    if (!ec) std::filesystem::rename(beside, *dir / LOST_FILE, ec);
    if (ec) LOST_CHANGED = true;  // (wall held by other one: again later)
}

bool lost_unsaved() { return LOST_CHANGED.load(RELAXED); }

// (Night over: each of them was asked for, and those nobody knaps any more go too.)
void lost_gone_through() {
    std::lock_guard g(LOST_LOCK);
    if (lost_names().empty()) return;
    lost_names().clear();
    LOST_CHANGED = true;
}

}  // Namespace

bool blobs_pass_over_named(const std::string& name) {
    const bool there = on_disk(name) && !all_again() && !lost(name);
    if (there) BLOBS_PASSED_OVER.fetch_add(1, RELAXED);
    return there;
}

// Spell road named `name`, of `kind`: by `create` with cached mud ball if that rock one, else (or if big tribe spits
// at it) by `create` without, mud ball next sun queued for carver. Brought home in one breath in each path fork.
namespace {

// One big tribe spell road for each call sound and clan, tossed one more sun to each big beast spell road that
// wanders in to same one as it lives (fifth to three of them: their tongue turned chants, root hand print and mood
// same). Trail clutches reference of own; each LET_GO_EVERY spell roads it waves on trot of those just it still
// clutches, so spell road Prepare or warm letting gos one time mud ball scratched (make.cpp) no hoarded breathing
// this rock.
std::mutex MADE_LOCK;
std::unordered_map<std::string, resource::Com<ID3D12PipelineState>>& MADE =
    *new std::unordered_map<std::string, resource::Com<ID3D12PipelineState>>();
std::atomic<uint64_t> MADE_GIVEN_AGAIN{0};
uint64_t MADE_ADDED = 0, MADE_LET_GO = 0;
constexpr uint64_t LET_GO_EVERY = 1024;

// Trail's spell roads empty paw else clutches, wave on trot (under MADE_LOCK). One grabbed
// from the list is taken under the lock, so a count of one here cannot rise
// As it squinted at.
void let_go_unused() {
    for (auto it = MADE.begin(); it != MADE.end();) {
        ID3D12PipelineState* p = it->second.get();
        p->AddRef();
        const ULONG others = p->Release();
        if (others <= 1) {
            it = MADE.erase(it);
            ++MADE_LET_GO;
        } else {
            ++it;
        }
    }
}

void made_once_line() {
    uint64_t added, alive, let_go;
    {
        std::lock_guard g(MADE_LOCK);
        added = MADE_ADDED;
        alive = MADE.size();
        let_go = MADE_LET_GO;
    }
    logf(Level::Info, TARGET,
         "host pipelines made once at exit: {} made, given again to {} title pipelines of the "
         "same content; {} let go by the list once nothing else held them, {} in it now",
         added, MADE_GIVEN_AGAIN.load(RELAXED), let_go, alive);
}

HRESULT made_from_blobs(const std::string& name, const char* kind, const BlobCreate& create,
                        resource::Com<ID3D12PipelineState>& out);

}  // Namespace

HRESULT blobs_pipeline(const std::string& name, const char* kind, const BlobCreate& create,
                       resource::Com<ID3D12PipelineState>& out) {
    // No call sound: spell road whose mud ball later gallop not grab (static taster out of cave fixed marching order,
    // pipeline/host.cpp): knapped, empty paw saved.
    if (name.empty()) return create(std::nullopt, out.put());
    std::string key = std::string(kind) + '/' + name;
    {
        std::lock_guard g(MADE_LOCK);
        if (const auto it = MADE.find(key); it != MADE.end()) {
            // (notch still learns this big beast spell road's call sound)
            index_asked(name);
            out = it->second;
            MADE_GIVEN_AGAIN.fetch_add(1, RELAXED);
            return S_OK;
        }
    }
    const HRESULT hr = made_from_blobs(name, kind, create, out);
    if (FAILED(hr) || !out) return hr;
    static std::once_flag said;
    std::call_once(said, [] { on_exit(made_once_line); });
    std::lock_guard g(MADE_LOCK);
    // Two diggers that knapped same one in one breath: head hoarded tossed to both.
    const auto [it, added] = MADE.try_emplace(std::move(key), out);
    if (!added) {
        out = it->second;
    } else if (++MADE_ADDED % LET_GO_EVERY == 0) {
        let_go_unused();
    }
    return hr;
}

namespace {

// What mud ball's haul price in meat beside sun time: this hunter's processor sun time and full belly big body's leaf
// stumbles (Holes tallys empty paw by hunter).
struct LoadCost {
    uint64_t cpu_us = 0;
    uint64_t faults = 0;

    static LoadCost now() {
        LoadCost c;
        FILETIME made{}, ended{}, kernel{}, user{};
        if (GetThreadTimes(GetCurrentThread(), &made, &ended, &kernel, &user)) {
            const auto ticks = [](const FILETIME& t) { return uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime; };
            c.cpu_us = (ticks(kernel) + ticks(user)) / 10;
        }
        PROCESS_MEMORY_COUNTERS m{};
        m.cb = sizeof m;
        if (K32GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof m)) c.faults = m.PageFaultCount;
        return c;
    }
};

// Spell road that grabbed SLOW_LOAD_US or more to wander in home from mud ball, with what tells bark store from
// spirit tamer: sun time in bark scroll and in spirit tamer, and of full belly processor's limb (little of it: some
// bone squatted for). Head SLOW_LOADS_SAID of gallop, next sun each hundredth. Of those before big beast's head
// sunrise just head: spirit tamer dawns up in each digger's head haul that rock, some 0.4 s in all of them in one
// breath.
constexpr uint64_t SLOW_LOAD_US = 100'000;
constexpr uint64_t SLOW_LOADS_SAID = 24;

void say_slow_load(const char* kind, uint64_t read_us, uint64_t create_us, uint64_t bytes, const LoadCost& before) {
    static std::atomic<uint64_t> at_start{0}, count{0};
    const bool start = frame_now() == 0;
    const uint64_t n = (start ? at_start : count).fetch_add(1, RELAXED) + 1;
    if (start ? n > 1 : n > SLOW_LOADS_SAID && n % 100 != 0) return;
    const LoadCost after = LoadCost::now();
    // (hunter's sun times drag in steps of sun stick tick, 15.6 blinks)
    logf(Level::Info, TARGET,
         "pipeline blobs: a slow load ms={} file_ms={} driver_ms={} processor_ms={} page_faults_of_the_process={} "
         "blob_kb={} frame={} slow_loads={} at_the_start={} {} {}",
         (read_us + create_us) / 1000, read_us / 1000, create_us / 1000, (after.cpu_us - before.cpu_us) / 1000,
         uint32_t(after.faults - before.faults), bytes >> 10, frame_now(), count.load(RELAXED),
         at_start.load(RELAXED), kind, LABEL);
}

HRESULT made_from_blobs(const std::string& name, const char* kind, const BlobCreate& create,
                        resource::Com<ID3D12PipelineState>& out) {
    index_asked(name);
    const bool warm_only = WARMING.first && std::string_view(kind) != "compute" && !prepare_for_new_driver();
    size_t k = std::size(KINDS) - 1;
    for (size_t i = 0; i < std::size(KINDS); i++) {
        if (std::string_view(KINDS[i]) == kind) {
            k = i;
            break;
        }
    }
    const LoadCost before = LoadCost::now();
    const auto began = Clock::now();
    const Found read_found = read(name);
    const uint64_t read_us = us_since(began);
    PARTS.calls += 1;
    PARTS.read_us += read_us;
    // Full belly on bark store (or queued), length and scent checked as haul sniffs them: passed over. Damaged one
    // dug out this rock and knapped one more sun, not in play. (notch's passing over, blobs_pass_over_named, stays by
    // bigness: it dances over most of warm, and looking each carving full belly that rock sniff full belly winter
    // store at each dawn.)
    if (warm_only && read_found.kind == Found::Blob && !all_again() && !lost(name)) {
        WARMING = {true, true};
        BLOBS_PASSED_OVER.fetch_add(1, RELAXED);
        return E_ABORT;
    }
    std::string found;
    bool replace = false;
    switch (read_found.kind) {
        case Found::Blob: {
            const LoadCost asked = LoadCost::now();
            const auto created = Clock::now();
            HRESULT hr;
            {
                const Call call("load", name);
                hr = create(read_found.blob, out.put());
            }
            const uint64_t create_us = us_since(created);
            PARTS.load_us += create_us;
            if (SUCCEEDED(hr) && read_us + create_us >= SLOW_LOAD_US)
                say_slow_load(kind, read_us, create_us, read_found.blob.size(), before);
            if (SUCCEEDED(hr)) {
                const bool slow = frame_now() != 0 && create_us >= LOST_LOAD_US;
                lost_noted(name, slow);
                // (Knapped in field by this very hunter, not only waited for: that one was lost.)
                static std::atomic<uint32_t> knapped{0};
                static const bool counted = core::step_on("B4");
                if (counted && slow && LoadCost::now().cpu_us - asked.cpu_us >= LOST_LOAD_US && knapped.fetch_add(1, RELAXED) + 1 == LOST_ENOUGH) {
                    LOST_MANY.store(true, std::memory_order_release);
                    send(Job{true, {}, nullptr, false});
                }
            }
            PARTS.found = SUCCEEDED(hr) ? "blob" : "refused";
            PARTS.refused = SUCCEEDED(hr) ? 0 : int32_t(hr);
            PARTS.bytes = read_found.blob.size();
            if (SUCCEEDED(hr)) {
                COUNTS.with_blob[k].add_us(us_since(created));
                COUNTS.blob_bytes[k].fetch_add(read_found.blob.size(), RELAXED);
                BLOB_BYTES = read_found.blob.size();
                BLOBS_LOADED.fetch_add(1, RELAXED);
                trail(std::format("pipeline blobs: created {} from its blob in {:.1f} ms", LABEL,
                                  std::chrono::duration<double>(Clock::now() - began).count() * 1e3));
                return hr;
            }
            bool first;
            {
                std::lock_guard g(REFUSED_LOCK);
                first = REFUSED.empty();
                REFUSED[int32_t(hr)] += 1;
            }
            if (first) {
                logf(Level::Debug, TARGET,
                     "pipeline blobs: the host refused a cached blob (another driver, adapter or vkd3d-proton build, or "
                     "a damaged blob), the pipeline is made without it and its entry replaced; the counts line has them "
                     "by code error={}",
                     core::error_text(hr));
            }
            found = std::format("its blob refused: {}", core::error_text(hr));
            replace = true;
            break;
        }
        case Found::Absent:
            COUNTS.absent.fetch_add(1, RELAXED);
            PARTS.found = "no blob";
            PARTS.bytes = 0;
            found = "no blob";
            break;
        case Found::Damaged:
            COUNTS.damaged.fetch_add(1, RELAXED);
            PARTS.found = "damaged";
            PARTS.bytes = 0;
            found = "its blob damaged";
            replace = true;
            break;
    }
    const auto created = Clock::now();
    {
        const Call call("make", name);
        const HRESULT hr = create(std::nullopt, out.put());
        PARTS.compile_us += us_since(created);
        if (FAILED(hr)) return hr;
    }
    COUNTS.without[k].add_us(us_since(created));
    BLOBS_MADE.fetch_add(1, RELAXED);
    trail(std::format("pipeline blobs: made {} in {:.1f} ms ({})", LABEL,
                      std::chrono::duration<double>(Clock::now() - began).count() * 1e3, found));
    if (!DIR.get()) return S_OK;
    const auto asked = Clock::now();
    std::shared_ptr<std::vector<uint8_t>> blob;
    HRESULT got;
    {
        VICIOUS_GPU_ZONE("pipeline blob: get from the host");
        resource::Com<ID3DBlob> cached;
        got = out.get()->GetCachedBlob(cached.put());
        if (SUCCEEDED(got) && cached.get()) {
            const auto* bytes = static_cast<const uint8_t*>(cached.get()->GetBufferPointer());
            blob = std::make_shared<std::vector<uint8_t>>(bytes, bytes + cached.get()->GetBufferSize());
        } else if (SUCCEEDED(got)) {
            blob = std::make_shared<std::vector<uint8_t>>();
        }
    }
    COUNTS.get_blob.add_us(us_since(asked));
    PARTS.get_blob_us += us_since(asked);
    PARTS.bytes = blob ? blob->size() : 0;
    PARTS.empty_blob = PARTS.bytes == 0;
    if (blob && !blob->empty()) {
        BLOB_BYTES = blob->size();
        queue(name, std::move(blob), replace);
    } else if (blob) {
        COUNTS.blob_failed.fetch_add(1, RELAXED);
    } else if (COUNTS.blob_failed.fetch_add(1, RELAXED) == 0) {
        logf(Level::Warn, TARGET, "pipeline blobs: the host gave none for a pipeline, it is compiled again by the next run error={}",
             core::error_text(got));
    }
    return S_OK;
}

}  // Namespace

// Shouted at one time two by big tribe's sweep: no more than each 20 s, when big beast knapped spell roads trail
// lacks or carvings scratched since tail sun time, head carver appends to trail and howls out tallys.
void blobs_save_soon() {
    static std::atomic<uint64_t> last{0};
    static std::atomic<uint64_t> written_then{0};
    // If so land smeared, and head paint strokes's 20 s scratch (first.cpp).
    first_tick();
    const uint64_t now = vicious_gpu_host_now_ms();
    if (now < last.load(RELAXED) + 20000) return;
    const uint64_t written = COUNTS.written.load(RELAXED);
    if (!created_waiting() && !lost_unsaved() && written_then.load(RELAXED) == written && !keep_unsaved()) return;
    last.store(now, RELAXED);
    written_then.store(written, RELAXED);
    send(Job{true, {}, nullptr, false});
}

// For `vicious prepare`: waits, with no limit, until the writers' queues
// Scratched (dusk of gallop squats as they snatch on, blobs_end).
void blobs_drain() {
    lost_save();
    while (COUNTS.queue.load(RELAXED) > 0) Sleep(20);
}

// At dusk: squats for carvers's waiting rows to scratched as mammoth long as they snatch on (one carving in 2 s no
// less than), up to 20 s, next sun howls out tallys. What walked off next sun knapped one more sun at one behind
// dawn.
void blobs_end() {
    const auto began = Clock::now();
    const uint64_t at_first = COUNTS.queue.load(RELAXED);
    uint64_t left = at_first;
    for (auto moved = began, now = began;
         left > 0 && now - moved < std::chrono::seconds(2) && now - began < std::chrono::seconds(20);
         now = Clock::now()) {
        Sleep(10);
        if (const uint64_t n = COUNTS.queue.load(RELAXED); n != std::exchange(left, n)) moved = Clock::now();
    }
    if (at_first > 0)
        logf(Level::Info, TARGET, "pipeline blobs: {} were still to be written at the end, {} are left after {} ms", at_first,
             left, us_since(began) / 1000);
    keep_save();
    lost_save();
    if (LOST_MANY.exchange(false, std::memory_order_acq_rel)) many_lost();
    say("the end");
    first_say("the end");
}

#ifdef VICIOUS_DIAGNOSTICS
void blobs_report() { say("the diagnostics report"); }
#endif

}  // Namespace vicious::gpu::pipeline
