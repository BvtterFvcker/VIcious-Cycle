// Measurement for unattended runs; every part off unless its variable is
// set, and nothing done at a present when all are off (a null and a bool).
//
// - `VICIOUS_BENCH_CSV=<path>` (or `VICIOUS_FRAME_CSV`, the same): one row
//   per present, `frame,elapsed_ms,frame_ms,draws` (with
//   `VICIOUS_REFLEX_SLEEP` seven more after them: `sleep_ms,sim_ms,build_ms,
//   handover_ms,submit_ms,present_ms,between_ms`, `reflex`; unset, the
//   file is as before byte for byte). The presenting thread only sends the
//   numbers down a queue; a thread of ours writes them (buffered, flushed
//   every 64 rows and when no row came for 250 ms), so a slow disk never
//   holds a present. `elapsed_ms` counts from the `unix_ms` the log line
//   names; the file must not exist yet. The log line carries the key the
//   bench scorer looks for (`frame CSV (VICTORY_BENCH_CSV)`), and with the
//   CSV on, the frame-rate line is said once more under the target the
//   scorer reads (`victory_gpu::host: X fps, Y ms/frame ..., N draws/frame`).
// - `frame times:` line each second (the scorer's per-second form): with the
//   CSV on, or `VICIOUS_FRAME_TIMES=1`.
// - `VICIOUS_EXIT_AFTER=<seconds>` (or `VICIOUS_EXIT_AFTER_S`): the program
//   ends itself that long after the first presented frame.
//   `VICIOUS_EXIT_WHEN=<file>` (or `VICIOUS_EXIT_WHEN_FILE`): it ends itself
//   once that file exists. Both end it as a close of the window does: a
//   close command is posted to the window the picture is shown in, whose
//   procedure (`vicious-hle` lifecycle) suspends the title and ends the
//   process; nothing is killed. The close is posted again every 5 s while
//   the process lives (the ending runs once).
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupresent.h"
#include "bridge/gpustall.h"
#include "gpu/host/sidecar.h"

namespace vicious::gpu::host::frame_log {

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;

// Rows between flushes.
constexpr uint64_t FLUSH_EVERY = 64;
// A pause after which what is buffered is flushed.
constexpr auto FLUSH_IDLE = std::chrono::milliseconds(250);
// The file's buffer.
constexpr size_t BUFFER = 64 << 10;

// The columns each switch of ours adds.
constexpr size_t TEX_COLUMNS = 24;
constexpr size_t CARD_COLUMNS = 7;
constexpr size_t PLACE_COLUMNS = 4;
constexpr size_t BUS_COLUMNS = 8;
constexpr size_t STALL_COLUMNS = 5;
constexpr size_t AUDIO_COLUMNS = 8;
constexpr size_t WAITS_COLUMNS = 3;

// The other modules' columns: `header`'s numbers (Reflex's stages and
// latency report, the submit split and the audio gaps: reflex.cpp,
// reflexlatency.cpp, submitsplit.cpp and diag/audiocsv.cpp).
constexpr uint32_t HEADER_HOST_STALL = 2;
constexpr uint32_t HEADER_STALL_STACKS = 4;

std::string trimmed(std::string_view v) {
    const size_t from = v.find_first_not_of(" \t\r\n");
    if (from == std::string_view::npos) return {};
    return std::string(v.substr(from, v.find_last_not_of(" \t\r\n") - from + 1));
}

// A variable's value, if set and not empty.
std::optional<std::string> var(const char* name) {
    std::string v = env(name);
    if (v.empty()) return std::nullopt;
    return v;
}

std::wstring wide(const std::string& text) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    std::wstring out(size_t(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), out.data(), n);
    return out;
}

void sink_into(void* ctx, const uint8_t* text, size_t len) {
    static_cast<std::string*>(ctx)->append(reinterpret_cast<const char*>(text), len);
}

// The switches' `on` (read once).
bool place_on() {
    static const bool ON = vicious_gpu_place_on() != 0;
    return ON;
}

bool bus_on() {
    static const bool ON = vicious_gpu_busacct_on() != 0;
    return ON;
}

