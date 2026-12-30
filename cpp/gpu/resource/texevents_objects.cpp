// Texture events of texture objects the title fills (`vicious_gpu::texevents`):
// the Unmap after a lock that may write, the video write-back, and the
// making of a host copy. See texevents.h.
#include <chrono>
#include <cstring>
#include <format>
#include <map>
#include <unordered_map>

#include "core/looks.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/texevents.h"

namespace vicious::gpu::resource {

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;

uint64_t frame_now() { return mirror::frame_current(); }
uint64_t sat_sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }
uintptr_t key_of(const Object* resource) { return reinterpret_cast<uintptr_t>(resource); }

// What last filled the host copies of the textures at an address: a host
// copy was made, filled from what the memory holds (what the texture's last
// event left there); the last Unmap closing locks of which one may have
// written; the video write-back of plane `plane` (Y, cR, cB, A, H) of set
// `set`.
enum class ObjFillKind : uint8_t { Made, Unmap, Video };
struct ObjFill {
    ObjFillKind kind = ObjFillKind::Made;
    uint32_t plane = 0, set = 0;
};

// The texture memory at an address, by its window-B address: what its last
// event read.
struct ObjFilled {
    ObjFill fill;
    // Whether an event of the title's (an Unmap after a write, a video
    // write-back) has filled the memory: only then does a host copy made
    // later take its contents from it and count as fed.
    bool told = false;
    // The first title level the last event showed (0: all).
    uint32_t from = 0;
#ifdef VICIOUS_DIAGNOSTICS
    // For the check: the pieces of the memory that hold its levels
    // (`texevents_runs`; none: all `size`), the events at the address so far,
    // the bytes the last event's textures take (the runs lie in them), the
    // hash of the runs read, its frame, and the frame of the last check at a
    // use.
    std::vector<TexRun> runs;
    uint64_t events = 0;
    size_t size = 0;
    std::optional<std::array<uint8_t, 32>> hash;
    uint64_t frame = 0;
    uint64_t checked = 0;
#endif
};

// How a title texture is detiled into its host copy: for the host copy it
// was worked out for (that object, of that description).
struct ObjFed {
    const HostTexture* host = nullptr;
    D3D12_RESOURCE_DESC host_desc{};
    TexLayout layout;
    // By the first level uploaded (0: all).
    std::vector<std::pair<uint32_t, std::shared_ptr<const TexFootprints>>> footprints;
};

// Frames after which a Map still open is taken for one its title keeps (a
// pointer kept for reading; not read in the title): an Unmap after a write
// whose remaining open Maps are all older is then the event although they
// stay open (counted).
constexpr uint64_t KEPT_OPEN = 2;

// A title texture's lock pairing: the frames of the Maps open (oldest
// first; an Unmap closes the newest), and whether a lock among them may
// have written.
struct ObjOpen {
    std::vector<uint64_t> maps;
    bool written = false;
    // A lock among them stated a mode that may write (an Unmap with no mode
    // is taken as a write for a texture the title fills only).
    bool stated = false;

    // Whether a Map open now is recent: not one kept by its title.
    bool recent(uint64_t frame) const { return !maps.empty() && maps.back() + KEPT_OPEN >= frame; }
};

#ifdef VICIOUS_DIAGNOSTICS
// What is known of a title texture (diagnostics: `resource_describe_at`,
// the check's names).
struct ObjSeen {
    std::optional<Creation> creation;
    // The title's return chain at its creation.
    std::array<uint64_t, VICIOUS_GPU_WRITERS_DEPTH> chain{};
    uint64_t maps = 0;
    // Unmaps of a read lock, of a lock that may write, with no mode.
    std::array<uint64_t, 3> unmaps{};
    // Uploads at its events (its making included), and the frame of the
    // last.
    uint64_t fills = 0;
    uint64_t filled = 0;
    // The bytes of its last fill's read that were not there.
    uint64_t missing = 0;
};
#endif

struct ObjectsState {
    std::map<uint64_t, ObjFilled> filled;
    // By resource.
    std::unordered_map<uintptr_t, ObjFed> fed;
    // By resource: Maps not yet closed by an Unmap.
    std::unordered_map<uintptr_t, ObjOpen> open;
    // Each video player's set at its last write-back.
    std::unordered_map<size_t, uint32_t> last_set;
    // By address: the last texture there that a host copy wrote, while it
    // lives (its release takes it out), for the count of those made over it.
    struct CopyAt {
        uintptr_t by;
        ResourceDesc desc;
    };
    std::unordered_map<uint64_t, CopyAt> by_copy;
#ifdef VICIOUS_DIAGNOSTICS
    // What is known of each title texture, by resource.
    std::unordered_map<uintptr_t, ObjSeen> seen;
#endif
};

std::mutex g_objects_lock;
ObjectsState g_objects;

template <typename F>
auto with_objects(F&& f) {
    std::lock_guard g(g_objects_lock);
    return f(g_objects);
}

// Whether a host copy has ever been fed by an event: until then
// `texevents_serves` answers without a lock.
std::atomic<bool> g_any_fed{false};

// The lock mode `rage_tex_lock` +60 calls read (`tex_lock` never passes it
// to Map).
constexpr uint8_t READ_LOCK = 1;

// The mode of the lock `tex_unlock` is closing on this thread (0: none):
// the detour in `cpp\app\hooks.cpp` leaves it for the Unmap the
// function makes.
thread_local uint8_t t_unlocking = 0;

