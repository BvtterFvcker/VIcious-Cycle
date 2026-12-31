// 926c46bab3b86bd6, compute: CS_TransmissionVolumetricsSubmerged, the in-scatter and transmittance of the water seen with
// the camera under it, and the froxel slices they feed. Each group of 8 x 8 threads is one console wave of 64 over an
// 8 x 8 block of pixels (lane = y * 8 + x). The addresses at the lines are the first copy's.
//
// - Entry: the pixel's texel in the near-plane mask (a bit a row in 16-bit words) and its three neighbours pick one of
//   four copies of the console's code, which differ in register names only; with none the pixel's transmittance is 0. A
//   group without any leaves before the views and the setup.
// - setup(): what a lane works out before the march, without the other lanes.
// - run_copy(): a march of 8 segments, each sample with the medium, the sun with its shadow and caustics, the ambient and
//   the cluster's lights; the group's averages go into each segment's slices through the lane with the greatest distance.
//
// The march's frame, the meetings of the group and one light are water_march.hlsli's, the views water_views.hlsli's; what
// is said there of lanes, loops and bounds holds here.

#include "water_views.hlsli"

// The views, each read from its table once: the tables' lists do not change within a dispatch. A slot keeps its bound
// min(word, 999999).
static Raw rA_0;
static Raw rA_20;
static Raw rA_80;
static Raw rA_120;
static Raw rA_180;
static Raw rA_1e0;
static Raw rA_200;
static Raw rA_220;
static Raw rA_240;
static Raw rB_0;
static Raw rB_40;
static Cbv cA_980;
static Cbv cA_9a0;
static Cbv cA_9c0;
static Cbv cB_1a0;
static Cbv cB_1c0;
static Cbv cB_1e0;
static uint sA_c0;
static uint sA_2c0;
static uint sA_3e0;
static uint sA_440;
static uint sA_4a0;
static uint sA_4e0;
static uint sA_5a0;
static uint sA_660;
static uint sA_680;
static uint sA_700;
static uint sA_780;
static uint sA_800;
static uint sA_880;
static uint sA_8e0;
static uint sA_900;
static uint sA_920;
static uint sB_60;
static uint sB_80;
static uint sB_a0;
static uint sB_c0;
static uint sB_e0;
static uint sB_100;
static uint sB_120;
static uint sB_140;
static uint sB_160;
static uint sB_180;
void views_init()
{
    rA_0 = raw(tbl_a(0x0u));
    rA_20 = raw(tbl_a(0x20u));
    rA_80 = raw(tbl_a(0x80u));
    rA_120 = raw(tbl_a(0x120u));
    rA_180 = raw(tbl_a(0x180u));
    rA_1e0 = raw(tbl_a(0x1e0u));
    rA_200 = raw(tbl_a(0x200u));
    rA_220 = raw(tbl_a(0x220u));
    rA_240 = raw(tbl_a(0x240u));
    rB_0 = raw(tbl_b(0x0u));
    rB_40 = raw(tbl_b(0x40u));
    cA_980 = cbv(tbl_a(0x980u));
    cA_9a0 = cbv(tbl_a(0x9a0u));
    cA_9c0 = cbv(tbl_a(0x9c0u));
    cB_1a0 = cbv(tbl_b(0x1a0u));
    cB_1c0 = cbv(tbl_b(0x1c0u));
    cB_1e0 = cbv(tbl_b(0x1e0u));
    sA_c0 = min(tbl_a(0xc0u), NULL_SLOT);
    sA_2c0 = min(tbl_a(0x2c0u), NULL_SLOT);
    sA_3e0 = min(tbl_a(0x3e0u), NULL_SLOT);
    sA_440 = min(tbl_a(0x440u), NULL_SLOT);
    sA_4a0 = min(tbl_a(0x4a0u), NULL_SLOT);
    sA_4e0 = min(tbl_a(0x4e0u), NULL_SLOT);
    sA_5a0 = min(tbl_a(0x5a0u), NULL_SLOT);
    sA_660 = min(tbl_a(0x660u), NULL_SLOT);
    sA_680 = min(tbl_a(0x680u), NULL_SLOT);
    sA_700 = min(tbl_a(0x700u), NULL_SLOT);
    sA_780 = min(tbl_a(0x780u), NULL_SLOT);
    sA_800 = min(tbl_a(0x800u), NULL_SLOT);
    sA_880 = min(tbl_a(0x880u), NULL_SLOT);
    sA_8e0 = min(tbl_a(0x8e0u), NULL_SLOT);
    sA_900 = min(tbl_a(0x900u), NULL_SLOT);
    sA_920 = min(tbl_a(0x920u), NULL_SLOT);
    sB_60 = min(tbl_b(0x60u), NULL_SLOT);
    sB_80 = min(tbl_b(0x80u), NULL_SLOT);
    sB_a0 = min(tbl_b(0xa0u), NULL_SLOT);
    sB_c0 = min(tbl_b(0xc0u), NULL_SLOT);
    sB_e0 = min(tbl_b(0xe0u), NULL_SLOT);
    sB_100 = min(tbl_b(0x100u), NULL_SLOT);
    sB_120 = min(tbl_b(0x120u), NULL_SLOT);
    sB_140 = min(tbl_b(0x140u), NULL_SLOT);
    sB_160 = min(tbl_b(0x160u), NULL_SLOT);
    sB_180 = min(tbl_b(0x180u), NULL_SLOT);
}

// ---- what every lane computes before the march (0x1e4-0x13a8), the same in each copy ----
struct Setup
{
    uint px, py;                     // v6, v7
    float dlim;                      // the march's length, the distance
    float d37;                       // nothing: the clusters' range is measured from the camera
    float maxd;                      // the clusters' range (0x2018, 0x2054)
    bool filter;                     // A+0x1e0 0x70c bit 21: some lights are left out
    float bitf, bitn;                // s104, s45
    float u, v;                      // v9, v8
    float d0, d1, dg;                // v10, v11, v12: the three depths
    float dither;                    // v13
    float dist;                      // v14
    float level;                     // v15
    float3 ray;                      // v17, v16, v18 (x, y, z as the positions pair them)
    float3 view;                     // v20, v19, v21
    float3 sc_a;                     // v27, v26, v25
    float3 ex_a;                     // v37, v38, v39
    float3 sc_b;                     // v32, v33, v34
    float3 ex_b;                     // v41, v42, v43
    float sc_k;                      // v28
    float ph_a, ph_b, ph_c;          // v48, v44, v45
    float ph_da, ph_db, ph_dc;       // v54, v55, v56
    float g750;                      // v40
    float wave_k;                    // v52
    float j49, j50, j51, j53;        // v49, v50, v51, v53
    uint2 fx, fy;                    // v31, v35: the volumes' cells the group stores, the first and the end
    bool below;                      // v128 18/19: -cbB1c0[0xc8] >= level
    // uniform values
    float sun_r, sun_g, sun_b;       // s74, s75, s82
    float s83, s86, s46;
    bool fog, f3c, fc8, f1c4, f88, casc3, f3c3, f778;
    float s778, s794, s75c, s72c;
    float4 c760;                     // s64..s67
    float3 sun_dir;                  // s52, s53, s54 (A+0x180 0xec..0xf4)
    float s58, s59, s60;             // cbB1e0 0xc8, 0xcc, 0xd4
    float3 b170;                     // s68, s69, s70: cbB1e0 0x170..0x178
    float s40, s41;                  // cbA980 0xab8, 0xabc
    float amb;                       // cbB1e0 0x8c (v128 16)
    float4 a20, a230;                // s76..s79 cbB1a0 0x20..0x2c, s88..s91 cbB1a0 0x230..0x23c
};

// The cells of a volume with `cells` of them on an axis that a group stores there. The console's lane stores its own
// pixel's cell, `own`: right while there is a cell for a group or fewer. A finer volume (its size follows a setting) has
// cells no such lane meets, so each group stores all whose middle lies on its 8 pixels; neighbours meet at one bound.
uint2 cells_of(uint own, uint at, float per_pixel, float cells)
{
    P float groups = ceil(round(1.0f / per_pixel) * 0.125f);
    if (!(cells > groups)) return uint2(own, own + 1u);
    uint from = at & ~7u;
    P float first = ceil(float(from) * per_pixel * cells - 0.5f);
    P float end = ceil(float(from + 8u) * per_pixel * cells - 0.5f);
    return uint2(clamp(float2(first, end), 0.0f, cells));
}

