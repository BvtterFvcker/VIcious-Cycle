// Diagnostics: what recording a draw's table entries costs, per frame
// (`drawstat_line`). Counted on the recording thread with no shared write
// (a thread's counts join the totals every 256 counts, `drawstat_flush`:
// a list's tables are given back on another thread); times are processor
// ticks, two reads a span, so that the counting does not show in the frame
// time.
#ifdef VICIOUS_DIAGNOSTICS

#include <charconv>
#include <chrono>
#include <format>
#include <numeric>
#include <string>

#include "bridge/translator.h"
#include "gpu/common.h"
#include "gpu/descriptor/host.h"

namespace vicious::gpu::descriptor::drawstat {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::descriptor::host::drawstat";

std::atomic<uint64_t> g_total[N];
// The fewest dynamic slots free after some were taken (UINT64_MAX: none
// taken), since the last report.
std::atomic<uint64_t> g_fewest_free{UINT64_MAX};

struct Local {
    uint64_t counts[N] = {};
    uint32_t adds = 0;
};
thread_local Local t_local;

// A moment to measure ticks against.
struct Base {
    std::chrono::steady_clock::time_point at;
    uint64_t ticks;
};
std::once_flag g_base_once;
std::atomic<bool> g_base_set{false};
Base g_base;

// One check in this many is run (VICIOUS_DIAG_EVERY), read once.
uint32_t every_now() {
    static const uint32_t every = [] {
        constexpr uint32_t DEFAULT = 64;
        const std::string text = vicious::gpu::env("VICIOUS_DIAG_EVERY");
        uint32_t n = DEFAULT;
        if (!text.empty()) {
            uint32_t v = 0;
            const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), v);
            if (ec == std::errc{} && end == text.data() + text.size() && v >= 1 && v <= 65536) {
                n = v;
            } else {
                logf(Level::Warn, TARGET, "VICIOUS_DIAG_EVERY: {} is not a count from 1 to 65536; {} kept", text,
                     DEFAULT);
            }
        }
        logf(Level::Info, TARGET,
             "bind path checks (VICIOUS_DIAG_EVERY): one ask in every {} on each recording thread redone and "
             "compared (the \"check:\" counts, the texture events' picks); the counts beside them are whole",
             n);
        return n;
    }();
    return every;
}
thread_local uint32_t t_sample = 0;

void base_now() {
    std::call_once(g_base_once, [] {
        g_base = Base{std::chrono::steady_clock::now(), ticks()};
        g_base_set.store(true, std::memory_order_release);
    });
}

}  // namespace

bool sampled() {
    const uint32_t every = every_now();
    if (every <= 1) return true;
    if (++t_sample < every) return false;
    t_sample = 0;
    return true;
}

void add(size_t what, uint64_t n) {
    Local& l = t_local;
    l.counts[what] += n;
    if (++l.adds >= 256) flush();
}

void free_left(uint32_t free) {
    uint64_t f = free;
    uint64_t now = g_fewest_free.load(std::memory_order_relaxed);
    while (f < now && !g_fewest_free.compare_exchange_weak(now, f, std::memory_order_relaxed)) {
    }
}

void flush() {
    base_now();
    Local& l = t_local;
    for (size_t i = 0; i < N; ++i) {
        uint64_t n = std::exchange(l.counts[i], 0);
        if (n != 0) g_total[i].fetch_add(n, std::memory_order_relaxed);
    }
    l.adds = 0;
}

