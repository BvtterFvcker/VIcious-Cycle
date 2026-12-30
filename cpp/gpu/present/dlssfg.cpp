// Frame generation between the title's presented frames: NVIDIA's DLSS frame
// generation, through NVIDIA Streamline (streamline.cpp). How many frames are
// generated to each of the title's (none, or one to five: 2x to 6x) is asked
// for at any time (ask, from the layer's settings: at the start and from its
// menu), within what Streamline offers (offered); off until asked. It goes
// with the layer's upscaler (DLSS, dlss.cpp), whose answer to the title's
// upscaler dispatch gives frame generation its inputs.
//
// Streamline shows the frames: the swap chain is its proxy, a frame's camera
// and inputs are given to it (streamline_frame) and the title's present, made
// as it always is, becomes the generated frames and the title's own, each
// shown at its time by Streamline's pacing. It needs three things of each of
// the title's frames:
//
// - its depth and motion vectors, which the title names in its upscaler
//   dispatch and may write again before its present: dispatched copies them,
//   in the title's list where the dispatch stands, into textures of ours;
// - its camera, read from the title's viewport record at the same point
//   (through what apps\vicious set with set_camera_source);
// - its final picture, which is what the title presents: present.
//
// The title records a frame's dispatch, submits its lists and presents on
// different threads, and it records the next frame while this one is still
// to be presented; so what dispatched gathers waits by title list until that
// list is submitted (submitted, on the thread that also presents).
//
// Where the title presents more planes than its picture (planes.cpp: its
// interface, of another size), Streamline is given the picture alone as the
// HUD-less colour, at the window's size (copied, or drawn stretched where the
// picture has another size), so it leaves the interface and the layer's panel
// out of what it moves.
//
// A count asked for is taken at the title's next present: Streamline is given
// the new options (vicious_gpu_streamline_dlssg); it keeps its resources while
// off.
#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "bridge/gpudraw.h"
#include "bridge/gpuhost.h"
#include "bridge/gpulist.h"
#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuresource.h"
#include "bridge/gputitlelist.h"
#include "gpu/common.h"
#include "gpu/host/sidecar.h"
#include "gpu/memory/shared.h"
#include "gpu/present/floattext.h"

#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif

