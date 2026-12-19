// The settings menu's panel (F3, cpp\hle\options\options_menu.cpp): laid out
// and drawn with Direct2D and DirectWrite on a thread of its own, into a
// picture the size of the back buffer (premultiplied BGRA: the panel, and the
// game dimmed around it), and laid over the frame at each present by the
// planes' blending pass (cpp\gpu\resource\planes.cpp). The picture is drawn
// again only when the menu changes or the output's size does; between
// changes a present draws the kept picture, so an open menu costs one
// full-screen draw a frame. Drawn after the frame's capture: a saved frame
// never has the menu in it.
//
// The menu's places for the mouse (tabs, rows, the rows' arrows, the hints
// at the bottom) are kept with the picture, in parts of its size, so a point
// of the window's client area (the picture is stretched over all of it) says
// what is under it.
#include <windows.h>
#include <ole2.h>

#include <d2d1.h>
#include <d3d12.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuresource.h"
#include "gpu/common.h"

namespace vicious::gpu::present {
namespace {


using Microsoft::WRL::ComPtr;

constexpr std::string_view TARGET = "vicious_gpu::menu";

// The host memory account's pool of the picture's texture and its uploads
// (memory::Pool::Upload).
constexpr size_t POOL_UPLOAD = 9;

// ---- the menu as the settings side gave it ----

struct Row {
    uint8_t kind = 0, flags = 0, when = 0, impact = 0;
    std::wstring label, value;
};
struct Prompt {
    uint8_t action = 0, style = 0;
    std::wstring glyph, text;
};
struct Model {
    std::vector<std::wstring> tabs;
    size_t tab = 0;
    std::vector<Row> rows;
    size_t cursor = 0, top = 0;
    std::wstring title, about, cost, effect, note, banner, version;
    std::vector<Prompt> prompts;
    uint8_t impact = 0, when = 0;
    bool pad = false;
};

std::wstring wide(const vicious_gpu_menu_text_t& t) {
    if (!t.text || t.len == 0) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, t.text, int(t.len), nullptr, 0);
    std::wstring w(size_t(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, t.text, int(t.len), w.data(), n);
    return w;
}

Model model_of(const vicious_gpu_menu_t& m) {
    Model o;
    for (size_t i = 0; i < m.tab_count; ++i) o.tabs.push_back(wide(m.tabs[i]));
    o.tab = m.tab;
    for (size_t i = 0; i < m.row_count; ++i) {
        const vicious_gpu_menu_row_t& r = m.rows[i];
        o.rows.push_back(Row{r.kind, r.flags, r.when, r.impact, wide(r.label), wide(r.value)});
    }
    o.cursor = m.cursor;
    o.top = m.top;
    o.title = wide(m.title);
    o.about = wide(m.about);
    o.cost = wide(m.cost);
    o.effect = wide(m.effect);
    o.note = wide(m.note);
    o.banner = wide(m.banner);
    o.version = wide(m.version);
    for (size_t i = 0; i < m.prompt_count; ++i) {
        const vicious_gpu_menu_prompt_t& p = m.prompts[i];
        o.prompts.push_back(Prompt{p.action, p.style, wide(p.glyph), wide(p.text)});
    }
    o.impact = m.impact;
    o.when = m.when;
    o.pad = m.pad != 0;
    return o;
}

// ---- a drawn picture ----

// A place for the mouse, in parts of the picture (0 to 1 across and down).
struct Area {
    float left = 0, top = 0, right = 0, bottom = 0;
    int32_t kind = 0, index = 0;
};

struct Picture {
    uint64_t number = 0;
    uint32_t width = 0, height = 0;
    // Rows of width * 4 bytes, premultiplied BGRA.
    std::vector<uint8_t> pixels;
    std::vector<Area> areas;
    // Rows the list had room for, and the first one shown.
    uint32_t fit = 0;
    size_t top = 0;
};

std::mutex LOCK;
std::condition_variable WAKE;
std::optional<Model> MODEL;
uint64_t MODEL_NUMBER = 0;
std::pair<uint32_t, uint32_t> WANTED{0, 0};
std::shared_ptr<const Picture> DRAWN;
bool WORKER = false;
std::atomic<bool> SHOWN{false};
std::atomic<uint32_t> FIT{0};

// ---- drawing (the menu's thread) ----

// The menu's colours (straight alpha).
D2D1_COLOR_F rgba(uint32_t rgb, float a = 1.0f) {
    return D2D1::ColorF(float((rgb >> 16) & 0xFF) / 255.0f, float((rgb >> 8) & 0xFF) / 255.0f, float(rgb & 0xFF) / 255.0f, a);
}
// The launcher's: its neon (purple into pink), the purple glow, the cyan
// accent, the text, the pale cyan of values, the lavender of its tags, the
// sunset.
constexpr uint32_t PURPLE = 0x9D4EDD, PINK = 0xFF2E97, GLOW = 0xB026FF, CYAN = 0x00E5FF, TEXT = 0xE8E8F0,
                   DIM = 0x9A9AAE, VALUE = 0x9FF5FF, LAVENDER = 0xE0AAFF, SUNSET = 0xFF2E4D;

class Painter {
public:
    bool ready() {
        if (d2d_ && dw_ && wic_) return true;
        if (tried_) return false;
        tried_ = true;
        HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_.GetAddressOf());
        if (SUCCEEDED(hr))
            hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                     reinterpret_cast<IUnknown**>(dw_.GetAddressOf()));
        if (SUCCEEDED(hr))
            hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic_));
        if (FAILED(hr)) {
            logf(Level::Warn, TARGET, "settings menu: no Direct2D, DirectWrite or WIC to draw it with; it is not shown error=0x{:08X}",
                 uint32_t(hr));
            d2d_.Reset();
            dw_.Reset();
            wic_.Reset();
            return false;
        }
        return true;
    }

    std::shared_ptr<Picture> draw(const Model& m, uint32_t width, uint32_t height);

