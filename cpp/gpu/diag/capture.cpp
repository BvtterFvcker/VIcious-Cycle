// Presented frames written to PNG files, to see what reaches the screen, in
// builds with diagnostics only (a build without them writes no capture,
// whatever its switches): with `VICIOUS_CAPTURE=<folder>`, the frame asked
// for on demand (the capture key, F7; or a file named `now` in the folder)
// and the frames `VICIOUS_CAPTURE_FRAMES` lists are saved as
// `frame-<n>.png`, at half size (full with `VICIOUS_CAPTURE_FULL=1`), with
// their target dumps, operations, cells
// and bytes (`VICIOUS_DUMP_TARGETS` for the listed frames' targets).
//
// The pictures are compressed and written by a thread of their own, through
// the Windows Imaging Component's PNG encoder (on the submitting thread
// that was 18% of its time with every 8th frame saved: a run's profile).
#include "gpu/diag/capture.h"

#include <windows.h>
#include <wincodec.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "bridge/gpu.h"
#include "gpu/commands/barriers.h"
#include "gpu/commands/commands.h"
#include "gpu/common.h"
#include "gpu/host/host.h"
#include "gpu/memory/shared.h"
#include "gpu/queue/queue.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::diag {

namespace {

using resource::Com;
namespace fs = std::filesystem;

constexpr std::string_view TARGET = "vicious_gpu::capture";

uint64_t presented() { return queue::presented(); }

const std::optional<fs::path>& folder_path() {
    static const std::optional<fs::path> f = []() -> std::optional<fs::path> {
#ifdef VICIOUS_DIAGNOSTICS
        if (!env_set("VICIOUS_CAPTURE")) return std::nullopt;
        return fs::path(env("VICIOUS_CAPTURE"));
#else
        return std::nullopt;
#endif
    }();
    return f;
}

uint64_t parse_u64(std::string_view s, bool* ok = nullptr) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
        s.remove_suffix(1);
    uint64_t v = 0;
    bool good = !s.empty();
    for (char c : s) {
        if (c < '0' || c > '9') {
            good = false;
            break;
        }
        v = v * 10 + uint64_t(c - '0');
    }
    if (ok) *ok = good;
    return good ? v : 0;
}

// The frame asked for on demand (`listed`), UINT64_MAX for none.
std::atomic<uint64_t> NOW{UINT64_MAX};
// A picture asked for by name (vicious_gpu_capture_picture): its frame, and
// the name it is saved as.
std::atomic<uint64_t> PICTURE_AT{UINT64_MAX};
std::mutex PICTURE_LOCK;
std::string& PICTURE_NAME = *new std::string();
// The first frame that ran 500 draws or more (`VICIOUS_CAPTURE_WORLD`).
std::atomic<uint64_t> WORLD{UINT64_MAX};

bool world_on() {
    static const bool on = env_wanted("VICIOUS_CAPTURE_WORLD");
    return on;
}

// Whether `frame` is one asked for on demand: the frame of NOW and, with
// `VICIOUS_CAPTURE_FRAMES=<n>`, the `n - 1` after it. For an event no key
// press can be timed to (the first frames after a screen closes): the key
// is pressed ahead of it and the event falls inside the run of frames.
bool on_demand(uint64_t frame) {
    static const uint64_t frames = [] {
        bool ok = false;
        const uint64_t n = parse_u64(env("VICIOUS_CAPTURE_FRAMES"), &ok);
        return ok && n != 0 ? n : 1;
    }();
    const uint64_t now = NOW.load(std::memory_order_relaxed);
    return now != UINT64_MAX && frame >= now && frame - now < frames;
}

#ifdef VICIOUS_DIAGNOSTICS
// The capture that what is recorded now belongs to, `window` being the
// frame the next present shows: that frame if it is captured (`listed`),
// or the one after it when that one was asked for on demand (the key: its
// capture begins a present early).
std::optional<uint64_t> recorded(uint64_t window) {
    if (capture_listed(window)) return window;
    if (NOW.load(std::memory_order_relaxed) == window + 1) return window + 1;
    return std::nullopt;
}

// The last lines of `op` before the world.
std::mutex RING_LOCK;
std::deque<std::string>& RING = *new std::deque<std::string>();
constexpr size_t RING_LINES = 6000;

// The number of the last line this thread added with `op`.
thread_local uint64_t t_last_op = 0;
#endif

// ---- PNG, written by the Windows Imaging Component ----

void write_png(const fs::path& path, uint32_t w, uint32_t h, const std::vector<uint8_t>& bgr) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HRESULT hr = S_OK;
    {
        Com<IWICImagingFactory> factory;
        Com<IWICStream> stream;
        Com<IWICBitmapEncoder> encoder;
        Com<IWICBitmapFrameEncode> frame;
        hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.put()));
        if (SUCCEEDED(hr)) hr = factory->CreateStream(stream.put());
        if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(path.wstring().c_str(), GENERIC_WRITE);
        if (SUCCEEDED(hr)) hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put());
        if (SUCCEEDED(hr)) hr = encoder->Initialize(stream.get(), WICBitmapEncoderNoCache);
        if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(frame.put(), nullptr);
        if (SUCCEEDED(hr)) hr = frame->Initialize(nullptr);
        if (SUCCEEDED(hr)) hr = frame->SetSize(w, h);
        WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
        if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&format);
        if (SUCCEEDED(hr) && format != GUID_WICPixelFormat24bppBGR) hr = E_FAIL;
        if (SUCCEEDED(hr))
            hr = frame->WritePixels(h, w * 3, UINT(bgr.size()), const_cast<BYTE*>(bgr.data()));
        if (SUCCEEDED(hr)) hr = frame->Commit();
        if (SUCCEEDED(hr)) hr = encoder->Commit();
    }
    if (SUCCEEDED(co)) CoUninitialize();
    if (SUCCEEDED(hr))
        logf(Level::Trace, TARGET, "capture: picture saved path={}", path.string());
    else
        logf(Level::Warn, TARGET, "capture: picture not saved error={:#x} path={}", uint32_t(hr), path.string());
}

}  // namespace

// ---- the folder, the key and the frames captured ----

const std::filesystem::path* capture_folder() {
    const auto& f = folder_path();
    return f ? &*f : nullptr;
}

void capture_key() {
    if (!capture_folder()) {
#ifdef VICIOUS_DIAGNOSTICS
        log(Level::Warn, TARGET,
            "capture key: no capture folder (VICIOUS_CAPTURE; CAPTURE=1 at the launch); nothing captured");
#else
        log(Level::Info, TARGET, "capture key: frames are captured in builds with diagnostics only");
#endif
        return;
    }
    const uint64_t frame = presented() + 3;
    NOW.store(frame, std::memory_order_relaxed);
    logf(Level::Debug, TARGET, "capture key: this frame is captured with its targets frame={}", frame);
}

bool capture_listed(uint64_t n) {
    static const std::vector<uint64_t> named = [] {
        std::vector<uint64_t> out;
        const std::string list = env("VICIOUS_CAPTURE_FRAMES");
        size_t at = 0;
        while (at <= list.size()) {
            const size_t comma = std::min(list.find(',', at), list.size());
            bool ok = false;
            const uint64_t v = parse_u64(std::string_view(list).substr(at, comma - at), &ok);
            if (ok) out.push_back(v);
            at = comma + 1;
        }
        return out;
    }();
    const bool in_list = std::find(named.begin(), named.end(), n) != named.end();
    // `VICIOUS_CAPTURE_WORLD`: also the 2nd and the 6th frame after the first
    // one that ran 500 draws or more (a title's first 3D frames: their
    // numbers depend on how long the menus were shown), and the 30th and
    // the 80th (the title opens with a cutscene made in the engine: later
    // shots of it, in case the first is dark by design). A file named `now`
    // in the capture folder: a frame is captured (and the file removed), as
    // at the capture key.
    static std::atomic<uint64_t> checked{UINT64_MAX};
    if (checked.exchange(n, std::memory_order_relaxed) != n) {
        if (const fs::path* f = capture_folder()) {
            std::error_code e;
            if (fs::remove(*f / "now", e)) NOW.store(n + 2, std::memory_order_relaxed);
        }
    }
    const bool asked = on_demand(n);
    const uint64_t first = WORLD.load(std::memory_order_relaxed);
    const uint64_t after = n - first;
    return in_list || asked || (first != UINT64_MAX && (after == 2 || after == 6 || after == 30 || after == 80));
}

