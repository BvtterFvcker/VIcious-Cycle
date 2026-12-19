// cpp/shader against the recorded answers for the same inputs.
//
// gfx10 <gfx10.txt>: 24000 pieces of synthetic GFX10 code ("C" lines: single
// instructions of every encoding with listed and unlisted opcodes, literal,
// SDWA and DPP forms, short programs with branches, calls and far jumps,
// random dwords, cut-short code). For each, a FNV-1a 64 hash of everything
// the decoder answers through cpp/bridge/shader.h: the instructions found
// (or the refusal), each one's name, fields and text for both wave sizes,
// and its control flow.
#include "bridge/shader.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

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

void hash_error(Fnv& h, const vicious_gfx10_error_t& e) {
    h.u8(0xEE);
    h.u64(e.offset);
    h.bytes(e.reason, e.reason_len);
    h.u8(0);
}

uint64_t answer(const std::vector<uint8_t>& code) {
    Fnv h;
    size_t room = code.size() / 4;
    std::vector<vicious_gfx10_found_t> list(room + 1);
    std::vector<uint32_t> words(room + 1);
    size_t count = 0;
    vicious_gfx10_error_t error{};
    if (vicious_shader_gfx10_decode(code.data(), code.size(), list.data(), words.data(), &count, &error) != 0) {
        hash_error(h, error);
        return h.h;
    }
    std::vector<vicious_gfx10_view_t> views(count);
    for (size_t i = 0; i < count; ++i) {
        views[i] = vicious_gfx10_view_t{list[i].offset, words.data() + list[i].first_word, list[i].word_count,
                                        list[i].opcode, list[i].encoding};
    }
    h.u32(static_cast<uint32_t>(count));
    for (size_t i = 0; i < count; ++i) {
        const vicious_gfx10_view_t& v = views[i];
        h.u64(v.offset);
        h.u8(v.encoding);
        h.u16(v.opcode);
        h.u32(static_cast<uint32_t>(v.word_count));
        for (size_t k = 0; k < v.word_count; ++k) h.u32(v.words[k]);
        size_t len = 0;
        const char* name = vicious_shader_gfx10_name(v.encoding, v.opcode, &len);
        if (name) h.bytes(name, len);
        h.u8(0);
        for (int wave64 = 0; wave64 < 2; ++wave64) {
            vicious_gfx10_fields_t f;
            vicious_shader_gfx10_fields(&v, wave64, &f);
            hash_fields(h, f);
            char text[512];
            size_t n = vicious_shader_gfx10_text(&v, wave64, text, sizeof text);
            std::string s(text, n < sizeof text ? n : sizeof text);
            if (n > sizeof text) {
                s.resize(n);
                vicious_shader_gfx10_text(&v, wave64, s.data(), n);
            }
            h.bytes(s.data(), s.size());
            h.u8(0);
        }
        // The chain the caller hands over: each before the last, up to four.
        std::vector<vicious_gfx10_view_t> chain{v};
        size_t at = v.offset;
        for (int k = 0; k < 4; ++k) {
            const vicious_gfx10_view_t* prev = nullptr;
            for (size_t j = 0; j < count && views[j].offset < at; ++j) prev = &views[j];
            if (!prev) break;
            chain.push_back(*prev);
            at = prev->offset;
        }
        uint32_t kind = 0;
        size_t target = 0;
        if (vicious_shader_gfx10_control(chain.data(), chain.size(), code.size(), &kind, &target, &error) != 0) {
            hash_error(h, error);
        } else {
            h.u8(static_cast<uint8_t>(kind));
            h.u64(target);
        }
    }
    return h.h;
}

int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

int gfx10(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("gfx10: cannot read %s\n", path);
        return 1;
    }
    std::string line;
    size_t cases = 0, bad = 0;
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
        if (got != want) {
            if (bad < 10) std::printf("gfx10: case %zu differs (%s)\n", cases, code_hex.c_str());
            ++bad;
        }
    }
    std::printf("gfx10: %zu cases, %zu differ\n", cases, bad);
    return bad == 0 && cases > 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 3 && std::strcmp(argv[1], "gfx10") == 0) return gfx10(argv[2]);
    std::printf("usage: test_shader gfx10 <gfx10.txt>\n");
    return 2;
}
