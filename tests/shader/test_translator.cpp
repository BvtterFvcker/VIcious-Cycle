// The translator's own checks: the no-vignette rules, the f16 narrowing's
// two forms against IEEE, the switches' parsing, the tile list allocation's
// rewrite, the rewrite of wave64 programs into two console lanes per host
// lane, and the routing of compact color exports and the 16-bit typed loads.
//
//   test_translator vignette | switches | halves | sample | exact | kinds | dof | tiles | twins | exports | every
//   test_translator record <created-shaders.bin> <record>
//   test_translator write <created-shaders.bin> <record>
//
// `every` (2^32 inputs, both roundings) is for a release build only.
// `record`: every container of the pipeline list's shader file translated,
// its DXIL's FNV-1a against the recorded one (a record
// line "C <n> <container> <passes> <translation>"); exits 77 without them.
// `write`: that record made from the translator as it is (cache\tests\shader\record.txt).
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <map>
#include <set>
#include <mutex>
#include <sstream>
#include <thread>
#include <optional>
#include <string>
#include <vector>

#include <windows.h>

#include "shader/dxbc/dxbc.h"
#include "shader/emit/by_hash.h"
#include "shader/emit/emit.h"
#include "shader/emit/env.h"
#include "shader/emit/f16native.h"
#include "shader/emit/front.h"
#include "shader/emit/interphigh.h"
#include "shader/emit/lower.h"
#include "shader/emit/sites.h"
#include "shader/emit/twin_form.h"
#include "shader/emit/validator.h"
#include "shader/gfx10/isa.h"
#include "shader/ir/ir.h"
#include "shader/native/native.h"
#include "shader/twin/bases.h"
#include "shader/twin/twin.h"
#include "shader/translator.h"

