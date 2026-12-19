// The graphics layer's pipeline modules (cpp\gpu\pipeline\): what they share
// and what each gives the others. This part: the shader cache, the driver's
// shader cache views, the constants check (diagnostics), shader
// replacement's calls and the RAM manager with its spill files. The
// pipelines' own sections follow theirs.
#pragma once

#include <windows.h>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <format>
#include <functional>
#include <initializer_list>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <d3d12.h>

#include "bridge/gpu.h"
#include "bridge/gpumem.h"
#include "bridge/gpupipeline.h"
#include "gpu/common.h"
#include "gpu/resource/resource.h"
#include "shader/emit/emit.h"
#include "shader/emit/sites.h"
#include "shader/resource/resource.h"
#include "shader/native/native.h"

namespace vicious::gpu::pipeline {

using vicious::gpu::enabled;
using vicious::gpu::env;
using vicious::gpu::env_set;
using vicious::gpu::Level;
using vicious::gpu::log;
using vicious::gpu::logf;

using HostShader = vicious::shader::emit::HostShader;

// ---- what the pipeline files share ----

// UTF-16 to UTF-8, each unpaired surrogate as U+FFFD.
std::string utf8_lossy(std::wstring_view text);
// A path as the log prints it.
inline std::string display(const std::filesystem::path& p) { return utf8_lossy(p.native()); }
// An OS error as the log prints it: "<message> (os error N)".
std::string os_error_text(uint32_t code);
// A text quoted and escaped, as the log prints a text field.
std::string debug_str(std::string_view text);
// An environment variable's value as the system holds it (UTF-16); nullopt
// when unset.
std::optional<std::wstring> env_os(std::string_view name);
// A number as a switch value is read (digits, an optional leading +).
std::optional<uint64_t> parse_u64(std::string_view text);
// The text with ASCII white space taken off both ends (str::trim on the
// switches' values).
std::string_view trim(std::string_view text);
// Raises a to v when v is larger (fetch_max), lowers it when smaller (fetch_min).
uint64_t atomic_raise(std::atomic<uint64_t>& a, uint64_t v);
uint64_t atomic_lower(std::atomic<uint64_t>& a, uint64_t v);
// Starts `f` on a thread named `name` (std::thread::Builder's name); false
// with the error's text when it could not be made.
bool spawn(const char* name, void (*f)(), std::string* error = nullptr);
// The BLAKE3 of `bytes` (third_party\blake3).
std::array<uint8_t, 32> blake3_hash(std::span<const uint8_t> bytes);
inline void on_exit(void (*f)()) { vicious_gpu_on_exit(f); }

// ---- shader_cache (shader_cache.cpp) ----

// Keeps translated shaders in `dir` from now on.
void shader_cache_use_shader_cache(const std::filesystem::path& dir);
// Shaders found in the cache and translated since the start.
std::pair<uint64_t, uint64_t> shader_cache_counts();
// What identifies this translator: the BLAKE3 of its sources, of the
// shader cache's own source text (the entries' encoding), of the package
// version, and of the translation settings it runs with (the loop limit, the
// view heap's null slot and the end of the title's slots there, the clean-up
// passes, and every VICIOUS_ switch a translation reads).
const std::array<uint8_t, 32>& shader_cache_translator();
// The entry named by `key` (32 bytes) in the packed shaders of the cache folder
// `root` (shader_pack.cpp); empty when there is no pack or it holds none.
std::span<const uint8_t> shader_pack_find(const std::filesystem::path& root, const uint8_t* key);
// The translation of a console shader container, from the cache when
// there is one; false with `error` set when it does not translate.
bool shader_cache_host_shader(std::span<const uint8_t> container, HostShader& out, std::string& error);
// The quad mask variant of a pixel program's translation, from the cache
// when there is one: an entry of its own, beside the program's translation.
bool shader_cache_host_shader_quad_masked(std::span<const uint8_t> container, HostShader& out, std::string& error);
// The entry encoding (VSH1): little-endian words and length-prefixed lists.
// Without `with_code` the code is left out (an empty code list).
std::vector<uint8_t> shader_cache_encode(const HostShader& s, bool with_code = true);
std::optional<HostShader> shader_cache_decode(std::span<const uint8_t> bytes);

// ---- drivercache (drivercache.cpp) ----

// For the RAM account: views, mapped bytes, resident at the last look,
// taken out since the start, back since; nullopt before a look.
std::optional<std::array<uint64_t, 5>> drivercache_figures();
// Whether a mapped file is the driver's shader cache, by its path as the
// system gives it (\Device\HarddiskVolumeN\...\NVIDIA\DXCache\x.nvph).
// Inline: the checks of tests\gpu\ read it without the library.
inline bool drivercache_is_driver_cache(std::wstring_view path) {
    std::wstring lower(path);
    for (auto& c : lower) {
        if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a');
    }
    return lower.find(L"\\nvidia\\dxcache\\") != std::wstring::npos;
}
// Starts the thread once, if the switch asks (ramacct's second).
void drivercache_start();
// The views of the driver's shader cache in the process: base and length.
std::vector<std::pair<size_t, size_t>> drivercache_find();
// Bytes of [base, base + len) in the working set.
uint64_t drivercache_resident(size_t base, size_t len);
// Takes [base, base + len) out of the working set; the pieces skipped
// (must be 0).
uint64_t drivercache_take_out(size_t base, size_t len);

// ---- memman: the RAM manager's bytes (memman.cpp, spill.cpp) ----

// What the bytes are (memman::Kind).
enum class MemKind : size_t {
    // A shader container the title gave (a pipeline's Shader).
    Container = 0,
    // The host code (DXIL) of a translation (a pipeline's Translated).
    Dxil = 1,
};
// The spill pack's name for the kind.
const char* mem_kind_ext(MemKind kind);
// The kind's name as the log prints it.
const char* mem_kind_name(MemKind kind);

// Bytes shared by count: made whole, never changed,
// freed with the last count.
class SharedBytes {
public:
    // One count, the caller's.
    static SharedBytes* make(std::vector<uint8_t> bytes) { return new SharedBytes(std::move(bytes)); }
    void retain() { refs_.fetch_add(1, std::memory_order_relaxed); }
    void release() {
        if (refs_.fetch_sub(1, std::memory_order_acq_rel) == 1) delete this;
    }
    // The counts held now.
    size_t count() const { return refs_.load(std::memory_order_acquire); }
    std::span<const uint8_t> bytes() const { return bytes_; }

private:
    explicit SharedBytes(std::vector<uint8_t> bytes) : bytes_(std::move(bytes)) {}
    std::atomic<size_t> refs_{1};
    std::vector<uint8_t> bytes_;
};

// Bytes borrowed (switch off) or shared (switch on); both read as a span.
class Code {
public:
    Code() = default;
    static Code borrowed(std::span<const uint8_t> bytes) {
        Code c;
        c.view_ = bytes;
        return c;
    }
    // Takes the count given.
    static Code shared(SharedBytes* counted) {
        Code c;
        c.shared_ = counted;
        c.view_ = counted->bytes();
        return c;
    }
    Code(Code&& o) noexcept : view_(std::exchange(o.view_, {})), shared_(std::exchange(o.shared_, nullptr)) {}
    Code& operator=(Code&& o) noexcept {
        if (this != &o) {
            if (shared_) shared_->release();
            view_ = std::exchange(o.view_, {});
            shared_ = std::exchange(o.shared_, nullptr);
        }
        return *this;
    }
    Code(const Code&) = delete;
    Code& operator=(const Code&) = delete;
    ~Code() {
        if (shared_) shared_->release();
    }
    const uint8_t* data() const { return view_.data(); }
    size_t size() const { return view_.size(); }
    bool empty() const { return view_.empty(); }
    std::span<const uint8_t> span() const { return view_; }
    // The count handed over (the seam), null for borrowed bytes.
    SharedBytes* into_shared() {
        view_ = {};
        return std::exchange(shared_, nullptr);
    }

private:
    std::span<const uint8_t> view_;
    SharedBytes* shared_ = nullptr;
};

// Why a release did not happen (spill::Skip).
enum class Skip : uint8_t {
    // A reader holds the slot's lock now.
    Busy,
    // A reader holds the bytes.
    Held,
    // Already let go.
    Out,
    // The spill file could not be written, or (verify) did not read back.
    File,
};

// Bytes the manager may let go and read again: a shared count behind a
// short lock, stamped at each read (last_s).
class Slot {
public:
    // `bytes` (its count taken), whose BLAKE3 is `key`.
    Slot(size_t len, const std::array<uint8_t, 32>& key, SharedBytes* bytes);
    ~Slot();
    Slot(const Slot&) = delete;
    Slot& operator=(const Slot&) = delete;

