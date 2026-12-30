// Host pads through SDL3's gamepad API: XInput's pads, and those XInput
// does not see, the DualShock 4 and the DualSense over USB and Bluetooth.
// SDL3.dll is loaded at run time from beside the executable; without it, or when SDL's gamepads do
// not start, the pads come from XInput (hub.cpp).
//
// One thread owns SDL. It starts it, then every kTick updates the pads,
// opens those that came and closes those that went, writes each slot's
// state into a snapshot, and applies the motor speeds the title asked for.
// Sdl::pad reads the snapshot and never calls SDL. Pads take the lowest
// free slot in the order SDL lists them (the order they connected); a slot
// is free again when its pad goes. A pad beyond the slots gets one when
// one is free.
//
// SDL has no packet number: the thread counts the changes of each pad's
// state it sees, and that count stands in for XInput's in the counters and
// the edge lines (Packets): it rises by more than one between two polls
// when the pad changed more than once between them.
//
// SDL's video subsystem is not started, so SDL makes no window to show;
// its joystick code makes message-only windows, which no enumeration of
// windows lists.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

#include "bridge/hle.h"
#include "hle/common.h"
#include "hle/input/input.h"
#include "hle/threadname.h"

namespace vicious::hle::input {
namespace {

constexpr std::string_view kTarget = "gameinput_sdl";

using Clock = std::chrono::steady_clock;

// The thread's period. XInput is read at each poll (8 ms); a snapshot is at
// most this much older than SDL's state when a poll reads it.
constexpr auto kTick = std::chrono::milliseconds(1);
// The period while no pad is open, and how often the list of pads is asked for
// while one is.
constexpr auto kIdleTick = std::chrono::milliseconds(16);
constexpr auto kListed = std::chrono::milliseconds(8);
// A pad SDL did not open (another program holds it) is tried again after
// kRetry, then after twice as long each time, kRetryMost at most.
constexpr auto kRetry = std::chrono::milliseconds(500);
constexpr auto kRetryMost = std::chrono::seconds(8);
// How long the hub's start waits for SDL to start before it gives up on it.
constexpr auto kStartWait = std::chrono::seconds(10);
// SDL runs a rumble for a duration; the title, as XInput, sets a speed that
// holds until the next. A speed is sent for this long and sent again after
// kRumbleResend (SDL then only moves its end), so it holds until the title
// changes it, and ends by itself should this thread stop.
constexpr uint32_t kRumbleHoldMs = 2000;
constexpr auto kRumbleResend = std::chrono::seconds(1);
// A trigger at least this far down (of 32767) counts as down in the edge
// lines: half way, as XInput's 128 of 255.
constexpr int16_t kTriggerDown = 16384;

constexpr uint32_t SDL_INIT_GAMEPAD = 0x2000;

// SDL_GamepadButton by position (south: Xbox A, PlayStation cross), and our
// bit for it. A PlayStation pad's touchpad is what the console's prompts name
// for View. Not given to the title: guide, paddles, misc.
constexpr std::pair<int, uint32_t> kButtons[15] = {
    {0, A},  // south
    {1, B},  // east
    {2, X},  // west
    {3, Y},  // north
    {4, VIEW},
    {6, MENU},  // start
    {7, LEFT_STICK},
    {8, RIGHT_STICK},
    {9, LEFT_SHOULDER},
    {10, RIGHT_SHOULDER},
    {11, UP},
    {12, DOWN},
    {13, LEFT},
    {14, RIGHT},
    {20, VIEW},  // touchpad
};
// SDL_GamepadAxis: left x and y, right x and y, left and right trigger.
constexpr size_t kAxes = 6;

// SDL's hints for a process that is not SDL's app, set before it starts
// (SDL_hints.h).
constexpr std::pair<const char*, const char*> kHints[3] = {
    // SDL would set the system timer to 1 ms for the process: the title's
    // timing would then differ with SDL3.dll there or not.
    {"SDL_TIMER_RESOLUTION", "0"},
    // SDL would turn SIGINT and SIGTERM into a quit event nobody here reads
    // (documented for POSIX; set wherever).
    {"SDL_NO_SIGNAL_HANDLERS", "1"},
    // The pads are read whatever window has focus, as XInput reads them;
    // focus is the layer's to judge (the keyboard's).
    {"SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1"},
};

using Gamepad = void*;

// The SDL functions used, with their signatures from SDL 3.4's headers.
struct Api {
    int(__cdecl* get_version)();
    void(__cdecl* set_main_ready)();
    bool(__cdecl* set_hint)(const char*, const char*);
    bool(__cdecl* init)(uint32_t);
    void(__cdecl* quit)();
    const char*(__cdecl* get_error)();
    void(__cdecl* free)(void*);
    void(__cdecl* set_joystick_events_enabled)(bool);
    void(__cdecl* set_gamepad_events_enabled)(bool);
    void(__cdecl* update_gamepads)();
    uint32_t*(__cdecl* get_gamepads)(int*);
    Gamepad(__cdecl* open_gamepad)(uint32_t);
    void(__cdecl* close_gamepad)(Gamepad);
    bool(__cdecl* gamepad_connected)(Gamepad);
    const char*(__cdecl* get_gamepad_name)(Gamepad);
    bool(__cdecl* get_gamepad_button)(Gamepad, int);
    int16_t(__cdecl* get_gamepad_axis)(Gamepad, int);
    bool(__cdecl* rumble_gamepad)(Gamepad, uint16_t, uint16_t, uint32_t);
    bool(__cdecl* rumble_gamepad_triggers)(Gamepad, uint16_t, uint16_t, uint32_t);
    bool(__cdecl* send_gamepad_effect)(Gamepad, const void*, int);
    int(__cdecl* get_gamepad_type)(Gamepad);
    bool(__cdecl* set_gamepad_led)(Gamepad, uint8_t, uint8_t, uint8_t);
    // (Cord or no cord. Old library may not know: then as if cord.)
    int(__cdecl* get_gamepad_connection_state)(Gamepad);
    // Windows' name of the pad; none where the library has no such question.
    const char*(__cdecl* get_gamepad_path)(Gamepad);

