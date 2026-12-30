// The card's time by what ran: timestamps written into the host's lists as
// their work changes kind ("marks"), read back once a submission is done.
// Every mark ends the stretch before it; the list's close ends the last.
//
// `VICIOUS_CARD_TIMES=1`: summed by kind for a line every report, with the
// gaps between lists by what they waited for; `=all`: each pipeline by its
// targets too, calls and full-screen triangles counted, every kind of each
// window and of the run in card-times.csv. With the profiler connected, the
// stretches are its card zones; with only `VICIOUS_DYNAMIC_RES`, a list's
// first mark and close are enough.
//
// A list of the layer's own (`layer`) is timed apart: its marks are kept
// with the submission that carries it and read with it.

#include <algorithm>
#include <cstdlib>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <cstdio>
#include <fstream>
#include <map>
#include <tuple>
#include <unordered_map>

#include "core/text.h"
#include "gpu/memory/shared.h"
#include "bridge/gpudescriptor.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::cardzones";
constexpr std::string_view START = "list start, before a draw or dispatch";
constexpr std::string_view BETWEEN = "between lists";
constexpr std::string_view DRAWS = "draws: ";
constexpr uint64_t PROBE_EVERY = 8;
constexpr uint64_t SENT_LATE_MS = 1;
constexpr size_t GRAPHICS = 0;

bool times() {
    static const bool on = [] {
        std::string v = env("VICIOUS_CARD_TIMES");
        return !v.empty() && v != "0";
    }();
    return on;
}

bool all_kinds() {
    static const bool on = [] {
        return core::trimmed_lower(env("VICIOUS_CARD_TIMES")) == "all";
    }();
    return on;
}

// `VICIOUS_CARD_TIMES_THREAD` (on unless `0`): the 5 s report's sorting and
// writing of the kinds runs on a thread of its own, not in the frame that
// reports.
bool report_thread() {
    static const bool on = [] {
        std::string v = env("VICIOUS_CARD_TIMES_THREAD");
        const bool o = v != "0";
        logf(Level::Info, TARGET, "card times: the report written on its own thread (VICIOUS_CARD_TIMES_THREAD) on={}", o);
        return o;
    }();
    return on;
}

bool tracy_on() {
#ifdef VICIOUS_TRACY
    return true;
#else
    return false;
#endif
}

bool tracy_connected() {
#ifdef VICIOUS_TRACY
    return vicious_tracy_connected() != 0;
#else
    return false;
#endif
}

// A list's first mark and close are stamped for frametime.cpp: its report, or
// dynamic resolution's card time a frame (dynres.cpp).
bool card_frames() { return dynres_on(); }
bool on() { return tracy_on() || times() || card_frames(); }
bool light() { return card_frames() && !times() && !(tracy_on() && tracy_connected()); }
size_t limit() { return times() ? 4095 : light() ? 1 : 255; }

std::atomic<uint64_t> g_full{0}, g_frames{0}, g_probes{0};

// The title's recording scope a mark is made in (a static name).
thread_local std::string_view t_scope;

struct Stamps {
    ID3D12QueryHeap* heap = nullptr;
    ID3D12Resource* back = nullptr;
    const uint64_t* at = nullptr;
    uint32_t count = 0;
    ~Stamps() {
        release(heap);
        release(back);
    }
};

// A name, borrowed when static.
struct Name {
    std::string owned;
    std::string_view view;
    Name(std::string_view text, bool is_static) {
        if (is_static) {
            view = text;
        } else {
            owned.assign(text);
            view = owned;
        }
    }
    Name(const Name& o) : owned(o.owned), view(o.owned.empty() ? o.view : std::string_view(owned)) {}
    Name& operator=(const Name& o) {
        owned = o.owned;
        view = o.owned.empty() ? o.view : std::string_view(owned);
        return *this;
    }
};

struct Mark {
    std::string_view scope;
    Name name;
    uint32_t calls = 0, tris = 0;
};

struct Marks {
    std::unique_ptr<Stamps> stamps;
    std::vector<Mark> marks;
    bool on = false;
    size_t closed = 0;
    bool probed = false;
    uint64_t frame = 0;
};

struct OnList {
    std::atomic<uint64_t> key{0};
    std::mutex lock;
    Marks marks;
    std::atomic<uint32_t> calls{0}, tris{0};
    void reset() {
        if (!on()) return;
        key.store(0, std::memory_order_relaxed);
        calls.store(0, std::memory_order_relaxed);
        tris.store(0, std::memory_order_relaxed);
        std::lock_guard hold(lock);
        marks.marks.clear();
        marks.on = false;
        marks.closed = 0;
        marks.probed = false;
    }
};

std::unique_ptr<Stamps> stamps(uint32_t count) {
    ID3D12Device* device = host_device();
    if (!device) return nullptr;
    auto s = std::make_unique<Stamps>();
    D3D12_QUERY_HEAP_DESC qd{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, count, 0};
    if (FAILED(device->CreateQueryHeap(&qd, IID_PPV_ARGS(&s->heap)))) return nullptr;
    D3D12_HEAP_PROPERTIES readback{};
    readback.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = uint64_t(count) * 8 * 2;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                               nullptr, IID_PPV_ARGS(&s->back))))
        return nullptr;
    void* at = nullptr;
    if (FAILED(s->back->Map(0, nullptr, &at))) return nullptr;
    committed(Pool::Diagnostics, readback, s->back);
    s->at = static_cast<const uint64_t*>(at);
    s->count = count;
    return s;
}

void counted(OnList& zones, Marks& m) {
    uint32_t calls = zones.calls.exchange(0, std::memory_order_relaxed);
    uint32_t tris = zones.tris.exchange(0, std::memory_order_relaxed);
    if (!m.marks.empty()) {
        auto& last = m.marks.back();
        last.calls = uint32_t(std::min<uint64_t>(uint64_t(last.calls) + calls, UINT32_MAX));
        last.tris = uint32_t(std::min<uint64_t>(uint64_t(last.tris) + tris, UINT32_MAX));
    }
}

