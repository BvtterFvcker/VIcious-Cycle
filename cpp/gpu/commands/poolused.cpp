// The list of the alias pool's members used (poolused.h). One member a line:
// place, width, height, slices, mips, format, flags, runs since its last use.

#include "gpu/commands/poolused.h"

#include <algorithm>
#include <charconv>

namespace vicious::gpu::commands {

bool PoolUsed::first(const PoolKey& key) {
    static constexpr PoolKey BROUGHT[] = {
#include "gpu/commands/poolused_first.inc"
    };
    static_assert(std::is_sorted(std::begin(BROUGHT), std::end(BROUGHT)));
    return std::binary_search(std::begin(BROUGHT), std::end(BROUGHT), key);
}

PoolUsed PoolUsed::read(std::string_view text) {
    PoolUsed out;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        std::array<uint64_t, 8> n{};
        size_t got = 0;
        const char* p = line.data();
        const char* const to = p + line.size();
        for (; got < n.size(); got++) {
            const auto [after, ec] = std::from_chars(p, to, n[got]);
            if (ec != std::errc()) break;
            p = after;
            if (p != to && *p == ' ') p++;
        }
        if (got != n.size() || p != to || n[7] >= KEPT_RUNS) continue;
        out.used_[PoolKey{n[0], {n[1], n[2], n[3], n[4], n[5], n[6]}}] = uint32_t(n[7]) + 1;
    }
    return out;
}

void PoolUsed::note(const PoolKey& key) {
    const auto [at, added] = used_.try_emplace(key, 0);
    changed_ |= added || at->second != 0;
    at->second = 0;
}

std::optional<std::string> PoolUsed::text() {
    if (!changed_) return std::nullopt;
    changed_ = false;
    std::string out;
    for (const auto& [key, runs] : used_) {
        out += std::to_string(key.at);
        for (const uint64_t v : key.shape) out += ' ' + std::to_string(v);
        out += ' ' + std::to_string(runs) + '\n';
    }
    return out;
}

}  // namespace vicious::gpu::commands