    // SDL's message for the last error on this thread.
    std::string error() const {
        const char* s = get_error();
        return s ? std::string(s) : std::string();
    }

    // The pads SDL lists now, in the order they connected; none when SDL
    // fails to say.
    std::optional<std::vector<uint32_t>> gamepads() const {
        int count = 0;
        uint32_t* list = get_gamepads(&count);
        if (!list) return std::nullopt;
        std::vector<uint32_t> ids(list, list + std::max(count, 0));
        free(list);
        return ids;
    }
};

// A C string of SDL's, or "" for none.
std::string text(const char* s) { return s ? std::string(s) : std::string(); }

// SDL3.dll from the executable's folder, and its path; why not, when it is
// not there or lacks a function.
bool load(Api& api, std::wstring& path, std::string& why) {
    path.assign(32768, L'\0');
    const DWORD n = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    if (n == 0) {
        why = "no SDL3.dll: the executable's folder is not known (" + os_error_text(GetLastError()) + ")";
        return false;
    }
    path.resize(n);
    path.resize(path.find_last_of(L"\\/") + 1);
    path += L"SDL3.dll";
    const HMODULE module = LoadLibraryW(path.c_str());
    if (!module) {
        why = "SDL3.dll not loaded from " + utf8(path) + " (" + os_error_text(GetLastError()) + ")";
        return false;
    }
    const auto bind = [&](auto& field, const char* name) {
        const FARPROC f = GetProcAddress(module, name);
        if (!f) {
            if (why.empty()) why = utf8(path) + " has no " + name;
            return;
        }
        field = reinterpret_cast<std::remove_reference_t<decltype(field)>>(reinterpret_cast<void*>(f));
    };
    why.clear();
    bind(api.get_version, "SDL_GetVersion");
    bind(api.set_main_ready, "SDL_SetMainReady");
    bind(api.set_hint, "SDL_SetHint");
    bind(api.init, "SDL_Init");
    bind(api.quit, "SDL_Quit");
    bind(api.get_error, "SDL_GetError");
    bind(api.free, "SDL_free");
    bind(api.set_joystick_events_enabled, "SDL_SetJoystickEventsEnabled");
    bind(api.set_gamepad_events_enabled, "SDL_SetGamepadEventsEnabled");
    bind(api.update_gamepads, "SDL_UpdateGamepads");
    bind(api.get_gamepads, "SDL_GetGamepads");
    bind(api.open_gamepad, "SDL_OpenGamepad");
    bind(api.close_gamepad, "SDL_CloseGamepad");
    bind(api.gamepad_connected, "SDL_GamepadConnected");
    bind(api.get_gamepad_name, "SDL_GetGamepadName");
    bind(api.get_gamepad_button, "SDL_GetGamepadButton");
    bind(api.get_gamepad_axis, "SDL_GetGamepadAxis");
    bind(api.rumble_gamepad, "SDL_RumbleGamepad");
    bind(api.rumble_gamepad_triggers, "SDL_RumbleGamepadTriggers");
    bind(api.send_gamepad_effect, "SDL_SendGamepadEffect");
    bind(api.get_gamepad_type, "SDL_GetRealGamepadType");
    bind(api.set_gamepad_led, "SDL_SetGamepadLED");
    api.get_gamepad_connection_state = reinterpret_cast<int(__cdecl*)(Gamepad)>(
        reinterpret_cast<void*>(GetProcAddress(module, "SDL_GetGamepadConnectionState")));
    api.get_gamepad_path =
        reinterpret_cast<const char*(__cdecl*)(Gamepad)>(reinterpret_cast<void*>(GetProcAddress(module, "SDL_GetGamepadPath")));
    return why.empty();
}

// The kinds of pad SDL_GetRealGamepadType gives for the PlayStation ones: the
// third's, the DualShock 4 and the DualSense.
constexpr int kTypePs3 = 4, kTypePs5 = 6;
// SDL_JOYSTICK_CONNECTION_WIRED.
constexpr int kWired = 1;

bool is_dualsense(const Api& api, Gamepad gamepad, const std::string& name) {
    return api.get_gamepad_type(gamepad) == kTypePs5 || core::lower(name).find("dualsense") != std::string::npos;
}

// The DualSense triggers setting (on unless off): the triggers resist lightly
// from half way on, and shake while the title runs the triggers' motors.
std::atomic<bool> g_triggers{true};

// VICIOUS_PAD_LIGHT: the colour of a PlayStation pad's light, RRGGBB; none:
// as the pad has it.
std::optional<uint32_t> pad_light() {
    static const std::optional<uint32_t> light = []() -> std::optional<uint32_t> {
        const std::string text = utf8(env_wide(L"VICIOUS_PAD_LIGHT"));
        uint32_t v = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), v, 16);
        if (text.size() != 6 || error != std::errc{} || end != text.data() + text.size()) return std::nullopt;
        return v;
    }();
    return light;
}

