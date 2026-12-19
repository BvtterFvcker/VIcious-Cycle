// The program's commands (cli.h).
#include "app/cli.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <cwchar>

#include "app/image.h"
#include "app/run.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpupresent.h"
#include "bridge/gpustall.h"
#include "bridge/tracy.h"
#include "core/log.h"
#include "hle/common.h"
#include "vicious_blake3_names.h"
#include "blake3.h"

namespace vicious::app {

namespace {

using image::fail;
using image::utf8;

// The workspace version the start line has always named.
constexpr std::string_view VERSION = "0.1.0";

std::string fmt(const char* format, ...) {
    char out[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(out, sizeof out, format, args);
    va_end(args);
    return out;
}

std::wstring wide(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(size_t(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}

std::optional<std::string> env_var(const std::string& name) {
    const std::wstring w = wide(name);
    const DWORD n = GetEnvironmentVariableW(w.c_str(), nullptr, 0);
    if (n == 0) return std::nullopt;
    std::wstring value(n, L'\0');
    const DWORD got = GetEnvironmentVariableW(w.c_str(), value.data(), n);
    value.resize(got);
    return utf8(fs::path(value));
}

std::string trimmed_lower(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return image::lower(s);
}

std::string trimmed(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return std::string(s);
}

// ---- the switch defaults: on for run and prepare, before the log starts ----

// Switches on by default (VICIOUS_ added), each as a run measured it. A
// switch set by hand stays as set; VICIOUS_DEFAULTS=off applies none.
constexpr std::pair<std::string_view, std::string_view> DEFAULTS[] = {
#ifdef VICIOUS_DIAGNOSTICS
    {"COPY_SLABS", "verify"},
#else
    {"COPY_SLABS", "1"},  // the same without the sampled check of its pieces
#endif
    {"HEAP_AHEAD", "1"},
    {"BUFFER_AHEAD", "1"},
    {"ONE_MAKER", "1"},
    {"VIEW_SHAPES", "1"},
    {"VIEW_FINISH_GUARD", "1"},
    {"RECSET_GUARD", "1"},
#ifdef VICIOUS_DIAGNOSTICS
    {"STALL_STACKS", "report"},  // stops threads for a look at long frames
#endif
    {"KEEP_DRAWN", "1"},
    {"BULK_CORES", "after_warm"},
    {"CARD_WAIT", "1"},
    {"HOOK_CATCH", "1"},
    {"FEED_ON_STALL", "1"},
    {"PRESENT_SIZE", "output"},
    {"SEND_AS_PREPARED", "1"},
    {"FIRST_DRAW", "verify"},
    {"RECORD_SIDE", "1"},
    {"RECORD_SIDE_PARTS", "reserve"},
    {"RECORD_SIDE_POOLS", "wide"},
    {"PATCH_CLZERO", "1"},
    {"PATCH_WAITS", "1"},
    {"INTERP_HIGH_HALF", "1"},
    {"MESH_EXACT", "1"},
    {"AUDIO_PRIORITY", "1"},
    {"AUDIO_BUFFER_MS", "1"},
    {"XMA_HOLD_MS", "1"},
    {"XMA_REFILL", "1"},
    {"READBACK_LOCK", "1"},
    {"FAST_HEAP_TABLES", "1"},
    {"VIEW_STRIPES", "1"},
    {"OPT_VIEW_MIRROR", "1"},
    {"OPT_RELEASE_HELD", "1"},
    {"TEX_MAKE", "ahead"},
    {"TEX_RECYCLE_MB", "0"},
};
// Switches whose code reads them as on when set at all: a 0 or off set by
// hand is unset, so that it means off.
constexpr std::string_view QUIET_OFF[] = {
    "VIEW_FINISH_GUARD", "KEEP_DRAWN", "BULK_CORES",        "CARD_WAIT",     "PRESENT_SIZE",     "SEND_AS_PREPARED",
    "FIRST_DRAW",        "RECORD_SIDE", "RECORD_SIDE_POOLS", "READBACK_LOCK", "FAST_HEAP_TABLES",
};

std::string joined(const std::vector<std::string>& names) {
    if (names.empty()) return "none";
    std::string out;
    for (const std::string& n : names) out += (out.empty() ? "" : " ") + n;
    return out;
}

void set_env(const std::string& name, const std::string& value) {
    // The C runtime's copy and the process's both.
    _wputenv_s(wide(name).c_str(), wide(value).c_str());
}

// The defaults' line, said once the log is up; nothing for other commands.
std::optional<std::string> apply_defaults(const std::vector<std::string>& args) {
    const auto command = std::find_if(args.begin() + (args.empty() ? 0 : 1), args.end(),
                                      [](const std::string& a) { return a.empty() || a[0] != '-'; });
    // shader-pack too: its translator is the one the switches give a run.
    if (command == args.end() || (*command != "run" && *command != "prepare" && *command != "shader-pack"))
        return std::nullopt;
    const auto setting = env_var("VICIOUS_DEFAULTS");
    const bool off = setting && (trimmed_lower(*setting) == "off" || trimmed_lower(*setting) == "0");
    std::vector<std::string> defaulted, kept, cleared;
    for (const auto& [name, value] : DEFAULTS) {
        const std::string var = "VICIOUS_" + std::string(name);
        const auto now = env_var(var);
        if (!now) {
            if (off) continue;
            set_env(var, std::string(value));
            defaulted.push_back(std::string(name) + "=" + std::string(value));
            continue;
        }
        const std::string low = trimmed_lower(*now);
        const bool quiet = std::find(std::begin(QUIET_OFF), std::end(QUIET_OFF), name) != std::end(QUIET_OFF);
        if (!off && quiet && (low == "0" || low == "off")) {
            set_env(var, "");
            cleared.push_back(std::string(name) + "=" + *now);
        } else {
            kept.push_back(std::string(name) + "=" + *now);
        }
    }
    const std::string count = std::to_string(std::size(DEFAULTS));
    if (off) {
        return "defaults (VICIOUS_DEFAULTS=off): none applied, nothing changed (every switch as unset unless set by hand); "
               "of the " +
               count + " default names, set by the user: " + joined(kept);
    }
    return "defaults (VICIOUS_DEFAULTS=" + (setting ? trimmed(*setting) : std::string("unset")) + "): defaulted " +
           std::to_string(defaulted.size()) + " of " + count + ": " + joined(defaulted) +
           "; left as the user set them: " + joined(kept) +
           (cleared.empty() ? std::string() : "; set to 0/off by the user (unset, off): " + joined(cleared));
}

// ---- the start line ----

// A string quoted, with \ and " escaped (the log's form).
std::string debug_quoted(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c;
        }
    }
    return out + "\"";
}

void say_start(const std::vector<std::string>& args) {
    std::string list = "[";
    for (size_t i = 1; i < args.size(); ++i) list += (i > 1 ? ", " : "") + debug_quoted(args[i]);
    list += "]";
    std::string switches = "[";
    if (wchar_t* block = GetEnvironmentStringsW()) {
        bool first = true;
        for (const wchar_t* at = block; *at; at += wcslen(at) + 1) {
            const std::string entry = utf8(fs::path(std::wstring(at)));
            const size_t eq = entry.find('=', 1);
            if (eq == std::string::npos || entry.rfind("VICIOUS_", 0) != 0) continue;
            switches += (first ? "(" : ", (") + debug_quoted(entry.substr(0, eq)) + ", " + debug_quoted(entry.substr(eq + 1)) + ")";
            first = false;
        }
        FreeEnvironmentStringsW(block);
    }
    switches += "]";
    hle::log(hle::Level::Info, "app_main",
             "start: VIcious build version=\"" + std::string(VERSION) + "\" args=" + list + " switches=" + switches);
}

void tracy_start() {
#ifdef VICIOUS_TRACY
    constexpr std::string_view NAME = "vicious-main";
    vicious_tracy_thread_name(NAME.data(), NAME.size());
    const auto wait = env_var("VICIOUS_TRACY_WAIT");
    if (!wait) return;
    char* end = nullptr;
    const double seconds = std::strtod(wait->c_str(), &end);
    if (end == wait->c_str()) return;
    const auto started = std::chrono::steady_clock::now();
    auto elapsed = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count(); };
    std::fprintf(stderr, "tracy: waiting up to %g s for a profiler on 127.0.0.1 (VICIOUS_TRACY_WAIT)\n", seconds);
    while (!vicious_tracy_connected() && elapsed() < seconds) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    std::fprintf(stderr, "tracy: %s after %.1f s\n", vicious_tracy_connected() ? "profiler connected" : "no profiler",
                 elapsed());
#endif
}

// ---- inspect and lib-exports ----

std::string blake3_hex(const std::vector<uint8_t>& data) {
    blake3_hasher h;
    blake3_hasher_init(&h);
    blake3_hasher_update(&h, data.data(), data.size());
    uint8_t out[32];
    blake3_hasher_finalize(&h, out, 32);
    return image::hex(out, 32);
}

const char* yes(bool b) { return b ? "yes" : "no"; }

std::string dll_flags(uint16_t v) {
    const struct {
        uint16_t flag;
        const char* name;
    } names[] = {
        {0x0020, "high-entropy-va"}, {0x0040, "dynamic-base"}, {0x0080, "force-integrity"},
        {0x0100, "nx"},              {0x1000, "appcontainer"}, {0x4000, "cfg"},
    };
    std::string set;
    for (const auto& [flag, name] : names) {
        if (v & flag) set += (set.empty() ? "" : ", ") + std::string(name);
    }
    return set.empty() ? "" : "  (" + set + ")";
}

void list_modules(const std::vector<image::ImportModule>& modules, bool list_imports) {
    for (const image::ImportModule& m : modules) {
        say(fmt("  %-48s %5zu", m.dll.c_str(), m.entries.size()));
        if (list_imports) {
            for (const image::ImportEntry& e : m.entries) say("      " + e.symbol.text());
        }
    }
}

void inspect(const fs::path& file, bool list_imports, bool list_exports) {
    const std::vector<uint8_t> data = image::read_file(file);
    const image::Info info = image::with_context("parsing " + utf8(file), [&] { return image::parse(data); });
    say("file           " + utf8(file));
    say("blake3         " + blake3_hex(data));
    if (info.codeview) say("pdb            " + info.codeview->pdb_path + "  (key " + info.codeview->symbol_key() + ")");
    say(std::string("kind           ") + (info.is_dll() ? "dll" : "exe"));
    say("subsystem      " + std::to_string(info.subsystem) + " (" + info.subsystem_name() + ")");
    say("image base     " + hex0x(info.image_base) + "  size " + hex0x(info.size_of_image));
    say("entry rva      " + hex0x(info.entry_rva));
    say("stack          reserve " + hex0x(info.stack_reserve) + " commit " + hex0x(info.stack_commit));
    say(fmt("dll flags      0x%04x", info.dll_characteristics) + dll_flags(info.dll_characteristics));
    say(std::string("relocations    ") + yes(info.has_relocations) + "   exception table " +
        yes(info.has_exception_table) + "   load config " + yes(info.has_load_config));
    if (info.tls) say("tls            " + std::to_string(info.tls->callback_rvas.size()) + " callback(s)");
    say("\nsections");
    for (const image::Section& s : info.sections) {
        std::string name = s.name;
        while (!name.empty() && name.back() == '\0') name.pop_back();
        say(fmt("  %-8s rva 0x%08x vsize 0x%08x raw 0x%08x flags 0x%08x", name.c_str(), s.rva, s.virtual_size,
                s.file_size, s.characteristics));
    }
    say("\nimports        " + std::to_string(info.import_count()) + " functions from " +
        std::to_string(info.imports.size()) + " DLLs");
    list_modules(info.imports, list_imports);
    if (!info.delay_imports.empty()) {
        say("\ndelay-load imports");
        list_modules(info.delay_imports, list_imports);
    }
    say("\nexports        " + std::to_string(info.exports.size()));
    if (!list_exports) return;
    for (const image::Export& e : info.exports) {
        const std::string name = e.name.value_or("(by ordinal)");
        if (e.forward)
            say(fmt("  %5u  ", unsigned(e.ordinal)) + name + " -> " + *e.forward);
        else if (e.rva)
            say(fmt("  %5u  ", unsigned(e.ordinal)) + name + "  " + hex0x(*e.rva));
        else
            say(fmt("  %5u  ", unsigned(e.ordinal)) + name);
    }
}

void lib_exports(const fs::path& lib, bool list) {
    const std::vector<uint8_t> data = image::read_file(lib);
    const image::Library parsed = image::with_context("parsing " + utf8(lib), [&] { return image::parse_library(data); });
    std::map<std::string, std::vector<std::string>> by_dll;
    for (const image::LibImport& i : parsed.imports) by_dll[image::lower(i.dll)].push_back(i.symbol.text());
    say(std::to_string(parsed.imports.size()) + " exports from " + std::to_string(by_dll.size()) + " DLLs (" +
        std::to_string(parsed.other_members) + " other members)");
    for (const auto& [dll, names] : by_dll) {
        say(fmt("%-60s %5zu", dll.c_str(), names.size()));
        if (list) {
            for (const std::string& n : names) say("    " + n);
        }
    }
}

// ---- census ----

bool looks_like_pe(const fs::path& path) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    char magic[2] = {};
    const bool ok = std::fread(magic, 1, 2, f) == 2 && magic[0] == 'M' && magic[1] == 'Z';
    std::fclose(f);
    return ok;
}

std::vector<fs::path> default_paths(std::vector<fs::path> paths) {
    if (!paths.empty()) return paths;
    const auto game = Config::load().game_dir;
    if (!game) fail("no paths given and VICIOUS_GAME_DIR is not set");
    return {*game};
}

void census(std::vector<fs::path> given, bool strict, bool list_missing) {
    struct DllStats {
        std::set<image::Symbol> functions;
        size_t hle = 0, host = 0, missing = 0;
        std::set<fs::path> images;
    };
    const std::vector<fs::path> paths = default_paths(std::move(given));
    const image::Resolver resolver = image::hle_resolver(strict ? image::HostPolicy::none() : image::HostPolicy::defaults());
    size_t images = 0;
    std::vector<std::pair<fs::path, std::string>> failed;
    std::map<std::string, DllStats> dlls;
    std::map<std::pair<std::string, std::string>, std::set<fs::path>> missing;
    for (const fs::path& root : paths) {
        std::vector<fs::path> files;
        std::error_code ec;
        if (fs::is_regular_file(root, ec)) {
            files.push_back(root);
        } else {
            for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
                 !ec && it != end; it.increment(ec)) {
                std::error_code fe;
                if (it->is_regular_file(fe)) files.push_back(it->path());
            }
        }
        for (const fs::path& path : files) {
            if (!looks_like_pe(path)) continue;
            image::Info info;
            try {
                info = image::parse(image::read_file(path));
            } catch (const std::exception& e) {
                failed.emplace_back(path, e.what());
                continue;
            }
            ++images;
            for (const auto* list : {&info.imports, &info.delay_imports}) {
                for (const image::ImportModule& m : *list) {
                    const std::string key = image::lower(m.dll);
                    DllStats& stats = dlls[key];
                    stats.images.insert(path);
                    for (const image::ImportEntry& e : m.entries) {
                        const auto cls = image::classify(resolver, m.dll, e.symbol);
                        if (!cls) missing[{key, e.symbol.text()}].insert(path);
                        if (!stats.functions.insert(e.symbol).second) continue;
                        if (!cls)
                            ++stats.missing;
                        else if (*cls == image::Provenance::Hle)
                            ++stats.hle;
                        else
                            ++stats.host;
                    }
                }
            }
        }
    }
    say(std::to_string(images) + " images scanned, " + std::to_string(failed.size()) + " unreadable");
    for (const auto& [p, e] : failed) say("  skipped " + utf8(p) + ": " + e);
    say(fmt("\n%-56s %6s %6s %6s %8s %7s", "dll", "funcs", "hle", "host", "missing", "images"));
    size_t f = 0, h = 0, o = 0, m = 0;
    for (const auto& [dll, s] : dlls) {
        say(fmt("%-56s %6zu %6zu %6zu %8zu %7zu", dll.c_str(), s.functions.size(), s.hle, s.host, s.missing,
                s.images.size()));
        f += s.functions.size();
        h += s.hle;
        o += s.host;
        m += s.missing;
    }
    say(fmt("%-56s %6zu %6zu %6zu %8zu", "TOTAL", f, h, o, m));
    if (!list_missing) return;
    std::vector<std::pair<std::pair<std::string, std::string>, size_t>> rows;
    for (const auto& [key, users] : missing) rows.emplace_back(key, users.size());
    std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    say("\nmissing (by number of images using it)");
    for (const auto& [key, users] : rows) say(fmt("  %4zu  ", users) + key.first + "!" + key.second);
}

