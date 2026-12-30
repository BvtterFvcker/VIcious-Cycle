// The title's achievement requests kept on this PC, and the layer's own
// achievements (VICIOUS_ACHIEVEMENTS).
//
// The title asks for an achievement through one function of its platform
// layer (title+0x3db9950, reached from its achievements interface's table):
// it makes a request object (0x1d0 bytes), sets it up with the local user's
// index (under 4), the achievement's id (not -1) and the percent done
// (1..100; 100 unlocks), and starts it; the request then needs a signed-in
// Xbox Live context to go anywhere, which an offline PC does not have. At
// that function's entry, before any of the title's checks, the three values
// are read and the title goes on exactly as before (nothing is changed or
// skipped).
//
// Kept in one text file (saves\<title id>\achievements.txt), one line an
// achievement: its id, the most percent asked for and when that was first
// asked (UTC). A request for an achievement already at that percent or more
// changes nothing (the title asks again for ones already earned, for example
// when a save loads, and those count as seen again). The first time one
// reaches 100 a box slides up in the corner of the picture (vicious_gpu_note_
// earned): its icon (loading\achievements\<id>.png, else the logo), its name
// and its line from names.txt beside the icons (lines "id = name | line |
// how"), else its number. With all TITLES of the title's earned, WHOLE_SET
// follows.
//
// The layer's own have ids over OWN_AFTER. The title adds to its statistics
// through one function (title+0x9620b0: the statistic's key, two hashes first,
// and the amount); there a death, a bust and a kill are seen as they happen,
// and twice a second the save's totals are read (titlestats.h). A death is one
// or more adds to "deaths" within DEATH_APART of each other. The rest goes by
// the player's height, the clocks, the time played and a word typed (watch,
// watch_word). How far each is stands in the same file: "deaths = N", "played
// = seconds", "count <id> = n of goal", which the launcher shows as a bar, and
// so does the page of them over the game (F3, listed).
//
// The title keeps a table of its own (TABLE): the steps done and wanted of each,
// and whether it is earned. It is read right after a loaded save was put into
// it, and one entry of it after every step: so ones a save already has are kept
// here too, without a box, and "count <id>" stands for the title's as well. The
// table is never written.
//
// Placed only on the build the hook tables know, every byte relied on
// compared first. VICIOUS_ACHIEVEMENTS=0 or off: nothing placed; show:<id>,
// <id>...: the boxes of these once at the start, to look at them.
#include "app/achievements.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <ctime>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "app/place.h"
#include "app/titlestats.h"
#include "bridge/hle.h"
#include "bridge/gpupresent.h"
#include "core/paths.h"
#include "core/patient.h"
#include "core/text.h"
#include "hle/common.h"
#include "hle/options/achievements_page.h"

