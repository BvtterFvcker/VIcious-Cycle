// Our own compiled shaders in place of the translator's output (replace.h).
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "shader/replace/replace.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <vector>

#include "bridge/translator.h"
#include "core/log.h"
#include "pipeline/hash.h"
#include "shader/dxbc/dxbc.h"
#include "shader/emit/env.h"
#include "shader/emit/sampler.h"
#include "shader/emit/shader.h"
#include "shader/emit/sites.h"
#include "shader/spill/spill.h"

namespace vicious::shader::replace {

namespace {

namespace fs = std::filesystem;
using emit::HostShader;
using emit::UserData;
using resource::RootType;

constexpr std::string_view TARGET = "vicious_gpu::shader_replace";

void log(int32_t level, const std::string& text) {
    vicious::core::log_line(vicious::core::Area::Translator, level, TARGET, text);
}
void warn(const std::string& text) { log(2, text); }
void info(const std::string& text) { log(3, text); }
void debug(const std::string& text) {
    if (vicious::core::log_on(vicious::core::Area::Translator, 4, TARGET)) log(4, text);
}

std::string utf8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

// The stages a replacement can be for, as the layer names them.
struct StageOf {
    const char* name;
    dxbc::ShaderKind kind;
};
constexpr StageOf STAGES[4] = {{"vertex", dxbc::ShaderKind::Vertex},
                               {"pixel", dxbc::ShaderKind::Pixel},
                               {"compute", dxbc::ShaderKind::Compute},
                               {"mesh", dxbc::ShaderKind::Mesh}};

// A resource bound by register, as PSV0 lists it.
struct Binding {
    // PSV resource type: 1 sampler, 2 CBV, 3 to 5 SRV (typed, raw,
    // structured), 6 to 9 UAV (the same, and structured with a counter).
    uint32_t kind = 0, space = 0, lower = 0, upper = 0;
    // Whether the resource is a RaytracingAccelerationStructure (DXIL
    // resource kind 16, in the records of PSV0 version 1 and later; a raw SRV
    // by its type).
    bool structure = false;
};

// DXIL's resource kind of a RaytracingAccelerationStructure.
constexpr uint32_t KIND_STRUCTURE = 16;

// A structure view a replacement declares: the host top level bound at
// t<SLOT_RTAS + k> space1 is the one the title's view names that begins at
// dword `dword` of the descriptor table at root parameter `slot`, as the
// translation of a substituted walk declares it. With `positions`: also the
// root UAVs u<SLOT_INSTANCES + k> and u<SLOT_POOL> space1.
//
// A view declared `from` another program instead binds the host top level of
// the title structure that program's view last named (`structure_sources`):
// its slot is FROM_SLOT and its dword the source's index.
struct View {
    uint8_t k = 0, slot = 0;
    uint32_t dword = 0;
    bool positions = false;
    bool from = false;
};

// The programs' structure views that `from` views take theirs from, by index:
// (hash, k). Filled when the folder is read.
std::vector<std::pair<std::string, uint8_t>> sources;

std::string binding_text(const Binding& b) {
    char cls;
    const char* what;
    if (b.kind == 4 && b.structure) cls = 't', what = "ray-tracing structure";
    else if (b.kind == 1) cls = 's', what = "sampler";
    else if (b.kind == 2) cls = 'b', what = "constant buffer";
    else if (b.kind == 3) cls = 't', what = "typed SRV";
    else if (b.kind == 4) cls = 't', what = "raw SRV";
    else if (b.kind == 5) cls = 't', what = "structured SRV";
    else if (b.kind == 6) cls = 'u', what = "typed UAV";
    else if (b.kind == 7) cls = 'u', what = "raw UAV";
    else if (b.kind == 8) cls = 'u', what = "structured UAV";
    else if (b.kind == 9) cls = 'u', what = "structured UAV with a counter";
    else cls = '?', what = "resource of unknown type";
    std::string s = std::string(what) + " " + cls + std::to_string(b.lower);
    if (b.upper != b.lower) s += ".." + std::to_string(b.upper);
    return s + " space" + std::to_string(b.space);
}

// What <hash>.<stage>.interface declares, one per line (# begins a comment):
// - `user <index> group-base`: user-data dword `index` is the number of the
//   first thread group in x (USER_GROUP_BASE), which a dispatch in parts sets;
// - `strides`: the root SRV t<SLOT_STRIDES> space1, the stride table of the
//   view heap's buffer views;
// - `sampler <n> <w0> <w1> <w2> <w3> [compare]`: the immediate sampler
//   s<n> space0, the console's four sampler words in hex, n from 0 without
//   gaps.
struct Interface {
    std::optional<uint32_t> group_base;
    bool strides = false;
    std::vector<std::pair<std::array<uint32_t, 4>, bool>> samplers;
};

// A usable file of the folder.
struct File {
    fs::path path;
    // The container, its digest set if the file's did not match.
    std::vector<uint8_t> bytes;
    bool digest_set = false;
    std::vector<Binding> bindings;
    std::vector<View> views;
    bool heap = false;
    // Its .views file's `rects` line: a vertex shader that makes each
    // three-vertex rectangle into six triangle-list vertices itself.
    bool rects = false;
    // Its .views file's `when <switch> <value>` line: used only while that
    // switch is set to that value (a launcher choice); empty: always.
    std::string when_name, when_value;
    std::optional<Interface> interface;
};

using Key = std::pair<std::string, const char*>;
struct KeyLess {
    bool operator()(const Key& a, const Key& b) const {
        if (a.first != b.first) return a.first < b.first;
        return std::strcmp(a.second, b.second) < 0;
    }
};
using Files = std::map<Key, File, KeyLess>;

// The usable files of the folder, or why the folder was not read.
std::once_flag folder_once;
std::optional<Files> folder_files;
std::string folder_error;

std::atomic<uint64_t> replaced_count{0}, refused_count{0}, untranslated_count{0}, without_count{0};

std::mutex heap_mutex;
std::vector<std::string> heap_hashes;
// Programs whose replacement with a `rects` line was refused this run (their
// translation is used, which the rectangle geometry stage completes).
std::vector<std::string> rects_refused;

const char* stage_key(std::string_view stage) {
    for (const auto& s : STAGES)
        if (stage == s.name) return s.name;
    return nullptr;
}

const Files& files() {
    if (!folder_files) throw ir::Panic{"shader_replace::open succeeded at the start"};
    return *folder_files;
}

// Whether the choice a replacement's `when` line names is taken: its switch
// set to its value (trimmed, any case). Said once per program.
bool chosen(const std::string& hash, const File& f) {
    const auto v = emit::env_var(f.when_name.c_str());
    const bool on = v && emit::switch_text(*v) == f.when_value;
    static std::mutex said_lock;
    static std::set<std::string> said;
    std::lock_guard g(said_lock);
    if (said.emplace(hash).second)
        info("shader replacement for a choice: " + std::string(on ? "used" : "not used, the translation runs") +
             " (" + f.when_name + "=" + f.when_value + " uses it) hash=" + hash +
             " file=" + utf8(f.path));
    return on;
}

// Which programs run with our shaders (VICIOUS_SHADERS, the launcher's
// "Native replacement shaders" row): `native`, every one the folder has; anything else, and unset,
// the title's own, all of them.
bool native_set() {
    static const bool on = [] {
        const auto v = emit::env_var("VICIOUS_SHADERS");
        return v && emit::switch_text(*v) == "native";
    }();
    return on;
}

// Whether the title's own program cannot run here as it was translated
// (`host`; no code: it does not translate), so that one made for a choice of
// the player's does (a `when` line): it walks the console's own ray-tracing structures, which this card has
// none of, because the translator put no host ray query in place of its walk
// (sites.h).
bool only_ours(const HostShader& host, const File& f) {
    return host.dxil.empty() ||
           (!f.views.empty() && std::none_of(host.root_srvs.begin(), host.root_srvs.end(),
                                             [](uint8_t s) { return emit::sites::is_rtas_slot(s); }));
}

// The usable file for program `hash` of `stage`, translated as `host` (none:
// under the choice alone).
const File* file(std::string_view hash, std::string_view stage, const HostShader* host = nullptr) {
    const char* s = stage_key(stage);
    if (!s) return nullptr;
    const auto it = files().find(Key{std::string(hash), s});
    if (it == files().end()) return nullptr;
    // (Own spears stay home when chief hunts with title's spears. Only the one he asks for by name comes.)
    if (!native_set() && (it->second.when_name.empty() || !(host && only_ours(*host, it->second)))) return nullptr;
    if (!it->second.when_name.empty() && !chosen(it->first.first, it->second)) return nullptr;
    return &it->second;
}

fs::path exe_path() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
        if (n == 0) return {};
        if (n < path.size()) {
            path.resize(n);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

// The replacements' folder: VICIOUS_SHADER_REPLACE when set, else the first
// that exists of shader-replace in the exe's folder, its parent and the
// parent's parent.
bool folder(fs::path& out, std::string& error) {
    // (the process environment: the exe sets this one once running)
    if (const auto dir = emit::env_wide(L"VICIOUS_SHADER_REPLACE")) {
        out = *dir;
        return true;
    }
    const fs::path exe = exe_path();
    if (exe.empty()) {
        error = "no replacement shaders: the executable's folder is not known";
        return false;
    }
    const fs::path at = exe.has_parent_path() ? exe.parent_path() : fs::path(".");
    const char* leaf = "shader-replace";
    std::vector<fs::path> looked{at / leaf};
    if (at.has_parent_path() && at.parent_path() != at) {
        looked.push_back(at.parent_path() / leaf);
        const fs::path up = at.parent_path();
        if (up.has_parent_path() && up.parent_path() != up) looked.push_back(up.parent_path() / leaf);
    }
    std::error_code ec;
    for (const auto& d : looked)
        if (fs::is_directory(d, ec)) {
            out = d;
            return true;
        }
    std::string list;
    for (const auto& d : looked) list += (list.empty() ? "" : ", ") + utf8(d);
    error = "no replacement shaders: none of these folders exists: " + list +
            " (VICIOUS_SHADER_REPLACE=<folder> names another)";
    return false;
}

std::optional<std::string> read_text(const fs::path& path, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "unreadable: the file cannot be opened";
        return std::nullopt;
    }
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

std::vector<std::string> lines_of(const std::string& text) {
    std::vector<std::string> out;
    std::string line;
    std::istringstream in(text);
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back(line);
    }
    return out;
}

// The line without its comment, trimmed.
std::string bare(const std::string& line) {
    std::string s = line.substr(0, line.find('#'));
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; };
    while (!s.empty() && space(s.front())) s.erase(s.begin());
    while (!s.empty() && space(s.back())) s.pop_back();
    return s;
}

std::vector<std::string> words_of(const std::string& line) {
    std::vector<std::string> out;
    std::istringstream in(line);
    std::string w;
    while (in >> w) out.push_back(w);
    return out;
}

std::optional<uint32_t> parse_u32(std::string_view s, int radix) {
    if (!s.empty() && s.front() == '+') s.remove_prefix(1);
    if (s.empty()) return std::nullopt;
    uint64_t n = 0;
    for (const char ch : s) {
        int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'z' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'Z' ? ch - 'A' + 10 : 99;
        if (d >= radix) return std::nullopt;
        n = n * uint64_t(radix) + uint64_t(d);
        if (n > UINT32_MAX) return std::nullopt;
    }
    return uint32_t(n);
}

// The (hash, stage name, stage) a file of the folder is for, by its name:
// <16 lower-case hex digits>.<stage><suffix>.
struct NameKey {
    std::string hash;
    const char* stage;
    dxbc::ShaderKind kind;
};
std::optional<NameKey> key(const std::string& name, std::string_view suffix) {
    if (name.size() < suffix.size() || name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0)
        return std::nullopt;
    const std::string stem = name.substr(0, name.size() - suffix.size());
    const size_t dot = stem.find('.');
    if (dot == std::string::npos) return std::nullopt;
    const std::string hash = stem.substr(0, dot), stage = stem.substr(dot + 1);
    if (hash.size() != 16 ||
        !std::all_of(hash.begin(), hash.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }))
        return std::nullopt;
    for (const auto& s : STAGES)
        if (stage == s.name) return NameKey{hash, s.name, s.kind};
    return std::nullopt;
}

