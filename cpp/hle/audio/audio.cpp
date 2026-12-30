// The console's audio hardware (AcpHal.dll):
//
// - the APU heap: host memory with 32-bit device addresses;
// - SHAPE context arrays allocated from it;
// - the audio coprocessor's command and message queues, where every command
//   completes at once and is acknowledged as the hardware would;
// - the XMA decoder: enabled XMA contexts are decoded on two threads of ours
//   into their output rings, like the hardware does.
//
// SHAPE's other units (rate conversion, EQ, filters, mixing through
// flowgraphs) are not emulated, so voices that need them stay silent. Mixed
// audio leaves through the host's WASAPI, which titles and middleware reach
// through COM like on PC. fmod's console build sets up the coprocessor
// inside System_Create and waits there for its first command to be
// acknowledged; the title uses only XMA contexts.
#include "hle/audio/audio.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <atomic>
#include <chrono>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <thread>
#include <vector>

#include "bridge/formats.h"
#include "core/calltimes.h"
#include "hle/common.h"
#include "hle/placement.h"
#include "bridge/gpuhost.h"

// The call times (VICIOUS_CALL_TIMES) of the exports below.
namespace ct = vicious::core::calltimes;

namespace vicious::hle::audio {
namespace {

constexpr std::string_view kTarget = "audio";

constexpr int32_t S_OK_ = 0;
constexpr int32_t kInvalidArg = int32_t(0x80070057u);
constexpr int32_t kFail = int32_t(0x80004005u);
constexpr int32_t kOutOfMemory = int32_t(0x8007000Eu);

using Clock = std::chrono::steady_clock;

bool diagnostics() {
    static const bool on = vicious_hle_diagnostics() != 0;
    return on;
}

// ---- The APU heap ---------------------------------------------------------------------------

struct Block {
    size_t size;
    uint32_t apu;
    size_t bytes;
    // Copies of ours under way in it (Bytes), and whether the title gave it
    // back meanwhile: the last copy then frees it.
    uint32_t users = 0;
    bool freed = false;
};

struct Heap {
    // By host address.
    std::map<uintptr_t, Block> blocks;
    // Host address by device address.
    std::map<uint32_t, uintptr_t> by_apu;
    // Free device address ranges, start to end, merged with neighbours.
    std::map<uint32_t, uint32_t> free;
    // Set by ApuCreateHeap or the first allocation: the heap exists.
    bool created = false;