namespace vicious::app::achievements {

namespace fs = std::filesystem;

namespace {

using hle::Level;

constexpr const char* TARGET = "vicious::achievements";

// The request's maker: push r14; push rsi; push rdi; push rbp; push rbx.
constexpr uintptr_t START = 0x3DB'9950;
constexpr uint8_t START_ENTRY[6] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53};
// Inside it, what says it is that function: the request's size (mov edx,
// 0x1d0), the call of its constructor (title+0x3db9bf0) and the call of its
// setup (title+0x3db9c70, which takes the user, the id and the percent).
struct Check {
    uintptr_t at;
    uint8_t bytes[5];
};
constexpr Check CHECKS[] = {
    {0x3DB'9962, {0xBA, 0xD0, 0x01, 0x00, 0x00}},
    {0x3DB'9981, {0xE8, 0x6A, 0x02, 0x00, 0x00}},
    {0x3DB'99BE, {0xE8, 0xAD, 0x02, 0x00, 0x00}},
};
static_assert(0x3DB'9981 + 5 + 0x26A == 0x3DB'9BF0);
static_assert(0x3DB'99BE + 5 + 0x2AD == 0x3DB'9C70);

constexpr uint32_t USERS = 4;
constexpr uint32_t NO_ID = 0xFFFF'FFFFu;
constexpr uint32_t WHOLE = 100;
// The title's achievements are 1 to TITLES; WHOLE_SET is the layer's own, for
// all of them.
constexpr uint32_t TITLES = 54, WHOLE_SET = 0;

uintptr_t ORIGINAL = 0;

// The title's table: 55 entries (the first is the one for all), each 0x28 bytes
// with its id, the percent, the steps done and wanted, and earned in bit 0; the
// function every step goes through.
constexpr uintptr_t TABLE = 0x713'4028, STEP = 0x220'C530;
constexpr size_t ENTRY = 0x28, ENTRY_ID = 0x10, ENTRY_DONE = 0x18, ENTRY_WANTED = 0x1C, ENTRY_EARNED = 0x20;
constexpr uint32_t FIRST_HASH = 0xAF85'0E8D;
constexpr uint8_t STEP_CODE[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28};
uintptr_t BASE = 0, STEP_ORIGINAL = 0;

// The title's add to a statistic: push rsi; push rdi; sub rsp, 0x28; mov esi,
// edx; mov rdi, rcx; call title+0x203db0.
constexpr uintptr_t STAT_ADD = 0x96'20B0;
constexpr uint8_t STAT_ADD_CODE[16] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x89, 0xD6,
                                       0x48, 0x89, 0xCF, 0xE8, 0xF0, 0x1C, 0x8A, 0xFF};
constexpr size_t STAT_ADD_ENTRY = 6;
constexpr auto DEATH_APART = std::chrono::seconds(5);
constexpr auto LOOK_APART = std::chrono::milliseconds(500);
uintptr_t STAT_ADD_ORIGINAL = 0;

// The title's hashes of its statistics' names.
constexpr uint32_t DEATHS = 0xC17A'F4B3, KILLS = 0x9752'184E, BUSTED = 0x91F9'A755, STOLEN = 0x18A6'8431, HEADSHOTS = 0x52BC'41FA,
                   ROBBED = 0x3CC7'FBB1, INCAPACITATIONS = 0x993C'7B64;
constexpr uint32_t HUMAN = 0x4A7F'0E41, ANIMAL = 0x3A0E'B4FD, KNIFE = 0xB6A0'8329, MELEE = 0x3B8F'078A,
                   EXPLOSION = 0xDD91'088F, VEHICLE = 0xDD24'5B9C, SHOP = 0xDBE4'BF79;

// The layer's own have ids over this one, the title's none.
constexpr uint32_t OWN_AFTER = 100;
bool own(uint32_t id) { return id > OWN_AFTER; }

// Those for so many deaths of the player.
struct ByDeaths {
    uint32_t id, goal;
};
constexpr ByDeaths BY_DEATHS[] = {{101, 1},   {102, 3},   {103, 5},   {104, 10},  {105, 50},  {106, 100},
                                  {107, 125}, {108, 150}, {109, 200}, {110, 250}, {111, 300}, {112, 350},
                                  {113, 400}, {114, 500}, {115, 750}, {116, 1000}, {134, 99}};
// Those for a total of the title's statistics: name, sub (0: none), with
// `also`'s of the same sub (0: none).
struct ByTotal {
    uint32_t id, name, sub, also, goal;
};
constexpr ByTotal BY_TOTAL[] = {
    {120, BUSTED, 0, 0, 10},          {121, KILLS, MELEE, INCAPACITATIONS, 50},
    {123, STOLEN, VEHICLE, 0, 100},   {124, KILLS, HUMAN, 0, 500},              {125, KILLS, KNIFE, 0, 25},
    {126, KILLS, KNIFE, 0, 100},      {127, KILLS, ANIMAL, 0, 25},
    {132, KILLS, EXPLOSION, 0, 50},   {133, ROBBED, SHOP, 0, 25}};
// SESSION in one go; BACK_UP kills within BACK_UP_WITHIN of a death; OH_NO
// deaths within OH_NO_WITHIN; HOURS played in all; past 3 in the morning on
// this PC's clock; WORD typed; an animal killed between midnight and dawn; two
// heights; a death, a bust and a killed animal since the start; the first time
// in the world; the launcher's (it writes the line itself); ELVIS kills within
// ELVIS_WITHIN; RESPECT of all of them earned; ALIVE without a death; HAT
// bought or put on, and worn on the furthest island.
constexpr uint32_t LANDED_ID = 131, LANDED = 1000, HEADSHOTS_ID = 122, HEADSHOTS_WANTED = 100;
constexpr uint32_t HAT_ID = 118, ISLAND_ID = 119, SESSION_ID = 117, BACK_UP_ID = 128, OH_NO_ID = 129, HOURS_ID = 130,
                   LATE_ID = 135, WORD_ID = 136, NIGHT_ID = 137, HIGH_ID = 138, HIGHEST_ID = 139, FLORIDA_ID = 140, WORKS_ID = 141, ELVIS_ID = 143, RESPECT_ID = 144,
                   ALIVE_ID = 145;
constexpr auto SESSION = std::chrono::hours(6);
constexpr auto BACK_UP_WITHIN = std::chrono::minutes(3), OH_NO_WITHIN = std::chrono::minutes(10);
constexpr auto ELVIS_WITHIN = std::chrono::seconds(10);
constexpr uint32_t BACK_UP = 10, OH_NO = 3, ELVIS = 7, RESPECT = 25, HOURS = 50, HOUR_S = 3600, ALIVE_S = 2 * HOUR_S;
constexpr int LATE_FROM = 3, LATE_TO = 6, DAWN = 6;
constexpr float HIGH_M = 500, HIGHEST_M = 1000;
// The hat (the title's numbers in its shops' catalogue), one for each lead.
constexpr uint32_t HAT[] = {0xB7D9'3472, 0x310C'2F19};
// Lonely sand in south sea, two humps, gold card sleeps there. Big stone map knows it. Sixty steps of water more on each side.
// ASHORE: feet dry.
constexpr float ISLAND_X[2] = {-3904, -3392}, ISLAND_Y[2] = {-8256, -7744}, ASHORE = 1, STILL_M = 0.3f;
bool on_island(const float* place) {
    return place[2] >= ASHORE && place[0] >= ISLAND_X[0] && place[0] < ISLAND_X[1] && place[1] >= ISLAND_Y[0] &&
           place[1] < ISLAND_Y[1];
}
constexpr std::string_view WORD = "HESOYAM";
constexpr auto WORD_WITHIN = std::chrono::seconds(8);

using Clock = std::chrono::steady_clock;

struct Named {
    std::string name, line, how;
};
struct State {
    std::mutex lock;
    fs::path file;
    // The folder with the logo's pictures and the icons.
    fs::path pictures;
    std::map<uint32_t, Kept> kept;
    std::map<uint32_t, Named> names;
    uint32_t deaths = 0;
    std::optional<Clock::time_point> last_death;
    // How far each of the layer's own is, and its goal.
    struct Count {
        uint64_t n = 0, goal = 0;
    };
    std::map<uint32_t, Count> counts;
    // What the save says of shots landed and headshots, by weapon used since the start.
    std::map<uint32_t, std::map<uint32_t, uint64_t>> by_weapon;
    // The file is behind these; `due`: to be written now, by its own thread.
    bool behind = false, due = false;
    std::condition_variable wake;
    Clock::time_point looked;
    std::deque<Clock::time_point> deaths_at, kills_at;
    uint32_t kills_after_death = 0;
    uint64_t played_s = 0;
    uint32_t alive_s = 0;
    bool died = false, busted = false, animal = false;
    // The title's clock's hour, or -1.
    int hour = -1;
};
State& state() {
    static State* s = new State;
    return *s;
}

std::string now_utc() {
    const std::time_t t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
    gmtime_s(&tm, &t);
    char out[32];
    std::strftime(out, sizeof out, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return out;
}

std::optional<uint32_t> number(std::string_view s) {
    uint32_t v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc{} || r.ptr != s.data() + s.size() || s.empty()) return std::nullopt;
    return v;
}

std::string read_all(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// "id = name | line | how" lines (all but the name may be left out; one without
// how it is earned is hidden until it is); '#' starts a note line.
std::map<uint32_t, Named> parse_names(const std::string& text) {
    std::map<uint32_t, Named> out;
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        const std::string l = core::trimmed(line);
        if (l.empty() || l[0] == '#') continue;
        const size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        const auto id = number(core::trimmed(std::string_view(l).substr(0, eq)));
        const std::string rest = core::trimmed(std::string_view(l).substr(eq + 1));
        const size_t bar = rest.find('|');
        Named n{core::trimmed(std::string_view(rest).substr(0, bar)), {}, {}};
        if (bar != std::string::npos) {
            const std::string_view after = std::string_view(rest).substr(bar + 1);
            const size_t second = after.find('|');
            n.line = core::trimmed(after.substr(0, second));
            if (second != std::string_view::npos) n.how = core::trimmed(after.substr(second + 1));
        }
        if (!id || n.name.empty()) continue;
        out[*id] = std::move(n);
    }
    return out;
}

// What the file says now. Under the lock.
std::string file_text(const State& s) {
    std::vector<Kept> kept;
    kept.reserve(s.kept.size());
    for (const auto& [_, v] : s.kept) kept.push_back(v);
    std::string out = render(kept);
    if (s.deaths) out += "deaths = " + std::to_string(s.deaths) + "\r\n";
    if (s.played_s) out += "played = " + std::to_string(s.played_s) + "\r\n";
    for (const auto& [id, c] : s.counts) out += "count " + std::to_string(id) + " = " + std::to_string(c.n) + " of " + std::to_string(c.goal) + "\r\n";
    return out;
}

// Written whole beside the file, then put in its place. Without the lock: disk
// slow, game hunters wait at lock.
bool write_out(const fs::path& file, const std::string& text) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path next = file;
    next += L".new";
    {
        std::ofstream out(next, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << text;
        out.close();
        if (!out) return false;
    }
    uint32_t waited = 0;
    return core::patiently(100, waited, [&] { return MoveFileExW(next.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING) != 0; });
}

// The title's earned so far, or the layer's own.
size_t earned_count(const State& s, bool ours) {
    return size_t(std::count_if(s.kept.begin(), s.kept.end(), [&](const auto& k) {
        return k.second.percent >= WHOLE && (ours ? own(k.first) : k.first != WHOLE_SET && k.first <= TITLES);
    }));
}

// The number a kept file's line "<name> = <number>[ ...]" says, or 0.
uint64_t read_number(const std::string& text, const std::string& name) {
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos || core::trimmed(std::string_view(line).substr(0, eq)) != name) continue;
        const std::string rest = core::trimmed(std::string_view(line).substr(eq + 1));
        return number(std::string_view(rest).substr(0, rest.find(' '))).value_or(0);
    }
    return 0;
}

void show(const State& s, uint32_t id) {
    const auto n = s.names.find(id);
    const std::string number = id == WHOLE_SET ? "All of them" : "Number " + std::to_string(id);
    fs::path icon = s.pictures / "achievements" / (std::to_string(id) + ".png");
    std::error_code ec;
    if (!fs::exists(icon, ec)) icon = s.pictures / "logo.png";
    const bool ours = own(id);
    const size_t all =
        ours ? size_t(std::count_if(s.names.begin(), s.names.end(), [](const auto& k) { return own(k.first); })) : TITLES;
    vicious_gpu_note_earned(
        (n != s.names.end() ? n->second.name : number).c_str(), n != s.names.end() ? n->second.line.c_str() : "",
        (std::to_string(earned_count(s, ours)) + " of " + std::to_string(all)).c_str(), icon.c_str(),
        (s.pictures / "logo-snake.png").c_str());
}

// The file is to be written now. Under the lock.
void write_soon(State& s) {
    s.due = true;
    s.wake.notify_one();
}

// The one thread that writes the file.
void write_when_due() {
    State& s = state();
    std::unique_lock held(s.lock);
    for (bool said = false;;) {
        s.wake.wait(held, [&] { return s.due; });
        s.due = s.behind = false;
        const std::string text = file_text(s);
        const fs::path file = s.file;
        held.unlock();
        const bool wrote = write_out(file, text);
        if (!wrote && !said) {
            said = true;
            hle::log(Level::Warn, TARGET, "achievements: the file could not be written; tried again every 10 s (VICIOUS_ACHIEVEMENTS)");
        }
        held.lock();
        if (!wrote) s.behind = true;
    }
}

// `id` kept at `percent` from now; whether it is earned with that. Under the lock.
bool keep(State& s, uint32_t user, uint32_t id, uint32_t percent) {
    Kept& k = s.kept[id];
    const bool earned = percent >= WHOLE && k.percent < WHOLE;
    k = Kept{id, percent, now_utc()};
    write_soon(s);
    hle::log(earned ? Level::Info : Level::Debug, TARGET,
             "achievements: " + std::to_string(id) + (earned ? " earned" : " at " + std::to_string(percent) + "%") + ", user " +
                 std::to_string(user) + " (VICIOUS_ACHIEVEMENTS)");
    return earned;
}

bool whole(const State& s, uint32_t id) {
    const auto k = s.kept.find(id);
    return k != s.kept.end() && k->second.percent >= WHOLE;
}

void respect(State& s);
// One of the layer's own earned, once. Under the lock, as all below.
void earn(State& s, uint32_t id) {
    if (whole(s, id)) return;
    keep(s, 0, id, WHOLE);
    show(s, id);
    if (id != RESPECT_ID) respect(s);
}

// `id` is at `n` of `goal`: never back, the file later (watch) unless earned.
void reach(State& s, uint32_t id, uint64_t n, uint64_t goal) {
    State::Count& c = s.counts[id];
    n = std::min(n, goal);
    if (c.goal == goal && n <= c.n) return;
    c = {std::max(n, c.n), goal};
    s.behind = true;
    if (c.n >= goal) return earn(s, id);
    Kept& k = s.kept[id];
    const uint32_t percent = uint32_t(c.n * WHOLE / goal);
    if (percent > k.percent)
        k = Kept{id, percent, now_utc()};
    else if (k.percent == 0)
        s.kept.erase(id);
}

void respect(State& s) {
    reach(s, RESPECT_ID, uint64_t(std::count_if(s.kept.begin(), s.kept.end(), [](const auto& k) { return k.second.percent >= WHOLE; })),
          RESPECT);
}

void reach_deaths(State& s) {
    for (const ByDeaths& d : BY_DEATHS) reach(s, d.id, s.deaths, d.goal);
}

void florida(State& s) {
    if (s.died && s.busted && s.animal) earn(s, FLORIDA_ID);
}

// `now` put into `times`; how many of them are not older than `within`.
size_t lately(std::deque<Clock::time_point>& times, Clock::time_point now, Clock::duration within) {
    times.push_back(now);
    while (now - times.front() > within) times.pop_front();
    return times.size();
}

void asked(uint32_t user, uint32_t id, uint32_t percent) {
    State& s = state();
    std::lock_guard held(s.lock);
    if (const auto had = s.kept.find(id); had != s.kept.end() && percent <= had->second.percent) {
        hle::log(Level::Debug, TARGET,
                 "achievements: " + std::to_string(id) + " asked again at " + std::to_string(percent) + "% (kept at " +
                     std::to_string(had->second.percent) + "%), user " + std::to_string(user));
        return;
    }
    if (!keep(s, user, id, percent)) return;
    show(s, id);
    if (earned_count(s, false) == TITLES && !s.kept.contains(WHOLE_SET) && keep(s, user, WHOLE_SET, WHOLE)) show(s, WHOLE_SET);
    respect(s);
}

// One more death of the player.
void died(State& s, Clock::time_point now) {
    const bool same = s.last_death && now - *s.last_death < DEATH_APART;
    s.last_death = now;
    if (same) return;
    ++s.deaths;
    hle::log(Level::Info, TARGET, "achievements: the player died, " + std::to_string(s.deaths) + " so far (VICIOUS_ACHIEVEMENTS)");
    reach_deaths(s);
    if (lately(s.deaths_at, now, OH_NO_WITHIN) >= OH_NO) earn(s, OH_NO_ID);
    s.kills_after_death = s.alive_s = 0;
    s.died = true;
    florida(s);
    write_soon(s);
}

void killed(State& s, Clock::time_point now, uint32_t amount) {
    for (uint32_t i = 0; i < std::min(amount, ELVIS); ++i)
        if (lately(s.kills_at, now, ELVIS_WITHIN) >= ELVIS) earn(s, ELVIS_ID);
    if (s.last_death && now - *s.last_death <= BACK_UP_WITHIN && (s.kills_after_death += amount) >= BACK_UP) earn(s, BACK_UP_ID);
}

// In place of the title's add to a statistic: the title's own, then what it
// says of the player, and the save's totals, LOOK_APART from each other.
void stat_add(const uint32_t* key, uint32_t amount) {
    const uint32_t name = key[0], sub = key[1];
    using Fn = void (*)(const uint32_t*, uint32_t);
    reinterpret_cast<Fn>(STAT_ADD_ORIGINAL)(key, amount);
    State& s = state();
    const auto now = Clock::now();
    {
        std::lock_guard held(s.lock);
        if (int32_t(amount) > 0) {
            // A purchase counted for the thing bought.
            if (std::ranges::find(HAT, sub) != std::end(HAT) || std::ranges::find(HAT, name) != std::end(HAT)) earn(s, HAT_ID);
            if (name == DEATHS) died(s, now);
            if (name == BUSTED) s.busted = true, florida(s);
            if (name == KILLS && sub == HUMAN) killed(s, now, amount);
            if (name == KILLS && sub == ANIMAL) {
                s.animal = true;
                florida(s);
                if (s.hour >= 0 && s.hour < DAWN) earn(s, NIGHT_ID);
            }
        }
        if (now - s.looked < LOOK_APART) return;
        s.looked = now;
    }
    // Read without the lock: these are the title's functions.
    uint64_t totals[std::size(BY_TOTAL)];
    for (size_t i = 0; i < std::size(BY_TOTAL); ++i) {
        const ByTotal& b = BY_TOTAL[i];
        totals[i] = titlestats::total(b.name, b.sub) + (b.also ? titlestats::total(b.also, b.sub) : 0);
    }
    const uint64_t deaths = titlestats::total(DEATHS, 0);
    std::lock_guard held(s.lock);
    for (size_t i = 0; i < std::size(BY_TOTAL); ++i) reach(s, BY_TOTAL[i].id, totals[i], BY_TOTAL[i].goal);
    if (deaths > s.deaths) {
        s.deaths = uint32_t(std::min<uint64_t>(deaths, UINT32_MAX));
        hle::log(Level::Info, TARGET,
                 "achievements: the save says " + std::to_string(s.deaths) + " deaths of the player (VICIOUS_ACHIEVEMENTS)");
        reach_deaths(s);
    }
}

void world_there(State& s);

// (Old tribe does count spears that hit and skulls cracked, each spear kind on own bone. One spear, one mark: name of throw kept behind key. We look over shoulder.)
constexpr uintptr_t MARK_HIT = 0x16B'5C40, MARK_KILL = 0x331'0480;
constexpr uint8_t MARK_HIT_CODE[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0x48, 0x85, 0xD2, 0x74, 0x29};
constexpr uint8_t MARK_KILL_CODE[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x42, 0x20, 0x48, 0x85, 0xC0, 0x74, 0x73};
constexpr size_t MARK_HIT_ENTRY = 8, MARK_KILL_ENTRY = 7, LAST_THROW = 4;
constexpr uint32_t HITS = 0xBCB8'1C29;
uintptr_t MARK_HIT_ORIGINAL = 0, MARK_KILL_ORIGINAL = 0;

// One more of `name` with this weapon; the save's own number for it brings the ones from before.
void one_more(uint32_t id, uint32_t name, uint32_t weapon, uint64_t goal, const char* what) {
    const uint64_t bone = titlestats::total(name, weapon);
    State& s = state();
    std::lock_guard held(s.lock);
    auto& with = s.by_weapon[id];
    const bool first = with.empty();
    with[weapon] = bone;
    uint64_t all = 0;
    for (const auto& [_, n] : with) all += n;
    const uint64_t had = s.counts[id].n;
    reach(s, id, std::max(had + 1, all), goal);
    if (first)
        hle::log(Level::Info, TARGET,
                 std::string("achievements: ") + what + " are counted: " + std::to_string(had) + " before, " + std::to_string(bone) +
                     " in the save with this weapon, now " + std::to_string(s.counts[id].n) + " (VICIOUS_ACHIEVEMENTS)");
}

void mark_hit(uint32_t* key, void* event) {
    const uint32_t before = key[LAST_THROW];
    reinterpret_cast<void (*)(uint32_t*, void*)>(MARK_HIT_ORIGINAL)(key, event);
    if (key[0] == HITS && key[LAST_THROW] != before) one_more(LANDED_ID, HITS, key[1], LANDED, "shots landed");
}

void mark_kill(void* self, const uint8_t* event) {
    reinterpret_cast<void (*)(void*, const uint8_t*)>(MARK_KILL_ORIGINAL)(self, event);
    constexpr size_t HOW = 0x4A, WITH = 0x20;
    constexpr uint8_t SKULL = 8, NAMED = 4;
    const auto next = [](const uint8_t* at, size_t by) { return at ? *reinterpret_cast<const uint8_t* const*>(at + by) : nullptr; };
    if ((event[HOW] & SKULL) == 0) return;
    const uint8_t* const spear = next(next(next(event, WITH), 0x28), 0x10);
    if (spear == nullptr || (spear[0x20] & NAMED) == 0) return;
    uint32_t weapon = 0;
    std::memcpy(&weapon, spear + 8, sizeof weapon);
    if (weapon != 0) one_more(HEADSHOTS_ID, HEADSHOTS, weapon, HEADSHOTS_WANTED, "headshots");
}

// Said what is wrong, or empty.
std::string count_marks(uintptr_t base) {
    if (!place::same(base + MARK_HIT, MARK_HIT_CODE) || !place::same(base + MARK_KILL, MARK_KILL_CODE)) return "not this build's";
    const std::string hit = place::detour(base + MARK_HIT, place::Code(MARK_HIT_CODE).first(MARK_HIT_ENTRY), &mark_hit, MARK_HIT_ORIGINAL);
    const std::string kill = place::detour(base + MARK_KILL, place::Code(MARK_KILL_CODE).first(MARK_KILL_ENTRY), &mark_kill, MARK_KILL_ORIGINAL);
    return hit.empty() ? kill : hit;
}

// (World lies down: a hand or the menu. That is no life lived.)
constexpr uintptr_t LIES = 0xABB'E2E0, MENU = 0xABB'E2E1;
bool world_lies() {
    return BASE != 0 && (*reinterpret_cast<const volatile uint8_t*>(BASE + LIES) != 0 || *reinterpret_cast<const volatile uint8_t*>(BASE + MENU) != 0);
}

// Once a second: the time played, the clocks and the player's height.
void watch() {
    uint32_t here_s = 0;
    State& s = state();
    const auto start = Clock::now();
    bool said = false;
    float before[3] = {};
    for (uint32_t second = 1;; ++second) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        float place[4] = {};
        int32_t clock[2] = {};
        const uint32_t got = vicious_hle_player_place(place, clock);
        uint32_t items = 0;
        const int32_t hat = (got & 1) != 0 ? vicious_hle_player_has(HAT, uint32_t(std::size(HAT)), &items) : -1;
        const bool on_foot = vicious_hle_player_on_foot() == 1;
        // A boat run aground stands still too.
        const bool still = std::hypot(place[0] - before[0], place[1] - before[1], place[2] - before[2]) < STILL_M;
        std::copy(place, place + 3, before);
        if (items != 0 && !said) {
            said = true;
            hle::log(Level::Info, TARGET,
                     "achievements: what the player wears can be read, " + std::to_string(items) + " things; " +
                         (on_foot ? "on foot" : "in a vehicle or not known") + " (VICIOUS_ACHIEVEMENTS)");
        }
        const std::time_t t = std::time(nullptr);
        std::tm here{};
        localtime_s(&here, &t);
        std::lock_guard held(s.lock);
        s.hour = (got & 2) != 0 ? clock[0] : -1;
        if (Clock::now() - start >= SESSION) earn(s, SESSION_ID);
        // (Not first breath: wall is painted a moment after waking. Once more later.)
        here_s = (got & 1) != 0 ? here_s + 1 : 0;
        if (here_s == 3 || here_s == 20) world_there(s);
        if ((got & 1) != 0) {
            earn(s, WORKS_ID);
            if (!world_lies()) {
                reach(s, HOURS_ID, ++s.played_s / HOUR_S, HOURS);
                if (++s.alive_s >= ALIVE_S) earn(s, ALIVE_ID);
            }
            if (here.tm_hour >= LATE_FROM && here.tm_hour < LATE_TO) earn(s, LATE_ID);
            if (place[2] >= HIGH_M) earn(s, HIGH_ID);
            if (place[2] >= HIGHEST_M) earn(s, HIGHEST_ID);
            if (hat > 0) earn(s, HAT_ID);
            if (hat == 2 && (on_foot || still) && on_island(place)) earn(s, ISLAND_ID);
        }
        if (second % 10 == 0 && (s.behind || (got & 1) != 0)) write_soon(s);
    }
}

