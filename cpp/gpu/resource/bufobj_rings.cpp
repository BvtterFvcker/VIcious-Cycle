// Diagnostics: the two rings whose write lock stays open while the render
// side records and submits (147BE0328, 14AB56208).
// At each open of their lock (gbuf_ring_lock_write returned true, on the
// title's thread) and at each list's first use of a member under its open
// lock (the shadow's owned use), the title's thread state is read as the
// ring functions read it (gbuf_ring_lock_write 0x145121579..0x145121585: the
// flags byte of the thread's title TLS block, & 6, choosing the snapshot
// count *0x14ABCE2A8 over the live count 0x14ABCE29C), with the counters and
// the ring's own counter (ring+0x20: the counter, and the frame it last
// advanced at). Counted by (ring, thread flags at the open, at the use), the
// first few of each said with the title's chain and the ask.
#include "gpu/resource/views.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <intrin.h>

#include <algorithm>
#include <cstring>
#include <map>

#include "gpu/mirror/shadow.h"

namespace vicious::gpu::resource {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::bufobj::rings";

std::mutex g_watch_lock;
std::optional<RingWatch> g_watch;
std::atomic<bool> g_watched{false};

const RingWatch* watch_get() {
    if (!g_watched.load(std::memory_order_acquire)) return nullptr;
    return &*g_watch;
}

// The calling thread's state as the ring functions read it; none: not
// readable (no title TLS block, no hooks table).
struct State {
    // The flags byte & mask.
    std::optional<uint8_t> flags;
    std::optional<uint32_t> live;
    std::optional<uint32_t> snapshot;
};

// T at `at`, if `at` is not null. The callers pass the title's globals, the
// title's TLS block of this thread and its TLS array, or a ring object of the
// title's, each alive while the title runs.
template <typename T>
std::optional<T> read_at(size_t at) {
    if (at == 0) return std::nullopt;
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(at), sizeof(T));
    return v;
}

// This thread's TLS array (TEB.ThreadLocalStoragePointer).
size_t tls_array() { return size_t(__readgsqword(0x58)); }

State state() {
    const RingWatch* w = watch_get();
    if (!w) return State{};
    State s;
    if (w->tls_index) {
        size_t array = tls_array();
        if (array != 0) {
            if (std::optional<size_t> block = read_at<size_t>(array + 8 * size_t(*w->tls_index)); block && *block != 0) {
                if (std::optional<uint8_t> b = read_at<uint8_t>(*block + w->flags_at))
                    s.flags = uint8_t(*b & w->flags_mask);
            }
        }
    }
    s.live = read_at<uint32_t>(w->live_counter);
    if (std::optional<size_t> p = read_at<size_t>(w->snapshot_counter)) s.snapshot = read_at<uint32_t>(*p);
    return s;
}

std::string flags_words(std::optional<uint8_t> flags) {
    return flags ? std::format("flags {:#x}", *flags) : std::string("no title TLS block");
}

std::string number(std::optional<uint32_t> n) { return n ? std::to_string(*n) : std::string("?"); }

// The ring's own counter: the count, and the frame it advanced at.
std::string counter_words(std::optional<uint64_t> counter) {
    return counter ? std::format("{} (advanced at frame {})", uint32_t(*counter), *counter >> 32) : std::string("?");
}

struct Open {
    State state;
    uint64_t counter;
};

struct Ring {
    // Its global's offset in the image.
    size_t name;
    // The ring object.
    size_t ring;
    // The members' memory, `count` of them.
    std::array<size_t, 3> members;
    uint8_t count;
    // The last open of each member.
    std::array<std::optional<Open>, 3> opens;
};

// An optional byte as an ordered key (none before any value).
int32_t key_of(std::optional<uint8_t> v) { return v ? int32_t(*v) : -1; }
std::optional<uint8_t> of_key(int32_t k) { return k < 0 ? std::nullopt : std::optional<uint8_t>(uint8_t(k)); }

