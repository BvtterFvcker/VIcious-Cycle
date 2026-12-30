// Things in pocket go in stone, come out of stone. Some not come out. Count both ways, say which.
// (Stone 0x726cfe69: up to 21 bags of 0x448. Bag: owner at +8, five piles, each thing's number = pile + 16 x place.)
// (Out of stone, 0x288b410: thing with no name in the big book 0xb1ed80 is let fall, title says nothing.)
// (Into stone, 0x28877e0: a bit each frame, 0 = bag full.)
// Only looks. Nothing of the title's is changed.
#include "app/itemkeep.h"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "app/place.h"
#include "hle/common.h"

namespace vicious::app::itemkeep {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_saveroom";

constexpr uintptr_t PUT_BACK = 0x288'b410, READ_ONE = 0x288'b730, BOOK = 0xb1'ed80, HAS_ALREADY = 0x541'6470, GATHER = 0x288'77e0;
constexpr uint8_t PUT_BACK_CODE[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55};
constexpr uintptr_t READ_ONE_AT = 0x288'b4c1, BOOK_AT = 0x288'b4e6, HAS_AT[] = {0x288'b572, 0x288'b5f7}, GATHER_AT = 0x288'76b7;
constexpr uint32_t NOBODY = 0xffff'ffff;
// Five piles of a bag: plain, with ammo, that hang on something, two small ones.
constexpr std::array<uintptr_t, 5> PILES = {0x10, 0x78, 0x1b0, 0x298, 0x310};
constexpr size_t MOST_SAID = 24;

uintptr_t g_base = 0, g_put_back = 0;

template <class T>
T at(const void* p, uintptr_t offset) {
    return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(p) + offset);
}

// (Name of thing, hole it sits in) and how many of the same.
using Things = std::map<std::pair<uint32_t, uint32_t>, int>;
struct Bag {
    Things things;
    std::array<uint32_t, PILES.size()> piles{};
    size_t all = 0;
};

Bag look(const void* bag) {
    Bag b;
    for (size_t p = 0; p < PILES.size(); ++p) {
        const uintptr_t pile = PILES[p];
        const uint16_t n = (std::min)(at<uint16_t>(bag, pile + 0x30), at<uint16_t>(bag, pile + 0x40));
        const auto* names = at<const uint32_t*>(bag, pile + 0x28);
        const auto* holes = at<const uint32_t*>(bag, pile + 0x38);
        if (!names || !holes) continue;
        b.piles[p] = n;
        b.all += n;
        for (uint16_t i = 0; i < n; ++i) ++b.things[{names[i], holes[i]}];
    }
    return b;
}

std::string said(const std::vector<std::pair<uint32_t, uint32_t>>& list) {
    std::string s;
    for (size_t i = 0; i < (std::min)(list.size(), MOST_SAID); ++i) s += std::format("{}{:08x}/{:08x}", i ? " " : "", list[i].first, list[i].second);
    if (list.size() > MOST_SAID) s += std::format(" and {} more", list.size() - MOST_SAID);
    return s;
}

// What `a` has more of than `b`.
std::vector<std::pair<uint32_t, uint32_t>> more(const Things& a, const Things& b) {
    std::vector<std::pair<uint32_t, uint32_t>> out;
    for (const auto& [key, n] : a) {
        const auto it = b.find(key);
        for (int i = it == b.end() ? 0 : it->second; i < n; ++i) out.push_back(key);
    }
    return out;
}

std::mutex g_lock;
// Each owner's bag as last seen in stone.
std::map<uint32_t, Bag> g_last;

// One bag coming out of stone, on the thread that empties it.
struct Out {
    uint32_t asked = 0, torn = 0, had = 0;
    std::pair<uint32_t, uint32_t> now{};
    std::vector<std::pair<uint32_t, uint32_t>> fell;
};
thread_local Out* t_out = nullptr;

bool read_one(void* bag, uint32_t number, void* thing) {
    const bool ok = reinterpret_cast<bool (*)(void*, uint32_t, void*)>(g_base + READ_ONE)(bag, number, thing);
    if (t_out) {
        ++t_out->asked;
        if (ok)
            t_out->now = {at<uint32_t>(thing, 0x18), at<uint32_t>(thing, 0x1c)};
        else
            ++t_out->torn;
    }
    return ok;
}

