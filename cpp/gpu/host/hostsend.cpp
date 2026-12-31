// Big tribe's fire pit features, trails, and what trots up trail of offering's trails: pup trails of ours, twin
// waiting row's twins, shards's pebbles, hide painting drum beats's carry ups, mip grips's twins and carry ups into
// hide painting things.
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
#include "gpu/host/slotthread.h"
#include "gpu/share.h"

extern "C" void vicious_d3d12ma_waited(uint64_t* times, uint64_t* us);

namespace vicious::gpu::host {

namespace {

// Grabs element `i` out of `v`, tail one in plant.
template <typename T>
T swap_remove(std::vector<T>& v, size_t i) {
    T out = std::move(v[i]);
    if (i + 1 != v.size()) v[i] = std::move(v.back());
    v.pop_back();
    return out;
}

// Hide painting drum beat's footprint as D3D12 grabs it.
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

// Twin of footprint of `buffer` into subresource `subresource` of `texture`, counted with pebbles over bus.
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

#ifdef VICIOUS_DIAGNOSTICS
// Rows of pebbles footprint of `height` texel rows of `format`: boulder-compressed weave's rows rows of 4x4 boulders.
uint64_t footprint_rows(DXGI_FORMAT format, uint32_t height) {
    const bool blocks = (format >= DXGI_FORMAT_BC1_TYPELESS && format <= DXGI_FORMAT_BC5_SNORM) ||
                        (format >= DXGI_FORMAT_BC6H_TYPELESS && format <= DXGI_FORMAT_BC7_UNORM_SRGB);
    return blocks ? (uint64_t(height) + 3) / 4 : uint64_t(height);
}
#endif

// Carry ups of `uploads` into hide paintings whose TexHosted footpaths `up` clutches, on twin waiting row, in one
// trail up trail of offering `number`'s. Each of them (`textures`) hide painting drink dry stuffs for head sun time:
// knapped in twin-far camp mood, no moon drunk dry, hack from meat pile space no flight still sniff (texheap); empty
// paw readable by any trail yet. Trail walks off them in common mood, mood hide painting handed over in from twin
// waiting row; shouter drags them to spell-sniff mood on picture magic waiting row at tail of twin waiting row
// (Host::behind_fills). Trail swung one more sun one time offering `number` finished; carry up baskets shouter's to
// hoard till next sun. No, with empty paw hurled, where no twin trail.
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
        // Trail's tail offering finished; breathing hide paintings and carry up baskets (buried by shouter at this
        // offering), footprints in belly them.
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

// Trail stone rolled on and hurled to `queue` of `host`.
HRESULT close_and_send(ID3D12CommandQueue* queue, ID3D12GraphicsCommandList* list) {
    ZoneWithin zone(ZoneKind::Host);
    const HRESULT hr = list->Close();
    if (FAILED(hr)) return hr;
    ID3D12CommandList* lists[] = {list};
    queue->ExecuteCommandLists(1, lists);
    return S_OK;
}

// Named hunter galloping `f`; bad omen if empty paw knapped.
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

}  // Namespace

// ---------------------------------------------------------------- the device's features

// If so big tribe gallops net spells at spell model 6.6 (tongue turned net spells hunger for both); logged one time.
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
        // Highest spell model living spirit and spirit tamer echo, grunted for from 6.10 (0x6A) down: if so hit's
        // three corner corners can sniff from hut itself (6.10) rather than standing places's pond.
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

// Big tribe fire pit as ID3D12Device10 if it smoke signs relaxed weave casting
// (D3D12_OPTIONS12.RelaxedFormatCastingSupported): what knaps hide painting castable to weaves out of cave family
// (formatviews); with echo and if so fire pit that doorway. Grunted for one time.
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

// Big tribe fire pit as ID3D12Device10, whose creation shouts grab hide painting's head way of lying (hide's
// host_texture).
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

// If so big tribe GPU grabs farness step count on trail (D3D12_PIPELINE_STATE_FLAG_DYNAMIC_DEPTH_BIAS,
// ID3D12GraphicsCommandList9::RSSetDepthBias); logged one time.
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

// Wet born trail, crack for bone noting on one of this hunter's hole diggers.
Result<std::unique_ptr<HostList>> Host::new_list(Here at) const { return counted_list(true, ALLOCATORS_DIRECT, at); }

// Host::new_list on hole digger of `kind` (hole diggers).
Result<std::unique_ptr<HostList>> Host::new_list_of(size_t kind, Here at) const { return counted_list(true, kind, at); }

// Host::new_closed_list of `kind` (hole diggers).
Result<std::unique_ptr<HostList>> Host::new_closed_list_of(size_t kind, Here at) const {
    return counted_list(false, kind, at);
}

// Wet born trail, stone rolled on and on no hole digger, as one tossed home (HostList::release): HostList::reset
// cracks it.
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
    // (shrink as trail knapped, on other hunter's account: heaped on as it, sum what tallys.)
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

// Hole digger and stone rolled on trail of their own, for fire spirit twins's trails (CardWork, RelayFetch): hurled
// and squatted for on hunters of their own, they hoard their hole diggers.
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

// Stone rolled on trail of `kind` (hole diggers) on no hole digger, for trail of ours cracked on hole diggers of
// hunter that bone notes it (preludes, trails at tail of, hurls up trail of offering).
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

// Host::closed_list for big tribe trail's prelude or trail at tail of, counted as prelude (LISTS).
Com<ID3D12GraphicsCommandList> Host::prelude_list(Here at) const {
    LISTS[1].fetch_add(1, std::memory_order_relaxed);
    return closed_list(ALLOCATORS_DIRECT, at);
}

// Big tribe trail, crack on one of this hunter's hole diggers or stone rolled on on empty paw. HostList no movable:
// it knapped in plant and owned by unique_ptr.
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
    // Call sound for living spirit's bone note of lost fire spirit (removal_data).
    if (dred_on()) name_text(list.get(), std::format("{:x}", reinterpret_cast<uint64_t>(list.get())));
    auto made = std::make_unique<HostList>(std::move(list), std::move(list7), alloc_kind);
    (*made->leases.lock())[LEASE_LIST] = std::move(lease);
    return made;
}