    uint64_t len() const { return len_; }
    // Seconds since the start at its last read.
    uint32_t last_s() const { return last_.load(std::memory_order_relaxed); }
    // Whether the bytes are in memory now (a slot being read counts in).
    bool resident();
    // The manager's worker only: the bytes written to their spill file (if
    // not there yet; verify reads it back and checks it) and let go. True
    // with the bytes let go in `released`; false with why not in `why`.
    bool release(MemKind kind, bool verify, uint64_t& released, Skip& why);
    // The bytes, read back from the spill file first if they were let go.
    Code get(MemKind kind);

private:
    size_t len_;
    std::array<uint8_t, 32> key_;
    std::mutex lock_;
    // Under lock_; null once let go.
    SharedBytes* bytes_;
    // Seconds since the start (memman_now_s) at the last read, and at the
    // last release (0: never let go).
    std::atomic<uint32_t> last_;
    std::atomic<uint32_t> out_at_{0};
};

// Bytes kept for the run, which the manager may let go and read again.
// With VICIOUS_MEM unset they are a plain vector, read by borrow: nothing
// differs from before. With it set (any mode) they are in a Slot; in
// verify and 1 the manager's worker may write them to a spill file keyed by
// their BLAKE3 and drop them (Slot::release); the next read, on whatever
// thread asks, reads the file back and checks its BLAKE3 against the key
// before anything uses it (get).
//
// A release never takes bytes a reader holds: the worker only try-locks the
// slot, and lets the bytes go only while the slot's count is the only one
// (a reader takes a count under the lock, so none can appear meanwhile).
class Spillable {
public:
    // Empty.
    Spillable() = default;
    // `bytes` whose BLAKE3 is `key`.
    static Spillable keyed(std::vector<uint8_t> bytes, const std::array<uint8_t, 32>& key);
    // `bytes`, keyed by their BLAKE3 when they go in a slot.
    static Spillable make(std::vector<uint8_t> bytes);
    Spillable(Spillable&&) noexcept = default;
    Spillable& operator=(Spillable&&) noexcept = default;

