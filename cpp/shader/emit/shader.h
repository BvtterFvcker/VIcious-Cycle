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
// Root SRV t255: bytes per element of the buffer view at each heap slot.
inline constexpr uint8_t SLOT_STRIDES = 255;
inline constexpr uint32_t SLOT_STRIDES_COUNT = 1u << 21;
// Root SRV t253: the bytes each raw view at a heap slot begins before the
// console's view it was made from.
inline constexpr uint8_t SLOT_SHIFTS = 253;
// t252: the host view slots of the stage's view tables.
inline constexpr uint8_t SLOT_TABLES = 252;
inline constexpr uint32_t CONSTANTS_IN_HEAP = 1u << 31;
inline constexpr uint32_t BYTES_IN_HEAP = CONSTANTS_IN_HEAP;
inline constexpr uint64_t CONSTANTS_REACH = 0x7fff'0000;
inline constexpr uint32_t LOOP_REPORT_ENTRIES = 1u << 16;
inline constexpr uint32_t MESH_REPORT_BUCKETS = 64;
inline constexpr uint32_t MESH_REPORT_DWORDS = 16;
namespace mesh_report_cell {
inline constexpr uint32_t GROUPS = 0, VERTICES = 1, VERTICES_DECLARED = 2, PRIMITIVES = 3, PRIMITIVES_DECLARED = 4,
                          OVER_MAX = 5, UNEQUAL = 6, CUT_PRIMITIVES = 7, CUT_VERTICES = 8, CUT_INDICES = 9,
                          FALLBACK_GROUPS = 10, USED = 11;
}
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
// is read at its index plus this dword (nv_user_zero, lower.h).
inline constexpr uint32_t USER_ZERO = 0x10a;

// ShaderFlags bits (metadata); finish gives their SFI0 feature bits.
namespace flags {
inline constexpr uint64_t RAW_BUFFERS = 1ull << 4, DOUBLES = 1ull << 2, EARLY_DEPTH = 1ull << 3,
                          STENCIL_REF = 1ull << 11, TYPED_UAV_LOADS = 1ull << 13, WAVE_OPS = 1ull << 19,
                          BARYCENTRICS = 1ull << 22, INT64 = 1ull << 20, ATOMIC_TYPED64 = 1ull << 27,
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
inline uint32_t loop_report_slot() { return heap_view_slot() + 1; }
inline uint32_t mesh_report_slot() { return heap_view_slot() + 2; }
std::pair<uint32_t, std::array<uint32_t, 4>> loop_report_entry(uint64_t hash, uint32_t offset);
std::optional<std::pair<uint64_t, uint32_t>> loop_report_read(std::array<uint32_t, 4> d);

// From the shader-wide switches (emit/mod, 5.6) and the ray-query sites
// (emit/sites, 5.5).
// The clean-up passes of the program being translated on this thread
// (VICIOUS_SHADER_OPT, held to by_hash's opt_passes_table entry where it has
// one); shader_opt_all: VICIOUS_SHADER_OPT alone, for the shader cache's key.
uint32_t shader_opt();
uint32_t shader_opt_all();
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
    uint64_t flags = 0;
    bool ordered_views = false;
    std::optional<std::array<uint32_t, 3>> threads;
    std::optional<uint32_t> wave_size;
    uint32_t lds_dwords = 0;
    size_t entry = 0;

    explicit Shader(bool pixel);

    bool flat_group() const;
    std::optional<std::array<uint32_t, 3>> host_threads() const;
    // nullptr when paired, else the reason.
    Why pair_lanes(uint32_t mode);
    V lds();
    V op(size_t block, std::string_view name, Attr attr, Ty ret, uint32_t opcode, std::vector<V> args);
    V user_data_handle();
    V root_cbv_handle(uint8_t slot);
    V root_srv_handle(uint8_t slot);
    V rtas_handle(uint8_t slot);
    V root_uav_handle(uint8_t slot);
    V sampler_handle(size_t block, uint32_t n);
    V annotate(size_t block, V h, uint32_t props0, uint32_t props1);
    V heap_handle(size_t block, V index, bool sampler, bool nonuniform, std::pair<uint32_t, uint32_t> props);
    void report_loop(size_t block, uint64_t hash, uint32_t offset);
    V mesh_report_handle(size_t block);
    void kill_by_quad_mask(size_t block, size_t position, V mask);
    // The finished container (the shader is spent).
    std::vector<uint8_t> finish();

private:
    std::optional<V> lds_;
    V main_;

    V handle_from_binding(uint8_t slot, uint8_t kind);
    void fix_user_data_size(uint32_t size);
    std::optional<Md> signature_md(const std::vector<SigElement>& elements);
};

}  // namespace vicious::shader::emit
