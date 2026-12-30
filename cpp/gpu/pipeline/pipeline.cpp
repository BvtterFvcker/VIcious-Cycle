// Pipeline states. Both descriptions start as on PC: the root signature,
// then the shader stages (five for graphics, one for compute); streams
// carry the rest of the graphics state as subobjects of the standard
// types.
//
// Host pipelines are made on a pipeline's first draw, not at creation:
// The title creates some 60,000 pipelines in its first 20
// seconds and draws with a few dozen (decision 0007, step 3). Shader
// containers are shared by content hash and translated once, on first
// use (decision 0003).
//
// shortcut: only vertex plus pixel pipelines from streams and compute
// pipelines get host pipelines; mesh, tessellation and geometry stages,
// and the plain graphics description, keep their containers only. The 32-byte
// packet after the header stays zero: titles only copy it inline, which
// our null command-list limits keep from running.
#include "gpu/pipeline/shared.h"

#include <cctype>
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <unordered_map>

#include "bridge/gpudraw.h"
#include "bridge/translator.h"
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
    // Vertex, pixel, domain, hull, geometry.
    Bytecode stages[5];
};

struct ComputeHead {
    const void* root;
    Bytecode stage;
};

// A pipeline described as a stream: its size and the subobjects, each a
// type then its data, padded to 8 bytes.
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

// Every container seen, by full content hash.
std::mutex SHADERS_LOCK;
std::unordered_map<std::array<uint8_t, 32>, ShaderRef, KeyHash> SHADERS;

// For the memory lines: containers kept and their bytes, translations
// kept and the bytes of their host code. None of them is ever let go.
std::atomic<uint64_t> KEPT[4]{};

#ifdef VICIOUS_DIAGNOSTICS
// Draws and dispatches dropped since the last take_drops, by reason.
std::mutex DROPS_LOCK;
std::unordered_map<std::string, uint64_t> DROPS;
// Pixel programs translated (or taken from the cache) whose killed lanes go
// on with their quad, and their kills (live_quad_kills).
std::atomic<uint64_t> LIVE_QUADS[2]{};
// Compute programs translated (or taken from the cache), not replaced, whose
// console waves run as two host waves that meet around their LDS accesses,
// with their meetings made and left out (HostShader::lds_meetings).
std::atomic<uint64_t> LDS_MEETINGS[3]{};
// Programs translated (or taken from the cache) that read other lanes as the
// console's lanes, and those instructions, by kind (lane_reads): pixel reads
// within a quad, compute samples with implicit derivatives, ds_bpermute_b32
// in a compute wave of 64.
std::atomic<uint64_t> LANE_READS[6]{};
#endif

// What the layer reads of a container's console programs (the translator's
// facts).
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

// The facts of `container`'s programs; false with the error when the
// container or its programs do not parse.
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

// Translated of `host` and what the layer reads of the console programs of its
// container: whether their code can store to buffers (Translated::stores), through
// raw addresses or to textures, the compute thread-group size, and the resources the
// translated program reads.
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

// For a program that does not translate, what its replacement binds when
// the folder has one with an interface (shader_replace_without_translation),
// and the console resources its code reads, as translate gives them.
std::optional<Translated> untranslated(std::span<const uint8_t> container, std::string_view hash, std::string_view stage) {
    auto host = shader_replace_without_translation(container, hash, stage);
    if (!host) return std::nullopt;
    ProgramFacts f;
    std::string error;
    if (!facts(container, f, error)) return std::nullopt;
    return native_half(std::move(*host), std::move(f));
}

// The translation of `container`, or with `quad_masked` its quad mask variant.
std::optional<Translated> translate(std::span<const uint8_t> container, bool quad_masked, const std::string& without,
                                    std::string& error) {
    // The translation depends on it (a view index past a capped heap).
    vicious_gpu_descriptor_probe_view_limit();
    ProgramFacts f;
    if (!facts(container, f, error)) return std::nullopt;
    HostShader host;
    const bool ok = quad_masked ? shader_cache_host_shader_quad_masked(container, host, error, without)
                                : shader_cache_host_shader(container, host, error, without);
    if (!ok) return std::nullopt;
    return native_half(std::move(host), std::move(f));
}

