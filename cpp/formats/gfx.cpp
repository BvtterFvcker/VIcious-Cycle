// Scaleform GFx movies: the `GFX` container around a SWF tag stream.
//
// Reads an uncompressed movie's shapes, sprites, placements and class names,
// writes solid vector shapes, and builds a copy of a movie with some of its
// shapes replaced. It does not read compressed (`CFX`) movies, and it does
// not interpret scripts, fonts, bitmaps or placement matrices.
#include "bridge/formats.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <optional>
#include <vector>

namespace {

// Tag codes of the SWF tag stream.
constexpr uint16_t kEnd = 0;
constexpr uint16_t kShowFrame = 1;
constexpr uint16_t kPlaceObject = 4;
constexpr uint16_t kRemoveObject = 5;
constexpr uint16_t kDefineButton = 7;
constexpr uint16_t kDefineButton2 = 34;
constexpr uint16_t kPlaceObject2 = 26;
constexpr uint16_t kRemoveObject2 = 28;
constexpr uint16_t kDefineShape3 = 32;
constexpr uint16_t kDefineSprite = 39;
constexpr uint16_t kPlaceObject3 = 70;
constexpr uint16_t kSymbolClass = 76;

// A tag header's length field when the real length follows as a u32.
constexpr uint16_t kLongTag = 0x3F;
// PlaceObject2 flags: the placement changes the character at its depth, it
// names a character, and the character is a mask over deeper ones.
constexpr uint8_t kPlaceMoves = 1;
constexpr uint8_t kPlaceNamesCharacter = 2;
constexpr uint8_t kPlaceClips = 0x40;
// Style change flags of a shape record.
constexpr uint32_t kMoveTo = 0b00001;
constexpr uint32_t kFillStyle0 = 0b00010;
// The widest signed field a shape's bounds or a move can have, and the
// widest signed delta of an edge (a 4-bit count plus 2), in bits.
constexpr uint32_t kWidestFieldBits = 31;
constexpr uint32_t kWidestEdgeBits = 17;

struct Span {
    const uint8_t* p;
    size_t n;
};

std::optional<uint16_t> u16_at(Span s, size_t at) {
    if (at > s.n || s.n - at < 2) return std::nullopt;
    return uint16_t(s.p[at] | s.p[at + 1] << 8);
}

std::optional<uint32_t> u32_at(Span s, size_t at) {
    if (at > s.n || s.n - at < 4) return std::nullopt;
    return uint32_t(s.p[at]) | uint32_t(s.p[at + 1]) << 8 | uint32_t(s.p[at + 2]) << 16 | uint32_t(s.p[at + 3]) << 24;
}

// One tag: its code, where its header starts, and its body.
struct Tag {
    uint16_t code;
    size_t start, body, end;
};

// The tags in [from, to) of `s`, up to and including the first end tag; false
// when a tag runs past the range.
bool tags(Span s, size_t from, size_t to, std::vector<Tag>& found) {
    found.clear();
    size_t at = from;
    while (at < to) {
        const auto head = u16_at(s, at);
        if (!head) return false;
        const uint16_t code = uint16_t(*head >> 6);
        size_t body, len;
        if ((*head & kLongTag) == kLongTag) {
            if (at > SIZE_MAX - 6) return false;
            const auto l = u32_at(s, at + 2);
            if (!l) return false;
            body = at + 6;
            len = *l;
        } else {
            body = at + 2;
            len = *head & kLongTag;
        }
        if (body > SIZE_MAX - len || body + len > to) return false;
        const size_t end = body + len;
        found.push_back({code, at, body, end});
        if (code == kEnd) break;
        at = end;
    }
    return true;
}

// The placements among `list` of `s`, frame by frame; false when a placement's
// body is too short for its fields.
bool placements(Span s, const std::vector<Tag>& list, std::vector<vicious_gfx_placement_t>& found) {
    uint16_t frame = 0;
    for (const Tag& tag : list) {
        const Span body{s.p + tag.body, tag.end - tag.body};
        std::optional<uint16_t> depth, character;
        uint16_t kind;
        switch (tag.code) {
            case kShowFrame:
                if (frame != UINT16_MAX) ++frame;
                continue;
            // A character, then a depth.
            case kPlaceObject:
                depth = u16_at(body, 2);
                character = u16_at(body, 0);
                if (!depth || !character) return false;
                kind = VICIOUS_GFX_PLACE;
                break;
            // Flags, a depth, then the character when the flags name one.
            case kPlaceObject2: {
                if (body.n == 0) return false;
                const uint8_t flags = body.p[0];
                const bool moves = (flags & kPlaceMoves) != 0, names = (flags & kPlaceNamesCharacter) != 0;
                if (names) {
                    character = u16_at(body, 3);
                    if (!character) return false;
                    kind = uint16_t(moves ? VICIOUS_GFX_REPLACE : (flags & kPlaceClips) ? VICIOUS_GFX_MASK : VICIOUS_GFX_PLACE);
                } else {
                    kind = VICIOUS_GFX_MODIFY;
                }
                depth = u16_at(body, 1);
                if (!depth) return false;
                break;
            }
            // Two bytes of flags, then a depth.
            case kPlaceObject3:
                depth = u16_at(body, 2);
                if (!depth) return false;
                kind = VICIOUS_GFX_UNREAD;
                break;
            // A character, then a depth; or the depth alone.
            case kRemoveObject:
                depth = u16_at(body, 2);
                if (!depth) return false;
                kind = VICIOUS_GFX_REMOVE;
                break;
            case kRemoveObject2:
                depth = u16_at(body, 0);
                if (!depth) return false;
                kind = VICIOUS_GFX_REMOVE;
                break;
            default:
                continue;
        }
        found.push_back({frame, *depth, character.value_or(0), kind});
    }
    return true;
}

bool names_movie(const uint8_t* header, size_t len) {
    if (header[0] != 'G' || header[1] != 'F' || header[2] != 'X') return false;
    const uint32_t length = uint32_t(header[4]) | uint32_t(header[5]) << 8 | uint32_t(header[6]) << 16 |
                            uint32_t(header[7]) << 24;
    return size_t(length) == len;
}

bool give(const std::vector<uint8_t>& bytes, vicious_formats_blob_t* out) {
    out->data = nullptr;
    out->len = bytes.size();
    if (bytes.empty()) return true;
    out->data = static_cast<uint8_t*>(std::malloc(bytes.size()));
    if (!out->data) {
        out->len = 0;
        return false;
    }
    std::memcpy(out->data, bytes.data(), bytes.size());
    return true;
}

template <typename T>
void put(std::vector<uint8_t>& out, T v) {
    const size_t at = out.size();
    out.resize(at + sizeof v);
    std::memcpy(out.data() + at, &v, sizeof v);
}

// A shape's look from the bytes after its id: the bounds (a 5-bit field
// width, then x min, x max, y min, y max), then the fill styles (a count, 0xFF
// and a u16 for a long one; a solid one is a type 0 and RGBA).
bool look(Span bytes, vicious_gfx_look_t& out) {
    if (bytes.n == 0) return false;
    const uint32_t width = bytes.p[0] >> 3;
    int32_t f[4];
    for (uint32_t index = 0; index < 4; ++index) {
        const uint32_t start = 5 + index * width;
        uint32_t value = 0;
        for (uint32_t bit = start; bit < start + width; ++bit) {
            if (bit / 8 >= bytes.n) return false;
            value = (value << 1) | ((bytes.p[bit / 8] >> (7 - bit % 8)) & 1);
        }
        // Sign-extended from the field's top bit; a field of no bits is 0.
        const uint32_t unused = 32 - std::max(width, 1u);
        f[index] = int32_t(value << unused) >> unused;
    }
    size_t at = (5 + 4 * width + 7) / 8;
    if (at >= bytes.n) return false;
    uint16_t count;
    if (bytes.p[at] == 0xFF) {
        at += 2;
        const auto c = u16_at(bytes, at - 1);
        if (!c) return false;
        count = *c;
    } else {
        count = bytes.p[at];
    }
    out = {};
    out.low_x = f[0];
    out.high_x = f[1];
    out.low_y = f[2];
    out.high_y = f[3];
    if (count >= 1 && at + 1 < bytes.n && bytes.p[at + 1] == 0) {
        if (at + 2 > bytes.n || bytes.n - (at + 2) < 4) return false;
        std::memcpy(out.rgba, bytes.p + at + 2, 4);
        out.has_rgba = 1;
    }
    return true;
}

// Bits written most significant first.
struct Bits {
    std::vector<uint8_t> bytes;
    uint32_t free = 0;  // bits still free in the last byte

