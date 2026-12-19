// The graphics layer's C++ modules (cpp\gpu\) on their own: the device's
// answers, fences, samplers, root view sizes, the queues' switches and frame
// pacing, the memory modules' plain rules (cpp\gpu\memory\) and the title
// memory mirror's (cpp\gpu\mirror\, its header only: the mirror's library
// is not linked here), with the host's calls and the mirror stubbed.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include "bridge/gpu.h"
#include "bridge/gpumem.h"
#include "bridge/gpumips.h"
#include "bridge/gpuqueue.h"
#include "gpu/mirror/shadow.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

struct Header {
    const void* const* functions;
    uint32_t bits;
    uint32_t refs;
};

int missing_calls = 0, gone = 0, released_held = 0, frames_begun = 0;

int32_t missing() {
    missing_calls++;
    return int32_t(0x80004001u);
}

template <typename F>
F slot(const void* object, size_t at) {
    return reinterpret_cast<F>(static_cast<const Header*>(object)->functions[at]);
}

}  // namespace

// ---- the stubs of the host's calls ----
extern "C" {
void vicious_gpu_log(int32_t, const char*, size_t, const char*, size_t) {}
int32_t vicious_gpu_log_enabled(int32_t, const char*, size_t) {
    return 0;
}
void vicious_gpu_table(size_t, int32_t, const void** out, size_t n) {
    for (size_t i = 0; i < n; i++) out[i] = reinterpret_cast<const void*>(&missing);
}
vicious_gpu_hresult vicious_gpu_answer(size_t, const uint8_t*, const void* found, const void** out) {
    if (!out) return int32_t(0x80004003u);
    *out = found;
    if (!found) return int32_t(0x80004002u);
    const_cast<Header*>(static_cast<const Header*>(found))->refs += 1;
    return 0;
}
void vicious_gpu_object_gone(const void*) {
    gone++;
}
void vicious_gpu_device_methods(const void**, size_t) {}
int32_t vicious_gpu_host_late(void) {
    return 0;
}
void vicious_gpu_host_settle_for_fence(void) {}
// The queues' release by a fence (2) is what a signal must cause.
void vicious_gpu_queue_release_held(int32_t all, uint32_t by) {
    if (all == 0 && by == 2) released_held++;
}
void vicious_gpu_copystat_fence_asked(size_t) {}
void vicious_gpu_copystat_fence_set(size_t) {}
void vicious_gpu_copystat_add(uint32_t, uint64_t) {}
// A frame begins with the host's tick.
void vicious_gpu_host_tick(void) {
    frames_begun++;
}
void vicious_gpu_stall_start(void) {}
void vicious_gpu_reflex_submit_begin(void) {}

// The memory modules' calls into the host (cpp\bridge\gpumem.h): no host,
// nothing timed, nothing kept.
void* vicious_gpu_host_device(void) {
    return nullptr;
}
void vicious_gpu_name(void*, const char*, size_t) {}
void vicious_gpu_fail(const char* text, size_t len) {
    std::printf("FAILED (fail): %.*s\n", int(len), text);
    std::exit(1);
}
uint64_t vicious_gpu_finished(void) {
    return 0;
}
uint64_t vicious_gpu_started(void) {
    return 0;
}
std::atomic<uint64_t> vicious_gpu_queue_frames{0};
void vicious_gpu_on_exit(void (*)(void)) {}
void* vicious_gpu_stall_begin(uint32_t, uint64_t) {
    return nullptr;
}
void vicious_gpu_stall_end(void*) {}
int32_t vicious_gpu_frame_thread(void) {
    return 0;
}
int32_t vicious_gpu_upload_buffer(size_t, uint64_t, void**, uint8_t**) {
    return 0;
}
int32_t vicious_gpu_video_memory(uint64_t*) {
    return 0;
}
int32_t vicious_gpu_video_memory_groups(uint64_t*) {
    return 0;
}
int32_t vicious_gpu_queue_clock(size_t, uint64_t*, uint64_t*) {
    return 0;
}
int32_t vicious_gpu_mips_kept(int32_t, uint64_t* bytes) {
    *bytes = 0;
    return 1;
}
uint64_t vicious_gpu_mips_given_up_bytes(void) {
    return 0;
}
uint64_t vicious_gpu_place_line_for(uint64_t budget) {
    return budget;
}
void vicious_gpu_place_looked(uint64_t, uint64_t, uint64_t) {}
void vicious_gpu_tablefill_report(double) {}
void vicious_gpu_stage_ways_report(double) {}
void vicious_gpu_retire_with(void (*f)(void*), void* ctx) {
    f(ctx);
}
void vicious_gpu_retire_resource(void*) {}
void vicious_gpu_tiles_send(int32_t, void (*)(void*, void*), void*) {}
void vicious_gpu_geometry_tiles_sent(void) {}
uint64_t vicious_gpu_split_vm_begin(void) {
    return 0;
}
void vicious_gpu_split_vm_end(uint64_t) {}
int32_t vicious_gpu_split_this_class(void) {
    return 0;
}
int32_t vicious_gpu_regions_is_wc_heap(uint32_t, uint64_t, uint32_t) {
    return 0;
}
void vicious_gpu_pipeline_kept(uint64_t out[4]) {
    for (int i = 0; i < 4; ++i) out[i] = 0;
}
void vicious_gpu_shadow_ram_figures(uint64_t out[10]) {
    for (int i = 0; i < 10; ++i) out[i] = 0;
}
uint64_t vicious_gpu_regions_told(void) {
    return 0;
}
void vicious_gpu_regions_reservation_ranges(void (*)(void*, size_t, size_t), void*) {}
int32_t vicious_gpu_drivercache_figures(uint64_t out[5]) {
    for (int i = 0; i < 5; ++i) out[i] = 0;
    return 0;
}
int32_t vicious_gpu_drivercache_is_driver_cache(const uint16_t*, size_t) {
    return 0;
}
void vicious_gpu_drivercache_start(void) {}
void vicious_gpu_memman_start(void) {}
uint64_t vicious_gpu_shadow_ram_trim_pool(void) {
    return 0;
}
int32_t vicious_gpu_mips_ahead_run(void*) {
    return 0;
}
void vicious_gpu_mips_ahead_drop(void*) {}
void vicious_gpu_pieces_released(size_t, size_t) {}
void vicious_gpu_rt_window_opened(uint64_t, uint64_t) {}
void vicious_gpu_rt_released(size_t, size_t) {}
void vicious_gpu_texevents_unmapped(size_t, size_t) {}
void vicious_gpu_texevents_placed_in(uint64_t, uint64_t, uint64_t* out) {
    out[0] = out[1] = out[2] = 0;
}
}

