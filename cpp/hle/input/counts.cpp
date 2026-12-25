// Counts of input's way through the layer, two debug lines per report (the
// GPU side's report): the title's reading calls per device and frame, what
// the gamepad readings it got were (age, how far behind the newest), the
// poll thread's interval and its host calls, the title's rumble calls, and
// the time from a change of pad state, as the poll thread reads it, to the
// title's first read of it and to the presents after.
//
// The title reads each pad device's current reading once per input update
// and walks no pad history, so a pad reading's age is the time since the
// pad last changed: it measures staleness only while the pad moves. The
// time since the poll thread last finished ("since poll") is how old the
// host state behind any current reading is.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "bridge/hle.h"
#include "hle/common.h"
#include "hle/input/input.h"
#include "hle/gpuside.h"

namespace vicious::hle::input::counts {
namespace {

constexpr std::string_view kTarget = "gameinput_stats";

// Samples kept per measure and report (the rest are only counted).
constexpr size_t kCap = 1 << 14;
// Changes followed to their pickup and presents, per device not yet read by
// the title (a device the title does not read must not push out another's).
constexpr size_t kUnread = 128;
// States kept per host slot for matching another slot's (trails).
constexpr size_t kKept = 128;
// How far back another slot's state is matched (microseconds).
constexpr uint64_t kTrailWindowUs = 10'000'000;
// Pad devices of the title's: the one (kPad).
constexpr size_t kPadDevices = 1;

uint64_t sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }
uint64_t micros(Duration d) { return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(d).count()); }

// Values (microseconds or counts) since the last report.
struct Samples {
    std::vector<uint32_t> values;
    uint64_t count = 0, worst = 0;

    void add(uint64_t v) {
        ++count;
        worst = std::max(worst, v);
        if (values.size() < kCap) values.push_back(uint32_t(std::min<uint64_t>(v, UINT32_MAX)));
    }
    void add(Duration d) { add(micros(d)); }
    // Count, median and worst, and empties it.
    void take(uint64_t& n, uint64_t& median, uint64_t& w) {
        std::vector<uint32_t> v = std::move(values);
        values.clear();
        median = 0;
        if (!v.empty()) {
            const size_t mid = v.size() / 2;
            std::nth_element(v.begin(), v.begin() + ptrdiff_t(mid), v.end());
            median = v[mid];
        }
        n = count;
        w = worst;
        count = 0;
        worst = 0;
    }
    // "median/worst ms" of microsecond samples, or "-" with none.
    std::string ms() {
        uint64_t n, m, w;
        take(n, m, w);
        if (n == 0) return "-";
        return fixed(double(m) / 1e3, 1) + "/" + fixed(double(w) / 1e3, 1);
    }
    // "median/worst" of plain counts, or "-" with none.
    std::string plain() {
        uint64_t n, m, w;
        take(n, m, w);
        if (n == 0) return "-";
        return std::to_string(m) + "/" + std::to_string(w);
    }
};

constexpr size_t kCalls = 4;
constexpr const char* kCallNames[kCalls] = {"current", "next", "previous", "temporal"};

// One device's calls (slot kDevices: calls naming no device).
struct Calls {
    uint64_t total[kCalls] = {};
    // The frame the counts below are for.
    uint64_t frame = 0;
    uint32_t in_frame[kCalls] = {};
    // The most in one frame.
    uint32_t most[kCalls] = {};
    // Answers other than a reading: not found, reference too old.
    uint64_t not_found = 0, too_old = 0;

    void count(Call call, uint64_t f) {
        if (f != frame) {
            frame = f;
            std::fill(std::begin(in_frame), std::end(in_frame), 0u);
        }
        const size_t i = size_t(call);
        ++total[i];
        ++in_frame[i];
        most[i] = std::max(most[i], in_frame[i]);
    }
};

// A change of a pad's state the poll thread read, followed to the title's
// first read of it (or of a newer one) and to the presents after.
struct Change {
    size_t device;
    uint64_t sequence, at, frame;
    // Presents since the change.
    uint32_t presents = 0;
    // When the title first read it (or a newer reading): time, frame, and
    // the presents since.
    bool picked = false;
    uint64_t picked_at = 0, picked_frame = 0;
    uint32_t picked_presents = 0;
};

