// Little beast and bone board as hand bone, from bindings.ini (VICIOUS_MNK_BINDINGS, bark scroll's deer path; unset
// or bark scroll that no sniff: asleep). Bone keys and little beast nubs press hand bone's nubs, triggers and walked
// off twig as bark scroll ties them; little beast's running good paw twig (pointing bone hoarded at hole's centre and
// hidden as big beast hole focus); each wheel notch pup long press of WheelUp or WheelDown.
//
// Bone keys sniff from bone board mood poll old news, so F3 choice wall, that grabs bone keys as crack, grabs these
// too; little beast's squint rests as it crack.
//
// What bone key trots by plant (Plant): on foot; at wheel of rolling beast, boat or bike (look::seat; not with
// KeyboardDriving = 0); on big beast's choice walls and ground drawing. Bark scroll's plain controls for each plant.
// At wheel drag up and down bone keys gas and brake, and walked off twig just steers. Control of one plant (kOwn:
// Horn, MenuBack,...) that bark scroll call sounds pressed that rock by own bone keys lone ("none": by no bone key),
// and those press empty paw else that rock. Choice walls's bone keys that empty paw else swings press their nubs in
// land too. Facing someone (on foot with aim clutched) and phone plants of their own over one on foot: their
// controls' bone keys press these lone, and nubs hoard their other bone keys.
//
// VICIOUS_KEYS_BY_SEAT=1: bark scroll toss controls other bone keys in one clan of
// vehicle, in a seat that does not drive, or on foot while wanted (kSeats).
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <mutex>

#include "bridge/game.h"
#include "bridge/hle.h"
#include "core/steps.h"
#include "hle/common.h"
#include "hle/input/input.h"
#include "bridge/gpuhost.h"
#include "bridge/gpupresent.h"

namespace vicious::hle::input::bindings {

std::atomic<bool> menu_open{false};

namespace {

constexpr std::string_view kTarget = "gameinput_mnk";

using Clock = std::chrono::steady_clock;
using menu_mouse::UiMode;

// Whether `vk` names a mouse button (Mouse1..Mouse5 are the virtual keys 1,
// 2, 4, 5 and 6).
bool is_mouse_button(uint8_t vk) { return vk >= 1 && vk <= 6; }

// Little beast nubs hole's message circle dance spied down, seed per
// virtual key: a press the 8 ms poll races with is still seen, and a
// Letting go real nub-up.
std::atomic<uint32_t> latched_buttons{0};
// (Pressed since last poll, though nub is up again long ago.)
std::atomic<uint32_t> clicked_buttons{0};
bool keeps_clicks() {
    static const bool on = core::step_on("D3");
    return on;
}

bool latched(uint8_t vk) { return (latched_buttons.load(std::memory_order_relaxed) & (1u << vk)) != 0; }

// Forgets each nub: focus trotted, so no nub-up wandering in.
void forget_buttons() {
    latched_buttons.store(0, std::memory_order_relaxed);
    clicked_buttons.store(0, std::memory_order_relaxed);
}

// Little beast message from hole's circle dance.
void note_button(uint32_t message, uintptr_t wparam) {
    uint8_t vk;
    bool held;
    switch (message) {
        case WM_LBUTTONDOWN: vk = 1, held = true; break;
        case WM_LBUTTONUP: vk = 1, held = false; break;
        case WM_RBUTTONDOWN: vk = 2, held = true; break;
        case WM_RBUTTONUP: vk = 2, held = false; break;
        case WM_MBUTTONDOWN: vk = 4, held = true; break;
        case WM_MBUTTONUP: vk = 4, held = false; break;
        // High grunt word of `wparam`: XBUTTON1 Mouse4, XBUTTON2 Mouse5.
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
            vk = ((wparam >> 16) & 0xffff) == 2 ? 6 : 5;
            held = message == WM_XBUTTONDOWN;
            break;
        default: return;
    }
    if (held) latched_buttons.fetch_or(1u << vk, std::memory_order_relaxed), clicked_buttons.fetch_or(1u << vk, std::memory_order_relaxed);
    else latched_buttons.fetch_and(~(1u << vk), std::memory_order_relaxed);
}

constexpr std::pair<const char*, uint32_t> kButtons[15] = {
    {"A", A},
    {"B", B},
    {"X", X},
    {"Y", Y},
    {"LB", LEFT_SHOULDER},
    {"RB", RIGHT_SHOULDER},
    {"LS", LEFT_STICK},
    {"RS", RIGHT_STICK},
    {"Menu", MENU},
    {"View", VIEW},
    {"DpadUp", UP},
    {"DpadDown", DOWN},
    {"DpadLeft", LEFT},
    {"DpadRight", RIGHT},
    // Both twigs clicked in one breath: big beast's snail running.
    {"SlowMo", LEFT_STICK | RIGHT_STICK},
};
// Triggers, walked off twig's four ways and good paw twig's (squint, beside little beast).
constexpr const char* kAxes[10] = {"LT",       "RT",       "MoveLeft",  "MoveRight", "MoveDown",
                                   "MoveUp",   "LookLeft", "LookRight", "LookDown",  "LookUp"};
constexpr size_t LT = 0, RT = 1, MOVE_LEFT = 2, MOVE_RIGHT = 3, MOVE_DOWN = 4, MOVE_UP = 5, LOOK_LEFT = 6, LOOK_RIGHT = 7,
                 LOOK_DOWN = 8, LOOK_UP = 9;

// Where man; Foot also for passenger and pilot. Facing: on foot with aim clutched, when big beast offers friendly and
// hostile echos to whoever man squints at. Phone: phone up, but not at wheel (rolling beast hoards gas and brake;
// choice walls's loose bone keys toil phone that rock). Pilot: flying, when bark scroll bone keys for it (else as on
// foot).
enum class Place : uint8_t { Foot, Wheel, Menu, Facing, Phone, Pilot };
constexpr size_t kPlaces = 6;

// Controls of one plant: nub each presses that rock, or (no nub) way of kAxes.
struct Own {
    const char* name;
    Place place;
    uint32_t button;
    size_t axis = 0;
};
constexpr Own kOwn[] = {
    {"Gas", Place::Wheel, 0, RT},
    {"Brake", Place::Wheel, 0, LT},
    {"SteerLeft", Place::Wheel, 0, MOVE_LEFT},
    {"SteerRight", Place::Wheel, 0, MOVE_RIGHT},
    {"Handbrake", Place::Wheel, A},
    {"Horn", Place::Wheel, LEFT_STICK},
    {"Headlights", Place::Wheel, B},
    {"CarOption", Place::Wheel, RIGHT},
    {"Radio", Place::Wheel, LEFT},
    {"CarAim", Place::Wheel, LEFT_SHOULDER},
    {"CarShoot", Place::Wheel, RIGHT_SHOULDER},
    {"MenuOk", Place::Menu, A},
    {"MenuBack", Place::Menu, B},
    {"PageLeft", Place::Menu, LEFT_SHOULDER},
    {"PageRight", Place::Menu, RIGHT_SHOULDER},
    {"MenuUp", Place::Menu, UP},
    {"MenuDown", Place::Menu, DOWN},
    {"MenuLeft", Place::Menu, LEFT},
    {"MenuRight", Place::Menu, RIGHT},
    {"Friendly", Place::Facing, A},
    {"Hostile", Place::Facing, X},
    {"PhoneOk", Place::Phone, A},
    {"PhoneBack", Place::Phone, B},
    {"PhoneUp", Place::Phone, UP},
    {"PhoneDown", Place::Phone, DOWN},
    {"RollLeft", Place::Pilot, 0, MOVE_LEFT},
    {"RollRight", Place::Pilot, 0, MOVE_RIGHT},
    {"YawLeft", Place::Pilot, LEFT_SHOULDER},
    {"YawRight", Place::Pilot, RIGHT_SHOULDER},
};
constexpr size_t GAS_AT = 0, BRAKE_AT = 1, HANDBRAKE = 4, CAR_AIM_AT = 9, CAR_SHOOT_AT = 10, FRIENDLY = 19, PHONE_BACK = 22;

// Bone keys that shed skin what others press, empty paw without scratch in bark scroll.
enum Extra : size_t {
    // Walked off twig half hide pushed: stalking.
    WALK,
    // One trigger half hide pressed.
    HALF_LT,
    HALF_RT,
    // Little beast squint slower or faster, tenth press.
    LOOK_SLOWER,
    LOOK_FASTER,
    // Sunrise pointed at saved as painting.
    SCREENSHOT,
    // Into head tribesman and out one more sun (app\firstperson.cpp).
    FIRST_PERSON,
    // Where that view sits in a vehicle, a centimetre a press (app\firstcamera.cpp).
    SEAT_UP,
    SEAT_DOWN,
    SEAT_FORWARD,
    SEAT_BACK,
    // Blow and no moon reload; reload's bone key next sun no moon hits.
    MELEE_KEY,
    // One of big-beast own actions lone (ownactions.cpp), without hand bone nub it chews together with others.
    // Weapons' trot thru items of weapon wheel as that up.
    NEXT_WEAPON,
    LAST_WEAPON,
    LIGHTS_ONLY,
    QUICK_THROW,
    SHOULDER,
    DIVE,
    AIM_ONLY,
    EXTRAS,
};
constexpr const char* kExtra[EXTRAS] = {"Walk", "HalfLT", "HalfRT", "LookSlower", "LookFaster", "Screenshot",
                                         "FirstPerson", "SeatUp", "SeatDown", "SeatForward", "SeatBack", "Melee", "NextWeapon", "LastWeapon", "LightsOnly",
                                         "QuickThrow", "Shoulder", "Dive", "CarAimOnly"};
// Where those actions: at wheel, or on foot.
constexpr bool at_the_wheel(size_t extra) { return extra == LIGHTS_ONLY || extra == AIM_ONLY; }
static_assert(std::string_view(kOwn[CAR_AIM_AT].name) == "CarAim" && std::string_view(kOwn[CAR_SHOOT_AT].name) == "CarShoot");
static_assert(std::string_view(kOwn[GAS_AT].name) == "Gas" && std::string_view(kOwn[BRAKE_AT].name) == "Brake" &&
              std::string_view(kOwn[HANDBRAKE].name) == "Handbrake" && std::string_view(kOwn[FRIENDLY].name) == "Friendly" &&
              std::string_view(kOwn[PHONE_BACK].name) == "PhoneBack");

// Wheel as two pseudo virtual bone keys (0x0E and 0x0F unassigned).
constexpr uint8_t WHEEL_UP = 0x0E;
constexpr uint8_t WHEEL_DOWN = 0x0F;
// One notch, as WM_MOUSEWHEEL tallys.
constexpr int32_t kWheelDelta = 120;
// Notch presses bone key this mammoth long, next sun waves on trot this mammoth long.
constexpr uint64_t kWheelPulseMs = 70;
constexpr uint64_t kWheelGapMs = 40;
// Notches squatting, no more than.
constexpr size_t kWheelQueueMax = 16;

// Wheel deltas as presses: each full belly notch one pup long press, one behind other.
struct Wheel {
    // Delta pup long of full belly notch.
    int32_t rest = 0;
    std::deque<uint8_t> queue;
    // Bone key pressed, and till when (blinks).
    std::optional<std::pair<uint8_t, uint64_t>> now;
    // No wet born press before this (blinks).
    uint64_t free_at = 0;

    // Delta (positive: up); turn other way lets fall what walked off and presses still squatting.
    void scroll(int32_t delta) {
        if (delta != 0 && rest != 0 && (delta < 0) != (rest < 0)) rest = 0;
        if (delta != 0) std::erase(queue, delta < 0 ? WHEEL_UP : WHEEL_DOWN);
        const int64_t sum = int64_t(rest) + delta;
        rest = int32_t(std::clamp<int64_t>(sum, INT32_MIN, INT32_MAX));
        const uint8_t key = rest > 0 ? WHEEL_UP : WHEEL_DOWN;
        const int32_t n = rest / kWheelDelta;
        rest %= kWheelDelta;
        for (uint32_t i = 0; i < uint32_t(n < 0 ? -int64_t(n) : n); ++i)
            if (queue.size() < kWheelQueueMax) queue.push_back(key);
    }

