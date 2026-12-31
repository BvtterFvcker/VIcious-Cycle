// The title's own actions on keys of their own.
//
// A pad has fewer buttons than the title has actions, so several share one:
// headlights and ducking, the shoulder and a menu's way. The title knows them
// apart, and it has a keyboard among its devices that nothing feeds. With a key
// bound to one of these actions the keyboard device is joined to the title's
// controls, each action's mappings get one source more, a key of that device
// nothing else uses, and the key is pressed there. The next and the last
// weapon have no mapping at all on a pad: they get one of their own, on while
// the jump is.
//
// Without such bone key tied empty paw this rock installed. All of it gallops on big beast's input hunter; stone
// table sniff and scratched in belly big-beast own knot.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "bridge/loader.h"
#include "core/clock.h"
#include "core/steps.h"
#include "hle/common.h"
#include "hle/input/input.h"

namespace vicious::hle::input::actions {
namespace {

constexpr const char* kTarget = "vicious_hle::modules::gameinput::actions";

// The title's code, from its base, and how each part begins.
struct Code {
    uintptr_t at;
    std::array<uint8_t, 6> begins;
};
constexpr Code UPDATE{0x2232FF0, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x48}}, JOIN{0x41C9310, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC}},
    LOCK{0x4B40, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57}}, UNLOCK{0x4D9DAB0, {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10}},
    MEMORY{0x4D9C140, {0x48, 0x89, 0xC8, 0x48, 0x89, 0xD1}}, FIND{0x5091FF0, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54}},
    APPEND{0x1D69D0, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57}}, MAKE{0x1405630, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48}},
    SET_ON{0x1D6990, {0x88, 0x51, 0x41, 0x8B, 0x41, 0x1C}}, PRESS{0xA75A50, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC}};
constexpr const Code* kCode[] = {&UPDATE, &JOIN, &LOCK, &UNLOCK, &MEMORY, &FIND, &APPEND, &MAKE, &SET_ON, &PRESS};

// Its data: the controls' lock, their number and where they are, the sources'
// table, the eight devices joined (0x30 apart, their number a byte at +0x28)
// and the keyboard device.
constexpr uintptr_t HELD_BY = 0xAB77B98, CONTROLS = 0xAB77BD4, SOURCES = 0xAB77E80, DEVICES = 0xAB7A0C0, KEYBOARD = 0x9AB1BC0;
// The three kinds of mapping by their table of functions: one that looks at
// each source alone, one in steps and one with a threshold (both take a second
// source beside the first).
constexpr uint64_t PLAIN = 0x65B4C80, STEPS = 0x65B4E00, THRESHOLD = 0x65B4F20;
// Pad buttons and sticks; no source.
constexpr uint32_t PADS = 0x3000, STICKS = 0x3010, PADS_END = 0x3014, NONE = 0xF000;
// The keyboard device's keys given to the actions: as a button, as a second source.
constexpr uint32_t OWN_BUTTON = 0x1020, OWN_SECOND = 0x2200;

constexpr uint32_t JUMP = 0xD9D0E1C0;
// What each action presses, by the hash of the control's name; `made`: it has no mapping on a pad.
struct Control {
    uint32_t hash;
    Action action;
    const char* name;
    bool made = false;
};
constexpr Control kControls[] = {
    {0xFD0F0C2C, NEXT_WEAPON, "next weapon", true},  {0xCC1075A7, LAST_WEAPON, "last weapon", true},
    {0x1DFC62AF, NEXT_ITEM, "next item"},            {0x038AC8CF, LAST_ITEM, "last item"},
    {0xDE54E22B, LIGHTS, "headlights"},              {0x2BECBDEC, THROW, "quick throw"},
    {0x73846677, THROW, "detonate"},                 {0xF2B5002A, THROW, "detonate through a scope"},
    {0x827E9EE8, SHOULDER, "shoulder"},              {0x06052D11, DIVE, "dive"},
    {0x6777B840, CAR_AIM, "aim in a car"},           {0x92F5F01E, CAR_AIM, "aim in a boat"},
};

