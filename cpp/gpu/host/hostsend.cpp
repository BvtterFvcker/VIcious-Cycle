// The host's device features, its lists, and what goes ahead of a
// submission's lists: the small lists of ours, the copy queue's copies, the
// pieces' bytes, the texture events' uploads, the mip handles' copies and
// the uploads into texture objects.
#include "gpu/host/host.h"

#include <algorithm>
#include <functional>
#include <set>
#include <thread>

#include "gpu/descriptor/descriptor.h"
#include "gpu/mips/mips.h"
#include "gpu/resource/texevents.h"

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

// A copy up the C++ modules hand over (its resources borrowed): with
// references of its own; none if either resource is missing.
std::optional<CopyUp> copy_up_of(const vicious_gpu_copy_up& c) {
    if (!c.to || !c.from) return std::nullopt;
    CopyUp out;
    switch (c.cls) {
        case 0: out.copy_class = CopyClass::Heap; break;
        case 1: out.copy_class = CopyClass::Object; break;
        case 2: out.copy_class = CopyClass::Taken; break;
        default: out.copy_class = CopyClass::Pieces; break;
    }
    out.to = Com<ID3D12Resource>::share(static_cast<ID3D12Resource*>(c.to));
    out.from = Com<ID3D12Resource>::share(static_cast<ID3D12Resource*>(c.from));
    out.offset = c.offset;
    out.at = c.at;
    out.len = c.len;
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
    const auto& f = footprint.Footprint;
    bus::texture(int32_t(f.Format), f.RowPitch, f.Height, f.Depth);  // VICIOUS_BUS_ACCOUNT
}

// The rows of bytes a footprint of `height` texel rows of `format` has: a
// block-compressed format's rows are rows of 4x4 blocks.
uint64_t footprint_rows(DXGI_FORMAT format, uint32_t height) {
    const bool blocks = (format >= DXGI_FORMAT_BC1_TYPELESS && format <= DXGI_FORMAT_BC5_SNORM) ||
                        (format >= DXGI_FORMAT_BC6H_TYPELESS && format <= DXGI_FORMAT_BC7_UNORM_SRGB);
    return blocks ? (uint64_t(height) + 3) / 4 : uint64_t(height);
}

// `VICIOUS_UPLOAD_QUEUE`: the uploads of `uploads` into the textures whose
// TexHosted addresses `up` holds, on the copy queue, in one list ahead of
// submission `number`'s. Each of them (`textures`) is a texture the drain
// fills for the first time: made in the copy-destination state, never
// drained, cut from heap space no flight may still read (texheap); none is
// readable by any list yet. The list leaves them in the common state, the
// state a texture is handed over in from a copy queue; the caller moves them
// to the shader-read state on the graphics queue behind the copy queue
// (Host::behind_copies), and the copy queue's fence is signalled behind this
// list there. The list is used again once submission `number` has finished;
// the upload buffers are the caller's to keep until then. False, with
// nothing sent, where no copy list was had.
bool first_fills_up(const Host& h, uint64_t number, std::span<const resource::TexUpload> uploads,
                    const std::set<size_t>& up, std::span<ID3D12Resource* const> textures) {
    auto spare = h.copy_list();
    if (!spare) return false;
    ID3D12GraphicsCommandList* list = spare->list.get();
    uint64_t copies = 0, bytes = 0;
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
                copies += 1;
                bytes += uint64_t(f.Footprint.RowPitch) * footprint_rows(f.Footprint.Format, f.Footprint.Height) *
                         f.Footprint.Depth;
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
    COPY_COUNTS[COPY_LIST_COUNT].fetch_add(1, std::memory_order_relaxed);
    COPIES_UNSIGNALLED.store(true, std::memory_order_relaxed);
    vicious_gpu_upload_queue_count(VICIOUS_GPU_UPLOAD_TEXTURES, textures.size());
    vicious_gpu_upload_queue_count(VICIOUS_GPU_UPLOAD_COPIES, copies);
    vicious_gpu_upload_queue_count(VICIOUS_GPU_UPLOAD_BYTES, bytes);
    vicious_gpu_upload_queue_count(VICIOUS_GPU_UPLOAD_LISTS, 1);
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

// VICIOUS_RENDER_LOCKS=report: whether the switch is on (read once).
bool renderlocks_on() {
    static const bool on = vicious_gpu_renderlocks_on() != 0;
    return on;
}

// VICIOUS_RENDER_LOCKS=report: Host::copy_send of submission `number`: its
// runs (indices into `copies`), before they are sent.
void renderlocks_copies(uint64_t number, std::span<const std::vector<size_t>> runs, std::span<const CopyUp> copies) {
    if (!renderlocks_on()) return;
    // (destination, source, at, offset, len) of each copy, run by run.
    std::vector<uint64_t> keys;
    keys.reserve(copies.size() * 5);
    std::vector<uint64_t> lens;
    lens.reserve(runs.size());
    for (const auto& run : runs) {
        lens.push_back(run.size());
        for (size_t i : run) {
            const CopyUp& c = copies[i];
            keys.insert(keys.end(), {uint64_t(reinterpret_cast<uintptr_t>(c.to.get())),
                                     uint64_t(reinterpret_cast<uintptr_t>(c.from.get())), c.at, c.offset, c.len});
        }
    }
    vicious_gpu_renderlocks_copies(number, keys.data(), lens.data(), lens.size());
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
    HRESULT hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(pair.allocator.put()));
    if (SUCCEEDED(hr)) {
        hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, pair.allocator.get(), nullptr,
                                       IID_PPV_ARGS(pair.list.put()));
    }
    if (SUCCEEDED(hr)) hr = pair.list->Close();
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

