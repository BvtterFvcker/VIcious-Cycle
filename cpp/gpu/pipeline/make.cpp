// Big tribe spell roads knapped by diggers, from dawn on: each spell road trail of earlier gallop call sounds
// (listed, created.cpp) and each one big beast knaps queued in one breath. `vicious prepare` (make_prepare) knaps
// listed ones before big beast dawns, and big beast no moon clutched for them in big beast. Tongue turning spell and
// big tribe spirit tamer's chant up grab from blinks to heartbeats each, and big beast paint strokes with any of
// 84,000 spell roads with no grunt word before: knapped at head paint stroke, each clutched big beast's hunter for
// knapping (one gallop: 1,050 head swings in 19 minutes of driving, 809 knapped by big beast hunters).
//
// Paint stroke or great throw whose spell road still not knapped (head gallop no trail, and big beast knaps two batch
// 23 s before land) grunts for for it up trail of waiting row and squats (make_ready).
//
// Picture magic spell road knapped before any paint stroke grunted for for it released as soon as it knapped
// (Pending::make_host): what knapping walks off cached mud ball on bark store (blobs.cpp), chanted up if big tribe
// empty paw or spat at one it, and head paint stroke with it knaps it one more sun from that mud ball, in blinks, on
// hunter that grunts for (claim). Hoarded breathing, each of 95,000 clutched own winter store of spirit tamer's code
// and SPIR-V in big tribe's cave for full belly gallop (11.7 GB resident in one gallop, bigness of mud balls on bark
// store), for few thousand session paint strokes with.
//
// Counting magic spell road hoarded from knapping on, as big beast clutches own: it knaps each of few thousand before
// land. They slowest to knap one more sun from mud ball.
#include "gpu/pipeline/shared.h"

#include "bridge/gpudraw.h"
#include "bridge/gpuhost.h"
#include "bridge/gpumem.h"
#include "core/steps.h"
#include "gpu/pipeline/bigfirst.h"
#include "gpu/pipeline/commitroom.h"
#include "gpu/pipeline/likely.h"
#include "bridge/translator.h"
#include "core/log.h"
#include "core/pc.h"

#include <psapi.h>
#include <process.h>

#include <algorithm>
#include <array>
#include <bit>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <functional>
#include <memory>
#include <thread>
#include <unordered_map>

#include "gpu/mirror/shared.h"
#include "vicious_blake3_names.h"
#include "blake3.h"

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::make";
constexpr const char* KEEP_TARGET = "vicious_gpu::pipeline::make::keep";
constexpr const char* BULK_TARGET = "vicious_gpu::pipeline::make::bulk";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;
using std::chrono::duration_cast;
using std::chrono::microseconds;
using std::chrono::milliseconds;
using std::chrono::nanoseconds;
using std::chrono::seconds;

uint64_t ms_of(Clock::duration d) { return uint64_t(duration_cast<milliseconds>(d).count()); }
uint64_t us_of(Clock::duration d) { return uint64_t(duration_cast<microseconds>(d).count()); }
uint64_t ns_of(Clock::duration d) { return uint64_t(duration_cast<nanoseconds>(d).count()); }
double secs_of(Clock::duration d) { return std::chrono::duration<double>(d).count(); }

// Picture magic spell roads hoarded for paint strokes that grunted for for them, counting magic spell roads (all
// hoarded), and picture magic spell roads released as soon as knapped since empty paw grunted for
// (Pending::make_host).
std::atomic<uint64_t> KEPT_FOR_DRAWS{0};
std::atomic<uint64_t> KEPT_COMPUTE{0};
std::atomic<uint64_t> RELEASED{0};

// Signalled whenever digger knapped spell road.
std::mutex DONE_LOCK;
std::condition_variable DONE;

void notify_done() {
    std::lock_guard g(DONE_LOCK);
    DONE.notify_all();
}

// Two meat piles, of one totem each, that trail of first_use on it: our chants sniff meat piles directly, and paint
// stroke without any no full belly one. Empty paw where fire pit tossed empty paw.
ID3D12DescriptorHeap* const* first_use_heaps(ID3D12Device* device) {
    static const auto heaps = [device] {
        std::array<ID3D12DescriptorHeap*, 2> h{};
        constexpr D3D12_DESCRIPTOR_HEAP_TYPE OF[2] = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER};
        for (size_t i = 0; i < h.size(); i++) {
            const D3D12_DESCRIPTOR_HEAP_DESC desc{OF[i], 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
            if (FAILED(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&h[i])))) h = {};
            if (!h[0]) break;
        }
        return h;
    }();
    return heaps[1] ? heaps.data() : nullptr;
}

// How many head swings that rock, their sun time and longest, in microseconds.
std::atomic<uint64_t> FIRST_USES{0}, FIRST_USE_US{0}, FIRST_USE_LONGEST_US{0};

// `made`'s head sun time on trail (set_pipeline), on this hunter, in trail of own that stone rolled on and no moon
// hurled; one net paint stroke with net spell road, at whose head paint stroke spirit tamer more to. Before paint
// stroke can spy spell road. One that grabs 100 blinks named.
void first_use(const HostPipeline& made) {
    if (!made.pso || !made.set.never()) return;
    ID3D12Device* device = resource::host_device();
    if (!device) return;
    const auto from = Clock::now();
    thread_local resource::Com<ID3D12CommandAllocator> allocator;
    thread_local resource::Com<ID3D12GraphicsCommandList6> list;
    if (!list) {
        resource::Com<ID3D12GraphicsCommandList> plain;
        if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator.put()))) ||
            FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.get(), nullptr,
                                             IID_PPV_ARGS(plain.put()))))
            return;
        if (FAILED(plain->QueryInterface(IID_PPV_ARGS(list.put())))) {
            plain->Close();
            return;
        }
    } else if (FAILED(allocator->Reset()) || FAILED(list->Reset(allocator.get(), nullptr))) {
        // (No moon hurled: empty paw of hole digger's in swing.)
        return;
    }
    if (ID3D12DescriptorHeap* const* heaps = first_use_heaps(device)) list->SetDescriptorHeaps(2, heaps);
    // (On trail without root hand print spirit tamer walks off toil for later.)
    if (made.root) {
        if (made.compute)
            list->SetComputeRootSignature(made.root.get());
        else
            list->SetGraphicsRootSignature(made.root.get());
    }
    set_pipeline(list.get(), made.pso.get(), made.set, [&] {
        if (made.mesh && made.root) list->DispatchMesh(1, 1, 1);
    });
    list->Close();
    const uint64_t us = us_of(Clock::now() - from);
    FIRST_USES.fetch_add(1, RELAXED);
    FIRST_USE_US.fetch_add(us, RELAXED);
    atomic_raise(FIRST_USE_LONGEST_US, us);
    if (us >= 100'000) logf(Level::Info, TARGET, "pipelines: a first use took {} ms: {}", us / 1000, made.name);
}

// Of spell roads trotted thru, those with no big tribe spell road: big beast's (spell that no tongue turn, or big
// tribe spat at it), and four pack paw print variants (their paint strokes smeared full belly).
std::atomic<uint64_t> NOT_MADE{0};
std::atomic<uint64_t> NO_VARIANT{0};

// Tallys `p`, that not knapped; big beast's named, head 16 and next sun at each doubling.
void note_not_made(const Pending& p) {
    if (p.base) {
        NO_VARIANT.fetch_add(1, RELAXED);
        return;
    }
    const uint64_t n = NOT_MADE.fetch_add(1, RELAXED) + 1;
    if (n <= 16 || std::has_single_bit(n))
        logf(Level::Warn, TARGET, "host pipeline: could not be made, its draws are left out so_far={} shaders={}", n,
             shaders_text(p.shaders));
}

// Knap, with spirit anger out of it (failed dug hole, container or other tongue that throws where empty paw expected
// it) caught this rock: spell road stands as one that no can knapped (paint strokes and great throws walked off out,
// as for spat at one), hunters squatting for it woken, and digger trots on to one behind.
void make_guarded(Pending& p) {
    std::string what;
    // (no cave for knap: one time more when others tossed theirs home)
    for (uint32_t tries = 0;; tries++) {
        try {
            p.make_host();
            return;
        } catch (const std::bad_alloc& e) {
            what = e.what();
            if (ask_again(tries, shaders_text(p.shaders))) continue;
        } catch (const std::exception& e) {
            what = e.what();
        } catch (...) {
            what = "not a standard exception";
        }
        break;
    }
    logf(Level::Error, TARGET, "host pipeline: a make failed with an exception, the pipeline is left out error={} shaders={}",
         what, shaders_text(p.shaders));
    if (p.made.set(nullptr)) note_not_made(p);
    notify_done();
}

// Spell roads queued and not knapped yet.
std::atomic<uint64_t> WAITING{0};

// Ordinary diggers that rock no more than (worker_count).
constexpr size_t MOST_WORKERS = 32;

// Big beast's watchdog heartbeat (0: not smelled for this moult).
std::atomic<size_t> HEARTBEAT{0};

// Big beast hunters squatting in wait_for this sun.
std::atomic<uint64_t> IN_WAIT{0};

// Stretch of sun time in that big beast hunters squatted for spell roads (wait_for), from head squat to tail one's
// dusk with less than two betwixt squats.
struct Episode {
    Clock::time_point began;
    uint64_t frame = 0;
    // Library hauls and chants up so far when it woke, and those knapped by big beast hunters (MADE_HERE).
    uint64_t made = 0;
    uint64_t here = 0;
    uint64_t waits = 0;
    Clock::duration longest{};
    // When tail squat lain down (empty paw as one under way).
    std::optional<Clock::time_point> ended;
    // When it tail howled out as under way (tell_episode).
    std::optional<Clock::time_point> told;
};

std::mutex EPISODE_LOCK;
std::optional<Episode> EPISODE;

// Library hauls and chants up so far.
uint64_t made_so_far() { return BLOBS_MADE.load(RELAXED) + BLOBS_LOADED.load(RELAXED); }

// Episodes under two, and their blinks (howled out in "host pipelines: all made" scratch).
std::atomic<uint64_t> SHORT[2]{};

// Sun times watchdog fed (feeder).
std::atomic<uint64_t> FEEDS{0};

// Spell roads knapped by big beast's hunters that squatted for them (claim).
std::atomic<uint64_t> MADE_HERE{0};

// Big beast spell roads by bone key (each one's own scratches): big beast's creation of one trail named snatches one
// queued or knapped old news, and so two creation of same.
std::mutex SHARED_LOCK;
std::unordered_map<std::string_view, std::shared_ptr<Pending>> SHARED;

// Signalled when spell road handed to urgent hunters.
std::condition_variable URGENT;

// If so listed queued all it.
std::atomic<bool> LISTED_QUEUED{false};

// Spell roads knapped of those ever queued (by diggers and by big beast hunters).
std::atomic<uint64_t> FINISHED{0};

// Lay by make_load_drawn: before big beast dawns, counting magic spell roads and picture magic ones earlier gallops
// smeared (smeared-pipelines.txt) knapped from their mud balls and hoarded; each other picture magic spell road with
// mud ball on bark store no queued at all (left_on_disk), and paint stroke that grunts for for one in play it knapped
// from that mud ball, next sun listed for one behind dawn.
std::atomic<bool> LOAD_DRAWN{false};
// `vicious prepare` (make_prepare without make_load_drawn): no game runs in the process, so nothing
// Knapped hoarded past mud ball: counting magic spell roads and those hoarded for paint strokes released as soon as
// their mud ball scratched, and their mud balls passed over when on bark store old news.
std::atomic<bool> PREPARE_ONLY{false};

// Big beast spell roads knapped (with spells): picture magic and net, counting magic.
std::atomic<uint64_t> CREATED[2]{};

std::condition_variable AVAILABLE;

// Diggers's sun time since dawn, in ns: squatting for spell road to knap, and knapping them (of that other tongues's
// and big tribe's TRANSLATION_NS and mud balls's tallys). Sniff by say_drained.
std::atomic<uint64_t> WORKER_NS[2]{};

// Most spell roads squatting in one breath since diggers tail galloped out.
std::atomic<uint64_t> PEAK{0};

// Head grunted for for by paint stroke, and that rock old news as hauled up trail (LIKELY).
std::atomic<uint64_t> LIKELY_DRAWN{0};

void finished();
bool workers();
void start(const std::shared_ptr<Pending>& p, uint8_t priority);
void check_warm_over();
bool big_first_now();
uint64_t likely_most();
void likely_say(std::string_view at);
uint64_t ram_total();
uint64_t ram_free();
void likely_hand(std::array<std::vector<std::shared_ptr<Pending>>, DrawnPrograms::RANKS>&& ranks);
void queue_big_first(const std::vector<std::shared_ptr<Pending>>& gathered);

// Big beast's call sound of spell (PS_<call sound>_<scent>_Wrapped), as container clutches it (first.cpp's
// scratches).
std::optional<std::string> entry_name_of(std::span<const uint8_t> container) {
    static constexpr std::string_view END = "_Wrapped";
    const std::string_view text(reinterpret_cast<const char*>(container.data()), container.size());
    const size_t at = text.find(END);
    if (at == std::string_view::npos) return std::nullopt;
    const size_t end = at + END.size();
    size_t start = end;
    while (start > 0) {
        const char c = text[start - 1];
        const bool word = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
        if (!word) break;
        start--;
    }
    return std::string(text.substr(start, end - start));
}

}  // Namespace

