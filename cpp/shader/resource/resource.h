// Resource tracking (decision 0003): where each descriptor a program uses
// comes from, in terms of the root signature.
//
// Root parameters arrive in user SGPRs: a descriptor table as the 32-bit heap
// address of its range (the code sets the high half to 0), a root descriptor
// as a 64-bit buffer address, root constants as themselves. A root signature
// with dynamic resources (SM 6.6) adds the 32-bit base addresses of both
// heaps; a descriptor is then loaded from one of them at an index the code
// computes. The code loads table descriptors from heap memory with
// s_load_dword*, and builds a buffer descriptor around a root descriptor's
// address itself. Each descriptor operand and each scalar memory address is
// traced through the SSA values back to those parameters, by data flow:
// copies, phis that agree, and additions.
#pragma once

#include <cstdint>
#include <optional>
#include <tuple>
#include <vector>

#include "shader/ir/ir.h"
#include "shader/structure/structure.h"

namespace vicious::shader::resource {

using ir::Value;

// The hardware stage a program runs as.
enum class Stage : uint8_t { Ls, Hs, Es, Gs, Vs, Ps, Ms, Cs };

// The SGPR holding user-data dword `index`: merged stages (and mesh shaders,
// which run as one) have 8 system SGPRs first.
inline uint8_t user_sgpr(Stage s, uint8_t index) {
    switch (s) {
        case Stage::Ls:
        case Stage::Hs:
        case Stage::Es:
        case Stage::Gs:
        case Stage::Ms:
            return uint8_t(index + 8);
        default:
            return index;
    }
}

enum class RootType : uint8_t { Constants, Descriptor, Table, ImmediateSampler, ResourceHeap, SamplerHeap, Other };

struct RootParam {
    RootType root = RootType::Other;
    uint32_t other = 0;  // RootType::Other's number
    uint32_t table_offset_dwords = 0;
    uint32_t sgprs = 0;  // user SGPRs from user_data on
    uint32_t base_register = 0;
    uint8_t user_data = 0;  // first user-data dword
    uint8_t slot = 0;       // index of the parameter in the root signature
};

// An instruction: block and index.
using Site = std::pair<size_t, size_t>;

// Address::param of the program's own code (a constant table after it).
constexpr size_t kCode = SIZE_MAX;
// Address::param of title memory at an address no root parameter gives.
constexpr size_t kMemory = SIZE_MAX - 1;

// A byte address: a root parameter's, plus a constant and at most one value
// the program computes.
struct Address {
    size_t param = 0;
    uint32_t offset = 0;
    Value dynamic = ir::kNone;
};

enum class SourceKind : uint8_t { Loaded, Built, Constant, Phi, Select, Fetched, Lanes, LanePhi };

struct Source {
    SourceKind kind = SourceKind::Constant;
    Site load{0, 0};  // Loaded, Fetched
    uint8_t first = 0;
    Address address;  // Built
    uint32_t bits = 0;
    uint32_t words[2] = {0, 0};
    std::vector<uint32_t> constant;  // Constant
    size_t block = 0;                // Phi, LanePhi
    Value value = 0;                 // Select: the SCC value; Lanes: the mask's low dword
    std::vector<Source> args;        // Phi, Select, Lanes, LanePhi
    std::vector<bool> some;          // LanePhi: whether each arg is there
};

enum class Role : uint8_t { Resource, Sampler };

struct Descriptor {
    Site site;
    Role role = Role::Resource;
    Source source;
};

struct RootIndexedView {
    uint8_t table_slot = 0;
    uint8_t constant_slot = 0;
    uint32_t constant_dword = 0;
    uint32_t byte_offset = 0;
    uint8_t shift = 0;
};

// Where a ray-tracing node test reads its nodes: a resource of the host, or
// title memory (memory = true) with the descriptor's dwords 1 and 3.
struct BvhNodes {
    bool memory = false;
    uint32_t word1 = 0, word3 = 0;
};

struct Waterfall {
    std::vector<Site> compares;
    std::vector<Value> reads;
    std::vector<Site> loads;
};

struct Resources {
    std::vector<std::pair<Site, Address>> scalar;
    std::vector<Descriptor> descriptors;
    std::vector<RootIndexedView> root_indexed_views;
    std::vector<std::tuple<Value, size_t, uint32_t>> params;
    std::vector<Site> lane_copied;
    Waterfall waterfall;
    std::vector<std::pair<Site, BvhNodes>> bvh;
};

// The parts of a structurisation the tracking reads.
struct Lanes {
    const structure::Bools* bools = nullptr;
    std::vector<structure::LaneExit> exits;
    std::vector<std::vector<structure::Bool>> guards;
    std::vector<structure::Bool> reach;
    std::vector<std::pair<Value, structure::Bool>> masks;
    std::vector<std::pair<std::pair<Value, Value>, structure::Bool>> paired_masks;
};

// Traces every descriptor and scalar address of `p`, which runs as `stage`,
// to the root parameters in `layout`. Fails on the first one it cannot
// trace. `lanes`, `p` as one lane runs it, tells which paths the lanes that
// access a per-lane descriptor took (none: per-lane descriptors chosen by
// control flow are refused).
bool track(const ir::Program& p, const std::vector<RootParam>& layout, Stage stage, const Lanes* lanes,
           Resources& out, ir::Error& error);

// The 32-bit value of an inline constant operand.
std::optional<uint32_t> inline_constant(uint8_t code);

}  // namespace vicious::shader::resource