void capture_frame_drew(uint64_t frame, uint64_t drawn) {
    static std::atomic<uint64_t> last{0};
    const uint64_t before = last.exchange(drawn, std::memory_order_relaxed);
    uint64_t none = UINT64_MAX;
    if (world_on() && drawn >= before + 500 &&
        WORLD.compare_exchange_strong(none, frame, std::memory_order_relaxed)) {
        logf(Level::Debug, TARGET,
             "capture: the first frame of 500 draws or more; frames {} and {} are captured frame={}", frame + 2,
             frame + 6, frame);
#ifdef VICIOUS_DIAGNOSTICS
        if (const fs::path* f = capture_folder()) {
            std::deque<std::string> lines;
            {
                std::lock_guard hold(RING_LOCK);
                lines.swap(RING);
            }
            std::ofstream out(*f / "before-world-ops.txt", std::ios::binary);
            for (size_t i = 0; i < lines.size(); ++i) out << lines[i] << (i + 1 < lines.size() ? "\n" : "");
        }
#endif
    }
}

bool capture_wanted(uint64_t n) {
    // Before the world, with `VICIOUS_CAPTURE_WORLD`: every 16th frame too
    // (small pictures of menus, loading screens and title cards).
    const uint64_t first = WORLD.load(std::memory_order_relaxed);
    const bool before_world = world_on() && n % 16 == 0 && first == UINT64_MAX;
    // In the world: every 8th frame's picture, a timeline of the opening
    // cutscene. `VICIOUS_CAPTURE_WORLD_EVERY=<n>`: every nth instead (a
    // fault that shows for a few frames).
    static const uint64_t every = [] {
        bool ok = false;
        const uint64_t v = parse_u64(env("VICIOUS_CAPTURE_WORLD_EVERY"), &ok);
        return ok && v != 0 ? v : 8;
    }();
    const bool in_world = world_on() && first != UINT64_MAX && n > first && (n - first) % every == 0;
    const bool named = n == PICTURE_AT.load(std::memory_order_relaxed);
    return capture_folder() && (capture_listed(n) || before_world || in_world || named);
}

// ---- pictures ----

void capture_save_as(const std::string& name, uint32_t width, uint32_t height, size_t pitch, bool bgra,
                     const uint8_t* rows) {
    const fs::path* f = capture_folder();
    if (!f || width == 0 || height == 0) return;
    // Every pixel with VICIOUS_CAPTURE_FULL=1, else every other pixel of every other row.
    static const uint32_t step = env("VICIOUS_CAPTURE_FULL") == "1" ? 1 : 2;
    const uint32_t w = std::max(width / step, 1u), h = std::max(height / step, 1u);
    // BGR (the encoder's order).
    std::vector<uint8_t> bgr;
    bgr.reserve(size_t(w) * 3 * h);
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* row = rows + size_t(std::min(step * y, height - 1)) * pitch;
        for (uint32_t x = 0; x < w; ++x) {
            const uint8_t* p = row + size_t(std::min(step * x, width - 1)) * 4;
            if (bgra)
                bgr.insert(bgr.end(), {p[0], p[1], p[2]});
            else
                bgr.insert(bgr.end(), {p[2], p[1], p[0]});
        }
    }
    fs::path path = *f / (name + ".png");
    try {
        std::thread([path = std::move(path), w, h, bgr = std::move(bgr)] { write_png(path, w, h, bgr); }).detach();
    } catch (const std::exception& e) {
        logf(Level::Warn, TARGET, "capture: picture not saved; no thread for it error={}", e.what());
    }
}

void capture_save(uint64_t n, uint32_t width, uint32_t height, size_t pitch, bool bgra, const uint8_t* rows) {
    if (n == PICTURE_AT.load(std::memory_order_relaxed)) {
        std::string name;
        {
            std::lock_guard hold(PICTURE_LOCK);
            name = PICTURE_NAME;
        }
        capture_save_as(name, width, height, pitch, bgra, rows);
        if (!capture_listed(n)) return;
    }
    capture_save_as(std::format("frame-{}", n), width, height, pitch, bgra, rows);
}

std::optional<std::pair<Com<ID3D12Resource>, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> capture_read_back_of(
    ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* texture, uint32_t sub) {
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 total = 0;
    const D3D12_RESOURCE_DESC desc = texture->GetDesc();
    device->GetCopyableFootprints(&desc, sub, 1, 0, &footprint, nullptr, nullptr, &total);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC b{};
    b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    b.Width = total;
    b.Height = 1;
    b.DepthOrArraySize = 1;
    b.MipLevels = 1;
    b.SampleDesc.Count = 1;
    b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Com<ID3D12Resource> buffer;
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                               IID_PPV_ARGS(buffer.put()))))
        return std::nullopt;
    memory::committed(memory::Pool::Diagnostics, heap, buffer.get());
    D3D12_TEXTURE_COPY_LOCATION to{};
    to.pResource = buffer.get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = footprint;
    D3D12_TEXTURE_COPY_LOCATION from{};
    from.pResource = texture;
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.SubresourceIndex = sub;
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    return std::pair{std::move(buffer), footprint};
}

void capture_save_read_back(uint64_t frame, ID3D12Resource* buffer, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint) {
    const D3D12_SUBRESOURCE_FOOTPRINT& f = footprint.Footprint;
    bool bgra = false;
    switch (f.Format) {
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: bgra = false; break;
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: bgra = true; break;
        default:
            logf(Level::Warn, TARGET, "capture: picture not saved; not 8-bit colour format={}", uint32_t(f.Format));
            return;
    }
    void* data = nullptr;
    // The copy finished (every submission is waited for); the mapping spans
    // the footprint's rows.
    if (FAILED(buffer->Map(0, nullptr, &data))) return;
    capture_save(frame, f.Width, f.Height, f.RowPitch, bgra, static_cast<const uint8_t*>(data));
    buffer->Unmap(0, nullptr);
}

#ifdef VICIOUS_DIAGNOSTICS

// ---- the operations of a captured frame ----

void capture_op(size_t list, const std::function<std::string()>& what) {
    const uint64_t window = presented() + 1;
    const std::optional<uint64_t> rec = recorded(window);
    const uint64_t frame = rec.value_or(window);
    if (!rec) {
        // Before the world: the last lines are kept, and written out when it
        // starts (`before-world-ops.txt`): what the title drew just before.
        if (world_on() && WORLD.load(std::memory_order_relaxed) == UINT64_MAX) {
            // At most 300 lines of a frame: the world's first frame alone
            // (thousands of operations, recorded before it is known to be
            // the world's) pushed everything before it out.
            static std::mutex in_frame_lock;
            static std::pair<uint64_t, uint32_t> in_frame{0, 0};
            {
                std::lock_guard hold(in_frame_lock);
                if (in_frame.first != frame) in_frame = {frame, 0};
                if (++in_frame.second > 300) return;
            }
            std::string line = std::format("frame {} list {:#x} {}", frame, list, what());
            std::lock_guard hold(RING_LOCK);
            if (RING.size() >= RING_LINES) RING.pop_front();
            RING.push_back(std::move(line));
        }
        return;
    }
    const fs::path* f = capture_folder();
    if (!f) return;
    // The newest frames' files, each with its count of lines. More than one
    // stays open: the title records on several threads, and one that took
    // its frame before a present adds its line after another has begun the
    // next frame's file.
    struct File {
        uint64_t frame;
        uint64_t lines;
        std::ofstream out;
    };
    static std::mutex files_lock;
    static std::vector<File>& files = *new std::vector<File>();
    constexpr size_t OPEN = 3;
    const std::string text = what();
    std::lock_guard hold(files_lock);
    auto it = std::find_if(files.begin(), files.end(), [&](const File& x) { return x.frame == frame; });
    if (it == files.end()) {
        // A frame older than every open one: its file is closed and is not
        // made anew.
        if (std::any_of(files.begin(), files.end(), [&](const File& x) { return x.frame > frame; })) return;
        std::ofstream made(*f / std::format("frame-{}-ops.txt", frame), std::ios::binary | std::ios::trunc);
        if (!made) return;
        if (files.size() == OPEN) files.erase(files.begin());
        files.push_back(File{frame, 0, std::move(made)});
        it = files.end() - 1;
    }
    ++it->lines;
    it->out << it->lines << " list " << std::format("{:#x}", list) << ' ' << text << '\n';
    it->out.flush();
    t_last_op = it->lines;
}

uint64_t capture_last_op() { return t_last_op; }
void capture_keep_op(uint64_t last) { t_last_op = last; }

// ---- target dumps ----

