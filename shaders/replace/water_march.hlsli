// What the marches through water share after the setup (K): the meetings of the group, one light, the walk over a
// cluster's lights, the froxel slices and the frame of the march. A program defines before it: MARCH_PASSES,
// MARCH_POWER, VOLUME_S and VOLUME_T (the slots of the two volumes) and, where the lights' part without the phase is an
// output, MARCH_FIRST_LIGHT. The addresses at the lines are 6871d6e4b3ac9a10's.
#ifndef WATER_MARCH_HLSLI
#define WATER_MARCH_HLSLI

// ---- group memory ----
// g_meet: the meetings through which a value of the console's wave of 64 is made from the host waves' own: each
// host wave writes its parts into its own dwords, one barrier, every thread reads them all. The two sets
// alternate, so a meeting's dwords are written again only after the next meeting's barrier, which every thread
// passes after its reads: no barrier after the reads. Every meeting is made by every thread of the group.
static const uint MAX_WAVES = 16u;                                // 64 threads, waves of 4 lanes or more
static const uint MEET_WORDS = 14u;
groupshared uint g_meet[2][MAX_WAVES][MEET_WORDS];
groupshared uint g_waves;     // the host waves, one in each of the low bytes' counts: all, with copy 1, with copy 2
static uint wave_id;          // the host wave's index in the group
static uint wave_n;           // host waves in the group
static uint meet_set;         // the set of g_meet the next meeting uses

void meet_put(uint at, float3 s, float3 t, uint n)
{
    uint v[7] = { asuint(s.x), asuint(s.y), asuint(s.z), asuint(t.x), asuint(t.y), asuint(t.z), n };
    [unroll] for (uint k = 0u; k < 7u; k++) g_meet[meet_set][wave_id][at + k] = v[k];
}
uint meet_get(uint w, uint k) { return g_meet[meet_set][w][k]; }

// The sums of s and t and the count, from dword `at` of each wave's: wave 0's sum, then plus the others'.
struct Sums { float3 s, t; float n; };
Sums meet_sums(uint at)
{
    P float3 rs = float3(asfloat(meet_get(0u, at)), asfloat(meet_get(0u, at + 1u)), asfloat(meet_get(0u, at + 2u)));
    P float3 rt = float3(asfloat(meet_get(0u, at + 3u)), asfloat(meet_get(0u, at + 4u)), asfloat(meet_get(0u, at + 5u)));
    uint n = meet_get(0u, at + 6u);
    for (uint k = 1u; k < wave_n; k++) {
        rs = rs + float3(asfloat(meet_get(k, at)), asfloat(meet_get(k, at + 1u)), asfloat(meet_get(k, at + 2u)));
        rt = rt + float3(asfloat(meet_get(k, at + 3u)), asfloat(meet_get(k, at + 4u)), asfloat(meet_get(k, at + 5u)));
        n += meet_get(k, at + 6u);
    }
    Sums r;
    r.s = rs; r.t = rt; r.n = float(n);
    return r;
}

// v_cubeid/cubema/cubesc/cubetc on (x, y, z), with the face index shifted by `sh`.
float3 cube_face(float x, float y, float z, uint sh)
{
    float ax = abs(x), ay = abs(y), az = abs(z);
    bool zm = (az >= ax) && (az >= ay);
    bool ym = ay >= ax;
    P float ma = (zm ? z : (ym ? y : x)) * 2.0f;
    P float sc = zm ? (z < 0.0f ? -x : x) : (ym ? x : (x < 0.0f ? z : -z));
    P float tc = zm ? -y : (ym ? (y < 0.0f ? -z : z) : -y);
    float id = zm ? (z < 0.0f ? 5.0f : 4.0f) : (ym ? (y < 0.0f ? 3.0f : 2.0f) : (x < 0.0f ? 1.0f : 0.0f));
    P float r = 1.0f / abs(ma);
    P float u = mad(r, sc, 0.5f);
    P float v = mad(r, tc, 0.5f);
    return float3(u, v, float(uint(id) >> sh));
}

// ---- the lane's state through the march ----
static Setup K;
static float tt;              // the sample's distance
static float dep;             // depth below B+0x2c0 [0xd8]
static float3 rp;             // the sample's position (camera added back, 0x2ff4-0x2ffc)
static float phk;
#ifdef MARCH_FIRST_LIGHT
static float3 accI;           // the lights' in-scatter, without phase
#endif
static float3 accP;           // the lights' in-scatter, with the phase
static float3 ek;             // (0x2a0c-0x2a20): -log2(e) * extinction