// Where one class of event counts its uploads: textures uploaded, their
// bytes, and textures not uploaded, each two (by kind: a texture placed
// views show, the title's own object). `host_wrote`: whether a texture the
// host wrote is uploaded too (a lock's write, `lock_written`) rather than
// left to the host.
struct ObjCounts {
    size_t textures, bytes, left;
    bool host_wrote;
};
constexpr ObjCounts VIDEO_COUNTS{AT_VIDEO_TEXTURES, AT_VIDEO_BYTES, AT_VIDEO_LEFT, false};
constexpr ObjCounts UNMAP_COUNTS{AT_UNMAP_TEXTURES, AT_UNMAP_BYTES, AT_UNMAP_LEFT, false};
constexpr ObjCounts MADE_COUNTS{AT_MADE_TEXTURES, AT_MADE_BYTES, AT_MADE_LEFT, false};
constexpr ObjCounts LOCK_COUNTS{AT_LOCK_TEXTURES, AT_LOCK_BYTES, AT_LOCK_LEFT, true};

std::string pointer_text(const void* p) { return std::format("{:#x}", reinterpret_cast<uintptr_t>(p)); }

// A host copy's layouts as a log field shows them: `[([sub], layout), ...]`.
std::string layouts_text(const std::vector<std::pair<std::array<uint32_t, 6>, uint32_t>>& all) {
    std::string out = "[";
    for (size_t i = 0; i < all.size(); i++) {
        const auto& [s, l] = all[i];
        if (i > 0) out += ", ";
        out += std::format("([{}, {}, {}, {}, {}, {}], {})", s[0], s[1], s[2], s[3], s[4], s[5], l);
    }
    return out + "]";
}

// An event of the title's (`fill`, from level `from`) said the memory at
// `address` written and no texture there was uploaded (none has a host
// copy yet, or none could take it). The statement stands whoever heard it:
// a host copy made from here on is filled from this memory at its making
// (`texevents_object_made`), as after an event that uploaded. A texture the
// title makes, locks, fills and unlocks before its first use is such a one.
// Nothing is read, so the check has no hash of this event.
void objects_stated(uint64_t address, ObjFill fill, uint32_t from) {
    if (fill.kind == ObjFillKind::Made) return;
    with_objects([&](ObjectsState& o) {
        ObjFilled& p = o.filled[address];
        p.fill = fill;
        p.told = true;
        p.from = from;
#ifdef VICIOUS_DIAGNOSTICS
        p.runs.clear();
        p.events += 1;
        p.size = 0;
        p.hash = std::nullopt;
        p.frame = frame_now();
        p.checked = 0;
#endif
    });
}

// One texture of `objects_feed_made`'s, with its host copy, layout,
// footprints and the runs of its memory read.
struct ObjJob {
    const Object* resource;
    size_t kind;
    HostRef host;
    TexLayout layout;
    std::shared_ptr<const TexFootprints> footprints;
    std::vector<TexRun> runs;
};

