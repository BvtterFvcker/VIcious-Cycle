// Glow wet mirrors, calmer (VICIOUS_CALM_WATER=1, man's choice).
//
// Big beast hurls one mirror spear of light for each four points of wet, and chant that brings their glow to full
// belly painting just blends sunrises before over it: single spear of lights stay visible as grain that swims with
// herds. One dance good paw at tail of that chant gathers for each point of wet spear of lights around it that fit
// slope of own herd, and own glow of sunrise before, clutched to what spear of lights around it howl out this sun.
// All bones it grabs stands in that chant's stone table; points that no wet hoard big beast's glow. Stone table that
// no as squinted for walks off big beast's painting and howled out one time.
#include "gpu/draw/draw.h"

#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuresource.h"
#include "gpu/commands/barriers.h"
#include "gpu/descriptor/host.h"
#include "gpu/mirror/shared.h"
#include "gpu/pipeline/firstset.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::draw {

namespace {

using resource::Com;

const Object* obj(size_t p) { return reinterpret_cast<const Object*>(p); }

constexpr size_t POOL_PICTURES = 8;
constexpr const char* SAID = "vicious_gpu::host";

// The views of the program's own table, and of the table every program reads.
constexpr uint32_t DWORDS = 8;
constexpr uint32_t FAR_AT = 2, DEPTH_AT = 4, RAYS_AT = 6, FACED_AT = 10, FACES_AT = 12, LIGHT_AT = 13, LIT_AT = 18, CAMERA_AT = 19;
constexpr uint32_t SCALES_AT = 22, EXPOSURE_AT = 86, FRAME_AT = 129, HELD_DOWN_AT = 0x90;
constexpr uint32_t READS = 8, VIEWS = 10, KEPT_RUNS = 19, PLACES = 192;
static_assert(VIEWS * KEPT_RUNS <= PLACES && PLACES % 64 == 0);
constexpr uint32_t WORDS = 33;
// Paintings knapped anew no more than this many moons (bigness that sheds skin).
constexpr uint32_t MAKES = 64;
constexpr DXGI_FORMAT KEPT = DXGI_FORMAT_R16G16B16A16_FLOAT;

constexpr std::string_view SOURCE = R"hlsl(
#define RS "RootConstants(num32BitConstants=33, b0), DescriptorTable(SRV(t0, numDescriptors=8, flags=DESCRIPTORS_VOLATILE | DATA_VOLATILE), UAV(u0, numDescriptors=2, flags=DESCRIPTORS_VOLATILE | DATA_VOLATILE)), SRV(t0, space=1)"
cbuffer C : register(b0) {
    // Half the picture's width and height at a distance of one; depth to distance.
    float4 lens;
    // From a place seen now to the picture before.
    float4 then_x, then_y, then_z;
    // The view's axes, those across and up as long as half the picture.
    float4 across_axis, up_axis, ahead_axis;
    float down_by;
    uint afresh;
    float in_given, out_given;
    uint given;
};
Texture2D<uint> rays : register(t0);
Texture2D<float2> reach : register(t1);
Texture2D<float4> light : register(t2);
Texture2D<float4> faces : register(t3);
Texture2D<float> depths : register(t4);
Texture2D<float4> exposure : register(t5);
Texture2D<float4> kept : register(t6);
Texture2D<float4> faced : register(t7);
ByteAddressBuffer scales : register(t0, space1);
RWTexture2D<float4> keep : register(u0);
RWTexture2D<uint> lit : register(u1);

// One ray stands for 2 x 2 points; a point looks at the rays up to three away
// across and two down. A group of 8 x 8 points shares 10 x 8 rays.
static const int2 SIDE = int2(3, 2);
#define ROW 10
#define ALL 80
static const float SKY = 20000.0;

groupshared uint water_here;
groupshared float4 ends[ALL];   // where the ray went; w: the point that sent it, below 0 none
groupshared float4 glow[ALL];   // its light; w: how rare that way was for the point that sent it

struct Point { float3 at, n; float a; };

float3 unfold(uint bits) {
    float2 e = float2(bits & 4095u, (bits >> 12) & 4095u) * (2.0 / 4095.0) - 1.0;
    float3 n = float3(e, 1.0 - abs(e.x) - abs(e.y));
    float t = max(-n.z, 0.0);
    n.x += e.x >= 0.0 ? -t : t;
    n.y += e.y >= 0.0 ? -t : t;
    return normalize(n);
}
float3 facing(float4 texel) {
    uint3 b = uint3(round(texel.rgb * 255.0));
    return unfold(b.x | (b.y << 8) | (b.z << 16));
}
uint shared_exponent(float3 c) {
    c = clamp(c, 0.0, 65408.0);
    float top = max(asfloat(0x37800000u), max(c.r, max(c.g, c.b)));
    uint bias = (asuint(top) + 0x07804000u) & 0x7f800000u;
    precise float3 m = c + asfloat(bias);
    uint3 u = asuint(m) & 511u;
    return u.r | (u.g << 9) | (u.b << 18) | ((bias << 4) + 0x10000000u);
}
bool point_at(int2 q, float2 size, out Point p) {
    p.at = 0.0; p.n = float3(0.0, 0.0, 1.0); p.a = 1.0;
    float4 t = faces.Load(int3(q, 0));
    float d = depths.Load(int3(q, 0));
    if (all(t == 0.0) || !(d > 0.0)) return false;
    float2 clip = ((float2(q) + 0.5) / size * 2.0 - 1.0) * float2(1.0, -1.0);
    p.at = (clip.x * across_axis.xyz + clip.y * up_axis.xyz + ahead_axis.xyz) * (lens.w / (d - lens.z));
    p.n = facing(t);
    float r = float(uint(round(t.a * 255.0)) & 63u) / 63.0;
    p.a = max(r * r, 0.001);
    return true;
}
// How rare a way is for a point: 1 in the middle of its lobe, more outside.
float rare(Point p, float3 to) {
    float3 h = normalize(to - p.at) - normalize(p.at);
    float c = dot(h, p.n), cc = c * c;
    return c <= 0.0 ? 1e3 : 1.0 + (dot(h, h) - cc) / (cc * p.a * p.a);
}
float3 facing_near(Texture2D<float4> t, int2 q, int2 last, float3 n) {
    float4 v = t.Load(int3(clamp(q, int2(0, 0), last), 0));
    return all(v == 0.0) ? n : facing(v);
}
// How the way the water faces turns across and down; the result is the part
// of it that turns evenly, squared (what turns at every point is a ripple).
float bend(Texture2D<float4> t, int2 q, int2 last, float3 n, out float3 dx, out float3 dy) {
    float3 l = facing_near(t, q - int2(1, 0), last, n), r = facing_near(t, q + int2(1, 0), last, n);
    float3 u = facing_near(t, q - int2(0, 1), last, n), d = facing_near(t, q + int2(0, 1), last, n);
    dx = (r - l) * 0.5;
    dy = (d - u) * 0.5;
    float3 x = r + l - 2.0 * n, y = d + u - 2.0 * n;
    return max(max(dot(dx, dx) - dot(x, x) / 12.0, dot(dy, dy) - dot(y, y) / 12.0), 0.0);
}
float luma(float3 c) { return dot(c, float3(0.2125, 0.7154, 0.0721)); }

void take(int slot, int2 r, int2 count, float2 size, float k) {
    float4 end = float4(0.0, 0.0, 0.0, -1.0), shine = 0.0;
    if (all(r >= 0) && all(r < count)) {
        uint ray = rays.Load(int3(r, 0));
        float3 c = light.Load(int3(r, 0)).rgb;
        uint sent = (ray >> 24) & 3u;
        Point p;
        // (No light is a ray without any: one that went down into the water.)
        if (ray != 0xffffffffu && (ray & 0x20000000u) == 0u && any(c != 0.0) && !any((asuint(c) & 0x7f800000u) == 0x7f800000u) &&
            point_at(r * 2 + int2(sent & 1u, sent >> 1), size, p)) {
            float far = reach.Load(int3(r, 0)).x;
            float3 to = p.at + unfold(ray) * (far > 0.0 && far < SKY ? far : SKY);
            c = max(c, 0.0);
            end = float4(to, float(sent));
            shine = float4(c / (1.0 + k * luma(c)), rare(p, to));
        }
    }
    ends[slot] = end;
    glow[slot] = shine;
}

[RootSignature(RS)]
[numthreads(8, 8, 1)]
void main(uint2 id : SV_DispatchThreadID, uint2 group : SV_GroupID, uint2 in_group : SV_GroupThreadID, uint index : SV_GroupIndex) {
    int2 q = int2(id);
    uint2 dims;
    faces.GetDimensions(dims.x, dims.y);
    float2 size = float2(dims);
    int2 last = int2(dims) - 1;
    Point p;
    bool water = point_at(q, size, p) && all(q <= last);
    if (index == 0u) water_here = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (water) InterlockedOr(water_here, 1u);
    GroupMemoryBarrierWithGroupSync();
    float2 scale = given != 0u ? float2(in_given, out_given) : asfloat(scales.Load2(0));
    float k = scale.x * down_by * exposure.Load(int3(0, 0, 0)).x;
    if (!(k > 0.0 && k < 1e30)) k = 0.0;
    uint2 count;
    rays.GetDimensions(count.x, count.y);
    int2 corner = int2(group) * 4 - SIDE;
    bool any_water = water_here != 0u;
    if (any_water) take(int(index), corner + int2(index % ROW, index / ROW), int2(count), size, k);
    if (any_water && index < uint(ALL - 64)) take(int(index) + 64, corner + int2((index + 64) % ROW, (index + 64) / ROW), int2(count), size, k);
    GroupMemoryBarrierWithGroupSync();
    if (!water) {
        if (all(q <= last)) keep[q] = 0.0;
        return;
    }
    float3 dx, dy;
    float rough = p.a * p.a, turns = bend(faces, q, last, p.n, dx, dy);
    p.a = sqrt(rough + turns);
    // Seen at a flat angle water changes faster down the picture than across.
    float flat_by = clamp(length(p.at) / max(abs(p.at.z), 1e-3), 1.0, 2.5);
    float2 shape = float2(1.0 / flat_by, flat_by) * -0.5;
    int2 middle = int2(in_group) / 2 + SIDE;
    float2 spot = float2(in_group & 1u) * 0.5 - 0.25;
    float4 close = 0.0, around = 0.0;
    float3 square = 0.0;
    [unroll] for (int y = -2; y <= 2; ++y)
        [unroll] for (int x = -3; x <= 3; ++x) {
            int at = (middle.y + y) * ROW + middle.x + x;
            float4 end = ends[at], shine = glow[at];
            if (end.w >= 0.0) {
                float2 off = float2(x, y) + float2(int(end.w) & 1, int(end.w) >> 1) * 0.5 - 0.25 - spot;
                float fit = min(shine.w / rare(p, end.xyz), 1.0), how_far = dot(off * off, shape);
                fit = fit * fit + 0.003;
                if (abs(y) < 2 && abs(x) < 3) close += float4(shine.rgb, 1.0) * fit * exp(how_far / 0.25);
                float w = fit * exp(how_far / 1.96);
                around += float4(shine.rgb, 1.0) * w;
                square += shine.rgb * shine.rgb * w;
            }
        }
    // Not one ray near: the title's light stays.
    if (!(around.a > 0.0)) {
        keep[q] = 0.0;
        return;
    }
    around.rgb /= around.a;
    float sure = close.a + 1e-4;
    float3 now = (close.rgb + around.rgb * 1e-4) / sure;
    if (afresh == 0u) {
        // Where this place stood in the picture before, then along the wave.
        float z = dot(p.at, ahead_axis.xyz) / dot(ahead_axis.xyz, ahead_axis.xyz);
        float4 place = float4(((float2(q) + 0.5) / size * 2.0 - 1.0) * float2(1.0, -1.0) * lens.xy * z, z, 1.0);
        float2 was = (float2(dot(then_x, place), dot(then_y, place)) / dot(then_z, place) * float2(0.5, -0.5) + 0.5) * size - 0.5;
        int2 r = int2(round(was));
        float3 n = facing_near(faced, r, last, p.n), ax, ay;
        bend(faced, r, last, n, ax, ay);
        float3 miss = p.n - n;
        float slack0 = rough + 1e-7;
        float a = dot(ax, ax) + slack0, b = dot(ax, ay), c = dot(ay, ay) + slack0;
        float2 to = float2(dot(ax, miss), dot(ay, miss));
        float2 step = float2(c * to.x - b * to.y, a * to.y - b * to.x) / (a * c - b * b);
        was = float2(r) + step * min(6.0 / max(length(step), 1e-6), 1.0);
        int2 base = int2(floor(was));
        float2 part = was - float2(base);
        float slack = max(rough * 0.25 + turns, 1e-6);
        float4 old = 0.0;
        float total = 0.0, alike = 0.0;
        [unroll] for (int i = 0; i < 4; ++i) {
            int2 next = int2(i & 1, i >> 1), from = base + next;
            if (all(from >= 0) && all(from <= last)) {
                float4 then = kept.Load(int3(from, 0));
                if (then.a > 0.0) {
                    float3 turned = facing(faced.Load(int3(from, 0))) - p.n;
                    float2 part_of = float2(next.x ? part.x : 1.0 - part.x, next.y ? part.y : 1.0 - part.y);
                    float same = exp(-dot(turned, turned) / slack), w = (same + 1e-4) * part_of.x * part_of.y;
                    old += float4(then.rgb / (1.0 + k * luma(then.rgb)), then.a) * w;
                    total += w;
                    alike = max(alike, same);
                }
            }
        }
        if (total > 0.0) {
            old /= total;
            float3 loose = 2.0 * sqrt(max(square / around.a - around.rgb * around.rgb, 0.0)) + 0.1 * around.rgb;
            float trust = min(old.a, 6.0) * alike;
            now = (clamp(old.rgb, around.rgb - loose, around.rgb + loose) * trust + now * sure) / (trust + sure);
            sure += trust;
        }
    }
    float shown = scale.x * scale.y;
    if (!(shown > 0.0 && shown < 1e30)) shown = 1.0;
    float3 c1 = now / max(1.0 - k * luma(now), 0.001);
    keep[q] = float4(min(c1, 65504.0), sure);
    lit[q] = shared_exponent(c1 * shown);
}
)hlsl";

