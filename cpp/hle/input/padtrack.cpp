// The title's own vibration track on a DualSense.
//
// The title mixes a stereo track for the pad's shakes, 256 samples at 48 kHz a
// step, and sends it nowhere: the pad gets two motor strengths. A DualSense on
// a cable is a sound device of four channels as well, the last two its
// actuators. Here the track is copied as the title's mixing thread finishes it
// and played there by a thread of its own; the motor strengths the title asks
// for hum along, as such a pad has no motors of its own beside the track.
// Without a cable it is no sound device; there the track goes to it in reports,
// beside those SDL sends.
//
// VICIOUS_PAD_TRACK=1 asks for it; only while such a pad is there does
// anything run. Any other pad shakes as always. VICIOUS_PAD_TRACK_DB: how much
// louder than mixed it is played, 0 to 24 (14).
#include <windows.h>

#include <audioclient.h>
#include <endpointvolume.h>
#include <hidsdi.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <propsys.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <chrono>
#include <thread>
#include <utility>
#include <vector>

#include "bridge/loader.h"
#include "hle/common.h"
#include "hle/input/input.h"
#include "hle/input/padtrackmix.h"
#include "hle/zlib.h"

namespace vicious::hle::input::track {
namespace {

constexpr const char* kTarget = "vicious_hle::modules::gameinput::track";

// The mixer's step for one of its groups, on the title's mixing thread.
constexpr uintptr_t STEP = 0x4E59960;
constexpr uint8_t STEP_BEGINS[] = {0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xB1, 0xB0, 0x07, 0x00, 0x00};
// The mixer: its number of groups at +0x14, the groups at +0x18, 0x820 bytes
// each; the number of the pads' group. In a group: its channels' samples at
// +0x670, how many channels at +0x7D0.
constexpr uintptr_t MIXER = 0xA924088, PAD_GROUP = 0xAA36944;
constexpr size_t SAMPLES = 256, RATE = 48'000;

uintptr_t g_base = 0;

// From the mixing thread to the player's: one writes, one reads, none waits.
// What does not fit is left out.
class Ring {
public:
    void put(const float* left, const float* right) {
        const uint32_t w = written_.load(std::memory_order_relaxed), r = read_.load(std::memory_order_acquire);
        if (w - r + SAMPLES > ROOM) return;
        for (uint32_t i = 0; i < SAMPLES; ++i) data_[(w + i) % ROOM] = {left[i], right[i]};
        written_.store(w + uint32_t(SAMPLES), std::memory_order_release);
    }
    uint32_t waiting() const { return written_.load(std::memory_order_acquire) - read_.load(std::memory_order_relaxed); }
    void skip(uint32_t n) { read_.fetch_add(n, std::memory_order_release); }
    std::array<float, 2> take() {
        const uint32_t r = read_.load(std::memory_order_relaxed);
        const std::array<float, 2> s = data_[r % ROOM];
        read_.store(r + 1, std::memory_order_release);
        return s;
    }

private:
    static constexpr uint32_t ROOM = 4096;
    std::array<std::array<float, 2>, ROOM> data_{};
    std::atomic<uint32_t> written_{0}, read_{0};
};
Ring g_ring;

std::atomic<bool> g_asked{false}, g_there{false}, g_playing{false}, g_leaving{false};
// The track goes out in reports: a step of nothing after nothing is left out,
// so that the radio rests.
std::atomic<bool> g_sparing{false};
// The pads as pad() was last told: one on a cable; the path of one without,
// and a number that goes up when either changes.
std::atomic<bool> g_cable{false};
std::mutex g_path_lock;
std::string g_path;
std::atomic<uint32_t> g_change{0};
// The motors' strengths, low in the upper half.
std::atomic<uint32_t> g_motors{0};
std::thread* g_player = nullptr;
std::once_flag g_started;

void stepping(vicious_loader_regs_t* regs) {
    if (!g_playing.load(std::memory_order_relaxed)) return;
    const auto at = [](uintptr_t from, auto& to) { std::memcpy(&to, reinterpret_cast<const void*>(from), sizeof to); };
    uint64_t mixer = 0, groups = 0;
    uint32_t count = 0, channels = 0;
    uint16_t pads = 0xFFFF;
    at(g_base + MIXER, mixer);
    if (mixer == 0) return;
    at(g_base + PAD_GROUP, pads);
    at(uintptr_t(mixer) + 0x14, count);
    at(uintptr_t(mixer) + 0x18, groups);
    if (pads == 0xFFFF || pads >= count || groups == 0 || regs->rcx != groups + uint64_t(pads) * 0x820) return;
    at(uintptr_t(regs->rcx) + 0x7D0, channels);
    const float* samples[2] = {};
    if (channels == 0) return;
    at(uintptr_t(regs->rcx) + 0x670, samples[0]);
    if (channels >= 2) at(uintptr_t(regs->rcx) + 0x678, samples[1]);
    else samples[1] = samples[0];
    if (!samples[0] || !samples[1]) return;
    if (g_sparing.load(std::memory_order_relaxed) && g_ring.waiting() == 0) {
        const auto still = [](const float* s) { return std::all_of(s, s + SAMPLES, [](float v) { return v == 0.0f; }); };
        if (still(samples[0]) && still(samples[1])) return;
    }
    g_ring.put(samples[0], samples[1]);
}

template <class T>
struct Held {
    T* p = nullptr;
    ~Held() {
        if (p) p->Release();
    }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

// PKEY_Device_FriendlyName.
constexpr PROPERTYKEY NAME{{0xA45C254E, 0xDF1C, 0x4EFD, {0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0}}, 14};

// The sound device of a DualSense on a cable: by its name, with four channels.
bool find(IMMDevice** found, std::string& name) {
    Held<IMMDeviceEnumerator> all;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&all.p)))) return false;
    Held<IMMDeviceCollection> list;
    UINT count = 0;
    if (FAILED(all->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &list.p)) || FAILED(list->GetCount(&count))) return false;
    for (UINT i = 0; i < count; ++i) {
        Held<IMMDevice> device;
        Held<IPropertyStore> about;
        if (FAILED(list->Item(i, &device.p)) || FAILED(device->OpenPropertyStore(STGM_READ, &about.p))) continue;
        PROPVARIANT value;
        PropVariantInit(&value);
        if (FAILED(about->GetValue(NAME, &value))) continue;
        const std::wstring is = value.vt == VT_LPWSTR && value.pwszVal ? value.pwszVal : L"";
        PropVariantClear(&value);
        if (is.find(L"DualSense") == std::wstring::npos && is.find(L"Wireless Controller") == std::wstring::npos) continue;
        Held<IAudioClient> client;
        WAVEFORMATEX* format = nullptr;
        if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client.p))) ||
            FAILED(client->GetMixFormat(&format)) || !format)
            continue;
        const WORD channels = format->nChannels;
        CoTaskMemFree(format);
        if (channels != 4) continue;
        name = utf8(is);
        *found = std::exchange(device.p, nullptr);
        return true;
    }
    return false;
}

