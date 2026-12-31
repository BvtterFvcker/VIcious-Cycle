// Host descriptor heaps (host.h): the heaps, their slots, locks and tables.

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <format>
#include <immintrin.h>
#include <cstring>

#include "bridge/gpudescriptor.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupresent.h"
#include "bridge/gpurt.h"
#include "bridge/translator.h"
#include "gpu/descriptor/host.h"
#include "gpu/descriptor/stage.h"
#include "gpu/descriptor/whole.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/texevents.h"
#include "gpu/resource/views.h"
#include "shader/emit/env.h"
#include "shader/emit/shader.h"

extern "C" {
alignas(8) uint64_t vicious_gpu_host_refused_views = 0;
}

namespace vicious::gpu::descriptor {

#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uint64_t> DEVICE_WRITES[2];
#endif

namespace {

constexpr std::string_view TARGET = HOST_TARGET;
// hostmem's pool of the lists' binding memory.
constexpr size_t POOL_BIND = 6;
// The most samplers a host sampler heap takes, and what shaders clamp a
// computed sampler index to.
constexpr uint32_t SAMPLERS = 2048;
// The key of a slot that shows a view made from its record while that
// record names another texture now (`make_from`): a key no record has
// (generation 0, which no record of a table entry carries and no record of
// another kind can: their generations carry the kind's bits), and not 0,
// which is a slot that shows nothing.
constexpr uint64_t REMADE_AWAY = UINT32_MAX;

uint64_t key_of(uint32_t i, uint32_t generation) { return uint64_t(generation) << 32 | i; }
std::optional<View> view_of_key(uint64_t key) { return descriptor_view_at(uint32_t(key), uint32_t(key >> 32)); }

// Host heaps' GPU ranges (start, bytes, bytes per slot, sampler), for
// device-removed reports: a shader indexing a heap past its end faults.
struct GpuRange {
    uint64_t start, bytes, step;
    bool sampler;
};
std::mutex g_gpu_ranges_lock;
std::vector<GpuRange> g_gpu_ranges;

// The first view heap's table of shifts, which the staged region writes for
// the run.
std::shared_ptr<Shifts> g_region_shifts;

uint64_t ns_since(std::chrono::steady_clock::time_point began) {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - began).count());
}

}  // namespace

// ---- the raw view shifts ----

#ifdef VICIOUS_DIAGNOSTICS
namespace {
// Shifts stored to a table, and those its slot held already.
std::atomic<uint64_t> g_shifts_set[2];
}  // namespace
#endif

Shifts::~Shifts() { vicious_gpu_kept_up_drop(marks); }
Shifts::Shifts(Com<ID3D12Resource> b, uint32_t* c, void* m)
    : buffer(std::move(b)), card(c), marks(m), held(std::make_unique<std::atomic<uint8_t>[]>(SLOT_STRIDES_COUNT)),
      packed(std::make_unique<std::atomic<uint32_t>[]>((shader::emit::LISTED_NEST + 1) / 16)) {}

void host_lay_words(const Shifts* shifts, uint32_t* to, const uint32_t* from, size_t n) {
    if (!shifts || !shader::emit::shifts_in_lists()) {
        std::memcpy(to, from, n * 4);
        return;
    }
    // (Eight fetched in one swing. Word whose top seed burns names no nest and keeps all its seeds.)
    const auto* packed = reinterpret_cast<const int*>(shifts->packed.get());
    const __m256i nests = _mm256_set1_epi32(int(shader::emit::LISTED_NEST));
    const __m256i two = _mm256_set1_epi32(3), low = _mm256_set1_epi32(15);
    const auto eight = [&](__m256i words) {
        const __m256i placed = _mm256_srai_epi32(words, 31);
        const __m256i nest = _mm256_and_si256(_mm256_andnot_si256(placed, words), nests);
        const __m256i seen = _mm256_i32gather_epi32(packed, _mm256_srli_epi32(nest, 4), 4);
        const __m256i at = _mm256_slli_epi32(_mm256_and_si256(nest, low), 1);
        const __m256i shift = _mm256_andnot_si256(placed, _mm256_and_si256(_mm256_srlv_epi32(seen, at), two));
        return _mm256_or_si256(words, _mm256_slli_epi32(shift, int(shader::emit::LISTED_SHIFT_AT) + 2));
    };
    size_t i = 0;
    for (; i + 8 <= n; i += 8)
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(to + i),
                            eight(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(from + i))));
    if (i == n) return;
    alignas(32) uint32_t rest[8] = {};
    std::memcpy(rest, from + i, (n - i) * 4);
    _mm256_store_si256(reinterpret_cast<__m256i*>(rest), eight(_mm256_load_si256(reinterpret_cast<const __m256i*>(rest))));
    std::memcpy(to + i, rest, (n - i) * 4);
}

void host_write_shift(Shifts* shifts, uint32_t index, uint32_t shift) {
    if (!shifts || index >= SLOT_STRIDES_COUNT) return;
    std::atomic<uint8_t>& held = shifts->held[index];
    // (A shift past a byte never equals what is held, and is stored.)
    bool same = uint32_t(held.load(std::memory_order_relaxed)) == shift;
#ifdef VICIOUS_DIAGNOSTICS
    g_shifts_set[same ? 1 : 0].fetch_add(1, std::memory_order_relaxed);
#endif
    if (same) return;
    held.store(uint8_t(shift), std::memory_order_relaxed);
    if (index <= shader::emit::LISTED_NEST) {
        // (Two swings: nest is knapped by one hunter before any list names it, neighbours keep their seeds. Mark of
        // structure is no shift.)
        static_assert(shader::emit::LISTED_SHIFT == 12);
        std::atomic<uint32_t>& word = shifts->packed[index >> 4];
        const uint32_t at = (index & 15) * 2, two = (shift & shader::emit::LISTED_SHIFT) >> 2;
        word.fetch_and(~(3u << at), std::memory_order_relaxed);
        if (two != 0) word.fetch_or(two << at, std::memory_order_relaxed);
    }
    // Inside the mapping; shaders read it while we write (a dword, written
    // with the slot's descriptor, which they read at the same time likewise).
    *static_cast<volatile uint32_t*>(shifts->card + index) = shift;
    if (shifts->marks) vicious_gpu_kept_up_wrote(shifts->marks, uint64_t(index) * 4, 4);
}

#ifdef VICIOUS_DIAGNOSTICS
void host_shifts_line(double frames) {
    double stored = double(g_shifts_set[0].exchange(0, std::memory_order_relaxed)) / frames;
    double same = double(g_shifts_set[1].exchange(0, std::memory_order_relaxed)) / frames;
    logf(Level::Debug, TARGET,
         "  raw view shifts per frame: {:.0f} stored to the heap's table, {:.0f} left as the slot's shift was "
         "already",
         stored, same);
}
#endif

// ---- the host's limits ----

namespace {
// The host's limit for shader-visible view heaps on resource binding tiers
// 1 and 2; tier 3 hardware may take more.
constexpr uint32_t PORTABLE_VIEWS = 1'000'000;
// The size of every host view heap on a host that takes more than
// PORTABLE_VIEWS: the title's heap (a little over 1,000,000 views in the
// retail game) plus the lists' slots fits, and the last slot is the null
// slot every view index at or past it reads.
constexpr uint32_t UNCAPPED_VIEWS = 1u << 21;

void log_video_memory(std::string_view what) {
    vicious_gpu_log_video_memory_at(reinterpret_cast<const uint8_t*>(what.data()), what.size());
}
}  // namespace

// Picks, once, the null slot at the end of every host view heap and tells
// the translator now instead of when the title's heap is made: a shader
// keeps the limit it was translated with, and the title makes 25 pipelines
// (their shaders translated at once) before it makes its view heap. Called
// before a shader is translated and before a view heap is made.
//
// Every host clamps. A host that caps view heaps at PORTABLE_VIEWS (NVIDIA)
// hung on a view index past the heap; one that does not (AMD RDNA3, RX 7900
// XT) took a page fault and removed the device on entering the world: a
// compute program read view slot 16,777,088 (0xffff80) of a heap of
// 1,507,328, past its end. Unclamped, that index is undefined on any host.
void host_probe_view_limit() {
    static std::once_flag once;
    std::call_once(once, [] {
        ID3D12Device* device = resource::host_device();
        if (!device) return;
        auto fits = [&](uint32_t count) {
            D3D12_DESCRIPTOR_HEAP_DESC d{};
            d.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            d.NumDescriptors = count;
            d.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            Com<ID3D12DescriptorHeap> made;
            // Plain heap creation; the heap is released at once.
            return SUCCEEDED(device->CreateDescriptorHeap(&d, IID_PPV_ARGS(made.put())));
        };
        // (AMD's driver takes the larger heap, and its compiler faults on the
        // ray tracing programs translated for it: the portable size there)
        const bool amd = vicious_translator_host_vendor() == 0x1002;
        uint32_t views = !amd && fits(UNCAPPED_VIEWS) ? UNCAPPED_VIEWS : PORTABLE_VIEWS;
        logf(Level::Info, TARGET,
             "host view heaps: hold {} views, view indices are clamped to the null slot at the end from the first "
             "shader on views={}",
             views, views);
        vicious_translator_set_view_heap_limit(views - 1);
        uint32_t end = host_title_end(views);
        logf(Level::Debug, TARGET,
             "descriptor tables as lists of view slots: the title's slots end at {}, a null slot; {} single slots and "
             "{} staged views follow title_slots={}",
             end, SINGLES, STAGED, end);
        vicious_translator_set_view_title_limit(end);
    });
}

