// (Holes the tribe knows. For each: how it must look round it, and what man must hold in hands when he walks on.)
#pragma once

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>

namespace vicious::loader::waysout {

// (One stone squinted at.)
inline uint64_t at(uint64_t address) { return *reinterpret_cast<const volatile uint64_t*>(address); }
inline uint32_t half_at(uint64_t address) { return *reinterpret_cast<const volatile uint32_t*>(address); }
inline uint8_t bit_at(uint64_t address) { return *reinterpret_cast<const volatile uint8_t*>(address); }

// (Ground came rotten, no meat in rdi. Its hook in rax must hang empty, old bone off.)
inline bool map_piece_missing(CONTEXT& c) {
    if (c.Rdi != 0) return false;
    if (c.Rax != 0) *reinterpret_cast<volatile uint64_t*>(c.Rax) = 0;
    return true;
}
// (Same ground shouted at one behind morning. Hollow snare: nobody to wake.)
inline bool map_piece_not_there(CONTEXT& c) { return c.Rax == 0; }

// (Hand that should hold spear holds air.)
inline bool rax_empty(CONTEXT& c) { return c.Rax == 0; }
inline bool r14_empty(CONTEXT& c) { return c.R14 == 0; }
inline bool rdi_empty(CONTEXT& c) { return c.Rdi == 0; }

// (Same, and man who asked hears "no" in rax. Or "yes, he sleeps".)
inline bool rcx_empty_no(CONTEXT& c) {
    if (c.Rcx != 0) return false;
    c.Rax = 0;
    return true;
}
inline bool rax_empty_yes(CONTEXT& c) {
    if (c.Rax != 0) return false;
    c.Rax = 1;
    return true;
}

// (Sweeper of story bones. This bone has no name, or only soot on it: sweep round.)
inline bool nameless_bone(CONTEXT& c) { return c.Rax == 0 || c.Rax == 2; }

// (Painter dips brush, no colour in pot. Next pot; or, first pot of all: "I painted nothing".)
inline bool next_pot(CONTEXT& c) {
    __try {
        if (c.R8 != 0) return false;
        c.Rdi = at(c.Rsp + 0x20);
        c.Rax = 1;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
inline bool no_pot(CONTEXT& c) {
    if (c.Rsi != 0) return false;
    c.Rax = 0;
    return true;
}

// (Child looks for own stone in mother's row, mother forgot to lay it this sun. He stands on first stone till next sun,
// if row is long enough for him.)
inline bool first_stone(CONTEXT& c) {
    alignas(64) static const uint8_t bare_ground[64] = {};
    __try {
        if (c.R12 != 0) return false;
        const auto word = [](uint64_t a) { return *reinterpret_cast<const volatile uint32_t*>(a); };
        if (*reinterpret_cast<const volatile uint8_t*>(c.Rdi + 0x30) != 0xC) {
            if (word(c.Rsi + 0x358) == 0) return false;
        } else {
            const uint64_t limbs = at(c.Rdi + 0x110);
            if (limbs == 0 || *reinterpret_cast<const volatile uint16_t*>(limbs + 0x98) > word(c.Rsi + 0x364)) return false;
        }
        c.R12 = reinterpret_cast<uint64_t>(bare_ground);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// (Bag of 27 names is full. "This name I had already": man goes to next one. Paper for answer lies at rax.)
inline bool name_had(CONTEXT& c) {
    __try {
        const uint32_t end = uint32_t(c.Rdx) * 16;
        auto* const paper = reinterpret_cast<uint8_t*>(c.Rax);
        std::memcpy(paper, &c.R9, 8);
        std::memcpy(paper + 8, &end, 4);
        std::memcpy(paper + 12, &end, 4);
        paper[16] = 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// (Story teller talks in secret tongue. This grunt word he means.)
inline uint16_t script_step(uint64_t code) {
    return uint16_t(uint32_t(*reinterpret_cast<const volatile uint16_t*>(code)) * 0x3315u);
}
// (Teller asks "is there one?" and walks left or right by it: then "none" is honest word. Teller walks on without
// looking: we say nothing, let him fall.)
inline bool script_tests_next(uint64_t code) {
    const uint16_t step = script_step(code);
    if (step >= 0x9F && step <= 0xA4) return true;
    if (step < 0x21 || step > 0x2B) return false;
    const uint16_t then = script_step(code + 2);
    return then >= 0xA5 && then <= 0xB5;
}

// (Teller speaks to dead man. r14 gifts on ground, dead man first of them. Gifts away, one empty shell stays: the
// answer.)
inline bool script_asks_of_nothing(CONTEXT& c) {
    __try {
        if (c.R15 != 0 || c.R14 == 0 || c.R14 > 255) return false;
        const uint64_t machine = at(c.Rsp + 0x58);
        if (machine == 0 || machine + 0x90 != c.R13 || at(at(machine + 0x48)) != c.Rsi) return false;
        const uint64_t values = at(c.R13) - 8 * c.R14;
        if (at(values) != 0 || !script_tests_next(c.Rsi)) return false;
        *reinterpret_cast<volatile uint64_t*>(c.R13) = values + 8;
        c.Rbp = machine;
        c.Rdi = 8 * c.R14;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// (Teller looks in basket nobody made. Empty hand, same as when he reaches past basket's end.)
inline bool script_list_missing(CONTEXT& c) {
    __try {
        return c.Rax == 0 && at(c.R13) == c.Rcx + 16 && at(c.Rcx) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// (Same basket, he wants to know where bone lies in it, not bone. It lies nowhere.)
inline bool script_place_missing(CONTEXT& c) {
    __try {
        if (c.Rdx != 0 || at(c.R13) != c.Rax || at(c.Rax - 0x10) != 0 || half_at(c.Rax - 8) != uint32_t(c.Rcx)) return false;
        c.R8 = 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// (All places where teller puts hand in pocket of a man and does not look if man is there. Steps from his front door.)
inline constexpr uint32_t TELLER = 0x3DE'2550;
inline constexpr uint32_t TELLER_SITS = 0x3DE'256C, TELLER_ENDS = 0x3DE'9BAB;
inline bool teller_at(uint32_t place) { return place >= TELLER_SITS && place < TELLER_ENDS; }
inline constexpr uint16_t POCKETS[] = {
    0x0143, 0x0413, 0x043C, 0x0469, 0x05F8, 0x0613, 0x062B, 0x071E, 0x0887, 0x08AA, 0x0A3E, 0x0BDE, 0x0EE8, 0x0FF8,
    0x10F0, 0x1105, 0x11FA, 0x1255, 0x1465, 0x17F3, 0x1904, 0x1EC2, 0x2037, 0x2076, 0x2088, 0x20BA, 0x220C, 0x222D,
    0x2247, 0x243E, 0x2455, 0x2585, 0x2597, 0x2861, 0x299E, 0x29C0, 0x2A1D, 0x2A3A, 0x2AE0, 0x2B3D, 0x2D2D, 0x2DAB,
    0x2DCD, 0x2E03, 0x2E9B, 0x2EB1, 0x2FCC, 0x2FF2, 0x3003, 0x303F, 0x319A, 0x3220, 0x33CF, 0x394E, 0x39FF, 0x3C7D,
    0x3D7A, 0x3F62, 0x42EB, 0x4328, 0x4349, 0x436E, 0x43E4, 0x4418, 0x4472, 0x4844, 0x4878, 0x4B17, 0x4D8E, 0x4E80,
    0x53DB, 0x5409, 0x54B1, 0x6061, 0x6500, 0x653D, 0x68D7, 0x68F2, 0x6C0C, 0x6C1C, 0x6CDE, 0x71D4,
};
// (Whose mouth moves while teller sits. 0: nobody's we know.)
inline uint64_t script_thread(const CONTEXT& c) {
    const uint64_t who = at(c.Rsp + 0x58);
    return who >= 0x1'0000 && at(c.Rsp + 0x70) == who + 0x90 && bit_at(who + 0x10) == 1 ? who : 0;
}

// (He moves sixteen pebbles in one scoop, scoop wants flat ground. Ground is bent, so he is told only "no". What he
// reached for we count ourselves. false: ground was flat, or another scoop.)
inline bool crooked_scoop(uint32_t place, const CONTEXT& c, uint64_t& kind, uint64_t& address) {
    struct Scoop {
        uint32_t place;
        bool puts;
        uint8_t field;
    };
    static constexpr Scoop SCOOPS[] = {
        {0x3DE'2DFA, false, 0x08}, {0x3DE'4EEE, false, 0x18}, {0x3DE'2B63, true, 0x08}, {0x3DE'3548, true, 0x18}};
    for (const Scoop& s : SCOOPS) {
        if (s.place != place) continue;
        kind = s.puts;
        address = c.Rcx + (s.puts ? c.Rax : c.Rdx) + s.field;
        return address % 16 != 0;
    }
    return false;
}

// (Six words with which he sends carrier for a small heap out of that man's pocket. Where carrier comes home, how much
// is said in one bite or in two, whether man himself is named or only path into his pocket. No bite: heap goes on top of
// its own path.)
struct Carry {
    uint16_t word;
    uint32_t home;
    uint8_t bite, field;
    bool man;
};
inline constexpr Carry CARRIES[] = {
    {64, 0x3DE'4E50, 1, 0x08, true},  {72, 0x3DE'6491, 1, 0x18, true},   {88, 0x3DE'6491, 1, 0, false},
    {409, 0x3DE'7904, 2, 0x08, true}, {424, 0x3DE'7904, 2, 0, false}, {243, 0x3DE'5BF0, 0, 0, false},
};
// (Five carriers he knows, and spot in fifth one's house after he sent second.)
inline constexpr uint32_t CARRIERS[] = {0x53C'7FE0, 0x5F4'0550, 0x5F4'0560, 0x5F4'0570, 0x5F4'0580};
inline constexpr uint32_t CARRIER_MARKS = 0x53C'7FFC;

// (One step up out of pit. Every hand holds again what it held up there.)
inline bool step_up(CONTEXT& c) {
    __try {
        DWORD64 image = 0;
        if (const PRUNTIME_FUNCTION entry = RtlLookupFunctionEntry(c.Rip, &image, nullptr)) {
            PVOID data = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c.Rip, entry, &c, &data, &frame, nullptr);
        } else {
            c.Rip = at(c.Rsp);
            c.Rsp += 8;
        }
        return c.Rip != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// (Did teller send this carrier? c stands behind his shout, home that spot.)
inline bool teller_sent(const CONTEXT& c, uint32_t home) {
    __try {
        if (!teller_at(home - 5) || bit_at(c.Rip - 5) != 0xE8) return false;
        const uint32_t carrier = home + half_at(c.Rip - 4);
        return std::find(std::begin(CARRIERS), std::end(CARRIERS), carrier) != std::end(CARRIERS);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// (Pocket of nobody, heap of air. It is laid down where heap was wanted, he sits behind his shout already.)
inline bool heap_of_air(CONTEXT& c, uint32_t home, uint64_t address) {
    __try {
        const uint64_t who = script_thread(c);
        if (who == 0) return false;
        for (const Carry& k : CARRIES) {
            if (k.home != home || k.word != c.Rbx) continue;
            const uint32_t said = half_at(c.Rsp + 0x30);
            const uint64_t along = k.bite == 1 ? said & 0xFF : k.bite == 2 ? said & 0xFFFF : 0;
            const uint64_t size = k.bite == 1 ? said >> 8 & 0xFF : k.bite == 2 ? said >> 16 : said & 0xFFFF;
            const uint64_t to = at(who + 0x90) - (k.bite == 0 ? 8 : 0), man = at(to);
            const uint64_t from = man + along + k.field;
            if ((k.man && man != 0) || man >= 0x1'0000 || from + size > 0x1'0000 || address < from || address >= from + size)
                return false;
            if (to < at(who + 0x80) || to + ((size + 7) & ~uint64_t(7)) > at(who + 0x88)) return false;
            std::memset(reinterpret_cast<void*>(to), 0, size);
            if (k.bite == 0) c.Rdi = size;
            return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return false;
}

// (One grunt taken apart: how long, which hand gets it. 16: both hands full. -1: he puts in, takes nothing out.)
struct Grunt {
    uint32_t length = 0;
    int hand = -1;
};
inline Grunt grunt(const uint8_t* g) {
    uint32_t n = 0;
    bool wide = false, takes = false;
    if (g[n] == 0x66) n++;
    if ((g[n] & 0xF0) == 0x40) n++;
    const uint8_t* const o = g + n;
    if (o[0] == 0x0F && (o[1] == 0xB6 || o[1] == 0xB7 || o[1] == 0xBE || o[1] == 0xBF)) {
        takes = true, n += 2;
    } else if (o[0] == 0xC5 && o[1] == 0xF8 && (o[2] == 0x10 || o[2] == 0x28)) {
        takes = wide = true, n += 3;
    } else if (o[0] == 0xC5 && o[1] == 0xF8 && (o[2] == 0x11 || o[2] == 0x29)) {
        n += 3;
    } else if (o[0] == 0x8B) {
        takes = true, n += 1;
    } else if (o[0] == 0x88 || o[0] == 0x89 || o[0] == 0xFF) {
        n += 1;
    } else {
        return {};
    }
    const uint8_t form = g[n++];
    if (form >> 6 > 1) return {};
    if ((form & 7) == 4) n++;
    n += form >> 6;
    return {n, !takes ? -1 : wide ? 16 : form >> 3 & 7};
}

// (Pocket of nobody: take out air, put in and it falls on ground. Story goes on.)
inline bool pocket_place(uint32_t place) {
    return place - TELLER <= 0xFFFF && std::binary_search(std::begin(POCKETS), std::end(POCKETS), uint16_t(place - TELLER));
}
inline bool pocket_of_nobody(CONTEXT& c, uint32_t place) {
    __try {
        if (!pocket_place(place)) return false;
        const Grunt g = grunt(reinterpret_cast<const uint8_t*>(c.Rip));
        if (g.length == 0) return false;
        if (g.hand == 16)
            c.Xmm0 = {};
        else if (g.hand >= 0 && g.hand <= 2)
            (g.hand == 0 ? c.Rax : g.hand == 1 ? c.Rcx : c.Rdx) = 0;
        else if (g.hand >= 0)
            return false;
        c.Rip += g.length;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// (How somebody breathes who stumbles again and again. Two thousandths without stumble are a rest, rest pays back. Clock
// beats are millionths.)
struct Breath {
    uint64_t last = 0, busy = 0, times = 0;
    void take(uint64_t now) {
        const uint64_t rest = times == 0 ? 0 : now - last;
        if (rest < 2'000)
            busy += rest;
        else if (busy -= std::min(busy, rest); busy == 0)
            times = 0;
        last = now;
        times++;
    }
    bool gone(uint64_t most, uint64_t longest) const { return times > most || busy >= longest; }
};
// (Man goes on. Man runs round one tree: his story is cut where somebody else asked for it, else he goes on. Man fell
// down.)
enum class Wind : uint8_t { GOOD, ROUND, NONE };
class Lungs {
public:
    // (pictures: how many walls were painted since dawn. Wall that stays same for a whole beat of ten while he stumbles:
    // he runs round a tree too, only slowly.)
    Wind stumble(uint64_t step, uint64_t pictures, uint64_t now) {
        Tree& t = tree(step);
        const bool round = t.round && now - t.breath.last < 60'000'000;
        t.breath.take(now);
        all_.take(now);
        if (pictures != pictures_ || beats_ == 0)
            pictures_ = pictures, beat_ = now, beats_ = 1;
        else if (now - beat_ >= 100'000)
            beat_ = now, beats_++;
        t.round = round || t.breath.gone(4'096, 250'000) || all_.gone(8 * 4'096, 8 * 250'000) || (pictures != 0 && beats_ > 10);
        return !t.round ? Wind::GOOD : t.breath.gone(100'000, 4'000'000) ? Wind::NONE : Wind::ROUND;
    }
    // (One story cut after another without a rest: nobody listens any more. false.)
    bool cut(uint64_t now) {
        cuts_.take(now);
        return cuts_.busy < 2'000'000;
    }

private:
    struct Tree {
        uint64_t step = 0;
        Breath breath;
        bool round = false;
    };
    Tree& tree(uint64_t step) {
        Tree* oldest = &trees_[0];
        for (Tree& t : trees_) {
            if (t.step == step) return t;
            if (t.breath.last < oldest->breath.last) oldest = &t;
        }
        *oldest = {step, {}, false};
        return *oldest;
    }
    Tree trees_[16];
    Breath all_, cuts_;
    uint64_t pictures_ = 0, beat_ = 0;
    uint32_t beats_ = 0;
};

// (Story somebody asked teller for, not his own one: it can end here. He that asked gets as many empty hands as he held
// out, teller goes home by his own door. c sits in teller's seat. false: his own story, or a seat we do not know.)
inline bool story_cut(CONTEXT& c, uint64_t base) {
    static constexpr uint8_t LAST_WORDS[] = {0x49, 0x89, 0x45, 0x00, 0x48, 0x8B, 0x42, 0x20, 0x48, 0x89, 0x45, 0x70},
                             DOOR[] = {0xC6, 0x45, 0x10, 0x02, 0xC5, 0xF8, 0x77};
    constexpr uint32_t WORDS_AT = 0x3DE'7AD9, DOOR_AT = 0x3DE'7D62;
    constexpr uint64_t PAGE = 0x38;
    __try {
        const uint64_t who = script_thread(c);
        if (who == 0 || at(c.Rsp + 0x518) != base + 0x3DE'2054 || at(c.Rsp + 0x588) != base + 0x5'188F) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base + DOOR_AT), DOOR, sizeof DOOR) != 0) return false;
        // (pages of his book: first one of this story, one he is on)
        const uint64_t first = at(who + 0x50), now = at(who + 0x48);
        if (first >= 0x1'0000 && first >= at(who + 0x40) && now >= first && now < at(who + 0x58) && (now - first) % PAGE == 0 &&
            std::memcmp(reinterpret_cast<const void*>(base + WORDS_AT), LAST_WORDS, sizeof LAST_WORDS) == 0) {
            const uint64_t hands = at(first + 0x10), before = at(first + 0x20);
            const uint64_t n = at(c.Rsp + 0x5B0) != 0 ? half_at(c.Rsp + 0x5B8) : 0;
            if (n <= 16 && before >= at(who + 0x68) && before <= at(who + 0x78) && hands >= at(who + 0x80) &&
                (hands - at(who + 0x80)) % 8 == 0 && hands <= at(who + 0x90) && hands + 8 * n <= at(who + 0x88)) {
                std::memset(reinterpret_cast<void*>(hands), 0, 8 * n);
                c.Rax = hands + 8 * n;
                c.Rdx = first;
                c.Rbp = who;
                c.R13 = who + 0x90;
                c.Rip = base + WORDS_AT;
                return true;
            }
        }
        *reinterpret_cast<volatile uint8_t*>(who + 0x10) = 2;
        c.Rip = base + DOOR_AT + 4;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// (That teller. 0: face not spied.)
inline uint32_t script_running(const CONTEXT& c) {
    __try {
        const uint64_t program = at(c.Rsp + 0x50);
        return program == 0 ? 0 : *reinterpret_cast<const volatile uint32_t*>(program + 0x10);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
// (How far he is in it. -1: not seen.)
inline uint32_t script_step_at(const CONTEXT& c) {
    __try {
        const uint64_t program = at(c.Rsp + 0x50), along = c.Rsi - 2 - at(program + 0xE8);
        return program != 0 && along < 0x100'0000 ? uint32_t(along) : UINT32_MAX;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return UINT32_MAX;
    }
}

}  // Namespace vicious::loader::waysout
