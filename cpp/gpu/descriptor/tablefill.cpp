// Descriptor tables as the title describes them: what a table bound by
// address holds, told where the title makes it.
//
// The title's unit is the fill. A flush that needs a table allocates it in
// the context's transient page, fills it whole in one call
// (`descriptor_table_fill`, `cctx_descriptor_table_fill_impl`: the table's
// address and its layout) and binds it in the same call, on the same
// thread. Nothing writes the table after the fill, and a table bound again
// with no fill is the same table: the title forgets its cached tables at
// every list begin and kick.
// The front end detours both fill functions; after the
// title's own fill each leaves a note for its thread (`tablefill_filled`),
// which the bind call of that very address takes (`tablefill_noted`).
//
// The persistent tables of the title's global blocks are bound by address
// with no fill before the bind. Each is a table object made once at the
// title's init with its address and its layout (the same layout type), and
// the objects stand in one array of the title's, read here once the title
// has made them (`persistent`). Their entries are written only through
// the device's `CopyDescriptorsSimple` (`descriptor_copy_simple`), which
// tells each write here (`tablefill_written`): a table's count of writes is
// what a list built from it stands under.
//
// A bind call's address is so described in one of two ways or not at all
// (`Described`); the lists made from a description are the draw state's
// (`State::table_lists`), which drops a draw that reads a table nothing
// described: there is no derivation from title memory to fall back on.
#include <algorithm>
#include <array>
#include <mutex>
#include <vector>

#include "bridge/gpudescriptor.h"
#include "gpu/descriptor/descriptor.h"

namespace vicious::gpu::descriptor {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::tablefill";

// The thread's last fill no bind has taken: the table's address and its
// layout (0: none).
thread_local uint64_t t_note_table = 0;
thread_local uint64_t t_note_layout = 0;

// The front end's place of the title's array of persistent table objects
// (`tablefill_persistent_tables`): the array's address, its count, the
// address of the byte that says they are made, and in an object the offsets
// of the layout pointer and of the table's address.
std::atomic<size_t> g_objects[5];

// One persistent table.
struct PersistentTable {
    uint64_t start = 0;
    uint64_t end = 0;
    uint32_t index = 0;
};

// The persistent tables, by address, and by its index in the title's array
// each one's layout (0: no table there) and count of writes.
struct Persistent {
    std::vector<PersistentTable> tables;
    std::vector<uint64_t> layouts;
    std::unique_ptr<std::atomic<uint64_t>[]> writes;
    // The first table's start and the last one's end.
    uint64_t low = 0;
    uint64_t high = 0;

    // The index of the table that begins at `table`.
    std::optional<uint32_t> at(uint64_t table) const {
        auto it = std::partition_point(tables.begin(), tables.end(),
                                       [&](const PersistentTable& t) { return t.start < table; });
        if (it == tables.end() || it->start != table) return std::nullopt;
        return it->index;
    }
};

std::atomic<const Persistent*> g_persistent{nullptr};
std::mutex g_persistent_lock;

template <typename T>
T read_at(uint64_t at) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(uintptr_t(at)), sizeof v);
    return v;
}

// The persistent tables, read from the title's array once the title has
// made its objects; none before (or without the front end's place of it).
const Persistent* persistent() {
    if (const Persistent* p = g_persistent.load(std::memory_order_acquire)) return p;
    size_t array = g_objects[0].load(std::memory_order_relaxed);
    size_t count = g_objects[1].load(std::memory_order_relaxed);
    size_t made = g_objects[2].load(std::memory_order_relaxed);
    size_t layout_at = g_objects[3].load(std::memory_order_relaxed);
    size_t table_at = g_objects[4].load(std::memory_order_relaxed);
    // A byte of the title's image, which the front end placed.
    if (array == 0 || count == 0 || made == 0 || *reinterpret_cast<const volatile uint8_t*>(made) == 0) return nullptr;
    std::lock_guard g(g_persistent_lock);
    if (const Persistent* p = g_persistent.load(std::memory_order_acquire)) return p;
    auto* p = new Persistent();
    p->tables.reserve(count);
    p->layouts.assign(count, 0);
    for (size_t i = 0; i < count; ++i) {
        // The title's array of `count` pointers, in its image.
        size_t object = *reinterpret_cast<const volatile size_t*>(array + 8 * i);
        if (object == 0) continue;
        // A table object the title made, which lives until its shutdown.
        uint64_t layout = read_at<uint64_t>(object + layout_at) & ~uint64_t(3);
        uint64_t start = read_at<uint64_t>(object + table_at);
        if (layout == 0 || start == 0) continue;
        // The object's layout, title data.
        uint64_t slots = read_at<uint16_t>(layout + 8);
        p->layouts[i] = layout;
        p->tables.push_back(PersistentTable{start, start + 32 * slots, uint32_t(i)});
    }
    std::stable_sort(p->tables.begin(), p->tables.end(),
                     [](const PersistentTable& a, const PersistentTable& b) { return a.start < b.start; });
    p->low = p->tables.empty() ? 0 : p->tables.front().start;
    for (const auto& t : p->tables) p->high = std::max(p->high, t.end);
    p->writes = std::make_unique<std::atomic<uint64_t>[]>(count);
    for (size_t i = 0; i < count; ++i) p->writes[i].store(0, std::memory_order_relaxed);
    g_persistent.store(p, std::memory_order_release);
    logf(Level::Debug, TARGET,
         "descriptor tables: the persistent ones read from the title's table objects, {:#x} to {:#x} tables={}", p->low,
         p->high, p->tables.size());
    return p;
}

