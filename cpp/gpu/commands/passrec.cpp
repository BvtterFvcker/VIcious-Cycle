// Diagnostics: the pass recorder. For chosen programs (VICIOUS_RECORD),
// everything an execution reads and writes, on the card: its textures
// copied before and after it, its tables' constants as the title had them at
// the bind and at the submission and as the card reads them, and where it
// stands among the run's submissions. The title's clears are lines among
// them (clear).
//
// Two ways to keep it:
// - The ring: the copies go into one buffer on the card, the records of the
//   last RING_FRAMES frames are kept, and nothing is read back until a
//   trigger fires (a flash in the presented picture,
//   VICIOUS_RECORD_FLASH=1). Then the ring is read back and saved as
//   record-<frame>-<n>/.
// - The toggle (F8): every frame's copies go straight into read-back
//   buffers of a pool, and a writer thread saves each once the card has run
//   its list, into record-toggle-<first frame>/.
//
// A copy goes into a buffer with the texture's placed footprint (the bytes
// a texture of the same format holds, row by row), as PRB1 files hold them.
// The toggle's copies are not files of their own: a read-back chunk is one
// file and a frame's constants are one, and packs.txt says where each name
// lies in them (write_chunks). Nothing here changes a texture's layout for
// the title: a copy takes its texture from the layout the list's last use of
// it needs to the copy source layout and back (barriers_read_first).
#include <windows.h>
#include <d3d12.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "bridge/gpuhost.h"
#include "bridge/gpu.h"
#include "bridge/gpudescriptor.h"
#include "bridge/gpulist.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpurender.h"
#include "gpu/commands/barriers.h"
#include "gpu/commands/commands.h"
#include "gpu/common.h"
#include "gpu/mirror/shadow.h"
#include "gpu/resource/resource.h"

#ifdef VICIOUS_DIAGNOSTICS

