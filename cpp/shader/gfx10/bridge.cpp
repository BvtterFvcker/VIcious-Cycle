// The GFX10 decoder behind cpp/bridge/shader.h.
#include <cstring>

#include "shader/gfx10/isa.h"

namespace g = vicious::shader::gfx10;

namespace {

g::View view(const vicious_gfx10_view_t& v) {
    return g::View{v.offset, static_cast<g::Encoding>(v.encoding), v.opcode, v.words, v.word_count};
}

void set_error(vicious_gfx10_error_t* error, const g::Refusal& r) {
    if (!error) return;
    error->offset = r.offset;
    error->reason = r.reason;
    error->reason_len = std::strlen(r.reason);
}

size_t give(const std::string& s, char* out, size_t room) {
    if (out && room) std::memcpy(out, s.data(), s.size() < room ? s.size() : room);
    return s.size();
}

}  // namespace

extern "C" const char* vicious_shader_gfx10_name(uint8_t encoding, uint16_t opcode, size_t* len) {
    if (encoding > VICIOUS_GFX10_SCRATCH) {
        if (len) *len = 0;
        return nullptr;
    }
    std::string_view name = g::opcode_name(static_cast<g::Encoding>(encoding), opcode);
    if (len) *len = name.size();
    return name.data();
}

extern "C" int32_t vicious_shader_gfx10_decode(const uint8_t* code, size_t len, vicious_gfx10_found_t* list,
                                               uint32_t* words, size_t* count, vicious_gfx10_error_t* error) {
    std::vector<g::Instruction> found;
    g::Refusal refusal;
    if (!g::decode(code, len, found, refusal)) {
        set_error(error, refusal);
        return 1;
    }
    // Instructions never overlap once decoded, so both fit in len / 4.
    size_t next = 0;
    for (size_t i = 0; i < found.size(); ++i) {
        const g::Instruction& inst = found[i];
        list[i] = vicious_gfx10_found_t{inst.offset, next, static_cast<uint32_t>(inst.words.size()), inst.opcode,
                                        static_cast<uint8_t>(inst.encoding)};
        std::memcpy(words + next, inst.words.data(), 4 * inst.words.size());
        next += inst.words.size();
    }
    *count = found.size();
    return 0;
}

extern "C" int32_t vicious_shader_gfx10_control(const vicious_gfx10_view_t* chain, size_t chain_len, size_t code_len,
                                                uint32_t* kind, size_t* target, vicious_gfx10_error_t* error) {
    std::vector<g::View> before_views;
    for (size_t i = 1; i < chain_len; ++i) before_views.push_back(view(chain[i]));
    // Each entry is the one with the highest offset below the last, so the
    // first below `at` is the answer.
    g::Before before = [&](size_t at) -> const g::View* {
        for (const g::View& v : before_views) {
            if (v.offset < at) return &v;
        }
        return nullptr;
    };
    g::Flow flow;
    g::Refusal refusal;
    if (!g::control(view(chain[0]), code_len, before, flow, refusal)) {
        set_error(error, refusal);
        return 1;
    }
    *kind = static_cast<uint32_t>(flow.kind);
    *target = flow.target;
    return 0;
}

extern "C" void vicious_shader_gfx10_fields(const vicious_gfx10_view_t* inst, int32_t wave64,
                                            vicious_gfx10_fields_t* out) {
    *out = g::fields(view(*inst), wave64 != 0);
}

extern "C" size_t vicious_shader_gfx10_text(const vicious_gfx10_view_t* inst, int32_t wave64, char* out,
                                            size_t room) {
    return give(g::text(view(*inst), wave64 != 0), out, room);
}

extern "C" size_t vicious_shader_gfx10_operand_text(const vicious_gfx10_operand_t* op, char* out, size_t room) {
    return give(g::operand_text(*op), out, room);
}
