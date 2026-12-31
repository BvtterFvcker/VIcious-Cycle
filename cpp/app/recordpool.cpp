// The title's draw record pool (VICIOUS_RECORD_POOL, 40,000 records unless
// set; 0 leaves it as it is).
//
// The title keeps a record of 48 bytes for each set of resources a draw
// names, in a pool of 20,000 it makes once, at its start. With all of them in
// use its allocator (title+0x4f3fad0) gives none back, and the title writes
// the record to address 0x10 (title+0x4f3fc13) on every thread that wants one
// then.
//
// The pool is the last thing in a region the title commits whole, with the
// rest of it unused: once the title has laid the region out, the pool's size
// is raised into that rest, and the title makes the pool, its free list and
// the card's view of it from that size. 40,000 is the most: the records given
// back in a frame go into a list of as many places, which nothing checks.
//
// With even those in use, the allocator's answer is the index of the title's
// own record for none, and the record is written to memory of the thread's.
// The draw may then lack textures until the title makes its record again.
//
// Small notes of 32 pebbles for fire spirit lie in tenth of 24 small ponds, and big crowd drinks it dry. Rock with all
// 24 is dug one time, at dawn: 4 MiB longer first, and just then does pond's own word (title+0x50cef10, all who drink
// ask it) say 40,000. No such long rock: all as big beast has it. (VICIOUS_STEP_G8=0: his own.)
#include "app/recordpool.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <charconv>
#include <string>
#include <vector>

#include "app/place.h"
#include "bridge/loader.h"
#include "core/steps.h"
#include "hle/common.h"