std::atomic<uint64_t> g_total[FILL_COUNTS];

// A thread's counts not yet in the total, and how many were added since
// they last went there.
struct LocalCounts {
    uint64_t counts[FILL_COUNTS] = {};
    uint32_t adds = 0;
};
thread_local LocalCounts t_local;

// A thread's counts go to the total after this many additions.
constexpr uint32_t TOGETHER = 256;

// The counts since the last call with `seen`, per frame.
std::array<double, FILL_COUNTS> since(std::mutex& lock, std::array<uint64_t, FILL_COUNTS>& seen, double frames) {
    std::lock_guard g(lock);
    std::array<double, FILL_COUNTS> out{};
    for (size_t i = 0; i < FILL_COUNTS; ++i) {
        uint64_t now = g_total[i].load(std::memory_order_relaxed);
        uint64_t n = now - seen[i];
        seen[i] = now;
        out[i] = double(n) / frames;
    }
    return out;
}

// The check's counts, for `text`.
std::string carry_check_text([[maybe_unused]] const std::array<double, FILL_COUNTS>& v) {
#ifdef VICIOUS_DIAGNOSTICS
    return std::format(
        "; check: {:.0f} carried words compared with the word a build finds, {:.3f} different, {:.3f} more a slot of "
        "an ended set of views of per-frame memory",
        v[size_t(FillCount::CarryCompared)], v[size_t(FillCount::CarryDifferent)], v[size_t(FillCount::CarrySetEnded)]);
#else
    return {};
#endif
}

// The counts as a report's text.
std::string text(const std::array<double, FILL_COUNTS>& v) {
    auto at = [&](FillCount n) { return v[size_t(n)]; };
    using N = FillCount;
    return std::format(
        "{:.0f} fills noted; lists built {:.0f} of transient tables, {:.0f} of persistent ones ({:.0f} entries, {:.0f} of "
        "them views named by their bytes' place in the heap view; {:.1f} views made of such bytes for a stage whose "
        "program takes the entry as a slot alone, {:.1f} of them for a program that takes every entry of the table "
        "so); binds of a standing list: {:.0f} with nothing owed by the entries their stage reads ({:.0f} of them with "
        "no entry of the list owed: none read), {:.0f} that made {:.0f} entries readable; {:.0f} standing lists taken "
        "again (a staged slot may have moved), {:.0f} with their entries' work owed again (bits emptied), {:.0f} with "
        "their buffer objects' entries' work owed again (a write lock on an object opened); {:.1f} lists copied "
        "forward into a bind's scratch chunk; {:.1f} draws or dispatches dropped for a table nothing described; "
        "{:.1f} fills whose layout has +10 or +12 set; {:.0f} transient lists built from the list of the fill before "
        "at their root slot, {:.0f} entries carried from it, {:.0f} of those lists in its place (no word changed); "
        "root arguments at a bind, sent and not sent as the host list had them: tables {:.0f} and {:.0f}, views "
        "{:.0f} and {:.0f}, blocks of constants {:.0f} and {:.0f}{}",
        at(N::Fills), at(N::BuiltTransient), at(N::BuiltPersistent), at(N::Entries), at(N::Bytes), at(N::ByteViews),
        at(N::ByteViewsEvery), at(N::Found), at(N::Skipped), at(N::Worked), at(N::WorkedEntries), at(N::Retaken),
        at(N::Emptied), at(N::Opened), at(N::Copied), at(N::Dropped), at(N::OddLayouts), at(N::Carries),
        at(N::Carried), at(N::CarriesInPlace), at(N::RootTables), at(N::RootTablesSame), at(N::RootViews),
        at(N::RootViewsSame), at(N::RootConstants), at(N::RootConstantsSame), carry_check_text(v));
}

}  // namespace