// ---- prepare ----

// `list`: the folder of the package's pipeline list; `game`: the title's
// folder, whose files hold the shaders it names.
void prepare(const std::optional<fs::path>& list, const std::optional<fs::path>& game) {
    const auto began = std::chrono::steady_clock::now();
    const Config cfg = Config::load();
    const fs::path shaders = cfg.cache_subdir("shaders");
    const fs::path pipelines = cfg.cache_subdir("pipelines");
    open_shaders(shaders);
    say("Prepare: shaders and pipelines (" + utf8(pipelines) + ")");
    if (list && game) {
        std::fflush(stdout);
        vicious_gpu_pipeline_fill_lists(list->c_str(), game->c_str());
    }
    uint64_t counts[2] = {};
    vicious_gpu_pipeline_prepare(
        [](void*, uint64_t made, uint64_t of) {
            const uint64_t percent = of == 0 ? 100 : made * 100 / of;
            std::printf("\rPrepare: %llu / %llu pipelines (%llu%%)   ", static_cast<unsigned long long>(made),
                        static_cast<unsigned long long>(of), static_cast<unsigned long long>(percent));
            std::fflush(stdout);
        },
        nullptr, counts);
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    say("");
    say(fmt("Prepare: done, %llu pipelines of %llu listed creations in %.1f s", static_cast<unsigned long long>(counts[1]),
            static_cast<unsigned long long>(counts[0]), s));
    hle::log(hle::Level::Info, "app_prepare",
             "prepare: every listed pipeline is made listed=" + std::to_string(counts[0]) +
                 " made=" + std::to_string(counts[1]) + fmt(" s=%.1f", s));
    // Everything Prepare keeps is written by now (the blobs drained, the
    // index, the sweep). The end-of-run lines, the log flushed, and the
    // process ends here with code 0: the C runtime's teardown would free its
    // tables one by one while the translator's report threads, woken every
    // 20 s, still read them (no loader ends them in a Prepare), an access
    // violation at exit; it would also spend seconds freeing gigabytes.
    vicious_gpu_stall_exit_summaries();
    core::log_flush();
    std::fflush(stdout);
    std::fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 0);
}

