// The host views made from the title's (host.h): buffer views on their host
// copies, texture views on their host textures, null views, and what a use
// of a view finds it to be.

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <format>
#include <map>
#include <set>

#include "bridge/gpudescriptor.h"
#include "bridge/gpumirror.h"
#include "bridge/gpu.h"
#include "bridge/gpupresent.h"
#include "gpu/descriptor/host.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/texevents.h"
#include "gpu/resource/views.h"

namespace vicious::gpu::descriptor {

namespace {

constexpr std::string_view TARGET = HOST_TARGET;

// The layer's anisotropic filtering option (vicious_gpu_anisotropy_set),
// taken where the title's samplers are made: 0 leaves them as the title
// made them; 2 to 16 makes a trilinear sampler that spans mip levels
// anisotropic with that many taps, and raises an anisotropic one to at
// least that many.
std::atomic<uint32_t> ANISOTROPY{0};

D3D12_SAMPLER_DESC with_anisotropy(D3D12_SAMPLER_DESC d) {
    const uint32_t taps = ANISOTROPY.load(std::memory_order_relaxed);
    if (taps == 0 || !(d.MaxLOD > d.MinLOD)) return d;
    if (d.Filter == D3D12_FILTER_ANISOTROPIC) {
        d.MaxAnisotropy = std::max(std::clamp<UINT>(d.MaxAnisotropy, 1, 16), UINT(taps));
    } else if (d.Filter == D3D12_FILTER_MIN_MAG_MIP_LINEAR) {
        d.Filter = D3D12_FILTER_ANISOTROPIC;
        d.MaxAnisotropy = taps;
    }
    return d;
}

// Logs `text` (a warning) the first time it happens at the call site.
#define VICIOUS_HOST_ONCE(...)                                                 \
    do {                                                                       \
        static std::once_flag vicious_once_;                                   \
        std::call_once(vicious_once_, [&] { logf(Level::Warn, TARGET, __VA_ARGS__); }); \
    } while (0)

void shows_wrote(D3D12_CPU_DESCRIPTOR_HANDLE at, ID3D12Resource* object, std::string_view by) {
    vicious_gpu_shows_wrote(at.ptr, object, reinterpret_cast<const uint8_t*>(by.data()), by.size());
}

// ---- view descriptions ----

// A view description from its words, with the format as the host has it.
D3D12_SHADER_RESOURCE_VIEW_DESC srv_desc(const uint32_t* words) {
    uint32_t w[10];
    std::memcpy(w, words, sizeof w);
    w[0] = resource::resource_pc_format(w[0]);
    D3D12_SHADER_RESOURCE_VIEW_DESC d;
    static_assert(sizeof d == sizeof w);
    std::memcpy(&d, w, sizeof d);
    return d;
}

D3D12_UNORDERED_ACCESS_VIEW_DESC uav_desc(const uint32_t* words) {
    uint32_t w[10];
    std::memcpy(w, words, sizeof w);
    w[0] = resource::resource_pc_format(w[0]);
    D3D12_UNORDERED_ACCESS_VIEW_DESC d;
    static_assert(sizeof d == sizeof w);
    std::memcpy(&d, w, sizeof d);
    return d;
}

uint64_t format_bytes(uint32_t format) {
    auto e = resource::resource_element(format);
    return e ? e->first : 0;
}

// Bytes per element of a buffer view.
uint64_t element_size(const D3D12_SHADER_RESOURCE_VIEW_DESC& desc) {
    const D3D12_BUFFER_SRV& b = desc.Buffer;
    if (b.StructureByteStride > 0) return b.StructureByteStride;
    if (b.Flags & D3D12_BUFFER_SRV_FLAG_RAW) return 4;
    return format_bytes(uint32_t(desc.Format));
}

// `host_buffer_range` of an unordered access view of memory at `base`.
std::optional<std::pair<uint64_t, uint64_t>> unordered_range(uint64_t base, const uint32_t* words) {
    D3D12_UNORDERED_ACCESS_VIEW_DESC desc = uav_desc(words);
    const D3D12_BUFFER_UAV& b = desc.Buffer;
    uint64_t element;
    if (b.StructureByteStride > 0) {
        element = b.StructureByteStride;
    } else if (b.Flags & D3D12_BUFFER_UAV_FLAG_RAW) {
        element = 4;
    } else {
        auto e = resource::resource_element(uint32_t(desc.Format));
        if (!e) return std::nullopt;
        element = e->first;
    }
    return std::pair<uint64_t, uint64_t>{base + b.FirstElement * element, uint64_t(b.NumElements) * element};
}

const Object* object_of(uint64_t resource) { return reinterpret_cast<const Object*>(uintptr_t(resource)); }

uint64_t placed_base(const View& view) {
    const uint32_t* d = view.placed_desc();
    return uint64_t(d[10]) | uint64_t(d[11]) << 32;
}

// An untyped buffer view (`first`, `count` elements of `element` bytes,
// `offset` bytes into its host copy: a structured view and its stride, or
// the title's raw view and 4) as a raw view: its first dword, its dwords, and
// the bytes (0, 4, 8 or 12) by which it begins before the view's own.
// Translated shaders read every untyped buffer through raw handles, at
// `element * stride + offset` for a structured access (the stride from the
// used-resource entry, or from the table by heap slot for a buffer picked by
// index), and D3D12 leaves a raw read through a structured view undefined. A
// raw view must begin on 16 bytes of its buffer
// (D3D12_RAW_UAV_SRV_BYTE_ALIGNMENT); the console's untyped views begin on
// any dword (the instance culling's index lists begin on 4). So the raw view
// begins on the 16 bytes at or below the view's start, with as many more
// dwords, and the shader adds that shift to every byte offset through the
// slot and takes it from the sizes it reports (the translator's SLOT_SHIFTS,
// `HostHeap::set_shift`): it reads the view's own bytes, and the ones before
// them are outside it. None where the bytes do not start on 4 or are not
// whole dwords. A view of no elements has no dwords (and is refused: left
// null, as the console's descriptor of no records reads nothing).
struct RawWindow {
    uint64_t first;
    uint32_t count;
    uint32_t shift;
};
std::optional<RawWindow> raw_window(uint64_t offset, uint64_t first, uint32_t count, uint32_t element) {
    if (element == 0) return std::nullopt;
    if (first > UINT64_MAX / element) return std::nullopt;
    uint64_t start = first * element;
    if (start > UINT64_MAX - offset) return std::nullopt;
    start += offset;
    uint64_t bytes = uint64_t(count) * element;
    if (start % 4 != 0 || bytes % 4 != 0) return std::nullopt;
    uint64_t shift = start % 16;
    uint64_t dwords = bytes == 0 ? 0 : (shift + bytes) / 4;
    if (dwords > UINT32_MAX) return std::nullopt;
    return RawWindow{(start - shift) / 4, uint32_t(dwords), uint32_t(shift)};
}

// Whether the host accepts a buffer view with these fields of a buffer of
// `width` bytes. It removes the device for one it does not (view creation
// returns nothing), and the console is laxer: the title's heap holds views
// past their memory's end, of no elements, of typeless formats without the
// raw flag, with strides the host has no structured buffers for. Since every
// buffer view of the heap is made for shaders that pick them by index, one
// such view ended the run.
// Whether the host makes typed buffer views in `format` (`unordered`: typed
// unordered ones too), asked once per format; a view in a format it does not
// support removes the device (VICIOUS_BUFFER_FORMAT_CHECK=0: not asked).
bool buffer_format_supported(uint32_t format, bool unordered) {
    static const bool check = env("VICIOUS_BUFFER_FORMAT_CHECK") != "0";
    if (!check) return true;
    static std::mutex lock;
    static std::vector<std::pair<uint32_t, uint32_t>> known;
    uint32_t support = 0;
    {
        std::lock_guard g(lock);
        bool found = false;
        for (const auto& [f, s] : known)
            if (f == format) {
                support = s;
                found = true;
                break;
            }
        if (!found) {
            if (ID3D12Device* device = resource::host_device()) {
                D3D12_FEATURE_DATA_FORMAT_SUPPORT asked{};
                asked.Format = DXGI_FORMAT(format);
                // A plain query into a struct of its size.
                if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &asked, sizeof asked)))
                    support = uint32_t(asked.Support1);
            }
            known.emplace_back(format, support);
        }
    }
    uint32_t need = D3D12_FORMAT_SUPPORT1_BUFFER;
    if (unordered) need |= D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW;
    return (support & need) == need;
}

bool buffer_view_ok(DXGI_FORMAT format, uint64_t first, uint32_t count, uint32_t stride, bool raw, uint64_t width,
                    bool unordered = false) {
    uint32_t f = uint32_t(format);
    uint64_t element;
    if (raw) {
        // raw: R32 typeless, counted in dwords, starting on 16 bytes
        if (format != DXGI_FORMAT_R32_TYPELESS || stride != 0 || first % 4 != 0) return false;
        element = 4;
    } else if (stride > 0) {
        // structured: no format, a stride the host takes
        if (format != DXGI_FORMAT_UNKNOWN || stride > 2048 || stride % 4 != 0) return false;
        element = stride;
    } else {
        // typed: a format with a size that is not typeless
        bool typeless = resource::resource_family(f) == f && resource::resource_family(f + 1) == f;
        auto e = resource::resource_element(f);
        if (!e || e->second != 1 || f == 0 || typeless || e->first == 0) return false;
        if (!buffer_format_supported(f, unordered)) return false;
        element = e->first;
    }
    if (count == 0) return false;
    if (first > UINT64_MAX - count) return false;
    uint64_t end = first + count;
    if (element != 0 && end > UINT64_MAX / element) return false;
    return end * element <= width;
}

// VICIOUS_VIEW_SLACK (on unless 0): a typed or structured buffer view of the
// title's reaches 4 KiB past its last element, within the host copy of its
// memory, as the console's writes and reads past a view's end land in the
// memory after it. The fog's ray-tile pass (CS_GenerateRayCoords) appends 80
// x 46 tile blocks to a list of 80 x 45 entries a class; in open sky, where
// every block is one class, 80 land past the view. Dropped on the host, those
// tiles were never rebuilt and kept the fog and clouds of two frames before:
// squares in the sky while the camera turns.
// (Copies placed on 4 KiB pages keep this room past their bytes: ownedslab's
// VIEW_ROOM.)
constexpr uint64_t VIEW_SLACK = 4096;

bool view_slack_on() {
    static const bool on = env("VICIOUS_VIEW_SLACK") != "0";
    return on;
}

// `count` elements of `element` bytes and VIEW_SLACK bytes more.
uint32_t with_slack(uint32_t count, uint64_t element) {
    if (element == 0 || count == 0 || !view_slack_on()) return count;
    const uint64_t more = VIEW_SLACK / element;
    return uint32_t(std::min<uint64_t>(uint64_t(count) + more, UINT32_MAX));
}

// How many of `count` elements of `element` bytes from `first` on lie in
// `width` bytes: the console lets a view reach past its buffer's end, the
// host refuses one (and the slot was left null: every read of it zero). A
// view with no element inside keeps its count (and is refused).
uint32_t elements_inside(uint64_t first, uint32_t count, uint64_t element, uint64_t width) {
    uint64_t whole = width / std::max<uint64_t>(element, 1);
    uint64_t room = whole > first ? whole - first : 0;
    if (room == 0 || room > UINT32_MAX) return count;
    return std::min(count, uint32_t(room));
}