std::mutex g_rings_lock;
std::vector<Ring> g_rings;
// Opens by (ring, thread flags, live == snapshot).
std::mutex g_opens_lock;
std::map<std::tuple<size_t, int32_t, bool>, uint64_t> g_opens;
// Uses by (ring, thread flags at the member's last open (-2: no open seen),
// at the use, whether the nearest frame outside the layer at the use is the
// title's).
std::mutex g_uses_lock;
std::map<std::tuple<size_t, int32_t, int32_t, bool>, uint64_t> g_uses;

// The first of each key said.
constexpr uint64_t SAY = 4;

std::string ring_words(size_t name) { return std::format("title+{:#x}", name); }

}  // namespace

void rings_watch(const RingWatch& watch) {
    logf(Level::Debug, TARGET,
         "buffer objects: the watched rings' thread state is read from the title's TLS block in this slot of the TLS "
         "array, and from these counters (diagnostics) tls_index={} flags_at={:#x} flags_mask={:#x} "
         "live_counter={:#x} snapshot_counter={:#x}",
         watch.tls_index ? std::format("Some({})", *watch.tls_index) : std::string("None"), watch.flags_at,
         watch.flags_mask, watch.live_counter, watch.snapshot_counter);
    std::lock_guard g(g_watch_lock);
    if (g_watched.load(std::memory_order_relaxed)) return;
    g_watch = watch;
    g_watched.store(true, std::memory_order_release);
}

std::optional<bool> rings_in_title(uint64_t frame) {
    const RingWatch* w = watch_get();
    if (!w) return std::nullopt;
    static const size_t title = mirror::writers_module_of(w->live_counter);
    if (title == 0) return std::nullopt;
    return frame != 0 && mirror::writers_module_of(size_t(frame)) == title;
}

std::string rings_chain_words(const Chain& chain) {
    if (chain[0] == 0) return "(no frame outside the layer)";
    if (rings_in_title(chain[0]) == std::optional<bool>(false))
        return std::format("(nearest frame not the title's) {}", mirror::writers_chain_text(chain.data()));
    return mirror::writers_chain_text(chain.data());
}

void rings_opened(size_t name, size_t ring, std::optional<uint8_t> member, const std::array<size_t, 3>& members,
                  uint8_t count, uint64_t counter) {
    State s = state();
    bool same = s.live.has_value() && s.live == s.snapshot;
    {
        std::lock_guard g(g_rings_lock);
        auto it = std::find_if(g_rings.begin(), g_rings.end(), [&](const Ring& r) { return r.name == name; });
        if (it == g_rings.end()) {
            g_rings.push_back(Ring{name, ring, members, count, {}});
            it = g_rings.end() - 1;
        }
        Ring& r = *it;
        if (r.members != members) r.opens = {};
        r.ring = ring;
        r.members = members;
        r.count = count;
        if (member && *member < 3) r.opens[*member] = Open{s, counter};
    }
    uint64_t times = 0;
    {
        std::lock_guard g(g_opens_lock);
        times = ++g_opens[{name, key_of(s.flags), same}];
    }
    if (times <= SAY) {
        Chain chain{};
        mirror::writers_title_chain(chain.data(), 16);
        logf(Level::Debug, TARGET,
             "buffer objects: a write lock on a watched ring opened (the first {} of each ring, thread flags and live "
             "== snapshot; counted) ring={} member={} member_memory={:#x} thread={} live={} snapshot={} "
             "ring_counter={} opened_by={}",
             SAY, views_quoted(ring_words(name)), views_quoted(member ? std::to_string(*member) : std::string("?")),
             member && *member < 3 ? members[*member] : size_t(0), views_quoted(flags_words(s.flags)),
             views_quoted(number(s.live)),
             views_quoted(number(s.snapshot)), views_quoted(counter_words(counter)),
             views_quoted(rings_chain_words(chain)));
    }
}

