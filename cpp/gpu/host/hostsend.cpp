// The host's device features, its lists, and what goes ahead of a
// submission's lists: the small lists of ours, the copy queue's copies, the
// pieces' bytes, the texture events' uploads, the mip handles' copies and
// the uploads into texture objects.
#include "gpu/host/host.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <iterator>
#include <mutex>
#include <numeric>
#include <set>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "gpu/descriptor/descriptor.h"
#include "gpu/descriptor/stage.h"
#include "gpu/mips/mips.h"
#include "gpu/resource/texevents.h"
#include "gpu/share.h"

extern "C" void vicious_d3d12ma_waited(uint64_t* times, uint64_t* us);

namespace vicious::gpu::host {

namespace {

// Takes element `i` out of `v`, the last one in its place.
template <typename T>
T swap_remove(std::vector<T>& v, size_t i) {
    T out = std::move(v[i]);
    if (i + 1 != v.size()) v[i] = std::move(v.back());
    v.pop_back();
    return out;
}

// A texture event's footprint as D3D12 takes it.
D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint_of(const vicious_gpu_texevents_copy& c) {
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT f{};
    f.Offset = c.offset;
    f.Footprint.Format = DXGI_FORMAT(c.format);
    f.Footprint.Width = c.width;
    f.Footprint.Height = c.height;
    f.Footprint.Depth = c.depth;
    f.Footprint.RowPitch = c.row_pitch;
    return f;
}

// A copy of a footprint of `buffer` into subresource `subresource` of
// `texture`, counted with the bytes over the bus.
void copy_footprint(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, uint32_t subresource,
                    ID3D12Resource* buffer, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint) {
    D3D12_TEXTURE_COPY_LOCATION to{};
    to.pResource = texture;
    to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    to.SubresourceIndex = subresource;
    D3D12_TEXTURE_COPY_LOCATION from{};
    from.pResource = buffer;
    from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    from.PlacedFootprint = footprint;
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
}

// The rows of bytes a footprint of `height` texel rows of `format` has: a
// block-compressed format's rows are rows of 4x4 blocks.
uint64_t footprint_rows(DXGI_FORMAT format, uint32_t height) {
    const bool blocks = (format >= DXGI_FORMAT_BC1_TYPELESS && format <= DXGI_FORMAT_BC5_SNORM) ||
                        (format >= DXGI_FORMAT_BC6H_TYPELESS && format <= DXGI_FORMAT_BC7_UNORM_SRGB);
    return blocks ? (uint64_t(height) + 3) / 4 : uint64_t(height);
}

// The uploads of `uploads` into the textures whose
// TexHosted addresses `up` holds, on the copy queue, in one list ahead of
// submission `number`'s. Each of them (`textures`) is a texture the drain
// fills for the first time: made in the copy-destination state, never
// drained, cut from heap space no flight may still read (texheap); none is
// readable by any list yet. The list leaves them in the common state, the
// state a texture is handed over in from a copy queue; the caller moves them
// to the shader-read state on the graphics queue behind the copy queue
// (Host::behind_fills). The list is used again once submission `number` has finished;
// the upload buffers are the caller's to keep until then. False, with
// nothing sent, where no copy list was had.
bool first_fills_up(const Host& h, uint64_t number, std::span<const resource::TexUpload> uploads,
                    const std::set<size_t>& up, std::span<ID3D12Resource* const> textures) {
    auto spare = h.copy_list();
    if (!spare) return false;
    ID3D12GraphicsCommandList* list = spare->list.get();
#ifdef VICIOUS_DIAGNOSTICS
    uint64_t copies = 0, bytes = 0;
#endif
    HRESULT hr;
    {
        ZoneWithin zone(ZoneKind::Host);
        // The list's last submission finished; live textures and upload
        // buffers (retired by the caller at this submission), footprints
        // inside them.
        for (const auto& upload : uploads) {
            if (!upload.buffer || upload.copies.empty()) continue;
            if (!up.contains(size_t(reinterpret_cast<uintptr_t>(upload.hosted.get())))) continue;
            ID3D12Resource* texture = upload.hosted->made();
            if (!texture) continue;
            for (const auto& c : upload.copies) {
                const D3D12_PLACED_SUBRESOURCE_FOOTPRINT f = footprint_of(c);
                copy_footprint(list, texture, c.subresource, upload.buffer.get(), f);
#ifdef VICIOUS_DIAGNOSTICS
                copies += 1;
                bytes += uint64_t(f.Footprint.RowPitch) * footprint_rows(f.Footprint.Format, f.Footprint.Height) *
                         f.Footprint.Depth;
#endif
            }
        }
        std::vector<D3D12_RESOURCE_BARRIER> handed;
        handed.reserve(textures.size());
        for (ID3D12Resource* texture : textures) {
            handed.push_back(transition(texture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON));
        }
        if (!handed.empty()) list->ResourceBarrier(UINT(handed.size()), handed.data());
        hr = list->Close();
        if (SUCCEEDED(hr)) {
            ID3D12CommandList* lists[] = {list};
            h.copy_queue->ExecuteCommandLists(1, lists);
        }
    }
    if (FAILED(hr)) fail(std::format("texture uploads could not be sent on the copy queue ({})", error_text(hr)));
    keep_copy(number, std::move(*spare));
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_upload_queue_count(VICIOUS_GPU_UPLOAD_TEXTURES, textures.size());
    vicious_gpu_upload_queue_count(VICIOUS_GPU_UPLOAD_COPIES, copies);
    vicious_gpu_upload_queue_count(VICIOUS_GPU_UPLOAD_BYTES, bytes);
    vicious_gpu_upload_queue_count(VICIOUS_GPU_UPLOAD_LISTS, 1);
#endif
    return true;
}

// The list closed and sent to `queue` of `host`.
HRESULT close_and_send(ID3D12CommandQueue* queue, ID3D12GraphicsCommandList* list) {
    ZoneWithin zone(ZoneKind::Host);
    const HRESULT hr = list->Close();
    if (FAILED(hr)) return hr;
    ID3D12CommandList* lists[] = {list};
    queue->ExecuteCommandLists(1, lists);
    return S_OK;
}

// A named thread running `f`; the error if none could be made.
std::optional<std::string> spawn_thread(const std::wstring& name, std::function<void()> f) {
    try {
        std::thread([name, f = std::move(f)] {
            SetThreadDescription(GetCurrentThread(), name.c_str());
            f();
        }).detach();
        return std::nullopt;
    } catch (const std::system_error& e) {
        return std::string(e.what());
    }
}

}  // namespace

// ---------------------------------------------------------------- the device's features

// Whether the host runs mesh shaders at shader model 6.6 (translated mesh
// shaders need both); logged once.
bool Host::mesh_shaders() const {
    static const bool mesh = [this] {
        D3D12_FEATURE_DATA_D3D12_OPTIONS7 options{};
        D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_6};
        const bool ok =
            SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &options, sizeof(options))) &&
            SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model)));
        const bool out = ok && options.MeshShaderTier != D3D12_MESH_SHADER_TIER_NOT_SUPPORTED &&
                         model.HighestShaderModel >= D3D_SHADER_MODEL_6_6;
        logf(Level::Info, TARGET, "host device: mesh shaders supported={}", out);
        // The highest shader model the runtime and driver answer, asked from
        // 6.10 (0x6A) down: whether a hit's triangle corners can be read from
        // the structure itself (6.10) rather than the positions' pool.
        D3D12_FEATURE_DATA_SHADER_MODEL highest{D3D_SHADER_MODEL(0x6A)};
        if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &highest, sizeof(highest))))
            logf(Level::Info, TARGET, "host device: highest shader model {}.{} (6.10 reads triangle corners in place)",
                 (unsigned(highest.HighestShaderModel) >> 4) & 0xf, unsigned(highest.HighestShaderModel) & 0xf);
        else
            log(Level::Info, TARGET, "host device: the runtime does not know shader model 6.10");
        return out;
    }();
    return mesh;
}

// The host device as ID3D12Device10 if it reports relaxed format casting
// (D3D12_OPTIONS12.RelaxedFormatCastingSupported): what makes a texture
// castable to formats outside its family (formatviews); with the answer and
// whether the device has that interface. Asked once.
std::tuple<ID3D12Device10*, bool, bool> Host::format_casting() const {
    struct Casting {
        Com<ID3D12Device10> device;
        bool relaxed = false;
        bool device10 = false;
    };
    static const Casting casting = [this] {
        D3D12_FEATURE_DATA_D3D12_OPTIONS12 options{};
        const bool ok =
            SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12, &options, sizeof(options)));
        Casting c;
        c.relaxed = ok && options.RelaxedFormatCastingSupported;
        Com<ID3D12Device10> d;
        if (FAILED(device->QueryInterface(IID_PPV_ARGS(d.put())))) d = Com<ID3D12Device10>();
        c.device10 = bool(d);
        if (c.relaxed) c.device = std::move(d);
        return c;
    }();
    return {casting.device.get(), casting.relaxed, casting.device10};
}