// `objects_feed` of the textures that have a host copy; `unmade` takes
// those that have none.
size_t objects_feed_made(uint64_t address, std::vector<AtAddress>& found, ObjFill fill, const ObjCounts& counts,
                         uint32_t from, std::vector<const Object*>& unmade) {
    std::vector<ObjJob> jobs;
    jobs.reserve(found.size());
    for (AtAddress& t : found) {
        const size_t kind = t.placed ? 0 : 1;
        if (!t.host) {
            texevents_add(counts.left + kind, 1);
            unmade.push_back(t.resource);
            continue;
        }
        if ((!counts.host_wrote && resource_host_wrote(t.resource)) || (t.placed && !resource_evented(t.resource))) {
            texevents_add(counts.left + kind, 1);
            continue;
        }
        const uintptr_t key = key_of(t.resource);
        const HostTexture* host = t.host.get();
        const D3D12_RESOURCE_DESC host_desc = t.host->texture->GetDesc();
        auto same_host = [&](const ObjFed& f) {
            return f.host == host && std::memcmp(&f.host_desc, &host_desc, sizeof host_desc) == 0;
        };
        std::optional<TexLayout> layout = with_objects([&](ObjectsState& o) -> std::optional<TexLayout> {
            auto it = o.fed.find(key);
            if (it == o.fed.end() || !same_host(it->second)) return std::nullopt;
            return it->second.layout;
        });
        if (!layout) {
            std::unique_ptr<vicious_tex_texture_t> made = resource_texture_layout(t.desc);
            if (made && made->planes >= 1) {
                TexLayout l{std::shared_ptr<const vicious_tex_texture_t>(std::move(made))};
                if (!l.xor_swizzle()) {
                    with_objects([&](ObjectsState& o) { o.fed.insert_or_assign(key, ObjFed{host, host_desc, l, {}}); });
                    layout = std::move(l);
                }
            }
        }
        if (!layout || from >= layout->l().desc.mips) {
            texevents_add(counts.left + kind, 1);
            continue;
        }
        // The levels from `from` of each slice, where its slices are the
        // title's; else all of it.
        uint32_t first = from;
        std::optional<std::vector<TexRun>> runs = texevents_runs(*layout, from);
        if (!runs) {
            first = 0;
            runs = std::vector<TexRun>{TexRun{0, layout->l().size}};
        }
        std::shared_ptr<const TexFootprints> footprints = with_objects([&](ObjectsState& o) {
            std::shared_ptr<const TexFootprints> f;
            if (auto it = o.fed.find(key); it != o.fed.end())
                for (const auto& [at, cached] : it->second.footprints)
                    if (at == first) f = cached;
            return f;
        });
        if (!footprints) {
            if (std::optional<TexFootprints> f = texevents_footprints(host_desc, first, 0)) {
                footprints = std::make_shared<const TexFootprints>(std::move(*f));
                with_objects([&](ObjectsState& o) {
                    if (auto it = o.fed.find(key); it != o.fed.end()) it->second.footprints.emplace_back(first, footprints);
                });
            }
        }
        if (!footprints) {
            texevents_add(counts.left + kind, 1);
            continue;
        }
        jobs.push_back(ObjJob{t.resource, kind, std::move(t.host), std::move(*layout), std::move(footprints),
                              std::move(*runs)});
    }
    if (jobs.empty()) {
        objects_stated(address, fill, from);
        return 0;
    }
    size_t size = 0;
    std::vector<TexRun> all;
    for (const ObjJob& j : jobs) {
        size = std::max(size, size_t(j.layout.l().size));
        all.insert(all.end(), j.runs.begin(), j.runs.end());
    }
    const std::vector<TexRun> runs = texevents_union(std::move(all));
    std::vector<std::pair<const Object*, HostRef>> fed;
    fed.reserve(jobs.size());
    [[maybe_unused]] uint64_t missing = 0;
    const uint8_t* tiled = texevents_read_runs(address, size, runs, TexReader::Object, &missing);
#ifdef VICIOUS_DIAGNOSTICS
    const std::array<uint8_t, 32> hash = texevents_hash_runs(tiled, runs);
#endif
    for (ObjJob& j : jobs) {
        const TexFootprints& f = *j.footprints;
        // A host copy fed already that misses an event keeps the last one's
        // contents: counted apart.
        std::optional<TexCut> cut = texevents_upload_memory(f.total);
        if (!cut) {
            texevents_add(j.host->is_fed() ? AT_EVENT_LOST : counts.left + j.kind, 1);
            continue;
        }
        const vicious_tex_view_t v = j.layout.view();
        if (!texture_detile_into(&v, tiled, size_t(j.layout.l().size), cut->data, f.parts.data(), f.parts.size())) {
            texevents_add(AT_NOT_DETILED, 1);
            if (j.host->is_fed()) texevents_add(AT_EVENT_LOST, 1);
            continue;
        }
        TexObjectUpload upload;
        upload.copies.reserve(f.parts.size());
        for (size_t i = 0; i < f.parts.size(); i++) {
            const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& p = f.parts[i].footprint;
            vicious_gpu_texevents_copy c{};
            c.subresource = f.subresources[i];
            c.offset = p.Offset + cut->offset;
            c.format = uint32_t(p.Footprint.Format);
            c.width = p.Footprint.Width;
            c.height = p.Footprint.Height;
            c.depth = p.Footprint.Depth;
            c.row_pitch = p.Footprint.RowPitch;
            upload.copies.push_back(c);
        }
        texevents_add(counts.textures + j.kind, 1);
        texevents_add(counts.bytes + j.kind, f.total);
        upload.host = j.host;
        upload.buffer = std::move(cut->buffer);
        // Queued before the host copy is said fed: a list that finds it fed
        // is submitted after this upload's drain.
        texevents_queue_object(std::move(upload));
        fed.emplace_back(j.resource, j.host);
    }
    const size_t uploaded = fed.size();
    if (uploaded == 0) {
        objects_stated(address, fill, from);
        return 0;
    }
    for (auto& [resource, host] : fed) {
        if (!host->feed()) g_any_fed.store(true, RELAXED);
#ifdef VICIOUS_DIAGNOSTICS
        const uint64_t frame = frame_now();
        with_objects([&](ObjectsState& o) {
            if (auto s = o.seen.find(key_of(resource)); s != o.seen.end()) {
                s->second.fills += 1;
                s->second.filled = frame;
                s->second.missing = missing;
            }
        });
#endif
    }
    with_objects([&](ObjectsState& o) {
        ObjFilled& p = o.filled[address];
        p.fill = fill;
        p.told = p.told || fill.kind != ObjFillKind::Made;
        p.from = from;
#ifdef VICIOUS_DIAGNOSTICS
        p.runs = runs;
        p.events += 1;
        p.size = size;
        p.hash = hash;
        p.frame = frame_now();
        p.checked = 0;
#endif
    });
    return uploaded;
}

// The texture memory at `address` (window B) goes up whole, read once, into
// the host copy of every texture of `found` (textures the title fills whose
// memory starts there, each detiled in its own layout), ahead of the next
// submission's lists (`texevents_take_objects`): at the event, never
// deferred. Each host copy uploaded is fed from then on
// (`texevents_serves`). Not uploaded (counted by kind): a texture with no
// host copy (its making fills it), one the host wrote (unless `counts`
// takes those: a lock's write), one with no console layout, a texture made
// for placed views that does not take its contents from this memory's
// events. No event is skipped as a repeat. With `from` above 0 only the
// levels from `from` of each slice go, and only their runs of the memory
// are read (`texevents_runs`; a texture whose slices are not the title's
// goes whole). The textures uploaded.
//
// A texture of `found` with no host copy and slots waiting for one
// (`descriptor` `WAITING`) gets its copy here, once the statement is
// recorded and with no lock of the objects' held: its making fills it from
// the statement (`texevents_object_made`) and notes it made, so the next
// submission makes those slots and then sends the fill, both ahead of its
// lists.
size_t objects_feed(uint64_t address, std::vector<AtAddress> found, ObjFill fill, const ObjCounts& counts,
                    uint32_t from) {
    std::vector<const Object*> unmade;
    const size_t uploaded = objects_feed_made(address, found, fill, counts, from, unmade);
    for (const Object* resource : unmade) {
        if (resource_host_copy_stated(resource)) {
#ifdef VICIOUS_DIAGNOSTICS
            vicious_gpu_descriptor_copy_at_statement();
#endif
        }
    }
    return uploaded;
}