// 1234567 as "1,234,567".
std::string grouped(uint64_t n) {
    std::string out = std::to_string(n);
    for (size_t i = out.size(); i > 3; i -= 3) out.insert(i - 3, 1, ',');
    return out;
}

// All of them as they stand, by their number, for the page over the game: the
// same as the launcher's list says.
std::vector<hle::options::Achievement> listed() {
    State& s = state();
    std::lock_guard held(s.lock);
    std::map<uint32_t, Named> all = s.names;
    for (const auto& [id, _] : s.kept) all.try_emplace(id, Named{"Number " + std::to_string(id), {}, {}});
    std::vector<hle::options::Achievement> out;
    out.reserve(all.size());
    for (const auto& [id, n] : all) {
        const auto kept = s.kept.find(id);
        const uint32_t percent = kept != s.kept.end() ? kept->second.percent : 0;
        hle::options::Achievement a;
        a.earned = percent >= WHOLE;
        a.ours = own(id);
        a.hidden = !a.earned && n.how.empty() && s.names.contains(id);
        a.name = a.hidden ? "Hidden" : n.name;
        a.line = a.hidden ? "It shows once you earn it." : a.earned ? n.line : n.how;
        if (!a.hidden) a.icon = (s.pictures / "achievements" / (std::to_string(id) + ".png")).wstring();
        const auto stands = [&](uint64_t done, uint64_t of) { a.part = std::min(float(done) / float(of), 1.0f); };
        const auto count = s.counts.find(id);
        if (a.earned) {
            a.right = kept->second.when.substr(0, 10);
        } else if (id == WHOLE_SET) {
            const size_t had = earned_count(s, false);
            stands(had, TITLES);
            a.right = std::to_string(had) + " of " + std::to_string(TITLES);
        } else if (count != s.counts.end() && count->second.goal != 0) {
            stands(count->second.n, count->second.goal);
            a.right = grouped(count->second.n) + " of " + grouped(count->second.goal);
        } else if (!a.ours && percent != 0) {
            stands(percent, WHOLE);
            a.right = std::to_string(percent) + "%";
        }
        out.push_back(std::move(a));
    }
    return out;
}

