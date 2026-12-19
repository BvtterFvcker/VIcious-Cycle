// Diagnostics, `VICIOUS_WATCH_PICKS`: what the view-heap slots a program
// picks by an index hold when its draws are recorded, said when it changes.
//
// A program that picks a texture by an index it reads from memory (a
// material's table of slot indices, reached through the view of the whole
// graphics heap at an offset a root constant gives) names no view the
// frame's listing shows, and a slot that is empty or shows another texture
// for one frame leaves no trace. With the switch, each draw of the named
// program reads the indices where the program reads them and asks the host
// heap what each slot holds (`HostHeap::pick_key`, `describe_pick`); a line
// is logged for a pick the first time it is seen and whenever its slot, the
// view the slot was made from, the resource it holds, the view the title
// has there or its texture's state changes. As at the recording of the
// draw: a slot that waits for its texture's host copy is made at the
// submission.
//
// `VICIOUS_WATCH_PICKS=<hash>:u<n>:s<slot>+<dword>:<offset>[,<offset>...][:s<slot>+<dword>@<byte>]`
// (numbers decimal):
// - `<hash>`: the program (a prefix of its hash);
// - `u<n>`: the user data whose value is the byte offset of the table of
//   slot indices in the heap view;
// - `s<slot>+<dword>`: the heap view, as the listing names it;
// - the byte offsets in the table of the indices the program picks with;
// - optionally a constant view or a buffer view and the byte in it of four
//   floats, said when one of them is below 1 (a stipple the program kills
//   pixels by).
//
// The glass, `b37565055f2f7d3b`: `b37565055f2f7d3b:u14:s0+672:0,4,20:s1+0@16`
// (its first kill is of the pixels of each 2 x 2 quad whose float, of the
// four at byte 16 of the buffer view at s1+0, is below 1).
#ifdef VICIOUS_DIAGNOSTICS
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "bridge/gpu.h"
#include "bridge/gpudrawtables.h"
#include "gpu/common.h"
#include "gpu/queue/queue.h"

namespace {

using namespace vicious::gpu;

constexpr std::string_view TARGET = "vicious_gpu::pickwatch";

struct Named {
    uint32_t slot = 0, dword = 0;
};

struct Watch {
    std::string hash;
    uint32_t user = 0;
    Named heap_view;
    std::vector<uint32_t> offsets;
    bool has_constants = false;
    Named constants;
    uint32_t constants_byte = 0;
};

bool number(std::string_view s, uint64_t& out) {
    if (s.empty()) return false;
    out = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        out = out * 10 + uint64_t(c - '0');
    }
    return true;
}

// `s<slot>+<dword>`.
std::optional<Named> named(std::string_view t) {
    if (!t.starts_with('s')) return std::nullopt;
    const size_t plus = t.find('+');
    uint64_t a = 0, b = 0;
    if (plus == std::string_view::npos || !number(t.substr(1, plus - 1), a) || !number(t.substr(plus + 1), b) ||
        a > 255 || b > UINT32_MAX)
        return std::nullopt;
    return Named{uint32_t(a), uint32_t(b)};
}

std::optional<Watch> parse(std::string_view text) {
    std::vector<std::string_view> parts;
    size_t at = 0;
    while (at <= text.size()) {
        const size_t colon = std::min(text.find(':', at), text.size());
        parts.push_back(text.substr(at, colon - at));
        at = colon + 1;
    }
    if (parts.size() < 4 || parts.size() > 5 || parts[0].empty()) return std::nullopt;
    Watch w;
    w.hash = std::string(parts[0]);
    for (char& c : w.hash) c = char(std::tolower(uint8_t(c)));
    uint64_t v = 0;
    if (!parts[1].starts_with('u') || !number(parts[1].substr(1), v) || v > UINT32_MAX) return std::nullopt;
    w.user = uint32_t(v);
    const std::optional<Named> heap = named(parts[2]);
    if (!heap) return std::nullopt;
    w.heap_view = *heap;
    size_t p = 0;
    while (p <= parts[3].size()) {
        const size_t comma = std::min(parts[3].find(',', p), parts[3].size());
        if (!number(parts[3].substr(p, comma - p), v) || v > UINT32_MAX) return std::nullopt;
        w.offsets.push_back(uint32_t(v));
        p = comma + 1;
    }
    if (parts.size() == 5) {
        const size_t at_sign = parts[4].find('@');
        if (at_sign == std::string_view::npos) return std::nullopt;
        const std::optional<Named> view = named(parts[4].substr(0, at_sign));
        if (!view || !number(parts[4].substr(at_sign + 1), v) || v > UINT32_MAX) return std::nullopt;
        w.has_constants = true;
        w.constants = *view;
        w.constants_byte = uint32_t(v);
    }
    if (w.offsets.empty()) return std::nullopt;
    return w;
}