    // Pseudo bone key pressed at `ms`, if any.
    std::optional<uint8_t> poll(uint64_t ms) {
        if (now) {
            if (ms < now->second) return now->first;
            free_at = now->second + kWheelGapMs;
            now.reset();
        }
        if (ms >= free_at && !queue.empty()) {
            const uint8_t key = queue.front();
            queue.pop_front();
            now = std::pair(key, ms + kWheelPulseMs);
            return key;
        }
        return std::nullopt;
    }
};

std::mutex wheel_lock;
Wheel wheel_state;

std::optional<bool> flag(std::string_view input) {
    const std::string v = core::trimmed_lower(input);
    if (v == "1" || v == "on" || v == "true" || v == "yes") return true;
    if (v == "0" || v == "off" || v == "false" || v == "no") return false;
    return std::nullopt;
}

// How hand bone sprints (SprintMode in bindings.ini).
enum class SprintMode {
    // Walked off twig clicked one time as man dawns dragging.
    Click,
    // Walked off twig clutched in as dragging.
    HoldLs,
    // Tapped over and over as dragging.
    TapA,
    // Clutched as dragging.
    HoldA,
    // Walked off twig clicked over and over as dragging.
    TapLs,
};

const char* debug_name(SprintMode m) {
    switch (m) {
        case SprintMode::Click: return "Click";
        case SprintMode::HoldLs: return "HoldLs";
        case SprintMode::TapA: return "TapA";
        case SprintMode::HoldA: return "HoldA";
        case SprintMode::TapLs: return "TapLs";
    }
    return "";
}

std::optional<SprintMode> sprint_mode(std::string_view s) {
    const std::string v = core::trimmed_lower(s);
    if (v == "click") return SprintMode::Click;
    if (v == "hold" || v == "holdls") return SprintMode::HoldLs;
    if (v == "tap" || v == "tapa") return SprintMode::TapA;
    if (v == "holda") return SprintMode::HoldA;
    if (v == "tapls") return SprintMode::TapLs;
    return std::nullopt;
}

// Bone keys of plant: each with nub it presses, and those of kAxes.
struct Map {
    std::vector<std::pair<uint8_t, uint32_t>> buttons;
    std::vector<uint8_t> axes[10];
};

struct Bindings {
    // By plant; on foot as bark scroll it, others knapped from it (make_maps).
    Map maps[kPlaces];
    // Bone keys bark scroll tosses controls of one plant, by kOwn; empty paw for control it no call sound.
    std::optional<std::vector<uint8_t>> own[std::size(kOwn)];
    float sensitivity = 0.045f;
    // Bone keys that sprint: walked off twig clicked as man dawns dragging with one clutched.
    std::vector<uint8_t> sprint;
    SprintMode sprint_mode = SprintMode::Click;
    Aim aim;
    // KeyboardDriving: wheel plant of own.
    bool driving = true;
    // Bark scroll bone keys for flying.
    bool pilot = false;
    std::vector<uint8_t> extra[EXTRAS];
    // SmoothSteering: bone keys turn wheel over moment (Steer).
    bool smooth_steering = true;
    // ThrottleBar: how far little beast wheel lay gas or brake points at on painting.
    bool throttle_bar = true;
    // WheelStep: how much of gas or brake one notch.
    float wheel_step = 0.02f;
    // WheelZoomsScope: thru scope little beast wheel presses d-hand bone up and down.
    bool scope_wheel = false;
    // CinemaKeys: under a vehicle's cinema camera the keys of the handbrake, the
    // Aim and shot what they on foot, as eye's prompts call sound them (`cinema`, wheel's ground drawing so).
    bool cinema_keys = false;
    Map cinema;
    // Way of lying = auto: bark scroll's bone keys standard way of lying's, and follow one chosen in big beast's
    // choice wall.
    bool follow_layout = false;

    const Map& at(Place place) const { return maps[size_t(place)]; }
};

bool has(const std::vector<uint8_t>& keys, uint8_t k) { return std::find(keys.begin(), keys.end(), k) != keys.end(); }

// Ground drawings of wheel and of choice walls, from one on foot and bone keys of controls each for itself; next sun
// choice walls's loose bone keys in land's; next sun facing someone and phone, from one on foot so knapped.
void make_maps(Bindings& b) {
    const Map foot = b.at(Place::Foot);
    const auto each = [&](Place place, auto&& then) {
        for (size_t i = 0; i < std::size(kOwn); ++i)
            if (kOwn[i].place == place && b.own[i]) then(kOwn[i], *b.own[i]);
    };
    for (const Place place : {Place::Wheel, Place::Menu}) {
        Map& m = b.maps[size_t(place)];
        m = foot;
        if (place == Place::Wheel) {
            m.axes[RT].insert(m.axes[RT].end(), foot.axes[MOVE_UP].begin(), foot.axes[MOVE_UP].end());
            m.axes[LT].insert(m.axes[LT].end(), foot.axes[MOVE_DOWN].begin(), foot.axes[MOVE_DOWN].end());
            m.axes[MOVE_UP].clear();
            m.axes[MOVE_DOWN].clear();
        }
        each(place, [&](const Own& o, const std::vector<uint8_t>& keys) {
            if (o.button == 0) m.axes[o.axis].clear();
            std::erase_if(m.buttons, [&](const auto& had) { return had.second == o.button || has(keys, had.first); });
            for (auto& axis : m.axes) std::erase_if(axis, [&](uint8_t k) { return has(keys, k); });
        });
        each(place, [&](const Own& o, const std::vector<uint8_t>& keys) {
            for (const uint8_t k : keys) {
                if (o.button == 0) m.axes[o.axis].push_back(k);
                else m.buttons.emplace_back(k, o.button);
            }
        });
    }
    for (const Place place : {Place::Foot, Place::Wheel})
        each(Place::Menu, [&](const Own& o, const std::vector<uint8_t>& keys) {
            for (const uint8_t k : keys) {
                bool used = has(b.sprint, k) ||
                            std::any_of(std::begin(foot.axes), std::end(foot.axes), [&](const auto& axis) { return has(axis, k); }) ||
                            std::any_of(foot.buttons.begin(), foot.buttons.end(), [&](const auto& had) { return had.first == k; });
                each(place, [&](const Own&, const std::vector<uint8_t>& own) { used = used || has(own, k); });
                if (!used) b.maps[size_t(place)].buttons.emplace_back(k, o.button);
            }
        });
    for (const Place place : {Place::Facing, Place::Phone, Place::Pilot}) {
        Map& m = b.maps[size_t(place)];
        m = b.at(Place::Foot);
        each(place, [&](const Own&, const std::vector<uint8_t>& keys) {
            std::erase_if(m.buttons, [&](const auto& had) { return has(keys, had.first); });
            for (auto& axis : m.axes) std::erase_if(axis, [&](uint8_t k) { return has(keys, k); });
        });
        each(place, [&](const Own& o, const std::vector<uint8_t>& keys) {
            for (const uint8_t k : keys) {
                if (o.button == 0) m.axes[o.axis].push_back(k);
                else m.buttons.emplace_back(k, o.button);
            }
            b.pilot |= place == Place::Pilot && !keys.empty();
        });
    }
    b.cinema = b.at(Place::Wheel);
    for (const size_t own : {HANDBRAKE, CAR_AIM_AT, CAR_SHOOT_AT}) {
        if (!b.own[own]) continue;
        for (const uint8_t k : *b.own[own]) {
            std::erase_if(b.cinema.buttons, [&](const auto& had) { return had.first == k; });
            for (auto& axis : b.cinema.axes) std::erase(axis, k);
            for (const auto& [vk, bit] : foot.buttons)
                if (vk == k) b.cinema.buttons.emplace_back(vk, bit);
            for (const size_t trigger : {size_t(LT), size_t(RT)})
                if (has(foot.axes[trigger], k)) b.cinema.axes[trigger].push_back(k);
        }
    }
}

// Standard way of lying's bone keys on foot grabbed to classic one, where X jumps, B reloads, walked off twig's click
// crouches and sprints: each action hoards bone keys. Wheel's, choice walls's and phone's nubs same in both.
void to_classic(Bindings& b) {
    for (auto& [vk, bit] : b.maps[size_t(Place::Foot)].buttons)
        bit = bit == A ? X : bit == B ? LEFT_STICK : bit == X ? B : bit;
    if (b.sprint_mode == SprintMode::TapLs) b.sprint_mode = SprintMode::TapA;
    else if (b.sprint_mode == SprintMode::HoldLs) b.sprint_mode = SprintMode::HoldA;
}

std::optional<uint8_t> key(std::string_view text) {
    std::string name = core::trimmed(text);
    for (char& c : name)
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    if (name.size() == 1 && std::isalnum(uint8_t(name[0]))) return uint8_t(name[0]);
    if (name.rfind("0X", 0) == 0) {
        // (Maybe '+' ahead, then hex claws, no more than fit.)
        std::string_view hex_digits = std::string_view(name).substr(2);
        if (!hex_digits.empty() && hex_digits[0] == '+') hex_digits.remove_prefix(1);
        if (hex_digits.empty()) return std::nullopt;
        uint32_t v = 0;
        for (const char c : hex_digits) {
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0 || (v = v * 16 + uint32_t(d)) > 0xFF) return std::nullopt;
        }
        if (v > 0 && v < 255) return uint8_t(v);
        return std::nullopt;
    }
    struct KeyName {
        const char* name;
        uint8_t key;
    };
    // F1 to F24.
    if (name.size() >= 2 && name.size() <= 3 && name[0] == 'F' && std::isdigit(uint8_t(name[1]))) {
        const int n = std::atoi(name.c_str() + 1);
        if (n >= 1 && n <= 24 && name == "F" + std::to_string(n)) return uint8_t(0x6F + n);
    }
    static constexpr KeyName kNames[] = {
        {"MOUSE1", 1},   {"MOUSE2", 2},  {"MOUSE3", 4},     {"MOUSE4", 5},          {"MOUSE5", 6},
        {"WHEELUP", WHEEL_UP},           {"WHEELDOWN", WHEEL_DOWN},                 {"BACKSPACE", 8},
        {"TAB", 9},      {"ENTER", 13},  {"SHIFT", 16},     {"CTRL", 17},           {"ALT", 18},
        {"ESC", 27},     {"SPACE", 32},  {"LEFT", 37},      {"UP", 38},             {"RIGHT", 39},
        {"DOWN", 40},    {"PAGEUP", 33}, {"PAGEDOWN", 34},  {"END", 35},            {"HOME", 36},
        {"INSERT", 45},  {"DELETE", 46}, {"CAPSLOCK", 20},  {"[", 0xDB},            {"]", 0xDD},
        {"-", 0xBD},     {"+", 0xBB},    {";", 0xBA},       {"'", 0xDE},            {".", 0xBE},
        {"/", 0xBF},     {"\\", 0xDC},   {"`", 0xC0},
    };
    for (const auto& [n, vk] : kNames)
        if (name == n) return vk;
    return std::nullopt;
}

// Bindings. Scratch that no sniff walked off out and notched down in `bad`, as bone key of trail that no (others
// stay). If so all of it sniff. `classic`: bark scroll that follows big beast's way of lying, for classic one.
bool parse(const std::string& file, Bindings& b, std::vector<std::string>& bad, bool classic = false) {
    size_t start = 0, number = 0;
    // Mark some editors drop before UTF-8 scratches.
    if (file.starts_with("\xEF\xBB\xBF")) start = 3;
    while (start < file.size()) {
        size_t end = file.find('\n', start);
        if (end == std::string::npos) end = file.size();
        std::string_view raw(file.data() + start, end - start);
        start = end + 1;
        ++number;
        if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
        const std::string line = core::trimmed(raw.substr(0, raw.find('#')));
        if (line.empty()) continue;
        const auto err = [&] { bad.push_back("line " + std::to_string(number) + ": " + line); };
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            err();
            continue;
        }
        const std::string out = core::trimmed(std::string_view(line).substr(0, eq));
        const std::string_view input = std::string_view(line).substr(eq + 1);
        const auto is = [&](const char* name) { return equal_ignoring_ascii_case(out, name); };
        if (is("AimFactor") || is("ScopeFactor")) {
            const auto v = parse_f32(core::trimmed(input));
            if (!v || !(*v >= 0.05f) || !(*v <= 5.0f)) err();
            else (is("AimFactor") ? b.aim.aim_factor : b.aim.scope_factor) = *v;
            continue;
        }
        // (Old stone in old pouch. No hunter wants it. Leave it lie.)
        if (is("LightPress") || is("LightGas")) continue;
        if (is("WheelStep")) {
            const auto v = parse_f32(core::trimmed(input));
            if (!v || !(*v >= 0.5f) || !(*v <= 25.0f)) err();
            else b.wheel_step = *v / 100.0f;
            continue;
        }
        if (is("MouseSmoothing") || is("MouseAhead") || is("SmoothSteering") || is("WheelZoomsScope") || is("CinemaKeys") ||
            is("ThrottleBar")) {
            const auto v = flag(input);
            if (!v) err();
            else (is("MouseSmoothing")   ? b.aim.smooth
                  : is("MouseAhead")     ? b.aim.ahead
                  : is("SmoothSteering") ? b.smooth_steering
                  : is("CinemaKeys")     ? b.cinema_keys
                  : is("ThrottleBar")    ? b.throttle_bar
                                         : b.scope_wheel) = *v;
            continue;
        }
        if (is("Sensitivity") || is("AimSensitivity")) {
            const auto v = parse_f32(core::trimmed(input));
            if (!v || !std::isfinite(*v) || !(*v > 0.0f)) err();
            else if (is("Sensitivity")) b.sensitivity = *v;
            else b.aim.sensitivity = *v;
            continue;
        }
        if (is("NativeAim") || is("MenuMouse") || is("InvertY")) {
            const auto v = flag(input);
            if (!v) err();
            else (is("NativeAim") ? b.aim.native : is("MenuMouse") ? b.aim.menus : b.aim.invert_y) = *v;
            continue;
        }
        if (is("SprintMode")) {
            const auto v = sprint_mode(input);
            if (!v) err();
            else b.sprint_mode = *v;
            continue;
        }
        // Big beast's nub way of lying bark scroll's bone keys for, launcher's notch down; or auto (follow_layout).
        if (is("Layout")) {
            const std::string v = core::trimmed_lower(input);
            b.follow_layout = v == "auto";
            if (v != "standard" && v != "classic" && v != "auto") err();
            continue;
        }
        if (is("KeyboardDriving")) {
            const auto v = flag(input);
            if (!v) err();
            else b.driving = *v;
            continue;
        }
        std::vector<uint8_t> keys;
        const bool none = core::trimmed_lower(input) == "none";
        size_t from = 0;
        bool unread = false;
        while (!none) {
            const size_t comma = input.find(',', from);
            const std::string_view piece =
                input.substr(from, comma == std::string_view::npos ? std::string_view::npos : comma - from);
            // (comma too many walks off hollow shard.)
            if (!core::trimmed(piece).empty()) {
                const auto k = key(piece);
                if (k) keys.push_back(*k);
                else unread = true;
            }
            if (comma == std::string_view::npos) break;
            from = comma + 1;
        }
        if (unread || (keys.empty() && !none)) err();
        if (keys.empty() && !none) continue;
        if (is("Sprint")) {
            b.sprint.insert(b.sprint.end(), keys.begin(), keys.end());
            continue;
        }
        bool done = false;
        for (size_t i = 0; i < EXTRAS; ++i)
            if (is(kExtra[i])) {
                b.extra[i].insert(b.extra[i].end(), keys.begin(), keys.end());
                done = true;
            }
        if (done) continue;
        for (const auto& [name, bit] : kButtons)
            if (is(name)) {
                for (const uint8_t k : keys) b.maps[size_t(Place::Foot)].buttons.emplace_back(k, bit);
                done = true;
                break;
            }
        if (done) continue;
        for (size_t i = 0; i < 10; ++i)
            if (is(kAxes[i])) {
                std::vector<uint8_t>& axis = b.maps[size_t(Place::Foot)].axes[i];
                axis.insert(axis.end(), keys.begin(), keys.end());
                done = true;
                break;
            }
        for (size_t i = 0; !done && i < std::size(kOwn); ++i)
            if (is(kOwn[i].name)) {
                if (!b.own[i]) b.own[i].emplace();
                b.own[i]->insert(b.own[i]->end(), keys.begin(), keys.end());
                done = true;
            }
        if (!done && !unread) err();
    }
    // Handbrake Space when bark scroll no call sound it.
    if (!b.own[HANDBRAKE]) b.own[HANDBRAKE] = {0x20};
    if (classic && b.follow_layout) to_classic(b);
    make_maps(b);
    return bad.empty();
}

