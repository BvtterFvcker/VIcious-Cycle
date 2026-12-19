// Two watches on the layer's writes into title memory (6 Dec 2026), both off
// by default; unset, every entry point below returns at its first test and
// nothing is recorded, read or changed.
//
// VICIOUS_TITLE_WRITES=report: a ledger of the layer's own writes into
// title addresses, by site (TitleSite): a line every 5 s with the count and
// bytes of each site since the line before, and a ring of the last 256
// writes (site, address, length, frame, source line) that the canary dumps
// when it trips. Sites covered (vicious-gpu): the readback landing (whole
// span and declared ranges), the put-back of what shaders wrote (shadow),
// title copies carried out in title memory (copy_mapped), bottom-of-pipe
// value writes (values, timestamps, query answers), descriptor records
// written into the title's handles, the pointer a Map returns, the
// ray-tracing prebuild answer, and the runtime's file and storage reads into
// title memory (through the watch's kernel_write_begins). Not covered: the
// hle kernel and audio out-parameters, start-up feature answers, the pager's
// writes of its title globals, and anything the card writes straight into
// memory the title maps.
//
// VICIOUS_BUCKET_CANARY=report: once a frame the title's phase bucket table
// (g_PhaseBucketTables, image +0x97D_FE58; the walker Gfx_DrawBucketItems
// 0x140139bb0 reads it) is read with reads that cannot fault, and every
// draw item's drawable pointer (item +8, items of 0x20 bytes at bucket
// +0x28, count at bucket +0x24, buckets of 0x30 bytes) is checked to be a
// plausible user-mode address; new pointers are also checked readable. A
// bad one is read again (header and item) to rule out the title rebuilding
// the bucket under the read, then logged with the frame, render buffer,
// phase, bucket, item, the bad value, the last good value kept for that
// slot, the ledger's writes by site since the last clean check and the ring
// entries that cover the item. Between checks every ledger write is also
// tested against the item arrays seen at the last check
// (writes_into_item_arrays, must be zero). The canary turns on the ledger's
// ring (not its 5 s line). It never changes title memory, never stops the
// title. A table not shaped as the note says is counted, its first 8 odd
// fields described, and the check goes on; a self-check line at the exit
// says how many checks read bucket items (FAIL if none).
#include "gpu/mirror/shared.h"

#include <cstring>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::titlewatch";

constexpr size_t SITES = 10;
constexpr const char* SITE_NAMES[SITES] = {
    "readback_landing", "readback_ranged", "shader_put_back", "title_copy",   "bottom_of_pipe",
    "descriptor_record", "map_return",     "structure_out",   "storage_read", "file_read",
};

bool report_switch(const char* name) {
    std::string v = env(name);
    size_t a = v.find_first_not_of(" \t\r\n"), b = v.find_last_not_of(" \t\r\n");
    v = a == std::string::npos ? std::string() : v.substr(a, b - a + 1);
    if (v == "report") {
        logf(Level::Info, TARGET, "{}=report: on (watch only; nothing in title memory is changed)", name);
        return true;
    }
    if (v.empty() || v == "0") return false;
    logf(Level::Warn, TARGET, "{}={} is not report; off", name, v);
    return false;
}

// VICIOUS_TITLE_WRITES=report: the 5 s line.
bool lines_on() {
    static const bool on = report_switch("VICIOUS_TITLE_WRITES");
    return on;
}
// VICIOUS_BUCKET_CANARY=report.
bool canary_on() {
    static const bool on = report_switch("VICIOUS_BUCKET_CANARY");
    return on;
}

// Since the start, by site: writes and bytes.
std::atomic<uint64_t> count_[SITES][2];

constexpr size_t RING = 256;
struct Slot {
    // The write's number + 1 once its words are stored (0 while written).
    std::atomic<uint64_t> seq{0};
    std::atomic<uint64_t> at{0};
    std::atomic<uint64_t> len{0};
    // Frame << 8 | site.
    std::atomic<uint64_t> frame_site{0};
    // The source file's name (static) and its length << 32 | line.
    std::atomic<const char*> file{nullptr};
    std::atomic<uint64_t> file_line{0};
};
Slot slots_[RING];
std::atomic<uint64_t> next_{0};

// One ring entry, as read (entries being written are skipped).
struct Entry {
    uint64_t seq, at, len, frame;
    size_t site;
    std::string_view file;
    uint32_t line;
};

