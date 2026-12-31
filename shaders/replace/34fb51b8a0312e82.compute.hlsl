// 34fb51b8a0312e82, compute: the gathered light merged with the last frame's. Each pixel is found in the last frame by
// its motion; its four neighbours there count by their depth, their kind of surface and their normal; the diffuse
// light, the reflected light, the light from behind and the half-size picture each keep a share of what was there.
//
// Bindings, those of the translation: the user data's 8 dwords (dwords 4 and 5 the tables), the table lists (t252),
// the views' shifts (t253), samplers s0 (points) and s1 (clamped, for the gathers of light).

#define SHIFT_BY_JUMP
#include "gi_common.hlsli"

static const float3 LUMA = float3(0.212500006f, 0.715399981f, 0.0720999986f);

// A surface that stands still keeps at least this much of its history (below).
static const float STILL_HISTORY = 0.85f;

// The least step below 1: a bright colour's 1 - s * luma rounds to 0, and dividing by that is no colour.
static const float LEAST_LEFT = 5.96046448e-08f;

float3 squeeze(float3 c, float s) { return c / max(mad(s, dot(c, LUMA), 1.0f), LEAST_LEFT); }
float3 unsqueeze(float3 c, float s) { return c / max(mad(-dot(c, LUMA), s, 1.0f), LEAST_LEFT); }

float weighted(float4 w, float4 c) { return dot(select(w > 0.0f, c, 0.0f), w); }

// The last frame's light at a pixel's four neighbours there, by their weights.
float3 history(Texture2D<float4> last, float2 at, float4 w)
{
    return float3(weighted(w, last.GatherRed(s1, at)), weighted(w, last.GatherGreen(s1, at)),
        weighted(w, last.GatherBlue(s1, at)));
}

float ray_part(float3 row, float2 ndc) { return mad(row.x, ndc.x, mad(row.y, ndc.y, row.z)); }

// Light stored whole or as three 9-bit parts under one exponent.
void store_light(bool packed, uint word_packed, uint word_whole, uint2 pix, float3 c)
{
    if (packed)
    {
        RWTexture2D<float4> to = target(word_packed);
        to[pix] = asfloat(pack_shared_exponent(c)).xxxx;
    }
    else
    {
        RWTexture2D<float4> to = target(word_whole);
        to[pix] = float4(c, 0.0f);
    }
}