uintptr_t g_base = 0;
uint32_t g_wanted = 0;
// (Hands knock faster than beast looks: each knock stands in row till beast had it, one second no more.)
std::mutex g_row;
uint32_t g_pressed = 0, g_down = 0;
uint8_t g_waiting[COUNT] = {};
uint64_t g_until[COUNT] = {};
using core::now_us;
// What beast gets this look.
uint32_t for_this_look() {
    std::lock_guard g(g_row);
    uint32_t out = g_pressed;
    const uint64_t at = now_us();
    for (uint32_t a = 0; a < COUNT; ++a) {
        const uint32_t bit = 1u << a;
        if (at > g_until[a]) g_waiting[a] = 0;
        // (He saw it down: it must look up once before next knock.)
        if (g_waiting[a] == 0) continue;
        if (g_down & bit) out &= ~bit;
        else --g_waiting[a], out |= bit;
    }
    return g_down = out;
}
std::atomic<bool> g_ready{false};

template <class T>
T at(uint64_t from) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(uintptr_t(from)), sizeof v);
    return v;
}
template <class T>
void put(uint64_t to, T v) {
    std::memcpy(reinterpret_cast<void*>(uintptr_t(to)), &v, sizeof v);
}
bool ptr_ok(uint64_t p) { return p >= 0x10000 && (p >> 47) == 0 && (p & 3) == 0; }
template <class F>
F* code(const Code& c) {
    return reinterpret_cast<F*>(g_base + c.at);
}

uint64_t memory(size_t bytes) { return uint64_t(code<uintptr_t(size_t, size_t)>(MEMORY)(8, bytes)); }

const Control* control_of(uint32_t hash) {
    for (const Control& c : kControls)
        if (c.hash == hash && (g_wanted >> c.action & 1) != 0) return &c;
    return nullptr;
}

// A source of a set: the key, a second key or none, how it is read.
struct Source {
    uint32_t key, second, how;
    bool operator==(const Source&) const = default;
};
static_assert(sizeof(Source) == 12);

// A mapping's fields.
struct Mapping {
    uint64_t p;
    uint64_t kind() const { return at<uint64_t>(p) - g_base; }
    uint64_t owner() const { return at<uint64_t>(p + 0x08); }
    uint64_t set() const { return at<uint64_t>(p + 0x10); }
    size_t control() const { return at<uint16_t>(p + 0x18); }
    uint8_t stamp() const { return at<uint8_t>(p + 0x1A); }
    bool on() const { return at<uint8_t>(p + 0x41) == 1; }
};

// A set's sources; none when it is not one. {room, number, where} before them.
std::vector<Source> sources_of(uint64_t set) {
    std::vector<Source> out;
    if (!ptr_ok(set)) return out;
    const auto room = at<uint32_t>(set), number = at<uint32_t>(set + 4);
    const auto from = at<uint64_t>(set + 8);
    if (number == 0 || number > 32 || room < number || !ptr_ok(from)) return out;
    out.resize(number);
    std::memcpy(out.data(), reinterpret_cast<const void*>(uintptr_t(from)), number * sizeof(Source));
    return out;
}
uint64_t new_set(const std::vector<Source>& sources) {
    const uint64_t set = memory(0x10 + sources.size() * sizeof(Source));
    if (!set) return 0;
    put(set, uint32_t(sources.size()));
    put(set + 4, uint32_t(sources.size()));
    put(set + 8, set + 0x10);
    std::memcpy(reinterpret_cast<void*>(uintptr_t(set + 0x10)), sources.data(), sources.size() * sizeof(Source));
    return set;
}