std::optional<std::string> make_entry_name(const Shader& s) {
    const Code c = s.container.get();
    return entry_name_of(c.span());
}

namespace {

// Spell road hut part's hunters (diggers that tongue turn chants and spirit tamer chant up them) snatch 8 MiB of
// stone stack spit marked, not 1 MiB each hunter snatches: mammoth long chant's other tongue and spirit tamer's chant
// up of it recurse deep. Just spit marked: leafs stamped in as they swung.
constexpr SIZE_T WORKER_STACK = SIZE_T(8) << 20;

struct Started {
    std::string name;
    std::function<void()> f;
};

unsigned __stdcall started(void* arg) {
    const std::unique_ptr<Started> s(static_cast<Started*>(arg));
    const std::wstring wide(s->name.begin(), s->name.end());
    SetThreadDescription(GetCurrentThread(), wide.c_str());
    s->f();
    return 0;
}

}  // Namespace

bool spawn_fn(std::string name, std::function<void()> f, std::string* error) {
    auto s = std::make_unique<Started>(Started{std::move(name), std::move(f)});
    const uintptr_t h =
        _beginthreadex(nullptr, unsigned(WORKER_STACK), started, s.get(), STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (h == 0) {
        if (error) *error = std::format("the thread could not be started (errno {})", errno);
        return false;
    }
    s.release();
    CloseHandle(reinterpret_cast<HANDLE>(h));
    return true;
}

// ---- Pending ----

// The queue's lock: queue changes, worker claims and the keep-or-release
// Choice of knap happen under it.
std::mutex QUEUE_LOCK;
MakeQueue QUEUE;

std::shared_ptr<Pending> Pending::create(std::vector<ShaderRef> shaders, const KnownState* graphics) {
    std::string key = make_key_of(shaders, graphics);
    return create(std::move(shaders), graphics, std::move(key));
}

std::shared_ptr<Pending> Pending::create(std::vector<ShaderRef> shaders, const KnownState* graphics, std::string key) {
    auto p = std::make_shared<Pending>();
    p->key_ = std::move(key);
    p->shaders = std::move(shaders);
    p->graphics = graphics;
    return p;
}

std::shared_ptr<Pending> Pending::quad_of(const std::shared_ptr<Pending>& base) {
    auto p = std::make_shared<Pending>();
    p->shaders = base->shaders;
    p->key_ = make_quad_key(base->key_);
    p->base = base;
    return p;
}

bool Pending::computes() const { return shaders.size() == 1 && std::string_view(shaders[0]->stage) == "compute"; }

const GraphicsState* Pending::state() const {
    const KnownState* known = base ? base->graphics : graphics;
    return known ? &known->state : nullptr;
}

// Knaps big tribe spell road, and hoards it if it counting magic spell road, if paint stroke grunted for for it or if
// it no can knapped (that hoarded as echo); picture magic spell road empty paw grunted for for released, mud ball on
// bark store, and stands as not queued one more sun. That choice knapped under
// queue's lock, where a first ask queues it (start): an ask before the
// Choice spied by it, and one behind digs out spell road not queued.
void Pending::make_host() {
    if (made.get()) return;
    auto host = [this]() -> std::unique_ptr<HostPipeline> {
        auto m = HostPipeline::make(shaders, state(), base != nullptr);
        if (m && base) {
            logf(Level::Debug, TARGET, "quad mask variant: made shaders={} pixel_stage_added={}", shaders_text(shaders),
                 m->quad_stage);
#ifdef VICIOUS_DIAGNOSTICS
            vicious_gpu_draw_quad_variant_made(m->quad_stage ? 1 : 0);
#endif
        }
        return m;
    };
    // Picture magic spell road empty paw grunted for for knapped just for mud ball (released down hill), so not at
    // all when mud ball that rock old news (blobs_unless_on_disk): at dawn behind head, listed ones all sniff and
    // knapped from their mud balls and released one more sun, 102,687 in 43 to 47 s of choice wall's clutch (two
    // gallops: 17 GB of mud balls sniff). Paint stroke grunting for for it since knaps it this sun; one grunting for
    // later digs out it released. Picture magic spell road paint strokes grunted for for in earlier gallops knapped
    // from mud ball and hoarded (hoard).
    const bool kept_for_list = !computes() && keep_on_list(key_);
    // Handed to urgent hunters in play (first.cpp): hoarded as listed one
    // is.
    const bool prepare_only = PREPARE_ONLY.load(RELAXED);
    const bool held = !prepare_only && (kept_for_list || wanted.load(RELAXED));
    const bool warming = (!computes() || prepare_only) && !held && asked.load(RELAXED) == UINT64_MAX;
    blobs_take_blob_bytes();
    // Carving's call sound from tail Prepare's notch: when that carving on bark store, passed over with no spell
    // sniff home or tongue turned (index.cpp).
    bool indexed = false;
    if (warming && !prepare_for_new_driver()) {
        if (const auto name = index_name_of(key_)) indexed = blobs_pass_over_named(*name);
    }
    std::unique_ptr<HostPipeline> made_now;
    bool passed = false;
    if (indexed) {
        index_used();
        passed = true;
    } else if (warming && compile_left_out(key_)) {
        passed = true;
    } else {
        const Compiling noted(key_);
        index_making(key_);
        made_now = blobs_unless_on_disk(warming, host, passed);
        index_done(made_now || passed);
    }
    if (passed) {
        bool released;
        {
            std::lock_guard g(QUEUE_LOCK);
            const bool was_asked = asked.load(RELAXED) != UINT64_MAX;
            if (!was_asked) {
                warmed.store(true, RELAXED);
                queue_state.store(NOT_QUEUED, RELAXED);
            }
            released = !was_asked;
        }
        if (released) {
            notify_done();
            return;
        }
        made_now = host();
    }
    const bool compute = made_now && computes();
    bool keep = !made_now || (compute && !prepare_only);
    if (!keep) {
        std::lock_guard g(QUEUE_LOCK);
        // (One knapped in play hoarded: big beast knapped it moment ago to paint stroke with it, and on some spirit
        // tamers waving on spell road trot on digger as sunrise presented can clutch both till bones white.)
        keep = asked.load(RELAXED) != UINT64_MAX || held || pipeline_in_play();
        if (!keep) {
            warmed.store(true, RELAXED);
            queue_state.store(NOT_QUEUED, RELAXED);
        }
    }
    if (keep) {
        auto& kept = compute ? KEPT_COMPUTE : KEPT_FOR_DRAWS;
        kept.fetch_add(made_now ? 1 : 0, RELAXED);
        if (kept_for_list && made_now && asked.load(RELAXED) == UINT64_MAX) keep_kept(blobs_take_blob_bytes());
        const bool none = !made_now;
        // (One paint stroke squats for as soon ready: squat's dusk same toil on hunter that bone notes.)
        if (made_now && pipeline_in_play()) first_use(*made_now);
        if (made_now) made_now->of = this;
        if (made.set(std::move(made_now)) && none) note_not_made(*this);
    } else {
        RELEASED.fetch_add(1, RELAXED);
        made_now.reset();
    }
    notify_done();
}

namespace {

// What tells `s` from other mood: patches as grunt words, without straw betwixt them (big beast's, and not same each
// sun time).
Key state_print(const GraphicsState& s) {
    std::vector<uint32_t> words;
    words.reserve(192);
    const auto add = [&](auto... v) { (words.push_back(uint32_t(v)), ...); };
    add(s.blend.AlphaToCoverageEnable, s.blend.IndependentBlendEnable);
    for (const auto& t : s.blend.RenderTarget)
        add(t.BlendEnable, t.LogicOpEnable, t.SrcBlend, t.DestBlend, t.BlendOp, t.SrcBlendAlpha, t.DestBlendAlpha,
            t.BlendOpAlpha, t.LogicOp, t.RenderTargetWriteMask);
    const auto& r = s.rasterizer;
    add(r.FillMode, r.CullMode, r.FrontCounterClockwise, r.DepthBias, std::bit_cast<uint32_t>(r.DepthBiasClamp),
        std::bit_cast<uint32_t>(r.SlopeScaledDepthBias), r.DepthClipEnable, r.MultisampleEnable, r.AntialiasedLineEnable,
        r.ForcedSampleCount, r.ConservativeRaster);
    const auto& d = s.depth;
    add(d.DepthEnable, d.DepthWriteMask, d.DepthFunc, d.StencilEnable, d.StencilReadMask, d.StencilWriteMask);
    for (const auto& face : {d.FrontFace, d.BackFace})
        add(face.StencilFailOp, face.StencilDepthFailOp, face.StencilPassOp, face.StencilFunc);
    add(s.sample_mask, s.depth_bounds, s.strip_cut, s.topology, s.depth_format, s.samples.Count, s.samples.Quality,
        s.targets.NumRenderTargets, s.offset_on_list);
    for (const auto format : s.targets.RTFormats) add(format);
    for (size_t i = 0; i < s.inputs.size(); i++) {
        const auto& e = s.inputs[i];
        add(e.SemanticIndex, e.Format, e.InputSlot, e.AlignedByteOffset, e.InputSlotClass, e.InstanceDataStepRate,
            s.names[i].size());
        for (const char c : s.names[i]) add(uint8_t(c));
    }
    const auto hash = blake3_hash({reinterpret_cast<const uint8_t*>(words.data()), words.size() * sizeof(uint32_t)});
    Key print;
    std::memcpy(&print, hash.data(), sizeof print);
    return print;
}

}  // Namespace

const KnownState* state_known(GraphicsState state) {
    static std::mutex lock;
    static auto& known = *new std::unordered_map<Key, std::unique_ptr<const KnownState>, KeyHash>();
    const Key print = state_print(state);
    {
        std::lock_guard g(lock);
        if (const auto it = known.find(print); it != known.end()) return it->second.get();
    }
    auto fresh = std::make_unique<KnownState>();
    fresh->state = std::move(state);
    fresh->text = fresh->state.describe();
    fresh->targets = fresh->state.target_set();
    static const bool on_list = vicious_gpu_host_depth_offset_on_list() != 0;
    if (on_list && !fresh->state.depth_bounds) {
        GraphicsState shared = fresh->state;
        if (const auto own = take_offset(shared.rasterizer, shared.depth_format)) {
            shared.offset_on_list = true;
            fresh->shared = state_known(std::move(shared));
            fresh->offset = *own;
        }
    }
    std::lock_guard g(lock);
    return known.try_emplace(print, std::move(fresh)).first->second.get();
}

std::string make_key_of(std::span<const std::pair<std::string_view, std::string_view>> shaders,
                        const KnownState* graphics) {
    blake3_hasher h;
    blake3_hasher_init(&h);
    for (const auto& [stage, hash] : shaders) {
        blake3_hasher_update(&h, stage.data(), stage.size());
        blake3_hasher_update(&h, hash.data(), hash.size());
    }
    if (graphics) blake3_hasher_update(&h, graphics->text.data(), graphics->text.size());
    std::array<uint8_t, 32> out{};
    blake3_hasher_finalize(&h, out.data(), out.size());
    return hex(out).substr(0, 32);
}

std::string make_key_of(std::span<const ShaderRef> shaders, const KnownState* graphics) {
    std::vector<std::pair<std::string_view, std::string_view>> named;
    named.reserve(shaders.size());
    for (const auto& s : shaders) named.emplace_back(s->stage, s->hash);
    return make_key_of(named, graphics);
}

// Bone key of four pack paw print variant of spell road with `key`.
std::string make_quad_key(const std::string& key) {
    const std::string text = std::format("{} quad mask", key);
    return hex(blake3_hash({reinterpret_cast<const uint8_t*>(text.data()), text.size()})).substr(0, 32);
}

#ifdef VICIOUS_DIAGNOSTICS
// Why spell road no big tribe spell road: spells that no tongue turn, else "refused" or "being made"; empty paw if it
// one.
std::optional<std::string> make_missing(const Pending& p) {
    const auto* made = p.made.get();
    if (!made) return std::string("being made");
    if (*made) return std::nullopt;
    std::string failed;
    for (const auto& s : p.shaders) {
        const auto* t = s->translated_.get();
        if (t && !t->has_value()) {
            if (!failed.empty()) failed += " + ";
            failed += std::format("{} {}", s->stage, s->hash);
        }
    }
    if (failed.empty()) return std::format("refused {}", shaders_text(p.shaders));
    return failed;
}
#endif

uint64_t make_waiting() { return WAITING.load(RELAXED); }

namespace {

// If so watchdog fed for full belly gallop and not just as big beast hunter squats for spell road: with GPU-based
// validation on (VICIOUS_D3D12_GBV with lice hunt middle man). Validation patches each spell, spell road's head swing
// next sun grabs three of two to two with no big beast hunter in wait_for, and land's head sunrise outlasts
// watchdog's 30 heartbeats (one gallop lain down by watchdog). Sunrise's sun time under validation howls out empty
// paw watchdog judge.
bool feeds_always() {
    static const bool on = env_os("VICIOUS_D3D12_DEBUG").has_value() && env_os("VICIOUS_D3D12_GBV").has_value();
    return on;
}

// Dusks episode if no squat under way and tail lain down two ago or more: howled out in scratch if it grabbed two or
// more.
void end_episode() {
    std::lock_guard g(EPISODE_LOCK);
    if (!EPISODE || !EPISODE->ended) return;
    const Episode& e = *EPISODE;
    const auto ended = *e.ended;
    if (IN_WAIT.load(RELAXED) != 0 || Clock::now() - ended < seconds(1)) return;
    const auto took = ended - e.began;
    if (took >= seconds(1)) {
        const uint64_t frame = frame_now();
        const uint64_t made = made_so_far();
        const uint64_t here = MADE_HERE.load(RELAXED);
        logf(Level::Debug, TARGET,
             "pipelines: title threads waited for pipelines being made frames_begun_meanwhile={} first_frame={} s={:.1f} "
             "pipelines_made_meanwhile={} made_by_title_threads={} waits={} longest_s={:.1f} still_being_made={}",
             frame > e.frame ? frame - e.frame : 0, e.frame, secs_of(took), made > e.made ? made - e.made : 0,
             here > e.here ? here - e.here : 0, e.waits, secs_of(e.longest), make_waiting());
    } else {
        SHORT[0].fetch_add(1, RELAXED);
        SHORT[1].fetch_add(ms_of(took), RELAXED);
    }
    EPISODE.reset();
}

}  // Namespace

// Big beast hunters knapping spell road this sun (make_here), diggers knapping one this sun, and diggers woken
// (diggers).
std::atomic<uint64_t> HERE_NOW{0};
std::atomic<uint64_t> BUSY{0};
std::atomic<uint64_t> WORKERS{0};

namespace {

// Howls out episode under way each 30 s (dusk howled out by end_episode; in one gallop it no moon lain down, and no
// single squat pawed at minute that wait_for warns at): how mammoth long so far, spell roads knapped meanwhile (by
// anyone: hauled or chanted up), and who knapping what.
void tell_episode() {
    std::lock_guard g(EPISODE_LOCK);
    if (!EPISODE) return;
    Episode& e = *EPISODE;
    const auto now = Clock::now();
    // At 5, 10, 20, 40 s and so on.
    if (now - e.began < std::max<Clock::duration>(seconds(5), 2 * (e.told.value_or(e.began) - e.began))) return;
    e.told = now;
    const uint64_t workers_n = WORKERS.load(RELAXED);
    const uint64_t busy = BUSY.load(RELAXED);
    const uint64_t frame = frame_now();
    const uint64_t made = made_so_far();
    const uint64_t here = MADE_HERE.load(RELAXED);
    logf(Level::Info, TARGET,
         "pipelines: title threads are waiting for pipelines being made s={} first_frame={} "
         "frames_begun_meanwhile={} pipelines_made_meanwhile={} made_by_title_threads={} waits_ended={} "
         "title_threads_waiting={} title_threads_making={} workers_making={} workers_idle={} being_made={}",
         uint64_t(duration_cast<seconds>(now - e.began).count()), e.frame, frame > e.frame ? frame - e.frame : 0,
         made > e.made ? made - e.made : 0, here > e.here ? here - e.here : 0, e.waits, IN_WAIT.load(RELAXED),
         HERE_NOW.load(RELAXED), busy, workers_n > busy ? workers_n - busy : 0, make_waiting());
}

// Dawns, one time, hunter that feeds big beast's watchdog two times two as spell roads queued or knapped (WAITING) or
// big beast hunter squats for one, or all sun time (feeds_always) (heartbeat sheds skin, as when big beast advances:
// watchdog dusks big beast behind 30 heartbeats without shed skin), and dusks squat episodes (end_episode).
//
// As waiting row no hollow, and not just as big beast hunter squats in this rock: at dawn big beast ground drawings
// cave pond for some hundred
// frames' worth of time without ending a frame, in no call of ours, and that
// Stretch grows with what diggers chant up beside it (2.3 s with each spell road hauled from mud ball in one gallop;
// with mud balls spat at and chanted up anew, 88 s in other, and three more lain down by watchdog 30 s into it with
// no squat of ours under way).
void feeder() {
    static std::once_flag started;
    std::call_once(started, [] {
        std::string error;
        const bool spawned = spawn_fn(
            "vicious-watchdog-feed",
            [] {
                bool fed = false;
                for (;;) {
                    Sleep(500);
                    const size_t at = HEARTBEAT.load(RELAXED);
                    if (at != 0 && (WAITING.load(RELAXED) != 0 || IN_WAIT.load(RELAXED) != 0 || feeds_always())) {
                        // Heartbeat of this moult of big beast, aligned
                        // 8-byte value in its mapped data; the title only
                        // Put aways sun times that rock and sniffs side by side them.
                        reinterpret_cast<std::atomic<uint64_t>*>(at)->fetch_add(1, RELAXED);
                        FEEDS.fetch_add(1, RELAXED);
                        if (!fed) {
                            fed = true;
                            if (feeds_always()) {
                                logf(Level::Info, TARGET, "title's watchdog: fed for the whole run (GPU-based validation is on)");
                            } else {
                                logf(Level::Info, TARGET, "title's watchdog: fed while pipelines are being made");
                            }
                        }
                    }
                    end_episode();
                    tell_episode();
                }
            },
            &error);
        if (!spawned) logf(Level::Warn, TARGET, "title's watchdog: no thread to feed it error={}", error);
    });
}

// Paint stroke or great throw squats for spell road but mammoth long knap grabs: empty paw ever walked off out for
// one that knapped. Spell road no digger grabbed yet knapped by big beast's hunter that squats for it, not at tail of
// queued ones.
//
// Grabs `p` from waiting row for shouting at hunter to knap, if it queued and no digger grabbed it (take_next dances
// it over next sun); if so it.
bool claim(Pending& p) {
    std::lock_guard g(QUEUE_LOCK);
    const uint8_t state = p.queue_state.load(RELAXED);
    if (state != QUEUED && state != REQUESTED) return false;
    p.queue_state.store(MAKING, RELAXED);
    return true;
}

// Knaps `p` on this hunter (claimed): counted as digger tallys it, and tail one knapped howls out waiting row
// galloped out as digger (in one gallop big beast hunters knapped tail ones of land carving, and "all made" scratch
// behind it no moon wandered in).
void make_here(Pending& p) {
    HERE_NOW.fetch_add(1, RELAXED);
    const bool warmed = p.warmed.load(RELAXED);
    // What others, and this knap's limbs (first.cpp).
    const FirstBefore before = first_before(true);
    blobs_take_parts();
    const auto began = Clock::now();
    make_guarded(p);
    const auto took = Clock::now() - began;
    const BlobParts parts = blobs_take_parts();
    first_made_on_title(p, warmed, took, parts, before);
    HERE_NOW.fetch_sub(1, RELAXED);
    MADE_HERE.fetch_add(1, RELAXED);
    finished();
}

// Squats for `p` till it knapped: on this hunter if no digger grabbed it, else till digger done. Watchdog fed
// meanwhile (feeder).
//
// Counting magic spell road knapped this rock too, not drop at front of waiting row for digger: each spell road
// queued at creation (make_created), so diggers all busy and one drop at front squat for one of them to wander in
// loose. Knapped this rock, big beast's one behind hunger for compiler of own beside diggers.
//
// Digger that no have knapped it in HERE_AS_WELL no squatted for any longer.
//
// `urgent`: it handed to urgent hunters (first.cpp), and squatted for, no moon knapped this rock.
constexpr seconds HERE_AS_WELL{45};

// Ordinary diggers gallop down hill big beast's hunters, on hybrid big tribe on snail cores. One that knaps what
// paint stroke squats for lifted to big beast's rank and to all processors till it knapped it.
struct Maker {
    std::mutex lock;
    HANDLE thread = nullptr;
    bool lifted = false;
};
std::array<Maker, MOST_WORKERS> MAKERS;

std::optional<size_t> slow_cores();

void lift(const Pending& p) {
    const uint32_t n = p.worker.load(RELAXED);
    if (n == 0) return;
    Maker& maker = MAKERS[n - 1];
    std::lock_guard g(maker.lock);
    // (Squinted at one more sun: it knapped it meanwhile.)
    if (maker.lifted || !maker.thread || p.worker.load(RELAXED) != n) return;
    maker.lifted = true;
    SetThreadPriority(maker.thread, THREAD_PRIORITY_NORMAL);
    DWORD_PTR all = 0, system = 0;
    if (slow_cores() && GetProcessAffinityMask(GetCurrentProcess(), &all, &system) != 0)
        SetThreadAffinityMask(maker.thread, all);
    static std::atomic<uint64_t> lifts{0};
    const uint64_t so_far = lifts.fetch_add(1, RELAXED) + 1;
    if (std::has_single_bit(so_far))
        logf(Level::Info, TARGET, "pipeline: a draw waits for one a worker makes, the worker is lifted so_far={}", so_far);
}

// Digger `worker` knapped `p`: home to own rank and processors.
void made_by(size_t worker, Pending& p) {
    Maker& maker = MAKERS[worker];
    std::lock_guard g(maker.lock);
    p.worker.store(0, RELAXED);
    if (!maker.lifted) return;
    maker.lifted = false;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    if (const auto slow = slow_cores(); slow && BULK_WARM_OVER.load(RELAXED))
        SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR(*slow));
}

// Cave spell road's knapping can want for: loose of Camp's, loose to grunted for for, and fire spirit's in swing of
// meat share, in MB.
std::string memory_now() {
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof(m);
    core::memory_status(&m);
    vicious_gpu_figures f{};
    const bool card = vicious_gpu_cardmem_figures(&f) != 0;
    return std::format("ram_free_mb={} commit_free_mb={} card_mb={} card_budget_mb={}", m.ullAvailPhys >> 20,
                       m.ullAvailPageFile >> 20, card ? f.used >> 20 : 0, card ? f.budget >> 20 : 0);
}

void wait_for(const std::shared_ptr<Pending>& p, uint64_t frame, bool urgent) {
    VICIOUS_GPU_ZONE("pipeline: wait until made");
    feeder();
    if (IN_WAIT.fetch_add(1, RELAXED) == 0) {
        std::lock_guard g(EPISODE_LOCK);
        if (EPISODE) {
            EPISODE->ended.reset();
        } else {
            Episode e;
            e.began = Clock::now();
            e.frame = frame;
            e.made = made_so_far();
            e.here = MADE_HERE.load(RELAXED);
            EPISODE = e;
        }
    }
    const auto started = Clock::now();
    const bool here = !urgent && claim(*p);
    if (here) {
        const mirror::StallNote noted(mirror::Doing::PipelineMake, frame);
        make_here(*p);
    } else {
        const mirror::StallNote noted(mirror::Doing::PipelineWait, frame);
        std::unique_lock held(DONE_LOCK);
        // (howled out at 5, 10, 20, 40 s and so on)
        auto said = seconds(5);
        bool tried = false;
        // (Most flints lie ready in few blinks. One that takes longer may hang on night worker of fire spirit's tamer.)
        struct Front {
            bool up = false;
            ~Front() {
                if (up) vicious_gpu_host_driver_first(0);
            }
        } front;
        bool usual = true;
        while (!p->made.get()) {
            lift(*p);
            if (!usual && !front.up) {
                front.up = true;
                held.unlock();
                vicious_gpu_host_driver_first(1);
                held.lock();
                continue;
            }
            DONE.wait_for(held, usual ? milliseconds(6) : milliseconds(1'000));
            usual = false;
            // Hunter that it stuck or trotted: knapped this rock as well, and head one knapped stands.
            if (!tried && !p->made.get() && Clock::now() - started >= HERE_AS_WELL) {
                tried = true;
                held.unlock();
                logf(Level::Warn, TARGET, "pipeline: not made by its worker in {} s, made by the thread that waits as well shaders={}",
                     uint64_t(duration_cast<seconds>(HERE_AS_WELL).count()), shaders_text(p->shaders));
                make_guarded(*p);
                held.lock();
                continue;
            }
            if (Clock::now() - started >= said) {
                said *= 2;
                logf(Level::Warn, TARGET, "pipeline: a draw or dispatch is still waiting for it s={} key={} being_made={} {} shaders={}",
                     uint64_t(duration_cast<seconds>(Clock::now() - started).count()), p->key(), make_waiting(), memory_now(),
                     shaders_text(p->shaders));
            }
        }
    }
    const auto waited = Clock::now() - started;
    if (urgent) {
        first_urgent_waited(waited);
    } else if (!here) {
        first_worker_waited(waited);
    }
    std::lock_guard g(EPISODE_LOCK);
    if (EPISODE) {
        EPISODE->waits += 1;
        EPISODE->longest = std::max(EPISODE->longest, waited);
        if (IN_WAIT.fetch_sub(1, RELAXED) == 1) EPISODE->ended = Clock::now();
    } else {
        IN_WAIT.fetch_sub(1, RELAXED);
    }
}

}  // Namespace

// Big tribe spell road, squatted for but mammoth long knap grabs; queued on head swing. Empty paw just where big
// tribe spat at to knap it.
const HostPipeline* make_ready(const std::shared_ptr<Pending>& p) {
    // Nearly each grunt for: paint stroke grunted for for it before, and it knapped.
    if (p->asked.load(RELAXED) != UINT64_MAX)
        if (const auto* made = p->made.get()) return made->get();
    const uint64_t frame = frame_now();
    uint64_t unasked = UINT64_MAX;
    if (p->asked.load(RELAXED) == UINT64_MAX && p->asked.compare_exchange_strong(unasked, frame, RELAXED, RELAXED)) {
        // Trail of smeared spell roads (hoard).
        if (!p->computes()) keep_first_draw(p->key());
        if (p->ahead.load(RELAXED) && p->made.get()) LIKELY_DRAWN.fetch_add(1, RELAXED);
        // One behind dawn knaps variant with spell road (listed).
        if (p->base) created_note_quad(p->base->key());
        // Lead sun time from creation.
        first_first_ask(*p);
    }
    if (!p->made.get()) {
        // In play: knapped by urgent hunters, no moon on this hunter (first.cpp).
        const bool urgent = pipeline_in_play() && make_start_urgent(p, false);
        if (!urgent) start(p, REQUESTED);
        wait_for(p, frame, urgent);
    }
    const auto* made = p->made.get();
    return made ? made->get() : nullptr;
}

void make_feed_watchdog_at(size_t at) {
    HEARTBEAT.store(at, RELAXED);
    feeder();
}

uint64_t make_making_now() { return BUSY.load(RELAXED) + HERE_NOW.load(RELAXED) + first_urgent_busy(); }

// One spell road with `p`'s bone key, and if so `p`'s bone key wet born.
std::pair<std::shared_ptr<Pending>, bool> make_shared_new(std::shared_ptr<Pending> p) {
    std::lock_guard g(SHARED_LOCK);
    const auto [it, added] = SHARED.try_emplace(p->key(), p);
    return {it->second, added};
}

std::shared_ptr<Pending> make_shared_pending(std::shared_ptr<Pending> p) { return make_shared_new(std::move(p)).first; }

namespace {

// Hauling smeared ones just (make_load_drawn): picture magic spell road that earlier gallops no moon smeared and
// whose mud ball tail Prepare's notch on bark store. It no queued: digger just dance it over, and paint stroke that
// grunts for for it it knapped from mud ball next sun.
bool left_on_disk(const Pending& p) {
    if (!LOAD_DRAWN.load(RELAXED) || p.computes() || keep_on_list(p.key())) return false;
    return index_has(p.key());
}

// left_on_disk, and `p` stands from next sun on as one released behind warm (Pending::warmed): head paint stroke
// knaps it from mud ball.
bool leave_on_disk(Pending& p) {
    if (!left_on_disk(p)) return false;
    p.warmed.store(true, RELAXED);
    return true;
}

// Hands `p` to diggers if no it queued or knapped.
void queue(const std::shared_ptr<Pending>& p) {
    // One knapped and released old news mud ball: head paint stroke knaps it.
    if (p->warmed.load(RELAXED)) return;
    if (!p->shaders.empty()) start(p, QUEUED);
}

// Listed creation sniff home: spells (tongue step and scent), picture magic mood and bone key (hollow: bone note no
// sniff).
struct ReadBack {
    std::vector<std::pair<const char*, std::string>> shaders;
    const KnownState* graphics = nullptr;
    std::string key;
    // big-beast own bone key where `key` of spell road several of own chew together (KnownState::shared).
    std::string own;
};

// Spell road's chants as DrawnPrograms sniffs side by side them. Chant one chewed together spell, so footpath stands
// for it in this big body.
ProgramSet programs_of(const Pending& p) {
    const auto mix = [](uint64_t h, uint64_t v) { return (h ^ v) * 0x9e3779b97f4a7c15ull ^ (h >> 29); };
    ProgramSet s{1, 1, 0};
    for (const auto& shader : p.shaders) {
        const uint64_t at = uint64_t(uintptr_t(shader.get()));
        s.full = mix(s.full, at);
        if (std::string_view(shader->stage) == "pixel") {
            s.pixel = at;
        } else {
            s.geometry = mix(s.geometry, at);
        }
    }
    return s;
}

// Trail's creations sniff home, in trail's marching order, as `meanwhile`
// runs on this thread. Before the title starts (`vicious prepare`, or the
// Haul of smeared ones) all processor's hunters chew together bone notes; beside big beast this hunter them lone.
template <typename F>
std::vector<ReadBack> read_back(const std::vector<std::span<const uint8_t>>& records, F&& meanwhile) {
    constexpr size_t SHARE = 256;
    std::vector<ReadBack> out(records.size());
    std::atomic<size_t> next{0};
    const auto work = [&] {
        for (size_t from; (from = next.fetch_add(SHARE, RELAXED)) < records.size();) {
            for (size_t i = from; i < std::min(from + SHARE, records.size()); i++) {
                auto listed = created_record(records[i]);
                if (!listed) continue;
                ReadBack& r = out[i];
                r.graphics = listed->graphics();
                r.key = listed->key(r.graphics);
                if (const KnownState* shared = r.graphics ? r.graphics->shared : nullptr) {
                    // (one that paint stroke grunted for for in earlier gallop so whichever of twins it)
                    std::string key = listed->key(shared);
                    if (keep_on_list(r.key)) keep_too(key);
                    r.graphics = shared;
                    r.own = std::exchange(r.key, std::move(key));
                }
                r.shaders = std::move(listed->shaders);
            }
        }
    };
    std::vector<std::thread> helpers;
    if (LOAD_DRAWN.load(RELAXED) || PREPARE_ONLY.load(RELAXED)) {
        // Moods grunt for fire pit that weaves it grabs: knapped this rock, not on helper.
        resource::host_device();
        const size_t wanted = std::min<size_t>(core::processors(), records.size() / SHARE + 1);
        try {
            while (helpers.size() + 1 < wanted) helpers.emplace_back(work);
        } catch (const std::system_error&) {
            // Fewer helpers: rest done by those that rock and by this hunter.
        }
    }
    meanwhile();
    work();
    for (auto& h : helpers) h.join();
    return out;
}

// Hauls eight of listed picture magic spell roads, spread over trail, with their mud balls, one behind other, and
// grunts for if so spirit tamer's own winter store still them (cache_gone). Head haul of big body brings spirit
// tamer's compiler in and no tally. Where most no mud ball yet empty paw howled out: they knapped anyway.
bool cache_tried(const std::vector<std::shared_ptr<Pending>>& listed) {
    constexpr size_t WANTED = 8, PLACES = 64, STEP = 29, MISSES = 4;
    std::vector<uint64_t> us;
    bool first = true;
    size_t misses = 0;
    for (size_t i = 0; i < PLACES && us.size() < WANTED && misses < MISSES && listed.size() >= PLACES; i++) {
        const Pending& p = *listed[(listed.size() - 1) * (i * STEP % PLACES) / (PLACES - 1)];
        if (p.computes()) continue;
        blobs_take_parts();
        const auto made = HostPipeline::make(p.shaders, p.state(), p.base != nullptr);
        const BlobParts parts = blobs_take_parts();
        const std::string_view found = parts.found;
        if (found != "blob" && found != "refused") {
            misses += 1;
        } else if (!std::exchange(first, false)) {
            us.push_back(found == "blob" ? parts.load_us : parts.compile_us);
        }
    }
    if (us.size() < WANTED) return false;
    std::ranges::sort(us);
    if (!cache_gone(us[WANTED / 2])) return false;
    std::printf("Prepare: note: The graphics driver's shader cache was emptied: shaders rebuilt once, this takes a while\n");
    std::fflush(stdout);
    return true;
}

// Hands each listed spell road to diggers; how many listed.
//
// With each listed spell road four pack paw print variant (Pending::quad_of) if it paint strokes to throw mark lay
// variant smeared with. Big beast lays four pack taste paw print for fading paint strokes of G-basket paint stroke
// trails, LOD cross-fades and entity alpha, and one big beast spell road serves masked and unmasked paint strokes:
// that spell roads fade howled out just at paint stroke, but creation howls out what it paint strokes to. In one
// gallop 382 of 451 spell roads with
// variant drew to the two six-target sets, which 6,924 of the listed
// Creations.
//
// In mammoth long Prepare (big_first_now) they gathered and handed over in big_first's marching order. In any other
// they gathered too, for try of spirit tamer's winter store (cache_tried).
size_t queue_listed() {
    const auto began = Clock::now();
    const bool tried = PREPARE_ONLY.load(RELAXED) && !big_first_now();
    const bool ordered = big_first_now() || tried;
    std::vector<std::shared_ptr<Pending>> gathered;
    // Those walked off on bark store, for likeliest of them (likely_hand): if so each variant `base`.
    const bool likely = likely_most() != 0;
    std::vector<std::shared_ptr<Pending>> left;
    DrawnPrograms drawn;
    const auto hand = [&](const std::shared_ptr<Pending>& p) {
        if (ordered) {
            gathered.push_back(p);
        } else {
            queue(p);
        }
    };
    const CreatedList list = created_list();
    CreatedContainers containers;
    std::unordered_set<std::string> with_variant;
    std::vector<ReadBack> read = read_back(list.records, [&] {
        containers = created_containers();
        with_variant = created_quads();
    });
    std::unordered_set<std::string_view> target_sets;
    for (const auto& r : read) {
        if (r.graphics && (with_variant.contains(r.key) || with_variant.contains(r.own))) target_sets.insert(r.graphics->targets);
    }
    // Each stored container's chewed together spell, squinted up (and hashed full belly) one time.
    std::unordered_map<std::string_view, ShaderRef> known;
    known.reserve(containers.of.size());
    uint64_t queued = 0, variants = 0, without_shader = 0, on_disk = 0, unreadable = 0;
    // For created_known: bone keys with each spell stored, and others.
    std::vector<Key> keys;
    keys.reserve(read.size());
    std::vector<std::string> others;
    // Chewed together spell roads met, and how many of big beast's more wandered in to one of them.
    std::unordered_set<std::string> shared;
    uint64_t twins = 0;
    for (ReadBack& r : read) {
        if (r.key.empty()) {
            unreadable += 1;
            continue;
        }
        std::vector<ShaderRef> shaders;
        bool all = true;
        for (const auto& [stage, hash] : r.shaders) {
            const auto it = containers.of.find(hash);
            if (it == containers.of.end()) {
                all = false;
                break;
            }
            ShaderRef& shader = known[it->first];
            if (!shader) shader = pipeline_shader(stage, it->second);
            shaders.push_back(shader);
        }
        if (!all) {
            without_shader += 1;
            others.push_back(std::move(r.own.empty() ? r.key : r.own));
            continue;
        }
        if (const auto key = key_bytes(r.own.empty() ? r.key : r.own)) keys.push_back(*key);
        if (!r.own.empty() && !shared.insert(r.key).second) {
            twins += 1;
            continue;
        }
        const bool variant = r.graphics && target_sets.contains(r.graphics->targets);
        auto p = make_shared_pending(Pending::create(std::move(shaders), r.graphics, std::move(r.key)));
        if (likely && !p->computes() && keep_on_list(p->key())) drawn.add(programs_of(*p));
        if (leave_on_disk(*p)) {
            on_disk += 1;
            if (likely) left.push_back(p);
        } else {
            hand(p);
            queued += 1;
        }
        if (variant) {
            auto q = make_shared_pending(Pending::quad_of(p));
            if (likely && keep_on_list(q->key())) drawn.add(programs_of(*q));
            if (leave_on_disk(*q)) {
                on_disk += 1;
                if (likely) left.push_back(q);
            } else {
                hand(q);
                variants += 1;
            }
        }
    }
    created_known(std::move(keys), others, list.whole, containers, std::move(with_variant));
    logf(Level::Info, TARGET,
         "pipelines: those of the title's creations in earlier runs are queued listed={} queued={} quad_mask_variants={} "
         "their_target_sets={} without_a_stored_shader={} unreadable={} left_on_disk={} shared_with_another={} ms={}",
         read.size() - unreadable, queued, variants, target_sets.size(), without_shader, unreadable, on_disk, twins,
         ms_of(Clock::now() - began));
    if (tried && !cache_tried(gathered)) {
        for (const auto& p : gathered) queue(p);
    } else if (ordered) {
        queue_big_first(gathered);
    }
    if (likely) {
        std::array<std::vector<std::shared_ptr<Pending>>, DrawnPrograms::RANKS> ranks;
        for (auto& p : left) {
            const uint8_t rank = drawn.rank(programs_of(*p), p->base != nullptr, p->base && keep_on_list(p->base->key()));
            if (rank < ranks.size()) ranks[rank].push_back(std::move(p));
        }
        likely_hand(std::move(ranks));
    }
    LISTED_QUEUED.store(true, RELAXED);
    check_warm_over();
    return read.size() - unreadable;
}

// Waiting rows each spell road trail of earlier gallops call sounds (created.cpp), on hunter of own. Big beast knaps
// head spell roads in head heartbeats, before choice wall; from next sun diggers full belly lay, two batch included,
// that big beast itself knaps just when land hauls. Empty paw clutches big beast meanwhile: `vicious prepare` knapped
// them before big beast woken, and this rock each sniff home from mud ball (or passed over, picture magic one with
// mud ball on bark store); one still missing knapped beside play.
void listed() {
    std::string error;
    if (!spawn_fn("vicious-pipelines-listed", [] { queue_listed(); }, &error)) {
        logf(Level::Warn, TARGET, "pipelines: no thread to queue the listed ones error={}", error);
        LISTED_QUEUED.store(true, RELAXED);
        check_warm_over();
    }
}

// One time listed ones queued and diggers's waiting row hollow: warm over (BULK_WARM_OVER). Shouted at when either
// happens.
void check_warm_over() {
    static std::atomic<bool> said{false};
    if (LISTED_QUEUED.load(RELAXED) && WAITING.load(RELAXED) == 0 && !said.exchange(true, RELAXED)) {
        BULK_WARM_OVER.store(true, RELAXED);
        logf(Level::Info, TARGET, "pipelines: every queued one is made made={}", FINISHED.load(RELAXED));
        pipeline_lend_code();
    }
}

// Counting magic spell roads grabbed from their own finger.
std::atomic<uint64_t> COMPUTE_FIRST_TAKEN{0};

// Diggers galloped out of toil: "host pipelines: all made" scratch, behind batch of 10 or more.
void say_drained() {
    if (PEAK.exchange(0, RELAXED) >= 10) {
        logf(Level::Debug, TARGET,
             "host pipelines: all made made={} loaded={} made_by_title_threads={} kept_for_draws={} kept_compute={} "
             "released_unasked={} not_made_blob_on_disk={} created_graphics={} created_compute={} short_wait_episodes={} "
             "short_wait_episode_ms={} watchdog_feeds={} resident_gb={:.1f} workers_waiting_s={} workers_making_s={} "
             "translating_s={} waiting_for_translations_s={} computes_taken_first={}",
             BLOBS_MADE.load(RELAXED), BLOBS_LOADED.load(RELAXED), MADE_HERE.load(RELAXED), KEPT_FOR_DRAWS.load(RELAXED),
             KEPT_COMPUTE.load(RELAXED), RELEASED.load(RELAXED), BLOBS_PASSED_OVER.load(RELAXED),
             CREATED[0].load(RELAXED), CREATED[1].load(RELAXED), SHORT[0].load(RELAXED), SHORT[1].load(RELAXED),
             FEEDS.load(RELAXED), double(vicious_gpu_host_private_resident()) / 1e9,
             WORKER_NS[0].load(RELAXED) / 1000000000, WORKER_NS[1].load(RELAXED) / 1000000000,
             TRANSLATION_NS[0].load(RELAXED) / 1000000000, TRANSLATION_NS[1].load(RELAXED) / 1000000000,
             COMPUTE_FIRST_TAKEN.load(RELAXED));
    }
}

// One walked off waiting row knapped.
void finished() {
    FINISHED.fetch_add(1, RELAXED);
    if (WAITING.fetch_sub(1, RELAXED) == 1) {
        say_drained();
        check_warm_over();
    }
}

// Waiting rows `p`, or drops it up trail of queued for paint stroke that grunts for. Waiting row sheds skin and
// digger claims happen under same knot.
void start(const std::shared_ptr<Pending>& p, uint8_t priority) {
    // Grunt for squints under knot (MakeQueue::push): digger about to letting go spell road it knapping
    // (Pending::make_host).
    if (priority != REQUESTED && p->queue_state.load(RELAXED) >= priority) return;
    if (!workers()) {
        if (p->queue_state.exchange(MAKING, RELAXED) == NOT_QUEUED) make_guarded(*p);
        return;
    }
    std::lock_guard g(QUEUE_LOCK);
    if (const auto added = QUEUE.push(p, priority)) {
        if (*added) atomic_raise(PEAK, WAITING.fetch_add(1, RELAXED) + 1);
        AVAILABLE.notify_one();
    }
}

// Each chant tongue turned by one digger. Tongue step's other tongue knapped one time and hoarded
// (Shader::translated): two digger knapping spell road with tongue step other tongue turning squats for it. So digger
// grabs head queued spell road, within ONCE_SCAN of front, empty paw of whose tongue steps other digger woke tongue
// turning with spell road it knapping this sun; front one if each one squinted at. Grunted for spell roads
// (`requested`) grabbed head.
constexpr size_t ONCE_SCAN = 256;
// Tongue steps each digger woke with spell road it knaps this sun (till it grabs one behind one), and how many those,
// under QUEUE_LOCK.
std::array<std::vector<std::pair<ShaderRef, size_t>>, 64> ONCE_BY;
size_t ONCE_MAKING = 0;

// Tongue step of `p` as other tongue hoarded: chant, and if so it four pack paw print variant (variant spell road's
// dot tongue step).
template <typename F>
void each_stage(const Pending& p, F&& f) {
    for (const auto& s : p.shaders) f(s, size_t(p.base && std::string_view(s->stage) == "pixel" ? 1 : 0));
}

bool stage_being_made(const Pending& p) {
    bool met = false;
    each_stage(p, [&](const ShaderRef& s, size_t form) { met |= s->begun[form] == Shader::BEING_MADE; });
    return met;
}

// Digger `worker` wakes tongue steps of `p` no digger woke before.
void once_begin(size_t worker, const Pending& p) {
    each_stage(p, [&](const ShaderRef& s, size_t form) {
        if (s->begun[form] != Shader::NOT_BEGUN) return;
        s->begun[form] = Shader::BEING_MADE;
        ONCE_BY[worker].emplace_back(s, form);
        ONCE_MAKING += 1;
    });
}

// Digger `worker` knapped spell road.
void once_done(size_t worker) {
    auto& mine = ONCE_BY[worker];
    for (const auto& [s, form] : mine) s->begun[form] = Shader::BEGUN;
    ONCE_MAKING -= mine.size();
    mine.clear();
}

// Queued counting magic spell roads trot to finger of their own, grabbed behind requested ones and up trail of queued
// picture magic ones, so slowest to knap (big beast's mammoth counting magic chants) dawn as each digger loose not as
// tail few of dawn or of Prepare. Just marching order sheds skin.

// Prepare that each spell road to trot thru one more sun (empty paw in notch of tail one, or wet born picture magic
// spirit tamer) knaps them largest chant head (big_first), so no mammoth one dawns tail and clutches up dusk. Each
// three digger grabs picture magic ones up trail of them. Each other dawn hoards trail's marching order. Howled out
// one time.
std::atomic<bool> BIG_FIRST_NOW{false};

// Spell roads mammoth long Prepare grabbed SLOW_MAKE or more to knap, bone key and blinks scratch, beside trails. One
// behind mammoth long one knaps them up trail of all others, slowest head: chant's bigness no howl out how mammoth
// long spirit tamer's compiler grabs over it. One not knapped this sun time hoards scratch.
constexpr const char* SLOW_FILE = "slow-pipelines.txt";
constexpr auto SLOW_MAKE = seconds(1);
std::mutex SLOW_LOCK;
std::vector<std::pair<uint64_t, std::string>> SLOW_MADE;

void slow_note(const Pending& p, Clock::duration took) {
    if (took < SLOW_MAKE || !BIG_FIRST_NOW.load(RELAXED)) return;
    std::lock_guard g(SLOW_LOCK);
    SLOW_MADE.emplace_back(ms_of(took), p.key());
}

std::unordered_map<std::string, uint64_t> slow_read() {
    std::unordered_map<std::string, uint64_t> out;
    const auto* dir = blobs_dir();
    if (!dir) return out;
    std::ifstream in(*dir / SLOW_FILE);
    std::string key;
    uint64_t ms = 0;
    while (in >> key >> ms) out.insert_or_assign(key, ms);
    return out;
}

// At dusk of mammoth long Prepare.
void slow_save() {
    std::vector<std::pair<uint64_t, std::string>> made;
    {
        std::lock_guard g(SLOW_LOCK);
        made = std::exchange(SLOW_MADE, {});
    }
    const auto* dir = blobs_dir();
    if (made.empty() || !dir) return;
    auto all = slow_read();
    uint64_t longest = 0;
    for (auto& [ms, key] : made) {
        longest = std::max(longest, ms);
        uint64_t& kept = all[std::move(key)];
        kept = std::max(kept, ms);   // (later haul of knapped one shorter)
    }
    std::ofstream out(*dir / SLOW_FILE, std::ios::trunc);
    for (const auto& [key, ms] : all) out << key << ' ' << ms << '\n';
    out.flush();
    logf(Level::Info, TARGET, "prepare: pipelines that took a second or more={} longest_ms={}, listed={}, made first next time{}",
         made.size(), longest, all.size(), out ? "" : " (their list could not be written)");
}

bool big_first_now() {
    static const bool now = [] {
        const bool long_one = PREPARE_ONLY.load(RELAXED) && (index_none() || prepare_for_new_driver());
        logf(Level::Info, TARGET,
             "prepare: pipelines with the largest programs are made first, a third of the workers kept for graphics "
             "ones every_pipeline_to_go_through={}",
             long_one);
        return long_one;
    }();
    return now;
}

// Hands `gathered` to diggers in big_first's marching order.
void queue_big_first(const std::vector<std::shared_ptr<Pending>>& gathered) {
    const auto began = Clock::now();
    std::vector<uint64_t> sizes;
    sizes.reserve(gathered.size());
    for (const auto& p : gathered) {
        uint64_t most = 0;
        for (const auto& s : p->shaders) most = std::max<uint64_t>(most, s->container.len());
        sizes.push_back(most);
    }
    auto order = big_first(sizes, [&](uint32_t i, auto&& f) {
        each_stage(*gathered[i], [&](const ShaderRef& s, size_t form) { f(uintptr_t(s.get()) | uintptr_t(form)); });
    });
    const uint64_t largest = order.empty() ? 0 : sizes[order.front()];
    size_t slow_n = 0;
    if (const auto slow = slow_read(); !slow.empty()) {
        std::vector<uint64_t> took(gathered.size());
        for (size_t i = 0; i < gathered.size(); i++) {
            const auto it = slow.find(gathered[i]->key());
            if (it == slow.end()) continue;
            took[i] = it->second;
            slow_n++;
        }
        std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return took[a] > took[b]; });
    }
    BIG_FIRST_NOW.store(true, RELAXED);
    for (const uint32_t i : order) queue(gathered[i]);
    logf(Level::Info, TARGET, "prepare: largest programs first pipelines={} largest_kb={} ahead_as_slow_last_time={} ms={}",
         order.size(), largest >> 10, slow_n, ms_of(Clock::now() - began));
}

// Likely spell roads (no more than sixteenth of Camp's RAM and 1 GiB): picture magic spell road no gallop smeared yet
// stays on bark store, and head paint stroke with it squats as it sniff home and tossed to spirit tamer (10 to 20
// blinks, in plant man no have). From haul before big beast on, diggers that empty paw else to knap haul likeliest of
// them (DrawnPrograms) and hoard them, from their mud balls, till these wander in to that many MB. They no counted
// among those knapped, so empty paw squats for them; paint stroke that grunts for for one meanwhile it knapped in one
// breath as before, or squats for digger that at it.
constexpr uint64_t LIKELY_RAM_LEFT = 3ull << 30;
constexpr uint64_t LIKELY_LOOK_EVERY = 64;
// Hauling also dusks when fire spirit less than this chew together of meat share loose, in hundredths: spirit tamers
// hoard spell road's code that rock too.
constexpr uint64_t LIKELY_CARD_FREE = 40;
std::deque<std::shared_ptr<Pending>> LIKELY;  // (under QUEUE_LOCK)
std::atomic<uint64_t> LIKELY_LOADED{0};
std::atomic<uint64_t> LIKELY_BYTES{0};
std::atomic<uint64_t> LIKELY_TAKEN{0};
std::atomic<uint64_t> LIKELY_AT_WORK{0};
Clock::time_point LIKELY_BEGAN;
uint64_t LIKELY_OF = 0;
uint64_t LIKELY_CARD_BEFORE = 0;
bool LIKELY_OVER = false;  // (under QUEUE_LOCK)

// Fire spirit's own cave this big body swings and meat share, 0 where no smell.
std::pair<uint64_t, uint64_t> card_used() {
    uint64_t v[8] = {};
    if (!vicious_gpu_video_memory_groups(v)) return {0, 0};
    return {v[1], v[0]};
}

// MB as pebbles; 0 out of cave haul before big beast.
uint64_t likely_most() {
    if (!LOAD_DRAWN.load(RELAXED)) return 0;
    static const uint64_t most = [] {
        const uint64_t mb = std::min<uint64_t>(1024, (ram_total() >> 20) / 16);
        logf(Level::Info, TARGET,
             "likely pipelines: those no run has drawn but like drawn ones are loaded from disk while the workers are "
             "idle most_mb={}",
             mb);
        return mb << 20;
    }();
    return most;
}

// Likeliest walked off on bark store, for diggers, rank by rank.
void likely_hand(std::array<std::vector<std::shared_ptr<Pending>>, DrawnPrograms::RANKS>&& ranks) {
    std::string counts;
    {
        std::lock_guard g(QUEUE_LOCK);
        LIKELY_BEGAN = Clock::now();
        LIKELY_CARD_BEFORE = card_used().first;
        for (const auto& rank : ranks) {
            counts += std::format("{}{}", counts.empty() ? "" : "/", rank.size());
            for (const auto& p : rank) LIKELY.push_back(p);
        }
        LIKELY_OF = LIKELY.size();
    }
    logf(Level::Info, TARGET,
         "likely pipelines: on disk and like drawn ones={} (variants of drawn / same programs / drawn pixel and geometry "
         "/ drawn pixel / drawn geometry / variants of those with drawn programs: {})",
         LIKELY_OF, counts);
    AVAILABLE.notify_all();
}

// Hauling over: why, and what it clutches (under QUEUE_LOCK, one time).
void likely_over(const char* why) {
    if (std::exchange(LIKELY_OVER, true)) return;
    logf(Level::Info, TARGET,
         "likely pipelines: loaded={} of={} mb={:.0f} s={:.1f} ended_by={} card_mb_before={} card_mb_now={}",
         LIKELY_LOADED.load(RELAXED), LIKELY_OF, double(LIKELY_BYTES.load(RELAXED)) / 1e6,
         std::chrono::duration<double>(Clock::now() - LIKELY_BEGAN).count(), why, LIKELY_CARD_BEFORE >> 20,
         card_used().first >> 20);
}

// With gallop's other spell road scratches: how many of them paint stroke grunted for for since, each squat that no.
void likely_say(std::string_view at) {
    code_room_say(at);
    if (LIKELY_LOADED.load(RELAXED) == 0) return;
    logf(Level::Info, TARGET, "likely pipelines: at={} loaded_ahead={} mb={:.0f} drawn_since_of_them={}", debug_str(at),
         LIKELY_LOADED.load(RELAXED), double(LIKELY_BYTES.load(RELAXED)) / 1e6, LIKELY_DRAWN.load(RELAXED));
}

// One behind one to haul, claimed; empty paw where room or finger swung up, or Holes pup long of cave (under
// QUEUE_LOCK).
std::shared_ptr<Pending> take_likely() {
    if (LIKELY.empty()) return nullptr;
    const char* why = nullptr;
    if (LIKELY_BYTES.load(RELAXED) >= likely_most()) why = "its room";
    if (!why && LIKELY_TAKEN.load(RELAXED) % LIKELY_LOOK_EVERY == 0) {
        const auto [used, budget] = card_used();
        if (ram_free() < LIKELY_RAM_LEFT) {
            why = "Windows' free memory";
        } else if (budget != 0 && used + budget * LIKELY_CARD_FREE / 100 > budget) {
            why = "the card's memory";
        }
    }
    while (!why && !LIKELY.empty()) {
        auto p = std::move(LIKELY.front());
        LIKELY.pop_front();
        if (p->queue_state.load(RELAXED) != NOT_QUEUED || p->made.get()) continue;
        p->queue_state.store(MAKING, RELAXED);
        p->wanted.store(true, RELAXED);  // (hoarded when knapped)
        p->ahead.store(true, RELAXED);
        LIKELY_TAKEN.fetch_add(1, RELAXED);
        LIKELY_AT_WORK.fetch_add(1, RELAXED);
        return p;
    }
    if (why) {
        LIKELY.clear();
        likely_over(why);
    }
    return nullptr;
}

// One grabbed by take_likely, on digger.
void load_likely(Pending& p) {
    make_guarded(p);
    LIKELY_BYTES.fetch_add(blobs_take_blob_bytes(), RELAXED);
    LIKELY_LOADED.fetch_add(1, RELAXED);
    if (LIKELY_AT_WORK.fetch_sub(1, RELAXED) != 1) return;
    std::lock_guard g(QUEUE_LOCK);
    if (LIKELY.empty() && LIKELY_AT_WORK.load(RELAXED) == 0) likely_over("the end of them");
}

// Front of counting magic finger that still queued (one grunted for for since, and maybe claimed, walked off); empty
// paw if that rock empty paw.
std::shared_ptr<Pending> take_compute(std::deque<std::shared_ptr<Pending>>& lane) {
    while (!lane.empty()) {
        auto q = std::move(lane.front());
        lane.pop_front();
        if (q->queue_state.load(RELAXED) == QUEUED) {
            COMPUTE_FIRST_TAKEN.fetch_add(1, RELAXED);
            return q;
        }
    }
    return nullptr;
}

// One behind spell road for digger `worker` (under QUEUE_LOCK); empty paw if that rock empty paw.
std::shared_ptr<Pending> take_next(size_t worker) {
    once_done(worker);
    std::shared_ptr<Pending> p;
    // Requested carving can claimed by big beast hunter (claim).
    while (!QUEUE.requested.empty()) {
        auto r = std::move(QUEUE.requested.front());
        QUEUE.requested.pop_front();
        if (r->queue_state.load(RELAXED) == REQUESTED) {
            p = std::move(r);
            break;
        }
    }
    const bool graphics_first = BIG_FIRST_NOW.load(RELAXED) && worker % 3 == 2;
    if (!p && !graphics_first) p = take_compute(QUEUE.compute_queued);
    if (!p && ONCE_MAKING != 0) {
        size_t looked = 0;
        for (auto it = QUEUE.queued.begin(); it != QUEUE.queued.end() && looked < ONCE_SCAN; ++it, ++looked) {
            if ((*it)->queue_state.load(RELAXED) != QUEUED || stage_being_made(**it)) continue;
            p = std::move(*it);
            QUEUE.queued.erase(it);
            break;
        }
    }
    // Queued carving can grunted for for since, and claimed.
    while (!p && !QUEUE.queued.empty()) {
        auto q = std::move(QUEUE.queued.front());
        QUEUE.queued.pop_front();
        if (q->queue_state.load(RELAXED) == QUEUED) p = std::move(q);
    }
    if (!p && graphics_first) p = take_compute(QUEUE.compute_queued);
    if (!p) return nullptr;
    p->queue_state.store(MAKING, RELAXED);
    once_begin(worker, *p);
    return p;
}

// Since when each digger dug out empty paw to grab, under QUEUE_LOCK; empty paw as it toil.
std::array<std::optional<Clock::time_point>, 64> OUT_OF_WORK;

// Gallop dusks (`make_end`): nobody grabs other spell road.
std::atomic<bool> ENDING{false};

// `likely`: it one to haul up trail (take_likely), not one of waiting row.
std::shared_ptr<Pending> next(size_t worker, bool& likely) {
    std::unique_lock g(QUEUE_LOCK);
    likely = false;
    auto& out_of_work = OUT_OF_WORK[worker % OUT_OF_WORK.size()];
    const auto taken = [&](std::shared_ptr<Pending> p) {
        p->worker.store(uint32_t(worker + 1), RELAXED);
        return p;
    };
    for (;;) {
        const bool ending = ENDING.load(RELAXED);
        if (auto p = ending ? nullptr : take_next(worker)) {
            out_of_work.reset();
            return taken(std::move(p));
        }
        if (auto p = ending ? nullptr : take_likely()) {
            likely = true;
            return taken(std::move(p));
        }
        if (!out_of_work) out_of_work = Clock::now();
        AVAILABLE.wait(g);
    }
}

// How mammoth long diggers empty paw to grab before tail spell road knapped: head of them, and all in one pack
// (blinks). What mammoth one woken tail price in meats.
std::pair<uint64_t, uint64_t> out_of_work_at_the_end() {
    std::lock_guard g(QUEUE_LOCK);
    Clock::time_point end{};
    for (const auto& since : OUT_OF_WORK) {
        if (since) end = std::max(end, *since);
    }
    uint64_t first = 0, together = 0;
    for (const auto& since : OUT_OF_WORK) {
        if (!since) continue;
        const uint64_t ms = ms_of(end - *since);
        first = std::max(first, ms);
        together += ms;
    }
    return {first, together};
}

// Diggers past head two squat before grabbing spell road as this big body clutches more of Camp's RAM than chew
// together: Camp's RAM less RAM_LEFT for Holes and rest (no less than half hide of it), by big body's toiling lay
// (own cave and spirit tamer's chanted up spells it ground drawn). Later diggers freeze head, band by band, and each
// trots on one more sun one time big body RAM_RESUME under mark; head two trot on. Chew together RAM PC, not what
// Holes howls out loose at moment. Howled out one time when one head squats.
constexpr uint64_t RAM_LEFT = 4ull << 30;
constexpr uint64_t RAM_RESUME = 1ull << 30;

// Camp's RAM, one time.
uint64_t ram_total() {
    static const uint64_t total = [] {
        MEMORYSTATUSEX m{};
        m.dwLength = sizeof(m);
        return core::memory_status(&m) ? uint64_t(m.ullTotalPhys) : 0;
    }();
    return total;
}

// What of Camp's RAM this big body clutch: Camp's RAM less RAM_LEFT, no less than half hide of it.
uint64_t ram_share() {
    const uint64_t total = ram_total();
    return std::max(total > RAM_LEFT ? total - RAM_LEFT : 0, total / 2);
}

// This big body's toiling lay, if Holes echos.
std::optional<uint64_t> ram_held() {
    PROCESS_MEMORY_COUNTERS c{};
    c.cb = sizeof(c);
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &c, c.cb)) return std::nullopt;
    return uint64_t(c.WorkingSetSize);
}