struct Stats {
    Calls calls[kDevices + 1];
    uint64_t timestamps = 0;
    // Gamepad readings handed out: now minus their timestamp, and how many
    // readings the device has had since.
    Samples age, behind;
    // At each current gamepad reading handed out: time since the poll thread
    // last finished.
    Samples since_poll;
    std::vector<std::thread::id> threads;
    // The poll thread: start to start; its wait for the host lock; the
    // keyboard's query; XInputGetState on a connected slot, and on an empty
    // one.
    Samples interval, keys, get_state, get_state_empty;
    // Rumble: XInputSetState, and the title's wait for the host lock.
    Samples set_state, rumble_wait;
    uint64_t rumbles = 0;
    // Changes: to the title's first read (time, frames begun), to the next
    // present (time, frames begun), from the first read to the first and
    // second present after it.
    std::deque<Change> followed;
    Samples to_pickup, to_pickup_frames, to_present, to_present_frames, pickup_to_first, pickup_to_second;
    // Pad readings made per pad device, and those no longer followed because
    // kUnread newer ones of the device were not read yet.
    uint64_t made[kPadDevices] = {}, dropped[kPadDevices] = {};
    // Per host slot: its state at the last poll; its recent active states (a
    // button held or a stick or trigger past a quarter) and when; and for
    // each ordered pair of slots, how long after one had a state the other
    // reached the same: one controller the host lists twice, one copy late.
    // Joined into the title's pad, the late copy holds a button or a stick
    // that much longer.
    std::optional<PadState> last[kPads];
    std::deque<std::pair<PadState, uint64_t>> recent[kPads];
    Samples trails[kPads][kPads];
    uint64_t last_poll_start = 0, last_frame = 0;
};

std::mutex lock;
Stats& stats() {
    static Stats* s = new Stats();
    return *s;
}
// When the poll thread last finished reading the host, by now().
std::atomic<uint64_t> polled_at{0};

uint64_t frame() { return gpu::frame(); }

size_t slot_of(std::optional<size_t> device) { return std::min(device.value_or(kDevices), kDevices); }

// A state worth matching across devices: not at rest.
bool active(const PadState& p) {
    if (p.buttons != 0) return true;
    for (const float v : {p.left_trigger, p.right_trigger, p.left_x, p.left_y, p.right_x, p.right_y})
        if (std::fabs(v) > 0.25f) return true;
    return false;
}

// The same state, to a few hundredths on each axis.
bool same(const PadState& a, const PadState& b) {
    if (a.buttons != b.buttons) return false;
    const float x[6] = {a.left_trigger, a.right_trigger, a.left_x, a.left_y, a.right_x, a.right_y};
    const float y[6] = {b.left_trigger, b.right_trigger, b.left_x, b.left_y, b.right_x, b.right_y};
    for (int i = 0; i < 6; ++i)
        if (!(std::fabs(x[i] - y[i]) < 0.03f)) return false;
    return true;
}

// Its lines are Debug ones: only a diagnostics build has anything to count for.
bool on() {
    static const bool diagnostics = vicious_hle_diagnostics() != 0;
    return diagnostics;
}

}  // namespace

void call(Call c, std::optional<size_t> device) {
    if (!on()) return;
    const uint64_t f = frame();
    std::lock_guard g(lock);
    stats().calls[slot_of(device)].count(c, f);
}

void failed(std::optional<size_t> device, bool too_old) {
    if (!on()) return;
    std::lock_guard g(lock);
    Calls& c = stats().calls[slot_of(device)];
    if (too_old) ++c.too_old;
    else ++c.not_found;
}

void timestamp() {
    if (!on()) return;
    std::lock_guard g(lock);
    ++stats().timestamps;
}

void pad_reading(size_t device, uint64_t sequence, uint64_t ts, uint64_t newest, bool current) {
    if (!on()) return;
    const uint64_t at = now();
    const uint64_t f = frame();
    const std::thread::id me = std::this_thread::get_id();
    std::lock_guard g(lock);
    Stats& s = stats();
    s.age.add(sub(at, ts));
    s.behind.add(sub(newest, sequence));
    if (!current) return;
    s.since_poll.add(sub(at, polled_at.load(std::memory_order_relaxed)));
    if (s.threads.size() < 16 && std::find(s.threads.begin(), s.threads.end(), me) == s.threads.end())
        s.threads.push_back(me);
    for (Change& c : s.followed) {
        if (c.device == device && c.sequence <= sequence && !c.picked) {
            c.picked = true;
            c.picked_at = at;
            c.picked_frame = f;
            c.picked_presents = 0;
            s.to_pickup.add(sub(at, c.at));
            s.to_pickup_frames.add(sub(f, c.frame));
        }
    }
}

