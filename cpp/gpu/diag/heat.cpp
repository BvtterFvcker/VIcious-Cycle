// Diagnostics: the PC's heat, clocks and power in the log.
//
// Every 30 s a line: the graphics card's temperature, clocks, power against
// its limit, performance state and what holds its clocks down (from the
// driver's own nvml.dll in Windows' folder, NVIDIA only), and the processor's
// speed against its rated one (Windows' counter, 100 % = the rated clock).
// A laptop that is hot, or runs on less power, shows here.
#include "gpu/diag/heat.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <windows.h>

#include <pdh.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <thread>

#include "gpu/common.h"

namespace vicious::gpu::diag {
namespace {

constexpr std::string_view TARGET = "vicious_gpu::heat";
constexpr auto EVERY = std::chrono::seconds(30);

// The driver's library: every call gives 0 when it went well.
class Card {
public:
    Card() {
        const HMODULE m = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m) return;
        const auto get = [&](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(GetProcAddress(m, name));
            return f != nullptr;
        };
        int (*start)() = nullptr;
        int (*first)(unsigned, void**) = nullptr;
        if (!get(start, "nvmlInit_v2") || !get(first, "nvmlDeviceGetHandleByIndex_v2") || !get(heat_, "nvmlDeviceGetTemperature") ||
            !get(clock_, "nvmlDeviceGetClockInfo") || !get(power_, "nvmlDeviceGetPowerUsage") || !get(limit_, "nvmlDeviceGetEnforcedPowerLimit") ||
            !get(held_, "nvmlDeviceGetCurrentClocksThrottleReasons") || !get(state_, "nvmlDeviceGetPerformanceState"))
            return;
        if (start() != 0 || first(0, &card_) != 0) card_ = nullptr;
    }
    // Empty: no such card, or the driver says nothing.
    std::string text() const {
        unsigned heat = 0;
        if (!card_ || heat_(card_, 0, &heat) != 0) return {};
        std::string s = std::format("card {} C", heat);
        unsigned graphics = 0, memory = 0;
        if (clock_(card_, 0, &graphics) == 0 && clock_(card_, 2, &memory) == 0) s += std::format(", {} MHz, memory {} MHz", graphics, memory);
        unsigned power = 0, limit = 0;
        if (power_(card_, &power) == 0) s += std::format(", {:.0f} W", power / 1000.0);
        if (limit_(card_, &limit) == 0) s += std::format(" of {:.0f}", limit / 1000.0);
        int state = 0;
        if (state_(card_, &state) == 0) s += std::format(", state P{}", state);
        unsigned long long why = 0;
        if (held_(card_, &why) == 0) {
            struct Reason {
                unsigned long long bit;
                std::string_view name;
            };
            constexpr Reason REASONS[] = {{0x4, "power limit"}, {0x8, "slowed down"}, {0x20, "heat (driver)"}, {0x40, "heat (card)"}, {0x80, "power brake"}};
            std::string names;
            for (const Reason& r : REASONS)
                if (why & r.bit) names += (names.empty() ? "" : ", ") + std::string(r.name);
            s += "; held down by: " + (names.empty() ? std::string("nothing") : names);
        }
        return s;
    }

private:
    void* card_ = nullptr;
    int (*heat_)(void*, int, unsigned*) = nullptr;
    int (*clock_)(void*, int, unsigned*) = nullptr;
    int (*power_)(void*, unsigned*) = nullptr;
    int (*limit_)(void*, unsigned*) = nullptr;
    int (*held_)(void*, unsigned long long*) = nullptr;
    int (*state_)(void*, int*) = nullptr;
};

// The processor's speed over the time since the last look, in % of its rated clock.
class Processor {
public:
    Processor() {
        if (PdhOpenQueryW(nullptr, 0, &query_) != ERROR_SUCCESS) return;
        ok_ = PdhAddEnglishCounterW(query_, L"\\Processor Information(_Total)\\% Processor Performance", 0, &speed_) == ERROR_SUCCESS;
        if (ok_) PdhCollectQueryData(query_);
    }
    std::string text() {
        PDH_FMT_COUNTERVALUE v{};
        if (!ok_ || PdhCollectQueryData(query_) != ERROR_SUCCESS ||
            PdhGetFormattedCounterValue(speed_, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &v) != ERROR_SUCCESS)
            return {};
        return std::format("processor at {:.0f}% of its rated clock", v.doubleValue);
    }

private:
    PDH_HQUERY query_ = nullptr;
    PDH_HCOUNTER speed_ = nullptr;
    bool ok_ = false;
};

}  // namespace

void heat_watch() {
    static std::atomic<bool> on{false};
    if (on.exchange(true, std::memory_order_relaxed)) return;
    std::thread([] {
        const Card card;
        Processor processor;
        for (;;) {
            std::this_thread::sleep_for(EVERY);
            const std::string a = card.text(), b = processor.text();
            if (a.empty() && b.empty()) return;
            SYSTEM_POWER_STATUS power{};
            const bool battery = GetSystemPowerStatus(&power) && power.ACLineStatus == 0;
            log(Level::Info, TARGET, std::format("heat: {}{}{}{}", a, a.empty() || b.empty() ? "" : "; ", b, battery ? "; on battery" : ""));
        }
    }).detach();
}

}  // namespace vicious::gpu::diag

#endif  // VICIOUS_DIAGNOSTICS