namespace {

// Title textures a dumped frame renders to or writes, in first-use order,
// saved at that frame's present as
// `frame-<n>-<i>-<resource>-<w>x<h>-f<format>.png`. The host copies are
// held: the title may release a target before the frame is presented.
std::mutex TARGETS_LOCK;
std::vector<std::pair<uintptr_t, resource::HostRef>>& TARGETS =
    *new std::vector<std::pair<uintptr_t, resource::HostRef>>();

// Whether the targets, cells and bytes of what is recorded now (`window`:
// the frame the next present shows) are dumped: a capture asked for on
// demand, or with `VICIOUS_DUMP_TARGETS` set every captured frame.
bool dumped(uint64_t window) {
    static const bool all = env_wanted("VICIOUS_DUMP_TARGETS");
    const std::optional<uint64_t> frame = recorded(window);
    return frame && capture_folder() && (on_demand(*frame) || all);
}

float half(uint16_t h) {
    const uint32_t sign = h >> 15;
    const int exp = (h >> 10) & 0x1f;
    const float man = float(h & 0x3ff);
    float v;
    if (exp == 0)
        v = man * std::ldexp(1.0f, -24);
    else if (exp == 31)
        v = man == 0.0f ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN();
    else
        v = (1.0f + man / 1024.0f) * std::ldexp(1.0f, exp - 15);
    return sign ? -v : v;
}

// A float packed in `bits` with a 5-bit exponent and `man` mantissa bits
// (the 11- and 10-bit floats of R11G11B10).
float small_float(uint32_t bits, uint32_t man) {
    const uint32_t exp = (bits >> man) & 0x1f;
    const float m = float(bits & ((1u << man) - 1));
    const float scale = float(1u << man);
    if (exp == 0) return m / scale * std::ldexp(1.0f, -14);
    if (exp == 31) return m == 0.0f ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN();
    return (1.0f + m / scale) * std::ldexp(1.0f, int(exp) - 15);
}

uint16_t u16_at(const uint8_t* b, size_t i) { return uint16_t(b[2 * i] | (b[2 * i + 1] << 8)); }
uint32_t u32_at(const uint8_t* b, size_t i) {
    uint32_t v;
    std::memcpy(&v, b + 4 * i, 4);
    return v;
}
float f32_of(uint32_t bits) { return std::bit_cast<float>(bits); }

// Rows of a host format as 8-bit RGBA: 8-bit colour as is, everything else
// as channel values scaled so the largest finite one is white (single
// channels: lowest black, highest white, as grey). Nothing for formats not
// handled.
std::optional<std::vector<uint8_t>> to_rgba(uint32_t format, size_t w, size_t h, size_t pitch, const uint8_t* rows) {
    std::vector<uint8_t> out;
    out.reserve(w * h * 4);
    auto px = [&](size_t x, size_t y, size_t n) { return rows + y * pitch + x * n; };
    if (format >= 27 && format <= 32) {
        for (size_t y = 0; y < h; ++y)
            for (size_t x = 0; x < w; ++x) {
                const uint8_t* p = px(x, y, 4);
                out.insert(out.end(), {p[0], p[1], p[2], 255});
            }
        return out;
    }
    // B8G8R8A8 and B8G8R8X8 (89 is R10G10B10_XR_BIAS_A2, below).
    if (format == 87 || format == 88 || (format >= 90 && format <= 93)) {
        for (size_t y = 0; y < h; ++y)
            for (size_t x = 0; x < w; ++x) {
                const uint8_t* p = px(x, y, 4);
                out.insert(out.end(), {p[2], p[1], p[0], 255});
            }
        return out;
    }
    using Rgb = std::array<float, 3>;
    size_t n = 0;
    Rgb (*decode)(const uint8_t*) = nullptr;
    auto in = [&](uint32_t lo, uint32_t hi) { return format >= lo && format <= hi; };
    if (in(23, 25) || format == 89) {
        n = 4;
        decode = [](const uint8_t* b) {
            const uint32_t v = u32_at(b, 0);
            return Rgb{float(v & 0x3ff), float(v >> 10 & 0x3ff), float(v >> 20 & 0x3ff)};
        };
    } else if (format == 26) {
        n = 4;
        decode = [](const uint8_t* b) {
            const uint32_t v = u32_at(b, 0);
            return Rgb{small_float(v & 0x7ff, 6), small_float(v >> 11 & 0x7ff, 6), small_float(v >> 22, 5)};
        };
    } else if (in(9, 10)) {
        n = 8;
        decode = [](const uint8_t* b) { return Rgb{half(u16_at(b, 0)), half(u16_at(b, 1)), half(u16_at(b, 2))}; };
    } else if (in(11, 14)) {
        n = 8;
        decode = [](const uint8_t* b) { return Rgb{float(u16_at(b, 0)), float(u16_at(b, 1)), float(u16_at(b, 2))}; };
    } else if (in(33, 34)) {
        n = 4;
        decode = [](const uint8_t* b) { return Rgb{half(u16_at(b, 0)), half(u16_at(b, 1)), 0.0f}; };
    } else if (in(1, 2)) {
        n = 16;
        decode = [](const uint8_t* b) { return Rgb{f32_of(u32_at(b, 0)), f32_of(u32_at(b, 1)), f32_of(u32_at(b, 2))}; };
    } else if (in(15, 16)) {
        n = 8;
        decode = [](const uint8_t* b) { return Rgb{f32_of(u32_at(b, 0)), f32_of(u32_at(b, 1)), 0.0f}; };
    } else if (in(35, 38)) {
        n = 4;
        decode = [](const uint8_t* b) { return Rgb{float(u16_at(b, 0)), float(u16_at(b, 1)), 0.0f}; };
    } else if (in(48, 52)) {
        n = 2;
        decode = [](const uint8_t* b) { return Rgb{float(b[0]), float(b[1]), 0.0f}; };
    } else if (in(39, 43)) {
        // Single channels (and depth planes): shown as grey.
        n = 4;
        decode = [](const uint8_t* b) {
            const float v = f32_of(u32_at(b, 0));
            return Rgb{v, v, v};
        };
    } else if (in(19, 22)) {
        n = 8;
        decode = [](const uint8_t* b) {
            const float v = f32_of(u32_at(b, 0));
            return Rgb{v, v, v};
        };
    } else if (in(44, 47)) {
        n = 4;
        decode = [](const uint8_t* b) {
            const float v = float(u32_at(b, 0) & 0xffffff);
            return Rgb{v, v, v};
        };
    } else if (in(53, 54)) {
        n = 2;
        decode = [](const uint8_t* b) {
            const float v = half(u16_at(b, 0));
            return Rgb{v, v, v};
        };
    } else if (in(55, 59)) {
        n = 2;
        decode = [](const uint8_t* b) {
            const float v = float(u16_at(b, 0));
            return Rgb{v, v, v};
        };
    } else if (in(60, 65)) {
        n = 1;
        decode = [](const uint8_t* b) {
            const float v = float(b[0]);
            return Rgb{v, v, v};
        };
    } else {
        return std::nullopt;
    }
    std::vector<Rgb> values;
    values.reserve(w * h);
    for (size_t y = 0; y < h; ++y)
        for (size_t x = 0; x < w; ++x) values.push_back(decode(px(x, y, n)));
    const bool grey = in(19, 22) || in(39, 47) || in(53, 65);
    float low = grey ? FLT_MAX : 0.0f, high = grey ? -FLT_MAX : 0.0f;
    for (const Rgb& v : values)
        for (float c : v) {
            if (!std::isfinite(c)) continue;
            if (grey) low = std::min(low, c);
            high = std::max(high, c);
        }
    const float range = std::max(high - low, 1e-20f);
    // How much of the target holds anything: a lit scene and one bright lamp
    // on black have the same highest value.
    size_t above = 0, nans = 0, infinite = 0;
    for (const Rgb& v : values) {
        bool a = false, na = false, inf = false;
        for (float c : v) {
            a = a || (std::isfinite(c) && c > low);
            na = na || std::isnan(c);
            inf = inf || std::isinf(c);
        }
        above += a;
        nans += na;
        infinite += inf;
    }
    const float count = float(std::max<size_t>(values.size(), 1));
    logf(Level::Debug, TARGET,
         "capture: a target's values format={} width={} height={} low={} high={} nonzero_percent={} nan_percent={} "
         "infinite_percent={}",
         format, w, h, low, high, float(above) * 100.0f / count, float(nans) * 100.0f / count,
         float(infinite) * 100.0f / count);
    // Small float colour targets (the 1x1 luminance and exposure targets):
    // every texel's four channels as numbers.
    if ((in(1, 2) || in(9, 10)) && w * h <= 16) {
        for (size_t y = 0; y < h; ++y)
            for (size_t x = 0; x < w; ++x) {
                const uint8_t* b = px(x, y, n);
                float t[4];
                for (size_t i = 0; i < 4; ++i) t[i] = n == 16 ? f32_of(u32_at(b, i)) : half(u16_at(b, i));
                logf(Level::Debug, TARGET, "capture: a target's texel format={} x={} y={} texel=[{}, {}, {}, {}]",
                     format, x, y, t[0], t[1], t[2], t[3]);
            }
    }
    // R32_UINT targets hold packed light (the title reads them back as
    // R9G9B9E5): how many texels hold any bit, and the highest channel value
    // of the packed reading; then the same words as plain numbers, by class.
    if (format == 42) {
        size_t set = 0;
        float packed_high = 0.0f;
        size_t classes[6] = {};
        uint32_t highest_below_ones = 0;
        for (size_t y = 0; y < h; ++y)
            for (size_t x = 0; x < w; ++x) {
                const uint32_t v = u32_at(px(x, y, 4), 0);
                set += v != 0;
                const float scale = std::ldexp(1.0f, int(v >> 27) - 24);
                for (int k = 0; k < 3; ++k) packed_high = std::max(packed_high, float(v >> (9 * k) & 0x1ff) * scale);
                const size_t c = v == 0                 ? 0
                                 : v <= 15              ? 1
                                 : v <= 255             ? 2
                                 : v <= 0x00ffffff      ? 3
                                 : v == UINT32_MAX      ? 5
                                                        : 4;
                ++classes[c];
                if (v != UINT32_MAX) highest_below_ones = std::max(highest_below_ones, v);
            }
        logf(Level::Debug, TARGET,
             "capture: a target's values as packed light format={} nonzero_bits_percent={} packed_high={}", format,
             float(set) * 100.0f / float(std::max<size_t>(w * h, 1)), packed_high);
        logf(Level::Debug, TARGET,
             "capture: a target's values as words format={} width={} height={} zero={} one_to_15={} to_255={} "
             "to_24_bits={} larger={} all_ones={} highest_below_ones={}",
             format, w, h, classes[0], classes[1], classes[2], classes[3], classes[4], classes[5], highest_below_ones);
    }
    // Float colours (scene light) go through a cube root: scaled linearly, a
    // night scene under one lamp of 50 units came out all black.
    const bool curved = in(1, 2) || in(9, 10) || format == 26;
    size_t at = 0;
    for (const Rgb& v : values) {
        // Indices and small numbers in an R32_UINT target (the shadow tiles'
        // index): up to 255 as a gray of that value, above it red with the low
        // sixteen bits in green and blue. What is larger is packed light, below.
        if (const size_t i = at++; format == 42 && i < w * h) {
            const uint32_t word = u32_at(px(i % w, i / w, 4), 0);
            if (word != 0 && word <= 0x00ffffff) {
                const uint8_t low_byte = uint8_t(word), next = uint8_t(word >> 8);
                if (word <= 255) out.insert(out.end(), {low_byte, low_byte, low_byte, 255});
                else out.insert(out.end(), {255, low_byte, next, 255});
                continue;
            }
        }
        // What is no number is shown in a colour no scaled value takes beside
        // its neighbours: magenta for a texel with a NaN, cyan for one with an
        // infinity.
        if (std::isnan(v[0]) || std::isnan(v[1]) || std::isnan(v[2])) {
            out.insert(out.end(), {255, 0, 255, 255});
            continue;
        }
        if (std::isinf(v[0]) || std::isinf(v[1]) || std::isinf(v[2])) {
            out.insert(out.end(), {0, 255, 255, 255});
            continue;
        }
        uint8_t c[3];
        for (int i = 0; i < 3; ++i) {
            const float t = std::clamp((v[i] - low) / range, 0.0f, 1.0f);
            c[i] = uint8_t((curved ? std::cbrt(t) : t) * 255.0f);
        }
        out.insert(out.end(), {c[0], c[1], c[2], 255});
    }
    return out;
}

// Logs which values a stencil plane read back holds (the most common
// first), how many texels have each of its bits, and the box of the texels
// with bit 3 (0x08).
void stencil_values(ID3D12Resource* buffer, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint, uint64_t frame,
                    uintptr_t resource) {
    const D3D12_SUBRESOURCE_FOOTPRINT& f = footprint.Footprint;
    const size_t w = f.Width, h = f.Height, pitch = f.RowPitch;
    void* data = nullptr;
    if (h == 0 || w == 0 || FAILED(buffer->Map(0, nullptr, &data))) return;
    const uint8_t* rows = static_cast<const uint8_t*>(data);
    uint32_t values[256] = {};
    uint32_t bits[8] = {};
    uint32_t inside[4] = {UINT32_MAX, UINT32_MAX, 0, 0};
    for (size_t y = 0; y < h; ++y)
        for (size_t x = 0; x < w; ++x) {
            const uint8_t v = rows[y * pitch + x];
            ++values[v];
            for (int b = 0; b < 8; ++b) bits[b] += (v >> b) & 1;
            if (v & 8) {
                inside[0] = std::min(inside[0], uint32_t(x));
                inside[1] = std::min(inside[1], uint32_t(y));
                inside[2] = std::max(inside[2], uint32_t(x));
                inside[3] = std::max(inside[3], uint32_t(y));
            }
        }
    buffer->Unmap(0, nullptr);
    std::vector<std::pair<uint32_t, uint32_t>> most;
    for (uint32_t i = 0; i < 256; ++i)
        if (values[i]) most.emplace_back(i, values[i]);
    std::stable_sort(most.begin(), most.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    if (most.size() > 16) most.resize(16);
    std::string m, bt;
    for (const auto& [v, c] : most) m += std::format("{}({}, {})", m.empty() ? "" : ", ", v, c);
    for (int b = 0; b < 8; ++b) bt += std::format("{}{}", b ? ", " : "", bits[b]);
    logf(Level::Debug, TARGET,
         "capture: a stencil plane's values (value, texels) frame={} resource={:#x} width={} height={} values=[{}] "
         "texels_with_bit=[{}] bit3_box=[{}, {}, {}, {}]",
         frame, resource, w, h, m, bt, inside[0], inside[1], inside[2], inside[3]);
}

void dump_one(const host::Host& h, const resource::HostTexture& copy, uint64_t frame, size_t i, uintptr_t resource,
              const D3D12_RESOURCE_DESC& d) {
    host::Result<std::unique_ptr<host::HostList>> made = h.new_list();
    auto* got = std::get_if<0>(&made);
    if (!got) return;
    std::unique_ptr<host::HostList> list = std::move(*got);
    ID3D12Resource* texture = copy.texture.get();
    // Every submission has run: the texture is in the layouts they left, and
    // the dump's list takes it to where a copy reads it and back.
    auto [there, back] = commands::barriers_bracket(copy, commands::ACCESS_COPY_SOURCE);
    commands::barriers_record_textures(list->list.get(), there);
    auto read = capture_read_back_of(h.device.get(), list->list.get(), texture, 0);
    // The stencil plane of a depth-stencil target, which the title's lighting
    // reads: the plane after the depth plane of a one-level, one-slice
    // texture.
    const uint32_t fmt = uint32_t(d.Format);
    std::optional<std::pair<Com<ID3D12Resource>, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> stencil;
    if (((fmt >= 19 && fmt <= 22) || (fmt >= 44 && fmt <= 47)) && d.MipLevels == 1 && d.DepthOrArraySize == 1)
        stencil = capture_read_back_of(h.device.get(), list->list.get(), texture, 1);
    commands::barriers_record_textures(list->list.get(), back);
    list->close();
    const host::HostList* runs[] = {list.get()};
    h.execute(runs);
    if (stencil) stencil_values(stencil->first.get(), stencil->second, frame, resource);
    if (!read) return;
    const D3D12_SUBRESOURCE_FOOTPRINT& f = read->second.Footprint;
    void* data = nullptr;
    if (FAILED(read->first->Map(0, nullptr, &data))) return;
    const uint8_t* rows = static_cast<const uint8_t*>(data);
    const size_t pitch = f.RowPitch;
    // A 24-bit depth plane comes back as 32-bit words: which depth values
    // (low 24 bits) and which top bytes it holds, the most common first.
    if (fmt >= 44 && fmt <= 47) {
        std::unordered_map<uint32_t, uint32_t> depths, tops;
        for (size_t y = 0; y < f.Height; ++y)
            for (size_t x = 0; x < f.Width; ++x) {
                const uint32_t w = u32_at(rows + y * pitch + x * 4, 0);
                ++depths[w & 0xffffff];
                ++tops[w >> 24];
            }
        auto most = [](const std::unordered_map<uint32_t, uint32_t>& m) {
            std::vector<std::pair<uint32_t, uint32_t>> v(m.begin(), m.end());
            std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
            std::string s = std::format("({}, [", v.size());
            for (size_t k = 0; k < std::min<size_t>(v.size(), 12); ++k)
                s += std::format("{}({}, {})", k ? ", " : "", v[k].first, v[k].second);
            return s + "])";
        };
        logf(Level::Debug, TARGET,
             "capture: a 24-bit depth plane's values (value, texels) resource={:#x} depths={} top_bytes={}", resource,
             most(depths), most(tops));
    }
    if (std::optional<std::vector<uint8_t>> rgba = to_rgba(uint32_t(f.Format), f.Width, f.Height, pitch, rows)) {
        const std::string name =
            std::format("frame-{}-{:02}-{:#x}-{}x{}-f{}", frame, i, resource, d.Width, d.Height, uint32_t(d.Format));
        capture_save_as(name, f.Width, f.Height, size_t(f.Width) * 4, false, rgba->data());
        // A target of one to four bytes a texel with a texel or so for each tile of the screen
        // (masks, lamp numbers): its bytes too, row by row, beside the picture.
        const size_t texel = fmt >= 53 && fmt <= 59 ? 2 : fmt >= 60 && fmt <= 65 ? 1 : fmt >= 23 && fmt <= 47 ? 4 : 0;
        if (const fs::path* folder = capture_folder(); folder && texel != 0 && size_t(f.Width) * f.Height <= 1 << 19) {
            std::ofstream raw(*folder / (name + ".raw"), std::ios::binary | std::ios::trunc);
            for (size_t y = 0; y < f.Height; ++y)
                raw.write(reinterpret_cast<const char*>(rows + y * pitch), std::streamsize(f.Width * texel));
        }
    } else {
        logf(Level::Debug, TARGET, "capture: a target not dumped, for its format format={} resource={:#x}",
             uint32_t(f.Format), resource);
    }
    read->first->Unmap(0, nullptr);
}

// ---- draw bytes (VICIOUS_DUMP_DRAW_BYTES) ----

// Bytes read of a view, at most: a pass's whole block of constants.
constexpr uint64_t BYTES_SLOT = 2048;
// Slots of the readback buffer (64 MiB, made at the first dump only): a program that follows a
// table's elements reads thousands of views a draw.
constexpr uint64_t BYTES_SLOTS = 1 << 15;
// The most elements one follow repeats over, and the most bytes it reads.
constexpr uint64_t FOLLOW_ELEMENTS = 1 << 16;
constexpr uint64_t FOLLOW_MOST = 1 << 20;

struct Follow {
    std::string target, source;
    uint64_t word = 0;
    uint32_t shift = 0;
    uint64_t mask = UINT32_MAX;
    uint64_t scale = 1;
    uint64_t len = 64;
    uint64_t count = 1;
    uint64_t stride = 0;
    bool has_pick = false;
    uint32_t pick_user = 0;
    uint64_t pick_slot_mask = 0;
    uint32_t pick_shift = 0;
    uint64_t pick_element_mask = 0;
};

struct BytesWanted {
    std::string hash;
    std::vector<Follow> follows;
};

bool number(std::string_view n) {
    return !n.empty() && std::all_of(n.begin(), n.end(), [](char c) { return c >= '0' && c <= '9'; });
}
bool view_name(std::string_view v) {
    if (v.starts_with("root")) return number(v.substr(4));
    if (v.starts_with('u')) return number(v.substr(1));
    if (v.starts_with('s')) {
        const size_t plus = v.find('+');
        return plus != std::string_view::npos && number(v.substr(1, plus - 1)) && number(v.substr(plus + 1));
    }
    return false;
}
// `a<sep>b` split at the first (or last) `sep`.
bool split(std::string_view s, std::string_view sep, std::string_view& a, std::string_view& b, bool last = false) {
    const size_t at = last ? s.rfind(sep) : s.find(sep);
    if (at == std::string_view::npos) return false;
    a = s.substr(0, at);
    b = s.substr(at + sep.size());
    return true;
}

std::optional<Follow> parse_follow(std::string_view f) {
    Follow out;
    std::string_view a, b;
    if (split(f, "^", a, b)) {
        std::string_view count, stride;
        if (!split(b, "/", count, stride)) return std::nullopt;
        bool ok1 = false, ok2 = false;
        const uint64_t c = parse_u64(count, &ok1);
        out.stride = parse_u64(stride, &ok2);
        if (!ok1 || !ok2 || c == 0) return std::nullopt;
        out.count = std::min(c, FOLLOW_ELEMENTS);
        f = a;
    }
    if (split(f, "#", a, b)) {
        bool ok = false;
        const uint64_t l = parse_u64(b, &ok);
        if (!ok || l == 0) return std::nullopt;
        out.len = std::min(l, FOLLOW_MOST);
        f = a;
    }
    std::string_view target, rest;
    if (!split(f, "@", target, rest)) return std::nullopt;
    out.target = std::string(target);
    bool ok = false;
    if (target == "heap") {
        std::string_view scale = "1";
        if (split(rest, "*", a, b)) {
            rest = a;
            scale = b;
        }
        if (!rest.starts_with('u')) return std::nullopt;
        std::string_view user, slot_mask, shift, element_mask;
        if (!split(rest.substr(1), "&", user, rest)) return std::nullopt;
        if (!split(rest, ">>", slot_mask, rest)) return std::nullopt;
        if (!split(rest, "&", shift, element_mask)) return std::nullopt;
        if (out.count != 1) return std::nullopt;
        out.source = std::format("u{}", user);
        out.mask = UINT32_MAX;
        out.scale = parse_u64(scale, &ok);
        if (!ok) return std::nullopt;
        out.has_pick = true;
        out.pick_user = uint32_t(parse_u64(user, &ok));
        if (!ok) return std::nullopt;
        out.pick_slot_mask = parse_u64(slot_mask, &ok);
        if (!ok) return std::nullopt;
        out.pick_shift = uint32_t(parse_u64(shift, &ok));
        if (!ok || out.pick_shift >= 32) return std::nullopt;
        out.pick_element_mask = parse_u64(element_mask, &ok);
        if (!ok) return std::nullopt;
        return out;
    }
    std::string_view source;
    if (!split(rest, ".", source, rest, true)) return std::nullopt;
    std::string_view scale = "1";
    if (split(rest, "*", a, b)) {
        rest = a;
        scale = b;
    }
    if (split(rest, "&", a, b)) {
        out.mask = parse_u64(b, &ok);
        if (!ok) return std::nullopt;
        rest = a;
    }
    std::string_view word = rest;
    if (split(rest, ">>", a, b)) {
        word = a;
        out.shift = uint32_t(parse_u64(b, &ok));
        if (!ok || out.shift >= 32) return std::nullopt;
    }
    out.source = std::string(source);
    out.word = parse_u64(word, &ok);
    if (!ok) return std::nullopt;
    out.scale = parse_u64(scale, &ok);
    if (!ok) return std::nullopt;
    if (!((target == "slot" || view_name(target)) && view_name(source))) return std::nullopt;
    return out;
}

// `VICIOUS_DUMP_DRAW_BYTES=<hash>[:<follow>...][,...]`, parsed once.
const std::vector<BytesWanted>& bytes_switch() {
    static const std::vector<BytesWanted>& wanted = *new std::vector<BytesWanted>([] {
        std::vector<BytesWanted> out;
        const std::string text = env("VICIOUS_DUMP_DRAW_BYTES");
        size_t at = 0;
        while (at <= text.size()) {
            const size_t comma = std::min(text.find(',', at), text.size());
            std::string_view entry = std::string_view(text).substr(at, comma - at);
            at = comma + 1;
            while (!entry.empty() && entry.front() == ' ') entry.remove_prefix(1);
            while (!entry.empty() && entry.back() == ' ') entry.remove_suffix(1);
            if (entry.empty()) continue;
            BytesWanted w;
            size_t p = 0;
            bool first = true;
            while (p <= entry.size()) {
                const size_t colon = std::min(entry.find(':', p), entry.size());
                const std::string_view part = entry.substr(p, colon - p);
                p = colon + 1;
                if (first) {
                    w.hash = std::string(part);
                    for (char& c : w.hash) c = char(std::tolower(uint8_t(c)));
                    first = false;
                    continue;
                }
                if (std::optional<Follow> f = parse_follow(part))
                    w.follows.push_back(std::move(*f));
                else
                    logf(Level::Warn, TARGET,
                         "VICIOUS_DUMP_DRAW_BYTES: a follow is "
                         "<view or slot>@<view>.<word>[>><shift>][&<mask>][*<scale>][#<bytes>][^<count>/<stride>], "
                         "views s<slot>+<dword>, root<slot> or u<index>, or "
                         "heap@u<index>&<slot mask>>><shift>&<element mask>[*<scale>][#<bytes>] (numbers decimal); "
                         "this one is left out entry={} follow={}",
                         entry, part);
            }
            out.push_back(std::move(w));
        }
        if (!out.empty())
            logf(Level::Debug, TARGET,
                 "VICIOUS_DUMP_DRAW_BYTES: in dumped frames, the draws of these programs get the first bytes of each "
                 "buffer they read, host copy and title memory, in frame-<n>-bytes.txt programs={}",
                 out.size());
        return out;
    }());
    return wanted;
}

struct ByteRead {
    std::string label;
    uint64_t address = 0;
    uint64_t len = 0;
    std::string note;
    std::optional<std::vector<uint8_t>> title;
    // Where its bytes lie in the readback buffer, how many were copied and what the buffer
    // is; or why not.
    bool host_ok = false;
    uint64_t at = 0, n = 0;
    std::string what;
};

struct Draw {
    uint64_t frame, op;
    std::string stage;
    std::vector<std::string> notes;
    std::vector<ByteRead> reads;
};

struct Bytes {
    Com<ID3D12Resource> buffer;
    uint64_t next = 0;
    std::vector<Draw> draws;
    uint64_t full = 0;
};

std::mutex BYTES_LOCK;
std::optional<Bytes>& BYTE_READS = *new std::optional<Bytes>();

std::string words(const uint8_t* b, size_t n) {
    std::string s;
    size_t i = 0;
    for (; i + 4 <= n; i += 4) s += std::format(" {:08x}", u32_at(b + i, 0));
    if (i < n) {
        s += ' ';
        for (; i < n; ++i) s += std::format("{:02x}", b[i]);
    }
    return s;
}

void dump_bytes(uint64_t frame) {
    std::lock_guard hold(BYTES_LOCK);
    const fs::path* f = capture_folder();
    if (!BYTE_READS || !f) return;
    Bytes& bytes = *BYTE_READS;
    std::vector<Draw> mine, later;
    for (Draw& d : bytes.draws) (d.frame <= frame ? mine : later).push_back(std::move(d));
    bytes.draws = std::move(later);
    const uint64_t full = std::exchange(bytes.full, 0);
    const uint64_t used = bytes.next;
    if (bytes.draws.empty()) bytes.next = 0;
    if (mine.empty()) return;
    std::stable_sort(mine.begin(), mine.end(), [](const Draw& a, const Draw& b) { return a.op < b.op; });
    void* data = nullptr;
    if (FAILED(bytes.buffer->Map(0, nullptr, &data))) {
        logf(Level::Warn, TARGET, "VICIOUS_DUMP_DRAW_BYTES: the readback buffer could not be mapped frame={}", frame);
        return;
    }
    (void)used;
    const uint8_t* host = static_cast<const uint8_t*>(data);
    uint64_t views = 0, unread = 0, untitled = 0, differ = 0;
    std::string text;
    for (const Draw& d : mine) {
        text += std::format("op {} stage {}\n", d.op, d.stage);
        for (const std::string& n : d.notes) text += std::format("  {}\n", n);
        for (const ByteRead& r : d.reads) {
            ++views;
            const uint8_t* ours = r.host_ok ? host + r.at : nullptr;
            text += std::format("  {} {:#x} {} bytes", r.label, r.address, r.len);
            if (!r.note.empty()) text += std::format(" ({})", r.note);
            if (r.title && ours) {
                const std::vector<uint8_t>& title = *r.title;
                const size_t common = std::min<size_t>(title.size(), r.n);
                size_t different = 0;
                for (size_t i = 0; i < common; ++i) different += title[i] != ours[i];
                if (different == 0) {
                    const char* cut = r.n < title.size() ? " (host cut at the end of what it holds)" : "";
                    text += std::format(" host {}: same{}\n    both {}\n", r.what, cut, words(title.data(), title.size()));
                } else {
                    ++differ;
                    text += std::format(" host {}: DIFFERS ({} of {} bytes)\n    title{}\n    host {}\n", r.what,
                                        different, common, words(title.data(), title.size()), words(ours, r.n));
                }
            } else {
                std::string host_what;
                if (r.host_ok) {
                    host_what = std::format("host {}", r.what);
                } else {
                    ++unread;
                    host_what = std::format("host not read: {}", r.what);
                }
                if (!r.title) ++untitled;
                text += std::format(" {}; title {}\n", host_what, r.title ? "read" : "unreadable");
                if (r.title) text += std::format("    title{}\n", words(r.title->data(), r.title->size()));
                if (ours) text += std::format("    host {}\n", words(ours, r.n));
            }
        }
    }
    bytes.buffer->Unmap(0, nullptr);
    const size_t draws = mine.size();
    logf(Level::Debug, TARGET,
         "draw bytes (VICIOUS_DUMP_DRAW_BYTES): draws and views recorded, views whose host bytes could not be read, "
         "whose title bytes could not, and whose two copies differ frame={} draws={} views={} host_not_read={} "
         "title_unreadable={} differ={} no_room={}",
         frame, draws, views, unread, untitled, differ, full);
    std::ofstream file(*f / std::format("frame-{}-bytes.txt", frame), std::ios::binary | std::ios::trunc);
    if (!file) return;
    file << std::format(
        "draw bytes (VICIOUS_DUMP_DRAW_BYTES): per draw (its line in frame-{}-ops.txt), the first bytes of each "
        "buffer its program reads: title memory when the draw was recorded, the host copy read back on the draw's "
        "list before it; words are 32-bit little-endian. The host copy is the one the layer's lookup gives now: a "
        "host slot made earlier from another copy, or left null, is not seen here. A `slot@` line says what the "
        "host's view heap slot at an index the title's words give holds when the draw is recorded (NULL: no "
        "resource, reads zeros); slots waiting for a texture's host copy are made later, at submission\n{} draws, "
        "{} views, {} host not read, {} title unreadable, {} differ, {} not read for want of room\n",
        frame, draws, views, unread, untitled, differ, full);
    file << text;
}

// ---- cells: what the draws did to a grid of pixels ----

// The grid probe_cells reads: cells across and down. Cell `i` is the pixel
// at ((2 (i mod 8) + 1) width / 16, (2 (i / 8) + 1) height / 12).
constexpr uint32_t CELLS_X = 8, CELLS_Y = 6;
// Pixels the readback buffer holds (512 bytes each), and the bytes between
// them (placement alignment).
constexpr uint64_t CELL_SLOTS = 1 << 20;
constexpr uint64_t SLOT = 512;

struct CellDraw {
    uint64_t frame, op;
    size_t target;
    uint64_t before, after;
};
struct Cells {
    Com<ID3D12Resource> buffer;
    uint64_t next = 0;
    std::vector<CellDraw> draws;
    uint64_t full = 0;
    // first slots of half float grids
    std::unordered_set<uint64_t> wide;
};
std::mutex CELLS_LOCK;
std::optional<Cells>& CELL_READS = *new std::optional<Cells>();

bool readable_colour(DXGI_FORMAT f) {
    const uint32_t v = uint32_t(f);
    return (v >= 27 && v <= 29) || v == 87 || v == 90 || v == 91;
}

Com<ID3D12Resource> readback_buffer(ID3D12Device* device, uint64_t bytes) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC b{};
    b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    b.Width = bytes;
    b.Height = 1;
    b.DepthOrArraySize = 1;
    b.MipLevels = 1;
    b.SampleDesc.Count = 1;
    b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Com<ID3D12Resource> buffer;
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                               IID_PPV_ARGS(buffer.put()))))
        return {};
    memory::committed(memory::Pool::Diagnostics, heap, buffer.get());
    return buffer;
}

