// Our code in place of the title's: the loader's calls (cpp\loader\detour.cpp)
// with the hook tables' own types, for every file of the program that places
// one. Each compares the bytes it replaces first, and is called before any
// title code runs.
//
// The calls answer with a text: empty when done, else why not, in the words
// the log uses.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>

#include "bridge/game.h"
#include "hle/common.h"

namespace vicious::app::place {

// The title's build that fixed addresses in the program's files are of (its
// image's BLAKE3).
inline constexpr std::string_view BUILD = "b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93";
// Whether `blake3_hex` (any case) is that build's.
bool known_build(std::string_view blake3_hex);

// What runs in place of the title's code: a function of ours, or a routine's
// address.
struct Hook {
    uintptr_t at;
    template <class R, class... A>
    Hook(R (*function)(A...)) : at(reinterpret_cast<uintptr_t>(function)) {}
    Hook(uintptr_t address) : at(address) {}
};
// Where the title's own function is kept, callable, once its entry is ours.
struct Original {
    uintptr_t* at;
    Original(uintptr_t& kept) : at(&kept) {}
    Original(std::atomic<uintptr_t>& kept) : at(reinterpret_cast<uintptr_t*>(&kept)) {}
};
static_assert(sizeof(std::atomic<uintptr_t>) == sizeof(uintptr_t));

using Code = std::span<const uint8_t>;

// Whether the title's bytes at `at` are these; at a table's function, its
// entry.
bool same(uintptr_t at, Code code);
bool same(uintptr_t base, const vicious_game_hooks_function& f);

// The function at `target`, which begins with `entry` (no address relative to
// the instruction in it), goes to `hook`; the title's stays callable at
// `original`.
std::string detour(uintptr_t target, Code entry, Hook hook, Original original);
std::string detour(uintptr_t base, const vicious_game_hooks_function& f, Hook hook, Original original);
// The same, the displaced instructions found by decoding the function, which
// ends at `end`.
std::string detour_within(uintptr_t target, uintptr_t end, Hook hook, Original original);
// The function is ours for good.
std::string replace(uintptr_t base, const vicious_game_hooks_function& f, Hook hook);
// The direct call at `target` (its five bytes `old`) calls `hook`.
std::string call(uintptr_t target, const uint8_t (&old)[5], Hook hook);
template <class Site>
std::string call(uintptr_t base, const Site& site, Hook hook) {
    return call(base + site.rva, site.bytes, hook);
}
// The instructions at `target` become a call of `stub`'s code.
std::string stub(uintptr_t target, Code old, Code stub);
// `now` written over `old`, of the same length.
std::string patch(uintptr_t at, Code old, Code now);

// A function of the title's and ours for it.
struct Function {
    const char* name;
    const vicious_game_hooks_function* title;
    Hook hook;
};
// "<name> at title+0x..".
std::string at_text(const char* name, uintptr_t rva);
// The table's function `f` detoured to `hook`, and said in the log of
// `target`: "hook: <name> at title+0x.. (<purpose>)", or, false, that it was
// not placed, why, and what is lost `without` it.
bool hooked(std::string_view target, uintptr_t base, const char* name, const vicious_game_hooks_function& f, Hook hook,
            Original original, std::string_view purpose, std::string_view without,
            hle::Level lost = hle::Level::Warn);
// The first function whose entry is not the code the table names, null when
// all are.
const Function* other_code(uintptr_t base, std::span<const Function> functions);
// Every function replaced, each said in the log as a hook of `piece`. An
// error's text when one could not be though its entry was compared; the ones
// before it stay replaced.
std::string replace_all(uintptr_t base, std::span<const Function> functions, std::string_view target,
                        std::string_view piece);

// Word of big beast's cave at `at`, on any notch.
template <class T>
T read(uintptr_t at) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(at), sizeof v);
    return v;
}

}  // namespace vicious::app::place
