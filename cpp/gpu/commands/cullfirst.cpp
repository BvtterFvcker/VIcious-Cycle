// `VICIOUS_CULL_FIRST`: the culling chain's pipelines are waited for and
// never skipped (cullfirst.h).
#include "gpu/commands/cullfirst.h"

#include <string>

#include "bridge/gpupipeline.h"
#include "gpu/common.h"

namespace vicious::gpu::commands {

namespace {
constexpr std::string_view TARGET = "vicious_gpu::cullfirst";

std::string_view trimmed(std::string_view s) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}
}  // namespace

bool cullfirst_on() {
    static const bool ON = [] {
        const std::string v = env("VICIOUS_CULL_FIRST");
        const bool on = trimmed(v) != "0";
        logf(Level::Info, TARGET,
             "culling: the title's culling chain waits for its pipelines and is never skipped (VICIOUS_CULL_FIRST) "
             "on={}",
             on);
        return on;
    }();
    return ON;
}

}  // namespace vicious::gpu::commands

// What the pipeline modules ask.
extern "C" {

int32_t vicious_gpu_cullfirst_on(void) { return vicious::gpu::commands::cullfirst_on() ? 1 : 0; }

int32_t vicious_gpu_cullfirst_of_container(const char* stage, size_t stage_len, const uint8_t* bytes, size_t len) {
    const std::string_view s = stage ? std::string_view(stage, stage_len) : std::string_view();
    return vicious::gpu::commands::cullfirst_of_container(s, bytes, bytes ? len : 0) ? 1 : 0;
}

}  // extern "C"
