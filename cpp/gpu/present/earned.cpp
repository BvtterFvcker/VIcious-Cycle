// The box an earned achievement shows in: it slides up in the bottom right
// corner of the picture, stays a few seconds and slides down again
// (show_low, overlay.cpp); several earned together wait their turn. In it
// the achievement's icon, its name and how it was earned, and how many are
// earned so far, in the launcher's colours with the logo's snake behind the
// text. Drawn once, with Direct2D and DirectWrite, on the overlay's drawing
// thread; without them the overlay's own letters are used.
#include <windows.h>
#include <objbase.h>

#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <mutex>
#include <string>
#include <utility>

#include "bridge/gpupresent.h"
#include "gpu/common.h"
#include "gpu/present/overlay.h"

namespace vicious::gpu::present {
namespace {

using Microsoft::WRL::ComPtr;

constexpr std::string_view TARGET = "vicious_gpu::earned";

// The box and its icon in pixels of a 96 DPI monitor.
constexpr float WIDE = 400, TALL = 100, ICON = 72, PAD = 14;
// Boxes kept waiting at most; one more is not shown.
constexpr size_t MOST = 64;

struct Earned {
    std::string heading, name, how, count;
    std::wstring icon, mark;
};

std::mutex LOCK;
std::deque<Earned> WAITING;
bool SHOWING = false;
// Whether one shows or waits: the one thing a frame reads while none does.
std::atomic<bool> ANY{false};

std::wstring wide(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(std::max(n, 0)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

D2D1_COLOR_F rgba(uint32_t rgb, float a = 1.0f) { return D2D1::ColorF(rgb, a); }
// The launcher's neon, its accent and its texts.
constexpr uint32_t PURPLE = 0x9D4EDD, PINK = 0xFF2E97, CYAN = 0x00E5FF, WHITE = 0xFFFFFF, SOFT = 0xC8C8D6, NIGHT = 0x0B0618,
                   DUSK = 0x2A1250;

struct Com {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~Com() {
        if (SUCCEEDED(hr)) CoUninitialize();
    }
};

class Painter {
public:
    // The box at `k` pixels for one; no pixels where something it needs is missing.
    Picture draw(const Earned& e, float k) {
        Picture out;
        const uint32_t width = uint32_t(std::lround(WIDE * k)), height = uint32_t(std::lround(TALL * k));
        ComPtr<IWICBitmap> bitmap;
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_.GetAddressOf())) ||
            FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown**>(dw_.GetAddressOf()))) ||
            FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic_))) ||
            FAILED(wic_->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap)) ||
            FAILED(d2d_->CreateWicBitmapRenderTarget(
                bitmap.Get(),
                D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                             D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96),
                &rt_)))
            return out;
        rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        const float w = float(width), h = float(height);
        rt_->BeginDraw();
        rt_->FillRectangle(D2D1::RectF(0, 0, w, h), gradient(0, 0, w, h, DUSK, NIGHT, NIGHT).Get());
        // The snake, cut by the box, behind the text.
        const float snake = 210 * k;
        if (auto mark = picture(e.mark, uint32_t(snake)))
            rt_->DrawBitmap(mark.Get(), D2D1::RectF(w - snake * 0.78f, (h - snake) / 2, w + snake * 0.22f, (h + snake) / 2), 0.30f);
        // The neon edge, and a line of it round the box.
        const auto neon = gradient(0, 0, 0, h, CYAN, PURPLE, PINK);
        rt_->DrawRectangle(D2D1::RectF(0.5f * k, 0.5f * k, w - 0.5f * k, h - 0.5f * k), brush(PURPLE, 0.75f).Get(), k);
        rt_->FillRectangle(D2D1::RectF(0, 0, 4 * k, h), neon.Get());
        // The icon (it has its own frame).
        const float x = (PAD + 4) * k, y = (h - ICON * k) / 2;
        const auto icon = picture(e.icon, uint32_t(std::lround(ICON * k)));
        if (icon)
            rt_->DrawBitmap(icon.Get(), D2D1::RectF(x, y, x + ICON * k, y + ICON * k));
        // The heading with the count at its right, the name, and how.
        const float left = icon ? x + (ICON + PAD) * k : x, right = w - PAD * k;
        const float all = right - left;
        const auto heading = text(e.heading, 12 * k, DWRITE_FONT_WEIGHT_SEMI_BOLD, all, false);
        const auto count = text(e.count, 12 * k, DWRITE_FONT_WEIGHT_NORMAL, all, false);
        const auto name = text(e.name, 17.5f * k, DWRITE_FONT_WEIGHT_SEMI_BOLD, all, false);
        const auto how = text(e.how, 12.5f * k, DWRITE_FONT_WEIGHT_NORMAL, all, true);
        if (!heading || !count || !name || !how) {
            rt_->EndDraw();
            return out;
        }
        count->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        const float how_tall = e.how.empty() ? 0 : tall(how.Get());
        float at = (h - tall(heading.Get()) - tall(name.Get()) - how_tall) / 2;
        put(heading.Get(), left, at, CYAN);
        put(count.Get(), left, at, SOFT);
        put(name.Get(), left, at += tall(heading.Get()), WHITE);
        put(how.Get(), left, at + tall(name.Get()), SOFT);
        if (FAILED(rt_->EndDraw())) return out;
        rt_.Reset();
        ComPtr<IWICBitmapLock> lock;
        const WICRect whole{0, 0, INT(width), INT(height)};
        UINT stride = 0, size = 0;
        BYTE* data = nullptr;
        if (FAILED(bitmap->Lock(&whole, WICBitmapLockRead, &lock)) || FAILED(lock->GetStride(&stride)) ||
            FAILED(lock->GetDataPointer(&size, &data)) || !data)
            return out;
        // (The box is opaque: its colours are straight.)
        out.pixels.resize(size_t(width) * height);
        for (uint32_t r = 0; r < height; ++r)
            for (uint32_t c = 0; c < width; ++c) {
                const BYTE* p = data + size_t(r) * stride + size_t(c) * 4;
                out.pixels[size_t(r) * width + c] = Rgb{p[2], p[1], p[0]};
            }
        out.width = width;
        out.height = height;
        return out;
    }

