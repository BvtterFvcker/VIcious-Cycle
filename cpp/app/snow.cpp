// The title's own unfinished snow (VICIOUS_SNOW, off): ground, falling or
// blizzard.
//
// The title has a pass that lays snow over the ground, roofs and low plants,
// and its weather knows an amount of snow, the cold (breath and exhaust show
// below about 3 degrees), dry roads and hail. None of its weathers asks for
// any of it, and two files of that pass are missing: its settings, and the map
// of where snow lies. So, once a frame after the weather's own update:
// - the pass gets the settings such a file would hold, and a white picture of
//   the title's as the map: snow wherever the pass draws;
// - near the camera, inside a region of the map, the pass asks for a finer map
//   that is missing too: there would be no snow within 150 m. The region is
//   moved off the map before the title starts;
// - the weather's amounts are held through the title's own overrides, each of
//   which means "none" below zero;
// - falling snow is the title's hail, lit white: hail scatters next to no
//   light and would fall dark. The sky is held overcast while it falls.
// All of it lives in the title's memory of this run: nothing of it is saved.
// Tree tops stay green, their programs know no snow.
#include "app/snow.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <format>
#include <string>
#include <string_view>

#include "app/place.h"
#include "app/weather.h"
#include "bridge/gpumirror.h"
#include "hle/common.h"