    // First fit in the free ranges.
    std::optional<uint32_t> take(uint32_t size, uint32_t align);
    void give_back(uint32_t start, uint32_t end);
};

std::mutex g_heap_lock;
Heap g_heap;

// Device addresses start above 0, which means "none" to titles.
constexpr uint32_t kApuBase = 0x0001'0000;

std::optional<uint32_t> Heap::take(uint32_t size, uint32_t align) {
    if (free.empty() && !created) free.emplace(kApuBase, UINT32_MAX);
    created = true;
    for (auto it = free.begin(); it != free.end(); ++it) {
        const uint64_t start = it->first, end = it->second;
        const uint64_t apu = (start + align - 1) / align * align;
        if (apu > UINT32_MAX || apu + size > UINT32_MAX) continue;
        if (apu + size > end) continue;
        free.erase(it);
        if (start < apu) free.emplace(uint32_t(start), uint32_t(apu));
        if (apu + size < end) free.emplace(uint32_t(apu + size), uint32_t(end));
        return uint32_t(apu);
    }
    return std::nullopt;
}

void Heap::give_back(uint32_t start, uint32_t end) {
    auto after = free.lower_bound(start);
    if (after != free.begin()) {
        auto before = std::prev(after);
        if (before->second == start) {
            start = before->first;
            free.erase(before);
        }
    }
    if (auto it = free.find(end); it != free.end()) {
        end = it->second;
        free.erase(it);
    }
    free[start] = end;
}

// Zeroed host memory and its device address.
std::optional<std::pair<uint8_t*, uint32_t>> heap_alloc(size_t size, size_t align) {
    // VICIOUS_AUDIO_LOCK=1: whole pages, so each block's pages are its own.
    size_t bytes = std::max<size_t>(size, 1), al = std::max<size_t>(align, 16);
    resident::heap_layout(bytes, al);
    if (bytes > UINT32_MAX || (al & (al - 1)) != 0) return std::nullopt;
    std::unique_lock heap(g_heap_lock);
    const auto apu = g_heap.take(uint32_t(bytes), uint32_t(al));
    if (!apu) return std::nullopt;
    auto* ptr = static_cast<uint8_t*>(_aligned_malloc(bytes, al));
    if (!ptr) {
        g_heap.give_back(*apu, *apu + uint32_t(bytes));
        return std::nullopt;
    }
    std::memset(ptr, 0, bytes);
    g_heap.blocks[uintptr_t(ptr)] = Block{size, *apu, bytes};
    g_heap.by_apu[*apu] = uintptr_t(ptr);
    heap.unlock();
    resident::heap_block(uintptr_t(ptr), bytes);
    // The big ones are named in the log: they are the title's audio memory
    // given out of our allocator, which the memory line counts as ours.
    if (size >= (size_t(32) << 20))
        log(Level::Debug, kTarget,
            "audio memory: given to the title from our allocator mb=" + std::to_string(size >> 20) +
                " at=" + hex(uintptr_t(ptr)));
    return std::pair{ptr, *apu};
}

// Frees the block `it`, whose copies are over; `heap` is let go.
void heap_drop(std::unique_lock<std::mutex>& heap, std::map<uintptr_t, Block>::iterator it) {
    const uintptr_t ptr = it->first;
    const Block block = it->second;
    g_heap.blocks.erase(it);
    g_heap.by_apu.erase(block.apu);
    g_heap.give_back(block.apu, block.apu + uint32_t(block.bytes));
    heap.unlock();
    resident::heap_unblock(ptr);
    _aligned_free(reinterpret_cast<void*>(ptr));
}

void heap_free(void* p) {
    std::unique_lock heap(g_heap_lock);
    const auto it = g_heap.blocks.find(uintptr_t(p));
    if (it == g_heap.blocks.end() || it->second.freed) return;
    // Its memory and its device address stay taken until a copy under way in
    // it is done.
    if (it->second.users != 0) {
        it->second.freed = true;
        return;
    }
    heap_drop(heap, it);
}

// The device address of any byte of a heap block, 0 elsewhere.
uint32_t heap_map(uintptr_t ptr) {
    std::lock_guard heap(g_heap_lock);
    auto it = g_heap.blocks.upper_bound(ptr);
    if (it == g_heap.blocks.begin()) return 0;
    --it;
    if (it->second.freed) return 0;
    if (ptr < it->first + std::max<size_t>(it->second.size, 1)) return it->second.apu + uint32_t(ptr - it->first);
    return 0;
}

// The host address of a device address, if a heap block holds it.
uint8_t* heap_unmap(uint32_t apu) {
    std::lock_guard heap(g_heap_lock);
    auto it = g_heap.by_apu.upper_bound(apu);
    if (it == g_heap.by_apu.begin()) return nullptr;
    --it;
    const Block& block = g_heap.blocks.at(it->second);
    if (block.freed) return nullptr;
    const uint64_t end = std::min<uint64_t>(uint64_t(it->first) + std::max<size_t>(block.size, 1), UINT32_MAX);
    if (apu < end) return reinterpret_cast<uint8_t*>(it->second + (apu - it->first));
    return nullptr;
}

// `len` bytes of title memory at a device address, if one heap block holds
// them all. The block stays while this does, also when the title frees it
// meanwhile (a voice torn down while the decoder reads its input or writes
// its ring).
class Bytes {
public:
    Bytes(uint32_t apu, size_t len) {
        std::lock_guard heap(g_heap_lock);
        auto at = g_heap.by_apu.upper_bound(apu);
        if (at == g_heap.by_apu.begin()) return;
        --at;
        Block& block = g_heap.blocks.at(at->second);
        const size_t offset = apu - at->first;
        if (block.freed || offset + len > block.size) return;
        ++block.users;
        block_ = at->second;
        data_ = reinterpret_cast<uint8_t*>(block_ + offset);
    }
    Bytes(const Bytes&) = delete;
    Bytes& operator=(const Bytes&) = delete;
    ~Bytes() {
        if (!data_) return;
        std::unique_lock heap(g_heap_lock);
        const auto it = g_heap.blocks.find(block_);
        if (it == g_heap.blocks.end()) return;
        if (--it->second.users == 0 && it->second.freed) heap_drop(heap, it);
    }
    uint8_t* get() const { return data_; }
    explicit operator bool() const { return data_ != nullptr; }

private:
    uint8_t* data_ = nullptr;
    uintptr_t block_ = 0;
};

// Sizes the heap once, before anything is allocated from it. The console
// reserves both parts up front; we allocate per block, so the sizes only
// decide whether the call is valid.
// shortcut: the cached and non-cached sizes are not enforced as limits;
// enforce them if a title relies on running out.
int32_t WINAPI ApuCreateHeap(uint32_t cached, uint32_t) {
    constexpr int32_t kAlreadyAllocated = int32_t(0x8ACA0001u);
    if (cached == 0) return kInvalidArg;
    std::lock_guard heap(g_heap_lock);
    if (g_heap.created) return kAlreadyAllocated;
    g_heap.created = true;
    g_heap.free.emplace(kApuBase, UINT32_MAX);
    return S_OK_;
}

// The host address of a device address, null outside the heap.
void* WINAPI ApuMapApuAddress(uint32_t apu) { return heap_unmap(apu); }

int32_t WINAPI ApuAlloc(void** out, uint32_t* apu, uint32_t size, uint32_t align, uint32_t) {
    if (!out || size == 0 || align < 4 || (align & (align - 1)) != 0) return kInvalidArg;
    const auto got = heap_alloc(size, align);
    if (!got) return kOutOfMemory;
    *out = got->first;
    if (apu) *apu = got->second;
    return S_OK_;
}

void WINAPI ApuFree(void* ptr) { heap_free(ptr); }

uint32_t WINAPI ApuMapVirtualAddress(const void* ptr) { return heap_map(uintptr_t(ptr)); }

bool WINAPI ApuIsVirtualAddressValid(const void* ptr, uint32_t align) {
    const uint32_t apu = heap_map(uintptr_t(ptr));
    return apu != 0 && (align == 0 || apu % align == 0);
}

// ---- SHAPE context arrays -------------------------------------------------------------------

// Six counts (rate conversion, EQ/compression, filter/volume, DMA, XMA, PCM),
// then the six arrays and their device addresses.
#pragma pack(push, 1)
struct ShapeContexts {
    uint32_t counts[6];
    void* arrays[6];
    uint32_t apu[6];
};
#pragma pack(pop)
static_assert(sizeof(ShapeContexts) == 96);

// Bytes per context: rate conversion, DMA and XMA as fmod clears them; the
// others (not seen yet) get a generous upper bound.
constexpr size_t kContextBytes[6] = {32, 256, 256, 16, 64, 256};

std::mutex g_contexts_lock;
std::optional<std::array<void*, 6>> g_contexts;

// ---- The XMA decoder ------------------------------------------------------------------------
//
// An XMA context (16 words in the shared context array) names up to two
// input buffers of 2 KiB packets, a ring of 256-byte output blocks the
// hardware fills with 16-bit PCM, and the read offset the title advances by
// command. Words and bit fields, as titles write them:
// 0: input 0 size in packets (0-11), loop count (12-19, 255 forever), valid
//    inputs (20-21), output size in blocks (22-26), write block (27-31,
//    hardware);
// 1: input 1 size (0-11), loop end subframe (12-13), loop start subframes to
//    skip (17-19), subframes to skip at the start (24-26), sample rate
//    (27-28: 24, 32, 44.1, 48 kHz), stereo (29), output writable (31);
// 2: read position in bits (0-25), error status (26-30), error (31);
// 3: loop start in bits (0-25); 4: loop end in bits (0-25), current input
//    (31); 5, 6: input addresses; 7: output address; 8: overlap buffer;
//    9: read block (0-4).
// Titles read back only the write block, "writable" and the read block, and
// take whatever lies between read and write.
//
// The overlap buffer. A stream longer than one packet plays through two
// contexts in turn: the title clears a context's overlap buffer when it sets
// the context up, copies the finished one's into it, stops the finished one
// and enables the next. On the console the buffer holds the last frame's
// second half, which the next frame's first half is added to; a context that
// starts without it fades in over its first 256 samples, a dip at every join.
// Our decoder's state is larger than the buffer, so what we keep there is the
// name of a state we hold (`carry`): the copy hands the name on, and the next
// context's decoder is the one the name stands for. A cleared buffer names
// none: a cold start. VICIOUS_XMA_CARRY=0: every context starts cold.
//
// Locks. The title sends its commands from its time-critical mixer thread,
// and on the console none of them waits for the decoder, which is hardware.
// Here the decoder is a thread of ordinary priority, and a lock it holds
// while it is preempted holds the mixer for as long. So a context has two
// locks, each held over no more than it guards:
// - `ring`, over the ring's words that both sides write: the read block and
//   "writable" (set) by the read command, the write block and "writable"
//   (cleared) by the decoder. The decoder takes it once a block, when the
//   block's samples are in place, for those words alone. A read command
//   takes no other lock, so it never waits for decoding.
// - `voice`, over the decoding state. The decoder holds it for one output
//   block and then goes on to the next context (`pump`), so enabling or
//   disabling a context waits for one block's decoding at most, and when
//   many rings are empty at once (after a load) every voice has its first
//   block before any has its second.
// Where both are held, `voice` is taken first.
//
// Keeping the rings full: the title mixes a 5.3 ms block at a time and takes
// what its rings hold; a ring not refilled in time is a voice that drops out
// for a block, heard as a crackle. So:
// - the decoding thread runs time critical and joins the "Pro Audio"
//   multimedia class (MMCSS);
// - each voice keeps kLeadMs of PCM decoded ahead of its ring, and a read
//   command refills the ring from it at once on the title's thread (copies
//   only; when the decoder holds the voice the read command does not wait);
// - when both inputs run dry, the title has kHold to refill one before the
//   tail goes out padded and the decoder restarts cold. The error status is
//   set at once;
// - a voice whose input ran out goes on when the title makes an input valid
//   again while the context stays enabled.
// The decoder thread is never bound by placement: it runs on all of the
// process's processors. One line every 20 s says how it went (tally_line).
// VICIOUS_AUDIO_REPORT=gaps: gaps.cpp; VICIOUS_AUDIO_LOCK=report|1:
// resident.cpp.
constexpr uint32_t kLeadMs = 60;
constexpr auto kHold = std::chrono::milliseconds(50);

// Whether a context goes on from the state its overlap buffer names (above).
bool carry_on() {
    static const bool on = env_trimmed("VICIOUS_XMA_CARRY").value_or("1") != "0";
    return on;
}

// The four sample rates of field (1, 27, 2).
constexpr size_t kRates[4] = {24'000, 32'000, 44'100, 48'000};

// The 20 s line's counts.
namespace tally {
// Read commands; of them those that left a ring empty while its context
// still had input; blocks a read command refilled at once; voices resumed by
// a refill; dry holds begun, refilled in time, timed out.
std::atomic<uint64_t> reads, underruns, refill_blocks, resumed, holds, holds_refilled, holds_timed_out;
// Contexts that went on from another one's last frame; of those named, the
// ones whose state was no longer held (must be 0).
std::atomic<uint64_t> carried, carry_lost;
// Contexts enabled; of them those whose overlap buffer is not in the heap
// (no name can be left there: must be 0).
std::atomic<uint64_t> started, no_overlap;
// Context words the title changed while we did (both changes kept), and
// frames that begin at an input's end and have the other input after it.
std::atomic<uint64_t> word_again, cut_frames;
// Reads placed in a packet in which, by its head, no frame begins: padding
// taken for a frame, and the packets behind it are lost (should be 0).
std::atomic<uint64_t> frameless;
// The least decoded-ahead PCM at a read command, in microseconds (max: none
// seen).
std::atomic<uint64_t> least_lead_us{UINT64_MAX};
// The decoder's longest pass and longest rest with voices enabled (us).
std::atomic<uint64_t> pass_us, rest_us;
// The longest time from a pass's start until every ring had what there was for it (what is decoded ahead comes after).
std::atomic<uint64_t> fill_us;
// (diagnostics builds) The longest wait of a command for a context's lock.
std::atomic<uint64_t> command_wait_us;
// Processors the decoder ran its passes on (mask), its passes, and of them
// those on the record side's reserved processors.
std::atomic<uint64_t> ran_on, passes, on_reserved;

void add(std::atomic<uint64_t>& n, uint64_t by) { n.fetch_add(by, std::memory_order_relaxed); }
void max(std::atomic<uint64_t>& n, uint64_t v) {
    uint64_t was = n.load(std::memory_order_relaxed);
    while (was < v && !n.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
}
void min(std::atomic<uint64_t>& n, uint64_t v) {
    uint64_t was = n.load(std::memory_order_relaxed);
    while (was > v && !n.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
}
uint64_t take(std::atomic<uint64_t>& n) { return n.exchange(0, std::memory_order_relaxed); }
}  // namespace tally

std::optional<size_t> record_reserve_mask() {
    size_t mask = 0;
    if (vicious_hle_record_mask(&mask) != 0) return mask;
    return std::nullopt;
}

// The 20 s line, from the decoder thread.
void tally_line(uint32_t active) {
    using namespace tally;
    const uint64_t r = take(reads);
    if (r == 0 && active == 0) return;
    const uint64_t least = least_lead_us.exchange(UINT64_MAX, std::memory_order_relaxed);
    const auto mask = record_reserve_mask();
    const std::string reserve = mask ? hex(*mask) : "none";
    const double least_lead = least == UINT64_MAX ? -1.0 : double(least) / 1e3;
    const uint64_t u = take(underruns), rb = take(refill_blocks), rs = take(resumed), h = take(holds),
                   hr = take(holds_refilled), ht = take(holds_timed_out), pu = take(pass_us), ru = take(rest_us), fu = take(fill_us),
                   ps = take(passes), ro = take(ran_on), onr = take(on_reserved), cr = take(carried),
                   cl = take(carry_lost), st = take(started), no = take(no_overlap), wa = take(word_again),
                   cf = take(cut_frames), fl = take(frameless);
    const OpusTally opus = opus_tally_taken();
    log(Level::Info, kTarget,
        "audio (last 20 s): read commands, ring underruns (a read left a ring empty with input left), blocks "
        "refilled at a read, voices resumed, dry holds, the least PCM decoded ahead at a read (-1: none kept), the "
        "decoder's longest pass and rest (2000 asked) and the longest it took to fill every ring, the processors it ran on and the passes on the record side's "
        "reserve, contexts joined to the one before (lost: must be 0), contexts started and those without an overlap "
        "buffer (must be 0), context words the title changed at the same moment, frames cut between two inputs, reads in "
        "a packet where no frame begins (should be 0), Opus "
        "packets decoded, commands without a packet, the time in them, all and the longest, the time the title's thread "
        "spent handing them in and the longest from a command to its result "
        "voices_enabled=" +
            std::to_string(active) + " reads=" + std::to_string(r) + " underruns=" + std::to_string(u) +
            " refill_blocks_at_read=" + std::to_string(rb) + " resumed_by_refill=" + std::to_string(rs) +
            " dry_holds=" + std::to_string(h) + " holds_refilled=" + std::to_string(hr) +
            " holds_timed_out=" + std::to_string(ht) +
            " least_lead_at_read_ms=" + fixed(least_lead, 1) + " longest_pass_us=" + std::to_string(pu) +
            " longest_rest_us=" + std::to_string(ru) + " longest_fill_us=" + std::to_string(fu) + " passes=" + std::to_string(ps) + " ran_on=" + hex(ro) +
            " reserve=" + reserve + " passes_on_reserved=" + std::to_string(onr) + " joined=" + std::to_string(cr) +
            " joins_lost=" + std::to_string(cl) + " started=" + std::to_string(st) +
            " no_overlap=" + std::to_string(no) + " words_again=" + std::to_string(wa) +
            " cut_frames=" + std::to_string(cf) + " no_frame_begins=" + std::to_string(fl) + " opus_packets=" + std::to_string(opus.packets) +
            " opus_empty=" + std::to_string(opus.empty) + " opus_us=" + std::to_string(opus.us) +
            " opus_longest_us=" + std::to_string(opus.longest_us) + " opus_title_us=" + std::to_string(opus.title_us) +
            " opus_longest_wait_us=" + std::to_string(opus.longest_wait_us) +
            (diagnostics() ? " longest_command_wait_us=" + std::to_string(take(command_wait_us)) : std::string()));
}

constexpr uint32_t kEnableXma = 5;
constexpr uint32_t kEnableXmas = 6;
constexpr uint32_t kDisableXma = 7;
constexpr uint32_t kDisableXmas = 8;
constexpr uint32_t kAdvanceXmaRead = 18;

constexpr size_t kBlockBytes = 256;
constexpr size_t kSamplesPerBlock = kBlockBytes / 2;
constexpr size_t kFrameSamples = VICIOUS_XMA_FRAME_SAMPLES;
constexpr size_t kSubframeSamples = VICIOUS_XMA_SUBFRAME_SAMPLES;
constexpr size_t kPacketBytes = VICIOUS_XMA_PACKET_BYTES;
// A frame begins with its length.
constexpr size_t kFrameLengthBits = 15;
// Error status: the input ran out; and the error flag above it.
constexpr uint32_t kInputInvalid = 4;
constexpr uint32_t kErrorFlag = 1u << 5;

// A queue of samples kept in one buffer: once it has room, pushing and
// taking never allocate.
class Samples {
public:
    size_t size() const { return len_; }
    bool empty() const { return len_ == 0; }
    size_t capacity() const { return buf_.size(); }
    void clear() { head_ = len_ = 0; }
    void reserve(size_t n) {
        if (n > buf_.size()) grow(n);
    }
    void push(const int16_t* p, size_t n) {
        if (len_ + n > buf_.size()) grow(std::max(len_ + n, buf_.size() * 2));
        if (n == 0) return;
        size_t at = head_ + len_;
        if (at >= buf_.size()) at -= buf_.size();
        const size_t first = std::min(n, buf_.size() - at);
        std::memcpy(buf_.data() + at, p, first * sizeof(int16_t));
        std::memcpy(buf_.data(), p + first, (n - first) * sizeof(int16_t));
        len_ += n;
    }
    // The first `n` samples taken into `out`, zeros after the last there is.
    void take(uint8_t* out, size_t n) {
        const size_t have = std::min(n, len_);
        if (have != 0) {
            const size_t first = std::min(have, buf_.size() - head_);
            std::memcpy(out, buf_.data() + head_, first * sizeof(int16_t));
            std::memcpy(out + first * sizeof(int16_t), buf_.data(), (have - first) * sizeof(int16_t));
            head_ += have;
            if (head_ >= buf_.size()) head_ -= buf_.size();
            len_ -= have;
        }
        std::memset(out + have * sizeof(int16_t), 0, (n - have) * sizeof(int16_t));
    }
    const int16_t* data() const { return buf_.data(); }

private:
    void grow(size_t n) {
        std::vector<int16_t> next(n);
        for (size_t i = 0; i < len_; ++i) next[i] = buf_[(head_ + i) % buf_.size()];
        buf_.swap(next);
        head_ = 0;
    }
    std::vector<int16_t> buf_;
    size_t head_ = 0, len_ = 0;
};

// What a voice did, for the debug log when it is disabled.
struct Trace {
    Clock::time_point since;
    // Samples per channel written to the ring.
    size_t produced = 0;
    uint32_t frames = 0;
    uint32_t bad_frames = 0;
    // The loudest sample written (diagnostics builds).
    int16_t peak = 0;
    // Milliseconds after enabling when the input ran out.
    std::optional<uint64_t> ended_ms;
    // The line about an input used up was written for this voice.
    bool stall_said = false;
};

struct Decoder {
    vicious_xma_decoder_t* raw = nullptr;
    // What it was made for.
    size_t channels = 0;
    size_t rate = 0;
    Decoder() = default;
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;
    ~Decoder() {
        if (raw) vicious_xma_decoder_free(raw);
    }
};

// ---- The state one context hands to the next ----

namespace carry {

// The first bytes of an overlap buffer that names a state of ours.
struct Name {
    uint64_t mark;
    uint64_t id;
};
constexpr uint64_t kMark = 0x5641'5243'5F41'4D58ull;

struct Held {
    uint64_t id = 0;
    std::unique_ptr<Decoder> decoder;
};
// The decoders of the contexts stopped last. The title enables the next
// context right after it stopped the one before; 128 is many more than it
// stops in between.
std::mutex g_held_lock;
std::array<Held, 128> g_held;
size_t g_held_next = 0;

uint64_t new_id() {
    static std::atomic<uint64_t> next{0};
    return next.fetch_add(1, std::memory_order_relaxed) + 1;
}

// A stopped context's decoder, kept under its name.
void keep(uint64_t id, std::unique_ptr<Decoder> decoder) {
    if (id == 0 || !decoder) return;
    Held old{id, std::move(decoder)};
    {
        std::lock_guard g(g_held_lock);
        std::swap(g_held[g_held_next], old);
        g_held_next = (g_held_next + 1) % g_held.size();
    }
    // (the oldest one is freed here, outside the lock)
}

std::unique_ptr<Decoder> take(uint64_t id) {
    std::lock_guard g(g_held_lock);
    for (Held& h : g_held) {
        if (h.id != id) continue;
        h.id = 0;
        return std::move(h.decoder);
    }
    return nullptr;
}

}  // namespace carry

struct Voice {
    std::unique_ptr<Decoder> decoder;
    // The name its decoder's state goes by, 0 before its
    // first frame; and the one it goes on from, 0: a cold start.
    uint64_t id = 0;
    uint64_t from = 0;
    // From g_buffers: given back when the voice is disabled.
    Samples pcm;
    // One frame's samples as decoded, before its skips.
    std::vector<int16_t> frame;
    // Samples per channel still to drop (start or loop subframe skips).
    size_t skip = 0;
    bool ended = false;
    // Both inputs ran out at this time and the tail is held back (kHold).
    std::optional<Clock::time_point> dry_since;
    Trace trace;
};

// What the title took from a context's ring since it was enabled, for the
// debug log: blocks (command 18), how often, and how often less than the
// whole ring.
struct Taken {
    size_t blocks = 0;
    uint32_t takes = 0;
    uint32_t partial_takes = 0;
};

// A context's state on our side, under its two locks (the text above).
struct Slot {
    // Set while the context is enabled.
    std::mutex voice_lock;
    std::optional<Voice> voice;
    // Held over every write of the ring's shared words.
    std::mutex ring_lock;
    Taken taken;
    // (VICIOUS_AUDIO_REPORT=gaps) When a read left the ring empty with input
    // left (now_us, 0: not empty), and the gap before that read's burst.
    std::atomic<uint64_t> empty_since{0};
    std::atomic<uint64_t> empty_gap{0};
};

// A context's words in title memory.
struct Context {
    volatile uint32_t* words;
    uint32_t get(size_t word) const { return words[word]; }
    uint32_t field(size_t word, uint32_t shift, uint32_t bits) const {
        return (get(word) >> shift) & ((1u << bits) - 1);
    }
    // The other bits of the word are the title's to write at the same time,
    // without a lock of ours (an input made valid again): only the field's
    // own bits change.
    void set_field(size_t word, uint32_t shift, uint32_t bits, uint32_t value) const {
        const uint32_t mask = ((1u << bits) - 1) << shift;
        auto* at = reinterpret_cast<volatile LONG*>(words + word);
        for (LONG was = *at;;) {
            const LONG now = LONG((uint32_t(was) & ~mask) | ((value << shift) & mask));
            const LONG seen = InterlockedCompareExchange(at, now, was);
            if (seen == was) return;
            was = seen;
            tally::add(tally::word_again, 1);
        }
    }
    size_t channels() const { return 1 + size_t(field(1, 29, 1)); }
};

// Samples per channel in `ms` at the context's sample rate.
size_t lead_samples(Context context, uint32_t ms) { return kRates[context.field(1, 27, 2)] * ms / 1000; }

// Empty: writable, and the write block at the read block.
bool ring_empty(Context context) {
    const uint32_t size = std::max(context.field(0, 22, 5), 1u);
    return context.field(1, 31, 1) == 1 && context.field(0, 27, 5) % size == context.field(9, 0, 5) % size;
}

// (VICIOUS_AUDIO_REPORT=gaps) A ring left empty that has a block again: the
// gap is told.
void gap_close_if_refilled(uint32_t index, Slot& slot, Context context) {
    uint64_t since = slot.empty_since.load(std::memory_order_relaxed);
    if (since != 0 && !ring_empty(context) &&
        slot.empty_since.compare_exchange_strong(since, 0, std::memory_order_relaxed))
        gaps::voice_refilled(index, since, slot.empty_gap.load(std::memory_order_relaxed));
}

// `m` locked for a command of the title's; a diagnostics build keeps the
// longest wait for one (the 20 s line).
std::unique_lock<std::mutex> lock_for_command(std::mutex& m) {
    if (!diagnostics()) return std::unique_lock(m);
    const auto at = Clock::now();
    std::unique_lock guard(m);
    tally::max(tally::command_wait_us,
               uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - at).count()));
    return guard;
}

struct Buffers {
    Samples pcm;
    std::vector<int16_t> frame;
};

// The sample buffers of disabled voices, for the next ones enabled. Voices
// are enabled and disabled by the title's audio thread and fed by the
// decoder's, both on a deadline: neither allocates or frees for a voice once
// there are buffers (the process heap's lock is every thread's, and a long
// session makes it slow to get: the crackle after 20-30 minutes).
std::mutex g_buffers_lock;
std::vector<Buffers> g_buffers;
// Room kept for every voice's buffers, made with the context array.
size_t g_buffers_room = 0;

// Room for a frame and a block on their way out, per channel, and for what
// is decoded ahead at 48 kHz.
constexpr size_t kVoiceSamples = 2 * (kFrameSamples + kSamplesPerBlock) + 48 * kLeadMs;

Buffers new_buffers() {
    Buffers b;
    b.pcm.reserve(2 * kVoiceSamples);
    b.frame.reserve(2 * kFrameSamples);
    return b;
}

Buffers take_buffers() {
    std::unique_lock spare(g_buffers_lock);
    if (g_buffers.empty()) {
        spare.unlock();
        return new_buffers();
    }
    Buffers b = std::move(g_buffers.back());
    g_buffers.pop_back();
    return b;
}

void give_buffers(Samples pcm, std::vector<int16_t> frame) {
    pcm.clear();
    frame.clear();
    std::unique_lock spare(g_buffers_lock);
    // (Room for every voice was made with the context array.)
    if (g_buffers.size() < g_buffers_room) g_buffers.push_back(Buffers{std::move(pcm), std::move(frame)});
}

// With VICIOUS_AUDIO_LOCK, a voice's PCM queue is made at its full size (the
// lead and four frames) and its pages counted (locked with 1).
void resident_pcm(Context context, Samples& pcm) {
    if (resident::mode() == resident::Mode::Off) return;
    const size_t channels = context.channels();
    const size_t samples =
        lead_samples(context, kLeadMs) * channels + 4 * kFrameSamples * channels;
    pcm.reserve(samples);
    resident::region(resident::kDecode, uintptr_t(pcm.data()), pcm.capacity() * sizeof(int16_t));
}

// The decoder threads: each has every so manieth context (`half` of them), its
// own wake and its own passes, so a pass is half as long. A voice belongs to
// one thread for as long as it plays; its lock is the voice's as before. One
// thread while the gaps are measured (gaps.cpp follows a single one).
constexpr size_t kDecoders = 2;
size_t decoders() {
    static const size_t n = gaps::on() || env_trimmed("VICIOUS_SOUND_DECODERS") == "1" ? 1 : kDecoders;
    return n;
}
// The bits of a word of contexts that are thread `half`'s.
uint64_t bits_of(size_t half) { return decoders() == 1 ? ~uint64_t(0) : 0x5555555555555555ull << half; }
size_t half_of(uint32_t index) { return index % decoders(); }

struct Xma {
    // Host address of the context array.
    uintptr_t array = 0;
    // One entry per context.
    std::vector<std::unique_ptr<Slot>> slots;
    // A bit per context: enabled; and enabled since the decoder last looked
    // (`fresh`, with one word that says whether there is any). Set when the
    // voice is in place, so a pass visits the contexts that have one.
    std::unique_ptr<std::atomic<uint64_t>[]> enabled_bits, fresh_bits;
    mutable std::atomic<bool> any_fresh[kDecoders]{};

