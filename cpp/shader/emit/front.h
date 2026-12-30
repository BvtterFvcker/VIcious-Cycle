// The translator's stages as the entry (emit.cpp) calls them: building,
// structurisation, resource tracking and I/O raising of a native program,
// each throwing ir::Error, with the thread-wide switches they read (a
// pixel program's killed lanes going on with their quad, and a stripped
// form's left-out branches kept as marks).
#pragma once

#include <optional>
#include <tuple>
#include <unordered_set>
#include <vector>

#include "shader/io/io.h"
#include "shader/ir/ir.h"
#include "shader/native/native.h"
#include "shader/resource/resource.h"
#include "shader/structure/structure.h"

namespace vicious::shader::ir {

// Whether a stripped form of the program being translated on this thread
// keeps the branches it leaves out as marks (the programs by_hash's stripped
// gone list names); see with_gone.
bool gone_on();
void set_gone(bool on);

// Runs `f` with gone_on as `on`, restoring it after.
template <class F>
decltype(auto) with_gone(bool on, F&& f) {
    struct Back {
        bool was;
        ~Back() { set_gone(was); }
    } back{gone_on()};
    set_gone(on);
    return f();
}

}  // namespace vicious::shader::ir

namespace vicious::shader::emit::front {

// Whether a pixel program's killed lanes go on with their quad (on unless
// inside without_live_quads).
bool live_quads();
void set_live_quads(bool on);

// `f` with a pixel program's killed lanes leaving at the kill on their own
// bit, as every lane-mask branch is taken: for a program whose form with
// them going on with their quad does not translate.
template <class F>
decltype(auto) without_live_quads(F&& f) {
    struct Back {
        bool was;
        ~Back() { set_live_quads(was); }
    } back{live_quads()};
    set_live_quads(false);
    return f();
}

// The program of `native` as built (spill::build), a compute program's one
// group barrier reached by every wave (ir::all_meet).
ir::Program build(const native::NativeProgram& native);

// The per-lane form of `p`; structure_wide with the branches that close the
// blocks of `wide` kept as the console has them.
structure::Structured structure(const ir::Program& p);
structure::Structured structure_wide(const ir::Program& p, const std::unordered_set<size_t>& wide);

// Every descriptor and scalar address of `p` traced to the root parameters
// of `native`; `lanes` (none: per-lane descriptors chosen by control flow
// are refused) as structure gave it.
resource::Resources track(const ir::Program& p, const native::NativeProgram& native,
                          const structure::Structured* lanes);

// The I/O of `p`, built from `native`.
io::Io raise(const ir::Program& p, const native::NativeProgram& native);

// The stripped forms (ir::without_early_outs, without_skips) with gone_on.
std::optional<ir::Program> without_early_outs(const ir::Program& p);
std::optional<ir::Program> without_skips(const ir::Program& p, bool deep);

// A copy of the join for each (predecessor, join, destination) edge.
ir::Program thread_edges(const ir::Program& p, const std::vector<std::tuple<size_t, size_t, size_t>>& edges);

}  // namespace vicious::shader::emit::front
