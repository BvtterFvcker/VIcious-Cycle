// Host pipelines are made by workers, from the start on: every pipeline
// the list of an earlier run names (listed, created.cpp) and every one the
// title creates is queued at once. `vicious prepare` (make_prepare) makes
// the listed ones before the game starts, and the title is never held for
// them in the game. Translating a shader and the host driver's compile take
// from milliseconds to seconds each, and the title draws with any of its
// 84,000 pipelines with no word before: made at the first draw, each held
// the title's thread for its making (one run: 1,050 first uses in 19
// minutes of driving, 809 made by title threads).
//
// A draw or dispatch whose pipeline is still not made (a first run has no
// list, and the title creates its second batch 23 s before its world)
// asks for it ahead of the queue and waits (make_ready).
//
// A graphics pipeline made before any draw asked for it is released as
// soon as it is made (Pending::make_host): what its making leaves is its
// cached blob on disk (blobs.cpp), compiled if the host had none or refused
// the one it had, and the first draw with it makes it again from that blob,
// in milliseconds, on the thread that asks (claim). Kept alive, each of the
// 95,000 held its own cache of the driver's code and its SPIR-V in the
// host's memory for the whole run (11.7 GB resident in one run, the size of
// the blobs on disk), for the few thousand a session draws with.
//
// A compute pipeline is kept from its making on, as the title holds its
// own: it creates each of its few thousand before its world. They are the
// slowest to make again from a blob, a thread that dispatches with one not
// made makes it itself, and a dispatch dropped meanwhile loses what later
// passes and frames read (Pending::lasting).
#include "gpu/pipeline/shared.h"

#include "bridge/gpudraw.h"

#include <psapi.h>
#include <process.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <fstream>
#include <memory>
#include <sstream>
#include <thread>
#include <unordered_map>

#include "core/steps.h"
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

// Graphics pipelines kept for the draws that asked for them, compute
// pipelines (all kept), and the graphics pipelines released as soon as
// made because nothing had asked (Pending::make_host).
std::atomic<uint64_t> KEPT_FOR_DRAWS{0};
std::atomic<uint64_t> KEPT_COMPUTE{0};
std::atomic<uint64_t> RELEASED{0};

// Signalled whenever a worker has made a pipeline.
std::mutex DONE_LOCK;
std::condition_variable DONE;

void notify_done() {
    std::lock_guard g(DONE_LOCK);
    DONE.notify_all();
}

// VICIOUS_PIPELINE_MAKE_GUARD (on unless `0`): an exception out of a
// pipeline's make (a failed allocation, a container or a translation that
// throws where nothing expected it) is caught where the make was called.
// The pipeline stands as one that cannot be made (its draws and dispatches
// are left out, as for a refused one), the threads waiting for it are woken,
// and the worker goes on to the next. Off, the exception goes on up and ends
// the worker's thread (and with it the game).
bool make_guard_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_PIPELINE_MAKE_GUARD") != "0";
        logf(Level::Info, TARGET,
             "host pipelines: an exception in a make leaves that pipeline out and wakes its waiters, the worker goes "
             "on (VICIOUS_PIPELINE_MAKE_GUARD) on={}",
             v);
        return v;
    }();
    return on;
}

// VICIOUS_MESH_WARM (on unless `0`): a mesh pipeline a worker made in play
// is drawn with once on that worker, in a list of its own that is closed and
// never sent: the driver's work for its first use is done there, not on the
// title's thread that records its first draw.
bool mesh_warm_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_MESH_WARM") != "0";
        logf(Level::Info, TARGET,
             "pipelines: mesh pipelines made in play are drawn with once on the worker that made them "
             "(VICIOUS_MESH_WARM) on={}",
             v);
        return v;
    }();
    return on;
}

std::atomic<uint64_t> MESH_WARMED[2];

void mesh_warm(const Pending& p) {
    const auto* made = p.made.get();
    if (!made || !*made || !(*made)->mesh || !(*made)->pso || !mesh_warm_on() || !pipeline_in_play()) return;
    ID3D12Device* device = resource::host_device();
    if (!device) return;
    const auto began = Clock::now();
    thread_local resource::Com<ID3D12CommandAllocator> allocator;
    thread_local resource::Com<ID3D12GraphicsCommandList6> list;
    if (!allocator) {
        if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator.put()))))
            return;
        resource::Com<ID3D12GraphicsCommandList> plain;
        if (FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.get(), nullptr,
                                             IID_PPV_ARGS(plain.put())))) {
            allocator = {};
            return;
        }
        if (FAILED(plain->QueryInterface(IID_PPV_ARGS(list.put())))) {
            plain->Close();
            allocator = {};
            return;
        }
    } else {
        // (Never sent: nothing of the allocator's is in use.)
        if (FAILED(allocator->Reset()) || FAILED(list->Reset(allocator.get(), nullptr))) return;
    }
    if ((*made)->root) list->SetGraphicsRootSignature((*made)->root.get());
    list->SetPipelineState((*made)->pso.get());
    list->DispatchMesh(1, 1, 1);
    list->Close();
    const uint64_t us = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - began).count());
    const uint64_t n = MESH_WARMED[0].fetch_add(1, RELAXED) + 1;
    const uint64_t total = MESH_WARMED[1].fetch_add(us, RELAXED) + us;
    if (n <= 16 || std::has_single_bit(n))
        logf(Level::Info, TARGET,
             "pipelines: a mesh pipeline made in play drawn with once on its worker (VICIOUS_MESH_WARM) warmed={} "
             "ms_so_far={} this_us={}",
             n, total / 1000, us);
}

void make_guarded(Pending& p) {
    if (!make_guard_on()) {
        p.make_host();
        return;
    }
    std::string what;
    try {
        p.make_host();
        return;
    } catch (const std::exception& e) {
        what = e.what();
    } catch (...) {
        what = "not a standard exception";
    }
    logf(Level::Error, TARGET, "host pipeline: a make failed with an exception, the pipeline is left out error={} shaders={}",
         what, shaders_text(p.shaders));
    p.made.set(nullptr);
    notify_done();
}

// Waiting allowed per title frame, over all threads.
constexpr auto WAIT_BUDGET = milliseconds(500);

// Pipelines queued and not made yet.
std::atomic<uint64_t> WAITING{0};

// The title's watchdog heartbeat (0: not known for this build).
std::atomic<size_t> HEARTBEAT{0};

// Title threads waiting in wait_for now.
std::atomic<uint64_t> IN_WAIT{0};

// A stretch of time in which title threads waited for pipelines
// (wait_for), from the first wait to the last one's end with less than a
// second between waits.
struct Episode {
    Clock::time_point began;
    uint64_t frame = 0;
    // Library loads and compiles so far when it began, and those made by
    // title threads (MADE_HERE).
    uint64_t made = 0;
    uint64_t here = 0;
    uint64_t waits = 0;
    Clock::duration longest{};
    // When the last wait ended (none while one is under way).
    std::optional<Clock::time_point> ended;
    // When it was last said while under way (tell_episode).
    std::optional<Clock::time_point> told;
};

std::mutex EPISODE_LOCK;
std::optional<Episode> EPISODE;

// Library loads and compiles so far.
uint64_t made_so_far() { return BLOBS_MADE.load(RELAXED) + BLOBS_LOADED.load(RELAXED); }

// Episodes under a second, and their milliseconds (said in the "host
// pipelines: all made" line).
std::atomic<uint64_t> SHORT[2]{};

// Times the watchdog was fed (feeder).
std::atomic<uint64_t> FEEDS{0};

// Pipelines made by the title's threads that waited for them (claim).
std::atomic<uint64_t> MADE_HERE{0};

// What all of a frame's waits past its budget may take (wait_lasting).
constexpr auto LASTING_FRAME = seconds(4);

// The waits past the frame's budget (wait_lasting) go only to work the
// title asks for once:
//
// - Only in the frame a pipeline is first asked for. A program the title
//   runs every frame asks again in the next one and loses one frame's
//   output; one it runs once has no next frame. At world entry in one cold
//   run 753 pipelines' lasting work and 562 others were dropped in one
//   frame; "made after drops" showed most of them running every frame
//   (CS_ComputeImposterTransform: 16,294 dispatches dropped over 54 frames),
//   and 15 of the 17 waits were lost, at 4 s a frame, until the 60 s the run
//   had were gone.
// - The pipeline waited for goes to the front of the queue: it waited
//   behind the 1,145 asked for before it, which a 4 s wait cannot outlast.
// - In place of 60 s per run: waits bank a quarter of the time that
//   passes, up to this, so later once-work (a character baked as it
//   streams in) still finds some, and frames are held for no more than a
//   quarter of any long stretch.
constexpr auto LASTING_BANK = seconds(8);

// Waits past the frames' budgets (wait_lasting) that ended with the
// pipeline made, and those that did not; and their milliseconds.
std::atomic<uint64_t> LASTING_KEPT[2]{};
std::atomic<uint64_t> LASTING_KEPT_MS{0};

// Title pipelines by key: the title's creation of one the list named gets
// the one queued or made already, and so does a second creation of the
// same.
std::mutex SHARED_LOCK;
std::unordered_map<std::string, std::shared_ptr<Pending>> SHARED;

// Signalled when a pipeline is handed to the urgent threads.
std::condition_variable URGENT;

// Whether listed has queued all it had.
std::atomic<bool> LISTED_QUEUED{false};

// Pipelines made of those ever queued (by workers and by title threads).
std::atomic<uint64_t> FINISHED{0};

// Set by make_load_drawn: before the title starts, the compute pipelines and the graphics ones
// earlier runs drew (drawn-pipelines.txt) are made from their blobs and kept; every other graphics
// pipeline with its blob on disk is not queued at all (left_on_disk), and a draw that asks for one
// in play has it made from that blob, then listed for the next start.
std::atomic<bool> LOAD_DRAWN{false};
// `vicious prepare` (make_prepare without make_load_drawn): no game runs in the process, so nothing
// made is kept past its blob: compute pipelines and those kept for draws are released as soon as
// their blob is written, and their blobs passed over when on disk already.
std::atomic<bool> PREPARE_ONLY{false};