// One light of the cluster (0x3118-0x4968).
void light_one(uint L)
{
    Raw a200 = rA_200;
    uint base = L << 9u;                                          // 0x3128
    uint b16 = base | 16u;                                        // 0x312c
    uint4 rl0 = raw_u4(a200, b16);
    uint r10 = rl0.x, r14 = rl0.y, r18 = rl0.z, r1c = rl0.w;
    if ((r18 & 0x20000u) != 0u) return;                           // switched off
    float3 lp = raw_f3(a200, base);
    float lpx = lp.x, lpy = lp.y, lpz = lp.z;
    P float dy = lpy - rp.y;                                      // 0x3158
    P float dx = lpx - rp.x;                                      // 0x315c
    P float dz = lpz - rp.z;                                      // 0x3160

    // 0x3218-0x3420: the light's strength.
    P float inten;
    {
        P float en = 1.0f;
        uint f = r18;
        if (K.filter) {
            bool b22 = ((f >> 22u) & 1u) == 1u;
            bool n23 = (f & 0x800000u) == 0u;
            en = (n23 && b22) ? 0.0f : 1.0f;                      // 0x3290
        }
        P float e94 = lmul(en, K.bitf);                           // 0x32a4
        e94 = ((f >> 20u) & 1u) == 1u ? e94 : en;                 // 0x32cc
        P float e90 = lmul(e94, K.bitn);                          // 0x32dc
        e90 = ((f >> 21u) & 1u) == 1u ? e90 : e94;                // 0x32f0
        if ((f & 0x1000000u) != 0u) {
            uint w3c = raw_u(a200, base + 60u);                   // 0x331c
            P float occ = 1.0f;
            if (w3c > 0xffffffu) {
                uint n = w3c >> 24u;
                uint kk = 0u;
                do {                                              // 0x3340-0x3398: n planes, at most 255
                    uint off = base + ((((kk << 5u) | 16u) + 0x90u));
                    kk++;
                    float4 pl = raw_f4(a200, off);
                    P float o = lmul(-dy, pl.y);
                    o = mad(-dx, pl.x, o);
                    o = mad(-dz, pl.z, o);
                    o = sat(o + pl.w);
                    o = lmul(o, o);
                    occ = lmul(o, occ);
                } while (kk < n && occ != 0.0f);                  // 0 stays 0
            }
            P float om = 1.0f - occ;
            occ = ((f >> 27u) & 1u) == 1u ? om : occ;
            e90 = lmul(occ, e90);
        }
        inten = mad(h_lo((r10 >> 17u) & 0x7fe0u), e90, 0.0f);
    }

    if (!(inten < 0.0f || inten > 0.0f)) return;                  // v_cmpx_lg: the light has no strength

    // The distance and, for every kind but a line, the range: past it the light's part is 0 whatever its shadow.
    P float d2 = lmul(dy, dy);                                    // 0x3174
    d2 = mad(dx, dx, d2);
    d2 = mad(dz, dz, d2);                                         // 0x31a8
    uint type = r18 >> 30u;
    uint4 rl7 = raw_u4(a200, base + 0x70u);
    uint w70 = rl7.x, w74 = rl7.y, w78 = rl7.z, w7c = rl7.w;
    P float range = 1.0f;
    if (type != 2u) {
        range = mad(h_hi(w7c), d2, 0.0f);
        range = sat(mad(-range, range, 1.0f));
        if (range == 0.0f) return;
    }

    // The light's own shadow.
    uint si = (r10 >> 9u) & 0x1ffu;
    P float shd = 1.0f;
    uint w60 = raw_u(a200, base + 0x60u);
    if (si != 0x1ffu) {
        Raw a0 = rA_0;
        Raw a180 = rA_180;
        uint sb = si * 0x88u;
        uint w0 = raw_u(a0, sb);
        float3 dc = float3(raw_f(a180, 0xdcu), raw_f(a180, 0xe0u), raw_f(a180, 0xe4u));
        float m10 = raw_f(a0, sb + 16u), m14 = raw_f(a0, sb + 20u), m18 = raw_f(a0, sb + 24u), m1c = raw_f(a0, sb + 28u);
        float m20 = raw_f(a0, sb + 32u), m24 = raw_f(a0, sb + 36u), m28 = raw_f(a0, sb + 40u), m2c = raw_f(a0, sb + 44u);
        float m30 = raw_f(a0, sb + 48u), m34 = raw_f(a0, sb + 52u), m38 = raw_f(a0, sb + 56u), m3c = raw_f(a0, sb + 60u);
        uint hw = raw_u(a0, sb + 4u);
        float k5c = raw_f(a0, sb + 0x5cu), k64 = raw_f(a0, sb + 0x64u);
        P float py = m38 + rp.y;
        P float px = m34 + rp.x;
        P float pz = m3c + rp.z;
        py = dc.y + py;
        px = dc.x + px;
        pz = dc.z + pz;
        if ((w0 & 3u) == 3u) {
            // A projected map.
            P float w = lmul(m2c, py);
            P float pp = lmul(py, py);
            P float v = lmul(m20, py);
            w = mad(m28, px, w);
            P float u = lmul(m14, py);
            pp = mad(px, px, pp);
            w = mad(m30, pz, w);
            u = mad(m10, px, u);
            v = mad(m1c, px, v);
            pp = mad(pz, pz, pp);
            P float rw = rcp_c(w);
            u = mad(m18, pz, u);
            v = mad(m24, pz, v);
            P float pl = sqrt(pp);
            u = lmul(u, rw);
            v = lmul(v, rw);
            u = mad(u, -0.5f, 0.5f);
            v = mad(v, 0.5f, 0.5f);
            P float dref = mad(k5c, pl, -k64);
            Texture2D<float4> st = ResourceDescriptorHeap[NonUniformResourceIndex(heap_index(hw))];
            shd = st.SampleCmpLevelZero(samp_f, float2(u, v), dref);
        } else {
            // A cube of faces in a 2D array.
            P float a = lmul(m14, py);
            P float b = lmul(m20, py);
            P float c = lmul(m2c, py);
            a = mad(m10, px, a);
            b = mad(m1c, px, b);
            c = mad(m28, px, c);
            a = mad(m18, pz, a);
            b = mad(m24, pz, b);
            c = mad(m30, pz, c);
            P float l2 = lmul(a, a);
            l2 = mad(b, b, l2);
            l2 = mad(c, c, l2);
            P float rl = rsqrt(l2);
            P float pl = sqrt(l2);
            P float z = lmul(-c, rl);
            P float y = lmul(-b, rl);
            P float x = lmul(-a, rl);
            P float dref = mad(k5c, pl, -k64);
            float3 f = cube_face(x, y, z, (w0 >> 6u) & 1u);
            Texture2DArray<float4> st = ResourceDescriptorHeap[NonUniformResourceIndex(heap_index(hw))];
            shd = st.SampleCmpLevelZero(samp_f, f, dref);
        }
        P float s = shd + -1.0f;
        s = lmul(asfloat(0x3b808081u), s);
        shd = mad(s, ubyte(w60, 3u), 1.0f);
    }
    P float s2 = shd + -1.0f;
    s2 = lmul(asfloat(0x3b808081u), s2);
    shd = mad(s2, ubyte(w60, 3u), 1.0f);
    P float str = lmul(shd, inten);
    if (!(str < 0.0f || str > 0.0f)) return;

    // The light's axes: A = normalised (lo r20, hi r20, lo r24), B = normalised (lo r14, hi r14, lo r18), C = A x B
    // (0x3148-0x3210), and the direction to it.
    uint4 rl2 = raw_u4(a200, b16 + 16u);
    uint r20 = rl2.x, r24 = rl2.y, r28 = rl2.z, r2c = rl2.w;
    P float qb = mad(h_hi(r14), h_hi(r14), 0.0f);                 // 0x3148
    P float qa = mad(h_hi(r20), h_hi(r20), 0.0f);                 // 0x3150
    qb = mad(h_lo(r14), h_lo(r14), qb);
    qa = mad(h_lo(r20), h_lo(r20), qa);
    qb = mad(h_lo(r18), h_lo(r18), qb);
    qa = mad(h_lo(r24), h_lo(r24), qa);
    float hs_lo = h_lo(r2c);                                      // 0x319c
    float hs_hi = h_hi(r2c);                                      // 0x319c
    qb = rsqrt(qb);
    qa = rsqrt(qa);
    P float Ax = mad(qa, h_lo(r20), 0.0f);
    P float Ay = mad(qa, h_hi(r20), 0.0f);
    P float By = mad(qb, h_hi(r14), 0.0f);
    P float Az = mad(qa, h_lo(r24), 0.0f);
    P float Bx = mad(qb, h_lo(r14), 0.0f);
    P float Bz = mad(qb, h_lo(r18), 0.0f);
    P float rd = rsqrt(d2);                                       // 0x31c0
    P float t96 = lmul(Ax, By);
    P float t85 = lmul(Ay, Bz);
    P float dl = sqrt(d2);                                        // 0x31ec
    P float t89 = lmul(Az, Bx);
    P float Cx = mad(Az, By, -t85);
    P float Cz = mad(Ay, Bx, -t96);
    P float Lz = lmul(rd, dz);
    P float Ly = lmul(rd, dy);
    P float Lx = lmul(rd, dx);
    P float Cy = mad(Ax, Bz, -t89);

    // What every type reads.
    P float dB = lmul(dy, By);
    dB = mad(dx, Bx, dB);
    dB = mad(dz, Bz, dB);
    uint4 rl3 = raw_u4(a200, base + 0x30u), rl4 = raw_u4(a200, base + 0x40u), rl5 = raw_u4(a200, base + 0x50u);
    uint w30 = rl3.x, w34 = rl3.y, w3c = rl3.w;
    float w38 = asfloat(rl3.z);
    uint w40 = rl4.x, w44 = rl4.y, w4c = rl4.w;
    uint w50u = rl5.x, w54u = rl5.y, w5c = rl5.w;
    float w58 = asfloat(rl5.z);
    uint gobo = w30 & 0xffffffu;
    float h3c = h_lo(w3c);
    P float hh = mad(h_lo(r2c), h_lo(r2c), 0.0f);
    uint proj = w4c & 0xffffffu;
    P float lod = float((r10 >> 18u) & 15u);
    P float g78x = h_lo(w78);
    P float g78y = h_hi(w78);
    float3 gc = 1.0f;
    P float d2c = d2;
    float3 pc = 1.0f;
    P float att;
    P float3 Ln;
    if (type == 1u) {
        // A spot.
        Raw a80 = rA_80;
        P float b107 = ubyte(w40, 3u);
        P float y93 = mad(By, dB, -dy);
        P float n99 = mad(-dB, 1.0f, -h_hi(w5c));
        P float t106 = lmul(By, Ly);
        P float x92 = mad(Bx, dB, -dx);
        P float k100 = lmul(asfloat(0x3b808081u), b107);
        y93 = lmul(y93, y93);
        P float c102 = fmax_c(0.0f, n99);
        P float z91 = mad(Bz, dB, -dz);
        P float a108 = mad(h_lo(w44), 1.0f, -h_hi(w44));
        P float p101 = mad(k100, By, lpy);
        P float p103 = mad(k100, Bx, lpx);
        y93 = mad(x92, x92, y93);
        P float p105 = mad(k100, Bz, lpz);
        P float c92 = mad(Bx, -Lx, -t106);
        P float p99 = p101 - rp.y;
        P float f101 = range;
        float a80w = raw_f(a80, L << 3u);
        P float p100 = p103 - rp.x;
        P float q103 = lmul(p99, p99);
        c102 = sat(mad(c102, h_lo(w5c), 0.0f));
        y93 = mad(z91, z91, y93);
        c92 = sat(mad(-Bz, Lz, c92));
        p105 = p105 - rp.z;
        P float c91 = lmul(c102, c102);
        q103 = mad(p100, p100, q103);
        f101 = lmul(f101, f101);
        y93 = sqrt(y93);
        c102 = mad(c102, -2.0f, 3.0f);
        c91 = lmul(c91, a108);
        q103 = mad(p105, p105, q103);
        P float r104 = sat(mad(d2, h3c, w38));
        bool front = a80w >= -dB;
        c91 = mad(c91, c102, h_hi(w44));
        P float q102 = q103 + hh;
        c92 = sat(mad(c92, h_lo(r1c), h_hi(r1c)));
        P float m97 = mad(asfloat(0xbb808081u), b107, -dB);
        P float on = front ? 1.0f : 0.0f;
        c91 = sat(lmul(c91, y93));
        P float rq = rcp_c(q102);
        P float e108 = mad(-c92, c92, 3.0f);
        P float e102 = mad(c92, -c92, c92);
        P float s98 = lmul(on, str);
        e108 = mad(-c92, c92, e108);
        s98 = lmul(f101, s98);
        P float e101 = lmul(c92, c92);
        P float a90 = lmul(hh, rq);
        s98 = lmul(s98, r104);
        e101 = lmul(e101, e101);
        P float e104 = mad(c91, -2.0f, 3.0f);
        c91 = lmul(c91, c91);
        a90 = lmul(w58, a90);
        P float s92 = lmul(s98, c92);
        e102 = mad(e101, e108, e102);
        P float rn = rsqrt(q103);
        c91 = mad(-c91, e104, 1.0f);
        s92 = lmul(s92, e102);
        P float s104 = lmul(s92, c91);
        Ln.z = lmul(p105, rn);
        Ln.y = lmul(p99, rn);
        Ln.x = lmul(p100, rn);
        att = lmul(a90, s104);
        if (!(0.0f < att)) return;                                // 0x48f8: it gives nothing
        if (gobo != 0u) {
            P float b106 = mad(Bx, Lx, t106);
            P float g98 = lmul(Ay, Ly);
            P float g89 = lmul(Cy, Ly);
            P float hv = mad(h_hi(w70), 0.5f, 0.0f);
            P float hu = mad(h_lo(w70), 0.5f, 0.0f);
            b106 = mad(Bz, Lz, b106);
            g98 = mad(Ax, Lx, g98);
            g89 = mad(Cx, Lx, g89);
            g98 = mad(Az, Lz, g98);
            g89 = mad(Cz, Lz, g89);
            P float g88 = mad(h_hi(r28), b106, 0.0f);
            g89 = mad(h_lo(r28), g89, 0.0f);
            g98 = mad(g98, h_lo(r28), 0.0f);
            g88 = rcp_c(g88);
            g98 = lmul(g98, g88);
            g88 = lmul(g89, g88);
            P float gv = mad(-hv, g98, 0.5f);
            P float gu = mad(hu, g88, 0.5f);
            Texture2D<float4> gt = ResourceDescriptorHeap[NonUniformResourceIndex(heap_index(gobo))];
            gc = gt.SampleLevel(samp_d, float2(gu, gv), 0.0f).xyz;
        }
        if (proj != 0u) {
            P float p88 = lmul(p99, Cy);
            P float p89 = lmul(Ay, p99);
            P float p98 = 1.0f + m97;
            p88 = mad(-p100, Cx, -p88);
            p89 = mad(-p100, Ax, -p89);
            P float p97 = sat(mad(h_lo(w50u), m97, 0.0f));
            p98 = rcp_c(p98);
            p88 = mad(-p105, Cz, p88);
            p89 = mad(-p105, Az, p89);
            P float pl = lmul(p97, lod);
            p88 = mad(p88, h_lo(w74), 0.0f);
            p89 = mad(p89, h_hi(w74), 0.0f);
            P float pu = mad(p88, p98, g78x);
            P float pv = mad(-p89, p98, g78y);
            Texture2D<float4> pt = ResourceDescriptorHeap[NonUniformResourceIndex(heap_index(proj))];
            pc = pt.SampleLevel(samp_c, float2(pu, pv), pl).xyz;
        }
    } else if (type == 2u) {
        // A line.
        P float hl = lmul(0.5f, hs_hi);
        P float Dy = mad(hs_hi, By, 0.0f);
        P float Dz = mad(hs_hi, Bz, 0.0f);
        P float Sy = mad(By, -hl, lpy);
        P float Sx = mad(Bx, -hl, lpx);
        P float Sz = mad(Bz, -hl, lpz);
        P float Dx = mad(hs_hi, Bx, 0.0f);
        P float qy = rp.y - Sy;
        P float qx = rp.x - Sx;
        P float qz = rp.z - Sz;
        qy = lmul(qy, Dy);
        qy = mad(qx, Dx, qy);
        P float dd = lmul(Dy, Dy);
        qy = mad(qz, Dz, qy);
        dd = mad(Dx, Dx, dd);
        dd = mad(Dz, Dz, dd);
        dd = rcp_c(dd);
        P float s = sat(lmul(qy, dd));
        Sy = mad(s, Dy, Sy);
        Sx = mad(s, Dx, Sx);
        Sz = mad(s, Dz, Sz);
        P float ty = Sy - rp.y;
        P float tx = Sx - rp.x;
        P float tz = Sz - rp.z;
        P float uy = lpy - Sy;
        P float ux = lpx - Sx;
        P float c2 = lmul(ty, ty);
        P float uz = lpz - Sz;
        c2 = mad(tx, tx, c2);
        c2 = mad(tz, tz, c2);
        d2c = c2;
        P float f100 = mad(c2, h_hi(w7c), 0.0f);
        P float r99 = rcp_c(c2);
        P float f101 = sat(mad(h3c, c2, w38));
        f100 = sat(mad(-f100, f100, 1.0f));
        P float rq = rsqrt(c2);
        f100 = lmul(f100, f100);
        P float a90 = lmul(hh, r99);
        P float s98 = lmul(f100, str);
        a90 = lmul(w58, a90);
        Ln.y = lmul(ty, rq);
        Ln.x = lmul(tx, rq);
        Ln.z = lmul(tz, rq);
        s98 = lmul(s98, f101);
        att = lmul(a90, s98);
        if (!(0.0f < att)) return;
        P float k = lmul(asfloat(0x3b808081u), ubyte(w30, 3u));
        ty = mad(k, uy, ty);
        tx = mad(k, ux, tx);
        tz = mad(k, uz, tz);
        P float gz = lmul(By, ty);
        P float gx = lmul(Cy, ty);
        P float gy = lmul(Ay, ty);
        gz = mad(Bx, tx, gz);
        gx = mad(Cx, tx, gx);
        gy = mad(Ax, tx, gy);
        gz = mad(Bz, tz, gz);
        gx = mad(Cz, tz, gx);
        gy = mad(-Az, tz, -gy);
        if (gobo != 0u) {
            TextureCube<float4> gt = ResourceDescriptorHeap[NonUniformResourceIndex(heap_index(gobo))];
            gc = gt.SampleLevel(samp_b, float3(gx, gy, gz), 0.0f).xyz;
        }
        if (proj != 0u) {
            TextureCube<float4> pt = ResourceDescriptorHeap[NonUniformResourceIndex(heap_index(proj))];
            pc = pt.SampleLevel(samp_e, float3(gx, gy, gz), mad(40.0f, h_lo(r2c), 0.0f)).xyz;
        }
    } else if (type == 0u) {
        // A point.
        P float f91 = range;
        P float f92 = sat(mad(d2, h3c, w38));
        P float bl = lmul(By, Ly);
        bl = mad(Bx, Lx, bl);
        f91 = lmul(f91, f91);
        bl = mad(Bz, Lz, bl);
        f91 = lmul(f91, str);
        f91 = lmul(f91, f92);
        P float r92 = rcp_c(d2);
        P float a90 = lmul(r92, hh);
        P float ay = lmul(Ay, Ly);
        a90 = lmul(w58, a90);
        ay = mad(Ax, Lx, ay);
        att = lmul(a90, f91);
        if (!(0.0f < att)) return;
        P float cl = lmul(Cy, Ly);
        ay = mad(-Az, Lz, -ay);
        cl = mad(Cx, Lx, cl);
        cl = mad(Cz, Lz, cl);
        if (gobo != 0u) {
            TextureCube<float4> gt = ResourceDescriptorHeap[NonUniformResourceIndex(heap_index(gobo))];
            gc = gt.SampleLevel(samp_b, float3(cl, ay, bl), 0.0f).xyz;
        }
        if (proj != 0u) {
            TextureCube<float4> pt = ResourceDescriptorHeap[NonUniformResourceIndex(heap_index(proj))];
            pc = pt.SampleLevel(samp_e, float3(cl, ay, bl), mad(40.0f, h_lo(r2c), 0.0f)).xyz;
        }
        Ln = float3(Lx, Ly, Lz);
    } else {
        // A rectangle, for samples in front of it (dB < -0).
        if (!(dB < -0.0f)) return;
        {
            P float a90 = lmul(Ay, dy);
            P float c100 = lmul(dy, Cy);
            P float e103 = mad(Cy, hs_hi, 0.0f);
            P float p106 = mad(hs_lo, -Ax, dx);
            P float p107 = mad(hs_lo, -Ay, dy);
            P float n99 = mad(-dx, Ax, -a90);
            c100 = mad(-dx, Cx, -c100);
            P float p108 = mad(hs_lo, -Az, dz);
            P float p109 = mad(Ax, hs_lo, dx);
            P float p110 = mad(Ay, hs_lo, dy);
            n99 = mad(-dz, Az, n99);
            c100 = mad(-dz, Cz, c100);
            P float p111 = mad(Az, hs_lo, dz);
            P float e90 = mad(Cx, hs_hi, 0.0f);
            P float e105 = mad(Cz, hs_hi, 0.0f);
            bool sa_ = 0.0f <= n99;
            P float q112 = mad(-c100, Cy, -dy);
            P float q114 = mad(-c100, Cx, -dx);
            P float q115 = mad(-c100, Cz, -dz);
            bool sc_ = 0.0f <= c100;
            P float sl = sa_ ? hs_lo : -hs_lo;
            p107 = mad(-Cy, hs_hi, p107);
            p110 = mad(Cy, hs_hi, p110);
            p106 = mad(-Cx, hs_hi, p106);
            p108 = mad(-Cz, hs_hi, p108);
            q112 = mad(-sl, Ay, q112);
            q114 = mad(-sl, Ax, q114);
            q115 = mad(-sl, Az, q115);
            e103 = mad(Ay, hs_lo, -e103);
            p109 = mad(Cx, hs_hi, p109);
            P float l116 = lmul(q112, q112);
            p111 = mad(Cz, hs_hi, p111);
            P float q118 = mad(-n99, Ay, -dy);
            P float sh_ = sc_ ? hs_hi : -hs_hi;
            P float q122 = mad(-n99, Ax, -dx);
            l116 = mad(q114, q114, l116);
            e90 = mad(Ax, hs_lo, -e90);
            e105 = mad(Az, hs_lo, -e105);
            P float p117 = e103 + dy;
            q118 = mad(-sh_, Cy, q118);
            l116 = mad(q115, q115, l116);
            P float l121 = lmul(p107, p107);
            P float l123 = lmul(p110, p110);
            P float q124 = mad(-n99, Az, -dz);
            P float p113 = e90 + dx;
            l116 = rsqrt(l116);
            P float l126 = lmul(p117, p117);
            q122 = mad(-sh_, Cx, q122);
            P float l125 = lmul(q118, q118);
            l121 = mad(p106, p106, l121);
            l123 = mad(p109, p109, l123);
            P float p120 = e105 + dz;
            l126 = mad(p113, p113, l126);
            q124 = mad(-sh_, Cz, q124);
            l125 = mad(q122, q122, l125);
            q112 = lmul(l116, q112);
            q114 = lmul(l116, q114);
            P float p93 = dy - e103;
            l121 = mad(p108, p108, l121);
            l125 = mad(q124, q124, l125);
            q112 = lmul(Ay, q112);
            q115 = lmul(l116, q115);
            l126 = mad(p120, p120, l126);
            l123 = mad(p111, p111, l123);
            P float p90 = dx - e90;
            q112 = mad(Ax, q114, q112);
            P float r114 = rsqrt(l121);
            P float l119 = lmul(p93, p93);
            P float p91 = dz - e105;
            q112 = mad(Az, q115, q112);
            P float r115 = rsqrt(l123);
            l119 = mad(p90, p90, l119);
            P float f101 = range;
            P float t102 = 3.0f;
            P float c103 = sa_ ? -q112 : q112;
            P float r116 = rsqrt(l125);
            P float n105 = lmul(r114, p106);
            P float n108 = lmul(r114, p108);
            l119 = mad(p91, p91, l119);
            P float n107 = lmul(r114, p107);
            P float r92 = rsqrt(l126);
            P float n111 = lmul(r115, p111);
            P float n109 = lmul(r115, p109);
            P float n110 = lmul(r115, p110);
            P float m112 = lmul(r116, q118);
            P float r115b = rsqrt(l119);
            P float m106 = lmul(r116, q122);
            P float m116 = lmul(r116, q124);
            P float n118 = lmul(r92, p120);
            P float n117 = lmul(r92, p117);
            P float n92 = lmul(r92, p113);
            m112 = lmul(m112, Cy);
            P float x113 = lmul(n118, n105);
            P float x114 = lmul(n117, n108);
            P float x119 = lmul(n111, n92);
            P float x120 = lmul(n92, n107);
            P float x122 = lmul(n110, n118);
            x113 = mad(n92, n108, -x113);
            x114 = mad(n118, n107, -x114);
            P float x118 = mad(n109, n118, -x119);
            x120 = mad(n117, n105, -x120);
            P float x119b = mad(n111, n117, -x122);
            P float l121b = lmul(x113, x113);
            P float x117 = lmul(n109, n117);
            P float l122 = lmul(x118, x118);
            P float n91 = lmul(r115b, p91);
            m112 = mad(Cx, m106, m112);
            l121b = mad(x114, x114, l121b);
            P float x92 = mad(n110, n92, -x117);
            l122 = mad(x119b, x119b, l122);
            P float n90 = lmul(r115b, p90);
            P float n93 = lmul(r115b, p93);
            P float x115 = lmul(n91, n109);
            m112 = mad(Cz, m116, m112);
            l121b = mad(x120, x120, l121b);
            l122 = mad(x92, x92, l122);
            P float x116 = lmul(n93, n111);
            P float x111 = mad(n90, n111, -x115);
            P float x117b = lmul(n90, n108);
            P float r106 = rsqrt(l121b);
            c103 = sat(mad(c103, h_lo(r1c), h_hi(r1c)));
            x116 = mad(n91, n110, -x116);
            P float l121c = lmul(x111, x111);
            P float x110 = lmul(n90, n110);
            P float r115c = rsqrt(l122);
            P float x122b = lmul(n91, n107);
            P float x91 = mad(n91, n105, -x117b);
            l121c = mad(x116, x116, l121c);
            P float x109 = mad(n93, n109, -x110);
            x113 = lmul(r106, x113);
            P float x108 = mad(n93, n108, -x122b);
            P float x93 = lmul(n93, n105);
            P float l105 = lmul(x91, x91);
            l121c = mad(x109, x109, l121c);
            P float y110 = lmul(r115c, x118);
            x114 = lmul(r106, x114);
            P float x90 = mad(n90, n107, -x93);
            l105 = mad(x108, x108, l105);
            P float r107 = rsqrt(l121c);
            P float y117 = lmul(r115c, x119b);
            P float d93 = lmul(x113, y110);
            P float y106 = lmul(r106, x120);
            l105 = mad(x90, x90, l105);
            P float y92 = lmul(r115c, x92);
            P float t102m = -2.0f * c103;                         // v_mac_f32: unfused
            t102 = t102m + t102;
            d93 = mad(x114, y117, d93);
            P float u101 = f101 * c103;                           // v_mul_f32
            P float r105 = rsqrt(l105);
            P float y111 = lmul(r107, x111);
            P float y116 = lmul(r107, x116);
            d93 = mad(y106, y92, d93);
            P float y107 = lmul(r107, x109);
            P float rr104 = sat(mad(d2, h3c, w38));
            y110 = lmul(y110, y111);
            m112 = sc_ ? -m112 : m112;
            P float pa = mad(asfloat(0xbb8edf71u), abs(d93), asfloat(0x3c9f7a3du));
            P float sa = 1.0f - abs(d93);
            P float y91 = lmul(r105, x91);
            y110 = mad(y117, y116, y110);
            P float y108 = lmul(r105, x108);
            pa = mad(pa, abs(d93), asfloat(0xbd38da84u));
            P float y90 = lmul(r105, x90);
            y111 = lmul(y111, y91);
            y110 = mad(y92, y107, y110);
            y91 = lmul(y91, x113);
            pa = mad(pa, abs(d93), asfloat(0x3db42b3cu));
            P float q92 = sqrt(sa);
            y111 = mad(y116, y108, y111);
            P float pb = mad(asfloat(0xbb8edf71u), abs(y110), asfloat(0x3c9f7a3du));
            y91 = mad(y108, x114, y91);
            pa = mad(pa, abs(d93), asfloat(0xbe5bae85u));
            P float s98 = lmul(rr104, str);
            y111 = mad(y107, y90, y111);
            pb = mad(pb, abs(y110), asfloat(0xbd38da84u));
            y91 = mad(y90, y106, y91);
            pa = mad(pa, abs(d93), asfloat(0x3fc90fdbu));
            bool n93_ = -0.0f > d93;
            P float pc_ = mad(asfloat(0xbb8edf71u), abs(y111), asfloat(0x3c9f7a3du));
            pb = mad(pb, abs(y110), asfloat(0x3db42b3cu));
            P float pd = mad(asfloat(0xbb8edf71u), abs(y91), asfloat(0x3c9f7a3du));
            P float aa = lmul(pa, q92);
            P float ab = mad(-pa, q92, asfloat(0x40490fdbu));
            pc_ = mad(pc_, abs(y111), asfloat(0xbd38da84u));
            P float sb = 1.0f - abs(y110);
            pb = mad(pb, abs(y110), asfloat(0xbe5bae85u));
            P float sc = 1.0f - abs(y111);
            pd = mad(pd, abs(y91), asfloat(0xbd38da84u));
            pc_ = mad(pc_, abs(y111), asfloat(0x3db42b3cu));
            sb = sqrt(sb);
            pb = mad(pb, abs(y110), asfloat(0x3fc90fdbu));
            P float sd = 1.0f - abs(y91);
            pd = mad(pd, abs(y91), asfloat(0x3db42b3cu));
            pc_ = mad(pc_, abs(y111), asfloat(0xbe5bae85u));
            sc = sqrt(sc);
            P float ang0 = n93_ ? aa : ab;
            bool n110_ = -0.0f > y110;
            pd = mad(pd, abs(y91), asfloat(0xbe5bae85u));
            P float pc2 = mad(pc_, abs(y111), asfloat(0x3fc90fdbu));
            P float ba = lmul(pb, sb);
            P float bb = mad(-pb, sb, asfloat(0x40490fdbu));
            sd = sqrt(sd);
            m112 = sat(mad(m112, h_lo(r28), h_hi(r28)));
            pd = mad(pd, abs(y91), asfloat(0x3fc90fdbu));
            P float ca = lmul(pc2, sc);
            P float ang1 = n110_ ? ba : bb;
            ang0 = asfloat(0xc0c90fdbu) + ang0;
            P float cb = mad(-pc2, sc, asfloat(0x40490fdbu));
            bool n111_ = -0.0f > y111;
            P float t115 = mad(m112, -2.0f, 3.0f);
            u101 = u101 * m112;                                   // v_mul_f32
            P float sum = ang0 + ang1;
            P float t92 = lmul(s98, t102);
            P float ang2 = n111_ ? ca : cb;
            P float da = lmul(pd, sd);
            P float db = mad(-pd, sd, asfloat(0x40490fdbu));
            bool n91_ = -0.0f > y91;
            P float u98 = u101 * u101;                            // v_mul_f32
            sum = sum + ang2;
            t92 = lmul(t92, t115);
            P float ang3 = n91_ ? da : db;
            sum = sum + ang3;
            P float t91 = lmul(t92, u98);
            sum = fmax_c(0.0f, sum);
            t91 = lmul(w58, t91);
            att = lmul(t91, sum);                                 // the rectangle's solid angle, scaled
            if (!(0.0f < att)) return;
            if (gobo != 0u) {
                P float g91 = 1.0f - dB;
                P float g92 = mad(c100, h_hi(w50u), 0.0f);
                P float g93 = mad(n99, h_lo(w50u), 0.0f);
                g91 = rcp_c(g91) * 0.5f;                          // v_rcp_f32 div:2
                g92 = mad(g92, h_lo(w70), 0.0f);
                g93 = mad(g93, h_hi(w70), 0.0f);
                g92 = mad(g92, g91, 0.5f);
                g91 = mad(-g93, g91, 0.5f);
                Texture2D<float4> gt = ResourceDescriptorHeap[NonUniformResourceIndex(heap_index(gobo))];
                gc = gt.SampleLevel(samp_b, float2(g92, g91), 0.0f).xyz;
            }
            if (proj != 0u) {
                P float g91 = 1.0f - dB;
                P float g93 = lmul(-0.5f, dB);
                P float g92 = mad(h_hi(w50u), 1.0f, h_lo(w50u));
                P float g97 = mad(c100, h_lo(w74), 0.0f);
                g91 = rcp_c(g91);
                P float g98 = mad(n99, h_hi(w74), 0.0f);
                g92 = sat(lmul(g93, g92));
                P float pu = mad(g97, g91, g78x);
                P float pv = mad(-g98, g91, g78y);
                P float pl = lmul(g92, lod);
                Texture2D<float4> pt = ResourceDescriptorHeap[NonUniformResourceIndex(heap_index(proj))];
                pc = pt.SampleLevel(samp_c, float2(pu, pv), pl).xyz;
            }
        }
        Ln = float3(Lx, Ly, Lz);
    }
    // 0x4670-0x4968: colour, the gobo's and the projection's weights, the transmittance to the light.
    Raw a240 = rA_240;
    uint w64 = raw_u(a200, base + 0x64u);
    P float pxm = -1.0f + pc.x;
    P float pym = -1.0f + pc.y;
    P float pzm = -1.0f + pc.z;
    P float kp = lmul(asfloat(0x3b808081u), float((w54u >> 9u) & 0xffu));
    P float3 pw = float3(mad(kp, pxm, 1.0f), mad(kp, pym, 1.0f), mad(kp, pzm, 1.0f));
    uint ci = (r10 & 0x1ffu) << 4u;                  // 0x46d4, 0x46d8
    float4 c4 = raw_f4(a240, ci);
    P float3 col = float3(lmul(c4.x, c4.w), lmul(c4.y, c4.w), lmul(c4.z, c4.w));   // 0x46e8-0x46f8
    if (gobo != 0u) {
        uint tint = w40 & 0xffffffu;                              // 0x4710
        if (tint != 0u) {
            P float o = 1.0f - gc.y;                              // 0x4720
            P float tz = sat(mad(asfloat(0x3b808081u), float((tint >> 16u) & 0xffu), o));
            P float tx = sat(mad(asfloat(0x3b808081u), float(tint & 0xffu), o));
            P float ty = sat(mad(asfloat(0x3b808081u), float((tint >> 8u) & 0xffu), o));
            gc = float3(lmul(tx, gc.x), lmul(ty, gc.x), lmul(tz, gc.x));      // 0x475c-0x4764
        }
        P float gt = sat(mad(h_lo(w34), d2c, asfloat(w64)));      // 0x4770
        P float ogx = 1.0f - gc.x;
        P float ogy = 1.0f - gc.y;
        P float ogz = 1.0f - gc.z;
        gc = float3(mad(gt, ogx, gc.x), mad(gt, ogy, gc.y), mad(gt, ogz, gc.z));
        col = float3(lmul(gc.x, col.x), lmul(gc.y, col.y), lmul(gc.z, col.z));
    }
    bool b18 = ((r18 >> 18u) & 1u) == 1u;       // 0x47bc-0x47c8
    bool wet = 0.0f < dep;                                        // 0x2f9c
    P float pl = dl;
    if (wet) {
        P float q = max(asfloat(0x38d1b717u), Lz);             // 0x47d0
        q = rcp_c(q);
        q = lmul(q, dep);
        q = max(asfloat(0x3dcccccdu), q);
        pl = fmin_c(q, pl);                                       // 0x47e8
    }
    P float trx = 1.0f, try_ = 1.0f, trz = 1.0f;
    if (wet || b18) {
        P float a = lmul(ek.x, pl);
        P float b = lmul(ek.y, pl);
        P float c = lmul(ek.z, pl);
        trx = exp2(a);
        try_ = exp2(b);
        trz = exp2(c);
    }
    if (wet != b18) {
        P float sg = b18 ? -1.0f : 1.0f;                          // 0x4830
        P float c = lmul(sg, Lz);
        c = fmax_c(0.0f, c);
        if (b18) {
            P float c2 = lmul(c, c);
            c = lmul(c2, c);
        } else {
            c = 1.0f - c;
            P float c2 = lmul(c, c);
            c2 = lmul(c2, c2);
            c = lmul(c2, c);
            c = mad(c, asfloat(0xbf7ae148u), asfloat(0x3f7ae148u));          // 0x4870
        }
        trx = lmul(c, trx);
        try_ = lmul(c, try_);
        trz = lmul(c, trz);
    }
    P float cv = lmul(-K.view.y, Ln.y);                           // 0x4894
    P float tcx = lmul(trx, col.x);
    P float tcy = lmul(try_, col.y);
    P float tcz = lmul(trz, col.z);
    cv = mad(-K.view.x, Ln.x, cv);
    P float kg = float((w34 >> 25u) & 0xffu);                     // 0x48a8, 0x48b4
    P float tpx = lmul(tcx, pw.x);
    P float tpy = lmul(tcy, pw.y);
    P float tpz = lmul(tcz, pw.z);
    P float cs = mad(-Ln.z, -K.view.z, -cv);                      // 0x48c4
    P float k100 = lmul(asfloat(0x3c010204u), kg);
    P float fx = proj != 0u ? tpx : tcx;                          // 0x48d4-0x48e4
    P float fy = proj != 0u ? tpy : tcy;
    P float fz = proj != 0u ? tpz : tcz;
    {
        P float g = mad(phk, -k100, phk);
        P float m2 = lmul(-2.0f, cs);
        P float hy = lmul(fy, att);
        P float hz = lmul(fz, att);
        P float q = mad(g, g, 1.0f);
        q = mad(m2, g, q);
        P float og = mad(-g, g, 1.0f);
        q = log2(q);
        P float hx = lmul(fx, att);
        q = lmul(1.5f, q);
        q = exp2(q);
        q = rcp_c(q);
        og = lmul(og, q);
        og = lmul(asfloat(0x3da2f983u), og);
        P float3 sumP;
#ifdef MARCH_FIRST_LIGHT
        P float ia = lmul(asfloat(0x3da2f983u), att);             // 0x4944
        P float3 sumI;
        sumI.x = mad(ia, fx, accI.x);                             // 0x4954
        sumI.y = mad(ia, fy, accI.y);
        sumI.z = mad(ia, fz, accI.z);
        bool sound = finite(sumI);
#else
        const bool sound = true;
#endif
        sumP.x = mad(hx, og, accP.x);                             // 0x4960
        sumP.y = mad(hy, og, accP.y);
        sumP.z = mad(hz, og, accP.z);
        if (sound && finite(sumP)) {                             // a light that comes out as no number gives nothing
            accP = sumP;
#ifdef MARCH_FIRST_LIGHT
            accI = sumI;
#endif
        }
    }
}

