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
#include <compare>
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
#include "gpu/pipeline/depthoffset.h"
#include "gpu/pipeline/firstset.h"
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

// A path as the log prints it.
inline std::string display(const std::filesystem::path& p) { return core::utf8(p.native()); }
using core::os_error_text;
// A text quoted and escaped, as the log prints a text field.
std::string debug_str(std::string_view text);
// An environment variable's value as the system holds it (UTF-16); nullopt
// when unset.
std::optional<std::wstring> env_os(std::string_view name);
// The text with ASCII white space taken off both ends (str::trim on the
// switches' values).
std::string_view trim(std::string_view text);
// Raises a to v when v is larger (fetch_max).
uint64_t atomic_raise(std::atomic<uint64_t>& a, uint64_t v);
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
// version, and of the translation settings it runs with (the
// view heap's null slot and the end of the title's slots there, the clean-up
// passes, and every VICIOUS_ switch a translation reads).
const std::array<uint8_t, 32>& shader_cache_translator();
// The entry named by `key` (32 bytes) in the packed shaders of the cache folder
// `root` (shader_pack.cpp); empty when there is no pack or it holds none.
std::span<const uint8_t> shader_pack_find(const std::filesystem::path& root, const uint8_t* key);
// The translation of a console shader container, from the cache when
// there is one; false with `error` set when it does not translate.
// `without`: the outputs, or inputs, left out (emit::outputs_unread), an entry
// of its own.
bool shader_cache_host_shader(std::span<const uint8_t> container, HostShader& out, std::string& error,
                              const std::string& without = {});
// The quad mask variant of a pixel program's translation, from the cache
// when there is one: an entry of its own, beside the program's translation.
bool shader_cache_host_shader_quad_masked(std::span<const uint8_t> container, HostShader& out, std::string& error,
                                          const std::string& without = {});
// The entry encoding (VSH1): little-endian words and length-prefixed lists.
// Without `with_code` the code is left out (an empty code list).
std::vector<uint8_t> shader_cache_encode(const HostShader& s, bool with_code = true);
std::optional<HostShader> shader_cache_decode(std::span<const uint8_t> bytes);

// ---- drivercache (drivercache.cpp) ----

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
// Starts its thread, once (ramacct's second).
void drivercache_start();

// ---- shaders' bytes kept for the run (lent.cpp) ----

class Lent;
// Ends a read of lent code.
void lent_read(Lent* lent);

// Bytes borrowed, lent (a reader counted until this goes) or its own; all read
// as a span.
class Code {
public:
    Code() = default;
    static Code borrowed(std::span<const uint8_t> bytes) {
        Code c;
        c.view_ = bytes;
        return c;
    }
    static Code owned(std::vector<uint8_t> bytes) {
        Code c;
        c.own_ = std::move(bytes);
        c.view_ = c.own_;
        return c;
    }
    // Takes the reader counted.
    static Code lent(Lent* from, std::span<const uint8_t> bytes) {
        Code c;
        c.lent_ = from;
        c.view_ = bytes;
        return c;
    }
    // (a vector moved keeps its bytes where they are)
    Code(Code&& o) noexcept
        : view_(std::exchange(o.view_, {})), own_(std::move(o.own_)), lent_(std::exchange(o.lent_, nullptr)) {}
    Code& operator=(Code&& o) noexcept {
        if (this != &o) {
            if (lent_) lent_read(lent_);
            view_ = std::exchange(o.view_, {});
            own_ = std::move(o.own_);
            lent_ = std::exchange(o.lent_, nullptr);
        }
        return *this;
    }
    Code(const Code&) = delete;
    Code& operator=(const Code&) = delete;
    ~Code() {
        if (lent_) lent_read(lent_);
    }
    const uint8_t* data() const { return view_.data(); }
    size_t size() const { return view_.size(); }
    bool empty() const { return view_.empty(); }
    std::span<const uint8_t> span() const { return view_; }

private:
    std::span<const uint8_t> view_;
    std::vector<uint8_t> own_;
    Lent* lent_ = nullptr;
};