// The switch, if it is set and reads as one.
const Watch* wanted() {
    static const std::optional<Watch>& watch = *new std::optional<Watch>([]() -> std::optional<Watch> {
        if (!env_set("VICIOUS_WATCH_PICKS")) return std::nullopt;
        std::string text = env("VICIOUS_WATCH_PICKS");
        while (!text.empty() && (text.back() == ' ' || text.back() == '\r' || text.back() == '\n')) text.pop_back();
        while (!text.empty() && text.front() == ' ') text.erase(text.begin());
        std::optional<Watch> w = parse(text);
        if (w) {
            std::string offsets;
            for (uint32_t o : w->offsets) offsets += std::format("{}{}", offsets.empty() ? "" : ", ", o);
            logf(Level::Debug, TARGET,
                 "picks watch (VICIOUS_WATCH_PICKS): the slots this program's draws pick by index, and what each "
                 "holds at the draw's recording, are logged when they change program={} user={} offsets=[{}]",
                 w->hash, w->user, offsets);
        } else {
            logf(Level::Warn, TARGET,
                 "VICIOUS_WATCH_PICKS: is <hash>:u<n>:s<slot>+<dword>:<offset>[,<offset>...][:s<slot>+<dword>@<byte>] "
                 "(numbers decimal): not watched text={}",
                 text);
        }
        return w;
    }());
    return watch ? &*watch : nullptr;
}

using Key = std::tuple<uint64_t, size_t, uint64_t, uint8_t>;

std::mutex LOCK;
// Per table of indices (its title address) and offset in it: the slot and
// its key at the last sight.
std::map<std::pair<uint64_t, uint32_t>, std::pair<uint32_t, Key>>& PICKS =
    *new std::map<std::pair<uint64_t, uint32_t>, std::pair<uint32_t, Key>>();
// Per table of indices: the floats last said.
std::map<uint64_t, std::array<uint32_t, 4>>& FLOATS = *new std::map<uint64_t, std::array<uint32_t, 4>>();

// Lines said, and the most that are.
std::atomic<uint64_t> SAID{0};
constexpr uint64_t MOST = 20'000;

bool may_say() {
    const uint64_t n = SAID.fetch_add(1, std::memory_order_relaxed);
    if (n == MOST) logf(Level::Debug, TARGET, "picks watch: {} lines said, no more", MOST);
    return n < MOST;
}

std::string text(const uint8_t* p, size_t n) { return std::string(reinterpret_cast<const char*>(p), n); }

}  // namespace

extern "C" {

int32_t vicious_gpu_pickwatch_wanted(vicious_gpu_pickwatch* out) {
    const Watch* w = wanted();
    if (!w) return 0;
    vicious_gpu_pickwatch v{};
    v.hash = reinterpret_cast<const uint8_t*>(w->hash.data());
    v.hash_len = w->hash.size();
    v.offsets = w->offsets.data();
    v.offsets_n = w->offsets.size();
    v.user = w->user;
    v.heap_slot = w->heap_view.slot;
    v.heap_dword = w->heap_view.dword;
    v.has_constants = w->has_constants ? 1 : 0;
    v.constants_slot = w->has_constants ? w->constants.slot : 0;
    v.constants_dword = w->has_constants ? w->constants.dword : 0;
    v.constants_byte = w->has_constants ? w->constants_byte : 0;
    *out = v;
    return 1;
}

int32_t vicious_gpu_pickwatch_pick_changed(uint64_t table, uint32_t offset, uint32_t slot, uint64_t made, size_t kept,
                                           uint64_t title, uint32_t ready) {
    const std::pair<uint32_t, Key> now{slot, Key{made, kept, title, uint8_t(ready)}};
    std::lock_guard hold(LOCK);
    auto [it, fresh] = PICKS.try_emplace({table, offset}, now);
    if (fresh) return 1;
    const bool changed = it->second != now;
    it->second = now;
    return changed ? 1 : 0;
}

void vicious_gpu_pickwatch_say_pick(const uint8_t* program, size_t program_len, uint64_t table, uint32_t offset,
                                    uint32_t slot, const uint8_t* holds, size_t holds_len) {
    if (!may_say()) return;
    logf(Level::Debug, TARGET, "picks watch: {} frame={} presented={} program={} table={:#x} offset={} slot={}",
         text(holds, holds_len), vicious_gpu_frame_count, queue::presented(), text(program, program_len), table,
         offset, slot);
}

void vicious_gpu_pickwatch_floats(const uint8_t* program, size_t program_len, uint64_t table, const float* values) {
    float v[4];
    std::memcpy(v, values, sizeof v);
    const std::array<uint32_t, 4> bits{std::bit_cast<uint32_t>(v[0]), std::bit_cast<uint32_t>(v[1]),
                                       std::bit_cast<uint32_t>(v[2]), std::bit_cast<uint32_t>(v[3])};
    bool below = false;
    for (float f : v) below = below || !(f >= 1.0f);
    {
        std::lock_guard hold(LOCK);
        const auto it = FLOATS.find(table);
        const bool changed = below ? (it == FLOATS.end() || it->second != bits) : it != FLOATS.end();
        if (!changed) return;
        if (below)
            FLOATS[table] = bits;
        else
            FLOATS.erase(table);
    }
    if (!may_say()) return;
    logf(Level::Debug, TARGET,
         "picks watch: the draw's four floats are [{}, {}, {}, {}]{} frame={} presented={} program={} table={:#x}", v[0],
         v[1], v[2], v[3], below ? " (one below 1)" : " (all 1 or more again)", vicious_gpu_frame_count,
         queue::presented(), text(program, program_len), table);
}

}  // extern "C"

#endif  // VICIOUS_DIAGNOSTICS
