// The unattended moving benchmark ("drive bench"), off unless
// VICIOUS_DRIVE_BENCH=1: player look, warp, clock, fly, the main-thread frame
// boundary (title calls, below) and the keys, in one thread of ours, so no
// script talks to the game while it runs.
//
// The sequence:
// 1. Menus: Enter (the pad's A) for 0.2 s every 4 s until the world is
//    reached: 500 draws a frame or more over the last 5 s. Gives up after
//    VICIOUS_DRIVE_BOOT s.
// 2. 8 s later: the frame boundary must run (once a second at least; asked
//    again 3 s later), W held 3 s, 5 s wait, the player structure must be
//    plausible, the clock set to 12:00 and frozen, the player warped to the
//    route's start (1.5 m above it, facing along the first leg, through the
//    title's own matrix setter on its main thread).
// 3. Settle VICIOUS_DRIVE_SETTLE s (60): every 5 s a tap of W or S (0.12 s,
//    in turn).
// 4. The fly: the player set on the route every frame on the main thread (the
//    setter with notify, physics, warp: gravity and collisions never act),
//    VICIOUS_DRIVE_SPEED m/s of real time (20) or VICIOUS_DRIVE_STEP m a
//    frame, VICIOUS_DRIVE_UP m above the road (6), VICIOUS_DRIVE_LAPS laps (2)
//    of the closed loop (4,698.6 m), taps every 5 s unless
//    VICIOUS_DRIVE_TAPS=0. Log lines `posfind fly: lap N of M started
//    unix=..` and `posfind fly: finished: .. unix=..` (the scorer's lap
//    windows). Stopped if it runs past max(900 s, 1.5 x the planned time +
//    300 s).
// 5. The end, or any stop on the way: the file VICIOUS_EXIT_WHEN names is
//    written, so the program closes its own window: nothing is killed.
//
// VICIOUS_DRIVE_DIR=<folder> (default: the folder of VICIOUS_BENCH_CSV, else
// of VICIOUS_EXIT_WHEN): tp-log.txt, fly-progress.txt every second and
// fly-end.txt.
//
// Deaths: every fly counts "deaths/respawns seen" (must be 0): a game move of
// the player over 50 m between two of our sets, or the player more than 50 m
// off the warp target when the fly starts. VICIOUS_DRIVE_GOD=1: a death seen
// refuses or ends the fly at once.
//
// Title addresses (image base 0x140000000): the global 0x14ab56e38 holds the
// local player entity; its transform: right +0x40, forward +0x50, up +0x60,
// the position +0x70 packed as f32 local x, y, z, i16 cell x, cell y of 32 m.
// 0x14a02cf70: the streaming focus, packed the same way. The setter
// Entity_SetMatrix 0x145270110 (entity, &matrix, notify, physics, warp); the
// entity's vtable slot +0x170 must hold it or a known override. The clock:
// i32 hour, minute, second at 0x14ab5cdd0, its advance interval at
// 0x147f028e4.
//
// The frame boundary (title calls): the one call of the per-frame update
// Frame_State3Update (0x140812620) at 0x1453ec03b is redirected: our routine
// runs first (the fly, then at most MOST_PER_FRAME queued jobs), then the
// update. There is no guard around a call of title code: a fault in it is
// the title's crash. Every job is logged before it runs.
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "bridge/hle.h"
#include "bridge/loader.h"
#include "hle/common.h"
#include "hle/guards/guards.h"
#include "bridge/gpudraw.h"
#include "hle/threadname.h"

