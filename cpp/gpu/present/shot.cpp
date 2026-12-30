// A picture of the frame shown, asked for with the player's screenshot key or
// by the title's photo mode. The next present copies its picture into a buffer
// the processor reads; a thread of its own waits until the card has run that
// copy and writes the file, so no frame waits for it. SDR: a PNG. HDR10: the
// picture with its light in a JPEG XR (Windows' photo viewer shows it), and a
// PNG of it for a screen without HDR.
#include <windows.h>

#include <d3d12.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "bridge/gpuhost.h"
#include "bridge/gpupresent.h"
#include "gpu/common.h"

namespace vicious::gpu::present {

namespace {

template <class T>
using Com = Microsoft::WRL::ComPtr<T>;
namespace fs = std::filesystem;
constexpr std::string_view TARGET = "vicious_gpu::shot";

std::atomic<bool> ASKED{false};

// Beside the saves' folder: `screenshots`.
fs::path folder() {
    const std::wstring data = [] {
        std::wstring v(32768, L'\0');
        v.resize(GetEnvironmentVariableW(L"VICIOUS_DATA_DIR", v.data(), DWORD(v.size())));
        return v;
    }();
    return data.empty() ? fs::path(L"screenshots") : fs::path(data).parent_path() / L"screenshots";
}

HRESULT write_picture(const fs::path& path, const GUID& container, const GUID& pixels, uint32_t w, uint32_t h, uint32_t pitch,
                      const std::vector<uint8_t>& bytes) {
    Com<IWICImagingFactory> factory;
    Com<IWICStream> stream;
    Com<IWICBitmapEncoder> encoder;
    Com<IWICBitmapFrameEncode> frame;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf()));
    if (SUCCEEDED(hr)) hr = factory->CreateStream(stream.GetAddressOf());
    if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
    if (SUCCEEDED(hr)) hr = factory->CreateEncoder(container, nullptr, encoder.GetAddressOf());
    if (SUCCEEDED(hr)) hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(frame.GetAddressOf(), nullptr);
    if (SUCCEEDED(hr)) hr = frame->Initialize(nullptr);
    if (SUCCEEDED(hr)) hr = frame->SetSize(w, h);
    WICPixelFormatGUID format = pixels;
    if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&format);
    if (SUCCEEDED(hr) && format != pixels) hr = E_FAIL;
    if (SUCCEEDED(hr)) hr = frame->WritePixels(h, pitch, UINT(bytes.size()), const_cast<BYTE*>(bytes.data()));
    if (SUCCEEDED(hr)) hr = frame->Commit();
    if (SUCCEEDED(hr)) hr = encoder->Commit();
    return hr;
}

// PQ's ten bits as nits.
std::array<float, 1024> pq_nits() {
    std::array<float, 1024> t{};
    for (int i = 0; i < 1024; ++i) {
        const double p = std::pow(i / 1023.0, 32.0 / 2523.0);
        t[size_t(i)] = float(10000.0 * std::pow(std::max(p - 3424.0 / 4096.0, 0.0) / (2413.0 / 128.0 - 2392.0 / 128.0 * p), 16384.0 / 2610.0));
    }
    return t;
}
// Linear light, 0 to 1, as an sRGB byte.
uint8_t srgb(float v) {
    v = std::clamp(v, 0.0f, 1.0f);
    return uint8_t(std::lround(255.0f * (v <= 0.0031308f ? 12.92f * v : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f)));
}
uint16_t half(float v) {
    // (Finite, and far inside a half's range.)
    const uint32_t b = std::bit_cast<uint32_t>(v), sign = b >> 16 & 0x8000u;
    const int32_t e = int32_t(b >> 23 & 255) - 112;
    if (e <= 0) return uint16_t(sign);
    return uint16_t(sign | uint32_t(std::min(e, 30)) << 10 | (b >> 13 & 0x3ffu));
}

struct Shot {
    Com<ID3D12Resource> buffer;
    D3D12_SUBRESOURCE_FOOTPRINT of{};
    uint64_t flown = 0;
    bool hdr = false;
};

