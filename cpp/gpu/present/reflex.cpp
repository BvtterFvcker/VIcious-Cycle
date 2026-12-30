// Reflex (NVIDIA's low latency mode): the driver holds the title's update
// thread at the start of a game tick until the card can take the frame that
// tick makes, so the frame's input is read as late as it can be and no frame
// waits in the queue behind another.
//
// The driver needs two things from an application: a call in which it may
// sleep, just before a frame's simulation reads its input, and markers that
// say where a frame's simulation, its submission and its present begin and
// end, each with the frame's number. The title has neither (a console has no
// such driver), so the layer gives both from what it knows of the title's
// frame:
//
// - The sleep and the simulation's markers stand around the title's in-game
//   tick (the app's hook of it), on its update thread: the tick runs the job
//   graph that reads the pads, updates the game, then waits for the render
//   thread and builds the frame's draws.
// - The submission begins where the title's submit thread begins a frame (the
//   origin event, some hundredths of a millisecond before its first
//   ExecuteCommandLists) and ends at its present, or before it where the
//   thread, all sent, sleeps for its flip (a frame rate limit): the sleep is
//   no sending. The present's markers stand around the layer's present of it.
//   With frame generation that is where the frame is handed over: the driver
//   puts the number on the swap chain's next present, whichever picture that
//   shows.
//
// A frame's number is given at its tick and has to stand on its present,
// which another thread makes a tick or two later. It goes there with the
// frame, by the three places where the title hands a frame on:
//
// - The update thread flips the frame heaps once in the tick, when the render
//   thread has finished the frame before and before it is let into this one
//   (vicious_gpu_reflex_frame_built): the tick's number waits there for the
//   render thread. A number still waiting from an earlier flip is of a frame
//   the render thread never began.
// - The render thread begins a frame by posting its token item to the submit
//   thread (vicious_gpu_reflex_frame_posted): the number joins a queue in the
//   items' order, or with no number waiting (a frame no tick built: the
//   loading screen) a new one does.
// - The submit thread runs that item as the origin event and takes the
//   queue's oldest number; the present that follows carries it. A present
//   handed to the layer's own sending thread (VICIOUS_ASYNC_SUBMIT) takes it
//   as the title makes the call (vicious_gpu_reflex_present_take): by the time
//   that thread shows the frame, the submit thread may be in the next one.
//
// A tick that builds no frame (a change of the game's state) marks a
// simulation whose number no present takes.
//
// The calls are NVAPI's (nvapi64.dll): the driver's own on Windows, and under
// Proton dxvk-nvapi's, which hands them to vkd3d-proton's low latency device
// (VK_NV_low_latency2). dxvk-nvapi numbers the frames anew in the order it
// first sees each; vkd3d-proton takes the number 0 as none, expects the
// presents' numbers to rise, and gives each submission the lowest number of a
// simulation start above the last present's end. Numbers from one counter,
// first marked at their ticks and presented in the ticks' order, meet all of
// it; where frames of ticks and frames of none mix (into and out of the
// loading screen) a present can come out of order, and vkd3d-proton then
// leaves it without a number.
//
// The mode is asked for (vicious_gpu_reflex_set: off, on, or on with boost,
// which also holds the card at its highest clock whatever the load) by the
// layer's settings, at the start and from its menu while the title runs. What
// is asked for is given to the driver by the title's thread that next comes
// to a tick, an origin event or a present, so these calls are first made
// where the host device is sure to be there. Under Proton NVAPI is not loaded
// at all while the mode stays off; on Windows the driver profile has loaded
// it before the device (nvprofile.cpp).
//
// That the driver took the mode does not say that it is on: its own panel or
// another program can hold it off, and a call can be refused for a moment. So
// it is asked every few seconds, and where it says off, or refused, the mode
// is given again, a few times (look_after_mode).
//
// Streamline also sends every marker as an event that latency tools listen
// to. While one runs, the window gets its ping message now and then
// (vicious_gpu_reflex_ping), and the tick that begins next answers it with a
// marker: from the two the tool has the time from the player's hand to the
// game.
//
// Guard (always on): while DLSS frame generation is on or asked for through
// Streamline, a mode Off asked for is given to the library as On (the
// library's frame generation fails with "Reflex not detected" otherwise);
// said once at WARN, counted as off_kept_on_for_frame_generation. When frame
// generation goes off, the real Off is given at the next call.
//
// The driver's sleep is called at every tick while the mode is on. Where the
// processor is the limit the driver itself does not sleep, so there is no
// case in which it is left out.
//
// VICIOUS_REFLEX_SLEEP=report: no change of behaviour. The 5 s Reflex line at
// INFO with the sleep's figures; each frame's stages (stamped where the
// markers are, vicious_gpu_reflex_stages) as seven columns after `draws` in
// the frame CSV and a 5 s INFO summary of them (Summary).
//
// While DLSS frame generation is on, the driver plans its sleep from what it
// sees presented, not from the title's markers: planned from the markers, the
// generated frames were seen to run less smoothly. Every marker goes out
// either way.
//
// VICIOUS_SUBMIT_SPLIT=report (the split, submitsplit.cpp): the submit stage
// split by thread and place, as more columns after the stages (which it turns
// on as report does, without the Reflex sleep line) and a 5 s INFO line.
//
// VICIOUS_REFLEX_LATENCY=report (reflexlatency.cpp): the driver's own
// per-frame latency report, read once a second, as columns at the end of the
// frame CSV and a 5 s INFO line; no change of behaviour.
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <format>
#include <iterator>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "bridge/gpustall.h"
#include "core/calltimes.h"
#include "core/text.h"
#include "gpu/common.h"
#include "gpu/host/sidecar.h"
#include "gpu/present/floattext.h"
#include "gpu/present/maincore.h"
#include "gpu/memory/shared.h"
#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif

