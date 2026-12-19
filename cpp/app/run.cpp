// `vicious run` (run.h).
#include "app/run.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

#include "app/copyback.h"
#include "app/heapevents.h"
#include "app/hooks.h"
#include "app/mips.h"
#include "app/pieces.h"
#include "app/recordpool.h"
#include "app/subrender.h"
#include "app/title.h"
#include "app/logmark.h"
#include "app/jobwake.h"
#include "app/simsample.h"
#include "app/titlecpu.h"
#include "bridge/core.h"
#include "bridge/game.h"
#include "bridge/gpu.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpupresent.h"
#include "bridge/gpurt.h"
#include "bridge/gpustall.h"
#include "bridge/hle.h"
#include "bridge/loader.h"
#include "bridge/translator.h"
#include "core/pad.h"
#include "hle/common.h"
#include "hle/runtime.h"

// cpp\app\allocator.cpp (in the exe itself).
extern "C" bool vicious_allocator_start();

namespace vicious::app {

namespace {

using image::fail;
using image::Loaded;
using image::Named;
using image::utf8;

constexpr std::string_view TARGET = "app_run";

void warn(const std::string& text) { hle::log(hle::Level::Warn, TARGET, text); }
void info(const std::string& text) { hle::log(hle::Level::Info, TARGET, text); }
void debug(const std::string& text) { hle::log(hle::Level::Debug, TARGET, text); }

std::wstring wide_of(const fs::path& p) { return p.native(); }
const uint16_t* u16(const std::wstring& w) { return reinterpret_cast<const uint16_t*>(w.data()); }

std::optional<fs::path> core_dir(int32_t which) {
    std::string out(1024, '\0');
    for (;;) {
        const size_t n = vicious_core_dir(which, out.data(), out.size());
        if (n == 0) return std::nullopt;
        if (n <= out.size()) {
            out.resize(n);
            return image::path_of(out);
        }
        out.resize(n);
    }
}

[[noreturn]] void no_dir() {
    char out[256];
    const size_t n = vicious_core_dir_error(out, sizeof out);
    fail(std::string(out, std::min<size_t>(n, sizeof out)));
}

fs::path subdir(const fs::path& root, const std::string& sub) {
    const std::string r = utf8(root);
    std::string out(4096, '\0');
    size_t n = 0;
    const int32_t ok = vicious_core_subdir(r.data(), r.size(), sub.data(), sub.size(), out.data(), out.size(), &n);
    out.resize(n);
    if (ok == 0) fail(out);
    return image::path_of(out);
}

void set_image_path(uintptr_t base, const fs::path& path) {
    const std::wstring w = wide_of(path);
    vicious_hle_set_image_path(base, u16(w), w.size());
}

void mount_at(wchar_t letter, const fs::path& root) {
    const std::wstring w = wide_of(root);
    vicious_hle_files_mount_at(uint16_t(letter), u16(w), w.size());
}

std::string hex8(uint32_t v) {
    char out[16];
    std::snprintf(out, sizeof out, "%08X", v);
    return out;
}

std::string text_of(const uint8_t* p, size_t n) { return p ? std::string(reinterpret_cast<const char*>(p), n) : ""; }

// A text a C++ export gave back, as an error.
void install_result(const char* text, size_t len) {
    if (text) fail(std::string(text, len));
}

using AppHook = void (*)(const char*, size_t, size_t);
void app_hook(AppHook hook, const std::string& hash, uintptr_t base) { hook(hash.data(), hash.size(), base); }

using AppInstall = const char* (*)(const char*, size_t, size_t, size_t*);
void app_install(AppInstall install, const std::string& hash, uintptr_t base) {
    size_t len = 0;
    install_result(install(hash.data(), hash.size(), base, &len), len);
}

void stream_pager(const std::string& hash, uintptr_t base, uint64_t budget) {
    size_t len = 0;
    install_result(vicious_app_hooks_stream_pager(hash.data(), hash.size(), base, budget, &len), len);
}

// Before the title starts, from the blobs Prepare left: the compute pipelines
// and the graphics pipelines earlier runs drew made and kept, the others left
// on disk until a draw asks for one; the count in the console window.
void load_drawn() {
    const auto began = std::chrono::steady_clock::now();
    HANDLE out = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                             nullptr);
    auto write = [&](const std::string& text) {
        if (out == INVALID_HANDLE_VALUE) return;
        DWORD wrote = 0;
        WriteFile(out, text.data(), DWORD(text.size()), &wrote, nullptr);
    };
    struct Ctx {
        decltype(write)* write;
    } ctx{&write};
    uint64_t counts[2] = {};
    vicious_gpu_pipeline_load_drawn(
        [](void* c, uint64_t made, uint64_t of) {
            const uint64_t percent = of == 0 ? 100 : made * 100 / of;
            (*static_cast<Ctx*>(c)->write)("\rLoading pipelines: " + std::to_string(made) + " / " +
                                            std::to_string(of) + " (" + std::to_string(percent) + "%)   ");
        },
        &ctx, counts);
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    char secs[32];
    std::snprintf(secs, sizeof secs, "%.1f", s);
    write("\nLoading pipelines: done, " + std::to_string(counts[1]) + " in " + secs + " s; starting the game\r\n");
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    info(std::string("load drawn: compute pipelines and those earlier runs drew made and kept before the title, "
                     "the others left on disk") +
         " listed=" + std::to_string(counts[0]) + " made=" + std::to_string(counts[1]) + " s=" + secs);
}

// The UI pool sized for the output: two 4K surfaces and two of the output's
// size, in 2 MB steps (the stock pool holds 4K's alone).
void back_buffer_pool_check(uintptr_t base) {
    uint32_t w = 0, h = 0;
    if (vicious_hle_options_output_size(&w, &h) == 0 || (w == 3840 && h == 2160)) return;
    auto surface = [](uint64_t w, uint64_t h) { return ((w + 127) / 128) * ((h + 127) / 128) * 0x10000; };
    const uint64_t pool = (2 * surface(3840, 2160) + 2 * surface(w, h) + 0x1FFFFF) / 0x200000 * 0x200000;
    if (pool > UINT32_MAX) return;
    bool ok = true;
    const struct {
        size_t rva;
        uint8_t op;
        uint32_t stock;
    } sites[] = {{0x247ad45, 0xb8, 0x05200000}, {0x247ad4a, 0xb9, 0x04000000}};
    for (const auto& s : sites) {
        uint8_t old[5] = {s.op}, now[5] = {s.op};
        std::memcpy(old + 1, &s.stock, 4);
        const uint32_t p = uint32_t(pool);
        std::memcpy(now + 1, &p, 4);
        // The bytes are compared before the write (one whole instruction of
        // the same length), and the title does not run yet.
        uintptr_t value = 0;
        if (const int32_t code = vicious_loader_patch(base + s.rva, old, 5, now, 5, &value); code != 0) {
            warn("ui pool: title+" + hex0x(s.rva) + " left as it is: " + hle::detour_error_text(code, value));
            ok = false;
        }
    }
    if (ok) {
        info("ui pool: sized " + hex0x(pool) + " bytes for a " + std::to_string(w) + "x" + std::to_string(h) +
             " output (stock 0x5200000 / 0x4000000)");
    }
}

// The title's ray-tracing structure builder pointed at ours (cpp\gpu\rt).
void bvh_builder(const Loaded& image, const std::string& hash) {
    constexpr std::string_view DLL = "xboxbvhbuilder";
    constexpr std::string_view PREBUILD = "?GetRaytracingAccelerationStructurePrebuildInfo@XboxBvhBuilder@@";
    const std::pair<std::string_view, uintptr_t> imports[] = {
        {PREBUILD, reinterpret_cast<uintptr_t>(&vicious_gpu_bvh_prebuild)},
        {"?BuildRaytracingAccelerationStructureBatched2X@XboxBvhBuilder@@",
         reinterpret_cast<uintptr_t>(&vicious_gpu_bvh_build)},
        {"?RehydrateRaytracingAccelerationStructureBatched2X@XboxBvhBuilder@@",
         reinterpret_cast<uintptr_t>(&vicious_gpu_bvh_rehydrate)},
        {"?CopyRaytracingAccelerationStructure@XboxBvhBuilder@@", reinterpret_cast<uintptr_t>(&vicious_gpu_bvh_copy)},
    };
    for (const auto& [symbol, entry] : imports) {
        const auto bound = image.bound_import(DLL, symbol);
        if (!bound || bound->second == 0) {
            warn("hook: none for the ray-tracing structure builder: no bound import " + std::string(symbol));
            return;
        }
    }
    if (vicious_app_hooks_bvh_memory(hash.data(), hash.size(), image.base) == 0) {
        warn("hook: none for the ray-tracing structure builder: its structure memory's functions are not detoured");
        return;
    }
    uintptr_t console_prebuild = 0;
    for (const auto& [symbol, entry] : imports) {
        const auto bound = image.bound_import(DLL, symbol);
        if (bound) image.write_slots({{bound->first, entry}});
        if (symbol == PREBUILD) console_prebuild = bound ? bound->second : 0;
        debug("hook: " + std::string(symbol) + " (host ray tracing)");
    }
    vicious_gpu_bvh_now_hooked(console_prebuild);
}

void text_into_string(void* ctx, const uint8_t* text, size_t len) { *static_cast<std::string*>(ctx) = text_of(text, len); }
void text_into_list(void* ctx, const uint8_t* text, size_t len) {
    static_cast<std::vector<std::string>*>(ctx)->push_back(text_of(text, len));
}

void say_dlss_not_used(const std::string& why) {
    say("dlss           not used: " + why);
    vicious_gpu_dlss_not_used(reinterpret_cast<const uint8_t*>(why.data()), why.size());
}

// DLSS in place of the title's upscaler (cpp\gpu\present\dlss.cpp): whether
// it is wanted, why it is not there, its preparation and the four FidelityFX
// calls the title's imports are pointed at; DLSS frame generation's
// preparation (cpp\gpu\present\dlssfg.cpp).
void dlss(const std::string& hash, const Loaded& image) {
    if (vicious_gpu_dlss_wanted() == 0) return;
    constexpr std::string_view DLL = "amd_fidelityfx_loader_xbox";
    const vicious_game_hooks_hooks* h = hooks_for(hash);
    if (!h || !h->upscaler_mode.some) {
        say_dlss_not_used("no hooks for this build (the upscaler's pick)");
        return;
    }
    const std::pair<std::string_view, uintptr_t> imports[] = {
        {"ffxCreateContext", reinterpret_cast<uintptr_t>(&vicious_gpu_dlss_create_context)},
        {"ffxDestroyContext", reinterpret_cast<uintptr_t>(&vicious_gpu_dlss_destroy_context)},
        {"ffxDispatch", reinterpret_cast<uintptr_t>(&vicious_gpu_dlss_dispatch)},
        {"ffxQuery", reinterpret_cast<uintptr_t>(&vicious_gpu_dlss_query)},
    };
    for (const auto& [symbol, entry] : imports) {
        if (!image.bound_import(DLL, symbol)) {
            say_dlss_not_used("no import " + std::string(symbol));
            return;
        }
    }
    std::string line;
    if (vicious_gpu_dlss_prepare(text_into_string, &line) != 0) {
        say("dlss           DLSS: " + line);
    } else {
        say("dlss           DLSS not there: " + line);
        vicious_gpu_dlss_missing(reinterpret_cast<const uint8_t*>(line.data()), line.size());
        say_dlss_not_used("DLSS is not there");
        return;
    }
    // The imports first: only the FidelityFX path calls them, and it is not
    // taken until the pick is detoured. The console's FidelityFX code is
    // never called.
    for (const auto& [symbol, entry] : imports) {
        if (const auto bound = image.bound_import(DLL, symbol)) image.write_slots({{bound->first, entry}});
        debug("hook: " + std::string(symbol) + " (VICIOUS_UPSCALER)");
    }
    if (vicious_app_hooks_upscaler_mode(hash.data(), hash.size(), image.base) != 0) {
        // Frame generation goes by the upscaler dispatch's inputs.
        vicious_app_hooks_camera_source(hash.data(), hash.size(), image.base);
        // DLSS frame generation's answer, where Streamline is set up.
        std::vector<std::string> lines;
        vicious_gpu_dlssfg_prepare(text_into_list, &lines);
        for (const std::string& l : lines) say("dlss           " + l);
    }
}

// The game's key prompts drawn as key caps; why they were not.
std::optional<std::string> prompts_install(const Loaded& image) {
    try {
        constexpr uint32_t MOVIE_ADDRESS_BUILDER = 0x62f3388;  // pointer
        constexpr uint32_t STRING_ASSIGN = 0xebba60;           // code
        const uintptr_t assign_string = image.code_address(STRING_ASSIGN);
        const uintptr_t build_address = image.read_pointer(MOVIE_ADDRESS_BUILDER);
        const uint64_t offset = build_address - image.base;
        if (build_address < image.base || offset > UINT32_MAX) return "the pointer does not lead to code of the image";
        try {
            image.code_address(uint32_t(offset));
        } catch (const std::exception&) {
            return "the pointer does not lead to code of the image";
        }
        if (vicious_game_prompts_place(build_address, assign_string, 0) == 0) return "the hook is already placed";
        image.write_pointer(MOVIE_ADDRESS_BUILDER, vicious_game_prompts_hook());
        return std::nullopt;
    } catch (const std::exception& e) {
        return std::string(e.what());
    }
}

// Mouse and keyboard: key caps in place of the title's gamepad button
// prompts, with bindings.ini's keys (options.ini keyboard=on) or, for
// VICIOUS_KEYBOARD=1's own look, the stand-in pad's; and that look's hook.
// The Button pictures setting (key_icons) shows the caps or the gamepad's.
void keyboard_and_mouse(const std::string& hash, const Loaded& image) {
    using core::pad::Control;
    const bool look = vicious_hle_keyboard_look_enabled() != 0;
    const bool bound = vicious_hle_mnk_bound_keys(0, nullptr, 0) >= 0;
    // PlayStation symbols need neither: they go in for the pad alone.
    const bool playstation = vicious_game_prompts_playstation() != 0;
    if (!look && !bound && !playstation) return;
    if (!image::same_name(hash, "b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93")) {
        say("mouse          not this build of the title: no mouse look or key prompts");
        return;
    }
    // bindings.ini's keys for each control (a control it binds nothing to
    // keeps the gamepad's picture); else the triggers are the mouse buttons
    // and the rest the stand-in pad's keys.
    std::vector<std::vector<uint8_t>> keys(static_cast<size_t>(Control::Count));
    std::vector<vicious_game_prompts_bound> rows;
    for (uint32_t c = 0; c < uint32_t(Control::Count); ++c) {
        const Control control = Control(c);
        if (bound) {
            uint8_t k[8];
            const int32_t n = vicious_hle_mnk_bound_keys(c, k, sizeof k);
            if (n > 0) keys[c].assign(k, k + n);
        } else {
            keys[c].push_back(control == Control::RightTrigger  ? 0x01
                              : control == Control::LeftTrigger ? 0x02
                                                                : core::pad::fallback_key(control));
        }
        if (!keys[c].empty()) rows.push_back({uint8_t(c), keys[c].data(), keys[c].size()});
    }
    vicious_game_prompts_use_bound_keys(rows.data(), rows.size());
    const std::string from = playstation ? std::string("PlayStation symbols")
                             : bound     ? "bindings.ini's keys for " + std::to_string(rows.size()) + " controls"
                                         : std::string("the stand-in pad's keys");
    if (const auto refused = prompts_install(image))
        say("prompts        gamepad pictures: " + *refused);
    else
        say("prompts        button icons: hook placed (" + from + ")");
    if (look) vicious_hle_keyboard_look_install(image.base);
}

bool title_dll(const image::HostPolicy& host, const std::string& dll) {
    return !host.allows(dll) && !image::hle_serves(dll);
}

void show(const std::string& name, const image::BindReport& report) {
    say("bound          " + name + ": " + std::to_string(report.hle) + " hle, " + std::to_string(report.host) +
        " host, " + std::to_string(report.title) + " title, " + std::to_string(report.missing.size()) + " missing");
    for (const image::Missing& m : report.missing) say("  missing      " + m.dll + "!" + m.symbol);
}

// The title's own DLL loads while it runs (LoadLibrary): mapped, bound and
// attached the way the loader does at start. One thread at a time; a
// DllMain that loads another DLL re-enters on its own thread.
class LateDlls {
public:
    LateDlls(image::HostPolicy host, fs::path title_dir, fs::path cache_dir, image::Unimplemented policy, Named mapped)
        : host_(std::move(host)),
          title_dir_(std::move(title_dir)),
          cache_dir_(std::move(cache_dir)),
          policy_(policy),
          mapped_(std::move(mapped)) {}