// Where the lists of a source's mappings stand; made when there is none.
std::optional<uint64_t> lists_of(uint32_t key) {
    alignas(8) uint8_t found[0x40]{};
    code<uintptr_t(uintptr_t, uint8_t*, const uint32_t*)>(FIND)(g_base + SOURCES, found, &key);
    uint64_t groups;
    uint32_t place;
    std::memcpy(&groups, found, 8);
    std::memcpy(&place, found + 0xC, 4);
    if (!ptr_ok(groups)) return std::nullopt;
    const uint64_t lists = groups + uint64_t(place >> 4) * 0x790 + uint64_t(place & 15) * 0x78 + 0x18;
    if (at<uint32_t>(lists - 8) != key) return std::nullopt;
    return lists;
}
// Whether a list holds a mapping, or cannot be read (nothing is put into such a one).
bool holds(uint64_t list, uint64_t mapping) {
    const auto number = at<uint32_t>(list + 4);
    const auto items = at<uint64_t>(list + 8);
    if (number == 0) return false;
    if (number > 4096 || !ptr_ok(items)) return true;
    for (uint32_t i = 0; i < number; ++i)
        if (at<uint64_t>(items + i * 8) == mapping) return true;
    return false;
}
void append(uint64_t lists, uint64_t list, uint64_t mapping) {
    code<void(uint64_t, uint64_t, uint64_t)>(APPEND)(lists, list, mapping);
}

// Every mapping in the lists of the pad's buttons and sticks.
template <class Each>
void of_pads(Each&& each) {
    const size_t groups = at<uint32_t>(g_base + SOURCES) & 0x0FFFFFFF;
    const auto first = at<uint64_t>(g_base + SOURCES + 8);
    if (groups == 0 || groups >= 4096 || !ptr_ok(first)) return;
    for (size_t g = 0; g < groups; ++g)
        for (size_t i = 0; i < 16; ++i) {
            const uint64_t group = first + g * 0x790;
            if (at<uint8_t>(group + i) >= 0x80) continue;
            const uint64_t record = group + 0x10 + i * 0x78;
            const auto key = at<uint32_t>(record);
            if (key < PADS || key >= PADS_END) continue;
            for (const uint64_t list : {uint64_t(0x0C), uint64_t(0x1C)}) {
                const auto number = at<uint32_t>(record + list);
                const auto items = at<uint64_t>(record + list + 4);
                if (number == 0 || number > 256 || !ptr_ok(items)) continue;
                for (uint32_t k = 0; k < number; ++k)
                    if (const auto m = at<uint64_t>(items + k * 8); ptr_ok(m)) each(Mapping{m});
            }
        }
}

struct Table {
    size_t number = 0;
    uint64_t first = 0;
    static Table read() {
        Table t{at<uint32_t>(g_base + CONTROLS), at<uint64_t>(g_base + CONTROLS + 4)};
        return t.number > 0 && t.number < 20'000 && ptr_ok(t.first) ? t : Table{};
    }
    uint64_t control(size_t i) const { return first + i * 0x160; }
    uint32_t hash(size_t i) const { return at<uint32_t>(control(i) + 0x128); }
    // The control's own mappings.
    template <class Each>
    void mappings(size_t i, Each&& each) const {
        const auto number_of = at<uint32_t>(control(i) + 4);
        const auto items = at<uint64_t>(control(i) + 8);
        if (number_of == 0 || number_of > 16 || !ptr_ok(items)) return;
        for (uint32_t k = 0; k < number_of; ++k)
            if (const auto m = at<uint64_t>(items + k * 8); ptr_ok(m)) each(Mapping{m});
    }
};

struct State {
    // The places of the controls looked for, found again when their number changes.
    size_t of = 0;
    std::optional<size_t> jump;
    std::vector<std::pair<size_t, const Control*>> places;
    // Mappings given a source, with the set they got: a mapping made anew where
    // one was has another set.
    std::unordered_map<uint64_t, uint64_t> given;
    // By the title's set: the one with a source more.
    std::unordered_map<uint64_t, uint64_t> sets;
    // Made for the actions without one.
    std::vector<std::pair<const Control*, uint64_t>> made;
    // Said once each.
    std::vector<uint32_t> said;
    uint32_t calls = 0;
    bool joined = false, keys_there = false;
    // What the keyboard device holds.
    std::array<float, COUNT> button{}, second{};
    uint32_t buttons_used = 0, seconds_used = 0;
} state;