namespace vicious::gpu::present {
namespace {

using vicious::gpu::Level;
using Clock = std::chrono::steady_clock;

constexpr std::string_view TARGET = "vicious_gpu::reflex";

// NVAPI's functions, by their numbers for nvapi_QueryInterface.
constexpr uint32_t INITIALIZE = 0x0150'E828;
constexpr uint32_t SET_SLEEP_MODE = 0xAC1C'A9E0;
constexpr uint32_t SLEEP = 0x852C'D1D2;
constexpr uint32_t SET_LATENCY_MARKER = 0xD998'4C05;
constexpr uint32_t GET_SLEEP_STATUS = 0xAEF9'6CA1;

// NV_SET_SLEEP_MODE_PARAMS_V1.
struct SleepMode {
    uint32_t version;
    uint8_t low_latency;
    uint8_t boost;
    // The shortest frame the driver's sleep allows, 0 for no limit.
    uint32_t minimum_interval_us;
    uint8_t use_markers;
    uint8_t use_min_queue_time;
    uint8_t reserved[30];
};

// NV_GET_SLEEP_STATUS_PARAMS_V1, of which only the mode is read.
struct SleepStatus {
    uint32_t version;
    uint8_t low_latency;
    uint8_t rest[131];
};

// NV_LATENCY_MARKER_PARAMS_V1.
struct Marker {
    uint32_t version;
    uint64_t frame;
    uint32_t kind;
    uint64_t reserved0;
    uint8_t reserved[56];
};

static_assert(sizeof(SleepMode) == 44 && sizeof(SleepStatus) == 136 && sizeof(Marker) == 88);

// A structure's version word: its size, and version 1 above it.
template <typename T>
constexpr uint32_t version() {
    return uint32_t(sizeof(T)) | 1u << 16;
}

// NV_LATENCY_MARKER_TYPE.
enum class Kind : uint32_t {
    SimulationStart = 0,
    SimulationEnd = 1,
    SubmitStart = 2,
    SubmitEnd = 3,
    PresentStart = 4,
    PresentEnd = 5,
    // The answer to a latency tool's ping (vicious_gpu_reflex_ping).
    Ping = 8,
};

using SetSleepModeFn = int32_t (*)(void*, SleepMode*);
using SleepFn = int32_t (*)(void*);
using MarkerFn = int32_t (*)(void*, Marker*);
using SleepStatusFn = int32_t (*)(void*, SleepStatus*);

struct Api {
    // The host device (it lives as long as the process), as NVAPI takes it.
    void* device;
    SetSleepModeFn set_sleep_mode;
    SleepFn sleep;
    MarkerFn marker;
    // Null where the driver has none: the mode is then not looked after.
    SleepStatusFn sleep_status;
};

// What the driver's low latency mode is asked to be.
constexpr uint8_t MODE_OFF = 0;
constexpr uint8_t MODE_ON = 1;
// On, and the card held at its highest clock.
constexpr uint8_t MODE_BOOST = 2;
constexpr const char* MODE_NAMES[3] = {"Off", "On", "Boost"};

// NVAPI's calls, or why there are none; looked for when the mode is first
// asked to be on. 0 not looked for, 1 there (API), 2 not (WHY).
std::once_flag API_ONCE;
std::atomic<int> API_STATE{0};
Api API{};
std::string API_WHY;

// The mode asked for, the one last given to the driver (NONE before the
// first), and whether the driver has the mode on.
constexpr uint8_t NONE = 0xff;
std::atomic<uint8_t> WANTED{MODE_ON};
std::atomic<uint8_t> GIVEN{NONE};
std::atomic<bool> ACTIVE{false};
// Whether the driver says that the mode it took is on (look_after_mode).
enum class Word : uint8_t { None, On, Off };
std::atomic<Word> DRIVER_SAYS{Word::None};

// What is given for `wanted`: the mode as it is, and while DLSS frame
// generation is on or asked for through Streamline (it needs Reflex on) On in
// place of Off, with OWN_PACE beside it.
constexpr uint8_t MODE_BITS = 3;
constexpr uint8_t OWN_PACE = 4;

uint8_t to_give(uint8_t wanted) {
    if (vicious_gpu_streamline_active() == 0 || vicious_gpu_dlssfg_needs_reflex() == 0) return wanted;
    return uint8_t((wanted == MODE_OFF ? MODE_ON : wanted) | OWN_PACE);
}

// Whether the mode given is On for a wanted Off (to_give); ticks run so since
// the last line.
std::atomic<bool> KEPT_ON{false};
std::atomic<uint64_t> KEPT_ON_TICKS{0};

// Where the calls go: Streamline's where it is set up (streamline.cpp: DLSS
// frame generation needs Reflex to go through it), else NVAPI's.
struct Backend {
    const Api* nvapi;  // null: Streamline
};

// NVAPI's one export, which takes a function's number and returns the
// function or null.
using Query = void* (*)(uint32_t);

// NVAPI (nvapi64.dll), loaded and initialised: its export, for this file's
// calls and the driver profile's (nvprofile.cpp); null and why where the
// library or its driver is not there.
std::pair<Query, std::string> nvapi_query() {
    static const std::pair<Query, std::string> found = []() -> std::pair<Query, std::string> {
        HMODULE module = LoadLibraryW(L"nvapi64.dll");
        if (!module) return {nullptr, "no nvapi64.dll: the card's driver is not NVIDIA's"};
        const auto query = reinterpret_cast<Query>(GetProcAddress(module, "nvapi_QueryInterface"));
        if (!query) return {nullptr, "nvapi64.dll has no nvapi_QueryInterface"};
        void* initialize = query(INITIALIZE);
        if (!initialize) return {nullptr, "NVAPI has no NvAPI_Initialize"};
        // NVAPI's initialisation, which takes nothing.
        const int32_t status = reinterpret_cast<int32_t (*)()>(initialize)();
        if (status != 0) return {nullptr, std::format("NvAPI_Initialize: status {}", status)};
        return {query, {}};
    }();
    return found;
}

std::pair<std::optional<Api>, std::string> load() {
    void* device = vicious_gpu_host_device();
    if (!device) return {std::nullopt, "no host device"};
    const auto [query, why] = nvapi_query();
    if (!query) return {std::nullopt, why};
    std::string missing;
    const auto find = [&](uint32_t id, const char* name) -> void* {
        void* f = query(id);
        if (!f && missing.empty()) missing = std::format("NVAPI has no {}", name);
        return f;
    };
    // Each is NVAPI's function of that number, with its signature from
    // NVAPI's header.
    Api api{};
    api.device = device;
    api.set_sleep_mode = reinterpret_cast<SetSleepModeFn>(find(SET_SLEEP_MODE, "NvAPI_D3D_SetSleepMode"));
    if (missing.empty()) api.sleep = reinterpret_cast<SleepFn>(find(SLEEP, "NvAPI_D3D_Sleep"));
    if (missing.empty()) api.marker = reinterpret_cast<MarkerFn>(find(SET_LATENCY_MARKER, "NvAPI_D3D_SetLatencyMarker"));
    if (!missing.empty()) return {std::nullopt, std::move(missing)};
    api.sleep_status = reinterpret_cast<SleepStatusFn>(query(GET_SLEEP_STATUS));
    return {api, {}};
}

// The NVAPI calls looked for (the first call), or what was found before.
int api_get_or_load() {
    std::call_once(API_ONCE, [] {
        auto [api, why] = load();
        if (api) {
            API = *api;
            API_STATE.store(1, std::memory_order_release);
        } else {
            API_WHY = std::move(why);
            API_STATE.store(2, std::memory_order_release);
        }
    });
    return API_STATE.load(std::memory_order_acquire);
}

// When the low latency mode or frame generation changed last.
std::atomic<uint64_t> CHANGED_MS{0};

// A sleep of the driver's did not come back: it is asked for nothing more.
// (one thread: the title's update thread)
bool GIVEN_UP = false;

// The driver's sleep before frame `frame`: whether it was taken.
//
// It can hang right behind a change of the mode or of frame generation, and
// the game with it. So for some seconds after one a thread of ours makes the
// call, and the title's waits for it a second at most; a sleep that is not
// back by then is the run's last. At all other times the title's thread makes
// the call itself.
bool driver_sleep(const Backend& a, uint64_t frame) {
    constexpr uint64_t CAREFUL_MS = 5000;
    constexpr DWORD AT_MOST_MS = 1000;
    const auto sleep = [](const Backend& b, uint64_t f) {
        return !b.nvapi ? vicious_gpu_streamline_reflex_sleep(f) != 0 : b.nvapi->sleep(b.nvapi->device) == 0;
    };
    if (GIVEN_UP) return false;
    if (GetTickCount64() - CHANGED_MS.load(std::memory_order_relaxed) > CAREFUL_MS) return sleep(a, frame);
    struct Ours {
        HANDLE asked = CreateEventW(nullptr, FALSE, FALSE, nullptr), back = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        std::optional<Backend> backend;
        uint64_t frame = 0;
        bool took = false;
    };
    static Ours* const ours = [&] {
        auto* o = new Ours;  // (for the whole run: its thread may be inside the driver at the end)
        std::thread([o, sleep] {
            SetThreadDescription(GetCurrentThread(), L"vicious-reflex-sleep");
            while (WaitForSingleObject(o->asked, INFINITE) == WAIT_OBJECT_0) {
                o->took = sleep(*o->backend, o->frame);
                SetEvent(o->back);
            }
        }).detach();
        return o;
    }();
    ours->backend = a;
    ours->frame = frame;
    SetEvent(ours->asked);
    if (WaitForSingleObject(ours->back, AT_MOST_MS) == WAIT_OBJECT_0) return ours->took;
    GIVEN_UP = true;
    vicious::gpu::logf(Level::Warn, TARGET,
                       "Reflex: the driver's sleep did not come back in {} ms after a change of the mode or of frame "
                       "generation: no more sleeps in this run", AT_MOST_MS);
    return false;
}

// NVAPI's sleep mode for `wanted`, on the host device: the mode is the
// device's, a swap chain made later takes it. (No frames are generated without
// Streamline: always by the markers.) NVAPI's status, 0 for taken.
int32_t set_sleep_mode(uint8_t wanted) {
    SleepMode mode{};
    mode.version = version<SleepMode>();
    mode.low_latency = wanted != MODE_OFF ? 1 : 0;
    mode.boost = wanted == MODE_BOOST ? 1 : 0;
    mode.use_markers = 1;
    return API.set_sleep_mode(API.device, &mode);
}

// Gives the mode `giving` (to_give of `asked`, the mode asked for) to the
// driver: one thread at a time.
void give(uint8_t giving, uint8_t asked) {
    static std::mutex giving_lock;
    std::lock_guard one(giving_lock);
    if (GIVEN.load(std::memory_order_relaxed) == giving) return;
    const uint8_t wanted = uint8_t(giving & MODE_BITS);
    const bool on = wanted != MODE_OFF;
    const bool kept = wanted != asked;
    KEPT_ON.store(kept, std::memory_order_relaxed);
    CHANGED_MS.store(GetTickCount64(), std::memory_order_relaxed);
    if (kept) {
        static std::once_flag said;
        std::call_once(said, [] {
            vicious::gpu::log(Level::Warn, TARGET,
                              "Reflex: mode Off asked for while DLSS frame generation is on: given to Streamline as On "
                              "(frame generation fails with \"Reflex not detected\" otherwise); the real Off is given once "
                              "frame generation is off (counted as off_kept_on_for_frame_generation)");
        });
    }
    if (vicious_gpu_streamline_active()) {
        // Through Streamline, whose markers DLSS-G needs whatever the mode:
        // they are given with the mode off too.
        const bool markers = (giving & OWN_PACE) == 0;
        const bool given = vicious_gpu_streamline_reflex_mode(wanted, markers ? 1 : 0) != 0;
        static bool refused_said = false;
        if (given)
            vicious::gpu::logf(Level::Info, TARGET,
                               "Reflex: through Streamline; the update thread sleeps before each game tick as it says, "
                               "planned by {} mode={}",
                               markers ? "the game's markers" : "what is presented (frame generation)",
                               MODE_NAMES[std::min<uint8_t>(wanted, 2)]);
        else if (!std::exchange(refused_said, true))
            vicious::gpu::log(Level::Warn, TARGET, "Reflex: Streamline refused the mode; no sleep and no markers");
        ACTIVE.store(given, std::memory_order_relaxed);
        GIVEN.store(giving, std::memory_order_relaxed);
        return;
    }
    // Off with NVAPI never loaded: nothing to tell the driver.
    const int state = on ? api_get_or_load() : API_STATE.load(std::memory_order_acquire);
    bool active = false;
    if (state == 2) {
        if (on) vicious::gpu::logf(Level::Info, TARGET, "Reflex: not available: {}", API_WHY);
    } else if (state == 1) {
        const int32_t status = set_sleep_mode(wanted);
        if (status != 0) {
            // Each status once.
            static int32_t said = 0;
            if (std::exchange(said, status) != status)
                vicious::gpu::logf(Level::Warn, TARGET,
                                   "Reflex: NvAPI_D3D_SetSleepMode refused the low latency mode (status -3: the driver has "
                                   "none) status={}",
                                   status);
        } else if (on) {
            vicious::gpu::logf(Level::Info, TARGET,
                               "Reflex: the driver took the low latency mode; the update thread sleeps before each game "
                               "tick for as long as the driver says boost={}",
                               wanted == MODE_BOOST);
            active = true;
        } else {
            vicious::gpu::log(Level::Info, TARGET, "Reflex: low latency mode off");
        }
    }
    ACTIVE.store(active, std::memory_order_relaxed);
    GIVEN.store(giving, std::memory_order_relaxed);
}

// Whether the driver has its low latency mode on, in its own words; nothing
// where it gives no answer.
std::optional<bool> driver_mode() {
    if (api_get_or_load() != 1 || !API.sleep_status) return std::nullopt;
    SleepStatus status{};
    status.version = version<SleepStatus>();
    // The host device and a structure of the version it names, for the driver
    // to write.
    const int32_t answer = API.sleep_status(API.device, &status);
    if (answer == 0) return status.low_latency != 0;
    static bool said = false;
    if (!std::exchange(said, true))
        vicious::gpu::logf(Level::Debug, TARGET,
                           "Reflex: NvAPI_D3D_GetSleepStatus gives no answer; the mode is not looked after status={}", answer);
    return std::nullopt;
}

// At each tick, on the update thread: every EVERY_MS the driver is asked
// whether the mode it took is on. Where it says off, and where the mode was
// refused, the mode is given again at the next call, AGAIN_MOST times at most
// until it has stood for STOOD_MS. The sleep and the markers go on meanwhile.
void look_after_mode() {
    constexpr uint64_t EVERY_MS = 5000, STOOD_MS = 60'000;
    constexpr uint32_t AGAIN_MOST = 3;
    static uint8_t of = NONE;
    static uint64_t due = 0, last = 0;
    static uint32_t again = 0;
    const uint8_t given = GIVEN.load(std::memory_order_relaxed);
    if (given == NONE) return;
    const uint64_t now = GetTickCount64();
    if (given != of) {
        of = given;
        again = 0;
        due = now + EVERY_MS;
        DRIVER_SAYS.store(Word::None, std::memory_order_relaxed);
        return;
    }
    // (nor right behind a change, as driver_sleep has it)
    if (GIVEN_UP || now < due || now - CHANGED_MS.load(std::memory_order_relaxed) < EVERY_MS) return;
    due = now + EVERY_MS;
    if ((given & MODE_BITS) == MODE_OFF) return;
    if (ACTIVE.load(std::memory_order_relaxed)) {
        const std::optional<bool> on = driver_mode();
        if (!on) return;
        const Word before = DRIVER_SAYS.exchange(*on ? Word::On : Word::Off, std::memory_order_relaxed);
        if (*on) {
            if (before != Word::On) vicious::gpu::log(Level::Info, TARGET, "Reflex: the driver says its low latency mode is on");
            if (now - last >= STOOD_MS) again = 0;
            return;
        }
        if (before != Word::Off)
            vicious::gpu::log(Level::Warn, TARGET, "Reflex: the driver took the low latency mode, yet says that it is off");
    } else if (!vicious_gpu_streamline_active() && API_STATE.load(std::memory_order_acquire) != 1) {
        return;  // (no NVAPI: another maker's card)
    }
    if (again > AGAIN_MOST) return;
    if (again++ == AGAIN_MOST) {
        vicious::gpu::logf(Level::Warn, TARGET,
                           "Reflex: the low latency mode does not stay on after {} tries (the driver's own panel or another "
                           "program may hold it off); it is left at that",
                           AGAIN_MOST);
        return;
    }
    last = now;
    vicious::gpu::logf(Level::Info, TARGET, "Reflex: the low latency mode is given again ({} of {})", again, AGAIN_MOST);
    GIVEN.store(NONE, std::memory_order_relaxed);
}

// The calls while the mode is on. A change of what is asked for is given to
// the driver first.
std::optional<Backend> api() {
    const uint8_t wanted = WANTED.load(std::memory_order_relaxed);
    const uint8_t giving = to_give(wanted);
    if (GIVEN.load(std::memory_order_relaxed) != giving) give(giving, wanted);
    if (!ACTIVE.load(std::memory_order_relaxed)) return std::nullopt;
    if (vicious_gpu_streamline_active()) return Backend{nullptr};
    if (API_STATE.load(std::memory_order_acquire) != 1) return std::nullopt;
    return Backend{&API};
}

// The frame the present being made carries (0: none), for its constants
// (dlssfg, with Streamline).
std::atomic<uint64_t> PRESENTING{0};

// The counter the frames' numbers come from (the first is 1).
std::atomic<uint64_t> LAST{0};

uint64_t number() { return LAST.fetch_add(1, std::memory_order_relaxed) + 1; }

// The frame of the tick being run (only the update thread ticks), and the
// last one whose heaps flipped.
std::atomic<uint64_t> TICK{0};
std::atomic<uint64_t> FLIPPED{0};

// A latency tool's ping has come and no tick has answered it yet.
std::atomic<bool> PINGED{false};

// The frame the update thread has built and the render thread has not begun,
// 0 for none.
std::atomic<uint64_t> BUILT{0};

// A frame's number, and whether a tick gave it.
using Frame = std::pair<uint64_t, bool>;

// Frames whose token item the render thread has posted and the submit thread
// has not run, oldest first, and the frame the submit thread is in.
struct Submitting {
    std::deque<Frame> posted;
    std::optional<Frame> current;
};

// The render thread ends a frame only when the submit thread has made the
// present before last (one present is in flight), so more posted frames than
// this are of items that did not come to the origin event.
constexpr size_t POSTED = 4;

std::mutex SUBMITTING_LOCK;
Submitting SUBMITTING;

// The frames whose submission ended before their present
// (vicious_gpu_reflex_sent): a frame's place is its number modulo SENT_KEPT.
constexpr size_t SENT_KEPT = 16;
std::atomic<uint64_t> SENT[SENT_KEPT] = {};

// The frame of the handed over present this thread is making
// (vicious_gpu_reflex_present_carries).
thread_local std::optional<Frame> CARRIED;

// Since the last line: sleeps, their microseconds and the longest; presents
// that carried a tick's number and those that carried their own; built frames
// the render thread did not begin and posted ones the submit thread did not;
// calls NVAPI refused.
std::atomic<uint64_t> SLEEPS{0};
std::atomic<uint64_t> SLEPT_US{0};
std::atomic<uint64_t> LONGEST_US{0};
std::atomic<uint64_t> OF_A_TICK{0};
std::atomic<uint64_t> OF_THEIR_OWN{0};
std::atomic<uint64_t> NOT_BEGUN{0};
std::atomic<uint64_t> NOT_RUN{0};
std::atomic<uint64_t> REFUSED{0};
// (VICIOUS_REFLEX_SLEEP) Sleeps over 1, 4, 8 and 12 ms.
std::atomic<uint64_t> SLEPT_OVER[4] = {};
constexpr uint64_t OVER_MS[4] = {1, 4, 8, 12};

void fetch_max(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t seen = a.load(std::memory_order_relaxed);
    while (seen < v && !a.compare_exchange_weak(seen, v, std::memory_order_relaxed)) {
    }
}

// VICIOUS_REFLEX_SLEEP=report: the line at INFO and the frame stages.
bool sleep_report() {
    static const bool the = [] {
        const std::string text = vicious::core::trimmed_lower(vicious::gpu::env("VICIOUS_REFLEX_SLEEP"));
        const bool report = text == "report";
        if (report)
            vicious::gpu::log(Level::Info, TARGET,
                              "VICIOUS_REFLEX_SLEEP=report: the Reflex line at INFO every 5 s, the frame stages in the "
                              "frame CSV (sleep_ms,sim_ms,build_ms,handover_ms,submit_ms,present_ms,between_ms) and their "
                              "5 s summary; no change of behaviour");
        else if (!text.empty() && text != "off" && text != "0")
            vicious::gpu::logf(Level::Warn, TARGET, "VICIOUS_REFLEX_SLEEP: {} is not report; ignored",
                               vicious::gpu::host::debug_str(text));
        return report;
    }();
    return the;
}

// Whether the split's switch is on (submitsplit.cpp, read once there).
bool split_on() { return vicious_gpu_split_on() != 0; }

// Whether the stages are stamped: VICIOUS_REFLEX_SLEEP=report, or
// VICIOUS_SUBMIT_SPLIT=report (whose columns follow them).
bool stamping() {
    static const bool on = sleep_report() || split_on();
    return on;
}

// A frame's stamps, by the frame's number (a ring: a slot is the frame's
// number modulo RING); nanoseconds since base plus one, 0 for none. Written
// where the markers are: the update thread (tick begin, sleep end, flip, tick
// end), the submit thread (origin event, present begin); read at the
// present's row. A slot is taken by the first stamp of a newer frame.
constexpr size_t RING = 16;
constexpr size_t AT_BEGIN = 0;
constexpr size_t AT_SIM = 1;
constexpr size_t AT_FLIP = 2;
constexpr size_t AT_END = 3;
constexpr size_t AT_ORIGIN = 4;
constexpr size_t AT_PRESENT = 5;
// The update thread's return from the tick before this one's.
constexpr size_t AT_PREV_END = 6;
constexpr size_t STAMPS = 7;

// The split's columns (submitsplit.cpp COLUMNS, the first 17 before
// title_wait_at): the CSV's stage columns' floats at most are the stages,
// then the split's.
constexpr size_t SPLIT_COLUMNS = 26;
constexpr size_t SPLIT_MAIN = 17;
constexpr size_t COLUMNS = STAMPS + SPLIT_COLUMNS;

// A present's stage columns (vicious_gpu_reflex_stages): the stages and, with
// the split, the submit split's (NaN: none), and the place of the frame's
// longest wait on the render side (offset in the title's image plus one; 0:
// none).
struct StageRow {
    std::array<float, COLUMNS> ms;
    bool split;
    uint32_t wait_at;
};

struct Slot {
    std::atomic<uint64_t> frame{0};
    std::atomic<uint64_t> at[STAMPS] = {};
};

Slot SLOTS[RING];
// The update thread's last return from a tick (AT_PREV_END).
std::atomic<uint64_t> LAST_TICK_END{0};

Clock::time_point base() {
    static const Clock::time_point at = Clock::now();
    return at;
}

uint64_t ns(Clock::time_point at) {
    const Clock::time_point b = base();
    if (at <= b) return 1;
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(at - b).count()) + 1;
}

void stamp(uint64_t frame, size_t at, uint64_t value) {
    if (frame == 0 || value == 0) return;
    Slot& slot = SLOTS[frame % RING];
    uint64_t held = slot.frame.load(std::memory_order_acquire);
    if (held != frame) {
        if (held > frame ||
            !slot.frame.compare_exchange_strong(held, frame, std::memory_order_release, std::memory_order_acquire))
            return;
        for (size_t i = 0; i < STAMPS; i++)
            if (i != at) slot.at[i].store(0, std::memory_order_relaxed);
    }
    slot.at[at].store(value, std::memory_order_release);
}

// The stages' names, as in the CSV (without _ms).
constexpr const char* STAGE_NAMES[STAMPS] = {"sleep", "sim", "build", "handover", "submit", "present", "between"};
// A frame is late when its present-to-present time is this much over the
// median of the RUNNING frames before it.
constexpr float LATE_MS = 12.0f;
constexpr size_t RUNNING = 31;

float seconds_f32(Clock::duration d) {
    // Whole seconds plus the nanoseconds.
    const int64_t n = std::chrono::duration_cast<std::chrono::nanoseconds>(d).count();
    if (n <= 0) return 0.0f;
    return float(uint64_t(n) / 1'000'000'000) + float(uint32_t(uint64_t(n) % 1'000'000'000)) / 1e9f;
}

