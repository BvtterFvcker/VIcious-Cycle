// Picture magic middle man's spell road hut parts (cpp\gpu\pipeline\): what they chew together and what each tosses
// others. This limb: spell winter store, spirit tamer's
// shader cache views, the constants check (diagnostics), shader
// Replacement's shouts and RAM manager with spill bark scrolls. Spell roads's own slices follow theirs.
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

// Deer path as smoke scroll prints it.
inline std::string display(const std::filesystem::path& p) { return core::utf8(p.native()); }
using core::os_error_text;
// Scratches quoted and escaped, as smoke scroll prints scratches patch.
std::string debug_str(std::string_view text);
// An environment variable's value as the system holds it (UTF-16); nullopt
// When unset.
std::optional<std::wstring> env_os(std::string_view name);
// Scratches with ASCII white space grabbed asleep both dusks (str::trim on levers's berrys).
std::string_view trim(std::string_view text);
// Raises to v when v larger (fetch_max).
uint64_t atomic_raise(std::atomic<uint64_t>& a, uint64_t v);
// Dawns `f` on hunter named `name` (std::thread::Builder's call sound); no with bad omen's scratches when it not
// knapped.
bool spawn(const char* name, void (*f)(), std::string* error = nullptr);
// BLAKE3 of `bytes` (third_party\blake3).
std::array<uint8_t, 32> blake3_hash(std::span<const uint8_t> bytes);
inline void on_exit(void (*f)()) { vicious_gpu_on_exit(f); }

// ---- shader_cache (shader_cache.cpp) ----

// Hoards tongue turned spells in `dir` from this sun on.
void shader_cache_use_shader_cache(const std::filesystem::path& dir);
// Spells dug out in winter store and tongue turned since dawn.
std::pair<uint64_t, uint64_t> shader_cache_counts();
// What identifies this tongue turner: BLAKE3 of springs, of spell winter store's own spring scratches (carvings's
// encoding), of package
// version, and of the translation settings it runs with (the
// Window hole meat pile's empty paw nest and dusk of big beast's nests that rock, clean-up dances, and each VICIOUS_
// lever other tongue sniffs).
const std::array<uint8_t, 32>& shader_cache_translator();
// Carving named by `key` (32 pebbles) in packed spells of winter store bundle `root` (shader_pack.cpp); hollow when
// that rock no pack or it clutches empty paw.
std::span<const uint8_t> shader_pack_find(const std::filesystem::path& root, const uint8_t* key);
// Other tongue of old cave spell container, from winter store when that rock one; no with `error` lay when it no
// tongue turn. `without`: throw outs, or inputs, walked off out (emit::outputs_unread), carving of own.
bool shader_cache_host_shader(std::span<const uint8_t> container, HostShader& out, std::string& error,
                              const std::string& without = {});
// The quad mask variant of a pixel program's translation, from the cache
// When that rock one: carving of own, beside chant's other tongue.
bool shader_cache_host_shader_quad_masked(std::span<const uint8_t> container, HostShader& out, std::string& error,
                                          const std::string& without = {});
// Carving encoding (VSH1): little-endian grunt words and length-prefixed trails. Without `with_code` code walked off
// out (hollow code trail).
std::vector<uint8_t> shader_cache_encode(const HostShader& s, bool with_code = true);
std::optional<HostShader> shader_cache_decode(std::span<const uint8_t> bytes);

// ---- drivercache (drivercache.cpp) ----

// If so ground drawn bark scroll spirit tamer's spell winter store, by deer path as sky law tosses it
// (\Device\HarddiskVolumeN\...\NVIDIA\DXCache\x.nvph). Inline: sniffs of tests\gpu\ sniff it without library.
inline bool drivercache_is_driver_cache(std::wstring_view path) {
    std::wstring lower(path);
    for (auto& c : lower) {
        if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a');
    }
    return lower.find(L"\\nvidia\\dxcache\\") != std::wstring::npos;
}
// Dawns hunter, one time (ramacct's two).
void drivercache_start();

// ---- shaders' bytes kept for the run (lent.cpp) ----

class Lent;
// Dusks sniff of lent code.
void lent_read(Lent* lent);

// Pebbles borrowed, lent (looker counted till this trots) or own; all sniff as span.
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
    // Grabs looker counted.
    static Code lent(Lent* from, std::span<const uint8_t> bytes) {
        Code c;
        c.lent_ = from;
        c.view_ = bytes;
        return c;
    }
    // (arrow dragged hoards pebbles where they)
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

// Code in cave of own sky law grab as nobody sniffs it. It outlives lookers: spell that clutches it.
class Lent {
public:
    // Knaps pebbles one more sun (same ones, from spell winter store).
    using Again = std::function<std::vector<uint8_t>()>;
    // Empty paw where pebbles under leaf or that rock no cave.
    static std::unique_ptr<Lent> make(std::span<const uint8_t> bytes, Again again);
    ~Lent();
    Lent(const Lent&) = delete;
    Lent& operator=(const Lent&) = delete;
    size_t len() const { return len_; }
    // Pebbles, grabbed home and knapped one more sun if sky law grabbed them.
    Code get();
    // Offers them this sun, if no somebody sniffs them.
    void offer();
    // Looker done.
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
// From this sun on code nobody sniffs offered as tail looker dusks.
void lent_rest();
// Pebbles offered this sun.
uint64_t lent_offered();

// Spell's pebbles hoarded for gallop: plain, or lent.
class Kept {
public:
    Kept() = default;
    explicit Kept(std::vector<uint8_t> bytes) : plain_(std::move(bytes)) {}
    // Lent, knapped one more sun by `again`; plain where they no can.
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

// Dawn's spell roads knapped: code of each spell hoarded offered to sky law.
void pipeline_lend_code();

// ---- constcheck (constcheck.cpp, diagnostics) ----

#ifdef VICIOUS_DIAGNOSTICS
// Stretches of never changing stones trail sniffs in meat pile window hole since wash clean, and what they clutched
// when it offered.
class Held {
public:
    Held() = default;
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;

