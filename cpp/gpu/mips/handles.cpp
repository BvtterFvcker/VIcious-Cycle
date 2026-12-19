// The mip handles: the table of handles, their changes and transient
// buffers, and the queue of ops for the drain (mips.h says what a handle
// is).
//
// Changes. A handle's level set changes only through a change: the
// hand-out's (the levels from `first`), or one `set_levels` opens. Each has
// a host texture of its own (the registry's TexHosted, made by the first
// that needs it) of the levels from its first on, and the new levels (those
// the handle did not hold before it: all of a hand-out's). A read of the
// change (`read_into`) gets a buffer of the read's size; when all its bytes
// have landed, the levels of the change whose bytes lie whole in it (by the
// class layout's offsets, slice after slice) are detiled into upload memory
// and their uploads into the change's texture queued, on the thread that
// landed the last bytes. A change is complete when it was issued and all its
// buffers are detiled, and the changes of a handle complete in the order
// they were opened: at completion the levels it keeps are copied on the card
// from the texture the handle shows, its texture becomes the handle's (the
// registry's entry at the handle, texevents_handle_shows), and the slots
// showing the handle are made again at the next drain, after its copies.
//
// A texture per change, where the console mapped pages into one range: a
// host texture whose levels come and go in place would be a reserved
// (tiled) one, which Direct3D 12 guarantees at this layer's floor only for a
// single 2D texture (an array or cube with a full chain needs tier 4, a
// volume tier 3). One path serves every kind. The bytes are detiled on the
// CPU: detiling on the card would save the CPU's second pass over them, not
// the buffer.
//
// Completion. A buffer's bytes land in pieces (a read is cut into requests
// that finish on several workers in any order): each request that names
// memory in a buffer says so when it ends (`landed`, with the bytes of its
// destination), and the buffer is complete when every byte of it has
// landed. A byte two requests bring counts once, and is said: the sizes said
// adding up to the buffer's is no completion, as bytes no request has
// written yet would be detiled. The storage queue writes a request's status
// entry after that call, so a change is complete, and its copies queued,
// before the title's poll can see its reads done.
//
// Order. The uploads, card copies and exchanges are one list in the order
// they were queued (the host's mips_send, ahead of the submission's lists):
// a change's uploads come before its completion, which comes after the
// completion of the change before it, so a card copy follows its source's
// uploads. Until the drain that sends a new texture's copies, a making of a
// slot showing the handle finds the texture before it, whose copies are
// ahead of every list sent since; a slot made again is held on its old
// texture until the new one's copies run before every list that can read it
// (texevents_hold).
//
// Release. The record goes, and the entry with it (texevents_handle_released):
// the slots showing its texture keep it until their lists have finished,
// and the texture is retired when no list, slot or queued copy holds it.
// Buffers of a released handle are kept until their bytes have landed, and
// dropped then. A buffer's memory is not dropped with the buffer: what holds
// it is the buffer (until every byte has landed) and each storage request
// that names memory in it, from the request's enqueue, where its destination
// is asked (`destination`, a Hold), to its end (`landed`, or the request
// dropped unrun). It is freed with the last of them, so a request still to
// start or still writing never writes memory that is gone; and while a
// request holds it no other buffer is made at its address, so a request's
// end names its own buffer.
#include "gpu/mips/table.h"

#include <algorithm>
#include <format>

#include "bridge/gpumem.h"
#include "gpu/descriptor/descriptor.h"