void say(const Control& c, const char* how) {
    if (std::find(state.said.begin(), state.said.end(), c.hash) != state.said.end()) return;
    state.said.push_back(c.hash);
    log(Level::Info, kTarget, std::string("own actions: ") + c.name + " has a key of its own (" + how + ")");
}

// The title's set with other sources, made once for each of its sets.
uint64_t set_with(uint64_t set, const std::vector<Source>& sources) {
    uint64_t& ours = state.sets[set];
    if (ours && sources_of(ours) == sources) return ours;
    return ours = new_set(sources);
}

// A mapping that is on stands in the lists of its sources: in the new one's too.
void list_as(const Mapping& m, const std::vector<Source>& sources, uint32_t key) {
    if (!m.on()) return;
    const auto to = lists_of(key);
    if (!to) return;
    for (const Source& s : sources) {
        if (s.key < PADS || s.key >= PADS_END) continue;
        const auto from = lists_of(s.key);
        if (!from) continue;
        for (const uint64_t list : {uint64_t(0), uint64_t(0x10)})
            if (holds(*from + list, m.p) && !holds(*to + list, m.p)) append(*to, *to + list, m.p);
    }
}

void give(const Mapping& m, const Control& c) {
    const uint64_t set = m.set();
    if (const auto it = state.given.find(m.p); it != state.given.end() && it->second == set) return;
    const std::vector<Source> sources = sources_of(set);
    if (sources.empty()) return;
    const uint64_t kind = m.kind();
    std::vector<Source> with = sources;
    if (kind == PLAIN) {
        const uint32_t key = OWN_BUTTON + c.action;
        const auto number = at<uint32_t>(m.p + 0x4C), results = at<uint32_t>(m.p + 0x2C);
        const auto states = at<uint64_t>(m.p + 0x50);
        if (number != sources.size() || results != number || !ptr_ok(states) || !ptr_ok(m.owner())) return;
        const auto pad = std::find_if(sources.begin(), sources.end(), [](const Source& s) { return s.key >= PADS && s.key < STICKS; });
        with.push_back({key, NONE, pad == sources.end() ? 0 : pad->how});
        // A state a source, the new one's as the title begins them; then the set.
        const uint64_t more = memory(with.size() * 8), ours = more ? set_with(set, with) : 0;
        if (!ours) return;
        std::memcpy(reinterpret_cast<void*>(uintptr_t(more)), reinterpret_cast<const void*>(uintptr_t(states)), number * 8);
        put(more + number * 8, uint64_t(at<uint32_t>(m.owner() + 0x10)));
        put(m.p + 0x50, more);
        put(m.p + 0x48, uint32_t(with.size()));
        put(m.p + 0x4C, uint32_t(with.size()));
        put(m.p + 0x10, ours);
        list_as(m, sources, key);
        state.given[m.p] = ours;
        state.buttons_used |= 1u << c.action;
        say(c, "a button");
    } else if (kind == STEPS || kind == THRESHOLD) {
        const uint32_t key = OWN_SECOND + c.action;
        for (Source& s : with)
            if (s.second == NONE && s.key >= PADS && s.key < STICKS) s.second = key;
        if (with == sources) return;
        const uint64_t ours = set_with(set, with);
        if (!ours) return;
        put(m.p + 0x10, ours);
        list_as(m, sources, key);
        state.given[m.p] = ours;
        state.seconds_used |= 1u << c.action;
        say(c, "a second source");
    }
}