    size_t bit_words() const { return (slots.size() + 63) / 64; }
    void make_bits() {
        enabled_bits = std::make_unique<std::atomic<uint64_t>[]>(bit_words());
        fresh_bits = std::make_unique<std::atomic<uint64_t>[]>(bit_words());
    }
    void mark(uint32_t index) const {
        const uint64_t bit = uint64_t(1) << (index % 64);
        enabled_bits[index / 64].fetch_or(bit);
        fresh_bits[index / 64].fetch_or(bit);
        any_fresh[half_of(index)].store(true);
    }
    void unmark(uint32_t index) const { enabled_bits[index / 64].fetch_and(~(uint64_t(1) << (index % 64))); }

    std::optional<Context> context(uint32_t index) const {
        if (size_t(index) < slots.size() && array != 0)
            return Context{reinterpret_cast<volatile uint32_t*>(array + size_t(index) * 64)};
        return std::nullopt;
    }
    void enable(uint32_t index) const;
    void disable(uint32_t index) const;
    void advance_read(uint32_t index, uint32_t blocks) const;
    uint32_t pump(std::vector<uint32_t>& busy, size_t half) const;
};

// Written only when the context arrays are allocated or released.
std::shared_mutex g_xma_lock;
Xma g_xma;

void wake_decoder(uint32_t index);
// What a context's turn did: nothing left to do; a block written to its ring;
// samples decoded ahead; or its ring is full and its lead waits for a round
// that decodes ahead.
enum class Turn { Nothing, Wrote, Ahead, Later };
Turn step(uint32_t index, Context context, Voice& voice, Slot& slot, bool ahead);
// The blocks fill_ring wrote, and the write block after them, for publish.
struct Filled {
    uint32_t blocks = 0;
    uint32_t write = 0;
};
Filled fill_ring(Context context, Voice& voice, uint32_t most);
void publish(Context context, uint32_t write);

std::string words_text(Context context) {
    std::string s = "[";
    for (size_t w = 0; w < 10; ++w) {
        char b[16];
        std::snprintf(b, sizeof b, "\"%08x\"", context.get(w));
        if (w) s += ", ";
        s += b;
    }
    return s + "]";
}

std::string option_text(const std::optional<uint64_t>& v) {
    return v ? "Some(" + std::to_string(*v) + ")" : "None";
}

// The state a context's overlap buffer names, 0 for none.
uint64_t carry_named(Context context) {
    const Bytes at(context.get(8), sizeof(carry::Name));
    if (!at) return 0;
    carry::Name name;
    std::memcpy(&name, at.get(), sizeof name);
    return name.mark == carry::kMark ? name.id : 0;
}

// Puts a voice's name in its context's overlap buffer.
void carry_name(Context context, uint64_t id) {
    const Bytes at(context.get(8), sizeof(carry::Name));
    if (!at) return;
    const carry::Name name{carry::kMark, id};
    std::memcpy(at.get(), &name, sizeof name);
}

// The decoder of a voice's first frame: the one it goes on from, or a new
// one. Named in the overlap buffer, for the context after this one.
std::unique_ptr<Decoder> first_decoder(Context context, Voice& voice) {
    const size_t channels = context.channels();
    const size_t rate = kRates[context.field(1, 27, 2)];
    std::unique_ptr<Decoder> decoder;
    if (voice.from != 0) {
        decoder = carry::take(voice.from);
        // A stream of another shape cannot go on from it.
        if (decoder && (decoder->channels != channels || decoder->rate != rate)) decoder.reset();
        else tally::add(decoder ? tally::carried : tally::carry_lost, 1);
        voice.from = 0;
    }
    if (!decoder) {
        decoder = std::make_unique<Decoder>();
        decoder->raw = vicious_xma_decoder_new(channels, uint32_t(rate));
        decoder->channels = channels;
        decoder->rate = rate;
    }
    if (carry_on()) {
        voice.id = carry::new_id();
        carry_name(context, voice.id);
    }
    return decoder;
}

uint64_t ms_since(Clock::time_point t) {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count());
}

void Xma::enable(uint32_t index) const {
    const auto context = this->context(index);
    if (!context) return;
    Slot& slot = *slots[index];
    auto voice = lock_for_command(slot.voice_lock);
    context->set_field(2, 26, 6, 0);
    if (enabled(Level::Trace, kTarget))
        log(Level::Trace, kTarget,
            "XMA voice: enabled index=" + std::to_string(index) + " words=" + words_text(*context));
    // (A voice enabled again without being disabled keeps its own.)
    Buffers b;
    if (slot.voice) {
        b.pcm = std::move(slot.voice->pcm);
        b.frame = std::move(slot.voice->frame);
        b.pcm.clear();
        b.frame.clear();
        carry::keep(slot.voice->id, std::move(slot.voice->decoder));
        slot.voice.reset();
    } else {
        b = take_buffers();
    }
    resident_pcm(*context, b.pcm);
    slot.empty_since.store(0, std::memory_order_relaxed);
    Voice v;
    v.pcm = std::move(b.pcm);
    v.frame = std::move(b.frame);
    v.skip = size_t(context->field(1, 24, 3)) * kSubframeSamples;
    if (carry_on()) v.from = carry_named(*context);
    tally::add(tally::started, 1);
    if (!Bytes(context->get(8), sizeof(carry::Name))) tally::add(tally::no_overlap, 1);
    v.trace.since = Clock::now();
    slot.voice.emplace(std::move(v));
    {
        std::lock_guard ring(slot.ring_lock);
        slot.taken = Taken{};
    }
    mark(index);
    voice.unlock();
    wake_decoder(index);
}

void Xma::disable(uint32_t index) const {
    const auto context = this->context(index);
    if (!context) return;
    Slot& slot = *slots[index];
    std::optional<Voice> voice;
    Taken taken;
    {
        auto guard = lock_for_command(slot.voice_lock);
        voice = std::move(slot.voice);
        slot.voice.reset();
        unmark(index);
        std::lock_guard ring(slot.ring_lock);
        taken = slot.taken;
    }
    if (!voice) return;
    carry::keep(voice->id, std::move(voice->decoder));
    const Trace& t = voice->trace;
    // A voice that decoded bad frames or wrote nothing but zeros.
    if (diagnostics()) {
        static std::atomic<uint32_t> said{0};
        if ((t.bad_frames > 0 || t.peak == 0) && said.fetch_add(1, std::memory_order_relaxed) < 200)
            log(Level::Debug, kTarget,
                "XMA voice: disabled with bad frames or no sound index=" + std::to_string(index) +
                    " ms=" + std::to_string(ms_since(t.since)) + " produced=" + std::to_string(t.produced) +
                    " frames=" + std::to_string(t.frames) + " bad_frames=" + std::to_string(t.bad_frames) +
                    " peak=" + std::to_string(t.peak) + " input_ended_ms=" + option_text(t.ended_ms));
    }
    if (enabled(Level::Trace, kTarget))
        log(Level::Trace, kTarget,
            "XMA voice: disabled index=" + std::to_string(index) + " ms=" + std::to_string(ms_since(t.since)) +
                " produced=" + std::to_string(t.produced) +
                " taken=" + std::to_string(taken.blocks * kSamplesPerBlock / context->channels()) +
                " takes=" + std::to_string(taken.takes) + " partial_takes=" + std::to_string(taken.partial_takes) +
                " frames=" + std::to_string(t.frames) + " bad_frames=" + std::to_string(t.bad_frames) +
                " peak=" + std::to_string(t.peak) + " input_ended_ms=" + option_text(t.ended_ms) +
                " read_bit=" + std::to_string(context->field(2, 0, 26)) +
                " input_bits=" + std::to_string(uint64_t(context->field(0, 0, 12)) * kPacketBytes * 8));
    give_buffers(std::move(voice->pcm), std::move(voice->frame));
}

// Moves the title's read block on, which frees output space.
void Xma::advance_read(uint32_t index, uint32_t blocks) const {
    const auto context = this->context(index);
    if (!context) return;
    // VICIOUS_AUDIO_REPORT=gaps: the reading thread and the gap before this
    // burst of reads.
    const uint64_t burst_gap = gaps::on() ? gaps::read_command() : 0;
    resident::this_thread_stack();
    // The decoder writes "writable" too, and its write block against this
    // read block.
    Slot& slot = *slots[index];
    auto ring = lock_for_command(slot.ring_lock);
    const uint32_t size = std::max(context->field(0, 22, 5), 1u);
    // The count is the title's: reduced first, so the sum stays small.
    const uint32_t read = (context->field(9, 0, 5) + blocks % size) % size;
    context->set_field(9, 0, 5, read);
    if (blocks > 0) {
        context->set_field(1, 31, 1, 1);
        // The freed blocks come back at once from what is decoded ahead,
        // unless the decoder holds the voice.
        std::unique_lock voice(slot.voice_lock, std::try_to_lock);
        if (voice.owns_lock() && slot.voice) {
            if (const Filled filled = fill_ring(*context, *slot.voice, UINT32_MAX); filled.blocks != 0) {
                publish(*context, filled.write);
                tally::add(tally::refill_blocks, filled.blocks);
            }
            const uint64_t rate = std::max<uint64_t>(lead_samples(*context, 1000), 1);
            const uint64_t us = uint64_t(slot.voice->pcm.size() / context->channels()) * 1'000'000 / rate;
            tally::min(tally::least_lead_us, us);
        }
    }
    tally::add(tally::reads, 1);
    if (gaps::on()) gap_close_if_refilled(index, slot, *context);
    // Empty (writable, the write block at the read block) with input left.
    if (context->field(1, 31, 1) == 1 && context->field(0, 27, 5) % size == context->field(9, 0, 5) &&
        context->field(2, 31, 1) == 0) {
        tally::add(tally::underruns, 1);
        if (gaps::on() && slot.empty_since.load(std::memory_order_relaxed) == 0) {
            slot.empty_gap.store(burst_gap, std::memory_order_relaxed);
            slot.empty_since.store(now_us(), std::memory_order_relaxed);
        }
    }
    slot.taken.blocks += blocks;
    slot.taken.takes += 1;
    slot.taken.partial_takes += blocks < size ? 1 : 0;
    ring.unlock();
    wake_decoder(index);
}

// Fills every enabled context's output as far as it has room, going round
// the contexts a block at a time (the locks' text above), then decodes ahead
// for each until its lead is there. A round after one in which a ring still
// took a block decodes nothing ahead: the title's mixer refills a ring from
// the lead only where the decoder does not hold the voice, so what is empty
// comes first; and a context enabled while others are decoded ahead has its
// blocks before that goes on. `busy` is the caller's list, kept between calls
// for its memory. The contexts are those of the thread `half`. Returns how many
// of them are enabled.
uint32_t Xma::pump(std::vector<uint32_t>& busy, size_t half) const {
    std::atomic<bool>& fresh = any_fresh[half];
    const uint64_t own = bits_of(half);
    const auto start = Clock::now();
    busy.clear();
    const auto set_bits = [](uint64_t word, size_t w, auto&& each) {
        for (; word != 0; word &= word - 1) each(uint32_t(w * 64 + size_t(std::countr_zero(word))));
    };
    fresh.store(false);
    for (size_t w = 0; w < bit_words(); ++w) {
        fresh_bits[w].fetch_and(~own);
        set_bits(enabled_bits[w].load() & own, w, [&](uint32_t i) { busy.push_back(i); });
    }
    uint32_t active = 0;
    bool first = true;
    uint32_t rounds = 0;
    const bool gaps_on = gaps::on();
    uint32_t owed = 0;
    bool ahead = false, filled = false;
    const auto all_filled = [&] {
        if (std::exchange(filled, true)) return;
        tally::max(tally::fill_us,
                   uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count()));
    };
    // Each round keeps the contexts it wrote a block for, decoded ahead for or
    // left for later (128 rounds cover the deepest ring and the lead).
    while (!busy.empty() && rounds++ < 128) {
        if (ahead) all_filled();
        bool wrote = false;
        std::erase_if(busy, [&](uint32_t index) {
            if (ahead && fresh.load(std::memory_order_relaxed)) ahead = false;
            const auto context = this->context(index);
            if (!context) return true;
            Slot& slot = *slots[index];
            std::lock_guard voice(slot.voice_lock);
            if (!slot.voice) return true;
            active += first ? 1 : 0;
            if (gaps_on && first && context->field(1, 31, 1) == 1) {
                // Blocks owed at the pass's start: the ring's free room.
                const uint32_t size = std::max(context->field(0, 22, 5), 1u);
                const uint32_t write = context->field(0, 27, 5) % size, read = context->field(9, 0, 5) % size;
                owed += write == read ? size : (read + size - write) % size;
            }
            const Turn turn = step(index, *context, *slot.voice, slot, ahead);
            wrote |= turn == Turn::Wrote;
            if (gaps_on) gap_close_if_refilled(index, slot, *context);
            return turn == Turn::Nothing;
        });
        first = false;
        ahead = !wrote;
        if (fresh.exchange(false)) {
            for (size_t w = 0; w < bit_words(); ++w)
                set_bits(fresh_bits[w].fetch_and(~own) & own, w, [&](uint32_t i) {
                    if (std::find(busy.begin(), busy.end(), i) == busy.end()) busy.push_back(i);
                });
            ahead = false;
        }
    }
    all_filled();
    if (gaps_on) gaps::pass_owed.store(owed, std::memory_order_relaxed);
    const auto took = Clock::now() - start;
    const uint64_t took_us = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(took).count());
    const uint64_t took_ms = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(took).count());
    if (took_ms >= 4)
        log(Level::Debug, kTarget,
            "XMA decoding: a slow pass active=" + std::to_string(active) + " ms=" + std::to_string(took_ms));
    tally::max(tally::pass_us, took_us);
    return active;
}