// Why a buffer view's host slot reads nothing, as nullviews counts it (its
// names there): no host copy of its memory; a typed view not on an element
// of its copy, the copy a buffer of its own; the same in the fed heap, with
// no buffer of those bytes on the element's grid (`Shadow::on_element`); a
// typeless typed view of channels under 32 bits; no element; no element
// inside the copy; a raw view the host refuses; another view the host
// refuses (format, stride); unordered access to a copy shaders cannot write.
// Then two that are not made by `host_make`: a structured view made
// structured as its bytes do not start on 16 of its copy, which is not null
// but read through raw handles (NULLVIEWS_MISMATCH); a root view not on 16
// bytes whose program adds no bias to its offsets (`draw`, root
// SRVs).
namespace buffer_null {
constexpr uint8_t NO_COPY = 10, OFF_ELEMENT = 11, OFF_ELEMENT_NO_ALIAS = 12, TYPELESS = 13, NO_ELEMENTS = 14,
                  PAST_END = 15, RAW_REFUSED = 16, REFUSED = 17, NOT_WRITABLE = 18;
#ifdef VICIOUS_DIAGNOSTICS
constexpr uint8_t STRUCTURED_OFF_16 = 19, ROOT_OFF_16 = 20;
static_assert(STRUCTURED_OFF_16 == resource::NULLVIEWS_MISMATCH);
#endif
static_assert(NO_COPY == resource::NULLVIEWS_BUF_FIRST);
}  // namespace buffer_null

// Diagnostics: a buffer view left null, and why (one of buffer_null, named
// as nullviews names it). Told at each doubling of the distinct views of a
// kind.
void left_null([[maybe_unused]] uint8_t why, [[maybe_unused]] bool unordered, [[maybe_unused]] uint64_t address,
               [[maybe_unused]] uint64_t len, [[maybe_unused]] uint64_t element, [[maybe_unused]] uint64_t first) {
#ifdef VICIOUS_DIAGNOSTICS
    static std::mutex lock;
    static std::map<std::tuple<uint8_t, bool, uint64_t>, std::set<std::pair<uint64_t, uint64_t>>> seen;
    std::lock_guard g(lock);
    auto& views = seen[{why, unordered, element}];
    if (views.insert({address, len}).second && std::has_single_bit(views.size()))
        logf(Level::Warn, TARGET,
             "buffer views left null: {} views={} unordered={} element={} first={} len={} address={:#x}",
             resource::nullviews_name(why), views.size(), unordered, element, first, len, address);
#endif
}

// Diagnostics: why the buffer view being made reads nothing (nullviews, one
// of buffer_null), counted for the path making it.
void null_buffer([[maybe_unused]] uint8_t why) {
#ifdef VICIOUS_DIAGNOSTICS
    resource::nullviews_made_null(why);
#endif
}

#ifdef VICIOUS_DIAGNOSTICS
// Whether a structured view (`first`, `count` elements of `stride` bytes,
// `offset` bytes into its host copy) is left structured by `raw_window` for
// its start alone: whole dwords, but not starting on 16 bytes.
bool structured_off_16(uint64_t offset, uint64_t first, uint32_t count, uint32_t stride) {
    uint64_t bytes = uint64_t(count) * stride;
    if (stride == 0 || bytes % 4 != 0 || bytes / 4 > UINT32_MAX) return false;
    if (first > UINT64_MAX / stride) return false;
    uint64_t b = first * stride;
    if (b > UINT64_MAX - offset) return false;
    return (b + offset) % 16 != 0;
}

// Diagnostics: a buffer view made (nullviews BUFFER_HOW), from the title's
// description (`first`, `count`, `stride`, `title_raw`) with `format`: as a
// raw view from the 16 bytes at or below an untyped view's bytes, by the
// bytes it begins early (`shift`, see `raw_window`), a structured view's and
// the title's raw view's apart; else by the description. A structured view
// left structured for its start alone (none is: `raw_window` takes any start
// on 4) is noted as read through raw handles (NULLVIEWS_MISMATCH) for the
// stage that reads it.
void made_how(bool unordered, DXGI_FORMAT format, uint64_t first, uint32_t count, uint32_t stride, bool title_raw,
              std::optional<uint32_t> shift, uint64_t offset) {
    size_t how;
    if (shift) {
        size_t by = *shift / 4;
        how = title_raw ? resource::NULLVIEWS_HOW_RAW + by : resource::NULLVIEWS_HOW_STRUCTURED_RAW + by;
    } else if (format == DXGI_FORMAT_UNKNOWN && stride > 0) {
        if (structured_off_16(offset, first, count, stride)) {
            resource::nullviews_made(resource::NULLVIEWS_MISMATCH);
            how = resource::NULLVIEWS_HOW_STRUCTURED_OFF_16;
        } else {
            how = resource::NULLVIEWS_HOW_STRUCTURED_OTHER;
        }
    } else {
        how = resource::NULLVIEWS_HOW_TYPED;
    }
    resource::nullviews_buffer_how(unordered, how, 1);
}
#endif

// Diagnostics: which refusal of `buffer_view_ok` a view met.
uint8_t refusal(DXGI_FORMAT format, uint64_t first, uint32_t count, bool raw, uint64_t unit, uint64_t width) {
    uint32_t f = uint32_t(format);
    if (count == 0) return buffer_null::NO_ELEMENTS;
    uint64_t u = std::max<uint64_t>(unit, 1);
    uint64_t at = first > UINT64_MAX / u ? UINT64_MAX : first * u;
    if (at >= width) return buffer_null::PAST_END;
    if (raw) return buffer_null::RAW_REFUSED;
    if (f != 0 && resource::resource_family(f) == f && resource::resource_family(f + 1) == f)
        return buffer_null::TYPELESS;
    return buffer_null::REFUSED;
}

// The typed format a typed shader view of a typeless format is made in, for
// the typeless formats of 32-bit channels (R32G32B32A32, R32G32B32, R32G32,
// R32): its float one. The host takes no typeless typed view; translated
// shaders declare every typed buffer they read with float channels
// (`cpp/shader/emit/` lowering, `buffer_load_format_*`), and a load of
// 32-bit channels converts nothing whatever the number format, so the float
// format gives the shader the title's bits as any of the family would.
// Narrower typeless formats (whose number format changes the values) are
// left refused.
std::optional<DXGI_FORMAT> typeless_as_float(DXGI_FORMAT format) {
    switch (format) {
        case DXGI_FORMAT_R32G32B32A32_TYPELESS:
            return DXGI_FORMAT_R32G32B32A32_FLOAT;
        case DXGI_FORMAT_R32G32B32_TYPELESS:
            return DXGI_FORMAT_R32G32B32_FLOAT;
        case DXGI_FORMAT_R32G32_TYPELESS:
            return DXGI_FORMAT_R32G32_FLOAT;
        case DXGI_FORMAT_R32_TYPELESS:
            return DXGI_FORMAT_R32_FLOAT;
        default:
            return std::nullopt;
    }
}

// `VICIOUS_VIEW_HOLD`: the view `host_make` made, noted for a long hold's
// detail (a hold on this thread with the switch on; else nothing).
void note_view(uint8_t kind, uint8_t source, int32_t format, ID3D12Resource* resource, uint64_t bytes) {
    if (!resource::viewhold_wants_view()) return;
    resource::ViewMade v{};
    v.kind = kind;
    v.source = source;
    v.format = format;
    v.width = bytes;
    v.dimension = 1;
    if (resource) {
        // A live resource.
        D3D12_RESOURCE_DESC d = resource->GetDesc();
        v.dimension = int32_t(d.Dimension);
        if (d.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) {
            v.width = d.Width;
            v.height = d.Height;
            v.depth = d.DepthOrArraySize;
        } else if (bytes == 0) {
            v.width = d.Width;
        }
    }
    resource::viewhold_view_made(v);
}

// The host copy of title memory `[address, address + len)` as a view's making
// fetches it (`VICIOUS_BUFFER_AHEAD`'s account and the hold's timer around
// it).
mirror::ShadowRef fetch_copy(uint64_t address, uint64_t len) {
    uint64_t ahead = vicious_gpu_bufahead_fetch_begin();
    vicious_gpu_viewhold_fetch timer{};
    bool timed = resource::viewhold_fetch_timer(&timer);
    mirror::ShadowRef shadow = mirror::shadow_find(address, len);
    if (timed) resource::viewhold_fetch_end(timer);
    vicious_gpu_bufahead_fetch_end(ahead, address, len, shadow.get());
    return shadow;
}

// `buffer_srv` on `shadow`, the copy of the title buffer `[address, address +
// len)`: the buffer of the host's on the element grid it was made on instead
// of the copy's own (a typed view off the copy's elements,
// `Shadow::on_element`), and the bytes its raw view begins early by.
std::optional<HostMade> buffer_srv_on(mirror::Shadow& shadow, uint64_t address, uint64_t len,
                                      D3D12_SHADER_RESOURCE_VIEW_DESC desc, D3D12_CPU_DESCRIPTOR_HANDLE at) {
    uint64_t offset = address - shadow.start;
#ifdef VICIOUS_DIAGNOSTICS
    DXGI_FORMAT title_format = desc.Format;
#endif
    // A structured view, or the title's raw view, as a raw view from the 16
    // bytes at or below its bytes (see `raw_window`).
    const D3D12_BUFFER_SRV structured = desc.Buffer;
    bool title_raw = desc.Format == DXGI_FORMAT_R32_TYPELESS && (structured.Flags & D3D12_BUFFER_SRV_FLAG_RAW) != 0;
    uint32_t untyped = title_raw ? 4 : desc.Format == DXGI_FORMAT_UNKNOWN ? structured.StructureByteStride : 0;
    auto window = raw_window(offset, structured.FirstElement, structured.NumElements, untyped);
    if (window) {
        desc.Format = DXGI_FORMAT_R32_TYPELESS;
        desc.Buffer.FirstElement = window->first;
        desc.Buffer.NumElements = window->count;
        desc.Buffer.StructureByteStride = 0;
        desc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
    }
    uint32_t shift = window ? window->shift : 0;
    // A typed view of a typeless format: in its float format, if it has one
    // for shaders (`typeless_as_float`).
    bool typed = !window && desc.Buffer.StructureByteStride == 0 && (desc.Buffer.Flags & D3D12_BUFFER_SRV_FLAG_RAW) == 0;
    if (typed) {
        if (auto f = typeless_as_float(desc.Format)) {
            desc.Format = *f;
#ifdef VICIOUS_DIAGNOSTICS
            resource::nullviews_buffer_made(resource::NULLVIEWS_MADE_AS_FLOAT, 1);
#endif
        }
    }
    uint64_t element = element_size(desc);
    D3D12_BUFFER_SRV& buffer = desc.Buffer;
    // The host buffer the view is made on: the copy, or for a typed view not
    // on an element of it, a buffer of the same bytes on the element's grid
    // where the copy has one (`Shadow::on_element`: title memory in place, the
    // fed heap), with its bytes.
    ID3D12Resource* on_grid = nullptr;
    uint64_t on_grid_bytes = 0;
    if (!window) {
        uint64_t start = offset;
        if (element == 0 || offset % element != 0) {
            std::optional<std::tuple<ID3D12Resource*, uint64_t, uint64_t>> grid;
            if (element > 0) grid = shadow.on_element(address, element);
            if (!grid) {
                VICIOUS_HOST_ONCE("buffer view: not on an element of its host copy, left null offset={} element={}",
                                  offset, element);
                uint8_t why = element == 0       ? buffer_null::REFUSED
                              : shadow.lines     ? buffer_null::OFF_ELEMENT_NO_ALIAS
                                                 : buffer_null::OFF_ELEMENT;
                left_null(why, false, address, len, element, buffer.FirstElement);
                null_buffer(why);
                return std::nullopt;
            }
#ifdef VICIOUS_DIAGNOSTICS
            resource::nullviews_buffer_made(resource::NULLVIEWS_MADE_ON_GRID, 1);
            resource::nullviews_buffer_made(resource::NULLVIEWS_MADE_ON_GRID_12, element == 12 ? 1 : 0);
#endif
            auto [grid_buffer, grid_at, grid_bytes] = *grid;
            start = grid_at;
            on_grid = grid_buffer;
            on_grid_bytes = grid_bytes;
            // (The grid buffer: a fetch, made once per grid line.)
            resource::viewhold_mark(resource::ViewHoldPart::Fetch);
        }
        buffer.FirstElement += start / element;
    }
    uint64_t width = on_grid ? on_grid_bytes : shadow.host_shape().first;
    uint64_t unit = window ? 4 : element;
    if (!window) buffer.NumElements = with_slack(buffer.NumElements, unit);
    buffer.NumElements = elements_inside(buffer.FirstElement, buffer.NumElements, unit, width);
    uint64_t first = buffer.FirstElement;
    uint32_t count = buffer.NumElements, stride = buffer.StructureByteStride;
    bool raw = (buffer.Flags & D3D12_BUFFER_SRV_FLAG_RAW) != 0;
    if (!buffer_view_ok(desc.Format, first, count, stride, raw, width)) {
        host_count(HOST_REFUSED_VIEWS).fetch_add(1, std::memory_order_relaxed);
        uint8_t why = refusal(desc.Format, first, count, raw, unit, width);
        left_null(why, false, address, len, element, first);
        null_buffer(why);
        VICIOUS_HOST_ONCE(
            "buffer view: the host would refuse it, left null format={} first={} count={} stride={} raw={} width={}",
            int32_t(desc.Format), first, count, stride, raw, width);
        return std::nullopt;
    }
    // The console has no component mapping; one the host does not know is the
    // default's.
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    ID3D12Device* device = resource::host_device();
    if (!device) return std::nullopt;
    // The bytes of an element, as `buffer_view_ok` took them.
    uint64_t bytes = raw ? 4 : stride > 0 ? stride : format_bytes(uint32_t(desc.Format));
    resource::viewhold_mark(resource::ViewHoldPart::View);
    ID3D12Resource* made_on = on_grid ? on_grid : shadow.buffer.get();
    vicious_gpu_byteviews_srv(device, made_on, &desc, bytes, at.ptr);
    resource::viewhold_mark(resource::ViewHoldPart::Device);
    note_view(resource::VIEWHOLD_VK_SRV_BUFFER,
              on_grid ? resource::VIEWHOLD_SRC_GRID : resource::VIEWHOLD_SRC_BUFFER_COPY, int32_t(desc.Format),
              nullptr, len);
#ifdef VICIOUS_DIAGNOSTICS
    made_how(false, title_format, structured.FirstElement, structured.NumElements, structured.StructureByteStride,
             title_raw, window ? std::optional<uint32_t>(window->shift) : std::nullopt, offset);
#endif
    return HostMade{Com<ID3D12Resource>::share(made_on), shift};
}

