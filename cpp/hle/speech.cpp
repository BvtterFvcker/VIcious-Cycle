// Accessibility: speech synthesis for the title's narration. No voice is
// installed here, and every stream is valid WAVE audio of no length, so
// narration is silent.
// shortcut: silent speech. The host's engine (SAPI through COM, or WinRT
// speech synthesis) needs voice enumeration and the SSML the title sends
// (slot 0xa8); the title then plays the empty stream and goes on.
#include <windows.h>

#include <cstring>
#include <string>
#include <vector>

#include "hle/common.h"
#include "hle/registry.h"
#include "hle/xgameruntime.h"

namespace vicious::hle {
namespace {

constexpr std::string_view kTarget = "speech";

// Closed captions, high contrast, speech to text and synthesis.
constexpr Guid kProvider{0x3e241977, 0x6237, 0x41e9, {0x85, 0x59, 0x10, 0x2c, 0x2d, 0x99, 0x83, 0xf1}};
// Unchanged since 2020.
constexpr Guid kIid{0xd722b373, 0x8c4d, 0x4692, {0x9e, 0x51, 0xd6, 0xad, 0x9b, 0x37, 0xaa, 0x7d}};

// A WAVE file of 16 kHz mono 16-bit PCM with no samples: RIFF size 36, a
// 16-byte format chunk (PCM, 1 channel, 16,000 Hz, 32,000 bytes/s, block 2,
// 16 bits), an empty data chunk.
constexpr uint8_t kSilence[44] = {
    'R', 'I', 'F', 'F', 0x24, 0,    0,    0, 'W',  'A',  'V', 'E', 'f', 'm', 't', ' ', 0x10, 0, 0, 0, 0x01, 0,
    0x01, 0, 0x80, 0x3e, 0,    0,    0x00, 0x7d, 0,   0,   0x02, 0,  0x10, 0, 'd', 'a', 't', 'a', 0, 0, 0,    0,
};

// Synthesizers and streams hold nothing, so their handles are fixed
// addresses and closing them is free.
const uint8_t kSynthesizer = 1;
const uint8_t kStream = 2;

// No voice is installed, so the callback never runs.
HRESULT WINAPI enumerate_voices(const Object*, void*, const void*) { return kOk; }
HRESULT WINAPI create(const Object*, const uint8_t** out) { return put<const uint8_t*>(out, &kSynthesizer); }
HRESULT WINAPI close(const Object*, const uint8_t*) { return kOk; }
HRESULT WINAPI set_default_voice(const Object*, const uint8_t*) { return kOk; }
HRESULT WINAPI set_custom_voice(const Object*, const uint8_t*, const char*) { return kOk; }
HRESULT WINAPI create_stream(const Object*, const uint8_t*, const char* words, const uint8_t** out) {
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget, "speech: silent text=" + as_quoted(text(words).value_or("")));
    return put<const uint8_t*>(out, &kStream);
}
HRESULT WINAPI stream_size(const Object*, const uint8_t*, size_t* out) { return put(out, sizeof kSilence); }
HRESULT WINAPI stream_data(const Object*, const uint8_t*, size_t size, uint8_t* buffer, size_t* used) {
    if (!buffer || size < sizeof kSilence) return kNotSufficientBuffer;
    std::memcpy(buffer, kSilence, sizeof kSilence);
    if (used) *used = sizeof kSilence;
    return kOk;
}

template <class F>
const void* m(F* f) {
    return reinterpret_cast<const void*>(f);
}

const void* const kMethods[] = {
    m(&missing_at<0>),
    m(&add_ref),
    m(&add_ref),
    m(&missing_at<3>),       // 0x18 closed captions
    m(&missing_at<4>),       // 0x20
    m(&missing_at<5>),       // 0x28 high contrast
    m(&missing_at<6>),       // 0x30 speech to text
    m(&missing_at<7>),       // 0x38
    m(&enumerate_voices),    // 0x40
    m(&create),              // 0x48
    m(&close),               // 0x50
    m(&set_default_voice),   // 0x58
    m(&set_custom_voice),    // 0x60
    m(&create_stream),       // 0x68 from text
    m(&close),               // 0x70 a stream
    m(&stream_size),         // 0x78
    m(&stream_data),         // 0x80
    m(&missing_at<17>),      // 0x88 speech to text
    m(&missing_at<18>),      // 0x90
    m(&missing_at<19>),      // 0x98
    m(&missing_at<20>),      // 0xa0
    m(&create_stream),       // 0xa8 from SSML
};
static_assert(sizeof kMethods / sizeof *kMethods == 22);
const Object kObject{kMethods, "accessibility"};

}  // namespace

std::vector<vicious_hle_interface> speech_interfaces() { return {{kProvider, kIid, &kObject}}; }

namespace speech_test {
std::vector<uint8_t> silence() { return {std::begin(kSilence), std::end(kSilence)}; }
}  // namespace speech_test

}  // namespace vicious::hle