std::string host_near_heaps(uint64_t va) {
    std::lock_guard g(g_gpu_ranges_lock);
    std::string text;
    for (const GpuRange& r : g_gpu_ranges) {
        const char* kind = r.sampler ? "sampler" : "view";
        std::string place;
        if (va < r.start)
            place = std::format("{:#x} below", r.start - va);
        else if (va < r.start + r.bytes)
            place = std::format("inside, slot {}", (va - r.start) / r.step);
        else
            place = std::format("{:#x} past its end (slot {})", va - r.start - r.bytes, (va - r.start) / r.step);
        text += std::format("; {} heap {:#x}+{:#x}: {}", kind, r.start, r.bytes, place);
    }
    return text;
}

std::optional<std::string> host_device_removed() {
    ID3D12Device* device = resource::host_device();
    if (!device) return std::nullopt;
    HRESULT reason = device->GetDeviceRemovedReason();
    if (SUCCEEDED(reason)) return std::nullopt;
    return resource::resource_error_text(reason);
}

// ---- making a heap ----

HostHeap* HostHeap::make(bool samplers, uint32_t title_count) {
    ID3D12Device* device = resource::host_device();
    if (!device) return nullptr;
    D3D12_DESCRIPTOR_HEAP_TYPE kind =
        samplers ? D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER : D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    auto make_heap = [&](uint32_t n, Com<ID3D12DescriptorHeap>& out) {
        // (A view heap's memory is in no pool of the account: the system's
        // figures around its making say what it takes.)
        if (!samplers) log_video_memory(std::format("right before a view heap of {} is made", n));
        D3D12_DESCRIPTOR_HEAP_DESC d{};
        d.Type = kind;
        d.NumDescriptors = n;
        d.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        HRESULT made = device->CreateDescriptorHeap(&d, IID_PPV_ARGS(out.put()));
        if (!samplers) log_video_memory("right after that view heap is made");
        // (No residency priority: Direct3D takes none for a descriptor heap, and
        // the call removes the device.)
        return made;
    };
    // A view heap: a null slot, the single slots and the staged views past
    // the title's.
    uint32_t extra = samplers ? 0 : 1 + SINGLES + STAGED;
    // A view heap ends at the null slot shaders clamp view indices to
    // (`host_probe_view_limit`), whatever the title's own count: the title's
    // slots, then the lists' ones, then null up to and with that slot.
    if (!samplers) host_probe_view_limit();
    uint32_t null = samplers ? 0 : vicious_translator_view_heap_limit();
    Com<ID3D12DescriptorHeap> heap;
    uint32_t count = title_count, size = 0;
    if (samplers) {
        // A sampler heap of the most a host takes, whatever the title's
        // count: shaders that pick a sampler by an index they compute clamp
        // it to 2,047, and an index past a smaller heap read what the host
        // had after it. Under vkd3d-proton that stopped the card (an MMU
        // fault in the draw of PS_DecorationBlend, whose title heap has 128
        // samplers; its breadcrumbs named the draw). The slots past the
        // title's hold a plain sampler.
        size = std::max(title_count, SAMPLERS);
        HRESULT made = make_heap(size, heap);
        if (FAILED(made)) {
            logf(Level::Warn, TARGET, "host descriptor heap: not made error={} count={} sampler={}",
                 resource::resource_error_text(made), title_count, samplers);
            return nullptr;
        }
        size_t start = heap->GetCPUDescriptorHandleForHeapStart().ptr;
        size_t step = device->GetDescriptorHandleIncrementSize(kind);
        D3D12_SAMPLER_DESC plain{};
        plain.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        plain.AddressU = plain.AddressV = plain.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        plain.MaxLOD = FLT_MAX;
        plain.MaxAnisotropy = 1;
        for (uint32_t i = title_count; i < size; ++i)
            device->CreateSampler(&plain, D3D12_CPU_DESCRIPTOR_HANDLE{start + size_t(i) * step});
    } else if (null == 0) {
        size = title_count + extra;
        HRESULT made = make_heap(size, heap);
        if (FAILED(made)) {
            logf(Level::Warn, TARGET, "host descriptor heap: not made error={} count={} sampler={}",
                 resource::resource_error_text(made), title_count, samplers);
            return nullptr;
        }
    } else {
        size = null + 1;
        // The title's slots end where the translator was told.
        uint32_t end = host_title_end(size);
        if (title_count > end)
            logf(Level::Warn, TARGET, "host view heap: title slots past {} read a null slot count={} end={}", end,
                 title_count, end);
        count = std::min(title_count, end);
        HRESULT made = make_heap(size, heap);
        if (FAILED(made)) {
            logf(Level::Warn, TARGET, "host view heap: not made error={} count={} size={}",
                 resource::resource_error_text(made), title_count, size);
            return nullptr;
        }
    }
    auto h = std::unique_ptr<HostHeap>(new HostHeap());
    h->cpu = heap->GetCPUDescriptorHandleForHeapStart().ptr;
    h->step = device->GetDescriptorHandleIncrementSize(kind);
    logf(Level::Debug, TARGET, "host descriptor heap: made count={} sampler={}", count, samplers);
    h->gpu = heap->GetGPUDescriptorHandleForHeapStart().ptr;
    {
        std::lock_guard g(g_gpu_ranges_lock);
        g_gpu_ranges.push_back(GpuRange{h->gpu, uint64_t(size) * h->step, h->step, samplers});
    }
    // Sniff by spells, just scratched by CPU: in fire spirit's cave, as trails's sand drawing cave.
    auto table = [&](const char* what, uint32_t*& data, void*& marks) -> Com<ID3D12Resource> {
        if (samplers) return {};
        uint64_t bytes = uint64_t(SLOT_STRIDES_COUNT) * 4;
        uint8_t* mapped = nullptr;
        Com<ID3D12Resource> buffer(
            static_cast<ID3D12Resource*>(vicious_gpu_host_table_buffer(POOL_BIND, bytes, &mapped)));
        if (!buffer) buffer = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(vicious_gpu_kept_up(POOL_BIND, bytes, &mapped, &marks)));
        if (!buffer) {
            void* made = nullptr;
            if (vicious_gpu_upload_buffer(POOL_BIND, bytes, &made, &mapped) == 0 || !made) return {};
            buffer = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(made));
        }
        // The buffer's whole mapping; a live buffer.
        std::memset(mapped, 0, size_t(bytes));
        resource::name_host(buffer.get(), [&] { return std::string(what); });
        data = reinterpret_cast<uint32_t*>(mapped);
        return buffer;
    };
    uint32_t* strides_data = nullptr;
    void *strides_marks = nullptr, *shifts_marks = nullptr;
    Com<ID3D12Resource> strides = table("element strides by view heap slot", strides_data, strides_marks);
    uint32_t* shifts_data = nullptr;
    Com<ID3D12Resource> shifts = table("raw view shifts by view heap slot", shifts_data, shifts_marks);
    // Window hole meat pile: [0, tally) big beast's, `title_null` empty paw, single
    // slots, the staged views, null to the end.
    uint32_t dynamic = 0, dynamic_base = count;
    if (!samplers) {
        uint32_t end = null == 0 ? count : host_title_end(size);
        dynamic = SINGLES;
        dynamic_base = end + 1;
    }
    uint32_t slots_end = samplers ? count : dynamic_base + SINGLES + STAGED;
    h->heap_ = std::move(heap);
    h->count = count;
    h->dynamic = dynamic;
    h->dynamic_base = dynamic_base;
    h->sampler = samplers ? 1 : 0;
    h->slots_ = std::make_unique<Slot[]>(slots_end);
    h->slots_end_ = slots_end;
    h->buffers_.room(slots_end);
    h->changed_.room(slots_end);
    h->new_.room(slots_end);
    static_assert(SINGLES % 64 == 0);
    h->free_bits_.assign(dynamic / 64, UINT64_MAX);
    // (A view heap's first dynamic slot is never handed out: it is the heap
    // view's for good, `heap_view`.)
    if (dynamic != 0) h->free_bits_[0] &= ~uint64_t(1);
    h->free_.store(dynamic != 0 ? dynamic - 1 : 0, std::memory_order_relaxed);
    if (strides) {
        h->strides_gpu = strides->GetGPUVirtualAddress();
        h->strides_buffer_ = std::move(strides);
        h->strides_data_ = strides_data;
        h->strides_marks_ = strides_marks;
        h->strides_held_ = std::make_unique<uint32_t[]>(SLOT_STRIDES_COUNT);
    }
    if (shifts) {
        h->shifts_gpu = shifts->GetGPUVirtualAddress();
        h->shifts_ = std::make_shared<Shifts>(std::move(shifts), shifts_data, shifts_marks);
    }