// The ring, oldest first.
std::vector<Entry> ring() {
    std::vector<Entry> out;
    out.reserve(RING);
    for (auto& slot : slots_) {
        uint64_t seq = slot.seq.load(std::memory_order_acquire);
        const char* file = slot.file.load(std::memory_order_relaxed);
        if (seq == 0 || !file) continue;
        uint64_t fs = slot.frame_site.load(std::memory_order_relaxed);
        uint64_t fl = slot.file_line.load(std::memory_order_relaxed);
        out.push_back(Entry{seq, slot.at.load(std::memory_order_relaxed), slot.len.load(std::memory_order_relaxed),
                            fs >> 8, size_t(fs & 0xff) % SITES, std::string_view(file, size_t(fl >> 32)),
                            uint32_t(fl)});
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.seq < b.seq; });
    return out;
}

using Counts = std::array<std::array<uint64_t, 2>, SITES>;

Counts counts() {
    Counts c{};
    for (size_t s = 0; s < SITES; s++)
        for (size_t i = 0; i < 2; i++) c[s][i] = count_[s][i].load(std::memory_order_relaxed);
    return c;
}

std::string by_site(const Counts& now, const Counts& before) {
    std::string text;
    for (size_t s = 0; s < SITES; s++) {
        uint64_t n = now[s][0] - before[s][0], b = now[s][1] - before[s][1];
        if (n == 0) continue;
        if (!text.empty()) text += ", ";
        text += std::format("{} {} ({} KB)", SITE_NAMES[s], n, (b + 1023) / 1024);
    }
    return text.empty() ? "none" : text;
}

