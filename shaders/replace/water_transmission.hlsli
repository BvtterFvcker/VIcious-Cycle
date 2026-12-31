// The water's in-scatter and transmittance over the half-size image and the froxel slices they feed. Three programs:
// - 6871d6e4b3ac9a10, CS_TransmissionVolumetrics: the full grid, a group for each 8 x 8 block of pixels;
// - 6f225b641c5b0708, CS_TransmissionVolumetrics_Tiled_LocalLights (TV_TILED_LOCAL_LIGHTS): a group for each entry of
//   the tile list 1aa247ed3653b616 makes, for one side of the depth test (user-data dword 6);
// - a10179ab7eda0dc3, CS_TransmissionVolumetrics_VolumePortalsOnly (TV_PORTALS_ONLY): the full grid without the pixels
//   whose first depth lies in front.
// Each group of 64 threads is one console wave (lane = y * 8 + x). The addresses at the lines are 6871d6e4b3ac9a10's.
//
// - Entry: the pixel and its two depth gathers. Pixels without water store "nothing scattered, all let through"; the
//   others belong to one of two copies of the console's code, which differ in register names only (run_copy). A group
//   without any leaves before the views and the setup.
// - setup(): what a lane works out before the march, without the other lanes.
// - run_copy(): the lane with the least near distance writes the first slices; a march of 6 segments, each sample with
//   the medium, the sun with its shadow and caustics, the ambient and the cluster's lights (light_one); the group's
//   averages go into each segment's slices through one lane, the one with the greatest far distance.
//
// Between lanes. The console takes sums, least and greatest values over its wave of 64; here each host wave takes its
// own and the waves meet in group memory (g_meet), one barrier a meeting: one before the march, one a pass, one after.
// A pass's meeting holds the sums, only where the lane that writes them marches, and what the next pass needs: whether
// a lane still marches, and the least first and the greatest last light. The sums add wave 0's and then the others'.
// The console walks the bits of the OR of the lanes' light words and a lane takes those in its own; here a lane walks
// its own word's bits of the same mask, lowest first: the same lights in the same order, so the views of a light's
// textures are indexed per lane. The detail shadow's exchanges are QuadReadAcrossDiagonal and QuadReadAcrossY over the
// lanes 4k..4k+3; a partner that does not march gives 0.
//
// Loops end where the console's do: the march at 6 segments or with no lane left; the light words at the greatest last
// light's; the bits of a word with none left; a light's planes at the record's count, at most 255; the slices at top,
// at most 67.
//
// Views and bounds. Each table entry is read once (views_init). A slot keeps min(word, 999999), an index from an
// address word (a light's maps) min(x, 606782), a raw or constant view's offset 2147483584, the cluster's words their
// element bound. A legacy multiply gives 0 where an operand is 0 (lmul); min, max and median order the two zeros as the
// console; a light or a step that comes out as no number is left out.

#include "water_views.hlsli"

// The views, each read from its table once at the start: the tables' lists do not change within a
// dispatch. A slot keeps its bound min(word, 999999).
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
static Cbv cA_9e0;
static Cbv cB_280;
static Cbv cB_2a0;
static Cbv cB_2c0;
static Cbv cB_2e0;
static uint sA_c0;
static uint sA_2c0;
static uint sA_2e0;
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
static uint sA_8a0;
static uint sA_8c0;
static uint sA_8e0;
static uint sA_900;
static uint sA_920;
static uint sB_60;
static uint sB_80;
static uint sB_a0;
static uint sB_c0;
static uint sB_e0;
static uint sB_120;
static uint sB_140;
static uint sB_180;
static uint sB_1a0;
static uint sB_1c0;
static uint sB_1e0;
static uint sB_200;
static uint sB_220;
static uint sB_240;
static uint sB_260;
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
    cA_9e0 = cbv(tbl_a(0x9e0u));
    cB_280 = cbv(tbl_b(0x280u));
    cB_2a0 = cbv(tbl_b(0x2a0u));
    cB_2e0 = cbv(tbl_b(0x2e0u));
    sA_c0 = min(tbl_a(0xc0u), NULL_SLOT);
    sA_2c0 = min(tbl_a(0x2c0u), NULL_SLOT);
    sA_2e0 = min(tbl_a(0x2e0u), NULL_SLOT);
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
    sA_8a0 = min(tbl_a(0x8a0u), NULL_SLOT);
    sA_8c0 = min(tbl_a(0x8c0u), NULL_SLOT);
    sA_8e0 = min(tbl_a(0x8e0u), NULL_SLOT);
    sA_900 = min(tbl_a(0x900u), NULL_SLOT);
    sA_920 = min(tbl_a(0x920u), NULL_SLOT);
    sB_60 = min(tbl_b(0x60u), NULL_SLOT);
    sB_80 = min(tbl_b(0x80u), NULL_SLOT);
    sB_a0 = min(tbl_b(0xa0u), NULL_SLOT);
    sB_c0 = min(tbl_b(0xc0u), NULL_SLOT);
    sB_e0 = min(tbl_b(0xe0u), NULL_SLOT);
    sB_120 = min(tbl_b(0x120u), NULL_SLOT);
    sB_140 = min(tbl_b(0x140u), NULL_SLOT);
    sB_180 = min(tbl_b(0x180u), NULL_SLOT);
    sB_1a0 = min(tbl_b(0x1a0u), NULL_SLOT);
    sB_1c0 = min(tbl_b(0x1c0u), NULL_SLOT);
    sB_1e0 = min(tbl_b(0x1e0u), NULL_SLOT);
    sB_200 = min(tbl_b(0x200u), NULL_SLOT);
    sB_220 = min(tbl_b(0x220u), NULL_SLOT);
    sB_240 = min(tbl_b(0x240u), NULL_SLOT);
    sB_260 = min(tbl_b(0x260u), NULL_SLOT);
}

// ---- what every lane of a copy computes before the march, without the other lanes (0x194-0x1f64) ----
struct Setup
{
    uint px, py;
    float u, v;
    float o19, o20;                  // the two depths the transmittance's output tests (0x57f4)
    float z21;                       // the near distance (LDS key 0x3b4)
    float dist;                      // the far distance (LDS key 0x408)
    float dlim;                      // the march's length
    float dither;
    float3 n;                        // the normalised ray
    float posx, posy, posz;          // z21 * ray
    float3 p0;                       // the near point less B+0x2a0 [0xc0..0xc8]
    float pl2;                       // |pos|^2
    float d37;
    float3 view;
    float mskv;
    float3 sa, ea, sb, eb;
    float sck;
    float bitf, bitn;
    float g750;
    float ph_a, ph_b, ph_c;
    float ph_da, ph_db, ph_dc;
    float sun_r, sun_g, sun_b;       // 0x1d78, 0x1d7c, 0x1e30 (first-lane reads 0x1e5c, 0x1da0, 0x1e54)
    float s46;
    float j67, j68, j69, j70;
    float wave_k;
    float s86;
    float lim;                       // 0x1c0c-0x1c98
    bool ds_in;                      // 0x166c
    float ds_t7, ds_p7, ds_ramp;     // at 0x1ba4
    uint ds_supply;                  // what the lanes outside 0x166c hold where the quad is read (0x15f8)
    uint fx, fy;
    bool below;                      // 0x1f14
    // values of the scalar registers
    float s75;                       // 0.5 - B+0x280 [0x158]
    float4 a20, a230;                // B+0x280 0x20..0x2c, 0x230..0x23c
    float3 b170;                     // B+0x2c0 0x170..0x178
    float fog_a, fog_b;              // B+0x2c0 0xc8, 0xcc
    float s72;                       // B+0x2c0 0xd0
    float surf;                      // the water's level the depth is measured from (0x2074)
    bool go;                         // the lane marches (0x428)
    float maxd;                      // the clusters' range
    bool filter;                     // A+0x1e0 0x70c bit 21: some lights are left out
    float amb;                       // B+0x2c0 0x8c
    float s48, s49;                  // A+0x980 0xab8, 0xabc
    float3 sun_dir;                  // A+0x180 0xec..0xf4
    float c760y, c760z, c760w;       // A+0x980 0x764..0x76c
    float s59, s60, s73;             // A+0x980 0x75c, 0x778, 0x794
    bool fog, f3c, fc8, f1c4, f88, casc3, f3c3, f778;
};

