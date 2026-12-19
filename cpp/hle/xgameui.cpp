// System dialogs a title opens (XGameUi). A profile card has nothing to show
// and closes at once. Text entry opens a small host dialog (title,
// description, default text, the length limit) on a thread of its own and
// completes the call with what the user typed, or as cancelled (E_ABORT)
// when the dialog is dismissed or cannot open.
#include <windows.h>

#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#include "hle/common.h"
#include "hle/registry.h"
#include "hle/xasync.h"
#include "hle/xgameruntime.h"

namespace vicious::hle {
namespace {

constexpr std::string_view kTarget = "xgameui";

constexpr Guid kProvider{0xdfcd4649, 0x4ff8, 0x4043, {0xba, 0x07, 0x35, 0xd6, 0x07, 0xdf, 0x98, 0xb0}};
// As the title (2026) asks for it; the slots it calls (0x38, 0x40,
// 0x88-0x98) take the public API's arguments in the 2020 order.
constexpr Guid kIid2026{0xeaf669df, 0x5542, 0x4590, {0x99, 0xa3, 0x8d, 0xc0, 0x61, 0xf8, 0x37, 0xcc}};

const uint8_t kProfile = 0;
const uint8_t kText = 0;

HRESULT WINAPI profile_card_async(const Object*, void* block, const void*, uint64_t xuid) {
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget, "profile card: nothing to show xuid=" + std::to_string(xuid));
    return xasync::finished(block, &kProfile, kOk);
}
HRESULT WINAPI profile_card_result(const Object*, void* block) {
    return xasync::get_result(block, &kProfile, 0, nullptr, nullptr);
}

// At most `max` characters (0: no limit), counted as code points.
std::string limit(const std::string& typed, uint32_t max) {
    if (max == 0) return typed;
    size_t chars = 0;
    for (size_t i = 0; i < typed.size(); ++i) {
        if ((uint8_t(typed[i]) & 0xc0) == 0x80) continue;  // a continuation byte
        if (chars == max) return typed.substr(0, i);
        ++chars;
    }
    return typed;
}

namespace dialog {

constexpr int kEdit = 100;

// The dialog's state, behind its user data while it runs.
struct Entry {
    uint32_t max;
    std::optional<std::string> typed;
};

void dword(std::vector<uint16_t>& t, uint32_t v) {
    t.push_back(uint16_t(v));
    t.push_back(uint16_t(v >> 16));
}
void text_into(std::vector<uint16_t>& t, std::string_view s) {
    for (wchar_t c : utf16(s))
        if (c != 0) t.push_back(uint16_t(c));
    t.push_back(0);
}

INT_PTR CALLBACK procedure(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    HWND edit = GetDlgItem(dialog, kEdit);
    switch (message) {
        case WM_INITDIALOG: {
            SetWindowLongPtrW(dialog, GWLP_USERDATA, lparam);
            const auto* entry = reinterpret_cast<const Entry*>(lparam);
            SendMessageW(edit, EM_LIMITTEXT, WPARAM(entry->max), 0);
            SendMessageW(edit, EM_SETSEL, 0, -1);
            SetFocus(edit);
            return 0;  // focus set here
        }
        case WM_COMMAND: {
            auto* entry = reinterpret_cast<Entry*>(GetWindowLongPtrW(dialog, GWLP_USERDATA));
            switch (int(wparam & 0xffff)) {
                case IDOK: {
                    std::wstring buffer(size_t(GetWindowTextLengthW(edit)) + 1, L'\0');
                    const int n = GetWindowTextW(edit, buffer.data(), int(buffer.size()));
                    buffer.resize(size_t(n > 0 ? n : 0));
                    entry->typed = utf8(buffer);
                    EndDialog(dialog, 1);
                    break;
                }
                case IDCANCEL:
                    EndDialog(dialog, 0);
                    break;
                default:
                    return 0;
            }
            return 1;
        }
        default:
            return 0;
    }
}

// The description, an edit box with the default text, OK and Cancel, from
// an in-memory template (dialog units, the system font); Enter accepts,
// Esc cancels; nothing if dismissed.
std::optional<std::string> ask(std::string_view title, std::string_view description, std::string_view initial,
                               uint32_t max) {
    std::vector<uint16_t> t;
    const uint32_t style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    const uint32_t flags = DS_MODALFRAME | DS_CENTER | DS_SETFOREGROUND;
    dword(t, style | flags);
    dword(t, WS_EX_TOPMOST);
    for (const uint16_t v : std::initializer_list<uint16_t>{4, 0, 0, 240, 62, 0, 0}) t.push_back(v);  // items, x, y, cx, cy, no menu, default class
    text_into(t, title);
    const auto item = [&](uint32_t item_style, std::initializer_list<uint16_t> rect, uint16_t id, uint16_t cls,
                          std::string_view caption) {
        if (t.size() % 2 == 1) t.push_back(0);  // items start on a DWORD
        dword(t, WS_CHILD | WS_VISIBLE | item_style);
        dword(t, 0);
        for (uint16_t v : rect) t.push_back(v);
        t.push_back(id);
        t.push_back(0xffff);
        t.push_back(cls);
        text_into(t, caption);
        t.push_back(0);  // no creation data
    };
    constexpr uint16_t kButton = 0x80, kEditClass = 0x81, kLabel = 0x82;
    item(0, {7, 7, 226, 10}, 0xffff, kLabel, description);
    item(WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, {7, 20, 226, 12}, uint16_t(kEdit), kEditClass, initial);
    item(BS_DEFPUSHBUTTON | WS_TABSTOP, {129, 40, 50, 14}, uint16_t(IDOK), kButton, "OK");
    item(BS_PUSHBUTTON | WS_TABSTOP, {183, 40, 50, 14}, uint16_t(IDCANCEL), kButton, "Cancel");
    // The template must start on a DWORD.
    std::vector<uint32_t> words((t.size() + 1) / 2);
    for (size_t i = 0; i < t.size(); ++i) words[i / 2] |= uint32_t(t[i]) << (i % 2 ? 16 : 0);
    Entry entry{max, std::nullopt};
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr), reinterpret_cast<LPCDLGTEMPLATEW>(words.data()), nullptr,
                            procedure, reinterpret_cast<LPARAM>(&entry));
    return entry.typed;
}

}  // namespace dialog

