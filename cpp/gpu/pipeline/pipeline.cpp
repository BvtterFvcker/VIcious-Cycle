// Spell road moods. Both tellings dawn as on PC: root hand print, next sun spell tongue steps (five for picture
// magic, one for counting magic); rivers carry rest of picture magic mood as subobjects of standard tribes.
//
// Big tribe spell roads knapped on spell road's head paint stroke, not at creation: big beast knaps some 60,000 spell
// roads in head 20 heartbeats and paint strokes with few dozen (decision 0007, step 3). Spell containers chewed
// together by content scent and tongue turned one time, on head swing (decision 0003).
//
// Shortcut: just corner stone plus dot spell roads from rivers and counting magic spell roads snatch big tribe spell
// roads; net, tessellation and shape stones tongue steps, and plain picture magic telling, hoard their containers
// just. 32-pebble pebble bag behind head dress stays empty paw: big beasts just twin it inline, that our empty paw
// elder word-trail fence lines hoard from galloping.
#include "gpu/pipeline/shared.h"

#include <cctype>
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <set>
#include <unordered_map>

#include "bridge/gpudraw.h"
#include "bridge/translator.h"
#include "core/steps.h"
#include "gpu/resource/views.h"

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;

constexpr Iid PIPELINE_IIDS[4] = {
    guid(0x765a30f3, 0xf624, 0x4c6f, {0xa8, 0x28, 0xac, 0xe9, 0x48, 0x62, 0x24, 0x45}),
    PAGEABLE_IIDS[0],
    PAGEABLE_IIDS[1],
    PAGEABLE_IIDS[2],
};

struct Bytecode {
    const uint8_t* code;
    size_t size;
};

struct GraphicsHead {
    const void* root;
    // Corner stone, dot, domain, hull, shape stones.
    Bytecode stages[5];
};

struct ComputeHead {
    const void* root;
    Bytecode stage;
};

// Spell road described as river: bigness and subobjects, each tribe next sun data, padded to 8 pebbles.
struct StreamDesc {
    size_t size;
    const uint8_t* stream;
};

struct KeyHash {
    size_t operator()(const std::array<uint8_t, 32>& k) const noexcept {
        size_t h;
        std::memcpy(&h, k.data(), sizeof h);
        return h;
    }
};

// Each container spied, by fat content scent.
std::mutex SHADERS_LOCK;
std::unordered_map<std::array<uint8_t, 32>, ShaderRef, KeyHash> SHADERS;

// For cave scratches: containers hoarded and their pebbles, other tongues hoarded and pebbles of their big tribe
// code. Empty paw of them ever wave on trot.
std::atomic<uint64_t> KEPT[4]{};

#ifdef VICIOUS_DIAGNOSTICS
// Paint strokes and great throws let fall since tail take_drops, by reason.
std::mutex DROPS_LOCK;
std::unordered_map<std::string, uint64_t> DROPS;
// Dot chants tongue turned (or grabbed from winter store) whose killed fingers trot on with their four pack, and
// their kills (live_quad_kills).
std::atomic<uint64_t> LIVE_QUADS[2]{};
// Counting magic chants tongue turned (or grabbed from winter store), not hide swapped, whose old cave herds gallop
// as two big tribe herds that meet around their LDS accesses, with their meetings knapped and walked off out
// (HostShader::lds_meetings).
std::atomic<uint64_t> LDS_MEETINGS[3]{};
// Chants tongue turned (or grabbed from winter store) that sniff other fingers as old cave's fingers, and those
// grunts, by clan (lane_reads): dot sniffs within four pack, counting magic tastes with implicit derivatives,
// ds_bpermute_b32 in counting magic herd of 64.
std::atomic<uint64_t> LANE_READS[6]{};
#endif

// What middle man sniffs of container's old cave chants (tongue turner's facts).
struct ProgramFacts {
    bool stores = true;
    bool stores_by_address = true;
    bool stores_images = true;
    std::optional<std::array<uint32_t, 3>> threads;
    std::vector<UsedResource> used;
};

std::string bytes_text(const ViciousBytes& b) {
    return utf8_lossy_bytes(std::string_view(reinterpret_cast<const char*>(b.data), b.data ? b.len : 0));
}

// Facts of `container`'s chants; no with bad omen when container or chants no parse.
bool facts(std::span<const uint8_t> container, ProgramFacts& out, std::string& error) {
    ViciousProgramFacts f{};
    ViciousBytes used{};
    const int32_t ok = vicious_translator_facts(container.data(), container.size(), &f, &used);
    if (ok == 0) {
        error = bytes_text(used);
        if (used.data) vicious_translator_free(used);
        return false;
    }
    out.used.clear();
    const size_t words = used.data ? used.len / 4 : 0;
    for (size_t r = 0; r + 8 <= words; r += 8) {
        uint32_t w[8];
        std::memcpy(w, used.data + r * 4, sizeof w);
        out.used.push_back(UsedResource::of_row(w));
    }
    if (used.data) vicious_translator_free(used);
    out.stores = f.stores != 0;
    out.stores_by_address = f.stores_by_address != 0;
    out.stores_images = f.stores_images != 0;
    if (f.has_threads != 0) {
        out.threads = std::array<uint32_t, 3>{f.threads[0], f.threads[1], f.threads[2]};
    } else {
        out.threads.reset();
    }
    return true;
}

// Tongue turned of `host` and what middle man sniffs of old cave chants of container: if so their code can put away
// to baskets (Translated::stores), thru raw footpaths or to hide paintings, counting magic hunter-pack bigness, and
// hides tongue turned chant sniffs.
Translated native_half(HostShader host, ProgramFacts f) {
    Translated t;
    t.host = std::move(host);
    t.used = std::move(f.used);
    t.stores = f.stores;
    t.stores_by_address = f.stores_by_address;
    t.stores_images = f.stores_images;
    t.threads = f.threads;
    t.replaced = false;
    return t;
}

// For chant that no tongue turn, what replacement ties when bundle one with doorway
// (shader_replace_without_translation), and old cave hides code sniffs, as tongue turn tosses them.
std::optional<Translated> untranslated(std::span<const uint8_t> container, std::string_view hash, std::string_view stage) {
    auto host = shader_replace_without_translation(container, hash, stage);
    if (!host) return std::nullopt;
    ProgramFacts f;
    std::string error;
    if (!facts(container, f, error)) return std::nullopt;
    return native_half(std::move(*host), std::move(f));
}