void rings_used(const BufObject& object, uint64_t address, uint64_t asked, uint64_t kept, std::string_view who) {
    struct Found {
        size_t name, ring, member;
        std::optional<Open> open;
    };
    std::optional<Found> found;
    {
        std::lock_guard g(g_rings_lock);
        for (const Ring& r : g_rings) {
            for (size_t m = 0; m < r.count && m < 3; m++) {
                if (r.members[m] == object.start) {
                    found = Found{r.name, r.ring, m, r.opens[m]};
                    break;
                }
            }
            if (found) break;
        }
    }
    if (!found) return;
    State s = state();
    Chain chain{};
    mirror::writers_title_chain(chain.data(), 48);
    bool title = rings_in_title(chain[0]).value_or(false);
    uint64_t times = 0;
    {
        std::lock_guard g(g_uses_lock);
        int32_t opened = found->open ? key_of(found->open->state.flags) : -2;
        times = ++g_uses[{found->name, opened, key_of(s.flags), title}];
    }
    if (times > SAY) return;
    std::optional<uint64_t> now = read_at<uint64_t>(found->ring + 0x20);
    uint64_t start = object.start, len = object.len;
    const std::optional<Open>& open = found->open;
    logf(Level::Debug, TARGET,
         "buffer objects: a list uses a watched ring's member under its open write lock (the first {} of each ring "
         "and thread flags at the open and at the use; counted) ring={} member={} opened_thread={} opened_live={} "
         "opened_snapshot={} opened_ring_counter={} thread={} live={} snapshot={} ring_counter={} address={:#x} "
         "asked={} kept={} who={} member_base={:#x} member_width={} offset={} past_end={} asked_by={}",
         SAY, views_quoted(ring_words(found->name)), found->member,
         views_quoted(open ? flags_words(open->state.flags) : std::string("no open seen")),
         views_quoted(number(open ? open->state.live : std::nullopt)),
         views_quoted(number(open ? open->state.snapshot : std::nullopt)),
         views_quoted(counter_words(open ? std::optional<uint64_t>(open->counter) : std::nullopt)),
         views_quoted(flags_words(s.flags)), views_quoted(number(s.live)), views_quoted(number(s.snapshot)),
         views_quoted(counter_words(now)), address, asked, kept, views_quoted(who), start, len, address - start,
         address + asked > start + len, views_quoted(rings_chain_words(chain)));
}

void rings_report() {
    std::string opens;
    {
        std::lock_guard g(g_opens_lock);
        bool first = true;
        for (const auto& [k, n] : g_opens) {
            const auto& [name, flags, same] = k;
            if (!first) opens += ", ";
            first = false;
            opens += std::format("{} {}{} {}", ring_words(name), flags_words(of_key(flags)),
                                 same ? " live == snapshot" : "", n);
        }
    }
    std::string uses;
    {
        std::lock_guard g(g_uses_lock);
        bool first = true;
        for (const auto& [k, n] : g_uses) {
            const auto& [name, opened, used, title] = k;
            if (!first) uses += ", ";
            first = false;
            uses += std::format("{} opened {} used {}{} {}", ring_words(name),
                                opened == -2 ? std::string("(no open seen)") : flags_words(of_key(opened)),
                                flags_words(of_key(used)), title ? "" : " (nearest frame not the title's)", n);
        }
    }
    logf(Level::Debug, TARGET,
         "  buffer objects, the watched rings since the start: write locks opened by (ring, thread flags, live == "
         "snapshot): {}; lists' first uses of a member under its open write lock by (ring, thread flags at the open, "
         "at the use, said when the nearest frame at the use is not the title's): {}",
         opens.empty() ? std::string("none") : opens, uses.empty() ? std::string("none") : uses);
}

}  // namespace vicious::gpu::resource

#endif  // VICIOUS_DIAGNOSTICS
