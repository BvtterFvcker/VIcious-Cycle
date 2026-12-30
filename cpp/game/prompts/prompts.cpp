// The icon movie read, and redrawn as key caps: each icon becomes the key
// the keyboard's stand-in pad (or the player's own bindings) puts on the
// icon's control, a white cap with the key's name in black.
#include "game/prompts/prompts.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_set>

#include "core/pad.h"

namespace vicious::game::prompts {
namespace {

using C = Control;

// The icon numbers of the icon movie's sprites' class names and the controls
// each pictures (Series 1.0.2.1).
const std::vector<std::pair<uint32_t, std::vector<Control>>>& icons_table() {
    static const auto table = [] {
        const std::vector<Control> left{C::LeftStickUp, C::LeftStickLeft, C::LeftStickDown, C::LeftStickRight};
        const std::vector<Control> right{C::RightStickUp, C::RightStickLeft, C::RightStickDown, C::RightStickRight};
        const std::vector<Control> pad{C::Up, C::Down, C::Left, C::Right};
        return std::vector<std::pair<uint32_t, std::vector<Control>>>{
            {4, {C::Up}},
            {5, {C::Down}},
            {6, {C::Left}},
            {7, {C::Right}},
            {8, pad},
            {9, pad},
            {10, {C::Up, C::Down}},
            {11, {C::Left, C::Right}},
            {12, {C::LeftStickUp}},
            {13, {C::LeftStickDown}},
            {14, {C::LeftStickLeft}},
            {15, {C::LeftStickRight}},
            {16, {C::LeftStick}},
            {17, left},
            {18, {C::LeftStickUp, C::LeftStickDown}},
            {19, {C::LeftStickLeft, C::LeftStickRight}},
            {20, left},
            {21, {C::RightStickUp}},
            {22, {C::RightStickDown}},
            {23, {C::RightStickLeft}},
            {24, {C::RightStickRight}},
            {25, {C::RightStick}},
            {26, right},
            {27, {C::RightStickUp, C::RightStickDown}},
            {28, {C::RightStickLeft, C::RightStickRight}},
            {29, right},
            {30, {C::A}},
            {31, {C::B}},
            {32, {C::X}},
            {33, {C::Y}},
            {34, {C::LeftShoulder}},
            {35, {C::LeftTrigger}},
            {36, {C::RightShoulder}},
            {37, {C::RightTrigger}},
            {38, {C::Menu}},
            {39, {C::View}},
            {58, left},
            {59, right},
        };
    }();
    return table;
}

// Fewer known icons than this: not the icon movie.
constexpr size_t kFewestIcons = 20;
constexpr Control kFaceButtons[4] = {C::A, C::B, C::X, C::Y};

constexpr int32_t kCapMargin = 50;
constexpr int32_t kCapRadius = 220;
constexpr int32_t kLabelMargin = 250;
// The tallest a label's row is drawn (half the cell) and the rows' spacing.
constexpr double kTallestRow = 640.0;
constexpr double kRowEms = 1.05;

constexpr Rgba kWhite{0xFF, 0xFF, 0xFF, 0xFF};
constexpr Rgba kBlack{0, 0, 0, 0xFF};

constexpr uint8_t kVkBack = 0x08, kVkTab = 0x09, kVkReturn = 0x0D, kVkEscape = 0x1B, kVkLeft = 0x25, kVkUp = 0x26,
                  kVkRight = 0x27, kVkDown = 0x28;

uint16_t u16le(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }

Contour<Point> cap() {
    const int32_t low = kCapMargin, high = kCellTwips - kCapMargin;
    const int32_t inner_low = low + kCapRadius, inner_high = high - kCapRadius;
    auto pt = [](int32_t x, int32_t y) { return Point{x, y}; };
    auto corner = [&](int32_t cx, int32_t cy, int32_t x, int32_t y) { return Edge<Point>::bend(pt(cx, cy), pt(x, y)); };
    Contour<Point> c;
    c.start = pt(inner_low, low);
    c.edges = {
        Edge<Point>::line(pt(inner_high, low)),
        corner(high, low, high, inner_low),
        Edge<Point>::line(pt(high, inner_high)),
        corner(high, high, inner_high, high),
        Edge<Point>::line(pt(inner_low, high)),
        corner(low, high, low, inner_high),
        Edge<Point>::line(pt(low, inner_low)),
        corner(low, low, inner_low, low),
    };
    return c;
}

// The shapes a sprite places back to front, when it is one still frame of
// placements; none when it changes over time or masks.
std::optional<std::vector<uint16_t>> still_shapes(const Sprite& sprite) {
    std::vector<std::pair<uint16_t, uint16_t>> placed;
    for (const Placement& p : sprite.placements) {
        if (p.kind != VICIOUS_GFX_PLACE || p.frame != 0) return std::nullopt;
        placed.emplace_back(p.depth, p.character);
    }
    std::sort(placed.begin(), placed.end());
    for (size_t i = 1; i < placed.size(); ++i)
        if (placed[i - 1].first == placed[i].first) return std::nullopt;
    std::vector<uint16_t> out;
    for (const auto& [depth, shape] : placed) out.push_back(shape);
    return out;
}

// How many times each character is placed anywhere; none when a placement
// does not say what it places.
std::optional<std::unordered_map<uint16_t, uint32_t>> uses(const std::vector<Sprite>& sprites,
                                                           const std::vector<Placement>& timeline) {
    std::unordered_map<uint16_t, uint32_t> counts;
    auto see = [&](const Placement& p) {
        switch (p.kind) {
        case VICIOUS_GFX_PLACE:
        case VICIOUS_GFX_MASK:
        case VICIOUS_GFX_REPLACE: ++counts[p.character]; return true;
        case VICIOUS_GFX_MODIFY:
        case VICIOUS_GFX_REMOVE: return true;
        default: return false;
        }
    };
    for (const Sprite& s : sprites)
        for (const Placement& p : s.placements)
            if (!see(p)) return std::nullopt;
    for (const Placement& p : timeline)
        if (!see(p)) return std::nullopt;
    return counts;
}

std::optional<std::vector<std::string_view>> input_labels(std::span<const Control> controls) {
    return labels_for(bound_keys(), controls);
}

}  // namespace

const char* control_name(Control c) {
    static const char* const names[] = {
        "Menu",         "View",          "A",           "B",           "X",           "Y",
        "Up",           "Down",          "Left",        "Right",       "LeftShoulder", "RightShoulder",
        "LeftStick",    "RightStick",    "LeftTrigger", "RightTrigger", "LeftStickUp", "LeftStickDown",
        "LeftStickLeft", "LeftStickRight", "RightStickUp", "RightStickDown", "RightStickLeft", "RightStickRight",
        "Friendly",     "PhoneBack",    "Gas",            "Brake",
    };
    return names[size_t(c)];
}

std::u32string code_points(std::string_view s) {
    std::u32string out;
    for (size_t i = 0; i < s.size();) {
        const uint8_t b = uint8_t(s[i]);
        char32_t c;
        size_t n;
        if (b < 0x80) {
            c = b;
            n = 1;
        } else if (b >> 5 == 6) {
            c = b & 0x1F;
            n = 2;
        } else if (b >> 4 == 14) {
            c = b & 0x0F;
            n = 3;
        } else {
            c = b & 0x07;
            n = 4;
        }
        for (size_t k = 1; k < n && i + k < s.size(); ++k) c = c << 6 | (uint8_t(s[i + k]) & 0x3F);
        out.push_back(c);
        i += n;
    }
    return out;
}

// ---- the movie, through formats' C bridge ----------------------------------------

std::optional<Movie> Movie::parse(std::span<const uint8_t> bytes) {
    vicious_gfx_movie_t* raw = vicious_gfx_movie_parse(bytes.data(), bytes.size());
    if (!raw) return std::nullopt;
    Movie m(bytes, raw);
    const size_t n = vicious_gfx_shape_counts(raw, nullptr, nullptr, 0);
    std::vector<uint16_t> ids(n);
    std::vector<size_t> counts(n);
    vicious_gfx_shape_counts(raw, ids.data(), counts.data(), n);
    for (size_t i = 0; i < n; ++i) m.counts_.emplace(ids[i], counts[i]);
    return std::optional<Movie>(std::move(m));
}

Movie::~Movie() {
    if (raw_) vicious_gfx_movie_free(raw_);
}

bool Movie::defines_buttons() const { return vicious_gfx_defines_buttons(raw_) != 0; }

namespace {
struct Blob {
    vicious_formats_blob_t b{};
    ~Blob() {
        if (b.data) vicious_formats_free(b);
    }
};
std::vector<Placement> placements_of(const uint8_t* p, size_t n) {
    std::vector<Placement> out(n / sizeof(vicious_gfx_placement_t));
    for (size_t i = 0; i < out.size(); ++i) {
        vicious_gfx_placement_t r;
        std::memcpy(&r, p + i * sizeof r, sizeof r);
        out[i] = {r.frame, r.depth, r.character, r.kind};
    }
    return out;
}
}  // namespace

std::optional<std::vector<std::pair<uint16_t, std::string_view>>> Movie::classes() const {
    Blob blob;
    if (!vicious_gfx_classes(raw_, &blob.b)) return std::nullopt;
    std::vector<std::pair<uint16_t, std::string_view>> out;
    for (size_t at = 0; at + 18 <= blob.b.len; at += 18) {
        uint64_t off, len;
        std::memcpy(&off, blob.b.data + at + 2, 8);
        std::memcpy(&len, blob.b.data + at + 10, 8);
        out.emplace_back(u16le(blob.b.data + at),
                         std::string_view(reinterpret_cast<const char*>(bytes_.data() + off), size_t(len)));
    }
    return out;
}

std::optional<std::vector<Sprite>> Movie::sprites() const {
    Blob blob;
    if (!vicious_gfx_sprites(raw_, &blob.b)) return std::nullopt;
    std::vector<Sprite> out;
    const uint8_t* b = blob.b.data;
    const size_t len = blob.b.len;
    size_t at = 0;
    while (at + 6 <= len) {
        const uint16_t id = u16le(b + at);
        uint32_t n;
        std::memcpy(&n, b + at + 2, 4);
        at += 6;
        const size_t end = std::min(at + size_t(n) * sizeof(vicious_gfx_placement_t), len);
        out.push_back({id, placements_of(b + at, end - at)});
        at = end;
    }
    return out;
}

std::optional<std::vector<Placement>> Movie::timeline() const {
    Blob blob;
    if (!vicious_gfx_timeline(raw_, &blob.b)) return std::nullopt;
    return placements_of(blob.b.data, blob.b.len);
}

bool Movie::raw_look(uint16_t shape, vicious_gfx_look_t& out) const { return vicious_gfx_shape_look(raw_, shape, &out) != 0; }

std::optional<Look> Movie::look(uint16_t shape) const {
    vicious_gfx_look_t l{};
    if (!raw_look(shape, l)) return std::nullopt;
    const std::array<double, 4> room{double(l.low_x), double(l.low_y), double(l.high_x), double(l.high_y)};
    if (!(room[2] > room[0] && room[3] > room[1]) || !l.has_rgba) return std::nullopt;
    return Look{room, {l.rgba[0], l.rgba[1], l.rgba[2], l.rgba[3]}};
}

std::optional<std::vector<uint8_t>> Movie::replace_shapes(const std::vector<Body>& bodies) const {
    std::vector<vicious_gfx_body_t> raw;
    raw.reserve(bodies.size());
    for (const Body& b : bodies) raw.push_back({b.id, b.bytes.data(), b.bytes.size()});
    Blob blob;
    if (!vicious_gfx_replace_shapes(raw_, raw.data(), raw.size(), &blob.b)) return std::nullopt;
    return std::vector<uint8_t>(blob.b.data, blob.b.data + blob.b.len);
}

std::optional<Body> shape(uint16_t id, const Rgba& rgba, const std::vector<Contour<Point>>& contours) {
    std::vector<std::vector<vicious_gfx_edge_t>> edges(contours.size());
    std::vector<vicious_gfx_contour_t> raw(contours.size());
    for (size_t c = 0; c < contours.size(); ++c) {
        for (const auto& e : contours[c].edges)
            edges[c].push_back({e.curve ? 1u : 0u, e.control.x, e.control.y, e.to.x, e.to.y});
        raw[c] = {contours[c].start.x, contours[c].start.y, edges[c].data(), edges[c].size()};
    }
    Blob blob;
    if (!vicious_gfx_shape(id, rgba.data(), raw.data(), raw.size(), &blob.b)) return std::nullopt;
    return Body{id, std::vector<uint8_t>(blob.b.data, blob.b.data + blob.b.len)};
}

// ---- labels ----------------------------------------------------------------------

std::optional<std::string_view> key_label(uint8_t vk) {
    static constexpr std::string_view kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static constexpr std::string_view kDigits = "0123456789";
    switch (vk) {
    case 0x01: return "LMB";
    case 0x02: return "RMB";
    case 0x04: return "MMB";
    case 0x05: return "M4";
    case 0x06: return "M5";
    case kVkBack: return "\xE2\x8C\xAB";
    case kVkTab: return "Tab";
    case kVkReturn: return "\xE2\x86\xB5";
    case 0x10:
    case 0xA0:
    case 0xA1: return "Shift";
    case 0x11:
    case 0xA2:
    case 0xA3: return "Ctrl";
    case 0x12:
    case 0xA4:
    case 0xA5: return "Alt";
    case kVkEscape: return "Esc";
    case 0x20: return "Space";
    case kVkLeft: return "\xE2\x86\x90";
    case kVkUp: return "\xE2\x86\x91";
    case kVkRight: return "\xE2\x86\x92";
    case kVkDown: return "\xE2\x86\x93";
    default: break;
    }
    if (vk >= '0' && vk <= '9') return kDigits.substr(vk - '0', 1);
    if (vk >= 'A' && vk <= 'Z') return kLetters.substr(vk - 'A', 1);
    return std::nullopt;
}

std::optional<std::string_view> far_key_label(uint8_t vk) {
    static constexpr std::string_view kPad[16] = {"Num\n0", "Num\n1", "Num\n2", "Num\n3", "Num\n4", "Num\n5",
                                                  "Num\n6", "Num\n7", "Num\n8", "Num\n9", "Num\n*", "Num\n+",
                                                  "Num\n,", "Num\n-", "Num\n.", "Num\n/"};
    static constexpr std::string_view kFunction[24] = {"F1",  "F2",  "F3",  "F4",  "F5",  "F6",  "F7",  "F8",
                                                       "F9",  "F10", "F11", "F12", "F13", "F14", "F15", "F16",
                                                       "F17", "F18", "F19", "F20", "F21", "F22", "F23", "F24"};
    if (vk >= 0x60 && vk <= 0x6F) return kPad[vk - 0x60];
    if (vk >= 0x70 && vk <= 0x87) return kFunction[vk - 0x70];
    switch (vk) {
    // The wheel's two (bindings.cpp's WHEEL_UP and WHEEL_DOWN).
    case 0x0E: return "Whl\n\xE2\x86\x91";
    case 0x0F: return "Whl\n\xE2\x86\x93";
    case 0x14: return "Caps";
    case 0x21: return "PgUp";
    case 0x22: return "PgDn";
    case 0x23: return "End";
    case 0x24: return "Home";
    case 0x2D: return "Ins";
    case 0x2E: return "Del";
    case 0x5B:
    case 0x5C: return "Win";
    // Punctuation, as the launcher's Controls tab names it.
    case 0xBA: return ";";
    case 0xBB: return "=";
    case 0xBC: return ",";
    case 0xBD: return "-";
    case 0xBE: return ".";
    case 0xBF: return "/";
    case 0xC0: return "`";
    case 0xDB: return "[";
    case 0xDC:
    case 0xE2: return "\\";
    case 0xDD: return "]";
    case 0xDE: return "'";
    default: return std::nullopt;
    }
}

std::optional<std::vector<std::string_view>> labels_for(const Bound* bound, std::span<const Control> controls) {
    std::vector<std::string_view> out;
    for (Control control : controls) {
        std::optional<std::string_view> found;
        if (bound) {
            for (const auto& [to, keys] : *bound) {
                if (to != control) continue;
                for (uint8_t key : keys)
                    if ((found = key_label(key))) break;
                for (size_t k = 0; !found && k < keys.size(); ++k) found = far_key_label(keys[k]);
                if (found) break;
            }
        } else {
            found = key_label(vicious::core::pad::fallback_key(vicious::core::pad::Control(uint32_t(control))));
        }
        if (!found) return std::nullopt;
        // Beside others only the key's own row: four of the number pad's read 8 4 2 6.
        if (controls.size() > 1) found->remove_prefix(found->find('\n') + 1);
        out.push_back(*found);
    }
    return out;
}

std::optional<std::vector<Contour<Point>>> label(std::span<const std::string_view> keys,
                                                 const std::unordered_map<char32_t, Glyph>& glyphs) {
    std::vector<std::string> rows;
    if (keys.size() == 4) {
        rows.push_back(std::string(keys[0]) + std::string(keys[1]));
        rows.push_back(std::string(keys[2]) + std::string(keys[3]));
    } else {
        std::string all;
        for (auto k : keys) all += k;
        const size_t part = all.find('\n');
        rows.push_back(all.substr(0, part));
        if (part != std::string::npos) rows.push_back(all.substr(part + 1));
    }
    std::vector<std::vector<Contour<Em>>> placed;
    double down = 0.0;
    for (const std::string& row : rows) {
        std::vector<Contour<Em>> contours;
        double pen = 0.0;
        for (char32_t ch : code_points(row)) {
            const auto g = glyphs.find(ch);
            if (g == glyphs.end()) return std::nullopt;
            for (const auto& c : g->second.contours)
                contours.push_back(c.map<Em>([&](Em p) { return Em{p[0] + pen, down - p[1]}; }));
            pen += g->second.advance_ems;
        }
        placed.push_back(std::move(contours));
        down += kRowEms;
    }
    auto extent = [](const std::vector<Contour<Em>>& contours, int axis) {
        double low = std::numeric_limits<double>::max(), high = std::numeric_limits<double>::lowest();
        for (const auto& c : contours)
            c.each_point([&](const Em& p) {
                low = std::fmin(low, p[axis]);
                high = std::fmax(high, p[axis]);
            });
        return std::pair{low, high};
    };
    std::vector<std::pair<double, double>> widths, heights;
    for (const auto& row : placed) {
        widths.push_back(extent(row, 0));
        heights.push_back(extent(row, 1));
    }
    double widest = 0.0, tallest_row = 0.0;
    for (auto [low, high] : widths) widest = std::fmax(widest, high - low);
    for (auto [low, high] : heights) tallest_row = std::fmax(tallest_row, high - low);
    double top = std::numeric_limits<double>::max(), bottom = std::numeric_limits<double>::lowest();
    for (auto [a, b] : heights) {
        top = std::fmin(top, a);
        bottom = std::fmax(bottom, b);
    }
    if (!(widest > 0.0 && tallest_row > 0.0)) return std::nullopt;
    const double room = double(kCellTwips - 2 * kLabelMargin);
    const double scale = std::fmin(std::fmin(room / widest, room / (bottom - top)), kTallestRow / tallest_row);
    const double middle = double(kCellTwips) / 2.0;
    std::vector<Contour<Point>> out;
    for (size_t r = 0; r < placed.size(); ++r) {
        const auto [low, high] = widths[r];
        auto twips = [&](Em p) {
            return Point{whole(middle + (p[0] - (low + high) / 2.0) * scale),
                         whole(middle + (p[1] - (top + bottom) / 2.0) * scale)};
        };
        for (const auto& c : placed[r]) out.push_back(c.map<Point>(twips));
    }
    return out;
}

std::optional<uint32_t> icon_number(std::string_view name) {
    const size_t under = name.rfind('_');
    if (under == std::string_view::npos) return std::nullopt;
    const std::string_view digits = name.substr(under + 1);
    if (digits.empty()) return std::nullopt;
    uint64_t n = 0;
    for (char d : digits) {
        if (d < '0' || d > '9') return std::nullopt;
        n = n * 10 + uint64_t(d - '0');
        if (n > UINT32_MAX) return std::nullopt;
    }
    return uint32_t(n);
}

const std::vector<Control>* controls(uint32_t number) {
    for (const auto& [known, list] : icons_table())
        if (known == number) return &list;
    return nullptr;
}

std::optional<Icons> read_icons(std::span<const uint8_t> bytes, Refusal& refusal) {
    refusal = Refusal::NotIconMovie;
    auto movie = Movie::parse(bytes);
    if (!movie) return std::nullopt;
    // The class table first: it alone tells most movies apart. The first
    // class of each known number names that icon's sprite.
    const auto classes = movie->classes();
    if (!classes) return std::nullopt;
    std::unordered_set<uint32_t> numbers;
    std::unordered_map<uint16_t, uint32_t> wanted;
    for (const auto& [sprite, name] : *classes) {
        const auto number = icon_number(name);
        if (!number || !controls(*number)) continue;
        if (numbers.insert(*number).second) wanted.emplace(sprite, *number);
    }
    auto has_icon = [&](Control button) {
        for (const auto& [number, list] : icons_table())
            if (list.size() == 1 && list[0] == button && numbers.contains(number)) return true;
        return false;
    };
    if (numbers.size() < kFewestIcons || !std::all_of(std::begin(kFaceButtons), std::end(kFaceButtons), has_icon))
        return std::nullopt;
    refusal = Refusal::Unreadable;
    if (movie->defines_buttons()) return std::nullopt;
    const auto sprites = movie->sprites();
    if (!sprites) return std::nullopt;
    const auto timeline = movie->timeline();
    if (!timeline) return std::nullopt;
    const auto used = uses(*sprites, *timeline);
    if (!used) return std::nullopt;
    std::vector<std::pair<uint32_t, std::vector<uint16_t>>> icons;
    for (const Sprite& s : *sprites) {
        const auto w = wanted.find(s.id);
        if (w == wanted.end()) continue;
        const uint32_t number = w->second;
        wanted.erase(w);
        auto shapes = still_shapes(s);
        if (shapes) icons.emplace_back(number, std::move(*shapes));
    }
    refusal = Refusal::NotIconMovie;
    if (size_t(std::count_if(icons.begin(), icons.end(), [](const auto& i) { return i.second.size() >= 2; })) <
        kFewestIcons)
        return std::nullopt;
    const auto& definitions = movie->shape_counts();
    std::erase_if(icons, [&](const auto& icon) {
        for (uint16_t s : icon.second) {
            const auto u = used->find(s);
            const auto d = definitions.find(s);
            if (u == used->end() || u->second != 1 || d == definitions.end() || d->second != 1) return true;
        }
        return false;
    });
    return Icons{std::move(*movie), std::move(icons)};
}

const char* class_instead(std::string_view name, int32_t moment, uint32_t spares) {
    static constexpr std::string_view kIcon = "platform_xbsx.input_icons.Main_Button_";
    static constexpr const char* kIcons[std::size(kSpares)] = {
        "platform_xbsx.input_icons.Main_Button_58", "platform_xbsx.input_icons.Main_Button_59",
        "platform_xbsx.input_icons.Main_Button_20", "platform_xbsx.input_icons.Main_Button_29"};
    static constexpr const char* kTwins[std::size(kSpares)] = {
        "platform_xbsx.input_icons.Main_Button_17", "platform_xbsx.input_icons.Main_Button_26",
        "platform_xbsx.input_icons.Main_Button_17", "platform_xbsx.input_icons.Main_Button_26"};
    if (name.size() != kIcon.size() + 2 || !name.starts_with(kIcon)) return nullptr;
    const auto number = icon_number(name);
    for (size_t i = 0; number && i < std::size(kSpares); ++i) {
        if ((spares & (1u << i)) == 0) continue;
        if (*number == kSpares[i].icon) return kTwins[i];
        if (*number == kSpares[i].of && moment == kSpares[i].moment) return kIcons[i];
    }
    return nullptr;
}

Drawn<std::vector<uint8_t>> key_caps(std::span<const uint8_t> bytes, const GlyphSource& glyph, uint32_t* spares) {
    Refusal refusal;
    auto read = read_icons(bytes, refusal);
    if (!read) return Drawn<std::vector<uint8_t>>::no(refusal);
    // The labels of an icon: a spare's are its control's, where a key is bound to it and its twin is there.
    const auto has = [&](uint32_t number) {
        return std::any_of(read->icons.begin(), read->icons.end(),
                           [&](const auto& icon) { return icon.first == number && icon.second.size() >= 2; });
    };
    const auto labels_of = [&](uint32_t number, bool* spare) -> std::optional<std::vector<std::string_view>> {
        const auto* list = controls(number);
        if (!list) return std::nullopt;
        for (const Spare& s : kSpares)
            if (spares && s.icon == number && has(s.twin) && has(s.of))
                if (auto own = labels_for(bound_keys(), {&s.shows, 1})) {
                    *spare = true;
                    return own;
                }
        return input_labels(*list);
    };
    bool spare = false;
    // The font is asked for each character once.
    std::unordered_set<char32_t> asked;
    std::unordered_map<char32_t, Glyph> glyphs;
    for (const auto& [number, shapes] : read->icons) {
        const auto labels = labels_of(number, &spare);
        if (!labels) continue;
        for (auto text : *labels)
            for (char32_t ch : code_points(text))
                if (ch != U'\n' && asked.insert(ch).second)
                    if (auto found = glyph(ch)) glyphs.emplace(ch, std::move(*found));
    }
    std::vector<Body> bodies;
    for (const auto& [number, shapes] : read->icons) {
        // The back shape becomes the cap, the next one the label, and any
        // further ones nothing.
        if (shapes.size() < 2) continue;
        const uint16_t back = shapes[0], front = shapes[1];
        spare = false;
        const auto keys = labels_of(number, &spare);
        if (!keys) continue;
        const auto contours = label(*keys, glyphs);
        if (!contours) continue;
        auto drawn_label = shape(front, kBlack, *contours);
        if (!drawn_label) continue;
        // Fill style 0, as the title's own shapes have it.
        auto drawn_cap = shape(back, kWhite, {cap()});
        if (!drawn_cap) return Drawn<std::vector<uint8_t>>::no(Refusal::Unreadable);
        bodies.push_back(std::move(*drawn_cap));
        bodies.push_back(std::move(*drawn_label));
        for (size_t i = 0; spare && i < std::size(kSpares); ++i)
            if (kSpares[i].icon == number) *spares |= 1u << i;
        for (size_t k = 2; k < shapes.size(); ++k) {
            auto empty = shape(shapes[k], kBlack, {});
            if (!empty) return Drawn<std::vector<uint8_t>>::no(Refusal::Unreadable);
            bodies.push_back(std::move(*empty));
        }
    }
    if (bodies.empty()) return Drawn<std::vector<uint8_t>>::no(Refusal::NothingDrawn);
    auto out = read->movie.replace_shapes(bodies);
    if (!out) return Drawn<std::vector<uint8_t>>::no(Refusal::Unreadable);
    return Drawn<std::vector<uint8_t>>::ok(std::move(*out));
}

Drawn<std::vector<uint8_t>> redraw(Style style, std::span<const uint8_t> movie, const GlyphSource& glyph,
                                   uint32_t* spares) {
    return style == Style::PlayStation ? playstation(movie, glyph) : key_caps(movie, glyph, spares);
}

}  // namespace vicious::game::prompts
