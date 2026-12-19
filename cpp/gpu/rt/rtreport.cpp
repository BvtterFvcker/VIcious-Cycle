// Host ray tracing: the report (diagnostics builds): what the hooks built,
// refused and bound, the counts of the sites with a candidate body, and what
// the committed hits' samples name (rt.h, retranslated).
#include "gpu/rt/rt.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <algorithm>
#include <bit>
#include <charconv>
#include <cstring>
#include <variant>
#include <cmath>
#include <deque>
#include <unordered_map>

#include "gpu/mirror/shared.h"
#include "gpu/rt/bvh.h"

#endif

namespace vicious::gpu::rt {

#ifdef VICIOUS_DIAGNOSTICS

namespace {

namespace sites = shader::emit::sites;

// A float as the report writes it: the shortest digits that read back as the
// same value, never with an exponent.
template <typename F>
std::string shown(F v) {
    if (std::isnan(v)) return "NaN";
    if (std::isinf(v)) return v < 0 ? "-inf" : "inf";
    char buf[512];
    const auto r = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::fixed);
    return std::string(buf, r.ptr);
}

std::string list3(const std::array<uint32_t, 3>& i) { return std::format("[{}, {}, {}]", i[0], i[1], i[2]); }

// ---- what the report says of the structures the committed hits' samples
// name ----

// A bottom level's geometry as the host built it.
struct Geometry {
    uint32_t vertex_format = 0;
    uint64_t stride = 0;
    uint32_t vertices = 0;
    // The host's (a packed buffer: R16 after the decode).
    uint32_t index_format = 0;
    uint32_t indices = 0;
    bool transform = false;
    // From the title's packed format 53, decoded.
    bool packed = false;
    // From the title's quantised vertex format 16, decoded.
    bool quantised = false;
    bool opaque = false;
    Source source;
};

// How a bottom level's host structure was last made, and its geometries.
struct Made {
    std::string how;
    std::vector<Geometry> geometries;
};

using Builds = std::deque<std::shared_ptr<const std::vector<std::array<uint32_t, 16>>>>;

struct PairHash {
    size_t operator()(const std::pair<size_t, uint32_t>& p) const { return p.first * 31 + p.second; }
};

// (taken after the map's lock where both are held; never destroyed)
host::Locked<std::unordered_map<uint64_t, Made>>& MADE = *new host::Locked<std::unordered_map<uint64_t, Made>>();
// Title addresses whose structure ended with its memory (`released`) and where
// none was made since (`put`): an instance that names one (`count_instances`)
// is the title naming a prebuilt structure after its resource's memory was
// taken back.
host::Locked<std::unordered_map<uint64_t, bool>>& ENDED = *new host::Locked<std::unordered_map<uint64_t, bool>>();
// Top levels by title address: the instance descriptions as each of their last
// KEPT_BUILDS builds read them, the last first. A top level is built every
// frame from another instance list, so a sample's instance is looked for by its
// ID among these. The samples are the first lanes after the report before
// cleared them, so their build is a whole report interval back: about 65
// frames in one run (a report every 5 s at 13 frames a second), one build of a
// top level a frame.
host::Locked<std::unordered_map<uint64_t, Builds>>& TOPS = *new host::Locked<std::unordered_map<uint64_t, Builds>>();
constexpr size_t KEPT_BUILDS = 192;
// The top level last bound to each (program, structure view).
host::Locked<std::unordered_map<std::pair<size_t, uint32_t>, uint64_t, PairHash>>& BOUND_TOPS =
    *new host::Locked<std::unordered_map<std::pair<size_t, uint32_t>, uint64_t, PairHash>>();

// Opaque bits of rehydrated leaves, by `leaf_flags`: structures read, their
// leaves, leaves whose opaque bit is set, leaves opaque whose geometry is not,
// leaves not opaque whose geometry is, leaves naming a geometry past the
// call's, structures not readable, structures whose leaf arrays lie in a
// buffer the card owns.
constexpr size_t L_STRUCTURES = 0;
constexpr size_t L_LEAVES = 1;
constexpr size_t L_OPAQUE = 2;
constexpr size_t L_LEAF_ONLY = 3;
constexpr size_t L_GEOMETRY_ONLY = 4;
constexpr size_t L_NO_GEOMETRY = 5;
constexpr size_t L_UNREADABLE = 6;
constexpr size_t L_TAKEN = 7;
// L_STRUCTURES.. since the last report (the report takes them) and since the
// start.
std::atomic<uint64_t> LEAVES[2][8] = {};
// One line for each of the first MISMATCHED_KEPT structures with a leaf whose
// opaque bit differs from its geometry's flag, and how many of them the report
// has said.
host::Locked<std::pair<std::vector<std::string>, size_t>>& MISMATCHED =
    *new host::Locked<std::pair<std::vector<std::string>, size_t>>();
constexpr size_t MISMATCHED_KEPT = 8;
// A leaf count above this is taken as a header misread.
constexpr uint32_t MOST_LEAVES = 1u << 22;

// Reads a `T` of title memory for the report, with no count of a read inside a
// buffer the card owns: the count is of the layer's reads, and this one is the
// report's.
template <typename T>
std::optional<T> peek(uint64_t at) {
    if (at == 0) return std::nullopt;
    T v{};
    if (!host::read_title(reinterpret_cast<const uint8_t*>(at),
                          std::span<uint8_t>(reinterpret_cast<uint8_t*>(&v), sizeof(T))))
        return std::nullopt;
    return v;
}

using V3 = std::array<double, 3>;

// A 3x4 row-major affine transform applied to `p`.
V3 transformed(const std::array<double, 12>& m, const V3& p) {
    V3 out{};
    for (size_t r = 0; r < 3; r++) out[r] = m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3];
    return out;
}

