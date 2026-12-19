// GFX10 instructions as text in AMD's SP3 assembly syntax.
#include <cinttypes>
#include <cstdarg>
#include <cstdio>

#include "shader/gfx10/isa.h"

namespace vicious::shader::gfx10 {
namespace {

std::string format(const char* pattern, ...) {
    char buffer[128];
    va_list args;
    va_start(args, pattern);
    int n = std::vsnprintf(buffer, sizeof buffer, pattern, args);
    va_end(args);
    return std::string(buffer, n < 0 ? 0 : static_cast<size_t>(n));
}

bool is(const Operand& op) { return op.kind != VICIOUS_GFX10_OP_NONE; }

std::string scalar_name(uint8_t code) {
    if (code <= 105) return format("s%u", unsigned{code});
    if (code == 106) return "vcc_lo";
    if (code == 107) return "vcc_hi";
    if (code <= 123) return format("ttmp%u", unsigned{code} - 108);
    if (code == 124) return "m0";
    if (code == 125) return "null";
    if (code == 126) return "exec_lo";
    return "exec_hi";
}

std::string const_name(uint8_t code) {
    if (code >= 128 && code <= 192) return format("%d", int{code} - 128);
    if (code >= 193 && code <= 208) return format("%d", 192 - int{code});
    switch (code) {
        case 240: return "0.5";
        case 241: return "-0.5";
        case 242: return "1.0";
        case 243: return "-1.0";
        case 244: return "2.0";
        case 245: return "-2.0";
        case 246: return "4.0";
        case 247: return "-4.0";
        case 248: return "0.15915494";
        case 235: return "src_shared_base";
        case 236: return "src_shared_limit";
        case 237: return "src_private_base";
        case 238: return "src_private_limit";
        case 239: return "src_pops_exiting_wave_id";
        case 251: return "src_vccz";
        case 252: return "src_execz";
        case 253: return "src_scc";
        case 254: return "src_lds_direct";
        default: return format("<src %u>", unsigned{code});
    }
}

std::string join(const std::vector<std::string>& parts, const char* between = ", ") {
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) out += between;
        out += parts[i];
    }
    return out;
}

// Cache flags; images write dlc first.
void flags(std::string& out, const Fields& f, bool dlc_first) {
    if (dlc_first && f.dlc) out += " dlc";
    if (f.glc) out += " glc";
    if (f.slc) out += " slc";
    if (!dlc_first && f.dlc) out += " dlc";
    if (!out.empty() && out[0] == ' ') out.erase(0, 1);
}

std::string label(const View& inst, uint16_t imm) {
    int64_t target = static_cast<int64_t>(inst.offset) + 4 * static_cast<int64_t>(inst.count) +
                     4 * int64_t{static_cast<int16_t>(imm)};
    return format("label_%04" PRIX64, static_cast<uint64_t>(target));
}

std::string hwreg(uint16_t imm) {
    unsigned id = imm & 0x3F, offset = (imm >> 6) & 0x1F, size = ((imm >> 11) & 0x1F) + 1;
    std::string name;
    switch (id) {
        case 1: name = "HW_REG_MODE"; break;
        case 20: name = "HW_REG_SHADER_FLAT_SCRATCH_LO"; break;
        case 21: name = "HW_REG_SHADER_FLAT_SCRATCH_HI"; break;
        case 25: name = "HW_REG_POPS_PACKER"; break;
        default: name = format("%u", id);
    }
    if (offset == 0 && size == 32) return "hwreg(" + name + ")";
    return "hwreg(" + name + format(", %u, %u)", offset, size);
}

std::string waitcnt(uint16_t imm) {
    unsigned vm = (imm & 0xF) | ((imm >> 14) << 4);
    unsigned exp = (imm >> 4) & 7;
    unsigned lgkm = (imm >> 8) & 0x3F;
    std::vector<std::string> parts;
    if (vm != 0x3F) parts.push_back(format("vmcnt(%u)", vm));
    if (exp != 7) parts.push_back(format("expcnt(%u)", exp));
    if (lgkm != 0x3F) parts.push_back(format("lgkmcnt(%u)", lgkm));
    if (parts.empty() || parts.size() == 3) return format("0x%04x", unsigned{imm});
    return join(parts, " & ");
}

