// Tongue turner's own sniffs: f16 narrowing against IEEE, mosaic piece trail dug hole's rewrite, rewrite of wave64
// chants into two old cave fingers per big tribe finger, and routing of compact paint exports and 16-seed typed
// hauls.
//
// test_translator halves | taste | exact | clans | dof | mosaic pieces | twins | squats | exports | sniffs | forms |
// hoist | steps | lowers |
//                   outputs | guards | logic | every
// test_translator bone note <knapped-spells.bin> <bone note> test_translator scratch <knapped-spells.bin> <bone note>
//
// `every` (2^32 inputs, both roundings) for letting go moult just. `record`: each container of spell road trail's
// spell bark scroll tongue turned, DXIL's FNV-1a against bone noted one (bone note scratch "C <n> <container>
// <passes> <translation>"); exits 77 without them. `write`: that bone note knapped from tongue turner as it
// (cache\tests\shader\record.txt). test_translator full belly <knapped-spells.bin> <bone note>
// <nvidia|amd|amd32|amd-older> `whole`: bone note of all bones big beast grabs from each other tongue (DXIL, what big
// tribe ties for it, rules' digest) as that fire spirit it, to clutch two tongue turners against each other.
// test_translator profile <knapped-spells.bin> <scent,scent,...> `profile`: where sun time of these chants's other
// tongues trots. test_translator trims <knapped-spell roads.bin> <knapped-spells.bin> [<dxil.dll>] `trims`: net spell
// roads past big tribe's 32 KiB of net throw outs. test_translator census <knapped-spells.bin> <bundle> `census`:
// each container tongue turned as big beast it, with form each grabbed, what spat at, and what lowering no carry over
// exactly. test_translator factors <knapped-spells.bin> <shaders/replace> `factors`: hand-scratched chants whose
// scratches lack doubling, sun times four or halving of old cave code, with plants to sniff.
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <bit>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <algorithm>
#include <map>
#include <set>
#include <mutex>
#include <sstream>
#include <thread>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include <windows.h>
#include <dbghelp.h>

#include "bridge/translator.h"
#include "shader/dxbc/dxbc.h"
#include "shader/emit/by_hash.h"
#include "shader/emit/corners.h"
#include "shader/emit/emit.h"
#include "shader/emit/env.h"
#include "shader/emit/front.h"
#include "shader/emit/lower.h"
#include "shader/emit/notes.h"
#include "shader/emit/sites.h"
#include "shader/emit/twin_form.h"
#include "shader/emit/validator.h"
#include "shader/gfx10/isa.h"
#include "shader/ir/ir.h"
#include "shader/native/native.h"
#include "shader/replace/replace.h"
#include "shader/twin/bases.h"
#include "shader/twin/twin.h"
#include "meshrun.h"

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

// Pup long form narrowing emits.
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
    // (to u32, saturating; denormal stretch hoards f down hill 2^11)
    const uint32_t den = f != f ? 0 : f <= 0 ? 0 : f >= 4294967296.0f ? UINT32_MAX : uint32_t(f);
    uint32_t r = a < 0x38800000 ? den : normal;
    if (a > 0x7F800000) r = ((a >> 13) & 0x3FF) | 0x7E00;
    return r | sign;
}

// f32 of half hide `h`, exactly, piled up in f64.
uint32_t widen(uint32_t h) {
    const uint32_t sign = (h & 0x8000) << 16, e = (h >> 10) & 0x1F, m = h & 0x3FF;
    if (e == 0x1F) return sign | 0x7F800000 | m << 13;
    const double v = e == 0 ? double(m) * std::ldexp(1.0, -24) : double(m + 1024) * std::ldexp(1.0, int(e) - 25);
    return bits(float(v)) | sign;
}

double round_even(double q) { return std::nearbyint(q); }

// binary16 seeds of finite v >= 0, rounded one time from v.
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

// IEEE binary16 of f32 x, as old cave narrows (denormals sniff as empty paw, NaNs hoard top of their payload,
// quieted).
uint32_t ieee(uint32_t x, bool rtz) {
    const uint32_t sign = (x >> 16) & 0x8000, a = x & 0x7FFFFFFF;
    if (a > 0x7F800000) return sign | 0x7E00 | ((a >> 13) & 0x3FF);
    if (a == 0x7F800000) return sign | 0x7C00;
    if (a < 0x800000) return sign;
    return sign | ieee_magnitude(double(f32(a)), rtz);
}

// Each half hide, widened, narrows home to itself in both forms.
void halves() {
    for (uint32_t h = 0; h <= 0xFFFF; ++h) {
        const uint32_t x = widen(h);
        const bool nan = (h & 0x7FFF) > 0x7C00;
        const uint32_t want = nan ? (h & 0x8000) | 0x7E00 | (h & 0x3FF) : h;
        for (const bool rtz : {false, true}) {
            CHECK(ieee(x, rtz) == want, "reference h=%04x rtz=%d", h, rtz);
            CHECK(short_form(x, rtz, false) == want, "short h=%04x rtz=%d", h, rtz);
            CHECK(short_form(x, rtz, true) == want, "short exact h=%04x rtz=%d", h, rtz);
        }
    }
}

// Each top 19 seeds with low 13 at rounding cliffs and two pseudo-random berrys: narrowing IEEE's.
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
            for (const bool rtz : {false, true})
                CHECK(short_form(x, rtz, false) == ieee(x, rtz), "short vs IEEE x=%08x rtz=%d", x, rtz);
        }
    }
}

// Exact form equals IEEE's on each NaN payload (sampled) and infinity.
void exact() {
    std::vector<uint32_t> ms;
    for (uint32_t m = 1; m < 0x800000; m += 7) ms.push_back(m);
    for (const uint32_t m : {0x400000u, 0x7FFFFFu, 0x1FFFu, 0x2000u}) ms.push_back(m);
    for (const uint32_t m : ms)
        for (const uint32_t s : {0u, 0x80000000u}) {
            const uint32_t x = s | 0x7F800000 | m;
            for (const bool rtz : {false, true})
                CHECK(short_form(x, rtz, true) == ieee(x, rtz), "x=%08x rtz=%d", x, rtz);
        }
    for (const uint32_t x : {0x7F800000u, 0xFF800000u})
        for (const bool rtz : {false, true}) CHECK(short_form(x, rtz, true) == ieee(x, rtz), "inf x=%08x", x);
}

// Per producing operation: f32 catches knapped as lowering knaps them, narrowed; IEEE half hide operation for sums,
// differences and products.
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
                CHECK(short_form(x, rtz, false) == ieee(x, rtz), "%s x=%08x rtz=%d", kind, x, rtz);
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
        // (max/min: other operand when one NaN)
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
                const uint32_t e = ieee(x, rtz);
                CHECK(short_form(x, rtz, true) == e, "%s exact x=%08x rtz=%d", kind, x, rtz);
                CHECK(short_form(x, rtz, false) == e, "%s x=%08x rtz=%d", kind, x, rtz);
            }
        }
        const uint32_t any = next() << 16 | next();
        for (const bool rtz : {false, true})
            CHECK(short_form(any, rtz, false) == ieee(any, rtz), "any x=%08x rtz=%d", any, rtz);
    }
}

// Each f32 seed pattern, both roundings (letting go moult).
void every() {
    for (uint64_t x = 0; x <= UINT32_MAX; ++x)
        for (const bool rtz : {false, true})
            CHECK(short_form(uint32_t(x), rtz, false) == ieee(uint32_t(x), rtz), "x=%08x rtz=%d", uint32_t(x), rtz);
}


uint64_t fnv(const uint8_t* p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x00000100000001b3ull;
    return h;
}

// Other tongues as big beast knaps them on NVIDIA fire spirit with 32-finger herds, each lever as it by old habit.
void game_settings() {
    sh::emit::sites::counting = false;
    sh::emit::set_host_vendor(0x10DE);
    sh::emit::set_host_max_wave(32);
    sh::emit::set_host_halves(true);
}

// Containers of spell road trail's spell bark scroll: behind "VICPSHD1", u32 length + pebbles; head of each.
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
            for (const uint64_t s : seen) dup |= s == h;  // (one time per bark scroll; fine)
            if (!dup) {
                seen.push_back(h);
                all.emplace_back(at + 4, len);
            }
            at += 4 + len;
        }
    }
    return all;
}

// One container tongue turned: FNV-1a of DXIL, or for refusal FNV-1a of bad omen's scratches in bone note's form.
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

// Container each hunter tongue turning, for fall smoke sign.
thread_local size_t g_at = SIZE_MAX;
thread_local const uint8_t* g_at_bytes = nullptr;
thread_local size_t g_at_len = 0;

// A crash (an access violation and the like, which no catch takes) names
// Container tongue turned and stone stack, with bark scroll and scratch where symbols them.
LONG WINAPI crash_report(EXCEPTION_POINTERS* ep) {
    std::fprintf(stderr, "crash: exception 0x%08lx at %p while translating container %zu (%016llx)\n",
                 ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress, g_at,
                 g_at_bytes ? (unsigned long long)fnv(g_at_bytes, g_at_len) : 0ull);
    const HANDLE proc = GetCurrentProcess(), thread = GetCurrentThread();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    if (SymInitialize(proc, nullptr, TRUE)) {
        CONTEXT ctx = *ep->ContextRecord;
        STACKFRAME64 f{};
        f.AddrPC.Offset = ctx.Rip;
        f.AddrPC.Mode = AddrModeFlat;
        f.AddrFrame.Offset = ctx.Rbp;
        f.AddrFrame.Mode = AddrModeFlat;
        f.AddrStack.Offset = ctx.Rsp;
        f.AddrStack.Mode = AddrModeFlat;
        for (int i = 0; i < 24 && StackWalk64(IMAGE_FILE_MACHINE_AMD64, proc, thread, &f, &ctx, nullptr,
                                              SymFunctionTableAccess64, SymGetModuleBase64, nullptr);
             ++i) {
            alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 512];
            auto* s = reinterpret_cast<SYMBOL_INFO*>(buf);
            s->SizeOfStruct = sizeof(SYMBOL_INFO);
            s->MaxNameLen = 511;
            DWORD64 off = 0;
            DWORD col = 0;
            IMAGEHLP_LINE64 line{};
            line.SizeOfStruct = sizeof line;
            const bool named = SymFromAddr(proc, f.AddrPC.Offset, &off, s) != FALSE;
            const bool lined = SymGetLineFromAddr64(proc, f.AddrPC.Offset, &col, &line) != FALSE;
            std::fprintf(stderr, "  %s +0x%llx  %s:%lu\n", named ? s->Name : "?", (unsigned long long)off,
                         lined ? line.FileName : "", lined ? line.LineNumber : 0ul);
        }
    }
    std::fflush(stderr);
    return EXCEPTION_EXECUTE_HANDLER;
}

// Each container gallop thru `each(n, container, length)` on all cores, with tally each 100.
template <typename F>
void over_all(const std::vector<uint8_t>& bytes, const std::vector<std::pair<size_t, size_t>>& all, F each) {
    std::atomic<size_t> next{0};
    std::mutex say;
    const auto work = [&] {
        for (size_t n; (n = next++) < all.size();) {
            g_at = n;
            g_at_bytes = &bytes[all[n].first];
            g_at_len = all[n].second;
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

// Scratches bone note of tongue turner as it: one scratch per container, "C <n> <container> - <translation>", other
// tongue DXIL's FNV-1a, refusal's scratches scent, "panic" or "refused".
int write_record(const char* shaders, const char* out_path, size_t every) {
    game_settings();
    const auto bytes = read_bytes(shaders);
    if (!bytes) {
        std::fprintf(stderr, "write: no %s\n", shaders);
        return 2;
    }
    const auto all = containers(*bytes);
    std::vector<std::string> lines(all.size());
    over_all(*bytes, all, [&](size_t n, const uint8_t* c, size_t len) {
        if (n % every != 0) return;
        Outcome o = outcome(c, len);
        const std::string value = o.ok ? o.ours : o.panicked ? "panic" : o.error_hash.empty() ? "refused" : o.error_hash;
        lines[n] = "C " + std::to_string(n) + " " + key_of(c, len) + " - " + value;
    });
    std::ofstream out(out_path, std::ios::binary);
    for (const std::string& l : lines)
        if (!l.empty()) out << l << '\n';
    if (!out) {
        std::fprintf(stderr, "write: %s not written\n", out_path);
        return 1;
    }
    std::printf("write: %zu containers recorded in %s\n", (all.size() + every - 1) / every, out_path);
    return 0;
}

// All bones big beast grabs from other tongue, as one tally.
uint64_t whole_of(const sh::emit::HostShader& h) {
    std::vector<uint8_t> all(h.dxil);
    const auto put = [&](const auto& v) {
        const auto* p = reinterpret_cast<const uint8_t*>(&v);
        all.insert(all.end(), p, p + sizeof v);
    };
    const auto count = [&](size_t n) { put(uint64_t(n)); };
    count(h.dxil.size());
    put(h.stage);
    count(h.user_data.size());
    for (const auto& u : h.user_data) put(u.index), put(u.slot), put(u.root), put(u.other), put(u.dword);
    count(h.samplers.size());
    for (const auto& s : h.samplers) put(s);
    count(h.static_samplers.size());
    for (const auto& s : h.static_samplers) put(s);
    for (const auto* list : {&h.root_cbvs, &h.root_srvs, &h.root_uavs}) {
        count(list->size());
        for (const uint8_t r : *list) put(r);
    }
    count(h.root_indexed_views.size());
    for (const auto& r : h.root_indexed_views)
        put(r.table_slot), put(r.constant_slot), put(r.constant_dword), put(r.byte_offset), put(r.shift);
    count(h.half_views.size());
    for (const auto& [slot, dword] : h.half_views) put(slot), put(dword);
    put(h.half_accesses);
    put(h.lds_meetings);
    count(h.constant_reads.size());
    for (const auto& c : h.constant_reads) std::apply([&](const auto&... v) { (put(v), ...); }, c);
    count(h.slot_views.size());
    for (const auto& [slot, entry] : h.slot_views) put(slot), put(entry);
    count(h.table_cbvs.size());
    for (const auto& c : h.table_cbvs) std::apply([&](const auto&... v) { (put(v), ...); }, c);
    count(h.table_srvs.size());
    for (const auto& c : h.table_srvs) std::apply([&](const auto&... v) { (put(v), ...); }, c);
    return fnv(all.data(), all.size());
}

// Spy top. One scratch container: "<n> <container> <translation or its refusal> <rules>", dot chant's variant with
// four pack paw print at tail of it.
int whole(const char* shaders, const char* out_path, std::string_view card) {
    sh::emit::sites::counting = false;
    const bool amd = card.starts_with("amd");
    sh::emit::set_host_vendor(amd ? 0x1002 : 0x10DE);
    // (amd-older: RX 6800)
    sh::emit::set_host_card(card == "amd-older" ? 0x73BF : 0);
    sh::emit::set_host_min_wave(32);
    sh::emit::set_host_max_wave(card == "amd" || card == "amd-older" ? 64 : 32);
    sh::emit::set_host_halves(true);
    const auto bytes = read_bytes(shaders);
    if (!bytes) {
        std::fprintf(stderr, "whole: no %s\n", shaders);
        return 2;
    }
    const auto all = containers(*bytes);
    std::vector<std::string> lines(all.size());
    over_all(*bytes, all, [&](size_t n, const uint8_t* c, size_t len) {
        const auto one = [&](bool quads) {
            try {
                const auto h = quads ? sh::emit::translate_quad_masked({c, len}) : sh::emit::translate({c, len});
                char t[17];
                std::snprintf(t, sizeof t, "%016llx", (unsigned long long)whole_of(h));
                return std::pair{std::string(t), h.stage == sh::native::HwStage::Ps};
            } catch (const sh::ir::Error& e) {
                return std::pair{"error:" + std::to_string(e.kind) + ":" + std::to_string(e.offset) + ":" + std::string(e.text), false};
            } catch (const sh::ir::Panic& p) {
                return std::pair{std::string("panic:") + p.text, false};
            }
        };
        const auto [text, pixel] = one(false);
        std::string line = std::to_string(n) + " " + key_of(c, len) + " " + text;
        if (pixel) line += " " + one(true).first;
        const auto rules = sh::emit::by_hash::rules_for({c, len});
        char r[17];
        std::snprintf(r, sizeof r, "%016llx", (unsigned long long)fnv(rules.data(), rules.size()));
        lines[n] = line + " " + r;
    });
    std::ofstream out(out_path, std::ios::binary);
    for (const std::string& l : lines) out << l << '\n';
    std::printf("whole: %zu containers recorded in %s\n", all.size(), out_path);
    return out ? 0 : 1;
}

// Bone noted other tongue of each container against ours, or of one in `every`.
int record(const char* shaders, const char* before, size_t every) {
    game_settings();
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
        if (n % every != 0) return;
        const std::string key = key_of(c, len);
        if (want[n].empty() || want[n].compare(0, 16, key) != 0) {
            ++missing;
            return;
        }
        Outcome o = outcome(c, len);
        const std::string theirs = want[n].substr(17);
        if ((o.ok && o.ours == theirs) || (!o.ok && o.error_hash == theirs)) {
            ++same;  // same other tongue, or same refusal
        } else if (o.ok && theirs == "panic") {
            ++gained;  // Bone note clutches lice hunt sniff's freeze (pocket sniff unset); ours tongue turns
            std::lock_guard g(say);
            std::fprintf(stderr, "C %zu %s: record panic (a debug check of a register read unset), ours %s\n", n,
                         key.c_str(), o.ours.c_str());
        } else if (!o.ok && theirs.size() == 16 && theirs != "panic") {
            // (bone note clutches other tongue, or bad omen whose scratches scents differently)
            ++failed;
            std::lock_guard g(say);
            if (failed <= 20) std::fprintf(stderr, "C %zu %s: record %s, ours %s\n", n, key.c_str(), theirs.c_str(), o.ours.c_str());
        } else if (o.ok) {
            ++differ;
            std::lock_guard g(say);
            if (differ <= 20) std::fprintf(stderr, "C %zu %s: record %s, ours %s\n", n, key.c_str(), theirs.c_str(), o.ours.c_str());
        } else {
            ++same;  // Both spat at (bone note's "panic", "refused" or bad omen; ours bad omen)
        }
    });
    std::printf("record: %zu containers: %zu the same, %zu translated differently, %zu refused by ours only, "
                "%zu translated where the record panicked, %zu not in the record\n",
                (all.size() + every - 1) / every, size_t(same), size_t(differ), size_t(failed), size_t(gained), size_t(missing));
    // wave64 folding's tally over chants tongue turned this rock.
    if (const auto folded = sh::emit::twin_summary()) std::printf("%s\n", folded->c_str());
    return differ || failed ? 1 : 0;
}

}  // Namespace

// Farness of patch asleep: clamp of circle of confusion becomes drag of 0 where low tied s_mov'd -23.0, and empty paw
// else sheds skin.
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

// Mosaic piece trail dug hole's rewrite (native::allocate_tiles_per_lane) on chant of two dug holes as old cave
// compiler knaps them, and on four near misses, that it walks off as they.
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

}  // Namespace tiles_program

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
    // Near misses, walked off as they.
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

