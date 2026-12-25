// Host objects made, counted by who asked: one line beside the frame line
// where the log takes it (Debug).
//
// On Microsoft's runtime a committed buffer, a heap, a command allocator or
// a command list made on its own is an allocation of the graphics kernel's:
// mapped into the card's address space when made and taken out when freed,
// each with paging work on the card, and NVIDIA's driver then has every
// queue of the device wait on one fence at a later submission (kernel
// traces of two runs: 230 allocations a second, 580 paging operations, each
// queue told to wait eight times a frame). Under vkd3d-proton they are
// pieces of larger Vulkan allocations and cost nothing there. So what a
// frame makes is said by its maker, to be kept and used again instead.
#include "gpu/common.h"
#include "bridge/gpumem.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <tuple>
#include <vector>

namespace {

// (what, file, line): the strings live as long as the program.
struct Site {
    std::string_view what;
    std::string_view file;
    uint32_t line;
    bool operator<(const Site& o) const {
        return std::tie(what, file, line) < std::tie(o.what, o.file, o.line);
    }
};

std::mutex g_lock;
std::map<Site, std::pair<uint64_t, uint64_t>> g_made;

}  // namespace

extern "C" {

// One host object of kind `what`, `bytes` long, was made for the caller at
// `file`:`line`.
void vicious_gpu_made_at(const char* what, size_t what_len, const char* file, size_t file_len, uint32_t line,
                         uint64_t bytes) {
    if (!vicious::gpu::enabled(vicious::gpu::Level::Debug, "vicious_gpu::made")) return;
    std::lock_guard hold(g_lock);
    auto& entry = g_made[Site{{what, what_len}, {file, file_len}, line}];
    entry.first += 1;
    entry.second += bytes;
}

// Says what was made since the last line, per frame, most made first.
void vicious_gpu_made_log(double frames) {
    std::map<Site, std::pair<uint64_t, uint64_t>> made;
    {
        std::lock_guard hold(g_lock);
        made.swap(g_made);
    }
    std::vector<std::pair<Site, std::pair<uint64_t, uint64_t>>> sites(made.begin(), made.end());
    std::stable_sort(sites.begin(), sites.end(),
                     [](const auto& a, const auto& b) { return a.second.first > b.second.first; });
    uint64_t all = 0, bytes = 0;
    for (const auto& s : sites) {
        all += s.second.first;
        bytes += s.second.second;
    }
    std::string said;
    size_t shown = 0;
    for (const auto& [site, nb] : sites) {
        if (shown++ == 16) break;
        std::string_view file = site.file;
        if (size_t cut = file.find_last_of("/\\"); cut != std::string_view::npos) file = file.substr(cut + 1);
        if (!said.empty()) said += ", ";
        said += std::format("{} at {}:{} {:.2f} ({:.0f} KiB each)", site.what, file, site.line,
                            double(nb.first) / frames, double(nb.second) / double(std::max<uint64_t>(nb.first, 1)) / 1024.0);
    }
    uint64_t c[5] = {};
    vicious_gpu_heaps_counts(c);
    using namespace vicious::gpu;
    logf(Level::Debug, "vicious_gpu::made",
         "host objects made a frame: {:.1f} ({:.2f} MB) at {} places: {}; buffers placed in heaps of ours since the "
         "start: {} ({} given back, {} whose piece is lost), in {} heaps ({} released since the start)",
         double(all) / frames, double(bytes) / frames / 1e6, sites.size(), said, c[0], c[1], c[2], c[3], c[4]);
}

}  // extern "C"
