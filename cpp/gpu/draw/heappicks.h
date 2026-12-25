// What the pass over the view heap's buffer views (State::heap_buffers) keeps
// from pass to pass: of each title slot, the host copy its view reads; of each
// host copy, the slots that read it; and what names the slots to look at
// again, a release by the entry of the view it ends and a change of host
// copies by the memory it is told for.
//
// A pass changes about a thousand slots of some eighty thousand, so all of it
// stands in plain arrays: a slot's record holds its places in three lists of
// slots (its copy's, its entry's, its watched range's).
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "gpu/mirror/shadow.h"

namespace vicious::gpu::draw {

// What a slot's view reads.
struct Picked {
    // The host copy the slot's view reads and the range `[from, to)` it reads
    // there; none while its memory has no copy.
    struct Copy {
        mirror::ShadowRef shadow;
        uint64_t from = 0, to = 0;
    };
    std::optional<Copy> copy;
    // The title memory whose host copies decide `copy` (`buffer_copy_watched`).
    std::pair<uint64_t, uint64_t> watch{};
    // The view table's entry the slot's record names, if it names one.
    std::optional<uint32_t> entry;
};

using Told = std::vector<std::pair<uint64_t, uint64_t>>;

// `ranges` in order, those that meet joined.
inline Told joined(Told ranges) {
    std::sort(ranges.begin(), ranges.end());
    Told out;
    out.reserve(ranges.size());
    for (const auto& [start, end] : ranges) {
        if (!out.empty() && start <= out.back().second)
            out.back().second = std::max(out.back().second, end);
        else
            out.emplace_back(start, end);
    }
    return out;
}

// Whether one of the ranges of `joined` meets `[start, end)`.
inline bool meets(const Told& joined, std::pair<uint64_t, uint64_t> range) {
    // The first that ends past `start`: they are apart, so in order by their
    // ends too.
    auto it = std::partition_point(joined.begin(), joined.end(), [&](const auto& r) { return r.second <= range.first; });
    return it != joined.end() && it->first < range.second;
}

// The pass's slots of one host heap.
class Picks {
public:
    static constexpr uint32_t NONE = UINT32_MAX;

    uint64_t passes = 0;
    // The counts of copy changes (`stage_seq`) and of ended views
    // (`descriptor_ended_count`) the last pass began at.
    uint64_t seq = 0;
    uint64_t ended = 0;
    // Where the diagnostics sweep's next share begins.
    uint32_t cursor = 0;

    // A host copy slots' views read. Its place stays while there is one; a
    // place without a copy (`shadow` empty) is the next one's.
    struct Copy {
        mirror::ShadowRef shadow;
        // Its buffer object, if its bytes are one's.
        const void* object = nullptr;
        // The span the views cover, from the lowest beginning to the highest
        // end: `settle` it before it is read.
        uint64_t from = 0, to = 0;
        uint32_t first = NONE;  // its slots
        // The layer's own card buffer (Shadow::owned): only held, never
        // refreshed.
        bool owned = false;
        // A view at one end of the span went: the span may be shorter.
        bool loose = false;
    };

    std::vector<Copy>& copies() { return copies_; }
    // The copies there are, and the slots whose view reads one.
    size_t copy_count() const { return by_copy_.size(); }
    uint32_t views() const { return views_; }

    // What `slot` reads, as it was last set; none if nothing is kept of it.
    std::optional<Picked> kept(uint32_t slot) const {
        const Slot* s = find(slot);
        if (!s || !s->on) return std::nullopt;
        Picked p;
        if (s->copy != NONE) p.copy = Picked::Copy{copies_[s->copy].shadow, s->from, s->to};
        p.watch = watches_[s->watch].range;
        if (s->entry != NONE) p.entry = s->entry;
        return p;
    }

