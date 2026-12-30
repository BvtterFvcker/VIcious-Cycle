// `vicious run` (run.h).
#include "app/run.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <span>

#include "app/copyback.h"
#include "app/firstcamera.h"
#include "app/firstperson.h"
#include "app/freecamera.h"
#include "app/heapevents.h"
#include "vicious_version.h"
#include "app/hooks.h"
#include "app/mips.h"
#include "app/pccheck.h"
#include "app/pieces.h"
#include "app/place.h"
#include "app/recordpool.h"
#include "app/workerpools.h"
#include "app/constantheap.h"
#include "app/vehpool.h"
#include "app/loadpool.h"
#include "app/loadwait.h"
#include "app/rangelock.h"
#include "app/leaverow.h"
#include "app/objectreach.h"
#include "app/refllists.h"
#include "app/screenshape.h"
#include "app/soundpatch.h"
#include "app/snow.h"
#include "app/weather.h"
#include "app/worldpick.h"
#include "app/speedlimit.h"
#include "app/upscalermasks.h"
#include "app/achievements.h"
#include "app/sixty.h"
#include "app/subrender.h"
#include "app/title.h"
#include "app/logmark.h"
#include "app/jobwake.h"
#include "app/simsample.h"
#include "app/titlecpu.h"
#include "app/itemkeep.h"
#include "app/saveroom.h"
#include "app/stateflush.h"
#include "app/titlefixes.h"
#include "app/titleguards.h"
#include "bridge/core.h"
#include "core/paths.h"
#include "bridge/game.h"
#include "bridge/gpu.h"
#include "bridge/gpudraw.h"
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
#include "hle/input/input.h"
#include "hle/runtime.h"

// cpp\app\allocator.cpp (in the exe itself).
extern "C" void vicious_allocator_start();
extern "C" int32_t vicious_allocator_holds(uintptr_t address);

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

fs::path subdir(const fs::path& root, const std::string& sub) {
    const fs::path dir = root / core::utf16(sub);
    if (const std::string why = core::make_folder(dir); !why.empty()) fail(why);
    return dir;
}

fs::path folder_of(const fs::path& exe) { return exe.has_parent_path() ? exe.parent_path() : fs::path(L"."); }

// What the title at `exe` calls itself, by the manifest beside it; without
// one, the id of the build this is made for (or_known).
hle::Title title_of(const fs::path& exe) {
    std::string manifest;
    try {
        const std::vector<uint8_t> bytes = image::read_file(folder_of(exe) / L"MicrosoftGame.config");
        manifest.assign(bytes.begin(), bytes.end());
    } catch (const std::exception&) {
    }
    return hle::or_known(hle::from_manifest(manifest), exe.filename().wstring());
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

// An install's answer, an error when there is one.
void placed(const std::string& error) {
    if (!error.empty()) fail(error);
}

// The imports of `dll` the title has bound, by symbol: each one's slot and what
// it was bound to; the first symbol without one in `missing`.
struct Import {
    std::string_view symbol;
    uintptr_t ours;
    uint32_t slot = 0;
    uintptr_t was = 0;
};
bool imports_bound(const Loaded& image, std::string_view dll, std::span<Import> imports, std::string_view& missing) {
    for (Import& i : imports) {
        const auto bound = image.bound_import(dll, i.symbol);
        if (!bound) {
            missing = i.symbol;
            return false;
        }
        i.slot = bound->first;
        i.was = bound->second;
    }
    return true;
}

// The texts a layer's call hands back.
void text_into_string(void* ctx, const uint8_t* text, size_t len) { *static_cast<std::string*>(ctx) = text_of(text, len); }
void text_into_list(void* ctx, const uint8_t* text, size_t len) {
    static_cast<std::vector<std::string>*>(ctx)->push_back(text_of(text, len));
}

// Before the title starts, from the blobs Prepare left: the compute pipelines
// and the graphics pipelines earlier runs drew made and kept, the others left
// on disk until a draw asks for one; the count in the console window.
void load_drawn() {
    // Counting days: carrying all spears to camp first took so long that the guide went home. Then nobody carries: each
    // hunter picks his spear up where it lies, when beast stands before him.
    if (hle::env_trimmed("VICIOUS_LOAD_DRAWN").value_or("") == "0") {
        info("load drawn: none before the title (VICIOUS_LOAD_DRAWN=0), each pipeline when it is first asked for");
        return;
    }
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
    uint64_t counts[4] = {};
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
         " listed=" + std::to_string(counts[0]) + " made=" + std::to_string(counts[1]) +
         " not_made=" + std::to_string(counts[2]) + " no_quad_mask_variant=" + std::to_string(counts[3]) + " s=" + secs);
}

