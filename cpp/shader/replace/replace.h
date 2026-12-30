// Our own compiled shaders in place of the translator's output, chosen by
// the title program's hash (the binding contract: shaders/replace/README.md).
//
// The folder is VICIOUS_SHADER_REPLACE=<folder> when that is set, else the
// first that exists of shader-replace in the executable's folder (a
// distribution's layout), then ..\shader-replace and ..\..\shader-replace
// from it (the build tree). `vicious run` and `translate` stop at their
// start, with the folders they looked for, when none is found or it cannot
// be read (open): the programs the layer runs are those with their
// replacements.
//
// VICIOUS_SHADERS=native uses every file of the folder. Without it the
// title's own programs run, translated, and no file is used in their place;
// one that does not translate is not drawn and named in the log. A file with
// a `when` line still comes in when the player picked what it names.
//
// The folder holds <hash>.<stage>.dxil: the 16 hex digits the layer prints
// for a program, and vertex, pixel, compute or mesh. Only the code is
// replaced: the translation still runs (or comes from the shader cache,
// which therefore never holds a replacement) and its HostShader is kept, its
// dxil swapped for the file's bytes. So a replacement binds a subset of what
// the translation binds; that is checked against the container's PSV0 at the
// program's first use, as are its inputs and outputs (misfit).
//
// The folder is read once per process, at open; every file is checked then
// and a file that is not a usable container is refused with one line. A
// refused file, or a replacement whose bindings the host does not declare or
// whose inputs or outputs do not fit, leaves the translation in place.
//
// Beside a container, <hash>.<stage>.views declares the structure views the
// replacement traces with ray queries (View): what the translation of a
// program in sites' table declares when its walk is substituted, for a
// program whose walk is not. apply adds them to the translation's interface.
// A view declared with `positions` also has its top level's instance array
// and the pool of the triangles' positions bound,
// for the replacement's position reads. A `heap` line says the replacement
// also traces structures it picks from the view heap by index, which the
// layer shows in their slots.
//
// A program that does not translate has no interface to take. Its
// replacement comes with <hash>.<stage>.interface (Interface): the interface
// is made from the console's layout and that file (without_translation).
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "shader/emit/emit.h"
#include "shader/emit/sites.h"
#include "shader/native/native.h"

namespace vicious::shader::replace {

// The root UAV u<SLOT_POOL> space1 of a replacement that declares
// positions: the pool, read only (the game's rt module binds it).
inline constexpr uint8_t SLOT_POOL = emit::sites::SLOT_POOL;
// The root UAV u<SLOT_INSTANCES + k> space1: the instance array of the top
// level bound at t<SLOT_RTAS + k>.
inline constexpr uint8_t SLOT_INSTANCES = emit::sites::SLOT_INSTANCES;
// The root parameter a view declared `from` another program's carries (no
// real one: root parameters stop at 63); its dword is the index of its
// source in structure_sources.
inline constexpr uint8_t FROM_SLOT = 255;

// The layer's name of a translated program's stage; null for another.
const char* stage_name(native::HwStage stage);

// Reads the folder, once. Called at the start of `vicious run` and
// `translate`, before any program is translated; each stops on the error,
// which names the folders looked for. Empty when it was read.
std::optional<std::string> open();

// The folder the replacements come from; none where there is none.
std::optional<std::filesystem::path> folder_in_use();

// What identifies the replacements a run would use: the folder and each
// file's name, size and time of change.
std::array<uint8_t, 32> fingerprint();

// Puts the replacement for program `hash` of `stage`, if the folder has a
// usable one and it is used (the choice, or a program whose own code cannot run
// here), in place of `host`'s code, with the structure views it declares in
// place of the translation's. The file's path when it did.
std::optional<std::filesystem::path> apply(std::string_view hash, std::string_view stage, emit::HostShader& host);

// Program `hash` of `stage` does not translate: said if the folder has a
// replacement for it, which then is not used.
void untranslated(std::string_view hash, std::string_view stage);

// Whether the replacement in use for program `hash` of `stage` brings its own
// interface (an .interface file): it is made for that one, whatever the
// translation's is.
bool own_interface(std::string_view hash, std::string_view stage);

// For program `hash` of `stage`, which does not translate or whose replacement
// brings its interface (own_interface), the interface its .interface file asks
// for, if the folder has both: what apply then puts the replacement in. Made
// from the console layout `native`.
std::optional<emit::HostShader> without_translation(std::string_view hash, std::string_view stage,
                                                    const native::NativeProgram& native);

// The structure views that the `from` lines of the folder's .views files take
// theirs from, by index (the dword of such a view): the program's hash and its
// view k. Empty before open.
std::vector<std::pair<std::string, uint8_t>> structure_sources();
// Whether the replacement in use for program `hash` picks structures from the
// view heap (its .views file's heap line).
bool heap_structures(std::string_view hash);

// Whether program `hash`'s vertex replacement (its .views file's `rects` line,
// not refused this run) takes six triangle-list vertices for each of the
// title's three-vertex rectangles: its pipelines draw rectangles without the
// geometry stage.
bool rects_six(std::string_view hash);

// Why the inputs and outputs of the replacement `file` for `stage` do not fit
// those of the translation it stands for; empty where they do. What it reads
// has to be given to the translation at the same place (in a vertex program:
// under the same name), what the translation gives it has to give there. What
// the card makes itself (a vertex's number, a front face) is free.
std::string misfit(std::string_view stage, std::span<const uint8_t> file, std::span<const uint8_t> translation);

// Programs replaced, files refused and files for programs that do not
// translate (and have no interface of their own), since the start.
std::array<uint64_t, 3> counts();

// The diagnostics report's line.
void report();

}  // namespace vicious::shader::replace