// VICIOUS_TRIGGER_HOLD: how far (of 255) a DualSense's trigger must move before
// the title sees it, let go and pressed whole at once; 0: any move. Its motors
// push the finger to and fro at the point where they resist.
int trigger_hold() {
    static const int hold = [] {
        const auto v = parse_f32(utf8(env_wide(L"VICIOUS_TRIGGER_HOLD")));
        return v && *v >= 0.0f && *v <= 64.0f ? int(*v) : 0;
    }();
    return hold;
}

// What one trigger does: shakes at 1 to 8, resists, or moves freely.
constexpr uint8_t kFree = 0xFF, kResists = 0;

// A motor's level as one of the pad's eight strengths; below one 32nd: none.
uint8_t shake_of(uint16_t level) { return level < 2048 ? kResists : uint8_t(std::min(8, level / 8192 + 1)); }

// Sets both triggers: the report's effects state (47 bytes), enable bits at 0
// (0x04 the right trigger, 0x08 the left), the right effect at 10, the left at
// 21. An effect is its kind, a bit per tenth of the way it acts in, three bits
// of strength per tenth, and for a shake its frequency at 9. The state's other
// bits stay clear: lights and motors keep what they have.
bool set_triggers(const Api& api, Gamepad gamepad, uint8_t left, uint8_t right) {
    uint8_t effects[47] = {};
    effects[0] = 0x04 | 0x08;
    const auto put = [&](size_t at, uint8_t what) {
        if (what == kFree) {
            effects[at] = 0x05;
            return;
        }
        const uint32_t start = what == kResists ? 4 : 0, strength = what == kResists ? 3 : what;
        uint16_t zones = 0;
        uint32_t force = 0;
        for (uint32_t z = start; z < 10; ++z) {
            zones |= uint16_t(1u << z);
            force |= (strength - 1) << (3 * z);
        }
        effects[at] = what == kResists ? 0x21 : 0x26;
        std::memcpy(effects + at + 1, &zones, 2);
        std::memcpy(effects + at + 3, &force, 4);
        if (what != kResists) effects[at + 9] = 40;  // Hz
    };
    put(10, right);
    put(21, left);
    return api.send_gamepad_effect(gamepad, effects, int(sizeof effects));
}

// A slot's pad as the poll reads it.
struct Snapshot {
    PadState state;
    // What is down, in Packets' layout.
    uint32_t down;
    // The changes of the slot's state the thread has seen.
    uint32_t changes;
};

// Between the thread and the source.
struct Shared {
    std::mutex pads_lock;
    std::optional<Snapshot> pads[kPads];
    // Per slot, the looks the source had at it.
    uint32_t looks[kPads] = {};
    // The motor speeds the title asked for last per slot that the thread has
    // not sent yet.
    std::mutex rumble_lock;
    std::optional<Motors> rumble[kPads];
    // The title's exit asked for the pads to be let go, and they were.
    std::atomic<bool> leaving{false}, left{false};
    // The start's wait: how SDL's start went, and whether the start gave up.
    std::mutex start_lock;
    std::condition_variable started;
    std::optional<std::pair<bool, std::string>> start;
    bool abandoned = false;
};

// The source: SDL's pads.
class Sdl final : public Source {
public:
    explicit Sdl(std::shared_ptr<Shared> shared) : shared_(std::move(shared)) {}

    std::optional<PadState> pad(size_t slot) override {
        std::optional<Snapshot> pad;
        {
            std::lock_guard g(shared_->pads_lock);
            pad = shared_->pads[slot];
            ++shared_->looks[slot];
        }
        if (!pad) {
            packets_.gone(slot);
            return std::nullopt;
        }
        packets_.read(slot, pad->changes, pad->down, pad->state);
        return pad->state;
    }

