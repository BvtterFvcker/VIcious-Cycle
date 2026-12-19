// The frame generation unlocks' plain parts (cpp\gpu\present\mfgparts.h):
// Streamline's maximum found by its bytes, MFG Unlocker's menu key added
// once. Header only: no library is linked.
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <string>

#include "gpu/present/mfgparts.h"

using namespace vicious::gpu::present::mfg;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

bool matches(std::initializer_list<uint8_t> bytes) { return clamp_matches(std::data(bytes), bytes.size()); }

}  // namespace

void test_mfgparts_clamp_pattern() {
    // sl.dlss_g.dll 2.14.16 at file offset 0x58a02: mov edx,5; cmp ecx,edx; cmovb edx,ecx.
    check(matches({0xba, 5, 0, 0, 0, 0x3b, 0xca, 0x0f, 0x42, 0xd1}), "clamp: maximum 5");
    check(matches({0xba, 3, 0, 0, 0, 0x3b, 0xca, 0x0f, 0x42, 0xd1}), "clamp: maximum 3");
    // Another maximum, the nops already there, or another compare: not it.
    check(!matches({0xba, 4, 0, 0, 0, 0x3b, 0xca, 0x0f, 0x42, 0xd1}), "clamp: maximum 4 refused");
    check(!matches({0xba, 5, 0, 0, 0, 0x3b, 0xca, 0x90, 0x90, 0x90}), "clamp: nops refused");
    check(!matches({0xba, 5, 0, 0, 0, 0x3b, 0xc8, 0x0f, 0x42, 0xd1}), "clamp: other compare refused");
}

void test_mfgparts_menu_key() {
    check(with_menu_key("") == std::optional<std::string>("[Overlay]\r\nToggleKey=118\r\n"), "menu key: empty file");
    check(with_menu_key("[Overlay]\r\nScale=1\r\n[Keybinds]\r\nA=1\r\n") ==
              std::optional<std::string>("[Overlay]\r\nToggleKey=118\r\nScale=1\r\n[Keybinds]\r\nA=1\r\n"),
          "menu key: under [Overlay]");
    check(!with_menu_key("[Overlay]\r\nToggleKey = 45\r\n"), "menu key: one there stays");
    const std::optional<std::string> other = with_menu_key("[Keybinds]\r\nToggleKey=8\r\n");
    check(other && other->ends_with("[Overlay]\r\nToggleKey=118\r\n"), "menu key: other section's key");
}

int test_mfgparts_failures() { return failures; }