bool decode(Context context, Voice& voice);

// The title disables a context once it has taken the samples it expects; one whose input is used up and that stays enabled
// was given fewer than that, and its voice never finishes.
void stall_line(uint32_t index, Voice& voice) {
    Trace& t = voice.trace;
    if (!voice.ended || !voice.pcm.empty() || t.stall_said || !t.ended_ms || ms_since(t.since) <= *t.ended_ms + 1000)
        return;
    t.stall_said = true;
    log(Level::Debug, kTarget,
        "XMA voice: input used up and still enabled 1 s later (expected 0) index=" + std::to_string(index) +
            " produced=" + std::to_string(t.produced) + " frames=" + std::to_string(t.frames) +
            " input_ended_ms=" + option_text(t.ended_ms));
}

// `blocks` output blocks at `out`, from the voice's queue.
void write_blocks(uint8_t* out, uint32_t blocks, Context context, Voice& voice) {
    const size_t samples = size_t(blocks) * kSamplesPerBlock;
    voice.pcm.take(out, samples);
    voice.trace.produced += samples / context.channels();
    if (!diagnostics()) return;
    for (size_t i = 0; i < samples; ++i) {
        int16_t sample;
        std::memcpy(&sample, out + 2 * i, 2);
        voice.trace.peak = std::max(voice.trace.peak, sample == INT16_MIN ? int16_t(INT16_MAX) : int16_t(sample < 0 ? -sample : sample));
    }
}