void marked(ID3D12GraphicsCommandList* list, OnList& zones, uint64_t key, std::string_view scope, Name name) {
    zones.key.store(key, std::memory_order_relaxed);
    std::lock_guard hold(zones.lock);
    Marks& m = zones.marks;
    if (m.marks.empty()) {
        m.on = times() || tracy_connected() || card_frames();
        if (m.on && !m.stamps) {
            m.stamps = stamps(uint32_t(limit()) + 2);
            m.on = m.stamps != nullptr;
        }
    }
    if (!m.on) return;
    if (m.marks.size() >= limit() || (m.stamps && m.marks.size() + 2 >= m.stamps->count)) {
        g_full.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    uint32_t at = uint32_t(m.marks.size());
    if (m.stamps) list->EndQuery(m.stamps->heap, D3D12_QUERY_TYPE_TIMESTAMP, at);
    if (all_kinds()) counted(zones, m);
    m.marks.push_back(Mark{scope, std::move(name)});
}

void close_on(ID3D12GraphicsCommandList* list, OnList& zones) {
    std::lock_guard hold(zones.lock);
    Marks& m = zones.marks;
    uint32_t count = uint32_t(m.marks.size());
    if (!m.on || count == 0) return;
    if (all_kinds()) counted(zones, m);
    if (!m.stamps) return;
    Stamps& s = *m.stamps;
    bool probed = times() && g_probes.fetch_add(1, std::memory_order_relaxed) % PROBE_EVERY == 0;
    list->EndQuery(s.heap, D3D12_QUERY_TYPE_TIMESTAMP, count);
    if (probed) {
        uint64_t half = uint64_t(s.count) * 8;
        list->ResolveQueryData(s.heap, D3D12_QUERY_TYPE_TIMESTAMP, 0, count + 1, s.back, half);
        list->EndQuery(s.heap, D3D12_QUERY_TYPE_TIMESTAMP, count + 1);
    }
    list->ResolveQueryData(s.heap, D3D12_QUERY_TYPE_TIMESTAMP, 0, count + 1 + (probed ? 1 : 0), s.back, 0);
    m.closed = count + 1;
    m.probed = probed;
    m.frame = frame_now();
}

// ---- sums ----

struct Sum {
    uint64_t stretches = 0, ticks = 0, longest = 0, calls = 0, tris = 0;
    void add(uint64_t t) {
        if (t > 0) {
            stretches += 1;
            ticks += t;
            longest = std::max(longest, t);
        }
    }
};

std::mutex g_read_backs_lock[2];
Sum g_read_backs[2];
std::mutex g_sums_lock[2];
std::unordered_map<std::string, Sum> g_sums[2];

void sum(size_t queue, const std::vector<Mark>& marks, const uint64_t* t) {
    std::lock_guard hold(g_sums_lock[queue]);
    auto& sums = g_sums[queue];
    for (size_t k = 0; k < marks.size(); k++) {
        uint64_t ticks = t[k + 1] > t[k] ? t[k + 1] - t[k] : 0;
        Sum& s = sums[std::string(marks[k].name.view)];
        s.stretches += 1;
        s.ticks += ticks;
        s.longest = std::max(s.longest, ticks);
        s.calls += marks[k].calls;
        s.tris += marks[k].tris;
    }
}

struct Span {
    uint64_t start, end;
    vicious_gpu_sending sent;
    std::string last;
};
struct Spans {
    std::vector<Span> spans;
    uint64_t reach = 0;
    std::string last;
    uint64_t submission = 0;
};
std::mutex g_spans_lock[2];
Spans g_spans[2];

// ---- the profiler's rows ----

#ifdef VICIOUS_TRACY
struct Row {
    uint8_t row = 0;
    std::atomic<uint16_t> next{0};
    std::mutex synced_lock;
    std::chrono::steady_clock::time_point synced;
};

Row* row(size_t queue) {
    static std::once_flag once[2];
    static Row* rows[2];
    std::call_once(once[queue], [&] {
        uint64_t now = 0, hz = 0;
        if (!vicious_gpu_queue_clock(queue, &now, &hz)) {
            logf(Level::Warn, TARGET, "card time zones: none for this queue; its clock could not be read against ours queue={}",
                 queue);
            return;
        }
        static const std::string_view NAMES[2] = {"card: graphics queue", "card: compute queue"};
        auto* r = new Row;
        if (!vicious_tracy_card_row_new(NAMES[queue].data(), NAMES[queue].size(), int64_t(now),
                                        float(1e9 / double(std::max<uint64_t>(hz, 1))), &r->row)) {
            delete r;
            logf(Level::Warn, TARGET, "card time zones: none for this queue; its clock could not be read against ours queue={}",
                 queue);
            return;
        }
        r->synced = std::chrono::steady_clock::now();
        rows[queue] = r;
    });
    Row* r = rows[queue];
    if (!r) return nullptr;
    std::lock_guard hold(r->synced_lock);
    uint64_t now = 0, hz = 0;
    if (std::chrono::steady_clock::now() - r->synced >= std::chrono::seconds(1) &&
        vicious_gpu_queue_clock(queue, &now, &hz)) {
        vicious_tracy_card_sync(r->row, int64_t(now));
        r->synced = std::chrono::steady_clock::now();
    }
    return r;
}
#endif

void landed_on(size_t queue, OnList& zones, vicious_gpu_sending sent) {
    std::lock_guard hold(zones.lock);
    Marks& m = zones.marks;
    if (!m.stamps || m.closed != m.marks.size() + 1) return;
    const uint64_t* t = m.stamps->at;
    if (card_frames()) frametime_landed(queue, m.frame, t[0], t[m.closed - 1]);
    if (times()) {
        sum(queue, m.marks, t);
        uint64_t end = t[m.closed - 1];
        if (m.probed) {
            {
                std::lock_guard rb(g_read_backs_lock[queue]);
                g_read_backs[queue].add(t[m.closed] > end ? t[m.closed] - end : 0);
            }
            end = std::max(end, t[m.closed]);
        }
        std::lock_guard sp(g_spans_lock[queue]);
        g_spans[queue].spans.push_back(Span{t[0], end, sent, std::string(m.marks.back().name.view)});
    }
#ifdef VICIOUS_TRACY
    if (!tracy_connected()) return;
    Row* r = row(queue);
    if (!r) return;
    auto begin = [&](std::string_view name, uint64_t at) {
        vicious_tracy_card_begin(r->row, r->next.fetch_add(1, std::memory_order_relaxed), name.data(), name.size(),
                                 int64_t(at));
    };
    auto end = [&](uint64_t at) {
        vicious_tracy_card_end(r->row, r->next.fetch_add(1, std::memory_order_relaxed), int64_t(at));
    };
    size_t i = 0;
    while (i < m.marks.size()) {
        std::string_view scope = m.marks[i].scope;
        size_t last = i + 1;
        while (last < m.marks.size() && m.marks[last].scope.data() == scope.data()) last++;
        if (!scope.empty()) begin(scope, t[i]);
        for (size_t k = i; k < last; k++) {
            begin(m.marks[k].name.view, t[k]);
            end(t[k + 1]);
        }
        if (!scope.empty()) end(t[last]);
        i = last;
    }
#endif
}

// ---- the layer's own lists ----

struct Layer {
    size_t list = 0;
    OnList zones;
    size_t queue = 0;
    bool ahead = false;
    std::optional<size_t> at;
    vicious_gpu_sending sent{};
};

thread_local std::vector<Layer*> t_layers;
thread_local std::vector<Layer*> t_sent;
std::mutex g_spare_lock;
std::vector<Layer*> g_spare;

void to_spare(Layer* layer) {
    std::lock_guard hold(g_spare_lock);
    g_spare.push_back(layer);
}

constexpr uint8_t WAIT_COPY = 1, WAIT_OTHER = 2, WAIT_FETCH = 4;
std::atomic<uint8_t> g_waits[2];

const char* behind_name(uint8_t behind) {
    switch (behind) {
    case 0:
        return "no wait put on the queue";
    case WAIT_COPY:
        return "behind a wait for the copy queue";
    case WAIT_OTHER:
        return "behind a wait for the other queue";
    case WAIT_FETCH:
        return "behind a wait for the relay's fetch";
    default:
        return "behind waits of several kinds";
    }
}

vicious_gpu_sending sending_now(size_t queue) {
    static std::atomic<uint64_t> submissions{0};
    uint64_t now = 0, hz = 0;
    vicious_gpu_sending s;
    s.submission = submissions.fetch_add(1, std::memory_order_relaxed) + 1;
    s.clock = vicious_gpu_queue_clock(queue, &now, &hz) ? now : 0;
    s.behind = g_waits[queue].exchange(0, std::memory_order_relaxed);
    return s;
}

thread_local vicious_gpu_sending t_sent_at{};

void layers_before(size_t run, size_t queue) {
    if (!on()) return;
    for (Layer* l : t_layers)
        if (!l->ahead && !l->at) {
            l->at = run;
            l->queue = queue;
        }
}

// ---- the report ----

struct Gaps {
    Sum all, inside, unsent, sent, sent_behind[8], sent_late[8], sent_lead[8], unknown;
    std::unordered_map<std::string, Sum> after;
};

Gaps between(size_t queue, uint64_t late) {
    std::lock_guard hold(g_spans_lock[queue]);
    Spans& spans = g_spans[queue];
    std::vector<Span> landed;
    landed.swap(spans.spans);
    std::sort(landed.begin(), landed.end(), [](const Span& a, const Span& b) { return a.start < b.start; });
    Gaps gaps;
    for (auto& s : landed) {
        if (spans.reach != 0 && s.start > spans.reach) {
            uint64_t gap = s.start - spans.reach;
            gaps.all.add(gap);
            uint64_t had;
            if (s.sent.submission != 0 && s.sent.submission == spans.submission) {
                gaps.inside.add(gap);
                had = gap;
            } else if (s.sent.clock == 0) {
                gaps.unknown.add(gap);
                had = 0;
            } else {
                uint64_t cut = std::clamp(s.sent.clock, spans.reach, s.start);
                gaps.unsent.add(cut - spans.reach);
                gaps.sent.add(s.start - cut);
                size_t behind = s.sent.behind & 7;
                gaps.sent_behind[behind].add(s.start - cut);
                uint64_t lead = spans.reach > s.sent.clock ? spans.reach - s.sent.clock : 0;
                gaps.sent_lead[behind].add(lead);
                if (lead < late) gaps.sent_late[behind].add(s.start - cut);
                had = s.start - cut;
            }
            if (had > 0) gaps.after[spans.last].add(had);
        }
        if (s.end >= spans.reach) {
            spans.reach = s.end;
            spans.last = s.last;
            spans.submission = s.sent.submission;
        }
    }
    return gaps;
}

struct Kind {
    size_t queue;
    std::string name;
    double ms;
    uint64_t stretches, calls, tris;
    double longest;
};

Kind kind_of(size_t queue, std::string name, const Sum& s, double ms, double longest) {
    return Kind{queue, std::move(name), ms, s.stretches, s.calls, s.tris, longest};
}

std::mutex g_run_lock;
std::map<std::pair<size_t, std::string>, Kind> g_run;
std::atomic<uint64_t> g_run_frames{0}, g_windows{0};
std::optional<std::chrono::steady_clock::time_point> g_first;
std::mutex g_first_lock;

std::string csv_path() {
    static const std::string path = [] {
        auto var = [](const char* n) { return env(n); };
        std::string p = var("VICIOUS_CARD_TIMES_CSV");
        if (!p.empty()) return p;
        auto parent = [](const std::string& f) {
            size_t cut = f.find_last_of("\\/");
            return cut == std::string::npos ? std::string() : f.substr(0, cut);
        };
        std::string f = var("VICIOUS_BENCH_CSV");
        if (f.empty()) f = var("VICIOUS_FRAME_CSV");
        std::string dir = f.empty() ? std::string() : parent(f);
        if (dir.empty()) dir = var("VICIOUS_DATA_DIR");
        return dir.empty() ? std::string("card-times.csv") : dir + "\\card-times.csv";
    }();
    return path;
}

constexpr std::string_view CSV_HEADER =
    "window,elapsed_s,frames,queue,stage,pass,shaders,kind,ms_per_frame,stretches_per_frame,calls_per_frame,"
    "fullscreen_triangles_per_frame,longest_ms\n";

void csv_write(const std::string& text) {
    static std::mutex lock;
    static FILE* file = nullptr;
    static bool said = false;
    std::lock_guard hold(lock);
    if (!file) {
        file = std::fopen(csv_path().c_str(), "wb");
        if (!file) {
            if (!said) {
                said = true;
                logf(Level::Warn, TARGET, "VICIOUS_CARD_TIMES=all: card-times.csv cannot be made path={}", csv_path());
            }
            return;
        }
        std::fwrite(CSV_HEADER.data(), 1, CSV_HEADER.size(), file);
        logf(Level::Info, TARGET, "VICIOUS_CARD_TIMES=all: every kind of each report window and of the run in this file path={}",
             csv_path());
    }
    std::fwrite(text.data(), 1, text.size(), file);
    std::fflush(file);
}

std::string csv_quoted(std::string_view text) {
    std::string out = "\"";
    for (char ch : text) {
        if (ch == '"') out += '"';
        out += ch;
    }
    return out + "\"";
}

struct Parts {
    const char* stage;
    std::string pass, shaders;
};

Parts kind_parts(std::string_view name, uint64_t calls, uint64_t tris) {
    size_t cut = name.find(" @ ");
    if (cut != std::string_view::npos) {
        std::string_view programs = name.substr(0, cut), label = name.substr(cut + 3);
        const char* stage = label.starts_with("mesh")      ? "mesh draws"
                            : label.starts_with("vertex")  ? "draws"
                            : label.starts_with("compute") ? (label.find("ray traces") != std::string_view::npos
                                                                  ? "compute, ray traces"
                                                                  : "compute")
                                                           : "other";
        std::string pass(label);
        if (calls > 0 && tris == calls)
            pass += ", full-screen triangle";
        else if (tris > 0)
            pass += ", some full-screen triangles";
        if (programs.starts_with(DRAWS)) programs.remove_prefix(DRAWS.size());
        return {stage, pass, std::string(programs)};
    }
    if (name == START) return {"list start", std::string(name), {}};
    if (name.starts_with("layer: ")) return {"layer", std::string(name), {}};
    if (name.starts_with(BETWEEN)) return {"between lists", std::string(name), {}};
    if (name.starts_with(DRAWS)) return {"draws", {}, std::string(name.substr(DRAWS.size()))};
    return {"other", std::string(name), {}};
}

std::string csv_rows(const std::string& window, double elapsed, double frames, std::vector<Kind>& kinds) {
    std::stable_sort(kinds.begin(), kinds.end(), [](const Kind& a, const Kind& b) { return a.ms > b.ms; });
    std::string text;
    static const char* const QUEUES[2] = {"graphics", "compute"};
    for (auto& k : kinds) {
        Parts p = kind_parts(k.name, k.calls, k.tris);
        text += std::format("{},{:.1f},{:.0f},{},{},{},{},{},{:.4f},{:.2f},{:.2f},{:.2f},{:.3f}\n", window, elapsed, frames,
                            QUEUES[std::min<size_t>(k.queue, 1)], csv_quoted(p.stage), csv_quoted(p.pass), csv_quoted(p.shaders),
                            csv_quoted(k.name), k.ms / frames, double(k.stretches) / frames, double(k.calls) / frames,
                            double(k.tris) / frames, k.longest);
    }
    return text;
}

double elapsed_s() {
    std::lock_guard hold(g_first_lock);
    return g_first ? std::chrono::duration<double>(std::chrono::steady_clock::now() - *g_first).count() : 0.0;
}

void all_at_exit() {
    double frames = double(std::max<uint64_t>(g_run_frames.load(std::memory_order_relaxed), 1));
    std::vector<Kind> kinds;
    {
        std::lock_guard hold(g_run_lock);
        for (auto& [key, k] : g_run) kinds.push_back(k);
        g_run.clear();
    }
    std::stable_sort(kinds.begin(), kinds.end(), [](const Kind& a, const Kind& b) { return a.ms > b.ms; });
    double total[2] = {};
    for (auto& k : kinds)
        if (k.queue < 2 && !std::string_view(k.name).starts_with(BETWEEN)) total[k.queue] += k.ms;
    logf(Level::Info, TARGET,
         "the card's time by what ran (VICIOUS_CARD_TIMES=all), summary at exit over {:.0f} frames: {} kinds; graphics "
         "queue {:.2f} ms a frame in lists, compute queue {:.2f}; every kind follows as ms a frame (calls a frame, "
         "stretches a frame) [stage; pass]",
         frames, kinds.size(), total[0] / frames, total[1] / frames);
    static const char* const TAGS[2] = {"", " (compute queue)"};
    for (size_t i = 0; i * 50 < kinds.size(); i++) {
        std::string text;
        for (size_t j = i * 50; j < std::min(kinds.size(), i * 50 + 50); j++) {
            auto& k = kinds[j];
            Parts p = kind_parts(k.name, k.calls, k.tris);
            if (!text.empty()) text += "; ";
            text += std::format("{}{} {:.3f} ({:.1f}, {:.1f}) [{}; {}]", k.name, TAGS[std::min<size_t>(k.queue, 1)],
                                k.ms / frames, double(k.calls) / frames, double(k.stretches) / frames, p.stage, p.pass);
        }
        logf(Level::Info, TARGET, "  card time, every kind at exit, part {}: {}", i + 1, text);
    }
    csv_write(csv_rows("run", elapsed_s(), frames, kinds));
}

// The card's time of a report window by kind of work, one line.
void stages_line(const std::vector<Kind>& kinds, double frames) {
    std::map<std::string, std::pair<double, double>, std::less<>> by;  // ms, calls
    for (const Kind& k : kinds) {
        if (std::string_view(k.name).starts_with(BETWEEN)) continue;
        std::string stage = kind_parts(k.name, k.calls, k.tris).stage;
        if (k.queue != 0) stage += " (compute queue)";
        auto& [ms, calls] = by[stage];
        ms += k.ms;
        calls += double(k.calls);
    }
    std::vector<std::pair<std::string, std::pair<double, double>>> rows(by.begin(), by.end());
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.second.first > b.second.first; });
    std::string text;
    for (const auto& [stage, v] : rows) text += std::format("{}{} {:.2f} ({:.0f})", text.empty() ? "" : "; ", stage, v.first / frames, v.second / frames);
    logf(Level::Info, TARGET, "the card's time by kind of work, ms a frame (calls a frame) over {:.0f} frames: {}", frames, text);
}

