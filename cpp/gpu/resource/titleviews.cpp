// The title's views of its physical pages, as the runtime maps them
// (vicious_hle xmem: each allocation of physical pages a section, each
// mapping a view of consecutive pages of it): which title memory views show
// now (titleviews_shown, what makes it readable in place), and which other
// addresses show the same bytes (titleviews_aliases_of_block, for the write
// guards).
#include "gpu/resource/views.h"

#include <map>
#include <set>
#include <shared_mutex>

#include "core/readerslock.h"
#include "gpu/mirror/shared.h"

namespace vicious::gpu::resource {

namespace {

// A view: bytes, the section's handle, the offset in it.
struct View {
    size_t len;
    size_t section;
    uint64_t offset;
};

struct Views {
    // By address.
    std::map<size_t, View> views;
    // By section bytes, one 64 KiB block at a time (section, offset): the
    // addresses of the views' blocks that show them. The title maps the same
    // physical pages at more than one address (Bink's video planes: once for
    // the GPU, once 0x600000000 lower for its decoder), and the write guards
    // must guard every address a block shows at (titleviews_aliases_of_block).
    std::map<std::pair<size_t, uint64_t>, std::set<size_t>> by_bytes;

    // Adds (or, with `add` false, removes) the blocks of the view at `at` to
    // by_bytes. Views not aligned to blocks are left out.
    void index(size_t at, const View& view, bool add);
};

// (Asked for every read of title memory by every thread; written at a
// mapping.)
core::ReadersLock g_lock;
Views g_views;

// The unit of Views::by_bytes: the write guards' block.
constexpr size_t ALIAS_BLOCK = size_t(64) << 10;

void Views::index(size_t at, const View& view, bool add) {
    if (at % ALIAS_BLOCK != 0 || view.offset % ALIAS_BLOCK != 0) return;
    for (size_t i = 0; i < view.len / ALIAS_BLOCK; i++) {
        std::pair<size_t, uint64_t> key{view.section, view.offset + uint64_t(i * ALIAS_BLOCK)};
        size_t address = at + i * ALIAS_BLOCK;
        if (add) {
            by_bytes[key].insert(address);
        } else if (auto it = by_bytes.find(key); it != by_bytes.end()) {
            it->second.erase(address);
            if (it->second.empty()) by_bytes.erase(it);
        }
    }
}

// The view holding `at`, if any.
std::map<size_t, View>::const_iterator holding(const Views& v, size_t at) {
    auto it = v.views.upper_bound(at);
    if (it == v.views.begin()) return v.views.end();
    --it;
    return it->first + it->second.len > at ? it : v.views.end();
}

}  // namespace

std::vector<size_t> titleviews_aliases_of_block(size_t block) {
    std::shared_lock g(g_lock);
    auto it = holding(g_views, block);
    if (it == g_views.views.end()) return {};
    std::pair<size_t, uint64_t> key{it->second.section, it->second.offset + uint64_t(block - it->first)};
    auto set = g_views.by_bytes.find(key);
    if (set == g_views.by_bytes.end()) return {};
    std::vector<size_t> out;
    for (size_t a : set->second)
        if (a != block) out.push_back(a);
    return out;
}

void titleviews_title_memory_view(size_t at, size_t len, size_t section, uint64_t offset) {
    {
        std::lock_guard g(g_lock);
        View view{len, section, offset};
        if (auto it = g_views.views.find(at); it != g_views.views.end()) {
            View old = it->second;
            it->second = view;
            g_views.index(at, old, false);
        } else {
            g_views.views.emplace(at, view);
        }
        g_views.index(at, view, true);
    }
    // Writable from now on: guarded blocks at other addresses of these bytes
    // are noted written (the watch; not under our lock, which the guards take
    // after their own).
    mirror::watch_views_mapped(at, len);
}

void titleviews_views_gone(size_t at, size_t len) {
    std::lock_guard g(g_lock);
    if (g_views.views.empty()) return;
    size_t end = at > SIZE_MAX - len ? SIZE_MAX : at + len;
    std::vector<size_t> gone;
    if (auto it = holding(g_views, at); it != g_views.views.end()) gone.push_back(it->first);
    size_t from = at == SIZE_MAX ? SIZE_MAX : at + 1;
    if (from < end)
        for (auto it = g_views.views.lower_bound(from); it != g_views.views.end() && it->first < end; ++it)
            gone.push_back(it->first);
    for (size_t base : gone) {
        auto it = g_views.views.find(base);
        if (it == g_views.views.end()) continue;
        View view = it->second;
        g_views.views.erase(it);
        g_views.index(base, view, false);
    }
}

bool titleviews_shown(size_t at, size_t len) {
    std::shared_lock g(g_lock);
    size_t end = at + std::max<size_t>(len, 1);
    auto it = holding(g_views, at);
    if (it == g_views.views.end()) return false;
    size_t reached = it->first + it->second.len;
    while (reached < end) {
        auto next = g_views.views.find(reached);
        if (next == g_views.views.end()) return false;
        reached += next->second.len;
    }
    return true;
}

}  // namespace vicious::gpu::resource

using namespace vicious::gpu::resource;

extern "C" {

// The mirror's C++ (gpumirror.h): the write guards' aliases, the gone views
// and the readable-in-place ask.
void vicious_gpu_titleviews_aliases(size_t address, void (*cb)(void* ctx, size_t alias), void* ctx) {
    for (size_t alias : titleviews_aliases_of_block(address)) cb(ctx, alias);
}

void vicious_gpu_titleviews_gone(size_t at, size_t len) { titleviews_views_gone(at, len); }

int32_t vicious_gpu_titleviews_shown(size_t at, size_t len) { return titleviews_shown(at, len) ? 1 : 0; }

// The C export (gpuviews.h): the runtime's mapping, through
// vicious_gpu::title_memory_view.
void vicious_gpu_titleviews_view(size_t at, size_t len, size_t section, uint64_t offset) {
    titleviews_title_memory_view(at, len, section, offset);
}

}  // extern "C"