bool host_stall_on() {
    static const bool ON = vicious_gpu_hoststall_on() != 0;
    return ON;
}

bool stall_stacks_on() {
    static const bool ON = vicious_gpu_stallstacks_on() != 0;
    return ON;
}

// The columns after `draws` with `VICIOUS_REFLEX_SLEEP` (`reflex::stages_at_present`).
constexpr const char* STAGE_COLUMNS = ",sleep_ms,sim_ms,build_ms,handover_ms,submit_ms,present_ms,between_ms";
// With `VICIOUS_SUBMIT_SPLIT=report`, after `STAGE_COLUMNS`
// (submitsplit.cpp): ms against the origin event, ms, a thread count,
// CPU ms per thread class, and the place (hex offset in the title's image)
// of the frame's longest wait on the render side.
constexpr const char* SPLIT_COLUMNS =
    ",rec_first_ms,rec_last_ms,ecl_first_ms,ecl_last_end_ms,ecl_in_ms,quiet_ms,quiet_at_ms,quiet_to_flip_ms,rec_in_"
    "layer_long_ms,rec_in_title_long_ms,rec_stalled,rec_cpu_ms,render_cpu_ms,submit_cpu_ms,other_title_cpu_ms,layer_"
    "cpu_ms,title_wait_ms,title_wait_at";

// A row's stages (`reflex::StageRow`).
struct Stages {
    std::vector<float> values;
    std::optional<uint32_t> wait_at;
    std::vector<float> extras;
};

template <size_t N>
using Columns = std::optional<std::array<float, N>>;

template <size_t N, typename F>
Columns<N> taken(F take) {
    std::array<float, N> out{};
    if (!take(out.data())) return std::nullopt;
    return out;
}

struct Row {
    uint64_t frame = 0;
    double elapsed_ms = 0;
    double frame_ms = 0;
    uint64_t draws = 0;
    // (`VICIOUS_REFLEX_SLEEP` or `VICIOUS_SUBMIT_SPLIT`) The frame's stages
    // after `draws` (`STAGE_COLUMNS`, then `SPLIT_COLUMNS` with the split);
    // NaN written as an empty field.
    std::optional<Stages> stages;
    // (`VICIOUS_TEX_MAKE`) The host textures made since the last present,
    // after every column before.
    Columns<TEX_COLUMNS> tex;
    // (`VICIOUS_CARD_FRAME_MS`) The card's time of the oldest final frame
    // not written yet, after `tex`.
    Columns<CARD_COLUMNS> card;
    // (`VICIOUS_REFLEX_LATENCY`) The driver's latency report, as the file
    // takes it, after `card`.
    std::optional<std::string> latency;
    // (`VICIOUS_PLACE_LINE`) Copies left in the PC's memory asked since the
    // last present, after `latency`.
    Columns<PLACE_COLUMNS> place;
    // (`VICIOUS_BUS_ACCOUNT`) MB over the bus since the last present by
    // path, after `place`.
    Columns<BUS_COLUMNS> bus;
    // (`VICIOUS_HOST_STALL`) Host makes and releases since the last present,
    // after `bus`.
    Columns<STALL_COLUMNS> stall;
    // (`VICIOUS_AUDIO_REPORT=gaps`) Audio gaps closed since the last
    // present, after `stall`.
    Columns<AUDIO_COLUMNS> audio;
    // (`VICIOUS_STALL_STACKS`) The longest card wait, all card waits and the
    // present call in the frame, ms, last.
    Columns<WAITS_COLUMNS> waits;
};

// The rows on their way to the writer.
struct Channel {
    std::mutex lock;
    std::condition_variable cv;
    std::deque<Row> rows;
    // The log ended (no more rows come).
    bool closed = false;
    // The writer stopped (no more rows are taken).
    bool gone = false;
};

// Rows sent to the writer, and rows it has flushed to the file (for the
// end-of-run line, `at_exit`); whether the writer stopped.
std::atomic<uint64_t> ROWS_SENT{0};
std::atomic<uint64_t> ROWS_FLUSHED{0};
std::atomic<bool> WRITER_STOPPED{false};

