// Differential test of cpp/loader's decoding on Zydis (console_insn,
// relocate, replay) against the recorded answers for the title exe
// (cache\tests\loader\insn.txt):
//
// test_insn <insn.txt> <game-dir.txt>
//
// The exe is laid out as mapped (headers, sections, relocations applied).
//
//   C <rva> <n> <op> <next> <short>      classify at every byte of the code:
//                                        every place with an op or short, none left out
//   L ...                                not read
//   T <rva> <n> <op> <next> <short>      a place with its bytes cut to n
//   S <hex> <live> <op> <next> <short>   an encoding at 0x10000 (those with 1: not read)
//   Q <n>, n x M <rva> <len> <sites> <extra> <fields>, A <answer>   the search
//   F <start> <end|->                    a function's end
//   D <start> <end> <len> <rel|->        what a detour of the function displaces
#include "../home_path.h"
#include <windows.h>

#include <intrin.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "bridge/loader.h"
#include "loader/console_insn.h"
#include "loader/decode.h"
#include "loader/relocate.h"

namespace {

using namespace vicious::loader;

int failures = 0;
size_t checked = 0;

void fail(const std::string& what) {
    if (++failures <= 30) std::printf("FAIL %s\n", what.c_str());
}

void fnv(uint64_t& h, const std::string& s) {
    for (unsigned char b : s) {
        h ^= b;
        h *= 0x100000001b3ull;
    }
}

std::string hex64(uint64_t v) {
    char b[32];
    std::snprintf(b, sizeof b, "%llx", (unsigned long long)v);
    return b;
}

std::string op_text(const console::Op& op) {
    using console::Kind;
    auto field = [](const console::Field& f) {
        return f.immediate ? "i" + std::to_string(f.len) + "," + std::to_string(f.index) : "r" + std::to_string(f.reg);
    };
    switch (op.kind) {
        case Kind::None: return "-";
        case Kind::Clzero: return op.addr32 ? "clzero32" : "clzero64";
        case Kind::ZeroLoop: return "loop:" + std::to_string(op.limit);
        case Kind::Rdpru: return "rdpru";
        case Kind::Rdpid: return "rdpid:" + std::to_string(op.reg);
        case Kind::Monitorx: return "monitorx";
        case Kind::Mwaitx: return "mwaitx";
        case Kind::Clwb: return std::string("clwb:") + (op.plain ? "1" : "0");
        case Kind::Extrq: return "extrq:" + std::to_string(op.dst) + ":" + field(op.field);
        case Kind::Insertq: return "insertq:" + std::to_string(op.dst) + ":" + std::to_string(op.src) + ":" + field(op.field);
        case Kind::Replaced: return "replaced";
    }
    return "?";
}

std::string decoded_text(const console::Decoded& d, uint64_t ip) {
    const std::string next = d.op.kind != console::Kind::None ? std::to_string(int64_t(d.next - ip)) : "-";
    return op_text(d.op) + " " + next + " " + (d.short_ ? "1" : "0");
}

uint16_t u16_at(const uint8_t* b, size_t at) { uint16_t v; std::memcpy(&v, b + at, 2); return v; }
uint32_t u32_at(const uint8_t* b, size_t at) { uint32_t v; std::memcpy(&v, b + at, 4); return v; }

// The exe laid out as mapped at a fresh allocation, its relocations applied.
uint8_t* map(const std::vector<uint8_t>& file, size_t& size) {
    const uint8_t* f = file.data();
    const size_t pe = u32_at(f, 0x3c), sections = u16_at(f, pe + 6), opt = pe + 24;
    uint64_t image_base;
    std::memcpy(&image_base, f + opt + 24, 8);
    size = u32_at(f, opt + 56);
    const size_t headers = u32_at(f, opt + 60);
    auto* img = static_cast<uint8_t*>(VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    std::memcpy(img, f, headers);
    const size_t first = opt + u16_at(f, pe + 20);
    for (size_t s = 0; s < sections; ++s) {
        const size_t at = first + 40 * s;
        const size_t va = u32_at(f, at + 12), raw = u32_at(f, at + 16), ptr = u32_at(f, at + 20);
        size_t n = raw;
        n = std::min(n, file.size() > ptr ? file.size() - ptr : 0);
        n = std::min(n, size > va ? size - va : 0);
        std::memcpy(img + va, f + ptr, n);
    }
    const uint64_t delta = uint64_t(uintptr_t(img)) - image_base;
    const size_t rel = u32_at(img, opt + 112 + 40), rsize = u32_at(img, opt + 112 + 44);
    size_t at = rel;
    while (at + 8 <= rel + rsize) {
        const size_t page = u32_at(img, at), block = u32_at(img, at + 4);
        if (block < 8) break;
        for (size_t e = at + 8; e < at + block; e += 2) {
            const uint16_t entry = u16_at(img, e);
            if (entry >> 12 == 10) {
                uint64_t v;
                std::memcpy(&v, img + page + (entry & 0xfff), 8);
                v += delta;
                std::memcpy(img + page + (entry & 0xfff), &v, 8);
            }
        }
        at += block;
    }
    return img;
}

std::vector<std::pair<uint32_t, uint32_t>> code_sections(const uint8_t* img) {
    const size_t pe = u32_at(img, 0x3c), sections = u16_at(img, pe + 6), first = pe + 24 + u16_at(img, pe + 20);
    std::vector<std::pair<uint32_t, uint32_t>> code;
    for (size_t s = 0; s < sections; ++s) {
        const size_t at = first + 40 * s;
        if (u32_at(img, at + 36) & 0x20000000) code.emplace_back(u32_at(img, at + 12), u32_at(img, at + 12) + u32_at(img, at + 8));
    }
    return code;
}

std::vector<uint32_t> list(const std::string& s, bool pairs, std::vector<uint32_t>& values) {
    std::vector<uint32_t> out;
    if (s == "-") return out;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, ',')) {
        if (pairs) {
            const size_t colon = item.find(':');
            out.push_back(uint32_t(std::stoul(item.substr(0, colon), nullptr, 16)));
            values.push_back(uint32_t(int32_t(std::stol(item.substr(colon + 1)))));
        } else {
            out.push_back(uint32_t(std::stoul(item, nullptr, 16)));
        }
    }
    return out;
}

