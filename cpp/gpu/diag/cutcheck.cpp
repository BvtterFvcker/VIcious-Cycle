#include "gpu/diag/cutcheck.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <mutex>
#include <tuple>
#include <vector>

#include "bridge/gpudraw.h"
#include "gpu/common.h"

namespace vicious::gpu::diag {
thread_local int32_t CUT_GROUP = 0;

namespace {
// The different values kept of one place; a place with more of them (a
// material's textures) is compared for "nothing" alone.
constexpr size_t MOST = 48;
constexpr size_t LINES = 40;
struct Seen {
    std::array<std::vector<uint64_t>, 2> values;
    std::array<uint64_t, 2> times{};
};
std::mutex LOCK;
std::map<std::tuple<std::string, uint32_t, uint32_t>, Seen> SEEN;

bool has(const std::vector<uint64_t>& in, uint64_t value) { return std::find(in.begin(), in.end(), value) != in.end(); }

std::string text(const std::vector<uint64_t>& values) {
    std::string s;
    for (size_t i = 0; i < values.size() && i < 6; i++) s += std::format("{}{:x}", i ? " " : "", values[i]);
    return s + (values.size() > 6 ? " ..." : "");
}
}  // namespace

void cut_note(const std::string& program, uint32_t slot, uint32_t at, uint64_t value) {
    if (CUT_GROUP != 1 && CUT_GROUP != 2) return;
    std::lock_guard g(LOCK);
    Seen& seen = SEEN[{program, slot, at}];
    const size_t group = size_t(CUT_GROUP) - 1;
    seen.times[group] += 1;
    if (seen.values[group].size() < MOST && !has(seen.values[group], value)) seen.values[group].push_back(value);
}
}  // namespace vicious::gpu::diag

extern "C" void vicious_gpu_draw_cut_group(int32_t group) { vicious::gpu::diag::CUT_GROUP = group; }

extern "C" void vicious_gpu_draw_cut_report(void) {
    using namespace vicious::gpu::diag;
    constexpr const char* TARGET = "vicious_gpu::cutcheck";
    std::lock_guard g(LOCK);
    size_t both = 0, differ = 0, alone[2] = {0, 0};
    std::string lines;
    for (const auto& [key, seen] : SEEN) {
        const auto& [program, slot, at] = key;
        if (seen.times[0] == 0 || seen.times[1] == 0) {
            if (slot == CUT_PIPELINE) alone[seen.times[0] ? 0 : 1] += 1;
            continue;
        }
        both += 1;
        const auto &whole = seen.values[0], &cut = seen.values[1];
        const bool nothing = has(cut, 0) && !has(whole, 0);
        const bool other = whole.size() <= 4 && std::any_of(cut.begin(), cut.end(), [&](uint64_t v) { return !has(whole, v); });
        if (!nothing && !other) continue;
        if (++differ <= LINES)
            lines += std::format("; {} slot {:#x} entry {}: {} ({} reads, whole {} | cut {})", program, slot, at,
                                 nothing ? "nothing in the cut part" : "another in the cut part", seen.times[1],
                                 text(whole), text(cut));
    }
    vicious::gpu::logf(vicious::gpu::Level::Info, TARGET,
                       "lighting's last passes, whole against cut: {} places read in both, {} of them other in the cut "
                       "part; pipelines seen only whole {}, only cut {}{}",
                       both, differ, alone[0], alone[1], lines);
}
#endif
