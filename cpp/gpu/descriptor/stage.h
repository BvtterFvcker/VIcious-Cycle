// Host views made once per record, for the lists of view slots a draw's
// tables are read through (stage.cpp says how they live and end).
#pragma once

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

// A draw state's place in the order of lists: its serial, given now if
// `serial` is 0; and its end.
uint64_t stage_live_begin(uint64_t serial);
void stage_live_end(uint64_t serial);

// ---- changes ----

void stage_changed(uint64_t start, uint64_t end);
uint64_t stage_moved();
uint64_t stage_seq();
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
// `touch` false: the guard's note of the bind (`bound_touch`) is the
// caller's (one that reads the guard's switch as exported and calls only
// with it on).
std::optional<Quick> stage_quick(const Record& r, bool touch = true);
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
// and the title range (address, bytes) the view reads there; with the copy's
// handle (a count of its own, let go with the view).
struct Resolved {
    mirror::ShadowRef copy;
    uint64_t address = 0;
    uint64_t len = 0;
    const void* arc = nullptr;
    Resolved() = default;
    Resolved(mirror::ShadowRef c, uint64_t a, uint64_t l);
    Resolved(const Resolved&) = delete;
    Resolved& operator=(const Resolved&) = delete;
    Resolved(Resolved&& o) noexcept;
    Resolved& operator=(Resolved&& o) noexcept;
    ~Resolved();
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
uint64_t stage_entry_used(uint32_t i);
std::array<uint64_t, 5> stage_bound_figures();
void stage_sweep();

// What `stage_carry` made of a placed buffer view named whole in its record,
// at the title's call: bytes of the fed heap, or why not.
enum class Way : size_t {
    // Bytes of the fed heap: the record carries their place and no view is
    // made.
    Bytes = 0,
    // Made as a view: typed; unordered access; its buffer or bytes not
    // wholly in the fed heap (outside the graphics heap, or no heap fed).
    Typed = 1,
    Unordered = 2,
    Outside = 3,
};
void stage_ways_add(Way way);
void stage_ways_report(double frames);
#ifdef VICIOUS_DIAGNOSTICS
void stage_ways_line(double frames);
void stage_line(double frames);
#endif

}  // namespace vicious::gpu::descriptor