Setup setup(uint2 pixel, float2 uv)
{
    Setup k;
    Cbv b1e0 = cB_1e0;
    Cbv a980 = cA_980;
    Raw b40 = rB_40;
    Raw a1e0 = rA_1e0;

    k.px = pixel.x;
    k.py = pixel.y;
    k.u = uv.x;
    k.v = uv.y;

    // 0x208-0x384: depths, distance, dither, water level.
    P float ndcx = mad(k.u, 2.0f, -1.0f);                         // v23
    float s40 = cbv_f(a980, 0x930u);
    uint s41 = cbv_u(b1e0, 0x0u);
    P float qx = cbv_f(b1e0, 0x40u) * k.u;
    P float qy = cbv_f(b1e0, 0x44u) * k.v;
    Texture2D<float4> t100 = ResourceDescriptorHeap[sB_100];
    Texture2D<float4> t60 = ResourceDescriptorHeap[sB_60];
    Texture2D<float4> ta0 = ResourceDescriptorHeap[sB_a0];
    Texture2DArray<float4> noise = ResourceDescriptorHeap[sA_780];
    float4 g = t100.GatherRed(samp_a, float2(k.u, k.v));          // 0x264
    k.d0 = t60.Load(int3(k.px, k.py, 0)).x;                       // 0x270
    k.d1 = ta0.Load(int3(uint(int(qx)), uint(int(qy)), 0)).y;     // 0x278
    float nz = noise.Load(int4(k.px & 63u, k.py & 63u, 1, 0)).x;  // 0x2a0
    P float vf = 1.0f - k.v;                                      // 0x2b4
    P float ndcy = mad(vf, 2.0f, -1.0f);                          // 0x2b8
    P float k1 = raw_f(b40, 0xcu) + 1.0f;                         // 0x2c4
    P float frame = float((s41 & 63u) & 0xffu);                   // 0x2cc-0x2d8
    bool lvl_m1 = s40 == -1.0f;                                   // 0x2dc
    P float ry = mad(raw_f(b40, 0x20u), ndcy, raw_f(b40, 0x24u)); // 0x2d0
    ry = mad(raw_f(b40, 0x1cu), ndcx, ry);                        // 0x2e4
    k.dg = fmax_c(fmax_c(fmax_c(g.x, g.y), g.z), g.w);            // 0x2ec, 0x304
    P float r0 = rcp_c(k1 - k.d0);                                // 0x2f8, 0x308
    P float r1 = rcp_c(k1 - k.d1);                                // 0x300, 0x314
    P float r2 = rcp_c(k1 - k.dg);                                // 0x310, 0x328
    P float rx = mad(raw_f(b40, 0x14u), ndcy, raw_f(b40, 0x18u)); // 0x318
    P float rz = mad(ndcy, raw_f(b40, 0x2cu), raw_f(b40, 0x30u)); // 0x320
    rz = mad(raw_f(b40, 0x28u), ndcx, rz);                        // 0x330
    rx = mad(raw_f(b40, 0x10u), ndcx, rx);                        // 0x334
    float b8 = raw_f(b40, 0x8u);
    P float z0 = lmul(b8, r0);                                    // 0x32c
    P float z1 = lmul(b8, r1);                                    // 0x338
    P float z2 = lmul(b8, r2);                                    // 0x34c
    P float dn = mad(asfloat(0x3f1e377au), frame, nz);            // 0x340
    P float dd = fmin_c(z0, z1);                                  // 0x348
    dd = k.d1 != 0.0f ? dd : z0;                                  // 0x30c, 0x350
    k.dither = fract_c(dn);                                       // 0x354
    k.dist = fmin_c(z2, dd);                                      // 0x35c
    k.dlim = k.dist;
    k.d37 = 0.0f;
    k.level = lvl_m1 ? cbv_f(a980, 0x74cu) : s40;                 // 0x358-0x384

    // 0x388-0x504: the view ray, the sun's colour and phase.
    Cbv b1c0 = cB_1c0;
    Raw b0 = rB_0;
    Raw a180 = rA_180;
    Raw a220 = rA_220;
    P float l2 = lmul(ry, ry);                                    // 0x398
    l2 = mad(rx, rx, l2);                                         // 0x3b8
    l2 = mad(rz, rz, l2);                                         // 0x3d4
    P float rl = rsqrt(l2);                                       // 0x3f4
    P float ny = lmul(rl, ry);                                    // 0x424 v16
    P float nx = lmul(rl, rx);                                    // 0x428 v17
    P float nzz = lmul(rl, rz);                                   // 0x42c v18
    k.ray = float3(nx, ny, nzz);
    P float m2 = lmul(ny, ny);                                    // 0x430
    m2 = mad(nx, nx, m2);                                         // 0x43c
    m2 = mad(nzz, nzz, m2);                                       // 0x458
    k.sun_dir = float3(raw_f(a180, 0xecu), raw_f(a180, 0xf0u), raw_f(a180, 0xf4u));
    float s10c8 = cbv_f(b1c0, 0xc8u);
    P float fogt = lmul(asfloat(0xb903126fu), s10c8);             // 0x44c
    fogt = log2(fogt);                                            // 0x46c
    P float ml = rsqrt(m2);                                       // 0x470
    P float gph = clamp(k.sun_dir.z, asfloat(0x38d1b717u), 1.0f); // 0x474
    fogt = lmul(0.25f, fogt);                                     // 0x480
    P float omg = 1.0f - gph;                                     // 0x488
    fogt = exp2(fogt);                                            // 0x48c
    P float vx = lmul(ml, nx);                                    // 0x490 v20
    P float vz = lmul(ml, nzz);                                   // 0x494 v21
    P float omg2 = lmul(omg, omg);                                // 0x498
    Texture1D<float4> t880 = ResourceDescriptorHeap[sA_880];
    float3 sunc = t880.SampleLevel(samp_b, fogt, 0.0f).xyz;      // 0x49c
    P float vy = lmul(ml, ny);                                    // 0x4b8 v19
    k.view = float3(vx, vy, vz);
    float a220_54 = raw_f(a220, 0x54u);                           // 0x4bc s55
    P float g98 = lmul(asfloat(0x3f7ae148u), omg);                // 0x4cc
    P float omg4 = lmul(omg2, omg2);                              // 0x4d4
    P float cs = lmul(k.sun_dir.y, vy);                           // 0x4d8
    uint s74w = cbv_u(a980, 0x73cu);                              // 0x414
    bool bit3_clear = (s74w & 8u) == 0u;                          // 0x4e0-0x4f8
    P float sunk = mad(-omg4, g98, asfloat(0x3f7ae148u));         // 0x4e8 v30
    cs = mad(k.sun_dir.x, vx, cs);                                // 0x4f4
    cs = mad(k.sun_dir.z, vz, cs) * 2.0f;                         // 0x4fc v29
    float3 c730 = cbv_f3(a980, 0x730u);   // s60..s62
    float3 c740 = cbv_f3(a980, 0x740u);   // s0..s2
    int s56 = asint(cbv_u(b1e0, 0xc0u));

    // 0x504-0xbdc: the scattering colours.
    P float3 sa, ea, sb, eb;
    P float sck = 0.0f;
    uint s44 = 0u;
    bool f40 = (s74w & 40u) == 40u;
    bool f16 = (s74w & 16u) != 0u;
    if (s56 > -1) {
        // 0x50c-0x610
        sa = c730; ea = c740; sb = c730; eb = c740;
        uint bit2 = 0u;
        if (!bit3_clear) {
            Raw a20 = rA_20;
            uint base = uint(s56) << 6u;                          // 0x550
            uint w = raw_u(a20, base + 24u);                      // 0x560
            if (w != 0u) {
                float3 pp = raw_f3(a20, base);
                float3 ss = float3(raw_f(a20, base + 12u), raw_f(a20, base + 16u), raw_f(a20, base + 20u));
                float4 rr = float4(raw_f(a20, base + 28u), raw_f(a20, base + 32u), raw_f(a20, base + 36u), raw_f(a20, base + 40u));
                float3 qq = float3(raw_f(a20, base + 44u), raw_f(a20, base + 48u), raw_f(a20, base + 52u));
                bool bit1 = ((w >> 1u) & 1u) == 1u;
                sa = pp; ea = ss;
                sb = bit1 ? rr.yzw : pp;
                eb = bit1 ? qq : ss;
                sck = bit1 ? rr.x : 0.0f;
                bit2 = (w >> 2u) & 1u;
            } else {
                // 0xa70
                sa = 0.0f; ea = 0.0f; sb = 0.0f; eb = 0.0f; sck = 0.0f; bit2 = 0u;
            }
        }
        // 0xaa8
        s44 = bit2;
        if (f40) {
            sa = float3(lmul(c730.x, sa.x), lmul(c730.y, sa.y), lmul(c730.z, sa.z));
            ea = float3(lmul(c740.x, ea.x), lmul(c740.y, ea.y), lmul(c740.z, ea.z));
        }
        if (f16) {
            float4 c700 = cbv_f4(a980, 0x700u);
            float3 c710 = cbv_f3(a980, 0x710u);
            sa = float3(mad(c700.w, c700.x - sa.x, sa.x), mad(c700.w, c700.y - sa.y, sa.y), mad(c700.w, c700.z - sa.z, sa.z));
            ea = float3(mad(c700.w, c710.x - ea.x, ea.x), mad(c700.w, c710.y - ea.y, ea.y), mad(c700.w, c710.z - ea.z, ea.z));
        }
        ea = float3(fmax_c(ea.x, sa.x), fmax_c(ea.y, sa.y), fmax_c(ea.z, sa.z));   // 0xb34-0xb3c
        if (f40) {
            sb = float3(lmul(c730.x, sb.x), lmul(c730.y, sb.y), lmul(c730.z, sb.z));
            eb = float3(lmul(c740.x, eb.x), lmul(c740.y, eb.y), lmul(c740.z, eb.z));
        }
        if (f16) {
            float4 c700 = cbv_f4(a980, 0x700u);
            float3 c710 = cbv_f3(a980, 0x710u);
            sb = float3(mad(c700.w, c700.x - sb.x, sb.x), mad(c700.w, c700.y - sb.y, sb.y), mad(c700.w, c700.z - sb.z, sb.z));
            eb = float3(mad(c700.w, c710.x - eb.x, eb.x), mad(c700.w, c710.y - eb.y, eb.y), mad(c700.w, c710.z - eb.z, eb.z));
        }
        eb = float3(fmax_c(eb.x, sb.x), fmax_c(eb.y, sb.y), fmax_c(eb.z, sb.z));   // 0xbb8-0xbc0
    } else {
        // 0x614-0xa6c
        sa = c730; sb = c740;
        if (!bit3_clear) {
            Cbv a9c0 = cA_9c0;
            float2 b44 = float2(raw_f(b40, 0x44u), raw_f(b40, 0x48u));
            uint s3 = raw_u(a1e0, 0x5f0u) & 63u;                  // 0x670, 0x684
            int qxi = int(lmul(b44.x, k.u)) & 63;                 // 0x67c-0x690
            int qyi = int(lmul(b44.y, k.v)) & 63;
            float n2 = noise.Load(int4(qxi, qyi, 2, 0)).x;        // 0x698
            float n1 = noise.Load(int4(qxi, qyi, 1, 0)).x;        // 0x6a4
            P float fr = float(s3 & 0xffu);                       // 0x6c4
            float s82 = cbv_f(b1e0, 0x98u), s83 = cbv_f(b1e0, 0x9cu);
            float s76 = cbv_f(b1c0, 0xc0u), s77 = cbv_f(b1c0, 0xc4u);
            float c0 = cbv_f(a9c0, 0x0u), c4 = cbv_f(a9c0, 0x4u), c8 = cbv_f(a9c0, 0x8u), cc = cbv_f(a9c0, 0xcu);
            float c10 = cbv_f(a9c0, 0x10u), c14 = cbv_f(a9c0, 0x14u), c18 = cbv_f(a9c0, 0x18u), c1c = cbv_f(a9c0, 0x1cu);
            P float jr = rcp_c(s83) * 4.0f;                       // 0x700
            P float r1c = rcp_c(c1c);                             // 0x708
            jr = (isinf(jr)) ? abs(jr) : jr;                      // 0x70c-0x724
            P float r18 = rcp_c(c18);                             // 0x720
            P float rcc = rcp_c(cc);                              // 0x728
            jr = sat(lmul(s83, -jr));                             // 0x730
            jr = lmul(s82, jr);                                   // 0x738
            P float j2 = mad(asfloat(0x3f1e377au), fr, n2);       // 0x740
            P float j1 = mad(asfloat(0x3f1e377au), fr, n1);       // 0x74c
            j2 = fract_c(j2);                                     // 0x754
            j1 = fract_c(j1);                                     // 0x758
            P float r8 = rcp_c(c8);                               // 0x75c
            j2 = mad(j2, 2.0f, -1.0f);                            // 0x768
            j1 = mad(j1, 2.0f, -1.0f);                            // 0x770
            P float oy = mad(jr, j2, -s77);                       // 0x778 v48
            P float ox = mad(jr, j1, -s76);                       // 0x780 v49
            P float ay = mad(-(oy - c4), rcc, 1.0f);              // 0x788, 0x7a0
            P float ax = lmul(ox - c0, r8);                       // 0x78c, 0x7a8
            P float by = mad(-(oy - c14), r1c, 1.0f);             // 0x790, 0x7ac
            P float bx = lmul(ox - c10, r18);                     // 0x794, 0x7b4
            Texture2D<float4> t440 = ResourceDescriptorHeap[sA_440];
            Texture2D<float4> t660 = ResourceDescriptorHeap[sA_660];
            Texture2D<float4> t3e0 = ResourceDescriptorHeap[sA_3e0];
            Texture2D<float4> t900 = ResourceDescriptorHeap[sA_900];
            float4 x440 = t440.SampleLevel(samp_b, float2(ax, ay), 0.0f);   // 0x7bc
            float4 x660 = t660.SampleLevel(samp_b, float2(bx, by), 0.0f);   // 0x7c8
            float4 x3e0 = t3e0.SampleLevel(samp_b, float2(ax, ay), 0.0f);   // 0x7d4
            float4 x900 = t900.SampleLevel(samp_b, float2(bx, by), 0.0f);   // 0x7e0
            P float hy = lmul(c1c, 0.5f);                         // 0x7ec
            P float hx = lmul(c18, 0.5f);                         // 0x7f4
            P float ey = mad(-0.5f, c1c, oy);                     // 0x7fc
            P float ex = mad(-0.5f, c18, ox);                     // 0x804
            hy = rcp_c(hy);
            ey = ey - c14;                                        // 0x810
            ex = ex - c10;                                        // 0x814
            hx = rcp_c(hx);
            hy = sat(lmul(abs(ey), hy));                          // 0x81c
            hx = sat(lmul(abs(ex), hx));                          // 0x824
            P float t = fmax_c(hx, hy);                           // 0x82c
            t = t + asfloat(0xbf4ccccdu);                         // 0x830
            t = sat(lmul(asfloat(0x40a00001u), t));               // 0x838
            P float t2 = lmul(t, t);                              // 0x844
            t = mad(-2.0f, t, 3.0f);                              // 0x848
            t = lmul(t2, t);                                      // 0x850
            P float4 a = float4(mad(t, x440.x - x660.x, x660.x), mad(t, x440.y - x660.y, x660.y),
                                mad(t, x440.z - x660.z, x660.z), mad(t, x440.w - x660.w, x660.w));   // 0x858-0x898
            P float4 b = float4(mad(t, x3e0.x - x900.x, x900.x), mad(t, x3e0.y - x900.y, x900.y),
                                mad(t, x3e0.z - x900.z, x900.z), mad(t, x3e0.w - x900.w, x900.w));   // 0x864-0x8b0
            sa = float3(lmul(a.x, a.w), lmul(a.y, a.w), lmul(a.z, a.w));    // 0x8b8-0x8cc
            sb = float3(lmul(b.x, b.w), lmul(b.y, b.w), lmul(b.z, b.w));
        }
        // 0x8d0
        if (f40) {
            sa = float3(lmul(c730.x, sa.x), lmul(c730.y, sa.y), lmul(c730.z, sa.z));
            sb = float3(lmul(c740.x, sb.x), lmul(c740.y, sb.y), lmul(c740.z, sb.z));
        }
        if (f16) {
            float4 c700 = cbv_f4(a980, 0x700u);
            float3 c710 = cbv_f3(a980, 0x710u);
            sa = float3(mad(c700.w, c700.x - sa.x, sa.x), mad(c700.w, c700.y - sa.y, sa.y), mad(c700.w, c700.z - sa.z, sa.z));
            sb = float3(mad(c700.w, c710.x - sb.x, sb.x), mad(c700.w, c710.y - sb.y, sb.y), mad(c700.w, c710.z - sb.z, sb.z));
        }
        // 0x948-0xa6c: here sb is the extinction of the first set.
        Cbv a9a0 = cA_9a0;
        ea = float3(fmax_c(sb.x, sa.x), fmax_c(sb.y, sa.y), fmax_c(sb.z, sa.z));   // 0x968-0x970
        P float rz3 = rcp_c(ea.z);                                // 0x978
        P float dyy = ea.y - sa.y;                                // 0x97c
        P float dzz = ea.z - sa.z;                                // 0x980
        P float rx3 = rcp_c(ea.x);                                // 0x984
        P float ry3 = rcp_c(ea.y);                                // 0x988
        P float fz = sat(lmul(sa.z, rz3));                        // 0x98c
        float4 c190 = cbv_f4(a9a0, 0x190u);
        float2 cc0 = float2(cbv_f(b1c0, 0xc0u), cbv_f(b1c0, 0xc4u));
        float2 c180 = float2(cbv_f(b1e0, 0x180u), cbv_f(b1e0, 0x184u));
        P float fx3 = sat(lmul(sa.x, rx3));                       // 0x9c0
        P float fy3 = sat(lmul(sa.y, ry3));                       // 0x9c8
        P float wt = sat(1.0f - c180.y);                          // 0x9e4
        P float ty = sat(mad(c190.y, -cc0.y, c190.w));            // 0x9ec
        P float tx = sat(mad(c190.x, -cc0.x, c190.z));            // 0x9f4
        Texture2D<float4> t920 = ResourceDescriptorHeap[sA_920];
        float sz = t920.SampleLevel(samp_a, float2(tx, ty), 0.0f).z;    // 0xa10
        P float sk = lmul(asfloat(0x40bf4000u), c180.x);          // 0xa1c
        sz = lmul(sk, sz);                                        // 0xa2c
        P float dxx = ea.x - sa.x;                                // 0xa30
        sb = float3(mad(fx3, sz, sa.x), mad(fy3, sz, sa.y), mad(fz, sz, sa.z));    // 0xa34-0xa44
        sck = 1.0f;                                               // 0xa4c
        eb = float3(mad(wt, dxx, sb.x), mad(wt, dyy, sb.y), mad(wt, dzz, sb.z));   // 0xa54-0xa64
    }
    k.sc_a = sa; k.ex_a = ea; k.sc_b = sb; k.ex_b = eb; k.sc_k = sck;
    float3 c750 = cbv_f3(a980, 0x750u);
    k.g750 = c750.x;                                              // v40

    // 0xbe0-0xd24: the current's offset (uniform).
    float4 a344 = float4(raw_f(a1e0, 0x344u), raw_f(a1e0, 0x348u), raw_f(a1e0, 0x34cu), raw_f(a1e0, 0x350u));
    float4 cab8 = float4(cbv_f(a980, 0xab8u), cbv_f(a980, 0xabcu), cbv_f(a980, 0xac0u), cbv_f(a980, 0xac4u));
    float2 bc0 = float2(cbv_f(b1c0, 0xc0u), cbv_f(b1c0, 0xc4u));
    k.s40 = cab8.x; k.s41 = cab8.y;
    k.s60 = cbv_f(b1e0, 0xd4u);
    float s56f = cbv_f(b1e0, 0xe8u);
    P float iw = rcp_c(a344.z - a344.x);                          // 0xc18, 0xc40
    P float wy = lmul(-bc0.y - a344.y, iw);                       // 0xc28, 0xc44
    P float wx = lmul(-bc0.x - a344.x, iw);                       // 0xc20, 0xc48
    P float cy = lmul(asfloat(0x3dcccccdu), cab8.z);              // 0xc4c v47 (0xac0)
    P float sy0 = sat(wy);                                        // 0xc58
    P float sx0 = sat(wx);                                        // 0xc60
    P float cx = lmul(asfloat(0x3dcccccdu), cab8.w);              // 0xc78 v36 (0xac4)
    P float wk = 0.5f;                                            // 0xc84 v46
    if (wy == sy0 && wx == sx0) {                                 // 0xc6c-0xca4 (uniform)
        Texture2D<float4> t700 = ResourceDescriptorHeap[sA_700];
        float3 w3 = t700.SampleLevel(samp_b, float2(wx, wy), 0.0f).xyz;   // 0xcd4
        P float ex2 = mad(wx, 2.0f, -1.0f);                       // 0xcc8
        P float ey2 = mad(wy, 2.0f, -1.0f);                       // 0xce0
        P float e = fmax_c(abs(ex2), abs(ey2));                   // 0xcec
        e = sat(lmul(5.0f, 1.0f - e));                            // 0xcf8, 0xcfc
        P float ox2 = mad(2.0f, w3.x, -1.0f - cy);                // 0xcf4, 0xd0c
        P float oy2 = mad(2.0f, w3.y, -1.0f - cx);                // 0xce8, 0xd10
        P float oz2 = w3.z - 0.5f;                                // 0xd14
        cy = mad(ox2, e, cy);                                     // 0xd18
        cx = mad(oy2, e, cx);                                     // 0xd1c
        wk = mad(oz2, e, 0.5f);                                   // 0xd20
    }

    // 0xd28-0x13a8: phases, the sun, the hash, flags.
    Cbv b1a0 = cB_1a0;
    float2 c1d0 = float2(cbv_f(a980, 0x1d0u), cbv_f(a980, 0x1d4u));
    float s37 = raw_f(a1e0, 0x608u);
    float s36 = cbv_f(b1a0, 0x3cu);
    float s12a = cbv_f(b1a0, 0x88u), s13a = cbv_f(b1a0, 0x8cu);
    k.s83 = 0.0f;
    float s38 = cbv_f(b1a0, 0x158u);
    uint s14a = cbv_u(b1a0, 0x1c4u), s15a = cbv_u(b1a0, 0x1c8u);
    k.s72c = cbv_f(a980, 0x72cu);
    k.s75c = cbv_f(a980, 0x75cu);
    k.c760 = cbv_f4(a980, 0x760u);
    float g1 = c750.y, g2 = c750.z;                               // v44, v45 (s1, s2 of 0x750)
    P float h51 = lmul(0.5f, k.g750);                             // 0xd80
    P float h52 = lmul(0.5f, g2);                                 // 0xd84
    P float q49 = mad(g1, g1, 1.0f);                              // 0xd88
    P float q50 = mad(g2, g2, 1.0f);                              // 0xd90
    P float q54 = lmul(0.25f, g1);                                // 0xd98
    P float q53 = mad(h51, h51, 1.0f);                            // 0xda0
    P float q48 = mad(k.g750, k.g750, 1.0f);                      // 0xda8
    q49 = mad(-cs, g1, q49);                                      // 0xdb0
    q50 = mad(-cs, g2, q50);                                      // 0xdb8
    q53 = mad(-cs, h51, q53);                                     // 0xe04
    P float o51 = mad(-h51, h51, 1.0f);                           // 0xe0c
    q49 = log2(q49);                                              // 0xe14
    q48 = mad(-cs, k.g750, q48);                                  // 0xe18
    q53 = log2(q53);                                              // 0xe38
    q49 = lmul(1.5f, q49);                                        // 0xe50
    P float ux = mad(asfloat(0x3dcbb7e4u), s37, -bc0.x);          // 0xe5c
    P float uy = mad(asfloat(0x3dcbb7e4u), s37, -bc0.y);          // 0xe68
    q50 = log2(q50);                                              // 0xe74
    q53 = lmul(1.5f, q53);                                        // 0xe78
    ux = lmul(asfloat(0x3c5a740eu), ux);                          // 0xe80
    uy = lmul(asfloat(0x3c5a740eu), uy);                          // 0xe88
    q49 = exp2(q49);                                              // 0xe90
    Texture2D<float4> t4a0 = ResourceDescriptorHeap[sA_4a0];
    float swy = t4a0.SampleLevel(samp_e, float2(ux, uy), 0.0f).y; // 0xe94
    q53 = exp2(q53);                                              // 0xea0
    P float h35 = lmul(0.5f, g1);                                 // 0xea4
    P float o44 = mad(-g1, g1, 1.0f);                             // 0xea8
    q50 = lmul(1.5f, q50);                                        // 0xeb0
    cy = lmul(k.c760.y, cy);                                      // 0xeb8 v47
    q49 = rcp_c(q49);                                             // 0xebc
    cx = lmul(k.c760.y, cx);                                      // 0xec0 v36
    q53 = rcp_c(q53);                                             // 0xec4
    P float p44 = lmul(o44, q49);                                 // 0xec8
    q50 = exp2(q50);                                              // 0xecc
    P float p51 = lmul(o51, q53);                                 // 0xed0
    P float q53b = mad(h35, h35, 1.0f);                           // 0xed4
    p44 = lmul(asfloat(0x3da2f983u), p44);                        // 0xedc
    q48 = log2(q48);                                              // 0xee4
    q53b = mad(-cs, h35, q53b);                                   // 0xee8
    P float o35 = mad(-h35, h35, 1.0f);                           // 0xef0
    q50 = rcp_c(q50);                                             // 0xef8
    q53b = log2(q53b);                                            // 0xefc
    q48 = lmul(1.5f, q48);                                        // 0xf00
    q48 = exp2(q48);                                              // 0xf08
    q53b = lmul(1.5f, q53b);                                      // 0xf0c
    q53b = exp2(q53b);                                            // 0xf14
    q48 = rcp_c(q48);                                             // 0xf18
    q53b = rcp_c(q53b);                                           // 0xf1c
    P float p35 = lmul(o35, q53b);                                // 0xf20
    P float q53c = mad(h52, h52, 1.0f);                           // 0xf24
    p44 = mad(asfloat(0x3d22f983u), p35, p44);                    // 0xf2c
    q53c = mad(-cs, h52, q53c);                                   // 0xf34
    P float o52 = mad(-h52, h52, 1.0f);                           // 0xf3c
    P float q35 = lmul(0.25f, g2);                                // 0xf44
    P float o45 = mad(-g2, g2, 1.0f);                             // 0xf4c
    q53c = log2(q53c);                                            // 0xf54
    P float p45 = lmul(o45, q50);                                 // 0xf58
    p45 = lmul(asfloat(0x3da2f983u), p45);                        // 0xf5c
    q53c = lmul(1.5f, q53c);                                      // 0xf64
    q53c = exp2(q53c);                                            // 0xf6c
    q53c = rcp_c(q53c);                                           // 0xf70
    P float p52 = lmul(o52, q53c);                                // 0xf74
    P float q53d = lmul(0.25f, k.g750);                           // 0xf78
    p45 = mad(asfloat(0x3d22f983u), p52, p45);                    // 0xf80
    P float q49b = mad(q53d, q53d, 1.0f);                         // 0xf88
    P float o50 = mad(-q53d, q53d, 1.0f);                         // 0xf90
    P float sg = lmul(raw_f(b0, 0x130u), sunk);                   // 0xf98 (s69)
    q49b = mad(-cs, q53d, q49b);                                  // 0xf9c
    sg = lmul(a220_54, sg);                                       // 0xfa4
    q49b = log2(q49b);                                            // 0xfa8
    P float sungy = lmul(sg, sunc.y);                             // 0xfb0
    P float o54 = mad(-q54, q54, 1.0f);                           // 0xfb4
    sungy = lmul(s56f, sungy);                                    // 0xfbc
    q49b = lmul(1.5f, q49b);                                      // 0xfc0
    k.sun_g = sungy;                                              // 0xfc8 s75
    k.s83 = 0.5f - s38;                                           // 0xfcc, 0xfd8
    q49b = exp2(q49b);                                            // 0xfd4
    q49b = rcp_c(q49b);                                           // 0xfdc
    P float p49 = lmul(o50, q49b);                                // 0xfe0
    P float sr = lmul(raw_f(b0, 0x12cu), sunk);                   // 0xfe4 (s68)
    P float sbb = lmul(raw_f(b0, 0x134u), sunk);                  // 0xfe8 (s70)
    sr = lmul(a220_54, sr);                                       // 0xfec
    sbb = lmul(a220_54, sbb);                                     // 0xff0
    P float sunr = lmul(sr, sunc.x);                              // 0xff4
    P float sunb = lmul(sbb, sunc.z);                             // 0xff8
    P float q30 = mad(q54, q54, 1.0f);                            // 0xffc
    P float q50b = mad(q35, q35, 1.0f);                           // 0x1004
    sunr = lmul(s56f, sunr);                                      // 0x100c
    sunb = lmul(s56f, sunb);                                      // 0x1010
    q30 = mad(-cs, q54, q30);                                     // 0x1014
    q50b = mad(-cs, q35, q50b);                                   // 0x101c
    P float o35b = mad(-q35, q35, 1.0f);                          // 0x1024
    k.sun_r = sunr;                                               // 0x102c s74
    k.sun_b = sunb;                                               // 0x1030 s82
    q30 = log2(q30);                                              // 0x1034
    q50b = log2(q50b);                                            // 0x103c
    P float o40 = mad(-k.g750, k.g750, 1.0f);                     // 0x1040
    q30 = lmul(1.5f, q30);                                        // 0x104c
    P float p24 = lmul(o40, q48);                                 // 0x1054
    int casc = int(s13a);                                         // 0x1058, 0x1068
    P float p48 = lmul(asfloat(0x3da2f983u), p24);                // 0x106c
    q30 = exp2(q30);                                              // 0x105c
    q50b = lmul(1.5f, q50b);                                      // 0x1060
    q50b = exp2(q50b);                                            // 0x1078
    p48 = mad(asfloat(0x3d22f983u), p51, p48);                    // 0x107c
    q30 = rcp_c(q30);                                             // 0x1084
    p48 = mad(asfloat(0x3ca2f983u), p49, p48);                    // 0x1088
    q50b = rcp_c(q50b);                                           // 0x1090
    P float p29 = lmul(o54, q30);                                 // 0x1094
    p44 = mad(asfloat(0x3ca2f983u), p29, p44);                    // 0x1098
    P float p30 = lmul(o35b, q50b);                               // 0x10a0
    k.ph_db = mad(asfloat(0x3e0e9a52u), k.s72c, -p44);            // 0x10a4 v55
    p45 = mad(asfloat(0x3ca2f983u), p30, p45);                    // 0x10b0
    k.ph_dc = mad(asfloat(0x3e0e9a52u), k.s72c, -p45);            // 0x10b8 v56
    k.ph_a = p48; k.ph_b = p44; k.ph_c = p45;
    P float wv = mad(swy, 2.0f, -1.0f);                           // 0x10c8
    P float s86 = mad(swy, asfloat(0x3f19999au), asfloat(0xbe99999au));   // 0x10d0
    wv = mad(s37, 0.15915494f, wv);                               // 0x10dc
    k.s86 = s86;                                                  // 0x10e4
    uint a0 = uint(wv);                                           // 0x10e8, 0x10f0 s13
    k.s46 = fract_c(wv);                                          // 0x10ec, 0x10f4

    // 0x10f8-0x1300: the hash of the cell (uniform) for the caustics' offsets.
    const uint M = 0xc083c5u, C = 0x3c6ef35fu;
    uint h0 = C + (a0 & 0xffffffu) * M;
    uint h1 = C + ((a0 + 1u) & 0xffffffu) * M;
    uint h2 = C + (h0 & 0xffffffu) * M;
    uint h3 = C + (h1 & 0xffffffu) * M;
    h0 = h0 + (h2 & 0xffffffu) * M;
    h1 = h1 + (h3 & 0xffffffu) * M;
    uint x29 = h0 ^ (h0 >> 12u);
    h2 = h2 + (h0 & 0xffffffu) * M;
    h3 = h3 + (h1 & 0xffffffu) * M;
    uint x30 = h1 ^ (h1 >> 12u);
    uint x35 = h3 ^ (h3 >> 12u);
    uint x31 = h2 ^ (h2 >> 12u);
    x30 = mad_u24(M, x35, x30);                                   // 0x1218
    x29 = mad_u24(M, x31, x29);                                   // 0x1228
    x31 = mad_u24(M, x29, x31);                                   // 0x124c
    uint y29 = (x29 & 0xffffffu) ^ (x29 >> 12u);                  // 0x1258, 0x125c, 0x1290
    x35 = mad_u24(M, x30, x35);                                   // 0x1278
    uint y52 = (x30 & 0xffffffu) ^ (x30 >> 12u);                  // 0x1284, 0x128c, 0x12a4
    uint y31 = (x31 & 0xffffffu) ^ (x31 >> 12u);                  // 0x12a8, 0x12b0, 0x12cc
    uint y35 = (x35 & 0xffffffu) ^ (x35 >> 12u);                  // 0x12b4, 0x12b8, 0x12e0
    k.bitf = s44 != 0u ? 1.0f : 0.0f;                             // 0x1224, 0x1248
    k.bitn = 1.0f - k.bitf;                                        // 0x1270, 0x129c
    P float t51 = lmul(k.s46, cy);                                // 0x12a0
    P float f50 = float(y29);                                     // 0x12c0
    k.j49 = mad(asfloat(0x33800000u), f50, -t51);                 // 0x12e4
    P float s46m = k.s46 + -1.0f;                                 // 0x12f0
    P float t53 = lmul(s46m, cx);                                 // 0x1318
    P float t47 = lmul(s46m, cy);                                 // 0x131c
    P float t36 = lmul(k.s46, cx);                                // 0x132c
    k.j53 = mad(asfloat(0x33800000u), float(y35), -t53);          // 0x1330
    k.j50 = mad(asfloat(0x33800000u), float(y52), -t47);          // 0x1340
    k.j51 = mad(asfloat(0x33800000u), float(y31), -t36);          // 0x1354
    k.amb = cbv_f(b1e0, 0x8cu);                                   // 0x123c, 0x12fc
    k.s778 = cbv_f(a980, 0x778u);                                 // 0x12c4
    k.b170 = cbv_f3(b1e0, 0x170u);   // 0x12d0
    k.s794 = cbv_f(a980, 0x794u);                                 // 0x12d8
    k.below = -s10c8 >= k.level;                                  // 0x1308
    k.fog = cbv_u(b1e0, 0xc4u) != 0u;                             // 0x1198
    k.s58 = cbv_f(b1e0, 0xc8u); k.s59 = cbv_f(b1e0, 0xccu);
    k.a20 = cbv_f4(b1a0, 0x20u);        // 0xdd4
    k.a230 = cbv_f4(b1a0, 0x230u);    // 0xdfc
    k.f3c = asuint(s36) != 0u;                                    // 0x11a8
    k.fc8 = (s15a & 2u) == 0u;                                    // 0x11b8-0x11c8
    k.f1c4 = s14a != 0u;                                          // 0x11cc
    k.f88 = asuint(s12a) != 0u;                                   // 0x11dc
    k.casc3 = casc == 3;                                          // 0x11f4
    k.f3c3 = s36 == 3.0f;                                         // 0x136c
    k.f778 = k.s778 > 0.0f;                                       // 0x1380
    k.fx = cells_of(uint(lmul(c1d0.x, k.u)), pixel.x, cbv_f(b1e0, 0x28u), c1d0.x);   // 0x1360, 0x1394 v31
    k.fy = cells_of(uint(lmul(c1d0.y, k.v)), pixel.y, cbv_f(b1e0, 0x2cu), c1d0.y);   // 0x1364, 0x1388 v35
    Buffer<float4> tc0 = ResourceDescriptorHeap[sA_c0];
    k.maxd = h_lo(asuint(tc0.Load(1024).x));
    k.filter = (raw_u(a1e0, 0x70cu) & 0x200000u) != 0u;
    k.wave_k = sat(lmul(k.c760.x, wk));                           // 0x138c v52
    k.ph_da = mad(asfloat(0x3e0e9a52u), k.s72c, -p48);            // 0x1398 v54
    return k;
}