private:
    struct Fonts {
        float k = 0;
        std::map<std::pair<int, int>, ComPtr<IDWriteTextFormat>> made;
    };

    IDWriteTextFormat* font(float size, DWRITE_FONT_WEIGHT weight) {
        const std::pair<int, int> key{int(std::lround(size * 4.0f)), int(weight)};
        auto it = fonts_.made.find(key);
        if (it != fonts_.made.end()) return it->second.Get();
        ComPtr<IDWriteTextFormat> f;
        if (FAILED(dw_->CreateTextFormat(L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         size, L"en-us", &f)))
            return nullptr;
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        return fonts_.made.emplace(key, f).first->second.Get();
    }

    // A laid-out text: `wrap` wide (0: one line, cut with an ellipsis at
    // `limit` if one is given).
    ComPtr<IDWriteTextLayout> layout(const std::wstring& text, IDWriteTextFormat* f, float limit, bool wrap) {
        ComPtr<IDWriteTextLayout> l;
        if (!f) return l;
        if (FAILED(dw_->CreateTextLayout(text.c_str(), UINT32(text.size()), f, limit > 0 ? limit : 100000.0f, 10000.0f, &l)))
            return l;
        l->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        if (!wrap && limit > 0) {
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            ComPtr<IDWriteInlineObject> sign;
            dw_->CreateEllipsisTrimmingSign(f, &sign);
            l->SetTrimming(&trim, sign.Get());
        }
        return l;
    }

    static float width_of(IDWriteTextLayout* l) {
        DWRITE_TEXT_METRICS t{};
        if (!l || FAILED(l->GetMetrics(&t))) return 0;
        return t.widthIncludingTrailingWhitespace;
    }
    static float height_of(IDWriteTextLayout* l) {
        DWRITE_TEXT_METRICS t{};
        if (!l || FAILED(l->GetMetrics(&t))) return 0;
        return t.height;
    }

    ComPtr<ID2D1SolidColorBrush> brush(ID2D1RenderTarget* rt, D2D1_COLOR_F c) {
        ComPtr<ID2D1SolidColorBrush> b;
        rt->CreateSolidColorBrush(c, &b);
        return b;
    }

    ComPtr<ID2D1LinearGradientBrush> gradient(ID2D1RenderTarget* rt, D2D1_POINT_2F a, D2D1_POINT_2F b,
                                              std::initializer_list<D2D1_GRADIENT_STOP> stops) {
        ComPtr<ID2D1GradientStopCollection> c;
        ComPtr<ID2D1LinearGradientBrush> g;
        std::vector<D2D1_GRADIENT_STOP> s(stops);
        if (FAILED(rt->CreateGradientStopCollection(s.data(), UINT32(s.size()), &c))) return g;
        rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(a, b), c.Get(), &g);
        return g;
    }

    // Text in `box`, one line, vertically centred; `align` 0 left, 1 centre,
    // 2 right. Its width.
    float line(ID2D1RenderTarget* rt, const std::wstring& text, IDWriteTextFormat* f, D2D1_RECT_F box, ID2D1Brush* b,
               int align = 0) {
        auto l = layout(text, f, box.right - box.left, false);
        if (!l) return 0;
        l->SetTextAlignment(align == 0   ? DWRITE_TEXT_ALIGNMENT_LEADING
                            : align == 1 ? DWRITE_TEXT_ALIGNMENT_CENTER
                                         : DWRITE_TEXT_ALIGNMENT_TRAILING);
        const float h = height_of(l.Get());
        rt->DrawTextLayout(D2D1::Point2F(box.left, (box.top + box.bottom - h) / 2), l.Get(), b,
                           D2D1_DRAW_TEXT_OPTIONS_CLIP);
        return std::min(width_of(l.Get()), box.right - box.left);
    }

    // Wrapped text from (x, y), `width` wide: its height.
    float para(ID2D1RenderTarget* rt, const std::wstring& text, IDWriteTextFormat* f, float x, float y, float width,
               ID2D1Brush* b) {
        if (text.empty()) return 0;
        auto l = layout(text, f, width, true);
        if (!l) return 0;
        rt->DrawTextLayout(D2D1::Point2F(x, y), l.Get(), b);
        return height_of(l.Get());
    }

    // A small rounded label: its width.
    float chip(ID2D1RenderTarget* rt, const std::wstring& text, float x, float y, float k, D2D1_COLOR_F c) {
        IDWriteTextFormat* f = font(12.5f * k, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        auto l = layout(text, f, 0, false);
        const float w = width_of(l.Get()) + 18 * k, h = 24 * k;
        const D2D1_ROUNDED_RECT r = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), h / 2, h / 2);
        D2D1_COLOR_F fill = c;
        fill.a = 0.16f;
        rt->FillRoundedRectangle(r, brush(rt, fill).Get());
        D2D1_COLOR_F edge = c;
        edge.a = 0.55f;
        rt->DrawRoundedRectangle(r, brush(rt, edge).Get(), 1.0f * k);
        line(rt, text, f, D2D1::RectF(x, y, x + w, y + h), brush(rt, c).Get(), 1);
        return w;
    }

    // A key or button for a hint: a key cap (style 0), the pad's A, B, X, Y
    // (1 to 4) or another of its buttons (5). Its width.
    float cap(ID2D1RenderTarget* rt, const std::wstring& glyph, uint8_t style, float x, float cy, float k) {
        IDWriteTextFormat* f = font(13.0f * k, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        const float h = 26 * k;
        if (style >= 1 && style <= 4) {
            static constexpr uint32_t PAD[4] = {0x3DBA4E, 0xE0453A, 0x2F77D9, 0xE7B52C};
            const D2D1_ELLIPSE e = D2D1::Ellipse(D2D1::Point2F(x + h / 2, cy), h / 2, h / 2);
            rt->FillEllipse(e, brush(rt, rgba(PAD[style - 1])).Get());
            line(rt, glyph, f, D2D1::RectF(x, cy - h / 2, x + h, cy + h / 2), brush(rt, rgba(0xFFFFFF)).Get(), 1);
            return h;
        }
        auto l = layout(glyph, f, 0, false);
        const float w = std::max(h, width_of(l.Get()) + 16 * k);
        const D2D1_ROUNDED_RECT r = D2D1::RoundedRect(D2D1::RectF(x, cy - h / 2, x + w, cy + h / 2), 6 * k, 6 * k);
        if (style == 5) {
            rt->FillRoundedRectangle(r, brush(rt, rgba(PURPLE, 0.35f)).Get());
        } else {
            rt->FillRoundedRectangle(r, brush(rt, rgba(0xFFFFFF, 0.09f)).Get());
            rt->DrawRoundedRectangle(r, brush(rt, rgba(CYAN, 0.55f)).Get(), 1.0f * k);
        }
        line(rt, glyph, f, D2D1::RectF(x, cy - h / 2, x + w, cy + h / 2), brush(rt, rgba(0xFFFFFF)).Get(), 1);
        return w;
    }

    ComPtr<ID2D1Factory> d2d_;
    ComPtr<IDWriteFactory> dw_;
    ComPtr<IWICImagingFactory> wic_;
    bool tried_ = false;
    Fonts fonts_;
};

