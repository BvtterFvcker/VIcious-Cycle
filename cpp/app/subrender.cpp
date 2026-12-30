// More recording threads than the title's build has: ten on a processor with
// 24 threads or more, eight on a smaller one, or what
// `VICIOUS_SUBRENDER_WORKERS` asks (6 to 10; 5 leaves the title as it is). An
// Intel Core Ultra with under 24 threads keeps the title's five by itself.
//
// The title records its parallel render phases on five threads, a count
// compiled into it: its per-thread data are static arrays of five (by the
// index byte in the thread's TLS block) or six (by index + flag, the render
// thread first), addressed from some four thousand instructions, and a
// setter called off those threads changes all six elements with code
// written out six times. What is done about each, before the title runs (the
// arrays first, the count last):
//
// 1. Every such array is moved to memory near the image with room behind it,
//    and every instruction that addresses it is aimed there
//    (vicious_loader_move_data, which finds them itself and refuses on a
//    count the build's table does not give). The first elements stay as they
//    are laid out, so the title's code for its own five is unchanged.
// 2. An added thread gets an index byte the build never used (the subrender
//    table's `added`), so its elements lie in that room, and the title's
//    indexed code serves it as written.
// 3. The setters that change "all six" are detoured to a thunk that runs each
//    again for every added element (cpp\loader\replay.cpp), from the first
//    start of the recording threads on.
// 4. What the title counts or encodes by thread: the count itself, the index
//    byte a thread is given, the waiter's tag in a task's budget word (the
//    thread's number, so it stays in four bits), the ranks that have a page
//    reservation, and the mask of slots its contexts take in the textures'
//    state records (a byte, so past eight threads it is kept here, SLOTS). A
//    record has two pointers for each of five such slots; an added thread's
//    are kept here, by the record's address (track_cell). Ten threads at most:
//    the index bytes the build never used are five, and with the render
//    thread's that is eleven of the title's twelve context places.
// 5. Arrays inside objects (the particle manager's, the async queue's events,
//    the render-phase objects' viewports): the object is made longer and the
//    added elements lie behind its end, or the array is used at its end.
//    Where the title builds or rewrites an array element by element, with
//    code written out for five, the added elements are done right after its
//    last (an after-call routine, cpp\loader\after.cpp): the same call, or a
//    copy of the last element where the title makes them alike.
//
// Async compute is turned off by the title's own switch: each recording
// thread would have a second context for it, and the title has twelve track
// slots for all its contexts (the render thread's and five threads' two each
// are eleven).
//
// What the twelve are (headless lookup 6 Dec, `re\notes\lookup-6dec-
// async-slots.md`): every context takes a context index from a 16-bit mask
// (title+0x75E7EB8, `FUN_145eb21b0`; freed by `FUN_1424751c0`), kept at
// context+0x12190 and used as the place in a 12-entry array of every
// texture's state record (+0x50, the epoch the context last touched it) and
// by some 460 other instructions; a second context takes an id 5 to 10 from a
// byte mask set to 0x3F (title+0x75E7C15, `FUN_141c2b790`), which names its
// timeline in the async queue object (six arrays of 0x210), its fence object
// (a table of eleven at title+0x68929D0) and the range test of the fence
// waits (ids 5 to 10). An empty mask is not refused: the index becomes -1 and
// the id 4 (a compute queue's). Eight recorders with async compute need 18
// indices and 9 ids: both masks overflow their types, so the growth is two
// allocators replaced and every table above made longer.
// `VICIOUS_ASYNC_COMPUTE=1` asks for it and, until that growth is in the
// table for this build, says what is missing and leaves async compute off.
//
// After the arrays are moved, a step that fails leaves the title's count at
// five: the moved arrays alone change nothing it does.
#include "app/subrender.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "app/place.h"
#include "app/title.h"
#include "app/jobwake.h"
#include "app/phaseorder.h"
#include "app/phasesplit.h"
#include "app/simsample.h"
#include "app/titlecpu.h"
#include "bridge/game.h"
#include "bridge/gpu.h"
#include "bridge/loader.h"
#include "core/readerslock.h"
#include "hle/common.h"
#include "hle/placement.h"

extern "C" {
void vicious_shadow_view_r12();
void vicious_shadow_view_r15();
void vicious_track_load_first();
void vicious_track_store_first();
void vicious_track_clear_second();
void vicious_track_load_second();
void vicious_track_store_second();
void vicious_track_clear_first();
}

