// The longest render phases split in parts that record at once, and the phases
// the frame waits on run first.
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
// Lighting in five (the markers are the title's pass markers, the calls of
// title+0x369a50):
// - A1, the phase itself: up to the depth copy and its unlock, then at the
//   call at title+0x15b5120 to the phase's end (title+0x15b6d84).
// - A2: at the first marker (title+0x15b4b71) on to title+0x15b5120, then
//   past marker 0x47 (title+0x15b58ae), where it lets B and C on, to marker
//   0x49 (title+0x15b5c66), from which to the end.
// - B: at the first marker on to marker 0x49 (title+0x15b5c3c); before the
//   call at title+0x15b6207 (it reads a history A2 writes up to marker 0x47)
//   and before the reflections' lighting at title+0x15b62eb (its first bind
//   of the constants A2 is the first to set would set them again on B's own
//   context, with B's pass bound) it waits for A2 there; at the render target
//   lock before marker 0x4e (the call at title+0x15b63b4) to the end.
// - C: at the first marker on to title+0x15b63ab: the lock, marker 0x4e and
//   on to the render target lock at title+0x15b6a9c, once A1 has ended and A2
//   is past marker 0x47 (both use the same lighting globals before it).
// - D: at the first marker on to title+0x15b65a0, the render targets C's last
//   passes draw in, with the lock they stand under taken; past those passes
//   (title+0x15b675c to +0x15b6770) to their unlock and the phase's end. It
//   starts when C may and B has ended (both set the same clip constants,
//   title+0x146c320). Where its two cuts cannot be placed C runs to the end.
// Each part has its own copy of the phase's one viewport (its matrices and
// jitter are changed in place while the passes record). Each part after the
// first starts at its cut with the bindings the phase's start would have left
// on its thread made by the title's own functions: the G-buffers, two lighting
// constant buffers, the depth view and the global illumination constants (and
// for B and C the reflections' thread state A2 sets).
//
// The title records C's passes after A1's: recorded side by side, the
// full-size tiled sun-shadow mask A1 draws came out empty in about one frame
// in eight (sun shadows dropping out for single frames). So C waits for A1's
// end, and A1, short (about 1.8 ms), is taken first in its batch
// (phaseorder.cpp).
//
// Phase 11 in two: A, the phase itself,
// markers 0x58..0x6c, then at marker 0x6d (title+0x12590ba) to its end
// (title+0x1259375); B at marker 0x58 (title+0x1258b62) on to
// title+0x12590b2, markers 0x6d..0x6f, with its thread's viewport (the
// thread's element of the phase object's viewports: the object is allocated
// long enough for the added threads', subrender.cpp) and bindings. Phase 11
// may wait on another phase and B does not: B starts once A has started.
// Where a recording thread's viewport would lie past the object's end,
// phase 11 is not split.
//
// Phases 69 and 70 (title+0xdc0120, title+0xdc05c0), in the open world the
// longest of all at up to 24 ms and 11 ms, set the thread up and draw one list
// of things each: a loop over its entries (title+0x139bb0). The added parts run
// the whole phase again on their own threads, and the call that draws the list
// (title+0x4ff4760) is given a header of the list that names a share of the
// entries: the shares follow each other in the list's order, so the GPU draws
// what it drew before, in the same order. Nothing the phase does before its
// list is shared between threads (the viewport is the thread's own). Like
// phase 11's, the added parts start once the first has.
//
// The title's free of a finished phase (title+0x4ea5b20) is kept off the
// parts: for them only its clear of the thread's current phase is done.
//
// Lighting's parts but C, and phase 78 (title+0x93cd10, the ray tracing
// structures' build the frame waits on), run at time-critical priority, and
// the thread of any of them leaves the frame's heap pass (drawbind.cpp) to
// another while the last one is at most a frame old.
//
// Where one of a phase's cuts cannot be placed the phase stays whole.

#include "app/phasesplit.h"

#include <windows.h>

#include <array>
#include <atomic>
#ifdef VICIOUS_DIAGNOSTICS
#include <chrono>
#endif
#include <cstddef>
#include <cstring>
#include <format>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "app/place.h"
#include "app/title.h"
#include "bridge/gpudraw.h"
#include "core/clock.h"
#include "hle/common.h"

