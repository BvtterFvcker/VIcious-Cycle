// VICIOUS_REFLEX_LATENCY=report: the driver's own per-frame latency report
// (Reflex), asked about once a second on the presenting thread, as frame CSV
// columns (HEADER, after every column before) and a 5 s INFO line. Unset:
// nothing here runs (one cached load at each present and row). No change of
// behaviour: the report is read, nothing is set.
//
// Sources, both read at the same ask:
// - Streamline's slReflexGetState (streamline.cpp) where Streamline is set
//   up: the report the driver keeps of the last 64 frames, by the frame
//   numbers the layer's markers carry. Its copy of the driver's report leaves
//   frame generation's time out.
// - The driver's own NvAPI_D3D_GetLatency on the host device (the same report
//   Streamline copies, through nvapi64.dll which the layer already loads for
//   Reflex, reflex.cpp's interface): the only source without Streamline, and
//   with Streamline the source of frame generation's time (aiFrameTimeUs),
//   matched by frame number. The two are compared on the frames both have
//   (the line's `sources disagree`).
//
// The report needs the six markers (simulation, submission and present,
// start and end, each with the frame's number) and the driver's low latency
// mode or Streamline's Reflex up: the layer sets all six where Reflex is
// active (reflex.cpp's mark); input sample is not set and not used. With
// Reflex inactive (mode off, no frame generation) no marker goes out and the
// report stays empty (the line says so). Frames whose marker times are 0 are
// counted per marker in the line (`markers missing`).
//
// Matching to our rows: each row carries rl_row_frame, the Reflex frame
// number its present carried (vicious_gpu_reflex_presenting_frame), and the
// report of the oldest reported frame not yet written (rl_frame); a reported
// frame lands in a row about a second after its own (the report is read once
// a second and only holds completed frames). Join rl_frame to rl_row_frame to
// put a frame's report beside its own row.
//
// Columns (ms; times relative to the frame's own simulation start as the
// driver stamped it, empty where the driver gave 0): rl_row_frame, rl_frame,
// rl_sim_start_ms (0, or empty if the driver has none), rl_sim_end_ms,
// rl_submit_start_ms, rl_submit_end_ms, rl_present_start_ms,
// rl_present_end_ms, rl_driver_start_ms, rl_driver_end_ms, rl_osq_start_ms,
// rl_osq_end_ms, rl_gpu_start_ms, rl_gpu_end_ms, then gpu_active_ms (the
// driver's card-active time: GPU render start to end without idles),
// gpu_frame_ms (GPU render end to the previous frame's), os_queue_ms (OS
// render queue end minus start), driver_ms (driver end minus start),
// rl_fg_ms (frame generation's time from the driver's own call; empty without
// it) and rl_fg_reported (1: the driver gave a frame-generation time above 0;
// 0: it gave 0; empty: no driver call).
//
// Against VICIOUS_CARD_FRAME_MS=report (the card frame time, its columns come
// before these): card_frame_ms (our timestamps, first to last list of the
// frame on the graphics queue) is the counterpart of the span rl_gpu_end_ms -
// rl_gpu_start_ms, and card_busy_ms of gpu_active_ms. Those are matched by the
// card's frame (its own card_frame_lag), these by the Reflex number: a flight
// with both compares the medians over a lap, not row by row.
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "gpu/common.h"
#include "gpu/host/sidecar.h"
#include "gpu/present/floattext.h"
#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif

