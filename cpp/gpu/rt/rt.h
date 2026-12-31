// Host ray-tracing structures, the only ones the title's structures are made
// as (`rt.h` and `rt\cache.cpp`, retranslated).
//
// The title builds its structures through `XboxBvhBuilder.dll` (bvh.cpp hooks
// the calls). The DLL's prebuild, build, rehydrate and copy are not called:
// the prebuild is answered with the host device's, and each other call is
// recorded on the host list of the title's list as host D3D12 work in its
// place:
//
// - prebuild (rthooks.cpp `prebuild`): the host's sizes of the same inputs,
//   translated as the build translates them (`header`, `describe`: levels,
//   counts, formats, flags, which buffers are present; no buffer is read, as
//   D3D12's prebuild reads none). Every size the title has for a structure
//   and its scratch comes from this call, so its arena, budget and caps count
//   the host's bytes. Inputs the layer does not build by their description
//   (procedural, a format or layout it does not take) are answered 0, the
//   title's own word for no structure: it allocates and builds nothing for
//   them;
// - build: a bottom level from the call's geometry descriptions (vertex and
//   index buffers from their host copies, each geometry's 3x4 transform as the
//   title's bytes at the call (`Job::transforms`); the console's packed index
//   format 53, as 16-bit indices, and its quantised vertex format 16 decoded
//   by passes of ours first), a top level from its instance descriptions with
//   every prebuilt bottom level's title address replaced by its host
//   structure's (a pass of ours; an instance naming no host structure gets
//   mask 0 and no structure, and is counted). An update needs the structure it
//   updates; without one it is a full build, counted. Its scratch is the range
//   of the title's scratch buffer the call names (`title_scratch`);
// - rehydrate: a full build from the call's geometry descriptions (the build
//   does not read the dehydrated bytes; diagnostics builds count their leaves'
//   opaque bits), with scratch of the layer's own (the title gives a rehydrate
//   none);
// - copy: a clone of the source's host structure, or a compaction of it
//   (below).
//
// The title's structure memory is the layer's buffers. Every block of it the
// title asks for (`xmem_alloc_wc_256_or_break`: its arena's block, each top
// level's, the cube's and the quad's) is a host buffer in the structures'
// state (reserved, below), and the title is given its card address (`block`);
// the title's own allocator hands out ranges of the arena's block as offsets
// from that address. So a structure the title allocates is named by its card
// address: a build's or a copy's destination is used as it is, inside the
// block it lies in, and an update is in place. A build or copy is refused, and
// counted, when the host's size is larger than the range the title gave it
// (the arena's size entry for a range it handed out, the block's size for a
// block) or when the address is in no such range (`range_at`). The title's
// free (`xmem_free_bvh`, `freed`) of an arena range ends the layer's record of
// the structure there and lets the arena have it back; of a block, releases
// the buffer once the submissions in flight have run, and every record in it
// ends. The title's order (the fills it waits before a free, its barriers)
// keeps a range from being written while a list that reads what was there may
// run, as on the console.
//
// Prebuilt structures (a rehydrate's: the console builder's output inside a
// drawable's streamed resource) are the one kind named by a title address, an
// address of streamed memory. Each lies in a range on 256 bytes of a buffer of
// the layer's that several share (`Slab`, `Lease`); a rehydrate at a mapped
// address builds into the same range when it is large enough, else into a new
// one. One ends when the streamed memory its address lies in is taken back
// (`released`), as on the console, where it is bytes of that memory; its range
// is free again once no top level built while it was alive can name it
// (`Lease`). No buffer of the layer's that holds structures has a card range
// that meets streamed memory's address range (`structure_buffer`), so a name
// is one kind or the other.
//
// The layer's record of a structure (`Structure`, the map, by its name) says
// what it built there: its level and flags (an update and a compaction need
// them), where the card writes its compacted size, its copy of positions, and
// the buffer it lies in (held by the lists that use it). Lifetime: a buffer is
// released only when the title frees it (a block) or its last range goes (a
// slab), and no top level built from it and no list that used it (until that
// list is reset) holds it. A top level holds the buffers its bottom levels lie
// in (`Holds`): the arena's block and the slabs.
//
// Translated programs that query a structure view (the shader's sites table)
// are bound the host top level of the view's address (`structure`), or an
// empty top level of ours when none was built there.
//
// The title's compacted-size asks are answered from the host structure's own
// post-build information (emitted into a layer buffer at the build, copied
// into the title's destination on the same list, which the layer puts back
// into title memory after the submission), and a compaction copy compacts the
// host structure to the size in that layer buffer. Without host ray tracing
// (`ready`: no hooks, or a device below tier 1.1) the calls make nothing, the
// prebuild is the console library's own and the title's memory functions run
// as they were (bvh.cpp).
//
// Each host bottom level also has a copy of its triangles' positions in one
// pool buffer (`Range`), written by a pass of ours (`TRIANGLES`) from the
// inputs its build reads, and each host top level an array of one dword an
// instance: the pool offset of the copy of the bottom level the instance
// names, or `NONE`. A substituted walk whose program reads the committed
// triangle's corners, and a replacement shader that declares them (`positions` in
// its `.views`), read both through root UAVs (`SLOT_POOL`, `SLOT_INSTANCES`).
//
// Memory where it is used. The blocks of the title's structure memory and the
// positions' pool are named by addresses that must not change, and are used in
// a small part of their size: each is a reserved buffer whose memory is mapped
// chunk by chunk where it is used (sparse.cpp), made whole where that cannot
// be. What names bytes of one holds the span of those bytes for as long as it
// does, so a chunk is not unmapped under it: a structure's record
// (`Structure`), the top levels built over it (`Holds`), every list that
// builds into it, copies from or into it, or binds a top level (the list's
// holds, until its reset), and a view-heap slot that shows a top level
// (`Shown`); a range of the pool, which its holders hold (`Range`). A list
// recorded before a fill's builds and run behind them traces structures it
// holds no span of (`structure` binds the record of the build before): such a
// list is of the frame of that fill, and the title gives a structure's memory
// back two fills after its last request at the earliest, so by then it has
// been submitted, and an unmapping goes behind everything submitted. A chunk
// mapped again holds anything: every taker writes its bytes before anything
// reads them (a build, a structure copy, the passes that write a copy of
// positions or an instance array).
//
// Lock order: the title's arena lock (taken inside its size and owns entries,
// bvh.cpp) is never taken while a lock of this module is held; BLOCKS is taken
// alone, or before the map's (`range_at` lets it go first; `freed` takes them
// one after the other); the slabs' lock is held while a structure buffer is
// made, which takes no other lock of this module. A structure dropped under the
// map's lock gives its range back (the slabs, the positions' pool): those are
// taken after the map's there and never before it. The reserved buffers' lock
// (sparse.cpp) comes after every lock of this module: a span is taken or
// dropped under any of them or none, and that module takes none of this one's.
// The positions' pool's lock is taken inside the map's where both are held,
// never the reverse.
#pragma once

#include <windows.h>

#include <d3d12.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "bridge/gpurt.h"
#include "core/text.h"
#include "gpu/common.h"
#include "gpu/host/host.h"
#include "gpu/mirror/shadow.h"
#include "gpu/rt/rtparts.h"
#include "shader/emit/sites.h"