    size_t len() const { return slot_ ? size_t(slot_->len()) : fixed_.size(); }
    bool is_empty() const { return len() == 0; }
    // For the manager: the slot, when the bytes may be let go.
    Slot* slot() const { return slot_.get(); }
    // The fixed bytes (none with a slot).
    std::span<const uint8_t> fixed() const { return fixed_; }
    // The bytes; read back from the spill file first if they were let go
    // (counted; on a frame thread counted apart, must be 0 in practice for
    // containers). If the file cannot be read or its bytes are not the ones
    // let go, the reader gets no bytes (counted, must be 0) and the next
    // read tries again.
    Code get(MemKind kind) const;

private:
    std::vector<uint8_t> fixed_;
    std::unique_ptr<Slot> slot_;
};

// Whether shader bytes are kept in slots (any mode on).
bool memman_tracks();
// Seconds since the start, from 1.
uint32_t memman_now_s();
// Starts the worker once, if VICIOUS_MEM asks (ramacct's second).
void memman_start();

// A part of a kept shader the manager may let go, with what keeps its slot
// alive (the shader that holds it).
struct MemPart {
    std::shared_ptr<const void> holder;
    Slot* slot = nullptr;
    MemKind kind = MemKind::Container;
    // The part: 0 the container, 1 the translation's host code, 2 the quad
    // mask variant's.
    size_t index = 0;
};
// For the manager: every part of every shader kept (the pipelines'
// mem_shaders and Shader::mem_parts), without waiting for the shader
// table: false while it is held (pipeline.cpp).
bool pipeline_mem_parts(std::vector<MemPart>& out);

// spill's counts, by kind (spill_stats).
constexpr size_t S_RELEASED = 0;
constexpr size_t S_RELEASED_BYTES = 1;
constexpr size_t S_RESTORED = 2;
constexpr size_t S_RESTORED_BYTES = 3;
constexpr size_t S_RESTORE_US = 4;
constexpr size_t S_RESTORE_US_MAX = 5;
constexpr size_t S_WITHIN_30S_BYTES = 6;
// Restores on a frame thread (records, renders or submits the title's frames).
constexpr size_t S_ON_FRAME = 7;
// Restores on any thread but the manager's.
constexpr size_t S_OFF_WORKER = 8;
// MUST BE ZERO: the file's bytes were not the ones let go.
constexpr size_t S_DIFFER = 9;
// MUST BE ZERO: a read after a release that got no bytes (no file).
constexpr size_t S_NO_RESTORE = 10;
// MUST BE ZERO: let go while another holder had the bytes.
constexpr size_t S_HELD_AT_RELEASE = 11;
// Releases not done because a reader held the bytes.
constexpr size_t S_SKIP_HELD = 12;
// Items written to the pack; writes that failed or (verify) did not read
// back as written.
constexpr size_t S_FILES = 13;
constexpr size_t S_FILE_BAD = 14;
constexpr size_t S_N = 15;

std::array<uint64_t, S_N> spill_stats(MemKind kind);
void spill_count(MemKind kind, size_t i, uint64_t n);
// The calling thread is the manager's worker.
void spill_worker_thread();
// At the start: spill folders of earlier runs (one game at a time) removed;
// the run's made. Its path, nullopt when it could not be made.
std::optional<std::string> spill_prepare();
// At exit: the packs closed and the run's spill folder removed.
void spill_clean();
// The bytes in their pack (appended unless there); verify: read back and
// checked. Worker only (the only writer).
bool spill_write(MemKind kind, const std::array<uint8_t, 32>& key, std::span<const uint8_t> bytes, bool verify);
// The bytes read back from their pack and checked against their key; null
// (counted) when they cannot be had.
SharedBytes* spill_restore(MemKind kind, const std::array<uint8_t, 32>& key, size_t len, uint32_t out_at);

// ---- constcheck (constcheck.cpp, diagnostics) ----

#ifdef VICIOUS_DIAGNOSTICS
// The ranges of constants a list reads in the heap view since its reset,
// and what they held when it was submitted.
class Held {
public:
    Held() = default;
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;

