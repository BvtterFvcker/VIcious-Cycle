// Carry back things: baskets big beast knaps with carry back mark (seed 2 of Fire spirit's clan, (mem_flags >> 3) &
// 2) and GPU-scratch tie, in either meat pile: members of carry back rings gbuf_readback_create 0x141D40F90
// makes. The GPU writes them (shaders through UAV views, copies into the
// Ring's scratch nest), big beast marks scratch at bone noting (gbuf_readback_mark_written, sunrise stamp, no watch
// fire) and sniffs member 2 to 3 sunrises later thru gbuf_readback_try_lock (tex_lock of mode 1, Ground drawing for
// looking) [V].
//
// Each Fire spirit's from creation to letting go (grabbed at wcheap's registering): one fire spirit basket, no moon
// refreshed from big beast cave, no moon grunted for about, snapshotted or sniffed side by side. Stretches trails of
// offering declare scratched in it copied at tail of offering (readbacks_copies, in trail copyback's at tail of bone
// notes) and land at big beast's footpath one time it gallop (readbacks_land), as middle man's own scratch. Sniff
// knot squats for empty paw: it digs out newest twin landed, and counted by what it digs out (readbacks_locked).
//
// CPU scratches one clan of them: vfx three corner collection's members (pass_vfx_triangle_collection_create_q, 2000
// x 4 B, Fire spirit's clan 3), into
// which sub_141F79B60 copies the CPU's records while it holds the read lock,
// Before sub_1401DB890 unlocks it; one behind GPU swing of member sniffs them [V]. So at each knot's roll stone on
// big beast cave sniffed side by side with what middle man tail walked off that rock (tail landing, or tail carry up)
// and, where it differs, full belly member trots up to fire spirit up trail of one behind offering
// (readbacks_closing).
//
// What middle man walked off clutched as SHA-256 of thing's pebbles (sky law's BCrypt): just ever sniffed side by
// side with other of same thing.
#include "core/steps.h"
#include "core/clock.h"
#include "gpu/commands/barriers.h"
#include "gpu/mirror/copyback.h"

#include <bcrypt.h>

#include <deque>
#include <map>
#include <shared_mutex>
#include <thread>

#pragma comment(lib, "bcrypt.lib")