// Code in memory of its own the system may take while nobody reads it. It
// outlives its readers: the shader that holds it does.
class Lent {
public:
    // Makes the bytes again (the same ones, from the shader cache).
    using Again = std::function<std::vector<uint8_t>()>;
    // None where the bytes are under a page or there is no memory.
    static std::unique_ptr<Lent> make(std::span<const uint8_t> bytes, Again again);
    ~Lent();
    Lent(const Lent&) = delete;
    Lent& operator=(const Lent&) = delete;
    size_t len() const { return len_; }
    // The bytes, taken back and made again if the system took them.
    Code get();
    // Offers them now, unless somebody reads them.
    void offer();
    // A reader is done.
    void read();

private:
    Lent(uint8_t* at, size_t len, const std::array<uint8_t, 32>& key, Again again);
    void offer_held();

    uint8_t* at_;
    size_t len_;
    std::array<uint8_t, 32> key_;
    Again again_;
    std::mutex lock_;
    // Under lock_.
    uint32_t readers_ = 0;
    bool offered_now_ = false;
    bool taken_ = false;
};
inline void lent_read(Lent* lent) { lent->read(); }
// From now on code nobody reads is offered as its last reader ends.
void lent_rest();
// Bytes offered now.
uint64_t lent_offered();

// A shader's bytes kept for the run: plain, or lent.
class Kept {
public:
    Kept() = default;
    explicit Kept(std::vector<uint8_t> bytes) : plain_(std::move(bytes)) {}
    // Lent, made again by `again`; plain where they cannot be.
    Kept(std::vector<uint8_t> bytes, Lent::Again again) : lent_(Lent::make(bytes, std::move(again))) {
        if (!lent_) plain_ = std::move(bytes);
    }

    size_t len() const { return lent_ ? lent_->len() : plain_.size(); }
    bool is_empty() const { return len() == 0; }
    Lent* lent() const { return lent_.get(); }
    Code get() const { return lent_ ? lent_->get() : Code::borrowed(plain_); }

private:
    std::vector<uint8_t> plain_;
    std::unique_ptr<Lent> lent_;
};

// The start's pipelines are made: the code of every shader kept is offered to
// the system.
void pipeline_lend_code();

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

// What identifies the replacements a run would use.
std::array<uint8_t, 32> shader_replace_fingerprint();
// Puts the replacement for program `hash` of `stage` in place of `host`'s
// code; the file's path when it did.
std::optional<std::filesystem::path> shader_replace_apply(std::string_view hash, std::string_view stage, HostShader& host);
// Program `hash` of `stage` does not translate: said if the folder has a
// replacement for it.
void shader_replace_untranslated(std::string_view hash, std::string_view stage);
// Whether the replacement in use for program `hash` of `stage` brings its own
// interface.
bool shader_replace_own_interface(std::string_view hash, std::string_view stage);
// For the translated program of `container`, which does not translate or whose
// replacement brings its interface, the interface its .interface file asks for.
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

// ======== the pipelines: pipeline.cpp, host.cpp, make.cpp, first.cpp,
// blobs.cpp, created.cpp, index.cpp, shapes.cpp ========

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

// A pipeline's key (make_key_of, 32 hex digits), or a shader's hash (16), as
// its bytes: what the lists of every pipeline of the title hold.
struct Key {
    uint64_t high = 0, low = 0;
    auto operator<=>(const Key&) const = default;
};
// (their bytes are a hash already)
struct KeyHash {
    size_t operator()(const Key& k) const { return size_t(k.low ^ k.high); }
};
// None for a text of another length or with another character.
std::optional<Key> key_bytes(std::string_view hex);

// Keys looked up and never added to, in one block.
class Keys {
public:
    Keys() = default;
    explicit Keys(std::vector<Key> keys);
    bool contains(const Key& k) const;
    size_t size() const { return sorted_.size(); }

private:
    std::vector<Key> sorted_;
};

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
        if (const T* set = get()) return *set;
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
    // The host code once sealed where it can be made again (empty otherwise:
    // the code stays in `host`).
    Kept code;

    Code dxil() const;
    // `again`: makes the code again (none: nothing can, it stays ours).
    void seal(Lent::Again again = {});
};

