// The table of everything we implement. Each export answers under the name
// the title imports; a module answers for the DLLs it names.
#include "hle/registry.h"

#include <mutex>
#include <string>

#include "hle/audio/audio.h"
#include "hle/common.h"
#include "hle/dstorage.h"
#include "hle/files.h"
#include "hle/placement.h"
#include "bridge/gpumirror.h"

namespace vicious::hle {
namespace {

// The lookup order.
enum Slot : size_t {
    kKernel,
    kXGameRuntime,
    kGameInput,
    kD3D12X,
    kAudio,
    kDsp,
    kXg,
    kApu,
    kMedia,
    kDStorage,
    kFiles,
    kLifecycle,
    kNet,
    kPlacement,
    kWaits,
    kXMem,
    kDeviceType,
    kSlots,
};

// The query order of the runtime areas.
enum Area : size_t {
    kXAsync,
    kXUser,
    kXSystem,
    kXGame,
    kStorage,
    kXNetworking,
    kXPackage,
    kDisplay,
    kXGameSave,
    kXStore,
    kXGameUi,
    kSpeech,
    kAreas,
};

struct Tables {
    std::vector<vicious_hle_module> modules = std::vector<vicious_hle_module>(kSlots);
    std::vector<std::vector<vicious_hle_interface>> areas = std::vector<std::vector<vicious_hle_interface>>(kAreas);
};

Tables& raw() {
    static Tables t;
    return t;
}

vicious_hle_module view(const Module& m) {
    return {m.name, std::char_traits<char>::length(m.name), m.dlls.data(), m.dlls.size(), m.exports.data(),
            m.exports.size()};
}

Tables& tables() {
    static std::once_flag once;
    std::call_once(once, [] {
        Tables& t = raw();
        t.modules[kKernel] = view(kernel_module());
        t.modules[kXGameRuntime] = view(xgameruntime_module());
        t.modules[kGameInput] = view(gameinput_module());
        t.modules[kLifecycle] = view(lifecycle_module());
        t.modules[kWaits] = view(waits_module());
        t.modules[kDeviceType] = view(device_type_module());
        t.modules[kPlacement] = view(placement::module());
        t.modules[kXMem] = view(xmem_module());
        t.modules[kFiles] = view(files::module());
        t.modules[kD3D12X] = view(d3d12x_module());
        t.modules[kNet] = view(net_module());
        t.modules[kDStorage] = view(dstorage::module());
        t.modules[kAudio] = view(audio::module());
        t.modules[kDsp] = view(audio::reverb_module());
        t.modules[kApu] = view(audio::opus_module());
        t.modules[kXg] = view(xg_module());
        t.modules[kMedia] = view(media_module());
        t.areas[kXSystem] = xsystem_interfaces();
        t.areas[kXGame] = xgame_interfaces();
        t.areas[kStorage] = storage_interfaces();
        t.areas[kXPackage] = xpackage_interfaces();
        t.areas[kXGameSave] = xgamesave_interfaces();
        t.areas[kXAsync] = xasync_interfaces();
        t.areas[kXUser] = xuser_interfaces();
        t.areas[kXNetworking] = xnetworking_interfaces();
        t.areas[kDisplay] = display_interfaces();
        t.areas[kXStore] = xstore_interfaces();
        t.areas[kXGameUi] = xgameui_interfaces();
        t.areas[kSpeech] = speech_interfaces();
        // The GPU side's regions read the mapped pages from xmem's table.
        vicious_gpu_regions_mapped_pages_from(vicious_hle_xmem_mapped_pages);
    });
    return raw();
}

}  // namespace

std::span<const vicious_hle_module> table() { return tables().modules; }

const std::vector<std::vector<vicious_hle_interface>>& areas() { return tables().areas; }

bool serves(const vicious_hle_module& m, std::string_view dll) {
    const std::string lower = core::lower(dll);
    for (size_t i = 0; i < m.dll_count; ++i)
        if (matches(m.dlls[i], lower)) return true;
    return false;
}

std::optional<uintptr_t> lookup(std::string_view dll, std::string_view name) {
    for (const auto& m : table()) {
        if (!serves(m, dll)) continue;
        for (size_t i = 0; i < m.export_count; ++i)
            if (std::string_view(m.exports[i].name, m.exports[i].name_len) == name) return m.exports[i].address;
    }
    return std::nullopt;
}

}  // namespace vicious::hle

using namespace vicious::hle;

extern "C" {

const vicious_hle_module* vicious_hle_modules(size_t* count) {
    const auto t = table();
    *count = t.size();
    return t.data();
}

int32_t vicious_hle_lookup(const char* dll, size_t dll_len, const char* name, size_t name_len, uintptr_t* address) {
    const auto found = lookup({dll, dll_len}, {name, name_len});
    if (!found) return 0;
    *address = *found;
    return 1;
}

}  // extern "C"
