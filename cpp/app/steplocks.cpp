// (Tree with one rope. Climber goes in two halves: first half takes rope, then he may sit and wait for another sun, second
// half hands rope back. Before each half elder is asked "leave him out?". If elder says yes in middle, climber goes home
// with rope, and next one waits under tree till mountains fall. If elder says yes only at first half, second half hands back
// rope he never had, and two climb at once. Here all who ask are noted: he who is sent home hands rope back, he who has none
// takes it first. And if rope is lost some other way, watcher finds it after fifteen breaths.)
#include "app/steplocks.h"

#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <format>
#include <initializer_list>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "app/place.h"
#include "bridge/gpu.h"
#include "bridge/loader.h"

namespace vicious::app::steplocks {
namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_steplocks";
constexpr uintptr_t ASK = 0x50e'49a0, WAKE = 0x62d0, SLEEP = 0x6180;
constexpr size_t ROPE = 0x8, TRIBE = 0x20, CLIMBER = 0x28, HALVES = 0x60;
constexpr uint64_t ONE = 1ull << 32;

using Rope = std::atomic<uint64_t>;
using OnRope = uint8_t (*)(Rope*, uint32_t, uint64_t*);

uintptr_t g_base = 0;

OnRope on_rope(uintptr_t rva) { return reinterpret_cast<OnRope>(g_base + rva); }
Rope& rope_of(uintptr_t tree) { return *reinterpret_cast<Rope*>(tree + ROPE); }
// (1: rope hangs free. 0: one has it. Less: so many sleep under tree.)
int32_t free_ropes(uint64_t rope) { return int32_t(rope >> 32); }

bool worth_a_word(std::atomic<uint64_t>& times, uint64_t& n) {
    n = times.fetch_add(1, std::memory_order_relaxed) + 1;
    return (n & (n - 1)) == 0;
}
void word(std::atomic<uint64_t>& times, uintptr_t tree, const char* what) {
    uint64_t n;
    if (worth_a_word(times, n)) hle::log(Level::Warn, TARGET, std::format("step locks: {} ({:#x}, time {} of the run)", what, tree, n));
}

// (Who has rope of which tree now. Few at any breath; same man notes and wipes, so each stone lies on its own ground.)
struct Note {
    uintptr_t tree;
    bool timed;
    bool operator==(const Note&) const = default;
};
struct alignas(64) Stone {
    std::mutex m;
    std::vector<Note> notes;
};
std::array<Stone, 64> g_stones;
Stone& stone_of(uintptr_t tree) { return g_stones[(tree >> 4 ^ tree >> 10) % g_stones.size()]; }

void noted(Note note) {
    Stone& s = stone_of(note.tree);
    std::lock_guard on(s.m);
    if (std::find(s.notes.begin(), s.notes.end(), note) == s.notes.end()) s.notes.push_back(note);
}
bool wiped(Note note) {
    Stone& s = stone_of(note.tree);
    std::lock_guard on(s.m);
    const auto it = std::find(s.notes.begin(), s.notes.end(), note);
    if (it == s.notes.end()) return false;
    *it = s.notes.back();
    s.notes.pop_back();
    return true;
}

// (Hand back as second half does. Never one that hangs free already: two ropes, two climbers.)
bool hand_back(Rope& rope) {
    uint64_t seen = rope.load(std::memory_order_acquire);
    for (;;) {
        const int32_t n = free_ropes(seen);
        if (n > 0) return false;
        if (n == 0) {
            if (rope.compare_exchange_strong(seen, seen + ONE, std::memory_order_acq_rel, std::memory_order_acquire)) return true;
        } else if (on_rope(WAKE)(&rope, 1, &seen)) {
            return true;
        }
    }
}
bool take(Rope& rope) {
    constexpr uint64_t PATIENCE = 100;
    const uint64_t since = GetTickCount64();
    for (;;) {
        uint64_t seen = rope.load(std::memory_order_acquire);
        if (free_ropes(seen) > 0) {
            if (rope.compare_exchange_strong(seen, seen - ONE, std::memory_order_acq_rel, std::memory_order_acquire)) return true;
        } else if (GetTickCount64() - since < PATIENCE) {
            Sleep(1);
        } else {
            return false;
        }
    }
}

uint8_t elder(uintptr_t tree) {
    const auto* const w = reinterpret_cast<const uintptr_t*>(tree);
    return reinterpret_cast<uint8_t (*)(uintptr_t, uintptr_t)>(g_base + ASK)(w[TRIBE / 8], w[CLIMBER / 8]);
}
void sent_home(uintptr_t tree, bool timed) {
    static std::atomic<uint64_t> times{0};
    if (wiped({tree, timed}) && hand_back(rope_of(tree)))
        word(times, tree, "a step left out while it held its lock: given back");
}

// (He who leads them up. Climber waits between halves if his mark is not scratched yet.)
uint8_t leader_asks(uintptr_t, uintptr_t climber, uint32_t timed, uintptr_t tree) {
    const bool t = uint8_t(timed) != 0;
    const uint8_t out = elder(tree);
    if (out && (*reinterpret_cast<const uint8_t*>(climber + HALVES) & (t ? 1 : 2)) == 0) sent_home(tree, t);
    return out;
}
uint8_t half_asks(uintptr_t, uintptr_t tree, uint32_t first, uint32_t timed) {
    static std::atomic<uint64_t> taken{0}, left{0};
    const bool t = timed != 0;
    const uint8_t out = elder(tree);
    if (uint8_t(first) != 0) {
        if (out)
            wiped({tree, t});
        else
            noted({tree, t});
        return out;
    }
    if (out) {
        sent_home(tree, t);
        return out;
    }
    Rope& rope = rope_of(tree);
    if (wiped({tree, t}) && free_ropes(rope.load(std::memory_order_acquire)) <= 0) return 0;
    if (!take(rope)) {
        word(left, tree, "a step's second half does not hold its lock and cannot have it: left out");
        return 1;
    }
    word(taken, tree, "a step's second half does not hold its lock: taken first");
    return 0;
}

// (Sleepers under tree, each on list while he sleeps.)
struct Sleeper {
    DWORD man;
    uintptr_t rope, kind, from;
    uint64_t seen = 0, breath = UINT64_MAX;
    uint32_t still = 0;
    bool gone = false;
};
std::mutex g_sleeping_m;
std::vector<Sleeper> g_sleeping;

// (Two of beds belong to first halves: with a sun to wait for, and without.)
constexpr uintptr_t TIMED_BED = 0x21'7f59, PLAIN_BED = 0x50e'4c16;

uint8_t sleeps(Rope* rope, uint32_t want, uint64_t* seen) {
    const DWORD me = GetCurrentThreadId();
    const uintptr_t at = reinterpret_cast<uintptr_t>(rope), from = reinterpret_cast<uintptr_t>(_ReturnAddress()) - 5 - g_base;
    const uint64_t before = *seen;
    {
        std::lock_guard on(g_sleeping_m);
        g_sleeping.push_back({me, at, *reinterpret_cast<const uintptr_t*>(at - ROPE), from});
    }
    const uint8_t slept = on_rope(SLEEP)(rope, want, seen);
    {
        std::lock_guard on(g_sleeping_m);
        std::erase_if(g_sleeping, [&](const Sleeper& s) { return s.man == me; });
    }
    // (Bed under tree is being taken apart: he is sent off at once, comes back at once, again and again. After many turns
    // he sits a breath, so whoever takes it apart can finish.)
    constexpr uint32_t MANY = 1024;
    static thread_local uint32_t in_a_row = 0;
    if (slept != 0 || *seen != before)
        in_a_row = 0;
    else if (++in_a_row >= MANY)
        in_a_row = 0, Sleep(1);
    return slept;
}

// (Tree may be firewood by now: look at it through long reed, do not touch.)
bool look(uintptr_t at, uint64_t& out) {
    SIZE_T n = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), &out, sizeof out, &n) && n == sizeof out;
}
bool rope_now(const Sleeper& s, uint64_t& out) {
    uint64_t kind;
    return look(s.rope - ROPE, kind) && kind == s.kind && look(s.rope, out);
}