std::shared_ptr<Picture> Painter::draw(const Model& m, uint32_t width, uint32_t height) {
    auto pic = std::make_shared<Picture>();
    pic->width = width;
    pic->height = height;
    ComPtr<IWICBitmap> bitmap;
    if (FAILED(wic_->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap))) return nullptr;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f,
        96.0f);
    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(d2d_->CreateWicBitmapRenderTarget(bitmap.Get(), props, &rt))) return nullptr;
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    const float W = float(width), H = float(height);
    // The menu's unit: its sizes below are for a 900-pixel-high picture.
    const float k = std::max(0.55f, std::min(H / 900.0f, W / 1400.0f));
    if (fonts_.k != k) fonts_ = Fonts{k, {}};
    const auto area = [&](D2D1_RECT_F r, int32_t kind, int32_t index) {
        pic->areas.push_back(Area{r.left / W, r.top / H, r.right / W, r.bottom / H, kind, index});
    };

    rt->BeginDraw();
    // The game behind, dimmed.
    rt->Clear(rgba(0x0B0618, 0.55f));

    const float pw = std::min(1180 * k, W * 0.94f), ph = std::min(800 * k, H * 0.94f);
    const float x0 = std::floor((W - pw) / 2), y0 = std::floor((H - ph) / 2), x1 = x0 + pw, y1 = y0 + ph;
    const D2D1_RECT_F panel = D2D1::RectF(x0, y0, x1, y1);
    area(panel, VICIOUS_GPU_MENU_HIT_PANEL, 0);
    // A soft glow round the panel, then the panel and its edge.
    for (int i = 3; i >= 1; --i) {
        const float g = float(i) * 5 * k;
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x0 - g, y0 - g, x1 + g, y1 + g), 20 * k + g, 20 * k + g),
                                 brush(rt.Get(), rgba(GLOW, 0.06f * float(4 - i))).Get(), 6 * k);
    }
    const D2D1_ROUNDED_RECT shape = D2D1::RoundedRect(panel, 20 * k, 20 * k);
    rt->FillRoundedRectangle(shape, gradient(rt.Get(), D2D1::Point2F(x0, y0), D2D1::Point2F(x0, y1),
                                             {{0.0f, rgba(0x1A0F2E, 0.96f)}, {1.0f, rgba(0x0B0618, 0.96f)}})
                                        .Get());
    rt->DrawRoundedRectangle(shape, brush(rt.Get(), rgba(0xFFFFFF, 0.15f)).Get(), 1.2f * k);

    // The header: the menu's name and the version.
    const float pad = 30 * k;
    {
        IDWriteTextFormat* big = font(30 * k, DWRITE_FONT_WEIGHT_BLACK);
        line(rt.Get(), L"SETTINGS", big, D2D1::RectF(x0 + pad, y0 + 14 * k, x1 - pad, y0 + 62 * k),
             gradient(rt.Get(), D2D1::Point2F(x0 + pad, y0 + 14 * k), D2D1::Point2F(x0 + pad + 170 * k, y0 + 62 * k),
                      {{0.0f, rgba(PURPLE)}, {1.0f, rgba(PINK)}})
                 .Get());
        // The version in a pill, as the launcher shows it.
        IDWriteTextFormat* vf = font(12.5f * k, DWRITE_FONT_WEIGHT_NORMAL);
        const float vw = width_of(layout(m.version, vf, 0, false).Get()) + 18 * k, vy = y0 + 38 * k;
        const D2D1_RECT_F pill = D2D1::RectF(x1 - pad - vw, vy - 11 * k, x1 - pad, vy + 11 * k);
        rt->FillRoundedRectangle(D2D1::RoundedRect(pill, 9 * k, 9 * k), brush(rt.Get(), rgba(PURPLE, 0.25f)).Get());
        line(rt.Get(), m.version, vf, pill, brush(rt.Get(), rgba(LAVENDER)).Get(), 1);
    }

    // The tabs, between the page keys' hints.
    {
        const float ty = y0 + 70 * k, th = 40 * k, cy = ty + th / 2;
        const std::wstring prev = m.pad ? L"LB" : L"Q", next = m.pad ? L"RB" : L"E";
        const uint8_t style = m.pad ? 5 : 0;
        float x = x0 + pad;
        x += cap(rt.Get(), prev, style, x, cy, k) + 10 * k;
        const float right = x1 - pad - 50 * k;
        float size = 16 * k;
        std::vector<float> widths;
        for (int round = 0; round < 6; ++round) {
            widths.clear();
            float total = 0;
            for (const std::wstring& t : m.tabs) {
                const float w = width_of(layout(t, font(size, DWRITE_FONT_WEIGHT_SEMI_BOLD), 0, false).Get()) + 30 * k;
                widths.push_back(w);
                total += w + 4 * k;
            }
            if (x + total <= right || size <= 11 * k) break;
            size *= 0.9f;
        }
        IDWriteTextFormat* tf = font(size, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        for (size_t i = 0; i < m.tabs.size(); ++i) {
            const D2D1_RECT_F r = D2D1::RectF(x, ty, x + widths[i], ty + th);
            if (i == m.tab) {
                rt->FillRoundedRectangle(D2D1::RoundedRect(r, th / 2, th / 2),
                                         gradient(rt.Get(), D2D1::Point2F(r.left, r.top), D2D1::Point2F(r.right, r.bottom),
                                                  {{0.0f, rgba(PURPLE)}, {1.0f, rgba(PINK)}})
                                             .Get());
                line(rt.Get(), m.tabs[i], tf, r, brush(rt.Get(), rgba(0xFFFFFF)).Get(), 1);
            } else {
                line(rt.Get(), m.tabs[i], tf, r, brush(rt.Get(), rgba(DIM)).Get(), 1);
            }
            area(r, VICIOUS_GPU_MENU_HIT_TAB, int32_t(i));
            x += widths[i] + 4 * k;
        }
        cap(rt.Get(), next, style, std::max(x + 10 * k, right + 10 * k), cy, k);
        rt->DrawLine(D2D1::Point2F(x0 + pad, ty + th + 12 * k), D2D1::Point2F(x1 - pad, ty + th + 12 * k),
                     brush(rt.Get(), rgba(CYAN, 0.35f)).Get(), 1.0f * k);
    }

    // The body: the page's rows on the left, the chosen row's details on the
    // right; the hints along the bottom.
    const float by0 = y0 + 132 * k, by1 = y1 - 66 * k;
    const float lx0 = x0 + 22 * k, lx1 = x0 + 22 * k + (pw - 44 * k) * 0.58f;
    const float dx0 = lx1 + 22 * k, dx1 = x1 - 22 * k;
    const float rh = 40 * k;
    const uint32_t fit = uint32_t(std::max(1.0f, std::floor((by1 - by0) / rh)));
    pic->fit = fit;
    size_t top = m.top;
    if (m.cursor < top) top = m.cursor;
    if (m.cursor >= top + fit) top = m.cursor + 1 - fit;
    if (m.rows.size() <= fit) top = 0;
    else top = std::min(top, m.rows.size() - fit);
    pic->top = top;
    {
        IDWriteTextFormat* lf = font(17 * k, DWRITE_FONT_WEIGHT_NORMAL);
        IDWriteTextFormat* vf = font(17 * k, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        IDWriteTextFormat* hf = font(12.5f * k, DWRITE_FONT_WEIGHT_BOLD);
        IDWriteTextFormat* af = font(15 * k, DWRITE_FONT_WEIGHT_NORMAL);
        IDWriteTextFormat* arrows = font(20 * k, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        for (size_t slot = 0; slot < fit && top + slot < m.rows.size(); ++slot) {
            const size_t i = top + slot;
            const Row& r = m.rows[i];
            const float ry = by0 + float(slot) * rh;
            const D2D1_RECT_F box = D2D1::RectF(lx0, ry + 2 * k, lx1, ry + rh - 2 * k);
            const bool selected = (r.flags & VICIOUS_GPU_MENU_ROW_SELECTED) != 0;
            const bool locked = (r.flags & VICIOUS_GPU_MENU_ROW_LOCKED) != 0;
            const bool waiting = (r.flags & VICIOUS_GPU_MENU_ROW_WAITING) != 0;
            if (r.kind == VICIOUS_GPU_MENU_ROW_HEADING) {
                const float w = line(rt.Get(), r.label, hf, D2D1::RectF(lx0 + 14 * k, ry + 8 * k, lx1, ry + rh), brush(rt.Get(), rgba(CYAN, 0.9f)).Get());
                rt->DrawLine(D2D1::Point2F(lx0 + 24 * k + w, ry + rh / 2 + 4 * k), D2D1::Point2F(lx1 - 10 * k, ry + rh / 2 + 4 * k),
                             brush(rt.Get(), rgba(CYAN, 0.18f)).Get(), 1.0f * k);
                continue;
            }
            if (r.kind == VICIOUS_GPU_MENU_ROW_INFO) {
                line(rt.Get(), r.label, af, D2D1::RectF(lx0 + 14 * k, ry, lx1 - 10 * k, ry + rh), brush(rt.Get(), rgba(DIM)).Get());
                line(rt.Get(), r.value, af, D2D1::RectF(lx0 + 14 * k, ry, lx1 - 14 * k, ry + rh), brush(rt.Get(), rgba(VALUE)).Get(), 2);
                continue;
            }
            area(box, VICIOUS_GPU_MENU_HIT_ROW, int32_t(i));
            if (selected) {
                rt->FillRoundedRectangle(D2D1::RoundedRect(box, 10 * k, 10 * k),
                                         gradient(rt.Get(), D2D1::Point2F(box.left, 0), D2D1::Point2F(box.right, 0),
                                                  {{0.0f, rgba(PURPLE, 0.34f)}, {1.0f, rgba(PINK, 0.12f)}})
                                             .Get());
                rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left, box.top + 6 * k, box.left + 4 * k, box.bottom - 6 * k), 2 * k, 2 * k),
                                         brush(rt.Get(), rgba(CYAN)).Get());
            }
            // A setting: its name on the left, its value on the right between
            // the arrows that change it.
            const float vr = box.right - 12 * k;
            const float aw = 22 * k;
            const D2D1_RECT_F right_arrow = D2D1::RectF(vr - aw, box.top, vr, box.bottom);
            const D2D1_RECT_F value_box = D2D1::RectF(lx0 + (lx1 - lx0) * 0.5f, box.top, vr - aw - 4 * k, box.bottom);
            const D2D1_COLOR_F value_colour = locked ? rgba(DIM, 0.7f) : waiting ? rgba(LAVENDER) : rgba(VALUE);
            const float vw = line(rt.Get(), r.value, vf, value_box, brush(rt.Get(), value_colour).Get(), 2);
            const D2D1_RECT_F left_arrow = D2D1::RectF(value_box.right - vw - aw - 4 * k, box.top, value_box.right - vw - 4 * k, box.bottom);
            line(rt.Get(), r.label, lf, D2D1::RectF(box.left + 18 * k, box.top, left_arrow.left - 6 * k, box.bottom),
                 brush(rt.Get(), rgba(locked ? DIM : selected ? 0xFFFFFF : TEXT, locked ? 0.7f : 1.0f)).Get());
            if (!locked) {
                const bool at_first = (r.flags & VICIOUS_GPU_MENU_ROW_AT_FIRST) != 0;
                const bool at_last = (r.flags & VICIOUS_GPU_MENU_ROW_AT_LAST) != 0;
                line(rt.Get(), L"‹", arrows, left_arrow, brush(rt.Get(), rgba(selected ? 0xFFFFFF : CYAN, at_first ? 0.25f : 0.9f)).Get(), 1);
                line(rt.Get(), L"›", arrows, right_arrow, brush(rt.Get(), rgba(selected ? 0xFFFFFF : CYAN, at_last ? 0.25f : 0.9f)).Get(), 1);
                area(left_arrow, VICIOUS_GPU_MENU_HIT_LESS, int32_t(i));
                area(right_arrow, VICIOUS_GPU_MENU_HIT_MORE, int32_t(i));
            }
            if (waiting)
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(box.left + 9 * k, (box.top + box.bottom) / 2), 3 * k, 3 * k),
                                brush(rt.Get(), rgba(LAVENDER)).Get());
        }
        // The scroll bar, when the page has more rows than fit.
        if (m.rows.size() > fit) {
            const float tx = lx1 + 6 * k, tt = by0 + 4 * k, tb = by0 + float(fit) * rh - 4 * k;
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tx, tt, tx + 4 * k, tb), 2 * k, 2 * k), brush(rt.Get(), rgba(0xFFFFFF, 0.08f)).Get());
            const float n = float(m.rows.size());
            const float a = tt + (tb - tt) * float(top) / n, b = tt + (tb - tt) * float(top + fit) / n;
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tx, a, tx + 4 * k, b), 2 * k, 2 * k), brush(rt.Get(), rgba(PURPLE, 0.85f)).Get());
        }
    }

    // The details of the row the cursor is on.
    {
        const D2D1_RECT_F box = D2D1::RectF(dx0, by0, dx1, by1);
        // A glass card, as the launcher's options sit on.
        rt->FillRoundedRectangle(D2D1::RoundedRect(box, 16 * k, 16 * k), brush(rt.Get(), rgba(0xFFFFFF, 0.08f)).Get());
        rt->DrawRoundedRectangle(D2D1::RoundedRect(box, 16 * k, 16 * k), brush(rt.Get(), rgba(0xFFFFFF, 0.15f)).Get(), 1.0f * k);
        const float ix = dx0 + 20 * k, iw = dx1 - dx0 - 40 * k;
        float y = by0 + 18 * k;
        if (!m.banner.empty()) {
            IDWriteTextFormat* bf = font(15.5f * k, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            auto l = layout(m.banner, bf, iw - 24 * k, true);
            const float h = height_of(l.Get()) + 20 * k;
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(ix, y, ix + iw, y + h), 10 * k, 10 * k), brush(rt.Get(), rgba(PINK, 0.16f)).Get());
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(ix, y, ix + iw, y + h), 10 * k, 10 * k), brush(rt.Get(), rgba(PINK, 0.7f)).Get(), 1.2f * k);
            if (l) rt->DrawTextLayout(D2D1::Point2F(ix + 12 * k, y + 10 * k), l.Get(), brush(rt.Get(), rgba(0xFFFFFF)).Get());
            y += h + 16 * k;
        }
        y += para(rt.Get(), m.title, font(23 * k, DWRITE_FONT_WEIGHT_SEMI_BOLD), ix, y, iw, brush(rt.Get(), rgba(0xFFFFFF)).Get()) + 10 * k;
        y += para(rt.Get(), m.about, font(15.5f * k, DWRITE_FONT_WEIGHT_NORMAL), ix, y, iw, brush(rt.Get(), rgba(0xC8C8D6)).Get()) + 14 * k;
        // The chips: what it costs, and when a change takes effect.
        float cx = ix;
        static const wchar_t* IMPACT[4] = {L"", L"Low impact", L"Medium impact", L"High impact"};
        static const uint32_t IMPACT_RGB[4] = {0, VALUE, LAVENDER, SUNSET};
        if (m.impact >= 1 && m.impact <= 3) cx += chip(rt.Get(), IMPACT[m.impact], cx, y, k, rgba(IMPACT_RGB[m.impact])) + 8 * k;
        static const wchar_t* WHEN[6] = {L"", L"Applies now", L"Applies after a short reload", L"Applies when you close the menu",
                                         L"Applies at the next launch", L"Not available"};
        static const uint32_t WHEN_RGB[6] = {0, CYAN, LAVENDER, PINK, GLOW, DIM};
        if (m.when >= 1 && m.when <= 5) {
            const std::wstring t = WHEN[m.when];
            const float w = width_of(layout(t, font(12.5f * k, DWRITE_FONT_WEIGHT_SEMI_BOLD), 0, false).Get()) + 18 * k;
            if (cx + w > ix + iw && cx > ix) {
                cx = ix;
                y += 30 * k;
            }
            chip(rt.Get(), t, cx, y, k, rgba(WHEN_RGB[m.when]));
        }
        if (m.impact != 0 || m.when != 0) y += 38 * k;
        y += para(rt.Get(), m.cost, font(14.5f * k, DWRITE_FONT_WEIGHT_NORMAL), ix, y, iw, brush(rt.Get(), rgba(VALUE, 0.9f)).Get());
        if (!m.cost.empty()) y += 10 * k;
        y += para(rt.Get(), m.effect, font(14.5f * k, DWRITE_FONT_WEIGHT_NORMAL), ix, y, iw, brush(rt.Get(), rgba(DIM)).Get());
        if (!m.effect.empty()) y += 10 * k;
        para(rt.Get(), m.note, font(14.5f * k, DWRITE_FONT_WEIGHT_SEMI_BOLD), ix, y, iw, brush(rt.Get(), rgba(PINK)).Get());
    }

    // The hints: a key or button and what it does; those with an action are
    // places for the mouse too.
    {
        const float cy = y1 - 34 * k;
        IDWriteTextFormat* f = font(14 * k, DWRITE_FONT_WEIGHT_NORMAL);
        float x = x0 + pad;
        for (const Prompt& p : m.prompts) {
            const float start = x;
            if (!p.glyph.empty()) x += cap(rt.Get(), p.glyph, p.style, x, cy, k) + 8 * k;
            auto l = layout(p.text, f, 0, false);
            const float w = width_of(l.Get());
            if (x + w > x1 - pad) break;
            line(rt.Get(), p.text, f, D2D1::RectF(x, cy - 14 * k, x + w + 2 * k, cy + 14 * k), brush(rt.Get(), rgba(TEXT, 0.9f)).Get());
            x += w;
            if (p.action != 0) area(D2D1::RectF(start - 4 * k, cy - 16 * k, x + 4 * k, cy + 16 * k), VICIOUS_GPU_MENU_HIT_PROMPT, p.action);
            x += 22 * k;
        }
    }

    const HRESULT ended = rt->EndDraw();
    rt.Reset();
    if (FAILED(ended)) return nullptr;
    ComPtr<IWICBitmapLock> lock;
    const WICRect all{0, 0, INT(width), INT(height)};
    if (FAILED(bitmap->Lock(&all, WICBitmapLockRead, &lock))) return nullptr;
    UINT stride = 0, size = 0;
    BYTE* data = nullptr;
    if (FAILED(lock->GetStride(&stride)) || FAILED(lock->GetDataPointer(&size, &data)) || !data) return nullptr;
    pic->pixels.resize(size_t(width) * 4 * height);
    for (uint32_t y = 0; y < height; ++y)
        std::memcpy(pic->pixels.data() + size_t(y) * width * 4, data + size_t(y) * stride, size_t(width) * 4);
    return pic;
}