namespace vicious::app::recordpool {

namespace {

using hle::Level;

constexpr const char* TARGET = "vicious::recordpool";

// Shout that lays valley out; pond's footpath and bigness in pebbles (32 seeds), in cave wall's data.
constexpr uintptr_t LAID_OUT = 0xCB'A720;
constexpr uint8_t LAID_OUT_CALL[5] = {0xE8, 0x4B, 0xDA, 0x00, 0x00};
constexpr uintptr_t POOL = 0x77A'E2F8, POOL_BYTES = 0x77A'E300;
// The allocator's last lines: mov [rsi],eax (the index) and mov rax,rdi (the
// record, null with none left); the index of the record for none.
constexpr uintptr_t TAKEN = 0x4F3'FC06;
constexpr uint8_t TAKEN_CODE[5] = {0x89, 0x06, 0x48, 0x89, 0xF8};
constexpr uintptr_t NONE = 0x6BA'7C30;

uintptr_t BASE = 0;
size_t RECORDS = MOST;
std::atomic<uint64_t> REFUSED{0};

struct alignas(64) Scratch {
    uint8_t bytes[64];
};
thread_local Scratch SCRATCH{};

// No record is left: where this thread writes it.
uint8_t* full() {
    const uint64_t n = REFUSED.fetch_add(1, std::memory_order_relaxed) + 1;
    if (std::has_single_bit(n))
        hle::log(Level::Warn, TARGET, "record pool: full, " + std::to_string(n) + " records not given; draws may lack textures");
    return SCRATCH.bytes;
}

// The region is laid out: the pool's size raised into its rest.
void laid_out(uintptr_t, uintptr_t) {
    const auto word = [](uintptr_t at) { return *reinterpret_cast<const volatile uint64_t*>(BASE + at); };
    auto* const size = reinterpret_cast<volatile uint32_t*>(BASE + POOL_BYTES);
    const uint64_t pool = word(POOL), was = *size, region = word(REGION), region_bytes = word(REGION_BYTES);
    const uint64_t end = region + region_bytes;
    if (end < region || pool < region || was == 0 || was % RECORD != 0 || pool + was > end) {
        hle::log(Level::Warn, TARGET, "record pool: not where it is expected; the title's size kept");
        return;
    }
    uint64_t wanted = std::min<uint64_t>(RECORDS * RECORD, end - pool);
    wanted -= wanted % RECORD;
    if (wanted > was) *size = uint32_t(wanted);
    hle::log(Level::Info, TARGET, "record pool: room for " + std::to_string(std::max(wanted, was) / RECORD) +
                                      " records, the title's " + std::to_string(was / RECORD));
}

// Shout that digs rock of small ponds, whom it calls, rock's two words (second: how long); who says how many, and of
// which pond.
constexpr uint32_t ROCK = 0x247'8E22, ROCK_DIGGER = 0x5C5'FF00, COUNT = 0x50C'EF10;
constexpr uint8_t ROCK_CALL[5] = {0xE8, 0xD9, 0x70, 0x7E, 0x03};
constexpr uint8_t COUNT_CODE[7] = {0x48, 0x8B, 0x05, 0xD9, 0xFF, 0xAE, 0x05};
constexpr uintptr_t ROCK_AT = 0xA94'3918, ROCK_LONG = 0xA94'3920;
constexpr uint32_t SMALL_POND = 9, SMALL_NOTE = 32;
constexpr uint64_t LONGER = 4 << 20, LEFT = 1 << 20;
std::atomic<uintptr_t> g_count{0};
std::atomic<bool> g_longer{false};

uint64_t rock_dug() {
    const auto dig = reinterpret_cast<uint64_t (*)()>(BASE + ROCK_DIGGER);
    auto *const at = reinterpret_cast<volatile uint64_t*>(BASE + ROCK_AT), *const how_long = reinterpret_cast<volatile uint64_t*>(BASE + ROCK_LONG);
    const uint64_t at_was = *at, long_was = *how_long;
    if (at_was != 0 && long_was != 0 && long_was >> 30 == 0) {
        *how_long = long_was + LONGER;
        if (const uint64_t dug = dig(); uint8_t(dug) != 0) {
            g_longer.store(true, std::memory_order_release);
            return dug;
        }
        *at = at_was;
        *how_long = long_was;
    }
    hle::log(Level::Warn, TARGET, "small records: no more room for them; the title's own number");
    return dig();
}

uint32_t how_many(uint32_t pond) {
    const uint32_t has = reinterpret_cast<uint32_t (*)(uint32_t)>(g_count.load(std::memory_order_acquire))(pond);
    if (pond != SMALL_POND || has == 0 || !g_longer.load(std::memory_order_acquire)) return has;
    const uint32_t gets = std::max(has, std::min(uint32_t(MOST), has + uint32_t((LONGER - LEFT) / SMALL_NOTE)));
    static std::atomic<bool> told{false};
    if (gets > has && !told.exchange(true, std::memory_order_relaxed))
        hle::log(Level::Info, TARGET, "small records: room for " + std::to_string(gets) + ", the title's " + std::to_string(has));
    return gets;
}

void small_ponds(uintptr_t base) {
    // (All ponds throw back on one heap of bones: fatter pond just beside fatter heap.)
    if (!core::step_on("G8") || !core::step_on("A5")) return;
    if (!place::same(base + ROCK, ROCK_CALL) || !place::same(base + COUNT, COUNT_CODE))
        return hle::log(Level::Warn, TARGET, "small records: another build of the title; its own number kept");
    // (Who says first: his word is changed just once rock is longer.)
    static const size_t FAR_WORD[] = {3};
    std::string error = place::detour(base, {.rva = COUNT, .entry = {COUNT_CODE, sizeof COUNT_CODE}, .rip_relative = {FAR_WORD, 1}}, &how_many, g_count);
    if (error.empty()) error = place::call(base + ROCK, ROCK_CALL, &rock_dug);
    if (!error.empty()) hle::log(Level::Warn, TARGET, "small records: the title's own number kept (" + error + ")");
}

// The two instructions at TAKEN, after a null record is turned into full()'s
// memory and the index for none.
std::vector<uint8_t> taken_stub(uintptr_t from, uintptr_t none) {
    std::vector<uint8_t> code;
    const auto add = [&](std::initializer_list<uint8_t> bytes) { code.insert(code.end(), bytes); };
    const auto add_address = [&](uint64_t value) {
        for (int k = 0; k < 8; k++) code.push_back(uint8_t(value >> (8 * k)));
    };
    add({0x48, 0x85, 0xFF, 0x75, 0x00});              // test rdi,rdi; jnz behind
    add({0x48, 0x83, 0xEC, 0x28, 0x48, 0xB8});        // sub rsp,28h; mov rax, from
    add_address(from);
    add({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x28});        // call rax; add rsp,28h
    add({0x48, 0x89, 0xC7, 0x48, 0xB9});              // mov rdi,rax; mov rcx, none
    add_address(none);
    add({0x8B, 0x01});                                // mov eax,[rcx]
    code[4] = uint8_t(code.size() - 5);
    add({0x89, 0x06, 0x48, 0x89, 0xF8, 0xC3});        // behind: mov [rsi],eax; mov rax,rdi; ret
    return code;
}

}  // namespace

void install(uintptr_t base) {
    BASE = base;
    small_ponds(base);
    if (const auto v = hle::env_trimmed("VICIOUS_RECORD_POOL"); v && !v->empty()) {
        size_t n = 0;
        const auto [end, error] = std::from_chars(v->data(), v->data() + v->size(), n);
        if (error == std::errc{} && end == v->data() + v->size()) RECORDS = std::min(n, MOST);
        if (RECORDS == 0) return;
    }
    if (!place::same(base + LAID_OUT, LAID_OUT_CALL) || !place::same(base + TAKEN, TAKEN_CODE)) {
        hle::log(Level::Warn, TARGET, "record pool: another build of the title; its pool kept");
        return;
    }
    uintptr_t after = 0;
    if (vicious_loader_after_stub_c(base + LAID_OUT, LAID_OUT_CALL, &laid_out, 0, &after) != 0)
        hle::log(Level::Warn, TARGET, "record pool: the title's size kept (no stub)");
    else if (const std::string error = place::call(base + LAID_OUT, LAID_OUT_CALL, after); !error.empty())
        hle::log(Level::Warn, TARGET, "record pool: the title's size kept (" + error + ")");
    const std::vector<uint8_t> taken = taken_stub(reinterpret_cast<uintptr_t>(&full), base + NONE);
    if (const std::string error = place::stub(base + TAKEN, TAKEN_CODE, taken); !error.empty())
        hle::log(Level::Warn, TARGET, "record pool: its end not caught (" + error + ")");
}

}  // namespace vicious::app::recordpool