namespace vicious::gpu::mips {

namespace {

std::mutex g_lock;
// Made at the first call and never freed: a worker may still land bytes
// while the process ends.
Mips* g_table = nullptr;
std::mutex g_ops_lock;

void queue(std::vector<QueuedOp> ops) {
    std::lock_guard g(g_ops_lock);
    auto& q = ops_queue();
    for (QueuedOp& op : ops) q.push_back(std::move(op));
}

// The host texture for the levels of a mip handle's `shape`: described, not
// made yet; none where the description is no texture's.
MipTextureRef for_handle(const TexShape& shape) {
    resource::TexHosted* made = resource::TexHosted::make(shape, resource::TEX_MIP_HANDLE, false);
    if (!made) return nullptr;
    return std::make_shared<const MipTexture>(MipTexture{resource::TexHostedRef(made)});
}

// Opens a change of `r` to the levels from `first` on, bringing `brings`:
// with the store's texture of its name if it has one (no read), else a
// texture of its own.
void open_change(Store& store, Record& r, uint32_t first, std::pair<uint32_t, uint32_t> brings) {
    const TexShape* shape = resource::texevents_handle_shape(r.key.data(), first);
    std::optional<Name> name;
    if (r.range.content && !r.range.cpu_read) name = Name{r.range.content->path, r.range.content->index, first};
    std::optional<std::pair<MipTextureRef, HashesRef>> found;
    if (shape && name) found = store.find(*name, r.key, r.range.texinfo);
    MipTextureRef hosted;
    HashesRef found_hashes;
    const bool was_found = found.has_value();
    if (found) {
        hosted = found->first;
        found_hashes = found->second;
    } else if (shape) {
        hosted = for_handle(*shape);
    }
    // `VICIOUS_TEX_MAKE=ahead`: its texture made by the worker from now (off:
    // nothing). The worker holds it weakly.
    if (!was_found && hosted) vicious_gpu_texmake_ahead(new std::weak_ptr<const MipTexture>(hosted));
    if (!shape) {
        premise(PLACE, [&] {
            return std::format(
                "the layout library knows no console layout of texinfo {:#x}'s description (class {:#x}): its levels "
                "are not uploaded",
                r.range.texinfo, r.range.class_key);
        });
    }
    const uint64_t id = r.next_change;
    r.next_change += 1;
    r.target = first;
    Change c;
    c.id = id;
    c.first = first;
    c.brings = brings;
    c.shape = shape;
    c.hosted = std::move(hosted);
    c.name = name;
    c.found = was_found;
    c.found_hashes = std::move(found_hashes);
    r.changes.push_back(std::move(c));
}

// The levels of `r`'s description.
uint32_t levels_of(const Record& r) {
    const TexShape* s = resource::texevents_handle_shape(r.key.data(), 0);
    return s ? s->layout.l().desc.mips : 0;
}

// Adds [from, to) to `landed` (a buffer's pieces landed: disjoint ranges,
// start to end), joined with those it meets or touches: the bytes it adds to
// those covered, and whether it meets bytes already landed.
std::pair<size_t, bool> cover(std::map<size_t, size_t>& landed, size_t from, size_t to) {
    std::vector<std::pair<size_t, size_t>> joined;
    auto it = landed.upper_bound(to);
    while (it != landed.begin()) {
        --it;
        if (it->second < from) break;
        joined.emplace_back(it->first, it->second);
    }
    size_t start = from, end = to, before = 0;
    bool twice = false;
    for (auto [s, e] : joined) {
        landed.erase(s);
        twice |= s < to && e > from;
        before += e - s;
        start = std::min(start, s);
        end = std::max(end, e);
    }
    landed[start] = end;
    return {end - start - before, twice};
}

// The change `c` of `handle` is complete: the levels it keeps are copied on
// the card from the texture the handle shows into its own, which the handle
// shows from now on, and the drain makes the slots showing the handle again
// after those copies. Its texture enters the store if it holds every piece
// of its levels; the texture shown before is let go. A change found in the
// store shows its texture with no copy.
void complete(Store& store, uint64_t handle, Record& r, Change c) {
    if (!c.shape || !c.hosted) return;
    const TexShape* shape = c.shape;
    MipTextureRef hosted = c.hosted;
    if (c.found) {
        if (!c.name) return;
        const Name name = *c.name;
        // The texture it shows already: the change's hold is let go.
        if (r.shown && r.shown->hosted == hosted) {
            store.release(name, hosted);
            return;
        }
        exchange(handle, r, c.first, shape, hosted, {});
        if (r.shown_name && r.shown) store.release(*r.shown_name, r.shown->hosted);
        r.shown = Shown{c.first, shape, hosted};
        r.shown_name = name;
        r.shown_whole = true;
        r.shown_hashes = c.found_hashes;
        return;
    }
    const vicious_tex_layout_t& layout = shape->layout.l();
    const uint32_t slices = layout.desc.dimension == 2 ? 1 : layout.slices;
    size_t missing = 0;
    for (uint32_t level = c.brings.first; level < std::min(c.brings.second, layout.desc.mips); level++) {
        for (uint32_t slice = 0; slice < slices; slice++) {
            if (!c.done.contains({level, slice})) missing++;
        }
    }
    if (missing > 0) {
        premise(PLACE, [&] {
            return std::format(
                "handle {:#x}: {} of the (level, slice) pieces of levels {}..{} it brings were in no read whole: not "
                "uploaded",
                handle, missing, c.brings.first, c.brings.second);
        });
    }
    // The levels it holds already, with nothing brought: no change.
    if (c.brings.first == c.brings.second && r.shown && r.shown->first == c.first) return;
    // Whether it will hold every piece of its levels, and their hashes.
    bool whole = missing == 0;
    Hashes hashes = std::move(c.hashes);
    std::vector<QueuedOp> ops;
    std::vector<uint32_t> kept;
    for (uint32_t l = c.first; l < layout.desc.mips; l++) {
        if (!(l >= c.brings.first && l < c.brings.second)) kept.push_back(l);
    }
    if (!kept.empty()) {
        if (r.shown) {
            const TexShape* old_shape = r.shown->shape;
            const MipTextureRef& old = r.shown->hosted;
            whole &= r.shown_whole;
            std::vector<std::pair<uint32_t, uint32_t>> subresources;
            uint64_t lacking = 0;
            uint64_t bytes = 0;
            for (uint32_t level : kept) {
                for (uint32_t slice = 0; slice < slices; slice++) {
                    const auto from = subresource(*old_shape, *old, level, slice);
                    const auto to = subresource(*shape, *hosted, level, slice);
                    if (from && to) {
                        subresources.emplace_back(*from, *to);
                        const auto f = footprint(hosted->hosted->desc, *to);
                        bytes += f ? f->bytes : 0;
                        if (r.shown_hashes) {
                            if (auto h = r.shown_hashes->find({level, slice}); h != r.shown_hashes->end())
                                hashes[{level, slice}] = h->second;
                        }
                    } else {
                        lacking += 1;
                    }
                }
            }
            if (lacking > 0) {
                whole = false;
                premise(PLACE, [&] {
                    return std::format("handle {:#x}: {} pieces of the levels it keeps are not in its texture", handle,
                                       lacking);
                });
            }
            add(CARD_COPIES, subresources.size());
            add(CARD_BYTES, bytes);
            if (!subresources.empty()) {
                QueuedOp op;
                op.kind = OpKind::Copy;
                op.from = old;
                op.into = hosted;
                op.subresources = std::move(subresources);
                ops.push_back(std::move(op));
            }
        } else {
            whole = false;
            premise(PLACE, [&] {
                std::string list = "[";
                for (size_t i = 0; i < kept.size(); i++) list += std::format("{}{}", i ? ", " : "", kept[i]);
                list += "]";
                return std::format(
                    "handle {:#x} keeps levels {} it never held (its first change brought none): not uploaded", handle,
                    list);
            });
        }
    }
    exchange(handle, r, c.first, shape, hosted, std::move(ops));
    HashesRef kept_hashes = kept_check() ? std::make_shared<const Hashes>(std::move(hashes)) : nullptr;
    std::optional<Name> indexed;
    if (c.name && whole && store.enter(*c.name, r.key, hosted, kept_hashes, r.range.slot)) indexed = *c.name;
    if (r.shown_name && r.shown) store.release(*r.shown_name, r.shown->hosted);
    r.shown = Shown{c.first, shape, hosted};
    r.shown_name = indexed;
    r.shown_whole = whole;
    r.shown_hashes = std::move(kept_hashes);
}

}  // namespace

std::mutex& mips_lock() { return g_lock; }

Mips& mips_table() {
    if (!g_table) g_table = new Mips();
    return *g_table;
}

// The table if a call made it (under its lock), else null.
Mips* mips_made() { return g_table; }

std::atomic<uint64_t> g_buffers{0};

std::mutex& ops_lock() { return g_ops_lock; }

std::vector<QueuedOp>& ops_queue() {
    static auto* q = new std::vector<QueuedOp>();
    return *q;
}

std::vector<Op> take() {
    std::vector<QueuedOp> queued;
    {
        std::lock_guard g(g_ops_lock);
        queued = std::exchange(ops_queue(), {});
    }
    std::vector<Op> out;
    out.reserve(queued.size());
    for (QueuedOp& q : queued) {
        Op op;
        op.kind = q.kind;
        if (q.into) op.into = q.into->hosted;
        if (q.from) op.from = q.from->hosted;
        op.buffer = std::move(q.buffer);
        op.copies = std::move(q.copies);
        op.subresources = std::move(q.subresources);
        op.handle = q.handle;
        out.push_back(std::move(op));
    }
    // (The table's holds go here, as the drain takes the ops: a make-ahead
    // job finds a texture only while the table holds it.)
    return out;
}

// ---- formatting for the lines ----

std::string words_text(const uint32_t* words, size_t n) {
    std::string out = "[";
    for (size_t i = 0; i < n; i++) out += std::format("{}{:x}", i ? ", " : "", words[i]);
    out += "]";
    return out;
}

std::string name_text(const Name& n) {
    return std::format("Name {{ path: {}, index: {}, first: {} }}", n.path, n.index, n.first);
}

// ---- records ----

Record* record_in(std::vector<Slot>& slots, uint64_t handle, size_t& why) {
    const auto p = parts(handle);
    if (!p) {
        why = UNKNOWN;
        return nullptr;
    }
    const auto [index, generation] = *p;
    if (index >= slots.size() || generation == 0) {
        why = UNKNOWN;
        return nullptr;
    }
    Slot& slot = slots[index];
    if (slot.generation != generation || !slot.record) {
        why = STALE;
        return nullptr;
    }
    return &*slot.record;
}

Record* mip_record(Mips& m, uint64_t handle, size_t& why) {
    Record* r = record(m, handle, why);
    if (r && r->loaded) {
        why = OTHER_KIND;
        return nullptr;
    }
    return r;
}

uint64_t insert(Mips& m, Record rec) {
    uint32_t index;
    if (!m.free.empty()) {
        index = m.free.front();
        m.free.pop_front();
    } else if (m.slots.size() < (size_t(1) << INDEX_BITS)) {
        m.slots.push_back(Slot{});
        index = uint32_t(m.slots.size() - 1);
    } else {
        premise(UNKNOWN, [] { return std::string("every handle index is in use: a handle of no record is handed out"); });
        let_go(m.store, rec);
        return HANDLE;
    }
    Slot& slot = m.slots[index];
    slot.record.emplace(std::move(rec));
    return handle_of(index, slot.generation);
}

// Its registry entry leaves with it (under the handles' lock: a change that
// completes on a worker finds the record gone, and shows nothing at the
// handle again).
void free_handle(Mips& m, uint64_t handle) {
    const auto p = parts(handle);
    if (!p) return;
    const uint32_t index = p->first;
    if (index >= m.slots.size()) return;
    Slot& slot = m.slots[index];
    slot.record.reset();
    slot.generation = std::max<uint16_t>(uint16_t(slot.generation + 1), 1);
    m.free.push_back(index);
    resource::texevents_handle_released(handle);
}

void let_go(Store& store, const Record& r) {
    for (const Change& c : r.changes) {
        if (c.found && c.name && c.hosted) store.release(*c.name, c.hosted);
    }
    if (r.shown_name && r.shown) store.release(*r.shown_name, r.shown->hosted);
}

// The registry's entry and the ops under the queue's lock, so a drain takes
// both or neither (its making of the handle's slots finds the new entry). A
// texture no drain has sent waits behind the handle's entry until the drain
// that takes these ops has sent them (texevents_handle_shows, handle_sent):
// that drain finds it waiting, as the registry has it before the ops are
// queued.
void exchange(uint64_t handle, const Record& r, uint32_t first, const TexShape* shape, const MipTextureRef& hosted,
              std::vector<QueuedOp> ops) {
    QueuedOp shows;
    shows.kind = OpKind::Shows;
    shows.handle = handle;
    shows.into = hosted;
    ops.push_back(std::move(shows));
    add(EXCHANGED, 1);
    std::lock_guard g(g_ops_lock);
    resource::texevents_handle_shows(handle, r.key.data(), first, shape, hosted->hosted);
    auto& q = ops_queue();
    for (QueuedOp& op : ops) q.push_back(std::move(op));
}

void advance(Store& store, uint64_t handle, Record& r) {
    while (!r.changes.empty() && r.changes.front().issued && r.changes.front().open == 0) {
        Change c = std::move(r.changes.front());
        r.changes.pop_front();
        complete(store, handle, r, std::move(c));
    }
}

// ---- the front end's calls ----

uint64_t hand_out(const Range& range) {
    add(range.kind == Kind::Whole ? HANDED_WHOLE : HANDED_IN_PLACE, 1);
    const Words key = resource::resource_placed_desc_key(range.desc.data());
    if (!range.content && !range.cpu_read) {
        const size_t texinfo = range.texinfo;
        premise(KEPT_UNNAMED, [&] {
            return std::format("texinfo {:#x} handed out with no name: its textures are not kept", texinfo);
        });
    }
    Record rec;
    rec.range = range;
    rec.key = key;
    rec.target = range.first;
    const uint32_t mips = levels_of(rec);
    return with_mips([&](Mips& m) {
        open_change(m.store, rec, range.first, {range.first, std::max(mips, range.first)});
        return insert(m, std::move(rec));
    });
}

void set_levels(uint64_t handle, uint32_t first) {
    with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = mip_record(m, handle, why);
        if (!r) return premise(why, [&] { return std::format("set_levels({:#x}, {})", handle, first); });
        const uint32_t before = r->target;
        add(first < before ? GROWN : SHRUNK, 1);
        open_change(m.store, *r, first, {first, std::max(before, first)});
    });
}