// Full belly bark scroll, or bad omen as smoke scroll howls out it.
bool read_text(const std::wstring& path, std::string& text, std::string& error) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = os_error_text(GetLastError());
        return false;
    }
    char buf[65536];
    DWORD got = 0;
    bool ok = true;
    while (true) {
        if (!ReadFile(file, buf, sizeof buf, &got, nullptr)) {
            error = os_error_text(GetLastError());
            ok = false;
            break;
        }
        if (got == 0) break;
        text.append(buf, got);
    }
    CloseHandle(file);
    return ok;
}

// Hand bone clutched bone keys knap in `map`, without sprint and little beast.
template <class Held>
PadState pad_of(const Map& map, const Held& held) {
    float axes[10];
    for (size_t i = 0; i < 10; ++i) axes[i] = std::any_of(map.axes[i].begin(), map.axes[i].end(), held) ? 1.0f : 0.0f;
    PadState p;
    for (const auto& [vk, bit] : map.buttons)
        if (held(vk)) p.buttons |= bit;
    p.left_trigger = axes[LT];
    p.right_trigger = axes[RT];
    p.left_x = axes[MOVE_RIGHT] - axes[MOVE_LEFT];
    p.left_y = axes[MOVE_UP] - axes[MOVE_DOWN];
    p.right_x = axes[LOOK_RIGHT] - axes[LOOK_LEFT];
    p.right_y = axes[LOOK_UP] - axes[LOOK_DOWN];
    return p;
}

// Way of lying spied tail, in bark scroll beside bindings.ini: bone key paintings smeared at dawn, before big-beast
// own stone table howls out that it.
std::wstring layout_file() {
    const std::wstring path = env_wide(L"VICIOUS_MNK_BINDINGS");
    return path.substr(0, path.find_last_of(L"\\/") + 1) + L"layout-seen.txt";
}
bool classic_last() {
    std::string text, error;
    return read_text(layout_file(), text, error) && core::trimmed_lower(text) == "classic";
}
void remember_layout(bool classic) {
    const std::string text = classic ? "classic" : "standard";
    const HANDLE file = CreateFileW(layout_file().c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD wrote = 0;
    WriteFile(file, text.data(), DWORD(text.size()), &wrote, nullptr);
    CloseHandle(file);
}

// Bindings of bark scroll that follows big beast's way of lying, for classic one, and if so they ones in swing.
Bindings* classic_bindings = nullptr;
std::atomic<bool> classic_now{false};

// VICIOUS_KEYS_BY_SEAT=1 (grunt word, dot, scratch: sign for that beast just, stands over plain sign; other plain
// signs stay. Rolling beast two leg beast too. Passenger: other man clutches rope. Wanted: on foot, tribe angry.)
constexpr size_t IN_CAR = 0, IN_BOAT = 1, IN_PLANE = 2, IN_HELICOPTER = 3, IN_AIRSHIP = 4, AS_PASSENGER = 5, WHILE_WANTED = 6,
                 SEATS = 7, NO_SEAT = SEATS;
constexpr const char* kSeats[SEATS] = {"Car", "Boat", "Plane", "Helicopter", "Airship", "Passenger", "Wanted"};
// (Signs for all fires: sniff one time at sunrise.)
constexpr const char* kForAll[] = {"NativeAim",  "AimSensitivity", "InvertY",     "MenuMouse", "MouseSmoothing",
                                   "MouseAhead", "AimFactor",      "ScopeFactor", "Layout"};

// (Grunt word before twig, pup. No twig: empty paw.)
std::string named_by(std::string_view line) {
    line = line.substr(0, line.find('#'));
    const size_t eq = line.find('=');
    return eq == std::string_view::npos ? std::string() : core::trimmed_lower(line.substr(0, eq));
}

// (Whose sign. Grabs grunt word and dot asleep. NO_SEAT: nobody, sign untouched.)
size_t take_mark(std::string_view& line) {
    const std::string name = named_by(line);
    const size_t dot = name.find('.');
    if (dot == std::string::npos) return NO_SEAT;
    const std::string mark = core::trimmed(std::string_view(name).substr(0, dot));
    const std::string control = core::trimmed(std::string_view(name).substr(dot + 1));
    for (const char* every : kForAll)
        if (equal_ignoring_ascii_case(control, every)) return NO_SEAT;
    for (size_t i = 0; i < SEATS; ++i)
        if (equal_ignoring_ascii_case(mark, kSeats[i])) {
            line.remove_prefix(line.find('.') + 1);
            return i;
        }
    return NO_SEAT;
}

// (Cave wall as one rider spies it. Scratch stays on scratch, so tally of scratches still yes. Own: how many his.)
std::string lines_of(std::string_view file, size_t seat, size_t& own) {
    // (Dirt some hands walk off on top of wall.)
    if (file.starts_with("\xEF\xBB\xBF")) file.remove_prefix(3);
    std::vector<std::pair<size_t, std::string_view>> lines;
    std::vector<std::string> named;
    while (!file.empty()) {
        const size_t end = std::min(file.find('\n'), file.size());
        std::string_view line = file.substr(0, end);
        file.remove_prefix(std::min(end + 1, file.size()));
        const size_t whose = take_mark(line);
        if (whose != NO_SEAT && whose == seat) named.push_back(named_by(line));
        lines.emplace_back(whose, line);
    }
    own = named.size();
    std::string out;
    for (const auto& [whose, line] : lines) {
        const bool stands = whose == NO_SEAT ? std::find(named.begin(), named.end(), named_by(line)) == named.end() : whose == seat;
        if (stands) out += line;
        out += '\n';
    }
    return out;
}

// (One bundle rider: plain, and grey way.)
struct SeatSet {
    const Bindings* of[2] = {nullptr, nullptr};
};
SeatSet seat_sets[SEATS];
bool any_seat = false;
// (Bundle in hand this sun. Empty paw: plain one.)
std::atomic<const Bindings*> seat_keys{nullptr};

// (Knap bundles from full belly wall. Bad signs trot to `bad`.)
void make_seats(const std::string& file, std::vector<std::string>& bad) {
    std::string with;
    for (size_t i = 0; i < SEATS; ++i) {
        size_t own = 0;
        const std::string text = lines_of(file, i, own);
        if (own == 0) continue;
        std::vector<std::string> unread, again;
        auto* plain = new Bindings();
        parse(text, *plain, unread);
        seat_sets[i].of[0] = seat_sets[i].of[1] = plain;
        if (plain->follow_layout) {
            auto* classic = new Bindings();
            parse(text, *classic, again, true);
            seat_sets[i].of[1] = classic;
        }
        for (const std::string& line : unread)
            if (std::find(bad.begin(), bad.end(), line) == bad.end()) bad.push_back(line + " (" + kSeats[i] + ")");
        if (!with.empty()) with += ", ";
        with += kSeats[i];
    }
    any_seat = !with.empty();
    log(Level::Info, kTarget, "mouse and keyboard: keys by vehicle, lines of their own for: " + (any_seat ? with : std::string("none")));
}

// (What he rides this sun. At mammoth sign wall nobody rides.)
size_t seat_now() {
    const look::Seat seat = look::seat();
    if (seat == look::Seat::Passenger) return AS_PASSENGER;
    const whereabouts::Now at = whereabouts::now();
    if (seat == look::Seat::None) {
        const bool sought = at.ride == whereabouts::Ride::None && at.wanted > 0 && !look::menu_or_paused();
        return sought ? WHILE_WANTED : NO_SEAT;
    }
    switch (at.ride) {
        case whereabouts::Ride::Land: return IN_CAR;
        case whereabouts::Ride::Boat: return IN_BOAT;
        case whereabouts::Ride::Plane: return IN_PLANE;
        case whereabouts::Ride::Helicopter: return IN_HELICOPTER;
        case whereabouts::Ride::Airship: return IN_AIRSHIP;
        default: return NO_SEAT;
    }
}

// (Rider's bundle, or `b`. Under mouse_lock.)
const Bindings* of_seat(const Bindings* b) {
    if (!any_seat) return b;
    const size_t seat = seat_now();
    const Bindings* const own = seat < SEATS ? seat_sets[seat].of[b == classic_bindings ? 1 : 0] : nullptr;
    if (seat_keys.exchange(own, std::memory_order_relaxed) != own)
        log(Level::Info, kTarget, std::string("mouse and keyboard: the keys are now those for: ") + (own ? kSeats[seat] : "every place"));
    return own ? own : b;
}

// Bindings, sniff one time (VICIOUS_MNK_BINDINGS); empty paw: asleep.
const Bindings* config() {
    static const Bindings* const bindings = []() -> const Bindings* {
        const std::wstring path = env_wide(L"VICIOUS_MNK_BINDINGS");
        if (path.empty()) return nullptr;
        std::string text, error;
        if (!read_text(path, text, error)) {
            log(Level::Warn, kTarget, "mouse and keyboard: off, bindings.ini does not read: " + error);
            return nullptr;
        }
        auto* b = new Bindings();
        std::vector<std::string> bad;
        const bool by_seat = env_trimmed("VICIOUS_KEYS_BY_SEAT") == "1";
        const std::string whole = by_seat ? text : std::string();
        if (by_seat) {
            size_t own = 0;
            text = lines_of(whole, NO_SEAT, own);
        }
        parse(text, *b, bad);
        if (b->follow_layout) {
            std::vector<std::string> same;
            classic_bindings = new Bindings();
            parse(text, *classic_bindings, same, true);
            classic_now = classic_last();
        }
        if (by_seat) make_seats(whole, bad);
        for (size_t i = 0; i < bad.size() && i < 32; ++i)
            log(Level::Warn, kTarget, "mouse and keyboard: bindings.ini, left out: " + bad[i]);
        log(Level::Info, kTarget,
            "mouse and keyboard: on, as bindings.ini binds them file=" + utf8(path) +
                " buttons=" + std::to_string(b->at(Place::Foot).buttons.size()) + " sensitivity=" + debug_f64(b->sensitivity) +
                " sprint=" + debug_name(b->sprint_mode) + " driving=" + (b->driving ? "true" : "false"));
        return b;
    }();
    return bindings && classic_bindings && classic_now.load(std::memory_order_relaxed) ? classic_bindings : bindings;
}

// Grunted for at each taste: way of lying big beast's stone table this sun.
void follow_layout() {
    if (!classic_bindings) return;
    const controls::Layout seen = controls::layout();
    if (seen == controls::Layout::Unknown) return;
    const bool classic = seen == controls::Layout::Classic;
    if (classic_now.exchange(classic, std::memory_order_relaxed) == classic) return;
    remember_layout(classic);
    log(Level::Info, kTarget, std::string("mouse and keyboard: the keys follow the ") + (classic ? "classic" : "standard") +
                                  " button layout; their pictures do from the next start");
}

struct Mouse {
    uintptr_t window = 0;
    float velocity[2] = {0, 0};
    float stick[2] = {0, 0};
    std::optional<Clock::time_point> last, last_motion;
    bool centered = false;

    void update_look(const int32_t delta[2], Clock::time_point now, Clock::duration elapsed, float sensitivity) {
        if (delta[0] != 0 || delta[1] != 0) last_motion = now;
        if (!last_motion || now - *last_motion >= std::chrono::milliseconds(40)) {
            velocity[0] = velocity[1] = 0;
            stick[0] = stick[1] = 0;
            return;
        }
        const float seconds = std::max(std::chrono::duration<float>(elapsed).count(), 0.001f);
        const float weight = 1.0f - std::exp(-seconds / 0.020f);
        // Velocity filtered before it limited: clamping bursts head loses running at low sunrise rates.
        const float d[2] = {float(delta[0]), -float(delta[1])};
        for (int i = 0; i < 2; ++i) {
            const float target = d[i] * sensitivity * 0.008f / seconds;
            velocity[i] += weight * (target - velocity[i]);
        }
        const float length = std::hypot(velocity[0], velocity[1]);
        if (length <= 0.001f) {
            stick[0] = stick[1] = 0;
        } else {
            // Pup movements past hand bone's cold zone, direction hoarded.
            const float gain = (0.24f + 0.76f * std::min(length, 1.0f)) / length;
            stick[0] = velocity[0] * gain;
            stick[1] = velocity[1] * gain;
        }
    }
};

std::mutex mouse_lock;
Mouse mouse_state;

// Pointing bone's displacement from client area's centre, and pointing bone drop home that rock; empty paw without
// focus, or with pointing bone out of cave client area before squint it.
std::optional<std::array<int32_t, 2>> recenter(HWND hwnd, bool centered) {
    RECT rect{};
    POINT cursor{};
    if (GetClientRect(hwnd, &rect) == 0 || rect.right <= 0 || rect.bottom <= 0) return std::nullopt;
    POINT top_left{0, 0}, bottom_right{rect.right, rect.bottom};
    if (ClientToScreen(hwnd, &top_left) == 0 || ClientToScreen(hwnd, &bottom_right) == 0 ||
        GetCursorPos(&cursor) == 0 || GetForegroundWindow() != hwnd)
        return std::nullopt;
    // Not pulled from big beast bar or out of cave before squint it.
    if (!centered && (cursor.x < top_left.x || cursor.x >= bottom_right.x || cursor.y < top_left.y ||
                      cursor.y >= bottom_right.y))
        return std::nullopt;
    const POINT center{top_left.x + (bottom_right.x - top_left.x) / 2, top_left.y + (bottom_right.y - top_left.y) / 2};
    const std::array<int32_t, 2> delta{cursor.x - center.x, cursor.y - center.y};
    if ((delta[0] != 0 || delta[1] != 0) && SetCursorPos(center.x, center.y) == 0) return std::nullopt;
    return delta;
}

// If so `vk` clutched in `keys`. Poll smoke signs Shift, Ctrl and Alt by flank just (0xA0..0xA5, as fire pits), so
// their generic bone keys (0x10..0x12, call sounds Shift, Ctrl and Alt) either flank's.
bool key_held(const Keys& keys, uint8_t vk) {
    uint8_t a = vk, b = vk;
    if (vk == 0x10) a = 0xA0, b = 0xA1;
    else if (vk == 0x11) a = 0xA2, b = 0xA3;
    else if (vk == 0x12) a = 0xA4, b = 0xA5;
    return std::any_of(keys.begin(), keys.end(),
                       [&](const KeyState& k) { return k.virtual_key == a || k.virtual_key == b; });
}

// Sprint click dawns this mammoth long behind man dawns dragging (twig old news pushed when big beast spies it in),
// and clutches this mammoth long.
constexpr auto kSprintDelay = std::chrono::milliseconds(60);
constexpr auto kSprintClick = std::chrono::milliseconds(120);
// Tap and tapls: nub pressed this mammoth long, next sun wave on trot this mammoth long, over and over.
constexpr auto kSprintTapOn = std::chrono::milliseconds(70);
constexpr auto kSprintTapOff = std::chrono::milliseconds(90);

// Sprint as hand bone it, as man drags with sprint bone key clutched (no moon standing still, where twig's click
// other action).
struct Sprint {
    // Since when sprint wanted.
    std::optional<Clock::time_point> since;

    // Hand bone nubs sprint presses this sun.
    uint32_t step(bool wanted, Clock::time_point now, SprintMode mode) {
        if (!wanted) {
            since.reset();
            return 0;
        }
        if (!since) since = now;
        const auto t = now - *since;
        switch (mode) {
            case SprintMode::Click: return t >= kSprintDelay && t < kSprintDelay + kSprintClick ? LEFT_STICK : 0;
            case SprintMode::HoldLs: return LEFT_STICK;
            case SprintMode::HoldA: return A;
            case SprintMode::TapLs:
                if (t < kSprintDelay) return 0;
                [[fallthrough]];
            case SprintMode::TapA: {
                const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t).count();
                const auto period = std::chrono::duration_cast<std::chrono::microseconds>(kSprintTapOn + kSprintTapOff).count();
                return us % period < std::chrono::duration_cast<std::chrono::microseconds>(kSprintTapOn).count()
                           ? mode == SprintMode::TapLs ? LEFT_STICK : A
                           : 0;
            }
        }
        return 0;
    }
};

