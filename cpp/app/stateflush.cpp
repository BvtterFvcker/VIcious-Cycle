// The title's state flushes, ours: what a draw or a dispatch has changed of
// its root parameters goes to the command list in one call.
//
// The title keeps a context for each recording thread: the views bound to
// each of 2,048 slots, and bits for what changed since the last draw and the
// last dispatch. Ahead of each it brings the command list up to date. Three
// functions do the root parameters: a draw's (its pipeline and fixed state
// are the title's own function's, which calls this one), a dispatch's on the
// same list, and a dispatch's on the compute queue. For each of the
// program's four view tables that changed, the title's takes room in its
// descriptor heap, copies the 32-byte record of every view the table's
// layout names there, and binds the table's address: some 10,000 tables of
// 100,000 records a frame, which the layer then had to hear of, find by
// their address and read back.
//
// Ours hand over where the records are, with the pipeline, the root views
// and the constants (`vicious_gpu_list_flush`); no table is written. What
// the title keeps for its later flushes is kept as it does, but that a
// table's last address is OURS for one handed over so.
#include "app/stateflush.h"

#include <atomic>
#include <bit>
#include <cstring>
#include <iterator>
#include <memory>
#include <string>

#include "app/place.h"
#include "app/title.h"
#include "bridge/gputitlelist.h"
#include "hle/common.h"

