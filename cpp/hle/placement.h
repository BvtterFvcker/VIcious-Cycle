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
// either's on the record side's own processors or beside them.
enum class Side : uint32_t { Title = 0, Layer = 1, Record = 2 };

// Reads the mode and has the layer's frame threads bound as they start. Once,
// before title code runs.
void start();
// The calling thread runs title code: the console's float mode, and bound
// where the title's threads run. Called first by such a thread.
void title_thread();
// Flush-to-zero and denormals-are-zero on the calling thread, as the console
// runs title code.
void console_float_mode();

// The rank (THREAD_PRIORITY_*) a thread of the title gets for the one it asks:
// below normal for idle and lowest, as with every processor busy a thread of
// those two waits seconds for its turn, and the threads that bring textures in
// are among them; at most above normal for a job worker (`job`) on a host that
// holds them (`held`), so that none stands over the threads a frame waits for;
// any other as asked.
constexpr int rank_given(int asked, bool job, bool held) {
    if (asked == THREAD_PRIORITY_IDLE || asked == THREAD_PRIORITY_LOWEST) return THREAD_PRIORITY_BELOW_NORMAL;
    if (job && held && asked > THREAD_PRIORITY_ABOVE_NORMAL && asked <= THREAD_PRIORITY_TIME_CRITICAL)
        return THREAD_PRIORITY_ABOVE_NORMAL;
    return asked;
}

// The processors the title's and the layer's frame threads are bound to.
std::optional<size_t> bound_to();
// Binds `thread` to `mask`; false where the host refused.
bool bind_mask(HANDLE thread, Side side, size_t mask);
// The processor's own name for itself; empty where it has none.
std::string processor_name();
// The processors of `mask` as text: "8-12", "0-7, 13".
std::string listed(uint64_t mask);

// The slow cores of a hybrid host within the process's processors.
std::optional<size_t> slow_cores();
// A bulk pool's start, said once per pool.
void bulk_pool(std::string_view pool, size_t threads);
// Binds the calling bulk worker of `pool` to the slow cores, once the pipelines
// of the start are made.
void bulk_thread(std::string_view pool);

const Module& module();

}  // namespace vicious::hle::placement