namespace vicious::hle::bench {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

constexpr std::string_view kTarget = "benchfly";
constexpr std::string_view kCalls = "titlecalls";

// ---- title calls: the frame boundary ----

constexpr uint64_t PREFERRED = 0x1'4000'0000;
constexpr size_t STATE3_CALL_SITE = 0x053e'c03b;
constexpr size_t STATE3_UPDATE = 0x0081'2620;
constexpr size_t MOST_PER_FRAME = 4;
constexpr auto FINISH_MOST = 10s;

struct Job {
    const char* what;
    std::function<void()> run;
};

std::mutex queue_lock;
std::deque<Job> queue;
std::atomic<size_t> queued{0};
std::atomic<bool> installed{false};
std::atomic<uint32_t> boundary_thread{0};
std::atomic<uint64_t> frames{0}, elsewhere{0}, ran{0}, failed_jobs{0};

// A routine run at every boundary until it answers false (the fly).
std::mutex tick_lock;
std::optional<std::pair<const char*, std::function<bool(uint64_t)>>> tick_routine;
std::atomic<bool> ticking{false};

std::string err_text(const char* what) {
    try {
        throw;
    } catch (const std::exception& e) {
        return std::string(what) + " (" + e.what() + ")";
    } catch (...) {
        return what;
    }
}

void tick(uint64_t frame) {
    std::lock_guard g(tick_lock);
    if (!tick_routine) {
        ticking.store(false, std::memory_order_release);
        return;
    }
    const char* what = tick_routine->first;
    bool more = false;
    try {
        more = tick_routine->second(frame);
    } catch (...) {
        failed_jobs.fetch_add(1, std::memory_order_relaxed);
        log(Level::Warn, kCalls,
            std::string("drive bench: the per-frame ") + what +
                " panicked (ours, not the title's); it is dropped and the frame goes on");
        more = false;
    }
    if (!more) {
        tick_routine.reset();
        ticking.store(false, std::memory_order_release);
        log(Level::Info, kCalls, std::string("drive bench: the per-frame ") + what + " ended (frame " + std::to_string(frame) + ")");
    }
}

// Runs before each call of the per-frame update, on its thread.
void boundary(guards::Regs*) {
    const uint32_t me = GetCurrentThreadId();
    uint32_t first = 0;
    if (boundary_thread.compare_exchange_strong(first, me, std::memory_order_acq_rel)) {
        log(Level::Info, kCalls,
            "drive bench: the frame boundary first ran on this thread (the per-frame update's); jobs run on it only thread=" +
                std::to_string(me));
    } else if (first != me) {
        if (elsewhere.fetch_add(1, std::memory_order_relaxed) == 0)
            log(Level::Warn, kCalls,
                "drive bench: the frame boundary ran on another thread too; no job runs there thread=" + std::to_string(me) +
                    " first=" + std::to_string(first));
        return;
    }
    const uint64_t frame = frames.fetch_add(1, std::memory_order_relaxed) + 1;
    if (ticking.load(std::memory_order_acquire)) tick(frame);
    if (queued.load(std::memory_order_acquire) == 0) return;
    for (size_t k = 0; k < MOST_PER_FRAME; ++k) {
        std::optional<Job> job;
        {
            std::lock_guard g(queue_lock);
            if (!queue.empty()) {
                job = std::move(queue.front());
                queue.pop_front();
            }
        }
        if (!job) break;
        queued.fetch_sub(1, std::memory_order_acq_rel);
        log(Level::Info, kCalls, std::string("drive bench: ") + job->what + " runs on the main thread (frame " + std::to_string(frame) + ")");
        const auto started = Clock::now();
        try {
            job->run();
            ran.fetch_add(1, std::memory_order_relaxed);
            log(Level::Info, kCalls,
                std::string("drive bench: ") + job->what + " done in " +
                    fixed(std::chrono::duration<double, std::milli>(Clock::now() - started).count(), 3) + " ms");
        } catch (...) {
            failed_jobs.fetch_add(1, std::memory_order_relaxed);
            log(Level::Warn, kCalls, std::string("drive bench: ") + job->what + " panicked (ours, not the title's); the frame goes on");
        }
    }
}

void calls_install(uintptr_t base) {
    vicious_loader_error_t e{};
    if (vicious_loader_redirect_call(base + STATE3_CALL_SITE, base + STATE3_UPDATE, uintptr_t(&boundary), &e) == 0) {
        installed.store(true, std::memory_order_release);
        log(Level::Info, kCalls,
            "drive bench (VICIOUS_DRIVE_BENCH): the frame boundary is installed (jobs run before each per-frame update, on its thread, " +
                std::to_string(MOST_PER_FRAME) + " at the most) site=" + hex(PREFERRED + STATE3_CALL_SITE) +
                " target=" + hex(PREFERRED + STATE3_UPDATE));
    } else {
        log(Level::Warn, kCalls,
            "drive bench (VICIOUS_DRIVE_BENCH): the frame boundary is not installed: the call at 0x1453ec03b differs (another build?); nothing changed, the benchmark will stop error=" +
                loader_error_text(e.text, std::min(e.len, sizeof e.text), e.os_error));
    }
}

uint64_t boundaries() { return frames.load(std::memory_order_relaxed); }

std::optional<std::string> ready() {
    if (!installed.load(std::memory_order_acquire))
        return "refused: the frame boundary is not installed (the bytes at 0x1453ec03b are not `call 0x140812620`: see the log); nothing written or called";
    return std::nullopt;
}

std::optional<std::string> run_per_frame(const char* what, std::function<bool(uint64_t)> routine) {
    if (auto r = ready()) return r;
    std::lock_guard g(tick_lock);
    if (tick_routine) return std::string("refused: the per-frame ") + tick_routine->first + " still runs; nothing changed";
    tick_routine.emplace(what, std::move(routine));
    ticking.store(true, std::memory_order_release);
    log(Level::Info, kCalls,
        std::string("drive bench: the per-frame ") + what + " runs from the next boundary on (frame " +
            std::to_string(boundaries() + 1) + ")");
    return std::nullopt;
}

bool end_per_frame() {
    std::lock_guard g(tick_lock);
    ticking.store(false, std::memory_order_release);
    const bool had = tick_routine.has_value();
    tick_routine.reset();
    return had;
}

// What a job returned, the boundary it ran at, and how long the caller waited.
template <class T>
struct Ran {
    T value;
    uint64_t frame;
    double waited_ms;
};

template <class T>
struct Slot {
    std::mutex lock;
    std::condition_variable cv;
    // 0 waiting, 1 started, 2 cancelled
    int state = 0;
    std::optional<std::pair<T, uint64_t>> result;
    bool ended = false;
};

// Queues `job` for the title's main thread and waits up to `timeout` for it.
// A job not taken by then is cancelled and never runs; one already running is
// waited for up to FINISH_MOST more. The result, or the reason.
template <class T, class F>
std::pair<std::optional<Ran<T>>, std::string> run_on_main(const char* what, std::chrono::milliseconds timeout, F job) {
    if (auto r = ready()) return {std::nullopt, *r};
    auto slot = std::make_shared<Slot<T>>();
    Job j{what, [slot, job = std::move(job)]() mutable {
              {
                  std::lock_guard g(slot->lock);
                  if (slot->state != 0) return;  // given up by the caller
                  slot->state = 1;
              }
              struct Done {
                  Slot<T>* s;
                  ~Done() {
                      std::lock_guard g(s->lock);
                      s->ended = true;
                      s->cv.notify_all();
                  }
              } done{slot.get()};
              T value = job();
              std::lock_guard g(slot->lock);
              slot->result.emplace(std::move(value), frames.load(std::memory_order_relaxed));
          }};
    queued.fetch_add(1, std::memory_order_acq_rel);
    {
        std::lock_guard g(queue_lock);
        queue.push_back(std::move(j));
    }
    const auto asked = Clock::now();
    std::unique_lock g(slot->lock);
    if (!slot->cv.wait_for(g, timeout, [&] { return slot->ended; })) {
        if (slot->state == 0) {
            slot->state = 2;
            return {std::nullopt, std::string(what) + ": not taken by the main thread within " + std::to_string(timeout.count()) +
                                      " ms (no per-frame update meanwhile: a menu, a load, a pause?; " +
                                      std::to_string(boundaries()) + " boundaries so far); cancelled, so it never runs"};
        }
        if (!slot->cv.wait_for(g, FINISH_MOST, [&] { return slot->ended; }))
            return {std::nullopt, std::string(what) + ": started on the main thread but not finished " +
                                      std::to_string(std::chrono::duration_cast<std::chrono::seconds>(timeout + FINISH_MOST).count()) +
                                      " s later (the title may be stuck in the call)"};
    }
    if (!slot->result)
        return {std::nullopt, std::string(what) + ": ended on the main thread without a result (a panic of ours: see the log)"};
    return {Ran<T>{std::move(slot->result->first), slot->result->second,
                   std::chrono::duration<double, std::milli>(Clock::now() - asked).count()},
            {}};
}

// The boundary's state and how often it ran in the last second (sleeps 1 s).
std::pair<std::string, uint64_t> calls_status() {
    const uint64_t before = boundaries();
    std::this_thread::sleep_for(1s);
    const uint64_t after = boundaries();
    const uint32_t thread = boundary_thread.load(std::memory_order_acquire);
    return {"calls: boundary " +
                std::string(installed.load() ? "installed at 0x1453ec03b (call of 0x140812620)" : "not installed") + "; thread " +
                (thread == 0 ? std::string("none yet") : std::to_string(thread)) + "; " + std::to_string(after) +
                " boundaries so far, " + std::to_string(after - before) + " in the last second; " +
                std::to_string(elsewhere.load()) + " on other threads (no job runs there); " + std::to_string(ran.load()) +
                " jobs run, " + std::to_string(failed_jobs.load()) + " panicked, " + std::to_string(queued.load()) + " queued now",
            after - before};
}

// A title function of up to five integer arguments (Microsoft x64).
using TitleFn5 = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t call5(uintptr_t at, std::array<uint64_t, 5> a) { return reinterpret_cast<TitleFn5>(at)(a[0], a[1], a[2], a[3], a[4]); }

// ---- the bench ----

using V3 = std::array<float, 3>;
constexpr V3 ROUTE[6] = {
    V3{-690.2f, 170.8f, 3.7f}, V3{-709.2f, 514.6f, 4.1f},  V3{-747.0f, 1199.0f, 4.0f},
    V3{-150.0f, 1200.0f, 4.0f}, V3{-150.0f, -600.0f, 4.0f}, V3{-650.0f, -600.0f, 4.0f},
};
constexpr float WARP_UP = 1.5f;
constexpr DWORD WRITABLE = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
constexpr DWORD READABLE = WRITABLE | PAGE_READONLY | PAGE_EXECUTE_READ;
constexpr uint64_t GHIDRA_BASE = 0x1'4000'0000;
constexpr uint64_t PLAYER_GLOBAL = 0x1'4ab5'6e38;
constexpr uint64_t FOCUS_GLOBAL = 0x1'4a02'cf70;
constexpr size_t BASIS_AT = 0x40, ENTITY_LEN = 0x40, POS_LEN = 16;
constexpr double CELL = 32.0;
constexpr float BASIS_TOLERANCE = 0.1f, KEPT = 1.0f, XY_MOST = 20000.0f, Z_MOST = 3000.0f;
constexpr uint64_t USER_END = 0x8000'0000'0000;
constexpr uint64_t ENTITY_SET_MATRIX = 0x1'4527'0110, PHYSICAL_SET_MATRIX = 0x1'401a'5f20, PED_SET_MATRIX = 0x1'4506'e300;
constexpr size_t SET_MATRIX_SLOT = 0x170;
constexpr uint64_t CLOCK_GLOBAL = 0x1'4ab5'cdd0, CLOCK_INTERVAL = 0x1'47f0'28e4;
constexpr auto CALL_WAIT = std::chrono::milliseconds(5000);
constexpr uint8_t FLAGS = 0b111;
constexpr uint64_t FLY_RECHECK_EVERY = 60;
constexpr uint8_t FLY_RUNNING = 0, FLY_FINISHED = 1, FLY_STOPPED = 2, FLY_FAILED = 3;
constexpr float DEATH_DRIFT = 50.0f;

std::string f32s(float v) {
    char b[32];
    const auto r = std::to_chars(b, b + sizeof b, v);
    return std::string(b, r.ptr);
}
std::string xyz(const V3& v) { return f32s(v[0]) + " " + f32s(v[1]) + " " + f32s(v[2]); }
std::string opt_xyz(const std::optional<V3>& v) { return v ? xyz(*v) : "? ? ?"; }

std::optional<std::string> var(const char* name) {
    const auto v = guards::env_raw(name);
    if (!v) return std::nullopt;
    std::string t = guards::trimmed_copy(*v);
    if (t.empty()) return std::nullopt;
    return t;
}

// VICIOUS_DRIVE_BENCH=1. Read once.
bool on() {
    static const bool v = var("VICIOUS_DRIVE_BENCH") == "1";
    return v;
}

struct Plan {
    uint32_t laps;
    uint64_t settle_s;
    float speed;
    std::optional<float> step;
    float up;
    bool taps, god;
    uint64_t boot_s;
    std::optional<fs::path> dir, exit_file;
};

std::optional<float> parse_f32(std::string_view s) {
    if (!s.empty() && s[0] == '+') s.remove_prefix(1);
    float v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (s.empty() || r.ec != std::errc() || r.ptr != s.data() + s.size()) return std::nullopt;
    return v;
}

float number(const char* name, float def, float lo, float hi) {
    const auto v = var(name);
    if (!v) return def;
    const auto x = parse_f32(*v);
    if (x && std::isfinite(*x) && *x >= lo && *x <= hi) return *x;
    log(Level::Warn, kTarget,
        std::string(name) + "=" + as_quoted(*v) + " is not a number from " + f32s(lo) + " to " + f32s(hi) + "; " + f32s(def) + " is used");
    return def;
}

std::optional<fs::path> path_var(const char* a, const char* b) {
    auto v = var(a);
    if (!v) v = var(b);
    if (!v) return std::nullopt;
    return fs::path(utf16(*v));
}

std::optional<fs::path> parent(const std::optional<fs::path>& p) {
    if (!p) return std::nullopt;
    return p->parent_path();
}

Plan make_plan() {
    Plan p;
    p.exit_file = path_var("VICIOUS_EXIT_WHEN", "VICIOUS_EXIT_WHEN_FILE");
    const auto csv = path_var("VICIOUS_BENCH_CSV", "VICIOUS_FRAME_CSV");
    if (const auto d = var("VICIOUS_DRIVE_DIR")) p.dir = fs::path(utf16(*d));
    else if (csv) p.dir = parent(csv);
    else if (p.exit_file) p.dir = parent(p.exit_file);
    if (p.dir && p.dir->empty()) p.dir.reset();
    if (var("VICIOUS_DRIVE_STEP")) p.step = number("VICIOUS_DRIVE_STEP", 0.5f, 0.001f, 50.0f);
    p.laps = uint32_t(number("VICIOUS_DRIVE_LAPS", 2.0f, 1.0f, 100.0f));
    p.settle_s = uint64_t(number("VICIOUS_DRIVE_SETTLE", 60.0f, 0.0f, 3600.0f));
    p.speed = number("VICIOUS_DRIVE_SPEED", 20.0f, 0.1f, 200.0f);
    p.up = number("VICIOUS_DRIVE_UP", 6.0f, -100.0f, 1000.0f);
    p.taps = var("VICIOUS_DRIVE_TAPS") != "0";
    p.god = var("VICIOUS_DRIVE_GOD") == "1";
    p.boot_s = uint64_t(number("VICIOUS_DRIVE_BOOT", 600.0f, 30.0f, 7200.0f));
    return p;
}

std::string path_text(const std::optional<fs::path>& p) { return p ? utf8(p->native()) : "none"; }

bool write_file(const fs::path& p, const std::string& body, std::string* error) {
    const HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        *error = os_error_text(GetLastError());
        return false;
    }
    DWORD wrote = 0;
    const bool ok = WriteFile(h, body.data(), DWORD(body.size()), &wrote, nullptr) && wrote == body.size();
    if (!ok) *error = os_error_text(GetLastError());
    CloseHandle(h);
    return ok;
}