// ---- config ----

void show_config() {
    const Config cfg = Config::load();
    std::string game = "(not set)";
    if (cfg.game_dir) {
        std::error_code ec;
        game = utf8(*cfg.game_dir) + (fs::exists(*cfg.game_dir, ec) ? "" : "  (does not exist)");
    }
    say("game_dir    : " + game);
    say("cache_dir   : " + utf8(cfg.cache_dir));
    say("data_dir    : " + utf8(cfg.data_dir));
    std::vector<fs::path> all;
    if (cfg.game_dir) all.push_back(*cfg.game_dir);
    all.push_back(cfg.cache_dir);
    all.push_back(cfg.data_dir);
    for (const fs::path& p : all) {
        if (const auto why = inside_repo(p)) say("POLICY VIOLATION: " + *why);
    }
}

// ---- the command line ----

struct Usage : std::runtime_error {
    using std::runtime_error::runtime_error;
};

constexpr const char* HELP =
    "Run an Xbox Series title natively on Windows\n\n"
    "Usage: vicious <COMMAND>\n\n"
    "Commands:\n"
    "  inspect      Print what a PE file holds: headers, sections, imports, exports\n"
    "  census       Count the imports of every PE under the paths, by where they would come from\n"
    "  lib-exports  List the exports an import library declares, by DLL\n"
    "  prepare      Make every listed pipeline before a run (the launcher's step)\n"
    "  shader-pack  Pack a cache's translated shaders into one file (a package's shaders.pack)\n"
    "  run          Prepare, map, bind and start the title\n"
    "  config       Show the folders in use\n"
    "  settings     List the title's settings and its settings file (the launcher's rows)\n"
    "  nvprofile    Set the NVIDIA driver profile for vicious.exe\n\n"
    "Options:\n"
    "  -h, --help     Print help\n"
    "  -V, --version  Print version\n";