// A shader view of title buffer memory at `address` (`len` bytes) on its host
// copy: the first element moves by the copy's offset.
std::optional<HostMade> buffer_srv(uint64_t address, uint64_t len, D3D12_SHADER_RESOURCE_VIEW_DESC desc,
                                   D3D12_CPU_DESCRIPTOR_HANDLE at) {
    mirror::ShadowRef shadow = fetch_copy(address, len);
    resource::viewhold_mark(resource::ViewHoldPart::Fetch);
    if (!shadow) {
        null_buffer(buffer_null::NO_COPY);
        return std::nullopt;
    }
    resource::viewhold_fetched(size_t(uintptr_t(shadow.get())));
    return buffer_srv_on(*shadow, address, len, desc, at);
}

// An unordered access view of title buffer memory at `address` (`len` bytes)
// on its host copy, as `buffer_srv`; none if the copy cannot be written by
// shaders (upload memory). What shaders write stays in the host copy; title
// memory (and so the CPU, and copies run on the CPU) does not see it.
std::optional<HostMade> buffer_uav(uint64_t address, uint64_t len, D3D12_UNORDERED_ACCESS_VIEW_DESC desc,
                                   D3D12_CPU_DESCRIPTOR_HANDLE at) {
    mirror::ShadowRef shadow = fetch_copy(address, len);
    resource::viewhold_mark(resource::ViewHoldPart::Fetch);
    if (!shadow) {
        null_buffer(buffer_null::NO_COPY);
        return std::nullopt;
    }
    resource::viewhold_fetched(size_t(uintptr_t(shadow.get())));
    D3D12_RESOURCE_FLAGS flags = shadow->host_shape().second;
    if ((flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) == 0) {
        VICIOUS_HOST_ONCE("unordered buffer view: shaders cannot write its host copy, left null");
        null_buffer(buffer_null::NOT_WRITABLE);
        return std::nullopt;
    }
#ifdef VICIOUS_DIAGNOSTICS
    DXGI_FORMAT title_format = desc.Format;
    const D3D12_BUFFER_UAV title = desc.Buffer;
#endif
    DXGI_FORMAT format = desc.Format;
    D3D12_BUFFER_UAV& buffer = desc.Buffer;
    bool title_raw = format == DXGI_FORMAT_R32_TYPELESS && (buffer.Flags & D3D12_BUFFER_UAV_FLAG_RAW) != 0;
    uint64_t element = buffer.StructureByteStride > 0                ? buffer.StructureByteStride
                       : (buffer.Flags & D3D12_BUFFER_UAV_FLAG_RAW) ? 4
                                                                     : format_bytes(uint32_t(desc.Format));
    uint64_t offset = address - shadow->start;
    // A structured view, or the title's raw view, as a raw view from the 16
    // bytes at or below its bytes (see `raw_window`).
    uint32_t untyped = title_raw ? 4 : format == DXGI_FORMAT_UNKNOWN ? buffer.StructureByteStride : 0;
    auto window = raw_window(offset, buffer.FirstElement, buffer.NumElements, untyped);
    uint32_t shift = window ? window->shift : 0;
    if (window) {
        buffer.FirstElement = window->first;
        buffer.NumElements = window->count;
        buffer.StructureByteStride = 0;
        buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
    } else {
        if (element == 0 || offset % element != 0) {
            VICIOUS_HOST_ONCE(
                "unordered buffer view: not on an element of its host copy, left null offset={} element={}", offset,
                element);
            left_null(buffer_null::OFF_ELEMENT, true, address, len, element, buffer.FirstElement);
            null_buffer(buffer_null::OFF_ELEMENT);
            return std::nullopt;
        }
        buffer.FirstElement += offset / element;
    }
    buffer.CounterOffsetInBytes = 0;
    uint64_t width = shadow->host_shape().first;
    uint64_t unit = window ? 4 : element;
    if (!window) buffer.NumElements = with_slack(buffer.NumElements, unit);
    buffer.NumElements = elements_inside(buffer.FirstElement, buffer.NumElements, unit, width);
    uint64_t first = buffer.FirstElement;
    uint32_t count = buffer.NumElements, stride = buffer.StructureByteStride;
    bool raw = (buffer.Flags & D3D12_BUFFER_UAV_FLAG_RAW) != 0;
    // (Left out at first: every structured unordered access view was then
    // refused by `buffer_view_ok` and left null.)
    if (window) desc.Format = DXGI_FORMAT_R32_TYPELESS;
    if (!buffer_view_ok(desc.Format, first, count, stride, raw, width, true)) {
        host_count(HOST_REFUSED_VIEWS).fetch_add(1, std::memory_order_relaxed);
        uint8_t why = refusal(desc.Format, first, count, raw, unit, width);
        left_null(why, true, address, len, element, first);
        null_buffer(why);
        VICIOUS_HOST_ONCE(
            "unordered buffer view: the host would refuse it, left null format={} first={} count={} stride={} raw={} "
            "width={}",
            int32_t(desc.Format), first, count, stride, raw, width);
        return std::nullopt;
    }
    ID3D12Device* device = resource::host_device();
    if (!device) return std::nullopt;
    resource::viewhold_mark(resource::ViewHoldPart::View);
    // A live buffer and a slot of our heap.
    device->CreateUnorderedAccessView(shadow->buffer.get(), nullptr, &desc, at);
    resource::viewhold_mark(resource::ViewHoldPart::Device);
    note_view(resource::VIEWHOLD_VK_UAV_BUFFER, resource::VIEWHOLD_SRC_BUFFER_COPY, int32_t(desc.Format), nullptr, len);
    shows_wrote(at, shadow->buffer.get(), "as an unordered buffer view");
#ifdef VICIOUS_DIAGNOSTICS
    made_how(true, title_format, title.FirstElement, title.NumElements, title.StructureByteStride, title_raw,
             window ? std::optional<uint32_t>(window->shift) : std::nullopt, offset);
#endif
    return HostMade{Com<ID3D12Resource>::share(shadow->buffer.get()), shift};
}

}  // namespace

// ---- what buffer views read ----

bool host_is_texture_view(const View& view) {
    switch (view.kind) {
        case ViewKind::Placed:
            return !view.placed_unordered() && view.placed_resource()[0] != 1;
        case ViewKind::Shader:
            return !resource::resource_buffer_bytes(object_of(view.a));
        default:
            return false;
    }
}

// Bytes per element of a buffer view, as the console's descriptor holds them
// for indexed reads (structured: the stride; raw: 1, the index is the byte;
// typed: the format's); none if `view` is not a buffer view.
std::optional<uint32_t> host_view_stride(const View& view) {
    constexpr uint32_t BUFFER = 1;
    const uint32_t* words = nullptr;
    bool unordered = false;
    switch (view.kind) {
        case ViewKind::Shader:
            if (!view.has_desc() || view.words[1] != BUFFER) return std::nullopt;
            words = view.words.data();
            break;
        case ViewKind::Unordered:
            if (!view.has_desc() || view.words[1] != BUFFER) return std::nullopt;
            words = view.words.data();
            unordered = true;
            break;
        case ViewKind::Placed:
            if (view.placed_resource()[0] != BUFFER) return std::nullopt;
            words = view.placed_desc();
            unordered = view.placed_unordered();
            break;
        default:
            return std::nullopt;
    }
    uint32_t stride;
    bool raw;
    DXGI_FORMAT format;
    if (unordered) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC d = uav_desc(words);
        stride = d.Buffer.StructureByteStride;
        raw = (d.Buffer.Flags & D3D12_BUFFER_UAV_FLAG_RAW) != 0;
        format = d.Format;
    } else {
        D3D12_SHADER_RESOURCE_VIEW_DESC d = srv_desc(words);
        stride = d.Buffer.StructureByteStride;
        raw = (d.Buffer.Flags & D3D12_BUFFER_SRV_FLAG_RAW) != 0;
        format = d.Format;
    }
    if (stride > 0) return stride;
    if (raw) return 1;
    return uint32_t(format_bytes(uint32_t(format)));
}