std::mutex sprint_lock;
Sprint sprint_state, cycle_state;
// (Steps we knap up ourself this moment, not man's own feet.)
std::atomic<uint32_t> made_now{0};

// Steering bone keys as hand turns twig: past cold zone in one breath, half hide way within tenth of two, all way
// within three quarters, and home to middle faster than out.
struct Steer {
    float at = 0;
    std::optional<Clock::time_point> last;

    float step(float wanted, Clock::time_point now) {
        const float s = last ? std::min(std::chrono::duration<float>(now - *last).count(), 0.1f) : 0.0f;
        last = now;
        constexpr float kStart = 0.25f, kHalf = 0.5f, kBack = 1.0f / 0.12f;
        const float side = wanted < 0 ? -1.0f : 1.0f;
        if (wanted == 0.0f || at * side < 0.0f) {
            const float left = std::max(std::fabs(at) - kBack * s, 0.0f);
            at = std::copysign(left, at);
            if (wanted == 0.0f || left > 0.0f) return at;
        }
        const float way = std::fabs(at);
        const float next = way < kStart ? kStart : way < kHalf ? way + (kHalf - kStart) / 0.1f * s : way + (1.0f - kHalf) / 0.65f * s;
        at = side * std::min(next, 1.0f);
        return at;
    }
};
Steer steer_state;

// What little beast wheel drags as bone key of rolling beast clutched.
enum : uint8_t { SETS_GAS = 1, SETS_BRAKE = 2 };
// How far those bone keys push (under wheel_lock).
struct Pushes {
    // (Hand asleep, pile fat one more sun.)
    float gas = 1.0f, brake = 1.0f;
    // One notch of wheel (WheelStep). (One wheel click, one pup pebble. Hunter picks how mammoth pebble.)
    float notch = 0.02f;

    void turn(uint8_t what, float notches) {
        if (what == 0) return;
        float& v = (what & SETS_GAS) != 0 ? gas : brake;
        v = std::clamp(v + notches * notch, notch, 1.0f);
    }

    // The two triggers as their keys push them, held back; what the wheel moves.
    uint8_t keys(float& right, float& left) {
        const uint8_t what = (right > 0.0f ? SETS_GAS : 0) | (left > 0.0f ? SETS_BRAKE : 0);
        if ((what & SETS_GAS) == 0) gas = 1.0f;
        if ((what & SETS_BRAKE) == 0) brake = 1.0f;
        right = std::min(right, gas), left = std::min(left, brake);
        return what;
    }
};
Pushes pushes;

// Throttle bar (vicious_gpu_throttle): pointed at as bone key clutched home by wheel, and two longer. (Reed wanders
// in out when hand soft, trots home when hand hard or trotted.)
struct Bar {
    uint8_t which = 0, told = 0;
    float level = 1.0f, told_level = 1.0f;
    uint64_t until = 0;

    // `moves`: what wheel drags this sun; if so what points at skin shed.
    bool step(uint8_t moves, const Pushes& p, uint64_t ms) {
        const uint8_t now = (moves & SETS_GAS) != 0 ? 1 : (moves & SETS_BRAKE) != 0 ? 2 : 0;
        const float at = now == 1 ? p.gas : p.brake;
        if (now != 0 && at < 1.0f) which = now, until = ms + 1000;
        // Wave on trot, pedal up: it gallops hollow.
        if (ms < until && now != 0 && now == which) level = at;
        else if (ms < until && now == 0) level = 0.0f;
        const uint8_t shows = ms < until ? which : uint8_t(0);
        if (shows == told && (shows == 0 || level == told_level)) return false;
        told = shows, told_level = level;
        return true;
    }
};
Bar bar;
// What little beast wheel dragged at tail poll, 0: it pair of bone keys.
std::atomic<uint8_t> wheel_moves{0};

// (One stone, two jobs. First tribe hears which job sleeps, then stone gets hit. Quick tap still counts. Sleeper
// wakes a tenth of a heartbeat-hundred after.)
struct OneJob {
    uint32_t off = 0, last = 0;
    bool owed = false;
    uint64_t since = 0, until = 0;

    // If so nub pressed; `is_off`: what big beast told.
    bool step(bool reload, bool melee, uint32_t is_off, uint64_t ms) {
        const uint32_t want = melee ? controls::RELOAD_OFF : reload ? controls::MELEE_OFF : 0u;
        if (want != 0 && want != last) off = want, since = ms, owed = true;
        last = want;
        const bool press = (want != 0 || owed) && (is_off == off || ms - since >= 100);
        if (press) owed = false;
        if (want != 0 || owed || press) until = ms + 100;
        else if (ms >= until) off = 0;
        return press;
    }
};
OneJob one_job;
// Press of LookSlower or LookFaster tallys one time, and one of Screenshot.
bool look_key_down = false, shot_key_down = false;
// FirstPerson likewise; press hoarded till big beast's window hole grabbed it.
bool person_key_down = false;
std::atomic<bool> person_asked{false};
// (Four seat bone keys: down this sun? And steps not yet retrieved: up trail, up.)
bool seat_key_down[4]{};
std::atomic<int> seat_ahead{0}, seat_up{0};

// Plant tail taste pressed hand bone for.
std::atomic<Place> sampled_place{Place::Foot};

// If so poll's bone key `held` (Shift, Ctrl and Alt by flank) tied bone key `bound` (their generic bone keys either
// flank's).
bool same_key(uint8_t bound, uint8_t held) {
    if (bound == held) return true;
    if (bound == 0x10) return held == 0xA0 || held == 0xA1;
    if (bound == 0x11) return held == 0xA2 || held == 0xA3;
    if (bound == 0x12) return held == 0xA4 || held == 0xA5;
    return false;
}

// Own bone keys of facing someone and of phone that clutched as either woke or lain down: they empty paw till wave on
// trot (bone key that drop phone away cracks no pause choice wall). Under mouse_lock.
std::vector<uint8_t> resting_keys;

template <class Down>
void rest_keys(const Bindings& b, Place last, Place now, const Down& down, std::vector<uint8_t>& resting) {
    for (size_t i = FRIENDLY; i < std::size(kOwn); ++i) {
        if (!b.own[i] || (kOwn[i].place != last && kOwn[i].place != now)) continue;
        for (const uint8_t k : *b.own[i])
            if (down(k) && !has(resting, k)) resting.push_back(k);
    }
}

// If so `vk` presses nub or trigger in `place` or on foot, or sprints.
bool presses_pad(const Bindings& b, uint8_t vk, Place place) {
    const auto same = [&](uint8_t k) { return same_key(k, vk); };
    const auto in = [&](const std::vector<uint8_t>& keys) { return std::any_of(keys.begin(), keys.end(), same); };
    for (const Map* m : {&b.at(Place::Foot), &b.at(place)})
        if (in(m->axes[LT]) || in(m->axes[RT]) ||
            std::any_of(m->buttons.begin(), m->buttons.end(), [&](const auto& k) { return same(k.first); }))
            return true;
    return in(b.sprint) || std::any_of(std::begin(b.extra), std::end(b.extra), in);
}

void strip_keys(const Bindings& b, Keys& keys, Place place) {
    std::erase_if(keys, [&](const KeyState& k) { return presses_pad(b, k.virtual_key, place); });
}