// Other tongue of `container`, or with `quad_masked` four pack paw print variant.
std::optional<Translated> translate(std::span<const uint8_t> container, bool quad_masked, const std::string& without,
                                    std::string& error) {
    // Other tongue depends on it (window hole notch past capped meat pile).
    vicious_gpu_descriptor_probe_view_limit();
    ProgramFacts f;
    if (!facts(container, f, error)) return std::nullopt;
    HostShader host;
    const bool ok = quad_masked ? shader_cache_host_shader_quad_masked(container, host, error, without)
                                : shader_cache_host_shader(container, host, error, without);
    if (!ok) return std::nullopt;
    return native_half(std::move(host), std::move(f));
}

// If so old cave farness-trials dot chant of `container` before it
// runs (its depth control's test-before-the-program bit, 12, with no depth,
// Cut hide or coverage export, seeds 0 to 2 and 8). For lice hunt's tallys: other tongue declares such chant early
// farness and cut hide to big tribe if no throw outs's clans forbid it (shader/emit lower::early_depth), and four
// pack paw print variant no.
bool depth_first(std::span<const uint8_t> container) {
    return vicious_translator_depth_first(container.data(), container.size()) != 0;
}

// `cell`'s other tongue, knapped by `init` on head swing, sun time counted in TRANSLATION_NS if no it that rock old
// news.
template <typename F>
const Translated* timed(const OnceCell<std::optional<Translated>>& cell, F init) {
    if (const auto* t = cell.get()) return t->has_value() ? &**t : nullptr;
    const auto began = Clock::now();
    bool made_here = false;
    const auto& t = cell.get_or_init([&] {
        made_here = true;
        return init();
    });
    const auto ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - began).count());
    TRANSLATION_NS[made_here ? 0 : 1].fetch_add(ns, RELAXED);
    return t.has_value() ? &*t : nullptr;
}

// Old cave's spear of light-tracing hut builder (XboxBvhBuilder.dll; chants ones with spilled man-data stone table)
// no moon gallops: shouts grunted back by big tribe huts (bvh), so tongue steps dispatched just when those shouts no
// hooked. Spell roads knapped by DLL as any other; empty paw snatches big tribe spell road, and great throw of one
// let fall (paint stroke). If so `shaders` spell road of hut builder.
bool of_builder(const std::vector<ShaderRef>& shaders) {
    if (shaders.size() != 1) return false;
    const Shader& shader = *shaders[0];
    if (std::string_view(shader.stage) != "compute") return false;
    const Code c = shader.container.get();
    return vicious_translator_spilled(c.data(), c.size()) != 0;
}

struct Pipeline {
    Object object;
    uint32_t packet[8] = {};
    // If so trail tied it yet (spells logged next sun).
    std::atomic<bool> bound{false};
    // What big tribe spell road knapped from (each swung tongue step's container among it), and big tribe spell road
    // one time knapped (by digger: big beast letting go spell road meanwhile).
    std::shared_ptr<Pending> host;
    // Four pack paw print variant's (quad_pipeline): one queued at dawn if trail it (knap listed), else queued when
    // paint stroke head grunts for for it.
    OnceCell<std::shared_ptr<Pending>> quad;
    // One of spear of light-tracing hut builder's (of_builder): no moon knapped nor gallop.
    bool builder = false;
    // What paint stroke with it lays on trail (DepthOffset).
    DepthOffset offset;
    // What it paint strokes of phone, and for lit big wall phone's own spell road (phonescreen.cpp).
    PhonePart phone_part = PhonePart::None;
    std::shared_ptr<Pending> phone;
};
static_assert(offsetof(Pipeline, packet) == 0x10);

// Tongue step call sounds, in telling marching order.
constexpr const char* GRAPHICS_STAGES[5] = {"vertex", "pixel", "domain", "hull", "geometry"};

Pipeline& pipeline_of(const void* self) {
    // Big beast dances one of our spell roads.
    return *static_cast<Pipeline*>(const_cast<void*>(self));
}

// Hydrogen moon 8.7i: limb chant plays for mirror's indirect glow, by call sound container clutches, or HAIR_RESOLVE
// or SHADOW_* (0: empty paw).
uint8_t mirror_role_of_container(std::string_view stage, std::span<const uint8_t> bytes) {
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    if (stage == "compute") {
        if (text.find("CS_CacheScreenSpaceRadiance") != std::string_view::npos) return MIRROR_RADIANCE;
        if (text.find("CS_ShadowTileClassify") != std::string_view::npos) return SHADOW_MOTION;
        if (text.find("CS_ShadowRevealTilesInitial") != std::string_view::npos) return SHADOW_READ;
        return text.find("CS_ResolveToGBufferTiled") != std::string_view::npos ? HAIR_RESOLVE : 0;
    }
    if (stage != "pixel") return 0;
    if (text.find("PS_MIRROR_PBR_MATERIAL") != std::string_view::npos) return MIRROR_LIGHT;
    // PS_MirrorReflection, next sun Deferred within same call sound.
    for (size_t at = text.find("PS_MirrorReflection"); at != std::string_view::npos;
         at = text.find("PS_MirrorReflection", at + 1)) {
        size_t end = at;
        while (end < text.size() && (std::isalnum(static_cast<unsigned char>(text[end])) || text[end] == '_')) ++end;
        if (text.substr(at, end - at).find("Deferred") != std::string_view::npos) return MIRROR_GBUFFER;
    }
    return 0;
}