// The host device as ID3D12Device10, whose creation calls take a texture's
// first layout (resource's host_texture).
ID3D12Device10* Host::device10() const {
    static const Com<ID3D12Device10> device10 = [this] {
        Com<ID3D12Device10> d;
        if (FAILED(device->QueryInterface(IID_PPV_ARGS(d.put())))) d = Com<ID3D12Device10>();
        return d;
    }();
    return device10.get();
}

// Whether the host GPU supports the depth bounds test; logged once.
bool Host::depth_bounds() const {
    static const bool bounds = [this] {
        D3D12_FEATURE_DATA_D3D12_OPTIONS2 options{};
        const bool ok =
            SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS2, &options, sizeof(options)));
        const bool supported = ok && options.DepthBoundsTestSupported;
        logf(Level::Info, TARGET, "host device: depth bounds test supported={}", supported);
        return supported;
    }();
    return bounds;
}

// Whether the host GPU takes a depth offset on the list (D3D12_PIPELINE_STATE_FLAG_DYNAMIC_DEPTH_BIAS,
// ID3D12GraphicsCommandList9::RSSetDepthBias); logged once.
bool Host::depth_offset_on_list() const {
    static const bool offsets = [this] {
        D3D12_FEATURE_DATA_D3D12_OPTIONS16 options{};
        const bool ok =
            SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS16, &options, sizeof(options)));
        const bool supported = ok && options.DynamicDepthBiasSupported;
        logf(Level::Info, TARGET, "host device: depth offset set on the list supported={}", supported);
        return supported;
    }();
    return offsets;
}

// ---------------------------------------------------------------- lists

// A new list, open for recording on one of this thread's allocators.
Result<std::unique_ptr<HostList>> Host::new_list(Here at) const { return counted_list(true, ALLOCATORS_DIRECT, at); }

// Host::new_list on an allocator of `kind` (allocators).
Result<std::unique_ptr<HostList>> Host::new_list_of(size_t kind, Here at) const { return counted_list(true, kind, at); }

// Host::new_closed_list of `kind` (allocators).
Result<std::unique_ptr<HostList>> Host::new_closed_list_of(size_t kind, Here at) const {
    return counted_list(false, kind, at);
}

// A new list, closed and on no allocator, as one given back is
// (HostList::release): HostList::reset opens it.
Result<std::unique_ptr<HostList>> Host::new_closed_list(Here at) const {
    return counted_list(false, ALLOCATORS_DIRECT, at);
}

Result<std::unique_ptr<HostList>> Host::counted_list(bool open, size_t kind, Here at) const {
    made_at("host list", 0, at);
#ifdef VICIOUS_DIAGNOSTICS
    const auto started = std::chrono::steady_clock::now();
    const uint64_t before = private_bytes();
#endif
    auto list = make_list(open, kind);
    LISTS[0].fetch_add(1, std::memory_order_relaxed);
    // (May shrink while a list is made, on another thread's account: added
    // as it is, the sum is what counts.)
#ifdef VICIOUS_DIAGNOSTICS
    LISTS[2].fetch_add(private_bytes() - before, std::memory_order_relaxed);
    mirror::copystat_add(mirror::CopyStat::HostLists, 1);
    mirror::copystat_add(mirror::CopyStat::HostListNs,
                         uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                      std::chrono::steady_clock::now() - started)
                                      .count()));
#endif
    return list;
}

// An allocator and a closed list of their own, for the card copies' lists
// (CardWork, RelayFetch): sent and waited for on threads of their own, they
// keep their allocators.
std::optional<Prelude> Host::own_pair(Here at) const {
    made_at("allocator and list", 0, at);
    Prelude pair;
    const HRESULT hr = vicious_gpu_allocators_pair(device.get(), reinterpret_cast<void**>(pair.allocator.put()),
                                                   reinterpret_cast<void**>(pair.list.put()));
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "copies in the card's memory: no allocator and list error={}", error_text(hr));
        return std::nullopt;
    }
    return pair;
}

// A closed list of `kind` (allocators) on no allocator, for a list of ours
// opened on the allocators of the thread that records it (preludes, lists
// behind, the sends ahead of a submission).
Com<ID3D12GraphicsCommandList> Host::closed_list(size_t kind, Here at) const {
    made_at(kind == ALLOCATORS_COPY ? "copy list" : "list", 0, at);
    Com<ID3D12GraphicsCommandList> list;
    const HRESULT hr = allocators_closed_list(kind, device.get(), list);
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "host lists: no list of our own error={}", error_text(hr));
        return {};
    }
    return list;
}

// Host::closed_list for a host list's prelude or list behind, counted as a
// prelude (LISTS).
Com<ID3D12GraphicsCommandList> Host::prelude_list(Here at) const {
    LISTS[1].fetch_add(1, std::memory_order_relaxed);
    return closed_list(ALLOCATORS_DIRECT, at);
}

// A host list, open on one of this thread's allocators or closed on none.
// HostList is not movable: it is made in place and owned by a unique_ptr.
Result<std::unique_ptr<HostList>> Host::make_list(bool open, size_t alloc_kind) const {
    VICIOUS_GPU_ZONE("host list made");
    std::optional<Lease> lease;
    Com<ID3D12GraphicsCommandList> list;
    if (open) {
        Lease taken;
        const HRESULT hr = allocators_create(alloc_kind, device.get(), taken, list);
        if (FAILED(hr)) return HostError{hr, {}};
        lease.emplace(std::move(taken));
    } else {
        const HRESULT hr = allocators_closed_list(alloc_kind, device.get(), list);
        if (FAILED(hr)) return HostError{hr, {}};
    }
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_passes_watch(list.get());
#endif
    Com<ID3D12GraphicsCommandList7> list7;
    const HRESULT hr = list->QueryInterface(IID_PPV_ARGS(list7.put()));
    if (FAILED(hr)) return HostError{hr, {}};
    // Its name for the runtime's record of a lost card (removal_data).
    if (dred_on()) name_text(list.get(), std::format("{:x}", reinterpret_cast<uint64_t>(list.get())));
    auto made = std::make_unique<HostList>(std::move(list), std::move(list7), alloc_kind);
    (*made->leases.lock())[LEASE_LIST] = std::move(lease);
    return made;
}

// The card's clock (CARD_CLOCK_US), made at the first send.
CardClock* Host::card_clock() const {
    static CardClock* const clock = [this]() -> CardClock* {
        Com<ID3D12Fence> fences[2];
        for (auto& f : fences) {
            if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(f.put())))) return nullptr;
        }
        // Lives as long as the process: the threads below watch it.
        auto* c = new CardClock();
        c->fences[0] = std::move(fences[0]);
        c->fences[1] = std::move(fences[1]);
        c->host[0] = this->fences[0];
        c->host[1] = this->fences[1];
        const auto now = std::chrono::steady_clock::now();
        auto state = c->state.lock();
        state->idle[0] = now;
        state->idle[1] = now;
        return c;
    }();
    if (!clock) return nullptr;
    static std::once_flag watch;
    std::call_once(watch, [] {
        for (size_t queue : {queues::GRAPHICS, queues::COMPUTE}) {
            const std::string name = queues::name(queue);
            const std::wstring watching = L"vicious-card-clock-" + std::wstring(name.begin(), name.end());
            if (auto e = spawn_thread(watching, [queue] { card_clock_watch(clock, queue); })) {
                logf(Level::Warn, TARGET, "card's clock: no thread; its idle times stay 0 error={}", *e);
            }
            if (auto e = spawn_thread(watching + L"-held", [queue] { card_clock_held(clock, queue); })) {
                logf(Level::Warn, TARGET, "card's clock: no thread; its held times stay 0 error={}", *e);
            }
        }
    });
    return clock;
}

// ---------------------------------------------------------------- the small lists

// A list for the sends ahead of a submission (Host::small_send and the
// others), open on one of this thread's allocators: one whose submission has
// finished, or a new one. keep_small keeps it once it is closed and sent.
std::optional<Small> Host::small_list() const {
    const uint64_t finished = FINISHED.load(std::memory_order_acquire);
    Com<ID3D12GraphicsCommandList> kept;
    {
        auto pool = SMALL_LISTS.lock();
        // Those whose submission has finished give their allocators back.
        for (auto& s : *pool) {
            if (s.number <= finished) s.lease.reset();
        }
        auto it = std::find_if(pool->begin(), pool->end(), [&](const SmallList& s) { return s.number <= finished; });
        if (it != pool->end()) kept = swap_remove(*pool, size_t(it - pool->begin())).list;
    }
    Com<ID3D12GraphicsCommandList> list = kept ? std::move(kept) : closed_list(ALLOCATORS_DIRECT);
    if (!list) return std::nullopt;
    Lease lease;
    HRESULT hr;
    {
        ZoneWithin zone(ZoneKind::Host);
        hr = allocators_open(ALLOCATORS_DIRECT, list.get(), lease);
    }
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "submissions: a list sent ahead of one did not open error={}", error_text(hr));
        return std::nullopt;
    }
    return Small{std::move(lease), std::move(list)};
}