namespace vicious::gpu::rt {

using resource::Com;
using Here = std::source_location;

inline constexpr std::string_view TARGET = "vicious_gpu::rt";

// An environment value without its surrounding spaces; a number in it (an
// optional `+`, then digits).
using core::trimmed;
std::optional<uint64_t> parse_u64(std::string_view text);

// ---- the reserved buffers (sparse.cpp) ----

// The classes the reserved buffers are counted in.
enum class Class : size_t { Positions = 0, Structures = 1 };

// A reserved buffer whose memory is mapped chunk by chunk where it is used.
class Sparse {
public:
    // `size` bytes in chunks of `chunk`, starting in `state`; none where one
    // cannot be made.
    static std::shared_ptr<Sparse> make(uint64_t size, uint64_t chunk, D3D12_RESOURCE_STATES state, Class cls);
    Sparse(uint64_t id, Com<ID3D12Resource> resource) : id_(id), resource_(std::move(resource)) {}
    Sparse(const Sparse&) = delete;
    Sparse& operator=(const Sparse&) = delete;
    ~Sparse();
    const Com<ID3D12Resource>& resource() const { return resource_; }
    uint64_t id() const { return id_; }

private:
    uint64_t id_;
    Com<ID3D12Resource> resource_;
};

// The chunks of `[at, at + len)` of a reserved buffer, mapped while it lives.
class Span {
public:
    // The span of `[at, at + len)` of `sparse` (memory for its chunks that have
    // none now); none where no heap memory can be had.
    static std::unique_ptr<Span> of(const std::shared_ptr<Sparse>& sparse, uint64_t at, uint64_t len);
    Span(std::shared_ptr<Sparse> sparse, uint32_t first, uint32_t last)
        : sparse_(std::move(sparse)), first_(first), last_(last) {}
    Span(const Span&) = delete;
    Span& operator=(const Span&) = delete;
    ~Span();
    // (the reserved buffer's id, first chunk, last chunk)
    std::tuple<uint64_t, uint32_t, uint32_t> chunks() const { return {sparse_->id(), first_, last_}; }

private:
    std::shared_ptr<Sparse> sparse_;
    uint32_t first_;
    uint32_t last_;
};

// sparse.cpp's counts of a class: tier, buffers, reserved, held, mapped,
// whole, refused, maps, unmaps.
std::array<uint64_t, 9> sparse_counts(Class cls);

// ---- sizes and slots ----

// `VICIOUS_RT_POSITIONS_MB` by default. Not measured: the triangles alive (a
// copy is 36 bytes a triangle). Host structures were 144.1 MB in one run and
// 229.4 MB in another.
inline constexpr uint64_t POOL_MB = 512;
// The pool's chunk where it is a reserved buffer: its ranges are taken first
// fit (`Runs`), so what is in use lies low, and a chunk of several tiles is
// mapped in one go.
inline constexpr uint64_t POOL_CHUNK = 1ull << 20;
// (How far a hand can point into it: any 32-bit step.)
inline constexpr uint64_t POOL_REACH = 1ull << 32;
// A chunk of a block of the title's structure memory where it is a reserved
// buffer: one tile (where the title's allocators put a structure in a block
// was not read).
inline constexpr uint64_t BLOCK_CHUNK = 64ull << 10;

// The root UAV `u<SLOT_POOL> space1` of a program that reads positions (a
// substituted walk's, or a replacement that declares them): the pool
// (`Range`), read only.
inline constexpr uint8_t SLOT_POOL = shader::emit::sites::SLOT_POOL;
// The root UAV `u<SLOT_INSTANCES + k> space1`: the instance array of the top
// level bound at `t<SLOT_RTAS + k>` (in the pool, read only), beside the
// structure view `k`.
inline constexpr uint8_t SLOT_INSTANCES = shader::emit::sites::SLOT_INSTANCES;

// The structure view whose instance array root UAV `slot` is.
std::optional<size_t> instances_view(uint8_t slot);
// Whether root UAV `slot` is one of the positions' (`SLOT_POOL`, `SLOT_INSTANCES`).
bool is_positions_slot(uint8_t slot);

// An instance array's dword for an instance whose bottom level has no copy.
inline constexpr uint32_t NONE = UINT32_MAX;

// Dwords of the counts buffer: the sites' counters, the instance misses, then
// the samples of the committed hits (the sites' SAMPLES_AT).
inline constexpr uint32_t COUNT_DWORDS = shader::emit::sites::SAMPLES_AT + shader::emit::sites::SAMPLES;

// ---- our passes (rtpasses.cpp) ----

// A compute pass of ours: its root signature and pipeline.
struct Pass {
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> pso;
    void bind(ID3D12GraphicsCommandList* list) const;
};

// A pass's root: its 32-bit constants at b0, then its SRVs at t0.. and UAVs at
// u0.. as root views.
struct RootShape {
    uint32_t constants;
    uint32_t srvs;
    uint32_t uavs;
};
inline constexpr RootShape DECODE_ROOT{5, 1, 1};
inline constexpr RootShape NUMBERS_ROOT{6, 1, 2};
inline constexpr RootShape INSTANCES_ROOT{4, 3, 3};
inline constexpr RootShape TRIANGLES_ROOT{16, 3, 2};
inline constexpr RootShape COPY_ROOT{4, 0, 1};

std::optional<Pass> pass(ID3D12Device* device, std::string_view what, std::string_view source,
                         const RootShape& shape);

extern const std::string_view DECODE;
extern const std::string_view NUMBERS;
extern const std::string_view POSITIONS;
extern const std::string_view INSTANCES;
extern const std::string_view TRIANGLES;
extern const std::string_view COPY;
// Bytes of vertex format 16's header before the vertex buffer (`POSITIONS`).
inline constexpr uint64_t HEADER = 32;
#ifdef VICIOUS_DIAGNOSTICS
// `POSITIONS` on the CPU, for the report: one vertex (dwords `d0`, `d1`) with
// its geometry's header (8 dwords).
std::array<double, 3> quantised(const std::array<uint32_t, 8>& header, uint32_t d0, uint32_t d1);
#endif

// ---- what the host side needs, made once (rtpool.cpp) ----

// The positions' pool and passes.
struct Copies {
    // The pool, held for the process's life (the passes and binds use `gpu`):
    // a reserved buffer mapped where its ranges lie (`Range`), or one made
    // whole.
    Com<ID3D12Resource> pool;
    uint64_t gpu = 0;
    // Our pass that writes a bottom level's copy (`TRIANGLES`).
    Pass triangles;
    // Our pass that copies a range of the pool to another (`COPY`).
    Pass copy;
    // `INSTANCES`, which also writes the instance array.
    Pass instances;
};

// The device's ray-tracing interface, our passes, the empty top level and the
// counters' buffer.
struct Ready {
    Com<ID3D12Device5> device;
    Pass decode;
    // (Guard at cave mouth: finger that points past last hide gets cut to the first.)
    Pass numbers;
    // (Notches, one bone, four sides: small fingers cut, big fingers cut, farthest finger, cut in streamed huts.)
    Com<ID3D12Resource> strays;
    const uint8_t* strays_data = nullptr;
    Pass positions;
    // The empty top level (built and run before anything could bind it).
    Com<ID3D12Resource> empty;
    // The sites' counters (the sites' RT_COUNTS dwords), then the instance
    // misses: written by shaders, read here.
    Com<ID3D12Resource> counts;
#ifdef VICIOUS_DIAGNOSTICS
    uint8_t* counts_data = nullptr;
#endif
    Copies copies;
};

// Ready, made at the first ask (from a builder hook, the prebuild's or the
// structure memory's detour: no lock of the layer is held there, and making it
// runs a list of ours); none without the builder's hooks or below ray-tracing
// tier 1.1.
const Ready* ready();
// Ready if it is made, without making it.
const Ready* made();

// A device-local buffer that shaders may write, starting in `state`; `what` it
// is for, as host::note_buffer logs it. Counted as ray tracing's: every caller
// is.
Com<ID3D12Resource> buffer(uint64_t size, D3D12_RESOURCE_STATES state, std::string_view what,
                           Here at = Here::current());

// A buffer for one recording's decoded inputs, instance array or scratch,
// starting in the common state (a buffer goes back to it after each
// submission; its first write as unordered access promotes it): taken from
// spares where one fits, given back to them when the last holder lets it go
// (the list that used it, reset).
struct Transient {
    Com<ID3D12Resource> resource;
    uint64_t cap = 0;
};
std::shared_ptr<Transient> transient(uint64_t size, std::string_view what);

// Fire pit's prebuild of `in` (bignesses of hut, sand drawing and fresh news's sand drawing): hoarded by inputs'
// shape (tribe, feathers, tally; each shape stones's feathers, weaves, tallys, stride and that footpaths lay), so
// same shape grunts for fire pit one time (VICIOUS_RT_PREBUILD_MEMO=0: each sun time). no more than 32768 shapes;
// past that it grunts for each sun time.
// Echo: whose bigness it is, hut's whose corners can be told (told_prebuild); its moult must go same way.
bool prebuild_info(ID3D12Device5* device, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& in,
                   D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO* info);
// The prebuild answers asked of the device so far.
#ifdef VICIOUS_DIAGNOSTICS
uint64_t prebuild_asks();
#endif

// ---- the pool (rtpool.cpp) ----

// A range of the pool: a bottom level's copy of its triangles' positions, or a
// top level's instance array. Its bytes go back to the pool when the last
// holder lets it go: the host structure it belongs to, the top levels built
// while it was alive, and each list that wrote or bound it (until that list is
// reset), as for a structure's buffer. Those are every list that names its
// bytes (a pass that writes it, a copy from or into it, a bind of the top level
// whose array it is or whose instances' copies it holds), so the range holds
// the span of its bytes in a reserved pool (`Span`): they are mapped while it
// lives. A pass writes a copy or an array before anything reads it, so a chunk
// mapped anew holds nothing that is read.
//
// A copy: dword 0 the geometries G, dwords 1 to G the first triangle of each
// geometry, dword G + 1 the triangles; from byte 4 (G + 2) 36 bytes a
// triangle, its three vertices' float3 in the order of its indices, after the
// geometry's Transform3x4 (the bottom level's space). An array: one dword an
// instance, in the top level's instance order: the pool offset of the copy of
// the bottom level the instance names, or NONE.
struct Range {
    uint64_t at = 0;
    uint64_t len = 0;
    // A copy's triangles; 0 for an array.
    uint64_t triangles = 0;
    bool array = false;
    // Its bytes' memory in a reserved pool (`allocate`); none in a whole one.
    std::unique_ptr<Span> span;