// Holes's loose stamp in and loose physical cave, if it echos.
struct MemoryFree {
    uint64_t commit = 0;
    uint64_t physical = 0;
};
std::optional<MemoryFree> memory_free() {
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof(m);
    if (!core::memory_status(&m)) return std::nullopt;
    return MemoryFree{uint64_t(m.ullAvailPageFile), uint64_t(m.ullAvailPhys)};
}

// Holes's loose physical cave; all that rock where it no echo.
uint64_t ram_free() { return memory_free().value_or(MemoryFree{UINT64_MAX, UINT64_MAX}).physical; }

// Digger's mark: diggers 2-5 freeze at full belly chew together, 6-11 at 1 GB under it, 12 and on at 2 GB under it.
uint64_t band_mark(size_t worker) {
    const uint64_t share = ram_share();
    const uint64_t under = worker < 6 ? 0 : worker < 12 ? (1ull << 30) : (2ull << 30);
    return share > under ? share - under : 0;
}

bool ram_past(uint64_t mark) {
    const auto held = ram_held();
    if (!held || *held <= mark) return false;
    static std::atomic<bool> said{false};
    if (!said.exchange(true, RELAXED))
        logf(Level::Warn, TARGET,
             "host pipeline workers: this process holds {} MB of the PC's RAM, past its share of {} MB; the later "
             "workers wait band by band",
             *held >> 20, ram_share() >> 20);
    return true;
}