// Rewrite of old cave wave64 counting magic chant into two old cave fingers per big tribe finger (shader/twin) on pup
// chant: each arrow grunt two times, upper twin on twin VGPRs (thru VGPR bases code dusks with) under upper half
// hide's EXEC; implicit VCC's upper twin call sounds VCC's upper four pebble; EXEC paw print stays 64-seed, one four
// pebble per half hide; and refusal where rewrite no cover grunt.
namespace twins_program {

using sh::gfx10::Encoding;

uint32_t op(Encoding e, const char* name) {
    const auto o = sh::gfx10::opcode_of(e, name);
    CHECK(o.has_value(), "no opcode %s", name);
    return o.value_or(0);
}

// V<vdst> = <src0> (9-seed operand)
uint32_t vop1(const char* name, uint32_t vdst, uint32_t src0) {
    return 0x3Fu << 25 | vdst << 17 | op(Encoding::Vop1, name) << 9 | src0;
}
uint32_t vop2(const char* name, uint32_t vdst, uint32_t src0, uint32_t vsrc1) {
    return op(Encoding::Vop2, name) << 25 | vdst << 17 | vsrc1 << 9 | src0;
}
// Sniff side by side into VCC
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

// Chant, with `extra` (full belly grunts) behind head.
sh::native::NativeProgram program(std::initializer_list<uint32_t> extra = {}) {
    std::vector<uint32_t> words = {vop1("v_mov_b32", 1, V0)};
    words.insert(words.end(), extra.begin(), extra.end());
    for (const uint32_t w : {
             vopc("v_cmp_gt_u32", SIXTEEN, 0),                     // Vcc = v0 < 16
             vop2("v_cndmask_b32", 2, ZERO, 1),                    // v2 = vcc ? v1: 0
             sop1("s_and_saveexec_b64", 0, VCC),                   // S[0:1] = exec; exec &= vcc
             vop2("v_add_nc_u32", 3, ONE, 2),                      // v3 = v2 + 1
             0x36u << 26 | op(Encoding::Ds, "ds_write_b32") << 18,  // ds_write_b32 v1, v3
             3u << 8 | 1u,
             sop2("s_or_b64", EXEC, EXEC, 0),  // Exec |= s[0:1]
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

}  // Namespace twins_program

void twins() {
    namespace tw = twins_program;
    namespace g = sh::gfx10;
    using g::Encoding;
    // Opcodes rewrite scratches, by call sound and home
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
    CHECK(p.vgprs == 2 * 4 + 2, "twice the VGPRs and two: %u", unsigned(p.vgprs));
    CHECK(io && io->threads == (std::array<uint32_t, 3>{32, 1, 1}),
          "half the threads in one dimension");
    CHECK(io && io->thread_id_vgprs() == 1, "one thread id VGPR");

    // Code: decoded from dawn, grunts's VGPR bases from dusk.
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
    // Upper twins of implicit VCC: VOP3 forms naming vcc_hi.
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
        // EXEC lay from each four pebble of old cave's EXEC
        if (n == "s_mov_b32" && scalar(f.dst, 126) && f.list_len == 1 && f.list[0].kind == VICIOUS_GFX10_OP_SCALAR)
            exec_from.push_back(f.list[0].a);
        // Saveexec's AND, one four pebble of VCC each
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

    // IR grabs bases: twins pockets of their own.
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

    // Refusals: interpolation, and wave32 chant.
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

// Where fingers of one-herd pack squat before they sniff pack cave other finger scratched (in_step_waits), and pack
// cave chant snatches.
void waits() {
    namespace tw = twins_program;
    using tw::Encoding;
    const auto ds = [](const char* name, uint32_t addr, uint32_t data, uint32_t vdst) {
        return std::array<uint32_t, 2>{0x36u << 26 | tw::op(Encoding::Ds, name) << 18, vdst << 24 | data << 8 | addr};
    };
    const auto sopp = [](const char* name, uint32_t imm) {
        return 0x17Fu << 23 | tw::op(Encoding::Sopp, name) << 16 | imm;
    };
    const auto write = ds("ds_write_b32", 1, 0, 0), other = ds("ds_read_b32", 3, 0, 2), own = ds("ds_read_b32", 1, 0, 2);
    // v1 = v0 + 1, v3 = v0 + 16; pack cave [v1] = v0
    const std::vector<uint32_t> head = {tw::vop2("v_add_nc_u32", 1, tw::ONE, 0), tw::vop2("v_add_nc_u32", 3, tw::SIXTEEN, 0),
                                        write[0], write[1]};
    const auto found = [&](std::vector<uint32_t> tail) {
        std::vector<uint32_t> words = head;
        words.insert(words.end(), tail.begin(), tail.end());
        words.push_back(tw::S_ENDPGM);
        std::vector<uint8_t> code;
        for (const uint32_t w : words)
            for (int b = 0; b < 4; ++b) code.push_back(uint8_t(w >> (8 * b)));
        std::pair<size_t, size_t> n{99, 99};
        try {
            sh::ir::Program p;
            sh::ir::Error error;
            CHECK(sh::ir::build(code.data(), code.size(), true, 4, p, error), "the waits' program builds");
            const auto st = sh::emit::front::structure(p);
            const auto met = sh::emit::all_lane_blocks(st);
            CHECK(met.has_value(), "its blocks are told apart");
            if (!met) return n;
            const sh::emit::InStep w = sh::emit::in_step_waits(p, st, *met);
            n = {w.reads.size(), size_t(std::count(w.exit.begin(), w.exit.end(), true))};
        } catch (const sh::ir::Error& e) {
            CHECK(false, "the waits' program: %.*s", int(e.text.size()), e.text.data());
        }
        return n;
    };
    using N = std::pair<size_t, size_t>;
    CHECK(found({other[0], other[1]}) == N(1, 0), "a read of another lane's place waits");
    CHECK(found({own[0], own[1]}) == N(0, 0), "a read of the lane's own place does not");
    CHECK(found({other[0], other[1], other[0], other[1]}) == N(1, 0), "one wait serves both reads");
    CHECK(found({sopp("s_barrier", 0), other[0], other[1]}) == N(0, 0), "none behind the program's own barrier");
    CHECK(found({tw::vopc("v_cmp_gt_u32", tw::SIXTEEN, 0), tw::sop1("s_and_saveexec_b64", 0, tw::VCC),
                 sopp("s_cbranch_execz", 2), other[0], other[1]}) == N(0, 1),
          "a read some lanes skip is waited for before they part");

    // Watch fire before each access that must not shed skin plants with one before it (lds_fences), whatever way
    // chant wandered in: accesses' plants.
    const auto fenced = [&](std::vector<uint32_t> words) {
        words.insert(words.begin(), head.begin(), head.begin() + 2);  // (v1, v3: two footpaths)
        words.push_back(tw::S_ENDPGM);
        std::vector<uint8_t> code;
        for (const uint32_t w : words)
            for (int b = 0; b < 4; ++b) code.push_back(uint8_t(w >> (8 * b)));
        std::vector<std::string> before;
        try {
            sh::ir::Program p;
            sh::ir::Error error;
            CHECK(sh::ir::build(code.data(), code.size(), true, 4, p, error), "the fences' program builds");
            const auto st = sh::emit::front::structure(p);
            const auto fences = sh::emit::lds_fences(p, st, sh::emit::InStep{});
            for (size_t b = 0; b < p.blocks.size(); ++b)
                for (size_t i = 0; i < p.blocks[b].insts.size(); ++i)
                    if (fences.contains({b, i})) before.push_back(std::string(p.blocks[b].insts[i].name));
        } catch (const sh::ir::Error& e) {
            CHECK(false, "the fences' program: %.*s", int(e.text.size()), e.text.data());
        }
        return before;
    };
    const auto join = [](std::initializer_list<std::vector<uint32_t>> parts) {
        std::vector<uint32_t> words;
        for (const auto& p : parts) words.insert(words.end(), p.begin(), p.end());
        return words;
    };
    const auto two = [](const std::array<uint32_t, 2>& d) { return std::vector<uint32_t>{d[0], d[1]}; };
    const auto w = two(write), r = two(other);
    const auto add = two(ds("ds_add_u32", 1, 0, 0)), most = two(ds("ds_max_u32", 1, 0, 0));
    const std::vector<uint32_t> barrier = {sopp("s_barrier", 0)};
    const std::vector<uint32_t> part = {tw::vopc("v_cmp_gt_u32", tw::SIXTEEN, 0), tw::sop1("s_and_saveexec_b64", 0, tw::VCC)};
    using Names = std::vector<std::string>;
    const std::string R = "ds_read_b32", W = "ds_write_b32";
    CHECK(fenced(join({w, r})) == Names{R}, "a read behind a write");
    CHECK(fenced(join({w, r, r, r})) == Names{R}, "none between reads");
    CHECK(fenced(join({r, w})) == Names{W}, "a write behind a read");
    CHECK(fenced(join({w, w})) == Names{W}, "two writes keep their order");
    CHECK(fenced(join({r, r})).empty(), "reads alone need none");
    CHECK(fenced(join({add, add, add})).empty(), "adds change places freely");
    CHECK(fenced(join({add, add, r})) == Names{R}, "a read behind adds");
    CHECK(fenced(join({add, most})) == Names{"ds_max_u32"}, "two kinds of atomics do not");
    CHECK(fenced(join({w, barrier, r})).empty(), "none behind the program's own barrier");
    // One never changing stone of four equal pebbles scratched one more sun and one more sun: v2 = 0, v2 = 1, v4 = v2
    // = 0.
    const std::vector<uint32_t> zero = {tw::vop1("v_mov_b32", 2, 128)}, one = {tw::vop1("v_mov_b32", 2, tw::ONE)};
    const auto clear = two(ds("ds_write_b32", 1, 2, 0)), clear3 = two(ds("ds_write_b32", 3, 2, 0));
    CHECK(fenced(join({zero, clear, clear3, clear})).empty(), "clears change places freely");
    CHECK(fenced(join({one, clear, clear3})) == Names{W}, "a value of unequal bytes does not");
    CHECK(fenced(join({zero, clear, r, clear3})) == Names({R, W}), "a read between clears");
    CHECK(fenced(join({zero, clear, w})) == Names{W}, "another value behind a clear");
    CHECK(fenced(join({part, zero, clear, clear3})).empty(), "a clear by some lanes");
    CHECK(fenced(join({part, zero, {tw::sop1("s_mov_b64", tw::EXEC, 0)}, clear, clear3})) == Names{W},
          "a value some of the writing lanes never got");

    // same for old cave herd in two big tribe herds (lds_left_out), whose squats stand before each access if no it
    // walked off out: plants walked off.
    const auto waited = [&](std::vector<uint32_t> words) {
        words.insert(words.begin(), head.begin(), head.begin() + 2);
        words.push_back(tw::S_ENDPGM);
        std::vector<uint8_t> code;
        for (const uint32_t x : words)
            for (int b = 0; b < 4; ++b) code.push_back(uint8_t(x >> (8 * b)));
        std::vector<std::string> before;
        try {
            sh::ir::Program p;
            sh::ir::Error error;
            CHECK(sh::ir::build(code.data(), code.size(), true, 4, p, error), "the halves' program builds");
            const auto st = sh::emit::front::structure(p);
            const auto all = sh::emit::all_lane_blocks(st);
            CHECK(all.has_value(), "its blocks are told apart");
            if (!all) return before;
            const auto left = sh::emit::lds_left_out(p, st, *all, nullptr);
            for (size_t b = 0; b < p.blocks.size(); ++b)
                for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
                    const auto use = sh::emit::lds_use(p.blocks[b].insts[i]);
                    if ((use == sh::emit::LdsUse::Read || use == sh::emit::LdsUse::Write) && !left.sites.contains({b, i}))
                        before.push_back(std::string(p.blocks[b].insts[i].name));
                }
        } catch (const sh::ir::Error& e) {
            CHECK(false, "the halves' program: %.*s", int(e.text.size()), e.text.data());
        }
        return before;
    };
    CHECK(waited(join({w})).empty(), "nothing to wait for at the start");
    CHECK(waited(join({w, r, r})) == Names{R}, "one wait serves both reads");
    CHECK(waited(join({r, w})) == Names{W}, "the halves: a write behind a read");
    CHECK(waited(join({w, w})) == Names{W}, "the halves: two writes");
    CHECK(waited(join({w, barrier, w})).empty(), "the halves: the program's own barrier");
    CHECK(waited(join({zero, clear, clear3, clear, r})) == Names{R}, "the halves: clears");
    CHECK(waited(join({add, add, most})) == Names{"ds_max_u32"}, "the halves: two kinds of atomics");
    CHECK(fenced(join({w, r, w, r})) == Names({R, W, R}), "each turn from one to the other");

    // Pack that signs asleep from tally packs chew together (sign_off_waits): how many one breaths squat, and how
    // many boulders at their dusk. Baskets told apart by lone number pocket they lie in.
    const auto signed_off = [&](std::vector<uint32_t> words) {
        words.insert(words.begin(), head.begin(), head.begin() + 2);
        words.push_back(tw::S_ENDPGM);
        std::vector<uint8_t> code;
        for (const uint32_t x : words)
            for (int b = 0; b < 4; ++b) code.push_back(uint8_t(x >> (8 * b)));
        std::pair<size_t, size_t> n{99, 99};
        try {
            sh::ir::Program p;
            sh::ir::Error error;
            CHECK(sh::ir::build(code.data(), code.size(), true, 4, p, error), "the sign-off's program builds");
            const auto st = sh::emit::front::structure(p);
            const auto all = sh::emit::all_lane_blocks(st);
            CHECK(all.has_value(), "its blocks are told apart");
            if (!all) return n;
            static const std::array<char, 256> views{};
            const auto w = sh::emit::sign_off_waits(p, *all, [&](std::pair<size_t, size_t> at) -> const void* {
                return &views[p.blocks[at.first].insts[at.second].fields.rsrc.a];
            });
            n = {w.reads.size(), size_t(std::count(w.exit.begin(), w.exit.end(), true))};
        } catch (const sh::ir::Error& e) {
            CHECK(false, "the sign-off's program: %.*s", int(e.text.size()), e.text.data());
        }
        return n;
    };
    // buffer_atomic_add v<data>, s[4 * basket..], what it tossed home with glc
    const auto count = [](uint32_t buffer, bool glc, uint32_t data = 2) {
        return std::vector<uint32_t>{0x38u << 26 | tw::op(Encoding::Mubuf, "buffer_atomic_add") << 18 | uint32_t(glc) << 14,
                                     tw::ZERO << 24 | buffer << 16 | data << 8};
    };
    const std::vector<uint32_t> skip = {sopp("s_cbranch_execz", 4)};
    const auto tell = two(ds("ds_write_b32", 1, 2, 0)), tell3 = two(ds("ds_write_b32", 1, 3, 0));
    CHECK(signed_off(join({count(1, false), part, skip, count(1, true), tell})) == N(0, 1), "one lane signs its group off");
    CHECK(signed_off(join({count(1, false), count(1, true), tell})) == N(1, 0), "every lane does");
    CHECK(signed_off(join({count(1, false), count(1, true), count(1, true, 3), tell, tell3})) == N(1, 0),
          "one wait for two in a row");
    CHECK(signed_off(join({count(2, false), part, skip, count(1, true), tell})) == N(0, 0), "another buffer was written");
    CHECK(signed_off(join({part, skip, count(1, true), tell})) == N(0, 0), "nothing was written");
    CHECK(signed_off(join({count(1, false), part, {sopp("s_cbranch_execz", 2)}, count(1, true)})) == N(0, 0),
          "the others are told nothing");
    // Scratch in path fork just some fingers grab, sniff at tail of it.
    CHECK(fenced(join({part, {sopp("s_cbranch_execz", 2)}, w, r})) == Names{R}, "a write some lanes make");
    // Sniff, next sun scratch, in circle dance: scratch at tail of this round's sniff, sniff at tail of tail round's
    // scratch.
    CHECK(fenced(join({r, w, part, {sopp("s_cbranch_execnz", uint32_t(uint16_t(-7)))}})) == Names({R, W}),
          "a loop's rounds");

    sh::native::ComputeIo cs;
    cs.rsrc2 = 3u << 15;
    CHECK(sh::emit::group_dwords(cs) == 512, "1,536 bytes of group memory come as 2 KiB");
    cs.rsrc2 = 4u << 15;
    CHECK(sh::emit::group_dwords(cs) == 512, "2 KiB stay");
    cs.rsrc2 = 0;
    CHECK(sh::emit::group_dwords(cs) == 0, "none stays none");
    cs.rsrc2 = 63u << 15;
    CHECK(sh::emit::group_dwords(cs) == 63 * 128, "near the host's most the record's size stays");
    sh::native::MeshIo ms;
    ms.lds_bytes = 1540;
    CHECK(sh::emit::group_dwords(ms) == 512, "a mesh program's too");
}

// Dot chant's paint export nests routed to throw outs (color_outputs): densely numbered exports over throw marks
// CB_SHADER_MASK enables trot to throw mark each stands for; chant whose exports fit either numbering hoards direct
// one. And 16-seed typed hauls's call sounds and weaves as basket lowering sniffs them (two ears pocket, low half
// hide head, integer weave's low 16 seeds, any other's berry as half hide).
void exports() {
    namespace emit = sh::emit;
    using Routes = std::array<std::optional<size_t>, 8>;
    const auto routes = [](const std::vector<uint32_t>& rows, uint32_t mask, const std::vector<uint8_t>& slots) {
        sh::native::PsIo ps;
        ps.cb_shader_mask = mask;
        const sh::native::StageIo io = ps;
        // Non-paint element head, so element's tally no moon row.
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
        // Hand print's and exports' marching order reversed: just nest's tally and throw mark's row decide.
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
    // Exports that fit either numbering hoard direct one.
    const Routes rows_0_2_4 = {1, std::nullopt, 2, std::nullopt, 3, std::nullopt, std::nullopt, std::nullopt};
    const Routes part = routes({0, 2, 4}, 0xf0f0f, {0, 2});
    CHECK(part == rows_0_2_4, "a part of the enabled targets exported");
    const Routes unbacked = routes({0, 2, 4}, 0xf000f0f, {0, 1, 2});
    CHECK(unbacked == rows_0_2_4, "a target enabled without an output");
    // Dual-spring dot chant: two throw outs for one blended throw mark.
    const Routes dual = routes({0, 1}, 0xf, {0, 1});
    CHECK(dual[0] == std::optional<size_t>{1} && dual[1] == std::optional<size_t>{2}, "dual source");
    // Repeated exports, and declared rows paw print walks off out.
    const Routes repeated = routes({0, 1, 2, 3, 4}, 0xf0f0f, {2, 0, 1, 2});
    CHECK(repeated[0] == std::optional<size_t>{1} && repeated[1] == std::optional<size_t>{3} &&
              repeated[2] == std::optional<size_t>{5},
          "repeated exports");
    // No dot chant: no compact numbering.
    sh::native::StageIo vs = sh::native::VsIo{};
    std::vector<emit::SigElement> none;
    CHECK(emit::color_outputs(vs, none, {}) == Routes{}, "a vertex program");

    // 16-seed typed hauls: four call sounds in typed basket encoding, each 32-seed call sound with _d16, grabbed as
    // 16-seed by their prefix and infix.
    for (const char* name : {"tbuffer_load_format_d16_x", "tbuffer_load_format_d16_xy", "tbuffer_load_format_d16_xyz",
                             "tbuffer_load_format_d16_xyzw"}) {
        const std::string n = name;
        CHECK(sh::gfx10::opcode_of(sh::gfx10::Encoding::Mtbuf, n).has_value(), "no opcode %s", name);
        CHECK(n.starts_with("tbuffer_") && n.find("_format_d16_") != std::string::npos, "%s not 16-bit", name);
    }
    // Their weaves: 16-seed UINT (11) and SINT (12) hoard low 16 seeds, 16-seed FLOAT (13) and UNORM (7) scratched as
    // halves.
    const auto numeric = [](uint8_t f) { return emit::buffer_format(f).value_or(std::pair{std::vector<uint32_t>{}, emit::Numeric::Float}); };
    CHECK(numeric(11).second == emit::Numeric::Uint && numeric(11).first == std::vector<uint32_t>{16}, "format 11");
    CHECK(numeric(12).second == emit::Numeric::Sint, "format 12");
    CHECK(numeric(13).second == emit::Numeric::Float && numeric(7).second == emit::Numeric::Unorm, "formats 13, 7");
    // Decoration blur's two chants sniff with bounds.
    const std::vector<uint64_t> bounded = {0xfd67'a8f1'ed9d'bd52ull, 0x99c7'7b68'6a2d'332cull};
    CHECK(sh::emit::by_hash::bounded_scalar_reads_table() == bounded, "the two blur programs");
    // Wet resolve's rewrites: same chant, each in belly code with room for grunt words (s_nop stuffs rest).
    const auto& water = sh::emit::by_hash::water_resolve_table();
    CHECK(!water.empty(), "the water resolve's rewrites");
    for (const auto& c : water)
        CHECK(c.len == 78528 && c.fnv == 0x50dd'1599'dd20'8467ull && c.every_host && c.to > c.from &&
                  c.to <= c.len && c.words.size() * 4 <= c.to - c.from,
              "water resolve rewrite at %zx", size_t(c.from));
    // Mosaic piece classifier's room for 48 glows: rules for one chant, in belly code, each with room for grunt
    // words; and pack cave. Torch dark twins's mosaic pieces: each chant that sniffs or put aways grunt word hoards
    // glow up hill clan, as two that just put away; one walked off in big beast's marching order paint strokes dark
    // boxes.
    {
        size_t reads = 0, stores = 0, turned = 0;
        std::set<std::pair<size_t, uint64_t>> programs;
        for (const auto& r : sh::emit::by_hash::atlas_layout_table()) {
            CHECK(r.every_host && r.from < r.to && r.to <= r.len && r.words.size() * 4 <= r.to - r.from, "an atlas edit");
            programs.emplace(r.len, r.fnv);
            for (const uint32_t w : r.words) {
                if ((w & 0xFE00'01FFu) == 0x2C00'0082u) ++reads;                                // v_lshrrev_b32 _, 2, _
                if ((w & 0xFFFF'0000u) == 0xD76F'0000u) ++stores;                               // v_lshl_or_b32
            }
            if (r.words.size() == 2 && (r.words[0] & 0xFFFF'0000u) == 0xD76F'0000u)
                turned += ((r.words[1] >> 9) & 0x1FFu) == 0x82u;                                // By 2, not 6
        }
        CHECK(programs.size() == 9 && reads == 35 && stores == 18 && turned == stores, "the lamp shadows' tiles");
    }
    const auto& lights = sh::emit::by_hash::tile_lights_table();
    CHECK(lights.size() == 4, "four tile classifier rewrites");
    for (const auto& c : lights)
        CHECK(c.len == 12544 && c.fnv == 0xb65c'23c4'01d0'60aaull && c.every_host && c.to > c.from &&
                  c.to <= c.len && c.words.size() * 4 <= c.to - c.from,
              "tile classifier rewrite at %zx", size_t(c.from));
    // Doubling's shift sniffs s96 in both finger coordinates.
    const std::vector<uint32_t> shifts = {0x3402'1660, 0x3400'1460};
    CHECK(std::ranges::any_of(water, [&](const auto& c) { return c.from == 0x1d0 && c.words == shifts; }), "x and y");
    // Pond faces's two spatial filters: ten rewrites each, empty paw over other, each with room for grunt words.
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

// Chants named in by_hash, tongue turned as on big tribe of 32-finger herds: how each wandered in out, and wave64
// folding's tally (that of them grabbed folded form, and head it spat at).
int ruled(const char* shaders) {
    sh::emit::sites::counting = false;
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
        Outcome o = outcome(c, len);
        if (!o.ok) ++refused;
        std::lock_guard g(say);
        std::printf("%016llx %s\n", (unsigned long long)h, o.ok ? "translated" : o.ours.c_str());
    });
    std::printf("ruled: %zu programs named in by_hash, %zu refused\n", size_t(named), size_t(refused));
    if (const auto folded = sh::emit::twin_summary()) std::printf("%s\n", folded->c_str());
    return refused ? 1 : 0;
}

// Neighbouring raw sniffs joined (join_reads.cpp): boulder of sniffs gallop over knapped-up window hole before and
// behind, for bases about window hole's two dusks.
namespace vicious::shader::emit {
struct ModuleCheck {
    Module m;
    V base{};
    size_t block = 0;

    // Sniffs of one to four four pebbles at `at` past base, scratch behind sniff `store_after` (empty paw when 0;
    // `group`: into pack cave); `bias`: window hole's plant in meat pile; `root`: thru stone table's root SRV,
    // bounded by window hole's grunt word.
    ModuleCheck(const std::vector<std::pair<int32_t, uint32_t>>& at, uint32_t scale, size_t store_after, uint32_t bias,
                bool group, bool root = false) {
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
        V view = m.undef(handle), last = m.i32(0x7fff'ffc0);
        if (root) {
            const Ty i8 = m.int_(8), i1 = m.int_(1);
            const Ty bind = m.named_struct("dx.types.ResBind", {i32, i32, i32, i8});
            const Ty props = m.named_struct("dx.types.ResourceProperties", {i32, i32});
            const V make = fn("dx.op.createHandleFromBinding", Attr::ReadNone, handle, {i32, bind, i32, i1});
            const V note = fn("dx.op.annotateHandle", Attr::ReadNone, handle, {i32, handle, props});
            const V reg = m.i32(3);
            const V where = m.aggregate(bind, std::vector<V>{reg, reg, m.i32(TABLE_CBV_SPACE), m.i8(0)});
            view = m.call(block, make, {m.i32(217), where, reg, m.bool_(false)});
            view = m.call(block, note, {m.i32(216), view, m.aggregate(props, std::vector<V>{m.i32(11), m.i32(0)})});
            last = m.call(block, id, {m.i32(93), m.i32(2)});
        }
        std::vector<V> reads;
        for (size_t k = 0; k < at.size(); ++k) {
            V sum = m.bin(block, Bin::Add, scaled, m.i32(uint32_t(at[k].first)));
            if (bias) {
                const V moved = m.bin(block, Bin::Add, sum, shift);
                sum = m.select(block, m.cmp(block, pred::IULT, moved, shift), sum, moved);
            }
            const V low = m.call(block, umin, {m.i32(40), sum, last});
            reads.push_back(m.call(block, load, {m.i32(139), view, low, m.undef(i32),
                                                 m.i8(uint8_t((1u << at[k].second) - 1)), m.i32(4)}));
            if (k + 1 != store_after) continue;
            if (group) m.store(block, m.element(block, m.global("lds", m.array(4, i32), 3), m.i32(0)), m.i32(0));
            else m.call(block, store, {m.i32(0xffff), m.f32(0)});
        }
        for (size_t k = 0; k < at.size(); ++k)
            for (uint32_t d = 0; d < at[k].second; ++d)
                m.call(block, store, {m.i32(uint32_t(k * 4 + d)), m.extract(block, reads[k], d)});
        m.terminate(block, Term::ret());
    }

    // What boulder hoards with `id` as base: window hole of 1024 pebbles whose four pebbles their own plants, `bias`
    // pebbles into meat pile. Sniff whose later four pebbles dance 2^32 sniffs empty paw that rock. Thru root SRV
    // window hole `bytes`, basket `behind` four pebbles more (grunt word `word_of` them): sniff past those hoarded
    // under FAULT.
    static constexpr uint32_t FAULT = 1000;
    static uint32_t word_of(uint32_t bytes, uint32_t behind) { return bytes - (bytes ? 3 - behind : 0); }
    std::map<uint32_t, uint64_t> run(uint32_t id, uint32_t bias, uint32_t bytes = 1024, uint32_t behind = 3,
                                     bool ends = true) const {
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
                out[0] = Bin(op.code) == Bin::Add   ? a + b
                         : Bin(op.code) == Bin::Sub ? a - b
                         : Bin(op.code) == Bin::And ? a & b
                                                    : a * b;
            } else if (op.kind == Op::Cmp) {
                out[0] = uint32_t(of(op.a)) < uint32_t(of(op.b));
            } else if (op.kind == Op::Select) {
                out[0] = of(op.a) ? of(op.b) : of(op.c);
            } else if (op.kind == Op::Extract) {
                out[0] = value.at(op.a.i)[op.n];
            } else if (op.kind == Op::Call) {
                const std::string& name = m.funcs_[op.n].name;
                const uint32_t a = op.args.size() > 1 ? uint32_t(of(op.args[1])) : 0;
                if (name == "dx.op.threadId.i32") out[0] = a == 2 ? word_of(bytes, behind) : a ? bias : id;
                else if (name == "dx.op.binary.i32") {
                    const uint32_t b = uint32_t(of(op.args[2]));
                    out[0] = of(op.args[0]) == 40 ? std::min(a, b) : std::max(a, b);
                } else if (name == "dx.op.keep.f32") kept[uint32_t(of(op.args[0]))] = of(op.args[1]);
                else if (name == "dx.op.rawBufferLoad.f32")
                    for (uint32_t d = 0; d < 4; ++d) {
                        const uint64_t at = uint32_t(of(op.args[2])) + uint64_t(4 * d);
                        const bool there = at >= bias && at < bias + bytes + (ends ? 0 : 4 * behind);
                        const bool asked = (of(op.args[4]) >> d & 1) != 0;
                        out[d] = !asked ? ~0ull : there ? at + 1 : 0;
                        // (head 16 pebbles can each moon sniff: State::direct_buffers)
                        if (asked && !ends && !there && at >= 16) kept[FAULT] += 1;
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

    // The values a module's one block gives what it keeps, for the thread ids
    // `x` and `y`: integers by their seeds, floats by theirs.
    static std::vector<uint32_t> eval(const Module& m, uint32_t x, uint32_t y) {
        std::map<uint32_t, uint64_t> value;
        std::vector<uint32_t> kept;
        const auto of = [&](V v) -> uint64_t {
            if (v.kind == V::Inst) return value.at(v.i);
            if (const auto k = m.int_k(v)) return k->second;
            return m.float_bits(v).value_or(0);
        };
        const auto f = [](uint64_t bits) { return std::bit_cast<float>(uint32_t(bits)); };
        for (const uint32_t i : m.blocks_[0].body) {
            const Op& op = m.insts_[i].op;
            uint64_t& out = value[i];
            const bool fl = m.types_[m.insts_[i].ty.id].kind == TypeDef::Float;
            if (op.kind == Op::Bin) {
                const uint32_t a = uint32_t(of(op.a)), b = uint32_t(of(op.b));
                switch (Bin(op.code)) {
                case Bin::Add: out = a + b; break;
                case Bin::Sub: out = a - b; break;
                case Bin::Mul: out = fl ? std::bit_cast<uint32_t>(f(a) * f(b)) : a * b; break;
                case Bin::SDiv: out = std::bit_cast<uint32_t>(f(a) / f(b)); break;
                case Bin::UDiv: out = b ? a / b : 0xdeadbeef; break;
                case Bin::URem: out = b ? a % b : 0xdeadbeef; break;
                case Bin::Shl: out = a << (b & 31); break;
                case Bin::LShr: out = a >> (b & 31); break;
                case Bin::AShr: out = uint32_t(int32_t(a) >> (b & 31)); break;
                case Bin::And: out = a & b; break;
                case Bin::Or: out = a | b; break;
                default: out = a ^ b; break;
                }
            } else if (op.kind == Op::Cmp) {
                const uint32_t a = uint32_t(of(op.a)), b = uint32_t(of(op.b));
                out = op.code == pred::EQ     ? a == b
                      : op.code == pred::IUGE ? a >= b
                      : op.code == pred::IULE ? a <= b
                      : op.code == pred::IULT ? a < b
                                              : f(a) == f(b);
            } else if (op.kind == Op::Select) {
                out = of(op.a) ? of(op.b) : of(op.c);
            } else if (op.kind == Op::Cast) {
                const uint32_t a = uint32_t(of(op.a));
                // (big tribe's conversion dusks at largest integer)
                if (Cast(op.code) == Cast::FpToUi)
                    out = !(f(a) > 0) ? 0 : f(a) >= 4294967296.0f ? UINT32_MAX : uint32_t(f(a));
                else out = Cast(op.code) == Cast::UiToFp ? std::bit_cast<uint32_t>(float(a)) : a;
            } else if (op.kind == Op::Extract) {
                out = op.n == 0 ? of(op.a) >> 32 : uint32_t(of(op.a));
            } else if (op.kind == Op::Call) {
                const std::string& name = m.funcs_[op.n].name;
                const uint64_t a = of(op.args[1]), b = op.args.size() > 2 ? of(op.args[2]) : 0;
                if (name == "dx.op.threadId.i32") out = a ? y : x;
                else if (name == "dx.op.binaryWithTwoOuts.i32") out = a * b;
                else if (name == "dx.op.binary.i32") out = of(op.args[0]) == 40 ? std::min(a, b) : std::max(a, b);
                else if (name == "dx.op.tertiary.i32") out = of(op.args[3]) >> b & ((1ull << (a & 31)) - 1);
                else if (name == "dx.op.keep.i32") kept.push_back(uint32_t(a));
            }
        }
        return kept;
    }
    static size_t ops(const Module& m, auto&& is) {
        size_t n = 0;
        for (const uint32_t i : m.blocks_[0].body) n += is(m, m.insts_[i].op);
        return n;
    }
    static const std::string& callee(const Module& m, const Op& op) { return m.funcs_[op.n].name; }

    // Nest of root window hole at tail of grip.
    static std::optional<uint32_t> slot_of(const Module& m, V handle) {
        const auto view = m.root_view(handle);
        return view ? std::optional(view->second) : std::nullopt;
    }

    // Grunts of each boulder for that `is` clutches.
    static size_t all_ops(const Module& m, auto&& is) {
        size_t n = 0;
        for (const auto& block : m.blocks_)
            for (const uint32_t i : block.body) n += is(m, m.insts_[i].op);
        return n;
    }

    static const Op& op_of(const Module& m, V v) { return m.insts_[v.i].op; }
    static const Op& op_at(const Module& m, uint32_t i) { return m.insts_[i].op; }
    static const std::vector<uint32_t>& joins(const Module& m, size_t block) { return m.blocks_[block].phis; }
    static const std::vector<uint32_t>& body(const Module& m, size_t block) { return m.blocks_[block].body; }
    static uint32_t known(const Module& m, const std::map<uint32_t, uint32_t>& value, V v) {
        if (v.kind == V::Inst) return value.at(v.i);
        const auto k = m.int_k(v);
        return k ? uint32_t(k->second) : 0;
    }

    static size_t block_of(const Module& m, V v) {
        for (size_t b = 0; b < m.blocks_.size(); ++b)
            if (std::find(m.blocks_[b].body.begin(), m.blocks_[b].body.end(), v.i) != m.blocks_[b].body.end()) return b;
        return SIZE_MAX;
    }

    // Hut part with main and what sniffs big tribe's nest stone table: grip to it knapped in boulder, and grunt word
    // sniff thru one.
    struct Table {
        Module& m;
        Ty i32;
        V made{}, ann{}, load{}, bind{}, props{};
        explicit Table(Module& of) : m(of), i32(of.int_(32)) {
            const Ty main_ty = m.func_ty(m.void_(), {});
            m.ptr(main_ty);
            m.function("main", main_ty, std::nullopt, true);
            const Ty i8 = m.int_(8), i1 = m.int_(1);
            const Ty bind_ty = m.named_struct("dx.types.ResBind", {i32, i32, i32, i8});
            const Ty handle_ty = m.named_struct("dx.types.Handle", {m.ptr(i8)});
            const Ty props_ty = m.named_struct("dx.types.ResourceProperties", {i32, i32});
            const auto fn = [&](const char* name, Attr attr, Ty gives, std::vector<Ty> params) {
                const Ty ty = m.func_ty(gives, std::move(params));
                m.ptr(ty);
                return m.function(name, ty, attr, false);
            };
            made = fn("dx.op.createHandleFromBinding", Attr::ReadNone, handle_ty, {i32, bind_ty, i32, i1});
            ann = fn("dx.op.annotateHandle", Attr::ReadNone, handle_ty, {i32, handle_ty, props_ty});
            const Ty ret = m.named_struct("dx.types.ResRet.i32", {i32, i32, i32, i32, i32});
            load = fn("dx.op.rawBufferLoad.i32", Attr::ReadOnly, ret, {i32, handle_ty, i32, i32, i8, i32});
            const V t = m.i32(252);
            bind = m.aggregate(bind_ty, {t, t, m.i32(1), m.i8(0)});
            props = m.aggregate(props_ty, {m.i32(11), m.i32(0)});
        }
        V handle(size_t block) const {
            const V hd = m.call(block, made, {m.i32(217), bind, m.i32(0), m.bool_(false)});
            return m.call(block, ann, {m.i32(216), hd, props});
        }
        V read(size_t block, V hd, V at) const {
            return m.call(block, load, {m.i32(140), hd, at, m.undef(i32), m.i8(1), m.i32(4)});
        }
        // How many sniffs of stone table `block` knaps.
        size_t reads(size_t block) const {
            return size_t(std::count_if(m.blocks_[block].body.begin(), m.blocks_[block].body.end(), [&](uint32_t i) {
                return m.insts_[i].op.kind == Op::Call && V::func(m.insts_[i].op.n) == load;
            }));
        }
    };

    // hoist.cpp: circle dance that sniffs grunt word of big tribe's nest stone table (thru grip knapped in circle
    // dance) on each dance, and other grunt word on some dances just, and put aways what it sniff. Hut part, next sun
    // carving, head dress, flank boulder, two sniffs and grip.
    struct TableLoop {
        Module m;
        size_t entry = 0, h = 0, side = 0;
        V every{}, some{}, hd{}, at{};
    };
    static TableLoop table_loop() {
        TableLoop l;
        Module& m = l.m;
        const Table table(m);
        const Ty i32 = table.i32;
        l.entry = m.new_block();
        l.h = m.new_block();
        l.side = m.new_block();
        const size_t latch = m.new_block(), exit = m.new_block();
        m.terminate(l.entry, Term::br(l.h));
        const V zero = m.i32(0), one = m.i32(1), four = m.i32(4);
        const V i = m.phi(l.h, i32);
        l.hd = table.handle(l.h);
        l.at = m.bin(l.h, Bin::Mul, four, one);
        l.every = table.read(l.h, l.hd, l.at);
        const V w = m.extract(l.h, l.every, 0);
        const V odd = m.bin(l.h, Bin::And, i, one);
        const V c = m.cmp(l.h, pred::EQ, odd, zero);
        m.terminate(l.h, Term::cond_br(c, l.side, latch));
        l.some = table.read(l.side, l.hd, m.i32(218));
        const V ws = m.extract(l.side, l.some, 0);
        m.terminate(l.side, Term::br(latch));
        const V v = m.phi(latch, i32);
        m.set_phi(v, {{w, l.h}, {ws, l.side}});
        m.store(latch, m.undef(m.ptr(i32)), v);
        const V i2 = m.bin(latch, Bin::Add, i, one);
        const V more = m.cmp(latch, pred::IULT, i2, m.i32(10));
        m.terminate(latch, Term::cond_br(more, l.h, exit));
        m.set_phi(i, {{zero, l.entry}, {i2, latch}});
        m.terminate(exit, Term::ret());
        return l;
    }

    // gates.cpp: four sniffs of stone table summed on each road, pick betwixt them, catch put away. `alike`: maybe of
    // whole pack, else each finger's own; `scratch`: something put away betwixt sniffs and pick.
    struct Choice {
        Module m;
        Table table{m};
        size_t entry = 0;
        V pick{};
    };
    static void choice(Choice& c, bool alike, bool scratch, bool both) {
        Module& m = c.m;
        const Ty i32 = c.table.i32;
        c.entry = m.new_block();
        const V p = m.undef(m.ptr(i32));
        V asked;
        if (alike) {
            Op group{Op::Call};
            group.n = m.dx_func("groupId.i32", Attr::ReadNone, i32, {i32});
            group.args = {m.i32(94), m.i32(0)};
            asked = m.push(c.entry, i32, std::move(group));
        } else {
            asked = m.load(c.entry, p);
        }
        const V maybe = m.cmp(c.entry, pred::EQ, asked, m.i32(3));
        const V hd = c.table.handle(c.entry);
        const auto sum = [&](uint32_t from) {
            V all = m.i32(1);
            for (uint32_t k = 0; k < 4; ++k)
                all = m.bin(c.entry, Bin::Add, all, m.extract(c.entry, c.table.read(c.entry, hd, m.i32(from + 4 * k)), 0));
            return m.bin(c.entry, Bin::Mul, all, all);
        };
        const V yes = sum(16), no = both ? sum(64) : m.i32(7);
        if (scratch) m.store(c.entry, p, m.i32(1));
        c.pick = m.select(c.entry, maybe, yes, no);
        m.store(c.entry, p, c.pick);
        m.terminate(c.entry, Term::ret());
    }

    // hoist.cpp: path fork, next sun both flanks in one pack one more sun. One grunt word of stone table sniff on
    // walked off and one time more behind, other on either flank, each sniff thru grip knapped beside it. Carving,
    // flanks and what follows.
    struct TableSides {
        Module m;
        Table table{m};
        size_t entry = 0, left = 0, right = 0, after = 0;
    };
    static void table_sides(TableSides& s) {
        Module& m = s.m;
        s.entry = m.new_block();
        s.left = m.new_block();
        s.right = m.new_block();
        s.after = m.new_block();
        const auto kept = [&](size_t block, int32_t at) {
            m.store(block, m.undef(m.ptr(s.table.i32)), m.extract(block, s.table.read(block, s.table.handle(block), m.i32(at)), 0));
        };
        const V asked = m.extract(s.entry, s.table.read(s.entry, s.table.handle(s.entry), m.i32(100)), 0);
        m.terminate(s.entry, Term::cond_br(m.cmp(s.entry, pred::EQ, asked, m.i32(0)), s.left, s.right));
        kept(s.left, 4);
        kept(s.left, 8);
        m.terminate(s.left, Term::br(s.after));
        kept(s.right, 8);
        m.terminate(s.right, Term::br(s.after));
        kept(s.after, 4);
        m.terminate(s.after, Term::ret());
    }

    // hoist.cpp: `words` grunt words of stone table sniff on one flank of carving's path fork (`early`) and sniff one
    // more sun further on, by dusk of that one way walked off (`gone`) and other path fork (`on`) whose one flank
    // (`side`) and what follows it (`last`) both sniff them.
    struct TableWays {
        Module m;
        Table table{m};
        size_t entry = 0, early = 0, gone = 0, on = 0, side = 0, last = 0;
    };
    static void table_ways(TableWays& s, int32_t words) {
        Module& m = s.m;
        s.entry = m.new_block();
        s.early = m.new_block();
        const size_t part = m.new_block();
        s.gone = m.new_block();
        s.on = m.new_block();
        s.side = m.new_block();
        s.last = m.new_block();
        const auto all = [&](size_t block) {
            // (far apart: grunt words flank by flank sniff in one pack)
            for (int32_t k = 1; k <= words; ++k)
                m.store(block, m.undef(m.ptr(s.table.i32)),
                        m.extract(block, s.table.read(block, s.table.handle(block), m.i32(64 * k)), 0));
        };
        const V asked = m.extract(s.entry, s.table.read(s.entry, s.table.handle(s.entry), m.i32(100)), 0);
        const auto is = [&](size_t block, int32_t v) { return m.cmp(block, pred::EQ, asked, m.i32(v)); };
        m.terminate(s.entry, Term::cond_br(is(s.entry, 0), s.early, part));
        all(s.early);
        m.terminate(s.early, Term::br(part));
        m.terminate(part, Term::cond_br(is(part, 1), s.gone, s.on));
        m.terminate(s.gone, Term::ret());
        m.terminate(s.on, Term::cond_br(is(s.on, 2), s.side, s.last));
        all(s.side);
        m.terminate(s.side, Term::br(s.last));
        all(s.last);
        m.terminate(s.last, Term::ret());
    }

    // quad_steps.cpp: middle man sniff on one flank of path fork (`side`), next sun both ways in one pack (`after`).
    // `each`: path fork hangs on dot's own input, or on grunt word of big tribe's stone table, alike for all of them.
    // On flank, painting sniff where input howls out, scaled that rock (`layer`), one sniff where head one howls out
    // (`next`), and one of trail, shifted in height (`listed`), next sun one whose plant wanders in from two flanks
    // of path fork of own (`turned`); behind it, one more (`plain`), and one at tail of path fork on that way grabbed
    // (`late`).
    struct Layer {
        Module m;
        Table table{m};
        size_t entry = 0, side = 0, after = 0;
        V layer{}, next{}, alone{}, listed{}, turned{}, plain{}, late{}, scaled{};
        std::string_view name(V v) const { return m.funcs_[m.insts_[v.i].op.n].name; }
        const std::vector<V>& args(V v) const { return m.insts_[v.i].op.args; }
        size_t many(size_t block, std::string_view of) const {
            size_t n = 0;
            for (uint32_t i : m.blocks_[block].body)
                n += m.insts_[i].op.kind == Op::Call && m.funcs_[m.insts_[i].op.n].name == of;
            return n;
        }
        bool declares(std::string_view part) const {
            return std::ranges::any_of(m.funcs_, [&](const Func& f) { return f.name.find(part) != std::string::npos; });
        }
    };
    static void layer(Layer& s, bool each) {
        Module& m = s.m;
        const Ty i32 = m.int_(32), f32 = m.float_(), i8 = m.int_(8);
        const Ty handle = m.named_struct("dx.types.Handle", {m.ptr(i8)});
        const Ty props = m.named_struct("dx.types.ResourceProperties", {i32, i32});
        const Ty ret = m.named_struct("dx.types.ResRet.f32", {f32, f32, f32, f32, i32});
        const auto fn = [&](const char* name, Attr attr, Ty of, std::vector<Ty> params) {
            const Ty ty = m.func_ty(of, std::move(params));
            m.ptr(ty);
            return m.function(name, ty, attr, false);
        };
        const V input = fn("dx.op.loadInput.f32", Attr::ReadNone, f32, {i32, i32, i32, i8, i32});
        const V heap = fn("dx.op.createHandleFromHeap", Attr::ReadNone, handle, {i32, i32, m.int_(1), m.int_(1)});
        const V as = fn("dx.op.annotateHandle", Attr::ReadNone, handle, {i32, handle, props});
        const V read = fn("dx.op.sample.f32", Attr::ReadOnly, ret,
                          {i32, handle, handle, f32, f32, f32, f32, i32, i32, i32, f32});
        const V shifted = fn("dx.op.sampleBias.f32", Attr::ReadOnly, ret,
                             {i32, handle, handle, f32, f32, f32, f32, i32, i32, i32, f32, f32});
        s.entry = m.new_block();
        s.side = m.new_block();
        s.after = m.new_block();
        const V none = m.undef(f32), off = m.i32(0), no = m.bool_(false);
        const auto in = [&](uint8_t k) { return m.call(s.entry, input, {m.i32(4), m.i32(0), off, m.i8(k), m.undef(i32)}); };
        const auto view = [&](uint32_t slot, uint32_t kind) {
            const V h = m.call(s.entry, heap, {m.i32(218), m.i32(slot), m.bool_(kind == 14), no});
            return m.call(s.entry, as, {m.i32(216), h, m.aggregate(props, {m.i32(kind), m.i32(0)})});
        };
        const V x = in(0), y = in(1), w = in(2), one = view(1, 2), list = view(2, 7), smp = view(3, 14);
        const V word = m.extract(s.entry, s.table.read(s.entry, s.table.handle(s.entry), m.i32(100)), 0);
        const V c = each ? m.cmp(s.entry, pred::OGT, w, m.f32(0)) : m.cmp(s.entry, pred::EQ, word, off);
        m.terminate(s.entry, Term::cond_br(c, s.side, s.after));
        const auto keep = [&](size_t block, V v) { m.store(block, m.undef(m.ptr(f32)), m.extract(block, v, 0)); };
        s.scaled = m.bin(s.side, Bin::Mul, x, m.f32(0x40800000));
        s.layer = m.call(s.side, read, {m.i32(60), one, smp, s.scaled, y, none, none, off, off, off, none});
        const V led = m.extract(s.side, s.layer, 1);
        s.next = m.call(s.side, read, {m.i32(60), one, smp, led, y, none, none, off, off, off, none});
        s.listed = m.call(s.side, shifted, {m.i32(61), list, smp, x, y, w, none, off, off, off, m.f32(0x3f800000), none});
        keep(s.side, s.layer);
        keep(s.side, s.next);
        s.alone = m.call(s.side, read, {m.i32(60), one, smp, led, led, none, none, off, off, off, none});
        keep(s.side, s.alone);
        keep(s.side, s.listed);
        const size_t left = m.new_block(), join = m.new_block();
        m.terminate(s.side, Term::cond_br(m.cmp(s.side, pred::OGT, y, x), left, join));
        const V twice = m.bin(left, Bin::Add, x, x);
        m.terminate(left, Term::br(join));
        const V turn = m.phi(join, f32);
        m.set_phi(turn, {{s.scaled, s.side}, {twice, left}});
        s.turned = m.call(join, read, {m.i32(60), one, smp, turn, y, none, none, off, off, off, none});
        keep(join, s.turned);
        m.terminate(join, Term::br(s.after));
        s.plain = m.call(s.after, read, {m.i32(60), one, smp, x, y, none, none, off, off, off, none});
        keep(s.after, s.plain);
        const V way = m.phi(s.after, i32);
        m.set_phi(way, {{m.i32(0), s.entry}, {m.i32(1), join}});
        const size_t last = m.new_block(), end = m.new_block();
        m.terminate(s.after, Term::cond_br(m.cmp(s.after, pred::EQ, way, m.i32(1)), last, end));
        s.late = m.call(last, read, {m.i32(60), one, smp, x, y, none, none, off, off, off, none});
        keep(last, s.late);
        m.terminate(last, Term::br(end));
        m.terminate(end, Term::ret());
    }
};
}  // Namespace vicious::shader::emit

// Hide painting sniff at tail of path fork dots of square grab differently snatches steps coordinates before it
// (quad_steps.cpp); one whose coordinates no can knapped that rock, one each dot knaps and one at tail of path fork
// all dots grab alike stay as they.
void steps() {
    using namespace sh::emit;
    using MC = ModuleCheck;
    {
        MC::Layer s;
        MC::layer(s, true);
        const bool told = switch_set("VICIOUS_STEP_J8");
        CHECK(s.m.quad_steps(), "steps: nothing changed");
        CHECK(s.name(s.layer) == "dx.op.sampleGrad.f32", "steps: the layer's read still picks its own level");
        CHECK(s.name(s.listed) == "dx.op.sampleGrad.f32", "steps: the list's read still picks its own level");
        CHECK(s.name(s.turned) == "dx.op.sampleGrad.f32", "steps: a place joined from two sides still picks its own level");
        CHECK(s.name(s.next) == (told ? "dx.op.sampleGrad.f32" : "dx.op.sample.f32"), "steps: a read half led by a read is not as asked");
        CHECK(s.name(s.alone) == "dx.op.sample.f32", "steps: a read led only by a read behind the branch changed");
        CHECK(s.name(s.plain) == "dx.op.sample.f32", "steps: a read every pixel makes changed");
        CHECK(s.name(s.late) == "dx.op.sampleGrad.f32", "steps: a read behind the way each pixel took still picks its own level");
        // (stretched stone, its neighbour, stone itself, picked one, and neighbour once more for sniff half led)
        const size_t ahead = told ? 5 : 4;
        CHECK(s.many(s.entry, "dx.op.derivCoarseX.f32") == ahead && s.many(s.entry, "dx.op.derivCoarseY.f32") == ahead,
              "steps: the steps are not taken once each before the branch");
        CHECK(s.many(s.side, "dx.op.derivCoarseX.f32") == (told ? 2 : 0), "steps: behind the branch only the read half led asks the card");
        const std::vector<V>& a = s.args(s.layer);
        const V none = s.m.undef(s.m.float_());
        CHECK(a.size() == 17, "steps: the read's parts are not sampleGrad's");
        if (a.size() == 17) {
            CHECK(MC::block_of(s.m, a[10]) == s.entry && MC::block_of(s.m, a[13]) == s.entry, "steps: not from before the branch");
            CHECK(a[12] == none && a[15] == none && a[16] == none, "steps: a step for a coordinate the picture has not");
            CHECK(a[3] == s.scaled, "steps: the read's place changed");
        }
        const std::vector<V>& b = s.args(s.listed);
        if (b.size() == 17) CHECK(b[12] == none && b[15] == none, "steps: a step for the place in the list");
        CHECK(!s.m.quad_steps(), "steps: something left to change the second time");
        s.m.optimise(opt::ALL);
        const size_t steps = s.many(s.entry, "dx.op.derivCoarseX.f32") + s.many(s.entry, "dx.op.derivCoarseY.f32");
        const size_t others = s.many(s.entry, "dx.op.unary.f32");
        s.m.name_steps();
        CHECK(steps == 8 && s.many(s.entry, "dx.op.unary.f32") == others + steps, "steps: not under DXIL's name for them");
        CHECK(!s.declares("deriv"), "steps: a function DXIL does not have is declared");
        const std::vector<uint8_t> bits = s.m.write();
        CHECK(bits.size() > 4 && bits[0] == 'B' && bits[1] == 'C', "steps: the module is not written");
    }
    {
        MC::Layer s;
        MC::layer(s, false);
        CHECK(!s.m.quad_steps(), "steps: changed behind a branch all pixels take alike");
        CHECK(s.name(s.layer) == "dx.op.sample.f32", "steps: that read changed");
        CHECK(s.name(s.late) == "dx.op.sample.f32", "steps: a small branch of the pixels' own, closed again, parts what comes after");
    }
}

// Sniffs of big tribe's stone tables each dance of circle dance knaps dragged before circle dance (hoist.cpp), and
// just those; one way thru chant knaps two times knapped one time before.
void gates() {
    using namespace sh::emit;
    using MC = ModuleCheck;
    using Made = std::array<uint32_t, 2>;
    const auto written = [](Module& m, const char* what) {
        m.optimise(opt::DEAD);
        const std::vector<uint8_t> bits = m.write();
        CHECK(bits.size() > 4 && bits[0] == 'B' && bits[1] == 'C', what);
    };
    {
        MC::Choice c;
        MC::choice(c, false, false, false);
        CHECK((c.m.work_gates() == Made{0, 1}), "gates: work of one side not behind a question to the wave");
        CHECK(c.table.reads(c.entry) == 0, "gates: a read of the side stays ahead of the question");
        CHECK(MC::block_of(c.m, c.pick) != c.entry, "gates: the pick is not made where the sides meet");
        written(c.m, "gates: the module that asks is not written");
    }
    {
        MC::Choice c;
        MC::choice(c, true, false, true);
        CHECK((c.m.work_gates() == Made{1, 0}), "gates: a condition alike in the group makes no branch");
        CHECK(c.table.reads(c.entry) == 0, "gates: a read of one of two sides stays ahead of the branch");
        written(c.m, "gates: the module with two sides is not written");
    }
    {
        MC::Choice c;
        MC::choice(c, false, true, false);
        CHECK((c.m.work_gates() == Made{0, 0}), "gates: reads moved past a write");
        CHECK(c.table.reads(c.entry) == 4, "gates: a read left its place");
    }
}

void hoist() {
    using namespace sh::emit;
    using MC = ModuleCheck;
    {
        MC::TableLoop l = MC::table_loop();
        CHECK(l.m.hoist(), "hoist: nothing moved");
        CHECK(MC::block_of(l.m, l.every) == l.entry, "hoist: the read every pass makes is not before the loop");
        CHECK(MC::block_of(l.m, l.hd) == l.entry, "hoist: its handle is not before the loop");
        CHECK(MC::block_of(l.m, l.at) == l.entry, "hoist: its address is not before the loop");
        CHECK(MC::block_of(l.m, l.some) == l.side, "hoist: the read some passes make moved");
        CHECK(!l.m.hoist(), "hoist: something left to move the second time");
        l.m.optimise(opt::ALL);
        const std::vector<uint8_t> bits = l.m.write();
        CHECK(bits.size() > 4 && bits[0] == 'B' && bits[1] == 'C', "hoist: the module is not written");
    }
    // Circle dance whose head dress carving paws at by path fork (no boulder of one way in before it) hoards sniffs.
    {
        MC::TableLoop l = MC::table_loop();
        const size_t other = l.m.new_block();
        l.m.terminate(other, Term::ret());
        l.m.terminate(l.entry, Term::cond_br(l.m.undef(l.m.int_(1)), l.h, other));
        CHECK(!l.m.hoist(), "hoist: moved with no block before the loop");
        CHECK(MC::block_of(l.m, l.every) == l.h, "hoist: the read left the header");
    }
    {
        MC::TableSides s;
        MC::table_sides(s);
        CHECK(s.m.gather(), "gather: nothing moved");
        s.m.optimise(opt::ALL);
        CHECK(s.table.reads(s.entry) == 2, "gather: the read made twice on a way is not made before the branch");
        CHECK(s.table.reads(s.after) == 0, "gather: it is still made after the branch");
        CHECK(s.table.reads(s.left) == 1 && s.table.reads(s.right) == 1, "gather: a read no way makes twice moved");
        CHECK(!s.m.gather(), "gather: something left to move the second time");
        const std::vector<uint8_t> bits = s.m.write();
        CHECK(bits.size() > 4 && bits[0] == 'B' && bits[1] == 'C', "gather: the module is not written");
    }
    // Eight sniffs way trot past knapped before path fork; of nine, those no way trots past at one behind one.
    for (const int32_t words : {8, 9}) {
        MC::TableWays s;
        MC::table_ways(s, words);
        CHECK(s.m.gather(), "gather: nothing moved on a way that may end before the reads");
        s.m.optimise(opt::ALL);
        const size_t n = size_t(words);
        const bool few = words == 8;
        CHECK(s.table.reads(s.entry) == 1 + (few ? n : 0), "gather: the reads a way may go past are not as many as may be");
        CHECK(s.table.reads(s.early) == (few ? 0 : n), "gather: the first side's reads are not where they should be");
        CHECK(s.table.reads(s.on) == (few ? 0 : n), "gather: the reads every way on makes are not before their branch");
        CHECK(s.table.reads(s.side) == 0 && s.table.reads(s.last) == 0, "gather: a read is still made twice on a way");
        CHECK(!s.m.gather(), "gather: something left to move the second time on a way that may end before the reads");
    }
}

// A branch whose two sides do the same is none (Module::same_sides): the alpha test's two ends, chosen
// By what walked off of four pack. Flanks that differ, or squint at other fingers, hoard their path fork.
void sides() {
    using namespace sh::emit;
    enum Way { Same, Differs, Quad, Joined, Apart };
    for (const Way way : {Same, Differs, Quad, Joined, Apart}) {
        Module m;
        const Ty i32 = m.int_(32), i1 = m.int_(1);
        const auto fn = [&](const char* name, Attr attr, Ty of, std::vector<Ty> params) {
            const Ty ty = m.func_ty(of, std::move(params));
            m.ptr(ty);
            return m.function(name, ty, attr, false);
        };
        const V id = fn("dx.op.threadId.i32", Attr::ReadNone, i32, {i32, i32});
        const V keep = fn("dx.op.keep.i32", Attr::NoUnwind, m.void_(), {i32, i32});
        const V quad = fn("dx.op.quadReadLaneAt.i32", Attr::NoUnwind, i32, {i32, i32, i32});
        const V discard = fn("dx.op.discard", Attr::NoUnwind, m.void_(), {i32, i1});
        const size_t entry = m.new_block(), left = m.new_block(), right = m.new_block(), end = m.new_block();
        const V x = m.call(entry, id, {m.i32(0), m.i32(0)}), y = m.call(entry, id, {m.i32(0), m.i32(1)});
        const V any = m.bin(entry, Bin::Or, x, m.call(entry, quad, {m.i32(122), x, m.i32(1)}));
        m.terminate(entry, Term::cond_br(m.cmp(entry, pred::NE, any, m.i32(0)), left, right));
        V made[2];
        for (const size_t side : {left, right}) {
            V v = m.bin(side, Bin::Add, y, m.i32(way == Differs && side == right ? 2 : 1));
            if (way == Quad) v = m.call(side, quad, {m.i32(122), v, m.i32(0)});
            made[side == right] = v;
            m.call(side, discard, {m.i32(82), m.cmp(side, pred::EQ, v, m.i32(7))});
            m.terminate(side, way >= Joined ? Term::br(end) : Term::ret());
        }
        if (way >= Joined) {
            const V p = m.phi(end, i32);
            m.set_phi(p, {{made[0], left}, {way == Apart ? y : made[1], right}});
            m.call(end, keep, {m.i32(0), p});
        }
        m.terminate(end, Term::ret());
        const bool one = way == Same || way == Joined;
        CHECK(m.same_sides() == one, "sides: %s", one ? "two equal sides kept their branch" : "a side that is not the other was dropped");
        CHECK(!m.same_sides(), "sides: something left the second time");
        m.optimise(opt::ALL);
        const auto calls = [&](std::string_view name) {
            return ModuleCheck::all_ops(m, [&](const Module& in, const Op& op) {
                return op.kind == Op::Call && ModuleCheck::callee(in, op) == name;
            });
        };
        CHECK(calls("dx.op.discard") == (one ? 1u : 2u), "sides: the discards are not as many as the ends");
        CHECK(calls("dx.op.quadReadLaneAt.i32") == (one ? 0u : way == Quad ? 3u : 1u), "sides: the quad's reads are not those with a use");
        const std::vector<uint8_t> bits = m.write();
        CHECK(bits.size() > 4 && bits[0] == 'B' && bits[1] == 'C', "sides: the module is not written");
    }
}

// Hunters of one pack stalked thru hut part of full belly tallys, pack cave and meetings, in any marching order
// meetings allow (`turns`): what each hoards; empty paw where they no dusk or no meet at one plant.
struct GroupRun {
    const sh::emit::Module& m;
    std::vector<std::vector<uint32_t>> kept;
    std::map<uint64_t, uint32_t> memory;
    bool ended = true;

    GroupRun(const sh::emit::Module& run, uint32_t threads, std::mt19937& turns) : m(run), kept(threads) {
        using namespace sh::emit;
        using MC = ModuleCheck;
        struct At {
            size_t block = 0, from = 0, next = 0;
            std::map<uint32_t, uint32_t> value;
            std::optional<uint32_t> met;
            bool over = false;
        };
        std::vector<At> all(threads);
        const auto arrive = [&](At& t, size_t from, size_t to) {
            t.from = from;
            t.block = to;
            t.next = 0;
            std::vector<std::pair<uint32_t, uint32_t>> joined;
            for (const uint32_t p : MC::joins(m, to))
                for (const auto& [v, by] : MC::op_at(m, p).incoming)
                    if (by == from) joined.emplace_back(p, MC::known(m, t.value, v));
            for (const auto& [p, v] : joined) t.value[p] = v;
        };
        for (uint64_t steps = 0; steps < 2'000'000; ++steps) {
            std::vector<uint32_t> ready;
            size_t over = 0, met = 0;
            for (uint32_t k = 0; k < threads; ++k) {
                if (all[k].over) ++over;
                else if (all[k].met) ++met;
                else ready.push_back(k);
            }
            if (over == threads) return;
            if (ready.empty()) {
                for (const At& t : all) ended = ended && !t.over && t.met == all[0].met;
                if (!ended) return;
                for (At& t : all) t.met.reset();
                continue;
            }
            const uint32_t who = ready[turns() % ready.size()];
            At& t = all[who];
            const auto& body = MC::body(m, t.block);
            if (t.next == body.size()) {
                const auto term = m.term(t.block);
                if (!term || term->kind == Term::Ret) t.over = true;
                else arrive(t, t.block, term->kind == Term::Br || MC::known(m, t.value, term->cond) ? term->t : term->f);
                continue;
            }
            const uint32_t i = body[t.next++];
            const Op& op = MC::op_at(m, i);
            const auto of = [&](V v) { return MC::known(m, t.value, v); };
            switch (op.kind) {
            case Op::Bin: {
                const uint32_t a = of(op.a), b = of(op.b);
                switch (Bin(op.code)) {
                case Bin::Add: t.value[i] = a + b; break;
                case Bin::Sub: t.value[i] = a - b; break;
                case Bin::Mul: t.value[i] = a * b; break;
                case Bin::Shl: t.value[i] = a << (b & 31); break;
                case Bin::LShr: t.value[i] = a >> (b & 31); break;
                case Bin::And: t.value[i] = a & b; break;
                case Bin::Or: t.value[i] = a | b; break;
                case Bin::Xor: t.value[i] = a ^ b; break;
                default: ended = false; return;
                }
                break;
            }
            case Op::Cmp: {
                const uint32_t a = of(op.a), b = of(op.b);
                switch (op.code) {
                case pred::EQ: t.value[i] = a == b; break;
                case pred::NE: t.value[i] = a != b; break;
                case pred::IUGT: t.value[i] = a > b; break;
                case pred::IUGE: t.value[i] = a >= b; break;
                case pred::IULT: t.value[i] = a < b; break;
                case pred::IULE: t.value[i] = a <= b; break;
                default: ended = false; return;
                }
                break;
            }
            case Op::Cast:
                if (Cast(op.code) != Cast::ZExt) {
                    ended = false;
                    return;
                }
                t.value[i] = of(op.a);
                break;
            case Op::Select: t.value[i] = of(op.a) ? of(op.b) : of(op.c); break;
            case Op::Gep: t.value[i] = of(op.args.back()); break;
            case Op::Store: memory[of(op.a)] = of(op.b); break;
            case Op::Load: t.value[i] = memory.contains(of(op.a)) ? memory[of(op.a)] : 0xdeadu; break;
            case Op::Call: {
                const std::string& name = MC::callee(m, op);
                if (name == "dx.op.threadId.i32") t.value[i] = who;
                else if (name == "dx.op.loadInput.i32") t.value[i] = who * 5 + of(op.args[1]) * 3 + 1;
                else if (name == "dx.op.barrier") t.met = i;
                else if (name == "dx.op.tertiary.i32" && of(op.args[0]) == 49)  // (unsigned multiply and heap on)
                    t.value[i] = of(op.args[1]) * of(op.args[2]) + of(op.args[3]);
                else if (name == "dx.op.keep.i32") kept[who].push_back(of(op.args[1]));
                else {
                    ended = false;
                    return;
                }
                break;
            }
            default: ended = false; return;
            }
        }
        ended = false;
    }
};

// Meeting plants of ways in belly circle dances copied for each way in (copyjoins.cpp): chants thrown with dice,
// circle dances in circle dances, ways out of middle; what each hunter hoards same before, behind, and behind
// clean-up.
void joins_copied() {
    using namespace sh::emit;
    std::mt19937 dice(1915);
    const auto roll = [&](uint32_t n) { return uint32_t(dice() % n); };
    size_t copied = 0, plain = 0;
    for (int program = 0; program < 600; ++program) {
        Module m;
        const Ty i32 = m.int_(32);
        const auto fn = [&](const char* name, Attr attr, Ty of, std::vector<Ty> params) {
            const Ty ty = m.func_ty(of, std::move(params));
            m.ptr(ty);
            return m.function(name, ty, attr, false);
        };
        const V input = fn("dx.op.loadInput.i32", Attr::ReadNone, i32, {i32, i32});
        const V keep = fn("dx.op.keep.i32", Attr::NoUnwind, m.void_(), {i32, i32});
        size_t at = m.new_block();
        using Known = std::vector<V>;
        Known known;
        for (uint32_t k = 0; k < 4; ++k) known.push_back(m.call(at, input, {m.i32(4), m.i32(k)}));
        const auto any = [&](const Known& of) { return roll(5) == 0 ? m.i32(roll(9)) : of[of.size() - 1 - roll(uint32_t((std::min)(of.size(), size_t(9))))]; };
        const auto work = [&](Known& of) {
            constexpr Bin OPS[] = {Bin::Add, Bin::Sub, Bin::Mul, Bin::Xor, Bin::And, Bin::Or};
            const V a = any(of), b = any(of);
            if (a.kind != V::Const || b.kind != V::Const) of.push_back(m.bin(at, OPS[roll(6)], a, b));
        };
        const auto test = [&](const Known& of) {
            V a = any(of);
            if (a.kind == V::Const) a = of.back();
            return m.cmp(at, roll(2) ? pred::IULT : pred::NE, m.bin(at, Bin::And, a, m.i32(7)), m.i32(roll(8)));
        };
        struct Loop {
            size_t out;
            V phi;
            std::vector<std::pair<V, size_t>> ways;
        };
        // (stretch of chant from `at` on: `of` grows, `at` drags on.)
        const auto stretch = [&](auto& self, Known& of, uint32_t deep, Loop* loop) -> void {
            for (uint32_t n = 1 + roll(4); n > 0; --n) {
                const uint32_t kind = roll(10);
                if (kind < 3) {
                    for (uint32_t k = roll(4) + 1; k > 0; --k) work(of);
                } else if (kind == 3) {
                    m.call(at, keep, {m.i32(0), any(of)});
                } else if (kind < 8 || deep == 0) {
                    const size_t left = m.new_block(), right = roll(3) ? m.new_block() : SIZE_MAX, join = m.new_block(), from = at;
                    m.terminate(from, Term::cond_br(test(of), left, right == SIZE_MAX ? join : right));
                    std::vector<std::vector<std::pair<V, size_t>>> in(1 + roll(3));
                    const auto side = [&](size_t block) {
                        at = block;
                        Known own = of;
                        if (deep > 0 && roll(2)) self(self, own, deep - 1, loop);
                        else if (roll(3)) work(own);
                        // (way out of circle dance, out of middle of this flank.)
                        if (loop && roll(4) == 0) {
                            const size_t on = m.new_block();
                            loop->ways.emplace_back(any(own), at);
                            m.terminate(at, Term::cond_br(test(own), loop->out, on));
                            at = on;
                        }
                        for (auto& p : in) p.emplace_back(any(own), at);
                        m.terminate(at, Term::br(join));
                    };
                    side(left);
                    if (right != SIZE_MAX) side(right);
                    else
                        for (auto& p : in) p.emplace_back(any(of), from);
                    at = join;
                    for (auto& p : in) {
                        const V v = m.phi(join, i32);
                        m.set_phi(v, std::move(p));
                        of.push_back(v);
                    }
                } else {
                    const size_t head = m.new_block(), from = at;
                    Loop own{m.new_block(), {}, {}};
                    m.terminate(from, Term::br(head));
                    const V turn = m.phi(head, i32), sum = m.phi(head, i32), start = any(of);
                    own.phi = m.phi(own.out, i32);
                    at = head;
                    Known in = of;
                    in.push_back(turn);
                    in.push_back(sum);
                    self(self, in, deep - 1, &own);
                    const V next = m.bin(at, Bin::Add, turn, m.i32(1));
                    m.set_phi(turn, {{m.i32(0), from}, {next, at}});
                    m.set_phi(sum, {{start, from}, {in.back(), at}});
                    own.ways.emplace_back(any(in), at);
                    m.terminate(at, Term::cond_br(m.cmp(at, pred::IULT, next, m.i32(2 + roll(3))), head, own.out));
                    at = own.out;
                    m.set_phi(own.phi, own.ways);
                    of.push_back(own.phi);
                }
            }
        };
        stretch(stretch, known, 3, nullptr);
        for (uint32_t k = 0; k < 4; ++k) m.call(at, keep, {m.i32(0), any(known)});
        m.terminate(at, Term::ret());
        m.single_latches();
        std::mt19937 one(1), two(1), three(1);
        const GroupRun before(m, 5, one);
        CHECK(before.ended, "joins: program %d does not end before", program);
        (m.copy_joins() ? copied : plain)++;
        const GroupRun after(m, 5, two);
        CHECK(after.ended && after.kept == before.kept, "joins: program %d keeps something else with its joins copied", program);
        m.optimise(opt::ALL);
        const GroupRun clean(m, 5, three);
        CHECK(clean.ended && clean.kept == before.kept, "joins: program %d keeps something else after the clean-up", program);
        const std::vector<uint8_t> bits = m.write();
        CHECK(bits.size() > 4 && bits[0] == 'B' && bits[1] == 'C', "joins: program %d is not written", program);
    }
    CHECK(copied > 200 && plain > 0, "joins: %zu of the programs changed, %zu did not", copied, plain);
    std::printf("joins: %zu programs with joins copied, %zu without\n", copied, plain);
}

// Swaps betwixt two halves with their two meetings thinned (swaps.cpp): each hunter still sniffs what stored for it,
// in any marching order of hunters meetings allow; and inputs sniff where they swung (relief.cpp): what hoarded stays
// same to seed.
void swaps_and_inputs() {
    using namespace sh::emit;
    std::mt19937 dice(1407);
    const auto roll = [&](uint32_t n) { return uint32_t(dice() % n); };
    size_t swapped = 0, thinned = 0, moved = 0;
    for (int program = 0; program < 400; ++program) {
        const bool groups = program % 2 == 0;
        Module m;
        const Ty i32 = m.int_(32), i1 = m.int_(1);
        const auto fn = [&](const char* name, Attr attr, Ty of, std::vector<Ty> params) {
            const Ty ty = m.func_ty(of, std::move(params));
            m.ptr(ty);
            return m.function(name, ty, attr, false);
        };
        const V id = fn("dx.op.threadId.i32", Attr::ReadNone, i32, {i32, i32});
        const V input = fn("dx.op.loadInput.i32", Attr::ReadNone, i32, {i32, i32});
        const V keep = fn("dx.op.keep.i32", Attr::NoUnwind, m.void_(), {i32, i32});
        const V meet = fn("dx.op.barrier", Attr::NoDuplicate, m.void_(), {i32, i32});
        const V words = m.global("words", m.array(64, i32), 3);
        size_t at = m.new_block();
        const V thread = m.call(at, id, {m.i32(93), m.i32(0)});
        const V half = m.bin(at, Bin::LShr, thread, m.i32(1));
        std::vector<Module::Swap> swaps;
        const auto met = [&] { return m.call(at, meet, {m.i32(80), m.i32(9)}); };
        const auto swap = [&](V mine) {
            const V own = m.bin(at, Bin::Add, m.i32(1), m.i32(0));
            m.store(at, m.element(at, words, m.bin(at, Bin::Add, own, half)), mine);
            const V first = met();
            const V lo = m.load(at, m.element(at, words, own));
            const V hi = m.load(at, m.element(at, words, m.bin(at, Bin::Add, own, m.i32(1))));
            swaps.push_back({own, first, met()});
            return m.bin(at, Bin::Xor, m.bin(at, Bin::Mul, lo, m.i32(31)), hi);
        };
        // Tallys and maybes knapped so far on each way to this rock. In pack all hunters trot same way: path forks
        // grunt for what halves in common.
        struct Pool {
            std::vector<V> n, c;
        } pool;
        pool.n = {groups ? half : thread, m.i32(7), m.i32(3)};
        if (!groups)
            for (uint32_t k = 0; k < 3; ++k) pool.n.push_back(m.call(at, input, {m.i32(4), m.i32(k)}));
        V common = groups ? m.i32(5) : thread;
        const auto number = [&] { return pool.n[pool.n.size() - 1 - roll(std::min<uint32_t>(6, uint32_t(pool.n.size())))]; };
        const auto condition = [&] {
            if (pool.c.empty() || roll(3) == 0)
                pool.c.push_back(m.cmp(at, roll(2) ? pred::IULT : pred::EQ, m.bin(at, Bin::And, number(), m.i32(3)), m.i32(roll(4))));
            return pool.c[pool.c.size() - 1 - roll(std::min<uint32_t>(4, uint32_t(pool.c.size())))];
        };
        const std::function<void(uint32_t, uint32_t)> some = [&](uint32_t items, uint32_t deep) {
            for (uint32_t k = 0; k < items; ++k) {
                const uint32_t what = roll(10);
                if (groups && what < 4) {
                    common = swap(m.bin(at, Bin::Add, m.bin(at, Bin::Mul, common, m.i32(17)), half));
                    m.call(at, keep, {m.i32(0), common});
                } else if (what < 2 || (groups && what < 6)) {
                    pool.n.push_back(m.bin(at, roll(2) ? Bin::Add : Bin::Mul, number(), number()));
                } else if (what == 2) {
                    const V a = condition(), b = condition();
                    pool.c.push_back(roll(3) == 0 ? m.bin(at, Bin::Xor, a, m.bool_(true)) : m.bin(at, roll(2) ? Bin::And : Bin::Or, a, b));
                } else if (what < 6) {
                    pool.n.push_back(m.select(at, condition(), number(), number()));
                } else if (what == 6) {
                    m.call(at, keep, {m.i32(0), number()});
                } else if (deep != 0 && what < 9) {
                    const V ask = groups ? m.cmp(at, pred::IULT, m.bin(at, Bin::And, common, m.i32(3)), m.i32(1 + roll(3))) : condition();
                    const size_t yes = m.new_block(), no = m.new_block(), end = m.new_block();
                    m.terminate(at, Term::cond_br(ask, yes, no));
                    const Pool before = pool;
                    const V was = common;
                    V sides[2], shared[2];
                    size_t from[2];
                    for (const bool side : {true, false}) {
                        at = side ? yes : no;
                        some(roll(4), deep - 1);
                        sides[side] = number();
                        shared[side] = common;
                        from[side] = at;
                        m.terminate(at, Term::br(end));
                        pool = before;
                        common = was;
                    }
                    at = end;
                    const V p = m.phi(end, i32), q = m.phi(end, i32);
                    m.set_phi(p, {{sides[1], from[1]}, {sides[0], from[0]}});
                    m.set_phi(q, {{shared[1], from[1]}, {shared[0], from[0]}});
                    pool.n.push_back(p);
                    if (groups) common = q;
                } else if (deep != 0) {
                    const size_t before = at, body = m.new_block(), end = m.new_block();
                    const V start = number(), was = common;
                    m.terminate(at, Term::br(body));
                    at = body;
                    const V turn = m.phi(body, i32), carried = m.phi(body, i32), shared = m.phi(body, i32);
                    pool.n.push_back(carried);
                    if (groups) common = shared;
                    some(1 + roll(4), deep - 1);
                    const V now = number(), next = m.bin(at, Bin::Add, turn, m.i32(1));
                    m.set_phi(turn, {{m.i32(0), before}, {next, at}});
                    m.set_phi(carried, {{start, before}, {now, at}});
                    m.set_phi(shared, {{was, before}, {common, at}});
                    m.terminate(at, Term::cond_br(m.cmp(at, pred::IULT, next, m.i32(3)), body, end));
                    at = end;
                }
            }
        };
        some(6 + roll(8), 3);
        for (int k = 0; k < 3; ++k) m.call(at, keep, {m.i32(0), number()});
        m.call(at, keep, {m.i32(0), common});
        m.terminate(at, Term::ret());
        const uint32_t threads = groups ? 4 : 1;
        Module before = m;
        // (One hunter at sun time in each: tally stands for berrys it dawns with.)
        const auto run = [&](const Module& of) {
            const GroupRun r(of, groups ? threads : 16, dice);
            CHECK(r.ended, "swaps and inputs, program %d: the threads do not end or meet", program);
            return r.kept;
        };
        const auto want = run(before);
        if (groups) {
            const size_t gone = m.settle_swaps(swaps, 3, 2);
            swapped += swaps.size();
            thinned += gone;
            for (int order = 0; order < 6; ++order)
                CHECK(run(m) == want, "swaps, program %d: a thread read what was not stored for it", program);
        }
        m.optimise(opt::ALL);
        CHECK(run(m) == want, "swaps and inputs, program %d: the clean-up changed what is kept", program);
        moved += m.sink_inputs();
        CHECK(run(m) == want, "inputs, program %d: what is kept is not the same", program);
    }
    CHECK(thinned * 10 > swapped * 6, "swaps: only %zu of %zu second meetings went", thinned, swapped);
    CHECK(moved > 40, "inputs: moved in %zu programs only", moved);
    std::printf("swaps and inputs: %zu of %zu second meetings gone, inputs moved in %zu programs\n", thinned, swapped, moved);
}

// Old cave's sequences knapped big tribe's operations (pc_forms.cpp): same seeds for each input.
void forms() {
    using namespace sh::emit;
    const auto with = [](auto&& build) {
        Module m;
        const Ty i32 = m.int_(32);
        const auto fn = [&](const char* name, Attr attr, Ty of, std::vector<Ty> params) {
            const Ty ty = m.func_ty(of, std::move(params));
            m.ptr(ty);
            return m.function(name, ty, attr, false);
        };
        const V id = fn("dx.op.threadId.i32", Attr::ReadNone, i32, {i32, i32});
        const V keep = fn("dx.op.keep.i32", Attr::NoUnwind, m.void_(), {i32, i32});
        const V two = fn("dx.op.binaryWithTwoOuts.i32", Attr::ReadNone, m.named_struct("dx.types.twoi32", {i32, i32}),
                         {i32, i32, i32});
        const V low = fn("dx.op.binary.i32", Attr::ReadNone, i32, {i32, i32, i32});
        const size_t b = m.new_block();
        // (code of no hunter id: berrys any)
        const V x = m.call(b, id, {m.i32(0), m.i32(0)}), y = m.call(b, id, {m.i32(0), m.i32(1)});
        for (const V v : build(m, b, x, y, two, low)) m.call(b, keep, {m.i32(0), v});
        m.terminate(b, Term::ret());
        return m;
    };
    const auto same = [](const Module& before, const Module& after, uint32_t x, uint32_t y, const char* what) {
        CHECK(ModuleCheck::eval(before, x, y) == ModuleCheck::eval(after, x, y), "forms, %s: differs for %u, %u", what, x,
              y);
    };
    std::vector<uint32_t> values = {0, 1, 2, 3, 5, 7, 255, 256, 1000, 65535, 65536, 0xff'ffff, 0x100'0000, 0x7fff'ffff,
                                    0x8000'0000, 0xffff'fffe, 0xffff'ffff};
    uint32_t r = 12345;
    for (int n = 0; n < 60; ++n) values.push_back((r = r * 1664525 + 1013904223) >> (n % 24));
    // Pebbles picked from two pockets.
    for (const uint32_t sel : {0x0c060500u, 0x040c0100u, 0x04020100u, 0x07020100u, 0x0c060503u, 0x06050400u, 0x03020100u,
                               0x07060504u, 0x00010203u, 0x0b0a0908u, 0x0d0c0807u, 0x09090909u, 0xff010406u, 0x0c0c0c0cu}) {
        const Module picks = with([&](Module& m, size_t b, V x, V y, V, V) { return std::vector<V>{m.bytes(b, x, y, sel)}; });
        for (const uint32_t x : values)
            for (const uint32_t y : values) {
                const auto byte = [&](uint32_t n) -> uint32_t {
                    if (n < 8) return uint8_t((n < 4 ? y : x) >> (8 * (n % 4)));
                    if (n < 12) return ((n < 10 ? y : x) >> (n % 2 ? 31 : 15) & 1) * 0xFF;
                    return n == 12 ? 0 : 0xFF;
                };
                uint32_t want = 0;
                for (uint32_t k = 0; k < 4; ++k) want |= byte(sel >> (8 * k) & 0xFF) << (8 * k);
                CHECK(ModuleCheck::eval(picks, x, y) == std::vector<uint32_t>{want}, "forms: the bytes %08x of %08x, %08x", sel, x, y);
            }
    }
    // Divide, as old cave scratches it, with multiply's empty paw trial.
    const auto divide = [](bool constant, int change) {
        return [=](Module& m, size_t b, V x, V y, V two, V) {
            if (constant) y = m.i32(60);
            const auto upper = [&](V p, V q) { return m.extract(b, m.call(b, two, {m.i32(42), p, q}), 0); };
            const V rcp = m.bin(b, Bin::SDiv, m.f32(0x3f80'0000), m.cast(b, Cast::UiToFp, y, m.float_()));
            const V scaled = m.bin(b, Bin::Mul, m.f32(change == 1 ? 0x4f80'0000 : 0x4f7f'fffe), rcp);
            const V tested = m.select(b, m.cmp(b, pred::OEQ, rcp, m.f32(0)), m.f32(0), scaled);
            V z = m.cast(b, Cast::FpToUi, tested, m.int_(32));
            const V t = m.bin(b, Bin::Mul, m.bin(b, Bin::Sub, m.i32(0), y), z);
            z = m.bin(b, Bin::Add, z, upper(z, t));
            const V q0 = upper(x, z);
            const V r0 = m.bin(b, Bin::Sub, x, m.bin(b, Bin::Mul, q0, y));
            const V c0 = m.cmp(b, pred::IUGE, r0, y);
            const V q1 = m.select(b, c0, m.bin(b, Bin::Add, q0, m.i32(change == 2 ? 2 : 1)), q0);
            const V r1 = m.select(b, c0, m.bin(b, Bin::Sub, r0, y), r0);
            const V c1 = m.cmp(b, pred::IULE, y, r1);
            return std::vector<V>{m.select(b, c1, m.bin(b, Bin::Add, q1, m.i32(1)), q1),
                                  m.select(b, c1, m.bin(b, Bin::Sub, r1, y), r1)};
        };
    };
    const auto divides = [](const Module& m) {
        return ModuleCheck::ops(m, [](const Module&, const Op& op) {
            return op.kind == Op::Bin && (Bin(op.code) == Bin::UDiv || Bin(op.code) == Bin::URem);
        });
    };
    for (const bool constant : {false, true}) {
        const Module before = with(divide(constant, 0));
        Module after = before;
        CHECK(after.pc_forms(), "forms: a divide was left");
        CHECK(divides(after) == 2, "forms: %zu divides made, not 2", divides(after));
        for (const uint32_t x : values)
            for (const uint32_t y : values) same(before, after, x, y, "a divide");
    }
    for (const int change : {1, 2}) {
        Module other = with(divide(false, change));
        const Module before = other;
        other.pc_forms();
        // (of two sequence just quotient other: remainder still divide's)
        const size_t quotients = ModuleCheck::ops(
            other, [](const Module&, const Op& op) { return op.kind == Op::Bin && Bin(op.code) == Bin::UDiv; });
        CHECK(quotients == 0 && divides(other) == size_t(change == 2 ? 1 : 0),
              "forms: a sequence that is no divide (%d) was made one", change);
        for (const uint32_t x : values)
            for (const uint32_t y : values)
                if (y) same(before, other, x, y, "no divide");
    }
    // Patch by two shifts, patch that fits, one that no, and bounds within berry's stretch and down hill it.
    const Module before = with([](Module& m, size_t b, V x, V y, V, V low) {
        const V eight = m.i32(8);
        const V field = m.bin(b, Bin::LShr, m.bin(b, Bin::Shl, x, eight), eight);
        const V tiny = m.bin(b, Bin::And, y, m.i32(0xffff));
        const V fits = m.bin(b, Bin::LShr, m.bin(b, Bin::Shl, tiny, eight), eight);
        const V is_signed = m.bin(b, Bin::AShr, m.bin(b, Bin::Shl, tiny, eight), eight);
        const V wide = m.bin(b, Bin::AShr, m.bin(b, Bin::Shl, x, eight), eight);
        const V place = m.bin(b, Bin::Add, m.bin(b, Bin::Mul, tiny, m.i32(48)), m.i32(16));
        return std::vector<V>{field, fits, is_signed, wide, m.call(b, low, {m.i32(40), place, m.i32(0x7fff'ffc0)}),
                              m.call(b, low, {m.i32(40), place, m.i32(1000)}),
                              m.call(b, low, {m.i32(40), x, m.i32(0x7fff'ffc0)})};
    });
    Module after = before;
    CHECK(after.pc_forms(), "forms: the fields were left");
    CHECK(after.drop_bounds(), "forms: the bound was left");
    const size_t bounds = ModuleCheck::ops(after, [](const Module& m, const Op& op) {
        return op.kind == Op::Call && ModuleCheck::callee(m, op) == "dx.op.binary.i32";
    });
    CHECK(bounds == 2, "forms: %zu bounds left, not 2", bounds);
    for (const uint32_t x : values)
        for (const uint32_t y : values) same(before, after, x, y, "fields and bounds");
    // Hunter's tally stays down hill chant's own pack, finger's down hill herd.
    for (const bool told : {false, true}) {
        Module m;
        if (told) {
            m.group_threads = {8, 4, 1};
            m.wave_lanes = 32;
        }
        const Ty i32 = m.int_(32);
        const auto fn = [&](const char* name, std::vector<Ty> params) {
            const Ty ty = m.func_ty(i32, std::move(params));
            m.ptr(ty);
            return m.function(name, ty, Attr::ReadNone, false);
        };
        const V in_group = fn("dx.op.threadIdInGroup.i32", {i32, i32}), flat = fn("dx.op.flattenedThreadIdInGroup.i32", {i32});
        const V lane = fn("dx.op.waveGetLaneIndex", {i32}), id = fn("dx.op.threadId.i32", {i32, i32});
        const size_t b = m.new_block();
        const auto most = [&](V v) { return m.most_of(v).value_or(UINT32_MAX); };
        const std::array<uint32_t, 6> now{most(m.call(b, in_group, {m.i32(95), m.i32(0)})),
                                          most(m.call(b, in_group, {m.i32(95), m.i32(1)})),
                                          most(m.call(b, in_group, {m.i32(95), m.i32(2)})), most(m.call(b, flat, {m.i32(96)})),
                                          most(m.call(b, lane, {m.i32(111)})), most(m.call(b, id, {m.i32(93), m.i32(0)}))};
        const std::array<uint32_t, 6> want = told ? std::array<uint32_t, 6>{7, 3, 0, 31, 31, 65'535 * 8 + 7}
                                                  : std::array<uint32_t, 6>{1023, 1023, 1023, 1023, 127, 65'535 * 1024 + 1023};
        CHECK(now == want, "forms: a thread's numbers are not bounded by %s", told ? "its own group" : "the host's limits");
    }
    // Questions to the wave about a value its lanes hold alike, and those that stay; in the forms
    // For AMD's compiler all stay.
    const uint32_t card = sh::emit::host_vendor();
    for (const bool amd : {false, true}) {
        sh::emit::set_host_vendor(amd ? 0x1002 : 0x10DE);
        Module m;
        const Ty i32 = m.int_(32), i1 = m.int_(1), i8 = m.int_(8);
        const auto fn = [&](const char* name, Attr attr, Ty of, std::vector<Ty> params) {
            const Ty ty = m.func_ty(of, std::move(params));
            m.ptr(ty);
            return m.function(name, ty, attr, false);
        };
        const V group = fn("dx.op.groupId.i32", Attr::ReadNone, i32, {i32, i32});
        const V thread = fn("dx.op.threadId.i32", Attr::ReadNone, i32, {i32, i32});
        const V first = fn("dx.op.waveReadLaneFirst.i32", Attr::NoUnwind, i32, {i32, i32});
        const V any = fn("dx.op.waveAnyTrue", Attr::NoUnwind, i1, {i32, i1});
        const V over = fn("dx.op.waveActiveOp.i32", Attr::NoUnwind, i32, {i32, i32, i8, i8});
        const V keep = fn("dx.op.keep.i32", Attr::NoUnwind, m.void_(), {i32, i32});
        const size_t b = m.new_block(), then = m.new_block(), end = m.new_block();
        const V alike = m.bin(b, Bin::Add, m.call(b, group, {m.i32(94), m.i32(0)}), m.i32(3));
        const V own = m.call(b, thread, {m.i32(93), m.i32(0)});
        const auto kept = [&](size_t at, V v) { m.call(at, keep, {m.i32(0), v}); };
        const auto read = [&](size_t at, V v) { return m.call(at, first, {m.i32(118), v}); };
        const auto least = [&](V v, uint8_t kind) { return m.call(b, over, {m.i32(119), v, m.i8(kind), m.i8(1)}); };
        const auto yes = [&](V v) { return m.call(b, any, {m.i32(113), m.cmp(b, pred::IULT, v, m.i32(5))}); };
        kept(b, read(b, alike));                                   // Trots
        const V lane = read(b, own);                               // Stays
        kept(b, read(b, m.bin(b, Bin::Mul, lane, m.i32(5))));      // Trots
        kept(b, least(alike, 2));                                  // Trots
        kept(b, least(alike, 0));                                  // Stays: sum
        kept(b, least(own, 3));                                    // Stays
        kept(b, m.select(b, yes(alike), alike, m.i32(1)));         // Trots
        m.terminate(b, Term::cond_br(yes(own), then, end));        // Stays
        kept(then, read(then, m.bin(then, Bin::Add, lane, m.i32(9))));  // Stays: sniff where other fingers galloped
        m.terminate(then, Term::br(end));
        m.terminate(end, Term::ret());
        const auto asks = [&] {
            return ModuleCheck::all_ops(m, [](const Module& of, const Op& op) {
                return op.kind == Op::Call && ModuleCheck::callee(of, op).starts_with("dx.op.wave");
            });
        };
        const size_t asked = asks();
        m.optimise(opt::MODULE);
        const size_t stay = amd ? 9 : 5;
        CHECK(asked == 9 && asks() == stay, "forms: %zu of %zu questions to the wave left, not %zu of 9", asks(), asked, stay);
    }
    sh::emit::set_host_vendor(card);
    // Choice in belly choice whose question outer one echos.
    const Module inside = with([](Module& m, size_t b, V x, V y, V, V) {
        const V yes = m.bool_(true);
        const V low = m.cmp(b, pred::IULT, x, m.i32(1000)), high = m.cmp(b, pred::IUGE, x, m.i32(1000));
        const V odd = m.cmp(b, pred::EQ, m.bin(b, Bin::And, y, m.i32(1)), m.i32(1));
        const V both = m.bin(b, Bin::And, low, odd), either = m.bin(b, Bin::Or, low, odd);
        const auto pick = [&](V c, uint32_t p, uint32_t q) { return m.select(b, c, m.i32(p), m.i32(q)); };
        return std::vector<V>{
            m.select(b, both, m.bin(b, Bin::Add, pick(odd, 1, 2), x), y),
            m.select(b, both, pick(odd, 1, 2), y),                          // Odd: 1
            m.select(b, both, pick(high, 3, 4), y),                         // Not high: 4
            m.select(b, either, y, pick(low, 5, 6)),                        // Not low: 6
            m.select(b, m.bin(b, Bin::Xor, both, yes), y, pick(low, 7, 8)),  // Low: 7
            m.select(b, either, pick(low, 9, 10), y),                       // Crack
        };
    });
    Module chosen = inside;
    chosen.optimise(opt::MODULE);
    const auto selects = [](const Module& m) {
        return ModuleCheck::ops(m, [](const Module&, const Op& op) { return op.kind == Op::Select; });
    };
    CHECK(selects(inside) == 12 && selects(chosen) == 8, "forms: %zu choices left of %zu, not 8 of 12", selects(chosen),
          selects(inside));
    for (const uint32_t x : values)
        for (const uint32_t y : values) same(inside, chosen, x, y, "choices");
}

void reads() {
    struct Case {
        const char* what;
        std::vector<std::pair<int32_t, uint32_t>> at;
        uint32_t scale;
        size_t store_after;
        size_t left;
        bool group = false;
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
        {"a write into group memory between", {{0, 1}, {4, 1}, {8, 1}, {12, 1}}, 48, 2, 1, true},
        {"the one before and this one", {{-4, 1}, {0, 1}}, 4, 0, 2},
        {"two before", {{-8, 1}, {-4, 1}}, 4, 0, 2},
        {"the record before", {{-48, 1}, {-44, 1}, {-40, 1}}, 48, 0, 1},
        {"the record before and this one", {{-4, 1}, {0, 1}}, 48, 0, 2},
        {"not a dword apart", {{0, 1}, {2, 1}}, 48, 0, 2},
    };
    for (const Case& c : cases)
        for (const uint32_t bias : {0u, 64u, 4096u}) {
            sh::emit::ModuleCheck check(c.at, c.scale, c.store_after, bias, c.group);
            const sh::emit::ModuleCheck before = check;
            check.m.join_reads();
            CHECK(check.reads() == c.left, "reads, %s (bias %u): %zu left of %zu, not %zu", c.what, bias, check.reads(),
                  c.at.size(), c.left);
            for (int32_t id = -40; id < 300; ++id) {
                // (base just down hill empty paw with sniffs at positive distances grabbed not to happen: `crosses`)
                if (id < 0 && c.scale < 16) continue;
                CHECK(check.run(uint32_t(id), bias) == before.run(uint32_t(id), bias), "reads, %s (bias %u): base %d",
                      c.what, bias, id);
            }
        }
    // same sniffs of stone table's basket at root SRV, that no dusk: joined and fenced (fence_reads), each four
    // pebble what window hole's own dusk tosses, and empty paw past basket sniff. Where basket dusks with window
    // hole, sniff across that dusk lone dragged.
    for (const Case& c : cases) {
        sh::emit::ModuleCheck check(c.at, c.scale, c.store_after, 0, c.group, true);
        const sh::emit::ModuleCheck before = check;
        check.m.join_reads();
        const size_t left = check.reads();
        CHECK(left == c.left, "fenced reads, %s: %zu left of %zu, not %zu", c.what, left, c.at.size(), c.left);
        CHECK(check.m.fence_reads(), "fenced reads, %s: nothing fenced", c.what);
        CHECK(check.reads() == left, "fenced reads, %s: %zu reads of %zu", c.what, check.reads(), left);
        for (const uint32_t bytes : {0u, 4u, 8u, 16u, 48u, 100u, 1024u})
            for (const uint32_t behind : {0u, 1u, 2u, 3u})
                for (int32_t id = -40; id < 300; ++id) {
                    if (id < 0 && c.scale < 16) continue;
                    const auto after = check.run(uint32_t(id), 0, bytes, behind, false);
                    CHECK(!after.contains(sh::emit::ModuleCheck::FAULT), "fenced reads, %s: base %d past a buffer of %u + %u",
                          c.what, id, bytes, behind);
                    if (behind == 3)
                        CHECK(after == before.run(uint32_t(id), 0, bytes, behind), "fenced reads, %s: base %d of %u bytes",
                              c.what, id, bytes);
                }
    }
}

namespace vicious::shader::emit {
// Pup chant and lowering of it, as lowering stands one time it lay up.
struct LowerCheck {
    native::NativeProgram native;
    ir::Program p;
    structure::Structured st;
    resource::Resources res;
    io::Io io;
    std::unordered_map<Value, Why> bad;
    std::unordered_set<size_t> none;
    std::optional<Parts> parts;
    std::optional<Lower> l;

    LowerCheck(native::HwStage stage, native::StageIo stage_io, bool wave64, const std::vector<uint32_t>& words,
               std::vector<resource::RootParam> layout = {}, std::vector<native::UsedResource> used = {}) {
        native.stage = stage;
        native.wave64 = wave64;
        native.vgprs = 8;
        native.io = std::move(stage_io);
        native.layout = std::move(layout);
        native.used = std::move(used);
        for (const uint32_t w : words)
            for (int b = 0; b < 4; ++b) native.code.push_back(uint8_t(w >> (8 * b)));
        p = front::build(native);
        st = front::structure(p);
        res = front::track(p, native, &st);
        io = front::raise(p, native);
        parts.emplace(Parts{native, p, st, io, res, {}, {}, {}, 0});
        l.emplace(*parts, bad, none, none, none);
    }
    static LowerCheck compute(std::array<uint32_t, 3> threads, uint32_t lds_bytes, bool wave64,
                              const std::vector<uint32_t>& words) {
        native::ComputeIo io;
        io.threads = threads;
        io.rsrc2 = (lds_bytes + 511) / 512 << 15;
        return LowerCheck(native::HwStage::Cs, io, wave64, words);
    }
    LowerCheck(const LowerCheck&) = delete;

    const Module& m() const { return l->s.m; }
    // If so helper finger grabs other berry than rest where `v` knapped.
    bool helpers_own(V v) const {
        if (v.kind != V::Inst) return false;
        const Op& select = ModuleCheck::op_of(m(), v);
        if (select.kind != Op::Select || select.a.kind != V::Inst) return false;
        const Op& helper = ModuleCheck::op_of(m(), select.a);
        return helper.kind == Op::Call && ModuleCheck::callee(m(), helper) == "dx.op.isHelperLane.i1";
    }
};
}  // Namespace vicious::shader::emit

// What lowering knaps of grunt.
void lowers() {
    namespace tw = twins_program;
    using namespace sh::emit;
    using HwStage = sh::native::HwStage;
    try {
        // Herd's least, most, and, or in dot chant: helper finger, that big tribe's herd
        // operations leave out, takes its own; a sum has no value for one lane alone, and no other
        // Tongue step helper fingers.
        for (const bool pixel : {true, false}) {
            LowerCheck c(pixel ? HwStage::Ps : HwStage::Cs,
                         pixel ? sh::native::StageIo(sh::native::PsIo{})
                               : sh::native::StageIo(sh::native::ComputeIo{0, {8, 8, 1}}),
                         false, {tw::S_ENDPGM});
            using WaveOp = wave::Op;
            const sh::ir::Value src = 1000, mask = 1001;
            c.l->cur = c.l->s.entry;
            c.l->vals[src] = Val::i32(c.l->s.m.i32(5));
            c.l->ix.masks[mask] = sh::structure::kTrue;
            for (const auto op : {WaveOp::MinU, WaveOp::MaxU, WaveOp::MinI, WaveOp::MaxI, WaveOp::MinF, WaveOp::MaxF,
                                  WaveOp::And, WaveOp::Or, WaveOp::Xor, WaveOp::AddU, WaveOp::AddF}) {
                wave::Shape shape;
                shape.kind = wave::Shape::Active;
                shape.op = op;
                shape.a = src;
                shape.b = mask;
                const bool alone = op != WaveOp::Xor && op != WaveOp::AddU && op != WaveOp::AddF;
                CHECK(c.helpers_own(c.l->shape(shape, false)) == (pixel && alone), "helper lanes, operation %d of a %s program",
                      int(op), pixel ? "pixel" : "compute");
            }
        }
        // Chant that dusks where no finger walked off, before or at tail of one pack thorn fence: each herd wanders
        // in to thorn fence, and way out at tail of it stays. With two thorn fence empty paw sheds skin.
        constexpr uint32_t V_CMPX_EQ_1_V0 = 0x7DA40081, S_CBRANCH_EXECZ = 0xBF880000, S_BARRIER = 0xBF8A0000;
        const auto ways_out = [](const std::vector<uint32_t>& words) {
            const LowerCheck c(HwStage::Cs, sh::native::ComputeIo{0, {64, 1, 1}}, false, words);
            size_t n = 0;
            for (const auto& block : c.p.blocks) n += block.exit.kind == sh::ir::ExitKind::Branch;
            return n;
        };
        CHECK(ways_out({V_CMPX_EQ_1_V0, S_CBRANCH_EXECZ | 1, S_BARRIER, tw::S_ENDPGM}) == 0, "a way out before the barrier");
        CHECK(ways_out({S_BARRIER, V_CMPX_EQ_1_V0, S_CBRANCH_EXECZ | 1, V_CMPX_EQ_1_V0, tw::S_ENDPGM}) == 1,
              "a way out behind the barrier");
        CHECK(ways_out({V_CMPX_EQ_1_V0, S_CBRANCH_EXECZ | 2, S_BARRIER, S_BARRIER, tw::S_ENDPGM}) == 1,
              "a way out before two barriers");
        // Accesses to scratched window holes around pack thorn fence: haul thru sniff-just window hole no tally, nor
        // two hauls; one of scratched window hole before put away at tail of it.
        const auto ordered = [&](std::vector<uint32_t> before, std::vector<uint32_t> behind) {
            sh::resource::RootParam table;  // Stone table's footpath in s4, high half hide empty paw in s5
            table.root = sh::resource::RootType::Table;
            table.sgprs = 1;
            table.user_data = 4;
            sh::native::UsedResource written, read;
            written.root = read.root = table.root;
            written.user_data = read.user_data = 4;
            written.dwords = read.dwords = 4;
            written.kind.kind = sh::native::ResourceKind::Uav;
            read.kind.kind = sh::native::ResourceKind::Srv;
            read.table_offset_dwords = 8;
            const auto view = [](uint32_t sdst, uint32_t at) {  // s_load_dwordx4 s[sdst..], s[4:5], at
                return std::array<uint32_t, 2>{
                    0x3Du << 26 | tw::op(tw::Encoding::Smem, "s_load_dwordx4") << 18 | sdst << 6 | 2, 125u << 25 | at};
            };
            const auto uav = view(8, 0), srv = view(12, 0x20);
            std::vector<uint32_t> words = {tw::sop1("s_mov_b32", 5, tw::ZERO), uav[0], uav[1], srv[0], srv[1]};
            words.insert(words.end(), before.begin(), before.end());
            words.push_back(S_BARRIER);
            words.insert(words.end(), behind.begin(), behind.end());
            words.push_back(tw::S_ENDPGM);
            const LowerCheck c(HwStage::Cs, sh::native::ComputeIo{5 << 1, {64, 1, 1}}, false, words, {table}, {written, read});
            for (size_t b = 0; b < c.p.blocks.size(); ++b)
                for (size_t i = 0; i < c.p.blocks[b].insts.size(); ++i)
                    if (c.p.blocks[b].insts[i].name == "s_barrier") return c.l->orders_views({b, i});
            CHECK(false, "the program's barrier");
            return false;
        };
        // The constant views read from root CBVs: all three, or as many as there is room for, the one
        // Sniff most head.
        {
            sh::resource::RootParam table;
            table.root = sh::resource::RootType::Table;
            table.sgprs = 1;
            table.user_data = 4;
            std::vector<sh::native::UsedResource> used;
            std::vector<uint32_t> words = {tw::sop1("s_mov_b32", 5, tw::ZERO)};
            const auto smem = [&](const char* name, uint32_t sdst, uint32_t sbase, uint32_t at) {
                words.push_back(0x3Du << 26 | tw::op(tw::Encoding::Smem, name) << 18 | sdst << 6 | sbase / 2);
                words.push_back(125u << 25 | at);
            };
            for (uint32_t n = 0; n < 3; ++n) {
                sh::native::UsedResource u;
                u.root = table.root;
                u.user_data = 4;
                u.dwords = 4;
                u.kind.kind = sh::native::ResourceKind::Cbv;
                u.table_offset_dwords = 8 * n;
                used.push_back(u);
                smem("s_load_dwordx4", 8 + 4 * n, 4, 32 * n);
            }
            for (const uint32_t n : {0u, 2u, 2u, 1u, 2u, 1u}) smem("s_buffer_load_dword", 20, 8 + 4 * n, 16 * n);
            words.push_back(tw::S_ENDPGM);
            LowerCheck c(HwStage::Cs, sh::native::ComputeIo{5 << 1, {64, 1, 1}}, false, words, {table}, used);
            c.l->direct_plan();
            CHECK(c.l->direct.size() == 3, "%zu of three constant views from root CBVs", c.l->direct.size());
            const DirectRoom two(2 * DIRECT_CBV);
            c.l->direct_plan();
            CHECK(c.l->direct.size() == 2 && !c.l->direct.contains({table.slot, 0}),
                  "%zu constant views where two have room", c.l->direct.size());
        }
        // Raw baskets sniff from root SRVs beside them: one sniff in circle dance head, never changing stone window
        // hole sniff as many moons as basket before it.
        {
            sh::resource::RootParam table;
            table.root = sh::resource::RootType::Table;
            table.sgprs = 1;
            table.user_data = 4;
            std::vector<sh::native::UsedResource> used;
            std::vector<uint32_t> words = {tw::sop1("s_mov_b32", 5, tw::ZERO)};
            const auto smem = [&](const char* name, uint32_t sdst, uint32_t sbase, uint32_t at) {
                words.push_back(0x3Du << 26 | tw::op(tw::Encoding::Smem, name) << 18 | sdst << 6 | sbase / 2);
                words.push_back(125u << 25 | at);
            };
            for (uint32_t n = 0; n < 3; ++n) {
                sh::native::UsedResource u;
                u.root = table.root;
                u.user_data = 4;
                u.dwords = 4;
                u.kind.kind = n == 0 ? sh::native::ResourceKind::Cbv : sh::native::ResourceKind::Srv;
                u.table_offset_dwords = 8 * n;
                used.push_back(u);
                smem("s_load_dwordx4", 8 + 4 * n, 4, 32 * n);
            }
            smem("s_buffer_load_dword", 20, 8, 0);
            smem("s_buffer_load_dword", 20, 12, 0);
            smem("s_buffer_load_dword", 20, 16, 0);  // Circle dance: one more sun as four pebble no empty paw
            words.push_back(0x17Eu << 23 | tw::op(tw::Encoding::Sopc, "s_cmp_lg_u32") << 16 | 128u << 8 | 20u);
            words.push_back(0x17Fu << 23 | tw::op(tw::Encoding::Sopp, "s_cbranch_scc1") << 16 | uint16_t(-4));
            words.push_back(tw::S_ENDPGM);
            LowerCheck c(HwStage::Cs, sh::native::ComputeIo{5 << 1, {64, 1, 1}}, false, words, {table}, used);
            c.l->direct_plan();
            CHECK(c.l->direct.size() == 3 && c.l->s.table_words == 3, "%zu of three views, %u words", c.l->direct.size(),
                  c.l->s.table_words);
            const auto buffer = [&](uint32_t dword) {
                const auto at = c.l->direct.find({table.slot, dword});
                return at != c.l->direct.end() && at->second.buffer;
            };
            {
                const DirectRoom one(DIRECT_SRV);
                c.l->direct_plan();
                CHECK(c.l->direct.size() == 1 && buffer(16), "the buffer read in the loop where one has room");
            }
            const DirectRoom two(DIRECT_SRV + DIRECT_CBV);
            c.l->direct_plan();
            CHECK(c.l->direct.size() == 2 && buffer(16) && !buffer(8) && c.l->direct.contains({table.slot, 0}),
                  "the loop's buffer and the constants where two have room");
        }
        // buffer_... v1, v0, <window hole>, 0 idxen
        const auto buffer = [](const char* name, uint32_t view) {
            return std::vector<uint32_t>{0x38u << 26 | tw::op(tw::Encoding::Mubuf, name) << 18 | 1u << 13,
                                         128u << 24 | (view / 4) << 16 | 1u << 8};
        };
        const auto load = buffer("buffer_load_dword", 8), fixed = buffer("buffer_load_dword", 12);
        const auto store = buffer("buffer_store_dword", 8);
        CHECK(!ordered(fixed, store), "a store behind a load of a read-only view");
        CHECK(ordered(load, store), "a store behind a load of a written view");
        CHECK(ordered(store, store), "a store on either side");
        CHECK(!ordered(load, load), "loads alone");
        CHECK(!ordered({}, store), "nothing before the barrier");

        // Circle dance that sniffs one finger's basket turn one sniff of each finger's own, at tail of kill too: four
        // packs that trot on that rock full belly, as they before it.
        for (const bool killed : {false, true}) {
            using tw::Encoding, tw::EXEC, tw::sop1, tw::sop2;
            constexpr uint32_t VOPC = 0x3Eu << 25, SOPP = 0x17Fu << 23;
            const uint32_t cmpx = VOPC | tw::op(Encoding::Vopc, "v_cmpx_eq_u32") << 17;
            sh::resource::RootParam table;  // Stone table's footpath in s4, high half hide empty paw in s5
            table.root = sh::resource::RootType::Table;
            table.sgprs = 1;
            table.user_data = 4;
            std::vector<uint32_t> words = {sop1("s_mov_b32", 5, tw::ZERO), sop1("s_mov_b64", 8, EXEC),
                                           sop1("s_wqm_b64", EXEC, EXEC), sop1("s_mov_b64", 10, EXEC)};
            if (killed)
                words.insert(words.end(), {cmpx | tw::ONE, sop2("s_andn2_b64", 8, 8, EXEC),
                                           SOPP | tw::op(Encoding::Sopp, "s_cbranch_scc0") << 16 | 11,
                                           sop1("s_wqm_b64", 12, 8), sop2("s_and_b64", EXEC, 10, 12), sop1("s_mov_b64", 10, EXEC)});
            words.insert(words.end(),
                         {tw::vop1("v_readfirstlane_b32", 3, tw::V0), cmpx | 3,                                 // s3, fingers
                          0x3Du << 26 | tw::op(Encoding::Smem, "s_load_dwordx4") << 18 | 16 << 6 | 2, 3u << 25,  // s[16:19] at s3
                          0x38u << 26 | tw::op(Encoding::Mubuf, "buffer_load_dword") << 18 | 1 << 13, 128u << 24 | 4 << 16 | 1 << 8,
                          sop1("s_andn2_wrexec_b64", 10, 10),
                          SOPP | tw::op(Encoding::Sopp, "s_cbranch_execnz") << 16 | uint16_t(-8), tw::S_ENDPGM});
            const LowerCheck c(HwStage::Ps, sh::native::PsIo{}, true, words, {table});
            CHECK(c.res.waterfall.loads.size() == 1, "a loop over the lanes' buffers%s: %zu loads without it",
                  killed ? " behind a kill" : "", c.res.waterfall.loads.size());
        }

        // Circle dance round taster each finger same twin of one dance; not where sniff toils out height from
        // neighbours, or where some bone at tail of circle dance sniffs what dance knapped.
        for (const int kind : {0, 1, 2}) {
            using tw::Encoding, tw::EXEC, tw::sop1;
            constexpr uint32_t SOPP = 0x17Fu << 23;
            const uint32_t cmpx = 0x3Eu << 25 | tw::op(Encoding::Vopc, "v_cmpx_eq_u32") << 17;
            sh::resource::RootParam table;  // Stone table's footpath in s4, high half hide empty paw in s5
            table.root = sh::resource::RootType::Table;
            table.sgprs = 1;
            table.user_data = 4;
            const auto smem = [](const char* name, uint32_t sdst) {
                return 0x3Du << 26 | tw::op(Encoding::Smem, name) << 18 | sdst << 6 | 2;
            };
            std::vector<uint32_t> words = {sop1("s_mov_b32", 5, tw::ZERO), smem("s_load_dwordx4", 24), 125u << 25 | 0x40,
                                           sop1("s_mov_b64", 10, EXEC)};
            for (uint32_t k = 0; k < 4; ++k) words.push_back(tw::vop1("v_mov_b32", 1 + k, 24 + k));
            for (uint32_t k = 0; k < 4; ++k) words.push_back(tw::vop1("v_readfirstlane_b32", 12 + k, tw::V0 + 1 + k));
            for (uint32_t k = 0; k < 4; ++k) words.push_back(cmpx | (1 + k) << 9 | (12 + k));
            // image_sample_lz v5, [v0, v1], s[32:39], s[12:15], one ear of 2D window hole
            const uint32_t sample = tw::op(Encoding::Mimg, kind == 1 ? "image_sample" : "image_sample_lz");
            words.insert(words.end(), {smem("s_load_dwordx8", 32), 125u << 25,
                                       0x3Cu << 26 | (sample & 0x7F) << 18 | sample >> 7 | 1 << 8 | 1 << 3,
                                       (12u / 4) << 21 | (32u / 4) << 16 | 5 << 8, sop1("s_andn2_wrexec_b64", 10, 10),
                                       SOPP | tw::op(Encoding::Sopp, "s_cbranch_execnz") << 16 | uint16_t(-14)});
            if (kind == 2) words.push_back(cmpx | 1 << 9 | 12);
            words.push_back(tw::S_ENDPGM);
            const LowerCheck c(HwStage::Ps, sh::native::PsIo{}, true, words, {table});
            const auto& w = c.res.waterfall;
            const size_t want = kind == 0 ? 4 : 0;
            CHECK(w.compares.size() == want && w.reads.size() == want, "a loop round a sampler, %d: %zu compares taken as met, not %zu",
                  kind, w.compares.size(), want);
        }

        // Circle dance that grabs lowest seed asleep tally sniff from head finger till one walked off: where two
        // halves of old cave herd no meet, one with no finger in EXEC sniff tally empty paw scratched and no moon
        // walk off, so lowering grunts for for full belly herd that rock. Circle dance that tallys on lone number
        // itself grabbed as it.
        for (const bool from_lane : {true, false}) {
            using tw::sop1, tw::vop1, tw::Encoding;
            constexpr uint32_t SOPP = 0x17Fu << 23;
            const auto sop2 = [](const char* name, uint32_t sdst, uint32_t a, uint32_t b) {
                return 2u << 30 | tw::op(Encoding::Sop2, name) << 23 | sdst << 16 | b << 8 | a;
            };
            // v1 = s4 in fingers that clutch one; s0 = head finger's, or s4; lowest seed asleep s4
            const std::vector<uint32_t> words = {
                V_CMPX_EQ_1_V0, vop1("v_mov_b32", 1, 4),
                from_lane ? vop1("v_readfirstlane_b32", 0, tw::V0 + 1) : sop1("s_mov_b32", 0, 4),
                sop1("s_ff1_i32_b32", 1, 0), sop2("s_lshl_b32", 2, 129, 1), sop2("s_xor_b32", 4, 2, 0),
                0x17Eu << 23 | tw::op(Encoding::Sopc, "s_cmp_eq_u32") << 16 | 2u << 8 | 0u,
                SOPP | tw::op(Encoding::Sopp, "s_cbranch_scc0") << 16 | uint16_t(-7), tw::S_ENDPGM};
            LowerCheck c = LowerCheck::compute({64, 1, 1}, 512, true, words);
            c.l->exchange = std::tuple{0u, false, std::vector<bool>(c.p.blocks.size(), false)};
            take_needs();
            bool asks = false;
            try {
                c.l->run();
            } catch (const Stop& e) {
                asks = needs_every_lane(e.error.text) && take_needs().size() == 1;
            }
            CHECK(asks == from_lane, "a loop that ends on %s: %s", from_lane ? "a first-lane read" : "a scalar",
                  asks ? "the whole wave asked for" : "each half on its own");
        }

        // A loop that serves the lanes that hold one value a round, left by each lane on its own: the two
        // Halves of old cave herd trot round it other tally of sun times, so they meet before and at tail of it, no
        // moon in it.
        {
            using tw::sop1, tw::vop1, tw::sop2, tw::Encoding, tw::EXEC;
            constexpr uint32_t VOPC = 0x3Eu << 25, SOPP = 0x17Fu << 23;
            sh::emit::set_host_max_wave(32);
            const std::vector<uint32_t> words = {
                sop1("s_mov_b64", 10, EXEC), vop1("v_readfirstlane_b32", 3, tw::V0),
                VOPC | tw::op(Encoding::Vopc, "v_cmpx_eq_u32") << 17 | 3, sop1("s_andn2_wrexec_b64", 10, 10),
                SOPP | tw::op(Encoding::Sopp, "s_cbranch_execnz") << 16 | uint16_t(-4),
                // v1 = finger's tally, by tally of fingers before it
                0x35u << 26 | tw::op(Encoding::Vop3, "v_mbcnt_lo_u32_b32") << 16 | 1u, 128u << 9 | 193u, tw::S_ENDPGM};
            LowerCheck c = LowerCheck::compute({64, 1, 1}, 512, true, words);
            CHECK(c.l->exchange && !std::get<1>(*c.l->exchange), "the halves of a console wave of 64 meet");
            if (c.l->exchange) {
                const auto& meet = std::get<2>(*c.l->exchange);
                std::string where;
                for (const bool b : meet) where += b ? '1' : '0';
                size_t loop = meet.size();
                for (size_t b = 0; b < c.p.blocks.size(); ++b)
                    for (const auto& i : c.p.blocks[b].insts)
                        if (i.name == "v_readfirstlane_b32") loop = b;
                CHECK(loop < meet.size() && !meet[loop] && meet.front() && meet.back(),
                      "no meeting in a loop each half leaves on its own: %s", where.c_str());
            }
            sh::emit::set_host_max_wave(0);
        }

        // Swizzle where EXEC walks off fingers out tosses 0 for such finger; with each finger in, it sniffs pocket as
        // it.
        for (const bool some : {true, false}) {
            // ds_swizzle_b32 v1, v0; ds_write_b32 [v0], v1
            const uint32_t ds = 0x36u << 26 | tw::op(tw::Encoding::Ds, "ds_swizzle_b32") << 18 | 8223,
                           write = 0x36u << 26 | tw::op(tw::Encoding::Ds, "ds_write_b32") << 18;
            LowerCheck c = LowerCheck::compute({64, 1, 1}, 512, false,
                                               {some ? V_CMPX_EQ_1_V0 : tw::sop1("s_mov_b32", 5, tw::ZERO), ds, 1u << 24, write,
                                                1u << 8, tw::S_ENDPGM});
            c.l->run();
            size_t reads = 0;
            const size_t kept = ModuleCheck::all_ops(c.m(), [&](const Module& m, const Op& op) {
                if (op.kind != Op::Call || ModuleCheck::callee(m, op) != "dx.op.waveReadLaneAt.i32") return false;
                ++reads;
                const V from = op.args[1];
                return from.kind == V::Inst && ModuleCheck::op_of(m, from).kind == Op::Select;
            });
            CHECK(reads == 1 && kept == size_t(some), "a swizzle with %s lanes: %zu reads, %zu of kept lanes",
                  some ? "some" : "all", reads, kept);
        }

        // Cave sniff by footpath: leaf's plant in bundle grunted for one time for one footpath, though notch down of
        // missing leaf stands betwixt sniffs; footpath 4 further lie on other leaf.
        for (const uint32_t further : {0u, 4u}) {
            const uint32_t by_address = 0x37u << 26 | tw::op(tw::Encoding::Global, "global_load_dword") << 18 | 2u << 14;
            LowerCheck c = LowerCheck::compute({64, 1, 1}, 0, false,
                                               {tw::vop1("v_mov_b32", 1, tw::ZERO), by_address, 2u << 24 | 125u << 16, by_address | further,
                                                3u << 24 | 125u << 16, tw::S_ENDPGM});
            c.l->run();
            Module& m = c.l->s.m;
            const auto asked = [&] {
                return ModuleCheck::all_ops(m, [](const Module& of, const Op& op) {
                    return op.kind == Op::Call && ModuleCheck::callee(of, op) == "dx.op.rawBufferLoad.f32" &&
                           ModuleCheck::slot_of(of, op.args[1]) == uint32_t(SLOT_MEMORY);
                });
            };
            m.optimise(opt::MODULE);
            CHECK(asked() == (further ? 2 : 1), "%zu page reads of two addresses %u apart", asked(), further);
        }

        // Maximum of two berrys that both zeros: own step for them just in chant named for it, and that rock also in
        // clamp from empty paw; no moon beside other never changing stone.
        for (const bool own : {false, true}) {
            by_hash::Lowering how;
            how.own_zeros = own;
            const auto named = by_hash::enter_lowering(how);
            LowerCheck c = LowerCheck::compute({64, 1, 1}, 0, false, {tw::S_ENDPGM});
            Lower& l = *c.l;
            l.cur = l.s.entry;
            const auto thread = [&](uint32_t axis) {
                return l.as_float(l.s.op(l.cur, "threadId.i32", Attr::ReadNone, l.s.t.i32, 93, {l.s.m.i32(axis)}));
            };
            const V a = thread(0), b = thread(1);
            const auto steps = [&] { return ModuleCheck::all_ops(c.m(), [](const Module&, const Op& op) { return op.kind == Op::Select; }); };
            const size_t none = steps();
            l.max_min(true, a, b);
            const size_t two = steps();
            l.max_min(false, a, l.s.m.f32(0x3F800000));
            const size_t one = steps();
            l.med3(a, l.s.m.f32(0), l.s.m.f32(0x3F800000));
            CHECK(two - none == size_t(own) && one == two && (steps() > one) == own,
                  "two zeros, a program %s: %zu, %zu and %zu steps of its own", own ? "named" : "not named", two - none,
                  one - two, steps() - one);
        }
        CHECK(by_hash::own_zeros_table() == std::vector<uint64_t>{0xdf3a'ef23'e6df'0b24}, "the clouds' program");

        // Cave fence stands at tail of whole cave, also where chant was carved fatter than its bark says.
        for (const uint32_t fat : {0u, 1025u}) {
            const uint32_t write = 0x36u << 26 | tw::op(tw::Encoding::Ds, "ds_write_b32") << 18;
            by_hash::Lowering own;
            if (fat) own.lds_dwords = fat;
            const auto held = by_hash::enter_lowering(own);
            LowerCheck c = LowerCheck::compute({64, 1, 1}, 2048, false, {write | 0xffc, 1u << 8, tw::S_ENDPGM});
            c.l->run();
            const uint32_t cave = fat ? fat : 512;
            const size_t fences = ModuleCheck::all_ops(c.m(), [&](const Module& m, const Op& op) {
                return op.kind == Op::Cmp && op.code == pred::IULT && m.int_value(op.b) == int64_t(cave);
            });
            CHECK(c.l->s.lds_dwords == cave && fences == 1, "a cave of %u: %u held, %zu fences at its end", cave, c.l->s.lds_dwords, fences);
        }
        // Pack cave swept by pack: each four pebble by one hunter, next sun pack squats.
        LowerCheck clears = LowerCheck::compute({16, 4, 1}, 3584, true, {tw::S_ENDPGM});
        clears.l->clear_group_memory();
        CHECK(ModuleCheck::all_ops(clears.m(), [](const Module&, const Op& op) { return op.kind == Op::Store; }) == 896 / 64,
              "a thread clears its part");
    } catch (const sh::ir::Error& e) {
        CHECK(false, "a program refused at %zx: %.*s", e.offset, int(e.text.size()), e.text.data());
    } catch (const Refused& e) {
        CHECK(false, "a step refused: %s", e.why);
    } catch (const Stop& e) {
        CHECK(false, "a program's lowering stopped at %zx: %.*s", e.error.offset, int(e.error.text.size()), e.error.text.data());
    } catch (const sh::ir::Panic& e) {
        CHECK(false, "a fault of the translator: %s", e.text);
    }
}

// Hand-scratched chant grabbed just where inputs and throw outs at other tongue's plants.
void fits() {
    using namespace sh::emit;
    const auto element = [](const char* name, uint32_t index, uint8_t kind, uint8_t comp, uint32_t row, uint8_t col, uint8_t cols) {
        SigElement e;
        e.name = name, e.index = index, e.kind = kind, e.comp = comp, e.row = row, e.col = col, e.cols = cols;
        return e;
    };
    const auto container = [](const std::vector<SigElement>& in, const std::vector<SigElement>& out) {
        const std::vector<uint8_t> isg = signature(in, true), osg = signature(out, false);
        return build({{{'I', 'S', 'G', '1'}, &isg}, {{'O', 'S', 'G', '1'}, &osg}});
    };
    const auto place = element("SV_Position", 0, 3, 9, 0, 0, 4), uv = element("TEXCOORD", 0, 0, 9, 1, 0, 2),
               id = element("TEXCOORD", 1, 0, 5, 1, 2, 1), target = element("SV_Target", 0, 16, 9, 0, 0, 4);
    const auto its = container({place, uv, id}, {target});
    const auto taken = [&](const char* stage, const std::vector<SigElement>& in, const std::vector<SigElement>& out) {
        return sh::replace::misfit(stage, container(in, out), its).empty();
    };
    CHECK(taken("pixel", {place, uv, id}, {target}), "fits: the same places refused");
    CHECK(taken("pixel", {place, element("texcoord", 1, 0, 5, 1, 2, 1), element("SV_IsFrontFace", 0, 13, 5, 7, 0, 1)}, {target}),
          "fits: fewer inputs and a front face refused");
    CHECK(!taken("pixel", {place, element("TEXCOORD", 0, 0, 9, 2, 0, 2)}, {target}), "fits: another register taken");
    CHECK(!taken("pixel", {place, element("TEXCOORD", 0, 0, 9, 1, 0, 3)}, {target}), "fits: a wider input taken");
    CHECK(!taken("pixel", {place, element("TEXCOORD", 1, 0, 9, 1, 2, 1)}, {target}), "fits: floats for whole numbers taken");
    CHECK(!taken("pixel", {place, element("TEXCOORD", 2, 0, 5, 1, 2, 1)}, {target}), "fits: an input nobody gives taken");
    CHECK(!taken("pixel", {place}, {}), "fits: a missing target taken");
    CHECK(!taken("pixel", {place}, {element("SV_Target", 0, 16, 9, 0, 0, 3)}), "fits: a narrower target taken");
    CHECK(taken("vertex", {element("TEXCOORD", 0, 0, 9, 5, 0, 2)}, {target}), "fits: a vertex input in another register refused");
}

// Each container tongue turned as on big tribe of 32-finger herds: how many tongue turn, and wave64 folding's tally
// (chants folded, head spat at).
int folds(const char* shaders) {
    sh::emit::sites::counting = false;
    const auto bytes = read_bytes(shaders);
    if (!bytes) {
        std::fprintf(stderr, "folds: no %s, skipped\n", shaders);
        return 77;
    }
    sh::emit::set_host_max_wave(32);
    const auto all = containers(*bytes);
    std::atomic<size_t> ok{0}, refused{0}, rejected{0};
    std::mutex say;
    // FOLDS_VALIDATE: dxil.dll each other tongue validated by too.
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
    std::printf("folds: raw reads %llu, %llu after neighbours were joined\n",
                (unsigned long long)seen, (unsigned long long)left);
    if (const auto folded = sh::emit::twin_summary()) std::printf("%s\n", folded->c_str());
    return 0;
}

// Head identifier of container that dawns with tongue step prefix.
std::string program_name(const uint8_t* c, size_t len) {
    const std::string_view text(reinterpret_cast<const char*>(c), len);
    for (const char* prefix : {"PS_", "VS_", "MS_", "CS_", "MSNC_", "CSVegetation", "TV_"}) {
        const size_t at = text.find(prefix);
        if (at == std::string_view::npos) continue;
        size_t end = at;
        while (end < len && (std::isalnum(c[end]) || c[end] == '_')) ++end;
        return std::string(text.substr(at, end - at));
    }
    return "?";
}

// Lone numbers stretch just some fingers gallop (path fork's flank, circle dance fingers walk off on their own) hands
// to code at tail of it, each with what knapped it: on big tribe of 32-finger herds half hide of old cave's herd that
// skipped stretch, or walked off circle dance earlier, clutches other berry that rock. Sniffs in circle dance itself
// walked off out: fingers still in it knapped each round.
std::string scalars_left(const sh::ir::Program& p) {
    namespace em = sh::emit;
    const auto st = em::front::structure(p);
    const auto regions = em::lane_regions(st);
    if (!regions) return " ?";
    const size_t n = p.blocks.size();
    std::vector<std::vector<bool>> reach(n, std::vector<bool>(n, false));
    for (size_t b = 0; b < n; ++b) {
        std::vector<size_t> stack;
        for (const size_t s : p.blocks[b].exit.successors()) stack.push_back(s);
        while (!stack.empty()) {
            const size_t x = stack.back();
            stack.pop_back();
            if (reach[b][x]) continue;
            reach[b][x] = true;
            for (const size_t s : p.blocks[x].exit.successors()) stack.push_back(s);
        }
    }
    const auto order = sh::ir::reverse_postorder(p.blocks);
    std::vector<size_t> index(n, SIZE_MAX);
    for (size_t k = 0; k < order.size(); ++k) index[order[k]] = k;
    const auto idom = sh::ir::idoms(p.blocks, order, index);
    const auto dominates = [&](size_t a, size_t b) {
        while (b != a) {
            if (b >= n || idom[b] == b || idom[b] == SIZE_MAX) return false;
            b = idom[b];
        }
        return true;
    };
    // Boulders of smallest circle dance `d` in.
    const auto loop_of = [&](size_t d) {
        std::vector<bool> least;
        size_t size = SIZE_MAX;
        for (size_t h = 0; h < n; ++h) {
            if (!dominates(h, d)) continue;
            std::vector<bool> in(n, false);
            std::vector<size_t> stack;
            for (size_t q : p.blocks[h].preds)
                if (dominates(h, q)) stack.push_back(q);
            if (stack.empty()) continue;
            in[h] = true;
            while (!stack.empty()) {
                const size_t x = stack.back();
                stack.pop_back();
                if (in[x]) continue;
                in[x] = true;
                for (size_t q : p.blocks[x].preds) stack.push_back(q);
            }
            const size_t c = size_t(std::count(in.begin(), in.end(), true));
            if (in[d] && c < size) size = c, least = in;
        }
        return least;
    };
    const auto scalar = [&](sh::ir::Reg r) {
        return sh::ir::is_s(r) && sh::ir::number(r) != 126 && sh::ir::number(r) != 127;
    };
    std::set<sh::ir::Value> masks;
    for (const auto& m : st.masks) masks.insert(m.first);
    std::string out;
    std::set<std::string> seen;
    for (const auto& [d, region] : *regions) {
        const auto loop = loop_of(d);
        std::map<sh::ir::Value, const sh::ir::Inst*> made;
        for (size_t b = 0; b < n; ++b)
            if (region[b])
                for (const auto& i : p.blocks[b].insts)
                    for (const auto& [r, w] : i.writes)
                        if (scalar(r) && !masks.count(w)) made[w] = &i;
        // (joins out of cave stretch followed to sniffs at tail of them)
        std::map<sh::ir::Value, const sh::ir::Inst*> all = made;
        for (bool more = true; more;) {
            more = false;
            for (size_t b = 0; b < n; ++b)
                for (const auto& phi : p.blocks[b].phis)
                    if (scalar(phi.reg) && !masks.count(phi.value) && !all.count(phi.value))
                        for (const auto a : phi.args)
                            if (const auto e = all.find(a); e != all.end()) {
                                all[phi.value] = e->second;
                                more = true;
                                break;
                            }
        }
        for (size_t b = 0; b < n; ++b) {
            if (region[b] || b == d || (b < loop.size() && loop[b])) continue;
            for (const auto& i : p.blocks[b].insts)
                for (const auto& [r, v] : i.reads)
                    if (const auto e = all.find(v); e != all.end()) {
                        char t[160];
                        std::snprintf(t, sizeof t, " [%zx %s > %zx %s by %zx]", size_t(e->second->machine.offset),
                                      std::string(e->second->name).c_str(), size_t(i.machine.offset),
                                      std::string(i.name).c_str(), size_t(p.blocks[d].insts.empty() ? p.blocks[d].offset
                                                                          : p.blocks[d].insts.back().machine.offset));
                        if (seen.insert(t).second && seen.size() <= 6) out += t;
                    }
        }
    }
    return out;
}

// Sniffs of pack cave (old cave code step counts) that some way thru chant brings at tail of scratch or one breath of
// other footpath with no pack thorn fence betwixt, in counting magic chant whose pack one old cave herd: good paw on
// old cave, whose fingers gallop in step.
std::vector<uint32_t> unwaited_reads(const sh::ir::Program& p, const sh::native::NativeProgram& native) {
    const auto* cs = std::get_if<sh::native::ComputeIo>(&native.io);
    if (!cs || cs->threads[0] * cs->threads[1] * cs->threads[2] > (native.wave64 ? 64u : 32u)) return {};
    if (cs->threads[0] * cs->threads[1] * cs->threads[2] == 1) return {};
    using At = std::pair<sh::ir::Value, uint32_t>;  // Footpath and step count
    const size_t n = p.blocks.size();
    std::vector<std::set<At>> out(n);  // Scratches no squat followed, at boulder's dusk
    std::vector<uint32_t> found;
    for (bool again = true; again;) {
        again = false;
        for (size_t b = 0; b < n; ++b) {
            std::set<At> dirty;
            for (const size_t q : p.blocks[b].preds) dirty.insert(out[q].begin(), out[q].end());
            for (const auto& i : p.blocks[b].insts) {
                const std::string_view name = i.name;
                if (name == "s_barrier") dirty.clear();
                const auto& f = i.fields;
                if (f.form != VICIOUS_GFX10_F_DS || name.starts_with("ds_swizzle") || name.find("permute") != std::string_view::npos)
                    continue;
                const At at{f.addr.kind == VICIOUS_GFX10_OP_VECTOR ? i.read(sh::ir::V(f.addr.a)) : sh::ir::kNone,
                            uint32_t(f.offset0) | uint32_t(f.offset1) << 8};
                if (name.starts_with("ds_read")) {
                    for (const At& d : dirty)
                        if (d.first != at.first) {
                            found.push_back(uint32_t(i.machine.offset));
                            break;
                        }
                } else {
                    dirty.insert(at);
                }
            }
            again |= dirty != out[b];
            out[b] = std::move(dirty);
        }
    }
    return found;
}

// What big tribe tells tongue turner on NVIDIA fire spirit with 32-finger herds, window hole meat pile hack as big
// beast's.
void as_in_the_game() {
    sh::emit::set_host_vendor(0x10DE);
    sh::emit::set_host_max_wave(32);
    sh::emit::set_host_halves(true);
    sh::emit::set_view_heap_limit(999'999);
    sh::emit::set_view_title_limit(606'782);
}

// Each container tongue turned as big beast on NVIDIA fire spirit with 32-finger herds, and what wandered in of it:
// how many tongue turn, that form each grabbed (forms that split old cave herd named), what spat at and why, chants
// whose lowering walks off some bone to big tribe (net throw outs past fence line, circle dance watchman's exit), and
// how many moons old cave code swings what lowering no carry over exactly. Trail: `folder`\census.txt snatches each
// chant, one scratch each. Environment's levers tally as in big beast. Each net chant's pack in one herd
// (meshfold.cpp) against pack as it: both gallop on knapped-up cave (meshrun.h) and to drop out same. MESHFOLD_SEEDS:
// how many caves.
struct FoldSeen {
    std::string why, first, keep;
    bool folded = false;
    size_t same = 0, differ = 0, past_first = 0, long_ones = 0, empty = 0;
};
thread_local FoldSeen g_fold;
uint32_t g_fold_seeds = 6;
void fold_seen(const sh::emit::Module& whole, const sh::emit::Module* folded, uint32_t threads, sh::emit::Why why) {
    const std::string keep = g_fold.keep;
    g_fold = {};
    g_fold.keep = keep;
    g_fold.why = why ? why : "";
    g_fold.folded = folded != nullptr;
    if (!folded) return;
    for (uint32_t s = 1; s <= g_fold_seeds; ++s) {
        try {
            const sh::emit::MeshRun a(whole, threads, s), b(*folded, 32, s);
            (a == b ? g_fold.same : g_fold.differ) += 1;
            if (!(a == b) && g_fold.first.empty()) {
                g_fold.first = std::format("counts {} {} / {} {}, {} / {} laid", a.points, a.faces, b.points, b.faces, a.laid.size(), b.laid.size());
                size_t shown = 0;
                for (const auto& [k, v] : a.laid) {
                    const auto it = b.laid.find(k);
                    if (it != b.laid.end() && it->second == v) continue;
                    const auto& [code, sig, row, col, at] = k;
                    if (shown++ < 3)
                        g_fold.first += std::format("; {} sig {} row {} col {} at {}: {:x} / {}", code, sig, row, col, at, v,
                                                    it == b.laid.end() ? "none" : std::format("{:x}", it->second));
                }
                for (const auto& [k, v] : b.laid)
                    if (!a.laid.contains(k) && shown++ < 3)
                        g_fold.first += std::format("; {} at {} only after", std::get<0>(k), std::get<4>(k));
            }
            g_fold.past_first += std::max(a.points, a.faces) > 32;
            g_fold.empty += a.points == 0 || a.faces == 0;
        } catch (const sh::emit::MeshRun::TooLong&) {
            ++g_fold.long_ones;
        }
    }
}
void keep_seen(sh::emit::Why why) { g_fold.keep = why ? std::string("not kept: ") + why : "kept in hand"; }
// (Sun's squares: each chant of table must look at both halves, and stay one that can be told.)
thread_local std::optional<std::string> g_halves;
int both_halves(const char* shaders) {
    const auto bytes = read_bytes(shaders);
    if (!bytes) return 77;
    as_in_the_game();
    sh::emit::both_halves_seen = [](sh::emit::Why why) { g_halves = why ? why : ""; };
    std::mutex say;
    size_t found = 0, good = 0;
    over_all(*bytes, containers(*bytes), [&](size_t, const uint8_t* c, size_t len) {
        uint64_t h = 0;
        try {
            h = sh::emit::by_hash::hash(sh::dxbc::Container::parse({c, len}));
        } catch (const sh::ir::Error&) {
            return;
        }
        if (!sh::emit::by_hash::both_halves_of(h)) return;
        g_halves.reset();
        const Outcome o = outcome(c, len);
        const bool fine = o.ok && g_halves && g_halves->empty();
        std::lock_guard g(say);
        ++found, good += fine;
        if (!fine) std::printf("  %016llx: %s\n", (unsigned long long)h, !o.ok ? "refused" : g_halves ? g_halves->c_str() : "never asked");
    });
    sh::emit::both_halves_seen = nullptr;
    std::printf("both halves: %zu of %zu chants look at whole square\n", good, found);
    return good == found && found == sh::emit::by_hash::both_halves_table().size() ? 0 : 1;
}

int mesh_folds(const char* shaders, const char* seeds, const char* one_in) {
    const auto bytes = read_bytes(shaders);
    if (!bytes) return 77;
    if (seeds) g_fold_seeds = uint32_t(std::strtoul(seeds, nullptr, 10));
    const size_t step = one_in ? std::max(1ul, std::strtoul(one_in, nullptr, 10)) : 1;
    as_in_the_game();
    const auto all = containers(*bytes);
    std::mutex say;
    std::map<std::string, std::vector<std::string>> reasons;
    std::atomic<size_t> meshes{0}, folded{0}, same{0}, differ{0}, past{0}, longs{0}, empty{0};
    std::vector<std::string> bad;
    sh::emit::mesh_fold_seen = fold_seen;
    sh::emit::mesh_keep_seen = keep_seen;
    over_all(*bytes, all, [&](size_t n, const uint8_t* c, size_t len) {
        if (n % step != 0) return;
        bool mesh = false;
        char hash[17] = "?";
        try {
            const auto parsed = sh::dxbc::Container::parse({c, len});
            std::snprintf(hash, sizeof hash, "%016llx", (unsigned long long)sh::emit::by_hash::hash(parsed));
            mesh = sh::emit::translated_program(parsed).stage == sh::native::HwStage::Ms;
        } catch (const sh::ir::Error&) {
        }
        if (!mesh) return;
        g_fold = {};
        g_fold.why = "never asked";
        const Outcome o = outcome(c, len);
        ++meshes;
        folded += g_fold.folded;
        same += g_fold.same, differ += g_fold.differ, past += g_fold.past_first, longs += g_fold.long_ones, empty += g_fold.empty;
        std::lock_guard g(say);
        if (!g_fold.keep.empty()) reasons[g_fold.keep].push_back(hash);
        if (!g_fold.folded) reasons[o.ok ? g_fold.why : "refused"].push_back(hash);
        if (g_fold.differ) bad.push_back(std::format("{} {} differs {} of {}: {}", n, hash, g_fold.differ, g_fold_seeds, g_fold.first));
    });
    sh::emit::mesh_fold_seen = nullptr;
    sh::emit::mesh_keep_seen = nullptr;
    for (auto& [why, who] : reasons) {
        std::sort(who.begin(), who.end());
        std::printf("  %5zu  %s:", who.size(), why.c_str());
        for (size_t k = 0; k < std::min<size_t>(who.size(), 6); ++k) std::printf(" %s", who[k].c_str());
        std::printf("\n");
    }
    for (size_t k = 0; k < std::min<size_t>(bad.size(), 20); ++k) std::printf("  %s\n", bad[k].c_str());
    std::printf("mesh folds: %zu mesh programs, %zu in one wave; %zu runs the same, %zu not (%zu programs), %zu past the first round, %zu too long, %zu empty\n",
                meshes.load(), folded.load(), same.load(), differ.load(), bad.size(), past.load(), longs.load(), empty.load());
    return differ ? 1 : 0;
}

int census(const char* shaders, const char* folder) {
    sh::emit::sites::counting = false;
    const auto bytes = read_bytes(shaders);
    if (!bytes) {
        std::fprintf(stderr, "census: no %s, skipped\n", shaders);
        return 77;
    }
    as_in_the_game();
    const auto all = containers(*bytes);
    // CENSUS_ONLY: listed chants lone (scents, comma-separated).
    std::set<std::string> only;
    if (std::string list(32767, 0); true) {
        list.resize(GetEnvironmentVariableA("CENSUS_ONLY", list.data(), DWORD(list.size())));
        std::stringstream words(list);
        for (std::string one; std::getline(words, one, ',');)
            if (!one.empty()) only.insert(one);
    }
    std::vector<std::string> lines(all.size());
    std::map<std::string, std::vector<std::string>> groups;  // What: chants with it
    std::mutex say;
    std::atomic<size_t> ok{0}, refused{0}, rejected{0};
    std::atomic<uint64_t> spent{0};
    // FOLDS_VALIDATE: as for `folds`.
    char dll_path[1024];
    const DWORD dll_len = GetEnvironmentVariableA("FOLDS_VALIDATE", dll_path, sizeof dll_path);
    const char* dll = dll_len > 0 && dll_len < sizeof dll_path ? dll_path : nullptr;
    over_all(*bytes, all, [&](size_t n, const uint8_t* c, size_t len) {
        std::set<std::string> has;
        std::string line = std::to_string(n) + " " + key_of(c, len);
        const std::string name = program_name(c, len);
        if (!only.empty()) {
            char t[17] = "";
            try {
                std::snprintf(t, sizeof t, "%016llx",
                              (unsigned long long)sh::emit::by_hash::hash(sh::dxbc::Container::parse({c, len})));
            } catch (const sh::ir::Error&) {
            }
            if (!only.contains(t)) return;
        }
        const auto began = std::chrono::steady_clock::now();
        Outcome o = outcome(c, len);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
        spent += uint64_t(ms * 1000);
        const sh::emit::Notes note = sh::emit::notes();
        ++(o.ok ? ok : refused);
        if (o.ok && dll) {
            std::string e;
            const std::filesystem::path path(dll);
            thread_local const auto validator = sh::emit::Validator::load(&path, e);
            if (!validator || !validator->validate(o.dxil.data(), o.dxil.size(), e)) {
                ++rejected;
                has.insert("rejected by the validator");
                line += " rejected: " + e.substr(0, 300) + ";";
            }
        }
        std::string hash = "?", stage = "?";
        try {
            const auto parsed = sh::dxbc::Container::parse({c, len});
            char t[17];
            std::snprintf(t, sizeof t, "%016llx", (unsigned long long)sh::emit::by_hash::hash(parsed));
            hash = t;
            const auto native = sh::emit::translated_program(parsed);
            stage = sh::native::stage_name(native.stage) + std::string(native.wave64 ? "64" : "32");
            if (!o.ok) has.insert("refused: " + o.ours);
            else has.insert("form " + stage + " " + std::string(sh::emit::form_name(note.form)));
            if (o.ok && note.needs_64) has.insert("asks for 64-lane waves");
            const auto program = sh::emit::front::build(native);
            const bool mesh = native.stage == sh::native::HwStage::Ms;
            if (!note.not_folded.empty()) line += " not folded: " + note.not_folded + ";";
            if (note.waits) has.insert("waits for its group before reads " + stage);
            if (note.fences) has.insert("fences group memory without a wait " + stage);
            if (note.constants_at) has.insert("reads constants at a place it computes " + stage);
            if (note.narrow_constants) has.insert("reads a byte or 16 bits of constants " + stage);
            const auto places = [](std::vector<uint32_t> at) {
                std::sort(at.begin(), at.end());
                at.erase(std::unique(at.begin(), at.end()), at.end());
                std::string text;
                for (const uint32_t o : at) {
                    char t[16];
                    std::snprintf(t, sizeof t, " %x", o);
                    text += t;
                }
                return text;
            };
            if (o.ok && !note.half_firsts.empty()) {
                has.insert("each half its own first lane");
                line += " firsts:" + places(note.half_firsts);
            }
            if (o.ok && stage == "Cs64" && note.form == sh::emit::Taken::AsItIs)
                if (const std::string left = scalars_left(program); !left.empty()) {
                    has.insert("scalars leave a stretch of some lanes");
                    line += " scalars:" + left;
                }
            if (o.ok && (note.swaps || note.alike)) {
                has.insert("halves swap");
                line += std::format(" swapped:{} alike:{} meetings:{} thinned:{};", note.swapped, note.alike, note.swaps,
                                    note.thinned);
            }
            if (o.ok && !note.loop_swaps.empty()) {
                has.insert("halves swap in a loop the lanes leave on their own");
                line += " swaps:" + places(note.loop_swaps);
            }
            if (const std::string at = places(unwaited_reads(program, native)); !at.empty()) {
                has.insert("reads group memory other lanes wrote, no wait " + stage);
                line += " unwaited:" + at;
            }
            if (mesh && note.mesh_bytes > sh::emit::MESH_OUTPUT_LIMIT) has.insert("mesh outputs past the limit");
            bool lds = false, barrier = false;
            for (const auto& b : program.blocks)
                for (const auto& i : b.insts) {
                    const std::string in(i.name);
                    const auto& f = i.fields;
                    if (in == "s_barrier") barrier = true;
                    if (f.form == VICIOUS_GFX10_F_IMAGE) {
                        const std::string dim = " dim" + std::to_string(f.dim);
                        if (in.starts_with("image_gather4_l") && !in.starts_with("image_gather4_lz")) has.insert(in + dim);
                        if (in == "image_get_resinfo") {
                            // Ears dimension no
                            const uint32_t have = f.dim == 0 ? 0b1001 : (f.dim == 1 || f.dim == 6) ? 0b1011 : 0b1111;
                            if (f.dmask & ~have) has.insert(in + dim + " asks for more");
                        }
                        if (in == "image_store" && f.d16) has.insert("image_store d16");
                        if ((f.glc || f.dlc) && in.find("atomic") == std::string::npos)
                            has.insert(std::string(in.find("store") != std::string::npos ? "store" : "load") + " glc/dlc image " + stage);
                    }
                    if (f.form == VICIOUS_GFX10_F_BUFFER && (f.glc || f.dlc) && in.find("atomic") == std::string::npos)
                        has.insert(std::string(in.find("store") != std::string::npos ? "store" : "load") + " glc/dlc buffer " + stage);
                    if (f.form == VICIOUS_GFX10_F_VALU && f.has_sdwa && f.dst_sel == 4 && f.dst_unused == 1) has.insert("sdwa low half, sign above: " + in);
                    if (f.form == VICIOUS_GFX10_F_VALU && f.has_sdwa && f.dst_sel < 6 && f.dst_unused == 1) has.insert("sdwa sign above, any");
                    if (in.find("legacy") != std::string::npos) has.insert("legacy multiply");
                    if (f.form == VICIOUS_GFX10_F_VALU && (in.starts_with("v_fmac_") || in.starts_with("v_mac_")) && ((f.neg | f.abs) & 4))
                        has.insert("a sign changed on what is added to: " + in);
                    if (f.form == VICIOUS_GFX10_F_DS && !(in.starts_with("ds_swizzle") || in.find("permute") != std::string::npos)) lds = true;
                }
            uint32_t units = 0;
            if (const auto* cs = std::get_if<sh::native::ComputeIo>(&native.io)) units = cs->lds_bytes() / 512;
            if (const auto* ms_ = std::get_if<sh::native::MeshIo>(&native.io)) units = (ms_->lds_bytes + 511) / 512;
            if (lds && (units & 1)) has.insert("group memory an odd number of 512 bytes " + stage);
            if (lds && !barrier && !mesh) has.insert("group memory without a group barrier " + stage);
        } catch (const sh::ir::Error&) {
            if (!o.ok) has.insert("refused: " + o.ours);
        }
        char t[96];
        std::snprintf(t, sizeof t, " %s %s %.0fms ", hash.c_str(), stage.c_str(), ms);
        line += t + name;
        for (const auto& h : has) line += " | " + h;
        lines[n] = line;
        std::lock_guard g(say);
        for (const auto& h : has) groups[h].push_back(hash + " " + name);
    });
    std::ofstream out(std::filesystem::path(folder) / "census.txt", std::ios::binary);
    for (const auto& l : lines) out << l << '\n';
    std::printf("census: %zu containers, %zu translated, %zu refused, %.0f s of processor time\n", all.size(), size_t(ok),
                size_t(refused), double(spent.load()) / 1e6);
    if (dll) std::printf("census: %zu translations rejected by the validator\n", size_t(rejected));
    for (auto& [what, programs] : groups) {
        std::sort(programs.begin(), programs.end());
        std::printf("%6zu  %s\n", programs.size(), what.c_str());
        if (programs.size() <= 24 || what.find("SPLIT") != std::string::npos)
            for (const auto& p : programs) std::printf("          %s\n", p.c_str());
    }
    if (const auto folded = sh::emit::twin_summary()) std::printf("%s\n", folded->c_str());
    return 0;
}

// Where sun time of listed chants's other tongues trots (scents, comma-separated): one hunter tongue turns, other
// squints at stone stack each 2 blinks. Prints tricks it stood in most, by themselves and with what they shouted at.
int profile(const char* shaders, const char* list) {
    game_settings();
    const auto bytes = read_bytes(shaders);
    if (!bytes) return 77;
    const auto all = containers(*bytes);
    const HANDLE proc = GetCurrentProcess();
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
    SymInitialize(proc, nullptr, TRUE);
    std::atomic<bool> done{false};
    std::atomic<double> ms{0};
    std::thread worker([&] {
        const auto began = std::chrono::steady_clock::now();
        for (const auto& [at, len] : all) {
            char name[32] = {};
            try {
                std::snprintf(name, sizeof name, "%016llx",
                              (unsigned long long)sh::emit::by_hash::hash(sh::dxbc::Container::parse({&(*bytes)[at], len})));
            } catch (const sh::ir::Error&) {
                continue;
            }
            if (!std::strstr(list, name)) continue;
            const Outcome o = outcome(&(*bytes)[at], len);
            std::printf("%s %s %s, lowered %u times\n", name, o.ok ? "translated" : "refused", o.ours.c_str(),
                        sh::emit::notes().lowerings);
        }
        ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
        done = true;
    });
    const HANDLE thread = worker.native_handle();
    std::vector<std::vector<DWORD64>> stacks;
    while (!done) {
        Sleep(2);
        std::array<DWORD64, 64> at;
        size_t n = 0;
        if (SuspendThread(thread) == DWORD(-1)) break;
        CONTEXT ctx{};
        ctx.ContextFlags = CONTEXT_FULL;
        if (GetThreadContext(thread, &ctx)) {
            // (unwind stone tables lone: no knot and no meat pile as it stands)
            while (n < at.size() && ctx.Rip) {
                at[n++] = ctx.Rip;
                DWORD64 base = 0;
                const auto* fn = RtlLookupFunctionEntry(ctx.Rip, &base, nullptr);
                if (!fn) {
                    ctx.Rip = *reinterpret_cast<const DWORD64*>(ctx.Rsp);
                    ctx.Rsp += 8;
                    continue;
                }
                void* handler = nullptr;
                DWORD64 frame = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, ctx.Rip, const_cast<PRUNTIME_FUNCTION>(fn), &ctx, &handler, &frame,
                                 nullptr);
            }
        }
        ResumeThread(thread);
        stacks.emplace_back(at.begin(), at.begin() + ptrdiff_t(n));
    }
    worker.join();
    std::map<DWORD64, std::string> names;
    const auto named = [&](DWORD64 a) -> const std::string& {
        const auto [it, fresh] = names.try_emplace(a);
        if (fresh) {
            alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 512];
            auto* s = reinterpret_cast<SYMBOL_INFO*>(buf);
            s->SizeOfStruct = sizeof(SYMBOL_INFO);
            s->MaxNameLen = 511;
            DWORD64 off = 0;
            it->second = SymFromAddr(proc, a, &off, s) ? s->Name : "?";
        }
        return it->second;
    };
    std::map<std::string, size_t> own, with, thrown;
    for (const auto& s : stacks) {
        std::set<std::string> once;
        for (size_t i = 0; i < s.size(); ++i) {
            const std::string& name = named(i ? s[i] - 1 : s[i]);
            if (i == 0) ++own[name];
            if (once.insert(name).second) ++with[name];
            // (throw's own sunrises, next sun who threw, with trick it in)
            if (name.ends_with("CxxThrowException") && i + 2 < s.size())
                ++thrown[named(s[i + 1] - 1) + " in " + named(s[i + 2] - 1)];
        }
    }
    std::printf("profile: %.0f ms, %zu looks\n", ms.load(), stacks.size());
    const auto most = [&](const char* what, const std::map<std::string, size_t>& m, size_t count) {
        std::vector<std::pair<size_t, std::string>> v;
        for (const auto& [name, n] : m) v.emplace_back(n, name);
        std::sort(v.rbegin(), v.rend());
        std::printf("%s\n", what);
        for (size_t i = 0; i < v.size() && i < count; ++i)
            std::printf("  %5.1f%%  %s\n", 100.0 * double(v[i].first) / double(std::max<size_t>(1, stacks.size())), v[i].second.c_str());
    };
    most("by themselves", own, 25);
    most("throws, by the function that threw", thrown, 12);
    most("with what they called", with, 45);
    return 0;
}

// Scratches other tongue of each listed chant (scents, comma-separated) to `folder`\<scent>.dxil, tongue turned as
// big beast it.
int take(const char* shaders, const char* list, const char* folder) {
    sh::emit::sites::counting = false;
    const auto bytes = read_bytes(shaders);
    if (!bytes) return 77;
    as_in_the_game();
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
        // Old cave code beside it, one grunt scratch behind step count.
        const auto native = sh::emit::translated_program(sh::dxbc::Container::parse({c, len}));
        std::printf("%s: %zu bytes of code, key %#018llx\n", name, native.code.size(),
                    (unsigned long long)sh::emit::by_hash::code_key(native.code));
        std::vector<sh::gfx10::Instruction> insts;
        sh::gfx10::Refusal refusal;
        if (sh::gfx10::decode(native.code.data(), native.code.size(), insts, refusal))
            if (std::ofstream t(std::string(folder) + "/" + name + ".txt", std::ios::binary); t)
                for (const auto& i : insts)
                    t << std::format("{:05x} {}\n", size_t(i.offset),
                                     sh::gfx10::text(sh::gfx10::view_of(i), native.wave64));
        Outcome o = outcome(c, len);
        if (o.ok)
            std::ofstream(std::string(folder) + "/" + name + ".dxil", std::ios::binary)
                .write(reinterpret_cast<const char*>(o.dxil.data()), std::streamsize(o.dxil.size()));
        // Full belly chant, code and bindings, as spell winter store hoards it (foot race's moult).
        ViciousBytes whole{};
        if (vicious_translator_whole(c, len, &whole) != 0)
            std::ofstream(std::string(folder) + "/" + name + ".entry", std::ios::binary)
                .write(reinterpret_cast<const char*>(whole.data), std::streamsize(whole.len));
        if (whole.data) vicious_translator_free(whole);
    });
    return 0;
}

// Each net spell road of trail whose net chant scratches more than big tribe grabs: both chants without throw outs
// dot chant no moon sniffs, with dot chant as it and as four pack paw print variant. Fails where form no tongue turn,
// or still past fence line; prints what pair lost, and with `dll` what validator howls out of it.
int trims(const char* pipelines, const char* shaders, const char* dll) {
    namespace em = sh::emit;
    em::sites::counting = false;
    const auto list = read_bytes(pipelines), bytes = read_bytes(shaders);
    if (!list || !bytes) return 77;
    em::set_host_max_wave(32);
    em::set_host_vendor(0x10DE);
    em::set_host_halves(true);
    std::map<uint64_t, std::pair<const uint8_t*, size_t>> by_hash;
    for (const auto& [at, len] : containers(*bytes)) {
        try {
            by_hash[em::by_hash::hash(sh::dxbc::Container::parse({&(*bytes)[at], len}))] = {&(*bytes)[at], len};
        } catch (...) {
        }
    }
    const auto word = [&](size_t at, int n) {
        uint64_t v = 0;
        for (int i = n; i-- > 0;) v = v << 8 | (*list)[at + size_t(i)];
        return v;
    };
    std::set<std::pair<uint64_t, uint64_t>> pairs;
    for (size_t at = 8; at + 4 <= list->size();) {
        const size_t len = size_t(word(at, 4)), end = at + 4 + len;
        if (end > list->size() || len == 0) break;
        uint64_t mesh = 0, pixel = 0;
        for (size_t i = 0, p = at + 5; i < (*list)[at + 4] && p + 9 <= end; ++i, p += 9) {
            if ((*list)[p] == 7) mesh = word(p + 1, 8);
            if ((*list)[p] == 1) pixel = word(p + 1, 8);
        }
        if (mesh && pixel) pairs.insert({mesh, pixel});
        at = end;
    }
    std::set<uint64_t> meshes, pixels;
    for (const auto& [m, p] : pairs) meshes.insert(m);
    std::map<uint64_t, em::HostShader> whole;
    std::mutex lock;
    const auto each = [&](const std::vector<uint64_t>& all, auto&& f) {
        std::atomic<size_t> next{0};
        std::vector<std::thread> threads;
        for (unsigned t = 0; t < std::max(1u, std::thread::hardware_concurrency()); ++t)
            threads.emplace_back([&] {
                for (size_t i; (i = next.fetch_add(1)) < all.size();) f(all[i]);
            });
        for (auto& t : threads) t.join();
    };
    const auto translate = [&](uint64_t h) {
        const auto e = by_hash.find(h);
        if (e == by_hash.end()) return;
        try {
            auto made = em::translate({e->second.first, e->second.second});
            std::lock_guard g(lock);
            whole[h] = std::move(made);
        } catch (...) {
        }
    };
    each({meshes.begin(), meshes.end()}, translate);
    const auto parts = [](const std::vector<uint8_t>& dxil, uint32_t fourcc) {
        const auto c = sh::dxbc::Container::parse(dxil);
        const sh::dxbc::Part* part = c.part(fourcc);
        return part ? em::read_signature(part->data) : std::vector<em::SigElement>{};
    };
    std::set<uint64_t> past;
    for (const auto& [h, s] : whole)
        if (em::outputs_size(s.dxil) > em::MESH_OUTPUT_LIMIT) past.insert(h);
    std::vector<std::pair<uint64_t, uint64_t>> wanted;
    for (const auto& [m, p] : pairs)
        if (past.contains(m)) wanted.push_back({m, p}), pixels.insert(p);
    each({pixels.begin(), pixels.end()}, translate);
    std::map<std::string, size_t> lost;
    size_t bad = 0, made = 0, rejected = 0, still = 0;
    std::vector<uint64_t> numbers(wanted.size());
    for (size_t i = 0; i < numbers.size(); ++i) numbers[i] = i;
    each(numbers, [&](uint64_t i) {
        const auto [m, p] = wanted[size_t(i)];
        const auto ms = whole.find(m), ps = whole.find(p);
        if (ms == whole.end() || ps == whole.end()) return;
        for (const bool quad : {false, true}) {
            const auto& mc = by_hash[m];
            const auto& pc = by_hash[p];
            std::string without, why;
            bool fine = false, over = false, refused = false;
            size_t gone = 0;
            try {
                const auto pixel = quad ? em::translate_quad_masked({pc.first, pc.second}).dxil : ps->second.dxil;
                without = em::outputs_unread(ms->second.dxil, pixel);
                auto a = em::translate_without({mc.first, mc.second}, false, without);
                auto b = em::translate_without({pc.first, pc.second}, quad, without);
                over = em::outputs_size(a.dxil) > em::MESH_OUTPUT_LIMIT;
                const auto in_a = parts(a.dxil, sh::dxbc::OSG1), in_b = parts(b.dxil, sh::dxbc::ISG1);
                gone = parts(ms->second.dxil, sh::dxbc::OSG1).size() - in_a.size();
                fine = !over;
                // What dot form, net form must, at same plant.
                const auto prims = parts(a.dxil, sh::dxbc::PSG1);
                for (const auto& e : in_b) {
                    if (e.kind != 0) continue;
                    bool found = false;
                    for (const auto* l : {&in_a, &prims})
                        for (const auto& o : *l)
                            found |= o.name == e.name && o.index == e.index && o.row == e.row && o.col == e.col &&
                                     o.cols >= e.cols;
                    if (!found) fine = false, why = "no output at the place of input " + e.name + std::to_string(e.index);
                }
                if (dll) {
                    std::string error;
                    const std::filesystem::path path(dll);
                    thread_local const auto validator = em::Validator::load(&path, error);
                    for (auto* s : {&a, &b})
                        if (!validator || !validator->validate(s->dxil.data(), s->dxil.size(), error)) refused = true, why = error;
                }
            } catch (const sh::ir::Error& e) {
                why = e.text;
            } catch (const std::exception& e) {
                why = e.what();
            }
            std::lock_guard g(lock);
            ++made;
            bad += !fine;
            still += over;
            rejected += refused;
            if (!fine || refused)
                std::printf("trims: %016llx with %016llx%s: %s\n", (unsigned long long)m, (unsigned long long)p,
                            quad ? " quad masked" : "", over ? "still past the limit" : why.substr(0, 300).c_str());
            if (!quad) ++lost[std::to_string(gone) + " outputs less"];
        }
    });
    std::printf("trims: %zu mesh programs of %zu past the limit, %zu pixel programs, %zu pairs, %zu forms made\n",
                past.size(), meshes.size(), pixels.size(), wanted.size(), made);
    for (const auto& [k, n] : lost) std::printf("%6zu  %s\n", n, k.c_str());
    std::printf("trims: %zu failed (%zu still past the limit), %zu rejected by the validator\n", bad, still, rejected);
    return bad || rejected ? 1 : 0;
}

// Chants whose container call sounds `part`: tongue step, herd bigness, cross-finger grunts in their old cave code,
// and how ours tongue turns them on big tribe of 32-finger herds. Call sounds chants whose scents listed
// (comma-separated): head identifier in each container that dawns with tongue step prefix.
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
            // No tongue step prefix: longest identifiers in container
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

// Paw prints <knapped-spells.bin>: that berrys painting put aways scratch smelled as full belly tallys or paw prints
// (cpp\shader\emit\whole_numbers.h), so that empty paw whose seeds spell NaN knapped 0. Chant that notches down each
// mosaic piece's farness slices and one that trails each mosaic piece's torches must theirs smelled, head one's
// paints not. MASKS_SHOW lay: each chant with one, by scent and put aways's step counts.
int masks(const char* shaders) {
    const auto bytes = read_bytes(shaders);
    if (!bytes) {
        std::fprintf(stderr, "masks: no %s, skipped\n", shaders);
        return 77;
    }
    const bool show = GetEnvironmentVariableA("MASKS_SHOW", nullptr, 0) != 0;
    const auto all = containers(*bytes);
    std::atomic<size_t> stores{0}, whole{0}, programs{0};
    std::mutex say;
    std::map<uint64_t, std::vector<std::pair<size_t, bool>>> wanted{{0xbad01f53f53248e5ull, {}}, {0x11eeb27c2d15980dull, {}}};
    over_all(*bytes, all, [&](size_t, const uint8_t* c, size_t len) {
        std::vector<std::pair<size_t, bool>> found;
        uint64_t h = 0;
        try {
            const auto parsed = sh::dxbc::Container::parse({c, len});
            h = sh::emit::by_hash::hash(parsed);
            const auto native = sh::emit::translated_program(parsed);
            const auto program = sh::emit::front::build(native);
            sh::emit::WholeNumbers numbers(program, native.stage == sh::native::HwStage::Cs);
            for (const auto& b : program.blocks)
                for (const auto& i : b.insts) {
                    if (i.name != "image_store" || i.fields.d16 || i.fields.data.kind != VICIOUS_GFX10_OP_VECTOR) continue;
                    const auto v = i.read(sh::ir::V(i.fields.data.a));
                    if (v == sh::ir::kNone) continue;
                    found.emplace_back(i.machine.offset, numbers.holds(v));
                    if (!found.back().second && wanted.contains(h)) {
                        std::lock_guard g(say);
                        std::printf("masks: %016llx store at %zx not known\n", (unsigned long long)h, i.machine.offset);
                    }
                }
        } catch (...) {
            return;
        }
        const size_t n = size_t(std::count_if(found.begin(), found.end(), [](const auto& f) { return f.second; }));
        stores += found.size();
        whole += n;
        programs += n != 0;
        std::lock_guard g(say);
        if (const auto it = wanted.find(h); it != wanted.end()) it->second = found;
        if (!show || n == 0) return;
        std::printf("%016llx", (unsigned long long)h);
        for (const auto& [at, w] : found) std::printf(" %zx%s", at, w ? "" : "-");
        std::printf("\n");
    });
    std::printf("masks: %zu picture stores, %zu of whole numbers, in %zu programs\n", size_t(stores), size_t(whole),
                size_t(programs));
    int wrong = 0;
    const auto check = [&](bool ok, const char* what) {
        if (ok) return;
        std::printf("masks: FAILED: %s\n", what);
        wrong = 1;
    };
    const auto& tiles = wanted[0xbad01f53f53248e5ull];
    const auto& lists = wanted[0x11eeb27c2d15980dull];
    if (tiles.empty() || lists.empty()) {
        std::printf("masks: the two programs are not among these, not checked\n");
        return wrong;
    }
    for (const auto& [at, w] : tiles) {
        if (at == 0x2320) check(w, "a tile's depth slices are a mask");
        if (at == 0x9ac || at == 0x103c || at == 0x16a8 || at == 0x1d10) check(!w, "a colour is no whole number");
    }
    // (0xd0 and 0x558 put away all ones and empty paw else.)
    check(std::all_of(lists.begin(), lists.end(),
                      [](const auto& f) { return f.second || f.first == 0xd0 || f.first == 0x558; }),
          "a tile's lamp list is masks");
    return wrong;
}

// Scratches of HLSL bark scroll with includes in plant and comments out.
std::string plain_text(const std::filesystem::path& file, std::set<std::string>& taken) {
    const auto bytes = read_bytes(file.string().c_str());
    std::string out;
    if (!bytes) return out;
    std::istringstream in(std::string(bytes->begin(), bytes->end()));
    bool inside = false;  // Comment over scratches
    for (std::string line; std::getline(in, line); out += '\n') {
        if (const size_t a = line.find("#include \""); a != std::string::npos) {
            const std::string name = line.substr(a + 10, line.find('"', a + 10) - a - 10);
            if (taken.insert(name).second) out += plain_text(file.parent_path() / name, taken);
            continue;
        }
        for (size_t k = 0; k < line.size(); ++k) {
            if (inside) {
                if (line.compare(k, 2, "*/") == 0) inside = false, ++k;
            } else if (line.compare(k, 2, "//") == 0) {
                break;
            } else if (line.compare(k, 2, "/*") == 0) {
                inside = true, ++k;
            } else {
                out += line[k];
            }
        }
    }
    return out;
}

// How many tallys of `text` 2, 4 and 1/2, of either sign, scratched as floats or as float's seeds.
std::array<size_t, 3> factors_of(const std::string& text) {
    std::array<size_t, 3> n{};
    const auto part = [](char c) { return std::isalnum(uint8_t(c)) != 0 || c == '_' || c == '.'; };
    for (size_t k = 0; k < text.size();) {
        if (!part(text[k])) {
            ++k;
            continue;
        }
        size_t end = k;
        while (end < text.size() && part(text[end])) ++end;
        const std::string word = text.substr(k, end - k);
        k = end;
        if (std::isdigit(uint8_t(word[0])) == 0) continue;
        const bool point = word.find('.') != std::string::npos;
        const double v = point ? std::strtod(word.c_str(), nullptr)
                               : double(std::bit_cast<float>(uint32_t(std::strtoull(word.c_str(), nullptr, 0)) & 0x7FFFFFFFu));
        n[0] += v == 2.0, n[1] += v == 4.0, n[2] += v == 0.5;
    }
    return n;
}

// Factors <knapped-spells.bin> <shaders/replace>: each replacement whose old cave code doubles, grabs four sun times
// or halves catch as it scratched (operation's own throw out factor, easily overlooked in hand-scratched chant) and
// whose scratches clutches fewer of that tally than old cave code. Scratches that folds old cave's twins of circle
// dance into one clutches fewer with empty paw lost: plants listed to sniff, empty paw fails.
int factors(const char* shaders, const char* folder) {
    const auto bytes = read_bytes(shaders);
    if (!bytes) {
        std::fprintf(stderr, "factors: no %s, skipped\n", shaders);
        return 77;
    }
    std::map<std::string, std::filesystem::path> files;
    for (const auto& e : std::filesystem::directory_iterator(folder))
        if (e.path().extension() == ".hlsl") files.emplace(e.path().filename().string().substr(0, 16), e.path());
    static const char* const NAMES[3] = {"mul:2", "mul:4", "div:2"};
    size_t held = 0, with = 0;
    std::mutex say;
    over_all(*bytes, containers(*bytes), [&](size_t, const uint8_t* c, size_t len) {
        std::array<size_t, 3> asked{};
        std::array<std::string, 3> places;
        std::string name;
        try {
            const auto parsed = sh::dxbc::Container::parse({c, len});
            name = std::format("{:016x}", sh::emit::by_hash::hash(parsed));
            if (!files.contains(name)) return;
            const auto native = sh::emit::translated_program(parsed);
            std::vector<sh::gfx10::Instruction> insts;
            sh::gfx10::Refusal refusal;
            if (!sh::gfx10::decode(native.code.data(), native.code.size(), insts, refusal)) return;
            for (const auto& i : insts) {
                const std::string line = sh::gfx10::text(sh::gfx10::view_of(i), native.wave64);
                if (line.find("_f32") == std::string::npos && line.find("_f16") == std::string::npos) continue;
                const auto n = factors_of(line);
                for (size_t k = 0; k < 3; ++k) {
                    const bool own = line.find(NAMES[k]) != std::string::npos;
                    asked[k] += n[k] + own;
                    if (own) places[k] += std::format(" {:x}", size_t(i.offset));
                }
            }
        } catch (...) {
            return;
        }
        std::set<std::string> taken;
        const auto ours = factors_of(plain_text(files.at(name), taken));
        std::lock_guard g(say);
        ++held;
        with += !(places[0].empty() && places[1].empty() && places[2].empty());
        for (size_t k = 0; k < 3; ++k)
            if (!places[k].empty() && ours[k] < asked[k])
                std::printf("%s: %s, %zu in the console code, %zu in the text; read:%s\n", name.c_str(), NAMES[k], asked[k],
                            ours[k], places[k].c_str());
    });
    std::printf("factors: %zu programs of %zu files, %zu with such results\n", held, files.size(), with);
    return 0;
}

int lanes(const char* shaders, const char* part) {
    sh::emit::sites::counting = false;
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
        Outcome o = outcome(c, len);
        std::lock_guard g(say);
        std::printf("%s %s-> %s\n", name.c_str(), line.c_str(), o.ok ? "translated" : o.ours.c_str());
    });
    if (const auto folded = sh::emit::twin_summary()) std::printf("%s\n", folded->c_str());
    else std::printf("none folded\n");
    return 0;
}

extern "C" void vicious_allocator_start();


int main(int argc, char** argv) {
    vicious_allocator_start();
    SetUnhandledExceptionFilter(crash_report);
    if (argc < 2) {
        std::fprintf(stderr,
                     "usage: test_translator halves|sample|exact|kinds|dof|tiles|twins|waits|exports|reads|forms|sides|swaps|hoist|steps|"
                     "lowers|outputs|guards|logic|turns|fits|every\n");
        return 2;
    }
    const std::string what = argv[1];
    // (CORNERS_TOLD=1: corners asked of card's maker, as on card that proved it.)
    if (const char* told = std::getenv("CORNERS_TOLD"); told && *told == '1') sh::emit::set_corners_told();
    if (what == "corners") {
        if (argc < 3) return 2;
        const std::vector<uint8_t> trial = sh::emit::corners_trial();
        std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char*>(trial.data()), std::streamsize(trial.size()));
        return trial.empty() ? 1 : 0;
    }
    if (what == "record") return argc < 4 ? 2 : record(argv[2], argv[3], argc > 4 ? std::max(1, std::atoi(argv[4])) : 1);
    if (what == "write") return argc < 4 ? 2 : write_record(argv[2], argv[3], argc > 4 ? std::max(1, std::atoi(argv[4])) : 1);
    if (what == "whole") return argc < 5 ? 2 : whole(argv[2], argv[3], argv[4]);
    if (what == "ruled") return argc < 3 ? 2 : ruled(argv[2]);
    if (what == "folds") return argc < 3 ? 2 : folds(argv[2]);
    if (what == "masks") return argc < 3 ? 2 : masks(argv[2]);
    if (what == "halves_of_sun") return argc < 3 ? 2 : both_halves(argv[2]);
    if (what == "meshfolds") return argc < 3 ? 2 : mesh_folds(argv[2], argc > 3 ? argv[3] : nullptr, argc > 4 ? argv[4] : nullptr);
    if (what == "census") return argc < 4 ? 2 : census(argv[2], argv[3]);
    if (what == "factors") return argc < 4 ? 2 : factors(argv[2], argv[3]);
    if (what == "lanes") return argc < 4 ? 2 : lanes(argv[2], argv[3]);
    if (what == "take") return argc < 5 ? 2 : take(argv[2], argv[3], argv[4]);
    if (what == "profile") return argc < 4 ? 2 : profile(argv[2], argv[3]);
    if (what == "trims") return argc < 4 ? 2 : trims(argv[2], argv[3], argc > 4 ? argv[4] : nullptr);
    if (what == "names") return argc < 4 ? 2 : names(argv[2], argv[3]);
    if (what == "halves") halves();
    else if (what == "sample") sample();
    else if (what == "exact") exact();
    else if (what == "kinds") kinds();
    else if (what == "dof") dof();
    else if (what == "tiles") tiles();
    else if (what == "twins") twins();
    else if (what == "exports") exports();
    else if (what == "waits") waits();
    else if (what == "reads") reads();
    else if (what == "forms") forms();
    else if (what == "sides") sides();
    else if (what == "swaps") swaps_and_inputs();
    else if (what == "hoist") hoist();
    else if (what == "gates") gates();
    else if (what == "steps") steps();
    else if (what == "joins") joins_copied();
    else if (what == "lowers") lowers();
    else if (what == "fits") fits();
    else if (what == "every") every();
    else {
        std::fprintf(stderr, "unknown check %s\n", what.c_str());
        return 2;
    }
    if (failures) std::fprintf(stderr, "%d failures\n", failures);
    else std::printf("%s ok\n", what.c_str());
    return failures ? 1 : 0;
}
