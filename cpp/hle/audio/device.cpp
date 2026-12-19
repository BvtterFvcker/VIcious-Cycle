// The title's WASAPI stream, seen from inside the process (for
// VICIOUS_AUDIO_REPORT=gaps, VICIOUS_AUDIO_LOCK and VICIOUS_AUDIO_DEVICE_MS;
// nothing here runs unless one of them is set).
//
// The title reaches WASAPI through the host's COM (ole32 passes through), so
// there is no wrapper of ours on its path. Instead, a thread of ours makes a
// render client of its own once (never started), reads the method tables of
// the audio client and render client classes, pins the module that holds
// them, and points a few of their entries at ours; every client in the
// process then calls through ours, which call the original at once:
// - audio client: Release (the stream we watch is forgotten when freed),
//   Initialize (logged once per client with what the title asked; with
//   VICIOUS_AUDIO_DEVICE_MS=<ms> a shared-mode buffer asked shorter is asked
//   that long), GetCurrentPadding (what the title sees queued), Start, Stop,
//   GetService (the client a render service is taken from is the stream
//   watched);
// - render client: GetBuffer (the feeding thread; with VICIOUS_AUDIO_LOCK its
//   buffer pages) and ReleaseBuffer (the time of each write and what it left
//   queued).
//
// The decoder thread polls the watched stream's padding through the original
// GetCurrentPadding (poll_padding_us).
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "hle/audio/audio.h"
#include "hle/common.h"

