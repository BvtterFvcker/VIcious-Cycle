// The title's own control table, read only.
//
// The title keeps a control for each thing a player can do, and for each key or
// button of its devices the mappings that press one. Which mappings are on
// follows the moment: a lock being picked has its own. Two things are read from
// it on the title's input thread, inside the lock the title holds for its own
// update: whether the right stick moves something else than the look (a lock, a
// fishing reel, a safe); which button jumps, which tells the button layout
// chosen in the title's menu; and which buttons pedal and brake a bicycle.
//
// The pad's button that reloads also hits. For a key that does only one of them
// the title is told the other is not allowed for a moment: it asks one function
// about each of its controls whenever something changed, as it does for scripts.
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "bridge/loader.h"
#include "hle/common.h"
#include "hle/input/input.h"

namespace vicious::hle::input::controls {
namespace {

constexpr const char* kTarget = "vicious_hle::modules::gameinput::controls";

// The title's hash of a name: one byte after another, lower case.
constexpr uint32_t named(std::string_view name) {
    uint32_t h = 0;
    for (const char c : name) {
        h += uint8_t(c >= 'A' && c <= 'Z' ? c + 32 : c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}

constexpr uint32_t kJump = named("INPUT_JUMP");
static_assert(kJump == 0xD9D0E1C0);
constexpr uint32_t kReload = named("INPUT_RELOAD");
static_assert(kReload == 0xE30CD707);
// Every blow of the title's list of controls, blocking left out.
constexpr uint32_t kBlows[] = {0xC70BFBB8, 0xB2F377E8, 0x215BD5F2, 0x72C288E6, 0xD5D78128, 0x80C76958, 0xC64F875D, 0xEF3A81B7,
                               0x2277FAE9, 0x931F4D4D, 0x8440EEED, 0xADEAF48C, 0x4D437B2C, 0x98F5E04C, 0xE7172434, 0x74DBAFDD};
constexpr uint32_t kPedal = named("INPUT_VEH_PUSHBIKE_PEDAL"), kCycleBrake = named("INPUT_VEH_PUSHBIKE_REAR_BRAKE");
// What the right stick moves in the small games.
constexpr uint32_t kStickGames[] = {
    named("INPUT_LOCKPICK_RIGHT_LR"), named("INPUT_LOCKPICK_RIGHT_UD"), named("INPUT_LOCKPICK_LR"),
    named("INPUT_LOCKPICK_UD"), named("INPUT_SLIMJIM_LR"), named("INPUT_SLIMJIM_UD"), named("INPUT_VEH_LOCKPICK_LR"),
    named("INPUT_VEH_LOCKPICK_UD"), named("INPUT_VEH_SLIMJIM_LR"), named("INPUT_VEH_SLIMJIM_UD"),
    named("INPUT_VEH_HOTWIRE_LR"), named("INPUT_VEH_HOTWIRE_UD"), named("INPUT_VEH_HOTWIRE_RIGHT_LR"),
    named("INPUT_VEH_HOTWIRE_RIGHT_UD"), named("INPUT_HOTWIRE_LR"), named("INPUT_HOTWIRE_UD"),
    named("INPUT_HOTWIRE_RIGHT_LR"), named("INPUT_HOTWIRE_RIGHT_UD"), named("INPUT_SAFE_CRACK_LR"),
    named("INPUT_SAFE_CRACK_UD"), named("INPUT_SAFE_DIAL_LR"), named("INPUT_SAFE_DIAL_UD"),
    named("INPUT_MINIGAME_FISHING_RIGHT_AXIS_X"), named("INPUT_MINIGAME_FISHING_RIGHT_AXIS_Y"),
    named("INPUT_MINIGAME_ROTATE_RIGHT_STICK_X"), named("INPUT_MINIGAME_ROTATE_RIGHT_STICK_Y"),
    named("INPUT_MINIGAME_RIGHT_AXIS_X"), named("INPUT_MINIGAME_RIGHT_AXIS_Y"),
};

// Pad buttons and sticks as the title numbers its devices' keys.
constexpr uint32_t kButtons = 0x3000, kButtonA = 0x3006, kButtonX = 0x3007, kButtonsEnd = 0x3010, kRightX = 0x3012, kRightY = 0x3013;
// Their bits, in that order; 0 for the triggers.
constexpr uint32_t kBits[kButtonsEnd - kButtons] = {
    UP, RIGHT, DOWN, LEFT, Y, B, A, X,
    LEFT_SHOULDER, 0, LEFT_STICK, RIGHT_SHOULDER, 0, RIGHT_STICK, VIEW, MENU,
};

std::atomic<bool> g_stick_game{false};
std::atomic<Layout> g_layout{Layout::Unknown};
std::atomic<uint32_t> g_pedal{0}, g_cycle_brake{0}, g_reload{0};
// What a key wants switched off, and what the title was told.
std::atomic<uint32_t> g_off_wanted{0}, g_off{0};
std::atomic<bool> g_can_switch{false};
// Whether a control may be used (the control, how much it takes), and the byte
// that has the title ask again for all of them.
constexpr uintptr_t ALLOWED = 0x1D66C0, CHANGED = 0xAB7A317;
constexpr uint8_t kAllowedBegins[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28};
uintptr_t g_base = 0;

template <class T>
T at(uintptr_t from) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(from), sizeof v);
    return v;
}
bool ptr_ok(uint64_t p) { return p >= 0x10000 && (p >> 47) == 0 && (p & 3) == 0; }

// The controls: 0x160 bytes each, their name's hash at +0x128 and at +0x158 a
// bit that is off while the title does not take them.
struct Controls {
    size_t count = 0;
    uintptr_t first = 0;

