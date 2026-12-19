// Diagnostics: who in the title writes the GPU memory we track, and who
// binds root views, by call chain, to find the engine code that knows what
// it writes and how big its buffers are (hooks there could replace finding
// out after the fact: guards, write watching, snapshots and compares).
//
// A guard fault (watch.cpp) is the first write to a guarded block of view
// memory since it was copied: its chain is unwound from the faulting
// context. Memory the kernel write-watches takes no fault, so its writers
// are unknown; with VICIOUS_WRITERS=1 (writers_observing) its blocks are
// made read-only too after each refresh, only to take that fault and name
// the writer (watch_observe). Chains are kept per reservation (regions.cpp),
// and each is logged at least once. A fault names the byte written exactly
// (the fault's address), so each chain's faults are counted by the creation
// holding that byte (the buffer objects' record of creations, either heap),
// with the buffer object there and what the title's events say of the byte
// at the fault (inside an open write lock, final, ended by a write of ours,
// outside any lock, or memory whose locks are not followed); and, since
// only a block's first write faults, how many faults fell in blocks other
// creations meet too (their later writers go unseen until a refresh marks
// the block again). A chain whose nearest frame in the title's image or the
// layer's module is the layer's is marked: a write of the layer's that
// tells the write watch nothing.
// A root view is bound by the title calling the command list: its chain is
// the title's frames above our method, taken with VICIOUS_WRITERS=1 only (a
// stack walk at each of some thousands of binds a frame, on the recording
// threads).
// Addresses are raw; the log's "image mapped base=..." lines turn them into
// offsets in the title's image.
#include "gpu/mirror/shadow.h"

// The writers module is a diagnostics build's only (writers.cpp).
#ifdef VICIOUS_DIAGNOSTICS

#include <map>
#include <set>

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::writers";

struct Seen {
    uint64_t count = 0, lowest = 0, highest = 0;
    void note(uint64_t address) {
        if (count == 0) lowest = highest = address;
        count++;
        lowest = std::min(lowest, address);
        highest = std::max(highest, address);
    }
};

// What the written byte was in at a fault, as the title's events say.
constexpr size_t ATS = 5;
constexpr size_t AT_OPEN = 0, AT_FINAL = 1, AT_OURS = 2, AT_OUTSIDE = 3, AT_UNTRACKED = 4;
constexpr const char* AT_WORDS[ATS] = {
    "inside an open write lock",
    "in a final range",
    "in bytes a write of ours ended",
    "outside any open lock",
    "where locks are not followed",
};

// The block watch_observe marks read-only.
constexpr size_t BLOCK = 64 * 1024;

// A creation as the buffer objects' record names it; ordered by every field.
struct Desc {
    vicious_gpu_seen_desc d{};
    // Everything but the start and size.
    auto kind() const {
        return std::make_tuple(d.borrowed, d.verdict_kind, d.verdict_arg, d.flags_read, d.bind, d.mem, d.ring,
                               std::to_array(d.chain));
    }
    bool operator<(const Desc& o) const {
        auto a = std::make_tuple(d.start, d.len, d.borrowed, d.verdict_kind, d.verdict_arg, d.flags_read, d.bind,
                                 d.mem, d.ring, std::to_array(d.chain));
        auto b = std::make_tuple(o.d.start, o.d.len, o.d.borrowed, o.d.verdict_kind, o.d.verdict_arg, o.d.flags_read,
                                 o.d.bind, o.d.mem, o.d.ring, std::to_array(o.d.chain));
        return a < b;
    }
};
using Kind = decltype(std::declval<Desc>().kind());

// The buffer object at the last fault: none, one in the class, one that left
// it (with why).
struct ObjectState {
    int8_t state = 0;  // 0 none, 1 in the class, 2 left it
    std::string_view why;
};

// The faults of one chain into one creation (or into none).
struct Hit {
    uint64_t count = 0, lowest = 0, highest = 0;
    uint64_t at[ATS] = {};
    // Of them, into a 64 KiB block that another creation meets too.
    uint64_t shared = 0;
    ObjectState object;
};

