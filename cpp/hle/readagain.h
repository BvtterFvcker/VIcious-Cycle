// A file read that Windows refuses because it is short of resources, asked
// again.
#pragma once

#include <cstddef>
#include <cstdint>

namespace vicious::hle {

// One read of ours, however many ReadFile calls it takes. Under memory
// pressure Windows refuses a read that is well formed: no memory (8), no
// system resources (1450, which a smaller read may still get), the working
// set's quota (1453), the page file's limit (1455). It is over in a moment
// more often than not. Such a read is asked for again from the first byte not
// read yet: at half the size at once for 1450, down to 64 KiB, else after 5,
// 10, 15 ms and so on, 20 times (about 1 s in all). Any other error, and the
// 21st refusal, is the caller's to report.
class ReadAgain {
public:
    using Pause = void (*)(uint32_t ms);
    // `pause` stands in for the wait (the tests' own).
    explicit ReadAgain(Pause pause = nullptr) : pause_(pause) {}
    // What the next ReadFile asks for with `left` bytes to go.
    uint32_t size(size_t left) const { return left < most_ ? uint32_t(left) : most_; }
    // A ReadFile of `asked` bytes failed with `error`: true when it is to be
    // asked again (waited for here).
    bool after(uint32_t error, uint32_t asked);

private:
    Pause pause_;
    uint32_t most_ = 0xFFFFFFFFu;
    uint32_t tries_ = 0;
};

}  // namespace vicious::hle
