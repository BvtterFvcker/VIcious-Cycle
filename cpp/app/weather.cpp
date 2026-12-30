// The title's weather schedule: what makes it stand still, or change at once,
// put right.
//
// Each season holds a list of days, each day a list of weathers with their
// times. The schedule's tick (title+0x2370f50) reads the clock, moved on by
// whole days (0xab46140) and a part of a day (0xab46144): a handed-back weather
// is found again somewhere in the season, and the schedule goes on from there.
// A script forces a weather (0xab461cc) or starts a change to one that takes a
// while (0xab461b0 on, ticked at title+0x2371b40); the end of the change goes
// back to the schedule, or lets the weather stand (its "stays" byte).
//
// Faults of the title, on the console too:
//  - the change's end asks the schedule for the weather a while from now and
//    leaves the part of a day out, and so does the look some hours ahead: the
//    weather found is another one, and the time the schedule rests until can lie
//    days ahead;
//  - the day before the first of the list is worked out as -1 without a sign:
//    any day of it;
//  - a script that lets go of its weather while the change to it still runs
//    clears nothing: the weather stays for good;
//  - on a frame that cuts, the change is ticked twice;
//  - the limit on how fast a value of the weather may move is worked out
//    against the value just written, so there is none. (It is left out right
//    after a cut and a load, where a jump is meant.)
//  - a weather the season does not list cannot be handed back, and stays;
//  - the script call that resets every hold is empty.
//
// And a weather whose owner is gone: a mission that ended without letting go
// leaves it forced. It is let go once the game's clock has run for a while. One
// that was forced outside missions and picture presets has another owner, and
// stays.
//
// VICIOUS_WEATHER_FIX=1 (off): all of the above. (Sky left as born. Only who asks for a sky wakes this.) VICIOUS_SEASON_FOLLOWS=1
// (off): the season's list also follows the story when the title missed it,
// upwards only. VICIOUS_WEATHER_VARIED=1 (off): spells of unsettled weather
// between the schedule's own (varied).
#include "app/weather.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <iterator>
#include <random>
#include <string>
#include <string_view>

#include "app/place.h"
#include "app/snow.h"
#include "app/worldpick.h"
#include "hle/common.h"
#include "hle/input/input.h"