bool wants_reads(uint64_t handle) {
    return with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = mip_record(m, handle, why);
        if (!r) return true;
        const bool found_open = !r->changes.empty() && !r->changes.back().issued && r->changes.back().found;
        return kept_check() || !found_open;
    });
}

void not_read(uint64_t len) {
    add(READS_SAVED, 1);
    add(READ_BYTES_SAVED, len);
    cap_add(C_READS_SAVED, 1);
    cap_add(C_READ_BYTES_SAVED, len);
}

// VICIOUS_RELEASE_AFTER_LOCKS (on unless `0`): a read's buffer is made, and
// zeroed, before the mips' lock is taken, not under it, so that zeroing
// megabytes holds up no other thread.
static bool buffer_before_lock() {
    static const bool on = [] {
        const bool v = env("VICIOUS_RELEASE_AFTER_LOCKS") != "0";
        logf(Level::Info, TARGET,
             "mips: a read's buffer is made before the mips' lock, not under it (VICIOUS_RELEASE_AFTER_LOCKS) on={}",
             v);
        return v;
    }();
    return on;
}

uint8_t* read_into(uint64_t handle, uint64_t offset, uint64_t len) {
    // (A pointer that is not null and names no byte, as a dangling one.)
    if (len == 0) return reinterpret_cast<uint8_t*>(uintptr_t(1));
    add(READS, 1);
    add(READ_BYTES, len);
    std::shared_ptr<Memory> before;
    if (buffer_before_lock()) {
        before = std::make_shared<Memory>();
        before->len = size_t(len);
        before->at = std::make_unique<uint8_t[]>(size_t(len));
    }
    return with_mips([&](Mips& m) {
        std::unique_ptr<Check> check;
        std::optional<uint64_t> change;
        size_t why = 0;
        Record* r = mip_record(m, handle, why);
        if (!r) {
            premise(why, [&] { return std::format("read_into({:#x}, {:#x}, {:#x})", handle, offset, len); });
        } else {
            const uint64_t end = offset + len < offset ? UINT64_MAX : offset + len;
            if (end > r->range.size) {
                const uint64_t size = r->range.size;
                premise(PLACE, [&] {
                    return std::format("a read {:#x}+{:#x} of handle {:#x} runs past its range of {:#x} bytes", offset,
                                       len, handle, size);
                });
            }
            Change* c = !r->changes.empty() && !r->changes.back().issued ? &r->changes.back() : nullptr;
            if (c && c->found) {
                // A change answered from the store: read only for the check,
                // which the change does not wait for.
                if (kept_check() && c->name && c->shape && c->hosted) {
                    check = std::make_unique<Check>();
                    check->name = *c->name;
                    check->key = r->key;
                    check->kind = r->range.kind;
                    check->shifted = r->range.shifted;
                    check->first = c->first;
                    check->brings = c->brings;
                    check->shape = c->shape;
                    check->hosted = c->hosted;
                    check->expected = c->found_hashes;
                } else {
                    premise(KEPT_READ, [&] {
                        return std::format("read_into({:#x}, {:#x}, {:#x}) of a change answered from the store", handle,
                                           offset, len);
                    });
                }
            } else if (c) {
                c->open += 1;
                change = c->id;
            } else {
                premise(NO_CHANGE, [&] {
                    return std::format("read_into({:#x}, {:#x}, {:#x}) with no change open", handle, offset, len);
                });
            }
        }
        std::shared_ptr<Memory> memory = std::move(before);
        if (!memory) {
            memory = std::make_shared<Memory>();
            memory->len = size_t(len);
            memory->at = std::make_unique<uint8_t[]>(size_t(len));
        }
        uint8_t* at = memory->at.get();
        Buffer b;
        b.handle = handle;
        b.change = change;
        b.offset = offset;
        b.memory = std::move(memory);
        b.check = std::move(check);
        m.buffers.insert_or_assign(uintptr_t(at), std::move(b));
        g_buffers.fetch_add(1, RELAXED);
        return at;
    });
}

