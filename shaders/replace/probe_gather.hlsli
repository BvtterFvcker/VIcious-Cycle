// The bounced light of a pixel, gathered from the light probes laid over the screen: up to four probes near it by a
// weighted draw, their diffuse light along the pixel's bent normal, the sky's share, and for the pixels that ask for
// it the probes' reflected light in one or two lobes. One group is half of an 8 x 8 block, or of the checkered pixels
// of an 8 x 16 one, of a 16 x 16 tile from the title's list.
// - 2dc364df5d3278b8.compute.hlsl: the surfaces that stop light (the first tile list).
// - 940c2635dc1312f4.compute.hlsl, with GATHER_SEE_THROUGH: those that let some of it through (the second list),
//   which add the light from behind them.
//
// Bindings, those of the translation: the user data's 8 dwords (dword 4 and 5 the tables, 6 the first group of this
// part of the dispatch), the table lists (t252), the views' shifts (t253), samplers s0 and s1.

#include "gi_common.hlsli"

static const float INV_PI = 0.318309873f;
#ifdef GATHER_SEE_THROUGH
static const float THREE_BY_PI = 0.954929531f;
#endif

float3 normal_of_bytes(uint w)
{
    return normalize(mad(0.00784313772f, float3(w & 255u, (w >> 8u) & 255u, (w >> 16u) & 255u), -1.0f));
}

// The camera: how depth becomes distance, the ray through a place of the picture, the picture's size.
struct Camera
{
    float2 depth;
    float3 row0, row1, row2;
    float4 size;   // width, height, one over each
};

float3 ray_at(Camera cam, float2 ndc)
{
    return float3(mad(cam.row0.x, ndc.x, mad(cam.row0.y, ndc.y, cam.row0.z)),
        mad(cam.row1.x, ndc.x, mad(cam.row1.y, ndc.y, cam.row1.z)),
        mad(cam.row2.x, ndc.x, mad(cam.row2.y, ndc.y, cam.row2.z)));
}

float2 ndc_of_pixel(Camera cam, uint2 p)
{
    return float2(mad(cam.size.z + cam.size.z, (float)p.x + 0.5f, -1.0f),
        mad(-(cam.size.w + cam.size.w), (float)p.y + 0.5f, 1.0f));
}

float distance_of(Camera cam, float depth) { return cam.depth.x / ((cam.depth.y + 1.0f) - depth); }

float draw_of(uint seed)
{
    uint h = seed & 16777215u;
    h = h * 12616645u + 1013904223u;
    h ^= (h >> 12u);
    h = (h & 16777215u) * 12616645u + 1289706101u;
    h ^= (h >> 12u);
    h = (h & 16777215u) * 12616645u + 1640531513u;
    h = (h & 16777215u) ^ (h >> 12u);
    return (float)h * 5.96046448e-08f;
}

float half_at(uint w, uint shift) { return f16tof32(w >> shift); }

// A probe's light along the nine sums of `b` (the first four, then the next five): 27 half floats.
float3 probe_light(ByteAddressBuffer lights, uint base, int probe, float4 b0, float4 b1, float b2)
{
    const uint at = asuint(probe) * 56u;
    const uint4 u0 = lights.Load4(raw_at(base, at));
    const uint4 u1 = lights.Load4(raw_at(base, at + 16u));
    const uint4 u2 = lights.Load4(raw_at(base, at + 32u));
    const uint2 u3 = lights.Load2(raw_at(base, at + 48u));
    float3 sum = float3(half_at(u0.x, 0u), half_at(u0.x, 16u), half_at(u0.y, 0u)) * b0.x;
    sum = mad(float3(half_at(u0.y, 16u), half_at(u0.w, 16u), half_at(u1.y, 16u)), b0.y, sum);
    sum = mad(float3(half_at(u0.z, 0u), half_at(u0.z, 16u), half_at(u0.w, 0u)), b0.z, sum);
    sum = mad(float3(half_at(u1.x, 0u), half_at(u1.x, 16u), half_at(u1.y, 0u)), b0.w, sum);
    sum = mad(float3(half_at(u1.z, 0u), half_at(u1.z, 16u), half_at(u1.w, 0u)), b1.x, sum);
    sum = mad(float3(half_at(u2.x, 0u), half_at(u2.x, 16u), half_at(u2.y, 0u)), b1.y, sum);
    sum = mad(float3(half_at(u2.z, 0u), half_at(u2.z, 16u), half_at(u2.w, 0u)), b1.z, sum);
    sum = mad(float3(half_at(u1.w, 16u), half_at(u2.y, 16u), half_at(u2.w, 16u)), b1.w, sum);
    return mad(float3(half_at(u3.x, 0u), half_at(u3.x, 16u), half_at(u3.y, 0u)), b2, sum);
}

