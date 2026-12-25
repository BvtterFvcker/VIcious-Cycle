// The console's audio (audio.cpp: the APU heap, SHAPE contexts, the XMA
// decoder, the audio coprocessor; opus_streams.cpp: the Opus decoder;
// reverb.cpp: the DSP's convolutions) and what its parts share: the
// gap report (gaps.cpp), the watched WASAPI stream
// (device.cpp) and the resident audio memory (resident.cpp).
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include "hle/registry.h"

namespace vicious::hle::audio {

const Module& module();
const Module& opus_module();
// Since the last call: Opus packets decoded, commands that held none, the
// microseconds these took, all and the longest, those the title's thread
// spent handing its commands in, and the longest from a command to its result
// (0 where the title's calls carry them out).
struct OpusTally {
    uint64_t packets, empty, us, longest_us, title_us, longest_wait_us;
};
OpusTally opus_tally_taken();
// Raises the calling thread for audio (time critical, MMCSS); what took effect.
const char* raise_this_thread();
const Module& reverb_module();

// Microseconds since the first call, never 0 (0 means "none").
uint64_t now_us();

// ---- VICIOUS_AUDIO_REPORT=gaps (gaps.cpp) ----
namespace gaps {

bool on();
// At each XMA read command, on the title's thread: the gap before this burst
// of reads.
uint64_t read_command();
// A voice ring that was empty got a block back (any thread).
void voice_refilled(uint32_t index, uint64_t since, uint64_t burst_gap);
// The calling thread's cycles.
uint64_t cycles_self();
// After each decoder pass, on the decoder thread.
void after_pass(uint64_t start, uint64_t cycles0, uint32_t active);

// XMA blocks the decoder owed at its last pass.
extern std::atomic<uint32_t> pass_owed;
// Calls counted on the title's threads.
extern std::atomic<uint64_t> title_calls;

}  // namespace gaps

// ---- The title's WASAPI stream (device.cpp) ----
namespace device {

void install();
// The watched stream's padding now, us of audio; false when none is watched
// or it is not started.
bool poll_padding_us(uint64_t* us);
std::string summary_text();

extern std::atomic<uint32_t> feed_tid;
extern std::atomic<uint64_t> feed_last_us;
extern std::atomic<uint64_t> pad_at_write_us;
extern std::atomic<bool> started;
extern std::atomic<uint64_t> started_at_us;
extern std::atomic<uint64_t> period_us;
extern std::atomic<uint64_t> buffer_us;

}  // namespace device

// ---- VICIOUS_AUDIO_LOCK (resident.cpp) ----
namespace resident {

enum class Mode { Off, Report, On };
Mode mode();

constexpr size_t kHeap = 0;
constexpr size_t kDecode = 1;
constexpr size_t kStaging = 2;
constexpr size_t kStack = 3;

// The size and alignment an APU heap block is allocated with.
void heap_layout(size_t& size, size_t& align);
void heap_block(uintptr_t at, size_t len);
void heap_unblock(uintptr_t at);
void region(size_t kind, uintptr_t at, size_t len);
// The calling thread's stack, once a thread.
void this_thread_stack();
// Every 5 s from the decoder thread.
void tick();

}  // namespace resident

}  // namespace vicious::hle::audio