// field_stub's code run against extrq() and insertq(): the result's quadwords,
// and that the registers it borrows come back. The wrapper takes the
// destination's value in xmm0 and the source's in xmm1, moves them to the
// registers the code names (6 to 15, saved around it) and gives xmm0 back.
void check_field_stubs() {
    auto* page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!page) return fail("no page for the field moves' code");
    using Fn = __m128i(__vectorcall*)(__m128i, __m128i, __m128i*);
    const uint64_t words[] = {0, ~0ull, 0x0123456789abcdefull, 0x8000000000000001ull, 0xfedcba9876543210ull};
    for (int dst = 6; dst < 16; ++dst)
        for (int src = 6; src < 16; ++src)
            for (int insert = 0; insert < 2; ++insert)
                for (uint32_t len : {1u, 5u, 8u, 13u, 31u, 32u, 63u, 64u})
                    for (uint32_t index : {0u, 1u, 7u, 32u, 51u, 63u}) {
                        console::Op op;
                        op.kind = insert ? console::Kind::Insertq : console::Kind::Extrq;
                        op.dst = dst, op.src = insert ? src : 0;
                        op.field = {true, uint8_t(len & 63), uint8_t(index), 0};
                        uint8_t body[console::kStubSlot];
                        size_t n = 0;
                        const uint64_t stub = uint64_t(uintptr_t(page)) + 1024;
                        std::vector<uint8_t> w;
                        auto sse = [&](uint8_t prefix, uint8_t opcode, int reg, int rm, uint8_t mode) {
                            w.push_back(prefix);
                            if (reg > 7 || rm > 7) w.push_back(uint8_t(0x40 | (reg > 7) << 2 | (rm > 7)));
                            for (int b : {0x0f, int(opcode), mode | (reg & 7) << 3 | (rm & 7)}) w.push_back(uint8_t(b));
                        };
                        auto stack = [&](uint8_t opcode, int reg, uint8_t at) {
                            sse(0xf3, opcode, reg, 4, 0x40);
                            w.push_back(0x24), w.push_back(at);
                        };
                        // sub rsp, 28h; the two registers saved; the values in.
                        for (int b : {0x48, 0x83, 0xec, 0x28}) w.push_back(uint8_t(b));
                        stack(0x7f, dst, 0), stack(0x7f, src, 16);
                        sse(0x66, 0x6f, src, 1, 0xc0), sse(0x66, 0x6f, dst, 0, 0xc0);
                        const size_t jump_at = w.size();
                        w.insert(w.end(), {0xe9, 0, 0, 0, 0});
                        const int32_t rel = int32_t(1024 - int64_t(w.size()));
                        std::memcpy(w.data() + jump_at + 1, &rel, 4);
                        const uint64_t after = uint64_t(uintptr_t(page)) + w.size();
                        // The scratch register's value (xmm0's then) out to [r8]; the result; the registers back.
                        for (int b : {0xf3, 0x41, 0x0f, 0x7f, 0x00}) w.push_back(uint8_t(b));
                        sse(0x66, 0x6f, 0, dst, 0xc0);
                        stack(0x6f, src, 16), stack(0x6f, dst, 0);
                        for (int b : {0x48, 0x83, 0xc4, 0x28, 0xc3}) w.push_back(uint8_t(b));
                        ++checked;
                        const bool fits = len + index <= 64;
                        if (console::field_stub(op, stub, after, body, n) != fits) {
                            fail("a field move's code taken or refused wrongly");
                            continue;
                        }
                        if (!fits) continue;
                        std::memcpy(page, w.data(), w.size());
                        std::memcpy(page + 1024, body, n);
                        FlushInstructionCache(GetCurrentProcess(), page, 4096);
                        const auto run = reinterpret_cast<Fn>(page);
                        for (uint64_t a : words)
                            for (uint64_t b : words) {
                                if (insert && src == dst && a != b) continue;
                                const __m128i d = _mm_set_epi64x(0x1111222233334444ll, int64_t(a));
                                const __m128i s = _mm_set_epi64x(0x5555666677778888ll, int64_t(b));
                                const __m128i given = src == dst ? s : d;
                                __m128i kept{};
                                const __m128i got = run(given, src == dst ? given : s, &kept);
                                const uint64_t was = uint64_t(_mm_cvtsi128_si64(given));
                                const uint64_t want = insert ? console::insertq(was, b, uint8_t(len & 63), uint8_t(index))
                                                             : console::extrq(was, uint8_t(len & 63), uint8_t(index));
                                if (uint64_t(_mm_cvtsi128_si64(got)) != want || _mm_extract_epi64(got, 1) != 0)
                                    fail("a field move's result " + hex64(uint64_t(_mm_cvtsi128_si64(got))) + " not " + hex64(want));
                                if (std::memcmp(&kept, &given, 16) != 0) fail("a field move's scratch register not given back");
                            }
                    }
    VirtualFree(page, 0, MEM_RELEASE);
}

