// cpp/hle against the recorded answers (cache\tests\hle\hle.txt): manifests
// read, the host's pass-through list, the modules
// that moved (their names, DLLs and exports, in order), QueryApiImpl for
// the system and game areas, the system objects' strings and analytics on
// both consoles, the device type through the registry exports, the title
// id and the feature checks. With a second file (cache\tests\hle\xmem.txt):
// xmem's address ranges, virtual allocations as the host made them, the
// allocator's alignment, physical pages seen at two places, the working set
// and a transfer, and placement's processor lists, as recorded.
//
// With a third (saves.txt), the save helpers and commits; with a fourth
// (runtime.txt), the task queues and async calls, net, speech, the store's
// game licence and the text entry's limit; with a fifth (dstorage.txt, the
// store folder dstore beside it), dstorage's inflate, CRCs, store keys and
// identity, the recorded store read back, and a queue scenario; with a
// sixth (audio.txt), the APU heap and SHAPE contexts, XApu decoding the
// fixture's Opus packets (within 3e-3 of the old decoder) and XDsp's
// convolutions; with a seventh (xg.txt), the texture computer over twenty
// descriptions (layouts, tilings, element offsets, copies in and out) and
// media's URL rule; with an eighth (input.txt), the keyboard's stand-in pad,
// the host pads joined, a pad with the keys' on top, input scripts and
// bindings files.
//
// Usage: test_hle <hle.txt> [xmem.txt] [saves.txt] [runtime.txt]
// [dstorage.txt] [audio.txt] [xg.txt] [input.txt]. Exit 77 (skipped)
// without the file.
#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <mutex>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string_view>
#include <fstream>
#include <memory>
#include <variant>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "bridge/gpu.h"
#include "bridge/gpudraw.h"
#include "bridge/gpuhost.h"
#include "bridge/gpumem.h"
#include "bridge/gpumips.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpuresource.h"
#include "bridge/gpustall.h"
#include "bridge/gpuviews.h"
#include "bridge/hle.h"
#include "hle/dstorage.h"
#include "hle/xasync.h"
#include "hle/zlib.h"
#include "hle/input/input.h"

namespace vicious::hle {
// media.cpp's URL rule: the URL handed to the host, or the refusal.
std::variant<std::wstring, int32_t> media_checked_url(const wchar_t* url);
}  // namespace vicious::hle

namespace vicious::hle {
std::pair<uintptr_t, uintptr_t> xmem_address_range(uint64_t flags);
namespace save_test {
std::string file_name_of(std::string_view name);
std::optional<std::string> decoded(const std::string& file);
std::string dir_of(std::string_view name);
bool valid(std::string_view name);
std::vector<uint8_t> manifest_of(const std::string& name, const std::string& display, const std::vector<std::string>& blobs);
std::optional<std::vector<std::string>> parsed(const std::vector<uint8_t>& bytes);
std::optional<uint64_t> version_of(std::string_view name);
std::optional<int32_t> room(uint64_t written, uint64_t replaced, uint64_t used, uint64_t free);
struct Commit {
    uint64_t number;
    std::string name, display;
    std::vector<std::pair<std::string, std::vector<uint8_t>>> blobs;
};
std::string round(const std::filesystem::path& dir, const std::vector<Commit>& commits);
}  // namespace save_test
namespace net_test {
bool is_loopback_name(std::string_view name);
bool is_ip_literal(std::string_view name);
std::string address(const std::vector<uint8_t>& sa);
}  // namespace net_test
namespace speech_test {
std::vector<uint8_t> silence();
}  // namespace speech_test
namespace store_test {
std::vector<uint8_t> game_license_bytes(std::string_view store_id);
}  // namespace store_test
namespace ui_test {
std::string limited(const std::string& typed, uint32_t max);
}  // namespace ui_test
}

namespace {
uint32_t g_console = 0;
size_t g_gpu_optimal = 0, g_standard = 0;
}

// Stood in for.
extern "C" {
int32_t vicious_hle_record_on(void) { return 0; }
int32_t vicious_hle_record_live_mask(uint32_t, size_t*) { return 0; }
void vicious_hle_record_bind_refused(void) {}
uint32_t vicious_hle_record_frame_thread_class(void) { return 0; }
uint32_t vicious_hle_record_title_thread_class(void) { return 0; }
void vicious_hle_record_title_class(uintptr_t, uintptr_t, uint32_t* klass, size_t* detail) {
    *klass = 0;
    *detail = 0;
}
void vicious_hle_record_register(void*, uint32_t, size_t, int32_t) {}
void vicious_hle_record_created(void*, uint32_t) {}
void vicious_hle_record_title_affinity(void*) {}
int32_t vicious_hle_record_title_priority(void*, int32_t priority) { return priority; }
int32_t vicious_hle_record_boost_cycle(void) { return 0; }
int32_t vicious_hle_record_boost_arm_now(void) { return 0; }
void vicious_hle_record_boost_call_held(void) {}
void vicious_hle_record_start(void) {}

// The graphics layer (cpp\gpu), stood in for: the console model and its
// title memory from the fixture, the pipelines warm, no device, and every
// switch, count and hook of the layer off.
int32_t vicious_gpu_console_current(void) { return int32_t(g_console); }
void vicious_gpu_console_title_memory(int32_t, size_t* gpu_optimal, size_t* standard) {
    *gpu_optimal = g_gpu_optimal;
    *standard = g_standard;
}
alignas(8) uint64_t vicious_gpu_frame_count = 0;
extern const uint8_t vicious_gpu_device_iid[16] = {};
vicious_gpu_hresult vicious_gpu_device_create(const void*, const uint32_t*, const uint8_t*, const void**) { return E_FAIL; }
vicious_gpu_hresult vicious_gpu_device_configure_vm(void*) { return E_FAIL; }
vicious_gpu_hresult vicious_gpu_root_serialize(const void*, uint32_t, void**, void**) { return E_FAIL; }
vicious_gpu_hresult vicious_gpu_root_serialize_versioned(const void*, void**, void**) { return E_FAIL; }
vicious_gpu_hresult vicious_gpu_root_create_deserializer(const uint8_t*, size_t, const uint8_t*, void**) { return E_FAIL; }
void vicious_gpu_resource_use_allocator(void* (*)(size_t, uint64_t), void (*)(void*, uint64_t)) {}
void vicious_gpu_hostdev_on_failure(void (*)(const char*, size_t)) {}
void vicious_gpu_hostdev_on_report(void (*)(void)) {}
void vicious_gpu_hostdev_on_every_report(void (*)(void)) {}
void vicious_gpu_hostdev_on_frame_thread(void (*)(void)) {}
void vicious_gpu_hostdev_on_window_input(int32_t (*)(void*, uint32_t, size_t, intptr_t, intptr_t*)) {}
int32_t vicious_gpu_hostdev_alt_enter(void*, uint32_t, size_t, intptr_t) { return 0; }
int32_t vicious_gpu_hostdev_window_input(void*, uint32_t, size_t, intptr_t, intptr_t*) { return 0; }
int32_t vicious_gpu_hostdev_cursor_free(void) { return 0; }
void vicious_gpu_hostdev_ask_fullscreen(int32_t) {}
void vicious_gpu_queue_on_present(void (*)(void*), void*) {}
int32_t vicious_gpu_pipeline_warm_over(void) { return 1; }
int32_t vicious_gpu_hdr_display(float*) { return 0; }
void vicious_gpu_hdr_want(int32_t) {}
void vicious_gpu_hdr_levels(int32_t, double) {}
void vicious_gpu_dlss_fov_widened(float, float) {}
void vicious_gpu_pipeline_save_pipeline_cache(void) {}
uint64_t vicious_gpu_draw_drawn(void) { return 0; }
int32_t vicious_gpu_passrec_on(void) { return 0; }
int32_t vicious_gpu_split_on(void) { return 0; }
void vicious_gpu_split_loader_query(uint8_t, uint64_t, uint64_t, uint64_t) {}
void vicious_gpu_split_title_thread_seen(void) {}
uint64_t vicious_gpu_split_title_wait_begin(void) { return 0; }
void vicious_gpu_split_title_wait_end(size_t, uint32_t, uint64_t) {}
uint64_t vicious_gpu_split_vm_begin(void) { return 0; }
void vicious_gpu_split_vm_end(uint64_t) {}
uint64_t vicious_gpu_split_vq_begin(uint32_t) { return 0; }
void vicious_gpu_split_vq_end(uint32_t, uint64_t, uint64_t, uint64_t) {}
uint64_t vicious_gpu_framewaits_sleep_begin(size_t) { return 0; }
void vicious_gpu_framewaits_sleep_end(uint64_t, uint32_t) {}
int32_t vicious_gpu_stallstacks_on(void) { return 0; }
uint64_t vicious_gpu_stallstacks_now_ms(void) { return 0; }
size_t vicious_gpu_stallstacks_title_wait(uint32_t, size_t, uint64_t, size_t, uint32_t*) { return 0; }
void vicious_gpu_stallstacks_title_wait_end(size_t, uint32_t) {}
void vicious_gpu_stallstacks_signalled(size_t, size_t) {}
void vicious_gpu_stallstacks_read_failed(uint32_t) {}
void vicious_gpu_stallstacks_lines_from(vicious_gpu_lines_maker, void*) {}
void vicious_gpu_stall_exit_summary_from(vicious_gpu_call, void*) {}
void vicious_gpu_stall_exit_summaries(void) {}
void vicious_gpu_vmcalls_count(uint32_t, uint64_t) {}
void vicious_gpu_vmcalls_mapping_note(size_t, uint64_t) {}
void vicious_gpu_vmcalls_mapping_change(int32_t, size_t, size_t, int32_t, uint64_t) {}
void vicious_gpu_watch_kernel_write_begins(size_t, size_t, const uint8_t*, size_t, uint32_t) {}
void vicious_gpu_watch_kernel_wrote(size_t, size_t) {}
uint64_t vicious_gpu_watch_reading_begin(size_t, size_t) { return 0; }
void vicious_gpu_watch_reading_end(uint64_t) {}
void vicious_gpu_watch_remapping_begin(size_t, size_t, uint64_t* id, int64_t* since) {
    *id = 0;
    *since = 0;
}
void vicious_gpu_watch_remapping_end(uint64_t, int64_t) {}
void vicious_gpu_watch_remapped(size_t, size_t) {}
void vicious_gpu_watch_view_again(size_t, size_t) {}
void vicious_gpu_watch_view_call(int32_t, size_t, size_t) {}
void vicious_gpu_watch_view_cut(size_t) {}
void vicious_gpu_watch_view_short(uint32_t, size_t) {}
void vicious_gpu_titleviews_view(size_t, size_t, size_t, uint64_t) {}
void vicious_gpu_regions_mapped_pages_from(vicious_gpu_mapped_pages_ask) {}
void vicious_gpu_regions_reserved(size_t, size_t, uint32_t, uint64_t, uint32_t, int32_t) {}
int32_t vicious_gpu_wcdemand_on_demand(uint32_t, uint64_t, uint32_t) { return 0; }
void vicious_gpu_wcdemand_reserved(size_t, size_t, uint32_t) {}
size_t vicious_gpu_wcdemand_thread_class(void) { return 0; }
void vicious_gpu_wcdemand_set_thread_class(size_t) {}
void vicious_gpu_wcdemand_title_image(size_t) {}
void vicious_gpu_ramacct_title_default(intptr_t) {}
void vicious_gpu_memory_saver_set(int32_t) {}
void vicious_gpu_cardmem_ask_texture_drop(uint32_t) {}
const char* vicious_gpu_cardmem_texture_drop_status(void) { return ""; }
int32_t vicious_gpu_dlss_live(void) { return 0; }
uint32_t vicious_gpu_dlss_upscaler(void) { return 0; }
void vicious_gpu_dlss_ask_upscaler(uint32_t) {}
void vicious_gpu_dlss_ask_scale(double) {}
void vicious_gpu_dlss_status(void (*)(void*, const uint8_t*, size_t), void*) {}
uint32_t vicious_gpu_dlssfg_ask(uint32_t count) { return count; }
void vicious_gpu_dlssfg_status(void (*)(void*, const uint8_t*, size_t), void*) {}
void vicious_gpu_reflex_set(uint8_t) {}
void vicious_gpu_reflex_status(void (*)(void*, const uint8_t*, size_t), void*) {}
void vicious_gpu_mfg_unlock_set(int32_t) {}
void vicious_gpu_mfg_unlock_status(void (*)(void*, const uint8_t*, size_t), void*) {}
void vicious_gpu_mfg_unlocker_start(int32_t) {}
void vicious_gpu_mfg_unlocker_status(void (*)(void*, const uint8_t*, size_t), void*) {}
void vicious_gpu_sharpen_ask(double) {}
void vicious_gpu_sharpen_mode_set(int32_t) {}
void vicious_gpu_anisotropy_set(uint32_t) {}
void vicious_gpu_framecap_counts_shown(int32_t) {}
void vicious_gpu_sharpen_status(uint32_t, void (*)(void*, const uint8_t*, size_t), void*) {}
// The graphics layer's present module (cpp\gpu\present), stood in for.
void vicious_gpu_perf_toggle(void) {}
void vicious_gpu_menu_show(const vicious_gpu_menu_t*) {}
void vicious_gpu_menu_hide(void) {}
int32_t vicious_gpu_menu_shown(void) { return 0; }
uint32_t vicious_gpu_menu_rows_fit(void) { return 0; }
int32_t vicious_gpu_menu_hit(float, float, int32_t*) { return 0; }
void vicious_gpu_perf_set(int32_t) {}
int32_t vicious_gpu_perf_mode(void) { return 0; }
void vicious_gpu_vsync_set(int32_t) {}
int32_t vicious_gpu_vsync_wanted(void) { return 0; }
uint64_t vicious_gpu_perf_frames(void) { return 0; }
double vicious_gpu_perf_busy(void) { return 0.0; }
uint64_t vicious_gpu_cardmem_own(void) { return 0; }
// The build's answers (cpp\hle\buildinfo.cpp), stood in for: not the
// diagnostics build, QueryApiImpl's call sites unlogged, and the float
// kernels the audio fixture was made with (its first line).
int32_t vicious_hle_diagnostics(void) { return 0; }
int32_t vicious_hle_debug_call_sites(void) { return 0; }
static uint32_t audio_fixture_kernels = 0;
uint32_t vicious_hle_float_kernels(void) { return audio_fixture_kernels; }
int32_t vicious_gpu_mips_destination(uintptr_t, size_t, void** hold) {
    *hold = nullptr;
    return 0;
}
void vicious_gpu_mips_landed(void*, int32_t) {}
void vicious_gpu_mips_drop(void*) {}
// The diagnostics' keys and the audio report's columns (cpp\gpu\diag), and
// the pass recorder's key (cpp\gpu\commands), stood in for.
void vicious_gpu_passrec_key(void) {}
void vicious_gpu_capture_key(void) {}
void vicious_gpu_capture_picture(const char*, size_t) {}
void vicious_gpu_pick_key(void) {}
int32_t vicious_gpu_pick_on(void) { return 0; }
void vicious_gpu_audiocsv_add(size_t, uint64_t) {}
void vicious_gpu_audiocsv_min(size_t, uint64_t) {}
void vicious_gpu_audiocsv_max(size_t, uint64_t) {}
int32_t vicious_gpu_dlss_unused(void) { return 0; }
}