// (Rope is lost, or he who has it is only slow. Sleeper gets it, and slow one's note is wiped with it: when he wants to
// hand rope back he has none, and takes it first like any other. Note of a man who still sleeps for it stays: his second
// half wants it. All with sleepers held still: none gets up and takes his tree along meanwhile.)
bool woken(const Sleeper& s) {
    std::lock_guard on(g_sleeping_m);
    uint64_t rope, seen = s.seen;
    if (std::none_of(g_sleeping.begin(), g_sleeping.end(), [&](const Sleeper& o) { return o.man == s.man && o.rope == s.rope && o.kind == s.kind; }) ||
        !rope_now(s, rope) || rope != seen)
        return false;
    const uintptr_t tree = s.rope - ROPE;
    Stone& stone = stone_of(tree);
    std::lock_guard on_stone(stone.m);
    if (!on_rope(WAKE)(reinterpret_cast<Rope*>(s.rope), 1, &seen)) return false;
    std::erase_if(stone.notes, [&](const Note& n) {
        return n.tree == tree && std::none_of(g_sleeping.begin(), g_sleeping.end(), [&](const Sleeper& o) {
                   return o.rope == s.rope && o.from == (n.timed ? TIMED_BED : PLAIN_BED);
               });
    });
    return true;
}

void watcher() {
    constexpr uint32_t LOST = 15;
    bool shouted = false;
    for (;;) {
        Sleep(1'000);
        std::vector<Sleeper> lost, gone;
        {
            std::lock_guard on(g_sleeping_m);
            const uint64_t breath = std::atomic_ref(vicious_gpu_frame_count).load(std::memory_order_relaxed);
            for (Sleeper& s : g_sleeping) {
                uint64_t rope;
                if (!rope_now(s, rope)) {
                    if (!s.gone) gone.push_back(s);
                    s.gone = true;
                    continue;
                }
                s.still = s.seen == rope && s.breath == breath ? s.still + 1 : 0;
                s.seen = rope, s.breath = breath;
                if (s.still < LOST || free_ropes(rope) >= 0) continue;
                s.still = 0;
                if (std::none_of(lost.begin(), lost.end(), [&](const Sleeper& o) { return o.rope == s.rope; })) lost.push_back(s);
            }
        }
        for (const Sleeper& s : gone)
            hle::log(Level::Warn, TARGET, std::format("step locks: thread {} sleeps on a lock whose owner is gone, and stays asleep", s.man));
        for (const Sleeper& s : lost) {
            if (!shouted) vicious_loader_dump_stacks();
            shouted = true;
            const bool given = woken(s);
            hle::log(Level::Warn, TARGET, std::format("step locks: nobody gave the lock at {:#x} back for {} s: {}", s.rope, LOST,
                                                      given ? "one of its sleepers has it now" : "it moved in the meantime"));
        }
    }
}

// (What must be scratched on wall around each place, or nothing here is laid.)
struct Mark {
    uintptr_t rva;
    std::initializer_list<uint8_t> bytes;
};
bool all_there() {
    static const Mark MARKS[] = {
        {0x50e'4750, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x41, 0x50, 0x40, 0xB5,
                      0x01, 0x48, 0x85, 0xC0, 0x0F, 0x84, 0xEB, 0x01, 0x00, 0x00, 0x48, 0x89, 0xD7, 0x48, 0x89, 0xCE, 0x48, 0x8B, 0x48, 0x20,
                      0x48, 0x8B, 0x50, 0x28, 0x45, 0x89, 0xC7, 0xE8, 0x1C, 0x02, 0x00, 0x00, 0x84, 0xC0, 0x0F, 0x85, 0xCD, 0x01, 0x00, 0x00}},
        {0x50e'47c0, {0x8B, 0x4E, 0x60, 0x49, 0x89, 0xC6, 0x89, 0xC8, 0xD0, 0xE8, 0x45, 0x84, 0xFF, 0x0F, 0xB6, 0xC0, 0x0F, 0x45, 0xC1, 0xA8,
                      0x01, 0x0F, 0x84, 0xB7, 0x00, 0x00, 0x00}},
        {0x21'7e10, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x50, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x40,
                     0x48, 0x89, 0xCF, 0x48, 0x8B, 0x49, 0x20, 0x44, 0x89, 0xC3, 0xC5, 0xF8, 0x28, 0xF1, 0x48, 0x8B, 0x57, 0x28, 0xE8, 0x65,
                     0xCB, 0xEC, 0x04, 0x40, 0xB6, 0x01, 0x84, 0xC0, 0x0F, 0x85, 0x39, 0x02, 0x00, 0x00, 0x84, 0xDB, 0x74, 0x5C}},
        {0x50e'4b70, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x89, 0xCE, 0x89, 0xD3, 0x48, 0x8B, 0x49, 0x20,
                      0x48, 0x8B, 0x56, 0x28, 0xE8, 0x13, 0xFE, 0xFF, 0xFF, 0x84, 0xC0, 0x0F, 0x85, 0x8B, 0x01, 0x00, 0x00, 0x84, 0xDB, 0x0F,
                      0x84, 0xE6, 0x00, 0x00, 0x00}},
        {ASK, {0x48, 0x85, 0xC9, 0x74, 0x44, 0x48, 0x8B, 0x42, 0x38}},
        {WAKE, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x89, 0xD6, 0x8B, 0x15, 0x4D, 0x28, 0xE0, 0x06}},
        {SLEEP, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x4C, 0x89, 0xC6, 0x48, 0x89, 0xCB}},
        {0x21'7e55, {0x48, 0x8D, 0x5F, 0x08}},
        {0x495'359b, {0x48, 0x8D, 0x77, 0x08}},
        {0x4f6'5bde, {0x48, 0x8D, 0x77, 0x08}},
        {0x50e'4ba8, {0x48, 0x8D, 0x7E, 0x08}},
        {0x527'2fcf, {0x48, 0x8D, 0x71, 0x08}},
        {0x53e'5bd6, {0x48, 0x8D, 0x71, 0x08}},
        {0x542'265c, {0x48, 0x8D, 0x71, 0x08}}};
    return std::all_of(std::begin(MARKS), std::end(MARKS), [](const Mark& m) {
        return std::memcmp(reinterpret_cast<const void*>(g_base + m.rva), m.bytes.begin(), m.bytes.size()) == 0;
    });
}

// (`lead` puts tree and halves where ours looks for them, then jump: ours walks home for both.)
std::string asked_here(uintptr_t rva, std::initializer_list<uint8_t> old, std::initializer_list<uint8_t> lead, uintptr_t ours) {
    std::vector<uint8_t> code(lead);
    code.insert(code.end(), {0x48, 0xB8});
    for (int k = 0; k < 8; k++) code.push_back(uint8_t(ours >> (8 * k)));
    code.insert(code.end(), {0xFF, 0xE0});
    return place::stub(g_base + rva, {old.begin(), old.size()}, code);
}

}  // namespace

void install(uintptr_t base) {
    g_base = base;
    if (!all_there()) return hle::log(Level::Warn, TARGET, "step locks: not placed, other code");
    // (One after other: each stands without next.)
    const uintptr_t half = reinterpret_cast<uintptr_t>(&half_asks), leader = reinterpret_cast<uintptr_t>(&leader_asks);
    std::string no = asked_here(0x21'7e36, {0xE8, 0x65, 0xCB, 0xEC, 0x04},
                                {0x48, 0x89, 0xFA, 0x41, 0x89, 0xD8, 0x41, 0xB9, 0x01, 0x00, 0x00, 0x00}, half);  // rdx=rdi, r8d=ebx, r9d=1
    if (no.empty())
        no = asked_here(0x50e'4b88, {0xE8, 0x13, 0xFE, 0xFF, 0xFF}, {0x48, 0x89, 0xF2, 0x41, 0x89, 0xD8, 0x45, 0x31, 0xC9}, half);  // rdx=rsi, r8d=ebx, r9d=0
    if (no.empty())
        no = asked_here(0x50e'477f, {0xE8, 0x1C, 0x02, 0x00, 0x00}, {0x48, 0x89, 0xF2, 0x45, 0x89, 0xF8, 0x49, 0x89, 0xC1}, leader);  // rdx=rsi, r8d=r15d, r9=rax
    struct Bed {
        uintptr_t rva;
        uint8_t old[5];
    };
    static constexpr Bed BEDS[] = {{0x21'7f59, {0xE8, 0x22, 0xE2, 0xDE, 0xFF}},  {0x495'35fc, {0xE8, 0x7F, 0x2B, 0x6B, 0xFB}},
                                   {0x4f6'5c3c, {0xE8, 0x3F, 0x05, 0x0A, 0xFB}}, {0x50e'4c16, {0xE8, 0x65, 0x15, 0xF2, 0xFA}},
                                   {0x527'3040, {0xE8, 0x3B, 0x31, 0xD9, 0xFA}}, {0x53e'5c3b, {0xE8, 0x40, 0x05, 0xC2, 0xFA}},
                                   {0x542'26bf, {0xE8, 0xBC, 0x3A, 0xBE, 0xFA}}};
    for (const Bed& b : BEDS)
        if (no.empty()) no = place::call(base + b.rva, b.old, sleeps);
    std::thread(watcher).detach();
    if (no.empty())
        hle::log(Level::Info, TARGET, "step locks: a step that is left out gives its lock back, and a lost one is found");
    else
        hle::log(Level::Warn, TARGET, "step locks: not all placed: " + no);
}

}  // namespace vicious::app::steplocks
