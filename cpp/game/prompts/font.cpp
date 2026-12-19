// Glyph outlines from the host's fonts, for the key caps' lettering: read
// through GDI, nothing drawn.
#include <windows.h>

#include <cstring>

#include "game/prompts/prompts.h"

namespace vicious::game::prompts {
namespace {

// Outlines are taken at this size, and none larger than this is read.
constexpr int kEmPixels = 1024;
constexpr DWORD kLargestOutline = 1u << 20;
// The glyph index GDI gives a character the font lacks.
constexpr WORD kMissingGlyph = 0xFFFF;

uint16_t word_at(std::span<const uint8_t> b, size_t at) { return uint16_t(b[at] | b[at + 1] << 8); }
uint32_t long_at(std::span<const uint8_t> b, size_t at) {
    uint32_t v;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}

}  // namespace

// One host face selected into a memory device context.
struct Fonts::Face {
    HDC dc = nullptr;
    HFONT font = nullptr;

    static Face* open(const wchar_t* name) {
        HDC dc = CreateCompatibleDC(nullptr);
        if (!dc) return nullptr;
        HFONT font = CreateFontW(-kEmPixels, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, name);
        if (!font) {
            DeleteDC(dc);
            return nullptr;
        }
        SelectObject(dc, font);
        return new Face{dc, font};
    }
    ~Face() {
        DeleteDC(dc);
        DeleteObject(font);
    }

    // The character's outline; none when the face has no glyph for it.
    std::optional<Glyph> glyph(char32_t character) const {
        // One UTF-16 unit only.
        if (character > 0xFFFF || (character >= 0xD800 && character <= 0xDFFF)) return std::nullopt;
        const WCHAR unit = WCHAR(character);
        const FIXED one{0, 1}, zero{0, 0};
        const MAT2 identity{one, zero, zero, one};
        const UINT format = GGO_NATIVE | GGO_UNHINTED;
        WORD index = kMissingGlyph;
        GLYPHMETRICS metrics{};
        GetGlyphIndicesW(dc, &unit, 1, &index, GGI_MARK_NONEXISTING_GLYPHS);
        if (index == kMissingGlyph) return std::nullopt;
        const DWORD size = GetGlyphOutlineW(dc, unit, format, &metrics, 0, nullptr, &identity);
        if (size == GDI_ERROR || size > kLargestOutline) return std::nullopt;
        std::vector<uint8_t> bytes(size);
        const DWORD written = GetGlyphOutlineW(dc, unit, format, &metrics, size, bytes.data(), &identity);
        if (written != size) return std::nullopt;
        auto contours = outline_contours(bytes);
        if (!contours) return std::nullopt;
        return Glyph{std::move(*contours), double(metrics.gmCellIncX) / double(kEmPixels)};
    }
};

Fonts::Fonts() : letters_(Face::open(L"Segoe UI")), signs_(Face::open(L"Segoe UI Symbol")) {}

Fonts::~Fonts() {
    delete letters_;
    delete signs_;
}

// From the first face that has the character: Segoe UI in bold for letters
// and arrows, Segoe UI Symbol for Enter's and Backspace's signs.
std::optional<Glyph> Fonts::glyph(char32_t character) const {
    if (letters_)
        if (auto g = letters_->glyph(character)) return g;
    if (signs_) return signs_->glyph(character);
    return std::nullopt;
}

// A native outline: polygon records (a size, a type, a start point) of curve
// records (a kind, a count, that many points), each point two 16.16 fixed
// pixel values.
std::optional<std::vector<Contour<Em>>> outline_contours(std::span<const uint8_t> bytes) {
    const size_t n = bytes.size();
    auto fits = [&](size_t at, size_t len) { return at <= n && n - at >= len; };
    auto point = [&](size_t at, Em& out) {
        if (!fits(at, 8)) return false;
        out = {double(int32_t(long_at(bytes, at))) / 65536.0 / double(kEmPixels),
               double(int32_t(long_at(bytes, at + 4))) / 65536.0 / double(kEmPixels)};
        return true;
    };
    std::vector<Contour<Em>> found;
    size_t at = 0;
    while (at < n) {
        if (!fits(at, 4)) return std::nullopt;
        const size_t size = long_at(bytes, at);
        if (size < 16 || size > n - at) return std::nullopt;
        const size_t end = at + size;
        Contour<Em> c;
        if (!point(at + 8, c.start)) return std::nullopt;
        Em from = c.start;
        size_t record = at + 16;
        while (record < end) {
            if (!fits(record, 4)) return std::nullopt;
            const uint32_t kind = word_at(bytes, record);
            const size_t count = word_at(bytes, record + 2);
            const size_t next = record + 4 + count * 8;
            if (next > end) return std::nullopt;
            std::vector<Em> points(count);
            for (size_t i = 0; i < count; ++i)
                if (!point(record + 4 + i * 8, points[i])) return std::nullopt;
            if (kind == TT_PRIM_LINE) {
                for (const Em& to : points) c.edges.push_back(Edge<Em>::line(to));
            } else if (kind == TT_PRIM_QSPLINE) {
                // Each point is a control; a curve ends midway to the next
                // control, and the last point is the last end.
                for (size_t i = 0; i + 1 < count; ++i) {
                    const Em control = points[i], after = points[i + 1];
                    const Em to = i + 2 == count ? after
                                                 : Em{(control[0] + after[0]) / 2.0, (control[1] + after[1]) / 2.0};
                    c.edges.push_back(Edge<Em>::bend(control, to));
                }
            } else {
                return std::nullopt;
            }
            if (!c.edges.empty()) from = c.edges.back().to;
            record = next;
        }
        if (from != c.start) c.edges.push_back(Edge<Em>::line(c.start));
        found.push_back(std::move(c));
        at = end;
    }
    return found;
}

}  // namespace vicious::game::prompts
