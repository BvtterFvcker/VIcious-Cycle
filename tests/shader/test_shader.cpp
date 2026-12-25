// cpp/shader against the recorded answers for the same inputs.
//
// gfx10 <gfx10.txt>: 24000 pieces of synthetic GFX10 code ("C" lines: single
// instructions of every encoding with listed and unlisted opcodes, literal,
// SDWA and DPP forms, short programs with branches, calls and far jumps,
// random dwords, cut-short code). For each, a FNV-1a 64 hash of everything
// the decoder answers (cpp/shader/gfx10/isa.h): the instructions found
// (or the refusal), each one's name, fields and text for both wave sizes,
// and its control flow.
//
// gfx10-show <gfx10.txt> <n>: the first n cases that differ, each with what
// the decoder answers in words (to judge a difference before recording).
// gfx10-record <gfx10.txt> <out>: the same cases with the present answers.
#include "shader/gfx10/isa.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace g = vicious::shader::gfx10;

struct Fnv {
    uint64_t h = 0xCBF29CE484222325ull;
    void bytes(const void* p, size_t n) {
        const uint8_t* b = static_cast<const uint8_t*>(p);
        for (size_t i = 0; i < n; ++i) {
            h ^= b[i];
            h *= 0x00000100000001B3ull;
        }
    }
    void u8(uint8_t v) { bytes(&v, 1); }
    void u16(uint16_t v) { bytes(&v, 2); }
    void u32(uint32_t v) { bytes(&v, 4); }
    void u64(uint64_t v) { bytes(&v, 8); }
    void op(const vicious_gfx10_operand_t& o) {
        u8(o.kind);
        u8(o.a);
        u8(o.b);
        u8(o.high);
        u32(o.value);
    }
};

void hash_fields(Fnv& h, const vicious_gfx10_fields_t& f) {
    h.u8(f.form);
    for (const vicious_gfx10_operand_t* o :
         {&f.dst, &f.carry, &f.data, &f.addr, &f.base, &f.rsrc, &f.soffset, &f.sampler, &f.saddr, &f.src, &f.attr}) {
        h.op(*o);
    }
    h.u32(f.list_len);
    for (uint32_t i = 0; i < f.list_len; ++i) h.op(f.list[i]);
    h.u8(f.has_imm);
    h.u16(f.imm);
    h.u32(static_cast<uint32_t>(f.offset));
    for (uint8_t b : {f.offset0, f.offset1, f.gds, f.offen, f.idxen, f.lds, f.tfe, f.has_format, f.format, f.dmask,
                      f.dim, f.unorm, f.r128, f.a16, f.d16, f.lwe, f.glc, f.slc, f.dlc, f.target, f.compr, f.done,
                      f.vm, f.neg, f.abs, f.neg_hi, f.opsel, f.opsel_hi, f.omod, f.clamp, f.has_sdwa, f.dst_sel,
                      f.dst_unused, f.src_sel[0], f.src_sel[1], f.sext, f.dpp}) {
        h.u8(b);
    }
    h.u16(f.dpp_ctrl);
    h.u8(f.row_mask);
    h.u8(f.bank_mask);
    h.u8(f.bound_ctrl);
    h.u8(f.fi);
    h.u32(f.dpp_sel);
}

void hash_error(Fnv& h, const g::Refusal& e) {
    h.u8(0xEE);
    h.u64(e.offset);
    h.bytes(e.reason, std::strlen(e.reason));
    h.u8(0);
}

