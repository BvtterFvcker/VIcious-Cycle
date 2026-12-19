// `VICIOUS_BUS_ACCOUNT=report`: bytes over the bus counted by path, a line
// every 5 s and at exit, and columns at the end of frames.csv. Counts only.

#include "gpu/memory/shared.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::busacct";
constexpr const char* HEADER =
    ",bus_a_upload_mb,bus_a_heap_mb,bus_a_tex_mb,bus_b_mapped_mb,bus_c_small_pc_mb,bus_d_back_mb,bus_e_card_mb,bus_sum_mb";

enum : size_t {
    A_HEAP = 0, A_OBJECT, A_TAKEN, A_PIECES, A_TEXTURE, A_SENT_UP, A_OTHER,
    B_MAPPED, B_SCRATCH,
    C_GEOMETRY, C_CONSTANTS, C_SHADER, C_ANY, C_WINDOWS, C_CARD_COPIES,
    D_FETCHED, D_READBACK, D_MAPPED_READ,
    E_CARD, PC_REFRESH, N
};
constexpr size_t COLUMNS = 8;
constexpr size_t SLOTS = size_t(1) << 15;

std::atomic<uint64_t> g_now[N], g_window[N], g_run[N], g_frames[2];
std::atomic<uint32_t> g_last[COLUMNS];
std::atomic<uint64_t> g_seen[SLOTS];

bool on() {
    static const bool v = [] {
        std::string e = env("VICIOUS_BUS_ACCOUNT");
        while (!e.empty() && isspace(uint8_t(e.back()))) e.pop_back();
        while (!e.empty() && isspace(uint8_t(e.front()))) e.erase(e.begin());
        bool yes = e == "report" || e == "1";
        if (yes)
            logf(Level::Info, TARGET,
                 "VICIOUS_BUS_ACCOUNT=report: bytes over the bus counted by path (report only; a line every 5 s, one at "
                 "exit, and columns {} at the end of frames.csv)",
                 HEADER + 1);
        return yes;
    }();
    return v;
}

void add(size_t at, uint64_t bytes) { g_now[at].fetch_add(bytes, std::memory_order_relaxed); }

bool first_this_frame(uint64_t copy, size_t cls, uint64_t frame) {
    uint64_t key = copy * 4 + cls;
    size_t slot = size_t((key * 0x9E3779B97F4A7C15ull) >> 49) & (SLOTS - 1);
    uint64_t want = ((frame + 1) << 24) | (key & 0xFFFFFF);
    return g_seen[slot].load(std::memory_order_relaxed) != want &&
           g_seen[slot].exchange(want, std::memory_order_relaxed) != want;
}

std::array<double, COLUMNS> paths(const uint64_t* v, double frames) {
    auto mb = [&](uint64_t x) { return double(x) / 1e6 / std::max(frames, 1.0); };
    double a = mb(v[A_HEAP] + v[A_OBJECT] + v[A_TAKEN] + v[A_PIECES] + v[A_TEXTURE] + v[A_SENT_UP] + v[A_OTHER]);
    double b = mb(v[B_MAPPED] + v[B_SCRATCH]);
    double c = mb(v[C_ANY]);
    double d = mb(v[D_FETCHED] + v[D_READBACK] + v[D_MAPPED_READ]);
    double sum = a + b + c + mb(v[C_WINDOWS] + v[C_CARD_COPIES]) + d;
    return {a, mb(v[A_HEAP]), mb(v[A_TEXTURE]), b, c, d, mb(v[E_CARD]), sum};
}

void line(const char* what, const uint64_t* v, double frames) {
    auto mb = [&](size_t i) { return double(v[i]) / 1e6 / std::max(frames, 1.0); };
    auto p = paths(v, frames);
    logf(Level::Info, TARGET,
         "bus account (VICIOUS_BUS_ACCOUNT) {}, MB a frame over {:.0f} frames: crossing in all {:.1f}; (a) uploads "
         "{:.1f} = copy queue: fed graphics heap {:.2f}, buffer objects {:.2f}, taken buffers {:.2f}, pieces {:.2f}; "
         "textures and mips {:.2f}; big copies' card sides sent up {:.2f}; other uploads {:.2f}; (b) CPU writes into "
         "mapped card memory {:.1f} = mapped windows' refreshes {:.2f}, lists' scratch {:.2f}; (c) small copies in the "
         "PC's memory bound this frame, once a copy {:.2f} = by class vertex/index {:.2f}, constants {:.2f}, shader "
         "views {:.2f}; windows in the PC's memory bound {:.2f}; the card's copies out of PC-memory copies {:.2f}; (d) "
         "card to PC {:.2f} = pieces fetched {:.2f}, read-back objects {:.2f}, CPU reads of mapped card memory {:.3f}; "
         "(e) copies on the card, not on the bus {:.1f}; refreshes into PC-memory copies and PC sides, not on the bus at "
         "the write {:.1f}",
         what, frames, p[7], p[0], mb(A_HEAP), mb(A_OBJECT), mb(A_TAKEN), mb(A_PIECES), mb(A_TEXTURE), mb(A_SENT_UP),
         mb(A_OTHER), p[3], mb(B_MAPPED), mb(B_SCRATCH), p[4], mb(C_GEOMETRY), mb(C_CONSTANTS), mb(C_SHADER),
         mb(C_WINDOWS), mb(C_CARD_COPIES), p[5], mb(D_FETCHED), mb(D_READBACK), mb(D_MAPPED_READ), p[6], mb(PC_REFRESH));
}