// The title's two loops that zero memory by `clzero`, with plain stores in its
// place: what they zero, and the registers and flags they leave, against
// zero_loop_run.
void check_zeroing_loops() {
    auto* page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    auto* data = static_cast<uint8_t*>(VirtualAlloc(nullptr, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!page || !data) return fail("no pages for the zeroing loops");
    // clzero; add rax, 40h; cmp rax, r11; jb   and   mov rax, r10; add r10, 40h; clzero; cmp r10, r11; jb
    const std::vector<uint8_t> forms[] = {{0x0f, 0x01, 0xfc, 0x48, 0x83, 0xc0, 0x40, 0x4c, 0x39, 0xd8, 0x72, 0xf4},
                                          {0x4c, 0x89, 0xd0, 0x49, 0x83, 0xc2, 0x40, 0x0f, 0x01, 0xfc, 0x4d, 0x39, 0xda, 0x72, 0xf1}};
    for (const std::vector<uint8_t>& form : forms) {
        ++checked;
        if (console::zeroing_loop(form.data(), form.size()) != form.size()) return fail("a zeroing loop is not known");
        for (size_t i = 0; i < form.size(); ++i) {
            std::vector<uint8_t> other = form;
            other[i] ^= 0x10;
            if (console::zeroing_loop(other.data(), other.size()) == form.size()) {
                // (Another register for the end is the same loop.)
                const Insn cmp = decode(other.data() + form.size() - 5, 3, 0);
                if (i != form.size() - 3 && i != form.size() - 5) fail("another loop is taken, byte " + std::to_string(i));
                else if (cmp.mnemonic() != ZYDIS_MNEMONIC_CMP) fail("another loop is taken, its compare");
            }
        }
        // mov rax, rcx; mov r10, rcx; mov r11, rdx; the loop; behind it
        // mov [r8], rax; mov [r8+8], r10; mov [r8+16], rcx; pushfq; pop rax; mov [r8+24], rax; ret
        std::vector<uint8_t> w = {0x48, 0x89, 0xc8, 0x49, 0x89, 0xca, 0x49, 0x89, 0xd3};
        const uint64_t at = uint64_t(uintptr_t(page)) + w.size(), stub = uint64_t(uintptr_t(page)) + 1024;
        w.insert(w.end(), form.begin(), form.end());
        const uint8_t after[] = {0x49, 0x89, 0x00, 0x4d, 0x89, 0x50, 0x08, 0x49, 0x89, 0x48, 0x10, 0x9c, 0x58, 0x49, 0x89, 0x40, 0x18, 0xc3};
        w.insert(w.end(), std::begin(after), std::end(after));
        uint8_t code[console::kStubSlot];
        size_t n = 0;
        if (!console::zeroing_stub(form.data(), form.size(), at, stub, code, n)) return fail("a zeroing loop is not taken");
        if (console::zeroing_stub(form.data(), form.size(), at, at + (3ull << 30), code, n)) fail("a zeroing loop's code out of reach");
        console::zeroing_stub(form.data(), form.size(), at, stub, code, n);
        std::memcpy(page, w.data(), w.size());
        std::memcpy(page + 1024, code, n);
        uint8_t* j = page + (at - uint64_t(uintptr_t(page)));
        const int32_t rel = int32_t(int64_t(stub) - int64_t(at + 5));
        j[0] = 0xe9;
        std::memcpy(j + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), page, 4096);
        for (const uint64_t off : {0ull, 5ull, 63ull, 64ull})
            for (const uint64_t len : {0ull, 1ull, 64ull, 65ull, 640ull, 4000ull}) {
                ++checked;
                std::memset(data, 0xa5, 8192);
                const uint64_t from = uint64_t(uintptr_t(data)) + off, end = from + len;
                uint64_t out[4] = {};
                reinterpret_cast<void (*)(uint64_t, uint64_t, uint64_t*)>(page)(from, end, out);
                const console::Run run = console::zero_loop_run(from, end, ~0ull);
                const uint64_t rax = form.size() == 12 ? run.rax : run.rax - 64, p = form.size() == 12 ? from : run.rax;
                if (out[0] != rax || out[1] != p || out[2] != from) fail("a zeroing loop's registers");
                if ((out[3] & 0x8d5) != run.flags) fail("a zeroing loop's flags");
                const size_t first = size_t(off & ~63ull), bytes = size_t(run.iterations * 64);
                for (size_t k = 0; k < 8192; ++k)
                    if (data[k] != (k >= first && k < first + bytes ? 0 : 0xa5)) {
                        fail("a zeroing loop's bytes at " + std::to_string(k));
                        break;
                    }
            }
    }
    VirtualFree(page, 0, MEM_RELEASE);
    VirtualFree(data, 0, MEM_RELEASE);
}

