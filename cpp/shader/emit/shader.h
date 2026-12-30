// A DXIL vertex, pixel, compute, mesh or geometry shader under
// construction: the module, the dx.op declarations it calls, its signatures
// and bound resources, and the metadata and container that wrap it up
// (SM 6.6, validator 1.6).
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "shader/emit/container.h"
#include "shader/emit/module.h"

namespace vicious::shader::emit {

// Where the shader reads its user data: b0 in this space.
inline constexpr uint32_t USER_DATA_SPACE = 0;
// Where immediate samplers are bound: s<n> in this space.
inline constexpr uint32_t SAMPLER_SPACE = 0;
// Where root CBVs and SRVs are bound: b<root parameter>, t<root parameter>.
inline constexpr uint32_t ROOT_CBV_SPACE = 1;
// Where a compute program reads constants of its view tables straight from root CBVs:
// b<n> here, n below TABLE_CBVS. A root CBV starts on 256 bytes and the
// console's constants on 16: the first root constant of b<TABLE_CBV_ROWS> has the rows of 16 bytes
// each one's constants begin after its start, four bits a register.
// It reads raw buffer views of its tables the same way: t<n> here, n
// below TABLE_SRVS, which starts where the view does. A root SRV has no end of its own: root constant 1 + n of
// b<TABLE_CBV_ROWS> is the bytes the view gives (a multiple of four), past which
// the program's reads are zeros (Module::fence_reads), less one for each of the
// three dwords behind them that its buffer does not hold.
inline constexpr uint32_t TABLE_CBV_SPACE = 2;
inline constexpr uint32_t TABLE_CBVS = 8;
inline constexpr uint32_t TABLE_SRVS = 8;
inline constexpr uint32_t TABLE_CBV_ROWS = 15;
// The most bytes a buffer's reads go over (Shader::op).
inline constexpr uint32_t BUFFER_REACH = 0x7fff'ffc0;
// The last byte read through one: a root CBV shows 64 KiB from its start.
inline constexpr uint32_t TABLE_CBV_REACH = 65536 - 15 * 16;
// Root SRV t255: bytes per element of the buffer view at each heap slot.
inline constexpr uint8_t SLOT_STRIDES = 255;
inline constexpr uint32_t SLOT_STRIDES_COUNT = 1u << 21;
// Root SRV t253: the bytes each raw view at a heap slot begins before the
// console's view it was made from.
inline constexpr uint8_t SLOT_SHIFTS = 253;
// What that list holds for a slot that shows a ray-tracing structure (no raw
// view begins so many bytes early).
inline constexpr uint32_t SHOWS_STRUCTURE = 0x80;
// t252: the host view slots of the stage's view tables.
inline constexpr uint8_t SLOT_TABLES = 252;
inline constexpr uint32_t CONSTANTS_IN_HEAP = 1u << 31;
inline constexpr uint32_t BYTES_IN_HEAP = CONSTANTS_IN_HEAP;
inline constexpr uint64_t CONSTANTS_REACH = 0x7fff'0000;
// Title memory by address: t254 the page directory, u253 the faults.
inline constexpr uint8_t SLOT_MEMORY = 254;
inline constexpr uint8_t SLOT_FAULTS = 253;
inline constexpr uint32_t MEMORY_PAGES = 1u << 21;
inline constexpr uint32_t MEMORY_FAULTS = 4096;
// RootType::Other codes of user-data dwords the host computes or sets.
inline constexpr uint32_t USER_MEMORY_BASE = 0x100;
inline constexpr uint32_t USER_VIEW_ADDRESS = 0x101;
inline constexpr uint32_t USER_VIEW_BIAS = 0x103;
inline constexpr uint32_t USER_GROUP_BASE = 0x104;
inline constexpr uint32_t USER_QUAD_MASK = 0x109;
// Set to 0 by the host: on NVIDIA every user-data row of a graphics program
// is read at its index plus this dword (nv_user_zero, lower.h), on every host
// in a program with a replacement (by_hash::user_zero_table).
inline constexpr uint32_t USER_ZERO = 0x10a;

// ShaderFlags bits (metadata); finish gives their SFI0 feature bits.
namespace flags {
inline constexpr uint64_t RAW_BUFFERS = 1ull << 4, DOUBLES = 1ull << 2, EARLY_DEPTH = 1ull << 3,
                          STENCIL_REF = 1ull << 11, TYPED_UAV_LOADS = 1ull << 13, WAVE_OPS = 1ull << 19,
                          BARYCENTRICS = 1ull << 22, HALVES = 1ull << 5 | 1ull << 23, INT64 = 1ull << 20, ATOMIC_TYPED64 = 1ull << 27,
                          ATOMIC_HEAP64 = 1ull << 32, RAYTRACING_TIER_1_1 = 1ull << 25, ROVS = 1ull << 18,
                          RESOURCE_HEAP = 1ull << 30, SAMPLER_HEAP = 1ull << 31;
}

// The null slot ending the host view heap (0: no limit), and the null slot
// ending the title's slots in it (0: none).
void set_view_heap_limit(uint32_t null_slot);
uint32_t view_heap_limit();
void set_view_title_limit(uint32_t null_slot);
uint32_t view_title_limit();
inline uint32_t heap_view_slot() { return view_title_limit() + 1; }

// The clean-up passes of the program being translated on this thread: all of
// them, or what by_hash's opt_passes_table names for it (emit.cpp).
uint32_t shader_opt();
bool is_rtas_slot(uint8_t slot);

struct Types {
    Ty void_, i1, i32, f32, handle, props, bind, cbuf_ret, res_ret;
};

// What a geometry shader declares: triangles in, strips out on stream 0.
struct Geometry {
    uint32_t max_vertices = 0;
};

class Shader {
public:
    Module m;
    Types t;
    bool pixel = false;
    std::vector<SigElement> inputs, outputs;
    std::vector<SigElement> prims;  // a mesh shader's per-primitive outputs
    std::optional<Mesh> mesh;
    std::optional<Geometry> geometry;
    uint32_t user_data = 0;  // dwords of user data read (0: no buffer)
    uint32_t samplers = 0;   // immediate samplers s0..
    uint64_t cmp_samplers = 0;
    std::vector<std::pair<uint8_t, V>> root_cbvs, root_srvs, root_uavs;
    // The root CBVs in TABLE_CBV_SPACE, each with its constants' first row, and
    // the root SRVs there, each with its view's bytes.
    std::vector<std::tuple<uint8_t, V, V>> table_cbvs, table_srvs;
    // The root constants of b<TABLE_CBV_ROWS>, known before the first is read.
    uint32_t table_words = 1;
    uint64_t flags = 0;
    bool ordered_views = false;
    bool coherent_views = false;  // every writable heap view globally coherent (amd_forms)
    std::optional<std::array<uint32_t, 3>> threads;
    std::optional<uint32_t> wave_size;
    uint32_t lds_dwords = 0;
    size_t entry = 0;