// Sorted in the total order of floats (by sign first, NaNs last).
void sort_total(std::vector<float>& v) {
    std::sort(v.begin(), v.end(), [](float a, float b) { return float_total_less(a, b); });
}

float median_of(std::vector<float> values) {
    sort_total(values);
    return values[values.size() / 2];
}

struct Row {
    std::array<float, COLUMNS> ms;
    std::optional<float> late;
    float interval;
    uint32_t wait_at;
};

// The 5 s summary of the stages: only the presenting thread adds.
struct Summary {
    std::optional<Clock::time_point> since;
    std::optional<Clock::time_point> last_present;
    std::deque<float> recent;
    // Each frame's stages, whether it was late (with its interval's excess
    // over the running median), its interval (ms; NaN for the first) and the
    // place of its longest wait (StageRow).
    std::vector<Row> rows;

    // Adds a present's row; its interval's excess if late.
    std::optional<float> add(Clock::time_point now, const StageRow& row) {
        if (!since) since = now;
        const Clock::time_point from = *since;
        std::optional<float> late;
        float interval = std::numeric_limits<float>::quiet_NaN();
        const std::optional<Clock::time_point> before = last_present;
        last_present = now;
        if (before) {
            interval = seconds_f32(now - *before) * 1000.0f;
            if (recent.size() >= RUNNING / 2) {
                const float median = median_of(std::vector<float>(recent.begin(), recent.end()));
                if (interval >= median + LATE_MS) late = interval - median;
            }
            recent.push_back(interval);
            if (recent.size() > RUNNING) recent.pop_front();
        }
        rows.push_back(Row{row.ms, late, interval, row.wait_at});
        if (now - from >= std::chrono::seconds(5)) {
            line();
            if (row.split) {
                std::vector<vicious_gpu_split_seen_t> seen;
                for (const Row& r : rows) {
                    if (!std::isfinite(r.interval)) continue;
                    seen.push_back(vicious_gpu_split_seen_t{r.ms.data() + STAMPS, COLUMNS - STAMPS, r.late ? 1 : 0,
                                                            r.late.value_or(0.0f), r.interval, r.wait_at});
                }
                vicious_gpu_split_line(seen.data(), seen.size());
            }
            rows.clear();
            since = now;
        }
        return late;
    }

