// Title memory by address, for translated shaders that read and write
// through raw 40-bit addresses (the translator's memory slot: the title's
// programs that walk the console's ray-tracing structures, the only ones
// whose translations do; the structures lie in plain title memory, in no
// buffer object, and nothing builds them).
//
// The copies are the ones every other access uses (shadow: a title buffer's
// copy, or the 4 MiB window of memory outside buffers), so a root view and a
// raw address reach the same host bytes. This file keeps what a shader needs
// to find them:
//
// - the directory: per 64 KiB page of title address space the number of the
//   copy that holds the page (0: none) and the page's byte offset in it; one
//   buffer for all lists, entries only ever go from empty to filled;
// - per view heap a run of slots with a raw unordered access view of each
//   numbered copy (slot 0 of the run: a null view, for pages without a copy);
// - the faults: the page numbers shaders found empty, read back here once a
//   frame, so the copies exist from the next frame on. A pointer a shader
//   takes out of memory cannot be known before it runs; the addresses a
//   dispatch is given as root views are made ready before it.
//
// A page that is not there when a shader touches it is a lost access: the
// read gives 0, the store is dropped, and the fault note only helps the next
// frame. So before a dispatch the host makes ready everything it can see the
// dispatch name: the whole copy around each root view, around each pair of
// root constants that is a title address and around each root constant that
// is one in 256-byte units, and the 4 MiB after each (a structure may cross a
// window's end).
//
// shortcut: a copy that is numbered is kept until nothing named it for
// IDLE_FRAMES frames, and there are at most COPIES of them (4 MiB windows
// mostly: 4 GiB at most). Every list of such a shader brings up to date the
// numbered copies something named in the last IDLE_FRAMES frames and, if it
// can store by address, declares them written (the bytes are compared on the
// CPU afterwards, as for any unordered access view): a dirty-page mask
// written by the shader would bound both.
#include "gpu/mirror/shadow.h"

#include "shader/emit/shader.h"

#include <unordered_map>

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::memory";
constexpr auto RELAXED = std::memory_order_relaxed;
constexpr size_t POOL_BIND = 6;  // hostmem Pool::Bind

// Copies that can be numbered (the run of heap slots is one longer). A listed
// frame of the opening cutscene names about 50 windows.
constexpr uint32_t COPIES = 1023;
// A window of memory outside buffers (shadow_table.cpp).
constexpr uint64_t CELL = 4 << 20;
// A directory page.
constexpr uint64_t PAGE = 1 << 16;
// A buffer of pieces (pieces.cpp) is numbered in sections of this size (a
// large one is one section): a raw view reaches 2^27 dwords at most, and a
// directory offset is 32 bits.
constexpr uint64_t SECTION = PIECES_LARGE;
// A number is given back only if nothing named its copy for this many frames:
// lists recorded since have run by then, and none of those after reaches the
// copy through the directory (they find the page empty, note a fault, and it
// gets a number again).
constexpr uint64_t IDLE_FRAMES = byaddr_idle_frames();

// The directory's pages and the fault notes' dwords: the translator's (its
// shaders index both).
struct Layout {
    uint32_t pages = 0, faults = 0;
};

const Layout& layout() {
    static const Layout l = [] {
        Layout out;
        out.pages = vicious::shader::emit::MEMORY_PAGES;
        out.faults = vicious::shader::emit::MEMORY_FAULTS;
        return out;
    }();
    return l;
}

// A numbered copy.
struct Numbered {
    ShadowRef shadow;
    // Which hand-out of its number this is (unique over the run).
    uint64_t id = 0;
    // The last frame something named one of its pages (a root view, a
    // constant, a fault).
    uint64_t used = 0;
    // The directory pages that show it.
    std::vector<uint32_t> pages;
    // Of a buffer of pieces: the section numbered, as its offset in the copy
    // and its bytes; the directory's offsets and the raw view are the
    // section's.
    std::optional<std::pair<uint64_t, uint64_t>> section;

