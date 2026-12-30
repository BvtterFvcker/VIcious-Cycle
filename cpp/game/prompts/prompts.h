// Button prompts: the title's icon movie (a Scaleform movie of gamepad
// button pictures) redrawn with key caps or PlayStation symbols, and the
// hook that hands the redrawn movie to the title (cpp\bridge\game.h).
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "bridge/formats.h"

namespace vicious::game::prompts {

// The pad's controls, numbered as the pad numbers them (core/pad.h Control).
enum class Control : uint8_t {
    Menu,
    View,
    A,
    B,
    X,
    Y,
    Up,
    Down,
    Left,
    Right,
    LeftShoulder,
    RightShoulder,
    LeftStick,
    RightStick,
    LeftTrigger,
    RightTrigger,
    LeftStickUp,
    LeftStickDown,
    LeftStickLeft,
    LeftStickRight,
    RightStickUp,
    RightStickDown,
    RightStickLeft,
    RightStickRight,
    // A, B and the triggers at a moment of their own (bridge/game.h).
    Friendly,
    PhoneBack,
    Gas,
    Brake,
};
const char* control_name(Control c);

// ---- outlines --------------------------------------------------------------------

template <class P>
struct Edge {
    bool curve = false;
    P control{};  // a line's control is its end
    P to{};
    static Edge line(P to) { return {false, to, to}; }
    static Edge bend(P control, P to) { return {true, control, to}; }
    bool operator==(const Edge&) const = default;
};

template <class P>
struct Contour {
    P start{};
    std::vector<Edge<P>> edges;

    // Its start, then each edge's control and end.
    template <class F>
    void each_point(F&& f) const {
        f(start);
        for (const auto& e : edges) {
            f(e.control);
            f(e.to);
        }
    }
    template <class Q, class F>
    Contour<Q> map(F&& place) const {
        Contour<Q> out;
        out.start = place(start);
        out.edges.reserve(edges.size());
        for (const auto& e : edges) out.edges.push_back({e.curve, place(e.control), place(e.to)});
        return out;
    }
    bool operator==(const Contour&) const = default;
};

struct Point {
    int32_t x = 0, y = 0;
    bool operator==(const Point&) const = default;
};
// A position rounded to whole twips, half away from zero; out of range it
// stops at the ends, and not a number is 0.
inline int32_t whole(double v) {
    v = std::round(v);
    if (v != v) return 0;
    if (v <= -2147483648.0) return INT32_MIN;
    if (v >= 2147483647.0) return INT32_MAX;
    return int32_t(v);
}

using Em = std::array<double, 2>;     // ems, x right, y up in a glyph
using Twips = std::array<double, 2>;  // twips, y down, before rounding

// A character's outline, outer contours clockwise, and the pen's advance.
struct Glyph {
    std::vector<Contour<Em>> contours;
    double advance_ems = 0;
};
using GlyphSource = std::function<std::optional<Glyph>(char32_t)>;

// ---- the movie -------------------------------------------------------------------

using Rgba = std::array<uint8_t, 4>;

struct Placement {
    uint16_t frame, depth, character, kind;  // kind: VICIOUS_GFX_*
};
struct Sprite {
    uint16_t id;
    std::vector<Placement> placements;
};
struct Look {
    std::array<double, 4> room;  // left, top, right, bottom
    Rgba rgba;
};
struct Body {
    uint16_t id;
    std::vector<uint8_t> bytes;
};

// A parsed movie (formats' gfx, through its C bridge), over bytes its
// caller keeps.
class Movie {
public:
    static std::optional<Movie> parse(std::span<const uint8_t> bytes);
    Movie(Movie&& o) noexcept : bytes_(o.bytes_), raw_(o.raw_), counts_(std::move(o.counts_)) { o.raw_ = nullptr; }
    Movie(const Movie&) = delete;
    ~Movie();

