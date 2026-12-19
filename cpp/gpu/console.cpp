// Which console the title runs on. Titles pick settings (resolution,
// memory budgets) by it, so the user chooses; Series X unless told.
#include "gpu/common.h"

namespace {

constexpr size_t GIB = size_t(1) << 30;
std::atomic<bool> g_series_s{false};

}  // namespace

extern "C" {

// Set before the title starts.
void vicious_gpu_console_set(int32_t series_s) {
    g_series_s.store(series_s != 0, std::memory_order_relaxed);
}

int32_t vicious_gpu_console_current(void) {
    return g_series_s.load(std::memory_order_relaxed) ? 1 : 0;
}

// Title memory in bytes: (GPU-optimal, standard). Series X in the advanced
// configuration; Series S has one range, counted as standard (7,776 MiB,
// the published console-mode figure).
// shortcut: later system updates gave Series S titles more (amount not
// published here); the title sizes nothing from this figure (it goes by
// the device type), so update it if a title does.
void vicious_gpu_console_title_memory(int32_t series_s, size_t* gpu_optimal, size_t* standard) {
    if (series_s) {
        *gpu_optimal = 0;
        *standard = size_t(7776) << 20;
    } else {
        *gpu_optimal = 10 * GIB;
        *standard = 7 * GIB / 2;
    }
}

const char* vicious_gpu_console_name(int32_t series_s, size_t* len) {
    const char* name = series_s ? "Xbox Series S" : "Xbox Series X";
    *len = std::strlen(name);
    return name;
}

}  // extern "C"