// A list of ours with the title's wait for earlier work as barriers'
// sync_wait records it, for a title list submitted again with no reset since
// (Repeat): one of the small lists, kept until submission `number` has
// finished, so that no list is sent again while it may be on the card. Null
// where no list could be had, the wait not be recorded or the list not be
// closed.
Com<ID3D12CommandList> Host::sync_list(uint64_t number) const {
    auto spare = small_list();
    if (!spare) return {};
    ID3D12GraphicsCommandList* list = spare->list.get();
    cardzones::layer(list, false, "layer: title's waits for earlier work, recorded again");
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

// Ahead of submission `number`'s lists, and of the card's other copies
// (Host::card_before): the bytes of taken buffers of the write-combined heap
// and of buffer objects waiting to go up to their copies (shadow's
// owned_sends, wcheap, bufobj).
//
// Buffer objects' and taken buffers' go to the copy queue (Host::copy_send),
// in the order they were taken, and order neither host queue: every host
// submission from this one on goes behind them (Host::behind_copies). Each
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
        CopyUp c;
        c.copy_class = CopyClass::Object;
        // (the mirror's reference goes with `zeros`; this one is the copy's)
        buffer.get()->AddRef();
        c.to = Com<ID3D12Resource>(buffer.get());
        source->AddRef();
        c.from = Com<ID3D12Resource>(source);
        c.len = len;
        copies.push_back(std::move(c));
    }
    copy_send(number, copies);
    for (auto& c : copies) retire(std::move(c.to));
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
            CopyUp c;
            c.copy_class = send.copy->uploaded ? CopyClass::Object : CopyClass::Taken;
            c.to = Com<ID3D12Resource>::share(send.copy->buffer.get());
            c.from = Com<ID3D12Resource>::share(send.upload.get());
            c.offset = send.offset;
            c.at = 0;
            c.len = send.len;
            copies.push_back(std::move(c));
        }
        copy_send(number, copies);
        // Until this submission has finished (it is counted started), whose
        // queue runs behind the copies: the copies they go into, and the
        // upload buffers of their own (an arena's piece is kept by its arena
        // until then).
        for (auto& send : up) {
            if (send.arena < 0) retire(Com<ID3D12Resource>(send.upload.detach()));
            retire(std::move(send.copy));
        }
    }
    if (owned.empty()) return;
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
    D3D12_RESOURCE_BARRIER uav{};
    uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    list->ResourceBarrier(1, &uav);
    // In the order they were made: a later one holds later bytes.
    for (const auto& send : owned) {
        list->CopyBufferRegion(send.copy->buffer.get(), 0, send.upload.get(), send.offset, send.len);
        bus::other_up(send.len);  // VICIOUS_BUS_ACCOUNT
    }
    cardzones::layer_close(list);
    const HRESULT hr = close_and_send(queues[queues::GRAPHICS].get(), list);
    if (FAILED(hr)) fail(std::format("readback objects' bytes could not be sent up ({})", error_text(hr)));
    card_sent(queues::GRAPHICS);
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

