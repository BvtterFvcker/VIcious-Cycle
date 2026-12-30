// The performance panel, in the output's top left corner (show_in_corner):
// the title's frame rate and frame time over the last second (with the rate
// frame generation presents at, while it runs, in brackets after the
// title's) and a graph of the last frames' times, the same pair for the
// slowest hundredth and thousandth of the last minute's frames, for its
// longest frame and its median, what holds the frames back (limit_row), how
// busy the card and the PC's processors are, each with its busiest and a
// graph, the PC's memory the game takes, the card's in use of what Windows
// gives and what of it each of the layer's pools holds
// (cpp\gpu\memory\hostmem.cpp), the host pipelines made and being made, how
// long the game has run, and where the camera is.
// Toggled with F1 (cpp\hle\input), shown from the start with
// VICIOUS_PERF_OVERLAY=1 (or =fps for the frame rate alone, =gpu or =cpu for
// the rate with that part, =place for the rate with where the camera is, for
// a picture sent with a fault). The launcher picks it. With
// VICIOUS_PERF_WINDOW=1 it shows in a window of its own (panelwindow.cpp).
//
// Hidden, a present reads one atomic here. Shown, each of the title's frames
// at the host's present notes its time (frame), and four times a second the
// panel is made anew from counts kept elsewhere: atomics, the frame line's
// per-second figures (second) and the system's memory queries; no lock of
// the submission path is taken.
#include "gpu/present/overlay.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <deque>
#include <format>
#include <limits>
#include <mutex>
#include <numeric>
#include <string_view>
#include <utility>

#include "bridge/gpuhost.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpupresent.h"
#include "core/pc.h"
#include "gpu/common.h"
#include "gpu/memory/shared.h"
#include "vicious_version.h"

