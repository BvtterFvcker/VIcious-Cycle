// Diagnostics: the pictures shown, watched for flicker, black frames and holes.
//
// VICIOUS_PICTURE_WATCH=1 (off): every picture the player sees is copied back
// and read on a thread of its own as 160 x 90 fields of mean colour. Four
// pictures one after another are compared:
// - a field that is brighter, darker or of another colour in one picture, or
//   in two, while the pictures before and after agree: a flicker;
// - a picture all black, or all of one colour;
// - a field wholly black amid light ones, as a value that is no number shows
//   itself: a hole.
// A line says which frame, how many fields, the box round them in percent of
// the picture and the worst field's colours. Where the camera moves fast the
// pictures before and after do not agree, and nothing is said. A blinking lamp
// counts too. With 2 the capture key's dump of the next frame is asked for at
// a find, at most once a minute: it names each target's share of values that
// are no numbers, before and after the upscaler.
//
// It costs a copy of the picture a frame: not for figures of speed.
#include "gpu/diag/picturewatch.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <format>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "bridge/gpuhost.h"
#include "bridge/hle.h"
#include "gpu/common.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::diag {

using resource::Com;

namespace {

constexpr std::string_view TARGET = "vicious_gpu::picturewatch";
constexpr uint32_t ACROSS = 160, DOWN = 90, FIELDS = ACROSS * DOWN;
// Of full brightness: what counts as another colour, and as the same.
constexpr float OTHER = 0.075f, SAME = 0.02f;
constexpr uint32_t LEAST = 6;       // fields
constexpr size_t MOST_WAITING = 6;  // pictures

using Field = std::array<float, 3>;
struct Picture {
    uint64_t frame = 0;
    std::vector<Field> fields;
    std::vector<bool> black;  // every pixel of the field 0
};
struct Waiting {
    Com<ID3D12Resource> buffer;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    uint64_t flown = 0, frame = 0;
};

std::mutex g_lock;
std::condition_variable g_more;
std::deque<Waiting> g_waiting;
uint64_t g_left_out = 0;

int32_t level() {
    static const int32_t v = [] {
        const std::string t = env("VICIOUS_PICTURE_WATCH");
        return t == "1" ? 1 : t == "2" ? 2 : 0;
    }();
    return v;
}

// The three colours of a pixel, 0 to 1 as they are stored; false: a format not known here.
bool pixel(DXGI_FORMAT f, uint32_t p, Field& out) {
    switch (f) {
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: out = {float(p & 255) / 255, float(p >> 8 & 255) / 255, float(p >> 16 & 255) / 255}; return true;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: out = {float(p >> 16 & 255) / 255, float(p >> 8 & 255) / 255, float(p & 255) / 255}; return true;
        case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        case DXGI_FORMAT_R10G10B10A2_UNORM: out = {float(p & 1023) / 1023, float(p >> 10 & 1023) / 1023, float(p >> 20 & 1023) / 1023}; return true;
        default: return false;
    }
}

bool read(const Waiting& w, Picture& out) {
    const D3D12_SUBRESOURCE_FOOTPRINT& of = w.footprint.Footprint;
    Field one;
    if (of.Width < ACROSS || of.Height < DOWN || !pixel(of.Format, 0, one)) return false;
    void* bytes = nullptr;
    if (FAILED(w.buffer->Map(0, nullptr, &bytes)) || !bytes) return false;
    out = {w.frame, std::vector<Field>(FIELDS), std::vector<bool>(FIELDS)};
    std::vector<uint32_t> row(of.Width);
    for (uint32_t y = 0; y < DOWN; ++y) {
        const uint32_t from = y * of.Height / DOWN, to = (y + 1) * of.Height / DOWN;
        std::array<Field, ACROSS> sum{};
        std::array<uint32_t, ACROSS> n{}, dark{};
        for (uint32_t line = from; line < to; ++line) {
            std::memcpy(row.data(), static_cast<const uint8_t*>(bytes) + w.footprint.Offset + size_t(line) * of.RowPitch, row.size() * 4);
            for (uint32_t x = 0; x < ACROSS; ++x)
                for (uint32_t p = x * of.Width / ACROSS; p < (x + 1) * of.Width / ACROSS; ++p) {
                    pixel(of.Format, row[p], one);
                    for (size_t c = 0; c < 3; ++c) sum[x][c] += one[c];
                    dark[x] += one[0] + one[1] + one[2] == 0.0f;
                    ++n[x];
                }
        }
        for (uint32_t x = 0; x < ACROSS; ++x) {
            for (size_t c = 0; c < 3; ++c) out.fields[y * ACROSS + x][c] = sum[x][c] / float(n[x]);
            out.black[y * ACROSS + x] = dark[x] == n[x];
        }
    }
    const D3D12_RANGE none{0, 0};
    w.buffer->Unmap(0, &none);
    return true;
}

float apart(const Field& a, const Field& b) { return (std::max)({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])}); }
float mean(const Field& a) { return (a[0] + a[1] + a[2]) / 3; }