// The last Unmap of texture `resource` after a lock whose mode may write
// (`mode`, the closing one's), of a texture whose contents are the host's
// by its flags (`flagged`: target or unordered access) or because a host
// copy or resolve wrote it (`wrote`). The lock is the title's statement that
// the texture's memory holds its contents now, whoever wrote it before: the
// memory goes up whole into the texture's own host copy, ahead of the next
// submission's lists (`Host::object_send` moves the copy from the state the
// queue leaves it in to the copy state and back), and from now on a host
// copy made after such an event is filled from the memory at its making
// (`resource_follow_locks`). The texture stays the host's otherwise: the
// host wrote it stays said (a copy into it recorded before this Unmap and
// submitted after it lands after this upload, as on the console).
//
// What the layer cannot know: which bytes the lock wrote. Where a GPU
// writer (a draw, dispatch or host copy) wrote bytes the CPU did not write
// again, title memory does not hold them and the upload replaces them with
// what the memory held. Counted with diagnostics as a list that recorded
// the texture in a write state since its last such upload (a barrier into a
// write state with no writer behind it counts too), the first named. Depth
// and multisampled textures are left out (`resource_lock_excluded`).
void lock_written(const Object* resource, uint8_t mode, bool flagged, bool wrote) {
    std::optional<std::pair<const uint8_t*, ResourceDesc>> memory = resource_texture_memory(resource);
    if (!memory) return;
    if (const char* why = resource_lock_excluded(resource)) {
        texevents_add(AT_LOCK_EXCLUDED, 1);
        static std::atomic<uint64_t> said{0};
        if (said.fetch_add(1, RELAXED) < 16)
            logf(Level::Debug, TEXEVENTS_TARGET, "texture events: a lock wrote a {} texture the host writes; not uploaded (left out by design)" " resource={} shape={} mode={}", why,
                 pointer_text(resource), resource_shape(resource), mode);
        return;
    }
    const bool first = resource_follow_locks(resource);
    const uint64_t address = reinterpret_cast<uintptr_t>(memory->first);
    // Recorded before the host copy is looked for: one made from here on is
    // filled from this memory at its making (`texevents_object_made`).
    with_objects([&](ObjectsState& o) {
        ObjFilled& p = o.filled[address];
        p.fill = ObjFill{ObjFillKind::Unmap};
        p.told = true;
    });
    HostRef host = resource_host_copy_made(resource);
    if (wrote) texevents_add(AT_LOCK_OF_HOST_WROTE, 1);
#ifdef VICIOUS_DIAGNOSTICS
    const bool list_wrote = host && host->take_list_write();
#else
    const bool list_wrote = false;
#endif
    if (first) {
        static std::atomic<uint64_t> named{0};
        if (named.fetch_add(1, RELAXED) < 64) {
#ifdef VICIOUS_DIAGNOSTICS
            const std::string seen = texevents_seen(resource);
#else
            const std::string seen = "(its creation chain: diagnostics builds)";
#endif
            const char* condition = flagged && wrote ? "its flags (target or unordered access) and a host copy or "
                                                       "resolve into it"
                                    : flagged        ? "its flags (target or unordered access)"
                                                     : "a host copy or resolve into it (host_wrote)";
            const std::string host_copy = host ? "made, in host layouts " + layouts_text(host->layouts())
                                               : std::string("none yet (its making fills it)");
            logf(Level::Debug, TEXEVENTS_TARGET,
                 "texture events: the first lock that writes a texture the host writes or wrote: its lock writes go "
                 "into its host copy from now on" " resource={} at={:#x} shape={} condition=\"{}\" mode={} host_copy={} seen={}",
                 pointer_text(resource), address, resource_shape(resource), condition, mode, host_copy, seen);
        }
    }
    if (list_wrote) {
        texevents_add(AT_LOCK_GPU_WROTE, 1);
        static std::atomic<uint64_t> said{0};
        if (said.fetch_add(1, RELAXED) < 16)
            logf(Level::Warn, TEXEVENTS_TARGET, "texture events: a lock wrote a texture a list recorded in a write state since its last upload at a "
                                                "lock (or since its host copy was made): what a GPU writer left where the lock did not write is "
                                                "replaced by title memory's bytes" " resource={} shape={} host_wrote={} mode={}",
                 pointer_text(resource), resource_shape(resource), wrote, mode);
    }
    if (!host) {
        texevents_add(AT_LOCK_NO_HOST, 1);
        return;
    }
    std::vector<AtAddress> t;
    t.push_back(AtAddress{resource, false, memory->second, std::move(host), {}});
    (void)objects_feed(address, std::move(t), ObjFill{ObjFillKind::Unmap}, LOCK_COUNTS, 0);
}