// Title pipelines created (with shaders): graphics and mesh, compute.
std::atomic<uint64_t> CREATED[2]{};

std::condition_variable AVAILABLE;

// The workers' time since the start, in ns: waiting for a pipeline to
// make, and making them (of which the translations' and the host's are
// TRANSLATION_NS and the blobs' counts). Read by say_drained.
std::atomic<uint64_t> WORKER_NS[2]{};

// The most pipelines waiting at once since the workers last ran out.
std::atomic<uint64_t> PEAK{0};

std::atomic<uint64_t> SKIPPED{0};

void finished();
bool workers();
void start(const std::shared_ptr<Pending>& p, uint8_t priority);
void check_warm_over();

// The title's name of a shader (PS_<name>_<hash>_Wrapped), as its
// container holds it (diagnostics, and VICIOUS_FIRST_DRAW's lines).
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

}  // namespace

std::optional<std::string> make_entry_name(const Shader& s) {
    const Code c = s.container.get(MemKind::Container);
    return entry_name_of(c.span());
}

namespace {

// VICIOUS_WORKER_STACK (step 8.7t, on unless `0`, with its step's switch): the
// pipeline module's threads (the workers that translate programs and have the
// driver compile them) get 8 MiB of stack reserved, not the 1 MiB every thread
// gets: a long program's translation and the driver's compile of it recurse
// deep. Only reserved: pages are committed as they are used.
constexpr SIZE_T WORKER_STACK = SIZE_T(8) << 20;

bool worker_stack_on() {
    static const bool on = core::step_on("8.7t", "VICIOUS_WORKER_STACK",
                                         "the pipeline workers' threads with 8 MiB of stack reserved");
    return on;
}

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

}  // namespace

bool spawn_fn(std::string name, std::function<void()> f, std::string* error) {
    if (worker_stack_on()) {
        auto s = std::make_unique<Started>(Started{std::move(name), std::move(f)});
        const uintptr_t h = _beginthreadex(nullptr, unsigned(WORKER_STACK), started, s.get(),
                                           STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
        if (h == 0) {
            if (error) *error = std::format("the thread could not be started (errno {})", errno);
            return false;
        }
        s.release();
        CloseHandle(reinterpret_cast<HANDLE>(h));
        return true;
    }
    try {
        std::thread([name = std::move(name), f = std::move(f)] {
            const std::wstring wide(name.begin(), name.end());
            SetThreadDescription(GetCurrentThread(), wide.c_str());
            f();
        }).detach();
        return true;
    } catch (const std::system_error& e) {
        if (error) *error = e.what();
        return false;
    }
}

// ---- Pending ----

// The queue's lock: queue changes, worker claims and the keep-or-release
// choice of a make happen under it.
std::mutex QUEUE_LOCK;
MakeQueue QUEUE;

std::shared_ptr<Pending> Pending::create(std::vector<ShaderRef> shaders, std::unique_ptr<GraphicsState> graphics) {
    auto p = std::make_shared<Pending>();
    p->key_ = make_key_of(shaders, graphics.get());
    p->shaders = std::move(shaders);
    p->graphics = std::move(graphics);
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

bool Pending::lasting() const {
    if (computes()) return true;
    return std::any_of(shaders.begin(), shaders.end(), [](const ShaderRef& s) {
        return vicious_gpu_draw_is_bake_pixel_shader(reinterpret_cast<const uint8_t*>(s->hash.data()),
                                                     s->hash.size()) != 0;
    });
}

const GraphicsState* Pending::state() const {
    if (graphics) return graphics.get();
    return base ? base->graphics.get() : nullptr;
}

std::string Pending::named() const {
    std::string out;
    for (size_t i = 0; i < shaders.size(); i++) {
        if (i) out += ", ";
        const auto name = make_entry_name(*shaders[i]);
        out += std::format("{} {} {}", shaders[i]->stage, shaders[i]->hash, name ? *name : std::string("?"));
    }
    return out;
}

// Makes the host pipeline, and keeps it if it is a compute pipeline, if a
// draw has asked for it or if it cannot be made (which is kept as the
// answer); a graphics pipeline nothing has asked for is released, its blob
// on disk, and stands as not queued again. That choice is made under the
// queue's lock, where a first ask queues it (start): an ask before the
// choice is seen by it, and one after finds the pipeline not queued.
void Pending::make_host() {
    if (made.get()) return;
    auto host = [this]() -> std::unique_ptr<HostPipeline> {
        if (!base) return HostPipeline::make(shaders, graphics.get(), false);
        auto m = HostPipeline::make(shaders, base->graphics.get(), true);
        if (m) {
            logf(Level::Debug, TARGET, "quad mask variant: made shaders={} pixel_stage_added={}", shaders_text(shaders),
                 m->quad_stage);
#ifdef VICIOUS_DIAGNOSTICS
            vicious_gpu_draw_quad_variant_made(m->quad_stage ? 1 : 0);
#endif
        }
        return m;
    };
    // A graphics pipeline nothing has asked for is made only for its blob
    // (released below), so not at all when its blob is there already
    // (blobs_unless_on_disk): at a start after the first, the listed ones
    // were all read and created from their blobs and released again,
    // 102,687 in 43 to 47 s of the menu's hold (two runs: 17 GB of blobs
    // read). A draw asking for it since makes it now; one asking later finds
    // it released. A graphics pipeline draws asked for in earlier runs is
    // made from its blob and kept (VICIOUS_KEEP_DRAWN=1, keep).
    const bool kept_for_list = !computes() && keep_kept_at_warm(key_);
    // Handed to the urgent threads in play (VICIOUS_FIRST_DRAW=verify,
    // first.cpp): kept as a listed one is.
    const bool prepare_only = PREPARE_ONLY.load(RELAXED);
    const bool held = !prepare_only && (kept_for_list || wanted.load(RELAXED));
    const bool warming = (!computes() || prepare_only) && !held && asked.load(RELAXED) == UINT64_MAX;
    blobs_take_blob_bytes();
    // Its entry's name from the last Prepare's index: when that entry is on
    // disk, passed over with no shader read back or translated (index.cpp).
    bool indexed = false;
    if (warming) {
        if (const auto name = index_name_of(key_)) indexed = blobs_pass_over_named(*name);
    }
    std::unique_ptr<HostPipeline> made_now;
    bool passed = false;
    if (indexed) {
        index_used();
        passed = true;
    } else {
        index_making(key_);
        made_now = blobs_unless_on_disk(warming, host, passed);
        index_done();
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
            keep_released(key_);
            if (first_on()) first_warm_blob(key_, blobs_take_blob_bytes());
            notify_done();
            return;
        }
        made_now = host();
    }
    const bool compute = made_now && computes();
    bool keep = !made_now || (compute && !prepare_only);
    if (!keep) {
        std::lock_guard g(QUEUE_LOCK);
        const bool was_asked = asked.load(RELAXED) != UINT64_MAX;
        if (!was_asked && !held) {
            warmed.store(true, RELAXED);
            queue_state.store(NOT_QUEUED, RELAXED);
        }
        keep = was_asked || held;
    }
    if (keep) {
        auto& kept = compute ? KEPT_COMPUTE : KEPT_FOR_DRAWS;
        kept.fetch_add(made_now ? 1 : 0, RELAXED);
        if (kept_for_list && made_now && asked.load(RELAXED) == UINT64_MAX) keep_kept(blobs_take_blob_bytes());
        made.set(std::move(made_now));
    } else {
        RELEASED.fetch_add(1, RELAXED);
        keep_released(key_);
        if (first_on()) first_warm_blob(key_, blobs_take_blob_bytes());
        made_now.reset();
    }
    notify_done();
#ifdef VICIOUS_DIAGNOSTICS
    std::optional<std::array<uint64_t, 3>> drops;
    {
        std::lock_guard g(dropped_lock);
        drops = std::exchange(dropped, std::nullopt);
    }
    if (drops) {
        logf(Level::Debug, TARGET,
             "pipeline: made after draws or dispatches with it were dropped while it was being made count={} first={} "
             "last={} shaders={}",
             (*drops)[0], (*drops)[1], (*drops)[2], named());
    }
#endif
}

std::string make_key_of(std::span<const std::pair<std::string_view, std::string_view>> shaders,
                        const GraphicsState* graphics) {
    blake3_hasher h;
    blake3_hasher_init(&h);
    for (const auto& [stage, hash] : shaders) {
        blake3_hasher_update(&h, stage.data(), stage.size());
        blake3_hasher_update(&h, hash.data(), hash.size());
    }
    const std::string described = graphics ? graphics->describe() : std::string();
    blake3_hasher_update(&h, described.data(), described.size());
    std::array<uint8_t, 32> out{};
    blake3_hasher_finalize(&h, out.data(), out.size());
    return hex(out).substr(0, 32);
}

std::string make_key_of(std::span<const ShaderRef> shaders, const GraphicsState* graphics) {
    std::vector<std::pair<std::string_view, std::string_view>> named;
    named.reserve(shaders.size());
    for (const auto& s : shaders) named.emplace_back(s->stage, s->hash);
    return make_key_of(named, graphics);
}

// The key of the quad mask variant of the pipeline with `key`.
std::string make_quad_key(const std::string& key) {
    const std::string text = std::format("{} quad mask", key);
    return hex(blake3_hash({reinterpret_cast<const uint8_t*>(text.data()), text.size()})).substr(0, 32);
}

#ifdef VICIOUS_DIAGNOSTICS
// A draw or dispatch with `p` was dropped while it was being made: its
// first such drop is said at once, with the shaders' names; how many there
// were, and in which frames, when it is made. (The frame lines' counts of
// drops by reason cover one second in five.)
void make_note_dropped(Pending& p) {
    const uint64_t frame = frame_now();
    {
        std::lock_guard g(p.dropped_lock);
        if (p.dropped) {
            (*p.dropped)[0] += 1;
            (*p.dropped)[2] = frame;
            return;
        }
        p.dropped = std::array<uint64_t, 3>{1, frame, frame};
    }
    logf(Level::Debug, TARGET,
         "pipeline: a draw or dispatch dropped while it is being made (the first with this pipeline) frame={} "
         "lasting={} shaders={}",
         frame, p.lasting(), p.named());
}

// Why a pipeline has no host pipeline: its shaders that do not translate,
// else "refused" or "being made"; none if it has one.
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

// VICIOUS_COMPILE_ASYNC (off unless asked, =1): an ordinary draw whose
// pipeline is not made yet is skipped while the workers make it, so no title
// thread stalls compiling at a first draw. What would be lost for good still
// waits: the culling chain, compute and bake draws (Pending::lasting) and
// passes over the screen.
bool skips_while_made(const Pending& p, bool cull) {
    static const bool on = [] {
        // off unless asked (=1): skipped draws show as flicker while a cold cache compiles.
        const bool v = env_set("VICIOUS_COMPILE_ASYNC") && trim(env("VICIOUS_COMPILE_ASYNC")) == "1";
        logf(Level::Info, TARGET,
             "pipelines: a draw whose pipeline is not made yet is skipped while the workers make it "
             "(VICIOUS_COMPILE_ASYNC) on={}",
             v);
        return v;
    }();
    const GraphicsState* graphics = p.state();
    return on && !cull && !p.lasting() && graphics && !graphics->screen_pass();
}

void note_skip() {
    const uint64_t n = SKIPPED.fetch_add(1, RELAXED) + 1;
    if (n == 1 || n % 1000 == 0) {
        logf(Level::Info, TARGET, "pipelines: draws skipped while their pipeline is made on the workers skipped={} being_made={}",
             n, WAITING.load(RELAXED));
    }
}

// Whether a draw or dispatch whose pipeline is being made waits for it,
// however long that takes: nothing is dropped for a pipeline that is being
// made. On where the title's watchdog can be fed (make_feed_watchdog_at:
// this build of the title); otherwise the frame's budget (wait) and the
// waits past it (wait_lasting).
//
// Two cold runs dropped the first frames of work the title sets up once and
// then carries from frame to frame (hair strands, the sky's and the lights'
// caches), and stayed wrong minutes after every pipeline was made (hair
// broken, the scene darker); a warm run, same build, dropped almost nothing
// and was right. A warm run's late pipeline is rare (18 first drops in all
// of it) and costs one load or compile (a tenth of a second mostly; graphics
// ones are made on the waiting thread), so it is waited for too.
bool waits_for_all() {
    static const bool on = [] {
        const bool v = HEARTBEAT.load(RELAXED) != 0;
        logf(Level::Info, TARGET,
             "pipelines: draws and dispatches wait for every pipeline being made, however long (where the title's "
             "watchdog is fed) on={}",
             v);
        return v;
    }();
    return on;
}

// Whether the watchdog is fed for the whole run and not only while a title
// thread waits for a pipeline: with GPU-based validation on
// (VICIOUS_D3D12_GBV with the debug layer). Validation patches every shader,
// a pipeline's first use then takes a third of a second to a second with no
// title thread in wait_for, and the world's first frame outlasts the
// watchdog's 30 seconds (one run was ended by the watchdog). A frame's time
// under validation says nothing the watchdog should judge.
bool feeds_always() {
    static const bool on = env_os("VICIOUS_D3D12_DEBUG").has_value() && env_os("VICIOUS_D3D12_GBV").has_value();
    return on;
}

// Ends the episode if no wait is under way and the last ended a second ago
// or more: said in a line if it took a second or more.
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

}  // namespace