namespace vicious::app::stateflush {

namespace {

using hle::Level;
using Entry = vicious_gpu_flush_entry;

constexpr std::string_view TARGET = "vicious::stateflush";
constexpr uint8_t NO_PARAMETER = 0xFF;
constexpr size_t OURS = 1;

// ---- the title's data ----

// The root parameters a program names: its view tables' layouts and
// parameters, then for the constants, the shader resource views and the
// unordered access views the first parameter and how many.
struct Roots {
    size_t layouts[4];
    uint8_t tables[4];
    uint8_t other[2];
    uint8_t constants, constants_n, shader, shader_n, storing, storing_n;
};
static_assert(offsetof(Roots, storing_n) == 0x2B);
constexpr size_t ROOTS_OF_DRAW = 0x30, ROOTS_OF_PROGRAM = 0xE8;
constexpr size_t PROGRAM = 0x10, PROGRAM_KIND = 0x50, ROOT_SIGNATURE = 0x118, PIPELINE = 0x120;
// A program whose pipeline is set by others.
constexpr uint64_t KIND_MASK = 0x0300'0000'0000'0000, KIND_LEFT = 0x0200'0000'0000'0000;

// A table's layout: its slots, the shader resource views, unordered access
// views and constants in it, and a word for each: the context's slot (bits 0
// to 10), which null view stands for an empty one (12, 13 and 15), the
// table's slot (16 to 25).
constexpr size_t LAYOUT_COUNT = 8, LAYOUT_SHADER = 0xB, LAYOUT_STORING = 0xD, LAYOUT_CONSTANTS = 0xF, LAYOUT_WORDS = 0x18;
// The context's slots by kind, and the sizes of the bytes written in line at
// a slot in place of a view (0 none).
constexpr size_t SHADER = 0x40, STORING = 0x39C0, CONSTANTS = 0x5540, SHADER_SIZES = 0x6200, CONSTANTS_SIZES = 0x70C0;
// Where a view's object keeps the address of its record.
constexpr size_t VIEW_RECORD = 0x18, CONSTANTS_RECORD = 0x38;
// The null views' records (addresses in the image).
constexpr uintptr_t NO_SHADER = 0x75E'7540, NO_STORING = 0x75E'7570, NO_CONSTANTS = 0x75E'7598;

// Bits of a context's changes: table i at BIT_TABLE << i, all bound tables
// again, the shader resource views, unordered access views and constants.
constexpr uint32_t BIT_TABLE = 0x1011;
constexpr uint64_t BIT_SHADER = 1ull << 0x24, BIT_STORING = 1ull << 0x25, BIT_CONSTANTS = 1ull << 0x26;
constexpr uint8_t ROOTS_CHANGED = 0x70;  // the last three, of the bits' fifth byte
constexpr uint64_t DRAWS_CHANGED = 0x3FF'FFFD'FFFF;

// One of the three flushes: where its context keeps what, and the title's
// functions it goes on calling. `block` holds the queue's open list at
// LIST; the tables' ready addresses and the last ones bound; the root views
// and the constants.
struct Flush {
    uint32_t compute;
    size_t block, ready, last, shader, storing, constants;
    uint64_t again;
    uintptr_t open, barriers, make_shader, make_constants;
};
constexpr size_t LIST = 0x48;
constexpr Flush DRAW{0,         0x12780,    0x32160,    0x32180,    0xDA40,    0xDA80,
                     0x47A48,   1ull << 16, 0x18'8430,  0x4E3'4010, 0x4D9'F1F0, 0x4D9'F500};
constexpr Flush DISPATCH{1,         0x12780,    0x32160,    0x479E0,    0xDAC0,    0xDB00,
                         0x475A0,   1ull << 17, 0x18'8430,  0x4E3'4010, 0x4D9'F1F0, 0x4D9'F500};
constexpr Flush QUEUE{1,         0x12300,    0x31CE0,    0x31D00,    0xDAC0,    0xDB00,
                      0x47120,   1ull << 17, 0x247'4A90, 0x4DA'6190, 0x4EE'CB20, 0x4EE'CB30};

uintptr_t BASE = 0;

template <class R, class... A>
R title(uintptr_t rva, A... a) {
    return reinterpret_cast<R (*)(A...)>(BASE + rva)(a...);
}

// The queue's command list, opened by the title's function if none is.
template <const Flush& F>
size_t open_list(size_t context) {
    if (const size_t list = get<size_t>(context + F.block + LIST)) return list;
    title<void>(F.open, context + F.block);
    return get<size_t>(context + F.block + LIST);
}

// Room for what a flush hands over: the most views its tables' layouts can
// count.
constexpr size_t TABLE_MOST = 3 * 255;
Entry* entry_room() {
    static thread_local const std::unique_ptr<Entry[]> room = std::make_unique<Entry[]>(4 * TABLE_MOST);
    return room.get();
}

// Where the records of a table of `layout` are, of the views bound now, in
// the layout's order. Bytes written in line at a slot are made a view first,
// by the title's function and once.
template <const Flush& F>
uint32_t records_of(size_t context, size_t layout, uint32_t count, Entry* into) {
    size_t word_at = layout + LAYOUT_WORDS;
    uint32_t n = 0;
    const auto run = [&](size_t many_at, uint32_t kind, size_t slots, size_t sizes, uintptr_t make, size_t record_at,
                         uintptr_t none) {
        for (uint32_t left = get<uint8_t>(layout + many_at); left != 0; left--, word_at += 4) {
            const uint32_t word = get<uint32_t>(word_at);
            const size_t slot = word & 0x7FF, at = context + slots + 8 * slot;
            if (sizes != 0) {
                if (const uint16_t size = get<uint16_t>(context + sizes + 2 * slot)) {
                    put<uint16_t>(context + sizes + 2 * slot, 0);
                    put(at, title<size_t>(make, context, slot, get<size_t>(at), size_t(size)));
                }
            }
            const size_t object = get<size_t>(at);
            const size_t which = kind == 2 ? 0 : word & 0x8000 ? 4 : word >> 12 & 3;
            const uint32_t k = word >> 16 & 0x3FF;
            if (k < count) into[n++] = {get<size_t>(object ? object + record_at : BASE + none + 8 * which), k | kind << 16, 0};
        }
    };
    run(LAYOUT_SHADER, 0, SHADER, SHADER_SIZES, F.make_shader, VIEW_RECORD, NO_SHADER);
    run(LAYOUT_STORING, 1, STORING, 0, 0, VIEW_RECORD, NO_STORING);
    run(LAYOUT_CONSTANTS, 2, CONSTANTS, CONSTANTS_SIZES, F.make_constants, CONSTANTS_RECORD, NO_CONSTANTS);
    return n;
}

// The program's root parameters whose bits are set (`bits()`: as they are
// now, since a view made on the way may set more), and its pipeline if it
// is another, to `list`.
template <const Flush& F, class Bits>
void hand_over(size_t context, size_t list, size_t roots_at, size_t pipeline, Bits&& bits) {
    const Roots& roots = *reinterpret_cast<const Roots*>(roots_at);
    vicious_gpu_flush_table tables[4];
    vicious_gpu_flush flush{};
    flush.compute = F.compute;
    flush.pipeline = reinterpret_cast<const void*>(pipeline);
    flush.tables = tables;
    Entry* into = entry_room();
    for (uint32_t i = 0; i < 4; i++) {
        if (roots.tables[i] == NO_PARAMETER) continue;
        const uint64_t now = bits();
        const size_t last_at = context + F.last + 8 * i, last = get<size_t>(last_at);
        vicious_gpu_flush_table& table = tables[flush.tables_n];
        table = {roots.tables[i], i, 0, 0, 0, 0, nullptr, 0, 0};
        if ((uint32_t(now >> i) & BIT_TABLE) != 0 || last == 0) {
            const size_t ready = get<size_t>(context + F.ready + 8 * i);
            if (ready == 0) {
                table.layout = roots.layouts[i];
                table.count = get<uint16_t>(table.layout + LAYOUT_COUNT);
                if (table.count == 0 && !F.compute) continue;
                table.entries = into;
                table.n = records_of<F>(context, table.layout, table.count, into);
                into += table.n;
            }
            table.address = ready;
            put(last_at, ready != 0 ? ready : OURS);
        } else if ((now & F.again) != 0) {
            if (last == OURS)
                table.again = 1;
            else
                table.address = last;
        } else {
            continue;
        }
        flush.tables_n++;
    }
    const uint64_t now = bits();
    if ((now & BIT_SHADER) != 0) {
        flush.shader_views = reinterpret_cast<const uint64_t*>(context + F.shader);
        flush.shader_first = roots.shader;
        flush.shader_n = roots.shader_n;
    }
    if ((now & BIT_STORING) != 0) {
        flush.storing_views = reinterpret_cast<const uint64_t*>(context + F.storing);
        flush.storing_first = roots.storing;
        flush.storing_n = roots.storing_n;
    }
    if ((now & BIT_CONSTANTS) != 0) {
        flush.constants = reinterpret_cast<const uint32_t*>(context + F.constants);
        flush.constants_parameter = roots.constants;
        flush.constants_n = roots.constants_n;
    }
    if (flush.pipeline || flush.tables_n + flush.shader_n + flush.storing_n + flush.constants_n != 0)
        vicious_gpu_list_flush(reinterpret_cast<const void*>(list), &flush);
}

// ---- the three functions ----

constexpr size_t DRAW_LAYOUT = 0x12328;

void draw_flush(size_t context, uint64_t bits) {
    const size_t layout = get<size_t>(context + DRAW_LAYOUT);
    const size_t list = open_list<DRAW>(context);
    hand_over<DRAW>(context, list, layout + ROOTS_OF_DRAW, 0, [bits] { return bits; });
}

// The dispatches' parts of a context: the pipeline and root signature last
// set, and the bits.
struct Dispatches {
    size_t pipeline, signature, bits;
};
constexpr Dispatches ON_DRAWS{0x32148, 0x32150, 0x12528}, ON_QUEUE{0x31CC8, 0x31CD0, 0x20};
// Of the draws, which a dispatch's pipeline on their list undoes: the
// pipeline object last set, and the bits.
constexpr size_t DRAW_PIPELINE = 0x123B0, DRAW_BITS = 0x12520;

template <const Flush& F, const Dispatches& D, bool WITH_DRAWS>
void dispatch_flush(size_t context) {
    const size_t list = open_list<F>(context);
    const size_t program = get<size_t>(context + PROGRAM);
    size_t pipeline = get<size_t>(program + PIPELINE);
    if (pipeline == get<size_t>(context + D.pipeline) ||
        (WITH_DRAWS && (get<uint64_t>(program + PROGRAM_KIND) & KIND_MASK) == KIND_LEFT)) {
        pipeline = 0;
    } else {
        put(context + D.pipeline, pipeline);
        if constexpr (WITH_DRAWS) {
            put<size_t>(context + DRAW_PIPELINE, 0);
            put<uint64_t>(context + DRAW_BITS, DRAWS_CHANGED);
        }
    }
    const size_t signature = get<size_t>(program + ROOT_SIGNATURE);
    if (signature != get<size_t>(context + D.signature)) {
        put(context + D.signature, signature);
        put<uint8_t>(context + D.bits + 4, get<uint8_t>(context + D.bits + 4) | ROOTS_CHANGED);
    }
    title<void>(F.barriers, context + F.block);
    hand_over<F>(context, list, program + ROOTS_OF_PROGRAM, pipeline, [&] { return get<uint64_t>(context + D.bits); });
    put<uint64_t>(context + D.bits, 0);
}

// ---- in place ----

constexpr uint8_t DRAW_CODE[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
                                 0x48, 0x83, 0xEC, 0x38, 0x48, 0x8B, 0xA9, 0x28, 0x23, 0x01, 0x00};
constexpr uint8_t DISPATCH_CODE[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
                                     0x48, 0x83, 0xEC, 0x38, 0x48, 0x8B, 0xB9, 0xC8, 0x27, 0x01, 0x00};
constexpr uint8_t QUEUE_CODE[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
                                  0x48, 0x83, 0xEC, 0x38, 0x48, 0x8B, 0xB9, 0x48, 0x23, 0x01, 0x00};
// (Of the code compared a detour takes the first instructions, the registers
// kept and the stack's room: the next one is past the most it can displace.)
constexpr size_t ENTRY = 16;
constexpr vicious_game_hooks_function DRAW_AT{0x3'2130, {DRAW_CODE, ENTRY}, {}};
constexpr vicious_game_hooks_function DISPATCH_AT{0x248'C2A0, {DISPATCH_CODE, ENTRY}, {}};
constexpr vicious_game_hooks_function QUEUE_AT{0x248'C6B0, {QUEUE_CODE, ENTRY}, {}};

#ifdef VICIOUS_DIAGNOSTICS
// ---- the check ----

// What the title adds to a table's place in its heap for the address it binds.
constexpr uintptr_t TABLES_BASE = 0x75E'73B0;

std::atomic<uintptr_t> TITLES[3];
std::atomic<uint64_t> CHECKED{0}, OTHER{0};

// The title's flush, then each table it filled against the records ours
// would have named (bytes in line are views by then).
template <size_t N, const Flush& F, class... A>
void checked(size_t context, size_t roots_at, uint64_t bits, A... more) {
    bool filled[4];
    const Roots& roots = *reinterpret_cast<const Roots*>(roots_at);
    for (size_t i = 0; i < 4; i++)
        filled[i] = roots.tables[i] != NO_PARAMETER && get<size_t>(context + F.ready + 8 * i) == 0 &&
                    ((uint32_t(bits >> i) & BIT_TABLE) != 0 || get<size_t>(context + F.last + 8 * i) == 0) &&
                    get<uint16_t>(roots.layouts[i] + LAYOUT_COUNT) != 0;
    reinterpret_cast<void (*)(size_t, A...)>(TITLES[N].load())(context, more...);
    Entry* const entries = entry_room();
    for (size_t i = 0; i < 4; i++) {
        if (!filled[i]) continue;
        const size_t layout = roots.layouts[i];
        const size_t table = get<size_t>(context + F.last + 8 * i) - get<size_t>(BASE + TABLES_BASE);
        const uint32_t n = records_of<F>(context, layout, get<uint16_t>(layout + LAYOUT_COUNT), entries);
        uint32_t other = 0;
        for (uint32_t e = 0; e < n; e++)
            other += std::memcmp(reinterpret_cast<const void*>(table + 32 * size_t(entries[e].entry & 0xFFFF)),
                                 reinterpret_cast<const void*>(entries[e].record), 32) != 0;
        const uint64_t tables = CHECKED.fetch_add(1) + 1;
        const uint64_t others = other == 0 ? OTHER.load() : OTHER.fetch_add(1) + 1;
        if (std::has_single_bit(tables) || (other != 0 && std::has_single_bit(others)))
            hle::log(other != 0 ? Level::Warn : Level::Info, TARGET,
                     "state flushes checked: " + std::to_string(tables) + " tables, " + std::to_string(others) +
                         " with other records; the last of flush " + std::to_string(N) + ", " + std::to_string(other) +
                         " of " + std::to_string(n) + " records other");
    }
}
void draw_checked(size_t context, uint64_t bits) {
    checked<0, DRAW>(context, get<size_t>(context + DRAW_LAYOUT) + ROOTS_OF_DRAW, bits, bits);
}
template <size_t N, const Flush& F, const Dispatches& D>
void dispatch_checked(size_t context) {
    checked<N, F>(context, get<size_t>(context + PROGRAM) + ROOTS_OF_PROGRAM, get<uint64_t>(context + D.bits));
}
#endif

}  // namespace

void install(std::string_view blake3_hex, uintptr_t base) {
    if (!place::known_build(blake3_hex)) return;
    const place::Function flushes[] = {
        {"gctx_draw_roots_flush", &DRAW_AT, &draw_flush},
        {"gctx_dispatch_flush", &DISPATCH_AT, &dispatch_flush<DISPATCH, ON_DRAWS, true>},
        {"cctx_dispatch_flush", &QUEUE_AT, &dispatch_flush<QUEUE, ON_QUEUE, false>},
    };
    const place::Code code[] = {DRAW_CODE, DISPATCH_CODE, QUEUE_CODE};
    for (size_t i = 0; i < std::size(flushes); i++) {
        if (place::same(base + flushes[i].title->rva, code[i])) continue;
        hle::log(Level::Warn, TARGET,
                 place::at_text(flushes[i].name, flushes[i].title->rva) +
                     " is not the code known: the title fills its view tables");
        return;
    }
    BASE = base;
#ifdef VICIOUS_DIAGNOSTICS
    if (hle::env_trimmed("VICIOUS_OWN_FLUSH").value_or("") == "check") {
        const place::Hook hooks[] = {&draw_checked, &dispatch_checked<1, DISPATCH, ON_DRAWS>,
                                     &dispatch_checked<2, QUEUE, ON_QUEUE>};
        for (size_t i = 0; i < 3; i++) {
            const std::string error = place::detour(base, *flushes[i].title, hooks[i], TITLES[i]);
            hle::log(error.empty() ? Level::Info : Level::Warn, TARGET,
                     "hook: " + place::at_text(flushes[i].name, flushes[i].title->rva) +
                         (error.empty() ? " (state flushes checked)" : " not placed: " + error));
        }
        return;
    }
#endif
    if (const std::string error = place::replace_all(base, flushes, TARGET, "state flushes"); !error.empty())
        hle::log(Level::Error, TARGET, error + "; the title's own state flushes stay from there on");
}

}  // namespace vicious::app::stateflush