namespace {

void test_console() {
    size_t g = 0, s = 0;
    vicious_gpu_console_title_memory(0, &g, &s);
    check(g == (size_t(10) << 30) && s == (size_t(7) << 30) / 2, "Series X title memory");
    vicious_gpu_console_title_memory(1, &g, &s);
    check(g == 0 && s == size_t(7776) << 20, "Series S title memory");
    check(vicious_gpu_console_current() == 0, "Series X unless told");
    vicious_gpu_console_set(1);
    check(vicious_gpu_console_current() == 1, "Series S once set");
    vicious_gpu_console_set(0);
}

void test_sampler() {
    uint32_t w[27] = {};
    auto bits = [](float f) {
        uint32_t u;
        std::memcpy(&u, &f, 4);
        return u;
    };
    w[1] = 1, w[2] = 1, w[3] = 2;  // bilinear, linear mips
    w[6] = 1, w[7] = 3, w[8] = 4;
    w[9] = bits(0.5f), w[10] = bits(8.0f), w[11] = bits(-1.0f);
    w[13] = 8;
    vicious_gpu_sampler_desc d{};
    vicious_gpu_sampler_console(w, &d);
    check(d.filter == 0x15, "trilinear filter");
    check(d.address[0] == 1 && d.address[1] == 3 && d.address[2] == 4, "address modes");
    check(d.anisotropy == 1 && d.compare == 1, "no anisotropy, no comparison");
    check(d.min_lod == 0.5f && d.max_lod == 8.0f && d.bias == -1.0f, "LODs");
    w[1] = 3, w[13] = 40, w[16] = 4, w[3] = 0;
    vicious_gpu_sampler_console(w, &d);
    check(d.filter == (0x80 | 0x55), "anisotropic comparison filter");
    check(d.anisotropy == 16, "anisotropy clamped to 16");
    check(d.max_lod == 0.5f, "no mip filter: mip 0 only");
    w[5] = 2;
    vicious_gpu_sampler_console(w, &d);
    check(d.filter == (3 << 7 | 0x55), "maximum filter mode");
}

const void* make_device() {
    uint32_t parameters[8] = {0x00020004};
    const void* device = nullptr;
    check(vicious_gpu_device_create(nullptr, parameters, vicious_gpu_device_iid, &device) == 0 && device,
          "the device is made");
    check(device == vicious_gpu_device(), "one device");
    check(vicious_gpu_device_is(vicious_gpu_device_iid) == 1, "the device's interface");
    return device;
}

void test_device(const void* device) {
    using Check = int32_t (*)(const void*, uint32_t, void*, uint32_t);
    auto check_support = slot<Check>(device, 13);
    struct {
        uint32_t count;
        const uint32_t* requested;
        uint32_t highest;
    } levels{};
    uint32_t asked[3] = {0xb000, 0xc100, 0xc300};
    levels.count = 3;
    levels.requested = asked;
    check(check_support(device, 2, &levels, sizeof(levels)) == 0 && levels.highest == 0xc100,
          "the highest supported feature level");
    uint32_t options[16] = {};
    check(check_support(device, 0, options, sizeof(options)) == 0 && options[9] == 40, "options");
    check(check_support(device, 0, options, 4) == int32_t(0x80070057u), "a short options query refused");
    uint32_t ms[4] = {0, 4, 0, 0};
    check(check_support(device, 4, ms, sizeof(ms)) == 0 && ms[3] == 1, "4x multisampling");
    ms[1] = 3;
    check(check_support(device, 4, ms, sizeof(ms)) == 0 && ms[3] == 0, "no 3x multisampling");
    using Nodes = uint32_t (*)(const void*);
    check(slot<Nodes>(device, 7)(device) == 1, "one node");
    using Missing = int32_t (*)();
    int before = missing_calls;
    slot<Missing>(device, 150)();
    check(missing_calls == before + 1, "an unwritten slot logs and fails");
}

void test_fence(const void* device) {
    using Create = int32_t (*)(const void*, uint64_t, uint32_t, const uint8_t*, const void**);
    const uint8_t fence_iid[16] = {0xcf, 0x3d, 0x75, 0x0a, 0xd8, 0xc4, 0x91, 0x4b,
                                   0xad, 0xf6, 0xbe, 0x5a, 0x60, 0xd9, 0x5a, 0x76};
    const void* fence = nullptr;
    check(slot<Create>(device, 36)(device, 5, 0, fence_iid, &fence) == 0 && fence, "a fence is made");
    check(vicious_gpu_fence_value(fence) == 5, "its initial value");
    using Address = uint64_t (*)(const void*);
    uint64_t at = slot<Address>(fence, 12)(fence);
    check(at == reinterpret_cast<uint64_t>(fence) + 16, "its value right after the header");
    vicious_gpu_fence_signal(fence, 9);
    check(vicious_gpu_fence_value(fence) == 9 && *reinterpret_cast<const uint64_t*>(at) == 9, "a signal moves it");
    check(released_held == 1, "a signal lets waiting queues run on");
    using Release = uint32_t (*)(const void*);
    check(slot<Release>(fence, 2)(fence) == 0 && gone == 1, "the last release frees it");
    const uint8_t other[16] = {1};
    const void* none = reinterpret_cast<const void*>(1);
    check(slot<Create>(device, 36)(device, 0, 0, other, &none) == int32_t(0x80004002u) && !none,
          "a fence asked for as another interface is refused");
}

void test_signature(const void* device) {
    using Create = int32_t (*)(const void*, const void*, const void*, const uint8_t*, const void**);
    const uint8_t iid[16] = {0x7c, 0x79, 0x6a, 0xc3, 0x80, 0xec, 0x0a, 0x4f,
                             0x89, 0x85, 0xa7, 0xb2, 0x47, 0x50, 0x82, 0xd1};
    uint32_t args[2][4] = {{1, 0, 0, 0}, {3, 7, 0, 0}};
    struct {
        uint32_t stride, count;
        const void* arguments;
        uint32_t nodes;
    } desc{32, 2, args, 0};
    const void* signature = nullptr;
    check(slot<Create>(device, 41)(device, &desc, nullptr, iid, &signature) == 0 && signature, "a command signature");
    uint32_t stride = 0;
    size_t count = 0;
    const uint32_t* a = vicious_gpu_signature_layout(signature, &stride, &count);
    check(a && stride == 32 && count == 2 && a[4] == 3 && a[5] == 7, "its layout");
    check(vicious_gpu_signature_layout(nullptr, &stride, &count) == nullptr, "no layout without one");
}

void test_rootsize() {
    uint64_t size = 0;
    check(vicious_gpu_rootsize_bound(0, 0, 1, 0x1000, &size) == 0, "nothing without the hooks");
    vicious_gpu_rootsize_hooked();
    vicious_gpu_rootsize_learned(0, 0x1000, 256);
    check(vicious_gpu_rootsize_bound(1, 0, 1, 0x1000, &size) == 0, "not the other kind's");
    check(vicious_gpu_rootsize_bound(0, 1, 1, 0x1000, &size) == 0, "never an unordered access view's");
    check(vicious_gpu_rootsize_bound(0, 0, 1, 0x2000, &size) == 0, "not another address");
    check(vicious_gpu_rootsize_bound(0, 0, 1, 0x1000, &size) == 1 && size == 256, "the bind takes the size");
    check(vicious_gpu_rootsize_bound(0, 0, 1, 0x1000, &size) == 0, "used up");
    vicious_gpu_rootsize_learned(1, 0x3000, 64);
    bool other_thread = true;
    std::thread([&] {
        uint64_t s = 0;
        other_thread = vicious_gpu_rootsize_bound(1, 0, 0, 0x3000, &s) != 0;
    }).join();
    check(!other_thread, "not another thread's");
}

void test_queues() {
    check(vicious_gpu_queues_for_kind(2) == 1 && vicious_gpu_queues_for_kind(0) == 0, "compute queues on compute");
    check(vicious_gpu_queues_compute_queue() == 0 && vicious_gpu_queues_title_allocator_kind(2) == 0,
          "a direct queue unless asked");
}

void test_frame(const void* device) {
    using Wait = int32_t (*)(const void*, uint32_t, uint32_t, const uint8_t*, uint32_t, uint64_t*);
    auto wait = slot<Wait>(device, 80);
    uint64_t token = 0;
    // A poll that times out at once, with the token on time-out.
    check(wait(device, 0, 0, nullptr, 2, &token) == 1 && token == 1, "a poll's token on time-out");
    check(vicious_gpu_frame_count == 1 && frames_begun == 1, "the frame begun");
    uint64_t kept = 77;
    check(wait(device, 0, 0, nullptr, 0, &kept) == 1 && kept == 77, "a poll without the flag keeps its token");
    // A blocking wait for the flip ends on the next tick.
    check(wait(device, 2, 100, nullptr, 0, &kept) == 0, "a blocking wait ends on a tick");
    using Stats = int32_t (*)(const void*, uint64_t, uint32_t, uint32_t*, uint8_t*);
    uint32_t count = 9;
    check(slot<Stats>(device, 81)(device, 0, 0, &count, nullptr) == 0 && count == 0, "no statistics");
    check(vicious_gpu_framewaits_call(0) == 0, "no timing without VICIOUS_CARD_TIMES");
}

}  // namespace

