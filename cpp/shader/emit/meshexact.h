// VICIOUS_MESH_EXACT: mesh programs tell the host their own vertex and
// primitive counts instead of the declared maxima.
//
// The console program sends its counts from thread 0 in one allocation
// request (s_sendmsg 9, m0 = vertices | primitives << 12), inside a branch
// only thread 0 takes; DXIL wants one setMeshOutputCounts that dominates
// every output write, with the same values in every thread. The two count
// values are made in the block before that branch, which every lane runs
// (plan): the call goes at that block's exit.
//
// Modes (unset, 0: off, today's translation byte for byte):
// - report: the maxima stay live; thread 0 of each group adds its counts to
//   the host's report buffer, the host prints them; programs are tallied by
//   class at translation (summary).
// - verify: report plus must-be-zero counters (cut_*, over_max, unequal),
//   still with the maxima live, and at translation the exact form is lowered
//   as well and compared with the live one (shape_mismatch).
// - 1: live exact counts, no report buffer. A program without a plan keeps
//   the maxima, counted by reason.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "shader/emit/container.h"
#include "shader/ir/ir.h"

namespace vicious::shader::emit::meshexact {

enum class MeshExact : uint8_t { Off, Report, Verify, Live };

// The switch's value for this mode.
const char* name(MeshExact m);
// Whether translations add to the report buffer.
inline bool counts(MeshExact m) { return m == MeshExact::Report || m == MeshExact::Verify; }

// The switch as set, and the value it was set to when that is none of the
// known ones (then off).
const std::pair<MeshExact, std::optional<std::string>>& mesh_exact_setting();

// The mode a lowering on this thread runs in, over the switch (with_mode).
std::optional<MeshExact>& forced_mode();

// The mode translations run in: VICIOUS_MESH_EXACT (part of the shader
// cache's key), or the one with_mode sets.
MeshExact mesh_exact();
// Whether a lowering on this thread runs under with_mode.
bool forced();

// Runs `f` with lowerings on this thread in mode `m` (verify's second, exact
// lowering).
template <class F>
decltype(auto) with_mode(MeshExact m, F&& f) {
    struct Back {
        std::optional<MeshExact> was;
        ~Back() { forced_mode() = was; }
    } back{std::exchange(forced_mode(), m)};
    return f();
}

// Where the counts are and where the call goes.
struct Plan {
    // IR block D: the request block's immediate dominator; the call goes at
    // its exit.
    size_t block = 0;
    ir::Value vertices = 0, primitives = 0;
};

// The count plan of mesh program `p` whose exports lie in `export_blocks`;
// throws Refused (why there is none).
Plan plan(const ir::Program& p, const std::unordered_set<size_t>& export_blocks, uint16_t alloc_req);

// Whether host block `dom` dominates every block of `blocks` in the graph
// `succ` from `entry`.
bool dominates_all(const std::vector<std::vector<size_t>>& succ, size_t entry, size_t dom,
                   const std::vector<size_t>& blocks);

// What verify compares between the live (maxima) lowering and the exact one
// of a program: the outputs' signatures and declared maxima, the count calls
// and output writes, the wave size; and, of the exact one, whether its count
// call dominates every output write in the host's own block graph (true for
// the maxima form, whose call is in the entry block).
struct Shape {
    uint32_t count_calls = 0;
    uint32_t vertex_stores = 0;
    uint32_t primitive_stores = 0;
    uint32_t index_writes = 0;
    std::vector<SigElement> outputs;
    std::vector<SigElement> prims;
    std::pair<uint32_t, uint32_t> max{};
    std::optional<uint32_t> wave;
    bool dominated = false;
    bool operator==(const Shape&) const = default;
};

// Counts one lowered mesh program in `cls` (a static name).
void tally(const char* cls);
// Counts one comparison of verify's two forms.
void tally_shape(bool same, uint64_t hash);

// The translation-time tally as one line (none with the switch off): mesh
// programs lowered this run by class, and in verify the comparisons of the
// two forms.
std::optional<std::string> summary();

}  // namespace vicious::shader::emit::meshexact
