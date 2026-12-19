// The overlay's panels (overlay.h): where each shows, drawing one into
// pixels, and the copy of the drawn panel into the back buffer (D3D12).
#include "gpu/present/overlay.h"

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstring>
#include <cmath>
#include <mutex>
#include <string_view>
#include <tuple>

#include "bridge/gpuhost.h"
#include "bridge/gpupick.h"
#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"

namespace vicious::gpu::present {
namespace {

// A place a panel is drawn at, each with a panel of its own: the output's
// top left corner (show_in_corner) and the middle of its top (show_at_top).
enum class Place : size_t { Corner = 0, Top = 1 };

constexpr Place PLACES[2] = {Place::Corner, Place::Top};

// A place's panel: whether it shows, and the panel with its number (one more
// at each show, over all places).
struct Slot {
    std::atomic<bool> shown{false};
    std::mutex lock;
    std::optional<std::pair<uint64_t, Panel>> panel;
};

Slot SLOTS[2];
// Whether any panel shows: the one thing the present reads while none does.
std::atomic<bool> SHOWN{false};
// Held while a place's flag and SHOWN change together, so that one place
// hiding does not clear SHOWN while the other is being shown.
std::mutex CHANGING;
std::atomic<uint64_t> NUMBER{0};

void put(Place place, Panel panel) {
    Slot& slot = SLOTS[size_t(place)];
    const uint64_t number = NUMBER.fetch_add(1, std::memory_order_relaxed) + 1;
    {
        std::lock_guard held(slot.lock);
        slot.panel.emplace(number, std::move(panel));
    }
    std::lock_guard changing(CHANGING);
    slot.shown.store(true, std::memory_order_release);
    SHOWN.store(true, std::memory_order_release);
}

void take_away(Place place) {
    std::lock_guard changing(CHANGING);
    SLOTS[size_t(place)].shown.store(false, std::memory_order_release);
    bool any = false;
    for (const Slot& s : SLOTS) any = any || s.shown.load(std::memory_order_acquire);
    SHOWN.store(any, std::memory_order_release);
}

// A cell of the grid before scaling: the smoothed glyph (10 x 18) and a
// pixel of space on either side and below it.
constexpr uint32_t CELL_W = 12;
constexpr uint32_t GLYPH_H = 18;
// Rows' heights before scaling, and the panel's margin.
constexpr uint32_t ROW_H = 26;
constexpr uint32_t TITLE_H = 34;
constexpr uint32_t RULE_H = 12;
constexpr uint32_t MARGIN = 20;

// How a panel is drawn: the scale of its pixels, and its spacing before
// scaling.
struct Look {
    // Pixels of the picture for one before scaling; need not be whole.
    float scale = 1;
    // Around the rows, and between the panel's sides and its text.
    uint32_t margin = MARGIN;
    // A plain row's height.
    uint32_t row = ROW_H;
    // A line around the panel.
    bool border = true;