void kinds_report(std::vector<Kind> kinds, double frames) {
    stages_line(kinds, frames);
    {
        std::lock_guard hold(g_first_lock);
        if (!g_first) {
            g_first = std::chrono::steady_clock::now();
            on_exit(all_at_exit);
        }
    }
    uint64_t window = g_windows.fetch_add(1, std::memory_order_relaxed);
    g_run_frames.fetch_add(uint64_t(frames), std::memory_order_relaxed);
    {
        std::lock_guard hold(g_run_lock);
        for (auto& k : kinds) {
            auto [it, made] = g_run.try_emplace({k.queue, k.name}, Kind{k.queue, k.name, 0, 0, 0, 0, 0});
            Kind& r = it->second;
            r.ms += k.ms;
            r.stretches += k.stretches;
            r.calls += k.calls;
            r.tris += k.tris;
            r.longest = std::max(r.longest, k.longest);
        }
    }
    double elapsed = elapsed_s();
    // `VICIOUS_CARD_TIMES_EVERY` (1 unless set): the file gets one window of
    // so many; the run's sums above take every one.
    static const uint64_t every = std::max<uint64_t>(1, std::strtoull(env("VICIOUS_CARD_TIMES_EVERY").c_str(), nullptr, 10));
    if (window % every != 0) return;
    try {
        std::thread([window, elapsed, frames, kinds = std::move(kinds)]() mutable {
            csv_write(csv_rows(std::to_string(window), elapsed, frames, kinds));
        }).detach();
    } catch (...) {
        log(Level::Warn, TARGET, "VICIOUS_CARD_TIMES=all: no thread to write card-times.csv; this window's rows are not written");
    }
}