// The faults of one chain into one reservation.
struct Writes {
    Seen seen;
    uint64_t at[ATS] = {};
    // Faults into a 64 KiB block that another creation meets too.
    uint64_t shared = 0;
    // By the innermost creation holding the written address (none: in none).
    std::map<std::optional<Desc>, Hit> hits;
};

using Chain = std::array<uint64_t, WRITERS_DEPTH>;
using FaultKey = std::pair<Chain, size_t>;

// By chain and the base of the reservation written (0: in none).
std::mutex faults_lock;
std::map<FaultKey, Writes> faults_;
// The chains a report has shown.
std::mutex shown_lock;
std::set<FaultKey> shown_;

using ViewKey = std::pair<Chain, uint8_t>;
std::mutex views_lock;
std::map<ViewKey, Seen> views_;
// Those of them the engine's setters gave no size for (root view sizes).
std::mutex sizeless_lock;
std::optional<std::map<ViewKey, Seen>> sizeless_;

size_t ours() {
    static const size_t o = size_t(GetModuleHandleW(nullptr));
    return o;
}

// The layer's frame that made a write, if the chain's nearest frame in the
// title's image or the layer's module is the layer's (frames in other
// modules, such as the runtime's copy routines, are passed over): its
// offset in the layer's module.
std::optional<uint64_t> layers_frame(const Chain& chain) {
    uint64_t o = ours();
    for (uint64_t f : chain) {
        if (f == 0) break;
        if (writers_module_of(size_t(f)) == o) return f - o;
        if (vicious_gpu_rings_in_title(f) != 0) return std::nullopt;
    }
    return std::nullopt;
}

// Counts by what the written byte was in, as the lines print them.
std::string at_words(const uint64_t (&at)[ATS]) {
    std::string out;
    for (size_t i = 0; i < ATS; i++) {
        if (at[i] == 0) continue;
        if (!out.empty()) out += ", ";
        out += std::format("{} {}", AT_WORDS[i], at[i]);
    }
    return out.empty() ? "none" : out;
}

// A buffer object's state at the last fault, as the lines print it.
std::string object_words(const ObjectState& o) {
    if (o.state == 0) return {};
    if (o.state == 1) return " (a buffer object in the class)";
    return std::format(" (a buffer object that left the class: {})", o.why);
}

std::string desc_words(const vicious_gpu_seen_desc& d, bool kind_only) {
    return sink_to_string([&](vicious_gpu_text_sink sink, void* ctx) {
        vicious_gpu_seen_words(&d, kind_only ? 1 : 0, sink, ctx);
    });
}

}  // namespace

bool writers_observing() {
    static const bool on = env("VICIOUS_WRITERS") == "1";
    return on;
}

size_t writers_module_of(size_t address) {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(address), &module);
    return size_t(module);
}

void writers_title_chain(uint64_t out[WRITERS_DEPTH], size_t frames_asked) {
    void* frames[64] = {};
    size_t want = std::min<size_t>(frames_asked, 64);
    USHORT n = RtlCaptureStackBackTrace(1, ULONG(want), frames, nullptr);
    size_t o = ours();
    size_t k = 0;
    for (size_t i = 0; i < WRITERS_DEPTH; i++) out[i] = 0;
    for (USHORT i = 0; i < n && k < WRITERS_DEPTH; i++) {
        if (writers_module_of(size_t(frames[i])) == o) continue;
        out[k++] = uint64_t(frames[i]);
    }
}

std::string writers_chain_text(const uint64_t chain[WRITERS_DEPTH]) {
    std::string out;
    for (size_t i = 0; i < WRITERS_DEPTH && chain[i] != 0; i++) {
        if (i) out += " < ";
        out += std::format("{:#x}", chain[i]);
    }
    return out;
}