void test_memory() {
    // The memory saver: on up to 32 GiB installed, the low-RAM warning below
    // it; neither when the amount is not known.
    constexpr uint64_t GIB = uint64_t(1024) * 1024;  // KiB
    struct Case {
        uint64_t kib;
        int32_t saver, warn;
    } cases[] = {{0, 0, 0},        {16 * GIB, 1, 1},     {24 * GIB, 1, 1},     {32 * GIB, 1, 0},
                 {48 * GIB, 0, 0}, {64 * GIB, 0, 0},     {32 * GIB - 1, 1, 1}, {32 * GIB + 1, 0, 0}};
    for (const Case& c : cases) {
        check(vicious_gpu_memory_saver_policy(c.kib, 0) == c.saver, "memory saver on through 32 GiB");
        check(vicious_gpu_memory_saver_policy(c.kib, 1) == c.warn, "low-RAM warning below 32 GiB");
    }
    vicious_gpu_memory_saver_set(1);
    check(vicious_gpu_memory_saver_enabled() == 1, "memory saver on when asked");
    vicious_gpu_memory_saver_set(0);
    check(vicious_gpu_memory_saver_enabled() == 0, "memory saver off when asked");

    // The frame CSV's columns: each header names as many columns as it adds.
    auto columns = [](const char* h) {
        size_t n = 0;
        for (const char* p = h; *p; p++) n += *p == ',';
        return n;
    };
    check(columns(vicious_gpu_frametime_header()) == 7, "card frame-time header: 7 columns");
    check(columns(vicious_gpu_busacct_header()) == 8, "bus header: 8 columns");
    check(columns(vicious_gpu_texmake_header()) == 24, "texture-make header: 24 columns");

    // The pools keep their names.
    size_t len = 0;
    const char* first = vicious_gpu_hostmem_pool_name(0, &len);
    check(first && len > 0, "pool 0 has a name");
}