namespace vicious::gpu::commands {

namespace {

namespace fs = std::filesystem;
using resource::HostRef;
using resource::HostTexture;

constexpr std::string_view TARGET = "vicious_gpu::passrec";
constexpr auto RELAXED = std::memory_order_relaxed;

// Placed footprints start on 512 bytes.
constexpr uint64_t ALIGN = 512;
// The read-back buffer a save of the ring goes through.
constexpr uint64_t STAGING = 64ull << 20;
// Frames after which a list's watched executions that were never
// submitted, and a toggle chunk's copies whose lists were never submitted,
// are given up.
constexpr uint64_t GIVE_UP = 120;
// Frames the ring keeps, sized to the flash detector's 4 slots (SLOTS): a
// flash in frame b is found once frame b+1's rows are read, up to 3
// presents later, so at that present the ring must still hold b-1 to b+4.
constexpr size_t RING_FRAMES = 8;
// The most bytes of one constant range kept.
constexpr uint32_t CONST_MAX = 4096;
// Saves of the ring at most, and the frames between two.
constexpr uint32_t MOST_SAVES = 6;
constexpr uint64_t REARM = 120;
// The flash detector: rows and columns of blocks sampled in the presented
// picture (rows a multiple of 4), the jump from both neighbours that is a
// flash where the neighbours agree within AGREE, and the blocks that must
// show it.
constexpr uint32_t FLASH_ROWS = 36;
constexpr uint32_t FLASH_COLUMNS = 32;
constexpr float JUMP = 0.06f;
constexpr float AGREE = 0.02f;
constexpr uint32_t FLASH_BLOCKS = 1;
// The crop applies to textures of this many texels or more a side.
constexpr uint32_t CROP_MIN = 64;
// hostmem::Pool::Diagnostics.
constexpr size_t POOL_DIAGNOSTICS = 11;
// D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL.
constexpr uint32_t DEPTH_STENCIL = 0x2;
// A descriptor view's kinds (descriptor's).
constexpr uint32_t KIND_CONSTANT = 1, KIND_SHADER = 2, KIND_UNORDERED = 3;

uint64_t up_to(uint64_t x, uint64_t a) { return (x + a - 1) / a * a; }

uint64_t frames_presented() { return vicious_gpu_queue_frames.load(std::memory_order_relaxed); }
uint64_t host_started() { return vicious_gpu_started(); }
uint64_t host_finished() { return vicious_gpu_finished(); }

std::string shown(const fs::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

// A buffer of ours (one reference).
class Buf {
public:
    Buf() = default;
    explicit Buf(ID3D12Resource* adopt) : p_(adopt) {}
    Buf(const Buf& o) : p_(o.p_) {
        if (p_) p_->AddRef();
    }
    Buf(Buf&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    Buf& operator=(Buf o) noexcept {
        std::swap(p_, o.p_);
        return *this;
    }
    ~Buf() {
        if (p_) p_->Release();
    }
    ID3D12Resource* get() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }

private:
    ID3D12Resource* p_ = nullptr;
};

// ----------------------------------------------------------------------------
// Switches

struct Watch {
    // 8 or 16 lowercase hex digits: the program hash's first digits.
    std::string prefix;
    // Textures too (no `:c` suffix).
    bool textures;
};

struct Config {
    std::vector<Watch> watch;
    // Executions of a watched program recorded in full per frame.
    uint32_t first;
    // Texture copies and constant ranges a frame.
    uint32_t copies;
    uint32_t consts;
    uint64_t ring;
    bool flash;
    // x, y, w, h in fractions of each texture.
    std::optional<std::array<float, 4>> crop;
    // Depth textures are copied too.
    bool depth;
    uint64_t pool;
    uint64_t chunk;
    uint64_t backlog;
    uint64_t session_cap;
};

bool space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

std::string_view trim(std::string_view s) {
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

std::vector<std::string_view> split(std::string_view s, char by) {
    std::vector<std::string_view> out;
    size_t at = 0;
    for (;;) {
        const size_t next = s.find(by, at);
        out.push_back(s.substr(at, next == std::string_view::npos ? std::string_view::npos : next - at));
        if (next == std::string_view::npos) break;
        at = next + 1;
    }
    return out;
}

template <typename T>
std::optional<T> parsed(std::string_view v) {
    v = trim(v);
    // As the standard library's parse: one leading `+` is taken.
    if (!v.empty() && v.front() == '+') v.remove_prefix(1);
    if (v.empty()) return std::nullopt;
    T out{};
    const auto [end, ec] = std::from_chars(v.data(), v.data() + v.size(), out);
    if (ec != std::errc{} || end != v.data() + v.size()) return std::nullopt;
    return out;
}

template <typename T>
T var(const char* name, T fallback) {
    return parsed<T>(env(name)).value_or(fallback);
}

std::string watched_list(const Config& c, std::string_view sep) {
    std::string out;
    for (const Watch& w : c.watch) {
        if (!out.empty()) out += sep;
        out += w.prefix;
        if (!w.textures) out += ":c";
    }
    return out;
}

std::optional<Config> read_config() {
    if (!env_set("VICIOUS_RECORD")) return std::nullopt;
    const std::string list = env("VICIOUS_RECORD");
    Config c{};
    for (std::string_view entry : split(list, ',')) {
        entry = trim(entry);
        if (entry.empty()) continue;
        const size_t colon = entry.find(':');
        std::string_view hash = colon == std::string_view::npos ? entry : entry.substr(0, colon);
        std::string_view mode = colon == std::string_view::npos ? std::string_view{} : entry.substr(colon + 1);
        hash = trim(hash);
        while (hash.substr(0, 2) == "0x") hash.remove_prefix(2);
        std::string lower(hash);
        for (char& ch : lower) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        mode = trim(mode);
        const bool hex = std::all_of(lower.begin(), lower.end(), [](char ch) { return std::isxdigit(static_cast<unsigned char>(ch)) != 0; });
        if ((lower.size() != 8 && lower.size() != 16) || !hex || (mode != "" && mode != "c")) {
            logf(Level::Warn, TARGET, "VICIOUS_RECORD: \"{}\" is not 8 or 16 hex digits with an optional :c; left out",
                 entry);
            continue;
        }
        c.watch.push_back({std::move(lower), mode != "c"});
    }
    if (c.watch.empty()) {
        logf(Level::Warn, TARGET, "VICIOUS_RECORD: names no program, the pass recorder is off");
        return std::nullopt;
    }
    if (env_set("VICIOUS_RECORD_CROP")) {
        const std::string v = env("VICIOUS_RECORD_CROP");
        std::vector<float> f;
        for (std::string_view x : split(v, ','))
            if (const auto n = parsed<float>(x)) f.push_back(*n);
        const bool ok = f.size() == 4 && std::all_of(f.begin(), f.end(), [](float x) { return x >= 0.0f && x <= 1.0f; }) &&
                        f[2] > 0.0f && f[3] > 0.0f && f[0] + f[2] <= 1.0f + 1e-6f && f[1] + f[3] <= 1.0f + 1e-6f;
        if (!ok) {
            logf(Level::Warn, TARGET,
                 "VICIOUS_RECORD_CROP: \"{}\" is not x,y,w,h in fractions of a texture, textures are copied whole", v);
        } else {
            c.crop = std::array<float, 4>{f[0], f[1], f[2], f[3]};
        }
    }
    const auto mb = [](const char* name, uint64_t fallback) { return std::max<uint64_t>(var(name, fallback), 1) << 20; };
    c.first = std::max<uint32_t>(var("VICIOUS_RECORD_FIRST", 4u), 1);
    c.copies = var("VICIOUS_RECORD_COPIES", 64u);
    c.consts = var("VICIOUS_RECORD_CONSTANTS", 512u);
    c.ring = mb("VICIOUS_RECORD_RING_MB", 2048);
    c.flash = env_set("VICIOUS_RECORD_FLASH") && env("VICIOUS_RECORD_FLASH") == "1";
    c.depth = var("VICIOUS_RECORD_DEPTH", 1u) != 0;
    c.pool = mb("VICIOUS_RECORD_POOL_MB", 1024);
    c.chunk = mb("VICIOUS_RECORD_CHUNK_MB", 128);
    c.backlog = mb("VICIOUS_RECORD_BACKLOG_MB", 1536);
    c.session_cap = std::max<uint64_t>(var("VICIOUS_RECORD_TOGGLE_GB", uint64_t(40)), 1) << 30;
    const std::string flash =
        c.flash ? std::format("on ({} rows, {} columns, a block jumps by more than {} from both neighbours that agree "
                              "within {}, {} block(s))",
                              FLASH_ROWS, FLASH_COLUMNS, JUMP, AGREE, FLASH_BLOCKS)
                : std::string("off");
    const std::string crop =
        c.crop ? std::format("[{}, {}, {}, {}] (textures of {} texels or more a side)", (*c.crop)[0], (*c.crop)[1],
                             (*c.crop)[2], (*c.crop)[3], CROP_MIN)
               : std::string("none");
    logf(Level::Debug, TARGET,
         "pass recorder (VICIOUS_RECORD): watching {}; the first {} executions of each a frame in full; {} frames kept, "
         "ring {} MiB, at most {} texture copies and {} constant ranges ({} bytes each) a frame; flash detector {}; {} "
         "saves at most, {} frames apart; toggle pool {} MiB in chunks of {} MiB, backlog {} MiB, {} GiB a session; crop "
         "{}, depth textures {}; F8 starts and stops continuous recording",
         watched_list(c, ", "), c.first, RING_FRAMES, c.ring >> 20, c.copies, c.consts, CONST_MAX, flash, MOST_SAVES,
         REARM, c.pool >> 20, c.chunk >> 20, c.backlog >> 20, c.session_cap >> 30, crop,
         c.depth ? "copied whole" : "left out");
    return c;
}

const Config* config() {
    static const std::optional<Config> CONFIG = read_config();
    return CONFIG ? &*CONFIG : nullptr;
}

bool on() { return config() != nullptr; }

// A stage of the bound pipeline: its stage's name and its program's hash.
struct Stage {
    std::string_view stage;
    std::string_view hash;
};

bool same_letters(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

// The watched entry a stage matches first, and whether any entry it
// matches wants textures.
std::optional<std::pair<size_t, bool>> watched(const Config& c, const std::vector<Stage>& stages) {
    std::optional<size_t> found;
    bool textures = false;
    for (const Stage& s : stages) {
        for (size_t i = 0; i < c.watch.size(); ++i) {
            const Watch& w = c.watch[i];
            if (s.hash.size() >= w.prefix.size() && same_letters(s.hash.substr(0, w.prefix.size()), w.prefix)) {
                if (!found) found = i;
                textures |= w.textures;
            }
        }
    }
    if (!found) return std::nullopt;
    return std::pair{*found, textures};
}

// ----------------------------------------------------------------------------
// Counts

namespace at {
constexpr size_t WATCHED = 0, FULL = 1, COUNTED = 2, COPIES = 3, COPY_BYTES = 4, CAP = 5, ROOM = 6, FROZEN = 7,
                 STATE = 8, KIND = 9, DROPPED = 10, SAME = 11, ASSET = 12, CONSTS = 13, CONSTS_CAP = 14,
                 CONSTS_CUT = 15, CARD = 16, CARD_NONE = 17, PENDING_LOST = 18, ROWS = 19, ROWS_BUSY = 20,
                 TOGGLE_FRAMES = 21, TOGGLE_DROPPED = 22, QUEUED_BYTES = 23, WRITTEN_BYTES = 24, LOST = 25,
                 RING_BYTES = 26, N = 27;
}

// Since the last report.
std::atomic<uint64_t> COUNTS[at::N];
// Since the start: flashes found, triggers that were not saved (no saves
// left, not re-armed, the toggle on), saves written.
std::atomic<uint64_t> TRIGGERS[3];
// Bytes handed to the writer and not yet written.
std::atomic<uint64_t> QUEUED{0};
// The largest flash score since the last report (f32 bits).
std::atomic<uint32_t> BEST{0};

void add(size_t i, uint64_t n) { COUNTS[i].fetch_add(n, RELAXED); }

// F8 (the toggle) pressed, for the next present.
std::atomic<bool> TOGGLE_ASKED{false};
// Continuous recording is on.
std::atomic<bool> TOGGLE{false};

// ----------------------------------------------------------------------------
// Records

// Where a copy's bytes are on the card: at a position of the ring's stream
// (the byte is pos % cap), or in a toggle chunk.
struct Dest {
    bool ring = true;
    uint64_t pos = 0;
    uint64_t len = 0;
    size_t chunk = 0;
    uint64_t offset = 0;
};

// What came of a texture copy: copied; copied before (this frame as an
// input, or this session as an asset texture: the execution and the place
// of that copy); refused.
enum class Got : uint8_t { Copied, Same, Refused };

struct Outcome {
    Got got = Got::Refused;
    Dest dest;
    uint64_t same_exec = 0;
    std::string same_place;
    const char* why = "not copied";
};

std::string file_word(std::string_view place) {
    std::string out(place);
    for (char& ch : out)
        if (!std::isalnum(static_cast<unsigned char>(ch))) ch = '-';
    return out;
}

struct TexCopy {
    // `in` (before the execution) or `out` (after it).
    const char* role = "in";
    std::string place;
    // The title's resource and the host texture.
    size_t resource = 0;
    size_t host = 0;
    uint32_t format = 0;
    // The footprint's format, and the texture's size (w, h, depth or
    // slices).
    uint32_t footprint = 0;
    std::array<uint32_t, 3> size{};
    // The box copied, in texels: x, y, w, h.
    std::array<uint32_t, 4> boxed{};
    uint32_t pitch = 0;
    uint32_t rows = 0;
    uint32_t state = 0;
    Outcome outcome;

    std::string tail(uint64_t exec) const { return std::format("e{}-{}-{}.prb", exec, role, file_word(place)); }
    std::array<uint32_t, 5> header() const { return {boxed[2], boxed[3], footprint, pitch, rows}; }
};

struct ConstRange {
    std::string place;
    uint64_t address = 0;
    // The bytes kept, and the view's size.
    uint32_t size = 0;
    uint32_t view = 0;
    std::vector<uint8_t> bind;
    std::optional<std::vector<uint8_t>> submit;
    // On the card, or why not.
    std::optional<Dest> card;
    const char* card_why = "";
};

struct Exec {
    uint64_t id = 0;
    std::string program;
    std::string what;
    uint64_t list = 0;
    // Its place among the list's watched executions.
    uint32_t pos = 0;
    uint64_t record_frame = 0;
    bool toggle = false;
    // Set at the list's submission: the run's submission ordinal, the
    // list's place in it, the frame.
    uint64_t submission = 0;
    uint32_t in_submission = 0;
    uint64_t frame = 0;
    bool full = false;
    std::vector<TexCopy> copies;
    std::vector<ConstRange> consts;
};

// Executions counted only: program, count, first and last submission.
struct Counted {
    std::string program;
    uint64_t n;
    uint64_t first;
    uint64_t last;
};

struct Frame {
    uint64_t frame = 0;
    // Submission ordinals at the title's heap flips, at its present, and
    // after the host's present.
    std::vector<uint64_t> flips;
    std::optional<uint64_t> present;
    std::optional<uint64_t> host_present;
    std::vector<Exec> execs;
    std::vector<Counted> counted;
};

struct Frames {
    std::deque<Frame> ring;
    std::deque<Frame> toggle;
};

Frame& frame_in(std::deque<Frame>& frames, uint64_t frame) {
    for (size_t i = frames.size(); i-- > 0;)
        if (frames[i].frame == frame) return frames[i];
    size_t at = 0;
    for (size_t i = frames.size(); i-- > 0;)
        if (frames[i].frame < frame) {
            at = i + 1;
            break;
        }
    Frame f;
    f.frame = frame;
    return *frames.insert(frames.begin() + ptrdiff_t(at), std::move(f));
}

std::mutex FRAMES_LOCK;
Frames FRAMES;
// Watched executions of lists not yet submitted, by list id.
std::mutex PENDING_LOCK;
std::unordered_map<uint64_t, std::vector<Exec>> PENDING;
std::atomic<uint64_t> NEXT{1};
// Per watched entry: the frame and the executions of it so far.
std::mutex FIRSTS_LOCK;
std::vector<std::pair<uint64_t, uint32_t>> FIRSTS;

// ----------------------------------------------------------------------------
// The card's side: the ring and the pool

struct Ring {
    Buf buffer;
    uint64_t cap = 0;
    uint64_t head = 0;
};

struct Entry {
    uint64_t offset = 0;
    uint64_t len = 0;
    uint64_t record_frame = 0;
    std::string tail;
    std::optional<std::array<uint32_t, 5>> head;
    std::optional<uint64_t> ordinal;
    std::optional<fs::path> path;
    bool dropped = false;
};

struct Chunk {
    Buf buffer;
    uint64_t used = 0;
    // Taken from the free chunks, and not given back yet.
    bool busy = false;
    // The frame it was sealed at (no copy goes in after).
    std::optional<uint64_t> sealed;
    bool writing = false;
    std::vector<Entry> entries;
};

struct Alloc {
    // The frame (at recording) the per-frame caps count.
    uint64_t frame = 0;
    uint32_t copies = 0;
    uint32_t consts = 0;
    // Host textures copied as inputs this frame: the execution and place.
    std::unordered_map<size_t, std::pair<uint64_t, std::string>> inputs;
    std::optional<Ring> ring;
    bool ring_failed = false;
    bool frozen = false;
    std::vector<Chunk> chunks;
    std::optional<size_t> current;
    // The current frame's toggle copies are dropped.
    bool dropped_now = false;
    // Frames (at recording) whose toggle copies were dropped.
    std::vector<uint64_t> dropped;
    // Asset textures copied this session: (resource, host texture).
    std::map<std::pair<size_t, size_t>, std::pair<uint64_t, std::string>> assets;
};

std::mutex ALLOC_LOCK;
Alloc ALLOC;

template <typename F>
auto with_alloc(F&& f) {
    std::lock_guard g(ALLOC_LOCK);
    return f(ALLOC);
}

void seal(Alloc& a) {
    if (a.current) {
        a.chunks[*a.current].sealed = frames_presented();
        a.current.reset();
    }
}

// The caps, the inputs copied and the toggle's chunk are a frame's; a
// thread still recording for the frame before (lists straddle a present)
// counts into the newer one.
void frame_turn(Alloc& a, uint64_t frame) {
    if (frame <= a.frame) return;
    a.frame = frame;
    a.copies = 0;
    a.consts = 0;
    a.inputs.clear();
    a.dropped_now = false;
    seal(a);
}

Buf buffer(D3D12_HEAP_TYPE kind, uint64_t size, D3D12_RESOURCE_STATES state) {
    auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    if (!device) return {};
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = kind;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc = {1, 0};
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* made = nullptr;
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                               __uuidof(ID3D12Resource), reinterpret_cast<void**>(&made))) ||
        !made)
        return {};
    vicious_gpu_hostmem_committed(POOL_DIAGNOSTICS, &heap, made);
    return Buf(made);
}

void drop_frame(Alloc& a, uint64_t record_frame) {
    a.dropped_now = true;
    if (std::find(a.dropped.begin(), a.dropped.end(), record_frame) == a.dropped.end()) {
        a.dropped.push_back(record_frame);
        add(at::TOGGLE_DROPPED, 1);
    }
    for (Chunk& ch : a.chunks) {
        if (!ch.busy) continue;
        for (Entry& e : ch.entries)
            if (e.record_frame == record_frame) e.dropped = true;
    }
}

// Room for a copy: the buffer and the byte the copy goes to, and where that
// is; or why not.
struct Room {
    Buf into;
    uint64_t at = 0;
    Dest dest;
    const char* why = nullptr;
};

Room refused_room(const char* why) {
    Room r;
    r.why = why;
    return r;
}

// Room for `len` bytes of a copy recorded at `record_frame`.
Room alloc(Alloc& a, uint64_t len, uint64_t record_frame, std::string tail, std::optional<std::array<uint32_t, 5>> head) {
    const Config* c = config();
    if (!c) return refused_room("off");
    if (a.frozen) return refused_room("the ring was being saved");
    if (TOGGLE.load(RELAXED)) {
        if (a.dropped_now) return refused_room("the frame's copies were dropped");
        if (len > c->chunk) return refused_room("larger than a chunk of the pool");
        uint64_t waiting = 0;
        for (const Chunk& ch : a.chunks)
            if (ch.busy && ch.sealed) waiting += ch.used;
        const bool fits = a.current && up_to(a.chunks[*a.current].used, ALIGN) + len <= c->chunk;
        const bool behind = waiting + QUEUED.load(RELAXED) > c->backlog;
        if (!fits) {
            seal(a);
            std::optional<size_t> free;
            if (!behind)
                for (size_t i = 0; i < a.chunks.size(); ++i)
                    if (!a.chunks[i].busy) {
                        free = i;
                        break;
                    }
            if (free) {
                a.chunks[*free].busy = true;
                a.chunks[*free].used = 0;
                a.current = *free;
            } else {
                drop_frame(a, record_frame);
                return refused_room(behind ? "the writer was behind" : "the pool was empty");
            }
        } else if (behind) {
            drop_frame(a, record_frame);
            return refused_room("the writer was behind");
        }
        if (!a.current) return refused_room("no chunk");
        const size_t i = *a.current;
        Chunk& ch = a.chunks[i];
        const uint64_t offset = up_to(ch.used, ALIGN);
        ch.used = offset + len;
        Entry e;
        e.offset = offset;
        e.len = len;
        e.record_frame = record_frame;
        e.tail = std::move(tail);
        e.head = head;
        ch.entries.push_back(std::move(e));
        Room r;
        r.into = ch.buffer;
        r.at = offset;
        r.dest.ring = false;
        r.dest.chunk = i;
        r.dest.offset = offset;
        return r;
    }
    if (!a.ring && !a.ring_failed) {
        Buf b = buffer(D3D12_HEAP_TYPE_DEFAULT, c->ring, D3D12_RESOURCE_STATE_COMMON);
        if (b) {
            a.ring = Ring{std::move(b), c->ring, 0};
        } else {
            a.ring_failed = true;
            logf(Level::Warn, TARGET, "pass recorder: no ring of {} MiB on the card; nothing is recorded into it",
                 c->ring >> 20);
        }
    }
    if (!a.ring) return refused_room("no ring");
    Ring& ring = *a.ring;
    if (len > ring.cap / 2) return refused_room("larger than half the ring");
    uint64_t pos = up_to(ring.head, ALIGN);
    if (pos % ring.cap + len > ring.cap) pos = up_to(pos, ring.cap);
    ring.head = pos + len;
    add(at::RING_BYTES, len);
    Room r;
    r.into = ring.buffer;
    r.at = pos % ring.cap;
    r.dest.ring = true;
    r.dest.pos = pos;
    r.dest.len = len;
    return r;
}

// ----------------------------------------------------------------------------
// Recording, on the title's recording threads

// What before learned of an execution before its views are named.
struct Begun {
    uint64_t id = 0;
    bool textures = false;
    uint64_t record_frame = 0;
    bool full = false;
    bool toggle = false;
    std::string program;
};

// What after copies of an execution before took.
struct Token {
    uint64_t list = 0;
    uint64_t id = 0;
    uint64_t record_frame = 0;
    std::vector<std::tuple<HostRef, std::string, size_t>> outputs;
};

// The texture a view shows: the title's resource and whether it is
// unordered access.
std::optional<std::pair<size_t, bool>> texture_of(const vicious_gpu_descriptor_view& view) {
    vicious_gpu_descriptor_view placed{};
    const vicious_gpu_descriptor_view& v = vicious_gpu_host_placed_texture(&view, &placed) != 0 ? placed : view;
    const auto texture = [](uint64_t r) {
        return !resource::resource_buffer_bytes(reinterpret_cast<const Object*>(size_t(r))).has_value();
    };
    if (v.kind == KIND_SHADER && texture(v.a)) return std::pair{size_t(v.a), false};
    if (v.kind == KIND_UNORDERED && texture(v.a)) return std::pair{size_t(v.a), true};
    return std::nullopt;
}

// The host texture a use of title texture `resource` reaches: the colour
// twin for unordered access to a depth texture.
HostRef host_texture(size_t resource, bool uav) {
    const auto* obj = reinterpret_cast<const Object*>(resource);
    HostRef copy = resource::resource_host_copy_made(obj);
    if (!copy) return copy;
    if (uav && (copy->flags & DEPTH_STENCIL) != 0)
        if (const auto side = resource::resource_host_side(obj); side && side->twin) return side->twin->colour;
    return copy;
}

// The list's last use of `tex` (its legacy state), 0 if it has none.
uint32_t last_use(const HostList& list, HostTexture* tex) {
    uint32_t last = 0;
    return vicious_gpu_hostlist_last_use(list.host, tex, &last) != 0 ? last : 0;
}

// The box of a texture `w` x `h` the crop takes: x, y, w, h.
std::array<uint32_t, 4> crop_box(const Config& c, uint32_t w, uint32_t h, bool block, bool depth_stencil) {
    if (!c.crop || depth_stencil || w < CROP_MIN || h < CROP_MIN) return {0, 0, w, h};
    const auto& f = *c.crop;
    uint32_t x = std::min(uint32_t(f[0] * float(w)), w - 1);
    uint32_t y = std::min(uint32_t(f[1] * float(h)), h - 1);
    uint32_t bw = std::clamp(uint32_t(std::ceil(f[2] * float(w))), 1u, w - x);
    uint32_t bh = std::clamp(uint32_t(std::ceil(f[3] * float(h))), 1u, h - y);
    if (block) {
        x &= ~3u;
        y &= ~3u;
        bw = std::min(uint32_t(up_to(bw, 4)), w - x);
        bh = std::min(uint32_t(up_to(bh, 4)), h - y);
    }
    return {x, y, bw, bh};
}

// Block-compressed formats (4x4 texel blocks).
bool compressed(uint32_t format) { return (format >= 70 && format <= 84) || (format >= 94 && format <= 99); }

// Records a copy of subresource 0 of `tex` (in the layout the list's last
// use of it needs, barriers_read_first) on `list`, into the ring or the
// pool.
TexCopy texture(const HostList& list, const Config& c, const HostRef& tex, const char* role, std::string place,
                size_t resource, uint64_t exec, uint64_t record_frame) {
    const size_t host = size_t(tex.get());
    const D3D12_RESOURCE_DESC d = tex->texture->GetDesc();
    const bool three = d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D;
    const uint32_t depth = three ? uint32_t(d.DepthOrArraySize) : 1;
    TexCopy copy;
    copy.role = role;
    copy.place = std::move(place);
    copy.resource = resource;
    copy.host = host;
    copy.format = uint32_t(d.Format);
    copy.size = {uint32_t(d.Width), d.Height, uint32_t(d.DepthOrArraySize)};
    copy.boxed = {0, 0, uint32_t(d.Width), d.Height};
    const auto refuse = [](TexCopy& copy, const char* why, size_t counter) {
        add(counter, 1);
        copy.outcome.got = Got::Refused;
        copy.outcome.why = why;
        return std::move(copy);
    };
    if (d.SampleDesc.Count > 1 || d.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
        return refuse(copy, "multisampled or a buffer", at::KIND);
    const uint32_t state = last_use(list, tex.get());
    if (state == 0) return refuse(copy, "the list has no use of it", at::STATE);
    copy.state = state;
    const bool toggle = TOGGLE.load(RELAXED);
    // Copied once a frame as an input, once a session as an asset texture
    // (one the host neither renders to nor writes) in the toggle.
    const bool asset = toggle && tex->title_written();
    {
        struct Earlier {
            uint64_t exec;
            std::string place;
            bool asset;
        };
        const std::optional<Earlier> earlier = with_alloc([&](Alloc& a) -> std::optional<Earlier> {
            frame_turn(a, record_frame);
            if (asset)
                if (const auto it = a.assets.find({resource, host}); it != a.assets.end())
                    return Earlier{it->second.first, it->second.second, true};
            if (std::strcmp(role, "in") == 0)
                if (const auto it = a.inputs.find(host); it != a.inputs.end())
                    return Earlier{it->second.first, it->second.second, false};
            return std::nullopt;
        });
        if (earlier) {
            add(earlier->asset ? at::ASSET : at::SAME, 1);
            copy.outcome.got = Got::Same;
            copy.outcome.same_exec = earlier->exec;
            copy.outcome.same_place = earlier->place;
            return copy;
        }
    }
    const bool depth_stencil = (uint32_t(d.Flags) & DEPTH_STENCIL) != 0;
    // A depth texture is copied whole (the crop cannot take a box of one):
    // tens of megabytes a copy, left out with VICIOUS_RECORD_DEPTH=0.
    if (depth_stencil && !c.depth) return refuse(copy, "depth textures are left out", at::KIND);
    copy.boxed = crop_box(c, uint32_t(d.Width), d.Height, compressed(copy.format), depth_stencil);
    const bool whole = copy.boxed == std::array<uint32_t, 4>{0, 0, uint32_t(d.Width), d.Height};
    auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    if (!device) return refuse(copy, "no host", at::KIND);
    D3D12_RESOURCE_DESC shape = d;
    shape.Width = copy.boxed[2];
    shape.Height = copy.boxed[3];
    shape.DepthOrArraySize = three ? d.DepthOrArraySize : 1;
    shape.MipLevels = 1;
    shape.Alignment = 0;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    UINT rows = 0;
    UINT64 row_bytes = 0;
    UINT64 total = 0;
    device->GetCopyableFootprints(&shape, 0, 1, 0, &fp, &rows, &row_bytes, &total);
    if (total == 0 || total == UINT64_MAX || rows == 0) return refuse(copy, "no footprint", at::KIND);
    copy.footprint = uint32_t(fp.Footprint.Format);
    copy.pitch = fp.Footprint.RowPitch;
    copy.rows = rows * depth;
    const uint64_t len = uint64_t(copy.pitch) * copy.rows;
    std::string tail = copy.tail(exec);
    const auto header = copy.header();
    size_t counter = 0;
    Room got = with_alloc([&](Alloc& a) {
        frame_turn(a, record_frame);
        if (a.copies >= c.copies) {
            counter = at::CAP;
            return refused_room("the frame's copies were at the cap");
        }
        Room r = alloc(a, len, record_frame, std::move(tail), header);
        if (r.why) {
            const std::string_view why = r.why;
            counter = why == "the ring was being saved" ? at::FROZEN
                      : why == "the frame's copies were dropped" || why == "the writer was behind" ||
                              why == "the pool was empty"
                          ? at::DROPPED
                          : at::ROOM;
            return r;
        }
        a.copies += 1;
        // An input is copied again after a watched execution wrote it.
        if (std::strcmp(role, "in") == 0) {
            a.inputs[host] = {exec, copy.place};
        } else {
            a.inputs.erase(host);
        }
        if (asset) a.assets[{resource, host}] = {exec, copy.place};
        return r;
    });
    if (got.why) return refuse(copy, got.why, counter);
    fp.Offset = got.at;
    const D3D12_BOX boxed{copy.boxed[0], copy.boxed[1], 0, copy.boxed[0] + copy.boxed[2], copy.boxed[1] + copy.boxed[3],
                          depth};
    // Where the title's use that is recorded has it in a layout a copy does
    // not read, there and back around the copy.
    const auto moved = barriers_read_first(tex->texture.get(), state, depth_stencil);
    if (moved) barriers_record_layer(list.list, nullptr, 0, &(*moved)[0], 1);
    D3D12_TEXTURE_COPY_LOCATION to{};
    to.pResource = got.into.get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = fp;
    D3D12_TEXTURE_COPY_LOCATION from{};
    from.pResource = tex->texture.get();
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.SubresourceIndex = 0;
    list.list->CopyTextureRegion(&to, 0, 0, 0, &from, whole ? nullptr : &boxed);
    if (moved) barriers_record_layer(list.list, nullptr, 0, &(*moved)[1], 1);
    add(at::COPIES, 1);
    add(at::COPY_BYTES, len);
    copy.outcome.got = Got::Copied;
    copy.outcome.dest = got.dest;
    return copy;
}

// A table's constant view of `len` bytes at `address` as the card reads
// it, if the view is in the fed heap (a copy on the list, behind a wait for
// everything before it); or why not.
std::optional<Dest> card_constants(const HostList& list, const Exec& exec, size_t k, uint64_t address, uint32_t len,
                                   bool& waited, const char*& why) {
    if (len == 0) {
        why = "no bytes";
        return std::nullopt;
    }
    const mirror::ShadowRef shadow = mirror::heapfeed_holding(address, len);
    if (!shadow) {
        why = "not in the fed heap";
        return std::nullopt;
    }
    const auto offset = shadow->offset_in(address);
    if (!offset) {
        why = "not in the fed heap's card buffer";
        return std::nullopt;
    }
    if (shadow->left(address) < len) {
        why = "past the fed heap's card buffer";
        return std::nullopt;
    }
    std::string tail = std::format("e{}-c{}-card.bin", exec.id, k);
    Room r = with_alloc([&](Alloc& a) { return alloc(a, len, exec.record_frame, std::move(tail), std::nullopt); });
    if (r.why) {
        why = r.why;
        return std::nullopt;
    }
    if (!waited) {
        // Whatever wrote the bytes before, done before the copy reads them.
        barriers_wait(list, Wait::Dump);
        waited = true;
    }
    list.list->CopyBufferRegion(r.into.get(), r.at, shadow->buffer.get(), *offset, len);
    return r.dest;
}

// A table's constant view of `size` bytes at `address`: the title's bytes
// now, and the card's as the execution reads them.
void constants(const HostList& list, const Config& c, Exec& exec, std::string place, uint64_t address, uint32_t size,
               bool& waited) {
    const bool fits = with_alloc([&](Alloc& a) {
        frame_turn(a, exec.record_frame);
        if (a.consts >= c.consts) return false;
        a.consts += 1;
        return true;
    });
    if (!fits) {
        add(at::CONSTS_CAP, 1);
        return;
    }
    add(at::CONSTS, 1);
    const uint32_t kept = std::min(size, CONST_MAX);
    add(at::CONSTS_CUT, kept < size ? 1 : 0);
    ConstRange k;
    k.place = std::move(place);
    k.address = address;
    k.size = kept;
    k.view = size;
    k.bind.assign(kept, 0);
    if (vicious_gpu_titlemem_read_title(reinterpret_cast<const uint8_t*>(size_t(address)), k.bind.data(),
                                        k.bind.size()) == 0)
        k.bind.clear();
    k.card = card_constants(list, exec, exec.consts.size(), address, kept, waited, k.card_why);
    add(k.card ? at::CARD : at::CARD_NONE, 1);
    exec.consts.push_back(std::move(k));
}

void pend(Exec exec) {
    std::lock_guard g(PENDING_LOCK);
    auto& execs = PENDING[exec.list];
    exec.pos = uint32_t(execs.size());
    execs.push_back(std::move(exec));
}

// Before an execution: whether a stage of the bound pipeline is watched,
// and whether it is recorded in full this frame.
Begun* begin_exec(const std::vector<Stage>& stages) {
    const Config* c = config();
    if (!c) return nullptr;
    const auto w = watched(*c, stages);
    if (!w) return nullptr;
    add(at::WATCHED, 1);
    auto* b = new Begun();
    b->textures = w->second;
    b->record_frame = frames_presented() + 1;
    {
        std::lock_guard g(FIRSTS_LOCK);
        if (FIRSTS.size() < c->watch.size()) FIRSTS.resize(c->watch.size(), {0, 0});
        auto& f = FIRSTS[w->first];
        // A thread still recording for the frame before counts into this one.
        if (f.first < b->record_frame) f = {b->record_frame, 0};
        f.second += 1;
        b->full = f.second <= c->first;
    }
    b->id = NEXT.fetch_add(1, RELAXED);
    for (const Stage& s : stages) {
        if (!b->program.empty()) b->program += ',';
        b->program += s.stage;
        b->program += ':';
        b->program += s.hash;
    }
    b->toggle = TOGGLE.load(RELAXED);
    return b;
}

// A view a table of the bound pipeline names: the stage, root parameter,
// entry and the title's record.
struct Named {
    std::string_view stage;
    uint32_t slot;
    uint32_t entry;
    vicious_gpu_descriptor_view view;
};

// The rest of before: what the execution reads, with the views its tables
// name, its render targets and its depth target (and whether it writes
// it). Records what it reads; after what it wrote.
Token* before(const HostList& list, Begun& b, std::string what, const std::vector<Named>& named,
              const std::vector<size_t>& targets, size_t depth, bool depth_written) {
    const Config* c = config();
    if (!c) return nullptr;
    const uint64_t list_id = vicious_gpu_hostlist_id(list.host);
    Exec exec;
    exec.id = b.id;
    exec.program = std::move(b.program);
    exec.what = std::move(what);
    exec.list = list_id;
    exec.record_frame = b.record_frame;
    exec.toggle = b.toggle;
    exec.full = b.full;
    auto* token = new Token();
    token->list = list_id;
    token->id = b.id;
    token->record_frame = b.record_frame;
    auto& outputs = token->outputs;
    if (b.full) {
        add(at::FULL, 1);
        bool waited = false;
        std::vector<std::pair<uint64_t, uint32_t>> seen;
        for (const Named& n : named) {
            if (n.view.kind != KIND_CONSTANT) continue;
            const uint64_t address = n.view.a;
            const uint32_t size = uint32_t(n.view.b);
            if (std::find(seen.begin(), seen.end(), std::pair{address, size}) != seen.end()) continue;
            seen.emplace_back(address, size);
            constants(list, *c, exec, std::format("{} t{}+{} cbv", n.stage, n.slot, n.entry), address, size, waited);
        }
        if (waited) {
            // The copies' reads done before the execution may write the bytes.
            barriers_wait(list, Wait::CopyAfter);
        }
        if (b.textures) {
            std::vector<std::tuple<HostRef, std::string, size_t>> inputs;
            const auto named_twice = [](const std::vector<std::tuple<HostRef, std::string, size_t>>& in,
                                        const HostRef& tex) {
                return std::any_of(in.begin(), in.end(),
                                   [&](const auto& t) { return std::get<0>(t).get() == tex.get(); });
            };
            for (const Named& n : named) {
                const auto of = texture_of(n.view);
                if (!of) continue;
                const auto [resource, uav] = *of;
                HostRef tex = host_texture(resource, uav);
                if (!tex) continue;
                std::string place = std::format("{} t{}+{} {}", n.stage, n.slot, n.entry, uav ? "uav" : "srv");
                if (!named_twice(inputs, tex)) inputs.emplace_back(tex, place, resource);
                if (uav && !named_twice(outputs, tex)) outputs.emplace_back(tex, std::move(place), resource);
            }
            for (size_t i = 0; i < targets.size(); ++i) {
                const size_t t = targets[i];
                if (t == 0) continue;
                if (HostRef tex = resource::resource_host_copy_made(reinterpret_cast<const Object*>(t)))
                    outputs.emplace_back(std::move(tex), std::format("target {}", i), t);
            }
            if (depth != 0)
                if (HostRef tex = resource::resource_host_copy_made(reinterpret_cast<const Object*>(depth))) {
                    if (depth_written) {
                        outputs.emplace_back(std::move(tex), std::string("depth"), depth);
                    } else {
                        inputs.emplace_back(std::move(tex), std::string("depth (tested)"), depth);
                    }
                }
            for (auto& [tex, place, resource] : inputs)
                exec.copies.push_back(texture(list, *c, tex, "in", std::move(place), resource, b.id, b.record_frame));
        }
    } else {
        add(at::COUNTED, 1);
    }
    pend(std::move(exec));
    return token;
}

// After the execution before gave `token` for: copies of what it wrote.
void after(const HostList& list, Token& token) {
    const Config* c = config();
    if (!c || token.outputs.empty()) return;
    std::vector<TexCopy> copies;
    for (const auto& [tex, place, resource] : token.outputs)
        copies.push_back(texture(list, *c, tex, "out", place, resource, token.id, token.record_frame));
    std::lock_guard g(PENDING_LOCK);
    const auto it = PENDING.find(token.list);
    if (it == PENDING.end()) return;
    for (auto e = it->second.rbegin(); e != it->second.rend(); ++e)
        if (e->id == token.id) {
            for (TexCopy& t : copies) e->copies.push_back(std::move(t));
            return;
        }
}

// ----------------------------------------------------------------------------
// The writer

// A file: an optional PRB1 header, then the bytes; or text appended.
struct Job {
    fs::path path;
    bool append = false;
    std::optional<std::array<uint32_t, 5>> head;
    std::vector<uint8_t> bytes;
};

std::atomic<uint64_t> SESSION_WRITTEN{0};

uint64_t write_file(const fs::path& path, const std::optional<std::array<uint32_t, 5>>& head, const uint8_t* bytes,
                    size_t len) {
    FILE* f = nullptr;
    errno_t err = _wfopen_s(&f, path.c_str(), L"wb");
    bool ok = err == 0 && f;
    if (ok && head) {
        ok = std::fwrite("PRB1", 1, 4, f) == 4;
        for (const uint32_t w : *head) {
            uint8_t le[4] = {uint8_t(w), uint8_t(w >> 8), uint8_t(w >> 16), uint8_t(w >> 24)};
            ok = ok && std::fwrite(le, 1, 4, f) == 4;
        }
    }
    if (ok && len > 0) ok = std::fwrite(bytes, 1, len, f) == len;
    if (f && std::fclose(f) != 0) ok = false;
    if (ok) {
        const uint64_t n = len + (head ? 24 : 0);
        add(at::WRITTEN_BYTES, n);
        SESSION_WRITTEN.fetch_add(n, RELAXED);
        return n;
    }
    static std::atomic<uint32_t> said{0};
    if (said.fetch_add(1, RELAXED) < 8) {
        if (err == 0) err = errno;
        logf(Level::Warn, TARGET, "pass recorder: a file was not written error={} path={}",
             std::generic_category().message(err), shown(path));
    }
    return 0;
}

void append(const fs::path& path, const uint8_t* text, size_t len) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"ab") != 0 || !f) return;
    std::fwrite(text, 1, len, f);
    std::fclose(f);
}

