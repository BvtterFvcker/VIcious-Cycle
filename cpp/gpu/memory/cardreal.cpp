// What is on the card, as Windows counts it: what other programs hold of its
// memory, and what of ours lies there (DXGI's figure for us counts what the
// system moved out to the PC's memory too). Two of the system's performance
// counters, read once a second on a thread of its own: opening them takes most
// of a second, a reading some 60 us.
//
// The budget (cardmem.cpp) is the card's own memory less what others hold, so
// a limit picked for an empty card does not run into a browser's memory.
//
// A spill: more than SPILLED of what DXGI counts for us does not lie on the
// card, twice in a row. The card reads that over the bus, and it does not come
// back by itself while no room is left for it. So for as long as it lasts the
// textures' line lies lower by a reserve (Figures::target), and each second the
// heaps are ranked anew, so that what must stay comes back into the room first.
// One that stands SPILL_MOST_S is taken for what the game needs here: that much
// off the card counts as usual from then on.

#include <pdh.h>
#include <pdhmsg.h>

#include <system_error>
#include <thread>

#include "gpu/memory/shared.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::cardmem";

// What others hold counts as changed once it is off by MOVED for MOVED_LOOKS
// in a row (a window opened, not a moment's peak).
constexpr uint64_t MOVED = 128ull << 20;
constexpr uint32_t MOVED_LOOKS = 3;
// Others' share worth a line in the log.
constexpr uint64_t SAID_STEP = 512ull << 20;

constexpr uint64_t SPILLED = 128ull << 20, SPILL_OVER = 32ull << 20;
constexpr uint32_t SPILL_LOOKS = 2, SPILL_MOST_S = 40;

std::atomic<uint64_t> g_others{0}, g_ours{0}, g_spilled{0};

// The spill's state, stepped at each reading: `counted` ours by DXGI, `lies`
// on the card. (Behind another window it is Windows' doing, and no spill.)
struct Spill {
    uint64_t usual = 0;
    uint32_t looks = 0, stood_s = 0;
    uint64_t times = 0;

    void step(uint64_t counted, uint64_t lies) {
        const uint64_t off = counted > lies ? counted - lies : 0;
        const uint64_t was = g_spilled.load(std::memory_order_relaxed);
        if (was == 0) {
            looks = off > usual + SPILLED && game_in_front() ? looks + 1 : 0;
            if (looks < SPILL_LOOKS) return;
            looks = stood_s = 0;
            g_spilled.store(off - usual, std::memory_order_relaxed);
            if (++times <= 8 || times % 32 == 0)
                logf(Level::Warn, TARGET,
                     "card memory: {} MB of ours were moved off the card ({} MB counted, {} MB on it): room is made for "
                     "them (time {} of the run)",
                     (off - usual) >> 20, counted >> 20, lies >> 20, times);
        } else if (off <= usual + SPILL_OVER || ++stood_s >= SPILL_MOST_S) {
            if (off > usual + SPILL_OVER) usual = off;
            g_spilled.store(0, std::memory_order_relaxed);
            if (times <= 8 || times % 32 == 0)
                logf(Level::Info, TARGET, "card memory: back on the card after {} s ({} MB still off it)", stood_s,
                     off >> 20);
        } else {
            g_spilled.store(off - usual, std::memory_order_relaxed);
        }
        card_event(VICIOUS_GPU_CARD_ROOM_AGAIN);
    }
};

struct Counters {
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER all = nullptr, ours = nullptr;

    bool open(LUID luid) {
        if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS) return false;
        const std::wstring card =
            std::format(L"luid_0x{:08X}_0x{:08X}_phys_0", uint32_t(luid.HighPart), uint32_t(luid.LowPart));
        const std::wstring whole = L"\\GPU Adapter Memory(" + card + L")\\Dedicated Usage";
        const std::wstring own =
            std::format(L"\\GPU Process Memory(pid_{}_{})\\Local Usage", GetCurrentProcessId(), card);
        return PdhAddEnglishCounterW(query, whole.c_str(), 0, &all) == ERROR_SUCCESS &&
               PdhAddEnglishCounterW(query, own.c_str(), 0, &ours) == ERROR_SUCCESS;
    }
    static std::optional<uint64_t> value(PDH_HCOUNTER counter) {
        PDH_FMT_COUNTERVALUE v{};
        if (PdhGetFormattedCounterValue(counter, PDH_FMT_LARGE, nullptr, &v) != ERROR_SUCCESS ||
            (v.CStatus != PDH_CSTATUS_VALID_DATA && v.CStatus != PDH_CSTATUS_NEW_DATA) || v.largeValue < 0)
            return std::nullopt;
        return uint64_t(v.largeValue);
    }
};

void worker(LUID luid) {
    SetThreadDescription(GetCurrentThread(), L"vicious-card-real");
    Counters c;
    if (!c.open(luid)) {
        log(Level::Info, TARGET,
            "card memory: Windows' counters of what is on the card cannot be read; the budget goes without them");
        return;
    }
    uint32_t off = 0;
    uint64_t least = UINT64_MAX, said = 0;
    Spill spill;
    for (;; Sleep(1'000)) {
        if (PdhCollectQueryData(c.query) != ERROR_SUCCESS) continue;
        const auto all = Counters::value(c.all), ours = Counters::value(c.ours);
        if (!all || !ours) continue;
        g_ours.store(*ours, std::memory_order_relaxed);
        if (uint64_t v[4]; *ours != 0 && vicious_gpu_video_memory(v) != 0) spill.step(v[1], *ours);
        const uint64_t others = *all > *ours ? *all - *ours : 0;
        const uint64_t held = g_others.load(std::memory_order_relaxed);
        if ((others > held ? others - held : held - others) < MOVED) {
            off = 0;
            least = UINT64_MAX;
            continue;
        }
        // (The least of the looks: what they hold for good.)
        least = std::min(least, others);
        if (++off < MOVED_LOOKS) continue;
        g_others.store(least, std::memory_order_relaxed);
        if ((least > said ? least - said : said - least) >= SAID_STEP) {
            said = least;
            logf(Level::Info, TARGET, "card memory: other programs hold {} MB of the card", least >> 20);
        }
        off = 0;
        least = UINT64_MAX;
    }
}

}  // namespace

CardReal card_real() {
    static std::once_flag started;
    if (ID3D12Device* const device = host_device())
        std::call_once(started, [device] {
            try {
                std::thread(worker, device->GetAdapterLuid()).detach();
            } catch (const std::system_error&) {
                log(Level::Warn, TARGET, "card memory: no thread for Windows' counters; the budget goes without them");
            }
        });
    return {g_others.load(std::memory_order_relaxed), g_ours.load(std::memory_order_relaxed),
            g_spilled.load(std::memory_order_relaxed)};
}

}  // namespace vicious::gpu::memory