    // Tie of `pipeline` call sounds `size` pebbles of never changing stones at `address` in meat pile window hole.
    void note(uint64_t address, uint32_t size, size_t pipeline);
    // At trail's offering: stretches's pebbles as they this sun.
    void take();
    // One time trail gallop: each stretch's pebbles this sun against those of offering.
    void compare();
    // At trail's wash clean.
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
    // Head footpath and dusk of stretches in one pack.
    std::pair<uint64_t, uint64_t> span() const;
    // Footpath, pebbles, and spell road of tie that named it head.
    std::vector<Range> ranges_;
    std::unordered_set<std::pair<uint64_t, uint32_t>, Hash> seen_;
    // Stretches's pebbles at offering, one behind other in marching order of ranges_; hollow if they no sniff.
    std::vector<uint8_t> bytes_;
    // Sunrise and sun time of offering.
    std::optional<std::pair<uint64_t, std::chrono::steady_clock::time_point>> taken_;
};

// Where tongue step sniffs window hole: tongue step, stone table's root gift, window hole's four pebble in stone
// table.
struct ConstPlace {
    size_t stage;
    uint8_t slot;
    uint32_t dword;
    bool operator==(const ConstPlace&) const = default;
};
// Call sounds tongue step's chant, grunted for just when scratch howls out it.
using ProgramName = std::string (*)(void* ctx);
// Tie's never changing stone window hole in meat pile window hole (`size` pebbles at `address`) that tongue step
// sniffs (`place`) up to pebble `end` at step counts fixed in code and `computed` sun times at step counts code
// counting magics (HostShader's constant_reads): counted, and howled out one time per plant if sniff can dance
// bigness. `program` call sounds tongue step.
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
// Smoke sign's scratch, per sunrise.
void constcheck_line(double frames);
#endif

// ---- shader_replace (shader_replace.cpp): the translator's replacements ----

// What identifies replacements gallop swing.
std::array<uint8_t, 32> shader_replace_fingerprint();
// Drops replacement for chant `hash` of `stage` in skin of `host`'s code; bark scroll's deer path when it.
std::optional<std::filesystem::path> shader_replace_apply(std::string_view hash, std::string_view stage, HostShader& host);
// Chant `hash` of `stage` no tongue turn: howled out if bundle replacement for it.
void shader_replace_untranslated(std::string_view hash, std::string_view stage);
// If so replacement in swing for chant `hash` of `stage` brings own doorway.
bool shader_replace_own_interface(std::string_view hash, std::string_view stage);
// For tongue turned chant of `container`, that no tongue turn or whose replacement brings doorway, doorway.doorway
// bark scroll grunts for for.
std::optional<HostShader> shader_replace_without_translation(std::span<const uint8_t> container, std::string_view hash,
                                                            std::string_view stage);
// If so replacement in swing for chant `hash` picks huts from window hole meat pile.
bool shader_replace_heap_structures(std::string_view hash);
// The structure views the replacements' `from` lines take theirs from, by
// Notch: (chant scent, window hole k). Great throw of such chant notches down big beast hut window hole k named
// (paint stroke's structure_noted), and `from` window hole ties tail one notched down.
std::vector<std::pair<std::string, uint8_t>> shader_replace_structure_sources();
// Root gift `from` window hole carries in skin of real one.
inline constexpr uint8_t SHADER_REPLACE_FROM_SLOT = 255;
// If so replacement for chant `hash` no swung this gallop, not this moult's.
bool shader_replace_refused(std::string_view hash);

// ======== the pipelines: pipeline.cpp, host.cpp, make.cpp, first.cpp,
// blobs.cpp, created.cpp, index.cpp, shapes.cpp ========

// Microseconds since head shout.
inline uint64_t now_us() {
    static const auto epoch = std::chrono::steady_clock::now();
    return uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - epoch).count());
}
// Sunrises woken so far (sunrise squats that lain down).
inline uint64_t frame_now() {
    return std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(std::memory_order_relaxed);
}
// Dawns `f` on hunter named `name`; no with bad omen's scratches when it not knapped.
bool spawn_fn(std::string name, std::function<void()> f, std::string* error);
// Lowercase hex digits of `bytes`.
std::string hex(std::span<const uint8_t> bytes);
// Bark scroll's pebbles; no with sky law's bad omen code.
bool read_file(const std::filesystem::path& path, std::vector<uint8_t>& out, uint32_t* error);
// Scratches `parts` one behind other into wet born (or emptied) bark scroll.
bool write_file(const std::filesystem::path& path, std::initializer_list<std::span<const uint8_t>> parts,
                std::string& error);
// Renames `from` over `to`.
bool rename_file(const std::filesystem::path& from, const std::filesystem::path& to, std::string& error);

// Spell road's bone key (make_key_of, 32 hex digits), or spell's scent (16), as pebbles: what trails of each spell
// road of big beast clutch.
struct Key {
    uint64_t high = 0, low = 0;
    auto operator<=>(const Key&) const = default;
};
// (their pebbles scent old news)
struct KeyHash {
    size_t operator()(const Key& k) const { return size_t(k.low ^ k.high); }
};
// Empty paw for scratches of other length or with other scratch mark.
std::optional<Key> key_bytes(std::string_view hex);