// A list of ours with a barrier for everything, `name`d in the card's times:
// the title's wait for earlier work, for a title list submitted again with
// no reset since (Repeat), or the place between two lists that share a
// texture's memory: one of the small lists, kept until submission `number` has
// finished, so that no list is sent again while it may be on the card. Null
// where no list could be had, the wait not be recorded or the list not be
// closed.
Com<ID3D12CommandList> Host::sync_list(uint64_t number, const char* name) const {
    auto spare = small_list();
    if (!spare) return {};
    ID3D12GraphicsCommandList* list = spare->list.get();
    cardzones::layer(list, false, name);
    const bool recorded = commands::barriers_sync_on(list);
    // (A list not sent is not closed for the card's times: they are not
    // read.)
    if (recorded) cardzones::layer_close(list);
    // Closed also where nothing was recorded, as a list kept is.
    const bool closed = SUCCEEDED(list->Close());
    Com<ID3D12CommandList> out;
    if (recorded && closed) out = Com<ID3D12CommandList>::share(list);
    keep_small(number, std::move(*spare), {});
    return out;
}

// The layer's own lists on their way to the graphics queue (texture_send,
// sends_hold), this thread's.
namespace {
struct TexBatch {
    bool on = false;
    // Kept for the call that sends the title's lists (sends_hold).
    bool keep = false;
    std::vector<ID3D12CommandList*> lists;
    std::vector<std::function<void()>> after;
};
thread_local TexBatch TEX_BATCH;
}  // namespace

// Ahead of submission `number`'s lists, and of the card's other copies
// (Host::card_before): the bytes of taken buffers of the write-combined heap
// and of buffer objects waiting to go up to their copies (shadow's
// owned_sends, wcheap, bufobj).
//
// Buffer objects' and taken buffers' go to the graphics queue
// (Host::copy_send), in the order they were taken: every host submission from
// this one on runs behind them (Host::compute_behind_copies). Each
// was taken at the title's event for its bytes (a write lock's close,
// initial data, a use under an open lock), into a buffer of its own in the
// card's memory. On the console a CPU write there is seen by all GPU work
// that has not run, so the title itself keeps lists still to run from
// depending on those bytes as they were: a buffer object no shader writes
// (it leaves the class otherwise), and a taken ring member is written by the
// CPU again only once the lists of its last use are behind the title's
// latency limit, their async work joined to the graphics queue. Nothing the
// layer's own work in a list does reads or writes these copies (their shader
// writes are not declared, compared or copied back).
//
// A readback object's (copyback) stays on the graphics queue behind every
// compute flight the card may still run: the layer copies it back behind its
// writers, and no rule of the title's read so far orders a CPU write into it
// against that.
// Reused ranges of host copies (ownedslab, step 8.7s): each zeroed by a copy
// from the standing zeroed buffer, in their own list on the copy queue ahead
// of what writes them or reads them in submission `number`.
void Host::zeros_send(uint64_t number) const {
    if (!mirror::ownedslab_zeros_waiting()) return;
    ID3D12Resource* source = nullptr;
    auto zeros = mirror::ownedslab_take_zeros(&source);
    if (zeros.empty() || !source) return;
    std::vector<CopyUp> copies;
    copies.reserve(zeros.size());
    for (auto& [buffer, len] : zeros) {
        copies.push_back(CopyUp{CopyClass::Object, buffer.get(), source, 0, 0, len});
    }
    copy_send(number, copies);
    for (auto& [buffer, len] : zeros) retire_resource(buffer.detach());
}

void Host::small_send(uint64_t number) const {
    VICIOUS_GPU_ZONE("small_send");
    std::vector<mirror::OwnedSend> all;
    if (mirror::shadow_owned_sends_waiting()) all = mirror::shadow_owned_sends(number);
    if (all.empty()) return;
    // A copy made since the pieces' send is zeroed ahead of its upload.
    zeros_send(number);
    std::vector<mirror::OwnedSend> owned;
    std::vector<mirror::OwnedSend> up;
    for (auto& send : all) {
        if (send.copy->readback) {
            owned.push_back(std::move(send));
        } else {
            up.push_back(std::move(send));
        }
    }
    if (!up.empty()) {
        std::vector<CopyUp> copies;
        copies.reserve(up.size());
        for (const auto& send : up) {
            const CopyClass cls = send.copy->uploaded ? CopyClass::Object : CopyClass::Taken;
            auto copy = [&](uint64_t at, uint64_t len) {
                copies.push_back(CopyUp{cls, send.copy->buffer.get(), send.upload.get(), send.offset + at, at, len});
            };
            if (send.parts.empty()) copy(0, send.len);
            for (const auto& [at, len] : send.parts) copy(at, len);
        }
        copy_send(number, copies);
        // Until this submission has finished (it is counted started), whose
        // queue runs behind the copies: the copies they go into, and the
        // upload buffers of their own (an arena's piece is kept by its arena
        // until then).
        for (auto& send : up) {
            if (send.arena < 0) retire_resource(send.upload.detach());
            retire(std::move(send.copy));
        }
    }
    if (owned.empty()) return;
    // The copies kept so far go first: a readback object's zeros among them
    // are written before its bytes.
    copies_gather_flush(number);
    graphics_send(queues::SEND_READBACK, [&](const Touch& t) {
        return std::any_of(owned.begin(), owned.end(),
                           [&](const mirror::OwnedSend& send) { return t.names(size_t(send.copy.get())); });
    });
    auto spare = small_list();
    if (!spare) fail("no host list to send readback objects' bytes up");
    ID3D12GraphicsCommandList* list = spare->list.get();
    cardzones::layer(list, true, "layer: readback objects' bytes up");
    // The list's last submission finished; live buffers (held with the list
    // until this one has). What shaders of submissions before wrote, first.
    commands::barriers_all_written(list);
    // In the order they were made: a later one holds later bytes.
    for (const auto& send : owned) {
        list->CopyBufferRegion(send.copy->buffer.get(), 0, send.upload.get(), send.offset, send.len);
    }
    cardzones::layer_close(list);
    if (TEX_BATCH.keep) commands::barriers_sync_on(list);
    const HRESULT hr = tex_send_graphics(list, [this] { card_sent(queues::GRAPHICS); });
    if (FAILED(hr)) fail(std::format("readback objects' bytes could not be sent up ({})", error_text(hr)));
    std::vector<ShadowRef> held;
    for (auto& send : owned) {
        // Until this submission has finished (it is counted started); an
        // arena's piece is kept by its arena until then.
        if (send.arena < 0) retire(Com<ID3D12Resource>(send.upload.detach()));
        held.push_back(std::move(send.copy));
    }
    keep_small(number, std::move(*spare), std::move(held));
}

// ---------------------------------------------------------------- the copy queue

// A list of the copy queue's for first_fills_up, open on one of this
// thread's copy allocators: one whose submission has finished, or a new one.
// keep_copy keeps it once it is closed and sent.
std::optional<Small> Host::copy_list() const {
    const uint64_t finished = FINISHED.load(std::memory_order_acquire);
    Com<ID3D12GraphicsCommandList> kept;
    {
        auto pool = COPY_LISTS.lock();
        // Those whose submission has finished give their allocators back.
        for (auto& c : *pool) {
            if (c.number <= finished) c.lease.reset();
        }
        auto it = std::find_if(pool->begin(), pool->end(), [&](const CopyList& c) { return c.number <= finished; });
        if (it != pool->end()) kept = swap_remove(*pool, size_t(it - pool->begin())).list;
    }
    Com<ID3D12GraphicsCommandList> list = kept ? std::move(kept) : closed_list(ALLOCATORS_COPY);
    if (!list) return std::nullopt;
    Lease lease;
    HRESULT hr;
    {
        ZoneWithin zone(ZoneKind::Host);
        hr = allocators_open(ALLOCATORS_COPY, list.get(), lease);
    }
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "copy queue: no list error={}", error_text(hr));
        return std::nullopt;
    }
    return Small{std::move(lease), std::move(list)};
}

// Ahead of submission `number`'s lists, under the submission lock: `copies`
// go to the graphics queue in the order given, which is the order their bytes
// were taken (copy_runs: a copy all of whose bytes later ones write is left
// out; each run is a list of its own, in order, its copies writing no byte
// another copy of the run writes; a byte two runs write is written by the
// later run last, a barrier for everything or the end of a call standing
// between them), in lists of their own: the title's lists
// on that queue run behind them with no wait between queues, and the compute
// queue goes behind them through a fence of their own
// (Host::compute_behind_copies). The lists are used again once submission
// `number` has finished; what they read and write (the upload buffers and the
// destinations) is the caller's to keep until then.
//
// A submission's buffer copies sent
// ahead of its lists (the zeros of new copies, the pieces' uploads, taken
// buffers' and buffer objects' bytes) go to the queue
// in one send, where before each kind was a send of its own: its lists and an
// ExecuteCommandLists call each. They keep their order (a byte two copies
// write is written by the later one last, as copy_runs places them), and
// they still go ahead of everything of the submission.
// Copies of this many bytes go to the queue at once, ahead of the title's
// lists' own call: the card copies while the rest of the submission is
// prepared.
constexpr uint64_t COPIES_NOW = 8 << 20;