    static Controls read() {
        Controls c;
        const auto count = at<uint32_t>(g_base + 0xAB77BD4);
        const auto first = at<uint64_t>(g_base + 0xAB77BD8);
        if (count > 0 && count < 20'000 && ptr_ok(first)) c.count = count, c.first = uintptr_t(first);
        return c;
    }
    uint32_t hash(size_t i) const { return at<uint32_t>(first + i * 0x160 + 0x128); }
    bool taken(size_t i) const { return (at<uint8_t>(first + i * 0x160 + 0x158) & 2) != 0; }
};

// Every mapping under a key from `from` to `to`: `each(key, control, on)`.
template <class Each>
void mappings(uint32_t from, uint32_t to, Each&& each) {
    const size_t groups = at<uint32_t>(g_base + 0xAB77E80) & 0x0FFFFFFF;
    const auto first = at<uint64_t>(g_base + 0xAB77E88);
    if (groups == 0 || groups >= 4096 || !ptr_ok(first)) return;
    for (size_t g = 0; g < groups; ++g) {
        // Sixteen places a group: a byte each that says it is in use, then the records.
        const uintptr_t group = uintptr_t(first) + g * 0x790;
        for (size_t i = 0; i < 16; ++i) {
            if (at<uint8_t>(group + i) >= 0x80) continue;
            const uintptr_t record = group + 0x10 + i * 0x78;
            const auto key = at<uint32_t>(record);
            if (key < from || key > to) continue;
            for (const size_t list : {size_t(0x0C), size_t(0x1C)}) {
                const auto count = at<uint32_t>(record + list);
                const auto items = at<uint64_t>(record + list + 4);
                if (count == 0 || count > 256 || !ptr_ok(items)) continue;
                for (uint32_t k = 0; k < count; ++k)
                    if (const auto mapping = at<uint64_t>(uintptr_t(items) + k * 8); ptr_ok(mapping))
                        each(key, size_t(at<uint16_t>(uintptr_t(mapping) + 0x18)), at<uint8_t>(uintptr_t(mapping) + 0x41) == 1);
            }
        }
    }
}

// The places of the controls looked for, found again when their number changes.
struct Places {
    size_t of = 0;
    std::optional<size_t> jump, pedal, brake, reload;
    std::vector<size_t> games;