    // A bind of `pipeline` names `size` bytes of constants at `address` in
    // the heap view.
    void note(uint64_t address, uint32_t size, size_t pipeline);
    // At the list's submission: the ranges' bytes as they are now.
    void take();
    // Once the list has run: each range's bytes now against those of the
    // submission.
    void compare();
    // At the list's reset.
    void reuse();

private:
    struct Range {
        uint64_t address;
        uint32_t size;
        size_t pipeline;
    };
    struct Hash {
        size_t operator()(const std::pair<uint64_t, uint32_t>& k) const {
            return size_t((k.first * 0x9E3779B97F4A7C15ull) ^ (uint64_t(k.second) << 1));
        }
    };
    // The first address and the end of the ranges together.
    std::pair<uint64_t, uint64_t> span() const;
    // Address, bytes, and the pipeline of the bind that named it first.
    std::vector<Range> ranges_;
    std::unordered_set<std::pair<uint64_t, uint32_t>, Hash> seen_;
    // The ranges' bytes at the submission, one after the other in the order
    // of ranges_; empty if they were not read.
    std::vector<uint8_t> bytes_;
    // The frame and the time of the submission.
    std::optional<std::pair<uint64_t, std::chrono::steady_clock::time_point>> taken_;
};

// Where a stage reads a view: the stage, the table's root parameter, the
// view's dword in the table.
struct ConstPlace {
    size_t stage;
    uint8_t slot;
    uint32_t dword;
    bool operator==(const ConstPlace&) const = default;
};
// Names the stage's program, asked only when a line says it.
using ProgramName = std::string (*)(void* ctx);
// A bind's constant view in the heap view (`size` bytes at `address`) that
// its stage reads (`place`) up to byte `end` at offsets fixed in its code
// and `computed` times at offsets the code computes (HostShader's
// constant_reads): counted, and said once per place if a read can pass the
// size. `program` names the stage.
void constcheck_read_past(ConstPlace place, uint64_t address, uint32_t size, uint32_t end, uint32_t computed,
                          ProgramName program, void* ctx);
template <class F>
void constcheck_read_past(ConstPlace place, uint64_t address, uint32_t size, uint32_t end, uint32_t computed,
                          F&& program) {
    using Fn = std::remove_reference_t<F>;
    constcheck_read_past(
        place, address, size, end, computed, [](void* ctx) -> std::string { return (*static_cast<Fn*>(ctx))(); },
        const_cast<void*>(static_cast<const void*>(&program)));
}
// The report's line, per frame.
void constcheck_line(double frames);
#endif

// ---- shader_replace (shader_replace.cpp): the translator's replacements ----

// Reads the folder, once; the error, which names the folders looked for.
std::optional<std::string> shader_replace_open();
// What identifies the replacements a run would use.
std::array<uint8_t, 32> shader_replace_fingerprint();
// Puts the replacement for program `hash` of `stage` in place of `host`'s
// code; the file's path when it did.
std::optional<std::filesystem::path> shader_replace_apply(std::string_view hash, std::string_view stage, HostShader& host);
// Program `hash` of `stage` does not translate: said if the folder has a
// replacement for it.
void shader_replace_untranslated(std::string_view hash, std::string_view stage);
// For the translated program of `container`, which does not translate, the
// interface its replacement's .interface file asks for.
std::optional<HostShader> shader_replace_without_translation(std::span<const uint8_t> container, std::string_view hash,
                                                            std::string_view stage);
// Whether the replacement in use for program `hash` picks structures from
// the view heap.
bool shader_replace_heap_structures(std::string_view hash);
// The structure views the replacements' `from` lines take theirs from, by
// index: (program hash, view k). A dispatch of such a program notes the title
// structure its view k named (draw's structure_noted), and a `from` view
// binds the last one noted.
std::vector<std::pair<std::string, uint8_t>> shader_replace_structure_sources();
// The root parameter a `from` view carries in place of a real one.
inline constexpr uint8_t SHADER_REPLACE_FROM_SLOT = 255;
// Whether a replacement for program `hash` was not used this run, not being this build's.
bool shader_replace_refused(std::string_view hash);
// Programs replaced, files refused, files for programs that do not translate.
std::array<uint64_t, 3> shader_replace_counts();
#ifdef VICIOUS_DIAGNOSTICS
// The diagnostics report's line.
void shader_replace_report();
#endif


// ======== the pipelines: pipeline.cpp, host.cpp, make.cpp, first.cpp,
// warm.cpp, blobs.cpp, created.cpp, index.cpp, shapes.cpp ========

// Microseconds since the first call.
inline uint64_t now_us() {
    static const auto epoch = std::chrono::steady_clock::now();
    return uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - epoch).count());
}
// Frames begun so far (frame waits that ended).
inline uint64_t frame_now() {
    return std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(std::memory_order_relaxed);
}
// Starts `f` on a thread named `name`; false with the error's text when it
// could not be made.
bool spawn_fn(std::string name, std::function<void()> f, std::string* error);
// Lowercase hex digits of `bytes`.
std::string hex(std::span<const uint8_t> bytes);
// A file's bytes; false with the system's error code.
bool read_file(const std::filesystem::path& path, std::vector<uint8_t>& out, uint32_t* error);
// Writes `parts` one after the other into a new (or emptied) file.
bool write_file(const std::filesystem::path& path, std::initializer_list<std::span<const uint8_t>> parts,
                std::string& error);
// Renames `from` over `to`.
bool rename_file(const std::filesystem::path& from, const std::filesystem::path& to, std::string& error);

// A value set once, read without a lock after.
template <typename T>
class OnceCell {
public:
    OnceCell() = default;
    OnceCell(const OnceCell&) = delete;
    OnceCell& operator=(const OnceCell&) = delete;
    const T* get() const { return ready_.load(std::memory_order_acquire) ? &*value_ : nullptr; }
    template <typename F>
    const T& get_or_init(F&& f) const {
        std::call_once(once_, [&] {
            value_.emplace(f());
            ready_.store(true, std::memory_order_release);
        });
        return *value_;
    }
    // Sets it unless it is set; whether this did.
    bool set(T v) const {
        bool done = false;
        std::call_once(once_, [&] {
            value_.emplace(std::move(v));
            ready_.store(true, std::memory_order_release);
            done = true;
        });
        return done;
    }

private:
    mutable std::once_flag once_;
    mutable std::optional<T> value_;
    mutable std::atomic<bool> ready_{false};
};

// A descriptor range a program reads, as the translator's facts give it.
struct UsedResource {
    // 0 SRV, 1 sampler, 2 CBV, 3 UAV, 4 + n another (n a byte).
    uint32_t kind = 0;
    // 0 constants, 1 descriptor, 2 table, 3 immediate sampler, 4 resource
    // heap, 5 sampler heap, 6 + x another.
    uint32_t root = 0;
    uint32_t table_offset_dwords = 0;
    // Shader register of the first descriptor read.
    uint32_t lower_bound = 0;
    uint32_t stride = 0;
    // Size of the descriptor (4 or 8).
    uint8_t dwords = 0;
    uint8_t user_data = 0;
    uint8_t slot = 0;

