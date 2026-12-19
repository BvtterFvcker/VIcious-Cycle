// Our own compiled shaders in place of the translator's output, chosen by the
// title program's hash (the binding contract: shaders/replace/README.md):
// the translator's replacements (cpp\shader\replace\), called directly. Every
// call catches what the translator throws, as its C interface did: a call
// that throws does what one that finds nothing does.
//
// Only this build's replacements are used: the build lists each file it
// made in the folder with its SHA-256 (cmake/replacement-list.cmake, compiled
// in here), and a replacement whose files there are not those (a file not
// listed, changed, or missing) is not used: the translation is, and the log
// says which file and why. VICIOUS_SHADER_REPLACE_CHECK=0 uses whatever the
// folder holds.
#include "gpu/pipeline/shared.h"

#include <bcrypt.h>

#include <algorithm>
#include <climits>
#include <fstream>
#include <iterator>
#include <mutex>
#include <set>

#include "core/steps.h"
#include "shader/dxbc/dxbc.h"
#include "shader/emit/lower.h"
#include "shader/ir/ir.h"
#include "shader/replace/replace.h"

namespace vicious::gpu::pipeline {

namespace {

namespace sh = vicious::shader;
using sh::native::HwStage;

// Runs `f`, a translator step; false with `error` set when it threw.
template <class F>
bool guarded(F&& f, std::string& error) {
    try {
        f();
        return true;
    } catch (const sh::ir::Error& e) {
        error = sh::emit::error_text(e);
    } catch (const sh::ir::Panic& p) {
        error = std::string("translator panic: ") + std::string(p.text);
    } catch (const std::exception& e) {
        error = std::string("translator panic: ") + e.what();
    }
    return false;
}

// The console programs of a container; nullopt when it has none to read.
std::optional<std::vector<sh::native::NativeProgram>> programs_of(std::span<const uint8_t> container) {
    try {
        const auto c = sh::dxbc::Container::parse(container);
        const sh::dxbc::Part* part = c.part(sh::dxbc::DXIL);
        if (!part) return std::nullopt;
        return sh::native::native_programs(part->data);
    } catch (...) {
        return std::nullopt;
    }
}

bool translated_stage(HwStage s) {
    return s == HwStage::Vs || s == HwStage::Ps || s == HwStage::Ms || s == HwStage::Cs;
}

constexpr const char* TARGET = "vicious_gpu::pipeline::replace";

// This build's replacement files: each name and its SHA-256 (lower-case hex).
struct Listed {
    std::string_view name;
    std::string_view sha256;
};
constexpr Listed LISTED[] = {
#include "replacement_list.inc"
    {"", ""},
};

const std::unordered_map<std::string_view, std::string_view>& listed() {
    static const auto names = [] {
        std::unordered_map<std::string_view, std::string_view> m;
        for (const auto& l : LISTED)
            if (!l.name.empty()) m.emplace(l.name, l.sha256);
        return m;
    }();
    return names;
}

// VICIOUS_SHADER_REPLACE_CHECK (on unless 0): only this build's files are used.
bool check_on() { return env("VICIOUS_SHADER_REPLACE_CHECK") != "0"; }

// The SHA-256 of the file at `path` (lower-case hex); none if it cannot be read.
std::optional<std::string> sha256_of(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.size() > ULONG_MAX) return std::nullopt;
    std::array<uint8_t, 32> sum{};
    const NTSTATUS status = BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<PUCHAR>(bytes.data()),
                                       ULONG(bytes.size()), sum.data(), ULONG(sum.size()));
    if (!BCRYPT_SUCCESS(status)) return std::nullopt;
    static constexpr char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (const uint8_t b : sum) {
        out.push_back(digits[b >> 4]);
        out.push_back(digits[b & 15]);
    }
    return out;
}

