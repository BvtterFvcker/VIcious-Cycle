// Translated shaders kept on disk (decision 0003): under the configured
// cache folder, keyed by the container's content, by the translator that
// translated it (the BLAKE3 of its sources and settings, build), and by the
// rules by hash that apply to the container's program (by_hash::rules_for),
// so a changed translator never serves an old translation, one that did not
// change keeps its translations through a rebuild, and a rule by hash
// edited, added or removed translates again only the programs it applies
// to. Translations that come out the same after a change of the translator
// are carried over (below). Entries go through the pipeline cache's content-addressed store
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

#include "core/paths.h"
#include "bridge/pipeline.h"
#include "shader/edge.h"
#include "shader/emit/by_hash.h"
#include "shader/emit/emit.h"
#include "shader/emit/env.h"
#include "shader/emit/lower.h"
#include "shader/emit/shader.h"
#include "shader/emit/twin_form.h"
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

// The key of the build whose translator's sources have the digest `sources`,
// on this host with this run's switches.
std::array<uint8_t, 32> build_of(const std::array<uint8_t, 32>& sources) {
    KeyHasher hash;
    // The translator's sources (C++, keyed at its build), and the
    // module's source text (the encoding).
    hash.update(sources.data(), sources.size());
    hash.le64(uint64_t(sizeof CACHE_KEY_TEXT));
    hash.update(CACHE_KEY_TEXT, sizeof CACHE_KEY_TEXT);
    hash.update(PACKAGE_VERSION);
    // The view heap's null slot too (it differs by host GPU) and the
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
    // And the forms AMD's compiler takes (VICIOUS_AMD_FORMS), only while on.
    if (emit::amd_forms()) {
        static constexpr char AMD[] = "VICIOUS_AMD_FORMS=2";
        hash.update(AMD, sizeof AMD);
        hash.byte(emit::host_takes_wave32() ? 1 : 0);
    }
    // And what a cut out pixel's lane does, where it does not ask its quad.
    if (const auto kills = emit::kills(); kills != emit::Kills::Ask) {
        static constexpr char KILLS[] = "VICIOUS_KILLS=1";
        hash.update(KILLS, sizeof KILLS);
        hash.byte(uint8_t(kills));
    }
    if (const std::string& leave = emit::kills_leave(); !leave.empty()) {
        static constexpr char LEAVE[] = "VICIOUS_KILLS_LEAVE=";
        hash.update(LEAVE, sizeof LEAVE);
        hash.update(leave);
        hash.byte(0);
    }
    // And whether meeting places in loops are copied (VICIOUS_COPY_JOINS), only while on.
    if (emit::copy_joins_on()) {
        static constexpr char JOINS[] = "VICIOUS_COPY_JOINS=1";
        hash.update(JOINS, sizeof JOINS);
    }
    // And that the card picks its wave size itself, only where it does.
    if (emit::host_picks_wave_size()) {
        static constexpr char PICKS[] = "WAVE_SIZE_SAID=1";
        hash.update(PICKS, sizeof PICKS);
    }
    // And the card's own 16-bit operations (VICIOUS_F16_CARD), only while on.
    if (emit::f16_card()) {
        static constexpr char HALVES[] = "VICIOUS_F16_CARD=1";
        hash.update(HALVES, sizeof HALVES);
    }
    // And lists that hold shifts beside nests, just as on.
    if (emit::shifts_in_lists()) {
        static constexpr char SHIFTS[] = "VICIOUS_SHIFTS_IN_LISTS=1";
        hash.update(SHIFTS, sizeof SHIFTS);
    }
    // Steps that shape each other tongue, just where one is asleep.
    for (const char* const step : {"VICIOUS_STEP_I2", "VICIOUS_STEP_I3", "VICIOUS_STEP_I6", "VICIOUS_STEP_I7", "VICIOUS_STEP_I8", "VICIOUS_STEP_I8B", "VICIOUS_STEP_I9", "VICIOUS_STEP_I13"})
        if (!emit::switch_on(step)) {
            hash.update(std::string_view(step));
            hash.byte(0);
        }
    // Steps that sleep till asked, just where one is awake.
    for (const char* const step : {"VICIOUS_STEP_J7", "VICIOUS_STEP_J8"})
        if (emit::switch_set(step)) {
            hash.update(std::string_view(step));
            hash.byte(1);
        }
    // So levers other tongue sniffs: without them this rock gallop with tongue turner lever lay served other tongues
    // earlier gallop of same executable cached with lever unset.
    for (const std::string_view name : sh::SWITCHES) {
        hash.update(name);
        hash.update("=");
        if (const auto value = env_wtf8(name)) hash.update(*value);
        hash.byte(0);
    }
    return hash.finalize();
}

const std::array<uint8_t, 32>& build() {
    static const std::array<uint8_t, 32> key = build_of(sh::sources_key());
    return key;
}

// ---- the translation ----

