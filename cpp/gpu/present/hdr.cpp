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
// With the hdr_windows setting on too (off unless set) and no screen in HDR
// mode, the main screen is put in it at that question and back at the run's
// end. A mark in the data folder names the screen meanwhile: after a run that
// was cut short, the next one puts it back.
//
// Our own pictures over it (the interface plane where it is 8-bit, the
// settings menu, the notices) are SDR colours: on an HDR10 swap chain they
// are drawn in PQ with their white at paper_white nits (planes.cpp,
// overlay.cpp); a plain 10-bit code would put white at 10,000 nits.
#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "core/paths.h"
#include "gpu/common.h"
#include "gpu/screens.h"

#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace vicious::gpu::present {

namespace {

using Microsoft::WRL::ComPtr;

constexpr const char* TARGET = "vicious_gpu::hdr";

// Our SDR pictures' white on an HDR10 screen (nits; the shader in
// cpp\gpu\resource\planes.cpp is given the same number): the hdr_menu
// setting's, else the white Windows gives ordinary windows on that screen (its
// SDR brightness slider), 203 where it does not say.
std::atomic<double> paper_white{203.0};
std::atomic<bool> white_asked{false};
// The hdr_peak and hdr_black settings (0: the screen's own).
std::atomic<double> peak_asked{0.0}, black_asked{0.0};

std::atomic<bool> wanted{false};
std::atomic<bool> windows_too{false};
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

// ---- Windows' HDR mode for the run ----

// A connected screen as Windows' display settings know it; its name stays the
// same over restarts.
struct Screen {
    LUID adapter{};
    UINT32 id = 0;
    std::string name;
    bool main = false;
};

std::vector<Screen> screens() {
    MONITORINFOEXW primary{};
    primary.cbSize = sizeof primary;
    GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &primary);
    std::vector<Screen> out;
    for (const DISPLAYCONFIG_PATH_INFO& p : screen_paths()) {
        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
        target.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof target, p.targetInfo.adapterId, p.targetInfo.id};
        if (DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS || target.monitorDevicePath[0] == 0) continue;
        Screen s{p.targetInfo.adapterId, p.targetInfo.id, {}, false};
        for (const wchar_t* c = target.monitorDevicePath; *c != 0; ++c) s.name += *c > 0x20 && *c < 0x7f ? char(*c) : '?';
        s.main = screen_shows(p, primary.szDevice);
        out.push_back(std::move(s));
    }
    return out;
}

// Whether a screen can show HDR, and whether it is switched on for it. From
// Windows 11 24H2 on HDR has a question and a switch of its own
// (DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2, DISPLAYCONFIG_SET_HDR_STATE);
// before it, they are advanced colour's.
struct State {
    bool can = false, on = false, own = false;
};

State state_of(const Screen& s) {
    struct {
        DISPLAYCONFIG_DEVICE_INFO_HEADER header;
        UINT32 value, encoding, bits, mode;
    } own{};
    static_assert(sizeof own == 36);
    own.header = {DISPLAYCONFIG_DEVICE_INFO_TYPE(15), sizeof own, s.adapter, s.id};
    if (DisplayConfigGetDeviceInfo(&own.header) == ERROR_SUCCESS)
        return {(own.value & 0x10) != 0, (own.value & 0x20) != 0, true};
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO colour{};
    colour.header = {DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO, sizeof colour, s.adapter, s.id};
    if (DisplayConfigGetDeviceInfo(&colour.header) != ERROR_SUCCESS) return {};
    return {(colour.value & 1) != 0, (colour.value & 2) != 0, false};
}

// The white of ordinary windows on the first screen in HDR mode, in nits.
std::optional<double> windows_white() {
    for (const Screen& s : screens()) {
        if (!state_of(s).on) continue;
        DISPLAYCONFIG_SDR_WHITE_LEVEL level{};
        level.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, sizeof level, s.adapter, s.id};
        // (In thousandths of 80 nits.)
        if (DisplayConfigGetDeviceInfo(&level.header) == ERROR_SUCCESS && level.SDRWhiteLevel != 0)
            return std::clamp(level.SDRWhiteLevel * 0.08, 80.0, 480.0);
    }
    return std::nullopt;
}

bool switch_hdr(const Screen& s, const State& now, bool on) {
    // (HDR's own switch has the same form.)
    DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE to{};
    static_assert(sizeof to == 24);
    to.header = {now.own ? DISPLAYCONFIG_DEVICE_INFO_TYPE(16) : DISPLAYCONFIG_DEVICE_INFO_SET_ADVANCED_COLOR_STATE,
                 sizeof to, s.adapter, s.id};
    to.value = on ? 1 : 0;
    return DisplayConfigSetDeviceInfo(&to.header) == ERROR_SUCCESS;
}

