// A title function run again for threads the title was not built for
// (cpp\bridge\loader.h; the thunk is replay.asm).
//
// The title keeps a copy of its render state per recording thread ("slot")
// and its state setters have two ways through them: on a recording thread
// (a flag byte in the thread's TLS block is 1) a setter changes that
// thread's slot, found by an index byte beside the flag; on any other
// thread it changes every slot, with code written out for the slots the
// build has. Slots added behind the title's back are reached by the first
// way and not by the second.
//
// So each such function is detoured to a thunk. On a recording thread the
// thunk is a jump to the function. Elsewhere it first calls the function
// once for every added slot with the thread's TLS bytes saying "recording
// thread, that slot", so the function does for the added slot what it is
// about to do for the title's own, by its own code; then, with the bytes as
// they were, it calls it as the title did, last, so that what the function
// leaves in the calling thread's own state is what the title leaves there.
// Functions the function calls meanwhile see the same bytes and follow. A
// detoured function entered while another one's call is under way on the
// thread (flag 0) is not run again by itself: the outer one's added runs
// went through it, once per slot.
//
// Some setters store to the calling thread's slot only and mark every slot
// dirty. Those are not run again: the thunk sets their dirty bits in the
// added slots' words after the call.
//
// What must hold of a function for this to be the same as a longer loop in
// it is the caller's to know: that it does nothing else that a repeat with
// the same arguments would change.
//
// The thunk passes on rcx, rdx, r8, r9, r10, xmm0 to xmm3 and eight stack
// arguments, afresh for each run, and returns the last run's rax and xmm0.
#include <windows.h>

#include <intrin.h>

#include <atomic>
#include <cstring>
#include <vector>

#include "bridge/loader.h"
#include "loader/decode.h"

namespace {

// The most slots that can be added.
constexpr size_t kMaxAdded = 16;

// The index byte of each added slot's thread, and how many there are.
std::atomic<uint8_t> added[kMaxAdded]{};
std::atomic<size_t> added_count{0};
// Calls that were run again (diagnostics).
std::atomic<size_t> replayed{0};

// Detoured functions under way on this thread with the flag 0, the index
// byte the thread had before its first added run, and whether the thread's
// two bytes are an added slot's now.
thread_local uint32_t depth = 0;
thread_local uint8_t index_was = 0;
thread_local bool faked = false;

// Where the three rows of the slots' dirty words are (a word per slot).
std::atomic<uintptr_t> dirty_rows[3]{};

// A detoured function: what runs it as it was. The thunk reads this at +0.
struct Entry {
    std::atomic<uintptr_t> original;
    // Not 0: the function is not run again; these bits are set in the added
    // slots' dirty words after it instead (off a recording thread it stores
    // to the first slot only and marks every slot).
    uint32_t dirty;
};
static_assert(offsetof(Entry, original) == 0);

}  // namespace

extern "C" {
// Where the thread's TLS array holds the title's block (the index by 8),
// and the offsets in the block of the flag and the index bytes. The thunk
// reads the first two.
std::atomic<size_t> vicious_replay_tls_slot{0};
std::atomic<size_t> vicious_replay_flag_at{0};
std::atomic<size_t> vicious_replay_index_at{0};
void vicious_replay_thunk(void);
}

namespace {

// The calling thread's block of the title's static TLS.
uintptr_t block() {
    // The TEB's pointer to the calling thread's TLS array, which has a slot
    // for every TLS index of the process.
    const uintptr_t array = uintptr_t(__readgsqword(0x58));
    return *reinterpret_cast<const uintptr_t*>(array + vicious_replay_tls_slot.load(std::memory_order_relaxed));
}

}  // namespace