// The menu's thread: draws the model at the size wanted whenever either
// changes.
void worker() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Painter painter;
    for (;;) {
        Model m;
        uint64_t number = 0;
        uint32_t w = 0, h = 0;
        {
            std::unique_lock held(LOCK);
            WAKE.wait(held, [] {
                if (!MODEL || WANTED.first == 0 || WANTED.second == 0) return false;
                return !DRAWN || DRAWN->number != MODEL_NUMBER || DRAWN->width != WANTED.first || DRAWN->height != WANTED.second;
            });
            m = *MODEL;
            number = MODEL_NUMBER;
            w = WANTED.first;
            h = WANTED.second;
        }
        std::shared_ptr<Picture> pic;
        if (painter.ready()) pic = painter.draw(m, w, h);
        if (!pic) {
            // Nothing to draw it with: an empty picture, so the wait ends.
            pic = std::make_shared<Picture>();
            pic->width = w;
            pic->height = h;
        }
        pic->number = number;
        std::lock_guard held(LOCK);
        DRAWN = pic;
        FIT.store(pic->fit, std::memory_order_relaxed);
    }
    if (SUCCEEDED(com)) CoUninitialize();
}

// ---- the picture on the card (the present's thread) ----

struct Card {
    ComPtr<ID3D12Resource> texture;
    uint32_t width = 0, height = 0;
    uint64_t number = 0;
    bool readable = false;
};
std::mutex CARD_LOCK;
Card CARD;

