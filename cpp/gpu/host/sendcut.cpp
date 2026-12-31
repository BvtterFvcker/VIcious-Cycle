// Where a great throw breaks in two (VICIOUS_STEP_H1, awake unless 0).
//
// Thrower packs whole throw before first trail leaves hand. If fire spirit has little meat left it sits with empty
// belly till last bundle is tied. So great throw breaks between two of big beast's trails: front goes as own throw,
// back is packed while front burns. For fire spirit it is same as big beast throwing twice: same trails, same order.
//
// Break only pays when all this holds:
//   fire spirit is short of meat (else throws are held and joined anyway, sendgather.cpp);
//   back half still takes longer to pack than one more throw costs;
//   back half reads nothing that front half burns into cave (else thrower would stand till front has landed), and
//   carves nothing over what front half was packed from.
// Front is about quarter of the packing: small enough to leave soon, big enough to burn till back half comes.
#include "gpu/host/sendcut.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <variant>

#include "core/steps.h"
#include "gpu/host/host.h"
#include "gpu/host/sendgather.h"

namespace vicious::gpu::host {

namespace {

// Blinks one more throw costs thrower whatever is in it (VICIOUS_STEP_H1_OWN), and how long back half must still take to
// pack before it is worth that (VICIOUS_STEP_H1_WORTH); both in thousandths of a moon-blink.
uint64_t told_us(const char* name, uint64_t us) {
    const std::string said = env(name);
    uint64_t n = 0;
    const auto [end, bad] = std::from_chars(said.data(), said.data() + said.size(), n);
    return (bad == std::errc() && end != said.data() ? n : us) * 1000;
}
uint64_t own_ns() {
    static const uint64_t ns = told_us("VICIOUS_STEP_H1_OWN", 150);
    return ns;
}
uint64_t worth_ns() {
    static const uint64_t ns = told_us("VICIOUS_STEP_H1_WORTH", 400);
    return ns;
}

// What packing costs, learned from every throw of two trails and more: past throw's own blinks (own_ns) all of it is
// shared out over bundles, old throws fading. (Line drawn through all throws gave nearly all of it to throw itself, for
// bundles weigh so differently, and then nothing ever broke.) Nothing breaks before it knows.
struct Price {
    double own = 0, each = 0;  // Blinks: throw's own, one bundle's
};
class Prices {
public:
    void saw(size_t bundles, uint64_t blinks) {
        // (Longer than this thrower stood somewhere: that is no packing.)
        const double w = double(bundles), t = double(std::min(blinks, STOOD_NS));
        std::lock_guard one(lock_);
        n_ = n_ * FADES + 1;
        w_ = w_ * FADES + w;
        t_ = t_ * FADES + t;
        if (blinks >= LONG_NS) long_++, long_ns_ += blinks;
        longest_ = std::max(longest_, blinks);
    }
    Price now() {
        std::lock_guard one(lock_);
        if (n_ < KNOWS || w_ <= 0) return {};
        const double own = std::min(double(own_ns()), t_ / n_);
        return {own, (t_ - own * n_) / w_};
    }
    // Throws of LONG_NS and more since last asked, their blinks, the longest of all.
    std::array<uint64_t, 3> told() {
        std::lock_guard one(lock_);
        return {std::exchange(long_, 0), std::exchange(long_ns_, 0), std::exchange(longest_, 0)};
    }
    static constexpr uint64_t LONG_NS = 500'000;

private:
    static constexpr double FADES = 1.0 - 1.0 / 1024, KNOWS = 256;
    static constexpr uint64_t STOOD_NS = 8'000'000;
    std::mutex lock_;
    double n_ = 0, w_ = 0, t_ = 0;
    uint64_t long_ = 0, long_ns_ = 0, longest_ = 0;
};
Prices& prices() {
    static Prices all;
    return all;
}
// Places looked at before throw goes whole.
constexpr size_t PLACES = 4;
constexpr size_t PIECE = 64 << 10;

enum Said : size_t { CUT, FULL, ONE, SMALL, TIED, NEEDS, SAID };
std::atomic<uint64_t> COUNTS[SAID];
std::atomic<uint64_t> CUT_NS{0};

bool on() {
    static const bool kept = core::step_on("H1");
    return kept;
}

size_t weight_of(const HostList& list) {
    auto deferred = list.deferred();
    const StepSums& sums = deferred->sums();
    size_t bytes = 0;
    for (const Step* step : sums.others) {
        if (const auto* c = std::get_if<StepCopy>(step))
            bytes += c->len;
        else if (const auto* f = std::get_if<StepFill>(step))
            bytes += f->len;
    }
    return 1 + sums.ops.size() + bytes / PIECE;
}

// Heaps on cave stretches `list` burns or brings home (what declared_writes, closed_ranges and flight's sniffs home
// name, plain and unsorted).
void burns(const HostList& list, std::vector<Range>& all) {
    {
        auto deferred = list.deferred();
        const StepSums& sums = deferred->sums();
        all.insert(all.end(), sums.written.begin(), sums.written.end());
        for (const auto& [buffer, at, shape] : deferred->backs) {
            const auto [row, rows, pitch] = shape;
            if (row != 0 && rows != 0) all.emplace_back(at, at + (rows - 1) * pitch + row);
        }
    }
    {
        auto declared = list.card_declared.lock();
        for (const auto& [copy, at, len] : *declared) all.emplace_back(at, at + len);
    }
    auto closed = list.card_closed.lock();
    for (const auto& [copy, at, len, from] : *closed) all.emplace_back(at, at + len);
}

// Cave stretches `front` was packed from, joined.
std::vector<Range> packed_from(std::span<const HostList* const> front) {
    std::vector<Range> all;
    for (const HostList* list : front) {
        auto deferred = list->deferred();
        const StepSums& sums = deferred->sums();
        for (const TouchRow& r : sums.reads) all.emplace_back(r.at, r.end);
        for (const TouchRow& r : sums.exact) all.emplace_back(r.at, r.end);
        for (const Step* step : sums.others) {
            if (const auto* c = std::get_if<StepCopy>(step))
                all.emplace_back(c->src, c->src + c->len);
            else if (const auto* f = std::get_if<StepFill>(step))
                all.emplace_back(f->src, f->src + f->len);
        }
    }
    std::vector<Range> joined;
    join_ranges(joined, all);
    return joined;
}

// If `back` can be packed while `front` burns `fire`.
bool walks_alone(std::span<const HostList* const> front, std::span<const HostList* const> back,
                 std::span<const Range> fire) {
    std::vector<Range> from;
    bool looked = false;
    for (const HostList* list : back) {
        auto deferred = list->deferred();
        const StepSums& sums = deferred->sums();
        auto met = [&](const TouchRow& r) { return touches(fire, r.at, r.end); };
        if (std::any_of(sums.reads.begin(), sums.reads.end(), met)) return false;
        if (std::any_of(sums.exact.begin(), sums.exact.end(), met)) return false;
        for (const Step* step : sums.others) {
            if (const auto* c = std::get_if<StepCopy>(step)) {
                if (touches(fire, c->src, c->src + c->len) || touches(fire, c->dst, c->dst + c->len)) return false;
                if (!std::exchange(looked, true)) from = packed_from(front);
                if (touches(from, c->dst, c->dst + c->len)) return false;
            } else if (const auto* f = std::get_if<StepFill>(step)) {
                if (touches(fire, f->src, f->src + f->len)) return false;
            } else if (const auto* h = std::get_if<StepHostRead>(step)) {
                if (touches(fire, h->address, h->address + h->len)) return false;
            }
        }
    }
    return true;
}

// Once a minute: how many throws broke, and why others did not.
void say() {
    static std::atomic<uint64_t> LAST{0};
    const uint64_t now = now_ms();
    uint64_t last = LAST.load(std::memory_order_relaxed);
    if (last == 0) {
        LAST.compare_exchange_strong(last, now, std::memory_order_relaxed);
        return;
    }
    if (now - last < 60'000 || !LAST.compare_exchange_strong(last, now, std::memory_order_relaxed)) return;
    std::array<uint64_t, SAID> n{};
    for (size_t i = 0; i < SAID; i++) n[i] = COUNTS[i].exchange(0, std::memory_order_relaxed);
    const uint64_t ns = CUT_NS.exchange(0, std::memory_order_relaxed);
    const Price price = prices().now();
    const auto [longs, longs_ns, longest] = prices().told();
    logf(Level::Debug, TARGET,
         "submissions cut in two so the card starts on the front: {} in the last {} s, {:.2f} ms of preparing behind the "
         "front each; whole: {} with work left on the card, {} of one list, {} too small, {} bound to other work, {} "
         "whose rest needs the front; preparing takes {:.3f} ms a submission and {:.2f} us a step; {} took 0.5 ms or more, "
         "{:.1f} ms in all, the longest {:.2f} ms",
         n[CUT], (now - last) / 1000, n[CUT] ? double(ns) / double(n[CUT]) / 1e6 : 0.0, n[FULL], n[ONE], n[SMALL],
         n[TIED], n[NEEDS], price.own / 1e6, price.each / 1e3, longs, double(longs_ns) / 1e6, double(longest) / 1e6);
}

void count(Said what) { COUNTS[what].fetch_add(1, std::memory_order_relaxed); }

// How many of `runs` go ahead; 0: throw goes whole. `whole[i]`: trail i ends one of big beast's own.
size_t front_of(std::span<const HostList* const> runs, const std::vector<bool>& whole,
                const std::vector<size_t>& weights, size_t weight) {
    const Price price = prices().now();
    const uint64_t worth = worth_ns();
    // (Back half is three quarters at most: too small then, too small anywhere.)
    if (uint64_t(double(weight) * 0.75 * price.each) < worth) {
        count(SMALL);
        return 0;
    }
    if (!gather_short()) {
        count(FULL);
        return 0;
    }
    // Trails thrown again behind each other, and trails with ray tracing work of their own beside them, stay together.
    for (const HostList* list : runs) {
        const Repeat repeat = list->repeat();
        if (repeat.again || repeat.syncs || list->rt_boundary_now()) {
            count(TIED);
            return 0;
        }
    }
    size_t front = 0, looked = 0;
    std::vector<Range> burning, fire;
    for (size_t i = 0; i + 1 < runs.size() && looked < PLACES; i++) {
        front += weights[i];
        burns(*runs[i], burning);
        if (!whole[i] || front * 4 < weight) continue;
        const uint64_t behind = uint64_t(double(weight - front) * price.each);
        if (behind < worth) break;
        looked++;
        join_ranges(fire, burning);
        burning.clear();
        if (!walks_alone(runs.first(i + 1), runs.subspan(i + 1), fire)) continue;
        count(CUT);
        CUT_NS.fetch_add(behind, std::memory_order_relaxed);
        return i + 1;
    }
    count(looked != 0 ? NEEDS : SMALL);
    return 0;
}

}  // Namespace

SendCut::SendCut(std::vector<list::Detached>& all, std::vector<size_t>& all_order, size_t queue)
    : began_(std::chrono::steady_clock::now()) {
    if (!on() || queue != queues::GRAPHICS || !late()) return;
    say();
    const size_t n = all_order.size();
    if (n < 2 || all.size() != n) {
        count(n < 2 ? ONE : TIED);
        return;
    }
    std::vector<const HostList*> runs;
    std::vector<bool> whole;
    std::vector<size_t> weights;
    runs.reserve(n);
    whole.reserve(n);
    weights.reserve(n);
    for (size_t i = 0; i < n; i++) {
        // (Same trail twice in one throw: both must see one packing.)
        if (all_order[i] != i) {
            count(TIED);
            return;
        }
        runs.push_back(host_of(all[i]));
        whole.push_back(all[i].state != nullptr);
        weights.push_back(weight_of(*runs.back()));
        weight_ += weights.back();
    }
    const size_t front = front_of(runs, whole, weights, weight_);
    if (front == 0) return;
    lists.reserve(front);
    order.reserve(front);
    for (size_t i = 0; i < front; i++) {
        lists.push_back(std::move(all[i]));
        order.push_back(i);
    }
    all.erase(all.begin(), all.begin() + ptrdiff_t(front));
    all_order.resize(n - front);
}

SendCut::~SendCut() {
    if (weight_ == 0) return;
    const auto took = std::chrono::steady_clock::now() - began_;
    prices().saw(weight_, uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(took).count()));
}

}  // Namespace vicious::gpu::host