// The froxel volumes' slice of a distance (0x714-0x73c, 0x4df0-0x4e34, 0x5224-0x526c, 0x56c0-0x5708).
int slice_of(float t)
{
    Raw a180 = rA_180;
    float d240 = raw_f(a180, 0x240u), d250 = raw_f(a180, 0x250u), d254 = raw_f(a180, 0x254u);
    P float r = rcp_c(d240);
    P float k = lmul(asfloat(0x42880000u), d250);
    P float x = sat(lmul(t, r));
    x = mad(x, d254, 1.0f);
    x = log2(x);
    x = lmul(k, x);
    return int(x);
}

// One lane's stores of the averages into slices lo to top of the two volumes, top 67 at most, at the cells fx and fy (the
// first and the end on each axis).
void store_slices(int lo, int top, float3 sumS, float3 sumT, float count, uint2 fx, uint2 fy)
{
    if (lo > top) return;
    P float r = rcp_c(count);
    P float3 aS = float3(lmul(sumS.x, r), lmul(sumS.y, r), lmul(sumS.z, r));
    P float3 aT = float3(lmul(sumT.x, r), lmul(sumT.y, r), lmul(sumT.z, r));
    RWTexture3D<float4> vs = ResourceDescriptorHeap[VOLUME_S];
    RWTexture3D<float4> vt = ResourceDescriptorHeap[VOLUME_T];
    int z = lo;
    for (;;) {
        for (uint y = fy.x; y < fy.y; y++) {
            for (uint x = fx.x; x < fx.y; x++) {
                vs[uint3(x, y, uint(z))] = float4(aS, 0.0f);
                vt[uint3(x, y, uint(z))] = float4(aT, 0.0f);
            }
        }
        if (z >= top) break;
        z++;
    }
}