// A shader container the title gave, shared by content and translated once,
// on first use.
struct Shader {
    const char* stage = "";
    // The first 16 hex digits of its BLAKE3.
    std::string hash;
    // Hydrogen phase 8.7i: the part its program plays for the mirror's
    // indirect light, by its name (MIRROR_*; draw/mirrorlight.cpp), or HAIR_RESOLVE, SHADOW_* or FOG_*.
    uint8_t mirror = 0;
    Kept container;
    // The program this is a form of, and the outputs or inputs the form lacks
    // (trimmed_pair).
    std::shared_ptr<Shader> whole;
    std::string without;
    // This form is its program's translation, whatever replaces it
    // (plain_forms).
    bool plain = false;
    // The code a version of a test has for this program (tryout.cpp).
    std::vector<uint8_t> tried;
    // ... with its bindings, as the shader cache keeps a program.
    bool tried_entry = false;
    mutable OnceCell<std::optional<Translated>> translated_;
    mutable OnceCell<std::optional<Translated>> quad_;
    // How far the workers are with each of the two: a worker that took a
    // pipeline with it is the one to make it, while it makes that pipeline
    // (make.cpp, under QUEUE_LOCK).
    enum : uint8_t { NOT_BEGUN, BEING_MADE, BEGUN };
    mutable uint8_t begun[2] = {NOT_BEGUN, NOT_BEGUN};

    const Translated* translated() const;
    // A pixel program's quad mask variant (none for other stages).
    const Translated* quad_translated() const;
    // The code of its translation (or of the variant) from the shader cache
    // again; nothing where it cannot be had.
    std::vector<uint8_t> code_again(bool quad_masked) const;
};
using ShaderRef = std::shared_ptr<Shader>;
// The two programs of a mesh pipeline whose mesh program writes more than the
// host's 32 KiB, both without the outputs the pixel program never reads; none
// where they fit, or where a program is replaced. `quad`: the pixel program's
// quad mask variant.
std::optional<std::pair<ShaderRef, ShaderRef>> trimmed_pair(const ShaderRef& mesh, const ShaderRef& pixel, bool quad);

// `shaders` with each one a program of ours stands for as its translation
// instead; none where nothing is replaced or one of those does not translate.
std::vector<ShaderRef> plain_forms(std::span<const ShaderRef> shaders);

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
    // Its depth offset is set on the list (DepthOffset): none is made in.
    bool offset_on_list = false;

    GraphicsState();
    // Takes in a subobject of a stream (its type at `at`, its data at +4);
    // whether it is one this state reads.
    bool read(uint32_t kind, const uint8_t* at);
    // The state as the keys and blob names on disk hold it.
    std::string describe() const;
    // The targets it draws to: their formats and the depth format.
    std::string target_set() const;
    D3D12_DEPTH_STENCIL_DESC1 depth1() const;
    // The input slots its elements read, as bits.
    uint32_t slots() const;
    std::vector<Input> elements() const;
    std::vector<D3D12_INPUT_ELEMENT_DESC> input_descs() const;
};

// A graphics state with its text (describe) and its target set. The title's
// 100,000 pipelines have some 1,700 different ones, each kept once here.
struct KnownState {
    GraphicsState state;
    std::string text;
    std::string targets;
    // The state its pipeline is made with where it leaves `offset` to the list; else null.
    const KnownState* shared = nullptr;
    DepthOffset offset;
};
// The one like `state`, kept for the run (make.cpp).
const KnownState* state_known(GraphicsState state);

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
    // The constant views a program reads from root CBVs: the entry, the
    // register, the end of the bytes read.
    std::vector<std::array<uint32_t, 3>> direct;
    // The raw buffer views it reads from root SRVs: the entry, the register.
    std::vector<std::array<uint32_t, 2>> direct_buffers;
};