// One queue's sums since the last report, taken in the frame that reports.
struct Taken {
    bool taken = false;
    uint64_t hz = 0;
    Gaps gaps;
    std::unordered_map<std::string, Sum> sums;
    Sum read;
};

std::atomic<bool> g_reporting{false};

// The report's sorting, naming and writing of what was taken.
void report_taken(double frames, std::array<Taken, 2>& taken) {
    bool every = all_kinds();
    std::vector<Kind> kinds;
    struct Row4 {
        double ms, n, longest;
        std::string name;
    };
    std::vector<Row4> all;
    std::pair<double, size_t> queues[2] = {};
    std::unordered_map<std::string, double> last_stage;
    std::vector<std::string> stood;
    static const char* const TAGS[2] = {"", " (compute queue)"};
    for (size_t queue = 0; queue < 2; queue++) {
        Taken& t = taken[queue];
        if (!t.taken) continue;
        const uint64_t hz = t.hz;
        Gaps& gaps = t.gaps;
        std::unordered_map<std::string, Sum>& sums = t.sums;
        auto ms = [&](uint64_t ticks) { return double(ticks) * 1e3 / double(hz); };
        double sum_ms = 0;
        for (auto& [name, s] : sums) sum_ms += ms(s.ticks);
        queues[queue] = {sum_ms / frames, sums.size()};
        std::string tag = TAGS[queue];
        for (auto& [name, s] : sums) {
            std::string_view n = name;
            if (n.starts_with(DRAWS)) {
                std::string_view programs = n.substr(DRAWS.size());
                size_t cut = programs.rfind(" + ");
                std::string_view last = cut == std::string_view::npos ? programs : programs.substr(cut + 3);
                last_stage[std::string(last)] += ms(s.ticks) / frames;
            }
        }
        for (auto& [name, s] : sums) {
            if (every) kinds.push_back(kind_of(queue, name, s, ms(s.ticks), ms(s.longest)));
            all.push_back({ms(s.ticks) / frames, double(s.stretches) / frames, ms(s.longest), name + tag});
        }
        auto gap = [&](const Sum& s, std::string name) {
            if (s.stretches == 0) return;
            if (every) {
                std::string bare = name;
                if (!tag.empty() && bare.ends_with(tag)) bare.resize(bare.size() - tag.size());
                kinds.push_back(kind_of(queue, bare, s, ms(s.ticks), ms(s.longest)));
            }
            all.push_back({ms(s.ticks) / frames, double(s.stretches) / frames, ms(s.longest), std::move(name)});
        };
        std::string b(BETWEEN);
        gap(gaps.all, b + tag);
        gap(gaps.inside, b + ": lists of one submission" + tag);
        gap(gaps.unsent, b + ": a submission not yet sent" + tag);
        gap(gaps.sent, b + ": a submission sent and not begun" + tag);
        for (size_t behind = 0; behind < 8; behind++) {
            const Sum& s = gaps.sent_behind[behind];
            if (s.stretches > 0) {
                const Sum &late = gaps.sent_late[behind], &lead = gaps.sent_lead[behind];
                stood.push_back(std::format(
                    "{}{} {:.3f} ms in {:.1f} stretches, of them {:.3f} ms in {:.1f} before a submission sent under {} "
                    "ms before the list ahead of it ended or after; {:.1f} were sent before that, by {:.2f} ms on "
                    "average and {:.2f} at most",
                    behind_name(uint8_t(behind)), tag, ms(s.ticks) / frames, double(s.stretches) / frames,
                    ms(late.ticks) / frames, double(late.stretches) / frames, SENT_LATE_MS,
                    double(lead.stretches) / frames, ms(lead.ticks) / double(std::max<uint64_t>(lead.stretches, 1)),
                    ms(lead.longest)));
            }
            gap(s, std::format("{}: a submission sent and not begun, {}{}", b, behind_name(uint8_t(behind)), tag));
        }
        gap(gaps.unknown, b + ": when a submission was sent not read" + tag);
        Sum read = t.read;
        read.ticks *= PROBE_EVERY;
        read.stretches *= PROBE_EVERY;
        gap(read, std::format("{}: the lists' read-backs of their timestamps, by one in {} measured{}", b, PROBE_EVERY, tag));
        if (queue == GRAPHICS) {
            std::vector<std::pair<std::string, Sum>> after(gaps.after.begin(), gaps.after.end());
            std::stable_sort(after.begin(), after.end(), [](auto& x, auto& y) { return x.second.ticks > y.second.ticks; });
            for (size_t i = 0; i < after.size() && i < 3; i++)
                gap(after[i].second, std::format("{}: a list the queue had and not begun, after {}", b, after[i].first));
        }
    }
    std::stable_sort(all.begin(), all.end(), [](const Row4& a, const Row4& b) { return a.ms > b.ms; });
    std::string heaviest;
    for (size_t i = 0; i < all.size() && i < 40; i++) {
        if (!heaviest.empty()) heaviest += "; ";
        heaviest += std::format("{} {:.3f} ({:.1f}, {:.3f})", all[i].name, all[i].ms, all[i].n, all[i].longest);
    }
    if (every && all.size() > 40) heaviest += std::format("; and {} kinds more (all in card-times.csv)", all.size() - 40);
    std::vector<std::pair<std::string, double>> stages(last_stage.begin(), last_stage.end());
    std::stable_sort(stages.begin(), stages.end(), [](auto& x, auto& y) { return x.second > y.second; });
    std::string draws;
    for (size_t i = 0; i < stages.size() && i < 30; i++) {
        if (!draws.empty()) draws += "; ";
        draws += std::format("{} {:.3f}", stages[i].first, stages[i].second);
    }
    logf(Level::Info, TARGET,
         "the card's time by what ran (VICIOUS_CARD_TIMES), per frame over {:.0f} frames: graphics queue {:.2f} ms in {} "
         "kinds, compute queue {:.2f} ms in {} kinds, {:.1f} marks not taken (list full); the heaviest as ms a frame "
         "(stretches a frame, the longest stretch in ms): {}; the draws of all pipelines by their last stage's program "
         "(the pixel program where there is one), the heaviest thirty of {} as ms a frame: {}",
         frames, queues[0].first, queues[0].second, queues[1].first, queues[1].second,
         double(g_full.exchange(0, std::memory_order_relaxed)) / frames, heaviest, stages.size(), draws);
    if (every) kinds_report(std::move(kinds), frames);
    if (!stood.empty()) {
        std::string text;
        for (auto& s : stood) {
            if (!text.empty()) text += "; ";
            text += s;
        }
        logf(Level::Info, TARGET,
             "the time submissions stood sent and not begun (VICIOUS_CARD_TIMES), per frame over {:.0f} frames, by the "
             "waits put on their queue ahead of them: {}",
             frames, text);
    }
}