// Every light of a cluster within the group's least first and greatest last one, lowest first (0x2f38-0x4984). `c13`:
// the cluster's first word, a mask of the words of light bits after it.
void walk_lights(uint c13, uint mn, uint mx, float3 cam)
{
    Buffer<float4> t2c0 = ResourceDescriptorHeap[sA_2c0];
    uint minw = mn >> 5u, maxw = mx >> 5u;                        // 0x2f38, 0x2f40
    uint w0 = asuint(t2c0.Load(int(min(c13, MAX_ELEMENT))).x);    // 0x2f68
    if (minw > maxw || w0 == 0u) return;                          // 0x2f4c-0x2f7c
    rp = rp + cam;                                                // 0x2ff4-0x2ffc: the camera added back
    uint s74 = (1u - mn) + mx;                                    // 0x2fcc, 0x2fd0
    for (uint w = minw;; w++) {                                   // the words, 0x3008-0x4984
        uint my = 0u;
        if ((w0 & (1u << (w & 31u))) != 0u) my = asuint(t2c0.Load(int(min(w + c13 + 1u, MAX_ELEMENT))).x);   // 0x3040
        uint s79 = w << 5u;
        int lo5 = clamp(int(mn - s79), 0, 31);                    // 0x30b0 v_med3_i32
        int n = min(int(s74), 32 - lo5);
        uint mask = n != 32 ? (((1u << (uint(n) & 31u)) - 1u) << (uint(lo5) & 31u)) : 0xffffffffu;   // 0x30c0-0x30cc
        uint bits = mask & my;
        while (bits != 0u) {                                      // the bits, 0x30f0-0x497c
            uint b = firstbitlow(bits);
            light_one(b + s79);
            bits ^= 1u << b;
        }
        if (w == maxw) break;                                     // 0x4980
    }
}

