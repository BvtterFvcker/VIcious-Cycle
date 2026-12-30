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
// says which file and why.
#include "gpu/pipeline/shared.h"

#include <bcrypt.h>

#include <algorithm>
#include <climits>
#include <fstream>
#include <iterator>
#include <mutex>
#include <set>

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

// The folder held against this build's list, once a run: a folder a new build was copied over can still hold
// files of an older one, and one copied in part lacks some of this one's.
struct Compared {
    std::unordered_set<std::string> files;   // the containers' names that are not this build's
    std::unordered_set<std::string> hashes;  // their programs, for the questions asked by hash alone
};
const Compared& compared() {
    static const Compared c = [] {
        Compared out;
        const auto folder = sh::replace::folder_in_use();
        std::error_code ec;
        if (!folder || !std::filesystem::is_directory(*folder, ec)) return out;
        for (std::filesystem::directory_iterator it(*folder, ec), end; !ec && it != end; it.increment(ec)) {
            const std::filesystem::path& p = it->path();
            if (p.extension() != ".dxil") continue;
            std::string why;
            if (this_builds(p, why)) continue;
            const std::string name = p.filename().string();
            out.files.insert(name);
            out.hashes.insert(name.substr(0, name.find('.')));
            logf(Level::Warn, TARGET, "shader replacement not this build's, not used (the translation is): {} file={}", why,
                 p.string());
        }
        size_t made = 0, missing = 0;
        std::string some;
        for (const auto& l : LISTED) {
            if (!l.name.ends_with(".dxil")) continue;
            ++made;
            if (std::filesystem::is_regular_file(*folder / std::string(l.name), ec)) continue;
            if (++missing <= 5) some += (some.empty() ? "" : ", ") + std::string(l.name);
        }
        if (missing)
            logf(Level::Warn, TARGET,
                 "{} of this build's {} replacement shaders are not in {} ({}{}): the translations run for them; the build's "
                 "folder was copied only in part",
                 missing, made, folder->string(), some, missing > 5 ? ", ..." : "");
        return out;
    }();
    return c;
}

// Whether the replacement at `dxil` may be used.
bool usable(const std::filesystem::path& dxil) { return !compared().files.contains(dxil.filename().string()); }

// The replacements whose program's folded translation (one host wave as the whole console wave, two
// console lanes to a host lane) runs instead: CS_WriteRTClassificationResults, whose replacement sorts
// the ray-traced shadow tiles with the two host waves of a console wave adding their counts through
// group-shared memory.
constexpr std::string_view kFoldedOverReplace[] = {"4e9b58cc637d9272"};

// VICIOUS_SHADER_REPLACE_OFF: the programs (16-digit hashes, separated by commas or spaces) whose
// replacement is not used, the translation running for them; said once per program.
bool switched_off(std::string_view hash) {
    for (const std::string_view h : kFoldedOverReplace) {
        if (h != hash) continue;
        static std::once_flag said_folded;
        std::call_once(said_folded, [&] {
            logf(Level::Info, TARGET, "shader replacement not used, the folded translation runs hash={}", hash);
        });
        return true;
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

// Whether a replacement for program `hash` lies in the folder and is not this build's.
bool refused(std::string_view hash) {
    const Compared& c = compared();
    return !c.hashes.empty() && c.hashes.contains(std::string(hash));
}

}  // namespace

std::array<uint8_t, 32> shader_replace_fingerprint() { return sh::replace::fingerprint(); }

std::optional<std::filesystem::path> shader_replace_apply(std::string_view hash, std::string_view stage,
                                                          HostShader& host) {
#ifdef VICIOUS_DIAGNOSTICS
    // VICIOUS_SHADER_EDITED=<folder>: `<hash>.<stage>.dxil` there is the translation itself with changes
    // of a test's (a value of its own written out, say): its code alone is taken, every binding stays the
    // translation's.
    if (const std::string edited = env("VICIOUS_SHADER_EDITED"); !edited.empty()) {
        std::ifstream f(std::filesystem::path(edited) / std::format("{}.{}.dxil", hash, stage), std::ios::binary);
        if (f) {
            host.dxil.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
            logf(Level::Info, TARGET, "shader edited for a test (VICIOUS_SHADER_EDITED) hash={} stage={} bytes={}", hash,
                 stage, host.dxil.size());
            return std::nullopt;
        }
    }
#endif
    // On a copy: `host` changes only when the replacement is put in.
    if (switched_off(hash)) return std::nullopt;
    HostShader shader = host;
    std::optional<std::filesystem::path> file;
    std::string error;
    if (!guarded([&] { file = sh::replace::apply(hash, stage, shader); }, error) || !file) return std::nullopt;
    if (!usable(*file)) return std::nullopt;
    host = std::move(shader);
    return file;
}

void shader_replace_untranslated(std::string_view hash, std::string_view stage) {
    std::string error;
    guarded([&] { sh::replace::untranslated(hash, stage); }, error);
}

bool shader_replace_own_interface(std::string_view hash, std::string_view stage) {
    bool own = false;
    std::string error;
    return !switched_off(hash) && !refused(hash) && guarded([&] { own = sh::replace::own_interface(hash, stage); }, error) && own;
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

}  // namespace vicious::gpu::pipeline