extern "C" {

// Called by the thunk with the flag 0, before the function's first run: how
// many more runs follow it.
uint32_t vicious_replay_begin(const Entry* entry) {
    if (entry->dirty != 0)
        // Not a call under way in the sense of the others: what it calls is
        // run again as if called by itself.
        return 0;
    const uint32_t d = depth;
    depth = d + 1;
    if (d > 0) return 0;
    return uint32_t(added_count.load(std::memory_order_relaxed));
}

// Before each added run (`left` of them still to make, this one counted):
// the thread's bytes say it records for that slot.
void vicious_replay_pass(const Entry*, uint32_t left) {
    const size_t count = added_count.load(std::memory_order_relaxed);
    if (left > count) return;
    const size_t slot = count - left;
    const uintptr_t b = block();
    // The title's TLS block of this thread, which a thread running title
    // code has, at the offsets of the title's two bytes.
    auto* index = reinterpret_cast<uint8_t*>(b + vicious_replay_index_at.load(std::memory_order_relaxed));
    if (slot == 0) {
        index_was = *index;
        faked = true;
        replayed.fetch_add(1, std::memory_order_relaxed);
    }
    *index = added[slot].load(std::memory_order_relaxed);
    *reinterpret_cast<uint8_t*>(b + vicious_replay_flag_at.load(std::memory_order_relaxed)) = 1;
}

// After the added runs, before the function runs as the title called it
// (last, so what it leaves in the calling thread's own state is what the
// title left there): the thread's two bytes as they were.
void vicious_replay_restore(const Entry*) {
    const bool was = faked;
    faked = false;
    if (!was) return;
    const uintptr_t b = block();
    *reinterpret_cast<uint8_t*>(b + vicious_replay_index_at.load(std::memory_order_relaxed)) = index_was;
    *reinterpret_cast<uint8_t*>(b + vicious_replay_flag_at.load(std::memory_order_relaxed)) = 0;
}

void vicious_replay_end(const Entry* entry) {
    const uint32_t dirty = entry->dirty;
    if (dirty == 0) {
        depth = depth - 1;
        return;
    }
    const size_t count = added_count.load(std::memory_order_acquire);
    for (size_t k = 0; k < count; ++k) {
        const size_t slot = size_t(added[k].load(std::memory_order_relaxed)) + 1;
        for (const auto& row : dirty_rows) {
            // A dirty word of an added slot, in memory the caller of
            // vicious_loader_replay_dirty keeps for good; its thread clears
            // bits in it meanwhile.
            auto* word = reinterpret_cast<uint32_t*>(row.load(std::memory_order_relaxed) + slot * 4);
            std::atomic_ref<uint32_t>(*word).fetch_or(dirty, std::memory_order_relaxed);
        }
    }
}

}  // extern "C"

namespace {

using vicious::loader::Flow;
using vicious::loader::Insn;

// The first whole instructions of the function at `target`, five bytes or
// more, with the offsets of the 32-bit fields that are relative to the
// instruction's end (RIP-relative operands, direct calls): what a detour
// displaces. False if they hold a branch, or if code of the function up to
// `end` branches into them. [target, end) is mapped code that starts at an
// instruction.
bool displaced(uintptr_t target, uintptr_t end, std::vector<uint8_t>& bytes, std::vector<size_t>& relative) {
    const uint8_t* code = reinterpret_cast<const uint8_t*>(target);
    const size_t n = end - target;
    size_t len = 0;
    relative.clear();
    while (len < 5) {
        const Insn ins = vicious::loader::decode(code + len, n - len, uint64_t(target) + len);
        if (!ins.ok()) return false;
        const Flow f = flow(ins);
        if (f == Flow::Next) {
            if (ins.ip_rel()) {
                if (ins.disp_size() != 4) return false;
                relative.push_back(len + ins.disp_offset());
            }
        } else if (f == Flow::Call && ins.len() == 5 && code[len] == 0xE8) {
            // `call rel32`: its field is aimed like a RIP-relative one.
            relative.push_back(len + 1);
        } else {
            return false;
        }
        len += ins.len();
    }
    for (size_t pos = len; pos < n;) {
        const Insn ins = vicious::loader::decode(code + pos, n - pos, uint64_t(target) + pos);
        if (!ins.ok()) break;
        const Flow f = flow(ins);
        if (f == Flow::ConditionalBranch || f == Flow::Branch) {
            const uint64_t to = ins.near_target();
            if (to > target && to < target + len) return false;
        }
        pos += ins.len();
    }
    bytes.assign(code, code + len);
    return true;
}

int32_t detour_with(uintptr_t target, const std::vector<uint8_t>& bytes, const std::vector<size_t>& relative,
                    uintptr_t hook, uintptr_t* original, uintptr_t* value) {
    return vicious_loader_detour(target, bytes.data(), bytes.size(), relative.data(), relative.size(), hook, original,
                                 value);
}

}  // namespace

// vicious_loader_detour with the displaced instructions found by decoding the
// function [target, end): refused if its first five bytes hold a branch or
// are branched into.
extern "C" int32_t vicious_loader_detour_found(uintptr_t target, uintptr_t end, uintptr_t hook, uintptr_t* original,
                                               uintptr_t* value) {
    std::vector<uint8_t> bytes;
    std::vector<size_t> relative;
    if (!displaced(target, end, bytes, relative)) {
        *value = target;
        return VICIOUS_LOADER_DETOUR_OTHER_CODE;
    }
    return detour_with(target, bytes, relative, hook, original, value);
}