std::string sendmsg(uint16_t imm) {
    unsigned msg = imm & 0xF, op = (imm >> 4) & 7, stream = (imm >> 8) & 3;
    std::string msg_name;
    switch (msg) {
        case 2: msg_name = "MSG_GS"; break;
        case 3: msg_name = "MSG_GS_DONE"; break;
        case 7: msg_name = "MSG_ORDERED_PS_DONE"; break;
        case 9: msg_name = "MSG_GS_ALLOC_REQ"; break;
        default: msg_name = format("%u", msg);
    }
    static const char* const kOps[] = {"GS_OP_NOP", "GS_OP_CUT", "GS_OP_EMIT", "GS_OP_EMIT_CUT"};
    std::string op_name = op < 4 ? kOps[op] : format("%u", op);
    if (msg == 3 && op == 0) return "sendmsg(" + msg_name + ", " + op_name + ")";
    return "sendmsg(" + msg_name + ", " + op_name + format(", %u)", stream);
}

std::string buffer_format(uint8_t value) {
    static const char* const kNames[] = {
        "INVALID",           "8_UNORM",           "8_SNORM",           "8_USCALED",         "8_SSCALED",
        "8_UINT",            "8_SINT",            "16_UNORM",          "16_SNORM",          "16_USCALED",
        "16_SSCALED",        "16_UINT",           "16_SINT",           "16_FLOAT",          "8_8_UNORM",
        "8_8_SNORM",         "8_8_USCALED",       "8_8_SSCALED",       "8_8_UINT",          "8_8_SINT",
        "32_UINT",           "32_SINT",           "32_FLOAT",          "16_16_UNORM",       "16_16_SNORM",
        "16_16_USCALED",     "16_16_SSCALED",     "16_16_UINT",        "16_16_SINT",        "16_16_FLOAT",
        "10_11_11_UNORM",    "10_11_11_SNORM",    "10_11_11_USCALED",  "10_11_11_SSCALED",  "10_11_11_UINT",
        "10_11_11_SINT",     "10_11_11_FLOAT",    "11_11_10_UNORM",    "11_11_10_SNORM",    "11_11_10_USCALED",
        "11_11_10_SSCALED",  "11_11_10_UINT",     "11_11_10_SINT",     "11_11_10_FLOAT",    "10_10_10_2_UNORM",
        "10_10_10_2_SNORM",  "10_10_10_2_USCALED", "10_10_10_2_SSCALED", "10_10_10_2_UINT", "10_10_10_2_SINT",
        "2_10_10_10_UNORM",  "2_10_10_10_SNORM",  "2_10_10_10_USCALED", "2_10_10_10_SSCALED", "2_10_10_10_UINT",
        "2_10_10_10_SINT",   "8_8_8_8_UNORM",     "8_8_8_8_SNORM",     "8_8_8_8_USCALED",   "8_8_8_8_SSCALED",
        "8_8_8_8_UINT",      "8_8_8_8_SINT",      "32_32_UINT",        "32_32_SINT",        "32_32_FLOAT",
        "16_16_16_16_UNORM", "16_16_16_16_SNORM", "16_16_16_16_USCALED", "16_16_16_16_SSCALED", "16_16_16_16_UINT",
        "16_16_16_16_SINT",  "16_16_16_16_FLOAT", "32_32_32_UINT",     "32_32_32_SINT",     "32_32_32_FLOAT",
        "32_32_32_32_UINT",  "32_32_32_32_SINT",  "32_32_32_32_FLOAT",
    };
    static_assert(sizeof kNames / sizeof kNames[0] == 78);
    if (value < 78) return std::string("BUF_FMT_") + kNames[value];
    return format("%u", unsigned{value});
}

bool bit(unsigned mask, unsigned i) { return ((mask >> i) & 1) != 0; }

