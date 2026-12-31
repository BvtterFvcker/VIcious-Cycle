// Plants where big-beast own code points at some bone bad paw, drop good paw.
//
// Each is a call of the title's that goes through a function here, which does what the title does and mends the
// One thing that asleep. Big beast's pebbles sniffed side by side head; plant whose pebbles other ones walked off as
// it and howled out in smoke scroll.
#include "app/titlefixes.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <initializer_list>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "app/place.h"
#include "core/steps.h"
#include "bridge/gpumem.h"
#include "core/looks.h"
#include "hle/common.h"
#include "hle/guards/guards.h"

namespace vicious::app::titlefixes {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_titlefixes";
uintptr_t g_base = 0;

void said(uintptr_t rva, const char* what, const std::string& why) {
    if (why.empty())
        hle::log(Level::Debug, TARGET, std::format("fix: title+{:#x} ({})", rva, what));
    else
        hle::log(Level::Warn, TARGET, std::format("fix: title+{:#x} ({}) not placed: {}", rva, what, why));
}

// Phone in hand. Script lays squint of own for glow of hunting ground and grabs it away one more sun; for both big
// beast dawns exposure afresh for three sunrises, as behind hack, and full belly painting steps brighter or darker on
// that sunrise. Squint still sheds skin; exposure trots on from where it.
constexpr uint32_t PHONE_LOOK = 0x89fc'4a95;
constexpr uint32_t AFRESH = 3;  // Sunrises
std::atomic<bool> g_phone{false};
template <class F>
void exposure_kept(F&& change) {
    const std::atomic_ref left(*reinterpret_cast<uint32_t*>(g_base + 0x765'9800));  // Sunrises walked off to dawn afresh
    const uint32_t before = left.load(std::memory_order_relaxed);
    change();
    uint32_t now = AFRESH;
    left.compare_exchange_strong(now, before, std::memory_order_relaxed);
}
void look_set(uint32_t look) {
    const auto set = [&] { reinterpret_cast<void (*)(uint32_t)>(g_base + 0x3c2'3680)(look); };
    const bool phone = look == PHONE_LOOK;
    g_phone.store(phone, std::memory_order_relaxed);
    phone ? exposure_kept(set) : set();
}
void look_cleared() {
    const auto clear = [] { reinterpret_cast<void (*)()>(g_base + 0x3c3'5f40)(); };
    g_phone.exchange(false, std::memory_order_relaxed) ? exposure_kept(clear) : clear();
}

// Pond, fountain and hot tub foam. What stirs wet scratched into one of two banks (two managers of them), and chore
// turns banks one time sunrise; wet dance, bone noted on other hunter, heaps on own with empty paw to marching order
// two. Where marching order sheds skin from one sunrise to one behind, one turn digs out two sunrises's foam in bank
// and other empty paw: it doubles and lets fall out. This rock each turn digs out one dance's: what dance heaps on
// hoarded home on hunter and handed in full belly at dusk; as bank dance's old news, it squats for one behind turn,
// that heaps on it to bank just emptied. (turn wanders in home with both managers' knots clutched, and they grabbed
// one more sun by their holder. This bark scroll's knot each moon grabbed before big beast's.) Two dances with no
// turn betwixt them, as in pause: older lay trots in in one breath, as big beast it.
struct Stir {
    alignas(16) uint8_t record[0xb0];
    uintptr_t manager;
};
struct Foam {
    std::mutex lock;
    bool in_bank = false, waits = false;
    std::vector<Stir> waiting;
    uint64_t none = 0, one = 0, more = 0;  // What turns dug out, as wet smeared
    uint32_t found = 0;                    // Dances in bank
    bool drawn = false;                    // Turn before dug out some
};
Foam& foam() {
    static Foam f;
    return f;
}
std::atomic<uintptr_t> ADD_STIR{0}, TURN_BANKS{0}, WATER_SPAN{0};
thread_local std::vector<Stir>* t_kept = nullptr;

void add_all(const std::vector<Stir>& set) {
    const auto add = reinterpret_cast<uint64_t (*)(uintptr_t, const void*)>(ADD_STIR.load(std::memory_order_acquire));
    for (const Stir& s : set) add(s.manager, s.record);
}
uint64_t stir_added(uintptr_t manager, const void* record) {
    if (!t_kept)
        return reinterpret_cast<uint64_t (*)(uintptr_t, const void*)>(ADD_STIR.load(std::memory_order_acquire))(manager, record);
    Stir& s = t_kept->emplace_back();
    std::memcpy(s.record, record, sizeof s.record);
    s.manager = manager;
    return 1;
}
void water_pass(uint32_t index) {
    static thread_local std::vector<Stir> mine;
    mine.clear();
    t_kept = &mine;
    reinterpret_cast<void (*)(uint32_t)>(g_base + 0x262'3bd0)(index);
    t_kept = nullptr;
    Foam& f = foam();
    std::lock_guard hold(f.lock);
    if (!f.in_bank) {
        f.in_bank = true;
        f.found = 1;
        return add_all(mine);
    }
    if (f.waits) {
        add_all(f.waiting);
        ++f.found;
    }
    f.waiting.swap(mine);
    f.waits = true;
}
void banks_turned(uintptr_t managers) {
    Foam& f = foam();
    std::lock_guard hold(f.lock);
    reinterpret_cast<void (*)(uintptr_t)>(TURN_BANKS.load(std::memory_order_acquire))(managers);
    if (f.found != 0 || f.drawn) {
        ++(f.found == 0 ? f.none : f.found == 1 ? f.one : f.more);
        if (const uint64_t all = f.none + f.one + f.more; all >= 1024 && (all & (all - 1)) == 0)
            hle::log(Level::Info, TARGET,
                     std::format("water's foam: of {} turns {} found one pass, {} none, {} two or more", all, f.one, f.none, f.more));
    }
    f.drawn = f.found != 0;
    f.in_bank = f.waits;
    f.found = f.waits;
    if (!f.waits) return;
    f.waits = false;
    add_all(f.waiting);
    f.waiting.clear();
}

// The number of a bank's records is read once with the manager's lock held, where they are copied for the card, and
// Seven sun times more without it as same dance bone noted: turn betwixt two of them tossed fire spirit other tally
// than it bone notes. Within dance later ones snatch tally of twin.
struct Counts {
    bool in = false;
    uint32_t n = 0;
    uintptr_t manager[2]{};
    uint32_t count[2]{};
};
thread_local Counts t_counts;
uint32_t stirs_in(uintptr_t manager) { return reinterpret_cast<uint32_t (*)(uintptr_t)>(g_base + 0x62'b420)(manager); }
uint32_t stirs_copied(uintptr_t manager) {
    const uint32_t count = stirs_in(manager);
    Counts& c = t_counts;
    if (!c.in) return count;
    uint32_t i = 0;
    while (i < c.n && c.manager[i] != manager) ++i;
    if (i == 2) return count;
    c.manager[i] = manager;
    c.count[i] = count;
    c.n = std::max(c.n, i + 1);
    return count;
}
uint32_t stirs_again(uintptr_t manager) {
    const Counts& c = t_counts;
    for (uint32_t i = 0; c.in && i < c.n; ++i)
        if (c.manager[i] == manager) return c.count[i];
    return stirs_in(manager);
}
void water_span(uint32_t index) {
    t_counts = {.in = true};
    reinterpret_cast<void (*)(uint32_t)>(WATER_SPAN.load(std::memory_order_acquire))(index);
    t_counts.in = false;
}

void foam_in_order(uintptr_t base) {
    constexpr uint8_t ADD[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53};
    constexpr uint8_t TURN[] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x28};
    constexpr uint8_t SPAN[] = {0x53, 0x48, 0x83, 0xec, 0x20};
    // Dance grabbed over tail: without two others it hoard what nobody heaps on.
    std::string why = place::detour(base + 0xed'0890, ADD, &stir_added, ADD_STIR);
    if (why.empty()) why = place::detour(base + 0x39'5990, TURN, &banks_turned, TURN_BANKS);
    if (why.empty()) why = place::call(base + 0xa8'de37, {0xe8, 0x94, 0x5d, 0xb9, 0x01}, &water_pass);
    said(0xa8'de37, "the water's foam in order", why);
    why = place::detour(base + 0xa8'dde0, SPAN, &water_span, WATER_SPAN);
    if (why.empty()) why = place::call(base + 0x62'aef0, {0xe8, 0x2b, 0x05, 0x00, 0x00}, &stirs_copied);
    said(0x62'aef0, "the foam's number", why);
    if (!why.empty()) return;
    struct Read {
        uint32_t at;
        uint8_t code[5];
    };
    static constexpr Read READS[] = {
        {0x62'ad32, {0xe8, 0xe9, 0x06, 0x00, 0x00}},  {0x88'cf4a, {0xe8, 0xd1, 0xe4, 0xd9, 0xff}},
        {0x153'4db0, {0xe8, 0x6b, 0x66, 0x0f, 0xff}}, {0xaa'3aaa, {0xe8, 0x71, 0x79, 0xb8, 0xff}},
        {0x1fe'3b4e, {0xe8, 0xcd, 0x78, 0x64, 0xfe}}, {0xd3'0f0e, {0xe8, 0x0d, 0xa5, 0x8f, 0xff}},
        {0xd3'0fcf, {0xe8, 0x4c, 0xa4, 0x8f, 0xff}}};
    for (const Read& r : READS) said(r.at, "the foam's number again", place::call(base + r.at, r.code, &stirs_again));
}

// If so lever `name` lay to 1 (each of these asleep if no it).
bool asked(const char* name) {
    const auto v = hle::env_trimmed(name);
    return v && *v == "1";
}

// How farthest models wander in in (VICIOUS_SOFT_FAR=1 or 2, asleep if no lay). Big beast paint strokes simplest
// models of far ground, boulders and woods over stretch and with curve sunrise's berrys toss (slod_fade_range at
// notch 0x570, slod_fade_power at 0x571); down hill 0, as sun times of day walk off them, models' own pup long
// stretch and steep
// curve count. The frame's values are copied for drawing once a frame (the call at title+0x22'9b18): in that copy, and
// Just where big beast walked off them crack, stretch longer and curve flatter, so shed skin of shape blends in.
constexpr size_t FAR_RANGE = 0x570, FAR_POWER = 0x571;
struct FarFade {
    float range, power;
};
constexpr FarFade FAR_FADES[] = {{0.5f, 4.0f}, {1.0f, 2.5f}};
const FarFade* g_far_fade = nullptr;

void* values_copied(float* to, const float* from, size_t bytes) {
    std::memcpy(to, from, bytes);
    if (bytes > FAR_POWER * sizeof(float)) {
        if (to[FAR_RANGE] < 0.0f) to[FAR_RANGE] = g_far_fade->range;
        if (to[FAR_POWER] < 0.0f) to[FAR_POWER] = g_far_fade->power;
    }
    return to;
}

void far_fade(uintptr_t base) {
    const auto v = hle::env_trimmed("VICIOUS_SOFT_FAR");
    if (!v || (*v != "1" && *v != "2")) return;
    g_far_fade = &FAR_FADES[*v == "2"];
    said(0x22'9b18, "the farthest models' fade", place::call(base + 0x22'9b18, {0xe8, 0x43, 0x6a, 0xd1, 0x05}, &values_copied));
}

// Big beast's own squint, as man grunts for for it. Big beast drops sunrise's squint in one pack from sun times of
// day and sheds skin laid over them (title+0x49'4ca0 tail limb, on fresh news hunter): 1407 tallys at
// title+0xab4'8d40, each named by scent in stone table at title+0x65d'9a20. Good paw behind it, and just grunted for
// ones:
//
// - VICIOUS_CLEAR_WATER=1: wet no moon smeared by low fineness form; 2: two squint thru it as well.
// - VICIOUS_ROUGH_MIRRORS=1 or 2: how rough surface and still mirror by traced spear of lights. Big beast clutches
//   that fence line at title+0x6b4'df60 (two tallys it scratches anew with fineness heights, on other hunter): they
//   squinted in one breath sunrise and scratched one more sun where they big beast's.
constexpr uint8_t LOOK_ENTRY[] = {0x56, 0x48, 0x83, 0xec, 0x20};
constexpr uintptr_t LOOK = 0xab4'8d40, LOOK_NAMES = 0x65d'9a20, ROUGHEST = 0x6b4'df60;
struct LookValue {
    uint32_t index, name;
    float value;
    int from;  // Head height of VICIOUS_CLEAR_WATER that lays it
};
constexpr LookValue WATER[] = {{1307, 0x1b16'9182, 0.0f, 1}, {1252, 0x462c'73fe, 1.0f, 2}};
constexpr std::array<float, 2> MIRRORS_TO[] = {{0.55f, 0.70f}, {0.85f, 1.0f}};
int g_water = 0, g_mirrors = 0;
std::atomic<uintptr_t> LOOK_CHANGED{0};

void look_changed() {
    reinterpret_cast<void (*)()>(LOOK_CHANGED.load(std::memory_order_acquire))();
    for (const LookValue& w : WATER)
        if (g_water >= w.from) reinterpret_cast<float*>(g_base + LOOK)[w.index] = w.value;
    if (g_mirrors) {
        const std::atomic_ref limit(*reinterpret_cast<uint64_t*>(g_base + ROUGHEST));
        const uint64_t want = std::bit_cast<uint64_t>(MIRRORS_TO[g_mirrors - 1]);
        // (0 till big beast's heights sniff.)
        if (const uint64_t now = limit.load(std::memory_order_relaxed); now != 0 && now != want)
            limit.store(want, std::memory_order_relaxed);
    }
}

void look_asked(uintptr_t base) {
    const auto level = [](const char* name) {
        const auto v = hle::env_trimmed(name);
        return v == "1" ? 1 : v == "2" ? 2 : 0;
    };
    g_water = level("VICIOUS_CLEAR_WATER");
    g_mirrors = level("VICIOUS_ROUGH_MIRRORS");
    if (!g_water && !g_mirrors) return;
    std::string why;
    for (const LookValue& w : WATER) {
        const auto* const row = reinterpret_cast<const uint32_t*>(base + LOOK_NAMES + 24 * uintptr_t(w.index));
        if (row[0] != w.index || row[1] != w.name) why = "the look's names are another build's";
    }
    if (why.empty()) why = place::detour(base + 0x49'4ca0, LOOK_ENTRY, &look_changed, LOOK_CHANGED);
    said(0x49'4ca0, "the look, changed", why);
    if (why.empty())
        hle::log(Level::Info, TARGET, std::format("the look: clear water {}, rough surfaces that mirror {} (0: the title's own)", g_water, g_mirrors));
}

// Sky mood out of cave missions. Big beast's trail of sky moods (tally title+0xab4'5e80, bone notes of 0x38 pebbles
// at title+0xab4'5eb8: preset at +0x28; at +0x30 what describes clan, scent head) wakes with seventeen base sky
// moods; ones of own schedule stand at tail of them, and of those nearly all of wet clan call sound preset with no
// rain in it (amount at preset+0x18): sky and glow shed skin and no rain falls. Howled out in smoke scroll; with
// VICIOUS_RAIN=1 big-beast own plant for fixed amount (title+0x9e6'ffd0, two tallys, rain their mean; down hill 0: as
// sky mood it) grabs amount of base sky mood of that clan as such sky mood in swing, blended as big beast blends two
// sky moods, and tossed home behind. Mission's sky mood and cutscene's stay as they.
constexpr uint32_t BASE_WEATHERS = 17, MOST_WEATHERS = 512;
struct Wet {
    uint32_t kind, base;
};
constexpr Wet WET[] = {{0x54a6'9840, 8},  {0xb677'829f, 8},  {0x7d71'0bf6, 10}, {0xe7cb'5783, 10},
                       {0x7c1c'4a13, 10}, {0x606d'fa69, 10}, {0xe726'79d5, 12}, {0x031e'5073, 12},
                       {0x995c'7f44, 7},  {0x6515'd1fa, 11}, {0x320d'0951, 11}};
struct Weather {
    float rain = 0.0f;  // What falls with it
    float due = 0.0f;   // What, by clan
};
std::vector<Weather> g_weathers;
bool g_rain_on = false;

// Each sky mood's amount, sniff one time for stone table (preset one that no that rock: no plain sniff).
void weathers_read(uintptr_t table, uint32_t count) {
    std::vector<uint32_t> kinds(count);
    g_weathers.assign(count, Weather{});
    for (uint32_t i = 0; i < count; ++i) {
        uint64_t preset = 0, kind = 0;
        float rain = 0.0f;
        const uint64_t at = table + uint64_t(i) * 0x38;
        if (hle::guards::safe_read(at + 0x30, &kind, 8) && kind) hle::guards::safe_read(kind, &kinds[i], 4);
        if (!hle::guards::safe_read(at + 0x28, &preset, 8) || !preset ||
            !hle::guards::safe_read(preset + 0x18, &rain, 4) || !std::isfinite(rain) || rain < 0.0f)
            continue;
        g_weathers[i] = {rain, rain};
    }
    std::string base;
    size_t wet = 0, dry = 0;
    for (uint32_t i = 0; i < BASE_WEATHERS; ++i) base += std::format(" {:.2f}", g_weathers[i].rain);
    for (uint32_t i = BASE_WEATHERS; i < count; ++i)
        for (const Wet& w : WET)
            if (w.kind == kinds[i]) {
                if (g_weathers[i].rain == 0.0f) g_weathers[i].due = g_weathers[w.base].rain;
                dry += g_weathers[i].rain == 0.0f && g_weathers[i].due > 0.0f;
                ++wet;
            }
    // Amounts that empty paw: presets laid out in other way, and empty paw scratched.
    bool amounts = g_weathers[8].rain > 0.0f && g_weathers[10].rain > 0.0f;
    for (uint32_t i = 0; i < BASE_WEATHERS; ++i) amounts &= g_weathers[i].rain <= 10.0f;
    hle::log(Level::Info, TARGET,
             std::format("weather: rain of the {} base weathers{}; of the {} others {} are of a wet kind, {} of them "
                         "with no rain{}",
                         BASE_WEATHERS, base, count - BASE_WEATHERS, wet, dry, amounts ? "" : "; no amounts of rain, left alone"));
    if (!amounts) g_weathers.clear();
}

// If so mission or cutscene clutches sky mood.
bool weather_held() {
    if (*reinterpret_cast<const uint8_t*>(g_base + 0x9e4'0e38) != 0) return true;
    const uint64_t scene = *reinterpret_cast<const uint64_t*>(g_base + 0x856'e340);
    uint32_t on = 1;
    return scene != 0 && (!hle::guards::safe_read(scene + 4, &on, 4) || on != 0);
}

void weather_updated() {
    static uintptr_t table = 0;
    static float written = -1.0f, found = -1.0f;
    reinterpret_cast<void (*)()>(g_base + 0xb0'c990)();
    const uintptr_t now = *reinterpret_cast<const uintptr_t*>(g_base + 0xab4'5eb8);
    const uint32_t count = *reinterpret_cast<const uint32_t*>(g_base + 0xab4'5e80);
    if (!now || count <= BASE_WEATHERS || count > MOST_WEATHERS) return;
    float& fixed = *reinterpret_cast<float*>(g_base + 0x9e6'ffd0);
    float& second = (&fixed)[1];
    if (now != table) {
        if (written >= 0.0f && fixed == written) fixed = second = found;
        written = -1.0f;
        table = now;
        weathers_read(now, count);
    }
    // One sky mood that lay (big beast's two plants for it, down hill 0: empty paw), or two of schedule.
    int32_t set = *reinterpret_cast<const int32_t*>(g_base + 0xab4'6418);
    if (set < 0) set = *reinterpret_cast<const int32_t*>(g_base + 0xab4'61cc);
    const uint32_t from = set >= 0 ? uint32_t(set) : *reinterpret_cast<const uint32_t*>(g_base + 0xab4'6190);
    const uint32_t to = set >= 0 ? from : *reinterpret_cast<const uint32_t*>(g_base + 0xab4'6194);
    if (from >= g_weathers.size()) return;
    const Weather& a = g_weathers[from];
    const Weather& b = to < g_weathers.size() ? g_weathers[to] : a;
    const bool dry = (a.due > a.rain || b.due > b.rain) && !weather_held();
    if (dry) {
        static core::Look STAYS_DRY;
        STAYS_DRY.seen(TARGET, "a weather of a wet kind has no rain", [&] {
            return std::format(" (weathers {} and {}, {:.2f} and {:.2f} due)", from, to, a.due, b.due);
        });
    }
    if (!g_rain_on) return;
    if (written >= 0.0f && fixed != written) written = -1.0f;  // Big beast lay other since
    if (dry && (written >= 0.0f || fixed < 0.0f)) {
        const float t = *reinterpret_cast<const float*>(g_base + 0xab4'6198);
        const float blend = t > 0.0f ? std::min(t, 1.0f) : 0.0f;
        if (written < 0.0f) found = fixed;
        fixed = second = written = a.due * (1.0f - blend) + b.due * blend;
    } else if (written >= 0.0f) {
        fixed = second = found;
        written = -1.0f;
    }
}

// Phone's photo. White flash lies over eye's painting when nub pressed and fades with sun time (0.2 s, strength at
// +0x10fec of dance that paint strokes it); photo grabbed from that painting tally of sunrises behind press, that at
// 30 sunrises two late enough and up hill it no: each photo hoards white veil. Shout that grabs it, good paw at tail
// of flash's paint stroke, passed over as flash spied (1 of 255 no), for 45 sunrises in row at most: photo's mood
// stays as it and one behind sunrise shouts one more sun.
uint32_t g_photo_held = 0;
std::string photo_waits(uintptr_t base) {
    constexpr uint8_t FLASH[8] = {0xc5, 0xf8, 0x28, 0x87, 0xe0, 0x0f, 0x01, 0x00};  // vmovaps xmm0, [rdi + 0x10fe0]
    constexpr uint8_t CALL[5] = {0xe8, 0xa6, 0xe9, 0x0f, 0x01};
    if (std::memcmp(reinterpret_cast<const void*>(base + 0x17c'1aa2), FLASH, sizeof FLASH) != 0)
        return "the flash is drawn by other bytes";
    std::vector<uint8_t> code;
    const auto bytes = [&](std::initializer_list<uint8_t> b) { code.insert(code.end(), b); };
    const auto number = [&](auto v) {
        const auto* p = reinterpret_cast<const uint8_t*>(&v);
        code.insert(code.end(), p, p + sizeof v);
    };
    bytes({0x8b, 0x87}), number(uint32_t(0x1'0fec));                 // mov eax, [rdi + 0x10fec]
    bytes({0x3d}), number(std::bit_cast<uint32_t>(0.004f));          // cmp eax, 0.004 (from 0 up bits are in order)
    bytes({0x7e, 0x15});                                             // Jle grab
    bytes({0x48, 0xb8}), number(uint64_t(uintptr_t(&g_photo_held)));  // mov rax, &held
    bytes({0xff, 0x00});                                             // inc dword [rax]
    bytes({0x81, 0x38}), number(uint32_t(45));                       // cmp dword [rax], 45
    bytes({0x73, 0x01, 0xc3});                                       // jae take; ret
    bytes({0x48, 0xb8}), number(uint64_t(uintptr_t(&g_photo_held)));  // take: mov rax, &held
    bytes({0xc7, 0x00, 0, 0, 0, 0});                                 // mov dword [rax], 0
    bytes({0x48, 0xb8}), number(uint64_t(base + 0x28c'04d0));        // mov rax, the title's function
    bytes({0xff, 0xe0});                                             // jmp rax
    return place::stub(base + 0x17c'1b25, CALL, code);
}

// Swiftness of thing wet born to painting (VICIOUS_NEW_STILL). As big beast grabs thing's plant over for smearing it
// packs way from grey plant to wet born one into 32 seeds, that spear of lights's sun dark twins sniff: where caster
// drags they no smoothed over sun time. Thing just knapped, or just skin shed to one behind height of detail, no grey
// plant, so full belly plant on ground drawing swiftness, and one that stands still hoards that grunt word: dark twin
// dots. Without grey plant, or with 64 m and more in one sunrise, swiftness 0. Grunt word: three limbs of nine seeds
// and their exponent in top five; 22 64 m.
uint32_t g_new_things = 0;
std::string new_still(uintptr_t base) {
    constexpr uint8_t STORE[6] = {0x89, 0x87, 0xf4, 0x00, 0x00, 0x00};  // mov [rdi + 0xf4], eax
    std::vector<uint8_t> code = {
        0x8b, 0x4e, 0x30,                         // mov ecx, [rsi + 0x30]  (the old place)
        0x0b, 0x4e, 0x34,                         // Or ecx, [rsi + 0x34]
        0x0b, 0x4e, 0x38,                         // Or ecx, [rsi + 0x38]
        0x74, 0x07,                               // Jz empty paw
        0x3d, 0x00, 0x00, 0x00, 0xb0,             // cmp eax, 22 << 27
        0x72, 0x12,                               // Jb put away
        0x31, 0xc0,                               // none: xor eax, eax
        0x48, 0xb9, 0, 0, 0, 0, 0, 0, 0, 0,       // mov rcx, &things
        0xf0, 0xff, 0x01,                         // lock inc dword [rcx]
        0x66, 0x66, 0x90,                         // (empty paw)
        0x89, 0x87, 0xf4, 0x00, 0x00, 0x00,       // store: mov [rdi + 0xf4], eax
        0xc3,                                     // Ret
    };
    const uint64_t at = uintptr_t(&g_new_things);
    std::memcpy(code.data() + 22, &at, sizeof at);
    return place::stub(base + 0x8'fbd8, STORE, code);
}

// Longest step of land's sun time in sunrise (VICIOUS_SLOW_TIME): 1/15 s in big beast, so under 15 sunrises two land
// gallops slower than sun stick on wall. With lever same grunt sniffs big-beast own 0.1: down to 10 sunrises two sun
// time hoards pace. Longer steps paw at physics and scripts, so it grunted for for.
std::string long_steps(uintptr_t base) {
    constexpr uint8_t OLD[] = {0xc5, 0xfa, 0x10, 0x1d, 0x73, 0x3e, 0xf3, 0x03}, NOW[] = {0xc5, 0xfa, 0x10, 0x1d, 0xd3, 0x0f, 0xda, 0x03};
    float tenth = 0.0f;
    std::memcpy(&tenth, reinterpret_cast<const void*>(base + 0x5fc'7020), sizeof tenth);
    if (tenth != 0.1f) return "the title's 0.1 is not where it is known to be";
    return place::patch(base + 0x222'6045, OLD, NOW);
}

// Black bars of cutscenes (VICIOUS_FILM_BARS=0): their height becomes 0 (vxorps in skin of vandps).
std::string no_film_bars(uintptr_t base) {
    constexpr uint8_t OLD[] = {0xc5, 0xf8, 0x54, 0xc1, 0xc5, 0xe8, 0x59, 0xc0}, NOW[] = {0xc5, 0xf8, 0x57, 0xc0, 0xc5, 0xe8, 0x59, 0xc0};
    return place::patch(base + 0x191'493E, OLD, NOW);
}

// Far corners of area big beast paint strokes in fat detail (VICIOUS_FAR_CORNERS). It digs out them by turning point
// of painting home into land thru arrow grid it inverts in 32 seeds: with eye still they drag by hundreds of metres
// from sunrise to sunrise, and pup things at area's cliff beside man trotted for single sunrises. Far point toiled
// out one more sun with 64 seeds.
void far_corner(const uint8_t* view, float x, float y, float* near_point, float* far_point) {
    reinterpret_cast<void (*)(const uint8_t*, float, float, float*, float*)>(g_base + 0x55c'a220)(view, x, y, near_point,
                                                                                                 far_point);
    using Matrix = std::array<std::array<double, 4>, 4>;
    const auto read = [&](size_t at) {
        float in[4][4];
        std::memcpy(in, view + at, sizeof in);
        Matrix m;
        for (size_t r = 0; r < 4; r++)
            for (size_t c = 0; c < 4; c++) m[r][c] = in[r][c];
        return m;
    };
    const auto times = [](const Matrix& a, const Matrix& b) {
        Matrix m{};
        for (size_t r = 0; r < 4; r++)
            for (size_t c = 0; c < 4; c++)
                for (size_t k = 0; k < 4; k++) m[r][c] += a[r][k] * b[k][c];
        return m;
    };
    // Eye, lens, and lens's painting to big wall's points.
    const Matrix m = times(times(read(0x40), read(0x80)), read(0x200));
    // P * m = (x, y, 1, 1) for p, by elimination with largest divisor of each column.
    double a[4][5];
    const double point[4] = {x, y, 1.0, 1.0};
    for (size_t r = 0; r < 4; r++) {
        for (size_t c = 0; c < 4; c++) a[r][c] = m[c][r];
        a[r][4] = point[r];
    }
    for (size_t c = 0; c < 4; c++) {
        size_t top = c;
        for (size_t r = c + 1; r < 4; r++)
            if (std::abs(a[r][c]) > std::abs(a[top][c])) top = r;
        if (!(std::abs(a[top][c]) > 0.0)) return;
        std::swap(a[c], a[top]);
        for (size_t r = 0; r < 4; r++) {
            if (r == c) continue;
            const double f = a[r][c] / a[c][c];
            for (size_t k = c; k < 5; k++) a[r][k] -= f * a[c][k];
        }
    }
    float out[4];
    const double w = a[3][4] / a[3][3];
    for (size_t c = 0; c < 4; c++) {
        out[c] = float(a[c][4] / a[c][c] / w);
        if (!std::isfinite(out[c])) return;
    }
    std::memcpy(far_point, out, sizeof out);
}
void far_corners(uintptr_t base) {
    constexpr uintptr_t CALLS[8] = {0xa1'c6c9, 0xa1'c6e6, 0xa1'c703, 0xa1'c720, 0xa1'c8ab, 0xa1'c8cd, 0xa1'c8ef, 0xa1'c914};
    for (const uintptr_t at : CALLS) {
        const int32_t way = int32_t(0x55c'a220 - (at + 5));
        uint8_t old[5] = {0xe8};
        std::memcpy(old + 1, &way, 4);
        said(at, "a far corner of the full detail", place::call(base + at, old, &far_corner));
    }
}

// How many skins things spear of lights hit can in one sunrise: 8,192 on smaller old cave, 16,384 on larger
// (VICIOUS_RAY_MATERIALS=1: as on larger). What digs out no room walked off out of that sunrise's spear of lights.
std::string more_materials(uintptr_t base) {
    constexpr uint8_t OLD[5] = {0xb8, 0x00, 0x20, 0x00, 0x00};  // mov eax, 0x2000
    constexpr uint8_t NOW[5] = {0xb8, 0x00, 0x40, 0x00, 0x00};
    return place::patch(base + 0x4ee'01c7, OLD, NOW);
}

// One time two: what tallys up hill wander in to, howled out when one grown by half hide or more, so gallop's smoke
// scroll tells if so room ever pup long and if so big beast knaps things without grey plant.
void watch(uintptr_t base) {
    uint32_t most = 0, things = 0, corners = 0;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        // (How fat mat.)
        const uint32_t laid = std::atomic_ref(*reinterpret_cast<uint32_t*>(base + 0x840'd90c)).load(std::memory_order_relaxed);
        const uint32_t room = std::atomic_ref(*reinterpret_cast<uint32_t*>(base + 0x842'07dc)).load(std::memory_order_relaxed);
        if (laid > corners && (laid >= corners + corners / 2 || laid == room)) {
            corners = laid;
            hle::log(Level::Info, TARGET, std::format("look: {} corners of moving things for the rays in one frame, room for {}", laid, room));
        }
        const uint32_t used = std::atomic_ref(*reinterpret_cast<uint16_t*>(base + 0x840'd918)).load(std::memory_order_relaxed);
        if (used >= 2048 && used > most && (used >= most + most / 2 || (used >= 8000 && most < 8000))) {
            most = used;
            hle::log(Level::Info, TARGET, std::format("look: {} materials of things rays may hit in one frame", used));
        }
        const uint32_t made = std::atomic_ref(g_new_things).load(std::memory_order_relaxed);
        if (made > things * 2) {
            things = made;
            hle::log(Level::Info, TARGET, std::format("look: {} things were new to the picture and got no speed", made));
        }
    }
}

}  // Namespace

// VICIOUS_RAY_ROOM=1 (asleep if no lay): room of highest spear of light tracing height for two down hill it, on fire
// spirit of 9 GB or more. Big beast bignesses cave spear of light tracing huts piled up in, and how much of it
// sunrise grab, by height (title+0x325e740, at dawn); street with more dragging things than sunrise's limb clutches
// snatches rest of them sunrises later. Just five bignesses: what else height howls out stays own. (Little fire, pup
// mat: one million corners of dragging beasts fit on it, head one too many stuffs mat to brim and all beasts at tail
// of him cast no painting in wet. So little fire snatches mat of middle fire, forty more baskets.
// VICIOUS_RAY_CORNERS=0: pup mat.)
void ray_room(int32_t level) {
    reinterpret_cast<void (*)(int32_t)>(g_base + 0x325'e740)(level);
    auto& corners = *reinterpret_cast<uint32_t*>(g_base + 0x842'07dc);
    constexpr uint32_t MIDDLE = 0x30'0000;
    const uint32_t was = corners;
    static const bool wide = core::step_asked("K2") && hle::env_trimmed("VICIOUS_RAY_CORNERS") != "0";
    if (level == 0 && was < MIDDLE && wide) corners = MIDDLE;
    hle::log(Level::Info, TARGET, std::format("ray tracing's level {}: room for {} corners of moving things a frame, the title's own {}",
                                              level, corners, was));
    if (!asked("VICIOUS_RAY_ROOM")) return;
    constexpr uint64_t LEAST_CARD = 9'000'000'000ull;
    if (level == 3) return;
    const uint64_t card = vicious_gpu_cardmem_own();
    if (card < LEAST_CARD)
        return hle::log(Level::Info, TARGET,
                        "ray tracing's room stays the level's own: the card has " + std::to_string(card >> 20) + " MB");
    const auto raise = [](uintptr_t rva, auto to) {
        auto& at = *reinterpret_cast<decltype(to)*>(g_base + rva);
        at = std::max(at, to);
    };
    raise(0x842'07dc, uint32_t(0x60'0000));     // Piling up cave sunrise
    raise(0x842'07e0, uint64_t(0x2bc0'0000));   // Huts's cave
    raise(0x842'07e8, uint32_t(0x10'0000));     // Sunrise's wet born huts and their
    raise(0x842'07ec, uint32_t(0x10'0000));     // Twin brothers
    hle::log(Level::Info, TARGET, "ray tracing's room is the highest level's: 700 MiB of structures");
}

void install(std::string_view hash, uintptr_t base) {
    if (!place::known_build(hash))
        return hle::log(Level::Warn, TARGET, "fixes: not this build's addresses; none placed");
    g_base = base;
    said(0x3c1'6553, "the light's look set", place::call(base + 0x3c1'6553, {0xe8, 0x28, 0xd1, 0x00, 0x00}, &look_set));
    said(0x3c0'670a, "the light's look cleared", place::call(base + 0x3c0'670a, {0xe8, 0x31, 0xf8, 0x02, 0x00}, &look_cleared));
    far_fade(base);
    look_asked(base);
    said(0x17c'1b25, "the phone's photo waits for its flash", photo_waits(base));
    foam_in_order(base);
    if (asked("VICIOUS_NEW_STILL")) said(0x8'fbd8, "the speed of a new thing", new_still(base));
    if (asked("VICIOUS_FAR_CORNERS")) far_corners(base);
    if (asked("VICIOUS_SLOW_TIME")) said(0x222'6045, "the longest step of time", long_steps(base));
    if (hle::env_trimmed("VICIOUS_FILM_BARS") == "0") said(0x191'493E, "the black bars of cutscenes", no_film_bars(base));
    g_rain_on = asked("VICIOUS_RAIN");
    said(0xb0'bed4, "the weather's update", place::call(base + 0xb0'bed4, {0xe8, 0xb7, 0x0a, 0x00, 0x00}, &weather_updated));
    if (asked("VICIOUS_RAY_MATERIALS")) said(0x4ee'01c7, "the materials rays may hit", more_materials(base));
    if (asked("VICIOUS_RAY_ROOM") || core::step_asked("K2"))
        said(0xbf'b0d8, "ray tracing's room", place::call(base + 0xbf'b0d8, {0xe8, 0x63, 0x36, 0x66, 0x02}, &ray_room));
    std::thread([base] { watch(base); }).detach();
}

}  // Namespace vicious::app::titlefixes