    void put(uint32_t value, uint32_t count) {
        for (uint32_t bit = count; bit-- > 0;) {
            if (free == 0) {
                bytes.push_back(0);
                free = 8;
            }
            --free;
            bytes.back() |= uint8_t(((value >> bit) & 1) << free);
        }
    }
    void sign(int32_t value, uint32_t count) { put(uint32_t(value), count); }
};

// The bits a signed field needs to hold every value.
uint32_t field_bits(const int32_t* values, size_t n) {
    uint32_t most = 0;
    for (size_t i = 0; i < n; ++i) {
        const uint32_t v = uint32_t(values[i] ^ (values[i] >> 31));
        uint32_t zeros = 32;
        for (uint32_t k = 32; k-- > 0;) {
            if (v >> k & 1) {
                zeros = 31 - k;
                break;
            }
        }
        most = std::max(most, 33 - zeros);
    }
    return n ? most : 1;
}

bool sub(int32_t a, int32_t b, int32_t& out) {
    const int64_t d = int64_t(a) - int64_t(b);
    if (d < INT32_MIN || d > INT32_MAX) return false;
    out = int32_t(d);
    return true;
}

}  // namespace

struct vicious_gfx_movie {
    Span bytes;
    size_t first;  // where the first tag starts, after the header
    std::vector<Tag> tags;
    std::map<uint16_t, size_t> shape_counts;  // DefineShape3 tags per shape id