// ---- the camera ----

using Axis = std::array<float, 3>;
float dot(const Axis& a, const Axis& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Axis cross(const Axis& a, const Axis& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

// Big beast's never changing stones of eye: 480 pebbles, matrices of 32-seed tallys.
constexpr size_t CAMERA_BYTES = 480;
using CameraWords = std::array<float, CAMERA_BYTES / 4>;
// Axes across, up and up trail, and half hide painting at distance of one.
struct Sight {
    std::array<Axis, 3> axes{};
    std::array<float, 2> half{};
};
struct Moved {
    Sight sight;  // Painting before
    Axis by{};    // How far eye dragged since
};
struct Camera {
    Sight sight;
    Axis at{};
    // Farness two of these thru distance, and head.
    std::array<float, 2> depth{};
    std::optional<Moved> before;
};

// Painting before, out of big beast's arrow grid from plant spied this sun to it (how far that painting shifted for
// tastes walked off out).
std::optional<Moved> picture_before(const float* m) {
    for (int i = 0; i < 16; ++i)
        if (!std::isfinite(m[i])) return std::nullopt;
    const auto column = [&](int i) { return Axis{m[i], m[i + 4], m[i + 8]}; };
    const Axis ahead = column(3);
    const float depth = m[15], unit = dot(ahead, ahead);
    if (!(std::abs(unit - 1.0f) < 0.01f)) return std::nullopt;
    std::array<Axis, 2> axis;
    std::array<float, 2> shift, square;
    for (int i = 0; i < 2; ++i) {
        axis[i] = column(i);
        const float skew = dot(axis[i], ahead) / unit;
        for (int k = 0; k < 3; ++k) axis[i][k] -= skew * ahead[k];
        shift[i] = m[12 + i] - skew * depth;
        square[i] = dot(axis[i], axis[i]);
    }
    if (!(square[0] > 0.0f && square[1] > 0.0f) ||
        std::abs(dot(axis[0], axis[1])) >= 0.01f * std::sqrt(square[0] * square[1]) || !(dot(cross(axis[1], axis[0]), ahead) > 0.0f))
        return std::nullopt;
    Moved out;
    out.sight.axes[2] = ahead;
    for (int k = 0; k < 3; ++k) out.by[k] = ahead[k] * depth;
    for (int i = 0; i < 2; ++i) {
        const float length = std::sqrt(square[i]);
        out.sight.half[i] = 1.0f / length;
        for (int k = 0; k < 3; ++k) {
            out.sight.axes[i][k] = axis[i][k] / length;
            out.by[k] += axis[i][k] * shift[i] / square[i];
        }
    }
    return out;
}

// Empty paw where tallys no eye's.
std::optional<Camera> camera_of(const CameraWords& w) {
    const float *const to_picture = &w[16], *const place = &w[48];
    Camera c;
    for (int i = 0; i < 3; ++i) {
        const float sign = i == 2 ? -1.0f : 1.0f;
        c.sight.axes[i] = {w[i] * sign, w[i + 4] * sign, w[i + 8] * sign};
    }
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            if (!(std::abs(dot(c.sight.axes[i], c.sight.axes[j]) - (i == j ? 1.0f : 0.0f)) < 1e-3f)) return std::nullopt;
    for (int i = 0; i < 16; ++i)
        if (!std::isfinite(to_picture[i])) return std::nullopt;
    for (int i = 0; i < 4; ++i)
        if (!std::isfinite(place[i])) return std::nullopt;
    if (!(to_picture[0] > 0.0f && to_picture[5] > 0.0f && to_picture[11] == -1.0f && to_picture[15] == 0.0f && to_picture[14] > 0.0f))
        return std::nullopt;
    c.sight.half = {1.0f / to_picture[0], 1.0f / to_picture[5]};
    c.at = {-place[0], -place[1], -place[2]};
    c.depth = {-to_picture[10], to_picture[14]};
    c.before = picture_before(&w[104]);
    return c;
}

// How painting of `last` spied from `now`: by big-beast own arrow grid if it of that painting. Empty paw where too
// much skin shed for glow.
std::optional<Moved> since(const Camera& now, const Camera& last) {
    const auto close = [](const Sight& a, const Sight& b, float angle, float size) {
        return dot(a.axes[2], b.axes[2]) > angle && dot(a.axes[1], b.axes[1]) > angle && std::abs(a.half[0] / b.half[0] - 1.0f) <= size &&
               std::abs(a.half[1] / b.half[1] - 1.0f) <= size;
    };
    Moved m;
    if (now.before && close(now.before->sight, last.sight, 0.9998f, 0.01f)) {
        m = *now.before;
    } else {
        m.sight = last.sight;
        for (int k = 0; k < 3; ++k) m.by[k] = now.at[k] - last.at[k];
    }
    if (!(dot(m.by, m.by) <= 400.0f) || !close(now.sight, m.sight, 0.94f, 0.25f)) return std::nullopt;
    return m;
}

// Chant's head 28 tallys; `afresh`: that rock no painting before.
std::array<float, 28> placed(const Camera& now, const Camera* last, bool& afresh) {
    const std::optional<Moved> before = last ? since(now, *last) : std::nullopt;
    afresh = !before;
    const Moved m = before ? *before : Moved{now.sight, {}};
    const Axis &across = now.sight.axes[0], &up = now.sight.axes[1], &ahead = now.sight.axes[2];
    std::array<float, 28> out{now.sight.half[0], now.sight.half[1], now.depth[0], now.depth[1]};
    for (int i = 0; i < 3; ++i) {
        const Axis& axis = m.sight.axes[i];
        const float scale = i < 2 ? m.sight.half[i] : 1.0f;
        out[4 + 4 * i] = dot(across, axis) / scale;
        out[5 + 4 * i] = dot(up, axis) / scale;
        out[6 + 4 * i] = dot(ahead, axis) / scale;
        out[7 + 4 * i] = dot(m.by, axis) / scale;
        const float length = i < 2 ? now.sight.half[i] : 1.0f;
        for (int k = 0; k < 3; ++k) out[16 + 4 * i + k] = now.sight.axes[i][k] * length;
    }
    return out;
}

// ---- the pass ----

// Stone table's grunt word on hide painting: big tribe's and weave it sniff in.
struct Shown {
    ID3D12Resource* texture = nullptr;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    uint32_t width = 0, height = 0;
};
Shown shown_at(const State& state, size_t slot, uint32_t at) {
    const auto view = state.table_view(true, slot, at * DWORDS);
    if (!view || (view->kind != descriptor::ViewKind::Shader && view->kind != descriptor::ViewKind::Unordered)) return {};
    const bool read = view->kind == descriptor::ViewKind::Shader;
    // (Of telling: weave, flat hide painting, largest bigness.)
    const bool told = view->flags & 1;
    if (told && (view->words[1] != 4 || view->words[read ? 3 : 2] != 0)) return {};
    const void* const r = reinterpret_cast<const void*>(uintptr_t(view->a));
    if (!resource::resource_is_resource(r)) return {};
    ID3D12Resource* const* host = resource::resource_host_resource(static_cast<const Object*>(r));
    if (!host || !*host) return {};
    const D3D12_RESOURCE_DESC d = (*host)->GetDesc();
    if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.DepthOrArraySize != 1 || d.SampleDesc.Count != 1) return {};
    return {*host, told ? DXGI_FORMAT(view->words[0]) : d.Format, uint32_t(d.Width), d.Height};
}

// `len` pebbles of big beast's never changing stones at `address`, as processor walked off them.
bool constants_at(uint64_t address, void* to, size_t len) {
    const auto from = mirror::pieces_readable_unwritten(address, mirror::PieceReader::Constants);
    return from && mirror::read_title(reinterpret_cast<const uint8_t*>(uintptr_t(*from)), static_cast<uint8_t*>(to), len);
}

struct Gear {
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> pass;
    std::mutex lock;
    std::array<Com<ID3D12Resource>, 2> kept;
    uint32_t width = 0, height = 0, makes = 0, turn = 0;
    uint64_t made_at = 0;
    bool refused = false;
    std::optional<Camera> last;
    uint64_t frame = 0;
    uint64_t runs = 0;
    std::unordered_map<const descriptor::HostHeap*, uint32_t> slots;
};

void bytes_into(void* ctx, const uint8_t* bytes, size_t len) {
    static_cast<std::vector<uint8_t>*>(ctx)->assign(bytes, bytes + len);
}

// Empty paw: not grunted for for, or big tribe spat at dance (howled out).
Gear* gear() {
    static Gear* const made = []() -> Gear* {
        ID3D12Device* device = resource::host_device();
        if (env("VICIOUS_CALM_WATER") != "1" || !device) return nullptr;
        std::vector<uint8_t> code;
        int32_t failed = 0;
        if (vicious_gpu_planes_compile(SOURCE.data(), SOURCE.size(), "main", "cs_5_1", bytes_into, &code, &failed) == 0)
            return nullptr;
        auto g = std::make_unique<Gear>();
        HRESULT hr = device->CreateRootSignature(0, code.data(), code.size(), IID_PPV_ARGS(g->root.put()));
        if (SUCCEEDED(hr)) {
            D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
            d.pRootSignature = g->root.get();
            d.CS = {code.data(), code.size()};
            hr = device->CreateComputePipelineState(&d, IID_PPV_ARGS(g->pass.put()));
        }
        if (FAILED(hr)) {
            logf(Level::Warn, TARGET, "calmer water: the host refused the pass, the water stays the title's error={}",
                 resource::resource_error_text(hr));
            return nullptr;
        }
        return g.release();
    }();
    return made;
}

bool pictures_for(Gear& g, ID3D12Device* device, uint32_t width, uint32_t height) {
    if (g.kept[0] && g.width == width && g.height == height) return true;
    // (Trails on their way clutch grey ones themselves.)
    g.kept = {};
    g.last.reset();
    // (Many hides deer quick: freeze. Mammoth long rest betwixt: tally from one one more sun. Told no by cave: no
    // stays no.)
    const uint64_t now = GetTickCount64();
    if (now - g.made_at > 5000) g.makes = 0;
    if (g.refused || g.makes >= MAKES) return false;
    g.made_at = now;
    if (++g.makes == MAKES)
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "calmer water: its size changed {} times in quick turn, it rests", MAKES));
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = width;
    d.Height = height;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.Format = KEPT;
    d.SampleDesc.Count = 1;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    std::array<Com<ID3D12Resource>, 2> made;
    for (auto& t : made) {
        const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON,
                                                           nullptr, IID_PPV_ARGS(t.put()));
        if (FAILED(hr)) {
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "calmer water: a texture of {}x{} was refused error={}", width,
                                   height, resource::resource_error_text(hr)));
            g.refused = true;
            return false;
        }
        vicious_gpu_hostmem_committed(POOL_PICTURES, &heap, t.get());
        resource::name_host(t.get(), [] { return std::string("the calmer water's own"); });
    }
    g.kept = std::move(made);
    g.width = width;
    g.height = height;
    return true;
}

}  // Namespace