// The title memory a buffer shader or unordered access view reads: its
// address and length.
std::optional<std::pair<uint64_t, uint64_t>> host_buffer_range(const View& view) {
    uint64_t base;
    const uint32_t* words;
    switch (view.kind) {
        case ViewKind::Shader: {
            if (!view.has_desc()) return std::nullopt;
            auto bytes = resource::resource_buffer_bytes(object_of(view.a));
            if (!bytes) return std::nullopt;
            base = uint64_t(uintptr_t(bytes->first));
            words = view.words.data();
            break;
        }
        case ViewKind::Unordered: {
            if (!view.has_desc()) return std::nullopt;
            auto bytes = resource::resource_buffer_bytes(object_of(view.a));
            if (!bytes) return std::nullopt;
            return unordered_range(uint64_t(uintptr_t(bytes->first)), view.words.data());
        }
        case ViewKind::Placed:
            if (view.placed_resource()[0] != 1) return std::nullopt;
            if (view.placed_unordered()) return unordered_range(placed_base(view), view.placed_desc());
            base = placed_base(view);
            words = view.placed_desc();
            break;
        default:
            return std::nullopt;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC desc = srv_desc(words);
    uint64_t element = element_size(desc);
    return std::pair<uint64_t, uint64_t>{base + desc.Buffer.FirstElement * element,
                                         uint64_t(desc.Buffer.NumElements) * element};
}

// The title memory the host slot of buffer view `view` is made on (address,
// bytes): the whole buffer the view is of, which is what `host_make` finds
// the host copy by. `host_buffer_range` is the part of it the view reads.
std::optional<std::pair<uint64_t, uint64_t>> host_buffer_extent(const View& view) {
    switch (view.kind) {
        case ViewKind::Shader:
        case ViewKind::Unordered: {
            if (!view.has_desc()) return std::nullopt;
            auto bytes = resource::resource_buffer_bytes(object_of(view.a));
            if (!bytes) return std::nullopt;
            return std::pair<uint64_t, uint64_t>{uint64_t(uintptr_t(bytes->first)), bytes->second};
        }
        case ViewKind::Placed: {
            if (view.placed_resource()[0] != 1) return std::nullopt;
            // The resource description's width, cut to the buffer it pads
            // (`shadow_view_extent`).
            uint64_t base = placed_base(view);
            const uint32_t* r = view.placed_resource();
            uint64_t width = uint64_t(r[4]) | uint64_t(r[5]) << 32;
            uint64_t read_end;
            if (auto range = host_buffer_range(view))
                read_end = range->first > UINT64_MAX - range->second ? UINT64_MAX : range->first + range->second;
            else
                read_end = base > UINT64_MAX - width ? UINT64_MAX : base + width;
            return std::pair<uint64_t, uint64_t>{base, mirror::shadow_view_extent(base, width, read_end)};
        }
        default:
            return std::nullopt;
    }
}

// What the copy of buffer view `view` is found by: the range the view reads,
// and the memory `[watch_start, watch_end)` whose host copies decide the
// answer: the range the view reads together with the whole buffer it is of.
// While no change of the copies there is told (`stage_changed`), the answer
// stands. None for other views and empty ranges.
std::optional<CopyAsk> host_copy_ask(const View& view) {
    auto range = host_buffer_range(view);
    if (!range || range->second == 0) return std::nullopt;
    CopyAsk ask;
    ask.at = range->first;
    ask.len = range->second;
    ask.extent = host_buffer_extent(view);
    uint64_t end = ask.at > UINT64_MAX - ask.len ? UINT64_MAX : ask.at + ask.len;
    ask.watch_start = ask.at;
    ask.watch_end = end;
    if (ask.extent) {
        auto [base, width] = *ask.extent;
        uint64_t w = std::max<uint64_t>(width, 1);
        ask.watch_start = std::min(base, ask.at);
        ask.watch_end = std::max(base > UINT64_MAX - w ? UINT64_MAX : base + w, end);
    }
    return ask;
}

// The host copy as the slot of `view` shows it, if the view's memory has one:
// the copy `host_make` finds by the whole buffer the view is of
// (`host_buffer_extent`). Looked up by the range the view reads, the copy is
// another one wherever the two lookups differ: for memory outside buffer
// objects, a view of a part of a buffer that crosses a window line (the
// buffer's window is two cells, the part's one), and for buffer objects, a
// part that also lies in a smaller buffer object. The slot then showed a copy
// nothing brought up to date, and what shaders wrote through it was looked
// for in the other copy.
std::optional<CopyBy> host_buffer_copy_by(const View& view) {
    auto ask = host_copy_ask(view);
    if (!ask) return std::nullopt;
    if (ask->extent) {
        auto [base, width] = *ask->extent;
        // (The console is lax: a view may begin past its buffer's end.)
        if (ask->at >= base && ask->at - base < std::max<uint64_t>(width, 1)) {
            if (mirror::ShadowRef shadow = mirror::shadow_find(base, width))
                return CopyBy{std::move(shadow), ask->at, ask->len, base, width};
        }
    }
    mirror::ShadowRef shadow = mirror::shadow_find(ask->at, ask->len);
    if (!shadow) return std::nullopt;
    return CopyBy{std::move(shadow), ask->at, ask->len, ask->at, ask->len};
}

// The bytes the view `resource`, `desc` reads (a placed shader view of a
// buffer), their address and length, if the title describes it as raw or
// structured and its buffer and they lie in the graphics heap fed in the
// card's memory (heapfeed).
//
// Every title buffer that lies in the fed heap answers with the fed heap's
// one copy (the copies' lookup: a buffer of the heap shares it,
// `heapfeed_holding`), made once and kept for the run. The other classes a
// lookup answers first lie in other reservations of the title's (buffer
// objects and taken buffers in the write-combined and coherent heaps, the
// alias pool, the pager's window), and the heap's own title buffer,
// registered over all of it, holds the view's buffer. So the bytes such a
// view reads are that copy's, at their place in it, whatever the title
// registers or releases meanwhile: a list names them by their place in the
// heap view (the translator's BYTES_IN_HEAP, `draw`) with no view
// made and no lookup, and no change can meet them.
//
// Typed views are left to `host_make`: a shader reads them through a typed
// handle. The views the title makes at every draw are the raw ones of a
// table's fill; its address binders' are raw, structured or typed as their
// caller says.
FedBytes host_fed_bytes(const uint32_t* resource, const uint32_t* desc) {
    D3D12_SHADER_RESOURCE_VIEW_DESC host = srv_desc(desc);
    const D3D12_BUFFER_SRV& b = host.Buffer;
    // As `buffer_srv_on` tells the untyped views it makes raw (`raw_window`).
    bool raw = host.Format == DXGI_FORMAT_R32_TYPELESS && (b.Flags & D3D12_BUFFER_SRV_FLAG_RAW) != 0;
    bool structured = host.Format == DXGI_FORMAT_UNKNOWN && b.StructureByteStride > 0;
    FedBytes out;
    if (!raw && !structured) {
        out.why = NotFed::Typed;
        return out;
    }
    uint64_t base = uint64_t(desc[10]) | uint64_t(desc[11]) << 32;
    uint64_t width = uint64_t(resource[4]) | uint64_t(resource[5]) << 32;
    uint64_t element = element_size(host);
    uint64_t past = element != 0 && b.FirstElement > UINT64_MAX / element ? UINT64_MAX : b.FirstElement * element;
    uint64_t read = base > UINT64_MAX - past ? UINT64_MAX : base + past;
    uint64_t bytes = uint64_t(b.NumElements) * element;
    out.why = NotFed::Outside;
    if (bytes > 0 && bytes <= UINT32_MAX && mirror::heapfeed_copy_holding(base, std::max<uint64_t>(width, 1)) &&
        mirror::heapfeed_holds(read, bytes)) {
        out.ok = true;
        out.at = read;
        out.len = uint32_t(bytes);
    }
    return out;
}

// ---- texture views ----

namespace {

// A dword list as the logs print one: "[a, b, c]".
std::string words_text(const uint32_t* words, size_t n) {
    std::string text = "[";
    for (size_t i = 0; i < n; ++i) text += std::format("{}{}", i ? ", " : "", words[i]);
    return text + "]";
}

// An optional description as the logs print one.
std::string desc_text(const View& view) {
    return view.has_desc() ? std::format("Some({})", words_text(view.words.data(), 10)) : std::string("None");
}

// Whether the host supports typed unordered access views in `format`.
bool typed_store(uint32_t format) {
    static std::mutex lock;
    static std::vector<std::pair<uint32_t, bool>> known;
    std::lock_guard g(lock);
    for (auto& [f, ok] : known)
        if (f == format) return ok;
    bool ok = false;
    if (ID3D12Device* device = resource::host_device()) {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support{};
        support.Format = DXGI_FORMAT(format);
        // A plain query into a struct of its size.
        ok = SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof support)) &&
             (support.Support1 & D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW) != 0;
    }
    known.emplace_back(format, ok);
    return ok;
}

// Whether an unordered view in `format` can be made (any other view can): a
// host without typed stores to that format removes the device for one
// (NVIDIA and B5G5R5A1_UNORM: DXGI_ERROR_INVALID_CALL). Such a view is null
// instead: its writes are dropped.
bool stores(uint32_t format, bool unordered) {
    if (!unordered || typed_store(format)) return true;
    VICIOUS_HOST_ONCE("unordered texture view: in a format the host cannot store, its writes are dropped format={}",
                      format);
    return false;
}

// Whether the host can make a shader (or unordered access) view of
// `texture` in `*format` (null or 0: the texture's own). The console allows
// any view; the host refuses (and removes the device for) views without the
// resource's permission, of typed depth, and in another format than a typed
// resource's. A view in a format the texture was made castable to (`casts`,
// formatviews) keeps it. A view of a typed texture in another format of its
// family takes the texture's format. Such a view (sRGB of UNORM, say) reads
// without its conversion; cast with castable formats if colors come out
// wrong (counted by pair in the format views' line).
bool fits(ID3D12Resource* texture, DXGI_FORMAT* format, bool unordered, const std::vector<uint32_t>* casts) {
    // A live resource.
    D3D12_RESOURCE_DESC d = texture->GetDesc();
    bool allowed = unordered ? (d.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) != 0
                             : (d.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) == 0;
    uint32_t own = uint32_t(d.Format);
    bool typed_depth = false;
    for (auto [typed, typeless] : resource::DEPTH_FORMATS) {
        (void)typeless;
        if (typed == own) typed_depth = true;
    }
    if (!allowed || typed_depth) {
        if (unordered) resource::DEPTH_UNORDERED[3].fetch_add(1, std::memory_order_relaxed);
        VICIOUS_HOST_ONCE("texture view: the host does not allow it for its texture, not made unordered={} format={} "
                          "flags={}",
                          unordered, own, int32_t(d.Flags));
        return false;
    }
    // Every family has more than one format, its typeless one first.
    bool typeless = resource::resource_family(own) == own && resource::resource_family(own + 1) == own;
    if (format && unordered) {
        for (auto [s, linear] : resource::SRGB)
            if (s == uint32_t(*format)) {
                *format = DXGI_FORMAT(linear);
                break;
            }
    }
    uint32_t view = format ? uint32_t(*format) : 0;
    if (view == 0) return !typeless && stores(own, unordered);
    if (view != own && casts && std::find(casts->begin(), casts->end(), view) != casts->end())
        return stores(view, unordered);
    // A view of a target whose format the host refuses, in the title's
    // format: in the stand-in the host copy has.
    if (view != own && resource::resource_target_format(view) == own) {
        *format = d.Format;
        return stores(own, unordered);
    }
    if (resource::resource_family(view) != resource::resource_family(own)) {
        resource::formatviews_add(resource::FormatCount::OtherFamily, 1);
        VICIOUS_HOST_ONCE(
            "texture view: its format is of another family than its texture's, not made view={} own={}", view, own);
        return false;
    }
    if (format && !typeless) {
#ifdef VICIOUS_DIAGNOSTICS
        if (view != own) resource::formatviews_same_family(own, view);
#endif
        *format = d.Format;
        return stores(own, unordered);
    }
    return stores(view, unordered);
}