// WORD typed in the title's window: its letters one after the other, the whole
// within WORD_WITHIN; ends with it earned.
void watch_word() {
    size_t next = 0;
    bool was_down = false;
    auto first = Clock::now();
    for (;;) {
        DWORD process = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &process);
        if (process != GetCurrentProcessId()) {
            next = 0;
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            continue;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        const auto now = Clock::now();
        if (next != 0 && now - first > WORD_WITHIN) next = 0;
        const bool down = GetAsyncKeyState(WORD[next]) < 0;
        if (!down || was_down) {
            was_down = down;
            continue;
        }
        if (next == 0) first = now;
        was_down = false;
        if (++next < WORD.size()) continue;
        State& s = state();
        std::lock_guard held(s.lock);
        earn(s, WORD_ID);
        return;
    }
}

// Whether the table is the one known; the title fills it as it starts.
bool table_known() {
    static const bool known = [] {
        uint32_t first[3];
        std::memcpy(first, reinterpret_cast<const void*>(BASE + TABLE + ENTRY + 8), sizeof first);
        const bool is = first[0] == FIRST_HASH && first[1] == 1 && first[2] == 1;
        if (!is) hle::log(Level::Warn, TARGET, "achievements: the title's table is not the one known; its steps are not read");
        return is;
    }();
    return known;
}

