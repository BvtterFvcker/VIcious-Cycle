// The picture in the screen's own shape, where that is not 16:9: 16:10 laptops,
// 21:9 and 32:9 screens. Only when the output size picked has such a shape
// (game\settings.h own_shape); at every 16:9 size nothing here is placed.
//
// The title knows five sizes, all 16:9, and draws everything as 16:9:
//   - its list of display modes: every entry with as many pixels as the size
//     asked for, and always the last, becomes that size, so that the nearest
//     one it takes is the size itself;
//   - the picture's shape: it works out the screen's own and then writes 16:9
//     over it (anything wider than 3:2); that write goes;
//   - past 16:9 it lets the interface into a middle window only; that goes too,
//     unless the player wants it there (VICIOUS_HUD_PLACE=middle).
// The interface's plane has the picture's shape by its settings
// (hle\options\options.cpp ui_plane_for), the memory of both follows from there
// (hooks.cpp), and the game camera's view is opened up or down, never cropped
// (hle\guards\fov.cpp).
// Loading pictures: 16:9 drawings, the title blow them up till screen full, top
// and bottom gone past 16:9. Here whole picture stands in middle, black beside
// (VICIOUS_LOADING_ART=fill: the title's way).
#include "app/screenshape.h"

#include <atomic>
#include <cstring>
#include <string>

#include "app/place.h"
#include "bridge/hle.h"
#include "game/settings.h"
#include "hle/common.h"