// The copies this thread keeps, from begin to end; none outside.
struct Gathered {
    bool on = false;
    std::vector<CopyUp> copies;
};
thread_local Gathered GATHERED;

void Host::copies_gather_begin() const { GATHERED.on = true; }

void Host::copies_gather_flush(uint64_t number) const {
    if (GATHERED.copies.empty()) return;
    copy_send_now(number, GATHERED.copies);
    GATHERED.copies.clear();
}

void Host::copies_gather_end(uint64_t number) const {
    copies_gather_flush(number);
    GATHERED.on = false;
}

void Host::copy_send(uint64_t number, std::span<const CopyUp> copies) const {
    if (GATHERED.on)
        GATHERED.copies.insert(GATHERED.copies.end(), copies.begin(), copies.end());
    else
        copy_send_now(number, copies);
}

void Host::copy_send_now(uint64_t number, std::span<const CopyUp> copies) const {
    VICIOUS_GPU_ZONE("copy_send");
    if (copies.empty()) return;
    std::vector<std::tuple<size_t, uint64_t, uint64_t>> places;
    places.reserve(copies.size());
    for (const auto& c : copies) places.emplace_back(size_t(reinterpret_cast<uintptr_t>(c.to)), c.at, c.len);
    const auto runs = copy_runs(places);
    uint64_t bytes = 0;
    for (const auto& run : runs) {
        auto spare = small_list();
        if (!spare) fail("no list for the buffer copies");
        ID3D12GraphicsCommandList* list = spare->list.get();
        // The list's last submission finished; live buffers (the caller keeps
        // them until this one has).
        HRESULT hr;
        {
            ZoneWithin zone(ZoneKind::Host);
            cardzones::layer(list, true, "layer: buffer copies up");
            for (size_t i : run) {
                const CopyUp& copy = copies[i];
                list->CopyBufferRegion(copy.to, copy.at, copy.from, copy.offset, copy.len);
                bytes += copy.len;
            }
            // (The end of a call stood between two runs: a barrier does.)
            if (TEX_BATCH.keep) commands::barriers_sync_on(list);
            cardzones::layer_close(list);
        }
        hr = tex_send_graphics(list, [] {});
        if (FAILED(hr)) fail(std::format("copies could not be sent ({})", error_text(hr)));
        keep_small(number, std::move(*spare), {});
        gcopy_unsignalled.store(true, std::memory_order_relaxed);
#ifdef VICIOUS_DIAGNOSTICS
        uint64_t sent[2 * COPY_CLASSES] = {};
        for (size_t i : run) {
            const size_t cls = size_t(copies[i].copy_class);
            sent[2 * cls] += 1;
            sent[2 * cls + 1] += copies[i].len;
        }
        for (size_t i = 0; i < std::size(sent); i++)
            if (sent[i] != 0) COPY_COUNTS[i].fetch_add(sent[i], std::memory_order_relaxed);
        COPY_COUNTS[COPY_LIST_COUNT].fetch_add(1, std::memory_order_relaxed);
#endif
    }
    // Many bytes: the card starts on them now, not with the title's lists.
    if (bytes >= COPIES_NOW) tex_batch_flush();
}

// The graphics queue runs nothing sent to it from here on before the copy
// queue has run the first fills just sent to it (first_fills_up). Called
// under the submission lock.
void Host::behind_fills() const {
    const uint64_t value = copy_sent.load(std::memory_order_relaxed) + 1;
    HRESULT hr = copy_queue->Signal(copy_fence.get(), value);
    if (FAILED(hr)) fail(std::format("the copy queue's fence could not be signalled ({})", error_text(hr)));
    copy_sent.store(value, std::memory_order_release);
    if (copy_fence->GetCompletedValue() >= value) return;
    hr = queues[queues::GRAPHICS]->Wait(copy_fence.get(), value);
    if (FAILED(hr)) {
        fail(std::format("the graphics queue could not be told to wait for the copy queue ({})", error_text(hr)));
    }
    cardzones::behind(queues::GRAPHICS, cardzones::WAIT_COPY);
}

// The compute queue runs nothing sent to it from here on before the buffer
// copies the graphics queue was sent so far (Host::copy_send) and the copy
// queue's first fills have run: a wait for each fence, unless the queue was
// told to wait for that much before or the fence has reached it. (The
// graphics queue runs its own copies in order, and went behind the fills as
// they were sent.) Called under the submission lock.
void Host::compute_behind_copies() const {
    if (gcopy_unsignalled.exchange(false, std::memory_order_relaxed)) {
        const uint64_t value = gcopy_sent.load(std::memory_order_acquire) + 1;
        const HRESULT hr = queues[queues::GRAPHICS]->Signal(gcopy_fence.get(), value);
        if (FAILED(hr)) fail(std::format("the graphics queue's copy fence could not be signalled ({})", error_text(hr)));
        gcopy_sent.store(value, std::memory_order_release);
    }
    const auto behind = [this](ID3D12Fence* fence, const std::atomic<uint64_t>& sent, std::atomic<uint64_t>& waited) {
        const uint64_t value = sent.load(std::memory_order_acquire);
        if (value <= waited.load(std::memory_order_relaxed)) return;
        waited.store(value, std::memory_order_relaxed);
        if (fence->GetCompletedValue() >= value) return;
        const HRESULT hr = queues[queues::COMPUTE]->Wait(fence, value);
        if (FAILED(hr)) fail(std::format("the compute queue could not be told to wait for copies ({})", error_text(hr)));
        cardzones::behind(queues::COMPUTE, cardzones::WAIT_COPY);
    };
    behind(gcopy_fence.get(), gcopy_sent, gcopy_waited);
    behind(copy_fence.get(), copy_sent, copy_waited);
    behind(fresh_fence.get(), fresh_sent, fresh_waited);
}

// New pieces' bytes of fewer than this many go up with the other copies, on
// the graphics queue: a wait between the queues would cost more than them.
constexpr uint64_t FRESH_LEAST = 256 << 10;

// The send of this submission's new pieces a thread of the team makes.
thread_local std::shared_ptr<void> FRESH_POSTED;

// Ahead of submission `number`, under the submission lock: `copies`, each into
// bytes of its own (new pieces' first bytes, into memory no list sent so far
// names; the graphics heap's, which the title writes again only once the card
// is done with them), go up on the copy queue, beside what the card still
// draws, in lists threads of the team make while the submission is prepared,
// the last of them sending them all. The submission runs behind them
// (graphics_behind_fresh, compute_behind_copies), so what they read and write
// is kept with it. False, with nothing sent, where no copy list was had.
bool Host::fresh_up(uint64_t number, std::vector<CopyUp> copies) const {
    fresh_end();
    // Copies of one list, about; the most lists.
    constexpr size_t LIST = 256, MOST = 8;
    struct Up {
        std::vector<Small> lists;
        std::vector<CopyUp> copies;
        std::atomic<size_t> left{0};
    };
    auto up = std::make_shared<Up>();
    for (size_t n = std::clamp<size_t>(copies.size() / LIST, 1, MOST); n != 0; n--) {
        auto spare = copy_list();
        if (!spare) break;
        up->lists.push_back(std::move(*spare));
    }
    const size_t n = up->lists.size();
    if (n == 0) return false;
#ifdef VICIOUS_DIAGNOSTICS
    for (const CopyUp& c : copies) {
        COPY_COUNTS[2 * size_t(c.copy_class)].fetch_add(1, std::memory_order_relaxed);
        COPY_COUNTS[2 * size_t(c.copy_class) + 1].fetch_add(c.len, std::memory_order_relaxed);
    }
    COPY_COUNTS[COPY_LIST_COUNT].fetch_add(n, std::memory_order_relaxed);
#endif
    up->copies = std::move(copies);
    up->left.store(n, std::memory_order_relaxed);
    const uint64_t value = fresh_sent.load(std::memory_order_relaxed) + 1;
    auto make = [this, number, value, n, up](size_t from, size_t to) {
        for (size_t i = from; i < to; i++) {
            ID3D12GraphicsCommandList* list = up->lists[i].list.get();
            const size_t all = up->copies.size();
            for (size_t k = all * i / n; k < all * (i + 1) / n; k++) {
                const CopyUp& c = up->copies[k];
                list->CopyBufferRegion(c.to, c.at, c.from, c.offset, c.len);
            }
            HRESULT hr = list->Close();
            if (SUCCEEDED(hr)) {
                if (up->left.fetch_sub(1, std::memory_order_acq_rel) != 1) continue;
                ID3D12CommandList* lists[MOST];
                for (size_t k = 0; k < n; k++) lists[k] = up->lists[k].list.get();
                copy_queue->ExecuteCommandLists(UINT(n), lists);
                hr = copy_queue->Signal(fresh_fence.get(), value);
            }
            if (FAILED(hr)) fail(std::format("bytes could not be sent up on the copy queue ({})", error_text(hr)));
            for (Small& sent : up->lists) keep_copy(number, std::move(sent));
        }
    };
    fresh_sent.store(value, std::memory_order_release);
    FRESH_POSTED = share_post(n, 1, std::move(make));
    return true;
}

