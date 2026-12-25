// The record guard, on the supported build: a guard on
// the title's own 16-bit record-set overflow.
//
// The bug: a record set (container of 0x30 bytes: +8 base, +0x18 type mask,
// +0x20 id mask, +0x24 count, +0x26 used, +0x28 cap, +0x2a flags, u16 each)
// grows in reserve/grow 0x144da2e30: the new capacity is computed in 32 bits
// but stored with `mov [r14+0x28],di` (0x144da2eb0), so a set whose live
// records pass 0xffe0 bytes gets cap 0x00e0 and the next pushes write about
// 64 KiB below its buffer. Type-0x1a records (48 bytes, pushed only by
// 0x144e4e010) are never dropped by the compaction's dedup pass
// (0x144e4e59e `cmp bl,0x1a; je keep`), so such a set holds every event
// pushed since its last clear: 1,365 of them reach 0xfff0.
//
// The guard (entry hook at the type-0x1a pusher 0x144e4e010; every byte
// relied on compared with the image first, nothing placed on a difference,
// and only for the build the base's own hook tables know). The pusher has no
// "not added" result, so a push cannot be refused. Instead, when a push
// would take a set past what the 16-bit field holds (used + 0x30 > 0xff00 and
// the LIVE records + 0x30 > 0xff00), the guard does what the title's own dedup
// does to records it drops: the oldest live records are killed with the
// title's 0x144e4e790 until the live bytes are <= 0x8000, then the title's
// compact 0x145296600 runs on the set. Each intervention counts
// recset_guard_refused.
//
// Failures in our part are caught (guard); the title's kill and compact are
// called outside the catch.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <optional>

#include "hle/guards/guards.h"