void report() {
    if (!times()) return;
    double frames = double(std::max<uint64_t>(g_frames.exchange(0, std::memory_order_relaxed), 1));
    auto taken = std::make_shared<std::array<Taken, 2>>();
    for (size_t queue = 0; queue < 2; queue++) {
        Taken& t = (*taken)[queue];
        uint64_t now = 0;
        const bool have_hz = vicious_gpu_queue_clock(queue, &now, &t.hz) && t.hz != 0;
        t.gaps = between(queue, have_hz ? t.hz * SENT_LATE_MS / 1000 : 0);
        {
            std::lock_guard hold(g_sums_lock[queue]);
            if (g_sums[queue].empty()) continue;
            t.sums.swap(g_sums[queue]);
        }
        if (!have_hz) continue;
        {
            std::lock_guard hold(g_read_backs_lock[queue]);
            t.read = g_read_backs[queue];
            g_read_backs[queue] = Sum{};
        }
        t.taken = true;
    }
    vicious_gpu_framewaits_report(frames);
    vicious_gpu_tablefill_report(frames);
    // One report thread at a time; while one still runs, this one is read here.
    if (report_thread() && !g_reporting.exchange(true)) {
        try {
            std::thread([frames, taken] {
                report_taken(frames, *taken);
                g_reporting.store(false);
            }).detach();
            return;
        } catch (...) {
            g_reporting.store(false);
        }
    }
    report_taken(frames, *taken);
}