namespace vicious::gpu::present {
namespace {

using vicious::gpu::Level;
using Clock = std::chrono::steady_clock;

constexpr std::string_view TARGET = "vicious_gpu::reflex::latency";

// One reported frame (times in the driver's microseconds).
struct Frame {
    uint64_t id;
    // sim start, sim end, render submit start, render submit end, present
    // start, present end, driver start, driver end, OS render queue start, OS
    // render queue end, GPU render start, GPU render end.
    uint64_t times[12];
    uint32_t gpu_active_us;
    uint32_t gpu_frame_us;
    // The driver's own call only: frame generation's time.
    std::optional<uint32_t> fg_us;
};

constexpr size_t SIM_S = 0;
constexpr size_t SIM_E = 1;
constexpr size_t SUB_S = 2;
constexpr size_t SUB_E = 3;
constexpr size_t PRES_S = 4;
constexpr size_t PRES_E = 5;
constexpr size_t DRV_S = 6;
constexpr size_t DRV_E = 7;
constexpr size_t OSQ_S = 8;
constexpr size_t OSQ_E = 9;
constexpr size_t GPU_S = 10;
constexpr size_t GPU_E = 11;
constexpr const char* TIME_NAMES[12] = {
    "sim start",  "sim end",      "submit start", "submit end",     "present start", "present end",
    "driver start", "driver end", "OS queue start", "OS queue end", "GPU start",     "GPU end",
};

// The CSV header of the columns, after the last columns the file has.
constexpr const char* HEADER =
    ",rl_row_frame,rl_frame,rl_sim_start_ms,rl_sim_end_ms,rl_submit_start_ms,rl_submit_end_ms,"
    "rl_present_start_ms,rl_present_end_ms,rl_driver_start_ms,rl_driver_end_ms,rl_osq_start_ms,rl_osq_end_ms,"
    "rl_gpu_start_ms,rl_gpu_end_ms,gpu_active_ms,gpu_frame_ms,os_queue_ms,driver_ms,rl_fg_ms,rl_fg_reported";

// Whether the switch is on; read once.
bool on() {
    static const bool the = [] {
        std::string text = vicious::gpu::env("VICIOUS_REFLEX_LATENCY");
        std::string_view t = text;
        while (!t.empty() && std::strchr(" \t\r\n\v\f", t.front())) t.remove_prefix(1);
        while (!t.empty() && std::strchr(" \t\r\n\v\f", t.back())) t.remove_suffix(1);
        std::string lower(t);
        for (char& c : lower)
            if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (lower.empty() || lower == "0" || lower == "off") return false;
        if (lower == "report") {
            vicious::gpu::logf(Level::Info, TARGET,
                               "VICIOUS_REFLEX_LATENCY=report: the driver's Reflex latency report read about once a second "
                               "on the presenting thread (Streamline's slReflexGetState where it is up, and the driver's "
                               "NvAPI_D3D_GetLatency for frame generation's time), frame CSV columns{} after the last ones, "
                               "an INFO line every 5 s; no change of behaviour",
                               HEADER);
            return true;
        }
        vicious::gpu::logf(Level::Warn, TARGET, "VICIOUS_REFLEX_LATENCY: {} is not report; off",
                           vicious::gpu::host::debug_str(lower));
        return false;
    }();
    return the;
}

// A row's columns (write).
struct Columns {
    uint64_t row_frame;
    std::optional<Frame> frame;
};

// The longest a reported frame waits for a row; older ones are dropped
// (counted).
constexpr size_t BACKLOG = 512;
// Between two asks of the report.
constexpr auto EVERY = std::chrono::seconds(1);
constexpr auto LINE_EVERY = std::chrono::seconds(5);

struct State {
    std::optional<Clock::time_point> last_ask;
    // The newest frame number taken from a report.
    uint64_t last_id = 0;
    // Reported frames not yet in a row, oldest first.
    std::deque<Frame> pending;
    // The 5 s window's new frames.
    std::vector<Frame> window;
    std::optional<Clock::time_point> since;
    uint64_t asks = 0;
    // Streamline: asks that failed (last result), asks without its report,
    // its low-latency flag false.
    uint64_t sl_failed = 0;
    int32_t sl_last_result = 0;
    uint64_t sl_no_report = 0;
    uint64_t sl_no_low_latency = 0;
    uint64_t sl_asked = 0;
    // The driver's call: asks that failed (last status), or not there.
    uint64_t nv_failed = 0;
    int32_t nv_last_status = 0;
    std::optional<std::string> nv_absent;
    // Frames both sources had, and those whose card-active times differ.
    uint64_t both = 0;
    uint64_t disagree = 0;
    uint64_t dropped = 0;
    uint64_t rows_without = 0;
    uint64_t rows = 0;
};

std::mutex STATE_LOCK;
State STATE;

// The span `to - from` (µs stamps) in ms; none where either is 0.
std::optional<float> span(uint64_t from, uint64_t to) {
    if (from == 0 || to == 0) return std::nullopt;
    return float(int64_t(to) - int64_t(from)) / 1000.0f;
}

// Writes the columns (HEADER); empty fields where there is nothing.
std::string write(const Columns& c) {
    std::string out;
    const auto opt = [&](std::optional<float> v) {
        if (v && std::isfinite(*v)) out += std::format(",{:.3f}", *v);
        else out += ",";
    };
    if (c.row_frame != 0) out += std::format(",{}", c.row_frame);
    else out += ",";
    if (!c.frame) {
        out += std::string(19, ',');
        return out;
    }
    const Frame& f = *c.frame;
    out += std::format(",{}", f.id);
    const uint64_t sim = f.times[SIM_S];
    for (uint64_t t : f.times) opt(span(sim, t));
    opt(float(f.gpu_active_us) / 1000.0f);
    opt(f.gpu_frame_us != 0 ? std::optional<float>(float(f.gpu_frame_us) / 1000.0f) : std::nullopt);
    opt(span(f.times[OSQ_S], f.times[OSQ_E]));
    opt(span(f.times[DRV_S], f.times[DRV_E]));
    if (f.fg_us) out += std::format(",{:.3f},{}", float(double(*f.fg_us)) / 1000.0f, *f.fg_us != 0 ? 1 : 0);
    else out += ",,";
    return out;
}

// The 5 s line: medians (and p90) of the window's frames.
void line(State& st) {
    const std::vector<Frame> frames = std::move(st.window);
    st.window.clear();
    const auto figure = [&](const std::function<std::optional<float>(const Frame&)>& pick) -> std::string {
        std::vector<float> v;
        for (const Frame& f : frames)
            if (const auto x = pick(f); x && std::isfinite(*x)) v.push_back(*x);
        if (v.empty()) return "-";
        std::sort(v.begin(), v.end(), [](float a, float b) { return float_total_less(a, b); });
        const float m = v[v.size() / 2];
        const float p90 = v[size_t(std::round(float(v.size() - 1) * 0.9f))];
        return std::format("{}/{}", float_fixed(m, 2), float_fixed(p90, 2));
    };
    const auto us_ms = [](uint32_t us) { return us != 0 ? std::optional<float>(float(us) / 1000.0f) : std::nullopt; };
    const std::string active = figure([&](const Frame& f) { return us_ms(f.gpu_active_us); });
    const std::string gpu_frame = figure([&](const Frame& f) { return us_ms(f.gpu_frame_us); });
    const std::string gpu_span = figure([](const Frame& f) { return span(f.times[GPU_S], f.times[GPU_E]); });
    const std::string os_queue = figure([](const Frame& f) { return span(f.times[OSQ_S], f.times[OSQ_E]); });
    const std::string driver = figure([](const Frame& f) { return span(f.times[DRV_S], f.times[DRV_E]); });
    const std::string submit_to_gpu = figure([](const Frame& f) { return span(f.times[SUB_S], f.times[GPU_S]); });
    const std::string present_to_gpu_end = figure([](const Frame& f) { return span(f.times[PRES_E], f.times[GPU_E]); });
    const std::string sim_to_gpu_end = figure([](const Frame& f) { return span(f.times[SIM_S], f.times[GPU_E]); });
    const std::string sim = figure([](const Frame& f) { return span(f.times[SIM_S], f.times[SIM_E]); });
    const std::string submit = figure([](const Frame& f) { return span(f.times[SUB_S], f.times[SUB_E]); });
    const std::string present = figure([](const Frame& f) { return span(f.times[PRES_S], f.times[PRES_E]); });
    const std::string fg = figure([&](const Frame& f) {
        return f.fg_us && *f.fg_us != 0 ? std::optional<float>(float(*f.fg_us) / 1000.0f) : std::nullopt;
    });
    size_t fg_frames = 0, fg_asked = 0;
    for (const Frame& f : frames) {
        if (f.fg_us && *f.fg_us != 0) fg_frames++;
        if (f.fg_us) fg_asked++;
    }
    std::string missing;
    for (size_t i = 0; i < 12; i++) {
        size_t n = 0;
        for (const Frame& f : frames)
            if (f.times[i] == 0) n++;
        if (n > 0) missing += std::format("{} {}, ", TIME_NAMES[i], n);
    }
    if (missing.empty()) missing = "none, ";
    const char* empty =
        frames.empty()
            ? " (no frames reported: Reflex inactive, so no markers go out, or the driver has fewer than it needs)"
            : "";
    const std::string absent = st.nv_absent ? std::format(", no driver call: {}", *st.nv_absent) : std::string();
    vicious::gpu::logf(
        Level::Info, TARGET,
        "Reflex latency report (VICIOUS_REFLEX_LATENCY) over {} new frames{} (ms, median/p90): gpu_active {}, "
        "gpu_frame {}, GPU start to end {}, os_queue {}, driver {}, submit start to GPU start {}, present end to GPU end "
        "{}, sim start to GPU end {}, sim {}, submit {}, present {}; frame generation {} on {} of {} frames the driver's "
        "call covered; markers missing (frames with a 0 time): {}asks {}, Streamline asks {} (failed {}, last result "
        "{}; without its report {}; low latency not available {}), driver call failed {} (last status {}){}; frames in "
        "both sources {} of which the sources disagree {}; rows {} (without a reported frame {}), reported frames "
        "dropped {}, waiting {}",
        frames.size(), empty, active, gpu_frame, gpu_span, os_queue, driver, submit_to_gpu, present_to_gpu_end,
        sim_to_gpu_end, sim, submit, present, fg, fg_frames, fg_asked, missing, st.asks, st.sl_asked, st.sl_failed,
        st.sl_last_result, st.sl_no_report, st.sl_no_low_latency, st.nv_failed, st.nv_last_status, absent, st.both,
        st.disagree, st.rows, st.rows_without, st.dropped, st.pending.size());
}

// NvAPI_D3D_GetLatency's number for nvapi_QueryInterface.
constexpr uint32_t GET_LATENCY = 0x1A58'7F9C;

// NV_LATENCY_RESULT_PARAMS_V1::FrameReport.
struct NvFrameReport {
    uint64_t frame_id;
    uint64_t input_sample_time;
    uint64_t times[12];
    uint32_t gpu_active_render_time_us;
    uint32_t gpu_frame_time_us;
    uint64_t camera_constructed_time;
    uint32_t cross_adapter_copy_time_us;
    uint32_t ai_frame_time_us;
    uint8_t reserved[104];
};

// NV_LATENCY_RESULT_PARAMS_V1.
struct NvLatencyResult {
    uint32_t version;
    NvFrameReport frame_report[64];
    uint8_t reserved[32];
};

static_assert(sizeof(NvFrameReport) == 240 && sizeof(NvLatencyResult) == 15400);

using GetLatency = int32_t (*)(void*, NvLatencyResult*);

// The driver's own report on the host device, frames with a number: the
// frames, else why there is no call (absent) or its status.
struct DriverReport {
    std::vector<Frame> frames;
    std::optional<std::string> absent;
    int32_t status = 0;
};

DriverReport driver_report() {
    static const std::pair<std::pair<GetLatency, void*>, std::string> call =
        []() -> std::pair<std::pair<GetLatency, void*>, std::string> {
        void* device = vicious_gpu_host_device();
        if (!device) return {{nullptr, nullptr}, "no host device"};
        std::string why;
        void* query = vicious_gpu_reflex_interface(
            [](void* ctx, const uint8_t* text, size_t len) {
                static_cast<std::string*>(ctx)->assign(reinterpret_cast<const char*>(text), len);
            },
            &why);
        if (!query) return {{nullptr, nullptr}, why};
        // NVAPI's export (reflex.cpp's Query).
        void* f = reinterpret_cast<void* (*)(uint32_t)>(query)(GET_LATENCY);
        if (!f) return {{nullptr, nullptr}, "NVAPI has no NvAPI_D3D_GetLatency"};
        // NVAPI's function of that number, signature from its header.
        return {{reinterpret_cast<GetLatency>(f), device}, {}};
    }();
    DriverReport out;
    if (!call.first.first) {
        out.absent = call.second;
        return out;
    }
    auto result = std::make_unique<NvLatencyResult>();
    result->version = uint32_t(sizeof(NvLatencyResult)) | 1u << 16;
    // The host device (it lives as long as the process) and a structure of
    // the version it names, for the driver to write.
    const int32_t status = call.first.first(call.first.second, result.get());
    if (status != 0) {
        out.status = status;
        return out;
    }
    for (const NvFrameReport& r : result->frame_report) {
        if (r.frame_id == 0) continue;
        Frame f{};
        f.id = r.frame_id;
        std::memcpy(f.times, r.times, sizeof f.times);
        f.gpu_active_us = r.gpu_active_render_time_us;
        f.gpu_frame_us = r.gpu_frame_time_us;
        f.fg_us = r.ai_frame_time_us;
        out.frames.push_back(f);
    }
    return out;
}

}  // namespace
}  // namespace vicious::gpu::present