// Diggers past head two also squat as stamp in Holes can still toss, to this big body and each other, pup long: with
// empty paw walked off dug hole fails, in spirit tamer's compiler as anywhere. It what loose this sun and what leaf
// bark scrolls can still grow by (commitroom.h). Later diggers freeze head this rock too, and trot on one time
// COMMIT_RESUME more that rock.
constexpr uint64_t COMMIT_RESUME = 1ull << 30;

// What leaf bark scrolls can still grow by, squinted up one more sun each 2 s.
uint64_t page_file_growth_now() {
    static std::mutex lock;
    static std::optional<Clock::time_point> at;
    static uint64_t growth = 0;
    std::lock_guard g(lock);
    if (at && Clock::now() - *at < std::chrono::seconds(2)) return growth;
    at = Clock::now();
    std::vector<std::wstring> lines;
    std::vector<wchar_t> text(4096);
    DWORD bytes = DWORD(text.size() * sizeof(wchar_t)) - 4;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management",
                     L"PagingFiles", RRF_RT_REG_MULTI_SZ | RRF_RT_REG_SZ, nullptr, text.data(),
                     &bytes) == ERROR_SUCCESS)  // (some Camps clutch it as one plain bead string)
        for (const wchar_t* s = text.data(); *s; s += wcslen(s) + 1) lines.emplace_back(s);
    std::vector<PageFileNow> files;
    K32EnumPageFilesW(
        [](void* to, ENUM_PAGE_FILE_INFORMATION* info, const wchar_t* name) -> BOOL {
            // \Device\... or C:\...: letter before head colon.
            const wchar_t* colon = wcschr(name, L':');
            if (!colon || colon == name) return TRUE;
            PageFileNow f;
            f.drive = wchar_t(towupper(colon[-1]));
            SYSTEM_INFO system{};
            GetSystemInfo(&system);
            f.bytes = uint64_t(info->TotalSize) * system.dwPageSize;
            const wchar_t root[] = {f.drive, L':', L'\\', 0};
            ULARGE_INTEGER free{}, whole{};
            if (!GetDiskFreeSpaceExW(root, &free, &whole, nullptr)) return TRUE;
            f.drive_free = free.QuadPart;
            f.drive_bytes = whole.QuadPart;
            static_cast<std::vector<PageFileNow>*>(to)->push_back(f);
            return TRUE;
        },
        &files);
    growth = page_file_growth(page_file_rules(lines), files, ram_total());
    return growth;
}