// The title's unordered access view of a depth texture, as a view of the
// texture's colour twin `twin` (resource Twin): the same mip and slices, in
// the colour format of the twin's family for a depth or typeless format
// (R16_UNORM for 16-bit depth, R32_FLOAT for 32-bit; the bits are the same).
// Without a description: mip 0 of every slice. The twin of a stencil plane
// (R8) stands for the views of that plane only, which become R8_UINT views
// of its one plane; none for a view of the depth plane, which the twin does
// not stand for. The depth plane has a twin of its own, viewed as a depth
// texture's without stencil: a view in the format of the depth plane of a
// depth-stencil format (21, 46) takes the twin's colour format too.
std::optional<D3D12_UNORDERED_ACCESS_VIEW_DESC> twin_uav(ID3D12Resource* twin,
                                                         const D3D12_UNORDERED_ACCESS_VIEW_DESC* given) {
    // A live resource.
    D3D12_RESOURCE_DESC d = twin->GetDesc();
    D3D12_UNORDERED_ACCESS_VIEW_DESC desc{};
    if (given) {
        desc = *given;
    } else {
        desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        if (d.DepthOrArraySize > 1) {
            desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
            desc.Texture2DArray = D3D12_TEX2D_ARRAY_UAV{};
            desc.Texture2DArray.ArraySize = d.DepthOrArraySize;
        }
    }
    // A stencil plane's twin (R8 typeless, 60): the title's view is of the
    // stencil plane if it names plane 1 or a stencil view format (22, 47).
    if (d.Format == DXGI_FORMAT(60)) {
        uint32_t plane = 0;
        if (desc.ViewDimension == D3D12_UAV_DIMENSION_TEXTURE2D)
            plane = std::exchange(desc.Texture2D.PlaneSlice, 0u);
        else if (desc.ViewDimension == D3D12_UAV_DIMENSION_TEXTURE2DARRAY)
            plane = std::exchange(desc.Texture2DArray.PlaneSlice, 0u);
        int32_t f = int32_t(desc.Format);
        if (plane != 1 && f != 22 && f != 47) return std::nullopt;
        desc.Format = DXGI_FORMAT(62);
        return desc;
    }
    // None, typeless and depth formats (R16: 0, 53, 55; R32: 0, 39, 40), and
    // those of a depth-stencil format's depth plane (19 to 21, 44 to 46), for
    // the twin of such a plane.
    int32_t f = int32_t(desc.Format), own = int32_t(d.Format);
    bool plane_depth = (f >= 19 && f <= 21) || (f >= 44 && f <= 46);
    if (own == 53 && (f == 0 || f == 53 || f == 55 || plane_depth))
        desc.Format = DXGI_FORMAT(56);
    else if (own == 39 && (f == 0 || f == 39 || f == 40 || plane_depth))
        desc.Format = DXGI_FORMAT(41);
    return desc;
}

// The bytes of the host's constant buffer view for a title's of `size`:
// whole 256s, and at most the 64 KiB a shader can index. The host removes
// the device for a larger view, and the title's heap holds such sizes in
// slots it does not use.
uint32_t constant_bytes(uint32_t size) {
    constexpr uint32_t LARGEST = 64u << 10;
    uint32_t s = std::min(size, LARGEST);
    return (s + 255) / 256 * 256;
}

// A placed texture view's view of the resource at its memory: of the
// texture made for that memory (on first use), or of the texture the host
// writes there in another format the pair table casts (formatviews).
// `making`: for the making of a slot, counted.
std::optional<View> placed_texture_with(const View& view, bool making) {
    constexpr uint32_t BUFFER = 1;
    if (view.kind != ViewKind::Placed || view.placed_unordered()) return std::nullopt;
    const uint32_t* resource = view.placed_resource();
    const uint32_t* desc = view.placed_desc();
    // The registry's views lie where no texture the host writes does
    // (`texevents_takes`): none of them is a cast view.
    if (resource[0] == BUFFER || resource::texevents_takes(view_words_of(view))) return std::nullopt;
    uint64_t address = uint64_t(desc[10]) | uint64_t(desc[11]) << 32;
    // The view's format, or the description's if it names none.
    uint32_t format = desc[0] != 0 ? desc[0] : resource[8];
    if (auto cast = resource::resource_cast_at(address, resource, format)) {
        if (cast->ok) {
            if (making) {
                resource::formatviews_add(resource::FormatCount::Views, 1);
                if (cast->host) cast->host->note_cast_view();
            }
            return View::shader(size_t(uintptr_t(cast->written)), desc);
        }
        if (making)
            resource::formatviews_add(cast->left == resource::Left::Shape ? resource::FormatCount::LeftShape
                                                                           : resource::FormatCount::LeftNotCastable,
                                      1);
    }
    const Object* texture = resource::resource_texture_at(address, resource);
    if (!texture) return std::nullopt;
    return View::shader(size_t(uintptr_t(texture)), desc);
}

// ---- the grey stand-in (`VICIOUS_GREY_STANDIN`) ----

// `VICIOUS_GREY_STANDIN` (on; `=0` as before): a slot written with a texture
// view (1D, 2D, 3D, cube, their arrays) of a texture object that waits for its host copy reads a 1x1 grey
// texture until the copy is made, instead of the null view's black: a
// texture streamed in later fades from grey, not from black.
bool grey_standin_on() {
    static const bool on = [] {
        std::string v = env("VICIOUS_GREY_STANDIN");
        size_t a = v.find_first_not_of(" \t\r\n");
        size_t b = v.find_last_not_of(" \t\r\n");
        std::string trimmed = a == std::string::npos ? std::string() : v.substr(a, b - a + 1);
        bool yes = trimmed != "0";
        logf(Level::Info, TARGET,
             "views: a 2D texture view waiting for its host copy reads a grey texel until it is made "
             "(VICIOUS_GREY_STANDIN) on={}",
             yes);
        return yes;
    }();
    return on;
}

// `VICIOUS_STANDIN_OPAQUE` (on; `=0` half see-through as before): the grey
// texel's alpha is whole, so a cut-out (hair, leaves, fences) waiting for its
// texture is drawn solid, not half there.
bool standin_opaque_on() {
    static const bool on = [] {
        const bool yes = env("VICIOUS_STANDIN_OPAQUE") != "0";
        logf(Level::Info, TARGET, "views: the grey stand-in's alpha is whole (VICIOUS_STANDIN_OPAQUE) on={}", yes);
        return yes;
    }();
    return on;
}

// A grey texture of the shape `dimension` (D3D12_RESOURCE_DIMENSION: 1D, 2D
// with six slices for 2D, array and cube views, 3D), one texel a slice, made
// once (none if the host would not make it: the slots read the null view
// then). In CPU-visible memory and written there, it rests in the common
// state, which a shader read promotes from and every submission's end
// returns it to: no list states it.
ID3D12Resource* grey_texture(D3D12_RESOURCE_DIMENSION dimension) {
    auto make = [](D3D12_RESOURCE_DIMENSION dim) -> ID3D12Resource* {
        ID3D12Device* device = resource::host_device();
        if (!device) return nullptr;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_CUSTOM;
        heap.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK;
        heap.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
        D3D12_RESOURCE_DESC d{};
        d.Dimension = dim;
        d.Width = 1;
        d.Height = 1;
        d.DepthOrArraySize = dim == D3D12_RESOURCE_DIMENSION_TEXTURE2D ? 6 : 1;
        d.MipLevels = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        Com<ID3D12Resource> made;
        HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON,
                                                     nullptr, IID_PPV_ARGS(made.put()));
        const uint32_t texel = standin_opaque_on() ? 0xFF808080u : 0x80808080u;
        for (UINT slice = 0; SUCCEEDED(hr) && slice < d.DepthOrArraySize; ++slice) {
            hr = made->Map(slice, nullptr, nullptr);
            if (SUCCEEDED(hr)) {
                hr = made->WriteToSubresource(slice, nullptr, &texel, 4, 4);
                made->Unmap(slice, nullptr);
            }
        }
        if (FAILED(hr)) {
            logf(Level::Warn, TARGET,
                 "views: a grey stand-in texture was not made, waiting views read null dimension={} error={}",
                 uint32_t(dim), resource::resource_error_text(hr));
            return nullptr;
        }
        resource::name_host(made.get(), [] { return std::string("grey stand-in for textures not made yet"); });
        // Kept for the run.
        return made.detach();
    };
    switch (dimension) {
        case D3D12_RESOURCE_DIMENSION_TEXTURE1D: {
            static ID3D12Resource* one = make(D3D12_RESOURCE_DIMENSION_TEXTURE1D);
            return one;
        }
        case D3D12_RESOURCE_DIMENSION_TEXTURE3D: {
            static ID3D12Resource* three = make(D3D12_RESOURCE_DIMENSION_TEXTURE3D);
            return three;
        }
        default: {
            static ID3D12Resource* two = make(D3D12_RESOURCE_DIMENSION_TEXTURE2D);
            return two;
        }
    }
}

// ---- null views ----

// A null texture UAV of the title's view dimension (1D, 1D or 2D arrays,
// 3D), 2D if it names none: a 2D null view where the shader writes a 3D
// texture is a mismatch GPU-based validation reports (the world's wind
// field, CS_CopyWindFieldBeforeUpdateWithSmooth).
D3D12_UNORDERED_ACCESS_VIEW_DESC null_uav_desc(std::optional<uint32_t> dimension) {
    D3D12_UNORDERED_ACCESS_VIEW_DESC desc{};
    desc.Format = DXGI_FORMAT_R32_UINT;
    desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    switch (dimension ? D3D12_UAV_DIMENSION(*dimension) : D3D12_UAV_DIMENSION_UNKNOWN) {
        case D3D12_UAV_DIMENSION_TEXTURE1D:
            desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE1D;
            break;
        case D3D12_UAV_DIMENSION_TEXTURE1DARRAY:
            desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE1DARRAY;
            desc.Texture1DArray = D3D12_TEX1D_ARRAY_UAV{};
            desc.Texture1DArray.ArraySize = 1;
            break;
        case D3D12_UAV_DIMENSION_TEXTURE2DARRAY:
            desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
            desc.Texture2DArray = D3D12_TEX2D_ARRAY_UAV{};
            desc.Texture2DArray.ArraySize = 1;
            break;
        case D3D12_UAV_DIMENSION_TEXTURE3D:
            desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE3D;
            desc.Texture3D = D3D12_TEX3D_UAV{};
            desc.Texture3D.WSize = UINT32_MAX;
            break;
        default:
            break;
    }
    return desc;
}

// A texture view that reads zeros with the dimension (and mip and array
// counts) of the title's description `words`; 2D if it names none.
void null_like(const uint32_t* words, D3D12_CPU_DESCRIPTOR_HANDLE at) {
    if (words[1] < 2 || words[1] > 10) return host_null_view(at);
    ID3D12Device* device = resource::host_device();
    if (!device) return;
    // One mip, one slice or cube, plane 0: fields a null view still checks.
    uint32_t w[10] = {};
    w[1] = words[1];
    switch (words[1]) {
        case 6:
            break;
        case 7:
            w[5] = 1;
            break;
        case 3:
        case 5:
        case 10:
            w[5] = 1;
            w[7] = 1;
            break;
        default:
            w[5] = 1;
            break;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC desc = srv_desc(w);
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    // A slot of our heap; a null resource is allowed with a desc.
    device->CreateShaderResourceView(nullptr, &desc, at);
    shows_wrote(at, nullptr, "null");
}

}  // namespace

std::array<uint32_t, 10> host_view_words(const void* desc, size_t bytes) {
    std::array<uint32_t, 10> words{};
    std::memcpy(words.data(), desc, std::min<size_t>(bytes, 40));
    return words;
}