private:
    ComPtr<ID2D1SolidColorBrush> brush(uint32_t rgb, float a = 1.0f) {
        ComPtr<ID2D1SolidColorBrush> b;
        rt_->CreateSolidColorBrush(rgba(rgb, a), &b);
        return b;
    }
    ComPtr<ID2D1LinearGradientBrush> gradient(float x0, float y0, float x1, float y1, uint32_t a, uint32_t b, uint32_t c) {
        const D2D1_GRADIENT_STOP stops[3] = {{0, rgba(a)}, {0.5f, rgba(b)}, {1, rgba(c)}};
        ComPtr<ID2D1GradientStopCollection> kept;
        ComPtr<ID2D1LinearGradientBrush> g;
        if (SUCCEEDED(rt_->CreateGradientStopCollection(stops, 3, &kept)))
            rt_->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(x0, y0), D2D1::Point2F(x1, y1)), kept.Get(), &g);
        return g;
    }
    // One line cut with an ellipsis at `limit`, or two lines of text broken at it.
    ComPtr<IDWriteTextLayout> text(const std::string& s, float size, DWRITE_FONT_WEIGHT weight, float limit, bool wraps) {
        ComPtr<IDWriteTextFormat> f;
        ComPtr<IDWriteTextLayout> l;
        const std::wstring t = wide(s);
        if (FAILED(dw_->CreateTextFormat(L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size,
                                         L"en-us", &f)) ||
            FAILED(dw_->CreateTextLayout(t.c_str(), UINT32(t.size()), f.Get(), limit, wraps ? size * 2.8f : size * 2, &l)))
            return nullptr;
        l->SetWordWrapping(wraps ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> sign;
        dw_->CreateEllipsisTrimmingSign(f.Get(), &sign);
        l->SetTrimming(&trim, sign.Get());
        return l;
    }
    static float tall(IDWriteTextLayout* l) {
        DWRITE_TEXT_METRICS m{};
        return SUCCEEDED(l->GetMetrics(&m)) ? std::min(m.height, m.layoutHeight) : 0;
    }
    void put(IDWriteTextLayout* l, float x, float y, uint32_t rgb) {
        rt_->DrawTextLayout(D2D1::Point2F(x, y), l, brush(rgb).Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    // A picture file at `side` x `side`.
    ComPtr<ID2D1Bitmap> picture(const std::wstring& file, uint32_t side) {
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> plain;
        ComPtr<IWICBitmapScaler> sized;
        ComPtr<ID2D1Bitmap> b;
        if (file.empty() || side == 0 ||
            FAILED(wic_->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
            FAILED(decoder->GetFrame(0, &frame)) || FAILED(wic_->CreateFormatConverter(&plain)) ||
            FAILED(plain->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                     WICBitmapPaletteTypeCustom)) ||
            FAILED(wic_->CreateBitmapScaler(&sized)) ||
            FAILED(sized->Initialize(plain.Get(), side, side, WICBitmapInterpolationModeFant)) ||
            FAILED(rt_->CreateBitmapFromWicBitmap(sized.Get(), nullptr, &b)))
            return nullptr;
        return b;
    }

    ComPtr<ID2D1Factory> d2d_;
    ComPtr<IDWriteFactory> dw_;
    ComPtr<IWICImagingFactory> wic_;
    ComPtr<ID2D1RenderTarget> rt_;
};

Picture painted(const Earned& e, float k) {
    {
        const Com com;
        Painter painter;
        if (Picture p = painter.draw(e, k); !p.pixels.empty()) return p;
    }
    logf(Level::Warn, TARGET, "achievement box: no Direct2D, DirectWrite or WIC to draw it with; drawn with the overlay's own letters");
    Panel p;
    for (const auto& [text, tone] : {std::pair{e.heading, Tone::Now}, {e.name, Tone::Heading}, {e.how, Tone::Text}}) {
        if (text.empty()) continue;
        p.columns = std::max(p.columns, uint16_t(std::min<size_t>(chars(text).size() + 2, 60)));
        p.rows.push_back(Row{{}, {Span{1, text, tone}}});
    }
    return draw_panel(p, uint32_t(std::lround(96 * k)));
}

}  // namespace

void earned_box() {
    if (!ANY.load(std::memory_order_acquire)) return;
    std::lock_guard held(LOCK);
    if (SHOWING) {
        if (!low_over()) return;
        hide_low();
        SHOWING = false;
    }
    if (WAITING.empty()) {
        ANY.store(false, std::memory_order_release);
        return;
    }
    show_low([e = std::move(WAITING.front())](float k) { return painted(e, k); });
    WAITING.pop_front();
    SHOWING = true;
}

}  // namespace vicious::gpu::present

extern "C" void vicious_gpu_note_earned(const char* name, const char* how, const char* count, const wchar_t* icon,
                                        const wchar_t* mark) {
    using namespace vicious::gpu::present;
    if (!name || !how || !count || !icon || !mark) return;
    std::lock_guard held(LOCK);
    if (WAITING.size() >= MOST) return;
    WAITING.push_back(Earned{"Achievement unlocked", name, how, count, icon, mark});
    ANY.store(true, std::memory_order_release);
}
extern "C" void vicious_gpu_note_said(const char* heading, const char* what, const char* more) {
    using namespace vicious::gpu::present;
    if (!heading || !what || !more) return;
    std::lock_guard held(LOCK);
    if (WAITING.size() >= MOST) return;
    WAITING.push_back(Earned{heading, what, more, {}, {}, {}});
    ANY.store(true, std::memory_order_release);
}
extern "C" void vicious_gpu_note_warning(const char* what, const char* todo) {
    using namespace vicious::gpu::present;
    if (!what || !todo) return;
    std::lock_guard held(LOCK);
    WAITING.push_front(Earned{"Warning", what, todo, {}, {}, {}});
    ANY.store(true, std::memory_order_release);
}
