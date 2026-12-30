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

#include "bridge/formats.h"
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
#include "hle/options/achievements_page.h"
#include "hle/audio/reverb.h"
#include "hle/dstorage.h"
#include "hle/placement.h"
#include "hle/readagain.h"
#include "hle/runtime.h"
#include "hle/storage.h"
#include "hle/xasync.h"
#include "hle/zlib.h"
#include "hle/input/input.h"
#include "hle/input/padtrackmix.h"
#include "hle/options/options.h"

namespace vicious::hle {
// media.cpp's URL rule: the URL handed to the host, or the refusal.
std::variant<std::wstring, int32_t> media_checked_url(const wchar_t* url);
}  // namespace vicious::hle

namespace vicious::hle {
std::pair<uintptr_t, uintptr_t> xmem_address_range(uint64_t flags);
void* xmem_keep_room();
void xmem_test_refuses(bool (*refuses)(uintptr_t at, size_t len));
namespace save_test {
std::string file_name_of(std::string_view name);
std::optional<std::string> decoded(const std::string& file);
std::string dir_of(std::string_view name);
bool settings_carried_of(const std::filesystem::path& story, const std::filesystem::path& cave);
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
std::string handed_in(const std::filesystem::path& root, uint32_t count);
}  // namespace save_test
namespace audio {
void opus_settled(void* handle);
}  // namespace audio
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
int32_t vicious_hle_record_mask(size_t*) { return 0; }
int32_t vicious_hle_record_title_kind(uintptr_t, uintptr_t) { return 0; }
int32_t vicious_hle_record_title_mask(int32_t, size_t*) { return 0; }
int32_t vicious_hle_record_frame_mask(size_t*) { return 0; }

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
void vicious_gpu_hostdev_picture_place(float* p) {
    p[0] = p[1] = 0.0f;
    p[2] = p[3] = 1.0f;
}
void vicious_gpu_hostdev_ask_fullscreen(int32_t) {}
void vicious_gpu_queue_on_present(void (*)(void*), void*) {}
int32_t vicious_gpu_pipeline_warm_over(void) { return 1; }
int32_t vicious_gpu_hdr_display(float*) { return 0; }
void vicious_gpu_shot_ask(void) {}
void vicious_gpu_throttle(int32_t, float) {}
void vicious_gpu_hdr_want(int32_t) {}
void vicious_gpu_hdr_windows(int32_t) {}
void vicious_gpu_planes_look(int32_t) {}
void vicious_gpu_hdr_levels(int32_t, double) {}
void vicious_gpu_dlss_fov_widened(float, float) {}
void vicious_gpu_pipeline_end(uint32_t) {}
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
uint64_t vicious_gpu_split_vq_begin(void) { return 0; }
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
void vicious_gpu_loader_cores(void) {}
uint32_t vicious_gpu_loader_core_count(void) { return 0; }
void vicious_gpu_stall_exit_summary_from(vicious_gpu_call, void*) {}
void vicious_gpu_stall_exit_summaries(void) {}
void vicious_gpu_vmcalls_count(uint32_t, uint64_t) {}
void vicious_gpu_vmcalls_mapping_note(size_t, uint64_t) {}
void vicious_gpu_vmcalls_mapping_change(int32_t, size_t, size_t, int32_t, uint64_t) {}
void vicious_gpu_watch_kernel_write_begins(size_t, size_t) {}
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
void vicious_gpu_memory_saver_set(int32_t) {}
void vicious_gpu_cardmem_ask_texture_drop(uint32_t) {}
const char* vicious_gpu_cardmem_texture_drop_status(void) { return ""; }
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
int32_t vicious_gpu_dlss_wanted(void) { return 0; }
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
        // Handed out and given back past the 128 GiB a title's page numbers
        // reach: they start again below, and none in use is given twice.
        {
            size_t one = 1;
            uintptr_t kept = 0;
            check(allocate(0, &one, &kept) && kept != 0, "page numbers: one kept");
            std::vector<uintptr_t> many(8192);
            size_t past = 0, twice = 0, refused = 0;
            for (int i = 0; i < 270; ++i) {
                size_t n = many.size();
                if (!allocate(0, &n, many.data())) {
                    ++refused;
                    continue;
                }
                for (const uintptr_t p : many) {
                    past += p >= (uintptr_t(1) << 25);
                    twice += p == kept;
                }
                free_pages(many.size(), many.data());
            }
            check(refused == 0 && past == 0 && twice == 0,
                  "page numbers: " + std::to_string(refused) + " refused, " + std::to_string(past) + " past the end, " +
                      std::to_string(twice) + " in use given again");
            free_pages(1, &kept);
        }
        // (4.10. Five stones in one row, first one taken. The row is laid again, one stone slips: always, then only once.)
        {
            static uintptr_t slips = 0;
            static int times = 0;
            const uintptr_t row = reinterpret_cast<uintptr_t>(vicious_hle_xmem_virtual_alloc(nullptr, 5 * k64K, 0x20402000, 0, 0x04));
            uintptr_t five[5] = {};
            size_t n = 5;
            check(row != 0 && allocate(0, &n, five) && n == 5, "pages laid again: five pages");
            const auto there = [](uintptr_t at) {
                MEMORY_BASIC_INFORMATION m{};
                return VirtualQuery(reinterpret_cast<void*>(at), &m, sizeof m) != 0 && m.State == MEM_COMMIT;
            };
            for (const int often : {1 << 20, 1}) {
                check(reinterpret_cast<uintptr_t>(map(reinterpret_cast<void*>(row), 5, five)) == row, "pages laid again: mapped");
                for (uintptr_t k = 0; k < 5; ++k) *reinterpret_cast<volatile uint32_t*>(row + k * k64K) = 0xA0 + uint32_t(k);
                slips = row + 2 * k64K;
                times = often;
                vicious::hle::xmem_test_refuses([](uintptr_t at, size_t len) {
                    // (The whole row never goes in one piece, so each stone is laid by itself.)
                    if (len > k64K) return true;
                    if (at != slips || times == 0) return false;
                    --times;
                    return true;
                });
                map(reinterpret_cast<void*>(row), 1, nullptr);
                vicious::hle::xmem_test_refuses(nullptr);
                std::string seen;
                for (uintptr_t k = 0; k < 5; ++k)
                    seen += !there(row + k * k64K) ? '-' : *reinterpret_cast<volatile uint32_t*>(row + k * k64K) == 0xA0 + uint32_t(k) ? '+' : '?';
                const std::string wanted = often == 1 ? "-++++" : "-+-++";
                check(seen == wanted, "pages laid again: want " + wanted + " got " + seen);
                map(reinterpret_cast<void*>(row), 5, nullptr);
            }
            free_pages(5, five);
        }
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
        // A 2 MiB boundary is promised to a block of 2 MiB pages alone
        // (0x20000000 without 0x400000). Where Windows puts any other is
        // chance: its first free place above 4 GiB is one, unless something
        // else lies there.
        std::string g = got[i];
        char kind[32]{};
        if (sscanf_s(g.c_str(), "valloc %*s %31s", kind, unsigned(sizeof kind)) == 1 &&
            (std::strtoul(kind, nullptr, 16) & 0x20400000) != 0x20000000) {
            const size_t at = g.find(" align2m="), there = want[i].find(" align2m=");
            if (at != std::string::npos && at == there) g[at + 9] = want[i][at + 9];
        }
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
    const std::filesystem::path root = std::filesystem::temp_directory_path() /
                                       ("vicious-test-saves-" + std::to_string(GetCurrentProcessId()));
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
    // Cave of its own (VICIOUS_SANDBOX): story's settings come along once, story's saves never, story stays whole.
    {
        namespace fs = std::filesystem;
        const auto story = root / L"story" / L"u" / L"c", cave = root / L"sandbox" / L"u" / L"c";
        fs::create_directories(story, ec);
        fs::create_directories(cave, ec);
        const std::string kOwn = "SettingsProfileSettings";
        const auto den = [&](const fs::path& r, const std::string& n) { return r / fs::path(st::dir_of(n)).filename(); };
        check(!st::settings_carried_of(story, cave) && fs::is_empty(cave, ec), "sandbox: nothing to take along yet");
        for (const std::string& n : {kOwn, std::string("SARC0000")}) {
            fs::create_directories(den(story, n), ec);
            st::round(den(story, n), {{1, n, n, {{"a", {1}}}}});
        }
        check(st::settings_carried_of(story, cave), "sandbox: the settings come along");
        std::string got = st::round(den(cave, kOwn), {});
        check(got == "v1 " + kOwn + " " + kOwn + " 1 a=01" && !fs::exists(den(cave, "SARC0000"), ec), "sandbox: the settings alone, whole: " + got);
        check(!fs::exists(cave.parent_path() / L"settings.part", ec), "sandbox: nothing half done is left");
        st::round(den(cave, kOwn), {{2, kOwn, kOwn, {{"a", {2}}}}});
        check(!st::settings_carried_of(story, cave), "sandbox: once only");
        got = st::round(den(cave, kOwn), {}) + ", " + st::round(den(story, kOwn), {}) + ", " + st::round(den(story, "SARC0000"), {});
        check(got == "v2 " + kOwn + " " + kOwn + " 1 a=02, v1 " + kOwn + " " + kOwn + " 1 a=01, v1 SARC0000 SARC0000 1 a=01", "sandbox: each keeps its own: " + got);
    }
    // A torn version never costs the save: the newest complete one is read,
    // and only what is older goes.
    {
        const auto dir = root / std::filesystem::path(st::dir_of("slot")).filename();
        std::filesystem::create_directories(dir, ec);
        const auto there = [&](const wchar_t* version) { return std::filesystem::exists(dir / version, ec); };
        std::string got = st::round(dir, {{1, "slot", "One", {{"a", {1}}}}});
        check(got == "v1 slot One 1 a=01", "saves: the first version: " + got);
        got = st::round(dir, {{2, "slot", "Two", {{"a", {2}}, {"b", {3}}}}});
        check(got == "v2 slot Two 2 a=02 b=03" && !there(L"v1"), "saves: the older version goes: " + got);
        got = st::round(dir, {});
        check(got == "v2 slot Two 2 a=02 b=03", "saves: read again: " + got);
        // Version 3 torn before anything read it.
        const auto torn = [&](const wchar_t* gone) {
            std::filesystem::create_directories(dir / L"v3", ec);
            std::filesystem::copy(dir / L"v2", dir / L"v3", std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(dir / L"v3" / gone, ec);
        };
        torn(L"1");
        got = st::round(dir, {});
        check(got == "v2 slot Two 2 a=02 b=03" && there(L"v3"), "saves: a version without a blob is passed over: " + got);
        torn(L"manifest");
        got = st::round(dir, {});
        check(got == "v2 slot Two 2 a=02 b=03", "saves: a version without its manifest is passed over: " + got);
        // (slot, Two, a: cut clean at a name's end, "b" no longer named.)
        torn(L"none");
        std::filesystem::resize_file(dir / L"v3" / L"manifest", 20, ec);
        got = st::round(dir, {});
        check(got == "v2 slot Two 2 a=02 b=03" && there(L"v3"), "saves: a version that no longer names every blob is passed over: " + got);
        std::filesystem::remove(dir / L"v2" / L"parts", ec);
        got = st::round(dir, {});
        check(got == "v2 slot Two 2 a=02 b=03", "saves: a version from before the count is whole: " + got);
        got = st::round(dir, {{4, "slot", "Four", {{"a", {4}}}}});
        check(got == "v4 slot Four 1 a=04" && !there(L"v2") && !there(L"v3"), "saves: the next one ends them: " + got);
        std::filesystem::remove(dir / L"v4" / L"0", ec);
        got = st::round(dir, {});
        check(got == "v4 slot Four 1 a=" && there(L"v4"), "saves: with none complete, what is left is read: " + got);
    }
    // Updates handed in faster than the disk takes them: written in their
    // order, all of them there for the first read after them, and every call
    // ended well.
    {
        const auto many = root / L"many";
        std::filesystem::create_directories(many, ec);
        const std::string got = st::handed_in(many, 12);
        check(got == "a=11 blobs=13 good=12", "saves: twelve updates handed in at once: " + got);
        check(vicious::hle::saves_written(10'000), "saves: nothing left to write");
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

// A block used again while the title never took its last call's result, and
// a wait for calls that end with no result to take.
void again() {
    void* o = object("073b7dcb-1fcf-4030-94be-e3c9eb623428", "073b7dcb-1fcf-4030-94be-e3c9eb623428");
    if (!o) return;
    using Create = int32_t(WINAPI*)(void*, uint32_t, uint32_t, void**);
    using Close = void(WINAPI*)(void*, void*);
    void* q = nullptr;
    check(reinterpret_cast<Create>(method(o, 0x60 / 8))(o, 1, 1, &q) == 0 && q, "again: a thread-pool queue");
    if (!q) return;
    constexpr int32_t kPending = int32_t(0x8000000Au);
    Block b{};
    b.queue = static_cast<xa::Queue*>(q);
    check(xa::begin(&b, c(21), &kId1, nullptr, prov) == 0, "again: begun");
    check(xa::begin(&b, c(21), &kId1, nullptr, prov) < 0, "again: a call under way keeps its block");
    xa::complete(&b, 0, 4);
    check(xa::get_status(&b, false) == 0, "again: over, its result not taken");
    check(xa::begin(&b, c(22), &kId1, nullptr, prov) == 0, "again: the block begins the next call");
    check(xa::get_status(&b, false) == kPending, "again: which is under way");
    xa::complete(&b, 0, 4);
    uint8_t buf[8] = {};
    size_t used = 0;
    check(xa::get_result(&b, &kId1, 8, buf, &used) == 0 && used == 4 && buf[0] == 9, "again: and gives its result");
    size_t early = 0;
    for (int i = 0; i < 2000; ++i) {
        Block w{};
        w.queue = static_cast<xa::Queue*>(q);
        if (xa::pending(&w, &kId1, [] { return xa::Outcome{0, {}}; }) < 0) continue;
        early += xa::get_status(&w, true) == kPending;
    }
    check(early == 0, "again: a wait ends with the call over (" + std::to_string(early) + " still pending)");
    reinterpret_cast<Close>(method(o, 0x88 / 8))(o, q);
}

// A provider whose clean-up must not run under its own work: it counts who is
// inside it when the clean-up comes.
struct Overlap {
    std::atomic<int> inside{0}, cleaned{0}, under{0};
    HANDLE at_work = nullptr, go_on = nullptr;
    // Completes from inside its work; else its work waits for `go_on`.
    bool completes = false;
    int32_t seen = 0;
};
int32_t __stdcall overlap_prov(uint32_t op, const Data* data) {
    auto* s = static_cast<Overlap*>(data->context);
    if (op == xa::kCleanup) {
        if (s->inside.load() != 0) ++s->under;
        ++s->cleaned;
        return 0;
    }
    ++s->inside;
    int32_t hr = 0;
    if (op == xa::kBegin) hr = xa::schedule(data->block, 0);
    if (op == xa::kDoWork) {
        hr = xa::kPending;
        if (s->completes) {
            xa::complete(data->block, 0, 0);
            s->seen = xa::get_status(data->block, true);
            // The block is the title's again: nothing may look at it.
            std::memset(static_cast<void*>(data->block), 0xDD, sizeof *data->block);
        } else {
            SetEvent(s->at_work);
            WaitForSingleObject(s->go_on, 10'000);
        }
    }
    --s->inside;
    return hr;
}

std::atomic<int> g_overlap_routines{0};
void __stdcall overlap_done(Block*) { ++g_overlap_routines; }

void overlap() {
    void* o = object("073b7dcb-1fcf-4030-94be-e3c9eb623428", "073b7dcb-1fcf-4030-94be-e3c9eb623428");
    if (!o) return;
    using Create = int32_t(WINAPI*)(void*, uint32_t, uint32_t, void**);
    using Close = void(WINAPI*)(void*, void*);
    const auto create = [&] {
        void* q = nullptr;
        reinterpret_cast<Create>(method(o, 0x60 / 8))(o, 1, 1, &q);
        return q;
    };
    const auto close = [&](void* q) { reinterpret_cast<Close>(method(o, 0x88 / 8))(o, q); };
    const auto wait_for = [](auto&& done) {
        // Nearly always there at once: a sleep is a whole tick of Windows.
        for (int i = 0; i < 100'000 && !done(); ++i) SwitchToThread();
        for (int i = 0; i < 1'000 && !done(); ++i) Sleep(10);
        return done();
    };
    // Over from inside its own work, the block filled and the queue closed at
    // once: one clean-up, after the work, and every routine called once.
    int wrong = 0;
    constexpr int kCalls = 3000;
    for (int i = 0; i < kCalls; ++i) {
        void* q = create();
        if (!q) return check(false, "overlap: a thread-pool queue");
        auto s = std::make_unique<Overlap>();
        s->completes = true;
        auto b = std::make_unique<Block>();
        b->queue = static_cast<xa::Queue*>(q);
        b->callback = overlap_done;
        if (xa::begin(b.get(), s.get(), &kId1, nullptr, overlap_prov) != 0) ++wrong;
        close(q);
        if (!wait_for([&] { return s->cleaned.load() != 0; }) || s->cleaned != 1 || s->under != 0 || s->seen != 0) ++wrong;
    }
    check(wrong == 0, "overlap: over from inside its work (" + std::to_string(wrong) + " of " + std::to_string(kCalls) + " wrong)");
    check(wait_for([&] { return g_overlap_routines.load() == kCalls; }) && g_overlap_routines == kCalls,
          "overlap: each routine once (" + std::to_string(g_overlap_routines.load()) + ")");
    // Canceled while its work runs on another thread.
    void* q = create();
    if (!q) return check(false, "overlap: a thread-pool queue");
    Overlap s;
    s.at_work = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    s.go_on = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    Block b{};
    b.queue = static_cast<xa::Queue*>(q);
    check(xa::begin(&b, &s, &kId1, nullptr, overlap_prov) == 0, "overlap: begun");
    check(WaitForSingleObject(s.at_work, 10'000) == WAIT_OBJECT_0, "overlap: at work");
    xa::cancel(&b);
    check(xa::get_status(&b, true) == xa::kAbort, "overlap: canceled at once");
    check(s.cleaned == 0, "overlap: no clean-up under the work");
    SetEvent(s.go_on);
    check(wait_for([&] { return s.cleaned.load() == 1; }) && s.under == 0, "overlap: cleaned up once, after the work");
    CloseHandle(s.at_work);
    CloseHandle(s.go_on);
    close(q);
}

}  // namespace rt

// The package's drive cannot be changed: opens that write, deletes, moves and
// new folders are refused with the console's error, reads and what is there
// already answer as before, and other drives are written as ever.
void run_package_kept() {
    wchar_t temp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, temp);
    const std::filesystem::path root = std::filesystem::path(temp) / L"vicious-package-test";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root / L"package" / L"there", ec);
    std::filesystem::create_directories(root / L"temp", ec);
    { std::ofstream(root / L"package" / L"a.txt") << "kept"; }
    const std::wstring package = (root / L"package").wstring(), other = (root / L"temp").wstring();
    vicious_hle_files_mount_at(uint16_t(L'G'), reinterpret_cast<const uint16_t*>(package.data()), package.size());
    vicious_hle_files_mount_at(uint16_t(L'T'), reinterpret_cast<const uint16_t*>(other.data()), other.size());
    using CreateFn = HANDLE(WINAPI*)(const wchar_t*, DWORD, DWORD, void*, DWORD, DWORD, HANDLE);
    using PathFn = BOOL(WINAPI*)(const wchar_t*);
    using FolderFn = BOOL(WINAPI*)(const wchar_t*, void*);
    using MoveFn = BOOL(WINAPI*)(const wchar_t*, const wchar_t*, DWORD);
    using OpenFn = void*(__cdecl*)(const char*, const char*);
    using RemoveFn = int(__cdecl*)(const char*);
    const auto create = reinterpret_cast<CreateFn>(lookup("kernel32.dll", "CreateFileW"));
    const auto remove_file = reinterpret_cast<PathFn>(lookup("kernel32.dll", "DeleteFileW"));
    const auto folder = reinterpret_cast<FolderFn>(lookup("kernel32.dll", "CreateDirectoryW"));
    const auto move = reinterpret_cast<MoveFn>(lookup("kernel32.dll", "MoveFileExW"));
    const auto open = reinterpret_cast<OpenFn>(lookup("ucrtbase.dll", "fopen"));
    const auto remove_c = reinterpret_cast<RemoveFn>(lookup("ucrtbase.dll", "remove"));
    if (!create || !remove_file || !folder || !move || !open || !remove_c) return check(false, "package: the calls are ours");
    const auto opens = [&](const wchar_t* path, DWORD access, DWORD disposition) {
        SetLastError(0);
        const HANDLE f = create(path, access, FILE_SHARE_READ, nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return GetLastError();
        CloseHandle(f);
        return DWORD(0);
    };
    check(opens(L"G:\\a.txt", GENERIC_READ, OPEN_EXISTING) == 0, "package: read");
    {
        const HANDLE held = CreateFileW((root / L"package" / L"a.txt").c_str(), GENERIC_READ | GENERIC_WRITE,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        check(held != INVALID_HANDLE_VALUE && opens(L"G:\\a.txt", GENERIC_READ, OPEN_EXISTING) == 0,
              "package: read while another program has it open to write");
        CloseHandle(held);
    }
    check(opens(L"g:/a.txt", GENERIC_READ | GENERIC_WRITE, OPEN_EXISTING) == ERROR_ACCESS_DENIED, "package: not opened to write");
    check(opens(L"\\\\?\\G:\\b.txt", GENERIC_READ, CREATE_ALWAYS) == ERROR_ACCESS_DENIED, "package: nothing made");
    check(!remove_file(L"G:\\a.txt") && GetLastError() == ERROR_ACCESS_DENIED, "package: not deleted");
    check(!move(L"G:\\a.txt", L"T:\\a.txt", 0) && GetLastError() == ERROR_ACCESS_DENIED, "package: not moved");
    check(!folder(L"G:\\new", nullptr) && GetLastError() == ERROR_ACCESS_DENIED, "package: no new folder");
    check(!folder(L"G:\\there", nullptr) && GetLastError() == ERROR_ALREADY_EXISTS, "package: a folder that is there");
    check(open("G:\\a.txt", "r+b") == nullptr && open("G:\\c.txt", "w") == nullptr && remove_c("G:\\a.txt") == -1,
          "package: nor by the C runtime");
    check(opens(L"T:\\d.txt", GENERIC_WRITE, CREATE_ALWAYS) == 0 && remove_file(L"T:\\d.txt"), "package: other drives are written");
    std::string text;
    { std::ifstream(root / L"package" / L"a.txt") >> text; }
    check(text == "kept" && !std::filesystem::exists(root / L"package" / L"b.txt") &&
              !std::filesystem::exists(root / L"package" / L"c.txt") && !std::filesystem::exists(root / L"package" / L"new"),
          "package: as it was");
    std::filesystem::remove_all(root, ec);
}

// The title's VirtualFree: its own ranges go as ever; one that holds memory
// of our allocator is refused and stays.
void run_title_frees() {
    using FreeFn = BOOL(WINAPI*)(void*, size_t, DWORD);
    const auto give = reinterpret_cast<FreeFn>(lookup("api-ms-win-core-memory-l1-1-0.dll", "VirtualFree"));
    if (!give) return check(false, "frees: the call is ours");
    static uintptr_t ours_from, ours_to;
    vicious_hle_xmem_own_memory([](uintptr_t at) -> int32_t { return at >= ours_from && at < ours_to; });
    constexpr size_t kSize = 4u << 20;
    auto* title = static_cast<uint8_t*>(VirtualAlloc(nullptr, kSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    auto* own = static_cast<uint8_t*>(VirtualAlloc(nullptr, kSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!title || !own) return check(false, "frees: memory");
    ours_from = uintptr_t(own);
    ours_to = ours_from + kSize;
    own[0] = own[kSize - 1] = 7;
    SetLastError(0);
    check(!give(own, 0, MEM_RELEASE) && GetLastError() == ERROR_INVALID_ADDRESS, "frees: ours not released");
    check(!give(own + (1u << 20), 1u << 20, MEM_DECOMMIT) && GetLastError() == ERROR_INVALID_ADDRESS, "frees: nor decommitted");
    check(own[0] == 7 && own[kSize - 1] == 7, "frees: ours as it was");
    check(give(title + (1u << 20), 1u << 20, MEM_DECOMMIT) && give(title, 0, MEM_RELEASE), "frees: the title's go");
    check(!give(title, 0, MEM_RELEASE), "frees: and only once");
    vicious_hle_xmem_own_memory(nullptr);
    VirtualFree(own, 0, MEM_RELEASE);
}

// The address room kept aside at the start, given up for a block that finds no
// place and asked for again. The block here is larger than all of the title's
// addresses together, so none of them has to be taken first: with nearly all
// of them taken, a run of this test never came back from Windows.
void run_room() {
    const auto state = [](const void* at) {
        MEMORY_BASIC_INFORMATION is{};
        return VirtualQuery(at, &is, sizeof is) ? is.State : DWORD(0);
    };
    const auto ask = [](size_t size) { return vicious_hle_xmem_virtual_alloc(nullptr, size, 0x20402000, 0, 0x04); };
    void* const room = vicious::hle::xmem_keep_room();
    check(room && state(room) == MEM_RESERVE, "room: kept aside");
    check(!ask(size_t(1) << 40), "room: a block that fits nowhere");
    check(room && state(room) == MEM_FREE, "room: given up for it");
    void* const block = ask(size_t(6656) << 20);
    check(block != nullptr, "room: the title's block");
    if (block) VirtualFree(block, 0, MEM_RELEASE);
}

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
    rt::again();
    rt::overlap();
}

// dstorage.txt (4.5): CRC-32s and zlib inflates against the recorded ones;
// the store's keys, its identity, a recorded store (read here,
// then one entry written and read back); one queue scenario through the
// factory's objects, its status entries and destinations.
namespace dst {

namespace ds = vicious::hle::dstorage;

// The CRC-32 of a whole span against the same bytes a few at a time (the
// folded way against the table's), at every length around its steps.
void run_crc() {
    std::vector<uint8_t> bytes(70'000);
    uint32_t x = 0x12345678;
    for (auto& b : bytes) b = uint8_t((x = x * 1664525 + 1013904223) >> 24);
    size_t wrong = 0;
    const auto one = [&](size_t from, size_t len) {
        uint32_t pieces = 0;
        for (size_t at = 0; at < len;) {
            const size_t n = std::min<size_t>(len - at, 7);
            pieces = vicious::hle::zlib::crc32(pieces, bytes.data() + from + at, n);
            at += n;
        }
        if (vicious::hle::zlib::crc32(0, bytes.data() + from, len) != pieces) wrong++;
    };
    for (size_t len = 0; len < 400; len++) one(len % 17, len);
    for (size_t len : {4096u, 4111u, 65535u, 65536u, 69000u}) one(3, len);
    check(wrong == 0, "crc32: whole spans as in pieces (" + std::to_string(wrong) + " differ)");
}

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
    const auto path = std::filesystem::temp_directory_path() /
                      ("vicious-dstorage-fixture-" + std::to_string(GetCurrentProcessId()) + ".bin");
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
    // Submitted one after the other into the same bytes, a long read and a
    // short one: the later one's bytes stay.
    std::vector<uint8_t> twice(3u << 20);
    std::vector<uint8_t> later(100);
    size_t older_last = 0;
    // A second file whose every handle is closed under it, as when its drive
    // goes away: its next read opens it again and has the right bytes.
    {
        auto lost = path;
        lost += ".lost";
        std::filesystem::copy_file(path, lost, std::filesystem::copy_options::overwrite_existing);
        // (Each number closed is taken by an event at once: a file another
        // thread opens would get it, and be read in the place of this one.)
        const auto close_all = [&](bool taken) {
            int n = 0;
            for (uintptr_t v = 4; v < 0x20000; v += 4) {
                wchar_t name[1024];
                if (GetFileType(HANDLE(v)) != FILE_TYPE_DISK) continue;
                const DWORD len = GetFinalPathNameByHandleW(HANDLE(v), name, 1024, 0);
                if (len == 0 || len >= 1024 || !std::wstring_view(name, len).ends_with(lost.filename().native())) continue;
                if (!CloseHandle(HANDLE(v))) continue;
                ++n;
                std::vector<HANDLE> beside;
                while (taken && beside.size() < 256) {
                    const HANDLE e = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                    if (e == HANDLE(v) || !e) break;
                    beside.push_back(e);
                }
                for (const HANDLE e : beside) CloseHandle(e);
            }
            return n;
        };
        void *other = nullptr, *seen = nullptr;
        check(reinterpret_cast<OpenFile>(slot(f, 4))(f, lost.c_str(), nullptr, &other) == 0 && other, "lost file: open");
        check(reinterpret_cast<CreateArray>(slot(f, 5))(f, 2, "lost file", nullptr, &seen) == 0, "lost file: status array");
        std::vector<uint8_t> bytes(300'000);
        for (uint32_t k = 0; k < 2 && other && seen; ++k) {
            if (k == 1) check(close_all(true) > 0, "lost file: its handles closed under it");
            ds::Request one = req(0, bytes, 5000 + k * 7, bytes.size());
            one.source = other;
            enqueue(q, &one);
            status(q, seen, k);
            submit(q);
            const auto done = reinterpret_cast<IsComplete>(slot(seen, 3));
            for (int i = 0; i < 12000 && !done(seen, k); ++i) Sleep(1);
            check(done(seen, k) && reinterpret_cast<Result>(slot(seen, 4))(seen, k) == 0, "lost file: read " + std::to_string(k));
            check(std::memcmp(bytes.data(), data.data() + 5000 + k * 7, bytes.size()) == 0, "lost file: the right bytes " + std::to_string(k));
        }
        // (The file's object is left be: it would close the closed handles once more.)
        close_all(false);
        std::error_code none;
        std::filesystem::remove(lost, none);
    }
    submit(q);
    for (int i = 0; i < 20000 && !is_complete(arr, 0); ++i) Sleep(1);
    for (int k = 0; k < 40; ++k) {
        ds::Request two = req(0, twice, 0, twice.size());
        enqueue(q, &two);
        submit(q);
        two = req(0, later, size_t(3u << 20) + size_t(k) * 1000, later.size());
        two.destination = twice.data() + k;
        enqueue(q, &two);
        status(q, arr, 1);
        submit(q);
        for (int i = 0; i < 20000 && !is_complete(arr, 1); ++i) Sleep(1);
        older_last += std::memcmp(twice.data() + k, data.data() + (3u << 20) + size_t(k) * 1000, later.size()) != 0;
    }
    check(older_last == 0, "file queue: the later of two reads into the same bytes stays (" + std::to_string(older_last) + " did not)");
    std::vector<uint8_t> past(100);
    ds::Request r = req(0, past, data.size() - 10, past.size());
    enqueue(q, &r);
    status(q, arr, 1);
    // The title lets the file go while its reads still wait: they hold it.
    reinterpret_cast<Release>(slot(file, 2))(file);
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
    // The last read lets the file go: then it can be removed.
    std::error_code ec;
    bool gone = false;
    for (int i = 0; i < 200 && !gone; ++i) {
        gone = std::filesystem::remove(path, ec);
        if (!gone) Sleep(10);
    }
    check(gone, "file queue: the file is closed with its last read");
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
    dst::run_crc();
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
        vicious::hle::audio::opus_settled(handle);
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
    // The commands carried out by the decoder's own thread, with the answers
    // as they were recorded.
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
    const auto commands = [&](std::vector<std::string>& lines) {
    {
        ApuConnectOut o{};
        const int32_t hr = connect_f(&base, &o, &a.handle);
        lines.push_back("apuconnect ok " + hx(hr) + fmt(" mem=%d event=%d", int(o.memory != nullptr), int(o.event != nullptr)));
    }
    a.seq = 0;
    a.outs.assign(4, std::vector<float>(960 * 2, 0.0f));
    a.out = &lines;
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
        lines.push_back("apudisconnect " + d1 + " " + hx(disconnect_f(nullptr)));
    }
    };
    commands(got);
    {
        // Handed in and let go of at once: the disconnect waits for the
        // command at hand and nothing is written after it.
        for (int i = 0; i < 20; ++i) {
            std::vector<std::string> unread;
            ApuConnectOut o{};
            connect_f(&base, &o, &a.handle);
            a.out = &unread;
            a.activate(0, 2);
            a.process(0, 0, 0, 960, 0, 960 * 8);
            a.process(0, 1, 0, 960, 1, 960 * 8);
            check(disconnect_f(a.handle) == 0, "audio: a disconnect with commands on their way");
            a.outs.assign(4, std::vector<float>(960 * 2, 0.0f));
            Sleep(0);
            check(std::all_of(a.outs[1].begin(), a.outs[1].end(), [](float v) { return v == 0.0f; }),
                  "audio: nothing written after the disconnect");
        }
    }

    // ---- XDsp ----
    // (recorded at twice the convolution)
    SetEnvironmentVariableW(L"VICIOUS_REVERB_LEVEL", L"2");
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

    // The convolution's own level: a response that is one single 1 (a block
    // late, as the title's are) gives the input back, at level 1 as it is and
    // at 2 twice, and one of it 100 samples later gives it 100 samples later.
    {
        using vicious::hle::audio::Convolver;
        constexpr size_t kB = Convolver::kBlock, kFloats = 2 * kB;
        const auto response = [&](size_t at) {
            std::vector<float> one(kFloats);
            for (size_t b = 0; b < kB; ++b) {
                const double angle = -2.0 * 3.14159265358979323846 * double(b) * double(kB + at) / double(kFloats);
                one[2 * b] = float(std::cos(angle));
                one[2 * b + 1] = float(std::sin(angle));
            }
            one[1] = 0.0f;
            return one;
        };
        const float whole[2] = {1.0f, 1.0f};
        for (const float level : {1.0f, 2.0f}) {
            for (const size_t late : {size_t(0), size_t(100)}) {
                const std::vector<float> taken = response(late);
                const auto reverb = Convolver::make(taken.data(), taken.size(), level);
                check(reverb != nullptr, "reverb: a response taken");
                if (!reverb) continue;
                // (the bin at half the rate is not in the layout: a slow wave
                // has nothing there)
                std::vector<float> sound(2 * kB), heard(2 * kB);
                for (size_t i = 0; i < sound.size(); ++i) sound[i] = float(std::sin(double(i) * 0.05)) * 0.5f;
                reverb->process(sound.data(), whole, heard.data());
                reverb->process(sound.data() + kB, whole, heard.data() + kB);
                float worst = 0;
                for (size_t i = late; i < heard.size(); ++i) worst = std::max(worst, std::fabs(heard[i] - level * sound[i - late]));
                check(worst < 2e-3f, fmt("reverb: a single 1, level %g, %zu late: off by %g", double(level), late, double(worst)));
            }
        }
    }

    // A read Windows refuses for lack of resources: smaller at once for 1450
    // down to 64 KiB, then waits of 5, 10, 15 ms, 20 in all; no other error.
    {
        // The pad's track against a device that takes 10 ms at a time, the
        // title's steps of 256 frames now and then 4 ms late: no silence
        // between two parts of a sound, and no long silence before it.
        using vicious::hle::input::track::Pace;
        Pace pace(480);
        uint32_t queued = 0, waiting = 0, first_out = 0, dry = 0, left_out = 0;
        double step_at = 100.0;
        uint32_t steps = 0;
        for (uint32_t ms = 0; ms < 4000; ++ms) {
            while (steps < 600 && double(ms) >= step_at + (steps % 7 == 3 ? 4.0 : 0.0)) waiting += 256, ++steps, step_at += 256.0 / 48.0;
            if (ms % 10 == 0) {
                if (queued < 480 && first_out != 0 && steps < 600) ++dry;
                queued -= std::min(queued, 480u);
            }
            if (ms % 3 != 0) continue;
            const Pace::Next now = pace.next(queued, waiting, false, ms);
            left_out += now.skip;
            waiting -= now.skip + now.track;
            if (now.track != 0 && first_out == 0) first_out = ms;
            queued += now.track + now.silence;
        }
        check(pace.sounds() == 1 && pace.holes() == 0 && dry == 0 && left_out == 0, "the pad's track: a sound without a hole");
        check(first_out >= 100 && first_out <= 120, "the pad's track: a sound begins within 20 ms");
        check(queued == 0 && waiting == 0, "the pad's track: nothing is written once the sound is over");
        // The motors' hum alone: the device never runs dry, and stops with it.
        Pace hum(480);
        queued = dry = 0;
        for (uint32_t ms = 0; ms < 1000; ++ms) {
            if (ms % 10 == 0) {
                if (ms > 20 && ms < 500 && queued < 480) ++dry;
                queued -= std::min(queued, 480u);
            }
            if (ms % 3 == 0) {
                const Pace::Next now = hum.next(queued, 0, ms < 500, ms);
                queued += now.silence;
            }
        }
        check(dry == 0 && queued == 0 && hum.holes() == 0, "the pad's track: the hum alone");
        // Far too much waiting: once back to the beginning's.
        Pace late(480);
        const Pace::Next caught = late.next(600, 4000, false, 1);
        check(caught.skip == 4600 - Pace::START && caught.track == Pace::START - 600, "the pad's track: too late is caught up once");
        // The tones the pad cannot play: every 16th sample is what its
        // actuators follow. 200 Hz goes through whole, 1.6 to 4.5 kHz leave
        // under a hundredth, and no number is silence.
        using vicious::hle::input::track::Low;
        const auto left_of = [](double hz, float loud, float gain) {
            Low low;
            double sum = 0.0;
            uint32_t n = 0;
            for (uint32_t i = 0; i < 24000; ++i) {
                const float v = vicious::hle::input::track::for_pad(low, loud * float(std::sin(6.283185307179586 * hz * i / 48000.0)), gain);
                if (i >= 1000 && i % 16 == 0) sum += double(v) * v, ++n;
            }
            return std::sqrt(2.0 * sum / n);
        };
        check(std::fabs(left_of(200.0, 0.25f, 1.0f) - 0.25) < 0.002, "the pad's track: 200 Hz goes through");
        for (double hz = 1600.0; hz <= 4500.0; hz += 100.0)
            check(left_of(hz, 0.25f, 1.0f) < 0.0025, fmt("the pad's track: %g Hz is taken out", hz));
        Low empty;
        check(vicious::hle::input::track::for_pad(empty, std::numeric_limits<float>::quiet_NaN(), 2.0f) == 0.0f, "the pad's track: no number is silence");
        // Without a cable: a report every 32/3 ms, two of the title's steps in
        // each, no silence inside the sound and one silent report at its end.
        using vicious::hle::input::track::Steps;
        Steps reports;
        waiting = left_out = steps = 0;
        step_at = 100.0;
        uint32_t sent = 0, last_ones = 0;
        double due = 0.0;
        for (uint32_t ms = 0; ms < 4000; ++ms) {
            while (steps < 600 && double(ms) >= step_at + (steps % 7 == 3 ? 4.0 : 0.0)) waiting += 256, ++steps, step_at += 256.0 / 48.0;
            if (reports.running() ? double(ms) < due : ms % 3 != 0) continue;
            const bool resting = !reports.running();
            const Steps::Next now = reports.next(waiting, false, ms);
            if (!now.send) continue;
            due = (resting ? double(ms) : due) + 32.0 / 3.0;
            left_out += now.skip;
            waiting -= now.skip + now.track;
            ++sent, last_ones += now.over;
        }
        check(reports.sounds() == 1 && reports.holes() == 0 && left_out == 0 && waiting == 0, "the pad's reports: a sound without a hole");
        check(last_ones == 1 && sent >= 300 && sent <= 306, "the pad's reports: they end with the sound");
        // A report's bytes: its numbers, its samples, its checksum.
        std::array<uint8_t, 64> samples{};
        for (size_t i = 0; i < samples.size(); ++i) samples[i] = uint8_t(i + 1);
        const auto one = vicious::hle::input::track::report(0x1F, 0x2E, samples, &vicious::hle::zlib::crc32);
        std::array<uint8_t, 139> summed{0xA2};
        std::copy(one.begin(), one.begin() + 138, summed.begin() + 1);
        const uint32_t sum = vicious::hle::zlib::crc32(0, summed.data(), summed.size());
        check(one[0] == 0x32 && one[1] == 0xF0 && one[10] == 0x2E && one[13] == 1 && one[76] == 64 && one[77] == 0 &&
                  one[138] == uint8_t(sum) && one[141] == uint8_t(sum >> 24),
              "the pad's reports: the bytes of one");
    }
    {
        static uint32_t waits = 0, waited = 0;
        const auto pause = [](uint32_t ms) { ++waits, waited += ms; };
        vicious::hle::ReadAgain read(pause);
        uint32_t ask = read.size(size_t(1) << 20);
        check(ask == 1u << 20, "read again: asks for all of it first");
        for (const uint32_t next : {512u << 10, 256u << 10, 128u << 10, 64u << 10}) {
            check(read.after(1450, ask), "read again: 1450 is asked again");
            ask = read.size(size_t(1) << 20);
            check(ask == next, "read again: at half the size");
        }
        check(waits == 0, "read again: smaller without a wait");
        for (int i = 0; i < 20; ++i) check(read.after(1450, ask), "read again: after a wait");
        check(waits == 20 && waited == 1050, "read again: 20 waits, 1050 ms: " + std::to_string(waited));
        check(!read.after(1450, ask), "read again: then it is given up");
        check(read.size(1000) == 1000, "read again: never more than is left");
        for (const uint32_t e : {8u, 1453u, 1455u}) check(vicious::hle::ReadAgain(pause).after(e, 4096), "read again: short of memory");
        for (const uint32_t e : {5u, 21u, 23u, 38u, 1117u})
            check(!vicious::hle::ReadAgain(pause).after(e, 4096), "read again: any other error is the caller's");
        waits = waited = 0;
        vicious::hle::ReadAgain away(pause, true);
        for (uint32_t i = 0; i < 6; ++i) {
            check(away.after(21, 4096), "read again: a drive that is gone is waited for");
            check(away.reopen() == (i >= 2), "read again: its file opened again from the third time on");
        }
        check(waits == 6 && waited == 10020, "read again: 6 waits, 10020 ms: " + std::to_string(waited));
        check(!away.after(21, 4096), "read again: then the drive is given up");
        waits = waited = 0;
        vicious::hle::ReadAgain hiccup(pause, true);
        for (int i = 0; i < 4; ++i) check(hiccup.after(1117, 4096) && !hiccup.reopen(), "read again: a drive's error, the same file");
        check(!hiccup.after(1117, 4096) && waited == 2020, "read again: 2020 ms for it: " + std::to_string(waited));
        for (const uint32_t e : {5u, 38u, 87u})
            check(!vicious::hle::ReadAgain(pause, true).after(e, 4096), "read again: no error of a drive");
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
    {
        // A drive at 30 updates a second, the pushes asked for every 12 ms: the
        // strongest of each over a stretch of it.
        in::car::Feel feel;
        in::car::Motion m;
        int64_t now = 1'000'000;
        const auto drive = [&](int updates, float gas, float brake, auto&& moves) {
            in::car::Pushes most;
            for (int i = 0; i < updates; ++i) {
                moves(m);
                m.at = now;
                for (int t = 0; t < 3; ++t, now += 11'111) {
                    const in::car::Pushes p = feel.next(&m, gas, brake, now);
                    most.left = std::max(most.left, p.left), most.right = std::max(most.right, p.right);
                    most.middle = std::max(most.middle, p.middle), most.shake = std::max(most.shake, p.shake);
                }
            }
            return most;
        };
        in::car::Pushes p = drive(30, 0, 0, [](in::car::Motion&) {});
        check(p.left == 0.0f && p.right == 0.0f && p.shake == 0.0f, "car feel: a car that stands is still");
        const float standing = p.middle;
        p = drive(60, 1.0f, 0, [](in::car::Motion& x) { x.forward += 0.2f; });
        check(p.right > 0.2f && p.left == 0.0f && p.middle > standing, "car feel: a hard start pushes the gas alone");
        p = drive(60, 0.4f, 0, [](in::car::Motion&) {});
        p = drive(60, 0.4f, 0, [](in::car::Motion&) {});
        check(p.left == 0.0f && p.right == 0.0f, "car feel: an even drive is still");
        p = drive(20, 0, 0.3f, [](in::car::Motion& x) { x.forward -= 0.05f; });
        check(p.left > 0.1f && p.left < 0.2f && p.right == 0.0f, "car feel: a light brake hums");
        const float hum = p.left;
        p = drive(25, 0, 1.0f, [](in::car::Motion& x) { x.forward = std::max(0.0f, x.forward - 0.33f); });
        check(p.left > hum + 0.1f && p.right == 0.0f, "car feel: a hard stop pulses in the brake");
        m.forward = 25.0f;
        drive(60, 0, 0, [](in::car::Motion&) {});
        p = drive(1, 0, 0, [](in::car::Motion& x) { x.forward = 10.0f; });
        check(p.left > 0.3f && p.right > 0.3f, "car feel: a hit knocks in both");
        drive(60, 0, 0, [](in::car::Motion&) {});
        p = drive(20, 0, 0, [](in::car::Motion& x) { x.up -= 0.327f; });
        check(p.left == 0.0f && p.right == 0.0f, "car feel: nothing in the air");
        p = drive(1, 0, 0, [](in::car::Motion& x) { x.up = 0.0f; });
        check(p.left > 0.2f && p.right > 0.2f, "car feel: a landing knocks in both");
        p = feel.next(nullptr, 1.0f, 1.0f, now);
        check(p.left == 0.0f && p.right == 0.0f && p.middle == 0.0f, "car feel: nobody drives, nothing moves");
    }
    for (const auto& [text, want] : {std::pair("", "off"), std::pair("0", "off"), std::pair("1", "turn=0 gas=1 brake=2 part=50 force=60"),
                                     std::pair("swap", "turn=0 gas=2 brake=1 part=50 force=60"),
                                     std::pair("gas=2 brake=3 part=0.3 force=1 flip", "turn=0 gas=2 brake=3 part=30 force=100 flip"),
                                     std::pair("gas=40 part=x", "off")}) {
        const std::string got = in::wheel::parsed_for_test(text);
        check(got == want, std::string("wheel: words of ") + text + ": " + got);
    }
    const std::string taps = in::test_taps();
    check(taps.empty(), "input: short taps: " + taps);
    const std::string active = in::test_active_pad();
    check(active.empty(), "input: the pad last moved: " + active);
    const std::string wheel = in::bindings::test_at_the_wheel();
    check(wheel.empty(), "input: keyboard driving: " + wheel);
    const std::string title = in::bindings::test_title_keys();
    check(title.empty(), "input: the title's keyboard without the pad's keys: " + title);
    const std::string seats = in::bindings::test_by_seat();
    check(seats.empty(), "input: keys by vehicle: " + seats);
    const std::string sky = in::freecam::test();
    check(sky.empty(), "input: the free camera's wheel and the world's pace: " + sky);
}

}  // namespace

// ---- A stream over two sound contexts (VICIOUS_XMA_CARRY) ---------------------
//
// One stream of the game's audio archive, decoded frame by frame in one go,
// and through two XMA contexts as the title plays its packets: the frames cut
// into two inputs, the second context set up while the first plays, the first
// one's overlap buffer copied into the second one's when the first is used up,
// then the first stopped and the second enabled. The two must give the same
// samples; without the copy the second context starts cold, which must show in
// some stream.

struct SoundRun {
    using Alloc = int32_t(WINAPI*)(void**, uint32_t*, uint32_t, uint32_t, uint32_t);
    using Submit = int32_t(WINAPI*)(void*, uint32_t, uint64_t, uint32_t, const void*, uint32_t);
    volatile uint32_t* contexts = nullptr;
    void* acp = nullptr;
    Submit submit = nullptr;
    uint8_t* ring[2] = {};
    uint8_t* overlap[2] = {};

    volatile uint32_t* words(uint32_t index) const { return contexts + 16 * index; }

    void command(uint32_t kind, uint32_t a, uint32_t b = 0) const {
        const uint32_t data[2] = {a, b};
        submit(acp, kind, 0, 0, data, 0);
    }

    // Sets context `index` up over `packets` of input from bit `at`.
    void set(uint32_t index, uint32_t input, uint32_t packets, uint32_t at, uint32_t rate_code, bool stereo,
             uint32_t ring_at, uint32_t overlap_at) const {
        volatile uint32_t* w = words(index);
        for (int i = 0; i < 16; ++i) w[i] = 0;
        std::memset(overlap[index], 0, 512);
        w[0] = packets | 1u << 20 | 23u << 22;
        w[1] = rate_code << 27 | uint32_t(stereo) << 29 | 1u << 31;
        w[2] = at;
        w[5] = input;
        w[7] = ring_at;
        w[8] = overlap_at;
    }

    // Takes `samples` 16-bit samples from an enabled context's ring, one to
    // all of its blocks at a time.
    bool take(uint32_t index, size_t samples, std::vector<int16_t>& out) const {
        volatile uint32_t* w = words(index);
        const size_t end = out.size() + samples;
        for (int idle = 0; out.size() < end && idle < 2000;) {
            const uint32_t read = w[9] & 31, write = w[0] >> 27;
            const bool full = (w[1] >> 31) == 0;
            const uint32_t have = full ? 23 : (write + 23 - read) % 23;
            if (have == 0) {
                Sleep(1);
                ++idle;
                continue;
            }
            idle = 0;
            const uint32_t blocks = 1 + uint32_t(out.size() / 128 * 7) % have;
            for (uint32_t b = 0; b < blocks; ++b) {
                const auto* block = reinterpret_cast<const int16_t*>(ring[index] + 256 * ((read + b) % 23));
                out.insert(out.end(), block, block + std::min<size_t>(128, end - out.size()));
            }
            command(18, index, blocks);
        }
        return out.size() == end;
    }
};

struct SoundFrame {
    std::vector<uint8_t> bytes;
    size_t bits;
};

// Frames laid one after the other into whole packets of one stream.
std::vector<uint8_t> sound_packets(const SoundFrame* frames, size_t count) {
    constexpr size_t kBits = 2048 * 8;
    std::vector<uint8_t> out;
    std::vector<std::pair<uint32_t, uint32_t>> heads;  // frames begun, where the first one does
    size_t at = 0;
    const auto room = [&] {
        if (at != out.size() * 8) return;
        out.resize(out.size() + 2048);
        heads.emplace_back(0, 0x7fff);
        at += 32;
    };
    for (size_t f = 0; f < count; ++f) {
        room();
        auto& head = heads.back();
        if (head.first++ == 0) head.second = uint32_t(at % kBits - 32);
        for (size_t i = 0; i < frames[f].bits; ++i) {
            room();
            out[at / 8] |= uint8_t(((frames[f].bytes[i / 8] >> (7 - i % 8)) & 1) << (7 - at % 8));
            ++at;
        }
    }
    for (size_t p = 0; p < heads.size(); ++p) {
        const uint32_t h = heads[p].first << 26 | heads[p].second << 11;
        for (int i = 0; i < 4; ++i) out[p * 2048 + i] = uint8_t(h >> (24 - 8 * i));
    }
    return out;
}

int run_sound(const char* fixture, const char* game_dir_file) {
    std::ifstream in(fixture), gd(game_dir_file);
    std::string game;
    if (!in || !gd || !std::getline(gd, game)) {
        std::printf("no fixture %s or game folder: skipped\n", fixture);
        return 77;
    }
    while (!game.empty() && (game.back() == '\r' || game.back() == ' ')) game.pop_back();
    char expanded[1024];
    const DWORD n = ExpandEnvironmentStringsA(game.c_str(), expanded, sizeof expanded);
    if (n > 0 && n <= sizeof expanded) game = expanded;

    SoundRun run;
    const auto alloc = reinterpret_cast<SoundRun::Alloc>(lookup("acphal.dll", "ApuAlloc"));
    const auto shape_f = reinterpret_cast<int32_t(WINAPI*)(void*)>(lookup("acphal.dll", "AcpHalAllocateShapeContexts"));
    const auto create = reinterpret_cast<int32_t(WINAPI*)(void**)>(lookup("acphal.dll", "AcpHalCreate"));
    check(alloc && shape_f && create, "sound: acphal exports found");
    if (!alloc || !shape_f || !create) return 1;
    uint8_t shape[96] = {};
    const uint32_t counts[6] = {0, 0, 0, 0, 2, 0};
    std::memcpy(shape, counts, sizeof counts);
    check(shape_f(shape) == 0 && create(&run.acp) == 0, "sound: contexts and the command queue");
    std::memcpy(const_cast<uint32_t**>(&run.contexts), shape + 24 + 4 * 8, 8);
    // The queue's third method takes a command.
    run.submit = reinterpret_cast<SoundRun::Submit>((*static_cast<void***>(run.acp))[2]);
    void *input = nullptr, *p = nullptr;
    uint32_t input_at = 0, ring_at[2] = {}, overlap_at[2] = {};
    alloc(&input, &input_at, 65536, 2048, 0);
    for (int i = 0; i < 2; ++i) {
        alloc(&p, &ring_at[i], 23 * 256, 64, 0);
        run.ring[i] = static_cast<uint8_t*>(p);
        alloc(&p, &overlap_at[i], 512, 128, 0);
        run.overlap[i] = static_cast<uint8_t*>(p);
    }

    int streams = 0, cold = 0, worst = 0;
    for (std::string line; std::getline(in, line);) {
        if (line.rfind("S ", 0) != 0) continue;
        std::istringstream s(line);
        std::string tag, offset;
        size_t channels = 0;
        uint32_t rate = 0;
        s >> tag >> offset >> channels >> rate;
        std::ifstream archive(game + "\\audio.rpf", std::ios::binary);
        archive.seekg(std::streamoff(std::stoull(offset, nullptr, 16)));
        std::vector<uint8_t> source(65536);
        if (!archive.read(reinterpret_cast<char*>(source.data()), std::streamsize(source.size()))) {
            std::printf("missing audio.rpf at %s: skipped\n", offset.c_str());
            return 77;
        }
        const uint8_t* data = source.data();
        const uint32_t rate_code = rate > 44100 ? 3 : rate > 32000 ? 2 : rate > 24000 ? 1 : 0;
        const uint32_t kRates[4] = {24000, 32000, 44100, 48000};

        // The whole stream, and its frames.
        std::vector<int16_t> whole;
        std::vector<SoundFrame> frames;
        vicious_xma_decoder_t* d = vicious_xma_decoder_new(channels, kRates[rate_code]);
        vicious_xma_packet_t packet{};
        size_t at = vicious_xma_packet(data, 65536, 0, &packet) ? 32 + packet.first_frame_bit : 32;
        bool good = true;
        for (int i = 0; i < 10; ++i) {
            vicious_xma_frame_t f{};
            vicious_formats_blob_t b{};
            if (!vicious_xma_read_frame(data, 65536, at, &f, &b)) break;
            frames.push_back({std::vector<uint8_t>(b.data, b.data + b.len), f.bits});
            const size_t from = whole.size();
            whole.resize(from + 512 * channels);
            good = good && vicious_xma_decode(d, b.data, b.len, f.bits, whole.data() + from) == 0;
            vicious_formats_free(b);
            if (!f.has_next) break;
            at = f.next;
        }
        vicious_xma_decoder_free(d);
        // Cut where the sound is loudest over the half frame after the cut.
        const size_t frame = 512 * channels, half = 256 * channels;
        size_t first = 0;
        int peak = 0;
        for (size_t i = 1; i < frames.size(); ++i)
            for (size_t k = 0; k < half; ++k)
                if (const int v = std::abs(int(whole[i * frame + k])); v > peak) peak = v, first = i;
        if (!good || peak < 32) continue;
        const auto one_in = sound_packets(frames.data(), first);
        const auto two_in = sound_packets(frames.data() + first, frames.size() - first);
        check(one_in.size() <= 32768 && two_in.size() <= 32768, "sound at " + offset + ": the inputs' size");
        if (one_in.size() > 32768 || two_in.size() > 32768) continue;
        std::memcpy(input, one_in.data(), one_in.size());
        std::memcpy(static_cast<uint8_t*>(input) + 32768, two_in.data(), two_in.size());
        for (const bool copied : {true, false}) {
            std::vector<int16_t> got;
            run.set(0, input_at, uint32_t(one_in.size() / 2048), 0, rate_code, channels == 2, ring_at[0],
                    overlap_at[0]);
            run.set(1, input_at + 32768, uint32_t(two_in.size() / 2048), 0, rate_code, channels == 2, ring_at[1],
                    overlap_at[1]);
            run.command(5, 0);
            const bool one = run.take(0, first * frame, got);
            if (copied) std::memcpy(run.overlap[1], run.overlap[0], 512);
            run.command(7, 0);
            run.command(5, 1);
            const bool two = run.take(1, (frames.size() - first) * frame, got);
            run.command(7, 1);
            const std::string what = "sound at " + offset + (copied ? " copied" : " not copied");
            check(one && two, what + ": the samples came");
            if (!one || !two) continue;
            const size_t join = first * frame;
            check(std::equal(got.begin(), got.begin() + join, whole.begin()), what + ": the first context's samples");
            int off = 0;
            for (size_t i = join; i < whole.size(); ++i) off = std::max(off, std::abs(int(got[i]) - int(whole[i])));
            if (copied) check(off == 0, what + ": the samples from the join on");
            else if (off > 0) ++cold, worst = std::max(worst, off);
        }
        ++streams;
    }
    check(streams > 0, "sound: a stream long enough for two contexts");
    check(cold > 0, "sound: a cold start differs at a join");
    std::printf("sound: %d streams over two contexts, %d failures; started cold %d of them differ, by %d at most\n",
                streams, failures, cold, worst);
    return failures ? 1 : 0;
}

// The rows of the layer's options start at what the list says (tests/defaults.txt, [rows]).
int run_defaults(const char* list) {
    std::ifstream in(list);
    size_t rows = 0;
    const vicious_game_settings_setting* const table = vicious_game_settings_table(&rows);
    bool here = false;
    int held = 0, wrong = 0;
    for (std::string line; std::getline(in, line);) {
        if (const size_t note = line.find_first_of(";#"); note != std::string::npos) line.resize(note);
        while (!line.empty() && std::isspace(uint8_t(line.back()))) line.pop_back();
        if (line.starts_with('[')) here = line == "[rows]";
        const size_t at = line.find(" = ");
        if (!here || at == std::string::npos) continue;
        const std::string key = line.substr(0, at), wanted = line.substr(at + 3);
        std::string now = "(no such row)";
        for (size_t i = 0; i < rows; i++) {
            if (std::string_view(table[i].key.ptr, table[i].key.len) != key) continue;
            const auto own = vicious::hle::options::own_default(table[i]);
            now = own ? std::string(vicious::hle::options::choice_text(table[i], *own)) : "(none)";
        }
        held++;
        if (now == wanted) continue;
        wrong++;
        std::printf("wrong default: %s is '%s', the list says '%s'\n", key.c_str(), now.c_str(), wanted.c_str());
    }
    std::printf("defaults: %d held, %d wrong\n", held, wrong);
    return held == 0 || wrong != 0 ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc < 2) return 77;
    if (argc >= 3 && std::strcmp(argv[1], "defaults") == 0) return run_defaults(argv[2]);
    if (argc >= 4 && std::strcmp(argv[1], "sound") == 0) return run_sound(argv[2], argv[3]);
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

    // Fog and water in the presets: never above the console's own up to Medium.
    {
        namespace opt = vicious::hle::options;
        auto place = [](const vicious_game_settings_setting& s, std::string_view text) -> std::optional<size_t> {
            for (size_t c = 0; c < s.choices.len; ++c)
                if (opt::choice_text(s, c) == text) return c;
            return std::nullopt;
        };
        size_t seen = 0;
        for (const vicious_game_settings_setting& s : vicious::game::settings::all()) {
            const std::string key(s.key.ptr, s.key.len);
            const bool single = key == "volumetrics_lighting_quality" || key == "water_lighting_quality" ||
                                key == "water_simulation_quality" || key == "water_surface_wave_sim_quality";
            if (!single) continue;
            seen++;
            for (const bool x : {false, true}) {
                std::optional<size_t> own;
                for (const auto& [k, v] : opt::known_console_values(x))
                    if (k == key) own = place(s, v);
                for (size_t p = 0; p < opt::kPresets; ++p) {
                    const std::string_view v = opt::preset_value(p, s, own);
                    const std::string what = "preset " + std::string(opt::PRESET_KEYS[p]) + (x ? " on X: " : " on S: ") + key + " is " + std::string(v);
                    const auto at = place(s, v);
                    if (p <= 2) check(own && at && *at <= *own, what);
                    if (p == 2) check(own && at && (*own == 0 ? *at == 0 : *at + 1 == *own), what);
                }
            }
        }
        check(seen == 4, "fog and water rows in the table");
    }

    // The settings file: a key taken out goes with its own comment lines, and
    // every other line stays; a file without the key is left as it is.
    {
        const std::string other = "; about the file\n\n[picture]\n\n; one\nhdr = on ; kept\n";
        const std::string rest = "\n; three\nfield_of_view = 90\n";
        auto file = vicious::hle::options::File::parse(other + "\n; two\n; lines\nmenu_font = calibri\n" + rest);
        file.drop("menu_font");
        check(file.text() == other + rest, "settings file: a key and its comment taken out: " + file.text());
        file.drop("menu_font");
        check(file.text() == other + rest, "settings file: no such key");
        auto bare = vicious::hle::options::File::parse("[picture]\nmenu_font = a\nhdr = on\nmenu_font = b\n");
        bare.drop("menu_font");
        check(bare.text() == "[picture]\nhdr = on\n", "settings file: each of its lines: " + bare.text());
    }

    // The ranks the title's threads get.
    {
        using vicious::hle::placement::rank_given;
        for (const int asked : {THREAD_PRIORITY_IDLE, THREAD_PRIORITY_LOWEST})
            check(rank_given(asked) == THREAD_PRIORITY_BELOW_NORMAL, "ranks: below normal for " + std::to_string(asked));
        for (const int asked : {THREAD_PRIORITY_BELOW_NORMAL, THREAD_PRIORITY_NORMAL, THREAD_PRIORITY_ABOVE_NORMAL,
                                THREAD_PRIORITY_HIGHEST, THREAD_PRIORITY_TIME_CRITICAL, THREAD_MODE_BACKGROUND_BEGIN,
                                THREAD_MODE_BACKGROUND_END})
            check(rank_given(asked) == asked, "ranks: as asked for " + std::to_string(asked));
    }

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
    {
        namespace vh = vicious::hle;
        const auto known = vh::or_known({}, L"Game_Scarlett_Master.exe");
        const auto other = vh::or_known({}, L"another.exe");
        vh::Title told;
        told.id = 5;
        check(known.id != 0 && !known.store_id.empty() && known.storage_bytes != 0 && other.id == 0 &&
                  vh::or_known(told, L"game_scarlett_master.exe").id == 5,
              "title: known by its file where the manifest is missing, and only then");
    }
    {
        // The achievements' page: its cursor over five of them, two side by side.
        namespace o = vicious::hle::options;
        const bool none = !o::achievements_known();
        o::achievements_from([] {
            std::vector<o::Achievement> five(5);
            five[3].earned = five[4].hidden = five[0].ours = true;
            return five;
        });
        o::Menu m;
        std::string went;
        for (const uint32_t act : {o::RIGHT, o::RIGHT, o::DOWN, o::DOWN, o::DOWN, o::LEFT, o::UP, o::LEFT, o::UP, o::UP}) {
            o::achievements_act(m, act);
            went += std::to_string(m.card);
        }
        o::achievements_act(m, o::PREV_PAGE);
        const size_t last = m.card_tab;
        o::achievements_act(m, o::DOWN);
        const size_t one = m.card;
        o::achievements_act(m, o::NEXT_PAGE);
        check(none && went == "1134442200" && last == 4 && one == 0 && m.card_tab == 0 && !o::achievements_tab(m, 5),
              "achievements: the page's cursor went " + went);
        o::achievements_from(nullptr);
    }
    run_title_frees();
    run_room();
    // Last: its drives stay in place.
    run_package_kept();
    {
        // In a batch DirectStorage starts the costliest reads first.
        namespace ds = vicious::hle::dstorage;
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
