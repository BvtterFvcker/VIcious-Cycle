// cpp/pe against the recorded answers for the same files: the game's
// exe and DLLs, system DLLs, a 32-bit DLL and a file
// that is no image (cache\tests\pe\inputs.txt). For each, NN.txt holds the
// whole file's dump ("= " lines), the result for it, for truncated copies
// ("t len") and for copies with one byte changed ("m offset value"). A
// result is "ok <FNV-1a 64 of the dump>", or the failure and its message.
// The files are the machine's own, so without the cache the test skips. A
// file of Windows itself (C:/Windows/...) whose image header no longer reads
// as recorded was replaced by a Windows update: it is left out, said so, and
// the others are still checked (at least one must be).
#include "bridge/pe.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

// A listed path may name the user's own folder as %USERPROFILE%.
std::string expanded(const std::string& p) {
    static const std::string KEY = "%USERPROFILE%";
    if (p.compare(0, KEY.size(), KEY) != 0) return p;
    char* home = nullptr;
    size_t n = 0;
    if (_dupenv_s(&home, &n, "USERPROFILE") != 0 || !home) return p;
    std::string out = std::string(home) + p.substr(KEY.size());
    std::free(home);
    return out;
}

int failures = 0;

void expect(bool ok, const std::string& what) {
    if (!ok) {
        if (failures < 30) std::printf("FAIL: %s\n", what.c_str());
        ++failures;
    }
}

std::string hexs(const std::string& s) {
    if (s.empty()) return "-";
    std::string out;
    char b[3];
    for (unsigned char c : s) {
        std::snprintf(b, sizeof b, "%02x", c);
        out += b;
    }
    return out;
}

std::string x(uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "%llx", (unsigned long long)v);
    return b;
}

struct Reader {
    const uint8_t* p;
    const uint8_t* end;
    template <typename T>
    T get() {
        T v{};
        if (p + sizeof(T) > end) throw 0;
        std::memcpy(&v, p, sizeof(T));
        p += sizeof(T);
        return v;
    }
    uint8_t u8() { return get<uint8_t>(); }
    uint16_t u16() { return get<uint16_t>(); }
    uint32_t u32() { return get<uint32_t>(); }
    uint64_t u64() { return get<uint64_t>(); }
    std::string str() {
        const uint32_t n = u32();
        if (p + n > end) throw 0;
        std::string s(reinterpret_cast<const char*>(p), n);
        p += n;
        return s;
    }
};

void modules(Reader& r, std::string& o, const char* tag, size_t& count) {
    const uint32_t n = r.u32();
    for (uint32_t m = 0; m < n; ++m) {
        o += std::string(tag) + " " + hexs(r.str()) + "\n";
        const uint32_t entries = r.u32();
        for (uint32_t e = 0; e < entries; ++e) {
            if (r.u8() == 0) {
                const uint16_t hint = r.u16();
                const std::string name = r.str();
                o += " n " + std::to_string(hint) + " " + hexs(name) + " " + x(r.u32()) + "\n";
            } else {
                const uint16_t ord = r.u16();
                o += " o " + std::to_string(ord) + " " + x(r.u32()) + "\n";
            }
            if (tag[0] == 'i') ++count;
        }
    }
}

struct Sec {
    uint32_t rva, vsize, foff, fsize;
};

std::string dump_image(Reader& r) {
    std::string o = "image";
    const uint16_t machine = r.u16(), chars = r.u16();
    const uint32_t ts = r.u32();
    const uint16_t subsystem = r.u16(), dllchars = r.u16();
    const uint64_t base = r.u64();
    const uint32_t soi = r.u32(), entry = r.u32();
    const uint64_t sr = r.u64(), sc = r.u64();
    for (uint64_t v : {uint64_t(machine), uint64_t(chars), uint64_t(ts), uint64_t(subsystem), uint64_t(dllchars), base,
                       uint64_t(soi), uint64_t(entry), sr, sc}) {
        o += " " + x(v);
    }
    o += "\n";
    std::vector<Sec> secs(r.u32());
    for (Sec& s : secs) {
        const std::string name = r.str();
        s = {r.u32(), r.u32(), r.u32(), r.u32()};
        const uint32_t c = r.u32();
        o += "section " + hexs(name) + " " + x(s.rva) + " " + x(s.vsize) + " " + x(s.foff) + " " + x(s.fsize) + " " +
             x(c) + "\n";
    }
    size_t imports = 0;
    modules(r, o, "import", imports);
    modules(r, o, "delay", imports);
    const uint32_t nexp = r.u32();
    for (uint32_t i = 0; i < nexp; ++i) {
        const uint8_t f = r.u8();
        const std::string name = f & 1 ? hexs(r.str()) : "~";
        const uint16_t ord = r.u16();
        const std::string rva = f & 2 ? x(r.u32()) : "~";
        const std::string fwd = f & 4 ? hexs(r.str()) : "~";
        o += "export " + name + " " + std::to_string(ord) + " " + rva + " " + fwd + "\n";
    }
    if (r.u8()) {
        const uint32_t dir = r.u32();
        const uint64_t cb = r.u64();
        const uint32_t n = r.u32();
        std::string list;
        for (uint32_t i = 0; i < n; ++i) list += (i ? "," : "") + x(r.u32());
        o += "tls " + x(dir) + " " + x(cb) + " " + (list.empty() ? "-" : list) + "\n";
    }
    const uint8_t reloc = r.u8(), exc = r.u8(), load = r.u8();
    o += "flags " + std::to_string(reloc) + " " + std::to_string(exc) + " " + std::to_string(load) + " " +
         std::to_string((chars & 0x2000) ? 1 : 0) + "\n";
    if (r.u8()) {
        const std::string path = r.str();
        uint8_t guid[16];
        for (uint8_t& g : guid) g = r.u8();
        const uint32_t age = r.u32();
        std::string g;
        for (uint8_t b : guid) {
            char t[3];
            std::snprintf(t, sizeof t, "%02x", b);
            g += t;
        }
        char key[41];
        const size_t n = vicious_pe_symbol_key(guid, age, key);
        o += "codeview " + hexs(path) + " " + g + " " + x(age) + " " + std::string(key, n) + "\n";
    }
    const char* sub = subsystem == 2    ? "windows-gui"
                      : subsystem == 3  ? "windows-cui"
                      : subsystem == 14 ? "xbox"
                      : subsystem == 17 ? "xbox-code-catalog"
                                        : "other";
    o += std::string("subsystem ") + sub + " imports " + std::to_string(imports) + "\n";
    std::vector<uint32_t> probes = {0, 1, 0x1000, entry, soi - 1, UINT32_MAX};
    for (const Sec& s : secs) {
        probes.insert(probes.end(), {s.rva, s.rva + s.vsize, s.rva + s.fsize - 1, s.rva + std::min(s.vsize, s.fsize)});
    }
    o += "map ";
    for (size_t i = 0; i < probes.size(); ++i) {
        uint32_t off;
        const bool ok = vicious_pe_rva_to_file_offset(secs.data(), secs.size(), sizeof(Sec), probes[i], &off);
        o += (i ? "," : "") + (ok ? x(off) : std::string("~"));
    }
    o += "\n";
    return o;
}