// Writes one output block of an enabled context whose ring has room; decodes
// ahead (kLeadMs, two frames a turn) for one whose ring is full, in a round
// for that (`ahead`). A block a turn: what is decoded beyond it stays with the
// voice, so a read that comes before the lead is built still finds some to
// refill the ring with. One decode can leave less than a block (a switch of
// input buffer, a start skip of whole subframes), so it is repeated until a
// block is there or the stream ends; sixteen without a sample give up.
Turn step(uint32_t index, Context context, Voice& voice, Slot& slot, bool ahead) {
    if (context.field(0, 22, 5) == 0) return Turn::Nothing;
    stall_line(index, voice);
    // Full. "Writable" is cleared only under the voice's lock, which is held
    // here.
    if (context.field(1, 31, 1) == 0) {
        const size_t want = lead_samples(context, kLeadMs) * context.channels();
        if (voice.pcm.size() >= want) return Turn::Nothing;
        if (!ahead) return Turn::Later;
        int frames = 0;
        while (frames < 2 && voice.pcm.size() < want && decode(context, voice)) ++frames;
        return frames > 0 ? Turn::Ahead : Turn::Nothing;
    }
    uint32_t empty_steps = 0;
    while (voice.pcm.size() < kSamplesPerBlock) {
        const size_t before = voice.pcm.size();
        if (!decode(context, voice)) {
            // Ended (the tail goes out) or held for a refill (it waits).
            if (voice.pcm.empty() || !voice.ended) return Turn::Nothing;
            break;
        }
        if (voice.pcm.size() == before) {
            if (++empty_steps > 16) return Turn::Nothing;
        } else {
            empty_steps = 0;
        }
    }
    const Filled filled = fill_ring(context, voice, 1);
    if (filled.blocks == 0) return Turn::Nothing;
    std::lock_guard ring(slot.ring_lock);
    publish(context, filled.write);
    return Turn::Wrote;
}

