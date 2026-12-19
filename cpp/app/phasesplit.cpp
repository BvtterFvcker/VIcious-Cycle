// The two longest render phases split in parts that record at once, and the
// phases the frame waits on run first.
//
// Two of the title's render phases take far longer than the rest, and the
// frame waits for them: lighting (phase 1, title+0x15b4aa0, about 23 ms on
// one recording thread) and the scene's water and reflections (phase 11,
// title+0x1258ad0, about 10 ms). Each is cut where nothing is held across
// the cut (no render target locked, no branch crossing it), and its parts go
// into the frame's list of phases right after it (frame_begin), so the title
// gives them command lists next to the phase's own and submits them in that
// order: the GPU runs the passes in the title's order while the parts record
// on several threads at once. The parts are phase objects of ours whose
// function runs the phase's body (title+0x15b4ab0, title+0x1258ae0); each
// part's thread knows its part (run_begin) and its cuts send it on.
//
// Lighting in four (the markers are the title's pass markers, the calls of
// title+0x369a50):
// - A1, the phase itself: up to the depth copy and its unlock, then at the
//   call at title+0x15b5120 to the phase's end (title+0x15b6d84).
// - A2: at the first marker (title+0x15b4b71) on to title+0x15b5120, then
//   up to marker 0x48; past marker 0x47 (title+0x15b58ae) it lets B on, past
//   0x48 (title+0x15b5c14) C if C waits for that; at marker 0x49
//   (title+0x15b5c66) to the end.
// - B: at the first marker on to marker 0x49 (title+0x15b5c3c); before the
//   call at title+0x15b6207 (it reads a history A2 writes up to marker 0x47)
//   it waits for A2 there; at the render target lock before marker 0x4e
//   (the call at title+0x15b63b4) to the end.
// - C: at the first marker on to title+0x15b63ab: the lock and markers
//   0x4e..0x53 (VICIOUS_LIGHTING_SPLIT_WAIT: 46, the default, or 47, until A2
//   is past that marker, as both use the same lighting globals before it;
//   all, until A2 and B are done; none).
// Each part has its own copy of the phase's one viewport (its matrices and
// jitter are changed in place while the passes record).
// Each part after the first starts at its cut with the bindings the phase's
// start would have left on its thread made by the title's own functions: the
// G-buffers, two lighting constant buffers, the depth view and the global
// illumination constants (and for B and C the reflections' thread state A2
// sets). VICIOUS_LIGHTING_SPLIT: 4 (the default), 3 (A, B, C; A ends at
// marker 0x49), 2 (A, then B from marker 0x49, which waits for A at marker
// 0x4e), 0 off.
//
// Phase 11 in two (VICIOUS_PHASE11_SPLIT, on unless 0): A, the phase itself,
// markers 0x58..0x6c, then at marker 0x6d (title+0x12590ba) to its end
// (title+0x1259375); B at marker 0x58 (title+0x1258b62) on to
// title+0x12590b2, markers 0x6d..0x6f, with its thread's viewport (the
// thread's element of the phase object's viewports: the object is allocated
// long enough for the added threads', subrender.cpp) and bindings. Phase 11
// may wait on another phase and B does not: B starts once A has started.
// Where a recording thread's viewport would lie past the object's end,
// phase 11 is not split.
//
// The title's free of a finished phase (title+0x4ea5b20) is kept off the
// parts: for them only its clear of the thread's current phase is done.
//
// First (VICIOUS_LIGHTING_FIRST and VICIOUS_RT_PHASE_FIRST, on unless 0):
// lighting's parts but C, and phase 78 (title+0x93cd10, the ray tracing
// structures' build the frame waits on), run at time-critical priority, and
// their thread leaves the frame's heap pass (drawbind.cpp) to another while
// the last one is at most a frame old.

#include "app/phasesplit.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app/subrender.h"
#include "app/title.h"
#include "bridge/gpudraw.h"
#include "bridge/loader.h"
#include "hle/common.h"

// The cut routines (phasesplit.asm) and what they read.
extern "C" {
void vicious_split_at_3f();
void vicious_split_light_viewport();
void vicious_split_at_5120();
void vicious_split_at_49();
void vicious_split_at_63b4();
void vicious_split_p11_at_58();
void vicious_split_p11_at_6d();
uintptr_t vicious_app_split_at_3f(uintptr_t* rdi);
uintptr_t vicious_app_split_light_viewport(uintptr_t original);
uintptr_t vicious_app_split_at_5120();
uintptr_t vicious_app_split_at_49();
uintptr_t vicious_app_split_at_63b4();
uintptr_t vicious_app_split_p11_at_58(uintptr_t object);
uintptr_t vicious_app_split_p11_at_6d();
// The calls' own targets: the pass marker, the depth view's binding, the
// render target lock, the viewport's setting.
uintptr_t vicious_app_split_marker = 0;
uintptr_t vicious_app_split_depth_view = 0;
uintptr_t vicious_app_split_target_lock = 0;
uintptr_t vicious_app_split_set_viewport = 0;
}