void test_mirror() {
    using vicious::gpu::mirror::byaddr_idle_frames;
    using vicious::gpu::mirror::byaddr_orphaned;
    const uint64_t idle = byaddr_idle_frames();
    // A numbered copy another holder still has (the table that hands it
    // out, a list that reads it) keeps its number however long ago it was
    // named: its pages stay as shaders reach them.
    for (size_t holders : {size_t(2), size_t(3), size_t(64)}) {
        check(!byaddr_orphaned(holders, 0, 0), "a copy with more holders, named this frame, keeps its number");
        check(!byaddr_orphaned(holders, 0, idle), "a copy with more holders, idle, keeps its number");
        check(!byaddr_orphaned(holders, 0, UINT32_MAX), "a copy with more holders, idle for a run, keeps its number");
    }
    // One only the table holds goes once nothing named it for the idle
    // frames, and not a frame earlier: the lists recorded while it was
    // named have run by then.
    const uint64_t used = 100;
    for (uint64_t now = used; now < used + idle; now++) {
        check(!byaddr_orphaned(1, used, now), "a copy only the table holds stays until idle");
    }
    check(byaddr_orphaned(1, used, used + idle), "a copy only the table holds goes once idle");
    check(byaddr_orphaned(1, used, used + 10 * idle), "a copy only the table holds goes when long idle");
    // Named in a frame after the one asked about (another thread moved the
    // frame on): not idle.
    check(!byaddr_orphaned(1, used, used - 1), "a copy named after the frame asked about stays");
}