    Range(uint64_t at_, uint64_t len_, uint64_t triangles_, bool array_)
        : at(at_), len(len_), triangles(triangles_), array(array_) {}
    Range(const Range&) = delete;
    Range& operator=(const Range&) = delete;
    ~Range();
};

// Free runs of a range of bytes, taken first fit: offset to length, none
// touching another. The positions' pool and each buffer of the prebuilt
// structures (`Slab`) are one.
struct Runs {
    std::map<uint64_t, uint64_t> free;
    // `len` bytes, all free.
    explicit Runs(uint64_t len) { free.emplace(0, len); }
    // The first free run of `len` bytes.
    std::optional<uint64_t> take(uint64_t len);
    // `len` bytes at `at` free again, joined with the free runs beside them.
    void give(uint64_t at, uint64_t len);
};

// The pool's ranges: free ones by offset, and what is in use (for the report).
struct Pool {
    uint64_t size = 0;
    // The pool's buffer where it is reserved.
    std::shared_ptr<Sparse> sparse;
    Runs free;
    uint64_t used = 0;
    uint64_t most = 0;
    uint64_t copies = 0;
    uint64_t copy_bytes = 0;
    uint64_t triangles = 0;
    uint64_t arrays = 0;
    uint64_t array_bytes = 0;

    Pool(uint64_t size_, std::shared_ptr<Sparse> sparse_) : size(size_), sparse(std::move(sparse_)), free(size_) {}
};

// The pool's ranges (taken inside the map's lock where both are held, never
// the reverse; the reserved pool's lock is taken after this one, never before).
host::Locked<std::optional<Pool>>::Guard ranges();

// A range of `len` bytes (on 16), or none when the pool has no room. In a
// reserved pool the range takes the span of its bytes now (memory for its
// chunks that have none): where no heap memory can be had it is refused as
// with no room.
std::shared_ptr<Range> allocate(uint64_t len, uint64_t triangles, bool array);

// The triangles of a geometry as the host builds it (D3D12's primitive indices
// run below it).
uint32_t triangles_of(const D3D12_RAYTRACING_GEOMETRY_DESC& d);
// The bytes of a copy of `geometries`, with their triangles.
std::pair<uint64_t, uint64_t> copy_len(std::span<const D3D12_RAYTRACING_GEOMETRY_DESC> geometries);

// Positions' counts (POS): copies written (and of them in their own range
// again), their triangles, copies refused (no room), copies of a copy,
// instance arrays written, arrays refused (no room: the top level gets no host
// structure), and (diagnostics builds, counted on the CPU from the instance
// descriptions the call read) instances whose bottom level has a copy and
// instances whose bottom level has a host structure without one; instance
// arrays made anew at another place for a top level that had one
// (`instance_array`).
inline constexpr size_t X_WRITTEN = 0;
inline constexpr size_t X_IN_PLACE = 1;
inline constexpr size_t X_TRIANGLES = 2;
inline constexpr size_t X_REFUSED = 3;
inline constexpr size_t X_COPIED = 4;
inline constexpr size_t X_ARRAYS = 5;
inline constexpr size_t X_ARRAYS_REFUSED = 6;
inline constexpr size_t X_WITH = 7;
inline constexpr size_t X_WITHOUT = 8;
inline constexpr size_t X_ARRAYS_MOVED = 9;
// A count of the diagnostics builds' lines; a release build says none of them
// and counts nothing.
#ifdef VICIOUS_DIAGNOSTICS
using Count = std::atomic<uint64_t>;
#else
struct Count {
    uint64_t fetch_add(uint64_t, std::memory_order) const { return 0; }
};
#endif
extern Count POS[10];

// ---- counts (rtpool.cpp) ----

extern std::atomic<uint64_t> TIER;

inline constexpr size_t C_BUILDS = 0;
inline constexpr size_t C_UPDATES = 1;
inline constexpr size_t C_REHYDRATES = 2;
inline constexpr size_t C_COPIES = 3;
inline constexpr size_t C_UPDATE_WITHOUT = 4;
inline constexpr size_t C_TOPS = 5;
inline constexpr size_t C_FREED = 6;
inline constexpr size_t C_FREED_OTHER = 7;
inline constexpr size_t C_COPY_WITHOUT = 8;
inline constexpr size_t C_NO_MEMORY = 9;
inline constexpr size_t C_NO_LIST = 10;
inline constexpr size_t C_IN_PLACE = 11;
inline constexpr size_t C_DECODED = 12;
// Geometries of vertex format 16 decoded, and their vertices.
inline constexpr size_t C_POSITIONS = 13;
inline constexpr size_t C_POSITION_VERTICES = 14;
// The title's build, rehydrate and copy calls.
inline constexpr size_t C_CALL_BUILDS = 15;
inline constexpr size_t C_CALL_REHYDRATES = 16;
inline constexpr size_t C_CALL_COPIES = 17;
// Copies in the compacting mode made as host compactions, and their bytes
// before and after; such copies made as clones because the source was built
// without ALLOW_COMPACTION, or because its compacted size was not read back
// yet; copies of a mode other than clone and compact (made as clones).
inline constexpr size_t C_COMPACTED = 18;
inline constexpr size_t C_COMPACTED_FROM = 19;
inline constexpr size_t C_COMPACTED_TO = 20;
inline constexpr size_t C_COMPACT_UNFLAGGED = 21;
inline constexpr size_t C_COMPACT_UNREAD = 22;
inline constexpr size_t C_COPY_OTHER_MODE = 23;
// The title's post-build asks for a compacted size, the ones given (copied
// into its destination), the ones of a structure built without
// ALLOW_COMPACTION, the ones whose destination has no copy the title reads back
// (none, the GPU's own memory, a buffer object's upload); asks of another info
// type.
inline constexpr size_t C_POST_ASKED = 24;
inline constexpr size_t C_POST_GIVEN = 25;
inline constexpr size_t C_POST_UNFLAGGED = 26;
inline constexpr size_t C_POST_NO_COPY = 27;
inline constexpr size_t C_POST_OTHER_TYPE = 28;
// Compacted-size asks of a structure built with ALLOW_COMPACTION whose call's
// post-build buffer could not be made.
inline constexpr size_t C_POST_NO_BUFFER = 29;
// Geometry transforms put in lists' upload memory at the title's call
// (`place_transforms`).
inline constexpr size_t C_TRANSFORMS = 30;
// The title's prebuilds answered with the host's sizes, of a bottom level and
// of a top level; answered by the console library (no host ray tracing); given
// a stream description.
inline constexpr size_t C_PREBUILD_BOTTOM = 31;
inline constexpr size_t C_PREBUILD_TOP = 32;
inline constexpr size_t C_PREBUILD_CONSOLE = 33;
inline constexpr size_t C_PREBUILD_STREAM = 34;
// Structures ended with the streamed memory their title address lies in
// (`released`), and of them those that lay in no Slab (made by no rehydrate:
// none is expected there); rehydrates at an address where a structure stands
// (`rehydrated`); instances of a top-level build naming a structure ended with
// its memory (diagnostics builds, `count_instances`); Slabs made and released.
inline constexpr size_t C_ENDED_WITH_MEMORY = 35;
inline constexpr size_t C_ENDED_UNLEASED = 36;
inline constexpr size_t C_REHYDRATE_OVER = 37;
inline constexpr size_t C_NAMED_ENDED = 38;
inline constexpr size_t C_SLABS_MADE = 39;
inline constexpr size_t C_SLABS_RELEASED = 40;
// The title's structure memory (`block`, `freed`): blocks made as host
// buffers, released at the title's free, made by the title's own function (no
// buffer could be made); builds and copies refused because the host's size is
// larger than the range the title gave them, and because their address is in
// no range the title handed out of a block of ours; frees of an address that
// is neither a range the arena handed out nor a block; buffers kept aside for
// meeting streamed memory's range.
inline constexpr size_t C_BLOCKS_MADE = 41;
inline constexpr size_t C_BLOCKS_RELEASED = 42;
inline constexpr size_t C_BLOCKS_TITLE = 43;
inline constexpr size_t C_LARGER = 44;
inline constexpr size_t C_UNPLACED = 45;
inline constexpr size_t C_FREED_NEITHER = 46;
inline constexpr size_t C_ASIDE = 47;
// Builds that take the layer's own scratch (`title_scratch`): the description names
// none, the address is in no memory the card owns, the range is smaller than
// the host's need, the host address is not on 256 bytes.
inline constexpr size_t C_SCRATCH_NONE = 48;
inline constexpr size_t C_SCRATCH_NOT_OWNED = 49;
inline constexpr size_t C_SCRATCH_SHORT = 50;
inline constexpr size_t C_SCRATCH_UNALIGNED = 51;
// Updates of a structure whose update before left another compacted size than
// its full build's (`Structure::resized`).
inline constexpr size_t C_UPDATE_RESIZED = 52;

// Why a structure gets no host structure. Those `header` and `describe` find
// (a format, a stride, procedural, the layout, a description that cannot be
// read) are of the description alone, and the prebuild answers 0 for them; the
// others only a build's buffers show.
enum class Refusal : size_t {
    VertexFormat = 0,
    IndexFormat,
    // A stride that is not a multiple of the vertex format's component (the
    // description), or a buffer's host address that is not on its element's
    // size (the build).
    Alignment,
    // A vertex, index or instance buffer with no host copy.
    NoCopy,
    Procedural,
    // Descriptions through an array of pointers.
    Layout,
    // A description that cannot be read.
    Unreadable,
    // Vertex format 16 whose header (the 32 bytes before the vertex buffer) is
    // not readable title memory.
    Header,
};
inline constexpr size_t REFUSALS = 8;
const char* refusal_name(Refusal r);
// A build refused; a prebuild answered 0.
void refused(Refusal r);
void zero(Refusal r);

// Refusals of a build by Refusal, from here; then prebuilds answered 0, by
// Refusal, from C_PREBUILD_ZERO.
inline constexpr size_t C_REFUSED = 53;
inline constexpr size_t C_PREBUILD_ZERO = C_REFUSED + REFUSALS;
inline constexpr size_t C_ALL = C_PREBUILD_ZERO + REFUSALS;
extern Count C[C_ALL];
inline void add(size_t at, uint64_t n = 1) { C[at].fetch_add(n, std::memory_order_relaxed); }

// Structure buffers made before streamed memory's range was reserved that meet
// it (`window_opened`; a total, not a count since the last report).
extern std::atomic<uint64_t> MET_AT_OPEN;

// Per program of the site table: its structure views bound to a host top
// level, to the empty one, its dispatches dropped before the host side was
// ready, and its dispatches bound with its walks.
inline constexpr size_t P_BOUND_HOST = 0;
inline constexpr size_t P_BOUND_EMPTY = 1;
inline constexpr size_t P_DROPPED = 2;
inline constexpr size_t P_WALKS_BOUND = 3;
// Programs in the site table (its programs(); checked when the host side is
// made).
inline constexpr size_t PROGRAMS = 7;
extern Count P[PROGRAMS][4];
#ifdef VICIOUS_DIAGNOSTICS
// The same counts (the first three) for each program outside the table whose
// structure views its replacement declares (`<hash>.<stage>.views`), by hash,
// since the last report.
host::Locked<std::vector<std::pair<std::string, std::array<uint64_t, 3>>>>::Guard declared();
#endif
// Counts `what` for the program with this hash (as logs name it): in P if it
// is in the table, else (diagnostics builds) in the declared ones: a structure
// slot outside the table is one a replacement declares.
void count(std::string_view hash, size_t what);
// The program of the site table a hash (as logs name it) is, if it is one.
std::optional<size_t> program_of(std::string_view hash);
// Bytes of the layer's own scratch (a rehydrate call's builds) of one call,
// the most.
#ifdef VICIOUS_DIAGNOSTICS
extern std::atomic<uint64_t> SCRATCH_MOST;
#endif

// ---- the map (rtmap.cpp) ----

struct Lease;
struct Holds;
struct Range;

// The bottom levels' copies' ranges a top level holds, a list of them for
// each 4 MiB of title addresses (rtmap.cpp `live`).
using RangeChunk = std::vector<std::shared_ptr<Range>>;
using HeldRanges = std::shared_ptr<std::vector<std::shared_ptr<RangeChunk>>>;

// A layer buffer the host builds of one call write their compacted sizes into
// (D3D12 post-build information), a qword a structure built with
// ALLOW_COMPACTION: mapped, zero until the card has written it. Held by the
// structures whose sizes it has (read at a compaction copy) and by the list
// that writes it.
struct PostBuild {
    Com<ID3D12Resource> resource;
    uint8_t* data = nullptr;
};
// A post-build buffer and the qword in it.
using PostSlot = std::pair<std::shared_ptr<PostBuild>, uint32_t>;

// The layer's record of a host structure, by its name in the map.
struct Structure {
    // The buffer it lies in: the Block of the title's structure memory its name
    // lies in, or its Slab's (`lease`).
    Com<ID3D12Resource> resource;
    // Its card address: its name for one the title allocates, its range's for
    // a prebuilt one.
    uint64_t gpu = 0;
    // The host's size of it.
    uint64_t size = 0;
    // Its range of a Slab: a prebuilt structure's (made by a rehydrate). None:
    // one the title allocates.
    std::shared_ptr<Lease> lease;
    // One the title allocates in a reserved Block: the span of its bytes
    // (`placed`), held by the record, the top levels built over it (Holds) and
    // every list and heap slot that names it. None in a slab or a block made
    // whole.
    std::shared_ptr<Span> span;
    bool top = false;
    // Built with ALLOW_UPDATE.
    bool updatable = false;
    // Piled up so its corners can be told (toldcorners.h): each fresh news of it goes same way.
    bool told = false;
    // What D3D12 asks an update to have as its full build had it (`shape_of`).
    uint64_t shape = 0;
    // A top level: the bottom levels alive when it was built (what its
    // instances may name).
    std::shared_ptr<Holds> holds;
    // A bottom level's copy of its positions, a top level's instance array
    // (none for a bottom level whose copy was refused, or with no triangles).
    std::shared_ptr<Range> range;
    // A top level: the copies of the bottom levels alive when it was built.
    HeldRanges ranges;
    // Built with ALLOW_COMPACTION (a clone keeps the flag; a compacted
    // structure is not compacted again).
    bool compactable = false;
    // Where the card writes the compacted size of the full build it stands on
    // (a PostBuild and its qword), kept through its updates: the size the title
    // is given (only a full build asks) and sizes a compaction copy's
    // destination from.
    std::optional<PostSlot> compacted;
    // An updated structure: where the card writes its newest update's
    // compacted size.
    std::optional<PostSlot> updated;
    // A prebuilt one: the frame its build was recorded in (rtmoves.cpp).
    uint64_t recorded = 0;