namespace {

int failures = 0, checked = 0;

void check(bool ok, const std::string& what) {
    ++checked;
    if (!ok && ++failures <= 30) std::printf("FAIL %s\n", what.c_str());
}

std::string hex(const void* p, size_t n) {
    static const char d[] = "0123456789abcdef";
    std::string out;
    for (size_t i = 0; i < n; ++i) {
        const uint8_t b = static_cast<const uint8_t*>(p)[i];
        out += d[b >> 4];
        out += d[b & 15];
    }
    return out;
}
std::string unhex(const std::string& s) {
    std::string out;
    for (size_t i = 0; i + 1 < s.size(); i += 2) out += char(std::stoul(s.substr(i, 2), nullptr, 16));
    return out;
}
std::string hr_text(int32_t hr) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%08x", uint32_t(hr));
    return b;
}
std::string guid_text(const vicious_hle_guid& g) {
    char s[40];
    std::snprintf(s, sizeof s, "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", unsigned(g.data1),
                  unsigned(g.data2), unsigned(g.data3), g.data4[0], g.data4[1], g.data4[2], g.data4[3], g.data4[4],
                  g.data4[5], g.data4[6], g.data4[7]);
    return s;
}
vicious_hle_guid guid(const std::string& s) {
    vicious_hle_guid g{};
    g.data1 = uint32_t(std::stoul(s.substr(0, 8), nullptr, 16));
    g.data2 = uint16_t(std::stoul(s.substr(9, 4), nullptr, 16));
    g.data3 = uint16_t(std::stoul(s.substr(14, 4), nullptr, 16));
    const std::string d4 = s.substr(19, 4) + s.substr(24, 12);
    for (int i = 0; i < 8; ++i) g.data4[i] = uint8_t(std::stoul(d4.substr(2 * i, 2), nullptr, 16));
    return g;
}
std::vector<std::string> words(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> out;
    for (std::string w; in >> w;) out.push_back(w);
    return out;
}

// Split on single spaces, empty fields kept.
std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> out;
    for (size_t s = 0, e;; s = e + 1) {
        e = line.find(' ', s);
        out.push_back(line.substr(s, e == std::string::npos ? std::string::npos : e - s));
        if (e == std::string::npos) return out;
    }
}

uintptr_t lookup(const char* dll, const char* name) {
    uintptr_t a = 0;
    vicious_hle_lookup(dll, std::strlen(dll), name, std::strlen(name), &a);
    return a;
}
using Query = int32_t(WINAPI*)(const vicious_hle_guid*, const vicious_hle_guid*, void**);
Query query() { return reinterpret_cast<Query>(lookup("xgameruntime.dll", "QueryApiImpl")); }
void* object(const std::string& p, const std::string& i) {
    const auto pg = guid(p), ig = guid(i);
    void* o = nullptr;
    query()(&pg, &ig, &o);
    return o;
}
uintptr_t method(void* o, size_t slot) { return (*static_cast<uintptr_t**>(o))[slot]; }

const char* const kSystem[2] = {"e349bd1a-fc20-4e40-b99c-4178cc6b409f", "1861cf2e-e18b-4834-a9f5-b4a4e6efb4cf"};
const char* const kAnalytics = "b884675d-b738-4a9c-815d-9a9a1e0c6c9b";

std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }

// xmem.txt: the same steps as recorded, line for line.
struct WorkingSetView {
    size_t title_limit, title_used, tools_limit, tools_used;
    uint32_t stack_used, physical_pages;
    size_t gpu_optimal_limit, gpu_optimal_used, tools_gpu_optimal_limit, tools_gpu_optimal_used;
    uint32_t kernel_pool_used, kernel_pool_limit;
};

std::string x(uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "0x%llx", static_cast<unsigned long long>(v));
    return b;
}

std::string host_query(uintptr_t at) {
    MEMORY_BASIC_INFORMATION m{};
    if (!VirtualQuery(reinterpret_cast<void*>(at), &m, sizeof m)) return "none";
    return "state=" + x(m.State) + " protect=" + x(m.Protect) + " type=" + x(m.Type) +
           " allocprotect=" + x(m.AllocationProtect) + " region=" + x(m.RegionSize);
}

void run_xmem(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("no fixture %s: xmem skipped\n", path);
        return;
    }
    std::vector<std::string> want;
    for (std::string l; std::getline(in, l);)
        if (!l.empty()) want.push_back(l);
    std::vector<std::string> got;
    constexpr size_t kMiB = size_t(1) << 20, k64K = size_t(64) << 10;

    {
        const auto w = fields(want.at(0));
        g_gpu_optimal = size_t(std::stoull(w.at(1), nullptr, 16));
        g_standard = size_t(std::stoull(w.at(2), nullptr, 16));
        got.push_back("titlememory " + x(g_gpu_optimal) + " " + x(g_standard));
    }

    const uint64_t flags[] = {0, 1, 2, 3, 4, 7, 0x1000, 0x2000, 0x3000, 0x4000, 0x5000, 0x6000, 0x7000, 0x3004};
    for (const uint64_t f : flags) {
        const auto [lo, hi] = vicious::hle::xmem_address_range(f);
        got.push_back("range " + x(f) + " " + x(lo) + " " + x(hi));
    }

    struct Case {
        size_t size;
        uint32_t kind;
        uint64_t flags;
        uint32_t protect;
    };
    const Case cases[] = {
        {k64K, 0x3000, 0, 0x04},         {2 * kMiB, 0x20003000, 0, 0x04},  {kMiB, 0x2000, 4, 0x04},
        {4 * k64K, 0x20402000, 0, 0x04}, {k64K, 0x3000, 0x1000, 0x02},     {3 * k64K, 0x3000, 0x3004, 0x04},
        {k64K, 0x3000, 3, 0x0},
    };
    for (const Case& c : cases) {
        const auto at = reinterpret_cast<uintptr_t>(vicious_hle_xmem_virtual_alloc(nullptr, c.size, c.kind, c.flags, c.protect));
        const auto [lo, hi] = vicious::hle::xmem_address_range(c.flags);
        const bool inside = at >= lo && at + c.size - 1 <= hi;
        got.push_back("valloc " + x(c.size) + " " + x(c.kind) + " " + x(c.flags) + " " + x(c.protect) +
                      " ok=" + std::to_string(at != 0) + " inside=" + std::to_string(inside) +
                      " align2m=" + std::to_string(at % (2 * kMiB) == 0) + " " + (at ? host_query(at) : "-"));
        if (at) VirtualFree(reinterpret_cast<void*>(at), 0, MEM_RELEASE);
    }

    const std::pair<size_t, uint64_t> attributes[] = {{100, 0},          {100, uint64_t(5) << 24},  {4096, uint64_t(12) << 24},
                                                      {1, uint64_t(4) << 24}, {kMiB, uint64_t(1) << 33}, {64, uint64_t(16) << 24}};
    for (const auto& [size, a] : attributes) {
        const auto p = reinterpret_cast<uintptr_t>(vicious_hle_xmem_alloc(size, a));
        const uint64_t shift = (a >> 24) & 0x1f;
        const size_t align = size_t(1) << (shift < 4 ? 4 : shift);
        got.push_back("alloc " + x(size) + " " + x(a) + " ok=" + std::to_string(p != 0) +
                      " aligned=" + std::to_string(p % align == 0) +
                      " low=" + std::to_string(p != 0 && p < (uint64_t(1) << 32)));
        if (p) {
            std::memset(reinterpret_cast<void*>(p), 0xab, size);
            vicious_hle_xmem_free(reinterpret_cast<void*>(p), a);
        }
    }

    using Allocate = BOOL(WINAPI*)(uint64_t, size_t*, uintptr_t*);
    using Free = BOOL(WINAPI*)(size_t, const uintptr_t*);
    using Map = void*(WINAPI*)(void*, size_t, const uintptr_t*);
    using Stats = BOOL(WINAPI*)(uint32_t, WorkingSetView*);
    using Transfer = BOOL(WINAPI*)(uint32_t, size_t);
    using Tools = BOOL(WINAPI*)();
    const auto allocate = reinterpret_cast<Allocate>(lookup("xmem.dll", "XMemAllocatePhysicalPages"));
    const auto free_pages = reinterpret_cast<Free>(lookup("xmem.dll", "XMemFreePhysicalPages"));
    const auto map = reinterpret_cast<Map>(lookup("xmem.dll", "XMemMapPhysicalPages"));
    const auto stats = reinterpret_cast<Stats>(lookup("xmem.dll", "XMemGetWorkingSetStatistics"));
    const auto transfer = reinterpret_cast<Transfer>(lookup("xmem.dll", "XMemTransferMemory"));
    const auto tools = reinterpret_cast<Tools>(lookup("xmem.dll", "XMemIsToolsMemAvailable"));
    check(allocate && free_pages && map && stats && transfer && tools, "xmem exports found");
    if (allocate && free_pages && map && stats && transfer && tools) {
        const auto base = reinterpret_cast<uintptr_t>(vicious_hle_xmem_virtual_alloc(nullptr, 4 * k64K, 0x20402000, 0, 0x04));
        size_t count = 2;
        uintptr_t pages[2] = {0, 0};
        const BOOL ok = allocate(0, &count, pages);
        const auto a = reinterpret_cast<uintptr_t>(map(reinterpret_cast<void*>(base), 2, pages));
        const auto b = reinterpret_cast<uintptr_t>(map(reinterpret_cast<void*>(base + 2 * k64K), 2, pages));
        int same = 0;
        if (a == base && b == base + 2 * k64K) {
            *reinterpret_cast<volatile uint32_t*>(base) = 0x12345678;
            *reinterpret_cast<volatile uint32_t*>(base + k64K + 8) = 0x9abcdef0;
            same = *reinterpret_cast<volatile uint32_t*>(b) == 0x12345678 &&
                   *reinterpret_cast<volatile uint32_t*>(b + k64K + 8) == 0x9abcdef0;
        }
        got.push_back("physical base=" + std::to_string(base != 0) + " got=" + std::to_string(ok) +
                      " count=" + std::to_string(count) + " distinct=" + std::to_string(pages[0] != pages[1]) +
                      " mapa=" + std::to_string(a == base) + " mapb=" + std::to_string(b == base + 2 * k64K) +
                      " alias=" + std::to_string(same) + " " + host_query(base));
        const auto ua = reinterpret_cast<uintptr_t>(map(reinterpret_cast<void*>(base), 2, nullptr));
        const auto ub = reinterpret_cast<uintptr_t>(map(reinterpret_cast<void*>(base + 2 * k64K), 2, nullptr));
        const BOOL freed = free_pages(2, pages);
        got.push_back("unmapped a=" + std::to_string(ua == base) + " b=" + std::to_string(ub == base + 2 * k64K) +
                      " freed=" + std::to_string(freed) + " " + host_query(base));
        const BOOL bad = allocate(0, nullptr, pages);
        size_t zero = 0;
        const BOOL none = allocate(0, &zero, pages);
        got.push_back("physicalbad " + std::to_string(bad) + " " + std::to_string(none));

        WorkingSetView ws{};
        const BOOL r = stats(0, &ws);
        got.push_back("workingset " + std::to_string(r) + " " + x(ws.title_limit) + " " + x(ws.gpu_optimal_limit) + " " +
                      x(ws.tools_limit) + " " + x(ws.tools_used) + " " + std::to_string(ws.stack_used) + " " +
                      std::to_string(ws.physical_pages));
        const BOOL t = transfer(0, 2 * kMiB);
        const BOOL t1 = transfer(1, 2 * kMiB);
        WorkingSetView ws2{};
        const BOOL r2 = stats(0, &ws2);
        got.push_back("transfer " + std::to_string(t) + " " + std::to_string(t1) + " " + std::to_string(r2) + " " +
                      x(ws2.title_limit));
        got.push_back("workingsetnull " + std::to_string(stats(0, nullptr)));
        got.push_back("toolsmem " + std::to_string(tools()));
    }

    const uint64_t masks[] = {0, 1, 3, 0b1011, 0xf0f0, 0xffffffff, uint64_t(1) << 40, UINT64_MAX, 0x8000000000000001ull};
    for (const uint64_t m : masks) {
        char text[512];
        const size_t n = vicious_hle_placement_listed(m, text, sizeof text);
        got.push_back("listed " + x(m) + " [" + std::string(text, n < sizeof text ? n : sizeof text) + "]");
    }

    check(got.size() == want.size(), "xmem lines: want " + std::to_string(want.size()) + " got " + std::to_string(got.size()));
    for (size_t i = 0; i < got.size() && i < want.size(); ++i) {
        // A 64 KiB-aligned block the host placed on a 2 MiB boundary by chance
        // (one in 32) is no failure where the recorded one was not.
        std::string g = got[i];
        if (const size_t at = g.find(" align2m=1 "); at != std::string::npos && want[i].find(" align2m=0 ") == at)
            g.replace(at, 11, " align2m=0 ");
        check(g == want[i], "xmem\n  want " + want[i] + "\n  got  " + got[i]);
    }
}