// The displaced bytes and their relative fields for [target, end) (pure,
// for the tests): the length, or 0 when refused; `relative` has room for 8.
extern "C" size_t vicious_loader_displaced(uintptr_t target, uintptr_t end, uint8_t out[32], size_t* relative,
                                           size_t* relative_count) {
    std::vector<uint8_t> bytes;
    std::vector<size_t> rel;
    if (!displaced(target, end, bytes, rel) || bytes.size() > 32 || rel.size() > 8) return 0;
    std::memcpy(out, bytes.data(), bytes.size());
    std::memcpy(relative, rel.data(), rel.size() * sizeof(size_t));
    *relative_count = rel.size();
    return bytes.size();
}

extern "C" void vicious_loader_replay_bytes(uint32_t tls_index, size_t flag_at, size_t index_at) {
    vicious_replay_tls_slot.store(size_t(tls_index) * 8, std::memory_order_relaxed);
    vicious_replay_flag_at.store(flag_at, std::memory_order_relaxed);
    vicious_replay_index_at.store(index_at, std::memory_order_relaxed);
}

extern "C" void vicious_loader_replay_for(const uint8_t* index_bytes, size_t count) {
    count = count < kMaxAdded ? count : kMaxAdded;
    for (size_t slot = 0; slot < count; ++slot) added[slot].store(index_bytes[slot], std::memory_order_relaxed);
    added_count.store(count, std::memory_order_release);
}

extern "C" void vicious_loader_replay_dirty(const uintptr_t rows[3]) {
    for (size_t i = 0; i < 3; ++i) dirty_rows[i].store(rows[i], std::memory_order_relaxed);
}

// Detours each function of `functions` to the replay thunk; the ones that
// could not be detoured go to `failed` (room for `count`), with why: their
// number. vicious_loader_replay_bytes is called first. Each range is a whole
// function of mapped title code; no title code runs yet.
extern "C" size_t vicious_loader_replay_install(const vicious_loader_replay_function* functions, size_t count,
                                                vicious_loader_replay_failure* failed) {
    // One stub per function: `mov r11, entry; mov rax, thunk; jmp rax`.
    constexpr size_t kStub = 24;
    Entry* entries = new Entry[count ? count : 1];
    for (size_t i = 0; i < count; ++i) {
        entries[i].original.store(0, std::memory_order_relaxed);
        entries[i].dirty = functions[i].dirty;
    }
    const size_t bytes = count * kStub > 0 ? count * kStub : 1;
    const uintptr_t stubs = uintptr_t(VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    size_t failures = 0;
    if (stubs == 0) {
        for (size_t i = 0; i < count; ++i) failed[i] = {functions[i].start, VICIOUS_LOADER_DETOUR_NO_ROOM, functions[i].start};
        return count;
    }
    for (size_t i = 0; i < count; ++i) {
        uint8_t code[kStub];
        std::memset(code, 0xCC, kStub);
        const uint64_t entry = uint64_t(uintptr_t(&entries[i]));
        const uint64_t thunk = uint64_t(uintptr_t(&vicious_replay_thunk));
        code[0] = 0x49, code[1] = 0xBB;
        std::memcpy(code + 2, &entry, 8);
        code[10] = 0x48, code[11] = 0xB8;
        std::memcpy(code + 12, &thunk, 8);
        code[20] = 0xFF, code[21] = 0xE0;
        std::memcpy(reinterpret_cast<void*>(stubs + i * kStub), code, kStub);
    }
    DWORD old = 0;
    VirtualProtect(reinterpret_cast<void*>(stubs), bytes, PAGE_EXECUTE_READ, &old);
    for (size_t i = 0; i < count; ++i) {
        // A whole function of mapped code; the detour displaces whole
        // instructions with no branch among them and none into them, found
        // by decoding.
        const uintptr_t target = functions[i].start;
        std::vector<uint8_t> displaced_bytes;
        std::vector<size_t> relative;
        uintptr_t value = 0;
        int32_t code = VICIOUS_LOADER_DETOUR_OTHER_CODE;
        if (displaced(target, functions[i].end, displaced_bytes, relative))
            code = detour_with(target, displaced_bytes, relative, stubs + i * kStub,
                               reinterpret_cast<uintptr_t*>(&entries[i].original), &value);
        else
            value = target;
        if (code != 0) failed[failures++] = {target, code, value};
    }
    return failures;
}