    // The qword of `slot` as the card wrote it; 0 until then (volatile:
    // written behind the CPU's back).
    static uint64_t qword(const PostSlot& slot);
    // Whether an update of `like` may be made of it.
    bool takes_update(uint64_t like) const { return updatable && shape == like; }
    // The size a compaction copy recorded now compacts it to, if the card has
    // written it: not 0 and no more than the structure. (rtmap.cpp says more.)
    std::optional<uint64_t> compacted_size() const;
    // Its newest update's compacted size, written, is not its full build's.
    bool resized() const;
};

using Map = std::map<uint64_t, Structure>;
// The host structures by name, in address order: a card address in a Block for
// one the title allocates, a title address of streamed memory for a prebuilt
// one (the two never meet: `structure_buffer`). A range of streamed memory
// taken back finds the prebuilt structures named in it (`released`); a block
// released, the structures in it (`freed`).
host::Locked<Map>::Guard map();
// Maps `s` at `at`.
void put(Map& m, uint64_t at, Structure s);
// Takes the structure mapped at `at` out.
std::optional<Structure> gone(Map& m, uint64_t at);

// The last answer of each post-build slot of the title's staging buffer (its
// address): the layer buffer holding the compacted size and where in its
// mapping. The title numbers the slots from 0 in every build call, so at most
// its per-call limit of them exist.
// A compacted size the title asked for: where the card writes it, and the size
// of the whole structure, which it is never above. (No `post`: `most` is it.)
struct SizeAnswer {
    std::shared_ptr<PostBuild> post;
    size_t from = 0;
    uint64_t most = 0;
};
host::Locked<std::map<uint64_t, SizeAnswer>>::Guard slots();

// What a top level holds of the bottom levels alive when it was built (Live):
// the buffers they lie in, each once (the arena's Block, the Slabs), the
// prebuilt ones' ranges (Lease) and the spans of the others' bytes in a
// reserved block (Span), so that no buffer a top level's instances may name is
// released, no slab range is another structure's, and no chunk of a bottom
// level's memory is unmapped, while the top level stands or a list that built
// or used it is not reset (a top-level build may read its bottom levels). (A
// range of the arena is the title's to hand out again, by its own order.)
struct Holds {
    std::vector<Com<ID3D12Resource>> buffers;
    std::vector<std::shared_ptr<Lease>> leases;
    std::vector<std::shared_ptr<Span>> spans;
    // Those of each 4 MiB of title addresses (a Live's: one each).
    std::vector<std::shared_ptr<const Holds>> chunks;
};

// The table and offsets of a Live in memory the card reads, written once when
// the Live is made (spares kept for the next ones).
struct LiveUpload {
    Com<ID3D12Resource> resource;
    uint64_t gpu = 0;
    uint8_t* data = nullptr;
    uint64_t cap = 0;
    // Where the offsets start.
    uint64_t offsets_at = 0;
};

// The bottom levels alive, as a top level's instance pass reads them: the
// table of (name, card address) in the order of the names (the two equal for a
// structure the title allocates; the pass puts a prebuilt one's card address in
// place of its title address), beside each entry the pool offset of its copy,
// what a top level built from the table holds (Holds), and the copies' ranges.
struct Live {
    // (empty where `upload` holds them, outside diagnostics builds)
    std::vector<uint64_t> table;
    std::vector<uint32_t> offsets;
    // Bottom levels in the table.
    uint32_t entries = 0;
    std::shared_ptr<LiveUpload> upload;
    std::shared_ptr<Holds> holds;
    HeldRanges ranges;
};
// The bottom levels alive now: the one made last while no bottom level changed
// since, else made here.
std::shared_ptr<Live> live();
// Lives made, for the report.
extern Count TABLES;

// The parts of a Live from the map's entries (rtparts.h).
using LiveItem = PartItem<Com<ID3D12Resource>, std::shared_ptr<Lease>, std::shared_ptr<Span>, std::shared_ptr<Range>>;
using LiveParts = Parts<Com<ID3D12Resource>, std::shared_ptr<Lease>, std::shared_ptr<Span>, std::shared_ptr<Range>>;

// `list` keeps what a top level holds until it is reset: the set once,
// whatever its length.
void keep_holds(const host::HostList& list, const std::shared_ptr<Holds>& holds);
// `list` keeps the span of a structure's bytes (if it has one) until it is
// reset: once.
void keep_span(const host::HostList& list, const std::shared_ptr<Span>& span);
// The record at `at` ends, as the title gives the memory there back (counted:
// a structure was there, or none was).
void end_at(uint64_t at);
// The structure at `at`, taken out of the map, ends: the heap slots that show
// it stop, and the diagnostics' records of it.
void ended(uint64_t at, std::optional<Structure> gone);

// ---- the prebuilt structures' buffers (rtmap.cpp) ----

// The size of a Slab. Structures are ranges of it on 256 bytes, so a structure
// costs its own bytes and not the 64 KiB a buffer of its own is placed on; one
// slab is one piece of a heap of heaps.cpp (made and released without the
// kernel's allocation). Not measured: the sizes of the prebuilt structures
// alive (the report gives their bytes against the slabs').
inline constexpr uint64_t SLAB = 4ull << 20;
// The size of a new shared slab (rtmap.cpp): SLAB, or a
// smaller one (2 MB on a card of under 10 GiB of its own), so a half-empty slab holds less; a structure over half of it has a
// slab of its own. Read once.
uint64_t slab_size();

// A structure's range of a Slab: its bytes are free again when its last holder
// drops it. (rtmap.cpp says more.)
struct Lease {
    uint64_t slab = 0;
    uint64_t at = 0;
    uint64_t len = 0;
    Com<ID3D12Resource> resource;
    // The range's card address.
    uint64_t gpu = 0;
    // Kept by the cache (rtcache.cpp): other names may map it, so nothing is built into it again in place.
    std::atomic<bool> cached{false};
    // A move copies it (rtmoves.cpp): nothing is built into it again. Set and
    // asked under the map's lock, as `writers` is raised and asked there.
    std::atomic<bool> moving{false};
    // Builds into it being recorded (Writing): no move takes it.
    std::atomic<uint32_t> writers{0};