std::mutex JOBS_LOCK;
std::condition_variable JOBS_WAKE;
std::deque<Job> JOBS;

void write_chunks();

// The writer thread: every job queued, then the chunks that are ready. The
// jobs come first and all of them, so that a frame's index lines are not
// kept waiting behind the chunks of the frames before it.
void write_loop() {
    SetThreadDescription(GetCurrentThread(), L"pass recorder");
    for (;;) {
        std::deque<Job> jobs;
        {
            std::unique_lock g(JOBS_LOCK);
            JOBS_WAKE.wait_for(g, std::chrono::milliseconds(4), [] { return !JOBS.empty(); });
            jobs.swap(JOBS);
        }
        for (Job& job : jobs) {
            if (job.append) {
                append(job.path, job.bytes.data(), job.bytes.size());
            } else {
                write_file(job.path, job.head, job.bytes.data(), job.bytes.size());
            }
            QUEUED.fetch_sub(job.bytes.size(), RELAXED);
        }
        write_chunks();
    }
}

bool writer() {
    static const bool STARTED = [] {
        try {
            std::thread(write_loop).detach();
            return true;
        } catch (const std::system_error& e) {
            logf(Level::Warn, TARGET, "pass recorder: no writer thread; nothing is saved error={}", e.what());
            return false;
        }
    }();
    return STARTED;
}

