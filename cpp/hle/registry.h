// The export table and the runtime areas, and the modules of ours in them.
#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bridge/hle.h"

namespace vicious::hle {

// The table, in lookup order, with every module filled in.
std::span<const vicious_hle_module> table();
bool serves(const vicious_hle_module& m, std::string_view dll);
std::optional<uintptr_t> lookup(std::string_view dll, std::string_view name);
// The runtime areas, in query order.
const std::vector<std::vector<vicious_hle_interface>>& areas();

// A module of ours: its name, DLLs and exports, alive for the program.
struct Module {
    const char* name;
    std::vector<const char*> dlls;
    std::vector<vicious_hle_export> exports;
};
template <class F>
vicious_hle_export exported(const char* name, F* f) {
    return {name, std::char_traits<char>::length(name), reinterpret_cast<uintptr_t>(f)};
}

const Module& kernel_module();
const Module& xgameruntime_module();
const Module& lifecycle_module();
const Module& waits_module();
const Module& device_type_module();
const Module& xmem_module();
const Module& net_module();
const Module& d3d12x_module();
// The texture computer (texlayout.cpp) and the source resolver (media.cpp).
const Module& xg_module();
const Module& media_module();
// The pads, keyboard and mouse (input/hub.cpp).
const Module& gameinput_module();
// The addresses XMem flags allow, first and last (xmem.cpp).
std::pair<uintptr_t, uintptr_t> xmem_address_range(uint64_t flags);
// Keeps address room for the title's largest block aside: where (xmem.cpp).
void* xmem_keep_room();

// The runtime areas of ours.
std::vector<vicious_hle_interface> xsystem_interfaces();
std::vector<vicious_hle_interface> xgame_interfaces();
std::vector<vicious_hle_interface> storage_interfaces();
std::vector<vicious_hle_interface> xpackage_interfaces();
std::vector<vicious_hle_interface> xgamesave_interfaces();
std::vector<vicious_hle_interface> xasync_interfaces();
std::vector<vicious_hle_interface> xuser_interfaces();
std::vector<vicious_hle_interface> xnetworking_interfaces();
std::vector<vicious_hle_interface> display_interfaces();
std::vector<vicious_hle_interface> xstore_interfaces();
std::vector<vicious_hle_interface> xgameui_interfaces();
std::vector<vicious_hle_interface> speech_interfaces();
// Our installation's identifier (xpackage.cpp), which the store checks a
// package against.
std::string xpackage_identifier();

}  // namespace vicious::hle
