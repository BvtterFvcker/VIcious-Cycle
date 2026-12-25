// The note in the middle of the top of the picture while the layer builds
// shaders or pipelines during play: a shader translated because the cache
// did not have it, or pipelines queued or being made on the workers. The
// frames that work costs come out as stutter; the note says why. It shows
// from the first look that finds work and stays STAYS_FOR past the last;
// the counts are looked at every LOOK_EVERY, on the present that reaches
// them. VICIOUS_BUILD_NOTE=0 turns it off.
#include "gpu/present/overlay.h"

#include <chrono>
#include <cstdint>
#include <format>
#include <mutex>
#include <string>
#include <string_view>

#include "bridge/gpupipeline.h"
#include "gpu/common.h"

namespace vicious::gpu::present {
namespace {

using Clock = std::chrono::steady_clock;

constexpr std::string_view TARGET = "vicious_gpu::buildnote";
constexpr auto LOOK_EVERY = std::chrono::milliseconds(250);
constexpr auto STAYS_FOR = std::chrono::milliseconds(1500);

struct Note {
    bool started = false;
    Clock::time_point looked{};
    Clock::time_point busy{};
    uint64_t translated = 0;
    std::string shown;
};
std::mutex NOTE_LOCK;
Note NOTE;

bool on() {
    static const bool v = [] {
        const bool o = vicious::gpu::env("VICIOUS_BUILD_NOTE") != "0";
        vicious::gpu::log(vicious::gpu::Level::Info, TARGET,
                          std::format("build note (VICIOUS_BUILD_NOTE) on={}: a note at the top while shaders or "
                                      "pipelines are built during play",
                                      o));
        return o;
    }();
    return v;
}

Panel panel_of(const std::string& text) {
    Panel p;
    p.columns = uint16_t(chars(text).size() + 2);
    Row r;
    r.spans = {Span{1, text, Tone::Heading}};
    p.rows.push_back(std::move(r));
    return p;
}

}  // namespace

void build_note() {
    std::unique_lock held(NOTE_LOCK, std::try_to_lock);
    if (!held) return;
    Note& n = NOTE;
    const auto now = Clock::now();
    if (n.started && now - n.looked < LOOK_EVERY) return;
    n.looked = now;
    if (!on()) {
        if (!n.shown.empty()) {
            n.shown.clear();
            hide_top();
        }
        n.started = true;
        return;
    }
    uint64_t counts[2] = {};
    vicious_gpu_shader_cache_counts(counts);
    const uint64_t pipelines = vicious_gpu_pipeline_making();
    // The first look takes the translations made before play as the start.
    const bool translating = n.started && counts[1] != n.translated;
    n.translated = counts[1];
    n.started = true;
    if (translating || pipelines > 0) n.busy = now;
    const bool show = n.busy != Clock::time_point{} && now - n.busy < STAYS_FOR;
    std::string text;
    if (show) {
        text = "Building shaders and pipelines";
        if (pipelines > 0) text += std::format(" ({} left)", pipelines);
    }
    if (text == n.shown) return;
    n.shown = text;
    if (text.empty())
        hide_top();
    else
        show_at_top(panel_of(text));
}

}  // namespace vicious::gpu::present