struct Args {
    std::vector<std::string> positional;
    std::map<std::string, std::string> values;
    std::set<std::string> flags;
    std::vector<std::string> last;  // after --
};

// The command's own arguments: `flags` take no value, `valued` one.
Args parse_args(const std::vector<std::string>& in, size_t from, const std::set<std::string>& flags,
                const std::set<std::string>& valued) {
    Args out;
    for (size_t i = from; i < in.size(); ++i) {
        const std::string& a = in[i];
        if (a == "--") {
            out.last.assign(in.begin() + i + 1, in.end());
            break;
        }
        if (a.rfind("--", 0) == 0) {
            std::string name = a.substr(2), value;
            const size_t eq = name.find('=');
            const bool has_value = eq != std::string::npos;
            if (has_value) {
                value = name.substr(eq + 1);
                name.resize(eq);
            }
            if (flags.count(name) && !has_value) {
                out.flags.insert(name);
            } else if (valued.count(name)) {
                if (!has_value) {
                    if (i + 1 >= in.size()) throw Usage("a value is required for '--" + name + "' but none was supplied");
                    value = in[++i];
                }
                out.values[name] = value;
            } else {
                throw Usage("unexpected argument '" + a + "' found");
            }
            continue;
        }
        out.positional.push_back(a);
    }
    return out;
}

