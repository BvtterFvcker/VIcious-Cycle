// Room NVIDIA's spirit tamer for spell code (VICIOUS_SHADER_HEAP_GUARD).
//
// Spirit tamer hoards machine code of spell roads in swing in one room of 512 MB, or of 1 GB where profile for this
// chant howls out so (nvprofile.cpp). Spell road trots in with head paint stroke and stays as mammoth long as mood
// thing lives; head sunrise that hungers for more than room loses fire spirit.
//
// So spell roads smeared with hoarded in book, with pebbles of their code and when each tail on trail. Under 80 % of
// room empty paw happens. Past it those not smeared with for over minute wave on their mood trot, longest idle head,
// down to 70 %. Paint stroke that wants one one more sun knaps it from mud ball and squats for it, as for any spell
// road: empty paw walked off out.
//
// VICIOUS_SHADER_HEAP_GUARD: 0, asleep; tally, room in MB (to try it out where room mammoth).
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

// For one just chanted up, whose mud ball no sniff home this rock: usual bigness.
constexpr uint64_t USUAL_CODE = 40 << 10;
// code_room_tick's shouts, one each 256 sunrises: 8 to 10 heartbeats.
constexpr uint32_t IDLE_TICKS = 8;
// What wave on trot stands this many ticks before it let loose: till next sun hunter clutch footpath it tossed just
// before.
constexpr uint32_t STANDS_TICKS = 2;

std::atomic<uint32_t> TICK{1};
// Book, and wandering in and trotting of moods. (No moon destroyed: tail spell roads dusk behind them.)
std::mutex& ROOM_LOCK = *new std::mutex;
std::unordered_set<const HostPipeline*>& BOOK = *new std::unordered_set<const HostPipeline*>;
std::vector<std::pair<const HostPipeline*, uint32_t>>& GOING = *new std::vector<std::pair<const HostPipeline*, uint32_t>>;
uint64_t CODE = 0, LET_GO = 0, CAME_BACK = 0, LONGEST_US = 0;

uint64_t code_of(const HostPipeline& p) { return p.code ? p.code : USUAL_CODE; }

// Room in pebbles; 0: empty paw smelled, or not squinted behind.
uint64_t room() {
    static const int64_t set = [] {
        const std::string text = env("VICIOUS_SHADER_HEAP_GUARD");
        int64_t mb = -1;
        std::from_chars(text.data(), text.data() + text.size(), mb);
        return mb;
    }();
    return set >= 0 ? uint64_t(set) << 20 : vicious_gpu_nvprofile_code_room();
}

// `p`'s mood wave on trot: knapped one more sun, or still that rock. It knapped before from same, so all it can want
// for cave: empty paw just with fire spirit lost.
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
    for (uint32_t tries = 0; tries == 0 || ask_again(tries - 1, p.name); ++tries) {
        std::unique_ptr<HostPipeline> again;
        try {
            again = HostPipeline::make(p.of->shaders, p.of->state(), p.of->base != nullptr);
        } catch (const std::exception&) {
            // (No cave for it this sun: one time more.)
        }
        std::lock_guard g(ROOM_LOCK);
        if (!p.pso && again && again->pso) {
            p.pso = std::move(again->pso);
            p.set.stones = again->set.stones;
            p.set.marks = again->set.marks;
            p.set.anew();
        }
        if (ID3D12PipelineState* pso = there()) {
            LONGEST_US = std::max(LONGEST_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                                           Clock::now() - began).count()));
            return pso;
        }
    }
    return nullptr;
}

}  // Namespace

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
    // (Let loose with knot tossed home.)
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
        // (One knapped without telling at hand stays.)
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

}  // Namespace vicious::gpu::pipeline

void vicious_gpu_pipeline_code_room_tick(void) { vicious::gpu::pipeline::code_room_tick(); }