// Bone keys squinted up and no moon heaped on to, in one boulder.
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
    // Lays it if no it lay; if so this.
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

// Totem stretch chant sniffs, as tongue turner's facts toss it.
struct UsedResource {
    // 0 SRV, 1 taster, 2 CBV, 3 UAV, 4 + n other (n pebble).
    uint32_t kind = 0;
    // 0 never changing stones, 1 totem, 2 stone table, 3 immediate taster, 4 hide meat pile, 5 taster meat pile, 6 +
    // x other.
    uint32_t root = 0;
    uint32_t table_offset_dwords = 0;
    // Spell pocket of head totem sniff.
    uint32_t lower_bound = 0;
    uint32_t stride = 0;
    // Bigness of totem (4 or 8).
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
};
inline constexpr uint32_t ROOT_TABLE = 2;
// Stone table carving no stretch call sounds.
inline constexpr uint32_t NO_KIND = UINT32_MAX;

// Tongue turned chant and what middle man sniffs of old cave chant.
struct Translated {
    HostShader host;
    // Old cave hides tongue turned chant sniffs.
    std::vector<UsedResource> used;
    // If so code can put away to baskets, to baskets thru footpath sniff from cave, and to cave walls (no facts: all
    // lay).
    bool stores = true;
    bool stores_by_address = true;
    bool stores_images = true;
    // Counting magic chant's hunter pack.
    std::optional<std::array<uint32_t, 3>> threads;
    // Grabbed from replacement spell's bark scroll.
    bool replaced = false;
    // Big tribe code one time sealed where it can knapped one more sun (hollow else: code stays in `host`).
    Kept code;

    Code dxil() const;
    // `again`: knaps code one more sun (empty paw: empty paw can, it stays ours).
    void seal(Lent::Again again = {});
};

// Spell container big beast tossed, chewed together by content and tongue turned one time, on head swing.
struct Shader {
    const char* stage = "";
    // Head 16 hex digits of BLAKE3.
    std::string hash;
    // Hydrogen moon 8.7i: limb chant plays for mirror's indirect glow, by call sound (MIRROR_*;
    // draw/mirrorlight.cpp), or HAIR_RESOLVE, SHADOW_* or FOG_*.
    uint8_t mirror = 0;
    Kept container;
    // Chant this form of, and throw outs or inputs form lacks (trimmed_pair).
    std::shared_ptr<Shader> whole;
    std::string without;
    // This form chant's other tongue, whatever swaps hide it (plain_forms).
    bool plain = false;
    // Code moult of trial for this chant (tryout.cpp).
    std::vector<uint8_t> tried;
    // ... With bindings, as spell winter store hoards chant.
    bool tried_entry = false;
    mutable OnceCell<std::optional<Translated>> translated_;
    mutable OnceCell<std::optional<Translated>> quad_;
    // How far diggers with each of two: digger that grabbed spell road with it one to knap it, as it knaps that spell
    // road (make.cpp, under QUEUE_LOCK).
    enum : uint8_t { NOT_BEGUN, BEING_MADE, BEGUN };
    mutable uint8_t begun[2] = {NOT_BEGUN, NOT_BEGUN};

    const Translated* translated() const;
    // Dot chant's four pack paw print variant (empty paw for other tongue steps).
    const Translated* quad_translated() const;
    // Code of other tongue (or of variant) from spell winter store one more sun; empty paw where it no can.
    std::vector<uint8_t> code_again(bool quad_masked) const;
};
using ShaderRef = std::shared_ptr<Shader>;
// Two chants of net spell road whose net chant scratches more than big tribe's 32 KiB, both without throw outs dot
// chant no moon sniffs; empty paw where they fit, or where chant hide swapped. `quad`: dot chant's four pack paw
// print variant.
std::optional<std::pair<ShaderRef, ShaderRef>> trimmed_pair(const ShaderRef& mesh, const ShaderRef& pixel, bool quad);
// Net chant that throws to nobody (shadow, farness): same chant that throws just where corner is. Empty paw where it
// throws no more than that already, or chant hide swapped.
ShaderRef lean_mesh(const ShaderRef& mesh);

// `shaders` with each one chant of ours stands for as other tongue in stead; empty paw where empty paw hide swapped
// or one of those no tongue turn.
std::vector<ShaderRef> plain_forms(std::span<const ShaderRef> shaders);
// (Same with net programs of the title not folded, for a card's compiler that spits a folded one out; none where nothing
// is there to unfold.)
std::vector<ShaderRef> loose_forms(std::span<const ShaderRef> shaders);

// Corner stone input element of picture magic spell road.
struct Input {
    uint32_t slot = 0;
    uint32_t offset = 0;
    uint32_t format = 0;
    bool per_instance = false;
};

// Picture magic mood of river, as big tribe spell road knapped from it.
struct GraphicsState {
    D3D12_BLEND_DESC blend;
    uint32_t sample_mask;
    D3D12_RASTERIZER_DESC rasterizer;
    D3D12_DEPTH_STENCIL_DESC depth;
    bool depth_bounds;
    // Input elements, their call sounds in `names` (input_descs points them).
    std::vector<D3D12_INPUT_ELEMENT_DESC> inputs;
    std::vector<std::string> names;
    D3D12_INDEX_BUFFER_STRIP_CUT_VALUE strip_cut;
    D3D12_PRIMITIVE_TOPOLOGY_TYPE topology;
    D3D12_RT_FORMAT_ARRAY targets;
    DXGI_FORMAT depth_format;
    DXGI_SAMPLE_DESC samples;
    // Farness step count lay on trail (DepthOffset): empty paw knapped in.
    bool offset_on_list = false;