    // Median and p90 of each stage; for the late frames, the mean of each
    // stage's excess over its own median, and the stage that holds most.
    void line() const {
        float medians[STAMPS];
        std::fill(std::begin(medians), std::end(medians), std::numeric_limits<float>::quiet_NaN());
        std::string spread;
        for (size_t i = 0; i < STAMPS; i++) {
            std::vector<float> values;
            for (const Row& r : rows)
                if (std::isfinite(r.ms[i])) values.push_back(r.ms[i]);
            if (values.empty()) {
                spread += std::format("{} -, ", STAGE_NAMES[i]);
                continue;
            }
            sort_total(values);
            medians[i] = values[values.size() / 2];
            const float p90 = values[size_t(std::round(float(values.size() - 1) * 0.9f))];
            spread += std::format("{} {}/{}, ", STAGE_NAMES[i], float_fixed(medians[i], 2), float_fixed(p90, 2));
        }
        std::vector<const Row*> late;
        for (const Row& r : rows)
            if (r.late) late.push_back(&r);
        float late_sum = 0.0f;
        for (const Row* r : late) late_sum += *r->late;
        const float late_excess = late_sum / float(std::max<size_t>(late.size(), 1));
        float excess[STAMPS];
        std::fill(std::begin(excess), std::end(excess), std::numeric_limits<float>::quiet_NaN());
        std::string held;
        for (size_t i = 0; i < STAMPS; i++) {
            std::vector<float> over;
            for (const Row* r : late) {
                const float v = r->ms[i] - medians[i];
                if (std::isfinite(v)) over.push_back(v);
            }
            if (!over.empty()) {
                float sum = 0.0f;
                for (float v : over) sum += v;
                excess[i] = sum / float(over.size());
            }
            held += std::format("{} {}, ", STAGE_NAMES[i], float_fixed(excess[i], 2, true));
        }
        const char* most = "-";
        std::optional<size_t> best;
        for (size_t i = 0; i < STAMPS; i++) {
            if (!std::isfinite(excess[i])) continue;
            if (!best || !float_total_less(excess[i], excess[*best])) best = i;
        }
        if (best) most = STAGE_NAMES[*best];
        size_t unnumbered = 0;
        for (const Row& r : rows) {
            bool none = true;
            for (size_t i = 0; i < STAMPS; i++)
                if (std::isfinite(r.ms[i])) none = false;
            if (none) unnumbered++;
        }
        vicious::gpu::logf(Level::Info, TARGET,
                           "Reflex stages over {} frames (ms, median/p90): {}frames without stamps {}; late frames ({} "
                           "ms or more over the median of the {} before): {}, {} ms on average; their mean excess over "
                           "each stage's median: {}most in: {}",
                           rows.size(), spread, unnumbered, float_display(LATE_MS), RUNNING, late.size(),
                           float_fixed(late_excess, 2, true), held, most);
    }
};

