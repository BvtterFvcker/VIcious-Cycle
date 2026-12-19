// Diagnostics: the view slots a material's texture-index table names, by
// what the title's record of each slot names when the title hands the
// table to the card.
//
// A program that takes a texture's slot number from data samples whatever
// that slot shows: neither the console's code nor its translation tests
// the slot (the resolve programs read the hit geometry's material table).
// The title's one pool
// serves texture, buffer and constant views, so a table that names a slot
// after its view was freed names, once the pool has handed the slot out
// again, a view of any kind.
//
// The title names a table for the card at two places: a draw's bind
// (`gbuf_material_bind_instances_q`) and a ray-tracing hit record
// (`sub_144EE0570`, the record's +64). At each, every slot of the table is
// counted by what its record names then (`tableslots_table`), and a table
// entry whose slot names no texture is said once, then kept with the frames
// it was seen in (`tableslots_line`).
#ifdef VICIOUS_DIAGNOSTICS

#include <algorithm>
#include <array>
#include <mutex>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "bridge/gpudescriptor.h"
#include "gpu/descriptor/descriptor.h"
#include "gpu/mirror/shared.h"

namespace vicious::gpu::descriptor {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::tableslots";

constexpr const char* PLACES[2] = {"a draw's bind", "a hit record"};

constexpr size_t TEXTURE = 0;
constexpr size_t NULL_TEXTURE = 1;
constexpr size_t UNORDERED = 2;
constexpr size_t BUFFER_KIND = 3;
constexpr size_t CONSTANT_KIND = 4;
constexpr size_t WAITING = 5;
constexpr size_t ENDED = 6;
constexpr size_t EMPTY = 7;
constexpr size_t OTHER_WORD = 8;
constexpr size_t OUTSIDE = 9;
constexpr size_t KIND_COUNT = 10;
constexpr const char* KINDS[KIND_COUNT] = {
    "a texture view",
    "a null texture view of the title's",
    "an unordered-access view of a texture",
    "a buffer view",
    "a constant view",
    "a freed slot held back from the pool",
    "a record whose view has ended",
    "no record, first word 0",
    "no record, another first word",
    "no slot of the view heap",
};

// Since the last line, by place: tables looked at, then their entries by
// kind.
std::atomic<uint64_t> g_tables[2];
std::atomic<uint64_t> g_entries[2][KIND_COUNT];

// A table entry whose slot named no texture: the place, the table, the
// entry, the slot and the kind.
using SlotKey = std::tuple<uint8_t, size_t, uint16_t, uint32_t, uint8_t>;

struct SlotKeyHash {
    size_t operator()(const SlotKey& k) const {
        uint64_t h = std::get<1>(k) * 0x9E3779B97F4A7C15ull;
        h ^= (uint64_t(std::get<0>(k)) << 56) ^ (uint64_t(std::get<2>(k)) << 40) ^ (uint64_t(std::get<3>(k)) << 8) ^
             std::get<4>(k);
        return size_t(h * 0xff51afd7ed558ccdull);
    }
};

struct Seen {
    // The frames of the first and the last sight, and the sights.
    uint64_t frames[2] = {};
    uint64_t times = 0;
    size_t material = 0;
};

// The entries kept at most; past it they are only counted.
constexpr size_t KEPT = 1 << 16;
// The lines said of each kind at an entry's first sight.
constexpr uint64_t SAID = 80;

std::mutex g_seen_lock;
std::unordered_map<SlotKey, Seen, SlotKeyHash> g_seen;
std::atomic<uint64_t> g_said_of[KIND_COUNT];
std::atomic<uint64_t> g_not_kept{0};

// What the record at `handle` names, and the words to say of it.
std::pair<size_t, std::string> kind_of(uint64_t handle) {
    constexpr uint32_t BUFFER_DIMENSION = 1;
    Named named = descriptor_named(handle);
    switch (named.kind) {
        case Named::Outside:
            return {OUTSIDE, {}};
        case Named::None:
            if (slotfree_waits(handle)) return {WAITING, {}};
            if (named.word == 0) return {EMPTY, {}};
            return {OTHER_WORD, std::format("{:#x}", named.word)};
        case Named::Ended:
            return {ENDED, {}};
        case Named::Shows:
            break;
    }
    const View& view = named.view;
    size_t kind = OTHER_WORD;
    switch (view.kind) {
        case ViewKind::Constant:
            kind = CONSTANT_KIND;
            break;
        case ViewKind::Shader:
            if (view.is_buffer() || (view.has_desc() && view.words[1] == BUFFER_DIMENSION)) {
                kind = BUFFER_KIND;
            } else if (view.a == 0) {
                kind = NULL_TEXTURE;
            } else {
                kind = TEXTURE;
            }
            break;
        case ViewKind::Unordered:
            kind = view.is_buffer() || (view.has_desc() && view.words[1] == BUFFER_DIMENSION) ? BUFFER_KIND : UNORDERED;
            break;
        case ViewKind::Placed:
            if (view.placed_resource()[0] == BUFFER_DIMENSION) {
                kind = BUFFER_KIND;
            } else if (view.placed_unordered()) {
                kind = UNORDERED;
            } else {
                kind = TEXTURE;
            }
            break;
        default:
            kind = OTHER_WORD;
            break;
    }
    std::string what = kind == TEXTURE || kind == NULL_TEXTURE ? std::string() : view_debug(view);
    return {kind, std::move(what)};
}

}  // namespace

