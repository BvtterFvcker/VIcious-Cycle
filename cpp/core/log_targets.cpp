// The module path each area's short log target is written under, so the log
// reads as it always has: the C++ passes a short name
// (`jitterguard`), the line goes out under its module (`vicious_hle::jitterguard`).
// A name not listed goes out under the area's own path. A new log target of
// the C++ gets its row here.
#include <algorithm>
#include <iterator>
#include <string_view>

#include "core/log.h"

namespace vicious::core {

namespace {

struct Pair {
    std::string_view name;
    std::string_view path;
};

// Sorted by name (looked up by halves).

constexpr Pair HLE[] = {
    {"app_copyback", "vicious::copyback"},
    {"app_defaults", "vicious::defaults"},
    {"app_firstperson", "vicious::firstperson"},
    {"app_freecamera", "vicious::freecamera"},
    {"app_heap_events", "vicious::heap_events"},
    {"app_hooks", "vicious::hooks"},
    {"app_jobwake", "vicious::jobwake"},
    {"app_logmark", "vicious::logmark"},
    {"app_main", "vicious"},
    {"app_mips", "vicious::mips"},
    {"app_phaseorder", "vicious::phaseorder"},
    {"app_phasesplit", "vicious::phasesplit"},
    {"app_pieces", "vicious::pieces"},
    {"app_prepare", "vicious::prepare"},
    {"app_run", "vicious::run"},
    {"app_saveroom", "vicious::saveroom"},
    {"app_simsample", "vicious::simsample"},
    {"app_subrender", "vicious::subrender"},
    {"app_table_hooks", "vicious::hooks"},
    {"app_titlecpu", "vicious::titlecpu"},
    {"app_titlefixes", "vicious::titlefixes"},
    {"app_weather", "vicious::weather"},
    {"apu", "vicious_hle::modules::apu"},
    {"audio", "vicious_hle::modules::audio"},
    {"audio_dev", "vicious_hle::modules::audio::dev"},
    {"audio_gaps", "vicious_hle::modules::audio::gaps"},
    {"audio_lock", "vicious_hle::modules::audio::lock"},
    {"childguard", "vicious_hle::childguard"},
    {"d3d12x", "vicious_hle::modules::d3d12x"},
    {"device_type", "vicious_hle::modules::xsystem::device_type"},
    {"display", "vicious_hle::modules::display"},
    {"dsp", "vicious_hle::modules::dsp"},
    {"dstorage", "vicious_hle::modules::dstorage"},
    {"dstorage_stats", "vicious_hle::modules::dstorage::stats"},
    {"dstorage_store", "vicious_hle::modules::dstorage::store"},
    {"files", "vicious_hle::modules::files"},
    {"fov", "vicious_hle::fov"},
    {"gameinput", "vicious_hle::modules::gameinput"},
    {"gameinput_mnk", "vicious_hle::modules::gameinput::mnk"},
    {"gameinput_script", "vicious_hle::modules::gameinput::script"},
    {"gameinput_sdl", "vicious_hle::modules::gameinput::sdl"},
    {"gameinput_stats", "vicious_hle::modules::gameinput::stats"},
    {"hookguard", "vicious_hle::hookguard"},
    {"host", "vicious_hle::host"},
    {"jitterguard", "vicious_hle::jitterguard"},
    {"kernel", "vicious_hle::modules::kernel"},
    {"lifecycle", "vicious_hle::modules::lifecycle"},
    {"media", "vicious_hle::modules::media"},
    {"mouselook", "vicious_hle::mouselook"},
    {"nativesize", "vicious_hle::nativesize"},
    {"net", "vicious_hle::modules::net"},
    {"placement", "vicious_hle::modules::placement"},
    {"population", "vicious_hle::population"},
    {"rainrange", "vicious_hle::rainrange"},
    {"recguard", "vicious_hle::recguard"},
    {"recordside", "vicious_hle::modules::placement::recordside"},
    {"runtime", "vicious_hle::runtime"},
    {"screenfx", "vicious_hle::screenfx"},
    {"settings", "vicious_hle::settings"},
    {"speech", "vicious_hle::modules::speech"},
    {"stallfeed", "vicious_hle::stallfeed"},
    {"storage", "vicious_hle::modules::storage"},
    {"title", "title"},
    {"waits", "vicious_hle::modules::waits"},
    {"xasync", "vicious_hle::modules::xasync"},
    {"xg", "vicious_hle::modules::xg"},
    {"xgame", "vicious_hle::modules::xgame"},
    {"xgameruntime", "vicious_hle::modules::xgameruntime"},
    {"xgamesave", "vicious_hle::modules::xgamesave"},
    {"xgameui", "vicious_hle::modules::xgameui"},
    {"xmem", "vicious_hle::modules::xmem"},
    {"xnetworking", "vicious_hle::modules::xnetworking"},
    {"xpackage", "vicious_hle::modules::xpackage"},
    {"xstore", "vicious_hle::modules::xstore"},
    {"xuser", "vicious_hle::modules::xuser"},
};

constexpr Pair LOADER[] = {
    {"after", "vicious_loader::after"},
    {"console_insn", "vicious_loader::console_insn"},
    {"detour", "vicious_loader::detour"},
    {"movieskip", "vicious_loader::movieskip"},
    {"relocate", "vicious_loader::relocate"},
    {"threads", "vicious_loader::threads"},
    {"thunks", "vicious_loader::thunks"},
    {"tls", "vicious_loader::tls"},
    {"tls_watch", "vicious_loader::tls_watch"},
    {"windows", "vicious_loader::windows"},
};

constexpr Pair PROMPTS[] = {
    {"hook", "vicious_game::prompts::hook"},
    {"playstation", "vicious_game::prompts::playstation"},
};

// The halves lookup needs every table in order.
constexpr bool by_name(const Pair& a, const Pair& b) { return a.name < b.name; }
static_assert(std::is_sorted(std::begin(HLE), std::end(HLE), by_name), "HLE rows out of order");
static_assert(std::is_sorted(std::begin(LOADER), std::end(LOADER), by_name), "LOADER rows out of order");
static_assert(std::is_sorted(std::begin(PROMPTS), std::end(PROMPTS), by_name), "PROMPTS rows out of order");

template <size_t N>
std::string_view find(const Pair (&rows)[N], std::string_view name, std::string_view fallback) {
    auto at = std::lower_bound(std::begin(rows), std::end(rows), name,
                               [](const Pair& p, std::string_view n) { return p.name < n; });
    return at != std::end(rows) && at->name == name ? at->path : fallback;
}

}  // namespace

std::string_view log_path(Area area, std::string_view target) {
    switch (area) {
        case Area::Gpu: return target;
        case Area::Hle: return find(HLE, target, "vicious_hle");
        case Area::Loader: return find(LOADER, target, "vicious_loader");
        case Area::Prompts: return find(PROMPTS, target, "vicious_game::prompts");
        case Area::Translator: return "vicious_gpu::shader_replace";
        case Area::Full: break;
    }
    return target;
}

}  // namespace vicious::core