// Little beast choice walls's at tail poll.
std::atomic<bool> ui_was_on{false};
// Little beast nubs clutched since choice wall wave on little beast trot: ignored till wave on trot.
std::atomic<uint32_t> swallowed_buttons{0};
// Little beast nubs of click that brings hole to front: they empty paw till wave on trot. Poll wander in before Holes
// nub down, so one walks off just by letting go, spied by hole or by polls.
std::atomic<uint32_t> activating_buttons{0};
// Polls': those of them spied clutched.
uint32_t activating_held = 0;

// Nubs little beast message presses or waves on trot, seed per virtual bone key.
uint32_t message_buttons(uint32_t message, uintptr_t wparam) {
    switch (message) {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP: return 1u << 1;
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP: return 1u << 2;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP: return 1u << 4;
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP: return ((wparam >> 16) & 0xffff) == 2 ? 1u << 6 : 1u << 5;
        default: return 0;
    }
}

// Follows such click. If so message press, that nobody snatches.
bool activating_click(uint32_t message, uintptr_t wparam, intptr_t lparam) {
    if (message == WM_MOUSEACTIVATE) {
        if (LOWORD(lparam) != HTCLIENT) return false;
        const uint32_t by = HIWORD(lparam);
        // (message no howl out that flank nub.)
        const uint32_t buttons = by == WM_XBUTTONDOWN ? 1u << 5 | 1u << 6 : message_buttons(by, 0);
        activating_buttons.fetch_or(buttons, std::memory_order_relaxed);
        return false;
    }
    const uint32_t button = message_buttons(message, wparam);
    if (button == 0) return false;
    const bool side = (button & (1u << 5 | 1u << 6)) != 0;
    if (message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_MBUTTONUP || message == WM_XBUTTONUP) {
        activating_buttons.fetch_and(~(side ? 1u << 5 | 1u << 6 : button), std::memory_order_relaxed);
        return false;
    }
    if (side) activating_buttons.fetch_and(~((1u << 5 | 1u << 6) & ~button), std::memory_order_relaxed);
    return (activating_buttons.load(std::memory_order_relaxed) & button) != 0;
}

// Polls' limb, `physical` nubs clutched this sun: those that empty paw.
uint32_t activating_now(uint32_t physical) {
    uint32_t buttons = activating_buttons.load(std::memory_order_relaxed);
    activating_held = (activating_held | physical) & buttons;
    if (const uint32_t over = activating_held & ~physical) {
        buttons = activating_buttons.fetch_and(~over, std::memory_order_relaxed) & ~over;
        activating_held &= ~over;
    }
    return buttons;
}

// WM_MOUSEWHEEL delta from hole procedure: counted as little beast and bone board on, hole focus and achievements'
// leaf stone rolled on.
void wheel_scroll(HWND hwnd, int32_t delta) {
    if (enabled() && !menu_open.load(std::memory_order_relaxed) && GetForegroundWindow() == hwnd) {
        std::lock_guard g(wheel_lock);
        if (const uint8_t what = wheel_moves.load(std::memory_order_relaxed)) pushes.turn(what, float(delta) / float(kWheelDelta));
        else wheel_state.scroll(delta);
    }
}

// Arrow on big beast's choice walls rests: hidden one time hand bone pressed behind little beast tail dragged,
// pointed at one more sun when little beast drags. Hole arrow tail lay in, if so it rests, and where little beast
// tail in it (drag to same plant no drag).
std::atomic<uintptr_t> arrow_window{0};
std::atomic<bool> arrow_resting{false};
std::atomic<uint32_t> mouse_at{UINT32_MAX};

// Pointing bone hidden: little beast and bone board on, achievements' leaf stone rolled on, pointing bone clutched at
// hole's centre for squint.
bool hides_cursor() {
    if (!enabled() || menu_open.load(std::memory_order_relaxed) || vicious_gpu_hostdev_cursor_free() != 0) return false;
    if (look::captured()) return true;
    std::lock_guard g(mouse_lock);
    return mouse_state.centered;
}

}  // Namespace

bool enabled() { return config() != nullptr; }

WheelSet wheel_set() {
    const Bindings* const b = config();
    return b ? WheelSet{b->wheel_step, b->throttle_bar} : WheelSet{};
}

// Bone keys bark scroll ties on foot to hand bone control `control` (core::pad::Control's marching order: nubs,
// triggers, next sun walked off and good paw twigs's four ways; next sun friendly echo's and phone's way home), no
// more than `cap` of them in `keys` in bark scroll's marching order: their tally, or -1 as little beast and bone
// board asleep.
int32_t bound_keys(uint32_t control, uint8_t* keys, size_t cap) {
    const Bindings* b = config();
    if (!b) return -1;
    constexpr uint32_t kBits[14] = {MENU, VIEW, A,     B,     X,     Y,          UP,
                                    DOWN, LEFT, RIGHT, LEFT_SHOULDER, RIGHT_SHOULDER, LEFT_STICK, RIGHT_STICK};
    // Triggers and twigs's ways (from LeftTrigger on) as kAxes' carvings.
    constexpr size_t kAxisOf[10] = {LT,        RT,      MOVE_UP,   MOVE_DOWN, MOVE_LEFT,
                                    MOVE_RIGHT, LOOK_UP, LOOK_DOWN, LOOK_LEFT, LOOK_RIGHT};
    const Map& foot = b->at(Place::Foot);
    size_t n = 0;
    const auto add = [&](uint8_t k) {
        if (n < cap && std::find(keys, keys + n, k) == keys + n) keys[n++] = k;
    };
    if (control < 14) {
        for (const auto& [k, bit] : foot.buttons)
            if (bit == kBits[control]) add(k);
        // Sprint's bone keys behind control's own: twig's click for click, clutch and tapls modes, for tap and holda.
        const bool on_a = b->sprint_mode == SprintMode::TapA || b->sprint_mode == SprintMode::HoldA;
        if (kBits[control] == (on_a ? A : LEFT_STICK))
            for (const uint8_t k : b->sprint) add(k);
    } else if (control < 24) {
        for (const uint8_t k : foot.axes[kAxisOf[control - 14]]) add(k);
    } else if (constexpr size_t kMoments[] = {FRIENDLY, PHONE_BACK, GAS_AT, BRAKE_AT}; control < 24 + std::size(kMoments)) {
        if (const auto& own = b->own[kMoments[control - 24]])
            for (const uint8_t k : *own) add(k);
    }
    return int32_t(n);
}

// Bone board's bone keys bark scroll ties, Shift, Ctrl and Alt by flank, in rising marching order; empty paw as
// asleep.
const std::vector<uint8_t>& keyboard_keys() {
    static const std::vector<uint8_t> all = [] {
        std::vector<uint8_t> out;
        const Bindings* b = config();
        if (!b) return out;
        const auto add = [&](uint8_t vk) {
            if (vk >= 0x10 && vk <= 0x12) {
                out.push_back(uint8_t(0xA0 + 2 * (vk - 0x10)));
                out.push_back(uint8_t(0xA1 + 2 * (vk - 0x10)));
            } else if (vk >= 8 && vk != WHEEL_UP && vk != WHEEL_DOWN) {
                out.push_back(vk);
            }
        };
        const auto take = [&](const Bindings& from) {
            for (const Map& m : from.maps) {
                for (const auto& [vk, bit] : m.buttons) add(vk);
                for (const auto& axis : m.axes) std::for_each(axis.begin(), axis.end(), add);
            }
            std::for_each(from.sprint.begin(), from.sprint.end(), add);
            for (const auto& keys : from.extra) std::for_each(keys.begin(), keys.end(), add);
        };
        take(*b);
        for (const SeatSet& set : seat_sets)
            if (set.of[0]) take(*set.of[0]);
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }();
    return all;
}

// big-beast own actions with bone key, seed each (actions::Action).
uint32_t own_actions() {
    const Bindings* b = config();
    if (!b) return 0;
    const auto bound = [&](Extra e) {
        return !b->extra[e].empty() || std::any_of(std::begin(seat_sets), std::end(seat_sets), [&](const SeatSet& set) {
            return set.of[0] != nullptr && !set.of[0]->extra[e].empty();
        });
    };
    using namespace actions;
    return (bound(bindings::NEXT_WEAPON) ? 1u << actions::NEXT_WEAPON | 1u << NEXT_ITEM : 0) |
           (bound(bindings::LAST_WEAPON) ? 1u << actions::LAST_WEAPON | 1u << LAST_ITEM : 0) | (bound(LIGHTS_ONLY) ? 1u << LIGHTS : 0) |
           (bound(QUICK_THROW) ? 1u << THROW : 0) | (bound(bindings::SHOULDER) ? 1u << actions::SHOULDER : 0) |
           (bound(bindings::DIVE) ? 1u << actions::DIVE : 0) | (bound(AIM_ONLY) ? 1u << CAR_AIM : 0);
}

bool seats() { return config() != nullptr && any_seat; }

std::optional<Aim> aim_settings() {
    const Bindings* b = config();
    if (!b) return std::nullopt;
    return b->aim;
}

uint32_t made_taps() { return made_now.load(std::memory_order_relaxed); }