// The pipeline, view and descriptor modules' checks (test_gpu_pipeline.cpp,
// test_views.cpp, test_texevents.cpp, test_descriptors.cpp).
void test_drivercache();
int test_gpu_pipeline_failures();
void test_views_bufobj();
void test_views_viewhold();
void test_views_nullviews();
void test_views_halves();
int test_views_failures();
void test_texevents_levels();
void test_texevents_sizes();
void test_texevents_runs();
void test_texevents_views();
void test_texevents_same();
void test_texevents_waits();
int test_texevents_failures();
void test_descriptor_ownerless();
void test_descriptor_layouts();
int test_descriptors_failures();
void test_cullfirst_names();
void test_cullfirst_chain();
int test_cullfirst_failures();
void test_commands_layouts();
void test_commands_numbers();
void test_commands_barrier();
int test_commands_failures();
void test_renderfast_trace_flags();
int test_renderfast_failures();
void test_stall_numbers();
void test_stall_dates();
int test_stall_failures();
void test_queue_frame_end_waits();
void test_queue_values_on_56_bits();
int test_queue_failures();
void test_rtparts_aligned_and_filtered();
int test_rtparts_failures();
void test_mfgparts_clamp_pattern();
void test_mfgparts_menu_key();
int test_mfgparts_failures();
void test_dlssparts_crop_grid_padding();
int test_dlssparts_failures();

int main() {
    test_console();
    test_sampler();
    const void* device = make_device();
    test_device(device);
    test_fence(device);
    test_signature(device);
    test_rootsize();
    test_queues();
    test_memory();
    test_mirror();
    test_frame(device);
    test_drivercache();
    test_views_bufobj();
    test_views_viewhold();
    test_views_nullviews();
    test_views_halves();
    test_texevents_levels();
    test_texevents_sizes();
    test_texevents_runs();
    test_texevents_views();
    test_texevents_same();
    test_texevents_waits();
    test_descriptor_ownerless();
    test_descriptor_layouts();
    test_cullfirst_names();
    test_cullfirst_chain();
    test_commands_layouts();
    test_commands_numbers();
    test_commands_barrier();
    test_renderfast_trace_flags();
    test_stall_numbers();
    test_stall_dates();
    test_queue_frame_end_waits();
    test_queue_values_on_56_bits();
    test_rtparts_aligned_and_filtered();
    test_mfgparts_clamp_pattern();
    test_mfgparts_menu_key();
    test_dlssparts_crop_grid_padding();
    const int all = failures + test_gpu_pipeline_failures() + test_views_failures() + test_texevents_failures() +
                    test_descriptors_failures() + test_cullfirst_failures() +
                    test_commands_failures() + test_renderfast_failures() +
                    test_stall_failures() + test_queue_failures() + test_rtparts_failures() +
                    test_mfgparts_failures() + test_dlssparts_failures();
    if (all == 0) std::printf("gpu: all checks passed\n");
    return all == 0 ? 0 : 1;
}