    // From here on `slot` reads `now` (null: it has no buffer view). Whether
    // that is another range, another copy or other memory than before.
    bool set(uint32_t slot, const Picked* now) {
        if (!now) {
            Slot* s = find(slot);
            if (!s || !s->on) return false;
            drop_entry(slot, *s);
            drop_copy(slot, *s);
            drop_watch(slot, *s);
            s->on = false;
            return true;
        }
        Slot& s = at(slot);
        const uint32_t entry = now->entry.value_or(NONE);
        const mirror::Shadow* shadow = now->copy ? now->copy->shadow.get() : nullptr;
        if (s.on && s.entry != entry) drop_entry(slot, s);
        if (!s.on || s.entry != entry) add_entry(slot, s, entry);
        const bool same_copy = s.on && (s.copy == NONE ? nullptr : copies_[s.copy].shadow.get()) == shadow;
        const bool same_range = same_copy && (!shadow || (s.from == now->copy->from && s.to == now->copy->to));
        const bool same_watch = s.on && watches_[s.watch].range == now->watch;
        if (same_range && same_watch) return false;
        if (!same_copy) {
            if (s.on) drop_copy(slot, s);
            add_copy(slot, s, now->copy ? &*now->copy : nullptr);
        } else if (!same_range) {
            Copy& c = copies_[s.copy];
            c.loose = c.loose || s.from == c.from || s.to == c.to;
            s.from = now->copy->from;
            s.to = now->copy->to;
            c.from = std::min(c.from, s.from);
            c.to = std::max(c.to, s.to);
        }
        if (!same_watch) {
            if (s.on) drop_watch(slot, s);
            add_watch(slot, s, now->watch);
        }
        s.on = true;
        return true;
    }

    // Adds to `out` the slots whose record names `entry`.
    void of_entry(uint32_t entry, std::vector<uint32_t>& out) const {
        if (entry >= by_entry_.size()) return;
        for (uint32_t s = by_entry_[entry]; s != NONE; s = find(s)->entry_next) out.push_back(s);
    }

    // Adds to `out` the slots whose watched memory `told` (`joined`) meets.
    void of_memory(const Told& told, std::vector<uint32_t>& out) const {
        if (told.empty()) return;
        // Which pages the changes lie in, folded to 65,536: nearly every range
        // is passed over by one look at its page or two.
        constexpr uint32_t PAGE = 16;
        std::array<uint64_t, 1024> pages{};
        const auto mark = [&](uint64_t p) { pages[(p >> 6) & 1023] |= uint64_t(1) << (p & 63); };
        const auto marked = [&](uint64_t p) { return (pages[(p >> 6) & 1023] >> (p & 63) & 1) != 0; };
        for (const auto& [start, end] : told) {
            const uint64_t last = std::max(start, end - 1) >> PAGE;
            if (last - (start >> PAGE) >= 65535) {
                pages.fill(UINT64_MAX);
                break;
            }
            for (uint64_t p = start >> PAGE; p <= last; p++) mark(p);
        }
        // (They are in order and apart: none before the first's start or past
        // the last's end.)
        const uint64_t from = told.front().first, to = told.back().second;
        for (const Watch& w : watches_) {
            const auto [start, end] = w.range;
            if (start >= to || end <= from || w.first == NONE) continue;
            const uint64_t a = start >> PAGE, b = std::max(start, end - 1) >> PAGE;
            if (b - a <= 1 && !marked(a) && !marked(b)) continue;
            if (!meets(told, w.range)) continue;
            for (uint32_t s = w.first; s != NONE; s = find(s)->watch_next) out.push_back(s);
        }
    }

    // Adds to `out` every slot something is kept of.
    void every(std::vector<uint32_t>& out) const {
        for (size_t p = 0; p < pages_.size(); p++) {
            if (!pages_[p]) continue;
            for (uint32_t i = 0; i < SLOTS; i++)
                if ((*pages_[p])[i].on) out.push_back(uint32_t(p * SLOTS + i));
        }
    }

    // Makes `c`'s span what its views cover now.
    void settle(Copy& c) const {
        if (!c.loose) return;
        c.loose = false;
        c.from = UINT64_MAX;
        c.to = 0;
        for (uint32_t s = c.first; s != NONE;) {
            const Slot& slot = *find(s);
            c.from = std::min(c.from, slot.from);
            c.to = std::max(c.to, slot.to);
            s = slot.copy_next;
        }
    }

