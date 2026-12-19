// The descriptor modules' checks (cpp\gpu\descriptor\): the views table's
// cap on entries no resource releases, and the layouts the draw state
// reads with no call (the shared structs, the record's kind bits). Header
// only: the table is checked through `Views::entry_kept_by` with
// `Views::entry_plain` (the table with the bound off, as `entry_made` is
// unless VICIOUS_CAP_GUARD is set), so no descriptor library is linked.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "bridge/gpudescriptor.h"
#include "gpu/descriptor/descriptor.h"

using namespace vicious::gpu::descriptor;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

// A placed texture view whose words are all `n`.
View placed_of(uint32_t n) {
    std::array<uint32_t, 14> resource;
    std::array<uint32_t, 16> desc;
    resource.fill(n);
    desc.fill(n);
    return View::placed(false, resource.data(), desc.data());
}

// Whether `words` (an entry and its generation) still name `view`.
bool named(const Views& views, std::array<uint32_t, 2> words, const View& view) {
    return words[0] < views.list.size() && views.list[words[0]].second == words[1] &&
           views.list[words[0]].first == view;
}

// `Views::entry_kept` with the bound off.
std::array<uint32_t, 2> kept(Views& views, const View& view, size_t cap) {
    return views.entry_kept_by(view, cap, [&](const View& v) { return views.entry_plain(v); });
}

}  // namespace

// Entries of views no resource releases stay under their cap: the oldest
// go stale, the newest still name their views, entries are reused rather
// than added, and views of resources are never dropped.
void test_descriptor_ownerless() {
    Views views;
    std::array<uint32_t, 2> words[10];
    for (uint32_t n = 0; n < 10; n++) words[n] = kept(views, placed_of(n), 4);
    check(views.index.size() == 4, "ownerless: four kept");
    check(views.list.size() <= 5, "ownerless: entries reused, not added");
    for (uint32_t n = 0; n < 6; n++) check(!named(views, words[n], placed_of(n)), "ownerless: an old entry stale");
    for (uint32_t n = 6; n < 10; n++) check(named(views, words[n], placed_of(n)), "ownerless: a new entry kept");
    check(kept(views, placed_of(9), 4) == words[9], "ownerless: a kept view's entry again");
    View shader = View::shader(0x1234, nullptr);
    auto shown = kept(views, shader, 4);
    for (uint32_t n = 10; n < 40; n++) kept(views, placed_of(n), 4);
    check(named(views, shown, shader), "ownerless: a view of a resource never dropped");
    check(views.list.size() <= 6, "ownerless: the list stays small");
    for (uint32_t n = 40; n < 60; n++) kept(views, placed_of(n), 0);
    check(views.index.size() == 1 + 4 + 20, "ownerless: a cap of 0 keeps all");
}

// The layouts the bridge header shares: the record, the view, the heap
// heads, the texture side; the kind bits of a record's generation word.
void test_descriptor_layouts() {
    check(sizeof(vicious_gpu_descriptor_view) == 144, "layouts: view");
    check(sizeof(vicious_gpu_descriptor_record) == 28, "layouts: record");
    check(sizeof(vicious_gpu_descriptor_heap_head) == 56, "layouts: title heap head");
    check(sizeof(vicious_gpu_host_heap_head) == 96, "layouts: host heap head");
    check(sizeof(vicious_gpu_texture_side) == 32, "layouts: texture side");
    check(KIND_SHIFT == VICIOUS_GPU_DESCRIPTOR_KIND_SHIFT, "layouts: kind shift");
    check(GENERATIONS == (1u << KIND_SHIFT) - 1, "layouts: generations under the kind bits");
}

int test_descriptors_failures() { return failures; }