// ---- names ----

const char* format_name(int32_t format) {
    switch (format) {
    case 0: return "unknown";
    case 2: return "RGBA32F";
    case 9: return "RGBA16_TYPELESS";
    case 10: return "RGBA16F";
    case 11: return "RGBA16_UNORM";
    case 16: return "RG32F";
    case 19: return "R32G8X24_TYPELESS";
    case 20: return "D32S8";
    case 24: return "RGB10A2";
    case 26: return "R11G11B10F";
    case 27: return "RGBA8_TYPELESS";
    case 28: return "RGBA8";
    case 29: return "RGBA8_SRGB";
    case 34: return "RG16F";
    case 35: return "RG16_UNORM";
    case 39: return "R32_TYPELESS";
    case 40: return "D32";
    case 41: return "R32F";
    case 42: return "R32_UINT";
    case 44: return "R24G8_TYPELESS";
    case 45: return "D24S8";
    case 49: return "RG8";
    case 53: return "R16_TYPELESS";
    case 54: return "R16F";
    case 55: return "D16";
    case 56: return "R16_UNORM";
    case 57: return "R16_UINT";
    case 61: return "R8";
    case 62: return "R8_UINT";
    case 87: return "BGRA8";
    case 91: return "BGRA8_SRGB";
    default: return "other";
    }
}