// Title threads making a pipeline now (make_here), workers making one now,
// and workers started (workers).
std::atomic<uint64_t> HERE_NOW{0};
std::atomic<uint64_t> BUSY{0};
std::atomic<uint64_t> WORKERS{0};

namespace {

// Says an episode under way every 30 s (its end is said by end_episode; in
// one run it never ended, and no single wait reached the minute that
// wait_for warns at): how long so far, the pipelines made meanwhile (by
// anyone: loaded or compiled), and who is making what.
void tell_episode() {
    constexpr auto EVERY = seconds(30);
    std::lock_guard g(EPISODE_LOCK);
    if (!EPISODE) return;
    Episode& e = *EPISODE;
    const auto now = Clock::now();
    if (now - e.told.value_or(e.began) < EVERY) return;
    e.told = now;
    const uint64_t workers_n = WORKERS.load(RELAXED);
    const uint64_t busy = BUSY.load(RELAXED);
    const uint64_t frame = frame_now();
    const uint64_t made = made_so_far();
    const uint64_t here = MADE_HERE.load(RELAXED);
    logf(Level::Debug, TARGET,
         "pipelines: title threads are waiting for pipelines being made (every 30 s while it lasts) s={} first_frame={} "
         "frames_begun_meanwhile={} pipelines_made_meanwhile={} made_by_title_threads={} waits_ended={} "
         "title_threads_waiting={} title_threads_making={} workers_making={} workers_idle={} being_made={}",
         uint64_t(duration_cast<seconds>(now - e.began).count()), e.frame, frame > e.frame ? frame - e.frame : 0,
         made > e.made ? made - e.made : 0, here > e.here ? here - e.here : 0, e.waits, IN_WAIT.load(RELAXED),
         HERE_NOW.load(RELAXED), busy, workers_n > busy ? workers_n - busy : 0, make_waiting());
}

// Starts, once, the thread that feeds the title's watchdog twice a second
// while pipelines are queued or being made (WAITING) or a title thread waits
// for one, or all the time (feeds_always) (its heartbeat changes, as when
// the title advances: the watchdog ends the title after 30 seconds without
// a change), and ends the wait episodes (end_episode).
//
// While the queue is not empty, and not only while a title thread waits in
// here: at its start the title maps its memory pool for some hundred
// frames' worth of time without ending a frame, in no call of ours, and that
// stretch grows with what the workers compile beside it (2.3 s with every
// pipeline loaded from its blob in one run; with the blobs refused and
// compiled anew, 88 s in another, and three more were ended by the watchdog
// 30 s into it with no wait of ours under way).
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
                        // The heartbeat of this build of the title, an aligned
                        // 8-byte value in its mapped data; the title only
                        // stores times there and compares them.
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

// Puts `p`, asked for and not taken by a worker yet, at the front of the queue.
void bump(const std::shared_ptr<Pending>& p) {
    std::lock_guard g(QUEUE_LOCK);
    if (p->queue_state.load(RELAXED) == REQUESTED) {
        // The entry further back is passed over once a worker has taken it.
        QUEUE.requested.push_front(p);
    }
}

// A draw or dispatch keeps what it would write when its pipeline is still
// being made:
//
// - A graphics pipeline no worker has taken yet is made by the title's
//   thread that waits for it, within the frame's wait (wait), not behind
//   the queued ones. In one run the workers were at the compute programs a
//   change had made new (1,757 queued), and the decoration bake's first draw
//   (PS_BakeDecorations) waited its 500 ms for one of them to come free and
//   was dropped: its pipeline was made 0.8 s after its first bind, the
//   driver's part in 11 ms. Graphics pipelines took a driver at most 2.1 s
//   in those runs (90% under 0.45 s); compute pipelines up to 14 s (90%
//   under 2.6 s), and are left to the workers.
// - A draw or dispatch whose loss lasts (Pending::lasting) waits on past
//   the frame's wait (wait_lasting).
//
// Takes `p` from the queue for the calling thread to make, if it is queued
// and no worker has taken it (MakeQueue::pop passes it over then); whether
// it did.
bool claim(Pending& p) {
    std::lock_guard g(QUEUE_LOCK);
    const uint8_t state = p.queue_state.load(RELAXED);
    if (state != QUEUED && state != REQUESTED) return false;
    p.queue_state.store(MAKING, RELAXED);
    return true;
}

// Makes `p` on this thread (claimed): counted as a worker counts it, and the
// last one made says the queue ran out as a worker would (in one run title
// threads made the last ones of world entry, and the "all made" line after
// it never came).
void make_here(Pending& p) {
    HERE_NOW.fetch_add(1, RELAXED);
    const bool warmed = p.warmed.load(RELAXED);
    // VICIOUS_FIRST_DRAW: what the others do, and this make's parts.
    const FirstBefore before = first_before(true);
    blobs_take_parts();
    const auto began = Clock::now();
    make_guarded(p);
    const auto took = Clock::now() - began;
    const BlobParts parts = blobs_take_parts();
    if (!p.computes()) {
        // VICIOUS_KEEP_DRAWN's count of first-draw makes on title threads.
        keep_made_on_title(p.key(), warmed, took, blobs_take_blob_bytes());
    }
    first_made_on_title(p, warmed, took, parts, before);
    HERE_NOW.fetch_sub(1, RELAXED);
    MADE_HERE.fetch_add(1, RELAXED);
    finished();
}

// Waits for `p` until it is made: on this thread if no worker has taken it,
// else until the worker is done. The watchdog is fed meanwhile (feeder).
//
// A compute pipeline is made here too, not put at the front of the queue
// for a worker: in one cold run a thread that waited hid the title's next
// dispatch, so one pipeline was made at a time (240 compute pipelines, one
// or two in flight, 7 of the 8 workers idle). With every pipeline queued at
// creation (make_created) the workers are all busy, and a pipeline put at
// the front waited for one of them to come free; made here, the title's
// next need is a compiler of its own beside the workers. (The budgeted
// waits leave compute to the workers: a compile can take many seconds, and
// those waits can end.)
//
// `urgent`: it was handed to the urgent threads (VICIOUS_FIRST_DRAW=verify,
// first.cpp), and is waited for, never made here.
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
        auto said = seconds(60);
        while (!p->made.get()) {
            DONE.wait_for(held, seconds(1));
            if (Clock::now() - started >= said) {
                said *= 2;
                logf(Level::Warn, TARGET, "pipeline: a draw or dispatch is still waiting for it s={} being_made={} shaders={}",
                     uint64_t(duration_cast<seconds>(Clock::now() - started).count()), make_waiting(),
                     shaders_text(p->shaders));
            }
        }
    }
    const auto waited = Clock::now() - started;
    if (urgent) {
        first_urgent_waited(*p, waited);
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

// Waits until `p` is made or `left` has passed.
void until_made(const Pending& p, Clock::duration left) {
    const auto started = Clock::now();
    std::unique_lock held(DONE_LOCK);
    while (!p.made.get()) {
        const auto spent = Clock::now() - started;
        if (spent >= left) break;
        DONE.wait_for(held, left - spent);
    }
}

// Waits on for `p` after the frame's budget (wait) when what its draw or
// dispatch writes would be lost for good: up to LASTING_FRAME for all of a
// frame's such waits together, and what is banked (LASTING_BANK), so no
// frame is held anywhere near the title's watchdog (about 30 s without its
// main thread advancing). A compute pipeline is waited for, not made here:
// one can take a driver many seconds, and a wait can end.
void wait_lasting(const std::shared_ptr<Pending>& p, uint64_t frame) {
    VICIOUS_GPU_ZONE("pipeline: wait past the frame's budget");
    // The frame `frame_spent` is of; what was taken of it; what is banked
    // (LASTING_BANK) and when that was last counted.
    struct Spent {
        uint64_t frame = UINT64_MAX;
        Clock::duration frame_spent{};
        std::optional<std::pair<Clock::duration, Clock::time_point>> bank;
    };
    static std::mutex lock;
    static Spent spent;
    Clock::duration left;
    {
        std::lock_guard g(lock);
        if (spent.frame != frame) {
            spent.frame = frame;
            spent.frame_spent = {};
        }
        const auto now = Clock::now();
        const auto [banked, at] = spent.bank.value_or(std::pair<Clock::duration, Clock::time_point>{LASTING_BANK, now});
        const Clock::duration room = std::min<Clock::duration>(banked + (now - at) / 4, LASTING_BANK);
        spent.bank = std::pair<Clock::duration, Clock::time_point>{room, now};
        const Clock::duration frame_left =
            spent.frame_spent >= LASTING_FRAME ? Clock::duration{} : Clock::duration(LASTING_FRAME) - spent.frame_spent;
        left = std::min(frame_left, room);
        spent.frame_spent += left;
        auto& b = spent.bank->first;
        b = b >= left ? b - left : Clock::duration{};
    }
    if (left == Clock::duration{}) return;
    const auto started = Clock::now();
    if (!p->computes() && claim(*p)) {
        make_here(*p);
    } else {
        bump(p);
        until_made(*p, left);
    }
    const auto waited = std::min<Clock::duration>(Clock::now() - started, left);
    {
        std::lock_guard g(lock);
        const auto unused = left - waited;
        if (spent.frame == frame) spent.frame_spent = spent.frame_spent >= unused ? spent.frame_spent - unused : Clock::duration{};
        if (spent.bank) spent.bank->first = std::min<Clock::duration>(spent.bank->first + unused, LASTING_BANK);
    }
    const bool kept = p->made.get() != nullptr;
    static std::once_flag once;
    std::call_once(once, [&] {
        logf(Level::Debug, TARGET,
             "pipeline: a draw or dispatch whose loss would last waited for it past the frame's budget (the first) "
             "frame={} ms={} kept={}",
             frame, ms_of(waited), kept);
    });
    LASTING_KEPT[kept ? 0 : 1].fetch_add(1, RELAXED);
    LASTING_KEPT_MS.fetch_add(ms_of(waited), RELAXED);
}

// Waits for `p` while frame `frame` has budget left (WAIT_BUDGET).
//
// The frame's budget is one for all threads together: a thread that waits
// takes what is left of it and gives back what it did not use. Counted only
// when a wait had ended, the budget was one per thread: each of the title's
// five recording threads began its first wait of a frame with nothing
// counted yet and waited the whole half second, 2.5 s of waiting in every
// frame in which pipelines were being made (several runs: "2504 ms waiting
// for pipelines" in each such frame).
void wait(Pending& p, uint64_t frame) {
    VICIOUS_GPU_ZONE("pipeline: wait in the frame's budget");
    // The frame the budget belongs to, and what was waited of it (or is
    // taken by a thread waiting now).
    static std::mutex lock;
    static uint64_t spent_frame = UINT64_MAX;
    static Clock::duration spent{};
    Clock::duration left;
    {
        std::lock_guard g(lock);
        if (spent_frame != frame) {
            spent_frame = frame;
            spent = {};
        }
        left = spent >= WAIT_BUDGET ? Clock::duration{} : Clock::duration(WAIT_BUDGET) - spent;
        spent += left;
    }
    if (left == Clock::duration{}) return;
    const auto started = Clock::now();
    // (A graphics pipeline takes a driver well under the budget mostly;
    // one made here can take longer, and the frame's budget is spent then.)
    if (!p.computes() && claim(p)) {
        make_here(p);
    } else {
        until_made(p, left);
    }
    const auto waited = std::min<Clock::duration>(Clock::now() - started, left);
    {
        std::lock_guard g(lock);
        // A frame that began meanwhile has its own budget.
        const auto unused = left - waited;
        if (spent_frame == frame) spent = spent >= unused ? spent - unused : Clock::duration{};
    }
#ifdef VICIOUS_DIAGNOSTICS
    mirror::copystat_add(mirror::CopyStat::PipelineWaitUs, us_of(Clock::now() - started));
#endif
}

}  // namespace