// The title's `id` (1 to TITLES) as its table has it. Under the lock; whether the save had one earned that was not kept.
bool from_table(State& s, uint32_t id) {
    const auto word = [&](size_t field) {
        uint32_t v;
        std::memcpy(&v, reinterpret_cast<const void*>(BASE + TABLE + id * ENTRY + field), sizeof v);
        return v;
    };
    if (word(ENTRY_ID) != id) return false;
    const uint32_t done = word(ENTRY_DONE), wanted = word(ENTRY_WANTED);
    const bool earned = (word(ENTRY_EARNED) & 1) != 0;
    if (wanted > 1 && wanted < 1'000'000) {
        State::Count& c = s.counts[id];
        const uint64_t n = earned ? wanted : std::min(done, wanted);
        if (c.goal != wanted || n > c.n) c = {std::max<uint64_t>(n, c.n), wanted}, s.behind = true;
    }
    if (!earned || whole(s, id)) return false;
    s.kept[id] = Kept{id, WHOLE, now_utc()};
    s.behind = true;
    return true;
}

// (Man woke in world: read whole wall once. Lock held by who calls.)
void world_there(State& s) {
    if (BASE == 0 || STEP_ORIGINAL == 0 || !table_known()) return;
    size_t found = 0, earned = 0;
    for (uint32_t id = 1; id <= TITLES; ++id) {
        found += from_table(s, id);
        earned += whole(s, id);
    }
    hle::log(Level::Info, TARGET, "achievements: a save was loaded: " + std::to_string(earned) + " of " + std::to_string(TITLES) + " earned, " +
                                      std::to_string(found) + " of them first seen in it (VICIOUS_ACHIEVEMENTS)");
    if (found) respect(s);
    if (earned == TITLES && !s.kept.contains(WHOLE_SET) && keep(s, 0, WHOLE_SET, WHOLE)) show(s, WHOLE_SET);
}