    // Leaves the speeds for the thread, which owns SDL.
    Rumbler rumbler() override {
        std::shared_ptr<Shared> shared = shared_;
        return [shared](size_t slot, const Motors& motors) {
            std::lock_guard g(shared->rumble_lock);
            shared->rumble[slot] = motors;
        };
    }

private:
    std::shared_ptr<Shared> shared_;
    Packets packets_;
};

// A pad's state as SDL gives it: our button bits, the axes.
struct Raw {
    uint32_t buttons = 0;
    int16_t axes[kAxes] = {};
    // A pad whose sticks give a byte a way, 128 in the middle (SDL widens it by
    // 257, which leaves the middle a little off).
    bool bytes = false;

    bool operator==(const Raw&) const = default;

    static Raw read(const Api& api, Gamepad gamepad, bool bytes) {
        Raw r;
        r.bytes = bytes;
        for (const auto& [button, bit] : kButtons)
            if (api.get_gamepad_button(gamepad, button)) r.buttons |= bit;
        for (size_t axis = 0; axis < kAxes; ++axis) r.axes[axis] = api.get_gamepad_axis(gamepad, int(axis));
        return r;
    }

    // Raw values, no dead zone, as XInput's (from_xinput): sticks -1 to 1
    // with up positive (SDL's y is positive down), triggers 0 to 1.
    PadState state() const {
        const auto stick = [](float v) { return std::clamp(v / 32767.0f, -1.0f, 1.0f); };
        const auto stick_at = [&](size_t axis, float sign) {
            const int32_t whole = int32_t(axes[axis]) + 32768;
            if (!bytes || whole % 257 != 0) return stick(sign * float(axes[axis]));
            const int32_t from_middle = whole / 257 - 128;
            return sign * float(from_middle) / (from_middle < 0 ? 128.0f : 127.0f);
        };
        const auto trigger = [](float v) { return std::clamp(v / 32767.0f, 0.0f, 1.0f); };
        PadState p;
        p.buttons = buttons;
        p.left_trigger = trigger(float(axes[4]));
        p.right_trigger = trigger(float(axes[5]));
        p.left_x = stick_at(0, 1.0f);
        p.left_y = stick_at(1, -1.0f);
        p.right_x = stick_at(2, 1.0f);
        p.right_y = stick_at(3, -1.0f);
        return p;
    }

    // What is down, in Packets' layout: XInput's button bits, the triggers
    // past half way above them.
    uint32_t down() const {
        return uint32_t(xinput_buttons(buttons)) | uint32_t(axes[4] >= kTriggerDown) << 16 |
               uint32_t(axes[5] >= kTriggerDown) << 17;
    }
};

// A pad SDL opened, in a slot.
struct Pad {
    uint32_t id;
    Gamepad gamepad;
    std::string name;
    Raw raw;
    // The speeds being held, and when they were last sent.
    std::optional<std::pair<Motors, Clock::time_point>> rumble;
    // The triggers have motors of their own: until SDL says no.
    bool trigger_motors = true;
    // What the vehicle does to its triggers, and that it did something last.
    car::Feel feel;
    bool felt = false;
    // The last speeds had a push for the triggers.
    bool pushed = false;
    bool dualsense = false;
    // (Hangs on a cord.)
    bool wired = false;
    // Without one: its name for Windows.
    std::string path;
    // The title's track plays on it, its motors are still.
    bool tracked = false;
    bool playstation = false;
    // A DualSense: what its left and right trigger were last set to; none
    // while they are free.
    std::optional<std::pair<uint8_t, uint8_t>> triggers;
    // How far its triggers ever came, of 32,767: a worn one stops short.
    int furthest[2] = {};
};

// The messages of this thread's windows: any window SDL made on it gets
// them here, as an app's event loop would give them.
void pump() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

// What the thread keeps across ticks.
class Thread {
public:
    Thread(const Api& api, Shared& shared) : api_(api), shared_(shared) {}

    // One round; how long until the next.
    Clock::duration tick() {
        pump();
        api_.update_gamepads();
        plug();
        read();
        if (wheel::wanted()) steer();
        if (shared_.leaving.load(std::memory_order_acquire)) {
            let_go();
            return kTick;
        }
        const auto cable = dualsense(true), free = dualsense(false);
        track::pad(cable != std::end(pads_), free != std::end(pads_) ? (*free)->path.c_str() : nullptr);
        follow_setting();
        rumble();
        if (car::triggers() != 0.0f) feel();
        const bool any = wheel_ || std::any_of(std::begin(pads_), std::end(pads_), [](const auto& p) { return p.has_value(); });
        return any ? kTick : kIdleTick;
    }