// Chewed together container for `bytes`.
ShaderRef shader_of(const char* stage, std::span<const uint8_t> bytes) {
    const auto full = blake3_hash(bytes);
    std::lock_guard g(SHADERS_LOCK);
    auto& slot = SHADERS[full];
    if (!slot) {
        KEPT[0].fetch_add(1, RELAXED);
        KEPT[1].fetch_add(bytes.size(), RELAXED);
        auto s = std::make_shared<Shader>();
        s->stage = stage;
        s->hash = hex(full).substr(0, 16);
        s->mirror = mirror_role_of_container(stage, bytes);
        if (s->hash == "db967f7b25eba39a" || s->hash == "e1a4af1d3785a7ab") s->mirror = FOG_MADE;
        if (s->hash == "982f3cccd5c04294") s->mirror = FOG_TILES_MADE;
        if (s->hash == "9a33a94e28209a2f") s->mirror = WATER_LIT;
        if (s->hash == "72f552f4553fb5f9" && core::step_asked("J6")) s->mirror = HAIR_THICK;
        if (s->hash == "63381c3250b287fa") s->mirror = RAYS_JOINED;
        if (s->hash == "1069ceb574bc92ca") s->mirror = GLASS_LIT;
        s->container = Kept(std::vector<uint8_t>(bytes.begin(), bytes.end()));
        slot = std::move(s);
    }
    return slot;
}

// Tongue step's container, if it one.
ShaderRef copy(const char* stage, const Bytecode& code) {
    if (code.code == nullptr || code.size == 0) return nullptr;
    // Big beast dances `size` pebbles of spell code.
    return shader_of(stage, {code.code, code.size});
}

HRESULT query(const void* self, const uint8_t* iid, const void** out) {
    return answer(resource::PIPELINE, iid, is(iid, PIPELINE_IIDS) ? self : nullptr, out);
}
uint32_t release(const void* self) { return release_boxed<Pipeline>(self); }

// IUnknown 3, thing 4, fire pit child 1, spell road 3.
const void* const* functions() {
    static const Table<24> table = [] {
        Table<24> t(resource::PIPELINE, true);
        t.set(0, &query);
        t.set(2, &release);
        return t;
    }();
    return table.slots;
}

// `record`: what big beast's telling clutches beside spells, for trail; grunted for just for spell road it lacks.
template <class F>
HRESULT hand_out_pipeline(std::vector<ShaderRef> shaders, const KnownState* graphics, F&& record, const uint8_t* iid,
                          const void** out) {
    if (enabled(Level::Trace, TARGET)) log(Level::Trace, TARGET, std::format("pipeline: created shaders={}", shaders_text(shaders)));
    const bool builder = of_builder(shaders);
    // big-beast own bone key, for trail on bark store; big tribe's spell road one for several of big beast's
    // (KnownState::shared).
    const KnownState* const shared = graphics ? graphics->shared : nullptr;
    auto host = Pending::create(std::move(shaders), shared ? shared : graphics);
    const std::string own_key = shared ? make_key_of(host->shaders, graphics) : host->key();
    // Hut builder's no moon knapped; each other queued for diggers this sun, and listed for one behind dawn.
    if (!builder && !host->shaders.empty()) {
        if (!created_listed(own_key)) {
            Record r = record();
            for (const auto& s : host->shaders) r.shader(*s);
            created_note(own_key, r, host->shaders);
        }
        host = make_created(std::move(host));
    }
    auto* p = new Pipeline;
    p->object.functions = functions();
    p->host = std::move(host);
    p->builder = builder;
    if (shared) p->offset = graphics->offset;
    if (!builder && phone_screens_on()) {
        p->phone_part = phone_part_of(p->host->shaders);
        if (p->phone_part == PhonePart::Screen) p->phone = phone_begin(*p->host);
    }
    return hand_out(resource::PIPELINE, p, iid, PIPELINE_IIDS, out);
}

// Subobject tribe's bigness (tribe included), and tongue step it if it spell. Old cave tallys amplification and net
// spells 23 and 24 (PC: 24 and 25); own tribes from 25 on no sized yet.
bool subobject(uint32_t kind, size_t& size, const char*& stage) {
    stage = nullptr;
    switch (kind) {
        case 1: stage = "vertex"; break;
        case 2: stage = "pixel"; break;
        case 3: stage = "domain"; break;
        case 4: stage = "hull"; break;
        case 5: stage = "geometry"; break;
        case 6: stage = "compute"; break;
        case 23: stage = "amplification"; break;
        case 24: stage = "mesh"; break;
        case 0: size = 16; return true;
        case 12:
        case 19: size = 24; return true;
        case 7:
        case 15: size = 40; return true;
        case 8: size = 336; return true;
        case 10: size = 48; return true;
        case 11: size = 56; return true;
        case 17: size = 16; return true;
        case 21: size = 64; return true;
        case 22: size = 32; return true;
        case 9:
        case 13:
        case 14:
        case 16:
        case 18:
        case 20: size = 8; return true;
        default: return false;
    }
    size = 24;
    return true;
}

// Each subobject of river to `f`: tribe, tongue step it spell of (empty paw: empty paw), plant and bigness. Dusks at
// one of tribe not sized this rock: that tribe and plant.
template <class F>
std::optional<std::pair<uint32_t, size_t>> each_subobject(const StreamDesc& desc, F&& f) {
    size_t at = 0;
    while (at + 8 <= desc.size) {
        // In belly river big beast dances.
        uint32_t kind;
        std::memcpy(&kind, desc.stream + at, 4);
        size_t size = 0;
        const char* stage = nullptr;
        if (!subobject(kind, size, stage)) return std::pair{kind, at};
        f(kind, stage, desc.stream + at, size);
        at += size;
    }
    return std::nullopt;
}

}  // Namespace

ShaderRef pipeline_shader(const char* stage, std::span<const uint8_t> container) { return shader_of(stage, container); }

// ---- Translated and Shader ----

Code Translated::dxil() const {
    if (code.is_empty()) return Code::borrowed(host.dxil);
    return code.get();
}

void Translated::seal(Lent::Again again) {
    // (replacement's code wanders in from bark scroll, not from winter store)
    if (again && !replaced && !host.dxil.empty()) code = Kept(std::exchange(host.dxil, {}), std::move(again));
}

std::vector<uint8_t> Shader::code_again(bool quad_masked) const {
    const Code container_code = (whole ? whole->container : container).get();
    HostShader made;
    std::string error;
    const bool ok = quad_masked ? shader_cache_host_shader_quad_masked(container_code.span(), made, error, without)
                                : shader_cache_host_shader(container_code.span(), made, error, without);
    if (!ok) {
        logf(Level::Error, TARGET, "shader code: not made again stage={} hash={} error={}", debug_str(stage), hash, error);
        return {};
    }
    return std::move(made.dxil);
}