std::mutex SUMMARY_LOCK;
Summary SUMMARY;

// The stages of the frame the present being made carries, in ms, NaN where a
// stamp is missing: [sleep, sim, build, handover, submit, present, between].
// None (one cached load) without VICIOUS_REFLEX_SLEEP. Called at each
// present's row (the host's meter), which also feeds the 5 s summary.
std::optional<StageRow> stages_at_present(Clock::time_point now) {
    if (!stamping()) return std::nullopt;
    const uint64_t frame = PRESENTING.load(std::memory_order_relaxed);
    float out[STAMPS];
    std::fill(std::begin(out), std::end(out), std::numeric_limits<float>::quiet_NaN());
    uint64_t origin = 0;
    if (frame != 0) {
        Slot& slot = SLOTS[frame % RING];
        if (slot.frame.load(std::memory_order_acquire) == frame) {
            uint64_t a[STAMPS];
            for (size_t i = 0; i < STAMPS; i++) a[i] = slot.at[i].load(std::memory_order_acquire);
            if (slot.frame.load(std::memory_order_acquire) == frame) {
                const auto span = [](uint64_t from, uint64_t to) {
                    if (from != 0 && to != 0) return float(double(int64_t(to) - int64_t(from))) / 1e6f;
                    return std::numeric_limits<float>::quiet_NaN();
                };
                out[0] = span(a[AT_BEGIN], a[AT_SIM]);
                out[1] = span(a[AT_SIM], a[AT_FLIP]);
                out[2] = span(a[AT_FLIP], a[AT_END]);
                out[3] = span(a[AT_END], a[AT_ORIGIN]);
                out[4] = span(a[AT_ORIGIN], a[AT_PRESENT]);
                out[5] = span(a[AT_PRESENT], ns(now));
                out[6] = span(a[AT_PREV_END], a[AT_BEGIN]);
                origin = a[AT_ORIGIN];
            }
        }
    }
    StageRow row;
    row.ms.fill(std::numeric_limits<float>::quiet_NaN());
    row.split = split_on();
    row.wait_at = 0;
    std::copy(std::begin(out), std::end(out), row.ms.begin());
    if (row.split) {
        uint32_t wait_at = 0;
        vicious_gpu_split_columns(frame, origin, row.ms.data() + STAMPS, &wait_at);
        row.wait_at = wait_at;
    }
    std::optional<float> late;
    {
        std::lock_guard one(SUMMARY_LOCK);
        late = SUMMARY.add(now, row);
    }
    // VICIOUS_SUBMIT_SPLIT=sample: the sampler files the frame's samples by this.
    if (row.split) vicious_gpu_split_verdict(frame, late ? 1 : 0);
    return row;
}