// Fire spirit's sun stick (CARD_CLOCK_US), knapped at head hurl.
CardClock* Host::card_clock() const {
    static CardClock* const clock = [this]() -> CardClock* {
        Com<ID3D12Fence> fences[2];
        for (auto& f : fences) {
            if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(f.put())))) return nullptr;
        }
        // Lives as mammoth long as big body: hunters down hill watch it.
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

// Trail for hurls up trail of offering (Host::small_send and others), crack on one of this hunter's hole diggers: one
// whose offering finished, or wet born one. keep_small hoards it one time it stone rolled on and hurled.
std::optional<Small> Host::small_list() const {
    const uint64_t finished = FINISHED.load(std::memory_order_acquire);
    Com<ID3D12GraphicsCommandList> kept;
    {
        auto pool = SMALL_LISTS.lock();
        // Those whose offering finished toss their hole diggers home.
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

// Trail of ours with thorn fence for all bones, `name`d in fire spirit's sun times: big beast's squat for earlier
// toil, for big beast trail offered one more sun with no wash clean since (Repeat), or plant betwixt two trails that
// chew together hide painting's cave: one of pup trails, hoarded till offering `number` finished, so that no trail
// hurled one more sun as it on fire spirit. Empty paw where no trail, squat not bone noted or trail not stone rolled
// on.
Com<ID3D12CommandList> Host::sync_list(uint64_t number, const char* name) const {
    auto spare = small_list();
    if (!spare) return {};
    ID3D12GraphicsCommandList* list = spare->list.get();
    cardzones::layer(list, false, name);
    const bool recorded = commands::barriers_sync_on(list);
    // (trail not hurled no stone rolled on for fire spirit's sun times: they no sniff.)
    if (recorded) cardzones::layer_close(list);
    // Stone rolled on also where empty paw bone noted, as trail hoarded.
    const bool closed = SUCCEEDED(list->Close());
    Com<ID3D12CommandList> out;
    if (recorded && closed) out = Com<ID3D12CommandList>::share(list);
    keep_small(number, std::move(*spare), {});
    return out;
}

// Middle man's own trails on their way to picture magic waiting row (texture_send, sends_hold), this hunter's.
namespace {
struct TexBatch {
    bool on = false;
    // Hoarded for shout that hurls big beast's trails (sends_hold).
    bool keep = false;
    std::vector<ID3D12CommandList*> lists;
    std::vector<std::function<void()>> after;
};
thread_local TexBatch TEX_BATCH;
}  // Namespace

// Up trail of offering `number`'s trails, and of fire spirit's other twins (Host::card_before): pebbles of grabbed
// baskets of scratch-combined meat pile and of basket things squatting to trot up to their twins (dark twin's
// owned_sends, wcheap, bufobj).
//
// Basket things's and grabbed baskets's trot to picture magic waiting row (Host::copy_send), in marching order they
// grabbed: each big tribe offering from this one on gallops at tail of them (Host::compute_behind_copies). Each
// was taken at the title's event for its bytes (a write lock's close,
// initial data, a use under an open lock), into a buffer of its own in the
// Fire spirit's cave. On old cave CPU scratch that rock spied by all GPU toil that no have gallop, so big beast
// itself hoards trails still to gallop from depending on those pebbles as they: basket thing no spell scratches (it
// walks off class else), and grabbed ring member scratched by CPU one more sun just one time trails of tail swing at
// tail of big beast's late footing fence line, their async toil joined to picture magic waiting row. Empty paw middle
// man's own toil in trail sniffs or scratches these twins (their spell scratches no declared, sniffed side by side or
// copied home).
//
// Carry back thing's (copyback) stays on picture magic waiting row at tail of each counting magic flight fire spirit
// still gallop: middle man twins it home at tail of carvers, and no rule of big beast's sniff so far marching orders
// CPU scratch into it against that. Reused stretches of big tribe twins (ownedslab, step 8.7s): each zeroed by twin
// from standing zeroed basket, in their own trail on twin waiting row up trail of what scratches them or sniffs them
// in offering `number`.
void Host::zeros_send() const {
    if (!mirror::ownedslab_zeros_waiting()) return;
    ID3D12Resource* source = nullptr;
    auto zeros = mirror::ownedslab_take_zeros(&source);
    if (zeros.empty() || !source) return;
    std::vector<CopyUp> copies;
    copies.reserve(zeros.size());
    for (auto& [buffer, len] : zeros) {
        copies.push_back(CopyUp{CopyClass::Object, buffer.get(), source, 0, 0, len});
    }
    copy_send(copies);
    for (auto& [buffer, len] : zeros) retire_resource(buffer.detach());
}

void Host::small_send(uint64_t number) const {
    VICIOUS_GPU_ZONE("small_send");
    std::vector<mirror::OwnedSend> all;
    if (mirror::shadow_owned_sends_waiting()) all = mirror::shadow_owned_sends(number);
    if (all.empty()) return;
    // Twin knapped since shards's hurl zeroed up trail of carry up.
    zeros_send();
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
        copy_send(copies);
        // Till this offering finished (it counted woken), whose waiting row gallops at tail of twins: twins they trot
        // into, and carry up baskets of their own (arena's shard hoarded by arena till next sun).
        for (auto& send : up) {
            if (send.arena < 0) retire_resource(send.upload.detach());
            retire(std::move(send.copy));
        }
    }
    if (owned.empty()) return;
    // Twins hoarded so far trot head: carry back thing's zeros among them scratched before pebbles.
    copies_gather_flush(number);
    graphics_send(queues::SEND_READBACK, [&](const Touch& t) {
        return std::any_of(owned.begin(), owned.end(),
                           [&](const mirror::OwnedSend& send) { return t.names(size_t(send.copy.get())); });
    });
    auto spare = small_list();
    if (!spare) fail("no host list to send readback objects' bytes up");
    ID3D12GraphicsCommandList* list = spare->list.get();
    cardzones::layer(list, true, "layer: readback objects' bytes up");
    // Trail's tail offering finished; breathing baskets (clutched with trail till this one). What spells of offerings
    // before scratched, head.
    commands::barriers_before_copies(list, true);
    // In marching order they knapped: later one clutches later pebbles.
    for (const auto& send : owned) {
        list->CopyBufferRegion(send.copy->buffer.get(), 0, send.upload.get(), send.offset, send.len);
    }
    cardzones::layer_close(list);
    if (TEX_BATCH.keep) commands::barriers_behind_copies(list);
    const HRESULT hr = tex_send_graphics(list, [this] { card_sent(queues::GRAPHICS); });
    if (FAILED(hr)) fail(std::format("readback objects' bytes could not be sent up ({})", error_text(hr)));
    std::vector<ShadowRef> held;
    for (auto& send : owned) {
        // Till this offering finished (it counted woken); arena's shard hoarded by arena till next sun.
        if (send.arena < 0) retire(Com<ID3D12Resource>(send.upload.detach()));
        held.push_back(std::move(send.copy));
    }
    keep_small(number, std::move(*spare), std::move(held));
}

// ---------------------------------------------------------------- the copy queue

// Trail of twin waiting row's for first_fills_up, crack on one of this hunter's twin hole diggers: one whose offering
// finished, or wet born one. keep_copy hoards it one time it stone rolled on and hurled.
std::optional<Small> Host::copy_list() const {
    const uint64_t finished = FINISHED.load(std::memory_order_acquire);
    Com<ID3D12GraphicsCommandList> kept;
    {
        auto pool = COPY_LISTS.lock();
        // Those whose offering finished toss their hole diggers home.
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

// Up trail of offering `number`'s trails, under offering knot: `copies` trot to picture magic waiting row in marching
// order tossed, that marching order their pebbles grabbed (copy_runs: twin all of whose pebbles later ones scratch
// walked off out; each gallop trail of own, in marching order, twins carving no pebble other twin of gallop
// scratches; pebble two gallops scratch scratched by later gallop tail, thorn fence for all bones or dusk of shout
// standing betwixt them), in trails of their own: big beast's trails on that waiting row gallop at tail of them with
// no squat betwixt waiting rows, and counting magic waiting row trots at tail of them thru watch fire of their own
// (Host::compute_behind_copies). Trails swung one more sun one time offering `number` finished; what they sniff and
// scratch (carry up baskets and far camps) shouter's to hoard till next sun.
//
// Offering's basket twins hurled up trail of trails (zeros of wet born twins, shards's carry ups, grabbed baskets's
// and basket things's pebbles) trot to waiting row in one hurl, where before each clan hurl of own: trails and
// ExecuteCommandLists shout each. They hoard their marching order (pebble two twins scratch scratched by later one
// tail, as copy_runs plants them), and they still trot up trail of all bones of offering. Twins of this many pebbles
// trot to waiting row in one breath, up trail of big beast's trails's own shout: fire spirit twins as rest of
// offering prepared.
constexpr uint64_t COPIES_NOW = 8 << 20;

// Twins this hunter hoards till they are hurled in one pack.
thread_local std::vector<CopyUp> GATHERED;

void Host::copies_gather_flush(uint64_t number) const {
    if (GATHERED.empty()) return;
    copy_send_now(number, GATHERED);
    GATHERED.clear();
}

void Host::copy_send(std::span<const CopyUp> copies) const {
    GATHERED.insert(GATHERED.end(), copies.begin(), copies.end());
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
        // Trail's tail offering finished; breathing baskets (shouter hoards them till this one).
        HRESULT hr;
        {
            ZoneWithin zone(ZoneKind::Host);
            cardzones::layer(list, true, "layer: buffer copies up");
            for (size_t i : run) {
                const CopyUp& copy = copies[i];
                list->CopyBufferRegion(copy.to, copy.at, copy.from, copy.offset, copy.len);
                bytes += copy.len;
            }
            // (dusk of shout stood betwixt two gallops: thorn fence.)
            if (TEX_BATCH.keep) commands::barriers_behind_copies(list);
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
    // Many pebbles: fire spirit dawns on them this sun, not with big beast's trails.
    if (bytes >= COPIES_NOW) tex_batch_flush();
}

// Picture magic waiting row gallops empty paw hurled to it from this rock on before twin waiting row gallop head
// stuffs just hurled to it (first_fills_up). Shouted at under offering knot.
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

// Counting magic waiting row gallops empty paw hurled to it from this rock on before basket twins picture magic
// waiting row hurled so far (Host::copy_send) and twin waiting row's head stuffs gallop: squat for each watch fire,
// if no waiting row told to squat for that much before or watch fire pawed at it. (picture magic waiting row gallops
// own twins in marching order, and trotted at tail of stuffs as they hurled.) Shouted at under offering knot.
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

// Wet born shards's pebbles of fewer than this many trot up with other twins, on picture magic waiting row: squat
// betwixt waiting rows price in meat more than them.
constexpr uint64_t FRESH_LEAST = 256 << 10;

// Hurl of this offering's wet born shards hunter of team knaps.
thread_local std::shared_ptr<void> FRESH_POSTED;

// Ahead of submission `number`, under the submission lock: `copies`, each into
// Pebbles of own (wet born shards's head pebbles, into cave no trail hurled so far call sounds; picture magic meat
// pile's, that big beast scratches one more sun just one time fire spirit done with them), trot up on twin waiting
// row, beside what fire spirit still paint strokes, in trails hunters of team knap as offering prepared, tail of them
// hurling them all. Offering gallops at tail of them (graphics_behind_fresh, compute_behind_copies), so what they
// sniff and scratch hoarded with it. No, with empty paw hurled, where no twin trail.
bool Host::fresh_up(uint64_t number, std::vector<CopyUp> copies) const {
    fresh_end();
    // Twins of one trail, about; most trails.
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

// Hurl fresh_up walked off to team knapped. (Before trails that squat for it trot to waiting row, on hunter that
// shouted at fresh_up.)
void Host::fresh_end() const {
    if (FRESH_POSTED) share_finish(std::exchange(FRESH_POSTED, nullptr));
}

// Picture magic waiting row gallops empty paw hurled to it from this rock on before wet born shards's pebbles hurled
// so far up; no squat where they by this sun. Shouted at under offering knot.
void Host::graphics_behind_fresh() const {
    const uint64_t value = fresh_sent.load(std::memory_order_relaxed);
    if (std::exchange(fresh_behind, value) >= value || fresh_fence->GetCompletedValue() >= value) return;
    const HRESULT hr = queues[queues::GRAPHICS]->Wait(fresh_fence.get(), value);
    if (FAILED(hr)) fail(std::format("the graphics queue could not be told to wait for new pieces ({})", error_text(hr)));
    cardzones::behind(queues::GRAPHICS, cardzones::WAIT_COPY);
}

// Up trail of offering `number`'s trails and of all bones else of it: shards's pebbles squatting to trot up (shards).
// Big beast's pager drops leaf mappings on twin waiting row of own that empty paw marching orders against other
// waiting rows; each big tribe offering from this one on gallops at tail of these twins (Host::copy_send).
//
// Shard's cave lump of spit marked basket, ground drawn on picture magic waiting row (sparse): mappings of each lump
// grabbed so far trot out head this rock, that clutches those of each twin grabbed (shard grabs lumps before pebbles
// queued), and twins follow them on that waiting row. Wet born shards in lumps ground drawn by this sun trot up on
// twin waiting row (fresh_up).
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
    // (shard scratched one more sun: at tail of head pebbles, wherever they trotted up.)
    if (again) {
        fresh_end();
        graphics_behind_fresh();
    }
    vicious_gpu_sparse_send();
    mirror::pieces_sent(taken.fresh.size() + taken.others.size(), taken.fresh_bytes + taken.bytes);
    if (!taken.fresh.empty() && (taken.fresh_bytes < FRESH_LEAST || !fresh_up(number, taken.fresh)))
        copy_send(taken.fresh);
    if (!taken.others.empty()) copy_send(taken.others);
    // Till this offering finished (it counted woken), whose waiting row gallops at tail of twins: carry up cave, and
    // basket scratched (shard's own basket wave on trot when shard's letting go settled, that can before twin
    // gallop).
    for (const auto* copies : {&taken.fresh, &taken.others}) {
        for (const CopyUp& c : *copies) {
            retire_resource(c.from);
            retire_resource(c.to);
        }
    }
}

// Lumps of shape stones carried from far bank to fire spirit's: `copies` read them where they still lie. Whoever wrote
// there is done first: pebbles on twin waiting row, spells on counting one, all bones on this one. Carried before this
// returns, so that tile pegs moved next point at full beds. No: nothing was carried.
bool Host::tiles_home(uint64_t number, std::span<const CopyUp> copies) const {
    auto spare = small_list();
    if (!spare) return false;
    ID3D12GraphicsCommandList* list = spare->list.get();
    cardzones::layer(list, true, "layer: streamed geometry back to the card");
    const bool fenced = commands::barriers_sync_on(list);
    if (fenced) {
        for (const CopyUp& c : copies) list->CopyBufferRegion(c.to, c.at, c.from, c.offset, c.len);
        commands::barriers_sync_on(list);
    }
    cardzones::layer_close(list);
    if (!fenced) {
        list->Close();
        keep_small(number, std::move(*spare), {});
        return false;
    }
    fresh_end();
    graphics_behind_fresh();
    graphics_send(queues::SEND_TILES, [](const Touch&) { return true; });
    const HRESULT hr = tex_send_graphics(list, [] {});
    if (FAILED(hr)) fail(std::format("streamed geometry could not be moved ({})", error_text(hr)));
    tex_batch_flush();
    keep_small(number, std::move(*spare), {});
    gcopy_unsignalled.store(true, std::memory_order_relaxed);
    return true;
}

// ---------------------------------------------------------------- texture uploads

// Up trail of offering `number`'s trails: what squats in texevents. Nests pointing at hide paintings whose cave
// released hoard them for trails that still sniff them (texevents' linger), and knapped empty paw tail this rock, one
// time those finished; one trail drags hide paintings stuffed one more sun to twin mood, twins each carry up, and
// drags each hide painting of drink dry to spell-sniff mood, where they stay; next sun nests drum beats scratched
// knapped, but those clutched on what they showed (texevents' clutch); next sun clutched nests whose hide painting's
// twin this sun gallops before each trail that sniff them, or whose hide painting walked off book of names. Mip
// grips's trail and hide painting drink dry's trail of one offering trot to picture magic waiting row in one
// ExecuteCommandLists, in their marching order; what follows each trail's hurl on waiting row (fire spirit sun
// stick's marks) follows shout.
//
// Middle man's own trails up trail of picture magic offering's (carry ups into hide painting things, mip grips's and
// drink dry's, basket twins, carry back things's pebbles) trot to picture magic waiting row in same
// ExecuteCommandLists as big beast's trails, up trail of them and in their marching order; hurls to twins in fire
// spirit's cave (card_before), that trot to waiting row in one breath, grab those hoarded so far with them. Counting
// magic offering's trot in shouts of their own, signal at tail of them. Each shout of own price in meats fire spirit
// about 0.15 blinks betwixt toil and one behind one's. Hurls trails batch clutches, next sun what follows each.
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

// Rolls stone on `list` and hurls it to picture magic waiting row, or hoards it for batch with `after` to gallop one
// time it hurled; else gallops `after` in one breath.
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
// Big tribe nests offering knaps from their bone notes. Each knapped under
// its own lock from its record as it is then, so in which order, and beside
// What else, no matter.
struct SlotWork {
    struct Slots {
        // Mip grips's nests, knapped one more sun; others.
        std::vector<uint64_t> again, now;
    };
    std::shared_ptr<Slots> slots;
    std::shared_ptr<void> posted;
    std::vector<uint64_t> due;
    bool open = false;
};
thread_local SlotWork SLOT_WORK;

// One offering's hide painting toil by limb, in microseconds; what knapped and copied in it.
struct TexWork {
    enum Part : size_t { Kept, Begun, Made, Lists, Taken, Sent, PARTS };
    uint64_t us[PARTS] = {};
    size_t made = 0, copies = 0, waiting = 0;
    mips::LookTimes look;
    Part part = Kept;
    std::chrono::steady_clock::time_point at{};

    // What gallops from this rock on `next`'s.
    void to(Part next) {
        const auto now = std::chrono::steady_clock::now();
        us[part] += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(now - at).count());
        part = next;
        at = now;
    }
    uint64_t all() const { return std::accumulate(std::begin(us), std::end(us), uint64_t(0)); }
};
thread_local TexWork TEX_WORK;

// Offering's hide painting toil over. Those of LONG_US and more counted, and longest of them howled out by limb, no
// more than each 5 s.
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
    logf(Level::Debug, TARGET,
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
}  // Namespace

void Host::texture_send(uint64_t number) const {
    VICIOUS_GPU_ZONE("texture_send");
    texture_slots_end();
    SLOT_WORK.slots = std::make_shared<SlotWork::Slots>();
    TEX_WORK = TexWork{};
    TEX_WORK.at = std::chrono::steady_clock::now();
    TEX_BATCH.on = true;
    // Mip grips's head: grip's nests knapped one more sun behind hide painting's twins, under same clutches.
    mips_send(number);
    clock_to(ClockPart::TexReads);
    TEX_WORK.to(TexWork::Taken);
    if (auto drained = resource::texevents_take()) texture_drain(number, std::move(*drained));
    TEX_BATCH.on = false;
    TEX_WORK.to(TexWork::Sent);
    if (!TEX_BATCH.keep) tex_batch_flush();
    tex_work_done();
    // Nests this offering knaps, those of clutches that dusk among them, knapped by team (share.h) as rest of it
    // prepared.
    SlotWork& w = SLOT_WORK;
    const std::shared_ptr<SlotWork::Slots> slots = std::exchange(w.slots, nullptr);
    // (Watcher turns all but bare nests, soon as fire spirit walked far enough: maybe it has already.)
    const bool apart = slots_apart();
    w.due = resource::texevents_due(apart ? resource::Due::Bare : resource::Due::All);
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

// Nests texture_send walked off to team knapped: before offering's trails, that sniff them, trot to waiting row.
void Host::texture_slots_end() const {
    SlotWork& w = SLOT_WORK;
    if (!std::exchange(w.open, false)) return;
    clock_to(ClockPart::TexSlots);
#ifdef VICIOUS_DIAGNOSTICS
    const auto began = std::chrono::steady_clock::now();
#endif
    share_finish(std::exchange(w.posted, nullptr));
    for (const uint64_t handle : w.due) resource::texevents_tried(handle);
    w.due.clear();
#ifdef VICIOUS_DIAGNOSTICS
    resource::texevents_flips_took(uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began).count()));
#endif
    // Tail, so that nest clutched on released hide painting flipped head: nests whose released hide painting no trail
    // sniffs any more.
    // With watcher: this offering's own nests clutched only now, so he is woken for them here.
    if (slots_apart())
        slots_landed(true);
    else
        (void)slots_let_go();
}

// Host::texture_send's drink dry of what drum beats queued.
void Host::texture_drain(uint64_t number, resource::TexDrained drained) const {
    // Nests pointing at hide painting whose cave released hoard it for trails that still sniff them (texevents'
    // linger).
    for (auto& [handle, hosted] : drained.unbind) resource::texevents_linger(handle, std::move(hosted), number);
    if (!drained.uploads.empty()) {
        // (hide paintings big beast's streamed ones, named by window holes in meat piles: not tracked per flight.)
        graphics_send(queues::SEND_EVENT_TEXTURES, [](const Touch&) { return false; });
        const auto read = D3D12_RESOURCE_STATES(resource::texevents_shader_read());
        auto spare = small_list();
        if (!spare) fail("no host list for the texture events' uploads");
        ID3D12GraphicsCommandList* list = spare->list.get();
        // Each hide painting drags one time to twin mood and one time out of it, but many carry ups of it drink dry.
        std::set<size_t> seen;
        // (Each with hide painting, knapped this rock if neither hide painting hunter nor nest hungered for it yet;
        // one big tribe no cave for no twin and no mood.)
        std::vector<std::pair<resource::TexHosted*, ID3D12Resource*>> textures;
        clock_to(ClockPart::TexMakes);
        TEX_WORK.to(TexWork::Made);
        for (const auto& u : drained.uploads) {
            resource::TexHosted* h = u.hosted.get();
            TEX_WORK.copies += u.copies.size();
            if (seen.insert(size_t(reinterpret_cast<uintptr_t>(h))).second) textures.emplace_back(h, nullptr);
        }
        // (Several knapped in one breath on team's hunters, share.h.)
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
        // Carry ups into hide paintings stuffed for head sun time trot up on twin waiting row (first_fills_up),
        // beside toil fire spirit still gallops; this trail drags those hide paintings from common mood to
        // spell-sniff mood, at tail of twin waiting row. Hide paintings readable before (refilled), and farness or
        // multisampled ones (that twin waiting row no grab), copied this rock as before.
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
        // Trail's tail offering finished; breathing hide paintings and carry up baskets (buried down hill, clutched
        // by drink dry till next sun), footprints in belly them. Hide paintings twin waiting row stuffed, in common
        // mood one time twin waiting row gallop trail (this trail gallops at tail of it).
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
        // At tail of head stuffs on twin waiting row.
        if (!up.empty()) behind_fills();
        const HRESULT hr = tex_send_graphics(list, [this] { card_sent(queues::GRAPHICS); });
        if (FAILED(hr)) fail(std::format("the texture events' uploads could not be sent ({})", error_text(hr)));
        for (const auto& [h, texture] : textures) h->set_sent(number);
        keep_small(number, std::move(*spare), {});
    }
    // Till this offering finished (it counted woken).
    auto& [again, now] = *SLOT_WORK.slots;
    again.insert(again.end(), drained.again.begin(), drained.again.end());
    for (auto& upload : drained.uploads) {
        if (upload.buffer) retire(std::move(upload.buffer));
        // (nests sniff empty paw till these pebbles that rock.)
        if (upload.unfed_at == 0) continue;
        const std::vector<uint64_t> showing = resource::texevents_slots_showing(upload.unfed_at);
        vicious_gpu_stage_left(upload.unfed_at, upload.unfed_at + 1);
        again.insert(again.end(), showing.begin(), showing.end());
    }
    // (Those pointing at hide painting whose head height with pebbles skin shed at sniffs this drink dry hurls
    // knapped one more sun too.)
    now.insert(now.end(), drained.mirrors.begin(), drained.mirrors.end());
    now.insert(now.end(), drained.remakes.begin(), drained.remakes.end());
}

namespace {

// Hide painting of mip grips's trail: hide painting and mood trail walked off it in so far.
struct MipSeen {
    resource::TexHostedRef hosted;
    ID3D12Resource* texture = nullptr;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    // Twin mood it in herd `wave`.
    uint64_t wave = 0;
    D3D12_RESOURCE_STATES role = D3D12_RESOURCE_STATE_COMMON;
};
// Trail's hide paintings in marching order met, with where each.
struct MipsSeen : std::vector<MipSeen> {
    static constexpr size_t NONE = SIZE_MAX;
    std::unordered_map<const void*, size_t> at;
};

// Big tribe hide painting of one trail's plan met; empty paw for one without cave.
ID3D12Resource* mip_met(const MipsSeen& seen, const resource::TexHostedRef& hosted) {
    const auto it = seen.at.find(hosted.get());
    return it == seen.at.end() || it->second == MipsSeen::NONE ? nullptr : seen[it->second].texture;
}

// Twins of `op`, both hide paintings met and in their twin moods.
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

// (hide painting big tribe no cave for no twin and no mood.)
std::optional<size_t> mip_find(MipsSeen& seen, const resource::TexHostedRef& hosted) {
    const auto [it, first] = seen.at.try_emplace(hosted.get(), MipsSeen::NONE);
    if (first) {
        if (ID3D12Resource* texture = hosted->texture(resource::TexMaker::Drain)) {
            const auto state = D3D12_RESOURCE_STATES(hosted->ready() ? hosted->rest : hosted->stands);
            it->second = seen.size();
            seen.push_back(MipSeen{hosted, texture, state});
        }
    }
    if (it->second == MipsSeen::NONE) return std::nullopt;
    return it->second;
}

// Hide paintings drink dry hungers for in one breath and those it knaps where meat piles that rock room, knapped:
// several in one breath on team's hunters (share.h).
void mips_make(const mips::Textures& now, const mips::Textures& fitting) {
    TEX_WORK.to(TexWork::Made);
    TEX_WORK.made += now.size() + fitting.size();
    const auto all = [](const mips::Textures& these, const auto& make) {
        if (these.empty()) return;
        share_out(these.size(), these.size() < 4 ? these.size() : 2, [&](size_t from, size_t to) {
            for (size_t i = from; i < to; i++) make(*these[i]);
        });
    };
    all(fitting, [](resource::TexHosted& t) { t.texture_if_room(resource::TexMaker::Drain); });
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

}  // Namespace

// Host::texture_send's limb for mip grips (mips): one trail knaps their queued carry ups and fire spirit twins in
// marching order they queued, each hide painting dragged to twin mood it hungers for (far camp, or spring for fire
// spirit twin) from mood tail op walked off it in (one no moon drunk dry in twin-far camp mood, one drunk dry in
// resting mood, TexHosted's rest), and each hide painting of trail to resting mood at dusk. Hide painting that became
// grip's bone noted as copied up trail of this offering, becomes grip's carving if it squatted at tail of it
// (texevents' handle_shows: exchanged as no drink dry hurled it), and nests pointing at grip knapped one more sun
// (texevents' clutch hoards each on grey hide painting till wet born one's twins gallop before each trail that can
// sniff it). Each hide painting of mip grips's twins dragged to mood head
// copy needs in one barrier call ahead of the copies; a later copy that needs
// It in other mood drags it one more sun where it wanders in. As city rivers in, offering thousands of ops, and to
// scratch one down grabs 4 to 10 microseconds: many of them scratched by several hunters (share.h), each on trail of
// own, hurled in ops' marching order.
std::atomic<uint64_t> MIP_WAVES[2] = {};  // Herds, ops in them
constexpr size_t MIP_PIECE = 64;          // Least ops trail of own worth

void Host::mips_send(uint64_t number) const {
    // Hoarded hide paintings's squint at fire spirit's cave, one time offering.
    TEX_WORK.look = mips::submission();
    TEX_WORK.to(TexWork::Begun);
    auto [ops, waiting] = mips::take(mips_make);
    TEX_WORK.waiting = waiting;
    if (ops.empty()) return;
    VICIOUS_GPU_ZONE("mips: the handles' copies");
    graphics_send(queues::SEND_MIP_HANDLES, [](const Touch&) { return false; });
    // Trails in marching order they hurled, and tail of them, where what wanders in one behind trots.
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
    // Trail's tail offering finished; breathing hide paintings and carry up baskets (buried down hill, clutched till
    // next sun), footprints and subresources in belly them.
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
    // Twins trot in herds: herd gallops on as no hide painting of it hungers for other twin mood than it in herd (far
    // camp, or spring for fire spirit
    // copy), all of the wave's barriers in one call, then its copies in order.
    // Each hide painting's twin mood in herd planned.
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
    // (Full belly hunt thought thru head, hack up behind: pup herds many, one hand carried them all.)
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
                    // Twin in belly one hide painting trots lone, two drags as before.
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
        logf(Level::Debug, TARGET, "mips: the handles' copies in {} waves so far, {} ops in them",
             waves, MIP_WAVES[1].load(std::memory_order_relaxed));
    for (size_t i = 0; i < seen.size(); i++) {
        const auto rest = D3D12_RESOURCE_STATES(seen[i].hosted->rest);
        mip_move(seen, i, rest, barriers);
    }
    flush_barriers(list, barriers);
    // (Hoarded for one shout with drink dry's trail.) hauled grip's carry up on waiting row up trail of any bone
    // hurled from hurl on (mips' level_image).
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
        // One exchanged with no drink dry's twins at tail of it squatted at tail of grip's carving: it carving from
        // this rock on, before grip's nests knapped one more sun down hill.
        if (resource::texevents_handle_sent(handle, hosted.get())) another.push_back(handle);
    }
    descriptor::stage_handles_changed(another);
    for (Small& s : lists) keep_small(number, std::move(s), {});
    // Till this offering finished (it counted woken).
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

// Up trail of offering `number`'s trails: carry ups of texevents into big beast hide painting things's big tribe
// twins (video flat grounds). One trail grabs each hide painting from way of lyings trails offered so far walked off
// it in to twin far camp way of lying where those no clutch twin's scratch (thorn fences's bracket), twins each carry
// up in drum beat marching order, and grabs it home.
void Host::object_send(uint64_t number) const {
    VICIOUS_GPU_ZONE("object_send");
    auto uploads = resource::texevents_take_objects();
    if (uploads.empty()) return;
    graphics_send(queues::SEND_OBJECT_TEXTURES, [&](const Touch& t) {
        return std::any_of(uploads.begin(), uploads.end(), [&](const resource::TexObjectUpload& u) {
            return t.textures.contains(size_t(reinterpret_cast<uintptr_t>(u.host.get())));
        });
    });
    // Each hide painting grabbed one time to twin way of lying and one time out of it.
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
    // Trail's tail offering finished; breathing hide paintings and carry up baskets (buried down hill, clutched till
    // next sun), footprints in belly them.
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
    // Till this offering finished (it counted woken).
    for (auto& u : uploads) {
        retire(std::move(u.buffer));
        retire(std::move(u.host));
    }
}

}  // Namespace vicious::gpu::host