// Copies decoded PCM into the ring's free blocks, as many as both have and at
// most `most`: whole ones, and the padded tail of an ended input. The caller
// holds the voice's lock, under which alone "writable" is cleared and the
// write block moves; a read block the title moves meanwhile only makes more
// room.
Filled fill_ring(Context context, Voice& voice, uint32_t most) {
    const uint32_t size = context.field(0, 22, 5);
    if (size == 0 || context.field(1, 31, 1) == 0) return {};
    // The write block taken modulo the ring, or the first write could land
    // past its end.
    const uint32_t write = context.field(0, 27, 5) % size, read = context.field(9, 0, 5) % size;
    const uint32_t room = write == read ? size : (read + size - write) % size;
    const size_t ready = (voice.pcm.size() + (voice.ended ? kSamplesPerBlock - 1 : 0)) / kSamplesPerBlock;
    const uint32_t blocks = uint32_t(std::min<size_t>(std::min(room, most), ready));
    if (blocks == 0) return {};
    const Bytes ring(context.get(7), size_t(size) * kBlockBytes);
    if (!ring) return {};
    const uint32_t first = std::min(blocks, size - write);
    write_blocks(ring.get() + size_t(write) * kBlockBytes, first, context, voice);
    if (blocks > first) write_blocks(ring.get(), blocks - first, context, voice);
    return {blocks, (write + blocks) % size};
}

// Moves the write block on to `write`; the caller holds both locks.
void publish(Context context, uint32_t write) {
    // Full: nothing more until the title advances its read block. "Writable"
    // is cleared first: with the write block at the read block it means an
    // empty ring, which the title, reading without our lock, would see.
    if (write == context.field(9, 0, 5) % std::max(context.field(0, 22, 5), 1u)) context.set_field(1, 31, 1, 0);
    context.set_field(0, 27, 5, write);
}

// Clears the "input ran out" status and its error flag, which a refill ends.
void clear_input_invalid(Context context) {
    if (context.field(2, 26, 5) == kInputInvalid) context.set_field(2, 26, 6, 0);
}

const char* xma_error_text(int code) {
    static const char* const kMessages[] = {
        "ok",
        "frame overread",
        "channel longer than a frame",
        "tile header",
        "channel transform bit",
        "channel transform type",
        "vector coefficients",
        "run level coefficients",
        "scale factor run",
        "no channel in subframe",
        "reserved bit",
        "vector coefficient count",
        "subframe overread",
    };
    return code >= 0 && size_t(code) < std::size(kMessages) ? kMessages[code] : "unknown error";
}

// Decodes the next frame of the current input into the voice's queue; false
// when there is nothing left to decode.
bool decode(Context context, Voice& voice) {
    const uint32_t valid = context.field(0, 20, 2);
    if (voice.ended) {
        // Refilled after the tail went out, so the next frame starts cold.
        if (valid == 0) return false;
        voice.ended = false;
        if (voice.decoder) vicious_xma_decoder_reset(voice.decoder->raw);
        clear_input_invalid(context);
        tally::add(tally::resumed, 1);
    }
    if (valid != 0 && voice.dry_since) {
        voice.dry_since.reset();
        // Refilled during the hold: the decoder's overlap and the partial
        // block carry on.
        clear_input_invalid(context);
        tally::add(tally::holds_refilled, 1);
    }
    const size_t channels = context.channels();
    uint32_t current = context.field(4, 31, 1);
    if ((valid & (1u << current)) == 0) {
        if ((valid & (1u << (1 - current))) == 0) {
            // Out of input: the title learns it at once and the tail waits
            // for a refill that would continue the stream.
            if (!voice.dry_since) {
                context.set_field(2, 26, 6, kInputInvalid | kErrorFlag);
                tally::add(tally::holds, 1);
                voice.dry_since = Clock::now();
            }
            if (Clock::now() - *voice.dry_since < kHold) return false;
            voice.dry_since.reset();
            tally::add(tally::holds_timed_out, 1);
            // The overlap tail, then nothing. The decoder keeps it: the next
            // context may go on from it.
            if (voice.decoder) {
                int16_t tail[kFrameSamples / 2 * 2];
                const size_t n = kFrameSamples / 2 * vicious_xma_decoder_channels(voice.decoder->raw);
                vicious_xma_tail(voice.decoder->raw, tail);
                voice.pcm.push(tail, n);
            }
            voice.ended = true;
            voice.trace.ended_ms = ms_since(voice.trace.since);
            context.set_field(2, 26, 6, kInputInvalid | kErrorFlag);
            return !voice.pcm.empty();
        }
        current = 1 - current;
        context.set_field(4, 31, 1, current);
        context.set_field(2, 0, 26, 0);
    }
    const uint32_t address = current == 0 ? context.get(5) : context.get(6);
    const uint32_t packets = current == 0 ? context.field(0, 0, 12) : context.field(1, 0, 12);
    const size_t data_len = size_t(packets) * kPacketBytes;
    const Bytes input(address & ~0x7ffu, data_len);
    const uint8_t* const data = input.get();
    if (!data) {
        context.set_field(0, 20 + current, 1, 0);
        return true;
    }
    size_t at = context.field(2, 0, 26);
    if (at < 32) {
        // (no frame begins in any of its packets: past the end)
        if (!vicious_xma_first_frame(data, data_len, &at)) at = data_len * 8;
    }
    if (vicious_xma_packet_t p{}; vicious_xma_packet(data, data_len, at / (kPacketBytes * 8), &p) && p.frames == 0)
        tally::add(tally::frameless, 1);
    vicious_xma_frame_t frame{};
    vicious_formats_blob_t bytes{};
    if (!vicious_xma_read_frame(data, data_len, at, &frame, &bytes)) {
        // This input is used up. Bits left that make no whole frame, with the
        // other input there: a frame may lie across the two.
        if (at + kFrameLengthBits < data_len * 8 && (valid & (1u << (1 - current))) != 0) tally::add(tally::cut_frames, 1);
        context.set_field(0, 20 + current, 1, 0);
        return true;
    }
    if (!voice.decoder) voice.decoder = first_decoder(context, voice);
    std::vector<int16_t>& pcm = voice.frame;
    pcm.clear();
    voice.trace.frames += 1;
    const size_t n = kFrameSamples * vicious_xma_decoder_channels(voice.decoder->raw);
    pcm.resize(n);
    const int code = vicious_xma_decode(voice.decoder->raw, bytes.data, bytes.len, frame.bits, pcm.data());
    if (code != 0) {
        voice.trace.bad_frames += 1;
        if (voice.trace.bad_frames <= 2) {
            std::string head = "[";
            for (size_t i = 0; i < std::min<size_t>(bytes.len, 8); ++i) {
                if (i) head += ", ";
                head += std::to_string(bytes.data[i]);
            }
            log(Level::Debug, kTarget,
                "XMA frame: did not decode at=" + std::to_string(at) + " bits=" + std::to_string(frame.bits) +
                    " head=" + head + "] e=XMA: " + xma_error_text(code));
        }
    }
    vicious_formats_free(bytes);
    size_t next = frame.has_next ? frame.next : 0;
    const uint32_t loops = context.field(0, 12, 8);
    const size_t loop_end = context.field(4, 0, 26);
    const bool ends_loop = loop_end != 0 && (frame.start == loop_end ||
                                             (frame.start < loop_end && (!frame.has_next || loop_end < frame.next)));
    // The loop start's skip belongs to the next frame: this frame's own skip
    // is used first.
    std::optional<size_t> next_skip;
    if (loops > 0 && ends_loop) {
        const size_t keep = (size_t(context.field(1, 12, 2)) + 1) * kSubframeSamples * channels;
        if (pcm.size() > keep) pcm.resize(keep);
        next = context.field(3, 0, 26);
        next_skip = size_t(context.field(1, 17, 3)) * kSubframeSamples;
        if (loops != 255) context.set_field(0, 12, 8, loops - 1);
    }
    const size_t skip = std::min(voice.skip * channels, pcm.size());
    voice.skip -= skip / channels;
    voice.pcm.push(pcm.data() + skip, pcm.size() - skip);
    if (next_skip) voice.skip = *next_skip;
    if (next == 0) context.set_field(0, 20 + current, 1, 0);
    context.set_field(2, 0, 26, uint32_t(next));
    return true;
}