namespace vicious::gpu::present {
namespace {

// Toggles of the panel so far, odd while it shows; UNREAD until the
// environment was read.
constexpr uint32_t UNREAD = UINT32_MAX;
std::atomic<uint32_t> TOGGLES{UNREAD};

// What the panel holds while it shows: everything, the frame rate alone, or
// the rate and the frames' graph with the card's part or the processors', or
// the rate and the position part (its value is its mode's, vicious_gpu_perf_mode).
enum Style : uint32_t { FULL = 0, RATE_ONLY = 1, GPU_ONLY = 2, CPU_ONLY = 3, PLACE_ONLY = 5 };
std::atomic<uint32_t> STYLE{FULL};

// TOGGLES, read from the environment the first time.
uint32_t toggles() {
    const uint32_t t = TOGGLES.load(std::memory_order_acquire);
    if (t != UNREAD) return t;
    std::string v = vicious::gpu::env("VICIOUS_PERF_OVERLAY");
    const auto first = v.find_first_not_of(" \t\r\n");
    v = first == std::string::npos ? std::string() : v.substr(first, v.find_last_not_of(" \t\r\n") - first + 1);
    const bool on = !(v.empty() || v == "0");
    if (v == "fps") STYLE.store(RATE_ONLY, std::memory_order_relaxed);
    if (v == "gpu") STYLE.store(GPU_ONLY, std::memory_order_relaxed);
    if (v == "cpu") STYLE.store(CPU_ONLY, std::memory_order_relaxed);
    if (v == "place") STYLE.store(PLACE_ONLY, std::memory_order_relaxed);
    uint32_t expected = UNREAD;
    TOGGLES.compare_exchange_strong(expected, on ? 1u : 0u, std::memory_order_acq_rel, std::memory_order_acquire);
    return TOGGLES.load(std::memory_order_acquire);
}

// Swap chain presents so far, on either path (the title's frames, and frame
// generation's own with them).
std::atomic<uint64_t> PRESENTS{0};

// The card's busy share of the frame line's last second in percent, as f32
// bits (NaN before the first).
std::atomic<uint32_t> BUSY{UINT32_MAX};
// The title's frames that reached the present so far.
std::atomic<uint64_t> FRAMES{0};

using Clock = std::chrono::steady_clock;

// The panel's width in characters. The graph has a bar for each three
// pixels of it before scaling (GRAPH frames).
constexpr uint16_t COLUMNS = 30;
// The panel's width with the frame rate alone.
constexpr uint16_t RATE_COLUMNS = 16;
constexpr size_t GRAPH = size_t(COLUMNS) * 4;
// How often the panel is made anew.
constexpr auto REFRESH = std::chrono::milliseconds(250);
// The frames the rate and the time are of: the last second's.
constexpr float RATE_OVER_MS = 1000.0f;
// The frames the lows and the longest frame are of: the last minute's.
constexpr float LOWS_OVER_MS = 60'000.0f;
// The lows have a figure from this many frames on.
constexpr size_t LOWS_LEAST = 100;
// The samples of the presents' count the presented rate is over (the last
// second's, at REFRESH).
constexpr size_t PRESENT_SAMPLES = 5;
// The card's and the processors' figures as they are written: of the last two
// seconds (STEADY_SAMPLES readings at REFRESH), and new once a second. Their
// graphs move at every REFRESH.
constexpr size_t STEADY_SAMPLES = 9;
constexpr auto STEADY_REFRESH = std::chrono::seconds(1);

// The processors' use over the last second, in percent.
struct Cpu {
    bool known = false;
    // Of all processors, of the busiest one, and the process's of all.
    float all = 0;
    float busiest = 0;
    float process = 0;
    // The processors at 5% or more, and each one's use.
    size_t in_use = 0;
    std::vector<float> each;
};

// The processors' times since the system's start and the process's, in
// 100 ns: each processor's idle and whole time.
struct CpuTimes {
    std::vector<std::pair<uint64_t, uint64_t>> each;
    uint64_t process = 0;
};

// The system's own query, null where ntdll has none.
using SystemQuery = LONG(WINAPI*)(int, void*, ULONG, ULONG*);
SystemQuery system_query() {
    static const SystemQuery query = reinterpret_cast<SystemQuery>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation")));
    return query;
}

// Every processor's times (of the process's group), by the system's own
// table of them; empty where it does not give it.
CpuTimes cpu_times() {
    struct Entry {
        int64_t idle, kernel, user, dpc, interrupt;
        uint32_t interrupts, pad;
    };
    static_assert(sizeof(Entry) == 48);
    const SystemQuery query = system_query();
    constexpr int kEach = 8;
    CpuTimes t;
    Entry entries[64] = {};
    ULONG size = 0;
    if (!query || query(kEach, entries, sizeof(entries), &size) < 0) return t;
    // (a processor's kernel time holds its idle time)
    for (size_t i = 0; i < std::min<size_t>(size / sizeof(Entry), 64); ++i)
        t.each.emplace_back(uint64_t(entries[i].idle), uint64_t(entries[i].kernel + entries[i].user));
    FILETIME made, ended, kernel, user;
    if (GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user)) {
        const auto whole = [](const FILETIME& f) { return uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime; };
        t.process = whole(kernel) + whole(user);
    }
    return t;
}

// The use between two readings.
Cpu cpu_between(const CpuTimes& a, const CpuTimes& b) {
    Cpu c;
    if (a.each.empty() || a.each.size() != b.each.size()) return c;
    uint64_t idle = 0, whole = 0;
    for (size_t i = 0; i < b.each.size(); ++i) {
        const uint64_t w = b.each[i].second - a.each[i].second;
        const uint64_t f = std::min(b.each[i].first - a.each[i].first, w);
        idle += f;
        whole += w;
        const float use = w ? 100.0f * float(w - f) / float(w) : 0.0f;
        c.busiest = std::max(c.busiest, use);
        if (use >= 5.0f) ++c.in_use;
        c.each.push_back(use);
    }
    if (whole == 0) return c;
    c.known = true;
    c.all = 100.0f * float(whole - idle) / float(whole);
    c.process = std::min(100.0f * float(b.process - a.process) / float(whole), 100.0f);
    return c;
}

// What the panel is made from, kept while it shows.
struct Sampler {
    // The readings of the last two seconds, oldest first, and the use over the
    // last one (the graph's).
    std::deque<CpuTimes> readings;
    Cpu cpu;
    // The figures as written (STEADY_REFRESH), and when they were made.
    Cpu steady_cpu;
    float steady_card = std::numeric_limits<float>::quiet_NaN();
    std::optional<Clock::time_point> steadied;
    // The card's and the processors' use at the last GRAPH refreshes, in
    // percent, oldest first.
    std::deque<float> card;
    std::deque<float> processors;
    // The TOGGLES it was started at: shown again, it starts anew.
    uint32_t toggles = 0;
    Clock::time_point last;
    // The last frames' times, milliseconds, oldest first.
    std::deque<float> times;
    // The times of the last LOWS_OVER_MS of frames, oldest first, and their
    // sum.
    std::deque<float> minute;
    float minute_ms = 0;
    std::optional<Clock::time_point> refreshed;
    // The presents' count at the last refreshes, oldest first.
    std::deque<std::pair<Clock::time_point, uint64_t>> presents;