void at_exit() {
    uint64_t v[N];
    for (size_t i = 0; i < N; i++) v[i] = g_run[i].load(std::memory_order_relaxed);
    uint64_t frames = g_frames[1].load(std::memory_order_relaxed);
    if (frames > 0) line("summary at exit, the whole run", v, double(frames));
}

bool block(int32_t format) { return (format >= 70 && format <= 84) || (format >= 94 && format <= 99); }

}  // namespace

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

int32_t vicious_gpu_busacct_on(void) { return on() ? 1 : 0; }
const char* vicious_gpu_busacct_header(void) { return HEADER; }

// `at`: one of the paths above; the caller picks it.
void vicious_gpu_busacct_add(size_t at, uint64_t bytes) {
    if (on() && at < N) add(at, bytes);
}

void vicious_gpu_busacct_queued(size_t cls, uint64_t bytes) {
    if (on()) add(A_HEAP + std::min<size_t>(cls, 3), bytes);
}

void vicious_gpu_busacct_texture(int32_t format, uint32_t row_pitch, uint32_t height, uint32_t depth) {
    if (!on()) return;
    uint32_t rows = block(format) ? (height + 3) / 4 : height;
    add(A_TEXTURE, uint64_t(row_pitch) * rows * std::max<uint32_t>(depth, 1));
}

// A copy asked by a shader: `place` its bus place, `cls` 0 geometry, 1
// constants, 2 shader views (-1: not counted).
void vicious_gpu_busacct_asked(uint64_t id, uint64_t len, uint8_t place, int32_t cls) {
    if (!on() || cls < 0) return;
    bool windows = place == 3;
    if (!windows && place != 2) return;
    uint64_t frame = frame_now();
    if (windows) {
        if (first_this_frame(id, 3, frame)) add(C_WINDOWS, len);
        return;
    }
    if (first_this_frame(id, size_t(cls), frame)) {
        add(C_GEOMETRY + size_t(cls), len);
        if (first_this_frame(id, 3, frame)) add(C_ANY, len);
    }
}

void vicious_gpu_busacct_frame(void) {
    if (!on()) return;
    static std::once_flag once;
    std::call_once(once, [] { on_exit(at_exit); });
    uint64_t v[N];
    for (size_t i = 0; i < N; i++) {
        v[i] = g_now[i].exchange(0, std::memory_order_relaxed);
        g_window[i].fetch_add(v[i], std::memory_order_relaxed);
        g_run[i].fetch_add(v[i], std::memory_order_relaxed);
    }
    g_frames[0].fetch_add(1, std::memory_order_relaxed);
    g_frames[1].fetch_add(1, std::memory_order_relaxed);
    auto p = paths(v, 1.0);
    for (size_t i = 0; i < COLUMNS; i++)
        g_last[i].store(std::bit_cast<uint32_t>(float(p[i])), std::memory_order_relaxed);
}

int32_t vicious_gpu_busacct_columns(float out[8]) {
    if (!on()) return 0;
    for (size_t i = 0; i < COLUMNS; i++) out[i] = std::bit_cast<float>(g_last[i].load(std::memory_order_relaxed));
    return 1;
}

void vicious_gpu_busacct_report(void) {
    if (!on()) return;
    uint64_t v[N];
    for (size_t i = 0; i < N; i++) v[i] = g_window[i].exchange(0, std::memory_order_relaxed);
    uint64_t frames = g_frames[0].exchange(0, std::memory_order_relaxed);
    if (frames > 0) line("since the last line", v, double(frames));
}

}  // extern "C"