namespace vicious::hle::guards {
namespace {

constexpr std::string_view kTarget = "recguard";

// The type-0x1a pusher and its prologue (push r14; push rsi; push rdi; push
// rbx; sub rsp,0x28).
constexpr size_t PUSHER = 0x04e4'e010;
constexpr uint8_t PUSHER_PROLOGUE[9] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x28};
// The title's record kill and compaction.
constexpr size_t KILL = 0x04e4'e790;
constexpr size_t COMPACT = 0x0529'6600;
// The pusher's only call site returns here (in 0x144e4df30).
constexpr size_t WRAP_RET = 0x04e4'df4e;

constexpr uint8_t kPusherBytes[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x28, 0x4d, 0x89, 0xce, 0x4c, 0x89, 0xc3,
                                    0x41, 0xb0, 0x1a, 0x41, 0xb1, 0x20, 0x48, 0x89, 0xce, 0xe8, 0x63, 0x4d, 0xf5, 0xff};
constexpr uint8_t kKillBytes[] = {0x56, 0x48, 0x83, 0xec, 0x20, 0x0f, 0xb7, 0x41, 0x0c, 0xa9, 0x00, 0x10,
                                  0x00, 0x00, 0x75, 0x1a, 0x25, 0xff, 0xef, 0x00, 0x00, 0xc7, 0x41, 0x08,
                                  0x00, 0x00, 0x00, 0x00, 0xc6, 0x41, 0x0f, 0x00, 0x66, 0x89, 0x41, 0x0c};
constexpr uint8_t kKillRelease[] = {0x48, 0x89, 0xce, 0xe8, 0xde, 0x34, 0xf8, 0xff};
constexpr uint8_t kCompactBytes[] = {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41,
                                     0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x18};
constexpr uint8_t kGrowCap[] = {0x49, 0x89, 0x5e, 0x08, 0x66, 0x41, 0x89, 0x7e, 0x28};
constexpr uint8_t kDedup[] = {0x80, 0xfb, 0x1a, 0x74, 0xb8};
constexpr uint8_t kCallSite[] = {0xe8, 0xc2, 0x00, 0x00, 0x00};

// Every byte relied on.
const Check kChecks[] = {
    // push r14; push rsi; push rdi; push rbx; sub rsp,0x28; mov r14,r9; mov rbx,r8; mov r8b,0x1a; mov r9b,0x20; mov rsi,rcx; call push
    {PUSHER, kPusherBytes, "type-0x1a pusher 0x144e4e010"},
    // push rsi; sub rsp,0x20; movzx eax,word [rcx+0xc]; test eax,0x1000; jne release; and eax,0xefff; mov dword [rcx+8],0; mov byte [rcx+0xf],0; mov [rcx+0xc],ax
    {KILL, kKillBytes, "record kill 0x144e4e790"},
    // its release branch: mov rsi,rcx; call 0x144dd1ca0
    {0x04e4'e7ba, kKillRelease, "record kill's release call"},
    {COMPACT, kCompactBytes, "compact 0x145296600"},
    // the premise: grow stores the new cap with a 16-bit move (mov [r14+8],rbx; mov [r14+0x28],di)
    {0x04da'2eac, kGrowCap, "grow's 16-bit cap store 0x144da2eb0"},
    // the premise: dedup keeps duplicate type-0x1a records (cmp bl,0x1a; je)
    {0x04e4'e59e, kDedup, "dedup's type-0x1a exemption 0x144e4e59e"},
    // the only call site: call 0x144e4e010 (returns to 0x144e4df4e)
    {0x04e4'df49, kCallSite, "the pusher's call site 0x144e4df49"},
};

// A push is "near" when it would take `used` past this.
constexpr uint32_t NEAR = 0xff00;
// The oldest live records are killed down to this many live bytes.
constexpr uint32_t KEEP = 0x8000;
constexpr uint64_t TOLD_MOST = 16;

std::atomic<bool> placed{false};
std::atomic<uint64_t> base_at{0}, size_of_image{0};
std::atomic<uint64_t> near_seen{0}, refused{0}, dropped{0}, broken{0}, after_bad{0};

std::string ex(uint64_t a) { return guards::ex(a, base_at.load(std::memory_order_relaxed), size_of_image.load(std::memory_order_relaxed)); }

// ---- the set's header ----

struct Head {
    uint64_t base = 0;
    uint16_t count = 0, used = 0, cap = 0, flags = 0;
};

Head head_from(const uint8_t* b) {
    Head h;
    std::memcpy(&h.base, b + 8, 8);
    std::memcpy(&h.count, b + 0x24, 2);
    std::memcpy(&h.used, b + 0x26, 2);
    std::memcpy(&h.cap, b + 0x28, 2);
    std::memcpy(&h.flags, b + 0x2a, 2);
    return h;
}

// `c` is a set the title is pushing into on this thread (mapped).
Head head(uint64_t c) {
    uint8_t b[0x30];
    const volatile uint8_t* p = reinterpret_cast<const volatile uint8_t*>(c);
    for (size_t i = 0; i < sizeof b; ++i) b[i] = p[i];
    return head_from(b);
}

std::string head_text(const Head& h) {
    return "count " + std::to_string(h.count) + " used " + hex(h.used) + " (" + std::to_string(h.used) + ") cap " +
           hex(h.cap) + " flags " + hex(h.flags) + " base " + hex(h.base);
}

struct Rec {
    uint64_t at;
    uint8_t size, type;
};

std::array<uint8_t, 16> read16(uint64_t at) {
    std::array<uint8_t, 16> r;
    const volatile uint8_t* p = reinterpret_cast<const volatile uint8_t*>(at);
    for (size_t i = 0; i < 16; ++i) r[i] = p[i];
    return r;
}

// The records of `h` from the newest (base + cap - used) to the oldest; none
// when the walk breaks (a size < 0x10, a type > 0x24, a record past base +
// cap, or sizes not summing to `used`).
std::optional<std::vector<Rec>> records(const Head& h) {
    if (h.cap == 0 || h.used > h.cap || h.base < (1ull << 16) || h.base >= (1ull << 47) ||
        uint32_t(h.count) * 0x10 > uint32_t(h.used))
        return std::nullopt;
    const uint64_t end = h.base + h.cap;
    uint64_t pos = end - h.used;
    std::vector<Rec> v;
    v.reserve(h.count);
    for (uint16_t i = 0; i < h.count; ++i) {
        if (pos + 0x10 > end) return std::nullopt;
        const auto r = read16(pos);
        const uint8_t size = r[0xe], ty = r[0xf];
        if (size < 0x10 || ty > 0x24 || pos + size > end) return std::nullopt;
        v.push_back({pos, size, ty});
        pos += size;
    }
    if (pos != end) return std::nullopt;
    return v;
}

// Which records to kill (oldest live first) so that the live bytes are at
// most `keep`: their addresses.
std::vector<uint64_t> oldest_to_kill(const std::vector<Rec>& recs, uint32_t keep) {
    uint32_t live = 0;
    for (const Rec& r : recs)
        if (r.type != 0) live += r.size;
    std::vector<uint64_t> kill;
    for (auto it = recs.rbegin(); it != recs.rend(); ++it) {
        if (live <= keep) break;
        if (it->type != 0) {
            kill.push_back(it->at);
            live -= it->size;
        }
    }
    return kill;
}

// The title function that called the pusher's only caller (two calls up),
// read from the stack above the return slot; 0 if the slot is not the known
// one.
uint64_t push_site(uint64_t ret, uint64_t ret_slot) {
    const uint64_t base = base_at.load(std::memory_order_relaxed);
    if (ret != base + WRAP_RET) return 0;
    // 0x144e4df30: push rsi; sub rsp,0x30; call -> its own return is 0x40 above.
    uint64_t v;
    std::memcpy(&v, reinterpret_cast<const void*>(ret_slot + 0x40), 8);
    return v;
}

std::string site_text(uint64_t site) { return site == 0 ? std::string("unknown") : ex(site); }

// ---- the routine ----

thread_local bool busy = false;

using TitleFn = void (*)(uint64_t);

// What a near push asks of the title: the records to kill, the header
// before, and the frame and site for the line.
struct Plan {
    std::vector<uint64_t> kill;
    Head before;
    uint64_t frame, site;
};

// A push that would take the set past 0xff00 bytes: what the title is to do
// first, if anything.
std::optional<Plan> near(uint64_t c, const Head& h, uint64_t site) {
    near_seen.fetch_add(1, std::memory_order_relaxed);
    const uint64_t frame = frames_begun();
    const auto recs = records(h);
    if (!recs) {
        if (broken.fetch_add(1, std::memory_order_relaxed) < TOLD_MOST)
            log(Level::Warn, kTarget,
                "recset guard: set " + hex(c) + " near the 16-bit limit but its walk is broken already (nothing done): " +
                    head_text(h) + " frame " + std::to_string(frame));
        return std::nullopt;
    }
    uint32_t live = 0;
    for (const Rec& r : *recs)
        if (r.type != 0) live += r.size;
    // Dead records the title's own compaction will reclaim at the next full reserve.
    if (live + 0x30 <= NEAR) return std::nullopt;
    return Plan{oldest_to_kill(*recs, KEEP), h, frame, site};
}

// After the title's kill and compact ran on `c`: the check and the line.
void acted(uint64_t c, const Plan& plan) {
    const Head after = head(c);
    const bool ok = records(after).has_value() && uint32_t(after.used) + 0x30 <= NEAR;
    if (!ok) after_bad.fetch_add(1, std::memory_order_relaxed);
    const uint64_t n = refused.fetch_add(1, std::memory_order_relaxed) + 1;
    dropped.fetch_add(plan.kill.size(), std::memory_order_relaxed);
    if (n <= TOLD_MOST || !ok)
        say(Level::Warn, kTarget,
            "recset guard: recset_guard_refused " + std::to_string(n) + ": set " + hex(c) + " frame " +
                std::to_string(plan.frame) + ": before " + head_text(plan.before) + "; dropped the oldest " +
                std::to_string(plan.kill.size()) + " records (title kill 0x144e4e790) and compacted (0x145296600): after " +
                head_text(after) + (ok ? "" : " (AFTER CHECK FAILED)") + "; push site " + site_text(plan.site));
}

// Entry of the type-0x1a pusher (rcx = the set).
void e_pusher(Regs* regs) {
    if (busy) return;
    const uint64_t c = regs->rcx, ret = regs->ret, ret_slot = uint64_t(&regs->ret);
    // Our part: whether the push fits (nothing of the title's runs in here).
    const std::optional<Plan> plan = guard<std::optional<Plan>>("recset guard: type-0x1a pusher entry", [&]() -> std::optional<Plan> {
        if (c == 0 || (c & 7) != 0 || c >= (1ull << 47)) return std::nullopt;
        // The set's `used`, all that a push far from the limit reads.
        if (uint32_t(*reinterpret_cast<const volatile uint16_t*>(c + 0x26)) + 0x30 <= NEAR) return std::nullopt;
        return near(c, head(c), push_site(ret, ret_slot));
    });
    if (!plan) return;
    // The title's own kill and compact, outside the catch.
    busy = true;
    const uintptr_t base = uintptr_t(base_at.load(std::memory_order_relaxed));
    const TitleFn kill_fn = reinterpret_cast<TitleFn>(base + KILL);
    const TitleFn compact_fn = reinterpret_cast<TitleFn>(base + COMPACT);
    for (const uint64_t at : plan->kill) kill_fn(at);
    compact_fn(c);
    busy = false;
    guard("recset guard: after the compact", [&] { acted(c, *plan); });
}

std::string text() {
    const auto n = [](const std::atomic<uint64_t>& a) { return std::to_string(a.load(std::memory_order_relaxed)); };
    return "recset_guard_refused " + n(refused) + " (records dropped " + n(dropped) + "; MUST BE 0: after-check failed " +
           n(after_bad) + "), near pushes " + n(near_seen) + ", broken sets " + n(broken);
}

}  // namespace

void record_guard_install(uintptr_t base, size_t size, bool known_build) {
    if (!known_build) {
        log(Level::Warn, kTarget, "recset guard: not a build the hook tables know; nothing placed");
        return;
    }
    if (size < COMPACT + 0x200) {
        log(Level::Warn, kTarget, "recset guard: the image is too small for its places; nothing placed");
        return;
    }
    const auto bad = differences(base, size, kChecks);
    if (!bad.empty()) {
        std::string list;
        for (const auto& b : bad) list += (list.empty() ? "" : "; ") + b;
        say(Level::Error, kTarget, "recset guard: the image's bytes differ from the known build's; nothing placed: " + list);
        return;
    }
    base_at.store(base, std::memory_order_relaxed);
    size_of_image.store(size, std::memory_order_relaxed);
    vicious_loader_error_t e{};
    if (vicious_loader_hook_entry(base + PUSHER, PUSHER_PROLOGUE, sizeof PUSHER_PROLOGUE, uintptr_t(&e_pusher), &e) != 0) {
        log(Level::Warn, kTarget,
            "recset guard: the pusher hook was not placed; nothing placed error=" +
                loader_error_text(e.text, std::min(e.len, sizeof e.text), e.os_error));
        return;
    }
    placed.store(true, std::memory_order_relaxed);
    log(Level::Info, kTarget,
        "recset guard: image bytes as expected (" + std::to_string(std::size(kChecks)) +
            " places); a type-0x1a push past 0xff00 live bytes first drops the set's oldest records down to 0x8000 and "
            "compacts it, with the title's own kill and compact");
}

void record_guard_at_exit() {
    if (placed.load(std::memory_order_relaxed)) log(Level::Info, kTarget, "recset guard: summary since start: " + text());
}

void record_guard_crash_line(const Line& line) {
    if (placed.load(std::memory_order_relaxed)) line("  recset guard: " + text());
}

}  // namespace vicious::hle::guards