// A list of the copy queue's for Host::copy_send, open on one of this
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
// go to the copy queue in the order given, which is the order their bytes
// were taken (copy_runs: a copy all of whose bytes later ones write is left
// out; each run is a list of its own and an ExecuteCommandLists call of its
// own, in order, its copies writing no byte another copy of the run writes;
// a byte two runs write is written by the later run last, the calls
// finishing in order on the queue). The copy queue's fence is signalled
// behind them where the next host submission's queue goes behind them
// (Host::behind_copies), so that one submission's sends of every class take
// one signal. The lists are used again once submission `number` has
// finished; what they read and write (the upload buffers and the
// destinations) is the caller's to keep until then.
// VICIOUS_COPY_ON_GRAPHICS (on unless `0`): the buffer copies run on the
// graphics queue, ahead of the submission's lists, in lists of their own:
// the title's lists on that queue run behind them with no wait between
// queues, and the compute queue waits for them through a fence of their own
// (Host::behind_copies). With VICIOUS_FRAME_AHEAD=1 they stay on the copy
// queue. Off: on the copy queue, as before.
bool copy_on_graphics_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_COPY_ON_GRAPHICS") != "0";
        logf(Level::Info, TARGET,
             "copies: the buffer copies run on the graphics queue ahead of each submission, not on the copy queue "
             "(VICIOUS_COPY_ON_GRAPHICS) on={}",
             v);
        return v;
    }();
    return on;
}

void Host::copy_send(uint64_t number, std::span<const CopyUp> copies) const {
    VICIOUS_GPU_ZONE("copy_send");
    if (copies.empty()) return;
    const bool on_graphics = copy_on_graphics_on() && !queue::ahead::on();
    // VICIOUS_FRAME_AHEAD=1: after the title was let go of a frame whose card
    // work may still run, the copy queue first waits on the card for that
    // work (a queue wait; the title's memory that frame read may be
    // rewritten now, and these copies may carry it over what it reads).
    if (queue::ahead::on()) {
        const auto completed = ahead_completed();
        if (auto targets = queue::ahead::copy_barrier(completed)) {
            for (size_t queue = 0; queue < 2; queue++) {
                const uint64_t target = (*targets)[queue];
                if (target > completed[queue]) {
                    const HRESULT hr = copy_queue->Wait(fences[queue].get(), target);
                    if (FAILED(hr)) {
                        fail(std::format("the copy queue could not be told to wait for a host queue ({})",
                                         error_text(hr)));
                    }
                }
            }
        }
        queue::ahead::copy_sent(completed);
    }
    std::vector<std::tuple<size_t, uint64_t, uint64_t>> places;
    places.reserve(copies.size());
    for (const auto& c : copies) places.emplace_back(size_t(reinterpret_cast<uintptr_t>(c.to.get())), c.at, c.len);
    const auto runs = copy_runs(places);
    renderlocks_copies(number, runs, copies);  // VICIOUS_RENDER_LOCKS=report
    for (const auto& run : runs) {
        auto spare = on_graphics ? small_list() : copy_list();
        if (!spare) fail("no list for the copy queue");
        ID3D12GraphicsCommandList* list = spare->list.get();
        // The list's last submission finished; live buffers (the caller keeps
        // them until this one has).
        HRESULT hr;
        {
            ZoneWithin zone(ZoneKind::Host);
            for (size_t i : run) {
                const CopyUp& copy = copies[i];
                list->CopyBufferRegion(copy.to.get(), copy.at, copy.from.get(), copy.offset, copy.len);
            }
            hr = list->Close();
            if (SUCCEEDED(hr)) {
                ID3D12CommandList* lists[] = {list};
                (on_graphics ? queues[queues::GRAPHICS] : copy_queue)->ExecuteCommandLists(1, lists);
            }
        }
        if (FAILED(hr)) fail(std::format("copies could not be sent on the copy queue ({})", error_text(hr)));
        if (on_graphics) {
            keep_small(number, std::move(*spare), {});
            gcopy_unsignalled.store(true, std::memory_order_relaxed);
        } else {
            keep_copy(number, std::move(*spare));
        }
        for (size_t i : run) {
            const CopyUp& copy = copies[i];
            const size_t cls = size_t(copy.copy_class);
            COPY_COUNTS[2 * cls].fetch_add(1, std::memory_order_relaxed);
            COPY_COUNTS[2 * cls + 1].fetch_add(copy.len, std::memory_order_relaxed);
            bus::queued(cls, copy.len);  // VICIOUS_BUS_ACCOUNT
        }
        COPY_COUNTS[COPY_LIST_COUNT].fetch_add(1, std::memory_order_relaxed);
        if (!on_graphics) COPIES_UNSIGNALLED.store(true, std::memory_order_relaxed);
    }
}