void issued(uint64_t handle) {
    with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = mip_record(m, handle, why);
        if (!r) return premise(why, [&] { return std::format("issued({:#x})", handle); });
        auto it = std::find_if(r->changes.rbegin(), r->changes.rend(), [](const Change& c) { return !c.issued; });
        if (it == r->changes.rend())
            return premise(NO_CHANGE, [&] { return std::format("issued({:#x}) with no change open", handle); });
        it->issued = true;
        advance(m.store, handle, *r);
    });
}

bool reads_pending(uint64_t handle) {
    return with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = mip_record(m, handle, why);
        if (!r) {
            premise(why, [&] { return std::format("reads_pending({:#x})", handle); });
            return false;
        }
        return std::any_of(r->changes.begin(), r->changes.end(), [](const Change& c) { return c.open > 0; });
    });
}

void release(uint64_t handle) {
    with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = mip_record(m, handle, why);
        if (!r) return premise(why, [&] { return std::format("release({:#x})", handle); });
        const bool pending = std::any_of(r->changes.begin(), r->changes.end(), [](const Change& c) { return c.open > 0; });
        if (pending) {
            premise(UNLANDED, [&] {
                return std::format("handle {:#x} released with reads still to land (dropped as they land)", handle);
            });
        }
        add(RELEASED, 1);
        let_go(m.store, *r);
        free_handle(m, handle);
    });
}

