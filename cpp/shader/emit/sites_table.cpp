// The entries of the ray-query site table (sites.h): data only, read by the
// code in sites.cpp, which says what an entry means and checks each against its
// program's code before anything of it is replaced. Each program's cache key
// takes what applies to it.
#include "shader/emit/sites.h"

namespace vicious::shader::emit::sites {

namespace {

using M = Meaning;
using F = Field;

// 2 walks (32-bit node tests), each with a candidate body; a structure picked from the view heap.
namespace p_002e93a6 {
constexpr size_t a0[] = {0x1d4c};
constexpr Named n0[] = {
    {20, M::CommittedTOrEntry}, {27, M::BaryJ}, {28, M::BaryI}, {29, M::Hit}, {31, M::Zero}, {32, M::Instance},
    {39, M::HitKind},
};
constexpr Load l0[] = {
    {0x72b8, F::Contribution}, {0x72e4, F::Base}, {0x7314, F::Geometry}, {0x7468, F::Base}, {0x74b4, F::Primitive},
};
constexpr Named n1[] = {{54, M::T}, {55, M::BaryI}, {56, M::BaryJ}, {38, M::Hit}};
constexpr Load l1[] = {
    {0x2888, F::Contribution}, {0x28c4, F::Base}, {0x28f4, F::Geometry}, {0x292c, F::InstanceId}, {0x2a0c, F::Base},
    {0x2a3c, F::Geometry}, {0x2aa8, F::Base}, {0x2af0, F::Primitive}, {0x37bc, F::Base}, {0x37ec, F::Geometry},
    {0x3858, F::Base}, {0x38a0, F::Primitive},
};
constexpr Named n2[] = {{0, M::Offset}, {28, M::Offset}, {29, M::Offset}, {94, M::Instance}};
constexpr size_t a1[] = {0x47e0};
constexpr Named n3[] = {
    {20, M::CommittedTOrEntry}, {27, M::BaryJ}, {28, M::BaryI}, {29, M::Hit}, {31, M::Zero}, {34, M::Instance},
    {39, M::HitKind},
};
constexpr Load l2[] = {
    {0x7668, F::Contribution}, {0x7694, F::Base}, {0x76c4, F::Geometry}, {0x7818, F::Base}, {0x7864, F::Primitive},
};
constexpr Load l3[] = {
    {0x5320, F::Contribution}, {0x535c, F::Base}, {0x538c, F::Geometry}, {0x53c4, F::InstanceId}, {0x54a4, F::Base},
    {0x54d4, F::Geometry}, {0x5540, F::Base}, {0x5588, F::Primitive}, {0x6254, F::Base}, {0x6284, F::Geometry},
    {0x62f0, F::Base}, {0x6338, F::Primitive},
};
constexpr Site sites[] = {
    Site{.entry = 0x1db0, .exit = 0x7230, .test = 0x1e08, .bottom = 0x2568, .ray = {20, 17, 18, 19, 21, 22, 23},
         .view = heap(0x1ce8), .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xd5, .tmin = Tmin::reg_at(25, 0x27d0), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2858, .j = 0x4550, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x4848, .exit = 0x75e0, .test = 0x48a0, .bottom = 0x5000, .ray = {20, 17, 18, 19, 21, 22, 23},
         .view = 0x4780, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xd5, .tmin = Tmin::reg_at(25, 0x5268), .outputs = n3, .loads = l2,
         .body = Body{.c = 0x52f0, .j = 0x6fe8, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l3, .scalars = n2}},
};
constexpr uint8_t unread[] = {51, 54};
}  // namespace p_002e93a6

// 1 walk (32-bit node tests).
namespace p_02737aba {
constexpr size_t a0[] = {0x374};
constexpr Named n0[] = {{28, M::Hit}, {25, M::CommittedTOrEntry}, {18, M::HitKind}, {33, M::Zero}};
constexpr Site sites[] = {
    Site{.entry = 0x3f8, .exit = 0xfc0, .test = 0x450, .bottom = 0xb08, .ray = {25, 24, 23, 22, 37, 36, 35},
         .view = 0x98, .roots = a0, .flags = CULL_NON_OPAQUE, .mask = 0xd5, .tmin = Tmin::reg_at(26, 0xda4),
         .outputs = n0},
};
}  // namespace p_02737aba

// 2 walks (64-bit node tests), each with a candidate body; a structure picked from the view heap.
namespace p_07c93bfb {
constexpr size_t a0[] = {0x1dc0};
constexpr Named n0[] = {
    {32, M::Hit}, {33, M::Instance}, {22, M::CommittedTOrEntry}, {37, M::HitKind}, {31, M::BaryI}, {30, M::BaryJ},
    {53, M::Zero},
};
constexpr Load l0[] = {
    {0x4410, F::Contribution}, {0x443c, F::Base}, {0x446c, F::Geometry}, {0x45d8, F::Base}, {0x4624, F::Primitive},
};
constexpr Named n1[] = {
    {50, M::T}, {59, M::BaryI}, {60, M::BaryJ}, {61, M::HitKind}, {34, M::Hit}, {36, M::Instance},
};
constexpr Load l1[] = {
    {0x2484, F::Contribution}, {0x24b8, F::Base}, {0x24e8, F::Geometry}, {0x2518, F::InstanceId}, {0x2610, F::Base},
    {0x2640, F::Geometry}, {0x26a4, F::Base}, {0x26f0, F::Primitive}, {0x3458, F::Base}, {0x3488, F::Geometry},
    {0x34ec, F::Base}, {0x3538, F::Primitive},
};
constexpr size_t a1[] = {0x47c4};
constexpr Load l2[] = {
    {0x6e10, F::Contribution}, {0x6e3c, F::Base}, {0x6e6c, F::Geometry}, {0x6fd8, F::Base}, {0x7024, F::Primitive},
};
constexpr Named n2[] = {
    {50, M::T}, {59, M::BaryI}, {60, M::BaryJ}, {61, M::HitKind}, {34, M::Hit}, {35, M::Instance},
};
constexpr Load l3[] = {
    {0x4e84, F::Contribution}, {0x4eb8, F::Base}, {0x4ee8, F::Geometry}, {0x4f18, F::InstanceId}, {0x5010, F::Base},
    {0x5040, F::Geometry}, {0x50a4, F::Base}, {0x50f0, F::Primitive}, {0x5e58, F::Base}, {0x5e88, F::Geometry},
    {0x5eec, F::Base}, {0x5f38, F::Primitive},
};
constexpr Site sites[] = {
    Site{.entry = 0x1e08, .exit = 0x4398, .test = 0x2070, .ray = {22, 39, 41, 47, 38, 40, 42}, .view = heap(0x1d44),
         .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES, .mask = 0xd5,
         .tmin = Tmin::reg_at(27, 0x23d0), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2450, .j = 0x4224, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x4808, .exit = 0x6d98, .test = 0x4a70, .ray = {22, 39, 41, 47, 38, 40, 42}, .view = 0x4748,
         .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES, .mask = 0xd5,
         .tmin = Tmin::reg_at(27, 0x4dd0), .outputs = n0, .loads = l2,
         .body = Body{.c = 0x4e50, .j = 0x6c24, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n2, .loads = l3}},
};
constexpr uint8_t unread[] = {51, 58};
}  // namespace p_07c93bfb

// 3 walks (64-bit node tests).
namespace p_0873f80d {
constexpr size_t a0[] = {0x6b0};
constexpr Named n0[] = {{15, M::Hit}};
constexpr size_t a1[] = {0xec0};
constexpr Named n1[] = {{14, M::Hit}};
constexpr size_t a2[] = {0xe30};
constexpr Site sites[] = {
    Site{.entry = 0x6e0, .exit = 0xde0, .test = 0x930, .ray = {18, 21, 23, 26, 19, 22, 24}, .view = 0x62c,
         .roots = a0, .flags = FORCE_OPAQUE | ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0x80,
         .tmin = Tmin::reg_at(7, 0xc80), .outputs = n0},
    Site{.entry = 0xf30, .exit = 0x1630, .test = 0x1180, .ray = {8, 18, 20, 12, 44, 19, 25}, .view = 0x5dc,
         .roots = a1, .flags = FORCE_OPAQUE | ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0x40, .tmin = Tmin::reg_at(7, 0x14d0), .outputs = n1},
    Site{.entry = 0x1660, .exit = 0x1d70, .test = 0x18b0, .ray = {8, 21, 22, 23, 24, 25, 44}, .view = 0x5dc,
         .roots = a2, .flags = FORCE_OPAQUE | ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0x40, .tmin = Tmin::reg_at(7, 0x1c10), .outputs = n1},
};
}  // namespace p_0873f80d

// 3 walks (32-bit node tests), each with a candidate body; the committed triangle's corners and matrix.
namespace p_08e50a38 {
constexpr size_t a0[] = {0x81c};
constexpr Named n0[] = {
    {33, M::Hit}, {42, M::Instance}, {32, M::CommittedTOrEntry}, {31, M::HitKind}, {40, M::BaryI}, {37, M::BaryJ},
    {21, M::Zero},
};
constexpr Load l0[] = {
    {0x3780, F::Contribution}, {0x37ac, F::Base}, {0x37e0, F::Geometry}, {0x3828, F::Base}, {0x385c, F::Geometry},
    {0x38a8, F::Base}, {0x38ec, F::Scale}, {0x38f4, F::TriangleOrder}, {0x39c8, corner(0)}, {0x39d0, corner(3)},
    {0x39e4, corner(6)}, {0x3bf0, object_to_world(0)}, {0x3c08, object_to_world(4)}, {0x3c14, object_to_world(8)},
    {0x3c94, F::InstanceIndex}, {0x3cc0, F::Base}, {0x3d08, F::Primitive},
};
constexpr Named n1[] = {{60, M::T}, {61, M::BaryI}, {62, M::BaryJ}, {35, M::Hit}};
constexpr Load l1[] = {
    {0x1308, F::Contribution}, {0x133c, F::Base}, {0x136c, F::Geometry}, {0x1410, F::InstanceId}, {0x14a0, F::Base},
    {0x14e8, F::Primitive}, {0x1564, F::InstanceId}, {0x1608, F::InstanceId}, {0x1654, F::Base},
    {0x1684, F::Geometry}, {0x16f0, F::Base}, {0x1738, F::Primitive},
};
constexpr Named n2[] = {{3, M::Offset}, {26, M::Offset}, {27, M::Offset}, {73, M::Instance}};
constexpr size_t a1[] = {0x20b0};
constexpr Named n3[] = {
    {37, M::Hit}, {41, M::Instance}, {32, M::CommittedTOrEntry}, {31, M::HitKind}, {33, M::BaryI}, {38, M::BaryJ},
    {21, M::Zero},
};
constexpr Load l2[] = {
    {0x3e3c, F::Contribution}, {0x3e68, F::Base}, {0x3e9c, F::Geometry}, {0x3ee4, F::Base}, {0x3f18, F::Geometry},
    {0x3f64, F::Base}, {0x3fa8, F::Scale}, {0x3fb0, F::TriangleOrder}, {0x4084, corner(0)}, {0x408c, corner(3)},
    {0x40a0, corner(6)}, {0x42ac, object_to_world(0)}, {0x42c4, object_to_world(4)}, {0x42d0, object_to_world(8)},
    {0x4350, F::InstanceIndex}, {0x437c, F::Base}, {0x43c4, F::Primitive},
};
constexpr Named n4[] = {{58, M::T}, {59, M::BaryI}, {60, M::BaryJ}, {34, M::Hit}};
constexpr Load l3[] = {
    {0x2ba0, F::Contribution}, {0x2bd4, F::Base}, {0x2c04, F::Geometry}, {0x2ce0, F::Base}, {0x2d28, F::Primitive},
    {0x3328, F::Base}, {0x3370, F::Primitive}, {0x33ec, F::InstanceId}, {0x3458, F::InstanceId},
};
constexpr Named n5[] = {{16, M::Offset}, {26, M::Offset}, {27, M::Offset}, {79, M::Instance}};
constexpr size_t a2[] = {0x5658};
constexpr Named n6[] = {{36, M::Hit}, {12, M::CommittedTOrEntry}, {31, M::Zero}};
constexpr Named n7[] = {{55, M::T}, {56, M::Facing}, {50, M::Zero}, {39, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x8d8, .exit = 0x36b0, .test = 0x930, .bottom = 0xff8, .ray = {32, 19, 20, 24, 0, 7, 9},
         .view = 0x600, .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(12),
         .tmin = Tmin::constant(0.0f), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x12d8, .j = 0x1d14, .decision = 66, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x2170, .exit = 0x3d68, .test = 0x21c8, .bottom = 0x2890, .ray = {32, 19, 20, 24, 0, 7, 9},
         .view = 0x600, .roots = a1, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(12),
         .tmin = Tmin::constant(0.0f), .outputs = n3, .loads = l2,
         .body = Body{.c = 0x2b70, .j = 0x347c, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l3, .scalars = n5}},
    Site{.entry = 0x56c0, .exit = 0x6290, .test = 0x5718, .bottom = 0x5dc8, .ray = {12, 8, 10, 11, 0, 7, 9},
         .view = 0x560c, .roots = a2, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f),
         .outputs = n6,
         .body = Body{.c = 0x6078, .j = 0x60a8, .decision = 53, .commit = {Commit::Ne, 0xfeu}, .candidates = n7}},
};
}  // namespace p_08e50a38

// 2 walks (32-bit node tests), each with a candidate body; a structure picked from the view heap, first lanes' reads made each lane's own, a loop taken pass by pass.
namespace p_0e64f14f {
constexpr size_t a0[] = {0x1df4};
constexpr Named n0[] = {
    {28, M::CommittedTOrEntry}, {31, M::BaryJ}, {32, M::BaryI}, {33, M::Hit}, {34, M::Instance}, {36, M::Zero},
    {43, M::HitKind},
};
constexpr Load l0[] = {
    {0x7370, F::Contribution}, {0x739c, F::Base}, {0x73cc, F::Geometry}, {0x7520, F::Base}, {0x756c, F::Primitive},
};
constexpr Named n1[] = {{58, M::T}, {59, M::BaryI}, {60, M::BaryJ}, {42, M::Hit}};
constexpr Load l1[] = {
    {0x2928, F::Contribution}, {0x2964, F::Base}, {0x2994, F::Geometry}, {0x29cc, F::InstanceId}, {0x2aac, F::Base},
    {0x2adc, F::Geometry}, {0x2b48, F::Base}, {0x2b90, F::Primitive}, {0x3864, F::Base}, {0x3894, F::Geometry},
    {0x3900, F::Base}, {0x3948, F::Primitive},
};
constexpr Named n2[] = {{14, M::Offset}, {40, M::Offset}, {41, M::Offset}, {92, M::Instance}};
constexpr size_t a1[] = {0x4898};
constexpr Load l2[] = {
    {0x7720, F::Contribution}, {0x774c, F::Base}, {0x777c, F::Geometry}, {0x78d0, F::Base}, {0x791c, F::Primitive},
};
constexpr Load l3[] = {
    {0x53d0, F::Contribution}, {0x540c, F::Base}, {0x543c, F::Geometry}, {0x5474, F::InstanceId}, {0x5554, F::Base},
    {0x5584, F::Geometry}, {0x55f0, F::Base}, {0x5638, F::Primitive}, {0x630c, F::Base}, {0x633c, F::Geometry},
    {0x63a8, F::Base}, {0x63f0, F::Primitive},
};
constexpr Site sites[] = {
    Site{.entry = 0x1e58, .exit = 0x72e8, .test = 0x1eb0, .bottom = 0x260c, .ray = {28, 21, 22, 23, 24, 25, 26},
         .view = heap(0x1d90), .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xd5, .tmin = Tmin::reg_at(29, 0x2870), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x28f8, .j = 0x4600, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x4900, .exit = 0x7698, .test = 0x4958, .bottom = 0x50b4, .ray = {28, 21, 22, 23, 24, 25, 26},
         .view = 0x4838, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xd5, .tmin = Tmin::reg_at(29, 0x5318), .outputs = n0, .loads = l2,
         .body = Body{.c = 0x53a0, .j = 0x70a8, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l3, .scalars = n2}},
};
constexpr size_t own_lanes[] = {0x346c, 0x3470, 0x4224, 0x4228, 0x5f14, 0x5f18, 0x6ccc, 0x6cd0};
constexpr size_t unrolled[] = {0xa4a8};
}  // namespace p_0e64f14f

// 3 walks (64-bit node tests), each with a candidate body.
namespace p_0f9382de {
constexpr size_t a0[] = {0x7ec};
constexpr Named n0[] = {
    {28, M::Hit}, {32, M::Instance}, {25, M::CommittedTOrEntry}, {26, M::HitKind}, {27, M::BaryI}, {31, M::BaryJ},
    {44, M::Zero},
};
constexpr Load l0[] = {
    {0x13a0, F::Contribution}, {0x13cc, F::Base}, {0x13fc, F::Geometry}, {0x1448, F::Base}, {0x1478, F::Geometry},
    {0x14cc, F::InstanceIndex}, {0x14f8, F::Base}, {0x153c, F::Primitive},
};
constexpr Named n1[] = {{46, M::T}, {17, M::Hit}, {18, M::Instance}};
constexpr Load l1[] = {
    {0xedc, F::Contribution}, {0xf08, F::Base}, {0xf38, F::Geometry}, {0xfd4, F::InstanceId}, {0x1054, F::Base},
    {0x10a0, F::Primitive}, {0x111c, F::InstanceId},
};
constexpr size_t a1[] = {0x15e4};
constexpr Named n2[] = {{28, M::Hit}, {24, M::CommittedTOrEntry}, {46, M::Zero}};
constexpr Named n3[] = {{43, M::T}, {47, M::HitKind}, {49, M::Zero}, {26, M::Hit}};
constexpr size_t a2[] = {0x1f34};
constexpr Named n4[] = {{30, M::Hit}, {26, M::CommittedTOrEntry}, {48, M::Zero}};
constexpr Named n5[] = {{45, M::T}, {49, M::HitKind}, {51, M::Zero}, {28, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x868, .exit = 0x12f0, .test = 0xad0, .ray = {25, 23, 24, 37, 39, 41, 42}, .view = 0x744,
         .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f), .outputs = n0,
         .loads = l0,
         .body = Body{.c = 0xea8, .j = 0x117c, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x1678, .exit = 0x1e00, .test = 0x18ec, .ray = {24, 31, 33, 40, 30, 32, 35}, .view = 0x108,
         .roots = a1, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n2,
         .body = Body{.c = 0x1c9c, .j = 0x1cb0, .decision = 47, .commit = {Commit::Ne, 0xfeu}, .candidates = n3}},
    Site{.entry = 0x1fc8, .exit = 0x2750, .test = 0x223c, .ray = {26, 33, 35, 42, 32, 34, 37}, .view = 0x108,
         .roots = a2, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n4,
         .body = Body{.c = 0x25ec, .j = 0x2600, .decision = 49, .commit = {Commit::Ne, 0xfeu}, .candidates = n5}},
};
}  // namespace p_0f9382de

// 3 walks (32-bit node tests), each with a candidate body; the committed triangle's corners and matrix.
namespace p_0fa0a1fc {
constexpr size_t a0[] = {0x8f4};
constexpr Named n0[] = {
    {38, M::Hit}, {42, M::Instance}, {32, M::CommittedTOrEntry}, {33, M::HitKind}, {39, M::BaryI}, {40, M::BaryJ},
    {21, M::Zero},
};
constexpr Load l0[] = {
    {0x3858, F::Contribution}, {0x3884, F::Base}, {0x38b8, F::Geometry}, {0x3900, F::Base}, {0x3934, F::Geometry},
    {0x3978, F::Base}, {0x39b8, F::Scale}, {0x39c0, F::TriangleOrder}, {0x3a98, corner(0)}, {0x3ab4, corner(3)},
    {0x3abc, corner(6)}, {0x3ccc, object_to_world(0)}, {0x3ce0, object_to_world(4)}, {0x3cec, object_to_world(8)},
    {0x3d6c, F::InstanceIndex}, {0x3d98, F::Base}, {0x3de0, F::Primitive},
};
constexpr Named n1[] = {{60, M::T}, {61, M::BaryI}, {62, M::BaryJ}, {31, M::Hit}};
constexpr Load l1[] = {
    {0x13e0, F::Contribution}, {0x1414, F::Base}, {0x1444, F::Geometry}, {0x14e8, F::InstanceId}, {0x1578, F::Base},
    {0x15c0, F::Primitive}, {0x163c, F::InstanceId}, {0x16e0, F::InstanceId}, {0x172c, F::Base},
    {0x175c, F::Geometry}, {0x17c8, F::Base}, {0x1810, F::Primitive},
};
constexpr Named n2[] = {{3, M::Offset}, {26, M::Offset}, {27, M::Offset}, {72, M::Instance}};
constexpr size_t a1[] = {0x2188};
constexpr Named n3[] = {
    {39, M::Hit}, {41, M::Instance}, {32, M::CommittedTOrEntry}, {33, M::HitKind}, {38, M::BaryI}, {40, M::BaryJ},
    {21, M::Zero},
};
constexpr Load l2[] = {
    {0x3f14, F::Contribution}, {0x3f40, F::Base}, {0x3f74, F::Geometry}, {0x3fbc, F::Base}, {0x3ff0, F::Geometry},
    {0x4034, F::Base}, {0x4074, F::Scale}, {0x407c, F::TriangleOrder}, {0x4154, corner(0)}, {0x4170, corner(3)},
    {0x4178, corner(6)}, {0x4388, object_to_world(0)}, {0x439c, object_to_world(4)}, {0x43a8, object_to_world(8)},
    {0x4428, F::InstanceIndex}, {0x4454, F::Base}, {0x449c, F::Primitive},
};
constexpr Named n4[] = {{58, M::T}, {59, M::BaryI}, {60, M::BaryJ}, {31, M::Hit}};
constexpr Load l3[] = {
    {0x2c78, F::Contribution}, {0x2cac, F::Base}, {0x2cdc, F::Geometry}, {0x2db8, F::Base}, {0x2e00, F::Primitive},
    {0x3400, F::Base}, {0x3448, F::Primitive}, {0x34c8, F::InstanceId}, {0x3530, F::InstanceId},
};
constexpr Named n5[] = {{16, M::Offset}, {26, M::Offset}, {27, M::Offset}, {78, M::Instance}};
constexpr size_t a2[] = {0x5738};
constexpr Named n6[] = {{33, M::Hit}, {12, M::CommittedTOrEntry}, {32, M::Zero}};
constexpr Named n7[] = {{55, M::T}, {56, M::Facing}, {50, M::Zero}, {39, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x9b0, .exit = 0x3788, .test = 0xa08, .bottom = 0x10d0, .ray = {32, 19, 20, 24, 9, 6, 7},
         .view = 0x6d8, .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(12),
         .tmin = Tmin::constant(0.0f), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x13b0, .j = 0x1dec, .decision = 66, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x2248, .exit = 0x3e40, .test = 0x22a0, .bottom = 0x2968, .ray = {32, 19, 20, 24, 9, 6, 7},
         .view = 0x6d8, .roots = a1, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(12),
         .tmin = Tmin::constant(0.0f), .outputs = n3, .loads = l2,
         .body = Body{.c = 0x2c48, .j = 0x3554, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l3, .scalars = n5}},
    Site{.entry = 0x57a0, .exit = 0x6370, .test = 0x57f8, .bottom = 0x5ea8, .ray = {12, 11, 8, 10, 9, 6, 7},
         .view = 0x56ec, .roots = a2, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f),
         .outputs = n6,
         .body = Body{.c = 0x6158, .j = 0x6188, .decision = 53, .commit = {Commit::Ne, 0xfeu}, .candidates = n7}},
};
}  // namespace p_0fa0a1fc

// 36 walks (32-bit node tests), each with a candidate body.
namespace p_1250dc06 {
constexpr size_t a0[] = {0x1df4};
constexpr Named n0[] = {
    {44, M::Hit}, {45, M::Instance}, {47, M::CommittedTOrEntry}, {29, M::HitKind}, {27, M::BaryI}, {26, M::BaryJ},
    {43, M::Zero},
};
constexpr Load l0[] = {{0x2df4, F::Contribution}, {0x2e18, F::Base}, {0x2e4c, F::Geometry}};
constexpr Named n1[] = {{68, M::T}, {51, M::Hit}};
constexpr Load l1[] = {{0x2968, F::Contribution}, {0x29a4, F::Base}, {0x29d4, F::Geometry}, {0x2a98, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {51, M::Instance}};
constexpr uint8_t g0[] = {1, 2};
constexpr size_t a1[] = {0x2f00};
constexpr Named n3[] = {
    {44, M::Hit}, {45, M::Instance}, {49, M::CommittedTOrEntry}, {29, M::HitKind}, {27, M::BaryI}, {26, M::BaryJ},
    {43, M::Zero},
};
constexpr Named n4[] = {{71, M::T}, {56, M::Hit}};
constexpr Load l2[] = {{0x3a34, F::Contribution}, {0x3a6c, F::Base}, {0x3a9c, F::Geometry}, {0x3b60, F::InstanceId}};
constexpr Named n5[] = {{24, M::Offset}, {25, M::Offset}, {60, M::Instance}};
constexpr uint8_t g1[] = {0, 2};
constexpr size_t a2[] = {0x3ecc};
constexpr Load l3[] = {
    {0x4f1c, F::Contribution}, {0x4f48, F::Base}, {0x4f78, F::Geometry}, {0x4fac, F::Base}, {0x4ff4, F::Primitive},
};
constexpr Named n6[] = {{68, M::T}, {55, M::Hit}};
constexpr Load l4[] = {{0x4a60, F::Contribution}, {0x4a9c, F::Base}, {0x4acc, F::Geometry}, {0x4b90, F::InstanceId}};
constexpr Named n7[] = {{24, M::Offset}, {25, M::Offset}, {54, M::Instance}};
constexpr uint8_t g2[] = {0, 1};
constexpr size_t a3[] = {0x5c34};
constexpr Load l5[] = {{0x6c4c, F::Contribution}, {0x6c70, F::Base}, {0x6ca4, F::Geometry}};
constexpr Load l6[] = {{0x67b8, F::Contribution}, {0x67f4, F::Base}, {0x6824, F::Geometry}, {0x68e8, F::InstanceId}};
constexpr Named n8[] = {{24, M::Offset}, {25, M::Offset}, {50, M::Instance}};
constexpr uint8_t g3[] = {4, 5};
constexpr size_t a4[] = {0x6d58};
constexpr Load l7[] = {{0x788c, F::Contribution}, {0x78c4, F::Base}, {0x78f4, F::Geometry}, {0x79b8, F::InstanceId}};
constexpr Named n9[] = {{24, M::Offset}, {25, M::Offset}, {55, M::Instance}};
constexpr uint8_t g4[] = {3, 5};
constexpr size_t a5[] = {0x7d24};
constexpr Load l8[] = {
    {0x8d84, F::Contribution}, {0x8db0, F::Base}, {0x8de0, F::Geometry}, {0x8e14, F::Base}, {0x8e5c, F::Primitive},
};
constexpr Load l9[] = {{0x88c8, F::Contribution}, {0x8904, F::Base}, {0x8934, F::Geometry}, {0x89f8, F::InstanceId}};
constexpr uint8_t g5[] = {3, 4};
constexpr size_t a6[] = {0xb00c};
constexpr Named n10[] = {
    {46, M::Hit}, {47, M::Instance}, {49, M::CommittedTOrEntry}, {29, M::HitKind}, {27, M::BaryI}, {26, M::BaryJ},
    {43, M::Zero},
};
constexpr Load l10[] = {{0xbffc, F::Contribution}, {0xc020, F::Base}, {0xc054, F::Geometry}};
constexpr Named n11[] = {{70, M::T}, {53, M::Hit}};
constexpr Load l11[] = {{0xbb80, F::Contribution}, {0xbbb4, F::Base}, {0xbbe4, F::Geometry}, {0xbca8, F::InstanceId}};
constexpr Named n12[] = {{12, M::Offset}, {28, M::Offset}, {29, M::Offset}, {62, M::Instance}};
constexpr uint8_t g6[] = {7, 8};
constexpr size_t a7[] = {0xc108};
constexpr Named n13[] = {
    {46, M::Hit}, {47, M::Instance}, {52, M::CommittedTOrEntry}, {27, M::BaryI}, {26, M::BaryJ}, {43, M::Zero},
};
constexpr Named n14[] = {{72, M::T}, {57, M::Hit}};
constexpr Load l12[] = {{0xcc0c, F::Contribution}, {0xcc44, F::Base}, {0xcc74, F::Geometry}, {0xcd38, F::InstanceId}};
constexpr Named n15[] = {{28, M::Offset}, {29, M::Offset}, {61, M::Instance}};
constexpr uint8_t g7[] = {6, 8};
constexpr size_t a8[] = {0xd09c};
constexpr Named n16[] = {
    {46, M::Hit}, {47, M::Instance}, {49, M::CommittedTOrEntry}, {27, M::BaryI}, {26, M::BaryJ}, {43, M::Zero},
};
constexpr Load l13[] = {
    {0xe0a0, F::Contribution}, {0xe0d0, F::Base}, {0xe100, F::Geometry}, {0xe130, F::Base}, {0xe17c, F::Primitive},
};
constexpr Named n17[] = {{69, M::T}, {56, M::Hit}};
constexpr Load l14[] = {{0xdbfc, F::Contribution}, {0xdc34, F::Base}, {0xdc64, F::Geometry}, {0xdd28, F::InstanceId}};
constexpr Named n18[] = {{28, M::Offset}, {29, M::Offset}, {63, M::Instance}};
constexpr uint8_t g8[] = {6, 7};
constexpr size_t a9[] = {0xed28};
constexpr Load l15[] = {{0xfcfc, F::Contribution}, {0xfd20, F::Base}, {0xfd54, F::Geometry}};
constexpr Load l16[] = {{0xf880, F::Contribution}, {0xf8b4, F::Base}, {0xf8e4, F::Geometry}, {0xf9a8, F::InstanceId}};
constexpr Named n19[] = {{8, M::Offset}, {26, M::Offset}, {27, M::Offset}, {62, M::Instance}};
constexpr uint8_t g9[] = {10, 11};
constexpr size_t a10[] = {0xfe08};
constexpr Named n20[] = {
    {46, M::Hit}, {47, M::Instance}, {51, M::CommittedTOrEntry}, {27, M::BaryI}, {26, M::BaryJ}, {43, M::Zero},
};
constexpr Load l17[] = {
    {0x108ec, F::Contribution}, {0x10924, F::Base}, {0x10954, F::Geometry}, {0x10a18, F::InstanceId},
};
constexpr Named n21[] = {{28, M::Offset}, {29, M::Offset}, {56, M::Instance}};
constexpr uint8_t g10[] = {9, 11};
constexpr size_t a11[] = {0x10d78};
constexpr Load l18[] = {
    {0x11d58, F::Contribution}, {0x11d88, F::Base}, {0x11db8, F::Geometry}, {0x11de8, F::Base},
    {0x11e34, F::Primitive},
};
constexpr Load l19[] = {
    {0x118ac, F::Contribution}, {0x118e4, F::Base}, {0x11914, F::Geometry}, {0x119d8, F::InstanceId},
};
constexpr Named n22[] = {{26, M::Offset}, {27, M::Offset}, {52, M::Instance}};
constexpr uint8_t g11[] = {9, 10};
constexpr size_t a12[] = {0x14a44};
constexpr Load l20[] = {{0x15a44, F::Contribution}, {0x15a68, F::Base}, {0x15a9c, F::Geometry}};
constexpr Load l21[] = {
    {0x155b8, F::Contribution}, {0x155f4, F::Base}, {0x15624, F::Geometry}, {0x156e8, F::InstanceId},
};
constexpr uint8_t g12[] = {13, 14};
constexpr size_t a13[] = {0x15b50};
constexpr Named n23[] = {{72, M::T}, {56, M::Hit}};
constexpr Load l22[] = {
    {0x1667c, F::Contribution}, {0x166b4, F::Base}, {0x166e4, F::Geometry}, {0x167a8, F::InstanceId},
};
constexpr uint8_t g13[] = {12, 14};
constexpr size_t a14[] = {0x16b14};
constexpr Load l23[] = {
    {0x17b64, F::Contribution}, {0x17b90, F::Base}, {0x17bc0, F::Geometry}, {0x17bf4, F::Base},
    {0x17c3c, F::Primitive},
};
constexpr Load l24[] = {
    {0x176a8, F::Contribution}, {0x176e4, F::Base}, {0x17714, F::Geometry}, {0x177d8, F::InstanceId},
};
constexpr uint8_t g14[] = {12, 13};
constexpr size_t a15[] = {0x1887c};
constexpr Load l25[] = {{0x1987c, F::Contribution}, {0x198a0, F::Base}, {0x198d4, F::Geometry}};
constexpr Load l26[] = {
    {0x193f0, F::Contribution}, {0x1942c, F::Base}, {0x1945c, F::Geometry}, {0x19520, F::InstanceId},
};
constexpr uint8_t g15[] = {16, 17};
constexpr size_t a16[] = {0x19988};
constexpr Named n24[] = {
    {44, M::Hit}, {45, M::Instance}, {50, M::CommittedTOrEntry}, {29, M::HitKind}, {27, M::BaryI}, {26, M::BaryJ},
    {43, M::Zero},
};
constexpr Load l27[] = {
    {0x1a4b4, F::Contribution}, {0x1a4ec, F::Base}, {0x1a51c, F::Geometry}, {0x1a5e0, F::InstanceId},
};
constexpr uint8_t g16[] = {15, 17};
constexpr size_t a17[] = {0x1a94c};
constexpr Load l28[] = {
    {0x1b99c, F::Contribution}, {0x1b9c8, F::Base}, {0x1b9f8, F::Geometry}, {0x1ba2c, F::Base},
    {0x1ba74, F::Primitive},
};
constexpr Load l29[] = {
    {0x1b4e0, F::Contribution}, {0x1b51c, F::Base}, {0x1b54c, F::Geometry}, {0x1b610, F::InstanceId},
};
constexpr uint8_t g17[] = {15, 16};
constexpr size_t a18[] = {0x1dc14};
constexpr Load l30[] = {{0x1ec04, F::Contribution}, {0x1ec28, F::Base}, {0x1ec5c, F::Geometry}};
constexpr Load l31[] = {
    {0x1e788, F::Contribution}, {0x1e7bc, F::Base}, {0x1e7ec, F::Geometry}, {0x1e8b0, F::InstanceId},
};
constexpr Named n25[] = {{12, M::Offset}, {28, M::Offset}, {29, M::Offset}, {57, M::Instance}};
constexpr uint8_t g18[] = {19, 20};
constexpr size_t a19[] = {0x1ed10};
constexpr Named n26[] = {
    {46, M::Hit}, {47, M::Instance}, {29, M::CommittedTOrEntry}, {27, M::BaryI}, {26, M::BaryJ}, {43, M::Zero},
};
constexpr Load l32[] = {
    {0x1f814, F::Contribution}, {0x1f84c, F::Base}, {0x1f87c, F::Geometry}, {0x1f940, F::InstanceId},
};
constexpr Named n27[] = {{28, M::Offset}, {29, M::Offset}, {60, M::Instance}};
constexpr uint8_t g19[] = {18, 20};
constexpr size_t a20[] = {0x1fca4};
constexpr Load l33[] = {
    {0x20ca8, F::Contribution}, {0x20cd8, F::Base}, {0x20d08, F::Geometry}, {0x20d38, F::Base},
    {0x20d84, F::Primitive},
};
constexpr Load l34[] = {
    {0x20804, F::Contribution}, {0x2083c, F::Base}, {0x2086c, F::Geometry}, {0x20930, F::InstanceId},
};
constexpr uint8_t g20[] = {18, 19};
constexpr size_t a21[] = {0x21920};
constexpr Load l35[] = {{0x228e4, F::Contribution}, {0x22908, F::Base}, {0x2293c, F::Geometry}};
constexpr Load l36[] = {
    {0x22468, F::Contribution}, {0x2249c, F::Base}, {0x224cc, F::Geometry}, {0x22590, F::InstanceId},
};
constexpr uint8_t g21[] = {22, 23};
constexpr size_t a22[] = {0x229f0};
constexpr Load l37[] = {
    {0x234d4, F::Contribution}, {0x2350c, F::Base}, {0x2353c, F::Geometry}, {0x23600, F::InstanceId},
};
constexpr Named n28[] = {{28, M::Offset}, {29, M::Offset}, {55, M::Instance}};
constexpr uint8_t g22[] = {21, 23};
constexpr size_t a23[] = {0x23960};
constexpr Load l38[] = {
    {0x24938, F::Contribution}, {0x24968, F::Base}, {0x24998, F::Geometry}, {0x249c8, F::Base},
    {0x24a14, F::Primitive},
};
constexpr Load l39[] = {
    {0x24494, F::Contribution}, {0x244cc, F::Base}, {0x244fc, F::Geometry}, {0x245c0, F::InstanceId},
};
constexpr Named n29[] = {{26, M::Offset}, {27, M::Offset}, {45, M::Instance}};
constexpr uint8_t g23[] = {21, 22};
constexpr size_t a24[] = {0x27590};
constexpr Named n30[] = {
    {33, M::Hit}, {34, M::Instance}, {36, M::CommittedTOrEntry}, {14, M::HitKind}, {12, M::BaryI}, {11, M::BaryJ},
    {32, M::Zero},
};
constexpr Load l40[] = {{0x28594, F::Contribution}, {0x285b8, F::Base}, {0x285ec, F::Geometry}};
constexpr Named n31[] = {{57, M::T}, {40, M::Hit}};
constexpr Load l41[] = {
    {0x28108, F::Contribution}, {0x28144, F::Base}, {0x28174, F::Geometry}, {0x28238, F::InstanceId},
};
constexpr Named n32[] = {{24, M::Offset}, {25, M::Offset}, {47, M::Instance}};
constexpr uint8_t g24[] = {25, 26};
constexpr size_t a25[] = {0x286a0};
constexpr Named n33[] = {
    {33, M::Hit}, {34, M::Instance}, {38, M::CommittedTOrEntry}, {14, M::HitKind}, {12, M::BaryI}, {11, M::BaryJ},
    {32, M::Zero},
};
constexpr Named n34[] = {{61, M::T}, {45, M::Hit}};
constexpr Load l42[] = {
    {0x291cc, F::Contribution}, {0x29204, F::Base}, {0x29234, F::Geometry}, {0x292f8, F::InstanceId},
};
constexpr Named n35[] = {{24, M::Offset}, {25, M::Offset}, {56, M::Instance}};
constexpr uint8_t g25[] = {24, 26};
constexpr size_t a26[] = {0x29664};
constexpr Load l43[] = {
    {0x2a6b0, F::Contribution}, {0x2a6e0, F::Base}, {0x2a710, F::Geometry}, {0x2a744, F::Base},
    {0x2a78c, F::Primitive},
};
constexpr Named n36[] = {{57, M::T}, {44, M::Hit}};
constexpr Load l44[] = {
    {0x2a1f8, F::Contribution}, {0x2a234, F::Base}, {0x2a264, F::Geometry}, {0x2a328, F::InstanceId},
};
constexpr uint8_t g26[] = {24, 25};
constexpr size_t a27[] = {0x2b3b4};
constexpr Load l45[] = {{0x2c3bc, F::Contribution}, {0x2c3e0, F::Base}, {0x2c414, F::Geometry}};
constexpr Load l46[] = {
    {0x2bf30, F::Contribution}, {0x2bf6c, F::Base}, {0x2bf9c, F::Geometry}, {0x2c060, F::InstanceId},
};
constexpr Named n37[] = {{24, M::Offset}, {25, M::Offset}, {46, M::Instance}};
constexpr uint8_t g27[] = {28, 29};
constexpr size_t a28[] = {0x2c4c8};
constexpr Named n38[] = {
    {33, M::Hit}, {34, M::Instance}, {39, M::CommittedTOrEntry}, {14, M::HitKind}, {12, M::BaryI}, {11, M::BaryJ},
    {32, M::Zero},
};
constexpr Load l47[] = {
    {0x2cff4, F::Contribution}, {0x2d02c, F::Base}, {0x2d05c, F::Geometry}, {0x2d120, F::InstanceId},
};
constexpr uint8_t g28[] = {27, 29};
constexpr size_t a29[] = {0x2d48c};
constexpr Load l48[] = {
    {0x2e4d8, F::Contribution}, {0x2e508, F::Base}, {0x2e538, F::Geometry}, {0x2e56c, F::Base},
    {0x2e5b4, F::Primitive},
};
constexpr Load l49[] = {
    {0x2e020, F::Contribution}, {0x2e05c, F::Base}, {0x2e08c, F::Geometry}, {0x2e150, F::InstanceId},
};
constexpr uint8_t g29[] = {27, 28};
constexpr size_t a30[] = {0x30750};
constexpr Named n39[] = {
    {31, M::Hit}, {32, M::Instance}, {34, M::CommittedTOrEntry}, {14, M::HitKind}, {12, M::BaryI}, {11, M::BaryJ},
    {28, M::Zero},
};
constexpr Load l50[] = {{0x3171c, F::Contribution}, {0x31740, F::Base}, {0x31774, F::Geometry}};
constexpr Named n40[] = {{55, M::T}, {38, M::Hit}};
constexpr Load l51[] = {
    {0x312a0, F::Contribution}, {0x312d4, F::Base}, {0x31304, F::Geometry}, {0x313c8, F::InstanceId},
};
constexpr Named n41[] = {{12, M::Offset}, {32, M::Offset}, {33, M::Offset}, {52, M::Instance}};
constexpr uint8_t g30[] = {31, 32};
constexpr size_t a31[] = {0x31828};
constexpr Named n42[] = {
    {31, M::Hit}, {32, M::Instance}, {36, M::CommittedTOrEntry}, {12, M::BaryI}, {11, M::BaryJ}, {28, M::Zero},
};
constexpr Named n43[] = {{58, M::T}, {42, M::Hit}};
constexpr Load l52[] = {
    {0x3232c, F::Contribution}, {0x32364, F::Base}, {0x32394, F::Geometry}, {0x32458, F::InstanceId},
};
constexpr Named n44[] = {{26, M::Offset}, {27, M::Offset}, {56, M::Instance}};
constexpr uint8_t g31[] = {30, 32};
constexpr size_t a32[] = {0x327bc};
constexpr Named n45[] = {
    {31, M::Hit}, {32, M::Instance}, {34, M::CommittedTOrEntry}, {12, M::BaryI}, {11, M::BaryJ}, {28, M::Zero},
};
constexpr Load l53[] = {
    {0x337c4, F::Contribution}, {0x337f0, F::Base}, {0x33820, F::Geometry}, {0x33850, F::Base},
    {0x3389c, F::Primitive},
};
constexpr Named n46[] = {{54, M::T}, {41, M::Hit}};
constexpr Load l54[] = {
    {0x3331c, F::Contribution}, {0x33354, F::Base}, {0x33384, F::Geometry}, {0x33448, F::InstanceId},
};
constexpr Named n47[] = {{28, M::Offset}, {29, M::Offset}, {54, M::Instance}};
constexpr uint8_t g32[] = {30, 31};
constexpr size_t a33[] = {0x3443c};
constexpr Load l55[] = {{0x35404, F::Contribution}, {0x35428, F::Base}, {0x3545c, F::Geometry}};
constexpr Load l56[] = {
    {0x34f88, F::Contribution}, {0x34fbc, F::Base}, {0x34fec, F::Geometry}, {0x350b0, F::InstanceId},
};
constexpr Named n48[] = {{8, M::Offset}, {26, M::Offset}, {27, M::Offset}, {63, M::Instance}};
constexpr uint8_t g33[] = {34, 35};
constexpr size_t a34[] = {0x35510};
constexpr Load l57[] = {
    {0x35fec, F::Contribution}, {0x36024, F::Base}, {0x36054, F::Geometry}, {0x36118, F::InstanceId},
};
constexpr Named n49[] = {{28, M::Offset}, {29, M::Offset}, {51, M::Instance}};
constexpr uint8_t g34[] = {33, 35};
constexpr size_t a35[] = {0x36478};
constexpr Load l58[] = {
    {0x37444, F::Contribution}, {0x37470, F::Base}, {0x374a0, F::Geometry}, {0x374d0, F::Base},
    {0x3751c, F::Primitive},
};
constexpr Load l59[] = {
    {0x36f9c, F::Contribution}, {0x36fd4, F::Base}, {0x37004, F::Geometry}, {0x370c8, F::InstanceId},
};
constexpr Named n50[] = {{26, M::Offset}, {27, M::Offset}, {63, M::Instance}};
constexpr uint8_t g35[] = {33, 34};
constexpr Site sites[] = {
    Site{.entry = 0x1eb8, .exit = 0x2d98, .test = 0x1f10, .bottom = 0x2650, .ray = {47, 38, 39, 40, 31, 35, 36},
         .view = 0x1a60, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x28b8), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2938, .j = 0x2b7c, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2},
         .group = g0},
    Site{.entry = 0x2f88, .exit = 0x3e58, .test = 0x2fe0, .bottom = 0x3728, .ray = {49, 50, 47, 28, 31, 35, 36},
         .view = 0x1a60, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x3990), .outputs = n3,
         .body = Body{.c = 0x3a10, .j = 0x3c44, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l2, .scalars = n5},
         .group = g1},
    Site{.entry = 0x3f48, .exit = 0x4e88, .test = 0x3fa0, .bottom = 0x46f8, .ray = {47, 38, 39, 40, 31, 35, 36},
         .view = 0x1a58, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 48, .mask = 0xa0, .tmin = Tmin::reg_at(42, 0x49c4), .outputs = n0, .loads = l3,
         .body = Body{.c = 0x4a30, .j = 0x4c74, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l4, .scalars = n7},
         .group = g2},
    Site{.entry = 0x5cf8, .exit = 0x6bf0, .test = 0x5d50, .bottom = 0x64a4, .ray = {47, 38, 39, 40, 31, 35, 36},
         .view = 0x1a60, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x6708), .outputs = n0, .loads = l5,
         .body = Body{.c = 0x6788, .j = 0x69cc, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l6, .scalars = n8},
         .group = g3},
    Site{.entry = 0x6de0, .exit = 0x7cb0, .test = 0x6e38, .bottom = 0x7584, .ray = {49, 50, 47, 28, 31, 35, 36},
         .view = 0x1a60, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x77e8), .outputs = n3,
         .body = Body{.c = 0x7868, .j = 0x7a9c, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l7, .scalars = n9},
         .group = g4},
    Site{.entry = 0x7da0, .exit = 0x8cf0, .test = 0x7df8, .bottom = 0x8564, .ray = {47, 38, 39, 40, 31, 35, 36},
         .view = 0x1a58, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 48, .mask = 0xa0, .tmin = Tmin::reg_at(42, 0x882c), .outputs = n0, .loads = l8,
         .body = Body{.c = 0x8898, .j = 0x8adc, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l9, .scalars = n2},
         .group = g5},
    Site{.entry = 0xb0d0, .exit = 0xbfa0, .test = 0xb128, .bottom = 0xb864, .ray = {49, 40, 41, 42, 32, 33, 38},
         .view = 0x1a60, .roots = a6, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(50, 0xbac8), .outputs = n10, .loads = l10,
         .body = Body{.c = 0xbb50, .j = 0xbd8c, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n11, .loads = l11, .scalars = n12},
         .group = g6},
    Site{.entry = 0xc190, .exit = 0xd020, .test = 0xc1e8, .bottom = 0xc924, .ray = {52, 49, 30, 29, 32, 33, 38},
         .view = 0x1a60, .roots = a7, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(50, 0xcb88), .outputs = n13,
         .body = Body{.c = 0xcbe8, .j = 0xce1c, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n14, .loads = l12, .scalars = n15},
         .group = g7},
    Site{.entry = 0xd110, .exit = 0xe010, .test = 0xd168, .bottom = 0xd8bc, .ray = {49, 40, 41, 42, 32, 33, 38},
         .view = 0x1a58, .roots = a8, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 29, .mask = 0xa0, .tmin = Tmin::reg_at(45, 0xdb84), .outputs = n16, .loads = l13,
         .body = Body{.c = 0xdbc8, .j = 0xde0c, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n17, .loads = l14, .scalars = n18},
         .group = g8},
    Site{.entry = 0xede8, .exit = 0xfca0, .test = 0xee40, .bottom = 0xf558, .ray = {49, 40, 41, 42, 32, 33, 38},
         .view = 0x1a60, .roots = a9, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(50, 0xf7c8), .outputs = n10, .loads = l15,
         .body = Body{.c = 0xf850, .j = 0xfa8c, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n11, .loads = l16, .scalars = n19},
         .group = g9},
    Site{.entry = 0xfe90, .exit = 0x10d00, .test = 0xfee8, .bottom = 0x105f8, .ray = {51, 49, 30, 29, 32, 33, 38},
         .view = 0x1a60, .roots = a10, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(50, 0x10868), .outputs = n20,
         .body = Body{.c = 0x108c8, .j = 0x10afc, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n14, .loads = l17, .scalars = n21},
         .group = g10},
    Site{.entry = 0x10de8, .exit = 0x11cc8, .test = 0x10e40, .bottom = 0x11560, .ray = {49, 40, 41, 42, 32, 33, 38},
         .view = 0x1a58, .roots = a11, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 29, .mask = 0xa0, .tmin = Tmin::reg_at(45, 0x11834), .outputs = n16, .loads = l18,
         .body = Body{.c = 0x11878, .j = 0x11abc, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n17, .loads = l19, .scalars = n22},
         .group = g11},
    Site{.entry = 0x14b08, .exit = 0x159e8, .test = 0x14b60, .bottom = 0x152a0, .ray = {47, 38, 39, 40, 31, 35, 36},
         .view = 0x146b0, .roots = a12, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x15508), .outputs = n0, .loads = l20,
         .body = Body{.c = 0x15588, .j = 0x157cc, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l21, .scalars = n2},
         .group = g12},
    Site{.entry = 0x15bd8, .exit = 0x16aa0, .test = 0x15c30, .bottom = 0x16370, .ray = {49, 50, 47, 28, 31, 35, 36},
         .view = 0x146b0, .roots = a13, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x165d8), .outputs = n3,
         .body = Body{.c = 0x16658, .j = 0x1688c, .decision = 75, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n23, .loads = l22, .scalars = n5},
         .group = g13},
    Site{.entry = 0x16b90, .exit = 0x17ad0, .test = 0x16be8, .bottom = 0x17340, .ray = {47, 38, 39, 40, 31, 35, 36},
         .view = 0x146a8, .roots = a14, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 48, .mask = 0xa0, .tmin = Tmin::reg_at(42, 0x1760c), .outputs = n0, .loads = l23,
         .body = Body{.c = 0x17678, .j = 0x178bc, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l24, .scalars = n7},
         .group = g14},
    Site{.entry = 0x18940, .exit = 0x19820, .test = 0x18998, .bottom = 0x190dc, .ray = {47, 38, 39, 40, 31, 35, 36},
         .view = 0x146b0, .roots = a15, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x19340), .outputs = n0, .loads = l25,
         .body = Body{.c = 0x193c0, .j = 0x19604, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l26, .scalars = n8},
         .group = g15},
    Site{.entry = 0x19a10, .exit = 0x1a8d8, .test = 0x19a68, .bottom = 0x1a1ac, .ray = {50, 49, 47, 28, 31, 35, 36},
         .view = 0x146b0, .roots = a16, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x1a410), .outputs = n24,
         .body = Body{.c = 0x1a490, .j = 0x1a6c4, .decision = 75, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n23, .loads = l27, .scalars = n9},
         .group = g16},
    Site{.entry = 0x1a9c8, .exit = 0x1b908, .test = 0x1aa20, .bottom = 0x1b17c, .ray = {47, 38, 39, 40, 31, 35, 36},
         .view = 0x146a8, .roots = a17, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 48, .mask = 0xa0, .tmin = Tmin::reg_at(42, 0x1b444), .outputs = n0, .loads = l28,
         .body = Body{.c = 0x1b4b0, .j = 0x1b6f4, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l29, .scalars = n2},
         .group = g17},
    Site{.entry = 0x1dcd8, .exit = 0x1eba8, .test = 0x1dd30, .bottom = 0x1e46c, .ray = {49, 40, 41, 42, 32, 33, 38},
         .view = 0x146b0, .roots = a18, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(50, 0x1e6d0), .outputs = n10, .loads = l30,
         .body = Body{.c = 0x1e758, .j = 0x1e994, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n11, .loads = l31, .scalars = n25},
         .group = g18},
    Site{.entry = 0x1ed98, .exit = 0x1fc28, .test = 0x1edf0, .bottom = 0x1f52c, .ray = {29, 51, 49, 30, 32, 33, 38},
         .view = 0x146b0, .roots = a19, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(50, 0x1f790), .outputs = n26,
         .body = Body{.c = 0x1f7f0, .j = 0x1fa24, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n14, .loads = l32, .scalars = n27},
         .group = g19},
    Site{.entry = 0x1fd18, .exit = 0x20c18, .test = 0x1fd70, .bottom = 0x204c4, .ray = {49, 40, 41, 42, 32, 33, 38},
         .view = 0x146a8, .roots = a20, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 29, .mask = 0xa0, .tmin = Tmin::reg_at(45, 0x2078c), .outputs = n16, .loads = l33,
         .body = Body{.c = 0x207d0, .j = 0x20a14, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n17, .loads = l34, .scalars = n18},
         .group = g20},
    Site{.entry = 0x219e0, .exit = 0x22888, .test = 0x21a38, .bottom = 0x22140, .ray = {49, 40, 41, 42, 32, 33, 38},
         .view = 0x146b0, .roots = a21, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(50, 0x223b0), .outputs = n10, .loads = l35,
         .body = Body{.c = 0x22438, .j = 0x22674, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n11, .loads = l36, .scalars = n19},
         .group = g21},
    Site{.entry = 0x22a78, .exit = 0x238e8, .test = 0x22ad0, .bottom = 0x231e0, .ray = {52, 49, 30, 29, 32, 33, 38},
         .view = 0x146b0, .roots = a22, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(50, 0x23450), .outputs = n13,
         .body = Body{.c = 0x234b0, .j = 0x236e4, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n14, .loads = l37, .scalars = n28},
         .group = g22},
    Site{.entry = 0x239d0, .exit = 0x248a8, .test = 0x23a28, .bottom = 0x24148, .ray = {49, 40, 41, 42, 32, 33, 38},
         .view = 0x146a8, .roots = a23, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 29, .mask = 0xa0, .tmin = Tmin::reg_at(45, 0x2441c), .outputs = n16, .loads = l38,
         .body = Body{.c = 0x24460, .j = 0x246a4, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n17, .loads = l39, .scalars = n29},
         .group = g23},
    Site{.entry = 0x27658, .exit = 0x28538, .test = 0x276b0, .bottom = 0x27df0, .ray = {36, 27, 28, 29, 24, 25, 21},
         .view = 0x271fc, .roots = a24, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(37, 0x28058), .outputs = n30, .loads = l40,
         .body = Body{.c = 0x280d8, .j = 0x2831c, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n31, .loads = l41, .scalars = n32},
         .group = g24},
    Site{.entry = 0x28728, .exit = 0x295f0, .test = 0x28780, .bottom = 0x28ec0, .ray = {38, 39, 36, 13, 24, 25, 21},
         .view = 0x271fc, .roots = a25, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(37, 0x29128), .outputs = n33,
         .body = Body{.c = 0x291a8, .j = 0x293dc, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n34, .loads = l42, .scalars = n35},
         .group = g25},
    Site{.entry = 0x296e0, .exit = 0x2a620, .test = 0x29738, .bottom = 0x29e90, .ray = {36, 27, 28, 29, 24, 25, 21},
         .view = 0x271f4, .roots = a26, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 37, .mask = 0xa0, .tmin = Tmin::reg_at(31, 0x2a15c), .outputs = n30, .loads = l43,
         .body = Body{.c = 0x2a1c8, .j = 0x2a40c, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n36, .loads = l44, .scalars = n8},
         .group = g26},
    Site{.entry = 0x2b480, .exit = 0x2c360, .test = 0x2b4d8, .bottom = 0x2bc1c, .ray = {36, 27, 28, 29, 24, 25, 21},
         .view = 0x271fc, .roots = a27, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(37, 0x2be80), .outputs = n30, .loads = l45,
         .body = Body{.c = 0x2bf00, .j = 0x2c144, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n31, .loads = l46, .scalars = n37},
         .group = g27},
    Site{.entry = 0x2c550, .exit = 0x2d418, .test = 0x2c5a8, .bottom = 0x2ccec, .ray = {39, 38, 36, 13, 24, 25, 21},
         .view = 0x271fc, .roots = a28, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(37, 0x2cf50), .outputs = n38,
         .body = Body{.c = 0x2cfd0, .j = 0x2d204, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n34, .loads = l47, .scalars = n2},
         .group = g28},
    Site{.entry = 0x2d508, .exit = 0x2e448, .test = 0x2d560, .bottom = 0x2dcbc, .ray = {36, 27, 28, 29, 24, 25, 21},
         .view = 0x271f4, .roots = a29, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 37, .mask = 0xa0, .tmin = Tmin::reg_at(31, 0x2df84), .outputs = n30, .loads = l48,
         .body = Body{.c = 0x2dff0, .j = 0x2e234, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n36, .loads = l49, .scalars = n32},
         .group = g29},
    Site{.entry = 0x30810, .exit = 0x316c0, .test = 0x30868, .bottom = 0x30f78, .ray = {34, 20, 22, 27, 10, 8, 9},
         .view = 0x271fc, .roots = a30, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0x311e8), .outputs = n39, .loads = l50,
         .body = Body{.c = 0x31270, .j = 0x314ac, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n40, .loads = l51, .scalars = n41},
         .group = g30},
    Site{.entry = 0x318b0, .exit = 0x32740, .test = 0x31908, .bottom = 0x32044, .ray = {36, 34, 14, 6, 10, 8, 9},
         .view = 0x271fc, .roots = a31, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0x322a8), .outputs = n42,
         .body = Body{.c = 0x32308, .j = 0x3253c, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n43, .loads = l52, .scalars = n44},
         .group = g31},
    Site{.entry = 0x32830, .exit = 0x33730, .test = 0x32888, .bottom = 0x32fdc, .ray = {34, 20, 22, 27, 10, 8, 9},
         .view = 0x271f4, .roots = a32, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 14, .mask = 0xa0, .tmin = Tmin::reg_at(30, 0x332a4), .outputs = n45, .loads = l53,
         .body = Body{.c = 0x332e8, .j = 0x3352c, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n46, .loads = l54, .scalars = n47},
         .group = g32},
    Site{.entry = 0x344f8, .exit = 0x353a8, .test = 0x34550, .bottom = 0x34c60, .ray = {34, 20, 22, 27, 10, 8, 9},
         .view = 0x271fc, .roots = a33, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0x34ed0), .outputs = n39, .loads = l55,
         .body = Body{.c = 0x34f58, .j = 0x35194, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n40, .loads = l56, .scalars = n48},
         .group = g33},
    Site{.entry = 0x35598, .exit = 0x36400, .test = 0x355f0, .bottom = 0x35cf8, .ray = {36, 34, 14, 6, 10, 8, 9},
         .view = 0x271fc, .roots = a34, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0x35f68), .outputs = n42,
         .body = Body{.c = 0x35fc8, .j = 0x361fc, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n43, .loads = l57, .scalars = n49},
         .group = g34},
    Site{.entry = 0x364e8, .exit = 0x373b0, .test = 0x36540, .bottom = 0x36c50, .ray = {34, 20, 22, 27, 10, 8, 9},
         .view = 0x271f4, .roots = a35, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 14, .mask = 0xa0, .tmin = Tmin::reg_at(30, 0x36f24), .outputs = n45, .loads = l58,
         .body = Body{.c = 0x36f68, .j = 0x371ac, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n46, .loads = l59, .scalars = n50},
         .group = g35},
};
}  // namespace p_1250dc06

// 2 walks (32-bit node tests), each with a candidate body.
namespace p_17829ac7 {
constexpr size_t a0[] = {0x88c};
constexpr Named n0[] = {{28, M::Hit}, {29, M::Instance}, {30, M::CommittedTOrEntry}, {31, M::Zero}};
constexpr Load l0[] = {{0x1830, F::Contribution}, {0x1850, F::Base}, {0x187c, F::Geometry}};
constexpr Named n1[] = {{48, M::T}, {33, M::Hit}};
constexpr Load l1[] = {{0x140c, F::Contribution}, {0x1444, F::Base}, {0x1474, F::Geometry}, {0x150c, F::InstanceId}};
constexpr Named n2[] = {{12, M::Offset}, {13, M::Offset}, {94, M::Instance}};
constexpr size_t a1[] = {0x1a28};
constexpr Named n3[] = {{28, M::Hit}, {26, M::CommittedTOrEntry}, {30, M::Zero}};
constexpr Named n4[] = {{47, M::T}, {32, M::Hit}};
constexpr Load l2[] = {{0x2534, F::Contribution}, {0x256c, F::Base}, {0x259c, F::Geometry}, {0x2634, F::InstanceId}};
constexpr Named n5[] = {{12, M::Offset}, {13, M::Offset}, {81, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x970, .exit = 0x17d8, .test = 0x9d4, .bottom = 0x1110, .ray = {30, 19, 20, 21, 17, 18, 22},
         .view = 0x7ec, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xa0, .tmin = Tmin::reg_at(25, 0x1380), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x13d8, .j = 0x15dc, .decision = 46, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x1a98, .exit = 0x28f0, .test = 0x1afc, .bottom = 0x2238, .ray = {26, 19, 20, 21, 17, 18, 22},
         .view = 0x19c4, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xa0, .tmin = Tmin::reg_at(24, 0x24a8), .outputs = n3,
         .body = Body{.c = 0x2500, .j = 0x2704, .decision = 45, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l2, .scalars = n5}},
};
}  // namespace p_17829ac7

// 6 walks (32-bit node tests), each with a candidate body.
namespace p_221925bf {
constexpr size_t a0[] = {0x1ea0};
constexpr Named n0[] = {
    {47, M::Hit}, {50, M::Instance}, {45, M::CommittedTOrEntry}, {46, M::BaryI}, {44, M::BaryJ}, {51, M::Zero},
};
constexpr Load l0[] = {
    {0x2e8c, F::Contribution}, {0x2eb8, F::Base}, {0x2ee8, F::Geometry}, {0x2f1c, F::Base}, {0x2f64, F::Primitive},
};
constexpr Named n1[] = {{74, M::T}, {60, M::Hit}};
constexpr Load l1[] = {{0x2a0c, F::Contribution}, {0x2a44, F::Base}, {0x2a74, F::Geometry}, {0x2b08, F::InstanceId}};
constexpr Named n2[] = {{36, M::Offset}, {37, M::Offset}, {78, M::Instance}};
constexpr size_t a1[] = {0x3b7c};
constexpr Load l2[] = {
    {0x4b9c, F::Contribution}, {0x4bc8, F::Base}, {0x4bf8, F::Geometry}, {0x4c2c, F::Base}, {0x4c74, F::Primitive},
};
constexpr Load l3[] = {{0x46f4, F::Contribution}, {0x472c, F::Base}, {0x475c, F::Geometry}, {0x4820, F::InstanceId}};
constexpr Named n3[] = {{24, M::Offset}, {25, M::Offset}, {41, M::Instance}};
constexpr size_t a2[] = {0xb2f4};
constexpr Load l4[] = {
    {0xc2bc, F::Contribution}, {0xc2e8, F::Base}, {0xc318, F::Geometry}, {0xc34c, F::Base}, {0xc394, F::Primitive},
};
constexpr Load l5[] = {{0xbe3c, F::Contribution}, {0xbe74, F::Base}, {0xbea4, F::Geometry}, {0xbf38, F::InstanceId}};
constexpr Named n4[] = {{40, M::Offset}, {41, M::Offset}, {69, M::Instance}};
constexpr size_t a3[] = {0xcfac};
constexpr Load l6[] = {
    {0xdfbc, F::Contribution}, {0xdfe8, F::Base}, {0xe018, F::Geometry}, {0xe04c, F::Base}, {0xe094, F::Primitive},
};
constexpr Load l7[] = {{0xdb14, F::Contribution}, {0xdb4c, F::Base}, {0xdb7c, F::Geometry}, {0xdc40, F::InstanceId}};
constexpr size_t a4[] = {0x14730};
constexpr Named n5[] = {
    {36, M::Hit}, {39, M::Instance}, {34, M::CommittedTOrEntry}, {35, M::BaryI}, {33, M::BaryJ}, {40, M::Zero},
};
constexpr Load l8[] = {
    {0x15744, F::Contribution}, {0x15770, F::Base}, {0x157a0, F::Geometry}, {0x157d4, F::Base},
    {0x1581c, F::Primitive},
};
constexpr Named n6[] = {{63, M::T}, {49, M::Hit}};
constexpr Load l9[] = {
    {0x1529c, F::Contribution}, {0x152d4, F::Base}, {0x15304, F::Geometry}, {0x153c8, F::InstanceId},
};
constexpr Named n7[] = {{24, M::Offset}, {25, M::Offset}, {46, M::Instance}};
constexpr size_t a5[] = {0x1645c};
constexpr Named n8[] = {
    {36, M::Hit}, {39, M::Instance}, {33, M::CommittedTOrEntry}, {35, M::BaryI}, {34, M::BaryJ}, {40, M::Zero},
};
constexpr Load l10[] = {
    {0x1743c, F::Contribution}, {0x17468, F::Base}, {0x17498, F::Geometry}, {0x174cc, F::Base},
    {0x17514, F::Primitive},
};
constexpr Load l11[] = {
    {0x16fbc, F::Contribution}, {0x16ff4, F::Base}, {0x17024, F::Geometry}, {0x170b8, F::InstanceId},
};
constexpr Named n9[] = {{36, M::Offset}, {37, M::Offset}, {66, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x1f20, .exit = 0x2df8, .test = 0x1f78, .bottom = 0x26cc, .ray = {45, 43, 52, 53, 42, 40, 41},
         .view = 0x1de8, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 49, .mask = 0xa0, .tmin = Tmin::reg_at(48, 0x2994), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x29d8, .j = 0x2bec, .decision = 78, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x3bf8, .exit = 0x4b08, .test = 0x3c50, .bottom = 0x43b4, .ray = {45, 43, 52, 53, 42, 40, 41},
         .view = 0x3ac4, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 49, .mask = 0xa0, .tmin = Tmin::reg_at(48, 0x467c), .outputs = n0, .loads = l2,
         .body = Body{.c = 0x46c0, .j = 0x48fc, .decision = 78, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l3, .scalars = n3}},
    Site{.entry = 0xb378, .exit = 0xc228, .test = 0xb3d0, .bottom = 0xbaf0, .ray = {45, 42, 52, 53, 40, 41, 43},
         .view = 0xb23c, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 49, .mask = 0xa0, .tmin = Tmin::reg_at(48, 0xbdc4), .outputs = n0, .loads = l4,
         .body = Body{.c = 0xbe08, .j = 0xc01c, .decision = 78, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l5, .scalars = n4}},
    Site{.entry = 0xd028, .exit = 0xdf28, .test = 0xd080, .bottom = 0xd7d4, .ray = {45, 42, 52, 53, 40, 41, 43},
         .view = 0xcef4, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 49, .mask = 0xa0, .tmin = Tmin::reg_at(48, 0xda9c), .outputs = n0, .loads = l6,
         .body = Body{.c = 0xdae0, .j = 0xdd1c, .decision = 78, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l7, .scalars = n3}},
    Site{.entry = 0x147b0, .exit = 0x156b0, .test = 0x14808, .bottom = 0x14f5c, .ray = {34, 32, 41, 42, 29, 30, 31},
         .view = 0x14678, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 38, .mask = 0xa0, .tmin = Tmin::reg_at(37, 0x15224), .outputs = n5, .loads = l8,
         .body = Body{.c = 0x15268, .j = 0x154a4, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l9, .scalars = n7}},
    Site{.entry = 0x164d0, .exit = 0x173a8, .test = 0x16528, .bottom = 0x16c7c, .ray = {33, 32, 41, 42, 29, 30, 31},
         .view = 0x1639c, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 38, .mask = 0xa0, .tmin = Tmin::reg_at(37, 0x16f44), .outputs = n8, .loads = l10,
         .body = Body{.c = 0x16f88, .j = 0x1719c, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l11, .scalars = n9}},
};
}  // namespace p_221925bf

// 6 walks (32-bit node tests), each with a candidate body.
namespace p_22f3f0f7 {
constexpr size_t a0[] = {0x1dec};
constexpr Named n0[] = {
    {39, M::Hit}, {42, M::Instance}, {37, M::CommittedTOrEntry}, {38, M::BaryI}, {36, M::BaryJ}, {43, M::Zero},
};
constexpr Load l0[] = {
    {0x2dd4, F::Contribution}, {0x2e00, F::Base}, {0x2e30, F::Geometry}, {0x2e60, F::Base}, {0x2eac, F::Primitive},
};
constexpr Named n1[] = {{66, M::T}, {52, M::Hit}};
constexpr Load l1[] = {{0x2954, F::Contribution}, {0x298c, F::Base}, {0x29bc, F::Geometry}, {0x2a50, F::InstanceId}};
constexpr Named n2[] = {{44, M::Offset}, {45, M::Offset}, {79, M::Instance}};
constexpr size_t a1[] = {0x3ac4};
constexpr Named n3[] = {
    {39, M::Hit}, {42, M::Instance}, {36, M::CommittedTOrEntry}, {38, M::BaryI}, {37, M::BaryJ}, {43, M::Zero},
};
constexpr Load l2[] = {
    {0x4ad4, F::Contribution}, {0x4b00, F::Base}, {0x4b30, F::Geometry}, {0x4b60, F::Base}, {0x4bac, F::Primitive},
};
constexpr Load l3[] = {{0x462c, F::Contribution}, {0x4664, F::Base}, {0x4694, F::Geometry}, {0x4758, F::InstanceId}};
constexpr Named n4[] = {{24, M::Offset}, {25, M::Offset}, {49, M::Instance}};
constexpr size_t a2[] = {0x90b4};
constexpr Named n5[] = {
    {39, M::Hit}, {42, M::Instance}, {38, M::CommittedTOrEntry}, {37, M::BaryI}, {36, M::BaryJ}, {43, M::Zero},
};
constexpr Load l4[] = {
    {0xa09c, F::Contribution}, {0xa0c8, F::Base}, {0xa0f8, F::Geometry}, {0xa128, F::Base}, {0xa174, F::Primitive},
};
constexpr Load l5[] = {{0x9c1c, F::Contribution}, {0x9c54, F::Base}, {0x9c84, F::Geometry}, {0x9d18, F::InstanceId}};
constexpr Named n6[] = {{44, M::Offset}, {45, M::Offset}, {78, M::Instance}};
constexpr size_t a3[] = {0xad7c};
constexpr Load l6[] = {
    {0xbd8c, F::Contribution}, {0xbdb8, F::Base}, {0xbde8, F::Geometry}, {0xbe18, F::Base}, {0xbe64, F::Primitive},
};
constexpr Load l7[] = {{0xb8e4, F::Contribution}, {0xb91c, F::Base}, {0xb94c, F::Geometry}, {0xba10, F::InstanceId}};
constexpr size_t a4[] = {0x102c4};
constexpr Named n7[] = {
    {28, M::Hit}, {31, M::Instance}, {25, M::CommittedTOrEntry}, {27, M::BaryI}, {26, M::BaryJ}, {32, M::Zero},
};
constexpr Load l8[] = {
    {0x1127c, F::Contribution}, {0x112a8, F::Base}, {0x112d8, F::Geometry}, {0x11308, F::Base},
    {0x11354, F::Primitive},
};
constexpr Named n8[] = {{55, M::T}, {41, M::Hit}};
constexpr Load l9[] = {
    {0x10dfc, F::Contribution}, {0x10e34, F::Base}, {0x10e64, F::Geometry}, {0x10ef8, F::InstanceId},
};
constexpr Named n9[] = {{52, M::Offset}, {53, M::Offset}, {78, M::Instance}};
constexpr size_t a5[] = {0x11f4c};
constexpr Named n10[] = {
    {28, M::Hit}, {31, M::Instance}, {26, M::CommittedTOrEntry}, {27, M::BaryI}, {25, M::BaryJ}, {32, M::Zero},
};
constexpr Load l10[] = {
    {0x12f14, F::Contribution}, {0x12f40, F::Base}, {0x12f70, F::Geometry}, {0x12fa0, F::Base},
    {0x12fec, F::Primitive},
};
constexpr Load l11[] = {
    {0x12a9c, F::Contribution}, {0x12ad4, F::Base}, {0x12b04, F::Geometry}, {0x12b98, F::InstanceId},
};
constexpr Named n11[] = {{52, M::Offset}, {53, M::Offset}, {73, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x1e68, .exit = 0x2d40, .test = 0x1ec0, .bottom = 0x2614, .ray = {37, 35, 44, 45, 31, 32, 33},
         .view = 0x1d34, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 41, .mask = 0xa0, .tmin = Tmin::reg_at(40, 0x28dc), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2920, .j = 0x2b34, .decision = 70, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x3b30, .exit = 0x4a40, .test = 0x3b88, .bottom = 0x42ec, .ray = {36, 35, 44, 45, 31, 32, 33},
         .view = 0x39fc, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 41, .mask = 0xa0, .tmin = Tmin::reg_at(40, 0x45b4), .outputs = n3, .loads = l2,
         .body = Body{.c = 0x45f8, .j = 0x4834, .decision = 70, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l3, .scalars = n4}},
    Site{.entry = 0x9130, .exit = 0xa008, .test = 0x9188, .bottom = 0x98dc, .ray = {38, 35, 44, 45, 31, 32, 33},
         .view = 0x8ffc, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 41, .mask = 0xa0, .tmin = Tmin::reg_at(40, 0x9ba4), .outputs = n5, .loads = l4,
         .body = Body{.c = 0x9be8, .j = 0x9dfc, .decision = 70, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l5, .scalars = n6}},
    Site{.entry = 0xadf8, .exit = 0xbcf8, .test = 0xae50, .bottom = 0xb5a4, .ray = {37, 35, 44, 45, 31, 32, 33},
         .view = 0xacc4, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 41, .mask = 0xa0, .tmin = Tmin::reg_at(40, 0xb86c), .outputs = n0, .loads = l6,
         .body = Body{.c = 0xb8b0, .j = 0xbaec, .decision = 70, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l7, .scalars = n4}},
    Site{.entry = 0x10338, .exit = 0x111e8, .test = 0x10390, .bottom = 0x10ab0, .ray = {25, 24, 33, 34, 20, 21, 22},
         .view = 0x101fc, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 30, .mask = 0xa0, .tmin = Tmin::reg_at(29, 0x10d84), .outputs = n7, .loads = l8,
         .body = Body{.c = 0x10dc8, .j = 0x10fdc, .decision = 59, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n8, .loads = l9, .scalars = n9}},
    Site{.entry = 0x11fd8, .exit = 0x12e80, .test = 0x12030, .bottom = 0x12750, .ray = {26, 24, 33, 34, 20, 21, 22},
         .view = 0x11e94, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 30, .mask = 0xa0, .tmin = Tmin::reg_at(29, 0x12a24), .outputs = n10, .loads = l10,
         .body = Body{.c = 0x12a68, .j = 0x12c74, .decision = 59, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n8, .loads = l11, .scalars = n11}},
};
}  // namespace p_22f3f0f7

// 5 walks (32-bit node tests), each with a candidate body.
namespace p_306e8053 {
constexpr size_t a0[] = {0x7f0};
constexpr Named n0[] = {
    {30, M::Hit}, {31, M::Instance}, {28, M::CommittedTOrEntry}, {17, M::HitKind}, {27, M::BaryI}, {29, M::BaryJ},
    {18, M::Zero},
};
constexpr Load l0[] = {
    {0x172c, F::Contribution}, {0x1758, F::Base}, {0x178c, F::Geometry}, {0x17d4, F::Base}, {0x1808, F::Geometry},
    {0x1850, F::InstanceIndex}, {0x1884, F::Base}, {0x18c4, F::Primitive},
};
constexpr Named n1[] = {{50, M::T}, {26, M::Hit}};
constexpr Load l1[] = {{0x12d0, F::Contribution}, {0x1304, F::Base}, {0x1334, F::Geometry}, {0x13dc, F::InstanceId}};
constexpr Named n2[] = {{1, M::Offset}, {40, M::Offset}, {41, M::Offset}, {63, M::Instance}};
constexpr size_t a1[] = {0x1b20};
constexpr Named n3[] = {
    {33, M::Hit}, {35, M::Instance}, {37, M::CommittedTOrEntry}, {29, M::HitKind}, {31, M::BaryI}, {34, M::BaryJ},
    {22, M::Zero},
};
constexpr Load l2[] = {
    {0x3a68, F::Contribution}, {0x3a94, F::Base}, {0x3ac8, F::Geometry}, {0x3b10, F::Base}, {0x3b44, F::Geometry},
    {0x3b90, F::InstanceIndex}, {0x3bc4, F::Base}, {0x3c04, F::Primitive},
};
constexpr Named n4[] = {{54, M::T}, {36, M::Hit}};
constexpr Load l3[] = {
    {0x25d0, F::Contribution}, {0x2604, F::Base}, {0x2634, F::Geometry}, {0x26d8, F::InstanceId}, {0x2768, F::Base},
    {0x27b0, F::Primitive}, {0x282c, F::InstanceId},
};
constexpr Named n5[] = {{1, M::Offset}, {22, M::Offset}, {23, M::Offset}, {62, M::Instance}};
constexpr uint8_t g0[] = {2};
constexpr size_t a2[] = {0x2b6c};
constexpr Named n6[] = {
    {33, M::Hit}, {35, M::Instance}, {25, M::CommittedTOrEntry}, {29, M::HitKind}, {31, M::BaryI}, {34, M::BaryJ},
    {22, M::Zero},
};
constexpr Named n7[] = {{54, M::T}, {39, M::Hit}};
constexpr Load l4[] = {{0x3600, F::Contribution}, {0x3634, F::Base}, {0x3664, F::Geometry}, {0x3744, F::InstanceId}};
constexpr Named n8[] = {{29, M::Offset}, {22, M::Offset}, {23, M::Offset}, {61, M::Instance}};
constexpr uint8_t g1[] = {1};
constexpr size_t a3[] = {0x3cb4};
constexpr Named n9[] = {{35, M::Hit}, {16, M::CommittedTOrEntry}, {34, M::Zero}};
constexpr Named n10[] = {{52, M::T}, {53, M::Facing}, {37, M::Hit}};
constexpr Named n11[] = {{32, M::Zero}};
constexpr size_t a4[] = {0x4a2c};
constexpr Named n12[] = {{32, M::Hit}, {28, M::CommittedTOrEntry}, {37, M::Zero}};
constexpr Named n13[] = {{54, M::T}, {55, M::Facing}, {39, M::Hit}};
constexpr Named n14[] = {{24, M::Zero}};
constexpr Site sites[] = {
    Site{.entry = 0x8a8, .exit = 0x1680, .test = 0x900, .bottom = 0xfc0, .ray = {28, 22, 23, 24, 7, 8, 9},
         .view = 0x600, .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f),
         .outputs = n0, .loads = l0,
         .body = Body{.c = 0x12a0, .j = 0x1464, .decision = 54, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x1ba8, .exit = 0x2ac0, .test = 0x1c00, .bottom = 0x22c0, .ray = {37, 18, 19, 20, 7, 8, 9},
         .view = 0x1aa0, .roots = a1, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f),
         .outputs = n3, .loads = l2,
         .body = Body{.c = 0x25a0, .j = 0x288c, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l3, .scalars = n5},
         .group = g0},
    Site{.entry = 0x2be8, .exit = 0x39a0, .test = 0x2c40, .bottom = 0x32f0, .ray = {25, 18, 19, 20, 7, 8, 9},
         .view = 0x600, .roots = a2, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f),
         .outputs = n6,
         .body = Body{.c = 0x35d0, .j = 0x378c, .decision = 57, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l4, .scalars = n8},
         .group = g1},
    Site{.entry = 0x3d38, .exit = 0x4908, .test = 0x3d90, .bottom = 0x4440, .ray = {16, 10, 12, 13, 7, 8, 9},
         .view = 0x3c4c, .roots = a3, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f),
         .outputs = n9,
         .body = Body{.c = 0x46f0, .j = 0x4720, .decision = 50, .commit = {Commit::Ne, 0xfeu}, .candidates = n10, .scalars = n11}},
    Site{.entry = 0x4ab0, .exit = 0x5680, .test = 0x4b08, .bottom = 0x51b8, .ray = {28, 10, 12, 13, 7, 8, 9},
         .view = 0x3c4c, .roots = a4, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f),
         .outputs = n12,
         .body = Body{.c = 0x5468, .j = 0x5498, .decision = 52, .commit = {Commit::Ne, 0xfeu}, .candidates = n13, .scalars = n14}},
};
}  // namespace p_306e8053

// 1 walk (32-bit node tests).
namespace p_32ed072b {
constexpr size_t a0[] = {0xc4};
constexpr Named n0[] = {{7, M::Hit}, {14, M::Zero}, {4, M::CommittedTOrEntry}};
constexpr Site sites[] = {
    Site{.entry = 0x170, .exit = 0xcc8, .test = 0x1c8, .bottom = 0x880, .ray = {4, 1, 2, 3, 6, 9, 11}, .view = 0x74,
         .roots = a0, .flags = FORCE_OPAQUE | CULL_BACK_FACING_TRIANGLES, .mask = 0xd5, .tmin = Tmin::constant(0.0f),
         .outputs = n0},
};
}  // namespace p_32ed072b

// 8 walks (64-bit node tests), each with a candidate body.
namespace p_3592426e {
constexpr size_t a0[] = {0x8d8};
constexpr Named n0[] = {
    {22, M::Hit}, {21, M::Instance}, {20, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {44, M::Zero},
};
constexpr Load l0[] = {
    {0x19ec, F::Contribution}, {0x1a18, F::Base}, {0x1a48, F::Geometry}, {0x1a90, F::Base}, {0x1ac0, F::Geometry},
    {0x1b08, F::InstanceIndex}, {0x1b3c, F::Base}, {0x1b80, F::Primitive},
};
constexpr Named n1[] = {{42, M::T}, {53, M::HitKind}, {10, M::Hit}, {27, M::Instance}};
constexpr Load l1[] = {
    {0x14cc, F::Contribution}, {0x14f8, F::Base}, {0x1528, F::Geometry}, {0x162c, F::InstanceId}, {0x16ac, F::Base},
    {0x16f8, F::Primitive}, {0x1764, F::InstanceId},
};
constexpr size_t a1[] = {0xb38};
constexpr Named n2[] = {
    {11, M::Hit}, {16, M::Instance}, {20, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {40, M::Zero},
};
constexpr Load l2[] = {
    {0x2684, F::Contribution}, {0x26b0, F::Base}, {0x26e0, F::Geometry}, {0x2728, F::Base}, {0x2758, F::Geometry},
    {0x27a0, F::InstanceIndex}, {0x27d0, F::Base}, {0x2814, F::Primitive},
};
constexpr Named n3[] = {{38, M::T}, {49, M::HitKind}, {19, M::Hit}, {22, M::Instance}};
constexpr Load l3[] = {{0x2284, F::Contribution}, {0x22b0, F::Base}, {0x22e0, F::Geometry}, {0x23e4, F::InstanceId}};
constexpr size_t a2[] = {0x2ab4};
constexpr Named n4[] = {
    {20, M::Hit}, {21, M::Instance}, {17, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {46, M::Zero},
};
constexpr Load l4[] = {
    {0x35b4, F::Contribution}, {0x35e0, F::Base}, {0x3610, F::Geometry}, {0x3658, F::Base}, {0x3688, F::Geometry},
    {0x36cc, F::InstanceIndex}, {0x36f8, F::Base}, {0x3744, F::Primitive},
};
constexpr Named n5[] = {{44, M::T}, {55, M::HitKind}, {23, M::Hit}, {26, M::Instance}};
constexpr Load l5[] = {{0x31b4, F::Contribution}, {0x31e0, F::Base}, {0x3210, F::Geometry}, {0x3314, F::InstanceId}};
constexpr size_t a3[] = {0x39a8};
constexpr Named n6[] = {
    {20, M::Hit}, {30, M::Instance}, {36, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {32, M::Zero},
};
constexpr Load l6[] = {
    {0x5cd8, F::Contribution}, {0x5d04, F::Base}, {0x5d34, F::Geometry}, {0x5d7c, F::Base}, {0x5dac, F::Geometry},
    {0x5df8, F::InstanceIndex}, {0x5e2c, F::Base}, {0x5e70, F::Primitive},
};
constexpr Named n7[] = {{53, M::T}, {63, M::HitKind}, {22, M::Hit}, {34, M::Instance}};
constexpr Load l7[] = {
    {0x40ac, F::Contribution}, {0x40d8, F::Base}, {0x4108, F::Geometry}, {0x420c, F::InstanceId}, {0x4290, F::Base},
    {0x42d8, F::Primitive}, {0x4344, F::InstanceId},
};
constexpr uint8_t g0[] = {5};
constexpr size_t a4[] = {0xd48};
constexpr Named n8[] = {
    {20, M::Hit}, {25, M::Instance}, {28, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {27, M::Zero},
};
constexpr Load l8[] = {
    {0x97a8, F::Contribution}, {0x97d4, F::Base}, {0x9804, F::Geometry}, {0x984c, F::Base}, {0x987c, F::Geometry},
    {0x98c8, F::InstanceIndex}, {0x98f4, F::Base}, {0x9940, F::Primitive},
};
constexpr Named n9[] = {{46, M::T}, {56, M::HitKind}, {10, M::Hit}, {30, M::Instance}};
constexpr Load l9[] = {
    {0x4cac, F::Contribution}, {0x4cd8, F::Base}, {0x4d08, F::Geometry}, {0x4e0c, F::InstanceId}, {0x4e90, F::Base},
    {0x4ed8, F::Primitive}, {0x4f44, F::InstanceId},
};
constexpr uint8_t g1[] = {7};
constexpr size_t a5[] = {0x45d4};
constexpr Named n10[] = {
    {20, M::Hit}, {30, M::Instance}, {17, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {32, M::Zero},
};
constexpr Named n11[] = {{49, M::T}, {59, M::HitKind}, {22, M::Hit}, {35, M::Instance}};
constexpr Load l10[] = {{0x58b4, F::Contribution}, {0x58e0, F::Base}, {0x5910, F::Geometry}, {0x5a54, F::InstanceId}};
constexpr uint8_t g2[] = {3};
constexpr size_t a6[] = {0x779c};
constexpr Named n12[] = {{19, M::Hit}, {14, M::CommittedTOrEntry}, {46, M::Zero}};
constexpr Named n13[] = {{43, M::T}, {47, M::HitKind}, {49, M::Zero}, {18, M::Hit}};
constexpr size_t a7[] = {0x51d8};
constexpr Named n14[] = {
    {20, M::Hit}, {25, M::Instance}, {29, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {27, M::Zero},
};
constexpr Named n15[] = {{46, M::T}, {56, M::HitKind}, {32, M::Hit}, {33, M::Instance}};
constexpr Load l11[] = {{0x9384, F::Contribution}, {0x93b0, F::Base}, {0x93e0, F::Geometry}, {0x9524, F::InstanceId}};
constexpr uint8_t g3[] = {4};
constexpr Site sites[] = {
    Site{.entry = 0xe60, .exit = 0x1940, .test = 0x10c8, .ray = {20, 30, 32, 35, 29, 31, 33}, .view = 0x34c,
         .roots = a0, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n0,
         .loads = l0,
         .body = Body{.c = 0x1494, .j = 0x17cc, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x1c18, .exit = 0x25f0, .test = 0x1e80, .ray = {20, 26, 28, 31, 25, 27, 29}, .view = 0x344,
         .roots = a1, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n2,
         .loads = l2,
         .body = Body{.c = 0x224c, .j = 0x247c, .decision = 54, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n3, .loads = l3}},
    Site{.entry = 0x2b48, .exit = 0x3520, .test = 0x2db0, .ray = {17, 32, 34, 41, 31, 33, 35}, .view = 0x344,
         .roots = a2, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n4,
         .loads = l4,
         .body = Body{.c = 0x317c, .j = 0x33ac, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l5}},
    Site{.entry = 0x3a50, .exit = 0x4520, .test = 0x3ca8, .ray = {36, 40, 43, 46, 39, 41, 45}, .view = 0x34c,
         .roots = a3, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n6,
         .loads = l6,
         .body = Body{.c = 0x4074, .j = 0x43ac, .decision = 70, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l7},
         .group = g0},
    Site{.entry = 0x4650, .exit = 0x5120, .test = 0x48a8, .ray = {28, 33, 36, 39, 32, 35, 37}, .view = 0x34c,
         .roots = a4, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n8,
         .loads = l8,
         .body = Body{.c = 0x4c74, .j = 0x4fac, .decision = 63, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n9, .loads = l9},
         .group = g1},
    Site{.entry = 0x5258, .exit = 0x5c18, .test = 0x54b0, .ray = {17, 36, 38, 39, 40, 41, 42}, .view = 0x344,
         .roots = a5, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n10,
         .body = Body{.c = 0x587c, .j = 0x5aa4, .decision = 61, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n11, .loads = l10},
         .group = g2},
    Site{.entry = 0x77e8, .exit = 0x7f68, .test = 0x7a50, .ray = {14, 31, 33, 40, 30, 32, 35}, .view = 0x7724,
         .roots = a6, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n12,
         .body = Body{.c = 0x7e04, .j = 0x7e18, .decision = 47, .commit = {Commit::Ne, 0xfeu}, .candidates = n13}},
    Site{.entry = 0x8d28, .exit = 0x96e8, .test = 0x8f80, .ray = {29, 34, 35, 36, 37, 38, 39}, .view = 0x344,
         .roots = a7, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n14,
         .body = Body{.c = 0x934c, .j = 0x9574, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n15, .loads = l11},
         .group = g3},
};
}  // namespace p_3592426e

// 4 walks (64-bit node tests), each with a candidate body.
namespace p_36f04a4e {
constexpr size_t a0[] = {0x470};
constexpr Named n0[] = {
    {18, M::Hit}, {15, M::Instance}, {11, M::CommittedTOrEntry}, {16, M::HitKind}, {6, M::BaryI}, {5, M::BaryJ},
    {39, M::Zero},
};
constexpr Load l0[] = {
    {0xf84, F::Contribution}, {0xfb0, F::Base}, {0xfe0, F::Geometry}, {0x1028, F::Base}, {0x1058, F::Geometry},
    {0x109c, F::InstanceIndex}, {0x10cc, F::Base}, {0x1114, F::Primitive},
};
constexpr Named n1[] = {{37, M::T}, {48, M::HitKind}, {19, M::Hit}, {21, M::Instance}};
constexpr Load l1[] = {{0xb84, F::Contribution}, {0xbb0, F::Base}, {0xbe0, F::Geometry}, {0xce4, F::InstanceId}};
constexpr size_t a1[] = {0x1360};
constexpr Named n2[] = {
    {22, M::Hit}, {23, M::Instance}, {28, M::CommittedTOrEntry}, {20, M::HitKind}, {6, M::BaryI}, {5, M::BaryJ},
    {25, M::Zero},
};
constexpr Load l2[] = {
    {0x2aa0, F::Contribution}, {0x2acc, F::Base}, {0x2afc, F::Geometry}, {0x2b44, F::Base}, {0x2b74, F::Geometry},
    {0x2bc4, F::InstanceIndex}, {0x2bf0, F::Base}, {0x2c38, F::Primitive},
};
constexpr Named n3[] = {{45, M::T}, {55, M::HitKind}, {10, M::Hit}, {29, M::Instance}};
constexpr Load l3[] = {
    {0x1a74, F::Contribution}, {0x1aa0, F::Base}, {0x1ad0, F::Geometry}, {0x1bd4, F::InstanceId}, {0x1c54, F::Base},
    {0x1ca0, F::Primitive}, {0x1d0c, F::InstanceId},
};
constexpr uint8_t g0[] = {2};
constexpr size_t a2[] = {0x1fb0};
constexpr Named n4[] = {
    {22, M::Hit}, {23, M::Instance}, {27, M::CommittedTOrEntry}, {20, M::HitKind}, {6, M::BaryI}, {5, M::BaryJ},
    {25, M::Zero},
};
constexpr Named n5[] = {{45, M::T}, {55, M::HitKind}, {31, M::Hit}, {32, M::Instance}};
constexpr Load l4[] = {{0x267c, F::Contribution}, {0x26a8, F::Base}, {0x26d8, F::Geometry}, {0x281c, F::InstanceId}};
constexpr uint8_t g1[] = {1};
constexpr size_t a3[] = {0x39cc};
constexpr Named n6[] = {{23, M::Hit}, {4, M::CommittedTOrEntry}};
constexpr Named n7[] = {{37, M::T}, {7, M::Hit}, {12, M::Instance}};
constexpr Load l5[] = {{0x4074, F::Contribution}, {0x40a0, F::Base}, {0x40d0, F::Geometry}, {0x416c, F::InstanceId}};
constexpr Site sites[] = {
    Site{.entry = 0x518, .exit = 0xef0, .test = 0x780, .ray = {11, 25, 27, 30, 24, 26, 28}, .view = 0x260,
         .roots = a0, .flags = FORCE_NON_OPAQUE, .mask = 0x48, .tmin = Tmin::constant(0.0f), .outputs = n0,
         .loads = l0,
         .body = Body{.c = 0xb4c, .j = 0xd7c, .decision = 53, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x1418, .exit = 0x1ee8, .test = 0x1670, .ray = {28, 33, 35, 37, 31, 34, 36}, .view = 0x248,
         .roots = a1, .flags = FORCE_NON_OPAQUE, .mask = 0x48, .tmin = Tmin::constant(0.0f), .outputs = n2,
         .loads = l2,
         .body = Body{.c = 0x1a3c, .j = 0x1d74, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n3, .loads = l3},
         .group = g0},
    Site{.entry = 0x2020, .exit = 0x29e0, .test = 0x2278, .ray = {27, 37, 38, 39, 40, 41, 42}, .view = 0x260,
         .roots = a2, .flags = FORCE_NON_OPAQUE, .mask = 0x48, .tmin = Tmin::constant(0.0f), .outputs = n4,
         .body = Body{.c = 0x2644, .j = 0x286c, .decision = 57, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l4},
         .group = g1},
    Site{.entry = 0x3a58, .exit = 0x4348, .test = 0x3cb8, .ray = {4, 26, 27, 29, 13, 8, 28}, .view = 0x248,
         .roots = a3, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n6,
         .body = Body{.c = 0x4040, .j = 0x41f4, .decision = 48, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l5}},
};
}  // namespace p_36f04a4e

// 7 walks (32-bit node tests), each with a candidate body; the committed triangle's corners and matrix.
namespace p_381ef164 {
constexpr size_t a0[] = {0x914};
constexpr Named n0[] = {
    {29, M::Hit}, {30, M::Instance}, {22, M::CommittedTOrEntry}, {25, M::HitKind}, {27, M::BaryI}, {28, M::BaryJ},
    {36, M::Zero},
};
constexpr Load l0[] = {
    {0x3624, F::Contribution}, {0x3650, F::Base}, {0x3684, F::Geometry}, {0x36cc, F::Base}, {0x3700, F::Geometry},
    {0x3744, F::Base}, {0x3784, F::Scale}, {0x378c, F::TriangleOrder}, {0x386c, corner(0)}, {0x3874, corner(3)},
    {0x3888, corner(6)}, {0x3a98, object_to_world(0)}, {0x3ab0, object_to_world(4)}, {0x3abc, object_to_world(8)},
    {0x3b38, F::InstanceIndex}, {0x3b64, F::Base}, {0x3bac, F::Primitive},
};
constexpr Named n1[] = {{56, M::T}, {57, M::BaryI}, {58, M::BaryJ}, {38, M::Hit}};
constexpr Load l1[] = {
    {0x1408, F::Contribution}, {0x143c, F::Base}, {0x146c, F::Geometry}, {0x1514, F::InstanceId},
    {0x15d8, F::InstanceId}, {0x162c, F::Base}, {0x165c, F::Geometry}, {0x16c8, F::Base}, {0x1710, F::Primitive},
};
constexpr Named n2[] = {{3, M::Offset}, {30, M::Offset}, {31, M::Offset}, {83, M::Instance}};
constexpr size_t a1[] = {0x2090};
constexpr Named n3[] = {
    {28, M::Hit}, {29, M::Instance}, {22, M::CommittedTOrEntry}, {25, M::HitKind}, {26, M::BaryI}, {27, M::BaryJ},
    {35, M::Zero},
};
constexpr Load l2[] = {
    {0x6c0c, F::Contribution}, {0x6c38, F::Base}, {0x6c6c, F::Geometry}, {0x6cb4, F::Base}, {0x6ce8, F::Geometry},
    {0x6d2c, F::Base}, {0x6d6c, F::Scale}, {0x6d74, F::TriangleOrder}, {0x6e54, corner(0)}, {0x6e5c, corner(3)},
    {0x6e70, corner(6)}, {0x7080, object_to_world(0)}, {0x7098, object_to_world(4)}, {0x70a0, object_to_world(8)},
    {0x7120, F::InstanceIndex}, {0x714c, F::Base}, {0x7194, F::Primitive},
};
constexpr Named n4[] = {{56, M::T}, {57, M::BaryI}, {58, M::BaryJ}, {37, M::Hit}};
constexpr Load l3[] = {
    {0x2b80, F::Contribution}, {0x2bb4, F::Base}, {0x2be4, F::Geometry}, {0x2cc0, F::Base}, {0x2d08, F::Primitive},
    {0x3320, F::InstanceId},
};
constexpr Named n5[] = {{16, M::Offset}, {30, M::Offset}, {31, M::Offset}, {88, M::Instance}};
constexpr size_t a2[] = {0x3de0};
constexpr Named n6[] = {
    {29, M::Hit}, {35, M::Instance}, {38, M::CommittedTOrEntry}, {25, M::HitKind}, {27, M::BaryI}, {30, M::BaryJ},
    {34, M::Zero},
};
constexpr Load l4[] = {
    {0x9fdc, F::Contribution}, {0xa00c, F::Base}, {0xa040, F::Geometry}, {0xa088, F::Base}, {0xa0bc, F::Geometry},
    {0xa108, F::Base}, {0xa14c, F::Scale}, {0xa154, F::TriangleOrder}, {0xa220, corner(0)}, {0xa23c, corner(3)},
    {0xa244, corner(6)}, {0xa454, object_to_world(0)}, {0xa46c, object_to_world(4)}, {0xa478, object_to_world(8)},
    {0xa4f8, F::InstanceIndex}, {0xa524, F::Base}, {0xa56c, F::Primitive},
};
constexpr Named n7[] = {{59, M::T}, {60, M::BaryI}, {61, M::BaryJ}, {43, M::Hit}};
constexpr Load l5[] = {
    {0x48f0, F::Contribution}, {0x4924, F::Base}, {0x4954, F::Geometry}, {0x49f8, F::InstanceId}, {0x4a88, F::Base},
    {0x4ad0, F::Primitive}, {0x4b50, F::InstanceId}, {0x4bf0, F::InstanceId}, {0x4c3c, F::Base},
    {0x4c6c, F::Geometry}, {0x4cd8, F::Base}, {0x4d20, F::Primitive},
};
constexpr Named n8[] = {{3, M::Offset}, {26, M::Offset}, {27, M::Offset}, {82, M::Instance}};
constexpr uint8_t g0[] = {3};
constexpr size_t a3[] = {0x55c4};
constexpr Named n9[] = {
    {29, M::Hit}, {35, M::Instance}, {40, M::CommittedTOrEntry}, {25, M::HitKind}, {27, M::BaryI}, {30, M::BaryJ},
    {34, M::Zero},
};
constexpr Named n10[] = {{59, M::T}, {60, M::BaryI}, {61, M::BaryJ}, {45, M::Hit}};
constexpr Load l6[] = {
    {0x6078, F::Contribution}, {0x60ac, F::Base}, {0x60dc, F::Geometry}, {0x61c0, F::InstanceId},
    {0x6240, F::InstanceId}, {0x6294, F::Base}, {0x62c4, F::Geometry}, {0x6330, F::Base}, {0x6378, F::Primitive},
};
constexpr Named n11[] = {{16, M::Offset}, {26, M::Offset}, {27, M::Offset}, {81, M::Instance}};
constexpr uint8_t g1[] = {2};
constexpr size_t a4[] = {0x73c8};
constexpr Named n12[] = {
    {29, M::Hit}, {35, M::Instance}, {38, M::CommittedTOrEntry}, {25, M::HitKind}, {28, M::BaryI}, {30, M::BaryJ},
    {33, M::Zero},
};
constexpr Load l7[] = {
    {0xa688, F::Contribution}, {0xa6b8, F::Base}, {0xa6ec, F::Geometry}, {0xa734, F::Base}, {0xa768, F::Geometry},
    {0xa7b4, F::Base}, {0xa7f8, F::Scale}, {0xa800, F::TriangleOrder}, {0xa8cc, corner(0)}, {0xa8e8, corner(3)},
    {0xa8f0, corner(6)}, {0xab00, object_to_world(0)}, {0xab18, object_to_world(4)}, {0xab24, object_to_world(8)},
    {0xaba4, F::InstanceIndex}, {0xabd0, F::Base}, {0xac18, F::Primitive},
};
constexpr Named n13[] = {{58, M::T}, {59, M::BaryI}, {60, M::BaryJ}, {41, M::Hit}};
constexpr Load l8[] = {
    {0x7ed0, F::Contribution}, {0x7f04, F::Base}, {0x7f34, F::Geometry}, {0x8010, F::Base}, {0x8058, F::Primitive},
    {0x8640, F::Base}, {0x8688, F::Primitive}, {0x8704, F::InstanceId}, {0x8770, F::InstanceId},
};
constexpr Named n14[] = {{16, M::Offset}, {26, M::Offset}, {27, M::Offset}, {87, M::Instance}};
constexpr uint8_t g2[] = {5};
constexpr size_t a5[] = {0x8a7c};
constexpr Named n15[] = {
    {29, M::Hit}, {35, M::Instance}, {37, M::CommittedTOrEntry}, {25, M::HitKind}, {28, M::BaryI}, {30, M::BaryJ},
    {33, M::Zero},
};
constexpr Named n16[] = {{58, M::T}, {59, M::BaryI}, {60, M::BaryJ}, {44, M::Hit}};
constexpr Load l9[] = {
    {0x9530, F::Contribution}, {0x9564, F::Base}, {0x9594, F::Geometry}, {0x9670, F::Base}, {0x96b8, F::Primitive},
    {0x9ca4, F::InstanceId},
};
constexpr Named n17[] = {{16, M::Offset}, {26, M::Offset}, {27, M::Offset}, {85, M::Instance}};
constexpr uint8_t g3[] = {4};
constexpr size_t a6[] = {0xbef8};
constexpr Named n18[] = {{16, M::Hit}, {12, M::CommittedTOrEntry}, {26, M::Zero}};
constexpr Named n19[] = {{56, M::T}, {57, M::Facing}, {51, M::Zero}, {35, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x9d8, .exit = 0x3568, .test = 0xa30, .bottom = 0x10f8, .ray = {22, 21, 23, 24, 8, 6, 7},
         .view = 0x6d4, .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(69),
         .tmin = Tmin::constant(0.0f), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x13d8, .j = 0x1cc4, .decision = 61, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x2158, .exit = 0x6b50, .test = 0x21b0, .bottom = 0x2870, .ray = {22, 21, 24, 30, 8, 6, 7},
         .view = 0x6d4, .roots = a1, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(69),
         .tmin = Tmin::constant(0.0f), .outputs = n3, .loads = l2,
         .body = Body{.c = 0x2b50, .j = 0x3344, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l3, .scalars = n5}},
    Site{.entry = 0x3ec0, .exit = 0x5510, .test = 0x3f18, .bottom = 0x45e0, .ray = {38, 32, 31, 24, 8, 6, 7},
         .view = 0x6dc, .roots = a2, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(69),
         .tmin = Tmin::constant(0.0f), .outputs = n6, .loads = l4,
         .body = Body{.c = 0x48c0, .j = 0x52d4, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l5, .scalars = n8},
         .group = g0},
    Site{.entry = 0x5658, .exit = 0x9f08, .test = 0x56b0, .bottom = 0x5d68, .ray = {40, 32, 31, 24, 8, 6, 7},
         .view = 0x6d4, .roots = a3, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(69),
         .tmin = Tmin::constant(0.0f), .outputs = n9,
         .body = Body{.c = 0x6048, .j = 0x692c, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n10, .loads = l6, .scalars = n11},
         .group = g1},
    Site{.entry = 0x74a0, .exit = 0x89c8, .test = 0x74f8, .bottom = 0x7bc0, .ray = {38, 32, 31, 24, 8, 6, 7},
         .view = 0x6dc, .roots = a4, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(69),
         .tmin = Tmin::constant(0.0f), .outputs = n12, .loads = l7,
         .body = Body{.c = 0x7ea0, .j = 0x8794, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n13, .loads = l8, .scalars = n14},
         .group = g2},
    Site{.entry = 0x8b10, .exit = 0xa5b0, .test = 0x8b68, .bottom = 0x9220, .ray = {37, 32, 31, 24, 8, 6, 7},
         .view = 0x6d4, .roots = a5, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(69),
         .tmin = Tmin::constant(0.0f), .outputs = n15,
         .body = Body{.c = 0x9500, .j = 0x9cf4, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n16, .loads = l9, .scalars = n17},
         .group = g3},
    Site{.entry = 0xbf60, .exit = 0xcb28, .test = 0xbfb8, .bottom = 0xc660, .ray = {12, 11, 9, 10, 8, 6, 7},
         .view = 0xbeac, .roots = a6, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f),
         .outputs = n18,
         .body = Body{.c = 0xc910, .j = 0xc940, .decision = 54, .commit = {Commit::Ne, 0xfeu}, .candidates = n19}},
};
constexpr uint8_t unread[] = {47};
}  // namespace p_381ef164

// 3 walks (32-bit node tests), each with a candidate body.
namespace p_3adb6fc8 {
constexpr size_t a0[] = {0x7fc};
constexpr Named n0[] = {
    {33, M::Hit}, {34, M::Instance}, {27, M::CommittedTOrEntry}, {28, M::HitKind}, {29, M::BaryI}, {30, M::BaryJ},
    {17, M::Zero},
};
constexpr Load l0[] = {
    {0x1888, F::Contribution}, {0x18b4, F::Base}, {0x18e8, F::Geometry}, {0x1930, F::Base}, {0x1964, F::Geometry},
    {0x19b4, F::InstanceIndex}, {0x19e4, F::Base}, {0x1a24, F::Primitive},
};
constexpr Named n1[] = {{52, M::T}, {25, M::Hit}};
constexpr Load l1[] = {
    {0x12d8, F::Contribution}, {0x130c, F::Base}, {0x133c, F::Geometry}, {0x13e0, F::InstanceId}, {0x1470, F::Base},
    {0x14b8, F::Primitive}, {0x1534, F::InstanceId},
};
constexpr Named n2[] = {{1, M::Offset}, {22, M::Offset}, {23, M::Offset}, {62, M::Instance}};
constexpr size_t a1[] = {0x1acc};
constexpr Named n3[] = {{32, M::Hit}, {26, M::CommittedTOrEntry}, {34, M::Zero}};
constexpr Named n4[] = {{51, M::T}, {52, M::Facing}, {36, M::Hit}};
constexpr Named n5[] = {{32, M::Zero}};
constexpr size_t a2[] = {0x283c};
constexpr Named n6[] = {{36, M::Hit}, {28, M::CommittedTOrEntry}, {35, M::Zero}};
constexpr Named n7[] = {{53, M::T}, {54, M::Facing}, {38, M::Hit}};
constexpr Named n8[] = {{24, M::Zero}};
constexpr Site sites[] = {
    Site{.entry = 0x8b0, .exit = 0x17c8, .test = 0x908, .bottom = 0xfc8, .ray = {27, 21, 22, 23, 7, 8, 9},
         .view = 0x79c, .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f),
         .outputs = n0, .loads = l0,
         .body = Body{.c = 0x12a8, .j = 0x1594, .decision = 59, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x1b50, .exit = 0x2720, .test = 0x1ba8, .bottom = 0x2258, .ray = {26, 10, 12, 13, 7, 8, 9},
         .view = 0x1a64, .roots = a1, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f),
         .outputs = n3,
         .body = Body{.c = 0x2508, .j = 0x2538, .decision = 49, .commit = {Commit::Ne, 0xfeu}, .candidates = n4, .scalars = n5}},
    Site{.entry = 0x28c0, .exit = 0x3490, .test = 0x2918, .bottom = 0x2fc8, .ray = {28, 10, 12, 13, 7, 8, 9},
         .view = 0x1a64, .roots = a2, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f),
         .outputs = n6,
         .body = Body{.c = 0x3278, .j = 0x32a8, .decision = 51, .commit = {Commit::Ne, 0xfeu}, .candidates = n7, .scalars = n8}},
};
}  // namespace p_3adb6fc8

// 2 walks (64-bit node tests), each with a candidate body.
namespace p_3d121c93 {
constexpr size_t a0[] = {0x468};
constexpr Named n0[] = {
    {18, M::Hit}, {13, M::Instance}, {7, M::CommittedTOrEntry}, {17, M::HitKind}, {6, M::BaryI}, {5, M::BaryJ},
    {43, M::Zero},
};
constexpr Load l0[] = {
    {0x1098, F::Contribution}, {0x10d8, F::Base}, {0x1108, F::Geometry}, {0x1150, F::Base}, {0x1180, F::Geometry},
    {0x11d0, F::InstanceIndex}, {0x11f0, F::Base}, {0x1238, F::Primitive},
};
constexpr Named n1[] = {{41, M::T}, {52, M::HitKind}, {12, M::Hit}, {26, M::Instance}};
constexpr Load l1[] = {
    {0xb8c, F::Contribution}, {0xbb8, F::Base}, {0xbe8, F::Geometry}, {0xcec, F::InstanceId}, {0xd6c, F::Base},
    {0xdb8, F::Primitive}, {0xe24, F::InstanceId},
};
constexpr size_t a1[] = {0x1fcc};
constexpr Named n2[] = {{21, M::Hit}, {4, M::CommittedTOrEntry}};
constexpr Named n3[] = {{36, M::T}, {8, M::Hit}, {19, M::Instance}};
constexpr Load l2[] = {{0x2674, F::Contribution}, {0x26a0, F::Base}, {0x26d0, F::Geometry}, {0x276c, F::InstanceId}};
constexpr Site sites[] = {
    Site{.entry = 0x520, .exit = 0x1000, .test = 0x788, .ray = {7, 28, 31, 34, 27, 30, 32}, .view = 0xd4, .roots = a0,
         .flags = FORCE_NON_OPAQUE, .mask = 0x48, .tmin = Tmin::constant(0.0f), .outputs = n0, .loads = l0,
         .body = Body{.c = 0xb54, .j = 0xe8c, .decision = 59, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x2058, .exit = 0x2948, .test = 0x22b8, .ray = {4, 25, 26, 28, 20, 9, 27}, .view = 0xd4,
         .roots = a1, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n2,
         .body = Body{.c = 0x2640, .j = 0x27f4, .decision = 47, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n3, .loads = l2}},
};
}  // namespace p_3d121c93

// 3 walks (64-bit node tests), each with a candidate body; the committed triangle's corners and matrix.
namespace p_41d94341 {
constexpr size_t a0[] = {0x81c};
constexpr Named n0[] = {
    {40, M::Hit}, {43, M::Instance}, {31, M::CommittedTOrEntry}, {39, M::HitKind}, {32, M::BaryI}, {33, M::BaryJ},
    {42, M::Zero},
};
constexpr Load l0[] = {
    {0x1dc8, F::Contribution}, {0x1df8, F::Base}, {0x1e28, F::Geometry}, {0x1e74, F::Base}, {0x1ea4, F::Geometry},
    {0x1ef0, F::Base}, {0x1f34, F::Scale}, {0x1f3c, F::TriangleOrder}, {0x2000, corner(0)}, {0x2008, corner(3)},
    {0x2018, corner(6)}, {0x2224, object_to_world(0)}, {0x2238, object_to_world(4)}, {0x2244, object_to_world(8)},
    {0x22c8, F::InstanceIndex}, {0x3484, F::Contribution}, {0x34b4, F::Base}, {0x34e4, F::Geometry},
    {0x3530, F::Base}, {0x3560, F::Geometry}, {0x35ac, F::Base}, {0x35f0, F::Scale}, {0x35f8, F::TriangleOrder},
    {0x36bc, corner(0)}, {0x36c4, corner(3)}, {0x36d4, corner(6)}, {0x38e4, object_to_world(0)},
    {0x38f8, object_to_world(4)}, {0x3904, object_to_world(8)}, {0x3988, F::InstanceIndex}, {0x39b8, F::Base},
    {0x3a00, F::Primitive},
};
constexpr Named n1[] = {
    {56, M::T}, {66, M::HitKind}, {24, M::Hit}, {34, M::Instance}, {64, M::BaryI}, {65, M::BaryJ},
};
constexpr Load l1[] = {
    {0x119c, F::Contribution}, {0x11c8, F::Base}, {0x11f8, F::Geometry}, {0x1294, F::InstanceId}, {0x131c, F::Base},
    {0x1364, F::Primitive}, {0x13e4, F::InstanceId}, {0x1480, F::InstanceId}, {0x14d0, F::Base},
    {0x1500, F::Geometry}, {0x155c, F::Base}, {0x15a8, F::Primitive},
};
constexpr uint8_t g0[] = {1};
constexpr size_t a1[] = {0xa68};
constexpr Named n2[] = {
    {40, M::Hit}, {42, M::Instance}, {31, M::CommittedTOrEntry}, {39, M::HitKind}, {32, M::BaryI}, {33, M::BaryJ},
    {41, M::Zero},
};
constexpr Named n3[] = {
    {54, M::T}, {64, M::HitKind}, {24, M::Hit}, {29, M::Instance}, {62, M::BaryI}, {63, M::BaryJ},
};
constexpr Load l2[] = {
    {0x295c, F::Contribution}, {0x2988, F::Base}, {0x29b8, F::Geometry}, {0x2a8c, F::Base}, {0x2ad4, F::Primitive},
    {0x3104, F::Base}, {0x314c, F::Primitive}, {0x31cc, F::InstanceId}, {0x3234, F::InstanceId},
};
constexpr uint8_t g1[] = {0};
constexpr size_t a2[] = {0x4cdc};
constexpr Named n4[] = {{23, M::Hit}, {12, M::CommittedTOrEntry}, {51, M::Zero}};
constexpr Named n5[] = {{48, M::T}, {52, M::HitKind}, {54, M::Zero}, {16, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0xb30, .exit = 0x1d10, .test = 0xd9c, .ray = {31, 35, 36, 44, 45, 47, 53}, .view = 0x600,
         .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(40), .tmin = Tmin::constant(0.0f),
         .outputs = n0, .loads = l0,
         .body = Body{.c = 0x1164, .j = 0x1b9c, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1},
         .group = g0},
    Site{.entry = 0x22f0, .exit = 0x33c8, .test = 0x255c, .ray = {31, 34, 35, 43, 44, 45, 52}, .view = 0x600,
         .roots = a1, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(40), .tmin = Tmin::constant(0.0f),
         .outputs = n2,
         .body = Body{.c = 0x2924, .j = 0x3254, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n3, .loads = l2},
         .group = g1},
    Site{.entry = 0x4d20, .exit = 0x54a0, .test = 0x4f8c, .ray = {12, 36, 38, 45, 33, 37, 40}, .view = 0x4c5c,
         .roots = a2, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n4,
         .body = Body{.c = 0x533c, .j = 0x5350, .decision = 52, .commit = {Commit::Ne, 0xfeu}, .candidates = n5}},
};
}  // namespace p_41d94341

// 12 walks (32-bit node tests), each with a candidate body.
namespace p_43ce3255 {
constexpr size_t a0[] = {0x1c54};
constexpr Named n0[] = {
    {37, M::Hit}, {38, M::Instance}, {40, M::CommittedTOrEntry}, {24, M::HitKind}, {22, M::BaryI}, {21, M::BaryJ},
    {36, M::Zero},
};
constexpr Load l0[] = {{0x2c5c, F::Contribution}, {0x2c80, F::Base}, {0x2cb4, F::Geometry}};
constexpr Named n1[] = {{61, M::T}, {44, M::Hit}};
constexpr Load l1[] = {{0x27d0, F::Contribution}, {0x280c, F::Base}, {0x283c, F::Geometry}, {0x2900, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {62, M::Instance}};
constexpr uint8_t g0[] = {1, 2};
constexpr size_t a1[] = {0x2d68};
constexpr Named n3[] = {
    {37, M::Hit}, {38, M::Instance}, {43, M::CommittedTOrEntry}, {24, M::HitKind}, {22, M::BaryI}, {21, M::BaryJ},
    {36, M::Zero},
};
constexpr Named n4[] = {{64, M::T}, {49, M::Hit}};
constexpr Load l2[] = {{0x389c, F::Contribution}, {0x38d4, F::Base}, {0x3904, F::Geometry}, {0x39c8, F::InstanceId}};
constexpr Named n5[] = {{24, M::Offset}, {25, M::Offset}, {65, M::Instance}};
constexpr uint8_t g1[] = {0, 2};
constexpr size_t a2[] = {0x3d34};
constexpr Load l3[] = {
    {0x4d84, F::Contribution}, {0x4db0, F::Base}, {0x4de0, F::Geometry}, {0x4e14, F::Base}, {0x4e5c, F::Primitive},
};
constexpr Named n6[] = {{61, M::T}, {48, M::Hit}};
constexpr Load l4[] = {{0x48c8, F::Contribution}, {0x4904, F::Base}, {0x4934, F::Geometry}, {0x49f8, F::InstanceId}};
constexpr Named n7[] = {{24, M::Offset}, {25, M::Offset}, {63, M::Instance}};
constexpr uint8_t g2[] = {0, 1};
constexpr size_t a3[] = {0x6e94};
constexpr Named n8[] = {
    {40, M::Hit}, {41, M::Instance}, {43, M::CommittedTOrEntry}, {24, M::HitKind}, {22, M::BaryI}, {21, M::BaryJ},
    {37, M::Zero},
};
constexpr Load l5[] = {{0x7e4c, F::Contribution}, {0x7e70, F::Base}, {0x7ea4, F::Geometry}};
constexpr Named n9[] = {{64, M::T}, {48, M::Hit}};
constexpr Load l6[] = {{0x79d0, F::Contribution}, {0x7a04, F::Base}, {0x7a34, F::Geometry}, {0x7af8, F::InstanceId}};
constexpr Named n10[] = {{8, M::Offset}, {26, M::Offset}, {27, M::Offset}, {50, M::Instance}};
constexpr uint8_t g3[] = {4, 5};
constexpr size_t a4[] = {0x7f58};
constexpr Named n11[] = {
    {40, M::Hit}, {41, M::Instance}, {46, M::CommittedTOrEntry}, {22, M::BaryI}, {21, M::BaryJ}, {37, M::Zero},
};
constexpr Named n12[] = {{67, M::T}, {52, M::Hit}};
constexpr Load l7[] = {{0x8a5c, F::Contribution}, {0x8a94, F::Base}, {0x8ac4, F::Geometry}, {0x8b88, F::InstanceId}};
constexpr Named n13[] = {{22, M::Offset}, {23, M::Offset}, {54, M::Instance}};
constexpr uint8_t g4[] = {3, 5};
constexpr size_t a5[] = {0x8ee8};
constexpr Named n14[] = {
    {40, M::Hit}, {41, M::Instance}, {43, M::CommittedTOrEntry}, {22, M::BaryI}, {21, M::BaryJ}, {37, M::Zero},
};
constexpr Load l8[] = {
    {0x9ec0, F::Contribution}, {0x9ef0, F::Base}, {0x9f20, F::Geometry}, {0x9f54, F::Base}, {0x9f9c, F::Primitive},
};
constexpr Named n15[] = {{64, M::T}, {51, M::Hit}};
constexpr Load l9[] = {{0x9a1c, F::Contribution}, {0x9a54, F::Base}, {0x9a84, F::Geometry}, {0x9b48, F::InstanceId}};
constexpr Named n16[] = {{26, M::Offset}, {27, M::Offset}, {49, M::Instance}};
constexpr uint8_t g5[] = {3, 4};
constexpr size_t a6[] = {0xcae8};
constexpr Named n17[] = {
    {31, M::Hit}, {32, M::Instance}, {34, M::CommittedTOrEntry}, {18, M::HitKind}, {16, M::BaryI}, {13, M::BaryJ},
    {30, M::Zero},
};
constexpr Load l10[] = {{0xdb04, F::Contribution}, {0xdb28, F::Base}, {0xdb5c, F::Geometry}};
constexpr Named n18[] = {{55, M::T}, {38, M::Hit}};
constexpr Load l11[] = {{0xd670, F::Contribution}, {0xd6ac, F::Base}, {0xd6dc, F::Geometry}, {0xd7a0, F::InstanceId}};
constexpr uint8_t g6[] = {7, 8};
constexpr size_t a7[] = {0xdc10};
constexpr Named n19[] = {
    {31, M::Hit}, {32, M::Instance}, {37, M::CommittedTOrEntry}, {18, M::HitKind}, {16, M::BaryI}, {13, M::BaryJ},
    {30, M::Zero},
};
constexpr Named n20[] = {{59, M::T}, {43, M::Hit}};
constexpr Load l12[] = {{0xe73c, F::Contribution}, {0xe774, F::Base}, {0xe7a4, F::Geometry}, {0xe868, F::InstanceId}};
constexpr uint8_t g7[] = {6, 8};
constexpr size_t a8[] = {0xebd4};
constexpr Load l13[] = {
    {0xfc30, F::Contribution}, {0xfc60, F::Base}, {0xfc90, F::Geometry}, {0xfcc4, F::Base}, {0xfd0c, F::Primitive},
};
constexpr Named n21[] = {{55, M::T}, {42, M::Hit}};
constexpr Load l14[] = {{0xf778, F::Contribution}, {0xf7b4, F::Base}, {0xf7e4, F::Geometry}, {0xf8a8, F::InstanceId}};
constexpr Named n22[] = {{24, M::Offset}, {25, M::Offset}, {60, M::Instance}};
constexpr uint8_t g8[] = {6, 7};
constexpr size_t a9[] = {0x11d48};
constexpr Named n23[] = {
    {30, M::Hit}, {31, M::Instance}, {33, M::CommittedTOrEntry}, {18, M::HitKind}, {16, M::BaryI}, {13, M::BaryJ},
    {27, M::Zero},
};
constexpr Load l15[] = {{0x12d14, F::Contribution}, {0x12d38, F::Base}, {0x12d6c, F::Geometry}};
constexpr Load l16[] = {
    {0x12898, F::Contribution}, {0x128cc, F::Base}, {0x128fc, F::Geometry}, {0x129c0, F::InstanceId},
};
constexpr Named n24[] = {{8, M::Offset}, {26, M::Offset}, {27, M::Offset}, {46, M::Instance}};
constexpr uint8_t g9[] = {10, 11};
constexpr size_t a10[] = {0x12e20};
constexpr Named n25[] = {
    {30, M::Hit}, {31, M::Instance}, {36, M::CommittedTOrEntry}, {16, M::BaryI}, {13, M::BaryJ}, {27, M::Zero},
};
constexpr Named n26[] = {{58, M::T}, {42, M::Hit}};
constexpr Load l17[] = {
    {0x13924, F::Contribution}, {0x1395c, F::Base}, {0x1398c, F::Geometry}, {0x13a50, F::InstanceId},
};
constexpr Named n27[] = {{22, M::Offset}, {23, M::Offset}, {50, M::Instance}};
constexpr uint8_t g10[] = {9, 11};
constexpr size_t a11[] = {0x13db0};
constexpr Named n28[] = {
    {30, M::Hit}, {31, M::Instance}, {33, M::CommittedTOrEntry}, {16, M::BaryI}, {13, M::BaryJ}, {27, M::Zero},
};
constexpr Load l18[] = {
    {0x14d9c, F::Contribution}, {0x14dc8, F::Base}, {0x14df8, F::Geometry}, {0x14e28, F::Base},
    {0x14e74, F::Primitive},
};
constexpr Named n29[] = {{54, M::T}, {41, M::Hit}};
constexpr Load l19[] = {
    {0x148f4, F::Contribution}, {0x1492c, F::Base}, {0x1495c, F::Geometry}, {0x14a20, F::InstanceId},
};
constexpr Named n30[] = {{26, M::Offset}, {27, M::Offset}, {45, M::Instance}};
constexpr uint8_t g11[] = {9, 10};
constexpr Site sites[] = {
    Site{.entry = 0x1d20, .exit = 0x2c00, .test = 0x1d78, .bottom = 0x24bc, .ray = {40, 31, 32, 33, 25, 26, 27},
         .view = 0x1888, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(41, 0x2720), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x27a0, .j = 0x29e4, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2},
         .group = g0},
    Site{.entry = 0x2df0, .exit = 0x3cc0, .test = 0x2e48, .bottom = 0x3594, .ray = {43, 42, 40, 23, 25, 26, 27},
         .view = 0x1888, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(41, 0x37f8), .outputs = n3,
         .body = Body{.c = 0x3878, .j = 0x3aac, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l2, .scalars = n5},
         .group = g1},
    Site{.entry = 0x3db0, .exit = 0x4cf0, .test = 0x3e08, .bottom = 0x4564, .ray = {40, 31, 32, 33, 25, 26, 27},
         .view = 0x1880, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 41, .mask = 0xa0, .tmin = Tmin::reg_at(35, 0x482c), .outputs = n0, .loads = l3,
         .body = Body{.c = 0x4898, .j = 0x4adc, .decision = 66, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l4, .scalars = n7},
         .group = g2},
    Site{.entry = 0x6f50, .exit = 0x7df0, .test = 0x6fa8, .bottom = 0x76a8, .ray = {43, 34, 35, 36, 28, 31, 32},
         .view = 0x1888, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(44, 0x7918), .outputs = n8, .loads = l5,
         .body = Body{.c = 0x79a0, .j = 0x7bdc, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n9, .loads = l6, .scalars = n10},
         .group = g3},
    Site{.entry = 0x7fe0, .exit = 0x8e70, .test = 0x8038, .bottom = 0x8770, .ray = {46, 45, 43, 24, 28, 31, 32},
         .view = 0x1888, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(44, 0x89f0), .outputs = n11,
         .body = Body{.c = 0x8a38, .j = 0x8c6c, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n12, .loads = l7, .scalars = n13},
         .group = g4},
    Site{.entry = 0x8f58, .exit = 0x9e30, .test = 0x8fb0, .bottom = 0x96d0, .ray = {43, 34, 35, 36, 28, 31, 32},
         .view = 0x1880, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 24, .mask = 0xa0, .tmin = Tmin::reg_at(39, 0x99a4), .outputs = n14, .loads = l8,
         .body = Body{.c = 0x99e8, .j = 0x9c2c, .decision = 68, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n15, .loads = l9, .scalars = n16},
         .group = g5},
    Site{.entry = 0xcbb0, .exit = 0xdaa8, .test = 0xcc08, .bottom = 0xd35c, .ray = {34, 25, 26, 27, 19, 21, 22},
         .view = 0xc718, .roots = a6, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0xd5c0), .outputs = n17, .loads = l10,
         .body = Body{.c = 0xd640, .j = 0xd884, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n18, .loads = l11, .scalars = n2},
         .group = g6},
    Site{.entry = 0xdc98, .exit = 0xeb60, .test = 0xdcf0, .bottom = 0xe434, .ray = {37, 36, 34, 17, 19, 21, 22},
         .view = 0xc718, .roots = a7, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0xe698), .outputs = n19,
         .body = Body{.c = 0xe718, .j = 0xe94c, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n20, .loads = l12, .scalars = n2},
         .group = g7},
    Site{.entry = 0xec50, .exit = 0xfba0, .test = 0xeca8, .bottom = 0xf414, .ray = {34, 25, 26, 27, 19, 21, 22},
         .view = 0xc710, .roots = a8, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 35, .mask = 0xa0, .tmin = Tmin::reg_at(29, 0xf6dc), .outputs = n17, .loads = l13,
         .body = Body{.c = 0xf748, .j = 0xf98c, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n21, .loads = l14, .scalars = n22},
         .group = g8},
    Site{.entry = 0x11e00, .exit = 0x12cb8, .test = 0x11e58, .bottom = 0x12570, .ray = {33, 7, 25, 26, 8, 9, 20},
         .view = 0xc718, .roots = a9, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(34, 0x127e0), .outputs = n23, .loads = l15,
         .body = Body{.c = 0x12868, .j = 0x12aa4, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n18, .loads = l16, .scalars = n24},
         .group = g9},
    Site{.entry = 0x12ea8, .exit = 0x13d38, .test = 0x12f00, .bottom = 0x1363c, .ray = {36, 35, 33, 18, 8, 9, 20},
         .view = 0xc718, .roots = a10, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(34, 0x138a0), .outputs = n25,
         .body = Body{.c = 0x13900, .j = 0x13b34, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n26, .loads = l17, .scalars = n27},
         .group = g10},
    Site{.entry = 0x13e20, .exit = 0x14d08, .test = 0x13e78, .bottom = 0x145a8, .ray = {33, 7, 25, 26, 8, 9, 20},
         .view = 0xc710, .roots = a11, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 18, .mask = 0xa0, .tmin = Tmin::reg_at(29, 0x1487c), .outputs = n28, .loads = l18,
         .body = Body{.c = 0x148c0, .j = 0x14b04, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n29, .loads = l19, .scalars = n30},
         .group = g11},
};
}  // namespace p_43ce3255

// 1 walk (32-bit node tests).
namespace p_47c46db3 {
constexpr size_t a0[] = {0x664};
constexpr Named n0[] = {
    {19, M::Hit}, {22, M::Instance}, {12, M::CommittedTOrEntry}, {15, M::HitKind}, {14, M::BaryI}, {16, M::BaryJ},
    {20, M::Zero},
};
constexpr Load l0[] = {
    {0x1334, F::Base}, {0x1364, F::Geometry}, {0x13ac, F::InstanceIndex}, {0x13d0, F::Base}, {0x1420, F::Primitive},
};
constexpr Site sites[] = {
    Site{.entry = 0x6f8, .exit = 0x1290, .test = 0x750, .bottom = 0xdf8, .ray = {12, 21, 23, 24, 2, 4, 3},
         .view = 0x608, .roots = a0, .flags = FORCE_OPAQUE | CULL_BACK_FACING_TRIANGLES, .mask = 0xc0,
         .tmin = Tmin::constant(0.0f), .outputs = n0, .loads = l0},
};
}  // namespace p_47c46db3

// 1 walk (64-bit node tests).
namespace p_4e816e1e {
constexpr size_t a0[] = {0x1414};
constexpr Named n0[] = {{9, M::Hit}, {34, M::Zero}, {8, M::CommittedTOrEntry}};
constexpr Site sites[] = {
    Site{.entry = 0x1460, .exit = 0x1c18, .test = 0x1700, .ray = {8, 47, 48, 49, 50, 51, 5}, .view = 0x138c,
         .roots = a0, .flags = FORCE_OPAQUE | ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xc0, .tmin = Tmin::constant(0.0f), .outputs = n0},
};
constexpr uint8_t unread[] = {7};
}  // namespace p_4e816e1e

// 3 walks (32-bit node tests).
namespace p_51ada146 {
constexpr size_t a0[] = {0x66c};
constexpr Named n0[] = {{14, M::Hit}};
constexpr size_t a1[] = {0x1250};
constexpr Named n1[] = {{13, M::Hit}};
constexpr size_t a2[] = {0x1efc};
constexpr Named n2[] = {{12, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x6c0, .exit = 0x1218, .test = 0x718, .bottom = 0xdc8, .ray = {22, 4, 5, 6, 8, 9, 10},
         .view = 0x620, .roots = a0, .flags = FORCE_OPAQUE | ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0x80,
         .tmin = Tmin::reg_at(7, 0x1040), .outputs = n0},
    Site{.entry = 0x12c0, .exit = 0x1e20, .test = 0x1318, .bottom = 0x19d0, .ray = {11, 4, 5, 6, 8, 9, 10},
         .view = 0x5dc, .roots = a1,
         .flags = FORCE_OPAQUE | ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES, .mask = 0x40,
         .tmin = Tmin::reg_at(7, 0x1c48), .outputs = n1},
    Site{.entry = 0x1f70, .exit = 0x2ad0, .test = 0x1fc8, .bottom = 0x2680, .ray = {11, 4, 5, 6, 8, 9, 10},
         .view = 0x5dc, .roots = a2,
         .flags = FORCE_OPAQUE | ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES, .mask = 0x40,
         .tmin = Tmin::reg_at(7, 0x28f8), .outputs = n2},
};
}  // namespace p_51ada146

// 12 walks (32-bit node tests), each with a candidate body.
namespace p_534b3645 {
constexpr size_t a0[] = {0x1de8};
constexpr Named n0[] = {
    {35, M::Hit}, {37, M::Instance}, {34, M::CommittedTOrEntry}, {24, M::BaryI}, {23, M::BaryJ}, {43, M::Zero},
};
constexpr Load l0[] = {
    {0x2e54, F::Contribution}, {0x2e80, F::Base}, {0x2eb0, F::Geometry}, {0x2ee4, F::Base}, {0x2f2c, F::Primitive},
};
constexpr Named n1[] = {{63, M::T}, {49, M::Hit}};
constexpr Load l1[] = {{0x29a4, F::Contribution}, {0x29dc, F::Base}, {0x2a0c, F::Geometry}, {0x2ad0, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {47, M::Instance}};
constexpr size_t a1[] = {0x3b50};
constexpr Named n3[] = {
    {35, M::Hit}, {38, M::Instance}, {34, M::CommittedTOrEntry}, {24, M::BaryI}, {23, M::BaryJ}, {43, M::Zero},
};
constexpr Load l2[] = {
    {0x4bcc, F::Contribution}, {0x4bf8, F::Base}, {0x4c28, F::Geometry}, {0x4c5c, F::Base}, {0x4ca4, F::Primitive},
};
constexpr Load l3[] = {{0x471c, F::Contribution}, {0x4754, F::Base}, {0x4784, F::Geometry}, {0x4848, F::InstanceId}};
constexpr Named n4[] = {{24, M::Offset}, {25, M::Offset}, {46, M::Instance}};
constexpr size_t a2[] = {0x6e48};
constexpr Named n5[] = {
    {36, M::Hit}, {37, M::Instance}, {35, M::CommittedTOrEntry}, {24, M::BaryI}, {23, M::BaryJ}, {38, M::Zero},
};
constexpr Load l4[] = {
    {0x7e5c, F::Contribution}, {0x7e88, F::Base}, {0x7eb8, F::Geometry}, {0x7eec, F::Base}, {0x7f34, F::Primitive},
};
constexpr Named n6[] = {{64, M::T}, {50, M::Hit}};
constexpr Load l5[] = {{0x79cc, F::Contribution}, {0x7a04, F::Base}, {0x7a34, F::Geometry}, {0x7af8, F::InstanceId}};
constexpr Named n7[] = {{32, M::Offset}, {33, M::Offset}, {53, M::Instance}};
constexpr size_t a3[] = {0x8ad8};
constexpr Named n8[] = {
    {36, M::Hit}, {42, M::Instance}, {35, M::CommittedTOrEntry}, {24, M::BaryI}, {23, M::BaryJ}, {38, M::Zero},
};
constexpr Load l6[] = {
    {0x9afc, F::Contribution}, {0x9b28, F::Base}, {0x9b58, F::Geometry}, {0x9b8c, F::Base}, {0x9bd4, F::Primitive},
};
constexpr Load l7[] = {{0x966c, F::Contribution}, {0x96a4, F::Base}, {0x96d4, F::Geometry}, {0x9798, F::InstanceId}};
constexpr Named n9[] = {{26, M::Offset}, {27, M::Offset}, {41, M::Instance}};
constexpr size_t a4[] = {0xc114};
constexpr Named n10[] = {
    {35, M::Hit}, {36, M::Instance}, {34, M::CommittedTOrEntry}, {24, M::BaryI}, {23, M::BaryJ}, {43, M::Zero},
};
constexpr Load l8[] = {
    {0xd17c, F::Contribution}, {0xd1a8, F::Base}, {0xd1d8, F::Geometry}, {0xd20c, F::Base}, {0xd254, F::Primitive},
};
constexpr Load l9[] = {{0xcccc, F::Contribution}, {0xcd04, F::Base}, {0xcd34, F::Geometry}, {0xcdf8, F::InstanceId}};
constexpr size_t a5[] = {0xde78};
constexpr Load l10[] = {
    {0xeee4, F::Contribution}, {0xef10, F::Base}, {0xef40, F::Geometry}, {0xef74, F::Base}, {0xefbc, F::Primitive},
};
constexpr Load l11[] = {{0xea34, F::Contribution}, {0xea6c, F::Base}, {0xea9c, F::Geometry}, {0xeb60, F::InstanceId}};
constexpr size_t a6[] = {0x1115c};
constexpr Named n11[] = {
    {36, M::Hit}, {38, M::Instance}, {35, M::CommittedTOrEntry}, {24, M::BaryI}, {23, M::BaryJ}, {37, M::Zero},
};
constexpr Load l12[] = {
    {0x12174, F::Contribution}, {0x121a0, F::Base}, {0x121d0, F::Geometry}, {0x12204, F::Base},
    {0x1224c, F::Primitive},
};
constexpr Load l13[] = {
    {0x11ce4, F::Contribution}, {0x11d1c, F::Base}, {0x11d4c, F::Geometry}, {0x11e10, F::InstanceId},
};
constexpr Named n12[] = {{32, M::Offset}, {33, M::Offset}, {52, M::Instance}};
constexpr size_t a7[] = {0x12dec};
constexpr Named n13[] = {
    {36, M::Hit}, {42, M::Instance}, {35, M::CommittedTOrEntry}, {24, M::BaryI}, {23, M::BaryJ}, {37, M::Zero},
};
constexpr Load l14[] = {
    {0x13e04, F::Contribution}, {0x13e30, F::Base}, {0x13e60, F::Geometry}, {0x13e94, F::Base},
    {0x13edc, F::Primitive},
};
constexpr Load l15[] = {
    {0x13974, F::Contribution}, {0x139ac, F::Base}, {0x139dc, F::Geometry}, {0x13aa0, F::InstanceId},
};
constexpr size_t a8[] = {0x163a4};
constexpr Named n14[] = {
    {25, M::Hit}, {26, M::Instance}, {24, M::CommittedTOrEntry}, {12, M::BaryI}, {11, M::BaryJ}, {30, M::Zero},
};
constexpr Load l16[] = {
    {0x1740c, F::Contribution}, {0x17438, F::Base}, {0x17468, F::Geometry}, {0x17498, F::Base},
    {0x174e4, F::Primitive},
};
constexpr Named n15[] = {{52, M::T}, {38, M::Hit}};
constexpr Load l17[] = {
    {0x16f5c, F::Contribution}, {0x16f94, F::Base}, {0x16fc4, F::Geometry}, {0x17088, F::InstanceId},
};
constexpr Named n16[] = {{24, M::Offset}, {25, M::Offset}, {49, M::Instance}};
constexpr size_t a9[] = {0x18108};
constexpr Load l18[] = {
    {0x19174, F::Contribution}, {0x191a0, F::Base}, {0x191d0, F::Geometry}, {0x19200, F::Base},
    {0x1924c, F::Primitive},
};
constexpr Load l19[] = {
    {0x18cc4, F::Contribution}, {0x18cfc, F::Base}, {0x18d2c, F::Geometry}, {0x18df0, F::InstanceId},
};
constexpr Named n17[] = {{24, M::Offset}, {25, M::Offset}, {48, M::Instance}};
constexpr size_t a10[] = {0x1b3e4};
constexpr Named n18[] = {
    {20, M::Hit}, {25, M::Instance}, {15, M::CommittedTOrEntry}, {12, M::BaryI}, {11, M::BaryJ}, {24, M::Zero},
};
constexpr Load l20[] = {
    {0x1c3fc, F::Contribution}, {0x1c428, F::Base}, {0x1c458, F::Geometry}, {0x1c488, F::Base},
    {0x1c4d4, F::Primitive},
};
constexpr Named n19[] = {{49, M::T}, {35, M::Hit}};
constexpr Load l21[] = {
    {0x1bf6c, F::Contribution}, {0x1bfa4, F::Base}, {0x1bfd4, F::Geometry}, {0x1c098, F::InstanceId},
};
constexpr Named n20[] = {{28, M::Offset}, {29, M::Offset}, {48, M::Instance}};
constexpr size_t a11[] = {0x1d080};
constexpr Named n21[] = {
    {20, M::Hit}, {27, M::Instance}, {15, M::CommittedTOrEntry}, {12, M::BaryI}, {11, M::BaryJ}, {24, M::Zero},
};
constexpr Load l22[] = {
    {0x1e094, F::Contribution}, {0x1e0c0, F::Base}, {0x1e0f0, F::Geometry}, {0x1e120, F::Base},
    {0x1e16c, F::Primitive},
};
constexpr Load l23[] = {
    {0x1dc04, F::Contribution}, {0x1dc3c, F::Base}, {0x1dc6c, F::Geometry}, {0x1dd30, F::InstanceId},
};
constexpr Named n22[] = {{26, M::Offset}, {27, M::Offset}, {44, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x1eb0, .exit = 0x2dc0, .test = 0x1f08, .bottom = 0x2664, .ray = {34, 40, 41, 42, 29, 32, 33},
         .view = 0x1a50, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 39, .mask = 0xa0, .tmin = Tmin::reg_at(44, 0x292c), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2970, .j = 0x2bb4, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x3c18, .exit = 0x4b38, .test = 0x3c70, .bottom = 0x43dc, .ray = {34, 40, 41, 42, 29, 32, 33},
         .view = 0x1a50, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 39, .mask = 0xa0, .tmin = Tmin::reg_at(44, 0x46a4), .outputs = n3, .loads = l2,
         .body = Body{.c = 0x46e8, .j = 0x492c, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l3, .scalars = n4}},
    Site{.entry = 0x6f08, .exit = 0x7de0, .test = 0x6f60, .bottom = 0x7680, .ray = {35, 46, 47, 48, 27, 28, 30},
         .view = 0x1a50, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 41, .mask = 0xa0, .tmin = Tmin::reg_at(42, 0x7954), .outputs = n5, .loads = l4,
         .body = Body{.c = 0x7998, .j = 0x7bdc, .decision = 68, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l5, .scalars = n7}},
    Site{.entry = 0x8b98, .exit = 0x9a80, .test = 0x8bf0, .bottom = 0x9320, .ray = {35, 46, 47, 48, 27, 28, 30},
         .view = 0x1a50, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 40, .mask = 0xa0, .tmin = Tmin::reg_at(41, 0x95f4), .outputs = n8, .loads = l6,
         .body = Body{.c = 0x9638, .j = 0x987c, .decision = 68, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l7, .scalars = n9}},
    Site{.entry = 0xc1d8, .exit = 0xd0e8, .test = 0xc230, .bottom = 0xc98c, .ray = {34, 40, 41, 42, 32, 33, 29},
         .view = 0xbd7c, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 39, .mask = 0xa0, .tmin = Tmin::reg_at(44, 0xcc54), .outputs = n10, .loads = l8,
         .body = Body{.c = 0xcc98, .j = 0xcedc, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l9, .scalars = n2}},
    Site{.entry = 0xdf40, .exit = 0xee50, .test = 0xdf98, .bottom = 0xe6f4, .ray = {34, 40, 41, 42, 32, 33, 29},
         .view = 0xbd7c, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 39, .mask = 0xa0, .tmin = Tmin::reg_at(44, 0xe9bc), .outputs = n3, .loads = l10,
         .body = Body{.c = 0xea00, .j = 0xec44, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l11, .scalars = n4}},
    Site{.entry = 0x11220, .exit = 0x120f8, .test = 0x11278, .bottom = 0x11998, .ray = {35, 46, 47, 48, 28, 30, 27},
         .view = 0xbd7c, .roots = a6, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 41, .mask = 0xa0, .tmin = Tmin::reg_at(42, 0x11c6c), .outputs = n11, .loads = l12,
         .body = Body{.c = 0x11cb0, .j = 0x11ef4, .decision = 68, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l13, .scalars = n12}},
    Site{.entry = 0x12eb0, .exit = 0x13d88, .test = 0x12f08, .bottom = 0x13628, .ray = {35, 46, 47, 48, 28, 30, 27},
         .view = 0xbd7c, .roots = a7, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 40, .mask = 0xa0, .tmin = Tmin::reg_at(41, 0x138fc), .outputs = n13, .loads = l14,
         .body = Body{.c = 0x13940, .j = 0x13b84, .decision = 68, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l15, .scalars = n9}},
    Site{.entry = 0x16468, .exit = 0x17378, .test = 0x164c0, .bottom = 0x16c1c, .ray = {24, 14, 32, 33, 21, 22, 23},
         .view = 0x1600c, .roots = a8, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 29, .mask = 0xa0, .tmin = Tmin::reg_at(31, 0x16ee4), .outputs = n14, .loads = l16,
         .body = Body{.c = 0x16f28, .j = 0x1716c, .decision = 56, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n15, .loads = l17, .scalars = n16}},
    Site{.entry = 0x181d0, .exit = 0x190e0, .test = 0x18228, .bottom = 0x18984, .ray = {24, 14, 32, 33, 21, 22, 23},
         .view = 0x1600c, .roots = a9, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 29, .mask = 0xa0, .tmin = Tmin::reg_at(31, 0x18c4c), .outputs = n14, .loads = l18,
         .body = Body{.c = 0x18c90, .j = 0x18ed4, .decision = 56, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n15, .loads = l19, .scalars = n17}},
    Site{.entry = 0x1b4a8, .exit = 0x1c380, .test = 0x1b500, .bottom = 0x1bc20, .ray = {15, 7, 19, 33, 8, 9, 10},
         .view = 0x1600c, .roots = a10, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 28, .mask = 0xa0, .tmin = Tmin::reg_at(29, 0x1bef4), .outputs = n18, .loads = l20,
         .body = Body{.c = 0x1bf38, .j = 0x1c17c, .decision = 53, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n19, .loads = l21, .scalars = n20}},
    Site{.entry = 0x1d140, .exit = 0x1e018, .test = 0x1d198, .bottom = 0x1d8b8, .ray = {15, 7, 19, 33, 8, 9, 10},
         .view = 0x1600c, .roots = a11, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 28, .mask = 0xa0, .tmin = Tmin::reg_at(29, 0x1db8c), .outputs = n21, .loads = l22,
         .body = Body{.c = 0x1dbd0, .j = 0x1de14, .decision = 53, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n19, .loads = l23, .scalars = n22}},
};
}  // namespace p_534b3645

// 1 walk (32-bit node tests).
namespace p_559d9f01 {
constexpr size_t a0[] = {0x143c};
constexpr Named n0[] = {{17, M::Hit}, {24, M::Zero}, {15, M::CommittedTOrEntry}};
constexpr Site sites[] = {
    Site{.entry = 0x14a8, .exit = 0x20b8, .test = 0x1500, .bottom = 0x1c28, .ray = {15, 11, 14, 13, 28, 20, 59},
         .view = 0x13d8, .roots = a0,
         .flags = FORCE_OPAQUE | ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES, .mask = 0xc0,
         .tmin = Tmin::constant(0.0f), .outputs = n0},
};
}  // namespace p_559d9f01

// 1 walk (64-bit node tests).
namespace p_5f13c955 {
constexpr size_t a0[] = {0x17c};
constexpr Named n0[] = {{10, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x3c8, .exit = 0xad0, .test = 0x618, .ray = {12, 16, 41, 46, 24, 40, 23}, .view = 0x5c, .roots = a0,
         .flags = FORCE_OPAQUE | ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0x40, .tmin = Tmin::constant(0.0f),
         .outputs = n0},
};
}  // namespace p_5f13c955

// 1 walk (64-bit node tests).
namespace p_645f9200 {
constexpr size_t a0[] = {0x6b4};
constexpr Named n0[] = {
    {21, M::Hit}, {22, M::Instance}, {17, M::CommittedTOrEntry}, {18, M::HitKind}, {19, M::BaryI}, {20, M::BaryJ},
    {37, M::Zero},
};
constexpr Load l0[] = {
    {0xf44, F::Base}, {0xf74, F::Geometry}, {0xfbc, F::InstanceIndex}, {0xfe8, F::Base}, {0x1034, F::Primitive},
};
constexpr Site sites[] = {
    Site{.entry = 0x708, .exit = 0xea8, .test = 0x984, .ray = {17, 28, 29, 30, 31, 32, 33}, .view = 0x610,
         .roots = a0, .flags = FORCE_OPAQUE | CULL_BACK_FACING_TRIANGLES, .mask = 0xc0, .tmin = Tmin::constant(0.0f),
         .outputs = n0, .loads = l0},
};
}  // namespace p_645f9200

// 18 walks (32-bit node tests), each with a candidate body.
namespace p_693d1d78 {
constexpr size_t a0[] = {0x1e20};
constexpr Named n0[] = {
    {39, M::BaryJ}, {40, M::BaryI}, {43, M::Zero}, {44, M::Hit}, {45, M::Instance}, {47, M::CommittedTOrEntry},
    {49, M::HitKind},
};
constexpr Load l0[] = {{0x2da4, F::Contribution}, {0x2dc8, F::Base}, {0x2dfc, F::Geometry}};
constexpr Named n1[] = {{69, M::T}, {52, M::Hit}};
constexpr Load l1[] = {{0x2928, F::Contribution}, {0x295c, F::Base}, {0x298c, F::Geometry}, {0x2a50, F::InstanceId}};
constexpr Named n2[] = {{8, M::Offset}, {18, M::Offset}, {19, M::Offset}, {46, M::Instance}};
constexpr uint8_t g0[] = {1, 2};
constexpr size_t a1[] = {0x2eb0};
constexpr Named n3[] = {
    {39, M::BaryJ}, {40, M::BaryI}, {43, M::Zero}, {44, M::Hit}, {45, M::Instance}, {49, M::CommittedTOrEntry},
};
constexpr Named n4[] = {{71, M::T}, {56, M::Hit}};
constexpr Load l2[] = {{0x39b4, F::Contribution}, {0x39ec, F::Base}, {0x3a1c, F::Geometry}, {0x3ae0, F::InstanceId}};
constexpr Named n5[] = {{22, M::Offset}, {23, M::Offset}, {46, M::Instance}};
constexpr uint8_t g1[] = {0, 2};
constexpr size_t a2[] = {0x3e3c};
constexpr Named n6[] = {
    {39, M::BaryJ}, {40, M::BaryI}, {43, M::Zero}, {44, M::Hit}, {45, M::Instance}, {47, M::CommittedTOrEntry},
};
constexpr Load l3[] = {
    {0x4e1c, F::Contribution}, {0x4e48, F::Base}, {0x4e78, F::Geometry}, {0x4ea8, F::Base}, {0x4ef4, F::Primitive},
};
constexpr Named n7[] = {{68, M::T}, {55, M::Hit}};
constexpr Load l4[] = {{0x497c, F::Contribution}, {0x49b4, F::Base}, {0x49e4, F::Geometry}, {0x4aa8, F::InstanceId}};
constexpr Named n8[] = {{28, M::Offset}, {29, M::Offset}, {46, M::Instance}};
constexpr uint8_t g2[] = {0, 1};
constexpr size_t a3[] = {0x5b24};
constexpr Named n9[] = {
    {39, M::BaryI}, {40, M::BaryJ}, {43, M::Zero}, {44, M::Hit}, {45, M::Instance}, {47, M::CommittedTOrEntry},
    {49, M::HitKind},
};
constexpr Load l5[] = {{0x6aa4, F::Contribution}, {0x6ac8, F::Base}, {0x6afc, F::Geometry}};
constexpr Load l6[] = {{0x6658, F::Contribution}, {0x668c, F::Base}, {0x66bc, F::Geometry}, {0x6750, F::InstanceId}};
constexpr Named n10[] = {{8, M::Offset}, {30, M::Offset}, {31, M::Offset}, {70, M::Instance}};
constexpr uint8_t g3[] = {4, 5};
constexpr size_t a4[] = {0x6ba4};
constexpr Named n11[] = {
    {39, M::BaryI}, {40, M::BaryJ}, {43, M::Zero}, {44, M::Hit}, {45, M::Instance}, {49, M::CommittedTOrEntry},
};
constexpr Load l7[] = {{0x76a4, F::Contribution}, {0x76dc, F::Base}, {0x770c, F::Geometry}, {0x77a0, F::InstanceId}};
constexpr Named n12[] = {{34, M::Offset}, {35, M::Offset}, {78, M::Instance}};
constexpr uint8_t g4[] = {3, 5};
constexpr size_t a5[] = {0x7b04};
constexpr Named n13[] = {
    {39, M::BaryI}, {40, M::BaryJ}, {43, M::Zero}, {44, M::Hit}, {45, M::Instance}, {47, M::CommittedTOrEntry},
};
constexpr Load l8[] = {
    {0x8af4, F::Contribution}, {0x8b20, F::Base}, {0x8b50, F::Geometry}, {0x8b80, F::Base}, {0x8bcc, F::Primitive},
};
constexpr Load l9[] = {{0x867c, F::Contribution}, {0x86b4, F::Base}, {0x86e4, F::Geometry}, {0x8778, F::InstanceId}};
constexpr Named n14[] = {{36, M::Offset}, {37, M::Offset}, {72, M::Instance}};
constexpr uint8_t g5[] = {3, 4};
constexpr size_t a6[] = {0xd0dc};
constexpr Load l10[] = {{0xe05c, F::Contribution}, {0xe080, F::Base}, {0xe0b4, F::Geometry}};
constexpr Load l11[] = {{0xdbe0, F::Contribution}, {0xdc14, F::Base}, {0xdc44, F::Geometry}, {0xdd08, F::InstanceId}};
constexpr uint8_t g6[] = {7, 8};
constexpr size_t a7[] = {0xe168};
constexpr Named n15[] = {
    {39, M::BaryJ}, {40, M::BaryI}, {43, M::Zero}, {44, M::Hit}, {45, M::Instance}, {50, M::CommittedTOrEntry},
};
constexpr Named n16[] = {{72, M::T}, {56, M::Hit}};
constexpr Load l12[] = {{0xec6c, F::Contribution}, {0xeca4, F::Base}, {0xecd4, F::Geometry}, {0xed98, F::InstanceId}};
constexpr Named n17[] = {{22, M::Offset}, {23, M::Offset}, {47, M::Instance}};
constexpr uint8_t g7[] = {6, 8};
constexpr size_t a8[] = {0xf0f4};
constexpr Load l13[] = {
    {0x100d4, F::Contribution}, {0x10100, F::Base}, {0x10130, F::Geometry}, {0x10160, F::Base},
    {0x101ac, F::Primitive},
};
constexpr Load l14[] = {{0xfc34, F::Contribution}, {0xfc6c, F::Base}, {0xfc9c, F::Geometry}, {0xfd60, F::InstanceId}};
constexpr Named n18[] = {{28, M::Offset}, {29, M::Offset}, {44, M::Instance}};
constexpr uint8_t g8[] = {6, 7};
constexpr size_t a9[] = {0x10ddc};
constexpr Load l15[] = {{0x11d5c, F::Contribution}, {0x11d80, F::Base}, {0x11db4, F::Geometry}};
constexpr Load l16[] = {
    {0x118e0, F::Contribution}, {0x11914, F::Base}, {0x11944, F::Geometry}, {0x11a08, F::InstanceId},
};
constexpr uint8_t g9[] = {10, 11};
constexpr size_t a10[] = {0x11e68};
constexpr Load l17[] = {
    {0x1296c, F::Contribution}, {0x129a4, F::Base}, {0x129d4, F::Geometry}, {0x12a98, F::InstanceId},
};
constexpr uint8_t g10[] = {9, 11};
constexpr size_t a11[] = {0x12df4};
constexpr Load l18[] = {
    {0x13dfc, F::Contribution}, {0x13e28, F::Base}, {0x13e58, F::Geometry}, {0x13e88, F::Base},
    {0x13ed4, F::Primitive},
};
constexpr Load l19[] = {
    {0x1395c, F::Contribution}, {0x13994, F::Base}, {0x139c4, F::Geometry}, {0x13a88, F::InstanceId},
};
constexpr Named n19[] = {{24, M::Offset}, {25, M::Offset}, {44, M::Instance}};
constexpr uint8_t g11[] = {9, 10};
constexpr size_t a12[] = {0x18378};
constexpr Named n20[] = {
    {28, M::BaryI}, {29, M::BaryJ}, {32, M::Zero}, {33, M::Hit}, {34, M::Instance}, {36, M::CommittedTOrEntry},
    {38, M::HitKind},
};
constexpr Load l20[] = {{0x192dc, F::Contribution}, {0x19300, F::Base}, {0x19334, F::Geometry}};
constexpr Named n21[] = {{58, M::T}, {41, M::Hit}};
constexpr Load l21[] = {
    {0x18e90, F::Contribution}, {0x18ec4, F::Base}, {0x18ef4, F::Geometry}, {0x18f88, F::InstanceId},
};
constexpr Named n22[] = {{8, M::Offset}, {30, M::Offset}, {31, M::Offset}, {63, M::Instance}};
constexpr uint8_t g12[] = {13, 14};
constexpr size_t a13[] = {0x193dc};
constexpr Named n23[] = {
    {28, M::BaryI}, {29, M::BaryJ}, {32, M::Zero}, {33, M::Hit}, {34, M::Instance}, {38, M::CommittedTOrEntry},
};
constexpr Named n24[] = {{61, M::T}, {45, M::Hit}};
constexpr Load l22[] = {
    {0x19edc, F::Contribution}, {0x19f14, F::Base}, {0x19f44, F::Geometry}, {0x19fd8, F::InstanceId},
};
constexpr Named n25[] = {{34, M::Offset}, {35, M::Offset}, {67, M::Instance}};
constexpr uint8_t g13[] = {12, 14};
constexpr size_t a14[] = {0x1a33c};
constexpr Named n26[] = {
    {28, M::BaryI}, {29, M::BaryJ}, {32, M::Zero}, {33, M::Hit}, {34, M::Instance}, {36, M::CommittedTOrEntry},
};
constexpr Load l23[] = {
    {0x1b31c, F::Contribution}, {0x1b348, F::Base}, {0x1b378, F::Geometry}, {0x1b3a8, F::Base},
    {0x1b3f4, F::Primitive},
};
constexpr Named n27[] = {{57, M::T}, {44, M::Hit}};
constexpr Load l24[] = {
    {0x1aea4, F::Contribution}, {0x1aedc, F::Base}, {0x1af0c, F::Geometry}, {0x1afa0, F::InstanceId},
};
constexpr Named n28[] = {{36, M::Offset}, {37, M::Offset}, {65, M::Instance}};
constexpr uint8_t g14[] = {12, 13};
constexpr size_t a15[] = {0x1c00c};
constexpr Named n29[] = {
    {28, M::BaryJ}, {29, M::BaryI}, {32, M::Zero}, {33, M::Hit}, {34, M::Instance}, {36, M::CommittedTOrEntry},
    {38, M::HitKind},
};
constexpr Load l25[] = {{0x1cf74, F::Contribution}, {0x1cf98, F::Base}, {0x1cfcc, F::Geometry}};
constexpr Load l26[] = {
    {0x1cb30, F::Contribution}, {0x1cb64, F::Base}, {0x1cb94, F::Geometry}, {0x1cc28, F::InstanceId},
};
constexpr Named n30[] = {{8, M::Offset}, {30, M::Offset}, {31, M::Offset}, {62, M::Instance}};
constexpr uint8_t g15[] = {16, 17};
constexpr size_t a16[] = {0x1d074};
constexpr Named n31[] = {
    {28, M::BaryJ}, {29, M::BaryI}, {32, M::Zero}, {33, M::Hit}, {34, M::Instance}, {40, M::CommittedTOrEntry},
};
constexpr Load l27[] = {
    {0x1db74, F::Contribution}, {0x1dbac, F::Base}, {0x1dbdc, F::Geometry}, {0x1dc70, F::InstanceId},
};
constexpr Named n32[] = {{34, M::Offset}, {35, M::Offset}, {66, M::Instance}};
constexpr uint8_t g16[] = {15, 17};
constexpr size_t a17[] = {0x1dfd4};
constexpr Named n33[] = {
    {28, M::BaryJ}, {29, M::BaryI}, {32, M::Zero}, {33, M::Hit}, {34, M::Instance}, {36, M::CommittedTOrEntry},
};
constexpr Load l28[] = {
    {0x1ef8c, F::Contribution}, {0x1efb8, F::Base}, {0x1efe8, F::Geometry}, {0x1f018, F::Base},
    {0x1f064, F::Primitive},
};
constexpr Load l29[] = {
    {0x1eb14, F::Contribution}, {0x1eb4c, F::Base}, {0x1eb7c, F::Geometry}, {0x1ec10, F::InstanceId},
};
constexpr Named n34[] = {{40, M::Offset}, {41, M::Offset}, {63, M::Instance}};
constexpr uint8_t g17[] = {15, 16};
constexpr Site sites[] = {
    Site{.entry = 0x1ea0, .exit = 0x2d48, .test = 0x1ef8, .bottom = 0x2600, .ray = {47, 36, 37, 38, 31, 32, 33},
         .view = 0x1d68, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x2870), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x28f8, .j = 0x2b2c, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2},
         .group = g0},
    Site{.entry = 0x2f38, .exit = 0x3dc0, .test = 0x2f90, .bottom = 0x36cc, .ray = {49, 50, 47, 34, 31, 32, 33},
         .view = 0x1d68, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x3930), .outputs = n3,
         .body = Body{.c = 0x3990, .j = 0x3bbc, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l2, .scalars = n5},
         .group = g1},
    Site{.entry = 0x3eb8, .exit = 0x4d88, .test = 0x3f10, .bottom = 0x4630, .ray = {47, 36, 37, 38, 31, 32, 33},
         .view = 0x3dec, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 48, .mask = 0xa0, .tmin = Tmin::reg_at(41, 0x4904), .outputs = n6, .loads = l3,
         .body = Body{.c = 0x4948, .j = 0x4b84, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l4, .scalars = n8},
         .group = g2},
    Site{.entry = 0x5bc0, .exit = 0x6a48, .test = 0x5c18, .bottom = 0x6330, .ray = {47, 36, 37, 38, 31, 32, 33},
         .view = 0x5a74, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x65a0), .outputs = n9, .loads = l5,
         .body = Body{.c = 0x6628, .j = 0x6824, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l6, .scalars = n10},
         .group = g3},
    Site{.entry = 0x6c28, .exit = 0x7a88, .test = 0x6c80, .bottom = 0x73bc, .ray = {49, 50, 47, 34, 31, 32, 33},
         .view = 0x5a74, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x7620), .outputs = n11,
         .body = Body{.c = 0x7680, .j = 0x7884, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l7, .scalars = n12},
         .group = g4},
    Site{.entry = 0x7b80, .exit = 0x8a60, .test = 0x7bd8, .bottom = 0x833c, .ray = {47, 36, 37, 38, 31, 32, 33},
         .view = 0x7ab4, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 48, .mask = 0xa0, .tmin = Tmin::reg_at(41, 0x8604), .outputs = n13, .loads = l8,
         .body = Body{.c = 0x8648, .j = 0x885c, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l9, .scalars = n14},
         .group = g5},
    Site{.entry = 0xd158, .exit = 0xe000, .test = 0xd1b0, .bottom = 0xd8b8, .ray = {47, 36, 37, 38, 31, 32, 33},
         .view = 0xd024, .roots = a6, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0xdb28), .outputs = n0, .loads = l10,
         .body = Body{.c = 0xdbb0, .j = 0xdde4, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l11, .scalars = n2},
         .group = g6},
    Site{.entry = 0xe1f0, .exit = 0xf078, .test = 0xe248, .bottom = 0xe984, .ray = {50, 49, 47, 34, 31, 32, 33},
         .view = 0xd024, .roots = a7, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0xebe8), .outputs = n15,
         .body = Body{.c = 0xec48, .j = 0xee74, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n16, .loads = l12, .scalars = n17},
         .group = g7},
    Site{.entry = 0xf170, .exit = 0x10040, .test = 0xf1c8, .bottom = 0xf8e8, .ray = {47, 36, 37, 38, 31, 32, 33},
         .view = 0xf0a4, .roots = a8, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 48, .mask = 0xa0, .tmin = Tmin::reg_at(41, 0xfbbc), .outputs = n6, .loads = l13,
         .body = Body{.c = 0xfc00, .j = 0xfe3c, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l14, .scalars = n18},
         .group = g8},
    Site{.entry = 0x10e58, .exit = 0x11d00, .test = 0x10eb0, .bottom = 0x115b8, .ray = {47, 36, 37, 38, 31, 32, 33},
         .view = 0x10d24, .roots = a9, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x11828), .outputs = n0, .loads = l15,
         .body = Body{.c = 0x118b0, .j = 0x11ae4, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l16, .scalars = n2},
         .group = g9},
    Site{.entry = 0x11ef0, .exit = 0x12d78, .test = 0x11f48, .bottom = 0x12684, .ray = {50, 49, 47, 34, 31, 32, 33},
         .view = 0x10d24, .roots = a10, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(48, 0x128e8), .outputs = n15,
         .body = Body{.c = 0x12948, .j = 0x12b74, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n16, .loads = l17, .scalars = n5},
         .group = g10},
    Site{.entry = 0x12e70, .exit = 0x13d68, .test = 0x12ec8, .bottom = 0x1361c, .ray = {47, 36, 37, 38, 31, 32, 33},
         .view = 0x12da4, .roots = a11, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 48, .mask = 0xa0, .tmin = Tmin::reg_at(41, 0x138e4), .outputs = n6, .loads = l18,
         .body = Body{.c = 0x13928, .j = 0x13b64, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l19, .scalars = n19},
         .group = g11},
    Site{.entry = 0x18408, .exit = 0x19280, .test = 0x18460, .bottom = 0x18b68, .ray = {36, 25, 26, 27, 20, 21, 22},
         .view = 0x182c8, .roots = a12, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(37, 0x18dd8), .outputs = n20, .loads = l20,
         .body = Body{.c = 0x18e60, .j = 0x19064, .decision = 61, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n21, .loads = l21, .scalars = n22},
         .group = g12},
    Site{.entry = 0x19460, .exit = 0x1a2c0, .test = 0x194b8, .bottom = 0x19bf4, .ray = {38, 39, 36, 23, 20, 21, 22},
         .view = 0x182c8, .roots = a13, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(37, 0x19e58), .outputs = n23,
         .body = Body{.c = 0x19eb8, .j = 0x1a0bc, .decision = 63, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n24, .loads = l22, .scalars = n25},
         .group = g13},
    Site{.entry = 0x1a3b8, .exit = 0x1b288, .test = 0x1a410, .bottom = 0x1ab64, .ray = {36, 25, 26, 27, 20, 21, 22},
         .view = 0x1a2ec, .roots = a14, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 37, .mask = 0xa0, .tmin = Tmin::reg_at(30, 0x1ae2c), .outputs = n26, .loads = l23,
         .body = Body{.c = 0x1ae70, .j = 0x1b084, .decision = 61, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n27, .loads = l24, .scalars = n28},
         .group = g14},
    Site{.entry = 0x1c0a8, .exit = 0x1cf18, .test = 0x1c100, .bottom = 0x1c808, .ray = {36, 25, 26, 27, 20, 21, 22},
         .view = 0x1bf5c, .roots = a15, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(37, 0x1ca78), .outputs = n29, .loads = l25,
         .body = Body{.c = 0x1cb00, .j = 0x1ccfc, .decision = 61, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n21, .loads = l26, .scalars = n30},
         .group = g15},
    Site{.entry = 0x1d0f8, .exit = 0x1df58, .test = 0x1d150, .bottom = 0x1d88c, .ray = {40, 38, 36, 23, 20, 21, 22},
         .view = 0x1bf5c, .roots = a16, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(37, 0x1daf0), .outputs = n31,
         .body = Body{.c = 0x1db50, .j = 0x1dd54, .decision = 63, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n24, .loads = l27, .scalars = n32},
         .group = g16},
    Site{.entry = 0x1e050, .exit = 0x1eef8, .test = 0x1e0a8, .bottom = 0x1e7c8, .ray = {36, 25, 26, 27, 20, 21, 22},
         .view = 0x1df84, .roots = a17, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 37, .mask = 0xa0, .tmin = Tmin::reg_at(30, 0x1ea9c), .outputs = n33, .loads = l28,
         .body = Body{.c = 0x1eae0, .j = 0x1ecf4, .decision = 61, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n27, .loads = l29, .scalars = n34},
         .group = g17},
};
}  // namespace p_693d1d78

// 7 walks (64-bit node tests), each with a candidate body; the committed triangle's corners and matrix.
namespace p_6d7fe774 {
constexpr size_t a0[] = {0x834};
constexpr Named n0[] = {
    {32, M::Hit}, {37, M::Instance}, {22, M::CommittedTOrEntry}, {31, M::HitKind}, {29, M::BaryI}, {30, M::BaryJ},
    {33, M::Zero},
};
constexpr Load l0[] = {
    {0x1ca8, F::Contribution}, {0x1cd8, F::Base}, {0x1d08, F::Geometry}, {0x1d54, F::Base}, {0x1d84, F::Geometry},
    {0x1dd0, F::Base}, {0x1e04, F::TriangleOrder}, {0x1ea0, F::Scale}, {0x1ee0, corner(0)}, {0x1ee8, corner(3)},
    {0x1ef0, corner(6)}, {0x210c, object_to_world(0)}, {0x2120, object_to_world(4)}, {0x212c, object_to_world(8)},
    {0x21ac, F::InstanceIndex}, {0x21d8, F::Base}, {0x2220, F::Primitive},
};
constexpr Named n1[] = {
    {52, M::T}, {62, M::HitKind}, {25, M::Hit}, {35, M::Instance}, {60, M::BaryI}, {61, M::BaryJ},
};
constexpr Load l1[] = {
    {0x11f4, F::Contribution}, {0x1220, F::Base}, {0x1250, F::Geometry}, {0x12f4, F::InstanceId},
    {0x13b0, F::InstanceId}, {0x1400, F::Base}, {0x1430, F::Geometry}, {0x1490, F::Base}, {0x14d8, F::Primitive},
};
constexpr size_t a1[] = {0x2458};
constexpr Named n2[] = {
    {33, M::Hit}, {37, M::Instance}, {39, M::CommittedTOrEntry}, {32, M::HitKind}, {28, M::BaryI}, {29, M::BaryJ},
    {38, M::Zero},
};
constexpr Load l2[] = {
    {0x73fc, F::Contribution}, {0x742c, F::Base}, {0x7460, F::Geometry}, {0x74a8, F::Base}, {0x74dc, F::Geometry},
    {0x7520, F::Base}, {0x7560, F::Scale}, {0x7568, F::TriangleOrder}, {0x7640, corner(0)}, {0x765c, corner(3)},
    {0x7664, corner(6)}, {0x7874, object_to_world(0)}, {0x788c, object_to_world(4)}, {0x7898, object_to_world(8)},
    {0x7918, F::InstanceIndex}, {0x7944, F::Base}, {0x798c, F::Primitive},
};
constexpr Named n3[] = {
    {57, M::T}, {67, M::HitKind}, {21, M::Hit}, {41, M::Instance}, {65, M::BaryI}, {66, M::BaryJ},
};
constexpr Load l3[] = {
    {0x2b8c, F::Contribution}, {0x2bb8, F::Base}, {0x2be8, F::Geometry}, {0x2c84, F::InstanceId}, {0x2d0c, F::Base},
    {0x2d54, F::Primitive}, {0x2dd4, F::InstanceId}, {0x2e70, F::InstanceId}, {0x2ec0, F::Base},
    {0x2ef0, F::Geometry}, {0x2f4c, F::Base}, {0x2f98, F::Primitive},
};
constexpr uint8_t g0[] = {4};
constexpr size_t a2[] = {0xab8};
constexpr Named n4[] = {
    {31, M::Hit}, {33, M::Instance}, {22, M::CommittedTOrEntry}, {30, M::HitKind}, {28, M::BaryI}, {29, M::BaryJ},
    {32, M::Zero},
};
constexpr Load l4[] = {
    {0x4848, F::Contribution}, {0x4878, F::Base}, {0x48a8, F::Geometry}, {0x48f4, F::Base}, {0x4924, F::Geometry},
    {0x4970, F::Base}, {0x49a4, F::Scale}, {0x49ac, F::TriangleOrder}, {0x4a80, corner(0)}, {0x4a88, corner(3)},
    {0x4a98, corner(6)}, {0x4ca8, object_to_world(0)}, {0x4cbc, object_to_world(4)}, {0x4cc8, object_to_world(8)},
    {0x4d48, F::InstanceIndex}, {0x4d74, F::Base}, {0x4dbc, F::Primitive},
};
constexpr Named n5[] = {
    {51, M::T}, {61, M::HitKind}, {25, M::Hit}, {35, M::Instance}, {59, M::BaryI}, {60, M::BaryJ},
};
constexpr Load l5[] = {
    {0x3e84, F::Contribution}, {0x3eb0, F::Base}, {0x3ee0, F::Geometry}, {0x3fb0, F::Base}, {0x3ff8, F::Primitive},
    {0x460c, F::InstanceId},
};
constexpr size_t a3[] = {0x4ff4};
constexpr Named n6[] = {
    {33, M::Hit}, {37, M::Instance}, {38, M::CommittedTOrEntry}, {32, M::HitKind}, {28, M::BaryI}, {29, M::BaryJ},
    {36, M::Zero},
};
constexpr Load l6[] = {
    {0x8a50, F::Contribution}, {0x8a80, F::Base}, {0x8ab4, F::Geometry}, {0x8afc, F::Base}, {0x8b30, F::Geometry},
    {0x8b7c, F::Base}, {0x8bc0, F::Scale}, {0x8bc8, F::TriangleOrder}, {0x8c9c, corner(0)}, {0x8ca4, corner(3)},
    {0x8cb8, corner(6)}, {0x8ec8, object_to_world(0)}, {0x8ee0, object_to_world(4)}, {0x8eec, object_to_world(8)},
    {0x8f6c, F::InstanceIndex}, {0x8f98, F::Base}, {0x8fe0, F::Primitive},
};
constexpr Named n7[] = {
    {56, M::T}, {66, M::HitKind}, {21, M::Hit}, {40, M::Instance}, {64, M::BaryI}, {65, M::BaryJ},
};
constexpr Load l7[] = {
    {0x5724, F::Contribution}, {0x5750, F::Base}, {0x5780, F::Geometry}, {0x5854, F::Base}, {0x589c, F::Primitive},
    {0x5e9c, F::Base}, {0x5ee4, F::Primitive}, {0x5f64, F::InstanceId}, {0x5fcc, F::InstanceId},
};
constexpr uint8_t g1[] = {5};
constexpr size_t a4[] = {0x37a8};
constexpr Named n8[] = {
    {33, M::Hit}, {37, M::Instance}, {40, M::CommittedTOrEntry}, {32, M::HitKind}, {28, M::BaryI}, {29, M::BaryJ},
    {38, M::Zero},
};
constexpr Named n9[] = {
    {55, M::T}, {65, M::HitKind}, {39, M::Hit}, {41, M::Instance}, {63, M::BaryI}, {64, M::BaryJ},
};
constexpr Load l8[] = {
    {0x6904, F::Contribution}, {0x6930, F::Base}, {0x6960, F::Geometry}, {0x6a3c, F::InstanceId},
    {0x6ac0, F::InstanceId}, {0x6b10, F::Base}, {0x6b40, F::Geometry}, {0x6ba0, F::Base}, {0x6be8, F::Primitive},
};
constexpr uint8_t g2[] = {1};
constexpr size_t a5[] = {0x6238};
constexpr Named n10[] = {
    {33, M::Hit}, {37, M::Instance}, {40, M::CommittedTOrEntry}, {32, M::HitKind}, {28, M::BaryI}, {29, M::BaryJ},
    {36, M::Zero},
};
constexpr Named n11[] = {
    {54, M::T}, {64, M::HitKind}, {38, M::Hit}, {41, M::Instance}, {62, M::BaryI}, {63, M::BaryJ},
};
constexpr Load l9[] = {
    {0x8034, F::Contribution}, {0x8060, F::Base}, {0x8090, F::Geometry}, {0x8160, F::Base}, {0x81a8, F::Primitive},
    {0x87ac, F::InstanceId},
};
constexpr uint8_t g3[] = {3};
constexpr size_t a6[] = {0xa2f4};
constexpr Named n12[] = {{20, M::Hit}, {12, M::CommittedTOrEntry}, {52, M::Zero}};
constexpr Named n13[] = {{49, M::T}, {53, M::HitKind}, {55, M::Zero}, {16, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0xb88, .exit = 0x1c00, .test = 0xdf4, .ray = {22, 38, 39, 41, 42, 43, 49}, .view = 0x5fc,
         .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(52), .tmin = Tmin::constant(0.0f),
         .outputs = n0, .loads = l0,
         .body = Body{.c = 0x11bc, .j = 0x1a8c, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x2530, .exit = 0x36d0, .test = 0x278c, .ray = {39, 43, 44, 46, 47, 48, 55}, .view = 0x604,
         .roots = a1, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(52), .tmin = Tmin::constant(0.0f),
         .outputs = n2, .loads = l2,
         .body = Body{.c = 0x2b54, .j = 0x355c, .decision = 70, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n3, .loads = l3},
         .group = g0},
    Site{.entry = 0x3818, .exit = 0x47a0, .test = 0x3a84, .ray = {22, 37, 39, 40, 41, 42, 48}, .view = 0x5fc,
         .roots = a2, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(52), .tmin = Tmin::constant(0.0f),
         .outputs = n4, .loads = l4,
         .body = Body{.c = 0x3e4c, .j = 0x462c, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l5}},
    Site{.entry = 0x50c8, .exit = 0x6160, .test = 0x5324, .ray = {38, 42, 44, 45, 46, 48, 53}, .view = 0x604,
         .roots = a3, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(52), .tmin = Tmin::constant(0.0f),
         .outputs = n6, .loads = l6,
         .body = Body{.c = 0x56ec, .j = 0x5fec, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l7},
         .group = g1},
    Site{.entry = 0x62a8, .exit = 0x7320, .test = 0x6504, .ray = {40, 42, 43, 49, 50, 51, 52}, .view = 0x5fc,
         .roots = a4, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(52), .tmin = Tmin::constant(0.0f),
         .outputs = n8,
         .body = Body{.c = 0x68cc, .j = 0x71ac, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n9, .loads = l8},
         .group = g2},
    Site{.entry = 0x79d8, .exit = 0x8970, .test = 0x7c34, .ray = {40, 46, 47, 48, 49, 50, 51}, .view = 0x5fc,
         .roots = a5, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(52), .tmin = Tmin::constant(0.0f),
         .outputs = n10,
         .body = Body{.c = 0x7ffc, .j = 0x87fc, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n11, .loads = l9},
         .group = g3},
    Site{.entry = 0xa338, .exit = 0xaab8, .test = 0xa5a4, .ray = {12, 31, 33, 39, 30, 32, 38}, .view = 0xa274,
         .roots = a6, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n12,
         .body = Body{.c = 0xa954, .j = 0xa968, .decision = 53, .commit = {Commit::Ne, 0xfeu}, .candidates = n13}},
};
}  // namespace p_6d7fe774

// 18 walks (32-bit node tests), each with a candidate body.
namespace p_7ec122fc {
constexpr size_t a0[] = {0x1f34};
constexpr Named n0[] = {
    {47, M::BaryI}, {48, M::BaryJ}, {51, M::Zero}, {52, M::Hit}, {53, M::Instance}, {55, M::CommittedTOrEntry},
    {57, M::HitKind},
};
constexpr Load l0[] = {{0x2e94, F::Contribution}, {0x2eb8, F::Base}, {0x2eec, F::Geometry}};
constexpr Named n1[] = {{77, M::T}, {60, M::Hit}};
constexpr Load l1[] = {{0x2a48, F::Contribution}, {0x2a7c, F::Base}, {0x2aac, F::Geometry}, {0x2b40, F::InstanceId}};
constexpr Named n2[] = {{8, M::Offset}, {30, M::Offset}, {31, M::Offset}, {63, M::Instance}};
constexpr uint8_t g0[] = {1, 2};
constexpr size_t a1[] = {0x2f94};
constexpr Named n3[] = {
    {47, M::BaryI}, {48, M::BaryJ}, {51, M::Zero}, {52, M::Hit}, {53, M::Instance}, {58, M::CommittedTOrEntry},
};
constexpr Named n4[] = {{79, M::T}, {64, M::Hit}};
constexpr Load l2[] = {{0x3a94, F::Contribution}, {0x3acc, F::Base}, {0x3afc, F::Geometry}, {0x3b90, F::InstanceId}};
constexpr Named n5[] = {{34, M::Offset}, {35, M::Offset}, {78, M::Instance}};
constexpr uint8_t g1[] = {0, 2};
constexpr size_t a2[] = {0x3ef4};
constexpr Named n6[] = {
    {47, M::BaryI}, {48, M::BaryJ}, {51, M::Zero}, {52, M::Hit}, {53, M::Instance}, {55, M::CommittedTOrEntry},
};
constexpr Load l3[] = {
    {0x4eac, F::Contribution}, {0x4ed8, F::Base}, {0x4f08, F::Geometry}, {0x4f38, F::Base}, {0x4f84, F::Primitive},
};
constexpr Named n7[] = {{76, M::T}, {63, M::Hit}};
constexpr Load l4[] = {{0x4a34, F::Contribution}, {0x4a6c, F::Base}, {0x4a9c, F::Geometry}, {0x4b30, F::InstanceId}};
constexpr Named n8[] = {{40, M::Offset}, {41, M::Offset}, {70, M::Instance}};
constexpr uint8_t g2[] = {0, 1};
constexpr size_t a3[] = {0x5bac};
constexpr Named n9[] = {
    {47, M::BaryJ}, {48, M::BaryI}, {51, M::Zero}, {52, M::Hit}, {53, M::Instance}, {55, M::CommittedTOrEntry},
    {57, M::HitKind},
};
constexpr Load l5[] = {{0x6b2c, F::Contribution}, {0x6b50, F::Base}, {0x6b84, F::Geometry}};
constexpr Load l6[] = {{0x66e0, F::Contribution}, {0x6714, F::Base}, {0x6744, F::Geometry}, {0x67d8, F::InstanceId}};
constexpr Named n10[] = {{8, M::Offset}, {30, M::Offset}, {31, M::Offset}, {62, M::Instance}};
constexpr uint8_t g3[] = {4, 5};
constexpr size_t a4[] = {0x6c2c};
constexpr Named n11[] = {
    {47, M::BaryJ}, {48, M::BaryI}, {51, M::Zero}, {52, M::Hit}, {53, M::Instance}, {57, M::CommittedTOrEntry},
};
constexpr Load l7[] = {{0x772c, F::Contribution}, {0x7764, F::Base}, {0x7794, F::Geometry}, {0x7828, F::InstanceId}};
constexpr Named n12[] = {{34, M::Offset}, {35, M::Offset}, {73, M::Instance}};
constexpr uint8_t g4[] = {3, 5};
constexpr size_t a5[] = {0x7b8c};
constexpr Named n13[] = {
    {47, M::BaryJ}, {48, M::BaryI}, {51, M::Zero}, {52, M::Hit}, {53, M::Instance}, {55, M::CommittedTOrEntry},
};
constexpr Load l8[] = {
    {0x8b7c, F::Contribution}, {0x8ba8, F::Base}, {0x8bd8, F::Geometry}, {0x8c08, F::Base}, {0x8c54, F::Primitive},
};
constexpr Load l9[] = {{0x8704, F::Contribution}, {0x873c, F::Base}, {0x876c, F::Geometry}, {0x8800, F::InstanceId}};
constexpr Named n14[] = {{36, M::Offset}, {37, M::Offset}, {70, M::Instance}};
constexpr uint8_t g5[] = {3, 4};
constexpr size_t a6[] = {0xf47c};
constexpr Load l10[] = {{0x103fc, F::Contribution}, {0x10420, F::Base}, {0x10454, F::Geometry}};
constexpr Load l11[] = {
    {0xff80, F::Contribution}, {0xffb4, F::Base}, {0xffe4, F::Geometry}, {0x100a8, F::InstanceId},
};
constexpr Named n15[] = {{8, M::Offset}, {18, M::Offset}, {19, M::Offset}, {46, M::Instance}};
constexpr uint8_t g6[] = {7, 8};
constexpr size_t a7[] = {0x10508};
constexpr Named n16[] = {{80, M::T}, {64, M::Hit}};
constexpr Load l12[] = {
    {0x1100c, F::Contribution}, {0x11044, F::Base}, {0x11074, F::Geometry}, {0x11138, F::InstanceId},
};
constexpr Named n17[] = {{22, M::Offset}, {23, M::Offset}, {47, M::Instance}};
constexpr uint8_t g7[] = {6, 8};
constexpr size_t a8[] = {0x11494};
constexpr Load l13[] = {
    {0x1249c, F::Contribution}, {0x124c8, F::Base}, {0x124f8, F::Geometry}, {0x12528, F::Base},
    {0x12574, F::Primitive},
};
constexpr Load l14[] = {
    {0x11ffc, F::Contribution}, {0x12034, F::Base}, {0x12064, F::Geometry}, {0x12128, F::InstanceId},
};
constexpr Named n18[] = {{24, M::Offset}, {25, M::Offset}, {45, M::Instance}};
constexpr uint8_t g8[] = {6, 7};
constexpr size_t a9[] = {0x131a4};
constexpr Load l15[] = {{0x14124, F::Contribution}, {0x14148, F::Base}, {0x1417c, F::Geometry}};
constexpr Load l16[] = {
    {0x13ca8, F::Contribution}, {0x13cdc, F::Base}, {0x13d0c, F::Geometry}, {0x13dd0, F::InstanceId},
};
constexpr uint8_t g9[] = {10, 11};
constexpr size_t a10[] = {0x14230};
constexpr Named n19[] = {
    {47, M::BaryJ}, {48, M::BaryI}, {51, M::Zero}, {52, M::Hit}, {53, M::Instance}, {58, M::CommittedTOrEntry},
};
constexpr Load l17[] = {
    {0x14d34, F::Contribution}, {0x14d6c, F::Base}, {0x14d9c, F::Geometry}, {0x14e60, F::InstanceId},
};
constexpr Named n20[] = {{22, M::Offset}, {23, M::Offset}, {46, M::Instance}};
constexpr uint8_t g10[] = {9, 11};
constexpr size_t a11[] = {0x151bc};
constexpr Load l18[] = {
    {0x161c4, F::Contribution}, {0x161f0, F::Base}, {0x16220, F::Geometry}, {0x16250, F::Base},
    {0x1629c, F::Primitive},
};
constexpr Load l19[] = {
    {0x15d24, F::Contribution}, {0x15d5c, F::Base}, {0x15d8c, F::Geometry}, {0x15e50, F::InstanceId},
};
constexpr Named n21[] = {{24, M::Offset}, {25, M::Offset}, {44, M::Instance}};
constexpr uint8_t g11[] = {9, 10};
constexpr size_t a12[] = {0x1ca54};
constexpr Named n22[] = {
    {36, M::BaryJ}, {37, M::BaryI}, {40, M::Zero}, {41, M::Hit}, {42, M::Instance}, {44, M::CommittedTOrEntry},
    {46, M::HitKind},
};
constexpr Load l20[] = {{0x1d9dc, F::Contribution}, {0x1da00, F::Base}, {0x1da34, F::Geometry}};
constexpr Named n23[] = {{66, M::T}, {49, M::Hit}};
constexpr Load l21[] = {
    {0x1d560, F::Contribution}, {0x1d594, F::Base}, {0x1d5c4, F::Geometry}, {0x1d688, F::InstanceId},
};
constexpr uint8_t g12[] = {13, 14};
constexpr size_t a13[] = {0x1dae8};
constexpr Named n24[] = {
    {36, M::BaryJ}, {37, M::BaryI}, {40, M::Zero}, {41, M::Hit}, {42, M::Instance}, {46, M::CommittedTOrEntry},
};
constexpr Named n25[] = {{69, M::T}, {53, M::Hit}};
constexpr Load l22[] = {
    {0x1e5ec, F::Contribution}, {0x1e624, F::Base}, {0x1e654, F::Geometry}, {0x1e718, F::InstanceId},
};
constexpr uint8_t g13[] = {12, 14};
constexpr size_t a14[] = {0x1ea74};
constexpr Named n26[] = {
    {36, M::BaryJ}, {37, M::BaryI}, {40, M::Zero}, {41, M::Hit}, {42, M::Instance}, {44, M::CommittedTOrEntry},
};
constexpr Load l23[] = {
    {0x1fa7c, F::Contribution}, {0x1faa8, F::Base}, {0x1fad8, F::Geometry}, {0x1fb08, F::Base},
    {0x1fb54, F::Primitive},
};
constexpr Named n27[] = {{65, M::T}, {52, M::Hit}};
constexpr Load l24[] = {
    {0x1f5dc, F::Contribution}, {0x1f614, F::Base}, {0x1f644, F::Geometry}, {0x1f708, F::InstanceId},
};
constexpr uint8_t g14[] = {12, 13};
constexpr size_t a15[] = {0x2077c};
constexpr Load l25[] = {{0x21704, F::Contribution}, {0x21728, F::Base}, {0x2175c, F::Geometry}};
constexpr Load l26[] = {
    {0x21288, F::Contribution}, {0x212bc, F::Base}, {0x212ec, F::Geometry}, {0x213b0, F::InstanceId},
};
constexpr uint8_t g15[] = {16, 17};
constexpr size_t a16[] = {0x21810};
constexpr Load l27[] = {
    {0x22314, F::Contribution}, {0x2234c, F::Base}, {0x2237c, F::Geometry}, {0x22440, F::InstanceId},
};
constexpr uint8_t g16[] = {15, 17};
constexpr size_t a17[] = {0x2279c};
constexpr Load l28[] = {
    {0x237a4, F::Contribution}, {0x237d0, F::Base}, {0x23800, F::Geometry}, {0x23830, F::Base},
    {0x2387c, F::Primitive},
};
constexpr Load l29[] = {
    {0x23304, F::Contribution}, {0x2333c, F::Base}, {0x2336c, F::Geometry}, {0x23430, F::InstanceId},
};
constexpr uint8_t g17[] = {15, 16};
constexpr Site sites[] = {
    Site{.entry = 0x1fc0, .exit = 0x2e38, .test = 0x2018, .bottom = 0x2720, .ray = {55, 44, 45, 46, 41, 39, 40},
         .view = 0x1e7c, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(56, 0x2990), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2a18, .j = 0x2c1c, .decision = 80, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2},
         .group = g0},
    Site{.entry = 0x3018, .exit = 0x3e78, .test = 0x3070, .bottom = 0x37ac, .ray = {58, 57, 55, 42, 41, 39, 40},
         .view = 0x1e7c, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(56, 0x3a10), .outputs = n3,
         .body = Body{.c = 0x3a70, .j = 0x3c74, .decision = 81, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l2, .scalars = n5},
         .group = g1},
    Site{.entry = 0x3f70, .exit = 0x4e18, .test = 0x3fc8, .bottom = 0x46e8, .ray = {55, 44, 45, 46, 41, 39, 40},
         .view = 0x3ea4, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 56, .mask = 0xa0, .tmin = Tmin::reg_at(49, 0x49bc), .outputs = n6, .loads = l3,
         .body = Body{.c = 0x4a00, .j = 0x4c14, .decision = 80, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l4, .scalars = n8},
         .group = g2},
    Site{.entry = 0x5c48, .exit = 0x6ad0, .test = 0x5ca0, .bottom = 0x63b8, .ray = {55, 44, 45, 46, 41, 39, 40},
         .view = 0x5afc, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(56, 0x6628), .outputs = n9, .loads = l5,
         .body = Body{.c = 0x66b0, .j = 0x68ac, .decision = 80, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l6, .scalars = n10},
         .group = g3},
    Site{.entry = 0x6cb0, .exit = 0x7b10, .test = 0x6d08, .bottom = 0x7444, .ray = {57, 58, 55, 42, 41, 39, 40},
         .view = 0x5afc, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(56, 0x76a8), .outputs = n11,
         .body = Body{.c = 0x7708, .j = 0x790c, .decision = 81, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l7, .scalars = n12},
         .group = g4},
    Site{.entry = 0x7c08, .exit = 0x8ae8, .test = 0x7c60, .bottom = 0x83c4, .ray = {55, 44, 45, 46, 41, 39, 40},
         .view = 0x7b3c, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 56, .mask = 0xa0, .tmin = Tmin::reg_at(49, 0x868c), .outputs = n13, .loads = l8,
         .body = Body{.c = 0x86d0, .j = 0x88e4, .decision = 80, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l9, .scalars = n14},
         .group = g5},
    Site{.entry = 0xf4f8, .exit = 0x103a0, .test = 0xf550, .bottom = 0xfc58, .ray = {55, 44, 45, 46, 39, 40, 41},
         .view = 0xf3c4, .roots = a6, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(56, 0xfec8), .outputs = n9, .loads = l10,
         .body = Body{.c = 0xff50, .j = 0x10184, .decision = 80, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l11, .scalars = n15},
         .group = g6},
    Site{.entry = 0x10590, .exit = 0x11418, .test = 0x105e8, .bottom = 0x10d24, .ray = {57, 58, 55, 42, 39, 40, 41},
         .view = 0xf3c4, .roots = a7, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(56, 0x10f88), .outputs = n11,
         .body = Body{.c = 0x10fe8, .j = 0x11214, .decision = 82, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n16, .loads = l12, .scalars = n17},
         .group = g7},
    Site{.entry = 0x11510, .exit = 0x12408, .test = 0x11568, .bottom = 0x11cbc, .ray = {55, 44, 45, 46, 39, 40, 41},
         .view = 0x11444, .roots = a8, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 56, .mask = 0xa0, .tmin = Tmin::reg_at(49, 0x11f84), .outputs = n13, .loads = l13,
         .body = Body{.c = 0x11fc8, .j = 0x12204, .decision = 80, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l14, .scalars = n18},
         .group = g8},
    Site{.entry = 0x13220, .exit = 0x140c8, .test = 0x13278, .bottom = 0x13980, .ray = {55, 44, 45, 46, 39, 40, 41},
         .view = 0x130ec, .roots = a9, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(56, 0x13bf0), .outputs = n9, .loads = l15,
         .body = Body{.c = 0x13c78, .j = 0x13eac, .decision = 80, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l16, .scalars = n15},
         .group = g9},
    Site{.entry = 0x142b8, .exit = 0x15140, .test = 0x14310, .bottom = 0x14a4c, .ray = {58, 57, 55, 42, 39, 40, 41},
         .view = 0x130ec, .roots = a10, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(56, 0x14cb0), .outputs = n19,
         .body = Body{.c = 0x14d10, .j = 0x14f3c, .decision = 82, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n16, .loads = l17, .scalars = n20},
         .group = g10},
    Site{.entry = 0x15238, .exit = 0x16130, .test = 0x15290, .bottom = 0x159e4, .ray = {55, 44, 45, 46, 39, 40, 41},
         .view = 0x1516c, .roots = a11, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 56, .mask = 0xa0, .tmin = Tmin::reg_at(49, 0x15cac), .outputs = n13, .loads = l18,
         .body = Body{.c = 0x15cf0, .j = 0x15f2c, .decision = 80, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l19, .scalars = n21},
         .group = g11},
    Site{.entry = 0x1cad8, .exit = 0x1d980, .test = 0x1cb30, .bottom = 0x1d238, .ray = {44, 33, 34, 35, 28, 29, 30},
         .view = 0x1c9a4, .roots = a12, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(45, 0x1d4a8), .outputs = n22, .loads = l20,
         .body = Body{.c = 0x1d530, .j = 0x1d764, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n23, .loads = l21, .scalars = n15},
         .group = g12},
    Site{.entry = 0x1db70, .exit = 0x1e9f8, .test = 0x1dbc8, .bottom = 0x1e304, .ray = {46, 47, 44, 31, 28, 29, 30},
         .view = 0x1c9a4, .roots = a13, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(45, 0x1e568), .outputs = n24,
         .body = Body{.c = 0x1e5c8, .j = 0x1e7f4, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n25, .loads = l22, .scalars = n17},
         .group = g13},
    Site{.entry = 0x1eaf0, .exit = 0x1f9e8, .test = 0x1eb48, .bottom = 0x1f29c, .ray = {44, 33, 34, 35, 28, 29, 30},
         .view = 0x1ea24, .roots = a14, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 45, .mask = 0xa0, .tmin = Tmin::reg_at(38, 0x1f564), .outputs = n26, .loads = l23,
         .body = Body{.c = 0x1f5a8, .j = 0x1f7e4, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n27, .loads = l24, .scalars = n18},
         .group = g14},
    Site{.entry = 0x20800, .exit = 0x216a8, .test = 0x20858, .bottom = 0x20f60, .ray = {44, 33, 34, 35, 28, 29, 30},
         .view = 0x206cc, .roots = a15, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(45, 0x211d0), .outputs = n22, .loads = l25,
         .body = Body{.c = 0x21258, .j = 0x2148c, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n23, .loads = l26, .scalars = n15},
         .group = g15},
    Site{.entry = 0x21898, .exit = 0x22720, .test = 0x218f0, .bottom = 0x2202c, .ray = {46, 47, 44, 31, 28, 29, 30},
         .view = 0x206cc, .roots = a16, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(45, 0x22290), .outputs = n24,
         .body = Body{.c = 0x222f0, .j = 0x2251c, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n25, .loads = l27, .scalars = n20},
         .group = g16},
    Site{.entry = 0x22818, .exit = 0x23710, .test = 0x22870, .bottom = 0x22fc4, .ray = {44, 33, 34, 35, 28, 29, 30},
         .view = 0x2274c, .roots = a17, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 45, .mask = 0xa0, .tmin = Tmin::reg_at(38, 0x2328c), .outputs = n26, .loads = l28,
         .body = Body{.c = 0x232d0, .j = 0x2350c, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n27, .loads = l29, .scalars = n21},
         .group = g17},
};
}  // namespace p_7ec122fc

// 12 walks (32-bit node tests), each with a candidate body.
namespace p_81378347 {
constexpr size_t a0[] = {0x1dd8};
constexpr Named n0[] = {
    {37, M::Hit}, {38, M::Instance}, {36, M::CommittedTOrEntry}, {27, M::BaryI}, {26, M::BaryJ}, {45, M::Zero},
};
constexpr Load l0[] = {
    {0x2e44, F::Contribution}, {0x2e70, F::Base}, {0x2ea0, F::Geometry}, {0x2ed4, F::Base}, {0x2f1c, F::Primitive},
};
constexpr Named n1[] = {{65, M::T}, {51, M::Hit}};
constexpr Load l1[] = {{0x2994, F::Contribution}, {0x29cc, F::Base}, {0x29fc, F::Geometry}, {0x2ac0, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {50, M::Instance}};
constexpr size_t a1[] = {0x3b48};
constexpr Load l2[] = {
    {0x4bc4, F::Contribution}, {0x4bf0, F::Base}, {0x4c20, F::Geometry}, {0x4c54, F::Base}, {0x4c9c, F::Primitive},
};
constexpr Load l3[] = {{0x4714, F::Contribution}, {0x474c, F::Base}, {0x477c, F::Geometry}, {0x4840, F::InstanceId}};
constexpr Named n3[] = {{24, M::Offset}, {25, M::Offset}, {63, M::Instance}};
constexpr size_t a2[] = {0x6e30};
constexpr Named n4[] = {
    {39, M::Hit}, {41, M::Instance}, {38, M::CommittedTOrEntry}, {27, M::BaryI}, {26, M::BaryJ}, {40, M::Zero},
};
constexpr Load l4[] = {
    {0x7e8c, F::Contribution}, {0x7eb8, F::Base}, {0x7ee8, F::Geometry}, {0x7f18, F::Base}, {0x7f64, F::Primitive},
};
constexpr Named n5[] = {{67, M::T}, {53, M::Hit}};
constexpr Load l5[] = {{0x79e4, F::Contribution}, {0x7a1c, F::Base}, {0x7a4c, F::Geometry}, {0x7b10, F::InstanceId}};
constexpr Named n6[] = {{28, M::Offset}, {29, M::Offset}, {55, M::Instance}};
constexpr size_t a3[] = {0x8afc};
constexpr Load l6[] = {
    {0x9b44, F::Contribution}, {0x9b70, F::Base}, {0x9ba0, F::Geometry}, {0x9bd0, F::Base}, {0x9c1c, F::Primitive},
};
constexpr Load l7[] = {{0x969c, F::Contribution}, {0x96d4, F::Base}, {0x9704, F::Geometry}, {0x97c8, F::InstanceId}};
constexpr Named n7[] = {{26, M::Offset}, {27, M::Offset}, {62, M::Instance}};
constexpr size_t a4[] = {0xc818};
constexpr Load l8[] = {
    {0xd884, F::Contribution}, {0xd8b0, F::Base}, {0xd8e0, F::Geometry}, {0xd914, F::Base}, {0xd95c, F::Primitive},
};
constexpr Load l9[] = {{0xd3d4, F::Contribution}, {0xd40c, F::Base}, {0xd43c, F::Geometry}, {0xd500, F::InstanceId}};
constexpr Named n8[] = {{24, M::Offset}, {25, M::Offset}, {45, M::Instance}};
constexpr size_t a5[] = {0xe588};
constexpr Load l10[] = {
    {0xf5f4, F::Contribution}, {0xf620, F::Base}, {0xf650, F::Geometry}, {0xf684, F::Base}, {0xf6cc, F::Primitive},
};
constexpr Load l11[] = {{0xf144, F::Contribution}, {0xf17c, F::Base}, {0xf1ac, F::Geometry}, {0xf270, F::InstanceId}};
constexpr size_t a6[] = {0x1186c};
constexpr Named n9[] = {
    {39, M::Hit}, {40, M::Instance}, {38, M::CommittedTOrEntry}, {27, M::BaryI}, {26, M::BaryJ}, {41, M::Zero},
};
constexpr Load l12[] = {
    {0x128c4, F::Contribution}, {0x128f0, F::Base}, {0x12920, F::Geometry}, {0x12950, F::Base},
    {0x1299c, F::Primitive},
};
constexpr Load l13[] = {
    {0x1241c, F::Contribution}, {0x12454, F::Base}, {0x12484, F::Geometry}, {0x12548, F::InstanceId},
};
constexpr Named n10[] = {{28, M::Offset}, {29, M::Offset}, {54, M::Instance}};
constexpr size_t a7[] = {0x1353c};
constexpr Load l14[] = {
    {0x1456c, F::Contribution}, {0x14598, F::Base}, {0x145c8, F::Geometry}, {0x145f8, F::Base},
    {0x14644, F::Primitive},
};
constexpr Load l15[] = {
    {0x140c4, F::Contribution}, {0x140fc, F::Base}, {0x1412c, F::Geometry}, {0x141f0, F::InstanceId},
};
constexpr size_t a8[] = {0x171b8};
constexpr Named n11[] = {
    {27, M::Hit}, {28, M::Instance}, {26, M::CommittedTOrEntry}, {12, M::BaryI}, {11, M::BaryJ}, {32, M::Zero},
};
constexpr Load l16[] = {
    {0x18224, F::Contribution}, {0x18250, F::Base}, {0x18280, F::Geometry}, {0x182b8, F::Base},
    {0x182fc, F::Primitive},
};
constexpr Named n12[] = {{54, M::T}, {40, M::Hit}};
constexpr Load l17[] = {
    {0x17d74, F::Contribution}, {0x17dac, F::Base}, {0x17ddc, F::Geometry}, {0x17ea0, F::InstanceId},
};
constexpr Named n13[] = {{24, M::Offset}, {25, M::Offset}, {46, M::Instance}};
constexpr size_t a9[] = {0x18f24};
constexpr Load l18[] = {
    {0x19f94, F::Contribution}, {0x19fc0, F::Base}, {0x19ff0, F::Geometry}, {0x1a028, F::Base},
    {0x1a06c, F::Primitive},
};
constexpr Load l19[] = {
    {0x19ae4, F::Contribution}, {0x19b1c, F::Base}, {0x19b4c, F::Geometry}, {0x19c10, F::InstanceId},
};
constexpr Named n14[] = {{24, M::Offset}, {25, M::Offset}, {47, M::Instance}};
constexpr size_t a10[] = {0x1c208};
constexpr Named n15[] = {
    {26, M::Hit}, {28, M::Instance}, {23, M::CommittedTOrEntry}, {12, M::BaryI}, {11, M::BaryJ}, {27, M::Zero},
};
constexpr Load l20[] = {
    {0x1d25c, F::Contribution}, {0x1d288, F::Base}, {0x1d2b8, F::Geometry}, {0x1d2e8, F::Base},
    {0x1d334, F::Primitive},
};
constexpr Named n16[] = {{52, M::T}, {38, M::Hit}};
constexpr Load l21[] = {
    {0x1cdb4, F::Contribution}, {0x1cdec, F::Base}, {0x1ce1c, F::Geometry}, {0x1cee0, F::InstanceId},
};
constexpr Named n17[] = {{28, M::Offset}, {29, M::Offset}, {50, M::Instance}};
constexpr size_t a11[] = {0x1ded8};
constexpr Load l22[] = {
    {0x1ef04, F::Contribution}, {0x1ef30, F::Base}, {0x1ef60, F::Geometry}, {0x1ef90, F::Base},
    {0x1efdc, F::Primitive},
};
constexpr Load l23[] = {
    {0x1ea5c, F::Contribution}, {0x1ea94, F::Base}, {0x1eac4, F::Geometry}, {0x1eb88, F::InstanceId},
};
constexpr Named n18[] = {{26, M::Offset}, {27, M::Offset}, {41, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x1ea0, .exit = 0x2db0, .test = 0x1ef8, .bottom = 0x2650, .ray = {36, 42, 43, 44, 30, 33, 35},
         .view = 0x1a44, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 41, .mask = 0xa0, .tmin = Tmin::reg_at(46, 0x291c), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2960, .j = 0x2ba4, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x3c10, .exit = 0x4b30, .test = 0x3c68, .bottom = 0x43d4, .ray = {36, 42, 43, 44, 30, 33, 35},
         .view = 0x1a44, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 41, .mask = 0xa0, .tmin = Tmin::reg_at(46, 0x469c), .outputs = n0, .loads = l2,
         .body = Body{.c = 0x46e0, .j = 0x4924, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l3, .scalars = n3}},
    Site{.entry = 0x6ef8, .exit = 0x7df8, .test = 0x6f50, .bottom = 0x76a4, .ray = {38, 49, 50, 51, 34, 37, 31},
         .view = 0x1a44, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 44, .mask = 0xa0, .tmin = Tmin::reg_at(45, 0x796c), .outputs = n4, .loads = l4,
         .body = Body{.c = 0x79b0, .j = 0x7bf4, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l5, .scalars = n6}},
    Site{.entry = 0x8bc8, .exit = 0x9ab0, .test = 0x8c20, .bottom = 0x9350, .ray = {38, 49, 50, 51, 34, 37, 31},
         .view = 0x1a44, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 44, .mask = 0xa0, .tmin = Tmin::reg_at(45, 0x9624), .outputs = n4, .loads = l6,
         .body = Body{.c = 0x9668, .j = 0x98ac, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l7, .scalars = n7}},
    Site{.entry = 0xc8e0, .exit = 0xd7f0, .test = 0xc938, .bottom = 0xd090, .ray = {36, 42, 43, 44, 30, 33, 35},
         .view = 0xc484, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 41, .mask = 0xa0, .tmin = Tmin::reg_at(46, 0xd35c), .outputs = n0, .loads = l8,
         .body = Body{.c = 0xd3a0, .j = 0xd5e4, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l9, .scalars = n8}},
    Site{.entry = 0xe650, .exit = 0xf560, .test = 0xe6a8, .bottom = 0xee04, .ray = {36, 42, 43, 44, 30, 33, 35},
         .view = 0xc484, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 41, .mask = 0xa0, .tmin = Tmin::reg_at(46, 0xf0cc), .outputs = n0, .loads = l10,
         .body = Body{.c = 0xf110, .j = 0xf354, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l11, .scalars = n3}},
    Site{.entry = 0x11930, .exit = 0x12830, .test = 0x11988, .bottom = 0x120dc, .ray = {38, 49, 50, 51, 37, 31, 34},
         .view = 0xc484, .roots = a6, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 44, .mask = 0xa0, .tmin = Tmin::reg_at(45, 0x123a4), .outputs = n9, .loads = l12,
         .body = Body{.c = 0x123e8, .j = 0x1262c, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l13, .scalars = n10}},
    Site{.entry = 0x13600, .exit = 0x144d8, .test = 0x13658, .bottom = 0x13d78, .ray = {38, 49, 50, 51, 37, 31, 34},
         .view = 0xc484, .roots = a7, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 44, .mask = 0xa0, .tmin = Tmin::reg_at(45, 0x1404c), .outputs = n9, .loads = l14,
         .body = Body{.c = 0x14090, .j = 0x142d4, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l15, .scalars = n7}},
    Site{.entry = 0x17280, .exit = 0x18190, .test = 0x172d8, .bottom = 0x17a30, .ray = {26, 14, 34, 35, 24, 25, 22},
         .view = 0x16e24, .roots = a8, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 31, .mask = 0xa0, .tmin = Tmin::reg_at(33, 0x17cfc), .outputs = n11, .loads = l16,
         .body = Body{.c = 0x17d40, .j = 0x17f84, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n12, .loads = l17, .scalars = n13}},
    Site{.entry = 0x18ff0, .exit = 0x19f00, .test = 0x19048, .bottom = 0x197a4, .ray = {26, 14, 34, 35, 24, 25, 22},
         .view = 0x16e24, .roots = a9, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 31, .mask = 0xa0, .tmin = Tmin::reg_at(33, 0x19a6c), .outputs = n11, .loads = l18,
         .body = Body{.c = 0x19ab0, .j = 0x19cf4, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n12, .loads = l19, .scalars = n14}},
    Site{.entry = 0x1c2c8, .exit = 0x1d1c8, .test = 0x1c320, .bottom = 0x1ca74, .ray = {23, 7, 20, 36, 10, 8, 9},
         .view = 0x16e24, .roots = a10, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 31, .mask = 0xa0, .tmin = Tmin::reg_at(32, 0x1cd3c), .outputs = n15, .loads = l20,
         .body = Body{.c = 0x1cd80, .j = 0x1cfc4, .decision = 56, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n16, .loads = l21, .scalars = n17}},
    Site{.entry = 0x1df98, .exit = 0x1ee70, .test = 0x1dff0, .bottom = 0x1e710, .ray = {23, 7, 20, 36, 10, 8, 9},
         .view = 0x16e24, .roots = a11, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 31, .mask = 0xa0, .tmin = Tmin::reg_at(32, 0x1e9e4), .outputs = n15, .loads = l22,
         .body = Body{.c = 0x1ea28, .j = 0x1ec6c, .decision = 56, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n16, .loads = l23, .scalars = n18}},
};
}  // namespace p_81378347

// 4 walks (32-bit node tests), each with a candidate body.
namespace p_881646f6 {
constexpr size_t a0[] = {0x1c48};
constexpr Named n0[] = {
    {27, M::Hit}, {28, M::Instance}, {26, M::CommittedTOrEntry}, {19, M::BaryI}, {18, M::BaryJ}, {32, M::Zero},
};
constexpr Load l0[] = {
    {0x2cb4, F::Contribution}, {0x2ce0, F::Base}, {0x2d10, F::Geometry}, {0x2d40, F::Base}, {0x2d8c, F::Primitive},
};
constexpr Named n1[] = {{55, M::T}, {41, M::Hit}};
constexpr Load l1[] = {{0x2804, F::Contribution}, {0x283c, F::Base}, {0x286c, F::Geometry}, {0x2930, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {62, M::Instance}};
constexpr size_t a1[] = {0x4db4};
constexpr Named n3[] = {
    {30, M::Hit}, {32, M::Instance}, {29, M::CommittedTOrEntry}, {19, M::BaryI}, {18, M::BaryJ}, {31, M::Zero},
};
constexpr Load l2[] = {
    {0x5dd4, F::Contribution}, {0x5e00, F::Base}, {0x5e30, F::Geometry}, {0x5e60, F::Base}, {0x5eac, F::Primitive},
};
constexpr Named n4[] = {{59, M::T}, {45, M::Hit}};
constexpr Load l3[] = {{0x5944, F::Contribution}, {0x597c, F::Base}, {0x59ac, F::Geometry}, {0x5a70, F::InstanceId}};
constexpr Named n5[] = {{26, M::Offset}, {27, M::Offset}, {47, M::Instance}};
constexpr size_t a2[] = {0x8320};
constexpr Named n6[] = {
    {21, M::Hit}, {22, M::Instance}, {20, M::CommittedTOrEntry}, {11, M::BaryI}, {10, M::BaryJ}, {26, M::Zero},
};
constexpr Load l4[] = {
    {0x939c, F::Contribution}, {0x93c8, F::Base}, {0x93f8, F::Geometry}, {0x9428, F::Base}, {0x9474, F::Primitive},
};
constexpr Named n7[] = {{49, M::T}, {35, M::Hit}};
constexpr Load l5[] = {{0x8eec, F::Contribution}, {0x8f24, F::Base}, {0x8f54, F::Geometry}, {0x9018, F::InstanceId}};
constexpr Named n8[] = {{24, M::Offset}, {25, M::Offset}, {55, M::Instance}};
constexpr size_t a3[] = {0xb49c};
constexpr Named n9[] = {
    {22, M::Hit}, {24, M::Instance}, {21, M::CommittedTOrEntry}, {11, M::BaryI}, {10, M::BaryJ}, {23, M::Zero},
};
constexpr Load l6[] = {
    {0xc4c4, F::Contribution}, {0xc4f0, F::Base}, {0xc520, F::Geometry}, {0xc550, F::Base}, {0xc59c, F::Primitive},
};
constexpr Load l7[] = {{0xc034, F::Contribution}, {0xc06c, F::Base}, {0xc09c, F::Geometry}, {0xc160, F::InstanceId}};
constexpr Named n10[] = {{26, M::Offset}, {27, M::Offset}, {40, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x1d10, .exit = 0x2c20, .test = 0x1d68, .bottom = 0x24c4, .ray = {26, 33, 34, 35, 21, 23, 24},
         .view = 0x187c, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 31, .mask = 0xa0, .tmin = Tmin::reg_at(36, 0x278c), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x27d0, .j = 0x2a14, .decision = 59, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x4e80, .exit = 0x5d58, .test = 0x4ed8, .bottom = 0x55f8, .ray = {29, 41, 42, 43, 22, 27, 28},
         .view = 0x187c, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 35, .mask = 0xa0, .tmin = Tmin::reg_at(36, 0x58cc), .outputs = n3, .loads = l2,
         .body = Body{.c = 0x5910, .j = 0x5b54, .decision = 63, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l3, .scalars = n5}},
    Site{.entry = 0x83e8, .exit = 0x9308, .test = 0x8440, .bottom = 0x8bac, .ray = {20, 27, 28, 29, 15, 17, 18},
         .view = 0x7f54, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 25, .mask = 0xa0, .tmin = Tmin::reg_at(30, 0x8e74), .outputs = n6, .loads = l4,
         .body = Body{.c = 0x8eb8, .j = 0x90fc, .decision = 53, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l5, .scalars = n8}},
    Site{.entry = 0xb560, .exit = 0xc448, .test = 0xb5b8, .bottom = 0xbce8, .ray = {21, 7, 32, 33, 8, 9, 16},
         .view = 0x7f54, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 27, .mask = 0xa0, .tmin = Tmin::reg_at(28, 0xbfbc), .outputs = n9, .loads = l6,
         .body = Body{.c = 0xc000, .j = 0xc244, .decision = 53, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l7, .scalars = n10}},
};
}  // namespace p_881646f6

// 7 walks (32-bit node tests), each with a candidate body; the committed triangle's corners and matrix.
namespace p_8e5d070d {
constexpr size_t a0[] = {0x83c};
constexpr Named n0[] = {
    {28, M::Hit}, {30, M::Instance}, {25, M::CommittedTOrEntry}, {22, M::HitKind}, {27, M::BaryI}, {29, M::BaryJ},
    {36, M::Zero},
};
constexpr Load l0[] = {
    {0x352c, F::Contribution}, {0x3558, F::Base}, {0x358c, F::Geometry}, {0x35d4, F::Base}, {0x3608, F::Geometry},
    {0x364c, F::Base}, {0x368c, F::Scale}, {0x3694, F::TriangleOrder}, {0x3774, corner(0)}, {0x377c, corner(3)},
    {0x3790, corner(6)}, {0x39a0, object_to_world(0)}, {0x39b8, object_to_world(4)}, {0x39c4, object_to_world(8)},
    {0x3a40, F::InstanceIndex}, {0x3a6c, F::Base}, {0x3ab4, F::Primitive},
};
constexpr Named n1[] = {{56, M::T}, {57, M::BaryI}, {58, M::BaryJ}, {37, M::Hit}};
constexpr Load l1[] = {
    {0x1320, F::Contribution}, {0x1354, F::Base}, {0x1384, F::Geometry}, {0x142c, F::InstanceId},
    {0x14f0, F::InstanceId}, {0x1544, F::Base}, {0x1574, F::Geometry}, {0x15e0, F::Base}, {0x1628, F::Primitive},
};
constexpr Named n2[] = {{3, M::Offset}, {30, M::Offset}, {31, M::Offset}, {84, M::Instance}};
constexpr size_t a1[] = {0x1fa8};
constexpr Named n3[] = {
    {28, M::Hit}, {29, M::Instance}, {25, M::CommittedTOrEntry}, {22, M::HitKind}, {27, M::BaryI}, {26, M::BaryJ},
    {35, M::Zero},
};
constexpr Load l2[] = {
    {0x6b14, F::Contribution}, {0x6b40, F::Base}, {0x6b74, F::Geometry}, {0x6bbc, F::Base}, {0x6bf0, F::Geometry},
    {0x6c34, F::Base}, {0x6c74, F::Scale}, {0x6c7c, F::TriangleOrder}, {0x6d5c, corner(0)}, {0x6d64, corner(3)},
    {0x6d78, corner(6)}, {0x6f88, object_to_world(0)}, {0x6fa0, object_to_world(4)}, {0x6fa8, object_to_world(8)},
    {0x7028, F::InstanceIndex}, {0x7054, F::Base}, {0x709c, F::Primitive},
};
constexpr Load l3[] = {
    {0x2a88, F::Contribution}, {0x2abc, F::Base}, {0x2aec, F::Geometry}, {0x2bc8, F::Base}, {0x2c10, F::Primitive},
    {0x3228, F::InstanceId},
};
constexpr Named n4[] = {{16, M::Offset}, {30, M::Offset}, {31, M::Offset}, {89, M::Instance}};
constexpr size_t a2[] = {0x3ce8};
constexpr Named n5[] = {
    {28, M::Hit}, {34, M::Instance}, {38, M::CommittedTOrEntry}, {25, M::HitKind}, {26, M::BaryI}, {30, M::BaryJ},
    {33, M::Zero},
};
constexpr Load l4[] = {
    {0x9ee4, F::Contribution}, {0x9f14, F::Base}, {0x9f48, F::Geometry}, {0x9f90, F::Base}, {0x9fc4, F::Geometry},
    {0xa010, F::Base}, {0xa054, F::Scale}, {0xa05c, F::TriangleOrder}, {0xa128, corner(0)}, {0xa144, corner(3)},
    {0xa14c, corner(6)}, {0xa35c, object_to_world(0)}, {0xa374, object_to_world(4)}, {0xa380, object_to_world(8)},
    {0xa400, F::InstanceIndex}, {0xa42c, F::Base}, {0xa474, F::Primitive},
};
constexpr Named n6[] = {{59, M::T}, {60, M::BaryI}, {61, M::BaryJ}, {43, M::Hit}};
constexpr Load l5[] = {
    {0x47f8, F::Contribution}, {0x482c, F::Base}, {0x485c, F::Geometry}, {0x4900, F::InstanceId}, {0x4990, F::Base},
    {0x49d8, F::Primitive}, {0x4a54, F::InstanceId}, {0x4af8, F::InstanceId}, {0x4b44, F::Base},
    {0x4b74, F::Geometry}, {0x4be0, F::Base}, {0x4c28, F::Primitive},
};
constexpr Named n7[] = {{3, M::Offset}, {26, M::Offset}, {27, M::Offset}, {83, M::Instance}};
constexpr uint8_t g0[] = {3};
constexpr size_t a3[] = {0x54cc};
constexpr Named n8[] = {
    {28, M::Hit}, {34, M::Instance}, {40, M::CommittedTOrEntry}, {25, M::HitKind}, {26, M::BaryI}, {30, M::BaryJ},
    {33, M::Zero},
};
constexpr Named n9[] = {{59, M::T}, {60, M::BaryI}, {61, M::BaryJ}, {45, M::Hit}};
constexpr Load l6[] = {
    {0x5f80, F::Contribution}, {0x5fb4, F::Base}, {0x5fe4, F::Geometry}, {0x60c4, F::InstanceId},
    {0x6148, F::InstanceId}, {0x619c, F::Base}, {0x61cc, F::Geometry}, {0x6238, F::Base}, {0x6280, F::Primitive},
};
constexpr Named n10[] = {{16, M::Offset}, {26, M::Offset}, {27, M::Offset}, {82, M::Instance}};
constexpr uint8_t g1[] = {2};
constexpr size_t a4[] = {0x72d0};
constexpr Named n11[] = {
    {29, M::Hit}, {34, M::Instance}, {38, M::CommittedTOrEntry}, {25, M::HitKind}, {27, M::BaryI}, {30, M::BaryJ},
    {33, M::Zero},
};
constexpr Load l7[] = {
    {0xa590, F::Contribution}, {0xa5c0, F::Base}, {0xa5f4, F::Geometry}, {0xa63c, F::Base}, {0xa670, F::Geometry},
    {0xa6bc, F::Base}, {0xa700, F::Scale}, {0xa708, F::TriangleOrder}, {0xa7d4, corner(0)}, {0xa7f0, corner(3)},
    {0xa7f8, corner(6)}, {0xaa08, object_to_world(0)}, {0xaa20, object_to_world(4)}, {0xaa2c, object_to_world(8)},
    {0xaaac, F::InstanceIndex}, {0xaad8, F::Base}, {0xab20, F::Primitive},
};
constexpr Named n12[] = {{58, M::T}, {59, M::BaryI}, {60, M::BaryJ}, {41, M::Hit}};
constexpr Load l8[] = {
    {0x7dd8, F::Contribution}, {0x7e0c, F::Base}, {0x7e3c, F::Geometry}, {0x7f18, F::Base}, {0x7f60, F::Primitive},
    {0x8548, F::Base}, {0x8590, F::Primitive}, {0x8610, F::InstanceId}, {0x8678, F::InstanceId},
};
constexpr Named n13[] = {{16, M::Offset}, {26, M::Offset}, {27, M::Offset}, {88, M::Instance}};
constexpr uint8_t g2[] = {5};
constexpr size_t a5[] = {0x8984};
constexpr Named n14[] = {
    {29, M::Hit}, {34, M::Instance}, {37, M::CommittedTOrEntry}, {25, M::HitKind}, {27, M::BaryI}, {30, M::BaryJ},
    {33, M::Zero},
};
constexpr Named n15[] = {{58, M::T}, {59, M::BaryI}, {60, M::BaryJ}, {44, M::Hit}};
constexpr Load l9[] = {
    {0x9438, F::Contribution}, {0x946c, F::Base}, {0x949c, F::Geometry}, {0x9578, F::Base}, {0x95c0, F::Primitive},
    {0x9bb0, F::InstanceId},
};
constexpr Named n16[] = {{16, M::Offset}, {26, M::Offset}, {27, M::Offset}, {86, M::Instance}};
constexpr uint8_t g3[] = {4};
constexpr size_t a6[] = {0xbe00};
constexpr Named n17[] = {{20, M::Hit}, {12, M::CommittedTOrEntry}, {26, M::Zero}};
constexpr Named n18[] = {{56, M::T}, {57, M::Facing}, {51, M::Zero}, {34, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x900, .exit = 0x3470, .test = 0x958, .bottom = 0x1010, .ray = {25, 21, 23, 24, 0, 7, 9},
         .view = 0x5fc, .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(70),
         .tmin = Tmin::constant(0.0f), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x12f0, .j = 0x1bdc, .decision = 61, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x2070, .exit = 0x6a58, .test = 0x20c8, .bottom = 0x2778, .ray = {25, 21, 24, 30, 0, 7, 9},
         .view = 0x5fc, .roots = a1, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(70),
         .tmin = Tmin::constant(0.0f), .outputs = n3, .loads = l2,
         .body = Body{.c = 0x2a58, .j = 0x324c, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l3, .scalars = n4}},
    Site{.entry = 0x3dc8, .exit = 0x5418, .test = 0x3e20, .bottom = 0x44e8, .ray = {38, 32, 31, 24, 0, 7, 9},
         .view = 0x604, .roots = a2, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(70),
         .tmin = Tmin::constant(0.0f), .outputs = n5, .loads = l4,
         .body = Body{.c = 0x47c8, .j = 0x51dc, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l5, .scalars = n7},
         .group = g0},
    Site{.entry = 0x5560, .exit = 0x9e10, .test = 0x55b8, .bottom = 0x5c70, .ray = {40, 32, 31, 24, 0, 7, 9},
         .view = 0x5fc, .roots = a3, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(70),
         .tmin = Tmin::constant(0.0f), .outputs = n8,
         .body = Body{.c = 0x5f50, .j = 0x6834, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n9, .loads = l6, .scalars = n10},
         .group = g1},
    Site{.entry = 0x73a8, .exit = 0x88d0, .test = 0x7400, .bottom = 0x7ac8, .ray = {38, 32, 31, 24, 0, 7, 9},
         .view = 0x604, .roots = a4, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(70),
         .tmin = Tmin::constant(0.0f), .outputs = n11, .loads = l7,
         .body = Body{.c = 0x7da8, .j = 0x869c, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n12, .loads = l8, .scalars = n13},
         .group = g2},
    Site{.entry = 0x8a18, .exit = 0xa4b8, .test = 0x8a70, .bottom = 0x9128, .ray = {37, 32, 31, 24, 0, 7, 9},
         .view = 0x5fc, .roots = a5, .flags = CULL_BACK_FACING_TRIANGLES, .mask = mask_s(70),
         .tmin = Tmin::constant(0.0f), .outputs = n14,
         .body = Body{.c = 0x9408, .j = 0x9bfc, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n15, .loads = l9, .scalars = n16},
         .group = g3},
    Site{.entry = 0xbe68, .exit = 0xca30, .test = 0xbec0, .bottom = 0xc568, .ray = {12, 8, 10, 11, 0, 7, 9},
         .view = 0xbdb4, .roots = a6, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f),
         .outputs = n17,
         .body = Body{.c = 0xc818, .j = 0xc848, .decision = 54, .commit = {Commit::Ne, 0xfeu}, .candidates = n18}},
};
constexpr uint8_t unread[] = {47};
}  // namespace p_8e5d070d

// 2 walks (32-bit node tests), each with a candidate body; a structure picked from the view heap, first lanes' reads made each lane's own, a loop taken pass by pass.
namespace p_96ccb14e {
constexpr size_t a0[] = {0x1e4c};
constexpr Named n0[] = {
    {30, M::CommittedTOrEntry}, {33, M::BaryJ}, {34, M::BaryI}, {35, M::Hit}, {36, M::Instance}, {38, M::Zero},
    {42, M::HitKind},
};
constexpr Load l0[] = {
    {0x73b8, F::Contribution}, {0x73e4, F::Base}, {0x7414, F::Geometry}, {0x7568, F::Base}, {0x75b4, F::Primitive},
};
constexpr Named n1[] = {{57, M::T}, {58, M::BaryI}, {59, M::BaryJ}, {41, M::Hit}};
constexpr Load l1[] = {
    {0x2978, F::Contribution}, {0x29b4, F::Base}, {0x29e4, F::Geometry}, {0x2a1c, F::InstanceId}, {0x2afc, F::Base},
    {0x2b2c, F::Geometry}, {0x2b98, F::Base}, {0x2be0, F::Primitive}, {0x38b4, F::Base}, {0x38e4, F::Geometry},
    {0x3950, F::Base}, {0x3998, F::Primitive},
};
constexpr Named n2[] = {{0, M::Offset}, {56, M::Offset}, {57, M::Offset}, {94, M::Instance}};
constexpr size_t a1[] = {0x48e8};
constexpr Load l2[] = {
    {0x7768, F::Contribution}, {0x7794, F::Base}, {0x77c4, F::Geometry}, {0x7918, F::Base}, {0x7964, F::Primitive},
};
constexpr Load l3[] = {
    {0x5418, F::Contribution}, {0x5454, F::Base}, {0x5484, F::Geometry}, {0x54bc, F::InstanceId}, {0x559c, F::Base},
    {0x55cc, F::Geometry}, {0x5638, F::Base}, {0x5680, F::Primitive}, {0x6354, F::Base}, {0x6384, F::Geometry},
    {0x63f0, F::Base}, {0x6438, F::Primitive},
};
constexpr Site sites[] = {
    Site{.entry = 0x1ea8, .exit = 0x7330, .test = 0x1f08, .bottom = 0x2658, .ray = {30, 23, 24, 25, 26, 27, 28},
         .view = heap(0x1de8), .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xd5, .tmin = Tmin::reg_at(31, 0x28c0), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2948, .j = 0x4650, .decision = 63, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x4948, .exit = 0x76e0, .test = 0x49a8, .bottom = 0x50f8, .ray = {30, 23, 24, 25, 26, 27, 28},
         .view = 0x4888, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xd5, .tmin = Tmin::reg_at(31, 0x5360), .outputs = n0, .loads = l2,
         .body = Body{.c = 0x53e8, .j = 0x70f0, .decision = 63, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l3, .scalars = n2}},
};
constexpr size_t own_lanes[] = {0x34b8, 0x4270, 0x5f58, 0x6d10};
constexpr size_t unrolled[] = {0xc2f0};
}  // namespace p_96ccb14e

// 2 walks (32-bit node tests), each with a candidate body.
namespace p_9701445d {
constexpr size_t a0[] = {0x1c78};
constexpr Named n0[] = {
    {38, M::Hit}, {41, M::Instance}, {36, M::CommittedTOrEntry}, {37, M::BaryI}, {35, M::BaryJ}, {42, M::Zero},
};
constexpr Load l0[] = {
    {0x2c8c, F::Contribution}, {0x2cb8, F::Base}, {0x2ce8, F::Geometry}, {0x2d18, F::Base}, {0x2d64, F::Primitive},
};
constexpr Named n1[] = {{65, M::T}, {51, M::Hit}};
constexpr Load l1[] = {{0x27e4, F::Contribution}, {0x281c, F::Base}, {0x284c, F::Geometry}, {0x2910, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {63, M::Instance}};
constexpr size_t a1[] = {0x71bc};
constexpr Named n3[] = {
    {28, M::Hit}, {31, M::Instance}, {25, M::CommittedTOrEntry}, {27, M::BaryI}, {26, M::BaryJ}, {32, M::Zero},
};
constexpr Load l2[] = {
    {0x81a4, F::Contribution}, {0x81d0, F::Base}, {0x8200, F::Geometry}, {0x8234, F::Base}, {0x827c, F::Primitive},
};
constexpr Named n4[] = {{55, M::T}, {41, M::Hit}};
constexpr Load l3[] = {{0x7d24, F::Contribution}, {0x7d5c, F::Base}, {0x7d8c, F::Geometry}, {0x7e20, F::InstanceId}};
constexpr Named n5[] = {{48, M::Offset}, {49, M::Offset}, {73, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x1cf8, .exit = 0x2bf8, .test = 0x1d50, .bottom = 0x24a4, .ray = {36, 34, 43, 44, 30, 31, 32},
         .view = 0x1bc0, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 40, .mask = 0xa0, .tmin = Tmin::reg_at(39, 0x276c), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x27b0, .j = 0x29ec, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x7228, .exit = 0x8110, .test = 0x7280, .bottom = 0x79e4, .ray = {25, 24, 33, 34, 20, 21, 22},
         .view = 0x70f4, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 30, .mask = 0xa0, .tmin = Tmin::reg_at(29, 0x7cac), .outputs = n3, .loads = l2,
         .body = Body{.c = 0x7cf0, .j = 0x7f04, .decision = 59, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l3, .scalars = n5}},
};
}  // namespace p_9701445d

// 3 walks (64-bit node tests), each with a candidate body.
namespace p_9ac4b1d1 {
constexpr size_t a0[] = {0x84c};
constexpr Named n0[] = {
    {33, M::Hit}, {34, M::Instance}, {27, M::CommittedTOrEntry}, {32, M::HitKind}, {28, M::BaryI}, {29, M::BaryJ},
    {46, M::Zero},
};
constexpr Load l0[] = {
    {0x1508, F::Contribution}, {0x1534, F::Base}, {0x1568, F::Geometry}, {0x15b8, F::Base}, {0x15ec, F::Geometry},
    {0x1648, F::InstanceIndex}, {0x167c, F::Base}, {0x16c8, F::Primitive},
};
constexpr Named n1[] = {{48, M::T}, {18, M::Hit}, {24, M::Instance}};
constexpr Load l1[] = {
    {0xfcc, F::Contribution}, {0xff8, F::Base}, {0x102c, F::Geometry}, {0x10d0, F::InstanceId}, {0x1154, F::Base},
    {0x11b0, F::Primitive}, {0x122c, F::InstanceId},
};
constexpr size_t a1[] = {0x1790};
constexpr Named n2[] = {{30, M::Hit}, {26, M::CommittedTOrEntry}, {48, M::Zero}};
constexpr Named n3[] = {{45, M::T}, {49, M::HitKind}, {51, M::Zero}, {28, M::Hit}};
constexpr size_t a2[] = {0x2178};
constexpr Named n4[] = {{32, M::Hit}, {28, M::CommittedTOrEntry}, {50, M::Zero}};
constexpr Named n5[] = {{47, M::T}, {51, M::HitKind}, {53, M::Zero}, {30, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x8d0, .exit = 0x1430, .test = 0xb7c, .ray = {27, 36, 38, 45, 26, 35, 39}, .view = 0x7b4,
         .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f), .outputs = n0,
         .loads = l0,
         .body = Body{.c = 0xf90, .j = 0x128c, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x1818, .exit = 0x2030, .test = 0x1ab8, .ray = {26, 33, 35, 42, 32, 34, 37}, .view = 0x1714,
         .roots = a1, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n2,
         .body = Body{.c = 0x1eac, .j = 0x1ec8, .decision = 49, .commit = {Commit::Ne, 0xfeu}, .candidates = n3}},
    Site{.entry = 0x2200, .exit = 0x2980, .test = 0x246c, .ray = {28, 35, 37, 44, 34, 36, 39}, .view = 0x1714,
         .roots = a2, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n4,
         .body = Body{.c = 0x281c, .j = 0x2830, .decision = 51, .commit = {Commit::Ne, 0xfeu}, .candidates = n5}},
};
}  // namespace p_9ac4b1d1

// 6 walks (32-bit node tests), each with a candidate body.
namespace p_9ad35778 {
constexpr size_t a0[] = {0x1c6c};
constexpr Named n0[] = {
    {43, M::Hit}, {44, M::Instance}, {46, M::CommittedTOrEntry}, {48, M::HitKind}, {38, M::BaryI}, {39, M::BaryJ},
    {42, M::Zero},
};
constexpr Load l0[] = {{0x2bdc, F::Contribution}, {0x2c00, F::Base}, {0x2c34, F::Geometry}};
constexpr Named n1[] = {{67, M::T}, {51, M::Hit}};
constexpr Load l1[] = {{0x2798, F::Contribution}, {0x27cc, F::Base}, {0x27fc, F::Geometry}, {0x2890, F::InstanceId}};
constexpr Named n2[] = {{8, M::Offset}, {30, M::Offset}, {31, M::Offset}, {66, M::Instance}};
constexpr uint8_t g0[] = {1, 2};
constexpr size_t a1[] = {0x2cdc};
constexpr Named n3[] = {
    {43, M::Hit}, {44, M::Instance}, {49, M::CommittedTOrEntry}, {38, M::BaryI}, {39, M::BaryJ}, {42, M::Zero},
};
constexpr Named n4[] = {{70, M::T}, {55, M::Hit}};
constexpr Load l2[] = {{0x37bc, F::Contribution}, {0x37f4, F::Base}, {0x3824, F::Geometry}, {0x38b8, F::InstanceId}};
constexpr Named n5[] = {{38, M::Offset}, {39, M::Offset}, {69, M::Instance}};
constexpr uint8_t g1[] = {0, 2};
constexpr size_t a2[] = {0x3c24};
constexpr Named n6[] = {
    {43, M::Hit}, {44, M::Instance}, {46, M::CommittedTOrEntry}, {38, M::BaryI}, {39, M::BaryJ}, {42, M::Zero},
};
constexpr Load l3[] = {
    {0x4c04, F::Contribution}, {0x4c30, F::Base}, {0x4c60, F::Geometry}, {0x4c90, F::Base}, {0x4cdc, F::Primitive},
};
constexpr Named n7[] = {{67, M::T}, {54, M::Hit}};
constexpr Load l4[] = {{0x478c, F::Contribution}, {0x47c4, F::Base}, {0x47f4, F::Geometry}, {0x4888, F::InstanceId}};
constexpr Named n8[] = {{36, M::Offset}, {37, M::Offset}, {68, M::Instance}};
constexpr uint8_t g2[] = {0, 1};
constexpr size_t a3[] = {0x9160};
constexpr Named n9[] = {
    {33, M::Hit}, {34, M::Instance}, {36, M::CommittedTOrEntry}, {38, M::HitKind}, {29, M::BaryI}, {28, M::BaryJ},
    {32, M::Zero},
};
constexpr Load l5[] = {{0xa0d4, F::Contribution}, {0xa0f8, F::Base}, {0xa12c, F::Geometry}};
constexpr Named n10[] = {{58, M::T}, {41, M::Hit}};
constexpr Load l6[] = {{0x9c88, F::Contribution}, {0x9cbc, F::Base}, {0x9cec, F::Geometry}, {0x9d80, F::InstanceId}};
constexpr Named n11[] = {{8, M::Offset}, {30, M::Offset}, {31, M::Offset}, {61, M::Instance}};
constexpr uint8_t g3[] = {4, 5};
constexpr size_t a4[] = {0xa1d4};
constexpr Named n12[] = {
    {33, M::Hit}, {34, M::Instance}, {40, M::CommittedTOrEntry}, {29, M::BaryI}, {28, M::BaryJ}, {32, M::Zero},
};
constexpr Named n13[] = {{61, M::T}, {45, M::Hit}};
constexpr Load l7[] = {{0xacd4, F::Contribution}, {0xad0c, F::Base}, {0xad3c, F::Geometry}, {0xadd0, F::InstanceId}};
constexpr Named n14[] = {{34, M::Offset}, {35, M::Offset}, {65, M::Instance}};
constexpr uint8_t g4[] = {3, 5};
constexpr size_t a5[] = {0xb134};
constexpr Named n15[] = {
    {33, M::Hit}, {34, M::Instance}, {36, M::CommittedTOrEntry}, {29, M::BaryI}, {28, M::BaryJ}, {32, M::Zero},
};
constexpr Load l8[] = {
    {0xc124, F::Contribution}, {0xc150, F::Base}, {0xc180, F::Geometry}, {0xc1b4, F::Base}, {0xc1fc, F::Primitive},
};
constexpr Named n16[] = {{57, M::T}, {44, M::Hit}};
constexpr Load l9[] = {{0xbcac, F::Contribution}, {0xbce4, F::Base}, {0xbd14, F::Geometry}, {0xbda8, F::InstanceId}};
constexpr Named n17[] = {{36, M::Offset}, {37, M::Offset}, {63, M::Instance}};
constexpr uint8_t g5[] = {3, 4};
constexpr Site sites[] = {
    Site{.entry = 0x1d08, .exit = 0x2b80, .test = 0x1d60, .bottom = 0x2470, .ray = {46, 35, 36, 37, 29, 30, 31},
         .view = 0x1bbc, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(47, 0x26e0), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2764, .j = 0x2964, .decision = 70, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2},
         .group = g0},
    Site{.entry = 0x2d60, .exit = 0x3ba8, .test = 0x2db8, .bottom = 0x34c8, .ray = {49, 48, 46, 33, 29, 30, 31},
         .view = 0x1bbc, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(47, 0x3750), .outputs = n3,
         .body = Body{.c = 0x3798, .j = 0x39a4, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l2, .scalars = n5},
         .group = g1},
    Site{.entry = 0x3ca0, .exit = 0x4b70, .test = 0x3cf8, .bottom = 0x444c, .ray = {46, 35, 36, 37, 29, 30, 31},
         .view = 0x3bd4, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 47, .mask = 0xa0, .tmin = Tmin::reg_at(40, 0x4714), .outputs = n6, .loads = l3,
         .body = Body{.c = 0x4758, .j = 0x496c, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l4, .scalars = n8},
         .group = g2},
    Site{.entry = 0x91f0, .exit = 0xa078, .test = 0x9248, .bottom = 0x9960, .ray = {36, 25, 26, 27, 7, 20, 21},
         .view = 0x90a8, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(37, 0x9bd0), .outputs = n9, .loads = l5,
         .body = Body{.c = 0x9c54, .j = 0x9e54, .decision = 61, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n10, .loads = l6, .scalars = n11},
         .group = g3},
    Site{.entry = 0xa258, .exit = 0xb0b8, .test = 0xa2b0, .bottom = 0xa9ec, .ray = {40, 38, 36, 23, 7, 20, 21},
         .view = 0x90a8, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(37, 0xac50), .outputs = n12,
         .body = Body{.c = 0xacb0, .j = 0xaeb4, .decision = 63, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n13, .loads = l7, .scalars = n14},
         .group = g4},
    Site{.entry = 0xb1b0, .exit = 0xc090, .test = 0xb208, .bottom = 0xb96c, .ray = {36, 25, 26, 27, 7, 20, 21},
         .view = 0xb0e4, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 37, .mask = 0xa0, .tmin = Tmin::reg_at(30, 0xbc34), .outputs = n15, .loads = l8,
         .body = Body{.c = 0xbc78, .j = 0xbe8c, .decision = 61, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n16, .loads = l9, .scalars = n17},
         .group = g5},
};
}  // namespace p_9ad35778

// 4 walks (32-bit node tests), each with a candidate body.
namespace p_a1b20bc4 {
constexpr size_t a0[] = {0x7f8};
constexpr Named n0[] = {{24, M::Hit}, {25, M::Instance}, {27, M::CommittedTOrEntry}, {26, M::Zero}};
constexpr Load l0[] = {{0x1778, F::Contribution}, {0x1798, F::Base}, {0x17c4, F::Geometry}};
constexpr Named n1[] = {{45, M::T}, {29, M::Hit}};
constexpr Load l1[] = {{0x134c, F::Contribution}, {0x1384, F::Base}, {0x13b4, F::Geometry}, {0x144c, F::InstanceId}};
constexpr Named n2[] = {{40, M::Offset}, {41, M::Offset}, {92, M::Instance}};
constexpr size_t a1[] = {0x1934};
constexpr Named n3[] = {{25, M::Hit}, {21, M::CommittedTOrEntry}, {26, M::Zero}};
constexpr Named n4[] = {{44, M::T}, {28, M::Hit}};
constexpr Load l2[] = {{0x23e4, F::Contribution}, {0x241c, F::Base}, {0x244c, F::Geometry}, {0x24e4, F::InstanceId}};
constexpr Named n5[] = {{40, M::Offset}, {41, M::Offset}, {93, M::Instance}};
constexpr size_t a2[] = {0x2c10};
constexpr Named n6[] = {{25, M::Hit}, {26, M::Instance}, {28, M::CommittedTOrEntry}, {27, M::Zero}};
constexpr Load l3[] = {{0x3b88, F::Contribution}, {0x3ba8, F::Base}, {0x3bd4, F::Geometry}};
constexpr Named n7[] = {{46, M::T}, {30, M::Hit}};
constexpr Load l4[] = {{0x375c, F::Contribution}, {0x3794, F::Base}, {0x37c4, F::Geometry}, {0x385c, F::InstanceId}};
constexpr Named n8[] = {{16, M::Offset}, {17, M::Offset}, {87, M::Instance}};
constexpr size_t a3[] = {0x3d40};
constexpr Named n9[] = {{26, M::Hit}, {22, M::CommittedTOrEntry}, {27, M::Zero}};
constexpr Load l5[] = {{0x47f4, F::Contribution}, {0x482c, F::Base}, {0x485c, F::Geometry}, {0x48f4, F::InstanceId}};
constexpr Named n10[] = {{16, M::Offset}, {17, M::Offset}, {86, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x908, .exit = 0x1720, .test = 0x96c, .bottom = 0x1050, .ray = {27, 12, 17, 18, 14, 15, 16},
         .view = 0x780, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xa0, .tmin = Tmin::reg_at(22, 0x12c0), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x1318, .j = 0x1524, .decision = 43, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x19a0, .exit = 0x27a8, .test = 0x1a04, .bottom = 0x20e8, .ray = {21, 12, 17, 18, 14, 15, 16},
         .view = 0x790, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xa0, .tmin = Tmin::reg_at(20, 0x2358), .outputs = n3,
         .body = Body{.c = 0x23b0, .j = 0x25bc, .decision = 42, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l2, .scalars = n5}},
    Site{.entry = 0x2d18, .exit = 0x3b30, .test = 0x2d7c, .bottom = 0x3460, .ray = {28, 17, 18, 19, 14, 15, 16},
         .view = 0x780, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xa0, .tmin = Tmin::reg_at(23, 0x36d0), .outputs = n6, .loads = l3,
         .body = Body{.c = 0x3728, .j = 0x3934, .decision = 44, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l4, .scalars = n8}},
    Site{.entry = 0x3db0, .exit = 0x4bb8, .test = 0x3e14, .bottom = 0x44f8, .ray = {22, 17, 18, 19, 14, 15, 16},
         .view = 0x790, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xa0, .tmin = Tmin::reg_at(21, 0x4768), .outputs = n9,
         .body = Body{.c = 0x47c0, .j = 0x49cc, .decision = 43, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l5, .scalars = n10}},
};
}  // namespace p_a1b20bc4

// 12 walks (32-bit node tests), each with a candidate body.
namespace p_a41f0b55 {
constexpr size_t a0[] = {0x1ee8};
constexpr Named n0[] = {
    {34, M::Hit}, {35, M::Instance}, {33, M::CommittedTOrEntry}, {27, M::BaryI}, {25, M::BaryJ}, {43, M::Zero},
};
constexpr Load l0[] = {
    {0x2f54, F::Contribution}, {0x2f80, F::Base}, {0x2fb0, F::Geometry}, {0x2fe4, F::Base}, {0x302c, F::Primitive},
};
constexpr Named n1[] = {{63, M::T}, {49, M::Hit}};
constexpr Load l1[] = {{0x2aa4, F::Contribution}, {0x2adc, F::Base}, {0x2b0c, F::Geometry}, {0x2bd0, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {46, M::Instance}};
constexpr size_t a1[] = {0x3c68};
constexpr Load l2[] = {
    {0x4ce4, F::Contribution}, {0x4d10, F::Base}, {0x4d40, F::Geometry}, {0x4d74, F::Base}, {0x4dbc, F::Primitive},
};
constexpr Load l3[] = {{0x4834, F::Contribution}, {0x486c, F::Base}, {0x489c, F::Geometry}, {0x4960, F::InstanceId}};
constexpr Named n3[] = {{24, M::Offset}, {25, M::Offset}, {47, M::Instance}};
constexpr size_t a2[] = {0x6f68};
constexpr Named n4[] = {
    {42, M::Hit}, {45, M::Instance}, {41, M::CommittedTOrEntry}, {27, M::BaryI}, {25, M::BaryJ}, {43, M::Zero},
};
constexpr Load l4[] = {
    {0x7fc4, F::Contribution}, {0x7ff0, F::Base}, {0x8020, F::Geometry}, {0x8054, F::Base}, {0x809c, F::Primitive},
};
constexpr Named n5[] = {{70, M::T}, {56, M::Hit}};
constexpr Load l5[] = {{0x7b1c, F::Contribution}, {0x7b54, F::Base}, {0x7b84, F::Geometry}, {0x7c48, F::InstanceId}};
constexpr Named n6[] = {{28, M::Offset}, {29, M::Offset}, {62, M::Instance}};
constexpr size_t a3[] = {0x8c44};
constexpr Named n7[] = {
    {42, M::Hit}, {44, M::Instance}, {41, M::CommittedTOrEntry}, {27, M::BaryI}, {25, M::BaryJ}, {43, M::Zero},
};
constexpr Load l6[] = {
    {0x9c8c, F::Contribution}, {0x9cb8, F::Base}, {0x9ce8, F::Geometry}, {0x9d18, F::Base}, {0x9d64, F::Primitive},
};
constexpr Load l7[] = {{0x97e4, F::Contribution}, {0x981c, F::Base}, {0x984c, F::Geometry}, {0x9910, F::InstanceId}};
constexpr Named n8[] = {{26, M::Offset}, {27, M::Offset}, {47, M::Instance}};
constexpr size_t a4[] = {0xd2f0};
constexpr Named n9[] = {
    {34, M::Hit}, {37, M::Instance}, {33, M::CommittedTOrEntry}, {27, M::BaryI}, {25, M::BaryJ}, {43, M::Zero},
};
constexpr Load l8[] = {
    {0xe35c, F::Contribution}, {0xe388, F::Base}, {0xe3b8, F::Geometry}, {0xe3ec, F::Base}, {0xe434, F::Primitive},
};
constexpr Load l9[] = {{0xdeac, F::Contribution}, {0xdee4, F::Base}, {0xdf14, F::Geometry}, {0xdfd8, F::InstanceId}};
constexpr size_t a5[] = {0xf060};
constexpr Load l10[] = {
    {0x100cc, F::Contribution}, {0x100f8, F::Base}, {0x10128, F::Geometry}, {0x1015c, F::Base},
    {0x101a4, F::Primitive},
};
constexpr Load l11[] = {{0xfc1c, F::Contribution}, {0xfc54, F::Base}, {0xfc84, F::Geometry}, {0xfd48, F::InstanceId}};
constexpr size_t a6[] = {0x1234c};
constexpr Load l12[] = {
    {0x133ac, F::Contribution}, {0x133d8, F::Base}, {0x13408, F::Geometry}, {0x1343c, F::Base},
    {0x13484, F::Primitive},
};
constexpr Load l13[] = {
    {0x12f04, F::Contribution}, {0x12f3c, F::Base}, {0x12f6c, F::Geometry}, {0x13030, F::InstanceId},
};
constexpr Named n10[] = {{28, M::Offset}, {29, M::Offset}, {57, M::Instance}};
constexpr size_t a7[] = {0x1402c};
constexpr Load l14[] = {
    {0x15064, F::Contribution}, {0x15090, F::Base}, {0x150c0, F::Geometry}, {0x150f0, F::Base},
    {0x1513c, F::Primitive},
};
constexpr Load l15[] = {
    {0x14bbc, F::Contribution}, {0x14bf4, F::Base}, {0x14c24, F::Geometry}, {0x14ce8, F::InstanceId},
};
constexpr size_t a8[] = {0x1863c};
constexpr Named n11[] = {
    {23, M::Hit}, {27, M::Instance}, {22, M::CommittedTOrEntry}, {16, M::BaryI}, {7, M::BaryJ}, {32, M::Zero},
};
constexpr Load l16[] = {
    {0x196a4, F::Contribution}, {0x196d0, F::Base}, {0x19700, F::Geometry}, {0x19734, F::Base},
    {0x1977c, F::Primitive},
};
constexpr Named n12[] = {{52, M::T}, {38, M::Hit}};
constexpr Load l17[] = {
    {0x191f4, F::Contribution}, {0x1922c, F::Base}, {0x1925c, F::Geometry}, {0x19320, F::InstanceId},
};
constexpr size_t a9[] = {0x1a3a8};
constexpr Named n13[] = {
    {23, M::Hit}, {26, M::Instance}, {22, M::CommittedTOrEntry}, {16, M::BaryI}, {7, M::BaryJ}, {32, M::Zero},
};
constexpr Load l18[] = {
    {0x1b414, F::Contribution}, {0x1b440, F::Base}, {0x1b470, F::Geometry}, {0x1b4a4, F::Base},
    {0x1b4ec, F::Primitive},
};
constexpr Load l19[] = {
    {0x1af64, F::Contribution}, {0x1af9c, F::Base}, {0x1afcc, F::Geometry}, {0x1b090, F::InstanceId},
};
constexpr size_t a10[] = {0x1d6a0};
constexpr Named n14[] = {
    {31, M::Hit}, {33, M::Instance}, {30, M::CommittedTOrEntry}, {16, M::BaryI}, {7, M::BaryJ}, {32, M::Zero},
};
constexpr Load l20[] = {
    {0x1e6f4, F::Contribution}, {0x1e720, F::Base}, {0x1e750, F::Geometry}, {0x1e780, F::Base},
    {0x1e7cc, F::Primitive},
};
constexpr Named n15[] = {{59, M::T}, {45, M::Hit}};
constexpr Load l21[] = {
    {0x1e24c, F::Contribution}, {0x1e284, F::Base}, {0x1e2b4, F::Geometry}, {0x1e378, F::InstanceId},
};
constexpr Named n16[] = {{28, M::Offset}, {29, M::Offset}, {50, M::Instance}};
constexpr size_t a11[] = {0x1f37c};
constexpr Load l22[] = {
    {0x203ac, F::Contribution}, {0x203d8, F::Base}, {0x20408, F::Geometry}, {0x20438, F::Base},
    {0x20484, F::Primitive},
};
constexpr Load l23[] = {
    {0x1ff04, F::Contribution}, {0x1ff3c, F::Base}, {0x1ff6c, F::Geometry}, {0x20030, F::InstanceId},
};
constexpr Named n17[] = {{26, M::Offset}, {27, M::Offset}, {41, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x1fb0, .exit = 0x2ec0, .test = 0x2008, .bottom = 0x2760, .ray = {33, 40, 41, 42, 31, 32, 29},
         .view = 0x1b54, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 39, .mask = 0xa0, .tmin = Tmin::reg_at(44, 0x2a2c), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2a70, .j = 0x2cb4, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x3d30, .exit = 0x4c50, .test = 0x3d88, .bottom = 0x44f4, .ray = {33, 40, 41, 42, 31, 32, 29},
         .view = 0x1b54, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 39, .mask = 0xa0, .tmin = Tmin::reg_at(44, 0x47bc), .outputs = n0, .loads = l2,
         .body = Body{.c = 0x4800, .j = 0x4a44, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l3, .scalars = n3}},
    Site{.entry = 0x7030, .exit = 0x7f30, .test = 0x7088, .bottom = 0x77dc, .ray = {41, 52, 53, 54, 40, 36, 39},
         .view = 0x1b54, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 47, .mask = 0xa0, .tmin = Tmin::reg_at(48, 0x7aa4), .outputs = n4, .loads = l4,
         .body = Body{.c = 0x7ae8, .j = 0x7d2c, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l5, .scalars = n6}},
    Site{.entry = 0x8d10, .exit = 0x9bf8, .test = 0x8d68, .bottom = 0x9498, .ray = {41, 52, 53, 54, 40, 36, 39},
         .view = 0x1b54, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 47, .mask = 0xa0, .tmin = Tmin::reg_at(48, 0x976c), .outputs = n7, .loads = l6,
         .body = Body{.c = 0x97b0, .j = 0x99f4, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l7, .scalars = n8}},
    Site{.entry = 0xd3b8, .exit = 0xe2c8, .test = 0xd410, .bottom = 0xdb68, .ray = {33, 40, 41, 42, 29, 31, 32},
         .view = 0xcf5c, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 39, .mask = 0xa0, .tmin = Tmin::reg_at(44, 0xde34), .outputs = n9, .loads = l8,
         .body = Body{.c = 0xde78, .j = 0xe0bc, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l9, .scalars = n2}},
    Site{.entry = 0xf128, .exit = 0x10038, .test = 0xf180, .bottom = 0xf8dc, .ray = {33, 40, 41, 42, 29, 31, 32},
         .view = 0xcf5c, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 39, .mask = 0xa0, .tmin = Tmin::reg_at(44, 0xfba4), .outputs = n0, .loads = l10,
         .body = Body{.c = 0xfbe8, .j = 0xfe2c, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l11, .scalars = n3}},
    Site{.entry = 0x12418, .exit = 0x13318, .test = 0x12470, .bottom = 0x12bc4, .ray = {41, 52, 53, 54, 36, 39, 40},
         .view = 0xcf5c, .roots = a6, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 47, .mask = 0xa0, .tmin = Tmin::reg_at(48, 0x12e8c), .outputs = n4, .loads = l12,
         .body = Body{.c = 0x12ed0, .j = 0x13114, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l13, .scalars = n10}},
    Site{.entry = 0x140f8, .exit = 0x14fd0, .test = 0x14150, .bottom = 0x14870, .ray = {41, 52, 53, 54, 36, 39, 40},
         .view = 0xcf5c, .roots = a7, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 47, .mask = 0xa0, .tmin = Tmin::reg_at(48, 0x14b44), .outputs = n7, .loads = l14,
         .body = Body{.c = 0x14b88, .j = 0x14dcc, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l15, .scalars = n8}},
    Site{.entry = 0x18700, .exit = 0x19610, .test = 0x18758, .bottom = 0x18eb0, .ray = {22, 29, 30, 31, 18, 20, 21},
         .view = 0x182a8, .roots = a8, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 28, .mask = 0xa0, .tmin = Tmin::reg_at(33, 0x1917c), .outputs = n11, .loads = l16,
         .body = Body{.c = 0x191c0, .j = 0x19404, .decision = 56, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n12, .loads = l17, .scalars = n2}},
    Site{.entry = 0x1a470, .exit = 0x1b380, .test = 0x1a4c8, .bottom = 0x1ac24, .ray = {22, 29, 30, 31, 18, 20, 21},
         .view = 0x182a8, .roots = a9, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 28, .mask = 0xa0, .tmin = Tmin::reg_at(33, 0x1aeec), .outputs = n13, .loads = l18,
         .body = Body{.c = 0x1af30, .j = 0x1b174, .decision = 56, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n12, .loads = l19, .scalars = n3}},
    Site{.entry = 0x1d760, .exit = 0x1e660, .test = 0x1d7b8, .bottom = 0x1df0c, .ray = {30, 41, 42, 43, 29, 25, 28},
         .view = 0x182a8, .roots = a10, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 36, .mask = 0xa0, .tmin = Tmin::reg_at(37, 0x1e1d4), .outputs = n14, .loads = l20,
         .body = Body{.c = 0x1e218, .j = 0x1e45c, .decision = 63, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n15, .loads = l21, .scalars = n16}},
    Site{.entry = 0x1f440, .exit = 0x20318, .test = 0x1f498, .bottom = 0x1fbb8, .ray = {30, 41, 42, 43, 29, 25, 28},
         .view = 0x182a8, .roots = a11, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 36, .mask = 0xa0, .tmin = Tmin::reg_at(37, 0x1fe8c), .outputs = n14, .loads = l22,
         .body = Body{.c = 0x1fed0, .j = 0x20114, .decision = 63, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n15, .loads = l23, .scalars = n17}},
};
}  // namespace p_a41f0b55

// 3 walks (64-bit node tests), each with a candidate body.
namespace p_a74a0746 {
constexpr size_t a0[] = {0x7d4};
constexpr Named n0[] = {
    {19, M::Hit}, {15, M::Instance}, {5, M::CommittedTOrEntry}, {24, M::HitKind}, {23, M::BaryI}, {22, M::BaryJ},
    {44, M::Zero},
};
constexpr Load l0[] = {
    {0x144c, F::Contribution}, {0x1478, F::Base}, {0x14a8, F::Geometry}, {0x14f0, F::Base}, {0x1520, F::Geometry},
    {0x1568, F::InstanceIndex}, {0x1598, F::Base}, {0x15e0, F::Primitive},
};
constexpr Named n1[] = {{42, M::T}, {53, M::HitKind}, {7, M::Hit}, {27, M::Instance}};
constexpr Load l1[] = {
    {0xf2c, F::Contribution}, {0xf58, F::Base}, {0xf88, F::Geometry}, {0x108c, F::InstanceId}, {0x1110, F::Base},
    {0x1158, F::Primitive}, {0x11c4, F::InstanceId},
};
constexpr size_t a1[] = {0x1864};
constexpr Named n2[] = {
    {20, M::Hit}, {15, M::Instance}, {5, M::CommittedTOrEntry}, {24, M::HitKind}, {23, M::BaryI}, {22, M::BaryJ},
    {51, M::Zero},
};
constexpr Load l2[] = {
    {0x24a4, F::Contribution}, {0x24d0, F::Base}, {0x2500, F::Geometry}, {0x2548, F::Base}, {0x2578, F::Geometry},
    {0x25c0, F::InstanceIndex}, {0x25f0, F::Base}, {0x2638, F::Primitive},
};
constexpr Named n3[] = {{49, M::T}, {60, M::HitKind}, {16, M::Hit}, {34, M::Instance}};
constexpr Load l3[] = {
    {0x1f84, F::Contribution}, {0x1fb0, F::Base}, {0x1fe0, F::Geometry}, {0x20e4, F::InstanceId}, {0x2164, F::Base},
    {0x21b0, F::Primitive}, {0x221c, F::InstanceId},
};
constexpr size_t a2[] = {0x3890};
constexpr Named n4[] = {{28, M::Hit}, {23, M::CommittedTOrEntry}, {47, M::Zero}};
constexpr Named n5[] = {{44, M::T}, {48, M::HitKind}, {50, M::Zero}, {27, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x8c0, .exit = 0x13a0, .test = 0xb28, .ray = {5, 30, 32, 35, 29, 31, 33}, .view = 0x22c,
         .roots = a0, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n0,
         .loads = l0,
         .body = Body{.c = 0xef4, .j = 0x122c, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x1918, .exit = 0x23f8, .test = 0x1b80, .ray = {5, 37, 39, 46, 36, 38, 40}, .view = 0x22c,
         .roots = a1, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n2,
         .loads = l2,
         .body = Body{.c = 0x1f4c, .j = 0x2284, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n3, .loads = l3}},
    Site{.entry = 0x38d0, .exit = 0x4050, .test = 0x3b38, .ray = {23, 32, 34, 41, 31, 33, 36}, .view = 0x3810,
         .roots = a2, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n4,
         .body = Body{.c = 0x3eec, .j = 0x3f00, .decision = 48, .commit = {Commit::Ne, 0xfeu}, .candidates = n5}},
};
}  // namespace p_a74a0746

// 4 walks (32-bit node tests), each with a candidate body.
namespace p_a96bb7e1 {
constexpr size_t a0[] = {0x1d44};
constexpr Named n0[] = {
    {32, M::Hit}, {35, M::Instance}, {31, M::CommittedTOrEntry}, {26, M::BaryI}, {25, M::BaryJ}, {41, M::Zero},
};
constexpr Load l0[] = {
    {0x2dac, F::Contribution}, {0x2dd8, F::Base}, {0x2e08, F::Geometry}, {0x2e3c, F::Base}, {0x2e84, F::Primitive},
};
constexpr Named n1[] = {{61, M::T}, {47, M::Hit}};
constexpr Load l1[] = {{0x28fc, F::Contribution}, {0x2934, F::Base}, {0x2964, F::Geometry}, {0x2a28, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {61, M::Instance}};
constexpr size_t a1[] = {0x4ed4};
constexpr Named n3[] = {
    {39, M::Hit}, {42, M::Instance}, {38, M::CommittedTOrEntry}, {26, M::BaryI}, {25, M::BaryJ}, {40, M::Zero},
};
constexpr Load l2[] = {
    {0x5f34, F::Contribution}, {0x5f60, F::Base}, {0x5f90, F::Geometry}, {0x5fc4, F::Base}, {0x600c, F::Primitive},
};
constexpr Named n4[] = {{68, M::T}, {54, M::Hit}};
constexpr Load l3[] = {{0x5a8c, F::Contribution}, {0x5ac4, F::Base}, {0x5af4, F::Geometry}, {0x5bb8, F::InstanceId}};
constexpr Named n5[] = {{22, M::Offset}, {23, M::Offset}, {45, M::Instance}};
constexpr size_t a2[] = {0x94d0};
constexpr Named n6[] = {
    {22, M::Hit}, {24, M::Instance}, {21, M::CommittedTOrEntry}, {16, M::BaryI}, {15, M::BaryJ}, {31, M::Zero},
};
constexpr Load l4[] = {
    {0xa54c, F::Contribution}, {0xa578, F::Base}, {0xa5a8, F::Geometry}, {0xa5dc, F::Base}, {0xa624, F::Primitive},
};
constexpr Named n7[] = {{51, M::T}, {37, M::Hit}};
constexpr Load l5[] = {{0xa09c, F::Contribution}, {0xa0d4, F::Base}, {0xa104, F::Geometry}, {0xa1c8, F::InstanceId}};
constexpr Named n8[] = {{24, M::Offset}, {25, M::Offset}, {56, M::Instance}};
constexpr size_t a3[] = {0xc680};
constexpr Named n9[] = {
    {29, M::Hit}, {31, M::Instance}, {28, M::CommittedTOrEntry}, {16, M::BaryI}, {15, M::BaryJ}, {30, M::Zero},
};
constexpr Load l6[] = {
    {0xd6e4, F::Contribution}, {0xd710, F::Base}, {0xd740, F::Geometry}, {0xd770, F::Base}, {0xd7bc, F::Primitive},
};
constexpr Named n10[] = {{58, M::T}, {44, M::Hit}};
constexpr Load l7[] = {{0xd23c, F::Contribution}, {0xd274, F::Base}, {0xd2a4, F::Geometry}, {0xd368, F::InstanceId}};
constexpr Named n11[] = {{22, M::Offset}, {23, M::Offset}, {47, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x1e08, .exit = 0x2d18, .test = 0x1e60, .bottom = 0x25bc, .ray = {31, 38, 39, 40, 27, 28, 29},
         .view = 0x1978, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 37, .mask = 0xa0, .tmin = Tmin::reg_at(42, 0x2884), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x28c8, .j = 0x2b0c, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x4fa0, .exit = 0x5ea0, .test = 0x4ff8, .bottom = 0x5748, .ray = {38, 50, 51, 52, 33, 36, 37},
         .view = 0x1978, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 44, .mask = 0xa0, .tmin = Tmin::reg_at(45, 0x5a14), .outputs = n3, .loads = l2,
         .body = Body{.c = 0x5a58, .j = 0x5c9c, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l3, .scalars = n5}},
    Site{.entry = 0x9598, .exit = 0xa4b8, .test = 0x95f0, .bottom = 0x9d5c, .ray = {21, 28, 29, 30, 17, 18, 19},
         .view = 0x9104, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 27, .mask = 0xa0, .tmin = Tmin::reg_at(32, 0xa024), .outputs = n6, .loads = l4,
         .body = Body{.c = 0xa068, .j = 0xa2ac, .decision = 55, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l5, .scalars = n8}},
    Site{.entry = 0xc740, .exit = 0xd650, .test = 0xc798, .bottom = 0xcef8, .ray = {28, 40, 41, 42, 23, 26, 27},
         .view = 0x9104, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 34, .mask = 0xa0, .tmin = Tmin::reg_at(35, 0xd1c4), .outputs = n9, .loads = l6,
         .body = Body{.c = 0xd208, .j = 0xd44c, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n10, .loads = l7, .scalars = n11}},
};
}  // namespace p_a96bb7e1

// 3 walks (64-bit node tests), each with a candidate body.
namespace p_aeb93e08 {
constexpr size_t a0[] = {0x8bc};
constexpr Named n0[] = {
    {18, M::Hit}, {14, M::Instance}, {10, M::CommittedTOrEntry}, {22, M::HitKind}, {21, M::BaryI}, {20, M::BaryJ},
    {43, M::Zero},
};
constexpr Load l0[] = {
    {0x1534, F::Contribution}, {0x1560, F::Base}, {0x1590, F::Geometry}, {0x15d8, F::Base}, {0x1608, F::Geometry},
    {0x1650, F::InstanceIndex}, {0x1680, F::Base}, {0x16c8, F::Primitive},
};
constexpr Named n1[] = {{41, M::T}, {52, M::HitKind}, {12, M::Hit}, {26, M::Instance}};
constexpr Load l1[] = {
    {0x1014, F::Contribution}, {0x1040, F::Base}, {0x1070, F::Geometry}, {0x1174, F::InstanceId}, {0x11f8, F::Base},
    {0x1240, F::Primitive}, {0x12ac, F::InstanceId},
};
constexpr size_t a1[] = {0x1948};
constexpr Named n2[] = {
    {23, M::Hit}, {14, M::Instance}, {10, M::CommittedTOrEntry}, {22, M::HitKind}, {21, M::BaryI}, {20, M::BaryJ},
    {50, M::Zero},
};
constexpr Load l2[] = {
    {0x258c, F::Contribution}, {0x25b8, F::Base}, {0x25e8, F::Geometry}, {0x2630, F::Base}, {0x2660, F::Geometry},
    {0x26a8, F::InstanceIndex}, {0x26d8, F::Base}, {0x2720, F::Primitive},
};
constexpr Named n3[] = {{48, M::T}, {59, M::HitKind}, {25, M::Hit}, {33, M::Instance}};
constexpr Load l3[] = {
    {0x206c, F::Contribution}, {0x2098, F::Base}, {0x20c8, F::Geometry}, {0x21cc, F::InstanceId}, {0x224c, F::Base},
    {0x2298, F::Primitive}, {0x2304, F::InstanceId},
};
constexpr size_t a2[] = {0x4030};
constexpr Named n4[] = {{26, M::Hit}, {21, M::CommittedTOrEntry}, {45, M::Zero}};
constexpr Named n5[] = {{42, M::T}, {46, M::HitKind}, {48, M::Zero}, {25, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x9a8, .exit = 0x1488, .test = 0xc10, .ray = {10, 29, 31, 34, 28, 30, 32}, .view = 0x70,
         .roots = a0, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n0,
         .loads = l0,
         .body = Body{.c = 0xfdc, .j = 0x1314, .decision = 59, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x1a00, .exit = 0x24e0, .test = 0x1c68, .ray = {10, 36, 38, 45, 34, 37, 39}, .view = 0x70,
         .roots = a1, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n2,
         .loads = l2,
         .body = Body{.c = 0x2034, .j = 0x236c, .decision = 66, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n3, .loads = l3}},
    Site{.entry = 0x4070, .exit = 0x47f0, .test = 0x42d8, .ray = {21, 30, 32, 39, 29, 31, 34}, .view = 0x3fb0,
         .roots = a2, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n4,
         .body = Body{.c = 0x468c, .j = 0x46a0, .decision = 46, .commit = {Commit::Ne, 0xfeu}, .candidates = n5}},
};
}  // namespace p_aeb93e08

// 3 walks (32-bit node tests), 2 with a candidate body.
namespace p_afeea48b {
constexpr size_t a0[] = {0x870};
constexpr Named n0[] = {{33, M::Hit}, {35, M::Zero}, {36, M::CommittedTOrEntry}, {8, M::Stack}};
constexpr size_t a1[] = {0x1698};
constexpr Named n1[] = {{30, M::Hit}, {34, M::Instance}, {38, M::CommittedTOrEntry}, {35, M::Zero}};
constexpr Load l0[] = {{0x2630, F::Contribution}, {0x264c, F::Base}, {0x267c, F::Geometry}};
constexpr Named n2[] = {{54, M::T}, {37, M::Hit}};
constexpr Load l1[] = {{0x2214, F::Contribution}, {0x224c, F::Base}, {0x227c, F::Geometry}, {0x230c, F::InstanceId}};
constexpr Named n3[] = {{12, M::Offset}, {13, M::Offset}, {83, M::Instance}};
constexpr size_t a2[] = {0x281c};
constexpr Named n4[] = {{30, M::Hit}, {25, M::CommittedTOrEntry}, {35, M::Zero}};
constexpr Named n5[] = {{53, M::T}, {37, M::Hit}};
constexpr Load l2[] = {{0x3314, F::Contribution}, {0x334c, F::Base}, {0x337c, F::Geometry}, {0x340c, F::InstanceId}};
constexpr Named n6[] = {{12, M::Offset}, {13, M::Offset}, {73, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x978, .exit = 0x15b8, .test = 0x9e4, .bottom = 0x1118,
         .ray = {36, 24, 30, 32, ray_s(61), 63, ray_s(60)}, .view = 0x830, .roots = a0,
         .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_NON_OPAQUE, .mask = 0x10, .tmin = Tmin::constant(0.0f),
         .outputs = n0},
    Site{.entry = 0x1788, .exit = 0x25d8, .test = 0x17e0, .bottom = 0x1f18, .ray = {38, 21, 22, 23, 18, 19, 20},
         .view = 0x160c, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xa0, .tmin = Tmin::reg_at(28, 0x2188), .outputs = n1, .loads = l0,
         .body = Body{.c = 0x21e0, .j = 0x23dc, .decision = 52, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n2, .loads = l1, .scalars = n3}},
    Site{.entry = 0x2888, .exit = 0x36c8, .test = 0x28e0, .bottom = 0x3018, .ray = {25, 21, 22, 23, 18, 19, 20},
         .view = 0x27b8, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xa0, .tmin = Tmin::reg_at(27, 0x3288), .outputs = n4,
         .body = Body{.c = 0x32e0, .j = 0x34dc, .decision = 51, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l2, .scalars = n6}},
};
}  // namespace p_afeea48b

// 4 walks (32-bit node tests).
namespace p_b0f71128 {
constexpr size_t a0[] = {0x1a40};
constexpr Named n0[] = {{35, M::Hit}, {36, M::Instance}, {40, M::CommittedTOrEntry}, {39, M::Zero}};
constexpr Load l0[] = {{0x26e0, F::Contribution}, {0x2708, F::Base}, {0x2738, F::Geometry}};
constexpr size_t a1[] = {0x27a0};
constexpr Named n1[] = {{35, M::Hit}, {36, M::Instance}, {33, M::CommittedTOrEntry}, {37, M::Zero}};
constexpr Load l1[] = {{0x3428, F::Contribution}, {0x344c, F::Base}, {0x3480, F::Geometry}};
constexpr size_t a2[] = {0x3a64};
constexpr Named n2[] = {{19, M::Hit}, {20, M::Instance}, {79, M::CommittedTOrEntry}, {36, M::Zero}};
constexpr Load l2[] = {{0x4710, F::Contribution}, {0x4738, F::Base}, {0x4768, F::Geometry}};
constexpr size_t a3[] = {0x47c0};
constexpr Named n3[] = {{19, M::Hit}, {20, M::Instance}, {17, M::CommittedTOrEntry}, {35, M::Zero}};
constexpr Load l3[] = {{0x5438, F::Contribution}, {0x545c, F::Base}, {0x5490, F::Geometry}};
constexpr Site sites[] = {
    Site{.entry = 0x1ab0, .exit = 0x2660, .test = 0x1b08, .bottom = 0x21b8, .ray = {40, 70, 71, 72, 73, 74, 75},
         .view = 0x1990, .roots = a0,
         .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_FRONT_FACING_TRIANGLES | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 15, .mask = 0xc0, .tmin = Tmin::reg_at(79, 0x2474), .outputs = n0, .loads = l0},
    Site{.entry = 0x2808, .exit = 0x33b0, .test = 0x2860, .bottom = 0x2f10, .ray = {33, 70, 71, 72, 73, 74, 75},
         .view = 0x2758, .roots = a1,
         .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_FRONT_FACING_TRIANGLES | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 15, .mask = 0xc0, .tmin = Tmin::reg_at(32, 0x31cc), .outputs = n1, .loads = l1},
    Site{.entry = 0x3af8, .exit = 0x46a8, .test = 0x3b50, .bottom = 0x4208, .ray = {79, 70, 71, 72, 73, 74, 75},
         .view = 0x1990, .roots = a2,
         .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_FRONT_FACING_TRIANGLES | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 15, .mask = 0xc0, .tmin = Tmin::reg_at(18, 0x44c4), .outputs = n2, .loads = l2},
    Site{.entry = 0x4828, .exit = 0x53d8, .test = 0x4880, .bottom = 0x4f38, .ray = {17, 70, 71, 72, 73, 74, 75},
         .view = 0x2758, .roots = a3,
         .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_FRONT_FACING_TRIANGLES | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 15, .mask = 0xc0, .tmin = Tmin::reg_at(16, 0x51f4), .outputs = n3, .loads = l3},
};
}  // namespace p_b0f71128

// 4 walks (32-bit node tests), each with a candidate body.
namespace p_b1e1f8b5 {
constexpr size_t a0[] = {0x1c58};
constexpr Named n0[] = {
    {30, M::Hit}, {31, M::Instance}, {29, M::CommittedTOrEntry}, {23, M::BaryI}, {21, M::BaryJ}, {38, M::Zero},
};
constexpr Load l0[] = {
    {0x2cc4, F::Contribution}, {0x2cf0, F::Base}, {0x2d20, F::Geometry}, {0x2d54, F::Base}, {0x2d9c, F::Primitive},
};
constexpr Named n1[] = {{58, M::T}, {44, M::Hit}};
constexpr Load l1[] = {{0x2814, F::Contribution}, {0x284c, F::Base}, {0x287c, F::Geometry}, {0x2940, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {62, M::Instance}};
constexpr size_t a1[] = {0x4dcc};
constexpr Named n3[] = {
    {33, M::Hit}, {35, M::Instance}, {32, M::CommittedTOrEntry}, {23, M::BaryI}, {21, M::BaryJ}, {34, M::Zero},
};
constexpr Load l2[] = {
    {0x5dfc, F::Contribution}, {0x5e28, F::Base}, {0x5e58, F::Geometry}, {0x5e88, F::Base}, {0x5ed4, F::Primitive},
};
constexpr Named n4[] = {{62, M::T}, {48, M::Hit}};
constexpr Load l3[] = {{0x5954, F::Contribution}, {0x598c, F::Base}, {0x59bc, F::Geometry}, {0x5a80, F::InstanceId}};
constexpr Named n5[] = {{26, M::Offset}, {27, M::Offset}, {48, M::Instance}};
constexpr size_t a2[] = {0x8a14};
constexpr Named n6[] = {
    {24, M::Hit}, {25, M::Instance}, {23, M::CommittedTOrEntry}, {17, M::BaryI}, {13, M::BaryJ}, {32, M::Zero},
};
constexpr Load l4[] = {
    {0x9a8c, F::Contribution}, {0x9ab8, F::Base}, {0x9ae8, F::Geometry}, {0x9b1c, F::Base}, {0x9b64, F::Primitive},
};
constexpr Named n7[] = {{52, M::T}, {38, M::Hit}};
constexpr Load l5[] = {{0x95dc, F::Contribution}, {0x9614, F::Base}, {0x9644, F::Geometry}, {0x9708, F::InstanceId}};
constexpr Named n8[] = {{24, M::Offset}, {25, M::Offset}, {56, M::Instance}};
constexpr size_t a3[] = {0xbb94};
constexpr Named n9[] = {
    {25, M::Hit}, {27, M::Instance}, {24, M::CommittedTOrEntry}, {17, M::BaryI}, {13, M::BaryJ}, {26, M::Zero},
};
constexpr Load l6[] = {
    {0xcbd4, F::Contribution}, {0xcc00, F::Base}, {0xcc30, F::Geometry}, {0xcc60, F::Base}, {0xccac, F::Primitive},
};
constexpr Load l7[] = {{0xc72c, F::Contribution}, {0xc764, F::Base}, {0xc794, F::Geometry}, {0xc858, F::InstanceId}};
constexpr Named n10[] = {{26, M::Offset}, {27, M::Offset}, {41, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x1d20, .exit = 0x2c30, .test = 0x1d78, .bottom = 0x24d4, .ray = {29, 35, 36, 37, 24, 25, 26},
         .view = 0x188c, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 34, .mask = 0xa0, .tmin = Tmin::reg_at(39, 0x279c), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x27e0, .j = 0x2a24, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x4e90, .exit = 0x5d68, .test = 0x4ee8, .bottom = 0x5608, .ray = {32, 44, 45, 46, 27, 30, 31},
         .view = 0x188c, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 38, .mask = 0xa0, .tmin = Tmin::reg_at(39, 0x58dc), .outputs = n3, .loads = l2,
         .body = Body{.c = 0x5920, .j = 0x5b64, .decision = 66, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l3, .scalars = n5}},
    Site{.entry = 0x8ad8, .exit = 0x99f8, .test = 0x8b30, .bottom = 0x929c, .ray = {23, 29, 30, 31, 18, 19, 20},
         .view = 0x8648, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 28, .mask = 0xa0, .tmin = Tmin::reg_at(33, 0x9564), .outputs = n6, .loads = l4,
         .body = Body{.c = 0x95a8, .j = 0x97ec, .decision = 56, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l5, .scalars = n8}},
    Site{.entry = 0xbc58, .exit = 0xcb40, .test = 0xbcb0, .bottom = 0xc3e0, .ray = {24, 7, 35, 36, 8, 9, 21},
         .view = 0x8648, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 30, .mask = 0xa0, .tmin = Tmin::reg_at(31, 0xc6b4), .outputs = n9, .loads = l6,
         .body = Body{.c = 0xc6f8, .j = 0xc93c, .decision = 56, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l7, .scalars = n10}},
};
}  // namespace p_b1e1f8b5

// 8 walks (64-bit node tests), each with a candidate body.
namespace p_b58eb3ca {
constexpr size_t a0[] = {0x7f0};
constexpr Named n0[] = {
    {23, M::Hit}, {22, M::Instance}, {21, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {45, M::Zero},
};
constexpr Load l0[] = {
    {0x190c, F::Contribution}, {0x1938, F::Base}, {0x1968, F::Geometry}, {0x19b0, F::Base}, {0x19e0, F::Geometry},
    {0x1a28, F::InstanceIndex}, {0x1a50, F::Base}, {0x1aa0, F::Primitive},
};
constexpr Named n1[] = {{43, M::T}, {54, M::HitKind}, {15, M::Hit}, {28, M::Instance}};
constexpr Load l1[] = {
    {0x13ec, F::Contribution}, {0x1418, F::Base}, {0x1448, F::Geometry}, {0x154c, F::InstanceId}, {0x15cc, F::Base},
    {0x1618, F::Primitive}, {0x1684, F::InstanceId},
};
constexpr size_t a1[] = {0xa54};
constexpr Named n2[] = {
    {15, M::Hit}, {17, M::Instance}, {21, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {41, M::Zero},
};
constexpr Load l2[] = {
    {0x25a4, F::Contribution}, {0x25d0, F::Base}, {0x2600, F::Geometry}, {0x2648, F::Base}, {0x2678, F::Geometry},
    {0x26c0, F::InstanceIndex}, {0x26f0, F::Base}, {0x2734, F::Primitive},
};
constexpr Named n3[] = {{39, M::T}, {50, M::HitKind}, {20, M::Hit}, {24, M::Instance}};
constexpr Load l3[] = {{0x21a4, F::Contribution}, {0x21d0, F::Base}, {0x2200, F::Geometry}, {0x2304, F::InstanceId}};
constexpr size_t a2[] = {0x29d4};
constexpr Named n4[] = {
    {21, M::Hit}, {22, M::Instance}, {18, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {47, M::Zero},
};
constexpr Load l4[] = {
    {0x34d4, F::Contribution}, {0x3500, F::Base}, {0x3530, F::Geometry}, {0x3578, F::Base}, {0x35a8, F::Geometry},
    {0x35ec, F::InstanceIndex}, {0x3618, F::Base}, {0x3664, F::Primitive},
};
constexpr Named n5[] = {{45, M::T}, {56, M::HitKind}, {24, M::Hit}, {27, M::Instance}};
constexpr Load l5[] = {{0x30d4, F::Contribution}, {0x3100, F::Base}, {0x3130, F::Geometry}, {0x3234, F::InstanceId}};
constexpr size_t a3[] = {0x38c8};
constexpr Named n6[] = {
    {21, M::Hit}, {31, M::Instance}, {37, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {33, M::Zero},
};
constexpr Load l6[] = {
    {0x5bf8, F::Contribution}, {0x5c24, F::Base}, {0x5c54, F::Geometry}, {0x5c9c, F::Base}, {0x5ccc, F::Geometry},
    {0x5d18, F::InstanceIndex}, {0x5d48, F::Base}, {0x5d90, F::Primitive},
};
constexpr Named n7[] = {{54, M::T}, {64, M::HitKind}, {23, M::Hit}, {38, M::Instance}};
constexpr Load l7[] = {
    {0x3fcc, F::Contribution}, {0x3ff8, F::Base}, {0x4028, F::Geometry}, {0x412c, F::InstanceId}, {0x41ac, F::Base},
    {0x41f8, F::Primitive}, {0x4264, F::InstanceId},
};
constexpr uint8_t g0[] = {5};
constexpr size_t a4[] = {0xc64};
constexpr Named n8[] = {
    {21, M::Hit}, {26, M::Instance}, {29, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {28, M::Zero},
};
constexpr Load l8[] = {
    {0x8f70, F::Contribution}, {0x8f9c, F::Base}, {0x8fcc, F::Geometry}, {0x9014, F::Base}, {0x9044, F::Geometry},
    {0x9090, F::InstanceIndex}, {0x90c4, F::Base}, {0x9108, F::Primitive},
};
constexpr Named n9[] = {{47, M::T}, {57, M::HitKind}, {11, M::Hit}, {17, M::Instance}};
constexpr Load l9[] = {
    {0x4bcc, F::Contribution}, {0x4bf8, F::Base}, {0x4c28, F::Geometry}, {0x4d2c, F::InstanceId}, {0x4dac, F::Base},
    {0x4df8, F::Primitive}, {0x4e64, F::InstanceId},
};
constexpr uint8_t g1[] = {7};
constexpr size_t a5[] = {0x44f4};
constexpr Named n10[] = {
    {21, M::Hit}, {31, M::Instance}, {18, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {33, M::Zero},
};
constexpr Named n11[] = {{50, M::T}, {60, M::HitKind}, {23, M::Hit}, {36, M::Instance}};
constexpr Load l10[] = {{0x57d4, F::Contribution}, {0x5800, F::Base}, {0x5830, F::Geometry}, {0x5974, F::InstanceId}};
constexpr uint8_t g2[] = {3};
constexpr size_t a6[] = {0x7010};
constexpr Named n12[] = {{29, M::Hit}, {18, M::CommittedTOrEntry}, {48, M::Zero}};
constexpr Named n13[] = {{45, M::T}, {49, M::HitKind}, {51, M::Zero}, {20, M::Hit}};
constexpr size_t a7[] = {0x50f8};
constexpr Named n14[] = {
    {21, M::Hit}, {26, M::Instance}, {30, M::CommittedTOrEntry}, {12, M::HitKind}, {13, M::BaryI}, {14, M::BaryJ},
    {28, M::Zero},
};
constexpr Named n15[] = {{47, M::T}, {57, M::HitKind}, {33, M::Hit}, {34, M::Instance}};
constexpr Load l11[] = {{0x8b4c, F::Contribution}, {0x8b78, F::Base}, {0x8ba8, F::Geometry}, {0x8cec, F::InstanceId}};
constexpr uint8_t g3[] = {4};
constexpr Site sites[] = {
    Site{.entry = 0xd80, .exit = 0x1860, .test = 0xfe8, .ray = {21, 31, 33, 36, 30, 32, 34}, .view = 0x98,
         .roots = a0, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n0,
         .loads = l0,
         .body = Body{.c = 0x13b4, .j = 0x16ec, .decision = 61, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x1b38, .exit = 0x2510, .test = 0x1da0, .ray = {21, 27, 29, 32, 26, 28, 30}, .view = 0x7c,
         .roots = a1, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n2,
         .loads = l2,
         .body = Body{.c = 0x216c, .j = 0x239c, .decision = 55, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n3, .loads = l3}},
    Site{.entry = 0x2a68, .exit = 0x3440, .test = 0x2cd0, .ray = {18, 33, 35, 42, 32, 34, 36}, .view = 0x7c,
         .roots = a2, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n4,
         .loads = l4,
         .body = Body{.c = 0x309c, .j = 0x32cc, .decision = 61, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l5}},
    Site{.entry = 0x3970, .exit = 0x4440, .test = 0x3bc8, .ray = {37, 41, 43, 47, 40, 42, 45}, .view = 0x98,
         .roots = a3, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n6,
         .loads = l6,
         .body = Body{.c = 0x3f94, .j = 0x42cc, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l7},
         .group = g0},
    Site{.entry = 0x4570, .exit = 0x5040, .test = 0x47c8, .ray = {29, 34, 37, 40, 33, 35, 39}, .view = 0x98,
         .roots = a4, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n8,
         .loads = l8,
         .body = Body{.c = 0x4b94, .j = 0x4ecc, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n9, .loads = l9},
         .group = g1},
    Site{.entry = 0x5178, .exit = 0x5b38, .test = 0x53d0, .ray = {18, 37, 39, 40, 41, 42, 43}, .view = 0x7c,
         .roots = a5, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n10,
         .body = Body{.c = 0x579c, .j = 0x59c4, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n11, .loads = l10},
         .group = g2},
    Site{.entry = 0x7050, .exit = 0x77d0, .test = 0x72b8, .ray = {18, 33, 35, 42, 32, 34, 37}, .view = 0x6f90,
         .roots = a6, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n12,
         .body = Body{.c = 0x766c, .j = 0x7680, .decision = 49, .commit = {Commit::Ne, 0xfeu}, .candidates = n13}},
    Site{.entry = 0x84f0, .exit = 0x8eb0, .test = 0x8748, .ray = {30, 35, 36, 37, 38, 39, 40}, .view = 0x7c,
         .roots = a7, .flags = FORCE_NON_OPAQUE, .mask = 0x58, .tmin = Tmin::constant(0.0f), .outputs = n14,
         .body = Body{.c = 0x8b14, .j = 0x8d3c, .decision = 59, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n15, .loads = l11},
         .group = g3},
};
}  // namespace p_b58eb3ca

// 1 walk (64-bit node tests).
namespace p_be1e7049 {
constexpr size_t a0[] = {0x6b4};
constexpr Named n0[] = {
    {21, M::Hit}, {23, M::Instance}, {17, M::CommittedTOrEntry}, {18, M::HitKind}, {19, M::BaryI}, {20, M::BaryJ},
    {37, M::Zero},
};
constexpr Load l0[] = {
    {0xf4c, F::Base}, {0xf7c, F::Geometry}, {0xfc4, F::InstanceIndex}, {0xff0, F::Base}, {0x103c, F::Primitive},
};
constexpr Site sites[] = {
    Site{.entry = 0x710, .exit = 0xeb0, .test = 0x988, .ray = {17, 28, 29, 30, 31, 32, 33}, .view = 0x610,
         .roots = a0, .flags = FORCE_OPAQUE | CULL_BACK_FACING_TRIANGLES, .mask = 0xc0, .tmin = Tmin::constant(0.0f),
         .outputs = n0, .loads = l0},
};
}  // namespace p_be1e7049

// 3 walks (64-bit node tests), each with a candidate body.
namespace p_be59cd59 {
constexpr size_t a0[] = {0xafc};
constexpr Named n0[] = {{16, M::Hit}, {18, M::Instance}, {15, M::CommittedTOrEntry}, {37, M::Zero}};
constexpr Load l0[] = {{0x14f0, F::Base}, {0x1520, F::Geometry}};
constexpr Named n1[] = {{35, M::T}, {17, M::Hit}, {19, M::Instance}};
constexpr Load l1[] = {{0x11e0, F::Contribution}, {0x1208, F::Base}, {0x123c, F::Geometry}};
constexpr size_t a1[] = {0x16e0};
constexpr Named n2[] = {{16, M::Hit}, {19, M::Instance}, {23, M::CommittedTOrEntry}, {21, M::Zero}};
constexpr Load l2[] = {{0x2a68, F::Base}, {0x2a9c, F::Geometry}};
constexpr Named n3[] = {{39, M::T}, {22, M::Hit}, {24, M::Instance}};
constexpr Load l3[] = {{0x1d60, F::Contribution}, {0x1d88, F::Base}, {0x1dbc, F::Geometry}};
constexpr uint8_t g0[] = {2};
constexpr size_t a2[] = {0x208c};
constexpr Named n4[] = {{16, M::Hit}, {19, M::Instance}, {15, M::CommittedTOrEntry}, {21, M::Zero}};
constexpr Named n5[] = {{37, M::T}, {23, M::Hit}, {24, M::Instance}};
constexpr Load l4[] = {{0x2740, F::Contribution}, {0x2768, F::Base}, {0x279c, F::Geometry}};
constexpr uint8_t g1[] = {1};
constexpr Site sites[] = {
    Site{.entry = 0xb98, .exit = 0x1468, .test = 0xe00, .ray = {15, 20, 22, 23, 24, 25, 32}, .view = 0x948,
         .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xd8, .tmin = Tmin::constant(0.0f), .outputs = n0,
         .loads = l0,
         .body = Body{.c = 0x11ac, .j = 0x130c, .decision = 45, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x1728, .exit = 0x1fe8, .test = 0x1980, .ray = {23, 25, 27, 28, 29, 30, 32}, .view = 0x163c,
         .roots = a1, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xd8, .tmin = Tmin::constant(0.0f), .outputs = n2,
         .loads = l2,
         .body = Body{.c = 0x1d2c, .j = 0x1e8c, .decision = 48, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n3, .loads = l3},
         .group = g0},
    Site{.entry = 0x2108, .exit = 0x29c8, .test = 0x2360, .ray = {15, 25, 26, 27, 28, 29, 30}, .view = 0x948,
         .roots = a2, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xd8, .tmin = Tmin::constant(0.0f), .outputs = n4,
         .body = Body{.c = 0x270c, .j = 0x286c, .decision = 46, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l4},
         .group = g1},
};
}  // namespace p_be59cd59

// 12 walks (32-bit node tests), each with a candidate body.
namespace p_c2d3fdef {
constexpr size_t a0[] = {0x1d4c};
constexpr Named n0[] = {
    {40, M::Hit}, {41, M::Instance}, {43, M::CommittedTOrEntry}, {27, M::HitKind}, {25, M::BaryI}, {24, M::BaryJ},
    {39, M::Zero},
};
constexpr Load l0[] = {{0x2d54, F::Contribution}, {0x2d78, F::Base}, {0x2dac, F::Geometry}};
constexpr Named n1[] = {{64, M::T}, {47, M::Hit}};
constexpr Load l1[] = {{0x28c8, F::Contribution}, {0x2904, F::Base}, {0x2934, F::Geometry}, {0x29f8, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {65, M::Instance}};
constexpr uint8_t g0[] = {1, 2};
constexpr size_t a1[] = {0x2e60};
constexpr Named n3[] = {
    {40, M::Hit}, {41, M::Instance}, {45, M::CommittedTOrEntry}, {27, M::HitKind}, {25, M::BaryI}, {24, M::BaryJ},
    {39, M::Zero},
};
constexpr Named n4[] = {{68, M::T}, {52, M::Hit}};
constexpr Load l2[] = {{0x398c, F::Contribution}, {0x39c4, F::Base}, {0x39f4, F::Geometry}, {0x3ab8, F::InstanceId}};
constexpr Named n5[] = {{24, M::Offset}, {25, M::Offset}, {68, M::Instance}};
constexpr uint8_t g1[] = {0, 2};
constexpr size_t a2[] = {0x3e24};
constexpr Load l3[] = {
    {0x4e74, F::Contribution}, {0x4ea0, F::Base}, {0x4ed0, F::Geometry}, {0x4f04, F::Base}, {0x4f4c, F::Primitive},
};
constexpr Named n6[] = {{64, M::T}, {51, M::Hit}};
constexpr Load l4[] = {{0x49b8, F::Contribution}, {0x49f4, F::Base}, {0x4a24, F::Geometry}, {0x4ae8, F::InstanceId}};
constexpr Named n7[] = {{24, M::Offset}, {25, M::Offset}, {66, M::Instance}};
constexpr uint8_t g2[] = {0, 1};
constexpr size_t a3[] = {0x6fa8};
constexpr Named n8[] = {
    {46, M::Hit}, {47, M::Instance}, {49, M::CommittedTOrEntry}, {27, M::HitKind}, {25, M::BaryI}, {24, M::BaryJ},
    {43, M::Zero},
};
constexpr Load l5[] = {{0x7f94, F::Contribution}, {0x7fb8, F::Base}, {0x7fec, F::Geometry}};
constexpr Named n9[] = {{71, M::T}, {54, M::Hit}};
constexpr Load l6[] = {{0x7b18, F::Contribution}, {0x7b4c, F::Base}, {0x7b7c, F::Geometry}, {0x7c40, F::InstanceId}};
constexpr Named n10[] = {{14, M::Offset}, {22, M::Offset}, {23, M::Offset}, {56, M::Instance}};
constexpr uint8_t g3[] = {4, 5};
constexpr size_t a4[] = {0x8098};
constexpr Named n11[] = {
    {46, M::Hit}, {47, M::Instance}, {27, M::CommittedTOrEntry}, {25, M::BaryI}, {24, M::BaryJ}, {43, M::Zero},
};
constexpr Named n12[] = {{70, M::T}, {55, M::Hit}};
constexpr Load l7[] = {{0x8b94, F::Contribution}, {0x8bcc, F::Base}, {0x8bfc, F::Geometry}, {0x8cc0, F::InstanceId}};
constexpr Named n13[] = {{24, M::Offset}, {25, M::Offset}, {62, M::Instance}};
constexpr uint8_t g4[] = {3, 5};
constexpr size_t a5[] = {0x9020};
constexpr Named n14[] = {
    {46, M::Hit}, {47, M::Instance}, {49, M::CommittedTOrEntry}, {25, M::BaryI}, {24, M::BaryJ}, {43, M::Zero},
};
constexpr Load l8[] = {
    {0xa020, F::Contribution}, {0xa050, F::Base}, {0xa080, F::Geometry}, {0xa0b4, F::Base}, {0xa0fc, F::Primitive},
};
constexpr Named n15[] = {{70, M::T}, {57, M::Hit}};
constexpr Load l9[] = {{0x9b7c, F::Contribution}, {0x9bb4, F::Base}, {0x9be4, F::Geometry}, {0x9ca8, F::InstanceId}};
constexpr Named n16[] = {{22, M::Offset}, {23, M::Offset}, {47, M::Instance}};
constexpr uint8_t g5[] = {3, 4};
constexpr size_t a6[] = {0xd5d4};
constexpr Named n17[] = {
    {30, M::Hit}, {31, M::Instance}, {33, M::CommittedTOrEntry}, {17, M::HitKind}, {15, M::BaryI}, {8, M::BaryJ},
    {29, M::Zero},
};
constexpr Load l10[] = {{0xe5ec, F::Contribution}, {0xe610, F::Base}, {0xe644, F::Geometry}};
constexpr Named n18[] = {{54, M::T}, {37, M::Hit}};
constexpr Load l11[] = {{0xe158, F::Contribution}, {0xe194, F::Base}, {0xe1c4, F::Geometry}, {0xe288, F::InstanceId}};
constexpr uint8_t g6[] = {7, 8};
constexpr size_t a7[] = {0xe6f0};
constexpr Named n19[] = {
    {30, M::Hit}, {31, M::Instance}, {37, M::CommittedTOrEntry}, {17, M::HitKind}, {15, M::BaryI}, {8, M::BaryJ},
    {29, M::Zero},
};
constexpr Named n20[] = {{58, M::T}, {42, M::Hit}};
constexpr Load l12[] = {{0xf224, F::Contribution}, {0xf25c, F::Base}, {0xf28c, F::Geometry}, {0xf350, F::InstanceId}};
constexpr uint8_t g7[] = {6, 8};
constexpr size_t a8[] = {0xf6bc};
constexpr Load l13[] = {
    {0x1071c, F::Contribution}, {0x10748, F::Base}, {0x10778, F::Geometry}, {0x107ac, F::Base},
    {0x107f4, F::Primitive},
};
constexpr Named n21[] = {{54, M::T}, {41, M::Hit}};
constexpr Load l14[] = {
    {0x10260, F::Contribution}, {0x1029c, F::Base}, {0x102cc, F::Geometry}, {0x10390, F::InstanceId},
};
constexpr Named n22[] = {{24, M::Offset}, {25, M::Offset}, {60, M::Instance}};
constexpr uint8_t g8[] = {6, 7};
constexpr size_t a9[] = {0x1285c};
constexpr Named n23[] = {
    {36, M::Hit}, {37, M::Instance}, {39, M::CommittedTOrEntry}, {17, M::HitKind}, {15, M::BaryI}, {8, M::BaryJ},
    {33, M::Zero},
};
constexpr Load l15[] = {{0x1382c, F::Contribution}, {0x13850, F::Base}, {0x13884, F::Geometry}};
constexpr Named n24[] = {{61, M::T}, {44, M::Hit}};
constexpr Load l16[] = {
    {0x133b0, F::Contribution}, {0x133e4, F::Base}, {0x13414, F::Geometry}, {0x134d8, F::InstanceId},
};
constexpr Named n25[] = {{8, M::Offset}, {26, M::Offset}, {27, M::Offset}, {46, M::Instance}};
constexpr uint8_t g9[] = {10, 11};
constexpr size_t a10[] = {0x13930};
constexpr Named n26[] = {
    {36, M::Hit}, {37, M::Instance}, {17, M::CommittedTOrEntry}, {15, M::BaryI}, {8, M::BaryJ}, {33, M::Zero},
};
constexpr Named n27[] = {{64, M::T}, {48, M::Hit}};
constexpr Load l17[] = {
    {0x1443c, F::Contribution}, {0x14474, F::Base}, {0x144a4, F::Geometry}, {0x14568, F::InstanceId},
};
constexpr Named n28[] = {{22, M::Offset}, {23, M::Offset}, {50, M::Instance}};
constexpr uint8_t g10[] = {9, 11};
constexpr size_t a11[] = {0x148c8};
constexpr Named n29[] = {
    {36, M::Hit}, {37, M::Instance}, {39, M::CommittedTOrEntry}, {15, M::BaryI}, {8, M::BaryJ}, {33, M::Zero},
};
constexpr Load l18[] = {
    {0x158d8, F::Contribution}, {0x15908, F::Base}, {0x15938, F::Geometry}, {0x1596c, F::Base},
    {0x159b4, F::Primitive},
};
constexpr Named n30[] = {{60, M::T}, {47, M::Hit}};
constexpr Load l19[] = {
    {0x15434, F::Contribution}, {0x1546c, F::Base}, {0x1549c, F::Geometry}, {0x15560, F::InstanceId},
};
constexpr Named n31[] = {{22, M::Offset}, {23, M::Offset}, {46, M::Instance}};
constexpr uint8_t g11[] = {9, 10};
constexpr Site sites[] = {
    Site{.entry = 0x1e18, .exit = 0x2cf8, .test = 0x1e70, .bottom = 0x25b4, .ray = {43, 33, 35, 36, 28, 29, 30},
         .view = 0x1980, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(44, 0x2818), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2898, .j = 0x2adc, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2},
         .group = g0},
    Site{.entry = 0x2ee8, .exit = 0x3db0, .test = 0x2f40, .bottom = 0x3684, .ray = {45, 46, 43, 26, 28, 29, 30},
         .view = 0x1980, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(44, 0x38e8), .outputs = n3,
         .body = Body{.c = 0x3968, .j = 0x3b9c, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l2, .scalars = n5},
         .group = g1},
    Site{.entry = 0x3ea0, .exit = 0x4de0, .test = 0x3ef8, .bottom = 0x4654, .ray = {43, 33, 35, 36, 28, 29, 30},
         .view = 0x1978, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 44, .mask = 0xa0, .tmin = Tmin::reg_at(38, 0x491c), .outputs = n0, .loads = l3,
         .body = Body{.c = 0x4988, .j = 0x4bcc, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l4, .scalars = n7},
         .group = g2},
    Site{.entry = 0x7068, .exit = 0x7f38, .test = 0x70c0, .bottom = 0x77f8, .ray = {49, 40, 41, 42, 34, 37, 38},
         .view = 0x1980, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(50, 0x7a60), .outputs = n8, .loads = l5,
         .body = Body{.c = 0x7ae4, .j = 0x7d24, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n9, .loads = l6, .scalars = n10},
         .group = g3},
    Site{.entry = 0x8118, .exit = 0x8fa8, .test = 0x8178, .bottom = 0x88a8, .ray = {27, 52, 51, 49, 34, 37, 38},
         .view = 0x1980, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(50, 0x8b10), .outputs = n11,
         .body = Body{.c = 0x8b70, .j = 0x8da4, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n12, .loads = l7, .scalars = n13},
         .group = g4},
    Site{.entry = 0x9090, .exit = 0x9f90, .test = 0x90e8, .bottom = 0x9838, .ray = {49, 40, 41, 42, 34, 37, 38},
         .view = 0x1978, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 27, .mask = 0xa0, .tmin = Tmin::reg_at(45, 0x9b04), .outputs = n14, .loads = l8,
         .body = Body{.c = 0x9b48, .j = 0x9d8c, .decision = 74, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n15, .loads = l9, .scalars = n16},
         .group = g5},
    Site{.entry = 0xd698, .exit = 0xe590, .test = 0xd6f0, .bottom = 0xde44, .ray = {33, 23, 25, 26, 18, 19, 20},
         .view = 0xd204, .roots = a6, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(34, 0xe0a8), .outputs = n17, .loads = l10,
         .body = Body{.c = 0xe128, .j = 0xe36c, .decision = 57, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n18, .loads = l11, .scalars = n13},
         .group = g6},
    Site{.entry = 0xe780, .exit = 0xf648, .test = 0xe7d8, .bottom = 0xef1c, .ray = {37, 35, 33, 16, 18, 19, 20},
         .view = 0xd204, .roots = a7, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(34, 0xf180), .outputs = n19,
         .body = Body{.c = 0xf200, .j = 0xf434, .decision = 61, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n20, .loads = l12, .scalars = n13},
         .group = g7},
    Site{.entry = 0xf738, .exit = 0x10688, .test = 0xf790, .bottom = 0xfefc, .ray = {33, 23, 25, 26, 18, 19, 20},
         .view = 0xd1fc, .roots = a8, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 34, .mask = 0xa0, .tmin = Tmin::reg_at(28, 0x101c4), .outputs = n17, .loads = l13,
         .body = Body{.c = 0x10230, .j = 0x10474, .decision = 59, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n21, .loads = l14, .scalars = n22},
         .group = g8},
    Site{.entry = 0x12918, .exit = 0x137d0, .test = 0x12970, .bottom = 0x13088, .ray = {39, 30, 31, 32, 24, 27, 28},
         .view = 0xd204, .roots = a9, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(40, 0x132f8), .outputs = n23, .loads = l15,
         .body = Body{.c = 0x1337c, .j = 0x135bc, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n24, .loads = l16, .scalars = n25},
         .group = g9},
    Site{.entry = 0x139c0, .exit = 0x14850, .test = 0x13a18, .bottom = 0x14150, .ray = {17, 42, 41, 39, 24, 27, 28},
         .view = 0xd204, .roots = a10, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(40, 0x143b8), .outputs = n26,
         .body = Body{.c = 0x14418, .j = 0x1464c, .decision = 66, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n27, .loads = l17, .scalars = n28},
         .group = g10},
    Site{.entry = 0x14938, .exit = 0x15848, .test = 0x14990, .bottom = 0x150f0, .ray = {39, 30, 31, 32, 24, 27, 28},
         .view = 0xd1fc, .roots = a11, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 17, .mask = 0xa0, .tmin = Tmin::reg_at(35, 0x153bc), .outputs = n29, .loads = l18,
         .body = Body{.c = 0x15400, .j = 0x15644, .decision = 64, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n30, .loads = l19, .scalars = n31},
         .group = g11},
};
}  // namespace p_c2d3fdef

// 1 walk (64-bit node tests).
namespace p_c44697c4 {
constexpr size_t a0[] = {0x6b4};
constexpr Named n0[] = {
    {21, M::Hit}, {23, M::Instance}, {17, M::CommittedTOrEntry}, {18, M::HitKind}, {19, M::BaryI}, {20, M::BaryJ},
    {37, M::Zero},
};
constexpr Load l0[] = {
    {0xf4c, F::Base}, {0xf7c, F::Geometry}, {0xfc4, F::InstanceIndex}, {0xff0, F::Base}, {0x103c, F::Primitive},
};
constexpr Site sites[] = {
    Site{.entry = 0x710, .exit = 0xeb0, .test = 0x988, .ray = {17, 28, 29, 30, 31, 32, 33}, .view = 0x610,
         .roots = a0, .flags = FORCE_OPAQUE | CULL_BACK_FACING_TRIANGLES, .mask = 0xc0, .tmin = Tmin::constant(0.0f),
         .outputs = n0, .loads = l0},
};
}  // namespace p_c44697c4

// 5 walks (64-bit node tests), each with a candidate body.
namespace p_ca91c139 {
constexpr size_t a0[] = {0x798};
constexpr Named n0[] = {
    {27, M::Hit}, {28, M::Instance}, {25, M::CommittedTOrEntry}, {26, M::HitKind}, {14, M::BaryI}, {24, M::BaryJ},
    {42, M::Zero},
};
constexpr Load l0[] = {
    {0x1264, F::Contribution}, {0x1290, F::Base}, {0x12c0, F::Geometry}, {0x130c, F::Base}, {0x133c, F::Geometry},
    {0x1388, F::InstanceIndex}, {0x13bc, F::Base}, {0x13fc, F::Primitive},
};
constexpr Named n1[] = {{41, M::T}, {17, M::Hit}, {19, M::Instance}};
constexpr Load l1[] = {{0xed4, F::Contribution}, {0xf00, F::Base}, {0xf30, F::Geometry}, {0xfcc, F::InstanceId}};
constexpr size_t a1[] = {0x167c};
constexpr Named n2[] = {
    {32, M::Hit}, {33, M::Instance}, {34, M::CommittedTOrEntry}, {27, M::HitKind}, {30, M::BaryI}, {31, M::BaryJ},
    {22, M::Zero},
};
constexpr Load l2[] = {
    {0x2cd0, F::Contribution}, {0x2cfc, F::Base}, {0x2d30, F::Geometry}, {0x2d78, F::Base}, {0x2dac, F::Geometry},
    {0x2df8, F::InstanceIndex}, {0x2e2c, F::Base}, {0x2e6c, F::Primitive},
};
constexpr Named n3[] = {{49, M::T}, {13, M::Hit}, {14, M::Instance}};
constexpr Load l3[] = {
    {0x1d5c, F::Contribution}, {0x1d88, F::Base}, {0x1db8, F::Geometry}, {0x1e54, F::InstanceId}, {0x1ed4, F::Base},
    {0x1f20, F::Primitive}, {0x1f9c, F::InstanceId},
};
constexpr uint8_t g0[] = {2};
constexpr size_t a2[] = {0x2240};
constexpr Named n4[] = {
    {32, M::Hit}, {33, M::Instance}, {23, M::CommittedTOrEntry}, {27, M::HitKind}, {30, M::BaryI}, {31, M::BaryJ},
    {22, M::Zero},
};
constexpr Named n5[] = {{46, M::T}, {24, M::Hit}, {25, M::Instance}};
constexpr Load l4[] = {{0x290c, F::Contribution}, {0x2938, F::Base}, {0x2968, F::Geometry}, {0x2a44, F::InstanceId}};
constexpr uint8_t g1[] = {1};
constexpr size_t a3[] = {0x2f1c};
constexpr Named n6[] = {{29, M::Hit}, {25, M::CommittedTOrEntry}, {47, M::Zero}};
constexpr Named n7[] = {{44, M::T}, {48, M::HitKind}, {50, M::Zero}, {27, M::Hit}};
constexpr size_t a4[] = {0x3864};
constexpr Named n8[] = {{31, M::Hit}, {27, M::CommittedTOrEntry}, {49, M::Zero}};
constexpr Named n9[] = {{46, M::T}, {50, M::HitKind}, {52, M::Zero}, {29, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x868, .exit = 0x11c8, .test = 0xad0, .ray = {25, 30, 32, 38, 23, 29, 33}, .view = 0xfc,
         .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f), .outputs = n0,
         .loads = l0,
         .body = Body{.c = 0xea0, .j = 0x1054, .decision = 56, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x16f8, .exit = 0x2170, .test = 0x1950, .ray = {34, 26, 39, 40, 41, 42, 43}, .view = 0x15d8,
         .roots = a1, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f), .outputs = n2,
         .loads = l2,
         .body = Body{.c = 0x1d28, .j = 0x1ffc, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n3, .loads = l3},
         .group = g0},
    Site{.entry = 0x22a8, .exit = 0x2c00, .test = 0x2500, .ray = {23, 26, 34, 40, 41, 42, 43}, .view = 0xfc,
         .roots = a2, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f), .outputs = n4,
         .body = Body{.c = 0x28d8, .j = 0x2a8c, .decision = 57, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l4},
         .group = g1},
    Site{.entry = 0x2fb0, .exit = 0x3730, .test = 0x321c, .ray = {25, 32, 34, 41, 31, 33, 36}, .view = 0xec,
         .roots = a3, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n6,
         .body = Body{.c = 0x35cc, .j = 0x35e0, .decision = 48, .commit = {Commit::Ne, 0xfeu}, .candidates = n7}},
    Site{.entry = 0x38f8, .exit = 0x4078, .test = 0x3b64, .ray = {27, 34, 36, 43, 33, 35, 38}, .view = 0xec,
         .roots = a4, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n8,
         .body = Body{.c = 0x3f14, .j = 0x3f28, .decision = 50, .commit = {Commit::Ne, 0xfeu}, .candidates = n9}},
};
}  // namespace p_ca91c139

// 1 walk (64-bit node tests), each with a candidate body; first lanes' reads made each lane's own.
namespace p_caf96a32 {
constexpr size_t a0[] = {0x233c};
constexpr Named n0[] = {
    {43, M::Hit}, {44, M::Instance}, {42, M::CommittedTOrEntry}, {39, M::BaryI}, {40, M::BaryJ}, {57, M::Zero},
};
constexpr Load l0[] = {
    {0x32a0, F::Contribution}, {0x32cc, F::Base}, {0x32fc, F::Geometry}, {0x3348, F::Base}, {0x3378, F::Geometry},
    {0x33c4, F::InstanceIndex}, {0x33f4, F::Base}, {0x3434, F::Primitive},
};
constexpr Named n1[] = {{59, M::T}, {67, M::BaryI}, {68, M::BaryJ}, {34, M::Hit}, {35, M::Instance}};
constexpr Load l1[] = {
    {0x2a1c, F::Contribution}, {0x2a48, F::Base}, {0x2a78, F::Geometry}, {0x2b08, F::Base}, {0x2b50, F::Primitive},
};
constexpr Site sites[] = {
    Site{.entry = 0x23c8, .exit = 0x3210, .test = 0x2630, .ray = {42, 46, 48, 51, 45, 47, 49}, .view = 0x227c,
         .roots = a0, .mask = mask_s(41), .tmin = Tmin::constant(0.0f), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x29e8, .j = 0x30a4, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
};
constexpr size_t own_lanes[] = {0x2bc8, 0x2de8, 0x2e3c};
}  // namespace p_caf96a32

// 6 walks (32-bit node tests), each with a candidate body.
namespace p_d50c03da {
constexpr size_t a0[] = {0x1d20};
constexpr Named n0[] = {
    {51, M::Hit}, {52, M::Instance}, {54, M::CommittedTOrEntry}, {56, M::HitKind}, {48, M::BaryI}, {46, M::BaryJ},
    {50, M::Zero},
};
constexpr Load l0[] = {{0x2cb4, F::Contribution}, {0x2cd8, F::Base}, {0x2d0c, F::Geometry}};
constexpr Named n1[] = {{75, M::T}, {59, M::Hit}};
constexpr Load l1[] = {{0x2838, F::Contribution}, {0x286c, F::Base}, {0x289c, F::Geometry}, {0x2960, F::InstanceId}};
constexpr Named n2[] = {{8, M::Offset}, {18, M::Offset}, {19, M::Offset}, {55, M::Instance}};
constexpr uint8_t g0[] = {1, 2};
constexpr size_t a1[] = {0x2dc0};
constexpr Named n3[] = {
    {51, M::Hit}, {52, M::Instance}, {58, M::CommittedTOrEntry}, {48, M::BaryI}, {46, M::BaryJ}, {50, M::Zero},
};
constexpr Named n4[] = {{78, M::T}, {63, M::Hit}};
constexpr Load l2[] = {{0x38c4, F::Contribution}, {0x38fc, F::Base}, {0x392c, F::Geometry}, {0x39f0, F::InstanceId}};
constexpr Named n5[] = {{22, M::Offset}, {23, M::Offset}, {62, M::Instance}};
constexpr uint8_t g1[] = {0, 2};
constexpr size_t a2[] = {0x3d4c};
constexpr Named n6[] = {
    {51, M::Hit}, {52, M::Instance}, {54, M::CommittedTOrEntry}, {48, M::BaryI}, {46, M::BaryJ}, {50, M::Zero},
};
constexpr Load l3[] = {
    {0x4d54, F::Contribution}, {0x4d80, F::Base}, {0x4db0, F::Geometry}, {0x4de0, F::Base}, {0x4e2c, F::Primitive},
};
constexpr Named n7[] = {{75, M::T}, {62, M::Hit}};
constexpr Load l4[] = {{0x48b4, F::Contribution}, {0x48ec, F::Base}, {0x491c, F::Geometry}, {0x49e0, F::InstanceId}};
constexpr Named n8[] = {{24, M::Offset}, {25, M::Offset}, {57, M::Instance}};
constexpr uint8_t g2[] = {0, 1};
constexpr size_t a3[] = {0xb4a0};
constexpr Named n9[] = {
    {41, M::Hit}, {42, M::Instance}, {44, M::CommittedTOrEntry}, {46, M::HitKind}, {36, M::BaryI}, {37, M::BaryJ},
    {40, M::Zero},
};
constexpr Load l5[] = {{0xc444, F::Contribution}, {0xc468, F::Base}, {0xc49c, F::Geometry}};
constexpr Named n10[] = {{66, M::T}, {49, M::Hit}};
constexpr Load l6[] = {{0xbfc0, F::Contribution}, {0xbff4, F::Base}, {0xc024, F::Geometry}, {0xc0e8, F::InstanceId}};
constexpr Named n11[] = {{8, M::Offset}, {18, M::Offset}, {19, M::Offset}, {49, M::Instance}};
constexpr uint8_t g3[] = {4, 5};
constexpr size_t a4[] = {0xc550};
constexpr Named n12[] = {
    {41, M::Hit}, {42, M::Instance}, {46, M::CommittedTOrEntry}, {36, M::BaryI}, {37, M::BaryJ}, {40, M::Zero},
};
constexpr Named n13[] = {{69, M::T}, {53, M::Hit}};
constexpr Load l7[] = {{0xd054, F::Contribution}, {0xd08c, F::Base}, {0xd0bc, F::Geometry}, {0xd180, F::InstanceId}};
constexpr Named n14[] = {{22, M::Offset}, {23, M::Offset}, {53, M::Instance}};
constexpr uint8_t g4[] = {3, 5};
constexpr size_t a5[] = {0xd4dc};
constexpr Named n15[] = {
    {41, M::Hit}, {42, M::Instance}, {44, M::CommittedTOrEntry}, {36, M::BaryI}, {37, M::BaryJ}, {40, M::Zero},
};
constexpr Load l8[] = {
    {0xe4f4, F::Contribution}, {0xe520, F::Base}, {0xe550, F::Geometry}, {0xe584, F::Base}, {0xe5cc, F::Primitive},
};
constexpr Named n16[] = {{65, M::T}, {52, M::Hit}};
constexpr Load l9[] = {{0xe054, F::Contribution}, {0xe08c, F::Base}, {0xe0bc, F::Geometry}, {0xe180, F::InstanceId}};
constexpr Named n17[] = {{24, M::Offset}, {25, M::Offset}, {51, M::Instance}};
constexpr uint8_t g5[] = {3, 4};
constexpr Site sites[] = {
    Site{.entry = 0x1da8, .exit = 0x2c58, .test = 0x1e00, .bottom = 0x2510, .ray = {54, 43, 44, 45, 38, 39, 40},
         .view = 0x1c70, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(55, 0x2780), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2804, .j = 0x2a3c, .decision = 78, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2},
         .group = g0},
    Site{.entry = 0x2e48, .exit = 0x3cd0, .test = 0x2ea0, .bottom = 0x35dc, .ray = {58, 56, 54, 37, 38, 39, 40},
         .view = 0x1c70, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(55, 0x3858), .outputs = n3,
         .body = Body{.c = 0x38a0, .j = 0x3acc, .decision = 80, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l2, .scalars = n5},
         .group = g1},
    Site{.entry = 0x3dc8, .exit = 0x4cc0, .test = 0x3e20, .bottom = 0x4574, .ray = {54, 43, 44, 45, 38, 39, 40},
         .view = 0x3cfc, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 55, .mask = 0xa0, .tmin = Tmin::reg_at(47, 0x483c), .outputs = n6, .loads = l3,
         .body = Body{.c = 0x4880, .j = 0x4abc, .decision = 79, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n7, .loads = l4, .scalars = n8},
         .group = g2},
    Site{.entry = 0xb528, .exit = 0xc3e8, .test = 0xb580, .bottom = 0xbc98, .ray = {44, 33, 34, 35, 28, 29, 30},
         .view = 0xb3f0, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(45, 0xbf08), .outputs = n9, .loads = l5,
         .body = Body{.c = 0xbf8c, .j = 0xc1c4, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n10, .loads = l6, .scalars = n11},
         .group = g3},
    Site{.entry = 0xc5d8, .exit = 0xd460, .test = 0xc630, .bottom = 0xcd6c, .ray = {46, 47, 44, 7, 28, 29, 30},
         .view = 0xb3f0, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(45, 0xcfd0), .outputs = n12,
         .body = Body{.c = 0xd030, .j = 0xd25c, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n13, .loads = l7, .scalars = n14},
         .group = g4},
    Site{.entry = 0xd558, .exit = 0xe460, .test = 0xd5b0, .bottom = 0xdd14, .ray = {44, 33, 34, 35, 28, 29, 30},
         .view = 0xd48c, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 45, .mask = 0xa0, .tmin = Tmin::reg_at(38, 0xdfdc), .outputs = n15, .loads = l8,
         .body = Body{.c = 0xe020, .j = 0xe25c, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n16, .loads = l9, .scalars = n17},
         .group = g5},
};
}  // namespace p_d50c03da

// 5 walks (64-bit node tests), each with a candidate body.
namespace p_d5f6125b {
constexpr size_t a0[] = {0x798};
constexpr Named n0[] = {
    {27, M::Hit}, {28, M::Instance}, {25, M::CommittedTOrEntry}, {26, M::HitKind}, {14, M::BaryI}, {24, M::BaryJ},
    {42, M::Zero},
};
constexpr Load l0[] = {
    {0x1264, F::Contribution}, {0x1290, F::Base}, {0x12c0, F::Geometry}, {0x130c, F::Base}, {0x133c, F::Geometry},
    {0x1388, F::InstanceIndex}, {0x13bc, F::Base}, {0x13fc, F::Primitive},
};
constexpr Named n1[] = {{41, M::T}, {17, M::Hit}, {19, M::Instance}};
constexpr Load l1[] = {{0xed4, F::Contribution}, {0xf00, F::Base}, {0xf30, F::Geometry}, {0xfcc, F::InstanceId}};
constexpr size_t a1[] = {0x167c};
constexpr Named n2[] = {
    {32, M::Hit}, {33, M::Instance}, {34, M::CommittedTOrEntry}, {27, M::HitKind}, {30, M::BaryI}, {31, M::BaryJ},
    {22, M::Zero},
};
constexpr Load l2[] = {
    {0x2cd0, F::Contribution}, {0x2cfc, F::Base}, {0x2d30, F::Geometry}, {0x2d78, F::Base}, {0x2dac, F::Geometry},
    {0x2df8, F::InstanceIndex}, {0x2e2c, F::Base}, {0x2e6c, F::Primitive},
};
constexpr Named n3[] = {{49, M::T}, {13, M::Hit}, {14, M::Instance}};
constexpr Load l3[] = {
    {0x1d5c, F::Contribution}, {0x1d88, F::Base}, {0x1db8, F::Geometry}, {0x1e54, F::InstanceId}, {0x1ed4, F::Base},
    {0x1f20, F::Primitive}, {0x1f9c, F::InstanceId},
};
constexpr uint8_t g0[] = {2};
constexpr size_t a2[] = {0x2240};
constexpr Named n4[] = {
    {32, M::Hit}, {33, M::Instance}, {23, M::CommittedTOrEntry}, {27, M::HitKind}, {30, M::BaryI}, {31, M::BaryJ},
    {22, M::Zero},
};
constexpr Named n5[] = {{46, M::T}, {24, M::Hit}, {25, M::Instance}};
constexpr Load l4[] = {{0x290c, F::Contribution}, {0x2938, F::Base}, {0x2968, F::Geometry}, {0x2a44, F::InstanceId}};
constexpr uint8_t g1[] = {1};
constexpr size_t a3[] = {0x2f1c};
constexpr Named n6[] = {{29, M::Hit}, {25, M::CommittedTOrEntry}, {47, M::Zero}};
constexpr Named n7[] = {{44, M::T}, {48, M::HitKind}, {50, M::Zero}, {27, M::Hit}};
constexpr size_t a4[] = {0x3864};
constexpr Named n8[] = {{31, M::Hit}, {27, M::CommittedTOrEntry}, {49, M::Zero}};
constexpr Named n9[] = {{46, M::T}, {50, M::HitKind}, {52, M::Zero}, {29, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x868, .exit = 0x11c8, .test = 0xad0, .ray = {25, 30, 32, 38, 23, 29, 33}, .view = 0xfc,
         .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f), .outputs = n0,
         .loads = l0,
         .body = Body{.c = 0xea0, .j = 0x1054, .decision = 56, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x16f8, .exit = 0x2170, .test = 0x1950, .ray = {34, 26, 39, 40, 41, 42, 43}, .view = 0x15d8,
         .roots = a1, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f), .outputs = n2,
         .loads = l2,
         .body = Body{.c = 0x1d28, .j = 0x1ffc, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n3, .loads = l3},
         .group = g0},
    Site{.entry = 0x22a8, .exit = 0x2c00, .test = 0x2500, .ray = {23, 26, 34, 40, 41, 42, 43}, .view = 0xfc,
         .roots = a2, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f), .outputs = n4,
         .body = Body{.c = 0x28d8, .j = 0x2a8c, .decision = 57, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l4},
         .group = g1},
    Site{.entry = 0x2fb0, .exit = 0x3730, .test = 0x321c, .ray = {25, 32, 34, 41, 31, 33, 36}, .view = 0xec,
         .roots = a3, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n6,
         .body = Body{.c = 0x35cc, .j = 0x35e0, .decision = 48, .commit = {Commit::Ne, 0xfeu}, .candidates = n7}},
    Site{.entry = 0x38f8, .exit = 0x4078, .test = 0x3b64, .ray = {27, 34, 36, 43, 33, 35, 38}, .view = 0xec,
         .roots = a4, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n8,
         .body = Body{.c = 0x3f14, .j = 0x3f28, .decision = 50, .commit = {Commit::Ne, 0xfeu}, .candidates = n9}},
};
}  // namespace p_d5f6125b

// 4 walks (32-bit node tests), each with a candidate body; a structure picked from the view heap.
namespace p_dbdbf362 {
constexpr size_t a0[] = {0x1e0c};
constexpr Named n0[] = {
    {21, M::CommittedTOrEntry}, {28, M::BaryJ}, {29, M::BaryI}, {30, M::Hit}, {31, M::Instance}, {34, M::Zero},
    {14, M::HitKind},
};
constexpr Load l0[] = {
    {0x750c, F::Contribution}, {0x7538, F::Base}, {0x7568, F::Geometry}, {0x76dc, F::Base}, {0x7728, F::Primitive},
};
constexpr Named n1[] = {{54, M::T}, {55, M::BaryI}, {56, M::BaryJ}, {39, M::Hit}};
constexpr Load l1[] = {
    {0x2968, F::Contribution}, {0x29ac, F::Base}, {0x29dc, F::Geometry}, {0x2a2c, F::InstanceId}, {0x2b0c, F::Base},
    {0x2b3c, F::Geometry}, {0x2bb0, F::Base}, {0x2bf8, F::Primitive}, {0x3904, F::Base}, {0x3934, F::Geometry},
    {0x39a8, F::Base}, {0x39f0, F::Primitive},
};
constexpr Named n2[] = {{20, M::Offset}, {21, M::Offset}, {79, M::Instance}};
constexpr size_t a1[] = {0x4958};
constexpr Named n3[] = {
    {21, M::CommittedTOrEntry}, {28, M::BaryJ}, {29, M::BaryI}, {30, M::Hit}, {32, M::Instance}, {35, M::Zero},
    {14, M::HitKind},
};
constexpr Load l2[] = {
    {0x78f4, F::Contribution}, {0x7920, F::Base}, {0x7950, F::Geometry}, {0x7ac4, F::Base}, {0x7b10, F::Primitive},
};
constexpr Load l3[] = {
    {0x54b8, F::Contribution}, {0x54fc, F::Base}, {0x552c, F::Geometry}, {0x557c, F::InstanceId}, {0x565c, F::Base},
    {0x568c, F::Geometry}, {0x5700, F::Base}, {0x5748, F::Primitive}, {0x6454, F::Base}, {0x6484, F::Geometry},
    {0x64f8, F::Base}, {0x6540, F::Primitive},
};
constexpr size_t a2[] = {0xa240};
constexpr Named n4[] = {{23, M::CommittedTOrEntry}, {30, M::Hit}, {32, M::Instance}, {34, M::Zero}, {14, M::HitKind}};
constexpr Load l4[] = {{0xf8d4, F::Contribution}, {0xf8f8, F::Base}, {0xf92c, F::Geometry}};
constexpr Named n5[] = {{54, M::T}, {57, M::BaryI}, {56, M::BaryJ}, {39, M::Hit}};
constexpr Load l5[] = {
    {0xad80, F::Contribution}, {0xadbc, F::Base}, {0xadec, F::Geometry}, {0xae2c, F::InstanceId}, {0xaf1c, F::Base},
    {0xaf4c, F::Geometry}, {0xafc0, F::Base}, {0xb008, F::Primitive}, {0xbd1c, F::Base}, {0xbd4c, F::Geometry},
    {0xbdc0, F::Base}, {0xbe08, F::Primitive},
};
constexpr Named n6[] = {{14, M::Offset}, {24, M::Offset}, {25, M::Offset}, {50, M::Instance}};
constexpr size_t a3[] = {0xcd64};
constexpr Named n7[] = {{23, M::CommittedTOrEntry}, {30, M::Hit}, {31, M::Instance}, {35, M::Zero}, {14, M::HitKind}};
constexpr Load l6[] = {{0xfbfc, F::Contribution}, {0xfc20, F::Base}, {0xfc54, F::Geometry}};
constexpr Load l7[] = {
    {0xd8a8, F::Contribution}, {0xd8e4, F::Base}, {0xd914, F::Geometry}, {0xd954, F::InstanceId}, {0xda44, F::Base},
    {0xda74, F::Geometry}, {0xdae8, F::Base}, {0xdb30, F::Primitive}, {0xe844, F::Base}, {0xe874, F::Geometry},
    {0xe8e8, F::Base}, {0xe930, F::Primitive},
};
constexpr Named n8[] = {{1, M::Offset}, {22, M::Offset}, {23, M::Offset}, {50, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x1e88, .exit = 0x7480, .test = 0x1ee0, .bottom = 0x2650, .ray = {21, 15, 18, 20, 22, 23, 24},
         .view = heap(0x1dc0), .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xd5, .tmin = Tmin::reg_at(26, 0x28b8), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2938, .j = 0x46e8, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x49d8, .exit = 0x7868, .test = 0x4a30, .bottom = 0x51a0, .ray = {21, 15, 18, 20, 22, 23, 24},
         .view = 0x12e8, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xd5, .tmin = Tmin::reg_at(26, 0x5408), .outputs = n3, .loads = l2,
         .body = Body{.c = 0x5488, .j = 0x7238, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l3, .scalars = n2}},
    Site{.entry = 0xa2b0, .exit = 0xf850, .test = 0xa308, .bottom = 0xaa64, .ray = {23, 20, 21, 22, 24, 25, 26},
         .view = heap(0xa1f4), .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xd5, .tmin = Tmin::reg_at(28, 0xacc8), .outputs = n4, .loads = l4,
         .body = Body{.c = 0xad50, .j = 0xcb00, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l5, .scalars = n6}},
    Site{.entry = 0xcdd8, .exit = 0xfb78, .test = 0xce30, .bottom = 0xd58c, .ray = {23, 20, 21, 22, 24, 25, 26},
         .view = 0x12e8, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xd5, .tmin = Tmin::reg_at(28, 0xd7f0), .outputs = n7, .loads = l6,
         .body = Body{.c = 0xd878, .j = 0xf628, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l7, .scalars = n8}},
};
constexpr uint8_t unread[] = {55};
}  // namespace p_dbdbf362

// 5 walks (32-bit node tests), 4 with a candidate body.
namespace p_e8c96235 {
constexpr size_t a0[] = {0x810};
constexpr Named n0[] = {{31, M::Hit}, {32, M::Zero}, {33, M::CommittedTOrEntry}};
constexpr size_t a1[] = {0x15c4};
constexpr Named n1[] = {{26, M::Hit}, {27, M::Instance}, {32, M::CommittedTOrEntry}, {31, M::Zero}};
constexpr Load l0[] = {{0x2538, F::Contribution}, {0x2558, F::Base}, {0x2584, F::Geometry}};
constexpr Named n2[] = {{50, M::T}, {34, M::Hit}};
constexpr Load l1[] = {{0x210c, F::Contribution}, {0x2144, F::Base}, {0x2174, F::Geometry}, {0x220c, F::InstanceId}};
constexpr Named n3[] = {{40, M::Offset}, {41, M::Offset}, {85, M::Instance}};
constexpr size_t a2[] = {0x26f4};
constexpr Named n4[] = {{29, M::Hit}, {21, M::CommittedTOrEntry}, {31, M::Zero}};
constexpr Named n5[] = {{49, M::T}, {33, M::Hit}};
constexpr Load l2[] = {{0x319c, F::Contribution}, {0x31d4, F::Base}, {0x3204, F::Geometry}, {0x329c, F::InstanceId}};
constexpr Named n6[] = {{40, M::Offset}, {41, M::Offset}, {86, M::Instance}};
constexpr size_t a3[] = {0x39cc};
constexpr Named n7[] = {{25, M::Hit}, {29, M::Instance}, {31, M::CommittedTOrEntry}, {30, M::Zero}};
constexpr Load l3[] = {{0x4930, F::Contribution}, {0x494c, F::Base}, {0x497c, F::Geometry}};
constexpr Load l4[] = {{0x4504, F::Contribution}, {0x453c, F::Base}, {0x456c, F::Geometry}, {0x4600, F::InstanceId}};
constexpr Named n8[] = {{16, M::Offset}, {17, M::Offset}, {83, M::Instance}};
constexpr size_t a4[] = {0x4ae8};
constexpr Named n9[] = {{28, M::Hit}, {22, M::CommittedTOrEntry}, {30, M::Zero}};
constexpr Named n10[] = {{48, M::T}, {32, M::Hit}};
constexpr Load l5[] = {{0x558c, F::Contribution}, {0x55c4, F::Base}, {0x55f4, F::Geometry}, {0x5688, F::InstanceId}};
constexpr Named n11[] = {{16, M::Offset}, {17, M::Offset}, {82, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x908, .exit = 0x1500, .test = 0x978, .bottom = 0x1060,
         .ray = {33, 17, 26, 29, ray_s(46), ray_s(45), ray_s(74)}, .view = 0x7d0, .roots = a0,
         .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_NON_OPAQUE, .mask = 0x10, .tmin = Tmin::constant(0.0f),
         .outputs = n0},
    Site{.entry = 0x16d0, .exit = 0x24e0, .test = 0x1728, .bottom = 0x1e10, .ray = {32, 18, 19, 20, 14, 15, 16},
         .view = 0x1554, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xa0, .tmin = Tmin::reg_at(24, 0x2080), .outputs = n1, .loads = l0,
         .body = Body{.c = 0x20d8, .j = 0x22e4, .decision = 48, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n2, .loads = l1, .scalars = n3}},
    Site{.entry = 0x2760, .exit = 0x3560, .test = 0x27b8, .bottom = 0x2ea0, .ray = {21, 18, 19, 20, 14, 15, 16},
         .view = 0x1564, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xa0, .tmin = Tmin::reg_at(23, 0x3110), .outputs = n4,
         .body = Body{.c = 0x3168, .j = 0x3374, .decision = 47, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l2, .scalars = n6}},
    Site{.entry = 0x3ad0, .exit = 0x48d8, .test = 0x3b28, .bottom = 0x4208, .ray = {31, 17, 18, 19, 14, 15, 16},
         .view = 0x1554, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xa0, .tmin = Tmin::reg_at(23, 0x4478), .outputs = n7, .loads = l3,
         .body = Body{.c = 0x44d0, .j = 0x46dc, .decision = 47, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l4, .scalars = n8}},
    Site{.entry = 0x4b50, .exit = 0x5950, .test = 0x4ba8, .bottom = 0x5290, .ray = {22, 17, 18, 19, 14, 15, 16},
         .view = 0x1564, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_BACK_FACING_TRIANGLES,
         .mask = 0xa0, .tmin = Tmin::reg_at(21, 0x5500), .outputs = n9,
         .body = Body{.c = 0x5558, .j = 0x5764, .decision = 46, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n10, .loads = l5, .scalars = n11}},
};
}  // namespace p_e8c96235

// 12 walks (32-bit node tests), each with a candidate body.
namespace p_e9c39e7e {
constexpr size_t a0[] = {0x1c50};
constexpr Named n0[] = {
    {34, M::Hit}, {35, M::Instance}, {37, M::CommittedTOrEntry}, {21, M::HitKind}, {19, M::BaryI}, {18, M::BaryJ},
    {33, M::Zero},
};
constexpr Load l0[] = {{0x2c54, F::Contribution}, {0x2c78, F::Base}, {0x2cac, F::Geometry}};
constexpr Named n1[] = {{58, M::T}, {41, M::Hit}};
constexpr Load l1[] = {{0x27c8, F::Contribution}, {0x2804, F::Base}, {0x2834, F::Geometry}, {0x28f8, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {62, M::Instance}};
constexpr uint8_t g0[] = {1, 2};
constexpr size_t a1[] = {0x2d60};
constexpr Named n3[] = {
    {34, M::Hit}, {35, M::Instance}, {40, M::CommittedTOrEntry}, {21, M::HitKind}, {19, M::BaryI}, {18, M::BaryJ},
    {33, M::Zero},
};
constexpr Named n4[] = {{62, M::T}, {46, M::Hit}};
constexpr Load l2[] = {{0x388c, F::Contribution}, {0x38c4, F::Base}, {0x38f4, F::Geometry}, {0x39b8, F::InstanceId}};
constexpr Named n5[] = {{24, M::Offset}, {25, M::Offset}, {65, M::Instance}};
constexpr uint8_t g1[] = {0, 2};
constexpr size_t a2[] = {0x3d24};
constexpr Load l3[] = {
    {0x4d70, F::Contribution}, {0x4da0, F::Base}, {0x4dd0, F::Geometry}, {0x4e04, F::Base}, {0x4e4c, F::Primitive},
};
constexpr Named n6[] = {{58, M::T}, {45, M::Hit}};
constexpr Load l4[] = {{0x48b8, F::Contribution}, {0x48f4, F::Base}, {0x4924, F::Geometry}, {0x49e8, F::InstanceId}};
constexpr Named n7[] = {{24, M::Offset}, {25, M::Offset}, {63, M::Instance}};
constexpr uint8_t g2[] = {0, 1};
constexpr size_t a3[] = {0x6e84};
constexpr Named n8[] = {
    {37, M::Hit}, {38, M::Instance}, {40, M::CommittedTOrEntry}, {21, M::HitKind}, {19, M::BaryI}, {18, M::BaryJ},
    {34, M::Zero},
};
constexpr Load l5[] = {{0x7e44, F::Contribution}, {0x7e68, F::Base}, {0x7e9c, F::Geometry}};
constexpr Named n9[] = {{62, M::T}, {45, M::Hit}};
constexpr Load l6[] = {{0x79c8, F::Contribution}, {0x79fc, F::Base}, {0x7a2c, F::Geometry}, {0x7af0, F::InstanceId}};
constexpr Named n10[] = {{8, M::Offset}, {26, M::Offset}, {27, M::Offset}, {50, M::Instance}};
constexpr uint8_t g3[] = {4, 5};
constexpr size_t a4[] = {0x7f50};
constexpr Named n11[] = {
    {37, M::Hit}, {38, M::Instance}, {21, M::CommittedTOrEntry}, {19, M::BaryI}, {18, M::BaryJ}, {34, M::Zero},
};
constexpr Named n12[] = {{64, M::T}, {49, M::Hit}};
constexpr Load l7[] = {{0x8a34, F::Contribution}, {0x8a6c, F::Base}, {0x8a9c, F::Geometry}, {0x8b60, F::InstanceId}};
constexpr Named n13[] = {{28, M::Offset}, {29, M::Offset}, {53, M::Instance}};
constexpr uint8_t g4[] = {3, 5};
constexpr size_t a5[] = {0x8ec0};
constexpr Named n14[] = {
    {37, M::Hit}, {38, M::Instance}, {40, M::CommittedTOrEntry}, {19, M::BaryI}, {18, M::BaryJ}, {34, M::Zero},
};
constexpr Load l8[] = {
    {0x9e80, F::Contribution}, {0x9eb0, F::Base}, {0x9ee0, F::Geometry}, {0x9f14, F::Base}, {0x9f5c, F::Primitive},
};
constexpr Named n15[] = {{61, M::T}, {48, M::Hit}};
constexpr Load l9[] = {{0x99f4, F::Contribution}, {0x9a2c, F::Base}, {0x9a5c, F::Geometry}, {0x9b20, F::InstanceId}};
constexpr Named n16[] = {{26, M::Offset}, {27, M::Offset}, {49, M::Instance}};
constexpr uint8_t g5[] = {3, 4};
constexpr size_t a6[] = {0xc3d8};
constexpr Named n17[] = {
    {28, M::Hit}, {29, M::Instance}, {31, M::CommittedTOrEntry}, {15, M::HitKind}, {11, M::BaryI}, {10, M::BaryJ},
    {27, M::Zero},
};
constexpr Load l10[] = {{0xd3f4, F::Contribution}, {0xd418, F::Base}, {0xd44c, F::Geometry}};
constexpr Named n18[] = {{52, M::T}, {35, M::Hit}};
constexpr Load l11[] = {{0xcf60, F::Contribution}, {0xcf9c, F::Base}, {0xcfcc, F::Geometry}, {0xd090, F::InstanceId}};
constexpr uint8_t g6[] = {7, 8};
constexpr size_t a7[] = {0xd500};
constexpr Named n19[] = {
    {28, M::Hit}, {29, M::Instance}, {33, M::CommittedTOrEntry}, {15, M::HitKind}, {11, M::BaryI}, {10, M::BaryJ},
    {27, M::Zero},
};
constexpr Named n20[] = {{56, M::T}, {40, M::Hit}};
constexpr Load l12[] = {{0xe02c, F::Contribution}, {0xe064, F::Base}, {0xe094, F::Geometry}, {0xe158, F::InstanceId}};
constexpr Named n21[] = {{24, M::Offset}, {25, M::Offset}, {61, M::Instance}};
constexpr uint8_t g7[] = {6, 8};
constexpr size_t a8[] = {0xe4c4};
constexpr Load l13[] = {
    {0xf520, F::Contribution}, {0xf550, F::Base}, {0xf580, F::Geometry}, {0xf5b4, F::Base}, {0xf5fc, F::Primitive},
};
constexpr Named n22[] = {{52, M::T}, {39, M::Hit}};
constexpr Load l14[] = {{0xf068, F::Contribution}, {0xf0a4, F::Base}, {0xf0d4, F::Geometry}, {0xf198, F::InstanceId}};
constexpr uint8_t g8[] = {6, 7};
constexpr size_t a9[] = {0x11628};
constexpr Named n23[] = {
    {27, M::Hit}, {28, M::Instance}, {30, M::CommittedTOrEntry}, {15, M::HitKind}, {11, M::BaryI}, {10, M::BaryJ},
    {24, M::Zero},
};
constexpr Load l15[] = {{0x125f4, F::Contribution}, {0x12618, F::Base}, {0x1264c, F::Geometry}};
constexpr Load l16[] = {
    {0x12178, F::Contribution}, {0x121ac, F::Base}, {0x121dc, F::Geometry}, {0x122a0, F::InstanceId},
};
constexpr Named n24[] = {{8, M::Offset}, {26, M::Offset}, {27, M::Offset}, {45, M::Instance}};
constexpr uint8_t g9[] = {10, 11};
constexpr size_t a10[] = {0x12700};
constexpr Named n25[] = {
    {27, M::Hit}, {28, M::Instance}, {15, M::CommittedTOrEntry}, {11, M::BaryI}, {10, M::BaryJ}, {24, M::Zero},
};
constexpr Named n26[] = {{55, M::T}, {39, M::Hit}};
constexpr Load l17[] = {
    {0x131dc, F::Contribution}, {0x13214, F::Base}, {0x13244, F::Geometry}, {0x13308, F::InstanceId},
};
constexpr Named n27[] = {{28, M::Offset}, {29, M::Offset}, {48, M::Instance}};
constexpr uint8_t g10[] = {9, 11};
constexpr size_t a11[] = {0x13668};
constexpr Named n28[] = {
    {27, M::Hit}, {28, M::Instance}, {30, M::CommittedTOrEntry}, {11, M::BaryI}, {10, M::BaryJ}, {24, M::Zero},
};
constexpr Load l18[] = {
    {0x1463c, F::Contribution}, {0x14668, F::Base}, {0x14698, F::Geometry}, {0x146c8, F::Base},
    {0x14714, F::Primitive},
};
constexpr Named n29[] = {{51, M::T}, {38, M::Hit}};
constexpr Load l19[] = {
    {0x141ac, F::Contribution}, {0x141e4, F::Base}, {0x14214, F::Geometry}, {0x142d8, F::InstanceId},
};
constexpr Named n30[] = {{26, M::Offset}, {27, M::Offset}, {44, M::Instance}};
constexpr uint8_t g11[] = {9, 10};
constexpr Site sites[] = {
    Site{.entry = 0x1d18, .exit = 0x2bf8, .test = 0x1d70, .bottom = 0x24b4, .ray = {37, 28, 29, 30, 22, 24, 25},
         .view = 0x1880, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(38, 0x2718), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2798, .j = 0x29dc, .decision = 61, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2},
         .group = g0},
    Site{.entry = 0x2de8, .exit = 0x3cb0, .test = 0x2e40, .bottom = 0x3584, .ray = {40, 39, 37, 20, 22, 24, 25},
         .view = 0x1880, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(38, 0x37e8), .outputs = n3,
         .body = Body{.c = 0x3868, .j = 0x3a9c, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l2, .scalars = n5},
         .group = g1},
    Site{.entry = 0x3da0, .exit = 0x4ce0, .test = 0x3df8, .bottom = 0x4554, .ray = {37, 28, 29, 30, 22, 24, 25},
         .view = 0x1878, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 38, .mask = 0xa0, .tmin = Tmin::reg_at(32, 0x481c), .outputs = n0, .loads = l3,
         .body = Body{.c = 0x4888, .j = 0x4acc, .decision = 63, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l4, .scalars = n7},
         .group = g2},
    Site{.entry = 0x6f40, .exit = 0x7de8, .test = 0x6f98, .bottom = 0x76a0, .ray = {40, 31, 32, 33, 23, 28, 29},
         .view = 0x1880, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(41, 0x7910), .outputs = n8, .loads = l5,
         .body = Body{.c = 0x7998, .j = 0x7bd4, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n9, .loads = l6, .scalars = n10},
         .group = g3},
    Site{.entry = 0x7fd8, .exit = 0x8e48, .test = 0x8030, .bottom = 0x8740, .ray = {21, 43, 42, 40, 23, 28, 29},
         .view = 0x1880, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(41, 0x89b0), .outputs = n11,
         .body = Body{.c = 0x8a10, .j = 0x8c44, .decision = 66, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n12, .loads = l7, .scalars = n13},
         .group = g4},
    Site{.entry = 0x8f30, .exit = 0x9e08, .test = 0x8f88, .bottom = 0x96a8, .ray = {40, 31, 32, 33, 23, 28, 29},
         .view = 0x1878, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 21, .mask = 0xa0, .tmin = Tmin::reg_at(36, 0x997c), .outputs = n14, .loads = l8,
         .body = Body{.c = 0x99c0, .j = 0x9c04, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n15, .loads = l9, .scalars = n16},
         .group = g5},
    Site{.entry = 0xc4a0, .exit = 0xd398, .test = 0xc4f8, .bottom = 0xcc4c, .ray = {31, 22, 23, 24, 16, 18, 19},
         .view = 0xc008, .roots = a6, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(32, 0xceb0), .outputs = n17, .loads = l10,
         .body = Body{.c = 0xcf30, .j = 0xd174, .decision = 55, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n18, .loads = l11, .scalars = n2},
         .group = g6},
    Site{.entry = 0xd588, .exit = 0xe450, .test = 0xd5e0, .bottom = 0xdd24, .ray = {33, 34, 31, 14, 16, 18, 19},
         .view = 0xc008, .roots = a7, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(32, 0xdf88), .outputs = n19,
         .body = Body{.c = 0xe008, .j = 0xe23c, .decision = 59, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n20, .loads = l12, .scalars = n21},
         .group = g7},
    Site{.entry = 0xe540, .exit = 0xf490, .test = 0xe598, .bottom = 0xed04, .ray = {31, 22, 23, 24, 16, 18, 19},
         .view = 0xc000, .roots = a8, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 32, .mask = 0xa0, .tmin = Tmin::reg_at(26, 0xefcc), .outputs = n17, .loads = l13,
         .body = Body{.c = 0xf038, .j = 0xf27c, .decision = 57, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n22, .loads = l14, .scalars = n2},
         .group = g8},
    Site{.entry = 0x116e0, .exit = 0x12598, .test = 0x11738, .bottom = 0x11e50, .ray = {30, 7, 22, 23, 8, 9, 17},
         .view = 0xc008, .roots = a9, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(31, 0x120c0), .outputs = n23, .loads = l15,
         .body = Body{.c = 0x12148, .j = 0x12384, .decision = 55, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n18, .loads = l16, .scalars = n24},
         .group = g9},
    Site{.entry = 0x12788, .exit = 0x135f0, .test = 0x127e0, .bottom = 0x12ee8, .ray = {15, 33, 32, 30, 8, 9, 17},
         .view = 0xc008, .roots = a10, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(31, 0x13158), .outputs = n25,
         .body = Body{.c = 0x131b8, .j = 0x133ec, .decision = 57, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n26, .loads = l17, .scalars = n27},
         .group = g10},
    Site{.entry = 0x136d8, .exit = 0x145c0, .test = 0x13730, .bottom = 0x13e60, .ray = {30, 7, 22, 23, 8, 9, 17},
         .view = 0xc000, .roots = a11, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 15, .mask = 0xa0, .tmin = Tmin::reg_at(26, 0x14134), .outputs = n28, .loads = l18,
         .body = Body{.c = 0x14178, .j = 0x143bc, .decision = 55, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n29, .loads = l19, .scalars = n30},
         .group = g11},
};
}  // namespace p_e9c39e7e

// 5 walks (64-bit node tests), each with a candidate body.
namespace p_f22a76fc {
constexpr size_t a0[] = {0x7e8};
constexpr Named n0[] = {
    {30, M::Hit}, {31, M::Instance}, {28, M::CommittedTOrEntry}, {29, M::HitKind}, {17, M::BaryI}, {27, M::BaryJ},
    {45, M::Zero},
};
constexpr Load l0[] = {
    {0x12ac, F::Contribution}, {0x12d8, F::Base}, {0x1308, F::Geometry}, {0x1354, F::Base}, {0x1384, F::Geometry},
    {0x13d0, F::InstanceIndex}, {0x1404, F::Base}, {0x1444, F::Primitive},
};
constexpr Named n1[] = {{44, M::T}, {20, M::Hit}, {22, M::Instance}};
constexpr Load l1[] = {{0xf1c, F::Contribution}, {0xf48, F::Base}, {0xf78, F::Geometry}, {0x1014, F::InstanceId}};
constexpr size_t a1[] = {0x16c4};
constexpr Named n2[] = {
    {35, M::Hit}, {36, M::Instance}, {37, M::CommittedTOrEntry}, {30, M::HitKind}, {33, M::BaryI}, {34, M::BaryJ},
    {25, M::Zero},
};
constexpr Load l2[] = {
    {0x2d10, F::Contribution}, {0x2d3c, F::Base}, {0x2d70, F::Geometry}, {0x2db8, F::Base}, {0x2dec, F::Geometry},
    {0x2e38, F::InstanceIndex}, {0x2e6c, F::Base}, {0x2eac, F::Primitive},
};
constexpr Named n3[] = {{52, M::T}, {17, M::Hit}, {26, M::Instance}};
constexpr Load l3[] = {
    {0x1d9c, F::Contribution}, {0x1dc8, F::Base}, {0x1df8, F::Geometry}, {0x1e94, F::InstanceId}, {0x1f14, F::Base},
    {0x1f60, F::Primitive}, {0x1fdc, F::InstanceId},
};
constexpr uint8_t g0[] = {2};
constexpr size_t a2[] = {0x2280};
constexpr Named n4[] = {
    {35, M::Hit}, {36, M::Instance}, {26, M::CommittedTOrEntry}, {30, M::HitKind}, {33, M::BaryI}, {34, M::BaryJ},
    {25, M::Zero},
};
constexpr Named n5[] = {{49, M::T}, {27, M::Hit}, {28, M::Instance}};
constexpr Load l4[] = {{0x294c, F::Contribution}, {0x2978, F::Base}, {0x29a8, F::Geometry}, {0x2a84, F::InstanceId}};
constexpr uint8_t g1[] = {1};
constexpr size_t a3[] = {0x2f6c};
constexpr Named n6[] = {{31, M::Hit}, {16, M::CommittedTOrEntry}, {49, M::Zero}};
constexpr Named n7[] = {{46, M::T}, {50, M::HitKind}, {52, M::Zero}, {29, M::Hit}};
constexpr size_t a4[] = {0x3974};
constexpr Named n8[] = {{33, M::Hit}, {28, M::CommittedTOrEntry}, {51, M::Zero}};
constexpr Named n9[] = {{48, M::T}, {52, M::HitKind}, {54, M::Zero}, {31, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x8b0, .exit = 0x1210, .test = 0xb1c, .ray = {28, 33, 35, 41, 26, 32, 36}, .view = 0x600,
         .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f), .outputs = n0,
         .loads = l0,
         .body = Body{.c = 0xee4, .j = 0x109c, .decision = 59, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x1738, .exit = 0x21b0, .test = 0x1994, .ray = {37, 29, 42, 43, 44, 45, 46}, .view = 0x1620,
         .roots = a1, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f), .outputs = n2,
         .loads = l2,
         .body = Body{.c = 0x1d64, .j = 0x203c, .decision = 68, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n3, .loads = l3},
         .group = g0},
    Site{.entry = 0x22e8, .exit = 0x2c40, .test = 0x2544, .ray = {26, 29, 37, 43, 44, 45, 46}, .view = 0x600,
         .roots = a2, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f), .outputs = n4,
         .body = Body{.c = 0x2914, .j = 0x2acc, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n5, .loads = l4},
         .group = g1},
    Site{.entry = 0x2ff0, .exit = 0x3818, .test = 0x329c, .ray = {16, 34, 36, 43, 33, 35, 38}, .view = 0x2ef4,
         .roots = a3, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n6,
         .body = Body{.c = 0x3694, .j = 0x36b0, .decision = 50, .commit = {Commit::Ne, 0xfeu}, .candidates = n7}},
    Site{.entry = 0x39f8, .exit = 0x4220, .test = 0x3ca4, .ray = {28, 36, 38, 45, 35, 37, 40}, .view = 0x2ef4,
         .roots = a4, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n8,
         .body = Body{.c = 0x409c, .j = 0x40b8, .decision = 52, .commit = {Commit::Ne, 0xfeu}, .candidates = n9}},
};
}  // namespace p_f22a76fc

// 2 walks (64-bit node tests).
namespace p_f607780a {
constexpr size_t a0[] = {0x384};
constexpr Named n0[] = {{7, M::Hit}};
constexpr size_t a1[] = {0xbc4};
constexpr Site sites[] = {
    Site{.entry = 0x438, .exit = 0xb38, .test = 0x688, .ray = {14, 16, 47, 17, 19, 21, 5}, .view = 0x5c, .roots = a0,
         .flags = FORCE_OPAQUE | ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0x40, .tmin = Tmin::constant(0.0f),
         .outputs = n0},
    Site{.entry = 0xc30, .exit = 0x1340, .test = 0xe80, .ray = {46, 14, 15, 9, 17, 18, 13}, .view = 0xb58,
         .roots = a1, .flags = FORCE_OPAQUE | ACCEPT_FIRST_HIT_AND_END_SEARCH | CULL_FRONT_FACING_TRIANGLES,
         .mask = 0x40, .tmin = Tmin::constant(0.0f), .outputs = n0},
};
}  // namespace p_f607780a

// 2 walks (32-bit node tests), each with a candidate body.
namespace p_f656e96a {
constexpr size_t a0[] = {0x1d28};
constexpr Named n0[] = {
    {46, M::Hit}, {49, M::Instance}, {44, M::CommittedTOrEntry}, {45, M::BaryI}, {43, M::BaryJ}, {50, M::Zero},
};
constexpr Load l0[] = {
    {0x2d3c, F::Contribution}, {0x2d68, F::Base}, {0x2d98, F::Geometry}, {0x2dcc, F::Base}, {0x2e14, F::Primitive},
};
constexpr Named n1[] = {{73, M::T}, {59, M::Hit}};
constexpr Load l1[] = {{0x2894, F::Contribution}, {0x28cc, F::Base}, {0x28fc, F::Geometry}, {0x29c0, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {63, M::Instance}};
constexpr size_t a1[] = {0x944c};
constexpr Named n3[] = {
    {36, M::Hit}, {39, M::Instance}, {35, M::CommittedTOrEntry}, {34, M::BaryI}, {33, M::BaryJ}, {40, M::Zero},
};
constexpr Load l2[] = {
    {0xa444, F::Contribution}, {0xa470, F::Base}, {0xa4a0, F::Geometry}, {0xa4d0, F::Base}, {0xa51c, F::Primitive},
};
constexpr Named n4[] = {{63, M::T}, {49, M::Hit}};
constexpr Load l3[] = {{0x9fc4, F::Contribution}, {0x9ffc, F::Base}, {0xa02c, F::Geometry}, {0xa0c0, F::InstanceId}};
constexpr Named n5[] = {{44, M::Offset}, {45, M::Offset}, {73, M::Instance}};
constexpr Site sites[] = {
    Site{.entry = 0x1da8, .exit = 0x2ca8, .test = 0x1e00, .bottom = 0x2554, .ray = {44, 36, 51, 52, 35, 40, 41},
         .view = 0x1c70, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 48, .mask = 0xa0, .tmin = Tmin::reg_at(47, 0x281c), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2860, .j = 0x2a9c, .decision = 77, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2}},
    Site{.entry = 0x94c8, .exit = 0xa3b0, .test = 0x9520, .bottom = 0x9c84, .ray = {35, 9, 41, 42, 8, 30, 31},
         .view = 0x9394, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 38, .mask = 0xa0, .tmin = Tmin::reg_at(37, 0x9f4c), .outputs = n3, .loads = l2,
         .body = Body{.c = 0x9f90, .j = 0xa1a4, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l3, .scalars = n5}},
};
}  // namespace p_f656e96a

// 3 walks (64-bit node tests), each with a candidate body.
namespace p_f76abe01 {
constexpr size_t a0[] = {0x7ec};
constexpr Named n0[] = {
    {28, M::Hit}, {32, M::Instance}, {25, M::CommittedTOrEntry}, {26, M::HitKind}, {27, M::BaryI}, {31, M::BaryJ},
    {44, M::Zero},
};
constexpr Load l0[] = {
    {0x13a0, F::Contribution}, {0x13cc, F::Base}, {0x13fc, F::Geometry}, {0x1448, F::Base}, {0x1478, F::Geometry},
    {0x14cc, F::InstanceIndex}, {0x14f8, F::Base}, {0x153c, F::Primitive},
};
constexpr Named n1[] = {{46, M::T}, {17, M::Hit}, {18, M::Instance}};
constexpr Load l1[] = {
    {0xedc, F::Contribution}, {0xf08, F::Base}, {0xf38, F::Geometry}, {0xfd4, F::InstanceId}, {0x1054, F::Base},
    {0x10a0, F::Primitive}, {0x111c, F::InstanceId},
};
constexpr size_t a1[] = {0x15e4};
constexpr Named n2[] = {{28, M::Hit}, {24, M::CommittedTOrEntry}, {46, M::Zero}};
constexpr Named n3[] = {{43, M::T}, {47, M::HitKind}, {49, M::Zero}, {26, M::Hit}};
constexpr size_t a2[] = {0x1f34};
constexpr Named n4[] = {{30, M::Hit}, {26, M::CommittedTOrEntry}, {48, M::Zero}};
constexpr Named n5[] = {{45, M::T}, {49, M::HitKind}, {51, M::Zero}, {28, M::Hit}};
constexpr Site sites[] = {
    Site{.entry = 0x868, .exit = 0x12f0, .test = 0xad0, .ray = {25, 23, 24, 37, 39, 41, 42}, .view = 0x744,
         .roots = a0, .flags = CULL_BACK_FACING_TRIANGLES, .mask = 0xda, .tmin = Tmin::constant(0.0f), .outputs = n0,
         .loads = l0,
         .body = Body{.c = 0xea8, .j = 0x117c, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1}},
    Site{.entry = 0x1678, .exit = 0x1e00, .test = 0x18ec, .ray = {24, 31, 33, 40, 30, 32, 35}, .view = 0x108,
         .roots = a1, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n2,
         .body = Body{.c = 0x1c9c, .j = 0x1cb0, .decision = 47, .commit = {Commit::Ne, 0xfeu}, .candidates = n3}},
    Site{.entry = 0x1fc8, .exit = 0x2750, .test = 0x223c, .ray = {26, 33, 35, 42, 32, 34, 37}, .view = 0x108,
         .roots = a2, .flags = FORCE_NON_OPAQUE, .mask = 0xff, .tmin = Tmin::constant(0.0f), .outputs = n4,
         .body = Body{.c = 0x25ec, .j = 0x2600, .decision = 49, .commit = {Commit::Ne, 0xfeu}, .candidates = n5}},
};
}  // namespace p_f76abe01

// 36 walks (32-bit node tests), each with a candidate body.
namespace p_fb515ca9 {
constexpr size_t a0[] = {0x1e08};
constexpr Named n0[] = {
    {42, M::Hit}, {43, M::Instance}, {45, M::CommittedTOrEntry}, {26, M::HitKind}, {24, M::BaryI}, {23, M::BaryJ},
    {41, M::Zero},
};
constexpr Load l0[] = {{0x2e14, F::Contribution}, {0x2e38, F::Base}, {0x2e6c, F::Geometry}};
constexpr Named n1[] = {{65, M::T}, {49, M::Hit}};
constexpr Load l1[] = {{0x2988, F::Contribution}, {0x29c4, F::Base}, {0x29f4, F::Geometry}, {0x2ab8, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {46, M::Instance}};
constexpr uint8_t g0[] = {1, 2};
constexpr size_t a1[] = {0x2f20};
constexpr Named n3[] = {
    {42, M::Hit}, {43, M::Instance}, {49, M::CommittedTOrEntry}, {26, M::HitKind}, {24, M::BaryI}, {23, M::BaryJ},
    {41, M::Zero},
};
constexpr Named n4[] = {{69, M::T}, {54, M::Hit}};
constexpr Load l2[] = {{0x3a54, F::Contribution}, {0x3a8c, F::Base}, {0x3abc, F::Geometry}, {0x3b80, F::InstanceId}};
constexpr Named n5[] = {{24, M::Offset}, {25, M::Offset}, {55, M::Instance}};
constexpr uint8_t g1[] = {0, 2};
constexpr size_t a2[] = {0x3eec};
constexpr Load l3[] = {
    {0x4f38, F::Contribution}, {0x4f68, F::Base}, {0x4f98, F::Geometry}, {0x4fcc, F::Base}, {0x5014, F::Primitive},
};
constexpr Named n6[] = {{66, M::T}, {53, M::Hit}};
constexpr Load l4[] = {{0x4a80, F::Contribution}, {0x4abc, F::Base}, {0x4aec, F::Geometry}, {0x4bb0, F::InstanceId}};
constexpr Named n7[] = {{24, M::Offset}, {25, M::Offset}, {47, M::Instance}};
constexpr uint8_t g2[] = {0, 1};
constexpr size_t a3[] = {0x5c4c};
constexpr Load l5[] = {{0x6c6c, F::Contribution}, {0x6c90, F::Base}, {0x6cc4, F::Geometry}};
constexpr Load l6[] = {{0x67d8, F::Contribution}, {0x6814, F::Base}, {0x6844, F::Geometry}, {0x6908, F::InstanceId}};
constexpr uint8_t g3[] = {4, 5};
constexpr size_t a4[] = {0x6d78};
constexpr Load l7[] = {{0x78ac, F::Contribution}, {0x78e4, F::Base}, {0x7914, F::Geometry}, {0x79d8, F::InstanceId}};
constexpr Named n8[] = {{24, M::Offset}, {25, M::Offset}, {54, M::Instance}};
constexpr uint8_t g4[] = {3, 5};
constexpr size_t a5[] = {0x7d44};
constexpr Load l8[] = {
    {0x8da0, F::Contribution}, {0x8dd0, F::Base}, {0x8e00, F::Geometry}, {0x8e34, F::Base}, {0x8e7c, F::Primitive},
};
constexpr Load l9[] = {{0x88e8, F::Contribution}, {0x8924, F::Base}, {0x8954, F::Geometry}, {0x8a18, F::InstanceId}};
constexpr uint8_t g5[] = {3, 4};
constexpr size_t a6[] = {0xb02c};
constexpr Named n9[] = {
    {43, M::Hit}, {44, M::Instance}, {46, M::CommittedTOrEntry}, {26, M::HitKind}, {24, M::BaryI}, {23, M::BaryJ},
    {40, M::Zero},
};
constexpr Load l10[] = {{0xbfe4, F::Contribution}, {0xc008, F::Base}, {0xc03c, F::Geometry}};
constexpr Named n10[] = {{66, M::T}, {50, M::Hit}};
constexpr Load l11[] = {{0xbb68, F::Contribution}, {0xbb9c, F::Base}, {0xbbcc, F::Geometry}, {0xbc90, F::InstanceId}};
constexpr Named n11[] = {{12, M::Offset}, {32, M::Offset}, {33, M::Offset}, {56, M::Instance}};
constexpr uint8_t g6[] = {7, 8};
constexpr size_t a7[] = {0xc0f0};
constexpr Named n12[] = {
    {43, M::Hit}, {44, M::Instance}, {48, M::CommittedTOrEntry}, {24, M::BaryI}, {23, M::BaryJ}, {40, M::Zero},
};
constexpr Load l12[] = {{0xcbf4, F::Contribution}, {0xcc2c, F::Base}, {0xcc5c, F::Geometry}, {0xcd20, F::InstanceId}};
constexpr Named n13[] = {{26, M::Offset}, {27, M::Offset}, {60, M::Instance}};
constexpr uint8_t g7[] = {6, 8};
constexpr size_t a8[] = {0xd084};
constexpr Named n14[] = {
    {43, M::Hit}, {44, M::Instance}, {46, M::CommittedTOrEntry}, {24, M::BaryI}, {23, M::BaryJ}, {40, M::Zero},
};
constexpr Load l13[] = {
    {0xe074, F::Contribution}, {0xe0a0, F::Base}, {0xe0d0, F::Geometry}, {0xe100, F::Base}, {0xe14c, F::Primitive},
};
constexpr Load l14[] = {{0xdbe4, F::Contribution}, {0xdc1c, F::Base}, {0xdc4c, F::Geometry}, {0xdd10, F::InstanceId}};
constexpr Named n15[] = {{28, M::Offset}, {29, M::Offset}, {62, M::Instance}};
constexpr uint8_t g8[] = {6, 7};
constexpr size_t a9[] = {0xecfc};
constexpr Load l15[] = {{0xfcbc, F::Contribution}, {0xfce0, F::Base}, {0xfd14, F::Geometry}};
constexpr Load l16[] = {{0xf840, F::Contribution}, {0xf874, F::Base}, {0xf8a4, F::Geometry}, {0xf968, F::InstanceId}};
constexpr Named n16[] = {{8, M::Offset}, {26, M::Offset}, {27, M::Offset}, {63, M::Instance}};
constexpr uint8_t g9[] = {10, 11};
constexpr size_t a10[] = {0xfdc8};
constexpr Load l17[] = {
    {0x108ac, F::Contribution}, {0x108e4, F::Base}, {0x10914, F::Geometry}, {0x109d8, F::InstanceId},
};
constexpr Named n17[] = {{28, M::Offset}, {29, M::Offset}, {55, M::Instance}};
constexpr uint8_t g10[] = {9, 11};
constexpr size_t a11[] = {0x10d38};
constexpr Load l18[] = {
    {0x11d04, F::Contribution}, {0x11d30, F::Base}, {0x11d60, F::Geometry}, {0x11d90, F::Base},
    {0x11ddc, F::Primitive},
};
constexpr Load l19[] = {
    {0x1186c, F::Contribution}, {0x118a4, F::Base}, {0x118d4, F::Geometry}, {0x11998, F::InstanceId},
};
constexpr Named n18[] = {{26, M::Offset}, {27, M::Offset}, {63, M::Instance}};
constexpr uint8_t g11[] = {9, 10};
constexpr size_t a12[] = {0x14338};
constexpr Load l20[] = {{0x15344, F::Contribution}, {0x15368, F::Base}, {0x1539c, F::Geometry}};
constexpr Load l21[] = {
    {0x14eb8, F::Contribution}, {0x14ef4, F::Base}, {0x14f24, F::Geometry}, {0x14fe8, F::InstanceId},
};
constexpr uint8_t g12[] = {13, 14};
constexpr size_t a13[] = {0x15450};
constexpr Load l22[] = {
    {0x15f84, F::Contribution}, {0x15fbc, F::Base}, {0x15fec, F::Geometry}, {0x160b0, F::InstanceId},
};
constexpr uint8_t g13[] = {12, 14};
constexpr size_t a14[] = {0x1641c};
constexpr Load l23[] = {
    {0x17468, F::Contribution}, {0x17498, F::Base}, {0x174c8, F::Geometry}, {0x174fc, F::Base},
    {0x17544, F::Primitive},
};
constexpr Load l24[] = {
    {0x16fb0, F::Contribution}, {0x16fec, F::Base}, {0x1701c, F::Geometry}, {0x170e0, F::InstanceId},
};
constexpr uint8_t g14[] = {12, 13};
constexpr size_t a15[] = {0x1817c};
constexpr Load l25[] = {{0x19184, F::Contribution}, {0x191a8, F::Base}, {0x191dc, F::Geometry}};
constexpr Load l26[] = {
    {0x18cf8, F::Contribution}, {0x18d34, F::Base}, {0x18d64, F::Geometry}, {0x18e28, F::InstanceId},
};
constexpr uint8_t g15[] = {16, 17};
constexpr size_t a16[] = {0x19290};
constexpr Named n19[] = {
    {42, M::Hit}, {43, M::Instance}, {48, M::CommittedTOrEntry}, {26, M::HitKind}, {24, M::BaryI}, {23, M::BaryJ},
    {41, M::Zero},
};
constexpr Load l27[] = {
    {0x19dc4, F::Contribution}, {0x19dfc, F::Base}, {0x19e2c, F::Geometry}, {0x19ef0, F::InstanceId},
};
constexpr uint8_t g16[] = {15, 17};
constexpr size_t a17[] = {0x1a25c};
constexpr Load l28[] = {
    {0x1b2a8, F::Contribution}, {0x1b2d8, F::Base}, {0x1b308, F::Geometry}, {0x1b33c, F::Base},
    {0x1b384, F::Primitive},
};
constexpr Load l29[] = {
    {0x1adf0, F::Contribution}, {0x1ae2c, F::Base}, {0x1ae5c, F::Geometry}, {0x1af20, F::InstanceId},
};
constexpr uint8_t g17[] = {15, 16};
constexpr size_t a18[] = {0x1d528};
constexpr Load l30[] = {{0x1e4f4, F::Contribution}, {0x1e518, F::Base}, {0x1e54c, F::Geometry}};
constexpr Load l31[] = {
    {0x1e078, F::Contribution}, {0x1e0ac, F::Base}, {0x1e0dc, F::Geometry}, {0x1e1a0, F::InstanceId},
};
constexpr Named n20[] = {{12, M::Offset}, {32, M::Offset}, {33, M::Offset}, {55, M::Instance}};
constexpr uint8_t g18[] = {19, 20};
constexpr size_t a19[] = {0x1e600};
constexpr Load l32[] = {
    {0x1f104, F::Contribution}, {0x1f13c, F::Base}, {0x1f16c, F::Geometry}, {0x1f230, F::InstanceId},
};
constexpr Named n21[] = {{26, M::Offset}, {27, M::Offset}, {62, M::Instance}};
constexpr uint8_t g19[] = {18, 20};
constexpr size_t a20[] = {0x1f594};
constexpr Load l33[] = {
    {0x20584, F::Contribution}, {0x205b0, F::Base}, {0x205e0, F::Geometry}, {0x20610, F::Base},
    {0x2065c, F::Primitive},
};
constexpr Load l34[] = {
    {0x200f4, F::Contribution}, {0x2012c, F::Base}, {0x2015c, F::Geometry}, {0x20220, F::InstanceId},
};
constexpr Named n22[] = {{28, M::Offset}, {29, M::Offset}, {57, M::Instance}};
constexpr uint8_t g20[] = {18, 19};
constexpr size_t a21[] = {0x211fc};
constexpr Load l35[] = {{0x221c4, F::Contribution}, {0x221e8, F::Base}, {0x2221c, F::Geometry}};
constexpr Load l36[] = {
    {0x21d48, F::Contribution}, {0x21d7c, F::Base}, {0x21dac, F::Geometry}, {0x21e70, F::InstanceId},
};
constexpr uint8_t g21[] = {22, 23};
constexpr size_t a22[] = {0x222c8};
constexpr Named n23[] = {
    {43, M::Hit}, {44, M::Instance}, {26, M::CommittedTOrEntry}, {24, M::BaryI}, {23, M::BaryJ}, {40, M::Zero},
};
constexpr Load l37[] = {
    {0x22db4, F::Contribution}, {0x22dec, F::Base}, {0x22e1c, F::Geometry}, {0x22ee0, F::InstanceId},
};
constexpr Named n24[] = {{28, M::Offset}, {29, M::Offset}, {54, M::Instance}};
constexpr uint8_t g22[] = {21, 23};
constexpr size_t a23[] = {0x23240};
constexpr Load l38[] = {
    {0x24204, F::Contribution}, {0x24230, F::Base}, {0x24260, F::Geometry}, {0x24290, F::Base},
    {0x242dc, F::Primitive},
};
constexpr Load l39[] = {
    {0x23d74, F::Contribution}, {0x23dac, F::Base}, {0x23ddc, F::Geometry}, {0x23ea0, F::InstanceId},
};
constexpr uint8_t g23[] = {21, 22};
constexpr size_t a24[] = {0x26798};
constexpr Named n25[] = {
    {31, M::Hit}, {32, M::Instance}, {34, M::CommittedTOrEntry}, {14, M::HitKind}, {12, M::BaryI}, {11, M::BaryJ},
    {30, M::Zero},
};
constexpr Load l40[] = {{0x277a4, F::Contribution}, {0x277c8, F::Base}, {0x277fc, F::Geometry}};
constexpr Named n26[] = {{55, M::T}, {38, M::Hit}};
constexpr Load l41[] = {
    {0x27318, F::Contribution}, {0x27354, F::Base}, {0x27384, F::Geometry}, {0x27448, F::InstanceId},
};
constexpr Named n27[] = {{24, M::Offset}, {25, M::Offset}, {52, M::Instance}};
constexpr uint8_t g24[] = {25, 26};
constexpr size_t a25[] = {0x278b0};
constexpr Named n28[] = {
    {31, M::Hit}, {32, M::Instance}, {38, M::CommittedTOrEntry}, {14, M::HitKind}, {12, M::BaryI}, {11, M::BaryJ},
    {30, M::Zero},
};
constexpr Named n29[] = {{59, M::T}, {43, M::Hit}};
constexpr Load l42[] = {
    {0x283dc, F::Contribution}, {0x28414, F::Base}, {0x28444, F::Geometry}, {0x28508, F::InstanceId},
};
constexpr uint8_t g25[] = {24, 26};
constexpr size_t a26[] = {0x28874};
constexpr Load l43[] = {
    {0x298c0, F::Contribution}, {0x298f0, F::Base}, {0x29920, F::Geometry}, {0x29954, F::Base},
    {0x2999c, F::Primitive},
};
constexpr Named n30[] = {{55, M::T}, {42, M::Hit}};
constexpr Load l44[] = {
    {0x29408, F::Contribution}, {0x29444, F::Base}, {0x29474, F::Geometry}, {0x29538, F::InstanceId},
};
constexpr Named n31[] = {{24, M::Offset}, {25, M::Offset}, {53, M::Instance}};
constexpr uint8_t g26[] = {24, 25};
constexpr size_t a27[] = {0x2a5c4};
constexpr Load l45[] = {{0x2b5c4, F::Contribution}, {0x2b5e8, F::Base}, {0x2b61c, F::Geometry}};
constexpr Load l46[] = {
    {0x2b138, F::Contribution}, {0x2b174, F::Base}, {0x2b1a4, F::Geometry}, {0x2b268, F::InstanceId},
};
constexpr uint8_t g27[] = {28, 29};
constexpr size_t a28[] = {0x2b6d0};
constexpr Load l47[] = {
    {0x2c1fc, F::Contribution}, {0x2c234, F::Base}, {0x2c264, F::Geometry}, {0x2c328, F::InstanceId},
};
constexpr uint8_t g28[] = {27, 29};
constexpr size_t a29[] = {0x2c694};
constexpr Load l48[] = {
    {0x2d6e0, F::Contribution}, {0x2d710, F::Base}, {0x2d740, F::Geometry}, {0x2d774, F::Base},
    {0x2d7bc, F::Primitive},
};
constexpr Load l49[] = {
    {0x2d228, F::Contribution}, {0x2d264, F::Base}, {0x2d294, F::Geometry}, {0x2d358, F::InstanceId},
};
constexpr uint8_t g29[] = {27, 28};
constexpr size_t a30[] = {0x2f958};
constexpr Named n32[] = {
    {28, M::Hit}, {29, M::Instance}, {31, M::CommittedTOrEntry}, {14, M::HitKind}, {12, M::BaryI}, {11, M::BaryJ},
    {25, M::Zero},
};
constexpr Load l50[] = {{0x3091c, F::Contribution}, {0x30940, F::Base}, {0x30974, F::Geometry}};
constexpr Named n33[] = {{52, M::T}, {35, M::Hit}};
constexpr Load l51[] = {
    {0x304a0, F::Contribution}, {0x304d4, F::Base}, {0x30504, F::Geometry}, {0x305c8, F::InstanceId},
};
constexpr Named n34[] = {{8, M::Offset}, {28, M::Offset}, {29, M::Offset}, {51, M::Instance}};
constexpr uint8_t g30[] = {31, 32};
constexpr size_t a31[] = {0x30a28};
constexpr Named n35[] = {
    {28, M::Hit}, {29, M::Instance}, {33, M::CommittedTOrEntry}, {12, M::BaryI}, {11, M::BaryJ}, {25, M::Zero},
};
constexpr Named n36[] = {{55, M::T}, {39, M::Hit}};
constexpr Load l52[] = {
    {0x31504, F::Contribution}, {0x3153c, F::Base}, {0x3156c, F::Geometry}, {0x31630, F::InstanceId},
};
constexpr uint8_t g31[] = {30, 32};
constexpr size_t a32[] = {0x31994};
constexpr Named n37[] = {
    {28, M::Hit}, {29, M::Instance}, {31, M::CommittedTOrEntry}, {12, M::BaryI}, {11, M::BaryJ}, {25, M::Zero},
};
constexpr Load l53[] = {
    {0x3295c, F::Contribution}, {0x32988, F::Base}, {0x329b8, F::Geometry}, {0x329e8, F::Base},
    {0x32a34, F::Primitive},
};
constexpr Named n38[] = {{51, M::T}, {38, M::Hit}};
constexpr Load l54[] = {
    {0x324cc, F::Contribution}, {0x32504, F::Base}, {0x32534, F::Geometry}, {0x325f8, F::InstanceId},
};
constexpr Named n39[] = {{28, M::Offset}, {29, M::Offset}, {52, M::Instance}};
constexpr uint8_t g32[] = {30, 31};
constexpr size_t a33[] = {0x335d8};
constexpr Load l55[] = {{0x3459c, F::Contribution}, {0x345c0, F::Base}, {0x345f4, F::Geometry}};
constexpr Load l56[] = {
    {0x34120, F::Contribution}, {0x34154, F::Base}, {0x34184, F::Geometry}, {0x34248, F::InstanceId},
};
constexpr Named n40[] = {{8, M::Offset}, {26, M::Offset}, {27, M::Offset}, {47, M::Instance}};
constexpr uint8_t g33[] = {34, 35};
constexpr size_t a34[] = {0x346a8};
constexpr Named n41[] = {
    {28, M::Hit}, {29, M::Instance}, {34, M::CommittedTOrEntry}, {12, M::BaryI}, {11, M::BaryJ}, {25, M::Zero},
};
constexpr Load l57[] = {
    {0x35184, F::Contribution}, {0x351bc, F::Base}, {0x351ec, F::Geometry}, {0x352b0, F::InstanceId},
};
constexpr Named n42[] = {{28, M::Offset}, {29, M::Offset}, {50, M::Instance}};
constexpr uint8_t g34[] = {33, 35};
constexpr size_t a35[] = {0x35610};
constexpr Load l58[] = {
    {0x365d4, F::Contribution}, {0x36600, F::Base}, {0x36630, F::Geometry}, {0x36660, F::Base},
    {0x366ac, F::Primitive},
};
constexpr Load l59[] = {
    {0x36144, F::Contribution}, {0x3617c, F::Base}, {0x361ac, F::Geometry}, {0x36270, F::InstanceId},
};
constexpr Named n43[] = {{26, M::Offset}, {27, M::Offset}, {46, M::Instance}};
constexpr uint8_t g35[] = {33, 34};
constexpr Site sites[] = {
    Site{.entry = 0x1ed0, .exit = 0x2db8, .test = 0x1f28, .bottom = 0x2674, .ray = {45, 36, 37, 38, 31, 33, 34},
         .view = 0x1a70, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x28d8), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2958, .j = 0x2b9c, .decision = 68, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2},
         .group = g0},
    Site{.entry = 0x2fa8, .exit = 0x3e78, .test = 0x3000, .bottom = 0x374c, .ray = {49, 47, 45, 25, 31, 33, 34},
         .view = 0x1a70, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x39c8), .outputs = n3,
         .body = Body{.c = 0x3a30, .j = 0x3c64, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l2, .scalars = n5},
         .group = g1},
    Site{.entry = 0x3f68, .exit = 0x4ea8, .test = 0x3fc0, .bottom = 0x471c, .ray = {45, 36, 37, 38, 31, 33, 34},
         .view = 0x1a68, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 46, .mask = 0xa0, .tmin = Tmin::reg_at(40, 0x49e4), .outputs = n0, .loads = l3,
         .body = Body{.c = 0x4a50, .j = 0x4c94, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l4, .scalars = n7},
         .group = g2},
    Site{.entry = 0x5d10, .exit = 0x6c10, .test = 0x5d68, .bottom = 0x64c4, .ray = {45, 36, 37, 38, 31, 33, 34},
         .view = 0x1a70, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x6728), .outputs = n0, .loads = l5,
         .body = Body{.c = 0x67a8, .j = 0x69ec, .decision = 68, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l6, .scalars = n7},
         .group = g3},
    Site{.entry = 0x6e00, .exit = 0x7cd0, .test = 0x6e58, .bottom = 0x75a4, .ray = {49, 47, 45, 25, 31, 33, 34},
         .view = 0x1a70, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x7820), .outputs = n3,
         .body = Body{.c = 0x7888, .j = 0x7abc, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l7, .scalars = n8},
         .group = g4},
    Site{.entry = 0x7dc0, .exit = 0x8d10, .test = 0x7e18, .bottom = 0x8584, .ray = {45, 36, 37, 38, 31, 33, 34},
         .view = 0x1a68, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 46, .mask = 0xa0, .tmin = Tmin::reg_at(40, 0x884c), .outputs = n0, .loads = l8,
         .body = Body{.c = 0x88b8, .j = 0x8afc, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l9, .scalars = n2},
         .group = g5},
    Site{.entry = 0xb0e8, .exit = 0xbf88, .test = 0xb140, .bottom = 0xb840, .ray = {46, 37, 38, 39, 28, 29, 30},
         .view = 0x1a70, .roots = a6, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(47, 0xbab0), .outputs = n9, .loads = l10,
         .body = Body{.c = 0xbb38, .j = 0xbd74, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n10, .loads = l11, .scalars = n11},
         .group = g6},
    Site{.entry = 0xc178, .exit = 0xd008, .test = 0xc1d0, .bottom = 0xc90c, .ray = {48, 46, 27, 26, 28, 29, 30},
         .view = 0x1a70, .roots = a7, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(47, 0xcb88), .outputs = n12,
         .body = Body{.c = 0xcbd0, .j = 0xce04, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l12, .scalars = n13},
         .group = g7},
    Site{.entry = 0xd0f8, .exit = 0xdff8, .test = 0xd150, .bottom = 0xd8a4, .ray = {46, 37, 38, 39, 28, 29, 30},
         .view = 0x1a68, .roots = a8, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 26, .mask = 0xa0, .tmin = Tmin::reg_at(42, 0xdb6c), .outputs = n14, .loads = l13,
         .body = Body{.c = 0xdbb0, .j = 0xddf4, .decision = 70, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l14, .scalars = n15},
         .group = g8},
    Site{.entry = 0xedb8, .exit = 0xfc60, .test = 0xee10, .bottom = 0xf518, .ray = {46, 37, 38, 39, 28, 29, 30},
         .view = 0x1a70, .roots = a9, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(47, 0xf788), .outputs = n9, .loads = l15,
         .body = Body{.c = 0xf810, .j = 0xfa4c, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n10, .loads = l16, .scalars = n16},
         .group = g9},
    Site{.entry = 0xfe50, .exit = 0x10cc0, .test = 0xfea8, .bottom = 0x105b8, .ray = {48, 46, 27, 26, 28, 29, 30},
         .view = 0x1a70, .roots = a10, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(47, 0x10840), .outputs = n12,
         .body = Body{.c = 0x10888, .j = 0x10abc, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l17, .scalars = n17},
         .group = g10},
    Site{.entry = 0x10da8, .exit = 0x11c88, .test = 0x10e00, .bottom = 0x11520, .ray = {46, 37, 38, 39, 28, 29, 30},
         .view = 0x1a68, .roots = a11, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 26, .mask = 0xa0, .tmin = Tmin::reg_at(42, 0x117f4), .outputs = n14, .loads = l18,
         .body = Body{.c = 0x11838, .j = 0x11a7c, .decision = 70, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l19, .scalars = n18},
         .group = g11},
    Site{.entry = 0x14400, .exit = 0x152e8, .test = 0x14458, .bottom = 0x14ba4, .ray = {45, 36, 37, 38, 31, 33, 34},
         .view = 0x13fa0, .roots = a12, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x14e08), .outputs = n0, .loads = l20,
         .body = Body{.c = 0x14e88, .j = 0x150cc, .decision = 68, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l21, .scalars = n2},
         .group = g12},
    Site{.entry = 0x154d8, .exit = 0x163a8, .test = 0x15530, .bottom = 0x15c7c, .ray = {49, 47, 45, 25, 31, 33, 34},
         .view = 0x13fa0, .roots = a13, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x15ef8), .outputs = n3,
         .body = Body{.c = 0x15f60, .j = 0x16194, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l22, .scalars = n5},
         .group = g13},
    Site{.entry = 0x16498, .exit = 0x173d8, .test = 0x164f0, .bottom = 0x16c4c, .ray = {45, 36, 37, 38, 31, 33, 34},
         .view = 0x13f98, .roots = a14, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 46, .mask = 0xa0, .tmin = Tmin::reg_at(40, 0x16f14), .outputs = n0, .loads = l23,
         .body = Body{.c = 0x16f80, .j = 0x171c4, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l24, .scalars = n7},
         .group = g14},
    Site{.entry = 0x18240, .exit = 0x19128, .test = 0x18298, .bottom = 0x189e4, .ray = {45, 36, 37, 38, 31, 33, 34},
         .view = 0x13fa0, .roots = a15, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x18c48), .outputs = n0, .loads = l25,
         .body = Body{.c = 0x18cc8, .j = 0x18f0c, .decision = 68, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l26, .scalars = n7},
         .group = g15},
    Site{.entry = 0x19318, .exit = 0x1a1e8, .test = 0x19370, .bottom = 0x19abc, .ray = {48, 47, 45, 25, 31, 33, 34},
         .view = 0x13fa0, .roots = a16, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x19d38), .outputs = n19,
         .body = Body{.c = 0x19da0, .j = 0x19fd4, .decision = 72, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l27, .scalars = n8},
         .group = g16},
    Site{.entry = 0x1a2d8, .exit = 0x1b218, .test = 0x1a330, .bottom = 0x1aa8c, .ray = {45, 36, 37, 38, 31, 33, 34},
         .view = 0x13f98, .roots = a17, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 46, .mask = 0xa0, .tmin = Tmin::reg_at(40, 0x1ad54), .outputs = n0, .loads = l28,
         .body = Body{.c = 0x1adc0, .j = 0x1b004, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l29, .scalars = n2},
         .group = g17},
    Site{.entry = 0x1d5e8, .exit = 0x1e498, .test = 0x1d640, .bottom = 0x1dd50, .ray = {46, 37, 38, 39, 29, 30, 28},
         .view = 0x13fa0, .roots = a18, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(47, 0x1dfc0), .outputs = n9, .loads = l30,
         .body = Body{.c = 0x1e048, .j = 0x1e284, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n10, .loads = l31, .scalars = n20},
         .group = g18},
    Site{.entry = 0x1e688, .exit = 0x1f518, .test = 0x1e6e0, .bottom = 0x1ee1c, .ray = {48, 46, 27, 26, 29, 30, 28},
         .view = 0x13fa0, .roots = a19, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(47, 0x1f098), .outputs = n12,
         .body = Body{.c = 0x1f0e0, .j = 0x1f314, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l32, .scalars = n21},
         .group = g19},
    Site{.entry = 0x1f608, .exit = 0x20508, .test = 0x1f660, .bottom = 0x1fdb4, .ray = {46, 37, 38, 39, 29, 30, 28},
         .view = 0x13f98, .roots = a20, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 26, .mask = 0xa0, .tmin = Tmin::reg_at(42, 0x2007c), .outputs = n14, .loads = l33,
         .body = Body{.c = 0x200c0, .j = 0x20304, .decision = 70, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l34, .scalars = n22},
         .group = g20},
    Site{.entry = 0x212b8, .exit = 0x22168, .test = 0x21310, .bottom = 0x21a20, .ray = {46, 37, 38, 39, 29, 30, 28},
         .view = 0x13fa0, .roots = a21, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(47, 0x21c90), .outputs = n9, .loads = l35,
         .body = Body{.c = 0x21d18, .j = 0x21f54, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n10, .loads = l36, .scalars = n16},
         .group = g21},
    Site{.entry = 0x22358, .exit = 0x231c8, .test = 0x223b0, .bottom = 0x22ac0, .ray = {26, 48, 46, 27, 29, 30, 28},
         .view = 0x13fa0, .roots = a22, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(47, 0x22d48), .outputs = n23,
         .body = Body{.c = 0x22d90, .j = 0x22fc4, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l37, .scalars = n24},
         .group = g22},
    Site{.entry = 0x232b0, .exit = 0x24188, .test = 0x23308, .bottom = 0x23a28, .ray = {46, 37, 38, 39, 29, 30, 28},
         .view = 0x13f98, .roots = a23, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 26, .mask = 0xa0, .tmin = Tmin::reg_at(42, 0x23cfc), .outputs = n14, .loads = l38,
         .body = Body{.c = 0x23d40, .j = 0x23f84, .decision = 70, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l39, .scalars = n18},
         .group = g23},
    Site{.entry = 0x26868, .exit = 0x27748, .test = 0x268c0, .bottom = 0x27004, .ray = {34, 25, 26, 27, 16, 22, 23},
         .view = 0x26408, .roots = a24, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0x27268), .outputs = n25, .loads = l40,
         .body = Body{.c = 0x272e8, .j = 0x2752c, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n26, .loads = l41, .scalars = n27},
         .group = g24},
    Site{.entry = 0x27938, .exit = 0x28800, .test = 0x27990, .bottom = 0x280d4, .ray = {38, 36, 34, 13, 16, 22, 23},
         .view = 0x26408, .roots = a25, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0x28338), .outputs = n28,
         .body = Body{.c = 0x283b8, .j = 0x285ec, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n29, .loads = l42, .scalars = n5},
         .group = g25},
    Site{.entry = 0x288f0, .exit = 0x29830, .test = 0x28948, .bottom = 0x290a4, .ray = {34, 25, 26, 27, 16, 22, 23},
         .view = 0x26400, .roots = a26, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 35, .mask = 0xa0, .tmin = Tmin::reg_at(29, 0x2936c), .outputs = n25, .loads = l43,
         .body = Body{.c = 0x293d8, .j = 0x2961c, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n30, .loads = l44, .scalars = n31},
         .group = g26},
    Site{.entry = 0x2a688, .exit = 0x2b568, .test = 0x2a6e0, .bottom = 0x2ae24, .ray = {34, 25, 26, 27, 16, 22, 23},
         .view = 0x26408, .roots = a27, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0x2b088), .outputs = n25, .loads = l45,
         .body = Body{.c = 0x2b108, .j = 0x2b34c, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n26, .loads = l46, .scalars = n7},
         .group = g27},
    Site{.entry = 0x2b758, .exit = 0x2c620, .test = 0x2b7b0, .bottom = 0x2bef4, .ray = {38, 36, 34, 13, 16, 22, 23},
         .view = 0x26408, .roots = a28, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0x2c158), .outputs = n28,
         .body = Body{.c = 0x2c1d8, .j = 0x2c40c, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n29, .loads = l47, .scalars = n8},
         .group = g28},
    Site{.entry = 0x2c710, .exit = 0x2d650, .test = 0x2c768, .bottom = 0x2cec4, .ray = {34, 25, 26, 27, 16, 22, 23},
         .view = 0x26400, .roots = a29, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 35, .mask = 0xa0, .tmin = Tmin::reg_at(29, 0x2d18c), .outputs = n25, .loads = l48,
         .body = Body{.c = 0x2d1f8, .j = 0x2d43c, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n30, .loads = l49, .scalars = n27},
         .group = g29},
    Site{.entry = 0x2fa18, .exit = 0x308c0, .test = 0x2fa70, .bottom = 0x30178, .ray = {31, 15, 19, 20, 9, 10, 8},
         .view = 0x26408, .roots = a30, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(32, 0x303e8), .outputs = n32, .loads = l50,
         .body = Body{.c = 0x30470, .j = 0x306ac, .decision = 55, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n33, .loads = l51, .scalars = n34},
         .group = g30},
    Site{.entry = 0x30ab0, .exit = 0x31918, .test = 0x30b08, .bottom = 0x31210, .ray = {33, 31, 14, 6, 9, 10, 8},
         .view = 0x26408, .roots = a31, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(32, 0x31480), .outputs = n35,
         .body = Body{.c = 0x314e0, .j = 0x31714, .decision = 57, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n36, .loads = l52, .scalars = n24},
         .group = g31},
    Site{.entry = 0x31a08, .exit = 0x328e0, .test = 0x31a60, .bottom = 0x32180, .ray = {31, 15, 19, 20, 9, 10, 8},
         .view = 0x26400, .roots = a32, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 14, .mask = 0xa0, .tmin = Tmin::reg_at(27, 0x32454), .outputs = n37, .loads = l53,
         .body = Body{.c = 0x32498, .j = 0x326dc, .decision = 55, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n38, .loads = l54, .scalars = n39},
         .group = g32},
    Site{.entry = 0x33698, .exit = 0x34540, .test = 0x336f0, .bottom = 0x33df8, .ray = {31, 15, 19, 20, 9, 10, 8},
         .view = 0x26408, .roots = a33, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(32, 0x34068), .outputs = n32, .loads = l55,
         .body = Body{.c = 0x340f0, .j = 0x3432c, .decision = 55, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n33, .loads = l56, .scalars = n40},
         .group = g33},
    Site{.entry = 0x34730, .exit = 0x35598, .test = 0x34788, .bottom = 0x34e90, .ray = {34, 31, 14, 6, 9, 10, 8},
         .view = 0x26408, .roots = a34, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(32, 0x35100), .outputs = n41,
         .body = Body{.c = 0x35160, .j = 0x35394, .decision = 57, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n36, .loads = l57, .scalars = n42},
         .group = g34},
    Site{.entry = 0x35680, .exit = 0x36558, .test = 0x356d8, .bottom = 0x35df8, .ray = {31, 15, 19, 20, 9, 10, 8},
         .view = 0x26400, .roots = a35, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 14, .mask = 0xa0, .tmin = Tmin::reg_at(27, 0x360cc), .outputs = n37, .loads = l58,
         .body = Body{.c = 0x36110, .j = 0x36354, .decision = 55, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n38, .loads = l59, .scalars = n43},
         .group = g35},
};
}  // namespace p_fb515ca9

// 36 walks (32-bit node tests), each with a candidate body.
namespace p_ffd9788b {
constexpr size_t a0[] = {0x1f00};
constexpr Named n0[] = {
    {42, M::Hit}, {43, M::Instance}, {45, M::CommittedTOrEntry}, {28, M::HitKind}, {26, M::BaryI}, {25, M::BaryJ},
    {41, M::Zero},
};
constexpr Load l0[] = {{0x2f04, F::Contribution}, {0x2f28, F::Base}, {0x2f5c, F::Geometry}};
constexpr Named n1[] = {{66, M::T}, {49, M::Hit}};
constexpr Load l1[] = {{0x2a78, F::Contribution}, {0x2ab4, F::Base}, {0x2ae4, F::Geometry}, {0x2ba8, F::InstanceId}};
constexpr Named n2[] = {{24, M::Offset}, {25, M::Offset}, {47, M::Instance}};
constexpr uint8_t g0[] = {1, 2};
constexpr size_t a1[] = {0x3010};
constexpr Named n3[] = {
    {42, M::Hit}, {43, M::Instance}, {49, M::CommittedTOrEntry}, {28, M::HitKind}, {26, M::BaryI}, {25, M::BaryJ},
    {41, M::Zero},
};
constexpr Named n4[] = {{70, M::T}, {54, M::Hit}};
constexpr Load l2[] = {{0x3b3c, F::Contribution}, {0x3b74, F::Base}, {0x3ba4, F::Geometry}, {0x3c68, F::InstanceId}};
constexpr Named n5[] = {{24, M::Offset}, {25, M::Offset}, {94, M::Instance}};
constexpr uint8_t g1[] = {0, 2};
constexpr size_t a2[] = {0x3fd4};
constexpr Load l3[] = {
    {0x5020, F::Contribution}, {0x5050, F::Base}, {0x5080, F::Geometry}, {0x50b4, F::Base}, {0x50fc, F::Primitive},
};
constexpr Named n6[] = {{66, M::T}, {53, M::Hit}};
constexpr Load l4[] = {{0x4b68, F::Contribution}, {0x4ba4, F::Base}, {0x4bd4, F::Geometry}, {0x4c98, F::InstanceId}};
constexpr Named n7[] = {{24, M::Offset}, {25, M::Offset}, {55, M::Instance}};
constexpr uint8_t g2[] = {0, 1};
constexpr size_t a3[] = {0x5d3c};
constexpr Load l5[] = {{0x6d54, F::Contribution}, {0x6d78, F::Base}, {0x6dac, F::Geometry}};
constexpr Load l6[] = {{0x68c0, F::Contribution}, {0x68fc, F::Base}, {0x692c, F::Geometry}, {0x69f0, F::InstanceId}};
constexpr Named n8[] = {{24, M::Offset}, {25, M::Offset}, {46, M::Instance}};
constexpr uint8_t g3[] = {4, 5};
constexpr size_t a4[] = {0x6e60};
constexpr Load l7[] = {{0x798c, F::Contribution}, {0x79c4, F::Base}, {0x79f4, F::Geometry}, {0x7ab8, F::InstanceId}};
constexpr uint8_t g4[] = {3, 5};
constexpr size_t a5[] = {0x7e24};
constexpr Load l8[] = {
    {0x8e80, F::Contribution}, {0x8eb0, F::Base}, {0x8ee0, F::Geometry}, {0x8f14, F::Base}, {0x8f5c, F::Primitive},
};
constexpr Load l9[] = {{0x89c8, F::Contribution}, {0x8a04, F::Base}, {0x8a34, F::Geometry}, {0x8af8, F::InstanceId}};
constexpr uint8_t g5[] = {3, 4};
constexpr size_t a6[] = {0xb11c};
constexpr Named n9[] = {
    {49, M::Hit}, {50, M::Instance}, {52, M::CommittedTOrEntry}, {28, M::HitKind}, {26, M::BaryI}, {25, M::BaryJ},
    {46, M::Zero},
};
constexpr Load l10[] = {{0xc114, F::Contribution}, {0xc138, F::Base}, {0xc16c, F::Geometry}};
constexpr Named n10[] = {{72, M::T}, {56, M::Hit}};
constexpr Load l11[] = {{0xbc98, F::Contribution}, {0xbccc, F::Base}, {0xbcfc, F::Geometry}, {0xbdc0, F::InstanceId}};
constexpr Named n11[] = {{12, M::Offset}, {28, M::Offset}, {29, M::Offset}, {61, M::Instance}};
constexpr uint8_t g6[] = {7, 8};
constexpr size_t a7[] = {0xc220};
constexpr Named n12[] = {
    {49, M::Hit}, {50, M::Instance}, {55, M::CommittedTOrEntry}, {26, M::BaryI}, {25, M::BaryJ}, {46, M::Zero},
};
constexpr Named n13[] = {{75, M::T}, {60, M::Hit}};
constexpr Load l12[] = {{0xcd2c, F::Contribution}, {0xcd64, F::Base}, {0xcd94, F::Geometry}, {0xce58, F::InstanceId}};
constexpr Named n14[] = {{28, M::Offset}, {29, M::Offset}, {64, M::Instance}};
constexpr uint8_t g7[] = {6, 8};
constexpr size_t a8[] = {0xd1bc};
constexpr Named n15[] = {
    {49, M::Hit}, {50, M::Instance}, {52, M::CommittedTOrEntry}, {26, M::BaryI}, {25, M::BaryJ}, {46, M::Zero},
};
constexpr Load l13[] = {
    {0xe1cc, F::Contribution}, {0xe1f8, F::Base}, {0xe228, F::Geometry}, {0xe258, F::Base}, {0xe2a4, F::Primitive},
};
constexpr Named n16[] = {{72, M::T}, {59, M::Hit}};
constexpr Load l14[] = {{0xdd24, F::Contribution}, {0xdd5c, F::Base}, {0xdd8c, F::Geometry}, {0xde50, F::InstanceId}};
constexpr Named n17[] = {{28, M::Offset}, {29, M::Offset}, {62, M::Instance}};
constexpr uint8_t g8[] = {6, 7};
constexpr size_t a9[] = {0xee60};
constexpr Load l15[] = {{0xfe5c, F::Contribution}, {0xfe80, F::Base}, {0xfeb4, F::Geometry}};
constexpr Load l16[] = {{0xf9e0, F::Contribution}, {0xfa14, F::Base}, {0xfa44, F::Geometry}, {0xfb08, F::InstanceId}};
constexpr Named n18[] = {{14, M::Offset}, {22, M::Offset}, {23, M::Offset}, {47, M::Instance}};
constexpr uint8_t g9[] = {10, 11};
constexpr size_t a10[] = {0xff68};
constexpr Load l17[] = {
    {0x10a6c, F::Contribution}, {0x10aa4, F::Base}, {0x10ad4, F::Geometry}, {0x10b98, F::InstanceId},
};
constexpr Named n19[] = {{24, M::Offset}, {25, M::Offset}, {60, M::Instance}};
constexpr uint8_t g10[] = {9, 11};
constexpr size_t a11[] = {0x10ef8};
constexpr Load l18[] = {
    {0x11f04, F::Contribution}, {0x11f30, F::Base}, {0x11f60, F::Geometry}, {0x11f90, F::Base},
    {0x11fdc, F::Primitive},
};
constexpr Load l19[] = {
    {0x11a54, F::Contribution}, {0x11a8c, F::Base}, {0x11abc, F::Geometry}, {0x11b80, F::InstanceId},
};
constexpr Named n20[] = {{22, M::Offset}, {23, M::Offset}, {56, M::Instance}};
constexpr uint8_t g11[] = {9, 10};
constexpr size_t a12[] = {0x15584};
constexpr Load l20[] = {{0x16584, F::Contribution}, {0x165a8, F::Base}, {0x165dc, F::Geometry}};
constexpr Load l21[] = {
    {0x160f8, F::Contribution}, {0x16134, F::Base}, {0x16164, F::Geometry}, {0x16228, F::InstanceId},
};
constexpr uint8_t g12[] = {13, 14};
constexpr size_t a13[] = {0x16690};
constexpr Named n21[] = {
    {42, M::Hit}, {43, M::Instance}, {48, M::CommittedTOrEntry}, {28, M::HitKind}, {26, M::BaryI}, {25, M::BaryJ},
    {41, M::Zero},
};
constexpr Load l22[] = {
    {0x171bc, F::Contribution}, {0x171f4, F::Base}, {0x17224, F::Geometry}, {0x172e8, F::InstanceId},
};
constexpr uint8_t g13[] = {12, 14};
constexpr size_t a14[] = {0x17654};
constexpr Load l23[] = {
    {0x186a0, F::Contribution}, {0x186d0, F::Base}, {0x18700, F::Geometry}, {0x18734, F::Base},
    {0x1877c, F::Primitive},
};
constexpr Load l24[] = {
    {0x181e8, F::Contribution}, {0x18224, F::Base}, {0x18254, F::Geometry}, {0x18318, F::InstanceId},
};
constexpr Named n22[] = {{24, M::Offset}, {25, M::Offset}, {53, M::Instance}};
constexpr uint8_t g14[] = {12, 13};
constexpr size_t a15[] = {0x193bc};
constexpr Load l25[] = {{0x1a3bc, F::Contribution}, {0x1a3e0, F::Base}, {0x1a414, F::Geometry}};
constexpr Load l26[] = {
    {0x19f30, F::Contribution}, {0x19f6c, F::Base}, {0x19f9c, F::Geometry}, {0x1a060, F::InstanceId},
};
constexpr uint8_t g15[] = {16, 17};
constexpr size_t a16[] = {0x1a4c8};
constexpr Named n23[] = {
    {42, M::Hit}, {43, M::Instance}, {47, M::CommittedTOrEntry}, {28, M::HitKind}, {26, M::BaryI}, {25, M::BaryJ},
    {41, M::Zero},
};
constexpr Load l27[] = {
    {0x1aff4, F::Contribution}, {0x1b02c, F::Base}, {0x1b05c, F::Geometry}, {0x1b120, F::InstanceId},
};
constexpr uint8_t g16[] = {15, 17};
constexpr size_t a17[] = {0x1b48c};
constexpr Load l28[] = {
    {0x1c4d8, F::Contribution}, {0x1c508, F::Base}, {0x1c538, F::Geometry}, {0x1c56c, F::Base},
    {0x1c5b4, F::Primitive},
};
constexpr Load l29[] = {
    {0x1c020, F::Contribution}, {0x1c05c, F::Base}, {0x1c08c, F::Geometry}, {0x1c150, F::InstanceId},
};
constexpr uint8_t g17[] = {15, 16};
constexpr size_t a18[] = {0x1e770};
constexpr Load l30[] = {{0x1f764, F::Contribution}, {0x1f788, F::Base}, {0x1f7bc, F::Geometry}};
constexpr Load l31[] = {
    {0x1f2e8, F::Contribution}, {0x1f31c, F::Base}, {0x1f34c, F::Geometry}, {0x1f410, F::InstanceId},
};
constexpr Named n24[] = {{12, M::Offset}, {28, M::Offset}, {29, M::Offset}, {60, M::Instance}};
constexpr uint8_t g18[] = {19, 20};
constexpr size_t a19[] = {0x1f868};
constexpr Named n25[] = {
    {49, M::Hit}, {50, M::Instance}, {28, M::CommittedTOrEntry}, {26, M::BaryI}, {25, M::BaryJ}, {46, M::Zero},
};
constexpr Load l32[] = {
    {0x2037c, F::Contribution}, {0x203b4, F::Base}, {0x203e4, F::Geometry}, {0x204a8, F::InstanceId},
};
constexpr Named n26[] = {{28, M::Offset}, {29, M::Offset}, {63, M::Instance}};
constexpr uint8_t g19[] = {18, 20};
constexpr size_t a20[] = {0x2080c};
constexpr Load l33[] = {
    {0x21814, F::Contribution}, {0x21840, F::Base}, {0x21870, F::Geometry}, {0x218a0, F::Base},
    {0x218ec, F::Primitive},
};
constexpr Load l34[] = {
    {0x2136c, F::Contribution}, {0x213a4, F::Base}, {0x213d4, F::Geometry}, {0x21498, F::InstanceId},
};
constexpr Named n27[] = {{28, M::Offset}, {29, M::Offset}, {61, M::Instance}};
constexpr uint8_t g20[] = {18, 19};
constexpr size_t a21[] = {0x22498};
constexpr Load l35[] = {{0x2348c, F::Contribution}, {0x234b0, F::Base}, {0x234e4, F::Geometry}};
constexpr Load l36[] = {
    {0x23010, F::Contribution}, {0x23044, F::Base}, {0x23074, F::Geometry}, {0x23138, F::InstanceId},
};
constexpr uint8_t g21[] = {22, 23};
constexpr size_t a22[] = {0x23598};
constexpr Load l37[] = {
    {0x2409c, F::Contribution}, {0x240d4, F::Base}, {0x24104, F::Geometry}, {0x241c8, F::InstanceId},
};
constexpr Named n28[] = {{24, M::Offset}, {25, M::Offset}, {62, M::Instance}};
constexpr uint8_t g22[] = {21, 23};
constexpr size_t a23[] = {0x24528};
constexpr Load l38[] = {
    {0x2552c, F::Contribution}, {0x25558, F::Base}, {0x25588, F::Geometry}, {0x255b8, F::Base},
    {0x25604, F::Primitive},
};
constexpr Load l39[] = {
    {0x25084, F::Contribution}, {0x250bc, F::Base}, {0x250ec, F::Geometry}, {0x251b0, F::InstanceId},
};
constexpr Named n29[] = {{22, M::Offset}, {23, M::Offset}, {55, M::Instance}};
constexpr uint8_t g23[] = {21, 22};
constexpr size_t a24[] = {0x28b14};
constexpr Named n30[] = {
    {31, M::Hit}, {32, M::Instance}, {34, M::CommittedTOrEntry}, {17, M::HitKind}, {15, M::BaryI}, {7, M::BaryJ},
    {30, M::Zero},
};
constexpr Load l40[] = {{0x29b14, F::Contribution}, {0x29b38, F::Base}, {0x29b6c, F::Geometry}};
constexpr Named n31[] = {{55, M::T}, {38, M::Hit}};
constexpr Load l41[] = {
    {0x29688, F::Contribution}, {0x296c4, F::Base}, {0x296f4, F::Geometry}, {0x297b8, F::InstanceId},
};
constexpr uint8_t g24[] = {25, 26};
constexpr size_t a25[] = {0x29c20};
constexpr Named n32[] = {
    {31, M::Hit}, {32, M::Instance}, {38, M::CommittedTOrEntry}, {17, M::HitKind}, {15, M::BaryI}, {7, M::BaryJ},
    {30, M::Zero},
};
constexpr Named n33[] = {{59, M::T}, {43, M::Hit}};
constexpr Load l42[] = {
    {0x2a74c, F::Contribution}, {0x2a784, F::Base}, {0x2a7b4, F::Geometry}, {0x2a878, F::InstanceId},
};
constexpr Named n34[] = {{24, M::Offset}, {25, M::Offset}, {56, M::Instance}};
constexpr uint8_t g25[] = {24, 26};
constexpr size_t a26[] = {0x2abe4};
constexpr Load l43[] = {
    {0x2bc30, F::Contribution}, {0x2bc60, F::Base}, {0x2bc90, F::Geometry}, {0x2bcc4, F::Base},
    {0x2bd0c, F::Primitive},
};
constexpr Named n35[] = {{55, M::T}, {42, M::Hit}};
constexpr Load l44[] = {
    {0x2b778, F::Contribution}, {0x2b7b4, F::Base}, {0x2b7e4, F::Geometry}, {0x2b8a8, F::InstanceId},
};
constexpr Named n36[] = {{24, M::Offset}, {25, M::Offset}, {50, M::Instance}};
constexpr uint8_t g26[] = {24, 25};
constexpr size_t a27[] = {0x2c93c};
constexpr Load l45[] = {{0x2d93c, F::Contribution}, {0x2d960, F::Base}, {0x2d994, F::Geometry}};
constexpr Load l46[] = {
    {0x2d4b0, F::Contribution}, {0x2d4ec, F::Base}, {0x2d51c, F::Geometry}, {0x2d5e0, F::InstanceId},
};
constexpr uint8_t g27[] = {28, 29};
constexpr size_t a28[] = {0x2da40};
constexpr Named n37[] = {
    {31, M::Hit}, {32, M::Instance}, {37, M::CommittedTOrEntry}, {17, M::HitKind}, {15, M::BaryI}, {7, M::BaryJ},
    {30, M::Zero},
};
constexpr Load l47[] = {
    {0x2e574, F::Contribution}, {0x2e5ac, F::Base}, {0x2e5dc, F::Geometry}, {0x2e6a0, F::InstanceId},
};
constexpr Named n38[] = {{24, M::Offset}, {25, M::Offset}, {51, M::Instance}};
constexpr uint8_t g28[] = {27, 29};
constexpr size_t a29[] = {0x2ea0c};
constexpr Load l48[] = {
    {0x2fa58, F::Contribution}, {0x2fa88, F::Base}, {0x2fab8, F::Geometry}, {0x2faec, F::Base},
    {0x2fb34, F::Primitive},
};
constexpr Load l49[] = {
    {0x2f5a0, F::Contribution}, {0x2f5dc, F::Base}, {0x2f60c, F::Geometry}, {0x2f6d0, F::InstanceId},
};
constexpr uint8_t g29[] = {27, 28};
constexpr size_t a30[] = {0x31ce8};
constexpr Named n39[] = {
    {38, M::Hit}, {39, M::Instance}, {41, M::CommittedTOrEntry}, {17, M::HitKind}, {15, M::BaryI}, {7, M::BaryJ},
    {35, M::Zero},
};
constexpr Load l50[] = {{0x32cb4, F::Contribution}, {0x32cd8, F::Base}, {0x32d0c, F::Geometry}};
constexpr Named n40[] = {{62, M::T}, {45, M::Hit}};
constexpr Load l51[] = {
    {0x32838, F::Contribution}, {0x3286c, F::Base}, {0x3289c, F::Geometry}, {0x32960, F::InstanceId},
};
constexpr Named n41[] = {{12, M::Offset}, {32, M::Offset}, {33, M::Offset}, {52, M::Instance}};
constexpr uint8_t g30[] = {31, 32};
constexpr size_t a31[] = {0x32dc0};
constexpr Named n42[] = {
    {38, M::Hit}, {39, M::Instance}, {43, M::CommittedTOrEntry}, {15, M::BaryI}, {7, M::BaryJ}, {35, M::Zero},
};
constexpr Named n43[] = {{65, M::T}, {49, M::Hit}};
constexpr Load l52[] = {
    {0x338c4, F::Contribution}, {0x338fc, F::Base}, {0x3392c, F::Geometry}, {0x339f0, F::InstanceId},
};
constexpr Named n44[] = {{26, M::Offset}, {27, M::Offset}, {56, M::Instance}};
constexpr uint8_t g31[] = {30, 32};
constexpr size_t a32[] = {0x33d54};
constexpr Named n45[] = {
    {38, M::Hit}, {39, M::Instance}, {41, M::CommittedTOrEntry}, {15, M::BaryI}, {7, M::BaryJ}, {35, M::Zero},
};
constexpr Load l53[] = {
    {0x34d5c, F::Contribution}, {0x34d88, F::Base}, {0x34db8, F::Geometry}, {0x34de8, F::Base},
    {0x34e34, F::Primitive},
};
constexpr Named n46[] = {{61, M::T}, {48, M::Hit}};
constexpr Load l54[] = {
    {0x348b4, F::Contribution}, {0x348ec, F::Base}, {0x3491c, F::Geometry}, {0x349e0, F::InstanceId},
};
constexpr Named n47[] = {{28, M::Offset}, {29, M::Offset}, {54, M::Instance}};
constexpr uint8_t g32[] = {30, 31};
constexpr size_t a33[] = {0x359e4};
constexpr Load l55[] = {{0x369ac, F::Contribution}, {0x369d0, F::Base}, {0x36a04, F::Geometry}};
constexpr Load l56[] = {
    {0x36530, F::Contribution}, {0x36564, F::Base}, {0x36594, F::Geometry}, {0x36658, F::InstanceId},
};
constexpr Named n48[] = {{8, M::Offset}, {26, M::Offset}, {27, M::Offset}, {63, M::Instance}};
constexpr uint8_t g33[] = {34, 35};
constexpr size_t a34[] = {0x36ab8};
constexpr Load l57[] = {
    {0x375bc, F::Contribution}, {0x375f4, F::Base}, {0x37624, F::Geometry}, {0x376e8, F::InstanceId},
};
constexpr Named n49[] = {{22, M::Offset}, {23, M::Offset}, {52, M::Instance}};
constexpr uint8_t g34[] = {33, 35};
constexpr size_t a35[] = {0x37a48};
constexpr Load l58[] = {
    {0x38a4c, F::Contribution}, {0x38a78, F::Base}, {0x38aa8, F::Geometry}, {0x38ad8, F::Base},
    {0x38b24, F::Primitive},
};
constexpr Load l59[] = {
    {0x385a4, F::Contribution}, {0x385dc, F::Base}, {0x3860c, F::Geometry}, {0x386d0, F::InstanceId},
};
constexpr Named n50[] = {{22, M::Offset}, {23, M::Offset}, {48, M::Instance}};
constexpr uint8_t g35[] = {33, 34};
constexpr Site sites[] = {
    Site{.entry = 0x1fc8, .exit = 0x2ea8, .test = 0x2020, .bottom = 0x2760, .ray = {45, 35, 36, 38, 32, 33, 30},
         .view = 0x1b6c, .roots = a0, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x29c8), .outputs = n0, .loads = l0,
         .body = Body{.c = 0x2a48, .j = 0x2c8c, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l1, .scalars = n2},
         .group = g0},
    Site{.entry = 0x3098, .exit = 0x3f60, .test = 0x30f0, .bottom = 0x3830, .ray = {49, 47, 45, 27, 32, 33, 30},
         .view = 0x1b6c, .roots = a1, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x3a98), .outputs = n3,
         .body = Body{.c = 0x3b18, .j = 0x3d4c, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l2, .scalars = n5},
         .group = g1},
    Site{.entry = 0x4050, .exit = 0x4f90, .test = 0x40a8, .bottom = 0x4800, .ray = {45, 35, 36, 38, 32, 33, 30},
         .view = 0x1b64, .roots = a2, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 46, .mask = 0xa0, .tmin = Tmin::reg_at(40, 0x4acc), .outputs = n0, .loads = l3,
         .body = Body{.c = 0x4b38, .j = 0x4d7c, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l4, .scalars = n7},
         .group = g2},
    Site{.entry = 0x5e00, .exit = 0x6cf8, .test = 0x5e58, .bottom = 0x65ac, .ray = {45, 35, 36, 38, 32, 33, 30},
         .view = 0x1b6c, .roots = a3, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x6810), .outputs = n0, .loads = l5,
         .body = Body{.c = 0x6890, .j = 0x6ad4, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l6, .scalars = n8},
         .group = g3},
    Site{.entry = 0x6ee8, .exit = 0x7db0, .test = 0x6f40, .bottom = 0x7684, .ray = {49, 47, 45, 27, 32, 33, 30},
         .view = 0x1b6c, .roots = a4, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x78e8), .outputs = n3,
         .body = Body{.c = 0x7968, .j = 0x7b9c, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l7, .scalars = n5},
         .group = g4},
    Site{.entry = 0x7ea0, .exit = 0x8df0, .test = 0x7ef8, .bottom = 0x8664, .ray = {45, 35, 36, 38, 32, 33, 30},
         .view = 0x1b64, .roots = a5, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 46, .mask = 0xa0, .tmin = Tmin::reg_at(40, 0x892c), .outputs = n0, .loads = l8,
         .body = Body{.c = 0x8998, .j = 0x8bdc, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l9, .scalars = n2},
         .group = g5},
    Site{.entry = 0xb1e0, .exit = 0xc0b8, .test = 0xb238, .bottom = 0xb97c, .ray = {52, 43, 44, 45, 37, 40, 41},
         .view = 0x1b6c, .roots = a6, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(53, 0xbbe0), .outputs = n9, .loads = l10,
         .body = Body{.c = 0xbc64, .j = 0xbea4, .decision = 75, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n10, .loads = l11, .scalars = n11},
         .group = g6},
    Site{.entry = 0xc2a8, .exit = 0xd140, .test = 0xc300, .bottom = 0xca44, .ray = {55, 52, 29, 28, 37, 40, 41},
         .view = 0x1b6c, .roots = a7, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(53, 0xcca8), .outputs = n12,
         .body = Body{.c = 0xcd08, .j = 0xcf3c, .decision = 77, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n13, .loads = l12, .scalars = n14},
         .group = g7},
    Site{.entry = 0xd230, .exit = 0xe138, .test = 0xd288, .bottom = 0xd9e4, .ray = {52, 43, 44, 45, 37, 40, 41},
         .view = 0x1b64, .roots = a8, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 28, .mask = 0xa0, .tmin = Tmin::reg_at(48, 0xdcac), .outputs = n15, .loads = l13,
         .body = Body{.c = 0xdcf0, .j = 0xdf34, .decision = 76, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n16, .loads = l14, .scalars = n17},
         .group = g8},
    Site{.entry = 0xef20, .exit = 0xfe00, .test = 0xef78, .bottom = 0xf6c0, .ray = {52, 43, 44, 45, 37, 40, 41},
         .view = 0x1b6c, .roots = a9, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(53, 0xf928), .outputs = n9, .loads = l15,
         .body = Body{.c = 0xf9ac, .j = 0xfbec, .decision = 75, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n10, .loads = l16, .scalars = n18},
         .group = g9},
    Site{.entry = 0xfff0, .exit = 0x10e80, .test = 0x10048, .bottom = 0x10780, .ray = {55, 52, 29, 28, 37, 40, 41},
         .view = 0x1b6c, .roots = a10, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(53, 0x109e8), .outputs = n12,
         .body = Body{.c = 0x10a48, .j = 0x10c7c, .decision = 77, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n13, .loads = l17, .scalars = n19},
         .group = g10},
    Site{.entry = 0x10f68, .exit = 0x11e70, .test = 0x10fc0, .bottom = 0x11710, .ray = {52, 43, 44, 45, 37, 40, 41},
         .view = 0x1b64, .roots = a11, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 28, .mask = 0xa0, .tmin = Tmin::reg_at(48, 0x119dc), .outputs = n15, .loads = l18,
         .body = Body{.c = 0x11a20, .j = 0x11c64, .decision = 76, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n16, .loads = l19, .scalars = n20},
         .group = g11},
    Site{.entry = 0x15648, .exit = 0x16528, .test = 0x156a0, .bottom = 0x15de0, .ray = {45, 35, 37, 38, 30, 32, 33},
         .view = 0x151f0, .roots = a12, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x16048), .outputs = n0, .loads = l20,
         .body = Body{.c = 0x160c8, .j = 0x1630c, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l21, .scalars = n2},
         .group = g12},
    Site{.entry = 0x16718, .exit = 0x175e0, .test = 0x16770, .bottom = 0x16eb0, .ray = {48, 47, 45, 27, 30, 32, 33},
         .view = 0x151f0, .roots = a13, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x17118), .outputs = n21,
         .body = Body{.c = 0x17198, .j = 0x173cc, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l22, .scalars = n5},
         .group = g13},
    Site{.entry = 0x176d0, .exit = 0x18610, .test = 0x17728, .bottom = 0x17e80, .ray = {45, 35, 37, 38, 30, 32, 33},
         .view = 0x151e8, .roots = a14, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 46, .mask = 0xa0, .tmin = Tmin::reg_at(40, 0x1814c), .outputs = n0, .loads = l23,
         .body = Body{.c = 0x181b8, .j = 0x183fc, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l24, .scalars = n22},
         .group = g14},
    Site{.entry = 0x19480, .exit = 0x1a360, .test = 0x194d8, .bottom = 0x19c1c, .ray = {45, 35, 37, 38, 30, 32, 33},
         .view = 0x151f0, .roots = a15, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x19e80), .outputs = n0, .loads = l25,
         .body = Body{.c = 0x19f00, .j = 0x1a144, .decision = 69, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n1, .loads = l26, .scalars = n8},
         .group = g15},
    Site{.entry = 0x1a550, .exit = 0x1b418, .test = 0x1a5a8, .bottom = 0x1acec, .ray = {47, 48, 45, 27, 30, 32, 33},
         .view = 0x151f0, .roots = a16, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(46, 0x1af50), .outputs = n23,
         .body = Body{.c = 0x1afd0, .j = 0x1b204, .decision = 73, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n4, .loads = l27, .scalars = n5},
         .group = g16},
    Site{.entry = 0x1b508, .exit = 0x1c448, .test = 0x1b560, .bottom = 0x1bcbc, .ray = {45, 35, 37, 38, 30, 32, 33},
         .view = 0x151e8, .roots = a17, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 46, .mask = 0xa0, .tmin = Tmin::reg_at(40, 0x1bf84), .outputs = n0, .loads = l28,
         .body = Body{.c = 0x1bff0, .j = 0x1c234, .decision = 71, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n6, .loads = l29, .scalars = n2},
         .group = g17},
    Site{.entry = 0x1e830, .exit = 0x1f708, .test = 0x1e888, .bottom = 0x1efcc, .ray = {52, 43, 44, 45, 36, 40, 41},
         .view = 0x151f0, .roots = a18, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(53, 0x1f230), .outputs = n9, .loads = l30,
         .body = Body{.c = 0x1f2b4, .j = 0x1f4f4, .decision = 75, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n10, .loads = l31, .scalars = n24},
         .group = g18},
    Site{.entry = 0x1f8f8, .exit = 0x20790, .test = 0x1f950, .bottom = 0x20094, .ray = {28, 54, 52, 29, 36, 40, 41},
         .view = 0x151f0, .roots = a19, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(53, 0x202f8), .outputs = n25,
         .body = Body{.c = 0x20358, .j = 0x2058c, .decision = 77, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n13, .loads = l32, .scalars = n26},
         .group = g19},
    Site{.entry = 0x20880, .exit = 0x21780, .test = 0x208d8, .bottom = 0x2102c, .ray = {52, 43, 44, 45, 36, 40, 41},
         .view = 0x151e8, .roots = a20, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 28, .mask = 0xa0, .tmin = Tmin::reg_at(48, 0x212f4), .outputs = n15, .loads = l33,
         .body = Body{.c = 0x21338, .j = 0x2157c, .decision = 76, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n16, .loads = l34, .scalars = n27},
         .group = g20},
    Site{.entry = 0x22558, .exit = 0x23430, .test = 0x225b0, .bottom = 0x22cf0, .ray = {52, 43, 44, 45, 36, 40, 41},
         .view = 0x151f0, .roots = a21, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(53, 0x22f58), .outputs = n9, .loads = l35,
         .body = Body{.c = 0x22fdc, .j = 0x2321c, .decision = 75, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n10, .loads = l36, .scalars = n18},
         .group = g21},
    Site{.entry = 0x23620, .exit = 0x244b0, .test = 0x23678, .bottom = 0x23db0, .ray = {55, 52, 29, 28, 36, 40, 41},
         .view = 0x151f0, .roots = a22, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(53, 0x24018), .outputs = n12,
         .body = Body{.c = 0x24078, .j = 0x242ac, .decision = 77, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n13, .loads = l37, .scalars = n28},
         .group = g22},
    Site{.entry = 0x24598, .exit = 0x25498, .test = 0x245f0, .bottom = 0x24d40, .ray = {52, 43, 44, 45, 36, 40, 41},
         .view = 0x151e8, .roots = a23, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 28, .mask = 0xa0, .tmin = Tmin::reg_at(48, 0x2500c), .outputs = n15, .loads = l38,
         .body = Body{.c = 0x25050, .j = 0x25294, .decision = 76, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n16, .loads = l39, .scalars = n29},
         .group = g23},
    Site{.entry = 0x28bd8, .exit = 0x29ab8, .test = 0x28c30, .bottom = 0x29370, .ray = {34, 24, 26, 27, 19, 21, 22},
         .view = 0x28780, .roots = a24, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0x295d8), .outputs = n30, .loads = l40,
         .body = Body{.c = 0x29658, .j = 0x2989c, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n31, .loads = l41, .scalars = n2},
         .group = g24},
    Site{.entry = 0x29ca8, .exit = 0x2ab70, .test = 0x29d00, .bottom = 0x2a440, .ray = {38, 36, 34, 16, 19, 21, 22},
         .view = 0x28780, .roots = a25, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0x2a6a8), .outputs = n32,
         .body = Body{.c = 0x2a728, .j = 0x2a95c, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n33, .loads = l42, .scalars = n34},
         .group = g25},
    Site{.entry = 0x2ac60, .exit = 0x2bba0, .test = 0x2acb8, .bottom = 0x2b410, .ray = {34, 24, 26, 27, 19, 21, 22},
         .view = 0x28778, .roots = a26, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 35, .mask = 0xa0, .tmin = Tmin::reg_at(29, 0x2b6dc), .outputs = n30, .loads = l43,
         .body = Body{.c = 0x2b748, .j = 0x2b98c, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n35, .loads = l44, .scalars = n36},
         .group = g26},
    Site{.entry = 0x2ca00, .exit = 0x2d8e0, .test = 0x2ca58, .bottom = 0x2d19c, .ray = {34, 24, 26, 27, 19, 21, 22},
         .view = 0x28780, .roots = a27, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0x2d400), .outputs = n30, .loads = l45,
         .body = Body{.c = 0x2d480, .j = 0x2d6c4, .decision = 58, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n31, .loads = l46, .scalars = n8},
         .group = g27},
    Site{.entry = 0x2dad0, .exit = 0x2e998, .test = 0x2db28, .bottom = 0x2e26c, .ray = {37, 36, 34, 16, 19, 21, 22},
         .view = 0x28780, .roots = a28, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(35, 0x2e4d0), .outputs = n37,
         .body = Body{.c = 0x2e550, .j = 0x2e784, .decision = 62, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n33, .loads = l47, .scalars = n38},
         .group = g28},
    Site{.entry = 0x2ea88, .exit = 0x2f9c8, .test = 0x2eae0, .bottom = 0x2f23c, .ray = {34, 24, 26, 27, 19, 21, 22},
         .view = 0x28778, .roots = a29, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 35, .mask = 0xa0, .tmin = Tmin::reg_at(29, 0x2f504), .outputs = n30, .loads = l48,
         .body = Body{.c = 0x2f570, .j = 0x2f7b4, .decision = 60, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n35, .loads = l49, .scalars = n2},
         .group = g29},
    Site{.entry = 0x31da8, .exit = 0x32c58, .test = 0x31e00, .bottom = 0x32510, .ray = {41, 32, 33, 34, 25, 29, 30},
         .view = 0x28780, .roots = a30, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(42, 0x32780), .outputs = n39, .loads = l50,
         .body = Body{.c = 0x32804, .j = 0x32a44, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n40, .loads = l51, .scalars = n41},
         .group = g30},
    Site{.entry = 0x32e48, .exit = 0x33cd8, .test = 0x32ea0, .bottom = 0x335dc, .ray = {43, 41, 18, 17, 25, 29, 30},
         .view = 0x28780, .roots = a31, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(42, 0x33840), .outputs = n42,
         .body = Body{.c = 0x338a0, .j = 0x33ad4, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n43, .loads = l52, .scalars = n44},
         .group = g31},
    Site{.entry = 0x33dc8, .exit = 0x34cc8, .test = 0x33e20, .bottom = 0x34574, .ray = {41, 32, 33, 34, 25, 29, 30},
         .view = 0x28778, .roots = a32, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 17, .mask = 0xa0, .tmin = Tmin::reg_at(37, 0x3483c), .outputs = n45, .loads = l53,
         .body = Body{.c = 0x34880, .j = 0x34ac4, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n46, .loads = l54, .scalars = n47},
         .group = g32},
    Site{.entry = 0x35aa0, .exit = 0x36950, .test = 0x35af8, .bottom = 0x36208, .ray = {41, 32, 33, 34, 25, 29, 30},
         .view = 0x28780, .roots = a33, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(42, 0x36478), .outputs = n39, .loads = l55,
         .body = Body{.c = 0x364fc, .j = 0x3673c, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n40, .loads = l56, .scalars = n48},
         .group = g33},
    Site{.entry = 0x36b40, .exit = 0x379d0, .test = 0x36b98, .bottom = 0x372d0, .ray = {43, 41, 18, 17, 25, 29, 30},
         .view = 0x28780, .roots = a34, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH, .mask = 0xe5,
         .tmin = Tmin::reg_at(42, 0x37538), .outputs = n42,
         .body = Body{.c = 0x37598, .j = 0x377cc, .decision = 67, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n43, .loads = l57, .scalars = n49},
         .group = g34},
    Site{.entry = 0x37ab8, .exit = 0x389b8, .test = 0x37b10, .bottom = 0x38260, .ray = {41, 32, 33, 34, 25, 29, 30},
         .view = 0x28778, .roots = a35, .flags = ACCEPT_FIRST_HIT_AND_END_SEARCH | SKIP_PROCEDURAL_PRIMITIVES,
         .lane_flags = 17, .mask = 0xa0, .tmin = Tmin::reg_at(37, 0x3852c), .outputs = n45, .loads = l58,
         .body = Body{.c = 0x38570, .j = 0x387b4, .decision = 65, .commit = {Commit::Eq, 0xffffffffu}, .candidates = n46, .loads = l59, .scalars = n50},
         .group = g35},
};
}  // namespace p_ffd9788b

constexpr Entry ENTRIES[] = {
    Entry{.hash = 0x002e'93a6'cc2a'a355ull, .unread = p_002e93a6::unread, .sites = p_002e93a6::sites},
    Entry{.hash = 0x0273'7aba'304c'298aull, .sites = p_02737aba::sites},
    Entry{.hash = 0x07c9'3bfb'77fe'cebbull, .unread = p_07c93bfb::unread, .sites = p_07c93bfb::sites},
    Entry{.hash = 0x0873'f80d'd84a'3c5cull, .sites = p_0873f80d::sites},
    Entry{.hash = 0x08e5'0a38'1bf0'a55dull, .sites = p_08e50a38::sites},
    Entry{.hash = 0x0e64'f14f'ae06'0d04ull, .own_lanes = p_0e64f14f::own_lanes, .unrolled = p_0e64f14f::unrolled, .sites = p_0e64f14f::sites},
    Entry{.hash = 0x0f93'82de'7390'1605ull, .sites = p_0f9382de::sites},
    Entry{.hash = 0x0fa0'a1fc'b90a'8d21ull, .sites = p_0fa0a1fc::sites},
    Entry{.hash = 0x1250'dc06'56b3'c091ull, .sites = p_1250dc06::sites},
    Entry{.hash = 0x1782'9ac7'1aab'4e8dull, .sites = p_17829ac7::sites},
    Entry{.hash = 0x2219'25bf'9ed4'e06eull, .sites = p_221925bf::sites},
    Entry{.hash = 0x22f3'f0f7'4693'bff9ull, .sites = p_22f3f0f7::sites},
    Entry{.hash = 0x306e'8053'bb5c'7b83ull, .sites = p_306e8053::sites},
    Entry{.hash = 0x32ed'072b'9f84'5048ull, .sites = p_32ed072b::sites},
    Entry{.hash = 0x3592'426e'3e91'42d8ull, .sites = p_3592426e::sites},
    Entry{.hash = 0x36f0'4a4e'd0ad'1d9bull, .sites = p_36f04a4e::sites},
    Entry{.hash = 0x381e'f164'94cc'782dull, .unread = p_381ef164::unread, .sites = p_381ef164::sites},
    Entry{.hash = 0x3adb'6fc8'6da1'1a5bull, .sites = p_3adb6fc8::sites},
    Entry{.hash = 0x3d12'1c93'c7f9'a057ull, .sites = p_3d121c93::sites},
    Entry{.hash = 0x41d9'4341'5588'0e8aull, .sites = p_41d94341::sites},
    Entry{.hash = 0x43ce'3255'529b'200aull, .sites = p_43ce3255::sites},
    Entry{.hash = 0x47c4'6db3'87f3'0d7eull, .sites = p_47c46db3::sites},
    Entry{.hash = 0x4e81'6e1e'f600'ddcfull, .unread = p_4e816e1e::unread, .sites = p_4e816e1e::sites},
    Entry{.hash = 0x51ad'a146'938b'49a2ull, .sites = p_51ada146::sites},
    Entry{.hash = 0x534b'3645'dd34'4ab2ull, .sites = p_534b3645::sites},
    Entry{.hash = 0x559d'9f01'84e1'5fe3ull, .sites = p_559d9f01::sites},
    Entry{.hash = 0x5f13'c955'0dc4'ab39ull, .sites = p_5f13c955::sites},
    Entry{.hash = 0x645f'9200'02a6'a43full, .sites = p_645f9200::sites},
    Entry{.hash = 0x693d'1d78'7d4a'22ebull, .sites = p_693d1d78::sites},
    Entry{.hash = 0x6d7f'e774'5ab9'c6d8ull, .sites = p_6d7fe774::sites},
    Entry{.hash = 0x7ec1'22fc'9eed'f367ull, .sites = p_7ec122fc::sites},
    Entry{.hash = 0x8137'8347'8ebb'80e6ull, .sites = p_81378347::sites},
    Entry{.hash = 0x8816'46f6'29ed'5b13ull, .sites = p_881646f6::sites},
    Entry{.hash = 0x8e5d'070d'8d47'93eaull, .unread = p_8e5d070d::unread, .sites = p_8e5d070d::sites},
    Entry{.hash = 0x96cc'b14e'f981'fd85ull, .own_lanes = p_96ccb14e::own_lanes, .unrolled = p_96ccb14e::unrolled, .sites = p_96ccb14e::sites},
    Entry{.hash = 0x9701'445d'b7a7'e2f9ull, .sites = p_9701445d::sites},
    Entry{.hash = 0x9ac4'b1d1'24bf'5473ull, .sites = p_9ac4b1d1::sites},
    Entry{.hash = 0x9ad3'5778'22ed'8af2ull, .sites = p_9ad35778::sites},
    Entry{.hash = 0xa1b2'0bc4'7e3c'9597ull, .sites = p_a1b20bc4::sites},
    Entry{.hash = 0xa41f'0b55'3a07'e79dull, .sites = p_a41f0b55::sites},
    Entry{.hash = 0xa74a'0746'279f'960dull, .sites = p_a74a0746::sites},
    Entry{.hash = 0xa96b'b7e1'9625'fc8dull, .sites = p_a96bb7e1::sites},
    Entry{.hash = 0xaeb9'3e08'8825'0bd3ull, .sites = p_aeb93e08::sites},
    Entry{.hash = 0xafee'a48b'bb99'13adull, .sites = p_afeea48b::sites},
    Entry{.hash = 0xb0f7'1128'0e29'8008ull, .sites = p_b0f71128::sites},
    Entry{.hash = 0xb1e1'f8b5'8b12'a8bbull, .sites = p_b1e1f8b5::sites},
    Entry{.hash = 0xb58e'b3ca'6ee4'6427ull, .sites = p_b58eb3ca::sites},
    Entry{.hash = 0xbe1e'7049'f0bd'75d0ull, .sites = p_be1e7049::sites},
    Entry{.hash = 0xbe59'cd59'3738'e557ull, .sites = p_be59cd59::sites},
    Entry{.hash = 0xc2d3'fdef'fa83'9418ull, .sites = p_c2d3fdef::sites},
    Entry{.hash = 0xc446'97c4'f620'd86eull, .sites = p_c44697c4::sites},
    Entry{.hash = 0xca91'c139'2fd0'98a4ull, .sites = p_ca91c139::sites},
    Entry{.hash = 0xcaf9'6a32'2914'5fa6ull, .own_lanes = p_caf96a32::own_lanes, .sites = p_caf96a32::sites},
    Entry{.hash = 0xd50c'03da'6d93'5d87ull, .sites = p_d50c03da::sites},
    Entry{.hash = 0xd5f6'125b'5272'3fc9ull, .sites = p_d5f6125b::sites},
    Entry{.hash = 0xdbdb'f362'9872'7135ull, .unread = p_dbdbf362::unread, .sites = p_dbdbf362::sites},
    Entry{.hash = 0xe8c9'6235'8d86'2e3full, .sites = p_e8c96235::sites},
    Entry{.hash = 0xe9c3'9e7e'fe3c'508dull, .sites = p_e9c39e7e::sites},
    Entry{.hash = 0xf22a'76fc'b967'ee59ull, .sites = p_f22a76fc::sites},
    Entry{.hash = 0xf607'780a'a8e5'02d0ull, .sites = p_f607780a::sites},
    Entry{.hash = 0xf656'e96a'62bb'116bull, .sites = p_f656e96a::sites},
    Entry{.hash = 0xf76a'be01'1ea6'78b3ull, .sites = p_f76abe01::sites},
    Entry{.hash = 0xfb51'5ca9'5d69'4c18ull, .sites = p_fb515ca9::sites},
    Entry{.hash = 0xffd9'788b'a9fe'c033ull, .sites = p_ffd9788b::sites},
};

}  // namespace

List<Entry> table() { return ENTRIES; }

}  // namespace vicious::shader::emit::sites
