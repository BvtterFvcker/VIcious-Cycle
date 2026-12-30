// F4: spirit eye leaves hunter and flies. VICIOUS_FREE_CAMERA=0: spirit eye sleeps.
// (Old tribe left one eye nobody uses. It wakes each frame, covers other eyes, does nothing itself: C3. We sit in that nothing.)
// (Eye turns when hunter eye turns. Hunter stays by fire, world goes on, or slow, or not at all: hand of eye says.)
// (Places in stone file, one a line. Trail through them always same way, same time, then says how even the steps were.)
// VICIOUS_SCENE_RUN=n: (nobody at the rope. Once hunter stands still in world, trail by itself, once to warm it, n times counted. Every step's time on a leaf.)
// (Eye far from hunter: world grows round the eye. Hunter is held where he stands, unseen, till ground is under him again. If old tribe holds that rope already, hands off.)
// near: (world stays round the hunter.)
#include "app/freecamera.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include "app/place.h"
#include "app/title.h"
#include "core/patient.h"
#include "hle/common.h"
#include "hle/input/input.h"

namespace vicious::app::freecamera {

namespace {

namespace fs = std::filesystem;
namespace input = hle::input::freecam;
using hle::Level;
using Clock = std::chrono::steady_clock;

constexpr std::string_view TARGET = "app_freecamera";

// (Old eye bones: wake, sleep, its own nothing, and who takes what it saw.)
constexpr uintptr_t TABLE = 0x65B'1C60, AT_ON = 0x20, AT_OFF = 0x28, AT_OWN = 0x60, AT_TAKEN = 0x68;
constexpr uintptr_t ON = 0x5B7'EDC0, OFF = 0x18E'DFA0, EMPTY = 0x4380, TAKEN = 0x53A'F7F0;
// (Eye wakes here; here it asks for the nothing.)
constexpr uintptr_t UPDATE = 0x53A'F5E0, ASKS_OWN = 0x53A'F618;
// (Chief of eyes. Counts how long hands were still, then eye wanders.)
constexpr uintptr_t MANAGER = 0x99F'ECE8, SINCE_INPUT = 0xA7C;
// (Where world grows: hold rope, let rope go, who holds it 0/2, and where.)
constexpr uintptr_t FOCUS_ON = 0x275'FF60, FOCUS_OFF = 0x588'5500, FOCUS_HOW = 0xAB5'6F20, FOCUS_AT = 0xAB5'6F30;
constexpr uint32_t A_PLACE = 2;
// (Old tribe counts breaths here, once a breath. Seven slow stones, smallest one wins; this one nearly nobody lifts.)
constexpr uintptr_t CLOCKS = 0x222'64D0, SLOW_STONE = 0x6DD'8904;
// (Old tribe lies down, stands up. Who made it lie: a hand, the menu that is asked for, the tribe.)
constexpr uintptr_t LIE_DOWN = 0x222'6A50, STAND_UP = 0x222'6A60, LIES = 0xABB'E2E0, MENU_ASKED = 0x744'6279, TRIBE_LIES = 0x744'6278;
constexpr uintptr_t HUNTER = 0xAB5'6E38;
// (Words of old tribe: who, hold, show, what he rides, is ground there. Each has its own long mark inside, so far in. And the body behind a name.)
struct Word {
    uintptr_t at;
    size_t mark_at;
    uint64_t mark;
};
constexpr Word WHO{0x450'4480, 0x4C, 0x6471'F11F'F69D'8A77}, HOLD{0x3C0'8A00, 0x4D, 0x294E'68AB'8261'0485}, SHOW{0x3C1'4F80, 0x4D, 0x37B2'7ED0'E86B'4B03},
    RIDES{0x4BF'5050, 0x7E, 0xE5D1'5782'9F6B'52FE}, GROUND{0x3C0'CE60, 0x50, 0xAD46'30A3'414E'9FF6};
constexpr uintptr_t BODY = 0x7B'A630;
constexpr size_t BODY_MARK_AT = 0x16, HIS_PLACE = 0x70, STUCK = 0x31, STUCK_TOO = 0x34;
constexpr uint32_t BODY_MARK = 0x291D'D2F1, STUCK_IS = 0x41, STUCK_TOO_IS = 0x6'0000;
// (Steps from hunter to eye: world goes with eye past first, comes home under second. Breaths of ground before he is let go, and longest wait for it.)
constexpr double AWAY = 50.0, HOME = 35.0, LONGEST = 30.0;
constexpr uint32_t FIRM = 3;
// (Fire as good as out. Breaths without eye: eye lies down with tribe; eye is gone.)
constexpr float EMBERS = 0.0005f;
constexpr uint32_t BLIND = 8, GONE = 60, SURE = 4;
// (Look stick full: degrees a second, sides and up.)
constexpr double STICK_TURN = 120.0, STICK_TILT = 80.0;

// (In eye: what it sees, what eye before it saw.)
constexpr size_t OWN = 0x20, BEFORE = 0xD0, PICTURE = 0xB0;
// (In seeing: side, ahead, up; place as cave square plus rest; how wide; how far sharp; how much fog.)
constexpr size_t ROW_AHEAD = 0x10, ROW_UP = 0x20, PLACE = 0x30, FIELD = 0x50, SHARP = 0x70, BLUR = 0x74;
constexpr double CELL = 32.0;

constexpr double DEGREES = 57.295779513082320877;  // of a radian
// (Steps a breath, and how soon at full run.)
constexpr double SPEED = 12.0, EASE = 0.12;
// (How fast eye squints, how small, how wide.)
constexpr double ZOOM = 25.0, NARROWEST = 5.0, WIDEST = 100.0;
constexpr double STEEPEST = 89.0;
// (Edge of world. Fall off past here.)
constexpr double WORLD = 15000.0, LOWEST = -200.0, HIGHEST = 2600.0;
constexpr size_t MOST_SPOTS = 500;
// (Trail: run, turn, shortest walk, wait before first step.)
constexpr double TOUR_SPEED = 25.0, TOUR_TURN = 45.0, TOUR_LEAST = 2.0, TOUR_WAIT = 3.0;

// (Metres. North then left. Up. Wide.)
enum : size_t { X, Y, Z, HEADING, PITCH, VIEW };
using Spot = std::array<double, 6>;

struct Look {
    double heading = 0, pitch = 0;
};

struct Tour {
    std::vector<Spot> at, slope;
    std::vector<double> when;  // each spot's time
    double now = 0, length = 0;
    std::vector<float> frames;  // milliseconds
    uint32_t gaps = 0;          // breaks over a second, in none of them
    bool on() const { return !at.empty(); }
};

// (Only the hand of eyes touches this.)
struct State {
    uintptr_t director = 0;
    bool flying = false;
    Spot at{};
    Look look;  // of the title's camera, at the last update
    double speed[3] = {};
    bool upside_down = false;
    Clock::time_point last{};
    std::vector<Spot> spots;
    size_t shown = SIZE_MAX;  // the spot gone to or kept last
    Tour tour;
    bool focus = false;
    alignas(16) float focus_at[4] = {};
};

// (Same trail again and again.)
struct Trial {
    uint32_t rounds = 0;  // counted ones; 0: none asked for
    double calm = 0;
    bool walking = false, over = false;
    std::vector<std::vector<float>> frames;  // a walk each, the first one not counted
    uint32_t gaps = 0;
};
constexpr double CALM = 15.0;
constexpr uint32_t MOST_ROUNDS = 20;

State g_state;
Trial g_trial;
fs::path g_leaves;
uintptr_t g_base = 0;
bool g_far = false;
fs::path g_file;
std::mutex g_text_lock;
std::string g_text;  // the file as it is to be

template <class F>
F* title(uintptr_t rva) {
    return reinterpret_cast<F*>(g_base + rva);
}

void say(const std::string& text) { hle::log(Level::Info, TARGET, "free camera: " + text); }

double wrapped(double degrees) { return degrees - 360.0 * std::nearbyint(degrees / 360.0); }

Spot within(Spot s) {
    s[X] = std::clamp(s[X], -WORLD, WORLD);
    s[Y] = std::clamp(s[Y], -WORLD, WORLD);
    s[Z] = std::clamp(s[Z], LOWEST, HIGHEST);
    s[PITCH] = std::clamp(s[PITCH], -STEEPEST, STEEPEST);
    s[VIEW] = std::clamp(s[VIEW], NARROWEST, WIDEST);
    return s;
}

// ---- (stone file)

std::vector<Spot> read_spots(const fs::path& file) {
    std::vector<Spot> out;
    std::ifstream in(file, std::ios::binary);
    for (std::string line; out.size() < MOST_SPOTS && std::getline(in, line);) {
        Spot s{};
        const char* p = line.data();
        const char* const end = p + line.size();
        size_t n = 0;
        for (; n < s.size(); ++n) {
            while (p != end && (*p == ' ' || *p == '\t')) ++p;
            const auto [next, error] = std::from_chars(p, end, s[n]);
            if (error != std::errc{} || !std::isfinite(s[n])) break;
            p = next;
        }
        if (n == s.size()) out.push_back(within(s));
    }
    return out;
}

// (New stone beside old stone, then swap. Never half a stone.)
void write_text() {
    static std::mutex one_at_a_time;
    std::lock_guard g(one_at_a_time);
    std::string text;
    {
        std::lock_guard t(g_text_lock);
        text = g_text;
    }
    std::error_code ec;
    fs::create_directories(g_file.parent_path(), ec);
    fs::path next = g_file;
    next += L".new";
    bool done = false;
    {
        std::ofstream out(next, std::ios::binary | std::ios::trunc);
        out << text;
        out.flush();
        done = bool(out);
    }
    uint32_t waited = 0;
    if (done)
        done = core::patiently(2000, waited, [&] { return MoveFileExW(next.c_str(), g_file.c_str(), MOVEFILE_REPLACE_EXISTING) != 0; });
    if (!done) hle::log(Level::Warn, TARGET, "free camera: the spots were not written");
}

// (Stone is slow. Other hand carves.)
void keep_spots(const std::vector<Spot>& spots) {
    std::string text = "# The free camera's spots, one a line: x y z, heading, up or down, field of view.\r\n";
    for (const Spot& s : spots)
        text += std::format("{:.3f} {:.3f} {:.3f} {:.2f} {:.2f} {:.1f}\r\n", s[X], s[Y], s[Z], s[HEADING], s[PITCH], s[VIEW]);
    {
        std::lock_guard g(g_text_lock);
        g_text = std::move(text);
    }
    try {
        std::thread(write_text).detach();
    } catch (const std::system_error&) {
        hle::log(Level::Warn, TARGET, "free camera: the spots were not written, no thread for it");
    }
}

// ---- (what eye sees)

Look look_of(uintptr_t picture) {
    const double x = get<float>(picture + ROW_AHEAD), y = get<float>(picture + ROW_AHEAD + 4), z = get<float>(picture + ROW_AHEAD + 8);
    return {std::atan2(-x, y) * DEGREES, std::asin(std::clamp(z, -1.0, 1.0)) * DEGREES};
}

struct Rows {
    double right[3], ahead[3], up[3];
};
Rows rows_of(const Spot& s) {
    const double h = s[HEADING] / DEGREES, p = s[PITCH] / DEGREES;
    Rows r{{std::cos(h), std::sin(h), 0.0}, {-std::sin(h) * std::cos(p), std::cos(h) * std::cos(p), std::sin(p)}, {}};
    r.up[0] = r.right[1] * r.ahead[2];
    r.up[1] = -r.right[0] * r.ahead[2];
    r.up[2] = r.right[0] * r.ahead[1] - r.right[1] * r.ahead[0];
    return r;
}

// (Take what eye before saw, stand it at `s`. No fog.)
void show(uintptr_t director, const Spot& s) {
    const uintptr_t own = director + OWN;
    std::memcpy(reinterpret_cast<void*>(own), reinterpret_cast<const void*>(director + BEFORE), PICTURE);
    const Rows r = rows_of(s);
    for (size_t i = 0; i < 3; ++i) {
        put<float>(own + 4 * i, float(r.right[i]));
        put<float>(own + ROW_AHEAD + 4 * i, float(r.ahead[i]));
        put<float>(own + ROW_UP + 4 * i, float(r.up[i]));
    }
    for (size_t i = 0; i < 2; ++i) {
        const double cell = std::nearbyint(s[i] / CELL);
        put<float>(own + PLACE + 4 * i, float(s[i] - cell * CELL));
        put<int16_t>(own + PLACE + 12 + 2 * i, int16_t(cell));
    }
    put<float>(own + PLACE + 8, float(s[Z]));
    put<float>(own + FIELD, float(s[VIEW]));
    put<float>(own + SHARP, 500.0f);
    put<float>(own + BLUR, 0.0f);
}

// ---- (where world grows)

bool focus_is_ours(const State& s) {
    return s.focus && get<uint32_t>(g_base + FOCUS_HOW) == A_PLACE &&
           std::memcmp(reinterpret_cast<const void*>(g_base + FOCUS_AT), s.focus_at, 3 * sizeof(float)) == 0;
}

void focus_here(State& s) {
    if (get<uint32_t>(g_base + FOCUS_HOW) != 0 && !focus_is_ours(s)) {
        s.focus = false;
        return;
    }
    alignas(16) const float still[4] = {};
    for (size_t i = 0; i < 3; ++i) s.focus_at[i] = float(s.at[i]);
    title<void(const float*, const float*)>(FOCUS_ON)(s.focus_at, still);
    s.focus = true;
}

void focus_back(State& s) {
    if (focus_is_ours(s)) title<void()>(FOCUS_OFF)();
    s.focus = false;
}

// ---- (hunter left behind)

struct Left {
    alignas(16) uint64_t who[2] = {};
    alignas(16) uint64_t beast[2] = {};
    bool held = false, hidden = false;
    bool beast_held = false;  // it was free before
    bool said = false;
    uint32_t firm = 0;
    double waits = 0;
};
Left g_left;

void ask(const Word& word, uint64_t* says, uint64_t* hears, int32_t count) {
    struct {
        uint64_t* says;
        uint64_t* hears;
        int32_t count;
    } breath{says, hears, count};
    title<void(void*)>(word.at)(&breath);
}

void tell(const Word& word, const uint64_t (&name)[2], bool yes) {
    alignas(16) uint64_t says[4] = {name[0], name[1], yes ? 1u : 0u}, hears[4] = {};
    ask(word, says, hears, 3);
}

bool stuck_already(const uint64_t (&name)[2]) {
    alignas(16) uint64_t copy[2] = {name[0], name[1]};
    const auto body = title<uintptr_t(void*)>(BODY)(copy);
    return body == 0 || (get<uint8_t>(body + STUCK) & STUCK_IS) != 0 || (get<uint32_t>(body + STUCK_TOO) & STUCK_TOO_IS) != 0;
}

// (False: he is in the sky with a machine. Held there it would drop.)
bool leave_him(Left& h) {
    if (h.hidden) return true;
    if (!h.held) {
        using hle::input::whereabouts::Ride;
        const Ride ride = hle::input::whereabouts::now().ride;
        if (ride == Ride::Plane || ride == Ride::Helicopter || ride == Ride::Airship) {
            if (!h.said) say("the player sits in an aircraft: the world stays loaded around it");
            h.said = true;
            return false;
        }
        alignas(16) uint64_t says[4] = {}, hears[4] = {};
        ask(WHO, says, hears, 0);
        if (hears[0] == 0) return false;
        h.who[0] = hears[0], h.who[1] = hears[1];
        says[0] = h.who[0], says[1] = h.who[1];
        hears[0] = hears[1] = 0;
        ask(RIDES, says, hears, 3);
        h.beast[0] = hears[0], h.beast[1] = hears[1];
        tell(HOLD, h.who, true);
        h.beast_held = h.beast[0] != 0 && !stuck_already(h.beast);
        if (h.beast_held) tell(HOLD, h.beast, true);
        h.held = true;
    }
    tell(SHOW, h.who, false);
    h.hidden = true;
    say("the world loads around the camera; the player waits, unseen");
    return true;
}

// (Each breath till done. Seen at once, let go when ground is there.)
void fetch_him(Left& h, double breath) {
    h.said = h.said && g_state.flying;
    if (!h.held) return;
    if (h.hidden) {
        tell(SHOW, h.who, true);
        h.hidden = false;
        h.firm = 0;
        h.waits = 0;
    }
    alignas(16) uint64_t says[4] = {h.who[0], h.who[1]}, hears[4] = {};
    ask(GROUND, says, hears, 2);
    h.firm = (hears[0] & 0xFF) != 0 ? h.firm + 1 : 0;
    h.waits += breath;
    if (h.firm < FIRM && h.waits < LONGEST) return;
    if (h.beast_held) tell(HOLD, h.beast, false);
    tell(HOLD, h.who, false);
    h.held = h.beast_held = false;
    say(std::format("the world is back around the player after {:.1f} s{}", h.waits, h.firm < FIRM ? ", the ground was never told to be there" : ""));
}

double steps_from(const Spot& at, uintptr_t hunter) {
    double sum = 0;
    for (size_t i = 0; i < 3; ++i) {
        const double his = get<float>(hunter + HIS_PLACE + 4 * i) + (i == Z ? 0.0 : CELL * get<int16_t>(hunter + HIS_PLACE + 12 + 2 * i));
        sum += (at[i] - his) * (at[i] - his);
    }
    return std::sqrt(sum);
}

void world_here(State& s, double breath) {
    const auto hunter = get<uintptr_t>(g_base + HUNTER);
    const bool theirs = get<uint32_t>(g_base + FOCUS_HOW) != 0 && !focus_is_ours(s);
    if (theirs || hunter == 0 || steps_from(s.at, hunter) < (g_left.hidden ? HOME : AWAY) || !leave_him(g_left)) {
        focus_back(s);
        return fetch_him(g_left, breath);
    }
    focus_here(s);
}

// ---- (trail)

Tour tour_of(const std::vector<Spot>& spots) {
    Tour t;
    t.at = spots;
    t.when.push_back(0.0);
    for (size_t i = 1; i < t.at.size(); ++i) {
        const Spot& a = t.at[i - 1];
        Spot& b = t.at[i];
        // (Turn head short way.)
        b[HEADING] = a[HEADING] + wrapped(b[HEADING] - a[HEADING]);
        const double way = std::hypot(b[X] - a[X], b[Y] - a[Y], b[Z] - a[Z]);
        const double turn = (std::max)(std::abs(b[HEADING] - a[HEADING]), std::abs(b[PITCH] - a[PITCH]));
        t.length += way;
        t.when.push_back(t.when.back() + (std::max)({TOUR_LEAST, way / TOUR_SPEED, turn / TOUR_TURN}));
    }
    // (Still at start, still at end, no stop between.)
    t.slope.assign(t.at.size(), Spot{});
    for (size_t i = 1; i + 1 < t.at.size(); ++i)
        for (size_t k = 0; k < t.slope[i].size(); ++k)
            t.slope[i][k] = (t.at[i + 1][k] - t.at[i - 1][k]) / (t.when[i + 1] - t.when[i - 1]);
    t.now = -TOUR_WAIT;
    t.frames.reserve(size_t((std::min)(t.when.back(), 600.0) * 60.0));
    return t;
}

Spot point_of(const Tour& t) {
    if (t.now <= 0.0) return t.at.front();
    if (t.now >= t.when.back()) return t.at.back();
    const size_t i = size_t(std::upper_bound(t.when.begin(), t.when.end(), t.now) - t.when.begin()) - 1;
    const double leg = t.when[i + 1] - t.when[i], u = (t.now - t.when[i]) / leg, v = 1.0 - u;
    Spot s{};
    for (size_t k = 0; k < s.size(); ++k)
        s[k] = (1.0 + 2.0 * u) * v * v * t.at[i][k] + u * v * v * leg * t.slope[i][k] + u * u * (3.0 - 2.0 * u) * t.at[i + 1][k] -
               u * u * v * leg * t.slope[i + 1][k];
    return within(s);
}

struct Even {
    double fps = 0, low = 0, longest = 0;
};
Even even(std::vector<float> frames) {
    if (frames.empty()) return {};
    std::sort(frames.begin(), frames.end(), std::greater<>());
    const size_t slow = (std::max)(size_t(1), frames.size() / 100);
    double all = 0, slowest = 0;
    for (size_t i = 0; i < frames.size(); ++i) {
        all += frames[i];
        if (i < slow) slowest += frames[i];
    }
    if (all <= 0.0 || slowest <= 0.0) return {};
    return {1000.0 * double(frames.size()) / all, 1000.0 * double(slow) / slowest, frames.front()};
}

void report(const Tour& t) {
    const Even e = even(t.frames);
    if (e.fps <= 0.0) return;
    say(std::format("the tour is over: {} spots, {:.0f} m, {:.1f} s, {} of the game's own frames, {:.1f} fps on average, {:.1f} fps in the "
                    "slowest hundredth, the longest frame {:.1f} ms{}",
                    t.at.size(), t.length, t.when.back(), t.frames.size(), e.fps, e.low, e.longest,
                    t.gaps ? std::format("; {} breaks over a second are not in it", t.gaps) : ""));
}

// (Ropes this run was tied with. A rope that names a cave stays out: nobody needs to know where hunter lives.)
std::string ropes() {
    std::vector<std::string> all;
    if (wchar_t* const block = GetEnvironmentStringsW()) {
        for (const wchar_t* p = block; *p; p += std::wcslen(p) + 1) {
            const std::wstring_view v(p);
            if (v.starts_with(L"VICIOUS_") && v.find_first_of(L"\\/:") == v.npos && std::all_of(v.begin(), v.end(), [](wchar_t c) { return c >= 32 && c < 127; }))
                std::transform(v.begin(), v.end(), std::back_inserter(all.emplace_back()), [](wchar_t c) { return char(c); });
        }
        FreeEnvironmentStringsW(block);
    }
    std::sort(all.begin(), all.end());
    std::string out;
    for (const std::string& r : all) out += (out.empty() ? "" : " ") + r;
    return out;
}

// (Leaf with every step, and one line on the long bark: all trials under each other.)
void write_trial(const Trial& t, size_t spots, double length) {
    std::vector<float> counted;
    double least = 0, most = 0;
    std::string steps;
    for (size_t r = 1; r < t.frames.size(); ++r) {
        const double fps = even(t.frames[r]).fps;
        least = r == 1 ? fps : (std::min)(least, fps);
        most = (std::max)(most, fps);
        counted.insert(counted.end(), t.frames[r].begin(), t.frames[r].end());
        for (size_t i = 0; i < t.frames[r].size(); ++i) steps += std::format("{},{},{:.3f}\n", r, i + 1, t.frames[r][i]);
    }
    const Even e = even(counted);
    SYSTEMTIME c{};
    GetLocalTime(&c);
    const std::string when = std::format("{:04}-{:02}-{:02} {:02}-{:02}-{:02}", c.wYear, c.wMonth, c.wDay, c.wHour, c.wMinute, c.wSecond);
    const std::string line = std::format("{}  {:.2f} fps, slowest hundredth {:.2f}, longest {:.1f} ms, rounds {:.2f} to {:.2f}, {} spots, {:.0f} m, {} rounds, {} breaks",
                                         when, e.fps, e.low, e.longest, least, most, spots, length, t.frames.size() - 1, t.gaps);
    std::error_code ec;
    fs::create_directories(g_leaves, ec);
    std::ofstream leaf(g_leaves / (when + ".csv"), std::ios::binary | std::ios::trunc);
    leaf << "# " << line << "\n# " << ropes() << "\nround,frame,ms\n" << steps;
    leaf.flush();
    std::ofstream bark(g_leaves / L"scenes.txt", std::ios::binary | std::ios::app);
    bark << line << "\n";
    bark.flush();
    say("the measured tour: " + line + (leaf && bark ? "; each frame is in logs\\scenes" : "; it could not be written to logs\\scenes"));
}

void tour_step(State& s, double passed) {
    Tour& t = s.tour;
    if (t.now >= 0.0 && passed > 0.0) t.frames.push_back(float(passed * 1000.0));
    t.now += passed;
    s.at = point_of(t);
    if (t.now < t.when.back()) return;
    report(t);
    if (g_trial.walking) {
        g_trial.frames.push_back(t.frames);
        if (g_trial.frames.size() > 1) g_trial.gaps += t.gaps;
    }
    s.at[HEADING] = wrapped(s.at[HEADING]);
    s.shown = s.spots.empty() ? SIZE_MAX : s.spots.size() - 1;
    s.tour = Tour{};
}

// ---- (fly)

void stand(State& s) { std::fill(std::begin(s.speed), std::end(s.speed), 0.0); }

void enter(State& s, uintptr_t director) {
    const uintptr_t before = director + BEFORE;
    const Look look = look_of(before);
    Spot at{};
    for (size_t i = 0; i < 2; ++i) at[i] = get<float>(before + PLACE + 4 * i) + CELL * get<int16_t>(before + PLACE + 12 + 2 * i);
    at[Z] = get<float>(before + PLACE + 8);
    at[HEADING] = look.heading;
    at[PITCH] = look.pitch;
    at[VIEW] = get<float>(before + FIELD);
    if (!std::all_of(at.begin(), at.end(), [](double v) { return std::isfinite(v); })) return;
    s.director = director;
    s.look = look;
    s.at = at;
    s.tour = Tour{};
    s.flying = true;
    stand(s);
    input::flies(true);
    title<void(uintptr_t, int32_t, int32_t)>(ON)(director, 0, 0);
    say(std::format("in, at {:.1f} {:.1f} {:.1f}", at[X], at[Y], at[Z]));
}

// ---- (fire of world)

// (How often eye opened in sky.)
std::atomic<uint32_t> g_opened{0};
std::atomic<uintptr_t> g_clocks{0};

struct Keeper {
    bool lies = false;   // the title's pause is the camera's
    bool sure = false;   // the camera goes on with it
    bool embers = false; // it does not: the world is slowed to nothing in its place
    bool stone = false;  // the slot has the camera's pace
    float theirs = 1.0f, ours = 1.0f;
    uint32_t opened = 0, blind = 0, together = 0;
};

// (Before old tribe counts: lie down or stand up, stone up or down. True: hands go back to it after the count.)
bool keep_fire(Keeper& k) {
    const auto on = [](uintptr_t at) { return get<uint8_t>(g_base + at) != 0; };
    input::World w = input::world();
    if (!w.still && w.pace >= 1.0f && !k.lies && !k.stone) return false;
    const bool menu = on(MENU_ASKED) || on(TRIBE_LIES);
    const uint32_t opened = g_opened.load(std::memory_order_relaxed);
    const bool sees = opened != k.opened;
    k.opened = opened;
    k.blind = sees || menu ? 0 : k.blind + 1;
    if (k.lies && sees && !k.sure && ++k.together >= SURE) {
        k.sure = true;
        say("the world stands, the camera goes on");
    }
    if (k.lies && !k.sure && k.blind > BLIND) {
        k.embers = true;
        say("the camera stands still with the title's pause: the world is slowed to nothing in its place");
    }
    // (No eye, no hunter: a load. Fire burns as it wants.)
    if (k.blind > GONE || get<uintptr_t>(g_base + HUNTER) == 0) {
        input::world_free();
        w = input::World{};
    }
    bool up = false;
    const bool down = w.still && !k.embers && !menu;
    if (down && !k.lies && !on(LIES)) {
        input::holds(true);
        title<void()>(LIE_DOWN)();
        k.lies = true;
        k.blind = k.together = 0;
    } else if (!down && k.lies) {
        title<void()>(STAND_UP)();
        k.lies = false;
        up = true;
    }
    const float pace = w.still && k.embers ? EMBERS : w.pace;
    const float now = get<float>(g_base + SLOW_STONE);
    if (!k.stone || now != k.ours) k.theirs = now;
    if (pace < 1.0f) {
        k.ours = (std::min)(k.theirs, pace);
        put<float>(g_base + SLOW_STONE, k.ours);
        k.stone = true;
    } else if (k.stone) {
        put<float>(g_base + SLOW_STONE, k.theirs);
        k.stone = false;
    }
    return up;
}

void clocks() {
    static Keeper keeper;
    const bool up = keep_fire(keeper);
    reinterpret_cast<void (*)()>(g_clocks.load(std::memory_order_relaxed))();
    if (up) input::holds(false);
}

void leave(State& s, const char* why) {
    title<void(uintptr_t, int32_t, int32_t)>(OFF)(s.director, 0, 0);
    focus_back(s);
    s.flying = false;
    s.tour = Tour{};
    input::flies(false);
    say(std::string("out") + why);
}

void fly(State& s, const input::Asked& a, double turn, double tilt, double step) {
    s.at[HEADING] = wrapped(s.at[HEADING] + turn);
    s.at[PITCH] = std::clamp(s.at[PITCH] + tilt, -STEEPEST, STEEPEST);
    if (a.wider != 0.0f) s.at[VIEW] = std::clamp(s.at[VIEW] + a.wider * ZOOM * step, NARROWEST, WIDEST);
    const Rows r = rows_of(s.at);
    const double nearer = 1.0 - std::exp(-step / EASE);
    for (size_t i = 0; i < 3; ++i) {
        const double wanted = (r.ahead[i] * a.ahead + r.right[i] * a.right + (i == Z ? a.up : 0.0f)) * SPEED * a.pace;
        s.speed[i] += (wanted - s.speed[i]) * nearer;
        s.at[i] += s.speed[i] * step;
    }
    s.at[X] = std::clamp(s.at[X], -WORLD, WORLD);
    s.at[Y] = std::clamp(s.at[Y], -WORLD, WORLD);
    s.at[Z] = std::clamp(s.at[Z], LOWEST, HIGHEST);
}

void spots_asked(State& s, uint32_t pressed) {
    if (pressed & input::KEEP) {
        if (s.spots.size() < MOST_SPOTS) {
            s.spots.push_back(within(s.at));
            s.shown = s.spots.size() - 1;
            keep_spots(s.spots);
            say(std::format("spot {} kept: {:.1f} {:.1f} {:.1f}", s.spots.size(), s.at[X], s.at[Y], s.at[Z]));
        } else {
            say("no room for another spot");
        }
    }
    if (pressed & input::NEXT) {
        if (s.spots.empty()) {
            say("no spot is kept yet");
        } else {
            // (SIZE_MAX + 1 is first.)
            s.shown = (s.shown + 1) % s.spots.size();
            s.at = s.spots[s.shown];
            stand(s);
            say(std::format("at spot {} of {}", s.shown + 1, s.spots.size()));
        }
    }
    if ((pressed & input::DROP) && s.shown < s.spots.size()) {
        say(std::format("spot {} dropped", s.shown + 1));
        s.spots.erase(s.spots.begin() + ptrdiff_t(s.shown));
        // (Next is now where this was.)
        s.shown -= 1;
        keep_spots(s.spots);
    }
}

// (Before the eye moves. Waits for a calm hunter, walks, stops if a hand grabs the rope.)
void trial_step(State& s, uintptr_t director, double passed, bool cutscene, uint32_t pressed) {
    Trial& t = g_trial;
    if (t.rounds == 0 || t.over) return;
    if (t.walking) {
        if (!s.flying || (pressed & (input::IN_OR_OUT | input::TOUR))) {
            t.walking = false;
            t.over = true;
            return say("the measured tour is stopped; nothing is written");
        }
        if (s.tour.on()) return;
        if (t.frames.size() <= t.rounds) {
            s.tour = tour_of(s.spots);
            return;
        }
        t.walking = false;
        t.over = true;
        const double length = tour_of(s.spots).length;
        leave(s, "");
        try {
            std::thread([t = std::move(t), spots = s.spots.size(), length] { write_trial(t, spots, length); }).detach();
        } catch (const std::system_error&) {
            hle::log(Level::Warn, TARGET, "free camera: the measured tour was not written, no thread for it");
        }
        t.rounds = 0;
        return;
    }
    t.calm = !s.flying && !cutscene && hle::input::whereabouts::now().there ? t.calm + passed : 0.0;
    if (t.calm < CALM) return;
    if (s.spots.size() < 2) {
        t.over = true;
        return say("the measured tour needs two spots or more, kept with the free camera");
    }
    enter(s, director);
    if (!s.flying) return;
    t.walking = true;
    s.tour = tour_of(s.spots);
    say(std::format("the measured tour: once to load what it shows, then {} counted, {:.0f} s each", t.rounds, s.tour.when.back() + TOUR_WAIT));
}

// (The nothing, now ours.)
void update(uintptr_t director) {
    State& s = g_state;
    const input::Asked asked = input::asked();
    const Clock::time_point now = Clock::now();
    double passed = s.last == Clock::time_point{} ? 0.0 : std::chrono::duration<double>(now - s.last).count();
    // (Long sleep: menu or load. Not a step.)
    if (passed > 1.0) {
        passed = 0.0;
        if (s.tour.on()) ++s.tour.gaps;
    }
    s.last = now;
    // (Old tribe made new eyes. Drop the old one.)
    if (s.flying && s.director != director) {
        focus_back(s);
        s.flying = false;
        s.tour = Tour{};
        input::flies(false);
    }
    const bool cutscene = hle::input::skipgate::cutscene();
    if (s.flying && cutscene) leave(s, ": a cutscene begins");
    trial_step(s, director, passed, cutscene, asked.pressed);
    if (asked.pressed & input::IN_OR_OUT) {
        if (s.flying) leave(s, "");
        else if (!cutscene) enter(s, director);
    }
    if (!s.flying) return g_far ? fetch_him(g_left, passed) : void();
    g_opened.fetch_add(1, std::memory_order_relaxed);

    double turn = 0.0, tilt = 0.0;
    if (const Look look = look_of(director + BEFORE); std::isfinite(look.heading) && std::isfinite(look.pitch)) {
        turn = wrapped(look.heading - s.look.heading);
        tilt = look.pitch - s.look.pitch;
        s.look = look;
    }
    if (!asked.alone) {
        // (Learn if hunter likes up to be down.)
        if (std::abs(asked.look_y) > 0.5f && std::abs(tilt) > 0.05) s.upside_down = (tilt > 0.0) != (asked.look_y > 0.0f);
    } else {
        const hle::input::look::EyeTurn mouse = hle::input::look::eye_turn();
        const double breath = (std::min)(passed, 0.1), x = asked.look_x, y = s.upside_down ? -asked.look_y : asked.look_y;
        turn = mouse.left * DEGREES - x * std::abs(x) * STICK_TURN * breath;
        tilt = mouse.up * DEGREES + y * std::abs(y) * STICK_TILT * breath;
    }
    if (asked.pressed & input::TOUR) {
        if (s.tour.on()) {
            s.tour = Tour{};
            s.at[HEADING] = wrapped(s.at[HEADING]);
            say("the tour is stopped");
        } else if (s.spots.size() < 2) {
            say("a tour needs two spots or more");
        } else {
            s.tour = tour_of(s.spots);
            stand(s);
            say(std::format("a tour through {} spots, {:.0f} m in {:.1f} s", s.spots.size(), s.tour.length, s.tour.when.back()));
        }
    }
    if (s.tour.on()) {
        tour_step(s, passed);
    } else {
        fly(s, asked, turn, tilt, (std::min)(passed, 0.1));
        spots_asked(s, asked.pressed);
    }
    if (g_far) world_here(s, passed);
    // (Hands not still, so eye not wander.)
    if (const auto manager = get<uintptr_t>(g_base + MANAGER); manager != 0) put<uint32_t>(manager + SINCE_INPUT, 0);
    show(director, s.at);
}

}  // namespace

void install(uintptr_t base, const fs::path& file, const fs::path& leaves) {
    const std::string wanted = hle::env_trimmed("VICIOUS_FREE_CAMERA").value_or("");
    const std::string rounds = hle::env_trimmed("VICIOUS_SCENE_RUN").value_or("");
    uint32_t n = 0;
    std::from_chars(rounds.data(), rounds.data() + rounds.size(), n);
    if (wanted == "0" && n == 0) return;
    g_leaves = leaves.is_absolute() ? leaves : file.parent_path() / "scenes";
    constexpr uint8_t ON_IS[] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x85, 0xD2,
                                 0x75, 0x15, 0xC7, 0x81, 0x58, 0x02, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00};
    constexpr uint8_t OFF_IS[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x85,
                                  0xD2, 0x75, 0x17, 0xC7, 0x81, 0x58, 0x02, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00};
    constexpr uint8_t EMPTY_IS[] = {0xC3}, UPDATE_IS[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x38, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x20, 0x48, 0x89, 0xCE, 0x48},
                      ASKS_OWN_IS[] = {0x48, 0x8B, 0x06, 0x48, 0x8D, 0x0D, 0x5E, 0x4D, 0xC5, 0xFA, 0x48, 0x8B, 0x40, 0x60, 0x48, 0x39},
                      TAKEN_IS[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0xC5, 0xF8, 0x29, 0x74, 0x24};
    constexpr uint8_t FOCUS_ON_IS[] = {0xC7, 0x05, 0xB6, 0x6F, 0x3F, 0x08, 0x02, 0x00, 0x00, 0x00, 0xC5, 0xF8, 0x28, 0x01, 0xC5, 0xF8},
                      FOCUS_OFF_IS[] = {0xC7, 0x05, 0x16, 0x1A, 0x2D, 0x05, 0x00, 0x00, 0x00, 0x00, 0xC3};
    const auto entry = [&](uintptr_t at) { return get<uintptr_t>(base + TABLE + at) - base; };
    if (entry(AT_ON) != ON || entry(AT_OFF) != OFF || entry(AT_OWN) != EMPTY || entry(AT_TAKEN) != TAKEN || !place::same(base + ON, ON_IS) ||
        !place::same(base + OFF, OFF_IS) || !place::same(base + EMPTY, EMPTY_IS) || !place::same(base + UPDATE, UPDATE_IS) ||
        !place::same(base + ASKS_OWN, ASKS_OWN_IS) || !place::same(base + TAKEN, TAKEN_IS))
        return hle::log(Level::Warn, TARGET, "free camera: the title's code is another one here; nothing placed");
    const auto marked = [&](const Word& word) { return get<uint64_t>(base + word.at + word.mark_at) == word.mark; };
    const bool far_known = place::same(base + FOCUS_ON, FOCUS_ON_IS) && place::same(base + FOCUS_OFF, FOCUS_OFF_IS) && marked(WHO) && marked(HOLD) &&
                           marked(SHOW) && marked(RIDES) && marked(GROUND) && get<uint32_t>(base + BODY + BODY_MARK_AT) == BODY_MARK;
    g_base = base;
    g_far = wanted != "near" && far_known;
    if (g_far) hle::input::whereabouts::install(base);
    g_file = file;
    g_state.spots = read_spots(file);