#ifdef VICIOUS_DIAGNOSTICS
    h->null_whys_ = samplers ? 0 : slots_end;
    h->null_why_ = std::make_unique<std::atomic<uint8_t>[]>(h->null_whys_);
#endif
    // A slot never written is undefined: shaders reading one (a slot the
    // title wrote in a way we do not know, or a table entry no used-resource
    // entry names) read a wild address. Every slot starts null instead.
    // A sampler heap's slots past the title's keep the plain linear sampler
    // written above: only the title's own slots start as the null (point)
    // sampler. Filled over, every shader that picks a sampler past the
    // title's count sampled with point filtering.
    auto started = std::chrono::steady_clock::now();
    const uint32_t nulls = samplers ? std::min(count, size) : size;
    HRESULT filled = h->fill_null(kind, nulls);
    if (FAILED(filled))
        logf(Level::Warn, TARGET, "host descriptor heap: its slots not made null error={}",
             resource::resource_error_text(filled));
    logf(Level::Debug, TARGET, "host descriptor heap: its slots made null ms={}", ns_since(started) / 1'000'000);
    if (!samplers) {
        // (The region writes the table of the first view heap for the run.)
        if (h->shifts_ && !g_region_shifts) g_region_shifts = h->shifts_;
        stage_use_region(h->heap_.get(), h->cpu, h->step, dynamic_base + SINGLES, STAGED, h->shifts_.get());
#ifdef VICIOUS_DIAGNOSTICS
        const uint32_t bounds[3] = {dynamic_base, dynamic_base + SINGLES, slots_end};
        vicious_gpu_shows_heap(h->cpu, h->step, bounds);
#endif
    }
    return h.release();
}

HostHeap::~HostHeap() {
    for (uint32_t i = 0; i < slots_end_; ++i)
        if (slots_[i].resource) slots_[i].resource->Release();
}

// Makes the first `total` slots null: one null slot in a CPU-side heap,
// doubled by copies to a block, the block copied over the heap.
HRESULT HostHeap::fill_null(D3D12_DESCRIPTOR_HEAP_TYPE kind, uint32_t total) {
    constexpr uint32_t BLOCK = 1u << 16;
    ID3D12Device* device = resource::host_device();
    if (!device) return S_OK;
    D3D12_DESCRIPTOR_HEAP_DESC d{};
    d.Type = kind;
    d.NumDescriptors = BLOCK;
    Com<ID3D12DescriptorHeap> block;
    HRESULT made = device->CreateDescriptorHeap(&d, IID_PPV_ARGS(block.put()));
    if (FAILED(made)) return made;
    D3D12_CPU_DESCRIPTOR_HANDLE start = block->GetCPUDescriptorHandleForHeapStart();
    auto at = [&](uint32_t i) { return D3D12_CPU_DESCRIPTOR_HANDLE{start.ptr + size_t(i) * step}; };
    if (sampler)
        host_null_sampler(start);
    else
        host_null_view(start);
    uint32_t filled = 1;
    while (filled < BLOCK) {
        uint32_t n = std::min(filled, BLOCK - filled);
        device->CopyDescriptorsSimple(n, at(filled), start, kind);
        filled += n;
    }
    uint32_t done = 0;
    while (done < total) {
        uint32_t n = std::min(BLOCK, total - done);
        device->CopyDescriptorsSimple(n, cpu_at(done), start, kind);
        done += n;
    }
    return S_OK;
}

void host_null_sampler(D3D12_CPU_DESCRIPTOR_HANDLE at) {
    ID3D12Device* device = resource::host_device();
    if (!device) return;
    D3D12_SAMPLER_DESC d{};
    d.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    d.AddressU = d.AddressV = d.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    d.MaxAnisotropy = 1;
    d.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    // A slot of a sampler heap of ours.
    device->CreateSampler(&d, at);
}

// ---- the dynamic slots and the heap view ----

std::optional<uint32_t> HostHeap::take_dynamic(uint32_t n) {
    VICIOUS_GPU_ZONE_FINE("tables: take dynamic slots");
    if (sampler || n == 0 || n > dynamic || (n > 64 && n % 64 != 0)) return std::nullopt;
#ifdef VICIOUS_DIAGNOSTICS
    auto started = std::chrono::steady_clock::now();
    mirror::copystat_add(mirror::CopyStat::DynamicAsked, 1);
#endif
    std::lock_guard g(next_lock_);
    bool enough = free_.load(std::memory_order_relaxed) >= n && n < too_long_.load(std::memory_order_relaxed);
    // From `next_` on, then from the start: a run in one word, or a run of
    // words all free.
    std::optional<size_t> found;
    const size_t words = free_bits_.size();
    for (size_t k = 0, whole = 0; enough && !found && k <= words; ++k) {
        const size_t w = (next_ / 64 + k) % words;
        if (n > 64) {
            // (A run cannot wrap past the end.)
            whole = free_bits_[w] != UINT64_MAX ? 0 : w == 0 ? 1 : whole + 1;
            if (whole == n / 64) found = (w + 1) * 64 - n;
            continue;
        }
        uint64_t runs = free_bits_[w];
        if (k == 0) runs &= UINT64_MAX << (next_ % 64);
        // The bits a run of `n` free ones starts at.
        for (uint32_t have = 1; have < n && runs != 0;) {
            const uint32_t more = std::min(have, n - have);
            runs &= runs >> more;
            have += more;
        }
        if (runs != 0) found = w * 64 + size_t(std::countr_zero(runs));
    }
    if (!found) {
        if (enough) {
            uint32_t now = too_long_.load(std::memory_order_relaxed);
            while (n < now && !too_long_.compare_exchange_weak(now, n, std::memory_order_relaxed)) {
            }
        }
        static std::once_flag once;
        std::call_once(once, [&] {
            logf(Level::Warn, TARGET, "dynamic descriptor slots: no free run, what asked for it is not made n={}", n);
        });
#ifdef VICIOUS_DIAGNOSTICS
        mirror::copystat_add(mirror::CopyStat::DynamicRefused, 1);
        mirror::copystat_add(mirror::CopyStat::DynamicNs, ns_since(started));
#endif
        return std::nullopt;
    }
#ifdef VICIOUS_DIAGNOSTICS
    mirror::copystat_add(mirror::CopyStat::DynamicNs, ns_since(started));
#endif
    size_t first = *found;
    for (size_t w = first / 64; w < (first + n + 63) / 64; ++w)
        free_bits_[w] &= n >= 64 ? 0 : ~(UINT64_MAX >> (64 - n) << (first % 64));
    free_.fetch_sub(n, std::memory_order_relaxed);
#ifdef VICIOUS_DIAGNOSTICS
    drawstat::free_left(free_.load(std::memory_order_relaxed));
#endif
    next_ = uint32_t((first + n) % dynamic);
    return dynamic_base + uint32_t(first);
}