std::optional<CpuImage> cpu_image(uint64_t handle) {
    return with_mips([&](Mips& m) -> std::optional<CpuImage> {
        size_t why = 0;
        Record* r = mip_record(m, handle, why);
        if (!r) {
            premise(why, [&] { return std::format("cpu_image({:#x})", handle); });
            return std::nullopt;
        }
        return r->cpu_image;
    });
}

// ---- views ----

void view_of(const uint32_t* resource, const uint32_t* desc, uint64_t slot, bool via_device) {
    VICIOUS_GPU_ZONE_FINE("mips: a view of a handle");
    const uint64_t handle = uint64_t(desc[10]) | uint64_t(desc[11]) << 32;
    add(via_device ? VIEWS_DEVICE : VIEWS, 1);
    const uint32_t first = resource::resource_first_mip(desc, 16);
    with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = record(m, handle, why);
        if (!r) {
            premise(why, [&] { return std::format("a view of {:#x} at slot {:#x}", handle, slot); });
            return;
        }
        if (resource::resource_placed_desc_key(resource) != r->key) {
            const size_t texinfo = r->range.texinfo;
            const uint64_t class_key = r->range.class_key;
            premise(OTHER_DESC, [&] {
                return std::format(
                    "a view of handle {:#x} (texinfo {:#x}, class {:#x}) with description {}, not the handle's {}",
                    handle, texinfo, class_key, words_text(resource, 14), words_text(r->key.data(), 14));
            });
        }
        // Levels below those shown that a change still on its way brings:
        // the title swapped them in before their reads landed.
        if (r->shown && first < r->shown->first &&
            std::any_of(r->changes.begin(), r->changes.end(), [&](const Change& c) { return c.first <= first; })) {
            const uint32_t shown = r->shown->first;
            premise(UNLANDED, [&] {
                return std::format(
                    "a view of handle {:#x} from level {}, whose reads have not all landed (shown from {})", handle,
                    first, shown);
            });
        }
    });
    if (slot != 0) descriptor::descriptor_write_mip_view(slot, descriptor::View::placed(false, resource, desc));
}