    static UsedResource of_row(const uint32_t w[8]) {
        UsedResource u;
        u.kind = w[0] < 4 ? w[0] : 4 + ((w[0] - 4) & 0xff);
        u.root = w[1];
        u.table_offset_dwords = w[2];
        u.lower_bound = w[3];
        u.stride = w[4];
        u.dwords = uint8_t(w[5]);
        u.user_data = uint8_t(w[6]);
        u.slot = uint8_t(w[7]);
        return u;
    }
    std::array<uint32_t, 8> row() const {
        return {kind, root, table_offset_dwords, lower_bound, stride, dwords, user_data, slot};
    }
};
inline constexpr uint32_t ROOT_TABLE = 2;
// A table entry no range names.
inline constexpr uint32_t NO_KIND = UINT32_MAX;

// A translated program and what the layer reads of its console program.
struct Translated {
    HostShader host;
    // The console resources the translated program reads.
    std::vector<UsedResource> used;
    // Whether its code can store to buffers, to buffers through an address
    // read from memory, and to images (no facts: all set).
    bool stores = true;
    bool stores_by_address = true;
    bool stores_images = true;
    // A compute program's thread group.
    std::optional<std::array<uint32_t, 3>> threads;
    // Taken from a replacement shader's file.
    bool replaced = false;
    // The host code once sealed while the RAM manager tracks shaders (empty
    // otherwise: the code stays in `host`).
    Spillable code;

    Code dxil() const;
    void seal();
};

// A shader container the title gave, shared by content and translated once,
// on first use.
struct Shader {
    const char* stage = "";
    // The first 16 hex digits of its BLAKE3.
    std::string hash;
    // Part of the title's culling chain, by its program's name (cullfirst).
    bool cull = false;
    // Hydrogen phase 8.7i: the part its program plays for the mirror's
    // indirect light, by its name (MIRROR_*; draw/mirrorlight.cpp).
    uint8_t mirror = 0;
    Spillable container;
    mutable OnceCell<std::optional<Translated>> translated_;
    mutable OnceCell<std::optional<Translated>> quad_;

    const Translated* translated() const;
    // A pixel program's quad mask variant (none for other stages).
    const Translated* quad_translated() const;
    // The parts the RAM manager may let go: the container, the
    // translation's host code, the quad mask variant's.
    std::array<std::optional<std::pair<MemKind, Slot*>>, 3> mem_parts() const;
};
using ShaderRef = std::shared_ptr<Shader>;

// A vertex input element of a graphics pipeline.
struct Input {
    uint32_t slot = 0;
    uint32_t offset = 0;
    uint32_t format = 0;
    bool per_instance = false;
};

// The graphics state of a stream, as the host pipeline is made from it.
struct GraphicsState {
    D3D12_BLEND_DESC blend;
    uint32_t sample_mask;
    D3D12_RASTERIZER_DESC rasterizer;
    D3D12_DEPTH_STENCIL_DESC depth;
    bool depth_bounds;
    // The input elements, their names in `names` (input_descs points them).
    std::vector<D3D12_INPUT_ELEMENT_DESC> inputs;
    std::vector<std::string> names;
    D3D12_INDEX_BUFFER_STRIP_CUT_VALUE strip_cut;
    D3D12_PRIMITIVE_TOPOLOGY_TYPE topology;
    D3D12_RT_FORMAT_ARRAY targets;
    DXGI_FORMAT depth_format;
    DXGI_SAMPLE_DESC samples;

    GraphicsState();
    // Takes in a subobject of a stream (its type at `at`, its data at +4);
    // whether it is one this state reads.
    bool read(uint32_t kind, const uint8_t* at);
    // The state as the keys and blob names on disk hold it.
    std::string describe() const;
    bool has_inputs() const { return !inputs.empty(); }
    // The targets it draws to: their formats and the depth format.
    std::string target_set() const;
    // A pass over the screen: no input, no depth, targets, triangles.
    bool screen_pass() const;
    D3D12_DEPTH_STENCIL_DESC1 depth1() const;
    // The input slots its elements read, as bits.
    uint32_t slots() const;
    std::vector<Input> elements() const;
    std::vector<D3D12_INPUT_ELEMENT_DESC> input_descs() const;
};

// A descriptor table of a stage's root signature, as draws fill it.
struct TablePlan {
    uint8_t slot = 0;
    std::vector<UsedResource> used;
    // Each entry's kind (NO_KIND: none), and the named ones as bits.
    std::vector<uint32_t> named;
    std::vector<uint64_t> named_bits;
    std::vector<vicious::shader::resource::RootIndexedView> indexed;
    std::vector<uint32_t> halves;
    std::vector<uint32_t> half_dwords;
    std::vector<uint64_t> slot_bits;
    bool every_slot = false;
    // dword, end, computed.
    std::vector<std::array<uint32_t, 3>> constant_reads;
};

// What a stage's draws bind, worked out once from its translation.
struct Plan {
    bool lists = false;
    bool memory = false;
    bool structures = false;
    uint64_t biased[4] = {};
    std::array<std::optional<std::pair<uint8_t, uint32_t>>, vicious::shader::emit::sites::RTAS_VIEWS> structure_user;
    std::vector<UsedResource> table_used;
    std::vector<TablePlan> tables;

    static Plan of(const Translated& t);
    bool is_biased(uint8_t slot) const;
};

