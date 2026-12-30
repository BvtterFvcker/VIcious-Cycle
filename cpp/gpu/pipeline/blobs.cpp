// Compiled host pipelines kept on disk, one cached blob each.
//
// Each host pipeline's own cache, GetCachedBlob, is kept in a file of its
// own, named by a hash of all that its host description holds (blobs_name:
// kind, root signature, the translated shaders' code, which changes when a
// translation does, and the graphics state), and handed back at creation as
// D3D12_CACHED_PIPELINE_STATE. A pipeline is written once, when it is made,
// and nothing written is written again.
//
// The host's pipeline library, which this replaced, is written whole at
// every save: 5.35 GB with the pipelines of earlier translations in it, over
// 79 s under Proton, and a run that ended before a save did lost all it had
// compiled (two runs compiled the same 2,500 one after the other).
//
// - An entry is blobs/<first two hex digits>/<the rest> beside the library's
//   file: a header of ours (a tag, the blob's length and a hash of it), then
//   the host's blob. A file that is short, of another tag or whose hash does
//   not match is counted as damaged and taken as absent.
// - Entries are written once, by writer threads below normal priority, to a
//   temporary name and renamed when complete: a file under an entry's name
//   is always whole. The one lock shared with creation is the shard of the
//   map of blobs still queued that holds the entry's name, held for a
//   lookup, an insert or a removal and never over a disk call. What the
//   queues hold when the process is killed is lost and compiled again by
//   the next run.
// - Four writer threads, each taking the entries of its share of the 256
//   folders (an entry's name picks its writer, so one name never has two
//   writers), and the queued map split in 256 shards by the same first byte. A
//   Prepare that compiles the whole set hands the writers some 100,000 entries
//   (17 GB).
// - The host refuses a blob of another adapter, driver or vkd3d-proton build
//   (D3D12_ERROR_ADAPTER_NOT_FOUND, D3D12_ERROR_DRIVER_VERSION_MISMATCH, also
//   for a blob it finds damaged) or of another description (E_INVALIDARG):
//   vkd3d-proton's d3d12_cached_pipeline_state_validate. The pipeline is then
//   created without it, the code counted, and the entry replaced. Under
//   vkd3d-proton each such host has a folder of its own (vkd3d_host), so
//   only a blob it finds damaged is refused there.
// - Under vkd3d-proton a pipeline made without a library has a
//   VkPipelineCache of its own, and its blob holds that cache's data and the
//   pipeline's SPIR-V, while vkd3d-proton keeps no cache of its own
//   (blobs_prepare_host); with its own cache a blob holds no driver data.
// - The list of the title's creations (created.cpp) is appended to by the
//   first writer (at most every 20 s, from the sweep), and at the end.
#include "gpu/pipeline/shared.h"

#include <psapi.h>

#include <condition_variable>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <unordered_map>

#include "bridge/gpumirror.h"
#include "bridge/gpu.h"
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

// The cache's folder for pipelines: the entries in blobs/ under it, the
// lists of the title's creations (created.cpp) beside them.
OnceCell<std::filesystem::path> DIR;

}  // namespace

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
    // (one byte more than it holds, so that the read that meets its end has room)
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

// Under vkd3d-proton, what it takes a cached blob by, as 16 hex digits: a
// hash of the blob header's version, vendor and device, its build, its
// shader interface key and the driver's cache UUID (struct
// vkd3d_pipeline_blob, d3d12_cached_pipeline_state_validate: a blob that
// differs in one of them is refused), read from the blob of a pipeline of
// our own (indirect's own pipeline). None on Windows, where a blob's layout
// is the driver's own, and if that pipeline or its blob is not to be had.
//
// The entries of each such host are in a folder of their own, so a run of
// one neither is refused the other's nor writes its own over them: the
// interface key differs by VKD3D_CONFIG (fault, descriptor_qa_checks) and by
// the extensions left to vkd3d-proton (VKD3D_DISABLE_EXTENSIONS), the UUID
// by driver version. In one folder, 818 compute pipelines of one run were
// refused the blobs an earlier run of another interface key had written
// under their names, and compiled for 5 s each at the load.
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
            // contents (4), then build, interface key and UUID (32).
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
        // FNV-1a, 64 bits.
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

}  // namespace

void blobs_use_pipeline_cache(std::filesystem::path dir) { DIR.set(std::move(dir)); }

const std::filesystem::path* blobs_dir() { return DIR.get(); }

// The entries' folder: one of its own with the GPU capture library in the
// process, which the host takes no other run's pipelines with (pix), and
// under vkd3d-proton one for each host the blobs are made for (vkd3d_host).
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

// Appends the title's creations the list on disk lacks (created_save), and
// says so.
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