    // Closes the pads and stops SDL.
    void stop() {
        for (std::optional<Pad>& pad : pads_)
            if (pad) {
                api_.close_gamepad(pad->gamepad);
                pad.reset();
            }
        api_.quit();
    }

private:
    // Closes the pads that went, opens those that came.
    void plug() {
        const Clock::time_point at = Clock::now();
        if (at < list_at_) return;
        list_at_ = at + kListed;
        const auto listed = api_.gamepads();
        if (!listed) return;
        const auto has = [&](uint32_t id) { return std::find(listed->begin(), listed->end(), id) != listed->end(); };
        for (size_t slot = 0; slot < kPads; ++slot) {
            std::optional<Pad>& pad = pads_[slot];
            if (!pad) continue;
            if (has(pad->id) && api_.gamepad_connected(pad->gamepad)) continue;
            log(Level::Info, kTarget, "host pads: disconnected: " + pad->name + " slot=" + std::to_string(slot));
            api_.close_gamepad(pad->gamepad);
            pad.reset();
            std::lock_guard g(shared_.pads_lock);
            shared_.pads[slot].reset();
            emptied_[slot] = shared_.looks[slot];
        }
        std::erase_if(refused_, [&](const Refused& r) { return !has(r.id); });
        for (const uint32_t id : *listed) {
            if (wheel::takes(id)) continue;
            const auto refused = std::find_if(refused_.begin(), refused_.end(), [&](const Refused& r) { return r.id == id; });
            if (refused != refused_.end() && at < refused->again) continue;
            if (std::any_of(std::begin(pads_), std::end(pads_), [&](const auto& p) { return p && p->id == id; }))
                continue;
            size_t slot = kPads;
            {
                // A slot a pad just left stays empty until it was seen so.
                std::lock_guard g(shared_.pads_lock);
                for (size_t i = 0; i < kPads && slot == kPads; ++i)
                    if (!pads_[i] && !(wheel_ && i == kWheelSlot) && (!emptied_[i] || shared_.looks[i] - *emptied_[i] >= 2)) slot = i;
            }
            if (slot == kPads) return;
            const Gamepad gamepad = api_.open_gamepad(id);
            if (!gamepad) {
                if (refused == refused_.end()) {
                    log(Level::Warn, kTarget,
                        "host pads: SDL did not open a pad, it is tried again: " + api_.error() + " id=" + std::to_string(id));
                    refused_.push_back(Refused{id, at + kRetry, kRetry});
                } else {
                    refused->wait = std::min<Clock::duration>(refused->wait * 2, kRetryMost);
                    refused->again = at + refused->wait;
                }
                continue;
            }
            if (refused != refused_.end()) refused_.erase(refused);
            emptied_[slot].reset();
            const std::string name = text(api_.get_gamepad_name(gamepad));
            log(Level::Info, kTarget, "host pads: connected: " + name + " slot=" + std::to_string(slot));
            const int type = api_.get_gamepad_type(gamepad);
            Pad& pad = pads_[slot].emplace();
            pad.id = id;
            pad.gamepad = gamepad;
            pad.name = name;
            pad.dualsense = is_dualsense(api_, gamepad, name);
            pad.wired = !api_.get_gamepad_connection_state || api_.get_gamepad_connection_state(gamepad) == kWired;
            if (!pad.wired && api_.get_gamepad_path) pad.path = text(api_.get_gamepad_path(gamepad));
            pad.playstation = pad.dualsense || (type >= kTypePs3 && type <= kTypePs5);
            if (const auto light = pad_light(); light && pad.playstation)
                api_.set_gamepad_led(gamepad, uint8_t(*light >> 16), uint8_t(*light >> 8), uint8_t(*light));
            const Raw raw = pad.raw = Raw::read(api_, gamepad, pad.playstation);
            changes_[slot] += 1;
            std::lock_guard g(shared_.pads_lock);
            shared_.pads[slot] = Snapshot{raw.state(), raw.down(), changes_[slot]};
        }
    }

    // The open pads' states into the snapshot.
    void read() {
        std::optional<Snapshot> changed[kPads];
        bool any = false;
        for (size_t slot = 0; slot < kPads; ++slot) {
            std::optional<Pad>& pad = pads_[slot];
            if (!pad) continue;
            Raw raw = Raw::read(api_, pad->gamepad, pad->playstation);
            if (const int hold = pad->dualsense ? trigger_hold() * 128 : 0)
                for (const size_t axis : {size_t(4), size_t(5)}) {
                    const int now = raw.axes[axis], was = pad->raw.axes[axis];
                    if (now > 128 && now < 32767 - 128 && std::abs(now - was) < hold) raw.axes[axis] = int16_t(was);
                }
            for (int side = 0; side < 2; ++side) pad->furthest[side] = std::max(pad->furthest[side], int(raw.axes[size_t(4 + side)]));
            if (!(raw == pad->raw)) {
                pad->raw = raw;
                changes_[slot] += 1;
                changed[slot] = Snapshot{raw.state(), raw.down(), changes_[slot]};
                any = true;
            }
        }
        if (!any) return;
        std::lock_guard g(shared_.pads_lock);
        for (size_t slot = 0; slot < kPads; ++slot)
            if (changed[slot]) shared_.pads[slot] = changed[slot];
    }