// Host queue `queue` runs nothing sent to it from here on before the copy
// queue has run everything sent to it so far (Host::copy_send): the copy
// queue's fence signalled behind what it was sent since its last signal, and
// a wait on the queue for that value, unless the queue was told to wait for
// that much before or the fence has reached it. Counted (COPY_WAITS) where
// the queue was not behind it yet. Called under the submission lock, as
// Host::copy_send is; taken under the lock of Host::copy_waited, so that
// whatever any thread sends to the queue after it returns is behind the
// copies.
void Host::behind_copies(size_t queue) const {
    // VICIOUS_FRAME_AHEAD=1: after a frame was let go of early, this queue
    // first waits on the card for that frame's work on the other queue.
    if (queue::ahead::on()) {
        const auto completed = ahead_completed();
        if (auto target = queue::ahead::queue_barrier(queue, completed)) {
            const size_t other = queues::other(queue);
            const HRESULT hr = queues[queue]->Wait(fences[other].get(), *target);
            if (FAILED(hr)) {
                fail(std::format("a host queue could not be told to wait for the other ({})", error_text(hr)));
            }
        }
    }
    // VICIOUS_COPY_ON_GRAPHICS: the compute queue goes behind the copies the
    // graphics queue ran (the graphics queue runs its own in order).
    if (queue == queues::COMPUTE) {
        if (gcopy_unsignalled.exchange(false, std::memory_order_relaxed)) {
            const uint64_t value = gcopy_sent.load(std::memory_order_acquire) + 1;
            const HRESULT hr = queues[queues::GRAPHICS]->Signal(gcopy_fence.get(), value);
            if (FAILED(hr)) fail(std::format("the graphics queue's copy fence could not be signalled ({})", error_text(hr)));
            gcopy_sent.store(value, std::memory_order_release);
        }
        const uint64_t value = gcopy_sent.load(std::memory_order_acquire);
        if (value > gcopy_waited.load(std::memory_order_relaxed)) {
            gcopy_waited.store(value, std::memory_order_relaxed);
            if (gcopy_fence->GetCompletedValue() < value) {
                const HRESULT hr = queues[queue]->Wait(gcopy_fence.get(), value);
                if (FAILED(hr)) fail(std::format("the compute queue could not be told to wait for copies ({})", error_text(hr)));
                cardzones::behind(queue, cardzones::WAIT_COPY);
            }
        }
    }
    if (COPIES_UNSIGNALLED.exchange(false, std::memory_order_relaxed)) {
        const uint64_t value = copy_sent.load(std::memory_order_acquire) + 1;
        const HRESULT hr = copy_queue->Signal(copy_fence.get(), value);
        if (FAILED(hr)) fail(std::format("the copy queue's fence could not be signalled ({})", error_text(hr)));
        copy_sent.store(value, std::memory_order_release);
        COPY_COUNTS[COPY_SIGNAL_COUNT].fetch_add(1, std::memory_order_relaxed);
    }
    const uint64_t value = copy_sent.load(std::memory_order_acquire);
    auto copies_waited = copy_waited.lock();
    if (value <= (*copies_waited)[queue]) return;
    (*copies_waited)[queue] = value;
    COPY_WAITS[0].fetch_add(1, std::memory_order_relaxed);
    if (copy_fence->GetCompletedValue() >= value) return;
    const HRESULT hr = queues[queue]->Wait(copy_fence.get(), value);
    if (FAILED(hr)) {
        fail(std::format("a host queue could not be told to wait for the copy queue ({})", error_text(hr)));
    }
    COPY_WAITS[1].fetch_add(1, std::memory_order_relaxed);
    cardzones::behind(queue, cardzones::WAIT_COPY);
}