// The host pipeline if it is made (or is made within the frame's budget);
// queues it on first use.
const HostPipeline* make_ready(const std::shared_ptr<Pending>& p) {
    const uint64_t frame = frame_now();
    // VICIOUS_WARM: a deferred one asked for before it was made.
    const auto early = warm_ask_began(*p);
    uint64_t unasked = UINT64_MAX;
    if (p->asked.load(RELAXED) == UINT64_MAX && p->asked.compare_exchange_strong(unasked, frame, RELAXED, RELAXED)) {
        // The list of drawn pipelines (VICIOUS_KEEP_DRAWN, keep).
        if (!p->computes()) keep_first_draw(p->key());
        // The next start makes the variant with its pipeline (listed).
        if (p->base) created_note_quad(p->base->key());
        // VICIOUS_FIRST_DRAW: its sibling class and lead time.
        first_first_ask(*p);
    }
    first_drawing();
    if (!p->made.get()) {
        const bool cull = std::any_of(p->shaders.begin(), p->shaders.end(), [](const ShaderRef& s) { return s->cull; }) &&
                          vicious_gpu_cullfirst_on() != 0;
        // VICIOUS_FIRST_DRAW=verify in play: made by the urgent threads, never on this thread (first.cpp).
        const bool urgent = first_urgent_in_play() && waits_for_all() && make_start_urgent(p, false);
        if (!urgent) start(p, REQUESTED);
        if (skips_while_made(*p, cull)) {
            note_skip();
            return nullptr;
        }
        // (VICIOUS_CULL_FIRST) The culling chain waits however long.
        if (waits_for_all() || cull) {
            wait_for(p, frame, urgent);
        } else {
            wait(*p, frame);
            if (!p->made.get() && p->lasting() && p->asked.load(RELAXED) == frame) wait_lasting(p, frame);
        }
    }
    warm_ask_ended(early);
    const auto* made = p->made.get();
    return made ? made->get() : nullptr;
}

void make_feed_watchdog_at(size_t at) {
    HEARTBEAT.store(at, RELAXED);
    feeder();
}

uint64_t make_making_now() { return BUSY.load(RELAXED) + HERE_NOW.load(RELAXED) + first_urgent_busy(); }

// The one pipeline with `p`'s key, and whether `p`'s key was new.
std::pair<std::shared_ptr<Pending>, bool> make_shared_new(std::shared_ptr<Pending> p) {
    std::lock_guard g(SHARED_LOCK);
    auto it = SHARED.find(p->key());
    if (it != SHARED.end()) return {it->second, false};
    SHARED.emplace(p->key(), p);
    return {std::move(p), true};
}

std::shared_ptr<Pending> make_shared_pending(std::shared_ptr<Pending> p) { return make_shared_new(std::move(p)).first; }

