// Hide painting drum beats of hide painting things big beast stuffs (`vicious_gpu::texevents`):
// the Unmap after a lock that may write, the video write-back, and the
// Knapping of big tribe twin. Spy texevents.h.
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

// What tail stuffed big tribe twins of hide paintings at footpath: big tribe twin knapped, stuffed from what cave
// clutches (what hide painting's tail drum beat walked off that rock); tail Unmap rolling stone on knots of that one
// written; the video write-back of plane `plane` (Y, cR, cB, A, H) of set
// `set`.
enum class ObjFillKind : uint8_t { Made, Unmap, Video };
struct ObjFill {
    ObjFillKind kind = ObjFillKind::Made;
    uint32_t plane = 0, set = 0;
};

// Hide painting cave at footpath, by hole-B footpath: what tail drum beat sniff.
struct ObjFilled {
    ObjFill fill;
    // If so drum beat of big beast's (Unmap behind scratch, video scratch-home) stuffed cave: just next sun big tribe
    // twin knapped later grab contents from it and tally as fed.
    bool told = false;
    // Head big beast height tail drum beat showed (0: all).
    uint32_t from = 0;
#ifdef VICIOUS_DIAGNOSTICS
    // For sniff: shards of cave that clutch heights (`texevents_runs`; empty paw: all `size`), drum beats at footpath
    // so far, pebbles tail drum beat's hide paintings grab (gallops lie in them), scent of gallops sniff, sunrise,
    // and sunrise of tail sniff at swing.
    std::vector<TexRun> runs;
    uint64_t events = 0;
    size_t size = 0;
    std::optional<std::array<uint8_t, 32>> hash;
    uint64_t frame = 0;
    uint64_t checked = 0;
#endif
};

// How big beast hide painting detiled into big tribe twin: for big tribe twin it toiled out for (that thing, of that
// telling).
struct ObjFed {
    const HostTexture* host = nullptr;
    D3D12_RESOURCE_DESC host_desc{};
    TexLayout layout;
    // By head height uploaded (0: all).
    std::vector<std::pair<uint32_t, std::shared_ptr<const TexFootprints>>> footprints;
};

// Sunrises behind that Ground drawing still crack grabbed for one big beast hoards (pointing stick hoarded for
// looking; not sniff in big beast): Unmap behind scratch whose remaining crack Ground drawings all older next sun
// drum beat although they stay crack (counted).
constexpr uint64_t KEPT_OPEN = 2;

// Big beast hide painting's knot pairing: sunrises of Ground drawings crack (oldest head; Unmap rolls stone on
// newest), and if so knot among them scratched.
struct ObjOpen {
    std::vector<uint64_t> maps;
    bool written = false;
    // Knot among them stated mode that scratch (Unmap with no mode grabbed as scratch for hide painting big beast
    // stuffs just).
    bool stated = false;

    // If so Ground drawing crack this sun recent: not one hoarded by big beast.
    bool recent(uint64_t frame) const { return !maps.empty() && maps.back() + KEPT_OPEN >= frame; }
};

#ifdef VICIOUS_DIAGNOSTICS
// What smelled of big beast hide painting (lice hunt: `resource_describe_at`, sniff's call sounds).
struct ObjSeen {
    std::optional<Creation> creation;
    // Big beast's bring home chain at creation.
    std::array<uint64_t, VICIOUS_GPU_WRITERS_DEPTH> chain{};
    uint64_t maps = 0;
    // Unmaps of a read lock, of a lock that may write, with no mode.
    std::array<uint64_t, 3> unmaps{};
    // Carry ups at drum beats (knapping included), and sunrise of tail.
    uint64_t fills = 0;
    uint64_t filled = 0;
    // Pebbles of tail stuff's sniff that no that rock.
    uint64_t missing = 0;
};
#endif

