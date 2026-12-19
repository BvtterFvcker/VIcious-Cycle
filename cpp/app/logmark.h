// Ctrl+F8 writes a numbered mark into the log (logmark.cpp).
#pragma once

namespace vicious::app::logmark {

// Starts the key's watcher thread (VICIOUS_LOG_MARK=0: not started). Call
// once, at load.
void start();

}  // namespace vicious::app::logmark