Setup setup(uint2 pixel, float2 uv, float4 g160, float4 g100)
{
    Setup k;
    Cbv b2c0 = cB_2c0;
    Raw b40 = rB_40;
    Raw a180 = rA_180;
    Raw a1e0 = rA_1e0;
    Cbv a980 = cA_980;

    k.px = pixel.x;
    k.py = pixel.y;
    k.u = uv.x;
    k.v = uv.y;
    P float m18 = fmax_c(fmax_c(fmax_c(g160.x, g160.y), g160.z), g160.w);   // 0x194, 0x1b0
    P float m19 = fmax_c(fmax_c(fmax_c(g100.x, g100.y), g100.z), g100.w);   // 0x19c, 0x1b4
#ifdef TV_PORTALS_ONLY
    const bool front = false;                                     // the entry leaves the others out
#else
    bool front = m18 > m19;                                       // 0x1b8: B+0x160 lies in front of B+0x100
#endif
    float4 g = front ? g160 : g100;                               // 0x1d8-0x1f0

    // 0x200-0x274: the least of the four depths (0 taken as 1) and its texel's offset.
    P float c19 = g.x != 0.0f ? g.x : 1.0f;
    P float c20 = g.y != 0.0f ? g.y : 1.0f;
    P float cz = g.z != 0.0f ? g.z : 1.0f;
    P float cw = g.w != 0.0f ? g.w : 1.0f;
    P float d21 = fmin_c(fmin_c(fmin_c(c19, c20), cz), cw);     // 0x220, 0x22c
    bool e0 = c19 == d21, e1 = c20 == d21, e2 = cz == d21, e3 = cw == d21;   // 0x230, 0x234, 0x248, 0x260
    P float o19 = e0 ? -0.5f : 0.0f;                              // 0x23c
    P float o20 = (e1 || e0) ? 0.5f : 0.0f;                       // 0x244, 0x24c
    o19 = (e2 || e1) ? 0.5f : o19;                                // 0x254, 0x258
    P float off33 = e3 ? -0.5f : o19;                             // 0x268: the u offset
    P float off34 = (e3 || e2) ? -0.5f : o20;                     // 0x270, 0x274: the v offset
    float b4c = raw_f(b40, 0x4cu), b50 = raw_f(b40, 0x50u);
    P float ou = mad(b4c, off33, k.u);                            // 0x2b0, 0x38c
    P float ov = mad(b50, off34, k.v);                            // 0x2b8, 0x394
    P float d20 = 0.0f;                                           // 0x2d0, 0x2f4
    uint marks = 1u;                                              // 0x330
    if (front) {                                                  // 0x27c
        Texture2D<float4> tc0 = ResourceDescriptorHeap[sB_c0];
        float w = tc0.SampleLevel(samp_a, float2(ou, ov), 0.0f).w;        // 0x2c8
        marks = (uint(lmul(asfloat(0x437f0000u), w)) >> 7u) & 1u;           // 0x2d8-0x2e4
    } else if (0.0f != m18) {                                     // 0x2fc
        P float a = g160.x == 0.0f ? 1.0f : g160.x;
        P float b = g160.y == 0.0f ? 1.0f : g160.y;
        P float c = g160.z == 0.0f ? 1.0f : g160.z;
        P float d = g160.w == 0.0f ? 1.0f : g160.w;
        d20 = fmin_c(fmin_c(fmin_c(a, b), c), d);                 // 0x320, 0x328
    }

    // 0x338-0x560: the distances, the ray, the dither.
    float4 b28 = float4(raw_f(b40, 0x28u), raw_f(b40, 0x2cu), raw_f(b40, 0x30u), raw_f(b40, 0x34u));
    Texture2D<float4> te0 = ResourceDescriptorHeap[sB_e0];
    Texture2D<float4> t60 = ResourceDescriptorHeap[sB_60];
    Texture2DArray<float4> noise = ResourceDescriptorHeap[sA_780];
    float s25e = te0.SampleLevel(samp_a, float2(k.u, k.v), 0.0f).y;               // 0x37c
    float b8 = raw_f(b40, 0x8u), bc = raw_f(b40, 0xcu);
    P float k1 = bc + 1.0f;                                       // 0x384
    k.o19 = t60.SampleLevel(samp_a, float2(ou, ov), 0.0f).x;      // 0x3a0
    P float r21 = rcp_c(k1 - d21);                                // 0x39c, 0x3ac
    k.z21 = lmul(b8, r21);                                        // 0x3b0
    d20 = fmax_c(d20, s25e);                                      // 0x3cc
    k.o20 = d20;
    P float r20 = rcp_c(k1 - d20);                                // 0x3d0, 0x3e0
    P float r19 = rcp_c(k1 - k.o19);                              // 0x3dc, 0x3e4
    P float z20 = lmul(b8, r20);                                  // 0x3e8
    P float z19 = lmul(b8, r19);                                  // 0x3ec
    bool use20 = (0.0f != d20) && (d20 <= d21);                   // 0x3d4, 0x3f0, 0x3fc
    P float dd = fmin_c(z19, z20);                                // 0x3f8
    k.dist = use20 ? dd : z19;                                    // 0x404
    k.go = marks != 0u;                                           // 0x428: a mark's lane keeps the defaults
    float nz = noise.Load(int4(k.px & 63u, k.py & 63u, 1, 0)).x;  // 0x494
    float b10 = raw_f(b40, 0x10u), b14 = raw_f(b40, 0x14u), b18 = raw_f(b40, 0x18u), b1c = raw_f(b40, 0x1cu);
    float b20 = raw_f(b40, 0x20u), b24 = raw_f(b40, 0x24u);
    P float vf = 1.0f - k.v;                                      // 0x4a0
    P float ndcx = mad(k.u, 2.0f, -1.0f);                         // 0x4ac
#ifdef TV_PORTALS_ONLY
    P float dl = mad(r21, -b8, k.dist);
#else
    P float dl = k.dist - k.z21;                                  // 0x4bc
#endif
    P float ndcy = mad(vf, 2.0f, -1.0f);                          // 0x4c0
    uint frame = cbv_u(b2c0, 0x0u) & 63u;                         // 0x4c8, 0x528
    P float rx = mad(ndcy, b14, b18);                             // 0x4d0
    P float ry = mad(ndcy, b20, b24);                             // 0x4d8
    P float rz = mad(ndcy, b28.y, b28.z);                         // 0x4e4
    ry = mad(b1c, ndcx, ry);                                      // 0x4ec
    rx = mad(b10, ndcx, rx);                                      // 0x4f0
    rz = mad(b28.x, ndcx, rz);                                    // 0x504
    P float l2 = lmul(ry, ry);                                    // 0x508
    k.posy = lmul(ry, k.z21);                                     // 0x514
    k.dlim = fmax_c(0.0f, dl);                                    // 0x518
    k.posz = lmul(rz, k.z21);                                     // 0x51c
    l2 = mad(rx, rx, l2);                                         // 0x520
    l2 = mad(rz, rz, l2);                                         // 0x52c
    P float fr = float(frame & 0xffu);                            // 0x530
    P float rl = rsqrt(l2);                                       // 0x53c
    k.posx = lmul(rx, k.z21);                                     // 0x540
    P float nx = lmul(rl, rx);                                    // 0x548
    P float ny = lmul(rl, ry);                                    // 0x54c
    P float nzz = lmul(rl, rz);                                   // 0x550
    k.n = float3(nx, ny, nzz);
    P float dn = mad(asfloat(0x3f1e377au), fr, nz);               // 0x558
    k.dither = fract_c(dn);                                       // 0x560

    // 0x814-0x9c0: the near point, the water's level, the water mask, the view, the sun's colour and phase.
    Cbv b2a0 = cB_2a0;
    Raw a220 = rA_220;
    Raw b0 = rB_0;
    float b44 = raw_f(b40, 0x44u), b48 = raw_f(b40, 0x48u);
    float3 c0 = cbv_f3(b2a0, 0xc0u);
    P float p0z = k.posz - c0.z;                                  // 0x830
    P float p0x = k.posx - c0.x;                                  // 0x834
    P float p0y = k.posy - c0.y;                                  // 0x838
    k.p0 = float3(p0x, p0y, p0z);
    // 0x83c-0x860: in front, the level is the near point's own; else B+0x2c0 [0xd8].
    k.surf = front ? p0z : cbv_f(b2c0, 0xd8u);
    P float ws;
    if (front) {                                                  // 0x868
        Texture2D<float4> t1a0 = ResourceDescriptorHeap[sB_1a0];
        ws = t1a0.SampleLevel(samp_a, float2(ou, ov), 0.0f).y;    // 0x8b4
    } else {
        Texture2D<float4> t80 = ResourceDescriptorHeap[sB_80];
        ws = t80.SampleLevel(samp_a, float2(ou, ov), 0.0f).x;     // 0x90c
    }
    uint m = uint(lmul(asfloat(0x437f0000u), ws));                // 0x920, 0x92c
    int idx49 = -1;
    P float mv = 0.0f;
    if ((m & 64u) == 0u) {                                        // 0x93c
        mv = sat(lmul(asfloat(0x3c820821u), float((m & 63u) & 0xffu)));   // 0x940, 0x948
        mv = lmul(mv, mv);                                        // 0x954
    } else {
        idx49 = int(m & 63u);                                     // 0x934
    }
    k.mskv = mv;
    P float v2 = lmul(ny, ny);                                    // 0x974
    v2 = mad(nx, nx, v2);                                         // 0x9d0
    v2 = mad(nzz, nzz, v2);                                       // 0x9dc
    P float vl = rsqrt(v2);                                       // 0x9e8
    float4 a0a = float4(cbv_f3(b2a0, 0xa0u), 0.0f);
    k.sun_dir = float3(raw_f(a180, 0xecu), raw_f(a180, 0xf0u), raw_f(a180, 0xf4u));
    float4 sb0 = float4(raw_f(b0, 0x12cu), raw_f(b0, 0x130u), raw_f(b0, 0x134u), 0.0f);
    float s55 = cbv_f(b2c0, 0xe8u);
    P float vy = lmul(vl, ny);                                    // 0xa50
    P float fogt = lmul(asfloat(0xb903126fu), c0.z);              // 0x9ec
    fogt = log2(fogt);                                            // 0xa0c
    uint s53 = cbv_u(a980, 0x73cu);
    float3 c730 = cbv_f3(a980, 0x730u);
    float3 c740 = cbv_f3(a980, 0x740u);
    P float gph = clamp(k.sun_dir.z, asfloat(0x38d1b717u), 1.0f);  // 0xa3c
    float a220_54 = raw_f(a220, 0x54u);
    P float d37 = lmul(a0a.y, k.posy);                            // 0xa34
    P float cs = lmul(k.sun_dir.y, vy);                           // 0xa68
    P float omg = 1.0f - gph;                                     // 0xa5c
    fogt = lmul(0.25f, fogt);                                     // 0xa48
    P float vx = lmul(vl, nx);                                    // 0xa38
    d37 = mad(k.posx, -a0a.x, -d37);                              // 0xa54
    P float vz = lmul(vl, nzz);                                   // 0xa60
    k.view = float3(vx, vy, vz);
    P float omg2 = lmul(omg, omg);                                // 0xa74
    fogt = exp2(fogt);                                            // 0xa64
    cs = mad(k.sun_dir.x, vx, cs);                                // 0xa80
    P float g98 = lmul(asfloat(0x3f7ae148u), omg);                // 0xa78
    d37 = mad(-k.posz, a0a.z, d37);                               // 0xa6c
    k.d37 = d37;
    P float omg4 = lmul(omg2, omg2);                              // 0xa8c
    cs = mad(k.sun_dir.z, vz, cs) * 2.0f;                         // 0xaa8 mul:2
    Texture1D<float4> t880 = ResourceDescriptorHeap[sA_880];
    float3 sunc = t880.SampleLevel(samp_b, fogt, 0.0f).xyz;       // 0xa94
    P float sunk = mad(-omg4, g98, asfloat(0x3f7ae148u));         // 0xab0
    bool bit3_clear = (s53 & 8u) == 0u;                           // 0xa88, 0xac4
    bool f40 = (s53 & 40u) == 40u;
    bool f16 = (s53 & 16u) != 0u;

    // 0xacc-0x1130: the scattering colours, per lane: from the record of the mask's index, or from the maps.
    P float3 sa, ea, sb, eb;
    P float sck = 0.0f;
    uint bit2 = 0u;
    if (idx49 > -1) {
        // 0xad4-0xcfc
        sa = c730; ea = c740; sb = c730; eb = c740;
        if (!bit3_clear) {
            Raw a20 = rA_20;
            uint base = uint(idx49) * 64u;                        // buffer_load idxen: the translation's stride 64
            uint w = raw_u(a20, base + 24u);                      // 0xb44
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
                sa = 0.0f; ea = 0.0f; sb = 0.0f; eb = 0.0f; sck = 0.0f; bit2 = 0u;
            }
        }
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
        ea = float3(fmax_c(ea.x, sa.x), fmax_c(ea.y, sa.y), fmax_c(ea.z, sa.z));   // 0xc54-0xc5c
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
        eb = float3(fmax_c(eb.x, sb.x), fmax_c(eb.y, sb.y), fmax_c(eb.z, sb.z));   // 0xcd8-0xce0
    } else {
        // 0xd08-0x1130
        sa = c730; sb = c740;
        if (!bit3_clear) {
            Cbv a9c0 = cA_9c0;
            int qxi = int(lmul(b44, k.u)) & 63;                   // 0xd58-0xd6c
            int qyi = int(lmul(b48, k.v)) & 63;
            float n2 = noise.Load(int4(qxi, qyi, 2, 0)).x;        // 0xd70
            float n1 = noise.Load(int4(qxi, qyi, 1, 0)).x;        // 0xd7c
            P float pl = lmul(k.posy, k.posy);                    // 0xd9c
            pl = mad(k.posx, k.posx, pl);
            pl = mad(k.posz, k.posz, pl);
            pl = sqrt(pl);                                        // 0xdc8
            float s76 = cbv_f(b2c0, 0x98u), s77 = cbv_f(b2c0, 0x9cu);
            uint s16f = raw_u(a1e0, 0x5f0u) & 63u;                // 0xd4c, 0xda0
            float c0_ = cbv_f(a9c0, 0x0u), c4 = cbv_f(a9c0, 0x4u), c8 = cbv_f(a9c0, 0x8u), cc = cbv_f(a9c0, 0xcu);
            float c10 = cbv_f(a9c0, 0x10u), c14 = cbv_f(a9c0, 0x14u), c18 = cbv_f(a9c0, 0x18u), c1c = cbv_f(a9c0, 0x1cu);
            P float jr = rcp_c(s77) * 4.0f;                       // 0xdd8
            P float fr2 = float(s16f & 0xffu);                    // 0xda4
            pl = pl - s77;                                        // 0xde0
            jr = isinf(jr) ? abs(jr) : jr;                        // 0xde4-0xdf8
            jr = sat(lmul(jr, pl));                               // 0xe0c
            P float r1c = rcp_c(c1c);                             // 0xe00
            P float hx = lmul(c18, 0.5f);                         // 0xe04
            jr = lmul(s76, jr);                                   // 0xe18
            P float r18 = rcp_c(c18);                             // 0xe14
            hx = rcp_c(hx);                                       // 0xe1c
            P float j2 = mad(asfloat(0x3f1e377au), fr2, n2);      // 0xe24
            P float j1 = mad(asfloat(0x3f1e377au), fr2, n1);      // 0xe30
            P float rcc = rcp_c(cc);                              // 0xe38
            j2 = fract_c(j2);                                     // 0xe40
            j1 = fract_c(j1);                                     // 0xe44
            P float r8 = rcp_c(c8);                               // 0xe48
            j2 = mad(j2, 2.0f, -1.0f);                            // 0xe54
            j1 = mad(j1, 2.0f, -1.0f);                            // 0xe5c
            P float oy = mad(jr, j2, k.p0.y);                     // 0xe64
            P float ox = mad(jr, j1, k.p0.x);                     // 0xe6c
            P float ay = mad(-(oy - c4), rcc, 1.0f);              // 0xe74, 0xe8c
            P float ax = lmul(ox - c0_, r8);                      // 0xe78, 0xe94
            P float by = mad(-(oy - c14), r1c, 1.0f);             // 0xe7c, 0xe98
            P float bx = lmul(ox - c10, r18);                     // 0xe80, 0xea0
            P float ey = mad(c1c, -0.5f, oy);                     // 0xea8
            P float ex = mad(c18, -0.5f, ox);                     // 0xebc
            Texture2D<float4> t440 = ResourceDescriptorHeap[sA_440];
            Texture2D<float4> t660 = ResourceDescriptorHeap[sA_660];
            Texture2D<float4> t3e0 = ResourceDescriptorHeap[sA_3e0];
            Texture2D<float4> t900 = ResourceDescriptorHeap[sA_900];
            float4 x440 = t440.SampleLevel(samp_b, float2(ax, ay), 0.0f);   // 0xeb0
            float4 x660 = t660.SampleLevel(samp_b, float2(bx, by), 0.0f);   // 0xec4
            float4 x3e0 = t3e0.SampleLevel(samp_b, float2(ax, ay), 0.0f);   // 0xed0
            float4 x900 = t900.SampleLevel(samp_b, float2(bx, by), 0.0f);   // 0xedc
            P float hy = lmul(c1c, 0.5f);                         // 0xee8
            ex = ex - c10;                                        // 0xef0
            ey = ey - c14;                                        // 0xef4
            hy = rcp_c(hy);                                       // 0xef8
            P float ux = sat(lmul(abs(ex), hx));                  // 0xefc
            P float uy = sat(lmul(abs(ey), hy));                  // 0xf04
            P float t = fmax_c(ux, uy);                           // 0xf0c
            t = t + asfloat(0xbf4ccccdu);                         // 0xf10
            t = sat(lmul(asfloat(0x40a00001u), t));               // 0xf18
            P float t2 = lmul(t, t);                              // 0xf24
            t = mad(-2.0f, t, 3.0f);                              // 0xf28
            t = lmul(t2, t);                                      // 0xf30
            P float4 a = float4(mad(t, x440.x - x660.x, x660.x), mad(t, x440.y - x660.y, x660.y),
                                mad(t, x440.z - x660.z, x660.z), mad(t, x440.w - x660.w, x660.w));   // 0xf38-0xf74
            P float4 b = float4(mad(t, x3e0.x - x900.x, x900.x), mad(t, x3e0.y - x900.y, x900.y),
                                mad(t, x3e0.z - x900.z, x900.z), mad(t, x3e0.w - x900.w, x900.w));   // 0xf4c-0xf94
            sa = float3(lmul(a.x, a.w), lmul(a.y, a.w), lmul(a.z, a.w));    // 0xf9c-0xfa4
            sb = float3(lmul(b.x, b.w), lmul(b.y, b.w), lmul(b.z, b.w));    // 0xfa8-0xfb0
        }
        // 0xfb4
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
        // 0x102c-0x1130: here sb is the extinction of the first set.
        Cbv a9a0 = cA_9a0;
        ea = float3(fmax_c(sb.x, sa.x), fmax_c(sb.y, sa.y), fmax_c(sb.z, sa.z));   // 0x1044-0x104c
        P float rz3 = rcp_c(ea.z);                                // 0x1054
        P float dyy = ea.y - sa.y;                                // 0x1058
        P float dxx = ea.x - sa.x;                                // 0x105c
        P float dzz = ea.z - sa.z;                                // 0x1060
        P float ry3 = rcp_c(ea.y);                                // 0x1064
        P float fz = sat(lmul(sa.z, rz3));                        // 0x1068
        float4 c190 = cbv_f4(a9a0, 0x190u);
        float2 c180 = float2(cbv_f(b2c0, 0x180u), cbv_f(b2c0, 0x184u));
        P float fy3 = sat(lmul(sa.y, ry3));                       // 0x1094
        P float tx = sat(mad(k.p0.x, c190.x, c190.z));            // 0x10a0
        P float ty = sat(mad(k.p0.y, c190.y, c190.w));            // 0x10a8
        P float sk = lmul(asfloat(0x40bf4000u), c180.x);          // 0x10c4
        Texture2D<float4> t920 = ResourceDescriptorHeap[sA_920];
        float sz = t920.SampleLevel(samp_a, float2(tx, ty), 0.0f).z;    // 0x10d0
        P float rx3 = rcp_c(ea.x);                                // 0x10dc
        P float wt = sat(1.0f - c180.y);                          // 0x10e0
        P float fx3 = sat(lmul(sa.x, rx3));                       // 0x10f0
        sz = lmul(sk, sz);                                        // 0x10fc
        sb = float3(mad(fx3, sz, sa.x), mad(fy3, sz, sa.y), mad(fz, sz, sa.z));    // 0x1104-0x1114
        sck = 1.0f;                                               // 0x111c
        eb = float3(mad(wt, dxx, sb.x), mad(wt, dyy, sb.y), mad(wt, dzz, sb.z));   // 0x1120-0x1130
    }
    k.sa = sa; k.ea = ea; k.sb = sb; k.eb = eb; k.sck = sck;
    float3 c750 = cbv_f3(a980, 0x750u);
    k.g750 = c750.x;

    // 0x1138-0x1248: the current's offset, per lane.
    float4 a344 = float4(raw_f(a1e0, 0x344u), raw_f(a1e0, 0x348u), raw_f(a1e0, 0x34cu), raw_f(a1e0, 0x350u));
    float4 cab8 = float4(cbv_f(a980, 0xab8u), cbv_f(a980, 0xabcu), cbv_f(a980, 0xac0u), cbv_f(a980, 0xac4u));
    k.s48 = cab8.x; k.s49 = cab8.y;
    P float iw = rcp_c(a344.z - a344.x);                          // 0x1164, 0x1174
    P float wy = lmul(k.p0.y - a344.y, iw);                       // 0x1170, 0x1178
    P float wx = lmul(k.p0.x - a344.x, iw);                       // 0x116c, 0x117c
    P float cx = lmul(asfloat(0x3dcccccdu), cab8.w);              // 0x1180
    P float sy0 = sat(wy);                                        // 0x118c
    P float sx0 = sat(wx);                                        // 0x1194
    P float cy = lmul(asfloat(0x3dcccccdu), cab8.z);              // 0x11ac
    P float wk = 0.5f;                                            // 0x11b8
    if (wy == sy0 && wx == sx0) {                                 // 0x11a0-0x11c0
        Texture2D<float4> t700 = ResourceDescriptorHeap[sA_700];
        P float ex2 = mad(wx, 2.0f, -1.0f);                       // 0x11e8
        float3 w3 = t700.SampleLevel(samp_b, float2(wx, wy), 0.0f).xyz;   // 0x11f4
        P float ey2 = mad(wy, 2.0f, -1.0f);                       // 0x1200
        P float oy2 = -1.0f - cx;                                 // 0x1208
        P float e = fmax_c(abs(ex2), abs(ey2));                   // 0x120c
        P float ox2 = -1.0f - cy;                                 // 0x1214
        e = 1.0f - e;                                             // 0x1218
        e = sat(lmul(5.0f, e));                                   // 0x121c
        ox2 = mad(2.0f, w3.x, ox2);                               // 0x122c
        oy2 = mad(2.0f, w3.y, oy2);                               // 0x1230
        P float oz2 = -0.5f + w3.z;                               // 0x1234
        cy = mad(ox2, e, cy);                                     // 0x1238
        cx = mad(oy2, e, cx);                                     // 0x123c
        wk = mad(oz2, e, 0.5f);                                   // 0x1240
    }

    // 0x124c-0x1668: the phases, the hash of the cell for the caustics' offsets.
    float s29 = raw_f(a1e0, 0x608u);
    float s28 = cbv_f(a980, 0x72cu);
    float4 c760 = cbv_f4(a980, 0x760u);
    float s34 = cbv_f(a980, 0xa08u);
    k.c760y = c760.y; k.c760z = c760.z; k.c760w = c760.w;
    float g1 = c750.y, g2 = c750.z;
    P float h51 = lmul(0.5f, k.g750);                             // 0x1284
    P float q49 = mad(g1, g1, 1.0f);                              // 0x1288
    P float h35 = lmul(0.5f, g1);                                 // 0x1290
    P float h52 = lmul(0.5f, g2);                                 // 0x1294
    P float q50 = mad(g2, g2, 1.0f);                              // 0x1298
    P float q53 = mad(h51, h51, 1.0f);                            // 0x12a0
    q49 = mad(-cs, g1, q49);                                      // 0x12a8
    P float q53b = mad(h35, h35, 1.0f);                           // 0x12b0
    P float q53c = mad(h52, h52, 1.0f);                           // 0x12b8
    q50 = mad(-cs, g2, q50);                                      // 0x12c0
    q53 = mad(-cs, h51, q53);                                     // 0x12c8
    q49 = log2(q49);                                              // 0x12d0
    q53b = mad(-cs, h35, q53b);                                   // 0x12e0
    q53c = mad(-cs, h52, q53c);                                   // 0x12e8
    P float o51 = mad(-h51, h51, 1.0f);                           // 0x12f0
    q53 = log2(q53);                                              // 0x12f8
    P float q48 = mad(k.g750, k.g750, 1.0f);                      // 0x12fc
    P float o35 = mad(-h35, h35, 1.0f);                           // 0x1304
    P float o52 = mad(-h52, h52, 1.0f);                           // 0x130c
    q53b = log2(q53b);                                            // 0x131c
    q49 = lmul(1.5f, q49);                                        // 0x1320
    q48 = mad(-cs, k.g750, q48);                                  // 0x1328
    q53 = lmul(1.5f, q53);                                        // 0x1340
    q53c = log2(q53c);                                            // 0x1348
    q53b = lmul(1.5f, q53b);                                      // 0x1354
    P float ux4 = mad(asfloat(0x3dcbb7e4u), s29, k.p0.x);         // 0x1360
    P float uy4 = mad(asfloat(0x3dcbb7e4u), s29, k.p0.y);         // 0x136c
    q53 = exp2(q53);                                              // 0x1378
    ux4 = lmul(asfloat(0x3c5a740eu), ux4);                        // 0x137c
    uy4 = lmul(asfloat(0x3c5a740eu), uy4);                        // 0x1384
    q49 = exp2(q49);                                              // 0x138c
    q53c = lmul(1.5f, q53c);                                      // 0x1390
    Texture2D<float4> t4a0 = ResourceDescriptorHeap[sA_4a0];
    float swy = t4a0.SampleLevel(samp_e, float2(ux4, uy4), 0.0f).y;   // 0x1398
    q53 = rcp_c(q53);                                             // 0x13a4
    P float q53d = lmul(0.25f, k.g750);                           // 0x13a8
    cy = lmul(c760.y, cy);                                        // 0x13b0
    cx = lmul(c760.y, cx);                                        // 0x13b4
    q53b = exp2(q53b);                                            // 0x13b8
    q53c = exp2(q53c);                                            // 0x13bc
    P float p51 = lmul(o51, q53);                                 // 0x13c0
    P float q54 = lmul(0.25f, g1);                                // 0x13c4
    P float o44 = mad(-g1, g1, 1.0f);                             // 0x13cc
    q49 = rcp_c(q49);                                             // 0x13d4
    q50 = log2(q50);                                              // 0x13d8
    q53b = rcp_c(q53b);                                           // 0x13dc
    P float p44 = lmul(o44, q49);                                 // 0x13e0
    P float q30 = mad(q54, q54, 1.0f);                            // 0x13e4
    q53c = rcp_c(q53c);                                           // 0x13ec
    q50 = lmul(1.5f, q50);                                        // 0x13f0
    q30 = mad(-cs, q54, q30);                                     // 0x13f8
    P float o54 = mad(-q54, q54, 1.0f);                           // 0x1400
    q48 = log2(q48);                                              // 0x1408
    P float p35 = lmul(o35, q53b);                                // 0x140c
    P float q35 = lmul(0.25f, g2);                                // 0x1410
    P float o45 = mad(-g2, g2, 1.0f);                             // 0x1418
    q50 = exp2(q50);                                              // 0x1420
    P float p52 = lmul(o52, q53c);                                // 0x1424
    P float q49b = mad(q53d, q53d, 1.0f);                         // 0x1428
    P float q50b = mad(q35, q35, 1.0f);                           // 0x1430
    q30 = log2(q30);                                              // 0x1438
    q48 = lmul(1.5f, q48);                                        // 0x143c
    q49b = mad(-cs, q53d, q49b);                                  // 0x1444
    q50b = mad(-cs, q35, q50b);                                   // 0x144c
    q50 = rcp_c(q50);                                             // 0x1454
    q49b = log2(q49b);                                            // 0x1458
    q30 = lmul(1.5f, q30);                                        // 0x145c
    P float o50 = mad(-q53d, q53d, 1.0f);                         // 0x1464
    q48 = exp2(q48);                                              // 0x146c
    P float p45 = lmul(o45, q50);                                 // 0x1470
    p44 = lmul(asfloat(0x3da2f983u), p44);                        // 0x1474
    q30 = exp2(q30);                                              // 0x147c
    q49b = lmul(1.5f, q49b);                                      // 0x1480
    p45 = lmul(asfloat(0x3da2f983u), p45);                        // 0x1488
    P float o40 = mad(-k.g750, k.g750, 1.0f);                     // 0x1490
    p44 = mad(asfloat(0x3d22f983u), p35, p44);                    // 0x1498
    q48 = rcp_c(q48);                                             // 0x14a0
    p45 = mad(asfloat(0x3d22f983u), p52, p45);                    // 0x14a4
    q50b = log2(q50b);                                            // 0x14ac
    q49b = exp2(q49b);                                            // 0x14b0
    P float p48 = lmul(o40, q48);                                 // 0x14b4
    P float o35b = mad(-q35, q35, 1.0f);                          // 0x14b8
    q30 = rcp_c(q30);                                             // 0x14c0
    q50b = lmul(1.5f, q50b);                                      // 0x14c4
    p48 = lmul(asfloat(0x3da2f983u), p48);                        // 0x14cc
    q49b = rcp_c(q49b);                                           // 0x14d4
    p48 = mad(asfloat(0x3d22f983u), p51, p48);                    // 0x14d8
    q50b = exp2(q50b);                                            // 0x14e0
    P float p29 = lmul(o54, q30);                                 // 0x14e4
    P float p49 = lmul(o50, q49b);                                // 0x14e8
    p44 = mad(asfloat(0x3ca2f983u), p29, p44);                    // 0x14ec
    q50b = rcp_c(q50b);                                           // 0x14f4
    p48 = mad(asfloat(0x3ca2f983u), p49, p48);                    // 0x14f8
    P float p30 = lmul(o35b, q50b);                               // 0x1500
    p45 = mad(asfloat(0x3ca2f983u), p30, p45);                    // 0x1504
    k.ph_a = p48; k.ph_b = p44; k.ph_c = p45;
    P float wv5 = mad(swy, 2.0f, -1.0f);                          // 0x1510
    wv5 = mad(s29, 0.15915494f, wv5);                             // 0x1518
    uint a0 = uint(wv5);                                          // 0x1520
    k.s46 = fract_c(wv5);                                         // 0x1524

    const uint M = 0xc083c5u, C = 0x3c6ef35fu;
    uint h0 = C + (a0 & 0xffffffu) * M;                           // 0x152c
    uint h1 = C + ((a0 + 1u) & 0xffffffu) * M;                    // 0x1538
    uint h2 = C + (h0 & 0xffffffu) * M;
    uint h3 = C + (h1 & 0xffffffu) * M;
    h0 = h0 + (h2 & 0xffffffu) * M;
    h1 = h1 + (h3 & 0xffffffu) * M;
    h2 = h2 + (h0 & 0xffffffu) * M;
    h3 = h3 + (h1 & 0xffffffu) * M;
    uint x29 = h0 ^ (h0 >> 12u);                                  // 0x159c
    uint x31 = h2 ^ (h2 >> 12u);
    uint x30 = h1 ^ (h1 >> 12u);
    uint x35 = h3 ^ (h3 >> 12u);
    x29 = mad_u24(M, x31, x29);                                   // 0x15b0
    x30 = mad_u24(M, x35, x30);                                   // 0x15bc
    x31 = mad_u24(M, x29, x31);                                   // 0x15c8
    x35 = mad_u24(M, x30, x35);                                   // 0x15e0
    uint y29 = (x29 & 0xffffffu) ^ (x29 >> 12u);                  // 0x1610
    uint y31 = (x31 & 0xffffffu) ^ (x31 >> 12u);                  // 0x1614
    uint y52 = (x30 & 0xffffffu) ^ (x30 >> 12u);                  // 0x1618
    uint y35 = (x35 & 0xffffffu) ^ (x35 >> 12u);                  // 0x1628
    k.ds_supply = x30 & 0xffffffu;                                // 0x15f8
    P float k58 = lmul(asfloat(0x3e0e9a52u), s28);                // 0x161c
    P float v71 = asfloat(0xc2480000u) + s34;                     // 0x1638
    P float j67 = lmul(asfloat(0x33800000u), float(y29));         // 0x1648
    P float j68 = lmul(asfloat(0x33800000u), float(y31));         // 0x1650
    P float j69 = lmul(asfloat(0x33800000u), float(y52));         // 0x1658
    P float j70 = lmul(asfloat(0x33800000u), float(y35));         // 0x1664

    // 0x166c-0x1c00: the shadow of the detail map along the sun, for points above A+0x980 [0xa08] - 50.
    k.ds_in = d37 > v71;
    k.ds_t7 = 0.0f; k.ds_p7 = 0.0f; k.ds_ramp = 0.0f;
    if (k.ds_in) {
        Cbv b2e0 = cB_2e0;
        P float dx_ = 0.0f - raw_f(b0, 0x110u);                   // 0x169c
        P float dy_ = 0.0f - raw_f(b0, 0x114u);                   // 0x16a4
        P float dz_ = 0.0f - raw_f(b0, 0x118u);                   // 0x16ac
        if (cbv_u(b2e0, 0xa8u) != 0u) {                           // 0x16b4
            float sac = cbv_f(b2e0, 0xacu);
            uint iy = (uint(int(lmul(b48, k.v))) << 7u) & 0x3f80u;            // 0x16ec-0x1714
            uint ix = uint(int(lmul(b44, k.u))) & 0x7fu;
            uint iz = (raw_u(a1e0, 0x5f0u) << 14u) & 0xc000u;     // 0x16d8-0x16f8
            Buffer<float4> t2e0 = ResourceDescriptorHeap[sA_2e0];
            uint wq = asuint(t2e0.Load(int(ix | iz | iy)).x);   // 0x172c
            float4 cd0 = float4(cbv_f3(b2e0, 0xd0u), 0.0f);
            float4 ce0 = float4(cbv_f3(b2e0, 0xe0u), 0.0f);
            P float qa = float(wq & 0xffu) + 0.5f;                // 0x1740, 0x174c
            P float qb = float((wq >> 8u) & 0xffu) + 0.5f;        // 0x1744, 0x1748
            qa = mad(asfloat(0x3c000000u), qa, -1.0f);            // 0x175c
            qb = mad(asfloat(0x3c000000u), qb, -1.0f);            // 0x1750
            P float ang, rr;
            if (abs(qa) > abs(qb)) {                              // 0x1768
                ang = lmul(asfloat(0x3f490fdbu), lmul(qb, rcp_c(qa)));          // 0x1770-0x1778
                rr = qa;
            } else {
                ang = mad(lmul(qa, rcp_c(qb)), asfloat(0xbf490fdbu), asfloat(0x3fc90fdbu));   // 0x1788-0x179c
                rr = qb;
            }
            P float tr = lmul(0.15915494f, ang);                  // 0x17b0
            rr = lmul(sac, rr);                                   // 0x17b4
            tr = trunc(tr);                                       // 0x17b8
            tr = mad(ang, 0.15915494f, -tr);                      // 0x17bc
            P float rs = lmul(rr, sin_c(tr));                     // 0x17c4, 0x17cc
            P float rc = lmul(rr, cos_c(tr));                     // 0x17c8, 0x17d0
            P float q = mad(-rs, rs, 1.0f);                       // 0x17d4
            P float ox = lmul(cd0.x, rc);                         // 0x17e0
            q = mad(-rc, rc, q);                                  // 0x17e4
            P float oy = lmul(cd0.y, rc);                         // 0x17ec
            P float oz = lmul(cd0.z, rc);                         // 0x17f0
            ox = mad(ce0.x, rs, ox);                              // 0x17f4
            q = sqrt(q);                                          // 0x17f8
            oy = mad(ce0.y, rs, oy);                              // 0x17fc
            oz = mad(ce0.z, rs, oz);                              // 0x1800
            dx_ = mad(q, dx_, ox);                                // 0x1804
            dy_ = mad(q, dy_, oy);                                // 0x1808
            dz_ = mad(q, dz_, oz);                                // 0x180c
        }
        P float rz_ = rcp_c(abs(dz_));                            // 0x1824
        dx_ = lmul(asfloat(0x3d800000u), dx_);                    // 0x1834
        dy_ = lmul(asfloat(0x3d800000u), dy_);                    // 0x183c
        dz_ = lmul(asfloat(0x3d800000u), dz_);                    // 0x185c
        rz_ = lmul(asfloat(0x437a0000u), rz_);                    // 0x1864
        dx_ = lmul(dx_, rz_);                                     // 0x186c
        dy_ = lmul(dy_, rz_);                                     // 0x1870
        dz_ = lmul(dz_, rz_);                                     // 0x1874
        float4 e6e0 = float4(raw_f3(a1e0, 0x6e0u), 0.0f);
        float4 e6ec = float4(raw_f(a1e0, 0x6ecu), raw_f(a1e0, 0x6f0u), raw_f(a1e0, 0x6f4u), 0.0f);
        Texture2D<float4> t8c0 = ResourceDescriptorHeap[sA_8c0];
        const float K1 = asfloat(0x3fa0902eu), K2 = asfloat(0x3f8f5c29u), K3 = asfloat(0x3fb3d4aeu), K4 = asfloat(0x3fc96915u);
        const float K5 = asfloat(0x3fe1946au), K6 = asfloat(0x3ffca639u), K7 = asfloat(0x400d7bceu);
        P float sx = lmul(e6e0.x, dx_);                           // 0x1890
        P float sy = lmul(e6e0.y, dy_);                           // 0x1894
        P float bu = mad(e6e0.x, k.p0.x, e6ec.x);                 // 0x1898
        P float bv = mad(e6e0.y, k.p0.y, e6ec.y);                 // 0x18a0
        P float bh = mad(e6e0.z, k.p0.z, e6ec.z);                 // 0x18a8
        P float s1x = lmul(K1, sx), s1y = lmul(K1, sy);           // 0x18b0, 0x18b8
        float h0_ = t8c0.SampleLevel(samp_d, float2(mad(sx, k.dither, bu), mad(sy, k.dither, bv)), 0.0f).x;   // 0x18e8
        bu = mad(e6e0.x, dx_, bu);                                // 0x18d0
        bv = mad(e6e0.y, dy_, bv);                                // 0x18d4
        P float s2x = lmul(K2, sx), s2y = lmul(K2, sy);           // 0x18d8, 0x18e0
        P float s3x = lmul(K3, sx), s3y = lmul(K3, sy);           // 0x18f4, 0x18fc
        float h1_ = t8c0.SampleLevel(samp_d, float2(mad(s2x, k.dither, bu), mad(s2y, k.dither, bv)), 0.0f).x;  // 0x1934
        bv = mad(K2, sy, bv);                                     // 0x1914
        bu = mad(K2, sx, bu);                                     // 0x191c
        P float s4x = lmul(K4, sx), s4y = lmul(K4, sy);           // 0x1924, 0x192c
        float h2_ = t8c0.SampleLevel(samp_d, float2(mad(s1x, k.dither, bu), mad(s1y, k.dither, bv)), 0.0f).x;  // 0x1960
        bv = mad(K1, sy, bv);                                     // 0x1950
        bu = mad(K1, sx, bu);                                     // 0x1958
        float h3_ = t8c0.SampleLevel(samp_d, float2(mad(s3x, k.dither, bu), mad(s3y, k.dither, bv)), 0.0f).x;  // 0x199c
        bv = mad(K1, s2y, bv);                                    // 0x197c
        bu = mad(K1, s2x, bu);                                    // 0x1984
        P float s5x = lmul(K5, sx), s5y = lmul(K5, sy);           // 0x198c, 0x1994
        float h4_ = t8c0.SampleLevel(samp_d, float2(mad(s4x, k.dither, bu), mad(s4y, k.dither, bv)), 0.0f).x;  // 0x19d8
        bu = mad(K1, s1x, bu);                                    // 0x19b8
        bv = mad(K1, s1y, bv);                                    // 0x19c0
        P float s6x = lmul(K6, sx), s6y = lmul(K6, sy);           // 0x19c8, 0x19d0
        float h5_ = t8c0.SampleLevel(samp_d, float2(mad(s5x, k.dither, bu), mad(s5y, k.dither, bv)), 0.0f).x;  // 0x1a14
        bv = mad(K1, s3y, bv);                                    // 0x19f4
        bu = mad(K1, s3x, bu);                                    // 0x19fc
        P float s7x = lmul(K7, sx), s7y = lmul(K7, sy);           // 0x1a04, 0x1a0c
        float h6_ = t8c0.SampleLevel(samp_d, float2(mad(s6x, k.dither, bu), mad(s6y, k.dither, bv)), 0.0f).x;  // 0x1a40
        bu = mad(K1, s4x, bu);                                    // 0x1a30
        bv = mad(K1, s4y, bv);                                    // 0x1a38
        float h7_ = t8c0.SampleLevel(samp_d, float2(mad(s7x, k.dither, bu), mad(s7y, k.dither, bv)), 0.0f).x;  // 0x1a54
        P float sz_ = lmul(e6e0.z, dz_);                          // 0x1a60
        P float r0 = mad(sz_, k.dither, bh);                      // 0x1a64
        bh = mad(e6e0.z, dz_, bh);                                // 0x1a6c
        P float s2z = lmul(K2, sz_), s1z = lmul(K1, sz_), s3z = lmul(K3, sz_), s4z = lmul(K4, sz_);   // 0x1a70-0x1a88
        P float r1 = mad(s2z, k.dither, bh);                      // 0x1a90
        bh = mad(K2, sz_, bh);                                    // 0x1a98
        P float t0 = h0_ > r0 ? 0.0f : 1.0f;                      // 0x1aa4, 0x1ab8
        P float r2 = mad(s1z, k.dither, bh);                      // 0x1aa8
        bh = mad(K1, sz_, bh);                                    // 0x1ab0
        P float t1 = h1_ > r1 ? 0.0f : 1.0f;                      // 0x1ac4, 0x1ac8
        P float r3 = mad(s3z, k.dither, bh);                      // 0x1ad8
        bh = mad(K1, s2z, bh);                                    // 0x1ae0
        P float pp = lmul(t1, t0);                                // 0x1ae8
        P float t2 = h2_ > r2 ? 0.0f : 1.0f;                      // 0x1ad4, 0x1aec
        P float s5z = lmul(K5, sz_);                              // 0x1afc
        pp = lmul(t2, pp);                                        // 0x1b04
        P float r4 = mad(s4z, k.dither, bh);                      // 0x1b08
        P float t3 = h3_ > r3 ? 0.0f : 1.0f;                      // 0x1af8, 0x1b10
        bh = mad(K1, s1z, bh);                                    // 0x1b18
        pp = lmul(t3, pp);                                        // 0x1b28
        P float r5 = mad(s5z, k.dither, bh);                      // 0x1b2c
        P float s6z = lmul(K6, sz_);                              // 0x1b34
        bh = mad(K1, s3z, bh);                                    // 0x1b3c
        P float t4 = h4_ > r4 ? 0.0f : 1.0f;                      // 0x1b24, 0x1b44
        P float s7z = lmul(K7, sz_);                              // 0x1b4c
        pp = lmul(t4, pp);                                        // 0x1b5c
        P float r6 = mad(s6z, k.dither, bh);                      // 0x1b60
        bh = mad(K1, s4z, bh);                                    // 0x1b68
        P float t5 = h5_ > r5 ? 0.0f : 1.0f;                      // 0x1b58, 0x1b70
        P float r7 = mad(s7z, k.dither, bh);                      // 0x1b80
        pp = lmul(t5, pp);                                        // 0x1b84
        P float t6 = h6_ > r6 ? 0.0f : 1.0f;                      // 0x1b7c, 0x1b88
        P float t7 = h7_ > r7 ? 0.0f : 1.0f;                      // 0x1b94, 0x1ba4
        pp = lmul(t6, pp);                                        // 0x1ba0
        P float rd = rcp_c(s34 - v71);                            // 0x1b98, 0x1bbc
        rd = isinf(rd) ? abs(rd) : rd;                            // 0x1bcc-0x1be8
        k.ds_ramp = sat(lmul(rd, d37 - v71));                     // 0x1b9c, 0x1bf4
        k.ds_t7 = t7; k.ds_p7 = pp;
    }

    // 0x1c0c-0x1c98: the map of A+0x9e0 [0xe4] bit 0.
    Cbv a9e0 = cA_9e0;
    uint s24 = cbv_u(a9e0, 0xe4u);
    P float lim = 1.0f;                                           // 0x1c14
    if ((s24 & 1u) == 1u) {
        uint sh = 1u & ~(s24 >> 2u);                              // 0x1c4c, 0x1c50
        uint mx = uint(lmul(b44, k.u)) >> sh;                     // 0x1c64-0x1c74
        uint my = uint(lmul(b48, k.v)) >> sh;
        Texture2D<float4> t8a0 = ResourceDescriptorHeap[sA_8a0];
        P float b = lmul(asfloat(0x3b808081u), ubyte(asuint(t8a0.Load(int3(mx, my, 0)).x), 0u));   // 0x1c7c-0x1c90
        lim = lmul(b, b);                                         // 0x1c98
    }
    k.lim = lim;

    // 0x1c9c-0x1f64: the sun, the offsets, the flags.
    Cbv b280 = cB_280;
    k.s86 = mad(swy, asfloat(0x3f19999au), asfloat(0xbe99999au));   // 0x1cbc
    k.wave_k = sat(lmul(c760.x, wk));                             // 0x1ce4
    P float sg = lmul(sb0.y, sunk);                               // 0x1d10
    k.ph_da = k58 - p48;                                          // 0x1cec
    k.ph_db = k58 - p44;                                          // 0x1cf8
    k.ph_dc = k58 - p45;                                          // 0x1d00
    P float sr = lmul(sb0.x, sunk);                               // 0x1d04
    P float sbb = lmul(sb0.z, sunk);                              // 0x1d14
    sg = lmul(a220_54, sg);                                       // 0x1d3c
    P float pl2 = lmul(k.posy, k.posy);                           // 0x1d40
    sr = lmul(a220_54, sr);                                       // 0x1d28
    sbb = lmul(a220_54, sbb);                                     // 0x1d40
    j67 = mad(-k.s46, cy, j67);                                   // 0x1d70
    pl2 = mad(k.posx, k.posx, pl2);                               // 0x1d24
    k.bitf = bit2 != 0u ? 1.0f : 0.0f;                            // 0x1d6c, 0x1d88
    pl2 = mad(k.posz, k.posz, pl2);                               // 0x1d24
    k.pl2 = pl2;
    P float sunr = lmul(sr, sunc.x);                              // 0x1d5c
    P float sung = lmul(sg, sunc.y);                              // 0x1d60
    P float sunb = lmul(sbb, sunc.z);                             // 0x1e20
    j68 = mad(-k.s46, cx, j68);                                   // 0x1d80
    k.bitn = 1.0f - k.bitf;                                       // 0x1da8
    k.sun_r = lmul(s55, sunr);                                    // 0x1d78
    k.sun_g = lmul(s55, sung);                                    // 0x1d7c
    k.sun_b = lmul(s55, sunb);                                    // 0x1e30
    float4 c4 = float4(cbv_f(b2c0, 0xc4u), cbv_f(b2c0, 0xc8u), cbv_f(b2c0, 0xccu), cbv_f(b2c0, 0xd0u));
    float s3c = cbv_f(b280, 0x3cu);
    k.amb = cbv_f(b2c0, 0x8cu);
    uint s26 = cbv_u(b280, 0x1c4u), s27 = cbv_u(b280, 0x1c8u);
    uint s24b = cbv_u(b280, 0x88u);
    float s25b = cbv_f(b280, 0x8cu);
    float s29b = cbv_f(b280, 0x158u);
    k.a20 = cbv_f4(b280, 0x20u);
    k.a230 = cbv_f4(b280, 0x230u);
    k.b170 = cbv_f3(b2c0, 0x170u);
    float2 c1d0 = float2(cbv_f(a980, 0x1d0u), cbv_f(a980, 0x1d4u));
    k.s59 = cbv_f(a980, 0x75cu);
    k.s60 = cbv_f(a980, 0x778u);
    k.s73 = cbv_f(a980, 0x794u);
    k.fog_a = c4.y; k.fog_b = c4.z;
    k.s72 = cbv_f(b2c0, 0xd0u);
    k.fog = asuint(c4.x) != 0u;                                   // 0x1cd0
    k.f3c = asuint(s3c) != 0u;                                    // 0x1df8
    int casc = int(s25b);                                         // 0x1dfc
    k.s75 = 0.5f - s29b;                                          // 0x1e04 (first lane 0x1e14: made from scalars)
    k.fc8 = (s27 & 2u) == 0u;                                     // 0x1e80-0x1eb0
    k.f1c4 = s26 != 0u;                                           // 0x1eb4
    k.f88 = s24b != 0u;                                           // 0x1ecc
    k.casc3 = casc == 3;                                          // 0x1edc
    k.f3c3 = 3.0f == s3c;                                         // 0x1e8c
    P float s46m = -1.0f + k.s46;                                 // 0x1e24
    j69 = mad(-s46m, cy, j69);                                    // 0x1e34
    j70 = mad(-s46m, cx, j70);                                    // 0x1e3c
    k.fy = uint(lmul(c1d0.y, k.v));                               // 0x1e44, 0x1e6c
    k.f778 = k.s60 > 0.0f;                                        // 0x1ee8
    k.fx = uint(lmul(c1d0.x, k.u));                               // 0x1e58, 0x1e70
    k.below = k.p0.z >= k.surf;                                   // 0x1f14
    Buffer<float4> tc0 = ResourceDescriptorHeap[sA_c0];
    k.maxd = h_lo(asuint(tc0.Load(1024).x) & 0xffffu);            // 0x2c88, 0x2cb0
    k.filter = (raw_u(a1e0, 0x70cu) & 0x200000u) != 0u;
    k.j67 = j67; k.j68 = j68; k.j69 = j69; k.j70 = j70;
    return k;
}