// 4.3: the save helpers against the recorded answers (cache\tests\hle\saves.txt).
void run_saves(const char* path) {
    namespace st = vicious::hle::save_test;
    std::ifstream in(path);
    if (!in) {
        std::printf("no fixture %s: saves skipped\n", path);
        return;
    }
    // Every hex field starts with x (so an empty one is still a field).
    auto ux = [](const std::string& f) { return unhex(f.substr(1)); };
    auto xs = [](const std::string& t) { return "x" + hex(t.data(), t.size()); };
    auto bytes = [](const std::string& t) { return std::vector<uint8_t>(t.begin(), t.end()); };
    const std::filesystem::path root = std::filesystem::temp_directory_path() / L"vicious-test-43";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    for (std::string line; std::getline(in, line);) {
        const auto w = fields(line);
        if (w[0] == "name") {
            const std::string n = ux(w[1]);
            check(xs(st::file_name_of(n)) == w[2], line + " (file)");
            check(xs(st::dir_of(n)) == w[3], line + " (dir)");
            check((st::valid(n) ? "1" : "0") == w[4], line + " (valid)");
        } else if (w[0] == "decode") {
            const auto d = st::decoded(ux(w[1]));
            check((d ? xs(*d) : std::string("none")) == w[2], line);
        } else if (w[0] == "manifest") {
            const size_t count = std::stoul(w[3]);
            std::vector<std::string> blobs;
            for (size_t i = 0; i < count; ++i) blobs.push_back(ux(w[4 + i]));
            const auto m = st::manifest_of(ux(w[1]), ux(w[2]), blobs);
            check("x" + hex(m.data(), m.size()) == w.back(), line);
        } else if (w[0] == "parse") {
            const auto r = st::parsed(bytes(ux(w[1])));
            std::string got = "none";
            if (r) {
                got = std::to_string(r->size());
                for (const auto& n : *r) got += " " + xs(n);
            }
            check(got == line.substr(line.find(' ', 6) + 1), line);
        } else if (w[0] == "version") {
            const auto v = st::version_of(ux(w[1]));
            check((v ? std::to_string(*v) : std::string("none")) == w[2], line);
        } else if (w[0] == "noroom") {
            const auto h = st::room(std::stoull(w[1]), std::stoull(w[2]), std::stoull(w[3]), std::stoull(w[4]));
            char t[16] = "none";
            if (h) std::snprintf(t, sizeof t, "%08x", unsigned(*h));
            check(t == w[5], line);
        } else if (w[0] == "round") {
            const int id = std::stoi(w[1]);
            std::vector<st::Commit> commits;
            if (id == 0) commits = {{1, "slot", "Slot One", {{"a", {1, 2, 3}}, {"b", {}}}}};
            if (id == 1) commits = {{1, "slot", "One", {{"a", {1}}}}, {2, "slot", "Two", {{"c", {9, 9}}}}};
            if (id == 2) commits = {{3, "x/y", "", {}}};
            const auto dir = root / std::to_wstring(id);
            std::filesystem::create_directories(dir, ec);
            check(xs(st::round(dir, commits)) == w[2], line);
        }
    }
    std::filesystem::remove_all(root, ec);
}

// runtime.txt (4.4): the recorded task-queue and async-call scenario on
// manual ports, step by step, run here through the task-queue object's
// slots; net's name and address answers; the silent speech stream; the
// game licence's bytes; the text entry's length limit.
namespace rt {

std::vector<std::string> trace;
void say(const std::string& s) { trace.push_back(s); }
std::string h(int32_t hr) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%x", uint32_t(hr));
    return b;
}
std::string n(uintptr_t v) { return std::to_string(v); }
std::string xs(const void* p, size_t len) { return "x" + hex(p, len); }

using Block = vicious::hle::xasync::AsyncBlock;
using Data = vicious::hle::xasync::ProviderData;
namespace xa = vicious::hle::xasync;

void __stdcall cb(void* ctx, bool canceled) { say("task " + n(uintptr_t(ctx)) + " " + (canceled ? "1" : "0")); }
void __stdcall mon(void* ctx, void*, uint32_t port) { say("monitor " + n(uintptr_t(ctx)) + " " + std::to_string(port)); }
void __stdcall term(void* ctx) { say("terminated " + n(uintptr_t(ctx))); }
void __stdcall done(Block* block) { say("complete " + h(xa::get_status(block, false))); }
int32_t __stdcall prov(uint32_t op, const Data* data) {
    say("op " + std::to_string(op));
    if (op == 2) {
        const uint8_t bytes[4] = {9, 8, 7, 6};
        std::memcpy(data->buffer, bytes, 4);
    }
    return 0;
}
int32_t __stdcall work(Block*) {
    say("work");
    return 1;
}

const uint8_t kId1 = 1, kId2 = 2;

void* c(uintptr_t v) { return reinterpret_cast<void*>(v); }

void scenario() {
    void* o = object("073b7dcb-1fcf-4030-94be-e3c9eb623428", "073b7dcb-1fcf-4030-94be-e3c9eb623428");
    check(o != nullptr, "task queue object");
    if (!o) return;
    using Create = int32_t(WINAPI*)(void*, uint32_t, uint32_t, void**);
    using Port = int32_t(WINAPI*)(void*, void*, uint32_t, void**);
    using Composite = int32_t(WINAPI*)(void*, void*, void*, void**);
    using Duplicate = int32_t(WINAPI*)(void*, void*, void**);
    using Dispatch = bool(WINAPI*)(void*, void*, uint32_t, uint32_t);
    using Close = void(WINAPI*)(void*, void*);
    using Submit = int32_t(WINAPI*)(void*, void*, uint32_t, uint32_t, void*, void(__stdcall*)(void*, bool));
    using Terminate = int32_t(WINAPI*)(void*, void*, uint8_t, void*, void(__stdcall*)(void*));
    using Register = int32_t(WINAPI*)(void*, void*, void*, void(__stdcall*)(void*, void*, uint32_t), uint64_t*);
    using Unregister = void(WINAPI*)(void*, void*, uint64_t);
    using GetProcess = bool(WINAPI*)(void*, void**);
    using SetProcess = void(WINAPI*)(void*, void*);
    using Run = int32_t(WINAPI*)(void*, Block*, int32_t(__stdcall*)(Block*));
    const auto create = [&](uint32_t w, uint32_t cm, void** out) {
        return reinterpret_cast<Create>(method(o, 0x60 / 8))(o, w, cm, out);
    };
    const auto get_port = [&](void* q, uint32_t p, void** out) {
        return reinterpret_cast<Port>(method(o, 0x70 / 8))(o, q, p, out);
    };
    const auto dispatch = [&](void* q, uint32_t p) {
        return reinterpret_cast<Dispatch>(method(o, 0x80 / 8))(o, q, p, 0) ? "1" : "0";
    };
    const auto close = [&](void* q) { reinterpret_cast<Close>(method(o, 0x88 / 8))(o, q); };
    const auto submit = [&](void* q, uint32_t p, uintptr_t ctx) {
        return reinterpret_cast<Submit>(method(o, 0x98 / 8))(o, q, p, 0, c(ctx), cb);
    };
    const auto get_process = [&](void** out) { return reinterpret_cast<GetProcess>(method(o, 0xc8 / 8))(o, out); };
    const auto set_process = [&](void* q) { reinterpret_cast<SetProcess>(method(o, 0xd0 / 8))(o, q); };

    void* q = nullptr;
    say("create-bad " + h(create(9, 0, &q)));
    say("create " + h(create(0, 0, &q)));
    say("submit " + h(submit(q, 0, 1)));
    say("submit " + h(submit(q, 0, 2)));
    say("submit " + h(submit(q, 1, 3)));
    say("submit-bad " + h(submit(q, 2, 3)));
    for (int i = 0; i < 3; ++i) say(std::string("dispatch0 ") + dispatch(q, 0));
    for (int i = 0; i < 2; ++i) say(std::string("dispatch1 ") + dispatch(q, 1));
    void *p0 = nullptr, *p1 = nullptr;
    say("port-bad " + h(get_port(q, 2, &p0)));
    say("port " + h(get_port(q, 0, &p0)));
    say("port " + h(get_port(q, 1, &p1)));
    void* comp = nullptr;
    say("composite " + h(reinterpret_cast<Composite>(method(o, 0x68 / 8))(o, p0, p1, &comp)));
    say("submit " + h(submit(comp, 0, 4)));
    say(std::string("dispatch0 ") + dispatch(q, 0));
    close(comp);
    void* d = nullptr;
    const int32_t dup = reinterpret_cast<Duplicate>(method(o, 0x78 / 8))(o, q, &d);
    say("duplicate " + h(dup) + " " + (d == q ? "1" : "0"));
    close(d);

    uint64_t token = 0;
    say("monitor " + h(reinterpret_cast<Register>(method(o, 0xb8 / 8))(o, q, c(5), mon, &token)));
    say("submit " + h(submit(q, 0, 6)));
    say(std::string("dispatch0 ") + dispatch(q, 0));
    reinterpret_cast<Unregister>(method(o, 0xc0 / 8))(o, q, token);
    say("submit " + h(submit(q, 0, 7)));
    say(std::string("dispatch0 ") + dispatch(q, 0));

    const auto block = [&] {
        Block b{};
        b.queue = static_cast<xa::Queue*>(q);
        b.callback = done;
        return b;
    };
    uint8_t buf[8] = {};
    size_t used = 0, size = 0;

    // A call done at once, with bytes.
    Block b1 = block();
    const uint8_t three[3] = {1, 2, 3};
    say("finished " + h(xa::finished(&b1, &kId1, 0, three, 3)));
    say("status " + h(xa::get_status(&b1, false)));
    const int32_t size_hr = xa::get_result_size(&b1, &size);  // before `size` is read
    say("size " + h(size_hr) + " " + std::to_string(size));
    say(std::string("dispatch1 ") + dispatch(q, 1));
    say("result-id " + h(xa::get_result(&b1, &kId2, 8, buf, &used)));
    say("result-small " + h(xa::get_result(&b1, &kId1, 2, buf, &used)));
    int32_t hr = xa::get_result(&b1, &kId1, 8, buf, &used);
    say("result " + h(hr) + " " + std::to_string(used) + " " + xs(buf, used));
    say("result-again " + h(xa::get_result(&b1, &kId1, 8, buf, &used)));

    // A call done at once with an error.
    Block b2 = block();
    say("finished " + h(xa::finished(&b2, &kId1, int32_t(0x80004005u))));
    say("status " + h(xa::get_status(&b2, false)));
    say("size " + h(xa::get_result_size(&b2, &size)));
    say(std::string("dispatch1 ") + dispatch(q, 1));
    say("result " + h(xa::get_result(&b2, &kId1, 8, buf, &used)));

    // A provider's call, completed later.
    Block b3 = block();
    say("begin " + h(xa::begin(&b3, c(11), &kId1, nullptr, prov)));
    say("begin-again " + h(xa::begin(&b3, c(11), &kId1, nullptr, prov)));
    say("status " + h(xa::get_status(&b3, false)));
    xa::complete(&b3, 0, 4);
    xa::complete(&b3, int32_t(0x80004005u), 0);
    say("status " + h(xa::get_status(&b3, false)));
    say(std::string("dispatch1 ") + dispatch(q, 1));
    std::memset(buf, 0, sizeof buf);
    hr = xa::get_result(&b3, &kId1, 8, buf, &used);
    say("result " + h(hr) + " " + std::to_string(used) + " " + xs(buf, used));

    // A provider's call, cancelled.
    Block b4 = block();
    say("begin " + h(xa::begin(&b4, c(12), &kId1, nullptr, prov)));
    xa::cancel(&b4);
    say("status " + h(xa::get_status(&b4, true)));
    say(std::string("dispatch1 ") + dispatch(q, 1));

    // Work run on the work port.
    Block b5 = block();
    say("run " + h(reinterpret_cast<Run>(method(o, 0x30 / 8))(o, &b5, work)));
    say("status " + h(xa::get_status(&b5, false)));
    say(std::string("dispatch0 ") + dispatch(q, 0));
    say("status " + h(xa::get_status(&b5, false)));
    say(std::string("dispatch1 ") + dispatch(q, 1));

    // Terminated.
    say("submit " + h(submit(q, 0, 8)));
    say("terminate " + h(reinterpret_cast<Terminate>(method(o, 0xb0 / 8))(o, q, 0, c(9), term)));
    say("submit " + h(submit(q, 0, 8)));
    say(std::string("dispatch0 ") + dispatch(q, 0));

    // The process queue.
    void* pq = nullptr;
    bool some = get_process(&pq);
    say(std::string("process ") + (some ? "1" : "0") + " " + (pq ? "1" : "0"));
    close(pq);
    set_process(nullptr);
    some = get_process(&pq);
    say(std::string("process ") + (some ? "1" : "0") + " " + (pq ? "1" : "0"));
    say("submit " + h(submit(nullptr, 0, 10)));
    void* q2 = nullptr;
    say("create " + h(create(0, 0, &q2)));
    set_process(q2);
    say("submit " + h(submit(nullptr, 0, 10)));
    say(std::string("dispatch0 ") + dispatch(q2, 0));
    set_process(nullptr);
    close(q2);
    close(q);
}

// Delayed callbacks and pending calls (fix-3): 200 delayed callbacks at
// once on a thread-pool queue, each run and none before its delay, with no
// thread of their own while they wait; then 50 pending calls, each with its
// own result.
std::mutex g_delayed_lock;
size_t g_delayed_runs = 0, g_delayed_early = 0;

void __stdcall delayed_cb(void* ctx, bool) {
    const auto due = *static_cast<const std::chrono::steady_clock::time_point*>(ctx);
    const bool early = std::chrono::steady_clock::now() < due;
    std::lock_guard g(g_delayed_lock);
    ++g_delayed_runs;
    g_delayed_early += early;
}

size_t thread_count() {
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    THREADENTRY32 e{};
    e.dwSize = sizeof e;
    size_t n = 0;
    const DWORD me = GetCurrentProcessId();
    for (BOOL ok = Thread32First(snap, &e); ok; ok = Thread32Next(snap, &e)) n += e.th32OwnerProcessID == me;
    CloseHandle(snap);
    return n;
}

