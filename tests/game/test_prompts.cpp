// cpp/game/prompts against the recorded answers (cache\tests\game\
// prompts.txt): key caps and PlayStation symbols drawn
// into hand-built icon movies with several glyph sources, the log lines,
// the labels, icon numbers and the host fonts' outlines.
//
// Usage: test_prompts <prompts.txt>. Exit 77 (skipped) without the file.
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "bridge/core.h"
#include "bridge/game.h"
#include "game/prompts/prompts.h"

using namespace vicious::game::prompts;

namespace {

std::vector<std::string> g_lines;

uint64_t fnv(const uint8_t* p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 0x100000001b3ull;
    }
    return h;
}

std::vector<uint8_t> unhex(const std::string& s) {
    std::vector<uint8_t> out(s.size() / 2);
    for (size_t i = 0; i < out.size(); ++i) out[i] = uint8_t(std::stoul(s.substr(2 * i, 2), nullptr, 16));
    return out;
}

std::string hex(std::string_view s) {
    std::string out;
    char b[3];
    for (unsigned char c : s) {
        std::snprintf(b, sizeof b, "%02x", c);
        out += b;
    }
    return out;
}

std::string hex64(uint64_t v) {
    char b[17];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
    return b;
}

std::vector<std::string> split(const std::string& s, char by) {
    std::vector<std::string> out;
    size_t at = 0;
    for (;;) {
        const size_t next = s.find(by, at);
        out.push_back(s.substr(at, next - at));
        if (next == std::string::npos) return out;
        at = next + 1;
    }
}

Glyph square() {
    Contour<Em> c;
    c.start = {0.0, 0.0};
    for (Em p : {Em{0.0, 0.5}, Em{0.5, 0.5}, Em{0.5, 0.0}, Em{0.0, 0.0}}) c.edges.push_back(Edge<Em>::line(p));
    return Glyph{{c}, 0.6};
}

Fonts& fonts() {
    static Fonts f;
    return f;
}

std::optional<Glyph> glyph_of(const std::string& mode, char32_t c) {
    if (mode == "square") return square();
    if (mode == "none") return std::nullopt;
    if (mode == "noarrows") return c >= 0x2190 && c <= 0x2193 ? std::nullopt : std::optional<Glyph>(square());
    if (mode == "enter") return c == 0x21B5 ? std::optional<Glyph>(square()) : std::nullopt;
    if (mode == "back") return c == 0x232B ? std::optional<Glyph>(square()) : std::nullopt;
    return fonts().glyph(c);
}

template <class T>
void put(std::vector<uint8_t>& b, T v) {
    const auto* p = reinterpret_cast<const uint8_t*>(&v);
    b.insert(b.end(), p, p + sizeof v);
}

uint64_t glyph_hash(const Glyph& g) {
    std::vector<uint8_t> b;
    put(b, g.advance_ems);
    for (const auto& c : g.contours) {
        put(b, uint64_t(c.edges.size()));
        put(b, c.start[0]);
        put(b, c.start[1]);
        for (const auto& e : c.edges) {
            b.push_back(e.curve ? 1 : 0);
            for (double v : {e.control[0], e.control[1], e.to[0], e.to[1]}) put(b, v);
        }
    }
    return fnv(b.data(), b.size());
}

uint64_t contours_hash(const std::vector<Contour<Point>>& contours) {
    std::vector<uint8_t> b;
    for (const auto& c : contours) {
        put(b, uint64_t(c.edges.size()));
        put(b, c.start.x);
        put(b, c.start.y);
        for (const auto& e : c.edges) {
            b.push_back(e.curve ? 1 : 0);
            for (int32_t v : {e.control.x, e.control.y, e.to.x, e.to.y}) put(b, v);
        }
    }
    return fnv(b.data(), b.size());
}

std::string result(const Drawn<std::vector<uint8_t>>& d) {
    if (d.value) return "ok " + std::to_string(d.value->size()) + " " + hex64(fnv(d.value->data(), d.value->size()));
    static const char* const names[] = {"NotIconMovie", "Unreadable", "NothingDrawn"};
    return std::string("no ") + names[int(d.refusal)];
}

Bound bound_of(std::initializer_list<std::pair<Control, std::vector<uint8_t>>> rows) { return Bound(rows); }

}  // namespace