// The option of vkd3d-proton's VKD3D_CONFIG that has it keep compiled
// pipelines in the application's library.
constexpr std::string_view APP_CACHE = "pipeline_library_app_cache";

}  // namespace

// Called before the host device is made: under Wine (vkd3d-proton), with
// pipelines kept on disk, asks vkd3d-proton to keep no cache of its own, so
// that a pipeline's cached blob holds what it is made from.
//
// vkd3d-proton keeps a shader cache of its own (vkd3d-proton.cache in the
// working folder) and then gives the application a library of names only: it
// enforces global_pipeline_cache (device_workarounds.c, "shader_cache is
// used, global_pipeline_cache is enforced"), with which
// CreatePipelineLibrary stores neither the SPIR-V nor the driver's compiled
// pipeline (d3d12_device_CreatePipelineLibrary). Its own cache on an NVIDIA
// card holds shader module identifiers only (2,407 entries of 200 bytes in
// one), which answer only while the driver's cache still has the pipeline;
// else the DXIL is converted and compiled again. Measured offline under
// Proton on the RTX 5090 with the driver's cache off, 11 compute pipelines,
// made by one process and loaded by the next: as before, a library of 1,816
// bytes and every load as slow as a compile (1.7-2.6 s for the 300 KB
// programs); with this option, 4.2 MB and each load 1-23 ms. A pipeline made
// without a library then has a VkPipelineCache of its own, and its cached
// blob holds that cache's data and the pipeline's SPIR-V
// (vkd3d_serialize_pipeline_state). vkd3d-proton reads VKD3D_CONFIG once,
// when the first device is made, from this process's environment.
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

// The pipeline creations running now: thread, what (load, make), the
// pipeline, and since when (now_us).
struct Running {
    uint32_t thread;
    const char* what;
    std::string name;
    uint64_t since;
};

std::mutex CALLS_LOCK;
std::vector<Running> CALLS;

// The pipeline this thread is making (its shaders), for CALLS.
thread_local std::string LABEL;

#ifdef VICIOUS_TRACY
const vicious_tracy_location_t LOAD_AT{"pipeline: load", "call", __FILE__, __LINE__, 0};
const vicious_tracy_location_t CREATE_AT{"pipeline: create", "call", __FILE__, __LINE__, 0};
#endif

// A creation of this thread, listed in CALLS until it ends.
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

// An entry's header: TAG, the blob's length (u64, little-endian) and the
// first 16 bytes of its blake3 hash; the blob follows.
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

// The entry's file for the pipeline named `name` (blobs_name, 32 hex digits).
std::filesystem::path path_of(const std::filesystem::path& dir, const std::string& name) {
    const size_t split = std::min<size_t>(name.size(), 2);
    return dir / name.substr(0, split) / name.substr(split);
}

// This thread makes a pipeline only for its blob (blobs_unless_on_disk),
// and whether blobs_pipeline passed one over because it had one.
thread_local std::pair<bool, bool> WARMING{false, false};

// The bytes of the blob of the last pipeline blobs_pipeline created on this
// thread (loaded with, or got after making).
thread_local uint64_t BLOB_BYTES = 0;

// What blobs_pipeline did on this thread since the last blobs_take_parts.
thread_local BlobParts PARTS;

// A time measured many times: how many, the total and the longest, in
// microseconds.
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

// The kinds of pipeline blobs_pipeline is given.
constexpr const char* KINDS[3] = {"compute", "graphics", "mesh"};

struct Counts {
    // Pipelines whose entry was not on disk, was damaged, or was refused by
    // the host (and created without it).
    std::atomic<uint64_t> absent{0};
    std::atomic<uint64_t> damaged{0};
    // Entries written, and their bytes (header included); writes that
    // failed; GetCachedBlob calls that failed.
    std::atomic<uint64_t> written{0};
    std::atomic<uint64_t> written_bytes{0};
    std::atomic<uint64_t> write_failed{0};
    std::atomic<uint64_t> blob_failed{0};
    // Entries in the writers' queues now, and the most at once.
    std::atomic<uint64_t> queue{0};
    std::atomic<uint64_t> queue_peak{0};
    Timed write, get_blob, read;
    // Creation by kind (KINDS): with a blob (accepted), and without.
    Timed with_blob[3], without[3];
    // The bytes of the blobs pipelines were created with, by kind: what a
    // pipeline kept alive holds on the host's side is about its blob.
    std::atomic<uint64_t> blob_bytes[3]{};
};

Counts COUNTS;

// Blobs the host refused at creation, by result code.
std::mutex REFUSED_LOCK;
std::map<int32_t, uint64_t> REFUSED;

constexpr size_t SHARDS = 256;
constexpr size_t WRITERS = 4;

// The first byte of an entry's name (its folder): the shard and the writer
// it goes to.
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