void writers_fault(const CONTEXT* context, size_t at) {
    Chain chain{};
    // The system's context of the faulting thread, copied before use.
    CONTEXT ctx = *context;
    for (auto& slot : chain) {
        DWORD64 pc = ctx.Rip;
        if (pc == 0) break;
        slot = pc;
        DWORD64 base = 0;
        // Plain lookups and an unwind of a copied context; the stack it
        // reads is the faulting thread's own, which is live.
        PRUNTIME_FUNCTION entry = RtlLookupFunctionEntry(pc, &base, nullptr);
        if (!entry) {
            // A leaf: its return address is on top of the stack.
            ctx.Rip = *reinterpret_cast<const DWORD64*>(ctx.Rsp);
            ctx.Rsp += 8;
        } else {
            PVOID data = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, pc, entry, &ctx, &data, &frame, nullptr);
        }
    }
    // What the written byte is in now: the creation holding it, the buffer
    // object there, whether a write lock is open over it. Each lock is taken
    // alone (the guards' is not held: watch.cpp's handler lets it go first),
    // as the hooks take them.
    std::optional<Desc> desc;
    {
        Desc d;
        if (vicious_gpu_seen_holding(at, &d.d)) desc = d;
    }
    int32_t in_class = 0, lock_open = 0;
    const uint8_t* left = nullptr;
    size_t left_len = 0;
    bool has_object = vicious_gpu_object_state(at, &in_class, &lock_open, &left, &left_len) != 0;
    // An object in the class counts its own write locks; one that left it is
    // a mirrored buffer again, whose locks only the write-combined heap's
    // hooks follow (wcheap_states).
    size_t cls;
    if (has_object && in_class && lock_open) {
        cls = AT_OPEN;
    } else if (has_object && in_class) {
        cls = AT_OUTSIDE;
    } else if (regions_in_wc_heap(at, 1)) {
        std::pair<size_t, size_t> r{at, at + 1};
        auto states = wcheap_states(&r, 1);
        if (states.empty()) cls = AT_OUTSIDE;
        else if (states[0][1] > 0) cls = AT_OPEN;
        else if (states[0][0] > 0) cls = AT_FINAL;
        else if (states[0][2] > 0) cls = AT_OURS;
        else cls = AT_OUTSIDE;
    } else {
        cls = AT_UNTRACKED;
    }
    size_t block = at & ~(BLOCK - 1);
    bool shared = vicious_gpu_seen_meeting(block, block + BLOCK) > 1;
    ObjectState state;
    if (has_object) {
        state.state = left ? 2 : 1;
        if (left) state.why = std::string_view(reinterpret_cast<const char*>(left), left_len);
    }
    FaultKey key{chain, regions_base_of(at)};
    std::lock_guard g(faults_lock);
    Writes& w = faults_[key];
    w.seen.note(at);
    w.at[cls]++;
    w.shared += shared ? 1 : 0;
    auto [it, fresh] = w.hits.try_emplace(desc);
    Hit& hit = it->second;
    if (fresh) hit.lowest = hit.highest = at;
    hit.count++;
    hit.lowest = std::min<uint64_t>(hit.lowest, at);
    hit.highest = std::max<uint64_t>(hit.highest, at);
    hit.at[cls]++;
    hit.shared += shared ? 1 : 0;
    hit.object = state;
}

void writers_view(bool compute, uint32_t slot, uint64_t address, bool sizeless) {
    if (!writers_observing()) return;
    Chain chain{};
    writers_title_chain(chain.data(), 16);
    ViewKey key{chain, uint8_t(uint8_t(slot) | (compute ? 0x80 : 0))};
    {
        std::lock_guard g(views_lock);
        views_[key].note(address);
    }
    if (sizeless) {
        std::lock_guard g(sizeless_lock);
        if (!sizeless_) sizeless_.emplace();
        (*sizeless_)[key].note(address);
    }
}