const Translated* Shader::translated() const {
    return timed(translated_, [&]() -> std::optional<Translated> {
        const Code container_code = (whole ? whole->container : container).get();
        const std::span<const uint8_t> c = container_code.span();
        std::string error;
        std::optional<Translated> done;
        {
            VICIOUS_GPU_ZONE("shader translation");
#ifdef VICIOUS_TRACY
            if (vicious_zone_.open) {
                const std::string text = std::format("{} {}", stage, hash);
                vicious_tracy_zone_text(vicious_zone_.zone, text.data(), text.size());
            }
#endif
            done = translate(c, false, without, error);
        }
        // Replacement that brings doorway, knapped from old cave way of lying (shader_replace_without_translation):
        // for chant that no tongue turn, or in skin of other tongue's (hoarded, replacement spat at).
        bool without = false;
        std::optional<Translated> kept;
        if (!plain && (!done || shader_replace_own_interface(hash, stage))) {
            if (auto t = untranslated(c, hash, stage)) {
                if (!done)
                    logf(Level::Debug, TARGET,
                         "shader: does not translate, its replacement is used without a translation stage={} hash={} "
                         "error={}",
                         debug_str(stage), hash, error);
                kept = std::exchange(done, std::move(t));
                without = true;
            }
        }
        // VICIOUS_SHADER_SAVE=<dir>: each spell as big beast tossed it (.cdxil) and as tongue turned (.dxil), by
        // scent fall smoke signs call sound it with
        if (const auto dir = env_os("VICIOUS_SHADER_SAVE")) {
            const std::filesystem::path folder(*dir);
            std::error_code ec;
            std::filesystem::create_directories(folder, ec);
            const std::string stem = std::format("{}.{}", hash, stage);
            {
                std::ofstream f(folder / (stem + ".cdxil"), std::ios::binary | std::ios::trunc);
                if (f) f.write(reinterpret_cast<const char*>(c.data()), std::streamsize(c.size()));
            }
            if (done) {
                std::ofstream f(folder / (stem + ".dxil"), std::ios::binary | std::ios::trunc);
                if (f) f.write(reinterpret_cast<const char*>(done->host.dxil.data()), std::streamsize(done->host.dxil.size()));
            }
        }
        // Our own code for chant in skin of other tongue's, bindings other tongue's (shader_replace); behind save,
        // that hoards tongue turner's throw out.
        if (plain) {
            if (done) done->replaced = false;
        } else if (done) {
            const auto applied = shader_replace_apply(hash, stage, done->host);
            done->replaced = applied.has_value();
            if (without && !applied) {
                done = std::move(kept);
                if (done)
                    done->replaced = false;
                else
                    error = "it does not translate, and its replacement was refused";
            }
        } else {
            shader_replace_untranslated(hash, stage);
        }
        if (done && !tried.empty()) {
            if (!tried_entry) {
                done->host.dxil = tried;
            } else if (auto own = shader_cache_decode(tried); own && own->stage == done->host.stage) {
                done->host = std::move(*own);
            } else {
                logf(Level::Warn, TARGET, "a version's program could not be read, the translation runs hash={}", hash);
            }
            done->replaced = true;  // (code no winter store's: seal)
        }
        if (done) {
            if (!done->host.half_views.empty()) {
                resource::halves_translated(hash, stage, done->host.half_views, done->host.half_accesses);
            }
#ifdef VICIOUS_DIAGNOSTICS
            const uint32_t made = done->host.lds_meetings[0];
            const uint32_t left = done->host.lds_meetings[1];
            if (made + left > 0) {
                LDS_MEETINGS[0].fetch_add(1, RELAXED);
                LDS_MEETINGS[1].fetch_add(made, RELAXED);
                LDS_MEETINGS[2].fetch_add(left, RELAXED);
                logf(Level::Debug, TARGET,
                     "console waves in two host waves: LDS meetings made, and left out where no LDS write lies "
                     "since they met hash={} made={} left={}",
                     hash, made, left);
            }
#endif
            KEPT[2].fetch_add(1, RELAXED);
            KEPT[3].fetch_add(done->host.dxil.size(), RELAXED);
        }
        if (done) {
            logf(Level::Trace, TARGET, "shader: translated stage={} hash={} user_data={} samplers={}", debug_str(stage),
                 hash, done->host.user_data.size(), done->host.samplers.size());
        } else {
            logf(Level::Warn, TARGET, "shader: does not translate, its pipelines' draws are dropped stage={} hash={} error={}",
                 debug_str(stage), hash, error);
        }
        {
            ViciousBytes text{};
            if (vicious_translator_live_quads_fell_back(&text) != 0) {
                logf(Level::Debug, TARGET,
                     "killed lanes: leave at the kill in this program, which does not translate with them going on "
                     "with their quad hash={} error={}",
                     hash, bytes_text(text));
            }
            if (text.data) vicious_translator_free(text);
        }
#ifdef VICIOUS_DIAGNOSTICS
        if (done && std::string_view(stage) == "pixel") {
            const size_t kills = vicious_translator_live_quad_kills(c.data(), c.size());
            if (kills > 0) {
                LIVE_QUADS[0].fetch_add(1, RELAXED);
                LIVE_QUADS[1].fetch_add(kills, RELAXED);
                logf(Level::Trace, TARGET, "killed lanes go on with their quad hash={} kills={}", hash, kills);
            }
        }
        if (done) {
            size_t reads[3] = {};
            vicious_translator_lane_reads(c.data(), c.size(), reads);
            for (size_t k = 0; k < 3; k++) {
                if (reads[k] > 0) {
                    LANE_READS[2 * k].fetch_add(1, RELAXED);
                    LANE_READS[2 * k + 1].fetch_add(reads[k], RELAXED);
                }
            }
        }
#endif
        if (done) done->seal([this] { return code_again(false); });
        return done;
    });
}

