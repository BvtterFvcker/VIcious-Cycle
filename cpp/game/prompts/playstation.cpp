// PlayStation symbols in place of the Xbox button pictures, drawn from lines
// and arcs into the shapes each icon already has: the hook can give a shape
// a new body, never add one.
//
// A, B, X and Y keep their disc and their letters' colour; the letters
// become cross, circle, square and triangle outlines. The shoulders and
// triggers become tags reading L1, R1, L2 and R2, the stick clicks read L3
// and R3 in a plain disc, View becomes the touchpad, Menu the Options
// button, and the direction pad four separate arrows, pressed ones bright.
// The sticks' directions keep their own pictures.
#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <unordered_map>

#include "bridge/game.h"
#include "game/prompts/prompts.h"

namespace vicious::game::prompts {
namespace {

using C = Control;
using Shape = Contour<Twips>;
using Room = std::array<double, 4>;  // left, top, right, bottom

constexpr double kHalfRoot2 = 0.70710678118654752440;
constexpr double kTurn = 2.0 * std::numbers::pi;

constexpr Twips kCellMiddle{kCellTwips / 2.0, kCellTwips / 2.0};

// A title letter's share of its disc (14 to 15 of 30 to 33 pixels at
// 1440p); the face symbols are sized against the disc it gives.
constexpr double kLetterInDisc = 0.46;
// Each symbol's width and stroke, as shares of the disc.
constexpr std::array<double, 2> kCircle{0.715, 0.105};
constexpr std::array<double, 2> kTriangle{0.755, 0.12};
constexpr std::array<double, 2> kSquare{0.62, 0.10};
constexpr std::array<double, 2> kCross{0.63, 0.12};
constexpr double kTriangleHeight = 0.9;
// The triangle's bounds raised by this share of its height, so that it
// reads as centred.
constexpr double kTriangleRaise = 0.11;
constexpr std::array<double, 2> kStickLettering{0.71, 0.46};
constexpr double kTouchpadTop = 1.2;
constexpr double kTouchpadBottom = 1.0;
constexpr double kTouchpadHeight = 0.5;
constexpr double kTouchpadBow = 0.06;
constexpr std::array<double, 2> kOptionsPill{0.32, 0.544};
constexpr std::array<double, 3> kOptionsLines{0.48, 0.096, 0.08};
constexpr double kOptionsGap = 0.112;
constexpr double kTagHeight = 1.0 / 0.56;
constexpr double kTagWidth = 1.2;
constexpr double kTagCorner = 0.2;
constexpr std::array<double, 2> kTagLettering{0.76, 0.56};
constexpr double kBumperTag = 1.5;
constexpr double kDpadReach = 0.45;
constexpr double kDpadWidth = 0.28;
constexpr double kDpadGap = 0.05;
constexpr Rgba kDpadPressed{0xFF, 0xFF, 0xFF, 0xFF};
constexpr Rgba kDpadIdle{0x8A, 0x8A, 0x8A, 0xFF};
// The band along a tag's or the touchpad's edge: of the tag's height, of
// the frame.
constexpr double kTagRing = 0.09;
constexpr double kTouchpadRing = 0.06;
// The least lightness apart that lettering is read on.
constexpr double kReadable = 96.0;

enum class Symbol { Cross, Circle, Square, Triangle };
const char* symbol_name(Symbol s) {
    switch (s) {
    case Symbol::Cross: return "Cross";
    case Symbol::Circle: return "Circle";
    case Symbol::Square: return "Square";
    default: return "Triangle";
    }
}

enum class Kind { Face, Bumper, Trigger, Stick, Touchpad, Options, Dpad };

struct Redraw {
    Kind kind;
    Symbol symbol = Symbol::Cross;
    const char* text = nullptr;
    const std::vector<Control>* pressed = nullptr;

