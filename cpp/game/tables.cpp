// Big beast's stone tables for one exact moult (cpp\bridge\game.h): what detoured or rewritten in code, where data
// lies, and wishes middle man offers. Scratched out from scan of moult; patches explained at their tribes.
#include "bridge/game.h"

namespace {

constexpr uint8_t k0[] = {
    0x41,
    0x57,
    0x41,
    0x56,
    0x56,
};
constexpr uint8_t k1[] = {
    0x41,
    0x57,
    0x41,
    0x56,
    0x41,
    0x55,
};
constexpr uint8_t k2[] = {
    0x56,
    0x57,
    0x53,
    0x48,
    0x83,
    0xEC,
    0x20,
};
constexpr uint8_t k3[] = {
    0x4C,
    0x8B,
    0xD,
    0x29,
    0xDB,
    0x98,
    7,
};
constexpr size_t k4[] = {
    3,
};
constexpr uint8_t k5[] = {
    0x41,
    0x56,
    0x56,
    0x57,
    0x53,
};
constexpr uint8_t k6[] = {
    0x48,
    0x8B,
    0x50,
    0x18,
};
constexpr uint8_t k7[] = {
    0x48,
    0x8B,
    0x50,
    0x38,
};
constexpr uint8_t k8[] = {
    0x49,
    0x8B,
    0x51,
    0x18,
};
constexpr uint8_t k9[] = {
    0x49,
    0x8B,
    0x51,
    0x38,
};
constexpr uint8_t k10[] = {
    0x48,
    0x8B,
    0x56,
    0x18,
};
constexpr uint8_t k11[] = {
    0x48,
    0x8B,
    0x56,
    0x38,
};
constexpr uint8_t k12[] = {
    0x49,
    0x8B,
    0x57,
    0x18,
};
constexpr uint8_t k13[] = {
    0x49,
    0x8B,
    0x57,
    0x38,
};
constexpr uint8_t k14[] = {
    0x48,
    0x8B,
    0x57,
    0x18,
};
constexpr uint8_t k15[] = {
    0x48,
    0x8B,
    0x57,
    0x38,
};
constexpr uint8_t k16[] = {
    0x49,
    0x8B,
    0x54,
    0x24,
    0x18,
};
constexpr uint8_t k17[] = {
    0x49,
    0x8B,
    0x54,
    0x24,
    0x38,
};
constexpr vicious_game_hooks_load k18[] = {
    {.rva = 0x33EF9, .old = {k6, 4}, .new_ = {k7, 4}},
    {.rva = 0x3433E, .old = {k8, 4}, .new_ = {k9, 4}},
    {.rva = 0x9D3995, .old = {k6, 4}, .new_ = {k7, 4}},
    {.rva = 0xEF5F6F, .old = {k6, 4}, .new_ = {k7, 4}},
    {.rva = 0x14201C5, .old = {k10, 4}, .new_ = {k11, 4}},
    {.rva = 0x39DB069, .old = {k12, 4}, .new_ = {k13, 4}},
    {.rva = 0x39DB2F6, .old = {k14, 4}, .new_ = {k15, 4}},
    {.rva = 0x3A00EFC, .old = {k6, 4}, .new_ = {k7, 4}},
    {.rva = 0x43C5937, .old = {k16, 5}, .new_ = {k17, 5}},
    {.rva = 0x4B95C27, .old = {k14, 4}, .new_ = {k15, 4}},
    {.rva = 0x4E96CBB, .old = {k6, 4}, .new_ = {k7, 4}},
    {.rva = 0x4F801C6, .old = {k6, 4}, .new_ = {k7, 4}},
    {.rva = 0x325A33B, .old = {k6, 4}, .new_ = {k7, 4}},
};
constexpr uint8_t k19[] = {
    0x48,
    0x8B,
    5,
    0xF9,
    0x64,
    0xD2,
    4,
};
constexpr uint8_t k20[] = {
    0x48,
    0x81,
    0xEC,
    0x98,
    0,
    0,
    0,
};
constexpr uint8_t k21[] = {
    0x41,
    0x57,
    0x41,
    0x56,
    0x56,
    0x57,
    0x53,
};
constexpr uint8_t k22[] = {
    0x41,
    0x57,
    0x41,
    0x56,
    0x41,
    0x55,
    0x41,
    0x54,
};
constexpr uint8_t k23[] = {
    0x41,
    0x57,
    0x41,
    0x56,
    0x56,
    0x57,
    0x55,
    0x53,
};
constexpr uint8_t k24[] = {
    0x8B,
    0x51,
    0x18,
    0x48,
    0x8B,
    0x41,
    8,
};
constexpr vicious_game_u32_str k25[] = {
    {1, {"lighting", 8}},
    {2, {"radar", 5}},
    {6, {"video", 5}},
    {7, {"script", 6}},
    {9, {"trees", 5}},
    {0xA, {"scene", 5}},
    {0xB, {"scene, water", 12}},
    {0xF, {"scene, post effects", 19}},
    {0x11, {"water surface", 13}},
    {0x12, {"reflection map", 14}},
    {0x13, {"indirect lighting", 17}},
    {0x15, {"paraboloid shadows", 18}},
    {0x16, {"cascade shadows", 15}},
    {0x17, {"cascade shadows 0", 17}},
    {0x18, {"cascade shadows 1", 17}},
    {0x19, {"cascade shadows 2", 17}},
    {0x1A, {"cascade shadows 3", 17}},
    {0x1D, {"phone", 5}},
    {0x1E, {"hud", 3}},
    {0x1F, {"front end", 9}},
    {0x20, {"preamble", 8}},
    {0x21, {"terrain virtual texture", 23}},
    {0x22, {"height map", 10}},
    {0x23, {"g-buffer", 8}},
    {0x26, {"ped damage", 10}},
    {0x28, {"rain update", 11}},
    {0x29, {"rain collision map", 18}},
    {0x2B, {"mirror reflection", 17}},
    {0x2C, {"trail map", 9}},
    {0x2D, {"meshlet flush", 13}},
    {0x2E, {"ray-traced local shadows", 24}},
    {0x2F, {"ray-traced directional shadows", 30}},
    {0x30, {"hair cascade shadows", 20}},
    {0x3B, {"lens distortion", 15}},
    {0x3E, {"begin of the frame's draws", 26}},
    {0x40, {"end of the frame's draws", 24}},
    {0x41, {"g-buffer, depth prepass", 23}},
    {0x42, {"g-buffer, first", 15}},
    {0x45, {"g-buffer, batch lod", 19}},
    {0x46, {"g-buffer, lod", 13}},
    {0x49, {"g-buffer, cutout", 16}},
    {0x4A, {"g-buffer, decals", 16}},
    {0x4C, {"g-buffer, trees", 15}},
    {0x4D, {"g-buffer, grass", 15}},
    {0x4F, {"g-buffer, hair", 14}},
    {0x52, {"g-buffer, last", 14}},
};
constexpr uint8_t k26[] = {
    0x41,
    0x57,
    0x41,
    0x56,
    0x56,
    0x57,
};
constexpr uint8_t k27[] = {
    0x56,
    0x48,
    0x83,
    0xEC,
    0x30,
};
constexpr uint8_t k28[] = {
    0x48,
    0x83,
    0xEC,
    0x58,
    0x48,
    0x8B,
    5,
    0x2D,
    0x9E,
    0x86,
    4,
};
constexpr size_t k29[] = {
    7,
};
constexpr uint8_t k30[] = {
    0x49,
    0x89,
    0xC8,
    0x48,
    0x8B,
    0x49,
    0x10,
};
constexpr uint8_t k31[] = {
    0x56,
    0x48,
    0x83,
    0xEC,
    0x20,
};
constexpr uint8_t k32[] = {
    0x41,
    0x57,
    0x41,
    0x56,
    0x41,
    0x54,
};
constexpr uint8_t k33[] = {
    0x56,
    0x57,
    0x53,
    0x48,
    0x81,
    0xEC,
    0x80,
    0,
    0,
    0,
};
constexpr uint8_t k34[] = {
    0x56,
    0x57,
    0x53,
    0x48,
    0x83,
    0xEC,
    0x60,
};
constexpr uint8_t k35[] = {
    0x56,
    0x57,
    0x53,
    0x48,
    0x83,
    0xEC,
    0x50,
};
constexpr uint8_t k36[] = {
    0x56,
    0x57,
    0x48,
    0x83,
    0xEC,
    0x58,
};
constexpr uint8_t k37[] = {
    0x56,
    0x48,
    0x83,
    0xEC,
    0x40,
};
constexpr size_t k38[] = {
    0x7BE0328,
    0xAB56208,
};
constexpr uint8_t k39[] = {
    0x48,
    0x83,
    0xEC,
    0x28,
    0x80,
    0x3D,
    0x6D,
    0xF0,
    0x3A,
    7,
    0,
};
constexpr size_t k40[] = {
    6,
};
constexpr uint8_t k41[] = {
    0x56,
    0x48,
    0x81,
    0xEC,
    0x10,
    2,
    0,
    0,
};
constexpr uint8_t k42[] = {
    0x41,
    0x56,
    0x56,
    0x57,
    0x53,
    0x48,
    0x83,
    0xEC,
    0x28,
};
constexpr size_t k43[] = {
    0,
};
constexpr size_t k44[] = {
    8,
    0x190,
};
constexpr size_t k45[] = {
    0,
    0x48D0,
    0x91A0,
};
constexpr size_t k46[] = {
    0,
    0x1C,
    0x38,
};
constexpr vicious_game_u32_i32 k47[] = {
    {0x53755E, 0x1E8},
    {0x4EA6662, 0x1E8},
    {0x55BC90D, 0x1E8},
};
constexpr uint32_t k48[] = {
    0x5338D1A,
};
constexpr size_t k49[] = {
    0,
    0xC,
};
constexpr size_t k50[] = {
    0,
    0x18,
    0x30,
};
constexpr vicious_game_subrender_table k51[] = {
    {.rva = 0x75E75A0, .len = 0x30, .stride = 8, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 7, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x78A9C00, .len = 0x1E00, .stride = 0x500, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0x51, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {k44, 2}},
    {.rva = 0x84A3600, .len = 0x23F0, .stride = 0x730, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 0xB, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x87669C0, .len = 0x38, .stride = 8, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 0x35, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8767770, .len = 0x23F0, .stride = 0x730, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 0x11, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x87703E0, .len = 0xDA70, .stride = 0xE90, .rows = {k45, 3}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0x4F, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8FEF390, .len = 0x14040, .stride = 0x3560, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0xD, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x6891A10, .len = 0x14, .stride = 4, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ONES, .sites = 4, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x75EAC00, .len = 0x58, .stride = 4, .rows = {k46, 3}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0x11, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x84DCBA8, .len = 0x14, .stride = 4, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 5, .extra = {nullptr, 0}, .fields = {k47, 3}, .fix = {nullptr, 0}},
    {.rva = 0x9DD8F38, .len = 0x28, .stride = 8, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 0, .extra = {k48, 1}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x68B6EA0, .len = 0x18, .stride = 4, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 3, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x6B4D702, .len = 5, .stride = 1, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 3, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x75DEFC0, .len = 0x28, .stride = 8, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_THREAD, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 0xC, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x75EACC0, .len = 0x14, .stride = 4, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 5, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x75EACE0, .len = 0x14, .stride = 4, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 8, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x7658960, .len = 6, .stride = 1, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 3, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x77AEBE8, .len = 0x12, .stride = 1, .rows = {k49, 2}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0xB, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x84A1030, .len = 0x23F0, .stride = 0x730, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 8, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x84A3420, .len = 0x28, .stride = 8, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 3, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x85283E0, .len = 0x14, .stride = 4, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 2, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8528400, .len = 0x28, .stride = 8, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 1, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8528430, .len = 0x28, .stride = 8, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 2, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8528460, .len = 0x50, .stride = 0x10, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 2, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x855A520, .len = 0x23F0, .stride = 0x730, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 6, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x855D060, .len = 0x23F0, .stride = 0x730, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 6, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8767740, .len = 5, .stride = 1, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 3, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8767745, .len = 5, .stride = 1, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 3, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x876FEB0, .len = 0x140, .stride = 0x40, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 3, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x876FFF0, .len = 0x50, .stride = 0x10, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 3, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8770040, .len = 0x50, .stride = 0x10, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 0x19, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x87BAA00, .len = 0x168, .stride = 0x48, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 0x13, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8FCA220, .len = 0x300, .stride = 0x80, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0x60, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8FCA520, .len = 0x198, .stride = 0x44, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0x1E, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8FCA6C0, .len = 0x7F8, .stride = 0x154, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0x1C, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8FCAEC0, .len = 0x2FE8, .stride = 0x7FC, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0x84, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8FCDEB0, .len = 0xF60, .stride = 0x290, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0x53, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8FCEE10, .len = 0x48, .stride = 0xC, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 8, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8FCEE60, .len = 0x6C0, .stride = 0x120, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0x4E, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8FCF520, .len = 0x198, .stride = 0x44, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0x10, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8FCF880, .len = 0x48, .stride = 4, .rows = {k50, 3}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0xCB3, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8FCF8D4, .len = 6, .stride = 1, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 6, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8FCF8E0, .len = 0x18, .stride = 4, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 0xC, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x8FCF900, .len = 0x18, .stride = 4, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 4, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x908F660, .len = 0x30, .stride = 8, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 6, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x908F690, .len = 0x30, .stride = 8, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .fill = VICIOUS_GAME_SUBRENDER_FILL_COPY, .sites = 6, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x9C3B750, .len = 0x14, .stride = 4, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ONES, .sites = 4, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x9C3B770, .len = 0x14, .stride = 4, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ONES, .sites = 9, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0xA942F20, .len = 5, .stride = 1, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 0x11, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0xA942F30, .len = 0x50, .stride = 0x10, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 7, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x9C3D670, .len = 0x140, .stride = 0x40, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_THREAD, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 5, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
    {.rva = 0x9C3D7F0, .len = 0x14, .stride = 4, .rows = {k43, 1}, .by = VICIOUS_GAME_SUBRENDER_BY_RANK, .fill = VICIOUS_GAME_SUBRENDER_FILL_ZERO, .sites = 8, .extra = {nullptr, 0}, .fields = {nullptr, 0}, .fix = {nullptr, 0}},
};
constexpr vicious_game_usize_u32 k52[] = {
    {0x206EA0, 0},
    {0x209050, 0x800},
    {0x8CBED0, 0},
    {0x8CC5D0, 0},
    {0x978E60, 0},
    {0xA689C0, 0},
    {0xFF0120, 0x410},
    {0x1034A30, 0},
    {0x1181470, 0},
    {0x11818D0, 0},
    {0x15BFC30, 0},
    {0x175E380, 0},
    {0x204FEC0, 0},
    {0x2050590, 0},
    {0x2053340, 0},
    {0x2053670, 0},
    {0x2053D20, 0},
    {0x20543E0, 0},
    {0x2054740, 0},
    {0x37510C0, 0},
    {0x37517B0, 0},
    {0x37521B0, 0},
    {0x4E35520, 0},
    {0x4E55390, 0},
    {0x4E55600, 0},
    {0x4E55D80, 0},
    {0x4E565A0, 0},
    {0x4E57340, 0},
    {0x4E7BD10, 0},
    {0x4E96E50, 0},
    {0x4EFBE60, 0},
    {0x4F192A0, 0x100},
    {0x4F19610, 0x100},
    {0x4F199D0, 0x100},
    {0x4F19DC0, 0x100},
    {0x4F4DC10, 0},
    {0x4FA7AD0, 0x618},
    {0x4FA8650, 0},
    {0x4FA8840, 0x618},
    {0x5004200, 0x800},
    {0x5004850, 0x800},
    {0x5004C30, 0x800},
    {0x50050D0, 0},
    {0x5005BC0, 0x800},
    {0x50178C0, 0},
    {0x5095490, 0},
    {0x5095DE0, 0},
    {0x5096530, 0},
    {0x50CD410, 0},
    {0x50CF790, 0},
    {0x50D2200, 0},
    {0x50D30E0, 0},
    {0x50D3FC0, 0},
    {0x50D4700, 0},
    {0x50D4DC0, 0},
    {0x50D54E0, 0},
    {0x50D6C20, 0},
    {0x50D75D0, 0},
    {0x51DA8C0, 0},
    {0x51FAB80, 0},
    {0x5216120, 0},
    {0x52168A0, 0},
    {0x525C1F0, 0},
    {0x525CB20, 0},
    {0x5339BE0, 0x20},
    {0x5339F90, 0},
    {0x533A630, 0},
    {0x533ADA0, 0},
    {0x533B480, 0},
    {0x533BB70, 0},
    {0x533C260, 0},
    {0x533C970, 0},
    {0x533D270, 0},
    {0x533DB70, 0},
    {0x533E470, 0},
    {0x533ED70, 0},
    {0x533F4A0, 0},
    {0x533FE70, 0},
    {0x5340B70, 0},
    {0x5341290, 0},
    {0x53419F0, 0},
    {0x5342B30, 0},
    {0x5343C80, 0},
    {0x53B3B70, 0},
    {0x53C8630, 0},
    {0x53C8F20, 0},
    {0x53CB980, 0},
    {0x550DC10, 0},
    {0x557CD60, 0},
    {0x557D730, 0},
    {0x557DE80, 0},
    {0x557E540, 0},
    {0x557EC50, 0},
    {0x557F310, 0},
    {0x557F9D0, 0},
    {0x5580080, 0},
    {0x5580730, 0},
    {0x5580DE0, 0},
    {0x5581630, 0},
    {0x5581DC0, 0},
};
constexpr uint8_t k53[] = {
    0xC7,
    5,
    0x7A,
    0x9D,
    0x87,
    5,
    5,
    0,
    0,
    0,
};
constexpr uint8_t k54[] = {
    0xC6,
    0x80,
    0x10,
    0x11,
    0,
    0,
    1,
};
constexpr uint8_t k55[] = {
    0x44,
    0xF,
    0xB6,
    0x90,
    0x94,
    0x12,
    0,
    0,
};
constexpr uint8_t k56[] = {
    0x41,
    0x83,
    0xF9,
    4,
};
constexpr uint8_t k57[] = {
    0x41,
    0x83,
    0xFA,
    4,
};
constexpr uint8_t k58[] = {
    0x48,
    0x83,
    0xF8,
    4,
};
constexpr uint8_t k59[] = {
    0xC6,
    5,
    0xDA,
    0xE9,
    0xF4,
    8,
    1,
};
constexpr uint8_t k60[] = {
    0xB9,
    0x60,
    8,
    0,
    0,
};
constexpr uint8_t k61[] = {
    0xBA,
    0x60,
    8,
    0,
    0,
};
constexpr uint8_t k62[] = {
    0xC6,
    5,
    0x91,
    0xCE,
    0x16,
    5,
    0x1F,
};
constexpr uint8_t k63[] = {
    0x4D,
    0x8B,
    0x64,
    0xFD,
    0,
};
constexpr uint8_t k64[] = {
    0x4D,
    0x89,
    0x64,
    0xFD,
    0,
};
constexpr uint8_t k65[] = {
    0x49,
    0xC7,
    0x44,
    0xFD,
    0x28,
    0,
    0,
    0,
    0,
};
constexpr uint8_t k66[] = {
    0x4B,
    0x8B,
    0x5C,
    0xE6,
    0x28,
};
constexpr uint8_t k67[] = {
    0x4B,
    0x89,
    0x5C,
    0xE6,
    0x28,
};
constexpr uint8_t k68[] = {
    0x4B,
    0xC7,
    4,
    0xE6,
    0,
    0,
    0,
    0,
};
constexpr uint8_t k69[] = {
    0x48,
    0x8B,
    4,
    0x10,
    0x4C,
    0x8B,
    0x24,
    0xC8,
};
constexpr uint8_t k70[] = {
    0x48,
    0x8B,
    4,
    0x10,
    0x4C,
    0x8B,
    0x3C,
    0xC8,
};
constexpr ptrdiff_t k71[] = {
    0,
};
constexpr ptrdiff_t k72[] = {
    -0x23F0,
    0,
    0x23F0,
};
constexpr vicious_game_subrender_built k73[] = {
    {.call = {.rva = 0x325219D, .bytes = {0xE8, 0xFE, 0xF5, 0xF7, 1}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x32B2E09, .bytes = {0xE8, 0x92, 0xE9, 0xF1, 1}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x32B439B, .bytes = {0xE8, 0, 0xD4, 0xF1, 1}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x1065E98, .bytes = {0xE8, 3, 0xB9, 0x16, 4}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x354C846, .bytes = {0xE8, 0x55, 0x4F, 0xC8, 1}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x1065707, .bytes = {0xE8, 0x54, 0xAE, 0xED, 4}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x1DC3DE, .bytes = {0xE8, 0x5D, 0x57, 0xFF, 4}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x5D448D7, .bytes = {0xE8, 0xC4, 0xCE, 0x48, 0xFF}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x32B5CB1, .bytes = {0xE8, 0xEA, 0xBA, 0xF1, 1}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x1D18650, .bytes = {0xE8, 0xB, 0x7F, 0x22, 4}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x5C0C668, .bytes = {0xE8, 0x33, 0x51, 0x5C, 0xFF}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x5C0C6A4, .bytes = {0xE8, 0xF7, 0x50, 0x5C, 0xFF}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x5C0C6E0, .bytes = {0xE8, 0xBB, 0x50, 0x5C, 0xFF}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x200EC63, .bytes = {0xE8, 0xE8, 0x6B, 0x34, 3}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x55774CC, .bytes = {0xE8, 0x7F, 0xE3, 0xDD, 0xFF}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0xCDFE4D, .bytes = {0xE8, 0xE, 7, 0x26, 5}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k71, 1}, .into = {}},
    {.call = {.rva = 0x654996, .bytes = {0xE8, 0xA5, 0xD1, 0xB7, 4}}, .stride = 0x730, .by = VICIOUS_GAME_SUBRENDER_BY_WORKER, .act = VICIOUS_GAME_SUBRENDER_ACT_COPY, .rows = {k72, 3}, .into = {}},
    {.call = {.rva = 0x24792E5, .bytes = {0xE8, 0x76, 0x4B, 0xBF, 0xFD}}, .stride = 8, .by = VICIOUS_GAME_SUBRENDER_BY_SLOT, .act = VICIOUS_GAME_SUBRENDER_ACT_CALL, .rows = {k71, 1}, .into = {true, 0}},
};
constexpr uint8_t k74[] = {
    0xB9,
    0x90,
    0x2B,
    0,
    0,
};
constexpr uint8_t k75[] = {
    0xBA,
    0x90,
    0x2B,
    0,
    0,
};
constexpr uint8_t k76[] = {
    0xB9,
    0xE0,
    0x2B,
    0,
    0,
};
constexpr uint8_t k77[] = {
    0xBA,
    0xE0,
    0x2B,
    0,
    0,
};
constexpr uint8_t k78[] = {
    0xB9,
    0x60,
    0x99,
    0,
    0,
};
constexpr uint8_t k79[] = {
    0xBA,
    0x60,
    0x99,
    0,
    0,
};
constexpr uint8_t k80[] = {
    0xB9,
    0xC0,
    0x73,
    0,
    0,
};
constexpr uint8_t k81[] = {
    0xBA,
    0xC0,
    0x73,
    0,
    0,
};
constexpr vicious_game_subrender_site_u32 k82[] = {
    {{.rva = 0x1D886E7, .old = {k74, 5}}, 0xC260},
    {{.rva = 0x32B0B04, .old = {k75, 5}}, 0xC260},
    {{.rva = 0x1D88669, .old = {k76, 5}}, 0xC2A0},
    {{.rva = 0x32B9E34, .old = {k77, 5}}, 0xC2A0},
    {{.rva = 0x1D885FF, .old = {k78, 5}}, 0xC290},
    {{.rva = 0x329B604, .old = {k79, 5}}, 0xC290},
    {{.rva = 0x1D881A5, .old = {k80, 5}}, 0x11510},
    {{.rva = 0x3296154, .old = {k81, 5}}, 0x11510},
};
constexpr uint8_t k83[] = {
    0xB9,
    0xB0,
    0xB7,
    2,
    0,
};
constexpr uint8_t k84[] = {
    0xBA,
    0xB0,
    0xB7,
    2,
    0,
};
constexpr vicious_game_usize_usize k85[] = {
    {0xC530A, 0},
    {0x4DE565F, 0},
    {0x4F5DD35, 0},
    {0xC5335, 1},
    {0x4AA60D, 1},
    {0x4AA666, 1},
    {0x4AA698, 1},
    {0x4F5DD60, 1},
    {0x5338C0E, 2},
};
constexpr uint8_t k86[] = {
    0x15,
    0x16,
    0x17,
    0x18,
    0x19,
};
constexpr vicious_game_subrender_subrender k87 = {.tables = {k51, 52}, .wait_semaphores = 0xD, .semaphore_create = 0x1662430, .replay = {k52, 100}, .dirty_words = 0x28, .run_phases = 0x43C38A0, .count = {.rva = 0x43C38DC, .old = {k53, 10}}, .index_store = {.rva = 0x43C41DB, .old = {k54, 7}}, .tag_index = {.rva = 0x37A5D, .old = {k55, 8}}, .rank_bounds = {{.rva = 0x55CC060, .old = {k56, 4}}, {.rva = 0x55CC066, .old = {k57, 4}}, {.rva = 0x4DEB657, .old = {k58, 4}}}, .async_compute = {.rva = 0x19F4F78, .old = {k59, 7}}, .async_queue = {.alloc = {.rva = 0x24789AC, .old = {k60, 5}}, .free = {.rva = 0x248B607, .old = {k61, 5}}, .size = 0x860, .construct = {.rva = 0x24789C8, .bytes = {0xE8, 0xA3, 0x1C, 0, 0}}, .events_at = 0x830, .event_create = 0x19ECD00}, .context_slots = {.rva = 0x2470CE4, .old = {k62, 7}}, .track_slots = {{.rva = 0x4DBD74D, .old = {k63, 5}}, {.rva = 0x4DBD7E0, .old = {k64, 5}}, {.rva = 0x4DBD7E9, .old = {k65, 9}}, {.rva = 0x4DBE4EF, .old = {k66, 5}}, {.rva = 0x4DBE572, .old = {k67, 5}}, {.rva = 0x4DBE57C, .old = {k68, 8}}}, .shadow_views = {{.rva = 0x1064B45, .old = {k69, 8}}, {.rva = 0x1065347, .old = {k70, 8}}}, .track_made = {.rva = 0x48D881, .bytes = {0xE8, 0xFA, 0x2C, 0xAB, 5}}, .built = {k73, 18}, .slot_viewports = {.table = 3, .create = 0x58045B0, .refresh = 0x2493310, .allocate = 0x4F97130, .size = 0x730}, .grown = {k82, 8}, .reset = {0x511AF0, 0x2F}, .particles = {.alloc = {.rva = 0x15E08D1, .old = {k83, 5}}, .free = {.rva = 0x4ADE444, .old = {k84, 5}}, .size = 0x2B7B0, .constructor = 0x58A4210, .arrays = {{0x295E8, 4, 0xFF}, {0x295FC, 4, 0xFF}, {0x29610, 1, 0}}, .uses = {k85, 9}}, .flag_at = 0x1110, .index_at = 0x1294, .added = {k86, 5}};
constexpr uint8_t k88[] = {
    0x48,
    0x83,
    0xEC,
    0x28,
    0xB2,
    1,
};
constexpr uint8_t k89[] = {
    0x48,
    0x89,
    0xC8,
    0x48,
    0x2B,
    5,
    0x5E,
    0x6F,
    0x63,
    2,
};
constexpr uint8_t k90[] = {
    0x45,
    0x85,
    0xC0,
    0x74,
    0x2C,
};
constexpr uint8_t k91[] = {
    0x41,
    0x57,
    0x41,
    0x56,
    0x41,
    0x55,
    0x41,
    0x54,
    0x56,
    0x57,
    0x55,
    0x53,
};
constexpr uint8_t k92[] = {
    0x8B,
    0x91,
    0x40,
    8,
    0,
    0,
    0xB0,
    1,
};
constexpr uint8_t k93[] = {
    0x56,
    0x57,
    0x48,
    0x83,
    0xEC,
    0x38,
};
constexpr uint8_t k94[] = {
    0x48,
    0x83,
    0xEC,
    0x28,
    0x48,
    0x63,
    5,
    0xBD,
    0x57,
    0x7F,
    1,
};
constexpr uint8_t k95[] = {
    0x56,
    0x57,
    0x53,
    0x48,
    0x83,
    0xEC,
    0x30,
};
constexpr uint8_t k96[] = {
    0x41,
    0x56,
    0x56,
    0x57,
    0x55,
    0x53,
};
constexpr size_t k97[] = {
    0x20,
    0x38,
    0x60,
    0x78,
    0xA0,
    0xB8,
};
constexpr uint8_t k98[] = {
    0x56,
    0x57,
    0x81,
    0xE1,
    0xFF,
    0xF,
    0,
    0,
};
constexpr uint8_t k99[] = {
    0x41,
    0x56,
    0x56,
    0x57,
    0x55,
};
constexpr uint8_t k100[] = {
    0x48,
    0x8D,
    0x44,
    0xA,
    0xFF,
};
constexpr uint8_t k101[] = {
    0xF,
    0xB6,
    5,
    0x4D,
    0x5E,
    0x13,
    5,
};
constexpr uint8_t k102[] = {
    0x56,
    0x53,
    0x48,
    0x83,
    0xEC,
    0x28,
};
constexpr uint8_t k103[] = {
    0x55,
    0x41,
    0x57,
    0x41,
    0x56,
};
constexpr uint8_t kFenceWait[] = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x58,
};
constexpr size_t k104[] = {
    0x4D9F530,
    0x4EECCD0,
    0x378DD,
    0x4C11D,
    0x248D6ED,
    0x248D79D,
};
constexpr uint8_t k105[] = {
    0x56,
    0x48,
    0x83,
    0xEC,
    0x20,
    0x4C,
    0x89,
    0xC6,
};
constexpr uint8_t k106[] = {
    0x56,
    0x57,
    0x55,
    0x53,
    0xF,
    0xB7,
    0x41,
    6,
};
constexpr uint8_t k107[] = {
    0x48,
    0x83,
    0xEC,
    0x28,
    0x48,
    0x89,
    0xC8,
};
constexpr uint8_t k108[] = {
    0x41,
    0x57,
    0x41,
    0x56,
    0x41,
    0x54,
    0x56,
    0x57,
    0x55,
    0x53,
};
constexpr uint8_t k109[] = {
    0x56,
    0x57,
    0x55,
    0x53,
    0x48,
    0x83,
    0xEC,
    0x78,
};
constexpr uint8_t k110[] = {
    0x48,
    0x83,
    0xEC,
    0x28,
    0x48,
    0x83,
    0x3D,
    0x94,
    0xBD,
    0xE1,
    7,
    0,
};
constexpr uint8_t k111[] = {
    0x48,
    0x83,
    0xEC,
    0x28,
    0x48,
    0x83,
    0x3D,
    0x94,
    0x17,
    0xBF,
    7,
    0,
};
constexpr uint8_t k112[] = {
    0x48,
    0x83,
    0xEC,
    0x28,
    0x48,
    0x83,
    0x3D,
    0xC4,
    0x1F,
    5,
    5,
    0,
};
constexpr uint8_t k113[] = {
    0x48,
    0x83,
    0xEC,
    0x28,
    0x48,
    0x83,
    0x3D,
    0xA4,
    0x37,
    5,
    5,
    0,
};
constexpr uint8_t k114[] = {
    0x48,
    0x83,
    0xEC,
    0x28,
    0x48,
    0x83,
    0x3D,
    0xA4,
    0x80,
    5,
    5,
    0,
};
constexpr uint8_t k115[] = {
    0x56,
    0x57,
    0x48,
    0x83,
    0xEC,
    0x28,
};
constexpr uint8_t k160[] = {
    0x38,
    0xD1,
    0x77,
    0x03,
    0x89,
    0xC8,
    0xC3,
};
constexpr uint8_t k161[] = {
    0x80,
    0xB9,
    0x8F,
    0x01,
    0x00,
    0x00,
    0x01,
};
constexpr vicious_game_settings_choice kHdrPeak[] = {
    {.text = {"auto", 4}, .value = 0},
    {.text = {"400", 3}, .value = 400},
    {.text = {"600", 3}, .value = 600},
    {.text = {"800", 3}, .value = 800},
    {.text = {"1000", 4}, .value = 1000},
    {.text = {"1500", 4}, .value = 1500},
    {.text = {"2000", 4}, .value = 2000},
    {.text = {"4000", 4}, .value = 4000},
};
constexpr vicious_game_settings_choice kHdrBlack[] = {
    {.text = {"auto", 4}, .value = 0},
    {.text = {"0.0001", 6}, .value = 0.0001},
    {.text = {"0.005", 5}, .value = 0.005},
    {.text = {"0.01", 4}, .value = 0.01},
    {.text = {"0.05", 4}, .value = 0.05},
};
constexpr vicious_game_settings_choice kHdrMenu[] = {
    {.text = {"auto", 4}, .value = 0},
    {.text = {"100", 3}, .value = 100},
    {.text = {"150", 3}, .value = 150},
    {.text = {"203", 3}, .value = 203},
    {.text = {"250", 3}, .value = 250},
    {.text = {"300", 3}, .value = 300},
    {.text = {"400", 3}, .value = 400},
};
constexpr vicious_game_settings_choice k116[] = {
    {.text = {"3840x2160", 9}, .value = 251660400.0},
    {.text = {"2560x1440", 9}, .value = 167773600.0},
    {.text = {"1920x1080", 9}, .value = 125830200.0},
    {.text = {"1664x936", 8}, .value = 109052840.0},
    {.text = {"1280x720", 8}, .value = 83886800.0},
};
constexpr vicious_game_settings_choice k117[] = {
    {.text = {"30", 2}, .value = 30.0},
    {.text = {"60", 2}, .value = 60.0},
};
constexpr vicious_game_settings_choice k118[] = {
    {.text = {"off", 3}, .value = 0.0},
    {.text = {"dlss", 4}, .value = 1.0},
};
constexpr vicious_game_settings_choice k119[] = {
    {.text = {"dlaa", 4}, .value = 1.0},
    {.text = {"ultra quality", 13}, .value = 0.77},
    {.text = {"quality", 7}, .value = 0x1.5555555555555p-1},
    {.text = {"balanced", 8}, .value = 0x1.28f5c28f5c28fp-1},
    {.text = {"performance", 11}, .value = 0x1.0000000000000p-1},
    {.text = {"ultra performance", 17}, .value = 0x1.5555555555555p-2},
};
constexpr vicious_game_settings_choice k120[] = {
    {.text = {"off", 3}, .value = 0.0},
    {.text = {"0.1", 3}, .value = 0x1.999999999999ap-4},
    {.text = {"0.2", 3}, .value = 0x1.999999999999ap-3},
    {.text = {"0.3", 3}, .value = 0x1.3333333333333p-2},
    {.text = {"0.4", 3}, .value = 0x1.999999999999ap-2},
    {.text = {"0.5", 3}, .value = 0x1.0000000000000p-1},
    {.text = {"0.6", 3}, .value = 0x1.3333333333333p-1},
    {.text = {"0.7", 3}, .value = 0x1.6666666666666p-1},
    {.text = {"0.8", 3}, .value = 0x1.999999999999ap-1},
    {.text = {"0.9", 3}, .value = 0x1.ccccccccccccdp-1},
    {.text = {"1", 1}, .value = 1.0},
};
constexpr vicious_game_settings_choice k121[] = {
    {.text = {"off", 3}, .value = 0.0},
    {.text = {"2x", 2}, .value = 1.0},
    {.text = {"3x", 2}, .value = 2.0},
    {.text = {"4x", 2}, .value = 3.0},
    {.text = {"5x", 2}, .value = 4.0},
    {.text = {"6x", 2}, .value = 5.0},
};
constexpr vicious_game_settings_choice k122[] = {
    {.text = {"dlss", 4}, .value = 1.0},
};
constexpr vicious_game_settings_choice k123[] = {
    {.text = {"off", 3}, .value = 0.0},
    {.text = {"reduced", 7}, .value = 1.0},
    {.text = {"full", 4}, .value = 2.0},
};
constexpr vicious_game_settings_choice k124[] = {
    {.text = {"default", 7}, .value = 0.0},
    {.text = {"ultra", 5}, .value = 1.0},
};
constexpr vicious_game_settings_choice kFieldOfView[] = {
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"1.1", 3}, .value = 1.1},
    {.text = {"1.2", 3}, .value = 1.2},
    {.text = {"1.3", 3}, .value = 1.3},
    {.text = {"1.4", 3}, .value = 1.4},
};
constexpr vicious_game_settings_choice kFieldOfViewDriving[] = {
    {.text = {"same", 4}, .value = 0.0},
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"1.1", 3}, .value = 1.1},
    {.text = {"1.2", 3}, .value = 1.2},
    {.text = {"1.3", 3}, .value = 1.3},
    {.text = {"1.4", 3}, .value = 1.4},
};
constexpr vicious_game_settings_choice kCameraShake[] = {
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"0.75", 4}, .value = 0.75},
    {.text = {"0.5", 3}, .value = 0.5},
    {.text = {"0.25", 4}, .value = 0.25},
    {.text = {"0", 1}, .value = 0.0},
};
constexpr vicious_game_settings_choice k125[] = {
    {.text = {"off", 3}, .value = 0.0},
    {.text = {"on", 2}, .value = 1.0},
};
constexpr vicious_game_settings_choice k163[] = {
    {.text = {"off", 3}, .value = 0.0},
    {.text = {"on", 2}, .value = 1.0},
    {.text = {"exclusive", 9}, .value = 2.0},
};
constexpr vicious_game_settings_choice k126[] = {
    {.text = {"auto", 4}, .value = 0.0},
    {.text = {"off", 3}, .value = 1.0},
    {.text = {"on", 2}, .value = 2.0},
};
constexpr vicious_game_settings_choice k127[] = {
    {.text = {"off", 3}, .value = 0.0},
    {.text = {"on", 2}, .value = 1.0},
    {.text = {"boost", 5}, .value = 2.0},
};
constexpr vicious_game_settings_choice k128[] = {
    {.text = {"full", 4}, .value = 0.0},
    {.text = {"1 level down", 12}, .value = 1.0},
    {.text = {"2 levels down", 13}, .value = 2.0},
};
constexpr vicious_game_settings_choice k129[] = {
    {.text = {"1/1", 3}, .value = 0.0},
    {.text = {"1/2", 3}, .value = 1.0},
    {.text = {"2/3", 3}, .value = 2.0},
    {.text = {"3/4", 3}, .value = 3.0},
    {.text = {"4/5", 3}, .value = 4.0},
    {.text = {"5/6", 3}, .value = 5.0},
    {.text = {"7/8", 3}, .value = 6.0},
    {.text = {"9/10", 4}, .value = 7.0},
    {.text = {"11/12", 5}, .value = 8.0},
    {.text = {"14/15", 5}, .value = 9.0},
    {.text = {"29/30", 5}, .value = 10.0},
};
constexpr vicious_game_settings_choice k130[] = {
    {.text = {"0", 1}, .value = 0.0},
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"2", 1}, .value = 2.0},
};
constexpr vicious_game_settings_choice k131[] = {
    {.text = {"4", 1}, .value = 4.0},
    {.text = {"8", 1}, .value = 8.0},
    {.text = {"12", 2}, .value = 12.0},
    {.text = {"16", 2}, .value = 16.0},
    {.text = {"24", 2}, .value = 24.0},
    {.text = {"32", 2}, .value = 32.0},
};
constexpr vicious_game_settings_choice k132[] = {
    {.text = {"0.25", 4}, .value = 0x1.0000000000000p-2},
    {.text = {"0.5", 3}, .value = 0x1.0000000000000p-1},
    {.text = {"0.75", 4}, .value = 0x1.8000000000000p-1},
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"1.5", 3}, .value = 0x1.8000000000000p+0},
    {.text = {"2", 1}, .value = 2.0},
};
constexpr vicious_game_settings_choice k133[] = {
    {.text = {"0", 1}, .value = 0.0},
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"2", 1}, .value = 2.0},
    {.text = {"3", 1}, .value = 3.0},
    {.text = {"4", 1}, .value = 4.0},
    {.text = {"5", 1}, .value = 5.0},
    {.text = {"6", 1}, .value = 6.0},
    {.text = {"7", 1}, .value = 7.0},
    {.text = {"8", 1}, .value = 8.0},
    {.text = {"9", 1}, .value = 9.0},
    {.text = {"10", 2}, .value = 10.0},
    {.text = {"11", 2}, .value = 11.0},
    {.text = {"12", 2}, .value = 12.0},
    {.text = {"13", 2}, .value = 13.0},
    {.text = {"14", 2}, .value = 14.0},
    {.text = {"15", 2}, .value = 15.0},
    {.text = {"16", 2}, .value = 16.0},
    {.text = {"17", 2}, .value = 17.0},
    {.text = {"18", 2}, .value = 18.0},
    {.text = {"19", 2}, .value = 19.0},
    {.text = {"20", 2}, .value = 20.0},
    {.text = {"21", 2}, .value = 21.0},
    {.text = {"22", 2}, .value = 22.0},
    {.text = {"23", 2}, .value = 23.0},
    {.text = {"24", 2}, .value = 24.0},
    {.text = {"25", 2}, .value = 25.0},
    {.text = {"26", 2}, .value = 26.0},
    {.text = {"27", 2}, .value = 27.0},
    {.text = {"28", 2}, .value = 28.0},
    {.text = {"29", 2}, .value = 29.0},
    {.text = {"30", 2}, .value = 30.0},
};
constexpr vicious_game_settings_choice k134[] = {
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"2", 1}, .value = 2.0},
    {.text = {"3", 1}, .value = 3.0},
    {.text = {"4", 1}, .value = 4.0},
};
// (Also dark twins of hack-out walks off and watch fires and two spear of light-traced dark twins: big beast paint
// strokes fourth height of those like two, half hide bigness.) (Also wet's skin: fourth height folds it less than
// three, 120,400 knots for 149,100.)
constexpr vicious_game_settings_choice k162[] = {
    {.text = {"low", 3}, .value = 0.0},
    {.text = {"medium", 6}, .value = 1.0},
    {.text = {"high", 4}, .value = 2.0},
};