namespace vicious::gpu::present {
namespace {

using Microsoft::WRL::ComPtr;
using vicious::gpu::Level;
using Clock = std::chrono::steady_clock;

constexpr std::string_view TARGET = "vicious_gpu::dlssfg";
constexpr auto RELAXED = std::memory_order_relaxed;

static_assert(sizeof(vicious_gpu_dlssfg_camera_t) == 80);

// The host memory account's pool of our textures (hostmem's FrameGen).
constexpr size_t POOL_FRAME_GEN = 7;

// The enhanced barriers' accesses a list of ours reads the title's picture
// with (barriers.cpp).
constexpr uint32_t ACCESS_SHADER_RESOURCE = 0x80;
constexpr uint32_t ACCESS_COPY_SOURCE = 0x800;

// Why Streamline is not set up, if it is not.
std::optional<std::string> sl_status() {
    std::string out;
    const auto sink = [](void* ctx, const uint8_t* text, size_t len) {
        *static_cast<std::string*>(ctx) = std::string(reinterpret_cast<const char*>(text), len);
    };
    if (vicious_gpu_streamline_status(sink, &out) == 0) return std::nullopt;
    return out;
}

// DLSS-G's state: its status bits, the frames it presented to each of the
// title's since the last ask, the most it can generate to one, and whether it
// can hold its presents to the screen's refresh (1).
std::optional<std::array<uint32_t, 4>> sl_dlssg_state() {
    std::array<uint32_t, 4> out{};
    if (vicious_gpu_streamline_dlssg_state(out.data()) == 0) return std::nullopt;
    return out;
}

// The most frames generated to one of the title's (a 6x rate), and the most
// where only an unlock says that there are more than one.
constexpr uint32_t MOST_GENERATED = 5;
constexpr uint32_t MOST_UNLOCKED = 3;

// The state our input copies are in between the lists that use them.
constexpr D3D12_RESOURCE_STATES INPUT_REST = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

// The state our HUD-less pictures are in between the lists that use them,
// Streamline's included: the two they are read in, by a copy or a draw.
constexpr D3D12_RESOURCE_STATES PICTURE_REST =
    D3D12_RESOURCE_STATES(D3D12_RESOURCE_STATE_COPY_SOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

// The count last given to ask.
std::atomic<uint32_t> ASKED{0};

// prepare's finding: the most frames DLSS generates to one of the title's,
// or why it is not there.
struct Offered {
    bool ok = false;
    uint32_t most = 0;
    std::string why;
};
std::once_flag OFFERED_ONCE;
std::atomic<const Offered*> OFFERED{nullptr};

// Frame generation does without prepare only where the layer does not answer
// the title's upscaler.
constexpr std::string_view NO_UPSCALER =
    "the layer does not answer the title's upscaler, and the frame's depth and motion vectors come from its dispatch";

constexpr std::string_view NO_CAMERA_HOOK = "no hook for this build (the title's viewport records): no camera";

// The most frames DLSS generates to one of the title's as Streamline last
// said with its frame generation on (0: not said yet). prepare asks before
// the swap chain is made, when Streamline may not know.
std::atomic<uint32_t> DLSS_MOST{0};

// `offered`, what prepare found, or what Streamline has said since.
uint32_t most_now(uint32_t offered) {
    const uint32_t said = std::min(DLSS_MOST.load(RELAXED), MOST_GENERATED);
    const uint32_t most = said == 0 ? offered : said;
    // Past what the card reports with the unlock (mfgunlock.cpp) or MFG
    // Unlocker loaded.
    const bool unlocked = vicious_gpu_mfg_unlock_unlocked_now() != 0 || vicious_gpu_mfg_unlocker_loaded() != 0;
    return unlocked ? std::max(most, MOST_UNLOCKED) : most;
}

// The most frames DLSS can generate to one of the title's (1 to 5); or why
// there is no frame generation in this run (no upscaler of the layer's, no
// camera hook, no Streamline, ...).
Offered offered() {
    const Offered* got = OFFERED.load(std::memory_order_acquire);
    Offered out = got ? *got : Offered{false, 0, std::string(NO_UPSCALER)};
    if (out.ok) out.most = most_now(out.most);
    else out.why = std::format("DLSS: {}", out.why);
    return out;
}

// What was asked for.
uint32_t asked() { return ASKED.load(RELAXED); }

// The count asked for within what DLSS offers.
uint32_t wanted() {
    const Offered* got = OFFERED.load(std::memory_order_acquire);
    if (got && got->ok) return std::min(asked(), most_now(got->most));
    return 0;
}

// The frames generated to each of the title's as of its last present (0:
// off); changed at the title's presents (streamline_frame, streamline_off).
std::atomic<uint32_t> GENERATED_EACH{0};

// The frames generated to each of the title's now (0: off).
uint32_t generated_each() { return GENERATED_EACH.load(RELAXED); }

// V-sync: -1 not yet read from VICIOUS_VSYNC (on: asked), then 0 or 1. With
// frame generation on, the presents go through DLSS-G, which holds them to the
// refresh only where its state says it can (SYNC_OK, read with each state);
// elsewhere they go at once, and that is said once.
std::atomic<int> VSYNC{-1};
std::atomic<bool> SYNC_OK{false};
std::atomic<bool> SYNC_KNOWN{false};

bool vsync_wanted() {
    int v = VSYNC.load(RELAXED);
    if (v < 0) {
        int unread = -1;
        v = vicious::gpu::env("VICIOUS_VSYNC") == "on" ? 1 : 0;
        if (!VSYNC.compare_exchange_strong(unread, v, RELAXED)) v = unread;
    }
    return v == 1;
}

// What reads the title's camera on the thread that records its upscaler
// dispatch (set once; without one no frame is generated).
using CameraSource = int32_t (*)(vicious_gpu_dlssfg_camera_t* out);
std::atomic<CameraSource> CAMERA_SOURCE{nullptr};

std::optional<vicious_gpu_dlssfg_camera_t> read_camera() {
    const CameraSource read = CAMERA_SOURCE.load(std::memory_order_acquire);
    if (!read) return std::nullopt;
    vicious_gpu_dlssfg_camera_t camera{};
    if (read(&camera) == 0) return std::nullopt;
    return camera;
}

// The most frames DLSS generates to one of the title's, or why it is not
// there: Streamline with its frame generation, which it loads only on a card
// and driver that support it.
Offered available_dlss() {
    if (vicious_gpu_streamline_active() == 0)
        return Offered{false, 0, sl_status().value_or("Streamline is not set up")};
    if (!CAMERA_SOURCE.load(std::memory_order_acquire)) return Offered{false, 0, std::string(NO_CAMERA_HOOK)};
    // One until Streamline says more (DLSS_MOST).
    const auto state = sl_dlssg_state();
    return Offered{true, state ? std::clamp((*state)[2], 1u, MOST_GENERATED) : 1u, {}};
}

// Our copies of a frame's depth and motion vectors. Whoever names them in a
// list holds a share until the list has run.
struct InputCopies {
    ComPtr<ID3D12Resource> depth;
    ComPtr<ID3D12Resource> vectors;
    // Width, height and format of the title's two textures.
    std::array<std::tuple<uint64_t, uint32_t, int32_t>, 2> made_for;
};

// A frame's inputs, from its dispatch to its present.
struct Inputs {
    std::shared_ptr<InputCopies> copies;
    std::array<uint32_t, 2> render{};
    // The part of the motion vector texture the frame uses.
    std::array<uint32_t, 2> vectors_size{};
    std::array<float, 2> vectors_scale{};
    std::array<float, 2> jitter{};
    bool reset = false;
    std::array<float, 2> planes{};
    float fov = 0.0f;
    bool depth_inverted = false;
    bool vectors_jittered = false;
    std::optional<vicious_gpu_dlssfg_camera_t> camera;
};

std::mutex COPIES_LOCK;
std::shared_ptr<InputCopies> COPIES;

// Inputs by the title list their dispatch was recorded into, until that list
// is submitted; and whether there are any.
std::mutex PENDING_LOCK;
std::vector<std::pair<uintptr_t, Inputs>> PENDING;
std::atomic<bool> PENDING_ANY{false};

// The inputs of the dispatch last submitted, until a present takes them.
std::mutex SUBMITTED_LOCK;
std::optional<Inputs> SUBMITTED;

// Since the last report.
std::atomic<uint64_t> GENERATED{0};
std::atomic<uint64_t> TITLE_FRAMES{0};
std::atomic<uint64_t> FAILED{0};
std::atomic<uint64_t> NO_INPUTS{0};
std::atomic<uint64_t> NO_CAMERA{0};
std::atomic<uint64_t> STEPPED_ASIDE{0};
std::atomic<uint64_t> RESETS{0};
std::atomic<uint64_t> COPIED{0};
std::atomic<uint64_t> UNSUBMITTED{0};
// Since the start.
std::atomic<uint64_t> COPIES_MADE{0};

// Why a frame was presented as it is with frame generation on, and dispatches
// whose inputs a later one took the place of before a present came: since the
// last running line.
enum Aside : size_t { NoDispatch, NoCamera, NotGiven, ReadBack, MenuOpen, TakenOver, ASIDES };
constexpr const char* ASIDE_TEXT[ASIDES] = {"no dispatch was submitted for it", "its camera is not one",
                                            "its Reflex frame, constants, tags or list failed", "it is read back at once",
                                            "the settings menu is over it", ""};
std::array<std::atomic<uint64_t>, ASIDES> ASIDE{};

std::pair<D3D12_RESOURCE_DESC, std::tuple<uint64_t, uint32_t, int32_t>> describe(ID3D12Resource* texture) {
    const D3D12_RESOURCE_DESC desc = texture->GetDesc();
    return {desc, {desc.Width, desc.Height, int32_t(desc.Format)}};
}

// A transition barrier of `resource` (borrowed).
D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                                  D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER out{};
    vicious_gpu_hostdev_transition(resource, int32_t(before), int32_t(after), &out);
    return out;
}

// A texture of ours like `desc`, in `state`.
ComPtr<ID3D12Resource> texture(const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES state) {
    auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    if (!device) return nullptr;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    ComPtr<ID3D12Resource> made;
    const HRESULT hr =
        device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&made));
    if (SUCCEEDED(hr) && made) {
        vicious_gpu_hostmem_committed(POOL_FRAME_GEN, &heap, made.Get());
        vicious_gpu_card_rank(made.Get(), VICIOUS_GPU_CARD_DRAWN);
        return made;
    }
    if (SUCCEEDED(hr)) return nullptr;
    static std::atomic<bool> said{false};
    if (!said.exchange(true, RELAXED))
        logf(Level::Warn, TARGET,
             "frame generation: a texture of ours could not be made (said once) error={} width={} height={} format={}",
             host::error_text(hr), desc.Width, desc.Height, int32_t(desc.Format));
    return nullptr;
}

// Our copies for a depth and a motion vector texture of the title: the ones
// there are if they fit, else new ones.
std::shared_ptr<InputCopies> input_copies(ID3D12Resource* depth, ID3D12Resource* vectors) {
    const auto [depth_desc, depth_key] = describe(depth);
    const auto [vectors_desc, vectors_key] = describe(vectors);
    std::lock_guard slot(COPIES_LOCK);
    if (COPIES && COPIES->made_for[0] == depth_key && COPIES->made_for[1] == vectors_key) return COPIES;
    // As the title's, less what only its own use needs: a copy is written by
    // copies and read by the feature.
    const auto like = [](D3D12_RESOURCE_DESC desc) {
        desc.Alignment = 0;
        desc.Flags &= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        return desc;
    };
    auto made = std::make_shared<InputCopies>();
    made->depth = texture(like(depth_desc), INPUT_REST);
    if (!made->depth) return nullptr;
    made->vectors = texture(like(vectors_desc), INPUT_REST);
    if (!made->vectors) return nullptr;
    made->made_for = {depth_key, vectors_key};
    COPIES_MADE.fetch_add(1, RELAXED);
    logf(Level::Debug, TARGET,
         "frame generation: copies of the frame's depth and motion vectors made depth={}x{} format {} "
         "motion_vectors={}x{} format {}",
         std::get<0>(depth_key), std::get<1>(depth_key), std::get<2>(depth_key), std::get<0>(vectors_key),
         std::get<1>(vectors_key), std::get<2>(vectors_key));
    COPIES = made;
    return made;
}

// VICIOUS_CARD_TIMES=all: the work recorded from here is the layer's own, of
// the kind `name` (the name's address is the key).
void own_all(const void* host, const vicious_gpu_host_list* parts, std::string_view name) {
    if (vicious_gpu_cardzones_all_kinds() == 0 || vicious_gpu_cardzones_on() == 0) return;
    void* zones = vicious_gpu_hostlist_zones(host);
    const uint64_t key = vicious_gpu_cardzones_mark_key(zones, uint64_t(reinterpret_cast<uintptr_t>(name.data())));
    if (key != 0) vicious_gpu_cardzones_marked(parts->list, zones, key, name.data(), name.size(), 1);
}