// Whether the console depth-tests the pixel program of `container` before it
// runs (its depth control's test-before-the-program bit, 12, with no depth,
// stencil or coverage export, bits 0 to 2 and 8). For the diagnostics'
// counts: the translation declares such a program early depth and stencil
// to the host unless its outputs' kinds forbid it (shader/emit
// lower::early_depth), and its quad mask variant does not.
bool depth_first(std::span<const uint8_t> container) {
    return vicious_translator_depth_first(container.data(), container.size()) != 0;
}

// `cell`'s translation, made by `init` on first use, its time counted in
// TRANSLATION_NS unless it was there already.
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

// The console's ray-tracing structure builder (XboxBvhBuilder.dll; its programs are the
// ones with a spilled user-data table) never runs: its calls are answered by host structures
// (bvh), so its stages are dispatched only when those calls are not hooked. Its pipelines
// are created by the DLL as any other; none gets a host pipeline, and a dispatch of one is
// dropped (draw).
// Whether `shaders` are a pipeline of the structure builder.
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
    // Whether a list has bound it yet (its shaders are logged then).
    std::atomic<bool> bound{false};
    // What its host pipeline is made from (each used stage's container among
    // it), and the host pipeline once made (by a worker: the title may release
    // the pipeline meanwhile).
    std::shared_ptr<Pending> host;
    // Its quad mask variant's (quad_pipeline): the one queued at the
    // start if the list had it (make listed), else queued when a draw
    // first asks for it.
    OnceCell<std::shared_ptr<Pending>> quad;
    // One of the ray-tracing structure builder's (of_builder): never made nor run.
    bool builder = false;
    // What a draw with it sets on the list (DepthOffset).
    DepthOffset offset;
    // What it draws of the phone, and for a lit screen the phone's own pipeline (phonescreen.cpp).
    PhonePart phone_part = PhonePart::None;
    std::shared_ptr<Pending> phone;
};
static_assert(offsetof(Pipeline, packet) == 0x10);

// Stage names, in description order.
constexpr const char* GRAPHICS_STAGES[5] = {"vertex", "pixel", "domain", "hull", "geometry"};

Pipeline& pipeline_of(const void* self) {
    // The title passes one of our pipelines.
    return *static_cast<Pipeline*>(const_cast<void*>(self));
}

// Hydrogen phase 8.7i: the part a program plays for the mirror's indirect
// light, by the name its container holds, or HAIR_RESOLVE or SHADOW_* (0: none).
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
    // PS_MirrorReflection, then Deferred within the same name.
    for (size_t at = text.find("PS_MirrorReflection"); at != std::string_view::npos;
         at = text.find("PS_MirrorReflection", at + 1)) {
        size_t end = at;
        while (end < text.size() && (std::isalnum(static_cast<unsigned char>(text[end])) || text[end] == '_')) ++end;
        if (text.substr(at, end - at).find("Deferred") != std::string_view::npos) return MIRROR_GBUFFER;
    }
    return 0;
}

// The shared container for `bytes`.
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
        if (s->hash == "63381c3250b287fa") s->mirror = RAYS_JOINED;
        if (s->hash == "1069ceb574bc92ca") s->mirror = GLASS_LIT;
        s->container = Kept(std::vector<uint8_t>(bytes.begin(), bytes.end()));
        slot = std::move(s);
    }
    return slot;
}

// The stage's container, if it has one.
ShaderRef copy(const char* stage, const Bytecode& code) {
    if (code.code == nullptr || code.size == 0) return nullptr;
    // The title passes `size` bytes of shader code.
    return shader_of(stage, {code.code, code.size});
}

