// What this PC has: its memory and its logical processors, as every part of
// the program asks for them.
//
// VICIOUS_PLAY_AS (a tool, unset for a player) says less than there is, so a
// smaller PC is tried on this one: "cores=6 memory=16 card=6 bar=no", any of
// them. Cores: the process runs on that many of the PC's cores, both their
// threads. Memory: what is over that many GB is neither there nor free. Card:
// the card has that many GB. Bar: "no", the CPU writes nothing straight into
// the card's memory. Nothing else runs any slower for it.
#pragma once

#include <windows.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <thread>
#include <vector>

namespace vicious::core {

struct PlayAs {
    uint32_t cores = 0;   // 0: as many as there are
    uint64_t memory = 0;  // bytes, 0: all of it
    uint64_t card = 0;    // bytes, 0: all of it
    bool no_bar = false;
    bool any() const { return cores || memory || card || no_bar; }
};

// `of` read: words of a name, '=' and a value; what is not known is left out.
inline PlayAs play_as_of(std::string_view of) {
    PlayAs as;
    while (!of.empty()) {
        const size_t end = (std::min)(of.find_first_of(" ,;"), of.size());
        const std::string_view word = of.substr(0, end);
        of.remove_prefix((std::min)(end + 1, of.size()));
        const size_t eq = word.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string_view name = word.substr(0, eq), value = word.substr(eq + 1);
        uint64_t n = 0;
        bool number = !value.empty() && value.size() <= 4;
        for (const char c : value) {
            number &= c >= '0' && c <= '9';
            n = n * 10 + uint64_t(c - '0');
        }
        if (name == "bar") as.no_bar = value == "no";
        if (!number) continue;
        if (name == "cores") as.cores = uint32_t(n);
        if (name == "memory") as.memory = n << 30;
        if (name == "card") as.card = n << 30;
    }
    return as;
}

// (Read from the process's own block: it is asked for before the C runtime's
// copy is certain to stand.)
inline const PlayAs& play_as() {
    static const PlayAs as = [] {
        char text[128];
        const DWORD n = GetEnvironmentVariableA("VICIOUS_PLAY_AS", text, sizeof text);
        return n && n < sizeof text ? play_as_of(std::string_view(text, n)) : PlayAs{};
    }();
    return as;
}

// What `real` says of a PC with `most` bytes of memory: what is over it is in
// use by nobody and free for nobody.
inline void with_memory(MEMORYSTATUSEX& real, uint64_t most) {
    if (!most || real.ullTotalPhys <= most) return;
    const uint64_t over = real.ullTotalPhys - most;
    const auto less = [&](DWORDLONG& v) { v = v > over ? v - over : 0; };
    less(real.ullTotalPhys);
    less(real.ullAvailPhys);
    less(real.ullTotalPageFile);
    less(real.ullAvailPageFile);
    real.dwMemoryLoad = DWORD(100 - real.ullAvailPhys * 100 / real.ullTotalPhys);
}

// GlobalMemoryStatusEx.
inline bool memory_status(MEMORYSTATUSEX* out) {
    if (!GlobalMemoryStatusEx(out)) return false;
    with_memory(*out, play_as().memory);
    return true;
}

// std::thread::hardware_concurrency.
inline unsigned processors() {
    const unsigned all = std::thread::hardware_concurrency();
    if (!play_as().cores) return all;
    DWORD_PTR own = 0, system = 0;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &own, &system) || !own) return all;
    return (std::min)(all, unsigned(std::popcount(uint64_t(own))));
}

// The bytes a card of `own` bytes is taken for.
inline uint64_t card_memory(uint64_t own) { return play_as().card ? (std::min)(own, play_as().card) : own; }

// Binds the process to the first of the cores VICIOUS_PLAY_AS asks for, before
// anything asks how many there are.
inline void play_as_start() {
    uint32_t left = play_as().cores;
    DWORD len = 0;
    if (!left || GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &len) || !len) return;
    std::vector<uint64_t> words((len + 7) / 8);  // (the entries hold 8-byte masks)
    const auto* at = reinterpret_cast<const uint8_t*>(words.data());
    if (!GetLogicalProcessorInformationEx(
            RelationProcessorCore, reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(words.data()), &len))
        return;
    DWORD_PTR mask = 0;
    for (const uint8_t* end = at + len; at < end && left;) {
        const auto& core = *reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(at);
        if (core.Processor.GroupMask[0].Group == 0) mask |= core.Processor.GroupMask[0].Mask, --left;
        at += core.Size;
    }
    if (mask) SetProcessAffinityMask(GetCurrentProcess(), mask);
}

}  // namespace vicious::core