    std::optional<uintptr_t> load(const std::string& file) {
        Hold hold(*this);
        if (const auto base = hle::image_named(file)) return base;
        Named fresh;
        {
            std::lock_guard lock(mapped_lock_);
            const image::Wanted wanted = [&](const std::string& dll) {
                return title_dll(host_, dll) && !hle::image_named(dll);
            };
            fresh = image::load_title_dll(file, title_dir_, cache_dir_, wanted);
            const image::Resolver old = image::with_title_dlls(image::hle_resolver(host_), &mapped_);
            const image::Resolver resolver = image::with_title_dlls(old, &fresh);
            for (const auto& [name, dll] : fresh) {
                say("title dll      " + name + " at " + hex0x(dll.base) + " (loaded by the title)");
                show(name, dll.bind_imports(resolver, policy_));
                set_image_path(dll.base, title_dir_ / image::path_of(name));
            }
            // Visible before their DllMains run, which may load more.
            mapped_.insert(mapped_.end(), fresh.begin(), fresh.end());
        }
        for (size_t i = 0; i < fresh.size(); ++i) {
            try {
                fresh[i].second.attach();  // bound above, dependencies attached first
            } catch (const std::exception& e) {
                const std::string error = "attaching " + fresh[i].first + ": " + e.what();
                // As LoadLibrary does when a DllMain fails: detach what this
                // load attached (the failed one too) and unmap all of it.
                {
                    std::lock_guard lock(mapped_lock_);
                    std::erase_if(mapped_, [&](const auto& m) {
                        return std::any_of(fresh.begin(), fresh.end(),
                                           [&](const auto& f) { return f.second.base == m.second.base; });
                    });
                }
                for (size_t done = i + 1; done-- > 0;) fresh[done].second.detach();
                for (const auto& [name, dll] : fresh) {
                    vicious_hle_forget_image(dll.base);
                    dll.unload();
                }
                fail(error);
            }
        }
        if (fresh.empty()) return std::nullopt;
        return fresh.back().second.base;
    }

private:
    // The loader lock: one thread at a time, the same thread again at once.
    struct Hold {
        LateDlls& o;
        explicit Hold(LateDlls& owner) : o(owner) {
            std::unique_lock lock(o.owner_lock_);
            const DWORD me = GetCurrentThreadId();
            o.free_.wait(lock, [&] { return o.owner_ == 0 || o.owner_ == me; });
            o.owner_ = me;
            ++o.depth_;
        }
        ~Hold() {
            std::lock_guard lock(o.owner_lock_);
            if (--o.depth_ == 0) {
                o.owner_ = 0;
                o.free_.notify_one();
            }
        }
    };