// The lane's place in the march, from one pass to the next.
static bool alive;            // it marches this pass
static bool exited;           // it left the march before its last pass
static P float e0, e1;          // the pass's segment: 2^(5 i / 3) - 1 at its start and its end
static P float a0, a1;          // the same as distances
static P float seg;             // the segment's length to the sample's end
static bool inr;              // the sample is within the clusters' range
static uint first_light, last_light;   // the lights that range over it
// The group's, from the meeting before the pass.
static uint votes;            // 1: a lane marches; 2: the writing lane marches; 4: the writing lane left the march
static uint2 lights;          // the least first and the greatest last light

// Takes a lane that marches into pass i, whose segment ends at 2^(MARCH_POWER (i + 1)) - 1 (0x1f68-0x2048): its sample, and whether it leaves instead. T: what is let
// through so far.
void enter_pass(uint i, float3 T)
{
    inr = false;
    first_light = 0xffffffffu; last_light = 0u;
    if (!alive) return;
    e0 = e1; a0 = a1;                                             // a pass starts where the one before ends
    P float x1 = lmul(MARCH_POWER, float(int(i + 1u)));
    x1 = exp2(x1);
    e1 = -1.0f + x1;                                              // 0x1fc8
    a1 = lmul(asfloat(0x3e7851ebu), e1);                          // 0x1fd4
    P float s = fmin_c(K.dlim, a1);                               // 0x1fdc
    s = i == MARCH_PASSES - 1u ? K.dlim : s;                                     // 0x1fe4
    seg = mad(asfloat(0xbe7851ebu), e0, s);                       // 0x1ff0
    tt = mad(seg, K.dither, a0);                                  // 0x1ff8
    exited = tt > K.dlim || (T.x == 0.0f && T.y == 0.0f && T.z == 0.0f);   // 0x2000, 0x201c-0x2038
    alive = !exited;
    if (!alive) return;
    P float wd = tt + K.d37;                                      // 0x2a1c
    inr = wd <= K.maxd;                                           // 0x2cb8
    if (inr) {
        Buffer<float4> tc0 = ResourceDescriptorHeap[sA_c0];
        P float f = rcp_c(K.maxd);
        f = sat(lmul(wd, f));
        f = lmul(asfloat(0x44800000u), f);
        float2 lh = tc0.Load(int(min(uint(f), 0x3ffu))).xy;       // 0x2e78
        first_light = asuint(lh.x);
        last_light = asuint(lh.y);
    }
}