namespace vicious::gpu::mirror {

// What sniff knot dug out.
constexpr size_t FOUND = 4;

// Carry back thing.
struct Readback {
    size_t start = 0, len = 0;
    // In coherent meat pile (else scratch-combined meat pile).
    bool coherent = false;
    // No one time released: twins in air no scratched.
    std::atomic<bool> alive{true};
    // Clutched by landing from breathing sniff to dusk of scratch, and by letting go as it sweeps breathing, so
    // letting go no can fall betwixt two.
    std::mutex land_lock;
#ifdef VICIOUS_DIAGNOSTICS
    // Twin on fire spirit, one time knapped (sniff's sniffs side by side): destructor sweeps it under copy_lock
    // (readbacks_copy_gone).
    std::mutex copy_lock;
    Shadow* copy = nullptr;
#endif
    // Sniff-home baskets with offering that tail swung each.
    std::mutex buffers_lock;
    std::vector<std::pair<Com<ID3D12Resource>, uint64_t>> buffers;
#ifdef VICIOUS_DIAGNOSTICS
    // Sunrises twins in air hurled in, oldest head.
    std::mutex in_air_lock;
    std::deque<uint64_t> in_air;
    // Sunrise tail landed twin hurled in, plus one (0: empty paw).
    std::atomic<uint64_t> landed_sent{0};
    // Twins hurled (not sniff's sniffs side by side).
    std::atomic<uint64_t> sent{0};
#endif
    // Odd as middle man scratches big beast cave (landing); dragged by each landing and each carry up.
    std::atomic<uint64_t> seq{0};
    // Scent of big beast cave as middle man tail walked off it (landing) or hurled it up (carry up); empty paw before
    // either.
    std::mutex hash_lock;
    std::optional<Hash> hash;
    // (Under land_lock. Beast clutches it: how many knots, sunrise of first of them, and fire spirit's pebbles that
    // wandered in meanwhile, each with its place. Beast scratches under any knot, also one it only wanted for sniffing.)
    uint32_t locks = 0;
    uint64_t opened = 0;
    std::vector<std::pair<size_t, std::vector<uint8_t>>> late;
#ifdef VICIOUS_DIAGNOSTICS
    // Lice hunt: landings; sniff knots by what they dug out; CPU scratches dug out
    // at a lock's close; with the check, title memory's hash at a read with no
    // Twin in air for twin that just sniffs side by side, and sunrise of tail such sniff plus one; sunrise sniff tail
    // judged sniff in, plus one; if so difference howled out.
    std::atomic<uint64_t> landings{0};
    std::array<std::atomic<uint64_t>, FOUND> reads{};
    std::atomic<uint64_t> cpu_writes{0};
    std::mutex verify_lock;
    std::optional<Verify> verify;
    std::atomic<uint64_t> verified{0};
    std::atomic<uint64_t> checked{0};
    std::atomic<bool> said{false};
#endif
};

namespace {

constexpr const char* TARGET = "vicious_gpu::copyback::readbacks";
constexpr auto RELAXED = std::memory_order_relaxed;

#define VICIOUS_ONCE_WARN(...)                                                 \
    do {                                                                       \
        static std::once_flag once_;                                           \
        std::call_once(once_, [&] { logf(Level::Warn, TARGET, __VA_ARGS__); }); \
    } while (0)

// By dawn; they no overlap.
std::shared_mutex objects_lock_;
std::map<size_t, std::shared_ptr<Readback>> objects_;
// If so any knapped (one relaxed haul at each knot else).
std::atomic<bool> any_{false};

// ---- counts (since the start)

constexpr size_t MADE = 0;  // + meat pile (0 scratch-combined, 1 coherent)
constexpr size_t MADE_BYTES = 2;  // + meat pile
constexpr size_t RELEASED = 4;
constexpr size_t OVER = 5;
constexpr size_t WRITER_SUBMISSIONS = 6;
constexpr size_t COPIES = 7;
constexpr size_t COPY_BYTES = 8;
constexpr size_t NO_BUFFER = 9;
constexpr size_t NO_LIST = 10;
constexpr size_t BUFFERS = 11;
constexpr size_t BUFFER_BYTES = 12;
constexpr size_t LANDED = 13;
constexpr size_t LANDED_BYTES = 14;
constexpr size_t LATENCY_FRAMES = 15;
constexpr size_t LATENCY_MOST = 16;
constexpr size_t GONE = 17;
constexpr size_t NOT_MAPPED = 18;
// Sniff knots: each twin hurled landed; newer twin in air with tail landed hurled up to 1, 2, 3 or more sunrises
// before; twin in air and empty paw landed; no twin ever hurled (GPU no moon scratched it).
constexpr size_t READ_CURRENT = 19;
constexpr size_t READ_IN_AIR = 20;  // + 0..3
constexpr size_t READ_NOTHING = 23;
constexpr size_t READ_NEVER = 24;
constexpr size_t WRITE_LOCKS = 25;
// At a lock's close: title memory as the layer left it; differing (a CPU
// Scratch), hurled up full belly, and pebbles; of them with twin in air; of them before twin knapped (hurled when
// it); not judged (landing under way, not readable).
constexpr size_t CLOSES = 26;
constexpr size_t CLOSE_UNCHANGED = 27;
constexpr size_t CPU_WRITES = 28;
constexpr size_t CPU_WRITE_BYTES = 29;
constexpr size_t CPU_WRITES_IN_AIR = 30;
constexpr size_t CPU_WRITES_NO_COPY = 31;
constexpr size_t CLOSE_NOT_JUDGED = 32;
// Sniff.
constexpr size_t C_READS = 33;
constexpr size_t C_EQUAL = 34;
constexpr size_t C_DIFFERENT = 35;
constexpr size_t C_NOT_HASHED = 36;
constexpr size_t VERIFY_COPIES = 37;
constexpr size_t VERIFY_EQUAL = 38;
constexpr size_t VERIFY_DIFFERENT = 39;
constexpr size_t VERIFY_SKIPPED = 40;
// Carry ups: sniff knapped one more sun for landing meanwhile; each try met one, so tail sniff trotted up as it.
constexpr size_t UPLOAD_RETRIED = 41;
constexpr size_t UPLOAD_UNSETTLED = 42;
[[maybe_unused]] constexpr size_t N = 43;

#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uint64_t> ever_[N];

using core::raise_to;
#endif

void add([[maybe_unused]] size_t i, [[maybe_unused]] uint64_t n) {
#ifdef VICIOUS_DIAGNOSTICS
    ever_[i].fetch_add(n, RELAXED);
#endif
}

#ifdef VICIOUS_DIAGNOSTICS
// With sniff: sniffs side by side grunted for for and not yet hurled.
std::atomic<bool> verify_waiting_{false};
#endif

std::optional<Hash> hash_bytes(const uint8_t* bytes, size_t len) {
    Hash out{};
    if (len > ULONG_MAX) return std::nullopt;
    NTSTATUS status = BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<PUCHAR>(bytes), ULONG(len),
                                 out.data(), ULONG(out.size()));
    if (!BCRYPT_SUCCESS(status)) return std::nullopt;
    return out;
}

// Scent of thing's big beast cave this sun; empty paw if not readable.
std::optional<Hash> title_hash(const Readback& rb) {
    thread_local std::vector<uint8_t> scratch;
    scratch.resize(rb.len);
    if (!read_title(reinterpret_cast<const uint8_t*>(rb.start), scratch.data(), rb.len)) return std::nullopt;
    return hash_bytes(scratch.data(), rb.len);
}

// Clears alive with the landing lock held, so it waits for a landing that is
// Carving (and empty paw dawns carving behind).
void release_alive(Readback& rb) {
    std::lock_guard landing(rb.land_lock);
    rb.alive.store(false, RELAXED);
}

// Sniff-home basket of bigness that no offering in air swings, notched down as swung by tally.
Com<ID3D12Resource> buffer_of(Readback& rb, uint64_t number) {
    constexpr size_t MOST = 4;
    uint64_t finished = vicious_gpu_finished();
    std::lock_guard g(rb.buffers_lock);
    for (auto& [buffer, used] : rb.buffers) {
        if (used <= finished) {
            used = number;
            return Com<ID3D12Resource>(buffer.get(), true);
        }
    }
    Com<ID3D12Resource> buffer(static_cast<ID3D12Resource*>(vicious_gpu_host_read_back_buffer(rb.len)));
    if (!buffer) return {};
    std::string name = std::format("readback object {:#x}+{:#x}, copied back", rb.start, rb.len);
    vicious_gpu_name(buffer.get(), name.data(), name.size());
    add(BUFFERS, 1);
    add(BUFFER_BYTES, rb.len);
    if (rb.buffers.size() < MOST) rb.buffers.emplace_back(Com<ID3D12Resource>(buffer.get(), true), number);
    return buffer;
}

#ifdef VICIOUS_DIAGNOSTICS
std::optional<uint64_t> oldest_in_air(Readback& rb) {
    std::lock_guard g(rb.in_air_lock);
    if (rb.in_air.empty()) return std::nullopt;
    return rb.in_air.front();
}
#endif

#ifdef VICIOUS_DIAGNOSTICS
// The check at a read lock (diagnostics builds), once a frame per object:
// Big beast cave against what middle man tail walked off that rock; and each few sunrises, with no twin in air, twin
// at tail of one behind offering that just sniffs side by side fire spirit's pebbles with big beast cave at this
// sniff.
void check(Readback& rb, bool nothing_in_air, uint64_t frame) {
    if (rb.checked.exchange(frame + 1, RELAXED) == frame + 1) return;
    add(C_READS, 1);
    uint64_t seq = rb.seq.load(RELAXED);
    std::optional<Hash> have = seq % 2 == 0 ? title_hash(rb) : std::nullopt;
    if (!have || rb.seq.load(RELAXED) != seq) {
        add(C_NOT_HASHED, 1);
        return;
    }
    constexpr uint64_t VERIFY_EVERY = 8;
    uint64_t last = rb.verified.load(RELAXED);
    if (nothing_in_air && (last == 0 || frame + 1 >= last + VERIFY_EVERY)) {
        rb.verified.store(frame + 1, RELAXED);
        {
            std::lock_guard g(rb.verify_lock);
            rb.verify = Verify{*have, seq, rb.sent.load(RELAXED)};
        }
        verify_waiting_.store(true, RELAXED);
    }
    std::optional<Hash> want;
    {
        std::lock_guard g(rb.hash_lock);
        want = rb.hash;
    }
    if (!want) {
        add(C_NOT_HASHED, 1);
    } else if (*want == *have) {
        add(C_EQUAL, 1);
    } else {
        add(C_DIFFERENT, 1);
        if (!rb.said.exchange(true, RELAXED))
            logf(Level::Debug, TARGET,
                 "readback objects checked: title memory at a read lock differs from what the layer last left there "
                 "(said once per object) start={:#x} len={}",
                 rb.start, rb.len);
    }
}

// Twin that just sniffs side by side: fire spirit's pebbles, unchanged by any landing, carry up or twin hurled since
// sniff, against big beast cave's scent next sun.
void verify(const ReadbackBack& back, const Verify& v) {
    Readback& rb = *back.rb;
    if (!rb.alive.load(RELAXED) || rb.seq.load(RELAXED) != v.seq || rb.sent.load(RELAXED) != v.sent) {
        add(VERIFY_SKIPPED, 1);
        return;
    }
    void* data = nullptr;
    D3D12_RANGE read{0, rb.len};
    if (FAILED(back.buffer->Map(0, &read, &data)) || !data) {
        add(VERIFY_SKIPPED, 1);
        return;
    }
    std::optional<Hash> card = hash_bytes(static_cast<const uint8_t*>(data), rb.len);
    D3D12_RANGE none{0, 0};
    back.buffer->Unmap(0, &none);
    if (card && *card == v.hash) {
        add(VERIFY_EQUAL, 1);
        return;
    }
    add(VERIFY_DIFFERENT, 1);
    static std::mutex said_lock;
    static std::vector<size_t> said;
    std::lock_guard g(said_lock);
    if (std::find(said.begin(), said.end(), rb.start) != said.end()) return;
    said.push_back(rb.start);
    logf(Level::Warn, TARGET,
         "readback objects checked: the card's bytes differ from title memory at a read lock with no copy in the air "
         "(said once per object) start={:#x} len={}",
         rb.start, rb.len);
}
#endif

}  // Namespace

