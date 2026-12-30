// The members of the alias pool a run has used (poolheap.cpp), kept in a file
// beside the pipeline cache's own lists.
//
// The title makes some 640 objects in its pool at once and draws with some 470
// of them, nearly the same ones each time. A layout made for all holds the
// card's memory for the rest too. With the list the next layout places the
// members used before; the others wait and are placed when first asked for. The
// first run at a resolution goes by the list the program brings (first).
#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace vicious::gpu::commands {

// A member as the list names it: its place in the pool's reservation and its
// shape (width, height, slices, mips, format, flags).
struct PoolKey {
    uint64_t at = 0;
    std::array<uint64_t, 6> shape{};
    auto operator<=>(const PoolKey&) const = default;
};

class PoolUsed {
public:
    // Runs a member stays in the list without a use.
    static constexpr uint32_t KEPT_RUNS = 8;

    // The list of a file's text, each member a run older. A line that is no
    // member is left out.
    static PoolUsed read(std::string_view text);
    bool has(const PoolKey& key) const { return used_.contains(key); }
    // Whether `key` is in the list the program brings (poolused_first.inc).
    static bool first(const PoolKey& key);
    size_t size() const { return used_.size(); }
    // `key` is used in this run.
    void note(const PoolKey& key);
    // The file's text, if there is something new since the last one.
    std::optional<std::string> text();

private:
    // Each member's runs since its last use.
    std::map<PoolKey, uint32_t> used_;
    bool changed_ = false;
};

}  // namespace vicious::gpu::commands