// What digger walks off loose: 2 GB for diggers 2-5, 4 GB for 6-11, 6 GB for 12 and on.
uint64_t commit_wanted(size_t worker) { return (worker < 6 ? 2ull : worker < 12 ? 4ull : 6ull) << 30; }

bool commit_short(uint64_t wanted) {
    const auto now = memory_free();
    if (!now || now->commit >= wanted) return false;
    const uint64_t growth = page_file_growth_now();
    if (now->commit + growth >= wanted) return false;
    static std::atomic<bool> said{false};
    if (!said.exchange(true, RELAXED))
        logf(Level::Warn, TARGET,
             "host pipeline workers: Windows has {} MB of commit left and its page files room to grow by {} MB; the "
             "later workers wait band by band",
             now->commit >> 20, growth >> 20);
    return true;
}

void wait_for_commit(size_t worker) {
    if (worker < 2) return;
    const bool by_ram = ram_total() != 0;
    const uint64_t mark = band_mark(worker), wanted = commit_wanted(worker);
    if (!(by_ram && ram_past(mark)) && !commit_short(wanted)) return;
    // Tail spell road knapped: no other digger dances over chants it tongue turned as this one squats.
    {
        std::lock_guard g(QUEUE_LOCK);
        once_done(worker);
    }
    const uint64_t resume = mark > RAM_RESUME ? mark - RAM_RESUME : 0;
    while ((by_ram && ram_past(resume)) || commit_short(wanted + COMMIT_RESUME)) Sleep(100);
}