std::string line_no(size_t n) { return "line " + std::to_string(n + 1) + ": "; }

// The structure views a .views file declares: one per line, `<k> <root
// parameter> <dword>` (decimal; # begins a comment), k below RTAS_VIEWS and
// each at most once, the dword a multiple of 8, optionally followed by the
// word `positions`; a line `heap`; and a line `rects` (a vertex shader that
// takes six triangle-list vertices for each of the title's three-vertex
// rectangles: the host draws its rectangles without the geometry stage,
// six vertices each). Whether it has those lines. A file with a `rects` line
// may declare no structure view.
//
// Also `<k> from <hash> <k2>`: view k is bound to the host top level of the
// title structure that program `hash`'s view k2 named at its last dispatch
// (the program's own tables name none: a pass that does not trace on the
// console, given rays of ours), the empty top level before that program ran;
// and `when <switch> <value>`: the replacement is used only while that switch
// has that value.
bool views(const fs::path& path, std::vector<View>& out, bool& heap, bool& rects, std::string& when_name,
           std::string& when_value, std::string& error) {
    const auto text = read_text(path, error);
    if (!text) return false;
    heap = false;
    rects = false;
    when_name.clear();
    when_value.clear();
    const auto lines = lines_of(*text);
    for (size_t n = 0; n < lines.size(); ++n) {
        const std::string line = bare(lines[n]);
        if (line.empty()) continue;
        if (line == "heap") {
            heap = true;
            continue;
        }
        if (line == "rects") {
            rects = true;
            continue;
        }
        const auto bad = [&](const std::string& what) {
            error = line_no(n) + what + " (a line is `<k> <root parameter> <dword>` [positions])";
            return false;
        };
        auto words = words_of(line);
        if (words.size() == 3 && words[0] == "when") {
            if (!words[1].starts_with("VICIOUS_")) return bad("`when` names a switch VICIOUS_...");
            when_name = words[1];
            when_value = emit::switch_text(words[2]);
            continue;
        }
        if (words.size() == 4 && words[1] == "from") {
            const auto k = parse_u32(words[0], 10);
            const auto k2 = parse_u32(words[3], 10);
            const bool hex = words[2].size() == 16 && std::all_of(words[2].begin(), words[2].end(), [](char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
            });
            if (!k || !k2 || !hex) return bad("a `from` line is `<k> from <16 lower-case hex digits> <k2>`");
            if (*k >= emit::sites::RTAS_VIEWS || *k2 >= emit::sites::RTAS_VIEWS)
                return bad("structure view " + std::to_string(std::max(*k, *k2)) + ": there are " +
                           std::to_string(emit::sites::RTAS_VIEWS));
            if (std::any_of(out.begin(), out.end(), [&](const View& v) { return v.k == *k; }))
                return bad("structure view " + std::to_string(*k) + " declared twice");
            const std::pair<std::string, uint8_t> src{words[2], uint8_t(*k2)};
            auto at = std::find(sources.begin(), sources.end(), src);
            if (at == sources.end()) at = sources.insert(sources.end(), src);
            out.push_back(View{uint8_t(*k), FROM_SLOT, uint32_t(at - sources.begin()), false, true});
            continue;
        }
        const bool positions = words.size() == 4 && words[3] == "positions";
        if (positions) words.pop_back();
        std::vector<uint32_t> nums;
        for (const auto& w : words) {
            const auto v = parse_u32(w, 10);
            if (!v) return bad("not three decimal numbers");
            nums.push_back(*v);
        }
        if (nums.size() != 3) return bad("not three numbers");
        const uint32_t k = nums[0], slot = nums[1], dword = nums[2];
        if (k >= emit::sites::RTAS_VIEWS)
            return bad("structure view " + std::to_string(k) + ": there are " + std::to_string(emit::sites::RTAS_VIEWS) +
                       " (t" + std::to_string(emit::sites::SLOT_RTAS) + "..)");
        if (slot >= FROM_SLOT) return bad("root parameter " + std::to_string(slot));
        if (dword % 8 != 0)
            return bad("dword " + std::to_string(dword) + " is not the start of a descriptor (a multiple of 8)");
        if (std::any_of(out.begin(), out.end(), [&](const View& v) { return v.k == k; }))
            return bad("structure view " + std::to_string(k) + " declared twice");
        out.push_back(View{uint8_t(k), uint8_t(slot), dword, positions, false});
    }
    if (out.empty() && !rects) {
        error = "it declares no structure view";
        return false;
    }
    return true;
}

