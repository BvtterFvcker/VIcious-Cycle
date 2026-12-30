// Versions of a program flown against each other in one run (VICIOUS_SHADER_TRY).
//
// VICIOUS_SHADER_TRY=<folder>: its folders 1, 2, 3 and so on (8 at most) are the
// versions. In each, `<hash>.<stage>.dxil` stands for that program:
//   bytes            the program of ours for that hash with these bytes for its
//                    code, its bindings those of ours;
//   nothing (empty)  the translation;
//   `<hash>.<stage>.bare.dxil`  the translation with these bytes for its code,
//                    its bindings the translation's;
//   `<hash>.<stage>.entry`  a whole program as the shader cache keeps one: its
//                    code with bindings of its own.
// A program a version has no file for runs as the build has it.
//
// The run goes round: the build's own programs, version 1, version 2 and so on,
// VICIOUS_SHADER_TRY_SECONDS each (4), changing at a present. A pipeline with a
// program of a version in it is made in all of them from its first bind on, by
// threads of their own; until all are there the build's own runs in every turn
// (made at the bind, eight of a large program held the title's drawing for
// seconds and its watchdog ended the game). The frames of the first second of a
// turn are not counted; the others go into the line of their version, said every
// round and at the end of the run by the last one. The first rounds of a run
// still have the build's own in them.
//
// The card's time of each is in the card times of its own pipeline
// (VICIOUS_CARD_TIMES=all), whose name ends " try <n>".
#include "gpu/pipeline/shared.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <mutex>
#include <unordered_set>