    Panel panel() const;
};

std::mutex SAMPLER_LOCK;
std::optional<Sampler> SAMPLER;

Span span(uint16_t column, std::string text, Tone tone) { return Span{column, std::move(text), tone}; }

uint16_t count_of(const std::string& text) { return uint16_t(chars(text).size()); }

// A span that ends at the panel's right edge.
Span right(std::string text, Tone tone) {
    const uint16_t n = count_of(text);
    return span(COLUMNS > n ? uint16_t(COLUMNS - n) : 0, std::move(text), tone);
}

// A row of a label at the left and its value at the right.
Row line(std::string_view label, std::string value, Tone tone) {
    Row row;
    row.spans = {span(0, std::string(label), Tone::Dim), right(std::move(value), tone)};
    return row;
}

// A part's name over its rows.
Row section(std::string_view name) {
    Row row;
    row.spans = {span(0, std::string(name), Tone::Value)};
    return row;
}

// A frame time as the rate it makes and itself, in the columns every such
// row shares: "<rate> fps  <time> ms", the time with a decimal under 100 ms.
std::string rate_and_time(float ms) {
    const std::string time = ms < 99.95f ? std::format("{:.1f}", ms) : std::format("{:.0f}", ms);
    return std::format("{:>3.0f} fps {:>6} ms", 1000.0f / std::max(ms, 0.001f), time);
}

double gb(uint64_t bytes) { return double(bytes) / double(1u << 30); }

// A size as the pools' rows give it: GB with a decimal from 1 GB on, else
// MB.
std::string size_text(uint64_t bytes) {
    return bytes >= (uint64_t(1) << 30) ? std::format("{:.1f} GB", gb(bytes)) : std::format("{} MB", bytes >> 20);
}

// A pool's colour, distinct from the others' on the panel's dark ground
// (the pools in hostmem.cpp's order).
constexpr Rgb POOL_COLOURS[13] = {
    {86, 156, 255},   // streamed
    {255, 146, 72},   // textures
    {96, 206, 124},   // copies
    {236, 206, 76},   // fed heap
    {184, 124, 255},  // geometry
    {255, 98, 124},   // ray tracing
    {80, 214, 214},   // bind
    {244, 124, 206},  // frame generation
    {140, 232, 176},  // sharpen
    {168, 196, 92},   // upload
    {204, 164, 126},  // read back
    {164, 164, 196},  // diagnostics
    {226, 232, 120},  // alias pool
};

// The rate frame generation presents at, in the head.
constexpr Rgb GENERATED = {96, 236, 224};

// The card's graph and the processors'.
constexpr Rgb GPU_COLOUR = {184, 124, 255};
constexpr Rgb CPU_COLOUR = {96, 236, 224};

// The free space of the layer's heaps, what is under ROW_LEAST together,
// and the card's memory no pool names.
constexpr Rgb FREE = {136, 108, 178};
constexpr Rgb OTHER = {152, 134, 172};
constexpr Rgb UNNAMED = {88, 64, 116};

// A pool with less than this on the card has no row of its own.
constexpr uint64_t ROW_LEAST = uint64_t(64) << 20;

// The card's place in the layer's memory account.
constexpr size_t CARD = 0;

Row meter(std::vector<std::pair<uint16_t, Rgb>> parts, std::optional<uint16_t> mark, uint8_t thick) {
    Row row;
    row.band.kind = Band::Meter;
    row.band.parts = std::move(parts);
    row.band.mark = mark;
    row.band.thick = thick;
    return row;
}

// The position part. The title's camera as it recorded its last upscaler
// dispatch: x, y, z, heading and pitch in degrees, and the frame it was seen
// at (0: never).
constexpr float DEGREES = 57.29577951308232f;
constexpr uint64_t CAMERA_FRAMES = 60;  // older than this: no upscaler dispatch comes
using CameraSource = int32_t (*)(vicious_gpu_dlssfg_camera_t* out);
using PlayerSource = uint32_t (*)(float place[4], int32_t clock[2]);
std::atomic<CameraSource> CAMERA_SOURCE{nullptr};
std::atomic<PlayerSource> PLAYER_SOURCE{nullptr};
std::atomic<float> CAMERA[5]{};
std::atomic<uint64_t> CAMERA_FRAME{0};

struct Place {
    std::string_view whose = "camera";
    std::string at = "-", looking = "-", clock = "-";
    // The heading by its compass point, and the pitch, in words.
    std::string facing = "-", tilt = "-";
};

// A heading as the compass point nearest to it, with its degrees.
std::string facing_text(float heading) {
    constexpr std::string_view POINTS[8] = {"north", "northwest", "west", "southwest", "south", "southeast", "east", "northeast"};
    const long at = std::isfinite(heading) ? std::lround(std::remainder(heading, 360.0f) / 45.0f) : 0;
    return std::format("{}, {:.0f}", POINTS[size_t(at + 8) % 8], heading);
}

std::string tilt_text(float pitch) {
    const long by = std::isfinite(pitch) ? std::lround(pitch) : 0;
    return by == 0 ? std::string("level") : std::format("{} {}", std::labs(by), by < 0 ? "down" : "up");
}

// Where the camera is and looks, as a camera route takes them (heading 0
// along +y, growing towards -x); without the upscaler's dispatch the player's
// place and heading; and the game's clock.
Place place_now() {
    Place p;
    float place[4] = {};
    int32_t clock[2] = {};
    const PlayerSource player = PLAYER_SOURCE.load(std::memory_order_acquire);
    const uint32_t got = player ? player(place, clock) : 0;
    if (got & 2) p.clock = std::format("{:02}:{:02}", clock[0], clock[1]);
    const uint64_t seen = CAMERA_FRAME.load(std::memory_order_acquire);
    if (seen != 0 && FRAMES.load(std::memory_order_relaxed) < seen + CAMERA_FRAMES) {
        float c[5];
        for (size_t i = 0; i < 5; ++i) c[i] = CAMERA[i].load(std::memory_order_relaxed);
        p.at = std::format("{:.1f}, {:.1f}, {:.1f}", c[0], c[1], c[2]);
        p.looking = std::format("{:.0f}, pitch {:.0f}", c[3], c[4]);
        p.facing = facing_text(c[3]);
        p.tilt = tilt_text(c[4]);
    } else if (got & 1) {
        p.whose = "player";
        p.at = std::format("{:.1f}, {:.1f}, {:.1f}", place[0], place[1], place[2]);
        p.looking = std::format("{:.0f}", place[3]);
        p.facing = facing_text(place[3]);
    }
    return p;
}

void place_rows(std::vector<Row>& rows) {
    Place p = place_now();
    rows.push_back(section(p.whose == "player" ? "PLAYER POSITION" : "CAMERA POSITION"));
    rows.push_back(line("at", std::move(p.at), Tone::Value));
    rows.push_back(line("facing", std::move(p.facing), Tone::Value));
    rows.push_back(line("tilt", std::move(p.tilt), Tone::Value));
    rows.push_back(line("time scale", std::move(p.clock), Tone::Value));
}

// The card's memory by the layer's pools, under the VRAM row: a bar of the
// pools and the free space of the layer's heaps stacked, largest first, and
// the memory no pool names after them, on a scale whose whole width is the
// larger of `budget` and `used` (or of what the pools hold), with a mark at
// the budget; then, largest first, a row for each of these of ROW_LEAST or
// more, its name in its colour and its size, with a bar of its share of the
// same scale under it; the smaller ones, whatever they are, in one row.
void memory(std::vector<Row>& rows, uint64_t budget, uint64_t used) {
    vicious_gpu_account a{};
    vicious_gpu_hostmem_now(&a);
    struct Part {
        std::string name;
        uint64_t bytes;
        Rgb colour;
    };
    std::vector<Part> parts;
    size_t pools[13] = {};
    uint64_t bytes[13] = {};
    const size_t n = vicious_gpu_hostmem_largest(&a, CARD, pools, bytes);
    for (size_t i = 0; i < n; ++i) {
        size_t len = 0;
        const char* name = vicious_gpu_hostmem_pool_name(pools[i], &len);
        parts.push_back(Part{std::string(name, len), bytes[i], pools[i] < 13 ? POOL_COLOURS[pools[i]] : OTHER});
    }
    if (a.free[CARD] > 0) parts.push_back(Part{"heaps' free space", a.free[CARD], FREE});
    std::stable_sort(parts.begin(), parts.end(), [](const Part& x, const Part& y) { return x.bytes > y.bytes; });
    const uint64_t named = vicious_gpu_hostmem_total(&a, CARD);
    const uint64_t unnamed = used > named ? used - named : 0;
    const uint64_t scale = std::max({budget, used, named, uint64_t(1)});
    // (`b` is at most `scale`, so the product fits for any memory below
    // 2^48 bytes)
    const auto share = [&](uint64_t b) { return uint16_t(std::min(b, scale) * 0xFFFF / scale); };
    std::vector<std::pair<uint16_t, Rgb>> stacked;
    for (const Part& p : parts) stacked.emplace_back(share(p.bytes), p.colour);
    stacked.emplace_back(share(unnamed), UNNAMED);
    rows.push_back(meter(std::move(stacked), share(budget), 4));
    if (unnamed > 0) {
        const auto at = std::find_if(parts.begin(), parts.end(), [&](const Part& p) { return p.bytes < unnamed; });
        parts.insert(at, Part{"named by no pool", unnamed, UNNAMED});
    }
    uint64_t lesser = 0;
    for (const Part& p : parts)
        if (p.bytes < ROW_LEAST) lesser += p.bytes;
    std::erase_if(parts, [](const Part& p) { return p.bytes < ROW_LEAST; });
    if (lesser > 0) parts.push_back(Part{"the smaller ones", lesser, OTHER});
    for (Part& p : parts) {
        // The remainder's name in the panel's dim tone: its colour is dimmer,
        // as its bar's place is.
        const Tone tone = p.colour == UNNAMED ? Tone(Tone::Dim) : Tone::of(p.colour);
        Row row;
        row.spans = {span(0, std::move(p.name), tone), right(size_text(p.bytes), Tone::Text)};
        rows.push_back(std::move(row));
        rows.push_back(meter({{share(p.bytes), p.colour}}, std::nullopt, 2));
    }
}

// A graph of shares in percent, a bar each.
Row graph(const std::deque<float>& shares, Rgb colour) {
    Row row;
    row.band.kind = Band::Bars;
    for (const float v : shares) row.band.bars.emplace_back(uint8_t(std::clamp(v * 2.55f, 0.0f, 255.0f)), Tone::of(colour));
    return row;
}

// Each processor's use, a thick bar each with a gap after it, across the row.
Row each_processor(const std::vector<float>& each) {
    Row row;
    row.band.kind = Band::Bars;
    const size_t wide = std::max<size_t>(GRAPH / std::max<size_t>(each.size(), 1), 2);
    for (const float v : each)
        for (size_t i = 0; i < wide; ++i)
            row.band.bars.emplace_back(i + 1 == wide ? uint8_t(0) : uint8_t(std::clamp(v * 2.55f, 4.0f, 255.0f)),
                                       v >= 90.0f ? Tone(Tone::Fixed) : Tone::of(CPU_COLOUR));
    return row;
}

// The PC's physical memory: what is taken and what there is, in bytes.
struct PcMemory {
    uint64_t used = 0, all = 0;
    bool low() const { return all != 0 && all - used < (uint64_t(3) << 29); }
};

// (GlobalMemoryStatusEx: some microseconds. The performance counters say the
// same and walk every process of the PC, milliseconds of the thread that
// shows the frame.)
PcMemory pc_memory() {
    PcMemory m;
    MEMORYSTATUSEX now{};
    now.dwLength = sizeof now;
    if (!core::memory_status(&now)) return m;
    m.all = now.ullTotalPhys;
    m.used = m.all - std::min<uint64_t>(now.ullAvailPhys, m.all);
    return m;
}

// What the game takes of the PC's memory: the process's own; what the card
// has of it for the game (`lent`); and the files Windows has open in memory,
// the game's while it runs (their part no program uses is free, and not in
// here). Together, to 2%, what the PC has less of than before the game.
uint64_t game_memory(uint64_t lent) {
    struct FileCache {
        size_t now, peak;
        ULONG faults;
        size_t least, most, with_standby, with_standby_peak;
        ULONG repurposed, flags;
    };
    static_assert(sizeof(FileCache) == 64);
    constexpr int kFileCache = 21;
    FileCache files{};
    ULONG size = 0;
    const SystemQuery query = system_query();
    if (!query || query(kFileCache, &files, sizeof files, &size) < 0) files.now = 0;
    return vicious_gpu_host_private_resident() + lent + files.now;
}

// How long the process has run, as h:mm:ss.
std::string run_time() {
    FILETIME created{}, ended{}, kernel{}, user{}, now{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user)) return "-";
    GetSystemTimeAsFileTime(&now);
    const auto ticks = [](const FILETIME& t) { return uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime; };
    const uint64_t s = ticks(now) > ticks(created) ? (ticks(now) - ticks(created)) / 10'000'000 : 0;
    return std::format("{}:{:02}:{:02}", s / 3600, s / 60 % 60, s % 60);
}