// The PlayStation prompts' lines, read off the log (cpp\core\log.h).
void playstation_lines(int32_t, const char* target, size_t tlen, const char* text, size_t len) {
    if (std::string_view(target, tlen) == "vicious_game::prompts::playstation") g_lines.emplace_back(text, len);
}
const bool g_tapped = (vicious_core_log_tap(playstation_lines), true);

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::ifstream in(argv[1]);
    if (!in) {
        std::printf("SKIP: no %s\n", argv[1]);
        return 77;
    }
    using C = Control;
    const Bound test_bound = bound_of({{C::A, {0x0E, 0x10, 0x0D}},
                                       {C::RightTrigger, {0x01}},
                                       {C::X, {0x20}},
                                       {C::Y, {'5'}},
                                       {C::B, {0x07, 0xFF}}});
    std::vector<uint8_t> movie;
    std::string name;
    size_t checked = 0, failed = 0;
    // The log lines of the last PlayStation call still to be matched.
    std::vector<std::string> pending;
    size_t pending_at = 0;
    auto settle = [&](const std::string& where) {
        if (pending_at != pending.size()) {
            ++failed;
            std::printf("FAIL %s: %zu more log lines than the record holds\n", where.c_str(), pending.size() - pending_at);
        }
        pending.clear();
        pending_at = 0;
    };
    auto check = [&](const std::string& what, const std::string& want, const std::string& got) {
        ++checked;
        if (want != got) {
            ++failed;
            if (failed < 40) std::printf("FAIL %s [%s]: want %s, got %s\n", what.c_str(), name.c_str(), want.c_str(), got.c_str());
        }
    };
    // A button's class at a moment: its spare's while the spare was drawn, else its own.
    {
        const auto as = [](int number, int32_t moment, uint32_t spares) {
            const char* instead = class_instead("platform_xbsx.input_icons.Main_Button_" + std::to_string(number), moment, spares);
            return instead ? std::to_string(*icon_number(instead)) : std::string("-");
        };
        const uint32_t all = (1u << std::size(kSpares)) - 1;
        for (const auto& [number, moment, spares, want] : std::vector<std::tuple<int, int32_t, uint32_t, const char*>>{
                 {37, 3, all, "20"}, {35, 3, all, "29"}, {37, 0, all, "-"}, {35, 1, all, "-"}, {37, 3, 3, "-"},
                 {30, 1, all, "58"}, {31, 2, all, "59"}, {30, 3, all, "-"}, {20, 0, all, "17"}, {29, 0, all, "26"},
                 {58, 0, all, "17"}, {59, 3, all, "26"}, {20, 0, 3, "-"}, {17, 3, all, "-"}})
            check("class_instead " + std::to_string(number) + " " + std::to_string(moment) + " " + std::to_string(spares), want, as(number, moment, spares));
    }
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line[0] == 'L') {
            ++checked;
            const std::string want = line.substr(2);
            if (pending_at >= pending.size() || pending[pending_at] != want) {
                ++failed;
                if (failed < 40)
                    std::printf("FAIL log [%s]: want %s\n  got %s\n", name.c_str(), want.c_str(),
                                pending_at < pending.size() ? pending[pending_at].c_str() : "(none)");
            }
            ++pending_at;
            continue;
        }
        settle(name);
        const auto f = split(line, ' ');
        switch (line[0]) {
        case 'M':
            name = f[1];
            movie = unhex(f[2]);
            break;
        case 'K':
        case 'P': {
            const std::string mode = f[1];
            uint32_t asked = 0;
            const GlyphSource glyph = [&](char32_t c) {
                ++asked;
                return glyph_of(mode, c);
            };
            g_lines.clear();
            const auto drawn = line[0] == 'K' ? key_caps(movie, glyph) : playstation(movie, glyph);
            std::string want = f[2];
            for (size_t i = 3; i < f.size(); ++i) want += " " + f[i];
            check(std::string(1, line[0]) + " " + mode, want, std::to_string(asked) + " " + result(drawn));
            if (line[0] == 'P') pending = g_lines;
            break;
        }
        case 'V': {
            const auto label = key_label(uint8_t(std::stoul(f[1])));
            check("key_label " + f[1], f[2], label ? hex(*label) : "-");
            break;
        }
        case 'F': {
            std::vector<Control> list;
            for (const auto& n : split(f[2], ',')) list.push_back(Control(std::stoul(n)));
            const auto got = labels_for(f[1] == "1" ? &test_bound : nullptr, list);
            std::string text = "-";
            if (got) {
                text.clear();
                for (size_t i = 0; i < got->size(); ++i) text += (i ? "," : "") + hex((*got)[i]);
            }
            check("labels_for " + f[1] + " " + f[2], f[3], text);
            break;
        }
        case 'A': {
            const std::string mode = f[1];
            std::vector<std::string> owned;
            for (const auto& k : split(f[2], ',')) {
                const auto b = unhex(k);
                owned.emplace_back(b.begin(), b.end());
            }
            std::vector<std::string_view> keys(owned.begin(), owned.end());
            std::unordered_map<char32_t, Glyph> glyphs;
            for (const auto& k : owned)
                for (char32_t c : code_points(k))
                    if (!glyphs.contains(c))
                        if (auto g = glyph_of(mode, c)) glyphs.emplace(c, std::move(*g));
            const auto got = label(keys, glyphs);
            check("label " + mode + " " + f[2], f[3], got ? hex64(contours_hash(*got)) : "-");
            break;
        }
        case 'N': {
            const auto got = icon_number(f[1]);
            check("icon_number " + f[1], f[2], got ? std::to_string(*got) : "-");
            break;
        }
        case 'G': {
            const auto got = fonts().glyph(char32_t(std::stoul(f[1], nullptr, 16)));
            check("glyph " + f[1], f[2], got ? hex64(glyph_hash(*got)) : "-");
            break;
        }
        case 'X': {
            const bool keys = use_bound_keys(bound_of({{C::A, {0x0E, 0x10, 0x0D}},
                                                       {C::B, {0x1B}},
                                                       {C::X, {0x20}},
                                                       {C::Y, {'5'}},
                                                       {C::Up, {'W'}},
                                                       {C::Down, {'S'}},
                                                       {C::Left, {'A'}},
                                                       {C::Right, {'D'}},
                                                       {C::LeftShoulder, {'Q'}},
                                                       {C::RightShoulder, {'E'}},
                                                       {C::LeftTrigger, {0x02}},
                                                       {C::RightTrigger, {0x01}},
                                                       {C::Menu, {0x1B}},
                                                       {C::View, {0x09}},
                                                       {C::LeftStickUp, {'W'}},
                                                       {C::LeftStickDown, {'S'}},
                                                       {C::LeftStickLeft, {'A'}},
                                                       {C::LeftStickRight, {'D'}},
                                                       {C::LeftStick, {0x10}}}));
            check("given once", "1", std::to_string(keys));
            check("given twice", "0", std::to_string(use_bound_keys({})));
            break;
        }
        default:
            ++failed;
            std::printf("FAIL: unknown line %.40s\n", line.c_str());
        }
    }
    settle(name);
    // The keys with no short label of their own: taken only where a control
    // has no other key, the number pad's in two rows, and beside others the
    // key's own row alone; each drawn with the host's fonts.
    {
        name = "far keys";
        const Bound far_keys = bound_of({{C::RightStickUp, {0x68}},
                                         {C::RightStickLeft, {0x64}},
                                         {C::RightStickDown, {0x62}},
                                         {C::RightStickRight, {0x66}},
                                         {C::A, {0x2E, 'E'}},
                                         {C::B, {0x07, 0x70}},
                                         {C::X, {0x07}},
                                         {C::LeftShoulder, {0x0E}},
                                         {C::View, {0xDC}}});
        const auto text = [&](std::initializer_list<Control> list) {
            const std::vector<Control> asked(list);
            const auto got = labels_for(&far_keys, asked);
            if (!got) return std::string("-");
            std::string out;
            for (const auto& l : *got) out += (out.empty() ? "" : " ") + std::string(l);
            return out;
        };
        check("number pad key", "Num\n8", text({C::RightStickUp}));
        check("number pad stick", "8 4 2 6", text({C::RightStickUp, C::RightStickLeft, C::RightStickDown, C::RightStickRight}));
        check("own label first", "E", text({C::A}));
        check("function key", "F1", text({C::B}));
        check("no label", "-", text({C::X}));
        check("wheel", "Whl\n\xE2\x86\x91", text({C::LeftShoulder}));
        check("punctuation", "\\", text({C::View}));
        size_t keys = 0;
        for (int vk = 0; vk < 256; ++vk) {
            const auto far_label = far_key_label(uint8_t(vk));
            if (!far_label) continue;
            ++keys;
            check("one label each " + std::to_string(vk), "-", key_label(uint8_t(vk)) ? "two" : "-");
            std::unordered_map<char32_t, Glyph> glyphs;
            for (char32_t c : code_points(*far_label))
                if (c != U'\n')
                    if (auto g = fonts().glyph(c)) glyphs.emplace(c, std::move(*g));
            const std::vector<std::string_view> one{*far_label};
            const auto drawn = label(one, glyphs);
            bool inside = drawn && !drawn->empty();
            if (inside)
                for (const auto& c : *drawn)
                    c.each_point([&](const Point& p) {
                        inside = inside && p.x >= 0 && p.y >= 0 && p.x <= kCellTwips && p.y <= kCellTwips;
                    });
            check("drawn in the cap " + std::string(*far_label), "yes", inside ? "yes" : "no");
        }
        check("keys", "63", std::to_string(keys));
    }
    std::printf("%zu checked, %zu failed\n", checked, failed);
    return failed == 0 && checked > 0 ? 0 : 1;
}