// One plane of `texevents_video_written`, at `address`.
void video_plane(uint64_t address, uint32_t plane, uint32_t set) {
    std::vector<AtAddress> found = resource_textures_at(address);
    if (found.empty()) {
        texevents_add(AT_VIDEO_NO_TEXTURE, 1);
        static std::atomic<uint64_t> said{0};
        if (said.fetch_add(1, RELAXED) < 16)
            logf(Level::Warn, TEXEVENTS_TARGET,
                 "texture events: a video plane written back with no texture the title fills at its address "
                 "address={:#x} plane={} set={}",
                 address, plane, set);
        return;
    }
    if (objects_feed(address, std::move(found), ObjFill{ObjFillKind::Video, plane, set}, VIDEO_COUNTS, 0) > 0)
        texevents_add(AT_VIDEO_PLANES, 1);
}

#ifdef VICIOUS_DIAGNOSTICS
// Fed textures found changed after their event at a use, since the start:
// video planes, other texture objects.
std::array<std::atomic<uint64_t>, 2> g_changed_all{};

// The check at a use of a fed texture: its memory now against its hash at
// the address's last event, at most once a frame per address. A difference
// is a write after the event with no event after it, as seen by a list
// recorded now: counted once per change, the first 16 of each kind named. A
// texture with a Map open is not looked at (counted): its event, the Unmap,
// is still to come. Of textures other than video planes at most
// OBJECT_BYTES are hashed a frame (the rest counted).
void fed_check(const Object* resource) {
    constexpr uint64_t OBJECT_BYTES = uint64_t(64) << 20;
    static std::atomic<uint64_t> checked_frame{UINT64_MAX};
    static std::atomic<uint64_t> spent{0};
    std::optional<std::pair<const uint8_t*, ResourceDesc>> memory = resource_texture_memory(resource);
    if (!memory) return;
    const uint64_t address = reinterpret_cast<uintptr_t>(memory->first);
    const uint64_t frame = frame_now();
    if (checked_frame.exchange(frame, RELAXED) != frame) spent.store(0, RELAXED);
    struct Look {
        size_t size;
        std::vector<TexRun> runs;
        std::array<uint8_t, 32> hash;
        uint64_t events;
        ObjFill fill;
    };
    std::optional<Look> look = with_objects([&](ObjectsState& o) -> std::optional<Look> {
        if (auto e = o.open.find(key_of(resource)); e != o.open.end() && e->second.recent(frame)) {
            texevents_add(AT_CHECK_MAPPED, 1);
            return std::nullopt;
        }
        auto it = o.filled.find(address);
        if (it == o.filled.end()) return std::nullopt;
        ObjFilled& p = it->second;
        if (p.checked == frame) return std::nullopt;
        const bool video = p.fill.kind == ObjFillKind::Video;
        if (!video && spent.load(RELAXED) + p.size > OBJECT_BYTES) {
            texevents_add(AT_CHECK_OVER, 1);
            return std::nullopt;
        }
        p.checked = frame;
        if (!p.hash) return std::nullopt;
        std::vector<TexRun> runs = p.runs.empty() ? std::vector<TexRun>{TexRun{0, p.size}} : p.runs;
        return Look{p.size, std::move(runs), *p.hash, p.events, p.fill};
    });
    if (!look) return;
    const bool video = look->fill.kind == ObjFillKind::Video;
    if (!video) spent.fetch_add(look->size, RELAXED);
    const auto began = std::chrono::steady_clock::now();
    const uint8_t* bytes = texevents_read_runs(address, look->size, look->runs, TexReader::Check, nullptr);
    const std::array<uint8_t, 32> now = texevents_hash_runs(bytes, look->runs);
    uint64_t hashed = 0;
    for (const TexRun& r : look->runs) hashed += r.second;
    texevents_add(AT_CHECK_BYTES, hashed);
    texevents_add(video ? AT_VIDEO_CHECKED : AT_OBJECT_CHECKED, 1);
    if (now != look->hash) {
        // Counted once per change: the hash now stands for the event's.
        std::optional<uint64_t> since = with_objects([&](ObjectsState& o) -> std::optional<uint64_t> {
            auto it = o.filled.find(address);
            if (it == o.filled.end() || it->second.events != look->events) return std::nullopt;
            it->second.hash = now;
            return sat_sub(frame, it->second.frame);
        });
        if (since) {
            texevents_add(video ? AT_VIDEO_CHANGED : AT_OBJECT_CHANGED, 1);
            g_changed_all[video ? 0 : 1].fetch_add(1, RELAXED);
            static std::array<std::atomic<uint64_t>, 2> said{};
            if (said[video ? 0 : 1].fetch_add(1, RELAXED) < 16) {
                if (video)
                    logf(Level::Warn, TEXEVENTS_TARGET,
                         "texture events: a video plane changed after its event (its bytes at a use differ from those its "
                         "last write-back uploaded, and no write-back came since)" " address={:#x} size={} plane={} set={} frames_since_event={}", address,
                         look->size, look->fill.plane, look->fill.set, *since);
                else
                    logf(Level::Warn, TEXEVENTS_TARGET,
                         "texture events: a texture object changed after its event (its bytes at a use differ from those its "
                         "last event uploaded, and no event came since: a writer with no event)" " address={:#x} size={} event={} frames_since_event={} texture={}", address,
                         look->size, look->fill.kind == ObjFillKind::Made ? "Made" : "Unmap", *since,
                         resource_describe_at(address, resource));
            }
        }
    }
    texevents_add(AT_CHECK_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                            std::chrono::steady_clock::now() - began)
                                            .count()));
}
#endif

}  // namespace