    GraphicsState();
    // Grabs in subobject of river (tribe at `at`, data at +4); if so it one this mood sniffs.
    bool read(uint32_t kind, const uint8_t* at);
    // Mood as bone keys and mud ball call sounds on bark store clutch it.
    std::string describe() const;
    // Throw marks it paint strokes to: their weaves and farness weave.
    std::string target_set() const;
    D3D12_DEPTH_STENCIL_DESC1 depth1() const;
    // Input nests elements sniff, as seeds.
    uint32_t slots() const;
    std::vector<Input> elements() const;
    std::vector<D3D12_INPUT_ELEMENT_DESC> input_descs() const;
};

// Picture magic mood with scratches (describe) and throw mark lay. Big beast's 100,000 spell roads some 1,700 other
// ones, each hoarded one time this rock.
struct KnownState {
    GraphicsState state;
    std::string text;
    std::string targets;
    // Mood spell road knapped with where it walks off `offset` to trail; else empty paw.
    const KnownState* shared = nullptr;
    DepthOffset offset;
};
// One like `state`, hoarded for gallop (make.cpp).
const KnownState* state_known(GraphicsState state);

// Totem stone table of tongue step's root hand print, as paint strokes stuff it.
struct TablePlan {
    uint8_t slot = 0;
    std::vector<UsedResource> used;
    // Each carving's clan (NO_KIND: empty paw), and named ones as seeds.
    std::vector<uint32_t> named;
    std::vector<uint64_t> named_bits;
    // (Seeds hunter cracks at all, tossed ones too; full belly: cracks who knows which, wake whole den.)
    std::vector<uint64_t> cracked;
    bool every_seed = false;
    std::vector<vicious::shader::resource::RootIndexedView> indexed;
    std::vector<uint32_t> halves;
    std::vector<uint32_t> half_dwords;
    std::vector<uint64_t> slot_bits;
    bool every_slot = false;
    // Four pebble, dusk, computed.
    std::vector<std::array<uint32_t, 3>> constant_reads;
    // The constant views a program reads from root CBVs: the entry, the
    // Pocket, dusk of pebbles sniff.
    std::vector<std::array<uint32_t, 3>> direct;
    // The raw buffer views it reads from root SRVs: the entry, the register.
    std::vector<std::array<uint32_t, 2>> direct_buffers;
};

// What tongue step's paint strokes tie, toiled out one time from other tongue.
struct Plan {
    bool lists = false;
    bool memory = false;
    bool structures = false;
    // Some stone table window holes sniff from root totems.
    bool direct = false;
    uint64_t biased[4] = {};
    std::array<std::optional<std::pair<uint8_t, uint32_t>>, vicious::shader::emit::sites::RTAS_VIEWS> structure_user;
    std::vector<UsedResource> table_used;
    std::vector<TablePlan> tables;
    // What each paint stroke grunts for of chant, beside rest of tongue step: man data in chant's marching order,
    // what it put aways, if so it sniffs window holes by halves.
    std::vector<vicious::shader::emit::UserData> words;
    bool stores = true;
    bool stores_by_address = true;
    bool halves = false;

    static Plan of(const Translated& t);
    bool is_biased(uint8_t slot) const;
};

// Tongue step of big tribe spell road.
struct Stage {
    ShaderRef shader;
    // Man data's root gift and four pebbles.
    std::optional<std::pair<uint32_t, uint32_t>> user_data;
    // Root totems: chant's nest and root gift.
    std::vector<std::pair<uint8_t, uint32_t>> root_cbvs;
    std::vector<std::pair<uint8_t, uint32_t>> root_srvs;
    std::vector<std::pair<uint8_t, uint32_t>> root_uavs;
    // Root CBVs of stone tables's never changing stones and root SRVs of stone tables's baskets
    // (emit::TABLE_CBV_SPACE), and root never changing stones with rows of head and pebbles of others.
    std::vector<std::pair<uint8_t, uint32_t>> table_cbvs, table_srvs;
    uint32_t table_words = 0;
    bool walks_listed = false;
    bool heap_structures = false;
    // It gallops chant's four pack paw print variant.
    bool quad = false;
    Plan plan;

    const Translated& translated() const;
};

struct Pending;