// At tail of chant that brings wet's spear of lights to full belly painting, whose stone table still stands. Walks
// off trail's counting magic mood to hurled one more sun.
void State::calm_water(const HostList& list) {
    // (Ray Reconstruction wants the rays as they are.) (Asked is not done: look if other hunter really brought meat.)
    if (vicious_gpu_dlss_rays_age_ms() < 1000) return;
    Gear* const g = gear();
    if (!g || heaps[0] == 0) return;
    const auto stays = [](std::string_view why) {
        logf(Level::Warn, TARGET, "calmer water: {}, the water stays the title's", why);
    };
    const Shown rays = shown_at(*this, 1, RAYS_AT), reach = shown_at(*this, 1, FAR_AT), light = shown_at(*this, 1, LIGHT_AT),
                faces = shown_at(*this, 1, FACES_AT), faced = shown_at(*this, 1, FACED_AT), deep = shown_at(*this, 1, DEPTH_AT),
                lit = shown_at(*this, 1, LIT_AT), bright = shown_at(*this, 0, EXPOSURE_AT);
    const uint32_t width = lit.width, height = lit.height;
    const auto whole = [&](const Shown& s) { return s.texture && s.width == width && s.height == height; };
    const auto half = [&](const Shown& s) { return s.texture && s.width == width / 2 && s.height == height / 2; };
    if (!lit.texture || !bright.texture || !whole(faces) || !whole(faced) || !whole(deep) || !half(rays) || !half(reach) || !half(light)) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                               "calmer water: not the pictures looked for (written {}x{}, rays {}x{}, distances {}x{}, light {}x{}, water "
                               "{}x{} and {}x{}, depth {}x{}, exposure {}x{}), the water stays the title's",
                               width, height, rays.width, rays.height, reach.width, reach.height, light.width, light.height, faces.width,
                               faces.height, faced.width, faced.height, deep.width, deep.height, bright.width, bright.height));
        return;
    }
    if (rays.format != DXGI_FORMAT_R32_UINT || reach.format != DXGI_FORMAT_R16G16_FLOAT || light.format != DXGI_FORMAT_R11G11B10_FLOAT ||
        deep.format != DXGI_FORMAT_R32_FLOAT || lit.format != DXGI_FORMAT_R32_UINT) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "calmer water: other formats (rays {}, distances {}, light {}, depth {}, written {}), the water stays the title's",
                               uint32_t(rays.format), uint32_t(reach.format), uint32_t(light.format), uint32_t(deep.format), uint32_t(lit.format)));
        return;
    }
    const auto view_of_camera = table_view(true, 1, CAMERA_AT * DWORDS), view_of_frame = table_view(true, 0, FRAME_AT * DWORDS),
               view_of_scales = table_view(true, 0, SCALES_AT * DWORDS);
    CameraWords words_of_camera;
    float down_by = 0.0f;
    if (!view_of_camera || view_of_camera->kind != descriptor::ViewKind::Constant || view_of_camera->b < CAMERA_BYTES ||
        !constants_at(view_of_camera->a, words_of_camera.data(), CAMERA_BYTES) || !view_of_frame ||
        view_of_frame->kind != descriptor::ViewKind::Constant || view_of_frame->b < HELD_DOWN_AT + 4 ||
        !constants_at(view_of_frame->a + HELD_DOWN_AT, &down_by, 4)) {
        VICIOUS_DRAW_ONCE(stays("the camera's or the frame's numbers are not there"));
        return;
    }
    const std::optional<Camera> camera = camera_of(words_of_camera);
    if (!camera) {
        VICIOUS_DRAW_ONCE(stays("the camera's numbers are another kind"));
        return;
    }
    // By what glow scaled: scratched by fire spirit.
    mirror::ShadowRef scales;
    uint64_t scales_at = 0;
    if (view_of_scales)
        if (const auto range = descriptor::host_buffer_range(*view_of_scales); range && range->second >= 8 && range->first % 4 == 0)
            if ((scales = memo.find(range->first, 8, Asker::TableView))) scales_at = range->first;
    if (!scales) {
        VICIOUS_DRAW_ONCE(stays("by what light is scaled is not there"));
        return;
    }
    descriptor::HostHeap* const heap = descriptor::descriptor_heap(obj(heaps[0])).host();
    ID3D12Device* const device = resource::host_device();
    if (!heap || !device) return;

    const uint64_t frame = mirror::frame_current();
    Com<ID3D12Resource> before, after;
    uint32_t first = 0;
    std::array<uint32_t, WORDS> words{};
    {
        std::lock_guard hold(g->lock);
        if (!pictures_for(*g, device, width, height)) return;
        auto it = g->slots.find(heap);
        if (it == g->slots.end()) {
            const auto taken = heap->take_dynamic(PLACES);
            if (!taken) {
                VICIOUS_DRAW_ONCE(stays("no places free in the table's heap"));
                return;
            }
            it = g->slots.emplace(heap, *taken).first;
        }
        first = it->second + uint32_t(g->runs++ % KEPT_RUNS) * VIEWS;
        bool afresh = true;
        const bool follows = g->last && frame - g->frame <= 2;
        const std::array<float, 28> numbers = placed(*camera, follows ? &*g->last : nullptr, afresh);
        for (size_t i = 0; i < numbers.size(); ++i) {
            if (!std::isfinite(numbers[i])) return;
            words[i] = std::bit_cast<uint32_t>(numbers[i]);
        }
        words[28] = std::bit_cast<uint32_t>(down_by);
        words[29] = afresh;
        before = g->kept[g->turn];
        after = g->kept[g->turn ^ 1];
        g->turn ^= 1;
        g->last = camera;
        g->frame = frame;
    }
    const std::pair<ID3D12Resource*, DXGI_FORMAT> views[VIEWS] = {
        {rays.texture, rays.format},   {reach.texture, reach.format},       {light.texture, light.format}, {faces.texture, faces.format},
        {deep.texture, deep.format}, {bright.texture, bright.format}, {before.get(), KEPT},          {faced.texture, faced.format},
        {after.get(), KEPT},           {lit.texture, lit.format}};
    for (uint32_t k = 0; k < VIEWS; k++) {
        const auto [texture, format] = views[k];
        list.keep(texture);
        if (k < READS) {
            D3D12_SHADER_RESOURCE_VIEW_DESC v{};
            v.Format = format;
            v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            v.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(texture, &v, heap->cpu_at(first + k));
        } else {
            D3D12_UNORDERED_ACCESS_VIEW_DESC v{};
            v.Format = format;
            v.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
            device->CreateUnorderedAccessView(texture, nullptr, &v, heap->cpu_at(first + k));
        }
    }
    list.keep(scales->buffer.get());

    using namespace commands;
    // Big beast's chant scratched painting; ours scratches it one more sun. Hoarded ones rest in common way of lying,
    // that clutches their sniffs.
    const Texture to_write[3] = {
        barriers_layer_whole(lit.texture, {SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING}, {ACCESS_UNORDERED_ACCESS, ACCESS_UNORDERED_ACCESS},
                             {LAYOUT_UNORDERED_ACCESS, LAYOUT_UNORDERED_ACCESS}, 0),
        barriers_layer_whole(before.get(), {SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING}, {ACCESS_COMMON, ACCESS_SHADER_RESOURCE},
                             {LAYOUT_COMMON, LAYOUT_SHADER_RESOURCE}, 0),
        barriers_layer_whole(after.get(), {SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING}, {ACCESS_COMMON, ACCESS_UNORDERED_ACCESS},
                             {LAYOUT_COMMON, LAYOUT_UNORDERED_ACCESS}, 0)};
    const Texture back[2] = {
        barriers_layer_whole(before.get(), {SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING}, {ACCESS_SHADER_RESOURCE, ACCESS_COMMON},
                             {LAYOUT_SHADER_RESOURCE, LAYOUT_COMMON}, 0),
        barriers_layer_whole(after.get(), {SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING}, {ACCESS_UNORDERED_ACCESS, ACCESS_COMMON},
                             {LAYOUT_UNORDERED_ACCESS, LAYOUT_COMMON}, 0)};
    ID3D12GraphicsCommandList* const l = list.list;
    barriers_record_layer(l, nullptr, 0, to_write, 3);
    l->SetComputeRootSignature(g->root.get());
    pipeline::set_ours(l, g->pass.get());
    l->SetComputeRoot32BitConstants(0, WORDS, words.data(), 0);
    l->SetComputeRootDescriptorTable(1, D3D12_GPU_DESCRIPTOR_HANDLE{heap->gpu_handle(first)});
    l->SetComputeRootShaderResourceView(2, scales->gpu(scales_at));
    l->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    barriers_record_layer(l, nullptr, 0, back, 2);
    host_pipeline = 0;
    host_roots[1] = 0;
    static std::atomic<bool> said{false};
    if (!said.exchange(true, std::memory_order_relaxed))
        logf(Level::Info, SAID, "calmer water: what water mirrors gathered size={}x{}", width, height);
}

}  // Namespace vicious::gpu::draw