    // The corner panel's: closer set, with no line around it.
    static Look corner(float scale) { return Look{scale, 12, 22, false}; }
    // A length before scaling, in the picture's pixels.
    uint32_t px(uint32_t v) const { return uint32_t(std::round(float(v) * scale)); }
};

// The panels' colours: neon purple on a near-black purple, with hot pink
// and teal for the marks and the effect notes.
constexpr Rgb BACKGROUND = {20, 10, 34};
constexpr Rgb BORDER = {190, 80, 255};
constexpr Rgb TITLE_BAND = {58, 20, 92};
constexpr Rgb SELECTED_BAND = {104, 34, 160};
constexpr Rgb RULE = {86, 42, 124};
constexpr Rgb MARK = {255, 110, 199};

Rgb colour_of(Tone tone) {
    switch (tone.kind) {
        case Tone::Heading: return {255, 228, 255};
        case Tone::Text: return {228, 214, 244};
        case Tone::Dim: return {156, 126, 186};
        case Tone::Value: return {214, 142, 255};
        case Tone::Fixed: return {255, 170, 96};
        case Tone::Now: return {96, 236, 224};
        case Tone::Later: return {255, 112, 196};
        case Tone::Own: return tone.rgb;
    }
    return tone.rgb;
}

uint32_t row_height(const Band& band, const Look& look) {
    switch (band.kind) {
        case Band::Title: return TITLE_H;
        case Band::Rule: return RULE_H;
        case Band::Bars:
        case Band::Head: return 2 * look.row;
        case Band::Meter: return uint32_t(band.thick) + 3;
        case Band::Plain:
        case Band::Selected: return look.row;
    }
    return look.row;
}

// Where the first row starts before scaling: a title row against the
// border, any other a margin below it.
uint32_t top_of(const Panel& panel, const Look& look) {
    return !panel.rows.empty() && panel.rows.front().band.kind == Band::Title ? 1 : look.margin;
}

// The panel's size in pixels before scaling.
std::pair<uint32_t, uint32_t> size_of(const Panel& panel, const Look& look) {
    const uint32_t width = 2 * look.margin + uint32_t(panel.columns) * CELL_W;
    uint32_t height = top_of(panel, look) + look.margin;
    for (const Row& r : panel.rows) height += row_height(r.band, look);
    return {width, height};
}

// A panel drawn: `width` x `height` pixels, RGB, rows top to bottom.
struct Picture {
    uint32_t width = 0, height = 0;
    std::vector<Rgb> pixels;
};

// Draws `panel` as `look` has it. An edge is its place before scaling times
// the look's scale, rounded to a pixel. A glyph's pixels are laid over the
// picture by how much of each of the picture's they cover, so text keeps its
// shape at a scale that is not whole; at a whole scale every pixel is
// covered wholly or not at all.
Picture raster(const Panel& panel, const Look look) {
    const auto [w, h] = size_of(panel, look);
    const auto px = [&](uint32_t v) { return look.px(v); };
    const uint32_t width = std::max<uint32_t>(px(w), 1), height = std::max<uint32_t>(px(h), 1);
    const uint32_t one = std::max<uint32_t>(px(1), 1);
    std::vector<Rgb> pixels(size_t(width) * height, BACKGROUND);
    const auto fill = [&](uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, Rgb colour) {
        x0 = std::min(x0, width);
        x1 = std::min(x1, width);
        for (uint32_t y = y0; y < std::min(y1, height); ++y) {
            const size_t row = size_t(y) * width;
            if (x0 < x1) std::fill(pixels.begin() + ptrdiff_t(row + x0), pixels.begin() + ptrdiff_t(row + x1), colour);
        }
    };
    if (look.border) {
        fill(0, 0, width, one, BORDER);
        fill(0, height - one, width, height, BORDER);
        fill(0, 0, one, height, BORDER);
        fill(width - one, 0, width, height, BORDER);
    }
    uint32_t y = top_of(panel, look);
    // Text, drawn once the bands are down: column, top before scaling, the
    // glyphs' size (1, or 2 for a head row's first span), text, colour.
    std::vector<std::tuple<uint32_t, uint32_t, uint32_t, const std::string*, Rgb>> texts;
    for (const Row& row : panel.rows) {
        const uint32_t rh = row_height(row.band, look);
        const uint32_t y0 = px(y), y1 = px(y + rh);
        switch (row.band.kind) {
            case Band::Title: fill(one, y0, width - one, y1, TITLE_BAND); break;
            case Band::Selected:
                fill(px(look.margin / 2), y0, width - px(look.margin / 2), y1, SELECTED_BAND);
                break;
            case Band::Rule: {
                const uint32_t line = px(y + rh / 2);
                fill(px(look.margin), line, width - px(look.margin), line + one, RULE);
                break;
            }
            case Band::Bars: {
                // A baseline, and the bars standing on it in slots of three
                // (two of bar, one of gap) before scaling.
                const auto& bars = row.band.bars;
                const uint32_t left = look.margin, right = w - look.margin;
                const uint32_t base = y + rh - 1;
                fill(px(left), px(base), px(right), y1, RULE);
                const size_t shown = std::min<size_t>(bars.size(), (right - left) / 3);
                uint32_t x = right - uint32_t(shown) * 3;
                for (size_t i = bars.size() - shown; i < bars.size(); ++i) {
                    const auto [tall, tone_of] = bars[i];
                    const uint32_t bar = std::max<uint32_t>(uint32_t(tall) * (rh - 2) / 255, tall > 0 ? 1 : 0);
                    fill(px(x), px(base - bar), px(x + 2), px(base), colour_of(tone_of));
                    x += 3;
                }
                y += rh;
                continue;
            }
            case Band::Meter: {
                const uint32_t left = px(look.margin), right = px(w - look.margin);
                const uint32_t top = px(y + 1);
                const uint32_t bottom = std::max(px(y + 1 + uint32_t(row.band.thick)), top + 1);
                fill(left, top, right, bottom, RULE);
                const auto along = [&](uint64_t at) { return left + uint32_t(at * uint64_t(right - left) / 0xFFFF); };
                uint64_t at = 0;
                for (const auto& [len, colour] : row.band.parts) {
                    const uint64_t next = std::min<uint64_t>(at + len, 0xFFFF);
                    fill(along(at), top, along(next), bottom, colour);
                    at = next;
                }
                if (row.band.mark) {
                    const uint32_t x = std::min(along(*row.band.mark), right - one);
                    fill(x, y0, x + one, y1, MARK);
                }
                y += rh;
                continue;
            }
            case Band::Plain:
            case Band::Head: break;
        }
        // Glyphs sit in the middle of their row. In a head row the first
        // span's are twice the size and the others stand on its baseline (a
        // glyph's is 14 of its 18 rows down).
        const bool head = row.band.kind == Band::Head;
        const uint32_t tall = GLYPH_H * (head ? 2 : 1);
        const uint32_t first = y + (rh > tall ? rh - tall : 0) / 2;
        for (size_t n = 0; n < row.spans.size(); ++n) {
            const Span& span = row.spans[n];
            const uint32_t big = head && n == 0 ? 2 : 1;
            const uint32_t at = head && n != 0 ? first + 14 : first;
            texts.emplace_back(uint32_t(span.column), at, big, &span.text, colour_of(span.tone));
        }
        y += rh;
    }
    for (const auto& [column0, top, big, text, colour] : texts) {
        const std::u32string cs = chars(*text);
        for (size_t i = 0; i < cs.size(); ++i) {
            const uint32_t column = column0 + uint32_t(i) * big;
            if (column + big > uint32_t(panel.columns)) break;
            const char32_t c = cs[i];
            if (c == U' ') continue;
            const Glyph g = glyph(c);
            const uint32_t left = look.margin + column * CELL_W + big;
            // The picture's pixels for one of the glyph's.
            const float k = look.scale * float(big);
            const uint32_t x0 = px(left), y0 = px(top);
            const uint32_t x1 = std::min(px(left + uint32_t(g[0].size()) * big), width);
            const uint32_t y1 = std::min(px(top + GLYPH_H * big), height);
            for (uint32_t py = y0; py < y1; ++py) {
                const float v0 = float(py - y0) / k, v1 = float(py + 1 - y0) / k;
                for (uint32_t pxl = x0; pxl < x1; ++pxl) {
                    const float u0 = float(pxl - x0) / k, u1 = float(pxl + 1 - x0) / k;
                    float cover = 0;
                    const size_t gy_end = std::min(g.size(), size_t(std::ceil(v1)));
                    for (size_t gy = size_t(v0); gy < gy_end; ++gy) {
                        const float high = std::min(v1, float(gy) + 1) - std::max(v0, float(gy));
                        const size_t gx_end = std::min(g[gy].size(), size_t(std::ceil(u1)));
                        for (size_t gx = size_t(u0); gx < gx_end; ++gx)
                            if (g[gy][gx]) cover += high * (std::min(u1, float(gx) + 1) - std::max(u0, float(gx)));
                    }
                    cover = std::clamp(cover / ((u1 - u0) * (v1 - v0)), 0.0f, 1.0f);
                    if (cover > 0) {
                        Rgb& p = pixels[size_t(py) * width + pxl];
                        const Rgb under = p;
                        for (size_t ch = 0; ch < 3; ++ch)
                            p[ch] = uint8_t(std::round(float(under[ch]) + (float(colour[ch]) - float(under[ch])) * cover));
                    }
                }
            }
        }
    }
    return Picture{width, height, std::move(pixels)};
}

// How a back buffer's texel is laid out.
enum class Texel { Rgba8, Bgra8, Rgb10a2, Rgba16f /* four half floats; the colours are made linear */ };

size_t bytes_of(Texel t) { return t == Texel::Rgba16f ? 8 : 4; }

// An f32 in [0, 1] as an IEEE half (normal values and zero only).
uint16_t half(float v) {
    if (v <= 0) return 0;
    const uint32_t bits = std::bit_cast<uint32_t>(v);
    const int32_t exp = int32_t((bits >> 23) & 0xFF) - 127 + 15;
    if (exp <= 0) return 0;
    return uint16_t((uint32_t(exp) << 10) | ((bits >> 13) & 0x3FF));
}

// Writes `picture` into `to`, rows `pitch` bytes apart, as `texel`s. The
// colours are display values: stored as they are in the eight- and ten-bit
// formats (which the title's frame fills with display values), made linear
// for the float one. `to` is writable for pitch * height bytes, and `pitch`
// at least width * bytes_of(texel).
void encode(const Picture& picture, Texel texel, uint8_t* to, size_t pitch) {
    const auto linear = [](uint8_t v) {
        const float c = float(v) / 255.0f;
        return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
    };
    // On an HDR10 swap chain the ten-bit codes are PQ (hdr.cpp).
    const bool pq = texel == Texel::Rgb10a2 && vicious_gpu_hdr_active() != 0;
    for (size_t y = 0; y < picture.height; ++y) {
        const Rgb* row = picture.pixels.data() + y * picture.width;
        uint8_t* out = to + y * pitch;
        for (size_t x = 0; x < picture.width; ++x) {
            const auto [r, g, b] = row[x];
            switch (texel) {
                case Texel::Rgba8: {
                    const uint8_t v[4] = {r, g, b, 255};
                    std::memcpy(out + 4 * x, v, 4);
                    break;
                }
                case Texel::Bgra8: {
                    const uint8_t v[4] = {b, g, r, 255};
                    std::memcpy(out + 4 * x, v, 4);
                    break;
                }
                case Texel::Rgb10a2: {
                    const auto ten = [](uint8_t c) { return uint32_t(c) * 1023 / 255; };
                    const uint32_t v = pq ? vicious_gpu_hdr_word(r, g, b) : ten(r) | ten(g) << 10 | ten(b) << 20 | 3u << 30;
                    std::memcpy(out + 4 * x, &v, 4);
                    break;
                }
                case Texel::Rgba16f: {
                    const uint16_t v[4] = {half(linear(r)), half(linear(g)), half(linear(b)), half(1.0f)};
                    std::memcpy(out + 8 * x, v, 8);
                    break;
                }
            }
        }
    }
}

// The panel to draw at `place`: its number, its picture and the look it was
// drawn with (`look_of` gives it, or none if the panel does not fit), unless
// it is the one numbered `drawn`. Drawn outside the place's lock, which show
// takes.
template <typename F>
std::optional<std::tuple<uint64_t, Picture, Look>> picture(Place place, uint64_t drawn, F look_of) {
    uint64_t number = 0;
    Panel panel;
    {
        Slot& slot = SLOTS[size_t(place)];
        std::lock_guard held(slot.lock);
        if (!slot.panel) return std::nullopt;
        if (slot.panel->first == drawn) return std::nullopt;
        number = slot.panel->first;
        panel = slot.panel->second;
    }
    const std::optional<Look> look = look_of(panel);
    if (!look) return std::nullopt;
    return std::tuple{number, raster(panel, *look), *look};
}

// ---- the copy of the drawn panel into the back buffer (D3D12) ----

using Microsoft::WRL::ComPtr;

// A place's drawn panel: an upload buffer laid out as a texture of the back
// buffer's format, for one output, and the number of the panel in it. A
// changed panel is drawn into a new buffer; the one before lives on with the
// lists that copy from it.
struct Drawn {
    std::tuple<uint32_t, uint32_t, int32_t> output;
    std::optional<std::pair<ComPtr<ID3D12Resource>, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> buffer;
    uint64_t number = 0;
    // How far the picture stands in from the output's edges (the corner's
    // panel).
    uint32_t inset = 0;
};

// Between the corner's panel and the output's edges, before scaling.
constexpr uint32_t CORNER_INSET = 16;

// The upload pool of the layer's memory account (cpp\gpu\memory\shared.h).
constexpr size_t POOL_UPLOAD = 9;

// The scale the corner's panel is drawn at: the monitor's scale for text
// (its DPI over 96) times how much the picture is stretched into the
// window, so that the panel is as large on the screen as the system's
// setting asks of text. At 96 DPI it is 3/4: the font's lines are 18
// pixels, a little above the system's own text. In eighths, so that the
// panel's edges fall the same from one drawing to the next.
float corner_scale(uint32_t back_height) {
    constexpr float AT_96_DPI = 0.75f;
    uint32_t dpi = 96, client_height = back_height;
    if (vicious_gpu_hostdev_shown_dpi(&dpi, &client_height) == 0) {
        dpi = 96;
        client_height = back_height;
    }
    const float stretch = client_height > 0 ? float(back_height) / float(client_height) : 1.0f;
    return std::clamp(std::round(float(dpi) / 96.0f * AT_96_DPI * stretch * 8.0f) / 8.0f, 0.5f, 4.0f);
}

std::mutex DRAWN_LOCK[2];
std::optional<Drawn> DRAWN[2];

std::optional<Texel> texel_of(DXGI_FORMAT format) {
    switch (format) {
        case DXGI_FORMAT_R8G8B8A8_UNORM: return Texel::Rgba8;
        case DXGI_FORMAT_B8G8R8A8_UNORM: return Texel::Bgra8;
        case DXGI_FORMAT_R10G10B10A2_UNORM: return Texel::Rgb10a2;
        case DXGI_FORMAT_R16G16B16A16_FLOAT: return Texel::Rgba16f;
        default: return std::nullopt;
    }
}

// record for the panel at `place`: the buffer copied from (a reference of
// its own), or null.
ID3D12Resource* record_one(ID3D12GraphicsCommandList* list, ID3D12Resource* back, DXGI_FORMAT format, Texel texel,
                           uint32_t width, uint32_t height, Place place) {
    std::lock_guard held(DRAWN_LOCK[size_t(place)]);
    std::optional<Drawn>& drawn = DRAWN[size_t(place)];
    const std::tuple<uint32_t, uint32_t, int32_t> output{width, height, int32_t(format)};
    if (drawn && drawn->output != output) drawn.reset();
    if (!drawn) drawn = Drawn{output, std::nullopt, 0, 0};
    Drawn& d = *drawn;
    const auto look_of = [&](const Panel& panel) -> std::optional<Look> {
        const Look look = Look::corner(corner_scale(height));
        const auto [w, h] = size_of(panel, look);
        if (look.px(w + 2 * CORNER_INSET) <= width && look.px(h + 2 * CORNER_INSET) <= height) return look;
        return std::nullopt;
    };
    if (auto made = picture(place, d.number, look_of)) {
        auto& [number, pic, look] = *made;
        const uint64_t align = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
        const uint64_t pitch = (uint64_t(pic.width) * bytes_of(texel) + align - 1) / align * align;
        void* resource = nullptr;
        uint8_t* data = nullptr;
        if (vicious_gpu_upload_buffer(POOL_UPLOAD, pitch * pic.height, &resource, &data) == 0 || !resource)
            return nullptr;
        ComPtr<ID3D12Resource> buffer;
        buffer.Attach(static_cast<ID3D12Resource*>(resource));
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        footprint.Offset = 0;
        footprint.Footprint.Format = format;
        footprint.Footprint.Width = pic.width;
        footprint.Footprint.Height = pic.height;
        footprint.Footprint.Depth = 1;
        footprint.Footprint.RowPitch = uint32_t(pitch);
        // The new buffer, mapped, is `pitch` bytes a row for the picture's
        // rows, and nothing reads it yet.
        encode(pic, texel, data, size_t(pitch));
        d.buffer.emplace(std::move(buffer), footprint);
        d.number = number;
        d.inset = look.px(CORNER_INSET);
    }
    if (!d.buffer) return nullptr;
    const auto& [buffer, footprint] = *d.buffer;
    const D3D12_SUBRESOURCE_FOOTPRINT f = footprint.Footprint;
    const uint32_t inset = d.inset;
    if (f.Width + inset > width || f.Height + inset > height) return nullptr;
    uint32_t x = 0, y = 0;
    switch (place) {
        case Place::Corner: x = inset, y = inset; break;
        case Place::Top: x = (width - f.Width) / 2, y = inset; break;
    }
    D3D12_TEXTURE_COPY_LOCATION from{};
    from.pResource = buffer.Get();
    from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    from.PlacedFootprint = footprint;
    D3D12_TEXTURE_COPY_LOCATION to{};
    to.pResource = back;
    to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    to.SubresourceIndex = 0;
    // An open list; the back buffer is a copy destination and holds the
    // footprint at (x, y); the caller keeps the buffer until the list has run.
    list->CopyTextureRegion(&to, x, y, 0, &from, nullptr);
    buffer->AddRef();
    return buffer.Get();
}

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics builds: the pick's reticle (cpp\gpu\diag\pick.cpp), a cross
// at the centre of the output with a gap in the middle, magenta with a black
// edge, its size from the output's height. The pixel in the middle of the
// gap is the one the pick reads for the screen's passes. Two solid squares
// per back-buffer format, kept for the run, are copied in parts.
constexpr uint32_t RETICLE_SQUARE = 128;

struct Solid {
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    ComPtr<ID3D12Resource> buffer;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
};

std::mutex SOLIDS_LOCK;
std::vector<Solid> SOLIDS;

// A square of `rgb` in `format`, made at its first use.
const Solid* solid(DXGI_FORMAT format, Texel texel, Rgb rgb) {
    std::lock_guard held(SOLIDS_LOCK);
    // Room for a few formats, so a square's place never moves.
    if (SOLIDS.capacity() < 16) SOLIDS.reserve(16);
    const size_t at = rgb == Rgb{0, 0, 0} ? 0 : 1;
    for (size_t i = at; i < SOLIDS.size(); i += 2)
        if (SOLIDS[i].format == format) return &SOLIDS[i];
    if (SOLIDS.size() + 2 > SOLIDS.capacity()) return nullptr;
    const uint64_t align = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
    const uint64_t pitch = (uint64_t(RETICLE_SQUARE) * bytes_of(texel) + align - 1) / align * align;
    // Both squares of a format are made together (black at even places).
    Solid made[2];
    for (size_t k = 0; k < 2; ++k) {
        void* resource = nullptr;
        uint8_t* data = nullptr;
        if (vicious_gpu_upload_buffer(POOL_UPLOAD, pitch * RETICLE_SQUARE, &resource, &data) == 0 || !resource)
            return nullptr;
        made[k].buffer.Attach(static_cast<ID3D12Resource*>(resource));
        made[k].format = format;
        made[k].footprint.Footprint.Format = format;
        made[k].footprint.Footprint.Width = RETICLE_SQUARE;
        made[k].footprint.Footprint.Height = RETICLE_SQUARE;
        made[k].footprint.Footprint.Depth = 1;
        made[k].footprint.Footprint.RowPitch = uint32_t(pitch);
        Picture square;
        square.width = RETICLE_SQUARE;
        square.height = RETICLE_SQUARE;
        square.pixels.assign(size_t(RETICLE_SQUARE) * RETICLE_SQUARE, k == 0 ? Rgb{0, 0, 0} : Rgb{255, 0, 255});
        // The new buffer, mapped, `pitch` bytes a row; nothing reads it yet.
        encode(square, texel, data, size_t(pitch));
    }
    const size_t first = SOLIDS.size();
    SOLIDS.push_back(std::move(made[0]));
    SOLIDS.push_back(std::move(made[1]));
    return &SOLIDS[first + at];
}

// The reticle into `back` (a copy destination, `width` x `height`).
void reticle(ID3D12GraphicsCommandList* list, ID3D12Resource* back, DXGI_FORMAT format, Texel texel, uint32_t width,
             uint32_t height) {
    const Solid* edge = solid(format, texel, Rgb{0, 0, 0});
    const Solid* fill = solid(format, texel, Rgb{255, 0, 255});
    if (!edge || !fill) return;
    const int32_t cx = int32_t(width / 2), cy = int32_t(height / 2);
    const int32_t arm = std::clamp(int32_t(height / 60), 8, int32_t(RETICLE_SQUARE) - 8);
    const int32_t thick = std::clamp(int32_t(height / 540), 2, 8);
    const int32_t gap = std::clamp(int32_t(height / 270), 3, 24);
    const int32_t rim = std::max(1, thick / 2);
    struct Box {
        int32_t left, top, right, bottom;
    };
    const int32_t t0 = -(thick / 2), t1 = t0 + thick;
    // The four arms around the centre pixel (cx, cy).
    const Box arms[4] = {
        {cx - gap - arm, cy + t0, cx - gap, cy + t1},
        {cx + gap + 1, cy + t0, cx + gap + 1 + arm, cy + t1},
        {cx + t0, cy - gap - arm, cx + t1, cy - gap},
        {cx + t0, cy + gap + 1, cx + t1, cy + gap + 1 + arm},
    };
    const auto copy = [&](const Solid& from_square, Box b) {
        b.left = std::max(b.left, 0);
        b.top = std::max(b.top, 0);
        b.right = std::min(b.right, int32_t(width));
        b.bottom = std::min(b.bottom, int32_t(height));
        if (b.right <= b.left || b.bottom <= b.top) return;
        if (b.right - b.left > int32_t(RETICLE_SQUARE) || b.bottom - b.top > int32_t(RETICLE_SQUARE)) return;
        D3D12_TEXTURE_COPY_LOCATION from{};
        from.pResource = from_square.buffer.Get();
        from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint = from_square.footprint;
        D3D12_TEXTURE_COPY_LOCATION to{};
        to.pResource = back;
        to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.SubresourceIndex = 0;
        const D3D12_BOX part{0, 0, 0, UINT(b.right - b.left), UINT(b.bottom - b.top), 1};
        // An open list; the back buffer is a copy destination; the squares
        // are kept for the run.
        list->CopyTextureRegion(&to, UINT(b.left), UINT(b.top), 0, &from, &part);
    };
    for (const Box& b : arms) copy(*edge, Box{b.left - rim, b.top - rim, b.right + rim, b.bottom + rim});
    for (const Box& b : arms) copy(*fill, b);
}
#endif

}  // namespace

void show_in_corner(Panel panel) { put(Place::Corner, std::move(panel)); }
void hide_corner() { take_away(Place::Corner); }
void show_at_top(Panel panel) { put(Place::Top, std::move(panel)); }
void hide_top() { take_away(Place::Top); }
bool shown() { return SHOWN.load(std::memory_order_acquire); }

}  // namespace vicious::gpu::present