void delayed() {
    void* o = object("073b7dcb-1fcf-4030-94be-e3c9eb623428", "073b7dcb-1fcf-4030-94be-e3c9eb623428");
    if (!o) return;
    using Create = int32_t(WINAPI*)(void*, uint32_t, uint32_t, void**);
    using Submit = int32_t(WINAPI*)(void*, void*, uint32_t, uint32_t, void*, void(__stdcall*)(void*, bool));
    using Close = void(WINAPI*)(void*, void*);
    void* q = nullptr;
    check(reinterpret_cast<Create>(method(o, 0x60 / 8))(o, 1, 1, &q) == 0 && q, "delayed: a thread-pool queue");
    if (!q) return;
    const auto submit = reinterpret_cast<Submit>(method(o, 0x98 / 8));
    std::vector<std::chrono::steady_clock::time_point> due(200);
    const size_t before = thread_count();
    const auto start = std::chrono::steady_clock::now();
    size_t refused = 0;
    for (size_t i = 0; i < due.size(); ++i) {
        const uint32_t delay = 150 + uint32_t(i % 50);
        due[i] = start + std::chrono::milliseconds(delay);
        refused += submit(o, q, 0, delay, &due[i], delayed_cb) != 0;
    }
    const size_t during = thread_count();
    check(refused == 0, "delayed: submitted");
    for (int i = 0; i < 5000; ++i) {
        {
            std::lock_guard g(g_delayed_lock);
            if (g_delayed_runs == due.size()) break;
        }
        Sleep(1);
    }
    {
        std::lock_guard g(g_delayed_lock);
        check(g_delayed_runs == due.size(), "delayed: every callback ran (" + std::to_string(g_delayed_runs) + ")");
        check(g_delayed_early == 0, "delayed: none before its delay (" + std::to_string(g_delayed_early) + " early)");
    }
    check(during < before + 20, "delayed: no thread each while they wait (threads " + std::to_string(before) + " then " +
                                    std::to_string(during) + ")");
    std::vector<Block> blocks(50);
    for (size_t i = 0; i < blocks.size(); ++i) {
        blocks[i] = Block{};
        blocks[i].queue = static_cast<xa::Queue*>(q);
        check(xa::pending(&blocks[i], &kId1, [i] { return xa::Outcome{0, {uint8_t(i), uint8_t(i + 1)}}; }) >= 0,
              "pending: begun");
    }
    size_t wrong = 0;
    for (size_t i = 0; i < blocks.size(); ++i) {
        uint8_t got[2] = {};
        const int32_t status = xa::get_status(&blocks[i], true);
        const int32_t hr = xa::get_result(&blocks[i], &kId1, 2, got, nullptr);
        wrong += status != 0 || hr != 0 || got[0] != uint8_t(i) || got[1] != uint8_t(i + 1);
    }
    check(wrong == 0, "pending: every result (" + std::to_string(wrong) + " wrong)");
    reinterpret_cast<Close>(method(o, 0x88 / 8))(o, q);
}

}  // namespace rt

void run_runtime(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("no fixture %s: runtime skipped\n", path);
        return;
    }
    namespace vh = vicious::hle;
    rt::scenario();
    size_t step = 0;
    for (std::string line; std::getline(in, line);) {
        const auto w = fields(line);
        if (w[0] == "async") {
            const std::string want = line.substr(6);
            const std::string got = step < rt::trace.size() ? rt::trace[step] : "(none)";
            check(got == want, "async step " + std::to_string(step) + ": want " + want + " got " + got);
            ++step;
        } else if (w[0] == "name") {
            const std::string name = unhex(w[1].substr(1));
            const std::string got = std::string(vh::net_test::is_loopback_name(name) ? "1" : "0") + " " +
                                    (vh::net_test::is_ip_literal(name) ? "1" : "0");
            check(got == w[2] + " " + w[3], line + " got " + got);
        } else if (w[0] == "addr") {
            const std::string b = unhex(w[1].substr(1));
            const std::string got = vh::net_test::address(std::vector<uint8_t>(b.begin(), b.end()));
            check("x" + hex(got.data(), got.size()) == w[2], line + " got " + got);
        } else if (w[0] == "silence") {
            const auto s = vh::speech_test::silence();
            check("x" + hex(s.data(), s.size()) == w[1], "silence");
        } else if (w[0] == "license") {
            const auto l = vh::store_test::game_license_bytes(unhex(w[1].substr(1)));
            check("x" + hex(l.data(), l.size()) == w[2], line);
        } else if (w[0] == "limit") {
            const std::string got = vh::ui_test::limited(unhex(w[1].substr(1)), uint32_t(std::stoul(w[2])));
            check("x" + hex(got.data(), got.size()) == w[3], line);
        }
    }
    check(step == rt::trace.size(), "async steps: want " + std::to_string(step) + " got " + std::to_string(rt::trace.size()));
    rt::delayed();
}

// dstorage.txt (4.5): CRC-32s and zlib inflates against the recorded ones;
// the store's keys, its identity, a recorded store (read here,
// then one entry written and read back); one queue scenario through the
// factory's objects, its status entries and destinations.
namespace dst {

namespace ds = vicious::hle::dstorage;

std::string crc_text(const void* p, size_t n) {
    char b[16];
    std::snprintf(b, sizeof b, "%08x", vicious::hle::zlib::crc32(0, static_cast<const uint8_t*>(p), n));
    return b;
}

ds::store::FileId file(const std::string& path, uint64_t size, uint64_t time) {
    ds::store::FileId f;
    f.path = ds::store::lower_path(path);
    f.path_hash = ds::store::fnv(reinterpret_cast<const uint8_t*>(f.path.data()), f.path.size());
    f.size = size;
    f.time = time;
    return f;
}

ds::Request request(const std::vector<std::string>& w, size_t at) {
    ds::Request r{};
    r.options = std::stoull(w[at]);
    r.offset = std::stoull(w[at + 1]);
    r.source_size = uint32_t(std::stoul(w[at + 2]));
    r.intermediate_size = uint32_t(std::stoul(w[at + 3]));
    r.destination_size = uint32_t(std::stoul(w[at + 4]));
    return r;
}

struct StoredWant {
    ds::store::FileId file;
    ds::Request request;
    size_t len;
    std::string crc;
};

void run_store(const std::filesystem::path& fixture_dir, std::vector<StoredWant>& want) {
    std::error_code ec;
    const auto dir = std::filesystem::temp_directory_path() / ("vicious-test-dstore-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    for (const char* name : {"data.bin", "index.bin"})
        std::filesystem::copy_file(fixture_dir / name, dir / name, std::filesystem::copy_options::overwrite_existing, ec);
    check(!ec, "store: fixture copied");
    ds::store::open(dir.wstring());
    // Read on its own thread: wait for the first entry.
    const auto served = [&](const StoredWant& s) {
        const auto w = ds::store::wanted(s.request, &s.file);
        return w ? w->get() : std::nullopt;
    };
    for (int i = 0; i < 500 && !want.empty() && !served(want[0]); ++i) Sleep(10);
    for (const auto& s : want) {
        const auto got = served(s);
        check(got && got->size() == s.len && crc_text(got->data(), got->size()) == s.crc,
              "store: the recorded entry of " + std::to_string(s.len) + " bytes");
    }
    // One written here and read back.
    StoredWant mine{file("G:\\Pack\\Mine.rpf", 5, 6), {}, 3000, ""};
    mine.request.options = 7 << 1;
    mine.request.offset = 0x40;
    mine.request.source_size = 1000;
    mine.request.destination_size = 3000;
    std::vector<uint8_t> bytes(3000);
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = uint8_t(i * 7 + 1);
    const auto w = ds::store::wanted(mine.request, &mine.file);
    check(w && !w->get(), "store: a new entry is not there yet");
    if (w) {
        auto kept = w->keep(bytes.data(), bytes.size());
        check(kept.has_value(), "store: a new entry is kept");
        if (kept) w->put(std::move(*kept));
        std::optional<ds::store::Stored> back;
        for (int i = 0; i < 500 && !(back = w->get()); ++i) Sleep(10);
        check(back && back->size() == bytes.size() && std::memcmp(back->data(), bytes.data(), bytes.size()) == 0,
              "store: a new entry read back");
    }
}

using Fn = uintptr_t;
Fn slot(void* obj, size_t i) { return (*static_cast<Fn* const*>(obj))[i]; }

void run_queue(const std::string& plain, const std::string& packed, size_t room, const std::string& corrupt,
               const std::vector<std::string>& want) {
    using GetFactory = int32_t(WINAPI*)(const vicious_hle_guid*, void**);
    const auto get = reinterpret_cast<GetFactory>(lookup("xcrdapi.dll", "DStorageGetFactory"));
    check(get != nullptr, "queue: DStorageGetFactory");
    if (!get) return;
    const vicious_hle_guid factory_id = guid("62959d11-d45f-4884-a0a3-f7862ea243ae");
    void* f = nullptr;
    check(get(&factory_id, &f) == 0 && f, "queue: the factory");
    struct QueueDesc {
        uint64_t source_type;
        uint16_t capacity;
        int8_t priority;
        const char* name;
        uint64_t options;
    };
    using CreateArray = int32_t(WINAPI*)(void*, uint32_t, const char*, const vicious_hle_guid*, void**);
    using CreateQueue = int32_t(WINAPI*)(void*, const QueueDesc*, const vicious_hle_guid*, void**);
    void *arr = nullptr, *q = nullptr;
    check(reinterpret_cast<CreateArray>(slot(f, 5))(f, 8, "fixture", nullptr, &arr) == 0, "queue: status array");
    const QueueDesc desc{1, 32, 0, "fixture", 1};
    check(reinterpret_cast<CreateQueue>(slot(f, 10))(f, &desc, nullptr, &q) == 0, "queue: queue");
    if (!arr || !q) return;
    using Enqueue = void(WINAPI*)(void*, const ds::Request*);
    using EnqueueStatus = void(WINAPI*)(void*, void*, uint32_t);
    using Plain = void(WINAPI*)(void*);
    using IsComplete = bool(WINAPI*)(void*, uint32_t);
    using Result = int32_t(WINAPI*)(void*, uint32_t);
    const auto enqueue = reinterpret_cast<Enqueue>(slot(q, 3));
    const auto status = reinterpret_cast<EnqueueStatus>(slot(q, 4));
    const auto submit = reinterpret_cast<Plain>(slot(q, 6));
    const auto close = reinterpret_cast<Plain>(slot(q, 8));
    const auto is_complete = reinterpret_cast<IsComplete>(slot(arr, 3));
    const auto result = reinterpret_cast<Result>(slot(arr, 4));
    const auto req = [](uint64_t options, std::vector<uint8_t>& dest, const char* src, uint32_t ss) {
        ds::Request r{};
        r.options = options;
        r.destination = dest.data();
        r.destination_size = uint32_t(dest.size());
        r.source = src;
        r.source_size = ss;
        r.name = "fixture";
        return r;
    };
    constexpr uint64_t mem = ds::kMemorySource;
    std::vector<uint8_t> a(128), b(room), c(64), d(50), e(64), f2(16), g(16);
    ds::Request r = req(mem, a, plain.data(), 100);
    enqueue(q, &r);
    status(q, arr, 0);
    r = req(ds::kZlib | mem, b, packed.data(), uint32_t(packed.size()));
    enqueue(q, &r);
    status(q, arr, 1);
    r = req(ds::kZlib | mem, c, corrupt.data(), uint32_t(corrupt.size()));
    enqueue(q, &r);
    status(q, arr, 2);
    r = req(mem, d, plain.data(), 100);
    enqueue(q, &r);
    status(q, arr, 3);
    r = req(mem | ds::kPageDestination, e, plain.data(), 10);
    enqueue(q, &r);
    status(q, arr, 4);
    r = req(mem | (1u << 5), f2, plain.data(), 10);
    enqueue(q, &r);
    r = req(mem, g, plain.data() + 50, 10);
    enqueue(q, &r);
    status(q, arr, 5);
    status(q, arr, 6);
    std::vector<std::string> got;
    const auto h = [](int32_t hr) {
        char t[16];
        std::snprintf(t, sizeof t, "0x%x", uint32_t(hr));
        return std::string(t);
    };
    for (uint32_t i = 0; i < 7; ++i) got.push_back("qpending " + std::to_string(i) + " " + h(result(arr, i)));
    submit(q);
    for (int i = 0; i < 10000 && !is_complete(arr, 6); ++i) Sleep(1);
    for (uint32_t i = 0; i < 7; ++i) got.push_back("qstatus " + std::to_string(i) + " " + h(result(arr, i)));
    got.push_back("qdest a " + std::to_string(a.size()) + " " + crc_text(a.data(), a.size()));
    got.push_back("qdest b " + std::to_string(b.size()) + " " + crc_text(b.data(), b.size()));
    got.push_back("qdest g " + std::to_string(g.size()) + " " + crc_text(g.data(), g.size()));
    close(q);
    check(got.size() == want.size(), "queue: lines");
    for (size_t i = 0; i < want.size() && i < got.size(); ++i) check(got[i] == want[i], "queue: want " + want[i] + " got " + got[i]);
}

// A file read through a queue, many requests at once (the overlapped reads
// of fix-2): 600 plain reads at scattered offsets and 40 zlib ones, every
// destination checked against the file; then a read past the end, which
// fails.
void run_file_queue(const std::string& packed, size_t room) {
    using GetFactory = int32_t(WINAPI*)(const vicious_hle_guid*, void**);
    const auto get = reinterpret_cast<GetFactory>(lookup("xcrdapi.dll", "DStorageGetFactory"));
    check(get != nullptr, "file queue: DStorageGetFactory");
    if (!get || packed.empty()) return;
    const vicious_hle_guid factory_id = guid("62959d11-d45f-4884-a0a3-f7862ea243ae");
    void* f = nullptr;
    check(get(&factory_id, &f) == 0 && f, "file queue: the factory");
    std::string data(4u << 20, '\0');
    uint32_t x = 12345;
    for (auto& c : data) {
        x = x * 1103515245u + 12345u;
        c = char(x >> 24);
    }
    const size_t packed_at = data.size();
    data += packed;
    const auto path = std::filesystem::temp_directory_path() / "vicious-dstorage-fixture.bin";
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(data.data(), std::streamsize(data.size()));
    }
    struct QueueDesc {
        uint64_t source_type;
        uint16_t capacity;
        int8_t priority;
        const char* name;
        uint64_t options;
    };
    using OpenFile = int32_t(WINAPI*)(void*, const wchar_t*, const vicious_hle_guid*, void**);
    using CreateArray = int32_t(WINAPI*)(void*, uint32_t, const char*, const vicious_hle_guid*, void**);
    using CreateQueue = int32_t(WINAPI*)(void*, const QueueDesc*, const vicious_hle_guid*, void**);
    void *file = nullptr, *arr = nullptr, *q = nullptr;
    check(reinterpret_cast<OpenFile>(slot(f, 4))(f, path.c_str(), nullptr, &file) == 0 && file, "file queue: open");
    check(reinterpret_cast<CreateArray>(slot(f, 5))(f, 2, "fixture file", nullptr, &arr) == 0, "file queue: status array");
    const QueueDesc desc{0, 1024, 0, "fixture file", 1};
    check(reinterpret_cast<CreateQueue>(slot(f, 10))(f, &desc, nullptr, &q) == 0, "file queue: queue");
    if (!file || !arr || !q) return;
    using Enqueue = void(WINAPI*)(void*, const ds::Request*);
    using EnqueueStatus = void(WINAPI*)(void*, void*, uint32_t);
    using Plain = void(WINAPI*)(void*);
    using IsComplete = bool(WINAPI*)(void*, uint32_t);
    using Result = int32_t(WINAPI*)(void*, uint32_t);
    using Release = uint32_t(WINAPI*)(void*);
    const auto enqueue = reinterpret_cast<Enqueue>(slot(q, 3));
    const auto status = reinterpret_cast<EnqueueStatus>(slot(q, 4));
    const auto submit = reinterpret_cast<Plain>(slot(q, 6));
    const auto close = reinterpret_cast<Plain>(slot(q, 8));
    const auto is_complete = reinterpret_cast<IsComplete>(slot(arr, 3));
    const auto result = reinterpret_cast<Result>(slot(arr, 4));
    struct Read {
        size_t at, size;
        std::vector<uint8_t> dest;
    };
    std::vector<Read> plain(600), zipped(40);
    for (auto& r : plain) {
        x = x * 1103515245u + 12345u;
        r.size = 1 + (x >> 8) % (64u << 10);
        x = x * 1103515245u + 12345u;
        r.at = (x >> 4) % (packed_at - r.size);
        r.dest.assign(r.size, 0);
    }
    for (auto& r : zipped) r.dest.assign(room, 0);
    const auto req = [&](uint64_t options, std::vector<uint8_t>& dest, size_t at, size_t size) {
        ds::Request r{};
        r.options = options;
        r.destination = dest.data();
        r.destination_size = uint32_t(dest.size());
        r.source = file;
        r.offset = at;
        r.source_size = uint32_t(size);
        r.name = "fixture file";
        return r;
    };
    for (size_t i = 0; i < plain.size(); ++i) {
        ds::Request r = req(0, plain[i].dest, plain[i].at, plain[i].size);
        enqueue(q, &r);
        if (i % 15 == 0) {
            r = req(ds::kZlib, zipped[i / 15].dest, packed_at, packed.size());
            enqueue(q, &r);
        }
    }
    status(q, arr, 0);
    std::vector<uint8_t> past(100);
    ds::Request r = req(0, past, data.size() - 10, past.size());
    enqueue(q, &r);
    status(q, arr, 1);
    submit(q);
    for (int i = 0; i < 20000 && !is_complete(arr, 1); ++i) Sleep(1);
    check(is_complete(arr, 1), "file queue: complete");
    check(result(arr, 0) == 0, "file queue: the reads succeed");
    check(result(arr, 1) != 0, "file queue: the read past the end fails");
    size_t wrong = 0;
    for (const auto& p : plain) wrong += std::memcmp(p.dest.data(), data.data() + p.at, p.size) != 0;
    check(wrong == 0, "file queue: plain destinations as the file (" + std::to_string(wrong) + " differ)");
    std::vector<uint8_t> want(room);
    const auto n = vicious::hle::zlib::inflate(reinterpret_cast<const uint8_t*>(packed.data()), packed.size(), want.data(), room);
    check(n.has_value(), "file queue: the zlib stream inflates");
    wrong = 0;
    for (const auto& z : zipped) wrong += z.dest != want;
    check(wrong == 0, "file queue: zlib destinations as inflated (" + std::to_string(wrong) + " differ)");
    close(q);
    reinterpret_cast<Release>(slot(file, 2))(file);
    std::error_code ec;
    std::filesystem::remove(path, ec);
}

}  // namespace dst

