// The opening logo movie skipped (`VICIOUS_SKIP_LOGO`, the launcher's "Skip
// the intro logo"). The title's own Bink DLL stays loaded and opens every
// movie as before; of the movie that is skipped the first frame alone is
// decoded, as the title draws once before it looks for the end (an empty
// frame would be a green one). At the title's first step to a next frame the
// movie is put on its last, so its own end-of-movie check ends it there.
//
// Which movie: the first one the title plays, when it plays once (no loop
// flag). The title opens its movies from memory, so no name reaches the
// DLL: the first movie is the opening logo. A looping first movie (a menu
// background) is left alone, and no later movie is skipped. Each movie the
// player loop meets is logged once (size, frames, looping, skipped).
//
// Only the exports a player loop calls on an open movie are bound to the
// wrappers below; each takes the movie first and at most three integer or
// pointer arguments, so a wrapper passes the four argument registers on
// unchanged. Opening, frame buffers, sound and the decoding threads go
// straight to the DLL. A movie is looked at once, on the first of these
// calls for it, when its loop flag is final (the title may set it after
// opening). Imports bound by the loader are wrapped (image.cpp
// `with_title_dlls`); an export looked up by name at run time is not.
//
// Off: `VICIOUS_SKIP_LOGO=0` (or unset): every movie plays.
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
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

#include "core/log.h"
#include "hle/common.h"

namespace vicious::app::image {

namespace {

constexpr std::string_view TARGET = "movieskip";

// The start of the player's movie structure (the handle points at it).
struct Movie {
    uint32_t width;
    uint32_t height;
    uint32_t frames;
    // The frame shown now, from 1.
    uint32_t frame_num;
    uint32_t last_frame_num;
    uint32_t frame_rate;
    uint32_t frame_rate_div;
    uint32_t read_error;
    uint32_t open_flags;
};
static_assert(offsetof(Movie, open_flags) == 0x20);

// `open_flags`: the movie starts over after its last frame.
constexpr uint32_t WILL_LOOP = 0x80;

using Export = uintptr_t (*)(Movie*, uintptr_t, uintptr_t, uintptr_t);

// The wrapped exports, in the order of WRAPPERS.
constexpr std::array<std::string_view, 9> NAMES = {
    "BinkClose",           "BinkWait",          "BinkShouldSkip",       "BinkDoFrame", "BinkDoFrameAsync",
    "BinkDoFrameAsyncMulti", "BinkDoFrameAsyncWait", "BinkNextFrame", "BinkGoto",
};
constexpr size_t CLOSE = 0;
// This one and the one behind it leave the frame shown.
constexpr size_t NEXT_FRAME = 7;

// The DLL's own address of each wrapped export (0 until bound).
std::array<std::atomic<uintptr_t>, 9> g_originals{};
// The movies met so far, and what is done with each: played, skipped once its
// first frame was shown, or put on its last frame.
enum class Fate : uint8_t { Plays, FirstFrame, Ended };
// `began`: its first step to a next frame (none yet: the start of the clock's count).
struct Met {
    Fate fate = Fate::Plays;
    std::chrono::steady_clock::time_point began{};
};
std::mutex g_lock;
std::unordered_map<uintptr_t, Met> g_movies;
bool g_first_seen = false;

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

// Whether `movie` is on its last frame for good. Which movie is skipped is
// decided the first time one is met; it ends with the first call that would
// leave its first frame (`steps`).
bool skipped(Movie* movie, bool steps) {
    if (!movie) return false;
    bool skip = false;
    {
        std::lock_guard g(g_lock);
        auto it = g_movies.find(uintptr_t(movie));
        if (it == g_movies.end()) {
            const bool looping = (movie->open_flags & WILL_LOOP) != 0;
            const bool first = !g_first_seen;
            g_first_seen = true;
            skip = first && !looping && movie->frames > 0;
            it = g_movies.emplace(uintptr_t(movie), Met{!skip ? Fate::Plays : steps ? Fate::Ended : Fate::FirstFrame}).first;
            core::log_line(core::Area::Loader, int32_t(hle::Level::Info), TARGET,
                           "movies: a movie " + std::to_string(movie->width) + "x" + std::to_string(movie->height) +
                               ", " + std::to_string(movie->frames) + " frames, " +
                               (looping ? "looping" : "plays once") + (first ? ", the first" : "") +
                               (skip ? ": skipped" : ": plays"));
            skip = skip && steps;
        } else {
            if (it->second.fate == Fate::FirstFrame && steps) it->second.fate = Fate::Ended;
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

// How far a movie that plays once got, against the time it had: one that shows
// a frame of its own for each frame of the title falls behind the clock when
// those take longer, and its scene closes it before its end.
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
    if (movie) closed(*movie, met);
    return forward(CLOSE, movie, a, b, c);
}

// The wrapper of export `I` (in NAMES): `SKIPPED` for a skipped movie, the
// DLL's own call for any other. No waiting for the frame's time, nothing to
// skip, decoding done at once (a started asynchronous decode is reported
// started and finished), no advancing or seeking off the last frame.
template <size_t I, uintptr_t SKIPPED>
uintptr_t wrapper(Movie* movie, uintptr_t a, uintptr_t b, uintptr_t c) {
    if (skipped(movie, I >= NEXT_FRAME)) return SKIPPED;
    return forward(I, movie, a, b, c);
}

constexpr std::array<Export, 9> WRAPPERS = {
    close,           wrapper<1, 0>, wrapper<2, 0>, wrapper<3, 0>, wrapper<4, 1>,
    wrapper<5, 1>,   wrapper<6, 1>, wrapper<7, 0>, wrapper<8, 0>,
};

bool bink_dll(const std::string& dll) {
    if (dll.size() < 4) return false;
    std::string head = dll.substr(0, 4);
    std::transform(head.begin(), head.end(), head.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return head == "bink";
}

}  // namespace

uintptr_t movie_skip_wrap(const std::string& dll, const std::string& name, uintptr_t address) {
    if (address == 0 || !bink_dll(dll) || !skip_on()) return address;
    const auto at = std::find(NAMES.begin(), NAMES.end(), std::string_view(name));
    if (at == NAMES.end()) return address;
    const size_t i = size_t(at - NAMES.begin());
    // One player DLL: the wrappers call the first one's exports.
    uintptr_t expected = 0;
    if (!g_originals[i].compare_exchange_strong(expected, address, std::memory_order_acq_rel) &&
        expected != address) {
        core::log_line(core::Area::Loader, int32_t(hle::Level::Warn), TARGET,
                       "movies: a second movie player DLL (" + dll + "): its movies are not skipped");
        return address;
    }
    return reinterpret_cast<uintptr_t>(WRAPPERS[i]);
}

}  // namespace vicious::app::image