// The meeting before the march: the least near key and the greatest far key of the copy's lanes (0x1b8-0x1d4,
// 0x3c0-0x4b4), the count of those that march (0x564-0x67c), and of the first pass the lights (0x2e80-0x2f2c). A key:
// the distance as a half in the upper 16 bits, then y, x and, lowest, whether its lane marches.
struct Start { uint near_key, far_key, marching; };
Start meet_start(bool inc, bool go, uint near_key, uint far_key)
{
    alive = go;
    exited = false;
    e1 = 0.0f; a1 = 0.0f;                                         // 2^0 - 1
    enter_pass(0u, 1.0f);
    uint v[5] = { WaveActiveMin(inc ? near_key : 0xffffffffu), WaveActiveMax(inc ? far_key : 0u), WaveActiveCountBits(go),
        WaveActiveMin(first_light), WaveActiveMax(last_light) };
    if (WaveIsFirstLane()) { [unroll] for (uint k = 0u; k < 5u; k++) g_meet[meet_set][wave_id][k] = v[k]; }
    GroupMemoryBarrierWithGroupSync();
    Start r;
    r.near_key = 0xffffffffu; r.far_key = 0u; r.marching = 0u;
    lights = uint2(0xffffffffu, 0u);
    for (uint m = 0u; m < wave_n; m++) {
        r.near_key = min(r.near_key, meet_get(m, 0u));
        r.far_key = max(r.far_key, meet_get(m, 1u));
        r.marching += meet_get(m, 2u);
        lights = uint2(min(lights.x, meet_get(m, 3u)), max(lights.y, meet_get(m, 4u)));
    }
    meet_set ^= 1u;
    return r;
}