    void find(const Controls& c) {
        if (of == c.count) return;
        of = c.count, jump.reset(), pedal.reset(), brake.reset(), reload.reset(), games.clear();
        for (size_t i = 0; i < c.count; ++i) {
            const uint32_t h = c.hash(i);
            if (h == kJump) jump = i;
            if (h == kReload) reload = i;
            if (h == kPedal) pedal = i;
            if (h == kCycleBrake) brake = i;
            if (std::find(std::begin(kStickGames), std::end(kStickGames), h) != std::end(kStickGames)) games.push_back(i);
        }
        log(Level::Debug, kTarget, "controls: " + std::to_string(c.count) + " in the title's table, " + std::to_string(games.size()) +
                                       " of its small games' right stick, jump " + (jump ? "there" : "not there"));
    }
};

// (Tribe asks: may he? For blink we say no: no fist, or no arrow fill.)
void allowed(vicious_loader_regs_t* regs) {
    const uint32_t off = g_off.load(std::memory_order_relaxed);
    if (off == 0) return;
    const uint32_t h = at<uint32_t>(uintptr_t(regs->rcx) + 0x128);
    if (((off & RELOAD_OFF) != 0 && h == kReload) ||
        ((off & MELEE_OFF) != 0 && std::find(std::begin(kBlows), std::end(kBlows), h) != std::end(kBlows)))
        regs->rdx = 0x7FFFFFFF;
}

// What stands under the reload's button beside it, said when it changes.
void say_beside(const Controls& c, uint32_t key) {
    static std::vector<uint32_t> last;
    static int said = 0;
    std::vector<uint32_t> now;
    mappings(key, key, [&](uint32_t, size_t control, bool on) {
        if (on && control < c.count && c.taken(control)) now.push_back(c.hash(control));
    });
    std::sort(now.begin(), now.end());
    now.erase(std::unique(now.begin(), now.end()), now.end());
    if (said >= 12 || now == last) return;
    ++said, last = now;
    std::string line;
    for (const uint32_t h : now)
        line += " " + hex(h) + (h == kReload ? " (reload)" : std::find(std::begin(kBlows), std::end(kBlows), h) != std::end(kBlows) ? " (a blow)" : "");
    log(Level::Info, kTarget, "controls: under the reload's button now:" + line);
}

void look() {
    static Places places;
    static uint32_t calls = 0;
    const Controls c = Controls::read();
    if (c.count == 0) return;
    places.find(c);
    if (const uint32_t off = g_off_wanted.load(std::memory_order_relaxed); off != g_off.load(std::memory_order_relaxed)) {
        // The title asks for every control later in this same update.
        *reinterpret_cast<uint8_t*>(g_base + CHANGED) = 1;
        g_off.store(off, std::memory_order_relaxed);
    }
    bool game = false;
    mappings(kRightX, kRightY, [&](uint32_t, size_t control, bool on) {
        game = game || (on && control < c.count && std::find(places.games.begin(), places.games.end(), control) != places.games.end() &&
                        c.taken(control));
    });
    if (g_stick_game.exchange(game, std::memory_order_relaxed) != game)
        log(Level::Info, kTarget, game ? "controls: the right stick is a small game's now" : "controls: the right stick is the look's again");
    // The buttons: once in 16 updates. (The title hangs a control under its
    // button only while it can be used.)
    if ((calls++ & 15) != 0 || !places.jump) return;
    uint32_t button = 0, pedal = 0, brake = 0, reload = 0;
    mappings(kButtons, kButtonsEnd - 1, [&](uint32_t key, size_t control, bool) {
        if (control == *places.jump && (button == 0 || key == kButtonA || key == kButtonX)) button = key;
        if (places.reload && control == *places.reload) reload = key;
        if (places.pedal && control == *places.pedal) pedal |= kBits[key - kButtons];
        if (places.brake && control == *places.brake) brake |= kBits[key - kButtons];
    });
    if (reload != 0) {
        g_reload.store(kBits[reload - kButtons], std::memory_order_relaxed);
        if (g_can_switch.load(std::memory_order_relaxed)) say_beside(c, reload);
    }
    g_cycle_brake.store(brake, std::memory_order_relaxed);
    if (g_pedal.exchange(pedal, std::memory_order_relaxed) != pedal && pedal != 0)
        log(Level::Info, kTarget, "controls: a bicycle, pedalled with button bits " + hex(pedal) + ", braked with " + hex(brake));
    if (button == 0) return;
    const Layout now = button == kButtonA ? Layout::Standard : button == kButtonX ? Layout::Classic : Layout::Unknown;
    if (g_layout.exchange(now, std::memory_order_relaxed) != now)
        log(Level::Info, kTarget, "controls: the button layout in the title's menu is " +
                                      std::string(now == Layout::Standard  ? "standard (A jumps)"
                                                  : now == Layout::Classic ? "classic (X jumps)"
                                                                           : "one of its own, jump on button " + std::to_string(button - kButtons)));
}

void asked(vicious_loader_regs_t*) { look(); }

}  // namespace

bool stick_game() { return g_stick_game.load(std::memory_order_relaxed); }
Layout layout() { return g_layout.load(std::memory_order_relaxed); }
uint32_t reload_button() {
    const uint32_t b = g_reload.load(std::memory_order_relaxed);
    return b != 0 ? b : layout() == Layout::Classic ? B : X;
}
bool can_switch_off() { return g_can_switch.load(std::memory_order_relaxed); }
void switch_off(uint32_t what) { g_off_wanted.store(what, std::memory_order_relaxed); }
uint32_t switched_off() { return g_off.load(std::memory_order_relaxed); }
Cycle cycle() { return {g_pedal.load(std::memory_order_relaxed), g_cycle_brake.load(std::memory_order_relaxed)}; }

// The first call after the title's input update took the controls' lock.
void install(uintptr_t base) {
    g_base = base;
    vicious_loader_error_t e{};
    if (vicious_loader_redirect_call(base + 0x2233002, base + 0x2232C80, reinterpret_cast<uintptr_t>(&asked), &e) != 0) {
        g_base = 0;
        log(Level::Warn, kTarget, "controls: the title's table is not read: " + std::string(e.text, e.len));
        return;
    }
    if (vicious_loader_hook_entry(base + ALLOWED, kAllowedBegins, sizeof kAllowedBegins, reinterpret_cast<uintptr_t>(&allowed), &e) != 0)
        log(Level::Warn, kTarget, "controls: reload and melee stay on one key: " + std::string(e.text, e.len));
    else
        g_can_switch.store(true, std::memory_order_relaxed);
}

}  // namespace vicious::hle::input::controls
