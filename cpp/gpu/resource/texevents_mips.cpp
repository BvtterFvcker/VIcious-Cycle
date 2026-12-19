// Diagnostics: mip streaming followed per mip slot, and the title's
// stream-memory state, from the detours in `cpp\app\hooks.cpp`
// (`mip_counts`; `vicious_gpu::texevents::mips`). A mip slot is named by
// the title's index (the u16 at texinfo+6, an index into
// `g_tex_mip_slots`). Read in the title's code. A level here is a level
// count, as the title keeps them (more is finer; 0 none).
#ifdef VICIOUS_DIAGNOSTICS

#include <algorithm>
#include <deque>
#include <format>
#include <tuple>
#include <unordered_map>

#include "gpu/mirror/shared.h"
#include "gpu/resource/texevents.h"

namespace vicious::gpu::resource {

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;

// A load then a drop of a slot, or the reverse, this many frames apart or
// fewer, is a reversal.
constexpr uint64_t REVERSAL = 120;
// Events of a slot kept for its history.
constexpr size_t HISTORY = 12;

// The title's addresses (absolute) the counts read, once the detours are
// placed.
std::atomic<bool> g_hooked{false};
vicious_gpu_texevents_mip_globals g_at{};

const vicious_gpu_texevents_mip_globals* globals() { return g_hooked.load(std::memory_order_acquire) ? &g_at : nullptr; }

// A title value at `at` (a title address of a live `T`).
template <typename T>
T title_read(size_t at) {
    return *reinterpret_cast<const volatile T*>(at);
}

struct MipSlotNow {
    size_t texture;
    uint8_t requested, queued, resident;
};

// A slot's (texture, requested +12, last queued +13, resident +14).
std::optional<MipSlotNow> slot_now(const vicious_gpu_texevents_mip_globals& at, uint16_t index) {
    const size_t base = title_read<size_t>(at.slots);
    if (base == 0) return std::nullopt;
    const size_t s = base + 16 * size_t(index);
    return MipSlotNow{title_read<size_t>(s), title_read<uint8_t>(s + 12), title_read<uint8_t>(s + 13),
                      title_read<uint8_t>(s + 14)};
}

struct MipHistory {
    uint64_t frame;
    char what;
    uint8_t level;
};

struct MipSlot {
    // (frame, event): `+n` / `-n` a swap-in to n levels (a load, a drop),
    // `=n` one with no change, `?n` asked for n.
    std::deque<MipHistory> history;
    // The last swap-in's level, its direction (1 load, -1 drop) and frame.
    std::optional<uint8_t> level;
    int8_t direction = 0;
    uint64_t changed = 0;
    // Since the last line: swap-ins, reversals; since the start: reversals.
    uint32_t swaps = 0;
    uint32_t reversals = 0;
    uint64_t reversals_all = 0;
    // The texture's width, height, format (the title's code) and levels,
    // from its `rage_tex_desc` at the last swap-in.
    std::tuple<uint16_t, uint16_t, uint8_t, uint8_t> shape{};