std::string valu(std::string_view name, const Fields& v, Encoding encoding) {
    bool mix = name.starts_with("v_fma_mix");
    auto src = [&](unsigned i) {
        std::string s = operand_text(v.list[i]);
        if (v.has_sdwa && bit(v.sext, i)) s = "sext(" + s + ")";
        if (encoding == Encoding::Vop3p) {
            if (mix) {
                if (bit(v.opsel_hi, i)) s = std::string(bit(v.opsel, i) ? "sel_hi" : "sel_lo") + "(" + s + ")";
                if (bit(v.neg_hi, i)) s = "abs(" + s + ")";
                if (bit(v.neg, i)) s = "-" + s;
            } else {
                if (bit(v.neg, i) && bit(v.neg_hi, i)) s = "-" + s;
                bool lo = bit(v.opsel, i), hi = bit(v.opsel_hi, i);
                if (!lo && !hi) {
                    s = "sel_lo(" + s + ")";
                } else if (lo && hi) {
                    s = "sel_hi(" + s + ")";
                } else if (lo && !hi) {
                    s = "sel_hi_lo(" + s + ")";
                }
            }
        } else {
            if (bit(v.abs, i)) s = "abs(" + s + ")";
            if (bit(v.neg, i)) s = "-" + s;
            // v_permlane*: the opsel bits are fi and bound_ctrl.
            if (bit(v.opsel, i) && !name.starts_with("v_permlane")) s = "sel_hi(" + s + ")";
        }
        return s;
    };
    std::vector<std::string> ops;
    if (is(v.dst)) ops.push_back(operand_text(v.dst));
    if (is(v.carry)) ops.push_back(operand_text(v.carry));
    std::vector<unsigned> order;
    for (unsigned i = 0; i < v.list_len; ++i) order.push_back(i);
    if (name.starts_with("v_interp_") && order.size() > 1) {
        // dst, i/j, attribute, then the p1 result for p2.
        std::swap(order[0], order[1]);
    }
    for (unsigned i : order) ops.push_back(src(i));
    std::string out = join(ops);
    auto suffix = [&](const std::string& s) {
        out += ' ';
        out += s;
    };
    if (v.list_len > 0 && v.list[0].kind == VICIOUS_GFX10_OP_ATTR && v.list[0].high) suffix("high");
    static const char* const kOmod[] = {"", "mul:2", "mul:4", "div:2"};
    std::string omod = kOmod[v.omod & 3];
    if (name.starts_with("v_permlane")) {
        if (v.opsel & 1) suffix("fi:1");
        if (v.opsel & 2) suffix("bound_ctrl:1");
    }
    if (v.has_sdwa) {
        if (v.clamp) suffix("clamp");
        if (!omod.empty()) suffix(omod);
        static const char* const kSel[] = {"BYTE_0", "BYTE_1", "BYTE_2", "BYTE_3", "WORD_0", "WORD_1", "DWORD", "?"};
        if (v.dst_sel != 6) suffix(std::string("dst_sel:") + kSel[v.dst_sel & 7]);
        if (v.dst_unused != 0) {
            static const char* const kUnused[] = {"UNUSED_PAD", "UNUSED_SEXT", "UNUSED_PRESERVE", "?"};
            suffix(std::string("dst_unused:") + kUnused[v.dst_unused & 3]);
        }
        for (unsigned i = 0; i < 2; ++i) {
            if (v.src_sel[i] != 6) suffix(format("src%u_sel:", i) + kSel[v.src_sel[i] & 7]);
        }
    } else {
        if (!omod.empty()) suffix(omod);
        if (v.clamp) suffix("clamp");
    }
    if (v.dpp == VICIOUS_GFX10_DPP_ROW) {
        unsigned ctrl = v.dpp_ctrl;
        if (ctrl <= 0x0FF) {
            suffix(format("quad_perm:[%u,%u,%u,%u]", ctrl & 3, (ctrl >> 2) & 3, (ctrl >> 4) & 3, (ctrl >> 6) & 3));
        } else if (ctrl >= 0x101 && ctrl <= 0x10F) {
            suffix(format("row_shl:%u", ctrl & 0xF));
        } else if (ctrl >= 0x111 && ctrl <= 0x11F) {
            suffix(format("row_shr:%u", ctrl & 0xF));
        } else if (ctrl >= 0x121 && ctrl <= 0x12F) {
            suffix(format("row_ror:%u", ctrl & 0xF));
        } else if (ctrl == 0x140) {
            suffix("row_mirror");
        } else if (ctrl == 0x141) {
            suffix("row_half_mirror");
        } else if (ctrl >= 0x150 && ctrl <= 0x15F) {
            suffix(format("row_share:%u", ctrl & 0xF));
        } else if (ctrl >= 0x160 && ctrl <= 0x16F) {
            suffix(format("row_xmask:%u", ctrl & 0xF));
        } else {
            suffix(format("dpp_ctrl:0x%x", ctrl));
        }
        if (v.row_mask != 0xF) suffix(format("row_mask:0x%x", unsigned{v.row_mask}));
        if (v.bank_mask != 0xF) suffix(format("bank_mask:0x%x", unsigned{v.bank_mask}));
        if (v.bound_ctrl) suffix("bound_ctrl:1");
        if (v.fi) suffix("fi:1");
    } else if (v.dpp == VICIOUS_GFX10_DPP_LANES) {
        std::vector<std::string> lanes;
        for (unsigned i = 0; i < 8; ++i) lanes.push_back(format("%u", (v.dpp_sel >> (3 * i)) & 7));
        suffix("dpp8:[" + join(lanes, ",") + "]");
        if (v.fi) suffix("fi:1");
    }
    return out;
}