// Copies of pixels of `texture` (subresource 0) at a grid into `buffer`
// from slot `base`.
void copy_grid(ID3D12GraphicsCommandList* list, ID3D12Resource* buffer, ID3D12Resource* texture,
               const D3D12_RESOURCE_DESC& d, uint32_t across, uint32_t down, uint64_t base) {
    for (uint32_t i = 0; i < across * down; ++i) {
        const uint32_t x = (2 * (i % across) + 1) * uint32_t(d.Width) / (2 * across);
        const uint32_t y = (2 * (i / across) + 1) * d.Height / (2 * down);
        D3D12_TEXTURE_COPY_LOCATION to{};
        to.pResource = buffer;
        to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint.Offset = SLOT * (base + i);
        to.PlacedFootprint.Footprint = {d.Format, 1, 1, 1, 256};
        D3D12_TEXTURE_COPY_LOCATION from{};
        from.pResource = texture;
        from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        from.SubresourceIndex = 0;
        const D3D12_BOX pixel{x, y, 0, x + 1, y + 1, 1};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, &pixel);
    }
}

void dump_cells(uint64_t frame) {
    std::lock_guard hold(CELLS_LOCK);
    const fs::path* f = capture_folder();
    if (!CELL_READS || !f) return;
    Cells& cells = *CELL_READS;
    std::vector<CellDraw> mine, later;
    for (CellDraw& d : cells.draws) (d.frame <= frame ? mine : later).push_back(d);
    cells.draws = std::move(later);
    const uint64_t full = std::exchange(cells.full, 0);
    if (cells.draws.empty()) cells.next = 0;
    if (mine.empty()) return;
    std::ofstream file(*f / std::format("frame-{}-cells.txt", frame), std::ios::binary | std::ios::trunc);
    if (!file) return;
    void* data = nullptr;
    if (FAILED(cells.buffer->Map(0, nullptr, &data))) return;
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    auto at = [&](uint64_t slot, size_t n) {
        const uint8_t* o = bytes + SLOT * slot;
        std::string s;
        for (size_t k = 0; k < n; ++k) s += std::format("{:02x}", o[k]);
        return s;
    };
    file << std::format("grid {}x{} of each draw's first target; {} draws read, {} not for want of slots\n", CELLS_X,
                        CELLS_Y, mine.size(), full);
    for (const CellDraw& d : mine) {
        std::string changed;
        const size_t n = cells.wide.contains(d.after) ? 8 : 4;
        for (uint64_t i = 0; i < uint64_t(CELLS_X) * CELLS_Y; ++i) {
            const std::string was = at(d.before + i, n), now = at(d.after + i, n);
            if (was != now) changed += std::format("{}{}:{}>{}", changed.empty() ? "" : " ", i, was, now);
        }
        if (!changed.empty()) file << std::format("{} {:#x} {}\n", d.op, d.target, changed);
    }
    cells.buffer->Unmap(0, nullptr);
    if (cells.next == 0) cells.wide.clear();
}