namespace vicious::app::snow {

namespace {

using hle::Level;
using Clock = std::chrono::steady_clock;

constexpr std::string_view TARGET = "app_weather";

// The title's places.
constexpr uintptr_t THE_SNOW = 0x92E'32C8, COVERAGE_CHANGED = 0x3A0'7550;
constexpr uintptr_t MAP = 0x916'5038, WHITE = 0x9F3'61D0, REGION = 0x617'6240;
constexpr uintptr_t SETTINGS[] = {0x916'5190, 0x916'51B0};
constexpr uintptr_t AMOUNT = 0xAB4'6408, DEGREES = 0xAB4'635C, WETNESS = 0xAB4'6410, INSTEAD = 0xAB4'6418;
constexpr uintptr_t WIND = 0x9E7'0E00, WIND_ON = WIND + 8;
constexpr uintptr_t FALLING = 0x9E6'FFD0, FALLING_AS = 0x9E6'FFE8;  // density, heaviness, hail; which kind
constexpr uintptr_t FLAKE_KINDS = 0x9E6'FC5C, FLAKES_AT = 0x9E6'FC60, FLAKES_ON_CARD = 0x9E6'F0E8;
// In the snow's object.
constexpr uintptr_t COVERAGE = 0x220, COVERAGE_USED = 0x228, PICTURES = 0x840;
constexpr uintptr_t LAYERS[] = {0x2A0, 0x2A8, 0x2B0};

constexpr uint32_t OVERCAST = 0xBB89'8D2D, HAIL = 0x62F8'544C;

// The bytes that name each of the places above.
struct Known {
    uintptr_t at;
    std::array<uint8_t, 16> code;
};
constexpr Known KNOWN[] = {
    {0x577'87A0, {0xE8, 0x5B, 0x21, 0x00, 0x00, 0x48, 0x89, 0x35, 0x1C, 0xAB, 0xB6, 0x03, 0x48, 0x89, 0xF1, 0x48}},  // the snow's object
    {0x3A0'7550, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40, 0xC5, 0xF8, 0x57, 0xC0, 0x48, 0x89, 0xCE, 0xC5, 0xF8}},  // its coverage changed
    {0x3A0'7563, {0x03, 0x00, 0x00, 0x8B, 0x81, 0x20, 0x02, 0x00, 0x00, 0x48, 0x83, 0xF8, 0x03, 0x0F, 0x87, 0x00}},  // (which it reads)
    {0x3A0'7D10, {0x48, 0x8B, 0x05, 0x21, 0xD3, 0x75, 0x05, 0x48, 0x85, 0xC0, 0x75, 0x07, 0x48, 0x8B, 0x05, 0x4D}},  // the map
    {0x3A0'7945, {0xC5, 0xF8, 0x28, 0x05, 0xF3, 0xE8, 0x76, 0x02, 0xC5, 0xF8, 0x11, 0x05, 0x93, 0xD8, 0x75, 0x05}},  // the region
    {0x0FF'9869, {0x48, 0x83, 0x3D, 0x1F, 0xB9, 0x16, 0x08, 0x00, 0x74, 0x16, 0xC5, 0xFA, 0x10, 0xB9, 0xE8, 0x03}},  // the settings
    {0x0FF'98D1, {0x48, 0x8B, 0x05, 0xD8, 0xB8, 0x16, 0x08, 0xC5, 0xE8, 0x57, 0xD2, 0xC5, 0xFA, 0x58, 0xC0, 0xC5}},
    {0x1F6'D020, {0x48, 0x83, 0xEC, 0x28, 0xC5, 0xFA, 0x10, 0x05, 0xDC, 0x93, 0xBD, 0x08, 0xC5, 0xF0, 0x57, 0xC9}},  // the amount
    {0x237'137E, {0xC5, 0xFA, 0x10, 0x05, 0xD6, 0x4F, 0x7D, 0x08, 0xC5, 0xF8, 0x2E, 0x05, 0x72, 0x9B, 0xDE, 0x03}},  // the degrees
    {0x0D7'4C1B, {0xC5, 0xFA, 0x10, 0x3D, 0xED, 0x17, 0xDD, 0x09, 0xC5, 0xF8, 0x57, 0xC0, 0xC5, 0xF8, 0x2E, 0xF8}},  // the wetness
    {0x237'2402, {0x48, 0x8D, 0x0D, 0x97, 0xE9, 0xAF, 0x07, 0xC5, 0xFA, 0x11, 0x44, 0x81, 0x60, 0xC6, 0x44, 0x08}},  // the wind
    {0x0E5'F923, {0xC5, 0x78, 0x28, 0x0D, 0xA5, 0x06, 0x01, 0x09, 0x84, 0xDB, 0x0F, 0x85, 0xB8, 0x01, 0x00, 0x00}},  // what falls
    {0x0E5'F9BC, {0x8B, 0x05, 0x26, 0x06, 0x01, 0x09, 0x85, 0xC0, 0x0F, 0x49, 0xFB, 0x0F, 0x49, 0xF0, 0x00, 0x00}},  // as which kind
    {0x15D'FA77, {0x8B, 0x3D, 0xDF, 0x01, 0x89, 0x08, 0x48, 0x69, 0xDF, 0x10, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00}},  // the kinds' number
    {0x15D'FB40, {0xE8, 0x8B, 0x0F, 0x4F, 0xFF, 0x48, 0x89, 0x05, 0x9C, 0xF5, 0x88, 0x08, 0x48, 0x85, 0xF6, 0x74}},  // their copy for the card
    {0x15E'AAD2, {0x4C, 0x8B, 0x3D, 0x87, 0x51, 0x88, 0x08, 0x48, 0x89, 0x7C, 0x24, 0x28, 0x4B, 0x8D, 0x7C, 0xED}},  // the kinds
};

uintptr_t BASE = 0;
std::atomic<bool> ON{false};

// What each choice asks of the title.
struct Wish {
    std::string_view name;
    uint32_t coverage;  // 2 everywhere, 3 everywhere and deep
    float amount, degrees, wind;
    std::array<float, 3> falling;
    bool falls;
};
constexpr Wish WISHES[] = {
    {"on the ground", 2, 0.5f, -2.0f, 0.0f, {}, false},
    {"falling", 2, 1.0f, -5.0f, 7.0f, {0.7f, 0.6f, 1.0f}, true},
    {"blizzard", 3, 1.0f, -12.0f, 18.0f, {1.0f, 1.0f, 1.0f}, true},
};
const Wish* WISH = nullptr;

template <class T>
volatile T& word(uintptr_t rva) {
    return *reinterpret_cast<volatile T*>(BASE + rva);
}
// A value at an address the title gave, if there is still memory behind it.
template <class T>
bool take(uintptr_t at, T& out) {
    SIZE_T got = 0;
    return at >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), &out, sizeof out, &got) && got == sizeof out;
}
template <class T>
void put(uintptr_t at, const T& v) {
    std::memcpy(reinterpret_cast<void*>(at), &v, sizeof v);
}

// The settings of the snow's layer: strength 1, whole to 180 m and gone at 210.
constexpr float FADE_FROM = 180.0f, FADE_TO = 210.0f, NEAR_FROM = 50.0f, NEAR_TO = 150.0f;
struct alignas(16) Settings {
    float strength = 1.0f, a = 0.25f, b = 1.0f, c = 1.0f, d = 1.25f, e = 2.0f, f = 0.5f;
    float fade_from = FADE_FROM, fade_to = FADE_TO, near_from = NEAR_FROM, near_to = NEAR_TO, g = 0.0f;
    uint32_t on = 1, h = 0, i = 0;
    float scale = 1.0f;
};
static_assert(sizeof(Settings) == 0x40);
Settings SETTINGS_OF_OURS;

// The same as the title packs them for the card: one layer, twice.
std::array<float, 26> packed(bool fades) {
    const float slope = fades ? 1.0f / (FADE_TO - FADE_FROM) : 1.0f, from = fades ? -FADE_FROM * slope : -9999.0f;
    const std::array<float, 13> one = {1.0f, slope, from, NEAR_FROM, NEAR_TO, 1.0f, 0.25f, 1.0f, 1.0f, 1.25f, 2.0f, 0.5f, 0.0f};
    std::array<float, 26> two;
    std::copy(one.begin(), one.end(), std::copy(one.begin(), one.end(), two.begin()));
    return two;
}

// The pass's coverage, settings and map, where they are not ours yet.
bool lay(uintptr_t snow) {
    uint32_t coverage = 0;
    uintptr_t pictures = 0;
    if (!take(snow + COVERAGE, coverage) || !take(snow + PICTURES, pictures)) return false;
    if (coverage != WISH->coverage) {
        const auto changed = reinterpret_cast<void (*)(uintptr_t)>(BASE + COVERAGE_CHANGED);
        // (From one coverage to another by way of none: the old map is let go.)
        if (coverage >= 2) {
            put(snow + COVERAGE, uint32_t(0));
            changed(snow);
        }
        put(snow + COVERAGE_USED, uint8_t(1));
        put(snow + COVERAGE, WISH->coverage);
        changed(snow);
    }
    for (const uintptr_t at : SETTINGS)
        if (word<uintptr_t>(at) == 0) word<uintptr_t>(at) = reinterpret_cast<uintptr_t>(&SETTINGS_OF_OURS);
    for (size_t i = 0; i < std::size(LAYERS); ++i) {
        // (The title's memory behind the card's buffer, all zero as the file is missing.)
        uintptr_t buffer = 0, memory = 0;
        std::array<float, 26> now{};
        if (!take(snow + LAYERS[i], buffer) || !take(buffer + 0x18, memory) || !take(memory, now) || now[0] != 0.0f) continue;
        put(memory, packed(i == 0));
    }
    // The pass waits for pictures of an older kind, which never come; it only asks whether there are any.
    if (pictures == 0) put(snow + PICTURES, uintptr_t(1));
    if (const uintptr_t white = word<uintptr_t>(WHITE); white != 0 && word<uintptr_t>(MAP) == 0) word<uintptr_t>(MAP) = white;
    return true;
}

// Hail as white flakes, in the card's copy of the kinds of falling things.
void whiten() {
    struct Light {
        std::array<float, 4> scatters, scatters_by, takes, takes_by;
    };
    constexpr uintptr_t KIND_BYTES = 0x240, CARD_BYTES = 0x110, LIGHT = 0x78, SOLID = 0xD0;
    static_assert(LIGHT + sizeof(Light) <= SOLID);
    // (Scattered and taken together 10, scattered 3.5 times that: as bright as the snow on the ground under the same sky.)
    constexpr Light WHITE_LIGHT = {{35.0f, 35.0f, 35.0f, 0.0f}, {1, 1, 1, 1}, {-25.0f, -25.0f, -25.0f, 0.0f}, {1, 1, 1, 1}};
    const uint32_t count = word<uint32_t>(FLAKE_KINDS);
    const uintptr_t kinds = word<uintptr_t>(FLAKES_AT), buffer = word<uintptr_t>(FLAKES_ON_CARD);
    uintptr_t memory = 0;
    if (count == 0 || count > 256 || kinds == 0 || !take(buffer + 0x18, memory) || memory == 0) return;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t name = 0;
        if (!take(kinds + i * KIND_BYTES, name)) return;
        if (name != HAIL) continue;
        const uintptr_t entry = memory + i * CARD_BYTES;
        std::array<uint8_t, CARD_BYTES> all;
        if (!take(entry, all)) return;
        Light light;
        float solid;
        std::memcpy(&light, all.data() + LIGHT, sizeof light);
        std::memcpy(&solid, all.data() + SOLID, sizeof solid);
        if (std::memcmp(&light, &WHITE_LIGHT, sizeof light) == 0 && solid == 1.0f) return;
        put(entry + LIGHT, WHITE_LIGHT);
        put(entry + SOLID, 1.0f);
        // Told as the title tells the end of a write: the buffer goes to the card again.
        vicious_gpu_wcheap_lock lock{};
        lock.ptr = entry;
        lock.size = CARD_BYTES;
        lock.mode = 2;
        vicious_gpu_wcheap_unlocking(&lock);
        return;
    }
}

}  // namespace

void after_weather() {
    if (!ON.load(std::memory_order_acquire)) return;
    // The world runs a few seconds first.
    const Clock::time_point now = Clock::now();
    static const Clock::time_point first = now;
    if (now - first < std::chrono::seconds(3)) return;
    const uintptr_t snow = word<uintptr_t>(THE_SNOW);
    if (snow == 0) return;
    static Clock::time_point looked{};
    static bool lies = false;
    if (now - looked >= std::chrono::milliseconds(250)) {
        looked = now;
        lies = lay(snow);
        if (lies && WISH->falls) {
            whiten();
            // The overcast sky, by the title's number for it.
            if (const int32_t sky = weather::type_named(OVERCAST); sky >= 0) word<int32_t>(INSTEAD) = sky;
        }
        static bool said = false;
        if (lies && !said) {
            said = true;
            hle::log(Level::Info, TARGET, std::format("snow: {}, coverage {}, sky {}", WISH->name, WISH->coverage, int32_t(word<int32_t>(INSTEAD))));
        }
    }
    if (!lies) return;
    word<float>(AMOUNT) = WISH->amount;
    word<float>(DEGREES) = WISH->degrees;
    word<float>(WETNESS) = 0.0f;
    if (!WISH->falls) return;
    word<float>(WIND) = WISH->wind;
    word<uint8_t>(WIND_ON) = 1;
    for (size_t i = 0; i < 3; ++i) word<float>(FALLING + i * 4) = WISH->falling[i];
    word<int32_t>(FALLING_AS) = -1;
}

void install(uintptr_t base) {
    const std::string asked = hle::env_trimmed("VICIOUS_SNOW").value_or("0");
    if (asked.size() != 1 || asked[0] < '1' || asked[0] > '3') return;
    WISH = &WISHES[asked[0] - '1'];
    const auto left_out = [](const std::string& why) { hle::log(Level::Warn, TARGET, "snow: left out: " + why); };
    if (!weather::placed()) return left_out("the weather's own update is not hooked (VICIOUS_WEATHER_FIX)");
    BASE = base;
    for (const Known& k : KNOWN) {
        // (Zeroes at the end are no code.)
        size_t n = k.code.size();
        while (n > 0 && k.code[n - 1] == 0) --n;
        if (!place::same(base + k.at, {k.code.data(), n})) return left_out(std::format("title+{:#x} is other code", k.at));
    }
    // x and y from, x and y to: as wide as before, so nothing divides by zero.
    constexpr std::array<float, 4> HERE = {-3584.0f, -4096.0f, 4608.0f, 4096.0f}, AWAY = {1.0e6f, 1.0e6f, 1.0e6f + 8192.0f, 1.0e6f + 8192.0f};
    const auto bytes = [](const std::array<float, 4>& v) { return place::Code{reinterpret_cast<const uint8_t*>(v.data()), sizeof v}; };
    if (const std::string no = place::patch(base + REGION, bytes(HERE), bytes(AWAY)); !no.empty()) return left_out(no);
    ON.store(true, std::memory_order_release);
}

}  // namespace vicious::app::snow