    uint8_t theirs[8], ours[8];
    const uintptr_t was = base + EMPTY, now = reinterpret_cast<uintptr_t>(&update);
    std::memcpy(theirs, &was, sizeof theirs);
    std::memcpy(ours, &now, sizeof ours);
    if (const std::string why = place::patch(base + TABLE + AT_OWN, theirs, ours); !why.empty())
        return hle::log(Level::Warn, TARGET, "free camera: not placed: " + why);
    // (Three pushes, room, two bags.)
    constexpr uint8_t CLOCKS_IS[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x70, 0xC5, 0x78, 0x29, 0x4C, 0x24, 0x60, 0xC5, 0x78, 0x29, 0x44, 0x24, 0x50};
    constexpr uint8_t LIE_DOWN_IS[] = {0xC6, 0x05, 0x23, 0xF8, 0x21, 0x05, 0x01, 0xC6, 0x05, 0x1D, 0xF8, 0x21, 0x05, 0x00, 0xC3},
                      STAND_UP_IS[] = {0xC6, 0x05, 0x13, 0xF8, 0x21, 0x05, 0x00, 0xC6, 0x05, 0x0D, 0xF8, 0x21, 0x05, 0x01, 0xC3};
    std::string slow = "the title's code is another one here";
    if (place::same(base + LIE_DOWN, LIE_DOWN_IS) && place::same(base + STAND_UP, STAND_UP_IS)) slow = place::detour(base + CLOCKS, CLOCKS_IS, &clocks, g_clocks);
    if (!slow.empty()) hle::log(Level::Warn, TARGET, "free camera: the world cannot be slowed: " + slow);
    input::there(slow.empty());
    if (n != 0) {
        hle::input::whereabouts::install(base);
        g_trial.rounds = (std::min)(n, MOST_ROUNDS);
    }
    say(std::format("F4 goes in and out; {} spots kept{}", g_state.spots.size(),
                    g_far            ? "; far from the player the world loads around the camera"
                    : wanted != "near" ? "; the world loads around the player, the place for it is not the known one"
                                       : ""));
}

}  // namespace vicious::app::freecamera