// Where the `size` bytes at title address `address` (a table's constant
// view's constants, a buffer view's bytes) lie in the heap view, in units of
// 16 bytes, if they lie in it on 16 bytes: what a list's dword names with the
// translator's CONSTANTS_IN_HEAP or BYTES_IN_HEAP.
//
// The heap view is a raw view of the title's graphics heap fed in the card's
// memory (heapfeed: its card buffer, from the heap's title buffer's start),
// at the first dynamic slot of a view heap (`vicious_translator_heap_view_slot`,
// the same number in every translated shader). It is made once, at the first
// ask after the card buffer is made, and never made again or let go: an
// offset a list names stands for the run. Memory outside it has no offset
// (none), nor has any memory before the card buffer is made, when the heap
// is not fed, or when the slot is not the one shaders know. Its range is
// laid out in the head for the draw state to read with no call.
std::optional<uint32_t> HostHeap::heap_view(uint64_t address, uint32_t size) {
    std::atomic_ref<uint64_t> range_start(heap_view_start), range_end(heap_view_end);
    auto within = [&](uint64_t start, uint64_t end) -> std::optional<uint32_t> {
        if (address >= start && address + size <= end && (address - start) % 16 == 0)
            return uint32_t((address - start) / 16);
        return std::nullopt;
    };
    // (The end is stored last: with it, the start is there.)
    uint64_t end = range_end.load(std::memory_order_acquire);
    uint64_t start = range_start.load(std::memory_order_acquire);
    if (end != 0) return within(start, end);
    if (sampler || dynamic == 0) return std::nullopt;
    if (dynamic_base != vicious_translator_heap_view_slot()) {
        static std::once_flag once;
        std::call_once(once, [&] {
            logf(Level::Warn, TARGET,
                 "heap view: none in a view heap whose first dynamic slot {} is not the slot shaders read it at ({}), "
                 "its tables' constants are read through views made at each bind",
                 dynamic_base, vicious_translator_heap_view_slot());
        });
        return std::nullopt;
    }
    std::lock_guard g(heap_view_lock_);
    if (heap_view_tried_) {
        end = range_end.load(std::memory_order_acquire);
        start = range_start.load(std::memory_order_acquire);
        return end != 0 ? within(start, end) : std::nullopt;
    }
    // The heap fed in the card's memory: a raw view of its card buffer, from
    // the heap's title buffer's start. Its callers ask only for bytes of a fed
    // copy, so the card buffer is made; none if it is not (a later ask makes
    // the view).
    ID3D12Resource* raw = nullptr;
    uint64_t from = 0, len = 0;
    if (!mirror::heapfeed_card_buffer(raw, from, len)) return std::nullopt;
    Com<ID3D12Resource> buffer(raw);
    heap_view_tried_ = true;
    len = std::min(len, CONSTANTS_REACH);
    raw_at(dynamic_base, buffer.get(), 0, len);
    logf(Level::Debug, TARGET,
         "heap view: a raw view of {:#x}+{:#x} of the title's graphics heap fed in the card's memory at view heap "
         "slot {}; tables' constants there are read through it by offset",
         from, len, dynamic_base);
    // (The length last: with it, the address is there; both before any offset
    // in the view is given.)
    heap_view_gpu_.store(buffer->GetGPUVirtualAddress(), std::memory_order_relaxed);
    heap_view_len_.store(len, std::memory_order_release);
    range_start.store(from, std::memory_order_release);
    range_end.store(from + len, std::memory_order_release);
    return within(from, from + len);
}

// ---- the slots' holds ----

ID3D12Resource* HostHeap::kept_resource(uint32_t index) {
    if (index >= slots_end_) return nullptr;
    Slot& k = slots_[index];
    AcquireSRWLockShared(&k.lock);
    ID3D12Resource* r = k.resource;
    if (r) r->AddRef();
    ReleaseSRWLockShared(&k.lock);
    return r;
}

// Makes host slot `index` (title slot `handle`) null again if it shows
// `texture` (a texture of the texture events whose memory the title
// released), at the end of its linger. True if it did.
//
// The linger's end is decided without this lock (`texevents_lingered`), and
// a making on a recording thread may come between that and this: one that
// begins a hold of the slot on the released texture it shows, or makes the
// slot again of that texture. Made null after it, the slot would read null
// to every bind until the hold ends. Every making holds this lock from its
// read of the record to the end of its judgement, so the registry is asked
// again under it whether the linger is still over (`texevents_linger_over`),
// and the slot is made null only then: the decision and the null are one
// step to every making.
bool HostHeap::unmake_shown(uint32_t index, uint64_t handle, ID3D12Resource* texture) {
    if (index >= count) return false;
    Making made(slots_[index]);
    bool shows = false;
    {
        Slot& k = slots_[index];
        AcquireSRWLockShared(&k.lock);
        shows = k.resource && k.resource == texture;
        ReleaseSRWLockShared(&k.lock);
    }
    if (!shows) return false;
    if (!resource::texevents_linger_over(handle)) {
#ifdef VICIOUS_DIAGNOSTICS
        RECORDS[LINGER_REFUSED].fetch_add(1, std::memory_order_relaxed);
#endif
        return false;
    }
#ifdef VICIOUS_DIAGNOSTICS
    {
        auto [tag, i, generation] = read_record<3>(handle);
        std::optional<View> view = tag == VIEW_TAG ? descriptor_view_at(i, generation) : std::nullopt;
        if (view) {
            vicious_gpu_view_words words = view_words_of(*view);
            resource::texevents_nulled_naming(&words);
        } else {
            resource::texevents_nulled_naming(nullptr);
        }
    }
#endif
    unmake(made, index);
    return true;
}

bool HostHeap::keeps(uint32_t index) {
    if (index >= slots_end_) return false;
    Slot& k = slots_[index];
    AcquireSRWLockShared(&k.lock);
    bool held = k.resource != nullptr;
    ReleaseSRWLockShared(&k.lock);
    return held;
}

// VICIOUS_RELEASED_SLOTS: makes null every title slot whose host slot shows
// one of `gone`, host copies of textures the title released, under the lock
// every making holds (as `unmake_shown`). At a frame reset (a respawn, a
// setting that rebuilds the frame, an upscaler change) the title makes its
// render targets anew in other slots and never writes the old ones again:
// without this they hold a whole frame's targets of the old layout on the
// card for the rest of the run. A slot not counted made keeps what it shows
// past `unmake`: it is made a null view and lets go here (the second count).
// A slot the title uses again is made again from its record.
std::array<uint32_t, 2> HostHeap::unmake_released(const std::unordered_set<ID3D12Resource*>& gone) {
    std::array<uint32_t, 2> n{0, 0};
    if (sampler != 0 || gone.empty()) return n;
    // (Its address alone is asked for: no lock, over every slot there is.)
    auto shows = [&](uint32_t index) {
        ID3D12Resource* r = std::atomic_ref(slots_[index].resource).load(std::memory_order_acquire);
        return r && gone.contains(r);
    };
    const uint32_t end = std::min(count, slots_end_);
    for (uint32_t index = 0; index < end; index++) {
        if (!shows(index)) continue;
        Making made(slots_[index]);
        if (!shows(index)) continue;
        unmake(made, index);
        if (shows(index)) {
            host_null_view(cpu_at(index));
            keep(index, {});
            n[1]++;
        }
        n[0]++;
    }
    return n;
}

// VICIOUS_ALIAS_LET_GO: the title slots whose host slot shows a resource
// placed in one of `heaps`, the heaps of alias pool layouts the title
// replaced (commands' poolheap). Reads every title slot: for a pass after
// the title placed its pool again. Many slots show the same few resources:
// each is asked about once (an address another resource has by the time it
// is met again gives a wrong answer, which the next look, or the let-go,
// sets right).
std::vector<uint32_t> HostHeap::slots_placed_in(std::span<void* const> heaps) {
    std::vector<uint32_t> slots;
    if (sampler != 0 || heaps.empty()) return slots;
    std::unordered_map<ID3D12Resource*, bool> asked;
    const uint32_t end = std::min(count, slots_end_);
    for (uint32_t index = 0; index < end; index++) {
        Slot& k = slots_[index];
        if (!std::atomic_ref(k.resource).load(std::memory_order_acquire)) continue;
        AcquireSRWLockShared(&k.lock);
        ID3D12Resource* r = k.resource;
        bool placed = false;
        if (r) {
            if (auto it = asked.find(r); it != asked.end()) {
                placed = it->second;
            } else {
                void* in = vicious_gpu_poolheap_heap_of(r);
                placed = in && std::find(heaps.begin(), heaps.end(), in) != heaps.end();
                asked.emplace(r, placed);
            }
        }
        ReleaseSRWLockShared(&k.lock);
        if (placed) slots.push_back(index);
    }
    return slots;
}

// VICIOUS_ALIAS_LET_GO: makes title slot `index` (at `handle`) let go of
// the resource it shows if that is placed in one of `heaps`. A buffer view
// slot is made again from its record, as a submission's drain makes one
// (shaders pick buffer views by index, with no draw that makes the slot
// first); any other is made null, for the draw that reads it next to make
// from its record (the title may release a texture its record names on
// another thread meanwhile, which a draw that reads the slot rules out and
// this pass does not). Which of `heaps` it let go of. No submission in
// flight may read the slot.
std::optional<size_t> HostHeap::let_go_placed(uint32_t index, uint64_t handle, std::span<void* const> heaps) {
    if (index >= count || index >= slots_end_) return std::nullopt;
    Com<ID3D12Resource> before(kept_resource(index));
    if (!before) return std::nullopt;
    void* in = vicious_gpu_poolheap_heap_of(before.get());
    auto at = std::find(heaps.begin(), heaps.end(), in);
    if (!in || at == heaps.end()) return std::nullopt;
    if (buffers_.contains(index)) {
        (void)make_from(index, handle, By::Drain, true);
    } else {
        Making made(slots_[index]);
        Slot& k = slots_[index];
        AcquireSRWLockShared(&k.lock);
        const bool shows = k.resource == before.get();
        ReleaseSRWLockShared(&k.lock);
        if (shows) unmake(made, index);
    }
    Com<ID3D12Resource> after(kept_resource(index));
    if (after.get() == before.get()) return std::nullopt;
    return size_t(at - heaps.begin());
}

#ifdef VICIOUS_DIAGNOSTICS
// The record key slot `index` was last made from, under its lock.
std::optional<uint64_t> HostHeap::made_key(uint32_t index) {
    if (index >= count) return std::nullopt;
    return Making(slots_[index]).key();
}
#endif