constexpr vicious_game_settings_choice k135[] = {
    {.text = {"low", 3}, .value = 0.0},
    {.text = {"medium", 6}, .value = 1.0},
    {.text = {"high", 4}, .value = 2.0},
    {.text = {"ultra", 5}, .value = 3.0},
};
constexpr vicious_game_settings_choice k136[] = {
    {.text = {"0", 1}, .value = 0.0},
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"2", 1}, .value = 2.0},
    {.text = {"3", 1}, .value = 3.0},
};
constexpr vicious_game_settings_choice k137[] = {
    {.text = {"0.25", 4}, .value = 0x1.0000000000000p-2},
    {.text = {"0.5", 3}, .value = 0x1.0000000000000p-1},
    {.text = {"0.75", 4}, .value = 0x1.8000000000000p-1},
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"1.5", 3}, .value = 0x1.8000000000000p+0},
    {.text = {"2", 1}, .value = 2.0},
    {.text = {"4", 1}, .value = 4.0},
};
constexpr vicious_game_settings_choice k138[] = {
    {.text = {"0.0625", 6}, .value = 0x1.0000000000000p-4},
    {.text = {"0.125", 5}, .value = 0x1.0000000000000p-3},
    {.text = {"0.1875", 6}, .value = 0x1.8000000000000p-3},
    {.text = {"0.25", 4}, .value = 0x1.0000000000000p-2},
    {.text = {"0.375", 5}, .value = 0x1.8000000000000p-2},
    {.text = {"0.5", 3}, .value = 0x1.0000000000000p-1},
    {.text = {"1", 1}, .value = 1.0},
};
constexpr vicious_game_settings_choice k139[] = {
    {.text = {"0.125", 5}, .value = 0x1.0000000000000p-3},
    {.text = {"0.25", 4}, .value = 0x1.0000000000000p-2},
    {.text = {"0.375", 5}, .value = 0x1.8000000000000p-2},
    {.text = {"0.5", 3}, .value = 0x1.0000000000000p-1},
    {.text = {"0.75", 4}, .value = 0x1.8000000000000p-1},
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"2", 1}, .value = 2.0},
};
constexpr vicious_game_settings_choice k140[] = {
    {.text = {"0.5", 3}, .value = 0x1.0000000000000p-1},
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"1.5", 3}, .value = 0x1.8000000000000p+0},
    {.text = {"2", 1}, .value = 2.0},
    {.text = {"3", 1}, .value = 3.0},
    {.text = {"4", 1}, .value = 4.0},
    {.text = {"8", 1}, .value = 8.0},
};
constexpr vicious_game_settings_choice k141[] = {
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"2", 1}, .value = 2.0},
    {.text = {"3", 1}, .value = 3.0},
    {.text = {"4", 1}, .value = 4.0},
    {.text = {"6", 1}, .value = 6.0},
    {.text = {"8", 1}, .value = 8.0},
    {.text = {"16", 2}, .value = 16.0},
};
constexpr vicious_game_settings_choice k142[] = {
    {.text = {"2", 1}, .value = 2.0},
    {.text = {"4", 1}, .value = 4.0},
    {.text = {"6", 1}, .value = 6.0},
    {.text = {"8", 1}, .value = 8.0},
    {.text = {"12", 2}, .value = 12.0},
    {.text = {"16", 2}, .value = 16.0},
    {.text = {"32", 2}, .value = 32.0},
};
constexpr vicious_game_settings_choice k143[] = {
    {.text = {"4", 1}, .value = 4.0},
    {.text = {"8", 1}, .value = 8.0},
    {.text = {"12", 2}, .value = 12.0},
    {.text = {"16", 2}, .value = 16.0},
    {.text = {"24", 2}, .value = 24.0},
    {.text = {"32", 2}, .value = 32.0},
    {.text = {"64", 2}, .value = 64.0},
};
constexpr vicious_game_settings_choice k144[] = {
    {.text = {"8", 1}, .value = 8.0},
    {.text = {"16", 2}, .value = 16.0},
    {.text = {"24", 2}, .value = 24.0},
    {.text = {"32", 2}, .value = 32.0},
    {.text = {"48", 2}, .value = 48.0},
    {.text = {"64", 2}, .value = 64.0},
    {.text = {"128", 3}, .value = 128.0},
};
constexpr vicious_game_settings_choice k145[] = {
    {.text = {"0", 1}, .value = 0.0},
    {.text = {"0.5", 3}, .value = 0x1.0000000000000p-1},
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"2", 1}, .value = 2.0},
    {.text = {"4", 1}, .value = 4.0},
};
constexpr vicious_game_settings_choice k146[] = {
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"2", 1}, .value = 2.0},
    {.text = {"5", 1}, .value = 5.0},
    {.text = {"10", 2}, .value = 10.0},
    {.text = {"20", 2}, .value = 20.0},
    {.text = {"40", 2}, .value = 40.0},
};
constexpr vicious_game_settings_choice k147[] = {
    {.text = {"0", 1}, .value = 0.0},
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"2", 1}, .value = 2.0},
    {.text = {"3", 1}, .value = 3.0},
    {.text = {"4", 1}, .value = 4.0},
};
constexpr vicious_game_settings_choice k148[] = {
    {.text = {"0", 1}, .value = 0.0},
    {.text = {"0.25", 4}, .value = 0x1.0000000000000p-2},
    {.text = {"0.5", 3}, .value = 0x1.0000000000000p-1},
    {.text = {"0.75", 4}, .value = 0x1.8000000000000p-1},
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"1.25", 4}, .value = 0x1.4000000000000p+0},
    {.text = {"1.5", 3}, .value = 0x1.8000000000000p+0},
    {.text = {"2", 1}, .value = 2.0},
};
constexpr vicious_game_settings_choice k149[] = {
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"2", 1}, .value = 2.0},
    {.text = {"4", 1}, .value = 4.0},
    {.text = {"8", 1}, .value = 8.0},
};
constexpr vicious_game_settings_choice k150[] = {
    {.text = {"-1", 2}, .value = -1.0},
    {.text = {"-0.5", 4}, .value = -0x1.0000000000000p-1},
    {.text = {"0", 1}, .value = 0.0},
    {.text = {"0.5", 3}, .value = 0x1.0000000000000p-1},
    {.text = {"1", 1}, .value = 1.0},
};
constexpr vicious_game_settings_choice k151[] = {
    {.text = {"0", 1}, .value = 0.0},
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"2", 1}, .value = 2.0},
    {.text = {"3", 1}, .value = 3.0},
    {.text = {"4", 1}, .value = 4.0},
    {.text = {"6", 1}, .value = 6.0},
    {.text = {"8", 1}, .value = 8.0},
};
constexpr vicious_game_settings_choice k152[] = {
    {.text = {"256", 3}, .value = 256.0},
    {.text = {"512", 3}, .value = 512.0},
    {.text = {"1024", 4}, .value = 1024.0},
    {.text = {"2048", 4}, .value = 2048.0},
};
constexpr vicious_game_settings_choice k153[] = {
    {.text = {"128", 3}, .value = 128.0},
    {.text = {"256", 3}, .value = 256.0},
    {.text = {"512", 3}, .value = 512.0},
    {.text = {"1024", 4}, .value = 1024.0},
};
constexpr vicious_game_settings_choice k154[] = {
    {.text = {"-2", 2}, .value = -2.0},
    {.text = {"-1.5", 4}, .value = -0x1.8000000000000p+0},
    {.text = {"-1", 2}, .value = -1.0},
    {.text = {"-0.5", 4}, .value = -0x1.0000000000000p-1},
    {.text = {"0", 1}, .value = 0.0},
    {.text = {"0.5", 3}, .value = 0x1.0000000000000p-1},
    {.text = {"1", 1}, .value = 1.0},
};