void* book(void* catalog, uint32_t name) {
    void* entry = reinterpret_cast<void* (*)(void*, uint32_t)>(g_base + BOOK)(catalog, name);
    if (t_out && !entry) t_out->fell.push_back(t_out->now);
    return entry;
}

void* has_already(void* things, void* key) {
    void* it = reinterpret_cast<void* (*)(void*, void*)>(g_base + HAS_ALREADY)(things, key);
    if (t_out && it) ++t_out->had;
    return it;
}

void put_back(void* bag) {
    const auto original = reinterpret_cast<void (*)(void*)>(g_put_back);
    const uint32_t owner = at<uint32_t>(bag, 8);
    if (owner == NOBODY) return original(bag);
    Bag stone = look(bag);
    Out out;
    Out* const before = std::exchange(t_out, &out);
    original(bag);
    t_out = before;
    if (out.asked) {
        const bool bad = !out.fell.empty() || out.torn;
        hle::log(bad ? Level::Warn : Level::Info, TARGET,
                 std::format("items: list {:08x} out of the save: {} of {} put back ({} plain, {} weapons, {} that attach, {} and {} others){}{}{}", owner,
                             out.asked - out.torn - out.had - out.fell.size(), out.asked, stone.piles[0], stone.piles[1], stone.piles[2],
                             stone.piles[3], stone.piles[4], out.had ? std::format("; {} were there already", out.had) : "",
                             out.torn ? std::format("; {} could not be read", out.torn) : "",
                             out.fell.empty() ? "" : std::format("; {} DROPPED, the game's catalog does not know them (item/slot): {}", out.fell.size(), said(out.fell))));
    }
    std::lock_guard held(g_lock);
    g_last[owner] = std::move(stone);
}

uint32_t gather(void* bag) {
    const uint32_t more_to_do = reinterpret_cast<uint32_t (*)(void*)>(g_base + GATHER)(bag);
    if (more_to_do) return more_to_do;
    const uint32_t owner = at<uint32_t>(bag, 8);
    if (owner == NOBODY) return more_to_do;
    Bag now = look(bag);
    std::string line;
    {
        std::lock_guard held(g_lock);
        const auto last = g_last.find(owner);
        const Things none;
        const auto gone = more(last == g_last.end() ? none : last->second.things, now.things);
        const auto come = more(now.things, last == g_last.end() ? none : last->second.things);
        if (last == g_last.end() || !gone.empty() || !come.empty())
            line = std::format("items: list {:08x} into the save: {} ({} plain, {} weapons, {} that attach, {} and {} others)", owner, now.all, now.piles[0],
                               now.piles[1], now.piles[2], now.piles[3], now.piles[4]);
        if (last != g_last.end()) {
            if (!gone.empty()) line += std::format("; {} gone since the last one (item/slot): {}", gone.size(), said(gone));
            if (!come.empty()) line += std::format("; {} new: {}", come.size(), said(come));
        }
        g_last[owner] = std::move(now);
    }
    if (!line.empty()) hle::log(Level::Info, TARGET, line);
    return more_to_do;
}

}  // namespace

void install(std::string_view hash, uintptr_t base) {
    if (!place::known_build(hash)) return;
    g_base = base;
    std::string why = place::detour(base + PUT_BACK, place::Code(PUT_BACK_CODE), &put_back, g_put_back);
    const auto call = [&](uintptr_t rva, uintptr_t was, place::Hook ours) {
        const uint32_t to = uint32_t(was - (rva + 5));
        const uint8_t old[5] = {0xe8, uint8_t(to), uint8_t(to >> 8), uint8_t(to >> 16), uint8_t(to >> 24)};
        if (const std::string no = place::call(base + rva, old, ours); !no.empty()) why += std::format("{}title+{:#x}: {}", why.empty() ? "" : "; ", rva, no);
    };
    call(READ_ONE_AT, READ_ONE, &read_one);
    call(BOOK_AT, BOOK, &book);
    for (const uintptr_t rva : HAS_AT) call(rva, HAS_ALREADY, &has_already);
    call(GATHER_AT, GATHER, &gather);
    if (why.empty())
        hle::log(Level::Info, TARGET, "items: what goes into a save and what comes back out of it is counted, and each thing that does not come back is named");
    else
        hle::log(Level::Warn, TARGET, "items: not all of the save's items are counted: " + why);
}

}  // namespace vicious::app::itemkeep