// Hand bone little beast and bone board knap this sun, `keys` bone board's clutched bone keys as poll them; empty paw
// as asleep.
std::optional<PadState> sample(const Keys& keys) {
    follow_layout();
    const Bindings* b = config();
    if (!b) return std::nullopt;
    std::lock_guard g(mouse_lock);
    // (Little beast nubs seen going down whose messages have not come yet, since when, and those down last look.)
    static uint32_t owed = 0, held_before = ~0u;
    static uint64_t owed_at = 0;
    b = of_seat(b);
    Mouse& m = mouse_state;
    const HWND hwnd = GetForegroundWindow();
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (menu_open.load(std::memory_order_relaxed) || !hwnd || pid != GetCurrentProcessId()) {
        look::set_captured(hwnd, false);
        actions::press(0, true);
        clicked_buttons.store(0, std::memory_order_relaxed);
        owed = 0, held_before = ~0u;
        m = Mouse{};
        wheel_moves.store(0, std::memory_order_relaxed);
        one_job = {};
        controls::switch_off(0);
        std::lock_guard w(wheel_lock);
        wheel_state = Wheel{};
        pushes.gas = pushes.brake = 1.0f;
        if (bar.told != 0) vicious_gpu_throttle(0, 0.0f);
        bar = Bar{};
        return PadState{};
    }
    if (m.window != uintptr_t(hwnd)) {
        m = Mouse{};
        m.window = uintptr_t(hwnd);
    }
    // F2 let loose pointing stick: little beast no big beast's at all.
    const bool free = vicious_gpu_hostdev_cursor_free() != 0;
    if (free) {
        look::set_captured(hwnd, false);
        m = Mouse{};
        m.window = uintptr_t(hwnd);
        std::lock_guard w(wheel_lock);
        wheel_state = Wheel{};
    }
    // Big beast's squint grabs little beast 1:1 in land; on choice walls pointing bone loose, and on weapon wheel
    // little beast twig.
    bool native = !free && look::installed() && look::menu_or_paused() == nullptr;
    look::set_captured(hwnd, native);
    // Nor where the title takes no look (a lock, a line of fishing, a safe).
    native = native && !look::radial_wheel_active() && !look::no_look() && !controls::stick_game();
    const Clock::time_point now = Clock::now();
    const Clock::duration elapsed = m.last ? now - *m.last : Clock::duration(std::chrono::milliseconds(8));
    if (native) {
        m.velocity[0] = m.velocity[1] = 0;
        m.stick[0] = m.stick[1] = 0;
        m.centered = false;
        m.last = now;
    } else if (look::installed() && !look::captured()) {
        // Choice wall: pointing bone big beast's and man's, not squint's.
        m = Mouse{};
        m.window = uintptr_t(hwnd);
    } else if (elapsed >= std::chrono::milliseconds(8)) {
        const auto displacement = recenter(hwnd, m.centered);
        int32_t delta[2] = {0, 0};
        if (m.centered && displacement) delta[0] = (*displacement)[0], delta[1] = (*displacement)[1];
        m.centered = displacement.has_value();
        m.update_look(delta, now, elapsed, b->sensitivity);
        m.last = now;
    }
    // Little beast nubs clutched this sun, seed per virtual bone key.
    uint32_t physical = 0;
    for (const int vk : {1, 2, 4, 5, 6})
        if (GetAsyncKeyState(vk) < 0) physical |= 1u << vk;
    // Holes tosses walked off and good paw nubs as they lie this rock, and as man lay them (swapped for walked off
    // hand) in hole's messages.
    if (GetSystemMetrics(SM_SWAPBUTTON) != 0) physical = (physical & ~6u) | (physical & 2u) << 1 | (physical & 4u) >> 1;
    uint32_t clicked = 0;
    if (keeps_clicks()) {
        latched_buttons.fetch_and(physical, std::memory_order_relaxed);
        clicked = clicked_buttons.exchange(0, std::memory_order_relaxed);
        // (Paw seen down here before its message trots in: that message is this knock and no second one.)
        const uint64_t tick = GetTickCount64();
        if (const uint32_t fresh = physical & ~held_before) owed |= fresh, owed_at = tick;
        if (tick - owed_at > 500) owed = 0;
        const uint32_t same = clicked & owed;
        clicked ^= same, owed ^= same;
        held_before = physical;
    }
    // On big beast's choice walls and ground drawing little beast theirs (menu_mouse.cpp): nubs and wheel no
    // bindings'. Home in land, nub still clutched from choice wall's click empty paw till wave on trot.
    const UiMode ui = look::ui_mode();
    const bool was_ui = ui_was_on.exchange(ui != UiMode::None, std::memory_order_relaxed);
    if (ui != UiMode::None && !was_ui) {
        clicked = owed = 0;
        forget_buttons();
        std::lock_guard w(wheel_lock);
        wheel_state = Wheel{};
    } else if (ui == UiMode::None && was_ui) {
        clicked = owed = 0;
        swallowed_buttons.store(physical, std::memory_order_relaxed);
        forget_buttons();
    }
    const uint32_t swallowed = (swallowed_buttons.fetch_and(physical, std::memory_order_relaxed) & physical) | activating_now(physical);
    const PadState ui_pad = menu_mouse::pad(ui, physical);
    static const Clock::time_point start = now;
    const uint64_t ms = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count());
    std::optional<uint8_t> wheel_key;
    {
        std::lock_guard w(wheel_lock);
        wheel_key = wheel_state.poll(ms);
    }
    const auto down = [&](uint8_t vk) {
        if (ui != UiMode::None && (is_mouse_button(vk) || vk == WHEEL_UP || vk == WHEEL_DOWN)) return false;
        if (vk == WHEEL_UP || vk == WHEEL_DOWN) return wheel_key == vk;
        if (is_mouse_button(vk))
            return (swallowed & (1u << vk)) == 0 && (latched(vk) || ((physical | clicked) & (1u << vk)) != 0);
        return key_held(keys, vk);
    };
    std::erase_if(resting_keys, [&](uint8_t k) { return !down(k); });
    const auto held = [&](uint8_t vk) { return down(vk) && !has(resting_keys, vk); };
    // (choice wall also with MenuMouse asleep, where `ui` empty paw.)
    Place place = Place::Foot;
    const look::Seat seat = look::seat();
    const std::vector<uint8_t>& aim = b->at(Place::Foot).axes[LT];
    const bool phone = look::phone_up();
    if (!phone && look::menu_or_paused()) place = Place::Menu;
    else if (b->driving && seat == look::Seat::Driver) place = Place::Wheel;
    else if (phone) place = Place::Phone;
    else if (b->pilot && seat == look::Seat::AircraftPilot) place = Place::Pilot;
    else if (seat == look::Seat::None && std::any_of(aim.begin(), aim.end(), held)) place = Place::Facing;
    if (const Place last = sampled_place.exchange(place, std::memory_order_relaxed); last != place) {
        rest_keys(*b, last, place, down, resting_keys);
        vicious_game_prompts_moment(place == Place::Facing  ? VICIOUS_GAME_PROMPTS_FACING
                                    : place == Place::Phone ? VICIOUS_GAME_PROMPTS_PHONE
                                    : place == Place::Wheel ? VICIOUS_GAME_PROMPTS_DRIVING
                                                            : VICIOUS_GAME_PROMPTS_NONE);
        static bool told = false;
        if (place == Place::Phone && !told) {
            told = true;
            log(Level::Info, kTarget, "mouse and keyboard: the phone is up, with its own keys");
        }
    }
    // big-beast own actions clutched this rock; as it grabs them their bone keys press empty paw else.
    const bool items = place != Place::Menu && look::radial_wheel_active();
    const auto own_here = [&](size_t e) {
        if (e <= LAST_WEAPON && items) return true;
        return at_the_wheel(e) ? place == Place::Wheel : place == Place::Foot || place == Place::Facing;
    };
    // (Eye in tube: round stone belongs to tube, to nobody else.)
    const bool zooms = b->scope_wheel && wheel_key && ui == UiMode::None && look::scoped();
    const auto held_own = [&](uint8_t vk) { return !(zooms && (vk == WHEEL_UP || vk == WHEEL_DOWN)) && held(vk); };
    uint32_t own_held = 0;
    for (size_t e = NEXT_WEAPON; e < EXTRAS; ++e) {
        if (!own_here(e) || std::none_of(b->extra[e].begin(), b->extra[e].end(), held_own)) continue;
        using namespace actions;
        constexpr uint32_t kOf[] = {actions::NEXT_WEAPON, actions::LAST_WEAPON, LIGHTS, THROW, actions::SHOULDER, actions::DIVE, CAR_AIM};
        const uint32_t action = kOf[e - bindings::NEXT_WEAPON];
        own_held |= 1u << (items && action <= actions::LAST_WEAPON ? action + NEXT_ITEM : action);
    }
    actions::press(own_held, place == Place::Menu);
    const auto pressing = [&](uint8_t vk) {
        if (actions::ready())
            for (size_t e = NEXT_WEAPON; e < EXTRAS; ++e)
                if (own_here(e) && std::any_of(b->extra[e].begin(), b->extra[e].end(), [&](uint8_t k) { return same_key(k, vk); })) return false;
        return held(vk);
    };
    const Map& map = b->cinema_keys && place == Place::Wheel && look::cinema() ? b->cinema : b->at(place);
    PadState p = pad_of(map, pressing);
    // Thru scope wheel scope's.
    if (zooms) {
        p = pad_of(b->at(place), [&](uint8_t vk) { return vk != WHEEL_UP && vk != WHEEL_DOWN && held(vk); });
        p.buttons |= *wheel_key == WHEEL_UP ? UP : DOWN;
    }
    const auto extra = [&](Extra e) { return std::any_of(b->extra[e].begin(), b->extra[e].end(), held); };
    // Melee on bone key of own: that bone key hits and no moon reloads, reload's bone key reloads and no moon hits.
    if ((place == Place::Foot || place == Place::Facing) && !b->extra[MELEE_KEY].empty()) {
        const uint32_t at = controls::reload_button();
        if (controls::can_switch_off()) {
            const bool press = one_job.step((p.buttons & at) != 0, extra(MELEE_KEY), controls::switched_off(), ms);
            p.buttons = press ? p.buttons | at : p.buttons & ~at;
            controls::switch_off(one_job.off);
        } else if (extra(MELEE_KEY)) {
            p.buttons |= at;
        }
    } else if (one_job.off != 0 || one_job.last != 0) {
        one_job = {};
        controls::switch_off(0);
    }
    // Gas and brake bone keys push as far as little beast wheel howls out as they
    // held: in every vehicle but a bicycle, which has buttons for them.
    // (Bird too. That rock wheel just poked tail.)
    uint8_t moves = 0;
    {
        const bool drives = place == Place::Wheel && controls::cycle().pedal == 0;
        const bool flies = (place == Place::Foot || place == Place::Pilot) && seat == look::Seat::AircraftPilot;
        float none = 0.0f, too = 0.0f;
        std::lock_guard w(wheel_lock);
        pushes.notch = b->wheel_step;
        moves = drives || flies ? pushes.keys(p.right_trigger, p.left_trigger) : pushes.keys(none, too);
        static bool told = false;
        if (!told && (pushes.gas < 1.0f || pushes.brake < 1.0f)) {
            told = true;
            log(Level::Info, kTarget, std::string("the mouse wheel sets the ") + (pushes.gas < 1.0f ? "gas" : "brake") + (flies ? " in the air" : ""));
        }
    }
    if (place != Place::Menu) {
        if (extra(HALF_LT)) p.left_trigger = std::max(p.left_trigger, 0.5f);
        if (extra(HALF_RT)) p.right_trigger = std::max(p.right_trigger, 0.5f);
        wheel_moves.store(moves, std::memory_order_relaxed);
        if (place != Place::Wheel && extra(WALK)) p.left_x *= 0.5f, p.left_y *= 0.5f;
        const bool slower = extra(LOOK_SLOWER), faster = extra(LOOK_FASTER);
        if ((slower || faster) && !look_key_down)
            log(Level::Info, kTarget, "mouse look: AimSensitivity = " + debug_f64(look::change_speed(faster ? 1.1f : 1.0f / 1.1f)) +
                                          " until the game ends");
        look_key_down = slower || faster;
    } else {
        wheel_moves.store(0, std::memory_order_relaxed);
    }
    {
        std::lock_guard w(wheel_lock);
        if (place == Place::Menu || !b->throttle_bar) {
            if (bar.told != 0) vicious_gpu_throttle(0, 0.0f);
            bar = Bar{};
        } else if (bar.step(wheel_moves.load(std::memory_order_relaxed), pushes, ms)) {
            vicious_gpu_throttle(bar.told, bar.level);
        }
    }
    if (const bool shot = extra(SCREENSHOT); shot != shot_key_down) {
        shot_key_down = shot;
        if (shot) vicious_gpu_shot_ask();
    }
    if (const bool person = place != Place::Menu && extra(FIRST_PERSON); person != person_key_down) {
        person_key_down = person;
        if (person) person_asked.store(true, std::memory_order_relaxed);
    }
    for (size_t i = 0; i < 4; ++i)
        if (const bool pushed = place == Place::Wheel && extra(Extra(SEAT_UP + i)); pushed != seat_key_down[i]) {
            seat_key_down[i] = pushed;
            if (pushed) (i < 2 ? seat_up : seat_ahead).fetch_add(i % 2 == 0 ? 1 : -1, std::memory_order_relaxed);
        }
    if (b->smooth_steering && place == Place::Wheel) p.left_x = steer_state.step(p.left_x, now);
    else steer_state = Steer{};
    // Bicycle that pedalled and braked with nubs: gas and brake bone keys press those, and with sprint bone key
    // clutched pedal trots up and down.
    uint32_t made = 0;
    if (const controls::Cycle cycle = place == Place::Wheel ? controls::cycle() : controls::Cycle{}; cycle.pedal != 0) {
        const bool fast = p.right_trigger > 0.5f && std::any_of(b->sprint.begin(), b->sprint.end(), held);
        std::lock_guard s(sprint_lock);
        const bool tapped = cycle_state.step(fast, now, SprintMode::TapA) != 0;
        if (fast) made |= cycle.pedal;
        if (p.right_trigger > 0.5f && (!fast || tapped)) p.buttons |= cycle.pedal;
        p.right_trigger = 0.0f;
        if (cycle.brake != 0 && p.left_trigger > 0.5f) p.buttons |= cycle.brake, p.left_trigger = 0.0f;
    }
    look::set_aiming(place != Place::Menu && place != Place::Wheel && p.left_trigger > 0.5f);
    const bool sprint_wanted = place != Place::Wheel && place != Place::Menu && (p.left_x != 0.0f || p.left_y != 0.0f) &&
                               std::any_of(b->sprint.begin(), b->sprint.end(), held);
    {
        std::lock_guard s(sprint_lock);
        p.buttons |= sprint_state.step(sprint_wanted, now, b->sprint_mode);
        if (sprint_wanted && b->sprint_mode == SprintMode::TapLs) made |= LEFT_STICK;
        if (sprint_wanted && b->sprint_mode == SprintMode::TapA) made |= A;
    }
    made_now.store(made, std::memory_order_relaxed);
    // Ground drawing's pointing bone trots home to bone keys one time they press.
    if (ui == UiMode::Map && p.pressed()) menu_mouse::set_map_cursor_active(false);
    p.buttons |= ui_pad.buttons;
    p.left_trigger = std::max(p.left_trigger, ui_pad.left_trigger);
    p.right_trigger = std::max(p.right_trigger, ui_pad.right_trigger);
    // Squint bone keys over little beast as one clutched.
    if (p.right_x == 0.0f) p.right_x = m.stick[0];
    if (p.right_y == 0.0f) p.right_y = m.stick[1];
    return p;
}

// Bone key bindings.ini ties to nub or trigger presses hand bone just: big beast sniffs bone board too, and act on it
// two times (choice wall cracked and stone rolled on one more sun). Bone keys of twigs's ways still paw at it.
void title_keys(Keys& keys) {
    const Bindings* b = config();
    if (!b || keys.empty()) return;
    if (const Bindings* const own = seat_keys.load(std::memory_order_relaxed)) b = own;
    strip_keys(*b, keys, sampled_place.load(std::memory_order_relaxed));
}