// Whether the files of the replacement at `dxil` are this build's: the
// container, and its .views and .interface where the folder or the list has
// one. Why not, in `why`.
bool this_builds(const std::filesystem::path& dxil, std::string& why) {
    for (const char* ext : {".dxil", ".views", ".interface"}) {
        std::filesystem::path p = dxil;
        p.replace_extension(ext);
        const std::string name = p.filename().string();
        const auto l = listed().find(name);
        std::error_code ec;
        const bool there = std::filesystem::is_regular_file(p, ec);
        if (!there && l == listed().end()) continue;
        if (!there) {
            why = name + " is missing (this build made one)";
            return false;
        }
        if (l == listed().end()) {
            why = name + " is not one this build made";
            return false;
        }
        const auto sum = sha256_of(p);
        if (!sum) {
            why = name + " cannot be read";
            return false;
        }
        if (*sum != l->second) {
            why = name + " is not the one this build made (its SHA-256 differs)";
            return false;
        }
    }
    return true;
}

// Each replacement checked this run, by its container's path: whether it is
// this build's. The hashes of those that are not, for the questions asked by
// hash alone.
std::mutex checked_lock;
std::unordered_map<std::string, bool> checked;
std::unordered_set<std::string> refused_hashes;
std::atomic<uint64_t> refused_count{0};

// Whether the replacement at `dxil`, for program `hash` of `stage`, may be
// used; checked once a run, a refusal said once.
bool usable(const std::filesystem::path& dxil, std::string_view hash, std::string_view stage) {
    if (!check_on()) return true;
    const std::string key = dxil.string();
    {
        std::lock_guard g(checked_lock);
        if (const auto it = checked.find(key); it != checked.end()) return it->second;
    }
    std::string why;
    const bool ok = this_builds(dxil, why);
    std::lock_guard g(checked_lock);
    const auto [it, fresh] = checked.emplace(key, ok);
    if (fresh && !ok) {
        refused_hashes.emplace(hash);
        const uint64_t n = refused_count.fetch_add(1) + 1;
        logf(Level::Warn, TARGET,
             "shader replacement not this build's, not used (the translation is): {} stage={} hash={} file={} "
             "refused_so_far={} (VICIOUS_SHADER_REPLACE_CHECK=0 uses it)",
             why, stage, hash, key, n);
    }
    return it->second;
}

// The replacements whose program's folded translation (one host wave as the whole console wave, two
// console lanes to a host lane) runs instead: CS_WriteRTClassificationResults, whose replacement sorts
// the ray-traced shadow tiles with the two host waves of a console wave adding their counts through
// group-shared memory. VICIOUS_FOLDED_OVER_REPLACE=0 (or off) uses the replacement again.
constexpr std::string_view kFoldedOverReplace[] = {"4e9b58cc637d9272"};

bool folded_over_replace_on() {
    static const bool on = [] {
        const std::string v = env("VICIOUS_FOLDED_OVER_REPLACE");
        return !(v == "0" || v == "off" || v == "OFF");
    }();
    return on;
}

// Replacements a roadmap step added: each used only while its step's switch and its own are on
// (core/steps.h), the translation running for it otherwise.
struct StepReplacement {
    std::string_view hash, step, piece, what;
};
constexpr StepReplacement kStepReplacements[] = {
    {"6f225b641c5b0708", "8.7r", "VICIOUS_WATER_TILES_REPLACED",
     "the water's local-light tiles drawn by the full grid's replacement code (water_transmission.hlsli)"},
};

