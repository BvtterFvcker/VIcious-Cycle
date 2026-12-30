// (Hawk on branch. Sees what hunter rides, sees how many hunt him. Touches nothing.)
// (Hunter number times fence posts, plus post: small mark. 0xffff, no mark. Post says where bones start, how long bone.
// Cave men move bones while hawk looks: hand that takes bone may close empty, that is fine. Same hunter after look, or look is no look.)
// (Every number has footprint in cave wall, kCode. One footprint wrong: hawk sleeps.)
#include <windows.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <optional>
#include <span>
#include <string>

#include "hle/common.h"
#include "hle/guards/guards.h"
#include "hle/input/input.h"

namespace vicious::hle::input::whereabouts {
namespace {

constexpr const char* kTarget = "vicious_hle::modules::gameinput::whereabouts";

// (Hunter. Name on his neck, and is it hunter name.)
constexpr uint64_t kPlayer = 0xAB56E38, kHandle = 0x9C;
constexpr uint32_t kHandleType = 0x3E0000, kHandlePerson = 0x60000, kHandleIndex = 0x1FFFF;
// (Fence posts. Marks. Bones.)
constexpr uint64_t kColumns = 0xABBEECC, kRows = 0xABBEED8, kTables = 0xABBEEE8;
// (Post of beast under him: is he up, which beast.)
constexpr uint32_t kSits = 0x47, kSitsIn = 0x20;
constexpr uint64_t kSitsFlags = 0x10, kSitsVehicle = 0x898;
// (Post of angry tribe: how angry, most angry.)
constexpr uint32_t kSought = 0x4A;
constexpr uint64_t kSoughtLevel = 0x5F2C;
constexpr int32_t kLevelMost = 10;
// (Thing or beast; what beast.)
constexpr uint64_t kType = 0x30, kKind = 0xFA;
// (Beast to its breed; name on the breed.)
constexpr uint64_t kBreed = 0x20, kBreedName = 0x8;
constexpr uint8_t kTypeVehicle = 2;

// (Footprint: to bone of beast.)
constexpr uint8_t kSitsCode[] = {
    0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1, 0xFF, 0xFF,
    0x01, 0x00, 0x0F, 0xAF, 0x0D, 0x71, 0x79, 0xDE, 0x05, 0x48, 0x8B, 0x05, 0x76, 0x79, 0xDE, 0x05, 0x83, 0xC1,
    0x47, 0x0F, 0xB7, 0x04, 0x48, 0x48, 0x3D, 0xFF, 0xFF, 0x00, 0x00, 0x74, 0x17, 0x48, 0x8B, 0x0D, 0x70, 0x79,
    0xDE, 0x05, 0x48, 0x0F, 0xAF, 0x81, 0x78, 0x04, 0x00, 0x00, 0x48, 0x03, 0x81, 0x70, 0x04, 0x00, 0x00, 0xC3};
// (Footprint: beast from bone.)
constexpr uint8_t kVehicleCode[] = {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x47, 0xCE, 0x90, 0x04, 0x48, 0x85, 0xC0, 0x74, 0x23,
                                    0xF6, 0x40, 0x10, 0x20, 0x74, 0x14, 0x48, 0x8B, 0x88, 0x98, 0x08, 0x00, 0x00};
// (Footprint: to bone of angry tribe.)
constexpr uint8_t kSoughtCode[] = {
    0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1, 0xFF, 0xFF,
    0x01, 0x00, 0x0F, 0xAF, 0x0D, 0x31, 0x63, 0xC5, 0x05, 0x48, 0x8B, 0x05, 0x36, 0x63, 0xC5, 0x05, 0x83, 0xC1,
    0x4A, 0x0F, 0xB7, 0x04, 0x48, 0x48, 0x3D, 0xFF, 0xFF, 0x00, 0x00, 0x74, 0x17, 0x48, 0x8B, 0x0D, 0x30, 0x63,
    0xC5, 0x05, 0x48, 0x0F, 0xAF, 0x81, 0xA8, 0x04, 0x00, 0x00, 0x48, 0x03, 0x81, 0xA0, 0x04, 0x00, 0x00, 0xC3};
// (Footprint: hunter to how angry.)
constexpr uint8_t kLevelCode[] = {0x48, 0x8B, 0x05, 0xB7, 0x8C, 0x41, 0x05, 0x48, 0x85, 0xC0, 0x74, 0x1F, 0x48,
                                  0x89, 0xCE, 0x8B, 0x88, 0x9C, 0x00, 0x00, 0x00, 0xE8, 0xEC, 0xA9, 0x82, 0xFF,
                                  0x48, 0x85, 0xC0, 0x74, 0x0C, 0x8B, 0x80, 0x2C, 0x5F, 0x00, 0x00};
// (Footprint: beast with wing. Beast that swims.)
constexpr uint8_t kFliesCode[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x80, 0x79, 0x30, 0x02, 0x75, 0x16, 0x0F, 0xB6, 0x81, 0xFA, 0x00,
                                  0x00, 0x00, 0x83, 0xF8, 0x06, 0x77, 0x14, 0xBA, 0x62, 0x00, 0x00, 0x00, 0x0F, 0xA3, 0xC2};
constexpr uint8_t kFloatsCode[] = {0x0F, 0xB6, 0x87, 0xFA, 0x00, 0x00, 0x00, 0x04, 0xF7, 0x3C, 0x03, 0x72, 0x18};

struct Code {
    uintptr_t at;
    std::span<const uint8_t> bytes;
};
constexpr Code kCode[] = {{0x4DD7540, kSitsCode},  {0x4CA6F0, kVehicleCode}, {0x4F68B80, kSoughtCode},
                          {0x573E17A, kLevelCode}, {0x419FA50, kFliesCode},  {0x515D8D5, kFloatsCode}};

// (Hawk blinks. Man climbs slow.)
constexpr auto kEvery = std::chrono::milliseconds(50);

std::atomic<uintptr_t> g_base{0};
std::mutex g_lock;
// (What hawk saw last, and when.)
Now g_last;
std::chrono::steady_clock::time_point g_looked{};

// (Hand in cave. Maybe empty.)
template <class T>
std::optional<T> at(uint64_t from) {
    T v{};
    if (from < 0x10000 || (from >> 47) != 0 || from % alignof(T) != 0 || !guards::safe_read(from, &v, sizeof v)) return std::nullopt;
    return v;
}

// (Bone of this post, for this name.)
std::optional<uint64_t> row_of(uintptr_t base, uint32_t handle, uint32_t number) {
    const uint32_t index = handle & kHandleIndex;
    if ((handle & kHandleType) != kHandlePerson || index == kHandleIndex) return std::nullopt;
    const auto columns = at<uint32_t>(base + kColumns);
    const auto rows = at<uint64_t>(base + kRows), tables = at<uint64_t>(base + kTables);
    if (!columns || !rows || !tables || number >= *columns || *columns > 512) return std::nullopt;
    const auto row = at<uint16_t>(*rows + 2 * (uint64_t(index) * *columns + number));
    // (Where bones start, how long bone.)
    const auto table = at<std::array<uint64_t, 2>>(*tables + uint64_t(number) * 16);
    if (!row || *row == 0xFFFF || !table) return std::nullopt;
    const uint64_t first = (*table)[0], length = (*table)[1];
    if (first == 0 || length == 0 || length > 0x40000) return std::nullopt;
    return first + uint64_t(*row) * length;
}

// (One look. Other hunter after: no look.)
std::optional<Now> seen(uintptr_t base) {
    Now out;
    const auto player = at<uint64_t>(base + kPlayer);
    const auto handle = player ? at<uint32_t>(*player + kHandle) : std::nullopt;
    if (!handle || (*handle & kHandleType) != kHandlePerson) return out;
    out.there = true;
    if (const auto sits = row_of(base, *handle, kSits)) {
        const auto flags = at<uint32_t>(*sits + kSitsFlags);
        const auto vehicle = at<uint64_t>(*sits + kSitsVehicle);
        if (flags && (*flags & kSitsIn) != 0 && vehicle) {
            const auto type = at<uint8_t>(*vehicle + kType), kind = at<uint8_t>(*vehicle + kKind);
            if (type && *type == kTypeVehicle && kind) {
                out.kind = *kind;
                out.ride = ride_of(*kind);
                const auto breed = at<uint64_t>(*vehicle + kBreed);
                out.breed = breed && *breed ? at<uint32_t>(*breed + kBreedName).value_or(0) : 0;
            }
        }
    }
    if (const auto sought = row_of(base, *handle, kSought)) {
        const auto level = at<int32_t>(*sought + kSoughtLevel);
        if (level && *level >= 0 && *level <= kLevelMost) out.wanted = *level;
    }
    if (at<uint64_t>(base + kPlayer) != player || at<uint32_t>(*player + kHandle) != handle) return std::nullopt;
    return out;
}

}  // namespace

// (1 5 6 have wing. 9 10 11 swim. Rest to 8 walk on dirt.)
Ride ride_of(uint8_t kind) {
    switch (kind) {
        case 1: return Ride::Plane;
        case 5: return Ride::Helicopter;
        case 6: return Ride::Airship;
        case 9:
        case 10:
        case 11: return Ride::Boat;
        default: return kind <= 8 ? Ride::Land : Ride::Other;
    }
}

Now now() {
    const uintptr_t base = g_base.load(std::memory_order_acquire);
    if (base == 0) return {};
    std::lock_guard g(g_lock);
    const auto time = std::chrono::steady_clock::now();
    if (time - g_looked < kEvery) return g_last;
    g_looked = time;
    const std::optional<Now> look = seen(base);
    if (look && *look != g_last) {
        g_last = *look;
        std::string where = "on foot";
        if (!g_last.there) where = "not there";
        else if (g_last.ride != Ride::None) where = "in a vehicle of kind " + std::to_string(g_last.kind);
        log(Level::Debug, kTarget, "the player: " + where + ", wanted level " + std::to_string(g_last.wanted));
    }
    return g_last;
}

void install(uintptr_t base) {
    for (const Code& c : kCode)
        if (std::memcmp(reinterpret_cast<const void*>(base + c.at), c.bytes.data(), c.bytes.size()) != 0) {
            log(Level::Warn, kTarget,
                "the player's vehicle and wanted level are not read: the title's code at title+" + hex(c.at) + " is another");
            return;
        }
    g_base.store(base, std::memory_order_release);
    log(Level::Info, kTarget, "the player's kind of vehicle and wanted level are read, 20 times a second at most");
}

}  // namespace vicious::hle::input::whereabouts