// How many diggers knap spell roads: each logical processor up to 32. Digger busy for full belly of chant up (spirit
// tamer's compiler gallops on shouting at
// thread). `vicious prepare` and the start's makes (make_load_drawn) run while
// Empty paw else of big beast. In play diggers mostly squat, and as they gallop down hill upright stick priority they
// grab just processors big beast's own hunters walk off loose. Cave watchman's bands freeze later diggers head when
// cave snatches pup long.
size_t worker_count() {
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const size_t logical = info.dwNumberOfProcessors == 0 ? 4 : size_t(info.dwNumberOfProcessors);
    size_t workers_n = std::clamp<size_t>(logical, 2, MOST_WORKERS);
    // (AMD's compiler grabs far more cave chant up, and stumbles under many in one breath: 8 that rock)
    if (vicious_translator_host_vendor() == 0x1002) workers_n = std::min<size_t>(workers_n, 8);
    logf(Level::Info, TARGET, "host pipeline workers: started workers={} prepare={}", workers_n, prepare_only());
    return workers_n;
}

// Dawns diggers (worker_count) on head swing.
bool workers() {
    static const bool running = [] {
        bool any = false;
        const size_t n = worker_count();
        logf(Level::Info, TARGET,
             "host pipeline workers: past the first two, they wait while this process holds more than {} MB of the "
             "PC's {} MB of RAM or Windows is short of commit, the later ones first commit_free_mb={} "
             "page_files_can_grow_mb={}",
             ram_share() >> 20, ram_total() >> 20, memory_free().value_or(MemoryFree{}).commit >> 20,
             page_file_growth_now() >> 20);
        bulk_pool("pipeline makers", n);
        for (size_t i = 0; i < n; i++) {
            std::string error;
            const bool spawned = spawn_fn(
                std::format("vicious-pipelines-{}", i),
                [i] {
                    // Down hill big-beast own hunters (hauling, bone noting).
                    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                    full_speed_thread();
                    {
                        std::lock_guard g(MAKERS[i].lock);
                        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &MAKERS[i].thread,
                                        THREAD_SET_INFORMATION | THREAD_QUERY_INFORMATION, FALSE, 0);
                    }
                    bulk_thread("pipeline makers");
                    for (;;) {
                        const auto asked = Clock::now();
                        // Before spell road grabbed: squatting digger clutches empty paw.
                        wait_for_commit(i);
                        bool likely = false;
                        const auto p = next(i, likely);
                        bulk_thread("pipeline makers");
                        if (likely) {
                            load_likely(*p);
                            made_by(i, *p);
                            continue;
                        }
                        const auto began = Clock::now();
                        BUSY.fetch_add(1, RELAXED);
                        make_guarded(*p);
                        made_by(i, *p);
                        const auto took = Clock::now() - began;
                        BUSY.fetch_sub(1, RELAXED);
                        WORKER_NS[0].fetch_add(ns_of(began - asked), RELAXED);
                        WORKER_NS[1].fetch_add(ns_of(took), RELAXED);
                        slow_note(*p, took);
                        finished();
                    }
                },
                &error);
            if (!spawned) {
                logf(Level::Warn, TARGET, "host pipeline workers: one not started error={}", error);
            } else {
                WORKERS.fetch_add(1, RELAXED);
                any = true;
            }
        }
        return any;
    }();
    return running;
}

}  // Namespace