void mark(Backend api, uint64_t frame, Kind kind) {
    bool given;
    if (!api.nvapi) {
        given = vicious_gpu_streamline_marker(uint32_t(kind), frame) != 0;
    } else {
        Marker marker{};
        marker.version = version<Marker>();
        marker.frame = frame;
        marker.kind = uint32_t(kind);
        // The host device and a structure of the version it names.
        given = api.nvapi->marker(api.nvapi->device, &marker) == 0;
    }
    if (!given) REFUSED.fetch_add(1, std::memory_order_relaxed);
}

void say(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx, std::string_view text) {
    if (sink) sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

}  // namespace
}  // namespace vicious::gpu::present

using namespace vicious::gpu::present;
using vicious::gpu::Level;

extern "C" void vicious_gpu_reflex_set(uint8_t mode) { WANTED.store(mode, std::memory_order_relaxed); }

extern "C" void vicious_gpu_reflex_status(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx) {
    const uint8_t wanted = WANTED.load(std::memory_order_relaxed);
    const uint8_t giving = to_give(wanted);
    if (GIVEN.load(std::memory_order_relaxed) != giving) return say(sink, ctx, "Given to the driver at the title's next frame.");
    if ((giving & MODE_BITS) != wanted)
        return say(sink, ctx, "On: DLSS frame generation needs it (kept on while frame generation is on).");
    if (API_STATE.load(std::memory_order_acquire) == 2 && wanted != MODE_OFF)
        return say(sink, ctx, std::format("Not there: {}.", API_WHY));
    if (wanted != MODE_OFF && !ACTIVE.load(std::memory_order_relaxed))
        return say(sink, ctx, "The driver refused the mode.");
    if (wanted != MODE_OFF && DRIVER_SAYS.load(std::memory_order_relaxed) == Word::Off)
        return say(sink, ctx, "The driver took it, yet says that it is off (its own panel may hold it off).");
    say(sink, ctx, "");
}