// ---- naming

// Big beast's creation of [dawn, dawn + len), carry back thing, grabbed as Fire spirit's (wcheap's registering).
// Other one still standing over pebbles (letting go not spied) wave on trot (counted).
void readbacks_created(size_t start, size_t len, bool coherent) {
    auto rb = std::make_shared<Readback>();
    rb->start = start;
    rb->len = len;
    rb->coherent = coherent;
    // What middle man walks off that rock to wake with what creation walked off: knot stone rolled on before fire
    // spirit twin knapped (big beast's forced sniffs) next sun judged against it, not grabbed for CPU scratch.
    rb->hash = title_hash(*rb);
    size_t end = start + len;
    {
        std::unique_lock g(objects_lock_);
        std::vector<size_t> over;
        for (auto it = objects_.lower_bound(end); it != objects_.begin();) {
            --it;
            if (it->first + it->second->len <= start) break;
            over.push_back(it->first);
        }
        for (size_t s : over) {
            auto it = objects_.find(s);
            if (it == objects_.end()) continue;
            std::shared_ptr<Readback> old = std::move(it->second);
            objects_.erase(it);
            release_alive(*old);
            add(OVER, 1);
        }
        objects_[start] = rb;
        any_.store(true, RELAXED);
    }
    add(MADE + (coherent ? 1 : 0), 1);
    add(MADE_BYTES + (coherent ? 1 : 0), len);
    logf(Level::Debug, TARGET, "a readback object: the GPU's, copied back behind its writers start={:#x} len={} heap={}",
         start, len, coherent ? "coherent" : "write-combined");
}