// The files of `s`, once its copy has run; the PNG's name, or why there is none.
std::string saved(const Shot& s, std::string& error) {
    for (int i = 0; vicious_gpu_hostdev_has_run(s.flown) == 0; ++i) {
        if (i == 2000) return error = "the card did not finish the copy", "";
        Sleep(5);
    }
    void* data = nullptr;
    if (FAILED(s.buffer->Map(0, nullptr, &data))) return error = "the copy cannot be read", "";
    const uint32_t w = s.of.Width, h = s.of.Height;
    std::vector<uint8_t> bgr(size_t(w) * h * 3), light;
    const auto row = [&](uint32_t y) { return static_cast<const uint8_t*>(data) + size_t(y) * s.of.RowPitch; };
    const bool ten = s.of.Format == DXGI_FORMAT_R10G10B10A2_UNORM;
    const bool blue_first = s.of.Format == DXGI_FORMAT_B8G8R8A8_UNORM || s.of.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    if (ten && s.hdr) {
        // BT.2020 to BT.709, linear, 1.0 = 80 nits, for the JPEG XR. The PNG: the brightest channel through a curve
        // that puts 203 nits (white of an SDR page) at half the light and the picture's brightest at the top, the
        // others by the same factor, so no colour turns.
        static const std::array<float, 1024> nits = pq_nits();
        std::vector<float> rgb(size_t(w) * h * 3);
        float peak = 203.0f;
        for (uint32_t y = 0; y < h; ++y)
            for (uint32_t x = 0; x < w; ++x) {
                uint32_t v;
                std::memcpy(&v, row(y) + size_t(x) * 4, 4);
                const float r = nits[v & 1023], g = nits[v >> 10 & 1023], b = nits[v >> 20 & 1023];
                float* o = &rgb[(size_t(y) * w + x) * 3];
                o[0] = 1.660491f * r - 0.587641f * g - 0.072850f * b;
                o[1] = -0.124550f * r + 1.132900f * g - 0.008349f * b;
                o[2] = -0.018151f * r - 0.100579f * g + 1.118730f * b;
                peak = std::max({peak, o[0], o[1], o[2]});
            }
        light.resize(size_t(w) * h * 8);
        const float white = peak / 203.0f;
        for (size_t i = 0; i < size_t(w) * h; ++i) {
            const float* c = &rgb[i * 3];
            const uint16_t px[4] = {half(c[0] / 80.0f), half(c[1] / 80.0f), half(c[2] / 80.0f), half(1.0f)};
            std::memcpy(&light[i * 8], px, 8);
            const float top = std::max({c[0], c[1], c[2], 0.0f}) / 203.0f;
            const float k = top > 0.0f ? (1.0f + top / (white * white)) / (1.0f + top) / 203.0f : 0.0f;
            bgr[i * 3] = srgb(c[2] * k);
            bgr[i * 3 + 1] = srgb(c[1] * k);
            bgr[i * 3 + 2] = srgb(c[0] * k);
        }
    } else {
        for (uint32_t y = 0; y < h; ++y)
            for (uint32_t x = 0; x < w; ++x) {
                const uint8_t* p = row(y) + size_t(x) * 4;
                uint8_t* o = &bgr[(size_t(y) * w + x) * 3];
                if (ten) {
                    uint32_t v;
                    std::memcpy(&v, p, 4);
                    const auto eight = [](uint32_t c) { return uint8_t((c * 255 + 511) / 1023); };
                    o[0] = eight(v >> 20 & 1023), o[1] = eight(v >> 10 & 1023), o[2] = eight(v & 1023);
                } else {
                    o[0] = p[blue_first ? 0 : 2], o[1] = p[1], o[2] = p[blue_first ? 2 : 0];
                }
            }
    }
    const D3D12_RANGE none{0, 0};
    s.buffer->Unmap(0, &none);
    const fs::path at = folder();
    std::error_code ec;
    fs::create_directories(at, ec);
    SYSTEMTIME t{};
    GetLocalTime(&t);
    const std::string name = std::format("{:04}-{:02}-{:02} {:02}-{:02}-{:02}-{:03}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                                         t.wSecond, t.wMilliseconds);
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HRESULT hr = write_picture(at / (name + ".png"), GUID_ContainerFormatPng, GUID_WICPixelFormat24bppBGR, w, h, w * 3, bgr);
    if (SUCCEEDED(hr) && !light.empty())
        hr = write_picture(at / (name + ".jxr"), GUID_ContainerFormatWmp, GUID_WICPixelFormat64bppRGBAHalf, w, h, w * 8, light);
    if (SUCCEEDED(co)) CoUninitialize();
    if (FAILED(hr)) return error = std::format("the file cannot be written ({:#x})", uint32_t(hr)), "";
    return name + ".png";
}

}  // namespace

}  // namespace vicious::gpu::present

extern "C" {

void vicious_gpu_shot_ask(void) { vicious::gpu::present::ASKED.store(true, std::memory_order_release); }

int32_t vicious_gpu_shot_wanted(void) {
    using namespace vicious::gpu::present;
    return ASKED.load(std::memory_order_relaxed) && ASKED.exchange(false, std::memory_order_acquire) ? 1 : 0;
}

void vicious_gpu_shot_save(void* buffer, const void* footprint, uint64_t flown) {
    using namespace vicious::gpu;
    using namespace vicious::gpu::present;
    Shot s{{}, {}, flown, vicious_gpu_hdr_active() != 0};
    s.buffer.Attach(static_cast<ID3D12Resource*>(buffer));
    if (!s.buffer || !footprint) return;
    s.of = static_cast<const D3D12_PLACED_SUBRESOURCE_FOOTPRINT*>(footprint)->Footprint;
    try {
        std::thread([s = std::move(s)] {
            SetThreadDescription(GetCurrentThread(), L"vicious-screenshot");
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            std::string error;
            try {
                if (const std::string name = saved(s, error); !name.empty()) {
                    logf(Level::Info, TARGET, "screenshot saved: screenshots\\{}", name);
                    vicious_gpu_note_said("Screenshot saved", name.c_str(), "in the screenshots folder");
                    return;
                }
            } catch (const std::exception& e) {
                error = e.what();
            }
            logf(Level::Warn, TARGET, "screenshot not saved: {}", error);
            vicious_gpu_note_warning("The screenshot was not saved", error.c_str());
        }).detach();
    } catch (const std::exception& e) {
        logf(Level::Warn, TARGET, "screenshot not saved; no thread for it: {}", e.what());
    }
}

}  // extern "C"
