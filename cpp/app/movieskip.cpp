// Cracking logo movie skipped (`VICIOUS_SKIP_LOGO`, launcher's "Skip the intro logo"). big-beast own Bink DLL stays
// hauled and cracks each movie as before; of movie that skipped head sunrise lone decoded, as big beast paint strokes
// one time before it squints for dusk (hollow sunrise green one). At big beast's head step to one behind sunrise
// movie drop on tail, so own dusk-of-movie sniff dusks it that rock.
//
// That movie: head one big beast plays, when it plays one time (no circle dance feather). Big beast cracks movies
// from cave, so no call sound paws at DLL: head movie cracking logo. Looping head movie (choice wall background)
// walked off lone, and no later movie skipped. Each movie man circle dance meets logged one time (bigness, sunrises,
// looping, skipped).
//
// Just exports man circle dance shouts on crack movie tied to wrappers down hill; each grabs movie head and no more
// than three integer or pointing stick gifts, so wrapper dances four gift pockets on unchanged. Cracking, sunrise
// baskets, howl and decoding hunters trot straight to DLL. Movie squinted in one breath, on head of these shouts for
// it, when circle dance feather final (big beast lay it behind cracking). Imports tied by loader wrapped (image.cpp
// `with_title_dlls`); export squinted up by call sound at gallop sun time no.
//
// Asleep: `VICIOUS_SKIP_LOGO=0` (or unset): each movie plays.
#include "app/image.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

#include "bridge/gpuhost.h"
#include "core/log.h"
#include "core/steps.h"
#include "hle/common.h"