uintptr_t step(uintptr_t index, uintptr_t entry, uintptr_t source, uintptr_t d) {
    const uintptr_t r = reinterpret_cast<uintptr_t (*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t)>(STEP_ORIGINAL)(index, entry, source, d);
    const uintptr_t at = entry - (BASE + TABLE);
    if (at % ENTRY == 0 && at / ENTRY >= 1 && at / ENTRY <= TITLES && table_known()) {
        State& s = state();
        std::lock_guard held(s.lock);
        // (An unlock is told by the request, with its box.)
        const uint32_t id = uint32_t(at / ENTRY);
        uint32_t flags;
        std::memcpy(&flags, reinterpret_cast<const void*>(entry + ENTRY_EARNED), sizeof flags);
        if ((flags & 1) == 0) from_table(s, id);
    }
    return r;
}

// In place of the request's maker: its values read, then the title's own.
// The four argument registers go on as they came (it reads no other).
uint64_t start(uint64_t handle, uint64_t user, uint64_t id, uint64_t percent) {
    const uint32_t u = uint32_t(user), i = uint32_t(id), p = uint32_t(percent);
    // The same tests the title's setup makes before it keeps them.
    if (u < USERS && i != NO_ID && i != WHOLE_SET && p >= 1 && p <= WHOLE) asked(u, i, p);
    using Fn = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t);
    return reinterpret_cast<Fn>(ORIGINAL)(handle, user, id, percent);
}

}  // namespace