// The parse's result line; `dump` gets the dump when it succeeded.
std::string result(const std::vector<uint8_t>& data, size_t len, std::string* dump = nullptr) {
    const vicious_pe_blob_t blob = vicious_pe_image_parse(data.data(), len);
    Reader r{blob.data, blob.data + blob.len};
    std::string out;
    try {
        const uint8_t status = r.u8();
        if (status == VICIOUS_PE_OK) {
            const std::string d = dump_image(r);
            expect(r.p == r.end, "blob has bytes left over");
            uint64_t h = 0xCBF29CE484222325ull;
            for (unsigned char c : d) {
                h ^= c;
                h *= 0x100000001B3ull;
            }
            char b[24];
            std::snprintf(b, sizeof b, "%016llx", (unsigned long long)h);
            out = std::string("ok ") + b;
            if (dump) *dump = d;
        } else {
            out = std::string(status == VICIOUS_PE_UNSUPPORTED ? "unsupported " : "malformed ") + hexs(r.str());
        }
    } catch (int) {
        out = "blob ends early";
    }
    vicious_pe_free(blob);
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string dir = argv[1];
    std::ifstream list(dir + "/inputs.txt");
    if (!list) {
        std::printf("no fixtures in %s: skipped\n", dir.c_str());
        return 77;
    }
    std::string path;
    size_t n = 0, checks = 0, replaced = 0;
    while (std::getline(list, path)) {
        while (!path.empty() && (path.back() == '\r' || path.back() == ' ')) path.pop_back();
        if (path.empty()) continue;
        char name[16];
        std::snprintf(name, sizeof name, "/%02zu.txt", n++);
        std::ifstream file(expanded(path), std::ios::binary), fixture(dir + name);
        if (!file || !fixture) {
            std::printf("missing %s or its fixture: skipped\n", path.c_str());
            return 77;
        }
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        std::string lower = path;
        for (char& c : lower) c = char(tolower((unsigned char)c));
        // (import libraries among the recorded files: no reader for them)
        if (lower.size() > 4 && lower.compare(lower.size() - 4, 4, ".lib") == 0) continue;
        std::string expected_dump, line;
        std::vector<std::string> lines;
        while (std::getline(fixture, line)) lines.push_back(line);
        for (const auto& l : lines)
            if (l.rfind("= ", 0) == 0) expected_dump += l.substr(2) + "\n";
        if (path.rfind("C:/Windows/", 0) == 0) {
            std::string dump;
            result(data, data.size(), &dump);
            const auto first = [](const std::string& s) { return s.substr(0, s.find('\n')); };
            if (first(dump) != first(expected_dump)) {
                std::printf("replaced by a Windows update since it was recorded, left out: %s\n", path.c_str());
                ++replaced;
                continue;
            }
        }
        for (const auto& l : lines) {
            line = l;
            if (line.rfind("= ", 0) == 0) continue;
            std::istringstream in(line);
            std::string tag, want;
            in >> tag;
            ++checks;
            if (tag == "whole") {
                std::getline(in >> std::ws, want);
                std::string dump;
                const std::string got = result(data, data.size(), &dump);
                expect(got == want, path + " whole: " + got + " vs " + want);
                expect(dump == expected_dump, path + " dump differs");
            } else if (tag == "t") {
                std::string len;
                in >> len;
                std::getline(in >> std::ws, want);
                const size_t cut = std::stoull(len, nullptr, 16);
                const std::string got = result(data, cut);
                expect(got == want, path + " cut at " + len + ": " + got + " vs " + want);
            } else if (tag == "m") {
                std::string at, value;
                in >> at >> value;
                std::getline(in >> std::ws, want);
                const size_t i = std::stoull(at, nullptr, 16);
                const uint8_t old = data[i];
                data[i] = uint8_t(std::stoul(value, nullptr, 16));
                const std::string got = result(data, data.size());
                data[i] = old;
                expect(got == want, path + " byte " + at + "=" + value + ": " + got + " vs " + want);
            }
        }
    }
    std::printf("%zu files (%zu left out), %zu results, %d failures\n", n, replaced, checks, failures);
    return failures || replaced == n ? 1 : 0;
}