// Every console instruction in the title's code is replaced when asked for on
// any processor: none of them is left where one was an instruction, and
// nothing else is written over. The image is changed: the last check.
void check_replaced(uint8_t* img, const std::map<uint32_t, std::string>& places) {
    for (const char* name : {"VICIOUS_PATCH_CLZERO", "VICIOUS_PATCH_WAITS", "VICIOUS_PATCH_FIELDS"})
        SetEnvironmentVariableA(name, "always");
    size_t size = 0;
    for (const auto& [start, end] : code_sections(img)) size = std::max<size_t>(size, end);
    const std::vector<uint8_t> was(img, img + size);
    vicious_loader_patches_start(uintptr_t(img));
    size_t written = 0, loops = 0, jumps = 0, waits = 0;
    for (size_t k = 0; k < size; ++k) written += img[k] != was[k];
    for (const auto& [rva, text] : places) {
        const bool loop = text.find(" loop:") != std::string::npos;
        const bool field = text.find("extrq") != std::string::npos || text.find("insertq") != std::string::npos;
        const bool wait = text.find("monitorx") != std::string::npos || text.find("mwaitx") != std::string::npos;
        loops += loop && img[rva] == 0xe9;
        jumps += field && img[rva] == 0xe9;
        waits += wait && (img[rva] == 0x0f && img[rva + 1] == 0x1f || img[rva] == 0xf3 && img[rva + 1] == 0x90);
    }
    ++checked;
    std::printf("replaced: %zu short loops, %zu field moves, %zu waits; %zu bytes written\n", loops, jumps, waits, written);
    if (loops != 6 || jumps != 19 || waits != 4) fail("not every console instruction is replaced");
    // Ten loops and nineteen moves of five bytes each, four waits of three.
    if (written > (10 + 19) * 5 + 4 * 3) fail("more is written than was to be replaced");
}