void run_dstorage(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("no fixture %s: dstorage skipped\n", path);
        return;
    }
    namespace ds = vicious::hle::dstorage;
    std::vector<std::string> zs;
    std::vector<dst::StoredWant> stored;
    std::vector<std::string> queue_want;
    std::string plain, packed, corrupt;
    size_t room = 0;
    for (std::string line; std::getline(in, line);) {
        const auto w = fields(line);
        if (w[0] == "crc") {
            const std::string data = unhex(w[1].substr(1));
            check(dst::crc_text(data.data(), data.size()) == w[2], "crc of " + std::to_string(data.size()) + " bytes");
        } else if (w[0] == "zs") {
            const size_t id = std::stoul(w[1]);
            if (zs.size() <= id) zs.resize(id + 1);
            zs[id] = unhex(w[2].substr(1));
        } else if (w[0] == "inflate") {
            const std::string& s = zs[std::stoul(w[1])];
            const size_t n = std::stoul(w[2]);
            std::vector<uint8_t> out(n + 1);
            const auto got = vicious::hle::zlib::inflate(reinterpret_cast<const uint8_t*>(s.data()), s.size(), out.data(), n);
            const std::string text = got ? "ok " + std::to_string(*got) + " " + dst::crc_text(out.data(), *got) : "err";
            const std::string want = line.substr(line.find(' ', line.find(' ', 8) + 1) + 1);
            check(text == want, "inflate stream " + w[1] + " into " + w[2] + ": want " + want + " got " + text);
        } else if (w[0] == "key") {
            const auto f = dst::file(unhex(w[1].substr(1)), std::stoull(w[2]), std::stoull(w[3]));
            const auto k = ds::store::key_of(f, dst::request(w, 4));
            check("x" + hex(k.bytes, sizeof k.bytes) == w[9], "key of " + w[1]);
        } else if (w[0] == "identity") {
            const auto id = ds::store::identity();
            check("x" + hex(id.data(), id.size()) == w[1], "store identity");
        } else if (w[0] == "stored") {
            stored.push_back({dst::file(unhex(w[1].substr(1)), std::stoull(w[2]), std::stoull(w[3])), dst::request(w, 4),
                              std::stoul(w[9]), w[10]});
        } else if (w[0] == "qplain") {
            plain = unhex(w[1].substr(1));
        } else if (w[0] == "qzlib") {
            packed = unhex(w[1].substr(1));
            room = std::stoul(w[2]);
        } else if (w[0] == "qbad") {
            corrupt = unhex(w[1].substr(1));
        } else if (w[0] == "qpending" || w[0] == "qstatus" || w[0] == "qdest") {
            queue_want.push_back(line);
        }
    }
    dst::run_store(std::filesystem::path(path).parent_path() / "dstore", stored);
    dst::run_queue(plain, packed, room, corrupt, queue_want);
    dst::run_file_queue(packed, room);
}

// ---- Audio (4.6): the APU heap, SHAPE contexts, XApu and XDsp -------------

std::string fmt(const char* f, ...) {
    char b[1024];
    va_list a;
    va_start(a, f);
    const int n = std::vsnprintf(b, sizeof b, f, a);
    va_end(a);
    return std::string(b, n > 0 ? size_t(n) : 0);
}
std::string hx(int32_t hr) { return fmt("0x%x", uint32_t(hr)); }

// The fixture's generator: 15 bits a step.
struct Lcg {
    uint32_t s;
    uint32_t next() {
        s = s * 1103515245u + 12345u;
        return (s >> 16) & 0x7fff;
    }
    float flt() { return (float(next()) / 32768.0f - 0.5f) * 0.5f; }
};

std::string float_line(const char* tag, const float* v, size_t n) {
    std::string out = fmt("%s %zu", tag, n);
    for (size_t i = 0; i < n; ++i) {
        uint32_t bits;
        std::memcpy(&bits, &v[i], 4);
        out += fmt(" %08x", bits);
    }
    return out;
}

#pragma pack(push, 1)
struct ApuCommandId {
    uint32_t kind, stream, sequence, options;
    uint64_t context;
};
struct ApuActivate {
    ApuCommandId id;
    uint32_t channels, init_length;
    const void* init;
    float start_pitch;
    uint32_t processing_length;
    void* processing;
};
struct ApuProcess {
    ApuCommandId id;
    float pitch_ramp, target_pitch;
    uint32_t first_frame, frame_count, input_length;
    const uint8_t* input;
    uint32_t output_length;
    uint8_t* output;
};
struct ApuResultBlock {
    ApuCommandId id;
    uint32_t state;
    uint64_t state_data, usec;
    int32_t error;
    uint32_t frames, output_length;
    uint8_t* output;
    float pitch;
    uint32_t input_length;
    const uint8_t* input;
};
struct DspDesc {
    uint32_t kind, options, frames, channels, ir_floats;
    const float* ir;
};
#pragma pack(pop)
static_assert(sizeof(ApuCommandId) == 24 && sizeof(ApuResultBlock) == 80 && sizeof(DspDesc) == 28);
struct ApuConnectIn {
    uint32_t process, streams, commands_per_stream, memory, frames_per_output, options;
};
struct ApuConnectOut {
    void* memory;
    void* event;
};
struct DspCmd {
    float gains[2];
    const float* input;
    float* output;
    uint64_t reserved;
};

using ApuEnqueue = int32_t(WINAPI*)(void*, const ApuCommandId*, uint32_t*);
using ApuDequeue = int32_t(WINAPI*)(void*, ApuResultBlock*);
using ApuCount = uint32_t(WINAPI*)(void*, uint32_t*);

struct ApuRun {
    void* handle = nullptr;
    uint32_t seq = 0;
    std::vector<std::vector<uint8_t>> packets;
    std::vector<std::vector<float>> outs;
    std::vector<std::string>* out = nullptr;
    ApuEnqueue enqueue_f = nullptr;
    ApuDequeue dequeue_f = nullptr;
    ApuCount count_f = nullptr;

    void enqueue(const std::string& what, const void* cmd) {
        uint32_t total = 0;
        const int32_t hr = enqueue_f(handle, static_cast<const ApuCommandId*>(cmd), &total);
        out->push_back("enq " + what + " " + hx(hr) + " total=" + std::to_string(total));
    }
    ApuCommandId id(uint32_t kind, uint32_t stream) {
        ++seq;
        return {kind, stream, seq, seq % 3 == 0 ? 1u : 0u, 0x1000 + uint64_t(seq)};
    }
    void activate(uint32_t stream, uint32_t channels) {
        const ApuActivate c{id(1, stream), channels, 0, nullptr, 1.0f, 0, nullptr};
        enqueue(fmt("activate %u %u", stream, channels), &c);
    }
    void plain(uint32_t kind, uint32_t stream) {
        const ApuCommandId c = id(kind, stream);
        enqueue(fmt("kind%u %u", kind, stream), &c);
    }
    // `packet` SIZE_MAX: no input.
    void process(uint32_t stream, size_t packet, uint32_t first, uint32_t count, size_t o, uint32_t out_bytes) {
        const uint8_t* input = nullptr;
        uint32_t len = 0;
        if (packet < packets.size()) input = packets[packet].data(), len = uint32_t(packets[packet].size());
        std::fill(outs[o].begin(), outs[o].end(), 0.0f);
        const ApuProcess c{id(3, stream), 0.0f, 1.0f, first, count, len, input, out_bytes,
                           reinterpret_cast<uint8_t*>(outs[o].data())};
        enqueue(fmt("process %u %llu %u %u %zu %u", stream, packet == SIZE_MAX ? 18446744073709551615ull : (unsigned long long)packet,
                    first, count, o, out_bytes),
                &c);
    }
    std::string name_out(const uint8_t* p) const {
        if (!p) return "null";
        for (size_t i = 0; i < outs.size(); ++i)
            if (p == reinterpret_cast<const uint8_t*>(outs[i].data())) return "o" + std::to_string(i);
        return "other";
    }
    std::string name_in(const uint8_t* p) const {
        if (!p) return "null";
        for (size_t i = 0; i < packets.size(); ++i)
            if (p == packets[i].data()) return "p" + std::to_string(i);
        return "other";
    }
    void drain() {
        for (;;) {
            ApuResultBlock r{};
            const int32_t hr = dequeue_f(handle, &r);
            if (hr != 0) {
                out->push_back("drained " + hx(hr));
                break;
            }
            uint32_t pitch;
            std::memcpy(&pitch, &r.pitch, 4);
            const ApuCommandId i = r.id;
            out->push_back(fmt("result %u %u %u %u 0x%llx state=%u sd=%llu err=", i.kind, i.stream, i.sequence, i.options,
                               (unsigned long long)i.context, r.state, (unsigned long long)r.state_data) +
                           hx(r.error) +
                           fmt(" frames=%u outlen=%u pitch=%08x inlen=%u out=", r.frames, r.output_length, pitch, r.input_length) +
                           name_out(r.output) + " in=" + name_in(r.input));
            if (r.error == 0 && i.kind == 3 && r.output_length > 0)
                out->push_back(float_line("pcm", reinterpret_cast<const float*>(r.output), r.output_length / 4));
        }
        uint32_t total = 0;
        const uint32_t n = count_f(handle, &total);
        out->push_back(fmt("count %u %u", n, total));
    }
};

// The float lines compared within `tol`; the largest difference kept.
bool floats_close(const std::string& want, const std::string& got, float tol, float& worst) {
    const auto w = fields(want), g = fields(got);
    if (w.size() != g.size() || w[0] != g[0] || w[1] != g[1]) return false;
    for (size_t i = 2; i < w.size(); ++i) {
        const uint32_t a = uint32_t(std::stoul(w[i], nullptr, 16)), b = uint32_t(std::stoul(g[i], nullptr, 16));
        float fa, fb;
        std::memcpy(&fa, &a, 4);
        std::memcpy(&fb, &b, 4);
        const float d = std::fabs(fa - fb);
        if (!(d <= tol)) return false;
        if (d > worst) worst = d;
    }
    return true;
}