// The brightest probed channel of the last frames, oldest first: a fade
// darkens over several, a glitch drops at once.
std::mutex LEVELS_LOCK;
std::deque<uint8_t>& LEVELS = *new std::deque<uint8_t>();

// Pixels per side of the grid `probe` reads.
constexpr uint32_t GRID = 4;

}  // namespace

void capture_note_target(const void* resource) {
    if (!resource || !dumped(presented() + 1)) return;
    const uintptr_t key = reinterpret_cast<uintptr_t>(resource);
    std::lock_guard hold(TARGETS_LOCK);
    if (std::any_of(TARGETS.begin(), TARGETS.end(), [&](const auto& t) { return t.first == key; })) return;
    if (resource::HostRef copy = resource::resource_host_copy(static_cast<const Object*>(resource)))
        TARGETS.emplace_back(key, std::move(copy));
}

void capture_dump_targets(uint64_t frame) {
    std::vector<std::pair<uintptr_t, resource::HostRef>> targets;
    {
        std::lock_guard hold(TARGETS_LOCK);
        targets.swap(TARGETS);
    }
    if (const host::Host* h = host::host()) {
        for (size_t i = 0; i < targets.size(); ++i) {
            const resource::HostTexture& copy = *targets[i].second;
            const D3D12_RESOURCE_DESC d = copy.texture->GetDesc();
            if (d.SampleDesc.Count > 1 || d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D) continue;
            dump_one(*h, copy, frame, i, targets[i].first, d);
        }
    }
    dump_cells(frame);
    dump_bytes(frame);
}