// The end of pass i (0x4af8-0x4ed4): `Sn` and `Tn` are the lane's S and T after it. The sums over the samples that took
// the step, for the writing lane's slices where it is one of them, and, in the same meeting, what the next pass needs.
void meet_pass(uint i, bool chosen, float3 Sn, float3 Tn, inout float3 S, inout float3 T)
{
    bool wanted = (votes & 2u) != 0u, stores = alive && chosen;
    P float from = a0, to = a1;                                   // the pass's segment
    P float3 ws = 0.0f, wt = 0.0f;
    uint wn = 0u;
    if (wanted) {
        ws = float3(WaveActiveSum(alive ? Sn.x : 0.0f), WaveActiveSum(alive ? Sn.y : 0.0f), WaveActiveSum(alive ? Sn.z : 0.0f));
        wt = float3(WaveActiveSum(alive ? Tn.x : 0.0f), WaveActiveSum(alive ? Tn.y : 0.0f), WaveActiveSum(alive ? Tn.z : 0.0f));
        wn = WaveActiveCountBits(alive);
    }
    if (alive) { S = Sn; T = Tn; }
    if (i < MARCH_PASSES - 1u) enter_pass(i + 1u, T);
    uint v[3] = { WaveActiveBitOr((alive ? 1u : 0u) | (chosen && alive ? 2u : 0u) | (chosen && exited ? 4u : 0u)),
        WaveActiveMin(first_light), WaveActiveMax(last_light) };
    if (WaveIsFirstLane()) {
        if (wanted) meet_put(0u, ws, wt, wn);
        [unroll] for (uint k = 0u; k < 3u; k++) g_meet[meet_set][wave_id][7u + k] = v[k];
    }
    GroupMemoryBarrierWithGroupSync();
    votes = 0u; lights = uint2(0xffffffffu, 0u);
    for (uint m = 0u; m < wave_n; m++) {
        votes |= meet_get(m, 7u);
        lights = uint2(min(lights.x, meet_get(m, 8u)), max(lights.y, meet_get(m, 9u)));
    }
    if (stores) {
        Sums a = meet_sums(0u);
        store_slices(slice_of(from), min(slice_of(to) + 1, 67), a.s, a.t, a.n, K.fx, K.fy);
    }
    meet_set ^= 1u;
}