    // The copies there are now, for a list to hold them all at once: blocks of
    // them, of which only those made anew that changed since the last call.
    std::shared_ptr<const mirror::HeldCopies> held() {
        if (held_ && touched_.empty()) return held_;
        auto next = std::make_shared<mirror::HeldCopies>();
        if (held_) next->blocks = held_->blocks;
        next->blocks.resize((copies_.size() + BLOCK - 1) / BLOCK);
        in_order(blocks_);
        for (const uint32_t b : blocks_) {
            auto block = std::make_shared<std::vector<mirror::ShadowRef>>();
            block->reserve(BLOCK);
            const size_t end = std::min(copies_.size(), size_t(b + 1) * BLOCK);
            for (size_t i = size_t(b) * BLOCK; i < end; i++)
                if (copies_[i].shadow) block->push_back(copies_[i].shadow);
            next->blocks[b] = std::move(block);
        }
        // The numbers: those of before that nothing touched, with the touched
        // ones there are now.
        in_order(touched_);
        std::vector<size_t> now;
        for (const size_t key : touched_)
            if (by_copy_.contains(key)) now.push_back(key);
        std::vector<size_t> stayed;
        if (held_)
            std::set_difference(held_->keys.begin(), held_->keys.end(), touched_.begin(), touched_.end(),
                                std::back_inserter(stayed));
        next->keys.reserve(stayed.size() + now.size());
        std::merge(stayed.begin(), stayed.end(), now.begin(), now.end(), std::back_inserter(next->keys));
        blocks_.clear();
        touched_.clear();
        held_ = std::move(next);
        return held_;
    }

private:
    static constexpr uint32_t SLOTS = 1024;  // a page of them
    static constexpr uint32_t BLOCK = 64;    // copies held together

    struct Slot {
        uint64_t from = 0, to = 0;
        uint32_t copy = NONE, watch = NONE, entry = NONE;
        uint32_t copy_before = NONE, copy_next = NONE;
        uint32_t watch_before = NONE, watch_next = NONE;
        uint32_t entry_before = NONE, entry_next = NONE;
        bool on = false;
    };
    using Page = std::array<Slot, SLOTS>;
    // A watched range and its slots (`first` NONE: a free place).
    struct Watch {
        std::pair<uint64_t, uint64_t> range{};
        uint32_t first = NONE;
    };
    struct RangeHash {
        size_t operator()(const std::pair<uint64_t, uint64_t>& p) const {
            return std::hash<uint64_t>()(p.first * 0x9E3779B97F4A7C15ull ^ p.second);
        }
    };

    const Slot* find(uint32_t slot) const {
        const size_t p = slot / SLOTS;
        return p < pages_.size() && pages_[p] ? &(*pages_[p])[slot % SLOTS] : nullptr;
    }
    Slot* find(uint32_t slot) { return const_cast<Slot*>(std::as_const(*this).find(slot)); }
    Slot& at(uint32_t slot) {
        const size_t p = slot / SLOTS;
        if (p >= pages_.size()) pages_.resize(p + 1);
        if (!pages_[p]) pages_[p] = std::make_unique<Page>();
        return (*pages_[p])[slot % SLOTS];
    }

    // Into and out of one of the lists of slots, by the members that link it.
    void link(uint32_t slot, Slot& s, uint32_t& first, uint32_t Slot::*before, uint32_t Slot::*next) {
        s.*before = NONE;
        s.*next = first;
        if (first != NONE) find(first)->*before = slot;
        first = slot;
    }
    void unlink(const Slot& s, uint32_t& first, uint32_t Slot::*before, uint32_t Slot::*next) {
        if (s.*before != NONE)
            find(s.*before)->*next = s.*next;
        else
            first = s.*next;
        if (s.*next != NONE) find(s.*next)->*before = s.*before;
    }

    template <typename T>
    static void in_order(std::vector<T>& v) {
        std::sort(v.begin(), v.end());
        v.erase(std::unique(v.begin(), v.end()), v.end());
    }

