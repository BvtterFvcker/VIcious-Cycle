// A choice tried both ways while playing, and kept by the frames themselves
// (diagnostics builds).
//
// Which way of a choice is faster depends on the processor, and two runs of a
// flight differ by more than most choices are worth. So the two ways take
// turns within one run: a second one way, a second the other, six pairs of
// them, and the frames say which was better. The way that won is kept for a
// minute, then asked again.
//
// VICIOUS_BOTH_WAYS=<name>: one of the names below. Only choices with the same picture either way, that may change between
// two frames, belong here. A release build has none of it: a choice goes as its
// own switch says.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vicious::core {

enum class Choice : uint32_t {
    None,
    DrawRecord,  // draw_record: a draw takes its program's words from the stage's own copy of them
};

#ifdef VICIOUS_DIAGNOSTICS
// The choice under trial (None: no trial), and whether its new way is on now.
Choice choice_tried();
bool choice_new_way();
// Once a present: the time, and the draws made so far.
void choice_frame(uint64_t now_ns, uint64_t drawn);

// The windows and the verdict, with no clock of its own.
class BothWays {
public:
    struct Verdict {
        bool counted = false;     // enough pairs to tell
        bool new_way = false;
        uint32_t pairs = 0, won = 0;
        double ratio = 1.0;       // the median pair's score, the new way's over the old one's
        std::array<double, 2> ms{}, longest{};  // over the counted windows, old way and new
    };
    // A frame shown at `now_ns`. True: `verdict` is new.
    bool frame(uint64_t now_ns, uint64_t drawn);
    bool new_way() const { return way_; }
    const Verdict& verdict() const { return verdict_; }

private:
    struct Window {
        uint32_t frames = 0;
        double sum = 0, change = 0, longest = 0, before = 0;
        uint64_t drawn = 0;
        bool good() const;
        double score() const;
        double draws() const { return frames ? double(drawn) / frames : 0.0; }
    };
    void judge();

    uint64_t from_ = 0, last_ = 0, last_drawn_ = 0, hold_until_ = 0;
    uint32_t turn_ = 0;  // of 12: two windows a pair, the second pair the other way round
    bool way_ = false;
    std::array<Window, 12> windows_{};
    Verdict verdict_{};
};
#else
constexpr Choice choice_tried() { return Choice::None; }
constexpr bool choice_new_way() { return false; }
#endif

}  // namespace vicious::core
