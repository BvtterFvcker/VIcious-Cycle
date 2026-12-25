// The title's own statistics (its save's totals), read by name.
//
// Title addresses (image base 0x140000000): the global 0x14a922f98 holds the
// store; the lookups take the store + 8 and a key of three hashes (name, sub,
// scope). A statistic is kept once a scope (the game mode, a character...): the
// store's scopes stand at +0x40 (how many: +0x68), the ones every add also goes
// to at +0x2014 (+0x201c). A scope of the title's "current..." names is
// replaced by the one it stands for.
#include "app/titlestats.h"

#include <algorithm>
#include <cstring>

#include "app/place.h"

namespace vicious::app::titlestats {
namespace {

constexpr uintptr_t STORE = 0xA92'2F98;
constexpr size_t LOOKUPS = 8, SCOPES = 0x40, SCOPE_COUNT = 0x68, SHARED = 0x2014, SHARED_COUNT = 0x201C;
constexpr uint32_t SCOPES_MOST = 10, SHARED_MOST = 2;

struct Key {
    uint32_t name, sub, scope;
};
// The kind of a statistic's number, 0 without one; its number as each kind.
using KindOf = uint8_t (*)(void* lookups, Key* key);
using I32Of = int32_t (*)(void* lookups, Key* key);
using I64Of = int64_t (*)(void* lookups, Key* key);
constexpr uint8_t KIND_I32 = 1, KIND_I64 = 9;

constexpr uintptr_t KIND_OF = 0x505'9F80, I32_OF = 0xCA'3740, I64_OF = 0x330'7B70;
constexpr uint8_t KIND_OF_CODE[16] = {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x47, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x37, 0x48, 0x8B};
// push rsi; push rdi; push rbx; sub rsp, 0x30; mov rsi, rdx; lea rbx, [rsp +
// 0x24]; mov rdi, rcx: the same for both.
constexpr uint8_t NUMBER_OF_CODE[15] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x89, 0xD6, 0x48, 0x8D, 0x5C, 0x24, 0x24};
// What tells the two apart: the slot each calls (call [rdx + 0x68], + 0x70).
constexpr uintptr_t I32_SLOT = 0xCA'377F, I64_SLOT = 0x330'7BAF;
constexpr uint8_t I32_SLOT_CODE[3] = {0xFF, 0x52, 0x68}, I64_SLOT_CODE[3] = {0xFF, 0x52, 0x70};

// The scopes' names the title replaces by a current one ("currentcharacter" is
// 0x1bc9157f).
constexpr uint32_t CURRENT[] = {0xD609'028B, 0x1BC9'157F, 0x994E'DFE1, 0xAE23'4CBF};

uintptr_t BASE = 0;

uint64_t in_scope(void* lookups, Key key) {
    Key asked = key;
    const uint8_t kind = reinterpret_cast<KindOf>(BASE + KIND_OF)(lookups, &asked);
    asked = key;
    int64_t n = 0;
    if (kind == KIND_I32)
        n = reinterpret_cast<I32Of>(BASE + I32_OF)(lookups, &asked);
    else if (kind == KIND_I64)
        n = reinterpret_cast<I64Of>(BASE + I64_OF)(lookups, &asked);
    return uint64_t(std::max<int64_t>(n, 0));
}

}  // namespace

bool install(uintptr_t base) {
    if (!place::same(base + KIND_OF, KIND_OF_CODE) || !place::same(base + I32_OF, NUMBER_OF_CODE) ||
        !place::same(base + I64_OF, NUMBER_OF_CODE) || !place::same(base + I32_SLOT, I32_SLOT_CODE) ||
        !place::same(base + I64_SLOT, I64_SLOT_CODE))
        return false;
    BASE = base;
    return true;
}

uint64_t total(uint32_t name, uint32_t sub) {
    if (BASE == 0) return 0;
    auto* const store = *reinterpret_cast<uint8_t* const*>(BASE + STORE);
    if (store == nullptr) return 0;
    uint64_t most = 0;
    for (const uint32_t scope : CURRENT) most = std::max(most, in_scope(store + LOOKUPS, {name, sub, scope}));
    const auto listed = [&](size_t at, size_t count_at, uint32_t limit) {
        uint32_t count = 0;
        std::memcpy(&count, store + count_at, sizeof count);
        for (uint32_t i = 0; i < std::min(count, limit); ++i) {
            uint32_t scope = 0;
            std::memcpy(&scope, store + at + i * sizeof scope, sizeof scope);
            most = std::max(most, in_scope(store + LOOKUPS, {name, sub, scope}));
        }
    };
    listed(SCOPES, SCOPE_COUNT, SCOPES_MOST);
    listed(SHARED, SHARED_COUNT, SHARED_MOST);
    return most;
}

}  // namespace vicious::app::titlestats