// Writes the exit file, so the program ends itself.
void request_exit(const Plan& plan, const std::string& why) {
    if (!plan.exit_file) {
        log(Level::Warn, kTarget, "drive bench: " + why + "; VICIOUS_EXIT_WHEN is not set, so the program goes on");
        return;
    }
    std::string e;
    if (write_file(*plan.exit_file, why, &e))
        log(Level::Info, kTarget, "drive bench: the exit is asked for (" + why + ") file=" + path_text(plan.exit_file));
    else
        log(Level::Warn, kTarget, "drive bench: the exit file cannot be written: " + e + " file=" + path_text(plan.exit_file));
}

// ---- keys (the pad the title sees) ----

enum class Key { Enter, W, S };
std::atomic<bool> holding{false};
std::mutex held_lock;
std::vector<std::tuple<Clock::time_point, Clock::time_point, Key>> held;

void press(Key key, Clock::duration hold) {
    const auto now = Clock::now();
    std::lock_guard g(held_lock);
    held.emplace_back(now, now + hold, key);
    holding.store(true, std::memory_order_release);
}

// ---- tp-log.txt ----

double unix_now() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

struct TpLog {
    std::optional<fs::path> dir;
    void say(const std::string& text) const {
        log(Level::Info, kTarget, "drive bench: " + text);
        if (!dir) return;
        const uint64_t secs = uint64_t(unix_now()) % 86'400;
        char t[16];
        std::snprintf(t, sizeof t, "%02llu:%02llu:%02llu ", secs / 3600, secs / 60 % 60, secs % 60);
        const std::string line = t + text + "\r\n";
        std::error_code ec;
        fs::create_directories(*dir, ec);
        const HANDLE h = CreateFileW((*dir / L"tp-log.txt").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                     nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
        DWORD w = 0;
        WriteFile(h, line.data(), DWORD(line.size()), &w, nullptr);
        CloseHandle(h);
    }
};

// ---- memory ----

bool region_allows(uintptr_t at, size_t len, DWORD mask) {
    if (at + len < at) return false;
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<const void*>(at), &info, sizeof info) == 0) return false;
    return info.State == MEM_COMMIT && (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0 && (info.Protect & mask) != 0 &&
           at + len <= uintptr_t(info.BaseAddress) + info.RegionSize;
}
bool readable_len(uintptr_t at, size_t len) { return region_allows(at, len, READABLE); }
bool writable_len(uintptr_t at, size_t len) { return region_allows(at, len, WRITABLE); }

template <size_t N>
std::optional<std::array<uint8_t, N>> read_array(uintptr_t at) {
    std::array<uint8_t, N> b;
    if (!guards::safe_read(at, b.data(), N)) return std::nullopt;
    return b;
}

std::optional<uint64_t> read_u64(uintptr_t at) {
    if (!readable_len(at, 8)) return std::nullopt;
    const auto b = read_array<8>(at);
    if (!b) return std::nullopt;
    uint64_t v;
    std::memcpy(&v, b->data(), 8);
    return v;
}

bool write_bytes(uintptr_t at, const void* bytes, size_t n) {
    SIZE_T wrote = 0;
    return WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(at), bytes, n, &wrote) && wrote == n;
}

// ---- the title's image and the player ----

struct Image {
    uintptr_t base;
    size_t size;
    std::optional<uintptr_t> at(uint64_t ghidra, size_t len) const {
        if (ghidra < GHIDRA_BASE) return std::nullopt;
        const uint64_t off = ghidra - GHIDRA_BASE;
        if (off + len > size) return std::nullopt;
        return base + off;
    }
};

std::pair<std::optional<Image>, std::string> title_image() {
    const uintptr_t base = vicious_hle_main_image();
    if (base == 0) return {std::nullopt, "the title's main image is not mapped yet"};
    const auto l = read_array<4>(base + 0x3c);
    uint32_t lfanew = 0;
    if (l) std::memcpy(&lfanew, l->data(), 4);
    if (!l || lfanew > 0x1000) return {std::nullopt, "the image at " + hex(base) + " has no PE headers that can be read"};
    const uintptr_t nt = base + lfanew;
    const auto sig = read_array<4>(nt);
    uint32_t s = 0;
    if (sig) std::memcpy(&s, sig->data(), 4);
    if (!sig || s != 0x4550) return {std::nullopt, "the image at " + hex(base) + " has no PE signature"};
    const auto sz = read_array<4>(nt + 0x50);
    if (!sz) return {std::nullopt, "the image at " + hex(base) + ": SizeOfImage cannot be read"};
    uint32_t size = 0;
    std::memcpy(&size, sz->data(), 4);
    return {Image{base, size}, {}};
}

struct Transform {
    V3 right, forward, up, local;
    std::array<int16_t, 2> cell;
};

V3 floats(const uint8_t* b) {
    V3 v;
    std::memcpy(v.data(), b, 12);
    return v;
}

std::pair<V3, std::array<int16_t, 2>> unpack(const uint8_t* b) {
    std::array<int16_t, 2> c;
    std::memcpy(c.data(), b + 12, 4);
    return {floats(b), c};
}

Transform decode(const std::array<uint8_t, ENTITY_LEN>& raw) {
    const auto [local, cell] = unpack(raw.data() + 0x30);
    return {floats(raw.data()), floats(raw.data() + 0x10), floats(raw.data() + 0x20), local, cell};
}

float dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

