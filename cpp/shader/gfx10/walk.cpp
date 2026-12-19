// GFX10 instruction boundaries: each instruction's encoding, opcode and
// length, and the control flow that leads from one to the next.
#include <cstring>
#include <map>

#include "shader/gfx10/isa.h"

namespace vicious::shader::gfx10 {
namespace {

bool refuse(Refusal& refusal, size_t offset, const char* reason) {
    refusal = Refusal{offset, reason};
    return false;
}

bool is_one_of(std::string_view name, std::initializer_list<std::string_view> names) {
    for (std::string_view n : names) {
        if (name == n) return true;
    }
    return false;
}

// The instruction at `offset`.
bool read_one(const uint8_t* code, size_t len, size_t offset, Instruction& out, Refusal& refusal) {
    auto word = [&](size_t i, uint32_t& w) {
        size_t at = offset + 4 * i;
        if (at > len || len - at < 4) return refuse(refusal, offset, "instruction runs past the end of the code");
        std::memcpy(&w, code + at, 4);
        return true;
    };
    uint32_t w = 0;
    if (!word(0, w)) return false;
    Encoding encoding;
    uint32_t opcode = 0;
    size_t count = 0;
    if ((w >> 31) == 0) {
        uint32_t src0 = w & 0x1FF;
        // A literal constant, SDWA, DPP16, DPP8, DPP8 with fetch-inactive.
        size_t extra = (src0 == 0xFF || src0 == 0xF9 || src0 == 0xFA || src0 == 0xE9 || src0 == 0xEA) ? 1 : 0;
        uint32_t top = w >> 25;
        if (top == 0x3F) {
            encoding = Encoding::Vop1;
            opcode = (w >> 9) & 0xFF;
            // v_nop, v_pipeflush and v_clrexcp ignore SRC0: one dword whatever the field holds.
            count = (opcode == 0x00 || opcode == 0x1b || opcode == 0x41) ? 1 : 1 + extra;
        } else if (top == 0x3E) {
            encoding = Encoding::Vopc;
            opcode = (w >> 17) & 0xFF;
            count = 1 + extra;
        } else {
            std::string_view name = opcode_name(Encoding::Vop2, static_cast<uint16_t>(top));
            size_t mk_ak = is_one_of(name, {"v_madmk_f32", "v_madak_f32", "v_fmamk_f32", "v_fmaak_f32",
                                            "v_madmk_f16", "v_madak_f16", "v_fmamk_f16", "v_fmaak_f16"})
                               ? 1
                               : 0;
            encoding = Encoding::Vop2;
            opcode = top;
            count = 1 + (extra > mk_ak ? extra : mk_ak);
        }
    } else if ((w >> 30) == 0b10) {
        auto literal = [](std::initializer_list<uint32_t> srcs) {
            for (uint32_t s : srcs) {
                if (s == 0xFF) return size_t{2};
            }
            return size_t{1};
        };
        uint32_t top = w >> 23;
        if (top == 0x17D) {
            encoding = Encoding::Sop1;
            opcode = (w >> 8) & 0xFF;
            count = literal({w & 0xFF});
        } else if (top == 0x17E) {
            encoding = Encoding::Sopc;
            opcode = (w >> 16) & 0x7F;
            count = literal({w & 0xFF, (w >> 8) & 0xFF});
        } else if (top == 0x17F) {
            encoding = Encoding::Sopp;
            opcode = (w >> 16) & 0x7F;
            count = 1;
        } else if ((w >> 28) == 0b1011) {
            encoding = Encoding::Sopk;
            opcode = (w >> 23) & 0x1F;
            bool imm32 = opcode_name(Encoding::Sopk, static_cast<uint16_t>(opcode)) == "s_setreg_imm32_b32";
            count = 1 + (imm32 ? 1 : 0);
        } else {
            encoding = Encoding::Sop2;
            opcode = (w >> 23) & 0x7F;
            count = literal({w & 0xFF, (w >> 8) & 0xFF});
        }
    } else {
        auto vop3 = [](uint32_t w1) {
            bool lit = (w1 & 0x1FF) == 0xFF || ((w1 >> 9) & 0x1FF) == 0xFF || ((w1 >> 18) & 0x1FF) == 0xFF;
            return size_t{2} + (lit ? 1 : 0);
        };
        uint32_t w1 = 0;
        switch (w >> 26) {
            case 0x32:
                encoding = Encoding::Vintrp;
                opcode = (w >> 16) & 0x3;
                count = 1;
                break;
            case 0x33:
                if (!word(1, w1)) return false;
                encoding = Encoding::Vop3p;
                opcode = (w >> 16) & 0x7F;
                count = vop3(w1);
                break;
            case 0x35:
                if (!word(1, w1)) return false;
                encoding = Encoding::Vop3;
                opcode = (w >> 16) & 0x3FF;
                count = vop3(w1);
                break;
            case 0x36:
                encoding = Encoding::Ds;
                opcode = (w >> 18) & 0xFF;
                count = 2;
                break;
            case 0x37:
                switch ((w >> 14) & 3) {
                    case 0: encoding = Encoding::Flat; break;
                    case 1: encoding = Encoding::Scratch; break;
                    case 2: encoding = Encoding::Global; break;
                    default: return refuse(refusal, offset, "reserved FLAT segment");
                }
                opcode = (w >> 18) & 0x7F;
                count = 2;
                break;
            case 0x38:
                encoding = Encoding::Mubuf;
                opcode = ((w >> 18) & 0x7F) | (((w >> 25) & 1) << 7);
                count = 2;
                break;
            case 0x3A:
                if (!word(1, w1)) return false;
                encoding = Encoding::Mtbuf;
                opcode = ((w >> 16) & 0x7) | (((w1 >> 21) & 1) << 3);
                count = 2;
                break;
            case 0x3C:
                // Bits 2:1 count the extra dwords of non-sequential address registers.
                encoding = Encoding::Mimg;
                opcode = ((w >> 18) & 0x7F) | ((w & 1) << 7);
                count = 2 + ((w >> 1) & 3);
                break;
            case 0x3D:
                encoding = Encoding::Smem;
                opcode = (w >> 18) & 0xFF;
                count = 2;
                break;
            case 0x3E:
                encoding = Encoding::Exp;
                opcode = 0;
                count = 2;
                break;
            default:
                return refuse(refusal, offset, "unknown encoding");
        }
    }
    out.offset = offset;
    out.encoding = encoding;
    out.opcode = static_cast<uint16_t>(opcode);
    out.words.assign(count, 0);
    for (size_t i = 0; i < count; ++i) {
        if (!word(i, out.words[i])) return false;
    }
    return true;
}

// Flow by the opcode alone (an indirect jump stops here).
bool plain_flow(const View& inst, size_t next, size_t len, Flow& flow, Refusal& refusal) {
    auto target = [&](size_t& t) {
        int64_t delta = 4 * int64_t{static_cast<int16_t>(static_cast<uint16_t>(inst.word(0)))};
        int64_t to = static_cast<int64_t>(next) + delta;
        if (to < 0 || static_cast<uint64_t>(to) >= len) return refuse(refusal, inst.offset, "branch target outside the code");
        t = static_cast<size_t>(to);
        return true;
    };
    std::string_view name = opcode_name(inst.encoding, inst.opcode);
    flow = Flow{};
    if (inst.encoding == Encoding::Sopp &&
        is_one_of(name, {"s_endpgm", "s_endpgm_saved", "s_endpgm_ordered_ps_done", "s_code_end"})) {
        flow.kind = FlowKind::Stop;
    } else if (inst.encoding == Encoding::Sopp && name == "s_branch") {
        if (!target(flow.target)) return false;
        flow.kind = FlowKind::Jump;
    } else if (inst.encoding == Encoding::Sopp && name.starts_with("s_cbranch_")) {
        if (!target(flow.target)) return false;
        flow.kind = FlowKind::Branch;
    } else if (inst.encoding == Encoding::Sopk && name == "s_call_b64") {
        if (!target(flow.target)) return false;
        flow.kind = FlowKind::Branch;
    } else if (inst.encoding == Encoding::Sop1 && name == "s_setpc_b64") {
        // An indirect jump; `control` resolves the compiler's far-jump form.
        flow.kind = FlowKind::Stop;
    }
    return true;
}

// The far jump compilers emit beyond a branch's reach: `s_getpc_b64
// s[n:n+1]`, `s_add_u32|s_sub_u32 sn, sn, literal`, a carry into s(n+1),
// `s_setpc_b64 s[n:n+1]`, found by looking back over the straight run just
// decoded. Any other `s_setpc_b64` (a handover to the next merged stage
// through registers, say) leaves `found` false.
bool far_jump(const Before& before, const View& setpc, size_t len, bool& found, size_t& target, Refusal& refusal) {
    found = false;
    uint32_t n = setpc.word(0) & 0xFF;
    bool have_delta = false;
    int64_t delta = 0;
    size_t at = setpc.offset;
    for (int k = 0; k < 4; ++k) {
        const View* prev = before(at);
        if (!prev) break;
        if (prev->offset + 4 * prev->count != at) break;
        uint32_t w = prev->word(0);
        uint32_t sdst = (w >> 16) & 0x7F, ssrc0 = w & 0xFF, ssrc1 = (w >> 8) & 0xFF;
        std::string_view name = opcode_name(prev->encoding, prev->opcode);
        if (prev->encoding == Encoding::Sop2 && (name == "s_add_u32" || name == "s_sub_u32") && sdst == n &&
            ssrc0 == n && ssrc1 == 0xFF && !have_delta) {
            // The low dword of a signed 64-bit offset: a backward jump adds a
            // negative one (its high dword is -1).
            int64_t literal = static_cast<int32_t>(prev->word(1));
            delta = name == "s_add_u32" ? literal : -literal;
            have_delta = true;
        } else if (prev->encoding == Encoding::Sop1 && name == "s_getpc_b64" && sdst == n) {
            if (!have_delta) break;
            // s_getpc_b64 yields the address of the instruction after it.
            int64_t to = static_cast<int64_t>(prev->offset) + 4 + delta;
            if (to < 0 || static_cast<uint64_t>(to) >= len) {
                return refuse(refusal, setpc.offset, "far jump target outside the code");
            }
            found = true;
            target = static_cast<size_t>(to);
            return true;
        }
        at = prev->offset;
    }
    return true;
}

}  // namespace

bool control(const View& inst, size_t len, const Before& before, Flow& flow, Refusal& refusal) {
    if (!plain_flow(inst, inst.offset + 4 * inst.count, len, flow, refusal)) return false;
    if (flow.kind == FlowKind::Stop && opcode_name(inst.encoding, inst.opcode) == "s_setpc_b64") {
        bool found = false;
        size_t target = 0;
        if (!far_jump(before, inst, len, found, target, refusal)) return false;
        if (found) flow = Flow{FlowKind::Jump, target};
    }
    return true;
}

bool decode(const uint8_t* code, size_t len, std::vector<Instruction>& out, Refusal& refusal) {
    out.clear();
    if (len % 4 != 0) return refuse(refusal, len, "code size is not a multiple of 4");
    std::map<size_t, Instruction> found;
    std::map<size_t, View> views;  // the same instructions, for `before`
    Before before = [&](size_t at) -> const View* {
        auto it = views.lower_bound(at);
        if (it == views.begin()) return nullptr;
        return &std::prev(it)->second;
    };
    std::vector<size_t> pending{0};
    while (!pending.empty()) {
        size_t offset = pending.back();
        pending.pop_back();
        while (found.find(offset) == found.end()) {
            Instruction inst;
            if (!read_one(code, len, offset, inst, refusal)) return false;
            size_t next = offset + 4 * inst.words.size();
            Flow flow;
            if (!control(view_of(inst), len, before, flow, refusal)) return false;
            auto placed = found.emplace(offset, std::move(inst)).first;
            views.emplace(offset, view_of(placed->second));
            if (flow.kind == FlowKind::Next) {
                offset = next;
            } else if (flow.kind == FlowKind::Stop) {
                break;
            } else if (flow.kind == FlowKind::Jump) {
                offset = flow.target;
            } else {
                pending.push_back(flow.target);
                offset = next;
            }
        }
    }
    out.reserve(found.size());
    for (auto& [at, inst] : found) out.push_back(std::move(inst));
    for (size_t i = 1; i < out.size(); ++i) {
        if (out[i - 1].offset + 4 * out[i - 1].words.size() > out[i].offset) {
            size_t at = out[i].offset;
            out.clear();
            return refuse(refusal, at, "a branch lands inside an instruction");
        }
    }
    return true;
}

}  // namespace vicious::shader::gfx10
