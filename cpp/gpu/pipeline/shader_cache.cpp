// Translated shaders kept on disk (decision 0003): under the configured
// cache folder, keyed by the container's content, by the translator that
// translated it (the BLAKE3 of its sources and settings, build), and by the
// rules by hash that apply to the container's program (by_hash::rules_for),
// so a changed translator never serves an old translation, one that did not
// change keeps its translations through a rebuild, and a rule by hash
// edited, added or removed translates again only the programs it applies
// to. Entries go through the pipeline cache's content-addressed store
// (cpp\pipeline\cache.cpp), which writes them atomically; an entry that
// does not read back is translated again.
//
// The entry is our own encoding of HostShader: a field added to it must be
// added to encode and decode too (entries of older builds are ignored
// anyway).
//
// The key hashes the same text it always has (cache_key_text.inc, written
// at apply time), so the entries already on disk stay valid.
#include "gpu/pipeline/shared.h"

#include <algorithm>
#include <cstring>
#include <fstream>

#include "bridge/core.h"
#include "bridge/pipeline.h"
#include "shader/emit/by_hash.h"
#include "shader/emit/emit.h"
#include "shader/emit/env.h"
#include "shader/emit/f16native.h"
#include "shader/emit/interphigh.h"
#include "shader/emit/lower.h"
#include "shader/emit/shader.h"
#include "shader/emit/twin_form.h"
#include "shader/twin/twin.h"
#include "shader/ir/ir.h"
#include "shader/translator.h"

#include "vicious_blake3_names.h"
#include "blake3.h"