constexpr vicious_game_settings_choice k155[] = {
    {.text = {"auto", 4}, .value = 0.0},
    {.text = {"2x", 2}, .value = 2.0},
    {.text = {"4x", 2}, .value = 4.0},
    {.text = {"8x", 2}, .value = 8.0},
    {.text = {"16x", 3}, .value = 16.0},
};
constexpr vicious_game_settings_choice kLooks[] = {
    {.text = {"off", 3}, .value = 0.0},
    {.text = {"vivid", 5}, .value = 1.0},
    {.text = {"warm", 4}, .value = 2.0},
    {.text = {"cool", 4}, .value = 3.0},
    {.text = {"film", 4}, .value = 4.0},
    {.text = {"black and white", 15}, .value = 5.0},
};
constexpr vicious_game_settings_choice k156[] = {
    {.text = {"nis", 3}, .value = 0.0},
    {.text = {"cas", 3}, .value = 1.0},
};
constexpr vicious_game_settings_choice k159[] = {
    {.text = {"0.25", 4}, .value = 0.25},
    {.text = {"0.5", 3}, .value = 0.5},
    {.text = {"0.75", 4}, .value = 0.75},
    {.text = {"1", 1}, .value = 1.0},
    {.text = {"1.25", 4}, .value = 1.25},
    {.text = {"1.5", 3}, .value = 1.5},
};
constexpr vicious_game_settings_choice kTrafficDistance[] = {
    {.text = {"0.5", 3}, .value = 0.5},
    {.text = {"0.75", 4}, .value = 0.75},
    {.text = {"1", 1}, .value = 1.0},
};
constexpr vicious_game_settings_choice k158[] = {
    {.text = {"off", 3}, .value = 0.0},
    {.text = {"on", 2}, .value = 1.0},
    {.text = {"playstation", 11}, .value = 2.0},
};