void line(double frames) {
    double v[N];
    for (size_t i = 0; i < N; ++i) v[i] = double(g_total[i].exchange(0, std::memory_order_relaxed)) / frames;
    // Milliseconds per tick, from the ticks since the first flush.
    double per_tick = 0.0;
    if (g_base_set.load(std::memory_order_acquire)) {
        double t = double(std::max<uint64_t>(ticks() - g_base.ticks, 1));
        per_tick = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_base.at).count() * 1e3 / t;
    }
    auto ms = [&](size_t i) { return v[i] * per_tick; };
    logf(Level::Debug, TARGET,
         "  views for draws per frame, all recording threads: {:.0f} binds' tables {:.1f} ms; {:.0f} entries looked "
         "at in the title's slots, {:.0f} of them made anew ({:.0f} buffer views, {:.1f} ms); {:.0f} asks that a view's memory be readable {:.1f} ms: buffer views of memory the "
         "layer owns {:.0f}, with a refresh step {:.0f}, with no host copy {:.0f}, texture views {:.0f}, unordered "
         "texture views {:.0f}, others {:.0f}",
         v[TABLES], ms(TABLES_T), v[LOOKED], v[MADE], v[MADE_BUFFERS], ms(MADE_T),
         v[READABLE], ms(READABLE_T), v[BUFFER_OWNED], v[BUFFER_REFRESH], v[BUFFER_NONE], v[TEXTURE],
         v[TEXTURE_UNORDERED], v[OTHER]);
    logf(Level::Debug, TARGET,
         "  texture reads on the bind path per frame: {:.0f} with their host side found; {:.0f} asks answered by a "
         "staged view's kept texture; check: {:.0f} kept textures compared with what a use finds now, {:.1f} "
         "different; targets noted as used at {:.0f} draws, not at {:.0f} (their list's last uses unchanged); "
         "check: {:.0f} compared, {:.1f} different",
         v[TEXTURE_RESOLVED], v[TEXTURE_KEPT], v[TEXTURE_CHECK_COMPARED], v[TEXTURE_CHECK_DIFFERENT],
         v[TARGETS_NOTED], v[TARGETS_SKIPPED], v[TARGETS_COMPARED], v[TARGETS_DIFFERENT]);
    uint64_t free = g_fewest_free.exchange(UINT64_MAX, std::memory_order_relaxed);
    std::string fewest = free == UINT64_MAX ? std::string("none were taken") : std::format("the fewest free were {}", free);
    logf(Level::Debug, TARGET,
         "  dynamic slots taken per frame: {:.0f} by the one-view tables of root UAVs; since the last report {}",
         v[SLOTS_ROOT_UAVS], fewest);
    logf(Level::Debug, TARGET,
         "  descriptor tables as lists of view slots per frame: {:.0f} stage binds through lists {:.1f} ms, {:.0f} "
         "binds of stages that name table entries and read none through lists, {:.0f} binds dropped (a table nothing "
         "described, no scratch memory or single slot); {:.0f} view tables bound at them; entries built or walked "
         "again: {:.0f} staged views, {:.0f} constant views, {:.0f} other single slots, {:.0f} null ({:.0f} staged "
         "views of a view heap without the staged region); {:.0f} single slots taken",
         v[LIST_BINDS], ms(LIST_T), v[LIST_NONE], v[LIST_DROPPED], v[LIST_TABLES], v[LIST_STAGED], v[LIST_CONSTANT],
         v[LIST_SINGLE], v[LIST_NULL], v[LIST_ELSEWHERE], v[LIST_SINGLES]);
    tablefill_line(frames);
    logf(Level::Debug, TARGET,
         "  tables' constant views per frame: {:.0f} entries built or walked again; {:.0f} with no address or no "
         "bytes, read as zeros; {:.0f} read by a raw view made at a single slot ({:.0f} of them filled into scratch "
         "memory at submission, the rest read in a copy on the card), the others in the heap view by offset, {:.0f} "
         "of those not on 256 bytes; {:.0f} in the fed heap that the heap view does not show or off 16 bytes; "
         "entries named as constants with another view's record {:.1f}, constant views in the heap view named as "
         "another kind {:.1f}",
         v[LIST_CONSTANT], v[CONSTANTS_NULL], v[CONSTANTS_MADE], v[CONSTANTS_FILLED], v[CONSTANTS_OFF_256],
         v[CONSTANTS_NOT_VIEWED], v[CONSTANTS_OTHER_RECORD], v[CONSTANTS_OTHER_KIND]);
    const double* finds = v + FINDS;
    double asked = std::accumulate(finds, finds + FIND_KINDS, 0.0) + v[FIND_ROOT_SRV];
    logf(Level::Debug, TARGET,
         "  host copies by address on the bind path per frame: {:.0f} answered by a staged view's resolved copy, "
         "{:.0f} by a draw state's memo, {:.0f} by the fed heap's one copy; {:.0f} asked of the copies' table (vertex "
         "buffers {:.0f}, index buffers {:.0f}, root constant views {:.0f}, root shader resource views {:.0f}, root "
         "view biases {:.0f}, tables' constant views {:.0f}, indirect arguments and counts {:.0f}, tables' buffer "
         "views resolved again {:.0f} and buffer views staged {:.0f}, one to three finds each); check: {:.0f} "
         "compared, {:.1f} different with no change told since the answer's stamp that meets it, {:.1f} different "
         "after such a change",
         v[RESOLVED_STAGED], v[RESOLVED_MEMO], v[RESOLVED_FED], asked, finds[0], finds[1], finds[2], v[FIND_ROOT_SRV],
         finds[3], finds[4], finds[5], finds[6], finds[7], v[CHECK_COMPARED], v[CHECK_DIFFERENT],
         v[CHECK_DIFFERENT_TOLD]);
    const double* sights = v + SIGHTS;
    logf(Level::Debug, TARGET,
         "  views at a bind per frame (staged entries of tables' lists): {:.0f} answered by the kept views' table, "
         "{:.0f} by the slot their record carried, {:.0f} by the fallback (the thread's views of per-frame memory "
         "made at a bind, views of placed memory kept by address), {:.0f} made now; {:.0f} first sights in their "
         "list, {:.0f} repeat sights; refresh steps asked {:.0f} (asked again after the list's refreshes are "
         "emptied); asks for a buffer view of memory the layer owns (a table's entry once per list and view) {:.0f} "
         "with the list's hold of their copy new, {:.0f} with it held already, {:.0f} of them reads of a buffer "
         "object's copy (a table's entry again after a write lock on an object opens); {:.0f} unordered views "
         "through a copy whose writes do not stay (asked at every use); host copies held by lists (every asker) "
         "{:.0f} first, {:.0f} again; check: {:.0f} entries named with no more work compared, {:.1f} whose refresh, "
         "copy hold or open-lock note the list did not have",
         sights[0], sights[1], sights[2], sights[3], sights[4], sights[5], v[REFRESHES], v[OWNED_FIRST],
         v[OWNED_AGAIN], v[OWNED_OBJECT], v[UNORDERED_DECLARED], v[COPIES_HELD], v[COPIES_HELD_AGAIN],
         v[REPEAT_COMPARED], v[REPEAT_DIFFERENT]);
    logf(Level::Debug, TARGET,
         "  what a bind could keep, per frame: {:.0f} binds, {:.0f} changed the root signature, {:.0f} came with the "
         "pipeline of the one before and nothing set but root constants; {:.0f} table lists put down, {:.0f} of them "
         "word for word one this list has already; a list's own constant views {:.0f}, {:.0f} of them of bytes it has "
         "one for; its other own views {:.0f}, {:.0f} of them of a record it has one for; textures told as changed "
         "{:.0f} in {:.3f} ms",
         v[BINDS], v[ROOTS_CHANGED], v[ONLY_CONSTANTS], v[LISTS_PUT], v[LISTS_PUT_AGAIN], v[OWN_CONSTANTS],
         v[OWN_CONSTANTS_AGAIN], v[OWN_VIEWS], v[OWN_VIEWS_AGAIN], v[TEXTURES_TOLD], ms(TEXTURES_TOLD_T));
    uint64_t highest = DEVICE_WRITES[0].load(std::memory_order_relaxed);
    uint64_t past = DEVICE_WRITES[1].load(std::memory_order_relaxed);
    logf(Level::Debug, TARGET,
         "  title slots device calls wrote, since the start: the highest {} (the host's title slots end at {}), {} "
         "writes at or past that end",
         highest > 0 ? highest - 1 : 0, vicious_translator_view_title_limit(), past);
}

}  // namespace vicious::gpu::descriptor::drawstat

extern "C" {

void vicious_gpu_drawstat_line(double frames) { vicious::gpu::descriptor::drawstat::line(frames); }

}  // extern "C"

#endif  // VICIOUS_DIAGNOSTICS