std::vector<Kept> parse(const std::string& text) {
    std::vector<Kept> out;
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        const std::string l = core::trimmed(line);
        if (l.empty() || l[0] == '#') continue;
        // id = percent when
        const size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        const auto id = number(core::trimmed(std::string_view(l).substr(0, eq)));
        const std::string rest = core::trimmed(std::string_view(l).substr(eq + 1));
        const size_t sp = rest.find(' ');
        const auto percent = number(sp == std::string::npos ? rest : rest.substr(0, sp));
        if (!id || !percent || *percent == 0 || *percent > WHOLE) continue;
        Kept k{*id, *percent, sp == std::string::npos ? std::string() : core::trimmed(std::string_view(rest).substr(sp + 1))};
        const auto same = std::find_if(out.begin(), out.end(), [&](const Kept& o) { return o.id == k.id; });
        if (same == out.end())
            out.push_back(std::move(k));
        else if (k.percent > same->percent)
            *same = std::move(k);
    }
    std::sort(out.begin(), out.end(), [](const Kept& a, const Kept& b) { return a.id < b.id; });
    return out;
}

std::string render(const std::vector<Kept>& kept) {
    std::vector<Kept> sorted = kept;
    std::sort(sorted.begin(), sorted.end(), [](const Kept& a, const Kept& b) { return a.id < b.id; });
    std::string out =
        "# Achievements the game asked for on this PC: id = percent (100 earned), when it was first asked (UTC).\r\n";
    for (const Kept& k : sorted) {
        out += std::to_string(k.id) + " = " + std::to_string(k.percent);
        if (!k.when.empty()) out += " " + k.when;
        out += "\r\n";
    }
    return out;
}