namespace canary {

constexpr size_t TABLE_RVA = 0x97DFE58;
// One block per render buffer.
constexpr size_t BLOCK = 0x548;
constexpr size_t PHASE_COUNT = 0x204;
constexpr size_t PHASES = 0x208;
constexpr size_t PHASE_SIZE = 0x18;
constexpr size_t MOST_PHASES = (BLOCK - PHASES) / PHASE_SIZE;
constexpr size_t BUCKET_SIZE = 0x30;
constexpr uint32_t MOST_BUCKETS = 1024;
constexpr size_t ITEM_SIZE = 0x20;
constexpr uint32_t MOST_ITEMS = 1 << 16;
// Items read in one check, at most (2 MB).
constexpr size_t MOST_READ = 1 << 16;

std::atomic<size_t> table_{0};

constexpr size_t SCANS = 0, BUCKETS = 1, ITEMS = 2, NULLS = 3, ODD = 4, BAD = 5, BAD_AGAIN = 6,
                 GONE_ON_SECOND_READ = 7, INTO_ITEMS = 8, SCAN_US = 9, UNREADABLE = 10, CAPPED = 11;
// Checks that read at least one bucket's items (the self-check's count),
// and the longest run of checks in a row that found the table's shape wrong
// with no bucket read.
constexpr size_t WITH_ITEMS = 12, ODD_RUN_MOST = 13, N = 14;
std::atomic<uint64_t> c_[N];
// Odd shapes described so far (the first 8).
std::atomic<uint64_t> odd_said_{0};

void add(size_t i, uint64_t n = 1) { c_[i].fetch_add(n, std::memory_order_relaxed); }

std::array<uint64_t, N> all() {
    std::array<uint64_t, N> c{};
    for (size_t i = 0; i < N; i++) c[i] = c_[i].load(std::memory_order_relaxed);
    return c;
}

// A field of the table not shaped as the note says: counted, the first 8
// described.
void odd(const char* what, size_t rb, size_t phase, size_t bucket, uint64_t value) {
    add(ODD);
    if (odd_said_.fetch_add(1, std::memory_order_relaxed) < 8) {
        logf(Level::Warn, TARGET,
             "bucket canary: the table's shape is not as the note says (counted; the canary goes on): {} = {:#x}       "
             "           (render buffer {}, phase {}, bucket {}), frame {}",
             what, value, rb, phase, bucket, frame_current());
    }
}

// At the exit: the self-check line.
void at_exit() {
    if (table_.load(std::memory_order_relaxed) == 0) return;
    auto c = all();
    bool fail = c[WITH_ITEMS] == 0 || c[BAD] > 0 || c[INTO_ITEMS] > 0;
    std::string text = std::format(
        "bucket canary self-check (VICIOUS_BUCKET_CANARY): exercised: {} checks with bucket items of {} checks ({} "
        "items)              - {}; must be zero: bucket_items_bad_pointer {}, writes_into_item_arrays {}; "
        "table_shape_odd {} (longest run              with no bucket read {})",
        c[WITH_ITEMS], c[SCANS], c[ITEMS],
        c[WITH_ITEMS] == 0 ? "FAIL (no bucket item was checked)"
        : fail             ? "FAIL (a must-be-zero counter is not zero)"
                           : "pass",
        c[BAD], c[INTO_ITEMS], c[ODD], c[ODD_RUN_MOST]);
    log(fail ? Level::Warn : Level::Info, TARGET, text);
}

// The item arrays seen at the last check: (start, end, render buffer << 24 |
// phase << 16 | bucket), by start.
struct Array {
    size_t from, to;
    uint32_t which;
};
std::shared_mutex arrays_lock;
std::vector<Array> arrays_;

struct SlotKey {
    uint8_t rb, phase;
    uint16_t bucket;
    bool operator==(const SlotKey&) const = default;
};
struct SlotKeyHash {
    size_t operator()(const SlotKey& k) const { return (size_t(k.rb) << 24) | (size_t(k.phase) << 16) | k.bucket; }
};
struct PairHash {
    size_t operator()(const std::pair<size_t, uint64_t>& p) const {
        return std::hash<uint64_t>()(p.first * 0x9E3779B97F4A7C15ull ^ p.second);
    }
};

struct State {
    // The last good drawable pointer of each item slot, by (render buffer,
    // phase, bucket).
    std::unordered_map<SlotKey, std::vector<uint64_t>, SlotKeyHash> good;
    // Bad items said already (item address, value).
    std::unordered_set<std::pair<size_t, uint64_t>, PairHash> said;
    // 64 KiB pages a drawable pointer was found readable in.
    std::unordered_set<uint64_t> readable;
    // The ledger's counts at the last clean check.
    Counts clean{};
    // Checks in a row that found the table's shape wrong.
    uint32_t odd_in_a_row = 0;
    bool ring_dumped = false;
    std::optional<std::chrono::steady_clock::time_point> line;
};
std::mutex state_lock;
std::optional<State> state_;

std::optional<uint32_t> read_u32(size_t at) {
    uint32_t v = 0;
    if (!read_title(reinterpret_cast<const uint8_t*>(at), reinterpret_cast<uint8_t*>(&v), 4)) return std::nullopt;
    return v;
}

std::optional<uint64_t> read_u64(size_t at) {
    uint64_t v = 0;
    if (!read_title(reinterpret_cast<const uint8_t*>(at), reinterpret_cast<uint8_t*>(&v), 8)) return std::nullopt;
    return v;
}

bool read(size_t at, size_t len, std::vector<uint8_t>& into) {
    into.assign(len, 0);
    return read_title(reinterpret_cast<const uint8_t*>(at), into.data(), len);
}

bool plausible(uint64_t v) { return v >= 0x10000 && v < 0x800000000000ull; }

uint64_t word(const std::vector<uint8_t>& b, size_t at) {
    uint64_t v;
    std::memcpy(&v, b.data() + at, 8);
    return v;
}

uint32_t half(const std::vector<uint8_t>& b, size_t at) {
    uint32_t v;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}

// A ledger write [at, at + len): does it land in an item array seen at the
// last check?
void layer_write(size_t site, size_t at, size_t len, std::string_view file, uint32_t line) {
    size_t end = at + std::max<size_t>(len, 1);
    if (end < at) end = SIZE_MAX;
    Array hit;
    {
        std::shared_lock g(arrays_lock);
        auto it = std::partition_point(arrays_.begin(), arrays_.end(), [&](const Array& a) { return a.to <= at; });
        if (it == arrays_.end() || it->from >= end) return;
        hit = *it;
    }
    uint64_t n = c_[INTO_ITEMS].fetch_add(1, std::memory_order_relaxed);
    if (n < 8) {
        logf(Level::Warn, TARGET,
             "bucket canary: a layer write into title memory landed in a draw-bucket item array (must be zero): site {} "
             "at {}:{}, write {:#x}+{:#x}, frame {}; item array {:#x}..{:#x} of render buffer {}, phase {}, bucket {}, "
             "first item touched {}",
             SITE_NAMES[site], file, line, at, len, frame_current(), hit.from, hit.to, hit.which >> 24,
             (hit.which >> 16) & 0xff, hit.which & 0xffff, (at > hit.from ? at - hit.from : 0) / ITEM_SIZE);
    }
}

// A bad item found by a check, said after it.
struct Trip {
    size_t rb, p, b;
    uint32_t n_buckets;
    size_t i;
    uint32_t n;
    size_t items;
    std::array<uint8_t, ITEM_SIZE> item;
    uint64_t v;
    std::string previous;
};

void trip(const Trip& t, uint64_t frame, State& s) {
    size_t item_at = t.items + t.i * ITEM_SIZE;
    float lo, hi;
    uint32_t lo_bits = uint32_t(t.v), hi_bits = uint32_t(t.v >> 32);
    std::memcpy(&lo, &lo_bits, 4);
    std::memcpy(&hi, &hi_bits, 4);
    double as_f64;
    std::memcpy(&as_f64, &t.v, 8);
    std::string hex;
    for (uint8_t b : t.item) hex += std::format("{:02x}", b);
    auto entries = ring();
    std::string covering;
    size_t covered = 0;
    for (const auto& e : entries) {
        if (!(e.at < item_at + ITEM_SIZE && e.at + std::max<uint64_t>(e.len, 1) > item_at)) continue;
        if (covered++) covering += "; ";
        covering += std::format("{} {:#x}+{:#x} frame {} at {}:{}", SITE_NAMES[e.site], e.at, e.len, e.frame, e.file,
                                e.line);
    }
    logf(Level::Warn, TARGET,
         "bucket canary: a draw item's drawable pointer is not plausible (the title keeps running): frame {}, render "
         "buffer {}, phase {}, bucket {} of {}, item {} of {}, item at {:#x} (array {:#x}), value {:#x} (as two f32 {} "
         "{}; as f64 {}), previous good value {}, item bytes {}; layer writes into title memory since the last clean "
         "check: {}; of the last {} ledger writes, {} cover the item: {}",
         frame, t.rb, t.p, t.b, t.n_buckets, t.i, t.n, item_at, t.items, t.v, lo, hi, as_f64, t.previous, hex,
         by_site(counts(), s.clean), entries.size(), covered, covered == 0 ? std::string("none") : covering);
    if (!s.ring_dumped) {
        s.ring_dumped = true;
        for (size_t k = 0; k < entries.size(); k++) {
            const auto& e = entries[k];
            logf(Level::Warn, TARGET, "bucket canary: ledger ring {}: {} {:#x}+{:#x} frame {} at {}:{}", k,
                 SITE_NAMES[e.site], e.at, e.len, e.frame, e.file, e.line);
        }
    }
}

// The check, once a frame.
void check() {
    size_t table = table_.load(std::memory_order_relaxed);
    if (table == 0) return;
    auto started = std::chrono::steady_clock::now();
    std::lock_guard g(state_lock);
    if (!state_) {
        state_.emplace();
        state_->clean = counts();
    }
    State& s = *state_;
    uint64_t frame = frame_current();
    std::vector<Array> arrays;
    std::vector<uint8_t> buf, buckets_buf, phases_buf;
    size_t read_items = 0;
    bool any_odd = false, bad_here = false, any_bucket = false;
    std::vector<Trip> trips;
    for (size_t rb = 0; rb < 2; rb++) {
        size_t block = table + rb * BLOCK;
        auto phases_read = read_u32(block + PHASE_COUNT);
        if (!phases_read) {
            add(UNREADABLE);
            continue;
        }
        size_t phases = *phases_read;
        if (phases > MOST_PHASES) {
            any_odd = true;
            odd("phase count", rb, 0, 0, phases);
            continue;
        }
        if (phases == 0 || !read(block + PHASES, phases * PHASE_SIZE, phases_buf)) continue;
        for (size_t p = 0; p < phases; p++) {
            size_t e = p * PHASE_SIZE;
            uint32_t n_buckets = half(phases_buf, e + 4);
            size_t bucket_array = size_t(word(phases_buf, e + 8));
            if (n_buckets == 0 || bucket_array == 0) continue;
            if (n_buckets > MOST_BUCKETS || !plausible(bucket_array)) {
                any_odd = true;
                if (n_buckets > MOST_BUCKETS) odd("bucket count", rb, p, 0, n_buckets);
                else odd("bucket array", rb, p, 0, bucket_array);
                continue;
            }
            if (!read(bucket_array, size_t(n_buckets) * BUCKET_SIZE, buckets_buf)) {
                add(UNREADABLE);
                continue;
            }
            for (size_t b = 0; b < n_buckets; b++) {
                size_t bo = b * BUCKET_SIZE;
                uint32_t n = half(buckets_buf, bo + 0x24);
                size_t items = size_t(word(buckets_buf, bo + 0x28));
                if (n == 0 || items == 0) continue;
                if (n > MOST_ITEMS || !plausible(items)) {
                    any_odd = true;
                    if (n > MOST_ITEMS) odd("item count", rb, p, b, n);
                    else odd("item array", rb, p, b, items);
                    continue;
                }
                if (read_items + n > MOST_READ) {
                    add(CAPPED);
                    goto done;
                }
                if (!read(items, size_t(n) * ITEM_SIZE, buf)) {
                    add(UNREADABLE);
                    continue;
                }
                any_bucket = true;
                read_items += n;
                add(BUCKETS);
                add(ITEMS, n);
                uint32_t which = uint32_t(rb) << 24 | uint32_t(p) << 16 | uint32_t(b);
                arrays.push_back(Array{items, items + size_t(n) * ITEM_SIZE, which});
                auto& good = s.good[SlotKey{uint8_t(rb), uint8_t(p), uint16_t(b)}];
                if (good.size() < n) good.resize(n, 0);
                for (size_t i = 0; i < n; i++) {
                    uint64_t v = word(buf, i * ITEM_SIZE + 8);
                    if (v == 0) {
                        add(NULLS);
                        continue;
                    }
                    // Readable: asked once per 64 KiB page seen.
                    bool fine = plausible(v) && (good[i] == v || s.readable.contains(v >> 16) ||
                                                 (read_u64(size_t(v)).has_value() && s.readable.insert(v >> 16).second));
                    if (fine) {
                        good[i] = v;
                        continue;
                    }
                    // Read again: the title may have rebuilt the bucket under
                    // the first read.
                    auto hn = read_u32(bucket_array + bo + 0x24);
                    auto hi = read_u64(bucket_array + bo + 0x28);
                    auto again = read_u64(items + i * ITEM_SIZE + 8);
                    if (hn != std::optional<uint32_t>(n) || hi != std::optional<uint64_t>(items) ||
                        again != std::optional<uint64_t>(v)) {
                        add(GONE_ON_SECOND_READ);
                        continue;
                    }
                    bad_here = true;
                    size_t item_at = items + i * ITEM_SIZE;
                    if (!s.said.insert({item_at, v}).second) {
                        add(BAD_AGAIN);
                        continue;
                    }
                    uint64_t k = c_[BAD].fetch_add(1, std::memory_order_relaxed);
                    if (k < 8) {
                        Trip t{rb, p, b, n_buckets, i, n, items, {}, v,
                               good[i] != 0 ? std::format("{:#x}", good[i]) : std::string("none kept")};
                        std::memcpy(t.item.data(), buf.data() + i * ITEM_SIZE, ITEM_SIZE);
                        trips.push_back(std::move(t));
                    }
                }
            }
        }
    }
done:
    for (const auto& t : trips) trip(t, frame, s);
    std::sort(arrays.begin(), arrays.end(), [](const Array& a, const Array& b) { return a.from < b.from; });
    {
        std::unique_lock w(arrays_lock);
        arrays_ = std::move(arrays);
    }
    add(SCANS);
    // (Never stops: the first flight's canary gave up after 600 odd checks
    // in a row, 15 s into the loading screens, and checked nothing for the
    // rest of the flight. The run is counted instead.)
    if (any_bucket) add(WITH_ITEMS);
    if (any_odd && !any_bucket) {
        s.odd_in_a_row++;
        atomic_raise(c_[ODD_RUN_MOST], s.odd_in_a_row);
    } else {
        s.odd_in_a_row = 0;
    }
    if (!bad_here) s.clean = counts();
    auto now = std::chrono::steady_clock::now();
    add(SCAN_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(now - started).count()));
    if (!s.line) {
        s.line = now;
    } else if (now - *s.line >= std::chrono::seconds(20)) {
        s.line = now;
        auto c = all();
        logf(Level::Info, TARGET,
             "bucket canary (VICIOUS_BUCKET_CANARY) since the start: bucket_items_bad_pointer and "
             "writes_into_item_arrays must be zero checks={} checks_with_items={} odd_run_longest={} "
             "buckets_checked={} items_checked={} null_items={} bucket_items_bad_pointer={} bad_seen_again={} "
             "cleared_on_second_read={} writes_into_item_arrays={} table_shape_odd={} unreadable={} checks_capped={} "
             "us_per_check={}",
             c[SCANS], c[WITH_ITEMS], c[ODD_RUN_MOST], c[BUCKETS], c[ITEMS], c[NULLS], c[BAD], c[BAD_AGAIN],
             c[GONE_ON_SECOND_READ], c[INTO_ITEMS], c[ODD], c[UNREADABLE], c[CAPPED],
             c[SCAN_US] / std::max<uint64_t>(c[SCANS], 1));
    }
}

}  // namespace canary