// The file and its buffer; the system error of the write that failed.
struct Out {
    HANDLE file = INVALID_HANDLE_VALUE;
    std::string buffer;
    DWORD error = 0;

    bool put(std::string_view text) {
        buffer += text;
        return buffer.size() < BUFFER || flush();
    }

    bool flush() {
        size_t at = 0;
        while (at < buffer.size()) {
            DWORD wrote = 0;
            const DWORD n = DWORD(std::min<size_t>(buffer.size() - at, 1u << 30));
            if (!WriteFile(file, buffer.data() + at, n, &wrote, nullptr)) {
                error = GetLastError();
                buffer.erase(0, at);
                return false;
            }
            at += wrote;
        }
        buffer.clear();
        return true;
    }
};

void cell(std::string& line, float v) {
    if (std::isfinite(v))
        std::format_to(std::back_inserter(line), ",{:.3f}", v);
    else
        line += ',';
}

template <size_t N>
void cells(std::string& line, const Columns<N>& c) {
    if (c)
        for (float v : *c) cell(line, v);
}

std::string row_text(const Row& r) {
    std::string line = std::format("{},{:.3f},{:.3f},{}", r.frame, r.elapsed_ms, r.frame_ms, r.draws);
    if (r.stages) {
        for (float ms : r.stages->values) cell(line, ms);
        if (r.stages->wait_at) {
            if (*r.stages->wait_at == 0)
                line += ',';
            else
                std::format_to(std::back_inserter(line), ",{:#x}", *r.stages->wait_at - 1);
        }
        for (float v : r.stages->extras) cell(line, v);
    }
    cells(line, r.tex);
    cells(line, r.card);
    if (r.latency) line += *r.latency;
    cells(line, r.place);
    cells(line, r.bus);
    cells(line, r.stall);
    cells(line, r.audio);
    cells(line, r.waits);
    line += '\n';
    return line;
}

// The writer thread: until the log ends or a write fails.
void write_rows(Out out, std::shared_ptr<Channel> rx) {
    SetThreadDescription(GetCurrentThread(), L"vicious-frame-csv");
    uint64_t unflushed = 0;
    bool fine = true;
    for (;;) {
        std::unique_lock lock(rx->lock);
        rx->cv.wait_for(lock, FLUSH_IDLE, [&] { return !rx->rows.empty() || rx->closed; });
        if (!rx->rows.empty()) {
            Row r = std::move(rx->rows.front());
            rx->rows.pop_front();
            lock.unlock();
            if (!out.put(row_text(r))) {
                fine = false;
                break;
            }
            unflushed += 1;
            if (unflushed >= FLUSH_EVERY) {
                if (!out.flush()) {
                    fine = false;
                    break;
                }
                ROWS_FLUSHED.fetch_add(unflushed, RELAXED);
                unflushed = 0;
            }
        } else if (rx->closed) {
            lock.unlock();
            if (!out.flush()) {
                fine = false;
                break;
            }
            ROWS_FLUSHED.fetch_add(unflushed, RELAXED);
            break;
        } else {
            lock.unlock();
            if (unflushed > 0) {
                if (!out.flush()) {
                    fine = false;
                    break;
                }
                ROWS_FLUSHED.fetch_add(unflushed, RELAXED);
                unflushed = 0;
            }
        }
    }
    if (!fine) {
        logf(Level::Warn, TARGET, "frame CSV: stopped writing it error={}", os_error_text(out.error));
        std::lock_guard lock(rx->lock);
        rx->gone = true;
        rx->rows.clear();
    }
    CloseHandle(out.file);
    WRITER_STOPPED.store(true, RELAXED);
}