bool basis_plausible(const Transform& t) {
    const auto unit = [](const V3& v) { return std::abs(std::sqrt(dot(v, v)) - 1.0f) <= BASIS_TOLERANCE; };
    return unit(t.right) && unit(t.forward) && unit(t.up) && std::abs(dot(t.right, t.forward)) <= BASIS_TOLERANCE &&
           std::abs(dot(t.right, t.up)) <= BASIS_TOLERANCE && std::abs(dot(t.forward, t.up)) <= BASIS_TOLERANCE;
}

V3 world(const V3& local, const std::array<int16_t, 2>& cell) {
    return {float(double(local[0]) + CELL * cell[0]), float(double(local[1]) + CELL * cell[1]), local[2]};
}

// The packed bytes of a world position: cell = trunc(world / 32), local =
// world - 32 * cell for x and y, z as it is.
std::optional<std::array<uint8_t, POS_LEN>> pack(const V3& w) {
    std::array<uint8_t, POS_LEN> b{};
    for (int k = 0; k < 2; ++k) {
        const double cell = std::trunc(double(w[k]) / CELL);
        if (!std::isfinite(cell) || cell < -32768.0 || cell > 32767.0) return std::nullopt;
        const int16_t c = int16_t(cell);
        const float l = float(double(w[k]) - CELL * c);
        std::memcpy(b.data() + 4 * k, &l, 4);
        std::memcpy(b.data() + 12 + 2 * k, &c, 2);
    }
    std::memcpy(b.data() + 8, &w[2], 4);
    return b;
}

bool in_world(const V3& v) {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]) && std::abs(v[0]) <= XY_MOST &&
           std::abs(v[1]) <= XY_MOST && std::abs(v[2]) <= Z_MOST;
}
bool cells_ok(const std::array<int16_t, 2>& c) {
    return std::abs(CELL * c[0]) <= double(XY_MOST) + CELL && std::abs(CELL * c[1]) <= double(XY_MOST) + CELL;
}
float across(const V3& a, const V3& b) {
    const float dx = b[0] - a[0], dy = b[1] - a[1];
    return std::sqrt(dx * dx + dy * dy);
}
float distance(const V3& a, const V3& b) {
    float s = 0;
    for (int k = 0; k < 3; ++k) s += (b[k] - a[k]) * (b[k] - a[k]);
    return std::sqrt(s);
}
constexpr float kDeg = 57.29577951308232f;
std::array<V3, 3> yaw_rows(float degrees) {
    const float r = degrees / kDeg, s = std::sin(r), c = std::cos(r);
    return {V3{c, s, 0.0f}, V3{-s, c, 0.0f}, V3{0.0f, 0.0f, 1.0f}};
}
float heading_of(const V3& f) { return std::atan2(-f[0], f[1]) * kDeg; }

std::optional<std::string> entity_problem(uint64_t e) {
    if (e == 0) return "null (no player now: a menu, a load or a cut scene?)";
    if (e % 8 != 0) return hex(e) + " is not aligned to 8";
    if (e >= USER_END) return hex(e) + " lies above user addresses";
    if (!readable_len(uintptr_t(e) + BASIS_AT, ENTITY_LEN)) return hex(e) + ": its bytes +0x40..+0x80 are not committed and readable";
    return std::nullopt;
}

using Focus = std::pair<V3, std::array<int16_t, 2>>;
std::optional<Focus> focus_now(uintptr_t at) {
    if (!readable_len(at, POS_LEN)) return std::nullopt;
    const auto b = read_array<POS_LEN>(at);
    if (!b) return std::nullopt;
    return unpack(b->data());
}

// The player global, its entity and the focus; reads only.
struct Look {
    Image image;
    uintptr_t global;
    std::optional<uint64_t> entity;
    std::optional<std::string> problem;
    std::optional<std::array<uint8_t, ENTITY_LEN>> raw;
    uintptr_t focus_at;
    std::optional<Focus> focus;

    std::optional<Transform> transform() const {
        if (!raw) return std::nullopt;
        return decode(*raw);
    }

    // The entity's address and transform, if the pointer is plausible, the
    // vectors a plausible basis and the position in the world.
    std::pair<std::optional<std::pair<uintptr_t, Transform>>, std::string> checked() const {
        if (problem) return {std::nullopt, "the player pointer is not plausible: " + *problem};
        if (!entity) return {std::nullopt, "the player global cannot be read"};
        const auto t = transform();
        if (!t) return {std::nullopt, "the entity's bytes +0x40..+0x80 cannot be read"};
        if (!basis_plausible(*t))
            return {std::nullopt, "the vectors are not a plausible basis: the structure is not what it is thought to be"};
        const V3 at = world(t->local, t->cell);
        if (!cells_ok(t->cell) || !in_world(at))
            return {std::nullopt, "the decoded position " + xyz(at) + " (cell " + std::to_string(t->cell[0]) + " " +
                                      std::to_string(t->cell[1]) + ") is not in the world"};
        return {std::pair{uintptr_t(*entity), *t}, {}};
    }

    std::string summary() const {
        const auto t = transform();
        std::string holds;
        if (entity && !problem) holds = hex(*entity) + " plausible";
        else if (problem) holds = "not plausible: " + *problem;
        else holds = "unreadable";
        return "image " + hex(image.base) + ", player global at " + hex(global) + " holds " + holds + "; basis " +
               (t ? (basis_plausible(*t) ? "plausible" : "NOT plausible") : "not read") + "; world " +
               opt_xyz(t ? std::optional<V3>(world(t->local, t->cell)) : std::nullopt) + "; heading " +
               (t ? fixed(heading_of(t->forward), 1) : std::string("?")) + "; focus " +
               opt_xyz(focus ? std::optional<V3>(world(focus->first, focus->second)) : std::nullopt);
    }
};

std::pair<std::optional<Look>, std::string> look() {
    auto [image, why] = title_image();
    if (!image) return {std::nullopt, why};
    const auto global = image->at(PLAYER_GLOBAL, 8);
    if (!global)
        return {std::nullopt, "the player global " + hex(PLAYER_GLOBAL) + " lies outside the image (" + hex(image->size) + " bytes)"};
    const auto focus_at = image->at(FOCUS_GLOBAL, POS_LEN);
    if (!focus_at)
        return {std::nullopt, "the focus global " + hex(FOCUS_GLOBAL) + " lies outside the image (" + hex(image->size) + " bytes)"};
    Look l{*image, *global, read_u64(*global), {}, {}, *focus_at, focus_now(*focus_at)};
    l.problem = l.entity ? entity_problem(*l.entity) : std::optional<std::string>("the player global cannot be read");
    if (l.entity && !l.problem) l.raw = read_array<ENTITY_LEN>(uintptr_t(*l.entity) + BASIS_AT);
    return {l, {}};
}

// The matrix the setter takes: rows right, forward, up, then the packed
// position.
struct alignas(16) Matrix {
    uint8_t b[64];
};

Matrix matrix(const std::array<uint8_t, ENTITY_LEN>& raw, float heading, const std::array<uint8_t, POS_LEN>& packed) {
    Matrix m{};
    std::memcpy(m.b, raw.data(), 0x30);
    const auto rows = yaw_rows(heading);
    for (int r = 0; r < 3; ++r) std::memcpy(m.b + r * 0x10, rows[r].data(), 12);
    std::memcpy(m.b + 0x30, packed.data(), POS_LEN);
    return m;
}

struct Setter {
    uint64_t vtable;
    uintptr_t slot_at, function;
    const char* known;
    uintptr_t expected;
};

std::pair<std::optional<Setter>, std::string> matrix_setter(const Image& image, uintptr_t entity) {
    const auto expected = image.at(ENTITY_SET_MATRIX, 1);
    if (!expected) return {std::nullopt, "0x145270110 lies outside the image; nothing called"};
    const auto physical = image.at(PHYSICAL_SET_MATRIX, 1);
    if (!physical) return {std::nullopt, "0x1401a5f20 lies outside the image; nothing called"};
    const auto vtable = read_u64(entity);
    if (!vtable) return {std::nullopt, "refused: the entity " + hex(entity) + "'s vtable cannot be read; nothing called"};
    if (!(*vtable >= image.base && *vtable - image.base < image.size))
        return {std::nullopt, "refused: the entity's vtable " + hex(*vtable) + " lies outside the title's image; nothing called"};
    const uintptr_t slot_at = uintptr_t(*vtable) + SET_MATRIX_SLOT;
    const auto function = read_u64(slot_at);
    if (!function) return {std::nullopt, "refused: the vtable slot at " + hex(slot_at) + " cannot be read; nothing called"};
    const char* known = nullptr;
    const auto ped = image.at(PED_SET_MATRIX, 1);
    if (*function == *expected) known = "Entity_SetMatrix 0x145270110";
    else if (*function == *physical) known = "the physical override 0x1401a5f20";
    else if (ped && *function == *ped) known = "the ped override 0x14506e300";
    else
        return {std::nullopt, "refused: the vtable slot +0x170 (vtable " + hex(*vtable) + ") holds " + hex(*function) +
                                  ", none of the known setters; nothing called"};
    return {Setter{*vtable, slot_at, uintptr_t(*function), known, *expected}, {}};
}