// Hide swapped dot chant's paint strokes with four pack taste paw print gallop four pack paw print
// variant of its translation (the replacement keeps the title's interface, so
// Other tongue ties same): things fading betwixt detail heights walk off out masked dots as on old cave.
const Translated* Shader::quad_translated() const {
    return timed(quad_, [&]() -> std::optional<Translated> {
        if (std::string_view(stage) != "pixel") return std::nullopt;
        const Translated* program = translated();
        if (!program) return std::nullopt;
        const Code container_code = (whole ? whole->container : container).get();
        const std::span<const uint8_t> c = container_code.span();
        std::string error;
        std::optional<Translated> done;
        {
            VICIOUS_GPU_ZONE("shader translation (quad mask variant)");
#ifdef VICIOUS_TRACY
            if (vicious_zone_.open) {
                const std::string text = hash;
                vicious_tracy_zone_text(vicious_zone_.zone, text.data(), text.size());
            }
#endif
            done = translate(c, true, without, error);
        }
        if (!done) {
            logf(Level::Warn, TARGET,
                 "quad mask variant: does not translate, draws with a quad sample mask are drawn whole hash={} error={}",
                 hash, error);
            return std::nullopt;
        }
        const bool first = depth_first(c);
        const bool stores = done->stores || done->stores_images;
        logf(Level::Trace, TARGET,
             "quad mask variant: translated hash={} depth_tested_first_on_the_console={} stores={}", hash, first, stores);
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_draw_quad_variant_translated(first ? 1 : 0, stores ? 1 : 0);
#endif
        done->seal([this] { return code_again(true); });
        return done;
    });
}

namespace {

// (Card has hut of 48 KiB for hunters on way to river. Each hunter with much on back: few fit in hut, others stand
// outside in cold. What nobody at river eats stays at home, more hunters fit. Hut that has eight in it is full
// enough.)
constexpr uint64_t HUT = 49152, HUNTERS = 8;

bool lean_on() {
    static const bool on = core::step_on("I3");
    return on;
}

namespace em = vicious::shader::emit;
namespace dx = vicious::shader::dxbc;

struct Load {
    std::vector<em::SigElement> corners, faces;
    uint64_t most_corners = 0, most_faces = 0, tied = 0;

    explicit Load(std::span<const uint8_t> mesh) {
        const auto c = dx::Container::parse(mesh);
        if (const dx::Part* p = c.part(dx::OSG1)) corners = em::read_signature(p->data);
        if (const dx::Part* p = c.part(dx::PSG1)) faces = em::read_signature(p->data);
        if (const dx::Part* p = c.part(dx::PSV0)) {
            const uint32_t n = dx::u32_at(p->data, 4 + 12);
            most_corners = n & 0xFFFF, most_faces = n >> 16;
        }
    }
    static std::string word(const em::SigElement& e) {
        std::string s = ";";
        for (const char c : e.name) s += char(c >= 'a' && c <= 'z' ? c - 32 : c);
        return s + ":" + std::to_string(e.index) + ";";
    }
    // What of it nobody of `eaten` eats; plants and marks of mammoth tribe each moon trot.
    std::string uneaten(const std::set<std::string>& eaten) {
        std::string out;
        for (auto* l : {&corners, &faces})
            for (auto& e : *l)
                if (e.kind == 0 && !eaten.contains(word(e))) out += word(e), e.gone = true;
        return out;
    }
    // Two pebbles in one skin, as they came from old cave (skins.cpp).
    void tie(const std::vector<em::Skin>& skins) {
        for (const auto& skin : skins) {
            tied += skin.dwords;
            for (auto& e : corners) e.gone = e.gone || std::ranges::find(skin.holds, word(e)) != skin.holds.end();
        }
    }
    // If skin weighs less than those pebbles in it that somebody still eats.
    bool lighter(const em::Skin& skin) const {
        uint32_t loose = 0;
        for (const auto& e : corners)
            if (!e.gone && std::ranges::find(skin.holds, word(e)) != skin.holds.end()) loose += e.cols;
        return loose > skin.dwords;
    }
    uint64_t in_hut() const {
        uint64_t numbers = tied;
        for (const auto& e : corners) numbers += e.gone ? 0 : e.cols;
        return HUT / std::max<uint64_t>(most_corners * numbers * 4 + most_faces * 3, 1);
    }
};

bool skins_on() {
    static const bool on = core::step_on("I1") && vicious_translator_host_vendor() == 0x10DE;
    return on;
}

const std::vector<em::Skin> NONE;

// Skins of each program, looked at once.
const std::vector<em::Skin>& skins_of(const ShaderRef& s) {
    if (!skins_on()) return NONE;
    static std::mutex lock;
    static std::unordered_map<std::string, std::vector<em::Skin>> seen;
    {
        std::lock_guard g(lock);
        if (const auto it = seen.find(s->hash); it != seen.end()) return it->second;
    }
    const Code code = (s->whole ? s->whole->container : s->container).get();
    std::vector<em::Skin> found = em::skins(code.span());
    std::lock_guard g(lock);
    return seen.emplace(s->hash, std::move(found)).first->second;
}

// Same for two chants that trot in one pack, where hut less than eight hunters and more fit. `hands`, `mouths`: skins of
// one and of other; only what both tie alike goes tied.
std::string uneaten_by(std::span<const uint8_t> mesh, std::span<const uint8_t> pixel, const std::vector<em::Skin>& hands,
                       const std::vector<em::Skin>& mouths) {
    Load load(mesh);
    const uint64_t before = load.in_hut();
    if (before >= HUNTERS) return {};
    std::set<std::string> eaten;
    const auto ps = dx::Container::parse(pixel);
    if (const dx::Part* p = ps.part(dx::ISG1)) {
        const auto inputs = em::read_signature(p->data);
        const uint32_t first = dx::u32_at(p->data, 4);
        for (size_t i = 0; i < inputs.size(); ++i)
            if (p->data[first + 32 * i + 25] != 0) eaten.insert(Load::word(inputs[i]));
    }
    std::string out = lean_on() ? load.uneaten(eaten) : std::string();
    const uint64_t loose = load.in_hut();
    std::vector<em::Skin> skins;
    for (const auto& skin : hands)
        if (std::ranges::find(mouths, skin) != mouths.end() && load.lighter(skin)) skins.push_back(skin);
    if (!skins.empty()) {
        load.tie(skins);
        if (load.in_hut() > std::max(before, loose)) return out + em::tied(skins);
    }
    return loose > before ? out : std::string();
}

}  // Namespace