    // The title memory the number stands for: the copy's, or its section's.
    std::pair<uint64_t, uint64_t> span() const {
        if (section) return {shadow->start + section->first, section->second};
        return {shadow->start, shadow->len};
    }
    std::pair<Shadow*, uint64_t> key() const { return {shadow.get(), section ? section->first : UINT64_MAX}; }
};

struct KeyHash {
    size_t operator()(const std::pair<Shadow*, uint64_t>& k) const noexcept {
        return std::hash<const void*>()(k.first) ^ (std::hash<uint64_t>()(k.second) * 0x9E3779B97F4A7C15ull);
    }
};

struct HeapRun {
    uint32_t base = 0;
    std::vector<uint64_t> shown;
    uint64_t handed = 0;
};

// A buffer of ours, its mapping, its GPU address.
struct Mapped {
    Com<ID3D12Resource> buffer;
    uint32_t* data = nullptr;
    uint64_t gpu = 0;
};

// Per frame: numbers given back, pages left without a copy for want of a
// number (diagnostics).
std::atomic<uint64_t> given_back_{0};
std::atomic<uint64_t> no_number_{0};

// Copies let go because only this table still held them (Memory::orphans),
// since the start, and their bytes.
std::atomic<uint64_t> orphans_[2];

// Per frame, what the lists of shaders that read title memory by address
// asked of the refreshes (byaddr_ready): lists that looked over the numbered
// copies, then copies and bytes brought up to date, and left out as idle.
std::atomic<uint64_t> whole_[5];
constexpr size_t W_LISTS = 0, W_REFRESHED = 1, W_IDLE = 3;

#ifdef VICIOUS_DIAGNOSTICS
// Where the directory is: 0 not made yet, 1 the PC's memory, 2 the card's.
std::atomic<uint8_t> directory_on_card_{0};
#endif

// Whether a numbered copy is let go: only this table holds it (holders 1) and
// nothing named it for IDLE_FRAMES frames. Every table that hands a copy out
// holds it (a title buffer's entry, the windows', the pieces', the fed heap),
// and so does every list that reads or writes it until its reset: held by
// none, its title buffer was released or replaced, no ask finds it again and
// nothing brings it up to date. Its pages are emptied as for any number given
// back, so a shader that still reaches one notes a fault and the page gets
// the copy that answers for the memory now.
bool orphaned(size_t holders, uint64_t used, uint64_t now) { return byaddr_orphaned(holders, used, now); }

// Whether Memory::orphans runs: VICIOUS_MEMORY_ORPHANS=1, off unless set. A
// shader that reaches such a copy's pages after it is let go reads zeros for
// a frame where it read the copy's last contents, which no run in the world
// has been checked for yet (#468).
bool orphans_let_go() {
    static const bool on = env("VICIOUS_MEMORY_ORPHANS") == "1";
    return on;
}

void name(ID3D12Resource* buffer, const std::string& text) {
    vicious_gpu_name(buffer, text.data(), text.size());
}

std::string heap_kind([[maybe_unused]] ID3D12Resource* resource) {
    return sink_to_string([&](auto sink, auto ctx) { vicious_gpu_host_heap_kind(resource, sink, ctx); });
}

class Memory {
public:
    Mapped directory;
    // What the CPU wrote to the directory, two dwords a page: read here, not
    // through the mapping (shaders never write the directory, and a directory
    // in the card's memory is slow to read from the CPU).
    std::vector<uint32_t> entries;
    Mapped faults;
    // Copy n is copies[n - 1]; none: a number given back (give_back), free
    // for the next copy.
    std::vector<std::optional<Numbered>> copies;
    // Numbered copies by their copy and section (UINT64_MAX for a whole copy).
    std::unordered_map<std::pair<Shadow*, uint64_t>, uint32_t, KeyHash> by_shadow;
    // Numbers given back, free.
    std::vector<uint32_t> free;
    // Numbers handed out so far: each hand-out's id (Numbered::id).
    uint64_t handed = 0;
    // Per host view heap (by address): the first slot of its run, the
    // hand-out whose view each slot shows (0: the null view), and handed when
    // the run was last brought up to date.
    std::unordered_map<const void*, HeapRun> heaps;
    // The frame the faults were last read in.
    uint64_t frame = UINT64_MAX;
    // The frame now, for Numbered::used.
    uint64_t now = 0;
    // Pages asked for this frame that are not the title's memory.
    std::unordered_set<uint64_t> refused;