extern "C" uint64_t vicious_gpu_reflex_presenting_frame(void) { return PRESENTING.load(std::memory_order_relaxed); }

extern "C" void* vicious_gpu_reflex_interface(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx) {
    const auto [query, why] = nvapi_query();
    if (!query) {
        say(sink, ctx, why);
        return nullptr;
    }
    return reinterpret_cast<void*>(query);
}

extern "C" int32_t vicious_gpu_reflex_stages_on(void) { return stamping() ? 1 : 0; }

extern "C" uint64_t vicious_gpu_reflex_now_ns(void) { return ns(Clock::now()); }

extern "C" int32_t vicious_gpu_reflex_stages(uint64_t age_ns, float* out, size_t room, size_t* n_values,
                                            size_t* n_extras, int64_t* wait_at) {
    const Clock::time_point now = Clock::now();
    const auto age = std::chrono::duration_cast<Clock::duration>(std::chrono::nanoseconds(age_ns));
    const Clock::time_point at = now.time_since_epoch() >= age ? now - age : now;
    const std::optional<StageRow> row = stages_at_present(at);
    if (!row) return 0;
    const size_t values = row->split ? STAMPS + SPLIT_MAIN : STAMPS;
    const size_t extras = row->split ? COLUMNS - (STAMPS + SPLIT_MAIN) : 0;
    if (values + extras > room) return 0;
    std::copy(row->ms.begin(), row->ms.begin() + values, out);
    std::copy(row->ms.begin() + values, row->ms.begin() + values + extras, out + values);
    *n_values = values;
    *n_extras = extras;
    *wait_at = row->split ? int64_t(row->wait_at) : -1;
    return 1;
}

extern "C" void vicious_gpu_reflex_changed(void) { CHANGED_MS.store(GetTickCount64(), std::memory_order_relaxed); }

extern "C" void vicious_gpu_reflex_tick_begin(void) {
    // The CPU line (maincore.cpp).
    vicious::gpu::present::update_thread_tick();
    // The frame cap's hold, with Reflex or not, just before the driver's
    // sleep (cpp\gpu\memory\framecap.cpp).
    vicious_gpu_framecap_tick_begin();
    // The same for an AMD card, where asked for (antilag.cpp).
    vicious_gpu_antilag_tick();
    look_after_mode();
    const std::optional<Backend> a = api();
    if (!a) return;
    // Numbered first: Streamline's sleep is for the frame about to begin.
    const uint64_t frame = number();
    if (KEPT_ON.load(std::memory_order_relaxed)) KEPT_ON_TICKS.fetch_add(1, std::memory_order_relaxed);
    {
        VICIOUS_GPU_ZONE("Reflex: the driver's sleep before the game tick");
        // VICIOUS_CALL_TIMES: the sleep's time, all of it waiting.
        vicious::core::calltimes::Call call(vicious::core::calltimes::Group::ReflexSleep);
        vicious::core::calltimes::Waiting waiting;
        const Clock::time_point before = Clock::now();
        if (!driver_sleep(*a, frame)) REFUSED.fetch_add(1, std::memory_order_relaxed);
        const Clock::time_point after = Clock::now();
        const uint64_t slept =
            uint64_t(std::max<int64_t>(0, std::chrono::duration_cast<std::chrono::microseconds>(after - before).count()));
        SLEEPS.fetch_add(1, std::memory_order_relaxed);
        SLEPT_US.fetch_add(slept, std::memory_order_relaxed);
        fetch_max(LONGEST_US, slept);
        if (sleep_report())
            for (size_t i = 0; i < 4; i++)
                if (slept > OVER_MS[i] * 1000) SLEPT_OVER[i].fetch_add(1, std::memory_order_relaxed);
        if (stamping()) {
            stamp(frame, AT_BEGIN, ns(before));
            stamp(frame, AT_SIM, ns(after));
            stamp(frame, AT_PREV_END, LAST_TICK_END.load(std::memory_order_relaxed));
        }
    }
    TICK.store(frame, std::memory_order_relaxed);
    mark(*a, frame, Kind::SimulationStart);
    if (PINGED.load(std::memory_order_relaxed)) {
        PINGED.store(false, std::memory_order_relaxed);
        // Only Streamline sends the frames' events the answer belongs to.
        if (!a->nvapi) mark(*a, frame, Kind::Ping);
    }
}

extern "C" int32_t vicious_gpu_reflex_ping(uint32_t message) {
    // (the numbers of registered messages)
    if (message < 0xC000) return 0;
    static const UINT ping = RegisterWindowMessageW(L"PC_Latency_Stats_Ping");
    if (ping == 0 || message != ping) return 0;
    PINGED.store(true, std::memory_order_relaxed);
    return 1;
}

extern "C" void vicious_gpu_reflex_tick_end(void) {
    vicious_gpu_framecap_tick_end();
    const uint64_t frame = TICK.exchange(0, std::memory_order_relaxed);
    if (frame != 0 && stamping()) {
        const uint64_t now = ns(Clock::now());
        stamp(frame, AT_END, now);
        LAST_TICK_END.store(now, std::memory_order_relaxed);
    }
    if (frame != 0)
        if (const std::optional<Backend> a = api()) mark(*a, frame, Kind::SimulationEnd);
}

extern "C" void vicious_gpu_reflex_frame_built(void) {
    const uint64_t frame = TICK.load(std::memory_order_relaxed);
    if (frame != 0 && FLIPPED.exchange(frame, std::memory_order_relaxed) != frame) {
        if (stamping()) {
            const uint64_t at = ns(Clock::now());
            stamp(frame, AT_FLIP, at);
            if (split_on()) vicious_gpu_split_flipped(at);
        }
        if (BUILT.exchange(frame, std::memory_order_relaxed) != 0) NOT_BEGUN.fetch_add(1, std::memory_order_relaxed);
    }
}