// The title's ray-tracing structure builder pointed at ours (cpp\gpu\rt).
void bvh_builder(const Loaded& image, const std::string& hash) {
    constexpr std::string_view DLL = "xboxbvhbuilder";
    Import imports[] = {
        {"?GetRaytracingAccelerationStructurePrebuildInfo@XboxBvhBuilder@@",
         reinterpret_cast<uintptr_t>(&vicious_gpu_bvh_prebuild)},
        {"?BuildRaytracingAccelerationStructureBatched2X@XboxBvhBuilder@@",
         reinterpret_cast<uintptr_t>(&vicious_gpu_bvh_build)},
        {"?RehydrateRaytracingAccelerationStructureBatched2X@XboxBvhBuilder@@",
         reinterpret_cast<uintptr_t>(&vicious_gpu_bvh_rehydrate)},
        {"?CopyRaytracingAccelerationStructure@XboxBvhBuilder@@", reinterpret_cast<uintptr_t>(&vicious_gpu_bvh_copy)},
    };
    std::string_view missing;
    bool bound = imports_bound(image, DLL, imports, missing);
    for (const Import& i : imports)
        if (bound && i.was == 0) {
            bound = false;
            missing = i.symbol;
        }
    if (!bound) {
        warn("hook: none for the ray-tracing structure builder: no bound import " + std::string(missing));
        return;
    }
    if (!hooks::bvh_memory(hash, image.base)) {
        warn("hook: none for the ray-tracing structure builder: its structure memory's functions are not detoured");
        return;
    }
    for (const Import& i : imports) {
        image.write_slots({{i.slot, i.ours}});
        debug("hook: " + std::string(i.symbol) + " (host ray tracing)");
    }
    vicious_gpu_bvh_now_hooked(imports[0].was);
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
    Import imports[] = {
        {"ffxCreateContext", reinterpret_cast<uintptr_t>(&vicious_gpu_dlss_create_context)},
        {"ffxDestroyContext", reinterpret_cast<uintptr_t>(&vicious_gpu_dlss_destroy_context)},
        {"ffxDispatch", reinterpret_cast<uintptr_t>(&vicious_gpu_dlss_dispatch)},
        {"ffxQuery", reinterpret_cast<uintptr_t>(&vicious_gpu_dlss_query)},
    };
    if (std::string_view missing; !imports_bound(image, DLL, imports, missing)) {
        say_dlss_not_used("no import " + std::string(missing));
        return;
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
    for (const Import& i : imports) {
        image.write_slots({{i.slot, i.ours}});
        debug("hook: " + std::string(i.symbol) + " (VICIOUS_UPSCALER)");
    }
    if (hooks::upscaler_mode(hash, image.base)) {
        // Frame generation goes by the upscaler dispatch's inputs.
        hooks::camera_source(hash, image.base);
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
        if (vicious_game_prompts_place(build_address, assign_string) == 0) return "the hook is already placed";
        image.write_pointer(MOVIE_ADDRESS_BUILDER, vicious_game_prompts_hook());
        return std::nullopt;
    } catch (const std::exception& e) {
        return std::string(e.what());
    }
}

// Mouse and keyboard: key caps in place of the title's gamepad button
// prompts, with bindings.ini's keys (options.ini keyboard=on).
// The Button pictures setting (key_icons) shows the caps or the gamepad's.
void keyboard_and_mouse(const std::string& hash, const Loaded& image) {
    using core::pad::Control;
    const bool bound = vicious_hle_mnk_bound_keys(0, nullptr, 0) >= 0;
    // PlayStation symbols need neither: they go in for the pad alone.
    const bool playstation = vicious_game_prompts_playstation() != 0;
    if (!bound && !playstation) return;
    if (!place::known_build(hash)) {
        say("mouse          not this build of the title: no key prompts");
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
    std::vector<uint8_t> own[4];
    for (const uint32_t c : {VICIOUS_GAME_PROMPTS_FRIENDLY, VICIOUS_GAME_PROMPTS_PHONE_BACK, VICIOUS_GAME_PROMPTS_GAS, VICIOUS_GAME_PROMPTS_BRAKE}) {
        uint8_t k[8];
        const int32_t n = vicious_hle_mnk_bound_keys(c, k, sizeof k);
        if (n <= 0) continue;
        std::vector<uint8_t>& kept = own[c - VICIOUS_GAME_PROMPTS_FRIENDLY];
        kept.assign(k, k + n);
        rows.push_back({uint8_t(c), kept.data(), kept.size()});
    }
    vicious_game_prompts_use_bound_keys(rows.data(), rows.size());
    const std::string from = playstation ? std::string("PlayStation symbols")
                                         : "bindings.ini's keys for " + std::to_string(rows.size()) + " controls";
    if (const auto refused = prompts_install(image))
        say("prompts        gamepad pictures: " + *refused);
    else
        say("prompts        button icons: hook placed (" + from + ")");
    // The keys of a moment (facing someone, the phone, driving).
    if (bound && !playstation) {
        constexpr uint32_t CLASS_LOOKUP = 0x58f2b90;
        constexpr uint8_t CLASS_LOOKUP_PROLOGUE[7] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x60};
        vicious_loader_error_t e{};
        if (vicious_loader_hook_entry(image.base + CLASS_LOOKUP, CLASS_LOOKUP_PROLOGUE, sizeof CLASS_LOOKUP_PROLOGUE,
                                      vicious_game_prompts_class_hook(), &e) != 0)
            say("prompts        one picture per button: " + std::string(e.text, e.len));
    }
}

bool title_dll(const image::HostPolicy& host, const std::string& dll) {
    return !host.allows(dll) && !image::hle_serves(dll);
}

// What a DLL's mapped-title call is given: where the title is, how large,
// and the file it came from.
struct MappedTitle {
    uint32_t struct_size;
    uint32_t version;
    void* image_base;
    uint64_t image_size;
    const wchar_t* exe_path;
};
using MappedTitleCall = int32_t(__cdecl*)(const MappedTitle*);

// The first export of `module` whose name ends in "_on_title_mapped".
MappedTitleCall mapped_title_call(HMODULE module) {
    const auto* base = reinterpret_cast<const uint8_t*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (dir.VirtualAddress == 0 || dir.Size == 0) return nullptr;
    const auto* exports = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + dir.VirtualAddress);
    const auto* names = reinterpret_cast<const DWORD*>(base + exports->AddressOfNames);
    constexpr std::string_view SUFFIX = "_on_title_mapped";
    for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
        const char* name = reinterpret_cast<const char*>(base + names[i]);
        if (std::string_view(name).ends_with(SUFFIX))
            return reinterpret_cast<MappedTitleCall>(GetProcAddress(module, name));
    }
    return nullptr;
}

