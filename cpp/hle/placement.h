// Which of the host's processors the title runs on (placement.cpp).
#pragma once

#include <windows.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "hle/registry.h"

namespace vicious::hle::placement {

// Whose a bound thread is: the title's, the layer's frame threads', or
// either's bound by class under the record side's reserve.
enum class Side : uint32_t { Title = 0, Layer = 1, Record = 2 };

// VICIOUS_BULK_CORES, for the layer's bulk workers: off (the default);
// report, said and nothing bound; 1, each worker binds itself to the slow
// cores as it starts; after_warm, as 1 once the pipeline warm is over.
enum class BulkMode : uint32_t { Off = 0, Report = 1, On = 2, AfterWarm = 3 };

// Reads the mode, has the layer's frame threads bound as they start, starts
// the record side and the boost lines. Once, before title code runs.
void start();
// The calling thread runs title code: the console's float mode, and bound
// where the title's threads run. Called first by such a thread.
void title_thread();
// Flush-to-zero and denormals-are-zero on the calling thread, as the console
// runs title code (unless VICIOUS_DENORMALS=keep).
void console_float_mode();

// The processors the title's and the layer's frame threads are bound to.
std::optional<size_t> bound_to();
// Binds `thread` to `mask`; false where the host refused.
bool bind_mask(HANDLE thread, Side side, size_t mask);
// The processors of `mask` as text: "8-12", "0-7, 13".
std::string listed(uint64_t mask);

BulkMode bulk_mode();
// The slow cores of a hybrid host within the process's processors.
std::optional<size_t> slow_cores();
// A bulk pool's start, said once per pool.
void bulk_pool(std::string_view pool, size_t threads);
// Binds the calling bulk worker of `pool` to the slow cores by the mode.
void bulk_thread(std::string_view pool);

// The process's wake boost as the title's calls, passed on, leave it.
bool boost_disabled_as_passed();
std::optional<bool> boost_now();
const char* boost_now_text();
// Sets the process's wake boost off (1) or on (0); whether it was taken.
bool set_boost(int disable);

const Module& module();

}  // namespace vicious::hle::placement