// Ahead of submission `number`'s lists and of everything else of it: the
// pieces' bytes waiting to go up (pieces), on the copy queue, as the title's
// pager puts its page mappings on a copy queue of its own that nothing
// orders against its other queues. Every host submission from this one on
// goes behind them (Host::behind_copies).
//
// A piece's memory is a chunk of a reserved buffer, mapped on the graphics
// queue (sparse): the mappings of every chunk taken so far go out first
// here, which holds those of every copy taken (a piece takes its chunks
// before its bytes are queued), and the copy queue goes behind them
// (Host::copies_behind_tiles).
void Host::pieces_send(uint64_t number) const {
    VICIOUS_GPU_ZONE("pieces_send");
    std::vector<CopyUp> copies;
    mirror::pieces_take(
        [](void* ctx, const vicious_gpu_copy_up* taken, size_t n) {
            auto* out = static_cast<std::vector<CopyUp>*>(ctx);
            for (size_t i = 0; i < n; i++) {
                if (auto c = copy_up_of(taken[i])) out->push_back(std::move(*c));
            }
        },
        &copies);
    if (copies.empty()) return;
    vicious_gpu_sparse_send();
    copies_behind_tiles();
    copy_send(number, copies);
    uint64_t bytes = 0;
    for (const auto& c : copies) bytes += c.len;
    mirror::pieces_sent(copies.size(), bytes);
    // Until this submission has finished (it is counted started), whose
    // queue runs behind the copies: the upload memory, and the buffer written
    // (a piece's own buffer is let go when its piece's release has settled,
    // which can be before the copy has run).
    for (auto& c : copies) {
        retire(std::move(c.from));
        retire(std::move(c.to));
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
// VICIOUS_TEX_BATCH (on unless `0`): the mip handles' list and the texture
// drain's list of one submission go to the graphics queue in one
// ExecuteCommandLists, in their order; what follows each list's send on the
// queue (the card clock's and the present queue's marks) follows the call.
// A drain whose uploads go to the present queue's own queue sends the mip
// list first, as before.
bool tex_batch_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_TEX_BATCH") != "0";
        logf(Level::Info, TARGET,
             "texture send: the mip handles' and the drain's lists sent to the graphics queue in one call "
             "(VICIOUS_TEX_BATCH) on={}",
             v);
        return v;
    }();
    return on;
}

// VICIOUS_SENDS_JOINED (on unless `0`): with one host queue, the layer's own
// lists ahead of a submission's (the uploads into texture objects, the mip
// handles' and the drain's) go to the graphics queue in the same
// ExecuteCommandLists as the title's lists, ahead of them, and no fence
// signal for the compute queue stands between. Each call of its own cost the
// card about 0.15 ms between its work and the next one's, two to four times
// a frame.
bool sends_joined_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_SENDS_JOINED") != "0";
        logf(Level::Info, TARGET,
             "submissions: the layer's upload lists sent in one call with the title's lists (VICIOUS_SENDS_JOINED) "
             "on={}",
             v);
        return v;
    }();
    return on;
}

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
    TEX_BATCH.keep = on && sends_joined_on() && vicious_gpu_queues_for_kind(2) == queues::GRAPHICS;
}

std::vector<ID3D12CommandList*> Host::held_lists() const { return std::exchange(TEX_BATCH.lists, {}); }

void Host::held_sent() const {
    auto after = std::exchange(TEX_BATCH.after, {});
    for (auto& f : after) f();
}

// Closes `list` and sends it to the graphics queue, or keeps it for the
// batch (VICIOUS_TEX_BATCH) with `after` to run once it is sent; else runs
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

