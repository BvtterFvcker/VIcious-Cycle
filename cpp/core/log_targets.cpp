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
constexpr Pair GPU[] = {
    {"vicious_gpu::allocators", "vicious_gpu::allocators"},
    {"vicious_gpu::barriers", "vicious_gpu::barriers"},
    {"vicious_gpu::bufahead", "vicious_gpu::bufahead"},
    {"vicious_gpu::bufobj", "vicious_gpu::bufobj"},
    {"vicious_gpu::bufobj::check", "vicious_gpu::bufobj::check"},
    {"vicious_gpu::bufobj::rings", "vicious_gpu::bufobj::rings"},
    {"vicious_gpu::bufobj::seen", "vicious_gpu::bufobj::seen"},
    {"vicious_gpu::buildnote", "vicious_gpu::buildnote"},
    {"vicious_gpu::burst", "vicious_gpu::burst"},
    {"vicious_gpu::busacct", "vicious_gpu::busacct"},
    {"vicious_gpu::bvh", "vicious_gpu::bvh"},
    {"vicious_gpu::byteviews", "vicious_gpu::byteviews"},
    {"vicious_gpu::cardmem", "vicious_gpu::cardmem"},
    {"vicious_gpu::cardmem::frametime", "vicious_gpu::cardmem::frametime"},
    {"vicious_gpu::cardmem::placeline", "vicious_gpu::cardmem::placeline"},
    {"vicious_gpu::cardzones", "vicious_gpu::cardzones"},
    {"vicious_gpu::console", "vicious_gpu::console"},
    {"vicious_gpu::constcheck", "vicious_gpu::constcheck"},
    {"vicious_gpu::copyback", "vicious_gpu::copyback"},
    {"vicious_gpu::copyback::buffers", "vicious_gpu::copyback::buffers"},
    {"vicious_gpu::copyback::readbacks", "vicious_gpu::copyback::readbacks"},
    {"vicious_gpu::copyslab", "vicious_gpu::copyslab"},
    {"vicious_gpu::copystat", "vicious_gpu::copystat"},
    {"vicious_gpu::cullfirst", "vicious_gpu::cullfirst"},
    {"vicious_gpu::descriptor", "vicious_gpu::descriptor"},
    {"vicious_gpu::descriptor::bound", "vicious_gpu::descriptor::bound"},
    {"vicious_gpu::descriptor::host", "vicious_gpu::descriptor::host"},
    {"vicious_gpu::descriptor::host::drawstat", "vicious_gpu::descriptor::host::drawstat"},
    {"vicious_gpu::descriptor::setnames", "vicious_gpu::descriptor::setnames"},
    {"vicious_gpu::descriptor::stage", "vicious_gpu::descriptor::stage"},
    {"vicious_gpu::descriptor::stage::ways", "vicious_gpu::descriptor::stage::ways"},
    {"vicious_gpu::device", "vicious_gpu::device"},
    {"vicious_gpu::dlss", "vicious_gpu::dlss"},
    {"vicious_gpu::dlssfg", "vicious_gpu::dlssfg"},
    {"vicious_gpu::draw", "vicious_gpu::draw"},
    {"vicious_gpu::drivercache", "vicious_gpu::drivercache"},
    {"vicious_gpu::dxgi", "vicious_gpu::dxgi"},
    {"vicious_gpu::dynres", "vicious_gpu::dynres"},
    {"vicious_gpu::fence", "vicious_gpu::fence"},
    {"vicious_gpu::fillclose", "vicious_gpu::fillclose"},
    {"vicious_gpu::finals", "vicious_gpu::finals"},
    {"vicious_gpu::formatviews", "vicious_gpu::formatviews"},
    {"vicious_gpu::frame", "vicious_gpu::frame"},
    {"vicious_gpu::frame_times", "vicious_gpu::frame_times"},
    {"vicious_gpu::framecap", "vicious_gpu::framecap"},
    {"vicious_gpu::frametiming", "vicious_gpu::frametiming"},
    {"vicious_gpu::framewaits", "vicious_gpu::framewaits"},
    {"vicious_gpu::halves", "vicious_gpu::halves"},
    {"vicious_gpu::hdr", "vicious_gpu::hdr"},
    {"vicious_gpu::heapfeed", "vicious_gpu::heapfeed"},
    {"vicious_gpu::heaps", "vicious_gpu::heaps"},
    {"vicious_gpu::heaptrack", "vicious_gpu::heaptrack"},
    {"vicious_gpu::host", "vicious_gpu::host"},
    {"vicious_gpu::host::cardwait", "vicious_gpu::host::cardwait"},
    {"vicious_gpu::host::frame_log", "vicious_gpu::host::frame_log"},
    {"vicious_gpu::host::presentq", "vicious_gpu::host::presentq"},
    {"vicious_gpu::host::sendprep", "vicious_gpu::host::sendprep"},
    {"vicious_gpu::host::sweepfree", "vicious_gpu::host::sweepfree"},
    {"vicious_gpu::hostmem", "vicious_gpu::hostmem"},
    {"vicious_gpu::hoststall", "vicious_gpu::hoststall"},
    {"vicious_gpu::indirect", "vicious_gpu::indirect"},
    {"vicious_gpu::list", "vicious_gpu::list"},
    {"vicious_gpu::made", "vicious_gpu::made"},
    {"vicious_gpu::maincore", "vicious_gpu::maincore"},
    {"vicious_gpu::memline", "vicious_gpu::memline"},
    {"vicious_gpu::memman", "vicious_gpu::memman"},
    {"vicious_gpu::memman::spill", "vicious_gpu::memman::spill"},
    {"vicious_gpu::memory", "vicious_gpu::memory"},
    {"vicious_gpu::menu", "vicious_gpu::menu"},
    {"vicious_gpu::meshreport", "vicious_gpu::meshreport"},
    {"vicious_gpu::mfg_unlock", "vicious_gpu::mfg_unlock"},
    {"vicious_gpu::mfg_unlocker", "vicious_gpu::mfg_unlocker"},
    {"vicious_gpu::mips", "vicious_gpu::mips"},
    {"vicious_gpu::mips::keptorder", "vicious_gpu::mips::keptorder"},
    {"vicious_gpu::nativeplace", "vicious_gpu::nativeplace"},
    {"vicious_gpu::neural", "vicious_gpu::neural"},
    {"vicious_gpu::nullviews", "vicious_gpu::nullviews"},
    {"vicious_gpu::nvprofile", "vicious_gpu::nvprofile"},
    {"vicious_gpu::object", "vicious_gpu::object"},
    {"vicious_gpu::ownedslab", "vicious_gpu::ownedslab"},
    {"vicious_gpu::pager", "vicious_gpu::pager"},
    {"vicious_gpu::passes", "vicious_gpu::passes"},
    {"vicious_gpu::passrec", "vicious_gpu::passrec"},
    {"vicious_gpu::pick", "vicious_gpu::pick"},
    {"vicious_gpu::pieces", "vicious_gpu::pieces"},
    {"vicious_gpu::pipeline", "vicious_gpu::pipeline"},
    {"vicious_gpu::pipeline::blobs", "vicious_gpu::pipeline::blobs"},
    {"vicious_gpu::pipeline::host", "vicious_gpu::pipeline::host"},
    {"vicious_gpu::pipeline::index", "vicious_gpu::pipeline::index"},
    {"vicious_gpu::pipeline::make", "vicious_gpu::pipeline::make"},
    {"vicious_gpu::pipeline::make::bulk", "vicious_gpu::pipeline::make::bulk"},
    {"vicious_gpu::pipeline::make::first", "vicious_gpu::pipeline::make::first"},
    {"vicious_gpu::pipeline::make::keep", "vicious_gpu::pipeline::make::keep"},
    {"vicious_gpu::pipeline::make::warm", "vicious_gpu::pipeline::make::warm"},
    {"vicious_gpu::pipeline::replace", "vicious_gpu::pipeline::replace"},
    {"vicious_gpu::pix", "vicious_gpu::pix"},
    {"vicious_gpu::planes", "vicious_gpu::planes"},
    {"vicious_gpu::poolheap", "vicious_gpu::poolheap"},
    {"vicious_gpu::poolheap::bytes", "vicious_gpu::poolheap::bytes"},
    {"vicious_gpu::query", "vicious_gpu::query"},
    {"vicious_gpu::queue", "vicious_gpu::queue"},
    {"vicious_gpu::queue::ahead", "vicious_gpu::queue::ahead"},
    {"vicious_gpu::queues", "vicious_gpu::queues"},
    {"vicious_gpu::ramacct", "vicious_gpu::ramacct"},
    {"vicious_gpu::ramkeep", "vicious_gpu::ramkeep"},
    {"vicious_gpu::reflex", "vicious_gpu::reflex"},
    {"vicious_gpu::reflex::latency", "vicious_gpu::reflex::latency"},
    {"vicious_gpu::reflex::split", "vicious_gpu::reflex::split"},
    {"vicious_gpu::regions", "vicious_gpu::regions"},
    {"vicious_gpu::renderfast", "vicious_gpu::renderfast"},
    {"vicious_gpu::renderlocks", "vicious_gpu::renderlocks"},
    {"vicious_gpu::renderopt", "vicious_gpu::renderopt"},
    {"vicious_gpu::resource", "vicious_gpu::resource"},
    {"vicious_gpu::root", "vicious_gpu::root"},
    {"vicious_gpu::rootsize", "vicious_gpu::rootsize"},
    {"vicious_gpu::rt", "vicious_gpu::rt"},
    {"vicious_gpu::rt::buildq", "vicious_gpu::rt::buildq"},
    {"vicious_gpu::rt::cache", "vicious_gpu::rt::cache"},
    {"vicious_gpu::safecopy", "vicious_gpu::safecopy"},
    {"vicious_gpu::sampler", "vicious_gpu::sampler"},
    {"vicious_gpu::shader_cache", "vicious_gpu::shader_cache"},
    {"vicious_gpu::shadow", "vicious_gpu::shadow"},
    {"vicious_gpu::sharpen", "vicious_gpu::sharpen"},
    {"vicious_gpu::shows", "vicious_gpu::shows"},
    {"vicious_gpu::signature", "vicious_gpu::signature"},
    {"vicious_gpu::skinstat", "vicious_gpu::skinstat"},
    {"vicious_gpu::slotfree", "vicious_gpu::slotfree"},
    {"vicious_gpu::sparse", "vicious_gpu::sparse"},
    {"vicious_gpu::staging", "vicious_gpu::staging"},
    {"vicious_gpu::stall", "vicious_gpu::stall"},
    {"vicious_gpu::stallstacks", "vicious_gpu::stallstacks"},
    {"vicious_gpu::streamed", "vicious_gpu::streamed"},
    {"vicious_gpu::streamline", "vicious_gpu::streamline"},
    {"vicious_gpu::submittimes", "vicious_gpu::submittimes"},
    {"vicious_gpu::tablefill", "vicious_gpu::tablefill"},
    {"vicious_gpu::tableslots", "vicious_gpu::tableslots"},
    {"vicious_gpu::texevents", "vicious_gpu::texevents"},
    {"vicious_gpu::texevents::mips", "vicious_gpu::texevents::mips"},
    {"vicious_gpu::texheap", "vicious_gpu::texheap"},
    {"vicious_gpu::texheap::make", "vicious_gpu::texheap::make"},
    {"vicious_gpu::texlevels", "vicious_gpu::texlevels"},
    {"vicious_gpu::texture", "vicious_gpu::texture"},
    {"vicious_gpu::titlewatch", "vicious_gpu::titlewatch"},
    {"vicious_gpu::viewhold", "vicious_gpu::viewhold"},
    {"vicious_gpu::vmcalls", "vicious_gpu::vmcalls"},
    {"vicious_gpu::watch", "vicious_gpu::watch"},
    {"vicious_gpu::watch::calls", "vicious_gpu::watch::calls"},
    {"vicious_gpu::wcdemand", "vicious_gpu::wcdemand"},
    {"vicious_gpu::wcheap", "vicious_gpu::wcheap"},
    {"vicious_gpu::writers", "vicious_gpu::writers"},
    {"vicious_pipeline::cache", "vicious_pipeline::cache"},
    {"victory_gpu::host", "victory_gpu::host"},
};