    void note(uint64_t frame, char what, uint8_t to_level) {
        if (history.size() == HISTORY) history.pop_front();
        history.push_back(MipHistory{frame, what, to_level});
    }
};

std::mutex g_slots_lock;
std::unordered_map<uint16_t, MipSlot> g_slots;

template <typename F>
auto with_slot(uint16_t index, F&& f) {
    std::lock_guard g(g_slots_lock);
    return f(g_slots[index]);
}

// Counts since the last line.
enum MipCount : size_t {
    // `tex_mip_job_add_entry_q`: asked; added, refused for the job's pages,
    // refused for its ring; asks for more levels than the slot's last
    // queued, for fewer.
    MIP_ASKED,
    MIP_ADDED,
    MIP_ASK_PAGES,
    MIP_ASK_RING,
    MIP_ASK_MORE,
    MIP_ASK_FEWER,
    // `tex_mip_request_eligible_q`: calls; refusals unforced by the
    // fresh-load limit, the entry limit, the page limit, one job per
    // texture; refusals with force (one job per texture).
    MIP_ELIGIBLE,
    MIP_REFUSED_FRESH,
    MIP_REFUSED_ENTRIES,
    MIP_REFUSED_PAGES,
    MIP_REFUSED_ONE_JOB,
    MIP_REFUSED_FORCED,
    // Swap-ins: loads, drops, no change.
    MIP_LOADS,
    MIP_DROPS,
    MIP_SAME,
    // Reversals of a slot.
    MIP_REVERSALS,
    // `tex_stream_budget_lower_caps`: calls with a shortfall, the
    // shortfall's bytes, the bytes the lowered caps save.
    MIP_LOWER_CALLS,
    MIP_LOWER_SHORTFALL,
    MIP_LOWER_SAVED,
    // `tex_stream_handle_release` of a live handle inside
    // `tex_stream_records_expire_q` (a record timed out); elsewhere;
    // `tex_stream_record_init_q` calls (records made).
    MIP_EXPIRED,
    MIP_RELEASED_ELSEWHERE,
    MIP_RECORDS_MADE,
    // `tex_stream_owner_set_band` changes: to a finer band, to a coarser
    // one (band 4, none, the coarsest).
    MIP_BAND_FINER,
    MIP_BAND_COARSER,
    // Frames sampled; of them with the starved byte set, with pressure.
    MIP_FRAMES,
    MIP_STARVED_FRAMES,
    MIP_PRESSURE_FRAMES,
    MIP_COUNT,
};

std::array<std::atomic<uint64_t>, MIP_COUNT> g_counts{};
// The frame step's least and most over the frames sampled.
std::atomic<uint64_t> g_step_least{UINT64_MAX};
std::atomic<uint64_t> g_step_most{0};
// Frames sampled in which the title's speed was at or over the one it
// lowers rising bands from, with the byte that lets it set; and the
// greatest speed sampled, in thousandths.
std::array<std::atomic<uint64_t>, 2> g_at_speed{};

void count(MipCount n, uint64_t v) { g_counts[n].fetch_add(v, RELAXED); }

void atomic_most(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(RELAXED);
    while (was < v && !a.compare_exchange_weak(was, v, RELAXED)) {
    }
}

void atomic_least(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(RELAXED);
    while (was > v && !a.compare_exchange_weak(was, v, RELAXED)) {
    }
}

// The calling thread is inside `tex_stream_records_expire_q` (nested).
thread_local uint32_t t_expiring = 0;

}  // namespace

// The detours are placed; `at` the title's addresses.
void texevents_mips_hooked(const vicious_gpu_texevents_mip_globals& at) {
    // (The first one stands.)
    static std::mutex once;
    std::lock_guard g(once);
    if (g_hooked.load(std::memory_order_acquire)) return;
    g_at = at;
    g_hooked.store(true, std::memory_order_release);
}

// `tex_mip_job_add_entry_q(job, texinfo, target, prio)` returned `outcome`;
// `queued` is the slot's +13 byte before the call.
void texevents_mips_asked(size_t texinfo, uint8_t target, uint8_t queued, uint32_t outcome) {
    count(MIP_ASKED, 1);
    count(outcome == 0 ? MIP_ADDED : outcome == 1 ? MIP_ASK_PAGES : MIP_ASK_RING, 1);
    if (target > queued)
        count(MIP_ASK_MORE, 1);
    else if (target < queued)
        count(MIP_ASK_FEWER, 1);
    // (The title's texinfo, alive through its own call.)
    const uint16_t index = title_read<uint16_t>(texinfo + 6);
    const uint64_t frame = mirror::frame_current();
    with_slot(index, [&](MipSlot& s) { s.note(frame, '?', target); });
}

// The slot's +13 byte (last queued), before `tex_mip_job_add_entry_q`.
uint8_t texevents_mips_queued(size_t texinfo) {
    const vicious_gpu_texevents_mip_globals* at = globals();
    if (!at) return 0;
    const uint16_t index = title_read<uint16_t>(texinfo + 6);
    std::optional<MipSlotNow> s = slot_now(*at, index);
    return s ? s->queued : 0;
}