#define MARCH_PASSES 8u
#define MARCH_POWER 1.25f
#define VOLUME_S sB_120
#define VOLUME_T sB_140
#include "water_march.hlsli"

// The greatest key of the copies so far: a copy whose greatest lies under it has no writing lane and stores no slice, as on
// the console, which does not clear its word between the copies (0x3ec, 0x444, 0x45c, 0x4170).
static uint best;

// One copy of the program (0x1e4-0x4ba4 for the first; 0x4bb0, 0x9568, 0xdef8 the others): every thread of
// the group calls it, `inc` says whether the thread is one of the copy's lanes.
void run_copy(bool inc, uint lx, uint ly)
{
    uint key = (half_bits(K.dist) << 16u) | (ly << 4u) | (lx << 1u) | 1u;   // 0x3ac-0x3ec
    Start start = meet_start(inc, inc, key, key);
    bool writer = start.far_key > best;
    best = max(best, start.far_key);
    bool chosen = inc && key == best;                             // 0x444, 0x45c, 0xc90: the lane that writes

    Cbv b1c0 = cB_1c0;
    Cbv b1a0 = cB_1a0;
    Raw a180 = rA_180;
    Raw a1e0 = rA_1e0;
    float3 cam = cbv_f3(b1c0, 0xc0u);

    P float3 T = 1.0f;                                            // v22, v23, v29
    P float3 S = 0.0f;                                            // v24, v30, v36
    votes = writer ? 3u : 1u;

    for (uint i = 0u; i < MARCH_PASSES && (votes & 1u) != 0u; i++) {   // s47, 0x13c8-0x42a0
        // 0x148c-0x1fd8: the medium at the sample, the sun, the ambient.
        P float3 sc = 0.0f;                                       // v60, v61, v62
        P float3 sun = 0.0f;                                      // v72, v73, v74
        P float3 amb = 0.0f;                                      // v75, v76, v77
        P float3 ext = 0.0f;                                      // v66, v67, v65: extinction
        uint c13 = 0u;
        accP = 0.0f;
        if (alive) {
            rp = float3(lmul(tt, K.ray.x), lmul(tt, K.ray.y), lmul(tt, K.ray.z));   // 0x1494-0x149c
            P float wz = mad(tt, K.ray.z, -cam.z);                // 0x14ac v77
            P float wx = mad(tt, K.ray.x, -cam.x);                // v69
            P float wy = mad(tt, K.ray.y, -cam.y);                // v70
            P float v71 = K.level - wz;
            dep = fmax_c(0.0f, v71);                              // 0x14c8 v64
            P float fog = 1.0f;
            if (K.fog) {
                fog = lmul(K.s58, dep);
                fog = min(1.0f, fog);
                fog = mad(fog, K.s59, 1.0f);
            }
            P float ox = wx - K.b170.x;                           // 0x14e0
            P float oy = wy - K.b170.y;
            P float k65 = lmul(K.s60, fog);
            P float qx = lmul(K.b170.z, ox);                      // v68
            P float qy = lmul(K.b170.z, oy);                      // v72
            sc = float3(lmul(k65, K.sc_a.x), lmul(k65, K.sc_a.y), lmul(k65, K.sc_a.z));
            P float m66 = mad(qx, 2.0f, -1.0f);
            P float m67 = mad(qy, 2.0f, -1.0f);
            P float e74 = 1.0f - abs(m66);
            P float e75 = 1.0f - abs(m67);
            ext = float3(lmul(k65, K.ex_a.x), lmul(k65, K.ex_a.y), lmul(k65, K.ex_a.z));
            e74 = sat(fmin_c(e74, e75) * 4.0f);                   // 0x1534
            P float v73 = 0.0f, v75 = 0.0f;
            if (0.0f < e74) {
                Texture2D<float4> te0 = ResourceDescriptorHeap[sB_e0];
                float2 m = te0.SampleLevel(samp_d, float2(qx, qy), 0.0f).xy;   // 0x156c
                P float k68 = lmul(asfloat(0x404c0000u), e74);
                v73 = lmul(m.x, e74);
                v75 = lmul(k68, m.y);
            }
            P float r68 = rcp_c(v75);
            P float d72 = dep - v75;
            P float bz = K.sc_b.z - sc.z;
            P float bw = K.ex_b.z - ext.z;
            r68 = lmul(d72, r68);
            r68 = sat(lmul(1.5f, r68));
            v73 = mad(-r68, v73, v73);
            P float bx = K.sc_b.x - sc.x;
            P float bl = sat(lmul(v73, K.sc_k));                  // 0x15c8 v72
            P float by = K.sc_b.y - sc.y;
            sc.z = mad(bl, bz, sc.z);
            sc.y = mad(bl, by, sc.y);
            sc.x = mad(bl, bx, sc.x);
            P float ex_ = K.ex_b.x - ext.x;
            P float ey_ = K.ex_b.y - ext.y;
            ext.z = mad(bl, bw, ext.z);
            P float mx3 = fmax_c(fmax_c(sc.x, sc.y), sc.z);       // 0x15ec v75
            ext.x = mad(bl, ex_, ext.x);
            ext.y = mad(bl, ey_, ext.y);
            P float h = sat(lmul(K.s40, mx3));                    // 0x15fc
            h = lmul(h, h);
            P float phx = mad(h, K.ph_da, K.ph_a);                // v74
            P float phy = mad(h, K.ph_db, K.ph_b);                // v73
            P float phz = mad(h, K.ph_dc, K.ph_c);                // v72
            phk = mad(K.g750, -h, K.g750);                        // 0x1620 v68

            // 0x162c-0x1bcc: the sun's shadow.
            P float sh = 0.0f;                                    // v76
            if (K.f3c) {
                P float tx = trunc(lmul(asfloat(0x3d000000u), wx));
                P float ty = trunc(lmul(asfloat(0x3d000000u), wy));
                float4 cd0 = cbv_f4(b1c0, 0xd0u);
                uint cdc = asuint(cd0.w);
                P float lox = float(int(cdc << 16u) >> 16);       // 0x1684
                P float loy = float(int(cdc) >> 16);              // 0x1694
                P float sx = wx - cd0.x;                          // 0x168c v79
                P float sy = wy - cd0.y;                          // v78
                sx = mad(asfloat(0xc2000000u), tx, sx);
                tx = tx - lox;
                P float sz = wz - cd0.z;                          // v77
                sy = mad(asfloat(0xc2000000u), ty, sy);
                ty = ty - loy;
                sx = mad(asfloat(0x42000000u), tx, sx);
                sy = mad(asfloat(0x42000000u), ty, sy);
                float4 m210 = cbv_f4(b1a0, 0x210u);
                float4 m220 = cbv_f4(b1a0, 0x220u);
                P float cu = lmul(m210.x, sx);
                P float cv = lmul(m220.x, sx);
                P float cw = lmul(K.a230.x, sx);
                cu = mad(m210.y, sy, cu);
                cv = mad(m220.y, sy, cv);
                cw = mad(K.a230.y, sy, cw);
                cu = mad(m210.z, sz, cu);
                cv = mad(m220.z, sz, cv);
                cw = mad(K.a230.z, sz, cw);
                cu = m210.w + cu;                                 // 0x1700 v85
                cv = m220.w + cv;                                 // v86
                cw = K.a230.w + cw;                               // v76
                P float ux = mad(cu, 2.0f, -1.0f);
                P float uy = mad(cv, 2.0f, -1.0f);
                float3 cs3 = 0.0f;                                // v82..v84
                P float cf = 1.0f;                                // v80
                if (abs(ux) <= 1.0f && abs(uy) <= 1.0f) {
                    Texture2D<float4> t680 = ResourceDescriptorHeap[sA_680];
                    cs3 = t680.SampleLevel(samp_b, float2(cu, cv), 1.0f).xyz;    // 0x1780
                    cf = fmax_c(abs(ux), abs(uy));
                    cf = cf + asfloat(0xbf666666u);
                    cf = sat(lmul(10.0f, cf));
                }
                P float cl = mad(cs3.y, cw, -cs3.x);              // 0x17b8
                cl = fmax_c(0.0f, cl);
                cl = fmin_c(cs3.z, cl);
                cl = lmul(asfloat(0xbfb8aa3bu), cl);
                cl = exp2(cl);
                float a244 = raw_f(a180, 0x244u), a248 = raw_f(a180, 0x248u);
                cl = sat(cl + a248);                              // 0x1808
                P float d87 = a244 - cl;
                float4 m00 = float4(cbv_f3(b1a0, 0x0u), 0.0f);
                float4 m10 = float4(cbv_f3(b1a0, 0x10u), 0.0f);
                P float px = lmul(m00.x, sx);
                P float py = lmul(m00.y, sx);
                P float pz = lmul(m00.z, sx);
                px = mad(m10.x, sy, px);
                py = mad(m10.y, sy, py);
                pz = mad(m10.z, sy, pz);
                px = mad(K.a20.x, sz, px);
                py = mad(K.a20.y, sz, py);
                cl = mad(d87, cf, cl);                            // 0x1858
                pz = mad(K.a20.z, sz, pz);
                bool depthc = K.fc8 && K.f1c4;                    // first lane 0x1860: made from scalars
                bool fade_on = K.fc8 ? K.f88 : true;              // first lane 0x1874
                P float cx[4], cy[4], cz[4], cr[4];
                [unroll] for (uint c = 0u; c < 4u; c++) {
                    uint o = c << 4u;
                    float3 scl = cbv_f3(b1a0, o + 0x90u);
                    float3 off = cbv_f3(b1a0, o + 0xd0u);
                    cx[c] = mad(scl.x, px, off.x);
                    cy[c] = mad(scl.y, py, off.y);
                    cz[c] = mad(scl.z, pz, off.z);
                    cr[c] = fmax_c(abs(cx[c]), abs(cy[c]));
                    if (depthc) {
                        P float e = -0.5f + cz[c];
                        e = abs(e) + asfloat(0xbecccccdu);
                        e = fmax_c(0.0f, e);
                        e = lmul(asfloat(0x40a00001u), e);
                        cr[c] = fmax_c(e, cr[c]);
                    }
                }
                uint bits = 8u;                                   // 0x18b8
                if (K.s83 > cr[0]) bits = raw_u(a1e0, 0x52cu) == 0x3f800000u ? 9u : 8u;
                bits = K.s83 > cr[1] ? (bits | 2u) : bits;
                bits = K.s83 > cr[2] ? (bits | 4u) : bits;
                int ci = int(firstbitlow(bits));                  // 0x1a50
                bool c1 = ci == 1, c2 = ci == 2, c3 = ci == 3;
                P float yy = c1 ? cy[1] : cy[0];
                P float xx = c1 ? cx[1] : cx[0];
                P float fc = float(ci);
                P float zz = c1 ? cz[1] : cz[0];
                yy = c2 ? cy[2] : yy;
                xx = c2 ? cx[2] : xx;
                P float fc5 = 0.5f + fc;
                zz = c2 ? cz[2] : zz;
                yy = c3 ? cy[3] : yy;
                xx = c3 ? cx[3] : xx;
                zz = c3 ? cz[3] : zz;
                yy = fc5 + yy;
                xx = 0.5f + xx;
                P float vv = lmul(0.25f, yy);
                P float fade = 0.0f;                              // v86
                if (fade_on) {
                    bool sel = !K.fc8 ? K.casc3 : K.f3c3;         // 0x1ae8-0x1b14
                    P float m = fmin_c(fmin_c(cr[0], cr[1]), cr[2]);   // 0x1aec v_min3
                    m = min(1.0f, m);
                    P float m3 = fmin_c(m, cr[3]);
                    m = sel ? m : m3;
                    m = sat(mad(m, asfloat(0x41855556u), asfloat(0xc0e00000u)));
                    fade = lmul(m, m);
                }
                P float shv = 1.0f;                               // v77
                if (1.0f > fade) {
                    P float f01 = lmul(asfloat(0x3dcccccdu), fc);
                    P float w71 = fmax_c(0.0f, v71);
                    P float f005 = lmul(asfloat(0x3d4ccccdu), fc);
                    P float bias = w71 < f01 ? f005 : 0.0f;
                    float bw = cbv_f(b1a0, (((uint(ci) + 9u) * 16u) + 8u) & 0xfffffffcu);   // 0x1b84 idxen, offset 8
                    zz = mad(-bias, bw, zz);
                    Texture2D<float4> t80 = ResourceDescriptorHeap[sB_80];
                    shv = t80.SampleCmpLevelZero(samp_f, float2(xx, vv), zz);        // 0x1ba8
                    P float om = 1.0f - shv;
                    shv = mad(om, fade, shv);
                }
                sh = lmul(shv, cl);                               // 0x1bc8
            }

            // 0x1bd0-0x1da4: the caustics.
            P float sz4 = max(asfloat(0x38d1b717u), K.sun_dir.z);
            P float v84c = sat(lmul(K.s41, mx3));
            P float3 cau = 1.0f;                                  // v75, v78, v79
            sz4 = rcp_c(sz4);
            P float plen = lmul(dep, sz4);                        // v77
            P float fd = tt + asfloat(0xc1c80000u);
            fd = sat(lmul(asfloat(0x3d23d70au), fd));
            fd = fmax_c(fd, v84c);                                // 0x1c10 v71
            if (1.0f > fd) {
                P float ox2 = lmul(K.sun_dir.x, plen);
                P float oy2 = lmul(K.sun_dir.y, plen);
                P float kk = lmul(K.c760.z, plen);
                if (K.f778) {
                    P float q = lmul(K.s778, plen);
                    q = max(asfloat(0x38d1b717u), q);
                    q = rcp_c(q);
                    kk = q + kk;
                }
                P float km = kk + -1.0f;
                P float c83 = lmul(K.wave_k, km);
                P float c85 = mad(K.wave_k, km, 1.0f);
                if (0.0f < c85) {
                    P float lv = lmul(K.s794, tt);
                    P float l2 = mad(asfloat(0x43fa0000u), v84c, 1.0f);
                    P float cy2 = K.s86 + wy;
                    P float cx2 = K.s86 + wx;
                    int li = int(lv);
                    l2 = lmul(l2, plen);
                    cy2 = cy2 + oy2;
                    cx2 = cx2 + ox2;
                    li = li + 1;
                    l2 = mad(l2, K.c760.w, 1.0f);
                    P float u82 = mad(K.c760.y, cy2, K.j51);
                    P float u84 = mad(K.c760.y, cx2, K.j49);
                    P float flv = float(li);
                    l2 = log2(l2);
                    P float u69 = mad(K.c760.y, cx2, K.j50);
                    P float u70 = mad(K.c760.y, cy2, K.j53);
                    flv = log2(flv);
                    flv = fmax_c(flv, l2);
                    Texture2D<float4> t8e0 = ResourceDescriptorHeap[sA_8e0];
                    float3 ca = t8e0.SampleLevel(samp_e, float2(u69, u70), flv).xyz;   // 0x1d08
                    float3 cb = t8e0.SampleLevel(samp_e, float2(u84, u82), flv).xyz;   // 0x1d14
                    P float dxa = ca.x - cb.x;
                    P float dya = ca.y - cb.y;
                    P float dza = ca.z - cb.z;
                    P float w80 = sat(mad(K.wave_k, c83, 1.0f));
                    P float qx2 = mad(dxa, K.s46, cb.x);
                    P float qy2 = mad(dya, K.s46, cb.y);
                    P float qz2 = mad(dza, K.s46, cb.z);
                    P float n82 = mad(-K.s75c, qx2, 1.0f);
                    P float m75 = lmul(K.s75c, qx2);
                    P float n69 = mad(-K.s75c, qy2, 1.0f);
                    P float m78 = lmul(K.s75c, qy2);
                    P float n70 = mad(-K.s75c, qz2, 1.0f);
                    P float m79 = lmul(K.s75c, qz2);
                    m75 = mad(n82, w80, m75);
                    n82 = mad(-n82, w80, n82);
                    m78 = mad(n69, w80, m78);
                    n69 = mad(-n69, w80, n69);
                    m79 = mad(n70, w80, m79);
                    n70 = mad(-n70, w80, n70);
                    m75 = mad(n82, fd, m75);
                    m78 = mad(n69, fd, m78);
                    m79 = mad(n70, fd, m79);
                    cau = float3(m75, m78, m79);
                }
            }

            // 0x1dac-0x1e44: the sun's in-scatter.
            ek = float3(lmul(asfloat(0xbfb8aa3bu), ext.x), lmul(asfloat(0xbfb8aa3bu), ext.y), lmul(asfloat(0xbfb8aa3bu), ext.z));
            P float pr = lmul(K.sun_r, phx);
            P float pg = lmul(K.sun_g, phy);
            P float a80 = lmul(ek.x, plen);
            P float a82 = lmul(ek.y, plen);
            P float a77 = lmul(ek.z, plen);
            P float pb = lmul(K.sun_b, phz);
            P float f83 = sat(lmul(asfloat(0x3b800000u), tt));
            pr = lmul(pr, sh);
            pg = lmul(pg, sh);
            a80 = exp2(a80);
            pb = lmul(pb, sh);
            P float s76 = sat((f83 + -0.5f) * 2.0f);              // 0x1df8 clamp mul:2
            pr = lmul(pr, cau.x);
            pg = lmul(pg, cau.y);
            a82 = exp2(a82);
            P float pb2 = lmul(pb, cau.z);
            P float s78 = mad(s76, -2.0f, 3.0f);
            P float s79 = lmul(s76, s76);
            a77 = exp2(a77);
            sun = float3(lmul(pr, a80), lmul(pg, a82), lmul(pb2, a77));
            P float sm = lmul(s79, s78);                          // 0x1e38 v75

            // 0x1e48-0x1fd8: the ambient.
            P float ar = 0.0f, ag = 0.0f, ab = 0.0f;              // v76, v78, v77
            if (1.0f > sm) {
                Raw a120 = rA_120;
                P float om = 1.0f - sm;
                float a400 = raw_f(a180, 0x400u), a404 = raw_f(a180, 0x404u);
                float a120_0 = raw_f(a120, 0x0u);
                P float w = mad(a404, tt, 1.0f);
                w = log2(w);
                w = lmul(a400, w);
                w = fmax_c(0.0f, w);
                Texture3D<float4> t800 = ResourceDescriptorHeap[sA_800];
                float3 s3 = t800.SampleLevel(samp_b, float3(K.u, K.v, w), 0.0f).xyz;  // 0x1eb0
                P float r = lmul(asfloat(0x3f62dfcfu), s3.x);
                P float g = lmul(asfloat(0x3f62dfcfu), s3.y);
                P float b = lmul(asfloat(0x3f62dfcfu), s3.z);
                r = fmax_c(0.0f, r);
                g = fmax_c(0.0f, g);
                b = fmax_c(0.0f, b);
                r = lmul(r, om);
                g = lmul(g, om);
                b = lmul(b, om);
                ar = lmul(a120_0, r);
                ag = lmul(a120_0, g);
                ab = lmul(a120_0, b);
            }
            if (K.below && 0.0f < sm) {
                Raw a120 = rA_120;
                P float ws = lmul(asfloat(0x3f62dfcfu), sm);
                float a7cc = raw_f(a180, 0x7ccu), a7d0 = raw_f(a180, 0x7d0u);
                float a120_8 = raw_f(a120, 0x8u);
                Texture2DArray<float4> t4e0 = ResourceDescriptorHeap[sA_4e0];
                float3 s3 = t4e0.SampleLevel(samp_b, float3(a7cc, a7d0, 0.0f), 0.0f).xyz;   // 0x1f84
                P float e = lmul(asfloat(0xbfb8aa3bu), dep);
                P float eb = lmul(e, ext.z);
                P float eg = lmul(e, ext.y);
                P float er = lmul(e, ext.x);
                eb = exp2(eb);
                er = exp2(er);
                eg = exp2(eg);
                P float sb_ = lmul(ws, s3.z);
                P float sg = lmul(ws, s3.y);
                P float sr = lmul(ws, s3.x);
                sg = lmul(a120_8, sg);
                sr = lmul(a120_8, sr);
                sb_ = lmul(a120_8, sb_);
                ag = mad(sg, eg, ag);
                ar = mad(sr, er, ar);
                ab = mad(sb_, eb, ab);
            }

            // 0x1fdc-0x21ec: the cluster of the sample, for samples within the clusters' range.
            P float ib = lmul(asfloat(0x3ea2f983u), ab);
            P float ir = lmul(asfloat(0x3ea2f983u), ar);
            P float ig = lmul(asfloat(0x3ea2f983u), ag);
            amb = float3(lmul(K.amb, ir), lmul(K.amb, ig), lmul(K.amb, ib));   // 0x203c-0x2044
            if (inr) {
                Raw b40 = rB_40;
                uint d518 = raw_u(a1e0, 0x518u), d514 = raw_u(a1e0, 0x514u), d510 = raw_u(a1e0, 0x510u);
                float b44 = raw_f(b40, 0x44u), b48 = raw_f(b40, 0x48u), b34 = raw_f(b40, 0x34u);
                uint qy = udiv_c(uint(lmul(b48, K.v)), d518);    // 0x2100-0x2138
                uint qx = udiv_c(uint(lmul(b44, K.u)), d518);    // 0x213c-0x218c
                uint y83 = d514 * qy;                             // 0x2148
                Texture2D<float4> t5a0 = ResourceDescriptorHeap[sA_5a0];
                float zf = t5a0.Load(int3(qx, qy, 0)).y;          // 0x2194
                uint x85 = (d514 * qx) * d510;                    // 0x21a0, 0x21a8
                P float zr = med3(zf, b34, K.maxd);
                zr = rcp_c(zr);
                zr = sat(lmul(tt, zr));
                zr = lmul(float(d514), zr);
                uint zi = min(uint(zr), d514 - 1u);               // 0x21d8
                uint cidx = y83 + zi + x85;                       // 0x21dc
                c13 = cidx * 13u;                                 // 0x21e4, 0x21ec
            }
        }

        if (inr) walk_lights(c13, lights.x, lights.y, 0.0f);      // 0x21f4-0x3d2c

        // 0x3dfc-0x3ea4: the step.
        P float3 Sn = 0.0f, Tn = 0.0f;
        if (alive) {
            P float k57 = lmul(asfloat(0xbfb8aa3bu), seg);
            P float lx_ = amb.x + sun.x;
            P float ly_ = amb.y + sun.y;
            P float lz_ = amb.z + sun.z;
            P float x64 = lmul(k57, ext.x);
            P float x68 = lmul(k57, ext.y);
            P float x57 = lmul(k57, ext.z);
            lx_ = lx_ + accP.x;
            ly_ = ly_ + accP.y;
            x64 = exp2(x64);
            P float m65 = max(asfloat(0x358637bdu), ext.z);
            P float m66 = max(asfloat(0x358637bdu), ext.x);
            P float m67 = max(asfloat(0x358637bdu), ext.y);
            lz_ = lz_ + accP.z;
            x68 = exp2(x68);
            lx_ = lmul(sc.x, lx_);
            ly_ = lmul(sc.y, ly_);
            lz_ = lmul(sc.z, lz_);
            x57 = exp2(x57);
            P float o61 = 1.0f - x64;
            P float o62 = 1.0f - x68;
            P float r63 = rcp_c(m66);
            lx_ = lmul(lx_, o61);
            Tn.x = lmul(x64, T.x);
            ly_ = lmul(ly_, o62);
            P float r66 = rcp_c(m67);
            P float o67 = 1.0f - x57;
            Tn.y = lmul(x68, T.y);
            P float r65 = rcp_c(m65);
            lz_ = lmul(lz_, o67);
            lx_ = lmul(lx_, r63);
            Tn.z = lmul(x57, T.z);
            ly_ = lmul(ly_, r66);
            Sn.x = mad(lx_, T.x, S.x);
            lz_ = lmul(lz_, r65);
            Sn.y = mad(ly_, T.y, S.y);
            Sn.z = mad(lz_, T.z, S.z);
            // A step that comes out as no number is not taken: one lane's would be in the sums of all 64.
            if (!(finite(Sn) && finite(Tn))) { Sn = S; Tn = T; }
        }

        meet_pass(i, chosen, Sn, Tn, S, T);                       // 0x3eac-0x4270
    }

    // 0x42ac-0x4af4: what lies past the march, and the last slices, to 250 past the distance.
    Raw a120 = rA_120;
    float a120_0 = raw_f(a120, 0x0u), a120_4 = raw_f(a120, 0x4u);
    P float3 left = S;
    if (inc) {
        Texture2D<float4> tc0 = ResourceDescriptorHeap[sB_c0];
        float3 far = tc0.SampleLevel(samp_c, float2(K.u, K.v), 0.0f).xyz;     // 0x46e0
        P float3 past;
        past.x = mad(a120_0, far.x, S.x);
        past.y = mad(a120_0, far.y, S.y);
        past.z = mad(a120_0, far.z, S.z);
        if (finite(past)) S = past;
    }
    P float far_end = asfloat(0x437a0000u) + K.dist;              // 0x49f0
    if (writer) meet_end(inc, chosen, left, S, T, far_end);

    // 0x4afc-0x4b6c: the outputs.
    if (inc) {
        RWTexture2D<float4> o180 = ResourceDescriptorHeap[sB_180];
        RWTexture2D<float4> o160 = ResourceDescriptorHeap[sB_160];
        P float dd = -0.5f + K.dither;
        P float m3 = fmax_c(fmax_c(K.dg, K.d0), K.d1);            // 0x4b10 v_max3
        P float ix = lmul(a120_4, S.x);
        P float iy = lmul(a120_4, S.y);
        P float iz = lmul(a120_4, S.z);
        P float tx = mad(asfloat(0x3a800000u), dd, T.x);
        P float ty = mad(asfloat(0x3a800000u), dd, T.y);
        P float tz = mad(asfloat(0x3a800000u), dd, T.z);
        bool none = 0.0f == m3;
        o180[uint2(K.px, K.py)] = float4(ix, iy, iz, 0.0f);      // 0x4b64
        o160[uint2(K.px, K.py)] = float4(none ? 0.0f : tx, none ? 0.0f : ty, none ? 0.0f : tz, 1.0f);   // 0x4b6c
    }
}