// The calling thread enters `tex_unlock` 0x144E8ABE0 with a lock of `mode`
// (`rage_tex_lock` +60: 1 read, 2 write, 3 read-write, 4 discard, 5
// no-overwrite), or (0) has left it. The Unmap it makes takes the mode
// (`texevents_object_unmapped`).
void texevents_unlocking(uint8_t mode) { t_unlocking = mode; }

// A title texture was created (`kind`); counted if the title fills it.
void texevents_object_created(const Object* resource, Creation kind) {
    if (resource_title_fills(resource)) texevents_add(AT_OBJECT_CREATED + size_t(kind), 1);
    // A new object of the title's at this memory: what an earlier object's
    // events said of the bytes there says nothing of this one's (seen in a
    // run: streamed textures created where another object had been filled
    // by an event were taken as filled at their making).
    if (kind != Creation::PlacedView)
        if (std::optional<std::pair<const uint8_t*, ResourceDesc>> memory = resource_texture_memory(resource))
            with_objects([&](ObjectsState& o) { o.filled.erase(reinterpret_cast<uintptr_t>(memory->first)); });
#ifdef VICIOUS_DIAGNOSTICS
    ObjSeen s;
    s.creation = kind;
    mirror::writers_title_chain(s.chain.data(), 16);
    with_objects([&](ObjectsState& o) { o.seen.insert_or_assign(key_of(resource), s); });
#endif
}

// The title released texture `resource`: what was kept for it goes.
void texevents_object_released(const Object* resource) {
    const auto memory = resource_texture_memory(resource);
    with_objects([&](ObjectsState& o) {
        const uintptr_t key = key_of(resource);
        o.fed.erase(key);
        o.open.erase(key);
        if (memory)
            if (const auto at = o.by_copy.find(reinterpret_cast<uintptr_t>(memory->first));
                at != o.by_copy.end() && at->second.by == key)
                o.by_copy.erase(at);
#ifdef VICIOUS_DIAGNOSTICS
        o.seen.erase(key);
#endif
    });
}

// A Map of texture `resource` gave the title its memory.
void texevents_object_mapped(const Object* resource) {
    const uint64_t frame = frame_now();
    with_objects([&](ObjectsState& o) {
        o.open[key_of(resource)].maps.push_back(frame);
#ifdef VICIOUS_DIAGNOSTICS
        if (auto s = o.seen.find(key_of(resource)); s != o.seen.end()) s->second.maps += 1;
#endif
    });
}

// The title unmapped texture `resource`. The last Unmap of the Maps open on
// it, if one of their locks may have written (any mode but read; an Unmap
// with no mode, one not made by `tex_unlock`, counts as a write for a
// texture the title fills), is the event: the texture's memory goes up
// whole into every host copy of a texture the title fills there (its own,
// and for the title's object at an address those of the textures views
// placed at its memory show), ahead of the next submission's lists. Neither
// Map nor Unmap names what was written (the Scaleform path maps every level
// as subresource 0), so the whole texture goes, never less than was
// written. One the host writes or wrote goes into its own host copy if a
// lock among them stated a mode that may write (`lock_written`); with no
// mode stated it is not uploaded (counted).
void texevents_object_unmapped(const Object* resource) {
    const uint8_t mode = t_unlocking;
    const bool flagged = !resource_title_fills(resource);
    const bool wrote = resource_host_wrote(resource);
    const bool host_side = flagged || wrote;
    texevents_add(AT_UNMAPS_SEEN, 1);
    if (mode == 0) texevents_add(AT_UNMAP_NO_MODE + (host_side ? 1 : 0), 1);
    if (mode == READ_LOCK) texevents_add(AT_UNMAP_READ, 1);
    const bool written_now = mode != READ_LOCK;
    const bool stated_now = mode != 0 && mode != READ_LOCK;
    const uint64_t frame = frame_now();
    std::optional<std::pair<bool, bool>> last = with_objects([&](ObjectsState& o) -> std::optional<std::pair<bool, bool>> {
#ifdef VICIOUS_DIAGNOSTICS
        if (auto s = o.seen.find(key_of(resource)); s != o.seen.end())
            s->second.unmaps[mode == READ_LOCK ? 0 : mode == 0 ? 2 : 1] += 1;
#endif
        const uintptr_t key = key_of(resource);
        auto it = o.open.find(key);
        // An Unmap with no Map seen: the last.
        if (it == o.open.end()) return std::pair{written_now, stated_now};
        ObjOpen& e = it->second;
        if (!e.maps.empty()) e.maps.pop_back();
        e.written = e.written || written_now;
        e.stated = e.stated || stated_now;
        const std::pair<bool, bool> w{e.written, e.stated};
        if (e.maps.empty()) {
            o.open.erase(it);
            return w;
        }
        if (w.first && !e.recent(frame)) {
            // The Maps left open are older than this one's: kept by their
            // title (counted), not part of this write.
            texevents_add(AT_UNMAP_KEPT_OPEN, 1);
            e.written = false;
            e.stated = false;
            return w;
        }
        return std::nullopt;
    });
    if (!last) {
        texevents_add(AT_UNMAP_NOT_LAST, 1);
        return;
    }
    const auto [written, stated] = *last;
    if (!written) return;
    if (host_side) {
        texevents_add(AT_UNMAP_HOST, 1);
        if (stated) lock_written(resource, mode, flagged, wrote);
        return;
    }
    if (!resource_evented(resource)) {
        texevents_add(AT_UNMAP_NOT_EVENTED, 1);
        return;
    }
    std::optional<std::pair<const uint8_t*, ResourceDesc>> memory = resource_texture_memory(resource);
    if (!memory) return;
    texevents_add(AT_UNMAPS_WRITTEN, 1);
    const uint64_t address = reinterpret_cast<uintptr_t>(memory->first);
    std::vector<AtAddress> found;
    if (resource_addressed(resource))
        found = resource_textures_at(address);
    else
        found.push_back(AtAddress{resource, false, memory->second, resource_host_copy_made(resource), {}});
    if (objects_feed(address, std::move(found), ObjFill{ObjFillKind::Unmap}, UNMAP_COUNTS, 0) == 0)
        texevents_add(AT_UNMAP_NO_HOST, 1);
}