// What holds the frames back, as the log's frame limit line tells it: the
// frame rate limit where the rate is at it, the card where it is busy for
// 90% of the frame, else the CPU.
Row limit_row(float fps, float busy) {
    const uint32_t cap = memory::framecap_fps();
    if (fps <= 0 || std::isnan(busy)) return line("limit", "-", Tone::Dim);
    if (cap != 0 && fps >= float(cap) * 0.97f) return line("limit", std::format("frame rate limit, {}", cap), Tone::Value);
    return line("limit", busy >= 90.0f ? "graphics card" : "CPU", Tone::Value);
}

Panel Sampler::panel() const {
    // The title's frames: the last second's rate, large, and its frame time;
    // after the rate, in brackets, what the swap chain was given while frame
    // generation runs.
    const uint32_t each = vicious_gpu_dlssfg_generated_each();
    std::optional<double> shown_rate;
    if (each > 0 && !presents.empty()) {
        const auto& [t0, c0] = presents.front();
        const auto& [t1, c1] = presents.back();
        if (t1 > t0) shown_rate = double(c1 - c0) / std::chrono::duration<double>(t1 - t0).count();
    }
    uint32_t n = 0;
    float sum = 0;
    for (auto it = times.rbegin(); it != times.rend(); ++it) {
        if (sum >= RATE_OVER_MS) break;
        ++n;
        sum += *it;
    }
    float longest = 0;
    for (const float ms : times) longest = std::max(longest, ms);
    std::vector<Span> head;
    if (n > 0) {
        std::string rate = std::format("{:.0f}", float(n) * 1000.0f / sum);
        uint16_t after = uint16_t(count_of(rate) * 2 + 1);
        head.push_back(span(0, std::move(rate), Tone::Heading));
        if (shown_rate) {
            std::string shown = std::format("({:.0f} FG)", *shown_rate);
            const uint16_t width = count_of(shown);
            head.push_back(span(after, std::move(shown), Tone::of(GENERATED)));
            after = uint16_t(after + width + 1);
        }
        head.push_back(span(after, "fps", Tone::Dim));
        if (STYLE.load(std::memory_order_relaxed) != RATE_ONLY)
            head.push_back(right(std::format("{:.1f} ms", sum / float(n)), Tone::Value));
    } else {
        head.push_back(span(0, "-", Tone::Dim));
        head.push_back(span(3, "fps", Tone::Dim));
    }
    std::vector<Row> rows;
    {
        Row row;
        row.band.kind = Band::Head;
        row.spans = std::move(head);
        rows.push_back(std::move(row));
    }
    if (STYLE.load(std::memory_order_relaxed) == RATE_ONLY) {
        // Under the rate, the last minute's 1% low as the full panel takes
        // it (the mean of its slowest hundredth of frames), as a rate.
        if (minute.size() >= LOWS_LEAST) {
            std::vector<float> slow(minute.begin(), minute.end());
            const size_t k = std::max<size_t>(size_t(std::ceil(float(slow.size()) * 0.01f)), 1);
            std::partial_sort(slow.begin(), slow.begin() + ptrdiff_t(k), slow.end(),
                              [](float a, float b) { return a > b; });
            float s = 0;
            for (size_t i = 0; i < k; ++i) s += slow[i];
            rows.push_back(line("1% low", std::format("{:.0f} fps", 1000.0f / std::max(s / float(k), 0.001f)),
                                Tone::Value));
        } else {
            rows.push_back(line("1% low", "-", Tone::Dim));
        }
        return Panel{RATE_COLUMNS, std::move(rows)};
    }
    if (STYLE.load(std::memory_order_relaxed) == PLACE_ONLY) {
        place_rows(rows);
        return Panel{COLUMNS, std::move(rows)};
    }
    // The frames' times, a bar each, the top of the graph the longest (at
    // least 33.3 ms, a frame at 30 fps); one more than half again as long as
    // the median is a hitch.
    std::vector<float> sorted(times.begin(), times.end());
    std::sort(sorted.begin(), sorted.end());
    const float median = sorted.empty() ? 0.0f : sorted[sorted.size() / 2];
    const float top = std::max(longest, 1000.0f / 30.0f);
    {
        Row row;
        row.band.kind = Band::Bars;
        for (const float ms : times) {
            const Tone tone = ms > 1.5f * median ? Tone(Tone::Fixed) : Tone(Tone::Value);
            row.band.bars.emplace_back(uint8_t(std::clamp(ms / top * 255.0f, 0.0f, 255.0f)), tone);
        }
        rows.push_back(std::move(row));
    }
    const uint32_t style = STYLE.load(std::memory_order_relaxed);
    uint64_t g[8] = {};
    const bool card_known = vicious_gpu_video_memory_groups(g) != 0;
    if (style == FULL) {
        rows.push_back(section("FRAMES"));
        // The last minute's frames: the slowest hundredth and the slowest
        // thousandth of them, each as the mean of those frames' times (at least
        // one frame), the longest and the median.
        std::vector<float> slowest(minute.begin(), minute.end());
        std::sort(slowest.begin(), slowest.end(), [](float a, float b) { return a > b; });
        const auto low = [&](float part) {
            const size_t k = std::max<size_t>(size_t(std::ceil(float(slowest.size()) * part)), 1);
            float s = 0;
            for (size_t i = 0; i < k; ++i) s += slowest[i];
            return s / float(k);
        };
        if (slowest.size() >= LOWS_LEAST) {
            rows.push_back(line("1% low", rate_and_time(low(0.01f)), Tone::Value));
            rows.push_back(line("0.1% low", rate_and_time(low(0.001f)), Tone::Value));
            rows.push_back(line("longest", rate_and_time(slowest[0]), Tone::Dim));
            rows.push_back(line("median", rate_and_time(slowest[slowest.size() / 2]), Tone::Value));
        } else {
            for (const std::string_view label : {"1% low", "0.1% low", "longest", "median"})
                rows.push_back(line(label, "-", Tone::Dim));
        }
        rows.push_back(limit_row(n > 0 ? float(n) * 1000.0f / sum : 0.0f, std::bit_cast<float>(BUSY.load(std::memory_order_relaxed))));
    }
    // The card: its busy share of the last two seconds, the highest in its
    // graph, and the graph.
    if (style != CPU_ONLY) {
        const float most = card.empty() ? 0.0f : *std::max_element(card.begin(), card.end());
        rows.push_back(std::isnan(steady_card)
                           ? line("GPU", "-", Tone::Dim)
                           : line("GPU", std::format("{:.0f}%  busiest {:.0f}%", steady_card, std::max(most, steady_card)), Tone::of(GPU_COLOUR)));
        rows.push_back(graph(card, GPU_COLOUR));
    }
    // The processors: the share of all of them in use over the last two seconds
    // with the busiest one's, and a graph of the first; on the panel of its
    // own the process's part too, and a bar for each processor.
    if (style != GPU_ONLY) {
        const Cpu& c = steady_cpu;
        rows.push_back(!c.known ? line("CPU", "-", Tone::Dim)
                                : line("CPU", std::format("{:.0f}%  busiest {:.0f}%", c.all, c.busiest), Tone::of(CPU_COLOUR)));
        rows.push_back(graph(processors, CPU_COLOUR));
        if (style == CPU_ONLY && c.known) {
            rows.push_back(line("the game", std::format("{:.0f}%", c.process), Tone::Value));
            rows.push_back(line("each thread", std::format("{} of {} busy", c.in_use, c.each.size()), Tone::Value));
            rows.push_back(each_processor(c.each));
        }
    }
    // The PC's memory the game takes, of all there is; the card's memory in
    // use of what Windows gives, that by the layer's pools (memory), and the
    // PC's memory the card has.
    if (style != GPU_ONLY) {
        const PcMemory pc = pc_memory();
        const uint64_t game = std::min(game_memory(card_known ? g[5] : 0), pc.used);
        rows.push_back(line("RAM", std::format("{:.1f} / {:.1f} GB", gb(game), gb(pc.all)), pc.low() ? Tone::Fixed : Tone::Value));
    }
    if (card_known && style != CPU_ONLY) {
        const auto over = [](const uint64_t* group) { return group[1] > group[0] ? Tone(Tone::Fixed) : Tone(Tone::Value); };
        rows.push_back(line("VRAM", std::format("{:.1f} / {:.1f} GB", gb(g[1]), gb(g[0])), over(g)));
        memory(rows, g[0], g[1]);
        if (g[5] >= (uint64_t(1) << 29))
            rows.push_back(line("shared", std::format("{:.1f} / {:.1f} GB", gb(g[5]), gb(g[4])), over(g + 4)));
    }
    if (style != FULL) return Panel{COLUMNS, std::move(rows)};
    // Host pipelines made and loaded so far; and, while any is being made,
    // those being made now and those queued behind them (the queue's count
    // holds both).
    uint64_t counts[4] = {};
    vicious_gpu_pipeline_host_counts(counts);
    const auto [made, loaded, making, waiting] = counts;
    rows.push_back(line("pipelines", std::format("{}", made + loaded), Tone::Value));
    if (waiting > 0)
        rows.push_back(line("compiling", std::format("{} now, {} queued", making, waiting > making ? waiting - making : 0),
                            Tone::Fixed));
    rows.push_back(line("time played", run_time(), Tone::Value));
    place_rows(rows);
#ifdef VICIOUS_RELEASE
    rows.push_back(line("VIcious", "v" VICIOUS_RELEASE, Tone::Dim));
#endif
    return Panel{COLUMNS, std::move(rows)};
}