// A list's share of our input copies, let go when the list is reset.
void drop_copies(void* ctx) { delete static_cast<std::shared_ptr<InputCopies>*>(ctx); }

// The title's upscaler dispatch was answered on host list `host` (its parts
// `parts`), the host side of `title_list`: the frame's depth and motion
// vectors are copied where the dispatch stands, and its camera is read.
void dispatched(const void* host, const vicious_gpu_host_list* parts, const void* title_list,
                const vicious_gpu_dlss_dispatched_t& d) {
    if (generated_each() == 0) return;
    VICIOUS_GPU_ZONE("frame generation: copy the frame's inputs");
    void* const* depth_slot = vicious_gpu_resource_host_resource(d.depth);
    void* const* vectors_slot = vicious_gpu_resource_host_resource(d.vectors);
    if (!depth_slot || !*depth_slot || !vectors_slot || !*vectors_slot) return;
    auto* depth = static_cast<ID3D12Resource*>(*depth_slot);
    auto* vectors = static_cast<ID3D12Resource*>(*vectors_slot);
    std::shared_ptr<InputCopies> copies = input_copies(depth, vectors);
    if (!copies) return;
    constexpr uint32_t COPY_SOURCE = 0x800;
    vicious_gpu_list_uses(parts, d.depth, COPY_SOURCE);
    vicious_gpu_list_uses(parts, d.vectors, COPY_SOURCE);
    own_all(host, parts, "layer: frame generation input copies");  // VICIOUS_CARD_TIMES=all
    // An open host list; the title's two textures in the layouts it hands
    // them to its upscaler in, which shaders read and so a copy may
    // (barriers.cpp); our two, which every list leaves in their state of rest.
    auto* list = static_cast<ID3D12GraphicsCommandList*>(parts->list);
    const D3D12_RESOURCE_BARRIER to_copy[2] = {
        transition(copies->depth.Get(), INPUT_REST, D3D12_RESOURCE_STATE_COPY_DEST),
        transition(copies->vectors.Get(), INPUT_REST, D3D12_RESOURCE_STATE_COPY_DEST),
    };
    list->ResourceBarrier(2, to_copy);
    list->CopyResource(copies->depth.Get(), depth);
    list->CopyResource(copies->vectors.Get(), vectors);
    const D3D12_RESOURCE_BARRIER to_rest[2] = {
        transition(copies->depth.Get(), D3D12_RESOURCE_STATE_COPY_DEST, INPUT_REST),
        transition(copies->vectors.Get(), D3D12_RESOURCE_STATE_COPY_DEST, INPUT_REST),
    };
    list->ResourceBarrier(2, to_rest);
    vicious_gpu_hostlist_hold_with(host, &drop_copies, new std::shared_ptr<InputCopies>(copies));
    COPIED.fetch_add(1, RELAXED);
    Inputs inputs;
    inputs.copies = std::move(copies);
    inputs.render = {d.render[0], d.render[1]};
    inputs.vectors_size =
        d.vectors_at_output != 0 ? std::array{d.upscale[0], d.upscale[1]} : std::array{d.render[0], d.render[1]};
    inputs.vectors_scale = {d.vectors_scale[0], d.vectors_scale[1]};
    inputs.jitter = {d.jitter[0], d.jitter[1]};
    inputs.reset = d.reset != 0;
    inputs.planes = {d.planes[0], d.planes[1]};
    inputs.fov = d.fov;
    inputs.depth_inverted = d.depth_inverted != 0;
    inputs.vectors_jittered = d.vectors_jittered != 0;
    inputs.camera = read_camera();
    const auto key = reinterpret_cast<uintptr_t>(title_list);
    std::lock_guard pending(PENDING_LOCK);
    // One recording's last dispatch counts; of lists the title keeps without
    // submitting them, the last eight.
    std::erase_if(PENDING, [&](const auto& p) { return p.first == key; });
    if (PENDING.size() >= 8) {
        PENDING.erase(PENDING.begin());
        UNSUBMITTED.fetch_add(1, RELAXED);
    }
    PENDING.emplace_back(key, std::move(inputs));
    PENDING_ANY.store(true, RELAXED);
}

// The title submits `lists`, in this order, on the thread that presents: on
// the card's queue now, or held by their queue and run by the next present at
// the latest (queue.cpp release_held).
void submitted(const void* const* lists, size_t n) {
    if (!PENDING_ANY.load(RELAXED)) return;
    std::lock_guard pending(PENDING_LOCK);
    for (size_t l = 0; l < n; l++) {
        const auto key = reinterpret_cast<uintptr_t>(lists[l]);
        const auto at = std::find_if(PENDING.begin(), PENDING.end(), [&](const auto& p) { return p.first == key; });
        if (at == PENDING.end()) continue;
        Inputs inputs = std::move(at->second);
        PENDING.erase(at);
        std::lock_guard one(SUBMITTED_LOCK);
        // A dispatch no present took: its reset still counts.
        if (SUBMITTED) ASIDE[TakenOver].fetch_add(1, RELAXED);
        inputs.reset = inputs.reset || (SUBMITTED && SUBMITTED->reset);
        SUBMITTED = std::move(inputs);
    }
    PENDING_ANY.store(!PENDING.empty(), RELAXED);
}

// A title list begins a new recording, or goes: a dispatch recorded in it and
// never submitted is no frame's.
void thrown_away(const void* title_list) {
    if (!PENDING_ANY.load(RELAXED)) return;
    const auto key = reinterpret_cast<uintptr_t>(title_list);
    std::lock_guard pending(PENDING_LOCK);
    UNSUBMITTED.fetch_add(std::erase_if(PENDING, [&](const auto& p) { return p.first == key; }), RELAXED);
    PENDING_ANY.store(!PENDING.empty(), RELAXED);
}

using M4 = std::array<std::array<double, 4>, 4>;

M4 mul(const M4& a, const M4& b) {
    M4 out{};
    for (size_t i = 0; i < 4; i++)
        for (size_t j = 0; j < 4; j++) {
            double v = -0.0;
            for (size_t k = 0; k < 4; k++) v += a[i][k] * b[k][j];
            out[i][j] = v;
        }
    return out;
}

void single(const M4& m, float (&out)[4][4]) {
    for (size_t i = 0; i < 4; i++)
        for (size_t j = 0; j < 4; j++) out[i][j] = float(m[i][j]);
}

using V3 = std::array<double, 3>;

double dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// A camera as the feature wants it. Vectors are rows and a matrix stands to
// their right, as in the title: translation in the fourth row.
struct View {
    // Camera space to the world, and back.
    M4 to_world;
    M4 from_world;
    // Camera space to clip space without jitter, and back.
    M4 to_clip;
    M4 from_clip;
    float near_plane;
    float far_plane;
    // Radians.
    float fov;
    float aspect;