// The mark: the name of the screen a run put in HDR mode; none without a
// data folder.
std::filesystem::path mark_path() {
    const std::filesystem::path dir = core::data_folder().value_or(std::filesystem::path());
    return dir.empty() ? dir : dir / L"windows-hdr.txt";
}

std::string marked() {
    std::string name;
    if (const std::filesystem::path path = mark_path(); !path.empty()) {
        std::ifstream f(path, std::ios::binary);
        std::getline(f, name);
    }
    return name;
}

// The marked screen out of HDR mode again. The mark stays where the screen is
// not connected or Windows refuses, for the next start.
void put_back() {
    const std::string name = marked();
    if (name.empty()) return;
    for (const Screen& s : screens()) {
        if (s.name != name) continue;
        const State now = state_of(s);
        if (now.on && !switch_hdr(s, now, false)) {
            logf(Level::Warn, TARGET, "HDR: Windows did not take the screen out of HDR mode; the next start tries again");
            return;
        }
        std::error_code ec;
        std::filesystem::remove(mark_path(), ec);
        logf(Level::Info, TARGET, "HDR: the screen is out of HDR mode again in Windows");
        return;
    }
}

void put_back_at_exit() {
    vicious_gpu_on_exit([] {
        try {
            put_back();
        } catch (...) {
        }
    });
}

// Before the title is told its display mode: a screen left in HDR mode by a
// run that was cut short is put back, or is this run's where it asks for the
// same; with both settings on and no screen in HDR mode, the main one is put
// in it.
void windows_hdr() {
    const bool asked = wanted.load(std::memory_order_relaxed) && windows_too.load(std::memory_order_relaxed);
    if (!marked().empty()) {
        if (asked && hdr_output()) {
            put_back_at_exit();
            return;
        }
        put_back();
    }
    if (!asked || hdr_output()) return;
    for (const Screen& s : screens()) {
        if (!s.main) continue;
        const State now = state_of(s);
        if (!now.can || now.on) {
            logf(Level::Info, TARGET, "HDR: the main screen {} in Windows",
                 now.can ? "is switched to HDR but does not show it" : "has no HDR mode");
            return;
        }
        const std::filesystem::path path = mark_path();
        std::error_code ec;
        if (!path.empty()) std::filesystem::create_directories(path.parent_path(), ec);
        bool written = false;
        if (!path.empty()) {
            std::ofstream f(path, std::ios::binary | std::ios::trunc);
            f << s.name << "\n";
            f.close();
            written = !f.fail();
        }
        if (!written) {
            logf(Level::Warn, TARGET, "HDR: Windows' HDR mode is not switched on: the mark to put it back by was not written");
            return;
        }
        // The screen changes its mode after the call; until it has, no output
        // says HDR.
        bool shown = false;
        if (switch_hdr(s, now, true)) {
            for (int i = 0; i < 30 && !(shown = hdr_output().has_value()); ++i) Sleep(100);
        }
        if (!shown) {
            logf(Level::Warn, TARGET, "HDR: Windows did not put the main screen in HDR mode");
            put_back();
            return;
        }
        put_back_at_exit();
        logf(Level::Info, TARGET, "HDR: the main screen is put in HDR mode in Windows until the game ends");
        return;
    }
}

// The screen's luminance for the title: least, most, most over the whole
// screen (nits), found once; none with the setting off or no screen in HDR.
const std::optional<std::array<float, 3>>& display() {
    static std::optional<std::array<float, 3>> found;
    static std::once_flag once;
    std::call_once(once, [] {
        try {
            windows_hdr();
        } catch (...) {
        }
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
    if (!white_asked.load(std::memory_order_relaxed)) {
        // (Once: the letters' colours are worked out with it.)
        static const double white = windows_white().value_or(203.0);
        paper_white.store(white, std::memory_order_relaxed);
        vicious_gpu_planes_white(white);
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

void vicious_gpu_hdr_windows(int32_t on) { windows_too.store(on != 0, std::memory_order_relaxed); }

void vicious_gpu_hdr_levels(int32_t which, double nits) {
    if (!std::isfinite(nits) || nits < 0.0 || nits > 10000.0) return;
    if (which == 0) peak_asked.store(nits, std::memory_order_relaxed);
    if (which == 1) black_asked.store(nits, std::memory_order_relaxed);
    if (which == 2) {
        white_asked.store(nits > 0.0, std::memory_order_relaxed);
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
