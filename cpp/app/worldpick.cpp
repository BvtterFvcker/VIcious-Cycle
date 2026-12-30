// Sun and sky as picked. Both off.
// (Two suns. Own sun walks as always. Shown sun hangs in the sky, 0xab5cdc0, between hands that move it. Hand comes: own sun back in the sky first, then shown one made new.)
// (What the big stone remembers must be own sun, never shown: record 0x2880cb0, seven asks of the script folk, sky handed back. Shown sun is never ahead of own. Sky shown instead, 0xab46418, is on no stone.)
// (Not known: does some old hand carve shown sun some other way? Look at stone before anyone trusts this.)
// VICIOUS_TIME_OF_DAY: 0, still, 12:00, 12:00+ (from there it walks). VICIOUS_WEATHER_PICK: 0, or name as "rain".
#include "app/worldpick.h"

#include <array>
#include <atomic>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "app/place.h"
#include "app/weather.h"
#include "bridge/loader.h"
#include "hle/common.h"
#include "hle/input/input.h"

namespace vicious::app::worldpick {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_weather";

uintptr_t BASE = 0;

template <class T>
volatile T& word(uintptr_t rva) {
    return *reinterpret_cast<volatile T*>(BASE + rva);
}
template <class R, class... A>
R title(uintptr_t rva, A... a) {
    return reinterpret_cast<R (*)(A...)>(BASE + rva)(a...);
}

constexpr uintptr_t CLOCK = 0xAB5'CDC0, ON_MISSION = 0x9E4'0E38, PRESETS = 0x856'E340;
constexpr uintptr_t MOVES_ON = 0x151'20B0, KEEPS_SECONDS = 0x151'2000, SETS_TIME = 0x301'3920, ADDS_DAYS = 0x51A'D0A0;
// (Sky shown instead, below 0 none. All skies: how many, where, 0x38 long, +0x30 name.)
constexpr uintptr_t INSTEAD = 0xAB4'6418, WEATHER_COUNT = 0xAB4'5E80, WEATHERS_AT = 0xAB4'5EB8;
constexpr uint32_t BASE_WEATHERS = 17;
constexpr int32_t DAY = 86'400;

struct Date {
    int32_t weekday, day, month, year, hour, minute, second, ms;
    bool operator==(const Date&) const = default;
};
static_assert(sizeof(Date) == 32);

bool sound(const Date& d) {
    return d.year > 1970 && d.year < 2600 && d.month >= 0 && d.month < 12 && d.day >= 1 && d.day <= 31 && d.hour >= 0 && d.hour < 24 && d.minute >= 0 &&
           d.minute < 60 && d.second >= 0 && d.second < 60;
}
Date read() {
    Date d;
    std::memcpy(&d, reinterpret_cast<const void*>(BASE + CLOCK), sizeof d);
    return d;
}
void write(const Date& d) { std::memcpy(reinterpret_cast<void*>(BASE + CLOCK), &d, sizeof d); }

// (Nobody else holds the world.)
bool free_roam() {
    if (word<uint8_t>(ON_MISSION) != 0 || hle::input::skipgate::cutscene()) return false;
    const uintptr_t presets = word<uintptr_t>(PRESETS);
    return presets == 0 || *reinterpret_cast<const volatile uint32_t*>(presets + 4) == 0;
}

// ---- (two suns)

enum class Way { Held, Still, GoesOn };
Way WAY = Way::Held;
int32_t AT = 0;  // the time asked for, in seconds of the day

// (All traps set. Before sunrise, then never.)
std::atomic<bool> ON{false};

std::mutex LOCK;     // for all below; no function of the title that waits is called under it
int INSIDE = 0;      // how many of the title's clock functions are at work
bool SHOWN = false;  // the title's words hold OURS
Date OWN{}, OURS{};
// (Still: where sun hangs. GoesOn: how far behind. None: look at next chance.)
std::optional<int32_t> STANDS, BEHIND;
// (This hand reads the big stone now.)
thread_local bool LOADING = false;

// (Own sun. Sky is not what we hung there: old tribe moved it, so that is own sun.)
Date own_now() {
    const Date d = read();
    return SHOWN && d == OURS ? OWN : d;
}

// (Last time sun stood there. Never tomorrow.)
Date shown_for(const Date& own) {
    const int32_t now = own.hour * 3600 + own.minute * 60 + own.second;
    int32_t at = AT;
    if (WAY == Way::Still) {
        if (!STANDS) STANDS = now;
        at = *STANDS;
    } else if (WAY == Way::GoesOn) {
        if (!BEHIND) BEHIND = (now - AT + DAY) % DAY;
        if (*BEHIND == 0) return own;
        at = (now - *BEHIND + DAY) % DAY;
    }
    Date d = own;
    if (at > now) title<void>(ADDS_DAYS, &d, int32_t(-1));
    d.hour = at / 3600;
    d.minute = at / 60 % 60;
    d.second = at % 60;
    if (WAY != Way::GoesOn) d.ms = 0;
    return d;
}

// (Hand comes: own sun up.)
void enter() {
    if (!ON.load(std::memory_order_acquire)) return;
    const std::scoped_lock held(LOCK);
    if (INSIDE++ != 0 || !SHOWN) return;
    write(own_now());
    SHOWN = false;
}

// (Hand gone: shown sun up, only in the wild.)
void leave() {
    if (!ON.load(std::memory_order_acquire)) return;
    const bool free = free_roam();
    const std::scoped_lock held(LOCK);
    if (--INSIDE != 0) return;
    if (!free) {
        STANDS.reset();
        return;
    }
    OWN = read();
    if (!sound(OWN)) return;
    OURS = shown_for(OWN);
    if (OURS == OWN) return;
    write(OURS);
    SHOWN = true;
    static bool said = false;
    if (!said) {
        said = true;
        hle::log(Level::Info, TARGET,
                 std::format("time of day: the game's own clock is at {}:{:02}, the world shows {}:{:02}", OWN.hour, OWN.minute, OURS.hour, OURS.minute));
    }
}

// ---- (traps)

// (Two calls, one after other. In at first, out at second.)
void moves_on() {
    enter();
    title<void>(MOVES_ON);
}
void keeps_seconds() {
    title<void>(KEEPS_SECONDS);
    leave();
}

using Three = void (*)(int32_t, int32_t, int32_t);
uintptr_t SET_TIME = 0, SET_DATE = 0, ADD_TIME = 0, ON_TO = 0, SAVED = 0;

void set_time(int32_t hour, int32_t minute, int32_t second) {
    const OwnClock own;
    reinterpret_cast<Three>(SET_TIME)(hour, minute, second);
    const std::scoped_lock held(LOCK);
    STANDS.reset();
    // (From stone: ask again. Told by game: stays.)
    if (LOADING) BEHIND.reset();
    else BEHIND = 0;
}
void set_date(int32_t day, int32_t month, int32_t year) {
    const OwnClock own;
    reinterpret_cast<Three>(SET_DATE)(day, month, year);
}
void add_time(int32_t hours, int32_t minutes, int32_t seconds) {
    const OwnClock own;
    reinterpret_cast<Three>(ADD_TIME)(hours, minutes, seconds);
    const std::scoped_lock held(LOCK);
    if (STANDS) STANDS = int32_t((((int64_t(*STANDS) + int64_t(hours) * 3600 + int64_t(minutes) * 60 + seconds) % DAY) + DAY) % DAY);
}
// (On to next time sun is there.)
void on_to(int32_t hour, int32_t minute, int32_t second) {
    const OwnClock own;
    reinterpret_cast<Three>(ON_TO)(hour, minute, second);
}
void loads_time(int32_t hour, int32_t minute, int32_t second) {
    LOADING = true;
    title<void>(SETS_TIME, hour, minute, second);
    LOADING = false;
}
// (Big stone is carved here. Own sun.)
void saved(uintptr_t record) {
    const OwnClock own;
    reinterpret_cast<void (*)(uintptr_t)>(SAVED)(record);
}

// (Script folk ask. Own sun.)
int32_t own_part(int32_t Date::*part) {
    const std::scoped_lock held(LOCK);
    const Date d = own_now();
    return d.*part;
}
int32_t own_weekday() { return own_part(&Date::weekday); }
int32_t own_day() { return own_part(&Date::day); }
int32_t own_month() { return own_part(&Date::month); }
int32_t own_year() { return own_part(&Date::year); }
int32_t own_hour() { return own_part(&Date::hour); }
int32_t own_minute() { return own_part(&Date::minute); }
int32_t own_second() { return own_part(&Date::second); }

// ---- (footprints)

// (These know where the sun is.)
struct Known {
    uintptr_t at;
    std::array<uint8_t, 24> code;
    size_t size;
};
constexpr Known KNOWN[] = {
    {0x151'20D0, {0x48, 0x8D, 0x0D, 0xE9, 0xAC, 0x64, 0x09, 0xBA, 0xB2, 0x07, 0x00, 0x00}, 12},
    {0x151'21CD, {0x48, 0x8D, 0x1D, 0xEC, 0xAB, 0x64, 0x09, 0x48, 0x89, 0xD9, 0x31, 0xD2, 0x41, 0xB8, 0x01, 0x00, 0x00, 0x00, 0x45, 0x31, 0xC9}, 21},
    {0x288'0CB0, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x05, 0x14, 0xC1, 0x2D, 0x08}, 12},
    {0x51A'D0A0, {0xE9, 0x0B, 0x00, 0x00, 0x00}, 5},
};
struct Call {
    uintptr_t at;
    uint8_t old[5];
    place::Hook to;
};
const Call CALLS[] = {
    {0x151'1FE4, {0xE8, 0xC7, 0x00, 0x00, 0x00}, &moves_on},
    {0x151'1FE9, {0xE8, 0x12, 0x00, 0x00, 0x00}, &keeps_seconds},
    {0x288'0D62, {0xE8, 0xB9, 0x2B, 0x79, 0x00}, &loads_time},
};
struct Entry {
    uintptr_t at, end;
    uint8_t first[6];
    place::Hook to;
    uintptr_t* own;
};
const Entry ENTRIES[] = {
    {0x1AB'9B20, 0x1AB'9BDA, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC}, &set_time, &SET_TIME},
    {0x301'3AE0, 0x301'3AF4, {0x45, 0x89, 0xC1, 0x41, 0x89, 0xD0}, &set_date, &SET_DATE},
    {0x301'3930, 0x301'39D1, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x58}, &add_time, &ADD_TIME},
    {0x301'39E0, 0x301'3A49, {0x41, 0x56, 0x56, 0x57, 0x55, 0x53}, &on_to, &ON_TO},
    {0x288'0CB0, 0x288'0D4A, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28}, &saved, &SAVED},
};
// (Each: one look at sun, go home.)
struct Answer {
    uintptr_t at;
    uint8_t code[7];
    place::Hook to;
};
const Answer ANSWERS[] = {
    {0x3CE'30F0, {0x8B, 0x05, 0xD6, 0x9C, 0xE7, 0x06, 0xC3}, &own_year},
    {0x3CE'3100, {0x8B, 0x05, 0xD2, 0x9C, 0xE7, 0x06, 0xC3}, &own_second},
    {0x3CE'3110, {0x8B, 0x05, 0xB2, 0x9C, 0xE7, 0x06, 0xC3}, &own_month},
    {0x3CE'3120, {0x8B, 0x05, 0xAE, 0x9C, 0xE7, 0x06, 0xC3}, &own_minute},
    {0x3CE'3130, {0x8B, 0x05, 0x9A, 0x9C, 0xE7, 0x06, 0xC3}, &own_hour},
    {0x3CE'3140, {0x8B, 0x05, 0x7A, 0x9C, 0xE7, 0x06, 0xC3}, &own_weekday},
    {0x3CE'3150, {0x8B, 0x05, 0x6E, 0x9C, 0xE7, 0x06, 0xC3}, &own_day},
};
// (Here sky shown instead is taken.)
constexpr uintptr_t TAKES_INSTEAD = 0x237'1079;
constexpr uint8_t TAKES_INSTEAD_CODE[] = {0x8B, 0x05, 0x99, 0x53, 0x7D, 0x08, 0x85, 0xC0};

std::string place_clock() {
    const auto known = [](uintptr_t at, place::Code code) { return place::same(BASE + at, code); };
    const auto other = [](uintptr_t at) { return std::format("title+{:#x} is other code", at); };
    for (const Known& k : KNOWN)
        if (!known(k.at, {k.code.data(), k.size})) return other(k.at);
    for (const Call& c : CALLS)
        if (!known(c.at, c.old)) return other(c.at);
    for (const Entry& e : ENTRIES)
        if (!known(e.at, e.first)) return other(e.at);
    for (const Answer& a : ANSWERS)
        if (!known(a.at, a.code)) return other(a.at);
    for (const Entry& e : ENTRIES)
        if (const std::string no = place::detour_within(BASE + e.at, BASE + e.end, e.to, *e.own); !no.empty()) return no;
    for (const Answer& a : ANSWERS) {
        uintptr_t value = 0;
        if (const int32_t code = vicious_loader_replace(BASE + a.at, a.code, sizeof a.code, a.to.at, &value); code != 0) return hle::detour_error_text(code, value);
    }
    for (const Call& c : CALLS)
        if (const std::string no = place::call(BASE + c.at, c.old, c.to); !no.empty()) return no;
    return {};
}

// "still", "12", "12:00", "12:00+".
bool take_time(std::string_view s) {
    if (s == "still") {
        WAY = Way::Still;
        return true;
    }
    if (!s.empty() && s.back() == '+') {
        WAY = Way::GoesOn;
        s.remove_suffix(1);
    }
    const size_t colon = s.find(':');
    const std::optional<uint64_t> hour = hle::parse_unsigned(s.substr(0, colon));
    const std::optional<uint64_t> minute = colon == std::string_view::npos ? std::optional<uint64_t>(0) : hle::parse_unsigned(s.substr(colon + 1));
    if (!hour || !minute || *hour > 23 || *minute > 59) return false;
    AT = int32_t(*hour * 3600 + *minute * 60);
    return true;
}

// ---- (sky)

std::string PICK;
uint32_t PICKED = 0;  // the name's hash; 0: none picked

// (Name to number, small letters.)
uint32_t hash_of(std::string_view name) {
    uint32_t h = 0;
    for (const char c : name) {
        h += uint8_t(c >= 'A' && c <= 'Z' ? c + 32 : c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

// (Numbers of first skies. Empty: not there yet.)
std::string base_names() {
    std::string all;
    const uint32_t count = word<uint32_t>(WEATHER_COUNT);
    const uintptr_t at = word<uintptr_t>(WEATHERS_AT);
    if (!at || count < BASE_WEATHERS || count > 512) return all;
    for (uint32_t t = 0; t < BASE_WEATHERS; ++t)
        if (const uintptr_t what = *reinterpret_cast<const uintptr_t*>(at + size_t(t) * 0x38 + 0x30); what != 0)
            all += std::format(" {:08x}", *reinterpret_cast<const uint32_t*>(what));
    return all;
}

}  // namespace

OwnClock::OwnClock() { enter(); }
OwnClock::~OwnClock() { leave(); }

void before_weather() {
    if (PICKED == 0) return;
    static int32_t put = -1;
    static uint32_t rests = 0;
    if (rests > 0) {
        --rests;
        return;
    }
    const bool free = free_roam();
    const int32_t type = free ? weather::type_named(PICKED) : -1;
    volatile int32_t& instead = word<int32_t>(INSTEAD);
    if (type >= 0) {
        static bool said = false;
        if (!said) {
            said = true;
            hle::log(Level::Info, TARGET, std::format("weather: {} picked, weather {}", PICK, type));
        }
        instead = type;
        put = type;
        return;
    }
    if (put >= 0 && instead == put) instead = -1;
    put = -1;
    if (!free) return;
    // (No such sky, yet. Ask again later.)
    rests = 120;
    static bool missing = false;
    if (missing) return;
    if (const std::string names = base_names(); !names.empty()) {
        missing = true;
        hle::log(Level::Warn, TARGET, std::format("weather: no weather named {} ({:08x}); the base weathers are{}", PICK, PICKED, names));
    }
}

void install(uintptr_t base) {
    const std::string time = hle::env_trimmed("VICIOUS_TIME_OF_DAY").value_or("0");
    const std::string pick = hle::env_trimmed("VICIOUS_WEATHER_PICK").value_or("0");
    const bool times = !time.empty() && time != "0", picks = !pick.empty() && pick != "0";
    if (!times && !picks) return;
    BASE = base;
    const auto left_out = [](std::string_view what, const std::string& why) { hle::log(Level::Warn, TARGET, std::format("{}: left out: {}", what, why)); };
    // (Sky traps must stand first.)
    const std::string unhooked = weather::placed() ? "" : "the weather's own update is not hooked (VICIOUS_WEATHER_FIX)";
    if (times) {
        std::string no = unhooked;
        if (no.empty() && !take_time(time)) no = "\"" + time + "\" is no time (as 12:00, 12:00+ or still)";
        if (no.empty()) no = place_clock();
        // (Traps left open do nothing.)
        if (!no.empty()) left_out("time of day", no);
        else ON.store(true, std::memory_order_release);
    }
    if (picks) {
        const std::string snow = hle::env_trimmed("VICIOUS_SNOW").value_or("0");
        std::string no = unhooked;
        if (no.empty() && (snow == "2" || snow == "3")) no = "falling snow has its own sky";
        if (no.empty() && !place::same(base + TAKES_INSTEAD, place::Code(TAKES_INSTEAD_CODE))) no = std::format("title+{:#x} is other code", TAKES_INSTEAD);
        if (!no.empty()) return left_out("weather pick", no);
        PICK = pick;
        PICKED = hash_of(pick);
    }
}

}  // namespace vicious::app::worldpick