    // From the title's camera, if it is one: finite, its axes of length one
    // and at right angles, and its projection the one the dispatch names.
    static std::optional<View> of(const vicious_gpu_dlssfg_camera_t& camera, const Inputs& inputs) {
        const auto& m = camera.matrix;
        const auto axis = [&](size_t i) { return V3{double(m[i][0]), double(m[i][1]), double(m[i][2])}; };
        const V3 right = axis(0), up = axis(1), back = axis(2), at = axis(3);
        for (const V3& a : {right, up, back, at})
            for (double v : a)
                if (!std::isfinite(v)) return std::nullopt;
        const auto unit = [](const V3& a) { return std::abs(dot(a, a) - 1.0) < 0.02; };
        const auto square = [](const V3& a, const V3& b) { return std::abs(dot(a, b)) < 0.02; };
        if (!(unit(right) && unit(up) && unit(back) && square(right, up) && square(up, back) && square(back, right)))
            return std::nullopt;
        // Whichever way round the record has them (the title swaps the
        // dispatch's two when its depth is inverted).
        const double near_plane = double(std::fmin(camera.near_plane, camera.far_plane));
        const double far_plane = double(std::fmax(camera.near_plane, camera.far_plane));
        const double fov = double(camera.fov_degrees) * (std::numbers::pi / 180.0);
        const double aspect = double(camera.aspect);
        if (!(near_plane > 0.0 && far_plane > near_plane && std::isfinite(far_plane) && fov > 0.01 && fov < 3.1 &&
              aspect > 0.1 && aspect < 10.0))
            return std::nullopt;
        // The dispatch's planes and field of view come from this record.
        const double least = double(std::fmin(inputs.planes[0], inputs.planes[1]));
        const double most = double(std::fmax(inputs.planes[0], inputs.planes[1]));
        const auto close = [](double a, double b) { return std::abs(a - b) <= 1e-3 * std::fmax(std::abs(a), std::abs(b)); };
        if (!(close(near_plane, least) && close(far_plane, most) && close(fov, double(inputs.fov)))) return std::nullopt;
        View v{};
        v.to_world = {{
            {right[0], right[1], right[2], 0.0},
            {up[0], up[1], up[2], 0.0},
            {back[0], back[1], back[2], 0.0},
            {at[0], at[1], at[2], 1.0},
        }};
        // The inverse of a rotation and a translation.
        v.from_world = {{
            {right[0], up[0], back[0], 0.0},
            {right[1], up[1], back[1], 0.0},
            {right[2], up[2], back[2], 0.0},
            {-dot(at, right), -dot(at, up), -dot(at, back), 1.0},
        }};
        // The camera looks down its negative third axis; depth runs from 0 at
        // the near plane to 1 at the far one, or the other way round.
        const double sx = 1.0 / (std::tan(fov / 2.0) * aspect), sy = 1.0 / std::tan(fov / 2.0);
        double a, b;
        if (inputs.depth_inverted) {
            a = near_plane / (far_plane - near_plane);
            b = near_plane * far_plane / (far_plane - near_plane);
        } else {
            a = far_plane / (near_plane - far_plane);
            b = near_plane * far_plane / (near_plane - far_plane);
        }
        v.to_clip = {{{sx, 0.0, 0.0, 0.0}, {0.0, sy, 0.0, 0.0}, {0.0, 0.0, a, -1.0}, {0.0, 0.0, b, 0.0}}};
        v.from_clip = {{{1.0 / sx, 0.0, 0.0, 0.0}, {0.0, 1.0 / sy, 0.0, 0.0}, {0.0, 0.0, 0.0, 1.0 / b}, {0.0, 0.0, -1.0, a / b}}};
        v.near_plane = float(near_plane);
        v.far_plane = float(far_plane);
        v.fov = float(fov);
        v.aspect = float(aspect);
        return v;
    }

    // This camera's clip space to `other`'s.
    M4 clip_to_clip_of(const View& other) const {
        return mul(mul(mul(from_clip, to_world), other.from_world), other.to_clip);
    }

    // The camera in the world: its right, up and forward axes and its
    // position.
    std::array<std::array<float, 3>, 4> axes() const {
        const auto row = [&](size_t i, double sign) {
            return std::array<float, 3>{float(to_world[i][0] * sign), float(to_world[i][1] * sign),
                                        float(to_world[i][2] * sign)};
        };
        return {row(0, 1.0), row(1, 1.0), row(2, -1.0), row(3, 1.0)};
    }
};

// A list of ours and its allocator, and our fence's value behind its last
// run.
struct OwnList {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    uint64_t sent = 0;
};

// What records for Streamline beside the title's lists: our lists, run on the
// graphics queue behind a fence of ours, and the title's picture kept as the
// HUD-less colour where it has the window's size.
struct Side {
    ComPtr<ID3D12Fence> fence;
    // The value last signalled behind a list of ours.
    uint64_t sent = 0;
    std::vector<OwnList> lists;
    // The title's picture, kept, and the width, height and format it was made
    // for.
    std::optional<std::pair<ComPtr<ID3D12Resource>, std::tuple<uint32_t, uint32_t, int32_t>>> kept;
    // Things lists of ours name, each until our fence passes its value.
    std::vector<std::pair<uint64_t, std::shared_ptr<void>>> retiring;

    static std::optional<Side> make() {
        auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
        if (!device) return std::nullopt;
        Side side;
        if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&side.fence))) || !side.fence)
            return std::nullopt;
        return side;
    }

    // Records with `record` into a list of ours whose last run has finished (a
    // new one if none has), runs it on the graphics queue and signals our
    // fence behind it. False if there was no list or it did not run.
    template <typename F>
    bool run(F&& record) {
        const uint64_t finished = card_reached(fence.Get());
        // Frame generation reads what a frame's lists named at the present
        // after them, behind those lists: such a thing is kept until a list of
        // ours sent after that present has finished.
        std::erase_if(retiring, [&](const auto& r) { return r.first < finished; });
        size_t index = lists.size();
        for (size_t i = 0; i < lists.size(); i++) {
            if (lists[i].sent <= finished) {
                index = i;
                break;
            }
        }
        if (index == lists.size()) {
            auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
            OwnList made;
            HRESULT hr = device ? S_OK : E_FAIL;
            if (SUCCEEDED(hr))
                hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&made.allocator));
            if (SUCCEEDED(hr))
                hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, made.allocator.Get(), nullptr,
                                               IID_PPV_ARGS(&made.list));
            if (SUCCEEDED(hr)) hr = made.list->Close();
            if (FAILED(hr)) {
                logf(Level::Warn, TARGET, "frame generation: no host list error={}", host::error_text(hr));
                return false;
            }
            lists.push_back(std::move(made));
        }
        OwnList& own = lists[index];
        // The list's last run has finished; `record` records into an open
        // list; the list is closed before it runs.
        HRESULT hr = own.allocator->Reset();
        if (SUCCEEDED(hr)) hr = own.list->Reset(own.allocator.Get(), nullptr);
        if (SUCCEEDED(hr)) {
            record(own.list.Get());
            hr = own.list->Close();
        }
        if (SUCCEEDED(hr)) hr = vicious_gpu_hostdev_run_own(own.list.Get(), fence.Get(), sent + 1);
        if (FAILED(hr)) {
            logf(Level::Warn, TARGET, "frame generation: a list of ours did not run error={}", host::error_text(hr));
            return false;
        }
        sent += 1;
        own.sent = sent;
        return true;
    }

    // Keeps `thing` until the list of ours run last has finished.
    void retire(std::shared_ptr<void> thing) { retiring.emplace_back(sent, std::move(thing)); }

    // Waits until every list of ours has run (bounded: a removed device never
    // signals).
    void wait() const {
        const auto until = Clock::now() + std::chrono::seconds(2);
        while (fence->GetCompletedValue() < sent && Clock::now() < until) precise_sleep(200'000);
        if (fence->GetCompletedValue() < sent)
            logf(Level::Warn, TARGET, "frame generation: its own lists did not finish in 2 s: at {} of {}",
                 fence->GetCompletedValue(), sent);
    }

    // Our texture for the title's picture of this size and format: the one
    // there is if it fits, else a new one.
    ComPtr<ID3D12Resource> kept_for(const std::array<uint32_t, 2>& size, DXGI_FORMAT format) {
        const std::tuple<uint32_t, uint32_t, int32_t> key{size[0], size[1], int32_t(format)};
        if (kept && kept->second == key) return kept->first;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = uint64_t(size[0]);
        desc.Height = size[1];
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc = {1, 0};
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        ComPtr<ID3D12Resource> made = texture(desc, PICTURE_REST);
        if (!made) return nullptr;
        // The one made before may still be read by lists in flight.
        if (kept) retire(std::make_shared<ComPtr<ID3D12Resource>>(std::move(kept->first)));
        kept.emplace(made, key);
        return made;
    }
};