// Blobs handed to the writers and not on disk yet, by name: a second
// pipeline of the same name meanwhile is given this one. In SHARDS shards by
// the name's first byte.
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
    uint64_t from = 0, to = 0;  // (100 ns; to 0: slept well, or cut open already)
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

// Whether the entry named `name` is queued for a writer or on disk at its
// full header's length (a damaged one is found when it is read).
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

// What read found for a pipeline: the host's blob, no entry, or an entry
// that is short, of another tag or whose hash does not match.
struct Found {
    enum Kind { Blob, Absent, Damaged } kind = Absent;
    std::shared_ptr<const std::vector<uint8_t>> holder;
    std::span<const uint8_t> blob;
};

// The entry named `name`: still in a writer's queue, or on disk.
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
        // (No blob bytes: damaged.)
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

// What a writer is given: an entry, written unless one is there already, or
// over it (`replace`: the one there was refused or damaged); or the list of
// the title's creations, and the counts' line after it.
// Bytes of blobs queued and not yet written. In a Prepare a maker waits past QUEUED_CAP until the
// writers bring it under QUEUED_RESUME: 24 makers outrun four writers, and every queued blob is
// held in memory until written.
std::atomic<uint64_t> QUEUED_BYTES{0};
constexpr uint64_t QUEUED_CAP = 1ull << 30;
constexpr uint64_t QUEUED_RESUME = 512ull << 20;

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

// The entry named `name` is no longer in the queue.
void forget(const std::string& name) {
    {
        Shard& s = shard_of(name);
        std::lock_guard g(s.lock);
        s.blobs.erase(name);
    }
    COUNTS.queue.fetch_sub(1, RELAXED);
}

// Writes the entry named `name` (a writer's thread): to a temporary name
// beside it, renamed over it when whole.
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

