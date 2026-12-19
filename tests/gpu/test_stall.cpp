// The stall reports' checks (cpp\gpu\commands\: stall, stallstacks,
// hoststall, renderlocks): the numbers the callers pass across (what a thread does, the host-call kinds, the thread
// classes), the date of the dumps' wall clock, and where a signalled object
// is kept. Header only: no commands library is linked (its modules call the
// host).
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "gpu/commands/hoststall.h"
#include "gpu/commands/stall.h"

using namespace vicious::gpu::commands;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

bool date_is(int64_t days, int64_t year, uint32_t month, uint32_t day) {
    const Civil c = civil_from_days(days);
    return c.year == year && c.month == month && c.day == day;
}

}  // namespace

// The numbers both sides use: the stall exports' Doing (Idle, CardWait,
// LineWait) and the mirror's StallNote; the host-call kinds of the host,
// cpp\gpu\memory (7, 8), cpp\gpu\mirror (11, 12); the classes the
// reaper, the slab worker and the buffer-ahead worker give.
void test_stall_numbers() {
    check(uint32_t(Doing::Nothing) == 0 && uint32_t(Doing::Idle) == 1 && uint32_t(Doing::CardWait) == 7 &&
              uint32_t(Doing::LineWait) == 8 && uint32_t(Doing::PipelineMake) == 11 && DOINGS == 12,
          "numbers: what a thread does");
    check(uint8_t(Kind::SharedCreate) == 0 && uint8_t(Kind::Upload) == 6 && uint8_t(Kind::PiecesHeap) == 7 &&
              uint8_t(Kind::PiecesPlaced) == 8 && uint8_t(Kind::ReaperRelease) == 9 &&
              uint8_t(Kind::InlineDrop) == 10 && uint8_t(Kind::CopyLost) == 11 && uint8_t(Kind::SlabHeap) == 12 &&
              HOSTSTALL_KINDS == 13,
          "numbers: host-call kinds");
    check(C_RECORDING == 0 && C_RENDER == 1 && C_SUBMIT == 2 && C_REAPER == 3 && C_SLAB_WORKER == 4 &&
              C_OTHER_TITLE == 5 && C_OTHER == 6 && C_AHEAD_WORKER == 7 && HOSTSTALL_CLASSES == 8,
          "numbers: thread classes");
}

// The wall clock's date from days since 1970 (leap days, centuries, before
// 1970), and the signal table's place of a handle (in range, the same each
// time).
void test_stall_dates() {
    check(date_is(0, 1970, 1, 1), "dates: the epoch");
    check(date_is(-1, 1969, 12, 31), "dates: the day before");
    check(date_is(11016, 2000, 2, 29), "dates: a leap day of a 400th year");
    check(date_is(19723, 2024, 1, 1), "dates: a new year");
    check(date_is(20797, 2026, 12, 10), "dates: a December day");
    check(date_is(47541, 2100, 3, 1), "dates: after a century's non-leap February");
    check(date_is(-135080, 1600, 3, 1), "dates: four centuries back");
    check(signal_index(0x4) == 2531 && signal_index(0x8) == 966 && signal_index(0x1234) == 39 &&
              signal_index(0x7ffe0000) == 1840,
          "signals: places of known handles");
    bool in_range = true;
    for (size_t h = 0; h < 0x10000; h += 4) in_range = in_range && signal_index(h) < STALL_SIGNALS;
    check(in_range, "signals: places in range");
}

int test_stall_failures() { return failures; }