// What a stage's draws bind, worked out once from its translation.
struct Plan {
    bool lists = false;
    bool memory = false;
    bool structures = false;
    // Some table has views read from root descriptors.
    bool direct = false;
    uint64_t biased[4] = {};
    std::array<std::optional<std::pair<uint8_t, uint32_t>>, vicious::shader::emit::sites::RTAS_VIEWS> structure_user;
    std::vector<UsedResource> table_used;
    std::vector<TablePlan> tables;
    // What every draw asks of the program, beside the rest of the stage: its
    // user data in the program's order, what it stores, whether it reads
    // views by halves.
    std::vector<vicious::shader::emit::UserData> words;
    bool stores = true;
    bool stores_by_address = true;
    bool halves = false;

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
    // The root CBVs of its tables' constants and the root SRVs of its tables'
    // buffers (emit::TABLE_CBV_SPACE), and the root constants with the rows of
    // the first and the bytes of the others.
    std::vector<std::pair<uint8_t, uint32_t>> table_cbvs, table_srvs;
    uint32_t table_words = 0;
    bool walks_listed = false;
    bool heap_structures = false;
    // It runs its program's quad mask variant.
    bool quad = false;
    Plan plan;

    const Translated& translated() const;
};

struct Pending;

// A host pipeline and what its draws bind.
// Hydrogen phase 8.7i: the parts programs play for the mirror's indirect
// light (draw/mirrorlight.cpp), by name: draws the mirror's reflection into
// its G-buffer (PS_MirrorReflection...Deferred...), lights the reflection
// (PS_MIRROR_PBR_MATERIAL...), keeps the light visible surfaces send out
// (CS_CacheScreenSpaceRadiance...).
inline constexpr uint8_t MIRROR_GBUFFER = 1;
inline constexpr uint8_t MIRROR_LIGHT = 2;
inline constexpr uint8_t MIRROR_RADIANCE = 3;
// No part for the mirror: resolves the hair into the picture (CS_ResolveToGBufferTiled...), which
// looks up the two small colour textures the title fills anew every frame (draw::hair_colours).
inline constexpr uint8_t HAIR_RESOLVE = 4;
// Nor these: the sun's shadow (draw/softshadow.cpp). Sorts the shadow's tiles and reads the motion
// vectors (CS_ShadowTileClassify...); the first to read the shadow mask (CS_ShadowRevealTilesInitial...).
inline constexpr uint8_t SHADOW_MOTION = 5;
inline constexpr uint8_t SHADOW_READ = 6;
// Nor these: put a frame's fog and smoke together (draw/fogeven.cpp), the whole picture at once or, last of
// their kind, its tiles by what is in them. Known by their sums.
inline constexpr uint8_t FOG_MADE = 7;
inline constexpr uint8_t FOG_TILES_MADE = 8;
// Nor this: brings the light of the water's mirror rays to the whole picture (draw/calmwater.cpp).
inline constexpr uint8_t WATER_LIT = 9;
// Nor this: joins the mirrored rays into a picture (draw/rayguides.cpp).
inline constexpr uint8_t RAYS_JOINED = 10;
// Nor this: the same for the rays of glass.
inline constexpr uint8_t GLASS_LIT = 11;
uint8_t mirror_role_of_container(std::string_view stage, std::span<const uint8_t> bytes);

struct HostPipeline {
    // How far its first time on a list is (`set_pipeline`).
    mutable std::atomic<FirstSet> set{FirstSet::None};
    // Whether a thread that records the title's draws had it on a list.
    mutable std::atomic<bool> drawn{false};
    // The driver's code for it: its blob's bytes, 0 for one just compiled.
    uint32_t code = 0;
    // What it was made from, which holds it; when it was last on a list; and
    // whether its state was let go (coderoom.cpp).
    const Pending* of = nullptr;
    mutable std::atomic<uint32_t> last{0};
    mutable std::atomic<bool> gone{false};
    bool compute = false;
    bool mesh = false;
    mutable resource::Com<ID3D12PipelineState> pso;
    resource::Com<ID3D12RootSignature> root;
    std::vector<Stage> stages;
    // What a dispatch asks of a compute pipeline's program, worked out at its
    // first one (drawcmds.cpp's Facts); 0 until then.
    mutable std::atomic<uint32_t> facts{0};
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
    // Its pipelines in the versions of a test (tryout.cpp); null until asked.
    mutable std::atomic<const void*> tries{nullptr};

