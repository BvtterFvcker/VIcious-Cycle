// DXIL emission: a console vertex, pixel, compute or mesh shader as a PC DXIL
// container (SM 6.6) that host D3D12 accepts. Compute shaders keep the
// console's thread-group size; one that depends on the lane layout
// (cross-lane operations) declares the console's wave size (WaveSize), so the
// host device must support it.
//
// What the host binds for a translated shader (HostShader):
//
// * User data at b0, space 0 (32-bit root constants or a constant buffer, per
//   stage): dword `index` holds a root parameter's value, as UserData lists.
//   A root-constant dword is the constant. A view table (CBV/SRV/UAV) is the
//   byte offset of its list in t<SLOT_TABLES> times 8 (below); a sampler
//   table is the byte offset of its first descriptor in its heap, the
//   descriptor index times 16 (the console's descriptor size). The code adds
//   offsets in the console's units (32 bytes a view descriptor, 16 a
//   sampler). The heap bases of dynamic resources are 0 and not listed.
// * Descriptors through SM 6.6 ResourceDescriptorHeap[] and
//   SamplerDescriptorHeap[]. The root signature needs
//   CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED and SAMPLER_HEAP_DIRECTLY_INDEXED.
//   - A view descriptor loaded through a root parameter of type Table is the
//     view at the heap slot the host wrote in dword (address / 32) of the raw
//     buffer t<SLOT_TABLES> in ROOT_CBV_SPACE (listed in root_srvs): the
//     stage's lists of host view slots, one per view table.
//   - A table's constant view is no descriptor of its own: the dword of its
//     list says where its constants lie, in the raw view of the title memory
//     the card reads in place (heap_view_slot, by offset: CONSTANTS_IN_HEAP)
//     or at the start of a raw view the host made for them, and the scalar
//     loads of the console code read raw bytes there.
//   - A sampler descriptor through a table, and any descriptor through the
//     heap itself (root types ResourceHeap, SamplerHeap: an index the program
//     computes), is at the index the console address gives: the host heaps
//     keep the title's order for the title's own slots. A computed view index
//     is clamped to view_title_limit, the null slot that ends the title's
//     slots in the host heap.
// * Immediate samplers as static samplers s<n>, space 0, n the position in
//   samplers (the console sampler words) and static_samplers (the same
//   decoded into a D3D12 static sampler description). Comparison sampling:
//   an immediate sampler it uses has a comparison filter there (bit 0x80); a
//   heap sampler it uses must be a comparison sampler on the host.
// * Root CBVs and root SRVs (raw buffers) as root descriptors b<i> / t<i> in
//   ROOT_CBV_SPACE, i the title's root parameter index (root_cbvs,
//   root_srvs); the address the title sets is the buffer's.
// * Vertex fetch. The title's mesh and vertex programs fetch vertices
//   themselves with typed-format loads (tbuffer_load_format_*): the format
//   (8_8_8_8 unorm, 16_16 snorm, 2_10_10_10 unorm, 8_8_8_8 and 16_16_16_16
//   uint...) is in the instruction, so the translation reads raw bytes and
//   converts them itself. Their descriptors are built around a root SRV
//   (stride 1, no record limit): the host binds the root SRV t<slot> above
//   with the address the title sets, nothing more. The vertex index, the
//   stride and the attribute offset are the shader's own arithmetic on data
//   in that buffer (per-stream headers), not descriptor fields.
// * Buffer views in the heap are declared by how the shader reads them: raw
//   (ByteAddressBuffer) for dword loads and stores, atomics and typed-format
//   loads without an index; structured with the used-resource entry's stride
//   when indexed; typed with four 32-bit float channels for
//   buffer_load_format_* and buffer_store_format_*. The host's view at that
//   index must be of that kind and start at the console descriptor's base
//   address (raw: R32_TYPELESS with the raw flag), whatever kind the title's
//   view description says. Typed-format loads from heap descriptors (1,024
//   world compute programs, ray-tracing material resolves) read raw views
//   this way.
// * Texture atomics use a scalar integer UAV. The host binds R32_UINT for
//   32-bit operations and R32G32_UINT for 64-bit operations. The latter
//   require SM 6.6 atomic support on typed and descriptor-heap resources.
//
// Entry points: translate (container bytes as the title passes them at
// pipeline creation -> HostShader), emit (the same with the earlier stages
// already run). The root constants of each stage must cover
// HostShader::user_data_dwords. Stability: these types and the binding
// scheme are what pipeline creation builds on; changes are announced.
// * Signatures as the console container has them (same semantics, registers
//   and masks), so the input layout and stage linking are the title's; pixel
//   outputs are plain 32-bit values.
// * Mesh shaders (HwStage::Ms, ms_6_6): user data and descriptors as above
//   (the root constants visible to the mesh stage); the pipeline is a mesh
//   pipeline (pipeline-state stream, no input layout) with the title's pixel
//   shader. The thread group is the console's in lanes ([numthreads] in the
//   DXIL), the vertex and primitive maxima its own, triangles only, no wave
//   size required. The console numbers groups in x only: the draw path passes
//   the title's count as DispatchMesh(x, 1, 1). Per-primitive outputs (PSG1)
//   are the console's, without SV_PrimitiveID and SV_CullPrimitive (the
//   console never exports them).
// * Rectangle lists (rect_list_gs, gs_6_6): the console draws a rectangle
//   from three vertices; the host has no such topology. A pipeline the title
//   makes for rectangles (topology type 19) gets a geometry shader of ours
//   between the translated vertex and pixel shaders and draws triangle lists
//   with the title's own vertex counts. It binds nothing.
//
// Every function here throws ir::Error where a shader is refused.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "shader/dxbc/dxbc.h"
#include "shader/emit/container.h"
#include "shader/emit/lower.h"
#include "shader/emit/sampler.h"
#include "shader/io/io.h"
#include "shader/ir/ir.h"
#include "shader/native/native.h"
#include "shader/resource/resource.h"
#include "shader/structure/structure.h"

