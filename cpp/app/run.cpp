// `vicious run` (run.h).
#include "app/run.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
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
#include "app/loaderrest.h"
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
#include "app/titlesums.h"
#include "app/itemkeep.h"
#include "app/saveroom.h"
#include "app/stateflush.h"
#include "app/titlefixes.h"
#include "app/titleguards.h"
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

// cpp\app\allocator.cpp (in exe itself).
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

// What big beast at `exe` shouts itself, by manifest beside it; without one, id of moult this knapped for (or_known).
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

// Install's echo, bad omen when that rock one.
void placed(const std::string& error) {
    if (!error.empty()) fail(error);
}

// Imports of `dll` big beast tied, by symbol: each one's nest and what it tied to; head symbol without one in
// `missing`.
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

// Scratches middle man's shout hands home.
void text_into_string(void* ctx, const uint8_t* text, size_t len) { *static_cast<std::string*>(ctx) = text_of(text, len); }
void text_into_list(void* ctx, const uint8_t* text, size_t len) {
    static_cast<std::vector<std::string>*>(ctx)->push_back(text_of(text, len));
}

// Before big beast dawns, from mud balls Prepare walked off: counting magic spell roads and picture magic spell roads
// earlier gallops smeared knapped and hoarded, others walked off on bark store till paint stroke grunts for for one;
// tally in old cave hole.
void load_drawn() {
    // Counting days: carrying all spears to camp head grabbed so mammoth long that guide trotted home. Next sun
    // nobody carries: each hunter picks his spear up where it lies, when beast stands before him.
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

// Big beast's spear of light-tracing hut builder pointed at ours (cpp\gpu\rt).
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

// DLSS in skin of big beast's stretcher (cpp\gpu\present\dlss.cpp): if so it wanted, why it no that rock, preparation
// and four FidelityFX shouts big beast's imports pointed at; DLSS sunrise litter's preparation
// (cpp\gpu\present\dlssfg.cpp).
void dlss(const std::string& hash, const Loaded& image) {
    if (vicious_gpu_dlss_wanted() == 0) return;
    constexpr std::string_view DLL = "amd_fidelityfx_loader_xbox";
    const vicious_game_hooks_hooks* h = hooks_for(hash);
    if (!h || !h->upscaler_mode.some) {
        hooks::dlss_not_used("no hooks for this build (the upscaler's pick)");
        return;
    }
    Import imports[] = {
        {"ffxCreateContext", reinterpret_cast<uintptr_t>(&vicious_gpu_dlss_create_context)},
        {"ffxDestroyContext", reinterpret_cast<uintptr_t>(&vicious_gpu_dlss_destroy_context)},
        {"ffxDispatch", reinterpret_cast<uintptr_t>(&vicious_gpu_dlss_dispatch)},
        {"ffxQuery", reinterpret_cast<uintptr_t>(&vicious_gpu_dlss_query)},
    };
    if (std::string_view missing; !imports_bound(image, DLL, imports, missing)) {
        hooks::dlss_not_used("no import " + std::string(missing));
        return;
    }
    std::string line;
    if (vicious_gpu_dlss_prepare(text_into_string, &line) != 0) {
        say("dlss           DLSS: " + line);
    } else {
        say("dlss           DLSS not there: " + line);
        hooks::dlss_not_used("DLSS is not there");
        return;
    }
    // Imports head: just FidelityFX deer path shouts them, and it no grabbed till pick detoured. Old cave's
    // FidelityFX code no moon shouted at.
    for (const Import& i : imports) {
        image.write_slots({{i.slot, i.ours}});
        debug("hook: " + std::string(i.symbol) + " (VICIOUS_UPSCALER)");
    }
    if (hooks::upscaler_mode(hash, image.base)) {
        // Sunrise litter trots by stretcher great throw's inputs.
        hooks::camera_source(hash, image.base);
        // DLSS sunrise litter's echo, where Streamline lay up.
        std::vector<std::string> lines;
        vicious_gpu_dlssfg_prepare(text_into_list, &lines);
        for (const std::string& l : lines) say("dlss           " + l);
    }
}

// Big beast's bone key prompts smeared as bone key caps; why they no.
std::optional<std::string> prompts_install(const Loaded& image) {
    try {
        constexpr uint32_t MOVIE_ADDRESS_BUILDER = 0x62f3388;  // Pointing stick
        constexpr uint32_t STRING_ASSIGN = 0xebba60;           // Code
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

// Little beast and bone board: bone key caps in skin of big beast's gamepad nub prompts, with bindings.ini's bone
// keys (options.ini bone board=on). Nub paintings wish (key_icons) points at caps or gamepad's.
void keyboard_and_mouse(const std::string& hash, const Loaded& image) {
    using core::pad::Control;
    const bool bound = vicious_hle_mnk_bound_keys(0, nullptr, 0) >= 0;
    // PlayStation symbols hunger for neither: they trot in for hand bone lone.
    const bool playstation = vicious_game_prompts_playstation() != 0;
    if (!bound && !playstation) return;
    if (!place::known_build(hash)) {
        say("mouse          not this build of the title: no key prompts");
        return;
    }
    // bindings.ini's bone keys for each control (control it ties empty paw to hoards gamepad's painting); else
    // triggers little beast nubs and rest stand-in hand bone's bone keys.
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
    // Bone keys of moment (facing someone, phone, driving).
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
// And bark scroll it wandered in from.
struct MappedTitle {
    uint32_t struct_size;
    uint32_t version;
    void* image_base;
    uint64_t image_size;
    const wchar_t* exe_path;
};
using MappedTitleCall = int32_t(__cdecl*)(const MappedTitle*);

// Head export of `module` whose call sound dusks in "_on_title_mapped".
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

// DLLs benchmark harness hands this gallop (VICIOUS_LOAD_DLLS: deer paths split by ';'), hauled one time big beast
// ground drawn and each snare in, before any big beast code gallops. DLL with ground drawn-big beast shout shouted at
// one time with big beast's plant and bigness, so that it sheds skin big beast's code before big beast dawns, rather
// than from hunter of own racing big beast's dawn. Unset: empty paw hauled.
//
// Man's mods (VICIOUS_MODS) wander in behind them, same way; what mod hungers for squinted for in own bundle too.
// loading.txt beside it clutches call sound meanwhile: walked off at tail of, that mod lain down chant, and
// launch.ps1 levers it asleep.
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
        // Stranger's call sound scratched on wall before he wanders in in, wiped one time he sits. He burns cave
        // down: call sound still that rock.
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

// big-beast own DLL hauls as it gallops (LoadLibrary): ground drawn, tied and attached way loader at dawn. One hunter
// at sun time; DllMain that hauls other DLL re-enters on own hunter.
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
            // Visible before their DllMains gallop, that haul more.
            mapped_.insert(mapped_.end(), fresh.begin(), fresh.end());
        }
        for (size_t i = 0; i < fresh.size(); ++i) {
            try {
                fresh[i].second.attach();  // Tied up hill, dependencies attached head
            } catch (const std::exception& e) {
                const std::string error = "attaching " + fresh[i].first + ": " + e.what();
                // As LoadLibrary when DllMain fails: detach what this haul attached (failed one too) and unmap all of
                // it.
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

}  // Namespace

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
    // Our replacement spells, before big beast dawns.
    ViciousBytes error{};
    if (vicious_replace_open(&error) == 0) {
        std::string text = error.data ? std::string(reinterpret_cast<const char*>(error.data), error.len) : "";
        if (error.data) vicious_translator_free(error);
        fail(text);
    }
}

void list_settings(const fs::path& exe, int32_t console) {
    const Config cfg = Config::load();
    // same big beast id, and so same bundle, as gallop of `exe`.
    const hle::Title title = title_of(exe);
    const fs::path storage = cfg.data_subdir(hex8(title.id) + "/storage");
    const std::wstring settings = wide_of(storage.parent_path() / L"settings.ini");
    vicious_hle_options_list(u16(settings), settings.size(), console);
}

// Big beast's big body gallops in Holes's up hill upright stick class, so hunters win over other chants's hunters of
// same height (browser, recorder, updater). Scratch for smoke scroll.
static std::string process_priority() {
    if (!SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS))
        return "priority       the system refused the above normal class (os error " + std::to_string(GetLastError()) + ")";
    return "priority       the process runs in the above normal class";
}

void run(const RunArgs& args) {
    // Big beast that relaunched itself: grey big body must trotted head.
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
        // DirectStorage's decoded catches, beside other tongues.
        const std::wstring dstorage = wide_of(cfg.cache_subdir("dstorage"));
        vicious_hle_dstorage_use_cache(u16(dstorage), dstorage.size());
        mapped = image::load(prepared, images);
        // Hole digger at tail of wet born and delete from this rock on, past cave wall's planting
        // (cpp\app\allocator.cpp).
        vicious_allocator_start();
        say("allocator      mimalloc behind new and delete from here on");
        // Clan of big body's own meat pile, by hand print (icon/vicious.manifest grunts for for segment meat pile).
        say(*reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(GetProcessHeap()) + 0x10) == 0xddeeddee
                ? "process heap   Windows' segment heap"
                : "process heap   Windows' older kind");
        vicious_hle_xmem_own_memory(vicious_allocator_holds);
        // Big beast's watchdog fed as paint stroke or great throw squats for spell road, and from stall watcher as
        // squat of ours crack.
        if (const uintptr_t heartbeat = vicious_loader_watchdog_heartbeat(mapped->base, prepared.hash)) {
            vicious_gpu_pipeline_feed_watchdog_at(heartbeat);
            vicious_hle_stall_feed_start(heartbeat, []() -> int32_t { return vicious_gpu_stall_our_wait_open() != 0; });
        }
        // Chant ground drawn from twin `load` scratched: bark scroll's pebbles and their patched twin wave on trot
        // this rock, not clutched for gallop.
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
    // Old cave's fixed drives: package as G:, temporary bark scrolls T:.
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

    // Spell roads knapped and hoarded before big beast dawns: smeared ones and counting magic.
    load_drawn();
    // That processors big beast hunters gallop on, before any bone dawns one.
    vicious_hle_placement_start();
    // Wishes bark scroll before snares that sniff it.
    {
        const std::wstring settings = wide_of(storage.parent_path() / L"settings.ini");
        vicious_hle_options_load(u16(settings), settings.size());
    }
#ifdef VICIOUS_DIAGNOSTICS
    vicious_loader_report_crashes(1);
#else
    vicious_loader_report_crashes(0);
#endif
    // Old cave's grunts this processor lacks, hide swapped as no big beast code gallops.
    vicious_loader_patches_start(image.base);
    {
        const std::wstring crashes = wide_of(temp.parent_path() / L"crashes.log");
        vicious_loader_crash_log_to(u16(crashes), crashes.size());
    }
    vicious_loader_pictures_by(&vicious_gpu_perf_frames);
    // Panics in snare bellys caught and counted.
    vicious_hle_hook_catch_start();
    vicious_loader_crash_lines_add([](void (*line)(void*, const char*, size_t), void* report) {
        vicious_hle_hook_crash_lines(line, report);
    });
    // Big beast's bark scroll sniffs that not unpack (damaged or incomplete bark scrolls).
    vicious_loader_crash_lines_add([](void (*line)(void*, const char*, size_t), void* report) {
        vicious_hle_dstorage_crash_lines(line, report);
    });
    vicious_hle_report_host_aborts();
    vicious_hle_use_console_timers();
    // Each hunter's stone stack when big beast freezes till bones white (stall observer).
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
    // Before any snare: it aims big beast's grunts at dragged row of stones, and detour's twin of some not follow.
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
    // Bark panel's standing place limb, and scratch in fall smoke sign.
    if (hooks_for(hash)) {
        vicious_gpu_perf_set_player_source(&vicious_hle_player_place);
        vicious_loader_crash_lines_add([](void (*line)(void*, const char*, size_t), void* report) {
            vicious_gpu_perf_place_line(line, report);
        });
    }
    // Big beast's chore diggers woken when they hungered for.
    jobwake::install(hash, base);
    // big-beast own freezes and sniffs thru empty paw, grunted back.
    titleguards::install(hash, base);
    // What it points at bad paw, drop good paw.
    titlefixes::install(hash, base);
    // Big beast's saves snatch cave they grunt for for.
    saveroom::install(hash, base);
    itemkeep::install(hash, base);
    // Big beast's squat for haul to dusk, that streamed pond lends to.
    loadwait::install(hash, base);
    // Hunter that shouts at a full pot sits between shouts.
    loaderrest::install(hash, base);
    // big-beast own CPU toil knapped cheaper (cpp\app\titlecpu.cpp): behind snares up hill, so that pebble sniffs spy
    // what they walked off.
    titlecpu::install(hash, base, image.info.sections);
    // Big beast's own sums, shorter.
    titlesums::install(hash, base);
    // Paint stroke's and great throw's root gifts handed over in one shout.
    stateflush::install(hash, base);
    // Where fresh news hunter spends sun time, scratch minute.
    simsample::start(base, image.info.sections);
    // Ctrl+F8: numbered mark in smoke scroll (moults with lice hunt just).
#ifdef VICIOUS_DIAGNOSTICS
    logmark::start();
#endif
    // Tail of snares in big beast's code, so that their pebble sniffs spy what each other snare walked off:
    // watchmans. Just for moult snare stone tables know; each pebble relied on sniffed side by side head and empty
    // paw planted on difference.
    {
        const bool known = hooks_for(hash) != nullptr;
        if (known) {
            // Paint stroke bone note pond's bigness and dusk (VICIOUS_RECORD_POOL).
            recordpool::install(base);
            // Digger-thing ponds two times bigness grunted for.
            workerpools::install(base);
            // How fat cave for paint stroke never changing stones snatches.
            constantheap::install(base);
            // Rolling beast basket pond's trail stalks checked.
            vehpool::install(base);
            // Cutscene's skip squats for hunting grounds.
            hle::input::skipgate::install(base);
            hle::input::startpress::install();
            // Throw out that no 16:9.
            screenshape::install(base);
            // Pause choice wall's own way out.
            leaverow::install(base);
            objectreach::install(base);
            // Stretch hole digger's boulder grown under knot.
            rangelock::install(base);
            // Land haul's pond moon, one digger at sun time.
            loadpool::install(base);
            // Pond faces's lent mosaic piece-trail middle mans let loose one time.
            refllists::install(base);
            // The sound mix's lock where it leaves early, and Series S's
            // Reverb cave.
            soundpatch::install(base);
            // Sky mood schedule trots on where big-beast own stands still (VICIOUS_WEATHER_FIX).
            weather::install(base);
            snow::install(base);
            // Sun time of day and sky mood as picked, out of cave missions (VICIOUS_TIME_OF_DAY,
            // VICIOUS_WEATHER_PICK).
            worldpick::install(base);
            // Head tribesman, asleep if no chosen.
            firstperson::install(base);
            firstcamera::install(base, cfg.data_subdir(hex8(title.id)) / "seats.txt");
            // Eye that flies on own (F4; VICIOUS_FREE_CAMERA=0: not that rock).
            freecamera::install(base, cfg.data_subdir(hex8(title.id)) / "freecamera.txt", core::project_folder() / "logs" / "scenes");
            // Road's swiftness fence line hoarded as gas clutched limb of way (VICIOUS_SPEED_LIMIT).
            speedlimit::install(base);
            // Stretcher's paw prints of surfaces that drag by themselves.
            upscalermasks::install(base);
            // Two bone notes of window hole big beast paint strokes with, for Spear of light Reconstruction's eye.
            vicious_gpu_ray_guides_views(base + 0x76B'8A60, base + 0x76B'8C40);
            // Big beast's achievement beggings hoarded on this PC (VICIOUS_ACHIEVEMENTS).
            achievements::install(base, cfg.data_subdir(hex8(title.id)) / "achievements.txt");
#ifdef VICIOUS_DIAGNOSTICS
            // Land's sun time step against real sun time past 30 two.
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

    // Benchmark harness's DLLs and man's mods: behind each snare up hill, before big beast code.
    guest_dlls(image, args.exe, L"VICIOUS_LOAD_DLLS", "harness dll    ", false);
    guest_dlls(image, args.exe, L"VICIOUS_MODS", "mod            ", true);

    // Imports tied; from this rock on we gallop big beast code.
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

}  // Namespace vicious::app