// The writers running (started on first use); empty if none could be.
const std::vector<Writer*>& writers() {
    static const std::vector<Writer*> running = [] {
        std::vector<Writer*> out;
        for (size_t i = 0; i < WRITERS; i++) {
            auto* w = new Writer;  // (for the run)
            std::string error;
            const bool spawned = spawn_fn(
                std::format("vicious-pipeline-blobs-{}", i),
                [w, i] {
                    // Below the title's threads and ours that it waits for.
                    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                    full_speed_thread();
                    // Off a hybrid host's fast cores (bulk, make.cpp), from
                    // its first job after the start.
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

// Sends `job` to its writer (an entry by its name's first byte, the list to
// the first), started on first use; whether it went.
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

// Hands `blob` to its writer.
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

// The counts' line, said `at` a save of the list, the end, or the
// diagnostics report.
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

}  // namespace

void blobs_label(std::string text) { LABEL = std::move(text); }

// (All carved things of the bad night are gone through: say it, scratch the mark, next morning no cutting.)
void blobs_doubt_over() {
    const Doubt& d = doubt();
    const auto* dir = blobs_entries();
    if (d.to == 0 || !dir) return;
    // (Nothing carved in that time: night was good, or nobody carved. Say no bad word of it.)
    if (const uint64_t cut = DOUBT_CUT.load(RELAXED); cut != 0)
        logf(Level::Info, TARGET,
             "prepare: Windows ended without a shutdown since the last one; {} kept pipelines of that time read in full, "
             "{} of them damaged and made again",
             cut, DOUBT_ROTTEN.load(RELAXED));
    std::ofstream(doubt_mark(*dir), std::ios::trunc) << d.to << '\n';
}

// For the report when the host device is removed: the pipeline creations
// running at that moment.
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

// A pipeline's name on disk: the hash of what its host description holds.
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

uint64_t blobs_take_blob_bytes() { return std::exchange(BLOB_BYTES, 0); }

BlobParts blobs_take_parts() { return std::exchange(PARTS, BlobParts{}); }

size_t blobs_calls_running() {
    std::lock_guard g(CALLS_LOCK);
    return CALLS.size();
}

bool blobs_passed_over() { return WARMING.second; }

bool blobs_pass_over_named(const std::string& name) {
    const bool there = on_disk(name);
    if (there) BLOBS_PASSED_OVER.fetch_add(1, RELAXED);
    return there;
}

// The pipeline named `name`, of `kind`: by `create` with its cached blob if
// there is one, else (or if the host refuses it) by `create` without, its
// blob then queued for a writer. Returned at once in every case.
namespace {

// One
// host pipeline for each name and kind, given again to every title pipeline that
// comes to the same one while it lives (a fifth to a third of them: their
// translated programs, root signature and state are the same). The list holds a
// reference of its own; every LET_GO_EVERY pipelines it lets go of those only it
// still holds, so a pipeline Prepare or the warm releases once its blob is
// written (make.cpp) is not kept alive here.
std::mutex MADE_LOCK;
std::unordered_map<std::string, resource::Com<ID3D12PipelineState>>& MADE =
    *new std::unordered_map<std::string, resource::Com<ID3D12PipelineState>>();
std::atomic<uint64_t> MADE_GIVEN_AGAIN{0};
uint64_t MADE_ADDED = 0, MADE_LET_GO = 0;
constexpr uint64_t LET_GO_EVERY = 1024;

// The list's pipelines nothing else holds, let go (under MADE_LOCK). One taken
// from the list is taken under the lock, so a count of one here cannot rise
// while it is looked at.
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

}  // namespace

HRESULT blobs_pipeline(const std::string& name, const char* kind, const BlobCreate& create,
                       resource::Com<ID3D12PipelineState>& out) {
    // No name: a pipeline whose blob a later run could not take (a static
    // sampler outside the fixed order, pipeline/host.cpp): made, none saved.
    if (name.empty()) return create(std::nullopt, out.put());
    std::string key = std::string(kind) + '/' + name;
    {
        std::lock_guard g(MADE_LOCK);
        if (const auto it = MADE.find(key); it != MADE.end()) {
            // (the index still learns this title pipeline's name)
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
    // Two workers that made the same one at once: the first kept is given to both.
    const auto [it, added] = MADE.try_emplace(std::move(key), out);
    if (!added) {
        out = it->second;
    } else if (++MADE_ADDED % LET_GO_EVERY == 0) {
        let_go_unused();
    }
    return hr;
}

namespace {

// What a blob's load cost beside its time: this thread's processor time and
// the whole process' page faults (Windows counts none by thread).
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

// A pipeline that took SLOW_LOAD_US or more to come back from its blob, with
// what tells the disk from the driver: the time in the file and in the
// driver, and of the whole the processor's part (little of it: something was
// waited for). The first SLOW_LOADS_SAID of a run, then every hundredth. Of
// those before the title's first frame only the first: the driver starts up in
// each worker's first load there, some 0.4 s in all of them at once.
constexpr uint64_t SLOW_LOAD_US = 100'000;
constexpr uint64_t SLOW_LOADS_SAID = 24;

void say_slow_load(const char* kind, uint64_t read_us, uint64_t create_us, uint64_t bytes, const LoadCost& before) {
    static std::atomic<uint64_t> at_start{0}, count{0};
    const bool start = frame_now() == 0;
    const uint64_t n = (start ? at_start : count).fetch_add(1, RELAXED) + 1;
    if (start ? n > 1 : n > SLOW_LOADS_SAID && n % 100 != 0) return;
    const LoadCost after = LoadCost::now();
    // (a thread's times move in steps of a clock tick, 15.6 ms)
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
    // Whole on disk (or queued), its length and hash checked as a load checks
    // them: passed over. A damaged one is found here and made again, not in
    // play. (The index's passing over, blobs_pass_over_named, stays by size:
    // it passes over most of the warm, and reading every entry whole there
    // would read the whole cache at every start.)
    if (warm_only && read_found.kind == Found::Blob) {
        WARMING = {true, true};
        BLOBS_PASSED_OVER.fetch_add(1, RELAXED);
        return E_ABORT;
    }
    std::string found;
    bool replace = false;
    switch (read_found.kind) {
        case Found::Blob: {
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

}  // namespace

// Called once a second by the host's sweep: at most every 20 s, when the
// title created pipelines the list lacks or entries were written since the
// last time, the first writer appends to the list and says the counts.
void blobs_save_soon() {
    static std::atomic<uint64_t> last{0};
    static std::atomic<uint64_t> written_then{0};
    // Whether the world is drawn, and the first draws' 20 s line (first.cpp).
    first_tick();
    const uint64_t now = vicious_gpu_host_now_ms();
    if (now < last.load(RELAXED) + 20000) return;
    const uint64_t written = COUNTS.written.load(RELAXED);
    if (!created_waiting() && written_then.load(RELAXED) == written && !keep_unsaved()) return;
    last.store(now, RELAXED);
    written_then.store(written, RELAXED);
    send(Job{true, {}, nullptr, false});
}

// For `vicious prepare`: waits, with no limit, until the writers' queues
// are written (the end of a run waits while they get on, blobs_end).
void blobs_drain() {
    while (COUNTS.queue.load(RELAXED) > 0) Sleep(20);
}

// At the end: waits for the writers' queues to be written as long as they get
// on (one entry in 2 s at least), up to 20 s, then says the counts. What is
// left then is made again at the next start.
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
    say("the end");
    first_say("the end");
}

#ifdef VICIOUS_DIAGNOSTICS
void blobs_report() { say("the diagnostics report"); }
#endif

}  // namespace vicious::gpu::pipeline