// After the march, where the copy has a writing lane (0x4f0c-0x57ac): the sums over the lanes that left it (`S` theirs),
// for the slices of the writing lane's last pass where it left too, and those over all that marched, with what lies
// past the march in `past`, for the slices from its far distance to `far`.
void meet_end(bool go, bool chosen, float3 S, float3 past, float3 T, float far)
{
    bool left = (votes & 4u) != 0u;
    P float3 ls = 0.0f, lt = 0.0f;
    uint ln = 0u;
    if (left) {
        ls = float3(WaveActiveSum(exited ? S.x : 0.0f), WaveActiveSum(exited ? S.y : 0.0f), WaveActiveSum(exited ? S.z : 0.0f));
        lt = float3(WaveActiveSum(exited ? T.x : 0.0f), WaveActiveSum(exited ? T.y : 0.0f), WaveActiveSum(exited ? T.z : 0.0f));
        ln = WaveActiveCountBits(exited);
    }
    P float3 gs = float3(WaveActiveSum(go ? past.x : 0.0f), WaveActiveSum(go ? past.y : 0.0f), WaveActiveSum(go ? past.z : 0.0f));
    P float3 gt = float3(WaveActiveSum(go ? T.x : 0.0f), WaveActiveSum(go ? T.y : 0.0f), WaveActiveSum(go ? T.z : 0.0f));
    uint gn = WaveActiveCountBits(go);
    if (WaveIsFirstLane()) {
        if (left) meet_put(0u, ls, lt, ln);
        meet_put(7u, gs, gt, gn);
    }
    GroupMemoryBarrierWithGroupSync();
    if (chosen) {
        if (exited) {
            Sums a = meet_sums(0u);
            store_slices(slice_of(a0), min(slice_of(a1) + 1, 67), a.s, a.t, a.n, K.fx, K.fy);
        }
        Sums b = meet_sums(7u);
        store_slices(slice_of(K.dist), min(slice_of(far) + 1, 67), b.s, b.t, b.n, K.fx, K.fy);
    }
    meet_set ^= 1u;
}

#endif
