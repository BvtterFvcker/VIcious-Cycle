// The placement line of the copies of title memory (memory/cardmem.cpp's
// may_place keeps the card's use, with what it allowed since the look, at or
// under it) and, with VICIOUS_PLACE_LINE=report|<percent>, what it leaves in
// the PC's memory, which shaders then read over the bus. VICIOUS_PLACE_LINE
// unset: nothing here runs past the line itself (one cached load per ask of
// such a copy, none per draw past a cached load).
//
// The line: 96 % of the budget, and at least 384 MB under it (the smaller of
// the two). VICIOUS_SPILL_LINE=0: four fifths of the budget, as before.
//
// - report: an INFO line every 5 s and at exit, and three frame CSV columns
//   (HEADER): copies refused card placement (title buffers' 1 MiB and larger,
//   shadow_copy.cpp card_for and nativeplace.cpp, and windows outside buffers)
//   since the start and alive now, by why (the line, the copies' own cap, the
//   runtime) and by class (who first asked for the copy: vertex and index
//   buffers; constant views; shader-read buffers: root SRV/UAV, table
//   SRV/UAV, views picked from the heap; ray tracing: builder ranges and
//   memory reached by address; other: indirect arguments, copies, fills); the
//   draws and dispatches a frame that asked at least one such copy, and how
//   many such copies (and MB) were asked a frame. A binding that stands across
//   draws without being asked again counts only at the draw that asked it:
//   vertex and index buffers are noted at every draw (exact), root views and
//   tables only where the bind path asks again (a lower bound).
// - <percent> (50 to 99): the same, and may_place places while the use stays
//   under that share of the budget instead of the line above.
//
// Must be zero: card placements the runtime refused after may_place allowed
// them. Looks at the system (one a frame) with the use over the budget are
// counted beside them.
#include "core/text.h"
#include "gpu/mirror/shadow.h"

#include "bridge/gpumips.h"

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::cardmem::placeline";
constexpr auto RELAXED = std::memory_order_relaxed;

// The default line: this share of the budget, and at least SPILL_MARGIN under
// it.
constexpr uint64_t SPILL_PERCENT = 96;
constexpr uint64_t SPILL_MARGIN = 384ull << 20;

// The CSV header of the columns, after the last columns the file has: draws
// and dispatches that asked a refused copy, refused copies asked (each once)
// and their MB; all since the last row.
constexpr std::string_view HEADER = ",place_pc_draws,place_pc_copies,place_pc_mb";

// What VICIOUS_PLACE_LINE asks: off, report, or the line in percent of the
// budget.
struct Mode {
    bool report = false;
    uint64_t percent = 0;
};

void line(bool exit);
void line_at_exit() { line(true); }

// Whether VICIOUS_SPILL_LINE leaves the default line on (it is unless 0).
bool spill_line() {
    static const bool on = env("VICIOUS_SPILL_LINE") != "0";
    return on;
}

// The default line for budget, in words for the report.
std::string default_words() {
    return spill_line() ? std::format("{} % of the budget, at least {} MB under it", SPILL_PERCENT, SPILL_MARGIN >> 20)
                        : std::string("80 % of the budget (VICIOUS_SPILL_LINE=0)");
}

const std::optional<Mode>& mode() {
    static const std::optional<Mode> set = []() -> std::optional<Mode> {
        const std::string v = core::trimmed_lower(env("VICIOUS_PLACE_LINE"));
        if (v.empty() || v == "0" || v == "off") return std::nullopt;
        Mode m;
        if (v == "report") {
            m.report = true;
        } else {
            std::string n = v;
            while (!n.empty() && n.back() == '%') n.pop_back();
            uint64_t p = 0;
            auto [end, err] = std::from_chars(n.data(), n.data() + n.size(), p);
            if (err != std::errc() || end != n.data() + n.size() || n.empty() || p < 50 || p > 99) {
                logf(Level::Warn, TARGET, "VICIOUS_PLACE_LINE: \"{}\" is not report or a percent of 50 to 99; off", v);
                return std::nullopt;
            }
            m.percent = p;
        }
        std::string header(HEADER);
        std::replace(header.begin(), header.end(), ',', ' ');
        logf(Level::Info, TARGET, "VICIOUS_PLACE_LINE={}: {}; an INFO line every 5 s and at exit, frame CSV columns{}", v,
             m.report ? std::format("report only (the placement line stays {})", default_words())
                      : std::format("copies of title memory are placed on the card while the use stays under {} % of "
                                    "the budget",
                                    m.percent),
             header);
        on_exit(line_at_exit);
        try {
            std::thread([] {
                SetThreadDescription(GetCurrentThread(), L"vicious-placeline-report");
                for (;;) {
                    std::this_thread::sleep_for(std::chrono::seconds(5));
                    line(false);
                }
            }).detach();
        } catch (const std::system_error& e) {
            logf(Level::Warn, TARGET, "VICIOUS_PLACE_LINE: the report thread was not started (line at exit only) error={}",
                 e.what());
        }
        return m;
    }();
    return set;
}

