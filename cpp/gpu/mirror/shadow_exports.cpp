// The host copies' C names: the handle (the copy itself, holding one
// reference of it while it lives), what a list asks of a copy, and the
// exports the other modules call.
#include "bridge/gpuhost.h"
#include "gpu/mirror/shadow.h"

namespace vicious::gpu::mirror {

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;

Ask ask_of(uint32_t who, uint64_t declared) { return Ask{Who(who), declared}; }

// VICIOUS_BUS_ACCOUNT: an ask for the copy, by who.
void bus_asked(Shadow* s, Who who) { busacct_asked(s->id, s->len, s->bus_place(), who); }

// Diagnostics: a list's use of a buffer object's copy while a write lock on
// the object is open (the two watched rings).
void rings_used([[maybe_unused]] const ObjectRef& object, [[maybe_unused]] uint64_t address,
                [[maybe_unused]] uint64_t asked, [[maybe_unused]] uint64_t len, [[maybe_unused]] Who who) {
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_bufobj_rings_used(object.get(), address, asked, len, uint32_t(who));
#endif
}

}  // namespace

// The copy's handle: the copy itself, with a reference of the taker's. One
// copy's handles are all the same pointer.
const void* shadow_arc(Shadow* s) {
    shadow_retain(s);
    return s;
}

// A handle's reference goes.
void shadow_arc_drop(const void* arc) { shadow_release(static_cast<Shadow*>(const_cast<void*>(arc))); }

// host::retire: the copy goes once no running submission can
// still read it (and at once if none runs).
void shadow_retire(ShadowRef s) {
    if (!s) return;
    vicious_gpu_hostdev_retire_shadow(s.get());
}

// ---- what a list asks of a copy

namespace {

// An ask of list for asked bytes at address (by ask) of a copy whose card
// buffer is the layer's: nothing to bring up to date; the copy, and with it
// its buffer, lives until the list is reset, and the submission's plan counts
// it as read by the list (the list's hold_copy, once per list). Whether this
// was the list's first hold of it. A buffer object's copy also notes the use
// if a write lock on the object is open now: a list's read of it under an
// open lock is asked here, or follows an ask in the same list made while that
// lock was open (bufobj's opened).
bool owned_use(Shadow* s, const void* list, uint64_t address, uint64_t asked, Ask ask) {
    uint64_t len = std::min(asked, s->start + s->len - address);
    bool first = vicious_gpu_hostlist_hold_copy(list, s) != 0;
    // A buffer object's copy: its truth is title memory, which is not the
    // GPU's. A list that uses it while a write lock on it is open is noted
    // (the open-lock count), and the first use of each list said to the
    // open-lock diagnostic of the two watched rings.
    if (s->uploaded) {
        if (s->uploaded.lock_open() && vicious_gpu_hostlist_note_open_use(list, s->uploaded.get()))
            rings_used(s->uploaded, address, asked, len, ask.who);
        return first;
    }
    // The fed heap: its truth is title memory, not the GPU's. With the feed's
    // check the list notes the read, for its submission.
    if (s->fed) {
#ifdef VICIOUS_DIAGNOSTICS
        if (heapfeed_check_on()) vicious_gpu_list_fed_read(list, address, len, uint32_t(ask.who), ask.declared);
#endif
        return first;
    }
    // Title memory in place: the title's own bytes, nothing kept apart.
    if (s->in_place) return first;
#ifdef VICIOUS_DIAGNOSTICS
    regions_kept(size_t(address), size_t(len));
#endif
    return first;
}

}  // namespace

// ---- the objects a copy holds

ObjectRef::ObjectRef(const void* p, bool adopt) : p_(p) {
    if (p_ && !adopt) vicious_gpu_bufobj_clone(p_);
}

ObjectRef::ObjectRef(const ObjectRef& o) : p_(o.p_) {
    if (p_) vicious_gpu_bufobj_clone(p_);
}

ObjectRef::~ObjectRef() {
    if (p_) vicious_gpu_bufobj_release(p_);
}

bool ObjectRef::in_class() const { return p_ && vicious_gpu_bufobj_in_class(p_) != 0; }
bool ObjectRef::lock_open() const { return p_ && vicious_gpu_bufobj_lock_open(p_) != 0; }
size_t ObjectRef::start() const { return p_ ? vicious_gpu_bufobj_start(p_) : 0; }
size_t ObjectRef::len() const { return p_ ? vicious_gpu_bufobj_len(p_) : 0; }

HeldRef::HeldRef() : p_(vicious_gpu_held_new()) {}

HeldRef::~HeldRef() {
    if (p_) vicious_gpu_held_drop(p_);
}

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

namespace {

Shadow* of(const void* s) { return static_cast<Shadow*>(const_cast<void*>(s)); }

}  // namespace