void writers_report() {
    std::map<FaultKey, Writes> taken;
    {
        std::lock_guard g(faults_lock);
        taken.swap(faults_);
    }
    uint64_t total = 0;
    for (auto& [k, w] : taken) total += w.seen.count;
    std::vector<std::pair<FaultKey, Writes*>> faults;
    for (auto& [k, w] : taken) faults.emplace_back(k, &w);
    std::stable_sort(faults.begin(), faults.end(),
                     [](const auto& a, const auto& b) { return a.second->seen.count > b.second->seen.count; });
    uint64_t layers = 0;
    for (auto& [k, w] : faults)
        if (layers_frame(k.first)) layers += w->seen.count;
    logf(Level::Debug, TARGET,
         "  writers: {} guard faults in {} chains ({} of them by chains whose writing frame is the layer's); the most "
         "frequent follow, each with what the written bytes were in at the fault and the creations they lie in (each "
         "fault's own address; only the first write to a 64 KiB block after a refresh marked it faults)",
         total, faults.size(), layers);
    {
        std::lock_guard g(shown_lock);
        for (size_t i = 0; i < faults.size(); i++) {
            const auto& [key, w] = faults[i];
            bool fresh = shown_.insert(key).second;
            if (!(i < 25 || fresh)) continue;
            const Seen& s = w->seen;
            std::vector<std::pair<const std::optional<Desc>*, const Hit*>> hits;
            for (auto& [d, h] : w->hits) hits.emplace_back(&d, &h);
            std::stable_sort(hits.begin(), hits.end(),
                             [](const auto& a, const auto& b) { return a.second->count > b.second->count; });
            std::string named;
            for (size_t j = 0; j < hits.size() && j < 3; j++) {
                if (j) named += "; ";
                const auto& [d, h] = hits[j];
                if (*d) named += std::format("{}x {}{}", h->count, desc_words((**d).d, false), object_words(h->object));
                else named += std::format("{}x in no creation seen, at {:#x}..={:#x}", h->count, h->lowest, h->highest);
            }
            size_t creations = 0;
            bool in_none = false;
            for (auto& [d, h] : w->hits) {
                if (d) creations++;
                else in_none = true;
            }
            auto lf = layers_frame(key.first);
            logf(Level::Debug, TARGET,
                 "  writer {}x in {:#x} at {:#x}..={:#x}: {}{}; at the fault: {}; {} in 64 KiB blocks other creations "
                 "meet too; written in {} creations{}: {}{}",
                 s.count, key.second, s.lowest, s.highest, writers_chain_text(key.first.data()),
                 lf ? std::format(" (the layer's write, at vicious.exe+{:#x})", *lf) : std::string(), at_words(w->at),
                 w->shared, creations, in_none ? " and in none" : "", named,
                 hits.size() > 3 ? std::format("; and {} more", hits.size() - 3) : std::string());
        }
    }
    // By what was written: every kind of creation (all but start and size)
    // and the bytes in none, per reservation.
    struct Group {
        uint64_t faults = 0;
        std::set<size_t> creations;
        std::set<Chain> chains;
        uint64_t layers = 0;
        uint64_t at[ATS] = {};
        uint64_t shared = 0;
        size_t len_lo = SIZE_MAX, len_hi = 0;
        uint64_t span_lo = UINT64_MAX, span_hi = 0;
        std::map<std::string_view, uint64_t> left;
        uint64_t in_class = 0;
        std::optional<Desc> sample;
    };
    std::map<std::pair<size_t, std::optional<Kind>>, Group> groups;
    for (auto& [key, w] : faults) {
        bool layer = layers_frame(key.first).has_value();
        for (auto& [d, h] : w->hits) {
            std::optional<Kind> kind;
            if (d) kind = d->kind();
            Group& g = groups[{key.second, kind}];
            if (d && !g.sample) g.sample = d;
            g.faults += h.count;
            g.chains.insert(key.first);
            g.layers += layer ? h.count : 0;
            for (size_t i = 0; i < ATS; i++) g.at[i] += h.at[i];
            if (d) {
                g.creations.insert(d->d.start);
                g.len_lo = std::min(g.len_lo, d->d.len);
                g.len_hi = std::max(g.len_hi, d->d.len);
            }
            g.span_lo = std::min(g.span_lo, h.lowest);
            g.span_hi = std::max(g.span_hi, h.highest);
            g.shared += h.shared;
            if (h.object.state == 2) g.left[h.object.why] += h.count;
            else if (h.object.state == 1) g.in_class += h.count;
        }
    }
    std::vector<std::pair<const std::pair<size_t, std::optional<Kind>>*, const Group*>> sorted;
    for (auto& [k, g] : groups) sorted.emplace_back(&k, &g);
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const auto& a, const auto& b) { return a.second->faults > b.second->faults; });
    logf(Level::Debug, TARGET,
         "  writers by what they wrote: {} kinds of creation (alike but for start and size) and memory in none, by "
         "reservation; each with its faults, creations, writer chains, what the bytes were in at the fault",
         sorted.size());
    for (auto& [k, g] : sorted) {
        uint64_t left_all = 0;
        for (auto& [w, n] : g->left) left_all += n;
        std::string objects;
        if (g->in_class + left_all != 0) {
            std::string left;
            for (auto& [w, n] : g->left) {
                if (!left.empty()) left += ", ";
                left += std::format("{} in one that left it by {}", n, w);
            }
            objects = std::format("; buffer objects: {} faults in one in the class{}{}", g->in_class,
                                  left.empty() ? "" : ", ", left);
        }
        std::string what;
        if (k->second && g->sample) {
            what = std::format("{} creations of {}, {}", g->creations.size(),
                               g->len_lo == g->len_hi ? std::format("{} B", g->len_lo)
                                                      : std::format("{} to {} B", g->len_lo, g->len_hi),
                               desc_words(g->sample->d, true));
        } else {
            what = "in no creation seen";
        }
        logf(Level::Debug, TARGET,
             "  written in {:#x}: {}x at {:#x}..={:#x}, by {} chains ({} faults by the layer's writes); at the fault: "
             "{}; {} in 64 KiB blocks other creations meet too{}; {}",
             k->first, g->faults, g->span_lo, g->span_hi, g->chains.size(), g->layers, at_words(g->at), g->shared,
             objects, what);
    }
    if (!writers_observing()) return;
    std::map<ViewKey, Seen> views;
    {
        std::lock_guard g(views_lock);
        views.swap(views_);
    }
    auto binders = [](const char* head, const char* line, std::map<ViewKey, Seen>& map) {
        uint64_t total = 0;
        for (auto& [k, s] : map) total += s.count;
        std::vector<std::pair<const ViewKey*, const Seen*>> sorted;
        for (auto& [k, s] : map) sorted.emplace_back(&k, &s);
        std::stable_sort(sorted.begin(), sorted.end(),
                         [](const auto& a, const auto& b) { return a.second->count > b.second->count; });
        logf(Level::Debug, TARGET, "  {}: {} binds in {} chains; the most frequent follow", head, total, sorted.size());
        for (size_t i = 0; i < sorted.size() && i < 25; i++) {
            const auto& [k, s] = sorted[i];
            const char* kind = (k->second & 0x80) ? "compute" : "graphics";
            logf(Level::Debug, TARGET, "  {} {}x {} slot {} at {:#x}..={:#x}: {}", line, s->count, kind,
                 k->second & 0x7f, s->lowest, s->highest, writers_chain_text(k->first.data()));
        }
    };
    binders("root view binders", "binder", views);
    // With the hooks in only: the binds they do not cover.
    std::optional<std::map<ViewKey, Seen>> sizeless;
    {
        std::lock_guard g(sizeless_lock);
        sizeless.swap(sizeless_);
    }
    if (!sizeless) return;
    binders("root view binders without an engine size", "sizeless binder", *sizeless);
}

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

void vicious_gpu_writers_title_chain(uint64_t* out, size_t frames) { writers_title_chain(out, frames); }

void vicious_gpu_writers_chain_text(const uint64_t* chain, vicious_gpu_text_sink sink, void* ctx) {
    std::string text = writers_chain_text(chain);
    sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

}  // extern "C"

#endif  // VICIOUS_DIAGNOSTICS