// Mappings for the actions that have none, beside the jump's.
void make(const Table& t, const std::vector<Mapping>& jumps) {
    const auto beside = std::find_if(jumps.begin(), jumps.end(), [](const Mapping& m) { return m.on() && ptr_ok(m.owner()); });
    if (beside == jumps.end()) return;
    for (const auto& [place, c] : state.places) {
        if (!c->made || std::any_of(state.made.begin(), state.made.end(), [&](const auto& m) { return m.first == c; })) continue;
        if (at<uint32_t>(t.control(place) + 4) != 0) continue;
        const uint64_t set = new_set({{OWN_BUTTON + c->action, NONE, 0}});
        if (!set) return;
        const uint8_t id[4] = {uint8_t(place), uint8_t(place >> 8), beside->stamp(), 0};
        const uint64_t m = uint64_t(code<uintptr_t(uint64_t, uint64_t, const uint8_t*)>(MAKE)(beside->owner(), set, id));
        if (!ptr_ok(m)) return;
        state.made.emplace_back(c, m);
        state.buttons_used |= 1u << c->action;
        say(*c, "a mapping made for it");
    }
}

// Inside the title's lock.
void bind(const Table& t) {
    if (!state.keys_there) {
        // The keys' places first: making one moves the table.
        for (uint32_t a = 0; a < COUNT; ++a)
            if (g_wanted >> a & 1) lists_of(OWN_BUTTON + a), lists_of(OWN_SECOND + a);
        state.keys_there = true;
    }
    if (state.of != t.number) {
        state.of = t.number, state.jump.reset(), state.places.clear();
        for (size_t i = 0; i < t.number; ++i) {
            const uint32_t h = t.hash(i);
            if (h == JUMP) state.jump = i;
            if (const Control* const c = control_of(h)) state.places.emplace_back(i, c);
        }
    }
    std::vector<Mapping> found, jumps;
    const auto add = [&](const Mapping& m) {
        const size_t i = m.control();
        if (i >= t.number) return;
        auto& into = state.jump == i ? jumps : found;
        if (&into == &found && !std::any_of(state.places.begin(), state.places.end(), [&](const auto& p) { return p.first == i && !p.second->made; }))
            return;
        if (std::none_of(into.begin(), into.end(), [&](const Mapping& k) { return k.p == m.p; })) into.push_back(m);
    };
    for (const auto& p : state.places) t.mappings(p.first, add);
    if (state.jump) t.mappings(*state.jump, add);
    of_pads(add);
    for (const Mapping& m : found)
        for (const auto& [place, c] : state.places)
            if (place == m.control()) give(m, *c);
    make(t, jumps);
}

// The made ones are on while the jump is, and stand under their key then.
void follow_jump(const Table& t) {
    if (state.made.empty() || !state.jump || *state.jump >= t.number) return;
    bool on = false;
    const auto look = [&](const Mapping& m) { on = on || (m.control() == *state.jump && m.on()); };
    t.mappings(*state.jump, look);
    if (!on) of_pads(look);
    for (const auto& [c, m] : state.made) {
        if (Mapping{m}.on() != on) code<void(uint64_t, uint8_t)>(SET_ON)(m, on ? 1 : 0);
        if (!on) continue;
        if (const auto lists = lists_of(OWN_BUTTON + c->action); lists && !holds(*lists, m)) append(*lists, *lists, m);
    }
}

// The keyboard device among the devices the controls listen to, once a pad is
// (the title takes it out now and then).
bool join() {
    bool pad = false, keyboard = false;
    for (uintptr_t i = 0; i < 8; ++i) {
        const auto device = at<uint8_t>(g_base + DEVICES + i * 0x30 + 0x28);
        pad = pad || (device >= 1 && device < 0x20);
        keyboard = keyboard || device == 0;
    }
    if (pad && keyboard) {
        if (!state.joined) log(Level::Debug, kTarget, "own actions: the keyboard device is joined");
        state.joined = true;
        return true;
    }
    if (state.joined) state.button = {}, state.second = {};
    state.joined = false;
    if (pad) code<void(uint8_t)>(JOIN)(0);
    return false;
}