namespace vicious::app::image {

namespace {

constexpr std::string_view TARGET = "movieskip";

// Dawn of man's movie hut (grip points at it).
struct Movie {
    uint32_t width;
    uint32_t height;
    uint32_t frames;
    // Sunrise pointed at this sun, from 1.
    uint32_t frame_num;
    uint32_t last_frame_num;
    uint32_t frame_rate;
    uint32_t frame_rate_div;
    uint32_t read_error;
    uint32_t open_flags;
};
static_assert(offsetof(Movie, open_flags) == 0x20);

// `open_flags`: movie dawns over behind tail sunrise.
constexpr uint32_t WILL_LOOP = 0x80;

using Export = uintptr_t (*)(Movie*, uintptr_t, uintptr_t, uintptr_t);

// Wrapped exports, in marching order of WRAPPERS.
constexpr std::array<std::string_view, 9> NAMES = {
    "BinkClose",           "BinkWait",          "BinkShouldSkip",       "BinkDoFrame", "BinkDoFrameAsync",
    "BinkDoFrameAsyncMulti", "BinkDoFrameAsyncWait", "BinkNextFrame", "BinkGoto",
};
constexpr size_t CLOSE = 0;
// This one and one at tail of it walk off sunrise pointed at.
constexpr size_t NEXT_FRAME = 7;

// DLL's own footpath of each wrapped export (0 till tied).
std::array<std::atomic<uintptr_t>, 9> g_originals{};
// Movies met so far, and what done with each: played, skipped one time head sunrise pointed at, or drop on tail
// sunrise.
enum class Fate : uint8_t { Plays, FirstFrame, Ended };
// `began`: head step to one behind sunrise (empty paw yet: dawn of sun stick's tally).
struct Met {
    Fate fate = Fate::Plays;
    std::chrono::steady_clock::time_point began{};
};
std::mutex g_lock;
std::unordered_map<uintptr_t, Met> g_movies;
bool g_first_seen = false;
// (Moving painting whose bowls stand full of soot: it may end before one stroke is painted, wall is just black.)
std::atomic<uintptr_t> g_sooted{0};
bool soot() {
    static const bool on = core::step_on("E3");
    return on;
}

bool skip_on() {
    static const bool on = [] {
        const char* v = std::getenv("VICIOUS_SKIP_LOGO");
        const bool yes = v && std::string_view(v) == "1";
        core::log_line(core::Area::Loader, int32_t(hle::Level::Info), TARGET,
                       std::string("movies: the opening logo movie skipped (VICIOUS_SKIP_LOGO) on=") +
                           (yes ? "true" : "false"));
        return yes;
    }();
    return on;
}

uintptr_t forward(size_t i, Movie* movie, uintptr_t a, uintptr_t b, uintptr_t c) {
    const auto original = reinterpret_cast<Export>(g_originals[i].load(std::memory_order_acquire));
    return original(movie, a, b, c);
}

// If so `movie` on tail sunrise till bones white. That movie skipped decided head sun time one met; it dusks with
// head shout that walk off head sunrise (`steps`).
bool skipped(Movie* movie, bool steps) {
    if (!movie) return false;
    bool skip = false;
    const bool at_once = steps || (soot() && g_sooted.load(std::memory_order_acquire) == uintptr_t(movie));
    {
        std::lock_guard g(g_lock);
        auto it = g_movies.find(uintptr_t(movie));
        if (it == g_movies.end()) {
            const bool looping = (movie->open_flags & WILL_LOOP) != 0;
            const bool first = !g_first_seen;
            g_first_seen = true;
            // (Once land shows each one plays: beast waits for its own then.)
            skip = first && !looping && movie->frames > 0 && !(soot() && vicious_gpu_hostdev_world_shown() != 0);
            it = g_movies.emplace(uintptr_t(movie), Met{!skip ? Fate::Plays : at_once ? Fate::Ended : Fate::FirstFrame}).first;
            core::log_line(core::Area::Loader, int32_t(hle::Level::Info), TARGET,
                           "movies: a movie " + std::to_string(movie->width) + "x" + std::to_string(movie->height) +
                               ", " + std::to_string(movie->frames) + " frames, " +
                               (looping ? "looping" : "plays once") + (first ? ", the first" : "") +
                               (skip ? ": skipped" : ": plays"));
            skip = skip && at_once;
        } else {
            if (it->second.fate == Fate::FirstFrame && at_once) it->second.fate = Fate::Ended;
            skip = it->second.fate == Fate::Ended;
        }
        if (steps && it->second.began == std::chrono::steady_clock::time_point{})
            it->second.began = std::chrono::steady_clock::now();
    }
    if (skip) {
        const uint32_t frames = movie->frames;
        movie->frame_num = frames;
        movie->last_frame_num = frames;
    }
    return skip;
}

// How far movie that plays one time snatched, against sun time it: one that points at sunrise of own for each sunrise
// of big beast falls at tail of sun stick when those grab longer, and hunting ground rolls stone on it before dusk.
void closed(const Movie& movie, const Met& met) {
    using Clock = std::chrono::steady_clock;
    if (met.fate != Fate::Plays || met.began == Clock::time_point{} || (movie.open_flags & WILL_LOOP) != 0) return;
    if (!movie.frame_rate || !movie.frame_rate_div) return;
    const double rate = double(movie.frame_rate) / movie.frame_rate_div;
    const double open = std::chrono::duration<double>(Clock::now() - met.began).count();
    const double shown = movie.frame_num / rate;
    char text[160];
    std::snprintf(text, sizeof text, "movies: a movie of %u frames closed at frame %u: %.1f s of it in %.1f s%s", movie.frames,
                  movie.frame_num, shown, open, shown + 0.5 < std::min(open, movie.frames / rate) ? ", behind the clock" : "");
    core::log_line(core::Area::Loader, int32_t(hle::Level::Info), TARGET, text);
}

uintptr_t close(Movie* movie, uintptr_t a, uintptr_t b, uintptr_t c) {
    Met met;
    {
        std::lock_guard g(g_lock);
        if (auto it = g_movies.find(uintptr_t(movie)); it != g_movies.end()) {
            met = it->second;
            g_movies.erase(it);
        }
    }
    uintptr_t it = uintptr_t(movie);
    g_sooted.compare_exchange_strong(it, 0, std::memory_order_acq_rel);
    if (movie) closed(*movie, met);
    return forward(CLOSE, movie, a, b, c);
}

// Wrapper of export `I` (in NAMES): `SKIPPED` for skipped movie, DLL's own shout for any other. No squatting for
// sunrise's sun time, empty paw to skip, decoding done in one breath (woken asynchronous decode reported woken and
// finished), no advancing or seeking asleep tail sunrise.
template <size_t I, uintptr_t SKIPPED>
uintptr_t wrapper(Movie* movie, uintptr_t a, uintptr_t b, uintptr_t c) {
    if (skipped(movie, I >= NEXT_FRAME)) return SKIPPED;
    return forward(I, movie, a, b, c);
}

constexpr std::array<Export, 9> WRAPPERS = {
    close,           wrapper<1, 0>, wrapper<2, 0>, wrapper<3, 0>, wrapper<4, 1>,
    wrapper<5, 1>,   wrapper<6, 1>, wrapper<7, 0>, wrapper<8, 0>,
};

// (Moving cave painting that nobody has painted yet shows moss green, as empty bowls mix to green. So as beast hands
// its bowls to painter they are filled with soot first: 16 in bowl of light, 128 in two of colour. Up to three sets
// of bowls.)
constexpr std::string_view BOWLS_NAME = "BinkRegisterFrameBuffers";
std::atomic<uintptr_t> g_bowls{0};
struct Bowl {
    uint8_t* paint;
    uint32_t there, step;
};
struct Bowls {
    uint32_t sets, light[2], colour[2], now;
    Bowl bowl[3][5];
};
static_assert(offsetof(Bowls, bowl) == 0x18 && sizeof(Bowls) == 0x108);

// (just when all as painter wants it: else hands asleep.)
bool sound(const Movie& m, const Bowls& b) {
    const auto near_it = [](uint32_t is, uint32_t wanted) { return is >= wanted && is <= wanted + 256; };
    const auto half = [](uint32_t all) { return std::max(all / 2, 1u); };
    if (m.width - 1 >= 8192 || m.height - 1 >= 8192 || b.sets - 1 >= std::size(b.bowl)) return false;
    if (!near_it(b.light[0], m.width) || !near_it(b.light[1], m.height) || !near_it(b.colour[0], half(m.width)) ||
        !near_it(b.colour[1], half(m.height)))
        return false;
    for (uint32_t s = 0; s < b.sets; s++)
        for (size_t p = 0; p < 3; p++) {
            const Bowl& one = b.bowl[s][p];
            const uint32_t width = p == 0 ? b.light[0] : b.colour[0];
            if (one.there == 0 || !one.paint) continue;
            if (uintptr_t(one.paint) < 0x1'0000 || one.step < width || one.step > std::max(width * 4, width + 256)) return false;
        }
    return true;
}

uintptr_t bowls_given(Movie* movie, uintptr_t given, uintptr_t b, uintptr_t c) {
    if (const auto* bowls = reinterpret_cast<const Bowls*>(given); movie && bowls && soot() && sound(*movie, *bowls)) {
        uint32_t full = 0;
        for (uint32_t s = 0; s < bowls->sets; s++)
            for (size_t p = 0; p < 3; p++)
                if (const Bowl& one = bowls->bowl[s][p]; one.there != 0 && one.paint) {
                    std::memset(one.paint, p == 0 ? 16 : 128, size_t(one.step) * (p == 0 ? bowls->light[1] : bowls->colour[1]));
                    ++full;
                }
        // (one bowl left empty would mix to moss: then it has to be painted once.)
        if (full == 3 * bowls->sets) g_sooted.store(uintptr_t(movie), std::memory_order_release);
    }
    return reinterpret_cast<Export>(g_bowls.load(std::memory_order_acquire))(movie, given, b, c);
}

bool bink_dll(const std::string& dll) {
    if (dll.size() < 4) return false;
    std::string head = dll.substr(0, 4);
    std::transform(head.begin(), head.end(), head.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return head == "bink";
}

}  // Namespace

uintptr_t movie_skip_wrap(const std::string& dll, const std::string& name, uintptr_t address) {
    if (address == 0 || !bink_dll(dll)) return address;
    if (name == BOWLS_NAME) {
        uintptr_t none = 0;
        if (!g_bowls.compare_exchange_strong(none, address, std::memory_order_acq_rel) && none != address) return address;
        return reinterpret_cast<uintptr_t>(&bowls_given);
    }
    if (!skip_on()) return address;
    const auto at = std::find(NAMES.begin(), NAMES.end(), std::string_view(name));
    if (at == NAMES.end()) return address;
    const size_t i = size_t(at - NAMES.begin());
    // One man DLL: wrappers shout head one's exports.
    uintptr_t expected = 0;
    if (!g_originals[i].compare_exchange_strong(expected, address, std::memory_order_acq_rel) &&
        expected != address) {
        core::log_line(core::Area::Loader, int32_t(hle::Level::Warn), TARGET,
                       "movies: a second movie player DLL (" + dll + "): its movies are not skipped");
        return address;
    }
    return reinterpret_cast<uintptr_t>(WRAPPERS[i]);
}

}  // Namespace vicious::app::image