    // What a range is for: a build just made, a structure moved to its own
    // size, or one moved out of a buffer being emptied (which makes no buffer).
    enum class Use { Built, Kept, Packed };

    Lease(uint64_t slab_, uint64_t at_, uint64_t len_, Com<ID3D12Resource> resource_, uint64_t gpu_)
        : slab(slab_), at(at_), len(len_), resource(std::move(resource_)), gpu(gpu_) {}
    Lease(const Lease&) = delete;
    Lease& operator=(const Lease&) = delete;
    ~Lease();
    // `take_once`; without a buffer, what the cache keeps goes
    // first and the ask is made again.
    static std::shared_ptr<Lease> take(uint64_t size, Use use = Use::Built);
    static std::shared_ptr<Lease> take_once(uint64_t size, Use use = Use::Built);
    // The buffer of moved structures to empty next: one at most half full,
    // where the others have room for twice what it holds. It takes no range
    // until the next ask.
    static std::optional<uint64_t> to_empty();
};
// The slabs now: (leases, their bytes, slabs, their bytes, slabs of one
// structure each).
std::tuple<uint64_t, uint64_t, size_t, uint64_t, size_t> slab_counts();

// ---- prebuilt structures moved to ranges of their own size (rtmoves.cpp) ----

// VICIOUS_RT_SHRINK (on unless 0).
bool shrink_on();
// While one lives, a build into the range is being recorded (made under the
// map's lock).
class Writing {
public:
    explicit Writing(std::shared_ptr<Lease> lease);
    Writing(Writing&&) noexcept = default;
    Writing& operator=(Writing&&) = delete;
    ~Writing();

private:
    std::shared_ptr<Lease> lease_;
};
// The prebuilt structure at `name` was built with room to give back (called
// under the map's lock).
void moves_wait(uint64_t name);
// What can be moved now is copied on `l`, before the top levels built there,
// and what the card has moved is named by its new place.
void moves(const host::HostList& l, ID3D12GraphicsCommandList4* l4);
// A buffer of `qwords` qwords the card writes sizes into (rtrecord.cpp).
std::shared_ptr<PostBuild> post_build(uint64_t qwords);
// Runs each of the driver's own programs that build structures once, on a thread of its own (rtwarm.cpp).
void warm_builds();
// Whether at most FEW structures are built or moved side by side here.
bool few_at_once();
constexpr uint32_t FEW = 4;
// Where the card writes the `qwords` sizes `post` is for: into `post`, or,
// few at once, into memory of its own that `sizes_copied` copies from behind
// the barrier over it. The barrier that opens it for them goes to `before`.
ID3D12Resource* sizes_into(const host::HostList& l, const std::shared_ptr<PostBuild>& post, uint64_t qwords,
                           std::vector<D3D12_RESOURCE_BARRIER>& before);
void sizes_copied(ID3D12GraphicsCommandList* list, ID3D12Resource* from, const std::shared_ptr<PostBuild>& post, uint64_t qwords);

// A slab's card range meets `[base, base + len)`: how many (`window_opened`).
size_t slabs_meeting(uint64_t base, uint64_t len);

// ---- the title's structure memory and the heap slots (rtmemory.cpp) ----

// A device-local buffer of `size` bytes in the structures' state whose card
// range does not meet the address range of streamed memory (rtmemory.cpp says
// more); with `reserved`, a reserved buffer where one can be made.
std::optional<std::pair<Com<ID3D12Resource>, std::shared_ptr<Sparse>>> structure_buffer(uint64_t size,
                                                                                        std::string_view what,
                                                                                        bool reserved);
// Where a build or copy of the title's at `dest` goes: its block's buffer, with
// the span of its `need` bytes in a reserved block; none: refused, counted, and
// the record at `dest` ends. `range`, when given: set to the range the title
// gave `dest`.
std::optional<std::pair<Com<ID3D12Resource>, std::shared_ptr<Span>>> placed(uint64_t dest, uint64_t need,
                                                                           std::string_view what,
                                                                           uint64_t* range = nullptr);
#ifdef VICIOUS_DIAGNOSTICS
// The blocks alive: (the arena's: blocks, bytes; the others': blocks, bytes).
std::array<uint64_t, 4> block_counts();
// The slots showing a host top level and the empty one, and the H counts.
std::array<uint64_t, 7> heap_counts();
// The walks' dispatches since the last report: program, count (taken).
std::vector<std::pair<std::string, uint64_t>> take_unbuilt();
#endif
// The heap slots that show the top level at `at` stop showing it.
void unshow(uint64_t at);
// The top level at `dest` was built on `l` into `gpu` (its name), its bytes'
// span `span`: the slots of `dest` show it.
void shown_built(const host::HostList& l, uint64_t dest, const Com<ID3D12Resource>& resource, uint64_t gpu,
                 const std::shared_ptr<Span>& span, const std::shared_ptr<Holds>& holds);

// ---- what the title's calls do (rthooks.cpp, rtrecord.cpp) ----

// Reads a `T` of title memory.
template <typename T>
std::optional<T> read(uint64_t at) {
    if (at == 0) return std::nullopt;
    T v{};
    if (!host::read_into(reinterpret_cast<const uint8_t*>(at), std::span<uint8_t>(reinterpret_cast<uint8_t*>(&v), sizeof(T))))
        return std::nullopt;
    return v;
}

#ifdef VICIOUS_DIAGNOSTICS
// Where a geometry's triangles are in title memory, as its build named them:
// what the report needs to read one triangle again.
struct Source {
    uint64_t vertices_at = 0;
    uint64_t indices_at = 0;
    // 0: none.
    uint64_t transform_at = 0;
    // The low 15 bits, as the build masks it (bit 15 is `swap`).
    uint64_t stride = 0;
    uint32_t vertex_format = 0;
    // The title's: 0 none, 57 R16, 42 R32, 53 packed.
    uint32_t index_format = 0;
    // Packed indices: corners 0 and 2 change places.
    bool swap = false;
    uint32_t vertices = 0;
    uint32_t indices = 0;
};
#endif

// A host copy the jobs being made read, with the title range: brought up to
// date on the list the jobs are recorded on.
struct CopyRead {
    mirror::ShadowRef copy;
    uint64_t at = 0;
    uint64_t len = 0;
};

// A packed index buffer to decode: (geometry, source host address and bias,
// triangles, corner swap).
struct Decode {
    size_t geometry = 0;
    std::pair<uint64_t, uint64_t> source;
    uint32_t triangles = 0;
    bool swap = false;
    // The bytes of the copied source, from its start (the decode reads no
    // further).
    uint32_t ib_bytes = 0;
};
// Quantised positions (vertex format 16) to decode: (geometry, source of the
// header and vertices, vertices, stride).
struct Positions {
    size_t geometry = 0;
    std::pair<uint64_t, uint64_t> source;
    uint32_t vertices = 0;
    uint32_t stride = 0;
};
// A geometry's 3x4 transform: (geometry, title address, its 48 bytes as read
// at the call).
struct Transform {
    size_t geometry = 0;
    uint64_t at = 0;
    std::array<uint32_t, 12> bytes{};
};

// One structure of a call, as the host builds it.
struct Job {
    uint64_t dest = 0;
    bool top = false;
    uint32_t flags = 0;
    uint32_t count = 0;
    // Bottom level: the geometry descriptions (host addresses).
    std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometries;
    // Bottom level: the title addresses its vertices are read from.
    std::vector<uint64_t> vertices;
    // Bottom level: packed index buffers to decode.
    std::vector<Decode> decodes;
    // Bottom level: quantised positions to decode.
    std::vector<Positions> positions;
    // Bottom level: each geometry's 3x4 transform, put in the list's upload
    // memory where the build reads it (`place_transforms`). The title writes a
    // transform only where it makes the record that holds it
    // (`rt_MakeBvhRecord_Prebuild`, `rt_make_blob_bvh_record`,
    // `rt_bvh_record_copy`), before it hands the record to the call, in memory
    // of the coherent heap no object holds; nothing on the GPU but the builder
    // reads it.
    std::vector<Transform> transforms;
    // Top level: the title's instance array (host address, its bias from 16
    // bytes).
    std::optional<std::pair<uint64_t, uint32_t>> instances;
    // Top level: the title address of its instance descriptions.
    uint64_t described_at = 0;
    // Top level: up to 16 of the descriptions, evenly spread, as they were at
    // the call (`sample_instances`); none kept when they could not be read.
    std::vector<std::array<uint8_t, 64>> sample;
    // Top level: its instance array's range (`instance_array`).
    std::shared_ptr<Range> array;
    // What an update may not change of its full build (`shape_of`).
    uint64_t shape = 0;
    // The host's sizes of the structure, built in full (`size_job`).
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
    // If those bignesses are of hut whose corners can be told (`prebuild_info`).
    bool told = false;
    // A build's: the Block its destination lies in (`placed`). None for a
    // rehydrate's (a prebuilt structure, in a Slab).
    Com<ID3D12Resource> block;
    // A build's in a reserved block: the span of its destination's bytes, and
    // the bytes it was taken for (`placed`).
    std::optional<std::pair<std::shared_ptr<Span>, uint64_t>> span;
    // A build's: the range the title gave its destination, read at the call
    // (`placed`), so recording takes no lock of the title's. 0 for a
    // rehydrate's (it has no block).
    uint64_t range = 0;
    // A build's: its range of the title's scratch buffer, the host address and
    // the bytes (`title_scratch`). None for a rehydrate's: the title gives a
    // rehydrate no scratch, and the layer's own is used.
    std::optional<std::pair<uint64_t, uint64_t>> scratch;
    // Where the title asks for the structure's compacted size (its post-build
    // descriptions' destinations).
    std::vector<uint64_t> posts;
#ifdef VICIOUS_DIAGNOSTICS
    // Top level: the title's instance descriptions as read at the call, for the
    // report.
    std::vector<std::array<uint32_t, 16>> described;
    // Bottom level: where each geometry's triangles are in title memory, for
    // the report.
    std::vector<Source> sources;
#endif
};

// The 24-byte D3D12 inputs at `at` (type, flags, count, layout, pointer) as the
// host takes them: the level, the D3D12 build flags (the title's bits above
// them dropped), the count, the title address of the instance or geometry
// descriptions. A layout other than an array is refused (with descriptions to
// read).
struct Header {
    bool top = false;
    uint32_t flags = 0;
    uint32_t count = 0;
    uint64_t descs = 0;
};
// (a header, or why not)
struct HeaderOr {
    std::optional<Header> header;
    Refusal refusal = Refusal::Unreadable;
};
HeaderOr header(uint64_t at);

// A geometry description as the host builds it, from its 56 bytes alone
// (`describe`), and the title's side of it that the build reads buffers by.
struct Described {
    D3D12_RAYTRACING_GEOMETRY_DESC desc{};
    // The title's index and vertex formats, the description's transform field
    // (an address, or at a prebuild a marker: 0 none, else one), index and
    // vertex counts, index and vertex buffers (title addresses), stride (the
    // low 15 bits), corner swap (stride bit 15).
    uint32_t index_format = 0;
    uint32_t vertex_format = 0;
    uint64_t transform = 0;
    uint32_t indices = 0;
    uint32_t vertices = 0;
    uint64_t ib = 0;
    uint64_t vb = 0;
    uint64_t stride = 0;
    bool swap = false;
};
struct DescribedOr {
    std::optional<Described> described;
    Refusal refusal = Refusal::Unreadable;
};
DescribedOr describe(uint64_t g, uint64_t stand_in);

// The component bytes of a vertex format the host builds from (tier 1.1),
// none for others.
std::optional<uint64_t> component(uint32_t format);
// The bytes of one vertex of a format `component` takes.
uint64_t vertex_bytes(uint32_t format);

// D3D12 inputs of a structure: `count` instances at `instances` for a top
// level, `geometries` for a bottom level.
D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS host_inputs(
    bool top, uint32_t flags, uint32_t count, std::span<const D3D12_RAYTRACING_GEOMETRY_DESC> geometries,
    uint64_t instances);

// The host copies the jobs being made on this thread read (`job`,
// `title_scratch`): taken by the recording.
std::vector<CopyRead>& copies_read();

// Records `jobs` on the host list of the title's list `list`
// (rtrecord.cpp); `then` runs with the title's host list after (rehydrates:
// the cache keeps them).
void record_with(size_t list, std::vector<Job> jobs, std::vector<CopyRead> copies, bool rehydrate,
                 std::function<void(const host::HostList&)> then);

// Waits for memory a structure is built with (rtmemory.cpp): the kept
// structures go, and what the lists in flight hold comes back. `tries` counts
// the calls for one asking; past half a minute of them the program ends with
// the reason, for no ray may run without a structure the title built.
void await_memory(std::string_view what, uint64_t bytes, uint32_t& tries);
// `ask` again until it has the memory. With no lock of the layer held.
template <typename Ask>
auto insist(std::string_view what, uint64_t bytes, Ask&& ask) -> decltype(ask()) {
    for (uint32_t tries = 0;; await_memory(what, bytes, tries))
        if (auto got = ask()) return got;
}

// Puts the jobs' transforms in `l`'s upload memory (rthooks.cpp).
void place_transforms(const host::HostList& l, std::vector<Job>& jobs);

// Runs `f` on the host list and draw state of the title's list `list`, if it is
// one of ours with a host list. Whether it ran.
bool with_recording(size_t list, const std::function<void(const host::HostList&, void* state)>& f);
// The UAV barrier of every resource.
D3D12_RESOURCE_BARRIER uav_barrier();
// After ray tracing's own writes: a UAV barrier on each of `resources` (each
// once; nulls skipped), then `also`; the null barrier of every resource in
// their place with VICIOUS_RT_WIDE_BARRIERS=1 or past 64 resources.
void uav_barriers(ID3D12GraphicsCommandList* list, std::vector<ID3D12Resource*> resources,
                  const std::vector<D3D12_RESOURCE_BARRIER>& also = {});
// Dispatches of one pass at most.
inline constexpr uint32_t MOST_GROUPS = 65535;

// The instance arrays of the top levels named in `[at, at + len)` end with
// their memory.
void arrays_end(uint64_t at, uint64_t len);
// The instance array the builds of the top level at `dest` use, made now if
// none was yet; none when the pool has no room. With no lock of the layer held.
std::shared_ptr<Range> array_for(uint64_t dest);
// The size of the range the title gave a structure at `dest` (`range_at`): 0
// for none. Calls the arena's entries: with no lock of the layer held.
uint64_t given_range(uint64_t dest);
#ifdef VICIOUS_DIAGNOSTICS
// The transforms' check since the last report: the same at the submission,
// changed, not readable (taken).
std::array<uint64_t, 3> take_transform_check();
#endif

// ---- the cache of prebuilt structures (rtcache.cpp) ----

namespace cache {
// 128 bits.
struct Key {
    std::array<uint64_t, 2> lanes{};
    bool operator==(const Key&) const = default;
};
// A rehydrate's key, and a hash of its buffers' addresses (to tell a reload
// elsewhere).
struct Keyed {
    Key key;
    uint64_t places = 0;
};
// What a hit maps at the name.
struct Hit {
    std::shared_ptr<Lease> lease;
    std::shared_ptr<Range> range;
    std::optional<PostSlot> compacted;
    bool compactable = false;
};
// The key of the rehydrate description at `d`, or none (counted).
std::optional<Keyed> key(uint64_t d);
// Before the rehydrate of `keyed` is built: the kept structure if there is one
// whose build was sent.
std::optional<Hit> look(const Keyed& keyed);
// After the rehydrate of `keyed` was recorded for the structure now at `dest`.
void built(const host::HostList& l, uint64_t dest, const Keyed& keyed);
// The pool or a slab could not be had: everything kept goes. Whether anything
// went.
bool relieve();
#ifdef VICIOUS_DIAGNOSTICS
// The line, per frame.
void log(double frames);
#endif
}  // namespace cache

// Up to 16 of the `count` instance descriptions (64 bytes each) at title
// address `at`, evenly spread; empty when one cannot be read.
std::vector<std::array<uint8_t, 64>> sample_instances(uint64_t at, uint32_t count);

// ---- the report's records (rtreport.cpp, diagnostics builds) ----

#ifdef VICIOUS_DIAGNOSTICS
// A structure was mapped at `at` (it is no longer one ended with its memory).
void report_put(uint64_t at);
// The structure at `at` ended: what the report kept of it goes.
void report_ended(uint64_t at);
// The structure at `at` ended with its memory (`released`).
void report_ended_with_memory(uint64_t at);
// Program `k`'s structure view `view` was bound the top level at `top`.
void report_bound(size_t k, uint32_t view, uint64_t top);
// A top level was built at `dest` from the instance descriptions `described`
// (as the call read them): kept among its last builds.
void report_top(uint64_t dest, std::vector<std::array<uint32_t, 16>> described);
// A bottom level was built at `dest` (`how`) from `job`'s geometries.
void report_bottom(uint64_t dest, const char* how, const Job& job);
// Of `unnamed` (bottom levels instances name with no host structure), those at
// an address whose structure ended with its memory.
size_t report_named_ended(const std::vector<uint64_t>& unnamed);
// The bottom level at `dest` was made as `how`, with no geometries kept.
void report_made(uint64_t dest, std::string how);
// The structure at `dest` was copied from `source` (a top level keeps the
// source's instance lists, a bottom level its geometries).
void report_copied(uint64_t dest, uint64_t source, bool top);
// The opaque bits of the dehydrated leaves of a rehydrate's description `i` at
// `desc` (its source at `cpu`) against `job`'s geometries' flags.
void leaf_flags(const Job& job, uint64_t desc, uint64_t cpu, uint64_t i);
#endif

// ---- the title's calls (rthooks.cpp), from bvh.cpp ----

// The sizes (result, scratch, update scratch) the title is told; none without
// host ray tracing (the builder answers).
std::optional<std::array<uint64_t, 3>> prebuild(uint64_t inputs, uint64_t stream);
void built(size_t list, uint32_t count, const uint8_t* descs);
void rehydrated(size_t list, uint32_t count, const uint8_t* descs, const uint64_t* cpu);
void copied(size_t list, uint64_t dest, uint64_t source, uint32_t mode);
// The instance counts the title asked top-level sizes for: the host's size to
// the largest count answered with it.
host::Locked<std::map<uint64_t, uint32_t>>::Guard top_asks();

}  // namespace vicious::gpu::rt