// The translator's translation of the container, as it crossed into the
// layer before (in the entry encoding, read back); false with `error` set:
// a translation error's text, a broken invariant as "translator panic:
// <what>".
bool translate(std::span<const uint8_t> container, bool quad_masked, const std::string& without, HostShader& out,
               std::string& error) {
    HostShader shader;
    try {
        shader = !without.empty() ? emit::translate_without(container, quad_masked, without)
                 : quad_masked ? emit::translate_quad_masked(container) : emit::translate(container);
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
// once, on hosts of 32-lane waves.
// Counts only programs translated in this process: a warm shader cache
// translates (and counts) nothing.
void twin_report_start() {
    static std::atomic<bool> started{false};
    if (started.load(std::memory_order_relaxed) || started.exchange(true, std::memory_order_relaxed)) return;
    if (!emit::host_uses_wave32()) return;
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

// ---- translations carried over ----
//
// A change of the translator gives every entry another name, though most
// translations come out the same to the byte. The table lists those that do
// (hashes alone): on a miss the entry the build before (CARRIED_FROM) left in
// the folder is taken as this build's, if the table has its mark, and the
// translation is saved. The mark is a hash of the host's settings, all that
// names the entry but the translator, and the entry's own bytes: another
// host, another rule or a damaged entry is not in the table.
//
// The table is made by a Prepare of the diagnostics build with
// VICIOUS_CARRY_FROM set to the sources key of the build before, whose
// entries are still in the folder: each translation it makes is compared with
// that build's, and carried_table.inc is written beside the entries at its end.

#include "gpu/pipeline/carried_table.inc"

std::atomic<uint64_t> carried_{0};

fs::path entry_path(const fs::path& root, std::string_view id, std::span<const uint8_t> input, uint8_t (&key)[32],
                    char (&hex)[64]) {
    vicious_pipeline_cache_key(reinterpret_cast<const uint8_t*>(id.data()), id.size(), VERSION, input.data(),
                               input.size(), key);
    vicious_pipeline_hex(key, hex);
    return root / std::string(hex, 2) / std::string(hex + 2, 62);
}

uint64_t carried_mark(std::string_view id, std::span<const uint8_t> input, std::span<const uint8_t> entry) {
    static const std::array<uint8_t, 32> host = build_of({});
    KeyHasher hash;
    hash.update(host.data(), host.size());
    hash.le64(id.size());
    hash.update(id);
    hash.le64(input.size() - 32);
    hash.update(input.data() + 32, input.size() - 32);
    hash.update(entry.data(), entry.size());
    uint64_t mark;
    std::memcpy(&mark, hash.finalize().data(), sizeof mark);
    return mark;
}

// What the build whose sources key is `from` left for `input`.
std::optional<std::vector<uint8_t>> entry_of(const std::string_view from, const fs::path& root, std::string_view id,
                                             std::span<const uint8_t> input) {
    static const std::optional<std::array<uint8_t, 32>> before = [&]() -> std::optional<std::array<uint8_t, 32>> {
        const auto sources = sh::sources_key_of(from);
        if (!sources || *sources == sh::sources_key()) return std::nullopt;
        return build_of(*sources);
    }();
    if (!before) return std::nullopt;
    std::vector<uint8_t> named(input.begin(), input.end());
    std::copy(before->begin(), before->end(), named.begin());
    uint8_t key[32];
    char hex[64];
    return read_file(entry_path(root, id, named, key, hex));
}

std::optional<std::vector<uint8_t>> carried(const fs::path& root, std::string_view id, std::span<const uint8_t> input) {
    if (CARRIED_FROM.empty()) return std::nullopt;
    auto entry = entry_of(CARRIED_FROM, root, id, input);
    if (!entry || !std::binary_search(std::begin(CARRIED), std::end(CARRIED), carried_mark(id, input, *entry)))
        return std::nullopt;
    if (carried_.fetch_add(1, std::memory_order_relaxed) == 0)
        on_exit([] {
            logf(Level::Info, TARGET, "shader cache: {} translations carried over from the build before, {} made",
                 carried_.load(std::memory_order_relaxed), misses_.load(std::memory_order_relaxed));
        });
    return entry;
}

#ifdef VICIOUS_DIAGNOSTICS
// Notes the mark of a translation just made if the build before's is the same.
void carry_note(const fs::path& root, std::string_view id, std::span<const uint8_t> input,
                std::span<const uint8_t> made) {
    static const std::string from = env_wtf8("VICIOUS_CARRY_FROM").value_or("");
    if (from.empty()) return;
    static std::mutex lock;
    static std::vector<uint64_t> same;
    static uint64_t other = 0, none = 0;
    static fs::path to;
    const auto entry = entry_of(from, root, id, input);
    const bool equal = entry && std::equal(entry->begin(), entry->end(), made.begin(), made.end());
    const uint64_t mark = equal ? carried_mark(id, input, made) : 0;
    std::lock_guard g(lock);
    if (to.empty()) {
        to = root / "carried_table.inc";
        on_exit([] {
            std::lock_guard g(lock);
            std::sort(same.begin(), same.end());
            same.erase(std::unique(same.begin(), same.end()), same.end());
            std::ofstream f(to, std::ios::trunc);
            f << "// The translations that came out the same as the build before's (shader_cache.cpp,\n"
                 "// \"translations carried over\"): that build's sources key, and the entries' marks,\n"
                 "// smallest first. Written by a Prepare with VICIOUS_CARRY_FROM set.\n"
              << std::format("constexpr std::string_view CARRIED_FROM = \"{}\";\n", from)
              << "constexpr uint64_t CARRIED[] = {";
            if (same.empty()) f << '0';
            for (size_t i = 0; i < same.size(); ++i) f << (i % 5 ? " " : "\n    ") << std::format("0x{:016x},", same[i]);
            f << (same.empty() ? "};\n" : "\n};\n");
            logf(Level::Info, TARGET,
                 "shader cache: of the translations made, {} are the build before's to the byte, {} differ, {} have none; "
                 "written to {}",
                 same.size(), other, none, display(to));
        });
    }
    if (equal)
        same.push_back(mark);
    else
        ++(entry ? other : none);
}
#endif

// The cache entry of `input` (the KEYED bytes, then the container): its
// path, made first by translating the container if it is not there (`ran`
// set then). False with the error's text, its causes after it.
// `packed`: the entry from the packed shaders (shader_pack.cpp) when the
// folder has none and the pack has it.
bool get_or_convert(const fs::path& root, std::string_view id, std::span<const uint8_t> input, bool quad_masked,
                    const std::string& without, bool& ran, fs::path& path, std::span<const uint8_t>& packed, std::string& error) {
    uint8_t key[32];
    char hex[64];
    bool found = false;
    {
        VICIOUS_GPU_ZONE("cache: look up");
        path = entry_path(root, id, input, key, hex);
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
    std::vector<uint8_t> output;
    if (auto entry = carried(root, id, input)) {
        output = std::move(*entry);
    } else {
        ran = true;
        HostShader shader;
        std::string why;
        if (!translate(input.subspan(KEYED), quad_masked, without, shader, why)) {
            error = std::format("converter {} v{}: {}", id, VERSION, why);
            return false;
        }
        VICIOUS_GPU_ZONE("shader cache: encode");
        output = shader_cache_encode(shader);
#ifdef VICIOUS_DIAGNOSTICS
        carry_note(root, id, input, output);
#endif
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
            bool quad_masked, const std::string& without, HostShader& out, std::string& error) {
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
        if (!get_or_convert(root, id, input, quad_masked, without, ran, path, packed, error)) return false;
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
            return translate(container, quad_masked, without, out, error);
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
    return translate(container, quad_masked, without, out, error);
}

bool translation(std::span<const uint8_t> container, std::string id, bool quad_masked, const std::string& without,
                 HostShader& out, std::string& error) {
    twin_report_start();
    const fs::path* root = root_.load(std::memory_order_acquire);
    if (!root) return translate(container, quad_masked, without, out, error);
    if (!without.empty()) id += " without " + without;
    const auto& key = build();
    const bool wave32 = emit::host_uses_wave32();
    const bool diagnostics = differs_by_diagnostics(container);
    const auto rules = rules_for(container);
    return cached(*root, id, key, wave32, diagnostics, rules, container, quad_masked, without, out, error);
}

// The cache's folder: outside the source tree (core's guard) and made; false
// with why in `error`.
bool open_folder(const fs::path& dir, std::string& error) {
    error = core::make_folder(dir);
    return error.empty();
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
    const auto& walks = sh::walks_key();
    hash.update(sources.data(), sources.size());
    hash.update(walks.data(), walks.size());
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

bool shader_cache_host_shader(std::span<const uint8_t> container, HostShader& out, std::string& error,
                              const std::string& without) {
    return translation(container, "shader.dxil", false, without, out, error);
}

bool shader_cache_host_shader_quad_masked(std::span<const uint8_t> container, HostShader& out, std::string& error,
                                          const std::string& without) {
    return translation(container, "shader-quad-mask.dxil", true, without, out, error);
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
        word(sh::root_code(u.root, u.other));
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
    word(uint32_t(s.table_cbvs.size()));
    for (const auto& [reg, slot, dword, end] : s.table_cbvs) {
        word(reg);
        word(slot);
        word(dword);
        word(end);
    }
    word(uint32_t(s.table_srvs.size()));
    for (const auto& [reg, slot, dword] : s.table_srvs) {
        word(reg);
        word(slot);
        word(dword);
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
    for (uint32_t n = word(); ok && n > 0; --n) {
        const uint8_t reg = byte();
        const uint8_t slot = byte();
        const uint32_t dword = word();
        const uint32_t end = word();
        if (reg >= sh::emit::TABLE_CBVS) ok = false;
        s.table_cbvs.emplace_back(reg, slot, dword, end);
    }
    for (uint32_t n = word(); ok && n > 0; --n) {
        const uint8_t reg = byte();
        const uint8_t slot = byte();
        const uint32_t dword = word();
        if (reg >= sh::emit::TABLE_SRVS) ok = false;
        s.table_srvs.emplace_back(reg, slot, dword);
    }
    if (!ok || at != b.size()) return std::nullopt;
    return s;
}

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