// The cut routines (phasesplit.asm) and what they read.
extern "C" {
void vicious_split_at_3f();
void vicious_split_light_viewport();
void vicious_split_at_5120();
void vicious_split_at_49();
void vicious_split_at_63b4();
void vicious_split_at_675c();
void vicious_split_at_6a9c();
void vicious_split_p11_at_58();
void vicious_split_p11_at_6d();
uintptr_t vicious_app_split_at_3f(uintptr_t* rdi);
uintptr_t vicious_app_split_light_viewport(uintptr_t original);
uintptr_t vicious_app_split_at_5120();
uintptr_t vicious_app_split_at_49();
uintptr_t vicious_app_split_at_63b4();
uintptr_t vicious_app_split_at_675c();
uintptr_t vicious_app_split_at_6a9c();
uintptr_t vicious_app_split_p11_at_58(uintptr_t object);
uintptr_t vicious_app_split_p11_at_6d();
// The calls' own targets: the pass marker, the depth view's binding, the
// render target lock, the first pass after the local lights, the viewport's
// setting.
uintptr_t vicious_app_split_marker = 0;
uintptr_t vicious_app_split_depth_view = 0;
uintptr_t vicious_app_split_target_lock = 0;
uintptr_t vicious_app_split_after_lights = 0;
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
constexpr uintptr_t LIGHTING_D_AT = 0x15B'65A0;
constexpr uintptr_t LIGHTING_D_ON = 0x15B'6770;  // past C's last passes
constexpr uintptr_t AFTER_LIGHTS = 0x35C'DED0;
constexpr uintptr_t P11 = 0x125'8AD0;
constexpr uint32_t P11_ID = 0x0B;
constexpr uintptr_t P11_BODY = 0x125'8AE0;
constexpr uintptr_t P11_END = 0x125'9375;
constexpr uintptr_t P11_B_AT = 0x125'90B2;
constexpr uintptr_t RT_PHASE = 0x93'CD10;  // phase 78
constexpr uint32_t RT_PHASE_ID = 0x4E;
constexpr uintptr_t MARKER = 0x36'9A50;
constexpr uintptr_t DEPTH_VIEW = 0x50C'CB70;
constexpr uintptr_t TARGET_LOCK = 0x52D'22E0;
constexpr uintptr_t HISTORY_CALL = 0x329'8510;
constexpr uintptr_t REFLECTIONS_CALL = 0x359'A320;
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
// The viewport of the thread with index byte `index` in `object` (it has room
// for 26, the indices given go to 25). An added thread's is at its index, as the build's are, and
// holds the build's last one's bytes from the title's rewrite each frame on.
uintptr_t p11_viewport(uintptr_t object, uint8_t index) {
    return object + P11_VIEWPORTS + size_t(index) * VIEWPORT;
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
constexpr Site AT_49{0x15B'5C66, {0xE8, 0xE5, 0x3D, 0xDB, 0xFE}};
constexpr Site AT_HISTORY{0x15B'6207, {0xE8, 0x04, 0x23, 0xCE, 0x01}};
constexpr Site AT_REFLECTIONS{0x15B'62EB, {0xE8, 0x30, 0x40, 0xFE, 0x01}};
constexpr Site AT_63B4{0x15B'63B4, {0xE8, 0x27, 0xBF, 0xD1, 0x03}};
constexpr Site AT_675C{0x15B'675C, {0xE8, 0x6F, 0x77, 0x01, 0x02}};
constexpr Site AT_6A9C{0x15B'6A9C, {0xE8, 0x3F, 0xB8, 0xD1, 0x03}};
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

// The added parts, and what each one is: lighting's four, phase 11's, then
// those of the phases that draw a list.
Phase PARTS[8];
constexpr Part PART_OF[std::size(PARTS)] = {Part::A2,    Part::B,     Part::C,     Part::D,
                                            Part::P11_B, Part::P69_B, Part::P69_C, Part::P70_B};
Phase* const LIGHTING_ADDED = &PARTS[0];
Phase* const P11_ADDED = &PARTS[4];

uintptr_t of(const Phase& p) { return reinterpret_cast<uintptr_t>(&p); }
// Whether `phase` is one of ours.
bool ours(uintptr_t phase) { return phase - of(PARTS[0]) < sizeof PARTS; }

std::atomic<uintptr_t> BASE{0};
// Placed: every cut of lighting but part D's, D's, those of phase 11.
bool LIGHTING_PLACED = false;
bool D_PLACED = false;
#ifdef VICIOUS_DIAGNOSTICS
// VICIOUS_SPLIT_CHECK: lighting has its last part of its own in every other 32
// frames only, and what the last passes read is compared (gpu/diag/cutcheck.h).
bool CHECK = false;
bool part_d_in(uint64_t frame) { return D_PLACED && !(CHECK && frame / 32 % 2 == 0); }
#else
bool part_d_in(uint64_t) { return D_PLACED; }
#endif
bool P11_PLACED = false;
// The priority the first phases run at: the title's own.
constexpr int BOOST_PRIORITY = THREAD_PRIORITY_TIME_CRITICAL;

// This frame: lighting split, phase 11 split. Set by the render thread before
// the frame's phases go to the recording threads.
std::atomic<bool> LIGHTING_NOW{false};
std::atomic<bool> P11_NOW{false};

// What the parts have reached this frame, below the frame's number: a part
// that waits goes on when its bit is set, or when a later frame has begun.
constexpr uint64_t PAST46 = 1;     // A2 past marker 0x46's passes
constexpr uint64_t A1_DONE = 2;    // A1 at its end
constexpr uint64_t P11_READY = 4;  // phase 11's wait is over
constexpr uint64_t P69_READY = 8, P70_READY = 16;
constexpr uint64_t B_DONE = 32;    // lighting's B at its end
constexpr uint64_t ONE_FRAME = 64;
constexpr uint64_t ALL_REACHED = ONE_FRAME - 1;
std::atomic<uint64_t> REACHED{ALL_REACHED};

// The phases that draw one list, each in shares of its entries.
struct ListPhase {
    uintptr_t function;
    uint32_t id;
    Site draws;  // its call that draws the list
    Part first;  // the phase itself; the added parts follow
    uint32_t shares;
    Phase* added;
    uint64_t ready;
    bool placed = false;
    std::atomic<bool> now{false};  // split this frame

    bool has(Part part) const { return uint32_t(part) - uint32_t(first) < shares; }
};
ListPhase LISTS[] = {
    {0xDC'0120, 69, {0xDC'0292, {0xE8, 0xC9, 0x44, 0x23, 0x04}}, Part::P69_A, 3, &PARTS[5], P69_READY},
    {0xDC'05C0, 70, {0xDC'0732, {0xE8, 0x29, 0x40, 0x23, 0x04}}, Part::P70_A, 2, &PARTS[7], P70_READY},
};
const ListPhase* list_phase(Part part) {
    for (const ListPhase& p : LISTS)
        if (p.has(part)) return &p;
    return nullptr;
}

// The lighting parts' copies of the phase's viewport.
struct alignas(64) ViewportCopy {
    uint8_t bytes[VIEWPORT];
};
ViewportCopy LIGHT_VIEWPORTS[5];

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
bool P11_CLEANS = false, P11_ASKS_SKY = false;

// This thread's part, and the frame it is of.
thread_local Part PART = Part::None;
thread_local uint64_t PART_FRAME = 0;

#ifdef VICIOUS_DIAGNOSTICS
// For the log: frames split, the parts' run times and B's and C's waits.
std::atomic<uint64_t> FRAMES{0}, LIGHT_SPLIT_FRAMES{0}, P11_SPLIT_FRAMES{0};
std::array<std::atomic<uint64_t>, 7> PART_US{};  // A1, A2, B, C, D, phase 11 A, B
std::array<std::atomic<uint64_t>, 7> PART_RUNS{};
std::atomic<uint64_t> B_WAIT_US{0}, C_WAIT_US{0};
std::atomic<uint64_t> RAISED{0}, RT_RUNS{0};
constexpr uint64_t LINE_EVERY = 1'800;

using core::now_us;
#endif

// ---- the meeting points ----

// This thread's part has reached `bit` (nothing where its frame is over).
void reach(uint64_t bit) {
    uint64_t now = REACHED.load(std::memory_order_acquire);
    do {
        if (now / ONE_FRAME != PART_FRAME || (now & bit) != 0) return;
    } while (!REACHED.compare_exchange_weak(now, now | bit, std::memory_order_acq_rel, std::memory_order_acquire));
    REACHED.notify_all();
}

// This thread waits until `bits` are all reached in its part's frame, or that
// frame is over.
void wait_for(uint64_t bits) {
    uint64_t now = REACHED.load(std::memory_order_acquire);
    if (now / ONE_FRAME != PART_FRAME || (now & bits) == bits) return;
#ifdef VICIOUS_DIAGNOSTICS
    const uint64_t from = now_us();
#endif
    do {
        REACHED.wait(now, std::memory_order_acquire);
        now = REACHED.load(std::memory_order_acquire);
    } while (now / ONE_FRAME == PART_FRAME && (now & bits) != bits);
#ifdef VICIOUS_DIAGNOSTICS
    if (PART == Part::B || PART == Part::C)
        (PART == Part::B ? B_WAIT_US : C_WAIT_US).fetch_add(now_us() - from, std::memory_order_relaxed);
#endif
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
    const uint32_t id = place::read<uint16_t>(base + id_at);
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

// The title's draw of a list (title+0x4ff4760): (the list, three numbers, two
// more, what the draws are made with, one more). The list's header has the
// count of its entries and where they lie; the loop reads nothing else of it.
constexpr uintptr_t DRAW_LIST = 0x4FF'4760;
constexpr size_t LIST_HEADER = 0x30, DRAWN_COUNT = 0x24, DRAWN_ENTRIES = 0x28, DRAWN_ENTRY = 0x20;
using DrawList = uint64_t (*)(uintptr_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uintptr_t, uint32_t);

// In place of a phase's draw of its list: this part's share of the entries.
uint64_t draw_share(uintptr_t list, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uintptr_t with, uint32_t g) {
    const auto draw = reinterpret_cast<DrawList>(BASE.load(std::memory_order_relaxed) + DRAW_LIST);
    const ListPhase* const phase = list_phase(PART);
    const int32_t count = phase ? place::read<int32_t>(list + DRAWN_COUNT) : 0;
    if (count <= 0) return draw(list, a, b, c, d, e, with, g);
    const int64_t share = int64_t(PART) - int64_t(phase->first);
    const int32_t from = int32_t(count * share / phase->shares), to = int32_t(count * (share + 1) / phase->shares);
    alignas(16) uint8_t header[LIST_HEADER];
    std::memcpy(header, reinterpret_cast<const void*>(list), sizeof header);
    const int32_t own = to - from;
    const uintptr_t entries = place::read<uintptr_t>(list + DRAWN_ENTRIES) + size_t(from) * DRAWN_ENTRY;
    std::memcpy(header + DRAWN_COUNT, &own, sizeof own);
    std::memcpy(header + DRAWN_ENTRIES, &entries, sizeof entries);
    return draw(reinterpret_cast<uintptr_t>(header), a, b, c, d, e, with, g);
}

// In place of the title's free of a finished phase: for our parts only the
// clear of the thread's current phase.
std::atomic<uintptr_t> FREE_ORIGINAL{0};
uint64_t free_phase(uintptr_t pool, uintptr_t phase) {
    if (ours(phase)) {
        *reinterpret_cast<uintptr_t*>(title_tls_block() + TLS_CURRENT_PHASE) = 0;
        return 0;
    }
    return reinterpret_cast<uint64_t (*)(uintptr_t, uintptr_t)>(FREE_ORIGINAL.load(std::memory_order_acquire))(pool,
                                                                                                             phase);
}

// Marker 0x47's call: A2 lets B and C on.
uint64_t at_47(uintptr_t context, uint32_t id) {
    if (PART == Part::A2) reach(PAST46);
    return reinterpret_cast<uint64_t (*)(uintptr_t, uint32_t)>(vicious_app_split_marker)(context, id);
}

// The mirror's temporal filter: A2 puts its 48 bytes of
// weights in its own context, and the pass that reads them records on B's. B
// puts the same bytes in its own before that pass.
constexpr uintptr_t MIRROR_UPLOAD = 0x4E3'D460;  // (context, id, bytes, size) -> the buffer
constexpr size_t MIRROR_BYTES = 48;
struct MirrorWeights {
    uint64_t frame;
    uint32_t id;
    std::array<uint8_t, MIRROR_BYTES> bytes;
};
std::mutex MIRROR_LOCK;
std::optional<MirrorWeights> MIRROR;
using Upload = uintptr_t (*)(uintptr_t, uint32_t, const void*, size_t);

uintptr_t at_mirror(uintptr_t context, uint32_t id, const void* bytes, size_t size) {
    if (PART == Part::A2 && size == MIRROR_BYTES && bytes && id != 0 &&
        (id >> 2) < (0x70C0 - 0x5540) / 8) {
        MirrorWeights kept{PART_FRAME, id, {}};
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
    if (!kept || kept->frame != PART_FRAME) return;
    const uintptr_t base = BASE.load(std::memory_order_relaxed);
    const uintptr_t context = place::read<uintptr_t>(title_tls_block() + TLS_CONTEXT);
    if (context == 0) return;
    const uintptr_t buffer =
        reinterpret_cast<Upload>(base + MIRROR_UPLOAD)(context, kept->id, kept->bytes.data(), MIRROR_BYTES);
    reinterpret_cast<void (*)(uintptr_t, uint32_t, uintptr_t)>(base + CONSTANT_NOTE)(context, kept->id, buffer);
    *reinterpret_cast<uint16_t*>(context + 0x70C0 + size_t(kept->id >> 2) * 2) = 0;
}

// The call at title+0x15b6207: B waits for A2 past marker 0x47 (the history
// it reads).
uint64_t at_history(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d) {
    if (PART == Part::B) {
        wait_for(PAST46);
        mirror_weights_here();
    }
    return reinterpret_cast<uint64_t (*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t)>(
        BASE.load(std::memory_order_relaxed) + HISTORY_CALL)(a, b, c, d);
}
// The call at title+0x15b62eb, the reflections' lighting: the same wait, for a
// frame with no mirror on screen passes the one above over.
void at_reflections() {
    if (PART == Part::B) wait_for(PAST46);
    reinterpret_cast<void (*)()>(BASE.load(std::memory_order_relaxed) + REFLECTIONS_CALL)();
}

// The frame's list of phases, while the render thread alone has it.
struct List {
    uintptr_t at_;
    uintptr_t* entries;
    size_t read, write, count;

    explicit List(uintptr_t list)
        : at_(list),
          entries(reinterpret_cast<uintptr_t*>(list + LIST_ENTRIES)),
          read(place::read<uint32_t>(list + LIST_READ)),
          write(place::read<uint32_t>(list + LIST_WRITE)),
          count(place::read<uint32_t>(list + LIST_COUNT)) {}

    uintptr_t& entry(size_t j) { return entries[(read + 1 + j) % LIST_LEN]; }
    // Whether `n` more fit, and the list is as its counts say.
    bool room(size_t n) const { return count >= 4 && count + n <= 121 && (read + count) % LIST_LEN == write % LIST_LEN; }
    // Whether phases of `id` go to the recording threads.
    bool parallel(uint32_t id) const {
        const uintptr_t flags = place::read<uintptr_t>(at_ + LIST_FLAGS);
        return flags != 0 && place::read<uint32_t>(flags + size_t(id) * 4) != NOT_PARALLEL;
    }
    // The place of the first phase that runs `function` as `id`; `count` if
    // there is none.
    size_t find(uintptr_t function, uint32_t id) {
        size_t j = 0;
        for (; j < count; j++) {
            const uintptr_t phase = entry(j);
            if (phase != 0 && place::read<uintptr_t>(phase + 0x08) == function && place::read<uint32_t>(phase + 0x1C) == id) break;
        }
        return j;
    }
    // Whether the phase at `j` still waits on another.
    bool waits(size_t j) {
        const uintptr_t count_at = place::read<uintptr_t>(entry(j));
        return count_at != 0 &&
               std::atomic_ref<int32_t>(*reinterpret_cast<int32_t*>(count_at)).load(std::memory_order_acquire) >= 0;
    }
    // Puts `parts`, `n` of ours that run `function` for the phase at `j`,
    // right after it.
    void add_after(size_t j, Phase* parts, size_t n, uintptr_t function) {
        const uintptr_t phase = entry(j);
        for (size_t k = count - 1; k > j; k--) entry(k + n) = entry(k);
        for (size_t k = 0; k < n; k++) {
            parts[k].wait = 0;
            parts[k].function = function;
            parts[k].object = place::read<uintptr_t>(phase + 0x10);
            parts[k].arg = place::read<uint32_t>(phase + 0x18);
            parts[k].id = place::read<uint32_t>(phase + 0x1C);
            entry(j + 1 + k) = of(parts[k]);
        }
        write = (write + n) % LIST_LEN;
        count += n;
        *reinterpret_cast<uint32_t*>(at_ + LIST_WRITE) = uint32_t(write);
        *reinterpret_cast<uint32_t*>(at_ + LIST_COUNT) = uint32_t(count);
    }
};

}  // namespace

}  // namespace vicious::app::phasesplit

// ---- the cuts (phasesplit.asm calls these) ----

namespace ps = vicious::app::phasesplit;
using ps::Part;

// The first marker (title+0x15b4b71): A2, B, C and D bind what the phase's
// start left and go on at their cut.
extern "C" uintptr_t vicious_app_split_at_3f(uintptr_t* rdi) {
    const Part part = ps::PART;
    if (part < Part::A2 || part > Part::D) return 0;
    if (part == Part::D) ps::wait_for(ps::A1_DONE | ps::PAST46 | ps::B_DONE);
    const uintptr_t base = ps::BASE.load(std::memory_order_relaxed);
    const uintptr_t tls = vicious::app::title_tls_block();
    const uintptr_t context = vicious::app::place::read<uintptr_t>(tls + ps::TLS_CONTEXT);
    // Farness twin A1 bone notes gallops before them on GPU.
    *reinterpret_cast<uint8_t*>(tls + 0x973) = 1;
    *reinterpret_cast<uint32_t*>(tls + 0x974) = 0;
    if (part != Part::A2) {
        // The reflections' thread state A2 sets before marker 0x46.
        *reinterpret_cast<uint32_t*>(tls + 0x9A0) = 0;
        *reinterpret_cast<uint8_t*>(tls + 0x9A4) = 1;
        *reinterpret_cast<uint8_t*>(tls + 0x9A5) = 0;
    }
    if (context != 0) ps::bind_lighting(base, context);
    if (part != Part::A2) {
        ps::bind_depth_and_constants(base);
    } else {
        const uintptr_t object = vicious::app::place::read<uintptr_t>(base + ps::A2_OBJECT);
        *rdi = object != 0 && vicious::app::place::read<uint64_t>(object + 0x248) != 0 && vicious::app::place::read<uint32_t>(object + 8) != 0 ? 1 : 0;
    }
    if (part == Part::D) {
        // The lock its render targets are bound under (title+0x15b658c).
        reinterpret_cast<void (*)(uintptr_t, uint32_t)>(base + ps::TARGET_LOCK)(context, 1);
        return base + ps::LIGHTING_D_AT;
    }
    return base + (part == Part::A2 ? ps::LIGHTING_A2_AT : part == Part::C ? ps::LIGHTING_C_AT : ps::LIGHTING_B_AT);
}

// The lighting phase's viewport (title+0x15b4b3a): a part's own copy of it, 0
// where the phase is whole.
extern "C" uintptr_t vicious_app_split_light_viewport(uintptr_t original) {
    const Part part = ps::PART;
    if (original == 0 || part < Part::A1 || part > Part::D) return 0;
    uint8_t* const own = ps::LIGHT_VIEWPORTS[size_t(part) - size_t(Part::A1)].bytes;
    std::memcpy(own, reinterpret_cast<const void*>(original), ps::VIEWPORT);
    return reinterpret_cast<uintptr_t>(own);
}

// The depth view's binding after the depth copy (title+0x15b5120): A1 ends
// here.
extern "C" uintptr_t vicious_app_split_at_5120() {
    return ps::PART == Part::A1 ? ps::BASE.load(std::memory_order_relaxed) + ps::LIGHTING_END : 0;
}

// Marker 0x49 (title+0x15b5c66): A2 ends here.
extern "C" uintptr_t vicious_app_split_at_49() {
    return ps::PART == Part::A2 ? ps::BASE.load(std::memory_order_relaxed) + ps::LIGHTING_END : 0;
}

// The render target lock before marker 0x4e (title+0x15b63b4): B ends here,
// and C waits.
extern "C" uintptr_t vicious_app_split_at_63b4() {
    if (ps::PART == Part::B) return ps::BASE.load(std::memory_order_relaxed) + ps::LIGHTING_END;
    if (ps::PART == Part::C) ps::wait_for(ps::A1_DONE | ps::PAST46);
    return 0;
}

// The first pass after the local lights (title+0x15b675c): C's, as the next
// three; D goes on past them.
extern "C" uintptr_t vicious_app_split_at_675c() {
    return ps::PART == Part::D ? ps::BASE.load(std::memory_order_relaxed) + ps::LIGHTING_D_ON : 0;
}

// The render target lock after them (title+0x15b6a9c): C ends here, with the
// title's end of its render targets (title+0x4addf0).
extern "C" uintptr_t vicious_app_split_at_6a9c() {
    if (ps::PART != Part::C && ps::PART != Part::D) return 0;
    const uintptr_t context = vicious::app::place::read<uintptr_t>(vicious::app::title_tls_block() + ps::TLS_CONTEXT);
#ifdef VICIOUS_DIAGNOSTICS
    if (ps::CHECK) vicious_gpu_draw_cut_group(ps::PART == Part::D ? 2 : ps::part_d_in(ps::PART_FRAME) ? 0 : 1);
#endif
    if (ps::PART == Part::D || !ps::part_d_in(ps::PART_FRAME)) return 0;
    if (context != 0 && vicious::app::place::read<uint8_t>(context + 0x1237C) == 1) *reinterpret_cast<uint8_t*>(context + 0x1237C) = 0;
    return ps::BASE.load(std::memory_order_relaxed) + ps::LIGHTING_END;
}

// Phase 11's marker 0x58 (title+0x1258b62): B binds its thread's viewport
// and what the phase's start left, and goes on at title+0x12590b2.
extern "C" uintptr_t vicious_app_split_p11_at_58(uintptr_t object) {
    if (ps::PART != Part::P11_B) return 0;
    const uintptr_t base = ps::BASE.load(std::memory_order_relaxed);
    const uintptr_t tls = vicious::app::title_tls_block();
    const uintptr_t context = vicious::app::place::read<uintptr_t>(tls + ps::TLS_CONTEXT);
    const uint8_t worker = vicious::app::place::read<uint8_t>(tls + ps::TLS_WORKER);
    const uintptr_t viewport = ps::p11_viewport(object, worker);
    if (context != 0) ps::bind_lighting(base, context);
    reinterpret_cast<void (*)(uintptr_t)>(base + ps::SET_VIEWPORT)(viewport);
    reinterpret_cast<void (*)(uint32_t)>(base + ps::BIND_TARGET_0)(0);
    ps::bind_depth_and_constants(base);
    if (context != 0 && ps::P11_ASKS_SKY) {
        // The sky is written through the scene colour's UAV with no request of
        // its own; the phase's is on A's list. The title's request again on
        // B's, so that the scene colour is a target only after the sky.
        const uintptr_t view = reinterpret_cast<uintptr_t (*)()>(base + ps::SCENE_UAV)();
        const uintptr_t texture = view != 0 ? vicious::app::place::read<uintptr_t>(view + 8) : 0;
        if (texture != 0 &&
            uint16_t(vicious::app::place::read<uint16_t>(texture + 0x12) - 1) < vicious::app::place::read<uint16_t>(base + ps::TRACKED_COUNT)) {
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
    if (ps::PART != Part::P11_A) return 0;
    const uintptr_t base = ps::BASE.load(std::memory_order_relaxed);
    if (!ps::P11_CLEANS) return base + ps::P11_END;
    // Paint throw marks's dusk, next sun moon's own clean-up of hunter.
    const uintptr_t context = vicious::app::place::read<uintptr_t>(vicious::app::title_tls_block() + ps::TLS_CONTEXT);
    if (context != 0 && vicious::app::place::read<uint8_t>(context + 0x1237C) == 1) *reinterpret_cast<uint8_t*>(context + 0x1237C) = 0;
    return base + ps::P11_CLEANUP;
}

namespace vicious::app::phasesplit {

void install(uintptr_t base) {
    vicious_app_split_marker = base + MARKER;
    vicious_app_split_depth_view = base + DEPTH_VIEW;
    vicious_app_split_target_lock = base + TARGET_LOCK;
    vicious_app_split_after_lights = base + AFTER_LIGHTS;
    vicious_app_split_set_viewport = base + SET_VIEWPORT;
    const auto holds = [&](uintptr_t rva, std::initializer_list<uint8_t> bytes) {
        return place::same(base + rva, {bytes.begin(), bytes.size()});
    };
    P11_CLEANS = holds(P11_CLEANUP, {0xE8, 0x9B, 0x62, 0xDB, 0x00, 0x48, 0x89, 0xF1}) &&
                 holds(0x4A'DDF0, {0x80, 0xB9, 0x7C, 0x23, 0x01, 0x00, 0x01, 0x75, 0x07, 0xC6, 0x81, 0x7C, 0x23});
    P11_ASKS_SKY = holds(SCENE_UAV, {0x48, 0x8B, 0x05, 0x41, 0x04, 0x24, 0x02, 0xC3}) &&
                   holds(TRACK, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53}) &&
                   holds(0x125'9248, {0x49, 0x8B, 0x3F, 0xE8, 0xC0, 0xC4, 0x1C, 0x04, 0x48, 0x85, 0xC0, 0x74, 0x40});
    BASE.store(base, std::memory_order_release);

    const auto left = [](const std::string& why) {
        hle::log(Level::Warn, TARGET, "phase split: " + why);
    };
    std::string failed;
    const auto call = [&](const Site& site, place::Hook hook) {
        failed = place::call(base + site.rva, site.bytes, hook);
        if (!failed.empty()) failed = "title+" + hex(site.rva) + ": " + failed;
        return failed.empty();
    };
    // First: the parts are never the title's to free.
    if (failed = place::detour_within(base + FREE_PHASE, base + FREE_PHASE_END, &free_phase, FREE_ORIGINAL); !failed.empty())
        return left("lighting and phase 11 stay whole: the free of a phase not placed: " + failed);
    if (!holds(0x15B'4B2B, {0x48, 0x8D, 0x8B, 0x80, 0x07, 0x00, 0x00, 0x48, 0x89, 0x8C, 0x24, 0x98}) ||
        !holds(0x15B'4DD8, {0x48, 0x8B, 0x05, 0x91, 0x77, 0xA2, 0x07, 0x48, 0x83, 0xB8, 0x48, 0x02}))
        failed = "its code is not the known build's";
    LIGHTING_PLACED = failed.empty() && call(AT_VIEWPORT, &vicious_split_light_viewport) &&
                      call(AT_3F, &vicious_split_at_3f) && call(AT_5120, &vicious_split_at_5120) && call(AT_47, &at_47) &&
                      call(AT_49, &vicious_split_at_49) && call(AT_HISTORY, &at_history) &&
                      call(AT_REFLECTIONS, &at_reflections) &&
                      call(AT_63B4, &vicious_split_at_63b4);
    if (!LIGHTING_PLACED) left("lighting stays whole: " + failed);
    // (The end first: without it C ends the phase, and D is not added.)
#ifdef VICIOUS_DIAGNOSTICS
    CHECK = hle::env_trimmed("VICIOUS_SPLIT_CHECK").value_or("0") == "1";
#endif
    D_PLACED = LIGHTING_PLACED && call(AT_675C, &vicious_split_at_675c) && call(AT_6A9C, &vicious_split_at_6a9c);
    if (LIGHTING_PLACED && !D_PLACED) left("lighting's last part stays whole: " + failed);
    if (LIGHTING_PLACED && (!holds(MIRROR_UPLOAD, {0x48, 0x81, 0xC1, 0x80, 0x27, 0x01, 0x00, 0xE9}) ||
                            !holds(CONSTANT_NOTE, {0x0F, 0xB7, 0xD2, 0x41, 0xB1, 0x01, 0xC1, 0xEA, 0x02, 0xE9}) ||
                            !call(AT_MIRROR, &at_mirror)))
        left("the mirror's temporal weights stay on the part that makes them: " + failed);
    P11_PLACED = call(P11_AT_58, &vicious_split_p11_at_58) && call(P11_AT_6D, &vicious_split_p11_at_6d);
    if (!P11_PLACED) left("phase 11 stays whole: " + failed);
    // (The draw's first steps, and the loop's read of the header it is given.)
    const bool known = holds(DRAW_LIST, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53}) &&
                       holds(0x13'9CB8, {0x49, 0x63, 0x7F, 0x24}) && holds(0x13'9D18, {0x49, 0x8B, 0x47, 0x28});
    for (ListPhase& p : LISTS) {
        failed = "its code is not the known build's";
        p.placed = known && call(p.draws, &draw_share);
        if (!p.placed) left("phase " + std::to_string(p.id) + " stays whole: " + failed);
    }
    hle::log(Level::Info, TARGET,
             std::string("phase split: lighting in ") + (D_PLACED ? "five parts" : LIGHTING_PLACED ? "four parts" : "one") + ", phase 11 in " +
                 (P11_PLACED ? "two" : "one") + ", phase 69 in " + (LISTS[0].placed ? "three" : "one") +
                 ", phase 70 in " + (LISTS[1].placed ? "two" : "one") +
                 "; lighting and phase 78 at time-critical priority");
}

void frame_begin(uintptr_t list_at) {
    const uintptr_t base = BASE.load(std::memory_order_acquire);
    if (base == 0 || list_at == 0) return;
    List list(list_at);
    uint64_t reached = ALL_REACHED;
    bool lighting = false, p11 = false;
    const size_t lighting_added = part_d_in(REACHED.load(std::memory_order_relaxed) / ONE_FRAME + 1) ? 4 : 3;
    if (LIGHTING_PLACED && list.room(lighting_added) && list.parallel(1)) {
        const size_t j = list.find(base + LIGHTING, 1);
        // (Torch work that squats on other moon stays full belly.)
        if (j < list.count && place::read<uintptr_t>(list.entry(j)) == 0) {
            list.add_after(j, LIGHTING_ADDED, lighting_added, reinterpret_cast<uintptr_t>(&lighting_part));
            reached &= ~(PAST46 | A1_DONE | B_DONE);
            lighting = true;
        }
    }
    if (P11_PLACED && list.room(1) && list.parallel(P11_ID)) {
        const size_t j = list.find(base + P11, P11_ID);
        if (j < list.count) {
            // B has no wait of its own: it starts once A's is over.
            if (list.waits(j)) reached &= ~P11_READY;
            list.add_after(j, P11_ADDED, 1, reinterpret_cast<uintptr_t>(&p11_part));
            p11 = true;
        }
    }
    for (ListPhase& p : LISTS) {
        const size_t added = p.shares - 1;
        const size_t j = p.placed && list.room(added) && list.parallel(p.id) ? list.find(base + p.function, p.id) : list.count;
        const bool split = j < list.count;
        if (split) {
            if (list.waits(j)) reached &= ~p.ready;
            list.add_after(j, p.added, added, base + p.function);
        }
        p.now.store(split, std::memory_order_release);
    }
    REACHED.store((REACHED.load(std::memory_order_relaxed) / ONE_FRAME + 1) * ONE_FRAME | reached,
                  std::memory_order_release);
    REACHED.notify_all();
    LIGHTING_NOW.store(lighting, std::memory_order_release);
    P11_NOW.store(p11, std::memory_order_release);
#ifdef VICIOUS_DIAGNOSTICS
    if (lighting) LIGHT_SPLIT_FRAMES.fetch_add(1, std::memory_order_relaxed);
    if (p11) P11_SPLIT_FRAMES.fetch_add(1, std::memory_order_relaxed);
#endif
}

void frame_end() {
    LIGHTING_NOW.store(false, std::memory_order_release);
    P11_NOW.store(false, std::memory_order_release);
    for (ListPhase& p : LISTS) p.now.store(false, std::memory_order_release);
#ifdef VICIOUS_DIAGNOSTICS
    if (BASE.load(std::memory_order_acquire) == 0) return;
    const uint64_t frame = FRAMES.fetch_add(1, std::memory_order_relaxed) + 1;
    if (frame % LINE_EVERY != 0) return;
    if (CHECK) vicious_gpu_draw_cut_report();
    const auto took = [](size_t k) {
        const uint64_t runs = PART_RUNS[k].exchange(0, std::memory_order_relaxed);
        const uint64_t us = PART_US[k].exchange(0, std::memory_order_relaxed);
        return runs ? double(us) / double(runs) / 1000.0 : 0.0;
    };
    const auto per_frame = [](std::atomic<uint64_t>& us) {
        return double(us.exchange(0, std::memory_order_relaxed)) / 1000.0 / double(LINE_EVERY);
    };
    hle::log(Level::Info, TARGET,
             std::format("phase split: in the last {} frames lighting split in {} (each run: A1 {:.2f} ms, A2 {:.2f}, "
                         "B {:.2f}, C {:.2f}, D {:.2f}; B waited {:.2f} ms a frame, C {:.2f}), phase 11 in {} (A {:.2f} ms, B "
                         "{:.2f}); runs raised to time-critical {} (phase 78 {})",
                         LINE_EVERY, LIGHT_SPLIT_FRAMES.exchange(0, std::memory_order_relaxed), took(0), took(1),
                         took(2), took(3), took(4), per_frame(B_WAIT_US), per_frame(C_WAIT_US),
                         P11_SPLIT_FRAMES.exchange(0, std::memory_order_relaxed), took(5), took(6),
                         RAISED.exchange(0, std::memory_order_relaxed), RT_RUNS.exchange(0, std::memory_order_relaxed)));
#endif
}

Part part_of(uintptr_t phase, uintptr_t rva, uint32_t id) {
    if (ours(phase)) return PART_OF[(phase - of(PARTS[0])) / sizeof(Phase)];
    if (rva == LIGHTING) return LIGHTING_NOW.load(std::memory_order_acquire) ? Part::A1 : Part::Lighting;
    if (rva == P11) return P11_NOW.load(std::memory_order_acquire) ? Part::P11_A : Part::None;
    for (const ListPhase& p : LISTS)
        if (rva == p.function) return p.now.load(std::memory_order_acquire) ? p.first : Part::None;
    return rva == RT_PHASE && id == RT_PHASE_ID ? Part::RayTracing : Part::None;
}

bool may_start(Part part) {
    if (part == Part::C || part == Part::D) {
        const uint64_t needs = part == Part::C ? A1_DONE | PAST46 : A1_DONE | PAST46 | B_DONE;
        return (REACHED.load(std::memory_order_acquire) & needs) == needs;
    }
    if (part == Part::P11_B) return (REACHED.load(std::memory_order_acquire) & P11_READY) != 0;
    const ListPhase* const list = list_phase(part);
    return !list || part == list->first || (REACHED.load(std::memory_order_acquire) & list->ready) != 0;
}

namespace {

// This thread's own priority while it is raised, else NOT_RAISED. A raise is
// given up at the thread's next run that wants none: lowered at the end of
// the raised one, the thread could be put aside before the title's event for
// that run is set, and the render thread waits for it.
constexpr int NOT_RAISED = THREAD_PRIORITY_ERROR_RETURN;
thread_local int RAISED_FROM = NOT_RAISED;

void raise(bool on) {
    if (on == (RAISED_FROM != NOT_RAISED)) return;
    const HANDLE self = GetCurrentThread();
    if (!on) {
        SetThreadPriority(self, std::exchange(RAISED_FROM, NOT_RAISED));
        return;
    }
    const int own = GetThreadPriority(self);
    if (own != NOT_RAISED && own < BOOST_PRIORITY && SetThreadPriority(self, BOOST_PRIORITY)) RAISED_FROM = own;
}

}  // namespace

void run_begin(Part part) {
    const bool first = part == Part::Lighting || (part >= Part::A1 && part <= Part::B) || part == Part::RayTracing;
    raise(first);
    if (part == Part::None) return;
    PART = part;
    PART_FRAME = REACHED.load(std::memory_order_acquire) / ONE_FRAME;
    // The title's run of a phase starts once the phase's wait is over: phase
    // 11's first part lets its second on.
    if (part == Part::P11_A) reach(P11_READY);
    if (part == Part::P11_B) wait_for(P11_READY);
    if (part == Part::P11_A || part == Part::P11_B) return;
    if (const ListPhase* const list = list_phase(part)) {
        if (part == list->first) reach(list->ready);
        else wait_for(list->ready);
        return;
    }
    vicious_gpu_draw_defer_heap_pass(1);
#ifdef VICIOUS_DIAGNOSTICS
    if (RAISED_FROM != NOT_RAISED) RAISED.fetch_add(1, std::memory_order_relaxed);
    if (part == Part::RayTracing) RT_RUNS.fetch_add(1, std::memory_order_relaxed);
#endif
}

void run_end(Part part, [[maybe_unused]] uint64_t us) {
    if (part == Part::None) return;
    // Whatever way a part ended, the parts that wait on it go on.
    if (part == Part::A1) reach(A1_DONE);
    if (part == Part::A2) reach(PAST46);
    if (part == Part::B) reach(B_DONE);
    PART = Part::None;
#ifdef VICIOUS_DIAGNOSTICS
    if (CHECK) vicious_gpu_draw_cut_group(0);
    if (part <= Part::P11_B) {
        const size_t k = size_t(part) - size_t(Part::A1);
        PART_US[k].fetch_add(us, std::memory_order_relaxed);
        PART_RUNS[k].fetch_add(1, std::memory_order_relaxed);
    }
#endif
    if (part != Part::P11_A && part != Part::P11_B && !list_phase(part)) vicious_gpu_draw_defer_heap_pass(0);
}

}  // namespace vicious::app::phasesplit