    Span body(const Tag& t) const { return {bytes.p + t.body, t.end - t.body}; }
};

extern "C" void vicious_formats_free(vicious_formats_blob_t blob) { std::free(blob.data); }

extern "C" int vicious_gfx_names_movie(const uint8_t header[VICIOUS_GFX_HEADER_BYTES], size_t len) {
    return names_movie(header, len);
}

extern "C" vicious_gfx_movie_t* vicious_gfx_movie_parse(const uint8_t* bytes, size_t len) {
    if (len < VICIOUS_GFX_HEADER_BYTES || !names_movie(bytes, len) || len < 9) return nullptr;
    // The frame rectangle: a 5-bit field width, then four fields; the frame
    // rate and the frame count follow it.
    const size_t field_bits = bytes[8] >> 3;
    const size_t first = 8 + (5 + 4 * field_bits + 7) / 8 + 4;
    auto* m = new (std::nothrow) vicious_gfx_movie;
    if (!m) return nullptr;
    m->bytes = {bytes, len};
    m->first = first;
    if (!tags(m->bytes, first, len, m->tags)) {
        delete m;
        return nullptr;
    }
    for (const Tag& t : m->tags) {
        if (t.code != kDefineShape3) continue;
        if (const auto id = u16_at(m->body(t), 0)) ++m->shape_counts[*id];
    }
    return m;
}

extern "C" void vicious_gfx_movie_free(vicious_gfx_movie_t* m) { delete m; }

extern "C" size_t vicious_gfx_shape_counts(const vicious_gfx_movie_t* m, uint16_t* ids, size_t* counts, size_t room) {
    size_t i = 0;
    for (const auto& [id, n] : m->shape_counts) {
        if (i < room) {
            ids[i] = id;
            counts[i] = n;
        }
        ++i;
    }
    return m->shape_counts.size();
}

extern "C" int vicious_gfx_shape_look(const vicious_gfx_movie_t* m, uint16_t id, vicious_gfx_look_t* out) {
    const auto c = m->shape_counts.find(id);
    if (c == m->shape_counts.end() || c->second != 1) return 0;
    for (const Tag& t : m->tags) {
        if (t.code != kDefineShape3) continue;
        const Span b = m->body(t);
        if (u16_at(b, 0) == id) return look({b.p + 2, b.n - 2}, *out);
    }
    return 0;
}