// The title's timed waits as this processor's own: the bytes decoded, and the
// wait's code run with the resting instruction itself taken out (a processor
// without WAITPKG cannot run it): RAX, RCX, RBX and the flags as the title's
// instructions leave them, the time it waits to, and where it goes on.
void check_own_waits() {
    auto* page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!page) return fail("no page for the waits' code");
    const uint8_t arm[console::kArmSeen] = {0x31, 0xc9, 0x31, 0xd2, 0x0f, 0x01, 0xfa, 0x48, 0x8b, 0x17};
    const uint8_t wait[console::kWaitSeen] = {0xb9, 2, 0, 0, 0, 0x31, 0xc0, 0x0f, 0x01, 0xfb, 0x48, 0x8b, 0x17};
    uint8_t armed[console::kArmLen], jmp[console::kJumpLen], code[console::kStubSlot];
    size_t n = 0;
    auto names = [](const uint8_t* p, size_t len, uint64_t ip) {
        std::vector<ZydisMnemonic> out;
        for (size_t at = 0; at < len;) {
            const Insn ins = decode(p + at, len - at, ip + at);
            if (!ins.ok()) return std::vector<ZydisMnemonic>{};
            out.push_back(ins.i.mnemonic);
            at += ins.i.length;
        }
        return out;
    };
    ++checked;
    if (!console::wait_arm(arm, armed)) return fail("the arming is not taken");
    if (names(armed, console::kArmLen, 0x1000) != std::vector{ZYDIS_MNEMONIC_UMONITOR, ZYDIS_MNEMONIC_XOR, ZYDIS_MNEMONIC_NOP})
        fail("the arming decodes to something else");
    const uint64_t at = uint64_t(uintptr_t(page)), stub = at + 1024;
    if (!console::wait_stub(wait, at, stub, jmp, code, n)) return fail("the wait is not taken");
    if (names(jmp, console::kJumpLen, at) != std::vector{ZYDIS_MNEMONIC_JMP}) fail("the wait's jump decodes to something else");
    if (names(code, n, stub) != std::vector{ZYDIS_MNEMONIC_RDTSC, ZYDIS_MNEMONIC_ADD, ZYDIS_MNEMONIC_ADC, ZYDIS_MNEMONIC_XOR,
                                            ZYDIS_MNEMONIC_UMWAIT, ZYDIS_MNEMONIC_MOV, ZYDIS_MNEMONIC_XOR, ZYDIS_MNEMONIC_JMP})
        fail("the wait's code decodes to something else");
    // Any byte of either that differs, and a stub out of reach: refused.
    for (size_t i = 0; i < console::kArmSeen; ++i) {
        uint8_t other[console::kArmSeen];
        std::memcpy(other, arm, sizeof other);
        other[i] ^= 1;
        if (console::wait_arm(other, armed)) fail("another arming is taken");
    }
    for (size_t i = 0; i < console::kWaitSeen; ++i) {
        uint8_t other[console::kWaitSeen], b[console::kStubSlot];
        std::memcpy(other, wait, sizeof other);
        other[i] ^= 1;
        size_t m = 0;
        if (console::wait_stub(other, at, stub, jmp, b, m)) fail("another wait is taken");
    }
    {
        uint8_t j[console::kJumpLen], b[console::kStubSlot];
        size_t m = 0;
        if (console::wait_stub(wait, at, at + (3ull << 30), j, b, m)) fail("a stub out of reach is taken");
    }
    // The code at the stub without the resting instruction (f2 0f ae f1); at the
    // wait's place the jump, and after it the store of what is
    // left: RAX, RCX, RBX, the flags, and the EDX:EAX the instruction would get.
    static const uint8_t rest[4] = {0xf2, 0x0f, 0xae, 0xf1};
    uint8_t* where = nullptr;
    for (size_t i = 0; i + 4 <= n; ++i)
        if (std::memcmp(code + i, rest, 4) == 0) where = code + i;
    if (!where) return fail("no resting instruction in the wait's code");
    // In its place: what it would wait until, kept in R10 and R11.
    std::vector<uint8_t> tail(where + 4, code + n - console::kJumpLen);
    std::vector<uint8_t> run(code, where);
    for (int b : {0x49, 0x89, 0xc2, 0x49, 0x89, 0xd3}) run.push_back(uint8_t(b));  // mov r10, rax; mov r11, rdx
    run.insert(run.end(), tail.begin(), tail.end());
    std::memcpy(page + 1024, run.data(), run.size());
    {
        uint8_t* j = page + 1024 + run.size();
        const int32_t rel = int32_t(int64_t(at + console::kWaitLen) - int64_t(uint64_t(uintptr_t(j)) + 5));
        j[0] = 0xe9;
        std::memcpy(j + 1, &rel, 4);
    }
    console::wait_stub(wait, at, stub, jmp, code, n);
    std::memcpy(page, jmp, console::kJumpLen);
    // After the wait: mov [r8], rax; mov [r8+8], rcx; mov [r8+16], rbx; mov [r8+24], r10; mov [r8+32], r11;
    // pushfq; pop rax; mov [r8+40], rax; mov rbx, r9; ret
    const uint8_t after[] = {0x49, 0x89, 0x00, 0x49, 0x89, 0x48, 0x08, 0x49, 0x89, 0x58, 0x10, 0x4d, 0x89, 0x50, 0x18,
                             0x4d, 0x89, 0x58, 0x20, 0x9c, 0x58, 0x49, 0x89, 0x40, 0x28, 0x4c, 0x89, 0xcb, 0xc3};
    std::memcpy(page + console::kWaitLen, after, sizeof after);
    // Before it: mov r9, rbx; mov rbx, rcx (the ticks); jmp to the wait.
    uint8_t* enter = page + 2048;
    const uint8_t head[] = {0x49, 0x89, 0xd9, 0x48, 0x89, 0xcb, 0xe9};
    std::memcpy(enter, head, sizeof head);
    const int32_t rel = int32_t(int64_t(at) - int64_t(uint64_t(uintptr_t(enter)) + sizeof head + 4));
    std::memcpy(enter + sizeof head, &rel, 4);
    FlushInstructionCache(GetCurrentProcess(), page, 4096);
    using Fn = void (*)(uint64_t, uint64_t, uint64_t*);
    for (const uint64_t ticks : {1ull, 2ull, 5000ull, 0x7fffffffull, 0xffffffffull}) {
        uint64_t out[6] = {};
        const uint64_t before = __rdtsc();
        reinterpret_cast<Fn>(enter)(ticks, 0, out);
        const uint64_t behind = __rdtsc();
        ++checked;
        const uint64_t until = (out[4] << 32) | uint32_t(out[3]);
        // ZF and PF set, CF, SF and OF clear: what `xor eax, eax` leaves.
        if (out[0] != 0 || out[1] != 2 || out[2] != ticks || (out[5] & 0x8c5) != 0x44 || until < before + ticks || until > behind + ticks)
            fail("the wait's code with " + std::to_string(ticks) + " ticks: rax " + hex64(out[0]) + " rcx " + hex64(out[1]) + " rbx " +
                 hex64(out[2]) + " flags " + hex64(out[5]) + " until " + hex64(until) + " from " + hex64(before));
    }
    VirtualFree(page, 0, MEM_RELEASE);
}

