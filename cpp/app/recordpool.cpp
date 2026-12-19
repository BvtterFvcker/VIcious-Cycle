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
#include "app/recordpool.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <charconv>
#include <cstring>
#include <string>
#include <vector>

#include "bridge/loader.h"
#include "hle/common.h"

namespace vicious::app::recordpool {

namespace {

using hle::Level;

constexpr const char* TARGET = "vicious::recordpool";

constexpr size_t RECORD = 48;
constexpr size_t MOST = 40'000;
// The call that lays the region out; in the image's data, the pool's address
// and its size in bytes (32 bits), the region's address and its size.
constexpr uintptr_t LAID_OUT = 0xCB'A720;
constexpr uint8_t LAID_OUT_CALL[5] = {0xE8, 0x4B, 0xDA, 0x00, 0x00};
constexpr uintptr_t POOL = 0x77A'E2F8, POOL_BYTES = 0x77A'E300;
constexpr uintptr_t REGION = 0x77A'EB08, REGION_BYTES = 0x77A'EB18;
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
    if (const auto v = hle::env_trimmed("VICIOUS_RECORD_POOL"); v && !v->empty()) {
        size_t n = 0;
        const auto [end, error] = std::from_chars(v->data(), v->data() + v->size(), n);
        if (error == std::errc{} && end == v->data() + v->size()) RECORDS = std::min(n, MOST);
        if (RECORDS == 0) return;
    }
    BASE = base;
    const auto same = [&](uintptr_t rva, const uint8_t (&bytes)[5]) {
        return std::memcmp(reinterpret_cast<const void*>(base + rva), bytes, 5) == 0;
    };
    if (!same(LAID_OUT, LAID_OUT_CALL) || !same(TAKEN, TAKEN_CODE)) {
        hle::log(Level::Warn, TARGET, "record pool: another build of the title; its pool kept");
        return;
    }
    uintptr_t stub = 0, value = 0;
    if (vicious_loader_after_stub_c(base + LAID_OUT, LAID_OUT_CALL, &laid_out, 0, &stub) != 0)
        hle::log(Level::Warn, TARGET, "record pool: the title's size kept (no stub)");
    else if (const int32_t code = vicious_loader_call_site(base + LAID_OUT, LAID_OUT_CALL, stub, &value); code != 0)
        hle::log(Level::Warn, TARGET, "record pool: the title's size kept (" + hle::detour_error_text(code, value) + ")");
    const std::vector<uint8_t> taken = taken_stub(reinterpret_cast<uintptr_t>(&full), base + NONE);
    if (const int32_t code =
            vicious_loader_call_stub(base + TAKEN, TAKEN_CODE, sizeof TAKEN_CODE, taken.data(), taken.size(), &value);
        code != 0)
        hle::log(Level::Warn, TARGET, "record pool: its end not caught (" + hle::detour_error_text(code, value) + ")");
}

}  // namespace vicious::app::recordpool