namespace {

// Loading the drawn ones only (make_load_drawn): a graphics pipeline that
// earlier runs never drew and whose blob the last Prepare's index has on
// disk. It is not queued: a worker would only pass it over, and a draw that
// asks for it has it made from its blob then.
bool left_on_disk(const Pending& p) {
    if (!LOAD_DRAWN.load(RELAXED) || p.computes() || keep_kept_at_warm(p.key())) return false;
    return index_name_of(p.key()) != nullptr;
}

// Hands `p` to the workers unless it is queued or made, or one of its
// shaders is skipped (VICIOUS_SKIP_PIPELINES).
void queue(const std::shared_ptr<Pending>& p) {
    // One made and released already has its blob: its first draw makes it.
    if (p->warmed.load(RELAXED)) return;
    // VICIOUS_WARM=used: left out of the warm (warm.cpp).
    if (warm_defers(p)) return;
    if (!pipeline_skipped_shaders(p->shaders) && !p->shaders.empty()) start(p, QUEUED);
}

// Hands every listed pipeline to the workers; how many were listed.
//
// With each listed pipeline the quad mask variant (Pending::quad_of) if it
// draws to a target set a variant was drawn with. The title sets a quad
// sample mask for the fading draws of its G-buffer draw lists, LOD
// cross-fades and entity alpha, and one title pipeline serves its masked
// and unmasked draws: which pipelines fade is said only at the draw, but a
// creation says what it draws to. In one run 382 of the 451 pipelines with a
// variant drew to the two six-target sets, which 6,924 of the listed
// creations do.
size_t queue_listed() {
    const auto began = Clock::now();
    const std::vector<Listed> list = created_list();
    warm_listed(list.size());
    const auto containers = created_containers();
    const auto with_variant = created_quads();
    std::unordered_set<std::string> target_sets;
    for (const auto& listed : list) {
        if (!with_variant.contains(listed.key())) continue;
        if (auto g = listed.graphics()) target_sets.insert(g->target_set());
    }
    uint64_t queued = 0, variants = 0, without_shader = 0, on_disk = 0;
    for (const auto& listed : list) {
        std::vector<ShaderRef> shaders;
        bool all = true;
        for (const auto& [stage, hash] : listed.shaders) {
            const auto it = containers.find(hash);
            if (it == containers.end()) {
                all = false;
                break;
            }
            shaders.push_back(pipeline_shader(stage, it->second));
        }
        if (!all) {
            without_shader += 1;
            continue;
        }
        auto graphics = listed.graphics();
        const bool variant = graphics && target_sets.contains(graphics->target_set());
        auto p = make_shared_pending(Pending::create(std::move(shaders), std::move(graphics)));
        if (left_on_disk(*p)) {
            on_disk += 1;
        } else {
            queue(p);
            queued += 1;
        }
        // VICIOUS_FIRST_DRAW's shader sets of the listed and drawn.
        first_listed(*p);
        if (variant) {
            auto q = make_shared_pending(Pending::quad_of(p));
            if (left_on_disk(*q)) {
                on_disk += 1;
            } else {
                queue(q);
                variants += 1;
            }
        }
    }
    logf(Level::Info, TARGET,
         "pipelines: those of the title's creations in earlier runs are queued listed={} queued={} quad_mask_variants={} "
         "their_target_sets={} without_a_stored_shader={} left_on_disk={} ms={}",
         list.size(), queued, variants, target_sets.size(), without_shader, on_disk, ms_of(Clock::now() - began));
    LISTED_QUEUED.store(true, RELAXED);
    check_warm_over();
    return list.size();
}

// Queues every pipeline the list of earlier runs names (created.cpp), on a
// thread of its own. The title creates its first pipelines in its first
// seconds, before its menu; from then the workers have the whole set, the
// second batch included, which the title itself creates only when its world
// loads. Nothing holds the title meanwhile: `vicious prepare` made them
// before the game started, and here each is read back from its blob (or
// passed over, a graphics one with its blob on disk); one still missing is
// made beside play.
void listed() {
    warm_began();
    std::string error;
    if (!spawn_fn("vicious-pipelines-listed", [] { queue_listed(); }, &error)) {
        logf(Level::Warn, TARGET, "pipelines: no thread to queue the listed ones error={}", error);
        LISTED_QUEUED.store(true, RELAXED);
        check_warm_over();
    }
}

// Once the listed ones are queued and the workers' queue is empty: the warm
// is over (BULK_WARM_OVER, warm_warm_over). Called when either happens.
void check_warm_over() {
    static std::atomic<bool> said{false};
    if (LISTED_QUEUED.load(RELAXED) && WAITING.load(RELAXED) == 0 && !said.exchange(true, RELAXED)) {
        BULK_WARM_OVER.store(true, RELAXED);
        const uint64_t made = FINISHED.load(RELAXED);
        logf(Level::Info, TARGET, "pipelines: every queued one is made made={}", made);
        warm_warm_over(made);
    }
}

// The workers ran out of work: the "host pipelines: all made" line, after a
// batch of 10 or more.
void say_drained() {
    if (PEAK.exchange(0, RELAXED) >= 10) {
        logf(Level::Debug, TARGET,
             "host pipelines: all made made={} loaded={} made_by_title_threads={} kept_for_draws={} kept_compute={} "
             "released_unasked={} not_made_blob_on_disk={} lasting_waits_kept={} lasting_waits_lost={} "
             "lasting_wait_ms={} created_graphics={} created_compute={} short_wait_episodes={} "
             "short_wait_episode_ms={} watchdog_feeds={} resident_gb={:.1f} workers_waiting_s={} workers_making_s={} "
             "translating_s={} waiting_for_translations_s={}",
             BLOBS_MADE.load(RELAXED), BLOBS_LOADED.load(RELAXED), MADE_HERE.load(RELAXED), KEPT_FOR_DRAWS.load(RELAXED),
             KEPT_COMPUTE.load(RELAXED), RELEASED.load(RELAXED), BLOBS_PASSED_OVER.load(RELAXED),
             LASTING_KEPT[0].load(RELAXED), LASTING_KEPT[1].load(RELAXED), LASTING_KEPT_MS.load(RELAXED),
             CREATED[0].load(RELAXED), CREATED[1].load(RELAXED), SHORT[0].load(RELAXED), SHORT[1].load(RELAXED),
             FEEDS.load(RELAXED), double(vicious_gpu_host_private_resident()) / 1e9,
             WORKER_NS[0].load(RELAXED) / 1000000000, WORKER_NS[1].load(RELAXED) / 1000000000,
             TRANSLATION_NS[0].load(RELAXED) / 1000000000, TRANSLATION_NS[1].load(RELAXED) / 1000000000);
    }
}

// One left the queue made.
void finished() {
    FINISHED.fetch_add(1, RELAXED);
    if (WAITING.fetch_sub(1, RELAXED) == 1) {
        say_drained();
        check_warm_over();
    }
}

// Queues `p`, or puts it ahead of the queued for a draw that asks. Queue
// changes and worker claims happen under the same lock.
void start(const std::shared_ptr<Pending>& p, uint8_t priority) {
    // An ask looks under the lock (MakeQueue::push): a worker may be about
    // to release the pipeline it is making (Pending::make_host).
    if (priority != REQUESTED && p->queue_state.load(RELAXED) >= priority) return;
    if (!workers()) {
        if (p->queue_state.exchange(MAKING, RELAXED) == NOT_QUEUED) p->make_host();
        return;
    }
    std::lock_guard g(QUEUE_LOCK);
    if (const auto added = QUEUE.push(p, priority)) {
        if (*added) atomic_raise(PEAK, WAITING.fetch_add(1, RELAXED) + 1);
        AVAILABLE.notify_one();
    }
}

// VICIOUS_COMPILE_ONCE (on unless `0`): each program is translated by one
// worker. A stage's translation is made once and kept (Shader::translated):
// a second worker making a pipeline with a stage another is translating
// waits for it. So a worker takes the first queued pipeline, within
// ONCE_SCAN of the front, none of whose stages another worker began
// translating with the pipeline it is making now; the front one if every
// one looked at has. Asked pipelines (`requested`) are taken first, as
// MakeQueue::pop takes them. Under QUEUE_LOCK. Said once, as the workers
// start.
constexpr size_t ONCE_SCAN = 256;
// The stages any worker began, and those the worker making a pipeline now
// began with it (until it takes its next one).
std::unordered_set<uintptr_t> ONCE_STARTED;
std::vector<std::pair<size_t, uintptr_t>> ONCE_MAKING;

bool compile_once_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_COMPILE_ONCE") != "0";
        logf(Level::Info, TARGET,
             "host pipeline workers: a worker takes a queued pipeline whose programs no other worker is translating, "
             "within {} of the front (VICIOUS_COMPILE_ONCE) on={}",
             ONCE_SCAN, v);
        return v;
    }();
    return on;
}

// A stage of `p` as its translation is kept: the program, and whether it is
// its quad mask variant (a variant pipeline's pixel stage).
template <typename F>
void each_stage(const Pending& p, F&& f) {
    for (const auto& s : p.shaders)
        f(uintptr_t(s.get()) | uintptr_t(p.base && std::string_view(s->stage) == "pixel" ? 1 : 0));
}

bool stage_being_made(const Pending& p) {
    bool met = false;
    each_stage(p, [&](uintptr_t key) {
        for (const auto& [worker, k] : ONCE_MAKING) met |= k == key;
    });
    return met;
}

// MakeQueue::pop for worker `worker`, with the pass over the queued above.
std::shared_ptr<Pending> pop_once(size_t worker) {
    std::erase_if(ONCE_MAKING, [&](const auto& m) { return m.first == worker; });
    std::shared_ptr<Pending> p;
    // A requested entry can have been claimed by a title thread (claim).
    while (!QUEUE.requested.empty()) {
        auto r = std::move(QUEUE.requested.front());
        QUEUE.requested.pop_front();
        if (r->queue_state.load(RELAXED) == REQUESTED) {
            p = std::move(r);
            break;
        }
    }
    if (!p && !ONCE_MAKING.empty()) {
        size_t looked = 0;
        for (auto it = QUEUE.queued.begin(); it != QUEUE.queued.end() && looked < ONCE_SCAN; ++it, ++looked) {
            if ((*it)->queue_state.load(RELAXED) != QUEUED || stage_being_made(**it)) continue;
            p = std::move(*it);
            QUEUE.queued.erase(it);
            break;
        }
    }
    // A queued entry can have been asked for since, and claimed.
    while (!p && !QUEUE.queued.empty()) {
        auto q = std::move(QUEUE.queued.front());
        QUEUE.queued.pop_front();
        if (q->queue_state.load(RELAXED) == QUEUED) p = std::move(q);
    }
    if (!p) return nullptr;
    p->queue_state.store(MAKING, RELAXED);
    each_stage(*p, [&](uintptr_t key) {
        if (ONCE_STARTED.insert(key).second) ONCE_MAKING.emplace_back(worker, key);
    });
    return p;
}