// The DLLs a benchmark harness hands this run (VICIOUS_LOAD_DLLS: paths split
// by ';'), loaded once the title is mapped and every hook is in, before any
// title code runs. A DLL with a mapped-title call is called once with the
// title's place and size, so that it changes the title's code before the
// title starts, rather than from a thread of its own racing the title's
// start. Unset: nothing is loaded.
//
// The player's mods (VICIOUS_MODS) come after them, the same way; what a mod
// needs is looked for in its own folder too. loading.txt beside it holds its
// name meanwhile: left behind, that mod ended the program, and launch.ps1
// switches it off.
void guest_dlls(const Loaded& image, const fs::path& exe, const wchar_t* from, const std::string& what, bool mods) {
    const DWORD n = GetEnvironmentVariableW(from, nullptr, 0);
    if (n <= 1) return;
    std::wstring list(n, L'\0');
    list.resize(GetEnvironmentVariableW(from, list.data(), n));
    const std::wstring exe_text = exe.native();
    size_t at = 0;
    while (at <= list.size()) {
        size_t end = list.find(L';', at);
        if (end == std::wstring::npos) end = list.size();
        std::wstring path = list.substr(at, end - at);
        at = end + 1;
        while (!path.empty() && (path.front() == L' ' || path.front() == L'"')) path.erase(path.begin());
        while (!path.empty() && (path.back() == L' ' || path.back() == L'"')) path.pop_back();
        if (path.empty()) continue;
        const std::string shown = utf8(mods ? fs::path(path).filename() : fs::path(path));
        // Stranger's name scratched on wall before he comes in, wiped once he sits. He burns cave down: name still there.
        struct Name {
            fs::path at;
            Name(const fs::path& guest, bool wanted) {
                if (!wanted) return;
                at = guest.parent_path() / L"loading.txt";
                std::ofstream(at, std::ios::binary) << utf8(guest.filename());
            }
            ~Name() {
                std::error_code ec;
                if (!at.empty()) fs::remove(at, ec);
            }
        } const name(path, mods);
        const HMODULE module = mods ? LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)
                                    : LoadLibraryW(path.c_str());
        if (!module) {
            say(what + shown + ": not loaded (" + core::os_error_text(GetLastError()) + ")");
            continue;
        }
        const MappedTitleCall call = mapped_title_call(module);
        if (!call) {
            say(what + shown + ": loaded, no mapped-title call");
            continue;
        }
        const MappedTitle title{sizeof(MappedTitle), 1, reinterpret_cast<void*>(image.base),
                                image.info.size_of_image, exe_text.c_str()};
        const int32_t r = call(&title);
        say(what + shown + ": mapped-title call returned " + std::to_string(r) +
            (r == 0 ? " (taken)" : r == 1 ? " (refused)" : " (failed)"));
    }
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
    const auto cache = core::cache_folder(), data = core::data_folder();
    if (!cache || !data) fail(std::string(core::NO_USER_FOLDER));
    c.game_dir = core::game_folder();
    c.cache_dir = *cache;
    c.data_dir = *data;
    return c;
}