// ---- classes

// Classes by who first asked (top of the file); NOT_ASKED until then.
constexpr size_t CLASSES = 6;
constexpr const char* CLASS_WORDS[CLASSES] = {"vertex/index", "constants", "shader-read buffers",
                                              "ray tracing",  "other",     "not asked yet"};
constexpr uint8_t NOT_ASKED = 5;

uint8_t class_of(Who who) {
    switch (who) {
    case Who::Vertex:
    case Who::Index: return 0;
    case Who::RootCbv:
    case Who::TableCbv: return 1;
    case Who::RootSrvSized:
    case Who::RootSrv:
    case Who::RootUav:
    case Who::TableSrv:
    case Who::TableUav:
    case Who::TableOther:
    case Who::HeapViews: return 2;
    case Who::RtRange:
    case Who::RtWhole: return 3;
    default: return 4;
    }
}

// Whether an ask by who is a draw's or a dispatch's binding (not a copy, a
// fill or the structure builder's input).
bool binds(Who who) {
    return who != Who::CopySource && who != Who::CopyDest && who != Who::Fill && who != Who::RtRange;
}

// ---- counts

// A count and its bytes.
struct Pair {
    std::atomic<uint64_t> n{0}, bytes{0};
    void add(uint64_t b) {
        n.fetch_add(1, RELAXED);
        bytes.fetch_add(b, RELAXED);
    }
    void sub(uint64_t b) {
        n.fetch_sub(1, RELAXED);
        bytes.fetch_sub(b, RELAXED);
    }
    std::array<uint64_t, 2> get() const { return {n.load(RELAXED), bytes.load(RELAXED)}; }
};

// Since the start: refused, by why.
Pair refused_[3];
// Alive now, by class.
Pair live_[CLASSES];
// Since the start, by the class of their first ask.
Pair asked_[CLASSES];
// Since the start: copies asked in a frame (each once a frame), by class.
Pair bound_[CLASSES];
// Since the start: draws and dispatches, and those that asked a refused copy.
std::atomic<uint64_t> draws_[2];
// Looks with the use over the budget (and the most over, bytes), and
// placements refused by the runtime (must be zero).
std::atomic<uint64_t> over_{0};
std::atomic<uint64_t> over_most_{0};
std::atomic<uint64_t> runtime_{0};

// The recording thread asked a refused copy for a binding since its last draw.
thread_local bool hit_ = false;
// The thread's draws and hit draws not yet added to draws_.
thread_local uint32_t local_draws_ = 0, local_hits_ = 0;

// Draws a recording thread counts before it adds them to draws_ (no shared
// atomic at every draw; the figures lag by at most this per thread).
constexpr uint32_t DRAWS_BATCH = 64;

std::optional<vicious_gpu_figures> figures() {
    vicious_gpu_figures f{};
    if (!vicious_gpu_cardmem_figures(&f)) return std::nullopt;
    return f;
}

// ---- the line and the CSV

std::string mb_or_busy(std::optional<uint64_t> kept) {
    return kept ? std::format("{} MB", *kept >> 20) : std::string("(lock busy)");
}