namespace vicious::app::subrender {

namespace {

using hle::hex;
using hle::Level;

constexpr std::string_view TARGET = "app_subrender";

// The build's recording threads, and the elements it has by slot.
constexpr size_t BUILT = 5;
// The most there can be, and the pointers a state record needs for those the
// build does not have, two each.
constexpr size_t MOST = 10;
constexpr size_t CELLS = (MOST - BUILT) * 2;

// The free slots of the contexts in the textures' state records, a bit each.
// Mammoth cave have eight beds, bed list one small stone. Ten hunter come: big stone, keep in own cave.
std::atomic<uint32_t> SLOTS{0};

// For a context just made: the lowest free slot into it, as the title's code takes it.
constexpr size_t CONTEXT_SLOT = 0x12300;
void take_slot(uintptr_t context) {
    uint32_t free = SLOTS.load(std::memory_order_relaxed);
    while (!SLOTS.compare_exchange_weak(free, free & (free - 1), std::memory_order_acquire)) {
    }
    // None left: -1, the title's own mark of a context without one.
    put<int32_t>(context + CONTEXT_SLOT, free ? int32_t(std::countr_zero(free)) : -1);
}

void give_slot(int32_t slot) {
    if (slot >= 0 && slot < int32_t(MOST)) SLOTS.fetch_or(1u << slot, std::memory_order_release);
}

// Where the title does both: from the read of its byte to the store into the
// context, and the whole of the function that sets the bit again.
constexpr size_t TAKE_AT = 0x583645C, GIVE_AT = 0x2483AB0;
constexpr uint8_t TAKE_OLD[] = {
    0x8A, 0x0D, 0x1A, 0x77, 0xDA, 0x01, 0x89, 0xCA, 0x41, 0x89, 0xC8, 0x89, 0xC8, 0xF6, 0xDA, 0x20,
    0xCA, 0x41, 0x28, 0xD0, 0xF0, 0x44, 0x0F, 0xB0, 0x05, 0x03, 0x77, 0xDA, 0x01, 0x38, 0xC1, 0x89,
    0xC1, 0x75, 0xE3, 0x0F, 0xB6, 0xC2, 0xF3, 0x0F, 0xBD, 0xC8, 0xB8, 0x1F, 0x00, 0x00, 0x00, 0x29,
    0xC8, 0x89, 0x86, 0x00, 0x23, 0x01, 0x00};
constexpr uint8_t GIVE_OLD[] = {
    0x83, 0xF9, 0xFF, 0x74, 0x11, 0xB8, 0x01, 0x00, 0x00, 0x00, 0xC4, 0xE2, 0x71, 0xF7, 0xC0, 0xF0,
    0x08, 0x05, 0xB6, 0xA0, 0x15, 0x05, 0xC3};

using Subrender = vicious_game_subrender_subrender;
using Table = vicious_game_subrender_table;

struct Live {
    const Subrender* table = nullptr;
    size_t base = 0;
    // Where each of the table's arrays is now.
    std::vector<uintptr_t> homes;
    // The index bytes of the threads added.
    const uint8_t* added = nullptr;
    size_t added_count = 0;
};

Live LIVE;
std::atomic<bool> LIVE_SET{false};

const Live* live_or_null() { return LIVE_SET.load(std::memory_order_acquire) ? &LIVE : nullptr; }

// The element of an added thread (its number among the added ones, its index
// byte) in an array addressed by `by`.
size_t element(vicious_game_subrender_by by, size_t k, uint8_t index) {
    switch (by) {
        case VICIOUS_GAME_SUBRENDER_BY_SLOT:
            return size_t(index) + 1;
        case VICIOUS_GAME_SUBRENDER_BY_WORKER:
            return size_t(index);
        default:
            return BUILT + k;
    }
}

// The elements the build has in an array, and the elements it gets.
std::pair<size_t, size_t> elements(vicious_game_subrender_by by, uint8_t highest) {
    switch (by) {
        case VICIOUS_GAME_SUBRENDER_BY_SLOT:
            return {BUILT + 1, size_t(highest) + 2};
        case VICIOUS_GAME_SUBRENDER_BY_WORKER:
            return {BUILT, size_t(highest) + 1};
        default:
            return {BUILT, 16};
    }
}

// The bytes a moved array gets: every row where it is, and the last one as
// long as the highest element needs.
size_t room(const Table& t, uint8_t highest) {
    const auto [built, all] = elements(t.by, highest);
    return t.len - built * t.stride + all * t.stride;
}

// Calls `each` with the address of every added thread's element in every row
// of array `i`, and of the build's last element in that row.
template <class F>
void added_elements(const Live& live, size_t i, F each) {
    const Table& t = live.table->tables.ptr[i];
    const size_t built = elements(t.by, 0).first;
    for (size_t r = 0; r < t.rows.len; r++) {
        const size_t first = live.homes[i] + t.rows.ptr[r];
        for (size_t k = 0; k < live.added_count; k++)
            each(first + element(t.by, k, live.added[k]) * t.stride, first + (built - 1) * t.stride);
    }
}

uint8_t highest_added(const Subrender& s) {
    uint8_t highest = 0;
    for (size_t i = 0; i < s.added.len; i++) highest = std::max(highest, s.added.ptr[i]);
    return highest;
}

// The pointers a texture's state record would hold for the queue slots
// behind the build's five (two for each: `first_use_rec`, `worker_xrec`), by
// the record's address. A record's cells are never taken away: the title
// clears a record it allocates, and so are they then.
vicious::core::ReadersLock TRACK_LOCK;
std::unordered_map<size_t, std::atomic<uint64_t>*>& TRACK = *new std::unordered_map<size_t, std::atomic<uint64_t>*>();

// After the title cleared a record it just allocated (`entry`).
void track_made(uintptr_t entry, uintptr_t) {
    std::shared_lock l(TRACK_LOCK);
    if (auto e = TRACK.find(entry); e != TRACK.end())
        for (size_t i = 0; i < CELLS; i++) e->second[i].store(0, std::memory_order_relaxed);
}

// A view as the title keeps it (`rage_tex_view`): the texture at +8, the
// range of its last transition at +0x12, its descriptor at +0x18.
struct alignas(16) View {
    uint8_t bytes[32];
};

// `frame_run_render_phases` as it was, and the other detoured functions.
std::atomic<uintptr_t> RUN_PHASES{0};
std::atomic<uintptr_t> RESET{0};
std::atomic<uintptr_t> VIEWPORTS_CREATE{0};
std::atomic<uintptr_t> VIEWPORTS_REFRESH{0};
std::atomic<uintptr_t> PARTICLES{0};

using Four = uint64_t (*)(size_t, size_t, size_t, size_t);

std::once_flag FIRST_RUN;

// In place of `frame_run_render_phases(list)`, whose first call makes the
// recording threads: before that call, the added threads' elements of the
// arrays marked so become copies of the build's last one (which no thread has
// had for its own yet), their wait semaphores are made, and the setters start
// to run for them too.
uint64_t run_phases(size_t list, size_t b, size_t c, size_t d) {
    std::call_once(FIRST_RUN, [] {
        const Live* live = live_or_null();
        if (!live) return;
        const Subrender& s = *live->table;
        for (size_t i = 0; i < s.tables.len; i++) {
            const Table& t = s.tables.ptr[i];
            if (t.fill != VICIOUS_GAME_SUBRENDER_FILL_COPY) continue;
            // Elements of an array of ours, `stride` long each; no thread has
            // an added element's index yet.
            added_elements(*live, i, [&](size_t el, size_t last) {
                std::memcpy(reinterpret_cast<void*>(el), reinterpret_cast<const void*>(last), t.stride);
                for (size_t f = 0; f < t.fix.len; f++) {
                    const size_t pointer = el + t.fix.ptr[f];
                    const size_t value = get<size_t>(pointer);
                    if (value >= last && value - last < t.stride) put<size_t>(pointer, el + (value - last));
                }
            });
        }
        // The title's own maker of these semaphores, on its render thread; the
        // table of handles is ours, 16 long.
        const auto create = reinterpret_cast<size_t (*)(uint32_t)>(live->base + s.semaphore_create);
        added_elements(*live, s.wait_semaphores, [&](size_t el, size_t) { put<size_t>(el, create(0)); });
        vicious_loader_replay_for(live->added, live->added_count);
    });
    // A frame counted for the pipeline lookup cache.
    titlecpu::frame();
    // The render thread, for the thread sampler (cpp\app\simsample.cpp).
    simsample::render_tick();
    // ... and for its cores.
    vicious_gpu_core_role_tick(0);
    // The split phases' parts into the list (phasesplit.cpp).
    phasesplit::frame_begin(list);
    // The address the detour stored, of the function's moved start.
    jobwake::render_phases(true);
    simsample::render_phases(true);
    const uint64_t result = reinterpret_cast<Four>(RUN_PHASES.load(std::memory_order_acquire))(list, b, c, d);
    jobwake::render_phases(false);
    simsample::render_phases(false);
    phasesplit::frame_end();
    // The recording threads' wakes the phase order still holds go out.
    phaseorder::frame_end();
    return result;
}

// In place of the function that sets every element of an array to -1: the
// function, then the same for the added threads' elements.
uint64_t reset(size_t a, size_t b, size_t c, size_t d) {
    const uint64_t result = reinterpret_cast<Four>(RESET.load(std::memory_order_acquire))(a, b, c, d);
    if (const Live* live = live_or_null()) {
        const size_t i = live->table->reset.v1;
        const size_t stride = live->table->tables.ptr[i].stride;
        // Elements of an array of ours.
        added_elements(*live, i, [&](size_t el, size_t) { std::memset(reinterpret_cast<void*>(el), 0xFF, stride); });
    }
    return result;
}

// The function a direct call (`E8 rel32`) at `rva` names.
size_t callee_of(size_t base, const vicious_game_mips_call_site& call) {
    int32_t rel;
    std::memcpy(&rel, call.bytes + 1, 4);
    return base + call.rva + 5 + size_t(intptr_t(rel));
}

// After call `k` of `built`, whose rcx was `first`: the same for each added
// thread's element, which lies as far behind the build's last as its index
// says.
void built(uintptr_t first, uintptr_t k) {
    const Live* live = live_or_null();
    if (!live) return;
    const vicious_game_subrender_built& b = live->table->built.ptr[k];
    const size_t count = elements(b.by, 0).first;
    const size_t callee = callee_of(live->base, b.call);
    for (size_t r = 0; r < b.rows.len; r++) {
        const size_t last = first + size_t(b.rows.ptr[r]);
        for (size_t a = 0; a < live->added_count; a++) {
            const size_t el = element(b.by, a, live->added[a]);
            const size_t added = b.into.some ? live->homes[b.into.value] + el * b.stride
                                             : last + (el - (count - 1)) * b.stride;
            // An element of an array of ours, or of an object the title
            // allocated as long as `grown` says; the function is the one the
            // title's call names, which takes the element only.
            if (b.act == VICIOUS_GAME_SUBRENDER_ACT_CALL)
                reinterpret_cast<size_t (*)(size_t)>(callee)(added);
            else
                std::memcpy(reinterpret_cast<void*>(added), reinterpret_cast<const void*>(last), b.stride);
        }
    }
}

// The added threads' viewports of the table of seven: allocated if the
// build's last is and they are not, and its bytes.
void slot_viewports() {
    const Live* live = live_or_null();
    if (!live) return;
    const vicious_game_subrender_slot_viewports& v = live->table->slot_viewports;
    const size_t table = live->homes[v.table];
    // The table of ours, as long as the highest index needs; the title's
    // allocator, on a thread of the title's.
    const size_t last = get<size_t>(table + 8 * (BUILT + 1));
    if (last == 0) return;
    const auto allocate = reinterpret_cast<size_t (*)(size_t)>(live->base + v.allocate);
    for (size_t a = 0; a < live->added_count; a++) {
        const size_t index = live->added[a];
        // A thread's slot, and the one after it.
        for (const size_t entry : {index + 1, index + 2}) {
            size_t viewport = get<size_t>(table + 8 * entry);
            if (viewport == 0) {
                viewport = allocate(v.size);
                if (viewport == 0) continue;
            }
            std::memcpy(reinterpret_cast<void*>(viewport), reinterpret_cast<const void*>(last), v.size);
            put<size_t>(table + 8 * entry, viewport);
        }
    }
}

uint64_t viewports_create(size_t a, size_t b, size_t c, size_t d) {
    const uint64_t result = reinterpret_cast<Four>(VIEWPORTS_CREATE.load(std::memory_order_acquire))(a, b, c, d);
    slot_viewports();
    return result;
}

uint64_t viewports_refresh(size_t a, size_t b, size_t c, size_t d) {
    const uint64_t result = reinterpret_cast<Four>(VIEWPORTS_REFRESH.load(std::memory_order_acquire))(a, b, c, d);
    slot_viewports();
    return result;
}

size_t round_up(size_t x, size_t to) { return (x + to - 1) / to * to; }

struct ParticleArray {
    size_t at, bytes;
    uint8_t fill;
};

// The particle manager's three arrays at its end: (offset, bytes, fill), and
// the object's new size.
std::pair<std::array<ParticleArray, 3>, size_t> particle_arrays(const Subrender& s) {
    const size_t all = size_t(highest_added(s)) + 1;
    size_t at = s.particles.size;
    std::array<ParticleArray, 3> arrays{};
    for (size_t i = 0; i < 3; i++) {
        const size_t bytes = all * s.particles.arrays[i].v1;
        arrays[i] = {at, bytes, s.particles.arrays[i].v2};
        at += round_up(bytes, 8);
    }
    return {arrays, round_up(at, 16)};
}

// In place of the particle manager's constructor: the constructor, then the
// arrays at the object's end filled as it fills the build's.
size_t particles(size_t self, size_t b, size_t c, size_t d) {
    const size_t result = size_t(reinterpret_cast<Four>(PARTICLES.load(std::memory_order_acquire))(self, b, c, d));
    if (const Live* live = live_or_null()) {
        // The object is allocated as long as these arrays need.
        for (const ParticleArray& a : particle_arrays(*live->table).first)
            std::memset(reinterpret_cast<void*>(self + a.at), a.fill, a.bytes);
    }
    return result;
}

// The async queue's length with an event for every slot.
size_t async_queue_size(const Subrender& s) {
    return round_up(s.async_queue.events_at + (size_t(highest_added(s)) + 2) * 8, 16);
}

// In place of the call of the async queue's constructor: the call, then an
// event for every slot behind the build's six.
size_t async_queue(size_t self, size_t b, size_t c, size_t d) {
    const Live* live = live_or_null();
    if (!live) return 0;
    const vicious_game_subrender_async_queue& q = live->table->async_queue;
    // The constructor the title's call names, and its own maker of these
    // events; the object is allocated as long as the events need.
    const size_t result = size_t(reinterpret_cast<Four>(callee_of(live->base, q.construct))(self, b, c, d));
    const auto create = reinterpret_cast<size_t (*)()>(live->base + q.event_create);
    for (size_t slot = BUILT + 1; slot < (async_queue_size(*live->table) - q.events_at) / 8; slot++)
        put<size_t>(self + q.events_at + slot * 8, create());
    return result;
}

std::vector<uint8_t> bytes_of(vicious_game_slice_u8 s) { return std::vector<uint8_t>(s.ptr, s.ptr + s.len); }

// `mov byte [rax + flag], 1` as the title has it, then the index byte: the
// thread's number (sil) for the build's five, an added one's from `added`,
// which are consecutive.
std::vector<uint8_t> index_store_stub(const Subrender& s) {
    std::vector<uint8_t> stub = bytes_of(s.index_store.old);
    stub.insert(stub.end(), {0x40, 0x80, 0xFE, uint8_t(BUILT), 0x72, 0x04});  // cmp sil, 5; jb +4
    stub.insert(stub.end(), {0x40, 0x80, 0xC6, uint8_t(s.added.ptr[0] - BUILT)});  // add sil, first - 5
    stub.insert(stub.end(), {0x40, 0x88, 0xB0});  // mov [rax + index], sil
    const uint32_t index_at = uint32_t(s.index_at);
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&index_at);
    stub.insert(stub.end(), p, p + 4);
    stub.push_back(0xC3);
    return stub;
}

// `movzx r10d, byte [rax + index]` as the title has it, then the thread's
// number from an added thread's index byte.
std::vector<uint8_t> tag_stub(const Subrender& s) {
    std::vector<uint8_t> stub = bytes_of(s.tag_index.old);
    stub.insert(stub.end(), {0x41, 0x80, 0xFA, s.added.ptr[0], 0x72, 0x04});  // cmp r10b, first; jb +4
    stub.insert(stub.end(), {0x41, 0x83, 0xEA, uint8_t(s.added.ptr[0] - BUILT)});  // sub r10d, first - 5
    stub.push_back(0xC3);
    return stub;
}

// Whether a processor of this name with this many threads keeps the title's own
// count: an Intel Core Ultra with under 24 threads. It has few fast cores beside
// its slow ones, and on them more recording threads than the title has stood in
// each other's way for seconds.
constexpr bool keeps_built(std::string_view name, uint32_t threads) {
    return name.starts_with("Intel") && name.find("Core(TM) Ultra") != std::string_view::npos && threads < 24;
}
static_assert(keeps_built("Intel(R) Core(TM) Ultra 7 155H", 22));
static_assert(!keeps_built("Intel(R) Core(TM) Ultra 9 275HX", 24));
static_assert(!keeps_built("13th Gen Intel(R) Core(TM) i7-13700H", 20));
static_assert(!keeps_built("AMD Ryzen 9 8940HX with Radeon Graphics", 32));

// The recording threads to run, if more than the build's: what
// VICIOUS_SUBRENDER_WORKERS asks for, `most` at the most, else what the
// processor takes: ten with 24 threads or more, eight with fewer.
std::optional<size_t> asked(size_t most) {
    const std::optional<std::string> text = hle::env_trimmed("VICIOUS_SUBRENDER_WORKERS");
    if (!text) {
        const std::string name = hle::placement::processor_name();
        const uint32_t host = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        // Ten where there are threads to spare for them (measured on 32: the frame's middle 34 to 33 ms), else eight.
        if (host < 24) most = std::min<size_t>(most, 8);
        const bool keeps = keeps_built(name, host) || most <= BUILT;
        hle::log(Level::Info, TARGET,
                 "recording threads: " + name + ", " + std::to_string(host) + " threads: the title " +
                     (keeps ? "keeps its " + std::to_string(BUILT) : "gets " + std::to_string(most)));
        return keeps ? std::nullopt : std::optional<size_t>(most);
    }
    size_t n = 0;
    bool number = !text->empty() && text->size() <= 19;
    for (const char ch : *text) {
        if (ch < '0' || ch > '9') {
            number = false;
            break;
        }
        n = n * 10 + size_t(ch - '0');
    }
    if (number && n == BUILT) return std::nullopt;
    if (number && n >= BUILT + 1 && n <= most) return n;
    hle::log(Level::Warn, TARGET,
             "recording threads: VICIOUS_SUBRENDER_WORKERS=" + *text + " is not " + std::to_string(BUILT) + " to " +
                 std::to_string(most) + "; the title keeps its " + std::to_string(BUILT));
    return std::nullopt;
}

// A move's error as the loader names it.
std::string move_error_text(int32_t kind, const vicious_loader_move_error& e) {
    switch (kind) {
        case VICIOUS_LOADER_MOVE_HEADERS:
            return "the image's headers cannot be read";
        case VICIOUS_LOADER_MOVE_SITES:
            return "range " + std::to_string(e.range) + " (title+" + hex(e.at) + ") has " + std::to_string(e.count) +
                   " references in this image, not " + std::to_string(e.expected);
        case VICIOUS_LOADER_MOVE_POINTER:
            return "an absolute pointer at title+" + hex(e.at) + " points into range " + std::to_string(e.range);
        case VICIOUS_LOADER_MOVE_IMAGE_RELATIVE:
            return "the operand at title+" + hex(e.at) + " may address range " + std::to_string(e.range) +
                   " from the image base";
        case VICIOUS_LOADER_MOVE_EXTRA:
            return "the instruction at title+" + hex(e.at) + " named for range " + std::to_string(e.range) +
                   " has no RIP-relative operand";
        case VICIOUS_LOADER_MOVE_NO_ROOM:
            return "no room near the image for " + hex(e.bytes) + " bytes";
        case VICIOUS_LOADER_MOVE_REACH:
            return "the block of ours is out of reach of the reference at title+" + hex(e.at);
        default:
            return "the code at title+" + hex(e.at) + " cannot be made writable";
    }
}

// The call at `target` runs as it is, then `after`(its first argument,
// `cookie`); empty, or why not.
std::string call_after(uintptr_t target, const uint8_t (&old)[5], void (*after)(uintptr_t, uintptr_t),
                       uintptr_t cookie) {
    uintptr_t stub = 0;
    if (vicious_loader_after_stub_c(target, old, after, cookie, &stub) != 0) return hle::detour_error_text(VICIOUS_LOADER_DETOUR_NO_ROOM, target);
    return place::call(target, old, stub);
}

// Steps 3 to 5, the count last: with any of them missing the title keeps its
// five threads. Ok: the setters replayed; else the error's text.
std::pair<size_t, std::string> place_threads(const Subrender& s, size_t base, uint32_t tls, size_t threads) {
    // Every call below: the table is for this exact image (its hash), mapped
    // at `base`; each patch compares the bytes it replaces, each detour
    // decodes the function it is placed in, and no title code runs yet.
    std::string error;
    const auto patch = [&](const char* what, size_t rva, place::Code old, place::Code now) {
        const std::string why = place::patch(base + rva, old, now);
        if (!why.empty()) error = place::at_text(what, rva) + " not patched: " + why;
        return why.empty();
    };
    const auto with_last = [](const vicious_game_subrender_site& site, const uint8_t* last, size_t n) {
        std::vector<uint8_t> now(site.old.ptr, site.old.ptr + site.old.len);
        std::memcpy(now.data() + now.size() - n, last, n);
        return now;
    };
    const auto patch_last = [&](const char* what, const vicious_game_subrender_site& site, const uint8_t* last,
                                size_t n) {
        const std::vector<uint8_t> now = with_last(site, last, n);
        return patch(what, site.rva, {site.old.ptr, site.old.len}, now);
    };
    const auto ends = [&](const std::vector<size_t>& starts, std::vector<std::pair<uintptr_t, uintptr_t>>& out) {
        std::vector<uint32_t> rvas(starts.size()), found_ends(starts.size());
        std::vector<uint8_t> found(starts.size());
        for (size_t i = 0; i < starts.size(); i++) rvas[i] = uint32_t(starts[i]);
        vicious_loader_function_ends(base, rvas.data(), rvas.size(), found_ends.data(), found.data());
        out.clear();
        for (size_t i = 0; i < starts.size(); i++) {
            if (found[i] == 0) {
                error = "title+" + hex(starts[i]) + " is no function of the image";
                return false;
            }
            out.emplace_back(base + starts[i], base + found_ends[i]);
        }
        return true;
    };
    const auto detour = [&](const char* what, size_t rva, place::Hook hook, std::atomic<uintptr_t>& original) {
        std::vector<std::pair<uintptr_t, uintptr_t>> range;
        if (!ends({rva}, range)) return false;
        const std::string why = place::detour_within(range[0].first, range[0].second, hook, original);
        if (!why.empty()) error = place::at_text(what, rva) + " not placed: " + why;
        return why.empty();
    };
    const auto u32_bytes = [](uint32_t v) {
        std::array<uint8_t, 4> out{};
        std::memcpy(out.data(), &v, 4);
        return out;
    };

    // 3. The setters.
    vicious_loader_replay_bytes(tls, s.flag_at, s.index_at);
    const Live* live = live_or_null();
    const uintptr_t dirty = live ? live->homes[s.dirty_words] : 0;
    const Table& dirty_table = s.tables.ptr[s.dirty_words];
    const uintptr_t rows[3] = {dirty + dirty_table.rows.ptr[0], dirty + dirty_table.rows.ptr[1],
                               dirty + dirty_table.rows.ptr[2]};
    vicious_loader_replay_dirty(rows);
    std::vector<size_t> starts;
    for (size_t i = 0; i < s.replay.len; i++) starts.push_back(s.replay.ptr[i].v0);
    std::vector<std::pair<uintptr_t, uintptr_t>> found;
    if (!ends(starts, found)) return {0, error};
    std::vector<vicious_loader_replay_function> functions;
    for (size_t i = 0; i < found.size(); i++) functions.push_back({found[i].first, found[i].second, s.replay.ptr[i].v1});
    std::vector<vicious_loader_replay_failure> failures(functions.size());
    const size_t n = vicious_loader_replay_install(functions.data(), functions.size(), failures.data());
    std::vector<vicious_loader_replay_failure> failed;
    for (size_t i = 0; i < std::min(n, failures.size()); i++)
        if (failures[i].code != 0) failed.push_back(failures[i]);
    if (!failed.empty())
        return {0, std::to_string(failed.size()) + " of " + std::to_string(s.replay.len) +
                       " setters not detoured, the first at " + hex(failed[0].target) + ": " +
                       hle::detour_error_text(failed[0].code, failed[0].value)};

    // 5. Arrays inside objects, and elements the title constructs.
    const vicious_game_subrender_particles& p = s.particles;
    const auto [arrays, particle_size] = particle_arrays(s);
    const auto psize = u32_bytes(uint32_t(particle_size));
    if (!patch_last("the particle manager's size", p.alloc, psize.data(), 4)) return {0, error};
    if (!patch_last("the particle manager's size", p.free, psize.data(), 4)) return {0, error};
    if (!detour("the particle manager's constructor", p.constructor, reinterpret_cast<uintptr_t>(&particles), PARTICLES))
        return {0, error};
    for (size_t i = 0; i < p.uses.len; i++) {
        const size_t rva = p.uses.ptr[i].v0, array = p.uses.ptr[i].v1;
        const auto old = u32_bytes(uint32_t(p.arrays[array].v0));
        const auto now = u32_bytes(uint32_t(arrays[array].at));
        if (!patch("a particle array's offset", rva, old, now)) return {0, error};
    }
    const vicious_game_subrender_async_queue& q = s.async_queue;
    const auto qsize = u32_bytes(uint32_t(async_queue_size(s)));
    if (!patch_last("the async queue's size", q.alloc, qsize.data(), 4)) return {0, error};
    if (!patch_last("the async queue's size", q.free, qsize.data(), 4)) return {0, error};
    if (const std::string why = place::call(base, q.construct, &async_queue); !why.empty())
        return {0, "the async queue's constructor call not replaced: " + why};
    for (size_t k = 0; k < s.built.len; k++) {
        const auto& call = s.built.ptr[k].call;
        const std::string why = call_after(base + call.rva, call.bytes, &built, k);
        if (!why.empty()) return {0, place::at_text("the call", call.rva) + " not replaced: " + why};
    }
    for (size_t i = 0; i < s.grown.len; i++) {
        const auto size = u32_bytes(s.grown.ptr[i].v1);
        if (!patch_last("an object's size", s.grown.ptr[i].v0, size.data(), 4)) return {0, error};
    }
    if (!detour("the slot viewports' maker", s.slot_viewports.create, reinterpret_cast<uintptr_t>(&viewports_create),
                VIEWPORTS_CREATE))
        return {0, error};
    if (!detour("the slot viewports' refresh", s.slot_viewports.refresh,
                reinterpret_cast<uintptr_t>(&viewports_refresh), VIEWPORTS_REFRESH))
        return {0, error};
    if (!detour("the reset of an array", s.reset.v0, reinterpret_cast<uintptr_t>(&reset), RESET)) return {0, error};

    // 4. Counted or encoded by thread.
    const auto stub_at = [&](const vicious_game_subrender_site& site, const std::vector<uint8_t>& stub,
                             const char* what) {
        const std::string why = place::stub(base + site.rva, {site.old.ptr, site.old.len}, stub);
        if (!why.empty()) error = place::at_text(what, site.rva) + " not patched: " + why;
        return why.empty();
    };
    if (!stub_at(s.tag_index, tag_stub(s), "the waiter's tag")) return {0, error};
    if (!stub_at(s.index_store, index_store_stub(s), "the index byte's store")) return {0, error};
    // Every rank the table of ours has an entry for; the title fills as many
    // as it has threads and the rest stay 0, which is what a rank without an
    // entry gets.
    const uint8_t rank = uint8_t(BUILT + s.added.len - 1);
    for (const vicious_game_subrender_site& bound : s.rank_bounds)
        if (!patch_last("a rank bound", bound, &rank, 1)) return {0, error};
    // `jmp [rip]` and the routine's address: the title's call of the stub goes
    // on into the routine, which returns to the title.
    const auto jump_to = [](void (*routine)()) {
        std::vector<uint8_t> stub = {0xFF, 0x25, 0, 0, 0, 0};
        const uint64_t address = reinterpret_cast<uint64_t>(routine);
        const uint8_t* a = reinterpret_cast<const uint8_t*>(&address);
        stub.insert(stub.end(), a, a + 8);
        return stub;
    };
    void (*const routines[6])() = {vicious_track_load_first,  vicious_track_store_first, vicious_track_clear_second,
                                   vicious_track_load_second, vicious_track_store_second, vicious_track_clear_first};
    for (size_t i = 0; i < 6; i++)
        if (!stub_at(s.track_slots[i], jump_to(routines[i]), "a state record's slot")) return {0, error};
    void (*const views[2])() = {vicious_shadow_view_r12, vicious_shadow_view_r15};
    for (size_t i = 0; i < 2; i++)
        if (!stub_at(s.shadow_views[i], jump_to(views[i]), "a shadow map's view")) return {0, error};
    if (const std::string why = call_after(base + s.track_made.rva, s.track_made.bytes, &track_made, 0); !why.empty())
        return {0, place::at_text("the state record's clearing", s.track_made.rva) + " not replaced: " + why};
    const uint8_t mask = uint8_t((1u << std::min<size_t>(threads, 8)) - 1);
    if (!patch_last("the contexts' slot mask", s.context_slots, &mask, 1)) return {0, error};
    if (threads > 8) {
        // Past a byte: the title's taking of a slot, and its giving back, go to ours.
        SLOTS.store((1u << threads) - 1, std::memory_order_relaxed);
        const auto to = [](std::vector<uint8_t> code, uintptr_t routine, std::initializer_list<uint8_t> go, size_t len) {
            code.insert(code.end(), {0x48, 0xB8});  // mov rax, routine
            const uint8_t* a = reinterpret_cast<const uint8_t*>(&routine);
            code.insert(code.end(), a, a + 8);
            code.insert(code.end(), go);
            code.resize(len, 0x90);
            return code;
        };
        // The context in rsi; the stack is as a call wants it, and the code behind reads none of the registers a call
        // may change.
        const std::vector<uint8_t> take =
            to({0x48, 0x89, 0xF1}, reinterpret_cast<uintptr_t>(&take_slot), {0xFF, 0xD0}, sizeof TAKE_OLD);
        if (!patch("a context's slot", TAKE_AT, {TAKE_OLD, sizeof TAKE_OLD}, take)) return {0, error};
        const std::vector<uint8_t> give =
            to({}, reinterpret_cast<uintptr_t>(&give_slot), {0xFF, 0xE0}, sizeof GIVE_OLD);
        if (!patch("a context's slot given back", GIVE_AT, {GIVE_OLD, sizeof GIVE_OLD}, give)) return {0, error};
    }
    if (!detour("frame_run_render_phases", s.run_phases, reinterpret_cast<uintptr_t>(&run_phases), RUN_PHASES))
        return {0, error};
    if (hle::env_trimmed("VICIOUS_ASYNC_COMPUTE").value_or("") == "1") {
        // The growth the eight recorders' contexts need is not in the table
        // for this build (module notes): what keeps async compute on would
        // hand out index -1 and id 4.
        hle::log(Level::Warn, TARGET,
                 "async compute: VICIOUS_ASYNC_COMPUTE=1 with " + std::to_string(threads) + " recorders needs " +
                     std::to_string(2 * (threads + 1)) +
                     " context indices (the title has 12, a 16-bit mask) and " + std::to_string(threads + 1) +
                     " second-context ids (the title has 6, ids 5-10 of a byte mask); the growth (both allocators, "
                     "the state records' epoch array, the async queue's timelines, the fence table and its range "
                     "test) is not in place for this build: async compute stays off");
    }
    const uint8_t off = 0;
    if (!patch_last("async compute's switch", s.async_compute, &off, 1)) return {0, error};
    const auto count = u32_bytes(uint32_t(threads));
    if (!patch_last("the count", s.count, count.data(), 4)) return {0, error};
    return {s.replay.len, std::string()};
}

std::string index_list(const uint8_t* bytes, size_t n) {
    std::string out = "[";
    for (size_t i = 0; i < n; i++) {
        if (i) out += ", ";
        out += std::to_string(bytes[i]);
    }
    return out + "]";
}

void threads(std::string_view blake3_hex, size_t base) {
    const bool async = vicious_hle_options_async_at_start() != 0;
    const vicious_game_hooks_hooks* h = hooks_for(blake3_hex);
    const Subrender* table = h ? h->subrender : nullptr;
    if (!table) {
        hle::log(Level::Warn, TARGET,
                 "hook: none for this build (recording threads); the title keeps its " + std::to_string(BUILT));
        return;
    }
    const Subrender& s = *table;
    // Past eight, the code that takes and gives back a slot is changed too.
    const size_t most = std::min<size_t>(BUILT + std::min<size_t>(s.added.len, VICIOUS_LOADER_MAX_ADDED),
                                         place::same(base + TAKE_AT, TAKE_OLD) && place::same(base + GIVE_AT, GIVE_OLD) ? MOST : 8);
    const std::optional<size_t> asked_for = asked(most);
    if (!asked_for) return;
    const size_t threads = *asked_for;
    const size_t added_count = threads - BUILT;
    const uint32_t tls = vicious_loader_title_tls_index();
    if (tls == UINT32_MAX) {
        hle::log(Level::Warn, TARGET,
                 "recording threads: the title's TLS index is not known; the title keeps its " + std::to_string(BUILT));
        return;
    }
    const uint8_t highest = highest_added(s);

    // 1. The arrays.
    std::vector<vicious_loader_moved> moved;
    for (size_t i = 0; i < s.tables.len; i++) {
        const Table& t = s.tables.ptr[i];
        vicious_loader_moved m{};
        m.rva = uint32_t(t.rva);
        m.len = uint32_t(t.len);
        m.room = uint32_t(room(t, highest));
        m.sites = t.sites;
        m.extra = t.extra.ptr;
        m.extra_count = t.extra.len;
        // (offset, value) pairs, as two 32-bit words each.
        m.fields = reinterpret_cast<const uint32_t*>(t.fields.ptr);
        m.field_count = t.fields.len;
        moved.push_back(m);
    }
    std::vector<uintptr_t> homes(moved.size());
    vicious_loader_move_error e{};
    // The table is for this exact image (its hash), mapped at `base`; no
    // title code has run and no hook is placed.
    if (const int32_t kind = vicious_loader_move_data(base, moved.data(), moved.size(), homes.data(), &e); kind != 0) {
        hle::log(Level::Warn, TARGET,
                 "recording threads: the title's arrays not moved: " + move_error_text(kind, e) +
                     "; the title keeps its " + std::to_string(BUILT));
        return;
    }
    uint32_t sites = 0;
    for (size_t i = 0; i < s.tables.len; i++) sites += s.tables.ptr[i].sites;
    hle::log(Level::Debug, TARGET,
             "hook: recording threads: " + std::to_string(s.tables.len) + " arrays moved, " + std::to_string(sites) +
                 " instructions aimed at them");
    LIVE.table = &s;
    LIVE.base = base;
    LIVE.homes = std::move(homes);
    LIVE.added = s.added.ptr;
    LIVE.added_count = added_count;
    LIVE_SET.store(true, std::memory_order_release);
    const Live& live = LIVE;
    for (size_t i = 0; i < s.tables.len; i++) {
        const Table& t = s.tables.ptr[i];
        if (t.fill == VICIOUS_GAME_SUBRENDER_FILL_ONES)
            // Elements of an array of ours.
            added_elements(live, i, [&](size_t el, size_t) { std::memset(reinterpret_cast<void*>(el), 0xFF, t.stride); });
    }

    const auto [replayed, error] = place_threads(s, base, tls, threads);
    if (error.empty()) {
        vicious_hle_options_recorders(threads);
        hle::log(Level::Info, TARGET,
                 "recording threads: " + std::to_string(threads) + " (index bytes " +
                     index_list(s.added.ptr, added_count) + " for the added ones), " + std::to_string(replayed) +
                     " setters reach each; " +
                     (async ? "the title's asynchronous compute, on in its settings, switched off for them"
                            : "the title's asynchronous compute off from the start"));
        // With the frame hook in place: the render phases taken longest first.
        phaseorder::install(base, threads);
    } else
        hle::log(Level::Warn, TARGET, "recording threads: " + error + "; the title keeps its " + std::to_string(BUILT));
}

}  // namespace

