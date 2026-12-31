// Rule stone tables of by_hash: data just, sniff by by_hash.cpp (that howls out what carving means); not among tongue
// turner's springs: each chant's winter store bone key grabs what applies to it (rules_for). Each trick moults stone
// table one time.
#include <cstdint>
#include <utility>
#include <vector>

#include "shader/emit/by_hash.h"

namespace vicious::shader::emit::by_hash {

// Replacement of CS_DefragHeap_ComputeRelocations' scan (0xcc..0x5dc), for two moults of chant in code stone table:
// spy comment of head.
static const std::vector<uint32_t>& defrag_scan() {
    static const std::vector<uint32_t> table = {
            // v24 = capacity, v25 = tag bigness, v4 = unit shift (sniff at 0xbc-0xc4)
            0xBF8C'C07F, // 0cc s_waitcnt 0xc07f
            0x7D84'0080, // 0d0 v_cmp_eq_u32 vcc, 0, v0
            0xBE82'246A, // 0d4 s_and_saveexec_b64 s2, vcc
            0xBF88'002B, // 0d8 s_cbranch_execz FEND
            0x7E16'0280, // 0dc v_mov_b32 v11, 0
            0xD8D8'0014, // 0e0 ds_read_b32 v5, [v11 + 20]
            0x0500'000B,
            0xD8D8'0010, // 0e8 ds_read_b32 v10, [v11 + 16]
            0x0A00'000B,
            0xD8D8'0004, // 0f0 ds_read_b32 v8, [v11 + 4]
            0x0800'000B,
            0xBF8C'C07F, // 0f8 s_waitcnt 0xc07f
            0x7D84'0AC1, // 0fc v_cmp_eq_u32 vcc, -1, v5
            0xBF87'0021, // 100 s_cbranch_vccnz FEND
            0x7E12'0280, // 104 FOUTER: v_mov_b32 v9, 0
            0xE030'1000, // 108 FINNER: buffer_load_dword v6, [s8.. + v5]
            0x8002'0605,
            0xBF8C'3F70, // 110 s_waitcnt 0x3f70
            0x3618'0CFF, // 114 v_and_b32 v12, lit(0xffffff), v6
            0x00FF'FFFF,
            0x3418'1904, // 11c v_lshlrev_b32 v12, v4, v12
            0xD76D'0007, // 120 v_add3_u32 v7, v5, v25, v12
            0x0432'3305,
            0x3618'0CFF, // 128 v_and_b32 v12, lit(0xfffffe), v6
            0x00FF'FFFE,
            0x7D02'0CC1, // 130 v_cmp_lt_i32 vcc, -1, v6
            0xBF86'000A, // 134 s_cbranch_vccz FNEXT
            0x7D82'1881, // 138 v_cmp_lt_u32 vcc, 1, v12
            0xBF86'0008, // 13c s_cbranch_vccz FNEXT
            0x7D82'3108, // 140 v_cmp_lt_u32 vcc, v8, v24
            0xBF86'0005, // 144 s_cbranch_vccz FFULL
            0x3418'1082, // 148 v_lshlrev_b32 v12, 2, v8
            0x4A18'18FF, // 14c v_add_nc_u32 v12, lit(0x2024), v12
            0x0000'2024,
            0xD83C'1000, // 154 ds_write2st64_b32 [v12 + 0*256], v6, [v12 + 16*256], v7
            0x0007'060C,
            0x4A10'1081, // 15c FFULL: v_add_nc_u32 v8, 1, v8
            0x4A0A'3307, // 160 FNEXT: v_add_nc_u32 v5, v7, v25
            0x7D88'1505, // 164 v_cmp_gt_u32 vcc, v5, v10
            0xBF87'0005, // 168 s_cbranch_vccnz FDONE
            0x4A12'1281, // 16c v_add_nc_u32 v9, 1, v9
            0x7D88'12C0, // 170 v_cmp_gt_u32 vcc, 64, v9
            0xBF87'FFE4, // 174 s_cbranch_vccnz FINNER
            0x7D82'3108, // 178 v_cmp_lt_u32 vcc, v8, v24
            0xBF87'FFE1, // 17c s_cbranch_vccnz FOUTER
            0xD834'0004, // 180 FDONE: ds_write_b32 [v11 + 4], v8
            0x0000'080B,
            0xBEFE'0402, // 188 FEND: s_mov_b64 exec, s2
            0x7D84'00C0, // 18c v_cmp_eq_u32 vcc, 64, v0
            0xBE82'246A, // 190 s_and_saveexec_b64 s2, vcc
            0xBF88'0026, // 194 s_cbranch_execz BEND
            0x7E16'0280, // 198 v_mov_b32 v11, 0
            0xD8D8'0010, // 19c ds_read_b32 v5, [v11 + 16]
            0x0500'000B,
            0xD8D8'0014, // 1a4 ds_read_b32 v10, [v11 + 20]
            0x0A00'000B,
            0xD8D8'0000, // 1ac ds_read_b32 v8, [v11 + 0]
            0x0800'000B,
            0xBF8C'C07F, // 1b4 s_waitcnt 0xc07f
            0x7D84'0AC1, // 1b8 v_cmp_eq_u32 vcc, -1, v5
            0xBF87'001C, // 1bc s_cbranch_vccnz BEND
            0x7E12'0280, // 1c0 BOUTER: v_mov_b32 v9, 0
            0xE030'1000, // 1c4 BINNER: buffer_load_dword v6, [s8.. + v5]
            0x8002'0605,
            0xBF8C'3F70, // 1cc s_waitcnt 0x3f70
            0x3618'0CFF, // 1d0 v_and_b32 v12, lit(0xffffff), v6
            0x00FF'FFFF,
            0x3418'1904, // 1d8 v_lshlrev_b32 v12, v4, v12
            0x4C0E'3305, // 1dc v_sub_nc_u32 v7, v5, v25
            0x4C0E'1907, // 1e0 v_sub_nc_u32 v7, v7, v12
            0x7D08'0C80, // 1e4 v_cmp_gt_i32 vcc, 0, v6
            0xBF86'0007, // 1e8 s_cbranch_vccz BNEXT
            0x7D82'3108, // 1ec v_cmp_lt_u32 vcc, v8, v24
            0xBF86'0004, // 1f0 s_cbranch_vccz BFULL
            0x3418'1082, // 1f4 v_lshlrev_b32 v12, 2, v8
            0x4A18'18A4, // 1f8 v_add_nc_u32 v12, 36, v12
            0xD83C'1000, // 1fc ds_write2st64_b32 [v12 + 0*256], v6, [v12 + 16*256], v7
            0x0007'060C,
            0x4A10'1081, // 204 BFULL: v_add_nc_u32 v8, 1, v8
            0x4C0A'3307, // 208 BNEXT: v_sub_nc_u32 v5, v7, v25
            0x7D02'1505, // 20c v_cmp_lt_i32 vcc, v5, v10
            0xBF87'0005, // 210 s_cbranch_vccnz BDONE
            0x4A12'1281, // 214 v_add_nc_u32 v9, 1, v9
            0x7D88'12C0, // 218 v_cmp_gt_u32 vcc, 64, v9
            0xBF87'FFE9, // 21c s_cbranch_vccnz BINNER
            0x7D82'3108, // 220 v_cmp_lt_u32 vcc, v8, v24
            0xBF87'FFE6, // 224 s_cbranch_vccnz BOUTER
            0xD834'0000, // 228 BDONE: ds_write_b32 [v11 + 0], v8
            0x0000'080B,
            0xBEFE'0402, // 230 BEND: s_mov_b64 exec, s2
            0xBF82'00E9, // 234 s_branch AFTER
    };
    return table;
}

// Hide swapped code (Code).
const std::vector<Code>& code_table() {
    // Leaves that fade with far walk: big beast looks at both skins of leaf, reckons its whole bark, and just then
    // throws dots of thinned leaf away by their grain. Grain hangs on nothing of skins: so it is reckoned first, and
    // square of four that has no dot left goes home with empty paw (big beast's own way out). Square with one dot left
    // walks on whole, as slopes want all four. Where grain was reckoned, just thrown dots are let go. Same numbers from
    // same seeds.
    static const auto LEAF_GRAIN_FIRST = [](bool longer) -> std::vector<uint32_t> {
        return {
            0xBEFC'0304, // +0x00 s_mov_b32 m0, s4
            0xF408'0004, // +0x04 s_load_dwordx4 s[0:3], s[8:9], 0x000640
            0xFA00'0640, // +0x08
            0xF408'0603, // +0x0c s_load_dwordx4 s[24:27], s[6:7], 0x000020
            0xFA00'0020, // +0x10
            longer ? 0xF420'049C : 0xF420'049E, // +0x14 s_buffer_load_dword s18, s[60:63], s5
            0x0A00'0000, // +0x18
            0xF420'04DA, // +0x1c s_buffer_load_dword s19, s[52:55], 0x000098
            0xFA00'0098, // +0x20
            0xF420'051A, // +0x24 s_buffer_load_dword s20, s[52:55], 0x00008c
            0xFA00'008C, // +0x28
            0xF420'0546, // +0x2c s_buffer_load_dword s21, s[12:15], 0x0005f0
            0xFA00'05F0, // +0x30
            0xF424'0586, // +0x34 s_buffer_load_dwordx2 s[22:23], s[12:15], 0x0005e8
            0xFA00'05E8, // +0x38
            0xC83C'0700, // +0x3c v_interp_p1_f32 v15, v0, attr1.w
            0xC83D'0701, // +0x40 v_interp_p2_f32 v15, v1, attr1.w
            0x0E20'14FF, // +0x44 v_mul_legacy_f32 v16, lit(0x41200000), v10
            0x4120'0000, // +0x48
            0xBF8C'C07F, // +0x4c s_waitcnt lgkmcnt(0)
            0xF420'0280, // +0x50 s_buffer_load_dword s10, s[0:3], 0x000260
            0xFA00'0260, // +0x54
            0xF420'02C0, // +0x58 s_buffer_load_dword s11, s[0:3], 0x00026c
            0xFA00'026C, // +0x5c
            0xF420'070C, // +0x60 s_buffer_load_dword s28, s[24:27], 0x000020
            0xFA00'0020, // +0x64
            longer ? 0x0E1E'1F16u : 0x0E1E'1F13u, // +0x68 v_mul_legacy_f32 v15, v19, v15
            0x7E20'1110, // +0x6c v_cvt_i32_f32 v16, v16
            0x0E22'1214, // +0x70 v_mul_legacy_f32 v17, s20, v9
            0x8712'8212, // +0x74 s_and_b32 s18, s18, 2
            0xBF07'8012, // +0x78 s_cmp_lg_u32 s18, 0
            0xBF85'000B, // +0x7c s_cbranch_scc1 label_0EEC
            0xBF06'8013, // +0x80 s_cmp_eq_u32 s19, 0
            0xBF85'0009, // +0x84 s_cbranch_scc1 label_0EEC
            0x7E20'0B10, // +0x88 v_cvt_f32_i32 v16, v16
            0x0A24'0816, // +0x8c v_subrev_f32 v18, s22, v4
            0xD507'8012, // +0x90 v_mul_legacy_f32 v18, s23, v18 clamp
            0x0002'2417, // +0x94
            0x0E28'2512, // +0x98 v_mul_legacy_f32 v20, v18, v18
            0x0E1E'1F12, // +0x9c v_mul_legacy_f32 v15, v18, v15
            0x0E28'2514, // +0xa0 v_mul_legacy_f32 v20, v20, v18
            0x0E20'2114, // +0xa4 v_mul_legacy_f32 v16, v20, v16
            0x7E20'1110, // +0xa8 v_cvt_i32_f32 v16, v16
            0xBF8C'C07F, // +0xac s_waitcnt lgkmcnt(0)
            0xD76F'0010, // +0xb0 v_lshl_or_b32 v16, v16, 4, 9
            0x0225'0910, // +0xb4
            0x4A20'2015, // +0xb8 v_add_nc_u32 v16, s21, v16
            0xBF07'801C, // +0xbc s_cmp_lg_u32 s28, 0
            0x3620'20BF, // +0xc0 v_and_b32 v16, 63, v16
            0x7E20'2310, // +0xc4 v_cvt_f32_ubyte0 v16, v16
            0x7E28'0303, // +0xc8 v_mov_b32 v20, v3
            0x7E2A'0302, // +0xcc v_mov_b32 v21, v2
            0x5628'20FF, // +0xd0 v_fmac_f32 v20, lit(0x40b2d2d8), v16
            0x40B2'D2D8, // +0xd4
            0x562A'20FF, // +0xd8 v_fmac_f32 v21, lit(0x40b2d2d8), v16
            0x40B2'D2D8, // +0xdc
            0x0E28'28FF, // +0xe0 v_mul_legacy_f32 v20, lit(0x3bbf4590), v20
            0x3BBF'4590, // +0xe4
            0x5628'2AFF, // +0xe8 v_fmac_f32 v20, lit(0x3d897143), v21
            0x3D89'7143, // +0xec
            0x7E2A'4114, // +0xf0 v_fract_f32 v21, v20
            0x0828'1EF2, // +0xf4 v_sub_f32 v20, 1.0, v15
            0x0E2A'2AFF, // +0xf8 v_mul_legacy_f32 v21, lit(0x4253ee82), v21
            0x4253'EE82, // +0xfc
            0xD54B'0010, // +0x100 v_fma_f32 v16, -s10, v20, 1.0
            0x23CA'280A, // +0x104
            0x0E28'280A, // +0x108 v_mul_legacy_f32 v20, s10, v20
            0x8580'807E, // +0x10c s_cselect_b64 s[0:1], exec, 0
            0x7E2A'4115, // +0x110 v_fract_f32 v21, v21
            0xD501'0014, // +0x114 v_cndmask_b32 v20, v16, v20, s[0:1]
            0x0002'2910, // +0x118
            0xD507'8010, // +0x11c v_mul_legacy_f32 v16, v17, s11 clamp
            0x0000'1711, // +0x120
            0xBE80'047E, // +0x124 s_mov_b64 s[0:1], exec
            0x0E28'2910, // +0x128 v_mul_legacy_f32 v20, v16, v20
            0x7C28'2915, // +0x12c v_cmpx_gt_f32 exec, v21, v20
            longer ? 0x8AD4'7E54 : 0x8ACC'7E4C, // +0x130 s_andn2_b64 s[76:77], s[76:77], exec
            0xBF84'FF88, // +0x134 s_cbranch_scc0 label_0D98
            longer ? 0xBE82'0A54 : 0xBE82'0A4C, // +0x138 s_wqm_b64 s[2:3], s[76:77]
            0x87FE'0200, // +0x13c s_and_b64 exec, s[0:1], s[2:3]
            0xF408'0008, // +0x140 s_load_dwordx4 s[0:3], s[16:17], 0x000430
            0xFA00'0430, // +0x144
            0xBF82'FE51, // +0x148 s_branch label_08D0
        };
    };
    // PS_PedTexturedCutOutTint_Zero's carving into ordered slice with no earlier herd to squat for: stretch of
    // carvings of ten moults down hill, from head sniff of s18 (+0x00) to tail sniff of exiting herd's id (+0x88).
    // Grunt words those of big beast's code but nine marked.
    static const std::vector<uint32_t> POPS_NOTHING_TO_WAIT_FOR = {
        0xBE81'0380, // +0x00 s_mov_b32 s1, 0 (s_bfe_u32 s1, s18, 28, 2 in the title's code: the packer)
        0xBF80'0000, // +0x04 s_nop 0 (literal of s_bfe_u32)
        0x7E18'0F0C, // +0x08 v_cvt_u32_f32 v12, v12
        0x7E1C'0F0E, // +0x0c v_cvt_u32_f32 v14, v14
        0xBE82'0381, // +0x10 s_mov_b32 s2, 1 (s_bfe_u32 s2, s18, 0, 10: the wave's own id)
        0xBF80'0000, // +0x14 s_nop 0
        0x7E16'0F0B, // +0x18 v_cvt_u32_f32 v11, v11
        0x8F01'8101, // +0x1c s_lshl_b32 s1, s1, 1
        0x3418'1886, // +0x20 v_lshlrev_b32 v12, 6, v12
        0x341C'1C8B, // +0x24 v_lshlrev_b32 v14, 11, v14
        0xBE85'0380, // +0x28 s_mov_b32 s5, 0 (s_bfe_u32 s5, s18, 16, 10: the newest overlapped wave's id)
        0xBF80'0000, // +0x2c s_nop 0
        0xBE84'0702, // +0x30 s_not_b32 s4, s2
        0xBE80'0380, // +0x34 s_mov_b32 s0, 0 (s_lshr_b32 s0, s18, 31: whether an earlier wave overlaps)
        0x8801'8101, // +0x38 s_or_b32 s1, s1, 1
        0x8105'0405, // +0x3c s_add_i32 s5, s5, s4
        0xD772'000B, // +0x40 v_or3_b32 v11, v12, v11, v14
        0x043A'170C, // +0x44
        0x7E08'0F04, // +0x48 v_cvt_u32_f32 v4, v4
        0xBF06'8000, // +0x4c s_cmp_eq_u32 s0, 0
        0xB981'1019, // +0x50 s_setreg_b32 hwreg(HW_REG_POPS_PACKER, 0, 3), s1
        0x8580'807E, // +0x54 s_cselect_b64 s[0:1], exec, 0
        0x8102'0481, // +0x58 s_add_i32 s2, 1, s4 (src_pops_exiting_wave_id for the 1)
        0x3418'1690, // +0x5c v_lshlrev_b32 v12, 16, v11
        0x3616'08FF, // +0x60 v_and_b32 v11, lit(0x0000ffff), v4
        0x0000'FFFF, // +0x64
        0xBF08'0502, // +0x68 s_cmp_gt_u32 s2, s5
        0x8582'807E, // +0x6c s_cselect_b64 s[2:3], exec, 0
        0xD76F'0004, // +0x70 v_lshl_or_b32 v4, v11, 4, 15
        0x023D'090B, // +0x74
        0x8880'0200, // +0x78 s_or_b64 s[0:1], s[0:1], s[2:3]
        0x87EA'007E, // +0x7c s_and_b64 vcc, exec, s[0:1]
        0xBF87'0004, // +0x80 s_cbranch_vccnz to +0x94 (past squat)
        0xBF8E'FFFF, // +0x84 s_sleep 0xffff
        0x8100'0481, // +0x88 s_add_i32 s0, 1, s4 (src_pops_exiting_wave_id for the 1)
    };
    static const std::vector<Code> table = {
        {.len = 3648, .fnv = 0x9938'8eea'2d4b'5f5f, .from = 0x8c8, .to = 0x8d0, .every_host = true, .words = {0xBF82'015D}},
        {.len = 3648, .fnv = 0x9938'8eea'2d4b'5f5f, .from = 0xc44, .to = 0xcf4, .every_host = true, .words = {0x87FE'4C7E}},
        {.len = 3648, .fnv = 0x9938'8eea'2d4b'5f5f, .from = 0xe40, .to = 0xf8c, .every_host = true, .words = LEAF_GRAIN_FIRST(false)},
        {.len = 3648, .fnv = 0x7d9c'5006'8ad4'8719, .from = 0x8c8, .to = 0x8d0, .every_host = true, .words = {0xBF82'015D}},
        {.len = 3648, .fnv = 0x7d9c'5006'8ad4'8719, .from = 0xc44, .to = 0xcf4, .every_host = true, .words = {0x87FE'4C7E}},
        {.len = 3648, .fnv = 0x7d9c'5006'8ad4'8719, .from = 0xe40, .to = 0xf8c, .every_host = true, .words = LEAF_GRAIN_FIRST(false)},
        {.len = 5824, .fnv = 0x0f51'62cf'23bb'ebc0, .from = 0x1148, .to = 0x1150, .every_host = true, .words = {0xBF82'015D}},
        {.len = 5824, .fnv = 0x0f51'62cf'23bb'ebc0, .from = 0x14c4, .to = 0x1574, .every_host = true, .words = {0x87FE'547E}},
        {.len = 5824, .fnv = 0x0f51'62cf'23bb'ebc0, .from = 0x16c0, .to = 0x180c, .every_host = true, .words = LEAF_GRAIN_FIRST(true)},
        // (Each hunter counts brightness of his sixty four sparks into thirty two heaps. His heaps lay side by side,
        // now same heap of all hunters lies side by side: hunters reach into one basket, not thirty two. Gathering
        // after counting.)
        Code{.len = 2816, .fnv = 0x7ebe'ae6e'3b6b'3fc3, .from = 0x68, .to = 0xa0, .every_host = false,
             .words = {0xD747'0004, 0x020A'0901, 0xD83C'0302, 0x0005'0504, 0xD83C'0100, 0x0005'0504, 0xD83C'0706, 0x0005'0504, 0xD83C'0504, 0x0005'0504, 0xD83C'0B0A, 0x0005'0504, 0xD83C'0908, 0x0005'0504}},
        Code{.len = 2816, .fnv = 0x7ebe'ae6e'3b6b'3fc3, .from = 0xac, .to = 0xbc, .every_host = false,
             .words = {0xD83C'0F0E, 0x0005'0504, 0xD83C'0D0C, 0x0005'0504}},
        Code{.len = 2816, .fnv = 0x7ebe'ae6e'3b6b'3fc3, .from = 0x108, .to = 0x148, .every_host = false,
             .words = {0xD83C'1312, 0x0005'0504, 0xD83C'1110, 0x0005'0504, 0xD83C'1716, 0x0005'0504, 0xD83C'1514, 0x0005'0504, 0xD83C'1B1A, 0x0005'0504, 0xD83C'1918, 0x0005'0504, 0xD83C'1F1E, 0x0005'0504, 0xD83C'1D1C, 0x0005'0504}},
        Code{.len = 2816, .fnv = 0x7ebe'ae6e'3b6b'3fc3, .from = 0x5e0, .to = 0x5e8, .every_host = false,
             .words = {0xD746'000E, 0x0411'110E}},
        Code{.len = 2816, .fnv = 0x7ebe'ae6e'3b6b'3fc3, .from = 0x604, .to = 0x60c, .every_host = false,
             .words = {0xD746'0010, 0x0411'1112}},
        Code{.len = 2816, .fnv = 0x7ebe'ae6e'3b6b'3fc3, .from = 0x644, .to = 0x648, .every_host = false,
             .words = {0xBF8A'0000}},
        Code{.len = 2816, .fnv = 0x7ebe'ae6e'3b6b'3fc3, .from = 0x678, .to = 0x67c, .every_host = false,
             .words = {0x8F00'8201}},
        Code{.len = 2816, .fnv = 0x7ebe'ae6e'3b6b'3fc3, .from = 0x680, .to = 0x688, .every_host = false,
             .words = {0xD746'0012, 0x0001'1120}},
        Code{.len = 2816, .fnv = 0x7ebe'ae6e'3b6b'3fc3, .from = 0x68c, .to = 0x6cc, .every_host = false,
             .words = {0xD8DC'0800, 0x0600'0012, 0xD8DC'1810, 0x0800'0012, 0xD8DC'2820, 0x0A00'0012, 0xD8DC'3830, 0x0C00'0012, 0x4A1C'24FF, 0x0000'0004, 0x4A20'24FF, 0x0000'0044, 0xD8DC'0800, 0x0E00'000E, 0xD8DC'0800, 0x1000'0010}},
        Code{.len = 2816, .fnv = 0x7ebe'ae6e'3b6b'3fc3, .from = 0x898, .to = 0x8a0, .every_host = false,
             .words = {0x4A0E'24FF, 0x0000'0084}},
        Code{.len = 2816, .fnv = 0x7ebe'ae6e'3b6b'3fc3, .from = 0x8bc, .to = 0x8c4, .every_host = false,
             .words = {0xD8DC'0800, 0x0600'0007}},
        Code{.len = 2816, .fnv = 0x7ebe'ae6e'3b6b'3fc3, .from = 0x8e4, .to = 0x8ec, .every_host = false,
             .words = {0x4A14'24FF, 0x0000'00C4}},
        Code{.len = 2816, .fnv = 0x7ebe'ae6e'3b6b'3fc3, .from = 0x92c, .to = 0x934, .every_host = false,
             .words = {0xD8DC'0800, 0x0800'000A}},
        // (Hundred stones laid out by all, then each looks at nine around his own. Twice: farness stones, kind
        // stones. Gathering after second laying out here, after first one in near_depth_table.)
        Code{.len = 2880, .fnv = 0x23e5'bdac'98f9'85c4, .from = 0x6e4, .to = 0x6e8, .every_host = false,
             .words = {0xBF8A'0000}},
        // (Small water box, every hunter fills his own cells, then looks at neighbour cells. Two halves of tribe:
        // first half looked before second had filled. One gathering between, and no other is needed.)
        Code{.len = 832, .fnv = 0x4492'42ab'944e'1252, .from = 0x15c, .to = 0x160, .every_host = false,
             .words = {0xBF8A'0000}},
        // (Box sorter: one hunter sweeps floor, all throw stones on it, one looks and says how much fits, a few pick up,
        // all throw again, all read. Four gatherings, each where all stand together on old cave.)
        Code{.len = 9216, .fnv = 0xcfc3'b924'4efb'234c, .from = 0xa0, .to = 0xa4, .every_host = false, .words = {0xBF8A'0000}},
        Code{.len = 9216, .fnv = 0xcfc3'b924'4efb'234c, .from = 0x1d94, .to = 0x1d98, .every_host = false, .words = {0xBF8A'0000}},
        Code{.len = 9216, .fnv = 0xcfc3'b924'4efb'234c, .from = 0x20f8, .to = 0x20fc, .every_host = false, .words = {0xBF8A'0000}},
        Code{.len = 9216, .fnv = 0xcfc3'b924'4efb'234c, .from = 0x22c0, .to = 0x22c4, .every_host = false, .words = {0xBF8A'0000}},
        // CS_DefragHeap_ComputeRelocations: hunter packs of 128, two old cave herds, LDS.
        //
        // What chant, betwixt `s_barrier`s (LDS step counts in pebbles): 0x000-0x0b0 hunter 0 zeroes LDS[0], [4], [8]
        // and twins six never changing stones to [12]..[32].
        //   0x0b4-0x5e4  the scan. Threads 0..63 (`v_cmpx_gt_u32 64, v0` at 0xcc: console wave 0)
        //                walk the heap's blocks up from the first (LDS[20]) and list the free ones
        //                of two units or more: tag word to LDS[0x2024 + 4n], footer offset to
        //                LDS[0x3024 + 4n], count in LDS[4]. Threads 64..127 (the other lanes, 0x34c:
        //                wave 1) walk down from the last block's footer (LDS[16]) and list the used
        //                ones: tag word to LDS[0x24 + 4n], header offset to LDS[0x1024 + 4n], count
        //                in LDS[0].
        // 0x5e8-0x618 hunter 0 clamps both tallys to trails's capacity (LDS[12]). 0x61c-0x8f4 each hunter t grabs
        // swung boulders t, t + 128,... And squints for room in
        //                the free blocks in list order, claiming it with `ds_cmpst_rtn_b32` on the
        //                free block's word (retried until it holds or the room is gone); a block
        //                that found room takes a slot of the output with `ds_add_rtn_u32` on LDS[8].
        // 0x8f8-0xa68 per hunter: trails's tags scratched home to meat pile. 0xa6c- hunter 0 scratches (LDS[8], 1,
        // 1), tally of drags, to basket of
        //                own (by its shape the arguments of a later dispatch).
        //
        // What two old cave herds of pack chew together thru LDS. In scan: empty paw but never changing stones hunter
        // 0 scratched before head thorn fence. Herd 0 sniffs and scratches LDS[4] and trails at 0x2024 and 0x3024
        // just; herd 1 LDS[0] and trails at 0x24 and 0x1024 just. Behind thorn fence at 0x5e4 they chew together all
        // bones, and code scratched for that: tallys and trails just sniff (0x624-0x6cc, 0x8cc, 0x900-0xa28) except
        // loose boulders's grunt words, that shed skin by sniff side by side-and-put away lone (0x7a4), and LDS[8],
        // by one breath heap on lone (0x898). No finger relies on what other finger of herd grunt earlier, so from
        // 0x5e4 on chant good paw finger at sun time, as each multi-herd chant with LDS tongue turned; marching order
        // in that hunters win loose boulder or throw out nest as crack on old cave (two herds foot race) as on big
        // tribe.
        //
        // Scan limb that hungers for herd of 64, and no exchange betwixt big tribe herds can toss it one: two old
        // cave herds gallop other circle dances for other tallys of rounds, so pack thorn fence in belly either squat
        // for hunters that no moon wander in. But scan serial stalk that old cave just spreads over herd. Each round
        // grabs one behind 64 boulders: finger i stalks i boulders on from round's head (0x15c-0x1d0, circle dance
        // that dusks for finger when `s21 >= v0`) and clutches boulder i, or -1 one time stalk dances meat pile's
        // dusk (0x154, 0x1c8); fingers whose boulder qualifies (0x214-0x234) grab trail nests LDS[4] + `v_mbcnt`
        // (0x24c-0x26c) and put away as nest down hill capacity
        // (0x274-0x288); lane 63 adds `s_bcnt1_i32_b64` of them to LDS[4] (0x2b4-0x2c4) and, if
        // It clutched boulder, trail no fat and meat pile not at dusk, steps to boulder 64 (0x2d8-0x31c), that
        // `v_readlane_b32 ..., 63` hands one behind round as head (0x32c-0x348). So boulder n of stalk finger n % 64
        // of round n / 64, trail nest tally of qualifying boulders before it, and stalk trots on, round by round, to
        // meat pile's dusk or to head round's dusk at that tally pawed at capacity (boulders that qualify past
        // capacity counted and not stored; clamp at 0x5e8 grabs tally home). Herd 1's scan (0x34c-0x5d8) same
        // downwards with `v0 - 64` for finger, signed sniff side by side against head boulder (0x3f4, 0x468, 0x578)
        // and "used" (0x4b8) for trial.
        //
        // Replacement that stalk, done one time by one finger for each old cave herd (hunter 0 for herd 0, hunter 64
        // for herd 1; all other hunters skip it): same boulders's tags hauled (each one time, where old cave's
        // fingers haul it up to 64 sun times over) and no other four pebble of meat pile, same grunt words to same
        // LDS four pebbles, same final tallys. It hoards old cave's rounds (inner circle dance of 64, outer one), so
        // no circle dance gallops more many moons than old cave's. It no cross-finger grunt, and it itself valid old
        // cave code with same catch. Pockets: it scratches v5..v12 and s2, s3, that code behind 0x5dc lays before
        // looking (old cave's scan walks off v2, v5..v11, v14, v15 and s2..s7, s14, s18..s25 at tail of as sand
        // drawing too); it sniffs v0, v4, v24, v25 and meat pile's totem (s8..s11) and touches no other pocket.
        //
        // Checked out of cave tongue turner by interpreting both codes, old cave's in herds of 64 and replacement
        // finger at sun time, on well-formed and on arbitrary meat piles: LDS behind scan and meat pile four pebbles
        // sniff identical, and so chant's final throw outs wherever marching order of one breaths fixed. Chant
        // 02384a60fda6f2d0 (head 16 hex digits of container's BLAKE3).
        Code{
            .len = 2880,
            .fnv = 0xbb0a'7864'd480'5479,
            .from = 0xcc,
            .to = 0x5dc,
            .every_host = false,
            .words = defrag_scan(),
        },
        // same chant in other moult, 22338086ea4c5364: 2880 pebbles too, and out of cave 0xcc..0x5dc grunt grunt
        // words those of 02384a60fda6f2d0 but for payloads of two `v_nop`s at 0x0 and 0xc. In belly, compiler ordered
        // independent grunts else: drags at 0x130/0x138, 0x208/0x20c and 0x3d4/0x3d8 swapped, operands of `s_and_b64`
        // at 0x230 commuted. So what replacement sniffs (v0, v4, v24, v25, s8..s11, lay before 0xcc) and what code
        // behind 0x5dc sniffs of it same.
        Code{
            .len = 2880,
            .fnv = 0xd18d'1f34'9527'02ae,
            .from = 0xcc,
            .to = 0x5dc,
            .every_host = false,
            .words = defrag_scan(),
        },
        // CalcChunkOffsets (tessellation's counting magic dance): net great throw bone note it scratches.
        //
        // Net great throw of old cave one dimension. Indirect hand print single net gift of 12 pebbles (big beast's
        // totem at 0x1424794E8), direct shout each moon (x, 1, 1) (`gctx_dispatch_mesh` 0x14555E640), and old cave's
        // net chants sniff pack's x lone: bone note means x packs whatever two and three four pebbles clutch. On big
        // tribe same 12 pebbles three tallys of `DispatchMesh`, and great throw gallops x * y * z packs. Big tribe
        // sniffs bone note itself, so rule "x groups" can hoarded just where bone note scratched. Each carver of net
        // bone notes put aways (x, 1, 1) (batch cull's InitArgs; sunrise meat pile's old habits, big beast's never
        // changing stone at 0x14615D5E0) but this chant: at 0x24c it put aways v[4:7] = (packs of three lump
        // bignesses summed at 0x224, 0, 0, 0), bone note `pass_meshlet_tess_draw_groups_q` 0x14325B330 executes, that
        // on big tribe great throw of x * 0 * 0 packs: each tessellated paint stroke hollow.
        //
        // Replacement put aways (x, 1, 1, 0): two drags of 0 into v5 and v6 at 0x1c4 and 0x1c8 become drags of 1.
        // Empty paw sniffs v5 or v6 betwixt them and put away at 0x24c (put aways at 0x230-0x240 grab v[14:17],
        // v[0:3] and v[10:13]), and v7, bone note's fourth four pebble, stays 0. On old cave code as valid and paint
        // strokes same. Chant 792af18f4ca4c474 (head 16 hex digits of container's BLAKE3).
        Code{
            .len = 768,
            .fnv = 0x89a2'528d'b866'59d0,
            .from = 0x1c4,
            .to = 0x1cc,
            .every_host = true,
            .words = {
                0x7E0A'0281, // 1c4 v_mov_b32 v5, 1
                0x7E0C'0281, // 1c8 v_mov_b32 v6, 1
            },
        },
        // PS_PedTexturedCutOutTint_Zero, ten moults: old cave's lowering of rasterizer-ordered window holes
        // (primitive-ordered dot shading). Their tongue step grunt word SPI_SHADER_PGM_RSRC2_PS (tongue step data
        // +0x128) LOAD_COLLISION_WAVEID (seed 25) lay, just ten of big beast's dot chants with it, so hardware hauls
        // collision herd id into s18, pocket behind man pockets. Stretch (`POPS_NOTHING_TO_WAIT_FOR`, at 0x2d3c in
        // moults of 12,544 pebbles of code and at 0x2f94 in those of 13,120; same grunt words in all ten) decodes it:
        // seeds 28-29 packer, scratched to HW_REG_POPS_PACKER (+0x50); seeds 0-9 herd's own id; seeds 16-25 newest
        // earlier herd that covers dot of this one; seed 31 if so that rock one. With seed 31 sweep, s[0:1] = EXEC
        // (+0x54) and path fork at +0x80 skips squat; else, if no newest overlapped herd old news trotted, herd
        // sleeps at +0x84 and sniffs src_pops_exiting_wave_id (operand 239) till it. At tail of stretch chant sniffs
        // and scratches three UAVs at dot (cave walls of stone table at 0x1de0, 0x1e00, 0x1e60: hauls with glc dlc,
        // put aways with glc) and hurls MSG_ORDERED_PS_DONE.
        //
        // The host has neither value, and the translator refuses both. The replacement decodes
        // Collision herd id 1 (herd 1, packer 0, empty paw overlapping: seed 31 sweep) and sniffs 1 for exiting herd.
        // For herd that empty paw to squat for, that big-beast own deer path: s[0:1] = EXEC, path fork skips squat.
        // What differs just in berrys empty paw sniffs at tail of stretch: s1, s2, s4, s5, SCC and packer's patch
        // (s[0:1], s[4:5] and VCC scratched good paw behind it, s[2:3] before any sniff on either way on, fall-thru
        // and path fork to dusk of slice). Exiting id 1 and not 0 so that circle dance, if it entered, walk off
        // behind one round (1 + !1 = 0xffffffff up hill s5 = 0 + !1); with 0 it no moon walk off.
        //
        // Each herd so gallops slice in one breath, with no squat of own: ordering old cave's squat tosses wanders in
        // from three UAVs declared rasterizer ordered (`by_hash::ORDERED_VIEWS`), under that big tribe marching
        // orders accesses of overlapping fragments at one dot in primitive marching order. Chant 8c5ae9ea0f2158eb
        // (head 16 hex digits of container's BLAKE3).
        Code{
            .len = 12544,
            .fnv = 0xc0b5'fee4'8189'eac6,
            .from = 0x2d3c,
            .to = 0x2dc8,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // same, a76619e2dcb45652.
        Code{
            .len = 12544,
            .fnv = 0x0d3d'a701'c314'2bfc,
            .from = 0x2d3c,
            .to = 0x2dc8,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // same, aafcf40b30b9df18.
        Code{
            .len = 12544,
            .fnv = 0x9dae'2159'b3ba'f2da,
            .from = 0x2d3c,
            .to = 0x2dc8,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // same, c1dacd75698a5db8.
        Code{
            .len = 12544,
            .fnv = 0x360c'f888'fda3'ba53,
            .from = 0x2d3c,
            .to = 0x2dc8,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // same, c94ff21793ffd81e.
        Code{
            .len = 12544,
            .fnv = 0xb9e3'5213'7512'6957,
            .from = 0x2d3c,
            .to = 0x2dc8,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // same, f0296ce9fbe481cb.
        Code{
            .len = 12544,
            .fnv = 0x6e52'c079'642e'05b6,
            .from = 0x2d3c,
            .to = 0x2dc8,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // same, 09cee52e3ebbdf51.
        Code{
            .len = 13120,
            .fnv = 0xafe8'a8de'c021'bf16,
            .from = 0x2f94,
            .to = 0x3020,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // same, 1b1bee1ab00a82b5.
        Code{
            .len = 13120,
            .fnv = 0x666d'e27d'4f9d'bbb1,
            .from = 0x2f94,
            .to = 0x3020,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // same, 5ac9e7769a54e90c.
        Code{
            .len = 13120,
            .fnv = 0x05f9'7ee1'33cf'94b3,
            .from = 0x2f94,
            .to = 0x3020,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // same, bb3f113d13bd2788.
        Code{
            .len = 13120,
            .fnv = 0x3865'f318'9dcb'baa7,
            .from = 0x2f94,
            .to = 0x3020,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // PS_VoxelizeVisiblity: v56 park for lone numbers, fingers 0-4 (`v_writelane_b32` /
        // `v_readlane_b32`, and no other instruction names v56). The lane mask s[34:35] is parked
        // In fingers 3 and 4 at 0xa18/0xa38 and grabbed home at 0xe44/0xe4c; later, in boulder 0x2dac-0x31f0, that
        // just fall-thru enters and walks off (no path fork from out of cave lands in 0x2dfc-0x3188 and empty paw in
        // belly walks off it), s59 lone parked in finger 3 (0x2df8) and grabbed home (0x3184). Where two ways meet at
        // tail of that boulder (0x3378), tongue turner clutches finger 3 as paw print on one cliff and opaque lone
        // number on other, and spits at chant at 0x1020 ("an opaque lane mask"), though empty paw sniffs finger 3
        // behind 0x3184 (just later sniff of v56 finger 0, at 0x3c6c, and no path fork trots home to
        // 0xe44).
        //
        // Replacement parks s59 in finger 5, that no grunt of chant scratches or
        // reads: the lane operand of the `v_writelane_b32` at 0x2df8 (its second word, 0x2dfc) and
        // Of `v_readlane_b32` at 0x3184 (0x3188). Scratch dominates sniff and empty paw betwixt scratches finger 5,
        // so s59 wanders in home same, and finger 3 hoards paw print's low grunt word, that empty paw sniffs either.
        // On old cave code as valid and same. Stretch each grunt word from 0x2df8 to 0x3188 (full belly grunts, from
        // `v_writelane_b32` to the `v_readlane_b32`), the title's but those two.
        // Chant 405bfb31f54125ae (head 16 hex digits of container's BLAKE3).
        Code{
            .len = 17024,
            .fnv = 0xa936'ffd2'ae90'59be,
            .from = 0x2df8,
            .to = 0x318c,
            .every_host = true,
            .words = {
                    0xD761'0038, // 2df8 v_writelane_b32 v56, s59 (the lane in the next word)
                    0x0001'0A3B, // 2dfc the lane of v_writelane_b32 v56, s59 at 0x2df8: 5 (3 in the title's code)
                    0xF408'1504, // 2e00 s_load_dwordx4 s[84:87], s[8:9], 0x000060
                    0xFA00'0060, // 2e04
                    0x812E'FF68, // 2e08 s_add_i32 s46, s104, lit(0x00000850)
                    0x0000'0850, // 2e0c
                    0xBE80'045E, // 2e10 s_mov_b64 s[0:1], s[94:95]
                    0xBF8C'C07F, // 2e14 s_waitcnt lgkmcnt(0)
                    0xF430'052A, // 2e18 s_buffer_load_dwordx16 s[20:35], s[84:87], s31
                    0x3E00'0000, // 2e1c
                    0xF430'0C2A, // 2e20 s_buffer_load_dwordx16 s[48:63], s[84:87], s92
                    0xB800'0000, // 2e24
                    0xBF8C'C07F, // 2e28 s_waitcnt lgkmcnt(0)
                    0x7E10'0218, // 2e2c v_mov_b32 v8, s24
                    0x0210'1014, // 2e30 v_cndmask_b32 v8, s20, v8, vcc
                    0xD501'0008, // 2e34 v_cndmask_b32 v8, v8, s28, s[2:3]
                    0x0008'3908, // 2e38
                    0xD501'0008, // 2e3c v_cndmask_b32 v8, v8, s32, s[4:5]
                    0x0010'4108, // 2e40
                    0xD501'0008, // 2e44 v_cndmask_b32 v8, v8, s48, s[6:7]
                    0x0018'6108, // 2e48
                    0xF430'092A, // 2e4c s_buffer_load_dwordx16 s[36:51], s[84:87], s46
                    0x5C00'0000, // 2e50
                    0xD501'0008, // 2e54 v_cndmask_b32 v8, v8, s52, s[18:19]
                    0x0048'6908, // 2e58
                    0xD501'0008, // 2e5c v_cndmask_b32 v8, v8, s56, s[12:13]
                    0x0030'7108, // 2e60
                    0xD501'0008, // 2e64 v_cndmask_b32 v8, v8, s60, s[16:17]
                    0x0040'7908, // 2e68
                    0xF430'0D2A, // 2e6c s_buffer_load_dwordx16 s[52:67], s[84:87], s88
                    0xB000'0000, // 2e70
                    0xBF8C'C07F, // 2e74 s_waitcnt lgkmcnt(0)
                    0xBEC2'047E, // 2e78 s_mov_b64 s[66:67], exec
                    0x3412'1084, // 2e7c v_lshlrev_b32 v9, 4, v8
                    0x7E10'0238, // 2e80 v_mov_b32 v8, s56
                    0x0210'1034, // 2e84 v_cndmask_b32 v8, s52, v8, vcc
                    0xD501'0008, // 2e88 v_cndmask_b32 v8, v8, s60, s[2:3]
                    0x0008'7908, // 2e8c
                    0xD501'0008, // 2e90 v_cndmask_b32 v8, v8, s64, s[4:5]
                    0x0010'8108, // 2e94
                    0xBEC0'047E, // 2e98 s_mov_b64 s[64:65], exec
                    0xD501'0008, // 2e9c v_cndmask_b32 v8, v8, s36, s[6:7]
                    0x0018'4908, // 2ea0
                    0xD501'0008, // 2ea4 v_cndmask_b32 v8, v8, s40, s[18:19]
                    0x0048'5108, // 2ea8
                    0xD501'0008, // 2eac v_cndmask_b32 v8, v8, s44, s[12:13]
                    0x0030'5908, // 2eb0
                    0xD501'0008, // 2eb4 v_cndmask_b32 v8, v8, s48, s[16:17]
                    0x0040'6108, // 2eb8
                    0x341C'1085, // 2ebc v_lshlrev_b32 v14, 5, v8
                    0x7E28'0509, // 2ec0 v_readfirstlane_b32 s20, v9
                    0x7DA4'1214, // 2ec4 v_cmpx_eq_u32 exec, s20, v9
                    0xBEC4'047E, // 2ec8 s_mov_b64 s[68:69], exec
                    0xBEC6'047E, // 2ecc s_mov_b64 s[70:71], exec
                    0x7E30'050E, // 2ed0 v_readfirstlane_b32 s24, v14
                    0x7DA4'1C18, // 2ed4 v_cmpx_eq_u32 exec, s24, v14
                    0xF408'0F07, // 2ed8 s_load_dwordx4 s[60:63], s[14:15], s20
                    0x2800'0000, // 2edc
                    0xF40C'0D31, // 2ee0 s_load_dwordx8 s[52:59], s[98:99], s24
                    0x3000'0000, // 2ee4
                    0xBF8C'C07F, // 2ee8 s_waitcnt lgkmcnt(0)
                    0xBF80'0000, // 2eec s_nop 0x0000
                    0xBF80'0000, // 2ef0 s_nop 0x0000
                    0xF080'010A, // 2ef4 image_sample v8, [v28,v29], s[52:59], s[60:63] dim:SQ_RSRC_IMG_2D
                    0x01ED'081C, // 2ef8
                    0x0000'001D, // 2efc
                    0xBEC6'3A46, // 2f00 s_andn2_wrexec_b64 s[70:71], s[70:71]
                    0xBF89'FFF2, // 2f04 s_cbranch_execnz label_2ED0
                    0xBEFE'0444, // 2f08 s_mov_b64 exec, s[68:69]
                    0xBEC2'3A42, // 2f0c s_andn2_wrexec_b64 s[66:67], s[66:67]
                    0xBF89'FFEB, // 2f10 s_cbranch_execnz label_2EC0
                    0xBEFE'0440, // 2f14 s_mov_b64 exec, s[64:65]
                    0xF430'112A, // 2f18 s_buffer_load_dwordx16 s[68:83], s[84:87], s88
                    0xB000'0000, // 2f1c
                    0x7E12'0219, // 2f20 v_mov_b32 v9, s25
                    0xF430'0D2A, // 2f24 s_buffer_load_dwordx16 s[52:67], s[84:87], s92
                    0xB800'0000, // 2f28
                    0xBE98'047E, // 2f2c s_mov_b64 s[24:25], exec
                    0x0212'1215, // 2f30 v_cndmask_b32 v9, s21, v9, vcc
                    0xBE94'047E, // 2f34 s_mov_b64 s[20:21], exec
                    0xD501'0009, // 2f38 v_cndmask_b32 v9, v9, s29, s[2:3]
                    0x0008'3B09, // 2f3c
                    0xD501'0009, // 2f40 v_cndmask_b32 v9, v9, s33, s[4:5]
                    0x0010'4309, // 2f44
                    0xBF8C'C07F, // 2f48 s_waitcnt lgkmcnt(0)
                    0x7E1C'0249, // 2f4c v_mov_b32 v14, s73
                    0xD501'0009, // 2f50 v_cndmask_b32 v9, v9, s53, s[6:7]
                    0x0018'6B09, // 2f54
                    0x021C'1C45, // 2f58 v_cndmask_b32 v14, s69, v14, vcc
                    0xD501'0009, // 2f5c v_cndmask_b32 v9, v9, s57, s[18:19]
                    0x0048'7309, // 2f60
                    0xD501'000E, // 2f64 v_cndmask_b32 v14, v14, s77, s[2:3]
                    0x0008'9B0E, // 2f68
                    0xD501'0009, // 2f6c v_cndmask_b32 v9, v9, s61, s[12:13]
                    0x0030'7B09, // 2f70
                    0xD501'000E, // 2f74 v_cndmask_b32 v14, v14, s81, s[4:5]
                    0x0010'A30E, // 2f78
                    0xD501'0009, // 2f7c v_cndmask_b32 v9, v9, s65, s[16:17]
                    0x0040'8309, // 2f80
                    0xD501'000E, // 2f84 v_cndmask_b32 v14, v14, s37, s[6:7]
                    0x0018'4B0E, // 2f88
                    0xD501'000E, // 2f8c v_cndmask_b32 v14, v14, s41, s[18:19]
                    0x0048'530E, // 2f90
                    0xD501'000E, // 2f94 v_cndmask_b32 v14, v14, s45, s[12:13]
                    0x0030'5B0E, // 2f98
                    0xD501'000F, // 2f9c v_cndmask_b32 v15, v14, s49, s[16:17]
                    0x0040'630E, // 2fa0
                    0x341C'1284, // 2fa4 v_lshlrev_b32 v14, 4, v9
                    0x341E'1E85, // 2fa8 v_lshlrev_b32 v15, 5, v15
                    0xBF80'0000, // 2fac s_nop 0x0000
                    0x7E38'050E, // 2fb0 v_readfirstlane_b32 s28, v14
                    0x7DA4'1C1C, // 2fb4 v_cmpx_eq_u32 exec, s28, v14
                    0xF408'0F07, // 2fb8 s_load_dwordx4 s[60:63], s[14:15], s28
                    0x3800'0000, // 2fbc
                    0xBE9C'047E, // 2fc0 s_mov_b64 s[28:29], exec
                    0xBEA0'047E, // 2fc4 s_mov_b64 s[32:33], exec
                    0x7E48'050F, // 2fc8 v_readfirstlane_b32 s36, v15
                    0x7DA4'1E24, // 2fcc v_cmpx_eq_u32 exec, s36, v15
                    0xF40C'0D31, // 2fd0 s_load_dwordx8 s[52:59], s[98:99], s36
                    0x4800'0000, // 2fd4
                    0xBF8C'C07F, // 2fd8 s_waitcnt lgkmcnt(0)
                    0xBF80'0000, // 2fdc s_nop 0x0000
                    0xBF80'0000, // 2fe0 s_nop 0x0000
                    0xBF80'0000, // 2fe4 s_nop 0x0000
                    0xF080'010A, // 2fe8 image_sample v9, [v26,v27], s[52:59], s[60:63] dim:SQ_RSRC_IMG_2D
                    0x01ED'091A, // 2fec
                    0x0000'001B, // 2ff0
                    0xBEA0'3A20, // 2ff4 s_andn2_wrexec_b64 s[32:33], s[32:33]
                    0xBF89'FFF3, // 2ff8 s_cbranch_execnz label_2FC8
                    0xBF80'0000, // 2ffc s_nop 0x0000
                    0xBEFE'041C, // 3000 s_mov_b64 exec, s[28:29]
                    0xBE98'3A18, // 3004 s_andn2_wrexec_b64 s[24:25], s[24:25]
                    0xBF89'FFE9, // 3008 s_cbranch_execnz label_2FB0
                    0xBEFE'0414, // 300c s_mov_b64 exec, s[20:21]
                    0xF430'112A, // 3010 s_buffer_load_dwordx16 s[68:83], s[84:87], s88
                    0xB000'0000, // 3014
                    0x7E1C'021A, // 3018 v_mov_b32 v14, s26
                    0xF430'0D2A, // 301c s_buffer_load_dwordx16 s[52:67], s[84:87], s92
                    0xB800'0000, // 3020
                    0xBE94'047E, // 3024 s_mov_b64 s[20:21], exec
                    0xBE98'047E, // 3028 s_mov_b64 s[24:25], exec
                    0x021C'1C16, // 302c v_cndmask_b32 v14, s22, v14, vcc
                    0xD501'000E, // 3030 v_cndmask_b32 v14, v14, s30, s[2:3]
                    0x0008'3D0E, // 3034
                    0xD501'000E, // 3038 v_cndmask_b32 v14, v14, s34, s[4:5]
                    0x0010'450E, // 303c
                    0xBF8C'C07F, // 3040 s_waitcnt lgkmcnt(0)
                    0x7E1E'024A, // 3044 v_mov_b32 v15, s74
                    0xD501'000E, // 3048 v_cndmask_b32 v14, v14, s54, s[6:7]
                    0x0018'6D0E, // 304c
                    0x021E'1E46, // 3050 v_cndmask_b32 v15, s70, v15, vcc
                    0xD501'000E, // 3054 v_cndmask_b32 v14, v14, s58, s[18:19]
                    0x0048'750E, // 3058
                    0xD501'000F, // 305c v_cndmask_b32 v15, v15, s78, s[2:3]
                    0x0008'9D0F, // 3060
                    0xD501'000E, // 3064 v_cndmask_b32 v14, v14, s62, s[12:13]
                    0x0030'7D0E, // 3068
                    0xD501'000F, // 306c v_cndmask_b32 v15, v15, s82, s[4:5]
                    0x0010'A50F, // 3070
                    0xD501'000E, // 3074 v_cndmask_b32 v14, v14, s66, s[16:17]
                    0x0040'850E, // 3078
                    0xD501'000F, // 307c v_cndmask_b32 v15, v15, s38, s[6:7]
                    0x0018'4D0F, // 3080
                    0xD501'000F, // 3084 v_cndmask_b32 v15, v15, s42, s[18:19]
                    0x0048'550F, // 3088
                    0xD501'000F, // 308c v_cndmask_b32 v15, v15, s46, s[12:13]
                    0x0030'5D0F, // 3090
                    0xD501'0010, // 3094 v_cndmask_b32 v16, v15, s50, s[16:17]
                    0x0040'650F, // 3098
                    0x341E'1C84, // 309c v_lshlrev_b32 v15, 4, v14
                    0x3420'2085, // 30a0 v_lshlrev_b32 v16, 5, v16
                    0xBF80'0000, // 30a4 s_nop 0x0000
                    0x7E2C'050F, // 30a8 v_readfirstlane_b32 s22, v15
                    0x7DA4'1E16, // 30ac v_cmpx_eq_u32 exec, s22, v15
                    0xF408'1707, // 30b0 s_load_dwordx4 s[92:95], s[14:15], s22
                    0x2C00'0000, // 30b4
                    0xBE9C'047E, // 30b8 s_mov_b64 s[28:29], exec
                    0xBEA0'047E, // 30bc s_mov_b64 s[32:33], exec
                    0x7E2C'0510, // 30c0 v_readfirstlane_b32 s22, v16
                    0x7DA4'2016, // 30c4 v_cmpx_eq_u32 exec, s22, v16
                    0xF40C'1531, // 30c8 s_load_dwordx8 s[84:91], s[98:99], s22
                    0x2C00'0000, // 30cc
                    0xBF8C'C07F, // 30d0 s_waitcnt lgkmcnt(0)
                    0xBF80'0000, // 30d4 s_nop 0x0000
                    0xBF80'0000, // 30d8 s_nop 0x0000
                    0xBF80'0000, // 30dc s_nop 0x0000
                    0xF080'0108, // 30e0 image_sample v14, v[12:13], s[84:91], s[92:95] dim:SQ_RSRC_IMG_2D
                    0x02F5'0E0C, // 30e4
                    0xBEA0'3A20, // 30e8 s_andn2_wrexec_b64 s[32:33], s[32:33]
                    0xBF89'FFF4, // 30ec s_cbranch_execnz label_30C0
                    0xBEFE'041C, // 30f0 s_mov_b64 exec, s[28:29]
                    0xBE98'3A18, // 30f4 s_andn2_wrexec_b64 s[24:25], s[24:25]
                    0xBF89'FFEB, // 30f8 s_cbranch_execnz label_30A8
                    0xBEFE'0414, // 30fc s_mov_b64 exec, s[20:21]
                    0x7E18'021B, // 3100 v_mov_b32 v12, s27
                    0x7E1A'024B, // 3104 v_mov_b32 v13, s75
                    0xBEDE'0400, // 3108 s_mov_b64 s[94:95], s[0:1]
                    0x0218'1817, // 310c v_cndmask_b32 v12, s23, v12, vcc
                    0x021A'1A47, // 3110 v_cndmask_b32 v13, s71, v13, vcc
                    0xD501'000C, // 3114 v_cndmask_b32 v12, v12, s31, s[2:3]
                    0x0008'3F0C, // 3118
                    0xD501'000D, // 311c v_cndmask_b32 v13, v13, s79, s[2:3]
                    0x0008'9F0D, // 3120
                    0xBE82'047E, // 3124 s_mov_b64 s[2:3], exec
                    0xD501'000C, // 3128 v_cndmask_b32 v12, v12, s35, s[4:5]
                    0x0010'470C, // 312c
                    0xD501'000D, // 3130 v_cndmask_b32 v13, v13, s83, s[4:5]
                    0x0010'A70D, // 3134
                    0xD501'000C, // 3138 v_cndmask_b32 v12, v12, s55, s[6:7]
                    0x0018'6F0C, // 313c
                    0xD501'000D, // 3140 v_cndmask_b32 v13, v13, s39, s[6:7]
                    0x0018'4F0D, // 3144
                    0xD501'000C, // 3148 v_cndmask_b32 v12, v12, s59, s[18:19]
                    0x0048'770C, // 314c
                    0xD501'000D, // 3150 v_cndmask_b32 v13, v13, s43, s[18:19]
                    0x0048'570D, // 3154
                    0xD501'000C, // 3158 v_cndmask_b32 v12, v12, s63, s[12:13]
                    0x0030'7F0C, // 315c
                    0xD501'000D, // 3160 v_cndmask_b32 v13, v13, s47, s[12:13]
                    0x0030'5F0D, // 3164
                    0xBE8C'047E, // 3168 s_mov_b64 s[12:13], exec
                    0xD501'000C, // 316c v_cndmask_b32 v12, v12, s67, s[16:17]
                    0x0040'870C, // 3170
                    0xD501'000F, // 3174 v_cndmask_b32 v15, v13, s51, s[16:17]
                    0x0040'670D, // 3178
                    0x341A'1884, // 317c v_lshlrev_b32 v13, 4, v12
                    0x341E'1E85, // 3180 v_lshlrev_b32 v15, 5, v15
                    0xD760'003B, // 3184 v_readlane_b32 s59, v56, 5 (3 in the title's code)
                    0x0001'0B38, // 3188
            },
        },
        // CS_TV_Tiled (transmission volumetrics for water): thread groups of 8x8, one console
        // Herd; v0, v1 hunter's x and y in mosaic piece. Fingers grabbed out of EXEC on way in (out of cave cave wall
        // at 0x94; dry dots at 0x128, by trial of two gathers at 0x118 with s6, that put away empty paw; and at 0x1f0
        // fingers whose four texels picked at 0x130-0x148 all empty paw, that stored their old habits at 0x1d4-0x1e4)
        // no moon drop home but for herd sums of 0x570-0x6f0, that touch no LDS; each of those `s_cbranch_execz`
        // trots to `s_endpgm` at 0x3834. So
        // from 0x1f0 (`s_andn2_b64 exec`) EXEC holds the tile's water lanes, or a part of them, at
        // Each LDS access down hill. Mosaic piece's chewed together grunt words: at 0x21c-0x238 hunter 0 lone
        // (`v_or_b32 v19, v1, v0`, `v_cmpx_eq_u32 exec, 0, v19` at 0x224, EXEC put back from
        // S[10:11] at 0x238) scratches LDS[0] = 0 and LDS[4] = -1 (`ds_write2_b32` at 0x230): identities of
        // `ds_max_u32` into LDS[0] at 0x440 and `ds_min_u32` into LDS[4] at
        // 0x408, whose values are the f16 of a depth over the lane's y and x bytes (0x39c,
        // 0x3ec-0x3fc, 0x434-0x43c). `ds_read2_b32` at 0x4c4 sniffs both grunt words home, and 0x4fc-0x530 pick max
        // finger and min finger by those coordinate pebbles. Empty paw else in chant touches LDS.
        //
        // When hunter 0 of mosaic piece dry dot and other fingers wet, empty paw scratches two grunt words: min, max
        // and two fingers picked from them wander in from whatever cave clutched, that on big tribe undefined (pack's
        // chewed together cave dawns with no berry).
        // replacement is the `v_cmpx` at 0x224, so that every water lane writes the same two
        // Never changing stones to same two four pebbles: big beast's initial berrys in each mosaic piece that trots
        // on to swing them, since EXEC at 0x408, 0x440 and 0x4c4 limb of EXEC at 0x230. Empty paw betwixt 0x224 and
        // 0x238 sniffs EXEC but put away, v19 and v20 scratched one more sun at 0x24c and 0x254 before any sniff, and
        // `v_cmpx` scratches no other pocket. Where hunter 0 wet grunt words snatch berrys they snatched before. On
        // old cave code as valid and tosses same grunt words. Chant 5dc3b25986622949 (head 16 hex digits of
        // container's BLAKE3).
        Code{
            .len = 14528,
            .fnv = 0xdd96'a4a9'16a1'62b7,
            .from = 0x224,
            .to = 0x228,
            .every_host = true,
            .words = {
                0xBF80'0000, // 224 s_nop 0 (v_cmpx_eq_u32 exec, 0, v19 in the title's code)
            },
        },
        // TV_Tiled_LocalLights 6f225b641c5b0708: same mosaic piece and same grunt words as CS_TV_Tiled
        // 5dc3b25986622949 up hill. EXEC clutches wet fingers from 0x200
        // (`s_andn2_b64 exec`; the lanes taken out on the way in are put back only for the wave
        // Sums of 0x580-0x700, that touch no LDS, and their `s_cbranch_execz` trot to
        // `s_endpgm` at 0x5794); thread 0 alone (`v_cmpx_eq_u32 exec, 0, v19` at 0x238, EXEC put
        // Home at 0x24c) scratches LDS[0] = 0 and LDS[4] = -1 (0x244); `ds_min_u32` at 0x41c, `ds_max_u32` at 0x454,
        // `ds_read2_b32` at 0x4e4, fingers picked by coordinate pebbles
        // from 0x520. The replacement is the `v_cmpx` at 0x238, for the same reason; v19 and v20
        // Scratched one more sun at 0x260 and 0x268.
        Code{
            .len = 22592,
            .fnv = 0x8ea4'3934'218a'8a8f,
            .from = 0x238,
            .to = 0x23c,
            .every_host = true,
            .words = {
                0xBF80'0000, // 238 s_nop 0 (v_cmpx_eq_u32 exec, 0, v19 in the title's code)
            },
        },
        // TV_Tiled_LocalLights 6f225b641c5b0708 one more sun (two stretch of same code): circle dance over glow seeds
        // of one grunt word, 0x3038-0x48bc, in belly circle dance over grunt words 0x2f50-0x48c4 (whole_table). On
        // carving s0 grunt word's seeds in stretch (0x301c: exchanged head-finger sniff at 0x3018 ANDed with herd OR
        // at 0x2fe4), and compiler
        // carries the bits still to visit through a VGPR: `v_mov_b32 v105, s0` (0x3030) or
        // `v_mov_b32 v105, s6` (0x3038, s6 = s89 ^ s88 from 0x48b4) and back with
        // `v_readfirstlane_b32 s88, v105` (0x3040). The loop ends when one bit is left
        // (`s_cmp_eq_u32 s88, s89`, 0x48b8; s89 = 1 << ff1(s88), 0x3048-0x3050), after at most 32
        // Rounds. EXEC at 0x3030 and 0x3038 fingers of valley at 0x2ea4 (empty paw grabbed out till 0x3058; 0x48b0
        // drops home EXEC of 0x3044), no moon hollow that rock, so old cave's s88 s0, next sun s6: lone numbers of
        // herd. On big tribe of 32-finger herds sniff at 0x3040 stands where not each finger gallops and big tribe
        // herd's own head finger; big tribe herd with no finger of valley (other one them, or valley's fingers skip
        // at 0x3028 when s0 0 as others trot round) sniffs hunter whose v105 v_movs no moon scratched. s88 next sun
        // no moon sheds skin, and if no that stale tally one seed lay circle dance no dusk.
        // The replacement moves the scalar itself: s_mov_b32 s88, s0 and s88, s6 in place of the
        // two v_movs, and no read at 0x3040. v105 is written again at 0x3054 under the same EXEC
        // Before any other sniff (0x3058; 0x4880 on), so no finger's v105 sheds skin for any bone that sniffs it. On
        // old cave code tosses same s88.
        Code{
            .len = 22592,
            .fnv = 0x8ea4'3934'218a'8a8f,
            .from = 0x3030,
            .to = 0x3044,
            .every_host = false,
            .words = {
                0xBED8'0300, // 3030 s_mov_b32 s88, s0 (v_mov_b32 v105, s0 in the title's code)
                0xBF82'0002, // 3034 s_branch 2 (to 0x3040, as in the title's code)
                0xBED8'0306, // 3038 s_mov_b32 s88, s6 (v_mov_b32 v105, s6)
                // 303c s_nop 0; 3040 s_nop 0 (v_readfirstlane_b32 s88, v105)
            },
        },
        // CS_TransmissionVolumetrics 6871d6e4b3ac9a10, transmission volumetrics for wet gallop over full belly half
        // hide-bigness cave wall (8x8 packs, one old cave herd, pack ids x and y from s7 and s8), where CS_TV_Tiled
        // 5dc3b25986622949 gallops over mosaic piece trail: big beast great throws it directly at ceil(W/8) x
        // ceil(H/8) of half hide-bigness cave wall (140x79 at paint bigness of 2227x1252). Each finger gathers two
        // farnesses at 0xc0 and 0xc8: stone table +0x160 (wet farness) and +0x100 (1x1 fallback hide painting in
        // gallops squinted at). At 0x100 fingers whose head gather all empty paw path fork to 0x108; of them those
        // whose two all empty paw too put away their old habits at 0x178-0x180 and walk off, rest gallop head twin of
        // belly (0x194 to 0x587c); other fingers, those with wet,
        // run the second copy (from 0x5880, EXEC from `s_andn2_b64 exec, s[80:81]`). The two
        // Twins same code. Each wakes as CS_TV_Tiled's mosaic piece: hunter 0 lone
        // (`v_or_b32 v20, v1, v0`, `v_cmpx_eq_u32 exec, 0, v20`, EXEC put back from s[14:15]
        // Behind put away) scratches LDS[0] = 0 and LDS[4] = -1 (`ds_write2_b32`, 0x1cc and 0x58c4), identities of
        // `ds_min_u32` into LDS[4] (0x3c0, 0x5ac0) and `ds_max_u32` into LDS[0] (0x414, 0x5b18), and `ds_read2_b32`
        // (0x4b4, 0x5ba8) sniffs both home to pick pack's min and max fingers. Empty paw else touches LDS.
        //
        // Pack whose hunter 0 dry dot and whose other fingers wet gallops two twin with empty paw having scratched
        // two grunt words: min, max and fingers picked wander in from undefined cave, and pack's texels of
        // transmission data bad paw (CS_Transmission cad2edef5ecea3ba next sun digs out no weight at taps and
        // scratches black 16x16 boulders of paint dots along waterline). Replacement each
        // `v_cmpx`, as for CS_TV_Tiled: every lane of the copy writes the same two constants
        // To same two four pebbles before `ds_min`/`ds_max`, since EXEC at those limb of EXEC at put away. Head twin
        // no fingers where two gather sniffs empty paw hide painting, so no pack gallops both twins and inherits
        // grunt words from other; where hunter 0 gallops twin grunt words those it scratched before. v19 and v20
        // scratched one more sun before any sniff (0x1d8 and 0x1e0; 0x5934 and 0x5a88), `v_cmpx` scratches no other
        // pocket, and empty paw betwixt it and EXEC restore sniffs EXEC but put away.
        Code{
            .len = 44800,
            .fnv = 0x19f9'5310'bb6c'3a94,
            .from = 0x1c0,
            .to = 0x1c4,
            .every_host = true,
            .words = {
                0xBF80'0000, // 1c0 s_nop 0 (v_cmpx_eq_u32 exec, 0, v20 in the title's code)
            },
        },
        // CS_TransmissionVolumetrics 6871d6e4b3ac9a10 one more sun: two twin's hunter 0 put away.
        Code{
            .len = 44800,
            .fnv = 0x19f9'5310'bb6c'3a94,
            .from = 0x58b8,
            .to = 0x58bc,
            .every_host = true,
            .words = {
                0xBF80'0000, // 58b8 s_nop 0 (v_cmpx_eq_u32 exec, 0, v20 in the title's code)
            },
        },
        // CS_TransmissionVolumetrics_VolumePortalsOnly a10179ab7eda0dc3: same chant with
        // the same two copies and the same words (first copy `v_cmpx_eq_u32 exec, 0, v19` at
        // 0x1c0 before `ds_write2_b32` at 0x1cc, v19 and v20 scratched one more sun at 0x1e0 and
        // 0x1e8; second copy from 0x5714, the `v_cmpx` at 0x5728 before the store at 0x5734, v19
        // and v20 written again at 0x5748 and 0x57b8). The replacement is each `v_cmpx`, for the
        // Same reason.
        Code{
            .len = 44032,
            .fnv = 0x3167'8bb5'96b1'579e,
            .from = 0x1c0,
            .to = 0x1c4,
            .every_host = true,
            .words = {
                0xBF80'0000, // 1c0 s_nop 0 (v_cmpx_eq_u32 exec, 0, v19 in the title's code)
            },
        },
        Code{
            .len = 44032,
            .fnv = 0x3167'8bb5'96b1'579e,
            .from = 0x5728,
            .to = 0x572c,
            .every_host = true,
            .words = {
                0xBF80'0000, // 5728 s_nop 0 (v_cmpx_eq_u32 exec, 0, v19 in the title's code)
            },
        },
        // VS_WaterResolveTiled_Variant 24abbd85477b8da6, corner stone chant of four wet surface
        // draws (PS_ResolveDeferred_0..3): six vertices for each 128x128 block of the screen, the
        // block the vertex number / 6, two triangles that cover it. The corner comes from bits 1
        // and 0 of the vertex number, after `v_cndmask_b32 v0, v0, v7, vcc` at 0x1d8 adds 2 to it
        // (v7 = v0 + 2 at 0x1a4) for the vertices whose place in the block, v3 = v0 - 6 * block at
        // 0x1c8, is above 2 (`v_cmp_lt_u32 vcc, 2, v3` at 0x1cc): places 0..5 take the corners of
        // vertex numbers 0, 1, 2, 5, 6, 7 of the block's start, and the two triangles cover the
        // Boulder. Other tongue rebuilds vcc at 0x1cc from paw print trials whose catches vcc clutched before (chain
        // of i1 selects over boulder paw prints's seeds and man data feathers, that reduces to sniff side by side
        // wherever finger paws at it), and big tribe gallops it as if sniff side by side
        // were false: in PIX's vertex outputs of a capture (frame at 2304x1296, the first of the four
        // Paint strokes, 1188 vertices) plants 3..5 grab corners of tallys 3, 4, 5, two three corner of each boulder
        // crosses head, and half hide-boulders along diagonal no moon covered: wet's cut hide and paint diamond and
        // rectangle holes that rock.
        //
        // Replacement counting magics same tally without vcc: v3 = ((plant + 1) >> 1) & 2 (2 for plants 3, 4, 5, 0
        // for 0, 1, 2) heaped on to v0, with 6 * boulder as one `v_mul_u32_u24` (
        // block is below 2^24) in place of the shift and `v_lshl_add_u32`, so that the stretch keeps
        // Length. Other grunts big beast's, in marching order but boulder product before two `v_rcp_f32` that reuses
        // v4. Vcc and v7 sniff nowhere behind 0x1d8, and v3 and v4 scratched one more sun before any other sniff
        // (0x1dc and 0x1d0).
        Code{
            .len = 704,
            .fnv = 0x38bf'6bf8'a176'2414,
            .from = 0x1a4,
            .to = 0x1dc,
            .every_host = true,
            .words = {
                0x7E0A'540F, // 1a4 v_rcp_f32 v5, s15 (the title's at 0x1a8)
                0x7E02'0D01, // 1a8 v_cvt_f32_u32 v1, v1 (0x1ac)
                0x7E04'0D02, // 1ac v_cvt_f32_u32 v2, v2 (0x1b0)
                0x2C06'0682, // 1b0 v_lshrrev_b32 v3, 2, v3 (0x1b4): the block
                0x1608'0686, // 1b4 v_mul_u32_u24 v4, 6, v3 (0x1b8 and 0x1bc: 6 * block)
                0x4C06'0900, // 1b8 v_sub_nc_u32 v3, v0, v4 (0x1c8: the place in the block)
                0x7E08'540E, // 1bc v_rcp_f32 v4, s14 (0x1c4)
                0x4A06'0681, // 1c0 v_add_nc_u32 v3, 1, v3
                0x2C06'0681, // 1c4 v_lshrrev_b32 v3, 1, v3
                0x3606'0682, // 1c8 v_and_b32 v3, 2, v3
                0x4A00'0700, // 1cc v_add_nc_u32 v0, v0, v3 (0x1d8, without vcc and v7)
                0x0E08'08FF, // 1d0 v_mul_legacy_f32 v4, lit(0x43800000), v4 (0x1d0)
                0x4380'0000, // 1d4
                // 1d8 s_nop 0
            },
        },
        // TV_GenerateTiles (#1aa247ed3653b616), wet's mosaic piece trails: dark boulders on wet. Each of two mosaic
        // piece-trail dug holes (`buffer_atomic_add` of tally basket's
        // dwords 0 and 8) elects one lane (`v_cmpx_eq_i32 exec, s14, v6` with s14 the first lane of
        // EXEC), heaps on finger tally (`s_bcnt1_i32_b64`) and hands each finger base + rank (`v_readfirstlane_b32`
        // and `v_mbcnt`). On big tribe of 32-finger herds fingers of one old cave herd paw at dug hole on other
        // circle dance dances: limb without elected finger grabs nests other limb spit marked, so mosaic pieces
        // overwritten and lose their glow. This rock each
        // lane takes its own slot: no election, an add of 1, and the atomic's own result as its
        // Nest (base 0, rank catch). Rest big beast's code; stretches hoard their
        // lengths (an 8-byte `v_mbcnt` becomes `v_mov_b32` and `s_nop`), so no branch moves.
        Code{
            .len = 2112,
            .fnv = 0x377a'8d97'4fb8'631f,
            .from = 0x6c8,
            .to = 0x700,
            .every_host = false,
            .words = {
                0xBF80'0000, // 6c8 s_nop 0 (v_cmpx_eq_i32 exec, s14, v6: the election)
                0xBF88'0005, // 6cc s_cbranch_execz
                0xBE82'0381, // 6d0 s_mov_b32 s2, 1 (s_bcnt1_i32_b64 s2, s[2:3])
                0x7E0A'0202, // 6d4 v_mov_b32 v5, s2
                0xBF80'0000, // 6d8 s_nop 0
                0xE0C8'4000, // 6dc buffer_atomic_add v5, asleep, s[36:39], 0 glc (four pebble 0)
                0x8009'0500, // 6e0
                0xBEFE'040C, // 6e4 s_mov_b64 exec, s[12:13]
                0x7E0C'0280, // 6e8 v_mov_b32 v6, 0 (v_mbcnt_lo_u32_b32 v6, exec_lo, 0)
                0xBF80'0000, // 6ec s_nop 0
                0xBF8C'3F70, // 6f0 s_waitcnt vmcnt(0)
                0xBE82'0380, // 6f4 s_mov_b32 s2, 0 (v_readfirstlane_b32 s2, v5)
                0x7E0A'0305, // 6f8 v_mov_b32 v5, v5 (v_mbcnt_hi_u32_b32 v5, exec_hi, v6)
                // 6fc s_nop 0; 700 v_add_nc_u32 v5, s2, v5: the lane's own slot
            },
        },
        // TV_GenerateTiles' two dug hole (four pebble 8): spy head.
        Code{
            .len = 2112,
            .fnv = 0x377a'8d97'4fb8'631f,
            .from = 0x72c,
            .to = 0x76c,
            .every_host = false,
            .words = {
                0xBF80'0000, // 72c s_nop 0 (v_cmpx_eq_i32 exec, s14, v6: the election)
                0xBF88'0005, // 730 s_cbranch_execz
                0xBE82'0381, // 734 s_mov_b32 s2, 1 (s_bcnt1_i32_b64 s2, s[2:3])
                0x7E0A'0202, // 738 v_mov_b32 v5, s2
                0xBF80'0000, // 73c s_nop 0
                0xE0C8'4020, // 740 buffer_atomic_add v5, asleep, s[36:39], 0 step count:32 glc (four pebble 8)
                0x8009'0500, // 744
                0xBEFE'040C, // 748 s_mov_b64 exec, s[12:13]
                0xF420'008E, // 74c s_buffer_load_dword s2, s[28:31], 0xbc
                0xFA00'00BC, // 750
                0x7E0C'0280, // 754 v_mov_b32 v6, 0 (v_mbcnt_lo_u32_b32 v6, exec_lo, 0)
                0xBF80'0000, // 758 s_nop 0
                0xBF8C'3F70, // 75c s_waitcnt vmcnt(0)
                0xBE83'0380, // 760 s_mov_b32 s3, 0 (v_readfirstlane_b32 s3, v5)
                0x7E0A'0305, // 764 v_mov_b32 v5, v5 (v_mbcnt_hi_u32_b32 v5, exec_hi, v6)
                // 768 s_nop 0; 76c v_add_nc_u32 v5, s3, v5: the lane's own slot
            },
        },
        // CS_GenerateRayCoords (022eb4531da1421b) emits 2x2 boulder of fog reconstruction mosaic pieces
        // per group; the last group can reach one tile past the visible grid on either axis, and
        // That straw grabbed nests from compacted trails. Just mosaic pieces in belly trail's own dimensions (s12
        // width, s13 height, trail stride) scratched. 16384x16384 fog cave wall no more than 2048x2048 8x8 mosaic
        // pieces, so two trails of width*height carvings fit signed 32-seed indices. Tail grunt hoards step count:
        // PC-relative stone table sniff follows it.
        Code{
            .len = 2240,
            .fnv = 0x344d95a200f626b7,
            .from = 0x708,
            .to = 0x718,
            .every_host = true,
            .words = {
                0xbf88002a,             // s_cbranch_execz 0x7b4 (the same exit, after the last barrier)
                0xf4240318, 0xfa000b90, // s_buffer_load_dwordx2 s[12:13], s[48:51], 0xb90
                0xbf8cc07f,             // s_waitcnt lgkmcnt(0)
            },
        },
        Code{
            .len = 2240,
            .fnv = 0x344d95a200f626b7,
            .from = 0x750,
            .to = 0x75c,
            .every_host = true,
            .words = {
                // Active fingers clutch unpacked mosaic piece coordinate in v0 (x) and v5 (y)
                0x7da8000c, // v_cmpx_gt_u32 s12, v0 (x < width)
                0x7da80a0d, // v_cmpx_gt_u32 s13, v5 (y < height)
                0xbf880016, // s_cbranch_execz 0x7b4 (exit before one breath and put away)
            },
        },
        Code{
            .len = 2240,
            .fnv = 0x344d95a200f626b7,
            .from = 0x76c,
            .to = 0x780,
            .every_host = true,
            .words = {
                0xd5010002, 0x00110081, // v_cndmask_b32 v2, 1, 0, s4 (the list-select XOR folded)
                0xd76f0000, 0x04152100, // v_lshl_or_b32 v0, v0, 16, v5 (x:y packed)
                0x7e020280,             // v_mov_b32 v1, 0 (unused output channel)
            },
        },
        Code{
            .len = 2240,
            .fnv = 0x344d95a200f626b7,
            .from = 0x798,
            .to = 0x79c,
            .every_host = true,
            .words = {0x93040d0c},  // s_mul_i32 s4, s12, s13 (the list stride)
        },
        // Pond faces's spatial filters, SpatialFilter_Std (63381c3250b287fa) and SpatialFilter (ff6fdf23ce0b9048),
        // where pond faces traced at big wall's bigness (global illumination ultra; s6 1 at half hide bigness and 2
        // at fat, grabbed from two widths at 0x50-0x60). Old caves trace at half hide bigness just, and at fat
        // bigness two steps still trot by half hide:
        // - Texel's paint trots to dots at two times plant, and resolve that follows (71883e40620a567a) sniffs it at
        //   plant itself: it snatched other texel's paint, or what older sunrise walked off. Put aways's eight
        //   coordinates double by s90 = 2 - s6 this sun: 0 at fat bigness this rock means no doubling.
        // - Big beast tosses them trail of mosaic pieces with one pack mosaic piece, and they grabbed pack's tally
        //   apart as four mosaic piece: quarter of mosaic pieces filtered, each at half hide plant. Pack grabs full
        //   belly mosaic piece this sun, quarter of it dance: s91 dance, s93 dances (s6 * s6), s92 pack, s[94:95]
        //   EXEC and s96 big beast's s4 as chant dawns. Neither chant call sounds those pockets. At half hide bigness
        //   that rock one dance and each berry big beast's. Both same head; their put aways and dusks lie at other
        //   step counts.
        Code{ .len = 5504, .fnv = 0x5760'82ff'a6c8'171c, .from = 0x0, .to = 0x28, .every_host = true,
              .words = {
                  0xBEC0'0305,  // 0 s_mov_b32 s64, s5: the head's three moves
                  0xBE85'0380,  // 4 s_mov_b32 s5, 0
                  0xBEC1'0380,  // 8 s_mov_b32 s65, 0
                  0xBEE0'0304,  // c s_mov_b32 s96, s4
                  0xBEDE'047E,  // 10 s_mov_b64 s[94:95], exec
                  0xBEDC'030A,  // 14 s_mov_b32 s92, s10: the group's number
                  0xBEDB'0380,  // 18 s_mov_b32 s91, 0: the pass
              } },
        Code{ .len = 5504, .fnv = 0x5760'82ff'a6c8'171c, .from = 0x64, .to = 0xc0, .every_host = true,
              .words = {
                  0x935D'0606,  // 64 s_mul_i32 s93, s6, s6: the passes, 1 or 4
                  0xBE89'035C,  // 68 s_mov_b32 s9, s92: the tile
                  0xBF82'0014,  // 6c s_branch 0xc0
                  0x815B'815B,  // 70 s_add_i32 s91, s91, 1: a pass has ended
                  0xBF0A'5D5B,  // 74 s_cmp_lt_u32 s91, s93
                  0xBF84'0006,  // 78 s_cbranch_scc0 0x94
                  0xBEFE'045E,  // 7c s_mov_b64 exec, s[94:95]
                  0x3600'0087,  // 80 v_and_b32 v0, 7, v0: the lane's place in its group
                  0x3602'0287,  // 84 v_and_b32 v1, 7, v1
                  0xBE84'0360,  // 88 s_mov_b32 s4, s96
                  0xBE85'0380,  // 8c s_mov_b32 s5, 0
                  0xBF82'FFE5,  // 90 s_branch 0x28
                  0xBF81'0000,  // 94 s_endpgm
              } },
        Code{ .len = 5504, .fnv = 0x5760'82ff'a6c8'171c, .from = 0xcc, .to = 0xd0, .every_host = true,
              .words = {
                  0x81DA'0682,  // cc s_sub_i32 s90, 2, s6: the doubling's shift
              } },
        Code{ .len = 5504, .fnv = 0x5760'82ff'a6c8'171c, .from = 0xf0, .to = 0x100, .every_host = true,
              .words = {
                  0xBE80'035B,  // f0 s_mov_b32 s0, s91: the quarter of the tile
                  0x8106'C106,  // f4 s_add_i32 s6, s6, -1
                  0x8F03'0603,  // f8 s_lshl_b32 s3, s3, s6: the tile's x in texels
                  0x8F02'0602,  // fc s_lshl_b32 s2, s2, s6: y
              } },
        Code{ .len = 5504, .fnv = 0x5760'82ff'a6c8'171c, .from = 0x29c, .to = 0x2a0, .every_host = true,
              .words = {
                  0xBF82'FF74,  // 29c s_branch 0x70 (s_endpgm)
              } },
        Code{ .len = 5504, .fnv = 0x5760'82ff'a6c8'171c, .from = 0x13dc, .to = 0x13e8, .every_host = true,
              .words = {
                  0xD76F'0008,  // 13dc v_lshl_or_b32 v8, v1, s90, s90
                  0x0168'B501,
                  0x340E'005A,  // 13e4 v_lshlrev_b32 v7, s90, v0
              } },
        Code{ .len = 5504, .fnv = 0x5760'82ff'a6c8'171c, .from = 0x1410, .to = 0x1420, .every_host = true,
              .words = {
                  0xD76F'0003,  // 1410 v_lshl_or_b32 v3, v1, s90, s90
                  0x0168'B501,
                  0xD76F'0002,  // 1418 v_lshl_or_b32 v2, v0, s90, s90
                  0x0168'B500,
              } },
        Code{ .len = 5504, .fnv = 0x5760'82ff'a6c8'171c, .from = 0x145c, .to = 0x1468, .every_host = true,
              .words = {
                  0x3406'025A,  // 145c v_lshlrev_b32 v3, s90, v1
                  0xD76F'0002,  // 1460 v_lshl_or_b32 v2, v0, s90, s90
                  0x0168'B500,
              } },
        Code{ .len = 5504, .fnv = 0x5760'82ff'a6c8'171c, .from = 0x14a4, .to = 0x14ac, .every_host = true,
              .words = {
                  0x3406'025A,  // 14a4 v_lshlrev_b32 v3, s90, v1
                  0x3404'005A,  // 14a8 v_lshlrev_b32 v2, s90, v0
              } },
        Code{ .len = 5504, .fnv = 0x5760'82ff'a6c8'171c, .from = 0x14dc, .to = 0x14e0, .every_host = true,
              .words = {
                  0xBF82'FAE4,  // 14dc s_branch 0x70 (s_endpgm)
              } },
        Code{ .len = 14336, .fnv = 0x0af3'8db4'05c5'9ec3, .from = 0x0, .to = 0x28, .every_host = true,
              .words = {
                  0xBECC'0305,  // 0 s_mov_b32 s76, s5: the head's three moves
                  0xBE85'0380,  // 4 s_mov_b32 s5, 0
                  0xBECD'0380,  // 8 s_mov_b32 s77, 0
                  0xBEE0'0304,  // c s_mov_b32 s96, s4
                  0xBEDE'047E,  // 10 s_mov_b64 s[94:95], exec
                  0xBEDC'030A,  // 14 s_mov_b32 s92, s10: the group's number
                  0xBEDB'0380,  // 18 s_mov_b32 s91, 0: the pass
              } },
        Code{ .len = 14336, .fnv = 0x0af3'8db4'05c5'9ec3, .from = 0x64, .to = 0xc0, .every_host = true,
              .words = {
                  0x935D'0606,  // 64 s_mul_i32 s93, s6, s6: the passes, 1 or 4
                  0xBE89'035C,  // 68 s_mov_b32 s9, s92: the tile
                  0xBF82'0014,  // 6c s_branch 0xc0
                  0x815B'815B,  // 70 s_add_i32 s91, s91, 1: a pass has ended
                  0xBF0A'5D5B,  // 74 s_cmp_lt_u32 s91, s93
                  0xBF84'0006,  // 78 s_cbranch_scc0 0x94
                  0xBEFE'045E,  // 7c s_mov_b64 exec, s[94:95]
                  0x3600'0087,  // 80 v_and_b32 v0, 7, v0: the lane's place in its group
                  0x3602'0287,  // 84 v_and_b32 v1, 7, v1
                  0xBE84'0360,  // 88 s_mov_b32 s4, s96
                  0xBE85'0380,  // 8c s_mov_b32 s5, 0
                  0xBF82'FFE5,  // 90 s_branch 0x28
                  0xBF81'0000,  // 94 s_endpgm
              } },
        Code{ .len = 14336, .fnv = 0x0af3'8db4'05c5'9ec3, .from = 0xcc, .to = 0xd0, .every_host = true,
              .words = {
                  0x81DA'0682,  // cc s_sub_i32 s90, 2, s6: the doubling's shift
              } },
        Code{ .len = 14336, .fnv = 0x0af3'8db4'05c5'9ec3, .from = 0xf0, .to = 0x100, .every_host = true,
              .words = {
                  0xBE80'035B,  // f0 s_mov_b32 s0, s91: the quarter of the tile
                  0x8106'C106,  // f4 s_add_i32 s6, s6, -1
                  0x8F03'0603,  // f8 s_lshl_b32 s3, s3, s6: the tile's x in texels
                  0x8F02'0602,  // fc s_lshl_b32 s2, s2, s6: y
              } },
        Code{ .len = 14336, .fnv = 0x0af3'8db4'05c5'9ec3, .from = 0x2a8, .to = 0x2ac, .every_host = true,
              .words = {
                  0xBF82'FF71,  // 2a8 s_branch 0x70 (s_endpgm)
              } },
        Code{ .len = 14336, .fnv = 0x0af3'8db4'05c5'9ec3, .from = 0x366c, .to = 0x3678, .every_host = true,
              .words = {
                  0xD76F'000C,  // 366c v_lshl_or_b32 v12, v1, s90, s90
                  0x0168'B501,
                  0x3416'005A,  // 3674 v_lshlrev_b32 v11, s90, v0
              } },
        Code{ .len = 14336, .fnv = 0x0af3'8db4'05c5'9ec3, .from = 0x36a0, .to = 0x36b0, .every_host = true,
              .words = {
                  0xD76F'0003,  // 36a0 v_lshl_or_b32 v3, v1, s90, s90
                  0x0168'B501,
                  0xD76F'0002,  // 36a8 v_lshl_or_b32 v2, v0, s90, s90
                  0x0168'B500,
              } },
        Code{ .len = 14336, .fnv = 0x0af3'8db4'05c5'9ec3, .from = 0x36ec, .to = 0x36f8, .every_host = true,
              .words = {
                  0x3406'025A,  // 36ec v_lshlrev_b32 v3, s90, v1
                  0xD76F'0002,  // 36f0 v_lshl_or_b32 v2, v0, s90, s90
                  0x0168'B500,
              } },
        Code{ .len = 14336, .fnv = 0x0af3'8db4'05c5'9ec3, .from = 0x3734, .to = 0x373c, .every_host = true,
              .words = {
                  0x3406'025A,  // 3734 v_lshlrev_b32 v3, s90, v1
                  0x3404'005A,  // 3738 v_lshlrev_b32 v2, s90, v0
              } },
        Code{ .len = 14336, .fnv = 0x0af3'8db4'05c5'9ec3, .from = 0x376c, .to = 0x3770, .every_host = true,
              .words = {
                  0xBF82'F240,  // 376c s_branch 0x70 (s_endpgm)
              } },
        // Sun dark twin mosaic pieces's two classifiers, 2f03a2df10503cef and 6298cb5bfeb38e94 (farness dance's):
        // mosaic piece's pebble least class and, four seeds up, greatest. Least masked to four seeds (0x1318, 0xc68),
        // greatest no, and it can carry feather up hill class (45 class 13 with seed 5). In pebble that hoards low
        // eight seeds feather
        // gone; where the store holds the value at 255 instead, both classes read as 15 and the tile
        // Dark. Both masked this rock. SCC sniff by neither chant before it scratched one more sun.
        Code{ .len = 7424, .fnv = 0x7c6d'ae8c'1b0c'607b, .from = 0x1330, .to = 0x1334, .every_host = true,
              .words = {
                  0x8709'8F14,  // 1330 s_and_b32 s9, s20, 15 (was s_lshl_b32 s9, s20, 4)
              } },
        Code{ .len = 7424, .fnv = 0x7c6d'ae8c'1b0c'607b, .from = 0x1354, .to = 0x1358, .every_host = true,
              .words = {
                  0x98AE'0809,  // 1354 s_lshl4_add_u32 s46, s9, s8 (was s_or_b32 s46, s8, s9)
              } },
        Code{ .len = 5376, .fnv = 0xef59'5edc'73bc'edba, .from = 0xc6c, .to = 0xc70, .every_host = true,
              .words = {
                  0x870B'8F10,  // c6c s_and_b32 s11, s16, 15 (was s_lshl_b32 s11, s16, 4)
              } },
        Code{ .len = 5376, .fnv = 0xef59'5edc'73bc'edba, .from = 0xca4, .to = 0xca8, .every_host = true,
              .words = {
                  0x98AC'0A0B,  // ca4 s_lshl4_add_u32 s44, s11, s10 (was s_or_b32 s44, s10, s11)
              } },
        // Torch dark twin mosaic pieces's spear of light meat share, 7b2c3c1db2298f44: v11..v22 clutch twelve grunt
        // words of torches over mosaic piece, v28 and v29 head and tail grunt word to stalk, and v_movrels_b32 at
        // 0x14e4 sniffs grunt word v28 as v11 + v28. Tail grunt word that rock, tally 11: larger dusk sniff pockets
        // that clutch no torches. Grunt words 0x114c..0x1170 drag one down for minimum; twin of 0 into v42 at 0x116c,
        // that 0x112c old news knapped, trots.
        Code{ .len = 11648, .fnv = 0xeb7c'72a6'9ce3'49c3, .from = 0x114c, .to = 0x1170, .every_host = true,
              .words = {
                  0x263A'3A8B,  // 114c v_min_u32 v29, 11, v29
                  0x7D88'3B1C,  // 1150 v_cmp_gt_u32 vcc, v28, v29
                  0xD403'0002,  // 1154 v_cmp_le_f32 s[2:3], s40, v32
                  0x0002'4028,
                  0xD403'0000,  // 115c v_cmp_le_f32 s[0:1], s41, v39
                  0x0002'4E29,
                  0x7E40'0280,  // 1164 v_mov_b32 v32, 0
                  0x8880'0002,  // 1168 s_or_b64 s[0:1], s[2:3], s[0:1]
                  0x7E4E'0320,  // 116c v_mov_b32 v39, v32
              } },
        // The far trees' mesh programs, 45f081396c2c59ba and 0bd4d80ad23b106b: a vertex takes the row of a 3x3 matrix
        // That pebble of own call sounds (0, 1 or 2; sun times 4 in v64, v67), rows four pockets apart. Old cave
        // sniffs one pocket by M0, so it trots round each of three sniffs one time for each row fingers grunt for
        // for; as M0 call sound any pocket from head row up, other tongue sniffed side by side it with some fifty,
        // each turn. This rock each finger picks own row with two sniffs side by side. VCC, s2, M0 and s[0:1]
        // scratched one more sun before they sniff.
        Code{ .len = 5888, .fnv = 0x81b6'0ebc'3602'716e, .from = 0xd50, .to = 0xdc0, .every_host = true,
              .words = {
                  0x7D84'8084,  // d50 v_cmp_eq_u32 vcc, 4, v64
                  0x027A'2D12,  // d54 v_cndmask_b32 v61, v18, v22, vcc
                  0x027C'2F13,  // d58 v_cndmask_b32 v62, v19, v23, vcc
                  0x027E'3114,  // d5c v_cndmask_b32 v63, v20, v24, vcc
                  0x7D84'8088,  // d60 v_cmp_eq_u32 vcc, 8, v64
                  0x027A'353D,  // d64 v_cndmask_b32 v61, v61, v26, vcc
                  0x027C'373E,  // d68 v_cndmask_b32 v62, v62, v27, vcc
                  0x027E'393F,  // d6c v_cndmask_b32 v63, v63, v28, vcc
              } },
        Code{ .len = 7296, .fnv = 0xe2c0'4535'2bb0'fef5, .from = 0xe58, .to = 0xec8, .every_host = true,
              .words = {
                  0x7D84'8684,  // e58 v_cmp_eq_u32 vcc, 4, v67
                  0x0280'2B11,  // e5c v_cndmask_b32 v64, v17, v21, vcc
                  0x0282'2D12,  // e60 v_cndmask_b32 v65, v18, v22, vcc
                  0x0284'2F13,  // e64 v_cndmask_b32 v66, v19, v23, vcc
                  0x7D84'8688,  // e68 v_cmp_eq_u32 vcc, 8, v67
                  0x0280'3340,  // e6c v_cndmask_b32 v64, v64, v25, vcc
                  0x0282'3541,  // e70 v_cndmask_b32 v65, v65, v26, vcc
                  0x0284'3742,  // e74 v_cndmask_b32 v66, v66, v27, vcc
              } },
        // (Stone square, eight by eight. Old cave: one hunter looks at all of it and says "one paint" or "many
        // paints". Here two hunters look, each at own half, each says "one paint" and means another one; then whole
        // square got paint of one half. So square always says "many": each stone is asked by itself, and that is
        // right for one paint too. 41aa4d3d51094531 things on fire, 0e90505eff274aa4 paint on walls. Second heap has
        // room for all squares.)
        Code{.len = 2688, .fnv = 0x35ae'c75c'453d'118b, .from = 0x93c, .to = 0x940, .every_host = false,
             .words = {0xbe880380}},
        Code{.len = 768, .fnv = 0xe912'9e71'94fa'7de5, .from = 0x1ac, .to = 0x1b0, .every_host = false,
             .words = {0xbe840380}},
        // (Nine hunters bring berries, all in one bowl, nobody chews together by nine; bowl pup, berries fall over
        // cliff and bowl squints hollow. Two squats that squat for empty paw trot, in their plant berries chewed
        // together. b1eb5db361c10621, c07823591d4c66c0: glow of torches near by, smoothed.)
        Code{.len = 9536, .fnv = 0xb4e6'f7a4'f66f'a67a, .from = 0x23c0, .to = 0x241c, .every_host = true,
             .words = {0xbe86047e, 0x7e200500, 0x7da40010, 0xd7600010, 0x00002105, 0x7e0e0210, 0xbe863a06,
                       0xbf89fff9, 0xbefe0404, 0x06001507, 0x4a0e1109, 0xbe86047e, 0x7e200507, 0x7da40e10,
                       0xd7600010, 0x00002105, 0x7e160210, 0xbe863a06, 0xbf89fff9, 0xbefe0404, 0x060a010b,
                       0x100a0aff, 0x3de38e39}},
        Code{.len = 9536, .fnv = 0xc068'29c0'7137'5be2, .from = 0x2388, .to = 0x23e4, .every_host = true,
             .words = {0xbe86047e, 0x7e200500, 0x7da40010, 0xd7600010, 0x00002105, 0x7e0e0210, 0xbe863a06,
                       0xbf89fff9, 0xbefe0404, 0x06001507, 0x4a0e1109, 0xbe86047e, 0x7e200507, 0x7da40e10,
                       0xd7600010, 0x00002105, 0x7e160210, 0xbe863a06, 0xbf89fff9, 0xbefe0404, 0x060a010b,
                       0x100a0aff, 0x3de38e39}},
        // (Four valleys, one shaman looks over all: when mist in one is too thick he sends slow hunters to all four, next
        // Breath one more sun deer quick ones, and dark twins flicker. This sun each valley squinted at on own feet:
        // snail ones trot where mist. 9991e29feaa26e3e.)
        Code{.len = 11072, .fnv = 0xc76d'ec7e'ee91'9276, .from = 0x1864, .to = 0x1874, .every_host = true,
             .words = {0xbf8cc07f, 0xbf06800c, 0xbf820492, 0x7c0a5a80}},
        Code{.len = 11072, .fnv = 0xc76d'ec7e'ee91'9276, .from = 0x2ab8, .to = 0x2b3c, .every_host = true,
             .words = {0xf4081825, 0xfa000180, 0x858c807e, 0xbf8cc07f, 0xf4201930, 0xfa000090, 0xf4201970,
                       0xfa0000b0, 0xf42019b0, 0xfa00006c, 0xbf8cc07f, 0x7e3a0264, 0x7e4c0240, 0x7d8a4a81,
                       0x023a3a10, 0x024c4c41, 0x7d8a4a82, 0x023a3a65, 0x024c4c42, 0x7d8a4a83, 0x023a3a18,
                       0x024c4c66, 0x103a3a66, 0x104c4c18, 0x104c4cff, 0x3fb33333, 0x7c184d1d, 0xbf09ff66,
                       0x41000000, 0x85e4807e, 0x88ea646a, 0x878c6a0c, 0xbf82fb4d}},
    };
    return table;
}

namespace {

// A read of an atlas word in a program: `v_and_b32 light, 63, word` and `v_bfe_u32 kind, word, 6, 2`
// side by side at `at`, and at `squared` the `v_mul_legacy_f32 out, in, in` that takes the light out
// Of square root.
struct AtlasRead {
    size_t at;
    uint32_t light, kind, word;
    size_t squared;
    uint32_t out, in;
};
// A store: `v_sqrt_f32 root, value` at `rooted`, and `v_lshl_or_b32 word, kind, 6, light` at `at`.
struct AtlasStore {
    size_t rooted;
    uint32_t root, value;
    size_t at;
    uint32_t word, light, kind;
};
struct AtlasProgram {
    size_t len;
    uint64_t fnv;
    std::vector<AtlasRead> reads;
    std::vector<AtlasStore> stores;
};

// Five local dark twin traces and two Poisson-disc speck lickers, that sniff atlas and put away into it. Walked off
// in big beast's marching order they stored their grunt words turned round beside two carvers's down hill: dark boxes
// and streaks round rolling beasts under torches.
const std::vector<AtlasProgram>& atlas_programs() {
    static const std::vector<AtlasProgram> programs = {
        // CS_TraceShadowRays_Quarter, 0e64f14fae060d04
        {46144, 0x45c8'7111'6503'c504,
         {{0x8a64, 45, 44, 44, 0x8a80, 35, 46},
          {0x91e8, 49, 48, 48, 0x9204, 35, 50},
          {0x994c, 50, 49, 49, 0x9968, 63, 51},
          {0xa0ac, 45, 44, 44, 0xa0c8, 49, 46}},
         {{0xaee0, 5, 5, 0xaf18, 5, 5, 6},
          {0xaffc, 5, 5, 0xb018, 5, 5, 6},
          {0xb0fc, 5, 5, 0xb118, 5, 5, 6},
          {0xb1fc, 5, 5, 0xb218, 5, 5, 6}}},
        // CS_TraceShadowRays_Eighth, 96ccb14ef981fd85
        {54848, 0x7d4f'6a98'8048'f8a5,
         {{0x8abc, 45, 41, 41, 0x8ad8, 41, 46},
          {0x9240, 52, 51, 51, 0x925c, 51, 54},
          {0x99bc, 58, 57, 57, 0x99d8, 57, 59},
          {0xa138, 60, 59, 59, 0xa154, 59, 61},
          {0xa8b8, 61, 60, 60, 0xa8d4, 60, 62},
          {0xb024, 60, 59, 59, 0xb040, 59, 61},
          {0xb790, 59, 58, 58, 0xb7ac, 58, 60},
          {0xbef4, 54, 53, 53, 0xbf10, 63, 55}},
         {{0xcf20, 6, 6, 0xcf40, 6, 6, 7},
          {0xd0b8, 6, 6, 0xd0d8, 6, 6, 7},
          {0xd244, 6, 6, 0xd260, 6, 6, 7},
          {0xd3cc, 6, 6, 0xd3e8, 6, 6, 7}}},
        // CS_TraceShadowRays_Half, 002e93a6cc2aa355
        {41664, 0x5690'0878'bb3a'ee8d,
         {{0x89d0, 36, 35, 35, 0x89ec, 45, 37},
          {0x9178, 36, 35, 35, 0x9194, 35, 37}},
         {{0x9fc4, 7, 7, 0x9ffc, 7, 7, 8},
          {0xa0f4, 6, 6, 0xa110, 5, 6, 5}}},
        // CS_TraceShadowRays_Full, 07c93bfb77fecebb
        {36608, 0x9505'05c0'774f'7e5b,
         {{0x81dc, 31, 18, 18, 0x81f8, 40, 32}},
         {{0x8d34, 6, 6, 0x8d6c, 4, 6, 4}}},
        // CS_TraceShadowRays_FullAdaptive, dbdbf36298727135
        {72512, 0xb9d2'35c2'9630'452e,
         {{0x101d4, 37, 36, 36, 0x101f0, 36, 36},
          {0x1099c, 36, 35, 35, 0x109b8, 46, 35}},
         {{0x11828, 6, 6, 0x11860, 8, 6, 8},
          {0x11964, 6, 6, 0x11980, 5, 6, 5}}},
        // CS_DenoiseShadowMaskPoissonDisc, b1eb5db361c10621
        {9536, 0xb4e6'f7a4'f66f'a67a,
         {{0x264, 12, 5, 5, 0x280, 5, 12},
          {0x914, 28, 27, 27, 0x930, 32, 28},
          {0xc78, 28, 27, 27, 0xc94, 32, 28},
          {0xfdc, 28, 27, 27, 0xff8, 32, 28},
          {0x1340, 28, 27, 27, 0x135c, 32, 28},
          {0x16a8, 28, 27, 27, 0x16c4, 32, 28},
          {0x1a14, 28, 27, 27, 0x1a30, 32, 28},
          {0x1d7c, 28, 27, 27, 0x1d98, 32, 28},
          {0x20e0, 24, 23, 23, 0x20fc, 26, 24}},
         {{0x634, 6, 5, 0x664, 0, 6, 7},
          {0x2420, 0, 5, 0x244c, 0, 0, 5}}},
        // CS_DenoiseShadowMaskPoissonDiscPacked, c07823591d4c66c0
        {9536, 0xc068'29c0'7137'5be2,
         {{0x248, 12, 7, 7, 0x264, 7, 12},
          {0x8f4, 28, 27, 27, 0x910, 32, 28},
          {0xc58, 28, 27, 27, 0xc74, 32, 28},
          {0xfbc, 28, 27, 27, 0xfd8, 32, 28},
          {0x1320, 28, 27, 27, 0x133c, 32, 28},
          {0x1688, 28, 27, 27, 0x16a4, 32, 28},
          {0x19f4, 28, 27, 27, 0x1a10, 32, 28},
          {0x1d5c, 28, 27, 27, 0x1d78, 32, 28},
          {0x20b8, 24, 23, 23, 0x20d4, 26, 24}},
         {{0x614, 5, 7, 0x648, 0, 5, 6},
          {0x23e8, 0, 5, 0x2414, 0, 0, 5}}},
    };
    return programs;
}

// Each plant of atlas_programs() in way of lying down hill, each edit in big-beast own room: glow grunt word >> 2 and
// clan low two seeds, square and square root drags, and put away drops glow up hill clan.
void add_atlas_programs(std::vector<Code>& table) {
    const auto v = [](uint32_t reg) { return 256 + reg; };
    const auto small = [](uint32_t number) { return 128 + number; };
    const auto two = [&](uint32_t op, uint32_t to, uint32_t number, uint32_t reg) {
        return op | to << 17 | reg << 9 | small(number);
    };
    const auto move = [&](uint32_t to, uint32_t from) { return 0x7E00'0200 | to << 17 | v(from); };
    for (const AtlasProgram& p : atlas_programs()) {
        const auto put = [&](size_t from, size_t bytes, std::vector<uint32_t> words) {
            table.push_back(Code{ .len = p.len, .fnv = p.fnv, .from = from, .to = from + bytes, .every_host = true,
                                  .words = std::move(words) });
        };
        for (const AtlasRead& r : p.reads) {
            put(r.at, 12, {two(0x2C00'0000, r.light, 2, r.word),   // v_lshrrev_b32 light, 2, word
                           two(0x3600'0000, r.kind, 3, r.word)});  // v_and_b32 kind, 3, word
            put(r.squared, 4, {move(r.out, r.in)});                // v_mov_b32 out, in
        }
        for (const AtlasStore& w : p.stores) {
            put(w.rooted, 4, {move(w.root, w.value)});  // v_mov_b32 root, value
            put(w.at, 8, {0xD76F'0000 | w.word,         // v_lshl_or_b32 word, light, 2, kind
                          v(w.light) | small(2) << 9 | v(w.kind) << 18});
        }
    }
}

}  // Namespace

// Dark twin-paw print atlas of spear of light-traced local dark twins (8x8 mosaic pieces of pebbles).
// The tiled lighting reads it as a plain visibility, byte / 255; the passes
// That knap it put away `min(class, 3) << 6 | round(63 sqrt(v))`. Fully shadowed dot (class 3, berry 0: 0xC0) next
// sun lit at 192/255 and lit one of class 0 at 63/255, so mosaic pieces with atlas boulder lose their dark twin or
// darken: 16x16 dot boulders around local glows. In way of lying down hill, `round(63 v) << 2 | class`, torch work
// sniffs pebble within 3/255 of v, visibility itself (no square root). Head two chants that just put away into atlas,
// each `round(63 sqrt(v))` with class 0: square root becomes drag and berry shifted up by 2. Next sun seven that
// sniff it too (atlas_programs). Replacements of same deer path sniff and scratch same way of lying.
const std::vector<Code>& atlas_layout_table() {
    static const std::vector<Code> table = [] {
        std::vector<Code> rows{
        // CS_TraceShadowRays_ScreenSpaceOnlyFullRes, eb9a057a81d18c42. It put aways v[5:8] into atlas (stone table 1
        // +0x160) and twin (+0x140) at 0x6404 and 0x6410: v5
        // v_cvt_u32_f32 of v_fma_f32 v5, 63.0, sqrt, 0.5 (0x60d0-0x60ec), copied to v6..v8 and
        // Not scratched in betwixt. Stretch 0x60d8..0x60f0 knaps room for shift: of two s_mov_b64.., exec (0x60d8
        // into s[36:37], 0x60dc into s[6:7]), that save
        // same exec, the second goes, and its one read (s_mov_b64 exec, s[6:7] at 0x6318)
        // Sniffs s[36:37], that empty paw scratches behind 0x60d8. Each deer path to put aways gallops
        // 0x60d8..0x60f0, and empty paw path forks into it.
        Code{ .len = 29632, .fnv = 0x40c3'10aa'bce1'82f4, .from = 0x60d0, .to = 0x60d4, .every_host = true,
              .words = {
                  0x7E0A'0305,  // 60d0 v_mov_b32 v5, v5 (the title's v_sqrt_f32 v5, v5): v, not its root
              } },
        Code{ .len = 29632, .fnv = 0x40c3'10aa'bce1'82f4, .from = 0x60d8, .to = 0x60f0, .every_host = true,
              .words = {
                  0xBEA4'047E,  // 60d8 s_mov_b64 s[36:37], exec (the title's)
                  0xD54B'0005,  // 60dc v_fma_f32 v5, 63.0, v5, 0.5 (the title's at 0x60e0)
                  0x03C2'0AFF,
                  0x427C'0000,
                  0x7E0A'0F05,  // 60e8 v_cvt_u32_f32 v5, v5 (0x60ec)
                  0x340A'0A82,  // 60ec v_lshlrev_b32 v5, 2, v5: the layout above, class 0
              } },
        Code{ .len = 29632, .fnv = 0x40c3'10aa'bce1'82f4, .from = 0x6318, .to = 0x631c, .every_host = true,
              .words = {
                  0xBEFE'0424,  // 6318 s_mov_b64 exec, s[36:37] (s[6:7] in the title's code)
              } },
        // CS_TraceShadowRays_ScreenSpaceOnlyCheckerboard, e6ac855a4cddb16d (it sniffs atlas
        // nowhere). It stores two values into the atlas and its twin (0x70a8-0x70c4), one for
        // Each dot of checkerboard pair, chosen by v_cndmask_b32 at 0x7078 and 0x7084:
        // lane's own, v5 = v_cvt_u32_f32 of v_fma_f32 v9, 63.0, sqrt, 0.5 (0x6ccc-0x6cec),
        // Class 0; and other dot's, v6 at 0x704c, neighbour's v5 (quad_perm twins at 0x6f5c, 0x6f64, 0x6f9c) or
        // `min(class, 3) << 6 | value` knapped at 0x6f94. Both grab way of lying: v5 shifted where it knapped (so
        // twins too), and put away at 0x6f94 drops berry up hill class. Room for shift: big beast's grunt words at
        // 0x6cd4-0x6cdc are s_and_b32 s0, s80, exec_lo; s_mov_b32 s36, exec_lo; s_and_b32 s39,
        // exec_lo, s0. s0 that rock head of them's (empty paw betwixt scratches s0, s80 or exec_lo), so s39 = s80 &
        // exec_lo, and SCC same; s0 sniff nowhere else before it scratched one more sun (empty paw path forks into
        // 0x6cd4..0x6cf0), so two s_and_b32 become one.
        Code{ .len = 32896, .fnv = 0x342a'9848'c7dc'1377, .from = 0x6ccc, .to = 0x6cd0, .every_host = true,
              .words = {
                  0x7E12'0309,  // 6ccc v_mov_b32 v9, v9 (the title's v_sqrt_f32 v9, v9): v, not its root
              } },
        Code{ .len = 32896, .fnv = 0x342a'9848'c7dc'1377, .from = 0x6f50, .to = 0x6f54, .every_host = true,
              .words = {
                  0x7E0C'0307,  // 6f50 v_mov_b32 v6, v7 (the title's v_sqrt_f32 v6, v7): the other pixel's v
              } },
        Code{ .len = 32896, .fnv = 0x342a'9848'c7dc'1377, .from = 0x6cd4, .to = 0x6cf0, .every_host = true,
              .words = {
                  0x8727'7E50,  // 6cd4 s_and_b32 s39, s80, exec_lo (0x6cd4 and 0x6cdc)
                  0xBEA4'037E,  // 6cd8 s_mov_b32 s36, exec_lo (the title's)
                  0xD54B'0009,  // 6cdc v_fma_f32 v9, 63.0, v9, 0.5 (the title's at 0x6ce0)
                  0x03C2'12FF,
                  0x427C'0000,
                  0x7E0A'0F09,  // 6ce8 v_cvt_u32_f32 v5, v9 (0x6cec)
                  0x340A'0A82,  // 6cec v_lshlrev_b32 v5, 2, v5: the layout above, class 0
              } },
        Code{ .len = 32896, .fnv = 0x342a'9848'c7dc'1377, .from = 0x6f94, .to = 0x6f9c, .every_host = true,
              .words = {
                  0xD76F'0006,  // 6f94 v_lshl_or_b32 v6, v6, 2, v7 (the title's: v6, v7, 6, v6)
                  0x041D'0506,
              } },
        };
        add_atlas_programs(rows);
        return rows;
    }();
    return table;
}

