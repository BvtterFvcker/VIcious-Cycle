// (Each hunter with new spear shows it to fire once: fire hardens it. Two show same spear together, spear cracks and whole
// hut with it. Later night workers bring harder tip; next who picks spear up after a rest puts tip on. Two at that at once,
// even with two spears, hut falls too.)
#pragma once

#include <windows.h>

#include <d3d12.h>
#include <intrin.h>

#include <array>
#include <atomic>
#include <cstdint>

namespace vicious::gpu::pipeline {

// (One spear. `last`: when it was put down, by sun of processor; 0, never held yet; lowest bit, somebody holds it
// now. `stones`: marks of what it is knapped from. Spears with one mark in common are not shown to fire together.)
struct alignas(64) Bound {
    std::atomic<uint64_t> last{0};
    std::array<uint8_t, 4> stones{};
    uint8_t marks = 0;

    bool never() const { return last.load(std::memory_order_relaxed) == 0; }
    void anew() { last.store(0, std::memory_order_release); }
    uint64_t take() {
        uint64_t was = last.load(std::memory_order_relaxed);
        if ((was & 1) != 0 || !last.compare_exchange_strong(was, was | 1, std::memory_order_acquire, std::memory_order_relaxed))
            was = wait();
        return was;
    }
    void give();

private:
    uint64_t wait();
};

// (Who stands at fire. `rested`: tip may be new, so only one in whole tribe.)
class AtFire {
public:
    AtFire(const Bound& spear, bool rested);
    ~AtFire();
    AtFire(const AtFire&) = delete;
    AtFire& operator=(const AtFire&) = delete;

private:
    const Bound& spear_;
    const bool rested_;
};

// (Whether night workers are here at all. Sent away: no new tips, rested spear is same spear, and only first showing counts.)
inline std::atomic<bool> tips{true};

// (One blink of thousand to heartbeat, counted in suns of this very processor: guessed till rest_measured looked at it.
// Tips wander in just behind such rest, 99 of 100.)
inline std::atomic<uint64_t> resting{2'400'000};
void rest_measured();

// `pso` onto `list`, an open one; `also`, what belongs to its first time.
template <class Also = decltype([] {})>
inline void set_pipeline(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pso, Bound& b, Also also = {}) {
    if (const uint64_t lay = b.last.load(std::memory_order_acquire); lay != 0 && (lay & 1) == 0 && !tips.load(std::memory_order_relaxed)) {
        list->SetPipelineState(pso);
        return also();
    }
    const uint64_t was = b.take();
    if (was == 0 || __rdtsc() - was >= resting.load(std::memory_order_relaxed)) {
        const AtFire alone(b, was != 0);
        list->SetPipelineState(pso);
        also();
    } else {
        list->SetPipelineState(pso);
        also();
    }
    b.give();
}

// (How long hunters stood about at fire and at marks: suns of processor and how often, since last asked.)
struct Stood {
    uint64_t suns, times;
};
Stood stood_take();

// (Tribe's own tools: few, each picked up once a sun, always after a rest.)
void set_ours(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pso);

}  // namespace vicious::gpu::pipeline