// ---- the queue ----

std::shared_ptr<Pending> MakeQueue::pop_urgent() {
    auto take = [](std::deque<std::shared_ptr<Pending>>& from) -> std::shared_ptr<Pending> {
        while (!from.empty()) {
            auto p = std::move(from.front());
            from.pop_front();
            if (p->queue_state.load(RELAXED) == REQUESTED) return p;
        }
        return nullptr;
    };
    auto p = take(urgent);
    if (!p) p = take(requested);
    if (!p) return nullptr;
    p->queue_state.store(MAKING, RELAXED);
    return p;
}

std::optional<bool> MakeQueue::push(const std::shared_ptr<Pending>& p, uint8_t priority) {
    const uint8_t prev = p->queue_state.load(RELAXED);
    if (prev >= priority) return std::nullopt;
    p->queue_state.store(priority, RELAXED);
    if (priority == REQUESTED) {
        requested.push_back(p);
    } else if (p->computes()) {
        compute_queued.push_back(p);
    } else {
        queued.push_back(p);
    }
    return prev == NOT_QUEUED;
}

// ---- creations, urgent hand-overs, the warm and prepare ----

// At big beast's creation of spell road: one with bone key, queued for diggers. Head creation dawns listed ones
// (listed), if no they queued before big beast woken (make_load_drawn).
std::shared_ptr<Pending> make_created(std::shared_ptr<Pending> fresh) {
    static std::once_flag listed_once;
    std::call_once(listed_once, [] {
        if (!LISTED_QUEUED.load(RELAXED)) listed();
    });
    CREATED[fresh->computes() ? 1 : 0].fetch_add(1, RELAXED);
    auto [p, is_new] = make_shared_new(std::move(fresh));
    first_created(*p, is_new);
    // Creation in play trots to urgent hunters in one breath and hoarded when knapped (first.cpp).
    bool urgent = false;
    if (pipeline_in_play() && !p->made.get() && !p->shaders.empty()) {
        p->wanted.store(true, RELAXED);
        urgent = make_start_urgent(p, true);
        if (!urgent) p->wanted.store(false, RELAXED);
    }
    // No moon smeared and on bark store (left_on_disk): knapped when paint stroke grunts for.
    if (!urgent && !leave_on_disk(*p)) queue(p);
    return p;
}

// Hands `p` to urgent hunters (first.cpp): up trail of all bones, where ordinary makers no squint
// (MakeQueue::pop_urgent). If so they it, or it knapped or knapped; no if they not woken.
bool make_start_urgent(const std::shared_ptr<Pending>& p, bool at_creation) {
    if (!workers() || !first_urgent_threads()) return false;
    std::lock_guard g(QUEUE_LOCK);
    const uint8_t prev = p->queue_state.load(RELAXED);
    if (prev == MAKING || p->made.get()) return true;
    if (prev == NOT_QUEUED) atomic_raise(PEAK, WAITING.fetch_add(1, RELAXED) + 1);
    p->queue_state.store(REQUESTED, RELAXED);
    first_handed(*p, at_creation);
    QUEUE.urgent.push_back(p);
    URGENT.notify_one();
    return true;
}

// One behind spell road for urgent hunter (MakeQueue::pop_urgent).
std::shared_ptr<Pending> make_next_urgent() {
    std::unique_lock g(QUEUE_LOCK);
    for (;;) {
        if (!ENDING.load(RELAXED))
            if (auto p = QUEUE.pop_urgent()) return p;
        URGENT.wait(g);
    }
}

// Gallop dusks: hunter lain down in belly spirit tamer's compiler can walk off spirit tamer's own winter store of
// spells damaged for one behind dawns, so spell roads knapped finished head, `most_ms` no more than, and no other
// woken.
void make_end(uint32_t most_ms) {
    ENDING.store(true, RELAXED);
    const auto from = Clock::now();
    const uint64_t at_first = make_making_now();
    while (make_making_now() != 0 && Clock::now() - from < std::chrono::milliseconds(most_ms)) Sleep(5);
    if (at_first != 0)
        logf(Level::Info, TARGET, "the run ends: {} pipelines were being made, {} are left after {} ms", at_first,
             make_making_now(),
             std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - from).count());
}

namespace {

// (Horn blown by who lit fire: finish skin in hand, take no new one, hang what is done, go. No song after.)
[[noreturn]] void end_asked(uint64_t made) {
    constexpr uint32_t MOST_MS = 3'000;
    constexpr UINT ENDED = 12;
    logf(Level::Info, TARGET, "prepare: asked to end; {} pipelines are gone through, {} still waited", made,
         WAITING.load(RELAXED));
    make_end(MOST_MS);
    slow_save();
    core::log_flush();
    blobs_end();
    core::log_flush();
    TerminateProcess(GetCurrentProcess(), ENDED);
    for (;;) Sleep(INFINITE);
}

}  // Namespace

void make_caught(Pending& p) { make_guarded(p); }

void make_finished() { finished(); }

// Shouted at on big beast's hunter where big beast itself squats for all spell road chores, at dusk of routine that
// moults paint moons (frame_render_phases_create), whose constructors knap two batch, some 23,500 spell roads. This
// rock creation brings home in one breath, and so this: big beast no moon clutched for spell roads knapped. Batch
// knapped by
// `vicious prepare` when the list named it; what is still queued is made
// Beside play, and paint stroke that hungers for one squats for it.
void make_render_phases_built() {
    logf(Level::Info, TARGET,
         "pipelines: the title's render phases are built; the title is not held for pipelines being made "
         "still_queued={}",
         WAITING.load(RELAXED));
    // Play wakes this rock.
    first_phases_built();
}

// (Hunter calls for end.)
static bool horn_heard(HANDLE horn) { return horn && WaitForSingleObject(horn, 0) == WAIT_OBJECT_0; }

// `vicious prepare`: each spell road trail of big beast's creations call sounds
// (with its quad mask variants), made by the same workers a run uses
// (queue_listed): each spell tongue turned into spell winter store, each spell road knapped and mud ball scratched
// (picture magic one whose mud ball on bark store old news passed over). `progress(made, of)` shouted at about four
// sun times two as they knapped. Brings home when waiting row hollow.
Prepared make_prepare(const std::function<void(uint64_t, uint64_t)>& progress) {
    if (!LOAD_DRAWN.load(RELAXED) && !PREPARE_ONLY.exchange(true, RELAXED))
        logf(Level::Info, TARGET,
             "prepare: nothing made is kept past its blob (compute pipelines and those kept for draws too), and blobs "
             "wait for their writers past 1 GB queued");
    // Head dawn, wet born picture magic spirit tamer or wet born tongue turner: most of spell roads knapped one more
    // sun. Howled out on Prepare's own throw out, that launchers point at beside tally.
    std::string note = long_build_note();
    if (note.empty() && blobs_going_through_all()) note = "the driver had lost some shaders, so all of them are gone through once";
    if (!note.empty()) {
        std::printf("Prepare: note: %s\n", note.c_str());
        std::fflush(stdout);
        logf(Level::Info, TARGET, "prepare: a long build this time: {}", note);
    }
    const bool sweep = sweep_wanted();
    const auto began = Clock::now();
    const uint64_t from = FINISHED.load(RELAXED);
    const uint64_t not_made_from = NOT_MADE.load(RELAXED), no_variant_from = NO_VARIANT.load(RELAXED);
    const size_t listed_n = queue_listed();
    std::optional<std::pair<uint64_t, uint64_t>> shown;
    uint64_t memory_said = 0;
    // Squints in row that dug out empty paw finished (counted, not timed: PC asleep no tally). Behind five minutes
    // makers all in belly spirit tamer's compiler and no wander in home.
    constexpr uint32_t LOOK_MS = 250, STILL_LOOKS = 5 * 60 * 1000 / LOOK_MS;
    uint32_t still = 0;
    uint64_t finished_then = from;
    // (Horn hangs this rock, own tally on it.)
    const HANDLE horn =
        CreateEventW(nullptr, TRUE, FALSE, (L"Local\\vicious-loading-end-" + std::to_wstring(GetCurrentProcessId())).c_str());
    for (;;) {
        const uint64_t waiting = WAITING.load(RELAXED);
        const uint64_t finished_n = FINISHED.load(RELAXED);
        const uint64_t made = finished_n > from ? finished_n - from : 0;
        if (horn && WaitForSingleObject(horn, 0) == WAIT_OBJECT_0) end_asked(made);
        if (shown != std::pair<uint64_t, uint64_t>{made, waiting}) {
            shown = std::pair<uint64_t, uint64_t>{made, waiting};
            progress(made, made + waiting);
        }
        // Each 10,000 knapped, where cave: this big body's own and toiling lay (rest of it chewed together or ground
        // drawn: spirit tamer's), and Holes's loose cave.
        if (made / 10'000 != memory_said) {
            memory_said = made / 10'000;
            PROCESS_MEMORY_COUNTERS_EX pm{};
            pm.cb = sizeof pm;
            const auto free = memory_free();
            if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pm), sizeof pm))
                logf(Level::Info, TARGET,
                     "prepare: memory at {} of {} made: own {} MB, working set {} MB, Windows free {} MB, busy "
                     "workers {}",
                     made, made + waiting, uint64_t(pm.PrivateUsage) >> 20, uint64_t(pm.WorkingSetSize) >> 20,
                     free ? free->physical >> 20 : 0, BUSY.load(RELAXED));
        }
        still = finished_n == finished_then ? still + 1 : 0;
        finished_then = finished_n;
        size_t given_up = 0;
        if (waiting != 0 && still >= STILL_LOOKS && BUSY.load(RELAXED) != 0) {
            given_up = compile_give_up();
            logf(Level::Error, TARGET,
                 "prepare: nothing was finished in {} minutes; {} pipelines still waiting are left, {} of them inside the "
                 "driver's compiler",
                 STILL_LOOKS * LOOK_MS / 60'000, waiting, given_up);
        }
        if (waiting == 0 || given_up != 0) {
            const auto [first_ms, together_ms] = out_of_work_at_the_end();
            logf(Level::Info, TARGET,
                 "prepare: the pipelines are made s={:.1f} out of work before the last was made: the first worker "
                 "{} ms, all of them together {} ms",
                 std::chrono::duration<double>(Clock::now() - began).count(), first_ms, together_ms);
            slow_save();
            index_write();
            // (Tossed up on some: hunt no over. No "all done" mark on wall, empty paw thrown out.)
            if (waiting == 0) {
                sweep_end(sweep);
                blobs_doubt_over();
                // (Something was knapped this night: spirit's night workers finish theirs too, else it goes with this fire.)
                if (prepare_only() && !horn_heard(horn) && core::step_on("B2") && (blobs_drain(), blobs_written() != 0 || blobs_going_through_all() || prepare_for_new_driver())) {
                    vicious_gpu_host_background_finish([](void* h) -> int32_t { return horn_heard(h); }, horn);
                }
            }
            if (horn) CloseHandle(horn);
            return {listed_n, made, NOT_MADE.load(RELAXED) - not_made_from + (waiting == 0 ? 0 : waiting),
                    NO_VARIANT.load(RELAXED) - no_variant_from};
        }
        if (!horn || WaitForSingleObject(horn, LOOK_MS) == WAIT_FAILED) Sleep(LOOK_MS);
    }
}