namespace vicious::app::screenshape {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_screenshape";

constexpr uintptr_t MODES = 0x615'C0C0;  // five times width, height, rate, 1
constexpr uint32_t MODE_LIST[5][2] = {{1280, 720}, {1664, 936}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
constexpr uintptr_t SHAPE_WRITE = 0x5E1'3216;  // vmovss [shape], xmm0
constexpr uint8_t SHAPE_WRITTEN[8] = {0xC5, 0xFA, 0x11, 0x05, 0x22, 0x01, 0x20, 0x02};
constexpr uint8_t SHAPE_LEFT[8] = {0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
constexpr uintptr_t MIDDLE_WINDOW = 0x32B'E289;  // jbe over the narrowing
constexpr uint8_t MIDDLE_PAST_16_9[2] = {0x76, 0x2C};
constexpr uint8_t MIDDLE_NEVER[2] = {0xEB, 0x2C};

// A menu movie's window as the title hands it over.
struct Window {
    int32_t whole_w, whole_h;
    int32_t x, y, w, h;
    int32_t cut_x, cut_y, cut_w, cut_h;
    uint32_t flags;
    float scale, pixel;
};
static_assert(sizeof(Window) == 0x34);
constexpr uint32_t CUT = 4;  // the four cut numbers count
constexpr size_t MOVIE_SCALING = 0xF0;  // 0 as drawn, 1 all of it, 2 stretched, 3 filled and cut
constexpr uintptr_t WINDOW_SET = 0x13C'BCA0;
constexpr uint8_t WINDOW_SET_ENTRY[6] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x68};
constexpr uintptr_t FILLED = 0x13C'C357;  // cmp eax, 1; jne to the filled way
constexpr uint8_t FILLED_IS[9] = {0x83, 0xF8, 0x01, 0x0F, 0x85, 0xC0, 0x02, 0x00, 0x00};
constexpr uint8_t FILLED_WHOLE[9] = {0x83, 0xF8, 0x01, 0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00};
std::atomic<uintptr_t> g_window_set{0};

// Layers of such picture hang over its edge: cut them where the 16:9 part ends.
void window_set(uint8_t* movie, const Window* given) {
    const auto original = reinterpret_cast<void (*)(uint8_t*, const Window*)>(g_window_set.load(std::memory_order_acquire));
    if (!movie || !given || *reinterpret_cast<const int32_t*>(movie + MOVIE_SCALING) != 3 || given->w <= 0 || given->h <= 0 ||
        int64_t(given->w) * 9 <= int64_t(given->h) * 16)
        return original(movie, given);
    Window mine = *given;
    mine.cut_w = int32_t(int64_t(mine.h) * 16 / 9);
    mine.cut_h = mine.h;
    mine.cut_x = mine.x + (mine.w - mine.cut_w) / 2;
    mine.cut_y = mine.y;
    mine.flags |= CUT;
    original(movie, &mine);
}

// One word for the log's line; empty: not wanted or not needed.
std::string loading_whole(uintptr_t base, uint32_t w, uint32_t h) {
    if (uint64_t(w) * 9 <= uint64_t(h) * 16 || hle::env_trimmed("VICIOUS_LOADING_ART") == "fill") return {};
    if (!place::same(base + FILLED, FILLED_IS) || !place::same(base + WINDOW_SET, WINDOW_SET_ENTRY))
        return ", loading pictures as the title has them (its code is not the known one)";
    if (const std::string e = place::detour(base + WINDOW_SET, WINDOW_SET_ENTRY, &window_set, g_window_set); !e.empty())
        return ", loading pictures as the title has them (" + e + ")";
    const std::string e = place::patch(base + FILLED, FILLED_IS, FILLED_WHOLE);
    return e.empty() ? ", loading pictures whole" : ", loading pictures cut to the middle (" + e + ")";
}

}  // namespace

void install(uintptr_t base) {
    uint32_t w = 0, h = 0;
    if (vicious_hle_options_output_size(&w, &h) == 0 || !game::settings::own_shape(w, h)) return;
    const auto is = [&](uintptr_t rva, const void* code, size_t n) {
        return std::memcmp(reinterpret_cast<const void*>(base + rva), code, n) == 0;
    };
    uint32_t modes[5][4];
    bool known = is(SHAPE_WRITE, SHAPE_WRITTEN, sizeof SHAPE_WRITTEN) && is(MIDDLE_WINDOW, MIDDLE_PAST_16_9, sizeof MIDDLE_PAST_16_9);
    for (int i = 0; i < 5; i++) {
        modes[i][0] = MODE_LIST[i][0];
        modes[i][1] = MODE_LIST[i][1];
        modes[i][2] = 60;
        modes[i][3] = 1;
    }
    known = known && is(MODES, modes, sizeof modes);
    std::string why = known ? "" : "the title's code is not the known one";
    for (int i = 0; i < 5 && why.empty(); i++) {
        if (i != 4 && uint64_t(modes[i][0]) * modes[i][1] < uint64_t(w) * h) continue;
        uint8_t old[16], now[16];
        std::memcpy(old, modes[i], sizeof old);
        modes[i][0] = w;
        modes[i][1] = h;
        std::memcpy(now, modes[i], sizeof now);
        why = place::patch(base + MODES + 16 * i, old, now);
    }
    if (why.empty()) why = place::patch(base + SHAPE_WRITE, SHAPE_WRITTEN, SHAPE_LEFT);
    const bool middle = hle::env_trimmed("VICIOUS_HUD_PLACE") == "middle";
    if (why.empty() && !middle) why = place::patch(base + MIDDLE_WINDOW, MIDDLE_PAST_16_9, MIDDLE_NEVER);
    uint32_t ui[2] = {};
    vicious_hle_options_ui_plane(w, h, ui);
    const std::string size = std::to_string(w) + "x" + std::to_string(h);
    const std::string art = why.empty() ? loading_whole(base, w, h) : std::string();
    hle::log(why.empty() ? Level::Info : Level::Error, TARGET,
             why.empty() ? "screen shape: the picture drawn in " + size + "'s own shape, the interface on " + std::to_string(ui[0]) +
                               "x" + std::to_string(ui[1]) + (middle ? ", in the middle (VICIOUS_HUD_PLACE)" : "") + art
                         : "screen shape: " + size + " is not 16:9 and could not be set up: " + why);
}

}  // namespace vicious::app::screenshape