// What an .interface file declares.
bool read_interface(const fs::path& path, Interface& f, std::string& error) {
    const auto text = read_text(path, error);
    if (!text) return false;
    const auto lines = lines_of(*text);
    for (size_t n = 0; n < lines.size(); ++n) {
        const std::string line = bare(lines[n]);
        if (line.empty()) continue;
        const auto bad = [&](const std::string& what) {
            error = line_no(n) + what;
            return false;
        };
        const auto w = words_of(line);
        if (w.size() == 3 && w[0] == "user" && w[2] == "group-base") {
            const auto index = parse_u32(w[1], 10);
            if (!index) return bad("not a decimal user-data dword");
            if (f.group_base) return bad("the group base declared twice");
            f.group_base = *index;
        } else if (w.size() == 1 && w[0] == "strides") {
            f.strides = true;
        } else if (w.size() >= 6 && w.size() <= 7 && w[0] == "sampler") {
            const auto at = parse_u32(w[1], 10);
            if (!at) return bad("not a decimal sampler number");
            if (*at != f.samplers.size())
                return bad("sampler " + std::to_string(*at) + " where s" + std::to_string(f.samplers.size()) +
                           " comes next");
            bool compare = false;
            if (w.size() == 7) {
                if (w[6] != "compare") return bad("the word after the sampler's four is not `compare`");
                compare = true;
            }
            std::array<uint32_t, 4> words{};
            for (size_t k = 0; k < 4; ++k) {
                std::string_view s = w[2 + k];
                while (s.substr(0, 2) == "0x") s.remove_prefix(2);
                const auto v = parse_u32(s, 16);
                if (!v) return bad("a sampler word that is not hex");
                words[k] = *v;
            }
            f.samplers.emplace_back(words, compare);
        } else {
            return bad("not `user <index> group-base`, `strides` or `sampler <n> <four hex words> [compare]`");
        }
    }
    return true;
}