    HostPipeline() = default;
    HostPipeline(const HostPipeline&) = delete;
    HostPipeline& operator=(const HostPipeline&) = delete;
    ~HostPipeline();
    // Its state, for a list of this thread's; made again here if it was let go.
    ID3D12PipelineState* in_use() const;
    // None if a shader does not translate or the host refuses it.
    // (A pipeline the host refuses with a program of ours in it is made once
    // more with that program's translation.)
    static std::unique_ptr<HostPipeline> make(std::span<const ShaderRef> shaders, const GraphicsState* g, bool quad);
    static std::unique_ptr<HostPipeline> make_of(std::span<const ShaderRef> shaders, const GraphicsState* g, bool quad);
};

// The pipeline that stands for `p` in the version whose turn it is
// (VICIOUS_SHADER_TRY, tryout.cpp); null: `p` itself.
const HostPipeline* tried(const HostPipeline& p);
void tryout_presented();

// `p` is drawn with for the first time: its code goes into the driver's room
// for shader code from here on (coderoom.cpp).
void drawn_first(const HostPipeline& p);
// Looks after that room, every 256 frames; a line of what it holds.
void code_room_tick();
void code_room_say(std::string_view at);

std::string f32_debug(float x);
std::string utf8_lossy_bytes(std::string_view bytes);
// "[vertex <hash>, pixel <hash>]".
std::string shaders_text(std::span<const ShaderRef> shaders);
// Pixel programs said by the UAV check.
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
    const KnownState* graphics = nullptr;
    std::atomic<uint8_t> queue_state{NOT_QUEUED};
    // The ordinary worker that makes it, its number and one; 0: none (make.cpp's lift).
    std::atomic<uint32_t> worker{0};
    // Made: the host pipeline, null if it cannot be made.
    OnceCell<std::unique_ptr<HostPipeline>> made;
    std::string key_;
    // The frame a draw or dispatch first asked for it (UINT64_MAX: none).
    std::atomic<uint64_t> asked{UINT64_MAX};
    // Made only for its blob and released: its first draw makes it.
    std::atomic<bool> warmed{false};
    // A quad mask variant's pipeline.
    std::shared_ptr<Pending> base;
    // Handed to the urgent threads at a creation in play: kept when made.
    std::atomic<bool> wanted{false};
    // Loaded before any draw asked, as one likely to be drawn (make.cpp).
    std::atomic<bool> ahead{false};
    // Created in play at (now_us), handed to the urgent threads at.
    std::atomic<uint64_t> created_in_play{UINT64_MAX};
    std::atomic<uint64_t> urgent_at{UINT64_MAX};

    static std::shared_ptr<Pending> create(std::vector<ShaderRef> shaders, const KnownState* graphics);
    // The same with its key worked out before (Listed::key).
    static std::shared_ptr<Pending> create(std::vector<ShaderRef> shaders, const KnownState* graphics, std::string key);
    static std::shared_ptr<Pending> quad_of(const std::shared_ptr<Pending>& base);
    const std::string& key() const { return key_; }
    bool computes() const;
    // Its graphics state (a variant's: its base's).
    const GraphicsState* state() const;
    void make_host();
};

struct MakeQueue {
    // The queued compute pipelines, in the order
    // `queued` would have had them: taken after the requested ones and ahead
    // of the queued graphics ones.
    std::deque<std::shared_ptr<Pending>> compute_queued;
    std::deque<std::shared_ptr<Pending>> queued;
    std::deque<std::shared_ptr<Pending>> requested;
    std::deque<std::shared_ptr<Pending>> urgent;

    std::shared_ptr<Pending> pop_urgent();
    // Whether it was added (true: newly queued); nothing if it was queued at
    // that priority or higher.
    std::optional<bool> push(const std::shared_ptr<Pending>& p, uint8_t priority);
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
                        const KnownState* graphics);
