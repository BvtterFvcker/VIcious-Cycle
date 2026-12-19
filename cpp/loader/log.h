// Log lines from the loader's C++, under the module the line belongs to
// (cpp\core\log.h, cpp\core\log_targets.cpp).
#pragma once

#include <string>
#include <string_view>

#include "bridge/loader.h"
#include "core/log.h"

namespace vicious::loader {

enum class Level : int32_t { Error = 1, Warn = 2, Info = 3, Debug = 4, Trace = 5 };

inline void log(Level level, std::string_view target, const std::string& text) {
    vicious::core::log_line(vicious::core::Area::Loader, int32_t(level), target, text);
}

}  // namespace vicious::loader