const char* kind_name(dxbc::ShaderKind k) {
    static const char* names[] = {"Pixel",   "Vertex", "Geometry",   "Hull",          "Domain", "Compute",
                                  "Library", "RayGeneration", "Intersection", "AnyHit", "ClosestHit", "Miss",
                                  "Callable", "Mesh",  "Amplification", "Node"};
    return size_t(k) < 16 ? names[size_t(k)] : "Unknown";
}

// The resources a container binds by register (PSV0).
bool bindings(const dxbc::Container& c, std::vector<Binding>& out, std::string& error) {
    const dxbc::Part* part = c.part(dxbc::PSV0);
    if (!part) {
        error = "no PSV0 part: its bindings cannot be checked";
        return false;
    }
    const auto psv = part->data;
    const auto word = [&](size_t at) -> std::optional<uint32_t> {
        const auto w = dxbc::try_u32_at(psv, at);
        if (!w) error = "a PSV0 part cut short";
        return w;
    };
    const auto info = word(0);
    if (!info) return false;
    const auto count = word(4 + size_t(*info));
    if (!count) return false;
    if (*count == 0) return true;
    const auto stride = word(8 + size_t(*info));
    if (!stride) return false;
    if (*stride < 16) {
        error = "PSV0 resource records of " + std::to_string(*stride) + " bytes";
        return false;
    }
    for (uint32_t i = 0; i < *count; ++i) {
        const size_t at = 12 + size_t(*info) + size_t(i) * *stride;
        Binding b;
        const auto kind = word(at), space = word(at + 4), lower = word(at + 8), upper = word(at + 12);
        if (!kind || !space || !lower || !upper) return false;
        b.kind = *kind, b.space = *space, b.lower = *lower, b.upper = *upper;
        if (*stride >= 24) {
            const auto k = word(at + 16);
            if (!k) return false;
            b.structure = *k == KIND_STRUCTURE;
        }
        out.push_back(b);
    }
    return true;
}

// A file of the folder: its key (hash, stage) and contents, or why it is
// refused.
bool load(const fs::path& path, Key& key_out, File& out, std::string& error) {
    const auto k = key(utf8(path.filename()), ".dxil");
    if (!k) {
        error = "not named <16 lower-case hex digits>.<vertex|pixel|compute|mesh>.dxil (or .views, a declaration)";
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "unreadable: the file cannot be opened";
        return false;
    }
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::optional<dxbc::Container> c;
    try {
        c = dxbc::Container::parse(bytes);
    } catch (const ir::Error& e) {
        error = "its container does not parse (" + emit::error_text(e) + ")";
        return false;
    }
    if (c->size != bytes.size()) {
        error = std::to_string(bytes.size()) + " bytes, its container " + std::to_string(c->size);
        return false;
    }
    const dxbc::Part* part = c->part(dxbc::DXIL);
    if (!part) {
        error = "a container without a DXIL part";
        return false;
    }
    dxbc::DxilProgram program;
    try {
        program = dxbc::DxilProgram::parse(part->data);
    } catch (const ir::Error& e) {
        error = "its DXIL part does not parse: " + emit::error_text(e);
        return false;
    }
    if (program.kind != k->kind) {
        error = std::string("a ") +
                (program.kind == dxbc::ShaderKind::Unknown ? "Unknown(" + std::to_string(program.raw_kind) + ")"
                                                            : std::string(kind_name(program.kind))) +
                " program, named " + k->stage;
        return false;
    }
    if (c->part(dxbc::RTS0)) {
        error = "it has a root signature of its own (RTS0); the host's is made from the translation";
        return false;
    }
    std::vector<Binding> b;
    if (!bindings(*c, b, error)) return false;
    const auto digest = emit::container_digest(bytes);
    out.digest_set = std::memcmp(bytes.data() + 4, digest.data(), 16) != 0;
    if (out.digest_set) std::memcpy(bytes.data() + 4, digest.data(), 16);
    out.path = path;
    out.bytes = std::move(bytes);
    out.bindings = std::move(b);
    key_out = Key{k->hash, k->stage};
    return true;
}