// The line: every 5 s (since the last) and at exit (since the start).
void line(bool exit) {
    constexpr size_t N = 4 + 2 * CLASSES;
    static std::mutex last_lock;
    static std::array<uint64_t, N> last{};
    static uint64_t last_frame = 0;
    const auto& m = mode();
    if (!m) return;
    auto mb = [](uint64_t b) { return b >> 20; };
    uint64_t frame = frame_current();
    std::array<uint64_t, N> now{};
    now[0] = draws_[0].load(RELAXED);
    now[1] = draws_[1].load(RELAXED);
    for (size_t c = 0; c < CLASSES; c++) {
        auto [n, b] = bound_[c].get();
        now[2] += n;
        now[3] += b;
        now[4 + 2 * c] = n;
        now[5 + 2 * c] = b;
    }
    std::array<uint64_t, N> before{};
    uint64_t frames = 1;
    {
        std::lock_guard g(last_lock);
        uint64_t before_frame = 0;
        if (!exit) {
            before = last;
            before_frame = last_frame;
        }
        last = now;
        last_frame = frame;
        frames = std::max<uint64_t>(frame > before_frame ? frame - before_frame : 0, 1);
    }
    std::array<uint64_t, N> d{};
    for (size_t i = 0; i < N; i++) d[i] = now[i] > before[i] ? now[i] - before[i] : 0;
    auto per = [&](uint64_t v) { return double(v) / double(frames); };
    std::optional<uint64_t> kept;
    {
        uint64_t bytes = 0;
        if (vicious_gpu_mips_kept(exit ? 1 : 0, &bytes)) kept = bytes;
    }
    std::string budget = "no figures from the system";
    if (auto f = figures()) {
        budget = std::format(
            "the line {} MB ({}), budget {}, in use {}, target {}, reserve {}, kept textures {}",
            mb(placeline_line_for(f->budget)),
            m->report ? std::format("{}, today's", default_words()) : std::format("{} % of the budget", m->percent),
            mb(f->budget), mb(f->used), mb(vicious_gpu_cardmem_target(&*f)), mb(vicious_gpu_cardmem_reserve(&*f)),
            mb_or_busy(kept));
    }
    auto classes = [&](const Pair (&pairs)[CLASSES]) {
        std::string out;
        for (size_t c = 0; c < CLASSES; c++) {
            auto [n, b] = pairs[c].get();
            if (!out.empty()) out += ", ";
            out += std::format("{} {} ({} MB)", CLASS_WORDS[c], n, mb(b));
        }
        return out;
    };
    std::string bound_classes;
    for (size_t c = 0; c + 1 < CLASSES; c++) {
        if (!bound_classes.empty()) bound_classes += ", ";
        bound_classes += std::format("{} {:.1f} ({:.1f} MB)", CLASS_WORDS[c], per(d[4 + 2 * c]),
                                     per(d[5 + 2 * c]) / double(1 << 20));
    }
    auto [line_n, line_b] = refused_[0].get();
    auto [cap_n, cap_b] = refused_[1].get();
    auto [rt_n, rt_b] = refused_[2].get();
    logf(Level::Info, TARGET,
         "card placement (VICIOUS_PLACE_LINE{}){}: {}; copies left in the PC's memory since the start: by the line {} "
         "({} MB), by the copies' cap {} ({} MB), by the runtime {} ({} MB); by the class of their first ask: {}; "
         "alive now: {}; a frame over {} frames: {:.1f} of {:.1f} draws and dispatches asked a copy in the PC's "
         "memory, {:.1f} such copies asked ({:.1f} MB; by class: {}); looks with the use over the budget {} (most over "
         "{} MB); must be zero: placements refused by the runtime {}",
         m->report ? std::string("=report") : std::format("={}", m->percent),
         exit ? " at exit, a frame since the start" : "", budget, line_n, mb(line_b), cap_n, mb(cap_b), rt_n, mb(rt_b),
         classes(asked_), classes(live_), frames, per(d[1]), per(d[0]), per(d[2]), per(d[3]) / double(1 << 20),
         bound_classes, over_.load(RELAXED), mb(over_most_.load(RELAXED)), runtime_.load(RELAXED));
}

}  // namespace

// Whether VICIOUS_PLACE_LINE is set (report or a line).
bool placeline_on() { return mode().has_value(); }