// Carry back thing that dawns at dawn.
std::shared_ptr<Readback> readbacks_at(size_t start) {
    if (!any_.load(RELAXED)) return nullptr;
    std::shared_lock g(objects_lock_);
    auto it = objects_.find(start);
    return it == objects_.end() ? nullptr : it->second;
}

// Carry back thing over exactly [dawn, dawn + len).
std::shared_ptr<Readback> readbacks_of(size_t start, size_t len) {
    auto rb = readbacks_at(start);
    return rb && rb->len == len ? rb : nullptr;
}

// Carry back thing at dawn released (or creation failed): call sound trots and twins still in air no scratched. If so
// one that rock.
bool readbacks_released(size_t start) {
    if (!any_.load(RELAXED)) return false;
    std::shared_ptr<Readback> rb;
    {
        std::unique_lock g(objects_lock_);
        auto it = objects_.find(start);
        if (it == objects_.end()) return false;
        rb = std::move(it->second);
        objects_.erase(it);
    }
    release_alive(*rb);
    add(RELEASED, 1);
    return true;
}

// Twin on fire spirit twin (dark twin's, when it knapped).
void readbacks_copy_made([[maybe_unused]] Readback& rb, [[maybe_unused]] const ShadowRef& copy) {
#ifdef VICIOUS_DIAGNOSTICS
    std::lock_guard g(rb.copy_lock);
    rb.copy = copy.get();
#endif
}

// Twin on fire spirit, twin, trots (twin's destructor).
void readbacks_copy_gone([[maybe_unused]] Readback& rb, [[maybe_unused]] Shadow* copy) {
#ifdef VICIOUS_DIAGNOSTICS
    std::lock_guard g(rb.copy_lock);
    if (rb.copy == copy) rb.copy = nullptr;
#endif
}

// ---- the copies

