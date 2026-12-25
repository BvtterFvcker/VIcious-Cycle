// cpp/simd against the recorded answers for the same inputs
// (every bit; a NaN only as a NaN, its payload aside)
// (made by the same generators): bytes.txt (scans and runs), floats.txt
// (the three float loops, plain and fused), switches.txt (every
// combination of the five switches on four processors), cpu.txt (this
// machine's extensions). Then every vector kernel against its plain one.
#include "bridge/simd.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void expect(bool ok, const std::string& what) {
    if (!ok) {
        if (failures < 30) std::printf("FAIL: %s\n", what.c_str());
        ++failures;
    }
}

struct Gen {
    uint64_t s;
    uint64_t next() {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    }
    float flt() {
        const uint64_t r = next();
        uint32_t bits;
        switch (r % 64) {
            case 0: bits = 0x7FC00000u | (uint32_t(next()) & 0x003FFFFFu); break;
            case 1: bits = 0x7F800000u; break;
            case 2: bits = 0xFF800000u; break;
            case 3: bits = 0x80000000u; break;
            case 4: bits = uint32_t(next()) & 0x807FFFFFu; break;
            case 5: bits = 0x7F7FFFFFu; break;
            default: {
                const uint64_t x = next();
                bits = (uint32_t(x) & 0x80000000u) | ((100u + uint32_t(x >> 32) % 55u) << 23) |
                       (uint32_t(x >> 8) & 0x007FFFFFu);
            }
        }
        float f;
        std::memcpy(&f, &bits, 4);
        return f;
    }
    std::vector<float> floats(size_t n) {
        std::vector<float> v(n);
        for (auto& x : v) x = flt();
        return v;
    }
};

void fnv(uint64_t& h, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        h ^= (v >> (8 * i)) & 0xFF;
        h *= 0x00000100000001B3ull;
    }
}

uint64_t hash(std::initializer_list<const std::vector<float>*> parts) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (auto* p : parts) {
        for (float x : *p) {
            uint32_t b;
            std::memcpy(&b, &x, 4);
            // Every NaN alike: which of two NaN inputs a multiply passes on
            // is the compiler's choice of operand order, not a different answer.
            fnv(h, x != x ? 0x7FC00000u : b);
        }
    }
    return h;
}

std::string hex(uint64_t v) {
    char b[17];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
    return b;
}

std::vector<std::vector<std::string>> lines(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    expect(bool(f), "cannot open " + path);
    std::vector<std::vector<std::string>> out;
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<std::string> fields;
        std::stringstream ss(line);
        std::string part;
        while (std::getline(ss, part, '\t')) fields.push_back(part);
        if (!line.empty() && line.back() == '\t') fields.push_back("");
        out.push_back(fields);
    }
    return out;
}

void bytes(const std::string& dir, int wide) {
    auto want = lines(dir + "/bytes.txt");
    expect(want.size() == 3000, "bytes.txt holds 3000 cases");
    Gen g{0x9E3779B97F4A7C15ull};
    for (uint64_t c = 0; c < 3000 && c < want.size(); ++c) {
        const size_t n = size_t(g.next() % 5000);
        std::vector<uint8_t> a(n);
        for (auto& x : a) x = uint8_t(g.next());
        std::vector<uint8_t> b = a;
        const uint64_t edits = g.next() % (1 + (c % 50) * 4);
        for (uint64_t e = 0; e < edits; ++e) {
            if (n == 0) break;
            const size_t at = size_t(g.next() % n);
            const size_t len = 1 + size_t(g.next() % 300);
            const uint8_t add = uint8_t(1 + g.next() % 255);
            for (size_t i = at; i < at + len && i < n; ++i) b[i] = uint8_t(b[i] + add);
        }
        uint64_t drop = g.next() % (uint64_t(n) + 1) % 64;
        if (drop > n) drop = n;
        const size_t cut = n - size_t(drop);
        const size_t off = size_t(g.next() % (uint64_t(cut) + 1));
        const size_t m = cut - off;
        const size_t cp = vicious_simd_common_prefix(a.data() + off, b.data() + off, m, wide);
        const size_t dp = vicious_simd_differing_prefix(a.data() + off, b.data() + off, m, wide);
        std::vector<size_t> runs(2 * (cut / 2 + 1));
        const size_t count = vicious_simd_changed_runs(b.data(), a.data(), cut, wide, runs.data());
        // The last run ends where the equal end begins.
        const size_t changed = count ? runs[2 * count - 2] + runs[2 * count - 1] : 0;
        expect(vicious_simd_common_suffix(a.data(), b.data(), cut, wide) == cut - changed,
               "bytes case " + std::to_string(c) + (wide ? " (vector)" : " (plain)") + ": common_suffix");
        uint64_t h = 0xCBF29CE484222325ull;
        for (size_t r = 0; r < 2 * count; ++r) fnv(h, runs[r]);
        const auto& w = want[c];
        const std::string got = std::to_string(cp) + " " + std::to_string(dp) + " " + std::to_string(count) + " " + hex(h);
        const std::string exp = w.size() == 5 ? w[1] + " " + w[2] + " " + w[3] + " " + w[4] : "?";
        expect(got == exp, "bytes case " + std::to_string(c) + (wide ? " (vector)" : " (plain)") + ": " + got + " want " + exp);
    }
}