bool capture_bytes_wanted(const std::function<void(const std::string&, const std::vector<vicious_gpu_capture_follow>&)>& each) {
    const std::vector<BytesWanted>& wanted = bytes_switch();
    if (wanted.empty() || !dumped(presented() + 1)) return false;
    for (const BytesWanted& w : wanted) {
        std::vector<vicious_gpu_capture_follow> follows;
        follows.reserve(w.follows.size());
        for (const Follow& f : w.follows) {
            vicious_gpu_capture_follow c{};
            c.target = reinterpret_cast<const uint8_t*>(f.target.data());
            c.target_len = f.target.size();
            c.source = reinterpret_cast<const uint8_t*>(f.source.data());
            c.source_len = f.source.size();
            c.word = f.word;
            c.mask = f.mask;
            c.scale = f.scale;
            c.len = f.len;
            c.count = f.count;
            c.stride = f.stride;
            c.shift = f.shift;
            c.has_pick = f.has_pick ? 1 : 0;
            c.pick_user = f.pick_user;
            c.pick_shift = f.pick_shift;
            c.pick_slot_mask = f.pick_slot_mask;
            c.pick_element_mask = f.pick_element_mask;
            follows.push_back(c);
        }
        each(w.hash, follows);
    }
    return true;
}

void capture_draw_bytes(const host::HostList& list, uint64_t op, std::string stage, std::vector<std::string> notes,
                        const vicious_gpu_byte_view* views, size_t views_n) {
    const uint64_t window = presented() + 1;
    const uint64_t frame = recorded(window).value_or(window);
    std::lock_guard hold(BYTES_LOCK);
    if (!BYTE_READS) {
        const host::Host* h = host::host();
        if (!h) return;
        Com<ID3D12Resource> buffer = readback_buffer(h->device.get(), BYTES_SLOT * BYTES_SLOTS);
        if (!buffer) {
            log(Level::Warn, TARGET, "VICIOUS_DUMP_DRAW_BYTES: the readback buffer could not be made");
            return;
        }
        BYTE_READS.emplace(Bytes{std::move(buffer), 0, {}, 0});
    }
    Bytes& bytes = *BYTE_READS;
    auto text_of = [](const vicious_gpu_draw_text& t) {
        return t.text ? std::string(reinterpret_cast<const char*>(t.text), t.len) : std::string();
    };
    bool barrier = false;
    std::vector<ByteRead> reads;
    reads.reserve(views_n);
    // The copies this draw made: a view within one of them (a followed table's elements, one
    // buffer read again at nearby offsets) is read from it rather than copied again.
    struct Copied {
        const ID3D12Resource* buffer;
        uint64_t offset, n, at;
    };
    std::vector<Copied> copied;
    for (size_t k = 0; k < views_n; ++k) {
        const vicious_gpu_byte_view& v = views[k];
        ByteRead r;
        r.label = text_of(v.label);
        r.note = text_of(v.note);
        r.address = v.address;
        r.len = std::min(v.len, BYTES_SLOT);
        std::vector<uint8_t> title(size_t(r.len));
        if (v.address != 0 && host::read_title(reinterpret_cast<const uint8_t*>(uintptr_t(v.address)), title))
            r.title = std::move(title);
        const std::string what = text_of(v.text);
        if (!v.buffer) {
            r.what = what;
        } else {
            auto* buffer = static_cast<ID3D12Resource*>(v.buffer);
            const uint64_t width = buffer->GetDesc().Width;
            // No further than the buffer, nor than what it holds of the view's
            // memory (past that are another copy's bytes).
            const uint64_t n = std::min({r.len, width > v.offset ? width - v.offset : 0, v.held});
            const auto within = std::find_if(copied.begin(), copied.end(), [&](const Copied& c) {
                return c.buffer == buffer && v.offset >= c.offset && v.offset + n <= c.offset + c.n;
            });
            if (n == 0) {
                r.what = std::format("{}: offset {:#x} past its end ({:#x}), or nothing held there", what, v.offset,
                                     width);
            } else if (within != copied.end()) {
                r.host_ok = true;
                r.at = within->at + (v.offset - within->offset);
                r.n = n;
                r.what = std::format("{}+{:#x}", what, v.offset);
            } else if (bytes.next >= BYTES_SLOTS) {
                ++bytes.full;
                r.what = std::format("{}: no room left in the readback buffer", what);
            } else {
                const uint64_t slot = bytes.next++;
                // What shaders of the list wrote before, first.
                if (!barrier) {
                    commands::barriers_wait(list.view(), commands::Wait::Dump);
                    barrier = true;
                }
                // A whole slot where the buffer has it, so the views after this one at nearby
                // offsets are read from the same copy.
                const uint64_t whole = std::min(BYTES_SLOT, width - v.offset);
                list.list->CopyBufferRegion(bytes.buffer.get(), slot * BYTES_SLOT, buffer, v.offset, whole);
                copied.push_back(Copied{buffer, v.offset, std::min(whole, v.held), slot * BYTES_SLOT});
                r.host_ok = true;
                r.at = slot * BYTES_SLOT;
                r.n = n;
                r.what = std::format("{}+{:#x}", what, v.offset);
            }
        }
        reads.push_back(std::move(r));
    }
    bytes.draws.push_back(Draw{frame, op, std::move(stage), std::move(notes), std::move(reads)});
}