// Makes host slot `index` null again, as it is before its view is made: a
// null view of the kind it held.
void HostHeap::unmake(Making& made, uint32_t index) {
    const uint64_t key = made.key();
    if (key == 0) return;
    made.set(0);
    if (auto view = view_of_key(key)) {
        // Hydrogen phase 8.7i: a view of a texture that waits for its copy
        // again reads the grey stand-in, not black.
        const auto waits = view->waiting_texture();
        if (!(waits && host_grey_standin(*view, *waits, cpu_at(index)))) host_null_for(*view, cpu_at(index));
    } else {
        host_null_view(cpu_at(index));
    }
    keep(index, {});
}

// ---- the buffer slots ----

std::vector<uint32_t> HostHeap::buffer_slots() {
    return buffers_.list();
}

std::vector<uint32_t> HostHeap::buffer_changes() {
    return changed_.take();
}

#ifdef VICIOUS_DIAGNOSTICS
std::vector<uint32_t> HostHeap::buffer_slots_from(uint32_t from, size_t most) {
    return buffers_.list(from, most);
}

size_t HostHeap::buffer_slot_count() {
    return buffers_.size();
}

bool HostHeap::buffer_changed(uint32_t index) {
    return changed_.contains(index);
}
#endif

// Title slot `index`, which the title freed, goes back to its view pool
// (`slotfree`, after the lists that may pick it by its index have run): a
// slot that held a buffer view kept it and its stride until now, and the next
// `buffer_changes` gives it, as it does a slot written; whatever looks at it
// then finds no view there.
void HostHeap::buffer_slot_returning(uint32_t index) {
    if (buffers_.contains(index)) changed_.mark(index);
}

// Records what title slot `index` now holds for shaders that pick buffers
// from the heap: its element stride in the table, and whether it is a buffer
// view at all. The slot is named to the heap's next pass unless the pass made
// it itself.
void HostHeap::note_buffer(uint32_t index, const View* view, By by) {
    if (sampler) return;
    const std::optional<uint32_t> stride = view ? host_view_stride(*view) : std::nullopt;
    if (strides_data_ && index < SLOT_STRIDES_COUNT) {
        const uint32_t value = stride.value_or(0);
        if (strides_held_[index] != value) {
            strides_held_[index] = value;
            // Inside the mapping; shaders read it while we write (a dword,
            // either value is one the slot had).
            *static_cast<volatile uint32_t*>(strides_data_ + index) = value;
            if (strides_marks_) vicious_gpu_kept_up_wrote(strides_marks_, uint64_t(index) * 4, 4);
        }
    }
    if (stride) {
        buffers_.insert(index);
        if (by == By::Pass) return;
    } else if (!buffers_.erase(index) || by == By::Pass) {
        return;
    }
    changed_.mark(index);
    new_.mark(index);
    change_count_.fetch_add(1, std::memory_order_release);
}

// Gives back the slots of `runs` (what `take_dynamic` returned).
void HostHeap::release(std::span<const DynamicRun> runs) {
    // A list's slots keep nothing (the list holds what they show): what
    // another user of the slots kept goes here, not when the slot is next
    // written, and before the slot is another's. (Until then it is the
    // giver's alone: one that keeps nothing is passed over with no lock.)
    for (const auto& [heap, first, n] : runs) {
        for (uint32_t i = first; i < first + n && i < slots_end_; ++i) {
            Slot& k = slots_[i];
            if (!std::atomic_ref(k.resource).load(std::memory_order_relaxed)) continue;
            AcquireSRWLockExclusive(&k.lock);
            ID3D12Resource* old = std::exchange(k.resource, nullptr);
            ReleaseSRWLockExclusive(&k.lock);
            // (The reference goes to the retire list, as the slot's.)
            if (old) vicious_gpu_retire_resource(old);
        }
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_shows_given(cpu_at(first).ptr, step, n);
#endif
    }
    std::lock_guard g(next_lock_);
    uint32_t given = 0;
    for (const auto& [heap, first, n] : runs) {
        if (first < dynamic_base) continue;
        const uint32_t at = first - dynamic_base;
        if (n == 0) continue;
        const uint64_t mask = n >= 64 ? UINT64_MAX : UINT64_MAX >> (64 - n) << (at % 64);
        for (size_t w = at / 64; w < (size_t(at) + n + 63) / 64 && w < free_bits_.size(); ++w) {
            given += uint32_t(std::popcount(mask & ~free_bits_[w]));
            free_bits_[w] |= mask;
        }
    }
    free_.fetch_add(given, std::memory_order_relaxed);
    too_long_.store(UINT32_MAX, std::memory_order_relaxed);
}

#ifdef VICIOUS_DIAGNOSTICS
// Why slot `index` reads nothing although made from a placed texture view or
// a buffer view, or that its buffer view is structured and read raw (0: it
// does not, or holds no such view).
uint8_t HostHeap::null_why(uint32_t index) const {
    return index < null_whys_ ? null_why_[index].load(std::memory_order_relaxed) : 0;
}

void HostHeap::set_null_why(uint32_t index, uint8_t why) {
    if (index < null_whys_) null_why_[index].store(why, std::memory_order_relaxed);
}
#endif

void HostHeap::make_null(uint32_t index) {
    if (sampler)
        null_sampler_at(index);
    else
        host_null_view(cpu_at(index));
    set_shift(index, 0);
#ifdef VICIOUS_DIAGNOSTICS
    set_null_why(index, 0);
#endif
    if (!held_by_lists(index)) keep(index, {});
}

// Makes slot `index` (a single slot of a list) from `view`, a null view if
// the host cannot: the host resource it shows, for the list to hold. Whether
// a slot keeps nothing itself: a slot past the title's. What a list's single
// slot shows is held by the list, and what another user kept in the slot went
// when the slot was given back (`release`).
// A sampler's record at a slot of a heap of views. The title's view heap lies
// in its frame memory, so a slot can hold a sampler record left from earlier
// use; D3D12 makes samplers only in sampler heaps, and on some cards the call
// writes over another heap's entry and a later copy faults. A sampler is never
// read through a view slot: the slot gets a null view instead.
bool sampler_in_views(const View& view, bool sampler_heap) {
    if (sampler_heap || (view.kind != ViewKind::Sampler && view.kind != ViewKind::ConsoleSampler)) return false;
    static std::atomic<bool> said{false};
    if (!said.exchange(true))
        log(Level::Warn, TARGET, "view heap: a sampler's record at a view slot gets a null view (said once)");
    return true;
}

Com<ID3D12Resource> HostHeap::make_held(uint32_t index, const View& view) {
#ifdef VICIOUS_DIAGNOSTICS
    resource::nullviews_clear();
    resource::nullviews_path(resource::NULLVIEWS_PATH_LIST);
#endif
    auto made = sampler_in_views(view, sampler) ? std::nullopt : host_make(view, cpu_at(index));
    if (!made) host_null_for(view, cpu_at(index));
    set_shift(index, made ? made->shift : host_shift_meant(view));
#ifdef VICIOUS_DIAGNOSTICS
    set_null_why(index, resource::nullviews_last());
    if (made && made->resource) host_shown_after_let_go(made->resource.get(), index, "held by a list");
#endif
    if (!made) return {};
    return std::move(made->resource);
}

void HostHeap::make_null_for(uint32_t index, const View& view) {
    host_null_for(view, cpu_at(index));
    set_shift(index, host_shift_meant(view));
}

// Slot `index` now views `resource` (or nothing of the host's).
void HostHeap::keep(uint32_t index, Com<ID3D12Resource> resource) {
#ifdef VICIOUS_DIAGNOSTICS
    if (resource) host_shown_after_let_go(resource.get(), index, "kept by the slot");
#endif
    if (index >= slots_end_) return;
    Slot& k = slots_[index];
    AcquireSRWLockExclusive(&k.lock);
    ID3D12Resource* old = std::exchange(k.resource, resource.detach());
    ReleaseSRWLockExclusive(&k.lock);
    // A running submission may still read the old resource through this slot.
    if (old) vicious_gpu_retire_resource(old);
}

// Slot `index` now views `resource`. A slot that held it already is left as
// it is: the views made at a bind are nearly all of one buffer (the fed
// heap's), and a reference taken and the old one retired for each is a count
// all recording threads write, and with a submission running a lock they
// share and an allocation.
void HostHeap::keep_shown(uint32_t index, ID3D12Resource* resource) {
#ifdef VICIOUS_DIAGNOSTICS
    host_shown_after_let_go(resource, index, "kept by the slot");
#endif
    if (index >= slots_end_) return;
    Slot& k = slots_[index];
    AcquireSRWLockExclusive(&k.lock);
    if (k.resource == resource) {
        ReleaseSRWLockExclusive(&k.lock);
        return;
    }
    resource->AddRef();
    ID3D12Resource* old = std::exchange(k.resource, resource);
    ReleaseSRWLockExclusive(&k.lock);
    // As in `keep`.
    if (old) vicious_gpu_retire_resource(old);
}