[WaveSize(32)]
[numthreads(8, 4, 1)]
void main(uint3 gid : SV_GroupID, uint3 gtid : SV_GroupThreadID)
{
    const uint group = gid.x + ud[1].z;
    const uint t0 = table_at(ud[1].x);
    const uint t1 = table_at(ud[1].y);

    // The pixel, from the tile list.
    const uint4 views_000 = table_lists.Load4(t1);          // +0 the probes' small colours, +32 tiles, +96 camera
    const uint3 views_512 = table_lists.Load3(t1 + 64u);    // +512 half-size target, +544 camera's place, +576 pass
    uint pass_at;
    const ByteAddressBuffer pass = open_constants(views_512.z, pass_at);
    const uint4 pass_496 = pass.Load4(constant_at(pass_at, 496u));
    const int layers = asint(pass_496.y);
    const bool checkered = pass_496.z != 0u;

    uint camera_at;
    const ByteAddressBuffer camera = open_raw(views_000.w, camera_at);
    Camera cam;
    cam.size = asfloat(camera.Load4(raw_at(camera_at, 68u)));

    uint tile = group >> (checkered ? 2u : 3u);
#ifdef GATHER_SEE_THROUGH
    tile += (((uint)cam.size.x + 15u) >> 4u) * (((uint)cam.size.y + 15u) >> 4u);
#endif
    const uint corner = WaveReadLaneFirst(asuint(elements(views_000.y)[min(tile, LAST_ELEMENT)].x));
    const uint2 local = uint2(((group << 3u) & 8u) + gtid.x, ((group & (checkered ? 2u : 6u)) << 1u) + gtid.y);
    const uint2 pix = uint2(corner & 65535u, corner >> 16u)
        + uint2(local.x, checkered ? ((corner + local.x) & 1u) + (local.y << 1u) : local.y);

    const float4 screen = asfloat(pass.Load4(constant_at(pass_at, 16u)));
    if (((float)pix.x > screen.x - 1.0f) | ((float)pix.y > screen.y - 1.0f)) return;

    // No light for the sky, nor for a tile the mask leaves out.
    uint title_at;
    const ByteAddressBuffer title = open_constants(word_at(t0, 3936u), title_at);
    const Texture2D<float4> depths = picture(word_at(t0, 2752u));
    const uint2 pass_40 = pass.Load2(constant_at(pass_at, 40u));   // the frame's number, packed targets or not
    const float depth = depths.Load(int3(pix, 0)).x;
    const uint2 views_1792 = table_lists.Load3(t0 + 224u).xz;      // +1792 tile mask, +1856 material
    uint left_out = 0u;
    [branch]
    if (all(title.Load2(constant_at(title_at, 2520u)) != 0u))
        left_out = asuint(picture(views_1792.x).Load(int3(pix >> 4u, 0)).x);
    const uint4 views_384 = table_lists.Load4(t1 + 48u);   // +384, +416 reflected light, +448, +480 diffuse light
    if ((depth == 0.0f) | (left_out != 0u))
    {
        RWTexture2D<float4> cleared = target(pass_40.y != 0u ? views_384.w : views_384.z);
        cleared[pix] = 0.0f;
        return;
    }

    // The surface: its place along the ray, its normal.
    const float4 cam_8 = asfloat(camera.Load4(raw_at(camera_at, 8u)));
    const float4 cam_24 = asfloat(camera.Load4(raw_at(camera_at, 24u)));
    const float3 cam_40 = asfloat(camera.Load3(raw_at(camera_at, 40u)));
    cam.depth = cam_8.xy;
    cam.row0 = float3(cam_8.zw, cam_24.x);
    cam.row1 = cam_24.yzw;
    cam.row2 = cam_40;

    const float2 whole_f = cam.size.xy * saturate((float2(pix) + 0.5f) * screen.zw);
    const uint2 whole = uint2(whole_f);
    const bool other_depth = (pass.Load(constant_at(pass_at, 324u)) & 1u) != 0u;
    const uint2 views_2944 = table_lists.Load3(t0 + 368u).xz;   // +2944 sky, +3008 the other depth
#ifdef GATHER_SEE_THROUGH
    const uint2 views_128 = table_lists.Load2(t1 + 16u);        // +128 light from behind, +160 normal and roughness
#else
    const uint2 views_128 = uint2(0u, word_at(t1, 160u));
#endif
    const float4 shape = picture(views_128.y).Load(int3(pix, 0));
    const uint2 views_1472 = table_lists.Load3(t0 + 184u).xz;   // +1472 the probes' age, +1536 noise
    const uint noise = asuint(elements(views_1472.y)[(pix.x & 127u) | ((pix.y << 7u) & 16256u)
        | ((pass_40.x << 14u) & 114688u)].x);
    float whole_depth = depth;
    [branch]
    if (other_depth) whole_depth = abs(picture(views_2944.y).Load(int3(whole, 0)).x);
    else if (any(whole != pix)) whole_depth = depths.Load(int3(whole, 0)).x;

    const float3 ray = ray_at(cam, ndc_of_pixel(cam, whole));
    const float far = distance_of(cam, whole_depth);
    const float inv_far = 1.0f / far;
    const float3 place = ray * far;
    const float3 N = stored_normal(shape.xyz);
    const float plane = -dot(place, N);

    // The pixel's place on the probes' grid, shaken less where the shaken place is off the surface's plane.
    uint gi_at;
    const uint2 views_896 = table_lists.Load4(t0 + 112u).xw;    // +896 light's settings, +992 the world's
    const ByteAddressBuffer gi = open_raw(views_896.x, gi_at);
    const uint3 grid = gi.Load3(raw_at(gi_at, 1796u));          // cells across, cells down, pixels a cell
    const float cell_pixels = (float)grid.z;
    const float2 shake = (((float2(noise & 255u, (noise >> 8u) & 255u) + 0.5f) * 0.00390625f) * 2.0f - 1.0f)
        * asfloat(pass.Load(constant_at(pass_at, 104u)));
    const uint2 shaken = uint2(mad(cell_pixels, shake, whole_f));
    const float shaken_depth = other_depth ? abs(picture(views_2944.y).Load(int3(shaken, 0)).x)
        : depths.Load(int3(shaken, 0)).x;
    const float3 shaken_place = ray_at(cam, ndc_of_pixel(cam, shaken)) * distance_of(cam, shaken_depth);
    const float off_plane = abs(dot(shaken_place, N) + plane) * inv_far;
    const float2 on_grid = mad(mad(exp2(-10000.0f * (off_plane * off_plane)), 0.75f, 0.25f), shake,
        whole_f / cell_pixels);

    // The draw: the four cells round the place, then its own neighbours across and down while nothing has weight.
    // A cell's probes lie a whole grid apart, one for each layer of depth, the last without the top bit of its
    // first word. `slots` fill from the front, the least weight gives way; `nearest` is the best probe without
    // regard to weight.
    uint probes_at;
    const uint2 views_1056 = table_lists.Load3(t0 + 132u).xz;   // +1056 the probes' light, +1120 the probes
    const ByteAddressBuffer probes = open_raw(views_1056.y, probes_at);
    const uint seed = asuint(((float)((noise >> 16u) & 255u) + 0.5f) * 0.00390625f);
    int4 slots = -1;
    float4 weights = 0.0f;
    float least = 0.0f;
    float weight_sum = 0.0f;
    int drawn = -1;
    int nearest = -1;
    float nearest_score = 0.0f;
    [branch]
    if (layers > 0)
    {
        const uint2 last_cell = grid.xy - 1u;
        const uint layer_step = grid.x * grid.y;
        const float2 cells = float2(grid.xy);
        const float inv_safe = 1.0f / max(9.99999975e-06f, far);
        [loop]
        for (uint cell = 0u; ; ++cell)
        {
            int2 at;
            if (cell < 4u)
            {
                at = int2(on_grid - 0.5f) + int2(cell >> 1u, cell & 1u);
            }
            else
            {
                const float2 side = (0.5f - on_grid) + floor(on_grid);
                at = int2(on_grid);
                if (cell == 4u) at.x += side.x < 0.0f ? -1 : (side.x > 0.0f ? 1 : 0);
                else at.y += side.y < 0.0f ? -1 : (side.y > 0.0f ? 1 : 0);
            }
            uint probe = (uint)clamp(at.y, 0, (int)last_cell.y) * grid.x + (uint)clamp(at.x, 0, (int)last_cell.x);
            int left = layers;
            [loop]
            do
            {
                const uint3 record = probes.Load3(raw_at(probes_at, probe * 12u));
                const float probe_far = asfloat(record.y);
                if (probe_far < 0.0f) break;

                const float apart = abs(probe_far - far);
                const float near = saturate(mad(-1.33333337f, apart * inv_safe, 1.0f));
                // Too far for a weight, and too far to be the nearest however it is turned (a score is at most
                // 1.00001 / (apart + 1)): the next one.
                if ((near > 0.0f) | !(nearest_score * (apart + 1.0f) >= 1.00002f))
                {
                    const float facing = max(0.0f, dot(normal_of_bytes(record.z), N));
                    const float score = max(0.5f, facing) / (apart + 1.0f);
                    if (score > nearest_score)
                    {
                        nearest_score = score;
                        nearest = (int)probe;
                    }
                    if ((near > 0.0f) & (facing > 0.0f))
                    {
                        const float2 uv = (float2(record.x & 8191u, (record.x >> 13u) & 8191u) + 0.5f) * cam.size.zw;
                        const float3 probe_place = ray_at(cam, float2(mad(uv.x, 2.0f, -1.0f), mad(uv.y, -2.0f, 1.0f)))
                            * probe_far;
                        const float off = abs(dot(probe_place, N) + plane) * inv_far;
                        // From here on exp2(-500000 * off * off) is 0.
                        if (off * off < 0.0003f)
                        {
                            const float2 aside = mad(cells, uv, -on_grid);
                            const float weight = ((facing * facing) * exp2(-2.88539004f * dot(aside, aside)))
                                * exp2(-500000.0f * (off * off)) * near;
                            if (weight > 0.0f)
                            {
                                weight_sum += weight;
                                const float u = draw_of(probe + seed);
                                if (u < weight / weight_sum) drawn = (int)probe;
                                if (exp2(log2(u) / weight) > least)
                                {
                                    const uint slot = weights.x == least ? 0u : (weights.y == least ? 1u
                                        : (weights.z == least ? 2u : 3u));
                                    const bool4 here = uint4(0u, 1u, 2u, 3u) == slot;
                                    slots = select(here, (int)probe, slots);
                                    weights = select(here, weight, weights);
                                    least = min(min(weights.x, weights.y), min(weights.z, weights.w));
                                }
                            }
                        }
                    }
                }
                left = (left - 1) & (asint(record.x) >> 31);
                probe += layer_step;
            }
            while (left > 0);
            if ((cell == 5u) | ((cell >= 3u) & (weight_sum != 0.0f))) break;
        }
    }
    const int chosen = drawn != -1 ? drawn : nearest;
    const uint chosen_at = min(asuint(chosen), LAST_ELEMENT);

    // The chosen probe's record, and where a pixel of the half-size picture begins its small colour, the first part
    // moved by how far the pixel lies from the probe.
    const uint2 views_256 = table_lists.Load2(t1 + 32u);   // +256 which reflections, +320 their normal, +352 state
    const uint lobes = (asuint(picture(views_256.x).Load(int3(pix, 0)).y) >> 2u) & 3u;
    const bool even = ((pix.x | pix.y) & 1u) == 0u;
    uint3 record = 0u;
    [branch]
    if (even | (lobes != 0u)) record = probes.Load3(raw_at(probes_at, asuint(chosen) * 12u));
    [branch]
    if (even)
    {
        const float2 ndc = ndc_of_pixel(cam, uint2(record.x & 8191u, (record.x >> 13u) & 8191u));
        const float ahead = mad(-mad(cam.row2.x, ndc.x, mad(cam.row2.y, ndc.y, cam.row2.z)), asfloat(record.y),
            place.z);
        const float range = asfloat(title.Load(constant_at(title_at, 2764u)));
        const uint small = asuint(elements(views_000.x)[chosen_at].x);
        const float first = saturate(mad(range, saturate((float)(small & 63u) * 0.0158730168f), ahead) / range);
        // The two 5-bit parts through a fraction and back: 17, 21, 25 and 29 come out one lower.
        const uint lower = small & (small >> 4u) & ~(small >> 1u) & 0x0840u;
        RWTexture2D<float4> half_size = target(views_512.x);
        half_size[pix >> 1u] = asfloat((uint)(63.0f * first) | ((small & 0xffc0u) - lower)).xxxx;
    }

    // What the surface is made of.
    const uint material = asuint(picture(views_1792.y).Load(int3(whole, 0)).y);
    const bool leaf = ((material >> 3u) & 1u) != 0u;
    uint world_at;
    const ByteAddressBuffer world = open_raw(views_896.y, world_at);
#ifdef GATHER_SEE_THROUGH
    // Whether the material lets light through (kinds 5, 7, 18, 19, 20, 27 and 28 always, 2, 3, 4, 11 and 12 where it
    // has a thickness), how thick it is and what is left of the light behind it.
    bool through = false;
    float thick = 0.0f;
    float3 through_tint = 0.0f;
    if (((material & 3u) != 1u) & ((material & 7u) != 4u))
    {
        const uint kind = ((uint)(255.0f * picture(word_at(t0, 2240u)).Load(int3(whole, 0)).w)) & 31u;
        const float given = picture(word_at(t0, 2496u)).Load(int3(whole, 0)).w;
        [branch]
        if (kind == 19u)
        {
            through = true;
            thick = given;
            const float2 extra = picture(word_at(t0, 3616u)).Load(int3(whole, 0)).zw;
            const uint which = ((uint)(255.0f * extra.y) << 8u) + (uint)(255.0f * extra.x);
            const uint2 profiles = world.Load2(raw_at(world_at, 1504u));
            uint skins_at;
            const ByteAddressBuffer skins = open_raw(word_at(t0, 1632u), skins_at);
            const uint profile = (which > 32767u ? profiles.x : profiles.y) * 48u;
            const float3 spread = asfloat(skins.Load3(raw_at(skins_at, profile + 16u))) * 0.00100000005f;
            if (any(spread > 0.0f))
            {
                const float3 depths_of = asfloat(skins.Load3(raw_at(skins_at, profile + 36u)));
                const float d = lerp(depths_of.y, depths_of.z, power(1.0f - thick, depths_of.x));
                const float3 e = exp2((-0.48089835f * d) / max(9.99999975e-05f, spread));
                through_tint = (0.25f * e * mad(e, e, 3.0f)) * THREE_BY_PI;
            }
        }
        else
        {
            const uint bit = 1u << kind;
            through = ((bit & 0x181400A0u) != 0u) | (((bit & 0x0000181Cu) != 0u) & (given > 0.0f));
            if (through & ((kind == 5u) | (kind == 27u) | (given > 0.0f)))
            {
                const float open_share = 1.0f - picture(word_at(t0, 3040u)).Load(int3(whole, 0)).y;
                const float t = kind == 27u ? (float)(((uint)(255.0f * given) >> 4u) & 15u) * 0.0666666701f : given;
                thick = saturate(open_share * t);
                const float spread = 0.200000003f * thick;
                if (spread > 0.0f)
                {
                    const float a = saturate(thick + thick);
                    const float e = exp2(mad(a * a, 0.0913706869f, -0.0961796716f) / max(9.99999975e-05f, spread));
                    through_tint = ((0.25f * e * mad(e, e, 3.0f)) * THREE_BY_PI).xxx;
                }
            }
        }
    }

    // The light from behind: the kept probes' by their weights, or the chosen one's.
    float3 from_behind = 0.0f;
    [branch]
    if (through & any(through_tint > 0.0f))
    {
        const Buffer<float4> behind = elements(views_128.x);
        int4 rest = slots;
        float4 rest_weights = weights;
        float behind_sum = 0.0f;
        [loop]
        for (;;)
        {
            const bool kept = rest_weights.x > 0.0f;
            if (!kept & (behind_sum > 0.0f))
            {
                from_behind /= behind_sum;
                break;
            }
            const float3 c = unpack_shared_exponent(asuint(behind[min(asuint(kept ? rest.x : chosen), LAST_ELEMENT)].x));
            if (!kept)
            {
                from_behind = c;
                break;
            }
            from_behind = mad(c, rest_weights.x, from_behind);
            behind_sum += rest_weights.x;
            rest = int4(rest.yzw, -1);
            rest_weights = float4(rest_weights.yzw, 0.0f);
        }
        from_behind *= through_tint;
    }
#endif

    // The bent normal, from the pixel and its four neighbours, and how open the surface is along it.
    const Texture2D<float4> bents = picture(word_at(t0, 3200u));
    const float3 bent_r = mad(bents.Load(int3(pix.x + 1u, pix.y, 0)).xyz, 2.0f, -1.0f);
    const float3 bent_l = mad(bents.Load(int3(pix.x - 1u, pix.y, 0)).xyz, 2.0f, -1.0f);
    const float3 bent_d = mad(bents.Load(int3(pix.x, pix.y + 1u, 0)).xyz, 2.0f, -1.0f);
    const float3 bent_u = mad(bents.Load(int3(pix.x, pix.y - 1u, 0)).xyz, 2.0f, -1.0f);
    const float3 bent_c = mad(bents.Load(int3(pix, 0)).xyz, 2.0f, -1.0f);
    const float w_r = dot(bent_r, N) > 0.0f ? 0.800000012f : 0.0f;
    const float w_l = dot(bent_l, N) > 0.0f ? 0.800000012f : 0.0f;
    const float w_d = dot(bent_d, N) > 0.0f ? 0.800000012f : 0.0f;
    const float w_u = dot(bent_u, N) > 0.0f ? 0.800000012f : 0.0f;
    const float inv_w = 1.0f / (1.0f + w_r + w_l + w_d + w_u);
    const float3 bent_mean = (bent_c + w_r * bent_r + w_l * bent_l + w_d * bent_d + w_u * bent_u) * inv_w;
    const float mean_length = (length(bent_c) + w_r * length(bent_r) + w_l * length(bent_l) + w_d * length(bent_d)
        + w_u * length(bent_u)) * inv_w;
    const float3 bent = direction(bent_mean, 0.0f) * mean_length;
    const float bent_length = length(bent);

    uint view_at;
    const ByteAddressBuffer view = open_constants(views_512.y, view_at);
    float3 along = N;
    float open = bent_length;
    float cone = -1.0f;
    if (bent_length < 1.0f)
    {
        const float3 pass_216 = asfloat(pass.Load3(constant_at(pass_at, 220u)));   // the weight, two powers
        const float t = saturate(0.0500000007f * asfloat(view.Load(constant_at(view_at, 84u))) * cam.size.y * inv_far);
        open = power(bent_length, lerp(pass_216.y, leaf ? pass_216.z : asfloat(pass_496.w), t));
        float share = pass_216.x;
#ifdef GATHER_SEE_THROUGH
        if (through) share = lerp(share, asfloat(pass.Load(constant_at(pass_at, 248u))), saturate(thick + thick));
#endif
        const float blend = mad(share, open - 1.0f, 1.0f);
        cone = saturate(1.0f - blend);
        if (blend > 0.0f) along = direction(lerp(open > 0.0f ? bent / open : 0.0f, N, blend), N);
    }

    // The probes' diffuse light over that cone: the kept ones' mean, squeezed above 1, or the chosen one's. A probe
    // whose sums are no number is left out: it would count as a black one.
    const float c2 = cone * cone;
    const float s2 = 1.0f - c2;
    const float z1 = 0.488602519f * mad(-c2, cone, 1.0f);
    const float z2 = mad(3.0f, mad(-c2, c2, 1.0f), -2.0f * s2);
    const float4 b0 = float4(0.886227012f * s2, (2.09439516f * along) * z1);
    const float4 b1 = float4((0.858085513f * along.x * along.z) * z2, (0.858085513f * along.y * along.z) * z2,
        (0.858085513f * along.x * along.y) * z2, (0.429042757f * (along.x * along.x - along.y * along.y)) * z2);
    const float b2 = mad(along.z * along.z, 0.743123889f, -0.247707963f) * z2;

    uint lights_at;
    const ByteAddressBuffer lights = open_raw(views_1056.x, lights_at);
    float3 gathered = 0.0f;
    float light_sum = 0.0f;
    [loop]
    for (;;)
    {
        const bool kept = weights.x > 0.0f;
        if (!kept)
        {
            if (light_sum > 0.0f)
            {
                const float3 mean = gathered / light_sum;
                gathered = select(mean > 1.0f, mean * mean, mean);
                break;
            }
            if (chosen < 0) break;
        }
        const float3 sum = probe_light(lights, lights_at, kept ? slots.x : chosen, b0, b1, b2);
        const float3 rgb = max(0.0f, sum);
        if (!kept)
        {
            gathered = known(rgb);
            break;
        }
        if (finite(sum))
        {
            gathered = mad(select(rgb > 1.0f, sqrt(rgb), rgb), weights.x, gathered);
            light_sum += weights.x;
        }
        slots = int4(slots.yzw, -1);
        weights = float4(weights.yzw, 0.0f);
    }

    uint exposure_at;
    const ByteAddressBuffer exposures = open_raw(word_at(t0, 736u), exposure_at);
    const float2 exposure = asfloat(exposures.Load2(raw_at(exposure_at, 0u)));
    float3 diffuse = (gathered * INV_PI) * exposure.x;
#ifdef GATHER_SEE_THROUGH
    diffuse = mad(from_behind, exposure.x, diffuse);
#endif

    // The far light and the sky.
    const float4 pass_416 = asfloat(pass.Load4(constant_at(pass_at, 416u)));
    const float faded = lerp(saturate(mad(far, pass_416.x, pass_416.y)), saturate(mad(far, pass_416.z, pass_416.w)),
        asfloat(pass.Load(constant_at(pass_at, 472u))));
    diffuse = mad(asfloat(gi.Load3(raw_at(gi_at, 2016u))), leaf ? faded : 0.0f, diffuse);

    const float3 on_world = place - asfloat(view.Load3(constant_at(view_at, 192u)));
    const float sky_weight = asfloat(gi.Load(raw_at(gi_at, 1860u)));
    if (sky_weight > 0.0f)
    {
        const float2 heights = asfloat(pass.Load2(constant_at(pass_at, 432u)));
        const float high = power(saturate(mad(on_world.z, heights.x, heights.y)),
            asfloat(gi.Load(raw_at(gi_at, 1868u))));
        const float level = asfloat(title.Load(constant_at(title_at, 2220u))) * saturate(1.0f - high);
        const float4 to_uv = asfloat(title.Load4(constant_at(title_at, 2224u)));
        const float3 sky = picture(views_2944.x).SampleLevel(s1, mad(to_uv.zw, on_world.xy, to_uv.xy), level).xyz;
        const float4 circle = asfloat(title.Load4(constant_at(title_at, 2256u)));
        const float3 more = asfloat(title.Load3(constant_at(title_at, 2884u)));
        const float3 tint = asfloat(world.Load3(raw_at(world_at, 1276u)));
        const float turned = 0.100000001f - N.z;
        const float up = mad(saturate(1.0f - turned), high, saturate(turned));
        float rim = 1.0f;
        if (circle.z != -1.0f)
        {
            const float t = saturate(mad(circle.z, length(on_world.xy - circle.xy), -circle.w) / (1.0f - circle.w));
            rim = mad(t * t, mad(-2.0f, t, 3.0f), 9.99999975e-05f);
        }
        diffuse = mad((mad(sky, sky_weight * (faded * open), more) * tint) * up, rim, diffuse);
    }

    // The ground's tint by height and distance.
    const float3 world_1756 = asfloat(world.Load3(raw_at(world_at, 1756u)));   // the top, two scales
    const float bottom = asfloat(world.Load(raw_at(world_at, 1744u)));
    const float2 ground_uv = mad(world_1756.yz, on_world.xy, asfloat(world.Load2(raw_at(world_at, 1772u))));
    const float ground = picture(word_at(t0, 1664u)).SampleLevel(s0, ground_uv, 0.0f).x;
    const float cover = picture(word_at(t0, 3424u)).SampleLevel(s0, ground_uv, 0.0f).x;
    const float4 gi_1944 = asfloat(gi.Load4(raw_at(gi_at, 1944u)));   // two of the distance, the range, the strength
    const float4 gi_1960 = asfloat(gi.Load4(raw_at(gi_at, 1960u)));   // the near tint, the far one's red
    const float4 gi_1976 = asfloat(gi.Load4(raw_at(gi_at, 1976u)));   // the far tint's rest, -, the height's bias
    float inv_range = 1.0f / gi_1944.z;
    inv_range = isinf(inv_range) ? abs(inv_range) : inv_range;
    const float above = mad(-(world_1756.x - bottom), ground, on_world.z - bottom) - gi_1976.w;
    const float height = saturate(mad(-gi_1944.z, cover, above) * inv_range);
    const float away = max(0.0f, (leaf ? 0.0f : 1.0f) - saturate(mad(far, gi_1944.x, gi_1944.y)));
    const float3 ground_tint = lerp(1.0f, lerp(gi_1960.xyz, float3(gi_1960.w, gi_1976.xy), away),
        saturate(cover * gi_1944.w) * (1.0f - height));

    diffuse = light((diffuse * ground_tint) * exposure.y);
    if (pass_40.y != 0u)
    {
        RWTexture2D<float4> packed = target(views_384.w);
        packed[pix] = asfloat(pack_shared_exponent(diffuse)).xxxx;
    }
    else
    {
        RWTexture2D<float4> plain = target(views_384.z);
        plain[pix] = float4(diffuse, 0.0f);
    }

    // The pixel's state for the merge with the last frame: no probe found, the bent normal's lean, the probe's age.
    const uint2 views_320 = table_lists.Load2(t1 + 40u);
    const uint age = asuint(elements(views_1472.x)[chosen_at].y);
    const float fresh = power(mad(-0.00392156886f, (float)age, 1.0f), asfloat(pass.Load(constant_at(pass_at, 128u))));
    const float lean = saturate(1.17647052f * dot(along * bent_length, N));
    RWTexture2D<float4> state = target(views_320.y);
    state[pix] = float4(asfloat((weight_sum == 0.0f ? 128u : 0u) | ((uint)(7.0f * lean) << 4u) | (uint)(15.0f * fresh)),
        0.0f, 0.0f, 0.0f);

    // The probe's reflected light, from its square of directions in the atlas: the first lobe along the normal of the
    // reflections and dimmed by how closed the surface is, the second along the surface's own.
    if ((lobes & 1u) == 0u)
    {
        RWTexture2D<float4> none = target(views_384.x);
        none[pix] = 0.0f;
    }
    [branch]
    if (lobes != 0u)
    {
        const Texture2D<float4> atlas = picture(word_at(t0, 2528u));
        const float2 inv_atlas = asfloat(gi.Load2(raw_at(gi_at, 1812u)));
        const float level_scale = asfloat(pass.Load(constant_at(pass_at, 260u)));
        const float3 probe_n = normal_of_bytes(record.z);
        const float s = probe_n.z >= 0.0f ? 1.0f : -1.0f;
        const float inv_denom = 1.0f / (probe_n.z + s);
        const float a = probe_n.y * inv_denom;
        const float b = probe_n.x * inv_denom;
        const float ab = a * probe_n.x;
        const float3 basis_x = float3(mad(b, s * probe_n.x, -1.0f), s * ab, s * probe_n.x);
        const float3 basis_y = float3(ab, mad(a, probe_n.y, -s), probe_n.y);
        const float2 square = float2((float)((asuint(chosen) << 3u) & 2040u),
            (float)((asuint(chosen) >> 5u) & 134217720u));
        const float3 toward = normalize(ray);
        uint todo = lobes;
        [loop]
        do
        {
            const bool first = (todo & 1u) != 0u;
            float3 n = N;
            float rough;
            if (first)
            {
                const float4 shine = picture(views_320.x).Load(int3(pix, 0));
                n = stored_normal(shine.xyz);
                rough = shine.w;
            }
            else
            {
                rough = (float)(((uint)(255.0f * shape.w)) & 127u) * 0.00787401572f;
            }
            const float3 r = mad(n, -2.0f * dot(toward, n), toward);
            const float3 l = float3(dot(r, basis_x), dot(r, basis_y), dot(r, probe_n));
            const float2 m = abs(l.xy);
            const float t = min(m.x, m.y) / (max(m.x, m.y) + 5.42101086e-20f);
            float poly = mad(t, -0.0251390971f, 0.0419038832f);
            poly = mad(poly, t, 0.08817707f);
            poly = mad(poly, t, -0.247333735f);
            poly = mad(poly, t, 0.00615720171f);
            poly = mad(poly, t, 0.636226535f);
            const float phi = m.x < m.y ? mad(-poly, t, 0.999995947f) : mad(poly, t, 4.06758545e-06f);
            const float out_r = sqrt(saturate(1.0f - abs(l.z)));
            const float v = out_r * phi;
            const float u = mad(out_r, -phi, out_r);
            const float eu = asfloat(asuint(l.z < 0.0f ? 1.0f - v : u) ^ (asuint(l.x) & 0x80000000u));
            const float ev = asfloat(asuint(l.z < 0.0f ? 1.0f - u : v) ^ (asuint(l.y) & 0x80000000u));
            const float2 oct = mad(float2(eu + ev, eu - ev), 0.5f, 0.5f) * 8.0f;

            // Half a texel of the level in from the square's edges; the level above only where it has a share.
            const float level = min(2.0f, log2(mad(8.0f, max(0.0f, mad(level_scale,
                max(0.00100000005f, rough * rough), -0.125f)), 1.0f)));
            const float base_level = floor(level);
            const float between = frac(level);
            const float edge = 0.5f * (float)(1u << (uint)base_level);
            float3 c = atlas.SampleLevel(s0, (square + clamp(oct, edge, 8.0f - edge)) * inv_atlas, base_level).xyz;
            [branch]
            if (between > 0.0f)
            {
                const float next = edge + edge;
                c = lerp(c, atlas.SampleLevel(s0, (square + clamp(oct, next, 8.0f - next)) * inv_atlas,
                    base_level + 1.0f).xyz, between);
            }
            if (first)
            {
                const float x = min(10.0f, 0.0199999996f * far);
                const float up = exp2(1.44269502f * x);
                const float down = exp2(-1.44269502f * x);
                const float th = saturate((up - down) / (up + down));
#ifdef GATHER_SEE_THROUGH
                const float2 dims = asfloat(pass.Load2(constant_at(pass_at,
                    through & ((material & 7u) == 3u) ? 240u : 232u)));
#else
                const float2 dims = asfloat(pass.Load2(constant_at(pass_at, 232u)));
#endif
                c *= power(lean, max(dims.x, dims.y * (th * th)));
            }
            RWTexture2D<float4> reflected = target(first ? views_384.x : views_384.y);
            reflected[pix] = float4(light(c), 0.0f);
            todo &= todo - 1u;
        }
        while (todo != 0u);
    }
}