[WaveSize(32)]
[numthreads(8, 8, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    const uint2 pix = dtid.xy;
    const uint t0 = table_at(ud[1].x);
    const uint t1 = table_at(ud[1].y);

    uint pass_at;
    const ByteAddressBuffer pass = open_constants(word_at(t1, 896u), pass_at);
    const float4 screen = asfloat(pass.Load4(constant_at(pass_at, 16u)));
    const float2 last_pixel = screen.xy - 1.0f;
    if (((float)pix.x > last_pixel.x) | ((float)pix.y > last_pixel.y)) return;

    // Nothing to merge in the sky, nor in a tile the mask leaves out.
    uint title_at;
    const ByteAddressBuffer title = open_constants(word_at(t0, 3936u), title_at);
    const uint2 views_1792 = table_lists.Load3(t0 + 224u).xz;   // +1792 tile mask, +1856 material
    const uint4 pass_32 = pass.Load4(constant_at(pass_at, 32u));   // x: there is a last frame, w: diffuse light packed
    const float depth = picture(word_at(t0, 2752u)).Load(int3(pix, 0)).x;
    uint left_out = 0u;
    [branch]
    if (all(title.Load2(constant_at(title_at, 2520u)) != 0u))
        left_out = asuint(picture(views_1792.x).Load(int3(pix >> 4u, 0)).x);

    const uint4 views_512 = table_lists.Load4(t1 + 64u);   // +512 depth, +544 state, +576 normal, +608 reflected packed
    const uint4 views_640 = table_lists.Load4(t1 + 80u);   // from behind: +640 packed, +672; diffuse: +704, +736 packed
    RWTexture2D<float4> to_depth = target(views_512.x);
    RWTexture2D<float4> to_normal = target(views_512.z);
    uint camera_at;
    const ByteAddressBuffer camera = open_raw(word_at(t1, 0u), camera_at);
    if ((depth == 0.0f) | (left_out != 0u))
    {
        RWTexture2D<float4> no_light = target(pass_32.w != 0u ? views_640.w : views_640.z);
        RWTexture2D<float4> none_behind = target(pass_32.w != 0u ? views_640.x : views_640.y);
        no_light[pix] = 0.0f;
        none_behind[pix] = 0.0f;
        to_depth[pix] = asfloat(camera.Load(raw_at(camera_at, 56u))).xxxx;
        to_normal[pix] = 0.0f;
        return;
    }

    const uint3 views_32 = table_lists.Load3(t1 + 4u);     // +32 last depth, +64 normal, +96 light from behind
    const uint4 views_128 = table_lists.Load4(t1 + 16u);   // last: +128 state, +160 reflected; +192 state, +224 shade
    const uint4 views_256 = table_lists.Load4(t1 + 32u);   // +256 which lights, last: +288 diffuse, +320 half-size;
                                                           // +352 reflected
    const uint4 views_384 = table_lists.Load4(t1 + 48u);   // +384 half-size, last: +416 from behind, +448 normal;
                                                           // +480 diffuse
    const uint4 views_768 = table_lists.Load4(t1 + 96u);   // +768, +800 reflected, +832 half-size, +864 the last view

    // The surface: its normal, its state from the gathering, its kind, which lights it has. What the next frame
    // needs of the surface itself is stored here.
    const float2 uv = saturate((float2(pix) + 0.5f) * screen.zw);
    const float3 shape = picture(views_32.y).Load(int3(pix, 0)).xyz;
    const uint state = asuint(picture(views_128.z).Load(int3(pix, 0)).x);
    const uint material = asuint(picture(views_1792.y).Load(int3(pix, 0)).y);
    const uint lights = asuint(picture(views_256.x).Load(int3(pix, 0)).y);
    const float2 motion = picture(word_at(t0, 2080u)).SampleLevel(s0, uv, 0.0f).xy;
    const bool reflects = (lights & 4u) != 0u;
    const bool behind = (lights & 8u) != 0u;

    const float4 cam_8 = asfloat(camera.Load4(raw_at(camera_at, 8u)));
    const float4 cam_24 = asfloat(camera.Load4(raw_at(camera_at, 24u)));
    const float3 cam_40 = asfloat(camera.Load3(raw_at(camera_at, 40u)));
    const float far = cam_8.x / ((cam_8.y + 1.0f) - depth);
    to_depth[pix] = (reflects ? -far : far).xxxx;

    const float3 N = stored_normal(shape);
    const float inv_sum = 1.0f / (abs(N.x) + abs(N.y) + abs(N.z));
    const float2 flat = N.xy * inv_sum;
    const float under = saturate(-N.z * inv_sum);
    to_normal[pix] = float4((flat + select(flat >= 0.0f, under, -under)) * 0.5f + 0.5f, 0.0f, 0.0f);

    const uint lean_bits = (state >> 4u) & 7u;
    const float lean = (float)lean_bits * 0.142857149f;
    const float fresh = (float)(state & 15u) * 0.0666666701f;
    const uint kind = material & 7u;
    const uint surface = (material & 3u) == 1u ? 1u
        : (kind == 2u ? 2u : ((kind == 3u) | ((material & 64u) != 0u) ? 3u : 0u));
    const bool soft = (surface - 1u) < 2u;

    const float2 ndc = float2(mad(uv.x, 2.0f, -1.0f), mad(uv.y, -2.0f, 1.0f));
    const float3 place = float3(ray_part(float3(cam_8.zw, cam_24.x), ndc), ray_part(cam_24.yzw, ndc),
        ray_part(cam_40, ndc)) * far;

    // Its place in the last frame.
    const float2 last_uv = mad(asfloat(camera.Load2(raw_at(camera_at, 76u))), motion, uv);
    const float2 last_pix = mad(screen.xy, last_uv, -0.5f);
    const float2 last_ndc = float2(mad(last_uv.x, 2.0f, -1.0f), mad(last_uv.y, -2.0f, 1.0f));
    const float2 four = (floor(last_pix) + 1.0f) * screen.zw;

    // The four neighbours there, in a gather's order: below left, below right, above right, above left.
    float4 weights = 0.0f;
    bool found = false;
    float share = 0.0f;
    float keep = 1.0f;
    int frames = 1;
    float deepest = 0.0f;
    float last_exposure = 0.0f;
    [branch]
    if ((pass_32.x != 0u) & all(abs(last_ndc) < 1.0f))
    {
        const float4 depths = abs(picture(views_32.x).GatherRed(s0, four));
        const uint4 states = asuint(picture(views_128.x).GatherRed(s0, four));
        const Texture2D<float4> normals = picture(views_384.z);
        const float4 ex = mad(normals.GatherRed(s0, four), 2.0f, -1.0f);
        const float4 ey = mad(normals.GatherGreen(s0, four), 2.0f, -1.0f);
        deepest = max(max(depths.w, depths.z), max(depths.x, depths.y));

        const int2 first = int2(last_pix);
        const bool2 low = (first >= 0) & (first < int2(last_pixel));
        const bool2 high = (first + 1 >= 0) & (first + 1 < int2(last_pixel));
        const bool4 inside = and(bool4(low.x & high.y, high.x & high.y, high.x & low.y, low.x & low.y), depths != 0.0f);

        // How far the motion is from the camera's own: 0 for what stands still in the world.
        uint last_view_at;
        const ByteAddressBuffer last_view = open_constants(views_768.w, last_view_at);
        const float3 clip = place.x * asfloat(last_view.Load4(constant_at(last_view_at, 416u))).xyw
            + place.y * asfloat(last_view.Load4(constant_at(last_view_at, 432u))).xyw
            + place.z * asfloat(last_view.Load4(constant_at(last_view_at, 448u))).xyw
            + asfloat(last_view.Load4(constant_at(last_view_at, 464u))).xyw;
        const float2 by_camera = clip.xy / clip.z;
        const float du = mad(-0.5f, by_camera.x, last_uv.x - 0.5f);
        const float dv = last_uv.y - mad(by_camera.y, -0.5f, 0.5f);
        const float own = sqrt(du * du + dv * dv);
        const float moves = saturate(999.999939f * own);

        const float2 pass_264 = asfloat(pass.Load2(constant_at(pass_at, 264u)));   // by depth: moving, bias
        const float still_scale = asfloat(pass.Load(constant_at(pass_at, 124u)));
        const uint3 pass_132 = pass.Load3(constant_at(pass_at, 132u));   // frames kept: hard, soft; by normal
        const float by_normal = asfloat(pass_132.z);

        const float4 apart = depths - far;
        const float4 relative = min(abs(apart), abs(apart + pass_264.y)) * (1.0f / max(9.99999975e-06f, far));
        float4 lost = select((states >> 6u) == surface,
            saturate(relative * (moves > 0.5f ? pass_264.x : still_scale)), 1.0f);
        float turned = 0.0f;
        if (by_normal > 0.0f)
        {
            const float4 nz = 1.0f - abs(ex) - abs(ey);
            const float4 t = saturate(-nz);
            const float4 nx = ex + select(ex >= 0.0f, -t, t);
            const float4 ny = ey + select(ey >= 0.0f, -t, t);
            const float4 facing = (nx * N.x + ny * N.y + nz * N.z) * rsqrt(nx * nx + ny * ny + nz * nz);
            lost = select(facing < 0.75f, 1.0f, lost);
            if (soft)
            {
                const float4 same = select(inside, saturate(100.0f
                    * ((0.00999999978f - by_normal * saturate(250.0f * own)) + facing)), 0.0f);
                turned = max(max(same.x, same.y), max(same.z, same.w));
            }
            else
            {
                turned = any(inside) ? 1.0f : 0.0f;
            }
        }

        const float2 f = frac(last_pix);
        const float2 g = 1.0f - f;
        weights = select(inside, float4(g.x * f.y, f.x * f.y, f.x * g.y, g.x * g.y) * (1.0f - lost), 0.0f);
        const float sum = weights.x + weights.y + weights.z + weights.w;
        found = sum > 0.0f;
        [branch]
        if (found)
        {
            weights *= 1.0f / sum;
            const int seen = (int)mad(dot(weights, (float4)(states & 15u)), 1.0f, 0.5f) + 1;
            float trust = dot(weights, mad(-0.5f * saturate(64.0f * relative), moves, 1.0f)) * turned;

            // Where the surface's lean has changed, the shade around it (read from the half-size picture) and the
            // lean itself lower the trust.
            const float3 pass_512 = asfloat(pass.Load3(constant_at(pass_at, 512u)));   // half size, by lean
            if (((material & 23u) != 3u) & (asfloat(pass.Load(constant_at(pass_at, 220u))) > 0.0f)
                & ((state & 128u) == 0u) & (kind != 5u))
            {
                const float2 ends = asfloat(pass.Load2(constant_at(pass_at, 184u)));
                float inv_range = 1.0f / (ends.x - ends.y);
                inv_range = isinf(inv_range) ? abs(inv_range) : inv_range;
                const float last_lean = dot(weights, (float4)((states >> 4u) & 3u) * 0.333333343f);
                const float ramp = saturate((abs(lean - last_lean) - ends.y) * inv_range);
                float shade = 0.0f;
                // A pixel seen for the first time keeps one frame whatever its trust.
                [branch]
                if ((seen > 1) & (trust > 0.0f) & (ramp > 0.0f))
                {
                    const Texture2D<float4> shades = picture(views_128.w);
                    const float4 half_far = shades.GatherGreen(s1, uv);
                    const float4 half_shade = shades.GatherRed(s1, uv);
                    const float2 hf = frac(mad(pass_512.xy, uv, -0.5f));
                    const float2 hg = 1.0f - hf;
                    const float4 near = select(abs(half_far - far) * (1.0f / max(0.00100000005f, far)) < 0.0500000007f,
                        1.0f, 0.0f) * float4(hf.y * hg.x, hf.x * hf.y, hf.x * hg.y, hg.x * hg.y);
                    shade = any(near > 0.0f)
                        ? saturate(dot(half_shade, near) / (near.x + near.y + near.z + near.w)) : 1.0f;
                    shade *= shade;
                    shade *= shade;
                }
                trust = (trust * shade) * ramp * mad(pass_512.z, lean - 1.0f, 1.0f);
            }

            const float2 pass_400 = asfloat(pass.Load2(constant_at(pass_at, 400u)));
            float steady = soft & (pass_400.x > 0.0f) ? mad(pass_400.y, 1.0f - fresh, fresh) : fresh;

            // The probe's change report (fresh: 1 no change, 0 all changed) also drops on surfaces that stand still
            // under steady light, and the raw probe noise then shows as flicker. Such a surface keeps at least
            // STILL_HISTORY of its history; a moving one is left as it is.
            steady = max(steady, STILL_HISTORY * (1.0f - moves));

            keep = asfloat(pass.Load(constant_at(pass_at, 488u))) * steady;
            frames = min((int)max(1.0f, 16.0f * trust * keep), seen);
            share = 1.0f - (1.0f / (float)min(asint(soft ? pass_132.y : pass_132.x), frames));
            if (share != 0.0f)
            {
                uint last_exposure_at;
                const ByteAddressBuffer last_exposures = open_raw(word_at(t0, 1216u), last_exposure_at);
                last_exposure = asfloat(last_exposures.Load(raw_at(last_exposure_at, 0u)));
            }
        }
    }
    RWTexture2D<float4> to_state = target(views_512.y);
    to_state[pix] = asfloat((surface << 6u) | ((uint)(0.428571463f * (float)lean_bits) << 4u)
        | (uint)min(15, frames)).xxxx;

    // The diffuse light, both sides squeezed above 1 by their root. A last value that is no number counts as this
    // frame's.
    uint exposure_at;
    const ByteAddressBuffer exposures = open_raw(word_at(t0, 736u), exposure_at);
    const float2 exposure = asfloat(exposures.Load2(raw_at(exposure_at, 0u)));
    {
        const float3 now = known(picture(views_384.w).Load(int3(pix, 0)).xyz * exposure.x);
        float3 merged = now;
        if (found)
        {
            const float3 small_now = select(now > 1.0f, sqrt(now), now);
            float3 small = small_now;
            [branch]
            if (share != 0.0f)
            {
                float3 last = history(picture(views_256.y), four, weights) * last_exposure;
                if (!finite(last)) last = now;
                small = lerp(small_now, select(last > 1.0f, sqrt(last), last), share);
            }
            merged = select(small > 1.0f, small * small, small);
        }
        store_light(pass_32.w != 0u, views_640.w, views_640.z, pix, light(merged * exposure.y));
    }

    // The half-size picture, at every second pixel of every second row.
    [branch]
    if (((pix.x | pix.y) & 1u) == 0u)
    {
        float3 c = unpack_655(asuint(picture(views_384.x).Load(int3(pix >> 1u, 0)).x));
        [branch]
        if ((share != 0.0f) & all(saturate(last_uv) == last_uv))
            c = lerp(c, unpack_655(asuint(picture(views_256.z).Load(int3(uint2(round(last_pix * 0.5f)), 0)).x)), share);
        c = saturate(c);
        RWTexture2D<float4> to_half = target(views_768.z);
        to_half[pix >> 1u] = asfloat((uint)(63.0f * c.x) | ((uint)(31.0f * c.y) << 6u)
            | ((uint)(31.0f * c.z) << 11u)).xxxx;
    }

    // The other two lights, both sides squeezed by their brightness; they keep less where the view of the surface has
    // turned.
    uint tone_at;
    const ByteAddressBuffer tone = open_constants(word_at(t0, 3840u), tone_at);
    const bool packed = tone.Load(constant_at(tone_at, 672u)) != 0u;
    const bool merges = share > 0.0f;
    float scale = 0.0f;
    [branch]
    if (reflects | (behind & merges))
    {
        scale = asfloat(tone.Load(constant_at(tone_at, 144u))) * picture(word_at(t0, 2560u)).Load(int3(0, 0, 0)).x;
        const float3 last_ray = float3(
            ray_part(asfloat(pass.Load3(constant_at(pass_at, 336u))), last_ndc),
            ray_part(asfloat(pass.Load3(constant_at(pass_at, 352u))), last_ndc),
            ray_part(asfloat(pass.Load3(constant_at(pass_at, 368u))), last_ndc));
        const float alike = -dot(normalize(place), normalize(last_ray * -deepest));
        share = merges ? (share * keep) * saturate((alike - 0.995000005f) * 200.000198f) : 0.0f;
    }

    [branch]
    if (reflects)
    {
        const float3 now = known(picture(views_256.w).Load(int3(pix, 0)).xyz * exposure.x);
        float3 small = squeeze(now, scale);
        [branch]
        if (share != 0.0f)
        {
            float3 last = history(picture(views_128.y), four, weights) * last_exposure;
            if (!finite(last)) last = now;
            small = lerp(small, squeeze(last, scale), share);
        }
        const float3 c = light(unsqueeze(small, scale) * exposure.y);
        store_light(packed, views_512.w, views_768.y, pix, c);
        RWTexture2D<float4> to_reflected = target(views_768.x);
        to_reflected[pix] = float4(c, 0.0f);
    }

    float3 through = 0.0f;
    [branch]
    if (behind)
    {
        float3 now = known(picture(views_32.z).Load(int3(pix, 0)).xyz * exposure.x);
        [branch]
        if (merges)
        {
            // Of the four neighbours only those that had light from behind count.
            const Texture2D<float4> lasts = picture(views_384.y);
            const float4 r = lasts.GatherRed(s1, four);
            const float4 g = lasts.GatherGreen(s1, four);
            const float4 b = lasts.GatherBlue(s1, four);
            const float4 w = select((r + g + b) > 0.0f, weights, 0.0f);
            const float sum = w.x + w.y + w.z + w.w;
            if (sum > 0.0f)
            {
                const float3 last = float3(weighted(w, r), weighted(w, g), weighted(w, b)) / sum;
                if (any(last > 0.0f) & finite(last))
                    now = unsqueeze(lerp(squeeze(now, scale), squeeze(last * last_exposure, scale), share), scale);
            }
        }
        through = light(now * exposure.y);
    }
    if (packed)
    {
        RWTexture2D<float4> to_behind = target(views_640.x);
        to_behind[pix] = behind ? asfloat(pack_shared_exponent(through)).xxxx : 0.0f;
    }
    else
    {
        RWTexture2D<float4> to_behind = target(views_640.y);
        to_behind[pix] = float4(through, 0.0f);
    }
}