// Whether the mips and slices a view names are ones `texture` has. `words`
// is the view's description in the host's layout, `at` the dword its union
// starts on (4 for a shader view, 2 for an unordered access view),
// `unordered` which of the two it is. The console takes a view of a mip its
// texture does not have; the host makes a view of memory that is not the
// texture's, and a shader that reads or writes through it stops the card
// (under vkd3d-proton an MMU fault and a submission that never ends;
// breadcrumbs named a dispatch of CS_MinMaxDilate5x5 with seven unordered
// access views of two 128x512 textures).
bool host_in_texture(ID3D12Resource* texture, const uint32_t* words, size_t at, bool unordered) {
    // A live resource.
    D3D12_RESOURCE_DESC d = texture->GetDesc();
    uint32_t mips = std::max<uint32_t>(d.MipLevels, 1);
    uint32_t depth = std::max<uint32_t>(d.DepthOrArraySize, 1);
    auto within = [](uint32_t first, uint32_t count, uint32_t of) {
        return first < of && (count == UINT32_MAX || (count > 0 && count <= of - first));
    };
    uint32_t dimension = words[1];
    bool ok = true;
    if (unordered) {
        uint32_t mip = words[at];
        switch (dimension) {
            // Texture1D, Texture2D.
            case 2:
            case 4:
                ok = mip < mips;
                break;
            // Their arrays.
            case 3:
            case 5:
                ok = mip < mips && within(words[at + 1], words[at + 2], depth);
                break;
            // Texture3D: slices of the mip.
            case 8:
                ok = mip < mips && within(words[at + 1], words[at + 2], std::max<uint32_t>(depth >> std::min(mip, 31u), 1));
                break;
            default:
                break;
        }
    } else {
        switch (dimension) {
            // Texture1D, Texture2D, Texture3D, a cube.
            case 2:
            case 4:
            case 8:
            case 9:
                ok = within(words[at], words[at + 1], mips);
                break;
            // Texture1D and Texture2D arrays.
            case 3:
            case 5:
                ok = within(words[at], words[at + 1], mips) && within(words[at + 2], words[at + 3], depth);
                break;
            default:
                break;
        }
    }
    if (!ok) {
        static std::atomic<uint32_t> logged{0};
        if (logged.fetch_add(1, std::memory_order_relaxed) < 64)
            logf(Level::Warn, TARGET,
                 "texture view: of a mip or slice its host texture does not have, left null unordered={} view={} "
                 "width={} height={} depth_or_array={} mips={} format={}",
                 unordered, words_text(words, 10), d.Width, d.Height, d.DepthOrArraySize, d.MipLevels,
                 int32_t(d.Format));
    }
    return ok;
}

// The resource `host_make` would make `view` on, fetched by the same calls in
// the same order (each makes it on first use), with no descriptor written and
// nothing counted. With its identity as `host_make` notes it
// (`viewhold_fetched`). The grid buffer of a typed view off its copy's
// elements (`Shadow::on_element`, made once per grid line) is left to the
// lock.
std::optional<HostFetched> host_fetch_resource(const View& view) {
    auto buffer = [](uint64_t address, uint64_t len) -> std::optional<HostFetched> {
        mirror::ShadowRef shadow = mirror::shadow_find(address, len);
        if (!shadow) return std::nullopt;
        HostFetched f;
        f.id = size_t(uintptr_t(shadow.get()));
        f.shadow = std::move(shadow);
        return f;
    };
    switch (view.kind) {
        case ViewKind::Constant:
            return buffer(view.a, view.constant_size());
        case ViewKind::Shader: {
            const Object* r = object_of(view.a);
            if (resource::HostRef copy = resource::resource_host_copy(r)) {
                HostFetched f;
                f.id = size_t(uintptr_t(copy.get()));
                f.copy = std::move(copy);
                return f;
            }
            auto bytes = resource::resource_buffer_bytes(r);
            if (bytes && view.has_desc()) return buffer(uint64_t(uintptr_t(bytes->first)), bytes->second);
            return std::nullopt;
        }
        case ViewKind::Unordered: {
            const Object* r = object_of(view.a);
            ID3D12Resource* const* slot = resource::resource_host_resource(r);
            if (!slot || !*slot) {
                auto bytes = resource::resource_buffer_bytes(r);
                if (bytes && view.has_desc()) return buffer(uint64_t(uintptr_t(bytes->first)), bytes->second);
                return std::nullopt;
            }
            HostFetched f;
            f.id = size_t(uintptr_t(*slot));
            f.texture = Com<ID3D12Resource>::share(*slot);
            // (Their twins, made on first use too.)
            (void)resource::resource_twin_resource(r);
            (void)resource::resource_twin_plane_resource(r);
            return f;
        }
        case ViewKind::Placed: {
            if (auto placed = placed_texture_with(view, false)) return host_fetch_resource(*placed);
            // (A placed texture not mirrored: `host_make` makes none either.)
            if (view.placed_resource()[0] != 1) return std::nullopt;
            auto extent = host_buffer_extent(view);
            if (!extent) return std::nullopt;
            return buffer(extent->first, extent->second);
        }
        default:
            return std::nullopt;
    }
}

// `VICIOUS_BUFFER_AHEAD`: the title buffer range `host_make` fetches the copy
// of for a buffer view (the same asks: a constant view's, a buffer object's
// bytes, a placed buffer view's extent).
std::optional<std::pair<uint64_t, uint64_t>> host_ahead_range(const View& view) {
    switch (view.kind) {
        case ViewKind::Constant:
            return std::pair<uint64_t, uint64_t>{view.a, view.constant_size()};
        case ViewKind::Shader:
        case ViewKind::Unordered: {
            if (!view.has_desc()) return std::nullopt;
            const Object* r = object_of(view.a);
            ID3D12Resource* const* slot = resource::resource_host_resource(r);
            if (slot && *slot) return std::nullopt;
            auto bytes = resource::resource_buffer_bytes(r);
            if (!bytes) return std::nullopt;
            return std::pair<uint64_t, uint64_t>{uint64_t(uintptr_t(bytes->first)), bytes->second};
        }
        case ViewKind::Placed:
            if (view.placed_resource()[0] != 1) return std::nullopt;
            return host_buffer_extent(view);
        default:
            return std::nullopt;
    }
}

// Makes the host descriptor for `view` at `at`: the host resource it views,
// and for a raw buffer view the bytes by which it begins before the title's
// view (`raw_window`; 0 for any other view), which the slot's entry in its
// heap's table of shifts must say (`HostHeap::set_shift`); or none if it
// cannot.
std::optional<HostMade> host_make(const View& view, D3D12_CPU_DESCRIPTOR_HANDLE at) {
    using resource::ViewHoldPart;
    using resource::viewhold_fetched;
    using resource::viewhold_mark;
    // (`VICIOUS_VIEW_HOLD` / `VICIOUS_VIEW_OUTSIDE_LOCK`: what came before is
    // the view's other work; off, each a cached load.)
    viewhold_mark(ViewHoldPart::View);
    ID3D12Device* device = resource::host_device();
    if (!device) return std::nullopt;
    switch (view.kind) {
        case ViewKind::Constant: {
            uint64_t address = view.a;
            uint32_t size = view.constant_size();
            mirror::ShadowRef shadow = fetch_copy(address, size);
            if (!shadow) return std::nullopt;
            viewhold_mark(ViewHoldPart::Fetch);
            viewhold_fetched(size_t(uintptr_t(shadow.get())));
            uint64_t gpu = shadow->gpu(address);
            if (gpu % 256 != 0) {
                VICIOUS_HOST_ONCE("constant view: not on 256 bytes on the host, not made address={:#x}", address);
                return std::nullopt;
            }
            D3D12_CONSTANT_BUFFER_VIEW_DESC desc{gpu, constant_bytes(size)};
            // A slot of our heap; the range lies in the host copy.
            device->CreateConstantBufferView(&desc, at);
            viewhold_mark(ViewHoldPart::Device);
            note_view(resource::VIEWHOLD_VK_CBV, resource::VIEWHOLD_SRC_BUFFER_COPY, 0, nullptr, size);
            shows_wrote(at, shadow->buffer.get(), "as a constant view");
            return HostMade{Com<ID3D12Resource>::share(shadow->buffer.get()), 0};
        }
        case ViewKind::Shader: {
            const Object* r = object_of(view.a);
            resource::HostRef copy = resource::resource_host_copy(r);
            viewhold_mark(ViewHoldPart::Fetch);
            if (copy) {
                viewhold_fetched(size_t(uintptr_t(copy.get())));
                ID3D12Resource* texture = copy->texture.get();
#ifdef VICIOUS_DIAGNOSTICS
                // The title's views of textures with a stencil plane, as it
                // describes them (format, dimension, component mapping, a pad,
                // then first level, levels, plane): each distinct one once.
                // They say how its shaders read the stencil plane (the
                // lighting takes each pixel's material class and its "inside
                // a room" bit from it).
                {
                    int32_t own = int32_t(texture->GetDesc().Format);
                    if ((own >= 19 && own <= 22) || (own >= 44 && own <= 47)) {
                        static std::mutex lock;
                        static std::vector<std::pair<int32_t, std::optional<std::array<uint32_t, 10>>>> seen;
                        std::optional<std::array<uint32_t, 10>> d;
                        if (view.has_desc()) d = host_view_words(view.words.data(), 40);
                        std::lock_guard g(lock);
                        if (seen.size() < 64 && std::find(seen.begin(), seen.end(), std::pair{own, d}) == seen.end()) {
                            seen.emplace_back(own, d);
                            logf(Level::Debug, TARGET,
                                 "shader view: of a depth-stencil texture resource={:#x} texture_format={} view={}",
                                 uintptr_t(r), own, desc_text(view));
                        }
                    }
                }
#endif
                std::optional<D3D12_SHADER_RESOURCE_VIEW_DESC> desc;
                if (view.has_desc()) desc = srv_desc(view.words.data());
                if (!fits(texture, desc ? &desc->Format : nullptr, false, &copy->casts)) return std::nullopt;
                if (desc && !host_in_texture(texture, host_view_words(&*desc, sizeof *desc).data(), 4, false))
                    return std::nullopt;
                viewhold_mark(ViewHoldPart::View);
                // A live texture and a slot of our heap.
                device->CreateShaderResourceView(texture, desc ? &*desc : nullptr, at);
                viewhold_mark(ViewHoldPart::Device);
                note_view(resource::VIEWHOLD_VK_SRV_TEXTURE, resource::VIEWHOLD_SRC_TEXTURE_COPY,
                          desc ? int32_t(desc->Format) : 0, texture, 0);
                shows_wrote(at, texture, "as a shader view of an object");
                return HostMade{Com<ID3D12Resource>::share(texture), 0};
            }
            auto bytes = resource::resource_buffer_bytes(r);
            if (bytes && view.has_desc())
                return buffer_srv(uint64_t(uintptr_t(bytes->first)), bytes->second, srv_desc(view.words.data()), at);
            return std::nullopt;
        }
        case ViewKind::Unordered: {
            const Object* r = object_of(view.a);
            ID3D12Resource* const* slot = resource::resource_host_resource(r);
            ID3D12Resource* texture = slot ? *slot : nullptr;
            viewhold_mark(ViewHoldPart::Fetch);
            if (!texture) {
                auto bytes = resource::resource_buffer_bytes(r);
                if (bytes && view.has_desc())
                    return buffer_uav(uint64_t(uintptr_t(bytes->first)), bytes->second, uav_desc(view.words.data()),
                                      at);
                return std::nullopt;
            }
            viewhold_fetched(size_t(uintptr_t(texture)));
            // The first such views of depth textures are logged as the title
            // describes them (format, dimension, then mip, slices and plane):
            // they say which planes shaders write, and as what.
            if (resource::resource_depth_and_unordered(r)) {
                static std::atomic<uint32_t> logged{0};
                if (logged.fetch_add(1, std::memory_order_relaxed) < 512)
                    logf(Level::Debug, TARGET, "unordered texture view: of a depth texture resource={:#x} view={}",
                         uintptr_t(r), desc_text(view));
            }
            std::optional<D3D12_UNORDERED_ACCESS_VIEW_DESC> desc;
            if (view.has_desc()) desc = uav_desc(view.words.data());
            // A depth texture's unordered access is its colour twin's: the
            // host gives a depth texture none.
            ID3D12Resource* twin = nullptr;
            std::optional<D3D12_UNORDERED_ACCESS_VIEW_DESC> twin_desc;
            if (ID3D12Resource* const* t = resource::resource_twin_resource(r); t && *t) {
                if ((twin_desc = twin_uav(*t, desc ? &*desc : nullptr))) twin = *t;
            }
            // A view of the depth plane of a texture with a stencil plane: of
            // that plane's own twin.
            if (!twin) {
                if (ID3D12Resource* const* t = resource::resource_twin_plane_resource(r); t && *t) {
                    if ((twin_desc = twin_uav(*t, desc ? &*desc : nullptr))) twin = *t;
                }
            }
            uint8_t source = twin ? resource::VIEWHOLD_SRC_TWIN : resource::VIEWHOLD_SRC_HOST_RESOURCE;
            if (twin) {
                desc = twin_desc;
                texture = twin;
            }
            viewhold_mark(ViewHoldPart::Fetch);
            if (!fits(texture, desc ? &desc->Format : nullptr, true, nullptr)) return std::nullopt;
            if (desc && !host_in_texture(texture, host_view_words(&*desc, sizeof *desc).data(), 2, true))
                return std::nullopt;
            viewhold_mark(ViewHoldPart::View);
            // A live texture and a slot of our heap.
            device->CreateUnorderedAccessView(texture, nullptr, desc ? &*desc : nullptr, at);
            viewhold_mark(ViewHoldPart::Device);
            note_view(resource::VIEWHOLD_VK_UAV_TEXTURE, source, desc ? int32_t(desc->Format) : 0, texture, 0);
            shows_wrote(at, texture, "as an unordered view of an object");
            return HostMade{Com<ID3D12Resource>::share(texture), 0};
        }
        case ViewKind::Sampler: {
            D3D12_SAMPLER_DESC desc;
            static_assert(sizeof desc == 13 * 4);
            // 13 words in the host's layout.
            std::memcpy(&desc, view.words.data(), sizeof desc);
            desc = with_anisotropy(desc);
            // A slot of our sampler heap.
            device->CreateSampler(&desc, at);
            viewhold_mark(ViewHoldPart::Device);
            note_view(resource::VIEWHOLD_VK_SAMPLER, 0, 0, nullptr, 0);
            return HostMade{};
        }
        case ViewKind::ConsoleSampler: {
            vicious_gpu_sampler_desc made{};
            vicious_gpu_sampler_console(view.words.data(), &made);
            D3D12_SAMPLER_DESC desc;
            static_assert(sizeof desc == sizeof made);
            std::memcpy(&desc, &made, sizeof desc);
            desc = with_anisotropy(desc);
            // A slot of our sampler heap.
            device->CreateSampler(&desc, at);
            viewhold_mark(ViewHoldPart::Device);
            note_view(resource::VIEWHOLD_VK_SAMPLER, 0, 0, nullptr, 0);
            return HostMade{};
        }
        case ViewKind::Placed: {
            constexpr uint32_t BUFFER = 1;
            const uint32_t* resource = view.placed_resource();
            if (resource::texevents_takes(view_words_of(view))) {
                auto made = host_make_event_found(at, resource::texevents_lookup(view_words_of(view)));
                if (!made) return std::nullopt;
                return HostMade{std::move(made->resource), 0};
            }
            auto placed = placed_texture_with(view, true);
            // (The texture made for the placed memory, or a cast: its fetch.)
            viewhold_mark(ViewHoldPart::Fetch);
            if (placed) {
                auto made = host_make(*placed, at);
                // (The view `host_make` noted, its source the placed memory's
                // texture.)
                if (made && resource::viewhold_wants_view()) resource::viewhold_view_source(resource::VIEWHOLD_SRC_PLACED);
#ifdef VICIOUS_DIAGNOSTICS
                if (!made && placed->kind == ViewKind::Shader) {
                    ID3D12Resource* const* slot = resource::resource_host_resource(object_of(placed->a));
                    resource::nullviews_made(!slot || !*slot ? resource::NULLVIEWS_OLD_NO_HOST
                                                             : resource::NULLVIEWS_OLD_REFUSED);
                }
#endif
                return made;
            }
#ifdef VICIOUS_DIAGNOSTICS
            if (!view.placed_unordered() && resource[0] != BUFFER)
                resource::nullviews_made(resource::NULLVIEWS_OLD_NO_RESOURCE);
#endif
            if (resource[0] != BUFFER) {
                // Unordered access to a texture the title placed itself is not
                // mirrored; give it a resource as shader views of such
                // textures get when a dispatch writes one.
                VICIOUS_HOST_ONCE(
                    "unordered texture view: of a texture the title placed, not mirrored, not made dimension={}",
                    resource[0]);
                return std::nullopt;
            }
            // The resource description's width, after the alignment, cut to
            // the buffer it pads (`host_buffer_extent`).
            auto extent = host_buffer_extent(view);
            if (!extent) return std::nullopt;
            if (view.placed_unordered())
                return buffer_uav(extent->first, extent->second, uav_desc(view.placed_desc()), at);
            return buffer_srv(extent->first, extent->second, srv_desc(view.placed_desc()), at);
        }
        default:
            return std::nullopt;
    }
}