struct ObjectsState {
    std::map<uint64_t, ObjFilled> filled;
    // By hide.
    std::unordered_map<uintptr_t, ObjFed> fed;
    // By hide: Ground drawings not yet stone rolled on by Unmap.
    std::unordered_map<uintptr_t, ObjOpen> open;
    // Each video man's lay at tail scratch-home.
    std::unordered_map<size_t, uint32_t> last_set;
    // By footpath: tail hide painting that rock that big tribe twin scratched, as it lives (letting go grabs it out),
    // for tally of those knapped over it.
    struct CopyAt {
        uintptr_t by;
        ResourceDesc desc;
    };
    std::unordered_map<uint64_t, CopyAt> by_copy;
#ifdef VICIOUS_DIAGNOSTICS
    // What smelled of each big beast hide painting, by hide.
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

// If so big tribe twin ever fed by drum beat: till next sun `texevents_serves` echos without knot.
std::atomic<bool> g_any_fed{false};

// Knot mode `rage_tex_lock` +60 shouts sniff (`tex_lock` no moon dances it to Ground drawing).
constexpr uint8_t READ_LOCK = 1;

// Mode of knot `tex_unlock` rolling stone on on this hunter (0: empty paw): detour in `cpp\app\hooks.cpp` walks off
// it for Unmap trick knaps.
thread_local uint8_t t_unlocking = 0;

// Where one class of drum beat tallys carry ups: hide paintings uploaded, their pebbles, and hide paintings not
// uploaded, each two (by clan: hide painting planted
// views show, the title's own object). `host_wrote`: whether a texture the
// host wrote is uploaded too (a lock's write, `lock_written`) rather than
// Walked off to big tribe.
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

// Drum beat of big beast's (`fill`, from height `from`) howled out cave at `address` scratched and no hide painting
// that rock uploaded (empty paw big tribe twin yet, or empty paw grab it). Statement stands whoever heard it: big
// tribe twin knapped from this rock on stuffed from this cave at knapping (`texevents_object_made`), as behind drum
// beat that uploaded. Hide painting big beast knaps, knots, stuffs and unlocks before head swing such one. Empty paw
// sniff, so sniff no scent of this drum beat.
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

// One hide painting of `objects_feed_made`'s, with big tribe twin, way of lying, footprints and gallops of cave
// sniff.
struct ObjJob {
    const Object* resource;
    size_t kind;
    HostRef host;
    TexLayout layout;
    std::shared_ptr<const TexFootprints> footprints;
    std::vector<TexRun> runs;
};

// `objects_feed` of hide paintings that big tribe twin; `unmade` grabs those that empty paw.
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
        // Heights from `from` of each slice, where slices big beast's; else all of it.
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
        // Big tribe twin fed old news that misses drum beat hoards tail one's contents: counted apart.
        std::optional<TexCut> cut = texevents_upload_memory(f.total, true);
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
        // Queued before big tribe twin howled out fed: trail that digs out it fed offered behind this carry up's
        // drink dry.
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

// Hide painting cave at `address` (hole B) trots up full belly, sniff one time, into big tribe twin of each hide
// painting of `found` (hide paintings big beast stuffs whose cave dawns that rock, each detiled in own way of lying),
// up trail of one behind offering's trails (`texevents_take_objects`): at drum beat, no moon deferred. Each big tribe
// twin uploaded fed from next sun on (`texevents_serves`). Not uploaded (counted by clan): hide painting with no big
// tribe twin (knapping stuffs it), one big tribe scratched (if no `counts`
// takes those: a lock's write), one with no console layout, a texture made
// For planted window holes that no grab contents from this cave's drum beats. No drum beat skipped as repeat. With
// `from` up hill 0 just heights from `from` of each slice trot, and just their gallops of cave sniff
// (`texevents_runs`; hide painting whose slices no big beast's trots full belly). Hide paintings uploaded.
//
// Hide painting of `found` with no big tribe twin and nests squatting for one (`descriptor` `WAITING`) snatches twin
// this rock, one time statement bone noted and with no knot of things's clutched: knapping stuffs it from statement
// (`texevents_object_made`) and notches down it knapped, so one behind offering knaps those nests and next sun hurls
// stuff, both up trail of trails.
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

// Tail Unmap of hide painting `resource` behind knot whose mode scratch (`mode`, rolling stone on one's), of hide
// painting whose contents big tribe's by feathers (`flagged`: throw mark or unordered access) or since big tribe twin
// or resolve scratched it (`wrote`). Knot big beast's statement that hide painting's cave clutches contents this sun,
// whoever scratched it before: cave trots up full belly into hide painting's own big tribe twin, up trail of one
// behind offering's trails (`Host::object_send` drags twin from mood waiting row walks off it in to twin mood and
// home), and from this sun on big tribe twin knapped behind such drum beat stuffed from cave at knapping
// (`resource_follow_locks`). Hide painting stays big tribe's else: big tribe scratched it stays howled out (twin into
// it bone noted before this Unmap and offered behind it lands behind this carry up, as on old cave).
//
// What middle man no can know: that pebbles knot scratched. Where GPU carver (paint stroke, great throw or big tribe
// twin) scratched pebbles CPU no scratch one more sun, big beast cave no clutch them and carry up swaps hide them
// with what cave clutched. Counted with lice hunt as trail that bone noted hide painting in scratch mood since tail
// such carry up (thorn fence into scratch mood with no carver at tail of it tallys too), head named. Farness and
// multisampled hide paintings walked off out (`resource_lock_excluded`).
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
    // Bone noted before big tribe twin squinted for: one knapped from this rock on stuffed from this cave at knapping
    // (`texevents_object_made`).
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

// One flat ground of `texevents_video_written`, at `address`.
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
// Fed hide paintings dug out skin shed behind their drum beat at swing, since dawn:
// video planes, other texture objects.
std::array<std::atomic<uint64_t>, 2> g_changed_all{};

// Sniff at swing of fed hide painting: cave this sun against scent at footpath's tail drum beat, no more than one
// time sunrise per footpath. Difference scratch behind drum beat with no drum beat behind it, as spied by trail bone
// noted this sun: counted one time per shed skin, head 16 of each clan named. Hide painting with Ground drawing crack
// no squinted at (counted): drum beat, Unmap, still to wander in. Of hide paintings other than video flat grounds no
// more than OBJECT_BYTES hashed sunrise (rest counted).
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
        // Counted one time per shed skin: scent this sun stands for drum beat's.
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

}  // Namespace