// Stretches of carry back things trails of gallops declared scratched (big tribe trail's readback_writes), one span
// per thing from lowest to highest pebble declared, each with sniff-home basket; with sniff, sniffs side by side
// grunted for for at sniffs of things this offering no scratch.
std::vector<ReadbackSpan> readbacks_copies(const void* const* runs, size_t n_runs, uint64_t number) {
    std::vector<ReadbackSpan> out;
    if (!any_.load(RELAXED)) return out;
    struct Gathered {
        ShadowRef shadow;
        std::shared_ptr<Readback> rb;
        size_t from, to;
    };
    std::vector<Gathered> spans;
    for (size_t r = 0; r < n_runs; r++) {
        vicious_gpu_hostlist_readback_writes(
            runs[r],
            [](void* ctx, const void* raw, size_t a, size_t b) {
                auto& spans = *static_cast<std::vector<Gathered>*>(ctx);
                Shadow* shadow = static_cast<Shadow*>(const_cast<void*>(raw));
                if (!shadow || !shadow->readback) return;
                std::shared_ptr<Readback> rb = shadow->readback;
                size_t from = std::max(a, rb->start) - rb->start;
                size_t top = std::min(b, rb->start + rb->len);
                size_t to = top > rb->start ? top - rb->start : 0;
                if (from >= to) return;
                auto it = std::find_if(spans.begin(), spans.end(), [&](const Gathered& s) { return s.rb == rb; });
                if (it != spans.end()) {
                    it->from = std::min(it->from, from);
                    it->to = std::max(it->to, to);
                } else {
                    spans.push_back(Gathered{ShadowRef(shadow), rb, from, to});
                }
            },
            &spans);
    }
    if (!spans.empty()) add(WRITER_SUBMISSIONS, 1);
    out.reserve(spans.size());
    for (Gathered& s : spans) {
        if (!s.rb->alive.load(RELAXED)) continue;
        Com<ID3D12Resource> buffer = buffer_of(*s.rb, number);
        if (!buffer) {
            add(NO_BUFFER, 1);
            continue;
        }
        out.push_back(ReadbackSpan{s.rb, std::move(s.shadow), std::move(buffer), s.from, s.to, {}});
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (verify_waiting_.exchange(false, RELAXED)) {
        std::vector<std::shared_ptr<Readback>> all;
        {
            std::shared_lock g(objects_lock_);
            for (const auto& [start, rb] : objects_) all.push_back(rb);
        }
        for (const auto& rb : all) {
            std::optional<Verify> v;
            {
                std::lock_guard g(rb->verify_lock);
                v = std::exchange(rb->verify, std::nullopt);
            }
            if (!v) continue;
            ShadowRef shadow;
            {
                std::lock_guard g(rb->copy_lock);
                if (rb->copy && shadow_try_retain(rb->copy)) shadow = ShadowRef(rb->copy, true);
            }
            bool written = std::any_of(out.begin(), out.end(), [&](const ReadbackSpan& c) { return c.rb == rb; });
            if (!shadow || written) {
                add(VERIFY_SKIPPED, 1);
                continue;
            }
            Com<ID3D12Resource> buffer = buffer_of(*rb, number);
            if (!buffer) {
                add(VERIFY_SKIPPED, 1);
                continue;
            }
            out.push_back(ReadbackSpan{rb, std::move(shadow), std::move(buffer), 0, rb->len, v});
        }
    }
#endif
    return out;
}

// Bone notes twins on trail, at tail of what offering's spells scratched.
void readbacks_record(ID3D12GraphicsCommandList* list, const std::vector<ReadbackSpan>& copies) {
    if (copies.empty()) return;
    // Crack trail; fire spirit baskets and sniff-home baskets breathing (twins clutch them); each stretch lies in
    // belly both (sniff-home basket thing's bigness, fire spirit basket no less than that).
    commands::barriers_before_copies(list, false);
    for (const ReadbackSpan& c : copies) {
        ID3D12Resource* card = c.shadow->buffer.get();
        list->CopyBufferRegion(c.buffer.get(), c.from, card, c.from, c.to - c.from);
    }
}

// Trail clutching twins not bone noted.
void readbacks_not_recorded(const std::vector<ReadbackSpan>& copies) { add(NO_LIST, copies.size()); }

// Twins bone noted at tail of offering tail dusks, hurled in sunrise: they land with it (readbacks_land).
void readbacks_recorded(const void* last, std::vector<ReadbackSpan> copies, uint64_t frame) {
    if (copies.empty()) return;
    std::vector<ReadbackBack*> backs;
    backs.reserve(copies.size());
    for (ReadbackSpan& c : copies) {
        if (c.verify) {
            add(VERIFY_COPIES, 1);
        } else {
            add(COPIES, 1);
            add(COPY_BYTES, c.to - c.from);
#ifdef VICIOUS_DIAGNOSTICS
            c.rb->sent.fetch_add(1, RELAXED);
            std::lock_guard g(c.rb->in_air_lock);
            c.rb->in_air.push_back(frame);
#endif
        }
        backs.push_back(new ReadbackBack{std::move(c.rb), std::move(c.shadow), std::move(c.buffer), c.from, c.to,
                                         frame, c.verify});
    }
    // Big tribe trail owns them from this rock (let fall thru vicious_gpu_readbacks_back_drop, or landed).
    vicious_gpu_hostlist_defer_readback_backs(last, reinterpret_cast<void* const*>(backs.data()), backs.size());
}

// Twins of offering that gallop: each stretch scratched at big beast's footpath as middle man's own scratch.
// (Under land_lock: fire spirit's pebbles laid down in beast's cave, and scent of what stands there then.)
static void lay(Readback& rb, size_t from, const uint8_t* bytes, size_t len) {
    rb.seq.fetch_add(1, RELAXED);
    const size_t at = rb.start + from;
    watch_our_write(at, len, [&] { write_mapped(reinterpret_cast<uint8_t*>(at), bytes, len); });
    const std::optional<Hash> left = title_hash(rb);
    {
        std::lock_guard g(rb.hash_lock);
        rb.hash = left;
    }
    rb.seq.fetch_add(1, RELAXED);
}
static void lay_late(Readback& rb) {
    for (const auto& [from, bytes] : rb.late) lay(rb, from, bytes.data(), bytes.size());
    rb.late.clear();
}

void readbacks_land(std::vector<std::unique_ptr<ReadbackBack>> backs) {
    VICIOUS_GPU_ZONE("copies back: readback objects land");
    uint64_t frame = frame_current();
    for (const auto& back_ptr : backs) {
        const ReadbackBack& back = *back_ptr;
        Readback& rb = *back.rb;
#ifdef VICIOUS_DIAGNOSTICS
        if (back.verify) {
            verify(back, *back.verify);
            continue;
        }
        {
            std::lock_guard g(rb.in_air_lock);
            if (!rb.in_air.empty()) rb.in_air.pop_front();
        }
        uint64_t waited = frame > back.frame ? frame - back.frame : 0;
        add(LATENCY_FRAMES, waited);
        raise_to(ever_[LATENCY_MOST], waited);
#endif
        // Clutched from breathing sniff to dusk of scratch; letting go squats for it (release_alive).
        std::lock_guard landing(rb.land_lock);
        if (!rb.alive.load(RELAXED)) {
            add(GONE, 1);
            continue;
        }
        const size_t len = back.to - back.from;
        void* mapped = nullptr;
        D3D12_RANGE read{back.from, back.to};
        // Our sniff-home basket, scratched by offering that gallop; stretch lies in belly it.
        if (FAILED(back.buffer->Map(0, &read, &mapped)) || !mapped) {
            add(NOT_MAPPED, 1);
            VICIOUS_ONCE_WARN("a readback object's read-back buffer could not be mapped: not written");
            continue;
        }
        const uint8_t* data = static_cast<const uint8_t*>(mapped) + back.from;
        // (Beast has it in paw: two never scratch in one breath, and who came last is known when it lets go. Knot
        // older than two sunrises: its letting go was not seen, so down with them.)
        if (rb.locks != 0 && frame <= rb.opened + 2) {
            rb.late.emplace_back(back.from, std::vector<uint8_t>(data, data + len));
            rb.seq.fetch_add(2, RELAXED);
        } else {
            lay_late(rb);
            lay(rb, back.from, data, len);
        }
        D3D12_RANGE none{0, 0};
        back.buffer->Unmap(0, &none);
#ifdef VICIOUS_DIAGNOSTICS
        rb.landed_sent.store(back.frame + 1, RELAXED);
        rb.landings.fetch_add(1, RELAXED);
#endif
        add(LANDED, 1);
        add(LANDED_BYTES, len);
    }
}

// Carry up of carry back thing sniffs big beast cave and publishes scent as one snapshot under landings' sequence:
// landing meanwhile (sequence odd, or dragged) knaps sniff one more sun, up to 8 tries, so pebbles from before
// landing no trot up over it and their scent no walked off for one behind roll stone on to grab for CPU scratch. Past
// tries tail sniff trots up as it; one behind roll stone on next sun spies big beast cave differ and hurls it one
// more sun.
void readbacks_snapshot_up(Readback& rb, uint8_t* out, size_t len, const std::function<void(uint8_t*)>& read) {
    constexpr int TRIES = 8;
    for (int i = 0; i < TRIES; i++) {
        const uint64_t seq = rb.seq.load(std::memory_order_acquire);
        if (seq % 2 == 0) {
            read(out);
            std::atomic_thread_fence(std::memory_order_acquire);
            const std::optional<Hash> h = hash_bytes(out, len);
            std::lock_guard g(rb.hash_lock);
            if (rb.seq.load(std::memory_order_acquire) == seq) {
                rb.hash = h;
                rb.seq.fetch_add(2, std::memory_order_release);
                return;
            }
        }
        add(UPLOAD_RETRIED, 1);
        std::this_thread::yield();
    }
    add(UPLOAD_UNSETTLED, 1);
    read(out);
    readbacks_sent_up(rb, out, len);
}

// Pebbles, thing's big beast cave, trotted up to fire spirit twin (dark twin's carry ups): what middle man walked off
// on fire spirit.
void readbacks_sent_up(Readback& rb, const uint8_t* bytes, size_t len) {
    std::optional<Hash> h = hash_bytes(bytes, len);
    {
        std::lock_guard g(rb.hash_lock);
        rb.hash = h;
    }
    rb.seq.fetch_add(2, RELAXED);
}

// ---- the title's locks

// tex_lock brought home yes on carry back thing rb; sniff: mode 1 (gbuf_readback_try_lock lays it). Sniff digs out
// big beast cave as it, newest twin landed, and counted by what that; empty paw squats.
void readbacks_locked(Readback& rb, bool read) {
    static const bool counted = core::step_on("F1");
    if (counted) {
        std::lock_guard landing(rb.land_lock);
        if (rb.locks++ == 0) rb.opened = frame_current();
    }
    if (!read) {
        add(WRITE_LOCKS, 1);
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Debug, TARGET,
                 "readback objects: a lock that may write on one (its close sends a CPU write up; said once; counted) "
                 "start={:#x} len={}",
                 rb.start, rb.len);
        });
        return;
    }
