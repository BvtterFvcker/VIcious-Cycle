// Hands the redrawn icon movie to the title.
//
// The UI runtime asks one title function, through a pointer, for the address
// of every movie it loads; the pointer is given ours (vicious_game_prompts_
// place, then the hook install writes vicious_game_prompts_hook into it). The
// streaming store hands a movie over as an address in memory: when that is
// the icon movie, a redrawn copy is kept. A movie that later loads the icon
// movie by name gets the copy's address; one that asks while the copy is
// still being drawn gets the original. Nothing else of a request changes.
//
// A button has one picture in that movie, and its key can be another at a
// moment of its own (facing someone, the phone, driving): the title looks an icon's
// class up by name when it puts one on the screen, and gets the class of the
// spare picture then (class_asked, prompts.h kSpares).
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

#include "bridge/game.h"
#include "bridge/loader.h"
#include "core/log.h"
#include "game/prompts/prompts.h"

namespace vicious::game::prompts {
namespace {

// The buffer a string's text is read into: 511 bytes and the NUL at most.
constexpr size_t kTextBuffer = 512;
// The largest movie copied: the icon movie is 28 KB, and a larger one would
// cost a copy and a parse on the loading thread for nothing.
constexpr size_t kLargestMovie = 256u << 10;
// The most distinct icon movies redrawn in one run (the title has one), and
// the most places in the store remembered at once (the oldest go first).
constexpr size_t kMostDrawn = 8;
constexpr size_t kMostStored = 64;
// A UI runtime string is a pointer to a block with flags in its low bits;
// the text starts after the block's size and count.
constexpr uintptr_t kStringFlags = 3;
constexpr uintptr_t kStringText = 12;

// The start of what the UI runtime passes for the movie it wants: the kind
// of request and the movie's name (the parent's path follows, unread).
struct Location {
    uint32_t kind;
    uintptr_t name;
};
static_assert(offsetof(Location, kind) == 0 && offsetof(Location, name) == 8);

// Kind 0: the streaming store has just read a movie into memory. Kind 3: a
// movie loads another by name.
constexpr uint32_t kHandedOver = 0;
constexpr uint32_t kLoadedByAMovie = 3;

using BuildAddress = void (*)(void*, uintptr_t*, const Location*);
using AssignString = void (*)(uintptr_t*, const char*);

struct Title {
    BuildAddress build_address;
    AssignString assign_string;
};

std::atomic<const Title*> g_title{nullptr};
// What the icon movie is redrawn as.
std::atomic<Style> g_style{Style::KeyCaps};
// Whether the redrawn movie is served (the key icons setting); on until
// said otherwise.
std::atomic<bool> g_icons{true};
// Whether a movie has been answered with a copy yet, so the first is logged.
std::atomic<bool> g_served{false};

std::atomic<const Bound*> g_bound{nullptr};

// The class lookup's hook was asked for; the moment now; the spare pictures
// drawn, and those of a movie the title loaded.
std::atomic<bool> g_moments{false};
std::atomic<int32_t> g_moment{VICIOUS_GAME_PROMPTS_NONE};
std::atomic<uint32_t> g_spares_drawn{0}, g_spares{0};

Style style() { return g_style.load(std::memory_order_relaxed); }

// Warnings logged once each, however often their cause comes back.
enum class Warning : uint8_t { Unreadable, NothingDrawn, TooManyMovies };
std::atomic<uint8_t> g_warned{0};

void warn_once(Warning w) {
    static const char* const names[] = {"Unreadable", "NothingDrawn", "TooManyMovies"};
    const uint8_t bit = uint8_t(1u << uint8_t(w));
    if ((g_warned.fetch_or(bit, std::memory_order_relaxed) & bit) == 0)
        log(2, "hook", std::string("prompts: the icon movie keeps its gamepad pictures warning=") + names[uint8_t(w)]);
}

// A movie the store handed over and our redrawn copy; where the store keeps
// a movie we have a copy of. A redrawn movie is never freed: the title may
// read it for as long as it runs.
struct DrawnMovie {
    Style style;
    std::vector<uint8_t> original;
    std::span<const uint8_t> redrawn;
};
struct Stored {
    std::string tag;
    uintptr_t address;
    size_t len;
    // As key caps and with PlayStation symbols: empty when not drawn.
    std::span<const uint8_t> key_caps, playstation;
};
struct Kept {
    std::vector<DrawnMovie> drawn;
    std::vector<std::vector<uint8_t>> refused;
    std::vector<Stored> stored;
};
// Held only to look up or change an entry: never across a call into the
// title, a redraw or a log line.
std::mutex g_lock;
Kept& kept() {
    static Kept k;
    return k;
}

// A movie in memory as the title's address text names it:
// memory:$<address, hex>,<length>,<number>:<tag>
struct InMemory {
    uintptr_t address;
    size_t len;
    std::string_view tag;
};

// An unsigned number in `radix`, an optional '+' first.
std::optional<uint64_t> number(std::string_view s, int radix) {
    if (!s.empty() && s[0] == '+') s.remove_prefix(1);
    if (s.empty()) return std::nullopt;
    uint64_t n = 0;
    for (char ch : s) {
        int d;
        if (ch >= '0' && ch <= '9') d = ch - '0';
        else if (radix == 16 && ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
        else if (radix == 16 && ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
        else return std::nullopt;
        if (n > (UINT64_MAX - uint64_t(d)) / uint64_t(radix)) return std::nullopt;
        n = n * uint64_t(radix) + uint64_t(d);
    }
    return n;
}

// None when the text names no movie, or one shorter than a movie's header
// or larger than this copies.
std::optional<InMemory> parse_memory(std::string_view text) {
    constexpr std::string_view kPrefix = "memory:$";
    if (!text.starts_with(kPrefix)) return std::nullopt;
    text.remove_prefix(kPrefix.size());
    const size_t colon = text.find(':');
    if (colon == std::string_view::npos) return std::nullopt;
    const std::string_view fields = text.substr(0, colon), tag = text.substr(colon + 1);
    const size_t comma = fields.find(',');
    const std::string_view first = fields.substr(0, comma);
    if (comma == std::string_view::npos) return std::nullopt;
    std::string_view rest = fields.substr(comma + 1);
    const std::string_view second = rest.substr(0, rest.find(','));
    const auto address = number(first, 16);
    const auto len = number(second, 10);
    if (!address || !len) return std::nullopt;
    if (*address == 0 || *len < VICIOUS_GFX_HEADER_BYTES || *len > kLargestMovie) return std::nullopt;
    return InMemory{uintptr_t(*address), size_t(*len), tag};
}

// The address text for one of our movies, tagged with the name it was asked
// for by: with the store's own tag, the title's screen stayed black.
std::string address_text(std::span<const uint8_t> movie, std::string_view name) {
    char head[64];
    std::snprintf(head, sizeof head, "memory:$%016llX,%zu,0:vicious:", static_cast<unsigned long long>(uintptr_t(movie.data())),
                  movie.size());
    return std::string(head) + std::string(name);
}

bool valid_utf8(const uint8_t* s, size_t n) {
    for (size_t i = 0; i < n;) {
        const uint8_t b = s[i];
        if (b < 0x80) {
            ++i;
            continue;
        }
        size_t len;
        uint32_t lo = 0x80, hi = 0xBF;
        if (b >= 0xC2 && b <= 0xDF) len = 2;
        else if (b == 0xE0) len = 3, lo = 0xA0;
        else if (b >= 0xE1 && b <= 0xEC) len = 3;
        else if (b == 0xED) len = 3, hi = 0x9F;
        else if (b >= 0xEE && b <= 0xEF) len = 3;
        else if (b == 0xF0) len = 4, lo = 0x90;
        else if (b >= 0xF1 && b <= 0xF3) len = 4;
        else if (b == 0xF4) len = 4, hi = 0x8F;
        else return false;
        if (n - i < len) return false;
        if (s[i + 1] < lo || s[i + 1] > hi) return false;
        for (size_t k = 2; k < len; ++k)
            if (s[i + k] < 0x80 || s[i + k] > 0xBF) return false;
        i += len;
    }
    return true;
}

// The text of a UI runtime string in a buffer of our own; none when it is
// empty, does not fit the buffer with its NUL, or is not UTF-8.
struct UiText {
    char bytes[kTextBuffer];
    size_t len = 0;
    std::string_view view() const { return {bytes, len}; }

    static std::optional<UiText> read(uintptr_t string) {
        const uintptr_t block = string & ~kStringFlags;
        if (block == 0 || block > UINTPTR_MAX - kStringText) return std::nullopt;
        const auto* from = reinterpret_cast<const uint8_t*>(block + kStringText);
        UiText text;
        for (size_t at = 0; at < kTextBuffer; ++at) {
            const uint8_t byte = from[at];
            if (byte == 0) {
                text.len = at;
                if (at == 0 || !valid_utf8(reinterpret_cast<const uint8_t*>(text.bytes), at)) return std::nullopt;
                return text;
            }
            text.bytes[at] = char(byte);
        }
        return std::nullopt;
    }
};

// A copy of the movie the title names; none when its header does not name
// an uncompressed movie of that length. The store reuses its buffer, so the
// bytes are copied.
std::optional<std::vector<uint8_t>> copy_of(const InMemory& memory) {
    const auto* from = reinterpret_cast<const uint8_t*>(memory.address);
    uint8_t header[VICIOUS_GFX_HEADER_BYTES];
    std::memcpy(header, from, sizeof header);
    if (!vicious_gfx_names_movie(header, memory.len)) return std::nullopt;
    return std::vector<uint8_t>(from, from + memory.len);
}

std::optional<std::span<const uint8_t>> drawn_before(const Kept& k, Style how, const std::vector<uint8_t>& original) {
    for (const DrawnMovie& d : k.drawn)
        if (d.style == how && d.original == original) return d.redrawn;
    return std::nullopt;
}

bool contains(const std::vector<std::vector<uint8_t>>& list, const std::vector<uint8_t>& v) {
    for (const auto& x : list)
        if (x == v) return true;
    return false;
}

// The redrawn copy of `original`, drawn once for each distinct original;
// none when it is not the icon movie or cannot be drawn. An icon movie that
// cannot be drawn is remembered and not tried again.
std::optional<std::span<const uint8_t>> redrawn(Style how, std::vector<uint8_t> original) {
    {
        std::unique_lock lock(g_lock);
        if (auto before = drawn_before(kept(), how, original)) return before;
        if (contains(kept().refused, original)) return std::nullopt;
        if (kept().drawn.size() >= kMostDrawn) {
            lock.unlock();
            warn_once(Warning::TooManyMovies);
            return std::nullopt;
        }
    }
    std::optional<Fonts> fonts;
    const GlyphSource glyph = [&](char32_t c) -> std::optional<Glyph> {
        if (!fonts) fonts.emplace();
        return fonts->glyph(c);
    };
    uint32_t spares = 0;
    auto result = redraw(how, original, glyph, g_moments.load(std::memory_order_acquire) ? &spares : nullptr);
    Warning warning;
    if (result.value) {
        std::unique_lock lock(g_lock);
        if (auto before = drawn_before(kept(), how, original)) return before;
        auto* leaked = new std::vector<uint8_t>(std::move(*result.value));
        const std::span<const uint8_t> copy(*leaked);
        if (how == Style::KeyCaps) g_spares_drawn.store(spares, std::memory_order_relaxed);
        kept().drawn.push_back({how, std::move(original), copy});
        lock.unlock();
        log(3, "hook",
            std::string(how == Style::KeyCaps ? "prompts: key caps drawn into the icon movie"
                                              : "prompts: PlayStation symbols drawn into the icon movie") +
                " bytes=" + std::to_string(copy.size()) + " moments=" + std::to_string(spares));
        return copy;
    }
    switch (result.refusal) {
    case Refusal::NotIconMovie: return std::nullopt;
    case Refusal::Unreadable: warning = Warning::Unreadable; break;
    default: warning = Warning::NothingDrawn; break;
    }
    {
        std::lock_guard lock(g_lock);
        if (kept().refused.size() < kMostDrawn && !contains(kept().refused, original))
            kept().refused.push_back(std::move(original));
    }
    warn_once(warning);
    return std::nullopt;
}

// Keeps a redrawn copy of the movie at `memory` when it is the icon movie,
// and forgets what the store kept under its tag before.
void keep(const InMemory& memory) {
    std::optional<std::span<const uint8_t>> copies[2];
    if (auto original = copy_of(memory))
        for (const Style how : {Style::KeyCaps, Style::PlayStation})
            if (how == style()) copies[how == Style::PlayStation] = redrawn(how, *original);
    std::lock_guard lock(g_lock);
    auto& stored = kept().stored;
    std::erase_if(stored, [&](const Stored& s) { return s.tag == memory.tag; });
    if (!copies[0] && !copies[1]) return;
    if (stored.size() >= kMostStored) stored.erase(stored.begin());
    stored.push_back({std::string(memory.tag), memory.address, memory.len, copies[0].value_or(std::span<const uint8_t>()),
                      copies[1].value_or(std::span<const uint8_t>())});
}

// The icon movie's copies when `memory` is one; none for any other movie.
std::optional<Stored> served(const InMemory& memory) {
    std::lock_guard lock(g_lock);
    for (const Stored& s : kept().stored)
        if (s.tag == memory.tag && s.address == memory.address && s.len == memory.len) return s;
    return std::nullopt;
}

// Answers a movie that loads the icon movie by name with our copy.
void serve(const Title& title, uintptr_t* out, uintptr_t name, const InMemory& memory) {
    const auto movie = served(memory);
    if (!movie) return;
    const bool caps = style() == Style::KeyCaps;
    const std::span<const uint8_t> copy = caps ? movie->key_caps : movie->playstation;
    if (copy.empty()) {
        g_spares.store(0, std::memory_order_release);
        return;
    }
    const auto asked = UiText::read(name);
    if (!asked) return;
    const std::string text = address_text(copy, asked->view());
    // The title's own string assignment on the answer, as its function has
    // just assigned it; the text is copied.
    title.assign_string(out, text.c_str());
    g_spares.store(caps ? g_spares_drawn.load(std::memory_order_relaxed) : 0, std::memory_order_release);
    if (!g_served.exchange(true, std::memory_order_relaxed))
        log(3, "hook",
            caps ? "prompts: the title loads the icon movie with key caps"
                 : "prompts: the title loads the icon movie with PlayStation symbols");
}

// The title's movie address function, with the icon movie's address
// replaced by our copy's. The UI runtime calls it from any thread that loads
// a movie.
void movie_address(void* self, uintptr_t* out, const Location* location) noexcept {
    const Title* title = g_title.load(std::memory_order_acquire);
    if (!title) return;
    title->build_address(self, out, location);
    if (!out || !location) return;
    Location asked;
    std::memcpy(&asked, location, sizeof asked);
    uintptr_t answer;
    std::memcpy(&answer, out, sizeof answer);
    if (asked.kind != kHandedOver && asked.kind != kLoadedByAMovie) return;
    const auto text = UiText::read(answer);
    if (!text) return;
    const auto memory = parse_memory(text->view());
    if (!memory) return;
    if (asked.kind == kHandedOver) {
        keep(*memory);
    } else if (g_icons.load(std::memory_order_relaxed)) {
        serve(*title, out, asked.name, *memory);
    }
}

// Before the title looks a class up by name (its bytes in r9, their number the
// fifth argument, past the return address and the four registers' room).
void class_asked(vicious_loader_regs_t* regs) noexcept {
    const uint32_t spares = g_spares.load(std::memory_order_acquire);
    if (spares == 0 || !g_icons.load(std::memory_order_relaxed) || regs->r9 == 0) return;
    const uint32_t len = uint32_t((&regs->ret)[5]);
    if (len == 0 || len > 256) return;
    const std::string_view name(reinterpret_cast<const char*>(regs->r9), len);
    if (const char* instead = class_instead(name, g_moment.load(std::memory_order_relaxed), spares))
        regs->r9 = reinterpret_cast<uintptr_t>(instead);
}

}  // namespace

bool use_bound_keys(Bound keys) {
    auto* given = new Bound(std::move(keys));
    const Bound* none = nullptr;
    if (g_bound.compare_exchange_strong(none, given)) return true;
    delete given;
    return false;
}

const Bound* bound_keys() { return g_bound.load(std::memory_order_acquire); }

void log(int32_t level, std::string_view target, const std::string& line) {
    vicious::core::log_line(vicious::core::Area::Prompts, level, target, line);
}

}  // namespace vicious::game::prompts

using namespace vicious::game::prompts;

extern "C" {

int32_t vicious_game_prompts_place(uintptr_t build_address, uintptr_t assign_string) {
    auto* title = new Title{reinterpret_cast<BuildAddress>(build_address), reinterpret_cast<AssignString>(assign_string)};
    const Title* none = nullptr;
    if (!g_title.compare_exchange_strong(none, title)) {
        delete title;
        return 0;
    }
    return 1;
}

uintptr_t vicious_game_prompts_hook(void) { return reinterpret_cast<uintptr_t>(&movie_address); }

void vicious_game_prompts_set_icons(int32_t on) { g_icons.store(on != 0, std::memory_order_relaxed); }

int32_t vicious_game_prompts_playstation(void) { return style() == Style::PlayStation ? 1 : 0; }

// The symbols drawn into the icon movie: 1 PlayStation, else key caps. A
// movie drawn before keeps its symbols (drawn copies are kept), so a change
// shows at the next start.
void vicious_game_prompts_set_style(int32_t how) {
    g_style.store(how == int32_t(Style::PlayStation) ? Style::PlayStation : Style::KeyCaps, std::memory_order_relaxed);
}

void vicious_game_prompts_use_bound_keys(const vicious_game_prompts_bound* rows, size_t count) {
    Bound keys;
    keys.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        if (rows[i].control > uint8_t(Control::Brake)) continue;
        keys.emplace_back(Control(rows[i].control), std::vector<uint8_t>(rows[i].keys, rows[i].keys + rows[i].count));
    }
    use_bound_keys(std::move(keys));
}

void vicious_game_prompts_moment(int32_t moment) { g_moment.store(moment, std::memory_order_relaxed); }

uintptr_t vicious_game_prompts_class_hook(void) {
    g_moments.store(true, std::memory_order_release);
    return reinterpret_cast<uintptr_t>(&class_asked);
}

}  // extern "C"