// The title treats E_ABORT as cancelled and goes on; any other failure as
// an error.
HRESULT WINAPI text_entry_async(const Object*, void* block, const char* title, const char* description,
                                const char* initial, uint32_t, uint32_t max_length) {
    const std::string t = text(title).value_or(""), d = text(description).value_or(""),
                      i = text(initial).value_or("");
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget,
            "text entry: asked title=" + as_quoted(t) + " description=" + as_quoted(d) +
                " max_length=" + std::to_string(max_length));
    return xasync::pending(block, &kText, [t, d, i, max_length] {
        const auto typed = dialog::ask(t, d, i, max_length);
        if (!typed) {
            log(Level::Debug, kTarget, "text entry: cancelled");
            return xasync::Outcome{xasync::kAbort, {}};
        }
        if (enabled(Level::Debug, kTarget)) {
            size_t chars = 0;
            for (char c : *typed)
                if ((uint8_t(c) & 0xc0) != 0x80) ++chars;
            log(Level::Debug, kTarget, "text entry: done length=" + std::to_string(chars));
        }
        const std::string kept = limit(*typed, max_length);
        xasync::Outcome out{kOk, std::vector<uint8_t>(kept.begin(), kept.end())};
        out.bytes.push_back(0);
        return out;
    });
}
// Bytes of the result, its NUL included.
HRESULT WINAPI text_entry_size(const Object*, xasync::AsyncBlock* block, uint32_t* out) {
    size_t size = 0;
    const HRESULT hr = xasync::get_result_size(block, &size);
    if (hr < 0) return hr;
    return put(out, uint32_t(size));
}
HRESULT WINAPI text_entry_result(const Object*, void* block, uint32_t size, char* buffer, uint32_t* used) {
    size_t written = 0;
    const HRESULT hr = xasync::get_result(block, &kText, size, buffer, &written);
    if (hr < 0 || !used) return hr;
    return put(used, uint32_t(written));
}

template <class F>
const void* m(F* f) {
    return reinterpret_cast<const void*>(f);
}

const void* const kMethods[] = {
    m(&missing_at<0>),
    m(&add_ref),
    m(&add_ref),
    m(&missing_at<3>),         // 0x18 message dialog
    m(&missing_at<4>),         // 0x20
    m(&missing_at<5>),         // 0x28 send invite
    m(&missing_at<6>),         // 0x30
    m(&profile_card_async),    // 0x38
    m(&profile_card_result),   // 0x40
    m(&missing_at<9>),         // 0x48 achievements
    m(&missing_at<10>),        // 0x50
    m(&missing_at<11>),        // 0x58 player picker
    m(&missing_at<12>),        // 0x60
    m(&missing_at<13>),        // 0x68
    m(&missing_at<14>),        // 0x70 error dialog
    m(&missing_at<15>),        // 0x78
    m(&missing_at<16>),        // 0x80 notification position
    m(&text_entry_async),      // 0x88
    m(&text_entry_size),       // 0x90
    m(&text_entry_result),     // 0x98
};
static_assert(sizeof kMethods / sizeof *kMethods == 20);
const Object kObject{kMethods, "game ui"};

}  // namespace

std::vector<vicious_hle_interface> xgameui_interfaces() { return {{kProvider, kIid2026, &kObject}}; }

namespace ui_test {
std::string limited(const std::string& typed, uint32_t max) { return limit(typed, max); }
}  // namespace ui_test

}  // namespace vicious::hle