    explicit Shader(bool pixel);

    bool flat_group() const;
    std::optional<std::array<uint32_t, 3>> host_threads() const;
    // The module told the group and wave it runs in (Module::group_threads).
    void tell_group();
    // nullptr when paired, else the reason.
    Why pair_lanes(uint32_t mode);
    V lds();
    V op(size_t block, std::string_view name, Attr attr, Ty ret, uint32_t opcode, std::vector<V> args);
    V user_data_handle();
    V root_cbv_handle(uint8_t slot);
    // The root CBV b<reg> of a table's constants (TABLE_CBV_SPACE) and the row
    // they begin at.
    std::pair<V, V> table_cbv_handle(uint8_t reg);
    // The root SRV t<reg> of a table's raw buffer view there, likewise.
    V table_srv_handle(uint8_t reg);
    V root_srv_handle(uint8_t slot);
    V rtas_handle(uint8_t slot);
    V root_uav_handle(uint8_t slot);
    V sampler_handle(size_t block, uint32_t n);
    V annotate(size_t block, V h, uint32_t props0, uint32_t props1);
    V heap_handle(size_t block, V index, bool sampler, bool nonuniform, std::pair<uint32_t, uint32_t> props);
    void kill_by_quad_mask(size_t block, size_t position, V mask);
    // The finished container (the shader is spent).
    std::vector<uint8_t> finish();

private:
    std::optional<V> lds_;
    V main_;
    std::optional<V> table_words_;

    V handle_from_binding(uint8_t slot, uint8_t kind);
    // Register `n` of TABLE_CBV_SPACE (kind 0: an SRV, 2: a CBV).
    V table_binding(uint32_t n, uint8_t kind, uint32_t shape, uint32_t size);
    // Root constant `n` of b<TABLE_CBV_ROWS>.
    V table_word(uint32_t n);
    void fix_user_data_size(uint32_t size);
    std::optional<Md> signature_md(const std::vector<SigElement>& elements);
};

}  // namespace vicious::shader::emit