[numthreads(64, 1, 1)]
void main(uint3 gid : SV_GroupID, uint idx : SV_GroupIndex)
{
    uint lx = idx & 7u, ly = (idx >> 3u) & 7u;                    // console thread (v0, v1)
    if (idx == 0u) g_waves = 0u;

    // 0x2c-0x1e0: the near-plane mask's bits at the pixel and its neighbours pick the copy, 0 none.
    Raw b40 = raw(tbl_b(0x40u));
    Raw a1e0 = raw(tbl_a(0x1e0u));
    Cbv b1e0 = cbv(tbl_b(0x1e0u));
    uint2 pixel = gid.xy * 8u + uint2(lx, ly);                    // 0x44, 0x50
    P float v = float(pixel.y) + 0.5f;                            // 0x88-0x94
    P float u = float(pixel.x) + 0.5f;
    v = cbv_f(b1e0, 0x2cu) * v;                                   // 0xb0
    u = cbv_f(b1e0, 0x28u) * u;                                   // 0xb4
    P float qy = raw_f(b40, 0x48u) * v;                           // 0xc0
    P float qx = raw_f(b40, 0x44u) * u;                           // 0xc4
    uint my = uint(int(qy));
    uint mx = uint(int(qx));
    uint wmax = raw_u(a1e0, 0x384u) - 1u, hmax = raw_u(a1e0, 0x388u) - 1u;
    Texture2D<float4> mask = ResourceDescriptorHeap[min(tbl_a(0x720u), NULL_SLOT)];
    uint x0 = min(mx, wmax), y0 = min(my >> 4u, hmax);
    uint x1 = min(mx + 1u, wmax), y1 = min((my + 1u) >> 4u, hmax);
    uint bit0 = 1u << (my & 15u), bit1 = 1u << ((my + 1u) & 15u);
    uint m00 = asuint(mask.Load(int3(x0, y0, 0)).x), m10 = asuint(mask.Load(int3(x1, y0, 0)).x);   // 0xe8, 0x110
    uint m11 = asuint(mask.Load(int3(x1, y1, 0)).x), m01 = asuint(mask.Load(int3(x0, y1, 0)).x);   // 0x158, 0x19c
    uint copy = (m00 & bit0) != 0u ? 4u : (m10 & bit0) != 0u ? 3u : (m11 & bit1) != 0u ? 2u : (m01 & bit1) != 0u ? 1u : 0u;
    if (copy == 0u) {
        RWTexture2D<float4> o160 = ResourceDescriptorHeap[min(tbl_b(0x160u), NULL_SLOT)];
        o160[pixel] = 0.0f;                                       // 0x1d4
    }

    // One count tells each host wave its own number (low 8 bits: up to 16 waves), one OR the group which copies have a
    // lane; a group without any leaves here, before the views and the setup.
    uint copies = WaveActiveBitOr(1u << copy) & 0x1eu;
    GroupMemoryBarrierWithGroupSync();
    uint before = 0u;
    if (WaveIsFirstLane()) {
        uint unused;
        InterlockedOr(g_waves, copies << 8u, unused);
        InterlockedAdd(g_waves, 1u, before);
    }
    GroupMemoryBarrierWithGroupSync();
    copies = g_waves >> 8u;
    if (copies == 0u) return;
    wave_id = WaveReadLaneFirst(before) & 0xffu;
    wave_n = g_waves & 0xffu;
    meet_set = 0u;
    best = 0u;
    views_init();
    K = (Setup)0;
    if (copy != 0u) K = setup(pixel, float2(u, v));
    // The four copies are the same code (the listing's instructions, register names aside), run in this order.
    [loop] for (uint c = 1u; c <= 4u; c++) {
        if ((copies & (1u << c)) != 0u) run_copy(copy == c, lx, ly);
    }
}