bool read(const fs::path& dir, Files& files, std::string& error) {
    uint64_t refused = 0;
    std::error_code ec;
    fs::directory_iterator it(dir, ec);
    if (ec) {
        error = "the replacement shaders' folder " + utf8(dir) + " cannot be read: " + ec.message();
        return false;
    }
    std::vector<fs::path> paths;
    for (const auto& e : it)
        if (e.is_regular_file(ec)) paths.push_back(e.path());
    std::sort(paths.begin(), paths.end());
    std::vector<fs::path> declarations, interfaces, containers;
    for (const auto& p : paths) {
        if (p.extension() == ".views") declarations.push_back(p);
        else if (p.extension() == ".interface") interfaces.push_back(p);
        else containers.push_back(p);
    }
    for (const auto& path : containers) {
        Key k;
        File f;
        std::string why;
        if (load(path, k, f, why)) {
            files[k] = std::move(f);
        } else {
            ++refused;
            warn("shader replacement refused: " + why + "; the translation is used file=" + utf8(path));
        }
    }
    for (const auto& path : declarations) {
        std::string why;
        const auto k = key(utf8(path.filename()), ".views");
        bool ok = false;
        if (!k) {
            why = "not named <16 lower-case hex digits>.<vertex|pixel|compute|mesh>.views";
        } else {
            const Key fk{k->hash, k->stage};
            const auto f = files.find(fk);
            if (f == files.end()) {
                why = "a declaration of structure views with no usable " + k->hash + "." + k->stage + ".dxil beside it";
            } else {
                std::vector<View> v;
                bool heap = false, rects = false;
                std::string when_name, when_value;
                if (views(path, v, heap, rects, when_name, when_value, why)) {
                    if (rects && std::strcmp(k->stage, "vertex") != 0) {
                        warn("shader replacement declarations: " + utf8(path) + ": a `rects` line beside a " +
                             std::string(k->stage) + " shader is left out (vertex shaders only)");
                        rects = false;
                    }
                    f->second.views = std::move(v);
                    f->second.heap = heap;
                    f->second.rects = rects;
                    f->second.when_name = std::move(when_name);
                    f->second.when_value = std::move(when_value);
                    ok = true;
                } else {
                    // The container was written to trace these views:
                    // without them it is not used.
                    const std::string name = utf8(f->second.path);
                    files.erase(f);
                    why += "; the replacement " + name + " beside it is not used";
                }
            }
        }
        if (!ok) {
            ++refused;
            warn("shader replacement refused: " + why + "; the translation is used file=" + utf8(path));
        }
    }
    for (const auto& path : interfaces) {
        std::string why;
        const auto k = key(utf8(path.filename()), ".interface");
        bool ok = false;
        if (!k) {
            why = "not named <16 lower-case hex digits>.<vertex|pixel|compute|mesh>.interface";
        } else {
            const auto f = files.find(Key{k->hash, k->stage});
            if (f == files.end()) {
                why = "an interface with no usable " + k->hash + "." + k->stage + ".dxil beside it";
            } else {
                Interface i;
                if (read_interface(path, i, why)) {
                    f->second.interface = std::move(i);
                    ok = true;
                }
            }
        }
        if (!ok) {
            ++refused;
            warn("shader replacement interface refused: " + why + " file=" + utf8(path));
        }
    }
    refused_count += refused;
    const size_t with_views =
        size_t(std::count_if(files.begin(), files.end(), [](const auto& f) { return !f.second.views.empty(); }));
    const size_t with_interface =
        size_t(std::count_if(files.begin(), files.end(), [](const auto& f) { return f.second.interface.has_value(); }));
    info("shader replacements: folder read folder=" + utf8(dir) + " usable=" + std::to_string(files.size()) +
         " with_structure_views=" + std::to_string(with_views) + " with_interface=" + std::to_string(with_interface) +
         " refused=" + std::to_string(refused));
    info(native_set() ? "shaders: native (VICIOUS_SHADERS)"
                      : "shaders: the title's own (VICIOUS_SHADERS), none replaced");
    return true;
}

bool contains(const std::vector<uint8_t>& v, uint8_t x) { return std::find(v.begin(), v.end(), x) != v.end(); }

// Whether the host's root signature declares register `reg` of binding b's
// kind for a stage translated as `host`.
bool declared(const HostShader& host, const Binding& b, uint32_t reg) {
    const auto root = [&](const std::vector<uint8_t>& slots) {
        return b.space == emit::ROOT_CBV_SPACE && reg <= 255 && contains(slots, uint8_t(reg));
    };
    switch (b.kind) {
        case 2: return (b.space == emit::USER_DATA_SPACE && reg == 0 && host.user_data_dwords() > 0) || root(host.root_cbvs);
        case 4: return root(host.root_srvs) && (reg <= 255 && emit::sites::is_rtas_slot(uint8_t(reg))) == b.structure;
        case 7: return root(host.root_uavs);
        case 1: return b.space == emit::SAMPLER_SPACE && reg < host.static_samplers.size();
        default: return false;
    }
}

std::string root_text(RootType r, uint32_t other) {
    switch (r) {
        case RootType::Constants: return "Constants";
        case RootType::Descriptor: return "Descriptor";
        case RootType::Table: return "Table";
        case RootType::ImmediateSampler: return "ImmediateSampler";
        case RootType::ResourceHeap: return "ResourceHeap";
        case RootType::SamplerHeap: return "SamplerHeap";
        default: return "Other(" + std::to_string(other) + ")";
    }
}

std::string slots_text(const std::vector<uint8_t>& s) {
    std::string out;
    for (const uint8_t x : s) out += (out.empty() ? "" : ",") + std::to_string(x);
    return out;
}

// What the host declares for a stage translated as `host`, for the log.
std::string interface_text(const HostShader& host) {
    std::string user;
    for (const auto& u : host.user_data)
        user += (user.empty() ? "" : " ") + std::to_string(u.index) + ":" + std::to_string(u.slot) + "/" +
                root_text(u.root, u.other) + "/" + std::to_string(u.dword);
    std::vector<uint8_t> structures, raw;
    for (const uint8_t s : host.root_srvs) (emit::sites::is_rtas_slot(s) ? structures : raw).push_back(s);
    return "user data b0 space0 " + std::to_string(host.user_data_dwords()) +
           " dwords [dword:root parameter/type/dword " + user + "]; root CBVs b space1 [" + slots_text(host.root_cbvs) +
           "]; raw SRVs t space1 [" + slots_text(raw) + "]; structures t space1 [" + slots_text(structures) +
           "]; raw UAVs u space1 [" + slots_text(host.root_uavs) + "]; immediate samplers s0..s" +
           std::to_string(int64_t(host.static_samplers.size()) - 1) + " space0";
}

// The declared structure views, for the log.
std::string views_text(const std::vector<View>& views) {
    if (views.empty()) return "none declared";
    std::string out;
    for (const auto& v : views) {
        out += (out.empty() ? "" : " ") + std::string("t") + std::to_string(emit::sites::SLOT_RTAS + v.k) + "=";
        if (v.from && v.dword < sources.size())
            out += "from " + sources[v.dword].first + "/" + std::to_string(sources[v.dword].second);
        else
            out += std::to_string(v.slot) + "/" + std::to_string(v.dword);
        if (v.positions)
            out += "+positions(u" + std::to_string(SLOT_INSTANCES + v.k) + ",u" + std::to_string(SLOT_POOL) + ")";
    }
    return out;
}

// Whether a container binds the positions' pool (u<SLOT_POOL> space1).
bool reads_positions(const File& file) {
    return std::any_of(file.bindings.begin(), file.bindings.end(), [](const Binding& b) {
        return b.kind == 7 && b.space == emit::ROOT_CBV_SPACE && b.lower <= SLOT_POOL && SLOT_POOL <= b.upper;
    });
}

// vkd3d-proton's hash of a shader (FNV-1 over the bytes): the name of its dumps.
uint64_t fnv1(const std::vector<uint8_t>& bytes) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (const uint8_t b : bytes) h = (h * 0x00000100000001b3ull) ^ b;
    return h;
}

