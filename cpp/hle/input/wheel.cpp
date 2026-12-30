// A racing wheel with its pedals, as the pad the title knows: the title never
// asks for the wheels' own kind. Turning is the left stick, the pedals are the
// triggers; the wheel pushes back by what the vehicle does (carfeel.cpp).
//
// VICIOUS_WHEEL=1, or words: `gas=<axis>`, `brake=<axis>`, `turn=<axis>` where
// the wheel has them elsewhere (0 is the first axis), `swap` for pedals the
// other way round, `part=<0.1 to 1>` how much of the wheel's way is a full turn
// (0.5), `force=<0 to 1>` how strong it pushes (0.6), `flip` for a wheel that
// pushes the wrong way.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string>

#include "hle/common.h"
#include "hle/input/input.h"

namespace vicious::hle::input::wheel {
namespace {

constexpr const char* kTarget = "vicious_hle::modules::gameinput::wheel";

constexpr uint32_t INIT_HAPTIC = 0x1000;
constexpr int TYPE_WHEEL = 2;
constexpr uint32_t CONSTANT = 1u << 0, SINE = 1u << 1, SPRING = 1u << 7, GAIN = 1u << 16, AUTOCENTER = 1u << 17;
constexpr uint32_t FOREVER = 0xFFFFFFFF;

// SDL's effects (SDL_haptic.h).
struct Direction {
    uint8_t type;
    int32_t dir[3];
};
struct Head {
    uint16_t type;
    Direction direction;
    uint32_t length;
    uint16_t delay, button, interval;
};
struct Constant {
    Head head;
    int16_t level;
    uint16_t attack_length, attack_level, fade_length, fade_level;
};
struct Wave {
    Head head;
    uint16_t period;
    int16_t magnitude, offset;
    uint16_t phase, attack_length, attack_level, fade_length, fade_level;
};
struct Spring {
    Head head;
    uint16_t right_most[3], left_most[3];
    int16_t right_rise[3], left_rise[3];
    uint16_t dead[3];
    int16_t middle[3];
};
union Effect {
    uint16_t type;
    uint8_t whole[128];
};
static_assert(sizeof(Direction) == 16 && offsetof(Head, direction) == 4 && offsetof(Head, length) == 20 && offsetof(Head, interval) == 28);

struct Api {
    bool(__cdecl* init)(uint32_t);
    void(__cdecl* free)(void*);
    const char*(__cdecl* error)();
    uint32_t*(__cdecl* list)(int*);
    int(__cdecl* type)(uint32_t);
    void*(__cdecl* open)(uint32_t);
    void(__cdecl* close)(void*);
    bool(__cdecl* there)(void*);
    const char*(__cdecl* name)(void*);
    int(__cdecl* axes)(void*);
    int(__cdecl* buttons)(void*);
    int(__cdecl* hats)(void*);
    int16_t(__cdecl* axis)(void*, int);
    bool(__cdecl* button)(void*, int);
    uint8_t(__cdecl* hat)(void*, int);
    void*(__cdecl* force)(void*);
    void(__cdecl* force_close)(void*);
    uint32_t(__cdecl* can)(void*);
    bool(__cdecl* gain)(void*, int);
    bool(__cdecl* autocenter)(void*, int);
    int(__cdecl* make)(void*, const Effect*);
    bool(__cdecl* change)(void*, int, const Effect*);
    bool(__cdecl* run)(void*, int, uint32_t);
    bool(__cdecl* still)(void*);
};
Api api{};


struct Asked {
    bool on = false, flip = false;
    int turn = 0, gas = 1, brake = 2;
    float part = 0.5f, force = 0.6f;
};
Asked parsed(std::string_view text) {
    Asked a;
    while (!text.empty()) {
        const size_t end = std::min(text.find(' '), text.size());
        const std::string_view word = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        const size_t is = word.find('=');
        const auto v = is == std::string_view::npos ? std::nullopt : parse_f32(word.substr(is + 1));
        const std::string_view name = word.substr(0, is);
        if (word == "1") a.on = true;
        else if (word == "swap") a.on = true, std::swap(a.gas, a.brake);
        else if (word == "flip") a.on = a.flip = true;
        else if (v && *v >= 0.0f && *v < 32.0f && (name == "turn" || name == "gas" || name == "brake"))
            a.on = true, (name == "turn" ? a.turn : name == "gas" ? a.gas : a.brake) = int(*v);
        else if (v && name == "part") a.on = true, a.part = std::clamp(*v, 0.1f, 1.0f);
        else if (v && name == "force") a.on = true, a.force = std::clamp(*v, 0.0f, 1.0f);
    }
    return a;
}
const Asked& asked() {
    static const Asked a = parsed(env_trimmed("VICIOUS_WHEEL").value_or(""));
    return a;
}

// The buttons in the order most wheels number them: the four on the rim, the
// paddles, two more, the stick presses.
constexpr uint32_t BUTTONS[] = {A, X, B, Y, RIGHT_SHOULDER, LEFT_SHOULDER, 0, 0, VIEW, MENU, RIGHT_STICK, LEFT_STICK};
constexpr uint32_t HAT[] = {UP, RIGHT, DOWN, LEFT};

bool bound() {
    static const bool in = [] {
        const HMODULE sdl = GetModuleHandleW(L"SDL3.dll");
        if (!sdl) return false;
        bool all = true;
        const auto bind = [&](auto& field, const char* name) {
            const FARPROC f = GetProcAddress(sdl, name);
            all = all && f;
            field = reinterpret_cast<std::remove_reference_t<decltype(field)>>(reinterpret_cast<void*>(f));
        };
        bind(api.init, "SDL_InitSubSystem");
        bind(api.free, "SDL_free");
        bind(api.error, "SDL_GetError");
        bind(api.list, "SDL_GetJoysticks");
        bind(api.type, "SDL_GetJoystickTypeForID");
        bind(api.open, "SDL_OpenJoystick");
        bind(api.close, "SDL_CloseJoystick");
        bind(api.there, "SDL_JoystickConnected");
        bind(api.name, "SDL_GetJoystickName");
        bind(api.axes, "SDL_GetNumJoystickAxes");
        bind(api.buttons, "SDL_GetNumJoystickButtons");
        bind(api.hats, "SDL_GetNumJoystickHats");
        bind(api.axis, "SDL_GetJoystickAxis");
        bind(api.button, "SDL_GetJoystickButton");
        bind(api.hat, "SDL_GetJoystickHat");
        bind(api.force, "SDL_OpenHapticFromJoystick");
        bind(api.force_close, "SDL_CloseHaptic");
        bind(api.can, "SDL_GetHapticFeatures");
        bind(api.gain, "SDL_SetHapticGain");
        bind(api.autocenter, "SDL_SetHapticAutocenter");
        bind(api.make, "SDL_CreateHapticEffect");
        bind(api.change, "SDL_UpdateHapticEffect");
        bind(api.run, "SDL_RunHapticEffect");
        bind(api.still, "SDL_StopHapticEffects");
        return all && api.init(INIT_HAPTIC);
    }();
    return in;
}

template <class T>
Effect effect_of(const T& of) {
    static_assert(sizeof(T) <= sizeof(Effect));
    Effect e{};
    std::memcpy(e.whole, &of, sizeof of);
    return e;
}
Head head(uint32_t type) { return {uint16_t(type), {3, {0, 0, 0}}, FOREVER, 0, 0, 0}; }  // 3: about the wheel's own axis

struct Open {
    uint32_t id = 0;
    void* stick = nullptr;
    void* force = nullptr;
    int spring = -1, push = -1, shake = -1;
    // What was sent last, in the effects' own units.
    int middle = -1, turn = INT_MIN, shook = -1;
    // Where a pedal rests, once it is known: at one end of its way.
    int rest[2] = {0, 0};
    std::string name;
    car::Feel feel;
} g_open;
int64_t g_look = 0, g_felt = 0;

void shut() {
    if (g_open.force) {
        api.still(g_open.force);
        api.force_close(g_open.force);
    }
    if (g_open.stick) api.close(g_open.stick);
    g_open = Open{};
}

void open_first() {
    int count = 0;
    uint32_t* const ids = api.list(&count);
    if (!ids) return;
    for (int i = 0; i < count && !g_open.stick; ++i) {
        if (api.type(ids[i]) != TYPE_WHEEL) continue;
        void* const stick = api.open(ids[i]);
        if (!stick) continue;
        g_open.id = ids[i];
        g_open.stick = stick;
        const char* const name = api.name(stick);
        g_open.name = name ? name : "a wheel";
        const Asked& a = asked();
        std::string pushes = "it does not push back";
        if (a.force > 0.0f) g_open.force = api.force(stick);
        if (g_open.force) {
            const uint32_t can = api.can(g_open.force);
            if (can & GAIN) api.gain(g_open.force, int(a.force * 100.0f));
            if (can & AUTOCENTER) api.autocenter(g_open.force, 0);
            const auto start = [&](const Effect& e) {
                const int id = api.make(g_open.force, &e);
                if (id >= 0) api.run(g_open.force, id, 1);
                return id;
            };
            if (can & SPRING) g_open.spring = start(effect_of(Spring{head(SPRING)}));
            if (can & CONSTANT) g_open.push = start(effect_of(Constant{head(CONSTANT)}));
            if (can & SINE) g_open.shake = start(effect_of(Wave{head(SINE), 40}));
            pushes = std::string("it pushes back:") + (g_open.spring >= 0 ? " to the middle," : "") + (g_open.push >= 0 ? " to a side," : "") +
                     (g_open.shake >= 0 ? " shakes," : "");
            pushes.pop_back();
        }
        log(Level::Info, kTarget, "wheel: " + g_open.name + ": " + std::to_string(api.axes(stick)) + " axes, " + std::to_string(api.buttons(stick)) +
                                      " buttons; turn=" + std::to_string(a.turn) + " gas=" + std::to_string(a.gas) + " brake=" + std::to_string(a.brake) + "; " + pushes);
    }
    api.free(ids);
}

// A pedal, 0 to 1. It rests at one end of its axis, which end differs by maker;
// before its first move an axis may read 0.
float pedal(int which, int axis) {
    if (axis >= api.axes(g_open.stick)) return 0.0f;
    const int v = api.axis(g_open.stick, axis);
    int& rest = g_open.rest[which];
    if (rest == 0) {
        if (std::abs(v) < 30'000) return 0.0f;
        rest = v < 0 ? -32'768 : 32'767;
    }
    const float way = std::abs(float(v - rest)) / 65'535.0f;
    return way < 0.02f ? 0.0f : std::min((way - 0.02f) / 0.94f, 1.0f);
}

void push(const car::Pushes& p) {
    const auto sent = [&](int id, int& last, int now, int step, auto&& make) {
        if (id < 0 || std::abs(now - last) < step && !(now == 0 && last != 0)) return;
        last = now;
        const Effect e = effect_of(make(now));
        api.change(g_open.force, id, &e);
    };
    const float side = asked().flip ? -1.0f : 1.0f;
    sent(g_open.spring, g_open.middle, int(std::clamp(p.middle, 0.0f, 1.0f) * 32'767.0f), 300, [](int v) {
        Spring s{head(SPRING)};
        for (int i = 0; i < 3; ++i) s.right_most[i] = s.left_most[i] = uint16_t(v * 2), s.right_rise[i] = s.left_rise[i] = int16_t(v);
        return s;
    });
    if (g_open.turn == INT_MIN) g_open.turn = 0;
    sent(g_open.push, g_open.turn, int(std::clamp(p.turn * side, -1.0f, 1.0f) * 32'767.0f), 300, [](int v) { return Constant{head(CONSTANT), int16_t(v)}; });
    sent(g_open.shake, g_open.shook, int(std::clamp(p.shake, 0.0f, 1.0f) * 32'767.0f), 600, [](int v) { return Wave{head(SINE), 40, int16_t(v)}; });
}

}  // namespace

bool wanted() { return asked().on; }

bool takes(uint32_t id) { return wanted() && bound() && api.type(id) == TYPE_WHEEL; }

// On the thread that owns SDL, after it looked at its devices.
std::optional<State> tick() {
    if (!wanted() || !bound()) return std::nullopt;
    const int64_t now = car::clock();
    if (g_open.stick && !api.there(g_open.stick)) {
        log(Level::Info, kTarget, "wheel: " + g_open.name + ": gone");
        shut();
    }
    if (!g_open.stick) {
        if (now < g_look) return std::nullopt;
        g_look = now + 1'000'000;
        open_first();
        if (!g_open.stick) return std::nullopt;
    }
    State s;
    s.gas = pedal(0, asked().gas);
    s.brake = pedal(1, asked().brake);
    if (asked().turn < api.axes(g_open.stick)) {
        const float way = std::clamp(float(api.axis(g_open.stick, asked().turn)) / 32'767.0f / asked().part, -1.0f, 1.0f);
        // Past the title's dead zone at once: a wheel has none.
        constexpr float DEAD = 0.2f;
        s.turn = std::abs(way) < 0.004f ? 0.0f : std::copysign(DEAD + (1.0f - DEAD) * std::abs(way), way);
    }
    const int buttons = std::min(api.buttons(g_open.stick), int(std::size(BUTTONS)));
    for (int i = 0; i < buttons; ++i)
        if (api.button(g_open.stick, i)) s.buttons |= BUTTONS[i];
    if (api.hats(g_open.stick) > 0) {
        const uint8_t hat = api.hat(g_open.stick, 0);
        for (int i = 0; i < 4; ++i)
            if (hat >> i & 1) s.buttons |= HAT[i];
    }
    if (g_open.force && now - g_felt >= 12'000) {
        g_felt = now;
        car::Motion m;
        // (Nobody drives, a menu, another window in front: it lets go.)
        push(g_open.feel.next(focused() && car::latest(m) ? &m : nullptr, s.gas, s.brake, now));
    }
    return s;
}

void leave() {
    if (g_open.stick) shut();
}

// For the test: the words of VICIOUS_WHEEL as they are taken.
std::string parsed_for_test(std::string_view text) {
    const Asked a = parsed(text);
    if (!a.on) return "off";
    return "turn=" + std::to_string(a.turn) + " gas=" + std::to_string(a.gas) + " brake=" + std::to_string(a.brake) + " part=" +
           std::to_string(int(std::lround(a.part * 100))) + " force=" + std::to_string(int(std::lround(a.force * 100))) + (a.flip ? " flip" : "");
}

}  // namespace vicious::hle::input::wheel