extern "C" void vicious_gpu_reflex_frame_posted(uint64_t token) {
    vicious_gpu_hoststall_seen(1);
    const uint64_t built = BUILT.exchange(0, std::memory_order_relaxed);
    if (token != 0) {
        NOT_BEGUN.fetch_add(built != 0 ? 1 : 0, std::memory_order_relaxed);
        return;
    }
    if (!ACTIVE.load(std::memory_order_relaxed)) return;
    const Frame frame = built != 0 ? Frame{built, true} : Frame{number(), false};
    if (split_on()) vicious_gpu_split_frame_posted(frame.first);
    std::lock_guard one(SUBMITTING_LOCK);
    SUBMITTING.posted.push_back(frame);
    while (SUBMITTING.posted.size() > POSTED) {
        SUBMITTING.posted.pop_front();
        NOT_RUN.fetch_add(1, std::memory_order_relaxed);
    }
}

extern "C" void vicious_gpu_reflex_submit_begin(void) {
    const std::optional<Backend> a = api();
    if (!a) return;
    uint64_t frame;
    {
        std::lock_guard one(SUBMITTING_LOCK);
        Frame f;
        if (!SUBMITTING.posted.empty()) {
            f = SUBMITTING.posted.front();
            SUBMITTING.posted.pop_front();
        } else {
            f = Frame{number(), false};
        }
        SUBMITTING.current = f;
        frame = f.first;
    }
    if (stamping()) {
        stamp(frame, AT_ORIGIN, ns(Clock::now()));
        if (split_on()) vicious_gpu_split_submit_begin(frame);
    }
    mark(*a, frame, Kind::SubmitStart);
}

extern "C" void vicious_gpu_reflex_sent(void) {
    const std::optional<Backend> a = api();
    if (!a) return;
    uint64_t frame = 0;
    {
        std::lock_guard one(SUBMITTING_LOCK);
        if (SUBMITTING.current) frame = SUBMITTING.current->first;
    }
    if (frame == 0 || SENT[frame % SENT_KEPT].exchange(frame, std::memory_order_relaxed) == frame) return;
    mark(*a, frame, Kind::SubmitEnd);
}

// A frame as one number: twice its own, one more where a tick gave it; 0
// without the mode. A present of no begun frame takes a new number here, so
// it never takes the next frame's later.
extern "C" uint64_t vicious_gpu_reflex_present_take(void) {
    if (!api()) return 0;
    std::lock_guard one(SUBMITTING_LOCK);
    if (!SUBMITTING.current) return number() << 1;
    const auto [frame, ticked] = *std::exchange(SUBMITTING.current, std::nullopt);
    return frame << 1 | (ticked ? 1 : 0);
}

extern "C" void vicious_gpu_reflex_present_carries(uint64_t taken) {
    CARRIED.reset();
    if (taken != 0) CARRIED = Frame{taken >> 1, (taken & 1) != 0};
}

extern "C" uint64_t vicious_gpu_reflex_present_begin(void) {
    const std::optional<Backend> a = api();
    if (!a) return 0;
    Frame f;
    if (CARRIED) {
        f = *std::exchange(CARRIED, std::nullopt);
    } else {
        std::lock_guard one(SUBMITTING_LOCK);
        if (SUBMITTING.current) {
            f = *SUBMITTING.current;
            SUBMITTING.current.reset();
        } else {
            f = Frame{number(), false};
        }
    }
    const auto [frame, ticked] = f;
    (ticked ? OF_A_TICK : OF_THEIR_OWN).fetch_add(1, std::memory_order_relaxed);
    if (stamping()) {
        stamp(frame, AT_PRESENT, ns(Clock::now()));
        if (split_on()) vicious_gpu_split_present_begin(frame);
    }
    if (SENT[frame % SENT_KEPT].load(std::memory_order_relaxed) != frame) mark(*a, frame, Kind::SubmitEnd);
    mark(*a, frame, Kind::PresentStart);
    PRESENTING.store(frame, std::memory_order_relaxed);
    return frame;
}

extern "C" void vicious_gpu_reflex_present_end(uint64_t frame) {
    PRESENTING.store(0, std::memory_order_relaxed);
    if (frame != 0)
        if (const std::optional<Backend> a = api()) mark(*a, frame, Kind::PresentEnd);
    // VICIOUS_REFLEX_LATENCY=report: the report, once a second, on this (the
    // presenting) thread; one cached load when off.
    vicious_gpu_reflex_latency_poll();
}

extern "C" void vicious_gpu_reflex_line(void) {
    if (!ACTIVE.load(std::memory_order_relaxed)) return;
    const uint64_t sleeps = SLEEPS.exchange(0, std::memory_order_relaxed);
    const uint64_t slept = SLEPT_US.exchange(0, std::memory_order_relaxed);
    const uint64_t kept_on = KEPT_ON_TICKS.exchange(0, std::memory_order_relaxed);
    const double average = double(slept) / 1e3 / double(std::max<uint64_t>(sleeps, 1));
    const double longest = double(LONGEST_US.exchange(0, std::memory_order_relaxed)) / 1e3;
    const uint64_t of_a_tick = OF_A_TICK.exchange(0, std::memory_order_relaxed);
    const uint64_t of_their_own = OF_THEIR_OWN.exchange(0, std::memory_order_relaxed);
    const uint64_t not_begun = NOT_BEGUN.exchange(0, std::memory_order_relaxed);
    const uint64_t not_run = NOT_RUN.exchange(0, std::memory_order_relaxed);
    const uint64_t refused = REFUSED.exchange(0, std::memory_order_relaxed);
    if (sleep_report()) {
        uint64_t over[4];
        for (size_t i = 0; i < 4; i++) over[i] = SLEPT_OVER[i].exchange(0, std::memory_order_relaxed);
        vicious::gpu::logf(Level::Info, TARGET,
                           "Reflex since the last line (VICIOUS_REFLEX_SLEEP): {} ticks, each with a sleep, "
                           "{:.2f} ms slept a sleep on average, the longest {:.2f} ms; sleeps over 1 ms {}, over 4 ms {}, "
                           "over 8 ms {}, over 12 ms {}; presents with a tick's frame number {} and with one of their own "
                           "{}; built frames the render thread did not begin {} and posted ones the submit thread did not "
                           "{}; calls refused {}; off_kept_on_for_frame_generation {}",
                           sleeps, average, longest, over[0], over[1], over[2], over[3], of_a_tick, of_their_own, not_begun,
                           not_run, refused, kept_on);
        return;
    }
    vicious::gpu::logf(Level::Debug, TARGET,
                       "Reflex since the last line: {} sleeps before a game tick, {:.1f} ms on average, the longest "
                       "{:.1f} ms; presents with a tick's frame number {} and with one of their own {}; built frames "
                       "the render thread did not begin {} and posted ones the submit thread did not {}; calls refused "
                       "{}; off_kept_on_for_frame_generation {}",
                       sleeps, average, longest, of_a_tick, of_their_own, not_begun, not_run, refused, kept_on);
}
