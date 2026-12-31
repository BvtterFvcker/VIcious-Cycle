// The user data of a graphics program (b0, space0). An NVIDIA driver can hand a program an older draw's data in
// a row whose index is a constant of the code: every row is read at its index plus a dword the host sets to 0.
// USER_ZERO, defined before this file: that dword's place, the first after the title's own (`Other(266)` in the
// interface the log prints; README.md, "User data").
cbuffer UserData : register(b0, space0)
{
    uint4 ud[USER_ZERO / 4 + 1];
};

uint4 user_row(uint i)
{
    return ud[i + ud[USER_ZERO / 4][USER_ZERO % 4]];
}