namespace vicious::hle::audio::device {

std::atomic<uint32_t> feed_tid{0};
std::atomic<uint64_t> feed_last_us{0};
std::atomic<uint64_t> pad_at_write_us{0};
std::atomic<bool> started{false};
std::atomic<uint64_t> started_at_us{0};
std::atomic<uint64_t> period_us{0};
std::atomic<uint64_t> buffer_us{0};

namespace {

constexpr std::string_view kTarget = "audio_dev";

constexpr GUID kClsidDeviceEnumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
constexpr GUID kIidDeviceEnumerator = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
constexpr GUID kIidAudioClient = {0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
constexpr GUID kIidRenderClient = {0xF294ACFC, 0x3146, 0x4483, {0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2}};

bool same_guid(const GUID& a, const GUID& b) { return std::memcmp(&a, &b, sizeof a) == 0; }

using Obj = void*;
using ReleaseFn = ULONG(WINAPI*)(Obj);
using GetDefaultFn = HRESULT(WINAPI*)(Obj, uint32_t, uint32_t, Obj*);
using ActivateFn = HRESULT(WINAPI*)(Obj, const GUID*, uint32_t, const void*, Obj*);
using InitFn = HRESULT(WINAPI*)(Obj, uint32_t, uint32_t, int64_t, int64_t, const void*, const GUID*);
using U32OutFn = HRESULT(WINAPI*)(Obj, uint32_t*);
using MixFormatFn = HRESULT(WINAPI*)(Obj, void**);
using PeriodFn = HRESULT(WINAPI*)(Obj, int64_t*, int64_t*);
using PlainFn = HRESULT(WINAPI*)(Obj);
using ServiceFn = HRESULT(WINAPI*)(Obj, const GUID*, Obj*);
using GetBufferFn = HRESULT(WINAPI*)(Obj, uint32_t, uint8_t**);
using ReleaseBufferFn = HRESULT(WINAPI*)(Obj, uint32_t, uint32_t);

// Method table slots (IUnknown 0-2, then the interface's methods in order).
constexpr size_t kRelease = 2;
constexpr size_t kInitialize = 3;
constexpr size_t kGetBufferSize = 4;
constexpr size_t kGetCurrentPadding = 6;
constexpr size_t kGetMixFormat = 8;
constexpr size_t kGetDevicePeriod = 9;
constexpr size_t kStart = 10;
constexpr size_t kStop = 11;
constexpr size_t kGetService = 14;
constexpr size_t kGetBuffer = 3;
constexpr size_t kReleaseBuffer = 4;

enum Hook : size_t { hRelease, hInitialize, hPadding, hStart, hStop, hService, hGetBuffer, hReleaseBuffer, kHooks };

// The originals of the entries pointed at ours, by Hook.
std::array<std::atomic<uintptr_t>, kHooks> g_original{};

template <class F>
F original(Hook h) {
    return reinterpret_cast<F>(g_original[h].load(std::memory_order_relaxed));
}

uintptr_t method(Obj obj, size_t slot) {
    // A live COM object: its first word is its method table.
    return (*static_cast<uintptr_t* const*>(obj))[slot];
}

template <class F>
F method_as(Obj obj, size_t slot) {
    return reinterpret_cast<F>(method(obj, slot));
}

// ---- what is seen ----

// Padding frames the title last read itself.
std::atomic<uint64_t> g_title_pad_frames{0};
// The watched client (quick compare; the record is under g_watched).
std::atomic<uintptr_t> g_watched_ptr{0};
// Hooks installed.
std::atomic<bool> g_installed{false};
std::atomic<uint64_t> g_calls{0};

struct Client {
    uintptr_t ptr = 0;
    uint32_t rate = 0;
    uint32_t block_align = 0;
    uint64_t asked_us = 0;
    uint64_t given_us = 0;
    uint32_t flags = 0;
    bool shared = false;
};

// Clients initialized (by host address), and the watched one.
std::mutex g_clients_lock;
std::vector<Client> g_clients;
std::mutex g_watched_lock;
std::optional<Client> g_watched;

uint64_t frames_to_us(uint64_t frames, uint32_t rate) { return rate == 0 ? 0 : frames * 1'000'000 / rate; }

void forget_client(uintptr_t ptr) {
    std::lock_guard g(g_clients_lock);
    std::erase_if(g_clients, [&](const Client& c) { return c.ptr == ptr; });
}

std::string ms_from(double hundred_ns) { return fixed(hundred_ns / 1e4, 1); }

// ---- hooks ----

ULONG WINAPI h_release(Obj self) {
    const auto f = original<ReleaseFn>(hRelease);
    if (uintptr_t(self) != g_watched_ptr.load(std::memory_order_relaxed)) {
        const ULONG left = f(self);
        if (left == 0) forget_client(uintptr_t(self));
        return left;
    }
    // The watched one: not freed while the decoder polls it.
    std::lock_guard watched(g_watched_lock);
    const ULONG left = f(self);
    if (left == 0) {
        g_watched.reset();
        g_watched_ptr.store(0, std::memory_order_relaxed);
        started.store(false, std::memory_order_relaxed);
        forget_client(uintptr_t(self));
    }
    return left;
}

HRESULT WINAPI h_initialize(Obj self, uint32_t mode, uint32_t flags, int64_t duration, int64_t period,
                            const void* format, const GUID* session) {
    const auto f = original<InitFn>(hInitialize);
    const int64_t raise_to = int64_t(tuning().device_ms) * 10'000;
    const bool shared = mode == 0;
    const int64_t asked = shared && raise_to > duration ? raise_to : duration;
    HRESULT hr = f(self, mode, flags, asked, period, format, session);
    bool refused = false;
    if (hr < 0 && asked != duration) {
        hr = f(self, mode, flags, duration, period, format, session);
        refused = true;
    }
    if (hr < 0) {
        log(Level::Info, kTarget,
            "audio device: the title's Initialize failed hr=" + hex(uint32_t(hr)) + " mode=" + std::to_string(mode));
        return hr;
    }
    uint32_t rate = 0, block_align = 0;
    uint16_t channels = 0;
    if (format) {
        // A WAVEFORMATEX: channels at 2, rate at 4, block align at 12.
        const auto* b = static_cast<const uint8_t*>(format);
        uint16_t align16 = 0;
        std::memcpy(&rate, b + 4, 4);
        std::memcpy(&align16, b + 12, 2);
        std::memcpy(&channels, b + 2, 2);
        block_align = align16;
    }
    uint32_t frames = 0;
    int64_t default_period = 0, min_period = 0;
    // Unhooked methods of the now initialized client.
    method_as<U32OutFn>(self, kGetBufferSize)(self, &frames);
    method_as<PeriodFn>(self, kGetDevicePeriod)(self, &default_period, &min_period);
    const uint64_t given_us = frames_to_us(frames, rate);
    const Client client{uintptr_t(self), rate, block_align, uint64_t(std::max<int64_t>(duration, 0) / 10),
                        given_us, flags, shared};
    {
        std::lock_guard g(g_clients_lock);
        std::erase_if(g_clients, [&](const Client& c) { return c.ptr == uintptr_t(self); });
        if (g_clients.size() < 32) g_clients.push_back(client);
    }
    static std::atomic<uint32_t> said{0};
    if (said.fetch_add(1, std::memory_order_relaxed) < 8) {
        std::string how;
        if (asked == duration)
            how = "as asked";
        else if (!refused)
            how = "asked " + ms_from(double(asked)) + " ms instead (VICIOUS_AUDIO_DEVICE_MS)";
        else
            how = "the longer buffer (VICIOUS_AUDIO_DEVICE_MS) was refused: as asked";
        log(Level::Info, kTarget,
            std::string("audio device: a client initialized: ") + (shared ? "shared" : "exclusive") + " mode, flags " +
                hex(flags) + ", the title asked a buffer of " + ms_from(double(duration)) + " ms (period " +
                ms_from(double(period)) + " ms), " + how + " (" + std::to_string(rate) + " Hz, " +
                std::to_string(channels) + " channels, " + std::to_string(block_align) +
                " bytes a frame); buffer given " + fixed(double(given_us) / 1e3, 1) + " ms; device period " +
                ms_from(double(default_period)) + " ms (least " + ms_from(double(min_period)) + " ms)");
    }
    uint64_t zero = 0;
    period_us.compare_exchange_strong(zero, uint64_t(std::max<int64_t>(default_period, 0) / 10),
                                      std::memory_order_relaxed);
    return hr;
}

HRESULT WINAPI h_padding(Obj self, uint32_t* out) {
    const HRESULT hr = original<U32OutFn>(hPadding)(self, out);
    if (hr >= 0 && out && uintptr_t(self) == g_watched_ptr.load(std::memory_order_relaxed)) {
        g_title_pad_frames.store(*out, std::memory_order_relaxed);
        g_calls.fetch_add(1, std::memory_order_relaxed);
    }
    return hr;
}

HRESULT WINAPI h_start(Obj self) {
    const HRESULT hr = original<PlainFn>(hStart)(self);
    if (hr >= 0 && uintptr_t(self) == g_watched_ptr.load(std::memory_order_relaxed)) {
        started_at_us.store(now_us(), std::memory_order_relaxed);
        started.store(true, std::memory_order_relaxed);
    }
    return hr;
}

HRESULT WINAPI h_stop(Obj self) {
    const HRESULT hr = original<PlainFn>(hStop)(self);
    if (uintptr_t(self) == g_watched_ptr.load(std::memory_order_relaxed)) started.store(false, std::memory_order_relaxed);
    return hr;
}

HRESULT WINAPI h_service(Obj self, const GUID* iid, Obj* out) {
    const HRESULT hr = original<ServiceFn>(hService)(self, iid, out);
    if (hr >= 0 && iid && same_guid(*iid, kIidRenderClient)) {
        Client client;
        client.ptr = uintptr_t(self);
        {
            std::lock_guard g(g_clients_lock);
            for (const Client& c : g_clients)
                if (c.ptr == uintptr_t(self)) {
                    client = c;
                    break;
                }
        }
        {
            std::lock_guard g(g_watched_lock);
            g_watched = client;
        }
        g_watched_ptr.store(uintptr_t(self), std::memory_order_relaxed);
        buffer_us.store(client.given_us, std::memory_order_relaxed);
        started.store(false, std::memory_order_relaxed);
        static std::atomic<uint32_t> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 8)
            log(Level::Info, kTarget,
                "audio device: the title took a render service from a client: that stream is the one watched rate=" +
                    std::to_string(client.rate) + " buffer_ms=" + fixed(double(client.given_us) / 1e3, 1));
    }
    return hr;
}

uint32_t watched_rate() {
    std::lock_guard g(g_watched_lock);
    return g_watched ? g_watched->rate : 0;
}

HRESULT WINAPI h_get_buffer(Obj self, uint32_t frames, uint8_t** out) {
    const HRESULT hr = original<GetBufferFn>(hGetBuffer)(self, frames, out);
    feed_tid.store(GetCurrentThreadId(), std::memory_order_relaxed);
    gaps::title_calls.fetch_add(1, std::memory_order_relaxed);
    if (hr >= 0 && out && frames > 0 && resident::mode() != resident::Mode::Off) {
        resident::this_thread_stack();
        uint32_t align = 8;
        {
            std::lock_guard g(g_watched_lock);
            if (g_watched) align = std::max<uint32_t>(g_watched->block_align, 1);
        }
        const uintptr_t at = uintptr_t(*out);
        if (at != 0) resident::region(resident::kStaging, at, size_t(frames) * align);
    }
    return hr;
}

HRESULT WINAPI h_release_buffer(Obj self, uint32_t frames, uint32_t flags) {
    const HRESULT hr = original<ReleaseBufferFn>(hReleaseBuffer)(self, frames, flags);
    if (hr >= 0) {
        const uint32_t rate = watched_rate();
        const uint64_t queued = g_title_pad_frames.load(std::memory_order_relaxed) + frames;
        pad_at_write_us.store(frames_to_us(queued, rate), std::memory_order_relaxed);
        feed_last_us.store(now_us(), std::memory_order_relaxed);
    }
    return hr;
}

// ---- install ----

// Points table[slot] at ours, keeping the original under hook.
bool patch(uintptr_t* table, size_t slot, uintptr_t ours, Hook hook) {
    // A method table entry of a class in a pinned module; made writable for
    // the one word, then put back.
    uintptr_t* entry = table + slot;
    DWORD old = 0;
    if (!VirtualProtect(entry, sizeof(uintptr_t), PAGE_READWRITE, &old)) return false;
    g_original[hook].store(*static_cast<volatile uintptr_t*>(entry), std::memory_order_relaxed);
    *static_cast<volatile uintptr_t*>(entry) = ours;
    DWORD back = 0;
    VirtualProtect(entry, sizeof(uintptr_t), old, &back);
    return true;
}

// Keeps the module holding address loaded for the rest of the run.
bool pin(uintptr_t address) {
    HMODULE module = nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                              reinterpret_cast<LPCWSTR>(address), &module) != 0;
}

uintptr_t ole(const char* name) {
    const HMODULE module = LoadLibraryExW(L"ole32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return 0;
    return reinterpret_cast<uintptr_t>(GetProcAddress(module, name));
}

std::optional<std::string> probe() {
    using CoInit = HRESULT(WINAPI*)(const void*, uint32_t);
    using CoCreate = HRESULT(WINAPI*)(const GUID*, Obj, uint32_t, const GUID*, Obj*);
    using CoFree = void(WINAPI*)(const void*);
    using CoUninit = void(WINAPI*)();
    constexpr uint32_t kClsctxAll = 0x17;
    const uintptr_t init_at = ole("CoInitializeEx"), create_at = ole("CoCreateInstance"),
                    free_at = ole("CoTaskMemFree"), uninit_at = ole("CoUninitialize");
    if (!init_at || !create_at || !free_at || !uninit_at) return "ole32's COM entry points not found";
    const auto init = reinterpret_cast<CoInit>(init_at);
    const auto create = reinterpret_cast<CoCreate>(create_at);
    const auto free_mem = reinterpret_cast<CoFree>(free_at);
    const auto uninit = reinterpret_cast<CoUninit>(uninit_at);
    // Every object made here is released here (through the original methods:
    // nothing is pointed at ours until they are all released).
    const HRESULT com = init(nullptr, 0);
    const auto release = [](Obj o) {
        if (o) method_as<ReleaseFn>(o, kRelease)(o);
    };
    Obj enumerator = nullptr, dev = nullptr, client = nullptr, render = nullptr;
    void* format = nullptr;
    uintptr_t* client_table = nullptr;
    uintptr_t* render_table = nullptr;
    const std::optional<std::string> made = [&]() -> std::optional<std::string> {
        HRESULT hr = create(&kClsidDeviceEnumerator, nullptr, kClsctxAll, &kIidDeviceEnumerator, &enumerator);
        if (hr < 0) return "no device enumerator (" + hex(uint32_t(hr)) + ")";
        hr = method_as<GetDefaultFn>(enumerator, 4)(enumerator, 0, 0, &dev);
        if (hr < 0) return "no default render device (" + hex(uint32_t(hr)) + ")";
        hr = method_as<ActivateFn>(dev, 3)(dev, &kIidAudioClient, kClsctxAll, nullptr, &client);
        if (hr < 0) return "no audio client (" + hex(uint32_t(hr)) + ")";
        hr = method_as<MixFormatFn>(client, kGetMixFormat)(client, &format);
        if (hr < 0 || !format) return "no mix format (" + hex(uint32_t(hr)) + ")";
        hr = method_as<InitFn>(client, kInitialize)(client, 0, 0, 1'000'000, 0, format, nullptr);
        if (hr < 0) return "the probe client did not initialize (" + hex(uint32_t(hr)) + ")";
        hr = method_as<ServiceFn>(client, kGetService)(client, &kIidRenderClient, &render);
        if (hr < 0) return "no render client (" + hex(uint32_t(hr)) + ")";
        client_table = *static_cast<uintptr_t**>(client);
        render_table = *static_cast<uintptr_t**>(render);
        if (client_table == render_table) return "the two classes share one method table";
        return std::nullopt;
    }();
    release(render);
    release(client);
    release(dev);
    release(enumerator);
    if (format) free_mem(format);
    if (com >= 0) uninit();
    if (made) return made;
    if (!pin(uintptr_t(client_table)) || !pin(uintptr_t(render_table)))
        return "the module holding the method tables could not be pinned";
    struct Entry {
        uintptr_t* table;
        size_t slot;
        uintptr_t ours;
        Hook hook;
    };
    const Entry hooks[] = {
        {client_table, kRelease, reinterpret_cast<uintptr_t>(&h_release), hRelease},
        {client_table, kInitialize, reinterpret_cast<uintptr_t>(&h_initialize), hInitialize},
        {client_table, kGetCurrentPadding, reinterpret_cast<uintptr_t>(&h_padding), hPadding},
        {client_table, kStart, reinterpret_cast<uintptr_t>(&h_start), hStart},
        {client_table, kStop, reinterpret_cast<uintptr_t>(&h_stop), hStop},
        {client_table, kGetService, reinterpret_cast<uintptr_t>(&h_service), hService},
        {render_table, kGetBuffer, reinterpret_cast<uintptr_t>(&h_get_buffer), hGetBuffer},
        {render_table, kReleaseBuffer, reinterpret_cast<uintptr_t>(&h_release_buffer), hReleaseBuffer},
    };
    for (const Entry& e : hooks)
        if (!patch(e.table, e.slot, e.ours, e.hook))
            return "method table entry " + std::to_string(e.slot) +
                   " could not be made writable (the ones before are in place)";
    g_installed.store(true, std::memory_order_relaxed);
    return std::nullopt;
}

DWORD WINAPI install_thread(void*) {
    SetThreadDescription(GetCurrentThread(), L"vicious audio device hooks");
    if (const auto why = probe())
        log(Level::Warn, kTarget, "audio device: not watched: " + *why);
    else
        log(Level::Info, kTarget,
            "audio device: the title's WASAPI calls are watched (Initialize, GetCurrentPadding, Start, Stop, "
            "GetService, GetBuffer, ReleaseBuffer, Release)");
    return 0;
}

}  // namespace

// Starts the install on a thread of ours (its own COM apartment); once.
void install() {
    static std::once_flag once;
    std::call_once(once, [] {
        const HANDLE thread = CreateThread(nullptr, 0, install_thread, nullptr, 0, nullptr);
        if (!thread) {
            log(Level::Warn, kTarget, "audio device: not watched: no thread e=" + os_error_text(GetLastError()));
            return;
        }
        CloseHandle(thread);
    });
}

bool poll_padding_us(uint64_t* us) {
    if (!started.load(std::memory_order_relaxed)) return false;
    std::lock_guard g(g_watched_lock);
    if (!g_watched) return false;
    const Client c = *g_watched;
    const auto f = original<U32OutFn>(hPadding);
    if (c.ptr == 0 || !f) return false;
    uint32_t frames = 0;
    // The original method; the client lives while it is watched (its last
    // Release takes this lock first).
    const HRESULT hr = f(reinterpret_cast<Obj>(c.ptr), &frames);
    if (hr < 0) return false;
    *us = frames_to_us(frames, c.rate);
    return true;
}

std::string summary_text() {
    if (!g_installed.load(std::memory_order_relaxed)) return "device: not watched (the hooks are not in place)";
    std::lock_guard g(g_watched_lock);
    if (!g_watched)
        return "device: no render stream seen yet (" + std::to_string(g_calls.load(std::memory_order_relaxed)) +
               " calls)";
    const Client& c = *g_watched;
    return std::string("device: ") + (c.shared ? "shared" : "exclusive") + " mode (flags " + hex(c.flags) +
           "), asked " + fixed(double(c.asked_us) / 1e3, 1) + " ms, buffer " +
           fixed(double(buffer_us.load(std::memory_order_relaxed)) / 1e3, 1) + " ms, period " +
           fixed(double(period_us.load(std::memory_order_relaxed)) / 1e3, 1) + " ms, " + std::to_string(c.rate) +
           " Hz, started " + (started.load(std::memory_order_relaxed) ? "true" : "false") + ", feeder " +
           hex(feed_tid.load(std::memory_order_relaxed));
}

}  // namespace vicious::hle::audio::device