std::string hex_bytes(const uint8_t* p, size_t n) {
    static const char d[] = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) {
        s += d[p[i] >> 4];
        s += d[p[i] & 15];
    }
    return s;
}

// `host` with the structure views a replacement declares, as the translation
// of a substituted walk declares its own. The replacement numbers its views
// itself: the translation's own rows and slots of them go (no code reads the
// dwords).
HostShader with_views(const HostShader& host, const std::vector<View>& views) {
    HostShader with = host;
    if (views.empty()) return with;
    std::erase_if(with.user_data, [](const UserData& u) {
        return u.root == RootType::Other && u.other - emit::sites::USER_RTAS < uint32_t(emit::sites::RTAS_VIEWS);
    });
    std::erase_if(with.root_srvs, [](uint8_t s) { return emit::sites::is_rtas_slot(s); });
    std::erase_if(with.root_uavs, [](uint8_t s) { return s == SLOT_POOL || emit::sites::is_rtas_slot(s); });
    for (const auto& v : views) {
        uint32_t index = 0;
        for (const auto& d : with.user_data) index = std::max(index, d.index + 1);
        UserData d;
        d.index = index;
        d.slot = v.slot;
        d.root = RootType::Other;
        d.other = emit::sites::USER_RTAS + v.k;
        d.dword = v.dword;
        with.user_data.push_back(d);
        const uint8_t slot = uint8_t(emit::sites::SLOT_RTAS + v.k);
        if (!contains(with.root_srvs, slot)) with.root_srvs.push_back(slot);
        if (v.positions) {
            for (const uint8_t s : {uint8_t(SLOT_INSTANCES + v.k), SLOT_POOL})
                if (!contains(with.root_uavs, s)) with.root_uavs.push_back(s);
        }
    }
    return with;
}

std::string resource_text(native::ResourceType k) {
    switch (k.kind) {
        case native::ResourceKind::Srv: return "Srv";
        case native::ResourceKind::Sampler: return "Sampler";
        case native::ResourceKind::Cbv: return "Cbv";
        case native::ResourceKind::Uav: return "Uav";
        default: return "Other(" + std::to_string(k.n) + ")";
    }
}

// The elements of one signature of a container.
std::vector<emit::SigElement> elements(const dxbc::Container& c, uint32_t part) {
    const dxbc::Part* p = c.part(part);
    return p ? emit::read_signature(p->data) : std::vector<emit::SigElement>{};
}
// One the card makes itself: the numbers of a vertex, an instance, a primitive
// and a sample, a front face, the samples covered, a place in the triangle.
bool of_card(const emit::SigElement& e) {
    return e.kind == 1 || e.kind == 2 || e.kind == 10 || (e.kind >= 12 && e.kind <= 15) || e.kind == 28;
}
std::string element_text(const emit::SigElement& e) {
    std::string s = e.name + std::to_string(e.index) + " (";
    s += e.row ? "register " + std::to_string(*e.row) : std::string("no register");
    s += " from " + std::to_string(e.col) + ", " + std::to_string(e.cols);
    return s + (e.comp == 9 ? " floats)" : e.comp == 5 ? " uints)" : " ints)");
}
// The first of `asked` that `there` does not hold: under its name, of its type,
// at least as wide and, where they meet by place, in its register.
std::string lacking(const std::vector<emit::SigElement>& asked, const std::vector<emit::SigElement>& there, bool by_place,
                    const char* who) {
    const auto named = [](const emit::SigElement& a, const emit::SigElement& b) {
        return a.index == b.index && a.name.size() == b.name.size() &&
               std::equal(a.name.begin(), a.name.end(), b.name.begin(),
                          [](char x, char y) { return (x | 32) == (y | 32); });
    };
    for (const auto& e : asked) {
        if (of_card(e)) continue;
        const auto at = std::find_if(there.begin(), there.end(), [&](const auto& x) { return named(e, x); });
        if (at == there.end()) return who + element_text(e) + ", the other nothing of that name";
        if (at->comp != e.comp || at->cols < e.cols || (by_place && (at->row != e.row || at->col != e.col)))
            return who + element_text(e) + ", the other " + element_text(*at);
    }
    return {};
}

// A refused replacement with a `rects` line: its program's rectangles go
// back to the geometry stage (rects_six).
void refused_rects(std::string_view hash, const File& f) {
    if (!f.rects) return;
    std::lock_guard lock(heap_mutex);
    if (std::find(rects_refused.begin(), rects_refused.end(), hash) == rects_refused.end())
        rects_refused.emplace_back(hash);
}

}  // namespace

const char* stage_name(native::HwStage stage) {
    switch (stage) {
        case native::HwStage::Vs: return "vertex";
        case native::HwStage::Ps: return "pixel";
        case native::HwStage::Cs: return "compute";
        case native::HwStage::Ms: return "mesh";
        default: return nullptr;
    }
}

std::optional<std::string> open() {
    std::call_once(folder_once, [] {
        fs::path dir;
        std::error_code ec;
        // A copy without the folder: every program is the title's own.
        // (No painted stones in this cave. Hunt with the old ones.)
        if (!folder(dir, folder_error) || !fs::is_directory(dir, ec)) {
            folder_error.clear();
            folder_files.emplace();
            info("shaders: the title's own, no folder of replacements here");
            return;
        }
        Files f;
        if (read(dir, f, folder_error)) folder_files = std::move(f);
    });
    if (folder_files) return std::nullopt;
    return folder_error;
}

std::optional<std::filesystem::path> folder_in_use() {
    fs::path dir;
    std::string error;
    return folder(dir, error) ? std::optional(dir) : std::nullopt;
}