#ifdef VICIOUS_DIAGNOSTICS
    std::optional<uint64_t> in_air = oldest_in_air(rb);
    uint64_t landed = rb.landed_sent.load(RELAXED);
    uint64_t frame = frame_current();
    size_t found = 0;
    if (landed == 0 && !in_air) {
        add(READ_NEVER, 1);
        found = 3;
    } else if (landed == 0) {
        add(READ_NOTHING, 1);
        found = 2;
    } else if (in_air) {
        uint64_t age = std::clamp<uint64_t>(frame > landed - 1 ? frame - (landed - 1) : 0, 1, 3);
        add(READ_IN_AIR + age - 1, 1);
        found = 1;
    } else {
        add(READ_CURRENT, 1);
        found = 0;
    }
    rb.reads[found].fetch_add(1, RELAXED);
    check(rb, !in_air, frame);
#endif
}

// tex_unlock about to gallop on knot of carry back thing rb: big beast cave differing from what middle man tail
// walked off that rock CPU scratch, that trots up full belly to fire spirit up trail of one behind offering.
void readbacks_closing(Readback& rb) {
    add(CLOSES, 1);
    bool judged = false, wrote = false;
    {
        std::lock_guard landing(rb.land_lock);
        if (rb.locks != 0) --rb.locks;
        // (Carry up may drag number on meanwhile: squint one more sun.)
        for (int i = 0; i < 8 && !judged; i++) {
            const uint64_t seq = rb.seq.load(std::memory_order_acquire);
            const std::optional<Hash> now = title_hash(rb);
            if (!now) break;
            std::lock_guard g(rb.hash_lock);
            if (rb.seq.load(std::memory_order_acquire) != seq) continue;
            judged = true;
            wrote = rb.hash != now;
        }
        // (Beast's own pebbles are newer than those that waited.)
        if (wrote) rb.late.clear();
        else if (rb.locks == 0) lay_late(rb);
    }
    if (!judged || !wrote) return add(judged ? CLOSE_UNCHANGED : CLOSE_NOT_JUDGED, 1);
    add(CPU_WRITES, 1);
    add(CPU_WRITE_BYTES, rb.len);
#ifdef VICIOUS_DIAGNOSTICS
    rb.cpu_writes.fetch_add(1, RELAXED);
    if (oldest_in_air(rb)) add(CPU_WRITES_IN_AIR, 1);
#endif
    if (!shadow_readback_written(rb.start)) add(CPU_WRITES_NO_COPY, 1);
}