// VICIOUS_SHADER_REPLACE_OFF: the programs (16-digit hashes, separated by commas or spaces) whose
// replacement is not used, the translation running for them; said once per program.
bool switched_off(std::string_view hash) {
    for (const StepReplacement& r : kStepReplacements)
        if (r.hash == hash && !core::step_on(r.step, r.piece, r.what)) return true;
    if (folded_over_replace_on()) {
        for (const std::string_view h : kFoldedOverReplace) {
            if (h != hash) continue;
            static std::once_flag said_folded;
            std::call_once(said_folded, [&] {
                logf(Level::Info, TARGET,
                     "shader replacement not used, the folded translation runs (VICIOUS_FOLDED_OVER_REPLACE=0 "
                     "uses it) hash={}",
                     hash);
            });
            return true;
        }
    }
    static const std::string list = [] {
        std::string v = env("VICIOUS_SHADER_REPLACE_OFF");
        for (char& c : v) c = (c >= 'A' && c <= 'F') ? char(c - 'A' + 'a') : c;
        return v;
    }();
    if (list.empty() || hash.size() != 16) return false;
    for (size_t at = list.find(hash); at != std::string::npos; at = list.find(hash, at + 1)) {
        const auto hex = [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); };
        const bool starts = at == 0 || !hex(list[at - 1]);
        const bool ends = at + 16 == list.size() || !hex(list[at + 16]);
        if (!starts || !ends) continue;
        static std::mutex said_lock;
        static std::set<std::string> said;
        std::lock_guard g(said_lock);
        if (said.emplace(hash).second)
            logf(Level::Info, TARGET,
                 "shader replacement switched off, the translation runs (VICIOUS_SHADER_REPLACE_OFF) hash={}", hash);
        return true;
    }
    return false;
}

// Whether a replacement for program `hash` was refused here this run.
bool refused(std::string_view hash) {
    if (refused_count.load(std::memory_order_relaxed) == 0 || !check_on()) return false;
    std::lock_guard g(checked_lock);
    return refused_hashes.contains(std::string(hash));
}

}  // namespace

std::optional<std::string> shader_replace_open() {
    std::optional<std::string> e;
    std::string why;
    if (!guarded([&] { e = sh::replace::open(); }, why)) e = why;
    logf(Level::Info, TARGET,
         "shader replacements: only this build's are used (VICIOUS_SHADER_REPLACE_CHECK) on={} files_listed={}",
         check_on(), listed().size());
    return e;
}

std::array<uint8_t, 32> shader_replace_fingerprint() { return sh::replace::fingerprint(); }

std::optional<std::filesystem::path> shader_replace_apply(std::string_view hash, std::string_view stage,
                                                          HostShader& host) {
    // On a copy: `host` changes only when the replacement is put in.
    if (switched_off(hash)) return std::nullopt;
    HostShader shader = host;
    std::optional<std::filesystem::path> file;
    std::string error;
    if (!guarded([&] { file = sh::replace::apply(hash, stage, shader); }, error) || !file) return std::nullopt;
    if (!usable(*file, hash, stage)) return std::nullopt;
    host = std::move(shader);
    return file;
}

void shader_replace_untranslated(std::string_view hash, std::string_view stage) {
    std::string error;
    guarded([&] { sh::replace::untranslated(hash, stage); }, error);
}

std::optional<HostShader> shader_replace_without_translation(std::span<const uint8_t> container, std::string_view hash,
                                                            std::string_view stage) {
    const auto programs = programs_of(container);
    if (!programs) return std::nullopt;
    const auto p =
        std::find_if(programs->begin(), programs->end(), [](const auto& p) { return translated_stage(p.stage); });
    if (p == programs->end()) return std::nullopt;
    std::optional<HostShader> host;
    std::string error;
    if (!guarded([&] { host = sh::replace::without_translation(hash, stage, *p); }, error)) return std::nullopt;
    return host;
}

std::vector<std::pair<std::string, uint8_t>> shader_replace_structure_sources() {
    static_assert(SHADER_REPLACE_FROM_SLOT == sh::replace::FROM_SLOT);
    std::vector<std::pair<std::string, uint8_t>> out;
    std::string error;
    guarded([&] { out = sh::replace::structure_sources(); }, error);
    return out;
}

bool shader_replace_heap_structures(std::string_view hash) {
    return !refused(hash) && !switched_off(hash) && sh::replace::heap_structures(hash);
}

bool shader_replace_refused(std::string_view hash) { return refused(hash); }

std::array<uint64_t, 3> shader_replace_counts() { return sh::replace::counts(); }

#ifdef VICIOUS_DIAGNOSTICS
void shader_replace_report() { sh::replace::report(); }
#endif

}  // namespace vicious::gpu::pipeline