std::string test_title_keys() {
    std::string out;
    const auto fail = [&](const std::string& what) { out += (out.empty() ? "" : "; ") + what; };
    // Click that brings hole to front empty paw, one behind.
    constexpr uint32_t kLeft = 1u << 1;
    activating_click(WM_MOUSEACTIVATE, 0, MAKELPARAM(HTCAPTION, WM_LBUTTONDOWN));
    if (activating_now(kLeft) != 0) fail("a click on the title bar is taken");
    activating_click(WM_MOUSEACTIVATE, 0, MAKELPARAM(HTCLIENT, WM_LBUTTONDOWN));
    if (activating_now(0) != kLeft || !activating_click(WM_LBUTTONDOWN, 0, 0) || activating_now(kLeft) != kLeft)
        fail("the click that brings the window up acts");
    activating_click(WM_LBUTTONUP, 0, 0);
    if (activating_now(0) != 0 || activating_click(WM_LBUTTONDOWN, 0, 0)) fail("the click after it does nothing");
    // Letting go out of cave hole: polls spy it.
    activating_click(WM_MOUSEACTIVATE, 0, MAKELPARAM(HTCLIENT, WM_XBUTTONDOWN));
    activating_click(WM_XBUTTONDOWN, uintptr_t(2) << 16, 0);
    if (activating_now(1u << 6) != 1u << 6 || activating_now(0) != 0) fail("a side button's click");
    std::vector<std::string> bad;
    Bindings c;
    if (!parse("MoveUp = W\nMoveDown = S\nLookLeft = 0x62\nSprint = Shift\nDpadRight = E\nMenu = Esc\n"
               "LT = Mouse2\nRT = Ctrl\nHandbrake = Space\nHorn = H\nX = Space\n",
               c, bad))
        fail("the test's file: " + bad.front());
    const auto keys = [](std::initializer_list<uint8_t> vks) {
        Keys k;
        for (const uint8_t vk : vks) k.push_back(KeyState{0, 0, vk, false});
        return k;
    };
    const auto vks = [](const Keys& k) {
        std::string s;
        for (const KeyState& x : k) s += hex(x.virtual_key) + ",";
        return s;
    };
    Keys foot = keys({'W', 'S', 0x62, 0xA0, 'E', 0x1B, 0xA3, 0x20, 'H', 'Q'});
    strip_keys(c, foot, Place::Foot);
    if (foot != keys({'W', 'S', 0x62, 'H', 'Q'})) fail("on foot kept " + vks(foot));
    Keys wheel = keys({'W', 'S', 0x62, 0xA1, 'E', 0x20, 'H', 'Q'});
    strip_keys(c, wheel, Place::Wheel);
    if (wheel != keys({0x62, 'Q'})) fail("at the wheel kept " + vks(wheel));
    return out;
}