void send(Job job) {
    const uint64_t bytes = job.bytes.size();
    QUEUED.fetch_add(bytes, RELAXED);
    add(at::QUEUED_BYTES, bytes);
    if (!writer()) {
        QUEUED.fetch_sub(bytes, RELAXED);
        return;
    }
    {
        std::lock_guard g(JOBS_LOCK);
        JOBS.push_back(std::move(job));
    }
    JOBS_WAKE.notify_one();
}

void send_write(fs::path path, std::optional<std::array<uint32_t, 5>> head, std::vector<uint8_t> bytes) {
    send(Job{std::move(path), false, head, std::move(bytes)});
}

void send_append(fs::path path, const std::string& text) {
    send(Job{std::move(path), true, std::nullopt, std::vector<uint8_t>(text.begin(), text.end())});
}

// The toggle's chunks whose copies have all run on the card (or whose lists
// were never submitted): written out and given back to the pool. A chunk is
// written as one file, pack-<n>.bin, and each copy in it is a line of the
// folder's packs.txt: the copy's name as the index has it, the pack, the
// copy's first byte and length in it, and for a texture the five words a
// PRB1 header holds. A file for each copy is some two hundred files a frame,
// and under Proton the writer makes a few hundred a second: the pool then
// stood full and ten frames in eleven were dropped.
void write_chunks() {
    static std::atomic<uint64_t> packs{0};
    const uint64_t finished = host_finished();
    const uint64_t now = frames_presented();
    struct Ready {
        size_t i;
        Buf buffer;
        uint64_t used;
        std::vector<Entry> entries;
    };
    std::vector<Ready> ready = with_alloc([&](Alloc& a) {
        std::vector<Ready> out;
        for (size_t i = 0; i < a.chunks.size(); ++i) {
            Chunk& ch = a.chunks[i];
            if (!ch.sealed || !ch.busy || ch.writing) continue;
            const bool given_up = now > *ch.sealed + GIVE_UP;
            // A dropped copy is still the card's to write until its list ran.
            const bool done = std::all_of(ch.entries.begin(), ch.entries.end(), [&](const Entry& e) {
                return e.ordinal ? *e.ordinal <= finished : given_up;
            });
            if (done) {
                ch.writing = true;
                out.push_back(Ready{i, ch.buffer, ch.used, std::exchange(ch.entries, {})});
            }
        }
        return out;
    });
    for (Ready& r : ready) {
        void* data = nullptr;
        const D3D12_RANGE range{0, size_t(r.used)};
        const bool mapped = SUCCEEDED(r.buffer.get()->Map(0, &range, &data)) && data;
        const std::string pack = std::format("pack-{}.bin", packs.fetch_add(1, RELAXED));
        std::string lines;
        std::optional<fs::path> folder;
        for (const Entry& e : r.entries) {
            if (e.path && mapped && !e.dropped && e.ordinal && *e.ordinal <= finished) {
                lines += std::format("{} {} {} {}", shown(e.path->filename()), pack, e.offset, e.len);
                if (e.head)
                    for (const uint32_t w : *e.head) lines += std::format(" {}", w);
                lines += '\n';
                if (!folder) folder = e.path->parent_path();
            } else {
                add(at::LOST, e.dropped ? 0 : 1);
            }
        }
        if (folder) {
            if (write_file(*folder / pack, std::nullopt, static_cast<const uint8_t*>(data), size_t(r.used)) > 0)
                append(*folder / "packs.txt", reinterpret_cast<const uint8_t*>(lines.data()), lines.size());
        }
        if (mapped) {
            const D3D12_RANGE none{0, 0};
            r.buffer.get()->Unmap(0, &none);
        }
        with_alloc([&](Alloc& a) {
            Chunk& ch = a.chunks[r.i];
            ch.used = 0;
            ch.busy = false;
            ch.sealed.reset();
            ch.writing = false;
        });
    }
}