HANDLE g_decoder_wake[kDecoders] = {};
// The decoder was asked to run and has not begun that pass yet: the commands
// until then need no event of their own.
std::atomic<bool> g_wake_asked[kDecoders]{};
// The contexts enabled at each thread's last pass.
std::atomic<uint32_t> g_active[kDecoders]{};

void decoder_thread(size_t half) {
    SetThreadDescription(GetCurrentThread(), half == 0 ? L"vicious XMA decoder" : L"vicious XMA decoder 2");
    // Fading voices decode to denormal floats otherwise.
    placement::console_float_mode();
    log(Level::Info, kTarget,
        "XMA decoder thread " + std::to_string(half + 1) + " of " + std::to_string(decoders()) + " started priority=" + raise_this_thread() +
            " carry=" + (carry_on() ? "true" : "false") + " gaps=" + (gaps::on() ? "true" : "false"));
    const auto reserved = record_reserve_mask();
    auto said = Clock::now();
    std::vector<uint32_t> busy;
    const bool gaps_on = gaps::on();
    resident::this_thread_stack();
    for (;;) {
        const uint64_t pass_start = gaps_on ? now_us() : 0;
        const uint64_t pass_cycles = gaps_on ? gaps::cycles_self() : 0;
        uint32_t active;
        g_wake_asked[half].exchange(false);
        {
            std::shared_lock xma(g_xma_lock);
            active = g_xma.pump(busy, half);
        }
        g_active[half].store(active, std::memory_order_relaxed);
        if (gaps_on) gaps::after_pass(pass_start, pass_cycles, active);
        if (half == 0) resident::tick();
        const DWORD cpu = GetCurrentProcessorNumber();
        tally::ran_on.fetch_or(cpu < 64 ? uint64_t(1) << cpu : 0, std::memory_order_relaxed);
        tally::add(tally::passes, 1);
        if (reserved && cpu < 64 && ((uint64_t(*reserved) >> cpu) & 1) == 1) tally::add(tally::on_reserved, 1);
        if (half == 0 && Clock::now() - said >= std::chrono::seconds(20)) {
            said = Clock::now();
            uint32_t all = 0;
            for (const auto& a : g_active) all += a.load(std::memory_order_relaxed);
            tally_line(all);
        }
        const auto rested = Clock::now();
        // A 256-byte output block lasts 2.7 ms at 48 kHz mono. With no voice
        // enabled nothing is due: enabling one wakes this thread.
        WaitForSingleObject(g_decoder_wake[half], active > 0 ? 2 : 20);
        const uint64_t rest =
            uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - rested).count());
        if (active > 0) tally::max(tally::rest_us, rest);
    }
}

// Starts the decoding threads on the first enabled voice, and has the one of
// context `index` fill rings now: a voice just enabled or read from.
void wake_decoder(uint32_t index) {
    static std::once_flag once;
    std::call_once(once, [] {
        for (size_t half = 0; half < decoders(); ++half) {
            g_decoder_wake[half] = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            std::thread(decoder_thread, half).detach();
        }
    });
    const size_t half = half_of(index);
    if (!g_wake_asked[half].exchange(true) && g_decoder_wake[half]) SetEvent(g_decoder_wake[half]);
}

// Runs an XMA command; false for one this does not know.
template <class Word>
bool xma_command(uint32_t command, Word word) {
    std::shared_lock lock(g_xma_lock);
    const Xma& xma = g_xma;
    switch (command) {
    case kEnableXma:
        xma.enable(word(0).value_or(UINT32_MAX));
        break;
    case kDisableXma:
        xma.disable(word(0).value_or(UINT32_MAX));
        break;
    case kEnableXmas:
    case kDisableXmas:
        for (uint32_t i = 0; i < uint32_t(xma.slots.size()); ++i) {
            if ((word(i / 32).value_or(0) & (1u << (i % 32))) != 0) {
                if (command == kEnableXmas)
                    xma.enable(i);
                else
                    xma.disable(i);
            }
        }
        break;
    case kAdvanceXmaRead:
        xma.advance_read(word(0).value_or(UINT32_MAX), word(1).value_or(0));
        break;
    default:
        return false;
    }
    return true;
}

int32_t WINAPI AcpHalAllocateShapeContexts(ShapeContexts* contexts) {
    if (!contexts) return kInvalidArg;
    std::lock_guard allocated(g_contexts_lock);
    if (g_contexts) return kFail;
    uint32_t counts[6];
    std::memcpy(counts, contexts->counts, sizeof counts);
    std::array<void*, 6> arrays{};
    uint32_t addresses[6] = {};
    for (size_t i = 0; i < 6; ++i) {
        if (counts[i] == 0) continue;
        const auto got = heap_alloc(size_t(counts[i]) * kContextBytes[i], 256);
        if (!got) {
            for (void* p : arrays) heap_free(p);
            return kOutOfMemory;
        }
        arrays[i] = got->first;
        addresses[i] = got->second;
    }
    std::memcpy(contexts->arrays, arrays.data(), sizeof contexts->arrays);
    std::memcpy(contexts->apu, addresses, sizeof contexts->apu);
    g_contexts = arrays;
    {
        std::unique_lock xma(g_xma_lock);
        g_xma.array = uintptr_t(arrays[4]);
        g_xma.slots.clear();
        for (uint32_t i = 0; i < counts[4]; ++i) g_xma.slots.push_back(std::make_unique<Slot>());
        g_xma.make_bits();
    }
    // Every voice's buffers, made now rather than as the voices play.
    std::lock_guard spare(g_buffers_lock);
    g_buffers_room = std::max<size_t>(g_buffers_room, counts[4]);
    g_buffers.reserve(g_buffers_room);
    while (g_buffers.size() < counts[4]) g_buffers.push_back(new_buffers());
    return S_OK_;
}

int32_t WINAPI AcpHalReleaseShapeContexts() {
    std::lock_guard allocated(g_contexts_lock);
    if (!g_contexts) return kFail;
    {
        std::unique_lock xma(g_xma_lock);
        g_xma.array = 0;
        g_xma.slots.clear();
    }
    for (void* p : *g_contexts) heap_free(p);
    g_contexts.reset();
    return S_OK_;
}

// ---- The audio coprocessor --------------------------------------------------------------------

constexpr uint32_t kLoadFlowgraph = 1;
constexpr uint32_t kRegisterMessages = 2;
constexpr uint32_t kUnregisterMessages = 3;

constexpr uint32_t kFlowgraphCompleted = 0x02;
constexpr uint32_t kCommandCompleted = 0x10;
constexpr uint32_t kDisconnected = 0x80;

// Audio frames of 128 samples at 48 kHz.
constexpr uint64_t kFramesPerSecond = 375;

#pragma pack(push, 1)
struct Message {
    uint32_t kind;
    uint32_t dropped;
    uint32_t usec;
    uint8_t data[16];
};
#pragma pack(pop)
static_assert(sizeof(Message) == 28);