// Makes slot `index` (a dynamic one) a raw buffer view of `len` bytes of
// `buffer` from byte `offset` (a multiple of 16): a root SRV with a size,
// whose reads past it return zeros instead of reaching whatever the host
// placed after the buffer.
void HostHeap::raw_at(uint32_t index, ID3D12Resource* buffer, uint64_t offset, uint64_t len) {
    ID3D12Device* device = resource::host_device();
    if (!device) return;
    uint32_t elements = uint32_t(std::clamp<uint64_t>(len / 4, 1, UINT32_MAX));
    D3D12_SHADER_RESOURCE_VIEW_DESC d{};
    d.Format = DXGI_FORMAT_R32_TYPELESS;
    d.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    d.Buffer.FirstElement = offset / 4;
    d.Buffer.NumElements = elements;
    d.Buffer.StructureByteStride = 0;
    d.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
    vicious_gpu_byteviews_srv(device, buffer, &d, 4, cpu_at(index).ptr);
    set_shift(index, 0);
    keep_shown(index, buffer);
}

void HostHeap::null_raw_at(uint32_t index) {
    host_null_buffer_view(cpu_at(index));
    set_shift(index, 0);
    keep(index, {});
}

// Makes slot `index` (a dynamic one) a raw unordered access view of `len`
// bytes of `buffer` from byte `offset` (a multiple of 16): a root UAV with a
// size, whose accesses past it do nothing instead of reaching whatever the
// host placed after the buffer.
void HostHeap::raw_uav_at(uint32_t index, ID3D12Resource* buffer, uint64_t offset, uint64_t len) {
    ID3D12Device* device = resource::host_device();
    if (!device) return;
    uint32_t elements = uint32_t(std::clamp<uint64_t>(len / 4, 1, UINT32_MAX));
    D3D12_UNORDERED_ACCESS_VIEW_DESC d{};
    d.Format = DXGI_FORMAT_R32_TYPELESS;
    d.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    d.Buffer.FirstElement = offset / 4;
    d.Buffer.NumElements = elements;
    d.Buffer.StructureByteStride = 0;
    d.Buffer.CounterOffsetInBytes = 0;
    d.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
    // A slot of our heap and a live buffer covering the range.
    device->CreateUnorderedAccessView(buffer, nullptr, &d, Whole(device, cpu_at(index)));
    constexpr std::string_view BY = "as a root view's raw buffer view";
    vicious_gpu_shows_wrote(cpu_at(index).ptr, buffer, reinterpret_cast<const uint8_t*>(BY.data()), BY.size());
    set_shift(index, 0);
    keep_shown(index, buffer);
}

// Makes slot `index` (a dynamic one) a raw unordered access view of nothing:
// reads give zeros, writes are dropped.
void HostHeap::null_raw_uav_at(uint32_t index) {
    keep(index, {});
    set_shift(index, 0);
    ID3D12Device* device = resource::host_device();
    if (!device) return;
    D3D12_UNORDERED_ACCESS_VIEW_DESC d{};
    d.Format = DXGI_FORMAT_R32_TYPELESS;
    d.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    d.Buffer.NumElements = 1;
    d.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
    // A slot of our heap; a null resource is allowed with a desc.
    device->CreateUnorderedAccessView(nullptr, nullptr, &d, Whole(device, cpu_at(index)));
    constexpr std::string_view BY = "null";
    vicious_gpu_shows_wrote(cpu_at(index).ptr, nullptr, reinterpret_cast<const uint8_t*>(BY.data()), BY.size());
}

// Makes host slot `index` from the record the title has at `handle` again,
// changed or not (`descriptor_remake`), as `by` makes it: as `mirror_by`,
// with the record taken for changed (`make_from`'s `again`).
void HostHeap::remake(uint32_t index, uint64_t handle, By by) {
#ifdef VICIOUS_DIAGNOSTICS
    RECORDS[REMADE].fetch_add(1, std::memory_order_relaxed);
#endif
    (void)make_from(index, handle, by, true);
}

// ---- making a title slot ----

namespace {

#ifdef VICIOUS_DIAGNOSTICS
const char* by_debug(By by) {
    switch (by) {
        case By::Write:
            return "Write";
        case By::Draw:
            return "Draw";
        case By::Drain:
            return "Drain";
        case By::Pass:
            return "Pass";
    }
    return "Write";
}
#endif

// A draw's making, for the copies made ahead of it (bufahead).
struct Drawing {
    const bool on;
    explicit Drawing(bool draw) : on(draw) {
        if (on) vicious_gpu_bufahead_drawing();
    }
    Drawing(const Drawing&) = delete;
    ~Drawing() {
        if (on) vicious_gpu_bufahead_drawing_end();
    }
};

}  // namespace

// For a making of the title's write or of a drain (a draw's finds the slot
// made nearly always), a placed texture view's texture: the view of the
// texture object at its memory found, and that texture's host copy fetched
// (made on first use) with no lock of ours held, held until the making ends.
// The making under the slot's lock then finds it made and only writes the
// slot. Registry textures are left to the lock, and records the slot shows
// already (`made`, its key read with no lock). Lock order: every lock the
// fetch takes is taken under the slot's lock too; taken here with none held,
// no edge is added.
static std::optional<HostFetched> placed_ahead(uint64_t made, uint64_t handle, bool again) {
    auto [tag, i, generation] = read_record<3>(handle);
    if (tag != VIEW_TAG) return std::nullopt;
    if (!again && made == key_of(i, generation)) return std::nullopt;
    auto view = descriptor_view_at(i, generation);
    if (!view || view->kind != ViewKind::Placed || view->placed_unordered() || view->placed_resource()[0] == 1)
        return std::nullopt;
    if (resource::texevents_takes(view_words_of(*view))) return std::nullopt;
    return host_fetch_resource(*view);
}