// The host view of a placed texture of the texture events, of what the
// registry had for the view when it was read (`texevents_lookup`; a title
// slot's making: what `texevents_hold` judged): of its entry's texture, with
// the view's levels moved to those it holds. None (a null view): no entry of
// the view's description at its address, or a view the host refuses.
std::optional<HostMade> host_make_event_found(D3D12_CPU_DESCRIPTOR_HANDLE at, resource::TexFound found) {
    ID3D12Device* device = resource::host_device();
    if (!device) return std::nullopt;
    if (found.miss >= 0 || !found.hosted) {
#ifdef VICIOUS_DIAGNOSTICS
        uint8_t why = resource::NULLVIEWS_NO_ENTRY;
        switch (found.miss) {
            case resource::TEX_MISS_OTHER:
                why = resource::NULLVIEWS_OTHER_DESC;
                break;
            case resource::TEX_MISS_NO_MEMORY:
                why = resource::NULLVIEWS_NO_MEMORY;
                break;
            case resource::TEX_MISS_CREATION:
                why = resource::NULLVIEWS_CREATION;
                break;
            default:
                break;
        }
        resource::nullviews_made(why);
#endif
        return std::nullopt;
    }
    resource::TexHosted& hosted = *found.hosted;
    // (Made here if neither the texture thread nor a drain needed it yet;
    // none: the host had no memory for it.) `VICIOUS_VIEW_HOLD` /
    // `VICIOUS_TEX_BEFORE_LOCK`: under a view lock, an ask that makes (or
    // waits for) the texture is timed; a texture made ahead of the lock is
    // noted used. Off: one call.
    resource::viewhold_mark(resource::ViewHoldPart::View);
    ID3D12Resource* texture;
    if (resource::viewhold_time_make(hosted.not_made_yet())) {
        auto began = std::chrono::steady_clock::now();
        auto [made, here] = hosted.texture_noting(resource::TexMaker::Slot);
        uint64_t ns = uint64_t(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - began).count());
        resource::viewhold_under_make(ns, here, hosted.desc, hosted.bytes());
        texture = made;
    } else {
        texture = hosted.texture(resource::TexMaker::Slot);
    }
    resource::viewhold_mark(resource::ViewHoldPart::Texture);
    if (resource::viewhold_before_lock()) resource::viewhold_used(size_t(uintptr_t(found.hosted.get())));
    if (!texture) {
#ifdef VICIOUS_DIAGNOSTICS
        resource::nullviews_made(resource::NULLVIEWS_REFUSED);
#endif
        return std::nullopt;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC desc = srv_desc(found.words.data());
    if (!fits(texture, &desc.Format, false, nullptr) ||
        !host_in_texture(texture, host_view_words(&desc, sizeof desc).data(), 4, false)) {
#ifdef VICIOUS_DIAGNOSTICS
        resource::nullviews_made(resource::NULLVIEWS_REFUSED);
#endif
        return std::nullopt;
    }
#ifdef VICIOUS_DIAGNOSTICS
    resource::nullviews_made(hosted.ready() ? 0 : resource::NULLVIEWS_NOT_FILLED);
#endif
    // A live texture and a slot of our heap.
    device->CreateShaderResourceView(texture, &desc, at);
    shows_wrote(at, texture, "as a view of a placed texture");
    return HostMade{Com<ID3D12Resource>::share(texture), 0};
}

namespace {

// Whether a grey texel stands in well for a view of `format`: colours (unsigned
// normalised, sRGB, the block formats, the floats a picture is kept in). Not
// integers, depth, signed normalised values or one- and two-channel floats
// (data: heights, distances, motion), which keep the null view.
bool grey_fits(uint32_t format) {
    switch (DXGI_FORMAT(format)) {
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_UNORM:
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_R11G11B10_FLOAT:
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_R16G16_UNORM:
        case DXGI_FORMAT_R8G8_UNORM:
        case DXGI_FORMAT_R16_UNORM:
        case DXGI_FORMAT_R8_UNORM:
        case DXGI_FORMAT_A8_UNORM:
        case DXGI_FORMAT_R9G9B9E5_SHAREDEXP:
        case DXGI_FORMAT_BC1_UNORM:
        case DXGI_FORMAT_BC1_UNORM_SRGB:
        case DXGI_FORMAT_BC2_UNORM:
        case DXGI_FORMAT_BC2_UNORM_SRGB:
        case DXGI_FORMAT_BC3_UNORM:
        case DXGI_FORMAT_BC3_UNORM_SRGB:
        case DXGI_FORMAT_BC4_UNORM:
        case DXGI_FORMAT_BC5_UNORM:
        case DXGI_FORMAT_B5G6R5_UNORM:
        case DXGI_FORMAT_B5G5R5A1_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8X8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        case DXGI_FORMAT_BC6H_UF16:
        case DXGI_FORMAT_BC6H_SF16:
        case DXGI_FORMAT_BC7_UNORM:
        case DXGI_FORMAT_BC7_UNORM_SRGB:
        case DXGI_FORMAT_B4G4R4A4_UNORM:
            return true;
        default:
            return false;
    }
}

}  // namespace