struct Find {
    uint32_t fields = 0, left = ACROSS, top = DOWN, right = 0, bottom = 0, worst = 0;
    float most = 0.0f;
    void add(uint32_t i, float by) {
        const uint32_t x = i % ACROSS, y = i / ACROSS;
        ++fields;
        left = (std::min)(left, x), right = (std::max)(right, x + 1), top = (std::min)(top, y), bottom = (std::max)(bottom, y + 1);
        if (by > most) most = by, worst = i;
    }
    std::string box() const {
        return std::format("{} of {} fields, {}% to {}% across and {}% to {}% down", fields, FIELDS, left * 100 / ACROSS, right * 100 / ACROSS,
                           top * 100 / DOWN, bottom * 100 / DOWN);
    }
};
std::string colour(const Field& f) { return std::format("{:.2f} {:.2f} {:.2f}", f[0], f[1], f[2]); }

enum Kind : size_t { ONE, TWO, BLACK, FLAT, HOLE, KINDS };
constexpr std::string_view NAMES[KINDS] = {"one-frame flicker", "two-frame flicker", "a black picture", "a picture of one colour", "black holes"};
std::array<uint64_t, KINDS> g_found{};

// Each kind's first 16 finds, then at every doubling.
void say(Kind kind, uint64_t frame, const std::string& text) {
    const uint64_t n = ++g_found[kind];
    if (n > 16 && (n & (n - 1)) != 0) return;
    logf(Level::Warn, TARGET, "picture watch: {} at frame {} (the {}th find): {}", NAMES[kind], frame, n, text);
    static std::chrono::steady_clock::time_point last{};
    const auto now = std::chrono::steady_clock::now();
    if (level() == 2 && (last == decltype(last){} || now - last > std::chrono::minutes(1))) {
        last = now;
        vicious_gpu_capture_key();
    }
}