void record(size_t s, size_t at, size_t len, std::string_view file, uint32_t line) {
    s %= SITES;
    count_[s][0].fetch_add(1, std::memory_order_relaxed);
    count_[s][1].fetch_add(len, std::memory_order_relaxed);
    uint64_t n = next_.fetch_add(1, std::memory_order_relaxed);
    Slot& slot = slots_[n % RING];
    slot.seq.store(0, std::memory_order_relaxed);
    slot.at.store(at, std::memory_order_relaxed);
    slot.len.store(len, std::memory_order_relaxed);
    slot.frame_site.store(frame_current() << 8 | s, std::memory_order_relaxed);
    slot.file.store(file.data(), std::memory_order_relaxed);
    slot.file_line.store(uint64_t(file.size()) << 32 | line, std::memory_order_relaxed);
    slot.seq.store(n + 1, std::memory_order_release);
    if (canary_on()) canary::layer_write(s, at, len, file, line);
}

}  // namespace

bool titlewatch_on() {
    static const bool on = lines_on() || canary_on();
    return on;
}

void titlewatch_note(TitleSite site, size_t at, size_t len, std::source_location where) {
    if (!titlewatch_on()) return;
    const char* file = where.file_name();
    record(size_t(site), at, len, std::string_view(file, std::strlen(file)), where.line());
}

