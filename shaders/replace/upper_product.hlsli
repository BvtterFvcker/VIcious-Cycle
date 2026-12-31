// The upper 32 bits of a 32 x 32-bit product, exact for every input: the
// product in 16-bit halves, each partial sum within 32 bits. Not
// uint((uint64_t(a) * uint64_t(b)) >> 32): one driver's compiler takes the
// lower half of that form in `select(c, high + 1, high)`, the step a
// program's integer division ends with, where the factors are the same for
// the whole group. A product by a division's constant is written as the
// division itself in the programs.
#ifndef UPPER_PRODUCT_HLSLI
#define UPPER_PRODUCT_HLSLI

uint upper_product(uint x, uint y)
{
    const uint xl = x & 0xFFFFu, xh = x >> 16u;
    const uint yl = y & 0xFFFFu, yh = y >> 16u;
    const uint cross = xh * yl + ((xl * yl) >> 16u);
    const uint lower = xl * yh + (cross & 0xFFFFu);
    return xh * yh + (cross >> 16u) + (lower >> 16u);
}

// The first quotient of a program's written-out integer division, n / d as
// the PC divides. The sequence's correction steps after it then change
// nothing. d == 0 keeps what the sequence gives there.
uint quotient(uint n, uint d)
{
    return d == 0u ? n - uint(n != 0u) : n / d;
}

// The same division's remainder, n % d; d == 0 gives n, as the sequence does.
uint remainder_of(uint n, uint d)
{
    return d == 0u ? n : n % d;
}

#endif