ShaderRef lean_mesh(const ShaderRef& mesh) {
    if (!lean_on()) return {};
    const Translated* m = mesh->translated();
    if (!m || m->replaced || !mesh->tried.empty()) return {};
    // One echo for each chant, hollow paw too.
    static std::mutex lock;
    static std::unordered_map<std::string, ShaderRef> made;
    {
        std::lock_guard g(lock);
        if (auto it = made.find(mesh->hash + mesh->without); it != made.end()) return it->second;
    }
    ShaderRef lean;
    try {
        const Code code = m->dxil();
        const std::string without = Load(code.span()).uneaten({});
        if (!without.empty()) {
            lean = std::make_shared<Shader>();
            lean->stage = mesh->stage;
            lean->hash = mesh->hash;
            lean->mirror = mesh->mirror;
            lean->whole = mesh->whole ? mesh->whole : mesh;
            lean->without = mesh->without + without;
            if (!lean->translated()) lean.reset();
        }
    } catch (const vicious::shader::ir::Error&) {
        lean.reset();
    }
    std::lock_guard g(lock);
    const auto [it, fresh] = made.emplace(mesh->hash + mesh->without, lean);
    static uint64_t lighter = 0;
    if (fresh && lean && (++lighter == 1 || lighter % 50 == 0))
        logf(Level::Info, TARGET, "mesh programs drawn without a pixel program, made to give out positions alone: {}", lighter);
    return it->second;
}

std::optional<std::pair<ShaderRef, ShaderRef>> trimmed_pair(const ShaderRef& mesh, const ShaderRef& pixel, bool quad) {
    const Translated* m = mesh->translated();
    const Translated* p = quad ? pixel->quad_translated() : pixel->translated();
    if (!m || !p || m->replaced || p->replaced) return std::nullopt;
    std::string without, unread;
    try {
        const Code mesh_code = m->dxil(), pixel_code = p->dxil();
        // (Mammoth pair that fits no hut whole names what nobody eats either way; skins first, for they bring more in.)
        unread = vicious::shader::emit::outputs_unread(mesh_code.span(), pixel_code.span());
        if ((lean_on() || skins_on()) && mesh->tried.empty() && pixel->tried.empty())
            without = uneaten_by(mesh_code.span(), pixel_code.span(), skins_of(mesh), skins_of(pixel));
        if (without.empty()) without = unread;
    } catch (const vicious::shader::ir::Error&) {
        return std::nullopt;
    }
    if (without.empty()) return std::nullopt;
    // One of each for all spell roads that grunt for for it.
    static std::mutex lock;
    static std::unordered_map<std::string, ShaderRef> made;
    const auto form = [&](const ShaderRef& of) {
        std::lock_guard g(lock);
        auto& slot = made[of->hash + of->without + without];
        if (!slot) {
            slot = std::make_shared<Shader>();
            slot->stage = of->stage;
            slot->hash = of->hash;
            slot->mirror = of->mirror;
            slot->whole = of->whole ? of->whole : of;
            slot->without = of->without + without;
        }
        return slot;
    };
    std::pair<ShaderRef, ShaderRef> pair{form(mesh), form(pixel)};
    const auto stands = [&] { return pair.first->translated() && (quad ? pair.second->quad_translated() : pair.second->translated()); };
    if (const size_t skins = without.find(em::SKINS); skins != std::string::npos && !stands()) {
        // Skins tear: pebbles loose again, only what nobody eats stays at home.
        without.resize(skins);
        if (without.empty()) without = unread;
        if (without.empty()) return std::nullopt;
        pair = {form(mesh), form(pixel)};
    }
    if (!stands()) {
        logf(Level::Warn, TARGET, "mesh pipeline: no form without the unread outputs mesh={} pixel={}",
             mesh->hash, pixel->hash);
        return std::nullopt;
    }
    static std::atomic<uint64_t> pairs{0};
    if (const uint64_t n = pairs.fetch_add(1, RELAXED) + 1; n == 1 || n % 100 == 0) {
        logf(Level::Info, TARGET,
             "mesh pipelines: made without the mesh outputs the pixel program never reads "
             "pipelines={} mesh={} pixel={} left_out={}",
             n, mesh->hash, pixel->hash, without);
    }
    return pair;
}

std::vector<ShaderRef> loose_forms(std::span<const ShaderRef> shaders) {
    static std::mutex lock;
    static std::unordered_map<std::string, ShaderRef> made;
    std::vector<ShaderRef> forms(shaders.begin(), shaders.end());
    bool any = false;
    for (ShaderRef& s : forms) {
        const Translated* t = s->stage == std::string_view("mesh") && s->tried.empty() && !s->whole ? s->translated() : nullptr;
        if (!t || t->replaced) continue;
        {
            std::lock_guard g(lock);
            ShaderRef& slot = made[s->hash];
            if (!slot) {
                slot = std::make_shared<Shader>();
                slot->stage = s->stage;
                slot->hash = s->hash;
                slot->mirror = s->mirror;
                slot->whole = s;
                slot->without = em::ALL_HUNTERS;
            }
            s = slot;
        }
        if (!s->translated()) return {};
        any = true;
    }
    if (!any) forms.clear();
    return forms;
}

std::vector<ShaderRef> plain_forms(std::span<const ShaderRef> shaders) {
    // One of each for all spell roads that grunt for for it.
    static std::mutex lock;
    static std::unordered_map<std::string, ShaderRef> made;
    std::vector<ShaderRef> forms(shaders.begin(), shaders.end());
    bool any = false;
    for (ShaderRef& s : forms) {
        const Translated* t = s->translated();
        if (!t || !t->replaced) continue;
        {
            std::lock_guard g(lock);
            ShaderRef& slot = made[s->hash];
            if (!slot) {
                slot = std::make_shared<Shader>();
                slot->stage = s->stage;
                slot->hash = s->hash;
                slot->mirror = s->mirror;
                slot->whole = s;
                slot->plain = true;
            }
            s = slot;
        }
        if (!s->translated()) return {};
        any = true;
    }
    if (!any) forms.clear();
    return forms;
}