// The end-of-run line (the stall module's exit summaries): waits up to 1 s
// for the writer to flush what was sent (the window-close end does not
// close the log, so its last rows would otherwise be lost), then says the
// counts.
void at_exit(void*) {
    const auto started = std::chrono::steady_clock::now();
    while (ROWS_FLUSHED.load(RELAXED) < ROWS_SENT.load(RELAXED) && !WRITER_STOPPED.load(RELAXED) &&
           std::chrono::steady_clock::now() - started < std::chrono::seconds(1))
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const uint64_t sent = ROWS_SENT.load(RELAXED);
    const uint64_t flushed = ROWS_FLUSHED.load(RELAXED);
    logf(Level::Info, TARGET, "frame CSV (VICIOUS_BENCH_CSV): summary at exit: {} rows sent, {} flushed to the file{}",
         sent, flushed, flushed < sent ? " (the rest not written before the end)" : "");
}

// A span of nanoseconds in milliseconds (whole seconds plus the rest).
double ms_of(uint64_t ns) {
    return (double(ns / 1'000'000'000) + double(ns % 1'000'000'000) / 1e9) * 1000.0;
}

// The time now as milliseconds since 1970.
double unix_ms() {
    FILETIME ft;
    GetSystemTimePreciseAsFileTime(&ft);
    const uint64_t ticks = (uint64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    constexpr uint64_t EPOCH = 116'444'736'000'000'000;  // 1970 in 100 ns since 1601
    if (ticks < EPOCH) return 0.0;
    const uint64_t since = ticks - EPOCH;
    return (double(since / 10'000'000) + double((since % 10'000'000) * 100) / 1e9) * 1000.0;
}

// The window the close is posted to (the newest presenter's).
std::atomic<size_t> EXIT_WINDOW{0};

// Posts the close a user's close button sends to `hwnd`.
void post_close(size_t hwnd) {
    if (hwnd == 0) return;
    // Posting a message takes any handle; a stale one fails.
    if (!PostMessageW(reinterpret_cast<HWND>(hwnd), WM_SYSCOMMAND, WPARAM(SC_CLOSE), LPARAM(0)))
        logf(Level::Warn, TARGET, "the program cannot end by itself: the close was not posted to its window error={}",
             error_text(HRESULT_FROM_WIN32(GetLastError())));
}

// An f64 as the lines show it (a whole number keeps its ".0").
std::string debug_f64(double v) {
    std::string out = std::format("{}", v);
    if (out.find_first_of(".eEni") == std::string::npos) out += ".0";
    return out;
}

// The total order of floats (negative NaN first, then -inf to inf, NaN last).
int32_t total_key(float v) {
    int32_t bits = std::bit_cast<int32_t>(v);
    bits ^= int32_t(uint32_t(bits >> 31) >> 1);
    return bits;
}

}  // namespace

// `VICIOUS_BENCH_CSV`'s file.
struct FrameLog {
    std::shared_ptr<Channel> tx;
    std::thread writer;
    uint64_t start = 0;
    uint64_t last = 0;
    uint64_t drawn = 0;
    uint64_t frame = 0;

    static std::unique_ptr<FrameLog> create(const std::string& path, uint64_t now, uint64_t drawn, DWORD& error,
                                            std::string& error_shown);
    void present(uint64_t now, uint64_t drawn_now, std::optional<Stages> stages);
    ~FrameLog();
};