// The title named the table at `table` of `material` for the card at
// `place`: its entries are the slots `slots`, numbered from the record at
// `base` in steps of the view heap's.
void tableslots_table(size_t place, size_t material, size_t table, uint64_t base, const uint32_t* slots, size_t n) {
    constexpr uint64_t STEP = 32;
    if (place >= 2) return;
    g_tables[place].fetch_add(1, std::memory_order_relaxed);
    for (size_t entry = 0; entry < n; ++entry) {
        uint32_t slot = slots[entry];
        uint64_t handle = base + uint64_t(slot) * STEP;
        auto [kind, what] = kind_of(handle);
        g_entries[place][kind].fetch_add(1, std::memory_order_relaxed);
        if (kind == TEXTURE || kind == NULL_TEXTURE) continue;
        uint64_t frame = mirror::frame_current();
        bool first = false;
        {
            std::lock_guard g(g_seen_lock);
            SlotKey key{uint8_t(place), table, uint16_t(entry), slot, uint8_t(kind)};
            auto it = g_seen.find(key);
            if (it != g_seen.end()) {
                it->second.frames[1] = frame;
                it->second.times += 1;
            } else if (g_seen.size() < KEPT) {
                Seen s;
                s.frames[0] = s.frames[1] = frame;
                s.times = 1;
                s.material = material;
                g_seen.emplace(key, s);
                first = true;
            } else {
                g_not_kept.fetch_add(1, std::memory_order_relaxed);
            }
        }
        if (first && g_said_of[kind].fetch_add(1, std::memory_order_relaxed) < SAID) {
            logf(Level::Debug, TARGET,
                 "material tables: at {} the table at {:#x} of material {:#x} names, in entry {} of {}, slot {}: "
                 "{}{}{} (frame {})",
                 PLACES[place], table, material, entry, n, slot, KINDS[kind], what.empty() ? "" : ", ", what, frame);
        }
    }
}

// The report's line: per frame and place, the tables looked at and their
// entries by kind; then the entries that named no texture since the
// start, by kind, with those seen over the most frames.
void tableslots_line(double frames) {
    for (size_t place = 0; place < 2; ++place) {
        uint64_t tables = g_tables[place].exchange(0, std::memory_order_relaxed);
        uint64_t entries[KIND_COUNT];
        for (size_t k = 0; k < KIND_COUNT; ++k) entries[k] = g_entries[place][k].exchange(0, std::memory_order_relaxed);
        if (tables == 0) continue;
        std::string by;
        for (size_t k = 0; k < KIND_COUNT; ++k) {
            if (entries[k] == 0 || k == TEXTURE) continue;
            if (!by.empty()) by += ", ";
            by += std::format("{:.2f} {}", double(entries[k]) / frames, KINDS[k]);
        }
        logf(Level::Debug, TARGET,
             "  material tables at {}, per frame: {:.1f} tables, {:.1f} entries that name a texture view; others: {}",
             PLACES[place], double(tables) / frames, double(entries[TEXTURE]) / frames, by.empty() ? "none" : by);
    }
    std::lock_guard g(g_seen_lock);
    if (g_seen.empty()) return;
    uint64_t now = mirror::frame_current();
    uint64_t count[KIND_COUNT][2] = {};
    for (const auto& [key, s] : g_seen) {
        size_t k = std::get<4>(key);
        count[k][0] += 1;
        // Seen in the last 600 frames.
        count[k][1] += (now > s.frames[1] ? now - s.frames[1] : 0) < 600 ? 1 : 0;
    }
    std::string by;
    for (size_t k = 0; k < KIND_COUNT; ++k) {
        if (count[k][0] == 0) continue;
        if (!by.empty()) by += ", ";
        by += std::format("{} of {} ({} seen in the last 600 frames)", count[k][0], KINDS[k], count[k][1]);
    }
    std::vector<std::pair<const SlotKey*, const Seen*>> long_seen;
    for (const auto& [key, s] : g_seen) {
        size_t k = std::get<4>(key);
        if (k == BUFFER_KIND || k == CONSTANT_KIND || k == UNORDERED || k == WAITING || k == ENDED)
            long_seen.emplace_back(&key, &s);
    }
    std::sort(long_seen.begin(), long_seen.end(), [](const auto& a, const auto& b) {
        uint64_t sa = a.second->frames[1] - a.second->frames[0];
        uint64_t sb = b.second->frames[1] - b.second->frames[0];
        if (sa != sb) return sa > sb;
        return *a.first < *b.first;
    });
    std::string most;
    for (size_t i = 0; i < long_seen.size() && i < 8; ++i) {
        const SlotKey& k = *long_seen[i].first;
        const Seen& s = *long_seen[i].second;
        if (!most.empty()) most += "; ";
        most += std::format("at {} table {:#x} of material {:#x} entry {} slot {}, {}: frames {} to {}, {} times",
                            PLACES[std::get<0>(k)], std::get<1>(k), s.material, std::get<2>(k), std::get<3>(k),
                            KINDS[std::get<4>(k)], s.frames[0], s.frames[1], s.times);
    }
    logf(Level::Debug, TARGET,
         "  material tables: entries that named no texture since the start: {}; {} more not kept; of a view of another "
         "kind, a held-back or an ended one, the 8 seen over the most frames: {}",
         by, g_not_kept.load(std::memory_order_relaxed), most.empty() ? "none" : most);
}

}  // namespace vicious::gpu::descriptor

extern "C" {

void vicious_gpu_tableslots_table(size_t place, size_t material, size_t table, uint64_t base, const uint32_t* slots,
                                  size_t n) {
    vicious::gpu::descriptor::tableslots_table(place, material, table, base, slots, n);
}

void vicious_gpu_tableslots_line(double frames) { vicious::gpu::descriptor::tableslots_line(frames); }

}  // extern "C"

#endif  // VICIOUS_DIAGNOSTICS