void floats(const std::string& dir, bool fused_there) {
    auto want = lines(dir + "/floats.txt");
    expect(want.size() == 600, "floats.txt holds 600 cases");
    Gen g{0x2545F4914F6CDD1Dull};
    for (uint64_t c = 0; c < 600 && c < want.size(); ++c) {
        const size_t n = size_t(g.next() % 300);
        auto yr0 = g.floats(n), yi0 = g.floats(n), xr = g.floats(n), xi = g.floats(n), hr = g.floats(n), hi = g.floats(n);
        const auto& w = want[c];
        const std::string at = "floats case " + std::to_string(c);
        expect(w.size() == 6 && w[1] == std::to_string(n), at + ": length");
        if (w.size() != 6) continue;
        for (int kind = 0; kind < 2; ++kind) {
            const std::string k = kind ? " (vector)" : " (plain)";
            auto yr = yr0, yi = yi0;
            vicious_simd_complex_mac(yr.data(), yi.data(), xr.data(), xi.data(), hr.data(), hi.data(), n, kind);
            expect(hex(hash({&yr, &yi})) == w[2], at + k + ": complex_mac");
            auto ar = yr0, ai = yi0, br = xr, bi = xi;
            vicious_simd_butterflies(ar.data(), ai.data(), br.data(), bi.data(), hr.data(), hi.data(), n, kind);
            expect(hex(hash({&ar, &ai, &br, &bi})) == w[4], at + k + ": butterflies");
        }
        if (fused_there) {
            auto yr = yr0, yi = yi0;
            vicious_simd_complex_mac(yr.data(), yi.data(), xr.data(), xi.data(), hr.data(), hi.data(), n, 2);
            expect(hex(hash({&yr, &yi})) == w[3], at + ": complex_mac fused");
        }
        const float factor = g.flt();
        for (int kind = 0; kind < 2; ++kind) {
            std::vector<float> out(n);
            vicious_simd_scale(out.data(), xr.data(), factor, n, kind);
            expect(hex(hash({&out})) == w[5], at + (kind ? " (vector)" : " (plain)") + ": scale");
        }
    }
}

void switches(const std::string& dir) {
    auto want = lines(dir + "/switches.txt");
    expect(want.size() == 12800, "switches.txt holds 12800 combinations");
    const vicious_simd_cpu_t all{1, 1, 1, 1, 1, 1, 1};
    vicious_simd_cpu_t cpus[4] = {all, all, all, {}};
    cpus[1].fma = 0;
    cpus[2].avx2 = 0;
    cpus[2].fma = 0;
    const char* modes[] = {nullptr, "", "auto", "baseline", "avx2", " avx2 ", "AVX2", "avx512"};
    const char* toggles[] = {nullptr, "0", "1", "no", ""};
    const char* asks[] = {nullptr, "1", "0", "true"};
    const char* asked_names[] = {"Auto", "Baseline", "Avx2"};
    size_t row = 0;
    for (int ci = 0; ci < 4; ++ci)
        for (int mi = 0; mi < 8; ++mi)
            for (int ti = 0; ti < 5; ++ti)
                for (int ui = 0; ui < 5; ++ui)
                    for (int fi = 0; fi < 4; ++fi)
                        for (int vi = 0; vi < 4; ++vi, ++row) {
                            const char* values[5] = {modes[mi], toggles[ti], toggles[ui], asks[fi], asks[vi]};
                            size_t lens[5];
                            for (int i = 0; i < 5; ++i) lens[i] = values[i] ? std::strlen(values[i]) : 0;
                            vicious_simd_config_t c{};
                            const uint32_t refused = vicious_simd_read(&cpus[ci], values, lens, &c);
                            std::string r;
                            auto add = [&](const std::string& s) { r += (r.empty() ? "" : ",") + s; };
                            if (refused & VICIOUS_SIMD_REFUSED_UNKNOWN_MODE) {
                                std::string m = modes[mi];
                                const size_t a = m.find_first_not_of(' '), b = m.find_last_not_of(' ');
                                add("UnknownMode(\"" + m.substr(a, b - a + 1) + "\")");
                            }
                            if (refused & VICIOUS_SIMD_REFUSED_NO_AVX2) add("NoAvx2");
                            if (refused & VICIOUS_SIMD_REFUSED_NO_FMA) add("NoFma");
                            const std::string key = std::to_string(ci) + std::to_string(mi) + std::to_string(ti) +
                                                    std::to_string(ui) + std::to_string(fi) + std::to_string(vi);
                            const std::string got = key + "|" + asked_names[c.asked] + "|" + char('0' + c.vector) +
                                                    char('0' + c.memory) + char('0' + c.audio) + char('0' + c.fma) +
                                                    char('0' + c.verify) + "|" + r;
                            std::string exp = "?";
                            if (row < want.size() && want[row].size() >= 3) {
                                exp = want[row][0] + "|" + want[row][1] + "|" + want[row][2] + "|" +
                                      (want[row].size() > 3 ? want[row][3] : "");
                            }
                            expect(got == exp, "switches: " + got + " want " + exp);
                        }
}