void run_audio(const char* path) {
    std::ifstream in(path);
    if (!in) {
        check(false, std::string("audio fixture ") + path);
        return;
    }
    std::vector<std::string> want;
    for (std::string l; std::getline(in, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        // An address 256 KiB past a block (`past=`) lands in another block or
        // none as the host's allocator placed them: not compared.
        if (const size_t at = l.find(" past="); l.rfind("alloc ", 0) == 0 && at != std::string::npos) l.resize(at);
        if (!l.empty()) want.push_back(l);
    }
    check(!want.empty() && want[0].rfind("kernels ", 0) == 0, "audio: kernels line");
    if (want.empty()) return;
    audio_fixture_kernels = uint32_t(std::stoul(want[0].substr(8)));
    std::vector<std::string> got{want[0]};

    // ---- The APU heap ----
    using CreateHeap = int32_t(WINAPI*)(uint32_t, uint32_t);
    using Alloc = int32_t(WINAPI*)(void**, uint32_t*, uint32_t, uint32_t, uint32_t);
    using Free = void(WINAPI*)(void*);
    using MapV = uint32_t(WINAPI*)(const void*);
    using MapA = void*(WINAPI*)(uint32_t);
    using Valid = bool(WINAPI*)(const void*, uint32_t);
    using Shape = int32_t(WINAPI*)(void*);
    using Release = int32_t(WINAPI*)();
    const auto create_heap = reinterpret_cast<CreateHeap>(lookup("acphal.dll", "ApuCreateHeap"));
    const auto alloc = reinterpret_cast<Alloc>(lookup("acphal.dll", "ApuAlloc"));
    const auto free_ = reinterpret_cast<Free>(lookup("acphal.dll", "ApuFree"));
    const auto map_v = reinterpret_cast<MapV>(lookup("acphal.dll", "ApuMapVirtualAddress"));
    const auto map_a = reinterpret_cast<MapA>(lookup("acphal.dll", "ApuMapApuAddress"));
    const auto valid = reinterpret_cast<Valid>(lookup("acphal.dll", "ApuIsVirtualAddressValid"));
    const auto shape_f = reinterpret_cast<Shape>(lookup("acphal.dll", "AcpHalAllocateShapeContexts"));
    const auto release = reinterpret_cast<Release>(lookup("acphal.dll", "AcpHalReleaseShapeContexts"));
    check(create_heap && alloc && free_ && map_v && map_a && valid && shape_f && release, "audio: acphal exports found");
    if (!(create_heap && alloc && free_ && map_v && map_a && valid && shape_f && release)) return;

    {
        const std::string a = hx(create_heap(0, 0));
        const std::string b = hx(create_heap(1 << 20, 0));
        got.push_back("heap " + a + " " + b + " " + hx(create_heap(1 << 20, 0)));
    }
    const uint32_t asks[8][2] = {{100, 4}, {4096, 256}, {1, 16}, {65536, 4096}, {3000, 64}, {0, 4}, {16, 3}, {16, 2}};
    std::vector<void*> ptrs;
    for (const auto& ask : asks) {
        const uint32_t size = ask[0], align = ask[1];
        void* p = nullptr;
        uint32_t a = 0;
        const int32_t hr = alloc(&p, &a, size, align, 0);
        if (hr != 0) {
            got.push_back(fmt("alloc %u %u ", size, align) + hx(hr));
            continue;
        }
        const void* last = reinterpret_cast<const void*>(uintptr_t(p) + size - 1);
        got.push_back(fmt("alloc %u %u ", size, align) + hx(hr) +
                      fmt(" apu=0x%x valid0=%d valid256=%d map=%d maplast=%d unmap=%d", a, int(valid(p, 0)), int(valid(p, 256)),
                          int(map_v(p) == a), int(map_v(last) == a + size - 1), int(map_a(a) == p)));
        ptrs.push_back(p);
    }
    free_(ptrs[0]);
    free_(ptrs[2]);
    const uint32_t again[3][2] = {{200, 16}, {5000, 128}, {32, 4}};
    for (const auto& ask : again) {
        void* p = nullptr;
        uint32_t a = 0;
        const int32_t hr = alloc(&p, &a, ask[0], ask[1], 0);
        got.push_back(fmt("realloc %u %u ", ask[0], ask[1]) + hx(hr) + fmt(" apu=0x%x", a));
    }
    {
        volatile uint32_t local = 5;
        got.push_back(fmt("foreign 0x%x %d", map_v(const_cast<const uint32_t*>(&local)), int(map_a(0x10) == nullptr)));
    }

    // ---- SHAPE contexts ----
    {
        uint8_t shape[96] = {};
        const uint32_t counts[6] = {2, 3, 0, 1, 4, 1};
        std::memcpy(shape, counts, sizeof counts);
        std::string line = "shape " + hx(shape_f(shape));
        for (int i = 0; i < 6; ++i) {
            uint64_t p;
            uint32_t a;
            std::memcpy(&p, shape + 24 + i * 8, 8);
            std::memcpy(&a, shape + 72 + i * 4, 4);
            line += fmt(" %d:0x%x", int(p != 0), a);
        }
        got.push_back(line);
        uint8_t twice[96];
        std::memcpy(twice, shape, 96);
        const std::string s1 = hx(shape_f(twice));
        const std::string r1 = hx(release());
        got.push_back("shapeagain " + s1 + " release " + r1 + " " + hx(release()));
    }

    // ---- XApu ----
    using Connect = int32_t(WINAPI*)(const ApuConnectIn*, ApuConnectOut*, void**);
    using Disconnect = int32_t(WINAPI*)(void*);
    const auto connect_f = reinterpret_cast<Connect>(lookup("xapu.dll", "XApuConnect"));
    const auto disconnect_f = reinterpret_cast<Disconnect>(lookup("xapu.dll", "XApuDisconnect"));
    ApuRun a;
    a.enqueue_f = reinterpret_cast<ApuEnqueue>(lookup("xapu.dll", "XApuEnqueueCommand"));
    a.dequeue_f = reinterpret_cast<ApuDequeue>(lookup("xapu.dll", "XApuDequeueResult"));
    a.count_f = reinterpret_cast<ApuCount>(lookup("xapu.dll", "XApuGetResultCount"));
    check(connect_f && disconnect_f && a.enqueue_f && a.dequeue_f && a.count_f, "audio: xapu exports found");
    if (!(connect_f && disconnect_f && a.enqueue_f && a.dequeue_f && a.count_f)) return;
    for (const auto& l : want) {
        if (l.rfind("packet ", 0) != 0) continue;
        got.push_back(l);
        std::vector<uint8_t> bytes;
        for (size_t i = 7; i + 1 < l.size(); i += 2) bytes.push_back(uint8_t(std::stoul(l.substr(i, 2), nullptr, 16)));
        a.packets.push_back(std::move(bytes));
    }
    check(a.packets.size() == 5, "audio: five packets");
    if (a.packets.size() != 5) return;
    const ApuConnectIn base{1, 3, 3, 4096, 0, 4 | 8};
    struct Case {
        const char* name;
        ApuConnectIn in;
        bool null_in;
    };
    const Case cases[] = {
        {"null", base, true},
        {"streams0", {1, 0, 3, 4096, 0, 12}, false},
        {"per17", {1, 3, 17, 4096, 0, 12}, false},
        {"memory0", {1, 3, 3, 0, 0, 12}, false},
        {"process2", {2, 3, 3, 4096, 0, 12}, false},
        {"fpo1", {1, 3, 3, 4096, 1, 12}, false},
    };
    for (const Case& c : cases) {
        ApuConnectOut o{};
        void* h = nullptr;
        got.push_back(std::string("apuconnect ") + c.name + " " + hx(connect_f(c.null_in ? nullptr : &c.in, &o, &h)));
    }
    {
        ApuConnectOut o{};
        const int32_t hr = connect_f(&base, &o, &a.handle);
        got.push_back("apuconnect ok " + hx(hr) + fmt(" mem=%d event=%d", int(o.memory != nullptr), int(o.event != nullptr)));
    }
    a.outs.assign(4, std::vector<float>(960 * 2, 0.0f));
    a.out = &got;
    a.activate(0, 2);
    a.activate(0, 2);
    a.activate(1, 1);
    a.drain();
    a.activate(2, 3);
    a.process(0, 0, 0, 960, 0, 960 * 8);
    a.process(0, 1, 100, 500, 1, 960 * 8);
    a.drain();
    a.process(0, 2, 0, 960, 2, 400);
    a.process(1, 3, 0, 480, 3, 960 * 8);
    a.process(1, 4, 0, 480, 0, 960 * 8);
    a.drain();
    a.process(2, 0, 0, 960, 1, 960 * 8);
    a.process(1, SIZE_MAX, 0, 480, 1, 960 * 8);
    a.plain(4, 1);
    a.plain(4, 1);
    a.drain();
    a.plain(9, 1);
    a.plain(4, 7);
    for (int i = 0; i < 4; ++i) a.plain(4, 1);
    a.drain();
    a.plain(2, 0);
    a.activate(0, 2);
    a.process(0, 0, 0, 960, 2, 960 * 8);
    a.drain();
    a.plain(5, 1);
    a.process(1, 3, 0, 480, 3, 960 * 8);
    a.drain();
    {
        const std::string d1 = hx(disconnect_f(a.handle));
        got.push_back("apudisconnect " + d1 + " " + hx(disconnect_f(nullptr)));
    }

    // ---- XDsp ----
    using DConnect = int32_t(WINAPI*)(void*, uint32_t, uint32_t, uint32_t, uint32_t, void**);
    using DActivate = int32_t(WINAPI*)(void*, const DspDesc*, const void**, void**);
    using DSubmit = int32_t(WINAPI*)(void*, const DspCmd*, uint32_t*);
    using DEnd = int32_t(WINAPI*)(void*);
    const auto dconnect = reinterpret_cast<DConnect>(lookup("chad.dll", "XDspConnectWithMaximumStreamLimit"));
    const auto dactivate = reinterpret_cast<DActivate>(lookup("chad.dll", "XDspActivate"));
    const auto dsubmit = reinterpret_cast<DSubmit>(lookup("chad.dll", "XDspSubmitCommand"));
    const auto ddeactivate = reinterpret_cast<DEnd>(lookup("chad.dll", "XDspDeactivate"));
    const auto ddisconnect = reinterpret_cast<DEnd>(lookup("chad.dll", "XDspDisconnect"));
    check(dconnect && dactivate && dsubmit && ddeactivate && ddisconnect, "audio: chad exports found");
    if (!(dconnect && dactivate && dsubmit && ddeactivate && ddisconnect)) return;
    std::vector<uint8_t> base_mem(0x10000);
    void* bp = base_mem.data();
    void* d = nullptr;
    struct DCase {
        const char* name;
        void* b;
        uint32_t len, secs, streams, ch;
        bool null_out;
    };
    const DCase dcases[] = {
        {"base0", nullptr, 0x10000, 4, 2, 1, false}, {"short", bp, 0x8000, 4, 2, 1, false},
        {"seconds", bp, 0x10000, 0x81, 2, 1, false}, {"streams", bp, 0x10000, 4, 0x101, 1, false},
        {"channels", bp, 0x10000, 4, 2, 3, false},  {"outnull", bp, 0x10000, 4, 2, 1, true},
        {"ok", bp, 0x10000, 4, 2, 1, false},
    };
    for (const DCase& c : dcases)
        got.push_back(std::string("dspconnect ") + c.name + " " +
                      hx(dconnect(c.b, c.len, c.secs, c.streams, c.ch, c.null_out ? nullptr : &d)));
    Lcg g{99};
    std::vector<float> ir;
    for (int i = 0; i < 3 * 2048; ++i) ir.push_back(g.flt() * 0.1f);
    {
        const uint32_t marker = 0xFFFFACE1u;
        float m;
        std::memcpy(&m, &marker, 4);
        ir.push_back(m);
    }
    for (int i = 1; i < 2048; ++i) ir.push_back(9.0f);
    const DspDesc conv{1, 0, 1024, 1, uint32_t(ir.size()), ir.data()};
    auto activate = [&](DspDesc desc, bool null_status, const void** status, void** stream) {
        *status = nullptr;
        *stream = nullptr;
        return dactivate(d, &desc, null_status ? nullptr : status, stream);
    };
    const void* st = nullptr;
    void* s = nullptr;
    got.push_back("dspactivate nullstatus " + hx(activate(conv, true, &st, &s)));
    DspDesc odd = conv;
    odd.frames = 0x300;
    got.push_back("dspactivate frames " + hx(activate(odd, false, &st, &s)));
    DspDesc stereo = conv;
    stereo.options = 2;
    got.push_back("dspactivate stereoopt " + hx(activate(stereo, false, &st, &s)));
    const void* st1 = nullptr;
    const void* st2 = nullptr;
    void* s1 = nullptr;
    void* s2 = nullptr;
    const int32_t hr1 = activate(conv, false, &st1, &s1);
    DspDesc half = conv;
    half.frames = 512;
    const int32_t hr2 = activate(half, false, &st2, &s2);
    const int32_t hr3 = activate(conv, false, &st, &s);
    got.push_back("dspactivate three " + hx(hr1) + " " + hx(hr2) + " " + hx(hr3));
    auto status = [](const void* p) {
        uint32_t w[4];
        std::memcpy(w, p, sizeof w);
        return fmt("%u %u %u 0x%x", w[0], w[1], w[2], w[3]);
    };
    const float gains[5][2] = {{1.0f, 1.0f}, {0.5f, 0.25f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {0.75f, 0.75f}};
    for (int k = 0; k < 5; ++k) {
        std::vector<float> input(1024);
        for (float& v : input) v = g.flt();
        std::vector<float> output(1024, 7.0f);
        const DspCmd c{{gains[k][0], gains[k][1]}, k == 3 ? nullptr : input.data(), output.data(), 0};
        uint32_t ticket = 0;
        const int32_t hr = s1 ? dsubmit(s1, &c, &ticket) : -1;
        got.push_back(fmt("dspsubmit %d ", k) + hx(hr) + fmt(" ticket=%u status=", ticket) + (st1 ? status(st1) : "none"));
        got.push_back(float_line("dspout", output.data(), output.size()));
    }
    {
        std::vector<float> input(1024, 0.5f), output(1024, 7.0f);
        const DspCmd c{{1.0f, 1.0f}, input.data(), output.data(), 0};
        uint32_t ticket = 0;
        const int32_t hr = s2 ? dsubmit(s2, &c, &ticket) : -1;
        bool zeros = true;
        for (int i = 0; i < 512; ++i) zeros = zeros && output[i] == 0.0f;
        uint32_t rest;
        std::memcpy(&rest, &output[600], 4);
        got.push_back("dspsubmit plain " + hx(hr) + fmt(" ticket=%u status=", ticket) + (st2 ? status(st2) : "none") +
                      fmt(" zeros=%d rest=%08x", int(zeros), rest));
    }
    {
        const std::string e1 = hx(ddeactivate(s1));
        const std::string e2 = hx(ddeactivate(s2));
        const std::string e3 = hx(ddisconnect(d));
        got.push_back("dspend " + e1 + " " + e2 + " " + e3 + " " + hx(ddisconnect(nullptr)));
    }

    // PCM from libopus against the old decoder within 3e-3; the DSP's within 1e-5.
    float pcm_worst = 0, dsp_worst = 0;
    check(got.size() == want.size(), "audio lines: want " + std::to_string(want.size()) + " got " + std::to_string(got.size()));
    for (size_t i = 0; i < got.size() && i < want.size(); ++i) {
        if (want[i].rfind("pcm ", 0) == 0)
            check(floats_close(want[i], got[i], 3e-3f, pcm_worst), "audio pcm line " + std::to_string(i) + " differs");
        else if (want[i].rfind("dspout ", 0) == 0)
            check(floats_close(want[i], got[i], 1e-5f, dsp_worst), "audio dspout line " + std::to_string(i) + " differs");
        else
            check(got[i] == want[i], "audio\n  want " + want[i] + "\n  got  " + got[i]);
    }
    std::printf("audio: pcm max difference %g, dsp max difference %g\n", double(pcm_worst), double(dsp_worst));
}

// ---- The texture computer and media's URL rule (4.7) ----------------------

struct XgDesc {
    uint32_t dimension;
    uint64_t alignment, width;
    uint32_t height;
    uint16_t depth_or_array, mips;
    uint32_t format, samples, quality, layout, flags;
};
static_assert(sizeof(XgDesc) == 0x38);
struct XgMip {
    uint64_t size, offset, slice_size;
    uint32_t pitch_texels, pitch_bytes, alignment, padded[3], elements[2], texels[2], depth_or_array, samples, swizzle;
    uint64_t bank_rotation[2];
    uint32_t slice_depth, in_tail, tail_position;
};
struct XgPlane {
    uint32_t usage;
    uint64_t size, slice_size, offset, alignment;
    uint32_t element_bytes, standard_mips, tail_mips;
    XgMip mips[15];
};
struct XgLayout {
    uint64_t size, alignment;
    uint32_t mips, planes;
    XgPlane plane[4];
    uint32_t dimension;
};
static_assert(sizeof(XgMip) == 0x70 && sizeof(XgPlane) == 0x6c8 && sizeof(XgLayout) == 0x1b40);
struct XgPacked {
    uint8_t standard, packed;
    uint32_t tiles, start;
};
struct XgTiling {
    uint32_t width;
    uint16_t height, depth;
    uint32_t start;
};

uint64_t fnv(const uint8_t* b, size_t n) {
    uint64_t x = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; ++i) x = (x ^ b[i]) * 0x100000001b3ull;
    return x;
}

std::string llu(uint64_t v) { return std::to_string(v); }

void xg_computer(std::vector<std::string>& out, const XgDesc& d) {
    using Suggest = int32_t(WINAPI*)(const XgDesc*, uint32_t, uint32_t*);
    using Create = int32_t(WINAPI*)(const XgDesc*, void**);
    static const auto suggest = reinterpret_cast<Suggest>(lookup("xg_xs.dll", "XGSuggestSwizzleMode"));
    static const auto create = reinterpret_cast<Create>(lookup("xg_xs.dll", "XGCreateTextureComputer"));
    out.push_back(fmt("desc %u %llu %llu %u %u %u %u %u %u 0x%x %u", d.dimension, (unsigned long long)d.alignment,
                      (unsigned long long)d.width, d.height, d.depth_or_array, d.mips, d.format, d.samples, d.quality,
                      d.layout, d.flags));
    uint32_t mode = 0;
    const int32_t shr = suggest(&d, 0, &mode);
    out.push_back("suggest " + hx(shr) + fmt(" 0x%x", mode));
    void* c = nullptr;
    const int32_t hr = create(&d, &c);
    out.push_back("create " + hx(hr));
    if (hr != 0) return;
    const auto slot = [c](size_t n) { return (*static_cast<void* const* const*>(c))[n]; };
    using Layout = int32_t(WINAPI*)(void*, XgLayout*);
    using Offset = uint64_t(WINAPI*)(void*, uint32_t, uint32_t, uint64_t, uint32_t, uint32_t, uint32_t, uint32_t*);
    using Into = int32_t(WINAPI*)(void*, uint8_t*, uint32_t, uint32_t, const uint8_t*, uint32_t, uint32_t);
    using From = int32_t(WINAPI*)(void*, uint8_t*, uint32_t, uint32_t, uint32_t, const uint8_t*, uint32_t, uint32_t);
    using Tile = int32_t(WINAPI*)(void*, uint32_t*, XgPacked*, uint32_t (*)[3], uint32_t*, uint32_t, XgTiling*);
    using Plain = int32_t(WINAPI*)(void*);
    using Count = uint32_t(WINAPI*)(void*);
    const auto layout = reinterpret_cast<Layout>(slot(2));
    const auto offset = reinterpret_cast<Offset>(slot(6));
    const auto into = reinterpret_cast<Into>(slot(8));
    const auto from = reinterpret_cast<From>(slot(9));
    const auto tiling = reinterpret_cast<Tile>(slot(10));
    const auto unused = reinterpret_cast<Plain>(slot(3));
    const auto release = reinterpret_cast<Count>(slot(1));
    const auto add_ref = reinterpret_cast<Count>(slot(0));

    auto l = std::make_unique<XgLayout>();
    std::memset(l.get(), 0xcd, sizeof(XgLayout));
    const int32_t lhr = layout(c, l.get());
    out.push_back("layout " + hx(lhr) + " null=" + hx(layout(c, nullptr)) + " size=" + llu(l->size) +
                  " align=" + llu(l->alignment) + fmt(" mips=%u planes=%u dim=%u", l->mips, l->planes, l->dimension));
    for (uint32_t p = 0; p < l->planes; ++p) {
        const XgPlane& pl = l->plane[p];
        out.push_back(fmt("plane %u usage=%u size=", p, pl.usage) + llu(pl.size) + " slice=" + llu(pl.slice_size) +
                      " offset=" + llu(pl.offset) + " align=" + llu(pl.alignment) +
                      fmt(" bpe=%u standard=%u tail=%u", pl.element_bytes, pl.standard_mips, pl.tail_mips));
        for (uint32_t m = 0; m < l->mips; ++m) {
            const XgMip& x = pl.mips[m];
            out.push_back(fmt("mip %u %u ", p, m) + llu(x.size) + " " + llu(x.offset) + " " + llu(x.slice_size) +
                          fmt(" %u %u %u %u,%u,%u %u,%u %u,%u %u %u %u ", x.pitch_texels, x.pitch_bytes, x.alignment,
                              x.padded[0], x.padded[1], x.padded[2], x.elements[0], x.elements[1], x.texels[0],
                              x.texels[1], x.depth_or_array, x.samples, x.swizzle) +
                          llu(x.bank_rotation[0] | x.bank_rotation[1]) +
                          fmt(" %u %u %u", x.slice_depth, x.in_tail, x.tail_position));
        }
    }
    const uint32_t tiling_asks[2][2] = {{0, 64}, {3, 2}};
    for (const auto& ask : tiling_asks) {
        const uint32_t first = ask[0], room = ask[1];
        uint32_t tiles = 0, shape[3] = {}, n = room;
        XgPacked packed{};
        std::vector<XgTiling> list(room);
        const int32_t thr = tiling(c, &tiles, &packed, &shape, &n, first, list.data());
        std::string line = fmt("tiling %u %u ", first, room) + hx(thr) +
                           fmt(" tiles=%u packed=%u,%u,%u,%u shape=%u,%u,%u n=%u", tiles, packed.standard, packed.packed,
                               packed.tiles, packed.start, shape[0], shape[1], shape[2], n);
        if (thr == 0)
            for (uint32_t i = 0; i < n; ++i)
                line += fmt(" %u:%u:%u:%u", list[i].width, list[i].height, list[i].depth, list[i].start);
        out.push_back(line);
    }
    {
        const std::string u = hx(unused(c));
        const uint32_t a = add_ref(c);
        out.push_back("unused " + u + fmt(" refs %u %u", a, release(c)));
    }
    const uint32_t* el = l->plane[0].mips[0].elements;
    const auto sat = [](uint32_t v) { return v ? v - 1 : 0; };
    struct Probe {
        uint32_t plane, mip;
        uint64_t x;
        uint32_t y, z;
    };
    const Probe probes[6] = {{0, 0, 0, 0, 0},
                             {0, 0, el[0] / 2, el[1] / 2, 0},
                             {0, 0, sat(el[0]), sat(el[1]), 0},
                             {0, sat(l->mips), 0, 0, 0},
                             {0, 0, uint64_t(el[0]) + 5, 0, 0},
                             {5, 0, 0, 0, 0}};
    for (const Probe& p : probes) {
        uint32_t bit = 7;
        const uint64_t at = offset(c, p.plane, p.mip, p.x, p.y, p.z, 0, &bit);
        out.push_back(fmt("offset %u %u %llu %u %u = ", p.plane, p.mip, (unsigned long long)p.x, p.y, p.z) + llu(at) +
                      fmt(" bit=%u", bit));
    }
    std::vector<uint8_t> tiled(size_t(l->size) + 64, 0);
    const uint32_t per = d.dimension == 4 ? 1u : uint32_t(std::max<uint16_t>(d.depth_or_array, 1));
    const uint32_t subs = std::max<uint32_t>(l->mips * per, 1);
    std::vector<uint32_t> picks;
    for (const uint32_t s : {0u, 1u, 2u, subs - 1, subs})
        if (s <= subs) picks.push_back(s);
    for (uint32_t plane = 0; plane < l->planes; ++plane) {
        for (const uint32_t sub : picks) {
            const XgMip& m = l->plane[plane].mips[sub % std::max<uint32_t>(l->mips, 1)];
            const uint32_t bpe = l->plane[plane].element_bytes;
            const uint32_t row = m.elements[0] * bpe + 16;
            const uint32_t depth_pitch = row * std::max<uint32_t>(m.elements[1], 1);
            const uint32_t depths = std::max<uint32_t>(m.depth_or_array, 1);
            const size_t len = size_t(depth_pitch * depths) + 64;
            std::vector<uint8_t> linear(len);
            for (size_t i = 0; i < len; ++i) linear[i] = uint8_t((i * 31 + 7 + sub) & 0xff);
            const int32_t h1 = into(c, tiled.data(), plane, sub, linear.data(), row, depth_pitch);
            std::vector<uint8_t> back(len, 0);
            const int32_t h2 = from(c, back.data(), plane, sub, 0, tiled.data(), row, depth_pitch);
            out.push_back(fmt("copy %u %u %u %u ", plane, sub, row, depth_pitch) + hx(h1) +
                          fmt(" %016llx ", (unsigned long long)fnv(tiled.data(), tiled.size())) + hx(h2) +
                          fmt(" %016llx", (unsigned long long)fnv(back.data(), back.size())));
        }
    }
    {
        const std::string a = hx(into(c, nullptr, 0, 0, tiled.data(), 64, 64));
        const std::string b = hx(from(c, tiled.data(), 0, 0, 0, nullptr, 64, 64));
        out.push_back("copynull " + a + " " + b + " " + hx(into(c, tiled.data(), 3, 0, tiled.data(), 64, 64)));
    }
    out.push_back(fmt("release %u", release(c)));
}

std::string utf16_hex(std::wstring_view s) {
    std::string out;
    for (const wchar_t c : s) out += fmt("%04x", unsigned(uint16_t(c)));
    return out;
}

void run_xg(const char* path) {
    std::ifstream in(path);
    if (!in) {
        check(false, std::string("xg fixture ") + path);
        return;
    }
    std::vector<std::string> want;
    for (std::string l; std::getline(in, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (!l.empty()) want.push_back(l);
    }
    check(lookup("xg_xs.dll", "XGCreateTextureComputer") && lookup("xg_xs.dll", "XGSuggestSwizzleMode"),
          "xg: exports found");
    std::vector<std::string> got;
    for (const std::string& l : want) {
        if (l.rfind("desc ", 0) == 0) {
            const auto w = fields(l);
            XgDesc d{};
            d.dimension = uint32_t(std::stoul(w[1]));
            d.alignment = std::stoull(w[2]);
            d.width = std::stoull(w[3]);
            d.height = uint32_t(std::stoul(w[4]));
            d.depth_or_array = uint16_t(std::stoul(w[5]));
            d.mips = uint16_t(std::stoul(w[6]));
            d.format = uint32_t(std::stoul(w[7]));
            d.samples = uint32_t(std::stoul(w[8]));
            d.quality = uint32_t(std::stoul(w[9]));
            d.layout = uint32_t(std::stoul(w[10], nullptr, 16));
            d.flags = uint32_t(std::stoul(w[11]));
            xg_computer(got, d);
        } else if (l.rfind("nulls ", 0) == 0) {
            using Suggest = int32_t(WINAPI*)(const void*, uint32_t, uint32_t*);
            using Create = int32_t(WINAPI*)(const void*, void**);
            const auto suggest = reinterpret_cast<Suggest>(lookup("xg_xs.dll", "XGSuggestSwizzleMode"));
            const auto create = reinterpret_cast<Create>(lookup("xg_xs.dll", "XGCreateTextureComputer"));
            const XgDesc d0{3, 0, 128, 4, 1, 1, 28, 1, 0, 0, 0};
            uint32_t mode = 0;
            void* c = nullptr;
            const std::string a = hx(suggest(nullptr, 0, &mode));
            const std::string b = hx(create(nullptr, &c));
            got.push_back("nulls " + a + " " + b + " " + hx(create(&d0, nullptr)));
        } else if (l.rfind("url ", 0) == 0) {
            const size_t end = l.find(' ', 4);
            const std::string hex_in = l.substr(4, end - 4);
            std::wstring url;
            for (size_t i = 0; i + 4 <= hex_in.size(); i += 4)
                url += wchar_t(std::stoul(hex_in.substr(i, 4), nullptr, 16));
            const auto r = vicious::hle::media_checked_url(url.c_str());
            if (const auto* ok = std::get_if<std::wstring>(&r)) got.push_back("url " + hex_in + " ok " + utf16_hex(*ok));
            else got.push_back("url " + hex_in + " err " + hx(std::get<int32_t>(r)));
        } else if (l.rfind("urlnull ", 0) == 0) {
            got.push_back("urlnull " + hx(std::get<int32_t>(vicious::hle::media_checked_url(nullptr))));
        }
    }
    check(got.size() == want.size(), "xg lines: want " + std::to_string(want.size()) + " got " + std::to_string(got.size()));
    for (size_t i = 0; i < got.size() && i < want.size(); ++i)
        check(got[i] == want[i], "xg\n  want " + want[i] + "\n  got  " + got[i]);
}

// ---- Input: the keyboard's stand-in pad, the pads joined, scripts, bindings (4.8) ----

float input_float(const std::string& s) {
    float v = 0;
    std::from_chars(s.data(), s.data() + s.size(), v);
    return v;
}

// "buttons,lt,rt,lx,ly,rx,ry" as the fixture writes a pad.
vicious::hle::input::PadState input_pad(const std::string& text) {
    std::vector<std::string> parts;
    size_t from = 0;
    while (true) {
        const size_t comma = text.find(',', from);
        parts.push_back(text.substr(from, comma == std::string::npos ? std::string::npos : comma - from));
        if (comma == std::string::npos) break;
        from = comma + 1;
    }
    vicious::hle::input::PadState p;
    if (parts.size() != 7) return p;
    p.buttons = uint32_t(std::stoul(parts[0]));
    p.left_trigger = input_float(parts[1]);
    p.right_trigger = input_float(parts[2]);
    p.left_x = input_float(parts[3]);
    p.left_y = input_float(parts[4]);
    p.right_x = input_float(parts[5]);
    p.right_y = input_float(parts[6]);
    return p;
}

std::vector<std::string> input_split(const std::string& s, char by) {
    std::vector<std::string> out;
    size_t from = 0;
    while (true) {
        const size_t at = s.find(by, from);
        out.push_back(s.substr(from, at == std::string::npos ? std::string::npos : at - from));
        if (at == std::string::npos) return out;
        from = at + 1;
    }
}

void run_input(const char* path) {
    namespace in = vicious::hle::input;
    std::ifstream file(path);
    if (!file) {
        check(false, std::string("input fixture ") + path);
        return;
    }
    size_t lines = 0;
    for (std::string l; std::getline(file, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.empty()) continue;
        ++lines;
        const size_t space = l.find(' ');
        const size_t arrow = l.find(" => ");
        if (space == std::string::npos || arrow == std::string::npos || arrow < space) {
            check(false, "input: bad line " + l);
            continue;
        }
        const std::string kind = l.substr(0, space);
        const std::string arg = l.substr(space + 1, arrow - space - 1);
        const std::string want = l.substr(arrow + 4);
        std::string got;
        if (kind == "fallback") {
            in::Keys keys;
            if (arg != "-")
                for (const std::string& k : input_split(arg, ',')) {
                    in::KeyState s;
                    s.virtual_key = uint8_t(std::stoul(k, nullptr, 16));
                    keys.push_back(s);
                }
            got = in::test_fallback(keys);
        } else if (kind == "merged") {
            in::Pads pads;
            const auto parts = input_split(arg, ';');
            for (size_t i = 0; i < pads.size() && i < parts.size(); ++i)
                if (parts[i] != "-") pads[i] = input_pad(parts[i]);
            got = in::test_merged(pads);
        } else if (kind == "with_keys") {
            const auto parts = input_split(arg, ';');
            got = parts.size() == 2 ? in::test_with_keys(input_pad(parts[0]), input_pad(parts[1])) : "?";
        } else if (kind == "script") {
            got = in::script_parsed(arg == "-" ? std::string() : unhex(arg));
        } else if (kind == "bindings") {
            got = in::bindings::parsed_for_test(arg == "-" ? std::string() : unhex(arg));
        } else {
            got = "unknown kind";
        }
        check(got == want, "input " + kind + " " + arg.substr(0, 60) + "\n  want " + want + "\n  got  " + got);
    }
    check(lines > 0, "input: fixture lines");
    const std::string taps = in::test_taps();
    check(taps.empty(), "input: short taps: " + taps);
    const std::string active = in::test_active_pad();
    check(active.empty(), "input: the pad last moved: " + active);
    const std::string wheel = in::bindings::test_at_the_wheel();
    check(wheel.empty(), "input: keyboard driving: " + wheel);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 77;
    // The DirectStorage fixture's store identity and entries were recorded
    // with the earlier BC7 dictionary reading (VICIOUS_BCPACK_FIX=0); the
    // default reading gives the store another identity.
    SetEnvironmentVariableW(L"VICIOUS_BCPACK_FIX", L"0");
    std::ifstream in(argv[1]);
    if (!in) {
        std::printf("no fixture %s: skipped\n", argv[1]);
        return 77;
    }
    std::vector<std::string> lines;
    for (std::string l; std::getline(in, l);) lines.push_back(l);

    size_t at = 0;
    for (; at < lines.size() && lines[at].rfind("manifest ", 0) == 0; ++at) {
        const auto w = fields(lines[at]);
        const std::string manifest = unhex(w[1]);
        struct Seen {
            uint32_t id;
            std::string store;
            uint64_t bytes;
        } seen{};
        vicious_hle_title_from_manifest(
            manifest.data(), manifest.size(),
            [](void* c, const vicious_hle_title* t) {
                auto* s = static_cast<Seen*>(c);
                s->id = t->id;
                s->store.assign(t->store_id, t->store_id_len);
                s->bytes = t->storage_bytes;
            },
            &seen);
        const std::string want = w[2] + " " + w[3] + " " + w[4];
        const std::string got =
            std::to_string(seen.id) + " " + hex(seen.store.data(), seen.store.size()) + " " + std::to_string(seen.bytes);
        check(want == got, "manifest " + std::to_string(at) + ": want " + want + " got " + got);
    }
    for (; at < lines.size() && lines[at].rfind("allows ", 0) == 0; ++at) {
        const auto w = fields(lines[at]);
        const std::string dll = unhex(w[1]);
        const int32_t got = vicious_hle_host_allows(nullptr, nullptr, 0, dll.data(), dll.size());
        check(std::to_string(got) == w.back(), "allows " + dll);
    }
    if (at < lines.size() && lines[at].rfind("default ", 0) == 0) {
        const char* names[64];
        size_t lens[64];
        const size_t n = vicious_hle_host_default(names, lens, 64);
        std::string got;
        for (size_t i = 0; i < n; ++i) got += (i ? "," : "") + std::string(names[i], lens[i]);
        check(got == lines[at].substr(8), "default list");
        ++at;
    }
    size_t count = 0;
    const vicious_hle_module* modules = vicious_hle_modules(&count);
    for (; at < lines.size() && lines[at].rfind("module ", 0) == 0; ++at) {
        const std::string want = lines[at].substr(7);
        const std::string name = want.substr(0, want.find('|'));
        bool found = false;
        for (size_t m = 0; m < count; ++m) {
            if (std::string(modules[m].name, modules[m].name_len) != name) continue;
            found = true;
            std::string got = name + "|";
            for (size_t i = 0; i < modules[m].dll_count; ++i) got += (i ? "," : "") + std::string(modules[m].dlls[i]);
            got += "|";
            for (size_t i = 0; i < modules[m].export_count; ++i)
                got += (i ? "," : "") + std::string(modules[m].exports[i].name, modules[m].exports[i].name_len);
            check(got == want, "module " + name + ": got " + got);
        }
        check(found, "module " + name + " in the table");
    }
    if (at < lines.size() && lines[at].rfind("order ", 0) == 0) {
        // The modules sit at the places the record names.
        const auto order = lines[at].substr(6);
        std::vector<std::string> names;
        for (size_t s = 0, e; s <= order.size(); s = e + 1) {
            e = order.find(',', s);
            if (e == std::string::npos) e = order.size();
            names.push_back(order.substr(s, e - s));
        }
        check(names.size() == count, "table size");
        for (size_t i = 0; i < names.size() && i < count; ++i)
            if (modules[i].name_len)
                check(std::string(modules[i].name, modules[i].name_len) == names[i], "order " + names[i]);
        ++at;
    }
    for (; at < lines.size() && lines[at].rfind("query ", 0) == 0; ++at) {
        const auto w = fields(lines[at]);
        const auto pg = guid(w[1]), ig = guid(w[2]);
        void* o = nullptr;
        const int32_t hr = query()(&pg, &ig, &o);
        // Every area is C++ now (4.4): all are checked.
        std::string area = o ? std::string(static_cast<const char* const*>(o)[1]) : "";
        const std::string want_area = w[4];
        check(hr_text(hr) == w[3] && area == want_area, "query " + w[1] + " " + w[2] + " got " + hr_text(hr) + " " + area);
        check(guid_text(pg) == w[1], "guid text " + w[1]);
    }
    using Str = int32_t(WINAPI*)(const void*, size_t, char*, size_t*);
    using Analytics = void*(WINAPI*)(const void*, void*);
    using Open = LONG(WINAPI*)(HKEY, const wchar_t*, DWORD, REGSAM, HKEY*);
    using OpenOld = LONG(WINAPI*)(HKEY, const wchar_t*, HKEY*);
    using RegQuery = LONG(WINAPI*)(HKEY, const wchar_t*, DWORD*, DWORD*, BYTE*, DWORD*);
    using Close = LONG(WINAPI*)(HKEY);
    const auto open = reinterpret_cast<Open>(lookup("advapi32.dll", "RegOpenKeyExW"));
    const auto open_old = reinterpret_cast<OpenOld>(lookup("advapi32.dll", "RegOpenKeyW"));
    const auto reg_query = reinterpret_cast<RegQuery>(lookup("advapi32.dll", "RegQueryValueExW"));
    const auto close = reinterpret_cast<Close>(lookup("advapi32.dll", "RegCloseKey"));
    const HKEY lm = reinterpret_cast<HKEY>(uintptr_t(0xffffffff80000002ull));
    HKEY key = nullptr;
    for (; at < lines.size(); ++at) {
        const std::string& line = lines[at];
        const auto w = words(line);
        if (w[0] == "string") {
            void* sys = object(kSystem[0], kSystem[1]);
            const auto f = reinterpret_cast<Str>(method(sys, std::stoul(w[1])));
            char buf[64];
            std::memset(buf, 0xcc, sizeof buf);
            size_t used = 0xdead;
            const int32_t hr = f(sys, std::stoul(w[2]), buf, &used);
            const std::string got = hr_text(hr) + " " + std::to_string(used) + " " + hex(buf, 64);
            check(got == w[3] + " " + w[4] + " " + w[5], line);
        } else if (w[0] == "stringnull") {
            void* sys = object(kSystem[0], kSystem[1]);
            const auto f = reinterpret_cast<Str>(method(sys, std::stoul(w[1])));
            check(hr_text(f(sys, 64, nullptr, nullptr)) == w[2], line);
        } else if (w[0] == "analytics") {
            g_console = uint32_t(std::stoul(w[1]));
            void* an = object(kAnalytics, kAnalytics);
            const auto f = reinterpret_cast<Analytics>(method(an, 3));
            uint8_t info[8 + 8 + 64 + 64] = {};
            void* r = f(an, info);
            check(std::string(r == info ? "1" : "0") == w[2] && hex(info, sizeof info) == w[3], "analytics " + w[1]);
        } else if (w[0] == "regopen") {
            // The key's path: the first open of each console is the exact
            // case, the second the other.
            static int n = 0;
            const char* path = (n++ % 2 == 0) ? "Software\\Microsoft\\Windows NT\\CurrentVersion\\OEM"
                                              : "SOFTWARE\\MICROSOFT\\WINDOWS NT\\CURRENTVERSION\\oem";
            HKEY k2 = nullptr;
            const LONG r = open(lm, wide(path).c_str(), 0, 0x20019, &key);
            const LONG r2 = open_old(lm, wide(path).c_str(), &k2);
            check(std::to_string(r) + " " + std::to_string(r2) + " " + (key && key == k2 ? "1" : "0") ==
                      w[1] + " " + w[2] + " " + w[3],
                  line);
        } else if (w[0] == "regsub") {
            HKEY sub = nullptr;
            check(std::to_string(open(key, L"x", 0, 0x20019, &sub)) == w[1], line);
        } else if (w[0] == "regquery") {
            const DWORD room = DWORD(std::stoul(w[2]));
            const bool with_data = w[3] == "true", with_size = w[4] == "true", with_kind = w[5] == "true";
            DWORD kind = 0xaa, size = room;
            uint8_t data[8];
            std::memset(data, 0xcc, sizeof data);
            const LONG r = reg_query(key, wide(w[1]).c_str(), nullptr, with_kind ? &kind : nullptr,
                                     with_data ? data : nullptr, with_size ? &size : nullptr);
            const std::string got = std::to_string(r) + " " + std::to_string(kind) + " " + std::to_string(size) + " " +
                                    hex(data, 8);
            check(got == w[6] + " " + w[7] + " " + w[8] + " " + w[9], line + " got " + got);
        } else if (w[0] == "regclose") {
            check(std::to_string(close(key)) == w[1], line);
        } else if (w[0] == "titleid") {
            vicious_hle_title t{0x1234abcd, "", 0, nullptr, 0, 0};
            vicious_hle_set_title(&t);
            using TitleId = int32_t(WINAPI*)(const void*, uint32_t*);
            void* title = object("973a344e-24bf-4d0f-8457-56c534892b29", "2549f142-6419-4a06-97b5-931aab7c2f34");
            const auto f = reinterpret_cast<TitleId>(method(title, 3));
            uint32_t id = 0;
            const int32_t hr = f(title, &id);
            const int32_t hr_null = f(title, nullptr);
            char b[64];
            std::snprintf(b, sizeof b, "0x%x", id);
            check(hr_text(hr) + " " + b + " " + hr_text(hr_null) == w[1] + " " + w[2] + " " + w[3], line);
        } else if (w[0] == "features") {
            using Feature = bool(WINAPI*)(const void*, uint32_t);
            void* feat = object("8836fe87-edb9-4fe3-8dad-05f0d2cd5b40", "8836fe87-edb9-4fe3-8dad-05f0d2cd5b40");
            const auto f = reinterpret_cast<Feature>(method(feat, 3));
            std::string got;
            for (uint32_t i = 0; i < 25; ++i) got += f(feat, i) ? '1' : '0';
            check(got == w[1], line);
        }
    }
    if (argc > 2) run_xmem(argv[2]);
    if (argc > 3) run_saves(argv[3]);
    if (argc > 4) run_runtime(argv[4]);
    if (argc > 5) run_dstorage(argv[5]);
    if (argc > 6) run_audio(argv[6]);
    if (argc > 7) run_xg(argv[7]);
    if (argc > 8) run_input(argv[8]);
    // Unset (as ctest runs it), the record side's priority part and the kept wake boost are on.
    check(vicious_hle_placement_boost_kept() == 1, "the wake boost is kept by default");
    {
        // DirectStorage starts the oldest batch first and, in a batch, the
        // costliest reads first (VICIOUS_DSTORAGE_ORDER unset, as ctest runs it).
        namespace ds = vicious::hle::dstorage;
        check(ds::oldest_first(), "dstorage starts the oldest batch first by default");
        ds::Request bc7{}, zlib{}, raw{};
        bc7.options = uint64_t(7) << 1;
        bc7.source_size = zlib.source_size = 1u << 20;
        bc7.destination_size = zlib.destination_size = raw.source_size = raw.destination_size = 4u << 20;
        zlib.options = ds::kZlib;
        check(ds::read_cost(bc7) > ds::read_cost(zlib) && ds::read_cost(bc7) > ds::read_cost(raw),
              "a BC7 level costs a dstorage worker more than a zlib or raw read of its size");
    }
    std::printf("hle: %d checked, %d failed\n", checked, failures);
    return failures ? 1 : 0;
}