namespace vicious::gpu::pipeline {

namespace {

// The key text: CACHE_KEY_TEXT.
#include "cache_key_text.inc"

namespace sh = vicious::shader;
namespace emit = vicious::shader::emit;
namespace fs = std::filesystem;
using sh::native::HwStage;
using sh::resource::RootType;

constexpr const char* TARGET = "vicious_gpu::shader_cache";
// The pipeline cache's lines (vicious_pipeline::cache).
constexpr const char* CACHE_TARGET = "vicious_pipeline::cache";
// The package version the key hashes (cached translations stay valid while
// it stays).
constexpr std::string_view PACKAGE_VERSION = "0.1.0";
// The converter's version: version 1 did not distinguish translations made
// for 32-lane hosts.
constexpr uint32_t VERSION = 2;
// The key's bytes before the container: the build, the host wave mode, the
// diagnostics mark and the rules.
constexpr size_t KEYED = 32 + 1 + 1 + 32;

std::atomic<const fs::path*> root_{nullptr};
std::atomic<uint64_t> hits_{0};
std::atomic<uint64_t> misses_{0};

// ---- the entry encoding (VSH1) ----

constexpr uint8_t MAGIC[4] = {'V', 'S', 'H', '1'};
constexpr HwStage STAGES[8] = {HwStage::Ls, HwStage::Hs, HwStage::Es, HwStage::Gs,
                               HwStage::Vs, HwStage::Ps, HwStage::Ms, HwStage::Cs};

uint32_t root_code(RootType r, uint32_t other) {
    switch (r) {
        case RootType::Constants: return 0;
        case RootType::Descriptor: return 1;
        case RootType::Table: return 2;
        case RootType::ImmediateSampler: return 3;
        case RootType::ResourceHeap: return 4;
        case RootType::SamplerHeap: return 5;
        default: return 6 + other;
    }
}

void root_type(uint32_t code, RootType& r, uint32_t& other) {
    other = 0;
    switch (code) {
        case 0: r = RootType::Constants; return;
        case 1: r = RootType::Descriptor; return;
        case 2: r = RootType::Table; return;
        case 3: r = RootType::ImmediateSampler; return;
        case 4: r = RootType::ResourceHeap; return;
        case 5: r = RootType::SamplerHeap; return;
        default: r = RootType::Other, other = code - 6; return;
    }
}

uint32_t float_bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

float bits_float(uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

// ---- the key ----

// A switch's value as the key hashes its bytes (WTF-8: UTF-8, with
// an unpaired surrogate encoded as its own code point); nullopt unset.
std::optional<std::string> env_wtf8(std::string_view name) {
    const auto os = env_os(name);
    if (!os) return std::nullopt;
    const std::wstring& value = *os;
    std::string out;
    out.reserve(value.size());
    const auto put = [&](uint32_t c) {
        if (c < 0x80) {
            out += char(c);
        } else if (c < 0x800) {
            out += char(0xC0 | (c >> 6));
            out += char(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += char(0xE0 | (c >> 12));
            out += char(0x80 | ((c >> 6) & 0x3F));
            out += char(0x80 | (c & 0x3F));
        } else {
            out += char(0xF0 | (c >> 18));
            out += char(0x80 | ((c >> 12) & 0x3F));
            out += char(0x80 | ((c >> 6) & 0x3F));
            out += char(0x80 | (c & 0x3F));
        }
    };
    for (size_t i = 0; i < value.size(); ++i) {
        const uint32_t u = value[i];
        if (u >= 0xD800 && u < 0xDC00 && i + 1 < value.size() && value[i + 1] >= 0xDC00 && value[i + 1] < 0xE000) {
            put(0x10000 + ((u - 0xD800) << 10) + (uint32_t(value[i + 1]) - 0xDC00));
            ++i;
        } else {
            put(u);
        }
    }
    return out;
}

struct KeyHasher {
    blake3_hasher h;
    KeyHasher() { blake3_hasher_init(&h); }
    void update(const void* p, size_t n) { blake3_hasher_update(&h, p, n); }
    void update(std::string_view s) { update(s.data(), s.size()); }
    void le32(uint32_t v) {
        uint8_t b[4];
        for (int i = 0; i < 4; ++i) b[i] = uint8_t(v >> (8 * i));
        update(b, 4);
    }
    void le64(uint64_t v) {
        uint8_t b[8];
        for (int i = 0; i < 8; ++i) b[i] = uint8_t(v >> (8 * i));
        update(b, 8);
    }
    void byte(uint8_t v) { update(&v, 1); }
    std::array<uint8_t, 32> finalize() {
        std::array<uint8_t, 32> out{};
        blake3_hasher_finalize(&h, out.data(), out.size());
        return out;
    }
};

const std::array<uint8_t, 32>& build() {
    static const std::array<uint8_t, 32> key = [] {
        const uint32_t limit = emit::loop_limit();
        if (limit != emit::DEFAULT_LOOP_LIMIT) {
            logf(Level::Info, TARGET, "VICIOUS_SHADER_LOOP_LIMIT: translated loops stop sooner limit={}", limit);
        }
        KeyHasher hash;
        // The translator's sources (C++, keyed at its build), and the
        // module's source text (the encoding).
        const auto& sources = sh::sources_key();
        hash.update(sources.data(), sources.size());
        hash.le64(uint64_t(sizeof CACHE_KEY_TEXT));
        hash.update(CACHE_KEY_TEXT, sizeof CACHE_KEY_TEXT);
        hash.update(PACKAGE_VERSION);
        hash.le32(limit);
        // So are the view heap's null slot (it differs by host GPU) and the
        // null slot that ends the title's slots there (it follows from the
        // host's own regions, descriptor/host.cpp): a translation cached with
        // another clamp must not be served.
        vicious_gpu_descriptor_probe_view_limit();
        hash.le32(emit::view_heap_limit());
        hash.le32(emit::view_title_limit());
        // And whether the host runs waves of 32 (wave64 programs are made
        // for them then): known once the host is made, as it is now.
        hash.byte(emit::host_uses_wave32() ? 1 : 0);
        // And whether user-data rows add the zero dword (NVIDIA, known with
        // the host too).
        hash.byte(emit::nv_user_zero() ? 1 : 0);
        // So are the switches a translation reads: without them here a run
        // with a translator switch set is served the translations an
        // earlier run of the same executable cached with the switch unset.
        for (const std::string_view name : sh::SWITCHES) {
            hash.update(name);
            hash.update("=");
            if (const auto value = env_wtf8(name)) hash.update(*value);
            hash.byte(0);
        }
        // VICIOUS_F16_NATIVE only when it changes the DXIL (1): unset and
        // report emit the same translations, so they share a key (it is not
        // in SWITCHES).
        if (emit::f16native::f16_native_live()) {
            static constexpr char F16[] = "VICIOUS_F16_NATIVE=1";
            hash.update(F16, sizeof F16);
        }
        // VICIOUS_PIXEL_LANE_MASK (step 8.7r) only where it changes the DXIL:
        // on a card with waves wider than 32 lanes, while on.
        if (emit::host_pixel_waves_wider() && emit::pixel_lane_mask_on()) {
            static constexpr char LANES[] = "VICIOUS_PIXEL_LANE_MASK=1";
            hash.update(LANES, sizeof LANES);
        }
        // VICIOUS_DISCARD_DEDUP (step 8.7r) only while on: off is served the
        // translations made before it.
        if (emit::discard_dedup_on()) {
            static constexpr char DISCARDS[] = "VICIOUS_DISCARD_DEDUP=1";
            hash.update(DISCARDS, sizeof DISCARDS);
        }
        // VICIOUS_PLAIN_MUL_WIDE only while on, in the same way.
        if (emit::plain_mul_wide_on()) {
            static constexpr char PLAIN[] = "VICIOUS_PLAIN_MUL_WIDE=1";
            hash.update(PLAIN, sizeof PLAIN);
        }
        // VICIOUS_JOIN_READS only while on, in the same way.
        if (emit::join_reads_on()) {
            static constexpr char READS[] = "VICIOUS_JOIN_READS=1";
            hash.update(READS, sizeof READS);
        }
        // VICIOUS_MIRROR_SHARPEN only while on, in the same way.
        if (emit::mirror_sharpen_on()) {
            static constexpr char MIRROR[] = "VICIOUS_MIRROR_SHARPEN=1";
            hash.update(MIRROR, sizeof MIRROR);
        }
        // VICIOUS_WIDE_REFLECTIONS only while on, in the same way.
        if (emit::wide_reflections_on()) {
            static constexpr char WIDE[] = "VICIOUS_WIDE_REFLECTIONS=1";
            hash.update(WIDE, sizeof WIDE);
        }
        // VICIOUS_SLOT_IN_STEP only while on, in the same way.
        if (emit::slot_in_step_on()) {
            static constexpr char STEP[] = "VICIOUS_SLOT_IN_STEP=1";
            hash.update(STEP, sizeof STEP);
        }
        // And which clean-up passes ran over the translated code.
        hash.le32(emit::shader_opt());
        return hash.finalize();
    }();
    return key;
}

// ---- the translation ----

// The translator's translation of the container, as it crossed into the
// layer before (in the entry encoding, read back); false with `error` set:
// a translation error's text, a broken invariant as "translator panic:
// <what>".
bool translate(std::span<const uint8_t> container, bool quad_masked, HostShader& out, std::string& error) {
    HostShader shader;
    try {
        shader = quad_masked ? emit::translate_quad_masked(container) : emit::translate(container);
    } catch (const sh::ir::Error& e) {
        error = emit::error_text(e);
        return false;
    } catch (const sh::ir::Panic& p) {
        error = std::string("translator panic: ") + std::string(p.text);
        return false;
    } catch (const std::exception& e) {
        error = std::string("translator panic: ") + e.what();
        return false;
    }
    auto read = shader_cache_decode(shader_cache_encode(shader));
    if (!read) {
        error = "translator: a translation that does not decode";
        return false;
    }
    out = std::move(*read);
    return true;
}

bool differs_by_diagnostics(std::span<const uint8_t> container) {
    try {
        return emit::differs_by_diagnostics(container);
    } catch (...) {
        return false;
    }
}

std::array<uint8_t, 32> rules_for(std::span<const uint8_t> container) {
    try {
        return emit::by_hash::rules_for(container);
    } catch (...) {
        return {};
    }
}

// ---- the report lines ----

// A tally's line: when it changed since the last, or at exit.
void report_line(std::mutex& lock, std::optional<std::string>& last, std::optional<std::string> line, bool exit) {
    if (!line) return;
    std::lock_guard g(lock);
    if (exit) {
        logf(Level::Info, TARGET, "{} (at exit)", *line);
    } else if (last != line) {
        logf(Level::Info, TARGET, "{}", *line);
    }
    last = std::move(line);
}

// The interp tally's line: when it changed since the last, or at exit.
void interp_report_line(bool exit) {
    static std::mutex lock;
    static std::optional<std::string> last;
    report_line(lock, last, emit::interphigh::summary(), exit);
}

// VICIOUS_INTERP_HIGH_HALF (report or 1): the translation tally
// (interphigh::summary) every 20 s while it changes, and at exit. Started at
// the first translation asked for, once; off: nothing (an unknown value said
// once).
void interp_report_start() {
    static std::atomic<bool> started{false};
    if (started.load(std::memory_order_relaxed) || started.exchange(true, std::memory_order_relaxed)) return;
    using emit::interphigh::InterpHigh;
    const auto& [mode, unknown] = emit::interphigh::interp_high_half_setting();
    if (unknown && !unknown->empty()) {
        logf(Level::Warn, TARGET, "VICIOUS_INTERP_HIGH_HALF: not report, 1 or 0; off value={}", debug_str(*unknown));
    }
    if (mode == InterpHigh::Off) return;
    logf(Level::Info, TARGET,
         "interp high half (VICIOUS_INTERP_HIGH_HALF={}): f16 pixel interpolations counted at translation{}; a line "
         "every 20 s while it changes, and at exit",
         emit::interphigh::name(mode), mode == InterpHigh::Live ? " and written into the half op_sel[3] names" : "");
    on_exit([] { interp_report_line(true); });
    std::string error;
    const bool spawned = spawn(
        "vicious-interp-report",
        [] {
            for (;;) {
                precise_sleep(20'000'000'000ull);
                interp_report_line(false);
            }
        },
        &error);
    if (!spawned) {
        logf(Level::Warn, TARGET, "interp high half: the report thread was not started (line at exit only) error={}",
             error);
    }
}

// The f16 tally's line: when it changed since the last, or at exit.
void f16_report_line(bool exit) {
    static std::mutex lock;
    static std::optional<std::string> last;
    report_line(lock, last, emit::f16native::summary(), exit);
}

// VICIOUS_F16_NATIVE (report or 1): the narrowing tally (f16native::summary)
// every 20 s while it changes, and at exit. Started at the first translation
// asked for, once; off: nothing (an unknown value said once). Counts only
// programs translated in this process: with report the cache key is the one
// of the switch unset, so a warm cache translates (and counts) nothing; the
// full count is `vicious translate` over the pipeline cache's shaders.
void f16_report_start() {
    static std::atomic<bool> started{false};
    if (started.load(std::memory_order_relaxed) || started.exchange(true, std::memory_order_relaxed)) return;
    using emit::f16native::F16Native;
    const auto& [mode, unknown] = emit::f16native::f16_native_setting();
    if (unknown && !unknown->empty()) {
        logf(Level::Warn, TARGET, "VICIOUS_F16_NATIVE: not report, 1 or 0; off value={}", debug_str(*unknown));
    }
    if (mode == F16Native::Off) return;
    logf(Level::Info, TARGET,
         "f16 narrowing (VICIOUS_F16_NATIVE={}): 16-bit float narrowings counted at translation{}; a line every 20 s "
         "while it changes, and at exit (programs served from the shader cache are not counted)",
         emit::f16native::name(mode),
         mode == F16Native::Live ? ", emitted in the short exact form" : ", output unchanged");
    on_exit([] { f16_report_line(true); });
    std::string error;
    const bool spawned = spawn(
        "vicious-f16-report",
        [] {
            for (;;) {
                precise_sleep(20'000'000'000ull);
                f16_report_line(false);
            }
        },
        &error);
    if (!spawned) {
        logf(Level::Warn, TARGET, "f16 narrowing: the report thread was not started (line at exit only) error={}",
             error);
    }
}

// The translator's picture fixes (emit::picture_switch): a line each, what
// it does and whether it is on, at the first translation asked for, once.
void picture_switches_start() {
    static std::atomic<bool> started{false};
    if (started.load(std::memory_order_relaxed) || started.exchange(true, std::memory_order_relaxed)) return;
    for (size_t i = 0; i < emit::PICTURE_SWITCHES; ++i) {
        const emit::PictureSwitch s = emit::picture_switch(i);
        logf(Level::Info, TARGET, "{} ({}) on={}", s.what, s.name, s.on);
    }
    // The wave64 folding's switches (emit::twin_wanted): which programs it
    // takes, and the two lists as set.
    const emit::TwinSetting t = emit::twin_setting();
    const char* programs = "every shadow-mask and shadow-ray program and the hair tile classification";
    if (t.mode == "0")
        programs = "none";
    else if (t.mode == "1")
        programs = t.only ? "those of the only list, but those of the skip list"
                          : "every one, but those of the skip list";
    else if (t.only)
        programs = "those of the only list";
    logf(Level::Info, TARGET,
         "on 32-lane cards, console wave64 compute programs that need all 64 lanes run as one host wave each, two "
         "console lanes per host lane (VICIOUS_WAVE_FOLDED) mode={} programs={}",
         t.mode, programs);
    logf(Level::Info, TARGET,
         "wave64 folding: the programs folded by name, in place of the shadow-mask and shadow-ray programs "
         "(VICIOUS_WAVE_FOLDED_ONLY) list={}",
         t.only ? debug_str(*t.only) : std::string("unset"));
    logf(Level::Info, TARGET,
         "wave64 folding: the programs left out under VICIOUS_WAVE_FOLDED=1 (VICIOUS_WAVE_FOLDED_SKIP) list={}",
         t.skip ? debug_str(*t.skip) : std::string("unset: lightAtlas"));
    logf(Level::Info, TARGET,
         "wave64 folding: programs that would otherwise split the console wave between two host waves (half-tile "
         "results) are folded, but those of the skip list (VICIOUS_WAVE_FOLDED_SPLIT) on={}",
         t.mode != "0" && t.split);
    logf(Level::Info, TARGET,
         "wave64 folding: programs no other form translates are folded, those left out by default too, rather "
         "than their draws dropped (VICIOUS_WAVE_FOLDED_LAST) on={}",
         t.mode != "0" && t.last);
    logf(Level::Info, TARGET,
         "wave64 folding: a program's M0-relative register moves are folded too, each half indexing its own "
         "registers (VICIOUS_WAVE_FOLDED_RELATIVE) on={}",
         t.mode != "0" && sh::twin::relative_moves_on());
}

// The wave64 folding line: when it changed since the last, or at exit.
void twin_report_line(bool exit) {
    static std::mutex lock;
    static std::optional<std::string> last;
    report_line(lock, last, emit::twin_summary(), exit);
}

// The wave64 folding tally (emit::twin_summary): how many programs that
// reached the folded form took it, how many were refused and the first
// refusal; a line when that changes (checked every 20 s) and at exit, none
// before a program reached it. Started at the first translation asked for,
// once, on hosts of 32-lane waves while VICIOUS_WAVE_FOLDED is not 0.
// Counts only programs translated in this process: a warm shader cache
// translates (and counts) nothing.
void twin_report_start() {
    static std::atomic<bool> started{false};
    if (started.load(std::memory_order_relaxed) || started.exchange(true, std::memory_order_relaxed)) return;
    if (emit::twin_setting().mode == "0" || !emit::host_uses_wave32()) return;
    on_exit([] { twin_report_line(true); });
    std::string error;
    const bool spawned = spawn(
        "vicious-fold-report",
        [] {
            for (;;) {
                precise_sleep(20'000'000'000ull);
                twin_report_line(false);
            }
        },
        &error);
    if (!spawned) {
        logf(Level::Warn, TARGET, "wave64 folding: the report thread was not started (line at exit only) error={}",
             error);
    }
}

// The vignette line: when it changed since the last, or at exit.
void vignette_report_line(bool exit) {
    static std::mutex lock;
    static std::optional<std::string> last;
    report_line(lock, last, emit::by_hash::no_vignette_summary(), exit);
}

// VICIOUS_NO_VIGNETTE=1: which listed composite programs were matched and
// patched this run, and how many listed ones were never seen
// (by_hash::no_vignette_summary): a line when that changes (checked every
// 20 s) and at exit. Started at the first translation asked for, once; off:
// nothing.
void vignette_report_start() {
    static std::atomic<bool> started{false};
    if (started.load(std::memory_order_relaxed) || started.exchange(true, std::memory_order_relaxed)) return;
    if (!emit::by_hash::no_vignette()) return;
    log(Level::Info, TARGET,
        "no vignette (VICIOUS_NO_VIGNETTE=1): the composite pass's edge darkening is left out of 12 listed programs; "
        "a line when the matched set changes, and at exit");
    on_exit([] { vignette_report_line(true); });
    std::string error;
    const bool spawned = spawn(
        "vicious-vignette-report",
        [] {
            for (;;) {
                precise_sleep(20'000'000'000ull);
                vignette_report_line(false);
            }
        },
        &error);
    if (!spawned) {
        logf(Level::Warn, TARGET, "no vignette: the report thread was not started (line at exit only) error={}",
             error);
    }
}

// ---- the cache ----

std::optional<std::vector<uint8_t>> read_file(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return std::nullopt;
    f.seekg(0, std::ios::end);
    const auto size = f.tellg();
    if (size < 0) return std::nullopt;
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    if (!bytes.empty() && !f.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()))) {
        return std::nullopt;
    }
    return bytes;
}

// The cache entry of `input` (the KEYED bytes, then the container): its
// path, made first by translating the container if it is not there (`ran`
// set then). False with the error's text, its causes after it.
// `packed`: the entry from the packed shaders (shader_pack.cpp) when the
// folder has none and the pack has it.
bool get_or_convert(const fs::path& root, std::string_view id, std::span<const uint8_t> input, bool quad_masked,
                    bool& ran, fs::path& path, std::span<const uint8_t>& packed, std::string& error) {
    uint8_t key[32];
    char hex[64];
    bool found = false;
    {
        VICIOUS_GPU_ZONE("cache: look up");
        vicious_pipeline_cache_key(reinterpret_cast<const uint8_t*>(id.data()), id.size(), VERSION, input.data(),
                                   input.size(), key);
        vicious_pipeline_hex(key, hex);
        path = root / std::string(hex, 2) / std::string(hex + 2, 62);
        sweep_note_shader(std::string_view(hex, 64));
        std::error_code ec;
        found = fs::is_regular_file(path, ec);
        if (!found) {
            packed = shader_pack_find(root, key);
            found = !packed.empty();
        }
    }
    if (found) {
        logf(Level::Trace, CACHE_TARGET, "cache: hit converter={} key={}", debug_str(id), std::string_view(hex, 64));
        return true;
    }
    ran = true;
    HostShader shader;
    std::string why;
    if (!translate(input.subspan(KEYED), quad_masked, shader, why)) {
        error = std::format("converter {} v{}: {}", id, VERSION, why);
        return false;
    }
    std::vector<uint8_t> output;
    {
        VICIOUS_GPU_ZONE("shader cache: encode");
        output = shader_cache_encode(shader);
    }
    VICIOUS_GPU_ZONE("cache: write");
    const std::wstring& wide = path.native();
    const uint32_t code = vicious_pipeline_publish(reinterpret_cast<const uint16_t*>(wide.data()), wide.size(),
                                                   output.data(), output.size());
    if (code != 0) {
        error = std::format("writing {}: {}", display(path), os_error_text(code));
        return false;
    }
    return true;
}

// diagnostics: whether this build's translation of the container is one a
// build without the diagnostics feature does not make
// (emit::differs_by_diagnostics). Only those entries are kept apart: every
// other translation is the same in both builds, which share them. rules:
// the digest of the rules by hash that apply to the container's program
// (by_hash::rules_for).
bool cached(const fs::path& root, std::string_view id, const std::array<uint8_t, 32>& build, bool wave32,
            bool diagnostics, const std::array<uint8_t, 32>& rules, std::span<const uint8_t> container,
            bool quad_masked, HostShader& out, std::string& error) {
    std::vector<uint8_t> input;
    input.reserve(KEYED + container.size());
    input.insert(input.end(), build.begin(), build.end());
    input.push_back(wave32 ? 1 : 0);
    input.push_back(diagnostics ? 1 : 0);
    input.insert(input.end(), rules.begin(), rules.end());
    input.insert(input.end(), container.begin(), container.end());
    bool ran = false;
    for (int attempt = 0; attempt < 2; ++attempt) {
        fs::path path;
        std::span<const uint8_t> packed;
        if (!get_or_convert(root, id, input, quad_masked, ran, path, packed, error)) return false;
        std::optional<HostShader> read;
        {
            VICIOUS_GPU_ZONE("shader cache: read");
            if (!packed.empty())
                read = shader_cache_decode(packed);
            else if (const auto bytes = read_file(path))
                read = shader_cache_decode(*bytes);
        }
        // An unreadable packed entry: translated into the folder the next time.
        if (!read && !packed.empty()) {
            logf(Level::Debug, TARGET, "shader cache: packed entry unreadable, translated again");
            misses_.fetch_add(1, std::memory_order_relaxed);
            return translate(container, quad_masked, out, error);
        }
        if (read) {
            const char* what;
            if (ran) {
                misses_.fetch_add(1, std::memory_order_relaxed);
                what = "translated and cached";
            } else {
                hits_.fetch_add(1, std::memory_order_relaxed);
                what = "from the cache";
            }
            logf(Level::Trace, TARGET, "shader cache: {} path={}", what, display(path));
            out = std::move(*read);
            return true;
        }
        logf(Level::Debug, TARGET, "shader cache: entry unreadable, translated again path={}", display(path));
        std::error_code ec;
        fs::remove(path, ec);
    }
    misses_.fetch_add(1, std::memory_order_relaxed);
    return translate(container, quad_masked, out, error);
}

bool translation(std::span<const uint8_t> container, std::string_view id, bool quad_masked, HostShader& out,
                 std::string& error) {
    interp_report_start();
    vignette_report_start();
    f16_report_start();
    picture_switches_start();
    twin_report_start();
    const fs::path* root = root_.load(std::memory_order_acquire);
    if (!root) return translate(container, quad_masked, out, error);
    const auto& key = build();
    const bool wave32 = emit::host_uses_wave32();
    const bool diagnostics = differs_by_diagnostics(container);
    const auto rules = rules_for(container);
    return cached(*root, id, key, wave32, diagnostics, rules, container, quad_masked, out, error);
}

// The cache's folder: outside the source tree (core's guard) and made; false
// with why in `error`.
bool open_folder(const fs::path& dir, std::string& error) {
    const std::u8string text = dir.u8string();
    const char* bytes = reinterpret_cast<const char*>(text.data());
    char why[1024];
    size_t why_len = 0;
    if (vicious_core_outside_repo(bytes, text.size(), why, sizeof why, &why_len) != 1) {
        error.assign(why, why_len);
        return false;
    }
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) {
        error = "creating " + std::string(bytes, text.size());
        return false;
    }
    return true;
}

}  // namespace

void shader_cache_use_shader_cache(const std::filesystem::path& dir) {
    std::string error;
    if (!open_folder(dir, error)) {
        logf(Level::Warn, TARGET, "shader cache: cannot be opened, every shader is translated afresh error={}", error);
        return;
    }
    auto* root = new fs::path(dir);
    const fs::path* none = nullptr;
    if (!root_.compare_exchange_strong(none, root, std::memory_order_acq_rel)) delete root;
}

const std::filesystem::path* shader_cache_root() { return root_.load(std::memory_order_acquire); }

std::pair<uint64_t, uint64_t> shader_cache_counts() {
    return {hits_.load(std::memory_order_relaxed), misses_.load(std::memory_order_relaxed)};
}

const std::array<uint8_t, 32>& shader_cache_translator() { return build(); }

std::string shader_cache_translator_update() {
    KeyHasher hash;
    const auto& sources = sh::sources_key();
    hash.update(sources.data(), sources.size());
    hash.le64(uint64_t(sizeof CACHE_KEY_TEXT));
    hash.update(CACHE_KEY_TEXT, sizeof CACHE_KEY_TEXT);
    hash.update(PACKAGE_VERSION);
    static constexpr char DIGITS[] = "0123456789abcdef";
    std::string out;
    for (const uint8_t b : hash.finalize()) {
        out.push_back(DIGITS[b >> 4]);
        out.push_back(DIGITS[b & 15]);
    }
    return out;
}

bool shader_cache_host_shader(std::span<const uint8_t> container, HostShader& out, std::string& error) {
    return translation(container, "shader.dxil", false, out, error);
}

bool shader_cache_host_shader_quad_masked(std::span<const uint8_t> container, HostShader& out, std::string& error) {
    return translation(container, "shader-quad-mask.dxil", true, out, error);
}

std::vector<uint8_t> shader_cache_encode(const HostShader& s, bool with_code) {
    std::vector<uint8_t> out(MAGIC, MAGIC + 4);
    const auto word = [&](uint32_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i)));
    };
    const auto at = std::find(std::begin(STAGES), std::end(STAGES), s.stage);
    word(at == std::end(STAGES) ? 0 : uint32_t(at - std::begin(STAGES)));
    word(with_code ? uint32_t(s.dxil.size()) : 0);
    if (with_code) out.insert(out.end(), s.dxil.begin(), s.dxil.end());
    word(uint32_t(s.user_data.size()));
    for (const auto& u : s.user_data) {
        word(u.index);
        word(u.slot);
        word(root_code(u.root, u.other));
        word(u.dword);
    }
    word(uint32_t(s.samplers.size()));
    for (const auto& w : s.samplers) {
        for (const uint32_t v : w) word(v);
    }
    word(uint32_t(s.static_samplers.size()));
    for (const auto& t : s.static_samplers) {
        word(t.filter);
        word(t.address[0]);
        word(t.address[1]);
        word(t.address[2]);
        word(float_bits(t.mip_lod_bias));
        word(t.max_anisotropy);
        word(t.comparison);
        word(t.border);
        word(float_bits(t.min_lod));
        word(float_bits(t.max_lod));
    }
    for (const auto* slots : {&s.root_cbvs, &s.root_srvs, &s.root_uavs}) {
        word(uint32_t(slots->size()));
        out.insert(out.end(), slots->begin(), slots->end());
    }
    word(uint32_t(s.root_indexed_views.size()));
    for (const auto& v : s.root_indexed_views) {
        word(v.table_slot);
        word(v.constant_slot);
        word(v.constant_dword);
        word(v.byte_offset);
        word(v.shift);
    }
    word(uint32_t(s.half_views.size()));
    for (const auto& [slot, dword] : s.half_views) {
        word(slot);
        word(dword);
    }
    word(s.half_accesses);
    word(s.lds_meetings[0]);
    word(s.lds_meetings[1]);
    word(uint32_t(s.constant_reads.size()));
    for (const auto& [slot, dword, end, computed] : s.constant_reads) {
        word(slot);
        word(dword);
        word(end);
        word(computed);
    }
    word(uint32_t(s.slot_views.size()));
    for (const auto& [slot, entry] : s.slot_views) {
        word(slot);
        word(entry);
    }
    return out;
}

std::optional<HostShader> shader_cache_decode(std::span<const uint8_t> b) {
    size_t at = 0;
    bool ok = true;
    const auto take = [&](size_t n) -> std::span<const uint8_t> {
        if (!ok || b.size() - at < n) {
            ok = false;
            return {};
        }
        const auto s = b.subspan(at, n);
        at += n;
        return s;
    };
    const auto word = [&]() -> uint32_t {
        const auto s = take(4);
        return ok ? uint32_t(s[0]) | uint32_t(s[1]) << 8 | uint32_t(s[2]) << 16 | uint32_t(s[3]) << 24 : 0;
    };
    const auto byte = [&]() -> uint8_t {
        const uint32_t v = word();
        if (v > 255) ok = false;
        return uint8_t(v);
    };
    const auto list = [&]() -> std::vector<uint8_t> {
        const auto s = take(word());
        return ok ? std::vector<uint8_t>(s.begin(), s.end()) : std::vector<uint8_t>();
    };
    const auto m = take(4);
    if (!ok || std::memcmp(m.data(), MAGIC, 4) != 0) return std::nullopt;
    HostShader s;
    const uint32_t stage = word();
    if (!ok || stage >= 8) return std::nullopt;
    s.stage = STAGES[stage];
    s.dxil = list();
    for (uint32_t n = word(); ok && n > 0; --n) {
        emit::UserData u;
        u.index = word();
        u.slot = byte();
        root_type(word(), u.root, u.other);
        u.dword = word();
        s.user_data.push_back(u);
    }
    for (uint32_t n = word(); ok && n > 0; --n) {
        std::array<uint32_t, 4> w{};
        for (auto& v : w) v = word();
        s.samplers.push_back(w);
    }
    for (uint32_t n = word(); ok && n > 0; --n) {
        emit::StaticSampler t;
        t.filter = word();
        t.address[0] = word();
        t.address[1] = word();
        t.address[2] = word();
        t.mip_lod_bias = bits_float(word());
        t.max_anisotropy = word();
        t.comparison = word();
        t.border = word();
        t.min_lod = bits_float(word());
        t.max_lod = bits_float(word());
        s.static_samplers.push_back(t);
    }
    s.root_cbvs = list();
    s.root_srvs = list();
    s.root_uavs = list();
    for (uint32_t n = word(); ok && n > 0; --n) {
        sh::resource::RootIndexedView v;
        v.table_slot = byte();
        v.constant_slot = byte();
        v.constant_dword = word();
        v.byte_offset = word();
        v.shift = byte();
        if (v.shift >= 32) ok = false;
        s.root_indexed_views.push_back(v);
    }
    for (uint32_t n = word(); ok && n > 0; --n) {
        const uint8_t slot = byte();
        const uint32_t dword = word();
        s.half_views.emplace_back(slot, dword);
    }
    s.half_accesses = word();
    s.lds_meetings[0] = word();
    s.lds_meetings[1] = word();
    for (uint32_t n = word(); ok && n > 0; --n) {
        const uint8_t slot = byte();
        const uint32_t dword = word();
        const uint32_t end = word();
        const uint32_t computed = word();
        s.constant_reads.emplace_back(slot, dword, end, computed);
    }
    for (uint32_t n = word(); ok && n > 0; --n) {
        const uint8_t slot = byte();
        const uint32_t entry = word();
        s.slot_views.emplace_back(slot, entry);
    }
    if (!ok || at != b.size()) return std::nullopt;
    return s;
}

namespace {

template <class T>
std::span<const T> rows(const T* p, size_t n) {
    return p && n ? std::span<const T>(p, n) : std::span<const T>();
}

}  // namespace

}  // namespace vicious::gpu::pipeline

using namespace vicious::gpu::pipeline;

extern "C" {

void vicious_gpu_shader_cache_use(const uint16_t* dir, size_t len) {
    const std::wstring wide = dir ? std::wstring(reinterpret_cast<const wchar_t*>(dir), len) : std::wstring();
    shader_cache_use_shader_cache(std::filesystem::path(wide));
}

void vicious_gpu_shader_cache_counts(uint64_t out[2]) {
    const auto [hits, misses] = shader_cache_counts();
    out[0] = hits;
    out[1] = misses;
}

}  // extern "C"