// One of the title's frames reached the host's present (on either path).
void frame() {
    build_note();
    earned_box();
    if (toggles() % 2 == 0) return;
    std::lock_guard held(SAMPLER_LOCK);
    const uint32_t t = TOGGLES.load(std::memory_order_acquire);
    if (t % 2 == 0) return;
    const auto now = Clock::now();
    if (!SAMPLER || SAMPLER->toggles != t) {
        SAMPLER.emplace();
        SAMPLER->toggles = t;
        SAMPLER->last = now;
    }
    Sampler& s = *SAMPLER;
    if (s.refreshed) {
        const float ms = std::chrono::duration<float, std::milli>(now - s.last).count();
        s.times.push_back(ms);
        if (s.times.size() > GRAPH) s.times.pop_front();
        s.minute.push_back(ms);
        s.minute_ms += ms;
        while (s.minute.size() > 1 && s.minute_ms - s.minute.front() >= LOWS_OVER_MS) {
            s.minute_ms -= s.minute.front();
            s.minute.pop_front();
        }
    }
    s.last = now;
    if (s.refreshed && now - *s.refreshed < REFRESH) return;
    s.refreshed = now;
    s.presents.emplace_back(now, PRESENTS.load(std::memory_order_relaxed));
    if (s.presents.size() > PRESENT_SAMPLES) s.presents.pop_front();
    if (const uint32_t style = STYLE.load(std::memory_order_relaxed); style != RATE_ONLY) {
        const auto put = [](std::deque<float>& d, float v) {
            d.push_back(v);
            if (d.size() > GRAPH) d.pop_front();
        };
        if (const float busy = std::bit_cast<float>(BUSY.load(std::memory_order_relaxed)); !std::isnan(busy)) put(s.card, busy);
        if (style != GPU_ONLY) {
            s.readings.push_back(cpu_times());
            if (s.readings.size() > STEADY_SAMPLES) s.readings.pop_front();
            s.cpu = cpu_between(s.readings[s.readings.size() - std::min(s.readings.size(), PRESENT_SAMPLES)], s.readings.back());
            if (s.cpu.known) put(s.processors, s.cpu.all);
        }
        // The written figures: made anew once a second, at every refresh until there are some.
        const bool none = style != GPU_ONLY ? !s.steady_cpu.known : std::isnan(s.steady_card);
        if (none || !s.steadied || now - *s.steadied >= STEADY_REFRESH) {
            s.steadied = now;
            if (style != GPU_ONLY) s.steady_cpu = cpu_between(s.readings.front(), s.readings.back());
            if (const size_t n = std::min(s.card.size(), STEADY_SAMPLES - 1); n > 0)
                s.steady_card = std::accumulate(s.card.end() - ptrdiff_t(n), s.card.end(), 0.0f) / float(n);
        }
    }
    // (Cave alone: no second window at the wall. Figures go into the picture till it is over.)
    const bool beside = panel_window_on() && vicious_gpu_hostdev_exclusive() == 0;
    static bool was_beside = beside;
    if (std::exchange(was_beside, beside) != beside) {
        hide_corner();
        hide_window();
    }
    if (!beside) {
        show_in_corner(s.panel());
    } else if (Panel panel = s.panel(); !show_in_window(panel)) {
        show_in_corner(std::move(panel));
    }
}