// The folder records go under: the run's capture folder, else the data
// folder, else the working folder.
fs::path base() {
    if (env_set("VICIOUS_CAPTURE")) return fs::path(env("VICIOUS_CAPTURE"));
    if (env_set("VICIOUS_DATA_DIR")) return fs::path(env("VICIOUS_DATA_DIR"));
    return fs::path(".");
}

// ----------------------------------------------------------------------------
// The index

// The index's text for `frames`. `valid`: for the ring, its head and size
// (whether a copy at a stream position is still there); `dropped`: for the
// toggle, the frames (at recording) whose copies were dropped.
std::string index_text(const std::vector<Frame>& frames, std::string_view kind, std::string_view why,
                       std::optional<std::pair<uint64_t, uint64_t>> valid, const std::vector<uint64_t>& dropped) {
    std::string t;
    if (!kind.empty()) {
        t += std::format("# pass record: {}; {}\n", kind, why);
        const Config* c = config();
        t += std::format("# watched: {}\n", c ? watched_list(*c, " ") : std::string());
        t += "# lines: frame <n> flips <ordinals> present <ordinal> host-present <ordinal>; exec <id> frame <n> "
             "submission <ordinal> list-in-submission <k> list <id> pos <p> recorded-at-frame <n> program "
             "<stage:hash,...> what <command> (a clear by the title: program clear:<title resource>, what its value); "
             "copy (file <name>|same-as exec <id> place <place>|refused <why>) role in|out place <place> resource "
             "<title> host <host texture> format <texture format> footprint <format> size <w>x<h>x<d> box "
             "<x>,<y>,<w>,<h> pitch <p> rows <r> state <hex>; constants place <place> address <hex> bytes <kept> view "
             "<size> bind <file|-> submission <file|-> card (<file>|- <why>); counted <program> <count> submissions "
             "<first>..<last>\n";
        t += "# files: a name that is no file of the folder is a line of packs.txt: <name> <file> <first byte> "
             "<bytes>, and for a texture <box w> <box h> <footprint format> <pitch> <rows>\n";
    }
    const auto name = [&](const Exec& e, const Dest& d, const std::string& tail) -> std::string {
        bool there = true;
        if (valid) {
            // Recorded for continuous recording that ended before its list's
            // submission: never written.
            there = d.ring ? valid->first <= d.pos + valid->second : false;
        }
        if (std::find(dropped.begin(), dropped.end(), e.record_frame) != dropped.end())
            return "- dropped (the frame's copies were dropped)";
        if (there) return std::format("f{}-{}", e.frame, tail);
        return "- lost (overwritten in the ring, or recorded for continuous recording that had ended)";
    };
    const auto or_dash = [](const std::optional<uint64_t>& o) { return o ? std::to_string(*o) : std::string("-"); };
    for (const Frame& f : frames) {
        std::string flips;
        for (const uint64_t o : f.flips) {
            if (!flips.empty()) flips += ',';
            flips += std::to_string(o);
        }
        t += std::format("frame {} flips {} present {} host-present {}\n", f.frame, flips.empty() ? "-" : flips,
                         or_dash(f.present), or_dash(f.host_present));
        std::vector<const Exec*> execs;
        for (const Exec& e : f.execs) execs.push_back(&e);
        std::stable_sort(execs.begin(), execs.end(), [](const Exec* a, const Exec* b) {
            return std::tie(a->submission, a->in_submission, a->pos) < std::tie(b->submission, b->in_submission, b->pos);
        });
        for (const Exec* e : execs) {
            t += std::format(
                "exec {} frame {} submission {} list-in-submission {} list {} pos {} recorded-at-frame {} program {} "
                "what {}\n",
                e->id, e->frame, e->submission, e->in_submission, e->list, e->pos, e->record_frame, e->program, e->what);
            for (const TexCopy& c : e->copies) {
                std::string file;
                switch (c.outcome.got) {
                case Got::Copied: {
                    std::string n = name(*e, c.outcome.dest, c.tail(e->id));
                    file = n.starts_with('-') ? n : "file " + n;
                    break;
                }
                case Got::Same: file = std::format("same-as exec {} place {}", c.outcome.same_exec, c.outcome.same_place); break;
                case Got::Refused: file = std::format("refused {}", c.outcome.why); break;
                }
                t += std::format(
                    "  copy {} role {} place {} resource {:#x} host {:#x} format {} footprint {} size {}x{}x{} box "
                    "{},{},{},{} pitch {} rows {} state {:#x}\n",
                    file, c.role, c.place, c.resource, c.host, c.format, c.footprint, c.size[0], c.size[1], c.size[2],
                    c.boxed[0], c.boxed[1], c.boxed[2], c.boxed[3], c.pitch, c.rows, c.state);
            }
            for (size_t k = 0; k < e->consts.size(); ++k) {
                const ConstRange& c = e->consts[k];
                const std::string card = c.card ? name(*e, *c.card, std::format("e{}-c{}-card.bin", e->id, k))
                                                : std::format("- {}", c.card_why);
                t += std::format(
                    "  constants place {} address {:#x} bytes {} view {} bind {} submission {} card {}\n", c.place,
                    c.address, c.size, c.view,
                    c.bind.empty() ? std::string("- (not readable)") : std::format("f{}-e{}-c{}-bind.bin", e->frame, e->id, k),
                    c.submit ? std::format("f{}-e{}-c{}-submit.bin", e->frame, e->id, k) : std::string("- (not readable)"),
                    card);
            }
        }
        for (const Counted& c : f.counted)
            t += std::format("counted {} {} submissions {}..{}\n", c.program, c.n, c.first, c.last);
    }
    return t;
}