// ---- storage requests ----

Into destination(size_t at, size_t len, std::optional<Hold>& hold) {
    if (is_handle(uint64_t(at))) {
        premise(OUTSIDE, [&] { return std::format("a read names {:#x}+{:#x}: a handle, as its destination", at, len); });
        return Into::Refused;
    }
    if (g_buffers.load(RELAXED) == 0) return Into::Title;
    const size_t end = at + len < at ? SIZE_MAX : at + len;
    const std::optional<Into> found = with_mips([&](Mips& m) -> std::optional<Into> {
        // The buffer at or before `at` that reaches past it, and one that
        // starts inside (at, end).
        const Buffer* before = nullptr;
        uintptr_t before_at = 0;
        if (auto it = m.buffers.upper_bound(at); it != m.buffers.begin()) {
            --it;
            if (it->first + it->second.memory->len > at) {
                before = &it->second;
                before_at = it->first;
            }
        }
        // (The first entry in [at, end), if it starts after `at`.)
        const auto next = m.buffers.lower_bound(at);
        const bool after = next != m.buffers.end() && next->first < end && next->first > at;
        if (before && !after && end <= before_at + before->memory->len) {
            hold = Hold{before->memory, at - before_at, len};
            return Into::Buffer;
        }
        if (!before && !after) return Into::Title;
        return std::nullopt;
    });
    if (found) return *found;
    premise(OUTSIDE, [&] { return std::format("a read into {:#x}+{:#x} runs past a mip handle's buffer", at, len); });
    return Into::Refused;
}