void hide() {
    hide_corner();
    if (panel_window_on()) hide_window();
}

}  // namespace
}  // namespace vicious::gpu::present

using namespace vicious::gpu::present;

extern "C" {

void vicious_gpu_perf_toggle(void) {
    toggles();
    // Under the sampler's lock, so that a panel being made as it is hidden
    // is not shown after.
    std::lock_guard sampler(SAMPLER_LOCK);
    if ((TOGGLES.fetch_add(1, std::memory_order_acq_rel) + 1) % 2 == 0) hide();
}

void vicious_gpu_perf_set(int32_t mode) {
    toggles();
    std::lock_guard sampler(SAMPLER_LOCK);
    if (mode > 0) STYLE.store(mode == 1 ? RATE_ONLY : mode == 2 ? GPU_ONLY : mode == 3 ? CPU_ONLY : mode == 5 ? PLACE_ONLY : FULL, std::memory_order_relaxed);
    const bool shown = TOGGLES.load(std::memory_order_acquire) % 2 == 1;
    if ((mode > 0) != shown && (TOGGLES.fetch_add(1, std::memory_order_acq_rel) + 1) % 2 == 0) hide();
}

int32_t vicious_gpu_perf_mode(void) {
    if (toggles() % 2 == 0) return 0;
    const uint32_t style = STYLE.load(std::memory_order_relaxed);
    return style == FULL ? 4 : int32_t(style);
}

void vicious_gpu_perf_frame(void) {
    FRAMES.fetch_add(1, std::memory_order_relaxed);
    frame();
}

uint64_t vicious_gpu_perf_frames(void) { return FRAMES.load(std::memory_order_relaxed); }

double vicious_gpu_perf_busy(void) {
    const uint32_t b = BUSY.load(std::memory_order_relaxed);
    return b == UINT32_MAX ? std::numeric_limits<double>::quiet_NaN() : double(std::bit_cast<float>(b));
}

void vicious_gpu_perf_second(double busy_percent) {
    BUSY.store(std::bit_cast<uint32_t>(float(busy_percent)), std::memory_order_relaxed);
}

void vicious_gpu_perf_set_camera_source(int32_t (*source)(vicious_gpu_dlssfg_camera_t* out)) {
    CAMERA_SOURCE.store(source, std::memory_order_release);
}

void vicious_gpu_perf_camera(void) {
    const CameraSource source = CAMERA_SOURCE.load(std::memory_order_acquire);
    vicious_gpu_dlssfg_camera_t c{};
    if (!source || source(&c) == 0) return;
    // The view goes against the third row (back).
    const float* back = c.matrix[2];
    const float seen[5] = {c.matrix[3][0], c.matrix[3][1], c.matrix[3][2],
                           std::atan2(back[0], -back[1]) * DEGREES, std::asin(std::clamp(-back[2], -1.0f, 1.0f)) * DEGREES};
    for (const float v : seen)
        if (!std::isfinite(v)) return;
    for (size_t i = 0; i < 5; ++i) CAMERA[i].store(seen[i], std::memory_order_relaxed);
    CAMERA_FRAME.store(FRAMES.load(std::memory_order_relaxed) + 1, std::memory_order_release);
}

void vicious_gpu_perf_set_player_source(uint32_t (*source)(float place[4], int32_t clock[2])) {
    PLAYER_SOURCE.store(source, std::memory_order_release);
}

void vicious_gpu_perf_place_line(void (*line)(void* ctx, const char* text, size_t len), void* ctx) {
    const Place p = place_now();
    const std::string text = std::format("place: {} {}, looking {}, game time {}", p.whose, p.at, p.looking, p.clock);
    line(ctx, text.data(), text.size());
}

void vicious_gpu_perf_presented(void) { PRESENTS.fetch_add(1, std::memory_order_relaxed); }

void vicious_gpu_perf_presented_more(uint64_t n) { PRESENTS.fetch_add(n, std::memory_order_relaxed); }

}  // extern "C"