// `tex_mip_request_eligible_q(class, slot, job, target, force)` returned
// `passed`.
void texevents_mips_eligible(uint32_t cls, uint16_t index, size_t job, uint8_t target, bool force, bool passed) {
    count(MIP_ELIGIBLE, 1);
    if (passed) return;
    if (force) {
        count(MIP_REFUSED_FORCED, 1);
        return;
    }
    const vicious_gpu_texevents_mip_globals* at = globals();
    if (!at) return;
    // (The title's job, classes and limits, as the function read them.)
    const uint32_t fresh_n = title_read<uint32_t>(job + 0x90);
    const uint32_t entries = title_read<uint32_t>(job + 0x70);
    const uint32_t pages = title_read<uint32_t>(job + 0x74);
    const std::array<uint32_t, 3> limits = {title_read<uint32_t>(at->limits), title_read<uint32_t>(at->limits + 4),
                                            title_read<uint32_t>(at->limits + 8)};
    const uint32_t n = (title_read<uint32_t>(at->classes + 56 * (size_t(cls) & 0xFFF) + 4) >> 24) & 7;
    std::optional<MipSlotNow> s = slot_now(*at, index);
    const uint8_t requested = s ? s->requested : 0;
    MipCount why;
    if ((requested == 0 || n >= uint32_t(target)) && fresh_n >= limits[0])
        why = MIP_REFUSED_FRESH;
    else if (entries >= limits[1])
        why = MIP_REFUSED_ENTRIES;
    else if (pages > limits[2])
        why = MIP_REFUSED_PAGES;
    else
        why = MIP_REFUSED_ONE_JOB;
    count(why, 1);
}

// `tex_mip_swap_in_levels(texinfo, entry)` returned: the slot's texture took
// `wanted` levels.
void texevents_mips_swapped(size_t texinfo, uint8_t wanted) {
    const vicious_gpu_texevents_mip_globals* at = globals();
    if (!at) return;
    const uint16_t index = title_read<uint16_t>(texinfo + 6);
    std::optional<MipSlotNow> now = slot_now(*at, index);
    if (!now) return;
    // The slot's texture object (checked non-null), whose `rage_tex_desc`
    // is at +0x38.
    std::optional<std::tuple<uint16_t, uint16_t, uint8_t, uint8_t>> shape;
    if (now->texture != 0) {
        const size_t d = now->texture + 0x38;
        shape = std::tuple{title_read<uint16_t>(d), title_read<uint16_t>(d + 2), title_read<uint8_t>(d + 7),
                           title_read<uint8_t>(d + 10)};
    }
    const uint64_t frame = mirror::frame_current();
    const bool reversed = with_slot(index, [&](MipSlot& s) {
        if (shape) s.shape = *shape;
        s.swaps += 1;
        int8_t direction = 0;
        if (s.level && wanted > *s.level) direction = 1;
        if (s.level && wanted < *s.level) direction = -1;
        s.note(frame, "-=+"[direction + 1], wanted);
        s.level = wanted;
        if (direction == 0) {
            count(MIP_SAME, 1);
            return false;
        }
        count(direction > 0 ? MIP_LOADS : MIP_DROPS, 1);
        const bool back = s.direction == -direction && (frame > s.changed ? frame - s.changed : 0) <= REVERSAL;
        if (back) {
            s.reversals += 1;
            s.reversals_all += 1;
        }
        s.direction = direction;
        s.changed = frame;
        return back;
    });
    if (reversed) count(MIP_REVERSALS, 1);
}

// `tex_stream_budget_lower_caps(&saved, shortfall, lo, hi)`: `saved` moved
// by `delta` bytes.
void texevents_mips_lowered(int64_t shortfall, int64_t delta) {
    if (shortfall == 0) return;
    auto magnitude = [](int64_t v) { return v < 0 ? uint64_t(0) - uint64_t(v) : uint64_t(v); };
    count(MIP_LOWER_CALLS, 1);
    count(MIP_LOWER_SHORTFALL, magnitude(shortfall));
    count(MIP_LOWER_SAVED, magnitude(delta));
}

// The calling thread enters (true) or leaves `tex_stream_records_expire_q`.
void texevents_mips_expiring(bool entering) {
    if (entering)
        t_expiring += 1;
    else if (t_expiring > 0)
        t_expiring -= 1;
}

// `tex_stream_handle_release(handle)` of a live handle.
void texevents_mips_released() { count(t_expiring > 0 ? MIP_EXPIRED : MIP_RELEASED_ELSEWHERE, 1); }

// `tex_stream_record_init_q` was called.
void texevents_mips_record_made() { count(MIP_RECORDS_MADE, 1); }

