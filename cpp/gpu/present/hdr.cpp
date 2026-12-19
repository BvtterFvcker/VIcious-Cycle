// HDR10 output (the `hdr` setting, off unless set; VICIOUS_HDR at the launch).
//
// The title asks once, at its start, whether the display is in HDR mode
// (cpp\hle\display.cpp). With the setting on and a Windows screen in HDR
// (an output whose colour space is ST 2084 over BT.2020), the answer is yes,
// with that screen's luminance for the title's tone mapping: the title then
// renders its picture for an HDR10 screen, ten bits a channel in PQ, and the
// swap chain is told so (its colour space and HDR10 metadata). Anything
// else, and with the setting off, the answer is no and the title renders SDR
// as always.
//
// Our own pictures over it (the interface plane where it is 8-bit, the
// settings menu, the notices) are SDR colours: on an HDR10 swap chain they
// are drawn in PQ with their white at paper_white nits (planes.cpp,
// overlay.cpp); a plain 10-bit code would put white at 10,000 nits.
#include "bridge/gpupresent.h"
#include "gpu/common.h"

#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <optional>
#include <vector>

namespace vicious::gpu::present {

namespace {

using Microsoft::WRL::ComPtr;

constexpr const char* TARGET = "vicious_gpu::hdr";

// Our SDR pictures' white on an HDR10 screen (nits; the shader in
// cpp\gpu\resource\planes.cpp is given the same number): the hdr_menu
// setting's, 203 unless set.
std::atomic<double> paper_white{203.0};
// The hdr_peak and hdr_black settings (0: the screen's own).
std::atomic<double> peak_asked{0.0}, black_asked{0.0};

std::atomic<bool> wanted{false};
std::atomic<bool> told{false};
std::atomic<bool> active{false};

// The screen to go by: the first output of any card in HDR mode; none if no
// output is.
std::optional<DXGI_OUTPUT_DESC1> hdr_output() {
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return std::nullopt;
    for (UINT a = 0;; ++a) {
        ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(a, &adapter) == DXGI_ERROR_NOT_FOUND) break;
        for (UINT o = 0;; ++o) {
            ComPtr<IDXGIOutput> output;
            if (adapter->EnumOutputs(o, &output) == DXGI_ERROR_NOT_FOUND) break;
            ComPtr<IDXGIOutput6> six;
            DXGI_OUTPUT_DESC1 d{};
            if (SUCCEEDED(output.As(&six)) && SUCCEEDED(six->GetDesc1(&d)) &&
                d.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020)
                return d;
        }
    }
    return std::nullopt;
}

// The screen's luminance for the title: least, most, most over the whole
// screen (nits), found once; none with the setting off or no screen in HDR.
const std::optional<std::array<float, 3>>& display() {
    static std::optional<std::array<float, 3>> found;
    static std::once_flag once;
    std::call_once(once, [] {
        if (!wanted.load(std::memory_order_relaxed)) return;
        const std::optional<DXGI_OUTPUT_DESC1> d = hdr_output();
        if (!d) {
            logf(Level::Info, TARGET, "HDR: asked for, but no screen is in HDR mode in Windows: the game renders SDR");
            return;
        }
        const auto fine = [](float v, float least) { return std::isfinite(v) && v > least; };
        const float peak = float(peak_asked.load(std::memory_order_relaxed));
        const float black = float(black_asked.load(std::memory_order_relaxed));
        const float low = black > 0.0f ? black : fine(d->MinLuminance, 0.0f) ? d->MinLuminance : 0.001f;
        const float high = peak > 0.0f ? peak : fine(d->MaxLuminance, 100.0f) ? d->MaxLuminance : 1000.0f;
        const float full = fine(d->MaxFullFrameLuminance, 100.0f) ? std::min(d->MaxFullFrameLuminance, high) : high;
        found = std::array<float, 3>{low, high, full};
        logf(Level::Info, TARGET, "HDR: the screen is in HDR mode: {:.3f} to {:.0f} nits ({:.0f} over the whole screen)",
             low, high, full);
    });
    return found;
}

// ST 2084's inverse EOTF: nits (0 to 10,000) to the 0..1 PQ signal.
double pq(double nits) {
    constexpr double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0;
    constexpr double c1 = 3424.0 / 4096.0, c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
    const double y = std::isfinite(nits) ? std::clamp(nits, 0.0, 10000.0) / 10000.0 : 0.0;
    const double p = std::pow(y, m1);
    return std::pow((c1 + c2 * p) / (1.0 + c3 * p), m2);
}

uint32_t hdr_word(uint8_t r, uint8_t g, uint8_t b) {
    // Linear BT.709 to linear BT.2020.
    static constexpr double M[3][3] = {
        {0.6274039, 0.3292830, 0.0433131},
        {0.0690973, 0.9195404, 0.0113623},
        {0.0163914, 0.0880133, 0.8955953},
    };
    static const std::array<double, 256> linear = [] {
        std::array<double, 256> t{};
        for (int i = 0; i < 256; ++i) t[size_t(i)] = std::pow(double(i) / 255.0, 2.2);
        return t;
    }();
    // The ten-bit PQ code of a linear value 0..1 (white at paper_white), in
    // 4,096 steps: a panel's every pixel is one of these.
    static const std::array<uint16_t, 4097> code = [] {
        std::array<uint16_t, 4097> t{};
        const double white = paper_white.load(std::memory_order_relaxed);
        for (size_t i = 0; i < t.size(); ++i) t[i] = uint16_t(std::lround(pq(double(i) / 4096.0 * white) * 1023.0));
        return t;
    }();
    const double l[3] = {linear[r], linear[g], linear[b]};
    uint32_t out = 3u << 30;
    for (int c = 0; c < 3; ++c) {
        const double v = std::clamp(M[c][0] * l[0] + M[c][1] * l[1] + M[c][2] * l[2], 0.0, 1.0);
        out |= uint32_t(code[size_t(std::lround(v * 4096.0))]) << (10 * c);
    }
    return out;
}

void hdr_swap_chain(IDXGISwapChain3* swap_chain, DXGI_FORMAT format) {
    active.store(false, std::memory_order_relaxed);
    vicious_gpu_planes_hdr10(0);
    if (!told.load(std::memory_order_relaxed) || !swap_chain) return;
    if (format != DXGI_FORMAT_R10G10B10A2_UNORM) {
        logf(Level::Warn, TARGET, "HDR: the game's picture is not ten bits a channel (format {}); presented as SDR",
             int(format));
        return;
    }
    UINT support = 0;
    if (FAILED(swap_chain->CheckColorSpaceSupport(DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020, &support)) ||
        !(support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT) ||
        FAILED(swap_chain->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020))) {
        logf(Level::Warn, TARGET, "HDR: the swap chain refused HDR10; presented as SDR");
        return;
    }
    active.store(true, std::memory_order_relaxed);
    vicious_gpu_planes_hdr10(1);
    const std::optional<std::array<float, 3>>& d = display();
    ComPtr<IDXGISwapChain4> four;
    if (d && SUCCEEDED(swap_chain->QueryInterface(IID_PPV_ARGS(&four)))) {
        const auto xy = [](double x, double y) {
            return std::array<UINT16, 2>{UINT16(std::lround(x * 50000.0)), UINT16(std::lround(y * 50000.0))};
        };
        DXGI_HDR_METADATA_HDR10 m{};
        const auto put = [](UINT16 (&to)[2], std::array<UINT16, 2> v) { to[0] = v[0], to[1] = v[1]; };
        put(m.RedPrimary, xy(0.708, 0.292));
        put(m.GreenPrimary, xy(0.170, 0.797));
        put(m.BluePrimary, xy(0.131, 0.046));
        put(m.WhitePoint, xy(0.3127, 0.3290));
        m.MaxMasteringLuminance = UINT(std::lround((*d)[1]));
        m.MinMasteringLuminance = UINT(std::lround(std::min((*d)[0], 1.0f) * 10000.0f));
        m.MaxContentLightLevel = UINT16(std::lround(std::min((*d)[1], 10000.0f)));
        m.MaxFrameAverageLightLevel = UINT16(std::lround(std::min((*d)[2], 10000.0f)));
        four->SetHDRMetaData(DXGI_HDR_METADATA_TYPE_HDR10, sizeof m, &m);
    }
    logf(Level::Info, TARGET, "HDR: the swap chain presents HDR10 (PQ, BT.2020); our pictures' white at {:.0f} nits",
         paper_white.load(std::memory_order_relaxed));
}

}  // namespace

}  // namespace vicious::gpu::present