std::array<uint8_t, 32> fingerprint() {
    pipeline::Hasher h;
    fs::path dir;
    std::string error;
    if (folder(dir, error)) {
        const std::string d = utf8(dir);
        h.update(reinterpret_cast<const uint8_t*>(d.data()), d.size());
        struct Entry {
            std::string name;
            uint64_t len;
            std::array<uint8_t, 16> changed;  // nanoseconds since 1970 (u128, little-endian)
            bool operator<(const Entry& o) const {
                if (name != o.name) return name < o.name;
                if (len != o.len) return len < o.len;
                return std::lexicographical_compare(changed.rbegin(), changed.rend(), o.changed.rbegin(), o.changed.rend());
            }
        };
        std::vector<Entry> files;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(dir, ec)) {
            std::error_code e2;
            const uint64_t len = e.is_regular_file(e2) ? e.file_size(e2) : 0;
            if (e2) continue;
            const auto t = e.last_write_time(e2);
            if (e2) continue;
            const auto since = std::chrono::clock_cast<std::chrono::system_clock>(t).time_since_epoch();
            const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(since).count();
            if (ns < 0) continue;
            Entry x{utf8(e.path().filename()), len, {}};
            uint64_t v = uint64_t(ns);
            for (int i = 0; i < 8; ++i) x.changed[i] = uint8_t(v >> (8 * i));
            files.push_back(std::move(x));
        }
        std::sort(files.begin(), files.end());
        for (const auto& f : files) {
            h.update(reinterpret_cast<const uint8_t*>(f.name.data()), f.name.size());
            uint8_t len[8];
            for (int i = 0; i < 8; ++i) len[i] = uint8_t(f.len >> (8 * i));
            h.update(len, 8);
            h.update(f.changed.data(), 16);
        }
    }
    return h.finish();
}

std::string misfit(std::string_view stage, std::span<const uint8_t> file, std::span<const uint8_t> translation) {
    try {
        const auto ours = dxbc::Container::parse(file), its = dxbc::Container::parse(translation);
        // (a vertex program's inputs come by name, from the pipeline's list)
        std::string no = lacking(elements(ours, dxbc::ISG1), elements(its, dxbc::ISG1), stage != "vertex", "it reads ");
        for (const uint32_t part : {dxbc::OSG1, dxbc::PSG1})
            if (no.empty()) no = lacking(elements(its, part), elements(ours, part), true, "the translation gives ");
        return no;
    } catch (const ir::Error& e) {
        return "its inputs or outputs cannot be read (" + emit::error_text(e) + ")";
    }
}

std::optional<fs::path> apply(std::string_view hash, std::string_view stage, HostShader& host) {
    const File* f = file(hash, stage, &host);
    if (!f) return std::nullopt;
    const std::string where = " hash=" + std::string(hash) + " stage=" + std::string(stage) + " file=" + utf8(f->path);
    HostShader with = with_views(host, f->views);
    std::string why;
    // The raw buffers the translation reads from root SRVs, a replacement reads through its lists.
    if (!with.table_srvs.empty() && !contains(with.root_srvs, emit::SLOT_SHIFTS))
        with.root_srvs.push_back(emit::SLOT_SHIFTS);
    for (const auto& b : f->bindings) {
        bool undeclared = b.upper < b.lower || b.upper - b.lower >= 256;
        for (uint32_t r = b.lower; !undeclared && r <= b.upper; ++r)
            if (!declared(with, b, r)) undeclared = true;
        if (undeclared) {
            ++refused_count;
            refused_rects(hash, *f);
            warn("shader replacement refused: it binds " + binding_text(b) +
                 ", which the host does not declare for this program (it declares: " + interface_text(with) +
                 "); the translation is used" + where);
            return std::nullopt;
        }
    }
    // A graphics replacement reads its user data past USER_ZERO
    // (shaders/replace/user_rows.hlsli): the word has to be there.
    if (host.stage != native::HwStage::Cs &&
        std::none_of(with.user_data.begin(), with.user_data.end(), [](const UserData& u) {
            return u.root == RootType::Other && u.other == emit::USER_ZERO;
        })) {
        ++refused_count;
        refused_rects(hash, *f);
        warn("shader replacement refused: its program's user data has no zero dword (by_hash::user_zero_table names "
             "the graphics programs with a replacement); the translation is used" + where);
        return std::nullopt;
    }
    // (one that does not translate has nothing to compare)
    if (!host.dxil.empty()) why = misfit(stage, f->bytes, host.dxil);
    if (!why.empty()) {
        ++refused_count;
        refused_rects(hash, *f);
        warn("shader replacement refused: " + why + "; the translation is used" + where);
        return std::nullopt;
    }
    host = std::move(with);
    host.dxil = f->bytes;
    // The replacement's own code says how it reads its views: no place is
    // shown an unsigned twin for it.
    host.half_views.clear();
    host.half_accesses = 0;
    // And it takes every entry of its tables as a view's slot alone: none is
    // named by its bytes' place for it (BYTES_IN_HEAP).
    std::set<std::pair<uint8_t, uint32_t>> slots;
    for (const auto& u : host.user_data)
        if (u.root == RootType::Table) slots.emplace(u.slot, emit::EVERY_ENTRY);
    host.slot_views.assign(slots.begin(), slots.end());
    // Its tables' constants too are read through the lists.
    host.table_cbvs.clear();
    host.table_srvs.clear();
    // (nor are the translation's meetings its)
    host.lds_meetings = {0, 0};
    ++replaced_count;
    if (f->heap) {
        std::lock_guard lock(heap_mutex);
        if (std::find(heap_hashes.begin(), heap_hashes.end(), hash) == heap_hashes.end())
            heap_hashes.emplace_back(hash);
    }
    pipeline::Hasher b3;
    b3.update(f->bytes.data(), f->bytes.size());
    const auto digest = b3.finish();
    char vkd3d[20];
    std::snprintf(vkd3d, sizeof vkd3d, "%016llx", (unsigned long long)fnv1(f->bytes));
    info("shader replaced" + where + " size=" + std::to_string(f->bytes.size()) +
         " blake3=" + hex_bytes(digest.data(), 8) + " vkd3d_hash=" + vkd3d +
         " digest=" + (f->digest_set ? "set (the file's did not match)" : "kept") +
         " structure_views=" + views_text(f->views) + " heap_structures=" + (f->heap ? "true" : "false") +
         " rects_six=" + (f->rects ? "true" : "false") +
         " positions=" + (reads_positions(*f) ? "read" : "not read") + " interface=" + interface_text(host));
    return f->path;
}

