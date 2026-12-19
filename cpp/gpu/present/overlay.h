// Panels of text the layer draws over the frame it presents: the performance
// panel (perf.cpp) in the top left corner, and a panel in the middle of the
// top, each shown and hidden on its own. Drawn on the host side, at the output size, after the
// title's frame is copied into the swap chain's buffer.
//
// A panel is opaque. It is drawn into pixels on the processor once per
// change of its content, into an upload buffer of its own, and each present
// while it shows copies that buffer into the back buffer
// (CopyTextureRegion), on either path a picture reaches the swap chain by
// (the host's present, and frame generation's own presents). With none
// shown, the present reads one flag and nothing else is done; nothing runs
// on the recording threads.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vicious::gpu::present {

using Rgb = std::array<uint8_t, 3>;

// The colour of a span of text.
struct Tone {
    enum Kind : uint8_t {
        Heading,
        Text,
        Dim,
        // A value as it stands.
        Value,
        // A value fixed elsewhere (by the environment).
        Fixed,
        // "Takes effect at once".
        Now,
        // "Takes effect at the next start".
        Later,
        // A colour of its own (the performance panel's memory pools).
        Own,
    };
    Kind kind = Text;
    Rgb rgb{};
    constexpr Tone(Kind k = Text) : kind(k) {}
    static constexpr Tone of(Rgb c) {
        Tone t(Own);
        t.rgb = c;
        return t;
    }
};

// What a row is, which sets its height and its background.
struct Band {
    enum Kind : uint8_t {
        Plain,
        // The panel's title row.
        Title,
        // The row the cursor is on.
        Selected,
        // A thin row with a line across.
        Rule,
        // A bar graph across the row, oldest bar first, the newest against
        // the right margin: each bar's height (255 the row's) and colour
        // (`bars`). Its spans are not drawn.
        Bars,
        // A row of two lines' height whose first span is drawn at twice the
        // size (each of its characters takes two columns); the other spans
        // stand on its baseline.
        Head,
        // A thin bar across the row, `thick` pixels high before scaling, a
        // pixel below the row's top: a dim track, the `parts` laid on it from
        // the left (each's length in 65,535ths of the track, and its colour),
        // and a light mark across the row's height at `mark` (the same
        // scale). The row is three pixels higher than the bar. Its spans are
        // not drawn.
        Meter,
    };
    Kind kind = Plain;
    std::vector<std::pair<uint8_t, Tone>> bars;
    std::vector<std::pair<uint16_t, Rgb>> parts;
    std::optional<uint16_t> mark;
    uint8_t thick = 0;
};

// Text at a column of the panel's grid.
struct Span {
    uint16_t column = 0;
    std::string text;
    Tone tone;
};

struct Row {
    Band band;
    std::vector<Span> spans;
};

// A panel: rows of spans on a grid `columns` characters wide (what is past
// the edge is cut).
struct Panel {
    uint16_t columns = 0;
    std::vector<Row> rows;
};

// Shows `panel` in the top left corner from the next present on, in place
// of the one shown there; shows none there.
void show_in_corner(Panel panel);
void hide_corner();
// The same for the middle of the top.
void show_at_top(Panel panel);
void hide_top();
// Whether a panel is to be drawn.
bool shown();

// ---- buildnote.cpp ----

// The note at the top while shaders or pipelines are built during play,
// shown or hidden as the counts stand; called at each of the title's frames.
void build_note();

// ---- font.cpp ----

// A glyph's size before smoothing.
constexpr size_t FONT_WIDTH = 5, FONT_HEIGHT = 9;
using Glyph = std::array<std::array<bool, 2 * FONT_WIDTH>, 2 * FONT_HEIGHT>;
// The glyph of `c` smoothed to twice its size: 2 * FONT_HEIGHT rows of
// 2 * FONT_WIDTH pixels, true where set; a box for what the font does not
// have.
Glyph glyph(char32_t c);

// The characters of UTF-8 `text`, a byte that starts none counted as one.
std::u32string chars(const std::string& text);

}  // namespace vicious::gpu::present