// A stage of a host pipeline.
struct Stage {
    ShaderRef shader;
    // Its user data's root parameter and dwords.
    std::optional<std::pair<uint32_t, uint32_t>> user_data;
    // Root descriptors: the program's slot and its root parameter.
    std::vector<std::pair<uint8_t, uint32_t>> root_cbvs;
    std::vector<std::pair<uint8_t, uint32_t>> root_srvs;
    std::vector<std::pair<uint8_t, uint32_t>> root_uavs;
    bool walks_listed = false;
    bool heap_structures = false;
    // It runs its program's quad mask variant.
    bool quad = false;
    Plan plan;

    const Translated& translated() const;
};

// A host pipeline and what its draws bind.
// Hydrogen phase 8.7i: the parts programs play for the mirror's indirect
// light (draw/mirrorlight.cpp), by name: draws the mirror's reflection into
// its G-buffer (PS_MirrorReflection...Deferred...), lights the reflection
// (PS_MIRROR_PBR_MATERIAL...), keeps the light visible surfaces send out
// (CS_CacheScreenSpaceRadiance...).
inline constexpr uint8_t MIRROR_GBUFFER = 1;
inline constexpr uint8_t MIRROR_LIGHT = 2;
inline constexpr uint8_t MIRROR_RADIANCE = 3;
uint8_t mirror_role_of_container(std::string_view stage, std::span<const uint8_t> bytes);

struct HostPipeline {
    bool compute = false;
    bool mesh = false;
    resource::Com<ID3D12PipelineState> pso;
    resource::Com<ID3D12RootSignature> root;
    std::vector<Stage> stages;
    uint32_t slots = 0;
    std::vector<Input> inputs;
    bool rects = false;
    // Its vertex replacement makes each rectangle from six triangle-list
    // vertices (replace::rects_six): no geometry stage, and its rectangle
    // draws go out six vertices a rectangle.
    bool rects_six = false;
    std::string name;
    std::string state;
    uint32_t samples = 1;
    uint32_t sample_mask = UINT32_MAX;
    bool quad_stage = false;

    HostPipeline() = default;
    HostPipeline(const HostPipeline&) = delete;
    HostPipeline& operator=(const HostPipeline&) = delete;
    // None if a shader does not translate or the host refuses it.
    static std::unique_ptr<HostPipeline> make(std::span<const ShaderRef> shaders, const GraphicsState* g, bool quad);
};

std::string f32_debug(float x);
std::string utf8_lossy_bytes(std::string_view bytes);
// A result code as the log prints it: "<message> (0xXXXXXXXX)".
std::string error_display(HRESULT code);
// "[vertex <hash>, pixel <hash>]".
std::string shaders_text(std::span<const ShaderRef> shaders);
// Pixel programs said by the UAV check (VICIOUS_PS_UAV_CHECK).
uint64_t host_ps_uav_programs();

// ---- make.cpp ----

inline constexpr uint8_t NOT_QUEUED = 0;
inline constexpr uint8_t QUEUED = 1;
inline constexpr uint8_t REQUESTED = 2;
inline constexpr uint8_t MAKING = 3;

// What a title pipeline's host pipeline is made from, and the host pipeline
// once made.
struct Pending {
    std::vector<ShaderRef> shaders;
    std::unique_ptr<GraphicsState> graphics;
    std::atomic<uint8_t> queue_state{NOT_QUEUED};
    // Made: the host pipeline, null if it cannot be made.
    OnceCell<std::unique_ptr<HostPipeline>> made;
    std::string key_;
    // The frame a draw or dispatch first asked for it (UINT64_MAX: none).
    std::atomic<uint64_t> asked{UINT64_MAX};
    // Made only for its blob and released: its first draw makes it.
    std::atomic<bool> warmed{false};
#ifdef VICIOUS_DIAGNOSTICS
    // Draws or dispatches dropped while it was made: count, first and last frame.
    std::mutex dropped_lock;
    std::optional<std::array<uint64_t, 3>> dropped;
#endif
    // A quad mask variant's pipeline.
    std::shared_ptr<Pending> base;
    // Handed to the urgent threads at a creation in play: kept when made.
    std::atomic<bool> wanted{false};
    // VICIOUS_FIRST_DRAW: created in play at (now_us), handed to the urgent
    // threads at, its sibling class, counted.
    std::atomic<uint64_t> created_in_play{UINT64_MAX};
    std::atomic<uint64_t> urgent_at{UINT64_MAX};
    std::atomic<uint8_t> sibling{UINT8_MAX};
    std::atomic<bool> first_counted{false};
    // VICIOUS_WARM: deferred, and the phase it was handed in.
    std::atomic<bool> deferred{false};
    std::atomic<uint8_t> later_phase{UINT8_MAX};

    static std::shared_ptr<Pending> create(std::vector<ShaderRef> shaders, std::unique_ptr<GraphicsState> graphics);
    static std::shared_ptr<Pending> quad_of(const std::shared_ptr<Pending>& base);
    const std::string& key() const { return key_; }
    bool computes() const;
    // Whether what a draw or dispatch with it writes would be lost for good
    // if dropped.
    bool lasting() const;
    // Its graphics state (a variant's: its base's).
    const GraphicsState* state() const;
    std::string named() const;
    void make_host();
};

struct MakeQueue {
    std::deque<std::shared_ptr<Pending>> queued;
    std::deque<std::shared_ptr<Pending>> requested;
    std::deque<std::shared_ptr<Pending>> urgent;

    std::shared_ptr<Pending> pop_urgent();
    // Whether it was added (true: newly queued); nothing if it was queued at
    // that priority or higher.
    std::optional<bool> push(const std::shared_ptr<Pending>& p, uint8_t priority);
    std::shared_ptr<Pending> pop();
};