    // As the log has always written it.
    std::string describe() const {
        switch (kind) {
        case Kind::Face: return std::string("Face(") + symbol_name(symbol) + ")";
        case Kind::Bumper: return std::string("Bumper(\"") + text + "\")";
        case Kind::Trigger: return std::string("Trigger(\"") + text + "\")";
        case Kind::Stick: return std::string("Stick(\"") + text + "\")";
        case Kind::Touchpad: return "Touchpad";
        case Kind::Options: return "Options";
        default: {
            std::string s = "Dpad([";
            for (size_t i = 0; i < pressed->size(); ++i) s += (i ? ", " : "") + std::string(control_name((*pressed)[i]));
            return s + "])";
        }
        }
    }
};

std::optional<Redraw> redraw_of(const std::vector<Control>& list) {
    if (list.size() == 1) {
        switch (list[0]) {
        case C::A: return Redraw{Kind::Face, Symbol::Cross};
        case C::B: return Redraw{Kind::Face, Symbol::Circle};
        case C::X: return Redraw{Kind::Face, Symbol::Square};
        case C::Y: return Redraw{Kind::Face, Symbol::Triangle};
        case C::LeftShoulder: return Redraw{Kind::Bumper, {}, "L1"};
        case C::RightShoulder: return Redraw{Kind::Bumper, {}, "R1"};
        case C::LeftTrigger: return Redraw{Kind::Trigger, {}, "L2"};
        case C::RightTrigger: return Redraw{Kind::Trigger, {}, "R2"};
        case C::LeftStick: return Redraw{Kind::Stick, {}, "L3"};
        case C::RightStick: return Redraw{Kind::Stick, {}, "R3"};
        case C::View: return Redraw{Kind::Touchpad};
        case C::Menu: return Redraw{Kind::Options};
        default: break;
        }
    }
    const bool all_pad = std::all_of(list.begin(), list.end(), [](Control c) {
        return c == C::Up || c == C::Down || c == C::Left || c == C::Right;
    });
    if (!list.empty() && all_pad) return Redraw{Kind::Dpad, {}, nullptr, &list};
    return std::nullopt;
}

// Twice a polygon's signed area: above zero when it runs clockwise on the
// screen (y down).
double turning(std::span<const Twips> points) {
    double sum = 0.0;
    for (size_t i = 0; i < points.size(); ++i) {
        const Twips& a = points[i];
        const Twips& b = points[(i + 1) % points.size()];
        sum += a[0] * b[1] - b[0] * a[1];
    }
    return sum;
}

// A closed polygon, clockwise when filled, the other way for a hole.
Shape polygon(std::span<const Twips> given, bool filled) {
    std::vector<Twips> points(given.begin(), given.end());
    if ((turning(points) > 0.0) != filled) std::reverse(points.begin(), points.end());
    Shape c;
    c.start = points[0];
    for (size_t i = 1; i < points.size(); ++i) c.edges.push_back(Edge<Twips>::line(points[i]));
    c.edges.push_back(Edge<Twips>::line(c.start));
    return c;
}

// A circle of eight curves, clockwise when filled.
Shape circle(Twips middle, double radius, bool filled) {
    constexpr uint32_t kCurves = 8;
    const double step = kTurn / double(kCurves) * (filled ? 1.0 : -1.0);
    const double reach = radius / std::cos(step / 2.0);
    auto at = [&](double angle, double from) {
        return Twips{middle[0] + from * std::cos(angle), middle[1] + from * std::sin(angle)};
    };
    Shape c;
    c.start = at(0.0, radius);
    for (uint32_t i = 1; i <= kCurves; ++i)
        c.edges.push_back(Edge<Twips>::bend(at((double(i) - 0.5) * step, reach),
                                            i == kCurves ? c.start : at(double(i) * step, radius)));
    return c;
}

std::array<Twips, 3> triangle_corners(Twips middle, double width) {
    const double height = width * kTriangleHeight;
    const double x = middle[0], y = middle[1] - height * kTriangleRaise;
    return {Twips{x, y - height / 2.0}, Twips{x + width / 2.0, y + height / 2.0},
            Twips{x - width / 2.0, y + height / 2.0}};
}

// The corners drawn in by `by` on every side, scaled about their incentre.
std::array<Twips, 3> inset(const std::array<Twips, 3>& corners, double by) {
    auto length = [](Twips a, Twips b) { return std::hypot(a[0] - b[0], a[1] - b[1]); };
    const auto& [a, b, c] = corners;
    const double sides[3] = {length(b, c), length(c, a), length(a, b)};
    const double perimeter = sides[0] + sides[1] + sides[2];
    Twips centre;
    for (int axis = 0; axis < 2; ++axis) {
        double sum = 0.0;
        for (int k = 0; k < 3; ++k) sum += sides[k] * corners[k][axis];
        centre[axis] = sum / perimeter;
    }
    const double inradius = std::fabs(turning(corners)) / perimeter;
    const double scale = (inradius - by) / inradius;
    std::array<Twips, 3> out;
    for (int k = 0; k < 3; ++k)
        for (int axis = 0; axis < 2; ++axis) out[k][axis] = centre[axis] + (corners[k][axis] - centre[axis]) * scale;
    return out;
}

std::vector<Shape> symbol(Symbol which, Twips middle, double disc) {
    std::array<double, 2> sizes = which == Symbol::Cross    ? kCross
                                  : which == Symbol::Circle ? kCircle
                                  : which == Symbol::Square ? kSquare
                                                            : kTriangle;
    const double size = sizes[0] * disc, stroke = sizes[1] * disc;
    const double x = middle[0], y = middle[1];
    switch (which) {
    case Symbol::Cross: {
        // A plus with flat ends turned an eighth of a turn.
        const double half = stroke / 2.0;
        const double reach = size * kHalfRoot2 - half;
        const Twips plus[12] = {{half, reach},   {half, half},     {reach, half},   {reach, -half},
                                {half, -half},   {half, -reach},   {-half, -reach}, {-half, -half},
                                {-reach, -half}, {-reach, half},   {-half, half},   {-half, reach}};
        std::array<Twips, 12> turned;
        for (int i = 0; i < 12; ++i) {
            const double u = plus[i][0], v = plus[i][1];
            turned[i] = {x + (u - v) * kHalfRoot2, y + (u + v) * kHalfRoot2};
        }
        return {polygon(turned, true)};
    }
    case Symbol::Circle: {
        const double radius = size / 2.0;
        return {circle(middle, radius, true), circle(middle, radius - stroke, false)};
    }
    case Symbol::Square: {
        auto square = [&](double half) {
            return std::array<Twips, 4>{Twips{x - half, y - half}, Twips{x + half, y - half},
                                        Twips{x + half, y + half}, Twips{x - half, y + half}};
        };
        return {polygon(square(size / 2.0), true), polygon(square(size / 2.0 - stroke), false)};
    }
    default: {
        const auto corners = triangle_corners(middle, size);
        return {polygon(corners, true), polygon(inset(corners, stroke), false)};
    }
    }
}

Shape touchpad_grown(Twips middle, double frame, double grow) {
    const double x = middle[0], y = middle[1];
    const double top = y - frame * kTouchpadHeight / 2.0 - grow;
    const double bottom = y + frame * kTouchpadHeight / 2.0 + grow;
    const double wide = frame * kTouchpadTop / 2.0 + grow;
    const double narrow = frame * kTouchpadBottom / 2.0 + grow;
    Shape c;
    c.start = {x - wide, top};
    c.edges = {
        Edge<Twips>::line({x + wide, top}),
        Edge<Twips>::line({x + narrow, bottom}),
        // A quadratic bows half as far as its control point.
        Edge<Twips>::bend({x, bottom + 2.0 * frame * kTouchpadBow}, {x - narrow, bottom}),
        Edge<Twips>::line(c.start),
    };
    return c;
}

Shape touchpad(Twips middle, double frame) { return touchpad_grown(middle, frame, 0.0); }

// The contour run the other way round: a filled outline becomes a hole.
Shape reversed(const Shape& contour) {
    std::vector<Twips> points{contour.start};
    for (const auto& e : contour.edges) points.push_back(e.to);
    Shape out;
    out.start = points.back();
    for (size_t i = contour.edges.size(); i-- > 0;) {
        const auto& e = contour.edges[i];
        out.edges.push_back(e.curve ? Edge<Twips>::bend(e.control, points[i]) : Edge<Twips>::line(points[i]));
    }
    return out;
}

// A band inside a filled outline: the outline, with the shrunk one as its
// hole.
std::vector<Shape> ring(Shape outline, const Shape& shrunk) { return {std::move(outline), reversed(shrunk)}; }

Shape rounded_box(Twips middle, std::array<double, 2> half, double radius) {
    const double x = middle[0], y = middle[1];
    const double left = x - half[0], right = x + half[0], top = y - half[1], bottom = y + half[1];
    Shape c;
    c.start = {left + radius, top};
    c.edges = {
        Edge<Twips>::line({right - radius, top}),   Edge<Twips>::bend({right, top}, {right, top + radius}),
        Edge<Twips>::line({right, bottom - radius}), Edge<Twips>::bend({right, bottom}, {right - radius, bottom}),
        Edge<Twips>::line({left + radius, bottom}),  Edge<Twips>::bend({left, bottom}, {left, bottom - radius}),
        Edge<Twips>::line({left, top + radius}),     Edge<Twips>::bend({left, top}, c.start),
    };
    return c;
}

// Three short lines over a small upright pill.
std::vector<Shape> options(Twips middle, double frame) {
    const double x = middle[0], y = middle[1];
    const double pill_width = kOptionsPill[0] * frame, pill_height = kOptionsPill[1] * frame;
    const double width = kOptionsLines[0] * frame, thickness = kOptionsLines[1] * frame, gap = kOptionsLines[2] * frame;
    const double lines = 3.0 * thickness + 2.0 * gap;
    const double top = y - (lines + kOptionsGap * frame + pill_height) / 2.0;
    std::vector<Shape> contours;
    for (int i = 0; i < 3; ++i) {
        const double upper = top + double(i) * (thickness + gap);
        const Twips bar[4] = {{x - width / 2.0, upper},
                              {x + width / 2.0, upper},
                              {x + width / 2.0, upper + thickness},
                              {x - width / 2.0, upper + thickness}};
        contours.push_back(polygon(bar, true));
    }
    const Twips pill_middle{x, top + lines + kOptionsGap * frame + pill_height / 2.0};
    contours.push_back(rounded_box(pill_middle, {pill_width / 2.0, pill_height / 2.0}, pill_width / 2.0));
    return contours;
}

// The direction pad's arm for `direction`, pointing at the middle.
Shape arrow(Twips middle, double frame, Control direction) {
    const double reach = kDpadReach * frame, half = kDpadWidth * frame / 2.0, gap = kDpadGap * frame;
    const Twips up[5] = {{-half, -reach}, {half, -reach}, {half, -gap - half}, {0.0, -gap}, {-half, -gap - half}};
    std::array<Twips, 5> points;
    for (int i = 0; i < 5; ++i) {
        const double u = up[i][0], v = up[i][1];
        Twips t;
        switch (direction) {
        case C::Right: t = {-v, u}; break;
        case C::Down: t = {-u, -v}; break;
        case C::Left: t = {v, -u}; break;
        default: t = {u, v}; break;
        }
        points[i] = {middle[0] + t[0], middle[1] + t[1]};
    }
    return polygon(points, true);
}

Twips middle_of(const Room& r) { return {(r[0] + r[2]) / 2.0, (r[1] + r[3]) / 2.0}; }

using Glyphs = std::unordered_map<char32_t, Glyph>;
using Characters = std::vector<std::vector<Contour<Em>>>;

// The characters of `text` set in one row, y down from the baseline, and
// the room they take.
std::optional<std::pair<Characters, Room>> set(std::string_view text, const Glyphs& glyphs) {
    double pen = 0.0;
    Characters characters;
    for (char32_t ch : code_points(text)) {
        const auto g = glyphs.find(ch);
        if (g == glyphs.end()) return std::nullopt;
        std::vector<Contour<Em>> own;
        for (const auto& c : g->second.contours) own.push_back(c.map<Em>([&](Em p) { return Em{p[0] + pen, -p[1]}; }));
        characters.push_back(std::move(own));
        pen += g->second.advance_ems;
    }
    Room room{std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
              std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    for (const auto& ch : characters)
        for (const auto& c : ch)
            c.each_point([&](const Em& p) {
                room[0] = std::fmin(room[0], p[0]);
                room[1] = std::fmin(room[1], p[1]);
                room[2] = std::fmax(room[2], p[0]);
                room[3] = std::fmax(room[3], p[1]);
            });
    if (!(room[2] > room[0] && room[3] > room[1])) return std::nullopt;
    return std::pair{std::move(characters), room};
}

// `text` as large as fits `room`, centred in it, each character apart.
std::optional<std::vector<std::vector<Shape>>> lettering(std::string_view text, const Glyphs& glyphs, const Room& room) {
    auto placed = set(text, glyphs);
    if (!placed) return std::nullopt;
    const auto& [characters, own] = *placed;
    const double scale = std::fmin((room[2] - room[0]) / (own[2] - own[0]), (room[3] - room[1]) / (own[3] - own[1]));
    const Twips to = middle_of(room), from = middle_of(own);
    std::vector<std::vector<Shape>> out;
    for (const auto& ch : characters) {
        std::vector<Shape> shapes;
        for (const auto& c : ch)
            shapes.push_back(c.map<Twips>([&](Em p) {
                return Twips{to[0] + (p[0] - from[0]) * scale, to[1] + (p[1] - from[1]) * scale};
            }));
        out.push_back(std::move(shapes));
    }
    return out;
}

std::vector<Shape> concat(const std::vector<std::vector<Shape>>& parts) {
    std::vector<Shape> out;
    for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
    return out;
}

std::vector<Contour<Point>> rounded(const std::vector<Shape>& contours) {
    std::vector<Contour<Point>> out;
    for (const auto& c : contours) out.push_back(c.map<Point>([](Twips p) { return Point{whole(p[0]), whole(p[1])}; }));
    return out;
}

struct Tag {
    Shape box;
    Room lettering;
    Shape shrunk;
};

// A shoulder's tag in the middle of `frame`, for lettering `letters` tall
// and no larger than the frame, then `scale` times that.
Tag tag(const Room& frame, double letters, double scale) {
    double height = std::fmin(letters * kTagHeight, frame[3] - frame[1]);
    double width = std::fmin(height * kTagWidth, frame[2] - frame[0]);
    width = width * scale;
    height = height * scale;
    const Twips m = middle_of(frame);
    const double corner = height * kTagCorner;
    Shape box = rounded_box(m, {width / 2.0, height / 2.0}, corner);
    const double band = height * kTagRing;
    Shape shrunk = rounded_box(m, {width / 2.0 - band, height / 2.0 - band}, std::fmax(corner - band, 0.0));
    const double w = width * kTagLettering[0] / 2.0, h = height * kTagLettering[1] / 2.0;
    return {std::move(box), {m[0] - w, m[1] - h, m[0] + w, m[1] + h}, std::move(shrunk)};
}

double lightness(const Rgba& c) { return 0.2126 * double(c[0]) + 0.7152 * double(c[1]) + 0.0722 * double(c[2]); }

// Of `colours`, the one `letters` stand out on most (the last of equals).
Rgba to_read_on(const Rgba& letters, std::span<const Rgba> colours) {
    if (colours.empty()) return letters;
    auto apart = [&](const Rgba& c) { return std::fabs(lightness(c) - lightness(letters)); };
    Rgba best = colours[0];
    for (size_t i = 1; i < colours.size(); ++i)
        if (!(apart(colours[i]) < apart(best))) best = colours[i];
    return best;
}

// A tag's fill under `letters`: one of `colours` they stand out on, else
// white under dark letters and black under light ones.
Rgba tag_fill(const Rgba& letters, std::span<const Rgba> colours) {
    const Rgba fill = to_read_on(letters, colours);
    if (std::fabs(lightness(fill) - lightness(letters)) >= kReadable) return fill;
    if (lightness(letters) < 128.0) return {0xFF, 0xFF, 0xFF, 0xFF};
    return {0, 0, 0, 0xFF};
}

struct Seen {
    Room room;
    Rgba rgba;
};
std::optional<Seen> look(const Movie& movie, uint16_t shape) {
    auto l = movie.look(shape);
    if (!l) return std::nullopt;
    return Seen{l->room, l->rgba};
}

// The new bodies of one icon's shapes, back to front; none when the icon
// keeps its picture.
std::optional<std::vector<Body>> redrawn(const Movie& movie, const Redraw& redraw, const std::vector<uint16_t>& shapes,
                                         const Glyphs& glyphs, std::optional<double> stick_disc) {
    if (shapes.size() < 2) return std::nullopt;
    const uint16_t back = shapes.front(), front = shapes.back();
    const auto back_look = look(movie, back);
    if (!back_look) return std::nullopt;
    const auto front_look = look(movie, front);
    if (!front_look) return std::nullopt;
    const Room frame = back_look->room;
    const Rgba frame_rgba = back_look->rgba;
    const Room room = front_look->room;
    const Rgba rgba = front_look->rgba;
    auto drawn = [&](const std::vector<Shape>& contours) { return shape(front, rgba, rounded(contours)); };
    const double disc = (room[3] - room[1]) / kLetterInDisc;
    const double across = std::fmin(frame[2] - frame[0], frame[3] - frame[1]);
    // The shapes between the back and the front, drawn empty.
    auto between = [&](std::vector<Body>& bodies) {
        for (size_t i = 1; i + 1 < shapes.size(); ++i) {
            auto b = shape(shapes[i], rgba, {});
            if (!b) return false;
            bodies.push_back(std::move(*b));
        }
        return true;
    };
    std::vector<Body> bodies;
    auto put = [&](std::optional<Body> b) {
        if (!b) return false;
        bodies.push_back(std::move(*b));
        return true;
    };
    switch (redraw.kind) {
    case Kind::Face:
        if (!put(drawn(symbol(redraw.symbol, middle_of(frame), disc)))) return std::nullopt;
        break;
    case Kind::Stick: {
        const double x = kCellMiddle[0], y = kCellMiddle[1];
        const double d = stick_disc.value_or(across);
        const double width = kStickLettering[0] * d / 2.0, height = kStickLettering[1] * d / 2.0;
        const Room lettering_room{x - width, y - height, x + width, y + height};
        if (!put(shape(back, frame_rgba, rounded({circle({x, y}, d / 2.0, true)})))) return std::nullopt;
        const auto letters = lettering(redraw.text, glyphs, lettering_room);
        if (!letters || !put(drawn(concat(*letters)))) return std::nullopt;
        if (!between(bodies)) return std::nullopt;
        break;
    }
    case Kind::Touchpad: {
        // The silhouette in the frame's colour, outlined in the colour of
        // View's own lines so it does not read as a dark box on a dark scene.
        const Shape silhouette = touchpad(middle_of(frame), across);
        const Shape shrunk = touchpad_grown(middle_of(frame), across, -across * kTouchpadRing);
        const auto outline = ring(silhouette, shrunk);
        if (!put(shape(back, frame_rgba, rounded({silhouette})))) return std::nullopt;
        if (!between(bodies)) return std::nullopt;
        if (!put(shape(front, rgba, rounded(outline)))) return std::nullopt;
        break;
    }
    case Kind::Options: {
        if (!put(shape(back, frame_rgba, rounded(options(middle_of(frame), across))))) return std::nullopt;
        if (!between(bodies)) return std::nullopt;
        if (!put(shape(front, rgba, {}))) return std::nullopt;
        break;
    }
    case Kind::Dpad: {
        static constexpr Control kDirections[4] = {C::Up, C::Right, C::Down, C::Left};
        auto arrows = [&](bool on) {
            std::vector<Shape> out;
            for (Control d : kDirections) {
                const bool pressed = std::find(redraw.pressed->begin(), redraw.pressed->end(), d) != redraw.pressed->end();
                if (pressed == on) out.push_back(arrow(kCellMiddle, double(kCellTwips), d));
            }
            return out;
        };
        if (!put(shape(back, kDpadIdle, rounded(arrows(false))))) return std::nullopt;
        if (!between(bodies)) return std::nullopt;
        if (!put(shape(front, kDpadPressed, rounded(arrows(true))))) return std::nullopt;
        break;
    }
    case Kind::Bumper: {
        const Tag t = tag(frame, room[3] - room[1], kBumperTag);
        const auto outline = ring(t.box, t.shrunk);
        if (!put(shape(back, frame_rgba, rounded({t.box})))) return std::nullopt;
        const auto letters = lettering(redraw.text, glyphs, t.lettering);
        if (!letters || !put(drawn(concat(*letters)))) return std::nullopt;
        // The first shape between, when there is one, outlines the tag in
        // the letters' colour; the others go.
        for (size_t i = 1; i + 1 < shapes.size(); ++i)
            if (!put(shape(shapes[i], rgba, i == 1 ? rounded(outline) : std::vector<Contour<Point>>{})))
                return std::nullopt;
        break;
    }
    case Kind::Trigger: {
        // The two front shapes, left one first.
        if (shapes.size() < 3) return std::nullopt;
        const uint16_t next = shapes[shapes.size() - 2];
        const auto other = look(movie, next);
        if (!other) return std::nullopt;
        struct Letter {
            uint16_t shape;
            Room room;
            Rgba rgba;
        };
        Letter pair[2] = {{next, other->room, other->rgba}, {front, room, rgba}};
        if (middle_of(pair[1].room)[0] < middle_of(pair[0].room)[0]) std::swap(pair[0], pair[1]);
        const double letters = std::fmax(other->room[3], room[3]) - std::fmin(other->room[1], room[1]);
        const Tag t = tag(frame, letters, 1.0);
        const auto set_letters = lettering(redraw.text, glyphs, t.lettering);
        if (!set_letters || set_letters->size() != 2) return std::nullopt;
        // The title's trigger is a black outline (the back shape), a white
        // body (the first shape between) and black letters: the tag is filled
        // with whichever of the two the letters stand out on, inside a band
        // of the other. With no shape between, the back shape is the tag.
        const size_t rest_end = shapes.size() - 2;
        if (rest_end > 1) {
            const uint16_t body = shapes[1];
            const auto body_look = look(movie, body);
            const Rgba body_rgba = body_look ? body_look->rgba : frame_rgba;
            const Rgba choices[2] = {body_rgba, frame_rgba};
            const Rgba fill = tag_fill(pair[0].rgba, choices);
            const Rgba edge = fill == frame_rgba ? body_rgba : frame_rgba;
            if (!put(shape(back, edge, rounded({t.box})))) return std::nullopt;
            if (!put(shape(body, fill, rounded({t.shrunk})))) return std::nullopt;
        } else {
            const Rgba choices[1] = {frame_rgba};
            if (!put(shape(back, tag_fill(pair[0].rgba, choices), rounded({t.box})))) return std::nullopt;
        }
        if (!put(shape(pair[0].shape, pair[0].rgba, rounded((*set_letters)[0])))) return std::nullopt;
        if (!put(shape(pair[1].shape, pair[1].rgba, rounded((*set_letters)[1])))) return std::nullopt;
        for (size_t i = 2; i < rest_end; ++i)
            if (!put(shape(shapes[i], rgba, {}))) return std::nullopt;
        break;
    }
    }
    return bodies;
}

std::string colour_text(const std::optional<Seen>& seen) {
    if (!seen) return "None";
    const Rgba& c = seen->rgba;
    return "Some([" + std::to_string(c[0]) + ", " + std::to_string(c[1]) + ", " + std::to_string(c[2]) + ", " +
           std::to_string(c[3]) + "])";
}

}  // namespace

Drawn<std::vector<uint8_t>> playstation(std::span<const uint8_t> bytes, const GlyphSource& glyph) {
    Refusal refusal;
    auto read = read_icons(bytes, refusal);
    if (!read) return Drawn<std::vector<uint8_t>>::no(refusal);
    const Movie& movie = read->movie;
    Glyphs glyphs;
    for (char32_t ch : std::u32string(U"LR123"))
        if (auto g = glyph(ch)) glyphs.emplace(ch, std::move(*g));
    // The plain disc of the sticks' own icons (a stick's L or R), for L3 and
    // R3: the smaller side of the first such icon's back shape.
    std::optional<double> stick_disc;
    for (const auto& [number, shapes] : read->icons) {
        const auto* list = controls(number);
        if (!list || list->size() != 4 || std::find(list->begin(), list->end(), C::LeftStickUp) == list->end()) continue;
        if (!shapes.empty())
            if (auto l = look(movie, shapes.front()))
                stick_disc = std::fmin(l->room[2] - l->room[0], l->room[3] - l->room[1]);
        break;
    }
    std::vector<Body> bodies;
    for (const auto& [number, shapes] : read->icons) {
        const auto* list = controls(number);
        if (!list) continue;
        const auto how = redraw_of(*list);
        if (!how) continue;
        // What each redrawn icon was made of, once (the title reads the
        // movie once): a shape drawn in a colour that does not suit it is
        // found from here.
        const std::optional<Seen> first = shapes.empty() ? std::nullopt : look(movie, shapes.front());
        const std::optional<Seen> last = shapes.empty() ? std::nullopt : look(movie, shapes.back());
        log(3, "playstation",
            "prompts: PlayStation icon icon=" + std::to_string(number) + " redraw=" + how->describe() +
                " shapes=" + std::to_string(shapes.size()) + " back=" + colour_text(first) +
                " front=" + colour_text(last));
        if (auto drawn = redrawn(movie, *how, shapes, glyphs, stick_disc))
            for (auto& b : *drawn) bodies.push_back(std::move(b));
    }
    if (bodies.empty()) return Drawn<std::vector<uint8_t>>::no(Refusal::NothingDrawn);
    auto out = movie.replace_shapes(bodies);
    if (!out) return Drawn<std::vector<uint8_t>>::no(Refusal::Unreadable);
    return Drawn<std::vector<uint8_t>>::ok(std::move(*out));
}

}  // namespace vicious::game::prompts