fs::path Config::cache_subdir(const std::string& sub) const { return subdir(cache_dir, sub); }
fs::path Config::data_subdir(const std::string& sub) const { return subdir(data_dir, sub); }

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
    // The same title id, and so the same folder, as a run of `exe` has.
    const hle::Title title = title_of(exe);
    const fs::path storage = cfg.data_subdir(hex8(title.id) + "/storage");
    const std::wstring settings = wide_of(storage.parent_path() / L"settings.ini");
    vicious_hle_options_list(u16(settings), settings.size(), console);
}

// The game's process runs in Windows' above normal class, so its threads win
// over other programs' threads of the same level (a browser, a recorder, an
// updater). The line for the log.
static std::string process_priority() {
    if (!SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS))
        return "priority       the system refused the above normal class (os error " + std::to_string(GetLastError()) + ")";
    return "priority       the process runs in the above normal class";
}

void run(const RunArgs& args) {
    // A title that relaunched itself: the old process must be gone first.
    vicious_hle_wait_for_previous();
    const Config cfg = Config::load();
    pc_facts_said();
    std::string hash;
    std::optional<Loaded> mapped;
    const fs::path images = cfg.cache_subdir("images");
    {
        const std::vector<uint8_t> original = image::read_file(args.exe);
        const image::Prepared prepared = image::prepare(original);
        hash = prepared.hash_hex();
#ifdef VICIOUS_RELEASE
        say("version        " VICIOUS_RELEASE);
#endif
        say(std::string("build          ") + (hooks_for(hash) ? "known (" : "unknown (") + hash + ")");
        say(process_priority());
        open_shaders(cfg.cache_subdir("shaders"));
        // DirectStorage's decoded results, beside the translations.
        const std::wstring dstorage = wide_of(cfg.cache_subdir("dstorage"));
        vicious_hle_dstorage_use_cache(u16(dstorage), dstorage.size());
        mapped = image::load(prepared, images);
        // The allocator behind new and delete from here on, past the image's
        // placing (cpp\app\allocator.cpp).
        vicious_allocator_start();
        say("allocator      mimalloc behind new and delete from here on");
        // The kind of the process's own heap, by its signature (icon/vicious.manifest asks for the segment heap).
        say(*reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(GetProcessHeap()) + 0x10) == 0xddeeddee
                ? "process heap   Windows' segment heap"
                : "process heap   Windows' older kind");
        vicious_hle_xmem_own_memory(vicious_allocator_holds);
        // The title's watchdog is fed while a draw or dispatch waits for its
        // pipeline, and from a stall watcher while a wait of ours is open.
        if (const uintptr_t heartbeat = vicious_loader_watchdog_heartbeat(mapped->base, prepared.hash)) {
            vicious_gpu_pipeline_feed_watchdog_at(heartbeat);
            vicious_hle_stall_feed_start(heartbeat, []() -> int32_t { return vicious_gpu_stall_our_wait_open() != 0; });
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
    const fs::path title_dir = folder_of(args.exe);

    const hle::Title title = title_of(args.exe);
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
    // The console's instructions this processor lacks, replaced while no
    // title code runs.
    vicious_loader_patches_start(image.base);
    {
        const std::wstring crashes = wide_of(temp.parent_path() / L"crashes.log");
        vicious_loader_crash_log_to(u16(crashes), crashes.size());
    }
    // Panics in hook bodies caught and counted.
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
    const uintptr_t base = image.base;
    subrender::recording_threads(hash, base);
    bvh_builder(image, hash);
    hooks::constant_uploads(hash, base);
    hooks::time_step(hash, base);
    hooks::fresh_textures(hash, base);
    hooks::first_speeds(hash, base);
    hooks::capacities(hash, base);
    placed(pieces::install(hash, base));
    placed(hooks::stream_pager(hash, base, args.stream_budget ? *args.stream_budget << 20 : 0));
    placed(mips::install(hash, base));
    hooks::streamed_final(hash, base);
    vicious_hle_look_install_for(hash.data(), hash.size(), base);
    hooks::render_phases(hash, base);
    hooks::render_phases_create(hash, base);
    hooks::reflex(hash, base);
    table_hooks::install(hash, base);
    hooks::wcheap_final(hash, base);
    dlss(hash, image);
    hooks::view_pool_free(hash, base);
    hooks::stream_band_choice(hash, base);
    hooks::sun_shadow_reach(hash, base);
    hooks::settings(hash, base);
    keyboard_and_mouse(hash, image);
    hooks::rain_height_range(hash, base);
    placed(copyback::install(hash, base));
    hooks::mip_hold(hash, base);
#ifdef VICIOUS_DIAGNOSTICS
    hooks::mip_counts(hash, base);
#endif
    hooks::video_planes(hash, base);
    heap_events::heap_events(hash, base);
    // The panel's position part, and its line in a crash report.
    if (hooks_for(hash)) {
        vicious_gpu_perf_set_player_source(&vicious_hle_player_place);
        vicious_loader_crash_lines_add([](void (*line)(void*, const char*, size_t), void* report) {
            vicious_gpu_perf_place_line(line, report);
        });
    }
    // The title's job workers woken when they are needed.
    jobwake::install(hash, base);
    // The title's own stops and reads through nothing, answered.
    titleguards::install(hash, base);
    // What it shows wrong, put right.
    titlefixes::install(hash, base);
    // The title's saves get the memory they ask for.
    saveroom::install(hash, base);
    itemkeep::install(hash, base);
    // The title's wait for a load to end, which the streamed pool lends to.
    loadwait::install(hash, base);
    // The title's own CPU work made cheaper (cpp\app\titlecpu.cpp): after
    // the hooks above, so that its byte checks see what they left.
    titlecpu::install(hash, base, image.info.sections);
    // A draw's and a dispatch's root parameters handed over in one call.
    stateflush::install(hash, base);
    // Where the update thread spends its time, a line a minute.
    simsample::start(base, image.info.sections);
    // Ctrl+F8: a numbered mark in the log (builds with diagnostics only).
#ifdef VICIOUS_DIAGNOSTICS
    logmark::start();
#endif
    // Last of the hooks in the title's code, so that their byte checks see
    // what every other hook left: the guards. Only for the build the hook tables
    // know; every byte relied on is compared first and nothing is placed on a
    // difference.
    {
        const bool known = hooks_for(hash) != nullptr;
        if (known) {
            // The draw record pool's size and its end (VICIOUS_RECORD_POOL).
            recordpool::install(base);
            // The worker-object pools twice the size asked.
            workerpools::install(base);
            // How full the memory for draw constants gets.
            constantheap::install(base);
            // The vehicle buffer pool's list walks checked.
            vehpool::install(base);
            // A cutscene's skip waits for its scenes.
            hle::input::skipgate::install(base);
            hle::input::startpress::install();
            hle::input::track::install(base);
            hle::input::car::install(base);
            // An output that is not 16:9.
            screenshape::install(base);
            // The pause menu's own way out.
            leaverow::install(base);
            objectreach::install(base);
            // The range allocator's block grown under its lock.
            rangelock::install(base);
            // The world load's pool phase, one worker at a time.
            loadpool::install(base);
            // The reflections' lent tile-list layers freed once.
            refllists::install(base);
            // The sound mix's lock where it leaves early, and Series S's
            // reverb memory.
            soundpatch::install(base);
            // The weather schedule goes on where the title's own stands still (VICIOUS_WEATHER_FIX).
            weather::install(base);
            snow::install(base);
            // The time of day and the weather as picked, outside missions (VICIOUS_TIME_OF_DAY, VICIOUS_WEATHER_PICK).
            worldpick::install(base);
            // First person, off unless chosen.
            firstperson::install(base);
            firstcamera::install(base, cfg.data_subdir(hex8(title.id)) / "seats.txt");
            // A camera that flies on its own (F4; VICIOUS_FREE_CAMERA=0: not there).
            freecamera::install(base, cfg.data_subdir(hex8(title.id)) / "freecamera.txt", core::project_folder() / "logs" / "scenes");
            // The road's speed limit kept while the gas is held part of the way (VICIOUS_SPEED_LIMIT).
            speedlimit::install(base);
            // The upscaler's masks of surfaces that move by themselves.
            upscalermasks::install(base);
            // The two records of the view the title draws with, for Ray Reconstruction's camera.
            vicious_gpu_ray_guides_views(base + 0x76B'8A60, base + 0x76B'8C40);
            // The title's achievement requests kept on this PC (VICIOUS_ACHIEVEMENTS).
            // Sandbox hunts go on their own wall, not on hunter's real one.
            achievements::install(base, cfg.data_subdir(hex8(title.id)) / (hle::env_trimmed("VICIOUS_SANDBOX") == "1" ? "achievements-sandbox.txt" : "achievements.txt"));
#ifdef VICIOUS_DIAGNOSTICS
            // The world's time step against real time past 30 a second.
            sixty::install(base);
#endif
        }
        vicious_hle_guards_install(base, image.info.size_of_image, known);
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

    // A benchmark harness's DLLs and the player's mods: after every hook above, before title code.
    guest_dlls(image, args.exe, L"VICIOUS_LOAD_DLLS", "harness dll    ", false);
    guest_dlls(image, args.exe, L"VICIOUS_MODS", "mod            ", true);

    // Imports are bound; from here on we run title code.
    if (image.info.entry_rva == 0) fail("image has no entry point");
    MainThread m;
    m.base = image.base;
    for (const auto& [name, dll] : dlls) m.dlls.push_back(dll.base);
    const uint64_t stack = std::max<uint64_t>(image.info.stack_reserve, 1u << 20);
    HANDLE thread = CreateThread(nullptr, SIZE_T(std::min<uint64_t>(stack, SIZE_MAX)), title_main, &m,
                                 STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!thread) fail("spawning title main thread: " + core::os_error_text(GetLastError()));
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