// Inputs gathered so far are let go: no present takes them.
void forget_inputs() {
    {
        std::lock_guard pending(PENDING_LOCK);
        PENDING.clear();
    }
    PENDING_ANY.store(false, RELAXED);
    {
        std::lock_guard one(SUBMITTED_LOCK);
        SUBMITTED.reset();
    }
    std::lock_guard slot(COPIES_LOCK);
    COPIES.reset();
}

// DLSS, through Streamline: the frames generated to each of the title's as
// last given to it (0: off); the camera of the last frame given to DLSS-G;
// our lists (and the HUD-less picture) for the tags.
std::atomic<uint32_t> SL_EACH{0};
std::mutex SL_EARLIER_LOCK;
std::optional<View> SL_EARLIER;
std::mutex SL_SIDE_LOCK;
std::optional<Side> SL_SIDE;

// Frame generation asked for and not coming: it is on, has its inputs, and
// Streamline names no reason, yet its presents show one frame each. It is then
// switched off for one frame and on again, which starts it anew: after QUIET
// such presents in a row, QUICK_TRIES times at least APART from each other,
// then every LATER for as long as it stays away. Behind another program's
// window nothing is counted and no try is used up: the count starts at the
// return. The tries are forgotten once it has shown frames LATER after the
// last one, so one that comes and goes is not switched at every turn.
// (Under SL_EARLIER_LOCK.)
class Stall {
public:
    // A present showed `shown` frames; `fine`: no reason named. The number of
    // the try that is due now, 0: none.
    uint32_t presented(uint32_t shown, bool fine) {
        const Clock::time_point now = Clock::now();
        if (shown >= 2) {
            quiet_ = 0;
            if (now - last_ >= LATER) tries_ = 0;
            return 0;
        }
        if (!fine) {
            quiet_ = 0;
            return 0;
        }
        if (!memory::game_in_front()) {
            quiet_ = tries_ = 0;
            return 0;
        }
        if (++quiet_ < QUIET || (tries_ != 0 && now - last_ < (tries_ < QUICK_TRIES ? APART : LATER))) return 0;
        quiet_ = 0;
        last_ = now;
        return ++tries_;
    }
    // A frame it was not asked to generate to: the row ends.
    void aside() { quiet_ = 0; }

    static constexpr uint32_t QUIET = 90;

private:
    static constexpr uint32_t QUICK_TRIES = 3;
    static constexpr Clock::duration APART = std::chrono::seconds(2);
    static constexpr Clock::duration LATER = std::chrono::seconds(15);
    uint32_t quiet_ = 0, tries_ = 0;
    Clock::time_point last_{};
};

// Streamline's frame generation switched off, its resources let go.
void streamline_off() {
    // What was sent for the frames before is run and shown first: the inputs
    // and pictures it reads are let go behind the switch.
    vicious_gpu_host_settle_for_fence();
    {
        std::lock_guard side(SL_SIDE_LOCK);
        if (SL_SIDE) SL_SIDE->wait();
    }
    vicious_gpu_streamline_dlssg(0, 0);
    SL_EACH.store(0, RELAXED);
    GENERATED_EACH.store(0, RELAXED);
    vicious_gpu_framecap_generated(0);
    forget_inputs();
    {
        std::lock_guard earlier(SL_EARLIER_LOCK);
        SL_EARLIER.reset();
    }
    log(Level::Info, TARGET, "DLSS frame generation: off; the title's frames are presented as they are");
}

// A picture drawn for Streamline: the HUD-less one where the title's picture is
// stretched to the window, and the interface alone. A render target of the
// window's size and format, in PICTURE_REST between uses, made again when
// either changes.
enum class Drawn : size_t { Stretched, Interface };
ComPtr<ID3D12Resource> sl_drawn(Side& side, Drawn what, const std::array<uint32_t, 2>& window, DXGI_FORMAT format) {
    static std::mutex lock;
    static std::optional<std::tuple<ComPtr<ID3D12Resource>, std::array<uint32_t, 2>, int32_t>> each[2];
    auto& made = each[size_t(what)];
    std::lock_guard held(lock);
    if (made && std::get<1>(*made) == window && std::get<2>(*made) == int32_t(format)) return std::get<0>(*made);
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = uint64_t(window[0]);
    desc.Height = window[1];
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = format;
    desc.SampleDesc = {1, 0};
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ComPtr<ID3D12Resource> t = texture(desc, PICTURE_REST);
    if (!t) return nullptr;
    // The one made before may still be read by lists in flight.
    if (made) side.retire(std::make_shared<ComPtr<ID3D12Resource>>(std::move(std::get<0>(*made))));
    made.emplace(t, window, int32_t(format));
    return t;
}

// A VICIOUS_SLFG_* switch: 0 or 1 (a larger number is 1), `fallback` when
// unset or not a number from 0 to 255.
uint8_t slfg_flag(const char* name, uint8_t fallback) {
    std::string v = vicious::gpu::env(name);
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; };
    while (!v.empty() && space(v.back())) v.pop_back();
    size_t at = 0;
    while (at < v.size() && space(v[at])) at++;
    if (at < v.size() && v[at] == '+') at++;
    if (at == v.size()) return fallback;
    uint32_t n = 0;
    for (; at < v.size(); at++) {
        if (v[at] < '0' || v[at] > '9') return fallback;
        n = n * 10 + uint32_t(v[at] - '0');
        if (n > 255) return fallback;
    }
    return uint8_t(std::min(n, 1u));
}

// The barriers that take the C++ host texture `shown` to where a list of ours
// reads it with `access`, and back.
std::pair<std::vector<D3D12_TEXTURE_BARRIER>, std::vector<D3D12_TEXTURE_BARRIER>> bracket(const void* shown,
                                                                                         uint32_t access) {
    std::pair<std::vector<D3D12_TEXTURE_BARRIER>, std::vector<D3D12_TEXTURE_BARRIER>> out;
    const auto each = [](void* ctx, const void* there, const void* back) {
        auto& o = *static_cast<decltype(out)*>(ctx);
        o.first.push_back(*static_cast<const D3D12_TEXTURE_BARRIER*>(there));
        o.second.push_back(*static_cast<const D3D12_TEXTURE_BARRIER*>(back));
    };
    vicious_gpu_barriers_bracket(shown, access, each, &out);
    return out;
}

void record_textures(ID3D12GraphicsCommandList* list, const std::vector<D3D12_TEXTURE_BARRIER>& barriers) {
    if (barriers.empty()) return;
    vicious_gpu_barriers_record_textures(list, barriers.data(), barriers.size());
}