// The constants' title bytes of frame `f`'s executions, as one file: a
// frame's constants as the title had them at the bind and at the
// submission, f<frame>-consts.bin, each range a line of packs.txt as a
// chunk's copies are (write_chunks).
void constant_files(const fs::path& folder, const Frame& f) {
    const std::string pack = std::format("f{}-consts.bin", f.frame);
    std::vector<uint8_t> bytes;
    std::string lines;
    const auto put = [&](const std::string& name, const std::vector<uint8_t>& b) {
        lines += std::format("{} {} {} {}\n", name, pack, bytes.size(), b.size());
        bytes.insert(bytes.end(), b.begin(), b.end());
    };
    for (const Exec& e : f.execs)
        for (size_t k = 0; k < e.consts.size(); ++k) {
            const ConstRange& c = e.consts[k];
            if (!c.bind.empty()) put(std::format("f{}-e{}-c{}-bind.bin", e.frame, e.id, k), c.bind);
            if (c.submit) put(std::format("f{}-e{}-c{}-submit.bin", e.frame, e.id, k), *c.submit);
        }
    if (!bytes.empty()) {
        send_write(folder / pack, std::nullopt, std::move(bytes));
        send_append(folder / "packs.txt", lines);
    }
}

// ----------------------------------------------------------------------------
// The ring's save

// A copy of the ring to read back: its byte in the ring, its bytes, its
// file and its header.
struct Read {
    uint64_t at;
    uint64_t len;
    fs::path path;
    std::optional<std::array<uint32_t, 5>> head;
};

std::mutex SAVER_LOCK;
Buf STAGING_BUFFER;

struct Batch {
    ID3D12Resource* into;
    ID3D12Resource* ring;
    const Read* reads;
    size_t n;
    std::vector<uint64_t>* at;
};

void record_batch(void* ctx, void* raw) {
    const auto& b = *static_cast<const Batch*>(ctx);
    auto* list = static_cast<ID3D12GraphicsCommandList*>(raw);
    uint64_t offset = 0;
    for (size_t k = 0; k < b.n; ++k) {
        offset = up_to(offset, ALIGN);
        list->CopyBufferRegion(b.into, offset, b.ring, b.reads[k].at, b.reads[k].len);
        b.at->push_back(offset);
        offset += b.reads[k].len;
    }
}

// Reads `reads` back from `ring` in batches through the read-back buffer,
// each batch a list run and waited for; hands the bytes to the writer. The
// copies read back.
size_t read_back(ID3D12Resource* ring, const std::vector<Read>& reads) {
    if (!vicious_gpu_host_device()) return 0;
    std::lock_guard g(SAVER_LOCK);
    if (!STAGING_BUFFER) STAGING_BUFFER = buffer(D3D12_HEAP_TYPE_READBACK, STAGING, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!STAGING_BUFFER) {
        logf(Level::Warn, TARGET, "pass recorder: no list or read-back buffer for a save");
        return 0;
    }
    size_t done = 0;
    size_t i = 0;
    while (i < reads.size()) {
        // A batch: what fits the staging buffer; a copy larger than it alone,
        // through a buffer of its own.
        size_t end = i;
        uint64_t used = 0;
        while (end < reads.size() && up_to(used, ALIGN) + reads[end].len <= STAGING) {
            used = up_to(used, ALIGN) + reads[end].len;
            end += 1;
        }
        Buf own;
        if (end == i) {
            own = buffer(D3D12_HEAP_TYPE_READBACK, reads[i].len, D3D12_RESOURCE_STATE_COPY_DEST);
            end = i + 1;
            if (!own) {
                i = end;
                continue;
            }
        }
        ID3D12Resource* into = own ? own.get() : STAGING_BUFFER.get();
        std::vector<uint64_t> at;
        at.reserve(end - i);
        Batch batch{into, ring, reads.data() + i, end - i, &at};
        if (vicious_gpu_passrec_run(record_batch, &batch) == 0) {
            logf(Level::Warn, TARGET, "pass recorder: no list or read-back buffer for a save");
            return done;
        }
        const uint64_t offset = at.empty() ? 0 : at.back() + reads[end - 1].len;
        void* data = nullptr;
        const D3D12_RANGE range{0, size_t(offset)};
        if (SUCCEEDED(into->Map(0, &range, &data)) && data) {
            for (size_t k = i; k < end; ++k) {
                const auto* from = static_cast<const uint8_t*>(data) + at[k - i];
                send_write(reads[k].path, reads[k].head, std::vector<uint8_t>(from, from + reads[k].len));
                done += 1;
            }
            const D3D12_RANGE none{0, 0};
            into->Unmap(0, &none);
        }
        i = end;
    }
    return done;
}

struct Saves {
    uint32_t written = 0;
    uint64_t armed_at = 0;
};
std::mutex SAVES_LOCK;
Saves SAVES;

void save(uint64_t frame, uint64_t named, uint32_t n, const std::string& why) {
    const auto started = std::chrono::steady_clock::now();
    std::vector<Frame> frames;
    {
        std::lock_guard g(FRAMES_LOCK);
        while (!FRAMES.ring.empty() && FRAMES.ring.front().frame <= frame) {
            frames.push_back(std::move(FRAMES.ring.front()));
            FRAMES.ring.pop_front();
        }
    }
    struct Held {
        Buf ring;
        uint64_t head;
        uint64_t cap;
    };
    const std::optional<Held> held = with_alloc([](Alloc& a) -> std::optional<Held> {
        a.frozen = true;
        if (!a.ring) return std::nullopt;
        return Held{a.ring->buffer, a.ring->head, a.ring->cap};
    });
    if (!held) {
        with_alloc([](Alloc& a) { a.frozen = false; });
        logf(Level::Debug, TARGET, "pass recorder: {}; nothing in the ring to save", why);
        return;
    }
    const fs::path folder = base() / std::format("record-{}-{}", named, n);
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (ec) {
        with_alloc([](Alloc& a) { a.frozen = false; });
        logf(Level::Warn, TARGET, "pass recorder: no folder for the save error={} folder={}", ec.message(), shown(folder));
        return;
    }
    const uint64_t head = held->head, cap = held->cap;
    const auto valid = [&](uint64_t pos) { return head <= pos + cap; };
    // The ring's copies still there.
    std::vector<Read> reads;
    for (const Frame& f : frames)
        for (const Exec& e : f.execs) {
            for (const TexCopy& t : e.copies)
                if (t.outcome.got == Got::Copied && t.outcome.dest.ring && valid(t.outcome.dest.pos))
                    reads.push_back({t.outcome.dest.pos % cap, t.outcome.dest.len,
                                     folder / std::format("f{}-{}", e.frame, t.tail(e.id)), t.header()});
            for (size_t k = 0; k < e.consts.size(); ++k) {
                const ConstRange& c = e.consts[k];
                if (c.card && c.card->ring && valid(c.card->pos))
                    reads.push_back({c.card->pos % cap, c.card->len,
                                     folder / std::format("f{}-e{}-c{}-card.bin", e.frame, e.id, k), std::nullopt});
            }
        }
    uint64_t total = 0;
    for (const Read& r : reads) total += r.len;
    const size_t read = read_back(held->ring.get(), reads);
    with_alloc([](Alloc& a) { a.frozen = false; });
    const std::string index = index_text(frames, "ring save", why, std::pair{head, cap}, {});
    send_write(folder / "index.txt", std::nullopt, std::vector<uint8_t>(index.begin(), index.end()));
    for (const Frame& f : frames) constant_files(folder, f);
    TRIGGERS[2].fetch_add(1, RELAXED);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    logf(Level::Debug, TARGET,
         "pass recorder: {}: saved {} frames ({}..{}) to {}: {} of {} copies read back from the ring ({} MiB), the "
         "title held {:.1f} ms",
         why, frames.size(), frames.empty() ? 0 : frames.front().frame, frames.empty() ? 0 : frames.back().frame,
         shown(folder), read, reads.size(), total >> 20, ms);
}

void trigger(uint64_t frame, const std::string& why, uint64_t named) {
    std::optional<uint32_t> allowed;
    {
        std::lock_guard g(SAVES_LOCK);
        if (!TOGGLE.load(RELAXED) && SAVES.written < MOST_SAVES && frame >= SAVES.armed_at) {
            SAVES.written += 1;
            SAVES.armed_at = frame + REARM;
            allowed = SAVES.written;
        }
    }
    if (allowed) {
        save(frame, named, *allowed, why);
    } else if (TRIGGERS[1].fetch_add(1, RELAXED) < 16) {
        logf(Level::Debug, TARGET,
             "pass recorder: {}; not saved (no saves left, not re-armed, or continuous recording on)", why);
    }
}

// ----------------------------------------------------------------------------
// The toggle

struct Session {
    fs::path folder;
    uint64_t first;
};

std::mutex SESSION_LOCK;
std::optional<Session> SESSION;

std::optional<fs::path> session_folder() {
    std::lock_guard g(SESSION_LOCK);
    if (!SESSION) return std::nullopt;
    return SESSION->folder;
}

// The toggle's frames up to `upto`, all of whose lists were submitted: their
// lines appended to the session's index, their constants written.
void close_toggle_frames(uint64_t upto) {
    const auto folder = session_folder();
    if (!folder) return;
    std::vector<Frame> closing;
    {
        std::lock_guard g(FRAMES_LOCK);
        while (!FRAMES.toggle.empty() && FRAMES.toggle.front().frame <= upto) {
            closing.push_back(std::move(FRAMES.toggle.front()));
            FRAMES.toggle.pop_front();
        }
    }
    if (closing.empty()) return;
    add(at::TOGGLE_FRAMES, closing.size());
    const std::vector<uint64_t> dropped = with_alloc([](Alloc& a) { return a.dropped; });
    send_append(*folder / "index.txt", index_text(closing, "", "", std::nullopt, dropped));
    for (const Frame& f : closing) constant_files(*folder, f);
}

void toggle_on(const Config& c, uint64_t frame) {
    const uint64_t first = frame + 1;
    const fs::path folder = base() / std::format("record-toggle-{}", first);
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (ec) {
        logf(Level::Warn, TARGET, "pass recorder: no folder for continuous recording error={} folder={}", ec.message(),
             shown(folder));
        return;
    }
    const size_t made = with_alloc([&](Alloc& a) {
        const size_t want = size_t(std::max<uint64_t>(c.pool / c.chunk, 2));
        while (a.chunks.size() < want) {
            Buf b = buffer(D3D12_HEAP_TYPE_READBACK, c.chunk, D3D12_RESOURCE_STATE_COPY_DEST);
            if (!b) break;
            Chunk ch;
            ch.buffer = std::move(b);
            a.chunks.push_back(std::move(ch));
        }
        a.assets.clear();
        a.dropped.clear();
        a.dropped_now = false;
        return a.chunks.size();
    });
    if (made == 0) {
        logf(Level::Warn, TARGET, "pass recorder: no read-back buffers for continuous recording");
        return;
    }
    SESSION_WRITTEN.store(0, RELAXED);
    const std::string header = index_text({}, "continuous recording", std::format("from frame {}", first), std::nullopt, {});
    send_write(folder / "index.txt", std::nullopt, std::vector<uint8_t>(header.begin(), header.end()));
    {
        std::lock_guard g(SESSION_LOCK);
        SESSION = Session{folder, first};
    }
    // Writer started before any chunk is sealed.
    writer();
    TOGGLE.store(true, RELAXED);
    logf(Level::Debug, TARGET,
         "pass recorder: continuous recording on from frame {} into {} ({} read-back chunks of {} MiB)", first,
         shown(folder), made, c.chunk >> 20);
}