    image::HostPolicy host_;
    fs::path title_dir_;
    fs::path cache_dir_;
    image::Unimplemented policy_;
    std::mutex mapped_lock_;
    Named mapped_;
    std::mutex owner_lock_;
    std::condition_variable free_;
    DWORD owner_ = 0;
    size_t depth_ = 0;
};

struct MainThread {
    uintptr_t base = 0;
    std::vector<uintptr_t> dlls;
    const Named* names = nullptr;
    int32_t code = 0;
    size_t failed = 0;
    uint32_t exit_code = 0;
};

DWORD WINAPI title_main(void* p) {
    auto* m = static_cast<MainThread*>(p);
    SetThreadDescription(GetCurrentThread(), L"title-main");
    vicious_hle_placement_title_thread();
#ifdef VICIOUS_DIAGNOSTICS
    vicious_loader_tls_watch_arm();
#endif
    m->code = vicious_loader_start(m->base, m->dlls.data(), m->dlls.size(), &m->failed, &m->exit_code);
    return 0;
}

}  // namespace

void say(const std::string& line) {
    std::fwrite(line.data(), 1, line.size(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

std::string hex0x(uint64_t v) {
    char out[24];
    std::snprintf(out, sizeof out, "0x%llx", static_cast<unsigned long long>(v));
    return out;
}

Config Config::load() {
    Config c;
    const auto cache = core_dir(1);
    if (!cache) no_dir();
    const auto data = core_dir(2);
    if (!data) no_dir();
    c.game_dir = core_dir(0);
    c.cache_dir = *cache;
    c.data_dir = *data;
    return c;
}

fs::path Config::cache_subdir(const std::string& sub) const { return subdir(cache_dir, sub); }
fs::path Config::data_subdir(const std::string& sub) const { return subdir(data_dir, sub); }

std::optional<std::string> inside_repo(const fs::path& p) {
    const std::string text = utf8(p);
    char why[1024];
    size_t len = 0;
    if (vicious_core_outside_repo(text.data(), text.size(), why, sizeof why, &len) == 1) return std::nullopt;
    return std::string(why, len);
}

void open_shaders(const fs::path& shaders) {
    const std::wstring pipelines = wide_of(shaders.parent_path() / L"pipelines");
    vicious_gpu_pipeline_use_pipeline_cache(u16(pipelines), pipelines.size());
    const std::wstring dir = wide_of(shaders);
    vicious_gpu_shader_cache_use(u16(dir), dir.size());
    // Our replacement shaders, before the title starts.
    ViciousBytes error{};
    if (vicious_replace_open(&error) == 0) {
        std::string text = error.data ? std::string(reinterpret_cast<const char*>(error.data), error.len) : "";
        if (error.data) vicious_translator_free(error);
        fail(text);
    }
}

void list_settings(const fs::path& exe, int32_t console) {
    const Config cfg = Config::load();
    const fs::path title_dir = exe.has_parent_path() ? exe.parent_path() : fs::path(L".");
    // The same title id, and so the same folder, as a run of `exe` has.
    std::string manifest;
    try {
        const std::vector<uint8_t> bytes = image::read_file(title_dir / L"MicrosoftGame.config");
        manifest.assign(bytes.begin(), bytes.end());
    } catch (const std::exception&) {
    }
    const hle::Title title = hle::from_manifest(manifest);
    const fs::path storage = cfg.data_subdir(hex8(title.id) + "/storage");
    const std::wstring settings = wide_of(storage.parent_path() / L"settings.ini");
    vicious_hle_options_list(u16(settings), settings.size(), console);
}

void run(const RunArgs& args) {
    // A title that relaunched itself: the old process must be gone first.
    vicious_hle_wait_for_previous();
    const Config cfg = Config::load();
    std::string hash;
    std::optional<Loaded> mapped;
    const fs::path images = cfg.cache_subdir("images");
    {
        const std::vector<uint8_t> original = image::read_file(args.exe);
        const image::Prepared prepared = image::prepare(original);
        hash = prepared.hash_hex();
        say("build          unknown (" + hash + ")");
        open_shaders(cfg.cache_subdir("shaders"));
        // DirectStorage's decoded results, beside the translations.
        const std::wstring dstorage = wide_of(cfg.cache_subdir("dstorage"));
        vicious_hle_dstorage_use_cache(u16(dstorage), dstorage.size());
        mapped = image::load(prepared, images);
        // The allocator behind new and delete from here on, past the image's
        // placing (cpp\app\allocator.cpp).
        say(vicious_allocator_start()
                ? "allocator      mimalloc behind new and delete from here on (VICIOUS_MIMALLOC=0 turns it off)"
                : "allocator      the C runtime's behind new and delete (VICIOUS_MIMALLOC=0 or VICIOUS_CPU_EXTRAS=0)");
        // The title's watchdog is fed while a draw or dispatch waits for its
        // pipeline, and from a stall watcher while a wait of ours is open
        // (VICIOUS_FEED_ON_STALL=report|1; unset: nothing).
        if (const uintptr_t heartbeat = vicious_loader_watchdog_heartbeat(mapped->base, prepared.hash)) {
            vicious_gpu_pipeline_feed_watchdog_at(heartbeat);
            static std::once_flag probe_once;
            std::call_once(probe_once,
                           [] { vicious_hle_stall_feed_probe([]() -> int32_t { return vicious_gpu_stall_our_wait_open() != 0; }); });
            vicious_hle_stall_feed_start(heartbeat);
        }
        // The program is mapped from the copy `load` wrote: the file's bytes
        // and their patched copy are let go here, not held for the run.
    }
    const Loaded& image = *mapped;
    vicious_hle_set_main_image(image.base);
    set_image_path(image.base, args.exe);
    {
        const std::string exe = utf8(args.exe);
        std::vector<const char*> pointers{exe.c_str()};
        std::vector<size_t> lens{exe.size()};
        for (const std::string& a : args.title_args) {
            pointers.push_back(a.c_str());
            lens.push_back(a.size());
        }
        vicious_hle_set_title_args(pointers.data(), lens.data(), pointers.size());
    }
    say("mapped at      " + hex0x(image.base) + " (preferred " + hex0x(image.info.image_base) + ")");

    const image::HostPolicy host = args.strict ? image::HostPolicy::none() : image::HostPolicy::defaults();
    const image::Resolver resolver = image::hle_resolver(host);
    const image::Wanted wanted = [&](const std::string& dll) { return title_dll(host, dll); };
    const fs::path title_dir = args.exe.has_parent_path() ? args.exe.parent_path() : fs::path(L".");

    // A missing manifest leaves id 0 and no storage quota.
    std::string manifest;
    try {
        const std::vector<uint8_t> bytes = image::read_file(title_dir / L"MicrosoftGame.config");
        manifest.assign(bytes.begin(), bytes.end());
    } catch (const std::exception&) {
    }
    const hle::Title title = hle::from_manifest(manifest);
    const fs::path storage = cfg.data_subdir(hex8(title.id) + "/storage");
    say("title          " + hex8(title.id) + ", storage " + utf8(storage) + " (" +
        std::to_string(title.storage_bytes >> 20) + " MB)");
    // The console's fixed drives: the package as G:, temporary files T:.
    mount_at(L'G', title_dir);
    const fs::path temp = cfg.data_subdir(hex8(title.id) + "/temp");
    mount_at(L'T', temp);
    {
        const std::wstring w = wide_of(storage);
        vicious_hle_title t{title.id, title.store_id.data(), title.store_id.size(), u16(w), w.size(),
                            title.storage_bytes};
        vicious_hle_set_title(&t);
    }
    vicious_gpu_console_set(args.series_s ? 1 : 0);
    {
        size_t len = 0;
        const char* name = vicious_gpu_console_name(vicious_gpu_console_current(), &len);
        say("console        " + std::string(name ? name : "", name ? len : 0));
    }
    vicious_gpu_cardmem_ask(args.card_budget ? *args.card_budget << 20 : 0);

    const Named dlls = image::load_title_dlls(image.info, title_dir, images, wanted);
    for (const auto& [name, dll] : dlls) {
        say("title dll      " + name + " at " + hex0x(dll.base));
        set_image_path(dll.base, title_dir / image::path_of(name));
    }
    const image::Resolver with_dlls = image::with_title_dlls(resolver, &dlls);
    for (const auto& [name, dll] : dlls) show(name, dll.bind_imports(with_dlls, args.unimplemented));
    show(utf8(args.exe.filename()), image.bind_imports(with_dlls, args.unimplemented));
    if (!args.execute) {
        say("not executing (pass --execute to start the title)");
        return;
    }

    // Pipelines made and kept before the title starts: the drawn ones and
    // compute.
    load_drawn();
    // Which processors title threads run on, before anything starts one.
    vicious_hle_placement_start();
    // The settings file before the hooks that read it.
    {
        const std::wstring settings = wide_of(storage.parent_path() / L"settings.ini");
        vicious_hle_options_load(u16(settings), settings.size());
    }
#ifdef VICIOUS_DIAGNOSTICS
    vicious_loader_report_crashes(1);
#else
    vicious_loader_report_crashes(0);
#endif
    // VICIOUS_PATCH_CLZERO / VICIOUS_PATCH_WAITS: console instructions replaced at their first fault.
    vicious_loader_patches_start(image.base);
    {
        const std::wstring crashes = wide_of(temp.parent_path() / L"crashes.log");
        vicious_loader_crash_log_to(u16(crashes), crashes.size());
    }
    // Panics in hook bodies caught and counted (VICIOUS_HOOK_CATCH=report|1).
    vicious_hle_hook_catch_start();
    vicious_loader_crash_lines_add([](void (*line)(void*, const char*, size_t), void* report) {
        vicious_hle_hook_crash_lines(line, report);
    });
    // The game's file reads that would not unpack (damaged or incomplete files).
    vicious_loader_crash_lines_add([](void (*line)(void*, const char*, size_t), void* report) {
        vicious_hle_dstorage_crash_lines(line, report);
    });
    vicious_hle_report_host_aborts();
    vicious_hle_use_console_timers();
    // Every thread's stack when the title stops for good (the stall observer).
    vicious_gpu_stall_stacks_with([](void*) { vicious_loader_dump_stacks(); }, nullptr);
    vicious_loader_crash_lines_add([](void (*line)(void*, const char*, size_t), void* report) {
        vicious_gpu_stallstacks_crash_lines(reinterpret_cast<vicious_gpu_text_sink>(line), report);
    });
    vicious_gpu_stallstacks_names_from(
        [](void*, vicious_gpu_name_sink add, void* add_ctx) {
            for (const auto& [address, name] : image::hle_export_names())
                add(add_ctx, address, reinterpret_cast<const uint8_t*>(name.data()), name.size());
        },
        nullptr);
    vicious_gpu_stallstacks_title_image(reinterpret_cast<const uint8_t*>(hash.data()), hash.size(), image.base);
#ifdef VICIOUS_DIAGNOSTICS
    vicious_loader_dump_stacks_on_schedule();
    vicious_hle_audio_timing_probe();
#endif
    // Before any hook: it aims the title's instructions at moved arrays, and
    // a detour's copy of some would not follow.
    vicious_app_subrender_recording_threads(hash.data(), hash.size(), image.base);
    bvh_builder(image, hash);
    app_hook(vicious_app_hooks_constant_uploads, hash, image.base);
    app_hook(vicious_app_hooks_capacities, hash, image.base);
    app_install(vicious_app_pieces_install, hash, image.base);
    stream_pager(hash, image.base, args.stream_budget ? *args.stream_budget << 20 : 0);
    app_install(vicious_app_mips_install, hash, image.base);
    app_hook(vicious_app_hooks_streamed_final, hash, image.base);
    vicious_hle_look_install_for(hash.data(), hash.size(), image.base);
    app_hook(vicious_app_hooks_render_phases, hash, image.base);
    app_hook(vicious_app_hooks_render_phases_create, hash, image.base);
    app_hook(vicious_app_hooks_reflex, hash, image.base);
    // The descriptor tables' hooks (cpp\app\tablehooks.cpp).
    vicious_app_table_hooks(hash.data(), hash.size(), image.base);
    app_hook(vicious_app_hooks_wcheap_final, hash, image.base);
    dlss(hash, image);
    app_hook(vicious_app_hooks_view_pool_free, hash, image.base);
    app_hook(vicious_app_hooks_stream_band_choice, hash, image.base);
    app_hook(vicious_app_hooks_settings, hash, image.base);
    back_buffer_pool_check(image.base);
    keyboard_and_mouse(hash, image);
    app_hook(vicious_app_hooks_rain_height_range, hash, image.base);
    app_install(vicious_app_copyback_install, hash, image.base);
#ifdef VICIOUS_DIAGNOSTICS
    app_hook(vicious_app_hooks_mip_counts, hash, image.base);
    app_hook(vicious_app_hooks_speech, hash, image.base);
#endif
    app_hook(vicious_app_hooks_video_planes, hash, image.base);
    vicious_app_heap_events(hash.data(), hash.size(), image.base);
    // The moving benchmark (VICIOUS_DRIVE_BENCH=1; unset: nothing installed or started).
    vicious_hle_bench_install(image.base);
    // The title's job workers woken at the main thread's joins
    // (VICIOUS_JOIN_WAKE) and the job pools' worker counts.
    jobwake::install(hash, image.base);
    // The title's own CPU work made cheaper (cpp\app\titlecpu.cpp): after
    // the hooks above, so that its byte checks see what they left.
    {
        std::vector<titlecpu::Section> sections;
        for (const auto& s : image.info.sections) sections.push_back({s.name, s.rva, s.virtual_size});
        titlecpu::install(hash, image.base, sections);
        // Where the update thread spends its time, a line a minute.
        simsample::start(image.base, sections);
    }
    // Ctrl+F8: a numbered mark in the log (builds with diagnostics only).
#ifdef VICIOUS_DIAGNOSTICS
    logmark::start();
#endif
    // Last of the hooks in the title's code, so that their byte checks see
    // what every other hook left: the record-set guard
    // (VICIOUS_RECSET_GUARD=report|1), then its tripwire
    // (VICIOUS_RECSET_CHECK=1|full|poison). Unset: nothing is changed. Only
    // for the build the hook tables know; every byte relied on is compared
    // first and nothing is placed on a difference.
    {
        const int32_t known = hooks_for(hash) != nullptr ? 1 : 0;
        const size_t size = image.info.size_of_image;
        // The draw record pool's size and its end (VICIOUS_RECORD_POOL).
        if (known) recordpool::install(image.base);
        vicious_hle_record_guard_install(image.base, size, known);
        vicious_hle_record_set_install(image.base, size, known);
        // VICIOUS_BUCKET_CANARY=report (unset: nothing): reads the title's
        // draw-bucket table once a frame; changes nothing.
        vicious_gpu_titlewatch_canary_install(image.base, known);
    }

    static LateDlls* late = nullptr;
    late = new LateDlls(host, title_dir, images, args.unimplemented, dlls);
    hle::set_title_dll_loader([](std::string_view file, uintptr_t& base, std::string& error) -> int32_t {
        try {
            const auto at = late->load(std::string(file));
            if (!at) return 0;
            base = *at;
            return 1;
        } catch (const std::exception& e) {
            error = e.what();
            return -1;
        }
    });

    // Imports are bound; from here on we run title code.
    if (image.info.entry_rva == 0) fail("image has no entry point");
    MainThread m;
    m.base = image.base;
    m.names = &dlls;
    for (const auto& [name, dll] : dlls) m.dlls.push_back(dll.base);
    const uint64_t stack = std::max<uint64_t>(image.info.stack_reserve, 1u << 20);
    HANDLE thread = CreateThread(nullptr, SIZE_T(std::min<uint64_t>(stack, SIZE_MAX)), title_main, &m,
                                 STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!thread) fail("spawning title main thread: " + image::wide_error(GetLastError()));
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    if (m.code != 0) {
        const std::string what = m.failed < dlls.size() ? "attaching " + dlls[m.failed].first : "starting the title";
        fail(what + ": " + (m.code == 1 ? "DllMain returned FALSE" : "not a mapped title image"));
    }
    say("title exited with " + std::to_string(m.exit_code));
    vicious_hle_exit_summary();
}

}  // namespace vicious::app