void untranslated(std::string_view hash, std::string_view stage) {
    const HostShader none;
    const File* f = file(hash, stage, &none);
    if (!f) return;
    // Its interface from the layout was refused: said there.
    if (f->interface) return;
    ++untranslated_count;
    warn("shader replacement not used: the program does not translate, and its binding interface comes from the "
         "translation hash=" +
         std::string(hash) + " stage=" + std::string(stage) + " file=" + utf8(f->path));
}

bool own_interface(std::string_view hash, std::string_view stage) {
    const File* f = folder_files ? file(hash, stage) : nullptr;
    return f && f->interface.has_value();
}

std::optional<HostShader> without_translation(std::string_view hash, std::string_view stage,
                                              const native::NativeProgram& native) {
    const HostShader none;
    const File* file_ = file(hash, stage, &none);
    if (!file_ || !file_->interface) return std::nullopt;
    const Interface& f = *file_->interface;
    const auto refuse = [&](const std::string& why) -> std::optional<HostShader> {
        ++refused_count;
        warn("shader replacement refused: " + why + " hash=" + std::string(hash) + " stage=" + std::string(stage) +
             " file=" + utf8(file_->path));
        return std::nullopt;
    };
    if (spill::is_spilled(native)) return refuse("it brings its interface and the program has a spilled user-data table");
    HostShader host;
    host.stage = native.stage;
    for (const auto& p : native.layout) {
        switch (p.root) {
            case RootType::Constants:
            case RootType::Table:
                for (uint32_t dword = 0; dword < std::max<uint32_t>(p.sgprs, 1); ++dword) {
                    const uint32_t index = uint32_t(p.user_data) + dword;
                    if (std::none_of(host.user_data.begin(), host.user_data.end(),
                                     [&](const UserData& u) { return u.index == index; })) {
                        UserData u;
                        u.index = index;
                        u.slot = p.slot;
                        u.root = p.root;
                        u.other = p.other;
                        u.dword = dword;
                        host.user_data.push_back(u);
                    }
                }
                break;
            case RootType::Descriptor: {
                std::vector<native::ResourceType> kinds;
                for (const auto& u : native.used)
                    if (u.slot == p.slot && u.root == p.root && u.other == p.other) kinds.push_back(u.kind);
                std::vector<uint8_t>* list = nullptr;
                if (!kinds.empty()) {
                    if (kinds[0].kind == native::ResourceKind::Cbv) list = &host.root_cbvs;
                    else if (kinds[0].kind == native::ResourceKind::Srv) list = &host.root_srvs;
                    else if (kinds[0].kind == native::ResourceKind::Uav) list = &host.root_uavs;
                }
                if (!list) {
                    std::string k = "[";
                    for (size_t i = 0; i < kinds.size(); ++i) k += (i ? ", " : "") + resource_text(kinds[i]);
                    return refuse("root descriptor parameter " + std::to_string(p.slot) + " is read as " + k + "]");
                }
                if (!contains(*list, p.slot)) list->push_back(p.slot);
                break;
            }
            case RootType::ImmediateSampler:
            case RootType::ResourceHeap:
            case RootType::SamplerHeap: break;
            default: return refuse("a layout parameter of kind " + std::to_string(p.other));
        }
    }
    const bool views_in_tables = std::any_of(native.used.begin(), native.used.end(), [](const auto& u) {
        return u.root == RootType::Table && u.kind.kind != native::ResourceKind::Sampler;
    });
    if (views_in_tables) host.root_srvs.push_back(emit::SLOT_TABLES);
    if (f.strides) host.root_srvs.push_back(emit::SLOT_STRIDES);
    // The bytes each raw buffer view of the heap begins early by, as the
    // translation binds them for a program that reads views from tables or
    // the heap.
    if (views_in_tables || f.strides) host.root_srvs.push_back(emit::SLOT_SHIFTS);
    if (f.group_base) {
        const uint32_t index = *f.group_base;
        if (std::any_of(host.user_data.begin(), host.user_data.end(), [&](const UserData& u) { return u.index == index; }))
            return refuse("user-data dword " + std::to_string(index) + " is the layout's and the group base's");
        UserData u;
        u.index = index;
        u.slot = 0;
        u.root = RootType::Other;
        u.other = emit::USER_GROUP_BASE;
        u.dword = 0;
        host.user_data.push_back(u);
    }
    for (const auto& [words, compare] : f.samplers) {
        emit::StaticSampler s = emit::StaticSampler::from_words(words);
        if (compare) s.filter |= 0x80;
        host.samplers.push_back(words);
        host.static_samplers.push_back(s);
    }
    std::stable_sort(host.user_data.begin(), host.user_data.end(),
                     [](const UserData& a, const UserData& b) { return a.index < b.index; });
    ++without_count;
    debug("shader replacement: the replacement's interface is made from the console layout and its .interface file hash=" +
          std::string(hash) + " stage=" + std::string(stage) + " file=" + utf8(file_->path) +
          " interface=" + interface_text(host));
    return host;
}

std::vector<std::pair<std::string, uint8_t>> structure_sources() {
    if (!folder_files) return {};
    return sources;
}

bool heap_structures(std::string_view hash) {
    std::lock_guard lock(heap_mutex);
    return std::find(heap_hashes.begin(), heap_hashes.end(), hash) != heap_hashes.end();
}

bool rects_six(std::string_view hash) {
    if (!folder_files) return false;
    const File* f = file(hash, "vertex");
    if (!f || !f->rects) return false;
    std::lock_guard lock(heap_mutex);
    return std::find(rects_refused.begin(), rects_refused.end(), hash) == rects_refused.end();
}

std::array<uint64_t, 3> counts() { return {replaced_count.load(), refused_count.load(), untranslated_count.load()}; }

void report() {
    const auto [replaced, refused, untranslated] = counts();
    debug("shader replacements since the start: programs replaced, of which without a translation (an interface from "
          "the layout), files refused (when the folder was read or at the program's first use), files for programs "
          "that do not translate replaced=" +
          std::to_string(replaced) + " without_translation=" + std::to_string(without_count.load()) +
          " refused=" + std::to_string(refused) + " untranslated=" + std::to_string(untranslated));
}

}  // namespace vicious::shader::replace