namespace vicious::app::phasesplit {

namespace {

using hle::hex;
using hle::Level;

constexpr std::string_view TARGET = "app_phasesplit";

// The title's addresses, offsets in the image (the build phaseorder.cpp
// knows).
constexpr uintptr_t LIGHTING = 0x15B'4AA0;       // phase 1's function
constexpr uintptr_t LIGHTING_BODY = 0x15B'4AB0;  // its body
constexpr uintptr_t LIGHTING_END = 0x15B'6D84;   // its end
constexpr uintptr_t LIGHTING_A2_AT = 0x15B'5120;
constexpr uintptr_t LIGHTING_B_AT = 0x15B'5C3C;
constexpr uintptr_t LIGHTING_C_AT = 0x15B'63AB;
constexpr uintptr_t P11 = 0x125'8AD0;
constexpr uintptr_t P11_BODY = 0x125'8AE0;
constexpr uintptr_t P11_END = 0x125'9375;
constexpr uintptr_t P11_B_AT = 0x125'90B2;
constexpr uintptr_t RT_PHASE = 0x93'CD10;  // phase 78
constexpr uint32_t RT_PHASE_ID = 0x4E;
constexpr uintptr_t MARKER = 0x36'9A50;
constexpr uintptr_t DEPTH_VIEW = 0x50C'CB70;
constexpr uintptr_t TARGET_LOCK = 0x52D'22E0;
constexpr uintptr_t HISTORY_CALL = 0x329'8510;
constexpr uintptr_t FREE_PHASE = 0x4EA'5B20;
constexpr uintptr_t FREE_PHASE_END = 0x4EA'5B74;
// The bindings a part makes at its cut.
constexpr uintptr_t BIND_G_BUFFERS = 0x50D'0D10;  // (context)
constexpr uintptr_t BIND_CONSTANTS_1 = 0x1D'9C50;
constexpr uintptr_t BIND_CONSTANTS_2 = 0x1D'9CF0;
constexpr uintptr_t BIND_GI = 0x357'4440;
constexpr uintptr_t SET_VIEWPORT = 0x500'3EE0;  // (viewport)
constexpr uintptr_t BIND_TARGET_0 = 0x50C'C3C0;  // (0)
constexpr uintptr_t CONSTANT_NOTE = 0x4DA'8E20;  // (context, id, 0)
// Two static constant buffers: (where the global's id is, the buffer).
constexpr std::pair<uintptr_t, uintptr_t> STATIC_CONSTANTS[2] = {{0x876'A790, 0x876'A750},
                                                                {0x876'F2E0, 0x876'F2A0}};
// In the thread's block of the title's TLS.
constexpr size_t TLS_CONTEXT = 0x12A8;
constexpr size_t TLS_WORKER = 0x1294;
constexpr size_t TLS_CURRENT_PHASE = 0x10E8;
// The phase object's viewports, one per recording thread.
constexpr size_t P11_VIEWPORTS = 0x7C0;
constexpr size_t VIEWPORT = 0x730;
// The object's bytes with added recording threads (the table's `grown`).
constexpr size_t P11_OBJECT = 0xC2A0;
// The viewport of the thread with index byte `index` in `object`, 0 past the
// object's end. An added thread's is at its index, as the build's are, and
// holds the build's last one's bytes from the title's rewrite each frame on.
uintptr_t p11_viewport(uintptr_t object, uint8_t index) {
    const size_t at = P11_VIEWPORTS + size_t(index) * VIEWPORT;
    return at + VIEWPORT <= P11_OBJECT ? object + at : 0;
}

// The frame's list of phases (frame_run_render_phases' argument).
constexpr size_t LIST_ENTRIES = 0x50;  // 128 phase pointers
constexpr size_t LIST_WRITE = 0x450;
constexpr size_t LIST_READ = 0x454;
constexpr size_t LIST_COUNT = 0x458;
constexpr size_t LIST_FLAGS = 0x530;  // a pointer to the phases' run flags, by id
constexpr size_t LIST_LEN = 128;
constexpr uint32_t NOT_PARALLEL = 0x8000'0000;

struct Site {
    uintptr_t rva;
    uint8_t bytes[5];
};
constexpr Site AT_3F{0x15B'4B71, {0xE8, 0xDA, 0x4E, 0xDB, 0xFE}};
constexpr Site AT_VIEWPORT{0x15B'4B3A, {0xE8, 0xA1, 0xF3, 0xA4, 0x03}};
constexpr Site AT_MIRROR{0x25E'852E, {0xE8, 0x2D, 0x4F, 0x85, 0x02}};
constexpr Site AT_5120{0x15B'5120, {0xE8, 0x4B, 0x7A, 0xB1, 0x03}};
constexpr Site AT_47{0x15B'58AE, {0xE8, 0x9D, 0x41, 0xDB, 0xFE}};
constexpr Site AT_48{0x15B'5C14, {0xE8, 0x37, 0x3E, 0xDB, 0xFE}};
constexpr Site AT_49{0x15B'5C66, {0xE8, 0xE5, 0x3D, 0xDB, 0xFE}};
constexpr Site AT_HISTORY{0x15B'6207, {0xE8, 0x04, 0x23, 0xCE, 0x01}};
constexpr Site AT_63B4{0x15B'63B4, {0xE8, 0x27, 0xBF, 0xD1, 0x03}};
constexpr Site AT_4E{0x15B'644A, {0xE8, 0x01, 0x36, 0xDB, 0xFE}};
constexpr Site P11_AT_58{0x125'8B62, {0xE8, 0xE9, 0x0E, 0x11, 0xFF}};
constexpr Site P11_AT_6D{0x125'90BA, {0xE8, 0x91, 0x09, 0x11, 0xFF}};

// A phase object as the title keeps one.
struct alignas(64) Phase {
    uintptr_t wait = 0;  // the count it waits on (null: none)
    uintptr_t function = 0;
    uintptr_t object = 0;
    uint32_t arg = 0;
    uint32_t id = 0;
    uint64_t pad[4] = {};
};
static_assert(sizeof(Phase) == 64 && offsetof(Phase, function) == 0x8 && offsetof(Phase, object) == 0x10 &&
              offsetof(Phase, arg) == 0x18 && offsetof(Phase, id) == 0x1C);

Phase PART_A2, PART_B, PART_C, P11_B;

uintptr_t of(const Phase& p) { return reinterpret_cast<uintptr_t>(&p); }

// The moving averages' slots of the parts (phaseorder.cpp's table).
constexpr size_t SLOT_A = 500, SLOT_A2 = 501, SLOT_B = 502, SLOT_C = 503, SLOT_P11_A = 504, SLOT_P11_B = 505;

enum class Wait : uint8_t { None, Past46, Past47, All };

std::atomic<uintptr_t> BASE{0};
// Placed: lighting in how many parts at most (0, 2, 3, 4), phase 11.
std::atomic<int> LIGHTING_PLACED{0};
std::atomic<bool> P11_PLACED{false};
// Asked.
int LIGHTING_PARTS = 4;
Wait C_WAITS = Wait::Past46;
bool LIGHTING_FIRST = true;
bool RT_FIRST = true;

// This frame: lighting in how many parts (0: whole), phase 11 split.
std::atomic<int> LIGHTING_NOW{0};
std::atomic<bool> P11_NOW{false};

// The parts' meeting points, one frame (epoch) at a time.
struct Gate {
    std::mutex lock;
    std::condition_variable changed;
    uint64_t epoch = 0;
    bool past46 = true, past47 = true, a_done = true, b_done = true;
};
Gate LIGHT;
std::atomic<uint64_t> LIGHT_EPOCH{0};
std::atomic<bool> PAST46{true}, PAST47{true}, A_DONE{true}, B_DONE{true};

// The lighting parts' copies of the phase's viewport.
struct alignas(64) ViewportCopy {
    uint8_t bytes[VIEWPORT];
};
ViewportCopy LIGHT_VIEWPORTS[4];

// What A1 has in rdi where A2 goes on: whether the object of this global has
// both its parts (title+0x15b4dd8 to +0x15b4e0b).
constexpr uintptr_t A2_OBJECT = 0x8FD'C570;

// Phase 11: the scene colour's UAV, the request that puts it in the state of
// one (context, 1, texture, range, state) and the count of tracked textures.
constexpr uintptr_t SCENE_UAV = 0x542'5710;
constexpr uintptr_t TRACK = 0x4DB'CE00;
constexpr uintptr_t TRACKED_COUNT = 0xA94'3AB8;
// Phase 11's end from its flush of the thread's batch, its viewport and state.
constexpr uintptr_t P11_CLEANUP = 0x125'9370;
std::atomic<bool> P11_CLEANS{false}, P11_ASKS_SKY{false};

struct P11Gate {
    std::mutex lock;
    std::condition_variable changed;
    uint64_t epoch = 0;
    bool ready = true;
};
P11Gate P11_GATE;
std::atomic<uint64_t> P11_EPOCH{0};
std::atomic<bool> P11_READY{true};

// This thread's part: lighting 1 A or A1, 2 B, 3 C, 4 A2; phase 11 1 A, 2 B.
thread_local uint8_t LIGHT_ROLE = 0;
thread_local uint64_t LIGHT_ROLE_EPOCH = 0;
thread_local uint8_t P11_ROLE = 0;

// For the log: frames split, the parts' run times and B's and C's waits.
std::atomic<uint64_t> FRAMES{0}, LIGHT_SPLIT_FRAMES{0}, P11_SPLIT_FRAMES{0}, P11_NO_VIEWPORT{0};
std::array<std::atomic<uint64_t>, 6> PART_US{};  // A, A2, B, C, phase 11 A, B
std::array<std::atomic<uint64_t>, 6> PART_RUNS{};
std::atomic<uint64_t> B_WAIT_US{0}, C_WAIT_US{0};
std::atomic<uint64_t> RAISED{0}, RT_RUNS{0};
constexpr uint64_t LINE_EVERY = 1'800;

template <class T>
T at(uintptr_t address) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(address), sizeof v);
    return v;
}

uint64_t now_us() {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return uint64_t(t.QuadPart) * 1'000'000 / uint64_t(f.QuadPart);
}

bool on_unless_off(const char* name) {
    const auto v = hle::env_trimmed(name);
    return !(v && (*v == "0" || *v == "off" || *v == "false" || *v == "no"));
}

// ---- the meeting points ----

void light_reset() {
    std::lock_guard g(LIGHT.lock);
    LIGHT.epoch++;
    LIGHT.past46 = LIGHT.past47 = LIGHT.a_done = LIGHT.b_done = false;
    LIGHT_EPOCH.store(LIGHT.epoch, std::memory_order_release);
    PAST46.store(false, std::memory_order_release);
    PAST47.store(false, std::memory_order_release);
    A_DONE.store(false, std::memory_order_release);
    B_DONE.store(false, std::memory_order_release);
}

// What A2 (or A) has passed: marker 0x47, 0x48, its end (all of them); B's
// end.
void past46() {
    if (PAST46.exchange(true, std::memory_order_acq_rel)) return;
    std::lock_guard g(LIGHT.lock);
    LIGHT.past46 = true;
    LIGHT.changed.notify_all();
}

void past47() {
    PAST46.store(true, std::memory_order_release);
    if (PAST47.exchange(true, std::memory_order_acq_rel)) return;
    std::lock_guard g(LIGHT.lock);
    LIGHT.past46 = LIGHT.past47 = true;
    LIGHT.changed.notify_all();
}

void a_done() {
    PAST46.store(true, std::memory_order_release);
    PAST47.store(true, std::memory_order_release);
    if (A_DONE.exchange(true, std::memory_order_acq_rel)) return;
    std::lock_guard g(LIGHT.lock);
    LIGHT.past46 = LIGHT.past47 = LIGHT.a_done = true;
    LIGHT.changed.notify_all();
}

void b_done() {
    if (B_DONE.exchange(true, std::memory_order_acq_rel)) return;
    std::lock_guard g(LIGHT.lock);
    LIGHT.b_done = true;
    LIGHT.changed.notify_all();
}

// Waits on this thread's frame (a later frame's reset lets it go) until
// `fast` or `ready` holds; the time into `waited`.
template <class Ready>
void light_wait(bool fast, Ready ready, std::atomic<uint64_t>& waited) {
    if (fast) return;
    const uint64_t from = now_us();
    {
        std::unique_lock g(LIGHT.lock);
        LIGHT.changed.wait(g, [&] { return LIGHT.epoch != LIGHT_ROLE_EPOCH || ready(); });
    }
    waited.fetch_add(now_us() - from, std::memory_order_relaxed);
}

void p11_reset(bool ready) {
    std::lock_guard g(P11_GATE.lock);
    P11_GATE.epoch++;
    P11_GATE.ready = ready;
    P11_EPOCH.store(P11_GATE.epoch, std::memory_order_release);
    P11_READY.store(ready, std::memory_order_release);
}

void p11_ready() {
    if (P11_READY.exchange(true, std::memory_order_acq_rel)) return;
    std::lock_guard g(P11_GATE.lock);
    P11_GATE.ready = true;
    P11_GATE.changed.notify_all();
}

void p11_wait() {
    if (P11_READY.load(std::memory_order_acquire)) return;
    const uint64_t epoch = P11_EPOCH.load(std::memory_order_acquire);
    std::unique_lock g(P11_GATE.lock);
    P11_GATE.changed.wait(g, [&] { return P11_GATE.epoch != epoch || P11_GATE.ready; });
}

// ---- the parts' functions and bindings ----

using Body = uint64_t (*)(uintptr_t, uint32_t);

// A lighting part's function: the phase's body, on the part's thread (its
// part is known from its phase object, run_begin).
uint64_t lighting_part(uintptr_t object, uint32_t arg) {
    return reinterpret_cast<Body>(BASE.load(std::memory_order_relaxed) + LIGHTING_BODY)(object, arg);
}

uint64_t p11_part(uintptr_t object, uint32_t arg) {
    return reinterpret_cast<Body>(BASE.load(std::memory_order_relaxed) + P11_BODY)(object, arg);
}

// One of the static constant buffers into the context's globals, as the
// title's own binding does: the buffer under the global's id, the id's
// dirty bit, the title's note of it, its view index cleared.
void bind_static_constants(uintptr_t base, uintptr_t context, uintptr_t id_at, uintptr_t buffer) {
    const uint32_t id = at<uint16_t>(base + id_at);
    if (id == 0) return;
    const size_t slot = id >> 2;
    const uint64_t value = base + buffer;
    auto* const cell = reinterpret_cast<uint64_t*>(context + 0x5540 + slot * 8);
    if (*cell == value) return;
    *cell = value;
    *reinterpret_cast<uint64_t*>(context + 0x20) |= 0x1000ull << (id & 3);
    reinterpret_cast<void (*)(uintptr_t, uint32_t, uint32_t)>(base + CONSTANT_NOTE)(context, id, 0);
    *reinterpret_cast<uint16_t*>(context + 0x70C0 + slot * 2) = 0;
}

using None = void (*)();

void bind_lighting(uintptr_t base, uintptr_t context) {
    reinterpret_cast<void (*)(uintptr_t)>(base + BIND_G_BUFFERS)(context);
    for (const auto& [id_at, buffer] : STATIC_CONSTANTS) bind_static_constants(base, context, id_at, buffer);
}

void bind_depth_and_constants(uintptr_t base) {
    reinterpret_cast<None>(base + DEPTH_VIEW)();
    reinterpret_cast<None>(base + BIND_CONSTANTS_1)();
    reinterpret_cast<None>(base + BIND_CONSTANTS_2)();
    reinterpret_cast<None>(base + BIND_GI)();
}

// In place of the title's free of a finished phase: for our parts only the
// clear of the thread's current phase.
std::atomic<uintptr_t> FREE_ORIGINAL{0};
uint64_t free_phase(uintptr_t pool, uintptr_t phase) {
    if (phase == of(PART_A2) || phase == of(PART_B) || phase == of(PART_C) || phase == of(P11_B)) {
        *reinterpret_cast<uintptr_t*>(title_tls_block() + TLS_CURRENT_PHASE) = 0;
        return 0;
    }
    return reinterpret_cast<uint64_t (*)(uintptr_t, uintptr_t)>(FREE_ORIGINAL.load(std::memory_order_acquire))(pool,
                                                                                                             phase);
}

using Marker = uint64_t (*)(uintptr_t, uint32_t);

uint64_t marker(uintptr_t context, uint32_t id) {
    return reinterpret_cast<Marker>(vicious_app_split_marker)(context, id);
}

// Marker 0x47's call: A2 (or A) lets B on.
uint64_t at_47(uintptr_t context, uint32_t id) {
    if (LIGHT_ROLE == 1 || LIGHT_ROLE == 4) past46();
    return marker(context, id);
}

// Marker 0x48's call: A2 (or A) lets on a C that waits for 0x47's end.
uint64_t at_48(uintptr_t context, uint32_t id) {
    if (LIGHT_ROLE == 1 || LIGHT_ROLE == 4) past47();
    return marker(context, id);
}

// The mirror's temporal filter: A (A2 in four parts) puts its 48 bytes of
// weights in its own context, and the pass that reads them records on B's. B
// puts the same bytes in its own before that pass.
constexpr uintptr_t MIRROR_UPLOAD = 0x4E3'D460;  // (context, id, bytes, size) -> the buffer
constexpr size_t MIRROR_BYTES = 48;
struct MirrorWeights {
    uint64_t epoch;
    uint32_t id;
    std::array<uint8_t, MIRROR_BYTES> bytes;
};
std::mutex MIRROR_LOCK;
std::optional<MirrorWeights> MIRROR;
using Upload = uintptr_t (*)(uintptr_t, uint32_t, const void*, size_t);

uintptr_t at_mirror(uintptr_t context, uint32_t id, const void* bytes, size_t size) {
    if ((LIGHT_ROLE == 1 || LIGHT_ROLE == 4) && size == MIRROR_BYTES && bytes && id != 0 &&
        (id >> 2) < (0x70C0 - 0x5540) / 8) {
        MirrorWeights kept{LIGHT_ROLE_EPOCH, id, {}};
        std::memcpy(kept.bytes.data(), bytes, MIRROR_BYTES);
        std::lock_guard one(MIRROR_LOCK);
        MIRROR = kept;
    }
    return reinterpret_cast<Upload>(BASE.load(std::memory_order_relaxed) + MIRROR_UPLOAD)(context, id, bytes, size);
}

void mirror_weights_here() {
    std::optional<MirrorWeights> kept;
    {
        std::lock_guard one(MIRROR_LOCK);
        kept = std::exchange(MIRROR, std::nullopt);
    }
    if (!kept || kept->epoch != LIGHT_ROLE_EPOCH) return;
    const uintptr_t base = BASE.load(std::memory_order_relaxed);
    const uintptr_t context = at<uintptr_t>(title_tls_block() + TLS_CONTEXT);
    if (context == 0) return;
    const uintptr_t buffer =
        reinterpret_cast<Upload>(base + MIRROR_UPLOAD)(context, kept->id, kept->bytes.data(), MIRROR_BYTES);
    reinterpret_cast<void (*)(uintptr_t, uint32_t, uintptr_t)>(base + CONSTANT_NOTE)(context, kept->id, buffer);
    *reinterpret_cast<uint16_t*>(context + 0x70C0 + size_t(kept->id >> 2) * 2) = 0;
}

// The call at title+0x15b6207: B waits for A2 past marker 0x47 (the history
// it reads).
uint64_t at_history(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d) {
    if (LIGHT_ROLE == 2) {
        light_wait(PAST46.load(std::memory_order_acquire), [] { return LIGHT.past46; }, B_WAIT_US);
        mirror_weights_here();
    }
    return reinterpret_cast<uint64_t (*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t)>(
        BASE.load(std::memory_order_relaxed) + HISTORY_CALL)(a, b, c, d);
}

// Marker 0x4e's call: in two parts, B waits for A's end.
uint64_t at_4e(uintptr_t context, uint32_t id) {
    if (LIGHT_ROLE == 2)
        light_wait(A_DONE.load(std::memory_order_acquire), [] { return LIGHT.a_done; }, B_WAIT_US);
    return marker(context, id);
}

// Puts `parts` into the frame's list right after the first pending phase
// `match` takes (with run flags not "not parallel" for `id`); the phase.
template <class Match>
uintptr_t insert_after(uintptr_t list, uint32_t id, Match match, std::initializer_list<uintptr_t> parts) {
    auto* const entries = reinterpret_cast<uintptr_t*>(list + LIST_ENTRIES);
    auto* const write_at = reinterpret_cast<uint32_t*>(list + LIST_WRITE);
    auto* const count_at = reinterpret_cast<uint32_t*>(list + LIST_COUNT);
    const size_t read = at<uint32_t>(list + LIST_READ);
    const size_t write = *write_at;
    const size_t count = *count_at;
    const size_t n = parts.size();
    if (count < 4 || count + n > 121 || (read + count) % LIST_LEN != write % LIST_LEN) return 0;
    const uintptr_t flags = at<uintptr_t>(list + LIST_FLAGS);
    if (flags == 0 || at<uint32_t>(flags + size_t(id) * 4) == NOT_PARALLEL) return 0;
    size_t found = SIZE_MAX;
    for (size_t j = 0; j < count; j++) {
        const uintptr_t phase = entries[(read + 1 + j) % LIST_LEN];
        if (phase == 0 || phase == of(PART_A2) || phase == of(PART_B) || phase == of(PART_C) || phase == of(P11_B))
            continue;
        if (match(phase)) {
            found = j;
            break;
        }
    }
    if (found == SIZE_MAX) return 0;
    const uintptr_t phase = entries[(read + 1 + found) % LIST_LEN];
    for (size_t j = count - 1; j > found; j--) entries[(read + 1 + j + n) % LIST_LEN] = entries[(read + 1 + j) % LIST_LEN];
    size_t k = 1;
    for (const uintptr_t part : parts) entries[(read + 1 + found + k++) % LIST_LEN] = part;
    *write_at = uint32_t((write + n) % LIST_LEN);
    *count_at = uint32_t(count + n);
    return phase;
}

void fill(Phase& part, uintptr_t function, uintptr_t from, uint32_t id) {
    part.wait = 0;
    part.function = function;
    part.object = at<uintptr_t>(from + 0x10);
    part.arg = at<uint32_t>(from + 0x18);
    part.id = id;
}

int lighting_frame(uintptr_t list, uintptr_t base) {
    const int parts = LIGHTING_PLACED.load(std::memory_order_acquire);
    if (parts < 2) return 0;
    const auto match = [&](uintptr_t phase) {
        return at<uintptr_t>(phase) == 0 && at<uintptr_t>(phase + 0x08) == base + LIGHTING &&
               at<uint32_t>(phase + 0x1C) == 1;
    };
    const uintptr_t function = reinterpret_cast<uintptr_t>(&lighting_part);
    // The parts' objects are filled from the phase before they go in.
    const auto peek = [&]() -> uintptr_t {
        const size_t read = at<uint32_t>(list + LIST_READ);
        const size_t count = at<uint32_t>(list + LIST_COUNT);
        for (size_t j = 0; j < count && j < LIST_LEN; j++) {
            const uintptr_t phase = at<uintptr_t>(list + LIST_ENTRIES + ((read + 1 + j) % LIST_LEN) * 8);
            if (phase != 0 && match(phase)) return phase;
        }
        return 0;
    };
    const uintptr_t phase = peek();
    if (phase == 0) return 0;
    fill(PART_A2, function, phase, 1);
    fill(PART_B, function, phase, 1);
    fill(PART_C, function, phase, 1);
    const uintptr_t put = parts == 4   ? insert_after(list, 1, match, {of(PART_A2), of(PART_B), of(PART_C)})
                          : parts == 3 ? insert_after(list, 1, match, {of(PART_B), of(PART_C)})
                                       : insert_after(list, 1, match, {of(PART_B)});
    if (put == 0) return 0;
    light_reset();
    return parts;
}

bool p11_frame(uintptr_t list, uintptr_t base) {
    if (!P11_PLACED.load(std::memory_order_acquire)) return false;
    const auto match = [&](uintptr_t phase) {
        return at<uintptr_t>(phase + 0x08) == base + P11 && at<uint32_t>(phase + 0x1C) == 0x0B;
    };
    const size_t read = at<uint32_t>(list + LIST_READ);
    const size_t count = at<uint32_t>(list + LIST_COUNT);
    uintptr_t phase = 0;
    for (size_t j = 0; j < count && j < LIST_LEN && phase == 0; j++) {
        const uintptr_t p = at<uintptr_t>(list + LIST_ENTRIES + ((read + 1 + j) % LIST_LEN) * 8);
        if (p != 0 && p != of(P11_B) && match(p)) phase = p;
    }
    if (phase == 0) return false;
    // B binds its thread's viewport: every recording thread's must be found.
    const uintptr_t object = at<uintptr_t>(phase + 0x10);
    for (const uint8_t index : subrender::worker_indices())
        if (p11_viewport(object, index) == 0) {
            if (P11_NO_VIEWPORT.fetch_add(1, std::memory_order_relaxed) == 0)
                hle::log(Level::Warn, TARGET,
                         "phase 11 split: recording thread " + std::to_string(index) +
                             " has no viewport in the phase's object; phase 11 is not split");
            return false;
        }
    const uintptr_t wait = at<uintptr_t>(phase);
    const bool ready =
        wait == 0 || std::atomic_ref<int32_t>(*reinterpret_cast<int32_t*>(wait)).load(std::memory_order_acquire) < 0;
    fill(P11_B, reinterpret_cast<uintptr_t>(&p11_part), phase, 0x0B);
    if (insert_after(list, 0x0B, match, {of(P11_B)}) == 0) return false;
    p11_reset(ready);
    return true;
}

}  // namespace

}  // namespace vicious::app::phasesplit

// ---- the cuts (phasesplit.asm calls these) ----

namespace ps = vicious::app::phasesplit;

// The first marker (title+0x15b4b71): A2, B and C bind what the phase's start
// left and go on at their cut.
extern "C" uintptr_t vicious_app_split_at_3f(uintptr_t* rdi) {
    const uint8_t role = ps::LIGHT_ROLE;
    if (role != 2 && role != 3 && role != 4) return 0;
    const uintptr_t base = ps::BASE.load(std::memory_order_relaxed);
    const uintptr_t tls = vicious::app::title_tls_block();
    const uintptr_t context = ps::at<uintptr_t>(tls + ps::TLS_CONTEXT);
    // The depth copy A1 records runs before them on the GPU.
    *reinterpret_cast<uint8_t*>(tls + 0x973) = 1;
    *reinterpret_cast<uint32_t*>(tls + 0x974) = 0;
    if (role != 4) {
        // The reflections' thread state A2 sets before marker 0x46.
        *reinterpret_cast<uint32_t*>(tls + 0x9A0) = 0;
        *reinterpret_cast<uint8_t*>(tls + 0x9A4) = 1;
        *reinterpret_cast<uint8_t*>(tls + 0x9A5) = 0;
    }
    if (context != 0) ps::bind_lighting(base, context);
    if (role != 4) ps::bind_depth_and_constants(base);
    if (role == 4) {
        const uintptr_t object = ps::at<uintptr_t>(base + ps::A2_OBJECT);
        *rdi = object != 0 && ps::at<uint64_t>(object + 0x248) != 0 && ps::at<uint32_t>(object + 8) != 0 ? 1 : 0;
    }
    return base + (role == 4 ? ps::LIGHTING_A2_AT : role == 3 ? ps::LIGHTING_C_AT : ps::LIGHTING_B_AT);
}

// The lighting phase's viewport (title+0x15b4b3a): a part's own copy of it, 0
// where the phase is whole.
extern "C" uintptr_t vicious_app_split_light_viewport(uintptr_t original) {
    const uint8_t role = ps::LIGHT_ROLE;
    if (original == 0 || role < 1 || role > 4) return 0;
    uint8_t* const own = ps::LIGHT_VIEWPORTS[role - 1].bytes;
    std::memcpy(own, reinterpret_cast<const void*>(original), ps::VIEWPORT);
    return reinterpret_cast<uintptr_t>(own);
}

// The depth view's binding after the depth copy (title+0x15b5120): in four
// parts, A1 ends here.
extern "C" uintptr_t vicious_app_split_at_5120() {
    if (ps::LIGHTING_NOW.load(std::memory_order_acquire) != 4 || ps::LIGHT_ROLE != 1) return 0;
    return ps::BASE.load(std::memory_order_relaxed) + ps::LIGHTING_END;
}

// Marker 0x49 (title+0x15b5c66): A (in two or three parts) or A2 is done.
extern "C" uintptr_t vicious_app_split_at_49() {
    const uint8_t role = ps::LIGHT_ROLE;
    if (role != 1 && role != 4) return 0;
    ps::a_done();
    return ps::BASE.load(std::memory_order_relaxed) + ps::LIGHTING_END;
}

// The render target lock before marker 0x4e (title+0x15b63b4): in three or
// four parts B ends here, and C waits as asked.
extern "C" uintptr_t vicious_app_split_at_63b4() {
    if (ps::LIGHTING_NOW.load(std::memory_order_acquire) < 3) return 0;
    const uint8_t role = ps::LIGHT_ROLE;
    if (role == 2) {
        ps::b_done();
        return ps::BASE.load(std::memory_order_relaxed) + ps::LIGHTING_END;
    }
    if (role == 3) {
        switch (ps::C_WAITS) {
            case ps::Wait::None:
                break;
            case ps::Wait::Past46:
                ps::light_wait(ps::PAST46.load(std::memory_order_acquire), [] { return ps::LIGHT.past46; },
                               ps::C_WAIT_US);
                break;
            case ps::Wait::Past47:
                ps::light_wait(ps::PAST47.load(std::memory_order_acquire), [] { return ps::LIGHT.past47; },
                               ps::C_WAIT_US);
                break;
            case ps::Wait::All:
                ps::light_wait(
                    ps::A_DONE.load(std::memory_order_acquire) && ps::B_DONE.load(std::memory_order_acquire),
                    [] { return ps::LIGHT.a_done && ps::LIGHT.b_done; }, ps::C_WAIT_US);
                break;
        }
    }
    return 0;
}

// Phase 11's marker 0x58 (title+0x1258b62): B binds its thread's viewport
// and what the phase's start left, and goes on at title+0x12590b2.
extern "C" uintptr_t vicious_app_split_p11_at_58(uintptr_t object) {
    if (ps::P11_ROLE != 2) return 0;
    const uintptr_t base = ps::BASE.load(std::memory_order_relaxed);
    const uintptr_t tls = vicious::app::title_tls_block();
    const uintptr_t context = ps::at<uintptr_t>(tls + ps::TLS_CONTEXT);
    const uint8_t worker = ps::at<uint8_t>(tls + ps::TLS_WORKER);
    // (Every thread's was found before the split went in.)
    const uintptr_t viewport = ps::p11_viewport(object, worker);
    if (context != 0) ps::bind_lighting(base, context);
    reinterpret_cast<void (*)(uintptr_t)>(base + ps::SET_VIEWPORT)(viewport);
    reinterpret_cast<void (*)(uint32_t)>(base + ps::BIND_TARGET_0)(0);
    ps::bind_depth_and_constants(base);
    if (context != 0 && ps::P11_ASKS_SKY.load(std::memory_order_relaxed)) {
        // The sky is written through the scene colour's UAV with no request of
        // its own; the phase's is on A's list. The title's request again on
        // B's, so that the scene colour is a target only after the sky.
        const uintptr_t view = reinterpret_cast<uintptr_t (*)()>(base + ps::SCENE_UAV)();
        const uintptr_t texture = view != 0 ? ps::at<uintptr_t>(view + 8) : 0;
        if (texture != 0 &&
            uint16_t(ps::at<uint16_t>(texture + 0x12) - 1) < ps::at<uint16_t>(base + ps::TRACKED_COUNT)) {
            uint64_t range = 0;
            std::memcpy(&range, reinterpret_cast<const void*>(view + 0x12), 6);
            *reinterpret_cast<uint8_t*>(context + 0x121A4) = 1;
            reinterpret_cast<void (*)(uintptr_t, uint8_t, uintptr_t, const void*, uint16_t)>(base + ps::TRACK)(
                context, 1, texture, &range, 0x105);
        }
    }
    return base + ps::P11_B_AT;
}

// Phase 11's marker 0x6d (title+0x12590ba): A ends here.
extern "C" uintptr_t vicious_app_split_p11_at_6d() {
    if (ps::P11_ROLE != 1) return 0;
    const uintptr_t base = ps::BASE.load(std::memory_order_relaxed);
    if (!ps::P11_CLEANS.load(std::memory_order_relaxed)) return base + ps::P11_END;
    // The render targets' end, then the phase's own clean-up of the thread.
    const uintptr_t context = ps::at<uintptr_t>(vicious::app::title_tls_block() + ps::TLS_CONTEXT);
    if (context != 0 && ps::at<uint8_t>(context + 0x1237C) == 1) *reinterpret_cast<uint8_t*>(context + 0x1237C) = 0;
    return base + ps::P11_CLEANUP;
}

namespace vicious::app::phasesplit {

void install(uintptr_t base) {
    BASE.store(base, std::memory_order_release);
    LIGHTING_FIRST = on_unless_off("VICIOUS_LIGHTING_FIRST");
    RT_FIRST = on_unless_off("VICIOUS_RT_PHASE_FIRST");
    if (const auto v = hle::env_trimmed("VICIOUS_LIGHTING_SPLIT"); v && !v->empty()) {
        if (*v == "0" || *v == "off" || *v == "false" || *v == "no")
            LIGHTING_PARTS = 0;
        else if (*v == "2" || *v == "3" || *v == "4")
            LIGHTING_PARTS = (*v)[0] - '0';
        else
            hle::log(Level::Warn, TARGET, "phase split: VICIOUS_LIGHTING_SPLIT is not 0, 2, 3 or 4; 4 used");
    }
    if (const auto v = hle::env_trimmed("VICIOUS_LIGHTING_SPLIT_WAIT"); v && !v->empty()) {
        if (*v == "46")
            C_WAITS = Wait::Past46;
        else if (*v == "47")
            C_WAITS = Wait::Past47;
        else if (*v == "all")
            C_WAITS = Wait::All;
        else if (*v != "none" && *v != "0")
            hle::log(Level::Warn, TARGET, "phase split: VICIOUS_LIGHTING_SPLIT_WAIT is not none, 46, 47 or all; none used");
    }
    const bool p11_asked = on_unless_off("VICIOUS_PHASE11_SPLIT");
    vicious_app_split_marker = base + MARKER;
    vicious_app_split_depth_view = base + DEPTH_VIEW;
    vicious_app_split_target_lock = base + TARGET_LOCK;
    vicious_app_split_set_viewport = base + SET_VIEWPORT;
    const auto holds = [&](uintptr_t rva, std::initializer_list<uint8_t> bytes) {
        return std::equal(bytes.begin(), bytes.end(), reinterpret_cast<const uint8_t*>(base + rva));
    };
    P11_CLEANS = holds(P11_CLEANUP, {0xE8, 0x9B, 0x62, 0xDB, 0x00, 0x48, 0x89, 0xF1}) &&
                 holds(0x4A'DDF0, {0x80, 0xB9, 0x7C, 0x23, 0x01, 0x00, 0x01, 0x75, 0x07, 0xC6, 0x81, 0x7C, 0x23});
    P11_ASKS_SKY = holds(SCENE_UAV, {0x48, 0x8B, 0x05, 0x41, 0x04, 0x24, 0x02, 0xC3}) &&
                   holds(TRACK, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53}) &&
                   holds(0x125'9248, {0x49, 0x8B, 0x3F, 0xE8, 0xC0, 0xC4, 0x1C, 0x04, 0x48, 0x85, 0xC0, 0x74, 0x40});

    std::string failed;
    const auto place = [&](const Site& site, uintptr_t hook) {
        uintptr_t value = 0;
        const int32_t code = vicious_loader_call_site(base + site.rva, site.bytes, hook, &value);
        if (code == 0) return true;
        failed += " title+" + hex(site.rva) + " (" + hle::detour_error_text(code, value) + ")";
        return false;
    };
    const auto fn = [](auto f) { return reinterpret_cast<uintptr_t>(f); };
    bool freed = false;
    if (LIGHTING_PARTS >= 2 || p11_asked) {
        uintptr_t value = 0;
        const int32_t code = vicious_loader_detour_found(base + FREE_PHASE, base + FREE_PHASE_END, fn(&free_phase),
                                                         reinterpret_cast<uintptr_t*>(&FREE_ORIGINAL), &value);
        freed = code == 0;
        if (!freed) failed += " the free of a phase (" + hle::detour_error_text(code, value) + ")";
    }
    int lighting = 0;
    if (freed && LIGHTING_PARTS >= 2) {
        // Two parts: the cut at the first marker, A2's and A's signals, B's
        // waits.
        if (holds(0x15B'4B2B, {0x48, 0x8D, 0x8B, 0x80, 0x07, 0x00, 0x00, 0x48, 0x89, 0x8C, 0x24, 0x98}) &&
            holds(0x15B'4DD8, {0x48, 0x8B, 0x05, 0x91, 0x77, 0xA2, 0x07, 0x48, 0x83, 0xB8, 0x48, 0x02}) &&
            place(AT_VIEWPORT, fn(&vicious_split_light_viewport)) && place(AT_3F, fn(&vicious_split_at_3f)) && place(AT_47, fn(&at_47)) &&
            place(AT_49, fn(&vicious_split_at_49)) && place(AT_HISTORY, fn(&at_history)) &&
            place(AT_4E, fn(&at_4e))) {
            lighting = 2;
            if (holds(MIRROR_UPLOAD, {0x48, 0x81, 0xC1, 0x80, 0x27, 0x01, 0x00, 0xE9}) &&
                holds(CONSTANT_NOTE, {0x0F, 0xB7, 0xD2, 0x41, 0xB1, 0x01, 0xC1, 0xEA, 0x02, 0xE9}))
                place(AT_MIRROR, fn(&at_mirror));
            if (LIGHTING_PARTS >= 3 && place(AT_48, fn(&at_48)) && place(AT_63B4, fn(&vicious_split_at_63b4))) {
                lighting = 3;
                if (LIGHTING_PARTS >= 4 && place(AT_5120, fn(&vicious_split_at_5120))) lighting = 4;
            }
        }
    }
    bool p11 = false;
    if (freed && p11_asked)
        p11 = place(P11_AT_58, fn(&vicious_split_p11_at_58)) && place(P11_AT_6D, fn(&vicious_split_p11_at_6d));
    LIGHTING_PLACED.store(lighting, std::memory_order_release);
    P11_PLACED.store(p11, std::memory_order_release);
    if (!failed.empty()) hle::log(Level::Warn, TARGET, "phase split: not placed:" + failed);
    static constexpr const char* WAIT_NAMES[] = {"none", "46", "47", "all"};
    hle::log(Level::Info, TARGET,
             "phase split: lighting in " +
                 (lighting ? std::to_string(lighting) + " parts" : std::string(LIGHTING_PARTS ? "one (not placed)" : "one")) +
                 " (VICIOUS_LIGHTING_SPLIT; C waits: " + WAIT_NAMES[size_t(C_WAITS)] +
                 ", VICIOUS_LIGHTING_SPLIT_WAIT; a viewport each), phase 11 in " +
                 (p11 ? "two" : p11_asked ? "one (not placed)" : "one (VICIOUS_PHASE11_SPLIT=0)") +
                 "; lighting first " + (LIGHTING_FIRST ? "yes" : "no (VICIOUS_LIGHTING_FIRST=0)") + ", phase 78 first " +
                 (RT_FIRST ? "yes" : "no (VICIOUS_RT_PHASE_FIRST=0)") +
                 " (time-critical priority, the frame's heap pass left to another thread)");
}

void frame_begin(uintptr_t list) {
    const uintptr_t base = BASE.load(std::memory_order_acquire);
    if (base == 0 || list == 0) return;
    const int lighting = lighting_frame(list, base);
    const bool p11 = p11_frame(list, base);
    LIGHTING_NOW.store(lighting, std::memory_order_release);
    P11_NOW.store(p11, std::memory_order_release);
    if (lighting) LIGHT_SPLIT_FRAMES.fetch_add(1, std::memory_order_relaxed);
    if (p11) P11_SPLIT_FRAMES.fetch_add(1, std::memory_order_relaxed);
}

void frame_end() {
    if (BASE.load(std::memory_order_acquire) == 0) return;
    LIGHTING_NOW.store(0, std::memory_order_release);
    P11_NOW.store(false, std::memory_order_release);
    const uint64_t frame = FRAMES.fetch_add(1, std::memory_order_relaxed) + 1;
    if (frame % LINE_EVERY != 0) return;
    const auto ms = [](size_t k) {
        const uint64_t runs = PART_RUNS[k].exchange(0, std::memory_order_relaxed);
        const uint64_t us = PART_US[k].exchange(0, std::memory_order_relaxed);
        char text[32];
        std::snprintf(text, sizeof text, "%.2f ms", runs ? double(us) / double(runs) / 1000.0 : 0.0);
        return std::string(text);
    };
    const auto per_frame = [](std::atomic<uint64_t>& us) {
        char text[32];
        std::snprintf(text, sizeof text, "%.2f ms", double(us.exchange(0, std::memory_order_relaxed)) / 1000.0 /
                                                        double(LINE_EVERY));
        return std::string(text);
    };
    const int lighting = LIGHTING_PLACED.load(std::memory_order_relaxed);
    std::string line = "phase split: in the last " + std::to_string(LINE_EVERY) + " frames lighting split in " +
                       std::to_string(LIGHT_SPLIT_FRAMES.exchange(0, std::memory_order_relaxed)) + " (each run: " +
                       (lighting == 4 ? "A1 " : "A ") + ms(0);
    if (lighting == 4) line += ", A2 " + ms(1);
    line += ", B " + ms(2);
    if (lighting >= 3) line += ", C " + ms(3);
    line += "; B waited " + per_frame(B_WAIT_US) + " a frame, C " + per_frame(C_WAIT_US) + "), phase 11 in " +
            std::to_string(P11_SPLIT_FRAMES.exchange(0, std::memory_order_relaxed)) + " (A " + ms(4) + ", B " + ms(5) +
            "); runs raised to time-critical " + std::to_string(RAISED.exchange(0, std::memory_order_relaxed)) +
            " (phase 78 " + std::to_string(RT_RUNS.exchange(0, std::memory_order_relaxed)) + ")";
    hle::log(Level::Info, TARGET, line);
}

std::optional<size_t> slot(uintptr_t phase, uintptr_t rva) {
    if (phase == of(PART_A2)) return SLOT_A2;
    if (phase == of(PART_B)) return SLOT_B;
    if (phase == of(PART_C)) return SLOT_C;
    if (phase == of(P11_B)) return SLOT_P11_B;
    if (rva == LIGHTING && LIGHTING_NOW.load(std::memory_order_relaxed)) return SLOT_A;
    if (rva == P11 && P11_NOW.load(std::memory_order_relaxed)) return SLOT_P11_A;
    return std::nullopt;
}

std::optional<uint32_t> first_weight(uintptr_t phase, uintptr_t rva) {
    const int lighting = LIGHTING_NOW.load(std::memory_order_acquire);
    if (phase == of(PART_A2)) return 6'000;
    if (phase == of(PART_B)) return lighting >= 3 ? 7'500 : 22'500;
    if (phase == of(PART_C)) return 5'500;
    if (phase == of(P11_B)) return 5'200;
    if (rva == LIGHTING && lighting == 4) return 5'000;
    if (rva == LIGHTING && lighting == 3) return 11'000;
    if (rva == P11 && P11_NOW.load(std::memory_order_acquire)) return 4'800;
    return std::nullopt;
}

bool may_start(uintptr_t phase) { return phase != of(P11_B) || P11_READY.load(std::memory_order_acquire); }

Run run_begin(uintptr_t phase) {
    Run run;
    const uintptr_t base = BASE.load(std::memory_order_relaxed);
    if (base == 0 || phase == 0) return run;
    if (phase == of(PART_A2))
        run.light = 5;
    else if (phase == of(PART_B))
        run.light = 2;
    else if (phase == of(PART_C))
        run.light = 3;
    else if (phase == of(P11_B))
        run.p11 = 2;
    else {
        const uintptr_t rva = at<uintptr_t>(phase + 0x08) - base;
        if (rva == LIGHTING)
            run.light = LIGHTING_NOW.load(std::memory_order_acquire) ? 1 : 4;
        else if (rva == P11)
            run.p11 = P11_NOW.load(std::memory_order_acquire) ? 1 : 3;
        else if (rva == RT_PHASE && at<uint32_t>(phase + 0x1C) == RT_PHASE_ID)
            run.rt = RT_FIRST;
    }
    const bool lighting_first = run.light != 0 && LIGHTING_FIRST;
    if (lighting_first || run.rt) {
        vicious_gpu_draw_defer_heap_pass(1);
        run.deferred = true;
        if (run.rt || run.light != 3) {
            const HANDLE self = GetCurrentThread();
            const int old = GetThreadPriority(self);
            if (old != THREAD_PRIORITY_ERROR_RETURN && old != THREAD_PRIORITY_TIME_CRITICAL &&
                SetThreadPriority(self, THREAD_PRIORITY_TIME_CRITICAL)) {
                run.raised = true;
                run.priority = old;
                RAISED.fetch_add(1, std::memory_order_relaxed);
            }
        }
        if (run.rt) RT_RUNS.fetch_add(1, std::memory_order_relaxed);
    }
    if (run.light != 0) {
        LIGHT_ROLE = run.light == 1 ? 1 : run.light == 2 ? 2 : run.light == 3 ? 3 : run.light == 5 ? 4 : 0;
        LIGHT_ROLE_EPOCH = LIGHT_EPOCH.load(std::memory_order_acquire);
    } else if (run.p11 != 0) {
        // The title's run of a phase starts once the phase's wait is over: A
        // lets B on.
        if (run.p11 == 1)
            p11_ready();
        else if (run.p11 == 2)
            p11_wait();
        P11_ROLE = run.p11 == 1 || run.p11 == 2 ? run.p11 : 0;
    }
    return run;
}

void run_end(const Run& run, uint64_t us) {
    if (run.light != 0) {
        // Whatever way a part ended, the parts that wait on it go on.
        const bool four = LIGHTING_NOW.load(std::memory_order_acquire) == 4;
        if ((run.light == 1 && !four) || run.light == 5)
            a_done();
        else if (run.light == 2)
            b_done();
        LIGHT_ROLE = 0;
        const size_t k = run.light == 1 ? 0 : run.light == 5 ? 1 : run.light == 2 ? 2 : run.light == 3 ? 3 : SIZE_MAX;
        if (k != SIZE_MAX) {
            PART_US[k].fetch_add(us, std::memory_order_relaxed);
            PART_RUNS[k].fetch_add(1, std::memory_order_relaxed);
        }
    } else if (run.p11 != 0) {
        if (run.p11 == 1) p11_ready();
        P11_ROLE = 0;
        if (run.p11 == 1 || run.p11 == 2) {
            PART_US[3 + run.p11].fetch_add(us, std::memory_order_relaxed);
            PART_RUNS[3 + run.p11].fetch_add(1, std::memory_order_relaxed);
        }
    }
    if (run.raised) SetThreadPriority(GetCurrentThread(), run.priority);
    if (run.deferred) vicious_gpu_draw_defer_heap_pass(0);
}

}  // namespace vicious::app::phasesplit