// `tex_stream_owner_set_band(owner, band)` from band `old` (bands 0..3, 3
// the finest; 4 none).
void texevents_mips_band_set(uint8_t old, uint8_t band) {
    auto rank = [](uint8_t b) { return b >= 4 ? -1 : int32_t(b); };
    if (rank(band) > rank(old)) count(MIP_BAND_FINER, 1);
    if (rank(band) < rank(old)) count(MIP_BAND_COARSER, 1);
}

// Once a frame (the frame's first drain of the texture events): the starved
// and pressure bytes and the frame step, sampled.
void texevents_mips_frame() {
    const vicious_gpu_texevents_mip_globals* at = globals();
    if (!at) return;
    const uint8_t starved = title_read<uint8_t>(at->starved);
    const uint8_t pressure = title_read<uint8_t>(at->pressure);
    const uint32_t step = title_read<uint32_t>(at->step);
    count(MIP_FRAMES, 1);
    count(MIP_STARVED_FRAMES, starved != 0 ? 1 : 0);
    count(MIP_PRESSURE_FRAMES, pressure != 0 ? 1 : 0);
    atomic_least(g_step_least, step);
    atomic_most(g_step_most, step);
    const float speed = title_read<float>(at->motion + 0x10);
    const uint8_t lets = title_read<uint8_t>(at->motion + 0x1D);
    const float from = title_read<float>(at->motion + 0x30);
    g_at_speed[0].fetch_add(lets == 1 && speed >= from ? 1 : 0, RELAXED);
    // (A NaN speed counts as 0.)
    atomic_most(g_at_speed[1], speed > 0.0f && speed < 1.0e15f ? uint64_t(speed * 1000.0f) : 0);
}

