// Diagnostics: indirect draws and dispatches that did not run, by program and
// reason. At most once a second a line with their number and the eight that
// were left out most; the same eight again only at every doubling of the
// number.
#include "gpu/diag/indirectdrops.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <algorithm>
#include <chrono>
#include <format>
#include <map>
#include <mutex>
#include <tuple>
#include <utility>
#include <vector>

#include "gpu/common.h"

namespace vicious::gpu::diag {
namespace {

constexpr std::string_view TARGET = "vicious_gpu::indirect";
constexpr size_t MOST_KEYS = 128, SAID = 8;

using Key = std::tuple<uint32_t, std::string, std::string>;  // kind, program, reason
std::mutex g_lock;
std::map<Key, uint64_t> g_left_out;
uint64_t g_all = 0, g_said = 0;
size_t g_keys_said = 0;
std::chrono::steady_clock::time_point g_last{};

std::string_view kind_name(uint32_t kind) {
    switch (kind) {
        case 0: return "draw";
        case 1: return "indexed draw";
        case 2: return "dispatch";
        case 10: return "mesh dispatch";
        default: return "other kind";
    }
}

}  // namespace

void indirect_left_out(uint32_t kind, std::string program, std::string_view reason) {
    const std::lock_guard held(g_lock);
    Key key{kind, std::move(program), std::string(reason)};
    if (g_left_out.size() >= MOST_KEYS && !g_left_out.contains(key)) key = {kind, "others", "of many"};
    ++g_left_out[key];
    ++g_all;
    const auto now = std::chrono::steady_clock::now();
    if (now - g_last < std::chrono::seconds(1) || (g_left_out.size() == g_keys_said && g_all < 2 * g_said)) return;
    g_last = now;
    g_said = g_all;
    g_keys_said = g_left_out.size();
    std::vector<std::pair<uint64_t, const Key*>> most;
    for (const auto& [k, n] : g_left_out) most.emplace_back(n, &k);
    std::sort(most.begin(), most.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string text = std::format("indirect executions that did not run since the start: {}", g_all);
    for (size_t i = 0; i < std::min(most.size(), SAID); ++i) {
        const auto& [k, p, why] = *most[i].second;
        text += std::format("; {} of a {} by {}: {}", most[i].first, kind_name(k), p, why);
    }
    log(Level::Warn, TARGET, text);
}

}  // namespace vicious::gpu::diag

#endif  // VICIOUS_DIAGNOSTICS