struct State {
    bool connected = false;
    // Message kinds the title registered for.
    uint32_t mask = 0;
    std::deque<Message> messages;
    // Queue size given to connect.
    size_t capacity = 0;
    // Messages lost to a full queue since the last one queued.
    uint32_t dropped = 0;
    Clock::time_point since = Clock::now();

    uint64_t usec() const {
        return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - since).count());
    }
    uint32_t frame() const { return uint32_t(usec() * kFramesPerSecond / 1'000'000); }

    // Queues a registered message; a full queue drops it and counts it in
    // the next one that fits.
    void post(uint32_t kind, const void* data, size_t len) {
        if ((mask & kind) == 0) return;
        if (messages.size() >= capacity) {
            dropped = dropped == UINT32_MAX ? dropped : dropped + 1;
            if (enabled(Level::Trace, kTarget))
                log(Level::Trace, kTarget,
                    "audio coprocessor: message dropped kind=" + std::to_string(kind) +
                        " dropped=" + std::to_string(dropped));
            return;
        }
        Message m{};
        m.kind = kind;
        m.dropped = dropped;
        dropped = 0;
        m.usec = uint32_t(usec());
        if (len) std::memcpy(m.data, data, len);
        messages.push_back(m);
    }
};

struct Acp;

struct AcpMethods {
    int32_t(WINAPI* connect)(Acp*, uint32_t, uint32_t);
    int32_t(WINAPI* disconnect)(Acp*);
    int32_t(WINAPI* submit)(Acp*, uint32_t, uint64_t, uint32_t, const void*, uint32_t);
    bool(WINAPI* pop_message)(Acp*, Message*);
    uint32_t(WINAPI* message_count)(Acp*);
    void(WINAPI* release)(Acp*);
};

// The interface object: its method table, then our state.
struct Acp {
    const AcpMethods* vtable;
    std::mutex lock;
    State state;
};

int32_t WINAPI acp_connect(Acp* self, uint32_t commands, uint32_t messages) {
    if (commands == 0) return kInvalidArg;
    std::lock_guard g(self->lock);
    self->state.connected = true;
    self->state.capacity = messages;
    return S_OK_;
}

int32_t WINAPI acp_disconnect(Acp* self) {
    std::lock_guard g(self->lock);
    if (!self->state.connected) return kFail;
    self->state.post(kDisconnected, nullptr, 0);
    self->state.connected = false;
    return S_OK_;
}

// Done at once: message registrations take effect, a flowgraph completes
// unprocessed, a command with an id is acknowledged, and its notification
// word is set.
int32_t WINAPI acp_submit(Acp* self, uint32_t command, uint64_t id, uint32_t, const void* data,
                          uint32_t notification) {
    static std::mutex seen_lock;
    static uint64_t seen = 0;
    if (diagnostics() && command < 64) {
        bool first;
        {
            std::lock_guard g(seen_lock);
            first = (seen & (uint64_t(1) << command)) == 0;
            seen |= uint64_t(1) << command;
        }
        if (first)
            log(Level::Debug, kTarget, "audio coprocessor: first command of this kind command=" + std::to_string(command));
    }
    const auto word = [data](size_t at) -> std::optional<uint32_t> {
        if (!data) return std::nullopt;
        uint32_t v;
        std::memcpy(&v, static_cast<const uint8_t*>(data) + 4 * at, 4);
        return v;
    };
    // The state's lock guards the registrations and the message queue, which
    // an XMA command does not touch, so it is not held across one: the
    // title's other calls on the object (its message reads) do not wait
    // behind a context's lock.
    switch (command) {
    case kRegisterMessages: {
        std::lock_guard g(self->lock);
        self->state.mask |= word(0).value_or(0);
        break;
    }
    case kUnregisterMessages: {
        std::lock_guard g(self->lock);
        self->state.mask &= ~word(0).value_or(0);
        break;
    }
    case kLoadFlowgraph: {
        const uint32_t flowgraph = word(1).value_or(0);
        std::lock_guard g(self->lock);
        self->state.post(kFlowgraphCompleted, &flowgraph, 4);
        break;
    }
    default:
        // shortcut: context updates and the other SHAPE units' commands are
        // acknowledged but not carried out; add them when a title sends them
        // (each kind is logged once above).
        xma_command(command, word);
        break;
    }
    if (id != 0) {
        std::lock_guard g(self->lock);
        uint8_t done[16];
        std::memcpy(done, &command, 4);
        std::memcpy(done + 4, &id, 8);
        const uint32_t frame = self->state.frame();
        std::memcpy(done + 12, &frame, 4);
        self->state.post(kCommandCompleted, done, sizeof done);
    }
    // A u32 in a heap block, which the title reads as volatile.
    if (notification != 0)
        if (uint8_t* w = heap_unmap(notification)) *reinterpret_cast<volatile uint32_t*>(w) = 1;
    return S_OK_;
}

bool WINAPI acp_pop_message(Acp* self, Message* out) {
    Message m;
    {
        std::lock_guard g(self->lock);
        if (self->state.messages.empty()) return false;
        m = self->state.messages.front();
        self->state.messages.pop_front();
    }
    if (out) std::memcpy(out, &m, sizeof m);
    return true;
}

uint32_t WINAPI acp_message_count(Acp* self) {
    std::lock_guard g(self->lock);
    return uint32_t(self->state.messages.size());
}

void WINAPI acp_release(Acp* self) { delete self; }

// (each timed as audio for the call times, VICIOUS_CALL_TIMES)
const AcpMethods kAcpMethods = {
    ct::timed<&acp_connect, ct::Group::Audio>,
    ct::timed<&acp_disconnect, ct::Group::Audio>,
    ct::timed<&acp_submit, ct::Group::Audio>,
    ct::timed<&acp_pop_message, ct::Group::Audio>,
    ct::timed<&acp_message_count, ct::Group::Audio>,
    acp_release};

int32_t WINAPI AcpHalCreate(Acp** out) {
    if (!out) return kInvalidArg;
    auto* acp = new Acp{&kAcpMethods, {}, {}};
    *out = acp;
    return S_OK_;
}

}  // namespace

uint64_t now_us() {
    static const auto start = Clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count()) + 1;
}

// Raises the calling thread for audio: time critical, then the "Pro Audio"
// multimedia class. What took effect.
const char* raise_this_thread() {
    using Characteristics = HANDLE(WINAPI*)(const wchar_t*, DWORD*);
    static const auto set = [] {
        const HMODULE avrt = LoadLibraryExW(L"avrt.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return avrt ? reinterpret_cast<Characteristics>(GetProcAddress(avrt, "AvSetMmThreadCharacteristicsW")) : nullptr;
    }();
    DWORD index = 0;
    const bool critical = SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL) != 0;
    const bool mmcss = set && set(L"Pro Audio", &index) != nullptr;
    // Full execution speed: Windows neither clocks the thread down nor moves it to an efficiency core.
    THREAD_POWER_THROTTLING_STATE speed{THREAD_POWER_THROTTLING_CURRENT_VERSION, THREAD_POWER_THROTTLING_EXECUTION_SPEED, 0};
    SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &speed, sizeof speed);
    if (mmcss) return "Pro Audio (MMCSS)";
    return critical ? "time critical (MMCSS refused)" : "normal (raising refused)";
}

const Module& module() {
    static const Module m = [] {
        // The title's WASAPI stream is watched only for these switches
        // (device.cpp).
        if (gaps::on() || resident::mode() != resident::Mode::Off) device::install();
        return Module{"audio",
                      {"acphal.dll"},
                      {exported("AcpHalAllocateShapeContexts", ct::timed<&AcpHalAllocateShapeContexts, ct::Group::Audio>),
                       exported("AcpHalReleaseShapeContexts", ct::timed<&AcpHalReleaseShapeContexts, ct::Group::Audio>),
                       exported("AcpHalCreate", ct::timed<&AcpHalCreate, ct::Group::Audio>), exported("ApuAlloc", ct::timed<&ApuAlloc, ct::Group::Audio>),
                       exported("ApuCreateHeap", ct::timed<&ApuCreateHeap, ct::Group::Audio>), exported("ApuFree", ct::timed<&ApuFree, ct::Group::Audio>),
                       exported("ApuIsVirtualAddressValid", ct::timed<&ApuIsVirtualAddressValid, ct::Group::Audio>),
                       exported("ApuMapApuAddress", ct::timed<&ApuMapApuAddress, ct::Group::Audio>),
                       exported("ApuMapVirtualAddress", ct::timed<&ApuMapVirtualAddress, ct::Group::Audio>)}};
    }();
    return m;
}

}  // namespace vicious::hle::audio

// With this module's trace log (diagnostics builds): logs once a second what
// a Sleep(1) takes in this process (the title's millisecond waits get the
// same).
extern "C" void vicious_hle_audio_timing_probe(void) {
    using namespace vicious::hle;
    if (!enabled(Level::Trace, "audio")) return;
    std::thread([] {
        SetThreadDescription(GetCurrentThread(), L"vicious timing probe");
        for (;;) {
            Sleep(1000);
            const auto at = std::chrono::steady_clock::now();
            Sleep(1);
            const float ms =
                std::chrono::duration<float>(std::chrono::steady_clock::now() - at).count() * 1000.0f;
            log(Level::Trace, "audio", "Sleep(1): took ms=" + fixed(ms, 3));
        }
    }).detach();
}