std::string make_key_of(std::span<const ShaderRef> shaders, const KnownState* graphics);
std::string make_quad_key(const std::string& key);
#ifdef VICIOUS_DIAGNOSTICS
std::optional<std::string> make_missing(const Pending& p);
#endif
uint64_t make_waiting();
const HostPipeline* make_ready(const std::shared_ptr<Pending>& p);
void make_feed_watchdog_at(size_t at);
uint64_t make_making_now();
void make_end(uint32_t most_ms);
std::pair<std::shared_ptr<Pending>, bool> make_shared_new(std::shared_ptr<Pending> p);
std::shared_ptr<Pending> make_shared_pending(std::shared_ptr<Pending> p);
std::shared_ptr<Pending> make_created(std::shared_ptr<Pending> fresh);
bool make_start_urgent(const std::shared_ptr<Pending>& p, bool at_creation);
std::shared_ptr<Pending> make_next_urgent();
// Makes `p` on this thread; an exception out of it leaves the pipeline out.
void make_caught(Pending& p);
void make_finished();
void make_render_phases_built();
// What make_prepare and make_load_drawn did.
struct Prepared {
    // The title's creations on the list.
    size_t listed = 0;
    // The pipelines gone through: made, or passed over with their blob on disk.
    uint64_t made = 0;
    // Of those, the title's pipelines that could not be made, whose draws are left out.
    uint64_t not_made = 0;
    // And the quad mask variants there are none of, whose draws are drawn whole.
    uint64_t no_variant = 0;
};
Prepared make_prepare(const std::function<void(uint64_t, uint64_t)>& progress);
Prepared make_load_drawn(const std::function<void(uint64_t, uint64_t)>& progress);

// Whether a draw of an earlier run asked for the graphics pipeline with `key`.
bool keep_on_list(const std::string& key);
// Notes that the pipeline with `key` stands for one on the list.
void keep_too(const std::string& key);
size_t keep_drawn_listed();
void keep_first_draw(const std::string& key);
bool keep_unsaved();
void keep_save();
void keep_kept(uint64_t bytes);
void keep_say(std::string_view at);

void bulk_pool(const char* pool, size_t threads);
void bulk_thread(const char* pool);
void full_speed_thread();

// ---- blobs.cpp ----

// The driver's shader compiler on a card of `vendor`, by its module's name,
// where its faults are taken (`guard`: VICIOUS_COMPILER_GUARD, guarded.cpp);
// null: they are not.
constexpr const wchar_t* compiler_module(uint32_t vendor, std::string_view guard) {
    if (guard == "0") return nullptr;
    if (vendor == 0x1002) return L"amdxc64.dll";
    if (vendor == 0x10DE && guard != "amd") return L"nvgpucomp64.dll";
    return nullptr;
}

// The pipelines being compiled, noted where a run that ends badly leaves them
// (journal.cpp). One of these stands while a pipeline of `key` is made.
class Compiling {
public:
    explicit Compiling(const std::string& key);
    ~Compiling();
    Compiling(const Compiling&) = delete;
    Compiling& operator=(const Compiling&) = delete;

private:
    size_t at = 0;
};
// Whether runs ended or stood still in the making of `key`: it is not made
// ahead of a draw any more.
bool compile_left_out(const std::string& key);
// The pipelines being made now will not be done: named and noted as such; how
// many.
size_t compile_give_up();

// Whether `hr` says only that there was no memory at that moment.
bool no_memory(HRESULT hr);
// After a make that found no memory (`tries` before it): waits a moment, and
// says whether to ask again. Where a draw may wait for the pipeline that is
// until there is memory or the card is lost; in `vicious prepare`, where none
// does, for half a minute: the run makes it then.
bool ask_again(uint32_t tries, const std::string& name);

// A pipeline's creation, with the faults of the driver's shader compiler
// inside it made a refusal (guarded.cpp). Where they are not taken only the
// call.
HRESULT compiler_guarded(const std::string& name, HRESULT (*make)(void*), void* with);
template <class Make>
HRESULT guarded_make(const std::string& name, Make make) {
    return compiler_guarded(name, [](void* with) -> HRESULT { return (*static_cast<Make*>(with))(); }, &make);
}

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
// Whether a kept pipeline still reads through the fixed samplers just made on `device`: a line in the log (samplercheck.cpp).
void sampler_check(ID3D12Device* device, std::vector<D3D12_STATIC_SAMPLER_DESC> samplers);
const std::filesystem::path* blobs_entries();
void blobs_save_created();
void blobs_prepare_host();
void blobs_label(std::string text);
void blobs_doubt_over();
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