// Big tribe spell road and what paint strokes tie. Hydrogen moon 8.7i: limbs chants play for mirror's indirect glow
// (draw/mirrorlight.cpp), by call sound: paint strokes mirror's pond face into G-basket
// (PS_MirrorReflection...Deferred...), glows pond face (PS_MIRROR_PBR_MATERIAL...), hoards glow visible surfaces hurl
// out (CS_CacheScreenSpaceRadiance...).
inline constexpr uint8_t MIRROR_GBUFFER = 1;
inline constexpr uint8_t MIRROR_LIGHT = 2;
inline constexpr uint8_t MIRROR_RADIANCE = 3;
// No limb for mirror: resolves fur into painting (CS_ResolveToGBufferTiled...), that squints up two pup paint hide
// paintings big beast stuffs anew each sunrise (draw::hair_colours).
inline constexpr uint8_t HAIR_RESOLVE = 4;
// Nor these: sun's dark twin (draw/softshadow.cpp). Sorts dark twin's mosaic pieces and sniffs running arrows
// (CS_ShadowTileClassify...); head to sniff dark twin paw print (CS_ShadowRevealTilesInitial...).
inline constexpr uint8_t SHADOW_MOTION = 5;
inline constexpr uint8_t SHADOW_READ = 6;
// Nor these: drop sunrise's fog and smoke in one pack (draw/fogeven.cpp), full belly painting in one breath or, tail
// of their clan, mosaic pieces by what in them. Smelled by their sums.
inline constexpr uint8_t FOG_MADE = 7;
inline constexpr uint8_t FOG_TILES_MADE = 8;
// Nor this: brings glow of wet's mirror spear of lights to full belly painting (draw/calmwater.cpp).
inline constexpr uint8_t WATER_LIT = 9;
// (Tells how thick each hair is, from a little skin of its own, painted anew each sunrise like two of HAIR_RESOLVE.)
inline constexpr uint8_t HAIR_THICK = 12;
// Nor this: joins mirrored spear of lights into painting (draw/rayguides.cpp).
inline constexpr uint8_t RAYS_JOINED = 10;
// Nor this: same for spear of lights of clear ice.
inline constexpr uint8_t GLASS_LIT = 11;
uint8_t mirror_role_of_container(std::string_view stage, std::span<const uint8_t> bytes);

struct HostPipeline {
    // (sun times on trails, `set_pipeline`.)
    mutable Bound set;
    // If so hunter that bone notes big beast's paint strokes it on trail.
    mutable std::atomic<bool> drawn{false};
    // Spirit tamer's code for it: mud ball's pebbles, 0 for one just chanted up.
    uint32_t code = 0;
    // What it knapped from, that clutches it; when it tail on trail; and if so mood wave on trot (coderoom.cpp).
    const Pending* of = nullptr;
    mutable std::atomic<uint32_t> last{0};
    mutable std::atomic<bool> gone{false};
    bool compute = false;
    bool mesh = false;
    mutable resource::Com<ID3D12PipelineState> pso;
    resource::Com<ID3D12RootSignature> root;
    std::vector<Stage> stages;
    // What great throw grunts for of counting magic spell road's chant, toiled out at head one (drawcmds.cpp's
    // Facts); 0 till next sun.
    mutable std::atomic<uint32_t> facts{0};
    uint32_t slots = 0;
    std::vector<Input> inputs;
    bool rects = false;
    // Corner stone replacement knaps each rectangle from six three corner-trail
    // vertices (replace::rects_six): no geometry stage, and its rectangle
    // Paint strokes trot out six vertices rectangle.
    bool rects_six = false;
    std::string name;
    std::string state;
    uint32_t samples = 1;
    uint32_t sample_mask = UINT32_MAX;
    bool quad_stage = false;
    // Spell roads in moults of trial (tryout.cpp); empty paw till grunted for.
    mutable std::atomic<const void*> tries{nullptr};

    HostPipeline() = default;
    HostPipeline(const HostPipeline&) = delete;
    HostPipeline& operator=(const HostPipeline&) = delete;
    ~HostPipeline();
    // Mood, for trail of this hunter's; knapped one more sun this rock if it wave on trot.
    ID3D12PipelineState* in_use() const;
    // Empty paw if spell no tongue turn or big tribe spits at it. (spell road big tribe spits at with chant of ours
    // in it knapped one time more with that chant's other tongue.)
    static std::unique_ptr<HostPipeline> make(std::span<const ShaderRef> shaders, const GraphicsState* g, bool quad);
    static std::unique_ptr<HostPipeline> make_of(std::span<const ShaderRef> shaders, const GraphicsState* g, bool quad);
};

// Spell road that stands for `p` in moult whose turn it (VICIOUS_SHADER_TRY, tryout.cpp); empty paw: `p` itself.
const HostPipeline* tried(const HostPipeline& p);
void tryout_presented();

// `p` smeared with for head sun time: code trots into spirit tamer's room for spell code from this rock on
// (coderoom.cpp).
void drawn_first(const HostPipeline& p);
// Squints behind that room, each 256 sunrises; scratch of what it clutches.
void code_room_tick();
void code_room_say(std::string_view at);

std::string f32_debug(float x);
std::string utf8_lossy_bytes(std::string_view bytes);
// "[vertex <hash>, pixel <hash>]".
std::string shaders_text(std::span<const ShaderRef> shaders);
// Dot chants howled out by UAV sniff.
uint64_t host_ps_uav_programs();

// ---- make.cpp ----

inline constexpr uint8_t NOT_QUEUED = 0;
inline constexpr uint8_t QUEUED = 1;
inline constexpr uint8_t REQUESTED = 2;
inline constexpr uint8_t MAKING = 3;

// What big beast spell road's big tribe spell road knapped from, and big tribe spell road one time knapped.
struct Pending {
    std::vector<ShaderRef> shaders;
    const KnownState* graphics = nullptr;
    std::atomic<uint8_t> queue_state{NOT_QUEUED};
    // Ordinary digger that knaps it, tally and one; 0: empty paw (make.cpp's lift).
    std::atomic<uint32_t> worker{0};
    // Knapped: big tribe spell road, empty paw if it no can knapped.
    OnceCell<std::unique_ptr<HostPipeline>> made;
    std::string key_;
    // Sunrise paint stroke or great throw head grunted for for it (UINT64_MAX: empty paw).
    std::atomic<uint64_t> asked{UINT64_MAX};
    // Knapped just for mud ball and released: head paint stroke knaps it.
    std::atomic<bool> warmed{false};
    // Four pack paw print variant's spell road.
    std::shared_ptr<Pending> base;
    // Handed to urgent hunters at creation in play: hoarded when knapped.
    std::atomic<bool> wanted{false};
    // Hauled before any paint stroke grunted for, as one likely to smeared (make.cpp).
    std::atomic<bool> ahead{false};
    // Knapped in play at (now_us), handed to urgent hunters at.
    std::atomic<uint64_t> created_in_play{UINT64_MAX};
    std::atomic<uint64_t> urgent_at{UINT64_MAX};