bool prepare_only() { return PREPARE_ONLY.load(RELAXED); }

// Before big beast dawns: counting magic spell roads and picture magic spell roads earlier gallops smeared, knapped
// from their mud balls and hoarded (LOAD_DRAWN); each other listed picture magic spell road whose mud ball on bark
// store no even queued (left_on_disk). Hoarding all of them clutched about 8 GB of RAM for 102,650 (spirit tamer's
// twin of each), of that gallops smeared about 4,200. `progress(made, of)` as make_prepare.
Prepared make_load_drawn(const std::function<void(uint64_t, uint64_t)>& progress) {
    LOAD_DRAWN.store(true, RELAXED);
    logf(Level::Info, TARGET,
         "load drawn: before the title, compute pipelines and the graphics pipelines earlier runs drew are made from "
         "their blobs and kept; the others stay on disk until a draw asks listed_drawn={}",
         keep_drawn_listed());
    return make_prepare(progress);
}

// ---- keep: the graphics pipelines draws asked for ----
//
// Picture magic spell road knapped with empty paw grunting for for it released (Pending::make_host), and head paint
// stroke with it knaps it one more sun from mud ball. Bone keys of those paint strokes grunted for for hoarded in
// smeared-pipelines.txt beside trails of creations (scratched with them by mud ball carver, and at dusk): one behind
// dawn knaps these from their mud balls before big beast (make_load_drawn) and hoards them. Trail grows by what each
// gallop's paint strokes grunt for for, up to KEEP_MAX spell roads (about 3.3 GB of mud balls at 165 KB each).

namespace {

constexpr const char* KEEP_FILE = "drawn-pipelines.txt";
constexpr size_t KEEP_MAX = 20000;

bool is_key(std::string_view k) {
    return k.size() == 32 && std::all_of(k.begin(), k.end(), [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
           });
}

// Trail of earlier gallops, sniff one time.
const std::unordered_set<std::string>& keep_listed() {
    static const std::unordered_set<std::string> listed = [] {
        std::unordered_set<std::string> out;
        const auto dir = blobs_dir();
        if (!dir) return out;
        std::vector<uint8_t> bytes;
        if (!read_file(*dir / KEEP_FILE, bytes, nullptr)) return out;
        const std::string_view all(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        size_t at = 0;
        while (at < all.size()) {
            size_t end = all.find('\n', at);
            if (end == std::string_view::npos) end = all.size();
            const std::string_view line = trim(all.substr(at, end - at));
            if (is_key(line)) out.emplace(line);
            at = end + 1;
        }
        return out;
    }();
    return listed;
}

// Bone keys of spell roads that stand for ones on trail (offset_apart).
std::mutex KEEP_TOO_LOCK;
std::unordered_set<std::string> KEEP_TOO;
std::atomic<uint64_t> KEEP_TOO_N{0};

// Bone keys head grunted for for by paint strokes in this gallop that trail lacks.
std::mutex KEEP_NEW_LOCK;
std::vector<std::string> KEEP_NEW;
std::unordered_set<std::string> KEEP_NEW_SET;

// How many wet born at tail save.
std::atomic<uint64_t> KEEP_SAVED{0};

// Spell roads hoarded for trail before paint stroke grunted for, and their mud balls's pebbles.
std::atomic<uint64_t> KEEP_KEPT{0};
std::atomic<uint64_t> KEEP_KEPT_BYTES{0};

}  // Namespace

bool keep_on_list(const std::string& key) {
    if (keep_listed().contains(key)) return true;
    if (KEEP_TOO_N.load(RELAXED) == 0) return false;
    std::lock_guard g(KEEP_TOO_LOCK);
    return KEEP_TOO.contains(key);
}

void keep_too(const std::string& key) {
    std::lock_guard g(KEEP_TOO_LOCK);
    if (KEEP_TOO.insert(key).second) KEEP_TOO_N.fetch_add(1, RELAXED);
}

size_t keep_drawn_listed() { return keep_listed().size(); }

void keep_first_draw(const std::string& key) {
    if (keep_on_list(key)) return;
    std::lock_guard g(KEEP_NEW_LOCK);
    if (KEEP_NEW_SET.insert(key).second) KEEP_NEW.push_back(key);
}

bool keep_unsaved() {
    std::lock_guard g(KEEP_NEW_LOCK);
    return uint64_t(KEEP_NEW.size()) != KEEP_SAVED.load(RELAXED);
}

// Scratches trail (earlier gallops's and this gallop's, up to KEEP_MAX) if this gallop heaped on to it: to temporary
// call sound, renamed over it. Mud ball carver's hunter, at saves of creations' trail, and dusk.
void keep_save() {
    const auto dir = blobs_dir();
    if (!dir) return;
    static std::mutex one;  // (dusk no squat for save that gallops)
    std::lock_guard held(one);
    std::vector<std::string> fresh;
    {
        std::lock_guard g(KEEP_NEW_LOCK);
        if (uint64_t(KEEP_NEW.size()) == KEEP_SAVED.load(RELAXED)) return;
        fresh = KEEP_NEW;
    }
    std::vector<std::string> keys(keep_listed().begin(), keep_listed().end());
    std::sort(keys.begin(), keys.end());
    keys.insert(keys.end(), fresh.begin(), fresh.end());
    if (keys.size() > KEEP_MAX) keys.resize(KEEP_MAX);
    std::string text;
    for (const auto& key : keys) {
        text += key;
        text += '\n';
    }
    const auto path = *dir / KEEP_FILE;
    auto tmp = path;
    tmp.replace_extension("tmp");
    std::string error;
    if (write_file(tmp, {std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(text.data()), text.size())}, error) &&
        rename_file(tmp, path, error)) {
        KEEP_SAVED.store(fresh.size(), RELAXED);
        logf(Level::Debug, KEEP_TARGET, "drawn pipelines: the list is written listed={} new_this_run={}", keys.size(),
             fresh.size());
    } else {
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        logf(Level::Warn, KEEP_TARGET, "drawn pipelines: the list is not written error={}", error);
    }
}

void keep_kept(uint64_t bytes) {
    KEEP_KEPT.fetch_add(1, RELAXED);
    KEEP_KEPT_BYTES.fetch_add(bytes, RELAXED);
}

void keep_say(std::string_view at) {
    likely_say(at);
    size_t fresh;
    {
        std::lock_guard g(KEEP_NEW_LOCK);
        fresh = KEEP_NEW.size();
    }
    logf(Level::Info, KEEP_TARGET,
         "drawn pipelines: at={} listed_from_earlier_runs={} new_drawn_this_run={} kept_before_a_draw={} kept_blob_mb={:.1f}",
         debug_str(at), keep_listed().size(), fresh, KEEP_KEPT.load(RELAXED), double(KEEP_KEPT_BYTES.load(RELAXED)) / 1e6);
    if (const uint64_t n = FIRST_USES.load(RELAXED); n != 0)
        logf(Level::Info, TARGET, "pipelines: first uses on a list of their own at={}: {} in {:.1f} ms, the longest {:.1f} ms",
             debug_str(at), n, double(FIRST_USE_US.load(RELAXED)) / 1000, double(FIRST_USE_LONGEST_US.load(RELAXED)) / 1000);
}

// ---- bulk: the layer's bulk workers kept off a hybrid host's fast cores ----
//
// Spell road makers and mud ball carvers, one time spell roads of dawn knapped (BULK_WARM_OVER). same rule as
// hle/placement.cpp, that ties storage diggers: deer quick cores those of highest efficiency class, snail ones all
// others within big body's processors; big tribe whose cores all of one class ties empty paw.

std::atomic<bool> BULK_WARM_OVER{false};

namespace {

// Snail cores of hybrid big tribe within big body's processors, or empty paw (not hybrid, more than one pack, or
// empty paw walked off).
std::optional<size_t> slow_cores() {
    static const std::optional<size_t> slow = []() -> std::optional<size_t> {
        DWORD_PTR allowed = 0, system = 0;
        if (GetProcessAffinityMask(GetCurrentProcess(), &allowed, &system) == 0) return std::nullopt;
        DWORD len = 0;
        GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &len);
        if (len == 0) return std::nullopt;
        std::vector<uint64_t> words((len + 7) / 8);
        if (GetLogicalProcessorInformationEx(RelationProcessorCore,
                                             reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(words.data()),
                                             &len) == 0) {
            return std::nullopt;
        }
        const auto* bytes = reinterpret_cast<const uint8_t*>(words.data());
        auto word = [&](size_t at, size_t n) {
            uint64_t v = 0;
            for (size_t i = n; i-- > 0;) v = v << 8 | bytes[at + i];
            return v;
        };
        // Each core's carving: relationship and bigness, feathers at 8, efficiency class at 9, pack tally at 30,
        // pack's paw print at 32 and tally at 40.
        std::vector<std::pair<uint8_t, uint64_t>> cores;
        size_t at = 0;
        while (at + 8 <= len) {
            const size_t size = size_t(word(at + 4, 4));
            if (size < 48 || at + size > len) return std::nullopt;
            if (int32_t(word(at, 4)) == int32_t(RelationProcessorCore)) {
                if (word(at + 30, 2) != 1 || word(at + 40, 2) != 0) return std::nullopt;
                cores.push_back({bytes[at + 9], word(at + 32, 8)});
            }
            at += size;
        }
        if (cores.empty()) return std::nullopt;
        uint8_t fastest = 0;
        for (const auto& c : cores) fastest = std::max(fastest, c.first);
        if (std::all_of(cores.begin(), cores.end(), [&](const auto& c) { return c.first == fastest; })) return std::nullopt;
        uint64_t slow_mask = 0;
        for (const auto& c : cores) {
            if (c.first != fastest) slow_mask |= c.second;
        }
        slow_mask &= uint64_t(allowed);
        if (slow_mask != 0 && slow_mask != uint64_t(allowed)) return size_t(slow_mask);
        return std::nullopt;
    }();
    return slow;
}

}  // Namespace

void bulk_pool(const char* pool, size_t threads) {
    if (const auto mask = slow_cores())
        logf(Level::Info, BULK_TARGET,
             "bulk cores: this pool's workers are bound to the slow cores after the start pool={} threads={} mask={:#x}",
             debug_str(pool), threads, *mask);
    else
        logf(Level::Info, BULK_TARGET,
             "bulk cores: the host has no slow cores apart from its fast ones (not hybrid); nothing is bound pool={} "
             "threads={}",
             debug_str(pool), threads);
}

// Hoards shouting at hunter out of Holes's power saving mode for hunters, that tosses hunters down hill upright stick
// priority snail processor at low sun stick. For hunters that knap spell roads and those that scratch them to bark
// store. Howled out one time.
void full_speed_thread() {
    THREAD_POWER_THROTTLING_STATE keep{};
    keep.Version = THREAD_POWER_THROTTLING_CURRENT_VERSION;
    keep.ControlMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED;
    keep.StateMask = 0;
    const BOOL kept = SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &keep, sizeof keep);
    static std::atomic<bool> said{false};
    if (!said.exchange(true, RELAXED))
        logf(Level::Info, TARGET,
             "pipeline threads: kept out of Windows' power saving mode for threads windows_agreed={}",
             kept != FALSE);
}

void bulk_thread(const char* pool) {
    thread_local bool done = false;
    if (done) return;
    const auto mask = slow_cores();
    if (!mask) {
        done = true;
        return;
    }
    if (!BULK_WARM_OVER.load(RELAXED)) return;
    done = true;
    static std::atomic<uint64_t> bound{0};
    static std::atomic<uint64_t> refused{0};
    const DWORD_PTR before = SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR(*mask));
    if (before == 0) {
        const DWORD code = GetLastError();
        if (refused.fetch_add(1, RELAXED) == 0) {
            logf(Level::Warn, BULK_TARGET,
                 "bulk cores: the host refused to bind a worker; it runs on all of the process's processors pool={} error={}",
                 debug_str(pool), os_error_text(code));
        }
        return;
    }
    const uint64_t n = bound.fetch_add(1, RELAXED) + 1;
    static std::mutex said_lock;
    static std::vector<std::string> said;
    std::lock_guard g(said_lock);
    if (std::find(said.begin(), said.end(), pool) == said.end()) {
        said.emplace_back(pool);
        logf(Level::Info, BULK_TARGET,
             "bulk cores: a worker of this pool is bound to the slow cores (the first of the pool) pool={} before={:#x} "
             "now={:#x} bulk_threads_bound_so_far={}",
             debug_str(pool), size_t(before), *mask, n);
    }
}

}  // Namespace vicious::gpu::pipeline