D3D12_RESOURCE_BARRIER transition(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = from;
    b.Transition.StateAfter = to;
    return b;
}

}  // namespace
}  // namespace vicious::gpu::present

using namespace vicious::gpu;
using namespace vicious::gpu::present;

extern "C" {

void vicious_gpu_menu_show(const vicious_gpu_menu_t* menu) {
    if (!menu) return;
    Model m = model_of(*menu);
    {
        std::lock_guard held(LOCK);
        MODEL = std::move(m);
        ++MODEL_NUMBER;
        if (!WORKER) {
            WORKER = true;
            std::thread(worker).detach();
        }
    }
    SHOWN.store(true, std::memory_order_release);
    WAKE.notify_one();
}

void vicious_gpu_menu_hide(void) {
    SHOWN.store(false, std::memory_order_release);
    std::lock_guard held(LOCK);
    MODEL.reset();
    DRAWN.reset();
}

int32_t vicious_gpu_menu_shown(void) { return SHOWN.load(std::memory_order_acquire) ? 1 : 0; }

uint32_t vicious_gpu_menu_rows_fit(void) { return FIT.load(std::memory_order_relaxed); }

int32_t vicious_gpu_menu_hit(float x, float y, int32_t* index) {
    std::lock_guard held(LOCK);
    if (!DRAWN) return VICIOUS_GPU_MENU_HIT_NONE;
    // The last place listed that holds the point (rows' arrows over rows,
    // rows over the panel).
    for (auto it = DRAWN->areas.rbegin(); it != DRAWN->areas.rend(); ++it)
        if (x >= it->left && x < it->right && y >= it->top && y < it->bottom) {
            if (index) *index = it->index;
            return it->kind;
        }
    return VICIOUS_GPU_MENU_HIT_NONE;
}

int32_t vicious_gpu_menu_record(const void* host, void* device_ptr, void* list_ptr, void* back, int32_t format,
                                uint32_t width, uint32_t height, void (*each)(void* ctx, void* resource), void* ctx) {
    if (!SHOWN.load(std::memory_order_acquire) || !device_ptr || !list_ptr || !back || !each || width == 0 || height == 0)
        return 0;
    std::shared_ptr<const Picture> pic;
    {
        std::lock_guard held(LOCK);
        if (WANTED != std::pair{width, height}) {
            WANTED = {width, height};
            WAKE.notify_one();
        }
        pic = DRAWN;
    }
    // The picture for this size is still being drawn.
    if (!pic || pic->width != width || pic->height != height || pic->pixels.empty()) return 0;
    auto* device = static_cast<ID3D12Device*>(device_ptr);
    auto* list = static_cast<ID3D12GraphicsCommandList*>(list_ptr);
    std::lock_guard held(CARD_LOCK);
    Card& c = CARD;
    if (!c.texture || c.width != width || c.height != height) {
        // The one before lives on with the lists that draw it.
        if (c.texture) each(ctx, c.texture.Detach());
        c = Card{};
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_TYPELESS;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                                           nullptr, IID_PPV_ARGS(&c.texture));
        if (FAILED(hr) || !c.texture) {
            static std::atomic<bool> said{false};
            if (!said.exchange(true))
                logf(Level::Warn, TARGET, "settings menu: no texture of {}x{} for its picture; it is not shown error=0x{:08X}",
                     width, height, uint32_t(hr));
            c = Card{};
            return 0;
        }
        vicious_gpu_hostmem_committed(POOL_UPLOAD, &heap, c.texture.Get());
        c.width = width;
        c.height = height;
    }
    if (c.number != pic->number) {
        const uint64_t align = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
        const uint64_t pitch = (uint64_t(width) * 4 + align - 1) / align * align;
        void* resource = nullptr;
        uint8_t* data = nullptr;
        if (vicious_gpu_upload_buffer(POOL_UPLOAD, pitch * height, &resource, &data) == 0 || !resource || !data) {
            if (resource) static_cast<ID3D12Resource*>(resource)->Release();
            if (!c.readable) return 0;
        } else {
            for (uint32_t y = 0; y < height; ++y)
                std::memcpy(data + size_t(y * pitch), pic->pixels.data() + size_t(y) * width * 4, size_t(width) * 4);
            auto* buffer = static_cast<ID3D12Resource*>(resource);
            if (c.readable) {
                const D3D12_RESOURCE_BARRIER b =
                    transition(c.texture.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
                list->ResourceBarrier(1, &b);
            }
            D3D12_TEXTURE_COPY_LOCATION from{};
            from.pResource = buffer;
            from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            from.PlacedFootprint.Offset = 0;
            from.PlacedFootprint.Footprint.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            from.PlacedFootprint.Footprint.Width = width;
            from.PlacedFootprint.Footprint.Height = height;
            from.PlacedFootprint.Footprint.Depth = 1;
            from.PlacedFootprint.Footprint.RowPitch = uint32_t(pitch);
            D3D12_TEXTURE_COPY_LOCATION to{};
            to.pResource = c.texture.Get();
            to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            to.SubresourceIndex = 0;
            list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            const D3D12_RESOURCE_BARRIER b =
                transition(c.texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            list->ResourceBarrier(1, &b);
            c.readable = true;
            c.number = pic->number;
            // Kept until the list has run.
            each(ctx, buffer);
        }
    }
    // A float back buffer holds linear values: the picture's are read as
    // sRGB for it.
    const DXGI_FORMAT viewed =
        DXGI_FORMAT(format) == DXGI_FORMAT_R16G16B16A16_FLOAT ? DXGI_FORMAT_B8G8R8A8_UNORM_SRGB : DXGI_FORMAT_B8G8R8A8_UNORM;
    if (vicious_gpu_planes_record(host, device, list, back, width, height, format, c.texture.Get(), int32_t(viewed), 1) == 0)
        return 0;
    c.texture->AddRef();
    each(ctx, c.texture.Get());
    return 1;
}

}  // extern "C"