void poll_begins() {
    if (!on()) return;
    const uint64_t at = now();
    std::lock_guard g(lock);
    Stats& s = stats();
    if (s.last_poll_start != 0) s.interval.add(sub(at, s.last_poll_start));
    s.last_poll_start = at;
}

void key_look(Duration took) {
    if (!on()) return;
    std::lock_guard g(lock);
    stats().keys.add(took);
}

void polled() {
    if (on()) polled_at.store(now(), std::memory_order_relaxed);
}

void get_state(Duration took, bool connected) {
    if (!on()) return;
    std::lock_guard g(lock);
    (connected ? stats().get_state : stats().get_state_empty).add(took);
}

void set_state(Duration took) {
    if (!on()) return;
    std::lock_guard g(lock);
    stats().set_state.add(took);
}

void rumble(Duration wait) {
    if (!on()) return;
    std::lock_guard g(lock);
    ++stats().rumbles;
    stats().rumble_wait.add(wait);
}

void host_pads(const Pads& pads, uint64_t at) {
    if (!on()) return;
    std::lock_guard g(lock);
    Stats& s = stats();
    for (size_t slot = 0; slot < kPads; ++slot) {
        if (s.last[slot] == pads[slot]) continue;
        s.last[slot] = pads[slot];
        if (!pads[slot] || !active(*pads[slot])) continue;
        const PadState& state = *pads[slot];
        for (size_t other = 0; other < kPads; ++other) {
            if (other == slot) continue;
            for (auto it = s.recent[other].rbegin(); it != s.recent[other].rend(); ++it) {
                if (sub(at, it->second) > kTrailWindowUs) break;
                if (same(it->first, state)) {
                    s.trails[slot][other].add(sub(at, it->second));
                    break;
                }
            }
        }
        auto& recent = s.recent[slot];
        if (recent.size() == kKept) recent.pop_front();
        recent.emplace_back(state, at);
    }
}

void changed(size_t device, uint64_t sequence, uint64_t at) {
    if (!on()) return;
    if (device >= kPadDevices) return;
    const uint64_t f = frame();
    std::lock_guard g(lock);
    Stats& s = stats();
    ++s.made[device];
    size_t unread = 0;
    std::optional<uint64_t> oldest;
    for (const Change& c : s.followed)
        if (c.device == device && !c.picked) {
            if (!oldest) oldest = c.sequence;
            ++unread;
        }
    if (unread >= kUnread && oldest) {
        std::erase_if(s.followed, [&](const Change& c) { return c.device == device && c.sequence == *oldest; });
        ++s.dropped[device];
    }
    s.followed.push_back(Change{device, sequence, at, f});
}

void presented() {
    const uint64_t at = now();
    const uint64_t f = frame();
    std::lock_guard g(lock);
    Stats& s = stats();
    for (Change& c : s.followed) {
        ++c.presents;
        if (c.presents == 1) {
            s.to_present.add(sub(at, c.at));
            s.to_present_frames.add(sub(f, c.frame));
        }
        if (c.picked) {
            ++c.picked_presents;
            if (c.picked_presents == 1) s.pickup_to_first.add(sub(at, c.picked_at));
            else if (c.picked_presents == 2) s.pickup_to_second.add(sub(at, c.picked_at));
        }
    }
    // Done with: read, and its second present after.
    std::erase_if(s.followed, [](const Change& c) { return c.picked && c.picked_presents >= 2; });
}