// `mirror_by`; `again`: the record is taken for changed whether it is or not
// (`remake`).
//
// The record is read under the slot's lock and judged under it to the
// end: a making that read it before the lock could make the slot from a
// record older than the one a making on another thread made it from
// meanwhile, and the layer's writes of a record the slot's own
// (`descriptor_event_record`) are made under it.
//
// The keys keep the key of the record each slot was last made from: 0 for a
// slot null or left for later, REMADE_AWAY for one that shows a view made
// from its record although that record names another texture now (kept on
// it by a hold, `texevents_hold`): any making of the record makes the slot,
// and a record of no view makes it null.
std::optional<View> HostHeap::make_from(uint32_t index, uint64_t handle, By by, bool again) {
    VICIOUS_GPU_ZONE_FINE("views: mirror a title slot");
    const bool for_draw = by == By::Draw || by == By::Pass;
#ifdef VICIOUS_DIAGNOSTICS
    // The title slots device calls write (they must lie below the host's own
    // regions).
    if (!for_draw) {
        mirror::atomic_raise(DEVICE_WRITES[0], uint64_t(index) + 1);
        if (index >= count) DEVICE_WRITES[1].fetch_add(1, std::memory_order_relaxed);
    }
#endif
    if (index >= count) {
        // Diagnostic (NVIDIA heap cap): the highest title slot past the host
        // heap seen so far.
        static std::atomic<uint32_t> highest{0};
        uint32_t before = highest.load(std::memory_order_relaxed);
        while (before < index && !highest.compare_exchange_weak(before, index, std::memory_order_relaxed)) {
        }
        if (before < index)
            logf(Level::Warn, TARGET, "host view heap: a title slot past its end, not made index={} count={} for_draw={}",
                 index, count, for_draw);
        return std::nullopt;
    }
    // A draw's making: the buffer copies it fetches are drawn (bufahead).
    Drawing drawing(for_draw);
    // A placed texture's host copy fetched (made on first use) now, with no
    // lock of ours held, and held until the making is done (declared before
    // the lock: it ends after it).
    std::optional<HostFetched> fetched_ahead;
    if (!for_draw) fetched_ahead = placed_ahead(slots_[index].key.load(std::memory_order_relaxed), handle, again);
#ifdef VICIOUS_DIAGNOSTICS
    if (for_draw) drawstat::add(drawstat::LOOKED, 1);
#endif
    Making made(slots_[index]);
    auto [tag, i, generation] = read_record<3>(handle);
    // Generations start at 1, so a made slot's key is never 0.
    uint64_t key = key_of(i, generation);
    std::optional<View> view = tag == VIEW_TAG ? descriptor_view_at(i, generation) : std::nullopt;
    // A slot the title freed while it showed a texture of the registry keeps
    // showing it until the title's pool has it back, for the lists that may
    // pick it by an index from before the free (`texevents_freed_held`; made
    // null then by slotfree). Asked only of a making that would change the
    // slot.
    uint64_t current = view ? key : 0;
    bool freed = false;
    if (again || made.key() != current) {
        if (view) {
            vicious_gpu_view_words words = view_words_of(*view);
            freed = resource::texevents_freed_held(handle, &words, for_draw);
        } else {
            freed = resource::texevents_freed_held(handle, nullptr, for_draw);
        }
    }
    if (freed) return view;
    if (!view) {
        // Not a view of ours (never written, or of a resource the title
        // released): nothing to read.
        if (made.key() != 0) {
#ifdef VICIOUS_DIAGNOSTICS
            {
                const bool buffer = buffers_.contains(index);
                uint64_t was = made.key();
                auto what = [&]() -> std::string {
                    if (was == REMADE_AWAY) return "a record that named another texture since";
                    auto v = view_of_key(was);
                    if (!v) return "a view that has ended";
                    if ((v->kind == ViewKind::Shader || v->kind == ViewKind::Unordered) && v->a == 0)
                        // The title makes views of no resource (null views):
                        // nothing to describe.
                        return "a view of no resource (a null view of the title's)";
                    if (v->kind == ViewKind::Shader || v->kind == ViewKind::Unordered)
                        // (A view in the table is of a resource the title has
                        // not released.)
                        return std::format("a view of an object, {}",
                                           resource::resource_shape(reinterpret_cast<const Object*>(uintptr_t(v->a))));
                    if (v->kind == ViewKind::Placed) {
                        const uint32_t* r = v->placed_resource();
                        return std::format("a placed view: resource dimension {} {}x{} format {}", r[0], r[4], r[6],
                                           r[8]);
                    }
                    return "a view of another kind";
                };
                auto how = [&]() -> std::string {
                    bool kept = keeps(index);
                    std::string from;
                    if (was == REMADE_AWAY) {
                        from = "a record that named another texture since";
                    } else if (auto v = view_of_key(was)) {
                        if (v->kind == ViewKind::Placed) {
                            const uint32_t* d = v->placed_desc();
                            uint64_t at = uint64_t(d[10]) | uint64_t(d[11]) << 32;
                            from = std::format(
                                "a placed view (buffer {}, resource dimension {}, view dimension {}) at {:#x}, a mip "
                                "handle {}",
                                v->placed_unordered(), v->placed_resource()[0], d[1], at, mip_is_handle(at));
                        } else if (v->kind == ViewKind::Shader) {
                            from = v->has_desc() ? std::format("a view of an object, view dimension Some({})",
                                                               v->words[1])
                                                 : std::string("a view of an object, view dimension None");
                        } else {
                            from = "a view of another kind";
                        }
                    } else {
                        from = "a view that has ended";
                    }
                    return std::format("by {}{}, made from {}; a host resource kept {}; its null reason before {}",
                                       by_debug(by), again ? " (made again)" : "", from, kept, null_why(index));
                };
                auto showed = slotfree_nulled(handle, buffer, what, how);
                // The texture the slot lets go of with this null
                // (`host::let_go_at_null`).
                Com<ID3D12Resource> kept(kept_resource(index));
                if (showed && kept) {
                    struct Others {
                        HostHeap* heap;
                        uint32_t index;
                        ID3D12Resource* texture;
                    } others{this, index, kept.get()};
                    auto walk = [](void* ctx, size_t* n, uint32_t* first, size_t* first_n) {
                        auto* o = static_cast<Others*>(ctx);
                        *n = 0;
                        *first_n = 0;
                        for (uint32_t k = 0; k < o->heap->slots_end_; ++k) {
                            if (k == o->index) continue;
                            Slot& slot = o->heap->slots_[k];
                            AcquireSRWLockShared(&slot.lock);
                            bool same = slot.resource == o->texture;
                            ReleaseSRWLockShared(&slot.lock);
                            if (!same) continue;
                            ++*n;
                            if (*first_n < 8) first[(*first_n)++] = k;
                        }
                    };
                    vicious_gpu_let_go_at_null(kept.get(), index, handle,
                                                    reinterpret_cast<const uint8_t*>(showed->data()), showed->size(),
                                                    walk, &others);
                }
            }
#endif
            made.set(0);
            make_null(index);
            note_buffer(index, nullptr, by);
            resource::texevents_not_shown(handle);
        } else if (for_draw) {
            // Left for later and stale since: out of the sets and the stride
            // table.
            note_buffer(index, nullptr, by);
        } else {
            // (A slot made null meanwhile whose record names no view now: a
            // hold of it is over; the title's write ends it, not a bind.)
            resource::texevents_not_held(handle);
        }
        return std::nullopt;
    }
    if (!again && made.key() == key) {
        // The title wrote back the view the slot shows: a hold of the slot for
        // another record is over.
        if (!for_draw) resource::texevents_record_as_made(handle);
        return view;
    }
    vicious_gpu_view_words words = view_words_of(*view);
    // A record of the registry whose texture's copy may not have run before a
    // list that reads this slot: the slot keeps showing the same texture at
    // its old levels until it has (`texevents_hold`; made then by the drain).
    bool event = resource::texevents_takes(words);
    std::optional<resource::TexMaking> making;
    // (What the registry had for the record when that was decided: the slot
    // is made of it.)
    std::optional<resource::TexFound> judged;
    if (event) {
        resource::TexHold hold = resource::texevents_hold(handle, key, words, for_draw);
        if (hold.keep) {
            // Made again and kept: the slot shows what it was made of from
            // this record, which names another texture now; the making that
            // ends the hold makes it (REMADE_AWAY).
            if (again && made.key() == key) {
                made.set(REMADE_AWAY);
#ifdef VICIOUS_DIAGNOSTICS
                RECORDS[REMADE_KEPT].fetch_add(1, std::memory_order_relaxed);
#endif
            }
            return view;
        }
        making = hold.making;
        judged = std::move(hold.found);
    } else {
        // A record that is not the registry's (a buffer view, a structure
        // view, another texture's): the slot shows no texture of the registry
        // from here on, and a hold of it is over. (A buffer view in a slot made
        // from nothing, as buffer views written are, showed no texture: the
        // registry is not asked.)
        if (view->is_buffer() && made.key() == 0)
            resource::texevents_not_held(handle);
        else
            resource::texevents_not_shown(handle);
    }
    note_buffer(index, &*view, by);
    // A view of a texture object that has no host copy yet waits for it, as
    // buffer views wait for a draw: the slot is made when the texture gets
    // its copy (`descriptor_make_waiting`), or here when a draw reads the
    // slot through a table. One the title fills and has stated written does
    // not wait: the copy is made here, and its making queues its fill from
    // the statement ahead of the next submission's lists (texevents
    // `object_made`); until then the copy holds the zeros a null slot reads.
    // Not inside a submission's drain, whose lists that fill would be sent
    // behind: there the slot waits and the next submission makes copy and
    // slot (`descriptor_stated_late`).
    std::optional<size_t> waiting = for_draw ? std::nullopt : view->waiting_texture();
    if (waiting) {
        const Object* object = reinterpret_cast<const Object*>(*waiting);
        if (resource::resource_title_fills(object) && resource::texevents_object_told(object)) {
            if (by == By::Drain) descriptor_stated_late(*waiting);
#ifdef VICIOUS_DIAGNOSTICS
            MAKINGS[by == By::Drain ? COPY_LEFT_BY_DRAIN : COPY_AT_WRITE].fetch_add(1, std::memory_order_relaxed);
#endif
            if (by != By::Drain) waiting.reset();
        }
    }
    if (waiting) {
        descriptor_wait_for(*waiting, handle);
        // A statement recorded between the question above and the slot's
        // waiting found no slot to make the copy for (texevents `feed`): asked
        // again now that the slot waits, and the next submission makes the
        // copy.
        const Object* object = reinterpret_cast<const Object*>(*waiting);
        if (by != By::Drain && resource::resource_title_fills(object) && resource::texevents_object_told(object))
            descriptor_stated_late(*waiting);
    }
    bool later = !for_draw && (view->is_buffer() || waiting);
    // A buffer view written and left for the draw: its copy made by the worker.
    if (later && view->is_buffer()) {
        if (auto range = host_ahead_range(*view)) vicious_gpu_bufahead_written(range->first, range->second);
    }
    made.set(later ? 0 : key);
#ifdef VICIOUS_DIAGNOSTICS
    std::optional<drawstat::Span> making_span;
    if (for_draw) {
        drawstat::add(drawstat::MADE_BUFFERS, view->is_buffer() ? 1 : 0);
        making_span.emplace(drawstat::MADE, drawstat::MADE_T);
    }
    resource::nullviews_clear();
    resource::nullviews_path(for_draw ? resource::NULLVIEWS_PATH_DRAW : resource::NULLVIEWS_PATH_WRITTEN);
#endif
    // With the bytes a raw buffer view begins early by.
    std::optional<HostMade> kept;
    if (later) {
    } else if (auto title = descriptor_structure_address(*view)) {
        // A structure view: the host top level at its address (`rt`,
        // programs that pick it from the heap).
        void* shown = nullptr;
        if (vicious_gpu_rt_show(handle, *title, cpu_at(index).ptr, &shown) != 0)
            kept = HostMade{Com<ID3D12Resource>(static_cast<ID3D12Resource*>(shown)), SHOWS_STRUCTURE};
    } else if (judged) {
        // A placed texture of the registry (every such record was judged
        // above): the texture `texevents_hold` found for it, under which it
        // noted the slot in the same step, so a mip handle's exchange or a
        // release after the judgement finds the slot and acts on it once this
        // making lets the lock go.
        resource::texevents_found_take(judged->count, judged->clamped);
        auto made_event = host_make_event_found(cpu_at(index), std::move(*judged));
        if (!made_event) {
            // No entry for it yet: the slot reads null and is not counted made,
            // so the record's event, which writes the same words, makes it.
            // (Or the texture could not be shown.) It shows nothing of the
            // registry.
            made.set(0);
            resource::texevents_unshown(handle);
        } else if (making) {
            resource::texevents_slot_made(*making);
        }
        if (made_event) kept = HostMade{std::move(made_event->resource), 0};
    } else if (!sampler_in_views(*view, sampler)) {
        kept = host_make(*view, cpu_at(index));
    }
    if (!kept && !sampler) {
        // A 2D texture view waiting for its texture reads a grey stand-in
        // (`host_grey_standin`), else the null view of its kind.
        if (!(waiting && host_grey_standin(*view, *waiting, cpu_at(index)))) host_null_for(*view, cpu_at(index));
    }
#ifdef VICIOUS_DIAGNOSTICS
    // A shader view the title placed at an object's memory, made at its write.
    if (by == By::Write && !event && view->kind == ViewKind::Placed && !view->placed_unordered() &&
        view->placed_resource()[0] != 1) {
        MAKINGS[PLACED_AT_WRITE].fetch_add(1, std::memory_order_relaxed);
        if (!kept) MAKINGS[PLACED_AT_WRITE_NULL].fetch_add(1, std::memory_order_relaxed);
    }
#endif
    set_shift(index, kept ? kept->shift : 0);
#ifdef VICIOUS_DIAGNOSTICS
    // A title slot keeps why it reads nothing for the draws that read it
    // later; a texture not copied yet is copied by then.
    {
        uint8_t last = resource::nullviews_last();
        set_null_why(index, last != resource::NULLVIEWS_NOT_FILLED ? last : 0);
    }
#endif
    const bool none = !kept && !later;
    keep(index, kept ? std::move(kept->resource) : Com<ID3D12Resource>());
    // The card had no room for the texture just now: the slot waits for it, as
    // for one not made yet.
    if (none && resource::resource_refusals() != 0)
        if (const std::optional<size_t> refused = view->waiting_texture()) descriptor_wait_for(*refused, handle);
    return view;
}