void landed(Hold hold, bool ok) {
    if (hold.len == 0) return;
    // The buffer, once all its bytes have landed, with what its change needs
    // for the detiling (or, a read for the check, the found texture).
    struct Work {
        uint64_t id = 0;
        const TexShape* shape = nullptr;
        MipTextureRef hosted;
        std::pair<uint32_t, uint32_t> brings{0, 0};
        bool cpu = false;
        // The layout the bytes are in (none: unknown) and its first level,
        // where it is not the texture's own.
        std::optional<std::pair<std::optional<MipLayout>, uint32_t>> image;
        Kind kind = Kind::Whole;
        bool shifted = false;
        std::unique_ptr<Check> check;
    };
    std::optional<Buffer> b;
    Work work;
    const bool complete_now = with_mips([&](Mips& m) -> bool {
        // The hold keeps the memory, so no other buffer starts at its
        // address: the entry there, if any, is the hold's buffer. None: every
        // byte of it had landed before, all this request's among them.
        const uintptr_t start = uintptr_t(hold.memory->at.get());
        const size_t from = hold.from, len = hold.len;
        auto it = m.buffers.find(start);
        if (it == m.buffers.end()) {
            premise(OUTSIDE, [&] {
                return std::format(
                    "a request of {:#x} bytes at {:#x} of a buffer at {:#x} landed after all its bytes had", len, from,
                    start);
            });
            return false;
        }
        Buffer& in = it->second;
        const size_t size = in.memory->len;
        if (from + len > size) {
            // (Not by `destination`, which refuses it: its bytes are not
            // counted.)
            const uint64_t handle = in.handle;
            premise(OUTSIDE, [&] {
                return std::format("a request of {:#x} bytes at {:#x} of handle {:#x}'s buffer of {:#x} runs past it",
                                   len, from, handle, size);
            });
            return false;
        }
        const auto [added, twice] = cover(in.landed, from, from + len);
        in.covered += added;
        in.failed |= !ok;
        if (twice) {
            const uint64_t handle = in.handle;
            premise(OUTSIDE, [&] {
                return std::format(
                    "a request of {:#x} bytes at {:#x} of handle {:#x}'s buffer of {:#x} brings bytes that had landed "
                    "(requests that overlap): counted once",
                    len, from, handle, size);
            });
        }
        if (in.covered < size) return false;
        b.emplace(std::move(in));
        m.buffers.erase(it);
        g_buffers.fetch_sub(1, RELAXED);
        const uint64_t handle = b->handle;
        if (b->failed) {
            premise(UNLANDED, [&] {
                return std::format("a read into handle {:#x}'s buffer failed: its levels are not uploaded", handle);
            });
        }
        // A read for the check alone: compared whether the handle lives or
        // not, with no change to wait for it.
        if (b->check) {
            if (b->failed) {
                b.reset();
                return false;
            }
            work.check = std::move(b->check);
            if (work.check->shifted && work.check->first > 0)
                work.image.emplace(shifted_layout(work.check->key, work.check->first), work.check->first);
            return true;
        }
        size_t why = 0;
        Record* r = record_in(m.slots, handle, why);
        if (!r || !b->change) {
            b.reset();
            return false;
        }
        const uint64_t id = *b->change;
        auto c = std::find_if(r->changes.begin(), r->changes.end(), [&](const Change& x) { return x.id == id; });
        if (c == r->changes.end()) {
            b.reset();
            return false;
        }
        if (c->shape && c->hosted && !b->failed) {
            work.id = id;
            work.shape = c->shape;
            work.hosted = c->hosted;
            work.brings = c->brings;
            work.cpu = r->range.cpu_read;
            work.kind = r->range.kind;
            work.shifted = r->range.shifted;
            if (r->range.shifted && c->first > 0) work.image.emplace(shifted_layout(r->key, c->first), c->first);
            return true;
        }
        // (Nothing to detile: the change goes on without it.)
        c->open -= 1;
        b.reset();
        advance(m.store, handle, *r);
        return false;
    });
    if (!complete_now || !b) return;
    const uint64_t handle = b->handle;
    auto shifted_image = [&](std::optional<std::pair<std::optional<MipLayout>, uint32_t>>& image)
        -> std::optional<std::pair<MipLayout, uint32_t>> {
        if (!image) return std::nullopt;
        if (image->first) return std::pair{*image->first, image->second};
        const uint32_t first = image->second;
        premise(PLACE, [&] {
            return std::format(
                "the layout library knows no console layout of handle {:#x}'s description shifted to level {}: its "
                "read is detiled by the full one",
                handle, first);
        });
        return std::nullopt;
    };
    // Every byte of it has landed.
    const uint8_t* bytes = b->memory->at.get();
    const size_t len = b->memory->len;
    if (work.check) {
        const auto image = shifted_image(work.image);
        const Check& check = *work.check;
        const Detiled d = detile(*check.shape, check.hosted, check.brings, b->offset, bytes, len, false,
                                 image ? &*image : nullptr, DETILED_BYTES, true);
        // (Its upload is not queued: the found texture stays as it is.)
        compare(check, handle, d.hashes);
        return;
    }
    const auto image = shifted_image(work.image);
    Detiled d = detile(*work.shape, work.hosted, work.brings, b->offset, bytes, len, work.cpu,
                       image ? &*image : nullptr, DETILED_BYTES, kept_check());
    if (d.misplaced) {
        const uint64_t offset = b->offset;
        const size_t size = len;
        const vicious_tex_layout_t& l = work.shape->layout.l();
        const auto brings = work.brings;
        premise(PLACE, [&] {
            static constexpr const char* DIMENSIONS[3] = {"Tex1d", "Tex2d", "Tex3d"};
            return std::format(
                "a read {:#x}+{:#x} of handle {:#x} does not hold whole the levels {}..{} it brings where the layout "
                "puts them (size {:#x}, slice size {:#x}, {} slices, {}, thick {}, {} samples): what it does not hold "
                "whole is not uploaded",
                offset, size, handle, brings.first, brings.second, l.size, l.slice_size, l.slices,
                DIMENSIONS[std::min<uint32_t>(l.desc.dimension, 2)], l.thick != 0, l.desc.samples);
        });
    }
    // The buffer goes here, its bytes in upload memory: the table's reference
    // to its memory with it, which the memory outlives while a request still
    // holds it.
    b.reset();
    with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = record_in(m.slots, handle, why);
        if (!r) return;
        // Queued under the handles' lock, before a completion it allows.
        if (d.upload) {
            std::vector<QueuedOp> one;
            one.push_back(std::move(*d.upload));
            queue(std::move(one));
        }
        for (auto& [slice, image] : d.cpu) r->cpu_slices.insert_or_assign(slice, std::move(image));
        if (r->range.cpu_read && !r->cpu_image) r->cpu_image = cpu_image_of(*r, *work.shape);
        auto c = std::find_if(r->changes.begin(), r->changes.end(), [&](const Change& x) { return x.id == work.id; });
        if (c == r->changes.end()) return;
        c->done.insert(d.done.begin(), d.done.end());
        for (const auto& [piece, hash] : d.hashes) c->hashes[piece] = PieceHash{hash, work.kind, work.shifted};
        c->open -= 1;
        advance(m.store, handle, *r);
    });
}

}  // namespace vicious::gpu::mips