std::shared_ptr<Pending> next(size_t worker) {
    std::unique_lock g(QUEUE_LOCK);
    for (;;) {
        if (auto p = compile_once_on() ? pop_once(worker) : QUEUE.pop()) return p;
        AVAILABLE.wait(g);
    }
}

// VICIOUS_COMPILE_MEMORY_GUARD (on unless `0`): the workers past the first two wait before taking
// a pipeline while this process holds more of the PC's RAM than its share: the PC's RAM less
// RAM_LEFT for Windows and the rest (at least half of it), by the process's working set (its own
// memory and the driver's compiled shaders it has mapped). The later workers stop first, band by
// band, and each goes on again once the process is RAM_RESUME under its mark; the first two go on.
// The share is the RAM the PC has, not what Windows says is free at the moment. Said once as the
// workers start, and once when it first waits. (VICIOUS_COMPILE_COMMIT_GUARD is no longer read.)
constexpr uint64_t RAM_LEFT = 4ull << 30;
constexpr uint64_t RAM_RESUME = 1ull << 30;

// The PC's RAM, once.
uint64_t ram_total() {
    static const uint64_t total = [] {
        MEMORYSTATUSEX m{};
        m.dwLength = sizeof(m);
        return GlobalMemoryStatusEx(&m) ? uint64_t(m.ullTotalPhys) : 0;
    }();
    return total;
}

// What of the PC's RAM this process may hold: the PC's RAM less RAM_LEFT, at least half of it.
uint64_t ram_share() {
    const uint64_t total = ram_total();
    return std::max(total > RAM_LEFT ? total - RAM_LEFT : 0, total / 2);
}

bool memory_guard_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_COMPILE_MEMORY_GUARD") != "0" && ram_total() != 0;
        logf(Level::Info, TARGET,
             "host pipeline workers: past the first two, they wait while this process holds more than {} MB of the "
             "PC's {} MB of RAM, the later ones first (VICIOUS_COMPILE_MEMORY_GUARD) on={}",
             ram_share() >> 20, ram_total() >> 20, v);
        return v;
    }();
    return on;
}

// This process's working set, if Windows answers.
std::optional<uint64_t> ram_held() {
    PROCESS_MEMORY_COUNTERS c{};
    c.cb = sizeof(c);
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &c, c.cb)) return std::nullopt;
    return uint64_t(c.WorkingSetSize);
}

// Windows' free commit and free physical memory, if it answers: for the lines only.
struct MemoryFree {
    uint64_t commit = 0;
    uint64_t physical = 0;
};
std::optional<MemoryFree> memory_free() {
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof(m);
    if (!GlobalMemoryStatusEx(&m)) return std::nullopt;
    return MemoryFree{uint64_t(m.ullAvailPageFile), uint64_t(m.ullAvailPhys)};
}

// A worker's mark: workers 2-5 stop at the whole share, 6-11 at 1 GB under it, 12 and on at 2 GB
// under it.
uint64_t band_mark(size_t worker) {
    const uint64_t share = ram_share();
    const uint64_t under = worker < 6 ? 0 : worker < 12 ? (1ull << 30) : (2ull << 30);
    return share > under ? share - under : 0;
}

void wait_for_commit(size_t worker) {
    if (worker < 2 || !memory_guard_on()) return;
    const uint64_t mark = band_mark(worker);
    const auto held = ram_held();
    if (!held || *held <= mark) return;
    static std::atomic<bool> said{false};
    if (!said.exchange(true, RELAXED))
        logf(Level::Warn, TARGET,
             "host pipeline workers: this process holds {} MB of the PC's RAM, past its share of {} MB; the later "
             "workers wait band by band (VICIOUS_COMPILE_MEMORY_GUARD)",
             *held >> 20, ram_share() >> 20);
    // Its last pipeline is made: no other worker passes over the programs it
    // translated while this one waits (VICIOUS_COMPILE_ONCE).
    {
        std::lock_guard g(QUEUE_LOCK);
        std::erase_if(ONCE_MAKING, [&](const auto& m) { return m.first == worker; });
    }
    const uint64_t resume = mark > RAM_RESUME ? mark - RAM_RESUME : 0;
    for (;;) {
        const auto now = ram_held();
        if (!now || *now <= resume) return;
        Sleep(100);
    }
}

// How many workers make pipelines (`worker_count`, below): every logical
// processor up to 32 by the switches below (three quarters, 2 to 24, with
// them off). A worker is busy for the whole of a compile (the
// driver's compiler runs on the calling thread), and the whole set is made
// by `vicious prepare` before the game starts (make_prepare). On a 32-thread
// PC (16 cores) the driver's compiles run side by side, at a cost each: the
// 176 compute pipelines over 0.2 s that one run made one or two at a time
// took 344 s there, 427 s with eight in flight (1.24 times as long each) and
// 710 s with 24 (an offline warm of that time on an empty cache, our
// translation on the same threads, 2.06 times): 8 / 1.24 = 6.5 and
// 24 / 2.06 = 11.7 compiles' worth at once. Offline, 32 threads made the
// 83,579 listed pipelines anew in 253 s.
// VICIOUS_START_ALL_THREADS (on unless `0`): in a run (not a Prepare), every logical processor (up to
// 32) makes the pipelines the game's start makes before its window opens (make_load_drawn), when
// nothing else of the game runs yet; once they are made, the workers past the play count stop for
// the run.
bool start_all_on() {
    static const bool on = env("VICIOUS_START_ALL_THREADS") != "0";
    return on;
}
// VICIOUS_PLAY_ALL_THREADS (on unless `0`): the play count is every logical processor too (up to
// 32). The workers run below normal priority, so in play they take only processors the game's own
// threads leave free; with the pipelines on the drawn list made at the start they mostly wait. Off:
// three quarters, 2 to 24.
bool play_all_on() {
    static const bool on = env("VICIOUS_PLAY_ALL_THREADS") != "0";
    return on;
}
// The workers that go on making in play; the start's pipelines made.
std::atomic<size_t> PLAY_WORKERS{SIZE_MAX};
std::atomic<bool> START_DONE{false};

// A worker past the play count, once the start's pipelines are made: it holds no program being
// translated (VICIOUS_COMPILE_ONCE) and makes nothing more this run.
void stop_for_play(size_t worker) {
    {
        std::lock_guard g(QUEUE_LOCK);
        std::erase_if(ONCE_MAKING, [&](const auto& m) { return m.first == worker; });
    }
    static std::atomic<bool> said{false};
    if (!said.exchange(true, RELAXED))
        logf(Level::Info, TARGET,
             "host pipeline workers: the start's pipelines are made; the workers past {} stop for the run "
             "(VICIOUS_START_ALL_THREADS)",
             PLAY_WORKERS.load(RELAXED));
    for (;;) Sleep(INFINITE);
}

size_t worker_count() {
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const size_t logical = info.dwNumberOfProcessors == 0 ? 4 : size_t(info.dwNumberOfProcessors);
    // `vicious prepare` runs alone (no game): every logical processor, up to 32. The launcher starts
    // it below normal priority and runs its own ride above normal, so the ride is drawn first and the
    // compiles take every other moment. The memory guard's bands stop the later workers first when
    // memory gets short.
    const size_t play_n = play_all_on() ? std::clamp<size_t>(logical, 2, 32) : std::clamp<size_t>(logical * 3 / 4, 2, 24);
    const size_t workers_n = prepare_only()   ? std::clamp<size_t>(logical, 2, 32)
                             : start_all_on() ? std::max(play_n, std::clamp<size_t>(logical, 2, 32))
                                              : play_n;
    PLAY_WORKERS.store(prepare_only() ? workers_n : play_n, RELAXED);
    logf(Level::Info, TARGET,
         "host pipeline workers: started workers={} prepare={} in_play={} (VICIOUS_START_ALL_THREADS={}, "
         "VICIOUS_PLAY_ALL_THREADS={})",
         workers_n, prepare_only(), PLAY_WORKERS.load(RELAXED), start_all_on() ? 1 : 0, play_all_on() ? 1 : 0);
    return workers_n;
}

