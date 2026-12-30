// Eye in the skull. Title nails it at one height; skull walks on without it.
// (Last word on where eye hangs: 0x420c260, sleeve 0x65b5fd8. We speak after it.)
// (Seeing at eye + 0x20: side, ahead, up, place; place is rest of 32 plus cave square.)
// VICIOUS_FIRST_PERSON_HEAD  25 50 75 100: how much eye goes with skull. On own feet, bow not drawn.
// VICIOUS_FIRST_PERSON_FEEL  25 50 75 100: on a beast or boat, head swings as beast turns, stops, jumps, hits.
// VICIOUS_FIRST_PERSON_LOOK  1: on a beast neck bends as far as on own feet, near enough.
// VICIOUS_FIRST_PERSON_SHARP 1: what hands hold stays sharp.
// VICIOUS_FIRST_PERSON_SEAT  1: on a beast eye sits by its kind, and by its breed as hands put it (four keys, a thumb each press).
#include "app/firstcamera.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "app/firstperson.h"
#include "app/place.h"
#include "hle/common.h"
#include "hle/input/input.h"

namespace vicious::app::firstcamera {

namespace {

using hle::Level;
using Clock = std::chrono::steady_clock;
constexpr const char* TARGET = "vicious::firstperson";

constexpr uintptr_t LAST = 0x420'C260;
constexpr uint8_t LAST_IS[] = {0x56, 0x53, 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00};
// (Hunter. His hide's sleeves: has bones? which bones? Then bone's number, bones as they stand, one bone's spot.)
constexpr uintptr_t HUNTER = 0xAB5'6E38, BONE = 0x6'E840, STANDS = 0x4E2'58A0, SPOT = 0x4FB'4F10;
constexpr size_t HAS_BONES = 0x288, BONES = 0xA8;
constexpr uint8_t BONE_IS[] = {0x56, 0x48, 0x83, 0xEC, 0x30, 0x44, 0x89, 0xC0}, STANDS_IS[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE},
                  SPOT_IS[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x68};
constexpr uint32_t SKULL = 0x34C5'3E77;
// (In eye: seeing. In hunter: his own side, ahead, up.)
constexpr size_t SEEING = 0x20, BODY = 0x40, STANDS_AT = 0x70;
// (What eye saw, carried to the wall where all look: carrier, wall, and on it how far eye is sharp.)
constexpr uintptr_t CARRY = 0x53A'F8B0, WALL = 0xA02'CF40;
constexpr uint8_t CARRY_IS[] = {0x48, 0x83, 0xEC, 0x78, 0xC5, 0x78, 0x29, 0x64, 0x24, 0x60};
constexpr size_t SHARP_AT = 0x74;
// (Neck stops here: chin and crown on the look, in turns of the round.)
constexpr uintptr_t STOPS = 0x8F'3A30;
constexpr uint8_t STOPS_IS[] = {0x56, 0x48, 0x83, 0xEC, 0x30};
constexpr size_t CHIN = 0x1C20, CROWN = 0x1C24;
// (How long this breath of the world was.)
constexpr uintptr_t BREATH = 0xABB'EF4C;
constexpr double CELL = 32.0, DEGREES = 57.295779513082320877;

using Three = std::array<double, 3>;
Three operator+(const Three& a, const Three& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Three operator-(const Three& a, const Three& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Three operator*(const Three& a, double by) { return {a[0] * by, a[1] * by, a[2] * by}; }
double dot(const Three& a, const Three& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

struct Rows {
    Three side, ahead, up;
    Three in(const Three& v) const { return {dot(v, side), dot(v, ahead), dot(v, up)}; }
    Three out(const Three& v) const { return side * v[0] + ahead * v[1] + up * v[2]; }
};

uintptr_t g_base = 0, g_last = 0, g_carry = 0, g_stops = 0;
double g_head = 0.0, g_feel = 0.0;
bool g_seat = false;

template <class T>
T read(uintptr_t at) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(at), sizeof v);
    return v;
}
template <class T>
void write(uintptr_t at, T v) {
    std::memcpy(reinterpret_cast<void*>(at), &v, sizeof v);
}
template <class F>
F* title(uintptr_t rva) {
    return reinterpret_cast<F*>(g_base + rva);
}
Three three(uintptr_t at) {
    const auto f = read<std::array<float, 3>>(at);
    return {f[0], f[1], f[2]};
}
Rows rows(uintptr_t at) { return {three(at), three(at + 0x10), three(at + 0x20)}; }
bool sane(const Three& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

// (Eye's spot, whole.)
Three whole(uintptr_t at) {
    Three p = three(at);
    for (size_t i = 0; i < 2; ++i) p[i] += CELL * read<int16_t>(at + 12 + 2 * i);
    return p;
}
Three spot(uintptr_t eye) { return whole(eye + SEEING + 0x30); }
// (A step to the side of it. Cave square stays: rest may run a little over, title adds both anyway.)
void step(uintptr_t eye, const Three& by) {
    for (size_t i = 0; i < 3; ++i) write<float>(eye + SEEING + 0x30 + 4 * i, float(read<float>(eye + SEEING + 0x30 + 4 * i) + by[i]));
}

// ---- (skull)

// (Eye sits a bit over the neck bone; bowed, it slides ahead so hole in neck is behind it.)
constexpr double OVER = 0.09, BOWED = 0.18, BOW_FROM = 20.0, BOW_OVER = 60.0;
// (Slow as skull bobs. Farther than this: not his skull, or he tumbles; then eye goes home.)
constexpr double PULL = 8.0, FARTHEST = 0.60;

Three wanted(const Three& skull, const Rows& body, double down) {
    const double bow = std::clamp((down - BOW_FROM) / BOW_OVER, 0.0, 1.0);
    return skull + body.ahead * (BOWED * bow) + body.up * (OVER * (1.0 - bow / 2));
}

std::optional<Three> skull_of(uintptr_t hunter) {
    const auto hide = read<uintptr_t>(hunter);
    const auto sleeve = [&](size_t at) { return read<uintptr_t>(hide + at); };
    if ((reinterpret_cast<uint32_t (*)(uintptr_t)>(sleeve(HAS_BONES))(hunter) & 0xFF) == 0) return std::nullopt;
    const uintptr_t bones = reinterpret_cast<uintptr_t (*)(uintptr_t)>(sleeve(BONES))(hunter);
    if (bones == 0) return std::nullopt;
    struct {
        uint8_t there;
        int32_t number;
    } bone{};
    title<void(uintptr_t, void*, uint32_t)>(BONE)(bones, &bone, SKULL);
    const uintptr_t stands = bone.there && bone.number >= 0 ? title<uintptr_t(uintptr_t)>(STANDS)(hunter) : 0;
    if (stands == 0) return std::nullopt;
    alignas(16) float at[4]{};
    title<void(uintptr_t, float*, int32_t)>(SPOT)(stands, at, bone.number);
    const Three p{at[0], at[1], at[2]};
    return sane(p) ? std::optional(p) : std::nullopt;
}

// (How far eye is off its nail, in hunter's own sides.)
struct Off {
    Three at{};
    void towards(const Three& to, double seconds, double pull) { at = at + (to - at) * (1.0 - std::exp(-pull * seconds)); }
};
Off g_off, g_sat;

void with_skull(uintptr_t eye, uintptr_t hunter, bool afoot, double seconds) {
    const Rows body = rows(hunter + BODY);
    Three to{};
    if (afoot && !hle::input::look::aim_held())
        if (const auto skull = skull_of(hunter)) {
            const double ahead_up = std::clamp(three(eye + SEEING + 0x10)[2], -1.0, 1.0);
            const Three d = wanted(*skull, body, -std::asin(ahead_up) * DEGREES) - spot(eye);
            if (sane(d) && dot(d, d) <= FARTHEST * FARTHEST) to = body.in(d);
        }
    g_off.towards(to, seconds, PULL);
    const Three by = body.out(g_off.at) * g_head;
    if (sane(by)) step(eye, by);
}

// ---- (seat)

// (Thumbs: ahead, up. No more than MOST off the nail, whoever asks.)
struct Seat {
    int ahead = 0, up = 0;
    bool operator==(const Seat&) const = default;
};
constexpr int MOST = 25;
constexpr double SEAT_PULL = 1.0 / 0.09;
constexpr double KEEP_AFTER = 1.5;

std::map<uint32_t, Seat> g_seats;
std::filesystem::path g_kept_in;
// (Hands moved a seat: keep it once they rest.)
double g_unkept = -1.0;

struct Metres {
    double ahead, up;
};
Metres by_kind(uint8_t kind) {
    switch (kind) {
        case 2: return {0.0, 0.075};
        case 7: return {0.025, 0.075};
        case 9:
        case 10:
        case 11: return {0.020, 0.050};
        default: return {0.0, 0.0};
    }
}
Metres seat_at(uint8_t kind, const Seat& s) {
    const Metres k = by_kind(kind);
    const auto most = [](double v) { return std::clamp(v, -MOST / 100.0, MOST / 100.0); };
    return {most(k.ahead + s.ahead / 100.0), most(k.up + s.up / 100.0)};
}

std::map<uint32_t, Seat> read_seats(std::istream& in) {
    std::map<uint32_t, Seat> out;
    for (std::string line; std::getline(in, line);) {
        unsigned breed = 0;
        Seat s;
        if (std::sscanf(line.c_str(), "%x %d %d", &breed, &s.ahead, &s.up) != 3 || breed == 0) continue;
        out[breed] = {std::clamp(s.ahead, -MOST, MOST), std::clamp(s.up, -MOST, MOST)};
    }
    return out;
}
std::string write_seats(const std::map<uint32_t, Seat>& seats) {
    std::string out;
    for (const auto& [breed, s] : seats)
        if (!(s == Seat{})) out += std::format("{:08x} {} {}\n", breed, s.ahead, s.up);
    return out;
}
// (Beside the frame, not in it. Whole new leaf first, then swapped.)
void keep(std::string text) {
    std::thread([text = std::move(text), to = g_kept_in] {
        static std::mutex one;
        std::lock_guard g(one);
        std::error_code e;
        const auto fresh = std::filesystem::path(to).concat(".new");
        {
            std::ofstream f(fresh, std::ios::binary | std::ios::trunc);
            f << "# vehicle model, centimetres forward, centimetres up\n" << text;
            if (!f.flush()) return hle::log(Level::Warn, TARGET, "first person: the seats were not kept");
        }
        std::filesystem::rename(fresh, to, e);
        if (e) hle::log(Level::Warn, TARGET, "first person: the seats were not kept: " + e.message());
    }).detach();
}

void on_beast(uintptr_t eye, uintptr_t hunter, const hle::input::whereabouts::Now& where, double seconds) {
    const bool rides = where.there && where.ride != hle::input::whereabouts::Ride::None;
    const auto moves = hle::input::bindings::seat_moves();
    if (rides && where.breed != 0 && (moves.ahead != 0 || moves.up != 0)) {
        Seat& s = g_seats[where.breed];
        s = {std::clamp(s.ahead + moves.ahead, -MOST, MOST), std::clamp(s.up + moves.up, -MOST, MOST)};
        g_unkept = 0.0;
    }
    if (g_unkept >= 0.0 && (g_unkept += seconds) > KEEP_AFTER) {
        g_unkept = -1.0;
        keep(write_seats(g_seats));
    }
    Three to{};
    if (rides) {
        const auto s = g_seats.find(where.breed);
        const Metres m = seat_at(where.kind, s == g_seats.end() ? Seat{} : s->second);
        to = {0.0, m.ahead, m.up};
    }
    g_sat.towards(to, seconds, SEAT_PULL);
    const Three by = rows(hunter + BODY).out(g_sat.at);
    if (sane(by)) step(eye, by);
}

// ---- (hands)

// (Nearer than own nose: eye looks at what hand holds, or at nothing. Then sharp out to FAR_OFF.)
constexpr float NOSE = 0.19f, FAR_OFF = 20.0f;
bool too_near(float sharp) { return sharp > 0.0f && sharp < NOSE; }

// (In a tale the teller's eye rules.)
bool ours_now() { return firstperson::on() && !hle::input::skipgate::cutscene(); }

void carry(uintptr_t to, uintptr_t from) {
    reinterpret_cast<void (*)(uintptr_t, uintptr_t)>(g_carry)(to, from);
    if (to != g_base + WALL || !too_near(read<float>(to + SHARP_AT)) || !ours_now()) return;
    write<float>(to + SHARP_AT, FAR_OFF);
    static bool said = false;
    if (!said) hle::log(Level::Info, TARGET, "first person: something held was too near for the focus; kept sharp");
    said = true;
}

// ---- (neck)

constexpr float DOWN = float(-70.0 / DEGREES), UP = float(60.0 / DEGREES);

// (Stops set aside for this one bend, then put back: title made them, title reads them again.)
void stops(uintptr_t look, float* bend, uint32_t loose) {
    const auto original = reinterpret_cast<void (*)(uintptr_t, float*, uint32_t)>(g_stops);
    if (!ours_now()) return original(look, bend, loose);
    const auto where = hle::input::whereabouts::now();
    const float chin = read<float>(look + CHIN), crown = read<float>(look + CROWN);
    if (!where.there || where.ride == hle::input::whereabouts::Ride::None || !(chin < 0.0f && crown > 0.0f)) return original(look, bend, loose);
    write<float>(look + CHIN, (std::min)(chin, DOWN));
    write<float>(look + CROWN, (std::max)(crown, UP));
    original(look, bend, loose);
    write<float>(look + CHIN, chin);
    write<float>(look + CROWN, crown);
}

// ---- (feel)

// (Turn: eye goes ahead into it. Stop: nod. Bend: lean out. Bump: sink. Hit: jerk.)
constexpr double INTO_TURN = 12.0, INTO_DRIFT = 0.72, MOST_INTO = 28.0, NOD = 1.5, NOD_STEP = 0.018, LEAN = 0.5, BUMP_STEP = 0.010, HIT = 3.5;
constexpr double MOST_TILT = 5.5, MOST_STEP = 0.040, WIDER = 6.0, WIDE_FROM = 15.0, WIDE_FULL = 70.0;
constexpr double G = 9.81, LEAPT = 12.0;
// (Hit is this many times own weight in one breath.)
constexpr double HIT_FROM = 3.0;

double smooth(double from, double to, double v) {
    const double t = std::clamp((v - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}
double left_in(double seconds, double time) { return std::exp(-seconds / time); }
// (Turned about `axis`, left hand round it when seen from its tip.)
Three turned(const Three& v, const Three& axis, double degrees) {
    const double c = std::cos(degrees / DEGREES), s = std::sin(degrees / DEGREES), d = dot(axis, v) * (1.0 - c);
    const Three x{axis[1] * v[2] - axis[2] * v[1], axis[2] * v[0] - axis[0] * v[2], axis[0] * v[1] - axis[1] * v[0]};
    return v * c + x * s + axis * d;
}

struct Pose {
    // (Round: to the left, up, to the right. Step: ahead, up. Wider.)
    double into = 0.0, nod = 0.0, lean = 0.0, ahead = 0.0, up = 0.0, wider = 0.0;
};
struct Feel {
    int seen = 0;
    Three place{}, ahead{}, speed{}, push{};
    double breath_before = 0.0, turning = 0.0, into = 0.0, hit_nod = 0.0, hit_lean = 0.0;

    // (`breath`: how far world goes on now. Beast may still stand where last breath left it: both speeds kept, the one that has run smoother is believed.)
    std::array<Three, 2> runs{};
    std::array<double, 2> rough{};
    Pose go(const Rows& body, const Three& at, double breath) {
        if (!(breath > 1e-4)) return now(body);
        const Three moved = at - place;
        if (seen != 0 && dot(moved, moved) > LEAPT * LEAPT) *this = {};
        if (seen++ == 0) {
            place = at;
            ahead = body.ahead;
            breath_before = breath;
            return {};
        }
        const std::array<Three, 2> fresh{moved * (1.0 / breath), moved * (1.0 / breath_before)};
        std::array<Three, 2> jump{};
        for (size_t k = 0; k < 2 && seen > 2; ++k) {
            jump[k] = fresh[k] - runs[k];
            rough[k] = rough[k] * left_in(breath, 1.0) + (std::min)(dot(jump[k], jump[k]), 1.0);
        }
        runs = fresh;
        const size_t k = rough[1] < rough[0] ? 1 : 0;
        const Three raw = jump[k] * (1.0 / breath);
        speed = fresh[k];
        const double turn = std::atan2(ahead[0] * body.ahead[1] - ahead[1] * body.ahead[0], ahead[0] * body.ahead[0] + ahead[1] * body.ahead[1]) / breath;
        place = at;
        ahead = body.ahead;
        breath_before = breath;

        const double size = std::sqrt(dot(raw, raw)) / G;
        hit_nod *= left_in(breath, 0.12);
        hit_lean *= left_in(breath, 0.12);
        if (size > HIT_FROM) {
            const double jerk = (std::min)(HIT, size - HIT_FROM);
            const Three way = body.in(raw * (1.0 / (size * G)));
            if (jerk * std::abs(way[1]) > std::abs(hit_nod)) hit_nod = jerk * way[1];
            if (jerk * std::abs(way[0]) > std::abs(hit_lean)) hit_lean = jerk * way[0];
        }
        const Three calm = raw * (size > HIT_FROM ? HIT_FROM / size : 1.0);
        push = push + (calm - push) * (1.0 - left_in(breath, 0.12));
        turning += (turn - turning) * (1.0 - left_in(breath, 0.10));

        double to = 0.0;
        const double on = dot(speed, body.ahead);
        if (on > 2.0) {
            const double drift = std::atan2(ahead[0] * speed[1] - ahead[1] * speed[0], ahead[0] * speed[0] + ahead[1] * speed[1]) * DEGREES;
            to = std::clamp(INTO_TURN * turning + INTO_DRIFT * drift * smooth(4.0, 10.0, on), -MOST_INTO, MOST_INTO) * smooth(2.0, 8.0, on);
        }
        into += (to - into) * (1.0 - left_in(breath, 0.25));
        return now(body);
    }
    Pose now(const Rows& body) const {
        const Three g = body.in(push * (1.0 / G));
        Pose p;
        p.into = into;
        p.nod = NOD * g[1] + hit_nod;
        p.lean = -LEAN * g[0] - hit_lean;
        if (const double tilt = std::hypot(p.nod, p.lean); tilt > MOST_TILT) {
            p.nod *= MOST_TILT / tilt;
            p.lean *= MOST_TILT / tilt;
        }
        p.ahead = -NOD_STEP * g[1];
        p.up = -BUMP_STEP * g[2];
        if (const double reach = std::hypot(p.ahead, p.up); reach > MOST_STEP) {
            p.ahead *= MOST_STEP / reach;
            p.up *= MOST_STEP / reach;
        }
        p.wider = WIDER * smooth(WIDE_FROM, WIDE_FULL, std::sqrt(dot(speed, speed)));
        return p;
    }
};
Feel g_ride;
// (0: hands look about or aim, head is theirs. 1: head is beast's.)
double g_loose = 0.0;

Three unit(const Three& v) { return v * (1.0 / std::sqrt((std::max)(dot(v, v), 1e-12))); }

void pose(uintptr_t eye, const Rows& body, const Pose& p, double much) {
    const uintptr_t at = eye + SEEING;
    Rows r = rows(at);
    r.side = turned(r.side, body.up, p.into * much);
    r.ahead = turned(r.ahead, body.up, p.into * much);
    r.up = turned(r.up, body.up, p.into * much);
    r.ahead = turned(r.ahead, r.side, p.nod * much);
    r.up = turned(r.up, r.side, p.nod * much);
    r.side = unit(turned(r.side, r.ahead, p.lean * much));
    r.up = unit(turned(r.up, r.ahead, p.lean * much));
    r.ahead = unit(r.ahead);
    const Three by = (body.ahead * p.ahead + body.up * p.up) * much;
    if (!sane(r.side) || !sane(r.ahead) || !sane(r.up) || !sane(by)) return;
    const Three all[3] = {r.side, r.ahead, r.up};
    for (size_t row = 0; row < 3; ++row)
        for (size_t i = 0; i < 3; ++i) write<float>(at + 0x10 * row + 4 * i, float(all[row][i]));
    step(eye, by);
    const float wide = read<float>(at + 0x50);
    if (wide > 1.0f && wide < 100.0f) write<float>(at + 0x50, wide + float(p.wider * much));
}

void with_beast(uintptr_t eye, uintptr_t hunter, const hle::input::whereabouts::Now& where, double seconds) {
    using hle::input::whereabouts::Ride;
    if (!where.there || (where.ride != Ride::Land && where.ride != Ride::Boat)) {
        g_ride = {};
        g_loose = 0.0;
        return;
    }
    const Rows body = rows(hunter + BODY);
    const Pose p = g_ride.go(body, whole(hunter + STANDS_AT), read<float>(g_base + BREATH));
    const double off = std::acos(std::clamp(dot(unit(three(eye + SEEING + 0x10)), body.ahead), -1.0, 1.0)) * DEGREES;
    const double to = hle::input::look::aim_held() ? 0.0 : 1.0 - smooth(20.0, 45.0, off);
    g_loose += (to - g_loose) * (1.0 - left_in(seconds, 0.20));
    if (g_loose > 1e-3) pose(eye, body, p, g_loose * g_feel);
}

// ----

uint32_t last(uintptr_t eye) {
    const uint32_t told = reinterpret_cast<uint32_t (*)(uintptr_t)>(g_last)(eye);
    if (!ours_now()) return told;
    static Clock::time_point before{};
    const auto now = Clock::now();
    double seconds = std::chrono::duration<double>(now - before).count();
    before = now;
    // (Eye was elsewhere: forget.)
    if (seconds > 0.35) {
        g_off = g_sat = {};
        g_ride = {};
        g_loose = 0.0;
        seconds = 0.0;
    }
    const auto hunter = read<uintptr_t>(g_base + HUNTER);
    if (hunter == 0) return told;
    const auto where = hle::input::whereabouts::now();
    if (g_head > 0.0) with_skull(eye, hunter, where.there && where.ride == hle::input::whereabouts::Ride::None, seconds);
    // (Feel first: it reads where the nail is.)
    if (g_feel > 0.0) with_beast(eye, hunter, where, seconds);
    if (g_seat) on_beast(eye, hunter, where, seconds);
    return told;
}

double share(const char* name) {
    const auto s = hle::env_trimmed(name);
    const double v = s ? std::strtod(s->c_str(), nullptr) : 0.0;
    return std::isfinite(v) ? std::clamp(v, 0.0, 100.0) / 100.0 : 0.0;
}

}  // namespace

void install(uintptr_t base, const std::filesystem::path& seats) {
    g_head = share("VICIOUS_FIRST_PERSON_HEAD");
    g_feel = share("VICIOUS_FIRST_PERSON_FEEL");
    g_seat = hle::env_trimmed("VICIOUS_FIRST_PERSON_SEAT") == "1";
    g_base = base;
    if (g_head > 0.0 && (!place::same(base + BONE, BONE_IS) || !place::same(base + STANDS, STANDS_IS) || !place::same(base + SPOT, SPOT_IS))) {
        hle::log(Level::Warn, TARGET, "first person: the camera does not follow the head: other code there");
        g_head = 0.0;
    }
    if (hle::env_trimmed("VICIOUS_FIRST_PERSON_SHARP") == "1") {
        const std::string e = place::detour(base + CARRY, CARRY_IS, &carry, g_carry);
        hle::log(e.empty() ? Level::Info : Level::Warn, TARGET, e.empty() ? "first person: what is held stays sharp" : "first person: what is held blurs as the title has it: " + e);
    }
    if (hle::env_trimmed("VICIOUS_FIRST_PERSON_LOOK") == "1") {
        hle::input::whereabouts::install(base);
        const std::string e = place::detour(base + STOPS, STOPS_IS, &stops, g_stops);
        hle::log(e.empty() ? Level::Info : Level::Warn, TARGET, e.empty() ? "first person: in a vehicle the view goes 60 degrees up and 70 down" : "first person: in a vehicle the view goes as far as the title's: " + e);
    }
    if (g_head == 0.0 && g_feel == 0.0 && !g_seat) return;
    if (g_seat) {
        g_kept_in = seats;
        std::ifstream f(seats);
        g_seats = read_seats(f);
    }
    hle::input::whereabouts::install(base);
    if (const std::string e = place::detour(base + LAST, LAST_IS, &last, g_last); !e.empty())
        return hle::log(Level::Warn, TARGET, "first person: the camera keeps the title's place: " + e);
    if (g_head > 0.0) hle::log(Level::Info, TARGET, "first person: the camera follows the head on foot, " + std::to_string(int(g_head * 100.0 + 0.5)) + " %");
    if (g_feel > 0.0) hle::log(Level::Info, TARGET, std::format("first person: the feel of driving at {:.0f} %", g_feel * 100.0));
    if (g_seat) hle::log(Level::Info, TARGET, std::format("first person: a seat for each kind of vehicle; {} models have their own", g_seats.size()));
}

}  // namespace vicious::app::firstcamera