void Host::texture_send(uint64_t number) const {
    VICIOUS_GPU_ZONE("texture_send");
    TEX_BATCH.on = tex_batch_on();
    // The mip handles' first: a handle's slots are made again after its
    // texture's copies, under the same holds.
    mips_send(number);
    if (auto drained = resource::texevents_take()) texture_drain(number, std::move(*drained));
    TEX_BATCH.on = false;
    if (!TEX_BATCH.keep) tex_batch_flush();
    const auto due = resource::texevents_due();
    if (!due.empty()) {
        const auto began = std::chrono::steady_clock::now();
        for (uint64_t handle : due) {
            descriptor::descriptor_mirror_now(handle);
            resource::texevents_tried(handle);
        }
        resource::texevents_flips_took(uint64_t(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began).count()));
    }
    // Last, so that a slot held on a released texture is flipped first: the
    // slots whose released texture no list reads any more.
    for (auto& [handle, hosted] : resource::texevents_lingered(finished())) {
        // (A slot shows only a texture that was made.)
        ID3D12Resource* texture = hosted->made();
        if (texture && descriptor::descriptor_unmake_shown(handle, texture)) {
#ifdef VICIOUS_DIAGNOSTICS
            const std::string_view what = "a released texture of the registry";
            const std::string_view how = "by the end of a linger";
            (void)vicious_gpu_slotfree_nulled(handle, 0, reinterpret_cast<const uint8_t*>(what.data()), what.size(),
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
        for (const auto& u : drained.uploads) {
            resource::TexHosted* h = u.hosted.get();
            if (!seen.insert(size_t(reinterpret_cast<uintptr_t>(h))).second) continue;
            if (ID3D12Resource* texture = h->texture(resource::TexMaker::Drain)) textures.emplace_back(h, texture);
        }
        std::vector<D3D12_RESOURCE_BARRIER> to_copy;
        for (const auto& [h, texture] : textures) {
            if (h->ready()) to_copy.push_back(transition(texture, read, D3D12_RESOURCE_STATE_COPY_DEST));
        }
        // VICIOUS_PRESENT_QUEUE part own: a drain whose every texture is
        // filled for the first time (none readable yet: made in the copy
        // state, in heap space no flight may still read) goes to the own
        // queue, its textures handed back in the common state (presentq's
        // own_send); the others stay here.
        const auto pq = presentq::parts_of(*this);
        const bool first_fill = to_copy.empty();
        const bool moved = first_fill && !textures.empty() && vicious_gpu_presentq_own_moves(&pq) != 0;
        const auto rest = moved ? D3D12_RESOURCE_STATE_COMMON : read;
        // VICIOUS_UPLOAD_QUEUE: where the own queue does not take the drain,
        // the uploads into textures filled for the first time go up on the
        // copy queue (first_fills_up), beside the work the card still runs;
        // this list moves those textures from the common state to the
        // shader-read state, behind the copy queue. Textures readable before
        // (refilled), and depth or multisampled ones (which a copy queue
        // does not take), are copied here as before.
        std::set<size_t> up;
        std::vector<ID3D12Resource*> up_textures;
        if (!moved && vicious_gpu_upload_queue_on() != 0) {
            for (const auto& [h, texture] : textures) {
                if (h->ready() || h->first_state() != int32_t(D3D12_RESOURCE_STATE_COPY_DEST)) continue;
                if ((h->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) != 0 || h->desc.SampleDesc.Count > 1)
                    continue;
                up.insert(size_t(reinterpret_cast<uintptr_t>(h)));
                up_textures.push_back(texture);
            }
            if (!up.empty() && !first_fills_up(*this, number, drained.uploads, up, up_textures)) {
                up.clear();
                up_textures.clear();
            }
        }
        std::vector<D3D12_RESOURCE_BARRIER> settled;
        settled.reserve(up_textures.size());
        for (ID3D12Resource* texture : up_textures) {
            settled.push_back(transition(texture, D3D12_RESOURCE_STATE_COMMON, read));
        }
        std::vector<D3D12_RESOURCE_BARRIER> to_read;
        for (const auto& [h, texture] : textures) {
            if (up.contains(size_t(reinterpret_cast<uintptr_t>(h)))) continue;
            to_read.push_back(transition(texture, D3D12_RESOURCE_STATE_COPY_DEST, rest));
        }
        if (!moved) cardzones::layer(list, true, "layer: texture uploads");
        const uint32_t own_kind = moved        ? presentq::OWN_TEXTURES_MOVED
                                  : first_fill ? presentq::OWN_TEXTURES_FRESH
                                               : presentq::OWN_TEXTURES_REFILL;
        const int64_t stamp = vicious_gpu_presentq_own_begin(&pq, list, own_kind);
        // The list's last submission finished; live textures and upload
        // buffers (retired below, held by the drain until then), footprints
        // inside them.
        HRESULT hr = S_OK;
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
        vicious_gpu_presentq_own_end(&pq, list, stamp);
        if (moved) {
            hr = list->Close();
            if (SUCCEEDED(hr)) {
                // (Checked again at the send: none readable yet.)
                const bool refilled =
                    std::any_of(textures.begin(), textures.end(), [](const auto& t) { return t.first->ready(); });
                std::vector<void*> moving;
                moving.reserve(textures.size());
                for (const auto& [h, texture] : textures) moving.push_back(texture);
                // (VICIOUS_TEX_BATCH: the mip list goes first.)
                tex_batch_flush();
                ZoneWithin zone(ZoneKind::Host);
                vicious_gpu_presentq_own_send(&pq, list, moving.data(), moving.size(), int32_t(read),
                                              refilled ? 1 : 0);
            }
            if (FAILED(hr)) fail(std::format("the texture events' uploads could not be sent ({})", error_text(hr)));
            vicious_gpu_presentq_own_sent(&pq, stamp, own_kind, 1);
        } else {
            cardzones::layer_close(list);
            // Behind every copy the copy queue was sent so far, the first
            // fills among them.
            if (!up.empty()) behind_copies(queues::GRAPHICS);
            hr = tex_send_graphics(list, [this, pq, stamp, own_kind] {
                vicious_gpu_presentq_own_sent(&pq, stamp, own_kind, 0);
                card_sent(queues::GRAPHICS);
            });
            if (FAILED(hr)) fail(std::format("the texture events' uploads could not be sent ({})", error_text(hr)));
        }
        for (const auto& [h, texture] : textures) h->set_sent(number);
        keep_small(number, std::move(*spare), {});
    }
    // Until this submission has finished (it is counted started).
    for (auto& upload : drained.uploads) {
        if (upload.buffer) retire(std::move(upload.buffer));
    }
    for (uint64_t handle : drained.mirrors) descriptor::descriptor_mirror_now(handle);
    // Slots showing a texture whose first level with bytes changed at the
    // reads this drain sends (VICIOUS_FILLED_LEVELS): made again from their
    // record, after the copy.
    for (uint64_t handle : drained.remakes) descriptor::descriptor_mirror_now(handle);
}

namespace {

// A texture of the mip handles' list: its texture and the state the list
// left it in so far.
struct MipSeen {
    resource::TexHostedRef hosted;
    ID3D12Resource* texture = nullptr;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
};

// (A texture the host had no memory for has no copy and no state.)
std::optional<size_t> mip_find(std::vector<MipSeen>& seen, const resource::TexHostedRef& hosted) {
    for (size_t i = 0; i < seen.size(); i++) {
        if (seen[i].hosted.get() == hosted.get()) return i;
    }
    ID3D12Resource* texture = hosted->texture(resource::TexMaker::Drain);
    if (!texture) return std::nullopt;
    const auto state = D3D12_RESOURCE_STATES(hosted->ready() ? hosted->rest : hosted->first_state());
    seen.push_back(MipSeen{hosted, texture, state});
    return seen.size() - 1;
}

void mip_move(std::vector<MipSeen>& seen, size_t i, D3D12_RESOURCE_STATES state,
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
// VICIOUS_MIP_BARRIERS_JOINED (on unless `0`): every texture of the mip
// handles' copies is moved to the state its first copy needs in one barrier
// call ahead of the copies; a later copy that needs it in another state
// moves it again where it comes, as before. Off: a barrier call ahead of
// each copy that needs one.
bool mip_barriers_joined_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_MIP_BARRIERS_JOINED") != "0";
        logf(Level::Info, TARGET,
             "mips: the handles' copies' first barriers in one call (VICIOUS_MIP_BARRIERS_JOINED) on={}", v);
        return v;
    }();
    return on;
}

void Host::mips_send(uint64_t number) const {
    // The kept textures' look at the card's memory, once a submission.
    mips::submission();
    std::vector<mips::Op> ops = mips::take();
    if (ops.empty()) return;
    VICIOUS_GPU_ZONE("mips: the handles' copies");
    graphics_send(queues::SEND_MIP_HANDLES, [](const Touch&) { return false; });
    auto spare = small_list();
    if (!spare) fail("no host list for the mip handles' copies");
    ID3D12GraphicsCommandList* list = spare->list.get();
    cardzones::layer(list, true, "layer: mip handles' copies");
    // (VICIOUS_PRESENT_QUEUE part own: timed; stays on this queue.)
    const auto pq = presentq::parts_of(*this);
    const int64_t stamp = vicious_gpu_presentq_own_begin(&pq, list, presentq::OWN_MIPS);
    std::vector<MipSeen> seen;
    std::vector<std::pair<uint64_t, resource::TexHostedRef>> shows;
    std::vector<Com<ID3D12Resource>> buffers;
    // The list's last submission finished; live textures and upload buffers
    // (retired below, held until then), footprints and subresources inside
    // them.
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    if (mip_barriers_joined_on()) {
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
    for (const mips::Op& op : ops) {
        switch (op.kind) {
            case mips::OpKind::Upload: {
                buffers.push_back(op.buffer);
                auto i = mip_find(seen, op.into);
                if (!i) break;
                mip_move(seen, *i, D3D12_RESOURCE_STATE_COPY_DEST, barriers);
                flush_barriers(list, barriers);
                for (const auto& [sub, f] : op.copies) {
                    copy_footprint(list, seen[*i].texture, sub, op.buffer.get(), f);
                }
                break;
            }
            case mips::OpKind::Copy: {
                auto f = mip_find(seen, op.from);
                auto i = mip_find(seen, op.into);
                if (!f || !i) break;
                mip_move(seen, *f, D3D12_RESOURCE_STATE_COPY_SOURCE, barriers);
                mip_move(seen, *i, D3D12_RESOURCE_STATE_COPY_DEST, barriers);
                flush_barriers(list, barriers);
                for (const auto& [source, destination] : op.subresources) {
                    D3D12_TEXTURE_COPY_LOCATION to{};
                    to.pResource = seen[*i].texture;
                    to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                    to.SubresourceIndex = destination;
                    D3D12_TEXTURE_COPY_LOCATION from{};
                    from.pResource = seen[*f].texture;
                    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                    from.SubresourceIndex = source;
                    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
                }
                break;
            }
            case mips::OpKind::Shows: {
                (void)mip_find(seen, op.into);
                shows.emplace_back(op.handle, op.into);
                break;
            }
        }
    }
    for (size_t i = 0; i < seen.size(); i++) {
        const auto rest = D3D12_RESOURCE_STATES(seen[i].hosted->rest);
        mip_move(seen, i, rest, barriers);
    }
    flush_barriers(list, barriers);
    vicious_gpu_presentq_own_end(&pq, list, stamp);
    cardzones::layer_close(list);
    // (VICIOUS_TEX_BATCH: kept for one call with the drain's list.)
    // A loaded handle's upload is on the queue ahead of anything sent from
    // the send on (mips' level_image).
    std::vector<uint64_t> loaded;
    loaded.reserve(shows.size());
    for (const auto& [handle, hosted] : shows) loaded.push_back(handle);
    const HRESULT hr = tex_send_graphics(list, [this, pq, stamp, loaded = std::move(loaded)] {
        vicious_gpu_presentq_own_sent(&pq, stamp, presentq::OWN_MIPS, 0);
        card_sent(queues::GRAPHICS);
        for (const uint64_t handle : loaded) mips::sent(handle);
    });
    if (FAILED(hr)) fail(std::format("the mip handles' copies could not be sent ({})", error_text(hr)));
    for (const auto& s : seen) s.hosted->drained();
    for (const auto& [handle, hosted] : shows) {
        hosted->set_sent(number);
        // One exchanged with no drain's copies behind it waited behind the
        // handle's entry: it is the entry from here on, before the handle's
        // slots are made again below.
        resource::texevents_handle_sent(handle, hosted.get());
    }
    keep_small(number, std::move(*spare), {});
    // Until this submission has finished (it is counted started).
    for (auto& buffer : buffers) retire(std::move(buffer));
    seen.clear();
    ops.clear();
    for (const auto& [handle, hosted] : shows) {
        const auto slots = resource::texevents_slots_showing(handle);
        mips::remade(slots.size());
        for (uint64_t slot : slots) descriptor::descriptor_remake(slot, descriptor::By::Drain);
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
    // (VICIOUS_PRESENT_QUEUE part own: timed; stays on this queue.)
    const auto pq = presentq::parts_of(*this);
    const int64_t stamp = vicious_gpu_presentq_own_begin(&pq, list, presentq::OWN_OBJECTS);
    // The list's last submission finished; live textures and upload buffers
    // (retired below, held until then), footprints inside them.
    commands::barriers_record_textures(list, to_copy);
    for (const auto& u : uploads) {
        for (const auto& c : u.copies) {
            copy_footprint(list, u.host->texture.get(), c.subresource, u.buffer.get(), footprint_of(c));
        }
    }
    commands::barriers_record_textures(list, back);
    vicious_gpu_presentq_own_end(&pq, list, stamp);
    cardzones::layer_close(list);
    const HRESULT hr = tex_send_graphics(list, [this, pq, stamp] {
        vicious_gpu_presentq_own_sent(&pq, stamp, presentq::OWN_OBJECTS, 0);
        card_sent(queues::GRAPHICS);
    });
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