// Memory whose writes are held back (as the write watch holds back a block):
// what opens it at a write, and how often it did.
uint8_t* held_block = nullptr;
size_t held_len = 0, held_faults = 0;
bool held_opens = false;

LONG CALLBACK on_held(EXCEPTION_POINTERS* info) {
    const EXCEPTION_RECORD& r = *info->ExceptionRecord;
    if (r.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r.NumberParameters < 2 || r.ExceptionInformation[0] != 1)
        return EXCEPTION_CONTINUE_SEARCH;
    const uintptr_t at = r.ExceptionInformation[1], from = uintptr_t(held_block);
    if (at < from || at >= from + held_len) return EXCEPTION_CONTINUE_SEARCH;
    ++held_faults;
    DWORD old = 0;
    if (!held_opens || !VirtualProtect(held_block, held_len, PAGE_READWRITE, &old)) return EXCEPTION_CONTINUE_SEARCH;
    return EXCEPTION_CONTINUE_EXECUTION;
}

// A `clzero`, and the zeroing loop, at lines that are held back: done once the
// write's fault has opened them, and left to the processor (nothing changed)
// where nothing opens them.
void check_held_lines() {
    constexpr size_t kPageLen = 4096;
    auto* code = static_cast<uint8_t*>(VirtualAlloc(nullptr, kPageLen, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!code) return fail("no page for the held lines' code");
    uint8_t* data = nullptr;
    // `clzero` with a `ret` behind it; the loop, its limit in RCX.
    const uint8_t one[] = {0x0f, 0x01, 0xfc, 0xc3};
    const uint8_t loop[] = {0x0f, 0x01, 0xfc, 0x48, 0x83, 0xc0, 0x40, 0x48, 0x39, 0xc8, 0x72, 0xf4, 0xc3};
    std::memcpy(code, one, sizeof one);
    std::memcpy(code + 64, loop, sizeof loop);
    void* const handler = AddVectoredExceptionHandler(1, on_held);
    auto zeros = [&](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i)
            if (data[i] != 0) return false;
        return true;
    };
    auto kept = [&](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i)
            if (data[i] != 0xa5) return false;
        return true;
    };
    for (const bool opens : {true, false})
        for (const bool looped : {false, true}) {
            DWORD old = 0;
            // Memory of its own for each, never given back: a thread remembers
            // where it found memory writable.
            data = static_cast<uint8_t*>(VirtualAlloc(nullptr, 2 * kPageLen, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
            if (!data) return fail("no pages for the held lines");
            held_block = data + kPageLen, held_len = kPageLen;
            std::memset(data, 0xa5, 2 * kPageLen);
            VirtualProtect(held_block, held_len, PAGE_READONLY, &old);
            held_opens = opens, held_faults = 0;
            // The loop begins two lines before the held page and ends two
            // lines into it; the single one is the held page's second line.
            const size_t from = looped ? kPageLen - 128 : kPageLen + 64, to = looped ? kPageLen + 128 : kPageLen + 128;
            CONTEXT ctx{};
            ctx.Rip = DWORD64(uintptr_t(code)) + (looped ? 64 : 0);
            ctx.Rax = DWORD64(uintptr_t(data)) + from;
            ctx.Rcx = DWORD64(uintptr_t(data)) + to;
            const DWORD64 rip = ctx.Rip;
            const int32_t did = console::emulate(ctx);
            const std::string what = std::string(looped ? "the zeroing loop" : "a clzero") + (opens ? " at a held line" : " at a line nothing opens");
            ++checked;
            if (opens) {
                if (did != -1 || held_faults != 1) fail(what + ": not done, or not by one fault");
                if (!zeros(from, to) || !kept(0, from) || !kept(to, 2 * kPageLen)) fail(what + ": not the line's bytes");
                if (ctx.Rip != rip + (looped ? 12 : 3)) fail(what + ": Rip not past it");
                if (looped && ctx.Rax != ctx.Rcx) fail(what + ": the loop's address not at its limit");
            } else if (looped) {
                // The lines before it are done, and Rip stays at the `clzero`.
                if (did != -1 || ctx.Rip != rip || ctx.Rax != DWORD64(uintptr_t(data)) + kPageLen)
                    fail(what + ": not stopped at it");
                if (!zeros(from, kPageLen) || !kept(kPageLen, 2 * kPageLen)) fail(what + ": not the bytes before it");
            } else {
                if (did != 0 || ctx.Rip != rip) fail(what + ": taken as done");
                if (!kept(0, 2 * kPageLen)) fail(what + ": something written");
            }
        }
    RemoveVectoredExceptionHandler(handler);
    VirtualFree(code, 0, MEM_RELEASE);
}

}  // namespace