void install(uintptr_t base, const fs::path& file) {
    const auto v = hle::env_trimmed("VICIOUS_ACHIEVEMENTS");
    if (v && (*v == "0" || *v == "off")) {
        hle::log(Level::Info, TARGET, "achievements: not kept (VICIOUS_ACHIEVEMENTS=0)");
        return;
    }
    for (const Check& c : CHECKS)
        if (!place::same(base + c.at, c.bytes)) {
            hle::log(Level::Warn, TARGET,
                     "achievements: the request's maker is not this build's (title+" + hle::hex(c.at) +
                         "); not kept (VICIOUS_ACHIEVEMENTS)");
            return;
        }
    State& s = state();
    {
        std::lock_guard held(s.lock);
        s.file = file;
        s.pictures = core::project_folder() / "loading";
        const std::string text = read_all(file);
        for (Kept& k : parse(text)) s.kept[k.id] = std::move(k);
        s.deaths = uint32_t(read_number(text, "deaths"));
        s.played_s = read_number(text, "played");
        const auto counted = [&](uint32_t id, uint64_t goal) { s.counts[id] = {read_number(text, "count " + std::to_string(id)), goal}; };
        for (const ByDeaths& d : BY_DEATHS) counted(d.id, d.goal);
        for (const ByTotal& b : BY_TOTAL) counted(b.id, b.goal);
        counted(HOURS_ID, HOURS);
        counted(LANDED_ID, LANDED);
        counted(HEADSHOTS_ID, HEADSHOTS_WANTED);
        counted(RESPECT_ID, RESPECT);
        // (Scratches of game's own from last time: bring along.)
        for (uint32_t id = 1; id <= TITLES; ++id) {
            const std::string name = "\ncount " + std::to_string(id) + " = ";
            const size_t at = text.find(name);
            unsigned long long n = 0, goal = 0;
            if (at != std::string::npos && sscanf_s(text.c_str() + at + name.size(), "%llu of %llu", &n, &goal) == 2 && goal > 1 && n <= goal)
                s.counts[id] = {n, goal};
        }
        s.behind = true;
        s.names = parse_names(read_all(s.pictures / "achievements" / "names.txt"));
    }
    if (const std::string error = place::detour(base + START, START_ENTRY, &start, ORIGINAL); !error.empty()) {
        hle::log(Level::Warn, TARGET,
                 "achievements: the request's maker left as it is (" + error + "); not kept (VICIOUS_ACHIEVEMENTS)");
        return;
    }
    std::string counted = "the player's deaths counted";
    if (!place::same(base + STAT_ADD, STAT_ADD_CODE))
        counted = "the player's deaths not counted (title+" + hle::hex(STAT_ADD) + " is not this build's)";
    else if (const std::string error = place::detour(base + STAT_ADD, place::Code(STAT_ADD_CODE).first(STAT_ADD_ENTRY), &stat_add,
                                                     STAT_ADD_ORIGINAL);
             !error.empty())
        counted = "the player's deaths not counted (" + error + ")";
    BASE = base;
    std::string table = "not this build's";
    if (place::same(base + STEP, STEP_CODE)) table = place::detour(base + STEP, place::Code(STEP_CODE).first(8), &step, STEP_ORIGINAL);
    if (!table.empty()) counted += ", the steps and a loaded save's not read (" + table + ")";
    if (const std::string why = count_marks(base); !why.empty()) counted += ", shots landed and headshots not counted (" + why + ")";
    if (!titlestats::install(base)) counted += ", the save's totals not read (the title's functions are not this build's)";
    std::thread(write_when_due).detach();
    std::thread(watch).detach();
    hle::options::achievements_from(&listed);
    std::unique_lock held(s.lock);
    if (!whole(s, WORD_ID)) std::thread(watch_word).detach();
    respect(s);
    reach_deaths(s);
    if (v && v->starts_with("show:")) {
        std::istringstream ids(v->substr(5));
        for (std::string id; std::getline(ids, id, ',');)
            if (const auto n = number(core::trimmed(id))) show(s, *n);
    }
    const size_t earned = size_t(
        std::count_if(s.kept.begin(), s.kept.end(), [](const auto& k) { return k.second.percent >= WHOLE; }));
    hle::log(Level::Info, TARGET,
             "achievements: the game's requests kept on this PC, " + std::to_string(earned) + " earned and " +
                 std::to_string(s.kept.size() - earned) + " under way so far, " + std::to_string(s.names.size()) +
                 " names; " + counted + ", " + std::to_string(s.deaths) + " so far (VICIOUS_ACHIEVEMENTS)");
}

}  // namespace vicious::app::achievements