extern std::mutex QUEUE_LOCK;
extern MakeQueue QUEUE;
extern std::atomic<uint64_t> HERE_NOW;
extern std::atomic<uint64_t> BUSY;
extern std::atomic<uint64_t> WORKERS;
extern std::atomic<bool> BULK_WARM_OVER;
// Translating (made here, waited for): ns since the start.
inline std::atomic<uint64_t> TRANSLATION_NS[2]{};

std::optional<std::string> make_entry_name(const Shader& s);
std::string make_key_of(std::span<const std::pair<std::string_view, std::string_view>> shaders,
                        const GraphicsState* graphics);
std::string make_key_of(std::span<const ShaderRef> shaders, const GraphicsState* graphics);
std::string make_quad_key(const std::string& key);
#ifdef VICIOUS_DIAGNOSTICS
void make_note_dropped(Pending& p);
std::optional<std::string> make_missing(const Pending& p);
#endif
uint64_t make_waiting();
const HostPipeline* make_ready(const std::shared_ptr<Pending>& p);
void make_feed_watchdog_at(size_t at);
uint64_t make_making_now();
std::pair<std::shared_ptr<Pending>, bool> make_shared_new(std::shared_ptr<Pending> p);
std::shared_ptr<Pending> make_shared_pending(std::shared_ptr<Pending> p);
std::shared_ptr<Pending> make_created(std::shared_ptr<Pending> fresh);
bool make_start_urgent(const std::shared_ptr<Pending>& p, bool at_creation);
std::shared_ptr<Pending> make_next_urgent();
std::condition_variable& make_urgent_signal();
void make_finished();
void make_start(const std::shared_ptr<Pending>& p, uint8_t priority);
uint64_t make_in_wait();
void make_render_phases_built();
std::pair<size_t, uint64_t> make_prepare(const std::function<void(uint64_t, uint64_t)>& progress);
std::pair<size_t, uint64_t> make_load_drawn(const std::function<void(uint64_t, uint64_t)>& progress);

bool keep_kept_at_warm(const std::string& key);
bool keep_on_list(const std::string& key);
size_t keep_drawn_listed();
void keep_first_draw(const std::string& key);
bool keep_unsaved();
void keep_save();
void keep_made_on_title(const std::string& key, bool warmed, std::chrono::steady_clock::duration took, uint64_t bytes);
void keep_kept(uint64_t bytes);
void keep_released(const std::string& key);
void keep_say(std::string_view at);

void bulk_pool(const char* pool, size_t threads);
void bulk_thread(const char* pool);

// ---- blobs.cpp ----

// What blobs_pipeline did on this thread since the last blobs_take_parts:
// what it found on disk for the last creation, and the times summed over
// its creations, in us.
struct BlobParts {
    // "blob", "no blob", "damaged", "refused" ("" if not called).
    const char* found = "";
    // The host's code for a refused blob.
    int32_t refused = 0;
    // The host gave no blob after a compile.
    bool empty_blob = false;
    uint64_t read_us = 0;
    uint64_t load_us = 0;
    uint64_t compile_us = 0;
    uint64_t get_blob_us = 0;
    // The blob's bytes (loaded with, or got after the compile).
    uint64_t bytes = 0;
    uint32_t calls = 0;
};

// Makes a pipeline: with its cached blob, or without (nullopt).
using BlobCreate = std::function<HRESULT(std::optional<std::span<const uint8_t>>, ID3D12PipelineState**)>;

extern std::atomic<uint64_t> BLOBS_MADE;
extern std::atomic<uint64_t> BLOBS_LOADED;
extern std::atomic<uint64_t> BLOBS_PASSED_OVER;

void blobs_use_pipeline_cache(std::filesystem::path dir);
const std::filesystem::path* blobs_dir();
const std::filesystem::path* blobs_entries();
void blobs_save_created();
void blobs_prepare_host();
void blobs_label(std::string text);
std::string blobs_removal_note();
std::string blobs_name(const char* kind, std::span<const uint8_t> root, std::span<const std::span<const uint8_t>> code,
                       const std::string& state);
std::unique_ptr<HostPipeline> blobs_unless_on_disk(bool warming, const std::function<std::unique_ptr<HostPipeline>()>& make,
                                                   bool& passed);
uint64_t blobs_take_blob_bytes();
BlobParts blobs_take_parts();
size_t blobs_calls_running();
bool blobs_passed_over();
bool blobs_pass_over_named(const std::string& name);
HRESULT blobs_pipeline(const std::string& name, const char* kind, const BlobCreate& create,
                       resource::Com<ID3D12PipelineState>& out);
void blobs_save_soon();
void blobs_drain();
void blobs_end();
#ifdef VICIOUS_DIAGNOSTICS
void blobs_report();
#endif

// ---- first.cpp ----

// What the other threads were doing in the host when a make began.
struct FirstBefore {
    size_t creations = 0;
    uint64_t workers = 0;
    uint64_t title = 0;
    uint64_t urgent = 0;
};

bool first_on();
bool first_urgent_in_play();
void first_phases_built();
void first_tick();
FirstBefore first_before(bool on_title);
void first_listed(const Pending& p);
void first_warm_blob(const std::string& key, uint64_t bytes);
void first_drawing();
void first_created(Pending& p, bool is_new);
void first_first_ask(Pending& p);
void first_made_on_title(Pending& p, bool warmed, std::chrono::steady_clock::duration took, const BlobParts& parts,
                         const FirstBefore& before);
