#include "core/bothways.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <string_view>
#include <vector>

#include "core/log.h"

namespace vicious::core {
namespace {

constexpr uint64_t WINDOW = 1'000'000'000, SETTLE = 200'000'000;  // ns; a way's first fifth is not counted
constexpr uint64_t HOLD = 60'000'000'000, SOON = 5'000'000'000;
constexpr uint32_t LEAST_FRAMES = 3, LEAST_PAIRS = 3;
constexpr double LEAST_DRAWS = 500.0, DRAWS_APART = 0.2, BETTER = 0.97;

// The way of the n-th window: old new, new old, old new ... so a scene that gets heavier favours neither.
constexpr bool way_of(uint32_t turn) { return ((turn & 1) != 0) != ((turn & 2) != 0); }

std::string asked_name() {
    char text[32] = {};
    const DWORD n = GetEnvironmentVariableA("VICIOUS_BOTH_WAYS", text, sizeof text);
    return n < sizeof text ? std::string(text, n) : std::string{};
}

BothWays g_trial;
std::atomic<bool> g_new_way{false};

}  // namespace

bool BothWays::Window::good() const { return frames >= LEAST_FRAMES && draws() >= LEAST_DRAWS; }

double BothWays::Window::score() const {
    const double mean = sum / frames;
    return mean + 0.5 * change / (std::max)(1u, frames - 1) + 0.25 * (longest - mean);
}

void BothWays::judge() {
    verdict_ = {};
    std::vector<double> ratios;
    std::array<double, 2> sum{};
    std::array<uint32_t, 2> frames{};
    for (uint32_t pair = 0; pair < windows_.size() / 2; ++pair) {
        const Window& first = windows_[pair * 2];
        const Window& second = windows_[pair * 2 + 1];
        const Window& was = way_of(pair * 2) ? second : first;
        const Window& would = way_of(pair * 2) ? first : second;
        if (!was.good() || !would.good()) continue;
        if (std::abs(was.draws() - would.draws()) > DRAWS_APART * (std::max)(was.draws(), would.draws())) continue;
        ratios.push_back(would.score() / was.score());
        verdict_.won += ratios.back() < BETTER;
        for (const auto& [w, i] : {std::pair{&was, size_t(0)}, std::pair{&would, size_t(1)}}) {
            sum[i] += w->sum;
            frames[i] += w->frames;
            verdict_.longest[i] = (std::max)(verdict_.longest[i], w->longest);
        }
    }
    verdict_.pairs = uint32_t(ratios.size());
    verdict_.counted = verdict_.pairs >= LEAST_PAIRS;
    if (!verdict_.counted) return;
    std::sort(ratios.begin(), ratios.end());
    const size_t n = ratios.size();
    verdict_.ratio = n % 2 ? ratios[n / 2] : (ratios[n / 2 - 1] + ratios[n / 2]) / 2;
    for (size_t i = 0; i < 2; ++i) verdict_.ms[i] = sum[i] / frames[i];
    verdict_.new_way = verdict_.won * 2 > verdict_.pairs && verdict_.ratio < BETTER;
}

bool BothWays::frame(uint64_t now, uint64_t drawn) {
    const uint64_t before = last_, drawn_before = last_drawn_;
    last_ = now;
    last_drawn_ = drawn;
    if (before == 0) return false;
    if (now < hold_until_) return false;
    if (from_ == 0) {
        // The next round starts at this frame.
        turn_ = 0;
        windows_ = {};
        way_ = way_of(0);
        from_ = now;
        return false;
    }
    if (before >= from_ + SETTLE) {
        Window& w = windows_[turn_];
        const double ms = double(now - before) / 1e6;
        w.sum += ms;
        w.longest = (std::max)(w.longest, ms);
        if (w.frames++) w.change += std::abs(ms - w.before);
        w.before = ms;
        w.drawn += drawn - drawn_before;
    }
    if (now < from_ + WINDOW) return false;
    from_ = now;
    if (++turn_ < windows_.size()) {
        way_ = way_of(turn_);
        return false;
    }
    judge();
    way_ = verdict_.new_way;
    from_ = 0;
    hold_until_ = now + (verdict_.counted ? HOLD : SOON);
    return true;
}

Choice choice_tried() {
    static const Choice choice = [] {
        const std::string name = asked_name();
        const Choice c = name == "draw_record" ? Choice::DrawRecord : Choice::None;
        if (c != Choice::None)
            log_line(Area::Full, 3, "vicious::bothways", std::format("both ways: {} is tried on and off by turns, the frames decide", name));
        else if (!name.empty())
            log_line(Area::Full, 2, "vicious::bothways", std::format("both ways: no choice named {} (draw_record)", name));
        return c;
    }();
    return choice;
}

bool choice_new_way() { return g_new_way.load(std::memory_order_relaxed); }

void choice_frame(uint64_t now_ns, uint64_t drawn) {
    if (choice_tried() == Choice::None) return;
    const bool told = g_trial.frame(now_ns, drawn);
    g_new_way.store(g_trial.new_way(), std::memory_order_relaxed);
    if (!told) return;
    const BothWays::Verdict& v = g_trial.verdict();
    if (!v.counted) {
        log_line(Area::Full, 3, "vicious::bothways", std::format("both ways: {} of 6 pairs could be compared, too few; asked again in 5 s", v.pairs));
        return;
    }
    log_line(Area::Full, 3, "vicious::bothways",
             std::format("both ways: {} is kept for a minute: the new way won {} of {} pairs, its score {:+.1f}%; {:.2f} ms a frame old, {:.2f} new, "
                         "the longest {:.1f} and {:.1f} ms",
                         v.new_way ? "the new way" : "the old way", v.won, v.pairs, (v.ratio - 1.0) * 100, v.ms[0], v.ms[1], v.longest[0], v.longest[1]));
}

}  // namespace vicious::core

#endif  // VICIOUS_DIAGNOSTICS