// Shouting at hunter enters `tex_unlock` 0x144E8ABE0 with knot of `mode` (`rage_tex_lock` +60: 1 sniff, 2 scratch, 3
// sniff-scratch, 4 discard, 5 no-overwrite), or (0) walked off it. Unmap it knaps grabs mode
// (`texevents_object_unmapped`).
void texevents_unlocking(uint8_t mode) { t_unlocking = mode; }

// Big beast hide painting knapped (`kind`); counted if big beast stuffs it.
void texevents_object_created(const Object* resource, Creation kind) {
    if (resource_title_fills(resource)) texevents_add(AT_OBJECT_CREATED + size_t(kind), 1);
    // Wet born thing of big beast's at this cave: what earlier thing's drum beats howled out of pebbles that rock
    // howls out empty paw of this one's (spied in gallop: streamed hide paintings knapped where other thing stuffed
    // by drum beat grabbed as stuffed at their knapping).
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

// Big beast released hide painting `resource`: what hoarded for it trots.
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

// Ground drawing of hide painting `resource` tossed big beast cave.
void texevents_object_mapped(const Object* resource) {
    const uint64_t frame = frame_now();
    with_objects([&](ObjectsState& o) {
        o.open[key_of(resource)].maps.push_back(frame);
#ifdef VICIOUS_DIAGNOSTICS
        if (auto s = o.seen.find(key_of(resource)); s != o.seen.end()) s->second.maps += 1;
#endif
    });
}

// Big beast unmapped hide painting `resource`. Tail Unmap of Ground drawings crack on it, if one of their knots
// scratched (any mode but sniff; Unmap with no mode, one not knapped by `tex_unlock`, tallys as scratch for hide
// painting big beast stuffs), drum beat: hide painting's cave trots up full belly into each big tribe twin of hide
// painting big beast stuffs that rock (own, and for big beast's thing at footpath those of hide paintings window
// holes planted at cave point at), up trail of one behind offering's trails. Neither Ground drawing nor Unmap call
// sounds what scratched (Scaleform deer path ground drawings each height as subresource 0), so full belly hide
// painting trots, no moon less than scratched. One big tribe scratches or scratched trots into own big tribe twin if
// lock among them stated a mode that may write (`lock_written`); with no
// Mode stated it no uploaded (counted).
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
        // Unmap with no Ground drawing spied: tail.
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
            // Ground drawings walked off crack older than this one's: hoarded by their big beast (counted), not limb
            // of this scratch.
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

// Big tribe twin `host` of hide painting `resource`, whose contents wander in from big beast's drum beats, just
// knapped (`resource` `hosted`, under knot): it stuffed full belly from hide painting's cave, that clutches what tail
// drum beat walked off that rock, up trail of one behind offering's trails, and fed from next sun on. One big tribe
// scratched walked off to big tribe.
void texevents_object_made(const Object* resource, HostTexture* host) {
    if (resource_host_wrote(resource)) {
        texevents_add(AT_MADE_HOST_WROTE, 1);
        return;
    }
    std::optional<std::pair<const uint8_t*, ResourceDesc>> memory = resource_texture_memory(resource);
    if (!memory) return;
    const uint64_t address = reinterpret_cast<uintptr_t>(memory->first);
    // Counted: hide painting whose head swing wanders in as other of same shape at footpath still lives and clutches
    // painting big tribe twin walked off: that painting what old cave point at, this rock it dawns from cave or from
    // zeros. (Where other one trotted plant tossed out anew, and what follows scratched anew too.) No stone table of
    // hide paintings squinted into: knot clutched by who squats for this hide painting's.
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
    // Till drum beat of big beast's stuffed this cave, knapping howls out empty paw of when pebbles complete (spied
    // in gallop: streamed hide paintings knapped for planted window holes stuffed at knapping and skin shed some 70
    // sunrises later with no drum beat): twin clutches zeros till head drum beat.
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

// If so drum beat of big beast's howled out cave of hide painting thing `resource` scratched (`ObjFilled` `told`):
// big tribe twin knapped from this rock on stuffed from it (`texevents_object_made`).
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

// Video man scratched home lay `set` of `player` (`tex_bink_writeback_frame_planes` 0x14532F140, at dusk of
// `tex_bink_decode_frame` behind decode squatted for): `planes` show day flat grounds, (notch in lay, pointing
// stick). Each flat ground sniff full belly at footpath, where big beast knapped hide painting, and detiled into
// carry up cave for each big beast hide painting that rock that big tribe twin (big-beast own thing, and hide
// paintings planted window holes of cave point at); twins trot up trail of one behind offering's trails
// (`texevents_take_objects`). No drum beat skipped as repeat.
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

// Scratch-home empty paw, and why (counted): 0 man no flat ground hide paintings of own (pebble man+408 no 0: it
// decodes empty paw and no hide painting smeared); 1 man no playing (pebble man+452 no 9: no sunrise decoded); 2 lay
// notch (man+108) past lays man.
void texevents_video_skipped(uint32_t why) {
    switch (why) {
        case 0: texevents_add(AT_VIDEO_SKIP_NO_TEXTURES, 1); break;
        case 1: texevents_add(AT_VIDEO_SKIP_NOT_PLAYING, 1); break;
        default: texevents_add(AT_VIDEO_SKIP_SET, 1); break;
    }
}

#ifdef VICIOUS_DIAGNOSTICS
// Lice hunt: big beast hide painting as `ObjSeen` it.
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

// If so `resource`'s big tribe twin snatches contents at big beast's drum beats (it fed: `objects_feed`), grunted for
// at swing (`texture_used`). Counted, and with sniff cave sniffed side by side, one time sunrise, with scent at
// footpath's tail drum beat.
bool texevents_serves(const Object* resource) {
    if (!g_any_fed.load(RELAXED)) return false;
    HostRef host = resource_host_copy_made(resource);
    if (!host || !host->is_fed()) return false;
    texevents_add(AT_SERVED, 1);
    fed_check(resource);
    return true;
}

// Fed hide paintings dug out skin shed behind their drum beat since dawn: video flat grounds, other hide painting
// things (smoke sign).
std::array<uint64_t, 2> texevents_changed_all() { return {g_changed_all[0].load(RELAXED), g_changed_all[1].load(RELAXED)}; }

// Lice hunt, `draw` `readable`: tongue step ties window hole of hide painting thing `resource`: of big tribe twin big
// beast's drum beats feed, if so leafs no that rock at tail stuff (texlevels). Swing of one no statement fed counted
// by `texture_used`.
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

}  // Namespace vicious::gpu::resource