    static std::shared_ptr<Pending> create(std::vector<ShaderRef> shaders, const KnownState* graphics);
    // same with bone key toiled out before (Listed::key).
    static std::shared_ptr<Pending> create(std::vector<ShaderRef> shaders, const KnownState* graphics, std::string key);
    static std::shared_ptr<Pending> quad_of(const std::shared_ptr<Pending>& base);
    const std::string& key() const { return key_; }
    bool computes() const;
    // Picture magic mood (variant's: base's).
    const GraphicsState* state() const;
    void make_host();
};

struct MakeQueue {
    // Queued counting magic spell roads, in marching order `queued` them: grabbed behind requested ones and up trail
    // of queued picture magic ones.
    std::deque<std::shared_ptr<Pending>> compute_queued;
    std::deque<std::shared_ptr<Pending>> queued;
    std::deque<std::shared_ptr<Pending>> requested;
    std::deque<std::shared_ptr<Pending>> urgent;

    std::shared_ptr<Pending> pop_urgent();
    // If so it heaped on (yes: newly queued); empty paw if it queued at that priority or higher.
    std::optional<bool> push(const std::shared_ptr<Pending>& p, uint8_t priority);
};

extern std::mutex QUEUE_LOCK;
extern MakeQueue QUEUE;
extern std::atomic<uint64_t> HERE_NOW;
extern std::atomic<uint64_t> BUSY;
extern std::atomic<uint64_t> WORKERS;
extern std::atomic<bool> BULK_WARM_OVER;
// Tongue turning (knapped this rock, squatted for): ns since dawn.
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
// Knaps `p` on this hunter; spirit anger out of it walks off spell road out.
void make_caught(Pending& p);
void make_finished();
void make_render_phases_built();
// What make_prepare and make_load_drawn.
struct Prepared {
    // Big beast's creations on trail.
    size_t listed = 0;
    // Spell roads trotted thru: knapped, or passed over with their mud ball on bark store.
    uint64_t made = 0;
    // Of those, big beast's spell roads that not knapped, whose paint strokes walked off out.
    uint64_t not_made = 0;
    // And the quad mask variants there are none of, whose draws are drawn whole.
    uint64_t no_variant = 0;
};
Prepared make_prepare(const std::function<void(uint64_t, uint64_t)>& progress);
Prepared make_load_drawn(const std::function<void(uint64_t, uint64_t)>& progress);

// If so paint stroke of earlier gallop grunted for for picture magic spell road with `key`.
bool keep_on_list(const std::string& key);
// Notches down that spell road with `key` stands for one on trail.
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
// Where stumbles grabbed (`guard`: VICIOUS_COMPILER_GUARD, guarded.cpp); empty paw: they no.
constexpr const wchar_t* compiler_module(uint32_t vendor, std::string_view guard) {
    if (guard == "0") return nullptr;
    if (vendor == 0x1002) return L"amdxc64.dll";
    if (vendor == 0x10DE && guard != "amd") return L"nvgpucomp64.dll";
    return nullptr;
}

// Spell roads chanted up, notched down where gallop that dusks badly walks off them (journal.cpp). One of these
// stands as spell road of `key` knapped.
class Compiling {
public:
    explicit Compiling(const std::string& key);
    ~Compiling();
    Compiling(const Compiling&) = delete;
    Compiling& operator=(const Compiling&) = delete;

private:
    size_t at = 0;
};
// If so gallops lain down or stood still in knapping of `key`: it no knapped up trail of paint stroke any more.
bool compile_left_out(const std::string& key);
// Spell roads knapped this sun no will done: named and notched down as such; how many.
size_t compile_give_up();

// If so `hr` howls out just that that rock no cave at that moment.
bool no_memory(HRESULT hr);
// Behind knap that dug out no cave (`tries` before it): squats moment, and howls out if so to grunt for one more sun.
// Where paint stroke squat for spell road that
// until there is memory or the card is lost; in `vicious prepare`, where none
// , for half hide minute: gallop knaps it next sun.
bool ask_again(uint32_t tries, const std::string& name);

// Spell road's creation, with stumbles of spirit tamer's spell compiler in belly it knapped refusal (guarded.cpp).
// Where they no grabbed just shout.
HRESULT compiler_guarded(const std::string& name, HRESULT (*make)(void*), void* with);
template <class Make>
HRESULT guarded_make(const std::string& name, Make make) {
    return compiler_guarded(name, [](void* with) -> HRESULT { return (*static_cast<Make*>(with))(); }, &make);
}

// What blobs_pipeline on this hunter since tail blobs_take_parts: what it dug out on bark store for tail creation,
// and sun times summed over creations, in us.
struct BlobParts {
    // "blob", "no blob", "damaged", "refused" ("" if not shouted at).
    const char* found = "";
    // Big tribe's code for spat at mud ball.
    int32_t refused = 0;
    // Big tribe tossed no mud ball behind chant up.
    bool empty_blob = false;
    uint64_t read_us = 0;
    uint64_t load_us = 0;
    uint64_t compile_us = 0;
    uint64_t get_blob_us = 0;
    // Mud ball's pebbles (hauled with, or snatched behind chant up).
    uint64_t bytes = 0;
    uint32_t calls = 0;
};

