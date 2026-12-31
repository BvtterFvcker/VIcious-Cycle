// The log (Hydrogen phase 7.2): one writer for every line of the program, in
// the form the log always had:
//
//   2026-12-12T12:24:53.636138Z DEBUG ThreadId(40) vicious_gpu::dlss: message
//
// A line costs its caller the formatting and an append under a short lock;
// a thread of the log's own writes the lines to standard error (logs\ in a
// run) in batches, off the frame threads. Errors and the end of the run
// flush at once (log_flush; the C runtime's exit and the crash report call
// it).
//
// Filter with VICIOUS_LOG:
// `VICIOUS_LOG=vicious_loader=trace,info`: comma-separated directives, each
// `target=level`, `level` or `target`; the longest target that begins the
// line's target decides, a bare level decides the rest. Without it: info,
// and debug for every target starting `vicious`. A build without
// diagnostics logs info and above whatever the filter asks for.
//
// Levels:
// - error: something failed and has consequences the layer cannot cover
//   (the device is removed, a call with no fallback fails).
// - warn: something went wrong or is not supported and the layer fell back
//   in a way that may show. Once per kind, with a count if it repeats;
//   never for an expected event.
// - info, what a release build shows: what is running (build, console,
//   title, device, the settings and switches in effect, the upscaler),
//   milestones, and the periodic frame line. A few dozen lines at the start,
//   then a few lines each report.
// - debug, what a diagnostics build shows: the periodic reports of counters,
//   once-per-kind notes, the debugging switches' states, and events that
//   come at most a few hundred times a run.
// - trace: one line per object, call or frame beyond that; shown only when
//   VICIOUS_LOG asks for it.
//
// Form: a message starts with its subject and a colon (`copy queue: ...`),
// then what happened in plain words; a report says what it counts and over
// what (`per frame`); every number has a label and a unit; identifiers are
// fields (`hash=...`); no history or commentary; a count that shows a wrong
// premise when it is not 0 says `expected 0`; a long report continues on
// lines indented two spaces, none much past 200 characters.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace vicious::core {

// Whose short target a line names: the area's table gives the module path
// it is written under (log_targets.cpp); Full is a module path already.
enum class Area : uint8_t { Gpu, Hle, Loader, Prompts, Translator, Full };

// 1 error, 2 warn, 3 info, 4 debug, 5 trace.
bool log_on(Area area, int32_t level, std::string_view target);
void log_line(Area area, int32_t level, std::string_view target, std::string_view text);
// Every line taken so far written out before this returns.
void log_flush();
// (Big body falls: each smoke sign scratched as it wanders in, squatting for no hunter's paw longer than a blink. `ends`
// no: it stood up again.)
void log_ending(bool ends);
// The filter read and the writer started (the program's start; the first
// line does it otherwise). Its exit function then runs after every later
// one.
void log_start();

// The module path of an area's short target (log_targets.cpp).
std::string_view log_path(Area area, std::string_view target);

// The calling thread as the lines name it: its description ("unnamed"
// without one) and its number, `name ThreadId(nn)`.
std::string log_thread_text();

}  // namespace vicious::core