    void add_entry(uint32_t slot, Slot& s, uint32_t entry) {
        s.entry = entry;
        if (entry == NONE) return;
        if (entry >= by_entry_.size()) by_entry_.resize(size_t(entry) + entry / 2 + 1, NONE);
        link(slot, s, by_entry_[entry], &Slot::entry_before, &Slot::entry_next);
    }
    void drop_entry(uint32_t, Slot& s) {
        if (s.entry == NONE) return;
        unlink(s, by_entry_[s.entry], &Slot::entry_before, &Slot::entry_next);
        s.entry = NONE;
    }

    void add_copy(uint32_t slot, Slot& s, const Picked::Copy* copy) {
        s.copy = NONE;
        if (!copy) return;
        const size_t key = reinterpret_cast<size_t>(copy->shadow.get());
        const auto [it, first] = by_copy_.try_emplace(key, 0);
        if (first) {
            if (free_copies_.empty()) {
                it->second = uint32_t(copies_.size());
                copies_.emplace_back();
            } else {
                it->second = free_copies_.back();
                free_copies_.pop_back();
            }
            Copy& c = copies_[it->second];
            c.shadow = copy->shadow;
            c.object = copy->shadow->uploaded.get();
            c.owned = copy->shadow->owned;
            c.from = UINT64_MAX;
            c.to = 0;
            touched_.push_back(key);
            blocks_.push_back(it->second / BLOCK);
        }
        s.copy = it->second;
        s.from = copy->from;
        s.to = copy->to;
        Copy& c = copies_[s.copy];
        c.from = std::min(c.from, s.from);
        c.to = std::max(c.to, s.to);
        link(slot, s, c.first, &Slot::copy_before, &Slot::copy_next);
        views_++;
    }
    void drop_copy(uint32_t, Slot& s) {
        if (s.copy == NONE) return;
        Copy& c = copies_[s.copy];
        unlink(s, c.first, &Slot::copy_before, &Slot::copy_next);
        c.loose = c.loose || s.from == c.from || s.to == c.to;
        views_--;
        if (c.first == NONE) {
            const size_t key = reinterpret_cast<size_t>(c.shadow.get());
            by_copy_.erase(key);
            touched_.push_back(key);
            blocks_.push_back(s.copy / BLOCK);
            free_copies_.push_back(s.copy);
            c = Copy{};
        }
        s.copy = NONE;
    }

    void add_watch(uint32_t slot, Slot& s, std::pair<uint64_t, uint64_t> range) {
        const auto [it, first] = by_watch_.try_emplace(range, 0);
        if (first) {
            if (free_watches_.empty()) {
                it->second = uint32_t(watches_.size());
                watches_.emplace_back();
            } else {
                it->second = free_watches_.back();
                free_watches_.pop_back();
            }
            watches_[it->second].range = range;
        }
        s.watch = it->second;
        link(slot, s, watches_[s.watch].first, &Slot::watch_before, &Slot::watch_next);
    }
    void drop_watch(uint32_t, Slot& s) {
        Watch& w = watches_[s.watch];
        unlink(s, w.first, &Slot::watch_before, &Slot::watch_next);
        if (w.first == NONE) {
            by_watch_.erase(w.range);
            free_watches_.push_back(s.watch);
        }
        s.watch = NONE;
    }

    std::vector<std::unique_ptr<Page>> pages_;
    std::vector<uint32_t> by_entry_;  // each entry's first slot
    std::vector<Copy> copies_;
    std::vector<uint32_t> free_copies_;
    std::unordered_map<size_t, uint32_t> by_copy_;
    std::vector<Watch> watches_;
    std::vector<uint32_t> free_watches_;
    std::unordered_map<std::pair<uint64_t, uint64_t>, uint32_t, RangeHash> by_watch_;
    uint32_t views_ = 0;
    // What the last `held` gave, and what changed since: the copies' numbers
    // and the blocks they stand in.
    std::shared_ptr<const mirror::HeldCopies> held_;
    std::vector<size_t> touched_;
    std::vector<uint32_t> blocks_;
};

}  // namespace vicious::gpu::draw