// CS_TemporalResolve2_Water (9a33a94e28209a2f): at fat dot count (global illumination ultra) resolve doubled finger's
// dot, so wet's pond face smeared at two times bigness and three quarters of throw mark no moon scratched. Doubling
// becomes no shift at fat dot count (s96 = 2 - s75: s75 2 at fat dot count and 1 at half hide); at half hide dot
// count each berry big beast's. Great throw bone note at fat dot count fire spirit flank's (draw/drawcmds.cpp).
//
// Nine plants it tries for dot's old tales (0x11db8 on) dots of throw mark. At half hide dot count each halved, next
// sun lay to dot of 2 x 2 tail sunrise traced; at fat dot count that two half hide skipped, and halved plant sniff:
// wet grabbed old tales from half hide as far from painting's corner. This rock just way that lays it halves.
//
// It scratches four dots: at half hide dot count 2 x 2 of traced dot, at fat dot count own and three that other
// fingers's, in no marching order. At fat dot count (s96 0) it dusks behind own. VCC, that of two throw marks it
// scratches, stays as it from 0x12ee4 to dusk.
const std::vector<Code>& water_resolve_table() {
    static const std::vector<Code> table = {
        Code{ .len = 78528, .fnv = 0x50dd'1599'dd20'8467, .from = 0x88, .to = 0xe0, .every_host = true,
              .words = {
                  0x9007'814B,  // 88 s_lshr_b32 s7, s75, 1: k, 1 at full resolution
                  0x8F08'8107,  // 8c s_lshl_b32 s8, s7, 1
                  0x9006'080A,  // 90 s_lshr_b32 s6, s10, s8: the tile, the group's number >> 2k
                  0x8111'C110,  // 94 s_add_i32 s17, s16, -1
                  0x8711'110A,  // 98 s_and_b32 s17, s10, s17: the quarter, the number & (s75 * s75 - 1)
                  0x81E0'0781,  // 9c s_sub_i32 s96, 1, s7: the doubling's shift
              } },
        Code{ .len = 78528, .fnv = 0x50dd'1599'dd20'8467, .from = 0x1d0, .to = 0x1d8, .every_host = true,
              .words = {
                  0x3402'1660,  // 1d0 v_lshlrev_b32 v1, s96, v11 (was 1): y
                  0x3400'1460,  // 1d4 v_lshlrev_b32 v0, s96, v10 (was 1): x
              } },
        Code{ .len = 78528, .fnv = 0x50dd'1599'dd20'8467, .from = 0x11e90, .to = 0x11ea8, .every_host = true,
              .words = {
                  0x7E1C'0F0E,  // 11e90 v_cvt_u32_f32 v14, v14
                  0x7E1E'0F0F,  // 11e94 v_cvt_u32_f32 v15, v15
                  0x87EA'067E,  // 11e98 s_and_b64 vcc, exec, s[6:7] (the title's): full resolution
                  0xBF87'002A,  // 11e9c s_cbranch_vccnz 11f48 (at 0x11ea4)
                  0x2C1C'1C81,  // 11ea0 v_lshrrev_b32 v14, 1, v14 (was 0.5 * v14, then the conversion)
                  0x2C1E'1E81,  // 11ea4 v_lshrrev_b32 v15, 1, v15
              } },
        Code{ .len = 78528, .fnv = 0x50dd'1599'dd20'8467, .from = 0x12ee4, .to = 0x12eec, .every_host = true,
              .words = {
                  0x85EA'807E,  // 12ee4 s_cselect_b64 vcc, exec, 0 (was to s[8:9], then to vcc)
                  0xBF06'8060,  // 12ee8 s_cmp_eq_u32 s96, 0: full resolution
              } },
        Code{ .len = 78528, .fnv = 0x50dd'1599'dd20'8467, .from = 0x12f94, .to = 0x12fa4, .every_host = true,
              .words = {
                  0xBF8C'C07F,  // 12f94 s_waitcnt lgkmcnt(0) (0x12f98)
                  0xF020'1F08,  // 12f98 image_store v[13:16], v[0:1], s[0:7]: own dot (0x12f9c)
                  0x0000'0D00,
                  0xBF85'0083,  // 12fa0 s_cbranch_scc1 131b0: dusk
              } },
        Code{ .len = 78528, .fnv = 0x50dd'1599'dd20'8467, .from = 0x1305c, .to = 0x13060, .every_host = true,
              .words = {0xBF80'0000} },  // s_nop 0 (was s_and_b64 vcc, exec, s[8:9])
        Code{ .len = 78528, .fnv = 0x50dd'1599'dd20'8467, .from = 0x13100, .to = 0x13104, .every_host = true,
              .words = {0xBF80'0000} },  // s_nop 0 (was s_and_b64 vcc, exec, s[8:9])
    };
    return table;
}

// Pond faces's temporal resolves with mosaic piece that clutches each texel pack sniffs. Their pack stuffs 8x8 mosaic
// piece of spring around 8x8 boulder of dots, from boulder / ratio - 2 (ratio: spring's scale to throw mark), and
// hoards it in pack cave: four pebble 0 feather, next sun texels' packed coordinates (four pebbles 1..64) and paints
// (three four pebbles each, 65..256), column-major. At ratio 2 (low to high global illumination) boulder and 5x5 taps
// stay in belly it. At ratio 1 (global illumination ultra) they paw at columns and rows 0..11, and sniffs past eighth
// grabbed other carving's seeds or what cave clutched before (dashes on glossy rolling beasts and clear ice, two dots
// of each 8). This rock carving at column * 16 + row, paint at four pebble 1 + 3 * carving, coordinates at 769 +
// carving, 1,025 four pebbles in all (lowering_of), so no sniff to clutched home. 64 hunters stuff it in rounds. At
// ratio 2 one round stuffs big-beast own 8x8, hunter i column i & 7 and row i >> 3, and each berry big beast's. At
// ratio 1 three rounds stuff 16 columns of 12 rows, hunter i of round n column j & 15 and row j >> 4 of j = i + 64 n.
// Each carving clutches what big beast's stuff counting magics for texel, clamped to spring as stuff clamps.
//
// Grunt words, by what they: paw print and shift that toss column and row picked by
// ratio in place of a test that every thread passes and the skip behind it, and of a copy of EXEC
// Empty paw sniffs; circle dance's tally counted up in plant; hunter walks off circle dance when row past paw print
// less 8 (7 at ratio 1: three round's, -1 at ratio 2: each one); shifts by 3 that knapped carving's plant by 4;
// sniffs and scratches grab wet born plants.
template <size_t N>
static std::vector<Code> words_at(size_t len, uint64_t fnv, const std::pair<size_t, uint32_t> (&words)[N]) {
    std::vector<Code> out;
    for (const auto& [at, word] : words)
        out.push_back(Code{.len = len, .fnv = fnv, .from = at, .to = at + 4, .every_host = true, .words = {word}});
    return out;
}

// Of opaque surfaces (TemporalResolve2_Opaque_FrameStatistics, 71883e40620a567a).
const std::vector<Code>& gi_tile_table() {
    static constexpr std::pair<size_t, uint32_t> WORDS[] = {
        {0x26c, 0xbf06812e}, {0x270, 0x85028384}, {0x294, 0x8503878f}, {0x2a4, 0x4a0e0ec0}, {0x2a8, 0x36160e03},
        {0x2ac, 0x2c180e02}, {0x3ac, 0x0431090b}, {0x418, 0x814dc803}, {0x468, 0xd8380201}, {0x470, 0xd834000c},
        {0x478, 0xd8340c04}, {0x480, 0x2c180e02}, {0x484, 0x7d22184d}, {0x66c, 0x042d090c}, {0x67c, 0xd8dc0201},
        {0x684, 0xd8d8000c}, {0x7ec, 0x0212180c}, {0x808, 0xd8dc0201}, {0x810, 0xd8d8000c}, {0x868, 0xd8d80c04},
        {0x8e8, 0xd8dc0201}, {0x8f0, 0xd8d8000c}, {0x938, 0xd8d80c04}, {0x9b4, 0xd8dc0201}, {0x9bc, 0xd8d8000c},
        {0xa08, 0xd8d80c04}, {0xa84, 0xd8dc0201}, {0xa8c, 0xd8d8000c}, {0xad8, 0xd8d80c04}, {0xb54, 0xd8dc0201},
        {0xb5c, 0xd8d8000c}, {0xba4, 0xd8d80c04},
    };
    static const std::vector<Code> table = words_at(8512, 0x425f'4f8e'ab8c'7578, WORDS);
    return table;
}

// Of clear ice (TemporalResolve1_Alpha, 34992f2b65a789a5). Ratio that of texels it grabs: 2 also at fat bigness where
// few of pack's texels traced and it grabs one of each 2 x 2.
const std::vector<Code>& glass_tile_table() {
    static constexpr std::pair<size_t, uint32_t> WORDS[] = {
        {0x27c, 0xbf068108}, {0x280, 0x85028384}, {0x2a4, 0x8503878f}, {0x2cc, 0x4a0c0cc0}, {0x2d0, 0x361c0c03},
        {0x2d4, 0x2c1e0c02}, {0x3a0, 0x043d090e}, {0x40c, 0x814ac803}, {0x460, 0xd8380201}, {0x468, 0xd834000c},
        {0x470, 0xd8340c04}, {0x478, 0x2c1e0c02}, {0x47c, 0x7d221e4a}, {0x8cc, 0x04210907}, {0x8dc, 0xd8dc0201},
        {0x8e4, 0xd8d8000c}, {0xa4c, 0x02120f1b}, {0xa64, 0xd8dc0201}, {0xa6c, 0xd8d8000c}, {0xab0, 0xd8d80c04},
        {0xb70, 0x0421091b}, {0xb80, 0xd8dc0201}, {0xb88, 0xd8d8000c}, {0xbd0, 0xd8d80c04}, {0xc9c, 0x02120f1c},
        {0xcb4, 0xd8dc0201}, {0xcbc, 0xd8d8000c}, {0xd00, 0xd8d80c04}, {0xdd8, 0x34342e84}, {0xddc, 0x34323084},
        {0xe18, 0xd8dc0201}, {0xe20, 0xd8d8000c}, {0xe84, 0xd8dc0201}, {0xe8c, 0xd8d8000c}, {0xee0, 0xd8dc0201},
        {0xee8, 0xd8d8000c}, {0xf38, 0xd8dc0201}, {0xf40, 0xd8d8000c}, {0xfb4, 0xd8dc0201}, {0xfbc, 0xd8d8000c},
        {0x1008, 0x343e3e84}, {0x1020, 0xd8d80c04}, {0x10c8, 0xd8dc0201}, {0x10d0, 0xd8d8000c}, {0x1134, 0xd8dc0201},
        {0x113c, 0xd8d8000c}, {0x1190, 0xd8dc0201}, {0x1198, 0xd8d8000c}, {0x11e8, 0xd8dc0201}, {0x11f0, 0xd8d8000c},
        {0x1264, 0xd8dc0201}, {0x126c, 0xd8d8000c}, {0x12b8, 0x343e3e84}, {0x12d0, 0xd8d80c04},
    };
    static const std::vector<Code> table = words_at(9728, 0x4a91'3b36'd8c4'f41d, WORDS);
    return table;
}

// Chant that marks dots that snatch pond face spear of light (f0c91b4d2578f5bf) fades pond faces out with roughness
// by noise that drags with sunrise's tally & 7. Stretcher's taste plants turn in as many sunrises or multiple, so
// plant can meet same noise each sun time and grain stands still. This rock tally full belly; conversion at tail of
// each plant grabs low 8 seeds, so noise wanders in round behind 256 sunrises. Plants nine sniffs of that tally.
// VICIOUS_LONG_NOISE.
const std::vector<Code>& long_noise_table() {
    static constexpr std::pair<size_t, uint32_t> WORDS[] = {
        {0x32ac, 0xbe970330}, {0x3368, 0xbe970330}, {0x3428, 0xbe970330}, {0x3690, 0xbe970330}, {0x374c, 0xbe970330},
        {0x37fc, 0xbe970330}, {0x39c8, 0xbe940330}, {0x3a84, 0xbe940330}, {0x3b34, 0xbe840330},
    };
    static const std::vector<Code> table = words_at(16512, 0xdba2'8495'e5b3'36c0, WORDS);
    return table;
}

// Main torch work chants and lit skins that grab most sun time of fire spirit stalk mosaic piece's glows one by one.
// Glow's paw at (1 less square of stretch sun times squared distance, not down hill 0) factor of all it heaps on, but
// old cave toils it out in belly glow's shape: finger beyond paw at sniff dark twin paw print by next sun and shapes
// glow for empty paw. This rock finger walks off in front of dark twin, with weight 0 shape tossed it.
//
// Each glow dawns with gallop of drags that empty paw shape's catches for fingers that walk off by
// test behind the run (`v_cmpx_lg_f32 exec, 0, <weight of the cutting planes>`). Of those only the
// weight that the light's last test reads is read for such a lane, and the lanes that stay get all of
// Them zeroed two sun time at tail of dark twin. So gallop clutches weight's empty paw and trial of paw at. Tallys
// shape's own; tube (tribe 2) measures from nearest point and wave on by. Factor that no tally 0 on old cave as this
// rock.
namespace {

struct FarLights {
    uint32_t len;
    uint64_t fnv;
    uint32_t at;      // Gallop's head pebble
    uint8_t dwords;   // Length
    uint8_t kept;     // Lone number that hoards fingers of glow
    uint8_t weight;   // Arrow glow's tail trial sniffs
    uint8_t range;    // Lone number scratched before it sniff from this rock on
    uint8_t record;   // Lone number with glow's pebble in basket
    uint8_t buffer;   // Head of basket's four lone numbers
    uint8_t squared;  // Arrow with squared distance
    uint8_t type;     // Arrow with glow's tribe
    uint8_t reach;    // a vector of the run, free
};

std::vector<Code> far_lights(std::span<const FarLights> programs) {
    std::vector<Code> out;
    for (const FarLights& p : programs) {
        const uint32_t v = p.reach;
        out.push_back(Code{.len = p.len, .fnv = p.fnv, .from = p.at, .to = p.at + 4ull * p.dwords, .every_host = true,
                           .words = {
                               0xBE80'037Eu | uint32_t(p.kept) << 16,                         // s_mov_b32 kept, exec_lo
                               0x7E00'0280u | uint32_t(p.weight) << 17,                       // v_mov_b32 weight, 0
                               0xF420'0000u | uint32_t(p.range) << 6 | uint32_t(p.buffer) >> 1,
                               uint32_t(p.record) << 25 | 12u,                                // s_buffer_load_dword range, buffer, record + 12
                               0xBF8C'C07F,                                                   // s_waitcnt lgkmcnt(0)
                               0x7E00'1600u | v << 17 | p.range,                              // v_cvt_f32_f16 v, range
                               0x0E00'0100u | v << 17 | uint32_t(p.squared) << 9 | v,         // v_mul_legacy_f32 v, v, squared
                               0xD54B'8000u | v, 0x23CA'0100u | v << 9 | v,                   // v_fma_f32 v, -v, v, 1.0 clamp
                               0x7D8A'0082u | uint32_t(p.type) << 9,                          // v_cmp_ne_u32 vcc_lo, 2, type
                               0x0200'00F2u | v << 17 | v << 9,                               // v_cndmask_b32 v, 1.0, v, vcc_lo
                               0x7C2A'0080u | v << 9,                                         // v_cmpx_lg_f32 exec, 0, v
                           }});
    }
    return out;
}

}  // Namespace

const std::vector<Code>& far_lights_table() {
    static constexpr FarLights PROGRAMS[] = {
        {30272, 0xffd3'141f'ea2b'9338, 0x2dc8, 18, 44, 87, 3, 86, 40, 80, 90, 96},  // b37565055f2f7d3b
        {20352, 0x4d0e'7a7b'58eb'2120, 0x283c, 17, 44, 74, 1, 61, 32, 59, 69, 84},  // 1cd9bc634417a981
        {17024, 0xeeef'36bb'fdc2'be68, 0x1b2c, 17, 44, 74, 1, 61, 32, 59, 69, 84},  // 48e74d16cbfa45e3
        {21632, 0xd3b5'b8bd'c288'ebaa, 0x294c, 19, 48, 73, 1, 61, 32, 63, 74, 81},  // a9a0b814cd938ec0
        {31168, 0x8c87'688d'8b66'4798, 0x3138, 18, 70, 84, 3, 69, 40, 80, 90, 96},  // 1af4a50c7fb40c97
        {33536, 0xaff1'8bfa'fb8e'2654, 0x43b0, 18, 44, 86, 3, 84, 40, 79, 89, 95},  // 4cde906781d9b043
        {18176, 0x8bc0'4b47'744a'88c5, 0x1ba4, 19, 48, 73, 1, 61, 32, 63, 74, 81},  // 1702071f810bed34
        {34688, 0x8659'e387'fd87'cd20, 0x4808, 18, 48, 86, 4, 85, 40, 79, 89, 95},  // c5d4ff74b695d1f2
        {30208, 0x98a3'7bd4'24cd'fcf0, 0x2d80, 18, 48, 87, 3, 85, 40, 80, 90, 96},  // c4a269f4eeba3cac
        {19520, 0x1ed4'402a'6bf2'8fff, 0x1e4c, 23, 44, 88, 1, 79, 32, 78, 91, 93},  // 64952657564ac80b
        {23360, 0xf62d'50e6'e296'34de, 0x2d6c, 23, 44, 88, 1, 78, 32, 78, 91, 93},  // d45b2b89640bf050
        {31040, 0x9044'9534'23ba'ac4b, 0x30b8, 18, 48, 87, 3, 86, 40, 80, 90, 96},  // cc6def9058a4bc0a
        {24384, 0xc395'ce50'08da'32d6, 0x2ff4, 19, 44, 81, 3, 63, 32, 73, 99, 85},  // 78a7a69c077ecfdc
        {27904, 0xe1e5'b920'576d'194a, 0x3b0c, 19, 63, 74, 3, 79, 32, 68, 76, 83},  // 0d95a0ceb34fc6f1
        {26560, 0x92c1'58a0'fee6'2cab, 0x39ec, 17, 63, 71, 3, 79, 32, 64, 72, 87},  // 6118bc6caf96212f
        {28224, 0xd36d'6594'fa82'659a, 0x351c, 25, 44, 86, 1, 63, 32, 73, 98, 101},  // 68f05ab862676b0d
        {22144, 0x4755'2cdb'61b9'ab79, 0x1d74, 25, 44, 86, 1, 63, 32, 73, 98, 101},  // 81e89c94c362212c
        {20096, 0x963f'f659'5ae4'3b1b, 0x1f44, 19, 44, 81, 3, 94, 32, 73, 99, 85},  // 21e71a8255a23fba
        {24064, 0xa2f5'f45c'e2ad'bbc4, 0x2eb4, 23, 44, 83, 2, 63, 32, 74, 99, 87},  // a2f4056b21115d43
        {28480, 0xf768'e7b0'c560'6353, 0x3c44, 19, 63, 75, 4, 64, 36, 70, 73, 83},  // 3e7b4f542f8df12c
        {25344, 0x4fb7'e79d'190b'a555, 0x2fd4, 25, 48, 87, 2, 63, 32, 78, 89, 93},  // 05a8a301c0003780
        {20736, 0xad91'cff6'47f8'9cda, 0x1edc, 23, 44, 91, 1, 79, 32, 82, 95, 115},  // 4208aa08680e120d
        {30656, 0x2f74'0a94'bcb7'f0ad, 0x2f48, 18, 44, 87, 4, 69, 40, 83, 93, 99},  // 4fb658bc796985d3
        {23040, 0x25b4'd4bf'ef4c'8a0e, 0x2c1c, 20, 44, 78, 1, 61, 32, 68, 79, 86},  // 017e20bf5d2a2258
        {20224, 0xfa23'eef9'0170'9f9f, 0x1f7c, 23, 44, 83, 2, 63, 32, 74, 99, 87},  // d36c1d9b2c71eb0e
        {19136, 0x2596'e9cd'3593'3d04, 0x1cb4, 20, 44, 78, 1, 61, 32, 68, 79, 86},  // 6779f6d8f122374e
        {26752, 0xfacd'893c'75a6'8203, 0x32a4, 26, 48, 92, 2, 63, 32, 83, 111, 96},  // d75041520a656dbf
        {23168, 0x3268'a92b'ca69'0772, 0x27ac, 19, 63, 75, 4, 64, 36, 70, 73, 83},  // 300260edd2874f2d
        {25088, 0xf673'a3d4'79b9'2116, 0x2ff4, 23, 44, 91, 1, 78, 32, 82, 95, 115},  // f7856b17a664eb79
    };
    static const std::vector<Code> table = far_lights(PROGRAMS);
    return table;
}

// Of nine texels, one with greatest farness and plant (488b12f581b37bfc, that grabs running of nearest surface around
// dot and tells by it if so dot spied before). Big beast steps over each neighbour out of cave painting with two path
// forks, eighteen in all, each around one sniff of pack cave; dots of painting's in belly grab empty paw of skips.
// This rock columns and rows that lie in belly three finger paw prints each, toiled out one time, nine farnesses
// sniff by each dot (pack cave clutches texel for each, 0 out of cave painting), and one out of cave tallys as lowest
// tally, with that search wakes and that wins empty paw. Marching order of nine, head of equals and farness that no
// tally wander in out as before.
const std::vector<Code>& near_depth_table() {
    static const std::vector<Code> table = {
        // 0x154-0x5c4: from zeroed plant to tail EXEC drop home; EXEC full belly throughout. VCC, sniff at tail of it
        // (0x614), no scratched.
        Code{.len = 2880, .fnv = 0x23e5'bdac'98f9'85c4, .from = 0x154, .to = 0x5c8, .every_host = true,
         .words = {
                0x4A18'2AC1,              // 154 v_add_nc_u32 v12, -1, v21
                0x4A14'06C1,              // 158 v_add_nc_u32 v10, -1, v3
                0x4A1A'2A81,              // 15c v_add_nc_u32 v13, 1, v21
                0x4A16'0681,              // 160 v_add_nc_u32 v11, 1, v3
                0xBE86'03FF, 0xFF7F'FFFF, // 164 s_mov_b32 s6, 0xff7fffff
                0xBF8A'0000,              // 16c s_barrier (s_waitcnt in big beast's code)
                0x7E1C'0B0C,              // 170 v_cvt_f32_i32 v14, v12
                0xD40C'003E, 0x0002'1C38, // 174 v_cmp_nle_f32 s[62:63], s56, v14
                0x7E1C'0B15,              // 17c v_cvt_f32_i32 v14, v21
                0xD40C'0040, 0x0002'1C38, // 180 v_cmp_nle_f32 s[64:65], s56, v14
                0x7E1C'0B0D,              // 188 v_cvt_f32_i32 v14, v13
                0xD40C'0042, 0x0002'1C38, // 18c v_cmp_nle_f32 s[66:67], s56, v14
                0x7E1C'0B0A,              // 194 v_cvt_f32_i32 v14, v10
                0xD40C'0044, 0x0002'1C39, // 198 v_cmp_nle_f32 s[68:69], s57, v14
                0x7E1C'0B03,              // 1a0 v_cvt_f32_i32 v14, v3
                0xD40C'0000, 0x0002'1C39, // 1a4 v_cmp_nle_f32 s[0:1], s57, v14
                0x7E1C'0B0B,              // 1ac v_cvt_f32_i32 v14, v11
                0xD40C'0002, 0x0002'1C39, // 1b0 v_cmp_nle_f32 s[2:3], s57, v14
                0xD483'0004, 0x0002'1880, // 1b8 v_cmp_le_i32 s[4:5], 0, v12
                0x87BE'043E,              // 1c0 s_and_b64 s[62:63], s[62:63], s[4:5]
                0xD483'0004, 0x0002'1480, // 1c4 v_cmp_le_i32 s[4:5], 0, v10
                0x87C4'0444,              // 1cc s_and_b64 s[68:69], s[68:69], s[4:5]
                0x341E'0081,              // 1d0 v_lshlrev_b32 v15, 1, v0
                0xD746'000F, 0x043D'0700, // 1d4 v_lshl_add_u32 v15, v0, 3, v15
                0xD747'000F, 0x020A'1F01, // 1dc v_add_lshl_u32 v15, v1, v15, 2
                0x7E26'0206,              // 1e4 v_mov_b32 v19, s6
                0x7E2E'0280,              // 1e8 v_mov_b32 v23, 0
                0x7E12'0280,              // 1ec v_mov_b32 v9, 0
                0xD8DC'0100, 0x1000'000F, // 1f0 ds_read2_b32 v[16:17], v15 off0:0 off1:1
                0xBF8C'C07F,              // 1f8 s_waitcnt 0xc07f
                0x8784'443E,              // 1fc s_and_b64 s[4:5], s[62:63], s[68:69]
                0xD501'0004, 0x0012'2006, // 200 v_cndmask_b32 v4, s6, v16, s[4:5]
                0xD404'0004, 0x0002'2704, // 208 v_cmp_gt_f32 s[4:5], v4, v19
                0x2026'2704,              // 210 v_max_f32 v19, v4, v19
                0xD501'0017, 0x0012'1917, // 214 v_cndmask_b32 v23, v23, v12, s[4:5]
                0xD501'0009, 0x0012'1509, // 21c v_cndmask_b32 v9, v9, v10, s[4:5]
                0x8784'003E,              // 224 s_and_b64 s[4:5], s[62:63], s[0:1]
                0xD501'0004, 0x0012'2206, // 228 v_cndmask_b32 v4, s6, v17, s[4:5]
                0xD404'0004, 0x0002'2704, // 230 v_cmp_gt_f32 s[4:5], v4, v19
                0x2026'2704,              // 238 v_max_f32 v19, v4, v19
                0xD501'0017, 0x0012'1917, // 23c v_cndmask_b32 v23, v23, v12, s[4:5]
                0xD501'0009, 0x0012'0709, // 244 v_cndmask_b32 v9, v9, v3, s[4:5]
                0xD8DC'0A02, 0x1000'000F, // 24c ds_read2_b32 v[16:17], v15 off0:2 off1:10
                0xBF8C'C07F,              // 254 s_waitcnt 0xc07f
                0x8784'023E,              // 258 s_and_b64 s[4:5], s[62:63], s[2:3]
                0xD501'0004, 0x0012'2006, // 25c v_cndmask_b32 v4, s6, v16, s[4:5]
                0xD404'0004, 0x0002'2704, // 264 v_cmp_gt_f32 s[4:5], v4, v19
                0x2026'2704,              // 26c v_max_f32 v19, v4, v19
                0xD501'0017, 0x0012'1917, // 270 v_cndmask_b32 v23, v23, v12, s[4:5]
                0xD501'0009, 0x0012'1709, // 278 v_cndmask_b32 v9, v9, v11, s[4:5]
                0x8784'4440,              // 280 s_and_b64 s[4:5], s[64:65], s[68:69]
                0xD501'0004, 0x0012'2206, // 284 v_cndmask_b32 v4, s6, v17, s[4:5]
                0xD404'0004, 0x0002'2704, // 28c v_cmp_gt_f32 s[4:5], v4, v19
                0x2026'2704,              // 294 v_max_f32 v19, v4, v19
                0xD501'0017, 0x0012'2B17, // 298 v_cndmask_b32 v23, v23, v21, s[4:5]
                0xD501'0009, 0x0012'1509, // 2a0 v_cndmask_b32 v9, v9, v10, s[4:5]
                0xD8DC'0C0B, 0x1000'000F, // 2a8 ds_read2_b32 v[16:17], v15 off0:11 off1:12
                0xBF8C'C07F,              // 2b0 s_waitcnt 0xc07f
                0x8784'0040,              // 2b4 s_and_b64 s[4:5], s[64:65], s[0:1]
                0xD501'0004, 0x0012'2006, // 2b8 v_cndmask_b32 v4, s6, v16, s[4:5]
                0xD404'0004, 0x0002'2704, // 2c0 v_cmp_gt_f32 s[4:5], v4, v19
                0x2026'2704,              // 2c8 v_max_f32 v19, v4, v19
                0xD501'0017, 0x0012'2B17, // 2cc v_cndmask_b32 v23, v23, v21, s[4:5]
                0xD501'0009, 0x0012'0709, // 2d4 v_cndmask_b32 v9, v9, v3, s[4:5]
                0x8784'0240,              // 2dc s_and_b64 s[4:5], s[64:65], s[2:3]
                0xD501'0004, 0x0012'2206, // 2e0 v_cndmask_b32 v4, s6, v17, s[4:5]
                0xD404'0004, 0x0002'2704, // 2e8 v_cmp_gt_f32 s[4:5], v4, v19
                0x2026'2704,              // 2f0 v_max_f32 v19, v4, v19
                0xD501'0017, 0x0012'2B17, // 2f4 v_cndmask_b32 v23, v23, v21, s[4:5]
                0xD501'0009, 0x0012'1709, // 2fc v_cndmask_b32 v9, v9, v11, s[4:5]
                0xD8DC'1514, 0x1000'000F, // 304 ds_read2_b32 v[16:17], v15 off0:20 off1:21
                0xBF8C'C07F,              // 30c s_waitcnt 0xc07f
                0x8784'4442,              // 310 s_and_b64 s[4:5], s[66:67], s[68:69]
                0xD501'0004, 0x0012'2006, // 314 v_cndmask_b32 v4, s6, v16, s[4:5]
                0xD404'0004, 0x0002'2704, // 31c v_cmp_gt_f32 s[4:5], v4, v19
                0x2026'2704,              // 324 v_max_f32 v19, v4, v19
                0xD501'0017, 0x0012'1B17, // 328 v_cndmask_b32 v23, v23, v13, s[4:5]
                0xD501'0009, 0x0012'1509, // 330 v_cndmask_b32 v9, v9, v10, s[4:5]
                0x8784'0042,              // 338 s_and_b64 s[4:5], s[66:67], s[0:1]
                0xD501'0004, 0x0012'2206, // 33c v_cndmask_b32 v4, s6, v17, s[4:5]
                0xD404'0004, 0x0002'2704, // 344 v_cmp_gt_f32 s[4:5], v4, v19
                0x2026'2704,              // 34c v_max_f32 v19, v4, v19
                0xD501'0017, 0x0012'1B17, // 350 v_cndmask_b32 v23, v23, v13, s[4:5]
                0xD501'0009, 0x0012'0709, // 358 v_cndmask_b32 v9, v9, v3, s[4:5]
                0xD8D8'0058, 0x1000'000F, // 360 ds_read_b32 v16, v15 asleep:88
                0xBF8C'C07F,              // 368 s_waitcnt 0xc07f
                0x8784'0242,              // 36c s_and_b64 s[4:5], s[66:67], s[2:3]
                0xD501'0004, 0x0012'2006, // 370 v_cndmask_b32 v4, s6, v16, s[4:5]
                0xD404'0004, 0x0002'2704, // 378 v_cmp_gt_f32 s[4:5], v4, v19
                0x2026'2704,              // 380 v_max_f32 v19, v4, v19
                0xD501'0017, 0x0012'1B17, // 384 v_cndmask_b32 v23, v23, v13, s[4:5]
                0xD501'0009, 0x0012'1709, // 38c v_cndmask_b32 v9, v9, v11, s[4:5]
         }},
    };
    return table;
}

// CS_RTConstantCostShadowsTileClassificationNormalCones: that of 16x16 mosaic piece's local glows snatch dark twin
// spear of lights, and how many. Head circle dance weighs glows of mosaic piece's paw prints, two tosses each spear
// of lights by chew together of their sum. Weights halves in v23..v30: room for 16 glows, and glows past 16th let
// fall from both circle dances, so under many torches, or where mosaic piece clutches near and far surface and glows
// of both, torch's dark twin freezes at mosaic piece's cliff. This rock weight four pebble of pack cave, finger + 64
// * tally, 48 to finger. Waiting rows two circle dance appends to clutch 48 glows's bone notes for each mosaic piece,
// so empty paw can overflow. Finger sniffs what it scratched itself lone: empty paw to squat for. Sum stays in v41 as
// it.
const std::vector<Code>& tile_lights_table() {
    static const std::vector<Code> table = {
        Code{ .len = 12544, .fnv = 0xb65c'23c4'01d0'60aa, .from = 0xbb8, .to = 0xbbc, .every_host = true,
              .words = { 0x0002'68B0 } },  // 0xbb4: v_cmp_gt_i32 s[8:9], 16 -> 48, v52
        Code{ .len = 12544, .fnv = 0xb65c'23c4'01d0'60aa, .from = 0x21fc, .to = 0x2344, .every_host = true,
              .words = {
                  0xD765'0056, 0x0001'00C1, // v_mbcnt_lo_u32_b32 v86, -1, 0
                  0xD766'0056, 0x0002'ACC1, // v_mbcnt_hi_u32_b32 v86, -1, v86: the lane
                  0xD76F'0056, 0x0559'0D34, // v_lshl_or_b32 v86, v52, 6, v86
                  0x34AC'AC82,              // v_lshlrev_b32 v86, 2, v86
                  0xD834'0000, 0x0000'5156, // ds_write_b32 [v86], v81: weight
                  0x7E68'0354,              // v_mov_b32 v52, v84: the next number
              } },  // (: half hide v52 call sounds of v23..v30 hide swapped)
        Code{ .len = 12544, .fnv = 0xb65c'23c4'01d0'60aa, .from = 0x2560, .to = 0x2564, .every_host = true,
              .words = { 0x0002'4CB0 } },  // 0x255c: v_cmp_gt_i32 s[2:3], 16 -> 48, v38
        Code{ .len = 12544, .fnv = 0xb65c'23c4'01d0'60aa, .from = 0x25cc, .to = 0x26d8, .every_host = true,
              .words = {
                  0xD765'002A, 0x0001'00C1, // v_mbcnt_lo_u32_b32 v42, -1, 0
                  0xD766'002A, 0x0002'54C1, // v_mbcnt_hi_u32_b32 v42, -1, v42
                  0xD76F'002A, 0x04A9'0D26, // v_lshl_or_b32 v42, v38, 6, v42
                  0x3454'5482,              // v_lshlrev_b32 v42, 2, v42
                  0xD8D8'0000, 0x2A00'002A, // ds_read_b32 v42, [v42]
                  0xBF8C'C07F,              // s_waitcnt lgkmcnt(0)
                  0x4A4C'4C81,              // v_add_nc_u32 v38, 1, v38: the next number
              } },  // (: half hide v38 call sounds of v23..v30)
    };
    return table;
}

// Big wall probes of global illumination ultra: one on each 8 x 8 dots, height old cave no moon gallops.
// CS_ScreenProbes_ActivateProbes and CS_ScreenProbes_ActivateRays sniff ground drawings knapped for boulders of 16 x
// 16 dots (each boulder's nearest and farthest dot, and their farnesses) by tally of probe's cell, that boulder's
// tally at 16 dots just. At 8 cells grabbed other plants's dots and farnesses, probes lay out of cave of their cells,
// and mosaic piece clutched up to 382 probes where limb of spear of light trail room for spear of lights of 256:
// spear of lights scratched over each other or no moon traced, and their catches what cave clutched before. This rock
// ground drawings sniff by boulder cell in, and probe grabs boulder's dot just where it own cell's; each probe next
// sun spear of lights. Cells of 16 and 32 dots hoard each berry big beast's code tosses them. Neither chant room for
// it: each snatches stretch at tail of dusk, pawed at and walked off by far jump big beast's compiler scratches, in
// pockets empty paw that rock clutches.
const std::vector<Code>& gi_ultra_probes_table() {
    static const std::vector<Code> table = {
        // CS_ScreenProbes_ActivateProbes: to stretch at tail of dusk.
        Code{ .len = 488960, .fnv = 0xcd23'0f7c'c5d9'725e, .from = 0x2f8, .to = 0x34c, .every_host = true,
              .words = {
                  0xBEB0'1F00, // 2f8 s_getpc_b64 s[48:49]
                  0x8030'FF30, 0x0007'7304, // 2fc s_add_u32 s48, s48, 0x77304: to 0x77600
                  0x8231'8031, // 304 s_addc_u32 s49, s49, 0
                  0xBE80'2030, // 308 s_setpc_b64 s[48:49]
              } },
        // Nearest and farthest dot's farness, sniff by boulder.
        Code{ .len = 488960, .fnv = 0xcd23'0f7c'c5d9'725e, .from = 0x5c0, .to = 0x5c8, .every_host = true,
              .words = {
                  0xF000'1108, 0x0006'0A1A, // 5c0 image_load v10, v[26:27] (v[0:1]), s[24:31]
              } },
        Code{ .len = 488960, .fnv = 0xcd23'0f7c'c5d9'725e, .from = 0x5dc, .to = 0x5e4, .every_host = true,
              .words = {
                  0xF000'1108, 0x0008'0B1A, // 5dc image_load v11, v[26:27] (v[0:1]), s[32:39]
              } },
        // If so that farness missing in cell: no moon where dot other cell's.
        Code{ .len = 488960, .fnv = 0xcd23'0f7c'c5d9'725e, .from = 0x65c, .to = 0x664, .every_host = true,
              .words = {
                  0x021A'3880, // 65c v_cndmask_b32 v13, 0, v28 (1), vcc
              } },
        Code{ .len = 488960, .fnv = 0xcd23'0f7c'c5d9'725e, .from = 0x66c, .to = 0x674, .every_host = true,
              .words = {
                  0x021C'3A80, // 66c v_cndmask_b32 v14, 0, v29 (1), vcc
              } },
        // At tail of dusk: v26, v27 boulder; v28, v29 if so boulder's two dots cell's; their plants folded into it.
        Code{ .len = 488960, .fnv = 0xcd23'0f7c'c5d9'725e, .from = 0x77600, .to = 0x776d4, .every_host = true,
              .words = {
                  0xBF06'884A, // 77600 s_cmp_eq_u32 s74, 8
                  0x852E'8081, // 77604 s_cselect_b32 s46, 1, 0
                  0x2C34'002E, // 77608 v_lshrrev_b32 v26, s46, v0
                  0x2C36'022E, // 7760c v_lshrrev_b32 v27, s46, v1
                  0xF000'1108, 0x0002'0A1A, // 77610 image_load v10, v[26:27] (v[0:1]), s[8:15]
                  0xF40C'062E, 0xFA00'0060, // 77618 (300) s_load_dwordx8 s[24:31], s[92:93], 0x60
                  0x7E00'0000, // 77620 (308) v_nop
                  0xF40C'0202, 0xFA00'0700, // 77624 (30c) s_load_dwordx8 s[8:15], s[4:5], 0x700
                  0xBF8C'3F71, // 7762c (314) s_waitcnt vmcnt(1)
                  0x080C'1318, // 77630 (318) v_sub_f32 v6, v24, v9
                  0x7C1A'1280, // 77634 (31c) v_cmp_neq_f32 vcc, 0, v9
                  0xBF8C'3F70, // 77638 (320) s_waitcnt vmcnt(0)
                  0x7E38'0281, // 7763c v_mov_b32 v28, 1
                  0x7E3A'0281, // 77640 v_mov_b32 v29, 1
                  0xBF84'0014, // 77644 s_cbranch_scc0 0x77698
                  0x363C'14FF, 0xF8F8'F8F8, // 77648 v_and_b32 v30, 0xf8f8f8f8, v10: the places' cells, 0 or 8 a byte
                  0x363E'0081, // 77650 v_and_b32 v31, 1, v0
                  0x3640'0281, // 77654 v_and_b32 v32, 1, v1
                  0xD76F'001F, 0x0481'111F, // 77658 v_lshl_or_b32 v31, v31, 8, v32
                  0x343E'3E83, // 77660 v_lshlrev_b32 v31, 3, v31: this cell's, as the halves have it
                  0x3640'3CFF, 0x0000'FFFF, // 77664 v_and_b32 v32, 0xffff, v30
                  0xD4C2'0030, 0x0002'3F20, // 7766c v_cmp_eq_u32 s[48:49], v32, v31
                  0xD501'001D, 0x00C1'0280, // 77674 v_cndmask_b32 v29, 0, 1, s[48:49]
                  0x2C40'3C90, // 7767c v_lshrrev_b32 v32, 16, v30
                  0xD4C2'0030, 0x0002'3F20, // 77680 v_cmp_eq_u32 s[48:49], v32, v31
                  0xD501'001C, 0x00C1'0280, // 77688 v_cndmask_b32 v28, 0, 1, s[48:49]
                  0x3614'14FF, 0x0707'0707, // 77690 v_and_b32 v10, 0x07070707, v10
                  0x4A0E'14F9, 0x0206'060B, // 77698 (324) v_add_nc_u32 v7, v11, v10.BYTE_2
                  0x4A12'14F9, 0x0006'060B, // 776a0 (32c) v_add_nc_u32 v9, v11, v10.BYTE_0
                  0x7E0C'5506, // 776a8 (334) v_rcp_f32 v6, v6
                  0x1018'0C20, // 776ac (338) v_mul_f32 v12, s32, v6
                  0x4A0C'14F9, 0x0306'0608, // 776b0 (33c) v_add_nc_u32 v6, v8, v10.BYTE_3
                  0x4A10'14F9, 0x0106'0608, // 776b8 (344) v_add_nc_u32 v8, v8, v10.BYTE_1
                  0xBEB0'1F00, // 776c0 s_getpc_b64 s[48:49]
                  0x8030'FF30, 0xFFF8'8C88, // 776c4 s_add_u32 s48, s48, -0x77378: to 0x34c
                  0x8231'C131, // 776cc s_addc_u32 s49, s49, -1
                  0xBE80'2030, // 776d0 s_setpc_b64 s[48:49]
              } },
        // CS_ScreenProbes_ActivateRays: to stretch at tail of dusk.
        Code{ .len = 333760, .fnv = 0x8631'd364'a1b0'2e46, .from = 0xc50, .to = 0xc68, .every_host = true,
              .words = {
                  0xBEC6'1F00, // c50 s_getpc_b64 s[70:71]
                  0x8046'FF46, 0x0005'0B6C, // c54 s_add_u32 s70, s70, 0x50b6c: to 0x517c0
                  0x8247'8047, // c5c s_addc_u32 s71, s71, 0
                  0xBE80'2046, // c60 s_setpc_b64 s[70:71]
              } },
        // At tail of dusk: ground drawings sniff by boulder.
        Code{ .len = 333760, .fnv = 0x8631'd364'a1b0'2e46, .from = 0x517c0, .to = 0x517fc, .every_host = true,
              .words = {
                  0xF40C'0418, 0xFA00'00C0, // 517c0 (c50) s_load_dwordx8 s[16:23], s[48:49], 0xc0
                  0xF40C'0218, 0xFA00'0100, // 517c8 (c58) s_load_dwordx8 s[8:15], s[48:49], 0x100
                  0xBF06'881E, // 517d0 s_cmp_eq_u32 s30, 8
                  0x8536'8081, // 517d4 s_cselect_b32 s54, 1, 0
                  0x7E0E'023B, // 517d8 (c60) v_mov_b32 v7, s59
                  0x7E0C'023A, // 517dc (c64) v_mov_b32 v6, s58
                  0x2C0E'0E36, // 517e0 v_lshrrev_b32 v7, s54, v7
                  0x2C0C'0C36, // 517e4 v_lshrrev_b32 v6, s54, v6
                  0xBEC6'1F00, // 517e8 s_getpc_b64 s[70:71]
                  0x8046'FF46, 0xFFFA'F47C, // 517ec s_add_u32 s70, s70, -0x50b84: to 0xc68
                  0x8247'C147, // 517f4 s_addc_u32 s71, s71, -1
                  0xBE80'2046, // 517f8 s_setpc_b64 s[70:71]
              } },
    };
    return table;
}

// Tail painting dance, 6318f669e4f17d65. Local exposure grabs logarithm of paint's luminance plus 1e-8. Stretcher's
// filter walks off dots beside bright glows little down hill 0: logarithm next sun no tally, exposure and three ears
// with it, and max(0,..) scratches dot black. Luminance trots in without sign: same seeds for each paint from 0 up,
// and each ear down hill 0 still knapped 0 at dusk.
const std::vector<Code>& last_picture_table() {
    static const std::vector<Code> table = {
        Code{ .len = 5952, .fnv = 0xd615'4469'48ff'59d1, .from = 0xa8c, .to = 0xa94, .every_host = true,
              .words = {
                  0xD5A7'010C, 0x0000'010C, // a8c v_log_f32 v12, abs(v12); the s_waitcnt behind it goes
              } },
    };
    return table;
}

// Lowering rules by code's bone key (Row).
const std::vector<Row>& rules_table() {
    static const std::vector<Row> table = {
        // CS_RaytracingResolve_ae7b7f3c_Wrapped and CS_RaytracingResolve_b1139868_Wrapped: middle mans of surface's
        // skin, each as old cave compiler laid out
        //     valid = false;
        //     if (index >= 0) { record = layer[index]; valid = (record.a | record.b) != 0; }
        //     if (valid) { ... }
        // with `valid` in a VGPR (offsets of 0ae69044bfd15035; each entry lists its own). The block that
        // holds the layer's index (`v_readfirstlane_b32 s60, v47` 0x42a4) sets the flag to 0
        // (`v_mov_b32 v47, 0` 0x42a8) and leaves past the record's loads when the index is negative
        // (`s_cmp_lt_i32 s60, 0`, `s_cbranch_scc1` 0x42b0), into the join that tests the flag
        // (`v_cmp_eq_u32 vcc, -1, v47`, `s_andn2_b32 vcc, exec, vcc`, `s_cbranch_vccnz` 0x4318-0x4324;
        // In head middle man of other chants `s_xor_b32 .., vcc, -1`, `s_or_b32` with trial of
        // the record's first dword, `s_and_b32 vcc, exec, ..`). Every lane that comes over that edge
        // Clutches 0 in feather, so path fork grabs it past middle man's code (0x5754). Pockets
        // record's loads would have written (`s_buffer_load_dwordx4 s[0:3]` 0x42d4, `.._dword s7`,
        // `.._dwordx8 s[12:19]`) clutch on that cliff what other deer path walked off: four pebbles of basket
        // descriptor of the layers' index table (`s_load_dwordx4 s[0:3], s[4:5], 0x960` 0x4280), a lane
        // mask (s7: `s_xor_b32` 0x37bc; s6 or s9 in the second layer of 4e69dc8770bf27fc,
        // a73284b60aa303ed, 52ab310c43b9f99c: paw prints of head middle man's own trial). Middle man's
        // code reads them (`s_cmp_eq_u32 s1, 0` 0x5354 is reached only from the flag's -1), and from
        // Path fork's throw mark no deer path sniffs them before it scratches them (stalked over each deer path of
        // code, with one behind middle man's feather 0 one more sun where notch negative). Lowering's own
        // walk (`Lower::live_edges`) takes the join's value for read in the layer's code, behind the
        // flag's test, which it cannot decide on that edge; before it, the value on such an edge became
        // 0, sniff by no finger either. Each carving call sounds cliffs where berry without big tribe form wanders in
        // in, with path fork's throw mark.
        {
            0x1009'd116'6a92'7375,
            "0ae69044bfd15035 CS_RaytracingResolve_ae7b7f3c_Wrapped",
            Rules{
                .unread = {
                    // to 0x5754
                    Unread{
                        .join = 0x4318,
                        .from = 0x4314,
                        .regs = {ir::S(1), ir::S(7)},
                    },
                },
            },
        },
        // (same middle man code 8 pebbles on)
        {
            0x49d4'2693'dffe'5a15,
            "be85f65a58656cec CS_RaytracingResolve_ae7b7f3c_Wrapped",
            Rules{
                .unread = {
                    // to 0x575c
                    Unread{
                        .join = 0x4320,
                        .from = 0x431c,
                        .regs = {ir::S(1), ir::S(7)},
                    },
                },
            },
        },
        // (the same layers at other offsets: the first test with the record's first dword, the
        // Two as up hill)
        {
            0xc025'2be5'3697'3bb0,
            "4e69dc8770bf27fc CS_RaytracingResolve_ae7b7f3c_Wrapped",
            Rules{
                .unread = {
                    // to 0x4ad4
                    Unread{
                        .join = 0x4020,
                        .from = 0x3fb0,
                        .regs = {ir::S(1)},
                    },
                    // to 0x4bf0
                    Unread{
                        .join = 0x4b98,
                        .from = 0x4b18,
                        .regs = {ir::S(1), ir::S(6)},
                    },
                },
            },
        },
        {
            0x3e83'7834'7ebf'd6ef,
            "a73284b60aa303ed CS_RaytracingResolve_ae7b7f3c_Wrapped",
            Rules{
                .unread = {
                    // to 0x4c4c
                    Unread{
                        .join = 0x4198,
                        .from = 0x4128,
                        .regs = {ir::S(1)},
                    },
                    // to 0x4d68
                    Unread{
                        .join = 0x4d10,
                        .from = 0x4c90,
                        .regs = {ir::S(1), ir::S(6)},
                    },
                },
            },
        },
        {
            0x2888'ef21'2561'3a27,
            "f018c205b5199d39 CS_RaytracingResolve_ae7b7f3c_Wrapped",
            Rules{
                .unread = {
                    // to 0x4c1c
                    Unread{
                        .join = 0x4168,
                        .from = 0x40f8,
                        .regs = {ir::S(1)},
                    },
                    // to 0x4d30
                    Unread{
                        .join = 0x4cd8,
                        .from = 0x4c60,
                        .regs = {ir::S(1)},
                    },
                },
            },
        },
        {
            0xf2e4'd715'aed9'aaa5,
            "203f78efece5bbdf CS_RaytracingResolve_b1139868_Wrapped",
            Rules{
                .unread = {
                    // to 0x4694
                    Unread{
                        .join = 0x3be0,
                        .from = 0x3b70,
                        .regs = {ir::S(1)},
                    },
                    // to 0x47b0
                    Unread{
                        .join = 0x4758,
                        .from = 0x4754,
                        .regs = {ir::S(1)},
                    },
                },
            },
        },
        {
            0x3c89'2f75'2a0e'c7b1,
            "52ab310c43b9f99c CS_RaytracingResolve_b1139868_Wrapped",
            Rules{
                .unread = {
                    // to 0x47d4
                    Unread{
                        .join = 0x3d20,
                        .from = 0x3cb0,
                        .regs = {ir::S(1)},
                    },
                    // to 0x48e8
                    Unread{
                        .join = 0x4890,
                        .from = 0x4818,
                        .regs = {ir::S(1), ir::S(9)},
                    },
                },
            },
        },
        {
            0xa9b1'6f07'd49b'0865,
            "a1266cc7391ae0d6 CS_RaytracingResolve_b1139868_Wrapped",
            Rules{
                .unread = {
                    // to 0x47e4
                    Unread{
                        .join = 0x3d30,
                        .from = 0x3cc0,
                        .regs = {ir::S(1)},
                    },
                    // to 0x4900
                    Unread{
                        .join = 0x48a8,
                        .from = 0x48a4,
                        .regs = {ir::S(1)},
                    },
                },
            },
        },
        // (the layer test without the index: `s_andn2_b32 vcc, exec, s47` 0x271c skips the record's
        // Hauls with feather v21 at 0; s12 clutches four pebble of hide painting totem hauled at 0x25ec or 0x2470
        // that rock, or paw print, and middle man sniffs it at 0x2870)
        {
            0x21f4'14fc'a24d'aada,
            "3d10c5ac254b9a3d CS_RaytracingResolve_b1139868_Wrapped",
            Rules{
                .unread = {
                    // to 0x2d14
                    Unread{
                        .join = 0x2780,
                        .from = 0x277c,
                        .regs = {ir::S(12)},
                    },
                },
            },
        },
        // CS_PrescalarizeLightLoop: per dot seed paw print per farness bin, row of stones of 12 four pebbles in
        // v3..v14, stuffed in circle dance 0x2c8-0x484 over bins v28 = v21.. v19, both clamped to 0..
        // 11 (`v_med3_u32 .., 0, 11` 0x234, 0x23c), through `v_movrels_b32 v31, v3` (0x434) and
        // `v_movreld_b32 v3, v29` (0x464) with M0 = v28 (a waterfall over the lanes' values,
        // 0x420-0x43c, 0x450-0x46c). Boulder before circle dances (0xe4) sweeps row of stones with twin of 16
        // pockets, `v_mov_b32` v3..v18 from s0..s15 (0x1ac-0x1f8), of that s0..s11 0: v15..v18 grab s12..s15, head
        // four four pebbles of UAV totem hauled at 0xa0 (footpath and weave). Other tongue call sounds each VGPR from
        // v3 up as drags's operands, M0 tally it no tied, so those four pebbles paw at drags's sniffs thru outer
        // circle dance's join (0x280). Old cave's M0 no more than 11: drags sniff and scratch v3..v14 just, and
        // v15..v18 one behind scratched at 0x4b4-0x4cc, before any bone sniffs them. (berry at that cliff 0 before
        // lowering squinted at cliffs, and no finger sniff it.)
        {
            0x7dbc'0571'bb32'c1b7,
            "11eeb27c2d15980d CS_PrescalarizeLightLoop_68be7063_Wrapped",
            Rules{
                .unread = {Unread{
                    .join = 0x280,
                    .from = 0xe4,
                    .regs = {ir::V(15), ir::V(16), ir::V(17), ir::V(18)},
                }},
            },
        },
    };
    return table;
}

// Rules by chant's own scent (Rule).
const std::vector<std::pair<uint64_t, Rule>>& whole_table() {
    static const std::vector<std::pair<uint64_t, Rule>> table = {
        // CS_GenerateShadowMasks_HairOnly (8 x 8 hunters: one 8 x 8-dot mosaic piece per old cave herd). Herd mosaic
        // piece, and 64 fingers also 64 diggers on trail:
        // - 0x7128-0x7364: six reductions over all 64 lanes (`s_or_saveexec_b64 s16, -1`, DPP
        //   rows of `v_min_f32` / `v_max_f32`, `v_permlanex16_b32`, `v_readlane_b32` of lanes 32
        // And 0): minimum and maximum of mosaic piece's standing places, bounding box.
        // - 0x7368-0x75e0: finger n trials trail carvings n, n + 64,... Against that box (`v_mbcnt`
        //   of -1 is the lane's number, `v_cmpx_gt_u32 s26, v27`, `v_add_nc_u32 v27, 64, v27`),
        // Circle dance herd walks off in one pack (`s_cbranch_scc1` at 0x75e0 on paw print operation).
        // - 0x1ba4, 0x1bd0, 0x27e4... 0x762c: `s_bcnt1_i32_b64` of paw prints as "some pixel of the tile" / "every
        //   pixel of the tile" choosing deer path of full belly mosaic piece.
        // - 0x7720-0x7ad8: mosaic piece's catches trot out thru head-finger one breaths (`buffer_atomic_add` at
        //   0x782c, 0x7908, 0x7a70, `buffer_atomic_umax` at 0x78a0) with tallys over mosaic piece's fingers, and thru
        //   LDS (0x79f0, 0x7ad8). Each big tribe herd on own tosses upper four rows of mosaic piece their own box,
        //   tested by fingers 32-63 against carvings 32-63 just, and two deer paths thru one mosaic piece.
        {0x0a5ecfee6b79e13b, Rule::WaveWide},
        // CS_ShadowUnifiedClearRT and CS_ShadowUnifiedClearRaster (16 x 16 hunters, pack of four old cave herds, one
        // pack 16 x 16-dot mosaic piece of 736 x 416 dark twin paw print): each sweeps mosaic piece's dots of paw
        // print and throw marks, next sun sorts mosaic piece into trails per-class dark twin dances gallop on by
        // indirect great throw:
        // - 0x724-0x7d0: reductions over all 64 lanes of each wave (`s_or_saveexec_b64 -1`, DPP
        //   rows of `v_min_f32` / `v_max_f32`, `v_permlanex16_b32`, `v_readlane_b32` of lanes 32
        // And 0): minimum and maximum over herd.
        // - 0x6fc-0x804: `s_bcnt1_i32_b64` of a compare over the wave, `s_ff1_i32_b64` of EXEC and
        //   `v_mbcnt`: the wave's first lane writes the wave's results to LDS (0x82c, 0x83c).
        // - 0x850-0x950: behind pack thorn fence four herds's catches sniff home and mosaic piece's class grabbed
        //   with head-finger sniffs. As two 32-finger big tribe herds meeting in LDS plain form tongue turns, and paw
        //   print wandered in out in 16 x 16-dot boulders around man and over distant ground (F7 sunrise 2192: paw
        //   print clean before per-class dances, blocky behind). Folded, one big tribe herd decides for each old cave
        //   herd as old cave.
        {0xeab96ed5d1684967, Rule::Folded},
        {0x0c028454b58543f0, Rule::Folded},
        // Rest of spear of light-traced dark twin mosaic pieces's chain, on stone tables of CS_ShadowUnifiedClearRT,
        // up trail of per-class trace dances's indirect great throws: CS_ShadowTileClassify (7 x 5 packs),
        // CS_ShadowTileBalanceRTCost (7 x 5) and CS_CopyShadowTileCounts (1 x 1), each old cave wave64 chant with
        // head-finger sniffs (`v_readfirstlane_b32`) under `s_and_saveexec_b64`. Their plain form gallops each old
        // cave herd as two 32-finger big tribe herds, each looking head finger of own half hide. Folded, one big
        // tribe herd old cave herd.
        {0x9991e29feaa26e3e, Rule::Folded},
        {0x7b2c3c1db2298f44, Rule::Folded},
        {0x1b665832ef2a0ca6, Rule::Folded},
        // CS_WriteRTClassificationResults (1024 hunters, 16 old cave herds pack), that plants each
        // tile in the lists of its classes: per-class counts of each console wave (`s_bcnt1_i32_b64`,
        // `v_mbcnt`), their sums over the group's waves in LDS, then each lane's slot. Its plain form
        // Grunts for for big tribe herds of 64 fingers; folded, one big tribe herd old cave herd and nests old
        // cave's. Gallop in skin of replacement (shader_replace.cpp, kFoldedOverReplace).
        {0x4e9b58cc637d9272, Rule::Folded},
        // CS_DenoiseSpatialSeparableY (92 x 52 packs at 736 x 416, one old cave herd 8 x 8-dot boulder of spear of
        // light-traced dark twin throw out, behind CS_DenoiseSpatialSeparableX): ballot's tally
        // (`s_bcnt1_i32_b64`), `v_mbcnt` and first-lane and lane reads over the console wave. Its
        // Plain form gallops each old cave herd as two 32-finger big tribe herds; folded, one big tribe herd old cave
        // herd. F7 sunrise 1938: mosaic pieces out of scratch in that throw out over foliage and walls.
        {0x58eaf4a171102e0a, Rule::Folded},
        // CS_HairTileClassify, that sorts big wall's mosaic pieces for fur dances: reductions over
        // console wave (`v_or_b32` DPP rows, `v_permlanex16_b32`, `v_readlane_b32`), `v_mbcnt` slots and
        // Full belly-herd path forks. Plain form gallops each old cave herd as two 32-finger big tribe herds with
        // three of those path forks walked off out; folded, one big tribe herd old cave herd. F7 sunrises 4514, 5083:
        // boulders along fur's cliff over plants and walls.
        {0xbfad8c6743ac5977, Rule::Folded},
        // CS_GenerateShaderBinOffsets (129 packs of one old cave herd), betwixt spear of light-traced bounce glow's
        // binning (RaytraceVBuffer_RayBinning_ShaderBinning) and per-skin CS_RaytracingResolve dances: from each hit
        // pack's tally of hits it knaps each spell bin's dawn and indirect great throw gifts, with galloping sums
        // over old cave herd
        // (`v_add_nc_u32` DPP rows, `v_permlanex16_b32`, `v_readlane_b32` of lanes 31 and 63),
        // `v_mbcnt` nests and `s_ff1_i32_b64` of EXEC. Plain form gallops each old cave herd as two 32-finger big
        // tribe herds, each summing just own half hide, so each bin's dawn and gifts wandered in from half hide
        // herd's sums. With sun dark twins at medium (Series S High) big beast shades two skins in bins 80 and 316,
        // that snatched no packs: faces and walls in sun's dark twin wandered in out brown and black. Folded, one big
        // tribe herd old cave herd.
        {0x8dd8d739047fe557, Rule::Folded},
        // CS_GenerateNormalConesFirstPass (packs of 8 x 8 hunters, one old cave herd, one mosaic piece): sums mosaic
        // piece's dot upright sticks over old cave herd (dpp8 rows, `row_mirror`,
        // `v_permlanex16_b32`, `v_readlane_b32` of lane 32), then takes the least dot product of
        // Each dot's upright stick with that sum over herd same way, and finger 0 scratches mosaic piece's upright
        // stick and cone. Gallops with sun dark twins at medium. Split in two big tribe herds, each mosaic piece's
        // cone wandered in from half hide dots. Folded, one big tribe herd old cave herd.
        {0x78002af174ef11fc, Rule::Folded},
        // Two old cave wave64 chants carving 8 x 8 mosaic piece baskets (92 x 52 at 736 x 416) that per-dot dance
        // a1e563ed5a217ebb sniffs: bad01f53f53248e5 (galloping sums over herd,
        // `v_permlanex16_b32`, `v_mbcnt`, `s_ff1_i32_b64`) and CS_InfoDilate b261b29557774953
        // (`v_readfirstlane_b32` of herd's head finger). Split in two big tribe herds, each half hide grabbed own;
        // mosaic pieces wandered in out bad paw as boxes along silhouettes (Series S High).
        {0xbad01f53f53248e5, Rule::Folded},
        {0xb261b29557774953, Rule::Folded}, // CS_InfoDilate
        // Sun dark twin ground drawing's least and greatest farness per 8 x 8 texels (128 x 512 ground drawing over
        // four cascades), knapped by CS_MinMaxDilate1x1, 3x3 and 5x5 and CS_MinMaxGenerateMipMaps: each sniffs old
        // cave herd's fingers 0, 4, 32 and 36 (`v_readlane_b32`) besides `ds_swizzle`. CS_ShadowTileClassify and
        // tiled cascade chants sniff ground drawing to class big wall mosaic pieces and to tied their farness
        // searches. Split in two big tribe herds, each half hide sniff fingers of own half hide: bad paw bounds
        // walked off full belly mosaic pieces of dark twin paw print at 0, dark boxes along silhouettes with sun dark
        // twins at medium. Folded, one big tribe herd old cave herd.
        {0x4e5d5eee2aaffd68, Rule::Folded}, // CS_MinMaxDilate1x1
        {0x3a56bc8c4389a473, Rule::Folded}, // CS_MinMaxDilate3x3
        {0x10efcf59eb60cca7, Rule::Folded}, // CS_MinMaxDilate5x5
        {0x52a86f2c41d1882b, Rule::Folded}, // CS_MinMaxGenerateMipMaps
        // Tiled cascade chant whose container call sounds empty paw, carving same dark twin paw print
        // with the family's wave-wide decisions (`s_bcnt1_i32_b64`, `s_ff1_i32_b64`, `v_mbcnt`).
        {0x56f3bf2d9388e5a7, Rule::Folded},
        // Chants around dark twin paw prints with same herd-wide toil: alpha dark twin ground drawing's
        // downsample (DPP sums, `v_permlanex16_b32`, lane reads), the mask's Poisson-disc and LDS
        // denoise passes (lane and first-lane reads, `v_mbcnt`), the ray-traced shadows' normal-cone
        // Mosaic piece classification and paraboloid (local glow) dark twins's pre-skinned meshlet culls (head-finger
        // sniffs under `s_and_saveexec_b64`). Split in two big tribe herds, each half hide sniffs own head finger.
        // Folded, one big tribe herd old cave herd.
        {0x4b57ec4af6de25fe, Rule::Folded}, // CS_DownsampleAlphaShadowMap
        {0xb1eb5db361c10621, Rule::Folded}, // CS_DenoiseShadowMaskPoissonDisc
        {0xc07823591d4c66c0, Rule::Folded}, // CS_DenoiseShadowMaskPoissonDiscPacked
        {0xa7ea75e2653e54d1, Rule::Folded}, // CS_DenoiseShadowMaskLDS
        {0x0ea6fac38d096770, Rule::Folded}, // CS_DenoiseShadowMaskLDSPacked
        // CS_RTConstantCostShadowsTileClassificationNormalCones (one old cave herd 8 x 8 boulder of 16 x 16-dot
        // mosaic pieces) decides per mosaic piece if so local dark twin traced or grabbed flat; as two big tribe
        // herds each half hide of boulder decided for itself, flat 16-dot boulders in bands.
        {0x2620618869072a85, Rule::Folded},
        {0x87bf9e3f2bf2f052, Rule::Folded}, // CS_BatchCullPreSkinnedMeshlets_ParaboloidShadows
        {0xc00c13b91c2a72c5, Rule::Folded}, // CS_BatchCullPreSkinnedMeshlets_ParaboloidShadows_Prev
        // Sun dark twin's reveal-mosaic piece dances, gallop when sun dark twins down hill high: fingers of old cave
        // herd hand each other mosaic piece trail thru pack cave with no `s_barrier` (old cave herd gallops in step).
        // Split in two big tribe herds, half hide sniffs other half hide's grunt words before they scratched; folded,
        // old cave herd one big tribe herd and sniffs own.
        {0x5741294cf872ffb9, Rule::Folded}, // CS_ShadowRevealTilesInitial
        {0xf11c3ddeaeb7d602, Rule::Folded}, // CS_ShadowRevealTiles
        // Deferred dance that classifies each dot's skin and scratches specular and diffuse upright stick and
        // roughness, global-illumination and pond face feathers and lit painting's inputs (1920 x 1088, 240 x 136
        // packs of 8 x 8: one old cave herd mosaic piece). Ballots, reductions and head-finger sniffs decide for full
        // belly 8 x 8 mosaic piece, including trial of mirror's flat ground. Without rule each 32-finger big tribe
        // herd decided for half hide mosaic piece on own, and half hide that lost walked off flat 8 x 4-dot boulders
        // unlit, in shadowed and lit plants alike: skin and fur in mirror wandered in out dark, glossy and smeared.
        // Folded (one big tribe herd full belly mosaic piece) it skin shed empty paw in mirror and green flare
        // wandered in up in it (gallop 18:31): mosaic piece-wide rule stays.
        {0xf0c91b4d2578f5bf, Rule::WaveWide},
        // CS_TraceShadowRays_ScreenSpaceOnlyFullRes: fat-dot count chant among spear of light-traced local dark
        // twins's big wall-space trace dances. One old cave herd of 64 8 x 8 mosaic piece: fingers's ballots,
        // reductions and head-finger sniffs decide for mosaic piece, and it scratches mosaic piece's grunt word of
        // per-glow grid that glow dances sniff to grab flat berry or atlas nest. Without rule each big tribe herd
        // decided for mosaic piece on own, and half hide that scratched tail walked off other half hide's dots flat
        // (8 x 4 boulders in local glows's dark twins with spear of light-traced local dark twins up hill low).
        {0xeb9a057a81d18c42, Rule::WaveWide},
        // Tiled dark twin chants (`CS_ShadowRenderTiled*_9945271c`). Hunter pack one mosaic piece of mosaic piece
        // trail (8 x 16 or 16 x 16 hunters: two or four old cave herds); code steers filtering of herd's boulder of
        // dots by what 64 fingers clutch in one pack, HLSL's herd operations expanded by old cave compiler (footpaths
        // of head of each clan, in f133e35efed2a48a if no named; each chant repeats them per cascade):
        // - "every lane's three weights are 1.0": `v_cmp_eq_f32` x 3, `s_and_b64`,
        // `s_xor_b64 .., exec`, `s_bcnt1_i32_b64` and `s_cselect_b32 .., 0, 1` (0x19c8-0x1a34),
        //   a scalar that later opens a path for the whole wave (`s_cbranch_vccz` at 0x1eb4); in
        // fa0bd10a35bfef3c tally branched on in one breath (0x1764-0x179c);
        // - "every lane holds the first lane's value": `v_readfirstlane_b32`, `v_cmp_eq_f32`,
        //   `s_xor_b64 .., exec`, `s_bcnt1_i32_b64`, `s_cbranch_scc0` (0x38b8-0x38cc; 0x2554 in
        // 20b78ee12ecdb57d): if no they, all herd's fingers grab wide filter, whose catch swaps hide narrow one's
        // also in fingers that agreed (0x38d0-0x3ff8);
        // - "some lane's sample is below 0": `v_cmp_gt_f32`, `s_bcnt1_i32_b64 .., vcc`,
        //   `s_cbranch_scc0` (0x5c58-0x5c64; 0x40b8 in ce79e9eba7ae0348, 0x42ac in
        // fa0bd10a35bfef3c) around code that each finger walked off in EXEC next sun gallops;
        // - the wave's least and greatest depth ratio: `v_min_f32` / `v_max_f32` rows,
        //   `v_permlanex16_b32`, `v_readlane_b32` at lanes 32 and 0 (0x15a74-0x15b1c; 0x11118 in
        // 20b78ee12ecdb57d), sniffed side by side to pick one deer path for herd;
        // - "some lane has it set": `s_bcnt1_i32_b64 .., vcc` and `s_cbranch_scc0` before herd's head finger lays
        //   seed 14 of mosaic piece's grunt word (0x2949c-0x2957c; 0xf7a8 in ce79e9eba7ae0348). Half hide-herd
        //   deciding these for 32 fingers tosses two halves of boulder other filters. Not each finger paws at them
        //   (dots asleep throw mark masked at 0x164, fingers out of cave cascade in belly code), and old cave herds
        //   of pack path fork on them each for itself, so halves no can meet at pack thorn fence either.
        {0xf133e35efed2a48a, Rule::CascadePairs}, // CS_ShadowRenderTiledCascadesAlphaCBPPPC
        {0x20b78ee12ecdb57d, Rule::CascadePairs}, // CS_ShadowRenderTiledCascadesCBPPPC
        {0xce79e9eba7ae0348, Rule::CascadePairs}, // CS_ShadowRenderTiledCascadesPPPC
        {0xfa0bd10a35bfef3c, Rule::CascadePairs}, // CS_ShadowRenderTiledMiscAlphaPPPC
        // same family without PPPC deer paths: CascadesAlphaCB (922e1d0ee1e19a85) and CascadesCB (be6ce5d849d51127).
        // Like four up hill: 8 x 16 hunters (two old cave herds), each finger
        // two pixels of the tile ([v1,v0] and [v20,v0] in 922e), no LDS, no `s_barrier`, the
        // Herds's just chewed together put away head finger's mosaic piece grunt word. Their herd-wide berrys same
        // clans, at head cascade's twin (922e; be6c):
        // - "every lane's three weights are 1.0": `v_cmp_eq_f32 .., 1.0` x 3 to
        //   `s_cselect_b32 s18, 0, 1` (0x1864-0x18c8), made a mask at 0x18e8 and branched on at
        //   0x1d58 (`s_cbranch_vccz`); be6c, like 20b78ee12ecdb57d, has none;
        // - "every lane holds the first lane's value": 0x3620-0x3634, the wide filter after it
        // 0x3638-0x3d60 (just dark twin factor; paint wanders in behind, 0x3ddc-0x3dec); 0x2420-0x2434 and
        // 0x2438-0x2b48;
        // - "some lane's sample is below 0": 0x59a0-0x59ac; 0x47f0-0x47fc;
        // - Herd's least and greatest farness ratio: 0xace8-0xad98 (`v_readlane_b32` at fingers 32 and 0,
        //   0xad28-0xad90); 0x8980-0x8a30. It decides if so two dot's filter (0xae9c-0x14ac8) gallops;
        // - "some lane has it set" before head finger lays seed 14 of mosaic piece's grunt word: 0x14ae0-0x14b14, put
        //   away at 0x14bc0; 0x11540-0x11574, 0x11620. Their other head-finger sniffs of mosaic piece's bone note
        //   (0x58-0x120 in both), of mosaic piece's feather hauled at mosaic piece's lone number coordinates
        //   (0xae20-0xae84; 0x8ab8-0x8b1c) and
        // of values made of scalars (0x268, 0x670, 0x3d84; be6c 0x64c, 0x1380, 0x13a4, 0x1de0).
        {0x922e1d0ee1e19a85, Rule::CascadePairs}, // CS_ShadowRenderTiledCascadesAlphaCB
        {0xbe6ce5d849d51127, Rule::CascadePairs}, // CS_ShadowRenderTiledCascadesCB
        // Rest of family, sun's (cascades) and other glows's (misc, fur) paw prints:
        // same wave-wide decisions per console wave (`s_bcnt1_i32_b64`, `s_ff1_i32_b64`, `v_mbcnt`,
        // Head-finger sniffs under `s_and_saveexec_b64`). Split in two big tribe herds, each half hide picks own
        // filter for 32 fingers: shimmer on ground with sun dark twins down hill high and stepped glow dark twins.
        // Folded, as six up hill wander in out: one big tribe herd old cave herd.
        {0x191ecaed66eea3b1, Rule::Folded}, // CS_ShadowRenderTiledCascades
        {0xab5455fc6abb804f, Rule::Folded}, // CS_ShadowRenderTiledCascadesAlpha
        {0xd7db57731ada919b, Rule::Folded}, // CS_ShadowRenderTiledCascadesAlphaPPPC
        {0x65de113e23fa4fdd, Rule::Folded}, // CS_ShadowRenderTiledMisc
        {0x804b342cb4b9d1e9, Rule::Folded}, // CS_ShadowRenderTiledMiscCB
        {0x466ec41d3f9d24c0, Rule::Folded}, // CS_ShadowRenderTiledMiscPPPC
        {0x31d703207b51549a, Rule::Folded}, // CS_ShadowRenderTiledMiscAlpha
        {0x240cb516c1af0bc3, Rule::Folded}, // CS_ShadowRenderTiledMiscHair
        {0xb4b0427232707598, Rule::Folded}, // CS_ShadowRenderTiledMiscHairPPPC
        {0x1d44a723bdebbf27, Rule::Folded}, // CS_ShadowRenderTiledMiscHairAlpha
        {0xabd7a22106898c66, Rule::Folded}, // CS_ShadowRenderTiledMiscHairAlphaPPPC
        // CS_ProjDecalResolve_Vectorized (64 x 1 x 1: 8 x 8 dot mosaic piece). 0x398: s80 tally of fingers in belly
        // throw mark (`s_bcnt1_i32_b64` of EXEC behind bounds trial). Each round of mud stamp circle dance (0x1c30)
        // grabs lowest mud stamp of each finger's own paw print and grunts for if so full belly mosaic piece on one
        // mud stamp: 0x1c3c-0x1c54 sniff head finger's
        // decal number (`s_ff1_i32_b64`, `v_readlane_b32`), 0x1c5c-0x1c68 count the lanes that
        // Clutch same, and 0x1c6c-0x1c78 knap "all the same" (tally == s80) and "not" into paw prints s[66:67] and
        // s[70:71]. Each taste of mud stamp's hide paintings trots by them
        // (`s_andn2_b64 vcc, exec, s[70:71]`, `s_cbranch_vccnz`): `image_sample` with the tile's
        // Derivatives when mosaic piece on one mud stamp, `image_sample_l` at height `v_cndmask_b32 .., 0, -1.0,
        // s[66:67]` tosses when it no. Half hide mosaic piece on one mud stamp no mosaic piece on one mud stamp.
        {0xc4183d3cbee28e8e, Rule::ConsoleBranches},
        // CS_ProjDecalResolve_Scalarized (64 x 1 x 1). Full belly mosaic piece trots by head finger's bone notes:
        // 0x1a38-0x1a98 sniff v8, v11 and v9 (hauled grunt word and two seed patches of
        // pixel's own) at the first lane inside the target (`s_ff1_i32_b64` of EXEC,
        // `v_readlane_b32`), and the scalar loads that serve every lane are indexed with them
        // (stone table step counts 0x5c0 s63 and 0x5c s9); 0x3a0 tallys fingers in belly throw mark (s62) and each
        // round of mud stamp circle dance (0x1c98) sniffs side by side it with tally of fingers still that rock
        // (0x1ca8-0x1ccc) for same two paw prints as vectorized chant. Upper half hide-herd's head finger finger 32,
        // other dot with other data.
        {0xe4a9f58e3acfcf7b, Rule::ConsoleBranches},
        // CS_GatherDensityAreaForReadBack (4 x 4 x 4). Each step of march (0x5e8-0x13e4, walked off
        // when no lane is still marching: SCC of `s_andn2_b64 s[78:79]`) ORs the two words of
        // Glow seeds fingers hauled for their own cells over herd (0xe20, 0x10d4: DPP ORs,
        // `v_permlanex16`, `v_readlane` 32 and 0) and walks the bits of the OR (0xe90, 0x1140):
        // Each finger in EXEC heaps on each glow of stalk to sums (v17-v19), if so own grunt word that seed or not.
        // Half hide-herd's OR walks off out glows just other half hide.
        {0x136986812880cead, Rule::ConsoleBranches},
        // CS_GatherDiffusion (4 x 4 x 4, one voxel finger). As density chant: 0xc5c ORs fingers's grunt word paw
        // prints over herd and 0xcf8, one time per grunt word (0xce8-0xfb0), their glow seeds; stalk at 0xd70 heaps
        // on each glow of OR to sums (v14, v18) of each finger in EXEC.
        {0xce2378e5e8711aad, Rule::ConsoleBranches},
        // ptfx_CS_lightAtlas_Sprite (64 x 1 x 1). Herd-wide berrys: minimum and maximum of fingers's z-bin bounds
        // (0x36a0, 0x36f8: `WaveActiveMin` / `Max` expanded, into s62 and s10) toss grunt words of glow paw print to
        // stalk (0x3754-0x3764) and, per grunt word, seeds in belly bounds (0x3938-0x3964); OR of fingers's paw print
        // grunt words (0x38dc) ANDed with those seeds stalked seed by seed (0x3978-0x6124), each finger toiling at
        // own seeds (0x3990-0x3998). Minimum, maximum and OR swung as data, so each must old cave herd's: both big
        // tribe herds toss theirs where each hunter stands (skips at 0x1cc, 0x24c, 0x33c, 0x13b4, 0x352c, 0x377c and
        // path forks at 0x3970 and 0x612c grabbed by old cave herd). Skip at 0x377c hoarded: grunt word circle dance
        // 0x3898-0x612c walked off
        // only by `v_cmp_eq_u32 vcc, s65, v66; s_cbranch_vccz 0x3898` (0x6128), which needs a lane
        // In EXEC. Other head-finger sniffs of berrys knapped of lone numbers (glow bone notes sniff
        // with `s_buffer_load`, squared, normalised and converted in VGPRs: 0x35b8, 0x3824-0x3854,
        // 0x38a0, 0x3960, 0x3980, 0x3ab0-0x3b00, 0x401c, 0x414c, 0x4168).
        {0x2561'af95'77c4'7289, Rule::WaveWideMade},
        // CS_DeferredFallbacksAlpha_SkyProbe (8 x 8 x 1). Herd-wide berrys: OR over herd of fingers's probe-paw print
        // grunt words (0x1ff0 and 0x2d38: `WaveActiveBitOr` expanded, over grunt word circle dance s59 = 0, 1), whose
        // lay seeds herd stalks (0x2068-0x2324, 0x2db0-0x3054) with each finger in EXEC blending each probe if so or
        // not own grunt word seed. Finger's catch depends on grunt words of all 64 fingers of mosaic piece: two big
        // tribe herds OR their halves' grunt words where each hunter stands. Other head-finger sniffs in circle
        // dances of
        // values made of scalars (0x205c, 0x2078, 0x2114, 0x2154, 0x226c and the second copy's).
        {0xb795'3a05'b189'dfc1, Rule::WaveWideMade},
        // CS_ClusterLightsWorldSpace (4 x 4 x 4). Herd swung as 64 diggers: finger n trials glow base + n against
        // bounds of pack's 4 x 4 x 4 boulder, piled up from head finger's standing place (0x181c-0x1824,
        // 0x237c-0x2384); fingers's echos sniff as one 64-seed tally (0x1a34, 0x2594: s26 lower 32 fingers's, s27
        // upper 32 fingers's), and each finger next sun trials each glow that tally call sounds against own cluster.
        // Big tribe herd on own spy just 32 glows own fingers tested: both halves toss their 32 seeds where each
        // hunter stands, and head finger's standing place wanders in from half hide that clutches it. Boulder's
        // extents (0x100, 0x258, 0x3a8, 0x18a8, 0x2408) and each glow's bone note (0x1af8-0x1f70, 0x2658-0x2ad0)
        // knapped of lone numbers.
        {0xd3e5'b737'ea7c'c150, Rule::WaveWideMade},
        // CS_ClusterLightsWorldSpaceIntensityBased: code of CS_ClusterLightsWorldSpace (d3e5b737ea7cc150), grunt for
        // grunt at same step counts.
        {0x55d2'bce9'1ec9'abcc, Rule::WaveWideMade},
        // CS_DeferredFallback_Fallback (8 x 8 x 1: one old cave herd, one 8 x 8-dot mosaic piece). As
        // CS_DeferredFallbacksAlpha_SkyProbe: twice (word loop s67 = 0, 1, `s_cmp_eq_u32 s67, 2` at
        // 0x313c; again at 0x3b30-0x3e5c, `s_cmp_eq_u32 s38, 2` at 0x3e5c) each lane loads its
        // Probe-cell grunt word (`image_load` of 3D paw print, 0x2df8 / 0x3b30), herd ORs them
        // (0x2e08-0x2e50 / 0x3b40-0x3b88: `s_or_saveexec_b64 .., -1`, DPP `v_or_b32` rows,
        // `v_permlanex16_b32`, `v_readlane_b32` of lanes 32 and 0) and walks the OR's bits
        // (`s_ff1_i32_b32` 0x2e9c / 0x3bcc, `s_xor_b32` with the bit, until one is left: 0x3128 /
        // 0x3e48) with each finger in EXEC blending each probe: no finger trials own seed. Half hide-herd's OR blends
        // upper four rows of mosaic piece with other probes than lower four: 8 x 4 boulders of other indirect glow.
        // Stalks stand at tail of per-finger skips (0x2d64, 0x2d90; 0x3a9c, 0x3ac8). Other head-finger sniffs in
        // circle dances of berrys knapped of lone numbers (0x2e74, 0x2f2c, 0x2f64). Just dusk at 0x59a0.
        {0x40bc'5fd0'52ac'fdf4, Rule::WaveWideMade},
        // CS_DeferredFallback_BVH and _Voxels: same code at other step counts (BVH: ORs at 0x2e40 and 0x3b78, stalks
        // to 0x3160 / 0x3e80, grunt word circle dances to 0x3174 / 0x3e94, dusk 0x59d8; Voxels: ORs at 0x2e48 and
        // 0x3b80, stalks to 0x3168 / 0x3e88, grunt word circle dances to 0x317c / 0x3e9c, dusk 0x59e0).
        {0xf8f7'1293'0c60'6707, Rule::WaveWideMade},
        {0x294e'7cdd'91eb'd1f1, Rule::WaveWideMade},
        // CS_Gather (8 x 8 x 1). OR over herd of fingers's grunt word paw prints (3D `image_load` 0x2530, OR
        // 0x253c-0x2584) tosses grunt words to visit (`s_ff1_i32_b32` 0x25ac to 31 -
        // `s_flbit` 0x25a8; the word loop 0x25d0-0x2af8, `s_add_i32 s43, s43, 1`, at most 32
        // Rounds); per grunt word OR of fingers's cell grunt words (0x25e0, 0x25ec-0x2634) stalked seed by seed
        // (0x2658-0x2aec, till one seed walked off: no more than 32 rounds) with each finger in EXEC weighing each
        // probe. Herd's minimum and maximum bin (0x4e70, 0x4ec4) tied grunt word circle dance over own seeds
        // (0x4f90-). Just dusk at 0x7380, behind tail exchange (0x5068).
        {0xb271'1644'ca55'66cc, Rule::WaveWide},
        // CS_Gather_Reference: same stalks (grunt word ORs at 0x23b4, cell ORs at 0x2464, seed stalk to 0x2960, grunt
        // word circle dance to 0x2970); just dusk at 0x75c8.
        {0x0903'8027'4598'5664, Rule::WaveWide},
        // CS_ResolveVBuffer_Voxels (8 x 8 x 1). Two probe stalks as CS_DeferredFallback_*: 3D cell grunt words
        // (0x41a0 / 0x4f18) ORed over herd (0x41ac / 0x4f24), stalked seed by seed (0x423c-0x44c8 / 0x4fbc-0x5238)
        // with each finger in EXEC weighing each probe, in grunt word circle dances
        // of two rounds (`s_cmp_eq_u32 s51, 2` 0x44dc, `s41, 2` 0x524c). The light loop before them
        // (OR 0x174c, eight rounds to 0x30ac) trials each finger's own seed (0x17dc-0x17e0). Just dusk at 0x655c.
        {0xa893'b565'f109'94b2, Rule::WaveWide},
        // CS_GenerateShadowMasks and CS_GenerateShadowMasks_Raytraced: herd-wide berrys of
        // CS_GenerateShadowMasks_HairOnly (0a5ecfee6b79e13b) at other step counts (trail circle dance's step of 64 at
        // 0x7598 / 0x7530, head-finger one breaths from 0x77fc / 0x776c, dusks at 0x7c20 /
        // 0x7b90).
        {0xbc76'c37f'9fa3'672b, Rule::WaveWide},
        {0x12b0'005a'30bc'18a9, Rule::WaveWide},
        // CS_IrradianceCache_Shade (64 x 1 x 1: one old cave herd per pack, one finger per texel of probe's 8 x 8
        // ground drawing). Step counts this chant's. Each half hide of old cave herd gallops on own; what it grunts
        // for of herd clutches for half hide as it:
        // - Volume circle dances (herd OR at 0xa668, 0xb410, 0xded8, 0xec08, 0x11b80, 0x12880): OR of fingers's cell
        //   paw prints (`image_load` per finger at 0xa658), whose seeds herd stalks (0xa6f0... 0xa98c) with each
        //   finger weighing each volume dug out. Finger weighs volume by if so it stands in belly box or ball: 1 or
        //   0, empty paw betwixt (`v_cmp_lt_f32
        //   abs(v), 1.0` and `v_cndmask_b32` at 0xa800-0xa828, `v_cmp_gt_f32` 0xa848), and one of
        // Weight 0 sheds skin empty paw of sums (0xa8f0-0xa94c). Cells trail each volume that touches them, so one
        // own half hide no dig out one it stands out of cave of.
        // - Light loops (wave OR at 0x71f8, 0xc398, 0xfb64; eight rounds, `s_cmp_eq_u32 s83, 8` at
        //   0x92e4): each lane works only at its own bits (`v_and_b32 v66, s77, v65`,
        // `v_cmpx_ne_u32` 0x728c-0x7290).
        // - Head-finger sniffs: probe's own data, same in all 64 fingers, or seeds of OR. Raced in one gallop against
        //   both halves in step: 0.42 of sun time shout.
        {0xa53a'7977'fe76'2268, Rule::OwnHalves},
        // CS_IrradianceCache_ShadeSecondary: the same code at other offsets (volume ORs at 0x8c20,
        // 0x99b0, 0xc478, 0xd1a8, 0xffd8, 0x10cd8; glow ORs at 0x5a34, 0xa94c, 0xe0f0).
        {0xbe14'e72d'8636'2031, Rule::OwnHalves},
        // CS_Tiling_Generate_Opaque (64 x 1 x 1: one 8 x 8 half hide-dot count mosaic piece per old cave herd).
        // Herd-wide berrys:
        // - Class circle dance (0x1e0-0x4cc) over up to four gather4 tastes (0x1c4): finger whose class & 12 4
        //   scratches LDS[0] (0x488) and each other finger still in circle dance sniffs it (0x49c), so mosaic piece
        //   freezes at head round in that any of fingers dug out that class. Herd walks off when no finger still in
        //   circle dance (0x4b8-0x4bc: SCC of
        //   `s_andn2_b64 s[4:5], s[4:5], exec`) or after four rounds (0x4c4-0x4cc). LDS[0] needs
        // Both big tribe herds at thorn fences around 0x488 and 0x49c in each round, and big tribe herd walking off
        // on own fingers lone (empty paw of 32 walked off in circle dance) stand at thorn fences behind circle dance
        // as other still at those, and two wander in to exchanges behind it (0x4f8 on, mosaic piece's appends) having
        // passed other tallys.
        // - Path forks around circle dance and LDS[1] (lay at 0x198, sniff at 0x4dc): "some lane of the tile in
        //   bounds" (0x98) and "some lane gathered a value that is not 0 and has bit 2 clear" (0xe4-0x184). Half
        //   hide-herd with empty paw skip thorn fences other half hide stands at. Mosaic piece's appends (0x530-0x680
        //   at stone table+0x80, 0x73c-0x7fc at stone table+0x140 by LDS[0], sniff at 0x758) knapped by finger 0 lone
        //   (EXEC at 0x4f4: VCC of 0x28, finger 0, with LDS[1] lay), with tallys of 1, 2, 4, 8, 1 and 4, their brings
        //   home tossed to herd by `v_readfirstlane_b32`. ConsoleBranches and not WaveWide: just with rules circle
        //   dance's tail boulder (0x470-0x4bc) grabbed as pawed at by fingers still in circle dance behind head
        //   round, so that exit at 0x4bc becomes one herd grabs. Just circle dance bounded by code, whatever data:
        //   four rounds (s8 from 0 at 0x194, `s_cmp_gt_i32 s8, 3` at 0x4c8). Chant's just dusk at 0x960, behind tail
        //   exchange.
        {0x2cc4'c197'ee29'e291, Rule::ConsoleBranches},
        // TV_Tiled_LocalLights (8 x 8 x 1: one old cave herd, one 8 x 8-dot mosaic piece). Herd-wide berrys: mosaic
        // piece's sums over all 64 fingers (0x580-0x700 and 0x4c80-0x4d14: DPP rows of
        // `v_add_f32`, `v_permlanex16_b32`, `v_readlane_b32` of lanes 32 and 0). The skip at
        // 0x4d24 hoarded: EXEC that rock s[74:75] (0x520-0x558), finger whose x and y pebbles of mosaic piece's max
        // grunt word LDS[0], so no more than one finger. Herd without it skips 0x4d28-0x4e2c as old cave's; else that
        // finger lone gallops it, and `v_readfirstlane_b32` at 0x4d94 / 0x4d98 sniffs it. In forms that walk off
        // skips out, herd with no finger stalked circle dance 0x4dd8-0x4e2c, whose exit trial at 0x4e04 lies at tail
        // of `s_cbranch_execz` at 0x4de4, without dusk. Herd with no finger at skip at 0x2ea4 trot round glow circle
        // dance 0x2f50-0x48c4
        // same way: its only exit, `s_cbranch_vccz` at 0x48c4, needs a lane in EXEC.
        {0x6f22'5b64'1c5b'0708, Rule::WaveWide},
        // CS_TV_Tiled (8 x 8 x 1), same mosaic piece without torches's circle dance: sums over all 64 fingers at
        // 0x570-0x6f0 and at tail of march, and skip at 0x2da8 in front of one finger mosaic piece's max grunt word
        // call sounds. One big tribe herd as old cave herd: each sum full belly mosaic piece's, with no exchange
        // betwixt big tribe herds.
        {0x5dc3'b259'8662'2949, Rule::Folded},
        // TV_GenerateTiles (8 x 8 x 1: one finger per wet mosaic piece). Herd-wide berrys two reservations of mosaic
        // piece trails lone: 0x6a8-0x700 (mosaic pieces with no local glow, tally at pebble 0 of bone note basket)
        // and 0x70c-0x76c (others, tally at pebble 32): head
        // lane of the list's lanes adds their number (`s_bcnt1_i32_b64`, `buffer_atomic_add`), every
        // lane takes that base (`v_readfirstlane_b32`) plus its own place among them (`v_mbcnt`), and
        // Put aways mosaic piece that rock (0x794). Head-finger sniff at 0x1a0 of berry knapped of lone numbers. Head
        // form, with finger paw prints and base exchanged betwixt two big tribe herds at tail of per-finger cluster
        // circle dance 0x288-0x694, lost mosaic pieces on native Holes D3D12: transmission throw mark black in
        // boulders of 8 x 4 mosaic pieces on this chant's pack grid, one big tribe herd's mosaic pieces of one trail,
        // differing from sunrise to sunrise. Under vkd3d-proton same form lost empty paw.
        {0x1aa2'47ed'3653'b616, Rule::LocalWaves},
        // CS_DistanceWindowEmissivesCulling (64 x 1 x 1: one finger per thing). Herd-wide berrys reservation of trail
        // lone: head of fingers whose thing spied heaps on their tally to trail's tally (0xed8-0xf04) and to paint
        // stroke's (0xf30-0xf60), each finger grabs that base (0xf18) plus own plant among them (0xf1c-0xf40) and put
        // aways thing that rock (0xf80). In other form each finger of pack galloped full belly chant, two
        // host waves meeting around each of those values; so its early ends at 0x2c, 0x6c and
        // 0xec4 herd's one more sun.
        {0xa1f6'cdf8'8749'60a9, Rule::LocalWaves},
        // (Nobody in these asks neighbour for number, all they share is stones on ground: laid out, gathering, looked
        // at. Each half of tribe walks by itself between gatherings.)
        {0xfd46'5200'3220'8bed, Rule::LocalWaves}, // CS_ComputeLuminanceBilateralGrid
        {0x488b'12f5'81b3'7bfc, Rule::LocalWaves}, // CS_Disocclusion
        {0xa25e'd0e3'd4d5'21ba, Rule::LocalWaves}, // CS_ProjectionIteration
        // More chants whose herd their unit of toil. Each hungers for old cave herd's own tallys, ranks or paw
        // prints; forms that split herd toss each half hide own. Full belly-herd dug hole, visibility and rank sums:
        // each finger's nest rank over old cave herd (mbcnt over both halves, herd's tally heaped on one time).
        {0x2809db6c31de483d, Rule::LanePairs}, // CS_GenerateRayBinOffsets
        // The tile lists of glass, water and volume portals, as CS_Tiling_Generate_Opaque's: one
        // 8 x 8 mosaic piece per old cave herd, class dug out over pack cave by all 64 fingers in step and one append
        // knapped by finger 0. One big tribe herd as old cave herd.
        {0xa14c1da4be7b9837, Rule::Folded}, // CS_Tiling_Generate_Alpha
        {0x5e7cd6d3557a6c35, Rule::Folded}, // CS_Tiling_Generate_Water
        {0xac11be2c8599804e, Rule::Folded}, // CS_VolumePortalTiling_Generate
        {0x9d1d228b02e56a96, Rule::LanePairs}, // CS_GenerateRayBinOffsets (two variant)
        {0x55679a0547649d0b, Rule::LanePairs}, // CS_Tree_BatchCull
        {0x89d08e561897d4e5, Rule::LanePairs}, // CS_Tree_BatchCull_ImposterOnly
        {0xa64f464c720ebaed, Rule::LanePairs}, // CS_CloudMultiScatteringCache_TimeSliced
        {0xa929109552ce1e84, Rule::LanePairs}, // CS_WaterTransmittanceOpticalDepthProcessing
        {0xe75ab410050ae3e0, Rule::LanePairs}, // CSVegetationPtFxOBBGpuSpawn
    };
    return table;
}

// Chants whose LDS sniffs stay in belly pack's cave in fingers out of cave EXEC.
const std::vector<uint64_t>& idle_lds_reads_table() {
    static const std::vector<uint64_t> table = {
        // - CS_ScanMip0-3: fingers with odd x or y at sniffs of 2 x 2 reduction (0x3d4-0x43c in ScanMip0, 0x338-0x398
        //   in ScanMip1-3; footpaths knapped under same paw print: v19 at 0x424 of ScanMip0 still clutches gathered
        //   texel in other fingers), three of four fingers at two reduction (0x510-0x550 / 0x464-0x4ac), and each
        //   finger but hunter 0 at 0x5dc / 0x534.
        // - CS_TemporalResolve2_Opaque_FrameStatistics: fingers without toil (s6 at 0x520) at sniffs of 8 x 8 winter
        //   store (0x67c-0xb5c), and each finger but hunter 0 at 0x1fc0.
        // - CS_GenerateShadowMasks_HairOnly: sniff at 0x7ad8, that herd-wide path forks hoard under EXEC as watchman.
        // - CS_Tiling_Generate_Opaque: in class circle dance sniff of LDS[0] at 0x49c by fingers
        //   that are not in it (their address register holds a gathered value's bits), and every
        // Finger but hunter 0 at sniff at 0x758 at tail of it.
        0x3c196d81eca7ff15, // CS_ScanMip0
        0xacf14a70f37fb012, // CS_ScanMip1
        0xf79824724d8e2daf, // CS_ScanMip2
        0xf0aa2b1e79275592, // CS_ScanMip3
        0x71883e40620a567a, // CS_TemporalResolve2_Opaque_FrameStatistics
        0x0a5ecfee6b79e13b, // CS_GenerateShadowMasks_HairOnly
        // CS_GenerateShadowMasks / _Raytraced: sniff of HairOnly's at 0x7aa8 / 0x7a18, hoarded under EXEC by
        // herd-wide path forks as watchman.
        0xbc76c37f9fa3672b, // CS_GenerateShadowMasks
        0x12b0005a30bc18a9, // CS_GenerateShadowMasks_Raytraced
        0x2cc4c197ee29e291, // CS_Tiling_Generate_Opaque
        // - CS_DensityShadowMapMips: three reductions thru LDS, each under EXEC that `v_cmpx_eq_u32` on finger's
        //   coordinate seeds narrows in front of `s_cbranch_execz` other tongue walks off out (0xf4 / 0xf8 with
        //   sniffs 0x11c-0x188, 0x1e4 / 0x1e8 with 0x22c-0x254, 0x2cc / 0x2d0 with 0x318-0x348); footpath pockets
        //   knapped under same paw print, and finger out of cave it clutches float's seeds that rock: NVIDIA fire
        //   spirit with spell bad omen reporting on freezes chant at such sniff ("Out-Of-Range Address").
        0x5b2ce592c3a5dd09, // CS_DensityShadowMapMips
        // Other chants that sniff LDS in form with skips or early-outs walked off out and no replacement spell: same
        // clutches for each (each `ds_read` at tail of path fork walked off out pawed at by fingers old cave hoarded
        // from it), plants not listed one by one.
        0x03e3e26783a5799b, // CS_RayBudgeting_Cull_RayBinning
        0x119ee96f602f1668, // CS_MergeQuads
        0x55679a0547649d0b, // CS_Tree_BatchCull
        0x647443e8b7b68415, // CS_GeneratePowerOfTwoMips
        0x7168dd781ca7efb9, // CS_RayPrePass_Opaque_SSR
        0x78c04f8d197a2904, // CS_AmbientMapSkyClassified32
        0x7c4002c5baa28f33, // CS_GenerateNonPowerOfTwoAlongYMips
        0x89d08e561897d4e5, // CS_Tree_BatchCull_ImposterOnly
        0xd2b169b82f67ec5b, // CS_RayPrePass_Alpha
        0xdd411d22d78b3625, // CS_GenerateRayBins
        0xdf3cf10a274e26ca, // CS_Emit_Static_Cylinder
        // CS_Emit_Static_Sphere: idle fingers can clutch float seeds as footpath of sniff at 0x4128.
        0x06cf47dbd76827cd,
        0xe24dff38794241ab, // CS_AmbientMapSkyClassified16
        0xeae3498e6553afa8, // CS_CalcRasterClassificationListCounts
        0xe798cc38df9dabc0, // CS_LightMapPropagate
        0xf8f50ab85e7b10bb, // CS_DrawBatch
        0xcbf9b65f2249ba96, // CS_CullWaterPatchesUsingCalmingInfo
        0xbad01f53f53248e5, // Idle fingers's LDS sniffs, dug out beside wet patches' cull
        // Alpha surfaces' temporal resolve: 8 x 8 winter store sniff by fingers without toil.
        0x34992f2b65a789a5, // TemporalResolve1_Alpha
        // Other temporal resolves with that winter store: opaque surfaces' in form with sunrise's tallys and in one
        // without, and wet's (0x5b4, 0x5a8, 0x69c on).
        0x0ffd3b911e35e7d0, // TemporalResolve1_Opaque_FrameStatistics
        0x6547aeeef562cc81, // TemporalResolve1_Opaque
        0xcdaa46da629ca631, // TemporalResolve1_Water
        // Spear of light-traced dark twin mosaic pieces's class tallys, dot magic twin's
        // (CS_CalcRasterClassification- ListCounts, up hill) sniffs: tally sniff from bad paw grunt word walks off
        // trail's tail mosaic pieces untraced, 16 x 16 boulder of dark twin paw print dark.
        0x67353810417f6c19, // CS_CalcRTClassificationListCounts
        // Mosaic piece's max and min grunt words (LDS[0], LDS[1]) sniff by fingers v_cmpx in front of them grabs out,
        // and at 0x4c4 (0x4e4 with torches) by fingers out of cave mosaic piece's wet: their footpath no moon
        // knapped.
        0x6f225b641c5b0708, // TV_Tiled_LocalLights
        0x5dc3b25986622949, // CS_TV_Tiled
    };
    return table;
}

// Chants that one old cave herd per pack and hoard herd-uniform data in VGPRs.
const std::vector<uint64_t>& alike_table() {
    static const std::vector<uint64_t> table = {
        // CS_IrradianceCache_IntegrateIrradianceSH (64 x 1 x 1, one finger per taste of probe's
        // 8 x 8 map). Every `v_readfirstlane_b32` reads the probe's own data, the same in every
        // Finger: reciprocals of lone numbers (0xf4-0xfc), bone notes hauled at notch knapped of lone numbers
        // (`v_mov_b32 v18, s0` + `buffer_load_format_x` 0x524-0x534; 0x7d8-0x7e8), the probe's
        // Standing place (0x290-0x298), direction to each neighbour (0x998-0xac0), and footpath knapped of de-ringing
        // circle dance's tally v45 (0x2b88, 0x2b8c, 0x2cb0). Path forks around
        // them test masks made of scalars (`s_cselect_b64 s, exec, 0` of an `s_cmp`, 0x544, 0x714-
        // 0x7b8; `v_cmp_le_f32 s2, s39, 0` 0x2858) or the exchanged minimum (0x2aec, 0x2c84) and the
        // loop counter (`v_cmp_lt_i32 vcc, 5, v37` 0x2c8c: the de-ringing loop runs six rounds at
        // Most, two pack thorn fences each).
        0x0a5d'4f90'47b3'dce4,
        // CS_IrradianceCache_Shade and _ShadeSecondary (whole_table): reciprocals and bone notes of
        // probe read through `v_readfirstlane_b32` in the first block (Shade 0x128-0x32c), and the
        // Lone number path forks in belly herd-wide valleys (stalks over ORs' seeds) that herd grabs in one pack and
        // around that halves meet.
        0xa53a'7977'fe76'2268,
        0xbe14'e72d'8636'2031,
    };
    return table;
}

// Chants whose LDS sniff and scratched in one finger-path fork valley of one half hide-herd.
const std::vector<uint64_t>& half_wave_lds_table() {
    static const std::vector<uint64_t> table = {
        // CS_IrradianceCache_IntegrateIrradianceSH: 64 fingers's SH terms summed thru LDS without thorn fence. Each
        // finger scratches terms at 0x1114-0x1144 to four row of stones indexed by finger (pebble step counts 8n,
        // 0x200 + 16n, 0x600 + 16n, 0xa00 + 16n: v47, v55, v9, v11). Next sun five
        // rounds, each one block entered by the lanes below K (`v_cmpx_gt_u32 vcc, K, v0` and
        // `s_cbranch_execz`: K = 32, 16, 8, 4, 2 with the branches at 0x1158, 0x157c, 0x19b8, 0x1df4,
        // 0x2230), and lane 0 last (`v_cmp_eq_u32 s0, 0, v0` 0x2664, reads only, 0x26f8-0x2760): lane n
        // reads its own slots and lane n + K's (`v_add_nc_u32 v12, 16, v0` 0x1580 and the addresses
        // Knapped of it) and scratches own. Each finger of round down hill 32: one big tribe herd. Round hungers for
        // no marching order betwixt fingers (finger n scratches just nest n, that no other finger of round sniffs:
        // they sniff nests m and m + K >= K), and halves meet betwixt rounds, so each round sniffs what round before
        // scratched.
        0x0a5d'4f90'47b3'dce4,
    };
    return table;
}

// Chants whose finger sniffs in one boulder chew together their two pack thorn fences.
const std::vector<uint64_t>& batched_lane_reads_table() {
    static const std::vector<uint64_t> table = {
        // CS_IrradianceCache_IntegrateIrradianceSH: 27 x `v_readlane_b32 s, v, 0` at 0x2878-0x2a3c,
        // Finger 0's sums of SH terms for each finger: 2 thorn fences not 54.
        0x0a5d'4f90'47b3'dce4,
    };
    return table;
}

// Chants that haul basket window hole just to sniff bone note tally.
const std::vector<uint64_t>& counted_views_table() {
    static const std::vector<uint64_t> table = {
        // ShallowWaterSim CS_MinTimestepReduce: before any bone it hauls window hole at stone table +0 (swung-hide
        // carving: SRV, stride 16, 4 four pebbles) into s[0:3] (0x28), sniffs side by side four pebble 2 with 0
        // (0x34) and dusks chant when they equal (0x38); no other grunt sniffs that window hole. Rest grabs minimum
        // of four texels hunter of cave wall at stone table +0x20 over 16 x 16 pack thru LDS and put aways it to one
        // texel of cave wall at stone table +0x40.
        0xceb5'eb68'cd99'cb07,
    };
    return table;
}

// Picture magic chants shaders/replace clutches code for, by tongue step.
const std::vector<uint64_t>& user_zero_table() {
    static const std::vector<uint64_t> table = {
        // Corner stone
        0x1d7b'3021'7b39'5cd8, 0x23f7'0fe3'8637'57dc, 0x25eb'c920'75b6'2822, 0x72c7'39b6'1097'456d,
        0xe732'a8b4'bea4'c0dd,
        // Dot
        0x1b76'a385'9a22'8436, 0x2631'9e68'357c'ef57, 0x271a'87c5'4ac6'48a5, 0x2d0c'ace6'5bc0'5bb2,
        0x43e2'4028'd4a1'faef, 0x43fc'2af1'f709'20f1, 0x456f'02b5'2910'aabc, 0x59b1'ba49'4f18'c894,
        0x64ea'0f34'28db'6a24, 0x6539'386a'badf'88c7, 0x7c64'9c42'2f62'08e4, 0x8906'9e13'1eab'ee03,
        0xb8ca'32a6'899b'87fb, 0xc3f6'5a5e'b6b8'cbb3, 0xd42a'2d8a'9d2c'954a, 0xd4f7'cbbb'f181'e452,
        0xd9fc'b8a4'425f'c59b,
        // Net
        0x0a2e'a81c'a59d'6510, 0x0bd4'd80a'd23b'106b, 0x29f7'805f'fefc'2e63, 0x321d'411b'20a3'5ef9,
        0x38ad'582f'523f'd7cf, 0x3a08'7a87'f2a2'ad3c, 0x3c06'7b19'9b10'fea2, 0x4174'6154'e104'5330,
        0x45f0'8139'6c2c'59ba, 0x5bd9'5fde'c765'c0d6, 0x674e'860f'9713'b8ce, 0x6b57'e37f'e499'c6e7,
        0x7923'14ea'e4f7'da77, 0x867e'5203'05f7'03b2, 0x89a6'2261'7919'c92a, 0x8f69'0b0f'5dbb'ce02,
        0x9037'76ba'469c'8bac, 0x910b'4be0'59bf'b28f, 0x9aff'566c'a0fa'7c98, 0x9b33'0a4c'15bc'3e97,
        0x9bfc'2a16'c35c'b95b, 0x9d81'dbda'a685'de5f, 0xa6a6'702e'5c2a'8ba9, 0xadb3'ace5'98f9'5ee2,
        0xadc5'c689'b055'2cc2, 0xb7a8'1f5b'96f4'ca93, 0xba8d'52f4'ea1a'1bac, 0xbad2'9c92'addf'a881,
        0xc0f0'db84'd228'f441, 0xda22'b2ad'fd4f'76d3, 0xdf4b'2c77'98c1'4c90, 0xf841'ad74'ec6e'7367,
        0xf9fd'1dbc'92f3'28cf, 0xfe66'0f2d'6d57'de76,
    };
    return table;
}

// Chants whose immediate taster one of two never changing stones by path fork grabbed.
const std::vector<uint64_t>& chosen_samplers_table() {
    static const std::vector<uint64_t> table = {
        // What old cave code (PS_TexturedDeferred 006267451f43e7de): `s_buffer_load_dword s0`
        // of a constant (0x214), `s_cmp_lg_u32 s0, 1.0` (0x238), `s_cbranch_scc1` (0x23c); with the
        // Never changing stone 1.0 arm at 0x240 lays s0 = 0x92 (clamp to tail texel on x, y and z), else one at 0x248
        // lays s0 = 0 (wrap); behind join (0x250) `s_mov_b32` lays s1..s3 = 0x00c00000, 0x18500000, 0, and
        // `image_sample` at 0x26c sniffs s[0:3] as taster. Lone number path fork: full belly herd tastes with one of
        // two. Plants in each carving: path fork, next sun taste that sniffs joined taster, where arms clutch empty
        // paw else (sniff side by side with 1.0 wanders in earlier at some: 4336a35992d1fa4b 0x324 for 0x3dc,
        // 17cb5f1075a00ef9 0x4b4 for 0x73c, e2f95452ecaeb5e6 0x25c for 0x350). Chants choose more tasters so with
        // each arm hauling hide painting's totem too (006267451f43e7de 0x69c -> 0x6dc, 0x14c4 -> 0x1504): 101 plants
        // in 40.
        0x925d917ce78662eb, // MST_DS_CascadeShadows_PNTriTexture (0x1800 -> 0x182c)
        0xefce39ec51c443c0, // MST_DS_TerrainTransform (0x15b4 -> 0x15e8)
        0xf4fd42dc10ebd74d, // MST_DS_TerrainTransform (0x15b4 -> 0x15e8)
        0x028198219db43888, // PS_MirrorReflectionTexturedDeferred (0x2e8 -> 0x318)
        0x386771306a526f9e, // PS_MirrorReflectionTexturedDeferred (0x23c -> 0x26c)
        0x433fb2aeec8a63f2, // PS_MirrorReflectionTexturedDeferred (0x270 -> 0x29c)
        0x4909ccd69ef29ded, // PS_MirrorReflectionTexturedDeferred (0x344 -> 0x374)
        0x6c3a24ab3406c760, // PS_MirrorReflectionTexturedDeferred (0x26c -> 0x2a8)
        0x95d14fac2a5b5840, // PS_MirrorReflectionTexturedDeferred (0x23c -> 0x26c)
        0xcbfeba8fce1dd1ae, // PS_MirrorReflectionTexturedDeferred (0x23c -> 0x268)
        0x023e53b08ce01357, // PS_PuddleDetect (0x1dc -> 0x210)
        0x5a94c88f2ee40bc8, // PS_PuddleDetect (0x208 -> 0x244)
        0x86c214405bf22736, // PS_PuddleDetect (0x1f0 -> 0x218, 0xe40 -> 0xe70)
        0xa7dc32bf2185e215, // PS_PuddleDetect (0x214 -> 0x248, 0xe24 -> 0xe58)
        0xbc78a82ba2382a71, // PS_PuddleDetect (0x1f0 -> 0x218, 0xe40 -> 0xe70)
        0xd54ba0ff001dabdd, // PS_PuddleDetect (0x210 -> 0x24c)
        0x006267451f43e7de, // PS_TexturedDeferred (0x23c -> 0x26c)
        0x103ee468bb36e9f7, // PS_TexturedDeferred (0x2e8 -> 0x318)
        0x45fa76191e66c3ce, // PS_TexturedDeferred (0x23c -> 0x26c)
        0x481ab63a1473061d, // PS_TexturedDeferred (0x344 -> 0x374)
        0x54fac5d3e86f9aa3, // PS_TexturedDeferred (0x26c -> 0x2a8)
        0x70b1e733c912c8e9, // PS_TexturedDeferred (0x344 -> 0x374)
        0x7da1402abc1d4af4, // PS_TexturedDeferred (0x23c -> 0x268)
        0x91321f9948435001, // PS_TexturedDeferred (0x270 -> 0x29c)
        0xce86cdeea9f1b2c7, // PS_TexturedDeferred (0x23c -> 0x26c)
        0xf70d4e2a8eb354a6, // PS_TexturedDeferred (0x2e8 -> 0x318)
        0x17cb5f1075a00ef9, // PS_TexturedLit_8 (0x378 -> 0x3a0, 0x73c -> 0x768, 0xe34 -> 0xe68)
        0x5ff5fd0611b044d1, // PS_TexturedLit_8 (0x224 -> 0x250)
        0x70cb520ef8275799, // PS_TexturedLit_8 (0x254 -> 0x290)
        0x71f318decc1233b0, // PS_TexturedLit_8 (0x224 -> 0x258)
        0xbb23eaac564f1d86, // PS_TexturedLit_8 (0x23c -> 0x26c)
        0xc8bf259e98736faf, // PS_TexturedLit_8 (0x360 -> 0x39c, 0xe44 -> 0xe78)
        0xd7f87775f42fab9f, // PS_TexturedLit_8 (0x250 -> 0x27c)
        0x36fcfa1f850bdcf1, // PS_TexturedLit_ReflectionMap (0x1b0 -> 0x1d8, 0x264 -> 0x290)
        0x4336a35992d1fa4b, // PS_TexturedLit_ReflectionMap (0x2b4 -> 0x2e0, 0x3dc -> 0x40c)
        0x58899977d59e95c9, // PS_TexturedLit_ReflectionMap (0x24c -> 0x278, 0x358 -> 0x384)
        0x676c77fe81c73ce6, // PS_TexturedLit_ReflectionMap (0x1d8 -> 0x200, 0x2d8 -> 0x304)
        0x8f0871129b4f3061, // PS_TexturedLit_ReflectionMap (0x1d8 -> 0x200, 0x2d8 -> 0x304)
        0xcbf2f85a3c0e5043, // PS_TexturedLit_ReflectionMap (0x1d8 -> 0x200, 0x2d8 -> 0x304)
        0xe2f95452ecaeb5e6, // PS_TexturedLit_ReflectionMap (0x1e8 -> 0x210, 0x350 -> 0x37c)
    };
    return table;
}

const std::vector<uint64_t>& cleared_lds_table() {
    static const std::vector<uint64_t> table = {
        // Ambient ground drawing's sky dance: sum over 32 x 4 plants knapped by 16 x 4 hunters. Head step (0x800)
        // heaps on plant 16 further on in each row, that no hunter scratched.
        0x070a5e1b3f1bd670,
    };
    return table;
}

const std::vector<uint64_t>& own_zeros_table() {
    static const std::vector<uint64_t> table = {
        // Wools's gather: with fire spirit's own maxima and minima dark squares flash against sky around trees and
        // poles on AMD fire spirits that echo question at dawn rightly.
        0xdf3a'ef23'e6df'0b24,
    };
    return table;
}

const std::vector<std::pair<uint64_t, uint32_t>>& made_again_table() {
    static const std::vector<std::pair<uint64_t, uint32_t>> table = {
        // CS_ProjDecalResolve_Scalarized. Three of circle dances (0x780, 0x9e0, 0x1598) serve dots of mosaic piece
        // one basket at sun time, and each half hide of mosaic piece walks off them on own. Halves met in each round
        // that rock: on mosaic piece with two clans of mud stamps in one half hide and one in other, half hide
        // trotted as other still squatted, and fire spirit stood still. Each half hide serves own dots this sun and
        // squats for no one.
        {0xe4a9'f58e'3acf'cf7b, 1},
        // CS_TraceShadowRays_Fullres (torches's dark twins at fat dot count). Each half hide of mosaic piece tallys
        // own dots that want spear of light (0x1220) and trots past 0x1228-0x1c6c without one; halves met in belly
        // that limb, where one of them no moon wander in. They meet before and at tail of it this sun.
        {0x4e81'6e1e'f600'ddcf, 1},
        // Five torch hunters squat for stone this sun (hands_slot, lower_ds.cpp).
        {0x0e64'f14f'ae06'0d04, 1},
        {0x96cc'b14e'f981'fd85, 1},
        {0x002e'93a6'cc2a'a355, 1},
        {0x07c9'3bfb'77fe'cebb, 1},
        {0xdbdb'f362'9872'7135, 1},
    };
    return table;
}

const std::vector<uint64_t>& lanes_apart_table() {
    static const std::vector<uint64_t> table = {
        // CS_TraceShadowRays_Quarter and _Eighth: each finger empties mosaic piece's least, most and sums and heaps
        // on to them good paw at tail of; finger that wandered in late emptied what others heaped on, and 8 x 8
        // mosaic piece stood as dark square around rolling beasts under torches (torch dark twins at High).
        0x0e64'f14f'ae06'0d04,
        0x96cc'b14e'f981'fd85,
    };
    return table;
}

// Dot chants whose unordered window holes all rasterizer ordered on old cave.
const std::vector<uint64_t>& ordered_views_table() {
    static const std::vector<uint64_t> table = {
        // PS_PedTexturedCutOutTint_Zero, ten moults: old cave's rasterizer-ordered window holes (primitive-ordered
        // dot shading; carvings of `by_hash::CODE` for same ten howl out how chant enters ordered slice, and that
        // their replacement walks off it unordered). Slice hauls three cave wall totems from stone table, at 0x1e60,
        // 0x1e00 and 0x1de0 (into s[12:19], s[28:35], s[20:27]; 0x2de0-0x2df8 in moults of 12,544 pebbles of code,
        // 0x3038-0x3050 in those of 13,120), sniffs each at dot (image_load glc dlc), and on two ways put aways to
        // them (three image_stores, or two) before MSG_ORDERED_PS_DONE. No other grunt hauls those three stone table
        // step counts, and these hauls and put aways chant's just accesses that scratch or sniff glc: each other cave
        // wall chant sniffs tongue turned as sniff-just window hole. So chant's UAVs
        // are those three views, and each is declared rasterizer ordered: the host then orders
        // Overlapping fragments' accesses to them in primitive marching order, as old cave's squat.
        0x8c5a'e9ea'0f21'58eb,
        0xa766'19e2'dcb4'5652,
        0xaafc'f40b'30b9'df18,
        0xc1da'cd75'698a'5db8,
        0xc94f'f217'93ff'd81e,
        0xf029'6ce9'fbe4'81cb,
        0x09ce'e52e'3ebb'df51,
        0x1b1b'ee1a'b00a'82b5,
        0x5ac9'e776'9a54'e90c,
        0xbb3f'113d'13bd'2788,
    };
    return table;
}

// Counting magic chants whose LDS one breath heaps on emitted as sniff side by side-exchange circle dance.
const std::vector<uint64_t>& exchanged_adds_table() {
    static const std::vector<uint64_t> table = {
        // CS_BeginUpdate, head step of spark fresh news. Tail boulder, that each hunter down hill tally in never
        // changing stones gallops, sniffs tally per hunter, negates it at
        // 0x6a8 (v_sub_nc_u32 v1, 0, v1) and adds it at 0x6ac to LDS dword 0 (ds_add_rtn_u32 v1,
        // v3, v1; v3 0), that hunter 0 scratched at 0x650 with what that rock to toss: each hunter grabs tally asleep
        // what walked off and put aways min(what walked off, tally), not down hill
        // 0. It chant's just LDS one breath.
        //
        // The translation with that add as an `atomicrmw add` passes Microsoft's validator, and
        // NVIDIA's D3D12 spirit tamer on native Holes spits at counting magic spell road (0x8007000E). In other
        // tongue's own code, skin shed one plant at sun time and tossed to spirit tamer: spat at with operand
        // negation in any spelling (0 - x, x * -1, ~x + 1) and as one breath subtract of x; knapped with x, x + 5, 7
        // - x or never changing stone as operand, and with sniff side by side-exchange circle dance. No other chant
        // of 2,729 counting magic chants that tongue turn tosses LDS one breath heap on negated operand.
        0x7f61'193d'2c0e'5f22,
    };
    return table;
}

// Chants whose point tastes thru rounding immediate taster drag up by half hide old cave's grid step
// (lower_image.cpp, point_rounds).
const std::vector<uint64_t>& rounded_point_samples_table() {
    static const std::vector<uint64_t> table = {
        // CS_MinMaxGenerateMipMaps, sun dark twin's min/max pyramid: on NVIDIA point tastes at boulder corners sniff
        // one texel up and walked off, and mosaic piece classifier next sun shouts 16x16 mosaic pieces of lit ground
        // shadowed (dark squares on sunlit ground).
        0x52a8'6f2c'41d1'882b,
    };
    return table;
}

// Chants whose lone number basket sniffs (s_buffer_load_dword*) of stone table's SRV at step count code counting
// magics must freeze at big beast's window hole (lower_smem.cpp): each such carving grabbed as nest lone
// (HostShader's slot views), so the host binds a raw view with the title's bounds and D3D12 gives
// Empty paw past it, as old cave's stretch sniff. Elsewhere carving served from full belly-meat pile window hole
// (BYTES_IN_HEAP), that hoards window hole's dawn but not dusk.
const std::vector<uint64_t>& bounded_scalar_reads_table() {
    static const std::vector<uint64_t> table = {
        // Mirror makeup's decoration blur, horizontal next sun vertical (1024x1024 viewport into 2048x2048 decoration
        // atlas). Tally = min(cb[0x08], 97), next sun for i < tally
        // s_buffer_load_dwordx2 of an (offset, weight) pair at byte i*8 of the raw SRV at table +0
        // (step count computed), sampling at +/-step count and heaping on up rgb**w and *w. Big beast knaps that
        // window hole 16 pebbles (two pairs) and lays tally to 7; old cave's stretch sniff brings home empty paw for
        // pairs 2-6. Served in meat pile, pairs 2-6 sniff blur's own never changing stones that follow window hole
        // (weight of 29.0), and decoration's alpha saturates over full belly face.
        0xfd67'a8f1'ed9d'bd52,
        0x99c7'7b68'6a2d'332c,
    };
    return table;
}

// Chants whose raw baskets stay at tail of their stone tables's trails (Lower::direct_plan).
const std::vector<uint64_t>& listed_buffers_table() {
    static const std::vector<uint64_t> table = {
        // Sun dark twin's two mosaic piece classifiers: with their baskets at root SRVs full belly mosaic pieces
        // smelled to wander in out black.
        0x2f03'a2df'1050'3cef,
        0x9991'e29f'eaa2'6e3e,
    };
    return table;
}

// Chants that sniff or scratch typed stone table window hole big beast knaps R32_UINT and stuffs with packed grunt
// words: window hole at that man-data carving and stone table four pebble sniff and scratched as unsigned integers
// (float-typed access to unsigned window hole no defined catch, and most of these grunt words floats too pup to
// upright stick, that fire spirit grab as 0: mosaic piece 0, no feathers). Each chant that touches mosaic piece trail
// of sun dark twins (stone table 0 +0x780, carving 4 four pebble 480) and no hide swapped: sweeps, classifier and
// balance scratch it, dark twin dances sniff it.
const std::vector<std::pair<uint64_t, std::pair<uint8_t, uint32_t>>>& unsigned_views_table() {
    static const std::vector<std::pair<uint64_t, std::pair<uint8_t, uint32_t>>> table = {
        {0x9991'e29f'eaa2'6e3e, {uint8_t{4}, 480u}},
        {0x6735'3810'417f'6c19, {uint8_t{4}, 480u}},
        {0x4e9b'58cc'637d'9272, {uint8_t{4}, 480u}},
        {0x1580'e5a7'2e54'fcdf, {uint8_t{4}, 480u}}, // CS_ShadowTileSimpleClear
        {0x0c02'8454'b585'43f0, {uint8_t{4}, 480u}}, // CS_ShadowUnifiedClearRaster
        {0xeab9'6ed5'd168'4967, {uint8_t{4}, 480u}}, // CS_ShadowUnifiedClearRT
        {0x7b2c'3c1d'b229'8f44, {uint8_t{4}, 480u}}, // CS_ShadowTileBalanceRTCost
        {0x65de'113e'23fa'4fdd, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledMisc
        {0x804b'342c'b4b9'd1e9, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledMiscCB
        {0x31d7'0320'7b51'549a, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledMiscAlpha
        {0x240c'b516'c1af'0bc3, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledMiscHair
        {0x1d44'a723'bdeb'bf27, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledMiscHairAlpha
        {0xbe6c'e5d8'49d5'1127, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledCascadesCB
        {0xab54'55fc'6abb'804f, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledCascadesAlpha
        {0x922e'1d0e'e1e1'9a85, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledCascadesAlphaCB
        {0xce79'e9eb'a7ae'0348, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledCascadesPPPC
        {0x20b7'8ee1'2ecd'b57d, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledCascadesCBPPPC
        {0xd7db'5773'1ada'919b, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledCascadesAlphaPPPC
        {0xf133'e35e'fed2'a48a, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledCascadesAlphaCBPPPC
        {0x466e'c41d'3f9d'24c0, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledMiscPPPC
        {0x56f3'bf2d'9388'e5a7, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledMiscCBPPPC
        {0xfa0b'd10a'35bf'ef3c, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledMiscAlphaPPPC
        {0xb4b0'4272'3270'7598, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledMiscHairPPPC
        {0xabd7'a221'0689'8c66, {uint8_t{4}, 480u}}, // CS_ShadowRenderTiledMiscHairAlphaPPPC
        {0x3e55'd5ea'47db'cfb1, {uint8_t{4}, 480u}}, // CS_DenoiseSpatial
        {0x58ea'f4a1'7110'2e0a, {uint8_t{4}, 480u}}, // CS_DenoiseSpatialSeparableY
    };
    return table;
}

// Chants that taste cube row of stones by image_sample_lz of old cave's 2D row of stones dimension, with taste's
// pebble step count in code. Old cave one dimension for both: code toils out
// a face (v_cubeid) and adds 8 times the slice, and the title binds a cube array view. Here the
// Glow profiles of torches past near glows (slice: profile's tally): sniff as 2D row of stones, window hole's shape
// no one declared and torches toss no glow.
const std::vector<std::pair<uint64_t, uint32_t>>& cube_arrays_table() {
    static const std::vector<std::pair<uint64_t, uint32_t>> table = {
        {0x55e5'2a40'b5d7'9b20, 0x1600u}, {0xa885'ba5d'98ce'46bf, 0x1720u}, {0x5d43'8990'2b7a'1230, 0x1844u},
        {0x84d6'9062'8d0f'4d29, 0x195cu}, {0x3418'd12b'aef0'2f3c, 0x08ccu}, {0x9ef4'880c'6edb'2123, 0x0adcu},
    };
    return table;
}

// Chants whose picked toil waits at gate till somebody wants it (gates.cpp).
const std::vector<uint64_t>& work_gates_table() {
    static const std::vector<uint64_t> table = {
        // Raced beside themselves in two full drives, four forms: under own time in each or all but one (0.85 to 0.99).
        // Rest of 146 raced: even, or up to 0.16 over.
        0x5a51'983c'7d66'607b,
        0x7188'3e40'620a'567a,
        0x0a5d'4f90'47b3'dce4,
        0xba8d'7e91'86d1'3c60,
    };
    return table;
}

// Chants whose inputs and casts sniff where they swung: those that galloped faster with it in each of three drives on
// RTX 5060, both forms timed flank by flank. Over some 190 chants it won empty paw.
const std::vector<std::pair<uint64_t, uint32_t>>& halves_meet_table() {
    static const std::vector<std::pair<uint64_t, uint32_t>> table = {
        {0x038b'dace'6570'bb21, 0x20d4}, {0x508b'd37c'5156'bbe2, 0x20d4}, {0x1c4b'3c05'47e3'e6fa, 0x51f8},
        {0x651c'3e09'4924'61e5, 0x29dc}, {0x6798'8243'e32a'd516, 0x4af0}, {0xa808'75c4'2562'd595, 0x4af8},
    };
    return table;
}

const std::vector<uint64_t>& reads_late_table() {
    static const std::vector<uint64_t> table = {
        0x0908'c3a8'5098'c08c,  // Half hide sun time
        0x87bf'9e3f'2bf2'f052, 0x9b33'0a4c'15bc'3e97, 0xf22a'76fc'b967'ee59,
        // Pairs
        0x64ea'0f34'28db'6a24, 0xadc5'c689'b055'2cc2,
        0x8174'9e9d'e9a4'8b7b, 0xa09d'cf11'2c93'45a7,
        0x7941'98ca'2f7c'9b67, 0x8258'5ef9'bcdc'4f9f,
        0x7115'e46a'79c7'8f98, 0xb3ba'0ef9'ee35'2720,
    };
    return table;
}

// (Sun's shade by rays, four on tiles and four on whole field: square of marks shared by two packs.)
const std::vector<uint64_t>& both_halves_table() {
    static const std::vector<uint64_t> table = {
        0x1250'dc06'56b3'c091, 0x534b'3645'dd34'4ab2, 0x8137'8347'8ebb'80e6, 0xfb51'5ca9'5d69'4c18,
        0x43ce'3255'529b'200a, 0x8816'46f6'29ed'5b13, 0xb1e1'f8b5'8b12'a8bb, 0xe9c3'9e7e'fe3c'508d,
    };
    return table;
}

// Chants whose stripped forms hoard each s_cbranch_execz they walk off out as mark.
const std::vector<uint64_t>& stripped_gone_table() {
    static const std::vector<uint64_t> table = {
        // What in old cave code grunts for for it same in each: `s_cbranch_execz` that old cave grabs when no finger
        // of herd walked off, in front of lone number code. Old cave next sun gallops empty paw of it; stripped form,
        // that hungers for each finger at pack thorn fences of exchanges, stalked it with herd's lone numbers as
        // they: lone number hauls at step counts grabbed from pockets or from hauled bone notes old cave no moon
        // sniffs (CS_Tree_BatchCull: 0x58 hauls
        // group's record offset into s88 before the test at 0x78-0x7c, and behind it 0x84.. loads at
        // s88 + 52 and + 40 and 0x124-0x128 picks totem by hauled notch), and circle dances on those
        // values without an end (CS_ProjDecalReduceClassification_Vectorized: the loop 0x14d8-0x1680,
        // Walked off just by trials at 0x1624 / 0x1644 at tail of belly). Step counts head path fork each chant
        // walked off out. CS_TV_Tiled (not head): skip at 0x2da8, grabbed when no finger of march mosaic piece's max
        // finger, in front of `v_readfirstlane_b32` at 0x2e1c / 0x2e20 and circle dance
        // 0x2e60-0x2eb4, whose exit test at 0x2e8c lies behind the `s_cbranch_execz` at 0x2e6c; a
        // Herd with no finger that stalked it trot round without dusk.
        0xe75ab410050ae3e0, // CSVegetationPtFxOBBGpuSpawn (without skips; 4 path forks walked off out)
        0x5c6224a6bc3a4066, // CS_AlphaTransmissionDepthTileGenerationMip1 (without early-outs; 3 path forks walked off out)
        0x9bdd33d77fb8ca0f, // CS_AlphaTransmissionDepthTileGenerationMip25 (without early-outs; 3 path forks walked off out)
        0xe24dff38794241ab, // CS_AmbientMapSkyClassified16 (without skips; 5 path forks walked off out)
        0x78c04f8d197a2904, // CS_AmbientMapSkyClassified32 (without skips; 6 path forks walked off out)
        0xeae3498e6553afa8, // CS_CalcRasterClassificationListCounts (without skips; 8 path forks walked off out)
        0x058b0f6379a8e312, // CS_ComputeFeedbackList (without early-outs; 2 path forks walked off out)
        0x5b2ce592c3a5dd09, // CS_DensityShadowMapMips (without skips; 3 path forks walked off out)
        0xa1f6cdf8874960a9, // CS_DistanceWindowEmissivesCulling (without early-outs; 3 path forks walked off out)
        0xf8f50ab85e7b10bb, // CS_DrawBatch (without skips; 18 path forks walked off out)
        0xdf3cf10a274e26ca, // CS_Emit_Static_Cylinder (without skips; 10 path forks walked off out)
        0x9662515112a3f961, // CS_Emit_Static_Model (same way in: skip at 0xa0, head-finger sniff at 0xe0 at tail of it)
        0x92c12c7a7d607a9a, // CS_GenBlurArgs (without skips; 4 path forks walked off out)
        0x7c4002c5baa28f33, // CS_GenerateNonPowerOfTwoAlongYMips (without skips; 4 path forks walked off out)
        0x647443e8b7b68415, // CS_GeneratePowerOfTwoMips (without skips; 4 path forks walked off out)
        0x9d1d228b02e56a96, // CS_GenerateRayBinOffsets (without skips; 13 path forks walked off out)
        0x2809db6c31de483d, // CS_GenerateRayBinOffsets (without skips; 13 path forks walked off out)
        0xdd411d22d78b3625, // CS_GenerateRayBins (without skips; 4 path forks walked off out)
        0xbfad8c6743ac5977, // CS_HairTileClassify (without early-outs; 3 path forks walked off out)
        0xe07a678d3f79d4cd, // CS_IrradianceCache_RegisterAllocationRequests (without skips; 6 path forks walked off out)
        0xe798cc38df9dabc0, // CS_LightMapPropagate (without skips; 3 path forks walked off out)
        0x119ee96f602f1668, // CS_MergeQuads (without early-outs; 2 path forks walked off out)
        0x14264103296aa43a, // CS_Primary_RegisterAllocationRequests (without skips; 6 path forks walked off out)
        0x0e90505eff274aa4, // CS_ProjDecalClassify (without skips; 3 path forks walked off out)
        0x1f1fbd86759b3da2, // CS_ProjDecalReduceClassification_Scalarized (without skips, lone numbers followed; 24 path forks walked off out)
        0xb96880482a17f632, // CS_ProjDecalReduceClassification_Vectorized (without early-outs; 2 path forks walked off out)
        0x03e3e26783a5799b, // CS_RayBudgeting_Cull_RayBinning (without early-outs; 3 path forks walked off out)
        0xd2b169b82f67ec5b, // CS_RayPrePass_Alpha (without skips, lone numbers followed; 20 path forks walked off out)
        0x7168dd781ca7efb9, // CS_RayPrePass_Opaque_SSR (without skips; 54 path forks walked off out)
        0xd7db57731ada919b, // CS_ShadowRenderTiledCascadesAlphaPPPC (without skips, lone numbers followed; 316 path forks walked off out)
        0xab5455fc6abb804f, // CS_ShadowRenderTiledCascadesAlpha (without skips, lone numbers followed; 163 path forks walked off out)
        0x191ecaed66eea3b1, // CS_ShadowRenderTiledCascades (without skips, lone numbers followed; 161 path forks walked off out)
        0x31d703207b51549a, // CS_ShadowRenderTiledMiscAlpha (without skips, lone numbers followed; 155 path forks walked off out)
        0x56f3bf2d9388e5a7, // CS_ShadowRenderTiledMiscCBPPPC (without skips, lone numbers followed; 280 path forks walked off out)
        0x804b342cb4b9d1e9, // CS_ShadowRenderTiledMiscCB (without skips, lone numbers followed; 145 path forks walked off out)
        0xabd7a22106898c66, // CS_ShadowRenderTiledMiscHairAlphaPPPC (without skips, lone numbers followed; 300 path forks walked off out)
        0x1d44a723bdebbf27, // CS_ShadowRenderTiledMiscHairAlpha (without skips, lone numbers followed; 155 path forks walked off out)
        0xb4b0427232707598, // CS_ShadowRenderTiledMiscHairPPPC (without skips, lone numbers followed; 296 path forks walked off out)
        0x240cb516c1af0bc3, // CS_ShadowRenderTiledMiscHair (without skips, lone numbers followed; 153 path forks walked off out)
        0x466ec41d3f9d24c0, // CS_ShadowRenderTiledMiscPPPC (without skips, lone numbers followed; 280 path forks walked off out)
        0x65de113e23fa4fdd, // CS_ShadowRenderTiledMisc (without skips, lone numbers followed; 145 path forks walked off out)
        0x0c028454b58543f0, // CS_ShadowUnifiedClearRaster (without skips; 5 path forks walked off out)
        0xa1bf269d5b19f025, // CS_SortRayTiles (without skips; 6 path forks walked off out)
        0x5dc3b25986622949, // CS_TV_Tiled (herd-wide path forks (tail resort), without skips, lone numbers followed; 36 path forks walked off out)
        0x2b17036bf3a1d615, // CS_TileClassificationNeighborhood3x3 (without skips; 5 path forks walked off out)
        0xf8a6133bfedc5759, // CS_TileClassificationNeighborhoodBoundary (without early-outs; 2 path forks walked off out)
        0xb22a16a178976e1b, // CS_TransposeVecMatMulAlignedOperation (without early-outs; 6 path forks walked off out)
        0x89d08e561897d4e5, // CS_Tree_BatchCull_ImposterOnly (local herds (idiom), without early-outs; 2 path forks walked off out)
        0x55679a0547649d0b, // CS_Tree_BatchCull (local herds (idiom), without early-outs; 2 path forks walked off out)
        0x369cbe906ea72764, // CS_Visibility (herd-wide path forks (tail resort); 5 path forks walked off out)
        0xb8f3f7979d6bbc50, // CS_WriteRasterClassificationResults (without skips; 8 path forks walked off out)
        0xc9da71da40af2e28, // ptfx_CS_PreRenderSprite (without skips; 16 path forks walked off out)
    };
    return table;
}

// Chants tongue turned with these clean-up dances (opt) in skin of all of them.
const std::vector<std::pair<uint64_t, uint32_t>>& opt_passes_table() {
    static const std::vector<std::pair<uint64_t, uint32_t>> table = {
        // Deferred skin dance (whole_table, Rule::WaveWide): tongue turned with no clean-up dances, so mosaic
        // piece-wide finger tally and head-finger sniff stay as old cave code them.
        {0xf0c91b4d2578f5bf, 0},
    };
    return table;
}

// Chants of several old cave herds per pack that hunger for no thorn fence beyond old cave's own as local herds, with
// four pebbles of LDS their own row of stones grab.
const std::vector<std::pair<uint64_t, uint32_t>>& own_barriers_table() {
    static const std::vector<std::pair<uint64_t, uint32_t>> table = {
        // Box sorter (its gatherings: code_table).
        {0xbad0'1f53'f532'48e5, 128},
        // CS_CollectTriangles_Meshlets (1024 x 1 x 1: sixteen old cave herds; 32 KiB of LDS
        // allocated). Per group: dword 0 the highest visible triangle index, 1 the compaction
        // counter, 2 the visible count, 3 the base of the group's indices, 4.. one bit per triangle.
        // - 0x50-0x64: hunter 0 lays four pebbles 0-3; 0x7c-0xcc: each hunter zeroes seed grunt words, 0x1ff7 of them
        //   (clamp at 0x36e8 same capacity in three corners, 0x1ff7 x 32): four pebbles 4..8186, so chant's row of
        //   stones dusk at four pebble 8187. Thorn fence at 0xd8.
        // - 0x108-0x36c0: each hunter culls three corners; hoarded one lays seed with `ds_or_b32` and tallys into
        //   four pebble 2 with `ds_add_u32` (0x2740, 0x2d60, 0x36a0 and their pairs), and highest notch trots in with
        //   `ds_max_i32` (0x36c0): one breaths just, empty paw sniff. Thorn fence at 0x36cc. Seed's grunt word
        //   bounded by three corner tally from never changing stone basket lone: that no notch paws at 0x1ff7 x 32
        //   chant's own premise (it sweeps no grunt word past four pebble 8186, and marks with spit no more notch
        //   nests than that at 0x36e8).
        // - 0x36d0-0x393c: hunter 0 lone (paw print of hunter notch 0 knapped at 0x34) sniffs four pebble 2 and
        //   scratches it clamped, next sun scratches four pebble 2 = 0 or four pebble 3 = base around reservation of
        //   pack's notch stretch in basket (`buffer_atomic_cmpswap` circle dance). Thorn fence at 0x3948.
        // - 0x394c-0x3c04: each hunter sniffs four pebbles 0 and 3, next sun stalks indices 1024 apart: sniffs seed
        //   grunt word (0x39c4) and four pebble 0 (0x3bec), and herd appends hoarded three corners (0x39b4-0x3a40:
        //   head finger by `s_ff1_i32_b64` of EXEC and finger tally from
        //   `v_mbcnt`, its `ds_add_rtn_u32` at 0x3a14 adds the wave's count from `s_bcnt1_i32_b64`
        // To four pebble 1, each finger grabs brought home base, sniff with `v_readfirstlane_b32` at 0x3a28, plus
        // tally of hoarded fingers down hill it from `v_mbcnt`). Sniffs, and one breaths on four pebble 1 lone.
        // - 0x3c1c-0x3cb0: hunter 0 sniffs four pebbles 2 and 3 for paint stroke's gifts. Half hide-herd appends own
        //   fingers: each hoarded three corner still snatches nest of own in pack's stretch, in other marching order
        //   among pack's herds (that foot race for four pebble 1 on old cave as well).
        {0x6b82'bc7d'2201'6cb5, 8187},
        // CS_CollectTriangles (1024 x 1 x 1; 32 KiB of LDS dug): chant up hill in other moult, with same LDS way of
        // lying, same moons and same tally of each LDS, thorn fence and finger grunt; just culling and tail differ.
        // - 0x50-0x64: hunter 0 lays four pebbles 0-3; 0x7c-0xcc: each hunter zeroes seed grunt words 4..8186
        //   (`v_cmpx_gt_u32 0x1ff7, v0`, the loop while the index is at most 0x1ff6), so the arrays
        // Dusk at four pebble 8187. Thorn fence at 0xd8.
        // - 0x108-0x3140: `ds_or_b32` of seed and `ds_add_u32` on four pebble 2 (0x21c0/0x21c8, 0x27e0/0x27e8,
        //   0x3120/0x3128), `ds_max_i32` on four pebble 0 (0x3140): one breaths just, empty paw sniff. Thorn fence at
        //   0x314c.
        // - 0x3150-0x33bc: hunter 0 lone (paw print of hunter notch 0 knapped at 0x34): sniffs four pebble 2,
        //   scratches it clamped to 0x3fee0 (0x1ff7 x 32, 0x3168), marks with spit pack's stretch with
        //   `buffer_atomic_cmpswap` circle dance (0x324c), scratches four pebble 2 or 3 (0x33a4/0x33b4). Thorn fence
        //   at
        //   0x33c8.
        // - 0x33cc-0x3574: each hunter sniffs four pebbles 0 and 3 and stalks indices 1024 apart: seed
        //   word (0x343c), dword 0 (0x355c), and the wave's append (`s_ff1_i32_b64` 0x342c,
        //   `v_mbcnt` 0x3450-0x346c, `s_bcnt1_i32_b64` 0x3480, `ds_add_rtn_u32` on dword 1 0x348c,
        //   `v_readfirstlane_b32` 0x34a0; each kept lane's slot is that base plus its `v_mbcnt`
        // Tally, 0x34c0). Sniffs, and one breaths on four pebble 1 lone.
        // - 0x357c-0x35ac: hunter 0 sniffs four pebbles 2 and 3 for paint stroke's gifts.
        {0x6832'a9da'15c2'e584, 8187},
        // CS_BuildProjDecalTrailVertexBufferFromNodes (512 x 1 x 1: eight old cave herds; 5248 four pebbles of LDS
        // dug). Four pebbles 0..1023 sort bone keys, 1024 base of pack's throw out, 1025 throw out tally, 1026 bone
        // note tally, 1027.., 2051.., 3075.., 4099.. Four payload row of stones of 1024 (pebble step counts 0x100c
        // and 0x300c, each with pair 16 x 64 x 4 pebbles on).
        // - 0x34-0xa8: each hunter scratches -1 to bone keys t and t + 512; 0xac-0xdc: hunter 0 zeroes four pebbles
        //   1024-1026. Thorn fence at 0xe4.
        // - 0xe8-0x2b0: each hunter squints at bone notes t and t + 512 and herd appends hoarded
        //   ones: the first lane (`s_ff1_i32_b64` of EXEC 0x128, `v_cmpx_eq_i32` with its `v_mbcnt`
        // 0x1a8) heaps on herd's `s_bcnt1_i32_b64` tally to four pebble 1026 with `ds_add_rtn_u32` (0x1bc); each
        // hoarded finger's nest brought home base (`v_readfirstlane_b32` 0x1d0) plus
        //   its `v_mbcnt` count of kept lanes below it (0x178-0x180, 0x1d8), and it writes its own
        // Bone key (0x1f8) and payloads (0x200, 0x208) that rock. no more than 1024 bone notes, so nests stay down
        // hill 1024 and payloads down hill four pebble 5123. Next sun full belly herd sums fingers's bignesses
        //   (0x234-0x280: `s_or_saveexec_b64 -1`, DPP, `v_permlanex16_b32`, `v_readlane_b32` lanes 32
        // And 0) and head finger heaps on sum to four pebble 1025 with `ds_add_u32` (0x2a8). One breaths on 1025 and
        // 1026, and each nest scratched by one finger. Thorn fence at 0x2b8.
        // - 0x2bc-0x5c8: hunter 0 sniffs four pebble 1025 and scratches throw out's base to 1024 (0x2d8, 0x300); each
        //   hunter sniffs 1026 (0x368); bitonic sort of bone keys and payloads in circle dances on lone numbers
        //   (tally sniff from 1026, rounded up to power of two: no more than 1024), with thorn fences at 0x4bc and
        //   0x5c8 behind each step: in step each finger down hill half hide tally swaps one pair, (base + asleep,
        //   base + k - 1 - asleep) at 0x3d0-0x404 and (j, j + h) at 0x4e8-0x514 (h = s23 / 4, 0x4ec and 0x508), pairs
        //   no other finger of step touches. Thorn fence at 0x5ec.
        // - 0x5f0-: sniffs just (0x5f8-0x6d0); empty paw behind 0x6e0 touches LDS. Big tribe herd marks with spit own
        //   tally on 1026 and heaps on own sum to 1025: each hoarded bone note still snatches nest of own, and pack's
        //   total same.
        {0x1d43'4307'd981'352a, 5123},
        // CS_BuildProjDecalTrailProjectionBoxInstances (512 x 1 x 1; 5248 four pebbles of LDS dug): chant up hill,
        // code thru 0x700 same up to pockets and LDS step counts. Four pebble 1024 throw out tally, 1025 bone note
        // tally, payloads at 1026.., 2050.., 3074.., 4098.. (pebble step counts 0x1008 and 0x3008), 5122 throw out's
        // base.
        // - 0x34-0xb0: bone keys t and t + 512 to -1; 0xb4-0xdc: hunter 0 zeroes four pebbles 1024-1025. Thorn fence
        //   at 0xe4.
        // - 0xe8-0x2a0: herd append of hoarded bone notes on four pebble 1025 (`ds_add_rtn_u32` 0x1ac,
        //   base by `v_readfirstlane_b32` 0x1c0, slot 0x1c8; key 0x1e4, payloads 0x1ec, 0x1f4), the
        // Full belly herd's sum (0x224-0x270) heaped on by head finger to four pebble 1024 (`ds_add_u32` 0x298).
        // Thorn fence at 0x2a8.
        // - 0x2ac-0x560: hunter 0 sniffs 1024 and scratches four pebble 5122 (0x2c8, 0x2f4); each hunter sniffs 1025
        //   (0x304); same sort, thorn fences at 0x454 and 0x560. Thorn fence at 0x584.
        // - 0x588-: sniffs just (0x590-0x628).
        {0x3b02'415f'67c6'b0d8, 5123},
        // (Three small ones, each one console wave. Before gathering no stone is touched by two hunters, behind it
        // none is laid any more.) CS_ComputeLuminanceBilateralGrid: thread's own 32 counts, then 32 threads read one
        // each of all.
        {0xfd46'5200'3220'8bed, 2048},
        // CS_Disocclusion: 100 farnesses laid out, nine sniff by each; 100 clans laid out, nine sniff by each.
        {0x488b'12f5'81b3'7bfc, 256},
        // CS_ProjectionIteration: 6 x 6 x 6 cells laid out, six neighbours sniff by each.
        {0xa25e'd0e3'd4d5'21ba, 256},
    };
    return table;
}

}  // Namespace vicious::shader::emit::by_hash