bool host_grey_standin(const View& view, size_t texture, D3D12_CPU_DESCRIPTOR_HANDLE at) {
    // Render targets and depth (their flags 1, 2) are made with their copy.
    constexpr uint32_t TARGET_OR_DEPTH = 0x3;
    if (view.kind != ViewKind::Shader) return false;
    if (!resource::resource_is_resource(reinterpret_cast<const void*>(texture))) return false;
    const resource::ResourceDesc& d = resource::resource_of(reinterpret_cast<const void*>(texture)).desc;
    if ((d.flags & TARGET_OR_DEPTH) != 0) return false;
    // Hydrogen phase 8.7i: every texture shape, colour formats only. A view
    // without a description reads its texture whole: 2D textures only, as
    // before.
    const D3D12_RESOURCE_DIMENSION shape = D3D12_RESOURCE_DIMENSION(d.dimension);
    D3D12_SRV_DIMENSION kind = D3D12_SRV_DIMENSION_TEXTURE2D;
    if (view.has_desc()) {
        kind = D3D12_SRV_DIMENSION(view.words[1]);
        if (!grey_fits(view.words[0])) return false;
    } else if (shape != D3D12_RESOURCE_DIMENSION_TEXTURE2D) {
        return false;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.ViewDimension = kind;
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    D3D12_RESOURCE_DIMENSION wants = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    switch (kind) {
        case D3D12_SRV_DIMENSION_TEXTURE1D:
            wants = D3D12_RESOURCE_DIMENSION_TEXTURE1D;
            desc.Texture1D.MipLevels = 1;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE1DARRAY:
            wants = D3D12_RESOURCE_DIMENSION_TEXTURE1D;
            desc.Texture1DArray.MipLevels = 1;
            desc.Texture1DArray.ArraySize = 1;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE2D:
            desc.Texture2D.MipLevels = 1;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE2DARRAY:
            desc.Texture2DArray.MipLevels = 1;
            desc.Texture2DArray.ArraySize = 1;
            break;
        case D3D12_SRV_DIMENSION_TEXTURECUBE:
            desc.TextureCube.MipLevels = 1;
            break;
        case D3D12_SRV_DIMENSION_TEXTURECUBEARRAY:
            desc.TextureCubeArray.MipLevels = 1;
            desc.TextureCubeArray.NumCubes = 1;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE3D:
            wants = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
            desc.Texture3D.MipLevels = 1;
            break;
        default:
            // Buffers, multisampled and ray-tracing views keep the null view.
            return false;
    }
    if (!grey_standin_on()) return false;
    ID3D12Resource* grey = grey_texture(wants);
    ID3D12Device* device = resource::host_device();
    if (!grey || !device) return false;
    // A live texture of the run and a slot of our heap.
    device->CreateShaderResourceView(grey, &desc, at);
    shows_wrote(at, grey, "as the grey stand-in of a texture not made yet");
    return true;
}

std::optional<View> host_placed_texture(const View& view) { return placed_texture_with(view, false); }

TextureSide TextureSide::of(const View& view, bool placed) {
    TextureSide side;
    switch (view.kind) {
        case ViewKind::Shader: {
            const Object* r = object_of(view.a);
            side.cast = placed && !resource::resource_made_for_views(r);
            if (auto made = resource::resource_host_side(r)) side.copy = std::move(made->host);
            if (const Object* source = resource::resource_alias_of(r)) side.alias = size_t(uintptr_t(source));
            break;
        }
        case ViewKind::Unordered:
            if (auto made = resource::resource_host_side(object_of(view.a))) {
                side.copy = std::move(made->host);
                side.twin = std::move(made->twin);
            }
            break;
        default:
            break;
    }
    return side;
}

TextureUse::TextureUse(TextureUse&& o) noexcept
    : placed(std::move(o.placed)), side(std::move(o.side)), copy_arc(std::exchange(o.copy_arc, nullptr)),
      twin_arc(std::exchange(o.twin_arc, nullptr)) {}

TextureUse& TextureUse::operator=(TextureUse&& o) noexcept {
    if (this == &o) return *this;
    if (copy_arc) vicious_gpu_host_texture_release(copy_arc);
    if (twin_arc) vicious_gpu_twin_release(twin_arc);
    placed = std::move(o.placed);
    side = std::move(o.side);
    copy_arc = std::exchange(o.copy_arc, nullptr);
    twin_arc = std::exchange(o.twin_arc, nullptr);
    return *this;
}

TextureUse::~TextureUse() {
    if (copy_arc) vicious_gpu_host_texture_release(copy_arc);
    if (twin_arc) vicious_gpu_twin_release(twin_arc);
}

void TextureUse::lend() {
    if (!copy_arc && side.copy) copy_arc = resource::host_arc(side.copy.get());
    if (!twin_arc && side.twin) twin_arc = resource::twin_arc(side.twin.get());
}

// What a use of `view` finds it to be, asked as a use asks, if it is a view
// of a texture: a shader or unordered view of one, or a view the title placed
// in a texture's memory. None for a view of a buffer and of nothing.
std::optional<TextureUse> host_texture_use(const View& view) {
    constexpr uint32_t BUFFER = 1;
    std::optional<View> placed = placed_texture_with(view, false);
    const View& shown = placed ? *placed : view;
    bool texture = false;
    switch (shown.kind) {
        case ViewKind::Shader:
        case ViewKind::Unordered:
            texture = shown.a != 0 && !resource::resource_buffer_bytes(object_of(shown.a));
            break;
        case ViewKind::Placed:
            texture = !shown.placed_unordered() && shown.placed_resource()[0] != BUFFER;
            break;
        default:
            break;
    }
    if (!texture) return std::nullopt;
    TextureUse use;
    use.side = TextureSide::of(shown, placed.has_value());
    use.placed = std::move(placed);
    return use;
}

#ifdef VICIOUS_DIAGNOSTICS
// What a use of the view now finds is asked as a use asks: the host copy of a
// texture the kept one does not name is made if it is not yet, as the use
// would have made it without the kept one. The handles are compared by
// their counted handle (one per copy while a count of it lives, as the kept
// one's does).
void host_texture_check(const View& view, const View* kept_placed, const vicious_gpu_texture_side& kept) {
    drawstat::add(drawstat::TEXTURE_CHECK_COMPARED, 1);
    std::optional<TextureUse> fresh = host_texture_use(view);
    auto describe_kept = [&] {
        return std::format("placed {}, cast {}, copy {}, twin {}, alias {}",
                           kept_placed ? std::format("Some({})", view_debug(*kept_placed)) : std::string("None"),
                           kept.cast != 0, kept.copy ? std::format("Some({:#x})", uintptr_t(kept.copy)) : "None",
                           kept.twin != nullptr, kept.has_alias ? std::format("Some({:x})", kept.alias) : "None");
    };
    if (fresh) {
        fresh->lend();
        bool same = fresh->placed.has_value() == (kept_placed != nullptr) &&
                    (!kept_placed || *fresh->placed == *kept_placed) && fresh->side.cast == (kept.cast != 0) &&
                    fresh->copy_arc == kept.copy && fresh->twin_arc == kept.twin &&
                    fresh->side.alias.has_value() == (kept.has_alias != 0) &&
                    fresh->side.alias.value_or(0) == kept.alias;
        if (same) return;
    }
    drawstat::add(drawstat::TEXTURE_CHECK_DIFFERENT, 1);
    static std::atomic<uint64_t> said{0};
    if (said.fetch_add(1, std::memory_order_relaxed) >= 16) return;
    std::string found = "no texture";
    if (fresh)
        found = std::format("placed {}, cast {}, copy {}, twin {}, alias {}",
                            fresh->placed ? std::format("Some({})", view_debug(*fresh->placed)) : std::string("None"),
                            fresh->side.cast,
                            fresh->copy_arc ? std::format("Some({:#x})", uintptr_t(fresh->copy_arc)) : "None",
                            fresh->side.twin.get() != nullptr,
                            fresh->side.alias ? std::format("Some({:x})", *fresh->side.alias) : "None");
    logf(Level::Warn, TARGET,
         "bind path check: a staged view kept another texture than a use finds now: kept {}, found {} (the first 16 "
         "are said) view={}",
         describe_kept(), found, view_debug(view));
}

// A texture `slot` shows was let go (`host::shown_after_let_go`).
void host_shown_after_let_go(ID3D12Resource* texture, uint32_t slot, std::string_view by) {
    vicious_gpu_shown_after_let_go(texture, slot, reinterpret_cast<const uint8_t*>(by.data()), by.size());
}
#endif

// A null view of the kind `view` is, for a slot whose view the host cannot
// make: unordered access (to a buffer or a 2D texture) or a shader view.
// Writes to it are dropped, reads give zeros.
void host_null_for(const View& view, D3D12_CPU_DESCRIPTOR_HANDLE at) {
    ID3D12Device* device = resource::host_device();
    if (!device) return;
    auto is_buffer = [](uint64_t r) { return resource::resource_buffer_bytes(object_of(r)).has_value(); };
    // Unordered views: whether a buffer, and the title's view dimension.
    bool buffer;
    std::optional<uint32_t> dimension;
    switch (view.kind) {
        case ViewKind::Unordered:
            buffer = is_buffer(view.a) || (view.has_desc() && view.words[1] == 1);
            if (view.has_desc()) dimension = view.words[1];
            break;
        case ViewKind::Placed:
            if (view.placed_unordered()) {
                buffer = view.placed_resource()[0] == 1;
                dimension = view.placed_desc()[1];
                break;
            }
            // Shader views of buffers read nothing through a null buffer
            // view: a null 2D view where the shader expects a buffer is a
            // mismatch the hardware does not survive in general (GPU-based
            // validation reports it).
            if (view.placed_resource()[0] == 1) return host_null_buffer_view(at);
            // Textures: a null view of the title's dimension (1D, arrays, 3D,
            // cubes), not always 2D.
            return null_like(view.placed_desc(), at);
        case ViewKind::Shader:
            if (is_buffer(view.a) || (view.has_desc() && view.words[1] == 1)) return host_null_buffer_view(at);
            if (view.has_desc()) return null_like(view.words.data(), at);
            return host_null_view(at);
        case ViewKind::Constant: {
            D3D12_CONSTANT_BUFFER_VIEW_DESC desc{};
            // A slot of our heap; a zero location makes a null view.
            device->CreateConstantBufferView(&desc, at);
            return shows_wrote(at, nullptr, "null");
        }
        default:
            return host_null_view(at);
    }
    D3D12_UNORDERED_ACCESS_VIEW_DESC desc{};
    if (buffer) {
        desc.Format = DXGI_FORMAT_R32_UINT;
        desc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    } else {
        desc = null_uav_desc(dimension);
    }
    // A slot of our heap; a null resource is allowed with a desc.
    device->CreateUnorderedAccessView(nullptr, nullptr, &desc, at);
    shows_wrote(at, nullptr, "null");
}

// A buffer view that reads zeros (raw, as translated shaders mostly read
// buffers).
void host_null_buffer_view(D3D12_CPU_DESCRIPTOR_HANDLE at) {
    ID3D12Device* device = resource::host_device();
    if (!device) return;
    D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
    desc.Format = DXGI_FORMAT_R32_TYPELESS;
    desc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    desc.Buffer.NumElements = 1;
    desc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
    // A slot of our heap; a null resource is allowed with a desc.
    device->CreateShaderResourceView(nullptr, &desc, at);
    shows_wrote(at, nullptr, "null");
}

// A view that reads zeros, for slots whose view the host cannot make. Slots
// with no view at all (kind unknown) get this null 2D view; null buffer views
// there did not stop the world's low-address page faults, so they are not the
// cause.
void host_null_view(D3D12_CPU_DESCRIPTOR_HANDLE at) {
    ID3D12Device* device = resource::host_device();
    if (!device) return;
    D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    desc.Texture2D.MipLevels = 1;
    // A slot of our heap; a null resource is allowed with a desc.
    device->CreateShaderResourceView(nullptr, &desc, at);
    shows_wrote(at, nullptr, "null");
}

void anisotropy_set(uint32_t taps) {
    const uint32_t t = taps >= 16 ? 16 : taps >= 8 ? 8 : taps >= 4 ? 4 : taps >= 2 ? 2 : 0;
    if (ANISOTROPY.exchange(t, std::memory_order_relaxed) == t) return;
    if (t == 0)
        logf(Level::Info, TARGET, "anisotropic filtering: the title's own samplers (the option at auto)");
    else
        logf(Level::Info, TARGET,
             "anisotropic filtering: {}x on the title's trilinear samplers with mip levels, at least {}x on its "
             "anisotropic ones (samplers made from here on)",
             t, t);
}

}  // namespace vicious::gpu::descriptor

void vicious_gpu_anisotropy_set(uint32_t taps) { vicious::gpu::descriptor::anisotropy_set(taps); }