using namespace vicious::gpu::present;

extern "C" {

void vicious_gpu_hdr_want(int32_t on) { wanted.store(on != 0, std::memory_order_relaxed); }

void vicious_gpu_hdr_levels(int32_t which, double nits) {
    if (!std::isfinite(nits) || nits < 0.0 || nits > 10000.0) return;
    if (which == 0) peak_asked.store(nits, std::memory_order_relaxed);
    if (which == 1) black_asked.store(nits, std::memory_order_relaxed);
    if (which == 2) {
        const double white = nits > 0.0 ? nits : 203.0;
        paper_white.store(white, std::memory_order_relaxed);
        vicious_gpu_planes_white(white);
    }
}

int32_t vicious_gpu_hdr_display(float out[3]) {
    const std::optional<std::array<float, 3>>& d = display();
    if (!d) return 0;
    out[0] = (*d)[0];
    out[1] = (*d)[1];
    out[2] = (*d)[2];
    told.store(true, std::memory_order_relaxed);
    return 1;
}

int32_t vicious_gpu_hdr_told(void) { return told.load(std::memory_order_relaxed) ? 1 : 0; }

int32_t vicious_gpu_hdr_active(void) { return active.load(std::memory_order_relaxed) ? 1 : 0; }

uint32_t vicious_gpu_hdr_word(uint8_t r, uint8_t g, uint8_t b) { return hdr_word(r, g, b); }

void vicious_gpu_hdr_swap_chain(void* swap_chain, int32_t format) {
    hdr_swap_chain(static_cast<IDXGISwapChain3*>(swap_chain), DXGI_FORMAT(format));
}

}  // extern "C"