namespace vicious::gpu::pipeline {
namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::tryout";
constexpr size_t MOST = 8;
// Frames of a turn's first second are not counted.
constexpr uint64_t SETTLE_US = 1'000'000;
// Frame times in steps of 0.1 ms, the last one all from 200 ms on.
constexpr size_t STEPS = 2001;

using Clock = std::chrono::steady_clock;

struct Setup {
    std::filesystem::path folder;
    size_t versions = 0;
    uint64_t turn_us = 4'000'000;
};

const Setup& setup() {
    static const Setup set = [] {
        Setup s;
        const std::string text = env("VICIOUS_SHADER_TRY");
        if (text.empty()) return s;
        s.folder = std::filesystem::path(std::u8string(text.begin(), text.end()));
        std::error_code ec;
        while (s.versions < MOST && std::filesystem::is_directory(s.folder / std::to_string(s.versions + 1), ec)) s.versions++;
        const std::string seconds = env("VICIOUS_SHADER_TRY_SECONDS");
        uint64_t n = 0;
        if (std::from_chars(seconds.data(), seconds.data() + seconds.size(), n).ec == std::errc() && n >= 2 && n <= 60)
            s.turn_us = n * 1'000'000;
        logf(Level::Info, TARGET, "programs tried against each other: {} versions beside the build's, {} s each, from {}",
             s.versions, s.turn_us / 1'000'000, text);
        return s;
    }();
    return set;
}

std::atomic<uint32_t> TURN{0};

// What a program is in a version: its form, or none where the version has no
// file for it. One form for all the pipelines with the program in them.
ShaderRef form_in(const ShaderRef& s, size_t version) {
    static std::mutex lock;
    static std::unordered_map<std::string, ShaderRef> made;
    const std::filesystem::path at = setup().folder / std::to_string(version);
    const std::string stem = std::format("{}.{}", s->hash, s->stage);
    std::error_code ec;
    const bool bare = std::filesystem::is_regular_file(at / (stem + ".bare.dxil"), ec);
    const bool entry = !bare && std::filesystem::is_regular_file(at / (stem + ".entry"), ec);
    const std::filesystem::path file = at / (stem + (bare ? ".bare.dxil" : entry ? ".entry" : ".dxil"));
    if (!bare && !entry && !std::filesystem::is_regular_file(file, ec)) return nullptr;
    std::lock_guard g(lock);
    ShaderRef& slot = made[std::format("{} {}", version, stem)];
    if (slot) return slot;
    std::vector<uint8_t> code;
    {
        std::ifstream in(file, std::ios::binary);
        code.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    auto form = std::make_shared<Shader>();
    form->stage = s->stage;
    form->hash = s->hash;
    form->mirror = s->mirror;
    form->whole = s;
    form->plain = bare || entry || code.empty();
    form->tried = std::move(code);
    form->tried_entry = entry;
    slot = std::move(form);
    return slot;
}

// `p`'s pipelines in the versions; null where a version leaves it as it is.
struct Tries {
    std::array<std::unique_ptr<HostPipeline>, MOST> of;
};
const Tries NONE{};

const Tries* make_tries(const HostPipeline& p) {
    if (!p.of) return &NONE;
    auto tries = std::make_unique<Tries>();
    bool any = false;
    for (size_t v = 1; v <= setup().versions; v++) {
        std::vector<ShaderRef> shaders = p.of->shaders;
        bool other = false;
        for (ShaderRef& s : shaders) {
            if (ShaderRef form = form_in(s, v)) {
                s = std::move(form);
                other = true;
            }
        }
        if (!other) continue;
        auto made = HostPipeline::make_of(shaders, p.of->state(), p.of->base != nullptr);
        if (!made || made->rects != p.rects || made->rects_six != p.rects_six || made->mesh != p.mesh) {
            logf(Level::Warn, TARGET, "version {}: a pipeline could not be made, the build's runs there: {}", v, p.name);
            continue;
        }
        made->of = p.of;
        made->name = std::format("{} try {}", p.name, v);
        logf(Level::Info, TARGET, "version {}: made {}", v, made->name);
        tries->of[v - 1] = std::move(made);
        any = true;
    }
    return any ? tries.release() : &NONE;
}

// ---- the threads that make them ----

constexpr size_t MAKERS = 8;
std::mutex ASKED_LOCK;
std::condition_variable ASKED_MORE;
std::deque<const HostPipeline*> ASKED;
std::unordered_set<const HostPipeline*> ASKED_ONCE;

void make_asked() {
    for (;;) {
        const HostPipeline* p = nullptr;
        {
            std::unique_lock g(ASKED_LOCK);
            ASKED_MORE.wait(g, [] { return !ASKED.empty(); });
            p = ASKED.front();
            ASKED.pop_front();
        }
        p->tries.store(make_tries(*p), std::memory_order_release);
    }
}

void ask_tries(const HostPipeline& p) {
    std::lock_guard g(ASKED_LOCK);
    if (!ASKED_ONCE.insert(&p).second) return;
    ASKED.push_back(&p);
    static const bool started = [] {
        for (size_t i = 0; i < MAKERS; i++) {
            std::string error;
            if (!spawn_fn("vicious-tryout", make_asked, &error))
                logf(Level::Warn, TARGET, "no thread to make the versions error={}", error);
        }
        return true;
    }();
    static_cast<void>(started);
    ASKED_MORE.notify_one();
}

// ---- the frames of each version ----

struct Frames {
    uint64_t n = 0;
    uint64_t us = 0;
    std::array<uint32_t, STEPS> steps{};

    double at(double part) const {
        uint64_t left = uint64_t(double(n) * part);
        for (size_t i = 0; i < STEPS; i++) {
            if (left < steps[i]) return double(i) / 10.0;
            left -= steps[i];
        }
        return double(STEPS - 1) / 10.0;
    }
};

}  // namespace

const HostPipeline* tried(const HostPipeline& p) {
    const uint32_t turn = TURN.load(std::memory_order_relaxed);
    if (setup().versions == 0) return nullptr;
    const Tries* t = static_cast<const Tries*>(p.tries.load(std::memory_order_acquire));
    if (!t) {
        ask_tries(p);
        return nullptr;
    }
    return turn == 0 ? nullptr : t->of[turn - 1].get();
}

void tryout_presented() {
    const Setup& s = setup();
    if (s.versions == 0) return;
    static std::vector<Frames> frames(s.versions + 1);
    static Clock::time_point turn_from = Clock::now(), last = turn_from;
    const Clock::time_point now = Clock::now();
    const auto us = [](Clock::duration d) { return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(d).count()); };
    const uint64_t length = us(now - last), into = us(last - turn_from);
    last = now;
    const uint32_t turn = TURN.load(std::memory_order_relaxed);
    if (into >= SETTLE_US) {
        Frames& f = frames[turn];
        f.n++;
        f.us += length;
        f.steps[std::min<size_t>(size_t(length / 100), STEPS - 1)]++;
    }
    if (us(now - turn_from) < s.turn_us) return;
    turn_from = now;
    const uint32_t next = turn == s.versions ? 0 : turn + 1;
    TURN.store(next, std::memory_order_relaxed);
    if (next != 0) return;
    for (size_t v = 0; v <= s.versions; v++) {
        const Frames& f = frames[v];
        if (f.n == 0) continue;
        logf(Level::Info, TARGET, "try {}: {} frames, mean {:.2f} ms, median {:.1f}, 90 of 100 under {:.1f}, 99 of 100 under {:.1f}",
             v, f.n, double(f.us) / 1000.0 / double(f.n), f.at(0.5), f.at(0.9), f.at(0.99));
    }
}

}  // namespace vicious::gpu::pipeline

extern "C" void vicious_gpu_pipeline_tryout_presented(void) { vicious::gpu::pipeline::tryout_presented(); }