ShaderRef quad_mask_stage(const Shader& first) {
    const Translated* t = first.translated();
    if (!t) return nullptr;
    const Code dxil = t->dxil();
    ViciousBytes out{};
    const int32_t ok = vicious_translator_quad_mask_ps(dxil.data(), dxil.size(), &out);
    std::optional<HostShader> host;
    std::string error;
    if (ok == 0) {
        error = bytes_text(out);
    } else {
        host = shader_cache_decode(std::span<const uint8_t>(out.data, out.data ? out.len : 0));
        if (!host) error = "translator: a translation that does not decode";
    }
    if (out.data) vicious_translator_free(out);
    if (!host) {
        logf(Level::Warn, TARGET, "quad mask variant: no pixel stage made first={} error={}", first.hash, error);
        return nullptr;
    }
    Translated made;
    made.host = std::move(*host);
    made.stores = false;
    made.stores_by_address = false;
    made.stores_images = false;
    made.replaced = false;
    made.seal();
    auto s = std::make_shared<Shader>();
    s->stage = "pixel";
    // (not chant's scent: empty paw dug out by it)
    s->hash = first.hash + "-quad-mask";
    s->mirror = first.mirror;
    s->translated_.set(std::optional<Translated>(std::move(made)));
    return s;
}

void pipeline_lend_code() {
    std::vector<ShaderRef> shaders;
    {
        std::lock_guard g(SHADERS_LOCK);
        shaders.reserve(SHADERS.size());
        for (const auto& [key, shader] : SHADERS) shaders.push_back(shader);
    }
    const auto began = Clock::now();
    lent_rest();
    for (const auto& shader : shaders)
        for (const auto* cell : {&shader->translated_, &shader->quad_}) {
            const auto* t = cell->get();
            if (t && t->has_value())
                if (Lent* code = (*t)->code.lent()) code->offer();
        }
    logf(Level::Info, TARGET,
         "shader code: {} MB of {} programs offered to the system until a pipeline is made of it ({} ms)",
         lent_offered() >> 20, shaders.size(),
         std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - began).count());
}

std::array<uint64_t, 4> pipeline_kept() {
    return {KEPT[0].load(RELAXED), KEPT[1].load(RELAXED), KEPT[2].load(RELAXED), KEPT[3].load(RELAXED)};
}

std::string hex(std::span<const uint8_t> bytes) {
    static constexpr char DIGITS[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (const uint8_t b : bytes) {
        out += DIGITS[b >> 4];
        out += DIGITS[b & 15];
    }
    return out;
}

// ---- the title's pipelines ----

void pipeline_bound(const void* self) {
    if (!self) return;
    Pipeline& p = pipeline_of(self);
    if (p.bound.load(RELAXED) || p.bound.exchange(true, RELAXED)) return;
    if (!enabled(Level::Trace, TARGET)) return;
    const uint64_t frame = frame_now();
    for (const auto& s : p.host->shaders) {
        log(Level::Trace, TARGET,
            std::format("pipeline: first bind pipeline={:#x} frame={} stage={} size={} hash={}", uintptr_t(self), frame,
                        debug_str(s->stage), s->container.len(), s->hash));
    }
}

const HostPipeline* pipeline_host_pipeline(const void* self) {
    if (!self) return nullptr;
    return make_ready(pipeline_of(self).host);
}

const HostPipeline* pipeline_quad_pipeline(const void* self) {
    if (!self) return nullptr;
    Pipeline& p = pipeline_of(self);
    return make_ready(p.quad.get_or_init([&] { return make_shared_pending(Pending::quad_of(p.host)); }));
}

DepthOffset pipeline_depth_offset(const void* self) { return self ? pipeline_of(self).offset : DepthOffset{}; }

PhonePart pipeline_phone_part(const void* self) { return self ? pipeline_of(self).phone_part : PhonePart::None; }

const HostPipeline* pipeline_phone_screen(const void* self, const HostPipeline& p) {
    if (!self) return nullptr;
    const Pipeline& title = pipeline_of(self);
    // (not in the place of its quad mask variant, which is made from another Pending)
    return title.phone && p.of == title.host.get() ? phone_ready(title.phone, p) : nullptr;
}

bool pipeline_is_builder(const void* self) { return self && pipeline_of(self).builder; }

#ifdef VICIOUS_DIAGNOSTICS
std::string pipeline_missing(const void* self) {
    return self ? make_missing(*pipeline_of(self).host).value_or("it was made since") : "no pipeline set";
}
void pipeline_note_drop(const void* self) {
    std::optional<std::string> why = self ? make_missing(*pipeline_of(self).host) : "no pipeline set";
    if (why) pipeline_note_why_of(self, std::move(*why));
}

void pipeline_note_why_of(const void* self, std::string why) {
    struct Line {
        const void* self;
        const std::string* why;
    } line{self, &why};
    vicious_gpu_capture_op(
        0,
        [](void* ctx, vicious_gpu_bytes_sink sink, void* sink_ctx) {
            const auto* l = static_cast<const Line*>(ctx);
            std::string text = std::format("DROPPED {}", *l->why);
            if (l->self) {
                const Pipeline& p = pipeline_of(l->self);
                for (const auto& s : p.host->shaders) {
                    text += " | ";
                    text += s->hash;
                    if (p.builder) text += " (the structure builder's)";
                }
            }
            sink(sink_ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
        },
        &line);
    std::lock_guard g(DROPS_LOCK);
    DROPS[std::move(why)] += 1;
}

std::vector<std::pair<std::string, uint64_t>> pipeline_take_drops() {
    std::unordered_map<std::string, uint64_t> drops;
    {
        std::lock_guard g(DROPS_LOCK);
        drops.swap(DROPS);
    }
    std::vector<std::pair<std::string, uint64_t>> out(drops.begin(), drops.end());
    // Sunrise smoke signs just point at head 40 reasons. Hoard ties ordered so scent ground drawing's iteration
    // marching order no can shed skin that reasons appear.
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        if (a.second != b.second) return a.second > b.second;
        return a.first < b.first;
    });
    return out;
}