std::unique_ptr<FrameLog> FrameLog::create(const std::string& path, uint64_t now, uint64_t drawn, DWORD& error,
                                           std::string& error_shown) {
    const HANDLE file = CreateFileW(wide(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        error_shown = os_error_text(error);
        return nullptr;
    }
    Out out;
    out.file = file;
    out.buffer.reserve(BUFFER);
    const char* stages = vicious_gpu_reflex_stages_on() != 0 ? STAGE_COLUMNS : "";
    const bool split_on = vicious_gpu_split_on() != 0;
    const char* split = split_on ? SPLIT_COLUMNS : "";
    const std::string extra = split_on ? std::string(vicious_gpu_split_extra_header()) : std::string();
    // Switches of ours that add columns, each after all before it.
    const char* tex = vicious_gpu_texmake_report_on() != 0 ? vicious_gpu_texmake_header() : "";
    const char* card = vicious_gpu_frametime_on() != 0 ? vicious_gpu_frametime_header() : "";
    const std::string latency = vicious_gpu_reflex_latency_on() != 0 ? vicious_gpu_reflex_latency_header() : "";
    std::string place;
    if (place_on()) {
        size_t len = 0;
        const char* text = vicious_gpu_place_header(&len);
        place.assign(text, len);
    }
    const char* bus = bus_on() ? vicious_gpu_busacct_header() : "";
    const char* stall = host_stall_on() ? vicious_gpu_hoststall_header() : "";
    const std::string audio = vicious_gpu_audiocsv_on() != 0 ? vicious_gpu_audiocsv_header() : "";
    const char* waits = stall_stacks_on() ? vicious_gpu_stallstacks_header() : "";
    out.put(std::format("frame,elapsed_ms,frame_ms,draws{}{}{}{}{}{}{}{}{}{}{}\n", stages, split, extra, tex ? tex : "",
                        card ? card : "", latency, place, bus ? bus : "", stall, audio, waits));
    auto log = std::make_unique<FrameLog>();
    log->tx = std::make_shared<Channel>();
    log->start = now;
    log->last = now;
    log->drawn = drawn;
    try {
        log->writer = std::thread(write_rows, std::move(out), log->tx);
    } catch (const std::system_error& e) {
        // No writer: the file made stays, closed.
        CloseHandle(file);
        error = 0;
        error_shown = e.what();
        return nullptr;
    }
    return log;
}

// A present at `now` with `drawn` draws so far, and the frame's stages (some
// exactly when `VICIOUS_REFLEX_SLEEP` or `VICIOUS_SUBMIT_SPLIT` gave the
// header its columns).
void FrameLog::present(uint64_t now, uint64_t drawn_now, std::optional<Stages> stages) {
    frame += 1;
    Row row;
    row.frame = frame;
    row.elapsed_ms = ms_of(now > start ? now - start : 0);
    row.frame_ms = ms_of(now > last ? now - last : 0);
    row.draws = drawn_now > drawn ? drawn_now - drawn : 0;
    row.stages = std::move(stages);
    row.tex = taken<TEX_COLUMNS>([](float* o) { return vicious_gpu_texmake_frame_columns(o) != 0; });
    row.card = taken<CARD_COLUMNS>([](float* o) { return vicious_gpu_frametime_columns(o) != 0; });
    {
        std::string text;
        if (vicious_gpu_reflex_latency_columns(&sink_into, &text) != 0) row.latency = std::move(text);
    }
    row.place = taken<PLACE_COLUMNS>([](float* o) { return place_on() && vicious_gpu_place_columns(o) != 0; });
    row.bus = taken<BUS_COLUMNS>([](float* o) { return bus_on() && vicious_gpu_busacct_columns(o) != 0; });
    row.stall = taken<STALL_COLUMNS>([](float* o) { return host_stall_on() && vicious_gpu_hoststall_columns(o) != 0; });
    row.audio = taken<AUDIO_COLUMNS>([](float* o) { return vicious_gpu_audiocsv_columns(o, AUDIO_COLUMNS) != 0; });
    row.waits =
        taken<WAITS_COLUMNS>([](float* o) { return stall_stacks_on() && vicious_gpu_stallstacks_columns(o) != 0; });
    last = now;
    drawn = drawn_now;
    if (!tx) return;
    {
        std::lock_guard lock(tx->lock);
        if (tx->gone) {
            // The writer stopped (said in the log); no more rows.
            tx = nullptr;
            return;
        }
        tx->rows.push_back(std::move(row));
    }
    tx->cv.notify_one();
    ROWS_SENT.fetch_add(1, RELAXED);
}

// Ends the queue and waits for the writer to write and flush the rest.
FrameLog::~FrameLog() {
    // (A writer that stopped needs no telling: it has ended.)
    if (tx) {
        {
            std::lock_guard lock(tx->lock);
            tx->closed = true;
        }
        tx->cv.notify_all();
        tx = nullptr;
    }
    if (writer.joinable()) writer.join();
}

// The file `VICIOUS_BENCH_CSV` names, made now; null if the variable is not
// set or the file cannot be made (said in the log).
FrameLog* open(uint64_t now, uint64_t drawn) {
    std::optional<std::string> path = var("VICIOUS_BENCH_CSV");
    if (!path) path = var("VICIOUS_FRAME_CSV");
    if (!path) return nullptr;
    const double unix = unix_ms();
    DWORD error = 0;
    std::string shown;
    std::unique_ptr<FrameLog> log = FrameLog::create(*path, now, drawn, error, shown);
    if (!log) {
        logf(Level::Warn, TARGET, "frame CSV: cannot create it (it must not exist yet) path={} error={}", *path, shown);
        return nullptr;
    }
    static std::once_flag once;
    std::call_once(once, [] { vicious_gpu_stall_on_exit(&at_exit, nullptr); });
    logf(Level::Info, TARGET,
         "frame CSV (VICTORY_BENCH_CSV) from VICIOUS_BENCH_CSV: one line per present from now, elapsed_ms counted from "
         "unix_ms path={} unix_ms={:.3f}",
         *path, unix);
    return log.release();
}

// Whether the `frame times:` line is wanted: with the CSV, or
// `VICIOUS_FRAME_TIMES=1`.
bool frame_times_wanted() {
    return var("VICIOUS_BENCH_CSV") || var("VICIOUS_FRAME_CSV") || trimmed(env("VICIOUS_FRAME_TIMES")) == "1";
}

// Logs the times between presents in `intervals` (ms): the count, median,
// 95th and 99th percentile, longest, and how many took over 50 and over
// 100 ms.
void frame_times_line(std::span<const float> given) {
    if (given.empty()) return;
    std::vector<float> intervals(given.begin(), given.end());
    std::sort(intervals.begin(), intervals.end(), [](float a, float b) { return total_key(a) < total_key(b); });
    const auto at = [&](float q) { return intervals[size_t(std::round(float(intervals.size() - 1) * q))]; };
    const auto over = [&](float ms) {
        return size_t(std::count_if(intervals.begin(), intervals.end(), [&](float t) { return t > ms; }));
    };
    logf(Level::Info, "vicious_gpu::frame_times",
         "frame times: {} frames, median {:.1f} ms, p95 {:.1f}, p99 {:.1f}, longest {:.1f}; {} over 50 ms, {} over 100 "
         "ms",
         intervals.size(), at(0.5f), at(0.95f), at(0.99f), intervals.back(), over(50.0f), over(100.0f));
}

// With the CSV on: the frame-rate figures once more, under the target and in
// the form the bench scorer reads.
void scorer_frame_line(double fps, double ms, double draws) {
    logf(Level::Info, "victory_gpu::host",
         "{:.1f} fps, {:.1f} ms/frame (VICIOUS_BENCH_CSV: the frame line in the scorer's form), {:.0f} draws/frame", fps,
         ms, draws);
}

// What `VICIOUS_EXIT_AFTER` asks: seconds above 0, whole or not.
std::optional<double> exit_after_seconds(std::string_view text) {
    std::string t = trimmed(text);
    // An f64: an optional sign, then the number.
    std::string_view n = t;
    if (!n.empty() && n.front() == '+') n.remove_prefix(1);
    double seconds = 0;
    const auto [end, ec] = std::from_chars(n.data(), n.data() + n.size(), seconds);
    if (n.empty() || ec != std::errc() || end != n.data() + n.size()) return std::nullopt;
    if (!std::isfinite(seconds) || !(seconds > 0.0)) return std::nullopt;
    // A duration in whole nanoseconds, below 2^64 seconds.
    if (seconds >= 18446744073709551616.0) return std::nullopt;
    const double whole = std::floor(seconds);
    double nanos = std::round((seconds - whole) * 1e9);
    double secs = whole;
    if (nanos >= 1e9) {
        secs += 1;
        nanos -= 1e9;
    }
    return secs + nanos / 1e9;
}

// At the first present of a presenter showing in `hwnd`: with
// `VICIOUS_EXIT_AFTER` or `VICIOUS_EXIT_WHEN` set, starts (once) the thread
// that ends the program by itself. Does nothing otherwise.
void arm_exit(size_t hwnd) {
    static std::once_flag once;
    EXIT_WINDOW.store(hwnd, RELAXED);
    std::call_once(once, [] {
        std::optional<std::string> after;
        if (env_set("VICIOUS_EXIT_AFTER"))
            after = env("VICIOUS_EXIT_AFTER");
        else if (env_set("VICIOUS_EXIT_AFTER_S"))
            after = env("VICIOUS_EXIT_AFTER_S");
        const std::optional<double> seconds = after ? exit_after_seconds(*after) : std::nullopt;
        if (after && !seconds)
            logf(Level::Warn, TARGET,
                 "VICIOUS_EXIT_AFTER: not a number of seconds above 0; the program is not ended by it");
        std::optional<std::string> file = var("VICIOUS_EXIT_WHEN");
        if (!file) file = var("VICIOUS_EXIT_WHEN_FILE");
        if (!seconds && !file) return;
        logf(Level::Info, TARGET,
             "the program ends by itself (VICIOUS_EXIT_AFTER={} s after the first frame, VICIOUS_EXIT_WHEN={})",
             seconds ? std::format("Some({})", debug_f64(*seconds)) : std::string("None"),
             file ? std::format("Some({})", debug_str(*file)) : std::string("None"));
        const auto start = std::chrono::steady_clock::now();
        const std::wstring watched = file ? wide(*file) : std::wstring();
        try {
            std::thread([seconds, file, watched, start] {
                SetThreadDescription(GetCurrentThread(), L"vicious-exit-watch");
                const char* why = nullptr;
                for (;;) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(250));
                    if (seconds &&
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() >= *seconds) {
                        why = "VICIOUS_EXIT_AFTER elapsed";
                        break;
                    }
                    if (file && GetFileAttributesW(watched.c_str()) != INVALID_FILE_ATTRIBUTES) {
                        why = "VICIOUS_EXIT_WHEN's file is there";
                        break;
                    }
                }
                logf(Level::Info, TARGET, "the program ends by itself: {}; closing its window ran_s={:.1f}", why,
                     std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
                for (;;) {
                    post_close(EXIT_WINDOW.load(RELAXED));
                    std::this_thread::sleep_for(std::chrono::seconds(5));
                }
            }).detach();
        } catch (const std::system_error& e) {
            logf(Level::Warn, TARGET, "the program cannot end by itself: no thread to watch for it error={}", e.what());
        }
    });
}

}  // namespace vicious::gpu::host::frame_log