const std::unordered_map<std::string, std::string>& shader_names() {
    static const std::unordered_map<std::string, std::string> names = [] {
        std::unordered_map<std::string, std::string> out;
        std::string path = env("VICIOUS_SHADER_NAMES");
        if (path.empty()) return out;
        std::ifstream file(path, std::ios::binary);
        std::string line;
        while (std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t tab = line.find('\t');
            if (tab == std::string::npos) continue;
            size_t end = line.find('\t', tab + 1);
            std::string name = line.substr(tab + 1, end == std::string::npos ? std::string::npos : end - tab - 1);
            if (!name.empty()) out.emplace(line.substr(0, tab), name);
        }
        return out;
    }();
    return names;
}

// Names are made once and live as long as the program.
const char* leak(std::string text) {
    auto* kept = new std::string(std::move(text));
    return kept->c_str();
}

// One kept copy of each name: the same text gives the same pointer, so a
// pipeline's name made again at another bind is the same kind, not a new one.
const char* intern(std::string text) {
    static std::mutex lock;
    static std::unordered_map<std::string, const char*> kept;
    std::lock_guard hold(lock);
    if (const auto it = kept.find(text); it != kept.end()) return it->second;
    const char* made = leak(text);
    kept.emplace(std::move(text), made);
    return made;
}

std::string program(std::string_view stage, std::string_view hash) {
    auto& names = shader_names();
    auto it = names.find(std::string(hash));
    if (it == names.end()) return std::format("{} {}", stage, hash);
    if (times()) return std::format("{} [{} {}]", it->second, stage, hash);
    return it->second;
}

}  // namespace

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

int32_t vicious_gpu_cardzones_times(void) { return times() ? 1 : 0; }
int32_t vicious_gpu_cardzones_all_kinds(void) { return all_kinds() ? 1 : 0; }
int32_t vicious_gpu_cardzones_on(void) { return on() ? 1 : 0; }

void vicious_gpu_cardzones_frame(void) {
    if (times()) g_frames.fetch_add(1, std::memory_order_relaxed);
}

void vicious_gpu_cardzones_title_records(const char* what, size_t len, const char** was, size_t* was_len) {
    *was = t_scope.data();
    *was_len = t_scope.size();
    t_scope = what ? std::string_view(what, len) : std::string_view();
}

void* vicious_gpu_cardzones_onlist_new(void) { return new OnList; }
void vicious_gpu_cardzones_onlist_drop(void* zones) { delete static_cast<OnList*>(zones); }
void vicious_gpu_cardzones_onlist_reset(void* zones) { static_cast<OnList*>(zones)->reset(); }

// The key a mark of `what` has in this scope when it is wanted, else 0.
uint64_t vicious_gpu_cardzones_mark_key(void* zones, uint64_t what) {
    auto* z = static_cast<OnList*>(zones);
    if (!on()) return 0;
    uint64_t now = z->key.load(std::memory_order_relaxed);
    if (light() && now != 0) return 0;
    uint64_t scope = t_scope.empty() ? 0 : _rotl64(uint64_t(t_scope.data()), 32);
    uint64_t key = (what ^ scope) | 1;
    if (all_kinds()) z->calls.fetch_add(1, std::memory_order_relaxed);
    return now == key ? 0 : key;
}

void vicious_gpu_cardzones_marked(void* list, void* zones, uint64_t key, const char* name, size_t len, int32_t is_static) {
    marked(static_cast<ID3D12GraphicsCommandList*>(list), *static_cast<OnList*>(zones), key, t_scope,
           Name(std::string_view(name, len), is_static != 0));
}

// A draw's key for the marks: its pipeline, and with `=all` its targets.
uint64_t vicious_gpu_cardzones_draw_key(uint64_t pso, int32_t compute, uint64_t targets_key) {
    return !compute && all_kinds() ? pso ^ _rotl64(targets_key, 29) : pso;
}

void vicious_gpu_cardzones_triangle(void* zones, uint32_t vertices, uint32_t instances) {
    if (vertices == 3 && instances == 1 && all_kinds())
        static_cast<OnList*>(zones)->tris.fetch_add(1, std::memory_order_relaxed);
}

void vicious_gpu_cardzones_close(void* list, void* zones) {
    if (!on()) return;
    close_on(static_cast<ID3D12GraphicsCommandList*>(list), *static_cast<OnList*>(zones));
}

void vicious_gpu_cardzones_landed(size_t queue, void* zones, vicious_gpu_sending sent) {
    if (!on()) return;
    landed_on(queue, *static_cast<OnList*>(zones), sent);
}

void vicious_gpu_cardzones_layer(void* list, int32_t ahead, const char* name, size_t len) {
    if (!on() || !(times() || tracy_connected())) return;
    Layer* layer = nullptr;
    {
        std::lock_guard hold(g_spare_lock);
        if (!g_spare.empty()) {
            layer = g_spare.back();
            g_spare.pop_back();
        }
    }
    if (!layer) {
        auto s = stamps(3);
        if (!s) return;
        layer = new Layer;
        layer->zones.marks.stamps = std::move(s);
    }
    layer->zones.reset();
    layer->list = size_t(list);
    layer->queue = GRAPHICS;
    layer->ahead = ahead != 0;
    layer->at.reset();
    layer->sent = {};
    marked(static_cast<ID3D12GraphicsCommandList*>(list), layer->zones, uint64_t(size_t(name)) | 1, {},
           Name(std::string_view(name, len), true));
    t_layers.push_back(layer);
}