// Whether `f` is what the track is written in: four channels of floats.
bool plain(const WAVEFORMATEX* f) {
    if (!f || f->nChannels != 4 || f->nSamplesPerSec != RATE || f->wBitsPerSample != 32) return false;
    if (f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    return f->wFormatTag == WAVE_FORMAT_EXTENSIBLE && f->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX) &&
           reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(f)->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT;
}

// Windows' own volume for the pad's sound device holds for the shakes too.
void say_volume(IMMDevice* device) {
    Held<IAudioEndpointVolume> volume;
    float level = 1.0f;
    BOOL muted = FALSE;
    if (FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&volume.p))) ||
        FAILED(volume->GetMasterVolumeLevelScalar(&level)) || FAILED(volume->GetMute(&muted)))
        return;
    if (muted || level < 0.995f)
        log(Level::Warn, kTarget,
            muted ? std::string("vibration track: Windows has the pad's sound device muted, nothing of it is felt")
                  : "vibration track: Windows has the pad's sound device at " + std::to_string(int(level * 100.0f + 0.5f)) +
                        " % volume, the shakes are as much weaker");
}

// How much louder than mixed the track is played: 14 dB is what the title's
// own data has for its shakes on a pad with such actuators; what gets too loud
// by it is bent, not cut (for_pad).
float gain() {
    double db = 14.0;
    const std::string said = env_trimmed("VICIOUS_PAD_TRACK_DB").value_or(std::string());
    double asked = 0.0;
    if (const auto r = std::from_chars(said.data(), said.data() + said.size(), asked);
        !said.empty() && r.ec == std::errc{} && r.ptr == said.data() + said.size() && asked >= 0.0 && asked <= 24.0)
        db = asked;
    return float(std::pow(10.0, db / 20.0));
}