std::string names(const vicious_simd_cpu_t& c) {
    std::string s;
    auto add = [&](bool on, const char* n) {
        if (on) s += (s.empty() ? "" : " ") + std::string(n);
    };
    add(c.avx, "avx");
    add(c.avx2, "avx2");
    add(c.fma, "fma");
    add(c.bmi1, "bmi1");
    add(c.bmi2, "bmi2");
    add(c.popcnt, "popcnt");
    add(c.erms, "erms");
    return s.empty() ? "none" : s;
}

// Every vector kernel against its plain one, at every length around the
// register's width, with a stretch of equal or different bytes ending at
// each position.
void wide_against_plain() {
    Gen g{12345};
    for (size_t n = 0; n < 300; ++n) {
        for (size_t end = 0; end <= n; end += (n < 40 ? 1 : 7)) {
            std::vector<uint8_t> a(n), b(n);
            for (size_t i = 0; i < n; ++i) a[i] = uint8_t(g.next());
            for (size_t i = 0; i < n; ++i) b[i] = i < end ? a[i] : uint8_t(a[i] + 1 + g.next() % 255);
            expect(vicious_simd_common_prefix(a.data(), b.data(), n, 1) == vicious_simd_common_prefix(a.data(), b.data(), n, 0),
                   "common_prefix n " + std::to_string(n) + " end " + std::to_string(end));
            for (size_t i = 0; i < n; ++i) b[i] = i < end ? uint8_t(a[i] + 1 + g.next() % 255) : a[i];
            expect(vicious_simd_differing_prefix(a.data(), b.data(), n, 1) ==
                       vicious_simd_differing_prefix(a.data(), b.data(), n, 0),
                   "differing_prefix n " + std::to_string(n) + " end " + std::to_string(end));
            // Equal from `end` on, the byte before it different.
            const size_t suffix = n - end;
            expect(vicious_simd_common_suffix(a.data(), b.data(), n, 0) == suffix,
                   "common_suffix (plain) n " + std::to_string(n) + " end " + std::to_string(end));
            expect(vicious_simd_common_suffix(a.data(), b.data(), n, 1) == suffix,
                   "common_suffix n " + std::to_string(n) + " end " + std::to_string(end));
        }
        auto y = g.floats(n), z = g.floats(n), p = g.floats(n), q = g.floats(n), r = g.floats(n), s = g.floats(n);
        auto y1 = y, z1 = z, y2 = y, z2 = z;
        vicious_simd_complex_mac(y1.data(), z1.data(), p.data(), q.data(), r.data(), s.data(), n, 0);
        vicious_simd_complex_mac(y2.data(), z2.data(), p.data(), q.data(), r.data(), s.data(), n, 1);
        expect(hash({&y1, &z1}) == hash({&y2, &z2}), "complex_mac n " + std::to_string(n));
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: test_simd <tests\\simd folder>\n");
        return 2;
    }
    const std::string dir = argv[1];
    vicious_simd_cpu_t cpu{};
    vicious_simd_cpu(&cpu);

    bytes(dir, 0);
    if (cpu.avx2) bytes(dir, 1);
    floats(dir, cpu.fma);
    switches(dir);
    if (cpu.avx2) wide_against_plain();

    auto want = lines(dir + "/cpu.txt");
    if (!want.empty()) {
        expect(names(cpu) == want[0][0], "this processor: " + names(cpu) + ", the fixture's machine: " + want[0][0]);
    }
    std::printf("processor: %s; %d failures\n", names(cpu).c_str(), failures);
    return failures == 0 ? 0 : 1;
}