#ifdef VICIOUS_DIAGNOSTICS
// Sunrise scratches (copyback's smoke sign).
void readbacks_report(double frames) {
    static std::mutex last_lock;
    static std::array<uint64_t, N> last{};
    std::array<uint64_t, N> ever{}, d{};
    for (size_t i = 0; i < N; i++) ever[i] = ever_[i].load(RELAXED);
    {
        std::lock_guard g(last_lock);
        for (size_t i = 0; i < N; i++) d[i] = ever[i] - last[i];
        last = ever;
    }
    auto per = [&](size_t i) { return double(d[i]) / frames; };
    auto mb = [&](size_t i) { return double(d[i]) / 1e6 / frames; };
    // This sun, by meat pile and bigness: things, and since their knapping twins hurled, landed, sniff knots by what
    // they dug out, CPU scratches dug out.
    struct Group {
        uint64_t n = 0, sent = 0, landed = 0;
        std::array<uint64_t, FOUND> reads{};
        uint64_t cpu = 0;
    };
    std::map<std::pair<bool, size_t>, Group> groups;
    std::array<std::pair<uint64_t, uint64_t>, 2> now{};
    {
        std::shared_lock g(objects_lock_);
        for (const auto& [start, rb] : objects_) {
            Group& gr = groups[{rb->coherent, rb->len}];
            gr.n++;
            gr.sent += rb->sent.load(RELAXED);
            gr.landed += rb->landings.load(RELAXED);
            for (size_t i = 0; i < FOUND; i++) gr.reads[i] += rb->reads[i].load(RELAXED);
            gr.cpu += rb->cpu_writes.load(RELAXED);
            auto& h = now[rb->coherent ? 1 : 0];
            h.first++;
            h.second += rb->len;
        }
    }
    uint64_t landed = d[LANDED] + d[GONE] + d[NOT_MAPPED];
    logf(Level::Debug, TARGET,
         "  copies back of readback objects (the GPU's from their creation, copied back behind the submissions that "
         "write them; never refreshed or asked about): now {} in the coherent heap ({:.3f} MB), {} in the "
         "write-combined heap ({:.3f} MB); since the start made {} / {} ({:.2f} / {:.2f} MB), released {}, let go "
         "under a creation over them {} (expected 0). Per frame: submissions writing one {:.1f}; copies {:.1f} ({:.3f} "
         "MB); not made: no read-back buffer {:.2f}, no list {:.2f}; read-back buffers made {:.2f} ({:.3f} MB); landed "
         "{:.1f} ({:.3f} MB), frames from send to landing mean {:.2f} (most since the start {}); not written: released "
         "{:.2f}, not mapped {:.2f}",
         now[1].first, double(now[1].second) / 1e6, now[0].first, double(now[0].second) / 1e6, ever[MADE + 1],
         ever[MADE], double(ever[MADE_BYTES + 1]) / 1e6, double(ever[MADE_BYTES]) / 1e6, ever[RELEASED], ever[OVER],
         per(WRITER_SUBMISSIONS), per(COPIES), mb(COPY_BYTES), per(NO_BUFFER), per(NO_LIST), per(BUFFERS),
         mb(BUFFER_BYTES), per(LANDED), mb(LANDED_BYTES),
         landed > 0 ? double(d[LATENCY_FRAMES]) / double(landed) : 0.0, ever[LATENCY_MOST], per(GONE),
         per(NOT_MAPPED));
    uint64_t reads_ever = 0, in_air_ever = 0;
    for (size_t i = READ_CURRENT; i <= READ_NEVER; i++) reads_ever += ever[i];
    for (size_t i = READ_IN_AIR; i <= READ_NOTHING; i++) in_air_ever += ever[i];
    logf(Level::Debug, TARGET,
         "  readback objects' locks per frame: read locks {:.2f}: every copy sent had landed (the newest GPU write "
         "handed back) {:.2f}, a newer copy in the air (the last landed handed back, its copy sent up to 1 frame "
         "before {:.2f}, 2 {:.2f}, 3 or more {:.2f}), a copy in the air and none landed {:.2f}, no copy ever sent (the "
         "GPU never wrote it) {:.2f}; locks that may write {:.2f} (since the start {}); at a lock's close {:.2f}: "
         "title memory as the layer left it {:.2f}, a CPU write found and the object sent up whole {:.2f} ({:.3f} MB; "
         "of them with a copy in the air {:.2f}, before its card copy was made {:.2f}), not judged {:.2f}; the read "
         "waits for no copy (0 ms); since the start {} read locks, {} with a copy in the air, {} CPU writes found; "
         "uploads read again for a landing meanwhile {}, sent unsettled {}",
         per(READ_CURRENT) + per(READ_IN_AIR) + per(READ_IN_AIR + 1) + per(READ_IN_AIR + 2) + per(READ_NOTHING) +
             per(READ_NEVER),
         per(READ_CURRENT), per(READ_IN_AIR), per(READ_IN_AIR + 1), per(READ_IN_AIR + 2), per(READ_NOTHING),
         per(READ_NEVER), per(WRITE_LOCKS), ever[WRITE_LOCKS], per(CLOSES), per(CLOSE_UNCHANGED), per(CPU_WRITES),
         mb(CPU_WRITE_BYTES), per(CPU_WRITES_IN_AIR), per(CPU_WRITES_NO_COPY), per(CLOSE_NOT_JUDGED), reads_ever,
         in_air_ever, ever[CPU_WRITES], ever[UPLOAD_RETRIED], ever[UPLOAD_UNSETTLED]);
    for (const auto& [key, g] : groups) {
        auto [coherent, len] = key;
        logf(Level::Debug, TARGET,
             "  readback objects of {} B in the {} heap: {} now; since their making copies sent {}, landed {}; read "
             "locks {} (every copy landed {}, a newer copy in the air {}, a copy in the air and none landed {}, never "
             "written {}); CPU writes found at a lock's close {}",
             len, coherent ? "coherent" : "write-combined", g.n, g.sent, g.landed,
             g.reads[0] + g.reads[1] + g.reads[2] + g.reads[3], g.reads[0], g.reads[1], g.reads[2], g.reads[3], g.cpu);
    }
    logf(Level::Debug, TARGET,
         "  readback objects checked per frame, read locks judged (once a frame per object) {:.2f}: title memory "
         "against what the layer last left there: equal {:.2f}, different {:.2f}, not hashed {:.2f}; copies that only "
         "compare {:.2f}: the card's bytes equal to title memory at the read {:.2f}, different {:.2f} (expected 0), "
         "not judged {:.2f}; since the start {} judged, {} different, {} compares, {} the card different",
         per(C_READS), per(C_EQUAL), per(C_DIFFERENT), per(C_NOT_HASHED), per(VERIFY_COPIES), per(VERIFY_EQUAL),
         per(VERIFY_DIFFERENT), per(VERIFY_SKIPPED), ever[C_READS], ever[C_DIFFERENT],
         ever[VERIFY_EQUAL] + ever[VERIFY_DIFFERENT], ever[VERIFY_DIFFERENT]);
}
#endif

}  // Namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// Twin bone noted at tail of offering that no moon landed: trail wave on it
// go.
void vicious_gpu_readbacks_back_drop(void* back) { delete static_cast<ReadbackBack*>(back); }
// Twins of offering that gallop (big tribe trail's backs), grabbed.
void vicious_gpu_readbacks_land(void* const* backs, size_t n) {
    std::vector<std::unique_ptr<ReadbackBack>> owned;
    owned.reserve(n);
    for (size_t i = 0; i < n; i++) owned.emplace_back(static_cast<ReadbackBack*>(backs[i]));
    readbacks_land(std::move(owned));
}

}  // Extern "C"