#define MARCH_PASSES 6u
#define MARCH_POWER asfloat(0x3fd55556u)                          // 5 / 3
#define MARCH_FIRST_LIGHT                                         // the lights' part without the phase is an output too
#define VOLUME_S sB_1e0
#define VOLUME_T sB_200
#include "water_march.hlsli"

// One copy of the program (0x194-0x587c for the first, 0x5888-0xaef0 the second): every thread of the
// group calls it, `inc` says whether the thread is one of the copy's lanes.
void run_copy(bool inc, uint lx, uint ly)
{
    bool go = inc && K.go;                                        // the lanes that march
    uint key = (ly << 4u) | (lx << 1u) | (K.go ? 1u : 0u);
    uint near_key = (half_bits(K.z21) << 16u) | key, far_key = (half_bits(K.dist) << 16u) | key;
    Start start = meet_start(inc, go, near_key, far_key);
    bool chosen = go && far_key == start.far_key;                 // 0x4f4, 0x4fc, 0x524: the lane that writes
    bool first = go && near_key == start.near_key;                // 0x534, 0x50c, 0x544
    bool writer = (start.far_key & 1u) != 0u;

    // 0x564-0x80c: the averages of 0 and of 1 over the copy's lanes, into the slices from 0 to the least near distance's.
    if (first) store_slices(0, min(slice_of(K.z21) + 1, 67), 0.0f, float(start.marching), float(start.marching), K.fx, K.fy);

    // 0x1bb0-0x1c00: the detail shadow's tests, averaged over the quad (quad_perm [3,2,1,0], then [2,3,0,1],
    // fetching the lanes outside the branch too: their own value, here the hash word of a marching lane, 0 for others).
    P float ds = 1.0f;
    {
        uint own = (go && K.ds_in) ? asuint(lmul(K.ds_t7, K.ds_p7)) : (go ? K.ds_supply : 0u);
        uint d1 = QuadReadAcrossDiagonal(own);
        P float a = mad(K.ds_t7, K.ds_p7, asfloat(d1));           // 0x1bb8
        uint after = (go && K.ds_in) ? asuint(a) : own;
        uint d2 = QuadReadAcrossY(after);
        P float q = a + asfloat(d2);                              // 0x1bc8
        q = lmul(0.25f, q);                                       // 0x1be0
        q = sat(mad(q, q, 1.0f));                                 // 0x1bec
        P float qm = -1.0f + q;                                   // 0x1bfc
        if (go && K.ds_in) ds = mad(K.ds_ramp, qm, 1.0f);        // 0x1c00
    }

    Cbv b2a0 = cB_2a0;
    Cbv b280 = cB_280;
    Raw a180 = rA_180;
    Raw a1e0 = rA_1e0;
    float3 cam = cbv_f3(b2a0, 0xc0u);

    P float3 T = 1.0f;
    P float3 S = 0.0f;
    P float3 F = 0.0f;
    P float D = K.z21;
    votes = start.marching == 0u ? 0u : (writer ? 3u : 1u);

    for (uint i = 0u; i < MARCH_PASSES && (votes & 1u) != 0u; i++) {        // 0x1f68-0x4ef0; the counter > 5 ends it (0x4eec)
        // 0x2054-0x2c40: the medium at the sample, the sun, the ambient.
        P float3 sc = 0.0f, ext = 0.0f;
        P float3 sun = 0.0f;
        P float3 amb = 0.0f;
        P float wd = 0.0f;
        uint c13 = 0u;
        accI = 0.0f; accP = 0.0f;
        if (alive) {
            P float pz = mad(tt, K.n.z, K.p0.z);                  // 0x2054
            P float px = mad(tt, K.n.x, K.p0.x);                  // 0x205c
            P float py = mad(tt, K.n.y, K.p0.y);                  // 0x2064
            rp = float3(px, py, pz);
            P float v93 = K.surf - pz;                            // 0x2074
            dep = fmax_c(0.0f, v93);                              // 0x2078
            P float fog = 1.0f;
            if (K.fog) {
                fog = lmul(K.fog_a, dep);                         // 0x20a0
                fog = min(1.0f, fog);
                fog = mad(fog, K.fog_b, 1.0f);
            }
            P float ox = px - K.b170.x;                           // 0x20b0
            P float oy = py - K.b170.y;                           // 0x20b4
            P float k65 = lmul(K.s72, fog);                       // 0x20fc
            P float dm = sat(1.0f - dep);                         // 0x20e0
            P float qx = lmul(K.b170.z, ox);                      // 0x20d0
            P float qy = lmul(K.b170.z, oy);                      // 0x20d4
            sc = float3(lmul(k65, K.sa.x), lmul(k65, K.sa.y), lmul(k65, K.sa.z));   // 0x2118-0x2120
            P float m88 = mad(qx, 2.0f, -1.0f);
            P float m96 = mad(qy, 2.0f, -1.0f);
            ext.x = lmul(k65, K.ea.x);                            // 0x212c
            dm = lmul(dm, K.mskv);                                // 0x2100
            P float e97 = 1.0f - abs(m88);
            P float e98 = 1.0f - abs(m96);
            ext.y = lmul(k65, K.ea.y);                            // 0x2130
            ext.z = lmul(k65, K.ea.z);                            // 0x2134
            e97 = sat(fmin_c(e97, e98) * 4.0f);                   // 0x2124
            P float v96 = 0.0f, v98 = 0.0f;
            if (0.0f < e97) {
                Texture2D<float4> t140 = ResourceDescriptorHeap[sB_140];
                P float k98 = lmul(asfloat(0x404c0000u), e97);    // 0x2168
                float2 mm = t140.SampleLevel(samp_d, float2(qx, qy), 0.0f).xy;   // 0x2174
                v96 = lmul(mm.x, e97);
                v98 = lmul(k98, mm.y);
            }
            P float r94 = rcp_c(v98);                             // 0x2194
            P float d95 = dep - v98;                              // 0x2198
            P float ey_ = K.eb.y - ext.y;                         // 0x219c
            P float ez_ = K.eb.z - ext.z;                         // 0x21a0
            r94 = lmul(d95, r94);                                 // 0x21b8
            P float by = K.sb.y - sc.y;                           // 0x21bc
            r94 = sat(lmul(1.5f, r94));                           // 0x21c4
            v96 = mad(-r94, v96, v96);                            // 0x21d0
            P float bx = K.sb.x - sc.x;                           // 0x21d8
            dm = v96 + dm;                                        // 0x21dc
            P float bz = K.sb.z - sc.z;                           // 0x21e0
            P float bl = sat(lmul(dm, K.sck));                    // 0x21e4
            sc.z = mad(bl, bz, sc.z);
            sc.x = mad(bl, bx, sc.x);
            sc.y = mad(bl, by, sc.y);
            P float ex_ = K.eb.x - ext.x;                         // 0x21f8
            ext.y = mad(bl, ey_, ext.y);
            ext.z = mad(bl, ez_, ext.z);
            P float mx3 = fmax_c(fmax_c(sc.x, sc.y), sc.z);       // 0x2204
            ext.x = mad(bl, ex_, ext.x);
            P float h = sat(lmul(K.s48, mx3));                    // 0x2210
            h = lmul(h, h);
            P float phx = mad(h, K.ph_da, K.ph_a);
            P float phy = mad(h, K.ph_db, K.ph_b);
            P float phz = mad(h, K.ph_dc, K.ph_c);
            phk = mad(K.g750, -h, K.g750);                        // 0x2234

            // 0x223c-0x281c: the sun's shadow.
            P float sh = 0.0f;
            if (K.f3c) {
                P float tx = trunc(lmul(asfloat(0x3d000000u), px));
                P float ty = trunc(lmul(asfloat(0x3d000000u), py));
                float4 cd0 = cbv_f4(b2a0, 0xd0u);
                uint cdc = asuint(cd0.w);
                P float lox = float(int(cdc << 16u) >> 16);       // 0x2294
                P float loy = float(int(cdc) >> 16);              // 0x22a4
                P float sx = px - cd0.x;                          // 0x229c
                P float sy = py - cd0.y;                          // 0x22ac
                sx = mad(asfloat(0xc2000000u), tx, sx);
                tx = tx - lox;
                sy = mad(asfloat(0xc2000000u), ty, sy);
                sx = mad(asfloat(0x42000000u), tx, sx);
                ty = ty - loy;
                P float sz = pz - cd0.z;                          // 0x22dc
                float4 m210 = cbv_f4(b280, 0x210u);
                float4 m220 = cbv_f4(b280, 0x220u);
                P float cu = lmul(m210.x, sx);
                sy = mad(asfloat(0x42000000u), ty, sy);
                P float cv = lmul(m220.x, sx);
                P float cw = lmul(K.a230.x, sx);
                cu = mad(m210.y, sy, cu);
                cv = mad(m220.y, sy, cv);
                cw = mad(K.a230.y, sy, cw);
                cu = mad(m210.z, sz, cu);
                cv = mad(m220.z, sz, cv);
                cw = mad(K.a230.z, sz, cw);
                cu = m210.w + cu;                                 // 0x2330
                cv = m220.w + cv;
                cw = K.a230.w + cw;
                P float ux = mad(cu, 2.0f, -1.0f);
                P float uy = mad(cv, 2.0f, -1.0f);
                float3 cs3 = 0.0f;
                P float cf = 1.0f;
                if (abs(ux) <= 1.0f && abs(uy) <= 1.0f) {
                    Texture2D<float4> t680 = ResourceDescriptorHeap[sA_680];
                    cs3 = t680.SampleLevel(samp_b, float2(cu, cv), 1.0f).xyz;    // 0x23a8
                    cf = fmax_c(abs(ux), abs(uy));
                    cf = cf + asfloat(0xbf666666u);
                    cf = sat(lmul(10.0f, cf));
                }
                P float cl = mad(cs3.y, cw, -cs3.x);              // 0x23e0
                cl = fmax_c(0.0f, cl);
                cl = fmin_c(cs3.z, cl);
                cl = lmul(asfloat(0xbfb8aa3bu), cl);
                cl = exp2(cl);
                float a244 = raw_f(a180, 0x244u), a248 = raw_f(a180, 0x248u);
                cl = sat(cl + a248);                              // 0x243c
                P float d108 = a244 - cl;
                float4 m00 = float4(cbv_f3(b280, 0x0u), 0.0f);
                float4 m10 = float4(cbv_f3(b280, 0x10u), 0.0f);
                P float qx3 = lmul(m00.x, sx);
                P float qy3 = lmul(m00.y, sx);
                P float qz3 = lmul(m00.z, sx);
                qx3 = mad(m10.x, sy, qx3);
                qy3 = mad(m10.y, sy, qy3);
                qz3 = mad(m10.z, sy, qz3);
                qx3 = mad(K.a20.x, sz, qx3);
                qy3 = mad(K.a20.y, sz, qy3);
                cl = mad(d108, cf, cl);                           // 0x248c
                qz3 = mad(K.a20.z, sz, qz3);
                bool depthc = K.fc8 && K.f1c4;                    // first lane 0x2494: made from scalars
                bool fade_on = K.fc8 ? K.f88 : true;              // first lane 0x2494
                P float cx[4], cy[4], cz[4], cr[4];
                [unroll] for (uint c = 0u; c < 4u; c++) {
                    uint o = c << 4u;
                    float3 scl = cbv_f3(b280, o + 0x90u);
                    float3 off = cbv_f3(b280, o + 0xd0u);
                    cx[c] = mad(scl.x, qx3, off.x);
                    cy[c] = mad(scl.y, qy3, off.y);
                    cz[c] = mad(scl.z, qz3, off.z);
                    cr[c] = fmax_c(abs(cx[c]), abs(cy[c]));
                    if (depthc) {
                        P float e = -0.5f + cz[c];
                        e = abs(e) + asfloat(0xbecccccdu);
                        e = fmax_c(0.0f, e);
                        e = lmul(asfloat(0x40a00001u), e);
                        cr[c] = fmax_c(e, cr[c]);
                    }
                }
                uint bits = 8u;                                   // 0x24f0
                if (K.s75 > cr[0]) bits = raw_u(a1e0, 0x52cu) == 0x3f800000u ? 9u : 8u;
                bits = K.s75 > cr[1] ? (bits | 2u) : bits;
                bits = K.s75 > cr[2] ? (bits | 4u) : bits;
                int ci = int(firstbitlow(bits));                  // 0x2690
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
                P float fade = 0.0f;
                if (fade_on) {
                    bool sel = !K.fc8 ? K.casc3 : K.f3c3;         // 0x2720-0x2764
                    P float m = fmin_c(fmin_c(cr[0], cr[1]), cr[2]);   // 0x2724 v_min3
                    m = min(1.0f, m);
                    P float m3 = fmin_c(m, cr[3]);
                    m = sel ? m : m3;
                    m = sat(mad(m, asfloat(0x41855556u), asfloat(0xc0e00000u)));
                    fade = lmul(m, m);
                }
                P float shv = 1.0f;
                if (1.0f > fade) {
                    P float f01 = lmul(asfloat(0x3dcccccdu), fc);
                    P float w93 = fmax_c(0.0f, v93);
                    P float f005 = lmul(asfloat(0x3d4ccccdu), fc);
                    P float bias = w93 < f01 ? f005 : 0.0f;
                    float bw = cbv_f(b280, (((uint(ci) + 9u) * 16u) + 8u) & 0xfffffffcu);   // 0x27d4 idxen, offset 8
                    zz = mad(-bias, bw, zz);
                    Texture2D<float4> ta0 = ResourceDescriptorHeap[sB_a0];
                    shv = ta0.SampleCmpLevelZero(samp_f, float2(xx, vv), zz);        // 0x27f8
                }
                P float om = K.lim - shv;                         // 0x2810
                shv = mad(om, fade, shv);                         // 0x2814
                P float c93 = lmul(cl, ds);                       // 0x2818
                sh = lmul(c93, shv);                              // 0x281c
            }

            // 0x2820-0x2a08: the caustics.
            P float plen0 = sqrt(K.pl2);                          // 0x2820
            P float sz4 = max(asfloat(0x38d1b717u), K.sun_dir.z);
            P float3 cau = 1.0f;
            P float v84c = sat(lmul(K.s49, mx3));                 // 0x2834
            P float dt = plen0 + tt;                              // 0x2844
            sz4 = rcp_c(sz4);
            P float fd = dt + asfloat(0xc1c80000u);
            fd = sat(lmul(asfloat(0x3d23d70au), fd));
            P float plen = lmul(dep, sz4);                        // 0x2860
            fd = fmax_c(fd, v84c);                                // 0x2864
            if (1.0f > fd) {
                P float ox2 = lmul(K.sun_dir.x, plen);
                P float oy2 = lmul(K.sun_dir.y, plen);
                P float kk = lmul(K.c760z, plen);
                if (K.f778) {
                    P float q = lmul(K.s60, plen);
                    q = max(asfloat(0x38d1b717u), q);
                    q = rcp_c(q);
                    kk = q + kk;
                }
                P float km = -1.0f + kk;
                P float c106 = lmul(K.wave_k, km);
                P float c107 = mad(K.wave_k, km, 1.0f);
                if (0.0f < c107) {
                    P float lv = lmul(K.s73, dt);                 // 0x28e0
                    P float l2 = mad(asfloat(0x43fa0000u), v84c, 1.0f);
                    P float cy2 = py + K.s86;
                    P float cx2 = px + K.s86;
                    int li = int(lv);
                    l2 = lmul(l2, plen);
                    cy2 = cy2 + oy2;
                    cx2 = cx2 + ox2;
                    li = li + 1;
                    l2 = mad(l2, K.c760w, 1.0f);
                    P float u104 = mad(K.c760y, cy2, K.j68);
                    P float u105 = mad(K.c760y, cx2, K.j67);
                    P float flv = float(li);
                    l2 = log2(l2);
                    P float u102 = mad(K.c760y, cx2, K.j69);
                    P float u101 = mad(K.c760y, cy2, K.j70);
                    flv = log2(flv);
                    flv = fmax_c(flv, l2);
                    Texture2D<float4> t8e0 = ResourceDescriptorHeap[sA_8e0];
                    float3 ca = t8e0.SampleLevel(samp_e, float2(u102, u101), flv).xyz;   // 0x2968
                    float3 cb = t8e0.SampleLevel(samp_e, float2(u105, u104), flv).xyz;   // 0x2974
                    P float w104 = sat(mad(K.wave_k, c106, 1.0f));
                    P float dxa = ca.x - cb.x;
                    P float dya = ca.y - cb.y;
                    P float dza = ca.z - cb.z;
                    P float qx2 = mad(dxa, K.s46, cb.x);
                    P float qy2 = mad(dya, K.s46, cb.y);
                    P float qz2 = mad(dza, K.s46, cb.z);
                    P float n82 = mad(-K.s59, qx2, 1.0f);
                    P float m75 = lmul(K.s59, qx2);
                    P float n69 = mad(-K.s59, qy2, 1.0f);
                    P float m78 = lmul(K.s59, qy2);
                    P float n70 = mad(-K.s59, qz2, 1.0f);
                    P float m79 = lmul(K.s59, qz2);
                    m75 = mad(n82, w104, m75);
                    n82 = mad(-n82, w104, n82);
                    m78 = mad(n69, w104, m78);
                    n69 = mad(-n69, w104, n69);
                    m79 = mad(n70, w104, m79);
                    n70 = mad(-n70, w104, n70);
                    m75 = mad(n82, fd, m75);
                    m78 = mad(n69, fd, m78);
                    m79 = mad(n70, fd, m79);
                    cau = float3(m75, m78, m79);
                }
            }

            // 0x2a0c-0x2aa4: the sun's in-scatter.
            ek = float3(lmul(asfloat(0xbfb8aa3bu), ext.x), lmul(asfloat(0xbfb8aa3bu), ext.y), lmul(asfloat(0xbfb8aa3bu), ext.z));
            wd = tt + K.d37;                                      // 0x2a1c
            P float pr = lmul(K.sun_r, phx);
            P float a104 = lmul(ek.x, plen);
            P float a105 = lmul(ek.y, plen);
            P float a100 = lmul(ek.z, plen);
            P float f106 = sat(lmul(asfloat(0x3b800000u), wd));   // 0x2a40
            P float pg = lmul(K.sun_g, phy);
            pr = lmul(pr, sh);
            P float x107 = exp2(a100);
            pg = lmul(pg, sh);
            P float pb = lmul(K.sun_b, phz);
            pr = lmul(pr, cau.x);
            P float x104 = exp2(a104);
            pg = lmul(pg, cau.y);
            pb = lmul(pb, sh);
            P float s99 = sat((f106 + -0.5f) * 2.0f);             // 0x2a5c clamp mul:2
            P float x105 = exp2(a105);
            P float pb2 = lmul(pb, cau.z);
            P float s102 = mad(s99, -2.0f, 3.0f);
            s99 = lmul(s99, s99);
            sun.x = lmul(pr, x104);
            sun.z = lmul(pb2, x107);
            P float sm = lmul(s99, s102);                         // 0x2a90
            sun.y = lmul(pg, x105);

            // 0x2aa8-0x2c40: the ambient.
            P float ar = 0.0f, ag = 0.0f, ab = 0.0f;
            if (1.0f > sm) {
                Raw a120 = rA_120;
                P float om = 1.0f - sm;
                float a400 = raw_f(a180, 0x400u), a404 = raw_f(a180, 0x404u);
                float a120_0 = raw_f(a120, 0x0u);
                P float w = mad(a404, wd, 1.0f);
                w = log2(w);
                w = lmul(a400, w);
                w = fmax_c(0.0f, w);
                Texture3D<float4> t800 = ResourceDescriptorHeap[sA_800];
                float3 s3 = t800.SampleLevel(samp_b, float3(K.u, K.v, w), 0.0f).xyz;  // 0x2b10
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
                P float e = lmul(asfloat(0xbfb8aa3bu), dep);
                P float ws = lmul(asfloat(0x3f62dfcfu), sm);
                P float eb = lmul(e, ext.z);
                P float eg = lmul(e, ext.y);
                P float er = lmul(e, ext.x);
                eb = exp2(eb);
                er = exp2(er);
                float4 a7cc = float4(raw_f(a180, 0x7ccu), raw_f(a180, 0x7d0u), raw_f(a180, 0x7d4u), 0.0f);
                float a120_8 = raw_f(a120, 0x8u);
                eg = exp2(eg);
                P float tu = mad(a7cc.z, K.posx, a7cc.x);         // 0x2be8
                P float tv = mad(a7cc.z, K.posy, a7cc.y);         // 0x2bf0
                Texture2DArray<float4> t4e0 = ResourceDescriptorHeap[sA_4e0];
                float3 s3 = t4e0.SampleLevel(samp_b, float3(tu, tv, 0.0f), 0.0f).xyz;   // 0x2c0c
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

            // 0x2c44-0x2e50: the cluster of the sample, for samples within the clusters' range.
            P float ib = lmul(asfloat(0x3ea2f983u), ab);
            P float ir = lmul(asfloat(0x3ea2f983u), ar);
            P float ig = lmul(asfloat(0x3ea2f983u), ag);
            amb = float3(lmul(K.amb, ir), lmul(K.amb, ig), lmul(K.amb, ib));   // 0x2c78-0x2ca8
            if (inr) {
                Raw b40 = rB_40;
                uint d518 = raw_u(a1e0, 0x518u), d514 = raw_u(a1e0, 0x514u), d510 = raw_u(a1e0, 0x510u);
                float b44 = raw_f(b40, 0x44u), b48 = raw_f(b40, 0x48u), b34 = raw_f(b40, 0x34u);
                uint qy = udiv_c(uint(lmul(b48, K.v)), d518);    // 0x2d3c-0x2dec
                uint qx = udiv_c(uint(lmul(b44, K.u)), d518);    // 0x2d30-0x2db0
                uint y105 = d514 * qy;                            // 0x2e04
                Texture2D<float4> t5a0 = ResourceDescriptorHeap[sA_5a0];
                float zf = t5a0.Load(int3(qx, qy, 0)).y;          // 0x2df0
                uint x106 = (d514 * qx) * d510;                   // 0x2dfc, 0x2e14
                P float zr = med3(zf, b34, K.maxd);
                zr = rcp_c(zr);
                zr = sat(lmul(wd, zr));
                zr = lmul(float(d514), zr);
                uint zi = min(uint(zr), d514 - 1u);               // 0x2e3c
                uint cidx = y105 + zi + x106;                     // 0x2e40
                c13 = cidx * 13u;                                 // 0x2e48, 0x2e50
            }
        }

        if (inr) walk_lights(c13, lights.x, lights.y, cam);

        // 0x4a14-0x4afc: the step.
        P float3 Sn = 0.0f, Tn = 0.0f, Fn = 0.0f;
        P float Dn = 0.0f;
        if (alive) {
            P float k84 = lmul(asfloat(0xbfb8aa3bu), seg);
            P float lx_ = amb.x + sun.x;
            P float ly_ = amb.y + sun.y;
            P float lz_ = amb.z + sun.z;
            P float tw = tt - D;                                  // 0x4a28
            P float x94 = lmul(k84, ext.x);
            P float x95 = lmul(k84, ext.y);
            P float x84 = lmul(k84, ext.z);
            lx_ = lx_ + accP.x;
            ly_ = ly_ + accP.y;
            x94 = exp2(x94);
            lz_ = lz_ + accP.z;
            P float m91 = max(asfloat(0x358637bdu), ext.x);
            P float m88 = max(asfloat(0x358637bdu), ext.y);
            P float m89 = max(asfloat(0x358637bdu), ext.z);
            x84 = exp2(x84);
            ly_ = lmul(sc.y, ly_);
            lz_ = lmul(sc.z, lz_);
            lx_ = lmul(sc.x, lx_);
            x95 = exp2(x95);
            P float o92 = 1.0f - x94;
            Fn.x = i == 0u ? accI.x : F.x;                        // 0x4a80
            P float r93 = rcp_c(m91);
            lx_ = lmul(lx_, o92);
            P float o97 = 1.0f - x84;
            Tn.x = lmul(x94, T.x);
            Fn.y = i == 0u ? accI.y : F.y;                        // 0x4a98
            P float o96 = 1.0f - x95;
            P float r88 = rcp_c(m88);
            lz_ = lmul(lz_, o97);
            ly_ = lmul(ly_, o96);
            P float r89 = rcp_c(m89);
            lx_ = lmul(lx_, r93);
            P float t2 = lmul(Tn.x, Tn.x);
            Fn.z = i == 0u ? accI.z : F.z;                        // 0x4abc
            ly_ = lmul(ly_, r88);
            Tn.z = lmul(x84, T.z);
            lz_ = lmul(lz_, r89);
            Sn.x = mad(lx_, T.x, S.x);
            P float t4 = lmul(t2, t2);
            Sn.y = mad(ly_, T.y, S.y);
            Tn.y = lmul(x95, T.y);
            Sn.z = mad(lz_, T.z, S.z);
            Dn = mad(t4, tw, D);                                  // 0x4af0
            // A step that comes out as no number is not taken: one lane's would be in the sums of all 64.
            if (!(finite(Sn) && finite(Tn))) { Sn = S; Tn = T; }
            if (!finite(Dn)) Dn = D;                              // infinite where no surface lies along the ray
        }

        if (alive) { F = Fn; D = Dn; }
        meet_pass(i, chosen, Sn, Tn, S, T);
    }

    // 0x5344-0x57ac: what lies past the march, and the last slices, to the distance B+0x180 holds for the 8 x 8 tile.
    Raw a120 = rA_120;
    float a120_0 = raw_f(a120, 0x0u), a120_4 = raw_f(a120, 0x4u);
    P float3 left = S;
    if (go) {
        Texture2D<float4> t120 = ResourceDescriptorHeap[sB_120];
        float3 far = t120.SampleLevel(samp_c, float2(K.u, K.v), 0.0f).xyz;    // 0x5368
        P float3 past;
        past.x = mad(a120_0, far.x, S.x);
        past.y = mad(a120_0, far.y, S.y);
        past.z = mad(a120_0, far.z, S.z);
        if (finite(past)) S = past;
    }
    if (writer) {
        Texture2D<float4> t180 = ResourceDescriptorHeap[sB_180];
        meet_end(go, chosen, left, S, T, t180.Load(int3(K.px >> 3u, K.py >> 3u, 0)).x);   // 0x5690
    }

    // 0x57c8-0x5874: the outputs.
    if (inc) {
        RWTexture2D<float4> o260 = ResourceDescriptorHeap[sB_260];
        RWTexture2D<float4> o240 = ResourceDescriptorHeap[sB_240];
        RWTexture2D<float4> o1c0 = ResourceDescriptorHeap[sB_1c0];
        RWTexture2D<float4> o220 = ResourceDescriptorHeap[sB_220];
        bool none = 0.0f == fmax_c(K.o19, K.o20);                 // 0x57f4, 0x5808
        o260[uint2(K.px, K.py)] = float4(lmul(a120_4, S.x), lmul(a120_4, S.y), lmul(a120_4, S.z), 0.0f);   // 0x585c
        o240[uint2(K.px, K.py)] = float4(none ? 0.0f : T.x, none ? 0.0f : T.y, none ? 0.0f : T.z, 1.0f);   // 0x5864
        o1c0[uint2(K.px, K.py)] = float4(D, 0.0f, 0.0f, 0.0f);    // 0x586c
        o220[uint2(K.px, K.py)] = float4(lmul(a120_4, F.x), lmul(a120_4, F.y), lmul(a120_4, F.z), 0.0f);   // 0x5874
    }
}

[numthreads(64, 1, 1)]
void main(uint3 gid : SV_GroupID, uint idx : SV_GroupIndex)
{
    uint lx = idx & 7u, ly = (idx >> 3u) & 7u;                    // console thread
    if (idx == 0u) g_waves = 0u;
    cB_2c0 = cbv(tbl_b(0x2c0u));
#ifdef TV_TILED_LOCAL_LIGHTS
    // The local-light tiles (0x30-0x8c): one group per entry of the tile list, which grows down
    // from its count (frame constants +0xbc); each entry is a pixel origin, x in its low 16 bits.
    // User-data dword 8 is the first entry of a split dispatch.
    Buffer<float4> tiles = ResourceDescriptorHeap[min(entry(ud[1].y, 0x40u), NULL_SLOT)];
    uint slot = cbv_u(cB_2c0, 0xbcu) - 1u - (gid.x + ud[2].x);
    uint origin = asuint(tiles.Load(int(min(slot, MAX_ELEMENT))).x);
    uint2 pixel = (uint2(origin & 0xffffu, origin >> 16u) & ~7u) + uint2(lx, ly);
#else
    uint2 pixel = gid.xy * 8u + uint2(lx, ly);                    // 0x2c, 0x3c
#endif

    // 0x0-0x190: the pixel's two depths alone tell which copy takes it, 0 none.
    float4 size = cbv_f4(cB_2c0, 0x10u);                          // the picture's, and one over it
    P float fx0 = float(pixel.x) + 0.5f;                          // 0x84, 0xa0
    P float fy0 = float(pixel.y) + 0.5f;
    P float u = fx0 * size.z;                                     // 0xac v_mul_f32
    P float v = fy0 * size.w;                                     // 0xb0
    uint copy = 0u;
    float4 g160 = 0.0f, g100 = 0.0f;
    if (pixel.x < uint(size.x) && pixel.y < uint(size.y)) {       // 0x5c-0x74
        Texture2D<float4> t160 = ResourceDescriptorHeap[min(tbl_b(0x160u), NULL_SLOT)];
        Texture2D<float4> t100 = ResourceDescriptorHeap[min(tbl_b(0x100u), NULL_SLOT)];
        g160 = t160.GatherRed(samp_a, float2(u, v));              // 0xc0
        g100 = t100.GatherRed(samp_a, float2(u, v));              // 0xc8
        bool dry160 = all(g160 == 0.0f), dry100 = all(g100 == 0.0f);
#ifdef TV_TILED_LOCAL_LIGHTS
        // 0x90-0x13c: user-data dword 6 picks which side of the depth test this pass writes.
        bool front = fmax_c(fmax_c(fmax_c(g160.x, g160.y), g160.z), g160.w) > fmax_c(fmax_c(fmax_c(g100.x, g100.y), g100.z), g100.w);
        bool mine = front == (ud[1].z == 0u), dry = front ? dry160 : dry100;
        copy = mine && !dry ? 1u : 0u;
#elif defined(TV_PORTALS_ONLY)
        // Pixels with the first depth in front are another program's.
        bool mine = !(fmax_c(fmax_c(fmax_c(g160.x, g160.y), g160.z), g160.w) > fmax_c(fmax_c(fmax_c(g100.x, g100.y), g100.z), g100.w));
        bool dry = dry160 && dry100;
        copy = mine && !dry ? (dry160 ? 1u : 2u) : 0u;
#else
        const bool mine = true;
        bool dry = dry160 && dry100;
        copy = dry ? 0u : (dry160 ? 1u : 2u);
#endif
        if (mine && dry) {                                        // no water: nothing scattered, all let through
            RWTexture2D<float4> o260 = ResourceDescriptorHeap[min(tbl_b(0x260u), NULL_SLOT)];
            RWTexture2D<float4> o240 = ResourceDescriptorHeap[min(tbl_b(0x240u), NULL_SLOT)];
            o260[pixel] = 0.0f;                                   // 0x178
            o240[pixel] = float4(1.0f, 1.0f, 1.0f, 0.0f);         // 0x180
#ifdef TV_TILED_LOCAL_LIGHTS
            RWTexture2D<float4> o1c0 = ResourceDescriptorHeap[min(tbl_b(0x1c0u), NULL_SLOT)];
            o1c0[pixel] = 0.0f;                                   // 0x1e4-0x1f4
#endif
        }
    }

    // One count tells each host wave its own number and the group which copies have a lane; a group without any
    // leaves here, before the views and the setup.
    uint count = 1u | (WaveActiveAnyTrue(copy == 1u) ? 0x100u : 0u) | (WaveActiveAnyTrue(copy == 2u) ? 0x10000u : 0u);
    GroupMemoryBarrierWithGroupSync();
    uint before = 0u;
    if (WaveIsFirstLane()) InterlockedAdd(g_waves, count, before);
    GroupMemoryBarrierWithGroupSync();
    uint copies = g_waves >> 8u;
    if (copies == 0u) return;
    wave_id = WaveReadLaneFirst(before) & 0xffu;
    wave_n = g_waves & 0xffu;
    meet_set = 0u;
    views_init();
    K = (Setup)0;
    if (copy != 0u) K = setup(pixel, float2(u, v), g160, g100);
#ifdef TV_TILED_LOCAL_LIGHTS
    run_copy(copy == 1u, lx, ly);
#else
    [loop] for (uint c = 1u; c <= 2u; c++) {                      // 0x194-0x587c, 0x5888-0xaef0
        if (((copies >> (8u * (c - 1u))) & 0xffu) != 0u) run_copy(copy == c, lx, ly);
    }
#endif
}