using namespace vicious::gpu::present;

extern "C" {

int32_t vicious_gpu_overlay_shown(void) {
#ifdef VICIOUS_DIAGNOSTICS
    // The pick's reticle shows in every frame.
    if (vicious_gpu_pick_on() != 0) return 1;
#endif
    return shown() ? 1 : 0;
}

int32_t vicious_gpu_overlay_record(void* list, void* back, int32_t format, uint32_t width, uint32_t height,
                                   void (*each)(void* ctx, void* buffer), void* ctx) {
    if (!list || !back || !each) return 0;
    // A host to make the buffers on.
    if (!vicious_gpu_host_device()) return 0;
    const std::optional<Texel> texel = texel_of(DXGI_FORMAT(format));
    if (!texel) return 0;
    bool any = false;
    for (const Place place : PLACES) {
        if (!SLOTS[size_t(place)].shown.load(std::memory_order_acquire)) continue;
        if (ID3D12Resource* buffer = record_one(static_cast<ID3D12GraphicsCommandList*>(list),
                                                static_cast<ID3D12Resource*>(back), DXGI_FORMAT(format), *texel, width,
                                                height, place)) {
            // The caller's sink takes the reference.
            each(ctx, buffer);
            any = true;
        }
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (vicious_gpu_pick_on() != 0)
        reticle(static_cast<ID3D12GraphicsCommandList*>(list), static_cast<ID3D12Resource*>(back), DXGI_FORMAT(format),
                *texel, width, height);
#endif
    return any ? 1 : 0;
}

}  // extern "C"