constexpr vicious_game_hooks_hooks hooks_rows[] = {
    {.blake3 = {"b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93", 64}, .pieces = {true, {.create = {.rva = 0x6DC20, .entry = {k0, 5}, .rip_relative = {nullptr, 0}}, .lock = {.rva = 0x5121690, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .graphics_root_view = {.rva = 0x4F80240, .entry = {k2, 7}, .rip_relative = {nullptr, 0}}, .compute_root_view = {.rva = 0x248FF90, .entry = {k3, 7}, .rip_relative = {k4, 1}}, .bvh_geometry = {.rva = 0x4EE0430, .entry = {k0, 5}, .rip_relative = {nullptr, 0}}, .uav_alias = {.rva = 0x6EB570, .entry = {k5, 5}, .rip_relative = {nullptr, 0}}, .loads = {k18, 13}, .calls = {.alloc_gpu_memory = 0x2474690, .free_gpu_memory = 0x1086B0, .wants_d3d_resource = 0x55AC2B0, .check_hresult = 0x4E9B660, .view_pool_alloc = 0x6DE60, .transient_page_release = 0x4DA9F50, .plane_layout = 0x5121980, .bits_per_element = 0x4D9F3C0, .new_rw = 0x6EBAA0, .alias_make_views = 0x6EB6B0, .alias_views_release = 0x1190230, .buffer_release = 0x4FAF600}, .globals = {.device = 0x75DF048, .device_main = 0x8759D00, .resource_iid = 0x63FA690, .buffer_desc = 0x615C080, .placed_vtable = 0x61E0350, .vertex_vtable = 0x65F6FB0}, .graphics_address_at = 0xDA40, .graphics_size_at = 0xDA60, .graphics_dirty_at = 0x24, .graphics_page_at = 0x47A00, .compute_address_at = 0xDAC0, .compute_size_at = 0xDAE0, .compute_dirty_at = 0x1252C}}, .streamed = {true, {.place = {.rva = 0x50F75C0, .entry = {k19, 7}, .rip_relative = {k4, 1}}, .release = {.rva = 0x4F8EB60, .entry = {k20, 7}, .rip_relative = {nullptr, 0}}, .release_map = {.rva = 0x4F8EA40, .entry = {k21, 7}, .rip_relative = {nullptr, 0}}, .vertex_copy_fills = {{.rva = 0x9B1CC0, .entry = {k22, 8}, .rip_relative = {nullptr, 0}}, {.rva = 0xF833E0, .entry = {k22, 8}, .rip_relative = {nullptr, 0}}, {.rva = 0x3361680, .entry = {k22, 8}, .rip_relative = {nullptr, 0}}}}}, .stream_pager = {true, {.init = {.rva = 0x1E6C110, .entry = {k22, 8}, .rip_relative = {nullptr, 0}}, .alloc_map = {.rva = 0x14C640, .entry = {k5, 5}, .rip_relative = {nullptr, 0}}, .free_map = {.rva = 0x4F8ED40, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .span_encode = {.rva = 0x4FFD920, .entry = {k5, 5}, .rip_relative = {nullptr, 0}}, .readback_dest = {.rva = 0x9799E0, .entry = {k23, 8}, .rip_relative = {nullptr, 0}}, .readback_calls = {.substitute = 0x2484B20, .blocks = 0x5151F10, .bits = 0x4D9F3C0, .getter = 0x979BC0, .set_getter = 0x19C380, .copy_wanted = 0x4F668F0, .new16 = 0x4F97130, .plain_size = 0x979820}, .lock = 0x71BFAD8, .lock_fn = 0x4B40, .unlock_fn = 0x4D9DAB0, .used = 0x98D26D8, .budget = 0x9C3E060, .starved = 0x98D26D0, .peak = 0x75DDB98, .categories = 0x98D26E0, .prereserved = 0x71BF970, .prereserved_size = 0x71BF980, .window_a = 0x9E1DAC0, .window_size = 0x9E1DAC8, .window_b = 0x9E1DAD0, .pause = 0x7446278,
              .menu = 0xABBE2E1}}, .render_phases = {true, {.invoke = {.rva = 0x43C3890, .entry = {k24, 7}, .rip_relative = {nullptr, 0}}, .id = 0x1C, .names = {k25, 46}}}, .render_phases_create = {true, {.rva = 0x1D87EF0, .entry = {k26, 6}, .rip_relative = {nullptr, 0}}}, .ingame_tick = {true, {.rva = 0x812620, .entry = {k27, 5}, .rip_relative = {nullptr, 0}}}, .post_frame_token = {true, {.rva = 0x24844D0, .entry = {k28, 11}, .rip_relative = {k29, 1}}}, .global_tables = {true, {.binds = {{.rva = 0x4D5880, .entry = {k22, 8}, .rip_relative = {nullptr, 0}}, {.rva = 0x102830, .entry = {k22, 8}, .rip_relative = {nullptr, 0}}}, .written = 0x7651190, .blocks = 0x3E}}, .descriptor_tables = {true, {.fills = {{.rva = 0x4D9EFD0, .entry = {k22, 8}, .rip_relative = {nullptr, 0}}, {.rva = 0x4EEC8E0, .entry = {k22, 8}, .rip_relative = {nullptr, 0}}}, .objects = 0x7650D90, .count = 0x7C, .made = 0x765118C, .layout_at = 8, .table_at = 0x10}}, .wcheap = {true, {.ring_lock = {.rva = 0x5121550, .entry = {k2, 7}, .rip_relative = {nullptr, 0}}, .unlock = {.rva = 0x4E8ABE0, .entry = {k30, 7}, .rip_relative = {nullptr, 0}}, .release = {.rva = 0x4FAFE10, .entry = {k31, 5}, .rip_relative = {nullptr, 0}}, .ring_fill = {.rva = 0x24959D0, .entry = {k32, 6}, .rip_relative = {nullptr, 0}}, .taken_rings = {{.rva = 0x5D158A0, .entry = {k33, 10}, .rip_relative = {nullptr, 0}}, {.rva = 0x22C990, .entry = {k22, 8}, .rip_relative = {nullptr, 0}}, {.rva = 0x15E1170, .entry = {k34, 7}, .rip_relative = {nullptr, 0}}, {.rva = 0xCBC970, .entry = {k35, 7}, .rip_relative = {nullptr, 0}}}, .object_rings = {{.rva = 0xCBBFE0, .entry = {k36, 6}, .rip_relative = {nullptr, 0}}}, .buffer_release = {.rva = 0x4FAFDB0, .entry = {k37, 5}, .rip_relative = {nullptr, 0}}, .watched_rings = {.rings = {k38, 2}, .thread_flags = 0x12D8, .thread_mask = 6, .live_counter = 0xABCE29C, .snapshot_counter = 0xABCE2A8}}}, .upscaler_mode = {true, {.pick = {.rva = 0x7E93F0, .entry = {k39, 11}, .rip_relative = {k40, 1}}, .caps = 0x7B9846C, .render_size = {.rva = 0x28EF680, .entry = {k5, 5}, .rip_relative = {nullptr, 0}}, .reset_sizes = {.rva = 0x26192A0, .entry = {k41, 8}, .rip_relative = {nullptr, 0}}, .reset_request = 0x75DE420}}, .capacities = {true, {.wc_heap = {{0x6186268, 0x4FD00000}, {0x61862B8, 0x89700000}}, .wc_heap_allocator = 0x71C2808, .wc_heap_alloc = {.rva = 0x221A620, .entry = {k42, 9}, .rip_relative = {nullptr, 0}}, .wc_heap_free = {.rva = 0x53EA000, .entry = {k2, 7}, .rip_relative = {nullptr, 0}}, .alias_pages = {{0x1D488AC, 0xB8, 0x1290}, {0x1D488B1, 0xBE, 0x2C60}}, .alias_page_table = 0x75EAEE0, .alias_page_table_uses = {{0x2473FA1, {0x4C, 0x8D, 0x1D}}, {0x2474079, {0x4C, 0x8D, 0x1D}}, {0x24740EC, {0x4C, 0x8D, 0x1D}}, {0x5EB278D, {0x4C, 0x8D, 5}}}, .backbuffer_budget = {{0x247AD45, 0xB8, 0x5200000}, {0x247AD4A, 0xB9, 0x4000000}}}}, .subrender = &k87, .viewports = {true, {.table = 0xA94BBB0, .record = 0x730, .index = {0xA210D10, 0xA210D14}, .thread_flags = 0x12D8, .thread_mask = 0x26, .camera = 0xC0, .perspective = 0x6D0}}, .bvh_alloc = {true, {.rva = 0x56ABF90, .entry = {k88, 6}, .rip_relative = {nullptr, 0}}}, .bvh_free = {true, {.rva = 0xBFAFB0, .entry = {k31, 5}, .rip_relative = {nullptr, 0}}}, .bvh_arena = {true, 0x8420808}, .bvh_alloc_fail = {true, 0x840DB20}, .view_pool_free = {true, {.rva = 0x4FB0580, .entry = {k89, 10}, .rip_relative = {k40, 1}}}, .stream_band = {true, {.rva = 0x4F50520, .entry = {k90, 5}, .rip_relative = {nullptr, 0}}}, .stream_rise = {true, {.rva = 0x4FCAB50, .entry = {k160, 7}, .rip_relative = {nullptr, 0}}}, .sun_shadow_quality = {true, {.rva = 0x980830, .entry = {k161, 7}, .rip_relative = {nullptr, 0}}}, .settings = {true, {.apply = {.rva = 0x1D70C40, .entry = {k91, 12}, .rip_relative = {nullptr, 0}}, .update = {.rva = 0xCAB420, .entry = {k31, 5}, .rip_relative = {nullptr, 0}}, .needs_update = {.rva = 0x4F6C90, .entry = {k92, 8}, .rip_relative = {nullptr, 0}}, .current_at = 0x848, .pending_flag_at = 0x2488, .restart_flag_at = 0x248B, .set_slot = 0x40}}, .copy_back = {true, {.view_init = {.rva = 0x1FE2E30, .entry = {k2, 7}, .rip_relative = {nullptr, 0}}, .views_setup = {.rva = 0x4F41850, .entry = {k23, 8}, .rip_relative = {nullptr, 0}}, .target_create = {.rva = 0x2913410, .entry = {k93, 6}, .rip_relative = {nullptr, 0}}, .targets_a_clear = {.rva = 0x5EBEA10, .entry = {k94, 11}, .rip_relative = {nullptr, 0}}, .copy_from_texture = {.rva = 0x979650, .entry = {k95, 7}, .rip_relative = {nullptr, 0}}, .free_copy_dest = {.rva = 0x1F79130, .entry = {k31, 5}, .rip_relative = {nullptr, 0}}, .query_item_create = {.rva = 0x29260E0, .entry = {k95, 7}, .rip_relative = {nullptr, 0}}, .query_read = {.rva = 0x1491356, .bytes = {0xE8, 0xE5, 0x15, 0xB4, 3}}, .calls = {.bits_per_element = 0x4D9F3C0, .thread_id = 0x63F0, .uav_target_create = 0x29134E0, .uav_target_create_square = 0x29134B0, .query_item_buffer = 0x1FB66C0, .fill_watersystemheightmap = 0xB4760, .fill_heightmap_bc7 = 0xB46E0, .fill_rgba8_256x128 = 0xB4670, .gpu_address = 0x4ECC8F0, .cmdlist_begin = 0x188430, .free = 0x4D9C130}, .globals = {.region_map_layout = 0x7EC8940, .views = {0x7ED03D0, 0x7EC8950, 0x7ED0410}, .query_sampler = 0x7EC8678, .query_scale = 0xA91D740, .context_list = 0x127C8, .context_begin = 0x12780, .tls_thread_id = 0x1438, .tls_thread_id_set = 0x1440}, .region_sample = {.rva = 0x51DCFF0, .entry = {k22, 8}, .rip_relative = {nullptr, 0}}, .set_b_sample = {.rva = 0x47640, .entry = {k96, 6}, .rip_relative = {nullptr, 0}}, .set_b = {.slot = 0x7B99A38, .kinds = {{0x7B996B0, 0x40, 1}, {0x7B99770, 0x78, 2}, {0x7B998D8, 0x40, 1}}, .record = 0x38, .pointers = {0x10, 0x28}, .written = 0x30}, .set_a_sample = {.rva = 0x124E100, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .set_a_pointers = {k97, 6}}}, .mip_counts = {true, {.add_entry = {.rva = 0xFCFB0, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .eligible = {.rva = 0xFCF00, .entry = {k98, 8}, .rip_relative = {nullptr, 0}}, .lower_caps = {.rva = 0x3E45000, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .expire = {.rva = 0x4E463F0, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .release = {.rva = 0x4E3AF50, .entry = {k31, 5}, .rip_relative = {nullptr, 0}}, .record_init = {.rva = 0x51AC1F0, .entry = {k99, 5}, .rip_relative = {nullptr, 0}}, .set_band = {.rva = 0x4DAC230, .entry = {k26, 6}, .rip_relative = {nullptr, 0}}, .slots = 0x9C3E108, .classes = 0x9C3E1D0, .limits = 0x9C3E1C0, .starved = 0x98D26D0, .pressure = 0x98CC2A6, .reserve = 0x98CC298, .used = 0x98D26D8, .budget = 0x9C3E060, .step = 0xAB5D020, .view = 0x7128818, .scales = 0x7128834, .mip_bias = 0x75B3120, .motion = 0x98D7800}}, .video_planes = {true, {.writeback = {.rva = 0x532F140, .entry = {k2, 7}, .rip_relative = {nullptr, 0}}, .no_textures_at = 0x198, .state_at = 0x1C4, .playing = 9, .set_at = 0x6C, .sets_at = 0x70, .set_stride = 0x50, .plane_stride = 0x10, .sets = 3, .planes = 5}}, .heap_events = {true, {.writeback = {.rva = 0x4E4B670, .entry = {k100, 5}, .rip_relative = {nullptr, 0}}, .flip = {.rva = 0x26784B0, .entry = {k101, 7}, .rip_relative = {k4, 1}}, .enqueue_lists = {.rva = 0x2A42D0, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .enqueue_batch = {.rva = 0x607530, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .discard_batch = {.rva = 0x1F6130, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .kick = {.rva = 0x57300, .entry = {k0, 5}, .rip_relative = {nullptr, 0}}, .kick_async = {.rva = 0x94460, .entry = {k0, 5}, .rip_relative = {nullptr, 0}}, .end_phase_submit = {.rva = 0x60780, .entry = {k102, 6}, .rip_relative = {nullptr, 0}}, .material_create = {.rva = 0x4F966A0, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .material_set_param = {.rva = 0x4F96890, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .material_copy_param = {.rva = 0x12808C0, .entry = {k32, 6}, .rip_relative = {nullptr, 0}}, .material_set_texture = {.rva = 0x4F669B0, .entry = {k32, 6}, .rip_relative = {nullptr, 0}}, .material_rebuild_textures = {.rva = 0x249A790, .entry = {k103, 5}, .rip_relative = {nullptr, 0}}, .material_bind = {.rva = 0x4DA8BD0, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .hit_record = {.rva = 0x4EE0570, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .hit_table_at = 0x40, .record_rebuild = {.rva = 0x4F3F640, .entry = {k5, 5}, .rip_relative = {nullptr, 0}}, .drawpacket_build = {.rva = 0x35A3B80, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .view_finish = {.rva = 0x31890, .entry = {k1, 6}, .rip_relative = {nullptr, 0}}, .view_items = {.view_at = 0x184, .lists = 0x8563F08, .list_stride = 0x10, .count_at = 4, .entries_at = 8, .entry = 0x18, .entry_entity_at = 8, .skip_at = 0x33C, .skip_bit = 4, .item_count_at = 0x2B0, .items_at = 0x160, .items_most = 0x17, .item_key_at = 0xA0, .view_shift = 0x19, .sub_shift = 0x17, .sub_mask = 3, .lod_lists_at = 0x28, .lods = 4, .list_entry = 4, .record_count_at = 0x20}, .frame_heaps = {.base = 0x77AE310, .state = 0x77AE340, .buffers = 0x77AE1D0, .buffer_stride = 0x18, .buffer_slots = 3, .sizes = 0x77AE260, .counts = 0x77AE280, .written_back = {1, 2, 3}, .cards = {4}, .gpupool = 0x77AE390, .gpupool_size = 0x77AE398, .frame_count = 0x6891A00}, .transient = {.pool_base = 0x75DF1B8, .pool_size = 0x75DF1D0, .page_count = 0x75DF1C8, .page_size = 0x75DF1CC, .batch_entries_at = 0x58, .entry_next_at = 0x70, .entry_freed_at = 0x68, .page_next_at = 0x38, .page_memory_at = 0x10, .entry_taken_at = 0x60, .page_next_taken_at = 0x30, .page_at = 0x88, .cursor_at = 0x90, .left_at = 0x98, .trim = 0x80, .context_cmdbuf_at = 0x12780, .submit_flag_at = 0xC, .submit_flag = 1}, .materials = {.handles_at = 0x30, .handle = 0x10, .stamp_at = 8, .block_count_at = 0, .block_sizes_at = 0x18, .params_at = 0x50, .param_stride = 0x10, .param_block_at = 8, .param_kind_at = 0xC, .param_constant = 3, .table_slots_at = 0xCFD, .table_slot = 4, .view_index_base = 0xA943AA8, .bind_root_at = 0, .bind_view_at = 1, .bind_textures_at = 2, .no_root_constant = 0xFF}, .record_pool = {.rebuild_at = 0x10, .index_mask = 0x3FFFFF, .pool = 0x8F237C8, .records_at = 0x10, .stride_at = 0x20, .record = 0x30}, .draw_record_at = 0x60, .draw_record = 0x5C}}, .rain_height_range = {true, {.prepare = {.rva = 0x200E050, .entry = {k93, 6}, .rip_relative = {nullptr, 0}}, .reads = {{.rva = 0x359DEFD, .bytes = {0xE8, 0x2E, 0xB5, 0xC0, 0xFD}}, {.rva = 0x359DF10, .bytes = {0xE8, 0x1B, 0xB5, 0xC0, 0xFD}}}, .range_at = 0xF50}}, .fence_wait = {true, {.rva = 0x4FB0AD0, .entry = {kFenceWait, 16}, .rip_relative = {nullptr, 0}}}, .fence_default_compare = {true, 0x10A330}, .constant_alignments = {k104, 6}},
};

constexpr vicious_game_mips_mips mips_rows[] = {
    {.blake3 = {"b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93", 64}, .residency_update = {.rva = 0x122CE0, .entry = {k22, 8}, .rip_relative = {nullptr, 0}}, .release_levels = {.rva = 0x121C70, .entry = {k42, 9}, .rip_relative = {nullptr, 0}}, .release_ready = {.rva = 0x4FD2620, .entry = {k105, 8}, .rip_relative = {nullptr, 0}}, .drop_ready = {.rva = 0x4FD26E0, .entry = {k23, 8}, .rip_relative = {nullptr, 0}}, .swap_in = {.rva = 0x43C4BF0, .entry = {k106, 8}, .rip_relative = {nullptr, 0}}, .slot_free_memory = {.rva = 0x516B5D0, .entry = {k21, 7}, .rip_relative = {nullptr, 0}}, .gpu_address = {.rva = 0x4ECC8F0, .entry = {k107, 7}, .rip_relative = {nullptr, 0}}, .write_view = {.rva = 0x501F530, .entry = {k96, 6}, .rip_relative = {nullptr, 0}}, .rewrite_view = {.rva = 0x4ECC510, .entry = {k96, 6}, .rip_relative = {nullptr, 0}}, .readback_once = {.rva = 0x123730, .entry = {k108, 10}, .rip_relative = {nullptr, 0}}, .init_loaded = {.rva = 0x325090, .entry = {k109, 8}, .rip_relative = {nullptr, 0}}, .release = {.rva = 0x4FB0460, .entry = {k37, 5}, .rip_relative = {nullptr, 0}}, .fills = {{.function = {.rva = 0xB4670, .entry = {k110, 12}, .rip_relative = {nullptr, 0}}, .view = 0x7ED0408, .texture = {.tag = VICIOUS_GAME_MIPS_VIEW_TEXTURE_GLOBAL, .global = 0x7C84470}, .layout = {.tag = VICIOUS_GAME_MIPS_VIEW_LAYOUT_FIXED, .fixed = 8}}, {.function = {.rva = 0xB46E0, .entry = {k31, 5}, .rip_relative = {nullptr, 0}}, .view = 0x7EC8948, .texture = {.tag = VICIOUS_GAME_MIPS_VIEW_TEXTURE_GETTER, .getter_call = 0x5CD6EE0, .getter_thrice = true}, .layout = {.tag = VICIOUS_GAME_MIPS_VIEW_LAYOUT_FIXED, .fixed = 0}}, {.function = {.rva = 0xB4760, .entry = {k31, 5}, .rip_relative = {nullptr, 0}}, .view = 0x7ED03C8, .texture = {.tag = VICIOUS_GAME_MIPS_VIEW_TEXTURE_GETTER, .getter_call = 0x5043E10, .getter_thrice = true}, .layout = {.tag = VICIOUS_GAME_MIPS_VIEW_LAYOUT_FIXED, .fixed = 2}}, {.function = {.rva = 0x1F2960, .entry = {k31, 5}, .rip_relative = {nullptr, 0}}, .view = 0x7ECEB48, .texture = {.tag = VICIOUS_GAME_MIPS_VIEW_TEXTURE_GETTER, .getter_call = 0x5043D40, .getter_thrice = true}, .layout = {.tag = VICIOUS_GAME_MIPS_VIEW_LAYOUT_FIXED, .fixed = 3}}, {.function = {.rva = 0x2DEC90, .entry = {k111, 12}, .rip_relative = {nullptr, 0}}, .view = 0x7ED0428, .texture = {.tag = VICIOUS_GAME_MIPS_VIEW_TEXTURE_GLOBAL, .global = 0x7C84480}, .layout = {.tag = VICIOUS_GAME_MIPS_VIEW_LAYOUT_FIXED, .fixed = 9}}, {.function = {.rva = 0x2E78200, .entry = {k112, 12}, .rip_relative = {nullptr, 0}}, .view = 0x7ECA1C8, .texture = {.tag = VICIOUS_GAME_MIPS_VIEW_TEXTURE_GETTER, .getter_call = 0x5043D70, .getter_thrice = false}, .layout = {.tag = VICIOUS_GAME_MIPS_VIEW_LAYOUT_BY_HEIGHT, .by_height_height = 0x840, .by_height_at = 0, .by_height_otherwise = 5}}, {.function = {.rva = 0x2E782A0, .entry = {k113, 12}, .rip_relative = {nullptr, 0}}, .view = 0x7ECBA48, .texture = {.tag = VICIOUS_GAME_MIPS_VIEW_TEXTURE_GETTER, .getter_call = 0x5043CE0, .getter_thrice = false}, .layout = {.tag = VICIOUS_GAME_MIPS_VIEW_LAYOUT_BY_HEIGHT, .by_height_height = 0x840, .by_height_at = 1, .by_height_otherwise = 6}}, {.function = {.rva = 0x2E78340, .entry = {k114, 12}, .rip_relative = {nullptr, 0}}, .view = 0x7ED03E8, .texture = {.tag = VICIOUS_GAME_MIPS_VIEW_TEXTURE_GETTER, .getter_call = 0x5043D10, .getter_thrice = false}, .layout = {.tag = VICIOUS_GAME_MIPS_VIEW_LAYOUT_BY_HEIGHT, .by_height_height = 0x420, .by_height_at = 4, .by_height_otherwise = 7}}}, .bc_level0 = {.rva = 0x56E1990, .entry = {k115, 6}, .rip_relative = {nullptr, 0}}, .wind_levels = {.rva = 0x9782F0, .entry = {k0, 5}, .rip_relative = {nullptr, 0}}, .rows_from_memory = {.rva = 0x404D770, .entry = {k103, 5}, .rip_relative = {nullptr, 0}}, .ramp_address = {.rva = 0x77A75D, .bytes = {0xE8, 0xDE, 0x81, 0x85, 4}}, .ramp_layout = {.rva = 0x77A876, .bytes = {0xE8, 0x45, 0xF3, 0x1F, 0}}, .calls = {.pool_release = 0x221C130, .round_size = 0x4FD2840, .file_offset = 0x4ED31E0, .file_object = 0x55C4FE0, .read = 0x1941B0, .issued_seq = 0x1940C0, .create_texture = 0x5204E60, .name_hash = 0x50E2130, .take_storage = 0x5454CA0, .release_ref = 0x4FB0380, .set_min_mip = 0x555EB70, .slot_set_min_mip = 0x4ECC4F0, .level_bytes = 0x3BDD2C0, .requested_bytes = 0x43C5080, .push_free = 0x516B6B0, .d3d_desc = 0x4ECC7F0, .view_alloc = 0x6DE60, .create_srv = 0x164EE0, .view_desc = 0x4ECC890, .create_placed_srv = 0x4ECC800, .publish_record = 0x4ECC830, .dict_ready = 0x4E3EE00, .texture_by_hash = 0x2E7220, .readback_item = 0x5CAC460, .item_free_dest = 0x1F79130, .item_free = 0x18EF680, .bits_per_element = 0x4D9F3C0, .linear_offset = 0x2484B50, .tls_init = 0x55DB994, .place_base = 0x4EC5580, .needs_state_track = 0x4EC5500, .alloc_state_track = 0x48D790, .plain_size = 0x979820, .create_resource = 0x193DE10, .view_init = 0x4EC5540, .view_params_clamp = 0x54DBDA0, .cpu_address_of = 0x4FD2940, .release_parts = 0x4FB0540, .readback_sync_level = 0x979590, .new16 = 0x4F97130, .item_free_source = 0x979E00, .array_reserve = 0x5791040, .row_pitch = 0x16F7250, .slice_pitch = 0x16F7280, .level_extent = 0x5151F10, .level_depth = 0x979900, .archetype_drawable = 0x4E91330, .alloc_aligned = 0x4D9C140, .free = 0x4D9C130}, .globals = {.classes = 0x9C3E1D0, .slots = 0x9C3E108, .jobs_pending = 0x9C3D808, .jobs_reading = 0x9C3D818, .jobs_reading_tail = 0x9C3D820, .tracked = 0xA943AB8, .readback_done = 0x8D42B44, .readback_dict = 0x8D42B40, .readback_texture = 0x8D42B48, .readback_item = 0x8D42B50, .readback_table = 0x8D42B60, .readback_hash = 0xC4A9C59F29BB24DDull, .tls_index = 0x6E08B2C, .loaded_vtable = 0x61E0370, .view_params_all = 0x615C120, .virtual_free = 0x6793A70, .view_layouts = 0x7EC88A0, .layout_vtable = 0x61ECEF0, .default_view = 0x999E9E0, .files = 0x929CF20}},
};

constexpr vicious_game_settings_setting settings_rows[] = {
    {.key = {"resolution", 10}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Resolution", 10}, .about = {"Output size the title renders at: its window, its back buffers and the targets sized from the output (the render size is a part of it).", 135}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_OUTPUT_SIZE, .output_size_width_at = 0x654, .output_size_height_at = 0x658}, .choices = {k116, 5}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_START, .start = {"the title makes its window and back buffers at this size once, at start", 71}}, .env = {true, {"VICIOUS_RESOLUTION", 18}}},
    {.key = {"frame_rate", 10}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Frame-rate cap", 14}, .about = {"Frames a second the title aims for: the frame interval it asks for and the least step of its game clock.", 104}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x660, .field_kind = VICIOUS_GAME_SETTINGS_KIND_U32}, .choices = {k117, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_FRAME_RATE", 18}}},
    {.key = {"upscaler", 8}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Upscaler", 8}, .about = {"What upscales the picture: NVIDIA DLSS, in place of the title's own, which renders at two thirds of the output size (off).", 122}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_UPSCALER}, .choices = {k118, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {true, {"VICIOUS_UPSCALER", 16}}},
    {.key = {"upscaler_mode", 13}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Upscaler mode", 13}, .about = {"Render size while DLSS upscales, each side as a part of the output's: dlaa 1 (the full size), ultra quality 0.77, quality 0.667, balanced 0.58, performance 0.5, ultra performance 0.333, to the nearest multiple of 16 pixels.", 223}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_UPSCALER_SCALE}, .choices = {k119, 6}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {true, {"VICIOUS_UPSCALER_SCALE", 22}}},
    {.key = {"upscaler_sharpening", 19}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Upscaler sharpening", 19}, .about = {"Sharpening of the upscaled picture: NVIDIA Image Scaling's under DLSS, none with the title's own upscaler. The title's own sharpening never runs with an upscaler.", 162}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_SHARPENING}, .choices = {k120, 11}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_SHARPENING", 18}}},
    {.key = {"sharpener", 9}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Sharpener", 9}, .about = {"What sharpens DLSS's picture when Upscaler sharpening is on: NVIDIA Image Scaling, or AMD FidelityFX CAS (contrast adaptive sharpening).", 136}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_SHARPENER}, .choices = {k156, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_SHARPENER", 17}}},
    {.key = {"frame_generation", 16}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Frame generation", 16}, .about = {"Pictures generated between the title's frames: one to five to each (2x to 6x; past 2x needs an RTX 50 card and is held to what the driver gives). Needs DLSS upscaling.", 167}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FRAME_GENERATION}, .choices = {k121, 6}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_FRAME_GENERATION", 24}}},
    {.key = {"frame_generator", 15}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Frame generator", 15}, .about = {"What generates the pictures between the title's frames: NVIDIA DLSS frame generation (through NVIDIA Streamline, which shows and paces them; RTX 40 and 50 cards).", 162}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FRAME_GENERATOR}, .choices = {k122, 1}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_FRAME_GENERATOR", 23}}},
    {.key = {"ray_tracing", 11}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Ray tracing", 11}, .about = {"The title's ray-traced shadows and lighting: full as the console preset has it; reduced turns its ray-traced shadows off; off turns every ray-traced switch off (faster, flatter lighting).", 187}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_RAY_TRACING}, .choices = {k123, 3}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {true, {"VICIOUS_RAY_TRACING", 19}}},
    {.key = {"graphics", 8}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Graphics", 8}, .about = {"Ultra holds every quality setting of the title that has an ultra level at ultra, and its ray-traced switches on, whatever the Untested page says. Costs frame rate.", 163}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_GRAPHICS}, .choices = {k124, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {true, {"VICIOUS_GRAPHICS", 16}}},
    {.key = {"fullscreen", 10}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Fullscreen", 10}, .about = {"The game's window: on is a borderless window over the whole monitor; exclusive gives the game the whole screen, borderless where Windows refuses. Alt+Enter also switches the window, without changing this setting.", 212}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FULLSCREEN}, .choices = {k163, 3}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_FULLSCREEN", 18}}},
    {.key = {"mfg_unlocker", 12}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"MFG Unlocker", 12}, .about = {"Someone else's mod (github.com/dashdogy/MFG-Unlocker, MIT), not included: the launcher gets it from its maker's page. It brings DLSS multi frame generation to RTX 40, DLSS frame generation to RTX 30 and 20, and XeSS multi frame generation to other cards, through Streamline (Frame generator: dlss). Loaded at the start, before the game's device, so a change here takes effect at the next start; its own menu opens with F7. Loaded, the layer's own RTX 40 unlock stands aside. NVIDIA does not support what it does.", 512}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_MFG_UNLOCKER}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_MFG_UNLOCKER", 20}}},
    {.key = {"dlss_mfg_unlock", 15}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"DLSS multi frame generation", 27}, .about = {"On an RTX 40 card: lets DLSS frame generation make 3x to 6x, as the MFG Unlocker does (Streamline's maximum and one check of NVIDIA's model changed in memory; nothing changes if their versions do not match). Turning it on takes effect at the next start, as Streamline reads its maximum when it starts; turned off, frame generation stays at 2x for the rest of the run. RTX 40 has no hardware pacing for more than 2x: pacing and latency may be worse. RTX 50 cards have it already.", 478}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_MFG_UNLOCK}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_DLSSG_UNLOCK", 20}}},
    {.key = {"memory_saver", 12}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Memory Saver", 12}, .about = {"Releases unused system memory sooner. Auto turns it on with 32 GB of installed RAM or less.", 91}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_MEMORY_SAVER}, .choices = {k126, 3}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_MEMORY_SAVER", 20}}},
    {.key = {"key_icons", 9}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Keyboard icons", 14}, .about = {"Key caps of your keys (bindings.ini) in place of the gamepad button pictures. Takes effect when the game next loads its icons (restart the game).", 145}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_KEY_ICONS}, .choices = {k158, 3}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_KEY_ICONS", 17}}},
    {.key = {"dualsense_triggers", 18}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"DualSense triggers", 18}, .about = {"A DualSense's adaptive triggers: they resist lightly and shake when the game shakes the triggers. Other pads: no effect.", 120}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_PAD_TRIGGERS}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_DS_TRIGGERS", 19}}},
    {.key = {"reflex", 6}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"NVIDIA Reflex", 13}, .about = {"The driver starts each frame's game tick as late as the card can take the frame, so what the pad does shows sooner. Boost also holds the card at its highest clock. NVIDIA cards.", 177}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_REFLEX}, .choices = {k127, 3}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_REFLEX", 14}}},
    {.key = {"texture_detail", 14}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Texture detail", 14}, .about = {"Streamed textures one or two levels coarser than the title asks for, at every distance: each level down takes about three quarters off the nearest textures' memory on the card. For a card whose memory fills (the VRAM row of the panel, F9).", 239}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_TEXTURE_DETAIL}, .choices = {k128, 3}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_TEXTURE_DETAIL", 22}}},
    {.key = {"anisotropic_filtering", 21}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Anisotropic filtering", 21}, .about = {"Sharper textures seen at a slant, such as roads and floors. Auto keeps the title's own filtering; 2x to 16x makes its smoothly filtered textures anisotropic. Takes effect at the next start.", 189}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_ANISOTROPY}, .choices = {k155, 5}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_ANISOTROPY", 18}}},
    {.key = {"scaling_mode", 12}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Render scale (title's)", 22}, .about = {"The title's own render size as a part of the output size; while DLSS upscales its size is used instead.", 103}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x594, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k129, 11}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"taa", 3}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Temporal anti-aliasing", 22}, .about = {"The title's temporal anti-aliasing: 0 turns it off, above 0 on (1 is the title's default).", 90}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4CC, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k130, 3}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"motion_blur", 11}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Motion blur", 11}, .about = {"The title's motion blur.", 24}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x56C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"motion_blur_limit", 17}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Motion blur limit", 17}, .about = {"Longest blur, the limit of the motion blur's length (the title's default is 16).", 80}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x570, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k131, 6}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"motion_blur_scale", 17}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Motion blur scale", 17}, .about = {"Strength of the motion blur, a factor on its length (the title's default is 1).", 79}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x574, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k132, 6}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"crowd_density", 13}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Crowd density", 13}, .about = {"People around the player.", 25}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_CROWD_DENSITY}, .choices = {k159, 6}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_CROWD_DENSITY", 21}}},
    {.key = {"traffic_density", 15}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Traffic density", 15}, .about = {"Vehicles around the player.", 27}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_TRAFFIC_DENSITY}, .choices = {k159, 6}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_TRAFFIC_DENSITY", 23}}},
    {.key = {"traffic_distance", 16}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Traffic distance", 16}, .about = {"How far away cars appear and stay.", 34}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_TRAFFIC_DISTANCE}, .choices = {kTrafficDistance, 3}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_TRAFFIC_DISTANCE", 24}}},
    {.key = {"ai_behavior", 11}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Behaviour level", 15}, .about = {"How finely people and animals decide what to do.", 48}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x688, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"ai_components", 13}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"People logic level", 18}, .about = {"How much of the thinking of people and drivers runs.", 52}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x68C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"ai_motion", 9}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Movement level", 14}, .about = {"How finely people and animals move.", 35}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x690, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"ai_time_slicing", 15}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Thinking rate", 13}, .about = {"How often people and drivers think again.", 41}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x694, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"physics_quality", 15}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Physics level", 13}, .about = {"How finely things fall, roll and break.", 39}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x6E8, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"vignette", 8}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Vignette", 8}, .about = {"Darkens the edges of the picture, also while aiming or moving fast. Off leaves it out at the next frame.", 104}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_SCREEN_VIGNETTE}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_VIGNETTE", 16}}},
    {.key = {"film_grain", 10}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Film grain", 10}, .about = {"The noise the game lays over the picture. Off leaves it out at the next frame.", 78}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FILM_GRAIN}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_FILM_GRAIN", 18}}},
    {.key = {"lens_flare", 10}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Lens flare", 10}, .about = {"The flares the sun and bright lights leave on the lens. Off leaves them out at the next frame.", 94}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_LENS_FLARE}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_LENS_FLARE", 18}}},
    {.key = {"chromatic_aberration", 20}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Chromatic aberration", 20}, .about = {"The colour fringes the game puts at the edges of the picture, as a camera lens would. Off leaves them out at the next frame.", 124}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_CHROMATIC_ABERRATION}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_CHROMATIC_ABERRATION", 28}}},
    {.key = {"colour_look", 11}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Colour look", 11}, .about = {"A colour filter of the layer's over the finished picture: vivid, warm, cool, film or black and white. Colour and contrast only. Off is the game's own picture.", 158}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_COLOUR_LOOK}, .choices = {kLooks, 6}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_COLOUR_LOOK", 19}}},
    {.key = {"field_of_view", 13}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Field of view", 13}, .about = {"The game camera's view, wider by the factor picked (1: the console default), at most 75 degrees high; the phone camera, scopes, cutscenes, mirrors and menus keep their own. At the next frame.", 191}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD_OF_VIEW}, .choices = {kFieldOfView, 5}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_FIELD_OF_VIEW", 21}}},
    {.key = {"field_of_view_driving", 21}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Field of view in vehicles", 25}, .about = {"The game camera's view while you drive, sail or fly, wider by the factor picked; same: as the field of view row. At the next frame.", 131}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD_OF_VIEW_DRIVING}, .choices = {kFieldOfViewDriving, 6}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_FIELD_OF_VIEW_DRIVING", 29}}},
    {.key = {"camera_shake", 12}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Camera shake", 12}, .about = {"How strong the camera's shakes are, as a part of the game's own; 0: none. Cutscenes keep theirs.", 96}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_CAMERA_SHAKE}, .choices = {kCameraShake, 5}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_CAMERA_SHAKE", 20}}},
    {.key = {"hdr", 3}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"HDR", 3}, .about = {"HDR10 output for a screen in HDR mode in Windows: the game renders for HDR, with the screen's own brightness range. Takes effect at the next start; off, or no screen in HDR, keeps SDR.", 184}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_HDR}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_HDR", 11}}},
    {.key = {"hdr_windows", 11}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"HDR switched on in Windows", 26}, .about = {"With HDR on and no screen in HDR mode: Windows' HDR mode is switched on for the main screen at the start, and off again at the end or, after a crash, at the next start. Takes effect at the next start.", 200}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_HDR_WINDOWS}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_HDR_WINDOWS", 19}}},
    {.key = {"hdr_peak", 8}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"HDR peak brightness", 19}, .about = {"The brightest the picture goes on an HDR screen, in nits. auto: what the screen says of itself. Takes effect at the next start.", 127}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_HDR_PEAK}, .choices = {kHdrPeak, 8}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_HDR_PEAK", 16}}},
    {.key = {"hdr_black", 9}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"HDR black level", 15}, .about = {"The darkest the picture goes on an HDR screen, in nits. auto: what the screen says of itself. Takes effect at the next start.", 125}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_HDR_BLACK}, .choices = {kHdrBlack, 5}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_HDR_BLACK", 17}}},
    {.key = {"hdr_menu", 8}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"HDR menu brightness", 19}, .about = {"How bright white is in the menus, the map and the panel on an HDR screen, in nits. auto: as Windows shows ordinary windows on that screen. Takes effect at the next start.", 170}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_HDR_MENU}, .choices = {kHdrMenu, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {true, {"VICIOUS_HDR_MENU", 16}}},
    {.key = {"gamma", 5}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Gamma", 5}, .about = {"The picture's gamma, 2.4 at the title's default of 15 (gamma x 0.0533 + 1.6).", 77}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x490, .field_kind = VICIOUS_GAME_SETTINGS_KIND_U32}, .choices = {k133, 31}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"ambient_lighting_quality", 24}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Ambient lighting quality", 24}, .about = {"Quality of the ambient lighting.", 32}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x494, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"sync_interval", 13}, .page = VICIOUS_GAME_SETTINGS_PAGE_PICTURE, .label = {"Sync interval", 13}, .about = {"Display refreshes a frame; it sets the frame rate only while the frame-rate cap is 0.", 85}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x664, .field_kind = VICIOUS_GAME_SETTINGS_KIND_U32}, .choices = {k134, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"desired_fps", 11}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Desired frame rate", 18}, .about = {"A frame rate the title keeps beside the cap; no reader of it was found.", 71}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x49C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_U32}, .choices = {k117, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"directional_shadow_quality", 26}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Sun shadow quality", 18}, .about = {"Quality of the sun's shadows.", 29}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4A0, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"global_illumination_quality", 27}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Global illumination quality", 27}, .about = {"Quality of the global illumination.", 35}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4A8, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"graphics_quality_preset", 23}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Graphics quality preset", 23}, .about = {"The title's graphics preset number; no reader of it was found.", 62}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4AC, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k136, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"lighting_quality", 16}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Lighting quality", 16}, .about = {"Quality of the lighting.", 24}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4B4, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"local_shadow_quality", 20}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Local shadow quality", 20}, .about = {"Quality of the shadows of local lights.", 39}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4B8, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"mirror_quality", 14}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Mirror quality", 14}, .about = {"Quality of mirror reflections.", 30}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4BC, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"particle_quality", 16}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Particle quality", 16}, .about = {"Quality of particles.", 21}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4C0, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"reflection_quality", 18}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Reflection quality", 18}, .about = {"Quality of reflections.", 23}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4C4, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"subsurface_scatter_quality", 26}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Subsurface scattering", 21}, .about = {"Quality of subsurface scattering (skin and the like).", 53}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4C8, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"tessellation", 12}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Tessellation", 12}, .about = {"Tessellation level.", 19}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4D0, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"texture_quality", 15}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture quality", 15}, .about = {"Texture quality; no reader of it was found.", 43}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4D4, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"async_compute_enabled", 21}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Asynchronous compute", 20}, .about = {"Lets the title run work on its asynchronous compute queue.", 58}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4F0, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"alpha_transmission", 18}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Light through thin surfaces", 27}, .about = {"Quality of light through thin surfaces (leaves, cloth).", 55}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4F4, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"bvh_quality", 11}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Ray-tracing structure quality", 29}, .about = {"Quality of the ray-tracing structures.", 38}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4F8, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"damage_models_enabled", 21}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Damage models", 13}, .about = {"Damage models of vehicles and objects.", 38}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4FC, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"decal_quality", 13}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Decal quality", 13}, .about = {"Quality of decals.", 18}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x500, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"decoration_resolution_shift", 27}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Decoration texture shift", 24}, .about = {"Resolution of decoration textures, as a power-of-two shift down.", 64}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x504, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k136, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"deepsurface_quality", 19}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Deep surface quality", 20}, .about = {"Quality of deep surfaces (snow, mud, sand that deforms).", 56}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x508, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"directional_screen_space_shadow_quality", 39}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Sun screen-space shadows", 24}, .about = {"Quality of the sun's screen-space shadows.", 42}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x50C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k136, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"fur_display_quality", 19}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Fur display quality", 19}, .about = {"Quality of fur.", 15}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x514, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"hair_gpu_memory_budget", 22}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Hair memory budget", 18}, .about = {"Memory budget of hair on the card.", 34}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x51C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"hair_quality", 12}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Hair quality", 12}, .about = {"Quality of hair.", 16}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x4B0, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"hair_simulation_quality", 23}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Hair simulation quality", 23}, .about = {"Quality of the hair simulation.", 31}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x520, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"lod_scale", 9}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Object detail distance", 22}, .about = {"Distance scale of object detail.", 32}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x524, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k137, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tex_lod_scale_global", 20}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture distance, all", 21}, .about = {"Texture detail distance scale, all textures.", 44}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x528, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k137, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tex_lod_scale_mat_high", 22}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture distance, high mat.", 27}, .about = {"Texture detail distance scale, high-detail materials.", 53}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x52C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k138, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tex_lod_scale_mat_med", 21}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture distance, medium mat.", 29}, .about = {"Texture detail distance scale, medium-detail materials.", 55}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x530, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k139, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tex_lod_scale_mat_low", 21}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture distance, low mat.", 26}, .about = {"Texture detail distance scale, low-detail materials.", 52}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x534, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k137, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tex_lod_scale_buildings", 23}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture distance, buildings", 27}, .about = {"Texture detail distance scale, buildings.", 41}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x538, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k137, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tex_lod_scale_objects", 21}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture distance, objects", 25}, .about = {"Texture detail distance scale, objects.", 39}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x53C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k137, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tex_lod_scale_hd", 16}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture distance, HD models", 27}, .about = {"Texture detail distance scale, high-detail models.", 50}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x540, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k137, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tex_lod_scale_orphan_hd", 23}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture distance, lone HD", 25}, .about = {"Texture detail distance scale, high-detail models without a parent.", 67}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x544, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k137, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tex_lod_scale_lod", 17}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture distance, distant", 25}, .about = {"Texture detail distance scale, distant models.", 46}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x548, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k140, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tex_lod_scale_slod1", 19}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture distance, far 1", 23}, .about = {"Texture detail distance scale, far models, level 1.", 51}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x54C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k141, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tex_lod_scale_slod2", 19}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture distance, far 2", 23}, .about = {"Texture detail distance scale, far models, level 2.", 51}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x550, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k142, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tex_lod_scale_slod3", 19}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture distance, far 3", 23}, .about = {"Texture detail distance scale, far models, level 3.", 51}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x554, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k143, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tex_lod_scale_slod4", 19}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture distance, far 4", 23}, .about = {"Texture detail distance scale, far models, level 4.", 51}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x558, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k144, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"small_cull_threshold", 20}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Small object cull size", 22}, .about = {"Size under which small objects are not drawn.", 45}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x55C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k145, 5}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"max_tex_upgrades_per_frame", 26}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture upgrades per frame", 26}, .about = {"Texture detail upgrades the streamer makes a frame at most.", 59}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x560, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k146, 6}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"texture_streaming_quality", 25}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture streaming quality", 25}, .about = {"Quality of texture streaming.", 29}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x564, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"lens_flares_screen_res_div_exponent", 35}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Lens flare resolution shift", 27}, .about = {"Resolution of lens flares, as a power-of-two division of the screen.", 68}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x568, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k147, 5}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"ped_max_texture_quality", 23}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"People texture limit", 20}, .about = {"Highest texture quality of people.", 34}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x57C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"particle_lighting_quality", 25}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Particle lighting quality", 25}, .about = {"Quality of the lighting of particles.", 37}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x578, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"ped_prop_max_texture_quality", 28}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"People props texture limit", 26}, .about = {"Highest texture quality of people's props.", 42}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x580, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"pom_quality", 11}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Parallax occlusion quality", 26}, .about = {"Quality of parallax occlusion mapping.", 38}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x584, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"rt_directional_shadows", 22}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Ray-traced sun shadows", 22}, .about = {"Ray-traced shadows of the sun.", 30}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x588, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k162, 3}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"rt_local_shadows", 16}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Ray-traced local shadows", 24}, .about = {"Ray-traced shadows of local lights.", 35}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x58C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k162, 3}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"rt_lod_light_shadows", 20}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Ray-traced distant lights", 25}, .about = {"Ray-traced shadows of distant lights.", 37}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x590, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"rt_dynamic_shadows", 18}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Ray-traced moving shadows", 25}, .about = {"Ray-traced shadows of moving objects.", 37}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x591, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"scattering_volume_quality", 25}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Fog scattering quality", 22}, .about = {"Quality of the light scattered in fog.", 38}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x598, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"shadow_alpha_shadow_quality", 27}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"See-through shadow quality", 26}, .about = {"Quality of shadows of see-through surfaces.", 43}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x59C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k162, 3}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"shadow_alpha_tinted_shadows", 27}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Tinted see-through shadows", 26}, .about = {"Tinted shadows of see-through surfaces.", 39}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5A0, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"shadow_grass_shadows", 20}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Grass shadows", 13}, .about = {"Quality of grass shadows.", 25}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5A4, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"shadow_long_shadows", 19}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Long shadows", 12}, .about = {"Long shadows.", 13}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5A8, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"shadow_particle_shadows", 23}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Particle shadows", 16}, .about = {"Shadows of particles.", 21}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5A9, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"shadow_soft_shadows", 19}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Soft shadows", 12}, .about = {"Soft shadows.", 13}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5AC, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"sharpen_intensity", 17}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Sharpening strength (adv.)", 26}, .about = {"A second sharpening strength, of the advanced part; no reader of it was found.", 78}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5B4, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k148, 8}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"ssro_sample_count", 17}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Screen-space samples", 20}, .about = {"Samples of the screen-space reflection and occlusion.", 53}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5B8, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k149, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"terrain_shadow_quality", 22}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Ground shadow quality", 21}, .about = {"Quality of the shadows the ground casts.", 40}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5C0, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"terrain_virtual_texture_quality", 31}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Ground texture room", 19}, .about = {"Room for the textures of the ground and the roads: 16, 22 or 32 pieces of 256 pixels each way.", 94}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5BC, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k162, 3}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"transfer_queues_enabled", 23}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Transfer queues", 15}, .about = {"Lets the title use its transfer queues.", 39}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5C4, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tree_quality", 12}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Tree quality", 12}, .about = {"Quality of trees.", 17}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5C8, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"tree_tessellation_enabled", 25}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Tree tessellation", 17}, .about = {"Tessellation of trees.", 22}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5CC, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"imposter_quality", 16}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Imposter quality", 16}, .about = {"Quality of imposters (flat stand-ins for distant objects).", 58}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5D0, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"vehicle_lod_bias", 16}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Vehicle detail bias", 19}, .about = {"Detail bias of vehicles.", 24}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5D4, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k150, 5}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"vehicle_max_texture_quality", 27}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Vehicle texture limit", 21}, .about = {"Highest texture quality of vehicles.", 36}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5D8, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"vehicle_hd_count", 16}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"High-detail vehicles", 20}, .about = {"Vehicles in high detail at once.", 32}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5DC, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k151, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"volumetrics_lighting_quality", 28}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Volumetric lighting quality", 27}, .about = {"Quality of the lighting of volumetric effects.", 46}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5E0, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"volumetrics_raymarch_quality", 28}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Volumetric ray march quality", 28}, .about = {"Steps along each ray through volumetric effects.", 48}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5E4, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"volumetrics_raymarch_resolution_unclamped", 41}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Volumetric full resolution", 26}, .about = {"Ray marching of volumetric effects at an unclamped resolution.", 62}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5E8, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"water_lighting_quality", 22}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Water lighting quality", 22}, .about = {"Quality of the lighting of water.", 33}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5EC, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"water_reflection_res_x", 22}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Water reflection width", 22}, .about = {"Width of the water reflection.", 30}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5F0, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k152, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"water_reflection_res_y", 22}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Water reflection height", 23}, .about = {"Height of the water reflection.", 31}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5F4, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k153, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"water_reflection_ssr", 20}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Water screen-space reflection", 29}, .about = {"Screen-space reflections on water.", 34}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x5F8, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"water_simulation_quality", 24}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Water simulation quality", 24}, .about = {"Quality of the water simulation.", 32}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x604, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_RESET}, .env = {}},
    {.key = {"water_surface_wave_sim_quality", 30}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Water wave simulation", 21}, .about = {"Quality of the water surface wave simulation.", 45}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x608, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"water_tessellation_quality", 26}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Water tessellation", 18}, .about = {"Tessellation of water.", 22}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x60C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k162, 3}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"weapon_max_texture_quality", 26}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Weapon texture limit", 20}, .about = {"Highest texture quality of weapons.", 35}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x610, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"world_height_shadow_quality", 27}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Height-map shadow quality", 25}, .about = {"Quality of the world height-map shadows.", 40}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x614, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k136, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"map_msaa", 8}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Map multisampling", 17}, .about = {"Multisampling of the map.", 25}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x618, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"vrs_enabled", 11}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Variable-rate shading", 21}, .about = {"Variable-rate shading.", 22}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x619, .field_kind = VICIOUS_GAME_SETTINGS_KIND_BOOL}, .choices = {k125, 2}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"timecycle_quality", 17}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Time-of-day quality", 19}, .about = {"Quality of the time-of-day effects.", 35}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x61C, .field_kind = VICIOUS_GAME_SETTINGS_KIND_I32}, .choices = {k135, 4}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
    {.key = {"manual_mip_bias", 15}, .page = VICIOUS_GAME_SETTINGS_PAGE_UNTESTED, .label = {"Texture level bias", 18}, .about = {"Texture level bias added by hand (below 0 sharper, above 0 blurrier).", 69}, .target = {.tag = VICIOUS_GAME_SETTINGS_TARGET_FIELD, .field_at = 0x620, .field_kind = VICIOUS_GAME_SETTINGS_KIND_F32}, .choices = {k154, 7}, .when = {.tag = VICIOUS_GAME_SETTINGS_WHEN_NOW}, .env = {}},
};

// Wish tossed at launch lone variable to tossed by.
constexpr bool launch_options_have_variables() {
    for (const auto& s : settings_rows)
        if (s.when.tag == VICIOUS_GAME_SETTINGS_WHEN_START && !s.env.some) return false;
    return true;
}
static_assert(launch_options_have_variables());

}  // Namespace

extern "C" const vicious_game_hooks_hooks* vicious_game_hooks_table(size_t* count) {
    *count = sizeof hooks_rows / sizeof hooks_rows[0];
    return hooks_rows;
}

extern "C" const vicious_game_mips_mips* vicious_game_mips_table(size_t* count) {
    *count = sizeof mips_rows / sizeof mips_rows[0];
    return mips_rows;
}

extern "C" const vicious_game_settings_setting* vicious_game_settings_table(size_t* count) {
    *count = sizeof settings_rows / sizeof settings_rows[0];
    return settings_rows;
}