uint64_t flag(int bit) { return uint64_t(FLAGS >> bit & 1); }

// The clock set to `hour`:`minute`:00 and frozen (its interval 0), on the
// main thread. Ok and error both a line.
std::string clock(int32_t hour, int32_t minute) {
    auto [image, why] = title_image();
    if (!image) return why;
    const auto at = image->at(CLOCK_GLOBAL, 12);
    if (!at) return "the clock lies outside the image";
    const auto interval_at = image->at(CLOCK_INTERVAL, 4);
    if (!interval_at) return "the clock's interval lies outside the image";
    uint8_t hms[12] = {};
    std::memcpy(hms, &hour, 4);
    std::memcpy(hms + 4, &minute, 4);
    using Out = std::pair<std::optional<std::array<uint8_t, 4>>, std::string>;
    const uintptr_t a = *at, ia = *interval_at;
    auto [ran_job, err] = run_on_main<Out>("clock", CALL_WAIT, [a, ia, hms]() -> Out {
        const auto old = read_array<4>(ia);
        if (!(writable_len(a, 12) && write_bytes(a, hms, 12))) return {std::nullopt, "the clock at " + hex(a) + " cannot be written"};
        const uint8_t zero[4] = {};
        if (!(writable_len(ia, 4) && write_bytes(ia, zero, 4))) return {std::nullopt, "the interval at " + hex(ia) + " cannot be written"};
        return {old, {}};
    });
    if (!ran_job) return err;
    if (!ran_job->value.second.empty()) return ran_job->value.second;
    const auto old = ran_job->value.first;
    const auto show = [](const std::optional<std::array<uint8_t, 12>>& b) -> std::string {
        if (!b) return "unreadable";
        int32_t w[3];
        std::memcpy(w, b->data(), 12);
        char t[48];
        std::snprintf(t, sizeof t, "%02d:%02d:%02d", w[0], w[1], w[2]);
        return t;
    };
    const auto now = read_array<12>(a);
    std::this_thread::sleep_for(1s);
    const auto later = read_array<12>(a);
    std::string interval = "unreadable";
    if (old) {
        uint32_t v;
        std::memcpy(&v, old->data(), 4);
        interval = hex_padded(v, 8);
    }
    return "clock: set and frozen; " + show(now) + " at once, " + show(later) + " 1 s after (it " +
           (now && now == later ? "did not move" : "moved or could not be read") + "); interval was " + interval + " (frame " +
           std::to_string(ran_job->frame) + ", " + fixed(ran_job->waited_ms, 0) + " ms after asking)";
}

// The player put at `target` facing `heading` through the title's setter on
// its main thread (notify, physics, warp); the result read 2 s after. True
// and the line when kept.
std::pair<bool, std::string> warp(const V3& target, float heading) {
    if (auto r = ready()) return {false, *r};
    auto [before, why] = look();
    if (!before) return {false, why};
    auto [checked, cwhy] = before->checked();
    if (!checked) return {false, cwhy};
    const auto [entity, t] = *checked;
    const V3 from = world(t.local, t.cell);
    if (!in_world(target)) return {false, xyz(target) + " is not a position in the world; nothing called"};
    const auto packed = pack(target);
    if (!packed) return {false, "a cell does not fit 16 bits; nothing called"};
    auto [setter, swhy] = matrix_setter(before->image, entity);
    if (!setter) return {false, swhy};
    const uintptr_t global = before->global;
    const uint64_t pointer = entity;
    const Setter st = *setter;
    const auto pk = *packed;
    auto [ran_job, err] = run_on_main<std::string>("warp", CALL_WAIT, [=]() -> std::string {
        if (read_u64(global) != pointer) return "the player global points elsewhere now";
        if (read_u64(entity) != st.vtable || read_u64(st.slot_at) != uint64_t(st.function))
            return "the entity's vtable or its setter slot changed";
        const auto raw = read_array<ENTITY_LEN>(entity + BASIS_AT);
        if (!raw) return "the entity's bytes +0x40..+0x80 cannot be read";
        if (!basis_plausible(decode(*raw))) return "the vectors are no longer a plausible basis";
        const Matrix m = matrix(*raw, heading, pk);
        call5(st.expected, {pointer, uint64_t(uintptr_t(&m)), flag(0), flag(1), flag(2)});
        return {};
    });
    if (!ran_job) return {false, err};
    if (!ran_job->value.empty()) return {false, "on the main thread, before the call: " + ran_job->value + "; nothing called"};
    std::this_thread::sleep_for(2000ms);
    std::optional<V3> after;
    if (auto [l, _] = look(); l && l->entity == pointer)
        if (const auto tr = l->transform()) after = world(tr->local, tr->cell);
    const char* word = !after ? "unknown" : across(*after, target) <= KEPT ? "kept" : across(*after, from) <= KEPT ? "snapped" : "elsewhere";
    const std::string line = std::string("warp: ") + word + " 2 s after; " + xyz(from) + " -> " + xyz(target) + ", now " +
                             opt_xyz(after) + "; " + st.known + " at " + hex(st.expected) + " called on the main thread (frame " +
                             std::to_string(ran_job->frame) + ", " + fixed(ran_job->waited_ms, 0) + " ms after asking)";
    return {std::string_view(word) == "kept", line};
}

// ---- the fly ----