namespace vicious::shader::emit {

// The loop limit without an override: 2^20.
inline constexpr uint32_t DEFAULT_LOOP_LIMIT = LOOP_LIMIT;

// The iteration count after which a translated loop is left, per lane and per
// entry into the loop: DEFAULT_LOOP_LIMIT. In a diagnostics build
// VICIOUS_SHADER_LOOP_LIMIT (decimal or 0x hex, at least 1) sets it instead.
// A loop that hits the limit in every lane of a full-screen pass still runs
// for seconds (2^20 times a 4K screen is about 10^13 iterations); a much
// lower limit shows whether such loops are what makes a frame slow. The value
// is part of the translation, so the shader cache keys on it.
//   uint32_t loop_limit();   (declared in lower.h)
//
// Whether a lane stopped by the iteration limit says so: in a diagnostics
// build with VICIOUS_LOOP_REPORT set (not 0), the back edge that stops it
// stores the program's hash and the loop header's console offset into the
// host's report buffer (loop_report_slot, Shader::report_loop), and the host
// says each loop once. So one run names every program whose loop ends at the
// limit and not by its own test. The store changes the translation, so the
// switch is part of the shader cache's key (SWITCHES); a pixel program with
// it writes a view, which the card may run without early depth tests.
//   bool loop_report();      (declared in lower.h)
//
// The clean-up passes that run over a translated program before it is
// written (opt): a set of pass bits. Every pass is exact, so the switch is
// for telling a translator fault from a clean-up fault, and for measuring
// what the clean-up is worth. VICIOUS_SHADER_OPT: unset every pass; 0 none;
// a number (decimal or 0x hex) those passes (1 dead code, 2 constants and
// identities, 4 one instruction for one value, 8 what a branch taken says
// about its condition, 16 one read for one place within a block, 32 a
// first-lane read of two host waves without the round that asks which half
// has a lane, 64 one read for one place of a buffer the program cannot
// change, over the blocks above it). Part of the translation: the shader
// cache keys on it.
//   uint32_t shader_opt();   (declared in shader.h)

// VICIOUS_SHADER_OPT's value; every pass when it is unset or unreadable.
uint32_t parse_shader_opt(const std::optional<std::string>& value);
// VICIOUS_SHADER_LOOP_LIMIT's value; the default when unset, unreadable or 0.
uint32_t parse_loop_limit(const std::optional<std::string>& value);

// The digest D3D12 checks in a DXBC container's header (bytes 4..20): the
// hash of the container's bytes from 20 on, as translations carry it. For
// containers made elsewhere (shader replacement).
std::array<uint8_t, 16> container_digest(std::span<const uint8_t> container);

// An error's text, as the log prints it.
std::string error_text(const ir::Error& e);

// A translated shader and what the host binds for it.
struct HostShader {
    native::HwStage stage = native::HwStage::Vs;
    // The DXIL container, hashed as D3D12 expects.
    std::vector<uint8_t> dxil;
    // The user-data dwords the shader reads.
    std::vector<UserData> user_data;
    // Immediate samplers: the four sampler words of s<n>.
    std::vector<std::array<uint32_t, 4>> samplers;
    // The same samplers decoded, s<n> at position n: the static sampler
    // descriptions the host's root signature declares.
    std::vector<StaticSampler> static_samplers;
    // Root CBVs the shader reads: root parameter indices, each bound as
    // b<index> in ROOT_CBV_SPACE.
    std::vector<uint8_t> root_cbvs;
    // Root SRVs (raw buffers) the shader reads: t<index> in ROOT_CBV_SPACE.
    std::vector<uint8_t> root_srvs;
    // Root UAVs (raw buffers) the shader reads or writes: u<index> in
    // ROOT_CBV_SPACE.
    std::vector<uint8_t> root_uavs;
    // Heap descriptors that can be selected from root state at bind time.
    std::vector<resource::RootIndexedView> root_indexed_views;
    // Table descriptors (root parameter, dword in the table), in order, whose
    // buffer the shader moves sixteen bits a channel through as unsigned
    // integers, through an unsigned handle: every access through the place
    // is a d16 typed access or a format load whose result the code reads
    // only as halves, and the program picks nothing from that table at run
    // time. On the console those 16 bits move as they are through a 16-bit
    // integer view and a 16-bit float one alike; an unsigned view carries
    // them unchanged, and the host shows a 16-bit float or signed buffer view
    // at these places as the unsigned format of the same layout.
    std::vector<std::pair<uint8_t, uint32_t>> half_views;
    // The accesses lowered so, for the log.
    uint32_t half_accesses = 0;
    // A console wave64 compute program run as two host waves of 32 that meet
    // at a group barrier around its LDS accesses: the meetings made, and
    // those left out where no LDS write can lie since the halves last met.
    // Zero for every other program.
    std::array<uint32_t, 2> lds_meetings{};
    // The tables' constant views the program reads, each one it loads from a
    // fixed place in a table (SLOT_TABLES): root parameter, dword of the view
    // in its table, the end of the bytes it reads there at offsets fixed in
    // its code, and the number of its reads at offsets the code computes.
    // For the host's diagnostics: the reads past a view's size.
    std::vector<std::tuple<uint8_t, uint32_t, uint32_t, uint32_t>> constant_reads;
    // The table entries (root parameter, entry) whose dword the program takes
    // as a view's heap slot alone: it reads the view's descriptor as numbers
    // (its size), or reads or writes the view through a handle that is no raw
    // shader view's. With EVERY_ENTRY for the entry: any entry of the table.
    // At every other entry the host may name a buffer view's bytes where they
    // lie in place of a view (BYTES_IN_HEAP): the program makes only raw
    // handles of it, which take the dword either way, or none.
    std::vector<std::pair<uint8_t, uint32_t>> slot_views;