extern "C" int vicious_gfx_defines_buttons(const vicious_gfx_movie_t* m) {
    return std::any_of(m->tags.begin(), m->tags.end(),
                       [](const Tag& t) { return t.code == kDefineButton || t.code == kDefineButton2; });
}

extern "C" int vicious_gfx_timeline(const vicious_gfx_movie_t* m, vicious_formats_blob_t* out) {
    *out = {};
    std::vector<vicious_gfx_placement_t> found;
    if (!placements(m->bytes, m->tags, found)) return 0;
    std::vector<uint8_t> bytes(found.size() * sizeof(vicious_gfx_placement_t));
    if (!found.empty()) std::memcpy(bytes.data(), found.data(), bytes.size());
    return give(bytes, out);
}

extern "C" int vicious_gfx_sprites(const vicious_gfx_movie_t* m, vicious_formats_blob_t* out) {
    *out = {};
    std::vector<uint8_t> bytes;
    std::vector<Tag> own;
    std::vector<vicious_gfx_placement_t> found;
    for (const Tag& t : m->tags) {
        if (t.code != kDefineSprite) continue;
        const Span body = m->body(t);
        // An id, a frame count, then tags of their own.
        if (!tags(body, 4, body.n, own)) return 0;
        const auto id = u16_at(body, 0);
        if (!id) return 0;
        found.clear();
        if (!placements(body, own, found)) return 0;
        put(bytes, *id);
        put(bytes, uint32_t(found.size()));
        for (const auto& p : found) put(bytes, p);
    }
    return give(bytes, out);
}

extern "C" int vicious_gfx_classes(const vicious_gfx_movie_t* m, vicious_formats_blob_t* out) {
    *out = {};
    std::vector<uint8_t> bytes;
    for (const Tag& t : m->tags) {
        if (t.code != kSymbolClass) continue;
        const Span body = m->body(t);
        // A count, then a character id and a NUL-ended name each.
        if (body.n < 2) return 0;
        Span rest{body.p + 2, body.n - 2};
        const uint16_t count = *u16_at(body, 0);
        for (uint16_t k = 0; k < count; ++k) {
            const auto id = u16_at(rest, 0);
            if (!id || rest.n < 2) return 0;
            const Span named{rest.p + 2, rest.n - 2};
            const uint8_t* end = static_cast<const uint8_t*>(std::memchr(named.p, 0, named.n));
            if (!end) return 0;
            put(bytes, *id);
            put(bytes, uint64_t(named.p - m->bytes.p));
            put(bytes, uint64_t(end - named.p));
            rest = {end + 1, named.n - size_t(end - named.p) - 1};
        }
    }
    return give(bytes, out);
}

extern "C" int vicious_gfx_replace_shapes(const vicious_gfx_movie_t* m, const vicious_gfx_body_t* bodies, size_t count,
                                          vicious_formats_blob_t* out) {
    *out = {};
    std::map<uint16_t, const vicious_gfx_body_t*> by_id;
    for (size_t i = 0; i < count; ++i) {
        const auto c = m->shape_counts.find(bodies[i].id);
        if (c == m->shape_counts.end() || c->second != 1 || !by_id.emplace(bodies[i].id, &bodies[i]).second) return 0;
    }
    if (m->first > m->bytes.n) return 0;
    std::vector<uint8_t> o(m->bytes.p, m->bytes.p + m->first);
    o.reserve(m->bytes.n);
    for (const Tag& t : m->tags) {
        const vicious_gfx_body_t* body = nullptr;
        if (t.code == kDefineShape3) {
            if (const auto id = u16_at(m->body(t), 0)) {
                const auto f = by_id.find(*id);
                if (f != by_id.end()) body = f->second;
            }
        }
        if (body) {
            if (body->len > UINT32_MAX) return 0;
            put(o, uint16_t((kDefineShape3 << 6) | kLongTag));
            put(o, uint32_t(body->len));
            o.insert(o.end(), body->bytes, body->bytes + body->len);
        } else {
            o.insert(o.end(), m->bytes.p + t.start, m->bytes.p + t.end);
        }
    }
    if (o.size() > UINT32_MAX || o.size() < 8) return 0;
    const uint32_t len = uint32_t(o.size());
    std::memcpy(o.data() + 4, &len, 4);
    return give(o, out);
}