// Play began (the warm over and the world drawn).
bool pipeline_in_play();
void first_phases_built();
void first_tick();
FirstBefore first_before(bool on_title);
void first_created(Pending& p, bool is_new);
void first_first_ask(Pending& p);
void first_made_on_title(Pending& p, bool warmed, std::chrono::steady_clock::duration took, const BlobParts& parts,
                         const FirstBefore& before);
void first_worker_waited(std::chrono::steady_clock::duration took);
uint64_t first_urgent_busy();
void first_handed(Pending& p, bool at_creation);
void first_urgent_waited(std::chrono::steady_clock::duration took);
bool first_urgent_threads();
void first_say(std::string_view at);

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

// One creation read back from the file (created_record).
struct Listed {
    // Stage and container hash, as Shader has them.
    std::vector<std::pair<const char*, std::string>> shaders;
    // A stream's subobjects, type and data (in the record's bytes); none if it was no stream.
    std::optional<std::vector<std::pair<uint32_t, std::span<const uint8_t>>>> state;

    // The graphics state the title's call made of these subobjects; none for no stream.
    const KnownState* graphics() const;
    // The key the title pipeline has across runs (make_key_of), `graphics` being what graphics() gave.
    std::string key(const KnownState* graphics) const;
};

// The list's file, read whole: each record's body in `bytes`, and the length
// up to the last whole one (0 for a file of another tag, or none).
struct CreatedList {
    std::vector<uint8_t> bytes;
    std::vector<std::span<const uint8_t>> records;
    uint64_t whole = 0;

    CreatedList() = default;
    CreatedList(CreatedList&&) = default;
    CreatedList& operator=(CreatedList&&) = default;
};
// The stored containers by their shaders' hash, in `bytes`.
struct CreatedContainers {
    std::vector<uint8_t> bytes;
    std::unordered_map<std::string, std::span<const uint8_t>> of;
    uint64_t whole = 0;

    CreatedContainers() = default;
    CreatedContainers(CreatedContainers&&) = default;
    CreatedContainers& operator=(CreatedContainers&&) = default;
};

struct CreatedSave {
    bool ok = false;
    size_t written = 0;
    size_t listed = 0;
    std::string error;
};

// Whether the pipeline with `key` is on the list, its shaders stored, since
// before this run (created_known): there is nothing to note of it.
bool created_listed(const std::string& key);
void created_note(const std::string& key, const Record& record, std::span<const ShaderRef> shaders);
void created_note_quad(const std::string& key);
bool created_waiting();
std::optional<CreatedSave> created_save();
CreatedList created_list();
CreatedContainers created_containers();
std::unordered_set<std::string> created_quads();
// One record of the list; none if it does not read.
std::optional<Listed> created_record(std::span<const uint8_t> body);
// What the start read of the files, kept so that no save reads them again:
// the keys of the records whose shaders are all stored and of the others, and
// the stored shaders.
void created_known(std::vector<Key> keys, const std::vector<std::string>& others, uint64_t whole,
                   const CreatedContainers& stored, std::unordered_set<std::string> quads);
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