// The placement line for budget: what may_place keeps the use, with what it
// allowed since the look, at or under.
uint64_t placeline_line_for(uint64_t budget) {
    const auto& m = mode();
    if (m && !m->report) return budget / 100 * m->percent;
    if (!spill_line()) return budget / 10 * 8;
    uint64_t share = budget / 100 * SPILL_PERCENT;
    uint64_t under = budget > SPILL_MARGIN ? budget - SPILL_MARGIN : 0;
    return std::min(share, under);
}

// ---- the mark each copy carries

PlaceMark::~PlaceMark() {
    if (why_.load(RELAXED) != 0) live_[class_.load(RELAXED)].sub(bytes_.load(RELAXED));
}

// The copy of bytes was refused card placement for why. Counted with the
// switch on only.
void PlaceMark::refused(uint8_t why, uint64_t bytes) {
    if (!placeline_on() || why == 0) return;
    bytes_.store(bytes, RELAXED);
    why_.store(why, RELAXED);
    refused_[why - 1].add(bytes);
    live_[NOT_ASKED].add(bytes);
}

void PlaceMark::asked_marked(Who who) {
    uint64_t bytes = bytes_.load(RELAXED);
    uint8_t cls = class_of(who);
    uint8_t expected = NOT_ASKED;
    if (class_.compare_exchange_strong(expected, cls, RELAXED, RELAXED)) {
        live_[NOT_ASKED].sub(bytes);
        live_[cls].add(bytes);
        asked_[cls].add(bytes);
    }
    if (binds(who)) hit_ = true;
    uint64_t frame = frame_current() + 1;
    if (frame_.exchange(frame, RELAXED) != frame) bound_[class_.load(RELAXED)].add(bytes);
}

// A draw, mesh dispatch or dispatch was recorded, its bindings set.
void placeline_drawn() {
    if (!placeline_on()) return;
    uint32_t hit = std::exchange(hit_, false) ? 1 : 0;
    uint32_t n = local_draws_ + 1, h = local_hits_ + hit;
    if (n >= DRAWS_BATCH || hit != 0) {
        draws_[0].fetch_add(n, RELAXED);
        draws_[1].fetch_add(h, RELAXED);
        local_draws_ = 0;
        local_hits_ = 0;
    } else {
        local_draws_ = n;
        local_hits_ = h;
    }
}

// The runtime refused a card buffer may_place allowed.
void placeline_runtime_refused() {
    if (placeline_on()) runtime_.fetch_add(1, RELAXED);
}

// A look at the system gave these figures (cardmem's look, once a frame).
void placeline_looked(uint64_t budget, uint64_t used) {
    if (placeline_on() && used > budget) {
        over_.fetch_add(1, RELAXED);
        uint64_t by = used - budget, most = over_most_.load(RELAXED);
        while (by > most && !over_most_.compare_exchange_weak(most, by, RELAXED)) {
        }
    }
}

// The row's columns since the last row; false with the switch off.
bool placeline_columns(float out[3]) {
    if (!placeline_on()) return false;
    static std::mutex last_lock;
    static std::array<uint64_t, 3> last{};
    uint64_t n = 0, b = 0;
    for (const Pair& p : bound_) {
        auto [pn, pb] = p.get();
        n += pn;
        b += pb;
    }
    std::array<uint64_t, 3> now = {draws_[1].load(RELAXED), n, b};
    std::array<uint64_t, 3> d{};
    {
        std::lock_guard g(last_lock);
        for (size_t i = 0; i < 3; i++) d[i] = now[i] > last[i] ? now[i] - last[i] : 0;
        last = now;
    }
    out[0] = float(d[0]);
    out[1] = float(d[1]);
    out[2] = float(d[2]) / float(1 << 20);
    return true;
}

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// memory/cardmem.cpp asks these.
uint64_t vicious_gpu_place_line_for(uint64_t budget) { return placeline_line_for(budget); }
void vicious_gpu_place_looked(uint64_t budget, uint64_t used) { placeline_looked(budget, used); }

// The frame log's asks (`gpu/host/framelog.cpp`): on, the header and the columns.
int32_t vicious_gpu_place_on(void) { return placeline_on() ? 1 : 0; }
const char* vicious_gpu_place_header(size_t* len) {
    *len = HEADER.size();
    return HEADER.data();
}
int32_t vicious_gpu_place_columns(float out[3]) { return placeline_columns(out) ? 1 : 0; }

}  // extern "C"
