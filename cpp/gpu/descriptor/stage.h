// Host views made once per record, for the lists of view slots a draw's
// tables are read through (stage.cpp says how they live and end).
#pragma once

#include <span>

#include "gpu/descriptor/descriptor.h"
#include "gpu/descriptor/host.h"

namespace vicious::gpu::descriptor {

// ---- the staged region ----

// Staging slots `base..base + slots` of the shader-visible view heap `heap`
// (its slot 0 at `cpu`, `step` bytes apart) hold the staged views; its table
// of raw view shifts is `shifts`. The first view heap made gives them; a
// later one is told nothing.
void stage_use_region(ID3D12DescriptorHeap* heap, uint64_t cpu, uint32_t step, uint32_t base, uint32_t slots,
                      Shifts* shifts);
// Whether `heap` is the view heap that holds the staged views.
bool stage_region_in(ID3D12DescriptorHeap* heap);
// The staging slot heap slot `index` is, numbered from 0; none outside the
// region.
std::optional<size_t> stage_numbered(uint32_t index);

// ---- the order of lists ----

// A draw state's place in the order of lists: its serial, given now; and
// its end.
uint64_t stage_live_begin();
void stage_live_end(uint64_t serial);
// The last serial given and the oldest live list's serial (UINT64_MAX:
// none), read under one lock: for host::retire_as, whose objects a list
// recorded but not run yet may name as a staged view's may be.
std::pair<uint64_t, uint64_t> stage_list_watermark();

// ---- changes ----

void stage_changed(uint64_t start, uint64_t end);
void stage_texture_changed(uint64_t start, uint64_t end);
// The same for many mip handles, in one go.
void stage_handles_changed(std::span<const uint64_t> handles);
uint64_t stage_moved();
uint64_t stage_seq();
uint64_t stage_buffers_seq();
std::optional<std::vector<std::pair<uint64_t, uint64_t>>> stage_changes_in(uint64_t after, uint64_t upto);
bool stage_met_since(uint64_t stamp, uint64_t start, uint64_t end);
void stage_left(uint64_t start, uint64_t end);
void stage_forgot(uint32_t i, uint32_t generation);

// ---- what a bind takes ----

// What a record's slot is, found with no lookup: its heap slot, whether it
// views a texture, whether the record carried it.
struct Quick {
    uint32_t index;
    bool texture;
    bool carried;
};
std::optional<Quick> stage_quick(const Record& r);
std::optional<std::pair<uint64_t, uint32_t>> stage_carried_bytes(const Record& r);
#ifdef VICIOUS_DIAGNOSTICS
bool stage_of_ended_set(uint32_t index);
#endif

// Where a staged slot was found.
enum class Found : uint32_t {
    // The kept views of table entries.
    Table = 0,
    // The record carried it.
    Carried = 1,
    // The binding thread's own views of per-frame memory, or the kept views
    // of placed memory.
    Fallback = 2,
};

// A buffer view's host copy as `host_buffer_copy_by` resolved it: the copy,
// and the title range (address, bytes) the view reads there.
struct Resolved {
    mirror::ShadowRef copy;
    uint64_t address = 0;
    uint64_t len = 0;
    Resolved() = default;
    Resolved(mirror::ShadowRef c, uint64_t a, uint64_t l) : copy(std::move(c)), address(a), len(l) {}
    Resolved(const Resolved&) = delete;
    Resolved& operator=(const Resolved&) = delete;
    Resolved(Resolved&&) noexcept = default;
    Resolved& operator=(Resolved&&) noexcept = default;
};

struct Kept;
struct Framed;

// A staged view's slot as a live list takes it, and what the view is. It is
// used within the bind that took it.
struct Taken {
    const Kept* kept = nullptr;
    const Framed* framed = nullptr;
    Found found = Found::Table;
    bool made = false;

    uint32_t index() const;
    const View& view() const;
    // Its resolved copy, with the stamp of its making and the range whose
    // changes make it again.
    const Resolved* resolved() const;
    uint64_t stamp() const;
    std::pair<uint64_t, uint64_t> range() const;
    // Of a texture view, what a use of it finds it to be, if its making
    // kept that.
    const TextureUse* texture() const;
    // Diagnostics: what the making of the view noted (0: nothing).
    uint8_t why() const;
};

// What a record's entry of a table's list is.
struct Got {
    enum Kind : uint32_t {
        // A staged view.
        Staged = 0,
        // A view to make at a single slot of the list's (no staging slot).
        Direct = 1,
        // A view the host refused: a null view of its kind at a single slot.
        Refused = 2,
        // No view: the null slot.
        Gone = 3,
        // A view the list makes itself: a constant buffer view, or a sampler.
        Other = 4,
    } kind = Gone;
    Taken taken;
    View view;

    static Got staged(Taken t) {
        Got g;
        g.kind = Staged;
        g.taken = t;
        return g;
    }
    static Got of(Kind k, const View& v) {
        Got g;
        g.kind = k;
        g.view = v;
        return g;
    }
};

Got stage_take(const Record& r, uint64_t live);
std::optional<Taken> stage_find(const Record& r, uint64_t live);
bool stage_per_frame(const View& view);
std::array<uint32_t, 5> stage_carry(const View& view, uint32_t i, uint32_t generation);
bool stage_of_nothing(const View& view);
void stage_sweep();

#ifdef VICIOUS_DIAGNOSTICS
void stage_line(double frames);
#endif

}  // namespace vicious::gpu::descriptor