// The name the last Prepare's index has for the pipeline with `key`, and
// whether it has one.
std::optional<std::string> index_name_of(const std::string& key);
bool index_has(const std::string& key);
// Whether it names no pipeline at this start: each is gone through again.
bool index_none();
void index_used();
void index_making(const std::string& key);
void index_asked(const std::string& name);
// `there`: the pipeline was made, or its entry is on disk.
void index_done(bool there);
void index_write();
// Whether this is the first Prepare after a new graphics driver, or the driver's own cache was found
// empty (cache_gone): no pipeline is passed over in it.
// Each is created with its blob, and one the driver refuses is made again and its entry replaced
// there, not in play.
bool prepare_for_new_driver();
// Whether the driver's own shader cache was emptied (a cleaner, a full disk) since the pipelines were
// prepared, told by the middle time of a few of them loaded with their blobs.
bool cache_gone(uint64_t middle_us);
// Its rule: whether a middle time says so after what the last start noted (a usual time in
// microseconds, "remaking" while everything is made again, "remade" once it was). A load the driver
// has the code for takes a few milliseconds, one it compiles tens to hundreds; right after everything
// was made again the time is this PC's own, however long.
constexpr bool cache_gone_after(std::string_view noted, uint64_t usual_us, uint64_t middle_us) {
    constexpr uint64_t COMPILED_US = 20'000;
    return noted == "remaking" || (noted != "remade" && middle_us > COMPILED_US && middle_us > 2 * usual_us);
}
// Whether this process is `vicious prepare` (make.cpp): nothing made is kept past its blob.
bool prepare_only();
// The cache sweep after a Prepare (index.cpp): the shader-cache and pipeline-blob entries this run
// named are noted; a Prepare after an update of the translator (shader_cache_translator_update
// other than the one the last sweep saved) that finished deletes every other entry, those of the
// earlier translator; one after another update (a new build, other replacement shaders) the pipeline
// entries it replaced. A switch or option that keys entries apart deletes nothing.
void sweep_note_shader(std::string_view hex64);
void sweep_note_blob(const std::string& name);
bool sweep_wanted();
void sweep_end(bool wanted);
// The player's note when this Prepare will be a long one (a first start, a new graphics driver, an
// update of the translator; empty: none of them), and the driver it was for, saved when a Prepare
// ends (index.cpp).
std::string long_build_note();
void long_build_saved();
// Before a Prepare makes the device: Windows' own store of this program's compiled pipelines
// deleted when it was made for another translator or graphics driver (winstore.cpp).
void windows_store_renew(const std::string& stamp);
// The translator's update and the graphics driver of now; empty: the driver is not known.
std::string prepare_stamp();
const std::filesystem::path* shader_cache_root();
// The translator's own sources and version, without the switches and host facts of
// shader_cache_translator: what changes with an update of it (shader_cache.cpp).
std::string shader_cache_translator_update();

// ---- pipeline.cpp ----

ShaderRef pipeline_shader(const char* stage, std::span<const uint8_t> container);
// The pixel stage of a quad mask variant of a pipeline without one, made
// from its first stage.
ShaderRef quad_mask_stage(const Shader& first);
std::array<uint64_t, 4> pipeline_kept();
void pipeline_bound(const void* self);
const HostPipeline* pipeline_host_pipeline(const void* self);
const HostPipeline* pipeline_quad_pipeline(const void* self);
// The depth offset a draw with it sets on the list; both 0 where its host pipeline has its own made in.
DepthOffset pipeline_depth_offset(const void* self);

// ---- phonescreen.cpp ----

// What a title pipeline draws of the phone: its body, or a lit screen (the phone's or any other).
enum class PhonePart : uint8_t { None, Body, Screen };
// A lit screen set at most this many pipelines after the phone's body is the phone's.
inline constexpr uint8_t PHONE_REACH = 3;
// Whether a lit screen's pipeline has one of the phone's own beside it; never without VICIOUS_PHONE_SCREEN=1.
inline std::atomic<bool> PHONE_SCREENS{false};
bool phone_screens_on();
PhonePart phone_part_of(std::span<const ShaderRef> shaders);
// The phone's own pipeline beside the title's `title`, not queued; null for any but a lit screen's, and
// without the switch.
std::shared_ptr<Pending> phone_own(const Pending& title);
// The same, handed to the urgent threads and kept when made.
std::shared_ptr<Pending> phone_begin(const Pending& title);
// `own` made, for a draw with `p`; null until then (it is asked for, never waited for).
const HostPipeline* phone_ready(const std::shared_ptr<Pending>& own, const HostPipeline& p);
// Of a title pipeline (pipeline.cpp): its part, and the phone's own pipeline in the place of `p`, its
// host pipeline; null where it has none or `p` is another.
PhonePart pipeline_phone_part(const void* self);
const HostPipeline* pipeline_phone_screen(const void* self, const HostPipeline& p);

bool pipeline_is_builder(const void* self);
#ifdef VICIOUS_DIAGNOSTICS
void pipeline_note_drop(const void* self);
// Why a pipeline has no host pipeline.
std::string pipeline_missing(const void* self);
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
