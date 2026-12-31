// v_cvt_f16_f32, the bits: to the nearest half, a tie to the even one, whatever the card's own conversion does.
uint half_bits(float f)
{
    const uint x = asuint(f), a = x & 0x7fffffffu;
    const uint b = a - 0x38000000u;
    uint h = a < 0x38800000u ? uint(round(asfloat(a + 0x0c000000u)))                       // below the least normal half
        : min((b + 0xfffu + ((b >> 13u) & 1u)) >> 13u, 0x7c00u);
    h = a > 0x7f800000u ? 0x7e00u | ((a >> 13u) & 0x3ffu) : h;
    return h | ((x >> 16u) & 0x8000u);
}