namespace vicious::app::weather {

namespace {

using hle::Level;
using Clock = std::chrono::steady_clock;

constexpr std::string_view TARGET = "app_weather";

uintptr_t BASE = 0;
// Every place is ours: until then each hook does what the title does.
std::atomic<bool> ON{false};
bool SEASONS = false;

// ---- the title's words ----

template <class T>
volatile T& word(uintptr_t rva) {
    return *reinterpret_cast<volatile T*>(BASE + rva);
}
constexpr uintptr_t SCRIPT_LOCK = 0xAAD'44E0, WEATHER_LOCK = 0xAB4'5E60;
constexpr uintptr_t ON_MISSION = 0x9E4'0E38, CLOCK_STOPPED = 0x7F0'28B3, PRESETS = 0x856'E340;
constexpr uintptr_t GAME_CLOCK = 0xAB5'CDC0, FRAME_TIME = 0xABB'EF4C;
constexpr uintptr_t MOVED_DAYS = 0xAB4'6140, MOVED_PART = 0xAB4'6144;
constexpr uintptr_t HOW_FAR_NOW = 0xAB4'6198;
constexpr uintptr_t CHANGE_TO = 0xAB4'61B0, CHANGE_MS = 0xAB4'61B4, CHANGE_LEFT = 0xAB4'61B8, HOW_FAR = 0xAB4'61BC;
constexpr uintptr_t STAYS = 0xAB4'61C5, LET_GO_ASKED = 0xAB4'61C6;
constexpr uintptr_t RESTS_UNTIL = 0xAB4'61C8, FORCED = 0xAB4'61CC, FROZEN = 0xAB4'61D0;
constexpr uintptr_t SCRIPT_FROM = 0xAB4'61E8, SCRIPT_TO = 0xAB4'61EC, INSTEAD = 0xAB4'6418;
constexpr uintptr_t DAYS_AT = 0xAB4'6528, DAY_COUNT = 0xAB4'6530, SETS_AT = 0xAB4'6538, SET_COUNT = 0xAB4'6540;
constexpr uintptr_t THE_SET = 0xAB4'6548, THE_HALF = 0xAB4'654C;
constexpr uintptr_t STORY_SLOTS = 0x9DF'7A28, STORY_AT = 0x9DF'7A30;

constexpr int32_t NONE = -1;
constexpr float DAY = 86'400.0f;

struct Date {
    int32_t weekday, day, month, year, hour, minute, second, ms;
};
static_assert(sizeof(Date) == 32);
// A place in the lists, as the title keeps it.
struct Place {
    uint32_t set, half, day;
};
struct Seen {
    int32_t type, next;
    float how_far;
};
template <class T>
struct List {
    const T* at;
    uint16_t count, room;
    uint32_t pad;
};
struct Half {
    uint32_t hash;
    int32_t from;
    List<uint32_t> days;
    uint8_t rest[16];
};
struct Set {
    uint32_t hash, pad;
    List<Half> halves;
};
// One day: the weathers by their general names, by the season's own, and when each ends.
struct Day {
    uint8_t head[16];
    List<int32_t> general, own;
    List<float> until;
    uint8_t rest[16];
};
static_assert(sizeof(Half) == 40 && sizeof(Set) == 24 && sizeof(Day) == 80);

// ---- the title's functions ----

template <class R, class... A>
R title(uintptr_t rva, A... a) {
    return reinterpret_cast<R (*)(A...)>(BASE + rva)(a...);
}
void add_seconds(Date* d, int32_t n) { title<void>(0x51A'CFB0, d, n); }
void add_days(Date* d, int32_t n) { title<void>(0x51A'D0A0, d, n); }
int32_t seconds_of(const Date* d) { return title<int32_t>(0x535'1DC0, d, 0x7B2); }
int32_t days_of(const Date* d) { return title<int32_t>(0x535'1DF0, d, 0x7B2); }
void clear_forced() { title<void>(0x237'0E70); }

struct Locked {
    uintptr_t at;
    explicit Locked(uintptr_t rva) : at(BASE + rva) { title<void>(0x4B40, at); }
    ~Locked() { title<void>(0x4D9'DAB0, at); }
    Locked(const Locked&) = delete;
};

using HandBack = void (*)(int32_t type, uint8_t or_any);
using Find = uint8_t (*)(int32_t type, int32_t* days, float* part);
using Script = void (*)(uintptr_t call);
using Load = uintptr_t (*)(uintptr_t from);
uintptr_t HAND_BACK = 0, FIND = 0, RESET = 0, LOADED = 0, BLEND = 0;

Date now_of_game() {
    Date d;
    std::memcpy(&d, reinterpret_cast<const void*>(BASE + GAME_CLOCK), sizeof d);
    return d;
}
bool sound(const Date& d) {
    return d.year >= 1970 && d.year < 2600 && d.month >= 0 && d.month < 12 && d.day >= 1 && d.day <= 31 && d.hour >= 0 && d.hour < 24 && d.minute >= 0 &&
           d.minute < 60 && d.second >= 0 && d.second < 60;
}
float part_of_day(const Date& d) {
    return (float(d.hour) + float(d.minute) / 60.0f + float(d.second) / 3600.0f + float(d.ms) / 3'600'000.0f) / 24.0f;
}
int32_t moved_seconds() { return int32_t(word<float>(MOVED_PART) * DAY); }
// The clock as the schedule reads it.
Date moved(Date d) {
    add_days(&d, word<int32_t>(MOVED_DAYS));
    add_seconds(&d, moved_seconds());
    return d;
}

bool owned() {
    if (word<uint8_t>(ON_MISSION) != 0) return true;
    const uintptr_t presets = word<uintptr_t>(PRESETS);
    return presets != 0 && *reinterpret_cast<const volatile uint32_t*>(presets + 4) != 0;
}

const Half* half_now() {
    const uint16_t sets = word<uint16_t>(SET_COUNT);
    const Set* const at = reinterpret_cast<const Set*>(uintptr_t(word<uintptr_t>(SETS_AT)));
    const uint32_t s = word<uint32_t>(THE_SET), h = word<uint32_t>(THE_HALF);
    if (sets < 4 || !at || !word<uintptr_t>(DAYS_AT) || word<uint16_t>(DAY_COUNT) == 0 || s >= sets || !at[s].halves.at || h >= at[s].halves.count) return nullptr;
    const Half* const half = at[s].halves.at + h;
    return half->days.at && half->days.count ? half : nullptr;
}
const Day* day_of(const Half& half, uint32_t i) {
    const uint32_t d = half.days.at[i];
    return d < word<uint16_t>(DAY_COUNT) ? reinterpret_cast<const Day*>(uintptr_t(word<uintptr_t>(DAYS_AT))) + d : nullptr;
}

// ---- one weather under its names in the eight halves ----

constexpr int32_t TYPES = 256;
struct Names {
    std::array<int16_t, TYPES> general;
    std::array<std::array<int16_t, 8>, TYPES> own;
    std::array<bool, TYPES> listed{};
    bool any = false;
};
// (Made once, on the title's thread, when its lists stand.)
const Names* names() {
    static Names n;
    if (n.any) return &n;
    if (!half_now()) return nullptr;
    n.general.fill(NONE);
    for (auto& a : n.own) a.fill(NONE);
    const Set* const sets = reinterpret_cast<const Set*>(uintptr_t(word<uintptr_t>(SETS_AT)));
    for (uint32_t s = 0; s < 4; ++s)
        for (uint32_t h = 0; sets[s].halves.at && h < std::min<uint32_t>(sets[s].halves.count, 2); ++h) {
            const Half& half = sets[s].halves.at[h];
            for (uint32_t i = 0; half.days.at && i < half.days.count; ++i) {
                const Day* const day = day_of(half, i);
                if (!day) continue;
                for (const List<int32_t>* const list : {&day->general, &day->own})
                    for (uint32_t k = 0; list->at && k < list->count; ++k)
                        if (list->at[k] >= 0 && list->at[k] < TYPES) n.listed[size_t(list->at[k])] = n.any = true;
                if (!day->general.at || !day->own.at) continue;
                for (uint32_t k = 0; k < std::min(day->general.count, day->own.count); ++k) {
                    const int32_t g = day->general.at[k], o = day->own.at[k];
                    if (g < 0 || g >= TYPES || o < 0 || o >= TYPES) continue;
                    if (n.general[size_t(o)] == NONE) n.general[size_t(o)] = int16_t(g);
                    if (n.own[size_t(g)][s * 2 + h] == NONE) n.own[size_t(g)][s * 2 + h] = int16_t(o);
                }
            }
        }
    return n.any ? &n : nullptr;
}
// A weather no season lists is the story's own, a hurricane say.
bool of_the_story(int32_t type) {
    const Names* const n = type >= 0 ? names() : nullptr;
    return n && (type >= TYPES || !n->listed[size_t(type)]);
}

// `type` looked for among the general names of the half that runs, from today on.
bool find_general(int32_t type, int32_t* days, float* part) {
    const Half* const half = half_now();
    const Date clock = now_of_game();
    if (!half || !sound(clock)) return false;
    const uint32_t count = half->days.count, today = uint32_t(std::max(days_of(&clock), 0)) % count;
    const float at = part_of_day(clock);
    for (uint32_t d = 0; d < count; ++d) {
        const Day* const day = day_of(*half, (today + d) % count);
        if (!day || !day->general.at || !day->until.at) continue;
        float best = 2.0f, apart = 0.0f;
        for (uint32_t k = 0; k < std::min(day->general.count, day->until.count); ++k) {
            const float away = day->until.at[k] - at;
            if (day->general.at[k] != type || !(std::abs(away) < best)) continue;
            best = std::abs(away);
            apart = away;
        }
        if (best >= 2.0f) continue;
        *days = int32_t(d);
        *part = best < 0.01f ? 0.0f : apart;
        return true;
    }
    return false;
}

// In place of the title's search of the season that runs.
uint8_t find(int32_t type, int32_t* days, float* part) {
    const Find own = reinterpret_cast<Find>(FIND);
    bool found = own(type, days, part) != 0;
    if (!ON.load(std::memory_order_acquire) || !half_now()) return found;
    const Names* const n = names();
    const uint32_t which = word<uint32_t>(THE_SET) * 2 + word<uint32_t>(THE_HALF);
    if (!found && type >= 0) found = find_general(type, days, part);
    if (!found && n && type >= 0 && type < TYPES && which < 8) {
        const int32_t general = n->general[size_t(type)];
        int32_t same = n->own[size_t(type)][which];
        if (same == NONE && general != NONE) {
            same = n->own[size_t(general)][which];
            if (same == NONE) found = find_general(general, days, part);
        }
        if (!found && same != NONE && same != type) found = own(same, days, part) != 0;
    }
    if (found) {
        // (Days before today lead before the first day the title counts from.)
        const int32_t count = int32_t(half_now()->days.count);
        const Date clock = now_of_game();
        while (*days < 0) *days += count;
        if (sound(clock) && days_of(&clock) + *days <= 0 && *part < 0.0f) *days += count;
    }
    return found;
}

// After a hand-back of `type` that found no place for it: any weather of the
// season, where nothing holds the forced one.
void hand_back_any(int32_t type) {
    const int32_t left = word<int32_t>(FORCED);
    if (left < 0 || word<int32_t>(CHANGE_TO) != NONE || owned() || of_the_story(type) || of_the_story(left)) return;
    {
        // (Its place in the schedule is saved: looked up by the title's own clock.)
        const worldpick::OwnClock own;
        reinterpret_cast<HandBack>(HAND_BACK)(type, 1);
    }
    if (word<int32_t>(FORCED) >= 0 && word<int32_t>(CHANGE_TO) == NONE) clear_forced();
    hle::log(Level::Info, TARGET, std::format("weather: {} is not in the season's list; the schedule goes on", type));
}
// In place of the hand-back of `type` to the schedule.
void hand_back(int32_t type, uint8_t or_any) {
    const worldpick::OwnClock own;
    reinterpret_cast<HandBack>(HAND_BACK)(type, or_any);
    if (ON.load(std::memory_order_acquire) && !or_any) hand_back_any(type);
}

// ---- what a script lets go of ----

// The change whose weather a script let go of while it ran, as its type.
std::atomic<int32_t> LET_GO{NONE};

// In place of the script's "let go of the weather that stays".
void script_clears() {
    if (ON.load(std::memory_order_acquire)) {
        const int32_t to = word<int32_t>(CHANGE_TO);
        if (to != NONE) LET_GO.store(to, std::memory_order_release);
        if (word<int32_t>(FORCED) < 0 && to != NONE) word<uint8_t>(STAYS) = 0;
    }
    title<void>(0x3EB'8510);
}

// In place of the script's "reset the weather's holds". (A call whose count of
// arguments is below 0 asks for the function's number.)
void script_resets(uintptr_t call) {
    reinterpret_cast<Script>(RESET)(call);
    if (!ON.load(std::memory_order_acquire) || *reinterpret_cast<const int32_t*>(call + 0x10) < 0) return;
    const Locked held(SCRIPT_LOCK);
    if (owned()) return;
    const bool changing = word<int32_t>(CHANGE_TO) != NONE && word<uint8_t>(STAYS) == 1;
    if (word<int32_t>(FORCED) < 0 && word<uint8_t>(FROZEN) == 0 && !changing) return;
    word<uint8_t>(FROZEN) = 0;
    if (changing) word<uint8_t>(STAYS) = 0;
    script_clears();
}

// ---- a change that takes a while ----

// The frames in which the values of the weather may still jump: after a cut, a load and the start.
std::atomic<uint32_t> JUMPS{120};
// The schedule's hour the change's end was asked for (title's thread).
float ASKED_PART = 0.0f;

// In place of the change's tick. 1: it ended.
uint8_t change_tick(uint8_t last) {
    const auto own = reinterpret_cast<uint8_t (*)(uint8_t)>(BASE + 0x237'1B40);
    if (!ON.load(std::memory_order_acquire)) return own(last);
    const int32_t to = word<int32_t>(CHANGE_TO);
    // (The second pass over a frame that cuts comes with 0: its time is counted already.)
    if (last == 0) JUMPS.store(2, std::memory_order_relaxed);
    if (to == NONE) {
        LET_GO.store(NONE, std::memory_order_release);
        return own(last);
    }
    if (last == 0) return 0;
    if (LET_GO.load(std::memory_order_acquire) != to) LET_GO.store(NONE, std::memory_order_release);
    float ms = word<float>(CHANGE_MS);
    if (!(ms > 0.0f)) {
        ms = 1.0f;
        word<float>(CHANGE_MS) = ms;
        word<float>(CHANGE_LEFT) = 0.0f;
    }
    const bool ends = (word<float>(CHANGE_LEFT) - 1000.0f * word<float>(FRAME_TIME)) / ms <= 0.0f;
    const bool plain = word<uint8_t>(LET_GO_ASKED) == 0 && word<uint8_t>(STAYS) == 0;
    // A change a mission, a preset or the story asked for ends in its own
    // weather, not in the schedule's in the middle of it.
    const bool keep = ends && plain && LET_GO.load(std::memory_order_acquire) == NONE && (owned() || of_the_story(to));
    if (keep) word<uint8_t>(STAYS) = 1;
    const uint8_t ended = own(last);
    if (!ended) {
        if (keep) word<uint8_t>(STAYS) = 0;
    } else {
        LET_GO.store(NONE, std::memory_order_release);
        // (Its own hand-back came while the change still stood.)
        if (plain && !keep) hand_back_any(to);
    }
    return ended;
}

// In place of the schedule's look at a date, for the end of a change.
void look_at_date(Date* date, Place* place, Seen* seen) {
    if (ON.load(std::memory_order_acquire)) add_seconds(date, moved_seconds());
    ASKED_PART = part_of_day(*date);
    title<void>(0x158'12E0, date, place, seen);
}
// In place of the two looks for where that weather begins and ends in its day.
float ends_at(const Place* place, float part) {
    return title<float>(0x237'1ED0, place, ON.load(std::memory_order_acquire) ? ASKED_PART : part);
}
float begins_at(const Place* place, float part) {
    return title<float>(0x237'1F30, place, ON.load(std::memory_order_acquire) ? ASKED_PART : part);
}
// In place of "today at this time": the day as the schedule counts, the next
// one where the time is past.
Date* rests_until(Date* out, const int32_t* time) {
    title<void*>(0x301'36A0, out, time);
    const Date clock = now_of_game();
    if (!ON.load(std::memory_order_acquire) || !sound(clock)) return out;
    const Date from = moved(clock);
    Date to = from;
    to.hour = out->hour;
    to.minute = out->minute;
    to.second = out->second;
    to.ms = out->ms;
    if (seconds_of(&to) < seconds_of(&from)) add_days(&to, 1);
    *out = to;
    return out;
}
// In place of the look whether that time is past: it is not, any more.
int32_t past(const Date* now, const Date* then) {
    const int32_t apart = title<int32_t>(0x51A'CF50, now, then);
    return ON.load(std::memory_order_acquire) ? 0 : apart;
}
// In place of the look some hours ahead.
void look_ahead(float hours, Place* place, Seen* seen) {
    if (ON.load(std::memory_order_acquire)) hours += word<float>(MOVED_PART) * 24.0f;
    title<void>(0x158'1280, hours, place, seen);
}

// ---- the values' own pace ----

// In place of a value's blend: between the schedule's two weathers and on to a
// change's; at most 0.1 a second where no change runs and `paced`.
void blend(float* value, float from, float to, float change, uint8_t paced) {
    if (!ON.load(std::memory_order_acquire)) return reinterpret_cast<void (*)(float*, float, float, float, uint8_t)>(BLEND)(value, from, to, change, paced);
    float now = std::fma(to - from, word<float>(HOW_FAR_NOW), from);
    const bool changing = word<int32_t>(CHANGE_TO) != NONE;
    if (changing) now = std::fma(change - now, word<float>(HOW_FAR), now);
    if (paced && !changing && JUMPS.load(std::memory_order_relaxed) == 0) {
        const float step = word<float>(FRAME_TIME) * 0.1f, before = *value;
        if (std::isfinite(before) && std::abs(now - before) > step) now = before + std::copysign(step, now - before);
    }
    *value = now;
}

// ---- the schedule's tick ----

std::atomic<bool> LOOK_AT_STORY{true};

int64_t ms_now() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }

uintptr_t clock_loaded(uintptr_t from) {
    const uintptr_t r = reinterpret_cast<Load>(LOADED)(from);
    LET_GO.store(NONE, std::memory_order_release);
    LOOK_AT_STORY.store(true, std::memory_order_release);
    JUMPS.store(120, std::memory_order_relaxed);
    return r;
}

// How far the story is, as the half season it asks for (0 to 7).
int32_t story_half() {
    if (word<uint32_t>(STORY_SLOTS) == 0 || word<uintptr_t>(STORY_AT) == 0) return 0;
    struct Step {
        uint32_t condition;
        int32_t half;
    };
    constexpr Step STEPS[] = {{0x9817'5B29, 6}, {0x47B0'3A5C, 4}, {0x35C1'167E, 3}, {0x63F7'F2EB, 2}, {0x0161'2DBB, 1}};
    for (const Step& s : STEPS)
        if (title<uint8_t>(0xF'CE80, s.condition) != 0) return s.half;
    return 0;
}

// ---- more changing weather ----

bool VARIED = false;

// The kinds drawn from: the hash of their name, how far they are from fair, and
// how likely in an unsettled spell by day and by night, and in a storm system.
struct Kind {
    uint32_t name;
    int32_t level;
    float day, night, storm;
};
constexpr Kind KINDS[] = {
    {0x30FD'AF5C, 1, 14, 14, 0},  {0xBB89'8D2D, 2, 16, 16, 5},  {0x19D4'F1D9, 3, 12, 12, 0},  {0x5974'E8E5, 2, 2, 8, 0},
    {0xD61B'DE01, 3, 0, 6, 0},    {0x995C'7F44, 4, 10, 10, 4},  {0xE726'79D5, 5, 12, 12, 10}, {0x54A6'9840, 6, 14, 14, 22},
    {0xB677'829F, 7, 10, 10, 14}, {0x7C1C'4A13, 8, 11, 11, 22}, {0x0669'5AA4, 9, 3, 3, 14},   {0x320D'0951, 9, 0, 0, 3},
};
constexpr int32_t CALM = 3;  // the last level without rain
// The title's weathers: their number, where they are (0x38 bytes each; at +0x30 what the kind is, its name first).
constexpr uintptr_t WEATHER_COUNT = 0xAB4'5E80, WEATHERS_AT = 0xAB4'5EB8;

// The title's number for a kind: among its base weathers, else in the half season that runs; NONE without one.
int32_t type_of(uint32_t kind) {
    const uint32_t count = word<uint32_t>(WEATHER_COUNT);
    const uintptr_t at = word<uintptr_t>(WEATHERS_AT);
    const auto is = [&](uint32_t type) {
        const uintptr_t what = type < count ? *reinterpret_cast<const uintptr_t*>(at + size_t(type) * 0x38 + 0x30) : 0;
        return what != 0 && *reinterpret_cast<const uint32_t*>(what) == kind;
    };
    if (!at || count < 17 || count > 512) return NONE;
    for (uint32_t t = 0; t < 17; ++t)
        if (is(t)) return int32_t(t);
    if (const Half* const half = half_now())
        for (uint32_t i = 0; i < half->days.count; ++i)
            if (const Day* const day = day_of(*half, i); day && day->own.at)
                for (uint32_t k = 0; k < day->own.count; ++k)
                    if (day->own.at[k] >= 0 && is(uint32_t(day->own.at[k]))) return day->own.at[k];
    return NONE;
}

// What stands now (title's thread): a fair spell, in which the schedule goes on
// by itself, or an unsettled one with a weather of ours, by the game's clock in minutes.
struct Spell {
    enum Of { Fair, Unsettled, Storm } of = Fair;
    double until = -1.0, weather_until = 0.0, wet_since = -1.0, last = 0.0;
    int32_t type = NONE, before = NONE, level = 0;  // (`before`: what it changes from.)
    uint32_t kind = 0;
    int64_t free_at = 0;
    std::mt19937 dice{std::random_device{}()};
};
Spell SPELL;
bool ours(int32_t type) { return VARIED && type != NONE && type == SPELL.type; }

float draw(float from, float to) { return std::uniform_real_distribution<float>(from, to)(SPELL.dice); }

// Our weather goes, by way of the schedule's own of that kind where it has one.
// (`taken`: other hunter wants sky NOW, drop all. Else: let it fade, no hurry.)
void spell_lets_go(bool taken) {
    if (SPELL.type == NONE) return;
    const Locked held(SCRIPT_LOCK);
    if (word<int32_t>(CHANGE_TO) == SPELL.type) {
        if (taken) title<void>(0x237'0EB0, NONE, 0.0f, uint8_t(1));
        else word<uint8_t>(STAYS) = 0;
    }
    const int32_t left = word<int32_t>(FORCED);
    const bool mine = left == SPELL.type || (taken && left != NONE && left == SPELL.before);
    if (mine && word<int32_t>(CHANGE_TO) == NONE) {
        const worldpick::OwnClock own;
        reinterpret_cast<HandBack>(HAND_BACK)(left, 1);
        if (word<int32_t>(FORCED) == left && (taken || word<int32_t>(CHANGE_TO) == NONE)) clear_forced();
    }
    SPELL.type = NONE;
}

void varied(const Date& clock) {
    if (!VARIED || !sound(clock) || !half_now()) return;
    const int64_t real = ms_now();
    const double now = double(days_of(&clock)) * 1440.0 + clock.hour * 60 + clock.minute + clock.second / 60.0;
    const int32_t forced = word<int32_t>(FORCED), change = word<int32_t>(CHANGE_TO);
    // A mission, a scene, a load or a script has the weather: ours goes at once, and comes back a while after.
    const bool taken = owned() || hle::input::skipgate::cutscene() || JUMPS.load(std::memory_order_relaxed) > 2 || word<uint8_t>(FROZEN) != 0 ||
                       word<int32_t>(INSTEAD) >= 0 || (forced >= 0 && forced != SPELL.type && forced != SPELL.before) || (change != NONE && change != SPELL.type);
    if (now < SPELL.last - 30.0) SPELL.until = -1.0, SPELL.of = Spell::Fair;
    SPELL.last = now;
    if (taken) {
        spell_lets_go(true);
        SPELL.type = SPELL.before = NONE;
        SPELL.free_at = real + 20'000;
        return;
    }
    if (real < SPELL.free_at) return;
    if (forced == SPELL.type) SPELL.before = NONE;
    if (SPELL.type != NONE && forced != SPELL.type && change != SPELL.type) SPELL.type = NONE;  // (Gone though it was ours: set again below.)
    if (now >= SPELL.until) {
        const bool first = SPELL.until < 0.0;
        const Spell::Of was = SPELL.of;
        // Fair two fifths of the time: always followed by an unsettled spell, and one of those by a fair one two times of three.
        SPELL.of = first ? (draw(0, 1) < 0.4f ? Spell::Fair : Spell::Unsettled)
                 : was != Spell::Fair && draw(0, 1) < 0.667f ? Spell::Fair
                 : was != Spell::Storm && draw(0, 1) < 0.35f ? Spell::Storm
                                                             : Spell::Unsettled;
        const float hours = 4.0f + 44.0f * (std::min)(draw(0, 1), draw(0, 1));
        SPELL.until = now + hours * 60.0;
        SPELL.weather_until = 0.0;
        if (was == Spell::Fair) SPELL.level = 0, SPELL.kind = 0;
        hle::log(Level::Info, TARGET, std::format("weather: {} for {:.0f} hours of the game", SPELL.of == Spell::Fair ? "the game's own" : SPELL.of == Spell::Storm ? "a storm system" : "unsettled", hours));
        if (SPELL.of == Spell::Fair) spell_lets_go(false);
    }
    if (SPELL.of == Spell::Fair || change != NONE || (SPELL.type != NONE && now < SPELL.weather_until)) return;
    const bool night = clock.hour < 6 || clock.hour >= 21;
    const bool dry_now = SPELL.wet_since >= 0.0 && now - SPELL.wet_since > 2880.0;
    std::array<float, std::size(KINDS)> weight{};
    std::array<int32_t, std::size(KINDS)> type{};
    float all = 0.0f;
    for (size_t i = 0; i < std::size(KINDS); ++i) {
        const Kind& k = KINDS[i];
        float w = SPELL.of == Spell::Storm ? k.storm : night ? k.night : k.day;
        if (k.name == SPELL.kind || (dry_now && k.level > CALM)) w = 0.0f;
        if (SPELL.kind == 0 && k.level == 1) w = (std::max)(w, 14.0f) * 6.0f;  // (Out of fair weather clouds come first, mostly.)
        w /= 1.0f + float(std::abs(k.level - SPELL.level));
        type[i] = w > 0.0f ? type_of(k.name) : NONE;
        all += weight[i] = type[i] == NONE ? 0.0f : w;
    }
    if (!(all > 0.0f)) {
        hle::log(Level::Warn, TARGET, "weather: none of the kinds is known here; the schedule stays the game's own");
        VARIED = false;
        return;
    }
    float at = draw(0, all);
    size_t i = 0;
    while (i + 1 < std::size(KINDS) && (at -= weight[i]) >= 0.0f) ++i;
    while (weight[i] == 0.0f) i = (i + std::size(KINDS) - 1) % std::size(KINDS);
    const Kind& to = KINDS[i];
    float hours = draw(0, 1) < 0.25f ? draw(6, 12) : draw(2, 6);
    if (to.level > CALM && draw(0, 1) < (SPELL.of == Spell::Storm ? 0.15f : 0.08f)) hours = draw(12, 48);
    SPELL.weather_until = now + hours * 60.0;
    if (SPELL.until - SPELL.weather_until < 60.0) SPELL.weather_until = SPELL.until;
    if (to.level <= CALM) SPELL.wet_since = -1.0;
    else if (SPELL.wet_since < 0.0) SPELL.wet_since = now;
    SPELL.kind = to.name;
    SPELL.level = to.level;
    SPELL.before = forced;
    SPELL.type = type[i];
    if (forced != type[i]) {
        const Locked held(SCRIPT_LOCK);
        title<void>(0x237'0EB0, type[i], draw(45, 90), uint8_t(1));
    }
    hle::log(Level::Info, TARGET, std::format("weather: {:08x} (weather {}) for {:.1f} hours of the game", to.name, type[i], (SPELL.weather_until - now) / 60.0));
}

struct Watch {
    int32_t second = NONE, type = -2, story = -2;
    uint8_t frozen = 0;
    bool was_owned = false;
    int64_t clock_moved = 0, before = 0, ended = 0;
    float held = 0.0f;
    // (Sky held by shaman before big hunt: still his after.)
    int32_t last_forced = NONE, held_before = NONE;
    uint8_t last_frozen = 0, frozen_before = 0;
};

// A weather that nothing owns any more, and the story's season (title's thread).
void watch() {
    static Watch w;
    const Date clock = now_of_game();
    if (!half_now() || !sound(clock)) return;
    const int64_t now = ms_now();
    const float step = w.before ? std::min(float(now - w.before) / 1000.0f, 0.25f) : 0.0f;
    w.before = now;
    const int32_t second = clock.hour * 3600 + clock.minute * 60 + clock.second;
    if (second != w.second) {
        w.second = second;
        w.clock_moved = now;
    }
    const bool is_owned = owned() || hle::input::skipgate::cutscene();
    const int32_t forced = word<int32_t>(FORCED), change = word<int32_t>(CHANGE_TO);
    const uint8_t frozen = word<uint8_t>(FROZEN);
    if (is_owned && !w.was_owned) w.held_before = w.last_forced, w.frozen_before = w.last_frozen;
    if (w.was_owned && !is_owned) {
        const bool his = (w.held_before >= 0 || w.frozen_before != 0) && forced == w.held_before && frozen == w.frozen_before;
        if (!his) w.ended = now;
        w.held = 0.0f;
    }
    w.was_owned = is_owned;
    if (!is_owned) w.last_forced = ours(forced) ? NONE : forced, w.last_frozen = frozen;
    const uint32_t set = word<uint32_t>(THE_SET), half = word<uint32_t>(THE_HALF);
    const bool script = word<int32_t>(SCRIPT_FROM) != NONE && word<int32_t>(SCRIPT_TO) != NONE;
    const bool letting_go = word<uint8_t>(LET_GO_ASKED) != 0 || (change != NONE && word<uint8_t>(STAYS) == 0);

    if (SEASONS) {
        // (Asked now and then: each look walks the story's table.)
        static uint32_t ticks = 0;
        if (LOOK_AT_STORY.load(std::memory_order_acquire) || ++ticks % 64 == 0) {
            const int32_t story = story_half();
            if (story > w.story) LOOK_AT_STORY.store(true, std::memory_order_release);
            w.story = story;
        }
        if (LOOK_AT_STORY.load(std::memory_order_acquire) && set < 4) {
            if (w.story <= int32_t(set * 2 + half)) {
                LOOK_AT_STORY.store(false, std::memory_order_release);
            } else if (word<int32_t>(INSTEAD) < 0 && !is_owned && forced < 0 && !frozen && change == NONE && !script) {
                const Set& to = reinterpret_cast<const Set*>(uintptr_t(word<uintptr_t>(SETS_AT)))[w.story / 2];
                LOOK_AT_STORY.store(false, std::memory_order_release);
                if (to.halves.at && uint32_t(w.story % 2) < to.halves.count) {
                    const Locked held(WEATHER_LOCK);
                    title<void>(0x237'0890, to.hash, to.halves.at[w.story % 2].hash);
                    hle::log(Level::Info, TARGET, std::format("weather: the season follows the story, {}.{} to {}.{}", set, half, w.story / 2, w.story % 2));
                }
            }
        }
    }

    if ((forced < 0 && !frozen) || set >= 4 || is_owned || ours(forced) || letting_go || script || ((forced != w.type || frozen != w.frozen) && !(w.ended && now - w.ended < 5000))) {
        w.held = 0.0f;
        w.type = -2;
        return;
    }
    if (forced != w.type || frozen != w.frozen) {
        w.type = forced;
        w.frozen = frozen;
        w.held = 0.0f;
    }
    if (word<uint8_t>(CLOCK_STOPPED) != 0 || now - w.clock_moved > 5000) return;
    w.held += step;
    if (w.held < 15.0f) return;
    {
        const Locked held(SCRIPT_LOCK);
        word<uint8_t>(FROZEN) = 0;
        word<uint8_t>(LET_GO_ASKED) = 0;
        if (change != NONE) word<uint8_t>(STAYS) = 0;
        script_clears();
        if (word<int32_t>(FORCED) >= 0 && word<int32_t>(CHANGE_TO) == NONE) clear_forced();
    }
    hle::log(Level::Info, TARGET,
             std::format("weather: {} was left behind{} by what held it, {:.0f} s ago; the schedule goes on", forced, frozen ? " and frozen" : "", w.held));
    w = Watch{.second = w.second, .story = w.story, .clock_moved = w.clock_moved, .before = w.before};
}

// In place of the schedule's tick.
void tick() {
    const auto own = reinterpret_cast<void (*)()>(BASE + 0x237'0F50);
    if (!ON.load(std::memory_order_acquire)) return own();
    if (uint32_t left = JUMPS.load(std::memory_order_relaxed)) JUMPS.store(left - 1, std::memory_order_relaxed);
    const Date clock = now_of_game();
    if (const int32_t until = word<int32_t>(RESTS_UNTIL); until > 0 && sound(clock)) {
        const Date from = moved(clock);
        const int64_t ahead = int64_t(until) - seconds_of(&from);
        if (ahead < 0 || ahead > 86'400) {
            word<int32_t>(RESTS_UNTIL) = 0;
            if (ahead > 86'400) hle::log(Level::Info, TARGET, std::format("weather: the schedule was to rest for {} hours; it goes on", ahead / 3600));
        }
    }
    worldpick::before_weather();
    own();
    varied(clock);
    watch();
    snow::after_weather();
    static bool said = false;
    if (!said && half_now() && sound(clock)) {
        said = true;
        hle::log(Level::Info, TARGET,
                 std::format("weather: season {}.{} of {}, moved on by {} days and {:.3f}; forced {}, change to {}, frozen {}, rests until {}, held by a mission or a preset: {}", uint32_t(word<uint32_t>(THE_SET)),
                             uint32_t(word<uint32_t>(THE_HALF)), uint16_t(word<uint16_t>(SET_COUNT)), int32_t(word<int32_t>(MOVED_DAYS)), float(word<float>(MOVED_PART)),
                             int32_t(word<int32_t>(FORCED)), int32_t(word<int32_t>(CHANGE_TO)), uint32_t(word<uint8_t>(FROZEN)), int32_t(word<int32_t>(RESTS_UNTIL)), owned()));
    }
#ifdef VICIOUS_DIAGNOSTICS
    static int32_t hour = NONE;
    if (sound(clock) && clock.hour != hour) {
        hour = clock.hour;
        hle::log(Level::Debug, TARGET, std::format("weather: hour {}: forced {}, change to {}, rests until {}", hour, int32_t(word<int32_t>(FORCED)),
                                                   int32_t(word<int32_t>(CHANGE_TO)), int32_t(word<int32_t>(RESTS_UNTIL))));
    }
#endif
}

// ---- the places ----

struct Call {
    uintptr_t at;
    uint8_t old[5];
    place::Hook to;
};
const Call CALLS[] = {
    {0xB0'C9BD, {0xE8, 0x8E, 0x45, 0x86, 0x01}, &tick},
    {0x5D'E426, {0xE8, 0x15, 0x37, 0xD9, 0x01}, &change_tick},
    {0x3E8'348A, {0xE8, 0x81, 0x50, 0x03, 0x00}, &script_clears},
    {0x237'1D12, {0xE8, 0xC9, 0xF5, 0x20, 0xFF}, &look_at_date},
    {0x237'1D95, {0xE8, 0x36, 0x01, 0x00, 0x00}, &ends_at},
    {0x237'1DA5, {0xE8, 0x86, 0x01, 0x00, 0x00}, &begins_at},
    {0x237'1DF3, {0xE8, 0xA8, 0x18, 0xCA, 0x00}, &rests_until},
    {0x237'1E02, {0xE8, 0x49, 0xB1, 0xE3, 0x02}, &past},
    {0x237'0E5A, {0xE8, 0x21, 0x04, 0x21, 0xFF}, &look_ahead},
};
struct Entry {
    uintptr_t at, end;
    uint8_t first[5];
    place::Hook to;
    uintptr_t* own;
};
const Entry ENTRIES[] = {
    {0x237'0A60, 0x237'0C0F, {0x41, 0x57, 0x41, 0x56, 0x41}, &find, &FIND},
    {0x237'0C10, 0x237'0CD3, {0x56, 0x57, 0x53, 0x48, 0x83}, &hand_back, &HAND_BACK},
    {0x3E8'FC40, 0x3E8'FC67, {0x56, 0x48, 0x83, 0xEC, 0x20}, &script_resets, &RESET},
    {0x288'0D50, 0x288'0D80, {0x56, 0x48, 0x83, 0xEC, 0x20}, &clock_loaded, &LOADED},
    {0x538'4EE0, 0x538'4F19, {0xC5, 0xEA, 0x5C, 0xC1, 0xC4}, &blend, &BLEND},
};
struct Patch {
    uintptr_t at;
    std::array<uint8_t, 28> old, now;
    size_t size;
};
constexpr Patch PATCHES[] = {
    // The day before: (day + count - 1) % count. Two bytes longer, into the padding behind.
    {0x237'0F28,
     {0xFF, 0xC8, 0x31, 0xD2, 0xF7, 0xF1, 0x41, 0x8B, 0x04, 0x91, 0x48, 0x8D, 0x04, 0x80, 0x48, 0xC1, 0xE0, 0x04, 0x48, 0x03, 0x05, 0xE7, 0x55, 0x7D, 0x08, 0xC3, 0xCC, 0xCC},
     {0x8D, 0x44, 0x08, 0xFF, 0x31, 0xD2, 0xF7, 0xF1, 0x41, 0x8B, 0x04, 0x91, 0x48, 0x8D, 0x04, 0x80, 0x48, 0xC1, 0xE0, 0x04, 0x48, 0x03, 0x05, 0xE5, 0x55, 0x7D, 0x08, 0xC3},
     28},
    // A script's change keeps the script's own word on whether its weather stays.
    {0x3E9'5141, {0x41, 0xB0, 0x01}, {0x41, 0x88, 0xD8}, 3},
    // The value that runs round and round takes no pace.
    {0x1F6'D11E, {0xC6, 0x44, 0x24, 0x20, 0x01}, {0xC6, 0x44, 0x24, 0x20, 0x00}, 5},
};

std::string place_all(uintptr_t base) {
    const auto known = [&](uintptr_t at, place::Code code) { return place::same(base + at, code); };
    for (const Call& c : CALLS)
        if (!known(c.at, c.old)) return std::format("title+{:#x} is other code", c.at);
    for (const Entry& e : ENTRIES)
        if (!known(e.at, e.first)) return std::format("title+{:#x} is other code", e.at);
    for (const Patch& p : PATCHES)
        if (!known(p.at, {p.old.data(), p.size})) return std::format("title+{:#x} is other code", p.at);
    for (const Entry& e : ENTRIES)
        if (const std::string no = place::detour_within(base + e.at, base + e.end, e.to, *e.own); !no.empty()) return no;
    for (const Call& c : CALLS)
        if (const std::string no = place::call(base + c.at, c.old, c.to); !no.empty()) return no;
    for (const Patch& p : PATCHES)
        if (const std::string no = place::patch(base + p.at, {p.old.data(), p.size}, {p.now.data(), p.size}); !no.empty()) return no;
    return {};
}

}  // namespace

void install(uintptr_t base) {
    const auto picked = [](const char* key) {
        const std::string v = hle::env_trimmed(key).value_or("0");
        return !v.empty() && v != "0";
    };
    SEASONS = hle::env_trimmed("VICIOUS_SEASON_FOLLOWS").value_or("0") == "1";
    VARIED = hle::env_trimmed("VICIOUS_WEATHER_VARIED").value_or("0") == "1";
    // (These five stand on it.)
    const bool stood_on = SEASONS || VARIED || picked("VICIOUS_SNOW") || picked("VICIOUS_WEATHER_PICK") || picked("VICIOUS_TIME_OF_DAY");
    if (!picked("VICIOUS_WEATHER_FIX") && !stood_on) return;
    BASE = base;
    if (const std::string no = place_all(base); !no.empty()) {
        // (Hooks already placed do what the title does.)
        hle::log(Level::Warn, TARGET, "weather: the schedule stays as the title has it: " + no);
        return;
    }
    ON.store(true, std::memory_order_release);
}

bool placed() { return ON.load(std::memory_order_acquire); }

int32_t type_named(uint32_t name) { return type_of(name); }

}  // namespace vicious::app::weather
