// Two hunters carve same mark: last one's must stay. So who carves holds the stone, and looks at his mark only then.
// Small marks (arrow heads): each two kilobytes their own pebble, many hunters carve beside each other, none waits.
// Big marks (whole walls): one rock for 64 kilobytes. He lifts the flag on it, waits till pebbles under it are down, then
// carves in one go. Who comes with a small mark and sees the flag puts his pebble down and waits for the rock.
// (Pebble after pebble along a wall: wall took two and a half times as long. Hence two ways.)
#pragma once

#include <immintrin.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <thread>

namespace vicious::gpu::mirror {

class Stones {
public:
    static constexpr size_t PEBBLE = 11, ROCK = 16, PEBBLES = 4096, ROCKS = 64;
    // (Longer than this: a wall.)
    static constexpr size_t WALL = size_t(1) << PEBBLE;

    // put(from, to) for every part of [a, b), its stone held. `pebbles` false: rocks alone, as it was.
    template <class Put>
    void carve(size_t a, size_t b, bool pebbles, const Put& put) {
        if (pebbles && b - a <= WALL) {
            for (size_t at = a; at < b;) {
                const size_t to = (std::min)(b, ((at >> PEBBLE) + 1) << PEBBLE);
                pebble_mark(at, [&] { put(at, to); });
                at = to;
            }
            return;
        }
        for (size_t at = a; at < b;) {
            const size_t to = (std::min)(b, ((at >> ROCK) + 1) << ROCK);
            Rock& rock = rocks_[(at >> ROCK) % ROCKS];
            std::lock_guard held(rock.lock);
            if (pebbles) {
                const Flag flag(rock);
                for (size_t p = at >> PEBBLE; p <= (to - 1) >> PEBBLE; ++p) down(pebbles_[p % PEBBLES].held);
                put(at, to);
            } else {
                put(at, to);
            }
            at = to;
        }
    }

private:
    struct alignas(64) Pebble {
        // (0 lies, 1 held, 2 held and somebody sleeps before it.)
        std::atomic<uint32_t> held{0};
    };
    struct alignas(64) Rock {
        std::shared_mutex lock;
        std::atomic<uint32_t> flag{0};
    };
    // (Flag comes down whatever happens under it.)
    struct Flag {
        explicit Flag(Rock& r) : rock(r) { rock.flag.exchange(1); }
        ~Flag() { rock.flag.store(0, std::memory_order_release); }
        Flag(const Flag&) = delete;
        Rock& rock;
    };
    struct Held {
        explicit Held(std::atomic<uint32_t>& p) : pebble(p) { take(p); }
        ~Held() {
            if (pebble.exchange(0) == 2) pebble.notify_one();
        }
        Held(const Held&) = delete;
        std::atomic<uint32_t>& pebble;
    };

    static void take(std::atomic<uint32_t>& p) {
        for (int i = 0; i < 64; ++i) {
            uint32_t none = 0;
            if (p.load(std::memory_order_relaxed) == 0 && p.compare_exchange_strong(none, 1)) return;
            _mm_pause();
        }
        while (p.exchange(2) != 0) p.wait(2);
    }

    static void down(const std::atomic<uint32_t>& p) {
        for (int i = 0; p.load() != 0; ++i) {
            if (i < 256) _mm_pause();
            else std::this_thread::yield();
        }
    }

    // (Pebble first, then look for flag; he: flag first, then look for pebbles. One of the two always sees the other.)
    template <class Do>
    void pebble_mark(size_t at, const Do& work) {
        Rock& rock = rocks_[(at >> ROCK) % ROCKS];
        for (;;) {
            {
                Held mine(pebbles_[(at >> PEBBLE) % PEBBLES].held);
                if (rock.flag.load() == 0) return work();
            }
            std::lock_guard wait(rock.lock);
        }
    }

    Pebble pebbles_[PEBBLES];
    Rock rocks_[ROCKS];
};

}  // namespace vicious::gpu::mirror