// The send fresh_up left to the team has been made. (Before the lists that
// wait for it go to a queue, on the thread that called fresh_up.)
void Host::fresh_end() const {
    if (FRESH_POSTED) share_finish(std::exchange(FRESH_POSTED, nullptr));
}

// The graphics queue runs nothing sent to it from here on before the new
// pieces' bytes sent so far are up; no wait where they are by now. Called
// under the submission lock.
void Host::graphics_behind_fresh() const {
    const uint64_t value = fresh_sent.load(std::memory_order_relaxed);
    if (std::exchange(fresh_behind, value) >= value || fresh_fence->GetCompletedValue() >= value) return;
    const HRESULT hr = queues[queues::GRAPHICS]->Wait(fresh_fence.get(), value);
    if (FAILED(hr)) fail(std::format("the graphics queue could not be told to wait for new pieces ({})", error_text(hr)));
    cardzones::behind(queues::GRAPHICS, cardzones::WAIT_COPY);
}

// Ahead of submission `number`'s lists and of everything else of it: the
// pieces' bytes waiting to go up (pieces). The title's pager puts its page
// mappings on a copy queue of its own that nothing orders against its other
// queues; every host submission from this one on runs behind these copies
// (Host::copy_send).
//
// A piece's memory is a chunk of a reserved buffer, mapped on the graphics
// queue (sparse): the mappings of every chunk taken so far go out first
// here, which holds those of every copy taken (a piece takes its chunks
// before its bytes are queued), and the copies follow them on that queue. New
// pieces in chunks mapped by now go up on the copy queue (fresh_up).
void Host::pieces_send(uint64_t number) const {
    VICIOUS_GPU_ZONE("pieces_send");
    struct Taken {
        std::vector<CopyUp> fresh, others;
        uint64_t fresh_bytes = 0, bytes = 0;
    } taken;
    const bool again = mirror::pieces_take(
        [](void* ctx, const vicious_gpu_copy_up* copies, size_t n) {
            auto& out = *static_cast<Taken*>(ctx);
            for (size_t i = 0; i < n; i++) {
                const vicious_gpu_copy_up& c = copies[i];
                (c.cls == mirror::PIECES_FRESH ? out.fresh : out.others)
                    .push_back(CopyUp{CopyClass::Pieces, static_cast<ID3D12Resource*>(c.to),
                                      static_cast<ID3D12Resource*>(c.from), c.offset, c.at, c.len});
                (c.cls == mirror::PIECES_FRESH ? out.fresh_bytes : out.bytes) += c.len;
            }
        },
        &taken);
    if (taken.fresh.empty() && taken.others.empty()) return;
    // (A piece written again: behind its first bytes, wherever they went up.)
    if (again) {
        fresh_end();
        graphics_behind_fresh();
    }
    vicious_gpu_sparse_send();
    mirror::pieces_sent(taken.fresh.size() + taken.others.size(), taken.fresh_bytes + taken.bytes);
    if (!taken.fresh.empty() && (taken.fresh_bytes < FRESH_LEAST || !fresh_up(number, taken.fresh)))
        copy_send(number, taken.fresh);
    if (!taken.others.empty()) copy_send(number, taken.others);
    // Until this submission has finished (it is counted started), whose
    // queue runs behind the copies: the upload memory, and the buffer written
    // (a piece's own buffer is let go when its piece's release has settled,
    // which can be before the copy has run).
    for (const auto* copies : {&taken.fresh, &taken.others}) {
        for (const CopyUp& c : *copies) {
            retire_resource(c.from);
            retire_resource(c.to);
        }
    }
}

// ---------------------------------------------------------------- texture uploads

// Ahead of submission `number`'s lists: what waits in texevents. The slots
// showing textures whose memory was released keep them for the lists that
// may still read them (texevents' linger), and are made null last here, once
// those have finished; one list moves the textures filled again to the copy
// state, copies every upload, and moves every texture of the drain to the
// shader-read state, where they stay; then the slots the events wrote are
// made, but those held on what they showed (texevents' hold); then the held
// slots whose texture's copy now runs before every list that may read them,
// or whose texture left the registry.
// The mip handles' list and the texture
// drain's list of one submission go to the graphics queue in one
// ExecuteCommandLists, in their order; what follows each list's send on the
// queue (the card clock's marks) follows the call.
//
// The layer's own lists ahead of a graphics submission's (the uploads into
// texture objects, the mip handles' and the drain's, the buffer copies, the
// readback objects' bytes) go to the graphics queue in the same
// ExecuteCommandLists as the title's lists, ahead of them and in their
// order; the sends to copies in the card's memory (card_before), which go to
// the queue at once, take those kept so far with them. A compute
// submission's go in calls of their own, a signal behind them. Each call of
// its own costs the card about 0.15 ms between its work and the next one's.
// Sends the lists the batch holds, then what follows each.
void Host::tex_batch_flush() const {
    TexBatch& b = TEX_BATCH;
    if (!b.lists.empty()) {
        ZoneWithin zone(ZoneKind::Host);
        queues[queues::GRAPHICS]->ExecuteCommandLists(UINT(b.lists.size()), b.lists.data());
    }
    b.lists.clear();
    auto after = std::move(b.after);
    b.after.clear();
    for (auto& f : after) f();
}

void Host::sends_hold(bool on) const {
    TEX_BATCH.keep = on;
}

std::vector<ID3D12CommandList*> Host::held_lists() const { return std::exchange(TEX_BATCH.lists, {}); }

void Host::held_sent() const {
    auto after = std::exchange(TEX_BATCH.after, {});
    for (auto& f : after) f();
}

// Closes `list` and sends it to the graphics queue, or keeps it for the
// batch with `after` to run once it is sent; else runs
// `after` at once.
HRESULT Host::tex_send_graphics(ID3D12GraphicsCommandList* list, std::function<void()> after) const {
    if (TEX_BATCH.on || TEX_BATCH.keep) {
        const HRESULT hr = list->Close();
        if (FAILED(hr)) return hr;
        TEX_BATCH.lists.push_back(list);
        TEX_BATCH.after.push_back(std::move(after));
        return S_OK;
    }
    const HRESULT hr = close_and_send(queues[queues::GRAPHICS].get(), list);
    if (SUCCEEDED(hr)) after();
    return hr;
}

namespace {
// The host slots a submission makes from their records. Each is made under
// its own lock from its record as it is then, so in which order, and beside
// what else, does not matter.
struct SlotWork {
    struct Slots {
        // The mip handles' slots, made again; the others.
        std::vector<uint64_t> again, now;
    };
    std::shared_ptr<Slots> slots;
    std::shared_ptr<void> posted;
    std::vector<uint64_t> due;
    bool open = false;
};
thread_local SlotWork SLOT_WORK;

// One submission's texture work by part, in microseconds; what was made and
// copied in it.
struct TexWork {
    enum Part : size_t { Kept, Begun, Made, Lists, Taken, Sent, PARTS };
    uint64_t us[PARTS] = {};
    size_t made = 0, copies = 0, waiting = 0;
    mips::LookTimes look;
    Part part = Kept;
    std::chrono::steady_clock::time_point at{};

    // What runs from here on is `next`'s.
    void to(Part next) {
        const auto now = std::chrono::steady_clock::now();
        us[part] += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(now - at).count());
        part = next;
        at = now;
    }
    uint64_t all() const { return std::accumulate(std::begin(us), std::end(us), uint64_t(0)); }
};
thread_local TexWork TEX_WORK;