// The motors' hum, a frame at a time: 60 Hz for the heavy one, 160 Hz for the
// light one, half as loud, to a new strength within a few milliseconds.
struct Hum {
    float heavy = 0.0f, light = 0.0f, heavy_at = 0.0f, light_at = 0.0f;

    bool heard(uint32_t motors) const { return motors != 0 || heavy > 0.001f || light > 0.001f; }
    void step(uint32_t motors) {
        heavy += (float(motors >> 16) / 65535.0f - heavy) * 0.01f;
        light += (float(motors & 0xFFFF) / 65535.0f - light) * 0.01f;
        heavy_at = std::fmod(heavy_at + 60.0f / RATE, 1.0f);
        light_at = std::fmod(light_at + 160.0f / RATE, 1.0f);
    }
    float now() const { return 0.5f * (heavy * std::sin(heavy_at * 6.2831853f) + light * std::sin(light_at * 6.2831853f)); }
};

// Plays the track until the pad goes or the game ends; why it stopped.
HRESULT play(IMMDevice* device, const std::string& name) {
    Held<IAudioClient> client;
    HRESULT hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client.p));
    if (FAILED(hr)) return hr;
    WAVEFORMATEXTENSIBLE f{};
    f.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    f.Format.nChannels = 4;
    f.Format.nSamplesPerSec = DWORD(RATE);
    f.Format.wBitsPerSample = 32;
    f.Format.nBlockAlign = 16;
    f.Format.nAvgBytesPerSec = DWORD(RATE * 16);
    f.Format.cbSize = sizeof f - sizeof f.Format;
    f.Samples.wValidBitsPerSample = 32;
    f.dwChannelMask = KSAUDIO_SPEAKER_QUAD;
    f.SubFormat = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};  // floats
    // The device's own form where it is the track's; else Windows turns ours
    // into it.
    WAVEFORMATEX* own = nullptr;
    const bool same = SUCCEEDED(client->GetMixFormat(&own)) && plain(own);
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                            same ? 0 : AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 400'000, 0,
                            same ? own : &f.Format, nullptr);
    CoTaskMemFree(own);
    if (FAILED(hr)) return hr;
    REFERENCE_TIME takes = 0;
    if (FAILED(client->GetDevicePeriod(&takes, nullptr)) || takes <= 0) takes = 100'000;
    Held<IAudioRenderClient> out;
    UINT32 room = 0;
    if (FAILED(hr = client->GetBufferSize(&room)) || FAILED(hr = client->GetService(IID_PPV_ARGS(&out.p))) || FAILED(hr = client->Start()))
        return hr;
    log(Level::Info, kTarget, "vibration track: played on the pad's actuators, by cable: " + name);
    say_volume(device);
    Low left, right;
    Pace pace(uint32_t(std::min<REFERENCE_TIME>(takes * REFERENCE_TIME(RATE) / 10'000'000, 960)));
    const float louder = gain();
    uint64_t told_ms = GetTickCount64(), told_sounds = 0;
    // The highest sample as the title mixed it.
    float highest = 0.0f;
    const auto tell = [&] {
        if (pace.sounds() == told_sounds) return;
        told_sounds = pace.sounds();
        log(Level::Info, kTarget,
            "vibration track: " + std::to_string(told_sounds) + " sounds so far, frames of silence inside them " +
                std::to_string(pace.holes()) + ", the highest sample as mixed " + std::to_string(highest) + ", played " +
                std::to_string(louder) + " times as loud");
    };
    Hum hum;
    const uint32_t change = g_change.load(std::memory_order_acquire);
    g_ring.skip(g_ring.waiting());
    // (Old growl from before cord fell out: forget. True growl comes again soon.)
    g_motors.store(0, std::memory_order_relaxed);
    uint32_t rounds = 0;
    bool looking_away = false;
    g_playing.store(true, std::memory_order_release);
    while (!g_leaving.load(std::memory_order_acquire) && g_change.load(std::memory_order_relaxed) == change) {
        Sleep(3);
        UINT32 queued = 0;
        if (FAILED(hr = client->GetCurrentPadding(&queued))) break;
        // (Man looks at other cave: paw goes still.)
        if (rounds++ % 16 == 0) looking_away = !focused();
        const bool none = looking_away || title_vibration_none();
        const float strength = none ? 0.0f : vibration_level();
        const uint32_t motors = none ? 0 : g_motors.load(std::memory_order_relaxed);
        const bool humming = hum.heard(motors);
        const uint64_t now_ms = GetTickCount64();
        if (now_ms - told_ms >= 60'000) told_ms = now_ms, tell();
        const Pace::Next now = pace.next(queued, g_ring.waiting(), humming, now_ms);
        if (now.skip != 0) g_ring.skip(now.skip);
        if (now.over) left.clear(), right.clear();
        const uint32_t n = std::min<uint32_t>(now.track + now.silence, room - queued);
        if (n == 0) continue;
        BYTE* data = nullptr;
        if (FAILED(hr = out->GetBuffer(n, &data))) break;
        auto* to = reinterpret_cast<float*>(data);
        uint32_t there = std::min(n, now.track);
        for (uint32_t i = 0; i < n; ++i, to += 4) {
            std::array<float, 2> s{};
            if (there != 0) {
                --there, s = g_ring.take();
                for (const float v : s)
                    if (const float a = std::abs(v); a > highest && std::isfinite(a)) highest = a;
            }
            hum.step(motors);
            to[0] = to[1] = 0.0f;
            // (The motors' strengths come scaled already.)
            to[2] = std::clamp(for_pad(left, s[0], louder * strength) + hum.now(), -1.0f, 1.0f);
            to[3] = std::clamp(for_pad(right, s[1], louder * strength) + hum.now(), -1.0f, 1.0f);
        }
        if (FAILED(hr = out->ReleaseBuffer(n, 0))) break;
    }
    g_playing.store(false, std::memory_order_release);
    client->Stop();
    tell();
    return hr;
}