std::optional<uint64_t> capture_probe_cells(ID3D12GraphicsCommandList* list, ID3D12Resource* texture) {
    if (!dumped(presented() + 1)) return std::nullopt;
    const D3D12_RESOURCE_DESC d = texture->GetDesc();
    const bool wide = d.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
    if (!(readable_colour(d.Format) || wide || d.Format == DXGI_FORMAT_R11G11B10_FLOAT) || d.SampleDesc.Count != 1 ||
        d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
        d.Width < 64 || d.Height < 64)
        return std::nullopt;
    const uint64_t n = uint64_t(CELLS_X) * CELLS_Y;
    Com<ID3D12Resource> buffer;
    uint64_t base = 0;
    {
        std::lock_guard hold(CELLS_LOCK);
        if (!CELL_READS) {
            const host::Host* h = host::host();
            if (!h) return std::nullopt;
            Com<ID3D12Resource> made = readback_buffer(h->device.get(), SLOT * CELL_SLOTS);
            if (!made) return std::nullopt;
            CELL_READS.emplace(Cells{std::move(made), 0, {}, 0});
        }
        Cells& cells = *CELL_READS;
        if (cells.next + n > CELL_SLOTS) {
            ++cells.full;
            return std::nullopt;
        }
        base = cells.next;
        cells.next += n;
        if (wide) cells.wide.insert(base);
        buffer = cells.buffer;
    }
    constexpr uint32_t RENDER_TARGET = 0x4;
    // The target is bound, so in the render target layout.
    const std::optional<std::array<commands::Texture, 2>> pair = commands::barriers_read_first(texture, RENDER_TARGET, false);
    if (!pair) return std::nullopt;
    commands::barriers_record_textures(list, {(*pair)[0]});
    copy_grid(list, buffer.get(), texture, d, CELLS_X, CELLS_Y, base);
    commands::barriers_record_textures(list, {(*pair)[1]});
    return base;
}