V3 sub(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 cross(const V3& a, const V3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

// The determinant of a 3x4 transform's 3x3 part.
double det3(const std::array<double, 12>& m) { return dot({m[0], m[1], m[2]}, cross({m[4], m[5], m[6]}, {m[8], m[9], m[10]})); }

// The ray `o + t d` against triangle `v` (Moller-Trumbore): t, the
// barycentrics of vertices 1 and 2, and whether the corners run clockwise seen
// along the ray (D3D12's front face, in its left-handed space, before the
// instance's flags); none where the ray's line passes outside the triangle or
// along its plane.
std::optional<std::tuple<double, double, double, bool>> intersect(const V3& o, const V3& d,
                                                                  const std::array<V3, 3>& v) {
    const V3 e1 = sub(v[1], v[0]);
    const V3 e2 = sub(v[2], v[0]);
    const V3 p = cross(d, e2);
    const double det = dot(e1, p);
    if (det == 0.0) return std::nullopt;
    const V3 s = sub(o, v[0]);
    const double b1 = dot(s, p) / det;
    const V3 q = cross(s, e1);
    const double b2 = dot(d, q) / det;
    if (!(b1 >= 0.0 && b1 <= 1.0) || b2 < 0.0 || b1 + b2 > 1.0) return std::nullopt;
    // det = -d . (e1 x e2): positive when the corners run clockwise seen along
    // d.
    return std::tuple{dot(e2, q) / det, b1, b2, det > 0.0};
}

// An IEEE half.
double half(uint16_t h) {
    const double sign = (h & 0x8000) != 0 ? -1.0 : 1.0;
    const int exponent = int((h >> 10) & 0x1F);
    const double mantissa = double(h & 0x3FF);
    double v = 0;
    if (exponent == 0)
        v = mantissa * std::ldexp(1.0, -24);
    else if (exponent == 31)
        v = mantissa == 0.0 ? INFINITY : NAN;
    else
        v = (1.0 + mantissa / 1024.0) * std::ldexp(1.0, exponent - 15);
    return sign * v;
}

// A vertex position of a format `component` takes but 16 (`quantised`), from
// its bytes: x, y, z, with D3D12's third component 0 for a two-component format
// (a fourth is not read).
std::optional<V3> position(uint32_t format, const std::array<uint8_t, 12>& b) {
    const auto u16at = [&](size_t i) { return uint16_t(b[2 * i] | b[2 * i + 1] << 8); };
    const auto f32at = [&](size_t i) {
        float f;
        std::memcpy(&f, b.data() + 4 * i, 4);
        return double(f);
    };
    std::function<double(size_t)> c;
    size_t n = 0;
    switch (format) {
        case 6:
            n = 3, c = f32at;
            break;
        case 10:
            n = 3, c = [&](size_t i) { return half(u16at(i)); };
            break;
        case 34:
            n = 2, c = [&](size_t i) { return half(u16at(i)); };
            break;
        case 13:
            n = 3, c = [&](size_t i) { return std::max(double(int16_t(u16at(i))) / 32767.0, -1.0); };
            break;
        case 37:
            n = 2, c = [&](size_t i) { return std::max(double(int16_t(u16at(i))) / 32767.0, -1.0); };
            break;
        case 11:
            n = 3, c = [&](size_t i) { return double(u16at(i)) / 65535.0; };
            break;
        case 35:
            n = 2, c = [&](size_t i) { return double(u16at(i)) / 65535.0; };
            break;
        case 28:
            n = 3, c = [&](size_t i) { return double(b[i]) / 255.0; };
            break;
        case 49:
            n = 2, c = [&](size_t i) { return double(b[i]) / 255.0; };
            break;
        case 31:
            n = 3, c = [&](size_t i) { return std::max(double(int8_t(b[i])) / 127.0, -1.0); };
            break;
        case 51:
            n = 2, c = [&](size_t i) { return std::max(double(int8_t(b[i])) / 127.0, -1.0); };
            break;
        case 24: {
            const uint32_t w = uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24;
            return V3{double(w & 0x3FF) / 1023.0, double((w >> 10) & 0x3FF) / 1023.0,
                      double((w >> 20) & 0x3FF) / 1023.0};
        }
        default:
            return std::nullopt;
    }
    V3 p{};
    for (size_t i = 0; i < 3; i++) p[i] = i < n ? c(i) : 0.0;
    return p;
}

// Triangle `p` of a packed index buffer (format 53) from title memory, decoded
// as DECODE decodes it, with the corner swap.
std::variant<std::array<uint32_t, 3>, std::string> packed(const Source& s, uint32_t p) {
    const uint64_t ib = s.indices_at;
    const auto unreadable = [](uint64_t at) { return std::format("packed indices: {:#x} not readable", at); };
    const std::optional<std::array<uint32_t, 2>> hw = peek<std::array<uint32_t, 2>>(ib);
    if (!hw) return unreadable(ib);
    const auto [head, words] = *hw;
    if (p >= words)
        return std::format(
            "primitive {} is past the packed buffer's {} triangle dwords (decoded as 0 0 0, an inactive triangle)", p,
            words);
    const uint64_t first = ib + 12 + 16 * uint64_t(head & 0x1FFFF);
    const uint64_t tri_at = first + 4 * uint64_t(p);
    const std::optional<uint32_t> tri = peek<uint32_t>(tri_at);
    if (!tri) return unreadable(tri_at);
    const uint64_t record_at = ib + 12 + 16 * uint64_t(*tri >> 21);
    const std::optional<std::array<uint32_t, 2>> record = peek<std::array<uint32_t, 2>>(record_at);
    if (!record) return unreadable(record_at);
    const uint64_t base = uint64_t((((((*record)[0] >> 14) & 1) << 16) | ((*record)[1] & 0xFFFF)));
    const uint64_t at = first + 4 * uint64_t(words);
    std::array<uint32_t, 3> c = {*tri & 0x7F, (*tri >> 7) & 0x7F, (*tri >> 14) & 0x7F};
    if (s.swap) std::swap(c[0], c[2]);
    std::array<uint32_t, 3> i{};
    for (size_t k = 0; k < 3; k++) {
        const uint64_t a = at + 2 * (base + uint64_t(c[k]));
        const std::optional<uint16_t> v = peek<uint16_t>(a);
        if (!v) return unreadable(a);
        i[k] = *v;
    }
    return i;
}

// Triangle `p` of a geometry from title memory: its three indices and its
// vertices in the bottom level's space (the geometry's Transform3x4 applied),
// or what failed.
std::variant<std::pair<std::array<uint32_t, 3>, std::array<V3, 3>>, std::string> triangle(const Source& s,
                                                                                         uint32_t p) {
    const uint32_t triangles = s.index_format == 0 ? s.vertices / 3 : s.indices / 3;
    if (p >= triangles) return std::format("primitive {} is past the geometry's {} triangles", p, triangles);
    const auto unreadable = [](uint64_t at) { return std::format("indices at {:#x} not readable", at); };
    std::array<uint32_t, 3> i{};
    switch (s.index_format) {
        case 0:
            i = {3 * p, 3 * p + 1, 3 * p + 2};
            break;
        case 57: {
            const uint64_t at = s.indices_at + 6 * uint64_t(p);
            const std::optional<std::array<uint16_t, 3>> v = peek<std::array<uint16_t, 3>>(at);
            if (!v) return unreadable(at);
            i = {(*v)[0], (*v)[1], (*v)[2]};
            break;
        }
        case 42: {
            const uint64_t at = s.indices_at + 12 * uint64_t(p);
            const std::optional<std::array<uint32_t, 3>> v = peek<std::array<uint32_t, 3>>(at);
            if (!v) return unreadable(at);
            i = *v;
            break;
        }
        case 53: {
            auto r = packed(s, p);
            if (std::string* e = std::get_if<std::string>(&r)) return std::move(*e);
            i = std::get<std::array<uint32_t, 3>>(r);
            break;
        }
        default:
            return std::format("index format {} not decoded", s.index_format);
    }
    if (!component(s.vertex_format)) return std::format("vertex format {} not decoded", s.vertex_format);
    // Format 16: its header, before the vertices (POSITIONS).
    std::optional<std::array<uint32_t, 8>> header;
    if (s.vertex_format == 16) {
        const uint64_t at = s.vertices_at > HEADER ? s.vertices_at - HEADER : 0;
        header = peek<std::array<uint32_t, 8>>(at);
        if (!header) return std::format("the format 16 header at {:#x} not readable", at);
    }
    std::array<V3, 3> v{};
    for (size_t c = 0; c < 3; c++) {
        const uint32_t x = i[c];
        if (x >= s.vertices)
            return std::format("indices {}: {} is past the geometry's {} vertices", list3(i), x, s.vertices);
        const uint64_t at = s.vertices_at + s.stride * uint64_t(x);
        std::array<uint8_t, 12> b{};
        if (at == 0 || !host::read_title(reinterpret_cast<const uint8_t*>(at),
                                         std::span<uint8_t>(b.data(), size_t(vertex_bytes(s.vertex_format)))))
            return std::format("indices {}: vertex {} at {:#x} not readable", list3(i), x, at);
        if (header) {
            const auto d = [&](size_t k) {
                return uint32_t(b[4 * k]) | uint32_t(b[4 * k + 1]) << 8 | uint32_t(b[4 * k + 2]) << 16 |
                       uint32_t(b[4 * k + 3]) << 24;
            };
            v[c] = quantised(*header, d(0), d(1));
        } else {
            const std::optional<V3> pos = position(s.vertex_format, b);
            if (!pos) return std::format("vertex format {} not decoded", s.vertex_format);
            v[c] = *pos;
        }
    }
    if (s.transform_at != 0) {
        const std::optional<std::array<float, 12>> t = peek<std::array<float, 12>>(s.transform_at);
        if (!t) return std::format("the Transform3x4 at {:#x} not readable", s.transform_at);
        std::array<double, 12> m{};
        for (size_t k = 0; k < 12; k++) m[k] = double((*t)[k]);
        for (V3& x : v) x = transformed(m, x);
    }
    return std::pair{i, v};
}

// A sample's instance as a kept top-level build describes it.
struct Found {
    uint64_t top = 0;
    // Builds before the top level's last (0: the last).
    size_t back = 0;
    // Of the top level's kept builds, those with the sample's ID at that index.
    size_t with_id = 0;
    // Those all describe the instance alike, so which of them the sample saw
    // does not matter.
    bool alike = false;
    size_t kept = 0;
    uint32_t index = 0;
    // The top level is the one last bound to the sample's view.
    bool bound = false;
    // The instance's description as that build read it.
    std::array<uint32_t, 16> d{};

    // Which build it is, for the report.
    std::string at() const {
        return std::format("{} of top level {:#x}{} ({} of its {} kept builds have that ID there{})",
                           back == 0 ? std::string("the last build") : std::format("{} builds before the last", back),
                           top, bound ? "" : ", not the one last bound to this view", with_id, kept,
                           with_id < 2 ? ""
                           : alike     ? ", all with the same description"
                                       : ", not all with the same description");
    }
};

// The latest kept build with instance ID `id` at instance index `index`: among
// the builds of the top level last bound to the view (`bound`) first, then
// among the other top levels'.
std::optional<Found> find(std::optional<uint64_t> bound, uint32_t index, uint32_t id) {
    auto m = TOPS.lock();
    std::vector<uint64_t> order;
    if (bound) order.push_back(*bound);
    std::vector<uint64_t> others;
    for (const auto& [t, _] : *m)
        if (!bound || t != *bound) others.push_back(t);
    std::sort(others.begin(), others.end());
    order.insert(order.end(), others.begin(), others.end());
    for (uint64_t top : order) {
        auto e = m->find(top);
        if (e == m->end()) continue;
        const Builds& builds = e->second;
        const auto at = [&](const std::vector<std::array<uint32_t, 16>>& b) -> std::optional<std::array<uint32_t, 16>> {
            if (index < b.size() && (b[index][12] & 0xFFFFFF) == id) return b[index];
            return std::nullopt;
        };
        std::optional<std::pair<size_t, std::array<uint32_t, 16>>> hit;
        for (size_t i = 0; i < builds.size() && !hit; i++)
            if (auto d = at(*builds[i])) hit = std::pair{i, *d};
        if (!hit) continue;
        Found f;
        f.top = top;
        f.back = hit->first;
        f.d = hit->second;
        f.alike = true;
        for (const auto& b : builds) {
            if (auto d = at(*b)) {
                f.with_id += 1;
                if (*d != hit->second) f.alike = false;
            }
        }
        f.kept = builds.size();
        f.index = index;
        f.bound = bound && top == *bound;
        return f;
    }
    return std::nullopt;
}

// A query hit's triangle (sample record `w`) read from title memory, placed by
// its geometry's Transform3x4 and by the found instance's transform, and the
// sample's ray intersected with it on the CPU in double precision, beside the
// query's t and face. Title memory now is not necessarily what the build read
// (a structure may have been rebuilt since, or its buffers reused); the bottom
// level's geometries are those of its last build.
std::string check(const Found& found, const std::vector<uint32_t>& w) {
    const auto f = [&](size_t i) { return double(std::bit_cast<float>(w[i])); };
    const uint32_t geometry = w[11];
    const uint32_t primitive = w[12];
    const uint64_t bottom = uint64_t(found.d[14]) | uint64_t(found.d[15]) << 32;
    std::optional<std::optional<Source>> source;
    {
        auto m = MADE.lock();
        if (auto e = m->find(bottom); e != m->end()) {
            if (geometry < e->second.geometries.size())
                source = std::optional<Source>(e->second.geometries[geometry].source);
            else
                source = std::optional<Source>();
        }
    }
    if (!source) return std::format("triangle: no host structure is known at the bottom level's address {:#x}", bottom);
    if (!*source) return std::format("triangle: geometry {} is not among the bottom level's", geometry);
    auto t = triangle(**source, primitive);
    if (std::string* e = std::get_if<std::string>(&t))
        return std::format("triangle (geometry {} primitive {}): {}", geometry, primitive, *e);
    const auto& [indices, v] = std::get<0>(t);
    std::array<double, 12> instance{};
    for (size_t i = 0; i < 12; i++) instance[i] = double(std::bit_cast<float>(found.d[i]));
    std::array<V3, 3> world{};
    for (size_t i = 0; i < 3; i++) world[i] = transformed(instance, v[i]);
    const V3 o{f(0), f(1), f(2)};
    const V3 d{f(3), f(4), f(5)};
    const double t_min = f(6);
    const double t_max = f(7);
    std::string cpu = "no intersection";
    if (const auto hit = intersect(o, d, world)) {
        const auto [tt, b1, b2, clockwise] = *hit;
        // D3D12 decides the face in object space: an instance transform that
        // mirrors does not turn it round; the instance flag
        // TRIANGLE_FRONT_COUNTERCLOCKWISE (0x2) does.
        const bool front = clockwise ^ (det3(instance) < 0.0) ^ (((found.d[13] >> 24) & 2) != 0);
        cpu = std::format("t {:.6f}{} (barycentrics {:.4f}, {:.4f}) {} face", tt,
                          tt < t_min || tt > t_max ? ", outside t min..t max" : "", b1, b2, front ? "front" : "back");
    }
    const auto p = [](const V3& x) { return std::format("({:.4f}, {:.4f}, {:.4f})", x[0], x[1], x[2]); };
    return std::format(
        "triangle (geometry {} primitive {}, indices {} {} {}; world-space vertices from title memory as it holds them "
        "now) {} {} {}; CPU: {}; query: t {} {} face",
        geometry, primitive, indices[0], indices[1], indices[2], p(world[0]), p(world[1]), p(world[2]), cpu,
        shown(std::bit_cast<float>(w[8])), w[13] != 0 ? "front" : "back");
}

// The samples of the committed hits of site `n` (ordinal, a site with a
// candidate body; `k` its view's place in program `program`, `label` its name
// in the report) as report lines, from the counts buffer's mapping `counts`
// (whose sample count it clears). Under each hit: the instance it names, found
// by its ID among the kept top-level builds (`find`), and its triangle checked
// against title memory (`check`); then what the layer knows of each instance
// found.
std::vector<std::string> samples(volatile uint32_t* counts, size_t program, uint64_t hash, size_t n, size_t k,
                                 const std::string& label) {
    if (uint32_t(n) >= sites::SAMPLE_SITES) return {};
    const size_t area = size_t(sites::SAMPLES_AT + uint32_t(n) * sites::SITE_SAMPLES);
    // (the mapping holds COUNT_DWORDS dwords, the site's area among them)
    const auto dword = [&](size_t i) { return counts[i]; };
    const auto f = [](uint32_t w) { return shown(std::bit_cast<float>(w)); };
    std::optional<uint64_t> bound;
    {
        auto m = BOUND_TOPS.lock();
        if (auto e = m->find({program, uint32_t(k)}); e != m->end()) bound = e->second;
    }
    std::vector<std::string> lines;
    // The instances found, with the geometry the sample names.
    std::vector<std::pair<Found, uint32_t>> named;
    const size_t first = area + 1;
    const uint32_t seen = dword(area);
    const size_t records = std::min<uint32_t>(seen, sites::SAMPLES_KEPT);
    if (seen > 0)
        lines.push_back(std::format("    {:016x} {}, committed hit: {} lanes, the first {}:", hash, label, seen, records));
    for (size_t r = 0; r < records; r++) {
        std::vector<uint32_t> w(sites::SAMPLE_DWORDS);
        for (size_t i = 0; i < w.size(); i++) w[i] = dword(first + r * sites::SAMPLE_DWORDS + i);
        lines.push_back(std::format(
            "      origin ({}, {}, {}) direction ({}, {}, {}) t min {} t max {}; query: t {} instance index {} ID {} "
            "geometry {} primitive {} {} face",
            f(w[0]), f(w[1]), f(w[2]), f(w[3]), f(w[4]), f(w[5]), f(w[6]), f(w[7]), f(w[8]), w[9], w[10], w[11],
            w[12], w[13] != 0 ? "front" : "back"));
        const uint32_t index = w[9];
        const uint32_t id = w[10];
        const uint32_t geometry = w[11];
        std::optional<Found> found = find(bound, index, id);
        if (!found) {
            lines.push_back(std::format(
                "        instance index {} ID {}: no kept build of a top level has that ID at that index", index, id));
            continue;
        }
        lines.push_back(std::format("        instance index {} ID {}: {}; {}", index, id, found->at(), check(*found, w)));
        const bool known = std::any_of(named.begin(), named.end(), [&](const auto& x) {
            return x.first.top == found->top && x.first.back == found->back && x.first.index == index &&
                   x.second == geometry;
        });
        if (!known) named.emplace_back(*found, geometry);
    }
    // (a count of 0 again: the next lanes are kept)
    counts[area] = 0;
    if (named.empty()) return lines;
    lines.push_back(bound ? std::format("      top level last bound to this view: {:#x}", *bound)
                          : std::string("      (no top level bound to this site's view is known)"));
    for (const auto& [found, geometry] : named) {
        const std::array<uint32_t, 16>& d = found.d;
        const uint64_t bottom = uint64_t(d[14]) | uint64_t(d[15]) << 32;
        std::string rows;
        for (size_t r = 0; r < 3; r++) {
            if (r) rows += ' ';
            rows += std::format("({}, {}, {}, {})", f(d[4 * r]), f(d[4 * r + 1]), f(d[4 * r + 2]), f(d[4 * r + 3]));
        }
        lines.push_back(std::format(
            "      instance {} ({}): transform {}; ID {} mask {:#x} contribution {} flags {:#x}; bottom level {:#x}",
            found.index, found.at(), rows, d[12] & 0xFFFFFF, d[12] >> 24, d[13] & 0xFFFFFF, d[13] >> 24, bottom));
        std::optional<Made> made;
        {
            auto m = MADE.lock();
            if (auto e = m->find(bottom); e != m->end()) made = e->second;
        }
        if (!made) {
            lines.push_back("        bottom level: no host structure is known at that address");
            continue;
        }
        std::string g;
        if (geometry < made->geometries.size()) {
            const Geometry& x = made->geometries[geometry];
            g = std::format(
                "geometry {}: vertex format {}{} stride {} vertices {}, index format {}{} indices {}, {}, {}; in "
                "title memory: vertices at {:#x}, indices at {:#x} (format {}{}), transform {}",
                geometry, x.vertex_format, x.quantised ? " (decoded from the quantised format 16)" : "", x.stride,
                x.vertices, x.index_format, x.packed ? " (decoded from the packed format)" : "", x.indices,
                x.transform ? "a Transform3x4" : "no transform", x.opaque ? "opaque" : "not opaque",
                x.source.vertices_at, x.source.indices_at, x.source.index_format,
                x.source.swap ? ", corners 0 and 2 swapped" : "",
                x.source.transform_at != 0 ? std::format("at {:#x}", x.source.transform_at) : std::string("none"));
        } else {
            g = std::format("geometry {}: not among them", geometry);
        }
        lines.push_back(std::format("        bottom level: {}, {} geometries; {}", made->how, made->geometries.size(), g));
    }
    return lines;
}

// ---- the report ----

// The positions' line of the report: the pool, the copies and arrays in it,
// what was written, and what a replacement that reads positions counted
// (POSITION_COUNTS_AT, `delta` the counts buffer's dwords since the last
// report).
void positions_report(double frames, const std::vector<uint32_t>& delta) {
    std::array<uint64_t, 10> x{};
    for (size_t i = 0; i < 10; i++) x[i] = POS[i].exchange(0, std::memory_order_relaxed);
    const auto per = [&](size_t i) { return double(x[i]) / frames; };
    const auto mb = [](uint64_t b) { return double(b) / double(1 << 20); };
    uint64_t size = 0, used = 0, most = 0, copies = 0, copy_bytes = 0, triangles = 0, arrays = 0, array_bytes = 0;
    {
        auto r = ranges();
        if (!*r) return;
        const Pool& p = **r;
        size = p.size, used = p.used, most = p.most, copies = p.copies, copy_bytes = p.copy_bytes,
        triangles = p.triangles, arrays = p.arrays, array_bytes = p.array_bytes;
    }
    const auto d = [&](uint32_t i) -> uint32_t {
        const size_t at = size_t(POSITION_COUNTS_AT + i);
        return at < delta.size() ? delta[at] : 0;
    };
    const char* const names[4] = {"site 1", "sites 2 and 5", "site 3", "sites 4 and 6"};
    std::string blocks;
    for (uint32_t b = 0; b < 4; b++) {
        if (b) blocks += "; ";
        const uint32_t at = 3 * b;
        blocks += std::format("{}: lanes {:.0f}, with positions {:.0f}, normals of length 0 {:.0f}", names[b],
                              double(d(at)) / frames, double(d(at + 1)) / frames, double(d(at + 2)) / frames);
    }
    logf(Level::Debug, TARGET,
         "  host ray tracing, vertex positions: pool {:.0f} MB, {:.1f} MB in use, at most {:.1f} MB; copies alive {} "
         "({:.1f} MB, {} triangles), instance arrays alive {} ({:.2f} MB); per frame: copies written {:.2f} (in their "
         "own range again {:.2f}) with {:.0f} triangles, copies of a copy {:.2f}, copies refused (no room) {:.2f}, "
         "instance arrays written {:.2f}, arrays refused (no room: no host top level) {:.2f}, arrays made anew at "
         "another place for a top level that had one {:.2f} (must be 0); instances whose bottom level has a copy "
         "{:.1f}, whose bottom level has a host structure without one {:.1f}; read by replacements, lanes per frame: "
         "{}; at the facing test {:.0f}, passing it {:.0f}",
         mb(size), mb(used), mb(most), copies, mb(copy_bytes), triangles, arrays, mb(array_bytes), per(X_WRITTEN),
         per(X_IN_PLACE), per(X_TRIANGLES), per(X_COPIED), per(X_REFUSED), per(X_ARRAYS), per(X_ARRAYS_REFUSED),
         per(X_ARRAYS_MOVED), per(X_WITH), per(X_WITHOUT), blocks, double(d(12)) / frames, double(d(13)) / frames);
}

// Counter values at the last report: the sites' cells, instance misses.
host::Locked<std::vector<uint32_t>>& LAST = *new host::Locked<std::vector<uint32_t>>();

// The title's failed allocations of structure memory at the last report.
std::atomic<uint64_t> FAILURES_SEEN{0};

}  // namespace

void report_put(uint64_t at) { ENDED.lock()->erase(at); }

void report_ended(uint64_t at) {
    MADE.lock()->erase(at);
    TOPS.lock()->erase(at);
}

void report_ended_with_memory(uint64_t at) { ENDED.lock()->insert_or_assign(at, true); }

void report_bound(size_t k, uint32_t view, uint64_t top) { BOUND_TOPS.lock()->insert_or_assign({k, view}, top); }

void report_top(uint64_t dest, std::vector<std::array<uint32_t, 16>> described) {
    auto shared = std::make_shared<const std::vector<std::array<uint32_t, 16>>>(std::move(described));
    auto m = TOPS.lock();
    Builds& builds = (*m)[dest];
    builds.push_front(std::move(shared));
    if (builds.size() > KEPT_BUILDS) builds.resize(KEPT_BUILDS);
}

void report_bottom(uint64_t dest, const char* how, const Job& job) {
    Made made;
    made.how = how;
    for (size_t g = 0; g < job.geometries.size(); g++) {
        const D3D12_RAYTRACING_GEOMETRY_DESC& d = job.geometries[g];
        const D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& t = d.Triangles;
        Geometry x;
        x.vertex_format = uint32_t(t.VertexFormat);
        x.stride = t.VertexBuffer.StrideInBytes;
        x.vertices = t.VertexCount;
        x.index_format = uint32_t(t.IndexFormat);
        x.indices = t.IndexCount;
        x.transform = t.Transform3x4 != 0;
        x.packed = std::any_of(job.decodes.begin(), job.decodes.end(), [&](const Decode& e) { return e.geometry == g; });
        x.quantised =
            std::any_of(job.positions.begin(), job.positions.end(), [&](const Positions& e) { return e.geometry == g; });
        x.opaque = (uint32_t(d.Flags) & 1) != 0;
        x.source = job.sources[g];
        made.geometries.push_back(x);
    }
    MADE.lock()->insert_or_assign(dest, std::move(made));
}

size_t report_named_ended(const std::vector<uint64_t>& unnamed) {
    auto e = ENDED.lock();
    return size_t(std::count_if(unnamed.begin(), unnamed.end(), [&](uint64_t a) { return e->contains(a); }));
}

void report_made(uint64_t dest, std::string how) { MADE.lock()->insert_or_assign(dest, Made{std::move(how), {}}); }

void report_copied(uint64_t dest, uint64_t source, bool top) {
    if (top) {
        auto m = TOPS.lock();
        if (auto e = m->find(source); e != m->end()) {
            Builds d = e->second;
            (*m)[dest] = std::move(d);
        }
    } else {
        auto m = MADE.lock();
        std::vector<Geometry> geometries;
        if (auto e = m->find(source); e != m->end()) geometries = e->second.geometries;
        m->insert_or_assign(dest, Made{std::format("copied from {:#x}", source), std::move(geometries)});
    }
}

// Counts the opaque bits of the leaves of the dehydrated source of the
// rehydrate description at `desc` (the `i`th of its call; `cpu` the call's
// array of header CPU addresses, or 0) against `job`'s geometries' flags as the
// host build takes them (`D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE`, `geometry`).
// The console's `LeafRehydration` stores each leaf's flags byte as its node's
// flags, and its bit 0 is the node's opaque bit. Where the DLL's Rehydrate
// takes them: the header at `cpu[i]`, else at the source (desc +0x20); its +0xC
// the leaf count, its +0x34 the offset of the leaf arrays from the source.
// Leaves in groups of 2048: group g's arrays at source + [+0x34] + g * 0x20000,
// for n leaves: the geometry index (24 bits) of leaf l at 3l, its flags byte at
// 3n + l. Read with `peek`'s reader: the report's reads, not the layer's.
void leaf_flags(const Job& job, uint64_t desc, uint64_t cpu, uint64_t i) {
    const auto add_l = [](size_t k, uint64_t v) {
        for (auto& c : LEAVES) c[k].fetch_add(v, std::memory_order_relaxed);
    };
    const auto taken = [](uint64_t at, size_t len) { return mirror::regions_touches_taken(size_t(at), len); };
    std::vector<bool> geometry_opaque;
    for (const auto& g : job.geometries) geometry_opaque.push_back((uint32_t(g.Flags) & 1) != 0);
    const uint64_t source = peek<uint64_t>(desc + 0x20).value_or(0);
    const uint64_t header = cpu != 0 ? peek<uint64_t>(cpu + 8 * i).value_or(0) : source;
    if (header != 0 && taken(header, 0x38)) {
        add_l(L_TAKEN, 1);
        return;
    }
    const std::optional<std::array<uint32_t, 14>> h = peek<std::array<uint32_t, 14>>(header);
    if (!h) {
        add_l(L_UNREADABLE, 1);
        return;
    }
    const uint32_t leaves = (*h)[3];
    const uint32_t base = (*h)[13];
    if (source == 0 || leaves > MOST_LEAVES) {
        add_l(L_UNREADABLE, 1);
        return;
    }
    std::vector<uint8_t> bytes;
    uint64_t opaque = 0, leaf_only = 0, geometry_only = 0, none = 0;
    for (uint32_t g = 0; g < (leaves + 2047) / 2048; g++) {
        const size_t n = size_t(std::min<uint32_t>(leaves - g * 2048, 2048));
        const uint64_t at = source + uint64_t(base) + uint64_t(g) * 0x20000;
        if (taken(at, 4 * n)) {
            add_l(L_TAKEN, 1);
            return;
        }
        bytes.assign(4 * n, 0);
        if (!host::read_title(reinterpret_cast<const uint8_t*>(at), bytes)) {
            add_l(L_UNREADABLE, 1);
            return;
        }
        for (size_t l = 0; l < n; l++) {
            const uint32_t geometry =
                uint32_t(bytes[3 * l]) | uint32_t(bytes[3 * l + 1]) << 8 | uint32_t(bytes[3 * l + 2]) << 16;
            const bool leaf = (bytes[3 * n + l] & 1) != 0;
            opaque += leaf ? 1 : 0;
            if (geometry >= geometry_opaque.size()) {
                none += 1;
            } else if (geometry_opaque[geometry] != leaf) {
                if (leaf)
                    leaf_only += 1;
                else
                    geometry_only += 1;
            }
        }
    }
    add_l(L_STRUCTURES, 1);
    add_l(L_LEAVES, leaves);
    add_l(L_OPAQUE, opaque);
    add_l(L_LEAF_ONLY, leaf_only);
    add_l(L_GEOMETRY_ONLY, geometry_only);
    add_l(L_NO_GEOMETRY, none);
    if (leaf_only + geometry_only > 0) {
        auto m = MISMATCHED.lock();
        if (m->first.size() < MISMATCHED_KEPT) {
            const size_t geometry_opaque_n = size_t(std::count(geometry_opaque.begin(), geometry_opaque.end(), true));
            m->first.push_back(std::format(
                "    structure {:#x}: {} geometries ({} opaque), {} leaves ({} opaque), {} differ from their "
                "geometry's flag: {} leaf opaque and geometry not, {} geometry opaque and leaf not; {} name no "
                "geometry",
                job.dest, geometry_opaque.size(), geometry_opaque_n, leaves, opaque, leaf_only + geometry_only,
                leaf_only, geometry_only, none));
        }
    }
}

// The report's lines (diagnostics): what the hooks built, refused and bound,
// and the counts of the sites with a candidate body.
void report(double frames) {
    std::array<uint64_t, C_ALL> c{};
    for (size_t i = 0; i < C_ALL; i++) c[i] = C[i].exchange(0, std::memory_order_relaxed);
    std::array<std::array<uint64_t, 4>, PROGRAMS> pc{};
    for (size_t k = 0; k < PROGRAMS; k++)
        for (size_t i = 0; i < 4; i++) pc[k][i] = P[k][i].exchange(0, std::memory_order_relaxed);
    std::vector<std::pair<std::string, std::array<uint64_t, 3>>> declared_now;
    {
        auto d = declared();
        declared_now = std::exchange(*d, {});
    }
    const auto per = [&](size_t i) { return double(c[i]) / frames; };
    const uint64_t tier = TIER.load(std::memory_order_relaxed);
    const Ready* ready = made();
    if (!ready) {
        logf(Level::Debug, TARGET,
             "  host ray tracing: not running (builder hooked {}, tier {}.{}); prebuilds answered by the console "
             "library per frame {:.2f}",
             bvh::hooked(), tier / 10, tier % 10, per(C_PREBUILD_CONSOLE));
        return;
    }
    size_t alive = 0;
    uint64_t bytes = 0;
    size_t tops = 0;
    {
        auto m = map();
        alive = m->size();
        for (const auto& [_, s] : *m) {
            bytes += s.size;
            tops += s.top ? 1 : 0;
        }
    }
    std::vector<std::string> refused_now;
    for (size_t i = 0; i < REFUSALS; i++)
        if (c[C_REFUSED + i] > 0)
            refused_now.push_back(std::format("{} {:.2f}", refusal_name(Refusal(i)), per(C_REFUSED + i)));
    const auto joined = [](const std::vector<std::string>& v, std::string_view by) {
        std::string out;
        for (size_t i = 0; i < v.size(); i++) {
            if (i) out += by;
            out += v[i];
        }
        return out;
    };
    // (the counts buffer's mapping, COUNTS_DWORDS dwords; shaders add to it
    // while it is read: a count may be one behind)
    std::vector<uint32_t> now(COUNTS_DWORDS);
    {
        const volatile uint32_t* mapped = reinterpret_cast<const volatile uint32_t*>(ready->counts_data);
        for (size_t i = 0; i < now.size(); i++) now[i] = mapped[i];
    }
    std::vector<uint32_t> delta(now.size());
    {
        auto last = LAST.lock();
        if (last->size() != now.size()) last->assign(now.size(), 0);
        for (size_t i = 0; i < now.size(); i++) delta[i] = now[i] - (*last)[i];
        *last = std::move(now);
    }
    const uint32_t misses = delta[size_t(sites::RT_COUNTS)];
    std::array<uint64_t, 8> leaves{};
    std::array<uint64_t, 8> all{};
    for (size_t i = 0; i < 8; i++) {
        leaves[i] = LEAVES[0][i].exchange(0, std::memory_order_relaxed);
        all[i] = LEAVES[1][i].load(std::memory_order_relaxed);
    }
    const auto lp = [&](size_t k) { return std::format("{:.1f} ({})", double(leaves[k]) / frames, all[k]); };
    logf(Level::Debug, TARGET,
         "  host ray tracing (tier {}.{}), per frame: builds {:.2f}, updates {:.2f}, top-level builds {:.2f} (the "
         "table of the bottom levels made again {:.2f} times), rehydrates {:.2f}, copies {:.2f}, rehydrates in the "
         "range of the structure they replace {:.2f}, packed index buffers decoded {:.2f}, quantised (format 16) "
         "geometries decoded {:.2f} with {:.0f} vertices; updates without a structure (full builds) {:.2f}, copies "
         "without a source {:.2f}; refused: {}; instances naming no host structure {:.1f}; structures alive {} ({} top "
         "levels), {:.1f} MB; the layer's scratch (rehydrates) at most {:.1f} MB a call; frees {:.2f} of a structure, "
         "{:.2f} of other memory; no buffer {:.2f}, not one of our lists {:.2f}; rehydrated leaves' opaque bit against "
         "their geometry's flag, per frame (since the start): structures read {}, leaves {}, opaque {}, differing {} "
         "of which leaf opaque and geometry not {} and geometry opaque and leaf not {}, naming no geometry {}; "
         "structures not read: unreadable {}, in a buffer the card owns {}",
         tier / 10, tier % 10, per(C_BUILDS), per(C_UPDATES), per(C_TOPS),
         double(TABLES.exchange(0, std::memory_order_relaxed)) / frames, per(C_REHYDRATES), per(C_COPIES),
         per(C_IN_PLACE), per(C_DECODED), per(C_POSITIONS), per(C_POSITION_VERTICES), per(C_UPDATE_WITHOUT),
         per(C_COPY_WITHOUT), refused_now.empty() ? std::string("none") : joined(refused_now, ", "),
         double(misses) / frames, alive, tops, double(bytes) / double(1 << 20),
         double(SCRATCH_MOST.load(std::memory_order_relaxed)) / double(1 << 20), per(C_FREED), per(C_FREED_OTHER),
         per(C_NO_MEMORY), per(C_NO_LIST), lp(L_STRUCTURES), lp(L_LEAVES), lp(L_OPAQUE),
         std::format("{:.1f} ({})", double(leaves[L_LEAF_ONLY] + leaves[L_GEOMETRY_ONLY]) / frames,
                     all[L_LEAF_ONLY] + all[L_GEOMETRY_ONLY]),
         lp(L_LEAF_ONLY), lp(L_GEOMETRY_ONLY), lp(L_NO_GEOMETRY), lp(L_UNREADABLE), lp(L_TAKEN));
    {
        const auto [leases, leased, slabs, slab_bytes, own] = slab_counts();
        const auto mb = [](uint64_t b) { return double(b) / double(1 << 20); };
        logf(Level::Debug, TARGET,
             "  host ray tracing, prebuilt structures (rehydrated, ended with their memory): ranges held {} ({:.1f} "
             "MB) in {} buffers of the layer's ({:.1f} MB; of them {} of one structure); per frame: buffers made "
             "{:.2f}, released {:.2f}; structures ended with their memory {:.2f} (of them in no such buffer {:.2f}); "
             "rehydrates at an address where a structure stands {:.2f}; instances of top-level builds naming a "
             "structure ended with its memory {:.2f} (must be 0)",
             leases, mb(leased), slabs, mb(slab_bytes), own, per(C_SLABS_MADE), per(C_SLABS_RELEASED),
             per(C_ENDED_WITH_MEMORY), per(C_ENDED_UNLEASED), per(C_REHYDRATE_OVER), per(C_NAMED_ENDED));
    }
    {
        const std::array<uint64_t, 3> t = take_transform_check();
        const std::string checked = std::format(
            "checked at the list's submission: the same as at the call {:.1f}, changed since the call {:.1f} (must be "
            "0), not readable {:.1f}",
            double(t[0]) / frames, double(t[1]) / frames, double(t[2]) / frames);
        logf(Level::Debug, TARGET,
             "  host ray tracing, geometry transforms per frame: {:.1f} put in the lists' upload memory as the title's "
             "bytes at its build and rehydrate calls ({:.1f} KB); {}",
             per(C_TRANSFORMS), per(C_TRANSFORMS) * 48.0 / 1024.0, checked);
    }
    {
        const auto [host_slots, empty_slots, retired, run, unready, dispatches, none_shown] = heap_counts();
        logf(Level::Debug, TARGET,
             "  host ray tracing: structures in view-heap slots (since the start): slots showing a host top level {}, "
             "the empty one {}; made while the host side was not ready {}; remakes after a build retired {}, run {}; "
             "dispatches of programs that pick structures from the heap {}, with no slot showing one {}",
             host_slots, empty_slots, unready, retired, run, dispatches, none_shown);
    }
    {
        std::vector<std::pair<std::string, uint64_t>> unbuilt = take_unbuilt();
        std::sort(unbuilt.begin(), unbuilt.end(), [](const auto& a, const auto& b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first < b.first;
        });
        std::vector<std::string> text;
        for (const auto& [h, n] : unbuilt) text.push_back(std::format("{} {:.2f}", h, double(n) / frames));
        const std::string walks = text.empty() ? std::string("none") : joined(text, ", ");
        const auto mb = [&](size_t i) { return double(c[i]) / double(1 << 20); };
        const uint64_t answered = c[C_POST_GIVEN] + c[C_POST_UNFLAGGED] + c[C_POST_NO_BUFFER] + c[C_POST_NO_COPY];
        const uint64_t rest = c[C_POST_ASKED] > answered ? c[C_POST_ASKED] - answered : 0;
        logf(Level::Debug, TARGET,
             "  host ray tracing, the title's calls per frame: builds {:.2f}, rehydrates {:.2f}, copies {:.2f}; "
             "compaction copies {:.2f} ({:.2f} MB compacted to {:.2f} MB over these frames), compaction copies made "
             "as clones: source without ALLOW_COMPACTION {:.2f}, its compacted size not read back yet {:.2f}; updates "
             "of a structure whose update before left another compacted size than its build's {:.2f} (taken to be "
             "0); copies of another mode {:.2f}; the title's asks for a compacted size {:.2f}, given (copied into its "
             "readback) {:.2f}, not given: structure without ALLOW_COMPACTION {:.2f}, no post-build buffer {:.2f}, "
             "destination with no copy the title reads {:.2f}, the rest (no host structure built) {:.2f}; asks of "
             "another type {:.2f}; dispatches of programs that walk the console's structures, which nothing builds: "
             "{}",
             per(C_CALL_BUILDS), per(C_CALL_REHYDRATES), per(C_CALL_COPIES), per(C_COMPACTED), mb(C_COMPACTED_FROM),
             mb(C_COMPACTED_TO), per(C_COMPACT_UNFLAGGED), per(C_COMPACT_UNREAD), per(C_UPDATE_RESIZED),
             per(C_COPY_OTHER_MODE), per(C_POST_ASKED), per(C_POST_GIVEN), per(C_POST_UNFLAGGED),
             per(C_POST_NO_BUFFER), per(C_POST_NO_COPY), double(rest) / frames, per(C_POST_OTHER_TYPE), walks);
    }
    {
        std::vector<std::string> zeroes;
        for (size_t i = 0; i < REFUSALS; i++)
            if (c[C_PREBUILD_ZERO + i] > 0)
                zeroes.push_back(std::format("{} {:.2f}", refusal_name(Refusal(i)), per(C_PREBUILD_ZERO + i)));
        logf(Level::Debug, TARGET,
             "  host ray tracing, the title's prebuilds per frame: answered with the host's sizes, bottom levels "
             "{:.2f}, top levels {:.2f}; answered 0 (the title allocates and builds nothing): {}; by the console "
             "library {:.2f}; with a stream description {:.2f}",
             per(C_PREBUILD_BOTTOM), per(C_PREBUILD_TOP), zeroes.empty() ? std::string("none") : joined(zeroes, ", "),
             per(C_PREBUILD_CONSOLE), per(C_PREBUILD_STREAM));
    }
    {
        const auto [arena, arena_bytes, other, other_bytes] = block_counts();
        const auto mb = [](uint64_t b) { return double(b) / double(1 << 20); };
        const std::optional<uint64_t> failed = bvh::alloc_failures();
        std::string failures = "not known for this build";
        if (failed) {
            const uint64_t was = FAILURES_SEEN.exchange(*failed, std::memory_order_relaxed);
            const uint64_t d = *failed > was ? *failed - was : 0;
            failures = std::format("{:.2f} per frame ({} since the start)", double(d) / frames, *failed);
        }
        logf(Level::Debug, TARGET,
             "  host ray tracing, the title's structure memory (host buffers named by their card address): blocks "
             "alive, the arena's {} ({:.1f} MB), the others' (top levels, cube, quad) {} ({:.1f} MB); per frame: "
             "blocks made {:.2f}, released {:.2f}, made by the title's function for want of a buffer {:.2f}; builds "
             "and copies refused: the host's size larger than the range the title gave {:.2f} (must be 0), at an "
             "address in no range the title handed out {:.2f}; frees of an address neither a range of the arena nor a "
             "block {:.2f}; structure buffers kept aside for meeting streamed memory's range {:.2f}, met it when it "
             "was reserved {} (must be 0); the title's failed allocations {}; builds refused for their scratch in the "
             "title's buffer: none named {:.2f}, not memory the card owns {:.2f}, smaller than the host's need {:.2f}, "
             "a host address not on 256 bytes {:.2f} (all must be 0)",
             arena, mb(arena_bytes), other, mb(other_bytes), per(C_BLOCKS_MADE), per(C_BLOCKS_RELEASED),
             per(C_BLOCKS_TITLE), per(C_LARGER), per(C_UNPLACED), per(C_FREED_NEITHER), per(C_ASIDE),
             MET_AT_OPEN.load(std::memory_order_relaxed), failures, per(C_SCRATCH_NONE), per(C_SCRATCH_NOT_OWNED),
             per(C_SCRATCH_SHORT), per(C_SCRATCH_UNALIGNED));
    }
    for (const auto& [cls, what] : {std::pair{Class::Positions, "the positions' pool"},
                                    std::pair{Class::Structures, "blocks of the title's structure memory"}}) {
        // (tier, buffers, reserved, held, mapped, whole, refused, maps, unmaps)
        const std::array<uint64_t, 9> n = sparse_counts(cls);
        const auto mb = [](uint64_t b) { return double(b) / double(1 << 20); };
        logf(Level::Debug, TARGET,
             "  host ray tracing, {} as reserved buffers mapped where they are used (tiled resources tier {}): "
             "reserved buffers alive {} ({:.1f} MB reserved, {:.1f} MB with memory, {} chunks mapped); per frame: "
             "chunks mapped {:.2f}, unmapped {:.2f}; since the start: spans refused for want of heap memory {} (must "
             "be 0), buffers made whole in place of reserved ones {}",
             what, n[0], n[1], mb(n[2]), mb(n[3]), n[4], double(n[7]) / frames, double(n[8]) / frames, n[6], n[5]);
    }
    positions_report(frames, delta);
    {
        auto m = MISMATCHED.lock();
        const size_t said = m->second;
        if (m->first.size() > said) {
            std::string text;
            for (size_t i = said; i < m->first.size(); i++) {
                if (i > said) text += '\n';
                text += m->first[i];
            }
            logf(Level::Debug, TARGET,
                 "  host ray tracing, rehydrated structures whose leaves' opaque bit differs from their geometry's "
                 "flag (the first {}):\n{}",
                 MISMATCHED_KEPT, text);
            m->second = m->first.size();
        }
    }
    // Per program: its bindings, then each site's agreement.
    std::vector<std::string> programs;
    std::vector<std::string> examples;
    for (size_t k = 0; k < PROGRAMS; k++) {
        const std::optional<uint64_t> hash = sites::program_hash(k);
        if (!hash) break;
        const std::array<uint64_t, 4>& n = pc[k];
        std::vector<std::string> site_lines;
        for (size_t s = 0; s < sites::sites_listed(); s++) {
            const std::optional<sites::CounterSite> cs = sites::counter_site(s);
            if (!cs) break;
            if (cs->hash != *hash) continue;
            // Numbered from 1, as the design numbers them, with the entry
            // offset.
            const std::string label = std::format("site {} of {} (E {:#x})", cs->place + 1, cs->count, cs->entry);
            const auto cell = [&](size_t i) -> uint32_t {
                const size_t at = 4 * s + i;
                return at < delta.size() ? delta[at] : 0;
            };
            // (a site without a candidate body counts nothing)
            if (!sites::has_body(s)) continue;
            // The structure slot the site's view is bound at (`structure` keys
            // by it).
            const size_t view = size_t(sites::view_slot(uint32_t(s)).value_or(0));
            // (lanes traced, candidates, commits, committed hits)
            const uint32_t lanes = cell(0);
            if (lanes == 0) continue;
            const auto per_lane = [&](size_t i) { return double(cell(i)) / double(lanes); };
            site_lines.push_back(std::format(
                "{} (candidate body): {} lanes traced, {} candidates ({:.2f} per lane), {} commits ({:.2f} per lane), "
                "committed hits {:.2f}%",
                label, lanes, cell(1), per_lane(1), cell(2), per_lane(2), 100.0 * per_lane(3)));
            std::vector<std::string> more =
                samples(reinterpret_cast<volatile uint32_t*>(ready->counts_data), k, *hash, s, view, label);
            examples.insert(examples.end(), more.begin(), more.end());
        }
        if (std::all_of(n.begin(), n.end(), [](uint64_t v) { return v == 0; }) && site_lines.empty()) continue;
        const auto per_p = [&](size_t i) { return double(n[i]) / frames; };
        programs.push_back(std::format(
            "{:016x}: structure views bound to a host top level {:.2f}, to the empty one {:.2f}, dispatches dropped "
            "before the host side was ready {:.2f}, bound with its walks {:.2f}; sites with a candidate body (lanes "
            "over these frames): {}",
            *hash, per_p(P_BOUND_HOST), per_p(P_BOUND_EMPTY), per_p(P_DROPPED), per_p(P_WALKS_BOUND),
            site_lines.empty() ? std::string("none") : joined(site_lines, "; ")));
    }
    for (const auto& [hash, n] : declared_now) {
        const auto per_d = [&](size_t i) { return double(n[i]) / frames; };
        programs.push_back(std::format(
            "{}: (a replacement with declared structure views) structure views bound to a host top level {:.2f}, to "
            "the empty one {:.2f}, dispatches dropped before the host side was ready {:.2f}",
            hash, per_d(P_BOUND_HOST), per_d(P_BOUND_EMPTY), per_d(P_DROPPED)));
    }
    logf(Level::Debug, TARGET, "  host ray tracing, query programs per frame: {}",
         programs.empty() ? std::string("none") : joined(programs, " | "));
    if (!examples.empty())
        logf(Level::Debug, TARGET, "  host ray tracing, committed hits' samples (lanes since the last report):\n{}",
             joined(examples, "\n"));
}

#endif

}  // namespace vicious::gpu::rt

// The ray-tracing part of the per-interval report (diagnostics builds; none in
// others).
extern "C" void vicious_gpu_rt_report(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    vicious::gpu::rt::report(frames);
#else
    (void)frames;
#endif
}