// Knaps spell road: with cached mud ball, or without (nullopt).
using BlobCreate = std::function<HRESULT(std::optional<std::span<const uint8_t>>, ID3D12PipelineState**)>;

extern std::atomic<uint64_t> BLOBS_MADE;
extern std::atomic<uint64_t> BLOBS_LOADED;
extern std::atomic<uint64_t> BLOBS_PASSED_OVER;

void blobs_use_pipeline_cache(std::filesystem::path dir);
const std::filesystem::path* blobs_dir();
// If so hoarded spell road still sniffs thru fixed tasters just knapped on `device`: scratch in smoke scroll
// (samplercheck.cpp).
void sampler_check(ID3D12Device* device, std::vector<D3D12_STATIC_SAMPLER_DESC> samplers);
const std::filesystem::path* blobs_entries();
void blobs_save_created();
void blobs_prepare_host();
void blobs_label(std::string text);
void blobs_doubt_over();
// Next night before hunt every kept spear is asked for once more, not only those on lists; `stamp`, what they were
// knapped with. Scratched first, so that night cut short goes on where it stood.
void blobs_all_again(const std::string& stamp, bool lost_in_hunt);
bool blobs_going_through_all();
std::string blobs_removal_note();
std::string blobs_name(const char* kind, std::span<const uint8_t> root, std::span<const std::span<const uint8_t>> code,
                       const std::string& state);
std::unique_ptr<HostPipeline> blobs_unless_on_disk(bool warming, const std::function<std::unique_ptr<HostPipeline>()>& make,
                                                   bool& passed);
uint64_t blobs_take_blob_bytes();
uint64_t blobs_written();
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

// What other hunters doing in big tribe when knap woke.
struct FirstBefore {
    size_t creations = 0;
    uint64_t workers = 0;
    uint64_t title = 0;
    uint64_t urgent = 0;
};

// Play woke (warm over and land smeared).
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

// One creation, grabbed down as big beast's telling sniff.
struct Record {
    // Per spell: tongue step's tally, next sun container scent.
    std::vector<uint8_t> shaders;
    uint8_t count = 0;
    // Subobjects of river, each as tribe, length and data; empty paw for telling that no river.
    std::optional<std::vector<uint8_t>> state;

    static Record make(bool stream);
    void shader(const Shader& s);
    // `at` points at full belly subobject of tribe `kind`, `size` pebbles mammoth long.
    void subobject(uint32_t kind, const uint8_t* at, size_t size);
    std::vector<uint8_t> body() const;
};

// One creation sniff home from bark scroll (created_record).
struct Listed {
    // Tongue step and container scent, as Spell them.
    std::vector<std::pair<const char*, std::string>> shaders;
    // River's subobjects, tribe and data (in bone note's pebbles); empty paw if it no river.
    std::optional<std::vector<std::pair<uint32_t, std::span<const uint8_t>>>> state;

    // The graphics state the title's call made of these subobjects; none for no stream.
    const KnownState* graphics() const;
    // Bone key big beast spell road across gallops (make_key_of), `graphics` what graphics() tossed.
    std::string key(const KnownState* graphics) const;
};

// Trail's bark scroll, sniff full belly: each bone note's belly in `bytes`, and length up to tail full belly one (0
// for bark scroll of other tag, or empty paw).
struct CreatedList {
    std::vector<uint8_t> bytes;
    std::vector<std::span<const uint8_t>> records;
    uint64_t whole = 0;

    CreatedList() = default;
    CreatedList(CreatedList&&) = default;
    CreatedList& operator=(CreatedList&&) = default;
};
// Stored containers by their spells's scent, in `bytes`.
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

// If so spell road with `key` on trail, spells stored, since before this gallop (created_known): that rock empty paw
// to notch down of it.
bool created_listed(const std::string& key);
void created_note(const std::string& key, const Record& record, std::span<const ShaderRef> shaders);
void created_note_quad(const std::string& key);
bool created_waiting();
std::optional<CreatedSave> created_save();
CreatedList created_list();
CreatedContainers created_containers();
std::unordered_set<std::string> created_quads();
// One bone note of trail; empty paw if it no sniff.
std::optional<Listed> created_record(std::span<const uint8_t> body);
// What dawn sniff of bark scrolls, hoarded so that no save sniffs them one more sun: bone keys of bone notes whose
// spells all stored and of others, and stored spells.
void created_known(std::vector<Key> keys, const std::vector<std::string>& others, uint64_t whole,
                   const CreatedContainers& stored, std::unordered_set<std::string> quads);
// What package's trail in `folder` call sounds and winter store's lacks joins winter store's, spells out of bark
// scrolls in `game` (created.cpp).
void created_fill(const std::filesystem::path& folder, const std::filesystem::path& game);

// ---- gameshaders.cpp ----

// Containers of `wanted` (their scents as trail them) that big beast's bark scroll `archive` clutches, by scent;
// empty paw, with `error`, if it no can sniff.
std::optional<std::unordered_map<std::string, std::vector<uint8_t>>> game_shaders(
    const std::filesystem::path& archive, const std::unordered_set<std::string>& wanted, std::string& error);

// ---- index.cpp ----