#ifdef VICIOUS_DIAGNOSTICS
// Whether host slot `index` shows `buffer`; none if it shows no resource (a
// buffer view's slot must show the host copy that is brought up to date for
// it).
std::optional<bool> HostHeap::shows(uint32_t index, ID3D12Resource* buffer) {
    if (index >= slots_end_) return std::nullopt;
    Slot& k = slots_[index];
    AcquireSRWLockShared(&k.lock);
    ID3D12Resource* shown = k.resource;
    ReleaseSRWLockShared(&k.lock);
    if (!shown) return std::nullopt;
    return shown == buffer;
}

namespace {
// The first `n` characters of `text`.
std::string cut(std::string text, size_t n) {
    if (text.size() > n) text.resize(n);
    return text;
}
}  // namespace

// The view host slot `index` was made from, in a few words, with the title
// and host addresses of a buffer view. "null" for a slot never made or left
// null.
std::optional<std::string> HostHeap::describe_slot(uint32_t index) {
    auto key = made_key(index);
    if (!key) return std::nullopt;
    if (*key == 0) return std::string("null");
    auto view = view_of_key(*key);
    if (!view) return std::nullopt;
    std::string text = cut(view_debug(*view), 120);
    if (auto range = host_buffer_range(*view)) {
        auto [address, len] = *range;
        mirror::ShadowRef s = mirror::shadow_find(address, std::max<uint64_t>(len, 1));
        std::string host = s ? std::format("Some({:#x})", s->gpu(address)) : std::string("None");
        text += std::format(" title {:#x}+{:#x} host {}", address, len, host);
    }
    return text;
}

// What `describe_pick` says of title slot `index`, as numbers to tell a
// change by (`pickwatch.cpp`): the view the host slot was made from (0
// none), the resource it holds (0 none), the view the title's slot (`handle`)
// holds now (0 none of ours), and its texture's state if the registry's (1
// its first copy drained, 2 not, 3 no entry; 0 not the registry's). All 0
// with 4 for a slot past the title's or a sampler heap.
std::tuple<uint64_t, size_t, uint64_t, uint8_t> HostHeap::pick_key(uint32_t index, std::optional<uint64_t> handle) {
    uint32_t end = vicious_translator_view_title_limit();
    if (sampler || index >= count || (end != 0 && index >= end)) return {uint64_t{0}, size_t{0}, uint64_t{0}, uint8_t{4}};
    uint64_t made = made_key(index).value_or(0);
    size_t kept = 0;
    {
        Slot& k = slots_[index];
        AcquireSRWLockShared(&k.lock);
        kept = size_t(uintptr_t(k.resource));
        ReleaseSRWLockShared(&k.lock);
    }
    uint64_t title = 0;
    if (handle && *handle != 0) {
        auto [tag, i, generation] = read_record<3>(*handle);
        if (tag == VIEW_TAG) title = key_of(i, generation);
    }
    uint8_t ready = 0;
    if (auto view = view_of_key(title)) {
        vicious_gpu_view_words words = view_words_of(*view);
        if (resource::texevents_takes(words)) {
            auto r = resource::texevents_peek_ready(words);
            ready = !r ? 3 : *r ? 1 : 2;
        }
    }
    return {made, kept, title, ready};
}

std::string HostHeap::describe_pick(uint32_t index, std::optional<uint64_t> handle) {
    if (sampler) return "a sampler heap";
    // A computed index is clamped to the end of the host's title slots
    // (`vicious_translator_view_title_limit`), a null slot.
    uint32_t end = vicious_translator_view_title_limit();
    if (end != 0 && index >= end)
        return std::format(
            "CLAMPED: past the host's title slots (they end at {}; the title's heap has {}): the program reads the "
            "null slot, zeros",
            end, count);
    if (index >= count)
        return std::format("past the title's {} slots: one of the host's own (the null slot ends the title's)", count);
    uint64_t made = made_key(index).value_or(0);
    Com<ID3D12Resource> kept(kept_resource(index));
    std::string text;
    if (!kept) {
        text += "NULL (holds no resource: reads zeros)";
    } else {
        // A live resource the slot holds.
        D3D12_RESOURCE_DESC d = kept->GetDesc();
        text += std::format("holds D3D12_RESOURCE_DIMENSION({}) {}x{}x{} levels {} format {}", int32_t(d.Dimension),
                            d.Width, d.Height, d.DepthOrArraySize, d.MipLevels, int32_t(d.Format));
    }
    // The view in the title's slot now, and the one the host slot was made
    // from.
    std::optional<std::optional<uint64_t>> title;
    if (handle && *handle != 0) {
        auto [tag, i, generation] = read_record<3>(*handle);
        title = tag == VIEW_TAG ? std::optional<uint64_t>(key_of(i, generation)) : std::nullopt;
    }
    auto words_of = [](uint64_t key) {
        auto v = view_of_key(key);
        return cut(v ? view_debug(*v) : std::string("a view gone since"), 200);
    };
    if (made == 0)
        text += "; made from nothing (never made, left null, or waiting)";
    else
        text += std::format("; made from {}", words_of(made));
    if (!title)
        text += "; no title slot";
    else if (!*title)
        text += "; the title's slot holds no view of ours";
    else if (**title == made)
        text += "; the title's slot holds that view";
    else
        text += std::format("; the title's slot holds ANOTHER view: {}", words_of(**title));
    uint8_t why = null_why(index);
    if (why == resource::NULLVIEWS_MISMATCH)
        text += std::format("; {}", resource::nullviews_name(why));
    else if (why != 0)
        text += std::format("; reads nothing: {}", resource::nullviews_name(why));
    // How far its texture is filled.
    if (title && *title) {
        if (auto view = view_of_key(**title)) {
            vicious_gpu_view_words words = view_words_of(*view);
            if (resource::texevents_takes(words)) {
                auto r = resource::texevents_peek_ready(words);
                text += std::format("; registry texture: {}", !r   ? "NO entry of that description at its address"
                                                              : *r ? "first copy drained"
                                                                   : "first copy NOT drained");
            }
        }
    }
    return text;
}
#endif

}  // namespace vicious::gpu::descriptor