// The title has filled the table at `table` (its CPU address, which is the
// address its bind passes: the layer's heaps have one address for the CPU
// and the GPU) whole, as `layout` lays it out. Called by the front end's
// detour of each fill function after the function returned, on the thread
// that filled; a fill with no bind after it (a table of no slots on a
// compute flush) leaves a note the next fill replaces.
//
// The transient fill reads the shader resource views' words by the count
// at +11 and the unordered access views' by +13; the persistent tables'
// writer adds +10 and +12 to those runs. A transient layout with either
// set would be read in the wrong words by the title's own fill: counted,
// and the first said.
void tablefill_filled(uint64_t table, uint64_t layout) {
    tablefill_add(FillCount::Fills, 1);
    if (layout != 0) {
        // The layout the title's fill has just read, title data.
        uint8_t a = read_at<uint8_t>(layout + 10);
        uint8_t b = read_at<uint8_t>(layout + 12);
        if ((a | b) != 0) {
            tablefill_add(FillCount::OddLayouts, 1);
            static std::once_flag once;
            std::call_once(once, [&] {
                logf(Level::Warn, TARGET,
                     "descriptor tables: a transient table's layout has bytes +10 or +12 set, which its fill does not "
                     "read (said once; counted) layout={:#x}",
                     layout);
            });
        }
    }
    t_note_table = table;
    t_note_layout = layout;
}

// The layout of the calling thread's last fill, if it filled the table at
// `table`, which the thread binds now: the note is taken. A table with a
// note is a table just filled, whatever was bound at its address before.
std::optional<uint64_t> tablefill_noted(uint64_t table) {
    if (t_note_table != table || t_note_layout == 0) return std::nullopt;
    uint64_t layout = t_note_layout;
    t_note_table = 0;
    t_note_layout = 0;
    return layout;
}

// What describes `table`, bound with no fill of the calling thread's
// before it: the persistent table at that address, else nothing.
Described tablefill_unfilled(uint64_t table) {
    const Persistent* p = persistent();
    if (!p) return {};
    auto i = p->at(table);
    if (!i) return {};
    return Described{Described::Persistent, *i};
}

// The size in slots of the table `described` describes, with its entries
// put into `out` (each its index in the table, its class at CLASS_SHIFT),
// read from its layout now. None for no description or no layout. An entry
// at or past the table's size is left out (said once).
std::optional<uint32_t> tablefill_entries(Described described, std::vector<uint32_t>& out) {
    uint64_t layout = 0;
    bool is_persistent = false;
    switch (described.kind) {
        case Described::None:
        case Described::Bound:  // (`draw::BoundTable` has them)
            return std::nullopt;
        case Described::Transient:
            layout = described.value;
            break;
        case Described::Persistent: {
            const Persistent* p = persistent();
            if (!p || described.value >= p->layouts.size()) return std::nullopt;
            layout = p->layouts[size_t(described.value)];
            is_persistent = true;
            break;
        }
    }
    if (layout == 0) return std::nullopt;
    // A layout the title's fill or table object names, title data that lives
    // as long as the program or the object using it.
    auto byte = [&](uint64_t at) { return uint32_t(read_at<uint8_t>(layout + at)); };
    uint32_t count = read_at<uint16_t>(layout + 8);
    // The runs as the title's code that fills such a table reads them.
    std::array<std::pair<uint32_t, uint32_t>, 3> runs =
        is_persistent ? std::array<std::pair<uint32_t, uint32_t>, 3>{{{TABLE_SRV, byte(10) + byte(11)},
                                                                       {TABLE_UAV, byte(12) + byte(13)},
                                                                       {TABLE_CBV, byte(15)}}}
                      : std::array<std::pair<uint32_t, uint32_t>, 3>{
                            {{TABLE_SRV, byte(11)}, {TABLE_UAV, byte(13)}, {TABLE_CBV, byte(15)}}};
    uint64_t at = layout + 24;
    out.reserve(out.size() + runs[0].second + runs[1].second + runs[2].second);
    for (auto [entry_class, n] : runs) {
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t word = read_at<uint32_t>(at);
            at += 4;
            uint32_t k = word >> 16 & 0x3FF;
            if (k >= count) {
                static std::once_flag once;
                std::call_once(once, [&] {
                    logf(Level::Warn, TARGET,
                         "descriptor tables: a layout names an entry past the table's size; left out (said once) "
                         "layout={:#x} k={} count={}",
                         layout, k, count);
                });
                continue;
            }
            out.push_back(k | entry_class << TABLE_CLASS_SHIFT);
        }
    }
    return count;
}