extern "C" {

// ---- what a list asks of a copy (self_arc: the copy's handle, unused: the
// list is the C++ object's address)

// A use by list of len bytes at address of a copy it asked for already
// (refresh) with nothing emptied since (the list's refresh_key): the list
// holds the copy and brings it up to date, so what is left of the ask is the
// window's use noted (used_again) and, for a buffer object's copy, the list's
// use of it while a write lock on it is open (a lock may open between two
// uses).
void vicious_gpu_shadow_used_by(const void* shadow, const void* self_arc, const void* list, uint64_t address,
                                uint64_t len, uint32_t who, uint64_t declared) {
    (void)self_arc;
    (void)declared;
    Shadow* s = of(shadow);
    s->place.asked(Who(who));
    bus_asked(s, Who(who));
    s->used_again();
    if (s->uploaded && s->uploaded.lock_open() && vicious_gpu_hostlist_note_open_use(list, s->uploaded.get()))
        rings_used(s->uploaded, address, len, std::min(len, s->start + s->len - address), Who(who));
}

// Brings len bytes at address up to date when list is submitted, and keeps
// the copy alive until the list is reset. who and declared: who asks, and
// what the title declared (diagnostics, askwhy).
void vicious_gpu_shadow_refresh(const void* shadow, const void* self_arc, const void* list, uint64_t address,
                                uint64_t len, uint32_t who, uint64_t declared) {
    (void)self_arc;  // the copy is `shadow`
    VICIOUS_GPU_ZONE_FINE("mirror: refresh asked");
    Shadow* s = of(shadow);
    s->place.asked(Who(who));
    bus_asked(s, Who(who));
    // The layer's card buffer: only held.
    if (s->owned) {
        owned_use(s, list, address, len, ask_of(who, declared));
        return;
    }
    uint64_t n = std::min(len, s->start + s->len - address);
    vicious_gpu_hostlist_defer_refresh(list, s, size_t(address), size_t(n), who, declared);
}

// Refreshes in one call, each as vicious_gpu_shadow_refresh: the ranges of
// copies that are not the layer's go to the list together, under one lock of
// its deferred work. A copy that is the layer's is used where it stands in
// the order, after the ranges before it are sent.
static_assert(sizeof(vicious_gpu_shadow_refresh_item) == 48);
static_assert(sizeof(vicious_gpu_list_refresh) == 40);
void vicious_gpu_shadow_refresh_many(const void* list, const vicious_gpu_shadow_refresh_item* items, size_t n) {
    VICIOUS_GPU_ZONE_FINE("mirror: refreshes asked in a batch");
    std::vector<vicious_gpu_list_refresh> ranges;
    ranges.reserve(n);
    auto send = [&] {
        if (ranges.empty()) return;
        vicious_gpu_hostlist_defer_refresh_many(list, ranges.data(), ranges.size());
        ranges.clear();
    };
    for (size_t i = 0; i < n; ++i) {
        const vicious_gpu_shadow_refresh_item& item = items[i];
        Shadow* s = of(item.shadow);
        s->place.asked(Who(item.who));
        bus_asked(s, Who(item.who));
        if (s->owned) {
            send();
            owned_use(s, list, item.address, item.len, ask_of(item.who, item.declared));
            continue;
        }
        const uint64_t n_bytes = std::min(item.len, s->start + s->len - item.address);
        ranges.push_back(vicious_gpu_list_refresh{s, size_t(item.address), size_t(n_bytes), item.declared, item.who, 0});
    }
    send();
}

// Diagnostics (the bind path's repeat check): whether refresh of len bytes at
// address in list would push nothing now: the list asked it since its
// refreshes were last emptied, or holds this copy whose card buffer is the
// layer's.
int32_t vicious_gpu_shadow_refresh_asked(const void* shadow, const void* self_arc, const void* list, uint64_t address,
                                         uint64_t len) {
    (void)self_arc;  // the copy is `shadow`
    Shadow* s = of(shadow);
    if (s->owned) return vicious_gpu_hostlist_holds_copy(list, s);
    uint64_t n = std::min(len, s->start + s->len - address);
    return vicious_gpu_hostlist_refresh_asked(list, s, size_t(address), size_t(n));
}

int32_t vicious_gpu_shadow_owned_use(const void* shadow, const void* self_arc, const void* list, uint64_t address,
                                     uint64_t asked, uint32_t who, uint64_t declared) {
    (void)self_arc;  // the copy is `shadow`
    return owned_use(of(shadow), list, address, asked, ask_of(who, declared)) ? 1 : 0;
}

// Brings exactly len bytes at address up to date when list is submitted,
// copied whole from title memory with nothing asked of the guards or the
// write watch (take_exact): a root view read by the engine's size (rootsize).
// Keeps the copy alive until the list is reset.
void vicious_gpu_shadow_refresh_exact(const void* shadow, const void* self_arc, const void* list, uint64_t address,
                                      uint64_t len, uint32_t who, uint64_t declared) {
    (void)self_arc;  // the copy is `shadow`
    VICIOUS_GPU_ZONE_FINE("mirror: exact refresh asked");
    Shadow* s = of(shadow);
    s->place.asked(Who(who));
    bus_asked(s, Who(who));
    if (s->owned) {
        owned_use(s, list, address, len, ask_of(who, declared));
        return;
    }
    uint64_t n = std::min(len, s->start + s->len - address);
    vicious_gpu_hostlist_defer_exact(list, s, size_t(address), size_t(n), who, declared);
}

// Shaders of list may write [address, address + len) of the copy (unordered
// access): after the list's submission has run, the range is copied back into
// title memory, where the title reads it; until then no refresh copies title
// memory over it. Called after the refresh that gives the shaders the
// title's data.
//
// shortcut: what shaders wrote is found by keeping the range's bytes before
// the submission (a copy per declared range and submission); a GPU-side dirty
// mask would save that if big ranges make it slow.
void vicious_gpu_shadow_gpu_writes(const void* shadow, const void* self_arc, const void* list, uint64_t address,
                                   uint64_t len) {
    (void)self_arc;  // the copy is `shadow`
    VICIOUS_GPU_ZONE_FINE("mirror: shader writes declared");
    Shadow* s = of(shadow);
    s->place.wrote();
    // The fed heap: what shaders write stays in its card buffer, and nothing
    // comes back (the title's CPU reads none of it). The list holds it, as any
    // copy it uses.
    if (s->fed) {
        vicious_gpu_hostlist_hold_copy(list, s);
        return;
    }
    uint64_t n = std::min(len, s->left(address));
    // A buffer object's copy: shaders writing it is a fault of the class's
    // rule. The object leaves the class (mirrored from its next lookup); what
    // these shaders write stays in this copy.
    if (s->uploaded) {
        vicious_gpu_bufobj_leave_shader_writes(s->uploaded.get());
        vicious_gpu_hostlist_hold_copy(list, s);
        return;
    }
    // Memory the GPU owns: what shaders write stays in the copy; of a readback
    // object it is copied back behind the submission.
    if (s->owned) {
        if (s->pieces) pieces_gpu_written(address, n);
        vicious_gpu_hostlist_hold_copy(list, s);
        if (s->readback) vicious_gpu_hostlist_note_readback(list, s, size_t(address), size_t(n));
#ifdef VICIOUS_DIAGNOSTICS
        regions_unbacked(size_t(address), size_t(n));
#endif
        return;
    }
    vicious_gpu_hostlist_defer_gpu_write(list, s, size_t(address), size_t(n));
}

// The counters other modules' lines read or add to: which (0 live, 1 small,
// 2 mapped, 3 mapped reads, 4 races, 5 card stats, 6 merge settles), slot,
// op (0 load, 1 swap with n, 2 add n): the value before.
uint64_t vicious_gpu_shadow_counter(uint32_t which, size_t slot, uint32_t op, uint64_t n) {
    std::atomic<uint64_t>* at = nullptr;
    switch (which) {
    case 0: at = slot < 2 ? &shadow_live_[slot] : nullptr; break;
    case 1: at = slot < 3 ? &shadow_small_[slot] : nullptr; break;
    case 2: at = slot < 4 ? &shadow_mapped_[slot] : nullptr; break;
    case 3: at = slot < 5 ? &shadow_mapped_read_[slot] : nullptr; break;
    case 4: at = slot < 8 ? &shadow_race_[slot] : nullptr; break;
    case 5: at = slot < 7 ? &shadow_card_stats_[slot] : nullptr; break;
    case 6: at = slot < 4 ? &shadow_merge_settles_[slot] : nullptr; break;
    default: break;
    }
    if (!at) return 0;
    switch (op) {
    case 1: return at->exchange(n, RELAXED);
    case 2: return at->fetch_add(n, RELAXED);
    default: return at->load(RELAXED);
    }
}

// The frame line's figures.
void vicious_gpu_shadow_card_stats(uint64_t out[10]) {
    auto a = shadow_card_stats();
    std::copy(a.begin(), a.end(), out);
}
void vicious_gpu_shadow_ram_figures(uint64_t out[10]) {
    auto a = shadow_ram_figures();
    std::copy(a.begin(), a.end(), out);
}
uint64_t vicious_gpu_shadow_ram_trim_pool(void) { return shadow_ram_trim_pool(); }
void vicious_gpu_shadow_back_line(double frames) { shadow_back_line(frames); }

#ifdef VICIOUS_DIAGNOSTICS
#endif

// ---- the tables

void vicious_gpu_shadow_register(size_t resource, uint64_t start, uint64_t len) {
    shadow_register(resource, start, len);
}

void vicious_gpu_shadow_unregister(size_t resource, uint64_t start) { shadow_unregister(resource, start); }

// 1 sent now, 0 before its first use.
int32_t vicious_gpu_shadow_object_written(const void* object) {
    return shadow_object_written(ObjectRef(object, false)) ? 1 : 0;
}

void vicious_gpu_shadow_memory_line(void) { shadow_memory_line(); }

}  // extern "C"