extern "C" int vicious_gfx_shape(uint16_t id, const uint8_t rgba[4], const vicious_gfx_contour_t* contours, size_t count,
                                 vicious_formats_blob_t* out) {
    *out = {};
    // Every contour must end where it starts.
    for (size_t c = 0; c < count; ++c) {
        const vicious_gfx_contour_t& k = contours[c];
        if (k.count == 0) return 0;
        const vicious_gfx_edge_t& last = k.edges[k.count - 1];
        if (last.x != k.x || last.y != k.y) return 0;
    }
    // Bounds over every start, control and end (a line's control is its end).
    bool any = false;
    int32_t bounds[4] = {0, 0, 0, 0};  // x min, x max, y min, y max
    auto see = [&](int32_t x, int32_t y) {
        if (!any) {
            bounds[0] = bounds[1] = x;
            bounds[2] = bounds[3] = y;
            any = true;
            return;
        }
        bounds[0] = std::min(bounds[0], x);
        bounds[1] = std::max(bounds[1], x);
        bounds[2] = std::min(bounds[2], y);
        bounds[3] = std::max(bounds[3], y);
    };
    for (size_t c = 0; c < count; ++c) {
        see(contours[c].x, contours[c].y);
        for (size_t e = 0; e < contours[c].count; ++e) {
            const vicious_gfx_edge_t& edge = contours[c].edges[e];
            if (edge.curve) {
                see(edge.cx, edge.cy);
            } else {
                see(edge.x, edge.y);
            }
            see(edge.x, edge.y);
        }
    }
    Bits bits;
    bits.bytes = {uint8_t(id), uint8_t(id >> 8)};
    const uint32_t width = field_bits(bounds, 4);
    if (width > kWidestFieldBits) return 0;
    bits.put(width, 5);
    for (int32_t v : bounds) bits.sign(v, width);
    // Byte-aligned from here: one solid fill style, no line styles, then one
    // fill-index bit and no line-index bits.
    bits.free = 0;
    bits.bytes.insert(bits.bytes.end(), {1, 0});
    bits.bytes.insert(bits.bytes.end(), rgba, rgba + 4);
    bits.bytes.insert(bits.bytes.end(), {0, 0x10});
    for (size_t c = 0; c < count; ++c) {
        const vicious_gfx_contour_t& k = contours[c];
        const bool first = c == 0;
        bits.put(0, 1);
        bits.put(first ? (kFillStyle0 | kMoveTo) : kMoveTo, 5);
        const int32_t start[2] = {k.x, k.y};
        const uint32_t n = field_bits(start, 2);
        bits.put(n, 5);
        bits.sign(k.x, n);
        bits.sign(k.y, n);
        if (first) bits.put(1, 1);
        int32_t at_x = k.x, at_y = k.y;
        for (size_t e = 0; e < k.count; ++e) {
            const vicious_gfx_edge_t& edge = k.edges[e];
            int32_t d[4];
            size_t nd;
            const bool straight = !edge.curve;
            if (straight) {
                if (!sub(edge.x, at_x, d[0]) || !sub(edge.y, at_y, d[1])) return 0;
                if (d[0] == 0 && d[1] == 0) continue;
                nd = 2;
            } else {
                if (!sub(edge.cx, at_x, d[0]) || !sub(edge.cy, at_y, d[1]) || !sub(edge.x, edge.cx, d[2]) ||
                    !sub(edge.y, edge.cy, d[3]))
                    return 0;
                nd = 4;
            }
            const uint32_t w = std::max(field_bits(d, nd), 2u);
            if (w > kWidestEdgeBits) return 0;
            // An edge record: straight or curved, the deltas' width less two,
            // and for a straight edge its general form (both deltas).
            bits.put(straight ? 0b11 : 0b10, 2);
            bits.put(w - 2, 4);
            if (straight) bits.put(1, 1);
            for (size_t i = 0; i < nd; ++i) bits.sign(d[i], w);
            at_x = edge.x;
            at_y = edge.y;
        }
    }
    // The end record: a non-edge record with no flags.
    bits.put(0, 6);
    return give(bits.bytes, out);
}