void pipeline_lds_meetings_report() {
    logf(Level::Debug, TARGET,
         "compute programs whose console waves are two host waves meeting around their LDS accesses: {} translated "
         "since the start, {} meetings made in them and {} left out where no LDS write lies since they met (each "
         "named in a line \"console waves in two host waves\")",
         LDS_MEETINGS[0].load(RELAXED), LDS_MEETINGS[1].load(RELAXED), LDS_MEETINGS[2].load(RELAXED));
}

void pipeline_lane_reads_report() {
    auto n = [](size_t k) { return LANE_READS[k].load(RELAXED); };
    logf(Level::Debug, TARGET,
         "cross-lane reads as the console's, translated since the start: pixel programs reading within their quads "
         "through quad operations (helper lanes included) {} ({} reads); compute programs sampling by gradients from "
         "their quads {} ({} samples); compute programs permuting within each half of a wave of 64 {} ({} permutes)",
         n(0), n(1), n(2), n(3), n(4), n(5));
}

void pipeline_live_quads_report() {
    logf(Level::Debug, TARGET,
         "pixel programs whose killed lanes go on with their quad (structure::live_quad_sources): {} translated since "
         "the start, {} kills in them (each named in a line \"killed lanes go on with their quad\")",
         LIVE_QUADS[0].load(RELAXED), LIVE_QUADS[1].load(RELAXED));
}
#endif

// ---- device methods ----

HRESULT pipeline_create_graphics(const void*, const void* desc, const uint8_t* iid, const void** out) {
    // Big beast dances telling (empty paw tolerated).
    if (!desc) return E_INVALIDARG;
    const auto* d = static_cast<const GraphicsHead*>(desc);
    std::vector<ShaderRef> shaders;
    for (size_t i = 0; i < 5; i++) {
        if (auto s = copy(GRAPHICS_STAGES[i], d->stages[i])) shaders.push_back(std::move(s));
    }
    return hand_out_pipeline(std::move(shaders), nullptr, [] { return Record::make(false); }, iid, out);
}

HRESULT pipeline_create_compute(const void*, const void* desc, const uint8_t* iid, const void** out) {
    // Big beast dances telling (empty paw tolerated).
    if (!desc) return E_INVALIDARG;
    const auto* d = static_cast<const ComputeHead*>(desc);
    std::vector<ShaderRef> shaders;
    if (auto s = copy("compute", d->stage)) shaders.push_back(std::move(s));
    return hand_out_pipeline(std::move(shaders), nullptr, [] { return Record::make(false); }, iid, out);
}

HRESULT pipeline_create_stream(const void*, const void* desc_in, const uint8_t* iid, const void** out) {
    // Big beast dances telling (empty paw tolerated).
    if (!desc_in) return E_INVALIDARG;
    const auto* desc = static_cast<const StreamDesc*>(desc_in);
    if (!desc->stream) return E_INVALIDARG;
    std::vector<ShaderRef> shaders;
    GraphicsState graphics;
    const auto unknown = each_subobject(*desc, [&](uint32_t kind, const char* stage, const uint8_t* at, size_t) {
        if (stage) {
            // Spell subobject bytecode at +8.
            Bytecode code;
            std::memcpy(&code, at + 8, sizeof code);
            if (auto s = copy(stage, code)) shaders.push_back(std::move(s));
        }
        graphics.read(kind, at);
    });
    if (unknown)
        logf(Level::Warn, TARGET, "pipeline subobject: of unknown size, the rest of the description is ignored kind={} at={}",
             unknown->first, unknown->second);
    const auto record = [&] {
        Record r = Record::make(true);
        GraphicsState read;
        each_subobject(*desc, [&](uint32_t kind, const char*, const uint8_t* at, size_t size) {
            if (read.read(kind, at)) r.subobject(kind, at, size);
        });
        return r;
    };
    return hand_out_pipeline(std::move(shaders), state_known(std::move(graphics)), record, iid, out);
}

}  // Namespace vicious::gpu::pipeline

using namespace vicious::gpu::pipeline;

extern "C" {

HRESULT vicious_gpu_pipeline_create_graphics(const void* self, const void* desc, const uint8_t* iid, const void** out) {
    return pipeline_create_graphics(self, desc, iid, out);
}

HRESULT vicious_gpu_pipeline_create_compute(const void* self, const void* desc, const uint8_t* iid, const void** out) {
    return pipeline_create_compute(self, desc, iid, out);
}

// Fire pit method 0x1f0: plain counting magic telling plus old cave extensions (desc, extension tally, extensions,
// iid, out). Shortcut: extensions (old cave spell wishes) ignored, as rest of telling.
HRESULT vicious_gpu_pipeline_create_compute_x(const void* self, const void* desc, uint32_t, const uint8_t*,
                                              const uint8_t* iid, const void** out) {
    return pipeline_create_compute(self, desc, iid, out);
}

HRESULT vicious_gpu_pipeline_create_stream(const void* self, const void* desc, const uint8_t* iid, const void** out) {
    return pipeline_create_stream(self, desc, iid, out);
}

void vicious_gpu_pipeline_kept(uint64_t out[4]) {
    const auto k = pipeline_kept();
    std::copy(k.begin(), k.end(), out);
}

uint64_t vicious_gpu_pipeline_making(void) { return make_waiting(); }

void vicious_gpu_pipeline_host_counts(uint64_t out[4]) {
    out[0] = BLOBS_MADE.load(std::memory_order_relaxed);
    out[1] = BLOBS_LOADED.load(std::memory_order_relaxed);
    out[2] = make_making_now();
    out[3] = make_waiting();
}

#ifdef VICIOUS_DIAGNOSTICS

void vicious_gpu_pipeline_take_drops(vicious_gpu_pipeline_drop_sink sink, void* ctx) {
    for (const auto& [why, n] : pipeline_take_drops()) {
        sink(ctx, reinterpret_cast<const uint8_t*>(why.data()), why.size(), n);
    }
}

void vicious_gpu_pipeline_live_quads_report(void) { pipeline_live_quads_report(); }
void vicious_gpu_pipeline_lane_reads_report(void) { pipeline_lane_reads_report(); }
void vicious_gpu_pipeline_lds_meetings_report(void) { pipeline_lds_meetings_report(); }
#endif

}  // Extern "C"
