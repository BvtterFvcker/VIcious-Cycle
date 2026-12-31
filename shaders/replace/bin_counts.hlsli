// The end of the programs that sort hits by material: how many lanes of the wave hold each bin.
#ifndef BIN_COUNTS_HLSLI
#define BIN_COUNTS_HLSLI

// Adds to the counters in view `slot`, a dword a bin, the lanes that hold each bin; a lane with 65535 holds none. The
// first lane of each bin adds for all of them. Waves of 32.
void count_bins(uint slot, uint bin)
{
    const uint lanes = WaveMatch(bin).x;
    if ((bin != 65535u) & (firstbitlow(lanes) == WaveGetLaneIndex()))
    {
        const uint shift = view_shifts.Load(min(slot, 2097151u) << 2u);
        const uint at = bin * 4u;
        const uint sum = at + shift;
        RWByteAddressBuffer counters = ResourceDescriptorHeap[min(slot, 999999u)];
        uint was;
        counters.InterlockedAdd(min(sum < shift ? at : sum, 2147483584u) & ~3u, countbits(lanes), was);
    }
}

#endif