    // A racing wheel in the last slot, as a pad: it turns the left stick, its
    // pedals are the triggers.
    void steer() {
        const std::optional<wheel::State> now = pads_[kWheelSlot] ? std::nullopt : wheel::tick();
        if (now == wheel_) return;
        wheel_ = now;
        std::optional<Snapshot> seen;
        if (now) {
            Raw raw;
            raw.buttons = now->buttons;
            raw.axes[0] = int16_t(std::lround(now->turn * 32767.0f));
            raw.axes[4] = int16_t(std::lround(now->brake * 32767.0f));
            raw.axes[5] = int16_t(std::lround(now->gas * 32767.0f));
            changes_[kWheelSlot] += 1;
            seen = Snapshot{raw.state(), raw.down(), changes_[kWheelSlot]};
        }
        std::lock_guard g(shared_.pads_lock);
        shared_.pads[kWheelSlot] = seen;
        if (!seen) emptied_[kWheelSlot] = shared_.looks[kWheelSlot];
    }

    // The vehicle's pushes on the triggers that have motors, beside the title's
    // own for them; a pad without any stays as it is.
    void feel() {
        const int64_t now = car::clock();
        if (now - felt_at_ < 12'000) return;
        felt_at_ = now;
        car::Motion motion;
        const bool drives = !title_vibration_none() && car::latest(motion);
        for (std::optional<Pad>& pad : pads_) {
            if (!pad || (!pad->trigger_motors && !pad->triggers)) continue;
            const auto pulled = [&](size_t axis) { return std::clamp(float(pad->raw.axes[axis]) / 32767.0f, 0.0f, 1.0f); };
            const car::Pushes p = pad->feel.next(drives ? &motion : nullptr, pulled(5), pulled(4), now);
            Motors m = pad->rumble ? pad->rumble->first : Motors{};
            const auto with = [](uint16_t own, float push) {
                return std::max(own, uint16_t(std::clamp(push * car::triggers() * vibration_level(), 0.0f, 1.0f) * 65535.0f));
            };
            m.left = with(m.left, p.left);
            m.right = with(m.right, p.right);
            const bool any = m.left != 0 || m.right != 0;
            if (!any && !pad->felt) continue;
            pad->felt = any;
            if (pad->triggers) shake(*pad, m);
            else pad->trigger_motors = api_.rumble_gamepad_triggers(pad->gamepad, m.left, m.right, any ? kRumbleHoldMs : 0);
            if (any && !std::exchange(felt_said_, true))
                log(Level::Info, kTarget, std::string("host pads: the vehicle is felt in the triggers") + (pad->trigger_motors ? "" : ": the pad has no motors there"));
        }
    }

    // The first DualSense on a cable, or the first without one whose path is known.
    std::optional<Pad>* dualsense(bool wired) {
        return std::find_if(std::begin(pads_), std::end(pads_),
                            [&](const auto& p) { return p && p->dualsense && p->wired == wired && (wired || !p->path.empty()); });
    }

    // Sends the speeds the title asked for, and again those held (a request
    // for an empty slot is dropped, as XInput's fails); 0, 0 stops.
    void rumble() {
        std::optional<Motors> asked[kPads];
        {
            std::lock_guard g(shared_.rumble_lock);
            for (size_t i = 0; i < kPads; ++i) asked[i] = std::exchange(shared_.rumble[i], std::nullopt);
        }
        // (One paw on the cord sings, first one. Others growl as always.)
        const auto first = dualsense(track::by_cable());
        const bool song = track::playing() && first != std::end(pads_);
        for (size_t slot = 0; slot < kPads; ++slot) {
            std::optional<Pad>& pad = pads_[slot];
            if (!pad) continue;
            const bool tracked = song && &**first == &*pad;
            std::optional<Motors> held;
            // (Song starts or ends: growl changes mouth now, not at next breath.)
            if (pad->rumble && (tracked != pad->tracked || Clock::now() - pad->rumble->second >= kRumbleResend)) held = pad->rumble->first;
            if (asked[slot] && pad->triggers) shake(*pad, *asked[slot]);
            const std::optional<Motors> wanted = asked[slot] ? asked[slot] : held;
            if (!wanted) {
                pad->tracked = tracked;
                continue;
            }
            Motors speeds = *wanted;
            const bool stop = speeds.low == 0 && speeds.high == 0 && speeds.left == 0 && speeds.right == 0;
            // The triggers' own motors; on a pad without them their push goes to
            // the two big ones (a DualSense's triggers shake by themselves).
            const bool pushed = speeds.left != 0 || speeds.right != 0;
            if (pad->trigger_motors && !pad->triggers && (pushed || pad->pushed)) {
                pad->trigger_motors = api_.rumble_gamepad_triggers(pad->gamepad, speeds.left, speeds.right, pushed ? kRumbleHoldMs : 0);
                if (pushed && !std::exchange(motors_said_, true))
                    log(Level::Info, kTarget, std::string("host pads: the title runs the triggers' motors; ") +
                                                  (pad->trigger_motors ? "the pad's own run" : "the pad has none, its big ones push"));
            }
            pad->pushed = pushed;
            if (!pad->trigger_motors && !pad->triggers) {
                speeds.low = std::max(speeds.low, speeds.left);
                speeds.high = std::max(speeds.high, speeds.right);
            }
            // A DualSense that plays the title's own track has no motors beside it.
            if (tracked) {
                track::motors(speeds.low, speeds.high);
                if (!std::exchange(pad->tracked, true)) api_.rumble_gamepad(pad->gamepad, 0, 0, 0);
                if (stop) pad->rumble.reset();
                else pad->rumble = std::pair(*wanted, Clock::now());
                continue;
            }
            pad->tracked = false;
            const bool sent = api_.rumble_gamepad(pad->gamepad, speeds.low, speeds.high, stop ? 0 : kRumbleHoldMs);
            if (!sent && !rumble_refused_) {
                rumble_refused_ = true;
                log(Level::Warn, kTarget,
                    "host pads: SDL refused a rumble, the pad stays still: " + api_.error() + " slot=" +
                        std::to_string(slot));
            }
            if (stop) pad->rumble.reset();
            else pad->rumble = std::pair(*wanted, Clock::now());
        }
    }

    // A DualSense's triggers as the setting has them: light resistance when it
    // goes on or the pad comes, free when it goes off.
    void follow_setting() {
        const bool on = g_triggers.load(std::memory_order_relaxed) && !title_vibration_none();
        for (std::optional<Pad>& pad : pads_) {
            if (!pad || !pad->dualsense || pad->triggers.has_value() == on) continue;
            const uint8_t what = on ? kResists : kFree;
            if (!set_triggers(api_, pad->gamepad, what, what)) {
                log(Level::Warn, kTarget, "host pads: SDL refused the DualSense's trigger effect, they stay as they are: " + api_.error());
                pad->dualsense = false;
                continue;
            }
            if (on) pad->triggers = std::pair(what, what);
            else pad->triggers.reset();
            log(Level::Info, kTarget, on ? "host pads: DualSense triggers on: they resist, and shake with the title's trigger motors"
                                         : "host pads: DualSense triggers off");
        }
    }

    // The triggers' motors as a DualSense's effects, sent when a strength changes.
    void shake(Pad& pad, const Motors& motors) {
        const std::pair now(shake_of(motors.left), shake_of(motors.right));
        if (now == *pad.triggers) return;
        if (!set_triggers(api_, pad.gamepad, now.first, now.second)) return;
        pad.triggers = now;
        if (shook_) return;
        shook_ = true;
        log(Level::Info, kTarget, "host pads: the title runs the triggers' motors; the DualSense's triggers shake");
    }

    // The exit's: every pad's motors stopped and every DualSense's triggers
    // free, once.
    void let_go() {
        if (shared_.left.load(std::memory_order_relaxed)) return;
        track::leave();
        wheel::leave();
        for (std::optional<Pad>& pad : pads_) {
            if (!pad) continue;
            if (pad->rumble) api_.rumble_gamepad(pad->gamepad, 0, 0, 0);
            if (pad->furthest[0] > 0 || pad->furthest[1] > 0)
                log(Level::Info, kTarget, "host pads: " + pad->name + ": the furthest its triggers came: left " +
                    std::to_string(pad->furthest[0] * 100 / 32767) + "%, right " + std::to_string(pad->furthest[1] * 100 / 32767) + "%");
            if (pad->pushed && pad->trigger_motors) api_.rumble_gamepad_triggers(pad->gamepad, 0, 0, 0);
            if (pad->triggers && !set_triggers(api_, pad->gamepad, kFree, kFree)) set_triggers(api_, pad->gamepad, kFree, kFree);
        }
        shared_.left.store(true, std::memory_order_release);
    }

    const Api& api_;
    Shared& shared_;
    std::optional<Pad> pads_[kPads];
    // Per slot, the changes of its state seen, a pad coming counting as one:
    // it only rises, whichever pad is in the slot.
    uint32_t changes_[kPads] = {};
    // Per slot a pad left: the looks the source had at it by then.
    std::optional<uint32_t> emptied_[kPads];
    // The racing wheel as it was last, in its slot.
    static constexpr size_t kWheelSlot = kPads - 1;
    std::optional<wheel::State> wheel_;
    // When the list of pads is asked for next.
    Clock::time_point list_at_{};
    // Pads SDL did not open, when each is tried again, and after how long.
    struct Refused {
        uint32_t id;
        Clock::time_point again;
        Clock::duration wait;
    };
    std::vector<Refused> refused_;
    // SDL refused a rumble (said once).
    bool rumble_refused_ = false;
    // The title ran a trigger's motor (said once, for either kind of pad).
    bool shook_ = false, motors_said_ = false, felt_said_ = false;
    // When the vehicle was felt last (microseconds).
    int64_t felt_at_ = 0;
};

// SDL loaded, its hints set and its gamepads started; what it is, or why
// not.
bool sdl(Api& api, std::string& what) {
    std::wstring path;
    if (!load(api, path, what)) return false;
    // SDL_Init refuses a process whose entry point is not SDL's without it.
    api.set_main_ready();
    for (const auto& [name, value] : kHints) api.set_hint(name, value);
    if (!api.init(SDL_INIT_GAMEPAD)) {
        const std::string why = api.error();
        api.quit();
        what = "SDL's gamepads did not start: " + why;
        return false;
    }
    // Nothing reads SDL's events here: the state is read from the pads.
    api.set_joystick_events_enabled(false);
    api.set_gamepad_events_enabled(false);
    const int version = api.get_version();
    what = "SDL " + std::to_string(version / 1000000) + "." + std::to_string(version / 1000 % 1000) + "." +
           std::to_string(version % 1000) + " (" + utf8(path) + ")";
    return true;
}

// The thread that owns SDL: starts it, tells the start how it went, then
// ticks for as long as the process runs.
void run(std::shared_ptr<Shared> shared) {
    static constexpr char kName[] = "gameinput: sdl";
    vicious::hle::thread_name(kName, sizeof kName - 1);
    Api api{};
    std::string what;
    if (!sdl(api, what)) {
        std::lock_guard g(shared->start_lock);
        shared->start = std::pair(false, what);
        shared->started.notify_all();
        return;
    }
    Thread thread(api, *shared);
    // The first poll sees the pads there are.
    Clock::duration wait = thread.tick();
    {
        std::lock_guard g(shared->start_lock);
        // A thread that starts after the wait gave up finds no one to tell,
        // and stops SDL.
        if (shared->abandoned) {
            thread.stop();
            return;
        }
        shared->start = std::pair(true, what);
        shared->started.notify_all();
    }
    while (true) {
        std::this_thread::sleep_for(wait);
        wait = thread.tick();
    }
}

}  // namespace