void titlewatch_record_from(TitleSite site, size_t at, size_t len, std::string_view file, uint32_t line) {
    if (titlewatch_on()) record(size_t(site), at, len, file, line);
}

void titlewatch_frame() {
    vicious_gpu_poolheap_line();
    if (lines_on()) {
        static std::mutex lock;
        static std::optional<std::pair<std::chrono::steady_clock::time_point, Counts>> last;
        std::lock_guard g(lock);
        auto now = std::chrono::steady_clock::now();
        Counts c = counts();
        bool said = false;
        if (!last) {
            said = true;
        } else if (now - last->first >= std::chrono::seconds(5)) {
            logf(Level::Info, TARGET, "title writes (VICIOUS_TITLE_WRITES) by the layer, last {:.1f} s, writes (KB) by site: {}",
                 std::chrono::duration<double>(now - last->first).count(), by_site(c, last->second));
            said = true;
        }
        if (said) last.emplace(now, c);
    }
    if (canary_on()) canary::check();
}

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

int32_t vicious_gpu_titlewatch_on(void) { return titlewatch_on() ? 1 : 0; }

void vicious_gpu_titlewatch_record(uint8_t site, size_t at, size_t len, const uint8_t* file, size_t file_len,
                                   uint32_t line) {
    if (!titlewatch_on()) return;
    record(site, at, len, std::string_view(reinterpret_cast<const char*>(file), file_len), line);
}

void vicious_gpu_titlewatch_frame(void) { titlewatch_frame(); }

void vicious_gpu_titlewatch_canary_install(size_t base, int32_t known) {
    if (!canary_on()) return;
    if (!known) {
        log(Level::Warn, TARGET, "bucket canary: the build is not one the hook tables know; the canary stays off");
        return;
    }
    canary::table_.store(base + canary::TABLE_RVA, std::memory_order_relaxed);
    on_exit(canary::at_exit);
    logf(Level::Info, TARGET,
         "bucket canary (VICIOUS_BUCKET_CANARY=report): the title's draw-bucket items checked once a frame; a line "
         "every 20 s table={:#x}",
         base + canary::TABLE_RVA);
}

}  // extern "C"