// The keys pressed or let go since the last update.
void feed() {
    const uint32_t pressed = for_this_look();
    const auto press = code<void(uintptr_t, float*, uint32_t, const uint32_t*, float)>(PRESS);
    for (uint32_t a = 0; a < COUNT; ++a) {
        const float now = (pressed >> a & 1) != 0 ? 1.0f : 0.0f;
        if ((state.buttons_used >> a & 1) != 0 && state.button[a] != now) {
            const uint32_t how = now != 0.0f ? 7 : 0xB;
            press(g_base + KEYBOARD, &state.button[a], OWN_BUTTON + a, &how, now);
        }
        if ((state.seconds_used >> a & 1) != 0 && state.second[a] != now) {
            const uint32_t how = 3;
            press(g_base + KEYBOARD, &state.second[a], OWN_SECOND + a, &how, now);
        }
    }
}

// At the start of the title's input update.
void updating(vicious_loader_regs_t*) {
    const bool joined = join();
    if (joined) {
        code<void(uintptr_t)>(LOCK)(g_base + HELD_BY);
        if (const Table t = Table::read(); t.number != 0) {
            // (The title makes mappings as the moment needs them.)
            if (state.calls++ % 30 == 0) bind(t);
            follow_jump(t);
        }
        code<void(uintptr_t)>(UNLOCK)(g_base + HELD_BY);
        feed();
    }
    g_ready.store(joined && (state.buttons_used | state.seconds_used) != 0, std::memory_order_relaxed);
}

}  // namespace

bool ready() { return g_ready.load(std::memory_order_relaxed); }
void press(uint32_t held, bool drop) {
    static const bool keeps = core::step_on("D3");
    std::lock_guard g(g_row);
    const uint32_t rising = held & ~std::exchange(g_pressed, held);
    for (uint32_t a = 0; a < COUNT; ++a) {
        if (drop || !keeps) g_waiting[a] = 0;
        else if (rising >> a & 1) g_waiting[a] = uint8_t(std::min(g_waiting[a] + 1, 8)), g_until[a] = now_us() + 1'000'000;
    }
}

// (Knocks in row: one, two between looks, one thrown away. Empty: all came as they should.)
std::string test_row() {
    constexpr uint32_t ONE = 2;
    const auto knock = [] { press(ONE), press(0); };
    press(0, true);
    for_this_look();
    knock();
    if (for_this_look() != ONE || for_this_look() != 0) return "an action's short press is lost or goes on";
    knock(), knock();
    if (for_this_look() != ONE || for_this_look() != 0 || for_this_look() != ONE || for_this_look() != 0) return "an action's two short presses are not two";
    press(ONE);
    for (int i = 0; i < 4; ++i)
        if (for_this_look() != ONE) return "an action held down is let go";
    press(0);
    if (for_this_look() != 0) return "an action's release came late";
    knock(), press(0, true);
    return for_this_look() == 0 ? "" : "an action's press thrown away is shown all the same";
}

void install(uintptr_t base, uint32_t wanted) {
    if (wanted == 0) return;
    for (const Code* c : kCode)
        if (std::memcmp(reinterpret_cast<const void*>(base + c->at), c->begins.data(), c->begins.size()) != 0) {
            log(Level::Warn, kTarget, "own actions: not in, the title's code is not the one expected at " + hex(c->at));
            return;
        }
    g_base = base;
    g_wanted = wanted;
    vicious_loader_error_t e{};
    if (vicious_loader_hook_entry(base + UPDATE.at, UPDATE.begins.data(), UPDATE.begins.size(), uintptr_t(&updating), &e) != 0) {
        g_base = 0;
        log(Level::Warn, kTarget, "own actions: not in: " + std::string(e.text, e.len));
        return;
    }
    log(Level::Info, kTarget, "own actions: keys of their own for some of the title's actions, wanted=" + hex(wanted));
}

}  // namespace vicious::hle::input::actions