void vicious_gpu_cardzones_layer_close(void* list) {
    if (!on()) return;
    for (auto it = t_layers.rbegin(); it != t_layers.rend(); ++it) {
        Layer* l = *it;
        bool open;
        {
            std::lock_guard hold(l->zones.lock);
            open = l->zones.marks.closed == 0;
        }
        if (l->list == size_t(list) && open) {
            close_on(static_cast<ID3D12GraphicsCommandList*>(list), l->zones);
            if (l->ahead && times()) l->sent = sending_now(GRAPHICS);
            break;
        }
    }
}

void vicious_gpu_cardzones_behind(size_t queue, uint8_t what) {
    if (times()) g_waits[queue].fetch_or(what, std::memory_order_relaxed);
}

void vicious_gpu_cardzones_sending(size_t queue) {
    if (!times()) return;
    if (t_sent_at.submission == 0)
        t_sent_at = sending_now(queue);
    else
        g_waits[queue].store(0, std::memory_order_relaxed);
}

vicious_gpu_sending vicious_gpu_cardzones_sent_at(void) {
    vicious_gpu_sending s = t_sent_at;
    t_sent_at = {};
    return s;
}

void vicious_gpu_cardzones_layers_before(size_t run, size_t queue) { layers_before(run, queue); }

// This thread's layers, sorted for a submission of `runs` runs: their
// number; each taken with `vicious_gpu_cardzones_layers_take`.
size_t vicious_gpu_cardzones_layers_sent(size_t runs, size_t queue) {
    if (!on()) return 0;
    layers_before(runs, queue);
    t_sent.swap(t_layers);
    t_layers.clear();
    std::stable_sort(t_sent.begin(), t_sent.end(), [](Layer* a, Layer* b) {
        size_t x = a->at.value_or(0), y = b->at.value_or(0);
        return x != y ? x < y : (a->ahead && !b->ahead);
    });
    std::reverse(t_sent.begin(), t_sent.end());
    return t_sent.size();
}

void* vicious_gpu_cardzones_layers_take(void) {
    if (t_sent.empty()) return nullptr;
    Layer* l = t_sent.back();
    t_sent.pop_back();
    return l;
}

void vicious_gpu_cardzones_layers_unread(void) {
    if (!on()) return;
    t_sent_at = {};
    std::lock_guard hold(g_spare_lock);
    g_spare.insert(g_spare.end(), t_layers.begin(), t_layers.end());
    t_layers.clear();
}

// The first of `layers` that ran by run `run` landed: read and kept as
// spares (the caller lets go of them); their number.
size_t vicious_gpu_cardzones_layers_landed(void* const* layers, size_t len, size_t run, vicious_gpu_sending sent) {
    size_t n = 0;
    while (n < len && static_cast<Layer*>(layers[n])->at.value_or(0) <= run) n++;
    for (size_t i = 0; i < n; i++) {
        Layer* l = static_cast<Layer*>(layers[i]);
        landed_on(l->queue, l->zones, l->ahead ? l->sent : sent);
        to_spare(l);
    }
    return n;
}

void vicious_gpu_cardzones_layer_drop(void* layer) { delete static_cast<Layer*>(layer); }

void vicious_gpu_cardzones_report(void) { report(); }

// A pipeline's card name from its stages' programs (`stage`, `hash` pairs).
const char* vicious_gpu_cardzones_pipeline_name(int32_t compute, const char* const* stages, const size_t* stage_lens,
                                                const char* const* hashes, const size_t* hash_lens, size_t count) {
    std::string programs;
    for (size_t i = 0; i < count; i++) {
        if (i) programs += " + ";
        programs += program(std::string_view(stages[i], stage_lens[i]), std::string_view(hashes[i], hash_lens[i]));
    }
    if (compute) return intern(count == 0 ? std::string("dispatches") : programs);
    return intern(count == 0 ? std::string("draws") : std::string(DRAWS) + programs);
}

// A pipeline's name with its targets (`=all`), kept per thread by shape.
const char* vicious_gpu_cardzones_pipeline_at(const char* programs, size_t programs_len, int32_t compute, int32_t mesh,
                                              int32_t traces, const vicious_gpu_targets* t) {
    struct Key {
        size_t programs;
        vicious_gpu_targets shape;
        bool operator<(const Key& o) const {
            auto a = std::tie(programs, shape.width, shape.height, shape.count, shape.has_depth, shape.depth);
            auto b = std::tie(o.programs, o.shape.width, o.shape.height, o.shape.count, o.shape.has_depth, o.shape.depth);
            if (a != b) return a < b;
            return std::memcmp(shape.formats, o.shape.formats, sizeof shape.formats) < 0;
        }
    };
    thread_local std::map<Key, const char*> names;
    vicious_gpu_targets shape{};
    if (!compute) shape = *t;
    Key key{size_t(programs), shape};
    auto it = names.find(key);
    if (it != names.end()) return it->second;
    std::string rt = traces ? ", ray traces" : "";
    std::string label;
    if (compute) {
        label = "compute" + rt;
    } else {
        const char* kind = mesh ? "mesh" : "vertex";
        uint64_t w = shape.width;
        uint32_t h = shape.height;
        if (shape.count == 0 && shape.has_depth)
            label = std::format("{}, depth only {}x{} {}", kind, w, h, format_name(shape.depth));
        else if (shape.count == 0)
            label = std::format("{}, no target", kind);
        else {
            std::string formats;
            for (size_t i = 0; i < std::min<size_t>(shape.count, 8); i++) {
                if (i) formats += "/";
                formats += format_name(shape.formats[i]);
            }
            label = std::format("{}, {}x{} {} target{} [{}]", kind, w, h, shape.count, shape.count == 1 ? "" : "s", formats);
        }
        if (shape.count > 0 && shape.has_depth) label += std::format(" + depth {}", format_name(shape.depth));
        label += rt;
    }
    const char* made = leak(std::format("{} @ {}", std::string_view(programs, programs_len), label));
    names.emplace(key, made);
    return made;
}

}  // extern "C"