std::string operands(const View& inst, std::string_view name, const Fields& f) {
    std::string out;
    switch (f.form) {
        case VICIOUS_GFX10_F_SOP: {
            std::vector<std::string> parts;
            if (is(f.dst)) parts.push_back(operand_text(f.dst));
            for (uint32_t i = 0; i < f.list_len; ++i) parts.push_back(operand_text(f.list[i]));
            std::string regs = join(parts);
            if (!f.has_imm) {
                out = regs;
            } else if (name == "s_getreg_b32") {
                out = regs + ", " + hwreg(f.imm);
            } else if (name == "s_setreg_b32" || name == "s_setreg_imm32_b32") {
                out = hwreg(f.imm) + ", " + regs;
            } else if (name == "s_call_b64") {
                out = regs + ", " + label(inst, f.imm);
            } else if (regs.empty()) {
                out = format("0x%04x", unsigned{f.imm});
            } else {
                out = regs + format(", 0x%04x", unsigned{f.imm});
            }
            break;
        }
        case VICIOUS_GFX10_F_SOPP:
            if (name == "s_endpgm" || name == "s_barrier" || name == "s_code_end" || name == "s_endpgm_saved" ||
                name == "s_endpgm_ordered_ps_done" || name == "s_wakeup" || name == "s_icache_inv" ||
                name == "s_ttracedata") {
                out.clear();
            } else if (name == "s_branch" || name.starts_with("s_cbranch_")) {
                out = label(inst, f.imm);
            } else if (name == "s_waitcnt") {
                out = waitcnt(f.imm);
            } else if (name == "s_sendmsg" || name == "s_sendmsghalt") {
                out = sendmsg(f.imm);
            } else {
                out = format("0x%04x", unsigned{f.imm});
            }
            break;
        case VICIOUS_GFX10_F_SMEM:
            if (is(f.data)) {
                bool null_soffset = f.soffset.kind == VICIOUS_GFX10_OP_SCALAR && f.soffset.a == kNull;
                unsigned masked = static_cast<unsigned>(f.offset) & 0x1FFFFF;
                std::string off;
                if (null_soffset && f.offset == 0) {
                    off = operand_text(f.soffset);
                } else if (null_soffset) {
                    off = format("0x%06x", masked);
                } else if (f.offset == 0) {
                    off = operand_text(f.soffset);
                } else {
                    off = operand_text(f.soffset) + format(" offset:0x%06x", masked);
                }
                out = operand_text(f.data) + ", " + operand_text(f.base) + ", " + off;
            }
            flags(out, f, false);
            break;
        case VICIOUS_GFX10_F_VALU:
            out = valu(name, f, inst.encoding);
            break;
        case VICIOUS_GFX10_F_VINTRP: {
            std::string src;
            if (name == "v_interp_mov_f32" && f.src.kind == VICIOUS_GFX10_OP_CONST) {
                static const char* const kParams[] = {"p10", "p20", "p0"};
                src = f.src.a < 3 ? kParams[f.src.a] : "p?";
            } else {
                src = operand_text(f.src);
            }
            out = operand_text(f.dst) + ", " + src + ", " + operand_text(f.attr);
            break;
        }
        case VICIOUS_GFX10_F_DS: {
            std::vector<std::string> parts;
            if (is(f.dst)) parts.push_back(operand_text(f.dst));
            if (is(f.addr)) parts.push_back(operand_text(f.addr));
            for (uint32_t i = 0; i < f.list_len; ++i) parts.push_back(operand_text(f.list[i]));
            out = join(parts);
            if (ds_pair(name)) {
                if (f.offset0 != 0) out += format(" offset0:%u", unsigned{f.offset0});
                if (f.offset1 != 0) out += format(" offset1:%u", unsigned{f.offset1});
            } else {
                unsigned offset = (unsigned{f.offset1} << 8) | f.offset0;
                if (offset != 0) out += format(" offset:%u", offset);
            }
            if (f.gds) out += " gds";
            break;
        }
        case VICIOUS_GFX10_F_BUFFER:
            if (is(f.data)) {
                out = operand_text(f.data) + ", " + operand_text(f.addr) + ", " + operand_text(f.rsrc) + ", " +
                      operand_text(f.soffset);
                if (f.idxen) out += " idxen";
                if (f.offen) out += " offen";
                if (f.offset != 0) out += format(" offset:%u", static_cast<unsigned>(f.offset));
                if (f.has_format) out += " format:[" + buffer_format(f.format) + "]";
            }
            flags(out, f, false);
            if (f.lds) out += " lds";
            if (f.tfe) out += " tfe";
            break;
        case VICIOUS_GFX10_F_IMAGE: {
            std::string addr;
            if (f.list_len == 1) {
                addr = operand_text(f.list[0]);
            } else {
                std::vector<std::string> many;
                for (uint32_t i = 0; i < f.list_len; ++i) many.push_back(operand_text(f.list[i]));
                addr = "[" + join(many, ",") + "]";
            }
            std::vector<std::string> parts{operand_text(f.data), addr, operand_text(f.rsrc)};
            if (is(f.sampler)) parts.push_back(operand_text(f.sampler));
            out = join(parts);
            if (f.dmask != 1) out += format(" dmask:0x%x", unsigned{f.dmask});
            static const char* const kDims[] = {"1D",       "2D",       "3D",     "CUBE",
                                                "1D_ARRAY", "2D_ARRAY", "2D_MSAA", "2D_MSAA_ARRAY"};
            out += std::string(" dim:SQ_RSRC_IMG_") + kDims[f.dim & 7];
            if (f.r128) out += " r128";
            if (f.unorm) out += " unorm";
            flags(out, f, true);
            if (f.a16) out += " a16";
            if (f.d16) out += " d16";
            if (f.tfe) out += " tfe";
            if (f.lwe) out += " lwe";
            break;
        }
        case VICIOUS_GFX10_F_FLAT: {
            std::vector<std::string> parts;
            if (is(f.dst)) parts.push_back(operand_text(f.dst));
            parts.push_back(is(f.addr) ? operand_text(f.addr) : "off");
            if (is(f.data)) parts.push_back(operand_text(f.data));
            if (is(f.saddr)) parts.push_back(operand_text(f.saddr));
            out = join(parts);
            if (f.offset != 0) out += format(" inst_offset:%d", static_cast<int>(f.offset));
            flags(out, f, false);
            if (f.lds) out += " lds";
            break;
        }
        case VICIOUS_GFX10_F_EXP: {
            unsigned t = f.target;
            std::string target;
            if (t <= 7) {
                target = format("mrt%u", t);
            } else if (t == 8) {
                target = "mrtz";
            } else if (t == 9) {
                target = "null";
            } else if (t >= 12 && t <= 15) {
                target = format("pos%u", t - 12);
            } else if (t == 20) {
                target = "prim";
            } else if (t >= 32 && t <= 63) {
                target = format("param%u", t - 32);
            } else {
                target = format("<target %u>", t);
            }
            std::vector<std::string> parts{target};
            for (uint32_t i = 0; i < f.list_len; ++i) {
                parts.push_back(is(f.list[i]) ? operand_text(f.list[i]) : "off");
            }
            out = join(parts);
            if (f.done) out += " done";
            if (f.compr) out += " compr";
            if (f.vm) out += " vm";
            break;
        }
        default:
            break;
    }
    return out;
}

}  // namespace

