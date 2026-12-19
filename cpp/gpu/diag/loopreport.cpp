// The loop report (diagnostics builds, `VICIOUS_LOOP_REPORT=1`): which
// translated loops end at the translator's iteration limit and not by their
// own test (the translator's loop report).
//
// A translation made with the switch stores, where the limit stops a lane,
// its program's hash and the loop header's console offset into a buffer
// every view heap shows at one slot (`vicious_translator_loop_report_slot`,
// `show`). The buffer lies in memory the CPU maps: the report, with the
// diagnostics report, says each loop the first time its entry is found, and
// clears what it read, so an entry two loops share shows both in turn.
#include <windows.h>

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>

#include "bridge/translator.h"
#include "gpu/common.h"
#include "gpu/descriptor/host.h"
#include "gpu/host/host.h"
#include "gpu/memory/shared.h"
#include "shader/emit/shader.h"

namespace {

using namespace vicious::gpu;
using resource::Com;

constexpr std::string_view TARGET = "vicious_gpu::loopreport";

// The buffer's dwords: four an entry.
constexpr size_t DWORDS = size_t(vicious::shader::emit::LOOP_REPORT_ENTRIES) * 4;

struct Made {
    Com<ID3D12Resource> buffer;
    uint32_t* data = nullptr;
};

// (never destroyed: the process's end lets nothing go)
host::Once<std::optional<Made>>& MADE = *new host::Once<std::optional<Made>>();

const Made* made() {
    const std::optional<Made>& m = MADE.get_or_init([]() -> std::optional<Made> {
        const host::Host* h = host::host();
        if (!h) return std::nullopt;
        auto got = h->shared_buffer(memory::Pool::Diagnostics, uint64_t(DWORDS) * 4);
        if (!got) return std::nullopt;
        host::name(got->first.get(), [] { return std::string("loop report"); });
        logf(Level::Debug, TARGET,
             "loop report: translated loops stopped by the iteration limit are named (VICIOUS_LOOP_REPORT) slot={}",
             vicious_translator_loop_report_slot());
        return Made{std::move(got->first), reinterpret_cast<uint32_t*>(got->second)};
    });
    return m ? &*m : nullptr;
}

std::mutex FOUND_LOCK;
// The loops found so far, by program and loop offset: the reports that
// found each.
std::map<std::pair<uint64_t, uint32_t>, uint64_t>& FOUND = *new std::map<std::pair<uint64_t, uint32_t>, uint64_t>();

}  // namespace

extern "C" {

// Shows the report's buffer in view heap `heap` (just made, borrowed) at the
// slot shaders store through, if the switch is on and `first_dynamic`, the
// heap's first dynamic slot, puts that slot where shaders know it.
void vicious_gpu_loopreport_show(const void* heap, uint32_t first_dynamic) {
    if (vicious_translator_loop_report() == 0) return;
    const uint32_t slot = vicious_translator_loop_report_slot();
    if (first_dynamic + 1 != slot) {
        logf(Level::Warn, TARGET,
             "loop report: not shown in a view heap whose slots lie elsewhere first_dynamic={} slot={}", first_dynamic,
             slot);
        return;
    }
    if (const Made* m = made()) {
        auto* h = static_cast<descriptor::HostHeap*>(const_cast<void*>(heap));
        h->raw_uav_at(slot, m->buffer.get(), 0, uint64_t(DWORDS) * 4);
    }
}

// Says the loops stopped by the limit since the last report.
void vicious_gpu_loopreport_report(void) {
    if (!MADE.get()) return;
    const std::optional<Made>& m = *MADE.get();
    if (!m) return;
    volatile uint32_t* data = m->data;
    std::lock_guard hold(FOUND_LOCK);
    uint64_t again = 0, torn = 0;
    for (size_t entry = 0; entry < DWORDS / 4; ++entry) {
        // Shaders store into it while it is read and cleared: an entry read or
        // cleared in the middle of a store is told by its mark, and its loop
        // stores again on its next stop.
        uint32_t d[4];
        for (size_t i = 0; i < 4; ++i) d[i] = data[entry * 4 + i];
        if ((d[0] | d[1] | d[2] | d[3]) == 0) continue;
        for (size_t i = 0; i < 4; ++i) data[entry * 4 + i] = 0;
        uint64_t hash = 0;
        uint32_t offset = 0;
        if (vicious_translator_loop_report_read(d, &hash, &offset) == 0) {
            ++torn;
            continue;
        }
        const uint64_t reports = ++FOUND[{hash, offset}];
        if (reports == 1)
            logf(Level::Warn, TARGET,
                 "loop report: a translated loop was stopped by the iteration limit (said once per loop) hash={:016x} "
                 "loop_at={:#x}",
                 hash, offset);
        else
            ++again;
    }
    std::set<uint64_t> programs;
    for (const auto& [k, _] : FOUND) programs.insert(k.first);
    logf(Level::Debug, TARGET,
         "  loop report: loops stopped by the iteration limit since the start, their programs, those found again "
         "since the last report, entries read in the middle of a store loops={} programs={} stopped_again={} "
         "torn_entries={}",
         FOUND.size(), programs.size(), again, torn);
}

}  // extern "C"
