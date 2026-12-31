// The graphics layer's C++ modules (cpp\gpu\) on their own: the device's
// answers, fences, samplers, root view sizes, the queues' switches and frame
// pacing, the memory modules' plain rules (cpp\gpu\memory\) and the title
// memory mirror's (cpp\gpu\mirror\, its header only: the mirror's library
// is not linked here), with the host's calls and the mirror stubbed.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include "bridge/gpu.h"
#include "bridge/gpumem.h"
#include "bridge/gpumips.h"
#include "bridge/gpuqueue.h"
#include "gpu/mips/turn.h"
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

// (test_staging.cpp: the last submission finished, and its upload memory.)
extern uint64_t test_finished;
int32_t test_upload_buffer(void** buffer, uint8_t** data);

// ---- the stubs of the host's calls ----
extern "C" {
void vicious_gpu_log(int32_t, const char*, size_t, const char*, size_t) {}
// (gpu/share.cpp: a thread of the idle-core team starts.)
void vicious_gpu_layer_thread_starts(void) {}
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
uint64_t vicious_gpu_host_textures_leaving(void) { return 0; }
// The queues' release by a fence (2) is what a signal must cause.
void vicious_gpu_queue_release_held(uint32_t by) {
    if (by == 2) released_held++;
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
void vicious_gpu_reflex_sent(void) {}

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
    return test_finished;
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
int32_t vicious_gpu_upload_buffer(size_t, uint64_t, void** buffer, uint8_t** data) {
    return test_upload_buffer(buffer, data);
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
void vicious_gpu_place_looked(uint64_t, uint64_t) {}
void vicious_gpu_tablefill_report(double) {}
void vicious_gpu_retire_with(void (*f)(void*), void* ctx) {
    f(ctx);
}
void vicious_gpu_retire_resource(void*) {}
void vicious_gpu_tiles_send(int32_t, void (*)(void*, void*), void*) {}
int32_t vicious_gpu_host_tiles_home(uint64_t, const vicious_gpu_copy_up*, size_t) { return 0; }
int32_t vicious_gpu_hostdev_world_shown(void) { return 0; }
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
uint64_t vicious_gpu_regions_told(void) {
    return 0;
}
void vicious_gpu_drivercache_start(void) {}
void vicious_gpu_indirect_programs(void) {}
void vicious_gpu_draw_mirror_programs(void) {}
void vicious_gpu_draw_shadow_programs(void) {}
void vicious_gpu_note_warning(const char*, const char*) {}
void vicious_gpu_mips_ahead_run(void*) {}
void vicious_gpu_mips_ahead_drop(void*) {}
void vicious_gpu_pieces_released(size_t, size_t) {}
void vicious_gpu_rt_window_opened(uint64_t, uint64_t) {}
void vicious_gpu_rt_released(size_t, size_t) {}
void vicious_gpu_texevents_unmapped(size_t, size_t) {}
void vicious_gpu_texevents_placed_in(uint64_t, uint64_t, uint64_t* out) {
    out[0] = out[1] = out[2] = 0;
}
}
namespace vicious::gpu::resource {
uint64_t texspares_bytes() { return 0; }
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
    check(d.filter == (0x80 | 0x55), "a comparison wins over the maximum filter mode");
    w[16] = 1;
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
    // A queue's signal raises only; the title's own may set the value back.
    std::atomic<bool> met{false}, met_below{false};
    vicious_gpu_fence_watch(fence, 12, &met);
    vicious_gpu_fence_watch(fence, 9, &met_below);
    check(!met && met_below, "a watch knows whether the value is there already");
    vicious_gpu_fence_reached(fence, 12);
    vicious_gpu_fence_reached(fence, 11);
    check(vicious_gpu_fence_value(fence) == 12, "a queue's signal never lowers it");
    vicious_gpu_fence_set(fence, 3);
    check(vicious_gpu_fence_value(fence) == 3 && met, "a watch keeps that the value was there");
    vicious_gpu_fence_unwatch(fence, &met);
    vicious_gpu_fence_unwatch(fence, &met_below);
    // A wait without an event stands until the value is there.
    using WaitFor = int32_t (*)(const void*, uint64_t, void*);
    std::thread later([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        vicious_gpu_fence_reached(fence, 20);
    });
    check(slot<WaitFor>(fence, 9)(fence, 20, nullptr) == 0 && vicious_gpu_fence_value(fence) == 20,
          "a wait without an event ends with the signal");
    later.join();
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
    // Blocking waits for the flip: one sixtieth from one's end to the next's.
    check(wait(device, 2, 100, nullptr, 0, &kept) == 0, "a blocking wait ends on its event");
    const auto first = std::chrono::steady_clock::now();
    check(wait(device, 2, 100, nullptr, 0, &kept) == 0 && wait(device, 2, 100, nullptr, 0, &kept) == 0, "and the next two");
    check(std::chrono::steady_clock::now() - first >= std::chrono::milliseconds(31), "two intervals on, no sooner");
    using Stats = int32_t (*)(const void*, uint64_t, uint32_t, uint32_t*, uint8_t*);
    uint32_t count = 9;
    check(slot<Stats>(device, 81)(device, 0, 0, &count, nullptr) == 0 && count == 0, "no statistics");
    check(vicious_gpu_framewaits_call(0) == 0, "no timing without VICIOUS_CARD_TIMES");
}

}  // namespace

void test_memory() {
    // Cave saver: on up to 32 GiB installed; not when amount no smelled.
    constexpr uint64_t GIB = uint64_t(1024) * 1024;  // KiB
    struct Case {
        uint64_t kib;
        int32_t saver;
    } cases[] = {{0, 0},        {16 * GIB, 1}, {24 * GIB, 1},     {32 * GIB, 1},
                 {48 * GIB, 0}, {64 * GIB, 0}, {32 * GIB - 1, 1}, {32 * GIB + 1, 0}};
    for (const Case& c : cases) check(vicious_gpu_memory_saver_policy(c.kib) == c.saver, "memory saver on through 32 GiB");
    vicious_gpu_memory_saver_set(1);
    check(vicious_gpu_memory_saver_enabled() == 1, "memory saver on when asked");
    vicious_gpu_memory_saver_set(0);
    check(vicious_gpu_memory_saver_enabled() == 0, "memory saver off when asked");

    // The pools keep their names.
    size_t len = 0;
    const char* first = vicious_gpu_hostmem_pool_name(0, &len);
    check(first && len > 0, "pool 0 has a name");
}

// The uploads that leave out the pages the card has: after each, the card's
// bytes are the title's.
void test_changed_pages() {
    using vicious::gpu::mirror::LastUpload;
    constexpr size_t PAGE = LastUpload::PAGE_BYTES, STEP = LastUpload::STEP;
    uint64_t seed = 0x9E3779B97F4A7C15;
    auto below = [&](size_t n) {
        seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17;
        return size_t(seed % n);
    };
    auto upload = [](LastUpload& last, const std::vector<uint8_t>& title, std::vector<uint8_t>& card) {
        std::vector<uint8_t> staged(title.size(), 0xEE);
        auto parts = last.take(staged.data(), title.size(),
                               [&](size_t at, uint8_t* to, size_t n) { std::memcpy(to, title.data() + at, n); });
        for (const auto& [at, n] : parts) std::memcpy(card.data() + at, staged.data() + at, size_t(n));
        return parts;
    };
    for (size_t len : {size_t(1), size_t(100), PAGE, PAGE + 1, STEP - 1, STEP, STEP + PAGE + 7, 5 * STEP + 33}) {
        std::vector<uint8_t> title(len, 7), card(len, 0);
        LastUpload last;
        bool same = true;
        for (int round = 0; round < 200; round++) {
            for (size_t k = below(4); k-- > 0;) {
                const size_t at = below(len), n = 1 + below(std::min<size_t>(len - at, 9000));
                std::memset(title.data() + at, int(below(256)), n);
            }
            upload(last, title, card);
            same &= card == title;
        }
        check(same, "the card has the title's bytes after every upload");
    }
    if (!LastUpload::supported()) return;
    const size_t len = 3 * STEP + PAGE + 100;
    std::vector<uint8_t> title(len, 1), card(len, 0);
    LastUpload last;
    upload(last, title, card);
    check(upload(last, title, card).size() == 1, "a buffer's second upload is whole, and kept");
    check(upload(last, title, card).empty(), "nothing goes up where nothing changed");
    for (size_t bit = 0; bit < 8 * PAGE; bit++) {
        title[STEP + bit / 8] ^= uint8_t(1u << (bit % 8));
        const auto parts = upload(last, title, card);
        if (parts.size() == 1 && parts[0].first == STEP && parts[0].second == PAGE) continue;
        check(false, "one changed bit takes its page up and no other");
        break;
    }
    last.others_write();
    card[5] = 9;
    upload(last, title, card);
    check(card == title, "once shaders can write the buffer its uploads are whole");
    upload(last, title, card);
    card[PAGE] = 9;
    upload(last, title, card);
    check(card == title, "and stay whole");
}

// The pipeline, view and descriptor modules' checks (test_gpu_pipeline.cpp,
// test_views.cpp, test_texevents.cpp, test_descriptors.cpp).
void test_drivercache();
void test_big_first();
void test_likely();
void test_faults();
void test_depth_offset();
void test_driver_cache_gone();
int test_gpu_pipeline_failures();
void test_views_bufobj();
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
void test_commands_layouts();
void test_commands_numbers();
void test_commands_pool_pack();
void test_commands_pool_used();
void test_commands_barrier();
void test_commands_woken();
int test_commands_failures();
void test_rt_build_flags();
int test_rt_build_flags_failures();
void test_stall_numbers();
void test_stall_dates();
int test_stall_failures();
void test_spares_allocators();
void test_spares_unneeded();
void test_spares_textures();
void test_spares_states();
int test_spares_failures();
void test_rtparts_aligned_and_filtered();
void test_listwork_across_threads();
int test_rtparts_failures();
void test_mfgparts_clamp_pattern();
void test_mfgparts_menu_key();
int test_mfgparts_failures();
void test_dlssparts_crop_grid_padding();
void test_dlssparts_room();
int test_dlssparts_failures();
void test_staging_arenas();
int test_staging_failures();

// Which queued texture copies wait for a later drain (cpp\gpu\mips\turn.h),
// on made-up queues: each texture's ops keep their order whatever waits, what
// must go goes, and nothing waits for ever.
static void test_mips_turns() {
    using vicious::gpu::mips::Turn;
    using vicious::gpu::mips::Turns;
    uint32_t seed = 12345;
    const auto roll = [&](uint32_t n) {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) % n;
    };
    struct Queued {
        Turn op;
        size_t number;
        int waited;
    };
    bool order = true, now_goes = true, memory = true, ends = true, some_wait = false, share_holds = true;
    for (int run = 0; run < 400; run++) {
        // 24 hide paintings; each op scratches one from older one, as sheds skin.
        static const char textures[27] = {};
        bool made[24];
        for (bool& m : made) m = roll(3) != 0;
        std::vector<Queued> queue;
        std::vector<size_t> went;
        std::vector<Turn> all;
        for (int drain = 0; drain < 40; drain++) {
            for (uint32_t n = drain < 20 ? roll(12) : 0; n > 0; n--) {
                const uint32_t into = roll(24), kind = roll(4);
                Turn op;
                op.into = textures + into;
                op.shows = kind == 3;
                op.older = op.shows && roll(4) != 0;
                op.copies = op.shows ? 0 : 1 + roll(6);
                if (kind == 2) op.from = textures + roll(24);
                queue.push_back({op, all.size(), 0});
                all.push_back(op);
            }
            std::vector<Turn> ops;
            for (Queued& q : queue) {
                q.op.late = q.waited >= 8;
                ops.push_back(q.op);
            }
            Turns turns(ops);
            for (int i = 0; i < 24; i++)
                if (turns.now(textures + i) || roll(6) == 0) made[i] = true;
            const auto there = [&](const void* t) { return made[static_cast<const char*>(t) - textures]; };
            size_t eaten = 0;
            const std::vector<bool> waits = turns.waiting(ops, 10, eaten, there);
            // The share is spent across sends: with it gone, what may wait waits, and a coarser change does not.
            {
                size_t used_up = 10;
                const std::vector<bool> again = Turns(ops).waiting(ops, 10, used_up, there);
                for (size_t i = 0; i < ops.size(); i++) share_holds &= !waits[i] || again[i];
                Turn coarse;
                coarse.into = textures + 24;
                coarse.copies = 3;
                coarse.back = true;
                const std::vector<Turn> one{coarse};
                size_t spent = 10;
                share_holds &= !Turns(one).waiting(one, 10, spent, [](const void*) { return true; })[0] && spent == 13;
                // One texture that waited three frames goes past a spent share, the next one does not.
                Turn aged;
                aged.into = textures + 25;
                aged.copies = 2;
                aged.old = true;
                Turn other = aged;
                other.into = textures + 26;
                const std::vector<Turn> two{aged, aged, other};
                size_t over = 10;
                const std::vector<bool> held = Turns(two).waiting(two, 10, over, [](const void*) { return true; });
                share_holds &= !held[0] && !held[1] && held[2] && over == 14;
            }
            std::vector<Queued> later;
            for (size_t i = 0; i < queue.size(); i++) {
                const Turn& op = queue[i].op;
                if (waits[i]) {
                    some_wait = true;
                    now_goes &= !op.late && !(op.shows && !op.older);
                    queue[i].waited++;
                    later.push_back(queue[i]);
                } else {
                    memory &= there(op.into) && (!op.from || there(op.from));
                    went.push_back(queue[i].number);
                }
            }
            queue = std::move(later);
        }
        ends &= queue.empty() && went.size() == all.size();
        // An op after one that writes a texture it reads or writes went after it.
        std::vector<size_t> place(all.size());
        for (size_t i = 0; i < went.size(); i++) place[went[i]] = i;
        for (size_t a = 0; a < all.size(); a++)
            for (size_t b = a + 1; b < all.size(); b++)
                if ((all[a].into == all[b].into || all[a].into == all[b].from) && place[a] > place[b]) order = false;
    }
    check(order, "texture copies left for later: each texture's ops in their order");
    check(now_goes, "texture copies left for later: none of those that must go");
    check(memory, "texture copies left for later: none goes whose texture has no memory");
    check(ends, "texture copies left for later: every one goes in the end");
    check(some_wait, "texture copies left for later: some waited");
    check(share_holds, "texture copies left for later: a share spent across sends, coarser changes go on");
}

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
    test_changed_pages();
    test_frame(device);
    test_drivercache();
    test_big_first();
    test_mips_turns();
    test_likely();
    test_faults();
    test_depth_offset();
    test_driver_cache_gone();
    test_views_bufobj();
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
    test_commands_layouts();
    test_commands_numbers();
    test_commands_pool_pack();
    test_commands_pool_used();
    test_commands_barrier();
    test_commands_woken();
    test_rt_build_flags();
    test_stall_numbers();
    test_stall_dates();
    test_spares_allocators();
    test_spares_unneeded();
    test_spares_textures();
    test_spares_states();
    test_rtparts_aligned_and_filtered();
    test_listwork_across_threads();
    test_mfgparts_clamp_pattern();
    test_mfgparts_menu_key();
    test_dlssparts_crop_grid_padding();
    test_dlssparts_room();
    test_staging_arenas();
    const int all = failures + test_gpu_pipeline_failures() + test_views_failures() + test_texevents_failures() +
                    test_descriptors_failures() +
                    test_commands_failures() + test_rt_build_flags_failures() +
                    test_stall_failures() + test_spares_failures() + test_rtparts_failures() +
                    test_mfgparts_failures() + test_dlssparts_failures() + test_staging_failures();
    if (all == 0) std::printf("gpu: all checks passed\n");
    return all == 0 ? 0 : 1;
}