int main(int argc, char** argv) {
    check_field_stubs();
    check_zeroing_loops();
    check_held_lines();
    check_own_waits();
    if (argc < 3) {
        std::printf("usage: test_insn <insn.txt> <game-dir.txt>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    std::ifstream dir_file(argv[2]);
    std::string dir;
    if (!in || !dir_file || !std::getline(dir_file, dir)) {
        std::printf("SKIP: no %s (the recorded answers) or no game folder\n", argv[1]);
        return 77;
    }
    while (!dir.empty() && (dir.back() == '\r' || dir.back() == ' ')) dir.pop_back();
    dir = home_expanded(dir);
    std::ifstream exe(dir + "\\game_scarlett_master.exe", std::ios::binary);
    if (!exe) {
        std::printf("SKIP: no title exe in %s\n", dir.c_str());
        return 77;
    }
    const std::vector<uint8_t> file((std::istreambuf_iterator<char>(exe)), std::istreambuf_iterator<char>());
    size_t size = 0;
    uint8_t* img = map(file, size);
    const uintptr_t base = uintptr_t(img);
    const auto code = code_sections(img);

    std::map<uint32_t, std::string> c_lines;
    struct Query {
        std::vector<vicious_loader_moved> moved;
        std::vector<std::vector<uint32_t>> extra, fields;
    };
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) lines.push_back(line);

    // C and L: every byte of the code.
    for (const std::string& l : lines)
        if (l[0] == 'C') {
            std::istringstream ss(l.substr(2));
            std::string rva, rest;
            ss >> rva;
            std::getline(ss, rest);
            c_lines[uint32_t(std::stoul(rva, nullptr, 16))] = rest.substr(1);
        }
    size_t found_c = 0;
    for (const auto& [start, end] : code)
        for (uint32_t off = start; off < end; ++off) {
            const size_t n = std::min<size_t>(end - off, 64);
            const uint64_t ip = uint64_t(base) + off;
            const console::Decoded d = console::classify(img + off, n, ip);
            const auto it = c_lines.find(off);
            if (d.op.kind != console::Kind::None || d.short_) {
                const std::string mine = std::to_string(n) + " " + decoded_text(d, ip);
                ++checked;
                if (it == c_lines.end())
                    fail("C " + hex64(off) + ": " + mine + " (old: nothing)");
                else if (it->second != mine)
                    fail("C " + hex64(off) + ": " + mine + " (old: " + it->second + ")");
                else
                    ++found_c;
            } else if (it != c_lines.end()) {
                ++checked;
                fail("C " + hex64(off) + ": nothing (old: " + it->second + ")");
            }
        }
    std::printf("classify: %zu places matched of %zu\n", found_c, c_lines.size());

    std::vector<uint32_t> starts;
    std::vector<std::string> ends_old;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string& l = lines[i];
        std::istringstream ss(l.substr(std::min<size_t>(2, l.size())));
        if (l[0] == 'T') {
            std::string rva, rest;
            size_t t;
            ss >> rva >> t;
            std::getline(ss, rest);
            const uint32_t off = uint32_t(std::stoul(rva, nullptr, 16));
            const uint64_t ip = uint64_t(base) + off;
            const std::string mine = decoded_text(console::classify(img + off, t, ip), ip);
            ++checked;
            if (mine != rest.substr(1)) fail("T " + rva + " " + std::to_string(t) + ": " + mine + " (old: " + rest.substr(1) + ")");
        } else if (l[0] == 'S') {
            std::string h, rest;
            int live;
            ss >> h >> live;
            if (live != 0) continue;
            std::getline(ss, rest);
            std::vector<uint8_t> bytes;
            if (h != "-")
                for (size_t k = 0; k + 1 < h.size(); k += 2) bytes.push_back(uint8_t(std::stoul(h.substr(k, 2), nullptr, 16)));
            const std::string mine = decoded_text(console::classify(bytes.data(), bytes.size(), 0x10000), 0x10000);
            ++checked;
            if (mine != rest.substr(1)) fail("S " + h + ": " + mine + " (old: " + rest.substr(1) + ")");
        } else if (l[0] == 'Q') {
            size_t n;
            ss >> n;
            Query q;
            q.extra.resize(n);
            q.fields.resize(n);
            for (size_t k = 0; k < n; ++k) {
                std::istringstream m(lines[++i].substr(2));
                std::string rva, len, extra, fields;
                uint32_t sites;
                m >> rva >> len >> sites >> extra >> fields;
                q.extra[k] = list(extra, false, q.fields[k]);
                std::vector<uint32_t> values;
                const std::vector<uint32_t> at = list(fields, true, values);
                for (size_t j = 0; j < at.size(); ++j) {
                    q.fields[k].push_back(at[j]);
                    q.fields[k].push_back(values[j]);
                }
                const uint32_t r = uint32_t(std::stoul(rva, nullptr, 16)), ln = uint32_t(std::stoul(len, nullptr, 16));
                q.moved.push_back({r, ln, ln, sites, nullptr, 0, nullptr, 0});
            }
            for (size_t k = 0; k < n; ++k) {
                q.moved[k].extra = q.extra[k].data();
                q.moved[k].extra_count = q.extra[k].size();
                q.moved[k].fields = q.fields[k].data();
                q.moved[k].field_count = q.fields[k].size() / 2;
            }
            const std::string old = lines[++i].substr(2);
            relocate::Found found;
            vicious_loader_move_error e{};
            std::string mine;
            if (relocate::search(base, q.moved.data(), n, found, e)) {
                uint64_t h = 0xcbf29ce484222325ull;
                for (const auto& s : found.sites) fnv(h, hex64(s.field) + " " + std::to_string(s.range) + "\n");
                char b[64];
                std::snprintf(b, sizeof b, "%016llx", (unsigned long long)h);
                mine = "ok " + std::to_string(found.sites.size()) + " " + b + " " + hex64(found.lowest) + " " +
                       hex64(found.highest) + " " + std::to_string(found.code.size());
            } else {
                switch (e.kind) {
                    case VICIOUS_LOADER_MOVE_HEADERS: mine = "err headers"; break;
                    case VICIOUS_LOADER_MOVE_SITES:
                        mine = "err sites " + std::to_string(e.range) + " " + hex64(e.at) + " " + std::to_string(e.count) + " " +
                               std::to_string(e.expected);
                        break;
                    case VICIOUS_LOADER_MOVE_POINTER: mine = "err pointer " + hex64(e.at) + " " + std::to_string(e.range); break;
                    case VICIOUS_LOADER_MOVE_IMAGE_RELATIVE: mine = "err imagerel " + hex64(e.at) + " " + std::to_string(e.range); break;
                    case VICIOUS_LOADER_MOVE_EXTRA: mine = "err extra " + hex64(e.at) + " " + std::to_string(e.range); break;
                    default: mine = "err " + std::to_string(e.kind);
                }
            }
            ++checked;
            if (mine != old) fail("Q at line " + std::to_string(i + 1) + ": " + mine + " (old: " + old + ")");
        } else if (l[0] == 'F') {
            std::string s, e;
            ss >> s >> e;
            starts.push_back(uint32_t(std::stoul(s, nullptr, 16)));
            ends_old.push_back(e);
        } else if (l[0] == 'D') {
            std::string s, e, rel;
            size_t len;
            ss >> s >> e >> len >> rel;
            const uintptr_t target = base + std::stoul(s, nullptr, 16), end = base + std::stoul(e, nullptr, 16);
            uint8_t out[32];
            size_t relative[8], count = 0;
            const size_t mine = vicious_loader_displaced(target, end, out, relative, &count);
            std::string mine_rel;
            for (size_t k = 0; k < count; ++k) mine_rel += (k ? "," : "") + std::to_string(relative[k]);
            if (mine == 0 || mine_rel.empty()) mine_rel = "-";
            ++checked;
            if (mine != len || mine_rel != rel)
                fail("D " + s + ": " + std::to_string(mine) + " " + mine_rel + " (old: " + std::to_string(len) + " " + rel + ")");
        }
    }

    std::vector<uint32_t> ends(starts.size());
    std::vector<uint8_t> found(starts.size());
    vicious_loader_function_ends(base, starts.data(), starts.size(), ends.data(), found.data());
    for (size_t k = 0; k < starts.size(); ++k) {
        const std::string mine = found[k] ? hex64(ends[k]) : "-";
        ++checked;
        if (mine != ends_old[k]) fail("F " + hex64(starts[k]) + ": " + mine + " (old: " + ends_old[k] + ")");
    }

    check_replaced(img, c_lines);

    std::printf("%zu checked, %d failures\n", checked, failures);
    return failures ? 1 : 0;
}