// Starts the workers (worker_count) on first use.
bool workers() {
    static const bool running = [] {
        bool any = false;
        const size_t n = worker_count();
        compile_once_on();
        memory_guard_on();
        make_guard_on();
        bulk_pool("pipeline makers", n);
        for (size_t i = 0; i < n; i++) {
            std::string error;
            const bool spawned = spawn_fn(
                std::format("vicious-pipelines-{}", i),
                [i] {
                    // Below the title's own threads (loading, recording).
                    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                    bulk_thread("pipeline makers");
                    for (;;) {
                        const auto asked = Clock::now();
                        if (i >= PLAY_WORKERS.load(RELAXED) && START_DONE.load(RELAXED)) stop_for_play(i);
                        // Before a pipeline is taken: a waiting worker holds none.
                        wait_for_commit(i);
                        const auto p = next(i);
                        bulk_thread("pipeline makers");
                        const auto began = Clock::now();
                        BUSY.fetch_add(1, RELAXED);
                        make_guarded(*p);
                        mesh_warm(*p);
                        BUSY.fetch_sub(1, RELAXED);
                        // VICIOUS_WARM=used: a deferred one made later, by phase.
                        warm_made_by_worker(*p, Clock::now() - began);
                        WORKER_NS[0].fetch_add(ns_of(began - asked), RELAXED);
                        WORKER_NS[1].fetch_add(ns_of(Clock::now() - began), RELAXED);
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

}  // namespace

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
    } else {
        queued.push_back(p);
    }
    return prev == NOT_QUEUED;
}

std::shared_ptr<Pending> MakeQueue::pop() {
    std::shared_ptr<Pending> p;
    // A requested entry can have been claimed by a title thread (claim).
    while (!requested.empty()) {
        auto r = std::move(requested.front());
        requested.pop_front();
        if (r->queue_state.load(RELAXED) == REQUESTED) {
            p = std::move(r);
            break;
        }
    }
    // A queued entry can have been asked for since, and claimed.
    while (!p && !queued.empty()) {
        auto q = std::move(queued.front());
        queued.pop_front();
        if (q->queue_state.load(RELAXED) == QUEUED) p = std::move(q);
    }
    if (!p) return nullptr;
    p->queue_state.store(MAKING, RELAXED);
    return p;
}

// ---- creations, urgent hand-overs, the warm and prepare ----

// At the title's creation of a pipeline: the one with its key, queued for
// the workers. The first creation starts the listed ones (listed).
std::shared_ptr<Pending> make_created(std::shared_ptr<Pending> fresh) {
    static std::once_flag listed_once;
    std::call_once(listed_once, listed);
    CREATED[fresh->computes() ? 1 : 0].fetch_add(1, RELAXED);
    auto [p, is_new] = make_shared_new(std::move(fresh));
    first_created(*p, is_new);
    // VICIOUS_FIRST_DRAW=verify: a creation in play goes to the urgent
    // threads at once and is kept when made (first.cpp).
    bool urgent = false;
    if (first_urgent_in_play() && !p->made.get() && !p->shaders.empty() && !pipeline_skipped_shaders(p->shaders)) {
        p->wanted.store(true, RELAXED);
        urgent = make_start_urgent(p, true);
        if (!urgent) p->wanted.store(false, RELAXED);
    }
    // Never drawn and on disk (left_on_disk): made when a draw asks.
    if (!urgent && !left_on_disk(*p)) queue(p);
    return p;
}

// Hands `p` to the urgent threads (VICIOUS_FIRST_DRAW=verify, first.cpp):
// ahead of everything, where the ordinary makers do not look
// (MakeQueue::pop_urgent). Whether they have it, or it is being made or
// made; false if they could not be started.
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

// The next pipeline for an urgent thread (MakeQueue::pop_urgent).
std::shared_ptr<Pending> make_next_urgent() {
    std::unique_lock g(QUEUE_LOCK);
    for (;;) {
        if (auto p = QUEUE.pop_urgent()) return p;
        URGENT.wait(g);
    }
}

std::condition_variable& make_urgent_signal() { return URGENT; }

void make_finished() { finished(); }

void make_start(const std::shared_ptr<Pending>& p, uint8_t priority) { start(p, priority); }

uint64_t make_in_wait() { return IN_WAIT.load(RELAXED); }

// Called on the title's thread where the title itself waits for all its
// pipeline jobs, at the end of the routine that builds its render phases
// (frame_render_phases_create), whose constructors create its second batch,
// some 23,500 pipelines. Here a creation returns at once, and so does this:
// the title is never held for pipelines being made. The batch was made by
// `vicious prepare` when the list named it; what is still queued is made
// beside play, and a draw that needs one waits for it.
void make_render_phases_built() {
    logf(Level::Info, TARGET,
         "pipelines: the title's render phases are built; the title is not held for pipelines being made "
         "still_queued={}",
         WAITING.load(RELAXED));
    // VICIOUS_FIRST_DRAW: play begins here.
    first_phases_built();
}

// `vicious prepare`: every pipeline the list of the title's creations names
// (with its quad mask variants), made by the same workers a run uses
// (queue_listed): each shader translated into the shader cache, each
// pipeline made and its blob written (a graphics one whose blob is on disk
// already is passed over). `progress(made, of)` is called about four times
// a second while they are made. Returns when the queue is empty: how many
// creations the list held and how many were made.
std::pair<size_t, uint64_t> make_prepare(const std::function<void(uint64_t, uint64_t)>& progress) {
    if (!LOAD_DRAWN.load(RELAXED) && !PREPARE_ONLY.exchange(true, RELAXED))
        logf(Level::Info, TARGET,
             "prepare: nothing made is kept past its blob (compute pipelines and those kept for draws too), and blobs "
             "wait for their writers past 1 GB queued");
    warm_began();
    // A first start, a new graphics driver or a new translator: most of the pipelines are made
    // again. Said on Prepare's own output, which the launchers show beside the count.
    if (const std::string note = long_build_note(); !note.empty()) {
        std::printf("Prepare: note: %s\n", note.c_str());
        std::fflush(stdout);
        logf(Level::Info, TARGET, "prepare: a long build this time: {}", note);
    }
    const bool sweep = sweep_wanted();
    const uint64_t from = FINISHED.load(RELAXED);
    const size_t listed_n = queue_listed();
    std::optional<std::pair<uint64_t, uint64_t>> shown;
    uint64_t memory_said = 0;
    for (;;) {
        const uint64_t waiting = WAITING.load(RELAXED);
        const uint64_t finished_n = FINISHED.load(RELAXED);
        const uint64_t made = finished_n > from ? finished_n - from : 0;
        if (shown != std::pair<uint64_t, uint64_t>{made, waiting}) {
            shown = std::pair<uint64_t, uint64_t>{made, waiting};
            progress(made, made + waiting);
        }
        // Every 10,000 made, where the memory is: this process's own and its working set (the rest
        // of it shared or mapped: the driver's), and Windows' free memory.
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
        if (waiting == 0) {
            index_write();
            sweep_end(sweep);
            return {listed_n, made};
        }
        Sleep(250);
    }
}

bool prepare_only() { return PREPARE_ONLY.load(RELAXED); }

// Before the title starts: the compute pipelines and the graphics pipelines earlier runs drew,
// made from their blobs and kept (LOAD_DRAWN); every other listed graphics pipeline whose blob is
// on disk is not even queued (left_on_disk). Keeping all of them held about 8 GB of RAM for
// 102,650 (the driver's copy of each), of which runs drew about 4,200. `progress(made, of)` as
// make_prepare.
std::pair<size_t, uint64_t> make_load_drawn(const std::function<void(uint64_t, uint64_t)>& progress) {
    LOAD_DRAWN.store(true, RELAXED);
    logf(Level::Info, TARGET,
         "load drawn: before the title, compute pipelines and the graphics pipelines earlier runs drew are made from "
         "their blobs and kept; the others stay on disk until a draw asks listed_drawn={}",
         keep_drawn_listed());
    const auto made = make_prepare(progress);
    // VICIOUS_START_ALL_THREADS: the workers past the play count stop as they come back for more.
    START_DONE.store(true, RELAXED);
    return made;
}

// ---- keep: warmed graphics pipelines that draws ask for, kept (VICIOUS_KEEP_DRAWN) ----
//
// A graphics pipeline made at the menu with nothing asking for it is
// released (Pending::make_host), and the first draw with it in a session
// makes it again from its blob on the title thread that records the draw
// (file read and hash, blobs read, then the driver's create). This keeps a
// list of the pipelines draws asked for, drawn-pipelines.txt beside the
// lists of creations (written with them by the blob writer, and at the end),
// and with 1 the warm at the next start makes the listed ones from their
// blobs on the workers and keeps them.
//
// - unset: nothing.
// - report: the list is kept and written, nothing else changes; the
//   first-draw makes on title threads are counted with their milliseconds
//   (of them those of pipelines released after the warm, and those the list
//   named), with an estimate of what keeping the listed set would hold.
// - 1: as report, and the listed pipelines are kept at the warm; the line
//   says how many and the bytes of their blobs (what a pipeline kept holds
//   on the host's side is about its blob: 11.7 GB resident for 95,000 kept
//   in one run, 17 GB of blobs for 102,687).
//
// The list grows by what each run's draws ask for, up to KEEP_MAX pipelines
// (about 3.3 GB of blobs at 165 KB each, its upper bound).

namespace {

enum class KeepMode { Off, Report, Live };

const char* keep_mode_name(KeepMode m) {
    switch (m) {
        case KeepMode::Off: return "Off";
        case KeepMode::Report: return "Report";
        default: return "Live";
    }
}

const std::unordered_set<std::string>& keep_listed();

KeepMode keep_mode() {
    static const KeepMode mode = [] {
        KeepMode m = KeepMode::Off;
        if (env_set("VICIOUS_KEEP_DRAWN")) {
            const std::string value(trim(env("VICIOUS_KEEP_DRAWN")));
            if (value.empty() || value == "0") {
                m = KeepMode::Off;
            } else if (value == "report") {
                m = KeepMode::Report;
            } else if (value == "1") {
                m = KeepMode::Live;
            } else {
                logf(Level::Warn, KEEP_TARGET, "keep drawn pipelines: VICIOUS_KEEP_DRAWN={} is none of report and 1; off", value);
            }
        }
        if (m != KeepMode::Off) {
            logf(Level::Info, KEEP_TARGET, "keep drawn pipelines (VICIOUS_KEEP_DRAWN): {} mode={} listed_from_earlier_runs={}",
                 m == KeepMode::Live ? "graphics pipelines draws asked for in earlier runs are made at the warm and kept"
                                     : "report only: the list of drawn pipelines is written and first-draw makes are counted",
                 keep_mode_name(m), keep_listed().size());
        }
        return m;
    }();
    return mode;
}

constexpr const char* KEEP_FILE = "drawn-pipelines.txt";
constexpr size_t KEEP_MAX = 20000;

bool is_key(std::string_view k) {
    return k.size() == 32 && std::all_of(k.begin(), k.end(), [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
           });
}

// The list of earlier runs, read once.
const std::unordered_set<std::string>& keep_listed() {
    static const std::unordered_set<std::string> listed = [] {
        std::unordered_set<std::string> out;
        const auto dir = blobs_dir();
        if (!dir) return out;
        std::ifstream f(*dir / KEEP_FILE, std::ios::binary);
        if (!f) return out;
        std::stringstream text;
        text << f.rdbuf();
        const std::string all = text.str();
        size_t at = 0;
        while (at < all.size()) {
            size_t end = all.find('\n', at);
            if (end == std::string::npos) end = all.size();
            const std::string_view line = trim(std::string_view(all).substr(at, end - at));
            if (is_key(line)) out.emplace(line);
            at = end + 1;
        }
        return out;
    }();
    return listed;
}

// Whether the list is kept and written: this switch on, or VICIOUS_WARM on
// (warm.cpp, whose used set it is).
bool keep_records() { return keep_mode() != KeepMode::Off || warm_records() || LOAD_DRAWN.load(RELAXED); }

// Whether the list names `key` (any mode but off).
bool keep_named(const std::string& key) { return keep_mode() != KeepMode::Off && keep_listed().contains(key); }

// Keys first asked for by draws in this run that the list lacks.
std::mutex KEEP_NEW_LOCK;
std::vector<std::string> KEEP_NEW;

// How many were new at the last save.
std::atomic<uint64_t> KEEP_SAVED{0};

// A count, its milliseconds (in microseconds) and the longest.
struct KeepTimed {
    std::atomic<uint64_t> v[3]{};
    void add(Clock::duration took) {
        const uint64_t us = us_of(took);
        v[0].fetch_add(1, RELAXED);
        v[1].fetch_add(us, RELAXED);
        atomic_raise(v[2], us);
    }
    std::string text() const {
        return std::format("{} in {:.1f} ms, longest {:.1f} ms", v[0].load(RELAXED), double(v[1].load(RELAXED)) / 1e3,
                           double(v[2].load(RELAXED)) / 1e3);
    }
};

// Graphics pipelines made by the title thread whose draw asked (make_here):
// all, those released after the warm, and those the list named.
KeepTimed ON_TITLE, ON_TITLE_WARMED, ON_TITLE_LISTED;
// Pipelines the warm kept for the list, and their blobs' bytes.
std::atomic<uint64_t> KEEP_KEPT{0};
std::atomic<uint64_t> KEEP_KEPT_BYTES{0};
// Listed pipelines released after the warm (in report, all that the warm
// reached; in 1, should be none).
std::atomic<uint64_t> LISTED_RELEASED{0};
// Blob bytes of the pipelines made on title threads (for the estimate).
std::atomic<uint64_t> ON_TITLE_BYTES{0};

}  // namespace

bool keep_kept_at_warm(const std::string& key) {
    return (keep_mode() == KeepMode::Live || LOAD_DRAWN.load(RELAXED)) && keep_listed().contains(key);
}

bool keep_on_list(const std::string& key) { return keep_listed().contains(key); }

size_t keep_drawn_listed() { return keep_listed().size(); }

void keep_first_draw(const std::string& key) {
    if (!keep_records() || keep_listed().contains(key)) return;
    std::lock_guard g(KEEP_NEW_LOCK);
    if (std::find(KEEP_NEW.begin(), KEEP_NEW.end(), key) == KEEP_NEW.end()) KEEP_NEW.push_back(key);
}

bool keep_unsaved() {
    if (!keep_records()) return false;
    std::lock_guard g(KEEP_NEW_LOCK);
    return uint64_t(KEEP_NEW.size()) != KEEP_SAVED.load(RELAXED);
}

// Writes the list (the earlier runs' and this run's, up to KEEP_MAX) if this
// run added to it: to a temporary name, renamed over it. The blob writer's
// thread, at the saves of the creations' list, and the end.
void keep_save() {
    if (!keep_records()) return;
    const auto dir = blobs_dir();
    if (!dir) return;
    std::vector<std::string> fresh;
    {
        std::lock_guard g(KEEP_NEW_LOCK);
        fresh = KEEP_NEW;
    }
    if (uint64_t(fresh.size()) == KEEP_SAVED.load(RELAXED)) return;
    std::vector<std::string> keys(keep_listed().begin(), keep_listed().end());
    std::sort(keys.begin(), keys.end());
    keys.insert(keys.end(), fresh.begin(), fresh.end());
    if (keys.size() > KEEP_MAX) keys.resize(KEEP_MAX);
    std::string text;
    for (size_t i = 0; i < keys.size(); i++) {
        if (i) text += '\n';
        text += keys[i];
    }
    text += '\n';
    const auto path = *dir / KEEP_FILE;
    auto tmp = path;
    tmp.replace_extension("tmp");
    std::string error;
    if (write_file(tmp, {std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(text.data()), text.size())}, error) &&
        rename_file(tmp, path, error)) {
        KEEP_SAVED.store(fresh.size(), RELAXED);
        logf(Level::Debug, KEEP_TARGET, "keep drawn pipelines: the list of drawn pipelines is written listed={} new_this_run={}",
             keys.size(), fresh.size());
    } else {
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        logf(Level::Warn, KEEP_TARGET, "keep drawn pipelines: the list of drawn pipelines is not written error={}", error);
    }
}

void keep_made_on_title(const std::string& key, bool warmed, Clock::duration took, uint64_t bytes) {
    if (keep_mode() == KeepMode::Off) return;
    ON_TITLE.add(took);
    ON_TITLE_BYTES.fetch_add(bytes, RELAXED);
    if (warmed) ON_TITLE_WARMED.add(took);
    if (keep_named(key)) ON_TITLE_LISTED.add(took);
}

void keep_kept(uint64_t bytes) {
    KEEP_KEPT.fetch_add(1, RELAXED);
    KEEP_KEPT_BYTES.fetch_add(bytes, RELAXED);
}

void keep_released(const std::string& key) {
    if (keep_named(key)) LISTED_RELEASED.fetch_add(1, RELAXED);
}

void keep_say(std::string_view at) {
    const KeepMode mode = keep_mode();
    if (mode == KeepMode::Off) return;
    const uint64_t n = ON_TITLE.v[0].load(RELAXED);
    const uint64_t mean = n == 0 ? 0 : ON_TITLE_BYTES.load(RELAXED) / n;
    size_t fresh;
    {
        std::lock_guard g(KEEP_NEW_LOCK);
        fresh = KEEP_NEW.size();
    }
    logf(Level::Info, KEEP_TARGET,
         "keep drawn pipelines (VICIOUS_KEEP_DRAWN): graphics pipelines made at a first draw on the title thread that "
         "asked (all, those released after the warm, those the list named), those the warm kept for the list and "
         "their blobs' MB (about what they hold resident), listed ones released, and the list times the mean blob of "
         "first-draw makes at={} mode={} listed_from_earlier_runs={} new_drawn_this_run={} "
         "first_draw_makes_on_title_threads={} of_them_released_after_warm={} of_them_listed={} kept_at_warm={} "
         "kept_blob_mb={:.1f} listed_but_released={} estimate_listed_set_mb={:.0f}",
         debug_str(at), keep_mode_name(mode), keep_listed().size(), fresh, ON_TITLE.text(), ON_TITLE_WARMED.text(),
         ON_TITLE_LISTED.text(), KEEP_KEPT.load(RELAXED), double(KEEP_KEPT_BYTES.load(RELAXED)) / 1e6,
         LISTED_RELEASED.load(RELAXED), double(uint64_t(keep_listed().size()) * mean) / 1e6);
}

// ---- bulk: the layer's bulk workers kept off a hybrid host's fast cores (VICIOUS_BULK_CORES) ----
//
// The pipeline makers and the blob writer, by VICIOUS_BULK_CORES (off unset;
// report, 1, after_warm). The same rule as vicious-hle's placement, which
// binds the storage workers: the fast cores are those of the highest
// efficiency class, the slow ones all others within the process's
// processors; a host whose cores are all of one class binds nothing.

std::atomic<bool> BULK_WARM_OVER{false};

namespace {

enum class BulkMode { Off, Report, On, AfterWarm };

const char* bulk_mode_name(BulkMode m) {
    switch (m) {
        case BulkMode::Off: return "Off";
        case BulkMode::Report: return "Report";
        case BulkMode::On: return "On";
        default: return "AfterWarm";
    }
}

BulkMode bulk_mode() {
    static const BulkMode mode = [] {
        if (!env_set("VICIOUS_BULK_CORES")) return BulkMode::Off;
        const std::string value(trim(env("VICIOUS_BULK_CORES")));
        if (value.empty() || value == "0") return BulkMode::Off;
        if (value == "report") return BulkMode::Report;
        if (value == "1") return BulkMode::On;
        if (value == "after_warm") return BulkMode::AfterWarm;
        logf(Level::Warn, BULK_TARGET, "bulk cores: VICIOUS_BULK_CORES={} is none of report, 1 and after_warm; off", value);
        return BulkMode::Off;
    }();
    return mode;
}

// The slow cores of a hybrid host within the process's processors, or none
// (not hybrid, more than one group, or nothing left).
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
        // Each core's entry: relationship and size, flags at 8, efficiency
        // class at 9, the group count at 30, the group's mask at 32 and its
        // number at 40.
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

}  // namespace

void bulk_pool(const char* pool, size_t threads) {
    const BulkMode mode = bulk_mode();
    if (mode == BulkMode::Off) return;
    if (const auto mask = slow_cores()) {
        logf(Level::Info, BULK_TARGET,
             "bulk cores (VICIOUS_BULK_CORES): this pool's workers {} to the slow cores pool={} threads={} mode={} mask={:#x}",
             mode == BulkMode::Report ? "would be bound (report: nothing bound)" : "are bound", debug_str(pool), threads,
             bulk_mode_name(mode), *mask);
    } else {
        logf(Level::Info, BULK_TARGET,
             "bulk cores (VICIOUS_BULK_CORES): the host has no slow cores apart from its fast ones (not hybrid); nothing "
             "is bound pool={} threads={} mode={}",
             debug_str(pool), threads, bulk_mode_name(mode));
    }
}

void bulk_thread(const char* pool) {
    thread_local bool done = false;
    if (done) return;
    const BulkMode mode = bulk_mode();
    const auto mask = slow_cores();
    if (!mask || !(mode == BulkMode::On || mode == BulkMode::AfterWarm)) {
        done = true;
        return;
    }
    if (mode == BulkMode::AfterWarm && !BULK_WARM_OVER.load(RELAXED)) return;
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

}  // namespace vicious::gpu::pipeline