using namespace vicious::gpu::host;

extern "C" {

void* vicious_gpu_framelog_open(uint64_t now_ns, uint64_t drawn) {
    return frame_log::open(now_ns, drawn);
}

void vicious_gpu_framelog_present(void* log, uint64_t now_ns, uint64_t drawn, const vicious_gpu_framelog_stages* stages) {
    if (!log) return;
    std::optional<frame_log::Stages> row;
    if (stages) {
        frame_log::Stages s;
        if (stages->n_values) s.values.assign(stages->values, stages->values + stages->n_values);
        if (stages->n_extras) s.extras.assign(stages->extras, stages->extras + stages->n_extras);
        if (stages->wait_at >= 0) s.wait_at = uint32_t(stages->wait_at);
        row = std::move(s);
    }
    static_cast<frame_log::FrameLog*>(log)->present(now_ns, drawn, std::move(row));
}

void vicious_gpu_framelog_close(void* log) {
    delete static_cast<frame_log::FrameLog*>(log);
}

int32_t vicious_gpu_framelog_times_wanted(void) { return frame_log::frame_times_wanted() ? 1 : 0; }

void vicious_gpu_framelog_times_line(const float* intervals, size_t n) {
    if (!intervals || n == 0) return;
    frame_log::frame_times_line(std::span<const float>(intervals, n));
}

void vicious_gpu_framelog_arm_exit(size_t hwnd) { frame_log::arm_exit(hwnd); }

}  // extern "C"