// The lines, at each report.
void texevents_mips_report(double frames) {
    const vicious_gpu_texevents_mip_globals* at = globals();
    if (!at) return;
    std::array<uint64_t, MIP_COUNT> c{};
    for (size_t i = 0; i < MIP_COUNT; i++) c[i] = g_counts[i].exchange(0, RELAXED);
    auto per = [&](MipCount n) { return double(c[n]) / frames; };
    const std::array<uint64_t, 2> step = {g_step_least.exchange(UINT64_MAX, RELAXED), g_step_most.exchange(0, RELAXED)};
    const uint8_t starved = title_read<uint8_t>(at->starved);
    const uint8_t pressure = title_read<uint8_t>(at->pressure);
    const uint64_t reserve = title_read<uint64_t>(at->reserve);
    const uint64_t used = title_read<uint64_t>(at->used);
    const uint64_t budget = title_read<uint64_t>(at->budget);
    const uint32_t step_now = title_read<uint32_t>(at->step);
    auto mb = [](uint64_t b) { return double(b) / double(1 << 20); };
    struct Top {
        uint16_t index;
        uint32_t reversals;
        uint64_t all;
        std::tuple<uint16_t, uint16_t, uint8_t, uint8_t> shape;
        std::string history;
    };
    size_t changed = 0, reversing = 0;
    uint64_t reversals = 0;
    std::vector<Top> top;
    {
        std::lock_guard g(g_slots_lock);
        for (auto& [i, s] : g_slots) {
            if (s.swaps > 0) changed++;
            if (s.reversals > 0) {
                reversing++;
                reversals += s.reversals;
                std::string history;
                for (const MipHistory& h : s.history) {
                    if (!history.empty()) history += ' ';
                    history += std::format("{}{}@{}", h.what, h.level, h.frame);
                }
                top.push_back(Top{i, s.reversals, s.reversals_all, s.shape, std::move(history)});
            }
        }
        for (auto& [i, s] : g_slots) {
            s.swaps = 0;
            s.reversals = 0;
        }
    }
    std::sort(top.begin(), top.end(), [](const Top& a, const Top& b) {
        if (a.reversals != b.reversals) return a.reversals > b.reversals;
        if (a.all != b.all) return a.all > b.all;
        return a.index < b.index;
    });
    logf(Level::Debug, TEXEVENTS_MIPS_TARGET, "  mip slots: changed {} (swap-ins per frame: loads {:.1f}, drops {:.1f}, no change {:.1f}); "
                                              "reversed within {} frames {} slots, {} times; asks per frame {:.1f} (added {:.1f}, refused for the "
                                              "job's pages {:.2f}, its ring {:.2f}; for more levels than last queued {:.1f}, fewer {:.1f}); "
                                              "eligibility per frame {:.1f}, refused unforced by the fresh-load limit {:.2f}, the entry limit "
                                              "{:.2f}, the page limit {:.2f}, one job per texture {:.2f}, forced {:.2f}", changed, per(MIP_LOADS), per(MIP_DROPS), per(MIP_SAME),
         REVERSAL, reversing, reversals, per(MIP_ASKED), per(MIP_ADDED), per(MIP_ASK_PAGES), per(MIP_ASK_RING),
         per(MIP_ASK_MORE), per(MIP_ASK_FEWER), per(MIP_ELIGIBLE), per(MIP_REFUSED_FRESH), per(MIP_REFUSED_ENTRIES),
         per(MIP_REFUSED_PAGES), per(MIP_REFUSED_ONE_JOB), per(MIP_REFUSED_FORCED));
    const std::array<float, 2> view = {title_read<float>(at->view), title_read<float>(at->view + 4)};
    const std::array<float, 4> scales = {title_read<float>(at->scales), title_read<float>(at->scales + 4),
                                         title_read<float>(at->scales + 8), title_read<float>(at->scales + 12)};
    const float bias = title_read<float>(at->mip_bias);
    const uint32_t width = title_read<uint32_t>(at->view + 8);
    logf(Level::Debug, TEXEVENTS_MIPS_TARGET, "  mip stream scales, as the title holds them now: viewport {} wide, aspect {:.3f}, field of view "
                                              "{:.2f}; projected scale {:.4f} against {:.4f} at 3840x2160 (the scan's distance scale {:.3f}); the "
                                              "samplers' global mip bias {:.3f}, so the bands' scale {:.3f}; the title's speed at or over the one "
                                              "it lowers rising bands from ({:.2f}) in {} of {} frames, the greatest {:.2f}", width, view[1], view[0], scales[1], scales[0],
         scales[0] != 0.0f ? scales[1] / scales[0] : 0.0f, bias, scales[3], title_read<float>(at->motion + 0x30),
         g_at_speed[0].exchange(0, RELAXED), c[MIP_FRAMES], double(g_at_speed[1].exchange(0, RELAXED)) / 1000.0);
    logf(Level::Debug, TEXEVENTS_MIPS_TARGET, "  mip stream memory: starved now {}, in {} of {} frames; pressure now {}, in {} frames; reserve "
                                              "{:.1f} MB; pool used {:.1f} MB of a budget of {:.1f} MB; frame step {} ms (least {}, most {}); "
                                              "budget lowering per frame {:.2f} calls, shortfall {:.2f} MB, saved {:.2f} MB; records timed out per "
                                              "frame {:.1f}, other handle releases {:.1f}, records made {:.1f}; owner band changes per frame finer "
                                              "{:.1f}, coarser {:.1f}", starved, c[MIP_STARVED_FRAMES], c[MIP_FRAMES], pressure,
         c[MIP_PRESSURE_FRAMES], mb(reserve), mb(used), mb(budget), step_now,
         step[0] == UINT64_MAX ? uint64_t(0) : step[0], step[1], per(MIP_LOWER_CALLS),
         mb(c[MIP_LOWER_SHORTFALL]) / frames, mb(c[MIP_LOWER_SAVED]) / frames, per(MIP_EXPIRED),
         per(MIP_RELEASED_ELSEWHERE), per(MIP_RECORDS_MADE), per(MIP_BAND_FINER), per(MIP_BAND_COARSER));
    for (size_t k = 0; k < top.size() && k < 16; k++) {
        const Top& t = top[k];
        const auto [w, h, format, levels] = t.shape;
        logf(Level::Debug, TEXEVENTS_MIPS_TARGET, "  mip slot {} reversed {} times ({} since the start): {}x{} format {} {} levels; last events (+n "
                                                  "load to n levels, -n drop, =n no change, ?n asked, @frame) {}", t.index, t.reversals, t.all, w, h, format, levels,
             t.history);
    }
}

}  // namespace vicious::gpu::resource

#endif