std::string operand_text(const Operand& op) {
    switch (op.kind) {
        case VICIOUS_GFX10_OP_SCALAR:
            if (op.b == 1) return scalar_name(op.a);
            if (op.a == 106 && op.b == 2) return "vcc";
            if (op.a == 126 && op.b == 2) return "exec";
            if (op.a < 106) return format("s[%u:%u]", unsigned{op.a}, static_cast<unsigned>(uint8_t(op.a + op.b - 1)));
            if (op.a >= 108 && op.a < 124) {
                return format("ttmp[%u:%u]", unsigned{op.a} - 108, static_cast<unsigned>(uint8_t(op.a - 108 + op.b - 1)));
            }
            return scalar_name(op.a);
        case VICIOUS_GFX10_OP_VECTOR:
            if (op.b == 1) return format("v%u", unsigned{op.a});
            return format("v[%u:%u]", unsigned{op.a}, unsigned{op.a} + unsigned{op.b} - 1);
        case VICIOUS_GFX10_OP_CONST:
            return const_name(op.a);
        case VICIOUS_GFX10_OP_LITERAL:
            return format("lit(0x%08x)", op.value);
        case VICIOUS_GFX10_OP_ATTR:
            return format("attr%u.%c", unsigned{op.a}, "xyzw"[op.b & 3]);
        default:
            return {};
    }
}

std::string text(const View& inst, bool wave64) {
    std::string_view name = opcode_name(inst.encoding, inst.opcode);
    if (name.data() == nullptr) name = "?";
    std::string ops = operands(inst, name, fields(inst, wave64));
    std::string out(name);
    if (!ops.empty()) {
        out += ' ';
        out += ops;
    }
    return out;
}

}  // namespace vicious::shader::gfx10