uint64_t number(const std::string& name, const std::string& text) {
    char* end = nullptr;
    const unsigned long long v = std::strtoull(text.c_str(), &end, 10);
    if (text.empty() || *end || text[0] == '-') throw Usage("invalid value '" + text + "' for '--" + name + "'");
    return v;
}

int command(const std::vector<std::string>& args) {
    if (args.size() < 2) throw Usage("'vicious' requires a subcommand but one was not provided");
    const std::string& cmd = args[1];
    if (cmd == "-h" || cmd == "--help" || cmd == "help") {
        std::fputs(HELP, stdout);
        return 0;
    }
    if (cmd == "-V" || cmd == "--version") {
        say("vicious " + std::string(VERSION));
        return 0;
    }
    auto one = [&](const Args& a, const char* what) -> fs::path {
        if (a.positional.size() != 1) throw Usage(std::string("the argument '<") + what + ">' is required once");
        return image::path_of(a.positional[0]);
    };
    if (cmd == "inspect") {
        const Args a = parse_args(args, 2, {"imports", "exports"}, {});
        inspect(one(a, "FILE"), a.flags.count("imports") != 0, a.flags.count("exports") != 0);
    } else if (cmd == "census") {
        const Args a = parse_args(args, 2, {"strict", "missing"}, {});
        std::vector<fs::path> paths;
        for (const std::string& p : a.positional) paths.push_back(image::path_of(p));
        census(std::move(paths), a.flags.count("strict") != 0, a.flags.count("missing") != 0);
    } else if (cmd == "lib-exports") {
        const Args a = parse_args(args, 2, {"list"}, {});
        lib_exports(one(a, "LIB"), a.flags.count("list") != 0);
    } else if (cmd == "prepare") {
        const Args a = parse_args(args, 2, {}, {"pipeline-list", "game"});
        if (!a.positional.empty()) throw Usage("unexpected argument '" + a.positional[0] + "' found");
        std::optional<fs::path> list, game;
        if (const auto it = a.values.find("pipeline-list"); it != a.values.end()) list = image::path_of(it->second);
        if (const auto it = a.values.find("game"); it != a.values.end()) game = image::path_of(it->second);
        prepare(list, game);
    } else if (cmd == "shader-pack") {
        const Args a = parse_args(args, 2, {}, {});
        if (a.positional.size() != 2) throw Usage("the arguments '<FOLDER>' and '<FILE>' are required");
        const std::wstring folder = image::path_of(a.positional[0]).native();
        const std::wstring file = image::path_of(a.positional[1]).native();
        uint64_t counts[2] = {};
        const int r = vicious_gpu_shader_pack_write(reinterpret_cast<const uint16_t*>(folder.data()), folder.size(),
                                                    reinterpret_cast<const uint16_t*>(file.data()), file.size(), counts);
        if (r == 1) throw std::runtime_error("no translated shaders in " + a.positional[0]);
        if (r != 0) throw std::runtime_error("could not write " + a.positional[1]);
        std::printf("packed %llu translated shaders, %llu MB, into %s\n", (unsigned long long)counts[0],
                    (unsigned long long)(counts[1] >> 20), a.positional[1].c_str());
    } else if (cmd == "run") {
        const Args a = parse_args(args, 2, {"strict", "execute"},
                                  {"unimplemented", "console", "stream-budget", "card-budget"});
        RunArgs r;
        r.exe = one(a, "EXE");
        r.strict = a.flags.count("strict") != 0;
        r.execute = a.flags.count("execute") != 0;
        if (const auto it = a.values.find("unimplemented"); it != a.values.end()) {
            if (it->second == "trap")
                r.unimplemented = image::Unimplemented::Trap;
            else if (it->second == "zero")
                r.unimplemented = image::Unimplemented::Zero;
            else
                throw Usage("invalid value '" + it->second + "' for '--unimplemented' [possible values: trap, zero]");
        }
        if (const auto it = a.values.find("console"); it != a.values.end()) {
            if (it->second == "series-x")
                r.series_s = false;
            else if (it->second == "series-s")
                r.series_s = true;
            else
                throw Usage("invalid value '" + it->second + "' for '--console' [possible values: series-x, series-s]");
        }
        if (const auto it = a.values.find("stream-budget"); it != a.values.end())
            r.stream_budget = number("stream-budget", it->second);
        if (const auto it = a.values.find("card-budget"); it != a.values.end())
            r.card_budget = number("card-budget", it->second);
        r.title_args = a.last;
        run(r);
    } else if (cmd == "settings") {
        const Args a = parse_args(args, 2, {}, {"console"});
        int32_t console = -1;
        if (const auto it = a.values.find("console"); it != a.values.end()) {
            if (it->second == "series-x")
                console = 0;
            else if (it->second == "series-s")
                console = 1;
            else
                throw Usage("invalid value '" + it->second + "' for '--console' [possible values: series-x, series-s]");
        }
        list_settings(one(a, "EXE"), console);
    } else if (cmd == "config") {
        parse_args(args, 2, {}, {});
        show_config();
    } else if (cmd == "nvprofile") {
        return vicious_gpu_nvprofile_command();
    } else {
        throw Usage("unrecognized subcommand '" + cmd + "'");
    }
    return 0;
}

}  // namespace

int app_main(int argc, const char* const* argv) {
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) args.emplace_back(argv[i] ? argv[i] : "");
    const std::optional<std::string> defaulted = apply_defaults(args);
    vicious::core::log_start();
    if (defaulted) hle::log(hle::Level::Info, "app_defaults", *defaulted);
    say_start(args);
    tracy_start();
    try {
        return command(args);
    } catch (const Usage& e) {
        std::fprintf(stderr, "error: %s\n\nFor more information, try '--help'.\n", e.what());
        return 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
        return 1;
    }
}

}  // namespace vicious::app
