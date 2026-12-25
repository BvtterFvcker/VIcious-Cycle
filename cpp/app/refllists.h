#pragma once

#include <cstdint>

namespace vicious::app::refllists {

// The reflections' tile lists freed once at the renderer's teardown. Before
// the title runs, for the build the hook tables know. Also the reflections' direct resolve at global
// illumination ultra (VICIOUS_REFL_DIRECT, on unless 0).
void install(uintptr_t base);

}  // namespace vicious::app::refllists