using namespace vicious::gpu::present;
using vicious::gpu::Level;

extern "C" int32_t vicious_gpu_reflex_latency_on(void) { return on() ? 1 : 0; }

extern "C" const char* vicious_gpu_reflex_latency_header(void) { return HEADER; }

extern "C" void vicious_gpu_reflex_latency_poll(void) {
    if (!on()) return;
    const Clock::time_point now = Clock::now();
    std::lock_guard one(STATE_LOCK);
    State& st = STATE;
    if (st.last_ask && now - *st.last_ask < EVERY) return;
    st.last_ask = now;
    st.asks += 1;
    VICIOUS_GPU_ZONE("VICIOUS_REFLEX_LATENCY: the driver's latency report");

    // Streamline's state, where it is up.
    std::vector<Frame> frames;
    auto report = std::make_unique<vicious_gpu_streamline_report_t>();
    switch (vicious_gpu_streamline_reflex_report(report.get())) {
    case 2:
        st.sl_asked += 1;
        st.sl_failed += 1;
        st.sl_last_result = report->result;
        break;
    case 1:
        st.sl_asked += 1;
        if (report->report_available == 0) st.sl_no_report += 1;
        if (report->low_latency_available == 0) st.sl_no_low_latency += 1;
        for (uint32_t i = 0; i < std::min<uint32_t>(report->count, 64); i++) {
            const vicious_gpu_streamline_report_frame_t& r = report->frames[i];
            Frame f{};
            f.id = r.id;
            std::memcpy(f.times, r.times, sizeof f.times);
            f.gpu_active_us = r.gpu_active_us;
            f.gpu_frame_us = r.gpu_frame_us;
            frames.push_back(f);
        }
        break;
    default: break;
    }
    // The driver's own call: frame generation's time, and the report without
    // Streamline.
    DriverReport driver = driver_report();
    if (driver.absent) {
        if (!st.nv_absent)
            vicious::gpu::logf(Level::Info, TARGET,
                               "VICIOUS_REFLEX_LATENCY: no driver call ({}); no frame-generation time", *driver.absent);
        st.nv_absent = driver.absent;
    } else if (driver.status != 0) {
        st.nv_failed += 1;
        st.nv_last_status = driver.status;
    } else if (frames.empty()) {
        frames = std::move(driver.frames);
    } else {
        for (Frame& f : frames) {
            const auto d = std::find_if(driver.frames.begin(), driver.frames.end(),
                                        [&](const Frame& d) { return d.id == f.id; });
            if (d == driver.frames.end()) continue;
            f.fg_us = d->fg_us;
            st.both += 1;
            if (d->gpu_active_us != f.gpu_active_us || d->times[GPU_E] != f.times[GPU_E]) st.disagree += 1;
        }
    }
    std::sort(frames.begin(), frames.end(), [](const Frame& a, const Frame& b) { return a.id < b.id; });
    const uint64_t last = st.last_id;
    for (const Frame& f : frames) {
        if (f.id <= last) continue;
        st.last_id = f.id;
        st.window.push_back(f);
        st.pending.push_back(f);
    }
    while (st.pending.size() > BACKLOG) {
        st.pending.pop_front();
        st.dropped += 1;
    }
    if (!st.since) st.since = now;
    if (now - *st.since >= LINE_EVERY) {
        line(st);
        st.since = now;
    }
}

extern "C" int32_t vicious_gpu_reflex_latency_columns(void (*sink)(void* ctx, const uint8_t* text, size_t len),
                                                      void* ctx) {
    if (!on()) return 0;
    Columns c;
    {
        std::lock_guard one(STATE_LOCK);
        STATE.rows += 1;
        if (!STATE.pending.empty()) {
            c.frame = STATE.pending.front();
            STATE.pending.pop_front();
        } else {
            STATE.rows_without += 1;
        }
    }
    c.row_frame = vicious_gpu_reflex_presenting_frame();
    const std::string text = write(c);
    if (sink) sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
    return 1;
}