uint64_t answer(const std::vector<uint8_t>& code) {
    Fnv h;
    std::vector<g::Instruction> list;
    g::Refusal error;
    if (!g::decode(code.data(), code.size(), list, error)) {
        hash_error(h, error);
        return h.h;
    }
    std::vector<g::View> views;
    for (const g::Instruction& inst : list) views.push_back(g::view_of(inst));
    h.u32(static_cast<uint32_t>(views.size()));
    const g::Before before = [&](size_t at) -> const g::View* {
        const g::View* last = nullptr;
        for (const g::View& v : views) {
            if (v.offset >= at) break;
            last = &v;
        }
        return last;
    };
    for (const g::View& v : views) {
        h.u64(v.offset);
        h.u8(static_cast<uint8_t>(v.encoding));
        h.u16(v.opcode);
        h.u32(static_cast<uint32_t>(v.count));
        for (size_t k = 0; k < v.count; ++k) h.u32(v.words[k]);
        const std::string_view name = g::opcode_name(v.encoding, v.opcode);
        h.bytes(name.data(), name.size());
        h.u8(0);
        for (const bool wave64 : {false, true}) {
            hash_fields(h, g::fields(v, wave64));
            const std::string s = g::text(v, wave64);
            h.bytes(s.data(), s.size());
            h.u8(0);
        }
        g::Flow flow;
        if (!g::control(v, code.size(), before, flow, error)) {
            hash_error(h, error);
        } else {
            h.u8(static_cast<uint8_t>(flow.kind));
            h.u64(flow.target);
        }
    }
    return h.h;
}

int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// What the decoder answers for `code`, in words.
void show(const std::vector<uint8_t>& code) {
    std::vector<g::Instruction> list;
    g::Refusal error;
    if (!g::decode(code.data(), code.size(), list, error)) {
        std::printf("  refused at %llu: %s\n", (unsigned long long)error.offset, error.reason);
        return;
    }
    for (const g::Instruction& inst : list)
        std::printf("  %04llx enc %u op %u: %s\n", (unsigned long long)inst.offset, unsigned(inst.encoding),
                    unsigned(inst.opcode), g::text(g::view_of(inst), false).c_str());
}

int gfx10(const char* path, size_t show_n = 0, const char* record = nullptr) {
    std::ifstream in(path);
    if (!in) {
        std::printf("gfx10: cannot read %s\n", path);
        return 1;
    }
    std::string line;
    size_t cases = 0, bad = 0;
    std::ofstream out;
    if (record) out.open(record, std::ios::binary);
    while (std::getline(in, line)) {
        // "C <code hex> <hash>"; the code may be empty.
        if (line.size() < 4 || line[0] != 'C' || line[1] != ' ') continue;
        size_t last = line.rfind(' ');
        std::string code_hex = line.substr(2, last - 2), want_hex = line.substr(last + 1);
        std::vector<uint8_t> code;
        for (size_t i = 0; i + 1 < code_hex.size(); i += 2) {
            code.push_back(static_cast<uint8_t>(hex(code_hex[i]) << 4 | hex(code_hex[i + 1])));
        }
        uint64_t want = std::stoull(want_hex, nullptr, 16);
        uint64_t got = answer(code);
        ++cases;
        if (record) {
            char h[24];
            std::snprintf(h, sizeof h, "%016llx", (unsigned long long)got);
            out << "C " << code_hex << ' ' << h << '\n';
        }
        if (got != want) {
            if (bad < 10 || bad < show_n) std::printf("gfx10: case %zu differs (%s)\n", cases, code_hex.c_str());
            if (bad < show_n) show(code);
            ++bad;
        }
    }
    std::printf("gfx10: %zu cases, %zu differ\n", cases, bad);
    return bad == 0 && cases > 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 3 && std::strcmp(argv[1], "gfx10") == 0) return gfx10(argv[2]);
    if (argc >= 4 && std::strcmp(argv[1], "gfx10-show") == 0) {
        gfx10(argv[2], size_t(std::strtoull(argv[3], nullptr, 10)));
        return 0;
    }
    if (argc >= 4 && std::strcmp(argv[1], "gfx10-record") == 0) {
        gfx10(argv[2], 0, argv[3]);
        return 0;
    }
    std::printf("usage: test_shader gfx10 <gfx10.txt>\n");
    return 2;
}