HRESULT query(const void* self, const uint8_t* iid, const void** out) {
    return answer(resource::PIPELINE, iid, is(iid, PIPELINE_IIDS) ? self : nullptr, out);
}
uint32_t release(const void* self) { return release_boxed<Pipeline>(self); }

// IUnknown 3, object 4, device child 1, pipeline 3.
const void* const* functions() {
    static const Table<24> table = [] {
        Table<24> t(resource::PIPELINE, true);
        t.set(0, &query);
        t.set(2, &release);
        return t;
    }();
    return table.slots;
}

// `record`: what the title's description holds beside its shaders, for the
// list; asked only for a pipeline it lacks.
template <class F>
HRESULT hand_out_pipeline(std::vector<ShaderRef> shaders, const KnownState* graphics, F&& record, const uint8_t* iid,
                          const void** out) {
    if (enabled(Level::Trace, TARGET)) log(Level::Trace, TARGET, std::format("pipeline: created shaders={}", shaders_text(shaders)));
    const bool builder = of_builder(shaders);
    // The title's own key, for the list on disk; the host's pipeline may be one for several of the
    // title's (KnownState::shared).
    const KnownState* const shared = graphics ? graphics->shared : nullptr;
    auto host = Pending::create(std::move(shaders), shared ? shared : graphics);
    const std::string own_key = shared ? make_key_of(host->shaders, graphics) : host->key();
    // The structure builder's are never made; every other is queued for
    // the workers now, and listed for the next start.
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

// A subobject type's size (type included), and the stage it is if it is a
// shader. The console numbers amplification and mesh shaders 23 and 24
// (PC: 24 and 25); its own types from 25 on are not sized yet.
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

// Each subobject of a stream to `f`: its type, the stage it is a shader of
// (null: none), its place and its size. Ends at one of a type not sized here:
// that type and its place.
template <class F>
std::optional<std::pair<uint32_t, size_t>> each_subobject(const StreamDesc& desc, F&& f) {
    size_t at = 0;
    while (at + 8 <= desc.size) {
        // Inside the stream the title passes.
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

}  // namespace

ShaderRef pipeline_shader(const char* stage, std::span<const uint8_t> container) { return shader_of(stage, container); }

// ---- Translated and Shader ----

Code Translated::dxil() const {
    if (code.is_empty()) return Code::borrowed(host.dxil);
    return code.get();
}

void Translated::seal(Lent::Again again) {
    // (a replacement's code comes from its file, not from the cache)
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
        // A replacement that brings its interface, made from the console layout
        // (shader_replace_without_translation): for a program that does not translate,
        // or in place of the translation's (kept, should the replacement be refused).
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
        // VICIOUS_SHADER_SAVE=<dir>: each shader as the title gave it (.cdxil) and as
        // translated (.dxil), by the hash crash reports name it with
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
        // Our own code for the program in place of the translation's, its bindings the
        // translation's (shader_replace); after the save, which keeps the translator's
        // output.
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
            done->replaced = true;  // (its code is no cache's: seal)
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

// A replaced pixel program's draws with a quad sample mask run the quad mask
// variant of its translation (the replacement keeps the title's interface, so
// the translation binds the same): objects fading between detail levels leave
// out the masked pixels as on the console.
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

std::optional<std::pair<ShaderRef, ShaderRef>> trimmed_pair(const ShaderRef& mesh, const ShaderRef& pixel, bool quad) {
    const Translated* m = mesh->translated();
    const Translated* p = quad ? pixel->quad_translated() : pixel->translated();
    if (!m || !p || m->replaced || p->replaced) return std::nullopt;
    std::string without;
    try {
        const Code mesh_code = m->dxil(), pixel_code = p->dxil();
        without = vicious::shader::emit::outputs_unread(mesh_code.span(), pixel_code.span());
    } catch (const vicious::shader::ir::Error&) {
        return std::nullopt;
    }
    if (without.empty()) return std::nullopt;
    // One of each for all the pipelines that ask for it.
    static std::mutex lock;
    static std::unordered_map<std::string, ShaderRef> made;
    const auto form = [&](const ShaderRef& of) {
        std::lock_guard g(lock);
        auto& slot = made[of->hash + without];
        if (!slot) {
            slot = std::make_shared<Shader>();
            slot->stage = of->stage;
            slot->hash = of->hash;
            slot->mirror = of->mirror;
            slot->whole = of;
            slot->without = without;
        }
        return slot;
    };
    std::pair<ShaderRef, ShaderRef> pair{form(mesh), form(pixel)};
    if (!pair.first->translated() || !(quad ? pair.second->quad_translated() : pair.second->translated())) {
        logf(Level::Warn, TARGET, "mesh pipeline: outputs past 32 KiB, and no form without the unread ones mesh={} pixel={}",
             mesh->hash, pixel->hash);
        return std::nullopt;
    }
    static std::atomic<uint64_t> pairs{0};
    if (const uint64_t n = pairs.fetch_add(1, RELAXED) + 1; n == 1 || n % 100 == 0) {
        logf(Level::Info, TARGET,
             "mesh pipelines: mesh outputs past the host's 32 KiB, made without those the pixel program never reads "
             "pipelines={} mesh={} pixel={} left_out={}",
             n, mesh->hash, pixel->hash, without);
    }
    return pair;
}

std::vector<ShaderRef> plain_forms(std::span<const ShaderRef> shaders) {
    // One of each for all the pipelines that ask for it.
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
    // (not a program's hash: nothing is found by it)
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
    // Frame reports only show the first 40 reasons. Keep ties ordered so
    // a hash map's iteration order cannot change which reasons appear.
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
    // The title passes a description (null is tolerated).
    if (!desc) return E_INVALIDARG;
    const auto* d = static_cast<const GraphicsHead*>(desc);
    std::vector<ShaderRef> shaders;
    for (size_t i = 0; i < 5; i++) {
        if (auto s = copy(GRAPHICS_STAGES[i], d->stages[i])) shaders.push_back(std::move(s));
    }
    return hand_out_pipeline(std::move(shaders), nullptr, [] { return Record::make(false); }, iid, out);
}

HRESULT pipeline_create_compute(const void*, const void* desc, const uint8_t* iid, const void** out) {
    // The title passes a description (null is tolerated).
    if (!desc) return E_INVALIDARG;
    const auto* d = static_cast<const ComputeHead*>(desc);
    std::vector<ShaderRef> shaders;
    if (auto s = copy("compute", d->stage)) shaders.push_back(std::move(s));
    return hand_out_pipeline(std::move(shaders), nullptr, [] { return Record::make(false); }, iid, out);
}

HRESULT pipeline_create_stream(const void*, const void* desc_in, const uint8_t* iid, const void** out) {
    // The title passes a description (null is tolerated).
    if (!desc_in) return E_INVALIDARG;
    const auto* desc = static_cast<const StreamDesc*>(desc_in);
    if (!desc->stream) return E_INVALIDARG;
    std::vector<ShaderRef> shaders;
    GraphicsState graphics;
    const auto unknown = each_subobject(*desc, [&](uint32_t kind, const char* stage, const uint8_t* at, size_t) {
        if (stage) {
            // A shader subobject has its bytecode at +8.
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

}  // namespace vicious::gpu::pipeline

using namespace vicious::gpu::pipeline;

extern "C" {

HRESULT vicious_gpu_pipeline_create_graphics(const void* self, const void* desc, const uint8_t* iid, const void** out) {
    return pipeline_create_graphics(self, desc, iid, out);
}

HRESULT vicious_gpu_pipeline_create_compute(const void* self, const void* desc, const uint8_t* iid, const void** out) {
    return pipeline_create_compute(self, desc, iid, out);
}

// Device method 0x1f0: the plain compute description plus console
// extensions (desc, extension count, extensions, iid, out).
// shortcut: the extensions (console shader settings) are ignored, as is
// the rest of the description.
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

}  // extern "C"