namespace {

namespace sh = vicious::shader;
int failures = 0;

#define CHECK(cond, ...)                                     \
    do {                                                     \
        if (!(cond)) {                                       \
            if (++failures <= 20) {                          \
                std::fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
                std::fprintf(stderr, __VA_ARGS__);           \
                std::fprintf(stderr, "\n");                  \
            }                                                \
        }                                                    \
    } while (0)

float f32(uint32_t b) {
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}
uint32_t bits(float f) {
    uint32_t b;
    std::memcpy(&b, &f, 4);
    return b;
}
uint32_t shr(uint32_t x, uint32_t s) { return x >> (s & 31); }
uint32_t shl(uint32_t x, uint32_t s) { return x << (s & 31); }

// The console's narrowing as the lowering emulates it.
uint32_t emulated(uint32_t x, bool rtz) {
    const uint32_t t = x >> 16, sign = t & 0x8000, a = x & 0x7FFFFFFF;
    const uint32_t rebased = a - 0x38000000u;
    uint32_t normal;
    if (rtz) {
        normal = rebased >> 13;
    } else {
        const uint32_t lsb = (rebased >> 13) & 1;
        normal = (rebased + 0xFFF + lsb) >> 13;
    }
    const uint32_t inf = 0x7C00, big = rtz ? 0x7BFF : 0x7C00;
    if (normal >= inf) normal = big;
    if (a == 0x7F800000) normal = inf;
    const uint32_t e = a >> 23;
    uint32_t s = 126u - e;
    if (s > 31) s = 31;
    uint32_t mant = (a & 0x7FFFFF) | 0x800000;
    if (e == 0) mant = 0;
    const uint32_t q = shr(mant, s);
    uint32_t den;
    if (rtz) {
        den = q;
    } else {
        const uint32_t s1 = s - 1;
        const uint32_t half = shr(mant, s1) & 1;
        const uint32_t below = shl(1, s1) - 1;
        const uint32_t rest = (mant & below) != 0;
        const uint32_t tie = rest | (q & 1);
        den = q + (half & tie);
    }
    uint32_t r = a < 0x38800000 ? den : normal;
    if (a > 0x7F800000) r = ((a >> 13) & 0x3FF) | 0x7E00;
    return r | sign;
}

// The short form the narrowing emits.
uint32_t short_form(uint32_t x, bool rtz, bool exact) {
    const uint32_t t = x >> 16, sign = t & 0x8000, a = x & 0x7FFFFFFF;
    const uint32_t rebased = a - 0x38000000u;
    uint32_t normal;
    if (exact || rtz) {
        normal = rebased >> 13;
    } else {
        const uint32_t lsb = (rebased >> 13) & 1;
        normal = (rebased + 0xFFF + lsb) >> 13;
    }
    const uint32_t inf = 0x7C00;
    const bool over = normal >= inf;
    if (rtz && !exact) {
        const uint32_t big = over ? 0x7BFF : normal;
        normal = a == 0x7F800000 ? inf : big;
    } else if (over) {
        normal = inf;
    }
    float f = f32(a + 0x0C000000u);
    if (!exact) f = rtz ? std::trunc(f) : std::nearbyint(f);
    // (to u32, saturating; the denormal range keeps f below 2^11)
    const uint32_t den = f != f ? 0 : f <= 0 ? 0 : f >= 4294967296.0f ? UINT32_MAX : uint32_t(f);
    uint32_t r = a < 0x38800000 ? den : normal;
    if (a > 0x7F800000) r = ((a >> 13) & 0x3FF) | 0x7E00;
    return r | sign;
}

// The f32 of half `h`, exactly, built in f64.
uint32_t widen(uint32_t h) {
    const uint32_t sign = (h & 0x8000) << 16, e = (h >> 10) & 0x1F, m = h & 0x3FF;
    if (e == 0x1F) return sign | 0x7F800000 | m << 13;
    const double v = e == 0 ? double(m) * std::ldexp(1.0, -24) : double(m + 1024) * std::ldexp(1.0, int(e) - 25);
    return bits(float(v)) | sign;
}

double round_even(double q) { return std::nearbyint(q); }

// The binary16 bits of a finite v >= 0, rounded once from v.
uint32_t ieee_magnitude(double v, bool rtz) {
    if (std::isinf(v)) return 0x7C00;
    const auto round = [&](double q) { return rtz ? std::trunc(q) : round_even(q); };
    if (v < std::ldexp(1.0, -14)) return uint32_t(round(v * std::ldexp(1.0, 24)));
    int e = int(std::floor(std::log2(v)));
    if (std::ldexp(1.0, e) > v) --e;
    uint32_t m = uint32_t(round(v / std::ldexp(1.0, e - 10)));
    if (m == 2048) {
        m = 1024;
        ++e;
    }
    if (e > 15) return rtz ? 0x7BFF : 0x7C00;
    return uint32_t(e + 15) << 10 | (m - 1024);
}

// IEEE binary16 of the f32 x, as the console narrows (denormals read as zero,
// NaNs keep the top of their payload, quieted).
uint32_t ieee(uint32_t x, bool rtz) {
    const uint32_t sign = (x >> 16) & 0x8000, a = x & 0x7FFFFFFF;
    if (a > 0x7F800000) return sign | 0x7E00 | ((a >> 13) & 0x3FF);
    if (a == 0x7F800000) return sign | 0x7C00;
    if (a < 0x800000) return sign;
    return sign | ieee_magnitude(double(f32(a)), rtz);
}

void vignette() {
    // Each no-vignette entry turns one `s_cmp_eq_u32 s11, 0` into
    // `s_cmp_eq_u32 0, 0`, a compare that always sets SCC, in a program no
    // code entry touches.
    const auto decode = [](uint32_t w) {
        const uint32_t words[2] = {w, 0xBF810000};
        std::vector<sh::gfx10::Instruction> out;
        sh::gfx10::Refusal refusal;
        const bool ok = sh::gfx10::decode(reinterpret_cast<const uint8_t*>(words), 8, out, refusal);
        CHECK(ok && !out.empty(), "decodes %08x", w);
        return ok && !out.empty() ? out[0] : sh::gfx10::Instruction{};
    };
    const auto title = decode(0xBF06800B);
    CHECK(sh::gfx10::opcode_name(title.encoding, title.opcode) == "s_cmp_eq_u32", "the title's compare");
    const auto& nv = sh::emit::by_hash::no_vignette_table();
    const auto& code = sh::emit::by_hash::code_table();
    for (size_t i = 0; i < nv.size(); ++i) {
        const auto& r = nv[i];
        CHECK(r.to - r.from == 4 && r.words.size() == 1, "entry %zu: one word", i);
        CHECK(r.from % 4 == 0, "entry %zu: aligned", i);
        CHECK(r.to <= r.len, "entry %zu: in the program", i);
        const auto ours = decode(r.words.empty() ? 0 : r.words[0]);
        CHECK(ours.encoding == title.encoding && ours.opcode == title.opcode, "entry %zu: the same compare", i);
        CHECK(!r.words.empty() && (r.words[0] & 0xFFFF) == 0x8080, "entry %zu: both operands the inline constant 0", i);
        for (const auto& c : code) CHECK(!(c.len == r.len && c.fnv == r.fnv), "entry %zu: a code entry's program", i);
        for (size_t j = 0; j < i; ++j) CHECK(!(nv[j].len == r.len && nv[j].fnv == r.fnv), "entry %zu: listed twice", i);
    }
    // (the names the summary gives them: 12)
    CHECK(nv.size() == 12, "%zu entries, 12 names", nv.size());
}

void switches() {
    using sh::emit::f16native::F16Native;
    using sh::emit::interphigh::InterpHigh;
    namespace f = sh::emit::f16native;
    namespace ih = sh::emit::interphigh;
    CHECK(f::parse(std::nullopt).first == F16Native::Off, "f16 unset");
    CHECK(f::parse(std::string("0")).first == F16Native::Off, "f16 0");
    CHECK(f::parse(std::string(" Report ")).first == F16Native::Report, "f16 report");
    CHECK(f::parse(std::string("1")).first == F16Native::Live, "f16 1");
    const auto [fm, fu] = f::parse(std::string("yes"));
    CHECK(fm == F16Native::Off && fu == std::optional<std::string>("yes"), "f16 yes");
    CHECK(ih::parse(std::nullopt).first == InterpHigh::Off, "interp unset");
    CHECK(ih::parse(std::string("0")).first == InterpHigh::Off, "interp 0");
    CHECK(ih::parse(std::string(" Report ")).first == InterpHigh::Report, "interp report");
    CHECK(ih::parse(std::string("1")).first == InterpHigh::Live, "interp 1");
    const auto [im, iu] = ih::parse(std::string("yes"));
    CHECK(im == InterpHigh::Off && iu == std::optional<std::string>("yes"), "interp yes");
}

// Every half, widened, narrows back to itself in every form.
void halves() {
    for (uint32_t h = 0; h <= 0xFFFF; ++h) {
        const uint32_t x = widen(h);
        const bool nan = (h & 0x7FFF) > 0x7C00;
        const uint32_t want = nan ? (h & 0x8000) | 0x7E00 | (h & 0x3FF) : h;
        for (const bool rtz : {false, true}) {
            CHECK(ieee(x, rtz) == want, "reference h=%04x rtz=%d", h, rtz);
            CHECK(emulated(x, rtz) == want, "emulation h=%04x rtz=%d", h, rtz);
            CHECK(short_form(x, rtz, false) == want, "short h=%04x rtz=%d", h, rtz);
            CHECK(short_form(x, rtz, true) == want, "short exact h=%04x rtz=%d", h, rtz);
        }
    }
}

// Every top 19 bits with the low 13 at the rounding edges and two
// pseudo-random values: the emulation is IEEE, the short form the emulation.
void sample() {
    static const uint32_t LOW[12] = {0, 1, 0x7FF, 0x800, 0x801, 0xFFE, 0xFFF, 0x1000, 0x1001, 0x17FF, 0x1800, 0x1FFF};
    uint32_t seed = 0x9E3779B9u;
    for (uint32_t hi = 0; hi < 1u << 19; ++hi) {
        seed = seed * 1664525u + 1013904223u;
        const uint32_t r = seed >> 19;
        uint32_t lows[14];
        std::memcpy(lows, LOW, sizeof LOW);
        lows[12] = r, lows[13] = r ^ 0x1555;
        for (const uint32_t lo : lows) {
            const uint32_t x = hi << 13 | lo;
            for (const bool rtz : {false, true}) {
                const uint32_t e = emulated(x, rtz);
                CHECK(e == ieee(x, rtz), "emulation vs IEEE x=%08x rtz=%d", x, rtz);
                CHECK(short_form(x, rtz, false) == e, "short vs emulation x=%08x rtz=%d", x, rtz);
            }
        }
    }
}

// The exact form equals the emulation on every NaN payload (sampled) and infinity.
void exact() {
    std::vector<uint32_t> ms;
    for (uint32_t m = 1; m < 0x800000; m += 7) ms.push_back(m);
    for (const uint32_t m : {0x400000u, 0x7FFFFFu, 0x1FFFu, 0x2000u}) ms.push_back(m);
    for (const uint32_t m : ms)
        for (const uint32_t s : {0u, 0x80000000u}) {
            const uint32_t x = s | 0x7F800000 | m;
            for (const bool rtz : {false, true})
                CHECK(short_form(x, rtz, true) == emulated(x, rtz), "x=%08x rtz=%d", x, rtz);
        }
    for (const uint32_t x : {0x7F800000u, 0xFF800000u})
        for (const bool rtz : {false, true}) CHECK(short_form(x, rtz, true) == emulated(x, rtz), "inf x=%08x", x);
}

// Per producing operation: f32 results made as the lowering makes them,
// narrowed by both forms; the IEEE half operation for sums, differences and
// products.
void kinds() {
    const auto f = [](uint32_t h) { return f32(widen(h)); };
    uint32_t seed = 0x12345678u;
    const auto next = [&] {
        seed = seed * 1664525u + 1013904223u;
        return seed >> 16;
    };
    for (int n = 0; n < 400000; ++n) {
        const uint32_t ha = next(), hb = next(), hc = next();
        const float a = f(ha), b = f(hb), c = f(hc);
        const bool nan_in = (ha & 0x7FFF) > 0x7C00 || (hb & 0x7FFF) > 0x7C00 || (hc & 0x7FFF) > 0x7C00;
        const std::pair<const char*, float> rounded[7] = {
            {"v_add_f16", a + b},       {"v_sub_f16", a - b},       {"v_mul_f16", a * b},
            {"v_fma_f16", std::fma(a, b, c)}, {"v_mad_f16", a * b + c}, {"v_rcp_f16", 1.0f / a},
            {"v_sqrt_f16", std::sqrt(std::fabs(a))}};
        for (const auto& [kind, r] : rounded) {
            const uint32_t x = bits(r);
            for (const bool rtz : {false, true})
                CHECK(short_form(x, rtz, false) == emulated(x, rtz), "%s x=%08x rtz=%d", kind, x, rtz);
            const std::string k = kind;
            if (!nan_in && (k == "v_add_f16" || k == "v_sub_f16" || k == "v_mul_f16")) {
                const double da = a, db = b;
                const double exact_v = k == "v_add_f16" ? da + db : k == "v_sub_f16" ? da - db : da * db;
                if (!std::isnan(exact_v)) {
                    const uint32_t s = std::signbit(exact_v) ? 0x8000 : 0;
                    const uint32_t want = s | ieee_magnitude(std::fabs(exact_v), false);
                    CHECK(short_form(x, false, false) == want, "%s IEEE x=%08x", kind, x);
                }
            }
        }
        // (max/min: the other operand when one is a NaN)
        const auto mx = [](float p, float q) { return std::fmax(p, q); };
        const auto mn = [](float p, float q) { return std::fmin(p, q); };
        const std::pair<const char*, float> exact_kinds[7] = {
            {"v_max_f16", mx(a, b)},           {"v_min_f16", mn(a, b)},
            {"v_med3_f16", mn(mx(a, b), mx(mn(a, b), c))},
            {"v_trunc_f16", std::trunc(a)},    {"v_floor_f16", std::floor(a)},
            {"v_ceil_f16", std::ceil(a)},      {"v_rndne_f16", std::nearbyint(a)}};
        for (const auto& [kind, r] : exact_kinds) {
            const uint32_t x = bits(r);
            for (const bool rtz : {false, true}) {
                const uint32_t e = emulated(x, rtz);
                CHECK(short_form(x, rtz, true) == e, "%s exact x=%08x rtz=%d", kind, x, rtz);
                CHECK(short_form(x, rtz, false) == e, "%s x=%08x rtz=%d", kind, x, rtz);
            }
        }
        const uint32_t any = next() << 16 | next();
        for (const bool rtz : {false, true})
            CHECK(short_form(any, rtz, false) == emulated(any, rtz), "any x=%08x rtz=%d", any, rtz);
    }
}

// Every f32 bit pattern, both roundings (a release build).
void every() {
    for (uint64_t x = 0; x <= UINT32_MAX; ++x)
        for (const bool rtz : {false, true})
            CHECK(short_form(uint32_t(x), rtz, false) == emulated(uint32_t(x), rtz), "x=%08x rtz=%d", uint32_t(x), rtz);
}


uint64_t fnv(const uint8_t* p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x00000100000001b3ull;
    return h;
}

// The settings a record is made and checked with, the same in every build:
// the ray sites' diagnostics counters and the picture fixes (emit/env.h)
// off, each set before the first translation reads it.
void record_settings() {
    sh::emit::sites::counting = false;
    for (const char* name : sh::emit::PICTURE_SWITCH_NAMES) SetEnvironmentVariableA(name, "0");
}

// The containers of the pipeline list's shader file: after "VICPSHD1",
// u32 length + bytes; the first of each.
std::vector<std::pair<size_t, size_t>> containers(const std::vector<uint8_t>& bytes) {
    std::vector<std::pair<size_t, size_t>> all;
    std::vector<uint64_t> seen;
    if (bytes.size() >= 8 && std::memcmp(bytes.data(), "VICPSHD1", 8) == 0) {
        size_t at = 8;
        while (at + 4 <= bytes.size()) {
            uint32_t len;
            std::memcpy(&len, &bytes[at], 4);
            if (at + 4 + len > bytes.size()) break;
            const uint64_t h = fnv(&bytes[at + 4], len);
            bool dup = false;
            for (const uint64_t s : seen) dup |= s == h;  // (once per file; fine)
            if (!dup) {
                seen.push_back(h);
                all.emplace_back(at + 4, len);
            }
            at += 4 + len;
        }
    }
    return all;
}

// One container translated: the FNV-1a of its DXIL, or for a refusal the
// FNV-1a of the error's text in the record's form.
struct Outcome {
    bool ok = false;
    bool panicked = false;
    std::string ours, error_hash;
    std::vector<uint8_t> dxil;
};

Outcome outcome(const uint8_t* c, size_t len) {
    Outcome o;
    try {
        const auto h = sh::emit::translate({c, len});
        char t[17];
        std::snprintf(t, sizeof t, "%016llx", (unsigned long long)fnv(h.dxil.data(), h.dxil.size()));
        o.ours = t;
        o.ok = true;
        o.dxil = h.dxil;
    } catch (const sh::ir::Error& e) {
        o.ours = "error: " + std::string(e.text);
        std::string text;
        const std::string what(e.text), at = std::to_string(e.offset);
        if (e.kind == 1) text = "Isa { offset: " + at + ", reason: \"" + what + "\" }";
        else if (e.kind == 2) text = "Unsupported { offset: " + at + ", what: \"" + what + "\" }";
        else if (e.kind == 4) text = "NotDxbc";
        else if (e.kind == 5) text = "Malformed(\"" + what + "\")";
        char eh[17];
        std::snprintf(eh, sizeof eh, "%016llx",
                      (unsigned long long)fnv(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
        o.error_hash = eh;
    } catch (const sh::ir::Panic& p) {
        o.ours = std::string("panic: ") + p.text;
        o.panicked = true;
    } catch (const std::exception& e) {
        o.ours = std::string("exception: ") + e.what();
    }
    return o;
}

std::optional<std::vector<uint8_t>> read_bytes(const char* path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// Every container run through `each(n, container, length)` on all cores,
// with a count every 100.
template <typename F>
void over_all(const std::vector<uint8_t>& bytes, const std::vector<std::pair<size_t, size_t>>& all, F each) {
    std::atomic<size_t> next{0};
    std::mutex say;
    const auto work = [&] {
        for (size_t n; (n = next++) < all.size();) {
            each(n, &bytes[all[n].first], all[n].second);
            if (n % 100 == 0) {
                std::lock_guard g(say);
                std::fprintf(stderr, "%zu / %zu\n", n, all.size());
            }
        }
    };
    std::vector<std::thread> workers(std::max(1u, std::thread::hardware_concurrency()));
    for (auto& w : workers) w = std::thread(work);
    for (auto& w : workers) w.join();
}

std::string key_of(const uint8_t* c, size_t len) {
    char key[17];
    std::snprintf(key, sizeof key, "%016llx", (unsigned long long)fnv(c, len));
    return key;
}

// Writes the record of the translator as it is: one line per container,
// "C <n> <container> - <translation>", the translation being the DXIL's
// FNV-1a, a refusal's text hash, "panic" or "refused".
int write_record(const char* shaders, const char* out_path) {
    record_settings();
    const auto bytes = read_bytes(shaders);
    if (!bytes) {
        std::fprintf(stderr, "write: no %s\n", shaders);
        return 2;
    }
    const auto all = containers(*bytes);
    std::vector<std::string> lines(all.size());
    over_all(*bytes, all, [&](size_t n, const uint8_t* c, size_t len) {
        const Outcome o = outcome(c, len);
        const std::string value = o.ok ? o.ours : o.panicked ? "panic" : o.error_hash.empty() ? "refused" : o.error_hash;
        lines[n] = "C " + std::to_string(n) + " " + key_of(c, len) + " - " + value;
    });
    std::ofstream out(out_path, std::ios::binary);
    for (const std::string& l : lines) out << l << '\n';
    if (!out) {
        std::fprintf(stderr, "write: %s not written\n", out_path);
        return 1;
    }
    std::printf("write: %zu containers recorded in %s\n", all.size(), out_path);
    return 0;
}

// The recorded translation of each container against ours.
int record(const char* shaders, const char* before) {
    record_settings();
    const auto bytes = read_bytes(shaders);
    std::ifstream rec(before);
    if (!bytes || !rec) {
        std::fprintf(stderr, "record: no %s or %s, skipped\n", shaders, before);
        return 77;
    }
    const auto all = containers(*bytes);
    std::vector<std::string> want(all.size());
    for (std::string line; std::getline(rec, line);) {
        std::istringstream l(line);
        std::string c, key, passes, translation;
        size_t n;
        if (l >> c >> n >> key >> passes >> translation && c == "C" && n < want.size()) want[n] = key + " " + translation;
    }
    std::atomic<size_t> same{0}, differ{0}, failed{0}, missing{0}, gained{0};
    std::mutex say;
    over_all(*bytes, all, [&](size_t n, const uint8_t* c, size_t len) {
        const std::string key = key_of(c, len);
        if (want[n].empty() || want[n].compare(0, 16, key) != 0) {
            ++missing;
            return;
        }
        const Outcome o = outcome(c, len);
        const std::string theirs = want[n].substr(17);
        if ((o.ok && o.ours == theirs) || (!o.ok && o.error_hash == theirs)) {
            ++same;  // the same translation, or the same refusal
        } else if (o.ok && theirs == "panic") {
            ++gained;  // the record holds a debug check's stop (a register read unset); ours translates
            std::lock_guard g(say);
            std::fprintf(stderr, "C %zu %s: record panic (a debug check of a register read unset), ours %s\n", n,
                         key.c_str(), o.ours.c_str());
        } else if (!o.ok && theirs.size() == 16 && theirs != "panic") {
            // (the record holds a translation, or an error whose text hashes differently)
            ++failed;
            std::lock_guard g(say);
            if (failed <= 20) std::fprintf(stderr, "C %zu %s: record %s, ours %s\n", n, key.c_str(), theirs.c_str(), o.ours.c_str());
        } else if (o.ok) {
            ++differ;
            std::lock_guard g(say);
            if (differ <= 20) std::fprintf(stderr, "C %zu %s: record %s, ours %s\n", n, key.c_str(), theirs.c_str(), o.ours.c_str());
        } else {
            ++same;  // both refused (the record's "panic", "refused" or an error; ours an error)
        }
    });
    std::printf("record: %zu containers: %zu the same, %zu translated differently, %zu refused by ours only, "
                "%zu translated where the record panicked, %zu not in the record\n",
                all.size(), size_t(same), size_t(differ), size_t(failed), size_t(gained), size_t(missing));
    // The wave64 folding's tally over the programs translated here.
    if (const auto folded = sh::emit::twin_summary()) std::printf("%s\n", folded->c_str());
    return differ || failed ? 1 : 0;
}

}  // namespace

// Depth of field off: the clamp of the circle of confusion becomes a move of
// 0 where its low bound is an s_mov'd -23.0, and nothing else changes.
void dof() {
    sh::native::NativeProgram p;
    p.stage = sh::native::HwStage::Ps;
    const uint32_t words[] = {
        0xbe85'03ff, 0xc1b8'0000,               // s_mov_b32 s5, -23.0
        0xd557'0001, 0x03fc'0b00, 0x41b8'0000,  // v_med3_f32 v1, v0, s5, 23.0
        0xbf81'0000,                            // s_endpgm
    };
    for (const uint32_t w : words)
        for (int b = 0; b < 4; ++b) p.code.push_back(uint8_t(w >> (8 * b)));
    const auto got = sh::emit::by_hash::dof_words(p);
    const std::vector<std::pair<size_t, uint32_t>> want = {{8, 0x7e02'0280}, {12, 0xbf80'0000}, {16, 0xbf80'0000}};
    CHECK(got == want, "dof words: %zu of 3", got.size());
    p.stage = sh::native::HwStage::Vs;
    CHECK(sh::emit::by_hash::dof_words(p).empty(), "dof words on a vertex program");
}

// The tile list allocation's rewrite (native::allocate_tiles_per_lane) on a
// program of two allocations as the console compiler makes them, and on four
// near misses, which it leaves as they are.
namespace tiles_program {

void push(std::vector<uint8_t>& out, std::initializer_list<uint32_t> words) {
    for (const uint32_t w : words)
        for (int b = 0; b < 4; ++b) out.push_back(uint8_t(w >> (8 * b)));
}

constexpr uint32_t S_WAITCNT_0 = 0x17Fu << 23 | 0x00Cu << 16;
constexpr uint32_t S_ENDPGM = 0x17Fu << 23 | 0x001u << 16;
// v_cmpx_ne_u32 s<src0>, v<vsrc1>
constexpr uint32_t cmpx_ne(uint32_t src0, uint32_t vsrc1) { return 0x3Eu << 25 | 0xD5u << 17 | vsrc1 << 9 | src0; }
constexpr uint32_t cbranch_execz(uint16_t dwords) { return 0x17Fu << 23 | 0x008u << 16 | dwords; }
// s_bcnt1_i32_b64 s<sdst>, exec
constexpr uint32_t bcnt1_exec(uint32_t sdst) { return 0x17Du << 23 | sdst << 16 | 0x010u << 8 | 126; }
// v_mov_b32 v<vdst>, s<sgpr>
constexpr uint32_t mov_sgpr(uint32_t vdst, uint32_t sgpr) { return 0x3Fu << 25 | vdst << 17 | 0x001u << 9 | sgpr; }
// buffer_atomic_add v<vdata>, v<vaddr>, s[rsrc:rsrc+3], 0 offen offset:<offset> glc
void atomic_add(std::vector<uint8_t>& out, uint32_t vdata, uint32_t vaddr, uint32_t rsrc, uint32_t offset) {
    push(out, {0x38u << 26 | 0x032u << 18 | 1u << 14 | 1u << 12 | (offset & 0xFFF),
               128u << 24 | (rsrc >> 2) << 16 | vdata << 8 | vaddr});
}
// a VOP3 of two sources (v_mbcnt_lo_u32_b32 0x365, v_mbcnt_hi_u32_b32 0x366)
void vop3(std::vector<uint8_t>& out, uint32_t opcode, uint32_t vdst, uint32_t src0, uint32_t src1) {
    push(out, {0x35u << 26 | opcode << 16 | vdst, src1 << 9 | src0});
}
constexpr uint32_t readfirstlane(uint32_t sdst, uint32_t vsrc) {
    return 0x3Fu << 25 | sdst << 17 | 0x002u << 9 | (256 + vsrc);
}
// v_add_nc_u32 v<vdst>, s<ssrc0>, v<vsrc1>
constexpr uint32_t add_nc(uint32_t vdst, uint32_t ssrc0, uint32_t vsrc1) {
    return 0x25u << 25 | vdst << 17 | vsrc1 << 9 | ssrc0;
}

struct Regs {
    uint32_t count, result, lo, base, hi, slot;
};
constexpr Regs FIRST{10, 4, 5, 11, 6, 7};
constexpr Regs SECOND{12, 14, 15, 13, 16, 17};

void allocation(std::vector<uint8_t>& out, uint32_t offset, const Regs& r, uint32_t rsrc = 8) {
    push(out, {cmpx_ne(2, 0), cbranch_execz(11), bcnt1_exec(r.count), S_WAITCNT_0, mov_sgpr(r.result, r.count)});
    atomic_add(out, r.result, 1, rsrc, offset);
    push(out, {S_WAITCNT_0});
    vop3(out, 0x365, r.lo, 126, 128);
    push(out, {readfirstlane(r.base, r.result)});
    vop3(out, 0x366, r.hi, 127, 256 + r.lo);
    push(out, {add_nc(r.slot, r.base, r.hi)});
}

std::vector<uint8_t> program(uint32_t second_offset, const Regs& first, uint32_t second_rsrc = 8) {
    std::vector<uint8_t> out;
    allocation(out, 0, first);
    allocation(out, second_offset, SECOND, second_rsrc);
    push(out, {S_ENDPGM});
    return out;
}

}  // namespace tiles_program

void tiles() {
    namespace tp = tiles_program;
    using sh::native::HwStage;
    std::vector<uint8_t> code = tp::program(32, tp::FIRST);
    CHECK(sh::native::allocate_tiles_per_lane(HwStage::Cs, true, code), "the two allocations rewritten");
    std::vector<sh::gfx10::Instruction> insts;
    sh::gfx10::Refusal refusal;
    CHECK(sh::gfx10::decode(code.data(), code.size(), insts, refusal), "the rewritten code decodes");
    const auto name = [](const sh::gfx10::Instruction& i) { return sh::gfx10::opcode_name(i.encoding, i.opcode); };
    for (const auto& i : insts) {
        const auto n = name(i);
        CHECK(!n.starts_with("v_cmpx_") && n != "s_bcnt1_i32_b64" && n != "v_mbcnt_lo_u32_b32" &&
                  n != "v_mbcnt_hi_u32_b32" && n != "v_readfirstlane_b32",
              "%.*s left at %zx", int(n.size()), n.data(), i.offset);
    }
    // s_mov_b32 s<sgpr>, <value> (an inline constant)
    const auto has_smov = [&](uint8_t sgpr, uint8_t value) {
        for (const auto& i : insts) {
            if (name(i) != "s_mov_b32") continue;
            const auto f = sh::gfx10::fields(sh::gfx10::view_of(i), true);
            if (f.dst.kind == VICIOUS_GFX10_OP_SCALAR && f.dst.a == sgpr && f.list_len == 1 &&
                f.list[0].kind == VICIOUS_GFX10_OP_CONST && f.list[0].a == 128 + value)
                return true;
        }
        return false;
    };
    // v_mov_b32 v<vgpr>, 0, or of v<from>
    const auto has_vmov = [&](uint8_t vgpr, int from) {
        for (const auto& i : insts) {
            if (name(i) != "v_mov_b32") continue;
            const auto f = sh::gfx10::fields(sh::gfx10::view_of(i), true);
            if (f.dst.kind != VICIOUS_GFX10_OP_VECTOR || f.dst.a != vgpr || f.list_len != 1) continue;
            if (from < 0 && f.list[0].kind == VICIOUS_GFX10_OP_CONST && f.list[0].a == 128) return true;
            if (from >= 0 && f.list[0].kind == VICIOUS_GFX10_OP_VECTOR && f.list[0].a == from) return true;
        }
        return false;
    };
    CHECK(has_smov(10, 1) && has_smov(12, 1), "each lane adds 1");
    CHECK(has_smov(11, 0) && has_smov(13, 0), "the bases are 0");
    CHECK(has_vmov(5, -1) && has_vmov(15, -1), "the low lane counts are 0");
    CHECK(has_vmov(6, 4) && has_vmov(16, 14), "each lane's place is its own atomic result");
    // Near misses, left as they are.
    const auto unchanged = [](std::vector<uint8_t> c, HwStage stage, bool wave64, const char* what) {
        const std::vector<uint8_t> before = c;
        CHECK(!sh::native::allocate_tiles_per_lane(stage, wave64, c) && c == before, "%s: left as it is", what);
    };
    unchanged(tp::program(32, tp::FIRST), HwStage::Ps, true, "a pixel program");
    unchanged(tp::program(32, tp::FIRST), HwStage::Cs, false, "a 32-lane program");
    unchanged(tp::program(16, tp::FIRST), HwStage::Cs, true, "offsets 0 and 16");
    unchanged(tp::program(32, tp::FIRST, 12), HwStage::Cs, true, "two buffers");
    tp::Regs clobbered = tp::FIRST;
    clobbered.lo = clobbered.result;
    unchanged(tp::program(32, clobbered), HwStage::Cs, true, "the result written before the lane's place is taken");
}

// The rewrite of a console wave64 compute program into two console lanes
// per host lane (shader/twin) on a small program: every vector instruction
// twice, the upper copy on the twin VGPRs (through the VGPR bases the code
// ends with) under the upper half's EXEC; an implicit VCC's upper copy names
// VCC's upper dword; the EXEC mask stays 64-bit, one dword per half; and a
// refusal where the rewrite does not cover an instruction.
namespace twins_program {

using sh::gfx10::Encoding;

uint32_t op(Encoding e, const char* name) {
    const auto o = sh::gfx10::opcode_of(e, name);
    CHECK(o.has_value(), "no opcode %s", name);
    return o.value_or(0);
}

// v<vdst> = <src0> (a 9-bit operand)
uint32_t vop1(const char* name, uint32_t vdst, uint32_t src0) {
    return 0x3Fu << 25 | vdst << 17 | op(Encoding::Vop1, name) << 9 | src0;
}
uint32_t vop2(const char* name, uint32_t vdst, uint32_t src0, uint32_t vsrc1) {
    return op(Encoding::Vop2, name) << 25 | vdst << 17 | vsrc1 << 9 | src0;
}
// a compare into VCC
uint32_t vopc(const char* name, uint32_t src0, uint32_t vsrc1) {
    return 0x3Eu << 25 | op(Encoding::Vopc, name) << 17 | vsrc1 << 9 | src0;
}
uint32_t sop1(const char* name, uint32_t sdst, uint32_t ssrc0) {
    return 0x17Du << 23 | sdst << 16 | op(Encoding::Sop1, name) << 8 | ssrc0;
}
uint32_t sop2(const char* name, uint32_t sdst, uint32_t ssrc0, uint32_t ssrc1) {
    return 0x2u << 30 | op(Encoding::Sop2, name) << 23 | sdst << 16 | ssrc1 << 8 | ssrc0;
}
constexpr uint32_t S_ENDPGM = 0x17Fu << 23 | 0x001u << 16;
constexpr uint32_t V0 = 256, ZERO = 128, ONE = 129, SIXTEEN = 144, VCC = 106, EXEC = 126;

// The program, with `extra` (whole instructions) after its first.
sh::native::NativeProgram program(std::initializer_list<uint32_t> extra = {}) {
    std::vector<uint32_t> words = {vop1("v_mov_b32", 1, V0)};
    words.insert(words.end(), extra.begin(), extra.end());
    for (const uint32_t w : {
             vopc("v_cmp_gt_u32", SIXTEEN, 0),                     // vcc = v0 < 16
             vop2("v_cndmask_b32", 2, ZERO, 1),                    // v2 = vcc ? v1 : 0
             sop1("s_and_saveexec_b64", 0, VCC),                   // s[0:1] = exec; exec &= vcc
             vop2("v_add_nc_u32", 3, ONE, 2),                      // v3 = v2 + 1
             0x36u << 26 | op(Encoding::Ds, "ds_write_b32") << 18,  // ds_write_b32 v1, v3
             3u << 8 | 1u,
             sop2("s_or_b64", EXEC, EXEC, 0),  // exec |= s[0:1]
             S_ENDPGM,
         })
        words.push_back(w);
    sh::native::NativeProgram p;
    p.stage = sh::native::HwStage::Cs;
    p.wave64 = true;
    p.vgprs = 4;
    sh::native::ComputeIo io;
    io.threads = {64, 1, 1};
    p.io = io;
    for (const uint32_t w : words)
        for (int b = 0; b < 4; ++b) p.code.push_back(uint8_t(w >> (8 * b)));
    return p;
}

}  // namespace twins_program

void twins() {
    namespace tw = twins_program;
    namespace g = sh::gfx10;
    using g::Encoding;
    // the opcodes the rewrite writes, by name and back
    for (const char* name : {"v_add_nc_u32", "v_cmp_gt_u32", "v_cndmask_b32", "v_readlane_b32", "v_mov_b32"}) {
        const auto o = g::opcode_of(Encoding::Vop3, name);
        CHECK(o && g::opcode_name(Encoding::Vop3, *o) == name, "VOP3 opcode of %s", name);
    }
    CHECK(!g::opcode_of(Encoding::Vop2, "no_such_opcode"), "an unknown name has no opcode");

    const sh::native::NativeProgram console = tw::program();
    sh::twin::Twinned t;
    try {
        t = sh::twin::rewrite(console);
    } catch (const sh::ir::Error& e) {
        CHECK(false, "rewrite refused at %zx: %.*s", e.offset, int(e.text.size()), e.text.data());
        return;
    }
    const sh::native::NativeProgram& p = t.program;
    const auto* io = std::get_if<sh::native::ComputeIo>(&p.io);
    CHECK(p.stage == sh::native::HwStage::Cs && !p.wave64, "a wave32 compute program");
    CHECK(p.vgprs == 2 * 4 + 2 && t.console_vgprs == 4, "twice the VGPRs and two: %u", unsigned(p.vgprs));
    CHECK(io && io->threads == (std::array<uint32_t, 3>{32, 1, 1}) && t.host_threads == 32,
          "half the threads in one dimension");
    CHECK(io && io->thread_id_vgprs() == 1, "one thread id VGPR");

    // The code: decoded from the start, its instructions' VGPR bases from its end.
    std::vector<g::Instruction> insts;
    g::Refusal refusal;
    CHECK(g::decode(p.code.data(), p.code.size(), insts, refusal), "the rewritten code decodes");
    const std::vector<sh::twin::Base> bases = sh::twin::vgpr_bases(p.code.data(), p.code.size());
    CHECK(!bases.empty(), "the code ends with VGPR bases");
    for (auto& i : insts)
        for (const auto& b : bases)
            if (b.offset == i.offset) {
                i.vgpr_base_dst = b.dst;
                i.vgpr_base_src = b.src;
            }
    const auto name = [](const g::Instruction& i) { return g::opcode_name(i.encoding, i.opcode); };
    const auto fields = [](const g::Instruction& i) { return g::fields(g::view_of(i), true); };
    const auto vector = [](const g::Operand& o, unsigned reg) {
        return o.kind == VICIOUS_GFX10_OP_VECTOR && o.a == reg;
    };
    const auto scalar = [](const g::Operand& o, unsigned code) {
        return o.kind == VICIOUS_GFX10_OP_SCALAR && o.a == code;
    };
    // Every vector instruction twice: v3 and its twin v7, written and stored.
    int adds = 0, lower_add = 0, upper_add = 0, lower_write = 0, upper_write = 0;
    for (const auto& i : insts) {
        const auto f = fields(i);
        if (name(i) == "v_add_nc_u32") {
            ++adds;
            lower_add += vector(f.dst, 3) && f.list_len == 2 && vector(f.list[1], 2);
            upper_add += vector(f.dst, 7) && f.list_len == 2 && vector(f.list[1], 6);
        }
        if (name(i) == "ds_write_b32") {
            lower_write += vector(f.addr, 1) && f.list_len == 1 && vector(f.list[0], 3);
            upper_write += vector(f.addr, 5) && f.list_len == 1 && vector(f.list[0], 7);
        }
    }
    CHECK(adds == 2 && lower_add == 1 && upper_add == 1, "the add on v3 and on its twin v7: %d %d %d", adds,
          lower_add, upper_add);
    CHECK(lower_write == 1 && upper_write == 1, "the LDS write from both halves: %d %d", lower_write, upper_write);
    // The upper copies of the implicit VCC: VOP3 forms naming vcc_hi.
    bool compare_hi = false, select_hi = false, saveexec_left = false;
    std::vector<unsigned> exec_from;
    int and_lo = 0, and_hi = 0;
    for (const auto& i : insts) {
        const auto f = fields(i);
        const auto n = name(i);
        if (i.encoding == Encoding::Vop3 && n == "v_cmp_gt_u32" && scalar(f.dst, 107)) compare_hi = true;
        if (i.encoding == Encoding::Vop3 && n == "v_cndmask_b32" && vector(f.dst, 6) && f.list_len == 3 &&
            scalar(f.list[2], 107))
            select_hi = true;
        saveexec_left |= n.ends_with("saveexec_b64");
        // EXEC set from each dword of the console's EXEC
        if (n == "s_mov_b32" && scalar(f.dst, 126) && f.list_len == 1 && f.list[0].kind == VICIOUS_GFX10_OP_SCALAR)
            exec_from.push_back(f.list[0].a);
        // the saveexec's AND, one dword of VCC each
        if (n == "s_and_b32" && f.list_len == 2) {
            and_lo += scalar(f.list[0], 106);
            and_hi += scalar(f.list[0], 107);
        }
    }
    CHECK(compare_hi, "the compare's upper copy writes vcc_hi");
    CHECK(select_hi, "the select's upper copy reads vcc_hi");
    CHECK(!saveexec_left && and_lo == 1 && and_hi == 1, "the 64-bit EXEC operation in dwords: %d %d", and_lo, and_hi);
    bool both_halves = false;
    for (const unsigned e : exec_from)
        for (const unsigned e1 : exec_from) both_halves |= e % 2 == 0 && e1 == e + 1;
    CHECK(both_halves, "EXEC from E.lo, then from E.hi");

    // The IR takes the bases: the twins are registers of their own.
    sh::ir::Program built;
    sh::ir::Error error;
    CHECK(sh::ir::build(p.code.data(), p.code.size(), false, p.vgprs, built, error), "the IR builds: %.*s",
          int(error.text.size()), error.text.data());
    bool twin_written = false, ids_written = false;
    for (const auto& b : built.blocks)
        for (const auto& i : b.insts)
            for (const auto& w : i.writes) {
                twin_written |= w.first == sh::ir::V(7);
                ids_written |= w.first == sh::ir::V(9);
            }
    CHECK(twin_written && ids_written, "v7 (the twin of v3) and v9 (the upper flat id) written");

    // Refusals: an interpolation, and a wave32 program.
    const uint32_t interp = 0x32u << 26 | 1u << 18 | tw::op(Encoding::Vintrp, "v_interp_mov_f32") << 16;
    try {
        sh::twin::rewrite(tw::program({interp}));
        CHECK(false, "an interpolation rewritten");
    } catch (const sh::ir::Error& e) {
        CHECK(e.kind == 2 && e.offset == 4 && e.text == "an interpolation or export", "the interpolation refused: %.*s",
              int(e.text.size()), e.text.data());
    }
    sh::native::NativeProgram wave32 = console;
    wave32.wave64 = false;
    try {
        sh::twin::rewrite(wave32);
        CHECK(false, "a wave32 program rewritten");
    } catch (const sh::ir::Error& e) {
        CHECK(e.text == "not a wave64 compute program", "the wave32 program refused: %.*s", int(e.text.size()),
              e.text.data());
    }
}

// A pixel program's color export slots routed to its outputs (color_outputs):
// densely numbered exports over the targets CB_SHADER_MASK enables go to the
// target each stands for; a program whose exports fit either numbering
// keeps the direct one. And the 16-bit typed loads' names and formats as
// the buffer lowering reads them (two channels a register, low half first,
// an integer format's low 16 bits, any other's value as a half).
void exports() {
    namespace emit = sh::emit;
    using Routes = std::array<std::optional<size_t>, 8>;
    const auto routes = [](const std::vector<uint32_t>& rows, uint32_t mask, const std::vector<uint8_t>& slots) {
        sh::native::PsIo ps;
        ps.cb_shader_mask = mask;
        const sh::native::StageIo io = ps;
        // A non-color element first, so an element's number is never its row.
        const auto output = [](uint8_t kind, std::optional<uint32_t> row) {
            emit::SigElement e;
            e.index = row.value_or(0);
            e.kind = kind;
            e.comp = 9;
            e.row = row;
            e.cols = 4;
            return e;
        };
        std::vector<emit::SigElement> outputs = {output(17, std::nullopt)};
        for (const uint32_t r : rows) outputs.push_back(output(16, r));
        std::vector<sh::io::Export> exports;
        const auto target = [](sh::io::TargetKind kind, uint8_t n) {
            sh::io::Export e;
            e.target.kind = kind;
            e.target.n = n;
            return e;
        };
        for (const uint8_t n : slots) exports.push_back(target(sh::io::TargetKind::Color, n));
        exports.push_back(target(sh::io::TargetKind::Depth, 0));
        exports.push_back(target(sh::io::TargetKind::Null, 0));
        return emit::color_outputs(io, outputs, exports);
    };
    for (uint32_t mask = 0; mask < 256; ++mask) {
        // The signature's and the exports' order reversed: only the slot's
        // number and the target's row decide.
        std::vector<uint32_t> rows;
        for (uint32_t r = 8; r-- > 0;)
            if (mask & (1u << r)) rows.push_back(r);
        uint32_t channels = 0;
        for (const uint32_t r : rows) channels |= 0x5u << (4 * r);
        const size_t count = rows.size();
        std::vector<uint8_t> dense, direct;
        for (size_t n = count; n-- > 0;) dense.push_back(uint8_t(n));
        for (const uint32_t r : rows) direct.push_back(uint8_t(r));
        const Routes compact_routes = routes(rows, channels, dense);
        const Routes direct_routes = routes(rows, channels, direct);
        for (size_t n = 0; n < count; ++n) {
            const uint32_t row = rows[count - 1 - n];
            CHECK(compact_routes[n] == std::optional<size_t>{count - n}, "compact mask %#x slot %zu", mask, n);
            CHECK(direct_routes[row] == std::optional<size_t>{count - n}, "direct mask %#x row %u", mask, row);
        }
    }
    // Exports that fit either numbering keep the direct one.
    const Routes rows_0_2_4 = {1, std::nullopt, 2, std::nullopt, 3, std::nullopt, std::nullopt, std::nullopt};
    const Routes part = routes({0, 2, 4}, 0xf0f0f, {0, 2});
    CHECK(part == rows_0_2_4, "a part of the enabled targets exported");
    const Routes unbacked = routes({0, 2, 4}, 0xf000f0f, {0, 1, 2});
    CHECK(unbacked == rows_0_2_4, "a target enabled without an output");
    // A dual-source pixel program: two outputs for one blended target.
    const Routes dual = routes({0, 1}, 0xf, {0, 1});
    CHECK(dual[0] == std::optional<size_t>{1} && dual[1] == std::optional<size_t>{2}, "dual source");
    // Repeated exports, and declared rows the mask leaves out.
    const Routes repeated = routes({0, 1, 2, 3, 4}, 0xf0f0f, {2, 0, 1, 2});
    CHECK(repeated[0] == std::optional<size_t>{1} && repeated[1] == std::optional<size_t>{3} &&
              repeated[2] == std::optional<size_t>{5},
          "repeated exports");
    // No pixel program: no compact numbering.
    sh::native::StageIo vs = sh::native::VsIo{};
    std::vector<emit::SigElement> none;
    CHECK(emit::color_outputs(vs, none, {}) == Routes{}, "a vertex program");

    // The 16-bit typed loads: four names in the typed buffer encoding, each
    // the 32-bit name with _d16, taken as 16-bit by their prefix and infix.
    for (const char* name : {"tbuffer_load_format_d16_x", "tbuffer_load_format_d16_xy", "tbuffer_load_format_d16_xyz",
                             "tbuffer_load_format_d16_xyzw"}) {
        const std::string n = name;
        CHECK(sh::gfx10::opcode_of(sh::gfx10::Encoding::Mtbuf, n).has_value(), "no opcode %s", name);
        CHECK(n.starts_with("tbuffer_") && n.find("_format_d16_") != std::string::npos, "%s not 16-bit", name);
    }
    // Their formats: 16-bit UINT (11) and SINT (12) keep the low 16 bits,
    // 16-bit FLOAT (13) and UNORM (7) are written as halves.
    const auto numeric = [](uint8_t f) { return emit::buffer_format(f).value_or(std::pair{std::vector<uint32_t>{}, emit::Numeric::Float}); };
    CHECK(numeric(11).second == emit::Numeric::Uint && numeric(11).first == std::vector<uint32_t>{16}, "format 11");
    CHECK(numeric(12).second == emit::Numeric::Sint, "format 12");
    CHECK(numeric(13).second == emit::Numeric::Float && numeric(7).second == emit::Numeric::Unorm, "formats 13, 7");
    // The switches are the translator's: in its cache key and said at start.
    for (const char* name :
         {"VICIOUS_COMPACT_COLOR_EXPORTS", "VICIOUS_BOUNDED_SCALAR_READS", "VICIOUS_TBUFFER_D16", "VICIOUS_WATER_RESOLVE_FULL"}) {
        bool keyed = false, said = false;
        for (const std::string_view s : sh::SWITCHES) keyed |= s == name;
        for (const char* s : sh::emit::PICTURE_SWITCH_NAMES) said |= std::string_view(s) == name;
        CHECK(keyed && said, "%s keyed %d said %d", name, keyed, said);
    }
    // The decoration blur's two programs read with bounds.
    const std::vector<uint64_t> bounded = {0xfd67'a8f1'ed9d'bd52ull, 0x99c7'7b68'6a2d'332cull};
    CHECK(sh::emit::by_hash::bounded_scalar_reads_table() == bounded, "the two blur programs");
    // The water resolve's two rewrites: the same program, each inside its
    // code with room for its words (s_nop fills the rest).
    const auto& water = sh::emit::by_hash::water_resolve_table();
    CHECK(water.size() == 2, "two water resolve rewrites");
    for (const auto& c : water)
        CHECK(c.len == 78528 && c.fnv == 0x50dd'1599'dd20'8467ull && c.every_host && c.to > c.from &&
                  c.to <= c.len && c.words.size() * 4 <= c.to - c.from,
              "water resolve rewrite at %zx", size_t(c.from));
    // The doubling's shift reads s96 in both lane coordinates.
    const std::vector<uint32_t> shifts = {0x3402'1660, 0x3400'1460};
    CHECK(water.size() == 2 && water[1].words == shifts, "x and y");
    // The reflections' two spatial filters: ten rewrites each, none over
    // another, each with room for its words.
    for (const auto& [len, fnv] : {std::pair{size_t(5504), 0x5760'82ff'a6c8'171cull}, {size_t(14336), 0x0af3'8db4'05c5'9ec3ull}}) {
        std::vector<bool> taken(len / 4);
        size_t count = 0;
        for (const auto& c : sh::emit::by_hash::code_table()) {
            if (c.len != len || c.fnv != fnv) continue;
            ++count;
            CHECK(c.every_host && c.to > c.from && c.to <= len && c.words.size() * 4 <= c.to - c.from,
                  "spatial filter rewrite at %zx", size_t(c.from));
            for (size_t at = c.from / 4; at < c.to / 4 && at < taken.size(); ++at) {
                CHECK(!taken[at], "spatial filter rewrites over each other at %zx", at * 4);
                taken[at] = true;
            }
        }
        CHECK(count == 10, "%zu spatial filter rewrites of 10", count);
    }
}

// The programs named in by_hash, translated as on a host of 32-lane waves:
// how each came out, and the wave64 folding's tally (which of them took the
// folded form, and the first it refused).
int ruled(const char* shaders) {
    record_settings();
    const auto bytes = read_bytes(shaders);
    if (!bytes) {
        std::fprintf(stderr, "ruled: no %s, skipped\n", shaders);
        return 77;
    }
    sh::emit::set_host_max_wave(32);
    const auto all = containers(*bytes);
    std::atomic<size_t> named{0}, refused{0};
    std::mutex say;
    over_all(*bytes, all, [&](size_t, const uint8_t* c, size_t len) {
        uint64_t h = 0;
        try {
            const auto parsed = sh::dxbc::Container::parse({c, len});
            if (!sh::emit::by_hash::rule(parsed)) return;
            h = sh::emit::by_hash::hash(parsed);
        } catch (...) {
            return;
        }
        ++named;
        const Outcome o = outcome(c, len);
        if (!o.ok) ++refused;
        std::lock_guard g(say);
        std::printf("%016llx %s\n", (unsigned long long)h, o.ok ? "translated" : o.ours.c_str());
    });
    std::printf("ruled: %zu programs named in by_hash, %zu refused\n", size_t(named), size_t(refused));
    if (const auto folded = sh::emit::twin_summary()) std::printf("%s\n", folded->c_str());
    return refused ? 1 : 0;
}

// Neighbouring raw reads joined (join_reads.cpp): a block of reads run over a
// made-up view before and after, for bases about the view's two ends.
namespace vicious::shader::emit {
struct ModuleCheck {
    Module m;
    V base{};
    size_t block = 0;

    // Reads of one to four dwords at `at` past the base, a write after the
    // read `store_after` (none when 0); `bias`: the view's place in its heap.
    ModuleCheck(const std::vector<std::pair<int32_t, uint32_t>>& at, uint32_t scale, size_t store_after, uint32_t bias) {
        const Ty i32 = m.int_(32), f32 = m.float_();
        const Ty handle = m.named_struct("dx.types.Handle", {m.ptr(m.int_(8))});
        const Ty ret = m.named_struct("dx.types.ResRet.f32", {f32, f32, f32, f32, i32});
        const auto fn = [&](const char* name, Attr attr, Ty of, std::vector<Ty> params) {
            const Ty ty = m.func_ty(of, std::move(params));
            m.ptr(ty);
            return m.function(name, ty, attr, false);
        };
        const V load = fn("dx.op.rawBufferLoad.f32", Attr::ReadOnly, ret, {i32, handle, i32, i32, m.int_(8), i32});
        const V umin = fn("dx.op.binary.i32", Attr::ReadNone, i32, {i32, i32, i32});
        const V id = fn("dx.op.threadId.i32", Attr::ReadNone, i32, {i32, i32});
        const V store = fn("dx.op.keep.f32", Attr::NoUnwind, m.void_(), {i32, f32});
        block = m.new_block();
        base = m.call(block, id, {m.i32(93), m.i32(0)});
        const V scaled = scale == 1 ? base : m.bin(block, Bin::Mul, base, m.i32(scale));
        const V shift = m.call(block, id, {m.i32(93), m.i32(1)});
        std::vector<V> reads;
        for (size_t k = 0; k < at.size(); ++k) {
            V sum = m.bin(block, Bin::Add, scaled, m.i32(uint32_t(at[k].first)));
            if (bias) {
                const V moved = m.bin(block, Bin::Add, sum, shift);
                sum = m.select(block, m.cmp(block, pred::IULT, moved, shift), sum, moved);
            }
            const V low = m.call(block, umin, {m.i32(40), sum, m.i32(0x7fff'ffc0)});
            reads.push_back(m.call(block, load, {m.i32(139), m.undef(handle), low, m.undef(i32),
                                                 m.i8(uint8_t((1u << at[k].second) - 1)), m.i32(4)}));
            if (k + 1 == store_after) m.call(block, store, {m.i32(0xffff), m.f32(0)});
        }
        for (size_t k = 0; k < at.size(); ++k)
            for (uint32_t d = 0; d < at[k].second; ++d)
                m.call(block, store, {m.i32(uint32_t(k * 4 + d)), m.extract(block, reads[k], d)});
        m.terminate(block, Term::ret());
    }

    // What the block keeps with `id` as its base: a view of 1024 bytes whose
    // dwords are their own places, `bias` bytes into its heap. A read whose
    // later dwords pass 2^32 reads zero there.
    std::map<uint32_t, uint64_t> run(uint32_t id, uint32_t bias) const {
        std::map<uint32_t, std::array<uint64_t, 4>> value;
        std::map<uint32_t, uint64_t> kept;
        const auto of = [&](V v) -> uint64_t {
            if (v.kind == V::Inst) return value.at(v.i)[0];
            const auto k = m.int_k(v);
            return k ? k->second : 0;
        };
        for (const uint32_t i : m.blocks_[block].body) {
            const Op& op = m.insts_[i].op;
            std::array<uint64_t, 4>& out = value[i];
            if (op.kind == Op::Bin) {
                const uint32_t a = uint32_t(of(op.a)), b = uint32_t(of(op.b));
                out[0] = Bin(op.code) == Bin::Add ? a + b : a * b;
            } else if (op.kind == Op::Cmp) {
                out[0] = uint32_t(of(op.a)) < uint32_t(of(op.b));
            } else if (op.kind == Op::Select) {
                out[0] = of(op.a) ? of(op.b) : of(op.c);
            } else if (op.kind == Op::Extract) {
                out[0] = value.at(op.a.i)[op.n];
            } else if (op.kind == Op::Call) {
                const std::string& name = m.funcs_[op.n].name;
                if (name == "dx.op.threadId.i32") out[0] = of(op.args[1]) ? bias : id;
                else if (name == "dx.op.binary.i32") out[0] = std::min(uint32_t(of(op.args[1])), uint32_t(of(op.args[2])));
                else if (name == "dx.op.keep.f32") kept[uint32_t(of(op.args[0]))] = of(op.args[1]);
                else
                    for (uint32_t d = 0; d < 4; ++d) {
                        const uint64_t at = uint32_t(of(op.args[2])) + uint64_t(4 * d);
                        out[d] = (of(op.args[4]) >> d & 1) == 0 ? ~0ull : at >= bias && at < bias + 1024 ? at + 1 : 0;
                    }
            }
        }
        return kept;
    }
    size_t reads() const {
        size_t n = 0;
        for (const uint32_t i : m.blocks_[block].body)
            n += m.insts_[i].op.kind == Op::Call && m.funcs_[m.insts_[i].op.n].name == "dx.op.rawBufferLoad.f32";
        return n;
    }
};
}  // namespace vicious::shader::emit

void reads() {
    struct Case {
        const char* what;
        std::vector<std::pair<int32_t, uint32_t>> at;
        uint32_t scale;
        size_t store_after;
        size_t left;
    };
    const Case cases[] = {
        {"four dwords of one record", {{0, 1}, {4, 1}, {8, 1}, {12, 1}}, 48, 0, 1},
        {"out of order", {{12, 1}, {0, 1}, {8, 1}}, 48, 0, 1},
        {"eight dwords", {{0, 1}, {4, 1}, {8, 1}, {12, 1}, {16, 1}, {20, 1}, {24, 1}, {28, 1}}, 64, 0, 2},
        {"a pair and a triple", {{0, 2}, {8, 3}}, 64, 0, 2},
        {"one inside another", {{0, 4}, {4, 2}}, 64, 0, 1},
        {"far apart", {{0, 1}, {64, 1}}, 128, 0, 2},
        {"a dword between", {{0, 1}, {8, 1}}, 48, 0, 1},
        {"a write between", {{0, 1}, {4, 1}, {8, 1}, {12, 1}}, 48, 2, 2},
        {"the one before and this one", {{-4, 1}, {0, 1}}, 4, 0, 2},
        {"two before", {{-8, 1}, {-4, 1}}, 4, 0, 2},
        {"the record before", {{-48, 1}, {-44, 1}, {-40, 1}}, 48, 0, 1},
        {"the record before and this one", {{-4, 1}, {0, 1}}, 48, 0, 2},
        {"not a dword apart", {{0, 1}, {2, 1}}, 48, 0, 2},
    };
    for (const Case& c : cases)
        for (const uint32_t bias : {0u, 64u, 4096u}) {
            sh::emit::ModuleCheck check(c.at, c.scale, c.store_after, bias);
            const sh::emit::ModuleCheck before = check;
            check.m.join_reads();
            CHECK(check.reads() == c.left, "reads, %s (bias %u): %zu left of %zu, not %zu", c.what, bias, check.reads(),
                  c.at.size(), c.left);
            for (int32_t id = -40; id < 300; ++id) {
                // (a base just below zero with reads at positive distances is
                // taken not to happen: `crosses`)
                if (id < 0 && c.scale < 16) continue;
                CHECK(check.run(uint32_t(id), bias) == before.run(uint32_t(id), bias), "reads, %s (bias %u): base %d",
                      c.what, bias, id);
            }
        }
}

// Every container translated as on a host of 32-lane waves: how many
// translate, and the wave64 folding's tally (the programs folded, the first
// refused).
int folds(const char* shaders) {
    // (FOLDS_AS_GAME set: the picture switches as the game has them.)
    if (GetEnvironmentVariableA("FOLDS_AS_GAME", nullptr, 0) == 0) record_settings();
    else sh::emit::sites::counting = false;
    const auto bytes = read_bytes(shaders);
    if (!bytes) {
        std::fprintf(stderr, "folds: no %s, skipped\n", shaders);
        return 77;
    }
    sh::emit::set_host_max_wave(32);
    const auto all = containers(*bytes);
    std::atomic<size_t> ok{0}, refused{0}, rejected{0};
    std::mutex say;
    // FOLDS_VALIDATE: the dxil.dll each translation is validated by too.
    char dll_path[1024];
    const DWORD dll_len = GetEnvironmentVariableA("FOLDS_VALIDATE", dll_path, sizeof dll_path);
    const char* dll = dll_len > 0 && dll_len < sizeof dll_path ? dll_path : nullptr;
    over_all(*bytes, all, [&](size_t, const uint8_t* c, size_t len) {
        Outcome o = outcome(c, len);
        ++(o.ok ? ok : refused);
        if (o.ok && dll) {
            std::string e;
            const std::filesystem::path path(dll);
            thread_local const auto validator = sh::emit::Validator::load(&path, e);
            if (!validator || !validator->validate(o.dxil.data(), o.dxil.size(), e)) {
                ++rejected;
                std::lock_guard g(say);
                std::printf("rejected %016llx %s\n",
                            (unsigned long long)sh::emit::by_hash::hash(sh::dxbc::Container::parse({c, len})), e.c_str());
            }
        }
        if (o.ok) return;
        uint64_t h = 0;
        try {
            h = sh::emit::by_hash::hash(sh::dxbc::Container::parse({c, len}));
        } catch (...) {
        }
        std::lock_guard g(say);
        std::printf("refused %016llx %s\n", (unsigned long long)h, o.ours.c_str());
    });
    std::printf("folds: %zu containers, %zu translated, %zu refused\n", all.size(), size_t(ok), size_t(refused));
    if (dll) std::printf("folds: %zu translations rejected by the validator\n", size_t(rejected));
    const auto [seen, left] = sh::emit::reads_joined();
    std::printf("folds: raw reads %llu, %llu after neighbours were joined (VICIOUS_JOIN_READS)\n",
                (unsigned long long)seen, (unsigned long long)left);
    if (const auto folded = sh::emit::twin_summary()) std::printf("%s\n", folded->c_str());
    return 0;
}

// Writes the translation of each listed program (hashes, comma-separated) to
// `folder`\<hash>.dxil, translated as the game does it.
int take(const char* shaders, const char* list, const char* folder) {
    sh::emit::sites::counting = false;
    const auto bytes = read_bytes(shaders);
    if (!bytes) return 77;
    sh::emit::set_host_max_wave(32);
    const auto all = containers(*bytes);
    over_all(*bytes, all, [&](size_t, const uint8_t* c, size_t len) {
        char name[32] = {};
        try {
            std::snprintf(name, sizeof name, "%016llx",
                          (unsigned long long)sh::emit::by_hash::hash(sh::dxbc::Container::parse({c, len})));
        } catch (...) {
            return;
        }
        if (!std::strstr(list, name)) return;
        // The console code beside it, one instruction a line after its offset.
        const auto native = sh::emit::translated_program(sh::dxbc::Container::parse({c, len}));
        std::vector<sh::gfx10::Instruction> insts;
        sh::gfx10::Refusal refusal;
        if (sh::gfx10::decode(native.code.data(), native.code.size(), insts, refusal))
            if (std::FILE* t = std::fopen((std::string(folder) + "/" + name + ".txt").c_str(), "wb")) {
                for (const auto& i : insts)
                    std::fprintf(t, "%05zx %s\n", size_t(i.offset),
                                 sh::gfx10::text(sh::gfx10::view_of(i), native.wave64).c_str());
                std::fclose(t);
            }
        const Outcome o = outcome(c, len);
        std::FILE* f = o.ok ? std::fopen((std::string(folder) + "/" + name + ".dxil").c_str(), "wb") : nullptr;
        if (!f) return;
        std::fwrite(o.dxil.data(), 1, o.dxil.size(), f);
        std::fclose(f);
    });
    return 0;
}

// The programs whose container names `part`: stage, wave size, the
// cross-lane instructions in their console code, and how ours translates
// them on a host of 32-lane waves.
// Names the programs whose hashes are listed (comma-separated): the first
// identifier in each container that starts with a stage prefix.
int names(const char* shaders, const char* list) {
    const auto bytes = read_bytes(shaders);
    if (!bytes) {
        std::fprintf(stderr, "names: no %s, skipped\n", shaders);
        return 77;
    }
    std::set<uint64_t> want;
    for (const char* p = list; *p;) {
        char* end = nullptr;
        const uint64_t h = std::strtoull(p, &end, 16);
        if (end == p) { ++p; continue; }
        want.insert(h);
        p = end;
    }
    const auto all = containers(*bytes);
    std::mutex say;
    over_all(*bytes, all, [&](size_t, const uint8_t* c, size_t len) {
        uint64_t h = 0;
        try {
            h = sh::emit::by_hash::hash(sh::dxbc::Container::parse({c, len}));
        } catch (...) {
            return;
        }
        if (!want.count(h)) return;
        const std::string_view text(reinterpret_cast<const char*>(c), len);
        std::string name = "?";
        for (const char* prefix : {"PS_", "VS_", "MS_", "CS_", "AS_", "GS_", "HS_", "DS_"}) {
            const size_t at = text.find(prefix);
            if (at == std::string_view::npos) continue;
            size_t end = at;
            while (end < len && (std::isalnum(c[end]) || c[end] == '_')) ++end;
            name = std::string(text.substr(at, end - at));
            break;
        }
        if (name == "?") {
            // no stage prefix: the longest identifiers in the container
            std::vector<std::string> words;
            for (size_t i = 0; i < len;) {
                size_t end = i;
                while (end < len && (std::isalnum(c[end]) || c[end] == '_')) ++end;
                if (end - i >= 10 && std::isalpha(c[i])) words.emplace_back(text.substr(i, end - i));
                i = end + 1;
            }
            std::sort(words.begin(), words.end(), [](const auto& a, const auto& b) { return a.size() > b.size(); });
            name = "?";
            for (size_t k = 0; k < words.size() && k < 4; ++k) name += " " + words[k];
        }
        std::lock_guard g(say);
        std::printf("%016llx %s\n", (unsigned long long)h, name.c_str());
    });
    return 0;
}

int lanes(const char* shaders, const char* part) {
    // LANES_AS_GAME set: the picture switches stay as the environment gives them (the game's defaults when
    // unset), so the forms are those the game takes.
    if (GetEnvironmentVariableA("LANES_AS_GAME", nullptr, 0) == 0) record_settings();
    else sh::emit::sites::counting = false;
    const auto bytes = read_bytes(shaders);
    if (!bytes) {
        std::fprintf(stderr, "lanes: no %s, skipped\n", shaders);
        return 77;
    }
    sh::emit::set_host_max_wave(32);
    const std::string want(part);
    const auto all = containers(*bytes);
    std::mutex say;
    over_all(*bytes, all, [&](size_t, const uint8_t* c, size_t len) {
        const std::string_view text(reinterpret_cast<const char*>(c), len);
        const size_t at = text.find(want);
        if (at == std::string_view::npos) return;
        size_t end = at;
        while (end < len && (std::isalnum(c[end]) || c[end] == '_')) ++end;
        size_t begin = at;
        while (begin > 0 && (std::isalnum(c[begin - 1]) || c[begin - 1] == '_')) --begin;
        const std::string name(text.substr(begin, end - begin));
        std::string line;
        try {
            const auto parsed = sh::dxbc::Container::parse({c, len});
            const auto native = sh::emit::translated_program(parsed);
            const auto program = sh::emit::front::build(native);
            std::map<std::string, size_t> cross;
            for (const auto& b : program.blocks)
                for (const auto& i : b.insts) {
                    const std::string n(i.name);
                    const bool lane = n.find("readlane") != std::string::npos ||
                                      n.find("readfirstlane") != std::string::npos ||
                                      n.find("writelane") != std::string::npos || n.find("permlane") != std::string::npos ||
                                      n.find("swizzle") != std::string::npos || n.find("bpermute") != std::string::npos ||
                                      n.find("mbcnt") != std::string::npos || n.find("_saveexec") != std::string::npos ||
                                      n.find("bcnt1") != std::string::npos || n.find("ff1") != std::string::npos ||
                                      i.fields.dpp != VICIOUS_GFX10_DPP_NONE;
                    if (lane) ++cross[n + (i.fields.dpp != VICIOUS_GFX10_DPP_NONE ? "(dpp)" : "")];
                }
            if (GetEnvironmentVariableA("LANES_DUMP", nullptr, 0) != 0) {
                std::lock_guard g(say);
                std::printf("== %s\n", name.c_str());
                for (size_t bi = 0; bi < program.blocks.size(); ++bi)
                    for (const auto& i : program.blocks[bi].insts) {
                        std::printf("  b%zu %.*s", bi, int(i.name.size()), i.name.data());
                        if (i.fields.form == VICIOUS_GFX10_F_DS) std::printf(" off=0x%x", unsigned(i.fields.offset0) | unsigned(i.fields.offset1) << 8);
                        for (uint32_t k = 0; k < i.fields.list_len; ++k) {
                            const auto& o = i.fields.list[k];
                            if (o.kind == VICIOUS_GFX10_OP_VECTOR) std::printf(" v%u", unsigned(o.a));
                            else if (o.kind == VICIOUS_GFX10_OP_SCALAR) std::printf(" s%u", unsigned(o.a));
                            else if (o.kind == VICIOUS_GFX10_OP_CONST) std::printf(" c%u", unsigned(o.a));
                            else if (o.kind == VICIOUS_GFX10_OP_LITERAL) std::printf(" 0x%x", unsigned(o.value));
                        }
                        std::printf("\n");
                    }
            }
            char head[96];
            std::snprintf(head, sizeof head, "%016llx stage=%d wave64=%d ",
                          (unsigned long long)sh::emit::by_hash::hash(parsed), int(native.stage), int(native.wave64));
            line = head;
            for (const auto& [n, k] : cross) line += n + "x" + std::to_string(k) + " ";
        } catch (...) {
            line = "(not parsed) ";
        }
        const Outcome o = outcome(c, len);
        std::lock_guard g(say);
        std::printf("%s %s-> %s\n", name.c_str(), line.c_str(), o.ok ? "translated" : o.ours.c_str());
    });
    if (const auto folded = sh::emit::twin_summary()) std::printf("%s\n", folded->c_str());
    else std::printf("none folded\n");
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr,
                     "usage: test_translator vignette|switches|halves|sample|exact|kinds|dof|tiles|twins|exports|reads|every\n");
        return 2;
    }
    const std::string what = argv[1];
    if (what == "record") return argc < 4 ? 2 : record(argv[2], argv[3]);
    if (what == "write") return argc < 4 ? 2 : write_record(argv[2], argv[3]);
    if (what == "ruled") return argc < 3 ? 2 : ruled(argv[2]);
    if (what == "folds") return argc < 3 ? 2 : folds(argv[2]);
    if (what == "lanes") return argc < 4 ? 2 : lanes(argv[2], argv[3]);
    if (what == "take") return argc < 5 ? 2 : take(argv[2], argv[3], argv[4]);
    if (what == "names") return argc < 4 ? 2 : names(argv[2], argv[3]);
    if (what == "vignette") vignette();
    else if (what == "switches") switches();
    else if (what == "halves") halves();
    else if (what == "sample") sample();
    else if (what == "exact") exact();
    else if (what == "kinds") kinds();
    else if (what == "dof") dof();
    else if (what == "tiles") tiles();
    else if (what == "twins") twins();
    else if (what == "exports") exports();
    else if (what == "reads") reads();
    else if (what == "every") every();
    else {
        std::fprintf(stderr, "unknown check %s\n", what.c_str());
        return 2;
    }
    if (failures) std::fprintf(stderr, "%d failures\n", failures);
    else std::printf("%s ok\n", what.c_str());
    return failures ? 1 : 0;
}