void recording_threads(std::string_view blake3_hex, size_t base) {
    threads(blake3_hex, base);
}

}  // namespace vicious::app::subrender

using namespace vicious::app;

// Where record `entry` keeps pointer `kind` (0, 1) of queue slot `slot` (5 to
// 9): for vicious_track_cell (subrender.asm).
extern "C" uintptr_t vicious_app_track_cell_of(size_t entry, size_t slot, size_t kind) {
    using namespace vicious::app::subrender;
    const size_t at = std::min<size_t>((slot - 5) * 2 + kind, CELLS - 1);
    // The cells this thread found last, by a few bits of the record's address:
    // a record's cells stay where they are for the run, so what is here never
    // goes stale and the lock, which every added thread's texture transition
    // took twice over, is only for a record new to the thread.
    struct Found {
        size_t entry;
        std::atomic<uint64_t>* cells;
    };
    constexpr size_t FOUND = 1024;
    static thread_local Found* t_found = nullptr;
    if (!t_found) t_found = new Found[FOUND]{};
    Found& found = t_found[(entry * 0x9E37'79B9'7F4A'7C15ull) >> 54];
    if (found.entry == entry && found.cells) return reinterpret_cast<uintptr_t>(&found.cells[at]);
    std::atomic<uint64_t>* cells = nullptr;
    {
        std::shared_lock l(TRACK_LOCK);
        if (auto e = TRACK.find(entry); e != TRACK.end()) cells = e->second;
    }
    if (!cells) {
        std::unique_lock l(TRACK_LOCK);
        auto [e, made] = TRACK.try_emplace(entry, nullptr);
        if (made) e->second = new std::atomic<uint64_t>[CELLS]{};
        cells = e->second;
    }
    found = {entry, cells};
    return reinterpret_cast<uintptr_t>(&cells[at]);
}

// The view of target `index` of the row at `row` for the thread whose index
// byte is `scaled / 16`: for vicious_shadow_view (subrender.asm). The title's
// five views of a target differ in nothing but the range each thread writes
// before it uses its own (they have one descriptor), and a use begins and
// ends within one call on one thread: an added thread's is the thread's own
// copy of the first thread's, taken again at every use so that it follows the
// title's making the views anew.
extern "C" uintptr_t vicious_app_shadow_view_of(size_t row, size_t, size_t index) {
    using namespace vicious::app::subrender;
    // A place of its own for every target, as several may be in use at once;
    // past these the oldest place of the target's run is taken again.
    struct Copy {
        size_t row = 0, index = 0;
        View view{};
    };
    constexpr size_t COPIES = 64, RUN = 8;
    static thread_local Copy* t_copies = nullptr;
    if (!t_copies) t_copies = new Copy[COPIES + RUN]{};
    Copy* const run = t_copies + (((row >> 3) + index) * 0x9E37'79B9'7F4A'7C15ull >> 58);
    Copy* own = run;
    while (own != run + RUN && own->row != 0 && (own->row != row || own->index != index)) own++;
    if (own == run + RUN) {
        static thread_local size_t t_next = 0;
        own = run + t_next++ % RUN;
    }
    own->row = row;
    own->index = index;
    const size_t first = get<size_t>(get<size_t>(row) + index * 8);
    std::memcpy(&own->view, reinterpret_cast<const void*>(first), sizeof own->view);
    return reinterpret_cast<uintptr_t>(&own->view);
}