    static std::unique_ptr<Memory> make();
    std::optional<const char*> map(uint64_t address);
    std::pair<uint32_t, uint32_t> entry(uint64_t page) const {
        size_t at = size_t(page) * 2;
        return {entries[at], entries[at + 1]};
    }
    void fill(uint64_t page, uint32_t n, uint32_t offset);
    void empty(uint64_t page);
    std::optional<size_t> number();
    void give_back(size_t n) { take_back(n); }
    std::optional<Numbered> take_back(size_t n);
    std::vector<ShadowRef> orphans();
    void take_faults();
    void name_address(uint64_t address) {
        (void)map(address);
        (void)map((address & ~(CELL - 1)) + CELL);
    }
};

std::mutex memory_lock_;
std::unique_ptr<Memory> memory_;

std::unique_ptr<Memory> Memory::make() {
    if (!vicious_gpu_host_present()) return nullptr;
    auto shared = [](uint64_t dwords, const char* what) -> std::optional<Mapped> {
        uint8_t* data = nullptr;
        auto* buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_shared_buffer(POOL_BIND, dwords * 4, &data));
        if (!buffer) return std::nullopt;
        name(buffer, std::format("title memory by address: {}", what));
        std::memset(data, 0, size_t(dwords * 4));
        Mapped m;
        m.buffer = Com<ID3D12Resource>(buffer);
        m.data = reinterpret_cast<uint32_t*>(data);
        m.gpu = buffer->GetGPUVirtualAddress();
        return m;
    };
    logf(Level::Debug, TARGET, "title memory by address: a shader reads or writes through raw addresses");
    uint64_t dwords = uint64_t(layout().pages) * 2;
    // The directory is in the card's memory where the host can map it there:
    // every access of a shader that walks a structure reads it first, and the
    // next node's address waits for the read. In the PC's memory each was a
    // trip over the bus.
    std::optional<Mapped> directory;
    {
        uint8_t* data = nullptr;
        auto* buffer =
            static_cast<ID3D12Resource*>(vicious_gpu_host_card_mapped_buffer(POOL_BIND, dwords * 4, 0, &data));
        if (buffer) {
            name(buffer, "title memory by address: directory, in the card's memory");
            std::memset(data, 0, size_t(dwords * 4));
            Mapped m;
            m.buffer = Com<ID3D12Resource>(buffer);
            m.data = reinterpret_cast<uint32_t*>(data);
            m.gpu = buffer->GetGPUVirtualAddress();
            directory = std::move(m);
            logf(Level::Debug, TARGET, "title memory by address: the directory is in the card's memory");
        } else {
            logf(Level::Debug, TARGET,
                 "title memory by address: the host maps no buffer in the card's memory; the directory is in the PC's");
            directory = shared(dwords, "directory");
            if (!directory) return nullptr;
        }
    }
#ifdef VICIOUS_DIAGNOSTICS
    directory_on_card_.store(heap_kind(directory->buffer.get()).find("PC memory") != std::string::npos ? 1 : 2, RELAXED);
#endif
    // The faults: in the PC's memory. Shaders store to them only for a page
    // that has no copy, and the host reads them once a frame (16 KiB; from
    // the card's write-combined memory that is a read over the bus).
    std::optional<Mapped> faults = shared(layout().faults, "faults");
    if (!faults) return nullptr;
    auto m = std::make_unique<Memory>();
    m->directory = std::move(*directory);
    m->entries.assign(size_t(dwords), 0);
    m->faults = std::move(*faults);
    m->now = frame_current();
    return m;
}

// Notes copy c named in frame now.
void c_used(Numbered& c, uint64_t now) { c.used = std::max(c.used, now); }

