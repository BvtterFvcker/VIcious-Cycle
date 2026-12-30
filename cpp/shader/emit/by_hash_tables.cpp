// The rule tables of by_hash: data only, read by by_hash.cpp (which says what
// an entry means); not among the translator's sources: each program's cache
// key takes what applies to it (rules_for). Each function builds its table
// once.
#include <cstdint>
#include <utility>
#include <vector>

#include "shader/emit/by_hash.h"

namespace vicious::shader::emit::by_hash {

// The replacement of CS_DefragHeap_ComputeRelocations' scan (0xcc..0x5dc), for the two
// builds of the program in the code table: see the comment of the first.
static const std::vector<uint32_t>& defrag_scan() {
    static const std::vector<uint32_t> table = {
            // v24 = capacity, v25 = tag size, v4 = unit shift (read at 0xbc-0xc4)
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

// The replaced code (Code).
const std::vector<Code>& code_table() {
    // PS_PedTexturedCutOutTint_Zero's entry into its ordered section with no earlier wave to
    // wait for: the stretch of the entries of its ten builds below, from the first read of
    // s18 (+0x00) to the last read of the exiting wave's id (+0x88). The words are those of
    // the title's code but the nine marked.
    static const std::vector<uint32_t> POPS_NOTHING_TO_WAIT_FOR = {
        0xBE81'0380, // +0x00 s_mov_b32 s1, 0 (s_bfe_u32 s1, s18, 28, 2 in the title's code: the packer)
        0xBF80'0000, // +0x04 s_nop 0 (the literal of the s_bfe_u32)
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
        0xBF87'0004, // +0x80 s_cbranch_vccnz to +0x94 (past the wait)
        0xBF8E'FFFF, // +0x84 s_sleep 0xffff
        0x8100'0481, // +0x88 s_add_i32 s0, 1, s4 (src_pops_exiting_wave_id for the 1)
    };
    static const std::vector<Code> table = {
        // CS_DefragHeap_ComputeRelocations: thread groups of 128, two console waves, LDS.
        //
        // What the program does, between its `s_barrier`s (LDS offsets in bytes):
        //   0x000-0x0b0  thread 0 zeroes LDS[0], [4], [8] and copies six constants to [12]..[32].
        //   0x0b4-0x5e4  the scan. Threads 0..63 (`v_cmpx_gt_u32 64, v0` at 0xcc: console wave 0)
        //                walk the heap's blocks up from the first (LDS[20]) and list the free ones
        //                of two units or more: tag word to LDS[0x2024 + 4n], footer offset to
        //                LDS[0x3024 + 4n], count in LDS[4]. Threads 64..127 (the other lanes, 0x34c:
        //                wave 1) walk down from the last block's footer (LDS[16]) and list the used
        //                ones: tag word to LDS[0x24 + 4n], header offset to LDS[0x1024 + 4n], count
        //                in LDS[0].
        //   0x5e8-0x618  thread 0 clamps both counts to the lists' capacity (LDS[12]).
        //   0x61c-0x8f4  every thread t takes the used blocks t, t + 128, ... and looks for room in
        //                the free blocks in list order, claiming it with `ds_cmpst_rtn_b32` on the
        //                free block's word (retried until it holds or the room is gone); a block
        //                that found room takes a slot of the output with `ds_add_rtn_u32` on LDS[8].
        //   0x8f8-0xa68  per thread: the lists' tags written back to the heap.
        //   0xa6c-       thread 0 writes (LDS[8], 1, 1), the number of moves, to a buffer of its
        //                own (by its shape the arguments of a later dispatch).
        //
        // What the two console waves of a group share through LDS. In the scan: nothing but the
        // constants thread 0 wrote before the first barrier. Wave 0 reads and writes LDS[4] and the
        // lists at 0x2024 and 0x3024 only; wave 1 LDS[0] and the lists at 0x24 and 0x1024 only.
        // After the barrier at 0x5e4 they share everything, and the code is written for that: the
        // counts and the lists are only read (0x624-0x6cc, 0x8cc, 0x900-0xa28) except the free
        // blocks' words, which change by compare-and-store alone (0x7a4), and LDS[8], by atomic
        // add alone (0x898). No lane relies on what another lane of its wave did an instruction
        // earlier, so from 0x5e4 on the program is right a lane at a time, as every multi-wave
        // program with LDS is translated; the order in which threads win a free block or an output
        // slot is as open on the console (its two waves race) as on the host.
        //
        // The scan is the part that needs a wave of 64, and no exchange between host waves can
        // give it one: the two console waves run different loops for different numbers of rounds,
        // so a group barrier inside either would wait for threads that never come. But the scan is
        // a serial walk that the console only spreads over a wave. Each round takes the next 64
        // blocks: lane i walks i blocks on from the round's first (0x15c-0x1d0, the loop that ends
        // for a lane when `s21 >= v0`) and holds block i, or -1 once the walk passes the heap's
        // end (0x154, 0x1c8); the lanes whose block qualifies (0x214-0x234) take the list slots
        // LDS[4] + `v_mbcnt` (0x24c-0x26c) and store while the slot is below the capacity
        // (0x274-0x288); lane 63 adds `s_bcnt1_i32_b64` of them to LDS[4] (0x2b4-0x2c4) and, if
        // it held a block, the list is not full and the heap not at its end, steps to block 64
        // (0x2d8-0x31c), which `v_readlane_b32 ..., 63` hands the next round as its first
        // (0x32c-0x348). So block n of the walk is lane n % 64 of round n / 64, its list slot is
        // the number of qualifying blocks before it, and the walk goes on, round by round, to the
        // heap's end or to the first round's end at which the count has reached the capacity
        // (blocks that qualify past the capacity are counted and not stored; the clamp at 0x5e8
        // takes the count back). Wave 1's scan (0x34c-0x5d8) is the same downwards with `v0 - 64`
        // for the lane, a signed compare against the first block (0x3f4, 0x468, 0x578) and "used"
        // (0x4b8) for the test.
        //
        // The replacement is that walk, done once by one lane for each console wave (thread 0
        // for wave 0, thread 64 for wave 1; all other threads skip it): the same blocks' tags
        // loaded (each once, where the console's lanes load it up to 64 times over) and no
        // other dword of the heap, the same words to the same LDS dwords, the same final counts.
        // It keeps the console's rounds (an inner loop of 64, an outer one), so no loop runs
        // more often than the console's. It has no cross-lane instruction, and it is itself valid console
        // code with the same result. Registers: it writes v5..v12 and s2, s3, which the code after
        // 0x5dc sets before reading (the console's scan leaves v2, v5..v11, v14, v15 and
        // s2..s7, s14, s18..s25 behind as scratch too); it reads v0, v4, v24, v25 and the heap's
        // descriptor (s8..s11) and touches no other register.
        //
        // Checked outside the translator by interpreting both codes, the console's in waves of 64
        // and the replacement a lane at a time, on well-formed and on arbitrary heaps: LDS after
        // the scan and the heap dwords read are identical, and so are the program's final outputs
        // wherever the order of the atomics is fixed.
        // The program 02384a60fda6f2d0 (the first 16 hex digits of its container's BLAKE3).
        Code{
            .len = 2880,
            .fnv = 0xbb0a'7864'd480'5479,
            .from = 0xcc,
            .to = 0x5dc,
            .every_host = false,
            .words = defrag_scan(),
        },
        // The same program in another build, 22338086ea4c5364: 2880 bytes too, and outside
        // 0xcc..0x5dc its instruction words are those of 02384a60fda6f2d0 but for the payloads of the
        // two `v_nop`s at 0x0 and 0xc. Inside, the compiler ordered independent instructions
        // otherwise: the moves at 0x130/0x138, 0x208/0x20c and 0x3d4/0x3d8 swapped, the operands of
        // `s_and_b64` at 0x230 commuted. So what the replacement reads (v0, v4, v24, v25, s8..s11,
        // set before 0xcc) and what the code after 0x5dc reads of it are the same.
        Code{
            .len = 2880,
            .fnv = 0xd18d'1f34'9527'02ae,
            .from = 0xcc,
            .to = 0x5dc,
            .every_host = false,
            .words = defrag_scan(),
        },
        // CalcChunkOffsets (the tessellation's compute pass): the mesh dispatch record it writes.
        //
        // A mesh dispatch of the console has one dimension. Its indirect signature is a single
        // mesh argument of 12 bytes (the title's descriptor at 0x1424794E8), its direct call is
        // always (x, 1, 1) (`gctx_dispatch_mesh` 0x14555E640), and the console's mesh programs
        // read the group's x alone: a record means x groups whatever its second and third
        // dwords hold. On the host the same 12 bytes are the three counts of `DispatchMesh`, and
        // the dispatch runs x * y * z groups. The host reads the record itself, so the rule
        // "x groups" can be kept only where a record is written. Every writer of mesh records
        // stores (x, 1, 1) (the batch cull's InitArgs; the frame heap's defaults, the title's
        // constant at 0x14615D5E0) but this program: at 0x24c it stores v[4:7] = (the groups of
        // the three chunk sizes summed at 0x224, 0, 0, 0), the record
        // `pass_meshlet_tess_draw_groups_q` 0x14325B330 executes, which on the host is a dispatch
        // of x * 0 * 0 groups: every tessellated draw empty.
        //
        // The replacement stores (x, 1, 1, 0): the two moves of 0 into v5 and v6 at 0x1c4 and
        // 0x1c8 become moves of 1. Nothing reads v5 or v6 between them and the store at 0x24c
        // (the stores at 0x230-0x240 take v[14:17], v[0:3] and v[10:13]), and v7, the record's
        // fourth dword, stays 0. On the console the code is as valid and draws the same.
        // The program 792af18f4ca4c474 (the first 16 hex digits of its container's BLAKE3).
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
        // PS_PedTexturedCutOutTint_Zero, ten builds: the console's lowering of rasterizer-ordered
        // views (primitive-ordered pixel shading). Their stage word SPI_SHADER_PGM_RSRC2_PS (stage
        // data +0x128) has LOAD_COLLISION_WAVEID (bit 25) set, the only ten of the title's pixel
        // programs with it, so the hardware loads the collision wave id into s18, the register
        // after the user registers. The stretch (`POPS_NOTHING_TO_WAIT_FOR`, at 0x2d3c in the
        // builds of 12,544 bytes of code and at 0x2f94 in those of 13,120; the same words in all
        // ten) decodes it: bits 28-29 the packer, written to HW_REG_POPS_PACKER (+0x50); bits 0-9
        // the wave's own id; bits 16-25 the newest earlier wave that covers a pixel of this one;
        // bit 31 whether there is one. With bit 31 clear, s[0:1] = EXEC (+0x54) and the branch at
        // +0x80 skips the wait; else, unless the newest overlapped wave has already gone, the wave
        // sleeps at +0x84 and reads src_pops_exiting_wave_id (operand 239) until it has. Behind
        // the stretch the program reads and writes three UAVs at the pixel (the images of the
        // table at 0x1de0, 0x1e00, 0x1e60: loads with glc dlc, stores with glc) and sends
        // MSG_ORDERED_PS_DONE.
        //
        // The host has neither value, and the translator refuses both. The replacement decodes
        // the collision wave id 1 (wave 1, packer 0, nothing overlapping: bit 31 clear) and reads
        // 1 for the exiting wave. For a wave that has nothing to wait for, that is the title's own
        // path: s[0:1] = EXEC, the branch skips the wait. What differs is only in values nothing
        // reads behind the stretch: s1, s2, s4, s5, SCC and the packer's field (s[0:1], s[4:5] and
        // VCC are written right after it, s[2:3] before any read on either way on, the fall-through
        // and the branch to the end of the section). The exiting id is 1 and not 0 so that the
        // loop, if it were entered, would leave after one round (1 + !1 = 0xffffffff is above
        // s5 = 0 + !1); with 0 it would never leave.
        //
        // Every wave so runs the section at once, with no wait of its own: the ordering the
        // console's wait gives comes from the three UAVs declared rasterizer ordered
        // (`by_hash::ORDERED_VIEWS`), under which the host orders the accesses of overlapping
        // fragments at one pixel in primitive order.
        // The program 8c5ae9ea0f2158eb (the first 16 hex digits of its container's BLAKE3).
        Code{
            .len = 12544,
            .fnv = 0xc0b5'fee4'8189'eac6,
            .from = 0x2d3c,
            .to = 0x2dc8,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // The same, a76619e2dcb45652.
        Code{
            .len = 12544,
            .fnv = 0x0d3d'a701'c314'2bfc,
            .from = 0x2d3c,
            .to = 0x2dc8,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // The same, aafcf40b30b9df18.
        Code{
            .len = 12544,
            .fnv = 0x9dae'2159'b3ba'f2da,
            .from = 0x2d3c,
            .to = 0x2dc8,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // The same, c1dacd75698a5db8.
        Code{
            .len = 12544,
            .fnv = 0x360c'f888'fda3'ba53,
            .from = 0x2d3c,
            .to = 0x2dc8,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // The same, c94ff21793ffd81e.
        Code{
            .len = 12544,
            .fnv = 0xb9e3'5213'7512'6957,
            .from = 0x2d3c,
            .to = 0x2dc8,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // The same, f0296ce9fbe481cb.
        Code{
            .len = 12544,
            .fnv = 0x6e52'c079'642e'05b6,
            .from = 0x2d3c,
            .to = 0x2dc8,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // The same, 09cee52e3ebbdf51.
        Code{
            .len = 13120,
            .fnv = 0xafe8'a8de'c021'bf16,
            .from = 0x2f94,
            .to = 0x3020,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // The same, 1b1bee1ab00a82b5.
        Code{
            .len = 13120,
            .fnv = 0x666d'e27d'4f9d'bbb1,
            .from = 0x2f94,
            .to = 0x3020,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // The same, 5ac9e7769a54e90c.
        Code{
            .len = 13120,
            .fnv = 0x05f9'7ee1'33cf'94b3,
            .from = 0x2f94,
            .to = 0x3020,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // The same, bb3f113d13bd2788.
        Code{
            .len = 13120,
            .fnv = 0x3865'f318'9dcb'baa7,
            .from = 0x2f94,
            .to = 0x3020,
            .every_host = true,
            .words = POPS_NOTHING_TO_WAIT_FOR,
        },
        // PS_VoxelizeVisiblity: v56 is a park for scalars, lanes 0-4 (`v_writelane_b32` /
        // `v_readlane_b32`, and no other instruction names v56). The lane mask s[34:35] is parked
        // in lanes 3 and 4 at 0xa18/0xa38 and taken back at 0xe44/0xe4c; later, in the block
        // 0x2dac-0x31f0, which only the fall-through enters and leaves (no branch from outside
        // lands in 0x2dfc-0x3188 and none inside leaves it), s59 alone is parked in lane 3
        // (0x2df8) and taken back (0x3184). Where the two ways meet behind that block (0x3378),
        // the translator holds lane 3 as a mask on one edge and an opaque scalar on the other, and
        // refuses the program at 0x1020 ("an opaque lane mask"), though nothing reads lane 3 after
        // 0x3184 (the only later read of v56 is lane 0, at 0x3c6c, and no branch goes back to
        // 0xe44).
        //
        // The replacement parks s59 in lane 5, which no instruction of the program writes or
        // reads: the lane operand of the `v_writelane_b32` at 0x2df8 (its second word, 0x2dfc) and
        // of the `v_readlane_b32` at 0x3184 (0x3188). The write dominates the read and nothing
        // between writes lane 5, so s59 comes back the same, and lane 3 keeps the mask's low word,
        // which nothing reads either. On the console the code is as valid and does the same. The
        // stretch is every word from 0x2df8 to 0x3188 (whole instructions, from the
        // `v_writelane_b32` to the `v_readlane_b32`), the title's but those two.
        // The program 405bfb31f54125ae (the first 16 hex digits of its container's BLAKE3).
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
        // wave; v0, v1 the thread's x and y in the tile. The lanes taken out of EXEC on the way in
        // (outside the image at 0x94; the dry pixels at 0x128, by the test of the two gathers at
        // 0x118 with s6, which store nothing; and at 0x1f0 the lanes whose four texels picked at
        // 0x130-0x148 are all zero, which have stored their defaults at 0x1d4-0x1e4) are never put
        // back but for the wave sums of 0x570-0x6f0, which touch no LDS; each of those
        // `s_cbranch_execz` goes to the `s_endpgm` at 0x3834. So
        // from 0x1f0 (`s_andn2_b64 exec`) EXEC holds the tile's water lanes, or a part of them, at
        // every LDS access below. The tile's shared words: at 0x21c-0x238 thread 0 alone
        // (`v_or_b32 v19, v1, v0`, `v_cmpx_eq_u32 exec, 0, v19` at 0x224, EXEC put back from
        // s[10:11] at 0x238) writes LDS[0] = 0 and LDS[4] = -1 (`ds_write2_b32` at 0x230): the
        // identities of the `ds_max_u32` into LDS[0] at 0x440 and the `ds_min_u32` into LDS[4] at
        // 0x408, whose values are the f16 of a depth over the lane's y and x bytes (0x39c,
        // 0x3ec-0x3fc, 0x434-0x43c). The `ds_read2_b32` at 0x4c4 reads both words back, and
        // 0x4fc-0x530 pick the max lane and the min lane by those coordinate bytes. Nothing else
        // in the program touches LDS.
        //
        // When thread 0 of a tile is a dry pixel and other lanes are water, nothing writes the two
        // words: the min, the max and the two lanes picked from them come from whatever the memory
        // held, which on the host is undefined (a group's shared memory starts with no value). The
        // replacement is the `v_cmpx` at 0x224, so that every water lane writes the same two
        // constants to the same two dwords: the title's initial values in every tile that goes on
        // to use them, since EXEC at 0x408, 0x440 and 0x4c4 is a part of EXEC at 0x230. Nothing
        // between 0x224 and 0x238 reads EXEC but the store, v19 and v20 are written again at 0x24c
        // and 0x254 before any read, and the `v_cmpx` writes no other register. Where thread 0 is
        // water the words get the values they got before. On the console the code is as valid and
        // gives the same words.
        // The program 5dc3b25986622949 (the first 16 hex digits of its container's BLAKE3).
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
        // TV_Tiled_LocalLights 6f225b641c5b0708: the same tile and the same words as
        // CS_TV_Tiled 5dc3b25986622949 above. EXEC holds the water lanes from 0x200
        // (`s_andn2_b64 exec`; the lanes taken out on the way in are put back only for the wave
        // sums of 0x580-0x700, which touch no LDS, and their `s_cbranch_execz` go to the
        // `s_endpgm` at 0x5794); thread 0 alone (`v_cmpx_eq_u32 exec, 0, v19` at 0x238, EXEC put
        // back at 0x24c) writes LDS[0] = 0 and LDS[4] = -1 (0x244); `ds_min_u32` at 0x41c,
        // `ds_max_u32` at 0x454, `ds_read2_b32` at 0x4e4, the lanes picked by the coordinate bytes
        // from 0x520. The replacement is the `v_cmpx` at 0x238, for the same reason; v19 and v20
        // are written again at 0x260 and 0x268.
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
        // TV_Tiled_LocalLights 6f225b641c5b0708 again (a second stretch of the same code): the loop
        // over the light bits of one word, 0x3038-0x48bc, inside the loop over the words
        // 0x2f50-0x48c4 (whole_table). On entry s0 is the word's bits in range (0x301c: the
        // exchanged first-lane read at 0x3018 ANDed with the wave OR at 0x2fe4), and the compiler
        // carries the bits still to visit through a VGPR: `v_mov_b32 v105, s0` (0x3030) or
        // `v_mov_b32 v105, s6` (0x3038, s6 = s89 ^ s88 from 0x48b4) and back with
        // `v_readfirstlane_b32 s88, v105` (0x3040). The loop ends when one bit is left
        // (`s_cmp_eq_u32 s88, s89`, 0x48b8; s89 = 1 << ff1(s88), 0x3048-0x3050), after at most 32
        // rounds. EXEC at 0x3030 and 0x3038 is the lanes of the region at 0x2ea4 (none taken out
        // until 0x3058; 0x48b0 puts back EXEC of 0x3044), never empty there, so the console's s88
        // is s0, then s6: scalars of the wave. On a host of 32-lane waves the read at 0x3040 stands
        // where not every lane runs and is the host wave's own first lane; a host wave with no lane
        // of the region (the other one has them, or the region's lanes skip at 0x3028 when s0 is 0
        // while the others go round) reads a thread whose v105 the v_movs never wrote. Its s88
        // then never changes, and unless that stale number has one bit set the loop has no end.
        // The replacement moves the scalar itself: s_mov_b32 s88, s0 and s88, s6 in place of the
        // two v_movs, and no read at 0x3040. v105 is written again at 0x3054 under the same EXEC
        // before any other read (0x3058; 0x4880 on), so no lane's v105 changes for anything that
        // reads it. On the console the code gives the same s88.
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
        // CS_TransmissionVolumetrics 6871d6e4b3ac9a10, the transmission volumetrics for water
        // run over the whole half-size image (8x8 groups, one console wave, group ids x and y
        // from s7 and s8), where CS_TV_Tiled 5dc3b25986622949 runs over a tile list: the title
        // dispatches it directly at ceil(W/8) x ceil(H/8) of the half-size image (140x79 at a
        // render size of 2227x1252). Each lane gathers two depths at 0xc0
        // and 0xc8: table +0x160 (the water depth) and +0x100 (a 1x1 fallback texture in the
        // runs looked at). At 0x100 the lanes whose first gather is all zero branch to 0x108; of them those
        // whose second is all zero too store their defaults at 0x178-0x180 and leave, the rest
        // run the first copy of the body (0x194 to 0x587c); the other lanes, those with water,
        // run the second copy (from 0x5880, EXEC from `s_andn2_b64 exec, s[80:81]`). The two
        // copies are the same code. Each begins as CS_TV_Tiled's tile does: thread 0 alone
        // (`v_or_b32 v20, v1, v0`, `v_cmpx_eq_u32 exec, 0, v20`, EXEC put back from s[14:15]
        // after the store) writes LDS[0] = 0 and LDS[4] = -1 (`ds_write2_b32`, 0x1cc and
        // 0x58c4), the identities of the `ds_min_u32` into LDS[4] (0x3c0, 0x5ac0) and the
        // `ds_max_u32` into LDS[0] (0x414, 0x5b18), and the `ds_read2_b32` (0x4b4, 0x5ba8)
        // reads both back to pick the group's min and max lanes. Nothing else touches LDS.
        //
        // A group whose thread 0 is a dry pixel and whose other lanes are water runs the second
        // copy with nothing having written the two words: the min, the max and the lanes picked
        // come from undefined memory, and the group's texels of the transmission data are
        // wrong (CS_Transmission cad2edef5ecea3ba then finds no weight at its taps and writes
        // black 16x16 blocks of render pixels along the waterline). The replacement is each
        // `v_cmpx`, as for CS_TV_Tiled: every lane of the copy writes the same two constants
        // to the same two dwords before its `ds_min`/`ds_max`, since EXEC at those is a part of
        // EXEC at the store. The first copy has no lanes where the second gather reads a zero
        // texture, so no group runs both copies and inherits words from the other; where thread
        // 0 runs the copy the words are those it wrote before. v19 and v20 are written again
        // before any read (0x1d8 and 0x1e0; 0x5934 and 0x5a88), the `v_cmpx` writes no other
        // register, and nothing between it and the EXEC restore reads EXEC but the store.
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
        // CS_TransmissionVolumetrics 6871d6e4b3ac9a10 again: the second copy's thread 0 store.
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
        // CS_TransmissionVolumetrics_VolumePortalsOnly a10179ab7eda0dc3: the same program with
        // the same two copies and the same words (first copy `v_cmpx_eq_u32 exec, 0, v19` at
        // 0x1c0 before the `ds_write2_b32` at 0x1cc, v19 and v20 written again at 0x1e0 and
        // 0x1e8; second copy from 0x5714, the `v_cmpx` at 0x5728 before the store at 0x5734, v19
        // and v20 written again at 0x5748 and 0x57b8). The replacement is each `v_cmpx`, for the
        // same reason.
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
        // VS_WaterResolveTiled_Variant 24abbd85477b8da6, the vertex program of the four water surface
        // draws (PS_ResolveDeferred_0..3): six vertices for each 128x128 block of the screen, the
        // block the vertex number / 6, two triangles that cover it. The corner comes from bits 1
        // and 0 of the vertex number, after `v_cndmask_b32 v0, v0, v7, vcc` at 0x1d8 adds 2 to it
        // (v7 = v0 + 2 at 0x1a4) for the vertices whose place in the block, v3 = v0 - 6 * block at
        // 0x1c8, is above 2 (`v_cmp_lt_u32 vcc, 2, v3` at 0x1cc): places 0..5 take the corners of
        // vertex numbers 0, 1, 2, 5, 6, 7 of the block's start, and the two triangles cover the
        // block. The translation rebuilds vcc at 0x1cc from the mask tests whose results vcc held
        // before (a chain of i1 selects over the block masks' bits and the user data flags, which
        // reduces to the compare wherever a lane reaches it), and the host runs it as if the compare
        // were false: in PIX's vertex outputs of a capture (frame at 2304x1296, the first of the four
        // draws, 1188 vertices) places 3..5 take the corners of numbers 3, 4, 5, the second triangle
        // of each block crosses the first, and half-blocks along a diagonal are never covered: the
        // water's stencil and colour have diamond and rectangle holes there.
        //
        // The replacement computes the same number without vcc: v3 = ((place + 1) >> 1) & 2 (2 for
        // places 3, 4, 5, 0 for 0, 1, 2) added to v0, with 6 * block as one `v_mul_u32_u24` (the
        // block is below 2^24) in place of the shift and `v_lshl_add_u32`, so that the stretch keeps
        // its length. The other instructions are the title's, in its order but the block product
        // before the second `v_rcp_f32` that reuses v4. vcc and v7 are read nowhere after 0x1d8, and
        // v3 and v4 are written again before any other read (0x1dc and 0x1d0).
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
        // TV_GenerateTiles (#1aa247ed3653b616), the water's tile lists: dark blocks on the water.
        // Each of its two tile-list allocations (`buffer_atomic_add` of the counter buffer's
        // dwords 0 and 8) elects one lane (`v_cmpx_eq_i32 exec, s14, v6` with s14 the first lane of
        // EXEC), adds the lane count (`s_bcnt1_i32_b64`) and hands each lane base + its rank
        // (`v_readfirstlane_b32` and `v_mbcnt`). On a host of 32-lane waves the lanes of one console
        // wave reach the allocation on different loop passes: a part without the elected lane takes
        // slots another part reserved, so tiles are overwritten and lose their light. Here every
        // lane takes its own slot: no election, an add of 1, and the atomic's own result as its
        // slot (base 0, rank the result). The rest is the title's code; the stretches keep their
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
                0xE0C8'4000, // 6dc buffer_atomic_add v5, off, s[36:39], 0 glc (dword 0)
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
        // TV_GenerateTiles' second allocation (dword 8): see the first.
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
                0xE0C8'4020, // 740 buffer_atomic_add v5, off, s[36:39], 0 offset:32 glc (dword 8)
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
        // CS_GenerateRayCoords (022eb4531da1421b) emits a 2x2 block of fog reconstruction tiles
        // per group; the last group can reach one tile past the visible grid on either axis, and
        // that padding took slots from the compacted lists. Only tiles inside the list's own
        // dimensions (s12 width, s13 height, the list stride) are written. A 16384x16384 fog image
        // has at most 2048x2048 8x8 tiles, so two lists of width*height entries fit signed 32-bit
        // indices. The last instruction keeps its offset: a PC-relative table read follows it.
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
                // active lanes hold the unpacked tile coordinate in v0 (x) and v5 (y)
                0x7da8000c, // v_cmpx_gt_u32 s12, v0 (x < width)
                0x7da80a0d, // v_cmpx_gt_u32 s13, v5 (y < height)
                0xbf880016, // s_cbranch_execz 0x7b4 (exit before the atomic and the store)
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
        // The reflections' spatial filters, SpatialFilter_Std (63381c3250b287fa) and SpatialFilter
        // (ff6fdf23ce0b9048), where reflections are traced at the screen's size (global illumination
        // ultra; s6 is 1 at half size and 2 at full, taken from the two widths at 0x50-0x60). The
        // consoles trace at half size only, and at full size two steps still go by half:
        // - A texel's colour goes to the pixels at twice its place, and the resolve that follows
        //   (71883e40620a567a) reads it at the place itself: it got another texel's colour, or what
        //   an older frame left. The stores' eight coordinates double by s90 = 2 - s6 now: 0 at full
        //   size here means no doubling.
        // - The title gives them its list of tiles with one group a tile, and they took the group's
        //   number apart as four a tile: a quarter of the tiles was filtered, each at half its place.
        //   A group takes a whole tile now, a quarter of it a pass: s91 the pass, s93 the passes
        //   (s6 * s6), s92 the group, s[94:95] EXEC and s96 the title's s4 as the program starts.
        // Neither program names those registers. At half size there is one pass and every value is
        // the title's. Both have the same head; their stores and ends lie at different offsets.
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
                  0xBF82'FF74,  // 29c s_branch 0x70 (was s_endpgm)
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
                  0xBF82'FAE4,  // 14dc s_branch 0x70 (was s_endpgm)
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
                  0xBF82'FF71,  // 2a8 s_branch 0x70 (was s_endpgm)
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
                  0xBF82'F240,  // 376c s_branch 0x70 (was s_endpgm)
              } },
        // The sun shadow tiles' two classifiers, 2f03a2df10503cef and 6298cb5bfeb38e94 (the depth
        // pass's): a tile's byte is its least class and, four bits up, its greatest. The least is
        // masked to four bits (0x1318, 0xc68), the greatest is not, and it can carry the flag above
        // the class (45 is class 13 with bit 5). In a byte that keeps the low eight bits the flag is
        // gone; where the store holds the value at 255 instead, both classes read as 15 and the tile
        // is dark. Both are masked here. SCC is read by neither program before it is written again.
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
        // The lamp shadow tiles' ray budget, 7b2c3c1db2298f44: v11..v22 hold the twelve words of the
        // lamps over a tile, v28 and v29 the first and last word to walk, and v_movrels_b32 at 0x14e4
        // reads word v28 as v11 + v28. The last word there is, is number 11: a larger end would read
        // registers that hold no lamps. The words 0x114c..0x1170 move one down for the minimum; the
        // copy of 0 into v42 at 0x116c, which 0x112c has already made, goes.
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
        // that a byte of its own names (0, 1 or 2; times 4 in v64, v67), the rows four registers apart. The console
        // reads one register by M0, so it goes round each of the three reads once for every row its lanes ask for; as
        // M0 may name any register from the first row up, the translation compared it with some fifty, each turn. Here
        // each lane picks its own row with two compares. VCC, s2, M0 and s[0:1] are written again before they are read.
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
    };
    return table;
}

namespace {

// A read of an atlas word in a program: `v_and_b32 light, 63, word` and `v_bfe_u32 kind, word, 6, 2`
// side by side at `at`, and at `squared` the `v_mul_legacy_f32 out, in, in` that takes the light out
// of its square root.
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

// The five local shadow traces and the two Poisson-disc denoisers, which read the atlas and store
// into it. Left in the title's order they stored their words turned round beside the two writers'
// below: dark boxes and streaks round cars under lamps.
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

// Every place of atlas_programs() in the layout below, each edit in the title's own room: the light
// is the word >> 2 and the kind its low two bits, the square and the square root are moves, and a
// store puts the light above the kind.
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

}  // namespace

// The shadow-mask atlas of the ray-traced local shadows (8x8 tiles of bytes).
// The tiled lighting reads it as a plain visibility, byte / 255; the passes
// that make it store `min(class, 3) << 6 | round(63 sqrt(v))`. A fully
// shadowed pixel (class 3, value 0: 0xC0) is then lit at 192/255 and a lit
// one of class 0 at 63/255, so tiles with an atlas block lose their shadow
// or darken: the 16x16 pixel blocks around local lights. In the layout
// below, `round(63 v) << 2 | class`, the lighting reads a byte within 3/255
// of v, the visibility itself (no square root). First the two programs that only
// store into the atlas, each `round(63 sqrt(v))` with class 0: the square root
// becomes a move and the value is shifted up by 2. Then the seven that read it
// too (atlas_programs). The replacements of the same path read and write the
// same layout.
const std::vector<Code>& atlas_layout_table() {
    static const std::vector<Code> table = [] {
        std::vector<Code> rows{
        // CS_TraceShadowRays_ScreenSpaceOnlyFullRes, eb9a057a81d18c42. It stores v[5:8] into
        // the atlas (table 1 +0x160) and its twin (+0x140) at 0x6404 and 0x6410: v5 is
        // v_cvt_u32_f32 of v_fma_f32 v5, 63.0, sqrt, 0.5 (0x60d0-0x60ec), copied to v6..v8 and
        // not written in between. The stretch 0x60d8..0x60f0 makes room for the shift: of its
        // two s_mov_b64 .., exec (0x60d8 into s[36:37], 0x60dc into s[6:7]), which save the
        // same exec, the second goes, and its one read (s_mov_b64 exec, s[6:7] at 0x6318)
        // reads s[36:37], which nothing writes after 0x60d8. Every path to the stores runs
        // 0x60d8..0x60f0, and nothing branches into it.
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
        // CS_TraceShadowRays_ScreenSpaceOnlyCheckerboard, e6ac855a4cddb16d (it reads the atlas
        // nowhere). It stores two values into the atlas and its twin (0x70a8-0x70c4), one for
        // each pixel of a checkerboard pair, chosen by v_cndmask_b32 at 0x7078 and 0x7084: the
        // lane's own, v5 = v_cvt_u32_f32 of v_fma_f32 v9, 63.0, sqrt, 0.5 (0x6ccc-0x6cec),
        // class 0; and the other pixel's, v6 at 0x704c, a neighbour's v5 (quad_perm copies at
        // 0x6f5c, 0x6f64, 0x6f9c) or `min(class, 3) << 6 | value` made at 0x6f94. Both take the
        // layout: v5 is shifted where it is made (so its copies are too), and the store at
        // 0x6f94 puts the value above the class. Room for the shift: the title's words at
        // 0x6cd4-0x6cdc are s_and_b32 s0, s80, exec_lo; s_mov_b32 s36, exec_lo; s_and_b32 s39,
        // exec_lo, s0. s0 there is the first of them's (nothing between writes s0, s80 or
        // exec_lo), so s39 = s80 & exec_lo, and SCC is the same; s0 is read nowhere else before
        // it is written again (nothing branches into 0x6cd4..0x6cf0), so the two s_and_b32
        // become one.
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

// CS_TemporalResolve2_Water (9a33a94e28209a2f): at full resolution (global illumination ultra)
// the resolve doubled its lane's pixel, so the water's reflection was drawn at twice its size and
// three quarters of the target were never written. The doubling becomes no shift at full
// resolution (s96 = 2 - s75: s75 is 2 at full resolution and 1 at half); at half resolution every
// value is the title's. Its dispatch record at full resolution is the gpu side's (draw/drawcmds.cpp).
//
// The nine places it tries for a pixel's history (0x11db8 on) are pixels of the target. At half
// resolution each is halved, then set to the pixel of its 2 x 2 the last frame traced; at full
// resolution that second half is skipped, and the halved place was read: water took its history from
// half as far from the picture's corner. Here only the way that sets it halves.
//
// It writes four pixels: at half resolution the 2 x 2 of its traced pixel, at full resolution its own
// and three that are other lanes', in no order. At full resolution (s96 is 0) it ends after its own.
// VCC, which of its two targets it writes, stays as it is from 0x12ee4 to the end.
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
                  0xBF87'002A,  // 11e9c s_cbranch_vccnz 11f48 (was at 0x11ea4)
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
                  0xF020'1F08,  // 12f98 image_store v[13:16], v[0:1], s[0:7]: its own pixel (0x12f9c)
                  0x0000'0D00,
                  0xBF85'0083,  // 12fa0 s_cbranch_scc1 131b0: the end
              } },
        Code{ .len = 78528, .fnv = 0x50dd'1599'dd20'8467, .from = 0x1305c, .to = 0x13060, .every_host = true,
              .words = {0xBF80'0000} },  // s_nop 0 (was s_and_b64 vcc, exec, s[8:9])
        Code{ .len = 78528, .fnv = 0x50dd'1599'dd20'8467, .from = 0x13100, .to = 0x13104, .every_host = true,
              .words = {0xBF80'0000} },  // s_nop 0 (was s_and_b64 vcc, exec, s[8:9])
    };
    return table;
}

// The reflections' temporal resolves with a tile that holds every texel a group reads. Their group
// fills an 8x8 tile of the source around its 8x8 block of pixels, from block / ratio - 2 (ratio: the
// source's scale to the target), and keeps it in group memory: dword 0 a flag, then the texels'
// packed coordinates (dwords 1..64) and colours (three dwords each, 65..256), column-major. At
// ratio 2 (low to high global illumination) a block and its 5x5 taps stay inside it. At ratio 1
// (global illumination ultra) they reach columns and rows 0..11, and the reads past the eighth took
// another entry's bits or what the memory held before (dashes on glossy cars and glass, two
// pixels of every 8). Here an entry is at column * 16 + row, its colour at dword 1 + 3 * entry, its
// coordinates at 769 + entry, 1,025 dwords in all (lowering_of), so no read has to be held back.
// The 64 threads fill it in rounds. At ratio 2 one round fills the title's own 8x8, thread i column
// i & 7 and row i >> 3, and every value is the title's. At ratio 1 three rounds fill 16 columns of
// 12 rows, thread i of round n column j & 15 and row j >> 4 of j = i + 64 n. Each entry holds what
// the title's fill computes for its texel, clamped to the source as the fill clamps.
//
// The words, by what they do: the mask and the shift that give column and row are picked by the
// ratio in place of a test that every thread passes and the skip behind it, and of a copy of EXEC
// nothing reads; the loop's number is counted up in place; a thread leaves the loop when its row is
// past the mask less 8 (7 at ratio 1: the third round's, -1 at ratio 2: every one); the shifts by 3
// that made an entry's place are by 4; the reads and writes take the new places.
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

// Of glass (TemporalResolve1_Alpha, 34992f2b65a789a5). Its ratio is that of the texels it takes: 2 also
// at full size where few of a group's texels were traced and it takes one of every 2 x 2.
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

// The program that marks the pixels that get a reflection ray (f0c91b4d2578f5bf) fades reflections out
// with roughness by a noise that moves with the frame's number & 7. The upscaler's sample places turn
// in as many frames or a multiple, so a place can meet the same noise each time and its grain
// stands still. Here the number is whole; the conversion behind each place takes its low 8 bits, so
// the noise comes round after 256 frames. The places are the nine reads of that number.
// VICIOUS_LONG_NOISE.
const std::vector<Code>& long_noise_table() {
    static constexpr std::pair<size_t, uint32_t> WORDS[] = {
        {0x32ac, 0xbe970330}, {0x3368, 0xbe970330}, {0x3428, 0xbe970330}, {0x3690, 0xbe970330}, {0x374c, 0xbe970330},
        {0x37fc, 0xbe970330}, {0x39c8, 0xbe940330}, {0x3a84, 0xbe940330}, {0x3b34, 0xbe840330},
    };
    static const std::vector<Code> table = words_at(16512, 0xdba2'8495'e5b3'36c0, WORDS);
    return table;
}

// The main lighting programs and the lit materials that take the most time of the card walk a tile's
// lights one by one. A light's reach (1 less the square of its range times the squared distance, not
// below 0) is a factor of all it adds, but the console works it out inside the light's shape: a lane
// beyond the reach has read the shadow mask by then and shapes the light for nothing. Here the lane
// leaves in front of the shadow, with the weight 0 the shape would have given it.
//
// Each light starts with a run of moves that zero the shape's results for the lanes that leave by the
// test behind the run (`v_cmpx_lg_f32 exec, 0, <weight of the cutting planes>`). Of those only the
// weight that the light's last test reads is read for such a lane, and the lanes that stay get all of
// them zeroed a second time behind the shadow. So the run holds the weight's zero and the test of the
// reach. The numbers are the shape's own; a tube (type 2) measures from its nearest point and is let by.
// A factor that is not a number is 0 on the console as here.
namespace {

struct FarLights {
    uint32_t len;
    uint64_t fnv;
    uint32_t at;      // the run's first byte
    uint8_t dwords;   // its length
    uint8_t kept;     // the scalar that keeps the lanes of the light
    uint8_t weight;   // the vector the light's last test reads
    uint8_t range;    // a scalar written before it is read from here on
    uint8_t record;   // the scalar with the light's byte in the buffer
    uint8_t buffer;   // the first of the buffer's four scalars
    uint8_t squared;  // the vector with the squared distance
    uint8_t type;     // the vector with the light's type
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

}  // namespace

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

// Of nine texels, the one with the greatest depth and its place (488b12f581b37bfc, which takes the
// motion of the nearest surface around a pixel and tells by it whether the pixel was seen before).
// The title steps over each neighbour outside the picture with two branches, eighteen in all, each
// around one read of group memory; the pixels of a picture's inside take none of the skips. Here the
// columns and rows that lie inside are three lane masks each, worked out once, the nine depths are
// read by every pixel (group memory holds a texel for each, 0 outside the picture), and one outside
// counts as the lowest number, with which the search begins and which wins nothing. The order of the
// nine, the first of equals and a depth that is no number come out as before.
const std::vector<Code>& near_depth_table() {
    static const std::vector<Code> table = {
        // 0x154-0x5c4: from the zeroed place to the last EXEC put back; EXEC is whole throughout.
        // VCC, read behind it (0x614), is not written.
        Code{.len = 2880, .fnv = 0x23e5'bdac'98f9'85c4, .from = 0x154, .to = 0x5c8, .every_host = true,
         .words = {
                0x4A18'2AC1,              // 154 v_add_nc_u32 v12, -1, v21
                0x4A14'06C1,              // 158 v_add_nc_u32 v10, -1, v3
                0x4A1A'2A81,              // 15c v_add_nc_u32 v13, 1, v21
                0x4A16'0681,              // 160 v_add_nc_u32 v11, 1, v3
                0xBE86'03FF, 0xFF7F'FFFF, // 164 s_mov_b32 s6, 0xff7fffff
                0xBF8C'C07F,              // 16c s_waitcnt 0xc07f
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
                0xD8D8'0058, 0x1000'000F, // 360 ds_read_b32 v16, v15 off:88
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

// CS_RTConstantCostShadowsTileClassificationNormalCones: which of a 16x16 tile's local lights get
// shadow rays, and how many. Its first loop weighs the lights of the tile's masks, its second gives
// each its rays by its share of their sum. The weights are halves in v23..v30: room for 16 lights,
// and the lights past the 16th are dropped from both loops, so under many lamps, or where a tile
// holds a near and a far surface and the lights of both, a lamp's shadow stops at the tile's edge.
// Here a weight is a dword of group memory, lane + 64 * its number, 48 to a lane. The queues the
// second loop appends to hold 48 lights' records for every tile, so none can overflow. A lane
// reads what it wrote itself alone: nothing to wait for. The sum stays in v41 as it was.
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
                  0xD834'0000, 0x0000'5156, // ds_write_b32 [v86], v81: the weight
                  0x7E68'0354,              // v_mov_b32 v52, v84: the next number
              } },  // (was: the half v52 names of v23..v30 replaced)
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
              } },  // (was: the half v38 names of v23..v30)
    };
    return table;
}

// The screen probes of global illumination ultra: one on every 8 x 8 pixels, a level the console
// never runs. CS_ScreenProbes_ActivateProbes and CS_ScreenProbes_ActivateRays read maps made for
// blocks of 16 x 16 pixels (each block's nearest and farthest pixel, and their depths) by the
// number of the probe's cell, which is the block's number at 16 pixels only. At 8 the cells took
// other places' pixels and depths, probes lay outside of their cells, and a tile held up to 382
// probes where its part of the ray list has room for the rays of 256: rays were written over each
// other or never traced, and their results were what the memory held before. Here the maps are
// read by the block the cell is in, and a probe takes the block's pixel only where it is its own
// cell's; every probe then has its rays. Cells of 16 and 32 pixels keep every value the title's
// code gives them. Neither program has room for it: each gets a stretch behind its end, reached
// and left by the far jump the title's compiler writes, in registers nothing there holds.
const std::vector<Code>& gi_ultra_probes_table() {
    static const std::vector<Code> table = {
        // CS_ScreenProbes_ActivateProbes: to the stretch behind its end.
        Code{ .len = 488960, .fnv = 0xcd23'0f7c'c5d9'725e, .from = 0x2f8, .to = 0x34c, .every_host = true,
              .words = {
                  0xBEB0'1F00, // 2f8 s_getpc_b64 s[48:49]
                  0x8030'FF30, 0x0007'7304, // 2fc s_add_u32 s48, s48, 0x77304: to 0x77600
                  0x8231'8031, // 304 s_addc_u32 s49, s49, 0
                  0xBE80'2030, // 308 s_setpc_b64 s[48:49]
              } },
        // The nearest and the farthest pixel's depth, read by the block.
        Code{ .len = 488960, .fnv = 0xcd23'0f7c'c5d9'725e, .from = 0x5c0, .to = 0x5c8, .every_host = true,
              .words = {
                  0xF000'1108, 0x0006'0A1A, // 5c0 image_load v10, v[26:27] (v[0:1]), s[24:31]
              } },
        Code{ .len = 488960, .fnv = 0xcd23'0f7c'c5d9'725e, .from = 0x5dc, .to = 0x5e4, .every_host = true,
              .words = {
                  0xF000'1108, 0x0008'0B1A, // 5dc image_load v11, v[26:27] (v[0:1]), s[32:39]
              } },
        // Whether that depth is missing in the cell: never where the pixel is another cell's.
        Code{ .len = 488960, .fnv = 0xcd23'0f7c'c5d9'725e, .from = 0x65c, .to = 0x664, .every_host = true,
              .words = {
                  0x021A'3880, // 65c v_cndmask_b32 v13, 0, v28 (1), vcc
              } },
        Code{ .len = 488960, .fnv = 0xcd23'0f7c'c5d9'725e, .from = 0x66c, .to = 0x674, .every_host = true,
              .words = {
                  0x021C'3A80, // 66c v_cndmask_b32 v14, 0, v29 (1), vcc
              } },
        // Behind the end: v26, v27 the block; v28, v29 whether the block's two pixels are the cell's; their places folded into it.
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
        // CS_ScreenProbes_ActivateRays: to the stretch behind its end.
        Code{ .len = 333760, .fnv = 0x8631'd364'a1b0'2e46, .from = 0xc50, .to = 0xc68, .every_host = true,
              .words = {
                  0xBEC6'1F00, // c50 s_getpc_b64 s[70:71]
                  0x8046'FF46, 0x0005'0B6C, // c54 s_add_u32 s70, s70, 0x50b6c: to 0x517c0
                  0x8247'8047, // c5c s_addc_u32 s71, s71, 0
                  0xBE80'2046, // c60 s_setpc_b64 s[70:71]
              } },
        // Behind the end: the maps read by the block.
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

// The last picture pass, 6318f669e4f17d65. Its local exposure takes the logarithm of the colour's
// luminance plus 1e-8. An upscaler's filter leaves pixels beside bright lights a little below 0:
// the logarithm then is no number, the exposure and the three channels with it, and max(0, ..)
// writes the pixel black. The luminance goes in without its sign: the same bits for every colour
// from 0 up, and each channel below 0 is still made 0 at the end.
const std::vector<Code>& last_picture_table() {
    static const std::vector<Code> table = {
        Code{ .len = 5952, .fnv = 0xd615'4469'48ff'59d1, .from = 0xa8c, .to = 0xa94, .every_host = true,
              .words = {
                  0xD5A7'010C, 0x0000'010C, // a8c v_log_f32 v12, abs(v12); the s_waitcnt behind it goes
              } },
    };
    return table;
}

// The lowering rules by the code's key (Row).
const std::vector<Row>& rules_table() {
    static const std::vector<Row> table = {
        // CS_RaytracingResolve_ae7b7f3c_Wrapped and CS_RaytracingResolve_b1139868_Wrapped: the layers
        // of a surface's material, each as the console compiler laid out
        //     valid = false;
        //     if (index >= 0) { record = layer[index]; valid = (record.a | record.b) != 0; }
        //     if (valid) { ... }
        // with `valid` in a VGPR (offsets of 0ae69044bfd15035; each entry lists its own). The block that
        // holds the layer's index (`v_readfirstlane_b32 s60, v47` 0x42a4) sets the flag to 0
        // (`v_mov_b32 v47, 0` 0x42a8) and leaves past the record's loads when the index is negative
        // (`s_cmp_lt_i32 s60, 0`, `s_cbranch_scc1` 0x42b0), into the join that tests the flag
        // (`v_cmp_eq_u32 vcc, -1, v47`, `s_andn2_b32 vcc, exec, vcc`, `s_cbranch_vccnz` 0x4318-0x4324;
        // in the first layer of the other programs `s_xor_b32 .., vcc, -1`, `s_or_b32` with the test of
        // the record's first dword, `s_and_b32 vcc, exec, ..`). Every lane that comes over that edge
        // holds 0 in the flag, so the branch takes it past the layer's code (0x5754). The registers the
        // record's loads would have written (`s_buffer_load_dwordx4 s[0:3]` 0x42d4, `.._dword s7`,
        // `.._dwordx8 s[12:19]`) hold on that edge what another path left: dwords of the buffer
        // descriptor of the layers' index table (`s_load_dwordx4 s[0:3], s[4:5], 0x960` 0x4280), a lane
        // mask (s7: `s_xor_b32` 0x37bc; s6 or s9 in the second layer of 4e69dc8770bf27fc,
        // a73284b60aa303ed, 52ab310c43b9f99c: the masks of the first layer's own test). The layer's
        // code reads them (`s_cmp_eq_u32 s1, 0` 0x5354 is reached only from the flag's -1), and from
        // the branch's target no path reads them before it writes them (walked over every path of the
        // code, with the next layer's flag 0 again where its index is negative). The lowering's own
        // walk (`Lower::live_edges`) takes the join's value for read in the layer's code, behind the
        // flag's test, which it cannot decide on that edge; before it, the value on such an edge became
        // 0, read by no lane either. Each entry names the edges where a value without a host form comes
        // in, with the branch's target.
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
        // (the same layer code 8 bytes on)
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
        // second as above)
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
        // loads with the flag v21 at 0; s12 holds a dword of a texture descriptor loaded at 0x25ec or
        // 0x2470 there, or a mask, and the layer reads it at 0x2870)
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
        // CS_PrescalarizeLightLoop: per pixel a bit mask per depth bin, an array of 12 dwords in
        // v3..v14, filled in the loop 0x2c8-0x484 over the bins v28 = v21 .. v19, both clamped to 0 ..
        // 11 (`v_med3_u32 .., 0, 11` 0x234, 0x23c), through `v_movrels_b32 v31, v3` (0x434) and
        // `v_movreld_b32 v3, v29` (0x464) with M0 = v28 (a waterfall over the lanes' values,
        // 0x420-0x43c, 0x450-0x46c). The block before the loops (0xe4) clears the array with a copy of
        // 16 registers, `v_mov_b32` v3..v18 from s0..s15 (0x1ac-0x1f8), of which s0..s11 are 0:
        // v15..v18 take s12..s15, the first four dwords of the UAV descriptor loaded at 0xa0 (address
        // and format). The translation names every VGPR from v3 up as the moves' operands, M0 being a
        // number it does not bound, so those dwords reach the moves' reads through the outer loop's
        // join (0x280). The console's M0 is at most 11: the moves read and write v3..v14 only, and
        // v15..v18 are next written at 0x4b4-0x4cc, before anything reads them. (The value at that edge
        // was 0 before the lowering looked at edges, and no lane read it.)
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

// Rules by the program's own hash (Rule).
const std::vector<std::pair<uint64_t, Rule>>& whole_table() {
    static const std::vector<std::pair<uint64_t, Rule>> table = {
        // CS_GenerateShadowMasks_HairOnly (8 x 8 threads: one 8 x 8-pixel tile per console wave).
        // The wave is the tile, and its 64 lanes are also 64 workers on a list:
        // - 0x7128-0x7364: six reductions over all 64 lanes (`s_or_saveexec_b64 s16, -1`, DPP
        //   rows of `v_min_f32` / `v_max_f32`, `v_permlanex16_b32`, `v_readlane_b32` of lanes 32
        //   and 0): the minimum and maximum of the tile's positions, its bounding box.
        // - 0x7368-0x75e0: lane n tests list entries n, n + 64, ... against that box (`v_mbcnt`
        //   of -1 is the lane's number, `v_cmpx_gt_u32 s26, v27`, `v_add_nc_u32 v27, 64, v27`),
        //   a loop the wave leaves together (`s_cbranch_scc1` at 0x75e0 on a mask operation).
        // - 0x1ba4, 0x1bd0, 0x27e4 ... 0x762c: `s_bcnt1_i32_b64` of masks as "some pixel of
        //   the tile" / "every pixel of the tile" choosing the path of the whole tile.
        // - 0x7720-0x7ad8: the tile's results go out through first-lane atomics
        //   (`buffer_atomic_add` at 0x782c, 0x7908, 0x7a70, `buffer_atomic_umax` at 0x78a0) with
        //   counts over the tile's lanes, and through LDS (0x79f0, 0x7ad8).
        // Each host wave on its own gives the upper four rows of the tile their own box, tested
        // by lanes 32-63 against entries 32-63 only, and two paths through one tile.
        {0x0a5ecfee6b79e13b, Rule::WaveWide},
        // CS_ShadowUnifiedClearRT and CS_ShadowUnifiedClearRaster (16 x 16 threads, a group of four
        // console waves, one group a 16 x 16-pixel tile of the 736 x 416 shadow mask): each clears
        // the tile's pixels of the mask and its targets, then sorts the tile into the lists the
        // per-class shadow passes run on by indirect dispatch:
        // - 0x724-0x7d0: reductions over all 64 lanes of each wave (`s_or_saveexec_b64 -1`, DPP
        //   rows of `v_min_f32` / `v_max_f32`, `v_permlanex16_b32`, `v_readlane_b32` of lanes 32
        //   and 0): the minimum and maximum over the wave.
        // - 0x6fc-0x804: `s_bcnt1_i32_b64` of a compare over the wave, `s_ff1_i32_b64` of EXEC and
        //   `v_mbcnt`: the wave's first lane writes the wave's results to LDS (0x82c, 0x83c).
        // - 0x850-0x950: after the group barrier the four waves' results are read back and the
        //   tile's class taken with first-lane reads.
        // As two 32-lane host waves meeting in LDS the plain form translates, and the mask came
        // out in 16 x 16-pixel blocks around the player and over distant ground (F7 frame 2192: the
        // mask clean before the per-class passes, blocky after). Folded, one host wave decides for
        // each console wave as the console does.
        {0xeab96ed5d1684967, Rule::Folded},
        {0x0c028454b58543f0, Rule::Folded},
        // The rest of the ray-traced shadow tiles' chain, on the tables of CS_ShadowUnifiedClearRT,
        // ahead of the per-class trace passes' indirect dispatches: CS_ShadowTileClassify (7 x 5
        // groups), CS_ShadowTileBalanceRTCost (7 x 5) and CS_CopyShadowTileCounts (1 x 1), each a
        // console wave64 program with first-lane reads (`v_readfirstlane_b32`) under
        // `s_and_saveexec_b64`. Their plain form runs each console wave as two 32-lane host
        // waves, each reading the first lane of its own half. Folded, one host wave is the
        // console wave.
        {0x9991e29feaa26e3e, Rule::Folded},
        {0x7b2c3c1db2298f44, Rule::Folded},
        {0x1b665832ef2a0ca6, Rule::Folded},
        // CS_WriteRTClassificationResults (1024 threads, 16 console waves a group), which places each
        // tile in the lists of its classes: per-class counts of each console wave (`s_bcnt1_i32_b64`,
        // `v_mbcnt`), their sums over the group's waves in LDS, then each lane's slot. Its plain form
        // asks for host waves of 64 lanes; folded, one host wave is the console wave and the slots are
        // the console's. Run in place of its replacement (shader_replace.cpp, kFoldedOverReplace).
        {0x4e9b58cc637d9272, Rule::Folded},
        // CS_DenoiseSpatialSeparableY (92 x 52 groups at 736 x 416, one console wave an 8 x 8-pixel
        // block of the ray-traced shadow output, after CS_DenoiseSpatialSeparableX): a ballot's count
        // (`s_bcnt1_i32_b64`), `v_mbcnt` and first-lane and lane reads over the console wave. Its
        // plain form runs each console wave as two 32-lane host waves; folded, one host wave is the
        // console wave. F7 frame 1938: tiles out of line in that output over foliage and walls.
        {0x58eaf4a171102e0a, Rule::Folded},
        // CS_HairTileClassify, which sorts the screen's tiles for the hair passes: reductions over the
        // console wave (`v_or_b32` DPP rows, `v_permlanex16_b32`, `v_readlane_b32`), `v_mbcnt` slots and
        // whole-wave branches. Its plain form runs each console wave as two 32-lane host waves with three
        // of those branches left out; folded, one host wave is the console wave. F7 frames 4514, 5083:
        // blocks along the hair's edge over plants and walls.
        {0xbfad8c6743ac5977, Rule::Folded},
        // CS_GenerateShaderBinOffsets (129 groups of one console wave), between the ray-traced
        // bounce light's binning (RaytraceVBuffer_RayBinning_ShaderBinning) and its per-material
        // CS_RaytracingResolve passes: from each hit group's count of hits it makes each shader
        // bin's start and its indirect dispatch arguments, with running sums over the console wave
        // (`v_add_nc_u32` DPP rows, `v_permlanex16_b32`, `v_readlane_b32` of lanes 31 and 63),
        // `v_mbcnt` slots and `s_ff1_i32_b64` of EXEC. Its plain form runs each console wave as two
        // 32-lane host waves, each summing only its own half, so each bin's start and arguments came
        // from half a wave's sums. With sun shadows at medium (Series S High) the title shades two
        // materials in bins 80 and 316, which got no groups: faces and walls in the sun's shadow
        // came out brown and black. Folded, one host wave is the console wave.
        {0x8dd8d739047fe557, Rule::Folded},
        // CS_GenerateNormalConesFirstPass (groups of 8 x 8 threads, one console wave, one tile):
        // sums the tile's pixel normals over the console wave (dpp8 rows, `row_mirror`,
        // `v_permlanex16_b32`, `v_readlane_b32` of lane 32), then takes the least dot product of
        // each pixel's normal with that sum over the wave the same way, and lane 0 writes the
        // tile's normal and cone. Runs with sun shadows at medium. Split in two host waves, each
        // tile's cone came from half its pixels. Folded, one host wave is the console wave.
        {0x78002af174ef11fc, Rule::Folded},
        // Two console wave64 programs writing 8 x 8 tile buffers (92 x 52 at 736 x 416) that
        // the per-pixel pass a1e563ed5a217ebb reads: bad01f53f53248e5 (running sums over the wave,
        // `v_permlanex16_b32`, `v_mbcnt`, `s_ff1_i32_b64`) and CS_InfoDilate b261b29557774953
        // (`v_readfirstlane_b32` of the wave's first lane). Split in two host waves, each half
        // took its own; tiles came out wrong as boxes along silhouettes (Series S High).
        {0xbad01f53f53248e5, Rule::Folded},
        {0xb261b29557774953, Rule::Folded}, // CS_InfoDilate
        // The sun shadow map's least and greatest depth per 8 x 8 texels (a 128 x 512 map over the
        // four cascades), made by CS_MinMaxDilate1x1, 3x3 and 5x5 and CS_MinMaxGenerateMipMaps: each
        // reads its console wave's lanes 0, 4, 32 and 36 (`v_readlane_b32`) besides `ds_swizzle`.
        // CS_ShadowTileClassify and the tiled cascade programs read the map to class screen tiles
        // and to bound their depth searches. Split in two host waves, each half read the lanes of
        // its own half: wrong bounds left whole tiles of the shadow mask at 0, dark boxes along
        // silhouettes with sun shadows at medium. Folded, one host wave is the console wave.
        {0x4e5d5eee2aaffd68, Rule::Folded}, // CS_MinMaxDilate1x1
        {0x3a56bc8c4389a473, Rule::Folded}, // CS_MinMaxDilate3x3
        {0x10efcf59eb60cca7, Rule::Folded}, // CS_MinMaxDilate5x5
        {0x52a86f2c41d1882b, Rule::Folded}, // CS_MinMaxGenerateMipMaps
        // A tiled cascade program whose container names nothing, writing the same shadow mask
        // with the family's wave-wide decisions (`s_bcnt1_i32_b64`, `s_ff1_i32_b64`, `v_mbcnt`).
        {0x56f3bf2d9388e5a7, Rule::Folded},
        // The programs around the shadow masks with the same wave-wide work: the alpha shadow map's
        // downsample (DPP sums, `v_permlanex16_b32`, lane reads), the mask's Poisson-disc and LDS
        // denoise passes (lane and first-lane reads, `v_mbcnt`), the ray-traced shadows' normal-cone
        // tile classification and the paraboloid (local light) shadows' pre-skinned meshlet culls
        // (first-lane reads under `s_and_saveexec_b64`). Split in two host waves, each half reads its
        // own first lane. Folded, one host wave is the console wave.
        {0x4b57ec4af6de25fe, Rule::Folded}, // CS_DownsampleAlphaShadowMap
        {0xb1eb5db361c10621, Rule::Folded}, // CS_DenoiseShadowMaskPoissonDisc
        {0xc07823591d4c66c0, Rule::Folded}, // CS_DenoiseShadowMaskPoissonDiscPacked
        {0xa7ea75e2653e54d1, Rule::Folded}, // CS_DenoiseShadowMaskLDS
        {0x0ea6fac38d096770, Rule::Folded}, // CS_DenoiseShadowMaskLDSPacked
        // CS_RTConstantCostShadowsTileClassificationNormalCones (one console wave an 8 x 8 block of
        // 16 x 16-pixel tiles) decides per tile whether the local shadow is traced or taken flat; as
        // two host waves each half of the block decided for itself, flat 16-pixel blocks in bands.
        {0x2620618869072a85, Rule::Folded},
        {0x87bf9e3f2bf2f052, Rule::Folded}, // CS_BatchCullPreSkinnedMeshlets_ParaboloidShadows
        {0xc00c13b91c2a72c5, Rule::Folded}, // CS_BatchCullPreSkinnedMeshlets_ParaboloidShadows_Prev
        // The sun shadow's reveal-tile passes, run when sun shadows are below high: the lanes of a
        // console wave hand each other the tile list through group memory with no `s_barrier` (a
        // console wave runs in step). Split in two host waves, a half reads the other half's words
        // before they are written; folded, the console wave is one host wave and reads its own.
        {0x5741294cf872ffb9, Rule::Folded}, // CS_ShadowRevealTilesInitial
        {0xf11c3ddeaeb7d602, Rule::Folded}, // CS_ShadowRevealTiles
        // The deferred pass that classifies each pixel's material and writes its specular and
        // diffuse normal and roughness, its global-illumination and reflection flags and the lit
        // picture's inputs (1920 x 1088, 240 x 136 groups of 8 x 8: one console wave a tile). Its
        // ballots, reductions and first-lane reads decide for the whole 8 x 8 tile, including the
        // test of the mirror's plane. Without a rule each 32-lane host wave decided for half the
        // tile on its own, and the half that lost left flat 8 x 4-pixel blocks unlit, in shadowed
        // and lit places alike: skin and hair in the mirror came out dark, glossy and smeared.
        // Folded (one host wave the whole tile) it changed nothing in the mirror and a green flare
        // came up in it (run 18:31): the tile-wide rule stays.
        {0xf0c91b4d2578f5bf, Rule::WaveWide},
        // CS_TraceShadowRays_ScreenSpaceOnlyFullRes: the full-resolution program among the
        // ray-traced local shadows' screen-space trace passes. One console wave of 64 is an 8 x 8
        // tile: its lanes' ballots, reductions and first-lane reads decide for the tile, and it
        // writes the tile's word of the per-light grid that the light passes read to take a flat
        // value or an atlas slot. Without a rule each host wave decided for the tile on its own,
        // and the half that wrote last left the other half's pixels flat (8 x 4 blocks in local
        // lights' shadows with ray-traced local shadows above low).
        {0xeb9a057a81d18c42, Rule::WaveWide},
        // The tiled shadow programs (`CS_ShadowRenderTiled*_9945271c`). A thread group is one
        // tile of the tile list (8 x 16 or 16 x 16 threads: two or four console waves); the code
        // steers the filtering of a wave's block of pixels by what its 64 lanes hold together,
        // HLSL's wave operations expanded by the console compiler (addresses of the first of
        // each kind, in f133e35efed2a48a unless named; each program repeats them per cascade):
        // - "every lane's three weights are 1.0": `v_cmp_eq_f32` x 3, `s_and_b64`,
        //   `s_xor_b64 .., exec`, `s_bcnt1_i32_b64` and `s_cselect_b32 .., 0, 1` (0x19c8-0x1a34),
        //   a scalar that later opens a path for the whole wave (`s_cbranch_vccz` at 0x1eb4); in
        //   fa0bd10a35bfef3c the count is branched on at once (0x1764-0x179c);
        // - "every lane holds the first lane's value": `v_readfirstlane_b32`, `v_cmp_eq_f32`,
        //   `s_xor_b64 .., exec`, `s_bcnt1_i32_b64`, `s_cbranch_scc0` (0x38b8-0x38cc; 0x2554 in
        //   20b78ee12ecdb57d): unless they do, all the wave's lanes take the wide filter, whose
        //   result replaces the narrow one's also in the lanes that agreed (0x38d0-0x3ff8);
        // - "some lane's sample is below 0": `v_cmp_gt_f32`, `s_bcnt1_i32_b64 .., vcc`,
        //   `s_cbranch_scc0` (0x5c58-0x5c64; 0x40b8 in ce79e9eba7ae0348, 0x42ac in
        //   fa0bd10a35bfef3c) around code that every lane left in EXEC then runs;
        // - the wave's least and greatest depth ratio: `v_min_f32` / `v_max_f32` rows,
        //   `v_permlanex16_b32`, `v_readlane_b32` at lanes 32 and 0 (0x15a74-0x15b1c; 0x11118 in
        //   20b78ee12ecdb57d), compared to pick one path for the wave;
        // - "some lane has it set": `s_bcnt1_i32_b64 .., vcc` and `s_cbranch_scc0` before the
        //   wave's first lane sets bit 14 of the tile's word (0x2949c-0x2957c; 0xf7a8 in
        //   ce79e9eba7ae0348).
        // A half-wave deciding these for its 32 lanes gives the two halves of a block different
        // filters. Not every lane reaches them (pixels off the target are masked at 0x164, lanes
        // outside a cascade inside its code), and the console waves of a group branch on them
        // each for itself, so the halves cannot meet at a group barrier either.
        {0xf133e35efed2a48a, Rule::CascadePairs}, // CS_ShadowRenderTiledCascadesAlphaCBPPPC
        {0x20b78ee12ecdb57d, Rule::CascadePairs}, // CS_ShadowRenderTiledCascadesCBPPPC
        {0xce79e9eba7ae0348, Rule::CascadePairs}, // CS_ShadowRenderTiledCascadesPPPC
        {0xfa0bd10a35bfef3c, Rule::CascadePairs}, // CS_ShadowRenderTiledMiscAlphaPPPC
        // The same family without the PPPC paths: CascadesAlphaCB (922e1d0ee1e19a85) and CascadesCB
        // (be6ce5d849d51127). Like the four above: 8 x 16 threads (two console waves), each lane
        // two pixels of the tile ([v1,v0] and [v20,v0] in 922e), no LDS, no `s_barrier`, the
        // waves' only shared store the first lane's tile word. Their wave-wide values are the same
        // kinds, at the first cascade's copy (922e; be6c):
        // - "every lane's three weights are 1.0": `v_cmp_eq_f32 .., 1.0` x 3 to
        //   `s_cselect_b32 s18, 0, 1` (0x1864-0x18c8), made a mask at 0x18e8 and branched on at
        //   0x1d58 (`s_cbranch_vccz`); be6c, like 20b78ee12ecdb57d, has none;
        // - "every lane holds the first lane's value": 0x3620-0x3634, the wide filter after it
        //   0x3638-0x3d60 (only the shadow factor; the colour comes after, 0x3ddc-0x3dec);
        //   0x2420-0x2434 and 0x2438-0x2b48;
        // - "some lane's sample is below 0": 0x59a0-0x59ac; 0x47f0-0x47fc;
        // - the wave's least and greatest depth ratio: 0xace8-0xad98 (`v_readlane_b32` at lanes 32
        //   and 0, 0xad28-0xad90); 0x8980-0x8a30. It decides whether the second pixel's filter
        //   (0xae9c-0x14ac8) runs;
        // - "some lane has it set" before the first lane sets bit 14 of the tile's word:
        //   0x14ae0-0x14b14, the store at 0x14bc0; 0x11540-0x11574, 0x11620.
        // Their other first-lane reads are of the tile's record (0x58-0x120 in both), of the
        // tile's flag loaded at the tile's scalar coordinates (0xae20-0xae84; 0x8ab8-0x8b1c) and
        // of values made of scalars (0x268, 0x670, 0x3d84; be6c 0x64c, 0x1380, 0x13a4, 0x1de0).
        {0x922e1d0ee1e19a85, Rule::CascadePairs}, // CS_ShadowRenderTiledCascadesAlphaCB
        {0xbe6ce5d849d51127, Rule::CascadePairs}, // CS_ShadowRenderTiledCascadesCB
        // The rest of the family, the sun's (cascades) and the other lights' (misc, hair) masks: the
        // same wave-wide decisions per console wave (`s_bcnt1_i32_b64`, `s_ff1_i32_b64`, `v_mbcnt`,
        // first-lane reads under `s_and_saveexec_b64`). Split in two host waves, each half picks its
        // own filter for its 32 lanes: shimmer on the ground with sun shadows below high and stepped
        // light shadows. Folded, as the six above come out: one host wave is the console wave.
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
        // CS_ProjDecalResolve_Vectorized (64 x 1 x 1: an 8 x 8 pixel tile). 0x398: s80 is the
        // number of lanes inside the target (`s_bcnt1_i32_b64` of EXEC after the bounds test).
        // Each round of the decal loop (0x1c30) takes the lowest decal of every lane's own mask
        // and asks whether the whole tile is on one decal: 0x1c3c-0x1c54 read the first lane's
        // decal number (`s_ff1_i32_b64`, `v_readlane_b32`), 0x1c5c-0x1c68 count the lanes that
        // hold the same, and 0x1c6c-0x1c78 make "all the same" (count == s80) and "not" into the
        // masks s[66:67] and s[70:71]. Every sample of the decal's textures goes by them
        // (`s_andn2_b64 vcc, exec, s[70:71]`, `s_cbranch_vccnz`): `image_sample` with the tile's
        // derivatives when the tile is on one decal, `image_sample_l` at the level
        // `v_cndmask_b32 .., 0, -1.0, s[66:67]` gives when it is not. Half a tile on one decal
        // is no tile on one decal.
        {0xc4183d3cbee28e8e, Rule::ConsoleBranches},
        // CS_ProjDecalResolve_Scalarized (64 x 1 x 1). The whole tile goes by its first lane's
        // records: 0x1a38-0x1a98 read v8, v11 and v9 (a loaded word and two bit fields of the
        // pixel's own) at the first lane inside the target (`s_ff1_i32_b64` of EXEC,
        // `v_readlane_b32`), and the scalar loads that serve every lane are indexed with them
        // (table offsets 0x5c0 s63 and 0x5c s9); 0x3a0 counts the lanes inside the target
        // (s62) and each round of the decal loop (0x1c98) compares it with the count of lanes
        // still there (0x1ca8-0x1ccc) for the same two masks as the vectorized program. The
        // upper half-wave's first lane is lane 32, another pixel with other data.
        {0xe4a9f58e3acfcf7b, Rule::ConsoleBranches},
        // CS_GatherDensityAreaForReadBack (4 x 4 x 4). Each step of the march (0x5e8-0x13e4, left
        // when no lane is still marching: SCC of `s_andn2_b64 s[78:79]`) ORs the two words of
        // light bits the lanes loaded for their own cells over the wave (0xe20, 0x10d4: DPP ORs,
        // `v_permlanex16`, `v_readlane` 32 and 0) and walks the bits of the OR (0xe90, 0x1140):
        // every lane in EXEC adds every light of the walk to its sums (v17-v19), whether its own
        // word has that bit or not. A half-wave's OR leaves out the lights only the other half
        // has.
        {0x136986812880cead, Rule::ConsoleBranches},
        // CS_GatherDiffusion (4 x 4 x 4, one voxel a lane). As the density program: 0xc5c ORs the
        // lanes' word masks over the wave and 0xcf8, once per word (0xce8-0xfb0), their light
        // bits; the walk at 0xd70 adds each light of the OR to the sums (v14, v18) of every lane
        // in EXEC.
        {0xce2378e5e8711aad, Rule::ConsoleBranches},
        // ptfx_CS_lightAtlas_Sprite (64 x 1 x 1). Wave-wide values: the minimum and maximum of the
        // lanes' z-bin bounds (0x36a0, 0x36f8: `WaveActiveMin` / `Max` expanded, into s62 and s10)
        // give the words of the light mask to walk (0x3754-0x3764) and, per word, the bits inside
        // the bounds (0x3938-0x3964); the OR of the lanes' mask words (0x38dc) ANDed with those
        // bits is walked bit by bit (0x3978-0x6124), each lane working at its own bits
        // (0x3990-0x3998). The minimum, maximum and OR are used as data, so each must be the
        // console wave's: both host waves give theirs where every thread stands (the skips at
        // 0x1cc, 0x24c, 0x33c, 0x13b4, 0x352c, 0x377c and the branches at 0x3970 and 0x612c taken
        // by the console wave). The skip at 0x377c is kept: the word loop 0x3898-0x612c is left
        // only by `v_cmp_eq_u32 vcc, s65, v66; s_cbranch_vccz 0x3898` (0x6128), which needs a lane
        // in EXEC. The other first-lane reads are of values made of scalars (light records read
        // with `s_buffer_load`, squared, normalised and converted in VGPRs: 0x35b8, 0x3824-0x3854,
        // 0x38a0, 0x3960, 0x3980, 0x3ab0-0x3b00, 0x401c, 0x414c, 0x4168).
        {0x2561'af95'77c4'7289, Rule::WaveWideMade},
        // CS_DeferredFallbacksAlpha_SkyProbe (8 x 8 x 1). Wave-wide values: the OR over the wave of
        // the lanes' probe-mask words (0x1ff0 and 0x2d38: `WaveActiveBitOr` expanded, over the word
        // loop s59 = 0, 1), whose set bits the wave walks (0x2068-0x2324, 0x2db0-0x3054) with every
        // lane in EXEC blending each probe whether or not its own word has the bit. A lane's
        // result depends on the words of all 64 lanes of its tile: the two host waves OR their
        // halves' words where every thread stands. The other first-lane reads in the loops are of
        // values made of scalars (0x205c, 0x2078, 0x2114, 0x2154, 0x226c and the second copy's).
        {0xb795'3a05'b189'dfc1, Rule::WaveWideMade},
        // CS_ClusterLightsWorldSpace (4 x 4 x 4). The wave is used as 64 workers: lane n tests
        // light base + n against the bounds of the group's 4 x 4 x 4 block, built from the first
        // lane's position (0x181c-0x1824, 0x237c-0x2384); the lanes' answers are read as one
        // 64-bit number (0x1a34, 0x2594: s26 the lower 32 lanes', s27 the upper 32 lanes'), and
        // every lane then tests each light that number names against its own cluster. A host wave
        // on its own would see only the 32 lights its own lanes tested: both halves give their 32
        // bits where every thread stands, and the first lane's position comes from the half that
        // holds it. The block's extents (0x100, 0x258, 0x3a8, 0x18a8, 0x2408) and each light's
        // record (0x1af8-0x1f70, 0x2658-0x2ad0) are made of scalars.
        {0xd3e5'b737'ea7c'c150, Rule::WaveWideMade},
        // CS_ClusterLightsWorldSpaceIntensityBased: the code of CS_ClusterLightsWorldSpace
        // (d3e5b737ea7cc150), instruction for instruction at the same offsets.
        {0x55d2'bce9'1ec9'abcc, Rule::WaveWideMade},
        // CS_DeferredFallback_Fallback (8 x 8 x 1: one console wave, one 8 x 8-pixel tile). As
        // CS_DeferredFallbacksAlpha_SkyProbe: twice (word loop s67 = 0, 1, `s_cmp_eq_u32 s67, 2` at
        // 0x313c; again at 0x3b30-0x3e5c, `s_cmp_eq_u32 s38, 2` at 0x3e5c) each lane loads its
        // probe-cell word (`image_load` of a 3D mask, 0x2df8 / 0x3b30), the wave ORs them
        // (0x2e08-0x2e50 / 0x3b40-0x3b88: `s_or_saveexec_b64 .., -1`, DPP `v_or_b32` rows,
        // `v_permlanex16_b32`, `v_readlane_b32` of lanes 32 and 0) and walks the OR's bits
        // (`s_ff1_i32_b32` 0x2e9c / 0x3bcc, `s_xor_b32` with the bit, until one is left: 0x3128 /
        // 0x3e48) with every lane in EXEC blending each probe: no lane tests its own bit. A
        // half-wave's OR blends the upper four rows of a tile with other probes than the lower four:
        // 8 x 4 blocks of other indirect light. The walks stand behind per-lane skips (0x2d64,
        // 0x2d90; 0x3a9c, 0x3ac8). The other first-lane reads in the loops are of values made of
        // scalars (0x2e74, 0x2f2c, 0x2f64). Its only end is at 0x59a0.
        {0x40bc'5fd0'52ac'fdf4, Rule::WaveWideMade},
        // CS_DeferredFallback_BVH and _Voxels: the same code at other offsets (BVH: ORs at 0x2e40 and
        // 0x3b78, walks to 0x3160 / 0x3e80, word loops to 0x3174 / 0x3e94, end 0x59d8; Voxels: ORs at
        // 0x2e48 and 0x3b80, walks to 0x3168 / 0x3e88, word loops to 0x317c / 0x3e9c, end 0x59e0).
        {0xf8f7'1293'0c60'6707, Rule::WaveWideMade},
        {0x294e'7cdd'91eb'd1f1, Rule::WaveWideMade},
        // CS_Gather (8 x 8 x 1). The OR over the wave of the lanes' word masks (3D `image_load`
        // 0x2530, OR 0x253c-0x2584) gives the words to visit (`s_ff1_i32_b32` 0x25ac to 31 -
        // `s_flbit` 0x25a8; the word loop 0x25d0-0x2af8, `s_add_i32 s43, s43, 1`, at most 32
        // rounds); per word the OR of the lanes' cell words (0x25e0, 0x25ec-0x2634) is walked bit
        // by bit (0x2658-0x2aec, until one bit is left: at most 32 rounds) with every lane in EXEC
        // weighing each probe. The wave's minimum and maximum bin (0x4e70, 0x4ec4) bound a word
        // loop over own bits (0x4f90-). Its only end is at 0x7380, after the last exchange (0x5068).
        {0xb271'1644'ca55'66cc, Rule::WaveWide},
        // CS_Gather_Reference: the same walks (word ORs at 0x23b4, cell ORs at 0x2464, bit walk to
        // 0x2960, word loop to 0x2970); its only end is at 0x75c8.
        {0x0903'8027'4598'5664, Rule::WaveWide},
        // CS_ResolveVBuffer_Voxels (8 x 8 x 1). Two probe walks as CS_DeferredFallback_*: 3D cell
        // words (0x41a0 / 0x4f18) ORed over the wave (0x41ac / 0x4f24), walked bit by bit
        // (0x423c-0x44c8 / 0x4fbc-0x5238) with every lane in EXEC weighing each probe, in word loops
        // of two rounds (`s_cmp_eq_u32 s51, 2` 0x44dc, `s41, 2` 0x524c). The light loop before them
        // (OR 0x174c, eight rounds to 0x30ac) tests each lane's own bit (0x17dc-0x17e0). Its only
        // end is at 0x655c.
        {0xa893'b565'f109'94b2, Rule::WaveWide},
        // CS_GenerateShadowMasks and CS_GenerateShadowMasks_Raytraced: the wave-wide values of
        // CS_GenerateShadowMasks_HairOnly (0a5ecfee6b79e13b) at other offsets (the list loop's step
        // of 64 at 0x7598 / 0x7530, the first-lane atomics from 0x77fc / 0x776c, ends at 0x7c20 /
        // 0x7b90).
        {0xbc76'c37f'9fa3'672b, Rule::WaveWide},
        {0x12b0'005a'30bc'18a9, Rule::WaveWide},
        // CS_IrradianceCache_Shade (64 x 1 x 1: one console wave per group, one lane per texel of
        // a probe's 8 x 8 map). Offsets are this program's. Each half of the console wave runs on
        // its own; what it asks of a wave holds for a half as it is:
        // - Volume loops (wave OR at 0xa668, 0xb410, 0xded8, 0xec08, 0x11b80, 0x12880): the OR of
        //   the lanes' cell masks (`image_load` per lane at 0xa658), whose bits the wave walks
        //   (0xa6f0 ... 0xa98c) with every lane weighing every volume found. A lane weighs a volume
        //   by whether it stands inside its box or ball: 1 or 0, nothing between (`v_cmp_lt_f32
        //   abs(v), 1.0` and `v_cndmask_b32` at 0xa800-0xa828, `v_cmp_gt_f32` 0xa848), and one of
        //   weight 0 changes none of its sums (0xa8f0-0xa94c). The cells list every volume that
        //   touches them, so one its own half did not find is one it stands outside of.
        // - Light loops (wave OR at 0x71f8, 0xc398, 0xfb64; eight rounds, `s_cmp_eq_u32 s83, 8` at
        //   0x92e4): each lane works only at its own bits (`v_and_b32 v66, s77, v65`,
        //   `v_cmpx_ne_u32` 0x728c-0x7290).
        // - First-lane reads: the probe's own data, the same in all 64 lanes, or the bits of an OR.
        // Raced in one run against both halves in step: 0.42 of the time a call.
        {0xa53a'7977'fe76'2268, Rule::OwnHalves},
        // CS_IrradianceCache_ShadeSecondary: the same code at other offsets (volume ORs at 0x8c20,
        // 0x99b0, 0xc478, 0xd1a8, 0xffd8, 0x10cd8; light ORs at 0x5a34, 0xa94c, 0xe0f0).
        {0xbe14'e72d'8636'2031, Rule::OwnHalves},
        // CS_Tiling_Generate_Opaque (64 x 1 x 1: one 8 x 8 half-resolution tile per console wave).
        // Wave-wide values:
        // - The class loop (0x1e0-0x4cc) over up to four gather4 samples (0x1c4): a lane whose
        //   class & 12 is 4 writes LDS[0] (0x488) and every other lane still in the loop reads it
        //   (0x49c), so the tile stops at the first round in which any of its lanes found that
        //   class. The wave leaves when no lane is still in the loop (0x4b8-0x4bc: SCC of
        //   `s_andn2_b64 s[4:5], s[4:5], exec`) or after four rounds (0x4c4-0x4cc). LDS[0] needs
        //   both host waves at the barriers around 0x488 and 0x49c in every round, and a host wave
        //   leaving on its own lanes alone (none of its 32 left in the loop) would stand at the
        //   barriers after the loop while the other is still at those, and the two would come to
        //   the exchanges after it (0x4f8 on, the tile's appends) having passed different numbers.
        // - The branches around the loop and LDS[1] (set at 0x198, read at 0x4dc): "some lane of
        //   the tile in bounds" (0x98) and "some lane gathered a value that is not 0 and has bit 2
        //   clear" (0xe4-0x184). A half-wave with none would skip the barriers the other half
        //   stands at.
        // The tile's appends (0x530-0x680 at table+0x80, 0x73c-0x7fc at table+0x140 by LDS[0],
        // read at 0x758) are made by lane 0 alone (EXEC at 0x4f4: VCC of 0x28, lane 0, with LDS[1]
        // set), with counts of 1, 2, 4, 8, 1 and 4, their returns given to the wave by
        // `v_readfirstlane_b32`. ConsoleBranches and not WaveWide: only with its rules is the
        // loop's last block (0x470-0x4bc) taken as reached by the lanes still in the loop after the
        // first round, so that the exit at 0x4bc becomes one the wave takes. The only loop is
        // bounded by its code, whatever the data: four rounds (s8 from 0 at 0x194, `s_cmp_gt_i32
        // s8, 3` at 0x4c8). The program's only end is at 0x960, after the last exchange.
        {0x2cc4'c197'ee29'e291, Rule::ConsoleBranches},
        // TV_Tiled_LocalLights (8 x 8 x 1: one console wave, one 8 x 8-pixel tile). Wave-wide
        // values: the tile's sums over all 64 lanes (0x580-0x700 and 0x4c80-0x4d14: DPP rows of
        // `v_add_f32`, `v_permlanex16_b32`, `v_readlane_b32` of lanes 32 and 0). The skip at
        // 0x4d24 is kept: EXEC there is s[74:75] (0x520-0x558), the lane whose x and y are the bytes
        // of the tile's max word LDS[0], so at most one lane. A wave without it skips 0x4d28-0x4e2c
        // as the console's does; otherwise that lane alone runs it, and the `v_readfirstlane_b32` at
        // 0x4d94 / 0x4d98 reads it. In the forms that leave skips out, a wave with no lane walked
        // the loop 0x4dd8-0x4e2c, whose exit test at 0x4e04 lies behind the `s_cbranch_execz` at
        // 0x4de4, without an end.
        // A wave with no lane at the skip at 0x2ea4 would go round the light loop 0x2f50-0x48c4 the
        // same way: its only exit, `s_cbranch_vccz` at 0x48c4, needs a lane in EXEC.
        {0x6f22'5b64'1c5b'0708, Rule::WaveWide},
        // CS_TV_Tiled (8 x 8 x 1), the same tile without the lamps' loop: the sums over all 64 lanes at
        // 0x570-0x6f0 and behind the march, and the skip at 0x2da8 in front of the one lane the tile's
        // max word names. One host wave as the console wave: every sum is the whole tile's, with
        // no exchange between host waves.
        {0x5dc3'b259'8662'2949, Rule::Folded},
        // TV_GenerateTiles (8 x 8 x 1: one lane per water tile). Its wave-wide values are the two
        // reservations of its tile lists alone: 0x6a8-0x700 (tiles with no local light, the count at
        // byte 0 of the record buffer) and 0x70c-0x76c (the others, the count at byte 32): the first
        // lane of the list's lanes adds their number (`s_bcnt1_i32_b64`, `buffer_atomic_add`), every
        // lane takes that base (`v_readfirstlane_b32`) plus its own place among them (`v_mbcnt`), and
        // stores its tile there (0x794). The first-lane read at 0x1a0 is of a value made of scalars.
        // Its first form, with the lane masks and the base exchanged between the two host waves
        // behind the per-lane cluster loop 0x288-0x694, lost tiles on native Windows D3D12:
        // the transmission target was black in blocks of 8 x 4 tiles on
        // this program's group grid, one host wave's tiles of one list, differing from frame to
        // frame. Under vkd3d-proton the same form lost none.
        {0x1aa2'47ed'3653'b616, Rule::LocalWaves},
        // CS_DistanceWindowEmissivesCulling (64 x 1 x 1: one lane per object). Its wave-wide values
        // are the reservation of its list alone: the first of the lanes whose object is seen adds
        // their number to the list's count (0xed8-0xf04) and to its draw's (0xf30-0xf60), every lane
        // takes that base (0xf18) plus its own place among them (0xf1c-0xf40) and stores its object
        // there (0xf80). In the other form every lane of a group ran the whole program, the two
        // host waves meeting around each of those values; so its early ends at 0x2c, 0x6c and
        // 0xec4 are the wave's again.
        {0xa1f6'cdf8'8749'60a9, Rule::LocalWaves},
        // More programs whose wave is their unit of work. Each needs the console wave's own counts,
        // ranks or masks; the forms that split a wave give each half its own.
        // Whole-wave allocation, visibility and rank sums: each lane's slot is its rank over the
        // console wave (mbcnt over both halves, the wave's count added once).
        {0x2809db6c31de483d, Rule::LanePairs}, // CS_GenerateRayBinOffsets
        // The tile lists of glass, water and volume portals, as CS_Tiling_Generate_Opaque's: one
        // 8 x 8 tile per console wave, its class found over group memory by all 64 lanes in step
        // and its one append made by lane 0. One host wave as the console wave.
        {0xa14c1da4be7b9837, Rule::Folded}, // CS_Tiling_Generate_Alpha
        {0x5e7cd6d3557a6c35, Rule::Folded}, // CS_Tiling_Generate_Water
        {0xac11be2c8599804e, Rule::Folded}, // CS_VolumePortalTiling_Generate
        {0x9d1d228b02e56a96, Rule::LanePairs}, // CS_GenerateRayBinOffsets (second variant)
        {0x55679a0547649d0b, Rule::LanePairs}, // CS_Tree_BatchCull
        {0x89d08e561897d4e5, Rule::LanePairs}, // CS_Tree_BatchCull_ImposterOnly
        {0xa64f464c720ebaed, Rule::LanePairs}, // CS_CloudMultiScatteringCache_TimeSliced
        {0xfd46520032208bed, Rule::LanePairs}, // CS_ComputeLuminanceBilateralGrid
        {0xa929109552ce1e84, Rule::LanePairs}, // CS_WaterTransmittanceOpticalDepthProcessing
        {0xe75ab410050ae3e0, Rule::LanePairs}, // CSVegetationPtFxOBBGpuSpawn
    };
    return table;
}

// Programs whose LDS reads stay inside the group's memory in the lanes outside EXEC.
const std::vector<uint64_t>& idle_lds_reads_table() {
    static const std::vector<uint64_t> table = {
        // - CS_ScanMip0-3: the lanes with an odd x or y at the reads of the 2 x 2 reduction
        //   (0x3d4-0x43c in ScanMip0, 0x338-0x398 in ScanMip1-3; the addresses are made under the
        //   same mask: v19 at 0x424 of ScanMip0 still holds a gathered texel in the other lanes),
        //   three of four lanes at the second reduction (0x510-0x550 / 0x464-0x4ac), and every
        //   lane but thread 0 at 0x5dc / 0x534.
        // - CS_TemporalResolve2_Opaque_FrameStatistics: the lanes without work (s6 at 0x520) at the
        //   reads of the 8 x 8 cache (0x67c-0xb5c), and every lane but thread 0 at 0x1fc0.
        // - CS_GenerateShadowMasks_HairOnly: the read at 0x7ad8, which the wave-wide branches keep
        //   under EXEC as a guard.
        // - CS_Tiling_Generate_Opaque: in the class loop the read of LDS[0] at 0x49c by the lanes
        //   that are not in it (their address register holds a gathered value's bits), and every
        //   lane but thread 0 at the read at 0x758 behind it.
        0x3c196d81eca7ff15, // CS_ScanMip0
        0xacf14a70f37fb012, // CS_ScanMip1
        0xf79824724d8e2daf, // CS_ScanMip2
        0xf0aa2b1e79275592, // CS_ScanMip3
        0x71883e40620a567a, // CS_TemporalResolve2_Opaque_FrameStatistics
        0x0a5ecfee6b79e13b, // CS_GenerateShadowMasks_HairOnly
        // CS_GenerateShadowMasks / _Raytraced: the read of HairOnly's at 0x7aa8 / 0x7a18, kept
        // under EXEC by the wave-wide branches as a guard.
        0xbc76c37f9fa3672b, // CS_GenerateShadowMasks
        0x12b0005a30bc18a9, // CS_GenerateShadowMasks_Raytraced
        0x2cc4c197ee29e291, // CS_Tiling_Generate_Opaque
        // - CS_DensityShadowMapMips: three reductions through LDS, each under an EXEC that a
        //   `v_cmpx_eq_u32` on the lane's coordinate bits narrows in front of an `s_cbranch_execz`
        //   the translation leaves out (0xf4 / 0xf8 with the reads 0x11c-0x188, 0x1e4 / 0x1e8 with
        //   0x22c-0x254, 0x2cc / 0x2d0 with 0x318-0x348); the address registers are made under the
        //   same mask, and a lane outside it holds a float's bits there: an NVIDIA card with its
        //   shader error reporting on stops the program at such a read ("Out-Of-Range Address").
        0x5b2ce592c3a5dd09, // CS_DensityShadowMapMips
        // The other programs that read LDS in a form with skips or early-outs left out and have no
        // replacement shader: the same holds for each (every `ds_read` behind a branch left out is
        // reached by the lanes the console kept from it), the places not listed one by one.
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
        // CS_Emit_Static_Sphere: idle lanes can hold float bits as the address of the read at 0x4128.
        0x06cf47dbd76827cd,
        0xe24dff38794241ab, // CS_AmbientMapSkyClassified16
        0xeae3498e6553afa8, // CS_CalcRasterClassificationListCounts
        0xe798cc38df9dabc0, // CS_LightMapPropagate
        0xf8f50ab85e7b10bb, // CS_DrawBatch
        0xcbf9b65f2249ba96, // CS_CullWaterPatchesUsingCalmingInfo
        0xbad01f53f53248e5, // its idle lanes' LDS reads, found beside the water patches' cull
        // The alpha surfaces' temporal resolve: its 8 x 8 cache read by the lanes without work.
        0x34992f2b65a789a5, // TemporalResolve1_Alpha
        // The other temporal resolves with that cache: the opaque surfaces' in the form with the
        // frame's counts and in the one without, and the water's (0x5b4, 0x5a8, 0x69c on).
        0x0ffd3b911e35e7d0, // TemporalResolve1_Opaque_FrameStatistics
        0x6547aeeef562cc81, // TemporalResolve1_Opaque
        0xcdaa46da629ca631, // TemporalResolve1_Water
        // The ray-traced shadow tiles' class counts, the raster twin's (CS_CalcRasterClassification-
        // ListCounts, above) reads: a count read from a wrong word leaves a list's last tiles
        // untraced, a 16 x 16 block of the shadow mask dark.
        0x67353810417f6c19, // CS_CalcRTClassificationListCounts
        // The tile's max and min words (LDS[0], LDS[1]) read by the lanes the v_cmpx in front of
        // them takes out, and at 0x4c4 (0x4e4 with the lamps) by the lanes outside the tile's water:
        // their address was never made.
        0x6f225b641c5b0708, // TV_Tiled_LocalLights
        0x5dc3b25986622949, // CS_TV_Tiled
    };
    return table;
}

// Programs that are one console wave per group and keep wave-uniform data in VGPRs.
const std::vector<uint64_t>& alike_table() {
    static const std::vector<uint64_t> table = {
        // CS_IrradianceCache_IntegrateIrradianceSH (64 x 1 x 1, one lane per sample of the probe's
        // 8 x 8 map). Every `v_readfirstlane_b32` reads the probe's own data, the same in every
        // lane: reciprocals of scalars (0xf4-0xfc), records loaded at an index made of scalars
        // (`v_mov_b32 v18, s0` + `buffer_load_format_x` 0x524-0x534; 0x7d8-0x7e8), the probe's
        // position (0x290-0x298), the direction to each neighbour (0x998-0xac0), and the address
        // made of the de-ringing loop's counter v45 (0x2b88, 0x2b8c, 0x2cb0). The branches around
        // them test masks made of scalars (`s_cselect_b64 s, exec, 0` of an `s_cmp`, 0x544, 0x714-
        // 0x7b8; `v_cmp_le_f32 s2, s39, 0` 0x2858) or the exchanged minimum (0x2aec, 0x2c84) and the
        // loop counter (`v_cmp_lt_i32 vcc, 5, v37` 0x2c8c: the de-ringing loop runs six rounds at
        // most, two group barriers each).
        0x0a5d'4f90'47b3'dce4,
        // CS_IrradianceCache_Shade and _ShadeSecondary (whole_table): reciprocals and records of the
        // probe read through `v_readfirstlane_b32` in the first block (Shade 0x128-0x32c), and the
        // scalar branches inside the wave-wide regions (the walks over the ORs' bits) which the
        // wave takes together and around which the halves meet.
        0xa53a'7977'fe76'2268,
        0xbe14'e72d'8636'2031,
    };
    return table;
}

// Programs whose LDS is read and written in one lane-branch region of one half-wave.
const std::vector<uint64_t>& half_wave_lds_table() {
    static const std::vector<uint64_t> table = {
        // CS_IrradianceCache_IntegrateIrradianceSH: the 64 lanes' SH terms are summed through LDS
        // without a barrier. Every lane writes its terms at 0x1114-0x1144 to four arrays indexed by the
        // lane (byte offsets 8n, 0x200 + 16n, 0x600 + 16n, 0xa00 + 16n: v47, v55, v9, v11). Then five
        // rounds, each one block entered by the lanes below K (`v_cmpx_gt_u32 vcc, K, v0` and
        // `s_cbranch_execz`: K = 32, 16, 8, 4, 2 with the branches at 0x1158, 0x157c, 0x19b8, 0x1df4,
        // 0x2230), and lane 0 last (`v_cmp_eq_u32 s0, 0, v0` 0x2664, reads only, 0x26f8-0x2760): lane n
        // reads its own slots and lane n + K's (`v_add_nc_u32 v12, 16, v0` 0x1580 and the addresses
        // made of it) and writes its own. Every lane of a round is below 32: one host wave. A round
        // needs no order between its lanes (lane n writes only slot n, which no other lane of the round
        // reads: they read slots m and m + K >= K), and the halves meet between rounds, so each round
        // reads what the round before wrote.
        0x0a5d'4f90'47b3'dce4,
    };
    return table;
}

// Programs whose lane reads in one block share their two group barriers.
const std::vector<uint64_t>& batched_lane_reads_table() {
    static const std::vector<uint64_t> table = {
        // CS_IrradianceCache_IntegrateIrradianceSH: 27 x `v_readlane_b32 s, v, 0` at 0x2878-0x2a3c,
        // lane 0's sums of the SH terms for every lane: 2 barriers instead of 54.
        0x0a5d'4f90'47b3'dce4,
    };
    return table;
}

// Programs that load a buffer view only to read its record count.
const std::vector<uint64_t>& counted_views_table() {
    static const std::vector<uint64_t> table = {
        // ShallowWaterSim CS_MinTimestepReduce: before anything it loads the view at table +0 (its
        // used-resource entry: SRV, stride 16, 4 dwords) into s[0:3] (0x28), compares dword 2 with 0
        // (0x34) and ends the program when they are equal (0x38); no other instruction reads that
        // view. The rest takes the minimum of four texels a thread of the image at table +0x20 over
        // the 16 x 16 group through LDS and stores it to one texel of the image at table +0x40.
        0xceb5'eb68'cd99'cb07,
    };
    return table;
}

// The graphics programs shaders/replace holds code for, by stage.
const std::vector<uint64_t>& user_zero_table() {
    static const std::vector<uint64_t> table = {
        // vertex
        0x1d7b'3021'7b39'5cd8, 0x23f7'0fe3'8637'57dc, 0x25eb'c920'75b6'2822, 0x72c7'39b6'1097'456d,
        0xe732'a8b4'bea4'c0dd,
        // pixel
        0x1b76'a385'9a22'8436, 0x2631'9e68'357c'ef57, 0x271a'87c5'4ac6'48a5, 0x2d0c'ace6'5bc0'5bb2,
        0x43e2'4028'd4a1'faef, 0x43fc'2af1'f709'20f1, 0x456f'02b5'2910'aabc, 0x59b1'ba49'4f18'c894,
        0x64ea'0f34'28db'6a24, 0x6539'386a'badf'88c7, 0x7c64'9c42'2f62'08e4, 0x8906'9e13'1eab'ee03,
        0xb8ca'32a6'899b'87fb, 0xc3f6'5a5e'b6b8'cbb3, 0xd42a'2d8a'9d2c'954a, 0xd4f7'cbbb'f181'e452,
        0xd9fc'b8a4'425f'c59b,
        // mesh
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

// Programs whose immediate sampler is one of two constants by the branch taken.
const std::vector<uint64_t>& chosen_samplers_table() {
    static const std::vector<uint64_t> table = {
        // What the console code does (PS_TexturedDeferred 006267451f43e7de): `s_buffer_load_dword s0`
        // of a constant (0x214), `s_cmp_lg_u32 s0, 1.0` (0x238), `s_cbranch_scc1` (0x23c); with the
        // constant 1.0 the arm at 0x240 sets s0 = 0x92 (clamp to the last texel on x, y and z), else the
        // one at 0x248 sets s0 = 0 (wrap); after the join (0x250) `s_mov_b32` sets s1..s3 = 0x00c00000,
        // 0x18500000, 0, and the `image_sample` at 0x26c reads s[0:3] as its sampler. A scalar branch:
        // the whole wave samples with one of the two. The places in each entry: the branch, then the
        // sample that reads the joined sampler, where the arms hold nothing else (the compare with 1.0
        // comes earlier at some: 4336a35992d1fa4b 0x324 for 0x3dc, 17cb5f1075a00ef9 0x4b4 for 0x73c,
        // e2f95452ecaeb5e6 0x25c for 0x350). The programs choose more samplers so with each arm loading
        // the texture's descriptor too (006267451f43e7de 0x69c -> 0x6dc, 0x14c4 -> 0x1504): 101 places
        // in the 40.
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
        // An ambient map's sky pass: a sum over 32 x 4 places made by 16 x 4 threads. Its first step
        // (0x800) adds the place 16 further on in each row, which no thread wrote.
        0x070a5e1b3f1bd670,
    };
    return table;
}

const std::vector<uint64_t>& own_zeros_table() {
    static const std::vector<uint64_t> table = {
        // The clouds' gather: with the card's own maxima and minima dark squares flash against the sky
        // around trees and poles on AMD cards that answer the question at the start rightly.
        0xdf3a'ef23'e6df'0b24,
    };
    return table;
}

const std::vector<std::pair<uint64_t, uint32_t>>& made_again_table() {
    static const std::vector<std::pair<uint64_t, uint32_t>> table = {
        // CS_ProjDecalResolve_Scalarized. Three of its loops (0x780, 0x9e0, 0x1598) serve the pixels of a tile one
        // buffer at a time, and each half of the tile leaves them on its own. The halves met in every round there:
        // on a tile with two kinds of decals in one half and one in the other, a half was gone while the other
        // still waited, and the card stood still. Each half serves its own pixels now and waits for no one.
        {0xe4a9'f58e'3acf'cf7b, 1},
        // CS_TraceShadowRays_Fullres (lamps' shadows at full resolution). Each half of a tile counts its own pixels
        // that want a ray (0x1220) and goes past 0x1228-0x1c6c without one; the halves met inside that part, where
        // one of them may never come. They meet before and behind it now.
        {0x4e81'6e1e'f600'ddcf, 1},
        // Five torch hunters wait for the stone now (hands_slot, lower_ds.cpp).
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
        // CS_TraceShadowRays_Quarter and _Eighth: each lane empties its tile's least, most and sums and adds to
        // them right behind; a lane that came late emptied what others had added, and the 8 x 8 tile stood as a
        // dark square around cars under lamps (lamp shadows at High).
        0x0e64'f14f'ae06'0d04,
        0x96cc'b14e'f981'fd85,
    };
    return table;
}

// Pixel programs whose unordered views are all rasterizer ordered on the console.
const std::vector<uint64_t>& ordered_views_table() {
    static const std::vector<uint64_t> table = {
        // PS_PedTexturedCutOutTint_Zero, ten builds: the console's rasterizer-ordered views
        // (primitive-ordered pixel shading; the entries of `by_hash::CODE` for the same ten say
        // how the program enters its ordered section, and that their replacement leaves it
        // unordered). The section loads three image descriptors from the table, at 0x1e60,
        // 0x1e00 and 0x1de0 (into s[12:19], s[28:35], s[20:27]; 0x2de0-0x2df8 in the builds of
        // 12,544 bytes of code, 0x3038-0x3050 in those of 13,120), reads each at the pixel
        // (image_load glc dlc), and on two ways stores to them (three image_stores, or two)
        // before MSG_ORDERED_PS_DONE. No other instruction loads those three table offsets, and
        // these loads and stores are the program's only accesses that write or read glc: every
        // other image the program reads is translated as a read-only view. So the program's UAVs
        // are those three views, and each is declared rasterizer ordered: the host then orders
        // overlapping fragments' accesses to them in primitive order, as the console's wait does.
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

// Compute programs whose LDS atomic adds are emitted as a compare-exchange loop.
const std::vector<uint64_t>& exchanged_adds_table() {
    static const std::vector<uint64_t> table = {
        // CS_BeginUpdate, the first step of the particle update. Its last block, which every
        // thread below the count in its constants runs, reads a count per thread, negates it at
        // 0x6a8 (v_sub_nc_u32 v1, 0, v1) and adds it at 0x6ac to LDS dword 0 (ds_add_rtn_u32 v1,
        // v3, v1; v3 is 0), which thread 0 wrote at 0x650 with what there is to give: each thread
        // takes its count off what is left and stores min(what was left, its count), not below
        // 0. It is the program's only LDS atomic.
        //
        // The translation with that add as an `atomicrmw add` passes Microsoft's validator, and
        // NVIDIA's D3D12 driver on native Windows refuses its compute pipeline (0x8007000E). In
        // the translation's own code, changed one place at a time and given to the driver: refused
        // with the operand a negation in any spelling (0 - x, x * -1, ~x + 1) and as an atomic
        // subtract of x; made with x, x + 5, 7 - x or a constant as the operand, and with the
        // compare-exchange loop. No other program of the 2,729 compute programs that translate
        // gives an LDS atomic add a negated operand.
        0x7f61'193d'2c0e'5f22,
    };
    return table;
}

// Programs whose point samples through a rounding immediate sampler move up by half the
// console's grid step (lower_image.cpp, point_rounds).
const std::vector<uint64_t>& rounded_point_samples_table() {
    static const std::vector<uint64_t> table = {
        // CS_MinMaxGenerateMipMaps, the sun shadow's min/max pyramid: on NVIDIA its point samples
        // at block corners read one texel up and left, and the tile classifier then calls 16x16
        // tiles of lit ground shadowed (dark squares on sunlit ground).
        0x52a8'6f2c'41d1'882b,
    };
    return table;
}

// Programs whose scalar buffer reads (s_buffer_load_dword*) of a table's SRV at an offset the code
// computes must stop at the title's view (lower_smem.cpp): each such entry is taken as a slot alone
// (HostShader's slot views), so the host binds a raw view with the title's bounds and D3D12 gives
// zero past it, as the console's range check does. Elsewhere the entry may be served from the
// whole-heap view (BYTES_IN_HEAP), which keeps the view's start but not its end.
const std::vector<uint64_t>& bounded_scalar_reads_table() {
    static const std::vector<uint64_t> table = {
        // The mirror makeup's decoration blur, horizontal then vertical (a 1024x1024 viewport
        // into the 2048x2048 decoration atlas). count = min(cb[0x08], 97), then for i < count an
        // s_buffer_load_dwordx2 of an (offset, weight) pair at byte i*8 of the raw SRV at table +0
        // (offset computed), sampling at +/-offset and adding up rgb*a*w and a*w. The title makes
        // that view 16 bytes (two pairs) and sets the count to 7; the console's range check
        // returns zero for pairs 2-6. Served in the heap, pairs 2-6 read the blur's own constants
        // that follow the view (a weight of 29.0), and the decoration's alpha saturates over the
        // whole face.
        0xfd67'a8f1'ed9d'bd52,
        0x99c7'7b68'6a2d'332c,
    };
    return table;
}

// Programs whose raw buffers stay behind their tables' lists (Lower::direct_plan).
const std::vector<uint64_t>& listed_buffers_table() {
    static const std::vector<uint64_t> table = {
        // The sun shadow's two tile classifiers: with their buffers at root SRVs whole tiles are
        // known to come out black.
        0x2f03'a2df'1050'3cef,
        0x9991'e29f'eaa2'6e3e,
    };
    return table;
}

// Programs that read or write a typed table view the title makes R32_UINT and fills with packed
// words: the view at that user-data entry and table dword is read and written as unsigned
// integers (a float-typed access to an unsigned view has no defined result, and most of these words
// are floats too small to be normal, which a card may take as 0: tile 0, no flags). Every program
// that touches the tile list of the sun shadows (table 0 +0x780, entry 4 dword 480) and is not
// replaced: the clears, the classifier and the balance write it, the shadow passes read it.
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

// Programs that sample a cube array by an image_sample_lz of the console's 2D array dimension, with
// the sample's byte offset in the code. The console has one dimension for both: the code works out
// a face (v_cubeid) and adds 8 times the slice, and the title binds a cube array view. Here the
// light profiles of lamps past the near lights (slice: the profile's number): read as a 2D array,
// the view's shape is not the one declared and the lamps give no light.
const std::vector<std::pair<uint64_t, uint32_t>>& cube_arrays_table() {
    static const std::vector<std::pair<uint64_t, uint32_t>> table = {
        {0x55e5'2a40'b5d7'9b20, 0x1600u}, {0xa885'ba5d'98ce'46bf, 0x1720u}, {0x5d43'8990'2b7a'1230, 0x1844u},
        {0x84d6'9062'8d0f'4d29, 0x195cu}, {0x3418'd12b'aef0'2f3c, 0x08ccu}, {0x9ef4'880c'6edb'2123, 0x0adcu},
    };
    return table;
}

// Programs whose inputs and casts are read where they are used: those that ran faster with it in each of
// three drives on an RTX 5060, both forms timed side by side. Over some 190 programs it won nothing.
const std::vector<uint64_t>& reads_late_table() {
    static const std::vector<uint64_t> table = {
        0x0908'c3a8'5098'c08c,  // half the time
        0x87bf'9e3f'2bf2'f052, 0x9b33'0a4c'15bc'3e97, 0xf22a'76fc'b967'ee59,
        // pairs
        0x64ea'0f34'28db'6a24, 0xadc5'c689'b055'2cc2,
        0x8174'9e9d'e9a4'8b7b, 0xa09d'cf11'2c93'45a7,
        0x7941'98ca'2f7c'9b67, 0x8258'5ef9'bcdc'4f9f,
        0x7115'e46a'79c7'8f98, 0xb3ba'0ef9'ee35'2720,
    };
    return table;
}

// Programs whose stripped forms keep each s_cbranch_execz they leave out as a mark.
const std::vector<uint64_t>& stripped_gone_table() {
    static const std::vector<uint64_t> table = {
        // What in the console code asks for it is the same in each: an `s_cbranch_execz` that the
        // console takes when no lane of the wave is left, in front of scalar code. The console then
        // runs none of it; the stripped form, which needs every lane at the group barriers of its
        // exchanges, walked it with the wave's scalars as they were: scalar loads at offsets taken from
        // registers or from loaded records the console never reads (CS_Tree_BatchCull: 0x58 loads the
        // group's record offset into s88 before the test at 0x78-0x7c, and behind it 0x84.. loads at
        // s88 + 52 and + 40 and 0x124-0x128 picks a descriptor by a loaded index), and loops on those
        // values without an end (CS_ProjDecalReduceClassification_Vectorized: the loop 0x14d8-0x1680,
        // left only by the tests at 0x1624 / 0x1644 behind its body). The offsets are the first branch
        // each program has left out. CS_TV_Tiled (not its first): the skip at 0x2da8, taken when no lane of the march is
        // the tile's max lane, in front of the `v_readfirstlane_b32` at 0x2e1c / 0x2e20 and the loop
        // 0x2e60-0x2eb4, whose exit test at 0x2e8c lies behind the `s_cbranch_execz` at 0x2e6c; a
        // wave with no lane that walked it could go round without an end.
        0xe75ab410050ae3e0, // CSVegetationPtFxOBBGpuSpawn (without skips; 4 branches left out)
        0x5c6224a6bc3a4066, // CS_AlphaTransmissionDepthTileGenerationMip1 (without early-outs; 3 branches left out)
        0x9bdd33d77fb8ca0f, // CS_AlphaTransmissionDepthTileGenerationMip25 (without early-outs; 3 branches left out)
        0xe24dff38794241ab, // CS_AmbientMapSkyClassified16 (without skips; 5 branches left out)
        0x78c04f8d197a2904, // CS_AmbientMapSkyClassified32 (without skips; 6 branches left out)
        0xeae3498e6553afa8, // CS_CalcRasterClassificationListCounts (without skips; 8 branches left out)
        0x058b0f6379a8e312, // CS_ComputeFeedbackList (without early-outs; 2 branches left out)
        0x5b2ce592c3a5dd09, // CS_DensityShadowMapMips (without skips; 3 branches left out)
        0xa1f6cdf8874960a9, // CS_DistanceWindowEmissivesCulling (without early-outs; 3 branches left out)
        0xf8f50ab85e7b10bb, // CS_DrawBatch (without skips; 18 branches left out)
        0xdf3cf10a274e26ca, // CS_Emit_Static_Cylinder (without skips; 10 branches left out)
        0x9662515112a3f961, // CS_Emit_Static_Model (the same way in: a skip at 0xa0, a first-lane read at 0xe0 behind it)
        0x92c12c7a7d607a9a, // CS_GenBlurArgs (without skips; 4 branches left out)
        0x7c4002c5baa28f33, // CS_GenerateNonPowerOfTwoAlongYMips (without skips; 4 branches left out)
        0x647443e8b7b68415, // CS_GeneratePowerOfTwoMips (without skips; 4 branches left out)
        0x9d1d228b02e56a96, // CS_GenerateRayBinOffsets (without skips; 13 branches left out)
        0x2809db6c31de483d, // CS_GenerateRayBinOffsets (without skips; 13 branches left out)
        0xdd411d22d78b3625, // CS_GenerateRayBins (without skips; 4 branches left out)
        0xbfad8c6743ac5977, // CS_HairTileClassify (without early-outs; 3 branches left out)
        0xe07a678d3f79d4cd, // CS_IrradianceCache_RegisterAllocationRequests (without skips; 6 branches left out)
        0xe798cc38df9dabc0, // CS_LightMapPropagate (without skips; 3 branches left out)
        0x119ee96f602f1668, // CS_MergeQuads (without early-outs; 2 branches left out)
        0x14264103296aa43a, // CS_Primary_RegisterAllocationRequests (without skips; 6 branches left out)
        0x0e90505eff274aa4, // CS_ProjDecalClassify (without skips; 3 branches left out)
        0x1f1fbd86759b3da2, // CS_ProjDecalReduceClassification_Scalarized (without skips, scalars followed; 24 branches left out)
        0xb96880482a17f632, // CS_ProjDecalReduceClassification_Vectorized (without early-outs; 2 branches left out)
        0x03e3e26783a5799b, // CS_RayBudgeting_Cull_RayBinning (without early-outs; 3 branches left out)
        0xd2b169b82f67ec5b, // CS_RayPrePass_Alpha (without skips, scalars followed; 20 branches left out)
        0x7168dd781ca7efb9, // CS_RayPrePass_Opaque_SSR (without skips; 54 branches left out)
        0xd7db57731ada919b, // CS_ShadowRenderTiledCascadesAlphaPPPC (without skips, scalars followed; 316 branches left out)
        0xab5455fc6abb804f, // CS_ShadowRenderTiledCascadesAlpha (without skips, scalars followed; 163 branches left out)
        0x191ecaed66eea3b1, // CS_ShadowRenderTiledCascades (without skips, scalars followed; 161 branches left out)
        0x31d703207b51549a, // CS_ShadowRenderTiledMiscAlpha (without skips, scalars followed; 155 branches left out)
        0x56f3bf2d9388e5a7, // CS_ShadowRenderTiledMiscCBPPPC (without skips, scalars followed; 280 branches left out)
        0x804b342cb4b9d1e9, // CS_ShadowRenderTiledMiscCB (without skips, scalars followed; 145 branches left out)
        0xabd7a22106898c66, // CS_ShadowRenderTiledMiscHairAlphaPPPC (without skips, scalars followed; 300 branches left out)
        0x1d44a723bdebbf27, // CS_ShadowRenderTiledMiscHairAlpha (without skips, scalars followed; 155 branches left out)
        0xb4b0427232707598, // CS_ShadowRenderTiledMiscHairPPPC (without skips, scalars followed; 296 branches left out)
        0x240cb516c1af0bc3, // CS_ShadowRenderTiledMiscHair (without skips, scalars followed; 153 branches left out)
        0x466ec41d3f9d24c0, // CS_ShadowRenderTiledMiscPPPC (without skips, scalars followed; 280 branches left out)
        0x65de113e23fa4fdd, // CS_ShadowRenderTiledMisc (without skips, scalars followed; 145 branches left out)
        0x0c028454b58543f0, // CS_ShadowUnifiedClearRaster (without skips; 5 branches left out)
        0xa1bf269d5b19f025, // CS_SortRayTiles (without skips; 6 branches left out)
        0x5dc3b25986622949, // CS_TV_Tiled (wave-wide branches (last resort), without skips, scalars followed; 36 branches left out)
        0x2b17036bf3a1d615, // CS_TileClassificationNeighborhood3x3 (without skips; 5 branches left out)
        0xf8a6133bfedc5759, // CS_TileClassificationNeighborhoodBoundary (without early-outs; 2 branches left out)
        0xb22a16a178976e1b, // CS_TransposeVecMatMulAlignedOperation (without early-outs; 6 branches left out)
        0x89d08e561897d4e5, // CS_Tree_BatchCull_ImposterOnly (local waves (idiom), without early-outs; 2 branches left out)
        0x55679a0547649d0b, // CS_Tree_BatchCull (local waves (idiom), without early-outs; 2 branches left out)
        0x369cbe906ea72764, // CS_Visibility (wave-wide branches (last resort); 5 branches left out)
        0xb8f3f7979d6bbc50, // CS_WriteRasterClassificationResults (without skips; 8 branches left out)
        0xc9da71da40af2e28, // ptfx_CS_PreRenderSprite (without skips; 16 branches left out)
    };
    return table;
}

// Programs translated with these clean-up passes (opt) in place of all of them.
const std::vector<std::pair<uint64_t, uint32_t>>& opt_passes_table() {
    static const std::vector<std::pair<uint64_t, uint32_t>> table = {
        // The deferred material pass (whole_table, Rule::WaveWide): translated with no clean-up
        // passes, so its tile-wide lane count and first-lane read stay as its console code has them.
        {0xf0c91b4d2578f5bf, 0},
    };
    return table;
}

// Programs of several console waves per group that need no barrier beyond the console's own
// as local waves, with the dwords of LDS their own arrays take.
const std::vector<std::pair<uint64_t, uint32_t>>& own_barriers_table() {
    static const std::vector<std::pair<uint64_t, uint32_t>> table = {
        // CS_CollectTriangles_Meshlets (1024 x 1 x 1: sixteen console waves; 32 KiB of LDS
        // allocated). Per group: dword 0 the highest visible triangle index, 1 the compaction
        // counter, 2 the visible count, 3 the base of the group's indices, 4.. one bit per triangle.
        // - 0x50-0x64: thread 0 sets dwords 0-3; 0x7c-0xcc: every thread zeroes the bit words, 0x1ff7
        //   of them (the clamp at 0x36e8 is the same capacity in triangles, 0x1ff7 x 32): dwords
        //   4..8186, so the program's arrays end at dword 8187. Barrier at 0xd8.
        // - 0x108-0x36c0: each thread culls triangles; a kept one sets its bit with `ds_or_b32` and
        //   counts into dword 2 with `ds_add_u32` (0x2740, 0x2d60, 0x36a0 and their pairs), and the
        //   highest index goes in with `ds_max_i32` (0x36c0): atomics only, nothing read. Barrier at
        //   0x36cc. The bit's word is bounded by the triangle count from a constant buffer alone:
        //   that no index reaches 0x1ff7 x 32 is the program's own premise (it clears no word past
        //   dword 8186, and reserves no more index slots than that at 0x36e8).
        // - 0x36d0-0x393c: thread 0 alone (the mask of thread index 0 made at 0x34) reads dword 2
        //   and writes it clamped, then writes dword 2 = 0 or dword 3 = the base around its
        //   reservation of the group's index range in a buffer (`buffer_atomic_cmpswap` loop).
        //   Barrier at 0x3948.
        // - 0x394c-0x3c04: every thread reads dwords 0 and 3, then walks indices 1024 apart: reads
        //   its bit word (0x39c4) and dword 0 (0x3bec), and the wave appends the kept triangles
        //   (0x39b4-0x3a40: first lane by `s_ff1_i32_b64` of EXEC and the lane number from
        //   `v_mbcnt`, its `ds_add_rtn_u32` at 0x3a14 adds the wave's count from `s_bcnt1_i32_b64`
        //   to dword 1, every lane takes the returned base, read with `v_readfirstlane_b32` at
        //   0x3a28, plus its count of kept lanes below it from `v_mbcnt`). Reads, and atomics on
        //   dword 1 alone.
        // - 0x3c1c-0x3cb0: thread 0 reads dwords 2 and 3 for the draw's arguments.
        // A half-wave appends its own lanes: each kept triangle still gets a slot of its own in the
        // group's range, in another order among the group's waves (which race for dword 1 on the
        // console as well).
        {0x6b82'bc7d'2201'6cb5, 8187},
        // CS_CollectTriangles (1024 x 1 x 1; 32 KiB of LDS allocated): the program above in another
        // build, with the same LDS layout, the same phases and the same count of every LDS, barrier
        // and lane instruction; only the culling and the tail differ.
        // - 0x50-0x64: thread 0 sets dwords 0-3; 0x7c-0xcc: every thread zeroes the bit words 4..8186
        //   (`v_cmpx_gt_u32 0x1ff7, v0`, the loop while the index is at most 0x1ff6), so the arrays
        //   end at dword 8187. Barrier at 0xd8.
        // - 0x108-0x3140: `ds_or_b32` of the bit and `ds_add_u32` on dword 2 (0x21c0/0x21c8,
        //   0x27e0/0x27e8, 0x3120/0x3128), `ds_max_i32` on dword 0 (0x3140): atomics only, nothing
        //   read. Barrier at 0x314c.
        // - 0x3150-0x33bc: thread 0 alone (the mask of thread index 0 made at 0x34): reads dword 2,
        //   writes it clamped to 0x3fee0 (0x1ff7 x 32, 0x3168), reserves the group's range with the
        //   `buffer_atomic_cmpswap` loop (0x324c), writes dword 2 or 3 (0x33a4/0x33b4). Barrier at
        //   0x33c8.
        // - 0x33cc-0x3574: every thread reads dwords 0 and 3 and walks indices 1024 apart: its bit
        //   word (0x343c), dword 0 (0x355c), and the wave's append (`s_ff1_i32_b64` 0x342c,
        //   `v_mbcnt` 0x3450-0x346c, `s_bcnt1_i32_b64` 0x3480, `ds_add_rtn_u32` on dword 1 0x348c,
        //   `v_readfirstlane_b32` 0x34a0; each kept lane's slot is that base plus its `v_mbcnt`
        //   count, 0x34c0). Reads, and atomics on dword 1 alone.
        // - 0x357c-0x35ac: thread 0 reads dwords 2 and 3 for the draw's arguments.
        {0x6832'a9da'15c2'e584, 8187},
        // CS_BuildProjDecalTrailVertexBufferFromNodes (512 x 1 x 1: eight console waves; 5248 dwords
        // of LDS allocated). Dwords 0..1023 sort keys, 1024 the base of the group's output, 1025 the
        // output count, 1026 the record count, 1027.., 2051.., 3075.., 4099.. four payload arrays of
        // 1024 (byte offsets 0x100c and 0x300c, each with its pair 16 x 64 x 4 bytes on).
        // - 0x34-0xa8: every thread writes -1 to keys t and t + 512; 0xac-0xdc: thread 0 zeroes
        //   dwords 1024-1026. Barrier at 0xe4.
        // - 0xe8-0x2b0: every thread looks at records t and t + 512 and the wave appends the kept
        //   ones: the first lane (`s_ff1_i32_b64` of EXEC 0x128, `v_cmpx_eq_i32` with its `v_mbcnt`
        //   0x1a8) adds the wave's `s_bcnt1_i32_b64` count to dword 1026 with `ds_add_rtn_u32`
        //   (0x1bc); each kept lane's slot is the returned base (`v_readfirstlane_b32` 0x1d0) plus
        //   its `v_mbcnt` count of kept lanes below it (0x178-0x180, 0x1d8), and it writes its own
        //   key (0x1f8) and payloads (0x200, 0x208) there. At most 1024 records, so slots stay below
        //   1024 and the payloads below dword 5123. Then the whole wave sums the lanes' sizes
        //   (0x234-0x280: `s_or_saveexec_b64 -1`, DPP, `v_permlanex16_b32`, `v_readlane_b32` lanes 32
        //   and 0) and the first lane adds the sum to dword 1025 with `ds_add_u32` (0x2a8). Atomics
        //   on 1025 and 1026, and each slot written by its one lane. Barrier at 0x2b8.
        // - 0x2bc-0x5c8: thread 0 reads dword 1025 and writes the output's base to 1024 (0x2d8,
        //   0x300); every thread reads 1026 (0x368); a bitonic sort of the keys and payloads in loops
        //   on scalars (the count read from 1026, rounded up to a power of two: at most 1024), with
        //   barriers at 0x4bc and 0x5c8 after every step: in a step each lane below half the count
        //   swaps one pair, (base + off, base + k - 1 - off) at 0x3d0-0x404 and (j, j + h) at
        //   0x4e8-0x514 (h = s23 / 4, 0x4ec and 0x508), pairs no other lane of the step touches.
        //   Barrier at 0x5ec.
        // - 0x5f0-: reads only (0x5f8-0x6d0); nothing after 0x6e0 touches LDS.
        // A host wave reserves its own count on 1026 and adds its own sum to 1025: each kept record
        // still gets a slot of its own, and the group's total is the same.
        {0x1d43'4307'd981'352a, 5123},
        // CS_BuildProjDecalTrailProjectionBoxInstances (512 x 1 x 1; 5248 dwords of LDS allocated):
        // the program above, its code through 0x700 the same up to registers and LDS offsets. Dword
        // 1024 the output count, 1025 the record count, payloads at 1026.., 2050.., 3074.., 4098..
        // (byte offsets 0x1008 and 0x3008), 5122 the output's base.
        // - 0x34-0xb0: keys t and t + 512 to -1; 0xb4-0xdc: thread 0 zeroes dwords 1024-1025.
        //   Barrier at 0xe4.
        // - 0xe8-0x2a0: the wave append of the kept records on dword 1025 (`ds_add_rtn_u32` 0x1ac,
        //   base by `v_readfirstlane_b32` 0x1c0, slot 0x1c8; key 0x1e4, payloads 0x1ec, 0x1f4), the
        //   whole wave's sum (0x224-0x270) added by the first lane to dword 1024 (`ds_add_u32`
        //   0x298). Barrier at 0x2a8.
        // - 0x2ac-0x560: thread 0 reads 1024 and writes dword 5122 (0x2c8, 0x2f4); every thread
        //   reads 1025 (0x304); the same sort, barriers at 0x454 and 0x560. Barrier at 0x584.
        // - 0x588-: reads only (0x590-0x628).
        {0x3b02'415f'67c6'b0d8, 5123},
    };
    return table;
}

}  // namespace vicious::shader::emit::by_hash