    const std::unordered_map<uint16_t, size_t>& shape_counts() const { return counts_; }
    bool defines_buttons() const;
    std::optional<std::vector<std::pair<uint16_t, std::string_view>>> classes() const;
    std::optional<std::vector<Sprite>> sprites() const;
    std::optional<std::vector<Placement>> timeline() const;
    // The shape's bounds and its one fill colour; none when either is missing.
    std::optional<Look> look(uint16_t shape) const;
    // The raw look: bounds always, the colour when the first fill is one.
    bool raw_look(uint16_t shape, vicious_gfx_look_t& out) const;
    std::optional<std::vector<uint8_t>> replace_shapes(const std::vector<Body>& bodies) const;

private:
    Movie(std::span<const uint8_t> bytes, vicious_gfx_movie_t* raw) : bytes_(bytes), raw_(raw) {}
    std::span<const uint8_t> bytes_;
    vicious_gfx_movie_t* raw_;
    std::unordered_map<uint16_t, size_t> counts_;
};

// A DefineShape3 body of `contours` in one colour; none when one is not
// closed or a value does not fit.
std::optional<Body> shape(uint16_t id, const Rgba& rgba, const std::vector<Contour<Point>>& contours);

// ---- redrawing -------------------------------------------------------------------

enum class Style : int32_t { KeyCaps = 0, PlayStation = 1 };

enum class Refusal { NotIconMovie, Unreadable, NothingDrawn };

template <class T>
struct Drawn {
    std::optional<T> value;
    Refusal refusal = Refusal::NotIconMovie;
    static Drawn ok(T v) { return {std::move(v), {}}; }
    static Drawn no(Refusal r) { return {std::nullopt, r}; }
};

// The icon movie read: each icon that may be drawn anew, its number and its
// shapes back to front.
struct Icons {
    Movie movie;
    std::vector<std::pair<uint32_t, std::vector<uint16_t>>> icons;
};

inline constexpr int32_t kCellTwips = 1280;

const std::vector<Control>* controls(uint32_t number);
std::optional<Icons> read_icons(std::span<const uint8_t> movie, Refusal& refusal);

// The pictures of a moment. The title has one picture per button, and some
// pictures twice: `icon` is drawn with the key of `shows`, given to the title
// in place of button `of` at that `moment`, and `twin` in place of `icon`.
struct Spare {
    uint32_t icon, twin, of;
    Control shows;
    int32_t moment;  // VICIOUS_GAME_PROMPTS_*
};
inline constexpr Spare kSpares[4] = {{58, 17, 30, Control::Friendly, 1},
                                     {59, 26, 31, Control::PhoneBack, 2},
                                     {20, 17, 37, Control::Gas, 3},
                                     {29, 26, 35, Control::Brake, 3}};

// `spares`: kSpares are drawn too, and the bits of those that were (with
// their twins) are set in it.
Drawn<std::vector<uint8_t>> key_caps(std::span<const uint8_t> movie, const GlyphSource& glyph, uint32_t* spares = nullptr);
Drawn<std::vector<uint8_t>> playstation(std::span<const uint8_t> movie, const GlyphSource& glyph);
Drawn<std::vector<uint8_t>> redraw(Style style, std::span<const uint8_t> movie, const GlyphSource& glyph,
                                   uint32_t* spares = nullptr);

// The key cap labels (for tests): a virtual key's, and those of controls
// with the keys bound to each (or the stand-in pad's when `bound` is none).
std::optional<std::string_view> key_label(uint8_t virtual_key);
// The labels of the keys key_label has none for: a '\n' parts two rows, the
// key's own on the last.
std::optional<std::string_view> far_key_label(uint8_t virtual_key);
using Bound = std::vector<std::pair<Control, std::vector<uint8_t>>>;
std::optional<std::vector<std::string_view>> labels_for(const Bound* bound, std::span<const Control> controls);
std::optional<std::vector<Contour<Point>>> label(std::span<const std::string_view> keys,
                                                 const std::unordered_map<char32_t, Glyph>& glyphs);
std::optional<uint32_t> icon_number(std::string_view name);
// The class to look up in place of the icon class `name`, of the same length:
// none for any other name, or where `name` is right. `moment` and `spares` as
// bridge/game.h and key_caps have them.
const char* class_instead(std::string_view name, int32_t moment, uint32_t spares);

// Glyph outlines from the host's fonts (font.cpp).
class Fonts {
public:
    Fonts();
    ~Fonts();
    Fonts(const Fonts&) = delete;
    std::optional<Glyph> glyph(char32_t character) const;

private:
    struct Face;
    Face* letters_;
    Face* signs_;
};
std::optional<std::vector<Contour<Em>>> outline_contours(std::span<const uint8_t> bytes);

// Settings the hook takes before it is placed (hook.cpp).
bool use_bound_keys(Bound keys);
const Bound* bound_keys();

// UTF-8 to code points.
std::u32string code_points(std::string_view s);

// Lines for the log (`vicious_game` targets).
void log(int32_t level, std::string_view target, const std::string& line);

}  // namespace vicious::game::prompts