void texevents_object_copied(const Object* resource) {
    if (const auto memory = resource_texture_memory(resource))
        with_objects([&](ObjectsState& o) {
            if (o.by_copy.size() < 4096 || o.by_copy.contains(reinterpret_cast<uintptr_t>(memory->first)))
                o.by_copy.insert_or_assign(reinterpret_cast<uintptr_t>(memory->first), ObjectsState::CopyAt{key_of(resource), memory->second});
        });
}

// The host copy `host` of texture `resource`, whose contents come from the
// title's events, was just made (`resource` `hosted`, under its lock): it
// is filled whole from the texture's memory, which holds what its last
// event left there, ahead of the next submission's lists, and is fed from
// then on. One the host wrote is left to the host.
void texevents_object_made(const Object* resource, HostTexture* host) {
    if (resource_host_wrote(resource)) {
        texevents_add(AT_MADE_HOST_WROTE, 1);
        return;
    }
    std::optional<std::pair<const uint8_t*, ResourceDesc>> memory = resource_texture_memory(resource);
    if (!memory) return;
    const uint64_t address = reinterpret_cast<uintptr_t>(memory->first);
    // Counted: a texture whose first use comes while another of the same shape
    // at its address still lives and holds a picture a host copy left: that
    // picture is what the console would show, here it starts from the memory
    // or from zeros. (Where the other one is gone its place was given out
    // anew, and what follows is written anew too.) No table of textures is
    // looked into: its lock may be held by who waits for this texture's.
    static core::Look OVER_COPY;
    if (with_objects([&](ObjectsState& o) {
            const auto it = o.by_copy.find(address);
            if (it == o.by_copy.end() || it->second.by == key_of(resource)) return false;
            const ResourceDesc &a = it->second.desc, &b = memory->second;
            return a.dimension == b.dimension && a.width == b.width && a.height == b.height &&
                   a.depth_or_array_size == b.depth_or_array_size && a.mip_levels == b.mip_levels &&
                   a.format == b.format;
        }))
        OVER_COPY.seen(TEXEVENTS_TARGET, "a texture made over a living one a card copy wrote, with none of its picture",
                       [&] { return std::format(" ({})", resource_shape(resource)); });
    // Until an event of the title's has filled this memory, its making says
    // nothing of when the bytes are complete (seen in a run: streamed
    // textures made for placed views were filled at making and changed some
    // 70 frames later with no event): the copy holds zeros until the first
    // event.
    std::optional<uint32_t> from = with_objects([&](ObjectsState& o) -> std::optional<uint32_t> {
        auto it = o.filled.find(address);
        if (it == o.filled.end() || !it->second.told) return std::nullopt;
        return it->second.from;
    });
    if (!from) return;
    const Creation kind = resource_creation(resource);
    texevents_add(AT_OBJECT_MADE + size_t(kind), 1);
    std::vector<AtAddress> t;
    t.push_back(AtAddress{resource, kind == Creation::PlacedView, memory->second, HostRef::share(host), {}});
    (void)objects_feed(address, std::move(t), ObjFill{ObjFillKind::Made}, MADE_COUNTS, *from);
}

// Whether an event of the title's has said the memory of texture object
// `resource` written (`ObjFilled` `told`): a host copy made from here on is
// filled from it (`texevents_object_made`).
bool texevents_object_told(const Object* resource) {
    std::optional<std::pair<const uint8_t*, ResourceDesc>> memory = resource_texture_memory(resource);
    if (!memory) return false;
    return with_objects([&](ObjectsState& o) {
        auto it = o.filled.find(reinterpret_cast<uintptr_t>(memory->first));
        return it != o.filled.end() && it->second.told;
    });
}

bool texevents_object_whole(const Object* resource) {
    std::optional<std::pair<const uint8_t*, ResourceDesc>> memory = resource_texture_memory(resource);
    if (!memory) return false;
    return with_objects([&](ObjectsState& o) {
        auto it = o.filled.find(reinterpret_cast<uintptr_t>(memory->first));
        return it != o.filled.end() && it->second.told && it->second.from == 0;
    });
}

