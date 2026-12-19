// Differential test of cpp/loader's decoding on Zydis (console_insn,
// relocate, replay) against the recorded answers for the title exe
// (cache\tests\loader\insn.txt):
//
// test_insn <insn.txt> <game-dir.txt>
//
// The exe is laid out as mapped (headers, sections, relocations applied).
//
//   C <rva> <n> <op> <next> <short>      classify at every byte of the code (switches off):
//                                        every place with an op or short, none left out
//   L <count> <hash>                     the places where a switch at 1 changes the answer
//   T <rva> <n> <op> <next> <short>      a place with its bytes cut to n
//   S <hex> <live> <op> <next> <short>   an encoding at 0x10000
//   Q <n>, n x M <rva> <len> <sites> <extra> <fields>, A <answer>   the search
//   F <start> <end|->                    a function's end
//   D <start> <end> <len> <rel|->        what a detour of the function displaces
#include "../home_path.h"
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "bridge/loader.h"
#include "loader/console_insn.h"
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

}  // namespace

int main(int argc, char** argv) {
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
    uint64_t live_count = 0, live_hash = 0;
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
        } else if (l[0] == 'L') {
            std::istringstream ss(l.substr(2));
            std::string h;
            ss >> live_count >> h;
            live_hash = std::stoull(h, nullptr, 16);
        }
    uint64_t my_count = 0, my_hash = 0xcbf29ce484222325ull;
    size_t found_c = 0;
    for (const auto& [start, end] : code)
        for (uint32_t off = start; off < end; ++off) {
            const size_t n = std::min<size_t>(end - off, 64);
            const uint64_t ip = uint64_t(base) + off;
            const console::Decoded d = console::classify(img + off, n, ip, false);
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
            const console::Decoded l = console::classify(img + off, n, ip, true);
            const bool same = l.op.kind == d.op.kind && l.next == d.next && l.short_ == d.short_ &&
                              op_text(l.op) == op_text(d.op);
            if (!same) {
                ++my_count;
                fnv(my_hash, hex64(off) + " " + decoded_text(l, ip) + "\n");            }
        }
    ++checked;
    if (my_count != live_count || my_hash != live_hash)
        fail("L: " + std::to_string(my_count) + " " + hex64(my_hash) + " (old: " + std::to_string(live_count) + " " +
             hex64(live_hash) + ")");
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
            const std::string mine = decoded_text(console::classify(img + off, t, ip, false), ip);
            ++checked;
            if (mine != rest.substr(1)) fail("T " + rva + " " + std::to_string(t) + ": " + mine + " (old: " + rest.substr(1) + ")");
        } else if (l[0] == 'S') {
            std::string h, rest;
            int live;
            ss >> h >> live;
            std::getline(ss, rest);
            std::vector<uint8_t> bytes;
            if (h != "-")
                for (size_t k = 0; k + 1 < h.size(); k += 2) bytes.push_back(uint8_t(std::stoul(h.substr(k, 2), nullptr, 16)));
            const std::string mine = decoded_text(console::classify(bytes.data(), bytes.size(), 0x10000, live != 0), 0x10000);
            ++checked;
            if (mine != rest.substr(1)) fail("S " + h + " " + std::to_string(live) + ": " + mine + " (old: " + rest.substr(1) + ")");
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

    std::printf("%zu checked, %d failures\n", checked, failures);
    return failures ? 1 : 0;
}