std::string iso_utc(double unix) {
    const int64_t ms = int64_t(std::llround(unix * 1000.0));
    const auto div_euclid = [](int64_t a, int64_t b) { int64_t q = a / b; if (a % b < 0) q -= 1; return q; };
    const int64_t days = div_euclid(ms, 86'400'000), rest = ms - days * 86'400'000;
    const int64_t z = days + 719'468;
    const int64_t era = div_euclid(z, 146'097);
    const int64_t doe = z - era * 146'097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36'524 - doe / 146'096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    const int64_t d = doy - (153 * mp + 2) / 5 + 1;
    const int64_t m = mp < 10 ? mp + 3 : mp - 9;
    const int64_t y = yoe + era * 400 + (m <= 2 ? 1 : 0);
    char b[48];
    std::snprintf(b, sizeof b, "%04lld-%02lld-%02lldT%02lld:%02lld:%02lld.%03lldZ", (long long)y, (long long)m, (long long)d,
                  (long long)(rest / 3'600'000), (long long)(rest / 60'000 % 60), (long long)(rest / 1000 % 60),
                  (long long)(rest % 1000));
    return b;
}

// A polyline, with the distance along it at each point.
struct Route {
    std::vector<V3> points;
    std::vector<double> along;
    double length = 0;

    static std::optional<Route> make(const V3* pts, size_t n, bool closed) {
        Route r;
        r.points.assign(pts, pts + n);
        if (closed && r.points.size() >= 2 && r.points.front() != r.points.back()) r.points.push_back(r.points[0]);
        if (r.points.size() < 2) return std::nullopt;
        r.along.push_back(0.0);
        for (size_t i = 1; i < r.points.size(); ++i) {
            double s = 0;
            for (int k = 0; k < 3; ++k) s += std::pow(double(r.points[i][k]) - double(r.points[i - 1][k]), 2);
            r.along.push_back(r.along.back() + std::sqrt(s));
        }
        r.length = r.along.back();
        if (!(r.length > 0.0)) return std::nullopt;
        return r;
    }

    float heading(size_t i) const {
        const auto of = [&](size_t j) -> std::optional<float> {
            if (j + 1 >= points.size()) return std::nullopt;
            const float dx = points[j + 1][0] - points[j][0], dy = points[j + 1][1] - points[j][1];
            if (std::hypot(dx, dy) > 0.01f) return std::atan2(-dx, dy) * kDeg;
            return std::nullopt;
        };
        for (size_t j = i; j < points.size(); ++j)
            if (const auto h = of(j)) return *h;
        for (size_t j = i; j-- > 0;)
            if (const auto h = of(j)) return *h;
        return 0.0f;
    }

    // The point `d` m along and its segment's heading in degrees.
    std::pair<V3, float> at(double d) const {
        d = std::clamp(d, 0.0, length);
        const size_t last = points.size() - 2;
        const size_t pp = size_t(std::upper_bound(along.begin(), along.end(), d) - along.begin());
        size_t i = std::min(pp == 0 ? 0 : pp - 1, last);
        while (i < last && along[i + 1] <= along[i]) ++i;
        const V3 a = points[i], b = points[i + 1];
        const double len = along[i + 1] - along[i];
        const double t = len > 0.0 ? std::clamp((d - along[i]) / len, 0.0, 1.0) : 1.0;
        V3 p;
        for (int k = 0; k < 3; ++k) p[k] = float(double(a[k]) + (double(b[k]) - double(a[k])) * t);
        return {p, heading(i)};
    }
};

struct FlyPlan {
    float speed;
    std::optional<float> step;
    float up;
    uint32_t laps;
    bool guard;
};

struct Event {
    std::string line;
    std::optional<uint32_t> lap;
    const char* end;
    double unix;
};

void fetch_max(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (was < v && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
}

// What the fly's per-frame routine (main thread) and its reporter share.
struct FlyShared {
    std::string plan, started;
    double length = 0;
    uint32_t laps = 0;
    std::atomic<bool> stop{false};
    std::atomic<uint8_t> state{FLY_RUNNING};
    std::atomic<uint64_t> frames{0};
    std::atomic<double> travelled{0.0};
    std::atomic<uint32_t> lap{0};
    std::atomic<float> at[3] = {0.0f, 0.0f, 0.0f};
    std::atomic<float> drift{0.0f}, drift_most{0.0f};
    std::atomic<uint64_t> gap_most_us{0};
    std::atomic<uint32_t> deaths{0};
    std::mutex events_lock;
    std::vector<Event> events;

    void event(std::string line, std::optional<uint32_t> l, double unix) {
        std::lock_guard g(events_lock);
        events.push_back({std::move(line), l, nullptr, unix});
    }

    void end(uint8_t st, std::string line) {
        std::lock_guard g(events_lock);
        if (state.load(std::memory_order_acquire) != FLY_RUNNING) return;
        const char* word = st == FLY_FINISHED ? "finished" : st == FLY_STOPPED ? "stopped" : "failed";
        events.push_back({std::move(line), std::nullopt, word, unix_now()});
        state.store(st, std::memory_order_release);
    }

    void death(const std::string& what) {
        const uint32_t n = deaths.fetch_add(1, std::memory_order_relaxed) + 1;
        if (n > 20) return;  // counted; the first 20 are told
        const double unix = unix_now();
        event("DEATH/RESPAWN " + std::to_string(n) + " seen: " + what + "; lap " + std::to_string(lap.load()) + ", " +
                  fixed(travelled.load(), 1) + " m along, unix=" + fixed(unix, 3) + " utc=" + iso_utc(unix),
              std::nullopt, unix);
    }

    std::string deaths_line() const {
        const uint32_t n = deaths.load(std::memory_order_relaxed);
        return "deaths/respawns seen " + std::to_string(n) + " (must be 0; " +
               (n == 0 ? "clean" : "POLLUTED: this flight's timing is not valid") + "): a game move over " + f32s(DEATH_DRIFT) +
               " m between two sets of ours, or the player off the warp at the fly's start";
    }

    V3 where() const { return {at[0].load(), at[1].load(), at[2].load()}; }

    std::string report(std::optional<std::array<float, 3>> focus) {
        const uint8_t st = state.load(std::memory_order_acquire);
        const char* s = st == FLY_RUNNING ? "running" : st == FLY_FINISHED ? "finished" : st == FLY_STOPPED ? "stopped" : "failed";
        const double tr = travelled.load(), total = length * laps;
        std::string body = std::string("fly: ") + s + ", lap " + std::to_string(lap.load()) + " of " + std::to_string(laps) + ", " +
                           fixed(tr, 1) + " of " + fixed(total, 1) + " m (" + fixed(total > 0.0 ? tr / total * 100.0 : 0.0, 1) +
                           " %), " + std::to_string(frames.load()) + " frames, at " + xyz(where()) + "\n";
        body += "plan " + plan + "\n";
        body += "drift last " + fixed(drift.load(), 2) + " m, most " + fixed(drift_most.load(), 2) +
                " m (how far the game moved the player between two sets of ours)\n";
        body += deaths_line() + "\n";
        if (focus)
            body += "focus from the player across the ground: last " + fixed((*focus)[0], 1) + " m, mean " + fixed((*focus)[1], 1) +
                    " m, most " + fixed((*focus)[2], 1) + " m\n";
        else
            body += "focus not measured\n";
        body += "longest time between two frame boundaries " + fixed(double(gap_most_us.load()) / 1000.0, 1) + " ms\n";
        std::lock_guard g(events_lock);
        for (const Event& e : events) body += "event " + e.line + "\n";
        return body;
    }
};

std::string first_line(const std::string& s) { return s.substr(0, s.find('\n')); }

// Writes `body` to `name` in `folder` through a temporary name.
void write_text(const fs::path& folder, const char* name, const std::string& body) {
    const fs::path path = folder / name, temp = folder / (std::string(name) + ".tmp");
    std::string e;
    if (!write_file(temp, body, &e)) {
        log(Level::Debug, kTarget, "drive bench: a progress file cannot be written: " + e + " file=" + utf8(path.native()));
        return;
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
        log(Level::Debug, kTarget,
            "drive bench: a progress file cannot be written: " + os_error_text(GetLastError()) + " file=" + utf8(path.native()));
}

// The reporter: tells the log each lap's start and the end, tp-log.txt the lap
// lines, and writes fly-progress.txt every second and fly-end.txt.
void fly_report(std::optional<fs::path> folder, std::optional<fs::path> tplog, std::shared_ptr<FlyShared> s, uintptr_t focus_at) {
    vicious::hle::thread_name("vicious-drive-report", 20);
    const TpLog tp{tplog};
    size_t told = 0;
    std::optional<Clock::time_point> written;
    uint32_t last_lap = 0;
    float focus_last = 0, focus_most = 0;
    double focus_sum = 0;
    uint64_t focus_n = 0;
    while (true) {
        std::this_thread::sleep_for(100ms);
        const bool ended = s->state.load(std::memory_order_acquire) != FLY_RUNNING;
        std::vector<Event> fresh;
        {
            std::lock_guard g(s->events_lock);
            fresh.assign(s->events.begin() + ptrdiff_t(told), s->events.end());
        }
        told += fresh.size();
        for (const Event& e : fresh) {
            log(Level::Info, kTarget, "posfind fly: " + e.line);
            if (e.lap) {
                if (*e.lap > 1) tp.say("lap " + std::to_string(*e.lap - 1) + " end unix=" + fixed(e.unix, 3) + " utc=" + iso_utc(e.unix));
                tp.say("lap " + std::to_string(*e.lap) + " start unix=" + fixed(e.unix, 3) + " utc=" + iso_utc(e.unix));
                last_lap = *e.lap;
            } else if (e.end) {
                tp.say("lap " + std::to_string(last_lap) + " end unix=" + fixed(e.unix, 3) + " utc=" + iso_utc(e.unix) + " (" + e.end + ")");
                tp.say("fly: " + e.line);
            } else {
                tp.say("fly: " + e.line);
            }
        }
        if (s->frames.load() > 0)
            if (const auto f = focus_now(focus_at)) {
                const float lag = across(world(f->first, f->second), s->where());
                if (std::isfinite(lag)) {
                    focus_last = lag;
                    focus_sum += lag;
                    focus_n += 1;
                    focus_most = std::max(focus_most, lag);
                }
            }
        std::optional<std::array<float, 3>> focus;
        if (focus_n > 0) focus = std::array<float, 3>{focus_last, float(focus_sum / double(focus_n)), focus_most};
        if (ended || !written || Clock::now() - *written >= 1s) {
            const std::string body = s->report(focus);
            if (folder) write_text(*folder, "fly-progress.txt", body);
            written = Clock::now();
            if (ended) {
                log(Level::Info, kTarget, "posfind fly: " + first_line(body));
                if (folder) write_text(*folder, "fly-end.txt", body + "done\n");
                return;
            }
        }
    }
}

// Checks as the warp does, then installs the routine that sets the player on
// the route every frame on the main thread; a reporter thread logs.
std::pair<std::shared_ptr<FlyShared>, std::string> fly_start(const Route& route_in, const FlyPlan& plan, const V3& warped_to,
                                                             std::optional<fs::path> folder, std::optional<fs::path> tplog,
                                                             std::thread* reporter) {
    if (auto r = ready()) return {nullptr, *r};
    auto [before, why] = look();
    if (!before) return {nullptr, why};
    auto [checked, cwhy] = before->checked();
    if (!checked) return {nullptr, cwhy};
    const auto [entity, t] = *checked;
    auto [setter, swhy] = matrix_setter(before->image, entity);
    if (!setter) return {nullptr, swhy};
    const Setter st = *setter;
    const uintptr_t global = before->global;
    const uint64_t pointer = entity;
    const uintptr_t raw_at = entity + BASIS_AT;
    const std::string pace = plan.step ? f32s(*plan.step) + " m per frame (fixed step)" : f32s(plan.speed) + " m/s of real time";
    const double total = route_in.length * plan.laps;
    std::string pts;
    for (size_t i = 0; i < 6; ++i) pts += (i ? " ; " : "") + xyz(ROUTE[i]);
    auto s = std::make_shared<FlyShared>();
    s->plan = pace + ", " + f32s(plan.up) + " m up, " + std::to_string(plan.laps) + " lap(s) of " + fixed(route_in.length, 1) +
              " m (closed), flags 111, 6 waypoints: " + pts;
    s->started = "fly: started from " + xyz(world(t.local, t.cell)) + ", " + fixed(total, 1) + " m in all; entity " + hex(entity) +
                 ", setter " + st.known + " (" + hex(st.expected) + ")";
    s->length = route_in.length;
    s->laps = plan.laps;
    const V3 from = world(t.local, t.cell);
    const float off = across(from, warped_to);
    if (off > DEATH_DRIFT)
        s->death("before the fly: the player is at " + xyz(from) + ", " + fixed(off, 1) + " m from where the warp put it (" +
                 xyz(warped_to) + "), so the game moved it during the settle");
    if (plan.guard && s->deaths.load() > 0) {
        std::string last;
        {
            std::lock_guard g(s->events_lock);
            if (!s->events.empty()) last = s->events.back().line;
        }
        return {nullptr, last + "; VICIOUS_DRIVE_GOD=1 does not start a fly after a death"};
    }
    struct Mut {
        std::optional<Clock::time_point> first, last;
        uint32_t lap_now = 0;
        std::optional<V3> set_last;
    };
    auto mut = std::make_shared<Mut>();
    const Route route = route_in;
    const FlyPlan p = plan;
    auto routine = [=](uint64_t frame) -> bool {
        if (s->stop.load(std::memory_order_acquire)) {
            s->end(FLY_STOPPED, "stopped unix=" + fixed(unix_now(), 3) + " frame " + std::to_string(frame));
            return false;
        }
        const auto now = Clock::now();
        const uint64_t ticks = s->frames.fetch_add(1) + 1;
        if (!mut->first) mut->first = now;
        if (mut->last)
            fetch_max(s->gap_most_us, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(now - *mut->last).count()));
        mut->last = now;
        double d = p.step ? double(*p.step) * double(ticks - 1)
                          : double(p.speed) * std::chrono::duration<double>(now - *mut->first).count();
        const bool done = d >= total;
        d = std::min(d, total);
        const uint32_t lap = done ? p.laps : std::min(uint32_t(std::floor(d / route.length)) + 1, p.laps);
        const double along = done ? route.length : d - double(lap - 1) * route.length;
        if (lap != mut->lap_now) {
            mut->lap_now = lap;
            s->lap.store(lap);
            const double unix = unix_now();
            s->event("lap " + std::to_string(lap) + " of " + std::to_string(p.laps) + " started unix=" + fixed(unix, 3) + " frame " +
                         std::to_string(frame),
                     lap, unix);
        }
        s->travelled.store(d);
        if (read_u64(global) != pointer) {
            s->end(FLY_FAILED, "failed: the player global points elsewhere now (a death, a load, a cut scene?) unix=" + fixed(unix_now(), 3));
            return false;
        }
        if (ticks % FLY_RECHECK_EVERY == 1 && (read_u64(entity) != st.vtable || read_u64(st.slot_at) != uint64_t(st.function))) {
            s->end(FLY_FAILED, "failed: the entity's vtable or its setter slot changed unix=" + fixed(unix_now(), 3));
            return false;
        }
        const auto raw = read_array<ENTITY_LEN>(raw_at);
        if (!raw) {
            s->end(FLY_FAILED, "failed: the entity's bytes +0x40..+0x80 cannot be read unix=" + fixed(unix_now(), 3));
            return false;
        }
        if (mut->set_last) {
            const Transform nt = decode(*raw);
            const V3 w = world(nt.local, nt.cell);
            const float moved = distance(w, *mut->set_last);
            s->drift.store(moved);
            if (moved > s->drift_most.load()) s->drift_most.store(moved);
            if (moved > DEATH_DRIFT) {
                s->death("the game moved the player " + fixed(moved, 1) + " m between two sets of ours (now at " + xyz(w) + ", frame " +
                         std::to_string(frame) + ")");
                if (p.guard) {
                    s->end(FLY_FAILED, "failed: a death or respawn was seen (VICIOUS_DRIVE_GOD=1 ends a polluted fly at once) unix=" +
                                           fixed(unix_now(), 3) + " frame " + std::to_string(frame));
                    return false;
                }
            }
        }
        auto [pt, heading] = route.at(along);
        pt[2] += p.up;
        const auto packed = pack(pt);
        if (!packed) {
            s->end(FLY_FAILED, "failed: " + xyz(pt) + " does not pack (a cell outside 16 bits) unix=" + fixed(unix_now(), 3));
            return false;
        }
        const Matrix m = matrix(*raw, heading, *packed);
        call5(st.expected, {pointer, uint64_t(uintptr_t(&m)), flag(0), flag(1), flag(2)});
        for (int k = 0; k < 3; ++k) s->at[k].store(pt[k]);
        mut->set_last = pt;
        if (done) {
            s->end(FLY_FINISHED, "finished: " + std::to_string(p.laps) + " lap(s), " + fixed(total, 1) + " m in " +
                                     std::to_string(ticks) + " frames unix=" + fixed(unix_now(), 3) + " frame " + std::to_string(frame));
            return false;
        }
        return true;
    };
    if (auto r = run_per_frame("fly", routine)) return {nullptr, *r};
    try {
        *reporter = std::thread(fly_report, folder, tplog, s, before->focus_at);
    } catch (const std::exception& e) {
        end_per_frame();
        return {nullptr, std::string("the reporter thread cannot start: ") + e.what()};
    }
    return {s, {}};
}

// Asks the routine to end at the next boundary; drops it if no boundary
// comes within 1 s.
void fly_stop(FlyShared& f) {
    f.stop.store(true, std::memory_order_release);
    const auto until = Clock::now() + 1s;
    while (f.state.load(std::memory_order_acquire) == FLY_RUNNING && Clock::now() < until) std::this_thread::sleep_for(20ms);
    if (f.state.load(std::memory_order_acquire) == FLY_RUNNING) {
        end_per_frame();
        f.end(FLY_STOPPED, "stopped with no frame boundary within 1 s unix=" + fixed(unix_now(), 3));
    }
}

// Menus: Enter every 4 s until 500 draws a frame or more over 5 s. Empty, or
// the stop.
std::string wait_world(const Plan& plan, const TpLog& tp) {
    const auto started = Clock::now();
    std::deque<std::tuple<Clock::time_point, uint64_t, uint64_t>> window;
    std::optional<Clock::time_point> last_enter;
    while (true) {
        std::this_thread::sleep_for(1s);
        const auto now = Clock::now();
        window.emplace_back(now, vicious_gpu_draw_drawn(), guards::frames_begun());
        while (window.size() > 2 && now - std::get<0>(window[1]) >= 5s) window.pop_front();
        const auto [t0, d0, f0] = window.front();
        const auto [t1, d1, f1] = window.back();
        if (now - t0 >= 4500ms && f1 > f0) {
            const double per_frame = double(d1 - d0) / double(f1 - f0);
            if (per_frame >= 500.0) {
                tp.say("the world is reached: " + fixed(per_frame, 0) + " draws a frame over " +
                       fixed(std::chrono::duration<double>(now - t0).count(), 1) + " s, " +
                       fixed(std::chrono::duration<double>(now - started).count(), 0) + " s after the start");
                return {};
            }
        }
        if (now - started >= std::chrono::seconds(plan.boot_s))
            return "STOP: the world was not reached in " + std::to_string(plan.boot_s) + " s";
        if (!last_enter || Clock::now() - *last_enter >= 4s) {
            press(Key::Enter, 200ms);
            last_enter = Clock::now();
        }
    }
}

// The whole sequence; the done line or the stop.
std::string drive(const Plan& plan, const TpLog& tp) {
    tp.say("waiting for the world (Enter every 4 s until 500 draws a frame over 5 s)");
    if (auto stop = wait_world(plan, tp); !stop.empty()) return stop;
    const auto route = Route::make(ROUTE, 6, true);
    if (!route) return "STOP: the route has no length";
    std::string pts;
    for (size_t i = 0; i < 6; ++i) pts += (i ? " " : "") + xyz(ROUTE[i]);
    const std::string pace = plan.step ? "step=" + f32s(*plan.step) : "speed=" + f32s(plan.speed);
    const std::string fly_args = pts + " " + pace + " up=" + f32s(plan.up) + " laps=" + std::to_string(plan.laps) + " loop";
    const float h0 = std::atan2(-(ROUTE[1][0] - ROUTE[0][0]), ROUTE[1][1] - ROUTE[0][1]) * kDeg;
    tp.say("hook started (drive bench)");
    tp.say("route: 6 points, " + fixed(route->length, 1) + " m a lap, " + std::to_string(plan.laps) + " laps, " + pace + ", up " +
           f32s(plan.up) + " m");
    std::this_thread::sleep_for(8s);
    if (auto r = ready()) return "STOP: frame boundary not installed (" + *r + ")";
    auto [line, n] = calls_status();
    tp.say("calls -> " + line);
    if (n == 0) {
        std::this_thread::sleep_for(3s);
        std::tie(line, n) = calls_status();
        tp.say("calls -> " + line);
        if (n == 0) return "STOP: boundary does not run in gameplay";
    }
    press(Key::W, 3s);
    std::this_thread::sleep_for(5s);
    auto [seen, why] = look();
    if (!seen) return "STOP: player structure not readable: " + why;
    tp.say("player -> " + seen->summary());
    if (auto [c, cwhy] = seen->checked(); !c) return "STOP: player structure not plausible: " + cwhy;
    tp.say("clock 12 0 freeze -> " + clock(12, 0));
    const V3 start{ROUTE[0][0], ROUTE[0][1], ROUTE[0][2] + WARP_UP};
    const auto [kept, wline] = warp(start, h0);
    tp.say("warp " + xyz(start) + " 111 h=" + fixed(h0, 1) + " -> " + (kept ? "" : "ERROR ") + wline);
    if (!kept) return "STOP: warp to the start failed";
    tp.say("settling at the start for " + std::to_string(plan.settle_s) + " s");
    for (uint64_t i = 1; i <= std::max<uint64_t>(plan.settle_s / 5, 1); ++i) {
        std::this_thread::sleep_for(5s);
        press(i % 2 == 1 ? Key::W : Key::S, 120ms);
    }
    std::thread reporter;
    auto [shared, fwhy] = fly_start(*route, FlyPlan{plan.speed, plan.step, plan.up, plan.laps, plan.god}, start, plan.dir, tp.dir, &reporter);
    if (!shared) {
        tp.say("fly " + fly_args + " -> ERROR " + fwhy);
        return "STOP: fly refused";
    }
    tp.say("fly " + fly_args + " -> " + shared->started);
    const double per_lap = plan.step ? route->length / double(*plan.step) / 30.0 : route->length / double(plan.speed);
    const double allow = std::max(per_lap * plan.laps * 1.5 + 300.0, 900.0);
    auto deadline = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(allow));
    tp.say("fly allowed " + fixed(allow, 0) + " s (per lap " + fixed(per_lap, 1) + " s, laps " + std::to_string(plan.laps) + ")");
    auto last_tap = Clock::now(), last_note = Clock::now();
    uint32_t stops = 0, tap = 0;
    while (shared->state.load(std::memory_order_acquire) == FLY_RUNNING) {
        std::this_thread::sleep_for(250ms);
        if (Clock::now() - last_note >= 30s) {
            const std::string r = shared->report(std::nullopt);
            std::string drift;
            for (size_t a = 0; a < r.size();) {
                const size_t b = r.find('\n', a);
                const std::string l = r.substr(a, b == std::string::npos ? std::string::npos : b - a);
                if (l.rfind("drift", 0) == 0) {
                    drift = l;
                    break;
                }
                if (b == std::string::npos) break;
                a = b + 1;
            }
            tp.say("fly progress: " + first_line(r) + " | " + drift + " | " + shared->deaths_line());
            last_note = Clock::now();
        }
        if (plan.taps && Clock::now() - last_tap >= 5s) {
            ++tap;
            press(tap % 2 == 1 ? Key::W : Key::S, 120ms);
            last_tap = Clock::now();
        }
        if (Clock::now() > deadline) {
            if (stops >= 2) {
                tp.say("STOP: the fly does not end");
                break;
            }
            tp.say("fly took too long: stopping it");
            ++stops;
            fly_stop(*shared);
            deadline = Clock::now() + 30s;
        }
    }
    if (shared->state.load(std::memory_order_acquire) == FLY_RUNNING) fly_stop(*shared);
    if (reporter.joinable()) reporter.join();
    tp.say("fly ended: " + first_line(shared->report(std::nullopt)));
    tp.say("fly " + shared->deaths_line());
    if (auto [l, lwhy] = look(); l) tp.say("player -> " + l->summary());
    else tp.say("player -> ERROR " + lwhy);
    return "drive benchmark done";
}

}  // namespace

// With VICIOUS_DRIVE_BENCH=1: installs the frame boundary and starts the
// driver thread; else does nothing. `base` is the mapped title image and no
// title thread runs yet.
void install(uintptr_t base) {
    if (!on()) return;
    calls_install(base);
    const Plan plan = make_plan();
    log(Level::Info, kTarget,
        "drive bench (VICIOUS_DRIVE_BENCH=1): laps " + std::to_string(plan.laps) + ", " +
            (plan.step ? f32s(*plan.step) + " m a frame" : f32s(plan.speed) + " m/s") + ", up " + f32s(plan.up) + " m, settle " +
            std::to_string(plan.settle_s) + " s, taps during the fly " + (plan.taps ? "on" : "off") + ", boot limit " +
            std::to_string(plan.boot_s) + " s, folder " + path_text(plan.dir) + ", exit file " + path_text(plan.exit_file));
    if (plan.god)
        log(Level::Info, kTarget,
            "drive bench: VICIOUS_DRIVE_GOD=1: death guard on: a death or respawn seen (a game move over 50 m, or the player off the warp at the fly's start) refuses or ends the fly at once, so a polluted flight ends in seconds; the player's damage itself is NOT yet blocked (health and proof fields not located in this exe)");
    if (!plan.exit_file)
        log(Level::Warn, kTarget, "drive bench: VICIOUS_EXIT_WHEN is not set: the program will not end itself after the route");
    std::thread([plan] {
        vicious::hle::thread_name("drive bench", 11);
        const TpLog tp{plan.dir};
        std::string why;
        try {
            why = drive(plan, tp);
        } catch (...) {
            why = "STOP: the driver panicked (ours)";
        }
        tp.say(why);
        tp.say("hook finished");
        request_exit(plan, why);
    }).detach();
}

// The input poll's hook: the driver's presses on top of the pad the title
// gets (`a` the pad's A bit), whatever window has the focus. Off: one load.
void pad_hold(uint32_t& buttons, float& left_y, uint32_t a) {
    if (!holding.load(std::memory_order_relaxed)) return;
    const auto now = Clock::now();
    std::lock_guard g(held_lock);
    std::erase_if(held, [&](const auto& h) { return !(now < std::get<1>(h)); });
    if (held.empty()) {
        holding.store(false, std::memory_order_release);
        return;
    }
    bool enter = false;
    float y = 0.0f;
    for (const auto& [from, until, key] : held) {
        if (from > now) continue;
        if (key == Key::Enter) enter = true;
        else if (key == Key::W) y += 1.0f;
        else y -= 1.0f;
    }
    if (enter) buttons |= a;
    if (y != 0.0f) left_y = std::clamp(y, -1.0f, 1.0f);
}

}  // namespace vicious::hle::bench

extern "C" void vicious_hle_bench_install(uintptr_t base) { vicious::hle::bench::install(base); }
extern "C" void vicious_hle_bench_pad_hold(uint32_t* buttons, float* left_y, uint32_t a) {
    vicious::hle::bench::pad_hold(*buttons, *left_y, a);
}