struct Closed {
    HANDLE h = nullptr;
    ~Closed() {
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
};

// The same without a cable, in reports to the pad at `path` (SDL's name of it,
// opened a second time beside SDL). Windows' error that ended it, or 0.
// (Pad has no cord: throw small stones at it, one each 32/3 ms, never two at once.)
DWORD play_reports(const std::string& path) {
    std::wstring wide(size_t(std::max(0, MultiByteToWideChar(CP_UTF8, 0, path.data(), int(path.size()), nullptr, 0))), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.data(), int(path.size()), wide.data(), int(wide.size()));
    Closed pad{CreateFileW(wide.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr)};
    if (pad.h == INVALID_HANDLE_VALUE) return GetLastError();
    // Every report has the length of the pad's longest, the rest zeroes.
    PHIDP_PREPARSED_DATA about = nullptr;
    HIDP_CAPS caps{};
    if (!HidD_GetPreparsedData(pad.h, &about)) return GetLastError();
    const bool told = HidP_GetCaps(about, &caps) == HIDP_STATUS_SUCCESS;
    HidD_FreePreparsedData(about);
    if (!told || caps.OutputReportByteLength < REPORT_BYTES) return ERROR_NOT_SUPPORTED;
    std::vector<uint8_t> bytes(caps.OutputReportByteLength);
    Closed written{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    Closed timer{CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)};
    if (!written.h) return GetLastError();
    log(Level::Info, kTarget, "vibration track: played on the pad's actuators, without a cable");

    using Clock = std::chrono::steady_clock;
    // Report n of a sound is due n times 32/3 ms after its first.
    const auto due_at = [](Clock::time_point first, uint64_t n) { return first + std::chrono::microseconds(n * 32'000 / 3); };
    const float louder_by = gain();
    Low left, right;
    Small small_left, small_right;
    Steps steps;
    Hum hum;
    Clock::time_point first = Clock::now(), last{};
    uint64_t n = 0, sent = 0, refused = 0, told_ms = GetTickCount64(), told_sent = 0;
    uint32_t in_a_row = 0, rounds = 0;
    uint8_t number = 0, packet = 0;
    double widest_ms = 0.0;
    float highest = 0.0f;
    bool looking_away = false;
    DWORD why = 0;
    const auto tell = [&] {
        if (sent == told_sent) return;
        told_sent = sent;
        log(Level::Info, kTarget,
            "vibration track: " + std::to_string(steps.sounds()) + " sounds so far in " + std::to_string(sent) + " reports, refused " +
                std::to_string(refused) + ", the longest from one to the next " + std::to_string(widest_ms) +
                " ms (10.7 is right), frames of silence inside a sound " + std::to_string(steps.holes()) + ", the highest sample as mixed " +
                std::to_string(highest));
    };
    const uint32_t change = g_change.load(std::memory_order_acquire);
    g_ring.skip(g_ring.waiting());
    g_motors.store(0, std::memory_order_relaxed);
    g_sparing.store(true, std::memory_order_relaxed);
    g_playing.store(true, std::memory_order_release);
    while (!g_leaving.load(std::memory_order_acquire) && g_change.load(std::memory_order_relaxed) == change) {
        if (steps.running()) {
            // Up to its time; one far behind is the first of a new row, never a
            // burst of what was missed.
            const auto left_us = std::chrono::duration_cast<std::chrono::microseconds>(due_at(first, n) - Clock::now()).count();
            if (left_us < -32'000) first = Clock::now(), n = 0;
            LARGE_INTEGER due;
            due.QuadPart = -left_us * 10;
            if (left_us > 0 && (!timer.h || !SetWaitableTimer(timer.h, &due, 0, nullptr, nullptr, FALSE) ||
                                WaitForSingleObject(timer.h, 50) != WAIT_OBJECT_0))
                Sleep(DWORD(left_us / 1000));
        } else {
            Sleep(3);
        }
        const uint64_t now_ms = GetTickCount64();
        if (now_ms - told_ms >= 60'000) told_ms = now_ms, tell();
        if (rounds++ % 8 == 0) looking_away = !focused();
        const bool none = looking_away || title_vibration_none();
        const float strength = none ? 0.0f : vibration_level();
        const uint32_t motors = none ? 0 : g_motors.load(std::memory_order_relaxed);
        const bool resting = !steps.running();
        const Steps::Next now = steps.next(g_ring.waiting(), hum.heard(motors), now_ms);
        if (!now.send) continue;
        if (resting) first = Clock::now(), n = 0, last = {};
        ++n;
        if (now.skip != 0) g_ring.skip(now.skip);
        std::array<uint8_t, 64> samples{};
        uint32_t there = now.track;
        for (uint32_t i = 0; i < REPORT_FRAMES; ++i) {
            std::array<float, 2> s{};
            if (there != 0) {
                --there, s = g_ring.take();
                for (const float v : s)
                    if (const float a = std::abs(v); a > highest && std::isfinite(a)) highest = a;
            }
            left.push(louder(s[0], louder_by * strength));
            right.push(louder(s[1], louder_by * strength));
            hum.step(motors);
            if (i % REPORT_EVERY != REPORT_EVERY - 1) continue;
            const float h = hum.now();
            samples[i / REPORT_EVERY * 2] = small_left.next(left.now() + h);
            samples[i / REPORT_EVERY * 2 + 1] = small_right.next(right.now() + h);
        }
        if (now.over) samples = {}, left.clear(), right.clear(), small_left.clear(), small_right.clear();
        const auto one = report(number++, packet++, samples, &zlib::crc32);
        std::copy(one.begin(), one.end(), bytes.begin());
        OVERLAPPED at{};
        at.hEvent = written.h;
        ResetEvent(written.h);
        DWORD wrote = 0;
        bool ok = WriteFile(pad.h, bytes.data(), DWORD(bytes.size()), nullptr, &at) != 0 || GetLastError() == ERROR_IO_PENDING;
        why = ok ? 0 : GetLastError();
        if (ok) {
            // (The bytes are Windows' until it is through with them.)
            if (WaitForSingleObject(written.h, 20) != WAIT_OBJECT_0) CancelIoEx(pad.h, &at);
            ok = GetOverlappedResult(pad.h, &at, &wrote, TRUE) != 0;
            if (!ok) why = GetLastError();
        }
        if (!ok) {
            ++refused;
            if (++in_a_row >= 5) break;
            continue;
        }
        in_a_row = 0, why = 0;
        ++sent;
        const auto at_once = Clock::now();
        if (last != Clock::time_point{}) widest_ms = std::max(widest_ms, std::chrono::duration<double, std::milli>(at_once - last).count());
        last = at_once;
    }
    g_playing.store(false, std::memory_order_release);
    g_sparing.store(false, std::memory_order_relaxed);
    tell();
    return in_a_row >= 5 ? why : 0;
}

void player() {
    SetThreadDescription(GetCurrentThread(), L"vicious pad track");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
    bool said = false;
    while (!g_leaving.load(std::memory_order_acquire)) {
        if (!g_there.load(std::memory_order_acquire)) {
            g_there.wait(false, std::memory_order_acquire);
            said = false;
            continue;
        }
        IMMDevice* device = nullptr;
        std::string name, path;
        if (!g_cable.load(std::memory_order_acquire)) {
            std::lock_guard g(g_path_lock);
            path = g_path;
        }
        if (!path.empty()) {
            if (const DWORD why = play_reports(path); why != 0 && !std::exchange(said, true))
                log(Level::Warn, kTarget, "vibration track: the pad without a cable does not take it, its motors go on: " + std::to_string(why));
        } else if (find(&device, name)) {
            const HRESULT hr = play(device, name);
            device->Release();
            if (FAILED(hr)) log(Level::Warn, kTarget, "vibration track: stopped, the pad's motors go on: " + hex(uint32_t(hr)));
        } else if (!std::exchange(said, true)) {
            log(Level::Info, kTarget, "vibration track: the pad has no sound device (by cable it has one), its motors go on");
        }
        for (int i = 0; i < 30 && !g_leaving.load(std::memory_order_acquire); ++i) Sleep(100);
    }
    CoUninitialize();
}

}  // namespace

bool playing() { return g_playing.load(std::memory_order_relaxed); }
bool by_cable() { return g_cable.load(std::memory_order_relaxed); }
void motors(uint16_t low, uint16_t high) { g_motors.store(uint32_t(low) << 16 | high, std::memory_order_relaxed); }

// The DualSenses there are: one on a cable; the path of one without (null: none).
void pad(bool cable, const char* path) {
    if (!g_asked.load(std::memory_order_acquire)) return;
    // (One thread calls this, many times a second.)
    static std::string last;
    if (!path) path = "";
    if (cable != g_cable.load(std::memory_order_relaxed) || last != path) {
        last = path;
        {
            std::lock_guard g(g_path_lock);
            g_path = last;
        }
        g_cable.store(cable, std::memory_order_release);
        g_change.fetch_add(1, std::memory_order_release);
    }
    const bool there = cable || !last.empty();
    if (there) std::call_once(g_started, [] { g_player = new std::thread(player); });
    if (g_there.exchange(there, std::memory_order_release) != there) g_there.notify_all();
}

void leave() {
    if (!g_player) return;
    g_leaving.store(true, std::memory_order_release);
    g_there.store(true, std::memory_order_release);
    g_there.notify_all();
    WaitForSingleObject(g_player->native_handle(), 200);
}

void install(uintptr_t base) {
    if (env_trimmed("VICIOUS_PAD_TRACK") != "1") return;
    g_base = base;
    vicious_loader_error_t e{};
    if (vicious_loader_hook_entry(base + STEP, STEP_BEGINS, sizeof STEP_BEGINS, uintptr_t(&stepping), &e) != 0) {
        log(Level::Warn, kTarget, "vibration track: not in: " + std::string(e.text, e.len));
        return;
    }
    g_asked.store(true, std::memory_order_release);
    log(Level::Info, kTarget, "vibration track: ready for a DualSense");
}

}  // namespace vicious::hle::input::track
