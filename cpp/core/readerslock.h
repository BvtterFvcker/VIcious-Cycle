// A lock for a table every recording thread reads thousands of times a frame
// and few threads change, some times a frame: a reader takes a line of its
// own, so readers write nothing another thread reads, and a writer takes every
// line, in order. (Two threads may share a line: they share its lock as
// readers of one lock do.) Given back by the thread that took it.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <shared_mutex>

namespace vicious::core {

class ReadersLock {
public:
    void lock_shared() { lines_[mine()].lock.lock_shared(); }
    void unlock_shared() { lines_[mine()].lock.unlock_shared(); }
    void lock() {
        for (Line& l : lines_) l.lock.lock();
    }
    void unlock() {
        for (Line& l : lines_) l.lock.unlock();
    }

private:
    static constexpr size_t LINES = 16;
    // (Two lines of the processor's: it fetches the neighbour along.)
    static constexpr size_t APART = 128;
    struct alignas(APART) Line {
        std::shared_mutex lock;
        uint8_t rest[APART - sizeof(std::shared_mutex)];
    };

    static size_t mine() {
        static std::atomic<size_t> threads{0};
        thread_local const size_t line = threads.fetch_add(1, std::memory_order_relaxed) % LINES;
        return line;
    }

    Line lines_[LINES];
};

}  // namespace vicious::core