void first_worker_waited(std::chrono::steady_clock::duration took);
uint64_t first_urgent_busy();
void first_handed(Pending& p, bool at_creation);
void first_urgent_waited(Pending& p, std::chrono::steady_clock::duration took);
bool first_urgent_threads();
void first_say(std::string_view at);

// ---- warm.cpp ----

bool warm_records();
void warm_began();
void warm_listed(size_t n);
bool warm_defers(const std::shared_ptr<Pending>& p);
std::optional<std::chrono::steady_clock::time_point> warm_ask_began(const Pending& p);
void warm_ask_ended(std::optional<std::chrono::steady_clock::time_point> began);
void warm_made_by_worker(const Pending& p, std::chrono::steady_clock::duration took);
// Play began (first.cpp: the warm over and the world drawn).
bool pipeline_in_play();
void warm_warm_over(uint64_t made);

// ---- created.cpp ----

// One creation, taken down while the title's description is read.
struct Record {
    // Per shader: its stage's number, then its container hash.
    std::vector<uint8_t> shaders;
    uint8_t count = 0;
    // The subobjects of a stream, each as its type, its length and its data;
    // none for a description that is no stream.
    std::optional<std::vector<uint8_t>> state;

    static Record make(bool stream);
    void shader(const Shader& s);
    // `at` points at a whole subobject of type `kind`, `size` bytes long.
    void subobject(uint32_t kind, const uint8_t* at, size_t size);
    std::vector<uint8_t> body() const;
};

// One creation read back from the file.
struct Listed {
    // Stage and container hash, as Shader has them.
    std::vector<std::pair<const char*, std::string>> shaders;
    // A stream's subobjects, type and data; none if it was no stream.
    std::optional<std::vector<std::pair<uint32_t, std::vector<uint8_t>>>> state;

    // The graphics state the title's call made of these subobjects.
    std::unique_ptr<GraphicsState> graphics() const;
    // The key the title pipeline has across runs (make_key_of).
    std::string key() const;
};

struct CreatedSave {
    bool ok = false;
    size_t written = 0;
    size_t listed = 0;
    std::string error;
};

void created_note(const std::string& key, const Record& record, std::span<const ShaderRef> shaders);
void created_note_quad(const std::string& key);
bool created_waiting();
std::optional<CreatedSave> created_save();
std::unordered_map<std::string, std::vector<uint8_t>> created_containers();
std::unordered_set<std::string> created_quads();
std::vector<Listed> created_list();
// What the package's list in `folder` names and the cache's lacks joins the
// cache's, the shaders out of the files in `game` (created.cpp).
void created_fill(const std::filesystem::path& folder, const std::filesystem::path& game);

// ---- gameshaders.cpp ----

// The containers of `wanted` (their hashes as the list has them) that the
// game's file `archive` holds, by hash; none, with `error`, if it cannot be
// read.
std::optional<std::unordered_map<std::string, std::vector<uint8_t>>> game_shaders(
    const std::filesystem::path& archive, const std::unordered_set<std::string>& wanted, std::string& error);

// ---- index.cpp ----

const std::string* index_name_of(const std::string& key);
void index_used();
void index_making(const std::string& key);
void index_asked(const std::string& name);
void index_done();
void index_write();
// Whether this process is `vicious prepare` (make.cpp): nothing made is kept past its blob.
bool prepare_only();
// The cache sweep after a Prepare (index.cpp): the shader-cache and pipeline-blob entries this run
// named are noted; a Prepare after an update of the translator (shader_cache_translator_update
// other than the one the last sweep saved) that finished deletes every other entry, those of the
// earlier translator. A switch or option that keys entries apart deletes nothing.
void sweep_note_shader(std::string_view hex64);
void sweep_note_blob(const std::string& name);
bool sweep_wanted();
void sweep_end(bool wanted);
// The player's note when this Prepare will be a long one (a first start, a new graphics driver, an
// update of the translator; empty: none of them), and the driver it was for, saved when a Prepare
// ends (index.cpp).
std::string long_build_note();
void long_build_saved();
const std::filesystem::path* shader_cache_root();
// The translator's own sources and version, without the switches and host facts of
// shader_cache_translator: what changes with an update of it (shader_cache.cpp).
std::string shader_cache_translator_update();

// ---- pipeline.cpp ----

bool pipeline_skipped_shaders(const std::vector<ShaderRef>& shaders);
ShaderRef pipeline_shader(const char* stage, std::span<const uint8_t> container);
// The pixel stage of a quad mask variant of a pipeline without one, made
// from its first stage.
ShaderRef quad_mask_stage(const Shader& first);
std::array<uint64_t, 4> pipeline_kept();
void pipeline_bound(const void* self);
const HostPipeline* pipeline_host_pipeline(const void* self);
const HostPipeline* pipeline_quad_pipeline(const void* self);
bool pipeline_is_skipped(const void* self);
bool pipeline_is_builder(const void* self);
#ifdef VICIOUS_DIAGNOSTICS
void pipeline_note_drop(const void* self);
void pipeline_note_why_of(const void* self, std::string why);
std::vector<std::pair<std::string, uint64_t>> pipeline_take_drops();
void pipeline_lds_meetings_report();
void pipeline_lane_reads_report();
void pipeline_live_quads_report();
#endif
HRESULT pipeline_create_graphics(const void* self, const void* desc, const uint8_t* iid, const void** out);
HRESULT pipeline_create_compute(const void* self, const void* desc, const uint8_t* iid, const void** out);
HRESULT pipeline_create_stream(const void* self, const void* desc, const uint8_t* iid, const void** out);

}  // namespace vicious::gpu::pipeline