// The title presents a frame with DLSS chosen, `count` frames to be generated
// to each (0: off): its camera and inputs are given to Streamline for the
// present the caller then makes as it always does, which Streamline turns
// into the generated frames and this one, each shown at its time. A frame
// without inputs (a menu, the loading screen), one read back at once and one
// with the layer's settings menu over it (its text would smear in the
// generated ones) have DLSS-G off for their present.
void streamline_frame(const void* host, const void* shown, ID3D12Resource* shown_texture,
                      const std::array<uint32_t, 2>& size, const std::array<uint32_t, 2>& buffers,
                      const std::array<uint32_t, 4>& place, DXGI_FORMAT format, bool plain, uint32_t count,
                      void (*interface_alone)(void*, void*, void*), void* ctx) {
    // The picture's size in the window's buffers: what Streamline's pictures have.
    const std::array<uint32_t, 2> window{place[2], place[3]};
    VICIOUS_GPU_ZONE("frame generation: Streamline's inputs");
    if (count != SL_EACH.load(RELAXED)) {
        if (count == 0) {
            streamline_off();
            return;
        }
        SL_EACH.store(count, RELAXED);
        GENERATED_EACH.store(count, RELAXED);
        vicious_gpu_framecap_generated(count);
        logf(Level::Info, TARGET,
             "DLSS frame generation: on, {} generated to each frame of the title ({}x); Streamline presents and "
             "paces generated_each={}",
             count, count + 1, count);
    }
    if (count == 0) return;
    TITLE_FRAMES.fetch_add(1, RELAXED);
    std::optional<Inputs> inputs;
    {
        std::lock_guard one(SUBMITTED_LOCK);
        inputs = std::exchange(SUBMITTED, std::nullopt);
    }
    const uint64_t frame = vicious_gpu_reflex_presenting_frame();
    std::lock_guard earlier_lock(SL_EARLIER_LOCK);
    std::optional<View>& earlier = SL_EARLIER;
    static Stall stall;
    const auto off = [&](std::atomic<uint64_t>& counter, Aside why) {
        counter.fetch_add(1, RELAXED);
        ASIDE[why].fetch_add(1, RELAXED);
        // Right behind a generated frame: Streamline shows this one at once,
        // ahead of what it still paces, so each such place is said.
        if (earlier) {
            static std::atomic<uint32_t> said{0};
            if (said.fetch_add(1, RELAXED) < 64)
                logf(Level::Info, TARGET, "DLSS frame generation: frame {} is presented as it is: {} (the first 64 said)",
                     frame, ASIDE_TEXT[why]);
        }
        earlier.reset();
        stall.aside();
        vicious_gpu_streamline_dlssg(0, count);
        vicious_gpu_framecap_frame_generated(0);
    };
    if (plain) return off(STEPPED_ASIDE, ReadBack);
    if (vicious_gpu_menu_shown() != 0) return off(STEPPED_ASIDE, MenuOpen);
    if (!inputs) return off(NO_INPUTS, NoDispatch);
    const std::optional<View> seen = inputs->camera ? View::of(*inputs->camera, *inputs) : std::nullopt;
    if (!seen) return off(NO_CAMERA, NoCamera);
    const View& view = *seen;
    if (frame == 0) {
        // No Reflex marker carries this present: its constants would match
        // none.
        static std::atomic<bool> said{false};
        if (!said.exchange(true, RELAXED))
            log(Level::Warn, TARGET,
                "DLSS frame generation: a present without a Reflex frame; such frames are not generated to (said once)");
        return off(FAILED, NotGiven);
    }
    // Frame generation's history also starts anew when the render size or the
    // motion vectors' size changed since the frame before (a DLSS mode or
    // resolution change takes effect at the title's frame reset): no generated
    // frame is made from two frames of different sizes. And when the frame
    // before is more than GAP old (a hitch, a load): what moved in between is
    // too far apart to be drawn in the middle. (Under SL_EARLIER_LOCK.)
    constexpr Clock::duration GAP = std::chrono::milliseconds(500);
    static std::array<uint32_t, 2> last_render{}, last_vectors{};
    static Clock::time_point last_given{};
    const bool resized = earlier && (inputs->render != last_render || inputs->vectors_size != last_vectors);
    const Clock::time_point now = Clock::now();
    const bool gap = now - last_given > GAP;
    last_render = inputs->render;
    last_vectors = inputs->vectors_size;
    last_given = now;
    const bool reset = inputs->reset || !earlier || resized || gap;
    const View before = earlier.value_or(view);
    const auto [right, up, forward, position] = view.axes();
    const auto scale = [](float v) { return v == 0.0f ? 1.0f : v; };
    vicious_gpu_streamline_camera_t constants{};
    // Streamline's defaults written into the whole structure.
    vicious_gpu_streamline_camera_default(&constants);
    single(view.to_clip, constants.view_to_clip);
    single(view.from_clip, constants.clip_to_view);
    // VICIOUS_SLFG_STILL_CAMERA=1 (off unless set): the camera given stands
    // still where the defaults have it, its lens the title's own. Its motion
    // is then only what the motion vectors hold, which include the camera's,
    // so the two cannot disagree by part of a frame.
    const bool still = slfg_flag("VICIOUS_SLFG_STILL_CAMERA", 0) != 0;
    static std::atomic<int> said_still{-1};
    if (said_still.exchange(still ? 1 : 0, RELAXED) != (still ? 1 : 0))
        logf(Level::Info, TARGET, "DLSS frame generation: the camera given is {}",
             still ? "standing still (motion from the vectors alone)" : "the title's own, with its motion");
    if (!still) {
        single(view.clip_to_clip_of(before), constants.clip_to_prev_clip);
        single(before.clip_to_clip_of(view), constants.prev_clip_to_clip);
    }
    constants.jitter[0] = inputs->jitter[0];
    constants.jitter[1] = inputs->jitter[1];
    // Streamline wants the vectors normalised (a screen's width is 1): the
    // upscaler's scale (to pixels of the vectors' texture) over that size, as
    // Streamline asks for it.
    constants.mvec_scale[0] = scale(inputs->vectors_scale[0]) / float(std::max(inputs->vectors_size[0], 1u));
    constants.mvec_scale[1] = scale(inputs->vectors_scale[1]) / float(std::max(inputs->vectors_size[1], 1u));
    if (!still) {
        std::copy(position.begin(), position.end(), constants.position);
        std::copy(up.begin(), up.end(), constants.up);
        std::copy(right.begin(), right.end(), constants.right);
        std::copy(forward.begin(), forward.end(), constants.forward);
    }
    constants.near_plane = view.near_plane;
    constants.far_plane = view.far_plane;
    constants.fov = view.fov;
    constants.aspect = view.aspect;
    constants.depth_inverted = inputs->depth_inverted ? 1 : 0;
    // ghosting guesses, switchable without a rebuild (VICIOUS_SLFG_CAMERA,
    // _DILATED, _JITTERED = 0 or 1).
    constants.camera_motion_included = slfg_flag("VICIOUS_SLFG_CAMERA", 1);
    constants.motion_vectors_3d = 0;
    constants.reset = reset ? 1 : 0;
    constants.motion_vectors_dilated = slfg_flag("VICIOUS_SLFG_DILATED", 0);
    constants.motion_vectors_jittered = slfg_flag("VICIOUS_SLFG_JITTERED", inputs->vectors_jittered ? 1 : 0);
    if (vicious_gpu_streamline_set_constants(frame, &constants) == 0) return off(FAILED, NotGiven);
    std::lock_guard side_lock(SL_SIDE_LOCK);
    if (!SL_SIDE) SL_SIDE = Side::make();
    if (!SL_SIDE) return off(FAILED, NotGiven);
    Side& p = *SL_SIDE;
    // The HUD-less colour, at the back buffer's size: the title's picture
    // before its interface planes and our panel go over it (a copy where it
    // has the window's size, drawn stretched where not). With it DLSS-G
    // leaves the interface and the panel out of what it moves.
    const ComPtr<ID3D12Resource> hudless = size == window ? p.kept_for(size, format) : sl_drawn(p, Drawn::Stretched, window, format);
    const bool stretch = size != window;
    // The interface alone, colour and alpha (VICIOUS_SLFG_INTERFACE=0: not given),
    // so that a generated frame has it as it is in place of bent with what moves
    // behind it. Only in formats with an alpha of 8 bits.
    const bool alpha = format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM;
    const ComPtr<ID3D12Resource> interface_layer =
        interface_alone && hudless && alpha && slfg_flag("VICIOUS_SLFG_INTERFACE", 1) != 0
            ? sl_drawn(p, Drawn::Interface, window, format)
            : nullptr;
    bool tagged = false;
    const bool ran = p.run([&](ID3D12GraphicsCommandList* list) {
        // An open list of ours; the title's picture read where its layout
        // holds a copy's read or bracketed to where one does; our picture and
        // input copies in their states of rest, left in them.
        if (ID3D12Resource* kept = hudless.Get()) {
            if (stretch) {
                const auto [read, unread] = bracket(shown, ACCESS_SHADER_RESOURCE);
                record_textures(list, read);
                const D3D12_RESOURCE_BARRIER to_target = transition(kept, PICTURE_REST, D3D12_RESOURCE_STATE_RENDER_TARGET);
                list->ResourceBarrier(1, &to_target);
                vicious_gpu_planes_record(host, vicious_gpu_host_device(), list, kept, window[0], window[1],
                                          int32_t(format), shown_texture, int32_t(format), 0);
                const D3D12_RESOURCE_BARRIER to_rest = transition(kept, D3D12_RESOURCE_STATE_RENDER_TARGET, PICTURE_REST);
                list->ResourceBarrier(1, &to_rest);
                record_textures(list, unread);
            } else {
                const auto [read, unread] = bracket(shown, ACCESS_COPY_SOURCE);
                record_textures(list, read);
                const D3D12_RESOURCE_BARRIER to_copy = transition(kept, PICTURE_REST, D3D12_RESOURCE_STATE_COPY_DEST);
                list->ResourceBarrier(1, &to_copy);
                list->CopyResource(kept, shown_texture);
                const D3D12_RESOURCE_BARRIER to_rest = transition(kept, D3D12_RESOURCE_STATE_COPY_DEST, PICTURE_REST);
                list->ResourceBarrier(1, &to_rest);
                record_textures(list, unread);
            }
        }
        const auto tag = [](ID3D12Resource* texture, D3D12_RESOURCE_STATES state, uint32_t width, uint32_t height) {
            return vicious_gpu_streamline_tag_t{texture, uint32_t(state), 0, 0, width, height};
        };
        const vicious_gpu_streamline_tag_t depth =
            tag(inputs->copies->depth.Get(), INPUT_REST, inputs->render[0], inputs->render[1]);
        const vicious_gpu_streamline_tag_t vectors =
            tag(inputs->copies->vectors.Get(), INPUT_REST, inputs->vectors_size[0], inputs->vectors_size[1]);
        std::optional<vicious_gpu_streamline_tag_t> picture, over;
        if (hudless) picture = tag(hudless.Get(), PICTURE_REST, window[0], window[1]);
        if (ID3D12Resource* layer = interface_layer.Get()) {
            const D3D12_RESOURCE_BARRIER to_target = transition(layer, PICTURE_REST, D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(1, &to_target);
            constexpr float NONE[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            list->ClearRenderTargetView(D3D12_CPU_DESCRIPTOR_HANDLE{vicious_gpu_planes_target(host, layer)}, NONE, 0, nullptr);
            interface_alone(ctx, list, layer);
            const D3D12_RESOURCE_BARRIER to_rest = transition(layer, D3D12_RESOURCE_STATE_RENDER_TARGET, PICTURE_REST);
            list->ResourceBarrier(1, &to_rest);
            over = tag(layer, PICTURE_REST, window[0], window[1]);
        }
        // Live textures of ours and an open list of ours, for the call.
        tagged = vicious_gpu_streamline_tag(frame, list, &depth, &vectors, picture ? &*picture : nullptr,
                                            over ? &*over : nullptr, window == buffers ? nullptr : place.data()) != 0;
    });
    p.retire(std::make_shared<std::pair<ComPtr<ID3D12Resource>, std::shared_ptr<InputCopies>>>(hudless,
                                                                                               inputs->copies));
    if (!ran || !tagged) return off(FAILED, NotGiven);
    vicious_gpu_streamline_dlssg(1, count);
    earlier = view;
    RESETS.fetch_add(reset ? 1 : 0, RELAXED);
    // How DLSS-G stands (as of the last present), each frame: a change of
    // status is said at once, the rest every ten seconds or so.
    const auto state = sl_dlssg_state();
    // The cap leaves room for generated frames only while they are shown (or
    // that is not known): one that does not come costs the title no frames.
    vicious_gpu_framecap_frame_generated(!state || (*state)[1] >= 2 ? 1 : 0);
    if (state) {
        const auto [status, presented, most, sync_ok] = *state;
        SYNC_OK.store(sync_ok != 0, RELAXED);
        SYNC_KNOWN.store(true, RELAXED);
        // The panel's shown rate (F1) counts the frames Streamline added to
        // the last present.
        vicious_gpu_perf_presented_more(presented > 0 ? presented - 1 : 0);
        // The generated count of the frame-rate line: those Streamline showed,
        // none when it showed one frame or fewer, whatever was asked.
        GENERATED.fetch_add(presented > 1 ? presented - 1 : 0, RELAXED);
        // What the menu offers and a count asked for is held to: the most the
        // runtime has said (it can say 1 or 0 for a moment when it resumes).
        for (uint32_t had = DLSS_MOST.load(RELAXED); most > had && !DLSS_MOST.compare_exchange_weak(had, most, RELAXED);) {}
        static std::atomic<uint32_t> last_status{0};
        if (last_status.exchange(status, RELAXED) != status)
            logf(Level::Warn, TARGET,
                 "DLSS frame generation: DLSS-G status changed (0 fine; bits: 1 resolution too low, 2 Reflex not "
                 "seen, 4 HDR format, 8 constants invalid, 16 GetCurrentBackBufferIndex not called) status={:#x}",
                 status);
        // Asked for and not coming: off for this present, on again with the
        // next frame.
        if (const uint32_t tried = stall.presented(presented, status == 0)) {
            vicious_gpu_streamline_dlssg(0, count);
            if (tried <= 4 || std::has_single_bit(tried))
                logf(Level::Warn, TARGET,
                     "DLSS frame generation: on, the game in front, yet at least {} presents in a row showed one frame "
                     "each; switched off for one frame to start anew try={}",
                     Stall::QUIET, tried);
        }
        static std::mutex last_lock;
        static std::optional<Clock::time_point> last;
        std::lock_guard one(last_lock);
        if (!last || Clock::now() - *last >= std::chrono::seconds(10)) {
            last = Clock::now();
            std::array<uint64_t, ASIDES> n{};
            for (size_t i = 0; i < ASIDES; i++) n[i] = ASIDE[i].exchange(0, RELAXED);
            logf(Level::Info, TARGET,
                 "DLSS frame generation: running status={:#x} presented_each={} most_generated={} hudless={} "
                 "v_sync={}; since the last such line {} frames presented as they are ({} without a dispatch, {} "
                 "without a camera, {} not given, {} read back, {} under the settings menu), {} dispatches a later one "
                 "took the place of",
                 status, presented, most, hudless != nullptr,
                 !vsync_wanted() ? "off" : sync_ok != 0 ? "held to the refresh" : "cannot be held here",
                 n[NoDispatch] + n[NoCamera] + n[NotGiven] + n[ReadBack] + n[MenuOpen], n[NoDispatch], n[NoCamera],
                 n[NotGiven], n[ReadBack], n[MenuOpen], n[TakenOver]);
        }
    }
}

}  // namespace
}  // namespace vicious::gpu::present

