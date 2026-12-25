// The room NVIDIA's driver has for shader code (VICIOUS_SHADER_HEAP_GUARD).
//
// The driver keeps the machine code of the pipelines in use in one room of 512
// MB, or of 1 GB where its profile for this program says so (nvprofile.cpp).
// A pipeline goes in with its first draw and stays as long as its state
// object lives; the first frame that needs more than the room loses the card.
//
// So the pipelines drawn with are kept in a book, with the bytes of their code
// and when each was last on a list. Under 80 % of the room nothing happens.
// Past it those not drawn with for over a minute let their state go, the
// longest idle first, down to 70 %. A draw that wants one again makes it from
// its blob and waits for it, as for any pipeline: none is left out.
//
// VICIOUS_SHADER_HEAP_GUARD: 0, off; a number, the room in MB (to try it out
// where the room is large).
#include "gpu/pipeline/shared.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <functional>
#include <unordered_set>

#include "bridge/gpupresent.h"

namespace vicious::gpu::pipeline {
namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::make";
using Clock = std::chrono::steady_clock;

// For one just compiled, whose blob is not read back here: the usual size.
constexpr uint64_t USUAL_CODE = 40 << 10;
// code_room_tick's calls, one every 256 frames: 8 to 10 seconds.
constexpr uint32_t IDLE_TICKS = 8;
// What was let go stands this many ticks before it is freed: until then a
// thread may hold the address it was given just before.
constexpr uint32_t STANDS_TICKS = 2;

std::atomic<uint32_t> TICK{1};
// The book, and the coming and going of the states. (Never destroyed: the
// last pipelines may end after them.)
std::mutex& ROOM_LOCK = *new std::mutex;
std::unordered_set<const HostPipeline*>& BOOK = *new std::unordered_set<const HostPipeline*>;
std::vector<std::pair<const HostPipeline*, uint32_t>>& GOING = *new std::vector<std::pair<const HostPipeline*, uint32_t>>;
uint64_t CODE = 0, LET_GO = 0, CAME_BACK = 0, LONGEST_US = 0;

uint64_t code_of(const HostPipeline& p) { return p.code ? p.code : USUAL_CODE; }

// The room in bytes; 0: none known, or not looked after.
uint64_t room() {
    static const int64_t set = [] {
        const std::string text = env("VICIOUS_SHADER_HEAP_GUARD");
        int64_t mb = -1;
        std::from_chars(text.data(), text.data() + text.size(), mb);
        return mb;
    }();
    return set >= 0 ? uint64_t(set) << 20 : vicious_gpu_nvprofile_code_room();
}

// `p`'s state was let go: made again, or still there. Null only where it
// cannot be made any more.
ID3D12PipelineState* come_back(const HostPipeline& p) {
    const auto there = [&]() -> ID3D12PipelineState* {
        if (!p.pso) return nullptr;
        if (p.gone.exchange(false, std::memory_order_acq_rel)) {
            CODE += code_of(p);
            CAME_BACK += 1;
            std::erase_if(GOING, [&](const auto& g) { return g.first == &p; });
        }
        return p.pso.get();
    };
    {
        std::lock_guard g(ROOM_LOCK);
        if (ID3D12PipelineState* pso = there()) return pso;
    }
    const auto began = Clock::now();
    for (int tries = 0; tries < 100; ++tries) {
        if (tries != 0) Sleep(10);
        std::unique_ptr<HostPipeline> again;
        try {
            again = HostPipeline::make(p.of->shaders, p.of->state(), p.of->base != nullptr);
        } catch (const std::exception&) {
            // (No memory for it now: once more.)
        }
        std::lock_guard g(ROOM_LOCK);
        if (!p.pso && again && again->pso) {
            p.pso = std::move(again->pso);
            p.set.store(FirstSet::None, std::memory_order_release);
        }
        if (ID3D12PipelineState* pso = there()) {
            LONGEST_US = std::max(LONGEST_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                                           Clock::now() - began).count()));
            return pso;
        }
    }
    logf(Level::Error, TARGET, "pipelines: one let go could not be made again, its draw is left out shaders={}", p.name);
    return nullptr;
}

}  // namespace

HostPipeline::~HostPipeline() {
    if (!drawn.load(std::memory_order_relaxed)) return;
    std::lock_guard g(ROOM_LOCK);
    if (BOOK.erase(this) == 0) return;
    if (!gone.load(std::memory_order_relaxed)) CODE -= std::min(CODE, code_of(*this));
    std::erase_if(GOING, [&](const auto& g) { return g.first == this; });
}

ID3D12PipelineState* HostPipeline::in_use() const {
    const uint32_t now = TICK.load(std::memory_order_relaxed);
    if (last.load(std::memory_order_relaxed) != now) last.store(now, std::memory_order_relaxed);
    if (gone.load(std::memory_order_acquire)) [[unlikely]]
        return come_back(*this);
    return pso.get();
}

void drawn_first(const HostPipeline& p) {
    std::lock_guard g(ROOM_LOCK);
    if (BOOK.insert(&p).second) CODE += code_of(p);
}

void code_room_say(std::string_view at) {
    std::lock_guard g(ROOM_LOCK);
    logf(Level::Info, TARGET,
         "pipelines: drawn with at={} pipelines={} code_mb={} driver_room_mb={} let_go={} made_again={} longest_us={}",
         debug_str(at), BOOK.size(), CODE >> 20, room() >> 20, LET_GO, CAME_BACK, LONGEST_US);
}

void code_room_tick() {
    const uint32_t now = TICK.fetch_add(1, std::memory_order_relaxed) + 1;
    // (Freed with the lock given back.)
    std::vector<resource::Com<ID3D12PipelineState>> freed;
    std::lock_guard g(ROOM_LOCK);
    std::erase_if(GOING, [&](const auto& going) {
        if (now - going.second < STANDS_TICKS) return false;
        freed.push_back(std::move(going.first->pso));
        return true;
    });
    const uint64_t most = room();
    if (most == 0 || CODE < most / 5 * 4) return;
    std::vector<std::pair<uint32_t, const HostPipeline*>> idle;
    for (const HostPipeline* p : BOOK) {
        const uint32_t since = now - p->last.load(std::memory_order_relaxed);
        // (One made without its description at hand stays.)
        if (since >= IDLE_TICKS && p->of && !p->gone.load(std::memory_order_relaxed)) idle.emplace_back(since, p);
    }
    std::sort(idle.begin(), idle.end(), std::greater<>());
    const uint64_t before = CODE;
    size_t n = 0;
    for (const auto& [since, p] : idle) {
        if (CODE <= most / 10 * 7) break;
        p->gone.store(true, std::memory_order_release);
        GOING.emplace_back(p, now);
        CODE -= std::min(CODE, code_of(*p));
        n += 1;
    }
    LET_GO += n;
    if (n != 0 || std::has_single_bit(now))
        logf(n != 0 ? Level::Info : Level::Warn, TARGET,
             "pipelines: the code of those drawn with took {} MB of the NVIDIA driver's {} MB; {} not used for a minute "
             "let go, {} MB now so_far={} made_again={} longest_us={}",
             before >> 20, most >> 20, n, CODE >> 20, LET_GO, CAME_BACK, LONGEST_US);
}

}  // namespace vicious::gpu::pipeline

void vicious_gpu_pipeline_code_room_tick(void) { vicious::gpu::pipeline::code_room_tick(); }