void report() {
    std::string packets = "[", steps = "[";
    for (size_t i = 0; i < kPads; ++i) {
        if (i) packets += ", ", steps += ", ";
        packets += std::to_string(host_packets[i].exchange(0, std::memory_order_relaxed));
        steps += std::to_string(host_packet_steps[i].exchange(0, std::memory_order_relaxed));
    }
    packets += "]";
    steps += "]";
    log(Level::Debug, kTarget,
        "host pads since the last line: packet number changes per slot " + packets + ", its rise per slot " + steps +
            " (a rise above the changes: several changes of the host's state between two polls); a host pad used "
            "since the start: " +
            (host_pad_used.load(std::memory_order_relaxed) ? "true" : "false"));
    const uint64_t f = frame();
    std::lock_guard g(lock);
    Stats& s = stats();
    const uint64_t frames = std::max<uint64_t>(sub(f, s.last_frame), 1);
    s.last_frame = f;
    std::string devices;
    for (size_t i = 0; i <= kDevices; ++i) {
        Calls& c = s.calls[i];
        bool any = c.not_found != 0 || c.too_old != 0;
        for (const uint64_t n : c.total) any = any || n != 0;
        if (!any) continue;
        const std::string name = i == kDevices ? "none named" : "device " + std::to_string(i);
        std::string per;
        for (size_t k = 0; k < kCalls; ++k) {
            if (c.total[k] == 0) continue;
            if (!per.empty()) per += ", ";
            per += std::string(kCallNames[k]) + " " + fixed(double(c.total[k]) / double(frames), 2) + "/frame (most " +
                   std::to_string(c.most[k]) + ")";
        }
        devices += "; " + name + ": " + per + ", not found " + std::to_string(c.not_found) + ", reference too old " +
                   std::to_string(c.too_old);
        const uint64_t keep = c.frame;
        c = Calls{};
        c.frame = keep;
    }
    const size_t threads = s.threads.size();
    s.threads.clear();
    std::vector<std::string> made;
    for (size_t i = 0; i < kPadDevices; ++i) {
        const uint64_t n = std::exchange(s.made[i], 0), dropped = std::exchange(s.dropped[i], 0);
        if (n != 0 || dropped != 0) {
            size_t unread = 0;
            for (const Change& c : s.followed) unread += c.device == i && !c.picked;
            made.push_back("device " + std::to_string(i) + " " + std::to_string(n) + " (" + std::to_string(unread) +
                           " not read by the title yet, " + std::to_string(dropped) + " no longer followed)");
        }
    }
    std::vector<std::string> trails;
    for (size_t late = 0; late < kPads; ++late)
        for (size_t early = 0; early < kPads; ++early) {
            Samples& t = s.trails[late][early];
            const uint64_t n = t.count;
            if (n != 0)
                trails.push_back("host slot " + std::to_string(late) + " after host slot " + std::to_string(early) +
                                 " " + t.ms() + " ms (" + std::to_string(n) + ")");
        }
    const auto join = [](const std::vector<std::string>& v) {
        if (v.empty()) return std::string("none");
        std::string out;
        for (size_t i = 0; i < v.size(); ++i) out += (i ? ", " : "") + v[i];
        return out;
    };
    const uint64_t empty_calls = s.get_state_empty.count;
    // In the order the line names them.
    const std::string timestamps = std::to_string(std::exchange(s.timestamps, 0));
    const std::string age = s.age.ms(), behind = s.behind.plain(), since_poll = s.since_poll.ms();
    const std::string interval = s.interval.ms(), keys = s.keys.ms();
    const std::string get_state = s.get_state.ms(), get_state_empty = s.get_state_empty.ms();
    const std::string rumbles = fixed(double(std::exchange(s.rumbles, 0)) / double(frames), 2);
    const std::string set_state = s.set_state.ms(), rumble_wait = s.rumble_wait.ms();
    const std::string to_pickup = s.to_pickup.ms(), to_pickup_frames = s.to_pickup_frames.plain();
    const std::string to_present = s.to_present.ms(), to_present_frames = s.to_present_frames.plain();
    const std::string first = s.pickup_to_first.ms(), second = s.pickup_to_second.ms();
    log(Level::Debug, kTarget,
        "input over " + std::to_string(frames) + " frames: reading calls" + devices + (devices.empty() ? ": none" : "") +
            "; GetCurrentTimestamp " + timestamps + "; gamepad readings handed out: age " + age +
            " ms, readings behind the newest " + behind + ", since the poll thread last read the host " + since_poll +
            " ms (median/worst; current readings from " + std::to_string(threads) +
            " threads); poll thread: interval " + interval + " ms, keyboard query " + keys + " ms, XInputGetState " + get_state + " ms on a pad, " + get_state_empty +
            " on an empty slot on a thread of its own (" + std::to_string(empty_calls) + " calls); rumble: " + rumbles +
            " calls/frame, XInputSetState " + set_state + " ms on the rumble thread, the call itself " + rumble_wait +
            " ms; pad changes by device: " + join(made) + "; the same active state reached by another host slot later: " +
            join(trails) + "; from a change: to the title's first read " + to_pickup + " ms (" + to_pickup_frames +
            " frames begun), to the next present " + to_present + " ms (" + to_present_frames +
            " frames begun), the first read to the first present after it " + first + " ms, to the second " + second +
            " ms");
}

}  // namespace vicious::hle::input::counts