using namespace vicious::gpu::present;

extern "C" {

uint32_t vicious_gpu_dlssfg_ask(uint32_t count) {
    ASKED.store(std::min(count, MOST_GENERATED), RELAXED);
    return wanted();
}

void vicious_gpu_dlssfg_status(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx) {
    const auto give = [&](const std::string& text) {
        sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
    };
    const uint32_t a = asked();
    if (a == 0) return give(std::string());
    const Offered o = offered();
    if (!o.ok) return give(std::format("Not there: {}.", o.why));
    // The layer's upscaler, whose dispatch gives the inputs: as the title was
    // last told, without fixing what it is told first.
    if (vicious_gpu_dlss_on() == 0) return give("Needs the layer's upscaler (DLSS) on.");
    const uint32_t count = std::min(a, o.most);
    std::string said = generated_each() != count
                           ? std::string("DLSS: taken at the title's next present.")
                           : std::format("DLSS generates {} to each frame ({}x); it rests while this menu is open.",
                                         count, count + 1);
    if (a > o.most) said += std::format(" Its most is {}x.", o.most + 1);
    give(said);
}

uint32_t vicious_gpu_dlssfg_generated_each(void) { return generated_each(); }

void vicious_gpu_vsync_set(int32_t on) {
    VSYNC.store(on != 0 ? 1 : 0, RELAXED);
    logf(Level::Info, TARGET, "V-sync: {}", on != 0 ? "on (presents wait for the screen's refresh)" : "off");
}

int32_t vicious_gpu_vsync_wanted(void) { return vsync_wanted() ? 1 : 0; }

uint32_t vicious_gpu_vsync_interval(void) {
    if (!vsync_wanted()) return 0;
    if (generated_each() == 0 || SYNC_OK.load(RELAXED)) return 1;
    static std::atomic<bool> said{false};
    if (SYNC_KNOWN.load(RELAXED) && !said.exchange(true, RELAXED))
        logf(Level::Warn, TARGET,
             "V-sync: DLSS frame generation says it cannot hold its presents to this screen's refresh here; they go "
             "at once while it runs (said once)");
    return 0;
}

int32_t vicious_gpu_dlssfg_needs_reflex(void) { return generated_each() != 0 || wanted() > 0 ? 1 : 0; }

void vicious_gpu_dlssfg_set_camera_source(int32_t (*source)(vicious_gpu_dlssfg_camera_t* out)) {
    CameraSource none = nullptr;
    CAMERA_SOURCE.compare_exchange_strong(none, source, std::memory_order_acq_rel);
}

void vicious_gpu_dlssfg_prepare(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx) {
    std::call_once(OFFERED_ONCE, [] { OFFERED.store(new Offered(available_dlss()), std::memory_order_release); });
    const Offered& o = *OFFERED.load(std::memory_order_acquire);
    const auto give = [&](const std::string& line) {
        sink(ctx, reinterpret_cast<const uint8_t*>(line.data()), line.size());
    };
    give(o.ok ? std::format("frame generation by DLSS available: at most {} generated to each frame of the title ({}x)",
                            o.most, o.most + 1)
              : std::format("frame generation by DLSS not there: {}", o.why));
    const uint32_t start = wanted(), a = asked();
    std::string how;
    if (start == 0) how = "off at the start";
    else if (start < a)
        how = std::format("by DLSS at the start, {} generated to each frame ({}x; asked {}x)", start, start + 1, a + 1);
    else how = std::format("by DLSS at the start, {} generated to each frame ({}x)", start, start + 1);
    give(std::format("frame generation {}; changed in the layer's menu, made at the first present it is on for", how));
}

void vicious_gpu_dlssfg_dispatched(const void* list, const struct vicious_gpu_host_list* parts, const void* title_list,
                                   const vicious_gpu_dlss_dispatched_t* d) {
    if (!list || !parts || !d) return;
    dispatched(list, parts, title_list, *d);
}

void vicious_gpu_dlssfg_submitted(const void* const* lists, size_t n) {
    if (n == 0 || !lists) return;
    submitted(lists, n);
}

void vicious_gpu_dlssfg_thrown_away(const void* title_list) { thrown_away(title_list); }

void vicious_gpu_dlssfg_present(const void* host, const void* shown, void* texture, const uint32_t* size,
                                const uint32_t* window, const uint32_t* place, int32_t format, int32_t plain,
                                void (*interface_alone)(void* ctx, void* list, void* target), void* ctx) {
    if (!host || !shown || !texture) return;
    streamline_frame(host, shown, static_cast<ID3D12Resource*>(texture), {size[0], size[1]}, {window[0], window[1]},
                     {place[0], place[1], place[2], place[3]}, DXGI_FORMAT(format), plain != 0, wanted(), interface_alone, ctx);
}

int32_t vicious_gpu_dlssfg_before_resize(void) {
    if (vicious_gpu_streamline_active() != 0 && SL_EACH.load(RELAXED) != 0) {
        // Off for the resize (DLSS-G presents on a thread of its own while
        // on); the next frame with inputs turns it on again. Refused, it still
        // holds the buffers.
        if (vicious_gpu_streamline_dlssg(0, SL_EACH.load(RELAXED)) == 0) return 0;
        {
            std::lock_guard earlier(SL_EARLIER_LOCK);
            SL_EARLIER.reset();
        }
        std::lock_guard side(SL_SIDE_LOCK);
        if (SL_SIDE) SL_SIDE->wait();
    }
    return 1;
}

#ifdef VICIOUS_DIAGNOSTICS
void vicious_gpu_dlssfg_report(double frames) {
    static std::mutex last_lock;
    static std::optional<Clock::time_point> last;
    double seconds = 0.0;
    {
        std::lock_guard one(last_lock);
        const Clock::time_point now = Clock::now();
        if (last) seconds = std::chrono::duration<double>(now - *last).count();
        last = now;
    }
    if (generated_each() == 0 && TITLE_FRAMES.load(RELAXED) == 0) return;
    const auto take = [](std::atomic<uint64_t>& v) { return double(v.exchange(0, RELAXED)); };
    const auto per_second = [&](double v) { return seconds > 0.0 ? v / seconds : 0.0; };
    const uint32_t each = generated_each();
    const std::string state = each == 0 ? std::string("off") : std::format("DLSS {}x", each + 1);
    const std::string generated = float_fixed(per_second(take(GENERATED)), 1);
    const std::string title = float_fixed(per_second(take(TITLE_FRAMES)), 1);
    const std::string copied = float_fixed(take(COPIED) / frames, 2);
    const std::string no_inputs = float_fixed(take(NO_INPUTS) / frames, 2);
    const std::string no_camera = float_fixed(take(NO_CAMERA) / frames, 2);
    const std::string stepped = float_fixed(take(STEPPED_ASIDE) / frames, 2);
    const std::string failed = float_fixed(take(FAILED) / frames, 2);
    const std::string resets = float_fixed(take(RESETS) / frames, 2);
    logf(Level::Debug, TARGET,
         "  frame generation {}: per second {} frames generated by DLSS, {} of the title's frames; per frame of the "
         "title {} input copies, {} presented as they are for no submitted dispatch, {} for no camera, {} read back "
         "at once or under the settings menu, {} failed (Reflex frame, constants, tags or list), {} resets; {} inputs "
         "of lists never submitted; since the start {} input copy pairs",
         state, generated, title, copied, no_inputs, no_camera, stepped, failed, resets, UNSUBMITTED.exchange(0, RELAXED),
         COPIES_MADE.load(RELAXED));
}
#endif

}  // extern "C"