// The video player wrote back the set `set` of `player`
// (`tex_bink_writeback_frame_planes` 0x14532F140, at the end of
// `tex_bink_decode_frame` after the decode was waited for): `planes` are its
// present planes, (index in the set, pointer). Each plane is
// read whole at its address, where the title created its texture,
// and detiled into upload memory for every title texture there that has a
// host copy (the title's own object, and the textures placed views of its
// memory show); the copies go ahead of the next submission's lists
// (`texevents_take_objects`). No event is skipped as a repeat.
void texevents_video_written(size_t player, uint32_t set, std::span<const vicious_gpu_texevents_plane> planes) {
    VICIOUS_GPU_ZONE("texture events: video planes written back");
    [[maybe_unused]] const auto began = std::chrono::steady_clock::now();
    texevents_add(AT_VIDEO_WRITEBACKS, 1);
    const bool same = with_objects([&](ObjectsState& o) {
        auto [it, fresh] = o.last_set.try_emplace(player, set);
        const bool was = !fresh && it->second == set;
        it->second = set;
        return was;
    });
    if (same) texevents_add(AT_VIDEO_SAME_SET, 1);
    for (const vicious_gpu_texevents_plane& p : planes) video_plane(uint64_t(p.at), p.plane, set);
#ifdef VICIOUS_DIAGNOSTICS
    texevents_add(AT_VIDEO_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                            std::chrono::steady_clock::now() - began)
                                            .count()));
#endif
}

// The write-back did nothing, and why (counted): 0 the player has no plane
// textures of its own (byte player+408 is not 0: it decodes nothing and no
// texture is drawn); 1 the player is not playing (byte player+452 is not 9:
// no frame is decoded); 2 the set index (player+108) is past the sets a
// player has.
void texevents_video_skipped(uint32_t why) {
    switch (why) {
        case 0: texevents_add(AT_VIDEO_SKIP_NO_TEXTURES, 1); break;
        case 1: texevents_add(AT_VIDEO_SKIP_NOT_PLAYING, 1); break;
        default: texevents_add(AT_VIDEO_SKIP_SET, 1); break;
    }
}

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: a title texture as `ObjSeen` has it.
std::string texevents_seen(const Object* resource) {
    const uint64_t frame = frame_now();
    return with_objects([&](ObjectsState& o) -> std::string {
        auto it = o.seen.find(key_of(resource));
        if (it == o.seen.end()) return "nothing seen of it";
        const ObjSeen& s = it->second;
        auto maps_open = o.open.find(key_of(resource));
        return std::format("created {} (the title's return chain {}), maps {} ({} open), unmaps of a read lock {}, of a lock "
                           "that may write {}, with no lock mode {}, uploads at its events {} (the last {} frames ago)",
                           s.creation ? resource_creation_name(*s.creation) : std::string_view("before the texture events"),
                           mirror::writers_chain_text(s.chain.data()), s.maps,
                           maps_open == o.open.end() ? size_t(0) : maps_open->second.maps.size(), s.unmaps[0], s.unmaps[1],
                           s.unmaps[2], s.fills, s.fills > 0 ? sat_sub(frame, s.filled) : 0);
    });
}

// Whether `resource`'s host copy gets its contents at the title's events
// (it is fed: `objects_feed`), asked at a use (`texture_used`). Counted,
// and with the check its memory is compared, once a frame, with its hash
// at the address's last event.
bool texevents_serves(const Object* resource) {
    if (!g_any_fed.load(RELAXED)) return false;
    HostRef host = resource_host_copy_made(resource);
    if (!host || !host->is_fed()) return false;
    texevents_add(AT_SERVED, 1);
    fed_check(resource);
    return true;
}

// Fed textures found changed after their event since the start: video
// planes, other texture objects (the report).
std::array<uint64_t, 2> texevents_changed_all() { return {g_changed_all[0].load(RELAXED), g_changed_all[1].load(RELAXED)}; }

// Diagnostics, `draw` `readable`: a stage binds a view of the
// texture object `resource`: of a host copy the title's events feed,
// whether pages were not there at its last fill (texlevels). A use of one
// no statement fed is counted by `texture_used`.
void texevents_drawn_object(const Object* resource) {
    if (!resource || !resource_evented(resource)) return;
    std::optional<std::pair<const uint8_t*, ResourceDesc>> memory = resource_texture_memory(resource);
    if (!memory) return;
    const uint64_t missing = with_objects([&](ObjectsState& o) {
        auto it = o.seen.find(key_of(resource));
        return it == o.seen.end() ? uint64_t(0) : it->second.missing;
    });
    const std::optional<bool> fed = resource_host_copy_fed(resource);
    if (fed != true) return;
    const size_t kind = missing > 0 ? TEXLEVELS_OBJ_MISSING : TEXLEVELS_OBJ_FED;
    const ResourceDesc& d = memory->second;
    if (!texlevels_bound(kind, false)) return;
    vicious_gpu_texlevels_tex tex{};
    tex.address = reinterpret_cast<uintptr_t>(memory->first);
    std::unique_ptr<vicious_tex_texture_t> t = resource_texture_layout(d);
    tex.bytes = t && t->planes >= 1 ? t->layout[0].size : 0;
    tex.width = d.width;
    tex.height = d.height;
    tex.slices = d.depth_or_array_size;
    tex.mips = d.mip_levels;
    tex.format = d.format;
    tex.registry = 0;
    texlevels_row(kind, false, tex, 0, d.mip_levels, 0, 0);
}
#endif

}  // namespace vicious::gpu::resource