// The submission's texture work is over. Those of LONG_US and more are
// counted, and the longest of them is said by part, at most every 5 s.
void tex_work_done() {
    constexpr uint64_t LONG_US = 5'000;
    TEX_WORK.to(TexWork::Kept);
    const uint64_t us = TEX_WORK.all();
    static std::mutex lock;
    static TexWork longest;
    static uint64_t longest_us = 0, count = 0;
    static std::chrono::steady_clock::time_point said{};
    if (us < LONG_US) return;
    std::lock_guard held(lock);
    count++;
    if (us > longest_us) {
        longest_us = us;
        longest = TEX_WORK;
    }
    if (TEX_WORK.at - said < std::chrono::seconds(5)) return;
    const auto ms = [](uint64_t n) { return double(n) / 1000.0; };
    uint64_t waits = 0, waited_us = 0;
    vicious_d3d12ma_waited(&waits, &waited_us);
    logf(Level::Info, TARGET,
         "texture work of one submission: {} of {:.0f} ms or more since the last line, the longest {:.1f} ms: kept "
         "textures looked at {:.1f} (the table's lock {:.1f}, the card's figures {:.1f}, {} of {} dropped {:.1f}), the "
         "mips' list begun {:.1f}, {} textures made {:.1f}, {} copies written down {:.1f} ({} left for later), queued "
         "uploads taken {:.1f}, lists sent {:.1f}; since the last such line textures of any thread waited {} times for a "
         "heap to be made, {:.1f} ms in all",
         count, ms(LONG_US), ms(longest_us), ms(longest.us[TexWork::Kept]), ms(longest.look.lock_us),
         ms(longest.look.figures_us), longest.look.dropped, longest.look.kept, ms(longest.look.drop_us),
         ms(longest.us[TexWork::Begun]), longest.made, ms(longest.us[TexWork::Made]), longest.copies,
         ms(longest.us[TexWork::Lists]), longest.waiting, ms(longest.us[TexWork::Taken]), ms(longest.us[TexWork::Sent]),
         waits, ms(waited_us));
    said = TEX_WORK.at;
    longest_us = count = 0;
}
}  // namespace

void Host::texture_send(uint64_t number) const {
    VICIOUS_GPU_ZONE("texture_send");
    texture_slots_end();
    SLOT_WORK.slots = std::make_shared<SlotWork::Slots>();
    TEX_WORK = TexWork{};
    TEX_WORK.at = std::chrono::steady_clock::now();
    TEX_BATCH.on = true;
    // The mip handles' first: a handle's slots are made again after its
    // texture's copies, under the same holds.
    mips_send(number);
    clock_to(ClockPart::TexReads);
    TEX_WORK.to(TexWork::Taken);
    if (auto drained = resource::texevents_take()) texture_drain(number, std::move(*drained));
    TEX_BATCH.on = false;
    TEX_WORK.to(TexWork::Sent);
    if (!TEX_BATCH.keep) tex_batch_flush();
    tex_work_done();
    // The slots this submission makes, those of holds that end among them, are
    // made by the team (share.h) while the rest of it is prepared.
    SlotWork& w = SLOT_WORK;
    const std::shared_ptr<SlotWork::Slots> slots = std::exchange(w.slots, nullptr);
    w.due = resource::texevents_due();
    w.open = true;
    slots->now.insert(slots->now.end(), w.due.begin(), w.due.end());
    const size_t n = slots->again.size() + slots->now.size();
    auto make = [slots](size_t from, size_t to) {
        const size_t again = slots->again.size();
        for (size_t i = from; i < to; i++) {
            if (i < again)
                descriptor::descriptor_remake(slots->again[i], descriptor::By::Drain);
            else
                descriptor::descriptor_mirror_now(slots->now[i - again]);
        }
    };
    constexpr size_t PIECE = 8;
    if (n < PIECE)
        make(0, n);
    else
        w.posted = share_post(n, PIECE, make);
}

// The slots texture_send left to the team are made: before the submission's
// lists, which may read them, go to a queue.
void Host::texture_slots_end() const {
    SlotWork& w = SLOT_WORK;
    if (!std::exchange(w.open, false)) return;
    clock_to(ClockPart::TexSlots);
    const auto began = std::chrono::steady_clock::now();
    share_finish(std::exchange(w.posted, nullptr));
    for (const uint64_t handle : w.due) resource::texevents_tried(handle);
    w.due.clear();
    resource::texevents_flips_took(uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began).count()));
    // Last, so that a slot held on a released texture is flipped first: the
    // slots whose released texture no list reads any more.
    for (auto& [handle, hosted] : resource::texevents_lingered(finished())) {
        // (A slot shows only a texture that was made.)
        ID3D12Resource* texture = hosted->made();
        if (texture && descriptor::descriptor_unmake_shown(handle, texture)) {
#ifdef VICIOUS_DIAGNOSTICS
            const std::string_view what = "a released texture of the registry";
            const std::string_view how = "by the end of a linger";
            vicious_gpu_slotfree_nulled(handle, reinterpret_cast<const uint8_t*>(what.data()), what.size(),
                                        reinterpret_cast<const uint8_t*>(how.data()), how.size());
#endif
            resource::texevents_nulled();
        }
    }
}

// Host::texture_send's drain of what the events queued.
void Host::texture_drain(uint64_t number, resource::TexDrained drained) const {
    // Slots showing a texture whose memory was released keep it for the
    // lists that may still read them (texevents' linger).
    for (auto& [handle, hosted] : drained.unbind) resource::texevents_linger(handle, std::move(hosted), number);
    if (!drained.uploads.empty()) {
        // (Its textures are the title's streamed ones, named by views in
        // heaps: not tracked per flight.)
        graphics_send(queues::SEND_EVENT_TEXTURES, [](const Touch&) { return false; });
        const auto read = D3D12_RESOURCE_STATES(resource::texevents_shader_read());
        auto spare = small_list();
        if (!spare) fail("no host list for the texture events' uploads");
        ID3D12GraphicsCommandList* list = spare->list.get();
        // Each texture moves once to the copy state and once out of it,
        // however many uploads of it the drain has.
        std::set<size_t> seen;
        // (Each with its texture, made here if neither the texture thread nor
        // a slot needed it yet; one the host had no memory for has no copy
        // and no state.)
        std::vector<std::pair<resource::TexHosted*, ID3D12Resource*>> textures;
        clock_to(ClockPart::TexMakes);
        TEX_WORK.to(TexWork::Made);
        for (const auto& u : drained.uploads) {
            resource::TexHosted* h = u.hosted.get();
            TEX_WORK.copies += u.copies.size();
            if (seen.insert(size_t(reinterpret_cast<uintptr_t>(h))).second) textures.emplace_back(h, nullptr);
        }
        // (Several are made at once on the team's threads, share.h.)
        share_out(textures.size(), textures.size() < 4 ? textures.size() : 2, [&](size_t from, size_t to) {
            for (size_t i = from; i < to; i++) textures[i].second = textures[i].first->texture(resource::TexMaker::Drain);
        });
        std::erase_if(textures, [](const auto& t) { return !t.second; });
        vicious_gpu_place_to(uint32_t(ZonePlace::TextureSend));
        TEX_WORK.made += textures.size();
        TEX_WORK.to(TexWork::Lists);
        std::vector<D3D12_RESOURCE_BARRIER> to_copy;
        for (const auto& [h, texture] : textures) {
            if (h->ready()) to_copy.push_back(transition(texture, read, D3D12_RESOURCE_STATE_COPY_DEST));
        }
        // The uploads into textures filled for the first time go up on the
        // copy queue (first_fills_up), beside the work the card still runs;
        // this list moves those textures from the common state to the
        // shader-read state, behind the copy queue. Textures readable before
        // (refilled), and depth or multisampled ones (which a copy queue
        // does not take), are copied here as before.
        std::set<size_t> up;
        std::vector<ID3D12Resource*> up_textures;
        for (const auto& [h, texture] : textures) {
            if (h->ready()) continue;
            if ((h->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) != 0 || h->desc.SampleDesc.Count > 1)
                continue;
            up.insert(size_t(reinterpret_cast<uintptr_t>(h)));
            up_textures.push_back(texture);
        }
        if (!up.empty() && !first_fills_up(*this, number, drained.uploads, up, up_textures)) {
            up.clear();
            up_textures.clear();
        }
        std::vector<D3D12_RESOURCE_BARRIER> settled;
        settled.reserve(up_textures.size());
        for (ID3D12Resource* texture : up_textures) {
            settled.push_back(transition(texture, D3D12_RESOURCE_STATE_COMMON, read));
        }
        std::vector<D3D12_RESOURCE_BARRIER> to_read;
        for (const auto& [h, texture] : textures) {
            if (up.contains(size_t(reinterpret_cast<uintptr_t>(h)))) continue;
            to_read.push_back(transition(texture, D3D12_RESOURCE_STATE_COPY_DEST, read));
        }
        cardzones::layer(list, true, "layer: texture uploads");
        // The list's last submission finished; live textures and upload
        // buffers (retired below, held by the drain until then), footprints
        // inside them.
        // The textures the copy queue filled, in the common state once the
        // copy queue has run its list (this list runs behind it).
        if (!settled.empty()) list->ResourceBarrier(UINT(settled.size()), settled.data());
        if (!to_copy.empty()) list->ResourceBarrier(UINT(to_copy.size()), to_copy.data());
        for (const auto& upload : drained.uploads) {
            if (!upload.buffer || upload.copies.empty()) continue;
            if (up.contains(size_t(reinterpret_cast<uintptr_t>(upload.hosted.get())))) continue;
            ID3D12Resource* texture = upload.hosted->made();
            if (!texture) continue;
            for (const auto& c : upload.copies) {
                copy_footprint(list, texture, c.subresource, upload.buffer.get(), footprint_of(c));
            }
        }
        if (!to_read.empty()) list->ResourceBarrier(UINT(to_read.size()), to_read.data());
        cardzones::layer_close(list);
        // Behind the first fills on the copy queue.
        if (!up.empty()) behind_fills();
        const HRESULT hr = tex_send_graphics(list, [this] { card_sent(queues::GRAPHICS); });
        if (FAILED(hr)) fail(std::format("the texture events' uploads could not be sent ({})", error_text(hr)));
        for (const auto& [h, texture] : textures) h->set_sent(number);
        keep_small(number, std::move(*spare), {});
    }
    // Until this submission has finished (it is counted started).
    auto& [again, now] = *SLOT_WORK.slots;
    again.insert(again.end(), drained.again.begin(), drained.again.end());
    for (auto& upload : drained.uploads) {
        if (upload.buffer) retire(std::move(upload.buffer));
        // (Its slots read null until these bytes were there.)
        if (upload.unfed_at == 0) continue;
        const std::vector<uint64_t> showing = resource::texevents_slots_showing(upload.unfed_at);
        vicious_gpu_stage_left(upload.unfed_at, upload.unfed_at + 1);
        again.insert(again.end(), showing.begin(), showing.end());
    }
    // (Those showing a texture whose first level with bytes changed at the
    // reads this drain sends are made again too.)
    now.insert(now.end(), drained.mirrors.begin(), drained.mirrors.end());
    now.insert(now.end(), drained.remakes.begin(), drained.remakes.end());
}