    // Size of the user-data buffer the shader declares, in dwords (a multiple
    // of 4; 0 when it reads none). Root constants must cover it.
    uint32_t user_data_dwords() const;
    bool operator==(const HostShader&) const = default;
};

// Translates the vertex, pixel, compute or mesh program of a console shader
// container.
HostShader translate(std::span<const uint8_t> container);

// translate of a pixel program's container, as the variant that takes the
// quad sample mask: the program begins by killing every pixel whose bit of
// the USER_QUAD_MASK dword is clear, and is depth-tested after it runs.
// Programs of other stages translate as by translate.
HostShader translate_quad_masked(std::span<const uint8_t> container);

// The pixel stage of the quad mask variant of a pipeline that has none
// (depth or stencil only): it reads the position the first stage writes
// (`first`, its translation's container, at the same row of its signature),
// kills the pixels whose bit of the USER_QUAD_MASK dword is clear and writes
// no target.
HostShader quad_mask_ps(std::span<const uint8_t> first);

// Whether translate of `container` can differ between builds with and
// without diagnostics: in a diagnostics build, for a program with a site with
// a candidate body in sites' table, which such a build counts. The shader
// cache keys on it.
bool differs_by_diagnostics(std::span<const uint8_t> container);

// Whether the last translation on this thread fell back to killed lanes
// leaving at the kill, with the error of the attempt that had them go on;
// taken once.
std::optional<ir::Error> live_quads_fell_back();

// The kills of the last emission on this thread whose branch a lane takes by
// its quad: those where a quad with no live lane leaves, and those where
// every lane goes on.
std::array<uint32_t, 2> live_quads_lowered();

// The kills of `container`'s pixel program whose killed lanes go on with
// their quad. Zero for any other program, and for one that does not build.
size_t live_quad_kills(std::span<const uint8_t> container);

// The instructions of `container`'s program that read other lanes as the
// console's lanes: [pixel reads within a quad, compute samples with implicit
// derivatives, ds_bpermute_b32 in a compute wave of 64]. Zeros for a program
// that does not build.
std::array<size_t, 3> container_lane_reads(std::span<const uint8_t> container);

// The program of `c` that translate translates: its vertex, pixel, compute or
// mesh program.
native::NativeProgram translated_program(const dxbc::Container& c);

// Emits a program whose earlier stages already ran.
HostShader emit(const dxbc::Container& c, const native::NativeProgram& native, const ir::Program& p,
                const structure::Structured& st, const io::Io& io, const resource::Resources& res);

// The rows of an ISG1/OSG1/PSG1 part.
std::vector<SigElement> read_signature(dxbc::Bytes part);

// The geometry shader for rectangle lists drawn with the translated vertex
// shader `vs` and the translated pixel shader `ps`, if any (rect.cpp).
std::vector<uint8_t> rect_list_gs(dxbc::Bytes vs, std::optional<dxbc::Bytes> ps);

}  // namespace vicious::shader::emit