// Gives the page of address its copy, if it has none and the memory is the
// title's; why not, if it has none after. A page that has one is noted used
// this frame.
std::optional<const char*> Memory::map(uint64_t address) {
    uint64_t page = address / PAGE;
    // The last entry stays empty: addresses past the directory read it.
    if (page >= uint64_t(layout().pages) - 1) return "past the directory";
    uint32_t held = entry(page).first;
    if (held != 0) {
        if (held - 1 < copies.size() && copies[held - 1]) c_used(*copies[held - 1], now);
        return std::nullopt;
    }
    uint64_t start = page * PAGE;
    // A shader's pointer, or a constant taken for an address, may be
    // anything: only memory the title has.
    if (refused.contains(page)) return "not the title's memory";
    // A piece's address is no memory of the process's (pieces.cpp).
    if (!pieces_holds(start, PAGE) && !vicious_gpu_texture_committed(size_t(start), size_t(PAGE))) {
        refused.insert(page);
        return "not the title's memory";
    }
    // The copy a root view at that address would get; a buffer that ends
    // inside the page is passed over for what holds all of it.
    auto whole = [&](const ShadowRef& s) { return s && s->offset_in(start) && s->left(start) >= PAGE; };
    ShadowRef shadow = shadow_find(start, 1, __FILE__, __LINE__);
    if (!whole(shadow)) shadow = shadow_find(start, PAGE, __FILE__, __LINE__);
    if (!whole(shadow)) return "no copy holds the page";
    if (!(shadow->host_shape().second & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
        return "its copy cannot be written by shaders";
    // A buffer of pieces: the section around the page.
    std::optional<std::pair<uint64_t, uint64_t>> section;
    if (shadow->pieces) {
        uint64_t at = (start - shadow->start) / SECTION * SECTION;
        section = std::make_pair(at, std::min(SECTION, shadow->len - at));
    }
    std::pair<Shadow*, uint64_t> key{shadow.get(), section ? section->first : UINT64_MAX};
    size_t n = 0;
    if (auto it = by_shadow.find(key); it != by_shadow.end()) {
        n = it->second;
    } else {
        auto got = number();
        if (!got) {
            no_number_.fetch_add(1, RELAXED);
            static std::once_flag once;
            std::call_once(once, [] {
                logf(Level::Warn, TARGET,
                     "title memory by address: no number left for another copy (none given back: every numbered copy "
                     "was named in the last frames); its pages read zeros COPIES={}",
                     COPIES);
            });
            return "no number left for another copy";
        }
        n = *got;
        handed++;
        by_shadow[key] = uint32_t(n);
        // Every page the copy holds whole, not only the one asked for: a
        // structure is more than 64 KiB.
        // shortcut: a page of a title buffer inside this one that has a copy of
        // its own is given this copy too.
        Numbered c;
        c.shadow = shadow;
        c.id = handed;
        c.used = now;
        c.section = section;
        auto [first, len] = c.span();
        uint64_t at = (first + PAGE - 1) / PAGE * PAGE;
        while (at + PAGE <= first + len && at / PAGE < uint64_t(layout().pages) - 1) {
            if (entry(at / PAGE).first == 0) {
                fill(at / PAGE, uint32_t(n) + 1, uint32_t(at - first));
                c.pages.push_back(uint32_t(at / PAGE));
            }
            at += PAGE;
        }
        copies[n] = std::move(c);
    }
    uint64_t offset = shadow->offset_in(start).value_or(0) - (section ? section->first : 0);
    if (entry(page).first == 0) {
        fill(page, uint32_t(n) + 1, uint32_t(offset));
        if (n < copies.size() && copies[n]) copies[n]->pages.push_back(uint32_t(page));
    }
    if (n < copies.size() && copies[n]) c_used(*copies[n], now);
    return std::nullopt;
}

// Fills directory entry page: the offset first, then the number, so that a
// shader that sees the number sees the offset too (the fence keeps the order
// for a directory in the card's memory, whose mapping combines writes).
void Memory::fill(uint64_t page, uint32_t n, uint32_t offset) {
    size_t at = size_t(page) * 2;
    entries[at + 1] = offset;
    entries[at] = n;
    volatile uint32_t* e = directory.data + at;
    e[1] = offset;
    std::atomic_thread_fence(std::memory_order_seq_cst);
    e[0] = n;
}

// Empties directory entry page: the number first, so that a shader that sees
// no number reads no offset.
void Memory::empty(uint64_t page) {
    size_t at = size_t(page) * 2;
    entries[at] = 0;
    entries[at + 1] = 0;
    volatile uint32_t* e = directory.data + at;
    e[0] = 0;
    std::atomic_thread_fence(std::memory_order_seq_cst);
    e[1] = 0;
}

// A free number (index into copies, whose entry is then none): a new one
// while there are, else one given back, else the one whose copy was named
// longest ago, if that was IDLE_FRAMES or more ago.
std::optional<size_t> Memory::number() {
    if (!free.empty()) {
        uint32_t n = free.back();
        free.pop_back();
        return n;
    }
    if (copies.size() < COPIES) {
        copies.emplace_back();
        return copies.size() - 1;
    }
    std::optional<size_t> oldest;
    for (size_t n = 0; n < copies.size(); n++) {
        if (!copies[n] || copies[n]->used + IDLE_FRAMES > now) continue;
        if (!oldest || copies[n]->used < copies[*oldest]->used) oldest = n;
    }
    if (!oldest) return std::nullopt;
    give_back(*oldest);
    if (free.empty()) return std::nullopt;
    uint32_t n = free.back();
    free.pop_back();
    return n;
}

// Takes number n (an index) from its copy: the directory pages that show it
// are emptied (a shader that reaches one notes a fault), the view heaps'
// slots show the next copy given the number when they are next brought up to
// date, and the copy is let go by its other holders in their time. The copy
// that had the number.
std::optional<Numbered> Memory::take_back(size_t n) {
    if (n >= copies.size() || !copies[n]) return std::nullopt;
    Numbered c = std::move(*copies[n]);
    copies[n].reset();
    for (uint32_t page : c.pages)
        if (entry(page).first == uint32_t(n) + 1) empty(page);
    by_shadow.erase(c.key());
    free.push_back(uint32_t(n));
    given_back_.fetch_add(1, RELAXED);
    return c;
}

// Takes the numbers from the copies only this table still holds (orphaned)
// and gives the copies to the caller, who lets them go with the table's lock
// let go. A number was given back only for another copy once all COPIES were
// out: until then the copy of a buffer the title released long ago stayed
// here, with its host buffers, and no other holder was left to free it.
std::vector<ShadowRef> Memory::orphans() {
    std::vector<size_t> numbers;
    for (size_t n = 0; n < copies.size(); n++)
        if (copies[n] && orphaned(copies[n]->shadow->holders(), copies[n]->used, now)) numbers.push_back(n);
    std::vector<ShadowRef> gone;
    for (size_t n : numbers)
        if (auto c = take_back(n)) gone.push_back(std::move(c->shadow));
    if (!gone.empty()) {
        // No number was handed out, but the view heaps' slots of these show
        // the null view from their next look on (byaddr_ready): a slot keeps
        // the buffer it views.
        handed++;
        orphans_[0].fetch_add(gone.size(), RELAXED);
        uint64_t bytes = 0;
        for (const ShadowRef& s : gone) bytes += s->len;
        orphans_[1].fetch_add(bytes, RELAXED);
    }
    return gone;
}

// The pages shaders found empty since the last frame: each gets its copy now.
void Memory::take_faults() {
    std::vector<uint32_t> pages;
    for (size_t i = 1; i < layout().faults; i++) {
        // Inside the faults' mapping; the GPU may be writing, a number missed
        // now is written again next frame.
        volatile uint32_t* at = faults.data + i;
        uint32_t page = *at;
        if (page != 0) {
            pages.push_back(page);
            *at = 0;
        }
    }
    if (!pages.empty()) {
        // Each is an access that read 0 or was dropped.
        static std::atomic<uint32_t> said{0};
        if (said.fetch_add(1, RELAXED) < 50)
            logf(Level::Warn, TARGET,
                 "title memory by address: shaders touched pages that had no copy (those accesses read 0 or were "
                 "dropped); the copies are made now pages={} first={:#x}",
                 pages.size(), uint64_t(pages[0]) * PAGE);
    }
    for (uint32_t page : pages) (void)map(uint64_t(page) * PAGE);
}

}  // namespace

// For the memory line (shadow_memory_line): the copies numbered now and their
// bytes, of them those nothing named in the last IDLE_FRAMES frames and their
// bytes, and the orphans let go so far and their bytes.
std::array<uint64_t, 6> byaddr_held() {
    std::array<uint64_t, 6> out{};
    {
        std::lock_guard g(memory_lock_);
        if (memory_) {
            uint64_t now = frame_current();
            for (const auto& c : memory_->copies) {
                if (!c) continue;
                uint64_t len = c->span().second;
                out[0]++;
                out[1] += len;
                if (c->used + IDLE_FRAMES <= now) {
                    out[2]++;
                    out[3] += len;
                }
            }
        }
    }
    out[4] = orphans_[0].load(RELAXED);
    out[5] = orphans_[1].load(RELAXED);
    return out;
}

// Before a draw whose shader reads title memory by address: what its root
// arguments name gets its copies (addresses: its root views; constants: its
// root constants, see the top of the file), every numbered copy has its view
// in heap's run and is brought up to date when list is submitted (and, with
// writes, copied back after). False if the host cannot hold it; the draw is
// then dropped.
bool byaddr_ready(const void* list, const void* heap, std::span<const uint64_t> addresses,
                  std::span<const uint32_t> constants, bool writes, vicious_gpu_byaddr_ready_out& out) {
    // Let go after the table's lock, once no submission running now may still
    // read them (shadow_retire).
    std::vector<ShadowRef> let_go;
    struct LetGo {
        std::vector<ShadowRef>& gone;
        ~LetGo() {
            for (ShadowRef& s : gone) shadow_retire(std::move(s));
        }
    } letting{let_go};
    std::lock_guard guard(memory_lock_);
    if (!memory_) memory_ = Memory::make();
    if (!memory_) return false;
    Memory& m = *memory_;
    uint64_t frame = frame_current();
    m.now = frame;
    if (m.frame != frame) {
        m.frame = frame;
        m.refused.clear();
        m.take_faults();
        if (orphans_let_go()) {
            auto gone = m.orphans();
            for (ShadowRef& s : gone) let_go.push_back(std::move(s));
        }
    }
    for (uint64_t address : addresses) m.name_address(address);
    // A title address in two constants (low dword, then bits 32 to 39), or in
    // one in 256-byte units. A constant that only looks like one names memory
    // nothing reads; one that is not the title's memory is refused.
    for (size_t i = 0; i < constants.size(); i++) {
        uint32_t c = constants[i];
        if (i + 1 < constants.size()) {
            uint32_t high = constants[i + 1];
            if (high >= 1 && high <= 0xFF && c >= 0x10000) m.name_address(uint64_t(c) | (uint64_t(high) << 32));
        }
        if (c >= 0x01000000) m.name_address(uint64_t(c) << 8);
    }
    if (!m.heaps.contains(heap)) {
        // Held for the heap's life: not given back with a list's slots.
        uint32_t base = 0;
        if (!vicious_gpu_heap_dynamic(heap, COPIES + 1, &base)) return false;
        vicious_gpu_heap_null_raw_uav_at(heap, base);
        m.heaps.emplace(heap, HeapRun{base, {}, 0});
    }
    HeapRun& run = m.heaps.at(heap);
    if (run.handed != m.handed) {
        // Slots of numbers handed out (or given back) since: the copy that has
        // the number now, or the null view.
        run.shown.resize(m.copies.size(), 0);
        for (size_t n = 0; n < m.copies.size(); n++) {
            const auto& c = m.copies[n];
            uint64_t id = c ? c->id : 0;
            if (run.shown[n] == id) continue;
            if (c) {
                uint64_t len = c->span().second;
                uint64_t at = c->section ? c->section->first : 0;
                vicious_gpu_heap_raw_uav_at(heap, run.base + 1 + uint32_t(n), c->shadow->buffer.get(), at, len);
            } else {
                vicious_gpu_heap_null_raw_uav_at(heap, run.base + 1 + uint32_t(n));
            }
            run.shown[n] = id;
        }
        run.handed = m.handed;
    }
    uint32_t base = run.base;
    constexpr size_t READ = SIZE_MAX - 0x6d;
    bool first_read = vicious_gpu_list_first_use(list, READ) != 0;
    // Each copy once per list, whichever list numbered it. The title records
    // its lists on several threads, so a copy can be numbered by another list
    // (or by the frame's fault notes) after this list's first dispatch: this
    // list's shaders reach it through the directory all the same, and a copy
    // it has not brought up to date, or not declared written, would be read as
    // it stands and its stores never looked for. Keyed by hand-out (a number
    // given back and handed out again is another copy), and looked over only
    // when numbers were handed out since the list last looked. Keys: bits 63
    // and 62 set, then the kind in bits 61..59, apart from textures' and the
    // others'.
    //
    // Not every numbered copy: not one nothing named in the last IDLE_FRAMES
    // frames (by a root view, a constant or a fault). Before, every list with
    // such a shader brought all of them up to date: the 1,023 copies of one
    // run, over 4 GB a list, most of the 31 GB a frame asked of the refreshes.
    // shortcut: a shader that reaches a page of an idle copy through a pointer
    // it read (no root view, no constant, no fault: the page has its copy)
    // reads it as it stands; the copy is brought up to date again once
    // something names it.
    auto key = [](size_t kind, uint64_t value) {
        return (size_t(3) << 62) | (kind << 59) | (size_t(value) & ((size_t(1) << 59) - 1));
    };
    struct Look {
        size_t epoch, each;
        bool wanted;
    };
    const Look looks[2] = {{0, 2, true}, {1, 3, writes}};
    for (const Look& look : looks) {
        if (!look.wanted || !vicious_gpu_list_first_use(list, key(look.epoch, m.handed))) continue;
        auto count = [](size_t w, uint64_t bytes) {
            whole_[w].fetch_add(1, RELAXED);
            whole_[w + 1].fetch_add(bytes, RELAXED);
        };
        if (look.each == 2) whole_[W_LISTS].fetch_add(1, RELAXED);
        for (auto& c : m.copies) {
            if (!c || !vicious_gpu_list_first_use(list, key(look.each, c->id))) continue;
            auto [start, len] = c->span();
            if (c->used + IDLE_FRAMES <= m.now) {
                if (look.each == 2) count(W_IDLE, len);
                continue;
            }
            Shadow* s = c->shadow.get();
            if (look.each == 2) {
                count(W_REFRESHED, len);
                const void* arc = shadow_arc(s);
                vicious_gpu_shadow_refresh(s, arc, list, start, len, uint32_t(Who::RtWhole), UINT64_MAX);
                shadow_arc_drop(arc);
            } else if (s->uploaded) {
                // A buffer object the title made for the CPU to write and the
                // GPU to read: that a program storing by address could reach
                // its copy through the directory is not a write of it
                // (counted).
                vicious_gpu_bufobj_directory_declared();
            } else {
                const void* arc = shadow_arc(s);
                vicious_gpu_shadow_gpu_writes(s, arc, list, start, len);
                shadow_arc_drop(arc);
            }
        }
    }
    if (first_read) {
        vicious_gpu_list_keep(list, m.directory.buffer.get());
        vicious_gpu_list_keep(list, m.faults.buffer.get());
    }
    out.directory = m.directory.gpu;
    out.faults = m.faults.gpu;
    out.base = base;
    return true;
}

#ifdef VICIOUS_DIAGNOSTICS
// Whether the directory is in the PC's memory (none before it is made).
std::optional<bool> byaddr_directory_in_pc() {
    switch (directory_on_card_.load(RELAXED)) {
    case 1: return true;
    case 2: return false;
    default: return std::nullopt;
    }
}

// What a program that reads title memory by address may reach, for the
// timing run's report on the slowest programs: the heaps of the directory and
// the fault notes, and the numbered copies by placement (how many, MB), with
// those named this frame apart.
std::string byaddr_where_text() {
    std::lock_guard g(memory_lock_);
    if (!memory_) return "directory not made yet";
    Memory& m = *memory_;
    struct By {
        const char* place;
        uint64_t n, len, n_now, len_now;
    };
    std::vector<By> by;
    for (const auto& c : m.copies) {
        if (!c) continue;
        uint64_t len = c->span().second;
        bool now = c->used == m.now;
        const char* place = c->shadow->placement();
        auto it = std::find_if(by.begin(), by.end(), [&](const By& b) { return std::strcmp(b.place, place) == 0; });
        if (it == by.end()) {
            by.push_back({place, 1, len, now ? 1u : 0u, now ? len : 0});
        } else {
            it->n++;
            it->len += len;
            it->n_now += now ? 1 : 0;
            it->len_now += now ? len : 0;
        }
    }
    std::string copies;
    for (const By& b : by) {
        if (!copies.empty()) copies += ", ";
        copies += std::format("{} {} ({:.1f} MB; named this frame {}, {:.1f} MB)", b.place, b.n, double(b.len) / 1e6,
                              b.n_now, double(b.len_now) / 1e6);
    }
    return std::format("directory {}, fault notes {}, numbered copies by placement: {}",
                       heap_kind(m.directory.buffer.get()), heap_kind(m.faults.buffer.get()), copies);
}

// Copies numbered now, of them named in the last IDLE_FRAMES frames, how many
// can be, and since the last call: numbers given back, pages left without a
// copy for want of a number.
std::tuple<size_t, size_t, uint32_t, uint64_t, uint64_t> byaddr_numbered() {
    size_t now_n = 0, recent = 0;
    {
        std::lock_guard g(memory_lock_);
        if (memory_) {
            uint64_t now = frame_current();
            for (const auto& c : memory_->copies) {
                if (!c) continue;
                now_n++;
                if (c->used + IDLE_FRAMES > now) recent++;
            }
        }
    }
    return {now_n, recent, COPIES, given_back_.exchange(0, RELAXED), no_number_.exchange(0, RELAXED)};
}

// The report's line of title memory by address: the numbered copies and what
// the lists of shaders that read it asked of the refreshes since the last
// call.
void byaddr_report(double frames) {
    {
        std::lock_guard g(memory_lock_);
        if (!memory_) return;
    }
    auto [copies, recent, cap, given, no_number] = byaddr_numbered();
    std::array<uint64_t, 5> w{};
    for (size_t i = 0; i < 5; i++) w[i] = whole_[i].exchange(0, RELAXED);
    auto per = [&](uint64_t v) { return double(v) / frames; };
    auto mb = [&](uint64_t v) { return double(v) / frames / double(1 << 20); };
    logf(Level::Debug, TARGET,
         "  title memory by address: numbered copies {} of {}, {} of them named in the last {} frames; per frame "
         "{:.1f} numbers given back, {:.1f} pages left without a copy for want of a number, {:.1f} lists looked over "
         "the numbered copies and brought {:.0f} copies up to date ({:.1f} MB), left out {:.0f} named by none in the "
         "last {} frames ({:.1f} MB)",
         copies, cap, recent, IDLE_FRAMES, per(given), per(no_number), per(w[W_LISTS]), per(w[W_REFRESHED]),
         mb(w[W_REFRESHED + 1]), per(w[W_IDLE]), IDLE_FRAMES, mb(w[W_IDLE + 1]));
}
#endif

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// The draw state's ready (memory::ready): 1 and out filled, or 0 (the draw is
// dropped).
int32_t vicious_gpu_byaddr_ready(const void* list, const void* heap, const uint64_t* addresses, size_t n_addresses,
                                 const uint32_t* constants, size_t n_constants, int32_t writes,
                                 vicious_gpu_byaddr_ready_out* out) {
    return byaddr_ready(list, heap, {addresses, n_addresses}, {constants, n_constants}, writes != 0, *out) ? 1 : 0;
}

#ifdef VICIOUS_DIAGNOSTICS

void vicious_gpu_byaddr_report(double frames) { byaddr_report(frames); }
#endif

}  // extern "C"