void capture_cells_of_draw(uint64_t op, size_t target, uint64_t before, uint64_t after) {
    const uint64_t window = presented() + 1;
    const uint64_t frame = recorded(window).value_or(window);
    std::lock_guard hold(CELLS_LOCK);
    if (CELL_READS) CELL_READS->draws.push_back(CellDraw{frame, op, target, before, after});
}

Com<ID3D12Resource> capture_probe(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* texture) {
    const D3D12_RESOURCE_DESC d = texture->GetDesc();
    if (!readable_colour(d.Format)) return {};
    Com<ID3D12Resource> buffer = readback_buffer(device, SLOT * GRID * GRID);
    if (!buffer) return {};
    copy_grid(list, buffer.get(), texture, d, GRID, GRID, 0);
    return buffer;
}

bool capture_black(ID3D12Resource* buffer) {
    void* data = nullptr;
    // The copies finished (every submission is waited for).
    if (FAILED(buffer->Map(0, nullptr, &data))) return false;
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    uint8_t level = 0;
    for (uint32_t i = 0; i < GRID * GRID; ++i)
        for (int c = 0; c < 3; ++c) level = std::max(level, bytes[SLOT * i + c]);
    buffer->Unmap(0, nullptr);
    std::lock_guard hold(LEVELS_LOCK);
    if (LEVELS.size() == 12) LEVELS.pop_front();
    LEVELS.push_back(level);
    return level < 8;
}

std::string capture_recent_levels() {
    std::lock_guard hold(LEVELS_LOCK);
    std::string s = "[";
    for (size_t i = 0; i < LEVELS.size(); ++i) s += std::format("{}{}", i ? ", " : "", LEVELS[i]);
    return s + "]";
}

#endif  // VICIOUS_DIAGNOSTICS

}  // namespace vicious::gpu::diag

// ---- the C ABI (the C++ callers, the input's F7) ----

using namespace vicious::gpu;

namespace {
std::string text_of(vicious_gpu_capture_line line, void* ctx) {
    std::string out;
    line(
        ctx,
        [](void* to, const uint8_t* text, size_t len) {
            static_cast<std::string*>(to)->append(reinterpret_cast<const char*>(text), len);
        },
        &out);
    return out;
}
}  // namespace

extern "C" {

void vicious_gpu_capture_key(void) { diag::capture_key(); }

void vicious_gpu_capture_picture(const char* name, size_t len) {
    if (!diag::capture_folder()) return;
    {
        std::lock_guard hold(diag::PICTURE_LOCK);
        diag::PICTURE_NAME.assign(name, len);
    }
    diag::PICTURE_AT.store(diag::presented() + 3, std::memory_order_relaxed);
}
int32_t vicious_gpu_capture_listed(uint64_t n) { return diag::capture_listed(n) ? 1 : 0; }
void vicious_gpu_capture_frame_drew(uint64_t frame, uint64_t drawn) { diag::capture_frame_drew(frame, drawn); }
int32_t vicious_gpu_capture_wanted(uint64_t frame) { return diag::capture_wanted(frame) ? 1 : 0; }

void* vicious_gpu_capture_read_back(void* device, void* list, void* texture, void* footprint) {
    if (!device || !list || !texture || !footprint) return nullptr;
    auto r = diag::capture_read_back_of(static_cast<ID3D12Device*>(device), static_cast<ID3D12GraphicsCommandList*>(list),
                                        static_cast<ID3D12Resource*>(texture), 0);
    if (!r) return nullptr;
    *static_cast<D3D12_PLACED_SUBRESOURCE_FOOTPRINT*>(footprint) = r->second;
    return r->first.detach();
}

void vicious_gpu_capture_save_read_back(uint64_t frame, void* buffer, const void* footprint) {
    if (!buffer || !footprint) return;
    diag::capture_save_read_back(frame, static_cast<ID3D12Resource*>(buffer),
                                 *static_cast<const D3D12_PLACED_SUBRESOURCE_FOOTPRINT*>(footprint));
}

#ifdef VICIOUS_DIAGNOSTICS
void vicious_gpu_capture_op(size_t list, vicious_gpu_capture_line line, void* ctx) {
    diag::capture_op(list, [&] { return text_of(line, ctx); });
}
uint64_t vicious_gpu_capture_last_op(void) { return diag::capture_last_op(); }
void vicious_gpu_capture_keep_op(uint64_t last) { diag::capture_keep_op(last); }
void vicious_gpu_capture_note_target(const void* resource) { diag::capture_note_target(resource); }
void vicious_gpu_capture_dump_targets(uint64_t frame) { diag::capture_dump_targets(frame); }

void vicious_gpu_capture_recent_levels(vicious_gpu_text_sink sink, void* ctx) {
    const std::string text = diag::capture_recent_levels();
    sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

int32_t vicious_gpu_capture_probe_cells(void* list, void* texture, uint64_t* slot) {
    if (!list || !texture) return 0;
    const std::optional<uint64_t> at =
        diag::capture_probe_cells(static_cast<ID3D12GraphicsCommandList*>(list), static_cast<ID3D12Resource*>(texture));
    if (!at) return 0;
    *slot = *at;
    return 1;
}

void vicious_gpu_capture_cells_of_draw(uint64_t op, size_t target, uint64_t before, uint64_t after) {
    diag::capture_cells_of_draw(op, target, before, after);
}

int32_t vicious_gpu_capture_bytes_wanted(void (*sink)(void* ctx, const uint8_t* hash, size_t hash_len,
                                                     const vicious_gpu_capture_follow* follows, size_t n),
                                         void* ctx) {
    return diag::capture_bytes_wanted([&](const std::string& hash, const std::vector<vicious_gpu_capture_follow>& f) {
               sink(ctx, reinterpret_cast<const uint8_t*>(hash.data()), hash.size(), f.data(), f.size());
           })
               ? 1
               : 0;
}

void vicious_gpu_capture_draw_bytes(const void* list, uint64_t op, const uint8_t* stage, size_t stage_len,
                                    const vicious_gpu_draw_text* notes, size_t notes_n,
                                    const vicious_gpu_byte_view* views, size_t views_n) {
    if (!list) return;
    std::vector<std::string> n;
    n.reserve(notes_n);
    for (size_t i = 0; i < notes_n; ++i)
        n.emplace_back(notes[i].text ? std::string(reinterpret_cast<const char*>(notes[i].text), notes[i].len)
                                     : std::string());
    diag::capture_draw_bytes(*static_cast<const host::HostList*>(list), op,
                             std::string(reinterpret_cast<const char*>(stage), stage_len), std::move(n), views, views_n);
}

void* vicious_gpu_capture_probe(void* device, void* list, void* texture) {
    if (!device || !list || !texture) return nullptr;
    return diag::capture_probe(static_cast<ID3D12Device*>(device), static_cast<ID3D12GraphicsCommandList*>(list),
                               static_cast<ID3D12Resource*>(texture))
        .detach();
}

int32_t vicious_gpu_capture_black(void* buffer) {
    return buffer && diag::capture_black(static_cast<ID3D12Resource*>(buffer)) ? 1 : 0;
}
#endif

}  // extern "C"