constexpr Pair HLE[] = {
    {"app_copyback", "vicious::copyback"},
    {"app_defaults", "vicious::defaults"},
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
    {"app_simsample", "vicious::simsample"},
    {"app_subrender", "vicious::subrender"},
    {"app_table_hooks", "vicious::hooks"},
    {"app_titlecpu", "vicious::titlecpu"},
    {"app_view_guard", "vicious::heap_events::view_guard"},
    {"apu", "vicious_hle::modules::apu"},
    {"audio", "vicious_hle::modules::audio"},
    {"audio_dev", "vicious_hle::modules::audio::dev"},
    {"audio_gaps", "vicious_hle::modules::audio::gaps"},
    {"audio_lock", "vicious_hle::modules::audio::lock"},
    {"benchfly", "vicious_hle::benchfly"},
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
    {"heapkeep", "vicious_hle::modules::heapkeep"},
    {"hookguard", "vicious_hle::hookguard"},
    {"host", "vicious_hle::host"},
    {"jitterguard", "vicious_hle::jitterguard"},
    {"kernel", "vicious_hle::modules::kernel"},
    {"keyboard_look", "vicious_hle::modules::mouselook"},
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
    {"recset", "vicious_hle::recset"},
    {"registry", "vicious_hle::registry"},
    {"runtime", "vicious_hle::runtime"},
    {"screenfx", "vicious_hle::screenfx"},
    {"settings", "vicious_hle::settings"},
    {"speech", "vicious_hle::modules::speech"},
    {"stallfeed", "vicious_hle::stallfeed"},
    {"storage", "vicious_hle::modules::storage"},
    {"title", "title"},
    {"titlecalls", "vicious_hle::benchfly::titlecalls"},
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
static_assert(std::is_sorted(std::begin(GPU), std::end(GPU), by_name), "GPU rows out of order");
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
        case Area::Gpu: return find(GPU, target, "vicious_gpu");
        case Area::Hle: return find(HLE, target, "vicious_hle");
        case Area::Loader: return find(LOADER, target, "vicious_loader");
        case Area::Prompts: return find(PROMPTS, target, "vicious_game::prompts");
        case Area::Translator: return "vicious_gpu::shader_replace";
        case Area::Full: break;
    }
    return target;
}

}  // namespace vicious::core
