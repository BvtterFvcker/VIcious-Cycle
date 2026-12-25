// Where the player is and what the title's clock says, for the panel's
// position part and its line in a crash report (vicious_hle_player_place),
// whether they wear or keep one of some things (vicious_hle_player_has) and
// whether they are on foot (vicious_hle_player_on_foot).
// Reads only, each checked first: a menu, a load or a cut scene has no player.
//
// Title addresses (image base 0x140000000): the global 0x14ab56e38 holds the
// local player entity; its transform: right +0x40, forward +0x50, up +0x60,
// the position +0x70 packed as f32 local x, y, z, i16 cell x, cell y of 32 m.
// The clock: i32 hour, minute at 0x14ab5cdd0.
//
// A part of a person: the entity's handle (+0x9c) picks it in its pool (index
// words at *0x14abbeed8, so many an entity 0x14abbeecc; the pools' starts and
// strides at *0x14abbeee8). Part 0x47 +0x10 says whether they are in a vehicle
// (bit 0x20); part 0x12 +0x58 points at whose wardrobe their outfits are in.
// The wardrobes stand at *0x1478aba10 (how many: 0x1478aba18): the outfit worn
// now +0x20, a list of {outfit, handle} +0x10 (how many +0x18). An outfit's
// handle is an index and a generation into 0x1478a34d0: its things are
// {item, variation} pairs.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <optional>
#include <span>
#include <type_traits>

#include "bridge/hle.h"
#include "hle/guards/guards.h"