namespace {
// The source's, for the exit.
std::shared_ptr<Shared> g_shared;
}  // namespace

void triggers_set(bool on) { g_triggers.store(on, std::memory_order_relaxed); }

bool dualsense_there() {
    static std::mutex lock;
    static std::optional<Clock::time_point> asked;
    static bool there = false;
    std::lock_guard g(lock);
    const auto now = Clock::now();
    if (asked && now - *asked < std::chrono::seconds(2)) return there;
    asked = now;
    there = false;
    UINT count = 0;
    if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || count == 0) return false;
    std::vector<RAWINPUTDEVICELIST> devices(count);
    const UINT got = GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST));
    if (got == UINT(-1)) return false;
    for (UINT i = 0; i < got && !there; ++i) {
        if (devices[i].dwType != RIM_TYPEHID) continue;
        RID_DEVICE_INFO info{};
        info.cbSize = sizeof info;
        UINT size = sizeof info;
        if (GetRawInputDeviceInfoW(devices[i].hDevice, RIDI_DEVICEINFO, &info, &size) == UINT(-1)) continue;
        // Sony's DualSense and DualSense Edge.
        there = info.hid.dwVendorId == 0x054C && (info.hid.dwProductId == 0x0CE6 || info.hid.dwProductId == 0x0DF2);
    }
    return there;
}

void let_pads_go_at_exit() {
    if (!g_shared) return;
    g_shared->leaving.store(true, std::memory_order_release);
    // (The thread may be gone by now: a tenth of a second at most.)
    for (int i = 0; i < 50 && !g_shared->left.load(std::memory_order_acquire); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
}

// Starts SDL on a thread of its own and, once its gamepads run and the pads
// there are open, the source over them; why not, when it does not start.
std::unique_ptr<Source> sdl_start(std::string& why) {
    auto shared = std::make_shared<Shared>();
    std::thread(run, shared).detach();
    std::unique_lock g(shared->start_lock);
    if (!shared->started.wait_for(g, kStartWait, [&] { return shared->start.has_value(); })) {
        shared->abandoned = true;
        why = "SDL's gamepads did not start within " +
              std::to_string(std::chrono::duration_cast<std::chrono::seconds>(kStartWait).count()) + " s";
        return nullptr;
    }
    if (!shared->start->first) {
        why = shared->start->second;
        return nullptr;
    }
    log(Level::Info, kTarget, "host pads: from " + shared->start->second);
    g.unlock();
    g_shared = shared;
    return std::make_unique<Sdl>(shared);
}

}  // namespace vicious::hle::input
