// The host's float maximum and minimum (DXIL's FMax and FMin, the operations
// the translator writes for the console's v_max_f32 and v_min_f32) given two
// zeros of unlike signs, in both orders. Read once at start by
// cpp/gpu/host/zeroprobe.cpp: the console takes -0 for less than +0, so the
// maximum of the two is +0 and the minimum -0. The inputs come as root
// constants so the compiler cannot work the answers out itself.
cbuffer Zeros : register(b0) {
    uint positive_bits;
    uint negative_bits;
    uint2 unused;
};
RWByteAddressBuffer Out : register(u0);

[RootSignature("RootConstants(num32BitConstants=4, b0), UAV(u0)")]
[numthreads(1, 1, 1)]
void main() {
    const float p = asfloat(positive_bits);
    const float n = asfloat(negative_bits);
    Out.Store4(0, uint4(asuint(max(p, n)), asuint(max(n, p)), asuint(min(p, n)), asuint(min(n, p))));
}