namespace vicious::hle {
namespace {

using V3 = std::array<float, 3>;

constexpr uint64_t PLAYER_AT = 0xab5'6e38, CLOCK_AT = 0xab5'cdd0;
constexpr size_t BASIS_AT = 0x40, BASIS_LEN = 0x40;
constexpr uint64_t USER_END = 0x8000'0000'0000;
constexpr double CELL = 32.0;
// How far a vector may be from unit length and right angles, and the world's
// sides.
constexpr float BASIS_TOLERANCE = 0.1f, XY_MOST = 20000.0f, Z_MOST = 3000.0f;
constexpr float DEGREES = 57.29577951308232f;

// `n` bytes at `at`, if they are committed and readable.
bool read(uintptr_t at, void* to, size_t n) {
    constexpr DWORD READABLE = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY | PAGE_READONLY |
                               PAGE_EXECUTE_READ;
    MEMORY_BASIC_INFORMATION info{};
    if (at + n < at || VirtualQuery(reinterpret_cast<const void*>(at), &info, sizeof info) == 0) return false;
    if (info.State != MEM_COMMIT || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0 || (info.Protect & READABLE) == 0 ||
        at + n > uintptr_t(info.BaseAddress) + info.RegionSize)
        return false;
    return guards::safe_read(at, to, n);
}

struct Image {
    uintptr_t base;
    size_t size;
};

std::optional<Image> title_image() {
    const uintptr_t base = vicious_hle_main_image();
    uint32_t nt = 0, signature = 0, size = 0;
    if (base == 0 || !guards::safe_read(base + 0x3c, &nt, 4) || nt > 0x1000) return std::nullopt;
    if (!guards::safe_read(base + nt, &signature, 4) || signature != 0x4550) return std::nullopt;
    if (!guards::safe_read(base + nt + 0x50, &size, 4)) return std::nullopt;
    return Image{base, size};
}

// A T at `at`, if it can be read.
template <class T>
    requires std::is_trivially_copyable_v<T>
std::optional<T> value(uint64_t at) {
    T v;
    if (at % alignof(T) != 0 || at == 0 || at >= USER_END || !read(uintptr_t(at), &v, sizeof v)) return std::nullopt;
    return v;
}

constexpr uint64_t PARTS_AN_ENTITY = 0xabb'eecc, PART_INDICES = 0xabb'eed8, POOLS = 0xabb'eee8, WARDROBES = 0x78a'ba10,
                   OUTFITS = 0x78a'34d0;
constexpr uint32_t ENTITY_KIND = 0x3e'0000, ENTITY_PERSON = 0x6'0000, ENTITY_INDEX = 0x1'ffff, OUTFIT_PART = 0x12, VEHICLE_PART = 0x47,
                   IN_VEHICLE = 0x20;
constexpr size_t WARDROBE_SIZE = 0x948, OUTFIT_SIZE = 0x80;
constexpr uint32_t WARDROBES_MOST = 64, KEPT_MOST = 256, WORN_MOST = 128;
struct Pair {
    uint32_t key, value;
};
// Where part `number` of the player is.
std::optional<uint64_t> part(const Image& image, uint32_t number) {
    const auto entity = value<uint64_t>(image.base + PLAYER_AT);
    const auto handle = entity ? value<uint32_t>(*entity + 0x9c) : std::nullopt;
    if (!handle || (*handle & ENTITY_KIND) != ENTITY_PERSON) return std::nullopt;
    const auto parts = value<uint32_t>(image.base + PARTS_AN_ENTITY);
    const auto indices = value<uint64_t>(image.base + PART_INDICES), pools = value<uint64_t>(image.base + POOLS);
    if (!parts || number >= *parts || !indices || !pools) return std::nullopt;
    const auto index = value<uint16_t>(*indices + 2 * (uint64_t(*handle & ENTITY_INDEX) * *parts + number));
    const auto pool = value<std::array<uint64_t, 2>>(*pools + number * 16);
    if (!index || *index == 0xffff || !pool) return std::nullopt;
    return (*pool)[0] + *index * (*pool)[1];
}

// Whether one of `things` is worn now (2) or in another outfit the player keeps
// (1), else 0; -1 without a player or their outfits. worn: how many things they
// wear.
int has(const Image& image, std::span<const uint32_t> things, uint32_t& worn) {
    const auto outfit_part = part(image, OUTFIT_PART);
    const auto whose = outfit_part ? value<uint64_t>(*outfit_part + 0x58) : std::nullopt;
    const auto who = whose ? value<uint32_t>(*whose) : std::nullopt;
    const auto wardrobes = value<uint64_t>(image.base + WARDROBES);
    const auto count = value<uint16_t>(image.base + WARDROBES + 8);
    const auto slots = value<uint32_t>(image.base + OUTFITS + 4);
    if (!who || !wardrobes || !count || !slots) return -1;
    for (uint32_t i = 0; i < std::min<uint32_t>(*count, WARDROBES_MOST); ++i) {
        const uint64_t at = *wardrobes + i * WARDROBE_SIZE;
        if (value<uint32_t>(at) != who) continue;
        const auto kept = value<uint64_t>(at + 0x10);
        const auto kept_count = value<uint16_t>(at + 0x18);
        const auto now = value<uint32_t>(at + 0x20);
        if (!kept || !kept_count || !now) return -1;
        int found = 0;
        for (uint32_t k = 0; k < std::min<uint32_t>(*kept_count, KEPT_MOST); ++k) {
            const auto one = value<Pair>(*kept + k * 16);
            const uint32_t slot = one ? one->value & 0xffff : *slots;
            const uint64_t outfit = image.base + OUTFITS + 8 + uint64_t(slot) * OUTFIT_SIZE;
            if (slot >= *slots || value<uint16_t>(outfit + 0x78) != uint16_t(one->value >> 16)) continue;
            const auto items = value<uint32_t>(outfit + 0x4c);
            const auto list = value<uint64_t>(outfit + 0x50);
            if (!items || !list) continue;
            if (one->key == *now) worn = *items;
            for (uint32_t n = 0; n < std::min(*items, WORN_MOST); ++n) {
                const auto thing = value<Pair>(*list + n * sizeof(Pair));
                if (thing && std::ranges::find(things, thing->key) != things.end()) found = std::max(found, one->key == *now ? 2 : 1);
            }
        }
        return found;
    }
    return -1;
}

float dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// The player's x, y, z and heading in degrees; none without a player whose
// vectors are a plausible basis and whose position is in the world.
std::optional<std::array<float, 4>> player(const Image& image) {
    uint64_t entity = 0;
    if (PLAYER_AT + 8 > image.size || !read(image.base + PLAYER_AT, &entity, 8)) return std::nullopt;
    if (entity == 0 || entity % 8 != 0 || entity >= USER_END) return std::nullopt;
    std::array<uint8_t, BASIS_LEN> raw;
    if (!read(uintptr_t(entity) + BASIS_AT, raw.data(), raw.size())) return std::nullopt;
    V3 right, forward, up, local;
    std::memcpy(right.data(), raw.data(), 12);
    std::memcpy(forward.data(), raw.data() + 0x10, 12);
    std::memcpy(up.data(), raw.data() + 0x20, 12);
    std::memcpy(local.data(), raw.data() + 0x30, 12);
    int16_t cell[2];
    std::memcpy(cell, raw.data() + 0x3c, 4);
    const auto unit = [](const V3& v) { return std::abs(std::sqrt(dot(v, v)) - 1.0f) <= BASIS_TOLERANCE; };
    const auto square = [](const V3& a, const V3& b) { return std::abs(dot(a, b)) <= BASIS_TOLERANCE; };
    if (!unit(right) || !unit(forward) || !unit(up) || !square(right, forward) || !square(right, up) || !square(forward, up))
        return std::nullopt;
    const float x = float(double(local[0]) + CELL * cell[0]), y = float(double(local[1]) + CELL * cell[1]), z = local[2];
    if (!(std::abs(x) <= XY_MOST && std::abs(y) <= XY_MOST && std::abs(z) <= Z_MOST)) return std::nullopt;
    return std::array<float, 4>{x, y, z, std::atan2(-forward[0], forward[1]) * DEGREES};
}

}  // namespace
}  // namespace vicious::hle

extern "C" uint32_t vicious_hle_player_place(float place[4], int32_t clock[2]) {
    using namespace vicious::hle;
    const auto image = title_image();
    if (!image) return 0;
    uint32_t got = 0;
    if (const auto p = player(*image)) {
        std::memcpy(place, p->data(), 16);
        got |= 1;
    }
    if (CLOCK_AT + 8 <= image->size && read(image->base + CLOCK_AT, clock, 8) && clock[0] >= 0 && clock[0] < 24 &&
        clock[1] >= 0 && clock[1] < 60)
        got |= 2;
    return got;
}

extern "C" int32_t vicious_hle_player_has(const uint32_t* things, uint32_t count, uint32_t* worn) {
    using namespace vicious::hle;
    const auto image = title_image();
    *worn = 0;
    return image && POOLS + 8 <= image->size ? has(*image, {things, count}, *worn) : -1;
}

extern "C" int32_t vicious_hle_player_on_foot(void) {
    using namespace vicious::hle;
    const auto image = title_image();
    if (!image || POOLS + 8 > image->size) return -1;
    const auto at = part(*image, VEHICLE_PART);
    const auto flags = at ? value<uint32_t>(*at + 0x10) : std::nullopt;
    return flags ? (*flags & IN_VEHICLE) == 0 : -1;
}