void toggle_off(uint64_t frame, std::string_view why) {
    TOGGLE.store(false, RELAXED);
    with_alloc([](Alloc& a) { seal(a); });
    // The frames left: closed as they are (their executions were recorded
    // before the toggle went off).
    close_toggle_frames(UINT64_MAX);
    std::optional<Session> s;
    {
        std::lock_guard g(SESSION_LOCK);
        s = std::exchange(SESSION, std::nullopt);
    }
    if (s)
        logf(Level::Debug, TARGET,
             "pass recorder: continuous recording off at frame {} ({}): frames {}..{} in {}, {} MiB written so far (the "
             "writer finishes the rest)",
             frame, why, s->first, frame, shown(s->folder), SESSION_WRITTEN.load(RELAXED) >> 20);
}

// ----------------------------------------------------------------------------
// The flash detector

struct Slot {
    Buf buffer;
    uint64_t bytes = 0;
    uint64_t frame = 0;
    // The submission that copies the rows (0: not sent yet).
    uint64_t ordinal = 0;
    bool pending = false;
    uint32_t width = 0;
    uint32_t format = 0;
    uint64_t stride = 0;
};

struct Rows {
    std::vector<Slot> slots;
    // The slot the present in hand recorded into.
    std::optional<size_t> last;
    // Block means of the latest frames read, in frame order.
    std::deque<std::pair<uint64_t, std::vector<float>>> history;
    bool said = false;
};

std::mutex ROWS_LOCK;
Rows ROWS;
// Read-back slots for the presented rows: a present's rows are read when
// its copy has run, up to this many presents later.
constexpr size_t SLOTS = 4;

std::optional<uint64_t> bytes_per_texel(uint32_t format) {
    switch (format) {
    case 24:
    case 28:
    case 29:
    case 87:
    case 91: return 4;
    case 10: return 8;
    default: return std::nullopt;
    }
}

// In the host's present list, with `texture` (the presented picture) where
// a copy reads it: every Nth row copied into a read-back slot. Whether it
// was.
bool rows(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, uint64_t frame) {
    const Config* c = config();
    if (!c || !c->flash) return false;
    const D3D12_RESOURCE_DESC d = texture->GetDesc();
    const uint32_t format = uint32_t(d.Format);
    std::lock_guard g(ROWS_LOCK);
    Rows& r = ROWS;
    r.last.reset();
    const auto bpp = bytes_per_texel(format);
    if (!bpp) {
        if (!r.said) {
            r.said = true;
            logf(Level::Warn, TARGET,
                 "pass recorder: the flash detector does not read this presented format; it is off format={}", format);
        }
        return false;
    }
    const uint32_t width = uint32_t(d.Width), height = d.Height;
    if (height < FLASH_ROWS) return false;
    const uint64_t stride = up_to(uint64_t(width) * *bpp, ALIGN);
    const uint64_t bytes = stride * FLASH_ROWS;
    std::optional<size_t> at;
    for (size_t i = 0; i < r.slots.size(); ++i)
        if (!r.slots[i].pending && r.slots[i].bytes >= bytes) {
            at = i;
            break;
        }
    if (!at) {
        // A new slot, or one too small made again.
        std::optional<size_t> room;
        if (r.slots.size() < SLOTS) {
            room = r.slots.size();
        } else {
            for (size_t i = 0; i < r.slots.size(); ++i)
                if (!r.slots[i].pending) {
                    room = i;
                    break;
                }
        }
        if (!room) {
            add(at::ROWS_BUSY, 1);
            return false;
        }
        Buf b = buffer(D3D12_HEAP_TYPE_READBACK, bytes, D3D12_RESOURCE_STATE_COPY_DEST);
        if (!b) return false;
        Slot slot;
        slot.buffer = std::move(b);
        slot.bytes = bytes;
        if (*room == r.slots.size()) {
            r.slots.push_back(std::move(slot));
        } else {
            r.slots[*room] = std::move(slot);
        }
        at = *room;
    }
    Slot& s = r.slots[*at];
    s.frame = frame;
    s.ordinal = 0;
    s.pending = true;
    s.width = width;
    s.format = format;
    s.stride = stride;
    for (uint32_t i = 0; i < FLASH_ROWS; ++i) {
        const uint32_t y = (2 * i + 1) * height / (2 * FLASH_ROWS);
        D3D12_TEXTURE_COPY_LOCATION to{};
        to.pResource = s.buffer.get();
        to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint.Offset = stride * i;
        to.PlacedFootprint.Footprint = {d.Format, width, 1, 1, uint32_t(stride)};
        D3D12_TEXTURE_COPY_LOCATION from{};
        from.pResource = texture;
        from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        from.SubresourceIndex = 0;
        const D3D12_BOX row{0, y, 0, width, y + 1, 1};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, &row);
    }
    r.last = *at;
    add(at::ROWS, 1);
    return true;
}

// A 16-bit float.
float half(uint16_t h) {
    const uint32_t sign = h >> 15, exp = (h >> 10) & 0x1f, man = h & 0x3ff;
    float magnitude;
    if (exp == 0) {
        magnitude = float(man) / 1024.0f / 16384.0f;
    } else if (exp == 31) {
        magnitude = INFINITY;
    } else {
        magnitude = std::bit_cast<float>(((exp + 112) << 23) | (man << 13));
    }
    return sign == 1 ? -magnitude : magnitude;
}

float luma(uint32_t format, const uint8_t* p) {
    switch (format) {
    case 28:
    case 29: return (0.2126f * float(p[0]) + 0.7152f * float(p[1]) + 0.0722f * float(p[2])) / 255.0f;
    case 87:
    case 91: return (0.2126f * float(p[2]) + 0.7152f * float(p[1]) + 0.0722f * float(p[0])) / 255.0f;
    case 24: {
        const uint32_t v = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
        const auto ch = [&](uint32_t s) { return float((v >> s) & 0x3ff) / 1023.0f; };
        return 0.2126f * ch(0) + 0.7152f * ch(10) + 0.0722f * ch(20);
    }
    case 10: {
        const auto h = [&](size_t i) { return half(uint16_t(p[2 * i] | p[2 * i + 1] << 8)); };
        return 0.2126f * h(0) + 0.7152f * h(1) + 0.0722f * h(2);
    }
    default: return 0.0f;
    }
}

struct Flash {
    uint64_t frame;
    uint32_t blocks;
    float score;
};