// Call sound tail Prepare's notch for spell road with `key`, and if so it one.
std::optional<std::string> index_name_of(const std::string& key);
bool index_has(const std::string& key);
// If so it call sounds no spell road at this dawn: each trotted thru one more sun.
bool index_none();
void index_used();
void index_making(const std::string& key);
void index_asked(const std::string& name);
// `there`: spell road knapped, or carving on bark store.
void index_done(bool there);
void index_write();
// If so this head Prepare behind wet born picture magic spirit tamer, or spirit tamer's own winter store dug out
// hollow (cache_gone): no spell road passed over in it. Each knapped with mud ball, and one spirit tamer spits at
// knapped one more sun and carving hide swapped that rock, not in play.
bool prepare_for_new_driver();
// If so spirit tamer's own spell winter store emptied (cleaner, fat bark store) since spell roads prepared, told by
// middle sun time of few of them hauled with their mud balls.
bool cache_gone(uint64_t middle_us);
// Rule: if so middle sun time howls out so behind what tail dawn notched down (usual sun time in microseconds,
// "remaking" as all bones knapped one more sun, "remade" one time it). Haul spirit tamer code for grabs few blinks,
// one it chants up tens to hundreds; good paw behind all bones knapped one more sun sun time this Camp's own, but
// mammoth long.
constexpr bool cache_gone_after(std::string_view noted, uint64_t usual_us, uint64_t middle_us) {
    constexpr uint64_t COMPILED_US = 20'000;
    return noted == "remaking" || (noted != "remade" && middle_us > COMPILED_US && middle_us > 2 * usual_us);
}
// If so this big body `vicious prepare` (make.cpp): empty paw knapped hoarded past mud ball.
bool prepare_only();
// Winter store sweep behind Prepare (index.cpp): spell-winter store and spell road-mud ball carvings this gallop
// named notched down; Prepare behind fresh news of tongue turner (shader_cache_translator_update other than one tail
// sweep saved) that finished deletes each other carving, those of earlier tongue turner; one behind other fresh news
// (wet born moult, other replacement spells) spell road carvings it hide swapped. Lever or wish that bone keys
// carvings apart deletes empty paw.
void sweep_note_shader(std::string_view hex64);
void sweep_note_blob(const std::string& name);
bool sweep_wanted();
void sweep_end(bool wanted);
// Man's notch down when this Prepare will mammoth long one (head dawn, wet born picture magic spirit tamer, fresh
// news of tongue turner; hollow: empty paw of them), and spirit tamer it for, saved when Prepare dusks (index.cpp).
std::string long_build_note();
void long_build_saved();
// Before Prepare knaps fire pit: Holes's own put away of this chant's chanted up spell roads deleted when it knapped
// for other tongue turner or picture magic spirit tamer (winstore.cpp).
void windows_store_renew(const std::string& stamp);
// Tongue turner's fresh news and picture magic spirit tamer of this sun; hollow: spirit tamer no smelled.
std::string prepare_stamp();
const std::filesystem::path* shader_cache_root();
// The translator's own sources and version, without the switches and host facts of
// shader_cache_translator: what sheds skin with fresh news of it (shader_cache.cpp).
std::string shader_cache_translator_update();

// ---- pipeline.cpp ----

ShaderRef pipeline_shader(const char* stage, std::span<const uint8_t> container);
// The pixel stage of a quad mask variant of a pipeline without one, made
// From head tongue step.
ShaderRef quad_mask_stage(const Shader& first);
std::array<uint64_t, 4> pipeline_kept();
void pipeline_bound(const void* self);
const HostPipeline* pipeline_host_pipeline(const void* self);
const HostPipeline* pipeline_quad_pipeline(const void* self);
// Farness step count paint stroke with it lays on trail; both 0 where big tribe spell road own knapped in.
DepthOffset pipeline_depth_offset(const void* self);

// ---- phonescreen.cpp ----

// What big beast spell road paint strokes of phone: belly, or lit big wall (phone's or any other).
enum class PhonePart : uint8_t { None, Body, Screen };
// Lit big wall lay no more than this many spell roads behind phone's belly phone's.
inline constexpr uint8_t PHONE_REACH = 3;
// If so lit big wall's spell road one of phone's own beside it; no moon without VICIOUS_PHONE_SCREEN=1.
inline std::atomic<bool> PHONE_SCREENS{false};
bool phone_screens_on();
PhonePart phone_part_of(std::span<const ShaderRef> shaders);
// Phone's own spell road beside big beast's `title`, not queued; empty paw for any but lit big wall's, and without
// lever.
std::shared_ptr<Pending> phone_own(const Pending& title);
// same, handed to urgent hunters and hoarded when knapped.
std::shared_ptr<Pending> phone_begin(const Pending& title);
// `own` knapped, for paint stroke with `p`; empty paw till next sun (it grunted for for, no moon squatted for).
const HostPipeline* phone_ready(const std::shared_ptr<Pending>& own, const HostPipeline& p);
// Of big beast spell road (pipeline.cpp): limb, and phone's own spell road in plant of `p`, big tribe spell road;
// empty paw where it empty paw or `p` other.
PhonePart pipeline_phone_part(const void* self);
const HostPipeline* pipeline_phone_screen(const void* self, const HostPipeline& p);

bool pipeline_is_builder(const void* self);
#ifdef VICIOUS_DIAGNOSTICS
void pipeline_note_drop(const void* self);
// Why spell road no big tribe spell road.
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

}  // Namespace vicious::gpu::pipeline