// Where the title keeps its persistent tables: `count` pointers from
// `array` to table objects, each with its layout pointer at `layout_at`
// (the low two bits the table's root index) and its table's address at
// `table_at`; an object is null for a block that has no layout. The title
// makes them all in one call at its init and then sets the byte at `made`:
// the array is read once that byte is set. Called by the front end before
// the title runs.
void tablefill_persistent_tables(size_t array, size_t count, size_t made, size_t layout_at, size_t table_at) {
    size_t values[5] = {array, count, made, layout_at, table_at};
    for (size_t i = 0; i < 5; ++i) g_objects[i].store(values[i], std::memory_order_relaxed);
}

// The count of writes into persistent table `i` so far.
uint64_t tablefill_writes(uint32_t i) {
    const Persistent* p = g_persistent.load(std::memory_order_acquire);
    if (!p || i >= p->layouts.size()) return 0;
    return p->writes[i].load(std::memory_order_relaxed);
}

// The device wrote the view descriptors `[dst, dst + len)` (bytes): each
// persistent table it meets has its count of writes moved.
void tablefill_written(uint64_t dst, uint64_t len) {
    const Persistent* p = g_persistent.load(std::memory_order_acquire);
    if (!p) return;
    uint64_t end = dst + len;
    if (end <= p->low || dst >= p->high) return;
    // Tables are disjoint: from the last that begins at or before `dst`.
    size_t from = size_t(std::partition_point(p->tables.begin(), p->tables.end(),
                                              [&](const PersistentTable& t) { return t.start <= dst; }) -
                         p->tables.begin());
    from = from == 0 ? 0 : from - 1;
    for (size_t i = from; i < p->tables.size() && p->tables[i].start < end; ++i) {
        if (p->tables[i].end > dst) p->writes[p->tables[i].index].fetch_add(1, std::memory_order_relaxed);
    }
}

// Counts `by` of `n`. The recording threads count at every bind of every
// table, so each counts for itself and adds to the total TOGETHER at a time
// (a report is short of what its threads still hold: under that many
// additions each); and only where a report is printed (a diagnostics build,
// or with the card's time). What is rare and says a premise is wrong is
// counted at once, always.
void tablefill_add(FillCount n, uint64_t by) {
    if (n == FillCount::Dropped || n == FillCount::OddLayouts) {
        g_total[size_t(n)].fetch_add(by, std::memory_order_relaxed);
        return;
    }
#ifndef VICIOUS_DIAGNOSTICS
    if (vicious_gpu_cardzones_times() == 0) return;
#endif
    LocalCounts& l = t_local;
    l.counts[size_t(n)] += by;
    if (++l.adds == TOGETHER) {
        l.adds = 0;
        tablefill_add_many(l.counts, FILL_COUNTS);
        std::fill(std::begin(l.counts), std::end(l.counts), uint64_t(0));
    }
}

// A thread's counts added to the totals at once.
void tablefill_add_many(const uint64_t* counts, size_t n) {
    for (size_t i = 0; i < std::min(n, FILL_COUNTS); ++i)
        if (counts[i] != 0) g_total[i].fetch_add(counts[i], std::memory_order_relaxed);
}

#ifdef VICIOUS_DIAGNOSTICS
// The diagnostics report's line (`drawstat_line`).
void tablefill_line(double frames) {
    static std::mutex lock;
    static std::array<uint64_t, FILL_COUNTS> seen{};
    logf(Level::Debug, TARGET, "  descriptor tables from the title's fills per frame: {}",
         text(since(lock, seen, frames)));
}
#endif

// Behind the report of the card's time (`VICIOUS_CARD_TIMES`): the counts
// since the last report, `frames` being the frames of that time.
void tablefill_report(double frames) {
    static std::mutex lock;
    static std::array<uint64_t, FILL_COUNTS> seen{};
    logf(Level::Info, TARGET, "descriptor tables from the title's fills (VICIOUS_CARD_TIMES), per frame over {:.0f} frames: {}",
         frames, text(since(lock, seen, frames)));
}

}  // namespace vicious::gpu::descriptor

using namespace vicious::gpu::descriptor;

extern "C" {

void vicious_gpu_tablefill_filled(uint64_t table, uint64_t layout) { tablefill_filled(table, layout); }

void vicious_gpu_tablefill_persistent_tables(size_t array, size_t count, size_t made, size_t layout_at,
                                             size_t table_at) {
    tablefill_persistent_tables(array, count, made, layout_at, table_at);
}

void vicious_gpu_tablefill_report(double frames) { tablefill_report(frames); }

}  // extern "C"