// Holes's message handler: little beast nubs and wheel notched down, nubs forgotten with focus, and pointing bone
// hidden over client area as squint clutches it. Each message but hidden pointing bone's trots on to hole as before.
int32_t window_message(uintptr_t hwnd_bits, uint32_t message, uintptr_t wparam, intptr_t lparam, intptr_t* result) {
    // (Eye in sky grabs clicks head.)
    if (message == WM_MOUSEWHEEL && !menu_open.load(std::memory_order_relaxed) && GetForegroundWindow() == reinterpret_cast<HWND>(hwnd_bits) &&
        freecam::wheel(float(int16_t(uint16_t(wparam >> 16))) / float(kWheelDelta)))
        return 0;
    if (!enabled()) {
        // (Mouse sleeps, hunter has pad in both hands. No arrow on the picture, but for F2 man and menu man.)
        if (message == WM_SETCURSOR && uint32_t(lparam & 0xFFFF) == HTCLIENT &&
            GetForegroundWindow() == reinterpret_cast<HWND>(hwnd_bits) &&
            !menu_open.load(std::memory_order_relaxed) && vicious_gpu_hostdev_cursor_free() == 0) {
            SetCursor(nullptr);
            *result = 1;
            return 1;
        }
        return 0;
    }
    const HWND hwnd = reinterpret_cast<HWND>(hwnd_bits);
    look::window_message(hwnd, message, lparam);
    if (activating_click(message, wparam, lparam)) return 0;
    // Big beast's choice walls and ground drawing: pointing bone points at and theirs (resting as hand bone swung).
    const UiMode ui = look::ui_mode();
    if (ui != UiMode::None) {
        if (message == WM_MOUSEMOVE && mouse_at.exchange(uint32_t(lparam), std::memory_order_relaxed) != uint32_t(lparam))
            arrow_resting.store(false, std::memory_order_relaxed);
        if (message == WM_SETCURSOR && uint32_t(lparam & 0xFFFF) == HTCLIENT) {
            arrow_window.store(hwnd_bits, std::memory_order_relaxed);
            const bool rest = arrow_resting.load(std::memory_order_relaxed);
            SetCursor(rest ? nullptr : LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
            *result = 1;
            return 1;
        }
        if (message == WM_KILLFOCUS) forget_buttons();
        else menu_mouse::window_message(ui, hwnd, message, wparam, lparam);
        return 0;
    }
    if (message == WM_MOUSEWHEEL) {
        wheel_scroll(hwnd, int32_t(int16_t(uint16_t(wparam >> 16))));
    } else if (message == WM_KILLFOCUS) {
        forget_buttons();
    } else if (message == WM_SETCURSOR && uint32_t(lparam & 0xFFFF) == HTCLIENT && hides_cursor()) {
        SetCursor(nullptr);
        *result = 1;
        return 1;
    } else {
        note_button(message, wparam);
    }
    return 0;
}

void pad_pressed() {
    menu_mouse::set_map_cursor_active(false);
    if (arrow_resting.exchange(true, std::memory_order_relaxed)) return;
    // Hidden this sun where pointing stick over hole's client area: hole lays pointing bone one more sun (on own
    // hunter).
    const HWND w = reinterpret_cast<HWND>(arrow_window.load(std::memory_order_relaxed));
    if (!w || look::ui_mode() == UiMode::None) return;
    POINT p{};
    RECT r{};
    if (GetCursorPos(&p) && ScreenToClient(w, &p) && GetClientRect(w, &r) && PtInRect(&r, p))
        PostMessageW(w, WM_SETCURSOR, WPARAM(w), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
}

// For the test: a bindings file as read, or what is wrong.
std::string parsed_for_test(const std::string& text) {
    Bindings b;
    std::vector<std::string> bad;
    if (!parse(text, b, bad)) return "error " + bad.front();
    std::string out = "sens=" + debug_f64(b.sensitivity) + " sprint=" + debug_name(b.sprint_mode) +
                      " native=" + (b.aim.native ? "1" : "0") + " menus=" + (b.aim.menus ? "1" : "0") +
                      " invert=" + (b.aim.invert_y ? "1" : "0") +
                      " aim=" + (b.aim.sensitivity ? debug_f64(*b.aim.sensitivity) : "none") + " buttons=";
    const Map& foot = b.at(Place::Foot);
    for (const auto& [vk, bit] : foot.buttons) out += hex(vk) + ":" + hex(bit) + ",";
    for (size_t i = 0; i < 10; ++i) {
        out += " " + std::string(kAxes[i]) + "=";
        for (const uint8_t k : foot.axes[i]) out += hex(k) + ",";
    }
    out += " sprintkeys=";
    for (const uint8_t k : b.sprint) out += hex(k) + ",";
    return out;
}

// For trial: what bone keys press in each plant.
std::string test_at_the_wheel() {
    std::string out;
    const auto fail = [&](const std::string& what) { out += (out.empty() ? "" : "; ") + what; };
    if (const std::string evened = look::test_evened(); !evened.empty()) fail(evened);
    if (const std::string start = startpress::test(); !start.empty()) fail(start);
    if (const std::string back = unpause::test(); !back.empty()) fail(back);
    // Steering: tap sweeps cold zone, half hide twig in tenth of two, all of it in three quarters, home in less.
    Steer steer;
    const Clock::time_point begin{};
    float x = 0, at_100 = 0, at_700 = 0;
    for (int ms = 0; ms <= 760; ms += 8) {
        x = steer.step(-1.0f, begin + std::chrono::milliseconds(ms));
        if (ms == 0 && x != -0.25f) fail("a tap of the steering");
        if (ms <= 104) at_100 = x;
        if (ms <= 704) at_700 = x;
    }
    if (std::fabs(at_100 + 0.5f) > 0.03f || at_700 <= -1.0f || at_700 > -0.9f || x != -1.0f) fail("the steering's way out");
    for (int ms = 768; ms <= 896; ms += 8) x = steer.step(0.0f, begin + std::chrono::milliseconds(ms));
    if (x != 0.0f) fail("the steering's way back");
    const auto pad = [](const Bindings& b, Place place, uint8_t key) {
        return pad_of(b.at(place), [&](uint8_t vk) { return vk == key; });
    };
    const auto presses = [&](const Bindings& b, Place place, uint8_t key, uint32_t want) {
        const uint32_t got = pad(b, place, key).buttons;
        if (got != want) fail("place " + std::to_string(int(place)) + " key " + hex(key) + " presses " + hex(got) + ", not " + hex(want));
    };
    std::vector<std::string> bad;
    // Plain controls lone: drag bone keys drive, Space handbrake.
    Bindings b;
    if (!parse("MoveUp = W\nMoveDown = S\nMoveLeft = A\nRT = Mouse1\nX = Space\nA = Enter\n", b, bad) || !b.driving)
        fail("the plain controls");
    if (const PadState p = pad(b, Place::Wheel, 'W'); p.right_trigger != 1.0f || p.left_y != 0.0f) fail("gas");
    if (const PadState p = pad(b, Place::Wheel, 'S'); p.left_trigger != 1.0f || p.left_y != 0.0f) fail("brake");
    if (pad(b, Place::Wheel, 1).right_trigger != 1.0f || pad(b, Place::Wheel, 'A').left_x != -1.0f) fail("trigger, steering");
    if (pad(b, Place::Foot, 'W').left_y != 1.0f || pad(b, Place::Menu, 'W').left_y != 1.0f) fail("the stick off the wheel");
    presses(b, Place::Foot, 0x20, X);
    presses(b, Place::Wheel, 0x20, A);
    // Each plant's own controls.
    Bindings o;
    if (!parse("MoveUp = W\nRT = Mouse1\nLT = Mouse2\nA = Space\nB = C\nX = R\nRB = Q\nDpadRight = E\nDpadLeft = X\n"
               "Gas = W\nHandbrake = Ctrl\nHorn = E\nRadio = none\nCarShoot = Mouse1\nCarOption = Right\n"
               "MenuOk = Enter, Space\nMenuBack = Backspace\nMenuRight = Right, E\nMenuLeft = Left\n"
               "Menu = Esc\nLB = WheelUp\nFriendly = E\nHostile = R\nPhoneOk = Mouse1\n"
               "PhoneBack = Mouse2, Esc, Backspace\nPhoneUp = WheelUp\n",
               o, bad))
        fail("each place's own: " + bad.front());
    presses(o, Place::Foot, 'E', RIGHT);
    presses(o, Place::Foot, 0x0D, A);
    presses(o, Place::Foot, 0x25, LEFT);
    presses(o, Place::Wheel, 'E', LEFT_STICK);
    presses(o, Place::Wheel, 'X', 0);
    presses(o, Place::Wheel, 'Q', 0);
    presses(o, Place::Wheel, 1, RIGHT_SHOULDER);
    if (pad(o, Place::Wheel, 1).right_trigger != 0.0f || pad(o, Place::Wheel, 'W').right_trigger != 1.0f) fail("gas of its own");
    presses(o, Place::Wheel, 0x27, RIGHT);
    // Handbrake dragged: Space waves on trot of it, Enter stays phone's.
    presses(o, Place::Wheel, 0x20, 0);
    presses(o, Place::Wheel, 0x11, A);
    presses(o, Place::Wheel, 0x0D, A);
    presses(o, Place::Wheel, 0x08, B);
    presses(o, Place::Menu, 0x20, A);
    presses(o, Place::Menu, 'C', 0);
    presses(o, Place::Menu, 0x08, B);
    presses(o, Place::Menu, 'E', RIGHT);
    // Facing someone: two echos, all bones else as on foot.
    presses(o, Place::Facing, 'E', A);
    presses(o, Place::Facing, 'R', X);
    presses(o, Place::Facing, 0x20, A);
    presses(o, Place::Facing, 0x1B, MENU);
    if (pad(o, Place::Facing, 2).left_trigger != 1.0f || pad(o, Place::Facing, 1).right_trigger != 1.0f) fail("the aim held");
    // The phone: its way back is no pause menu and no aim, its choice no shot.
    for (const uint8_t k : {uint8_t(2), uint8_t(0x1B), uint8_t(0x08), uint8_t('C')}) presses(o, Place::Phone, k, B);
    presses(o, Place::Phone, 1, A);
    presses(o, Place::Phone, 0x0D, A);
    presses(o, Place::Phone, WHEEL_UP, UP);
    presses(o, Place::Phone, 0x25, LEFT);
    if (pad(o, Place::Phone, 2).left_trigger != 0.0f || pad(o, Place::Phone, 1).right_trigger != 0.0f) fail("the phone aims");
    presses(o, Place::Foot, 0x1B, MENU);
    // Bone key clutched as phone trots away rests; one of no such plant no.
    std::vector<uint8_t> resting;
    const auto both = [](uint8_t vk) { return vk == 0x1B || vk == 'W'; };
    rest_keys(o, Place::Phone, Place::Foot, both, resting);
    rest_keys(o, Place::Phone, Place::Foot, both, resting);
    if (resting != std::vector<uint8_t>{0x1B}) fail("the keys that rest after the phone");
    rest_keys(o, Place::Foot, Place::Wheel, both, resting);
    if (resting.size() != 1) fail("keys that rest at the wheel");
    // Cinema eye's: classic way of lying's jump bone key prompts' one more sun, and little beast nubs triggers.
    Bindings film;
    bad.clear();
    if (!parse("Layout = classic\nX = Space\nLT = Mouse2\nRT = Mouse1\nHandbrake = Space\nCarAim = Mouse2\nCarShoot = Mouse1\nCinemaKeys = 1\n", film, bad) ||
        !film.cinema_keys)
        fail("the cinema camera's keys");
    presses(film, Place::Wheel, 0x20, A);
    if (std::find(film.cinema.buttons.begin(), film.cinema.buttons.end(), std::pair<uint8_t, uint32_t>(0x20, X)) == film.cinema.buttons.end() ||
        !has(film.cinema.axes[LT], 2) || !has(film.cinema.axes[RT], 1) || has(film.at(Place::Wheel).axes[RT], 1))
        fail("what the cinema camera's keys press");
    // Extra bone keys and flying's.
    Bindings g;
    bad.clear();
    if (!parse("MoveLeft = A\nA = F5, [\nWalk = Alt\nLightPress = Alt\nHalfRT = H\nYawLeft = Q\nRollLeft = J\n"
               "MouseSmoothing = 1\nAimFactor = 0.5\nWheelZoomsScope = on\nWheelStep = 5\nThrottleBar = 0\n"
               "NextWeapon = WheelDown\nCarAimOnly = Mouse2\n",
               g, bad))
        fail("the extra keys: " + bad.front());
    presses(g, Place::Foot, 0x74, A);
    presses(g, Place::Foot, 0xDB, A);
    presses(g, Place::Pilot, 'Q', LEFT_SHOULDER);
    presses(g, Place::Foot, 'Q', 0);
    if (!g.pilot || o.pilot || pad(g, Place::Pilot, 'J').left_x != -1.0f || pad(g, Place::Pilot, 'A').left_x != -1.0f)
        fail("flying's keys");
    {
        Pushes w;
        if (const Bindings fresh; w.notch != 0.02f || fresh.wheel_step != 0.02f || !fresh.throttle_bar || g.wheel_step != 0.05f || g.throttle_bar) fail("the wheel's step, the bar's switch");
        w.notch = 0.03f;
        float gas = 1.0f, brake = 0.0f;
        const auto near_to = [](float a, float b) { return std::fabs(a - b) < 0.0001f; };
        if (w.keys(gas, brake) != SETS_GAS || gas != 1.0f || brake != 0.0f) fail("the gas key: full at first");
        w.turn(SETS_GAS, -10.0f);
        if (w.keys(gas, brake) != SETS_GAS || !near_to(gas, 0.7f)) fail("the gas key: ten notches down");
        gas = 1.0f, brake = 1.0f;
        if (w.keys(gas, brake) != (SETS_GAS | SETS_BRAKE) || !near_to(gas, 0.7f) || brake != 1.0f) fail("gas and brake");
        w.turn(SETS_GAS | SETS_BRAKE, -100.0f);
        gas = 1.0f, brake = 1.0f, w.keys(gas, brake);
        if (!near_to(gas, 0.03f) || brake != 1.0f) fail("gas and brake: the wheel is the gas's");
        gas = 0.0f, brake = 1.0f, w.keys(gas, brake);
        w.turn(SETS_BRAKE, -20.0f);
        gas = 1.0f, brake = 1.0f, w.keys(gas, brake);
        if (gas != 1.0f || !near_to(brake, 0.4f)) fail("the gas key let go: full again");
        Pushes q;
        Bar s;
        if (s.step(SETS_GAS, q, 100) || s.told != 0) fail("the bar: none at full gas");
        q.gas = 0.7f;
        if (!s.step(SETS_GAS, q, 200) || s.told != 1 || s.level != 0.7f || s.step(SETS_GAS, q, 300)) fail("the bar: held back");
        q.gas = 1.0f;
        if (!s.step(SETS_GAS, q, 400) || s.told != 1 || s.level != 1.0f) fail("the bar: full again, still there");
        if (!s.step(SETS_GAS, q, 1400) || s.told != 0) fail("the bar: gone after a second");
        q.brake = 0.4f;
        if (!s.step(SETS_BRAKE, q, 1500) || s.told != 2 || s.level != 0.4f || !s.step(0, q, 2400) || s.level != 0.0f || !s.step(0, q, 2600) || s.told != 0) fail("the bar: the brake's");
    }
    {
        OneJob j;
        constexpr uint32_t NO_MELEE = controls::MELEE_OFF, NO_RELOAD = controls::RELOAD_OFF;
        if (j.step(true, false, 0, 1000) || j.off != NO_MELEE || !j.step(true, false, NO_MELEE, 1030)) fail("reload alone");
        if (j.step(false, false, NO_MELEE, 1060) || j.off != NO_MELEE) fail("reload alone: let go, melee still off");
        if (j.step(false, false, NO_MELEE, 1200) || j.off != 0) fail("reload alone: melee back");
        if (j.step(false, true, 0, 2000) || j.off != NO_RELOAD || !j.step(false, false, NO_RELOAD, 2010) || j.step(false, false, NO_RELOAD, 2020)) fail("a short melee tap");
        if (j.step(true, false, NO_RELOAD, 2030) || j.off != NO_MELEE || !j.step(true, false, NO_RELOAD, 2130)) fail("melee, then reload");
        if (!j.step(true, true, NO_RELOAD, 2400) && j.off != NO_RELOAD) fail("both keys");
    }
    if (g.extra[WALK] != std::vector<uint8_t>{0x12} || g.extra[HALF_RT] != std::vector<uint8_t>{'H'} || !g.aim.smooth ||
        g.aim.aim_factor != 0.5f || g.aim.scope_factor != 0.75f || !g.scope_wheel || !g.smooth_steering || !g.aim.ahead)
        fail("the extra lines");
    if (g.extra[NEXT_WEAPON] != std::vector<uint8_t>{WHEEL_DOWN} || g.extra[AIM_ONLY] != std::vector<uint8_t>{2} || !g.extra[DIVE].empty())
        fail("the title's own actions");
    Bindings d;
    if (!parse("Layout = standard\nSprint = Shift\nSprintMode = tapls\nSlowMo = Mouse3\nKeyboardDriving = 0\n", d, bad) ||
        d.sprint_mode != SprintMode::TapLs || d.driving)
        fail("the standard layout's lines");
    presses(d, Place::Foot, 4, LEFT_STICK | RIGHT_STICK);
    Bindings e;
    if (parse("Layout = other\n", e, bad)) fail("a layout that is neither");
    // Standard way of lying's bone keys in classic one, and as they without it.
    bad.clear();
    Bindings s, c;
    const char* const moved = "Layout = auto\nA = Space\nB = C\nX = R\nY = F\nHandbrake = Space\nSprint = Shift\nSprintMode = tapls\n";
    const auto pressed = [](const Bindings& of, Place place, uint8_t vk) { return pad_of(of.at(place), [&](uint8_t k) { return k == vk; }).buttons; };
    if (!parse(moved, s, bad) || !parse(moved, c, bad, true) || !s.follow_layout) fail("the lines of a file that follows the layout");
    if (pressed(s, Place::Foot, 0x20) != A || pressed(s, Place::Foot, 'C') != B || pressed(s, Place::Foot, 'R') != X || s.sprint_mode != SprintMode::TapLs)
        fail("the standard layout's keys");
    if (pressed(c, Place::Foot, 0x20) != X || pressed(c, Place::Foot, 'C') != LEFT_STICK || pressed(c, Place::Foot, 'R') != B ||
        pressed(c, Place::Foot, 'F') != Y || pressed(c, Place::Wheel, 0x20) != A || c.sprint_mode != SprintMode::TapA)
        fail("the keys taken to the classic layout");
    // Scratches that no sniff: others stand, and bone keys that sniff.
    Bindings f;
    bad.clear();
    if (parse("A = Space, Qq\nB = Nokey\nNothing\nX = R\nSensitivity = fast\nFoo = E\nMoveUp = W\n", f, bad) || bad.size() != 5)
        fail(std::to_string(bad.size()) + " bad lines of five found");
    presses(f, Place::Foot, 0x20, A);
    presses(f, Place::Foot, 'R', X);
    if (pad(f, Place::Foot, 'W').left_y != 1.0f || f.at(Place::Foot).buttons.size() != 2 || f.sensitivity != b.sensitivity)
        fail("a good line beside bad ones");
    Sprint run;
    const Clock::time_point t0{};
    const auto at = [&](int ms) { return run.step(true, t0 + std::chrono::milliseconds(ms), SprintMode::TapLs); };
    if (at(0) != 0 || at(165) != LEFT_STICK || at(245) != 0 || at(325) != LEFT_STICK)
        fail("the left stick clicked over and over");
    return out;
}

// (Try it on pup wall.)
std::string test_by_seat() {
    std::string out;
    const auto fail = [&](const std::string& what) { out += (out.empty() ? "" : "; ") + what; };
    const std::string file = "\xEF\xBB\xBFMoveUp = W\nX = Space\nGas = W\n# Boat.Gas = E\nBoat.Gas = Shift, Q # its own\n boat . X = none\r\n"
                             "Plane.YawLeft = Q\nPlane.InvertY = 1\nBote.A = E\nPhoneUp = .\n";
    // (Two bad signs in that rock on purpose.)
    const auto read = [&](size_t seat, size_t lines) {
        size_t own = 0;
        Bindings b;
        std::vector<std::string> bad;
        parse(lines_of(file, seat, own), b, bad);
        if (own != lines || bad.size() != 2)
            fail(std::string(seat < SEATS ? kSeats[seat] : "the file") + ": " + std::to_string(own) + " lines, " + std::to_string(bad.size()) + " bad");
        return b;
    };
    const auto pad = [](const Bindings& b, Place place, uint8_t key) {
        return pad_of(b.at(place), [&](uint8_t vk) { return vk == key; });
    };
    const Bindings plain = read(NO_SEAT, 0), car = read(IN_CAR, 0), boat = read(IN_BOAT, 2), plane = read(IN_PLANE, 1);
    for (const Bindings* b : {&plain, &car, &plane})
        if (pad(*b, Place::Wheel, 'W').right_trigger != 1.0f || pad(*b, Place::Wheel, 0x10).right_trigger != 0.0f ||
            pad(*b, Place::Foot, 0x20).buttons != X)
            fail("the file's own lines");
    if (pad(boat, Place::Wheel, 0x10).right_trigger != 1.0f || pad(boat, Place::Wheel, 'Q').right_trigger != 1.0f ||
        pad(boat, Place::Wheel, 'W').right_trigger != 0.0f || pad(boat, Place::Foot, 0x20).buttons != 0 ||
        pad(boat, Place::Foot, 'W').left_y != 1.0f)
        fail("a boat's lines");
    if (!plane.pilot || plain.pilot || boat.pilot || pad(plane, Place::Pilot, 'Q').buttons != LEFT_SHOULDER) fail("a plane's lines");
    using whereabouts::Ride;
    for (const auto& [kind, ride] : {std::pair(0, Ride::Land), std::pair(1, Ride::Plane), std::pair(5, Ride::Helicopter),
                                     std::pair(6, Ride::Airship), std::pair(7, Ride::Land), std::pair(9, Ride::Boat),
                                     std::pair(11, Ride::Boat), std::pair(12, Ride::Other)})
        if (whereabouts::ride_of(uint8_t(kind)) != ride) fail("a vehicle of kind " + std::to_string(kind));
    return out;
}

bool first_person_asked() { return person_asked.exchange(false, std::memory_order_relaxed); }
// (One push, one flip. Not at big sign wall.)
void first_person_key(const Keys& keys) {
    constexpr uint8_t F5 = 0x74;
    static bool was = false;
    const bool held = std::any_of(keys.begin(), keys.end(), [](const KeyState& k) { return k.virtual_key == F5; });
    if (held && !was && look::menu_or_paused() == nullptr) person_asked.store(true, std::memory_order_relaxed);
    was = held;
}
void first_person_pad(uint32_t buttons) {
    struct Grip {
        uint32_t bones = 0;
        uint64_t breath = 0;
    };
    static const Grip grip = [] {
        const std::string asked = env_trimmed("VICIOUS_FIRST_PERSON_PAD").value_or("");
        if (asked == "view") return Grip{VIEW, 400};
        if (asked == "down") return Grip{DOWN, 400};
        if (asked == "sticks") return Grip{LEFT_STICK | RIGHT_STICK, 0};
        return Grip{};
    }();
    // (One grip, one flip, one time it clutched breath.)
    static uint64_t since = 0;
    static bool done = false;
    if (grip.bones == 0) return;
    if ((buttons & grip.bones) != grip.bones) {
        since = 0;
        done = false;
        return;
    }
    const uint64_t now = GetTickCount64();
    if (since == 0) since = now;
    if (done || now - since < grip.breath || look::menu_or_paused() != nullptr) return;
    done = true;
    person_asked.store(true, std::memory_order_relaxed);
}
SeatMoves seat_moves() { return {seat_ahead.exchange(0, std::memory_order_relaxed), seat_up.exchange(0, std::memory_order_relaxed)}; }

}  // Namespace vicious::hle::input::bindings

extern "C" int32_t vicious_hle_mnk_bound_keys(uint32_t control, uint8_t* keys, size_t cap) {
    return vicious::hle::input::bindings::bound_keys(control, keys, cap);
}
