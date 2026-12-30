// The achievements' page over the game (achievements_page.h): every one of
// them with its picture, name, what it is for and how far it is, in the
// launcher's order: the earned, the layer's own, the title's, and the hidden,
// which say nothing until they are earned. A tab for all and one for each.
// F3 opens and closes it. Driven by the keyboard (the arrows, Escape, Q and E
// or Tab for the tabs), a pad (d-pad or left stick, B, the shoulders) or the
// mouse. While it is open, and until everything is let go after it closes, the
// title is given no pad or keyboard input. Drawn by the graphics side's panel
// (cpp\gpu\present\menu.cpp).
#include <windows.h>

#include "hle/options/achievements_page.h"

#include <algorithm>
#include <atomic>
#include <deque>
#include <utility>

#include "bridge/gpupresent.h"

namespace vicious::hle::options {
namespace {

constexpr size_t ACROSS = VICIOUS_GPU_MENU_CARDS;
// Lines of cards the page is taken to hold before it was first drawn.
constexpr size_t FIT_BEFORE_DRAWN = 6;

constexpr uint32_t DIRECTIONS = UP | DOWN | LEFT | RIGHT;
// A direction held repeats after this, then this often.
constexpr auto REPEAT_AFTER = std::chrono::milliseconds(350);
constexpr auto REPEAT_EVERY = std::chrono::milliseconds(90);

std::atomic<std::vector<Achievement> (*)()> source{nullptr};

enum Tab : size_t { All, Earned, Ours, Titles, Hidden, TABS };
constexpr const char* TAB_NAMES[TABS] = {"All", "Earned", "VIcious Cycle", "The game", "Hidden"};

Tab group(const Achievement& a) { return a.earned ? Earned : a.hidden ? Hidden : a.ours ? Ours : Titles; }

// Those of a tab, in the page's order, and how many are earned and there are.
struct Listed {
    std::vector<Achievement> of;
    size_t earned = 0, all = 0;
};
Listed listed(size_t tab) {
    Listed out;
    const auto from = source.load(std::memory_order_acquire);
    if (!from) return out;
    std::vector<Achievement> every = from();
    out.all = every.size();
    std::ranges::stable_sort(every, {}, group);
    for (Achievement& a : every) {
        out.earned += a.earned;
        if (tab == All || group(a) == tab) out.of.push_back(std::move(a));
    }
    return out;
}

// The cursor put on one of the `n` there are, and the first line shown so that
// it is in view.
void keep(Menu& menu, size_t n) {
    menu.card = n == 0 ? 0 : std::min(menu.card, n - 1);
    const size_t drawn = vicious_gpu_menu_rows_fit(), fit = drawn != 0 ? drawn : FIT_BEFORE_DRAWN;
    const size_t line = menu.card / ACROSS;
    if (line < menu.card_top) menu.card_top = line;
    if (line >= menu.card_top + fit) menu.card_top = line + 1 - fit;
}

}  // namespace

void achievements_from(std::vector<Achievement> (*list)()) { source.store(list, std::memory_order_release); }
bool achievements_known() { return source.load(std::memory_order_acquire) != nullptr; }

void achievements_show(const Menu& menu) {
    const Listed list = listed(menu.card_tab);
    std::deque<std::string> texts;
    const auto T = [&](std::string t) -> vicious_gpu_menu_text_t {
        texts.push_back(std::move(t));
        return {texts.back().data(), texts.back().size()};
    };
    std::vector<vicious_gpu_menu_text_t> tabs;
    for (const char* name : TAB_NAMES) tabs.push_back(T(name));
    const size_t cursor = list.of.empty() ? 0 : std::min(menu.card, list.of.size() - 1);
    std::vector<vicious_gpu_menu_card_t> cards(list.of.size());
    for (size_t i = 0; i < list.of.size(); ++i) {
        const Achievement& a = list.of[i];
        cards[i] = {T(a.name), T(a.line), T(a.right), a.icon.empty() ? nullptr : a.icon.c_str(), a.part,
                    uint8_t((a.earned ? VICIOUS_GPU_MENU_CARD_EARNED : 0) | (i == cursor ? VICIOUS_GPU_MENU_CARD_SELECTED : 0))};
    }
    vicious_gpu_menu_t m{};
    m.heading = T("ACHIEVEMENTS");
    m.count = T(std::to_string(list.earned) + " of " + std::to_string(list.all) + " earned");
    m.tabs = tabs.data();
    m.tab_count = tabs.size();
    m.tab = menu.card_tab;
    m.cards = cards.data();
    m.card_count = list.of.size();
    m.cursor = cursor;
    m.top = menu.card_top;
    m.note = T(menu.card_tab == Earned ? "None earned yet." : "Nothing left here.");
    m.pad = menu.pad ? 1 : 0;
    std::vector<vicious_gpu_menu_prompt_t> prompts;
    const auto hint = [&](uint8_t action, uint8_t style, const char* glyph, const char* text) {
        prompts.push_back({action, style, T(glyph), T(text)});
    };
    if (menu.pad) {
        hint(NoAct, 5, "D-pad", "Move");
        hint(NoAct, 5, "LB RB", "Page");
        hint(CloseAct, 2, "B", "Close");
    } else {
        hint(NoAct, 0, "↑↓←→", "Move");
        hint(NoAct, 0, "Q E", "Page");
        hint(CloseAct, 0, "Esc", "Close");
    }
    m.prompts = prompts.data();
    m.prompt_count = prompts.size();
    vicious_gpu_menu_show(&m);
}

void achievements_act(Menu& menu, uint32_t act) {
    if (act & (PREV_PAGE | NEXT_PAGE)) {
        achievements_tab(menu, (menu.card_tab + (act & NEXT_PAGE ? 1 : TABS - 1)) % TABS);
        return;
    }
    const size_t n = listed(menu.card_tab).of.size();
    keep(menu, n);
    size_t& c = menu.card;
    if (act & UP) c -= c >= ACROSS ? ACROSS : 0;
    else if (act & DOWN) c = c / ACROSS < (n ? n - 1 : 0) / ACROSS ? std::min(c + ACROSS, n - 1) : c;
    else if (act & LEFT) c -= c % ACROSS != 0;
    else if (act & RIGHT) c += c % ACROSS + 1 < ACROSS && c + 1 < n;
    keep(menu, n);
}

bool achievements_point(Menu& menu, size_t index) { return std::exchange(menu.card, index) != index; }

bool achievements_tab(Menu& menu, size_t index) {
    if (index >= TABS) return false;
    menu.card_tab = index;
    menu.card = menu.card_top = 0;
    return true;
}

namespace {

void open(Menu& menu) {
    menu.open = true;
    menu.swallow = false;
    achievements_show(menu);
}

void close(Menu& menu) {
    menu.open = false;
    menu.repeat.reset();
    menu.swallow = true;
    vicious_gpu_menu_hide();
}

// The mouse pointer was shown for the page this many times over the game's
// hiding (ShowCursor's count), taken back after it closes. The window's
// thread alone.
int cursor_shown = 0;

}  // namespace

bool input(uint32_t held, bool anything) {
    auto g = lock_state();
    if (!state()) return false;
    State& s = *state();
    sweep_tick(s);
    const uint32_t pressed = held & ~s.menu.held & ~FROM_PAD;
    s.menu.held = held;
    if ((pressed & ACHIEVEMENTS) != 0 && achievements_known()) {
        if (s.menu.open) close(s.menu);
        else open(s.menu);
        return true;
    }
    if (!s.menu.open) {
        if (s.menu.swallow && anything) return true;
        s.menu.swallow = false;
        return false;
    }
    bool redraw = false;
    if (pressed != 0) {
        const bool pad = (held & FROM_PAD) != 0;
        if (pad != s.menu.pad) {
            s.menu.pad = pad;
            redraw = true;
        }
    }
    const auto now = std::chrono::steady_clock::now();
    uint32_t act = pressed;
    if (pressed & DIRECTIONS) {
        const uint32_t d = pressed & DIRECTIONS;
        s.menu.repeat = std::pair{d & (0u - d), now + REPEAT_AFTER};
    } else if (s.menu.repeat && (held & s.menu.repeat->first) == 0) {
        s.menu.repeat.reset();
    } else if (s.menu.repeat && now >= s.menu.repeat->second) {
        act |= s.menu.repeat->first;
        s.menu.repeat->second = now + REPEAT_EVERY;
    }
    if (act & BACK) {
        close(s.menu);
        return true;
    }
    if (act != 0) {
        achievements_act(s.menu, act);
        redraw = true;
    }
    if (redraw) achievements_show(s.menu);
    return true;
}

bool mouse(void* hwnd_ptr, uint32_t message, size_t wparam, intptr_t lparam, intptr_t* result) {
    const HWND hwnd = static_cast<HWND>(hwnd_ptr);
    // Only the pointer's messages wait for the state: the window's thread
    // never waits on it for the rest (a move or a resize sent to it).
    if (message != WM_SETCURSOR && (message < WM_MOUSEFIRST || message > WM_MOUSELAST)) return false;
    auto g = lock_state();
    const bool open_now = state() && state()->menu.open;
    if (!open_now) {
        // The pointer shown for the page hidden again, as the game had it.
        if (cursor_shown > 0 && message == WM_SETCURSOR) {
            for (; cursor_shown > 0; --cursor_shown) ShowCursor(FALSE);
        }
        return false;
    }
    State& s = *state();
    if (message == WM_SETCURSOR) {
        if ((lparam & 0xFFFF) != HTCLIENT) return false;
        // Shown over the game's hiding: counted up to visible, no further.
        int n = ShowCursor(TRUE);
        ++cursor_shown;
        if (n > 0) {
            ShowCursor(FALSE);
            --cursor_shown;
        }
        while (n < 0 && cursor_shown < 16) {
            n = ShowCursor(TRUE);
            ++cursor_shown;
        }
        SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
        *result = 1;
        return true;
    }
    *result = 0;
    POINT at{int16_t(lparam & 0xFFFF), int16_t((lparam >> 16) & 0xFFFF)};
    if (message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL) ScreenToClient(hwnd, &at);
    RECT client{};
    if (!GetClientRect(hwnd, &client) || client.right <= 0 || client.bottom <= 0) return true;
    const float x = float(at.x) / float(client.right), y = float(at.y) / float(client.bottom);
    int32_t index = 0;
    const int32_t hit = vicious_gpu_menu_hit(x, y, &index);
    bool redraw = false;
    if (message != WM_MOUSEMOVE || hit == VICIOUS_GPU_MENU_HIT_ROW) {
        if (s.menu.pad) redraw = true;
        s.menu.pad = false;
    }
    if (message == WM_MOUSEMOVE) {
        if (hit == VICIOUS_GPU_MENU_HIT_ROW) redraw |= achievements_point(s.menu, size_t(index));
    } else if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) {
        if (hit == VICIOUS_GPU_MENU_HIT_PROMPT && index == CloseAct) close(s.menu);
        else if (hit == VICIOUS_GPU_MENU_HIT_TAB) redraw |= achievements_tab(s.menu, size_t(index));
    } else if (message == WM_RBUTTONDOWN) {
        close(s.menu);
    } else if (message == WM_MOUSEWHEEL) {
        achievements_act(s.menu, int16_t((wparam >> 16) & 0xFFFF) > 0 ? UP : DOWN);
        redraw = true;
    }
    if (s.menu.open && redraw) achievements_show(s.menu);
    return true;
}

}  // namespace vicious::hle::options