void look(const std::deque<Picture>& p) {
    const Picture& now = p.back();
    float sum = 0.0f, low = 1.0f, high = 0.0f;
    for (const Field& f : now.fields) {
        const float m = mean(f);
        sum += m, low = (std::min)(low, m), high = (std::max)(high, m);
    }
    sum /= float(FIELDS);
    // (Fades and loading screens are black for longer: only the first of a row counts, after a picture with light in it.)
    static bool plain = true;
    const bool black = high < 0.005f, flat = high - low < 0.003f;
    if ((black || flat) && !plain) say(black ? BLACK : FLAT, now.frame, std::format("brightness {:.3f}", sum));
    plain = black || flat;

    Find holes;
    for (uint32_t y = 1; y + 1 < DOWN; ++y)
        for (uint32_t x = 1; x + 1 < ACROSS; ++x) {
            const uint32_t i = y * ACROSS + x;
            if (!now.black[i]) continue;
            const float around = (std::min)({mean(now.fields[i - 2 * (x > 1) - (x <= 1)]), mean(now.fields[i + (x + 2 < ACROSS ? 2 : 1)]),
                                             mean(now.fields[i - ACROSS * (y > 1 ? 2 : 1)]), mean(now.fields[i + ACROSS * (y + 2 < DOWN ? 2 : 1)])});
            if (around > 0.15f) holes.add(i, around);
        }
    if (holes.fields) say(HOLE, now.frame, holes.box());

    const auto row = [&](size_t n) {
        for (size_t i = p.size() - n + 1; i < p.size(); ++i)
            if (p[i].frame != p[i - 1].frame + 1) return false;
        return true;
    };
    const size_t n = p.size();
    if (n >= 3 && row(3)) {
        const Picture &a = p[n - 3], &b = p[n - 2];
        Find f;
        for (uint32_t i = 0; i < FIELDS; ++i)
            if (apart(a.fields[i], now.fields[i]) < SAME)
                if (const float by = (std::min)(apart(a.fields[i], b.fields[i]), apart(b.fields[i], now.fields[i])); by > OTHER) f.add(i, by);
        if (f.fields >= LEAST) say(ONE, b.frame, f.box() + std::format("; the worst goes {} to {} and back", colour(a.fields[f.worst]), colour(b.fields[f.worst])));
    }
    if (n >= 4 && row(4)) {
        const Picture &a = p[n - 4], &b = p[n - 3], &c = p[n - 2];
        Find f;
        for (uint32_t i = 0; i < FIELDS; ++i)
            if (apart(a.fields[i], now.fields[i]) < SAME && apart(b.fields[i], c.fields[i]) < 2 * SAME)
                if (const float by = (std::min)({apart(a.fields[i], b.fields[i]), apart(a.fields[i], c.fields[i]), apart(now.fields[i], c.fields[i])}); by > OTHER)
                    f.add(i, by);
        if (f.fields >= LEAST) say(TWO, b.frame, f.box() + std::format("; the worst goes {} to {} and back", colour(a.fields[f.worst]), colour(b.fields[f.worst])));
    }
}

void watch() {
    SetThreadDescription(GetCurrentThread(), L"vicious picture watch");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    std::deque<Picture> seen;
    uint64_t looked = 0;
    for (;;) {
        Waiting w;
        uint64_t left_out = 0;
        {
            std::unique_lock held(g_lock);
            g_more.wait(held, [] { return !g_waiting.empty(); });
            w = std::move(g_waiting.front());
            g_waiting.pop_front();
            left_out = g_left_out;
        }
        // Until the card has run the copy (0: a present that was waited for).
        int waited = 0;
        while (vicious_gpu_hostdev_has_run(w.flown) == 0 && ++waited <= 2500) Sleep(2);
        if (waited > 2500) continue;
        Picture p;
        if (!read(w, p)) {
            static std::atomic<bool> said{false};
            if (!said.exchange(true))
                logf(Level::Warn, TARGET, "picture watch: a picture of {}x{} in format {} cannot be read here", w.footprint.Footprint.Width,
                     w.footprint.Footprint.Height, int(w.footprint.Footprint.Format));
            continue;
        }
        seen.push_back(std::move(p));
        if (seen.size() > 4) seen.pop_front();
        look(seen);
        if (++looked % 1800 == 0) {
            std::string found;
            for (size_t k = 0; k < KINDS; ++k) found += std::format("{}{} {}", k ? ", " : "", NAMES[k], g_found[k]);
            logf(Level::Info, TARGET, "picture watch: {} pictures looked at, {} left out; finds: {}", looked, left_out, found);
        }
    }
}

}  // namespace

bool picture_watch_on() { return level() != 0; }

void picture_watch_take(ID3D12Resource* buffer, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint, uint64_t flown, uint64_t frame) {
    static std::once_flag once;
    std::call_once(once, [] { std::thread(watch).detach(); });
    if (!buffer) return;
    {
        const std::lock_guard held(g_lock);
        if (g_waiting.size() >= MOST_WAITING) {
            ++g_left_out;
            return;
        }
        buffer->AddRef();
        g_waiting.push_back({Com<ID3D12Resource>(buffer), footprint, flown, frame});
    }
    g_more.notify_one();
}

}  // namespace vicious::gpu::diag

#endif  // VICIOUS_DIAGNOSTICS