// The rows read back so far reduced to block means, and the newest three
// frames compared: a flash's frame, its blocks and its score.
std::optional<Flash> flash_poll() {
    const uint64_t finished = host_finished();
    std::lock_guard g(ROWS_LOCK);
    Rows& r = ROWS;
    std::vector<std::pair<uint64_t, std::vector<float>>> read;
    for (Slot& s : r.slots) {
        if (!s.pending || s.ordinal == 0 || s.ordinal > finished) continue;
        s.pending = false;
        const auto bpp = bytes_per_texel(s.format);
        if (!bpp) continue;
        void* data = nullptr;
        const uint64_t len = s.stride * FLASH_ROWS;
        const D3D12_RANGE range{0, size_t(len)};
        if (FAILED(s.buffer.get()->Map(0, &range, &data)) || !data) continue;
        const auto* bytes = static_cast<const uint8_t*>(data);
        const size_t columns = FLASH_COLUMNS;
        const size_t bands = FLASH_ROWS / 4;
        std::vector<float> sums(bands * columns, 0.0f);
        std::vector<uint32_t> counts(bands * columns, 0);
        for (size_t row = 0; row < FLASH_ROWS; ++row) {
            const uint8_t* line = bytes + row * s.stride;
            for (size_t x = 0; x < s.width; ++x) {
                const size_t b = (row / 4) * columns + x * columns / s.width;
                sums[b] += luma(s.format, line + x * *bpp);
                counts[b] += 1;
            }
        }
        const D3D12_RANGE none{0, 0};
        s.buffer.get()->Unmap(0, &none);
        std::vector<float> means(sums.size());
        for (size_t i = 0; i < sums.size(); ++i) means[i] = sums[i] / float(std::max<uint32_t>(counts[i], 1));
        read.emplace_back(s.frame, std::move(means));
    }
    std::stable_sort(read.begin(), read.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::optional<Flash> found;
    for (auto& [frame, means] : read) {
        if (!r.history.empty() && (r.history.back().first + 1 != frame || r.history.back().second.size() != means.size()))
            r.history.clear();
        r.history.emplace_back(frame, std::move(means));
        while (r.history.size() > 3) r.history.pop_front();
        if (r.history.size() < 3) continue;
        const auto& a = r.history[0].second;
        const auto& b = r.history[1].second;
        const auto& cc = r.history[2].second;
        uint32_t blocks = 0;
        float best = 0.0f;
        for (size_t i = 0; i < b.size(); ++i) {
            const float d1 = std::fabs(b[i] - a[i]), d2 = std::fabs(b[i] - cc[i]), d3 = std::fabs(a[i] - cc[i]);
            if (d3 < AGREE) {
                const float score = std::min(d1, d2);
                best = std::max(best, score);
                if (d1 > JUMP && d2 > JUMP) blocks += 1;
            }
        }
        if (best > std::bit_cast<float>(BEST.load(RELAXED))) BEST.store(std::bit_cast<uint32_t>(best), RELAXED);
        if (blocks >= FLASH_BLOCKS && !found) found = Flash{r.history[1].first, blocks, best};
    }
    return found;
}

// ----------------------------------------------------------------------------
// The submit thread and the presents

// The submission whose lists are being prepared, and how many so far.
std::mutex IN_SUBMISSION_LOCK;
std::pair<uint64_t, uint32_t> IN_SUBMISSION{0, 0};

// At the submission of list `list_id` (its steps, host): its watched
// executions get their submission and frame, their constants' bytes now.
void submitted(uint64_t list_id) {
    if (!on()) return;
    const uint64_t ordinal = host_started();
    uint32_t in_submission = 0;
    {
        std::lock_guard g(IN_SUBMISSION_LOCK);
        if (IN_SUBMISSION.first != ordinal) IN_SUBMISSION = {ordinal, 0};
        IN_SUBMISSION.second += 1;
        in_submission = IN_SUBMISSION.second - 1;
    }
    std::vector<Exec> execs;
    {
        std::lock_guard g(PENDING_LOCK);
        const auto it = PENDING.find(list_id);
        if (it == PENDING.end()) return;
        execs = std::move(it->second);
        PENDING.erase(it);
    }
    const uint64_t frame = frames_presented() + 1;
    const auto folder = session_folder();
    for (Exec& e : execs) {
        e.submission = ordinal;
        e.in_submission = in_submission;
        e.frame = frame;
        for (ConstRange& k : e.consts) {
            std::vector<uint8_t> now(k.size, 0);
            if (vicious_gpu_titlemem_read_title(reinterpret_cast<const uint8_t*>(size_t(k.address)), now.data(),
                                                now.size()) != 0) {
                k.submit = std::move(now);
            } else {
                k.submit.reset();
            }
        }
        // A toggle's execution after its session ended goes with the ring's.
        e.toggle = e.toggle && folder.has_value();
    }
    if (folder) {
        with_alloc([&](Alloc& a) {
            const auto set = [&](const Dest& d) {
                if (d.ring || d.chunk >= a.chunks.size()) return;
                for (Entry& entry : a.chunks[d.chunk].entries)
                    if (entry.offset == d.offset) {
                        entry.ordinal = ordinal;
                        entry.path = *folder / std::format("f{}-{}", frame, entry.tail);
                        return;
                    }
            };
            for (const Exec& e : execs) {
                for (const TexCopy& t : e.copies)
                    if (t.outcome.got == Got::Copied) set(t.outcome.dest);
                for (const ConstRange& k : e.consts)
                    if (k.card) set(*k.card);
            }
        });
    }
    std::lock_guard g(FRAMES_LOCK);
    for (Exec& e : execs) {
        Frame& f = frame_in(e.toggle ? FRAMES.toggle : FRAMES.ring, frame);
        if (e.full) {
            f.execs.push_back(std::move(e));
        } else {
            const auto c = std::find_if(f.counted.begin(), f.counted.end(),
                                        [&](const Counted& c) { return c.program == e.program; });
            if (c != f.counted.end()) {
                c->n += 1;
                c->last = ordinal;
            } else {
                f.counted.push_back({std::move(e.program), 1, ordinal, ordinal});
            }
        }
    }
    while (FRAMES.ring.size() > RING_FRAMES + 1) FRAMES.ring.pop_front();
}

// The submission ordinal at the title's present, before the host's.
std::atomic<uint64_t> PRESENT_AT{0};

// After the title's present of `frame` and the host's: the frame's
// ordinals, the flash detector, the keys, a save, the toggle's frames.
void presented(uint64_t frame) {
    const Config* c = config();
    if (!c) return;
    const uint64_t host_present = host_started();
    {
        std::lock_guard g(FRAMES_LOCK);
        Frame& f = frame_in(TOGGLE.load(RELAXED) ? FRAMES.toggle : FRAMES.ring, frame);
        f.present = PRESENT_AT.load(RELAXED);
        f.host_present = host_present;
        // Also where no watched execution is submitted (submitted trims too):
        // the ring holds the frames kept and the one in hand.
        while (FRAMES.ring.size() > RING_FRAMES + 1) FRAMES.ring.pop_front();
    }
    // What was left on lists never submitted.
    {
        std::lock_guard g(PENDING_LOCK);
        uint64_t lost = 0;
        for (auto it = PENDING.begin(); it != PENDING.end();) {
            const bool old = it->second.empty() || it->second.back().record_frame + GIVE_UP < frame;
            if (old) {
                lost += it->second.size();
                it = PENDING.erase(it);
            } else {
                ++it;
            }
        }
        add(at::PENDING_LOST, lost);
    }
    if (TOGGLE_ASKED.exchange(false, RELAXED)) {
        if (TOGGLE.load(RELAXED)) {
            toggle_off(frame, "F8");
        } else {
            toggle_on(*c, frame);
        }
    }
    if (c->flash)
        if (const auto flash = flash_poll()) {
            TRIGGERS[0].fetch_add(1, RELAXED);
            trigger(frame,
                    std::format("a flash in frame {} ({} blocks, score {:.3f}), found at the present of frame {}",
                                flash->frame, flash->blocks, flash->score, frame),
                    flash->frame);
        }
    if (TOGGLE.load(RELAXED)) {
        close_toggle_frames(frame);
        if (SESSION_WRITTEN.load(RELAXED) > c->session_cap)
            toggle_off(frame, "the session's bytes on disk reached VICIOUS_RECORD_TOGGLE_GB");
    }
}

// ----------------------------------------------------------------------------
// The report

// The report's line, per frame.
void line(double frames) {
    const Config* c = config();
    if (!c) return;
    uint64_t n[at::N];
    for (size_t i = 0; i < at::N; ++i) n[i] = COUNTS[i].exchange(0, RELAXED);
    const auto f = [&](size_t i) { return double(n[i]) / frames; };
    const uint64_t waiting = with_alloc([](Alloc& a) {
        uint64_t w = 0;
        for (const Chunk& ch : a.chunks)
            if (ch.busy && ch.sealed) w += ch.used;
        return w;
    });
    constexpr double MIB = double(1 << 20);
    logf(Level::Debug, TARGET,
         "  pass recorder, per frame: {:.1f} watched executions, {:.1f} in full, {:.1f} counted only; texture copies "
         "{:.1f} ({:.1f} MiB), refused {:.2f} at the frame's cap, {:.2f} for room, {:.2f} while saving, {:.2f} the list "
         "had no use of, {:.2f} multisampled or other, {:.2f} dropped with their frame; {:.1f} inputs copied before this "
         "frame, {:.1f} asset textures copied before this session; constant ranges {:.1f} ({:.2f} over the cap, {:.2f} "
         "cut short), {:.1f} read on the card, {:.1f} not; ring {:.1f} MiB a frame of {} MiB; {:.2f} executions on "
         "lists never submitted; flash detector: {:.2f} frames read, {:.2f} with no free slot, largest score {:.3f}; "
         "triggers since the start: {} flashes, {} not saved, {} saves written; toggle {}: {:.2f} frames closed, {} "
         "dropped, {:.1f} MiB queued to the writer and {:.1f} written, backlog {:.1f} MiB, {:.2f} copies lost",
         f(at::WATCHED), f(at::FULL), f(at::COUNTED), f(at::COPIES), f(at::COPY_BYTES) / MIB, f(at::CAP), f(at::ROOM),
         f(at::FROZEN), f(at::STATE), f(at::KIND), f(at::DROPPED), f(at::SAME), f(at::ASSET), f(at::CONSTS),
         f(at::CONSTS_CAP), f(at::CONSTS_CUT), f(at::CARD), f(at::CARD_NONE), f(at::RING_BYTES) / MIB, c->ring >> 20,
         f(at::PENDING_LOST), f(at::ROWS), f(at::ROWS_BUSY), std::bit_cast<float>(BEST.exchange(0, RELAXED)),
         TRIGGERS[0].load(RELAXED), TRIGGERS[1].load(RELAXED), TRIGGERS[2].load(RELAXED),
         TOGGLE.load(RELAXED) ? "on" : "off", f(at::TOGGLE_FRAMES), n[at::TOGGLE_DROPPED], f(at::QUEUED_BYTES) / MIB,
         f(at::WRITTEN_BYTES) / MIB, double(QUEUED.load(RELAXED) + waiting) / MIB, f(at::LOST));
}

}  // namespace

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

extern "C" {

// ---- the C exports (passrec) ----

int32_t vicious_gpu_passrec_on(void) { return on() ? 1 : 0; }

// The recorder's key was pressed (F8): start or stop continuous recording.
void vicious_gpu_passrec_key(void) { TOGGLE_ASKED.store(true, RELAXED); }

void* vicious_gpu_passrec_begin(const vicious_gpu_passrec_stage* stages, size_t n, int32_t* full) {
    std::vector<Stage> s;
    s.reserve(n);
    for (size_t i = 0; i < n; ++i)
        s.push_back({std::string_view(reinterpret_cast<const char*>(stages[i].stage), stages[i].stage_len),
                     std::string_view(reinterpret_cast<const char*>(stages[i].hash), stages[i].hash_len)});
    Begun* b = begin_exec(s);
    *full = b && b->full ? 1 : 0;
    return b;
}

void* vicious_gpu_passrec_before(const vicious_gpu_host_list* list, void* begun, const uint8_t* what, size_t what_len,
                                 const vicious_gpu_passrec_named* named, size_t n, const size_t* targets,
                                 size_t targets_n, size_t depth, int32_t depth_written) {
    std::unique_ptr<Begun> b(static_cast<Begun*>(begun));
    if (!b) return nullptr;
    std::vector<Named> views;
    views.reserve(n);
    for (size_t i = 0; i < n; ++i)
        views.push_back({std::string_view(reinterpret_cast<const char*>(named[i].stage), named[i].stage_len),
                         named[i].slot, named[i].entry, named[i].view});
    return before(HostList::of(list), *b, std::string(reinterpret_cast<const char*>(what), what_len), views,
                  std::vector<size_t>(targets, targets + targets_n), depth, depth_written != 0);
}

void vicious_gpu_passrec_after(const vicious_gpu_host_list* list, void* token) {
    std::unique_ptr<Token> t(static_cast<Token*>(token));
    if (t) after(HostList::of(list), *t);
}

// The title's clear of `resource` on list `list_id` (`what`: its value and
// rectangles), a line among the list's recorded executions with no copy and
// no constants. A texture a watched execution reads may have been written
// by none of them: a clear between two of them is the write the copies
// cannot show, and its line places it.
void vicious_gpu_passrec_clear(uint64_t list_id, size_t resource, const uint8_t* what, size_t what_len) {
    if (!on()) return;
    Exec exec;
    exec.id = NEXT.fetch_add(1, RELAXED);
    exec.program = std::format("clear:{:#x}", resource);
    exec.what = std::string(reinterpret_cast<const char*>(what), what_len);
    exec.list = list_id;
    exec.record_frame = frames_presented() + 1;
    exec.toggle = TOGGLE.load(RELAXED);
    exec.full = true;
    pend(std::move(exec));
}

void vicious_gpu_passrec_submitted(uint64_t list_id) { submitted(list_id); }

// The title's frame heaps flipped (heapfeed_flipped).
void vicious_gpu_passrec_flip(void) {
    if (!on()) return;
    const uint64_t ordinal = host_started();
    const uint64_t frame = frames_presented() + 1;
    std::lock_guard g(FRAMES_LOCK);
    frame_in(TOGGLE.load(RELAXED) ? FRAMES.toggle : FRAMES.ring, frame).flips.push_back(ordinal);
}

// At the title's present, before anything of it is sent.
void vicious_gpu_passrec_present_begins(void) {
    if (on()) PRESENT_AT.store(host_started(), RELAXED);
}

void vicious_gpu_passrec_presented(uint64_t frame) { presented(frame); }

int32_t vicious_gpu_passrec_rows(void* list, void* texture, uint64_t frame) {
    return rows(static_cast<ID3D12GraphicsCommandList*>(list), static_cast<ID3D12Resource*>(texture), frame) ? 1 : 0;
}

// The present list rows recorded into was sent: `flown`, the submission it
// flies as, or 0 if it was run and waited for.
void vicious_gpu_passrec_rows_sent(int32_t recorded, uint64_t flown) {
    if (!recorded) return;
    std::lock_guard g(ROWS_LOCK);
    if (ROWS.last) {
        ROWS.slots[*ROWS.last].ordinal = flown != 0 ? flown : std::max<uint64_t>(host_started(), 1);
        ROWS.last.reset();
    }
}

void vicious_gpu_passrec_line(double frames) { line(frames); }

}  // extern "C"

#else  // VICIOUS_DIAGNOSTICS

// The release build has no recorder; the input's F8 still asks its key path.
extern "C" void vicious_gpu_passrec_key(void) {}
extern "C" int32_t vicious_gpu_passrec_on(void) { return 0; }

#endif  // VICIOUS_DIAGNOSTICS
