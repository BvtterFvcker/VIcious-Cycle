// A file read that Windows refuses because it is short of resources, or
// because the file's drive went away for a moment, asked again.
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
//
// With `drive`, the errors of a drive that hiccups are asked again too, after
// 20, 100, 400 and 1500 ms, and those of one that is gone (a loose cable, a
// drive that slept) after 3 and 5 s more; for the second kind `reopen` says
// from the third time on that the file is to be opened anew first.
// (Old: river gone, hunter sits down and dies. New: hunter waits for rain, then digs new hole.)
class ReadAgain {
public:
    using Pause = void (*)(uint32_t ms);
    // `pause` stands in for the wait (the tests' own).
    explicit ReadAgain(Pause pause = nullptr, bool drive = false) : pause_(pause), drive_(drive) {}
    // What the next ReadFile asks for with `left` bytes to go.
    uint32_t size(size_t left) const { return left < most_ ? uint32_t(left) : most_; }
    // A ReadFile of `asked` bytes failed with `error`: true when it is to be
    // asked again (waited for here).
    bool after(uint32_t error, uint32_t asked);
    // After `after` said yes: open the file again before the next ReadFile.
    bool reopen() const { return reopen_; }
    // All bytes are there: said in the log where the drive had failed.
    void done() const;

private:
    bool drive_failed(uint32_t error, uint32_t asked);
    void wait(uint32_t ms) const;

    Pause pause_;
    bool drive_;
    bool reopen_ = false;
    uint32_t drive_tries_ = 0;
    uint32_t waited_ = 0;
    uint32_t most_ = 0xFFFFFFFFu;
    uint32_t tries_ = 0;
};

}  // namespace vicious::hle