namespace {

// A texture of the mip handles' list: its texture and the state the list
// left it in so far.
struct MipSeen {
    resource::TexHostedRef hosted;
    ID3D12Resource* texture = nullptr;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    // The copy state it has in wave `wave`.
    uint64_t wave = 0;
    D3D12_RESOURCE_STATES role = D3D12_RESOURCE_STATE_COMMON;
};
// The list's textures in the order met, with where each is.
struct MipsSeen : std::vector<MipSeen> {
    static constexpr size_t NONE = SIZE_MAX;
    std::unordered_map<const void*, size_t> at;
};

// The host texture of one the list's plan has met; null for one without memory.
ID3D12Resource* mip_met(const MipsSeen& seen, const resource::TexHostedRef& hosted) {
    const auto it = seen.at.find(hosted.get());
    return it == seen.at.end() || it->second == MipsSeen::NONE ? nullptr : seen[it->second].texture;
}

// The copies of `op`, both its textures met and in their copy states.
void mip_copies(ID3D12GraphicsCommandList* list, const MipsSeen& seen, const mips::Op& op) {
    if (op.kind == mips::OpKind::Shows) return;
    ID3D12Resource* const into = mip_met(seen, op.into);
    if (!into) return;
    if (op.kind == mips::OpKind::Upload) {
        for (const auto& [sub, f] : op.copies) copy_footprint(list, into, sub, op.buffer.get(), f);
        return;
    }
    ID3D12Resource* const source = mip_met(seen, op.from);
    if (!source) return;
    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    from.pResource = source;
    to.pResource = into;
    from.Type = to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    for (const auto& [taken, written] : op.subresources) {
        from.SubresourceIndex = taken;
        to.SubresourceIndex = written;
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
}

// (A texture the host had no memory for has no copy and no state.)
std::optional<size_t> mip_find(MipsSeen& seen, const resource::TexHostedRef& hosted) {
    const auto [it, first] = seen.at.try_emplace(hosted.get(), MipsSeen::NONE);
    if (first) {
        if (ID3D12Resource* texture = hosted->texture(resource::TexMaker::Drain)) {
            const auto state = D3D12_RESOURCE_STATES(hosted->ready() ? hosted->rest : int32_t(D3D12_RESOURCE_STATE_COPY_DEST));
            it->second = seen.size();
            seen.push_back(MipSeen{hosted, texture, state});
        }
    }
    if (it->second == MipsSeen::NONE) return std::nullopt;
    return it->second;
}

// The textures the drain needs at once and those it makes where the heaps
// there are have room, made: several at once on the team's threads (share.h).
void mips_make(const mips::Textures& now, const mips::Textures& fitting) {
    TEX_WORK.to(TexWork::Made);
    TEX_WORK.made += now.size() + fitting.size();
    const auto all = [](const mips::Textures& these, const auto& make) {
        if (these.empty()) return;
        share_out(these.size(), these.size() < 4 ? these.size() : 2, [&](size_t from, size_t to) {
            for (size_t i = from; i < to; i++) make(*these[i]);
        });
    };
    all(fitting, [](resource::TexHosted& t) { (void)t.texture_if_room(resource::TexMaker::Drain); });
    all(now, [](resource::TexHosted& t) { (void)t.texture(resource::TexMaker::Drain); });
    TEX_WORK.to(TexWork::Begun);
}

void mip_move(MipsSeen& seen, size_t i, D3D12_RESOURCE_STATES state,
              std::vector<D3D12_RESOURCE_BARRIER>& barriers) {
    if (seen[i].state != state) {
        barriers.push_back(transition(seen[i].texture, seen[i].state, state));
        seen[i].state = state;
    }
}

void flush_barriers(ID3D12GraphicsCommandList* list, std::vector<D3D12_RESOURCE_BARRIER>& barriers) {
    if (barriers.empty()) return;
    list->ResourceBarrier(UINT(barriers.size()), barriers.data());
    barriers.clear();
}

}  // namespace

// Host::texture_send's part for the mip handles (mips): one list makes their
// queued uploads and card copies in the order they were queued, each texture
// moved to the copy state it needs (destination, or source for a card copy)
// from the state the last op left it in (one never drained is in the
// copy-destination state, one drained in its resting state, TexHosted's
// rest), and every texture of the list to its resting state at its end. A
// texture that became a handle's is recorded as copied ahead of this
// submission, becomes the handle's entry if it waited behind it (texevents'
// handle_shows: exchanged while no drain had sent it), and the slots showing
// the handle are made again (texevents' hold keeps each on its old texture
// until the new one's copies run before every list that can read it).
// Every texture of the mip handles' copies is moved to the state its first
// copy needs in one barrier call ahead of the copies; a later copy that needs
// it in another state moves it again where it comes.
// While the city streams in, a submission has thousands of ops, and to write
// one down takes 4 to 10 microseconds: many of them are written by several
// threads (share.h), each on a list of its own, sent in the ops' order.
std::atomic<uint64_t> MIP_WAVES[2] = {};  // waves, ops in them
constexpr size_t MIP_PIECE = 64;          // the least ops a list of its own is worth

void Host::mips_send(uint64_t number) const {
    // The kept textures' look at the card's memory, once a submission.
    TEX_WORK.look = mips::submission();
    TEX_WORK.to(TexWork::Begun);
    auto [ops, waiting] = mips::take(mips_make);
    TEX_WORK.waiting = waiting;
    if (ops.empty()) return;
    VICIOUS_GPU_ZONE("mips: the handles' copies");
    graphics_send(queues::SEND_MIP_HANDLES, [](const Touch&) { return false; });
    // The lists in the order they are sent, and the last of them, where what comes next goes.
    std::vector<Small> lists;
    const auto another_list = [&]() -> ID3D12GraphicsCommandList* {
        auto spare = small_list();
        if (!spare) return nullptr;
        lists.push_back(std::move(*spare));
        ID3D12GraphicsCommandList* const opened = lists.back().list.get();
        cardzones::layer(opened, true, "layer: mip handles' copies");
        return opened;
    };
    ID3D12GraphicsCommandList* list = another_list();
    if (!list) fail("no host list for the mip handles' copies");
    MipsSeen seen;
    TEX_WORK.copies += ops.size();
    TEX_WORK.to(TexWork::Lists);
    std::vector<std::pair<uint64_t, resource::TexHostedRef>> shows;
    std::vector<Com<ID3D12Resource>> buffers;
    // The list's last submission finished; live textures and upload buffers
    // (retired below, held until then), footprints and subresources inside
    // them.
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    {
        std::unordered_set<const void*> asked;
        auto first = [&](const resource::TexHostedRef& hosted, D3D12_RESOURCE_STATES state) {
            if (!hosted || !asked.insert(hosted.get()).second) return;
            if (auto i = mip_find(seen, hosted)) mip_move(seen, *i, state, barriers);
        };
        for (const mips::Op& op : ops) {
            if (op.kind == mips::OpKind::Upload) {
                first(op.into, D3D12_RESOURCE_STATE_COPY_DEST);
            } else if (op.kind == mips::OpKind::Copy) {
                first(op.from, D3D12_RESOURCE_STATE_COPY_SOURCE);
                first(op.into, D3D12_RESOURCE_STATE_COPY_DEST);
            }
        }
        flush_barriers(list, barriers);
    }
    // The copies go in waves: a wave runs on while no texture of it needs another
    // copy state than it has in the wave (destination, or source for a card
    // copy), all of the wave's barriers in one call, then its copies in order.
    // Each texture's copy state in the wave being planned.
    uint64_t wave = 0;
    auto role_of = [&](size_t i) -> std::optional<D3D12_RESOURCE_STATES> {
        if (seen[i].wave == wave) return seen[i].role;
        return std::nullopt;
    };
    auto take = [&](size_t i, D3D12_RESOURCE_STATES state) {
        mip_move(seen, i, state, barriers);
        if (role_of(i)) return;
        seen[i].wave = wave;
        seen[i].role = state;
    };
    // (Whole hunt thought through first, cut up after: small waves many, one hand carried them all.)
    struct Wave {
        size_t begin, end;
        std::vector<D3D12_RESOURCE_BARRIER> barriers;
    };
    std::vector<Wave> planned;
    size_t begin = 0;
    while (begin < ops.size()) {
        wave++;
        size_t end = begin;
        for (; end < ops.size(); end++) {
            const mips::Op& op = ops[end];
            if (op.kind == mips::OpKind::Upload) {
                const auto i = mip_find(seen, op.into);
                if (!i) continue;
                if (const auto r = role_of(*i); r && *r != D3D12_RESOURCE_STATE_COPY_DEST) break;
                take(*i, D3D12_RESOURCE_STATE_COPY_DEST);
            } else if (op.kind == mips::OpKind::Copy) {
                const auto f = mip_find(seen, op.from);
                const auto i = mip_find(seen, op.into);
                if (!f || !i) continue;
                if (*f == *i) {
                    // A copy inside one texture goes alone, its two moves as before.
                    if (end == begin) {
                        mip_move(seen, *f, D3D12_RESOURCE_STATE_COPY_SOURCE, barriers);
                        mip_move(seen, *i, D3D12_RESOURCE_STATE_COPY_DEST, barriers);
                        end++;
                    }
                    break;
                }
                const auto rf = role_of(*f), ri = role_of(*i);
                if ((rf && *rf != D3D12_RESOURCE_STATE_COPY_SOURCE) || (ri && *ri != D3D12_RESOURCE_STATE_COPY_DEST))
                    break;
                take(*f, D3D12_RESOURCE_STATE_COPY_SOURCE);
                take(*i, D3D12_RESOURCE_STATE_COPY_DEST);
            }
        }
        planned.push_back(Wave{begin, end, std::exchange(barriers, {})});
        MIP_WAVES[0].fetch_add(1, std::memory_order_relaxed);
        MIP_WAVES[1].fetch_add(end - begin, std::memory_order_relaxed);
        for (size_t k = begin; k < end; k++) {
            const mips::Op& op = ops[k];
            if (op.kind == mips::OpKind::Upload) {
                buffers.push_back(op.buffer);
            } else if (op.kind == mips::OpKind::Shows) {
                (void)mip_find(seen, op.into);
                shows.emplace_back(op.handle, op.into);
            }
        }
        begin = end;
    }
    // (Each hand one bundle, bundles go to fire in order. Wave's word is said by hand that holds its first stone.)
    std::vector<ID3D12GraphicsCommandList*> on{list};
    for (const size_t most = std::min(ops.size() / MIP_PIECE, share_threads()); on.size() < most;) {
        ID3D12GraphicsCommandList* const next = another_list();
        if (!next) break;
        on.push_back(next);
    }
    share_out(on.size(), 1, [&](size_t from, size_t to) {
        for (size_t p = from; p < to; p++) {
            const size_t at = ops.size() * p / on.size(), stop = ops.size() * (p + 1) / on.size();
            auto w = std::partition_point(planned.begin(), planned.end(), [&](const Wave& x) { return x.end <= at; });
            for (; w != planned.end() && w->begin < stop; ++w) {
                if (w->begin >= at) flush_barriers(on[p], w->barriers);
                for (size_t k = std::max(w->begin, at); k < std::min(w->end, stop); k++) mip_copies(on[p], seen, ops[k]);
            }
        }
    });
    list = on.back();
    const uint64_t waves = MIP_WAVES[0].load(std::memory_order_relaxed);
    if (waves == 1 || waves % 10000 == 0)
        logf(Level::Info, TARGET, "mips: the handles' copies in {} waves so far, {} ops in them",
             waves, MIP_WAVES[1].load(std::memory_order_relaxed));
    for (size_t i = 0; i < seen.size(); i++) {
        const auto rest = D3D12_RESOURCE_STATES(seen[i].hosted->rest);
        mip_move(seen, i, rest, barriers);
    }
    flush_barriers(list, barriers);
    // (Kept for one call with the drain's list.)
    // A loaded handle's upload is on the queue ahead of anything sent from
    // the send on (mips' level_image).
    std::vector<uint64_t> loaded;
    loaded.reserve(shows.size());
    for (const auto& [handle, hosted] : shows) loaded.push_back(handle);
    for (const Small& s : lists) {
        ID3D12GraphicsCommandList* const one = s.list.get();
        cardzones::layer_close(one);
        std::function<void()> after = [] {};
        if (one == list)
            after = [this, loaded = std::move(loaded)] {
                card_sent(queues::GRAPHICS);
                for (const uint64_t handle : loaded) mips::sent(handle);
            };
        const HRESULT hr = tex_send_graphics(one, std::move(after));
        if (FAILED(hr)) fail(std::format("the mip handles' copies could not be sent ({})", error_text(hr)));
    }
    for (const auto& s : seen) s.hosted->drained();
    std::vector<uint64_t> another;
    another.reserve(shows.size());
    for (const auto& [handle, hosted] : shows) {
        hosted->set_sent(number);
        // One exchanged with no drain's copies behind it waited behind the
        // handle's entry: it is the entry from here on, before the handle's
        // slots are made again below.
        if (resource::texevents_handle_sent(handle, hosted.get())) another.push_back(handle);
    }
    descriptor::stage_handles_changed(another);
    for (Small& s : lists) keep_small(number, std::move(s), {});
    // Until this submission has finished (it is counted started).
    for (auto& buffer : buffers) retire(std::move(buffer));
    seen.clear();
    ops.clear();
    std::vector<uint64_t>& again = SLOT_WORK.slots->again;
    for (const auto& [handle, hosted] : shows) {
        const auto slots = resource::texevents_slots_showing(handle);
        mips::remade(slots.size());
        again.insert(again.end(), slots.begin(), slots.end());
    }
}

// Ahead of submission `number`'s lists: the uploads of texevents into title
// texture objects' host copies (the video planes). One list takes each
// texture from the layouts the lists submitted so far left it in to the copy
// destination layout where those do not hold a copy's write (barriers'
// bracket), copies every upload in event order, and takes it back.
void Host::object_send(uint64_t number) const {
    VICIOUS_GPU_ZONE("object_send");
    auto uploads = resource::texevents_take_objects();
    if (uploads.empty()) return;
    graphics_send(queues::SEND_OBJECT_TEXTURES, [&](const Touch& t) {
        return std::any_of(uploads.begin(), uploads.end(), [&](const resource::TexObjectUpload& u) {
            return t.textures.contains(size_t(reinterpret_cast<uintptr_t>(u.host.get())));
        });
    });
    // Each texture is taken once to the copy layout and once out of it.
    std::set<size_t> seen;
    std::vector<commands::Texture> to_copy;
    std::vector<commands::Texture> back;
    for (const auto& u : uploads) {
        if (!seen.insert(size_t(reinterpret_cast<uintptr_t>(u.host.get()))).second) continue;
        auto [there, from] = commands::barriers_bracket(*u.host, commands::ACCESS_COPY_DEST);
        to_copy.insert(to_copy.end(), there.begin(), there.end());
        back.insert(back.end(), from.begin(), from.end());
    }
    auto spare = small_list();
    if (!spare) fail("no host list for the texture events' uploads into texture objects");
    ID3D12GraphicsCommandList* list = spare->list.get();
    cardzones::layer(list, true, "layer: uploads into texture objects");
    // The list's last submission finished; live textures and upload buffers
    // (retired below, held until then), footprints inside them.
    commands::barriers_record_textures(list, to_copy);
    for (const auto& u : uploads) {
        for (const auto& c : u.copies) {
            copy_footprint(list, u.host->texture.get(), c.subresource, u.buffer.get(), footprint_of(c));
        }
    }
    commands::barriers_record_textures(list, back);
    cardzones::layer_close(list);
    const HRESULT hr = tex_send_graphics(list, [this] { card_sent(queues::GRAPHICS); });
    if (FAILED(hr)) {
        fail(std::format("the texture events' uploads into texture objects could not be sent ({})", error_text(hr)));
    }
    keep_small(number, std::move(*spare), {});
    // Until this submission has finished (it is counted started).
    for (auto& u : uploads) {
        retire(std::move(u.buffer));
        retire(std::move(u.host));
    }
}

}  // namespace vicious::gpu::host
