// Views of a texture in another format (`vicious_gpu::formatviews`). The
// title packs light as R9G9B9E5 into R32_UINT textures with compute shaders
// and reads them through shader views it places at the textures' addresses
// in R9G9B9E5. Such a texture's host copy is made castable to the other
// format (`resource_host_texture`), and the placed view is made a view of
// it (`resource_cast_at`, `descriptor::host::placed_texture`): the
// view names the texture the shaders write, whose state the title's own
// barriers set. Without the host's answer the view has a texture of its
// own, copied into from the written one (`texture_alias`).
#include "gpu/resource/resource.h"

#include <algorithm>
#include <format>

namespace vicious::gpu::resource {

namespace {

// The pairs (format written, format read through a placed view): the title
// states one (R32_UINT written, R9G9B9E5 read). A pair is added only when a
// copy's first line ("read from that texture by a copy on the host") names
// it.
constexpr std::pair<uint32_t, uint32_t> CASTS[1] = {{42, 67}};

// Counts: since the start unless said (`FormatCount`; diagnostics builds).
#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uint64_t> count[FORMAT_COUNTS];
#endif

#ifdef VICIOUS_DIAGNOSTICS
// The programs of `FormatCount::Both` commands, the first 16, with their
// counts.
std::mutex both_lock;
std::vector<std::pair<std::string, uint64_t>> both;
// Same-family views given the texture's own format, by (texture format,
// view format), the first 16 pairs, with their counts.
std::mutex same_lock;
std::vector<std::pair<std::pair<uint32_t, uint32_t>, uint64_t>> same;
#endif

}  // namespace

// The host device to make castable textures with: if the host has
// `ID3D12Device10` and reports relaxed format casting. Asked once
// (`Host::format_casting`), and said.
ID3D12Device10* formatviews_casting() {
    void* device = nullptr;
    int32_t relaxed = 0, device10 = 0;
    if (vicious_gpu_formatviews_casting(&device, &relaxed, &device10) == 0) return nullptr;
    static std::once_flag said;
    std::call_once(said, [&] {
        logf(Level::Info, FORMATVIEWS_TARGET,
             "format views: a texture shaders write in a format the pair table casts is made castable to the format "
             "it is read in, and the views placed at its memory in that format are views of it (without the host's "
             "answer: copied into a texture of their own) relaxed_format_casting={} device10={}",
             relaxed != 0, device10 != 0);
    });
    return static_cast<ID3D12Device10*>(device);
}

// Whether the pair table casts textures written as `written` to `read`.
bool formatviews_pair(uint32_t written, uint32_t read) {
    return std::find(std::begin(CASTS), std::end(CASTS), std::pair{written, read}) != std::end(CASTS);
}

// The formats outside its family a host texture of `format` (the host's),
// with resource `flags` and `samples`, is made castable to: those the pair
// table pairs with its format, for a texture shaders write (unordered
// access) that is no depth texture and has one sample; and the title's own
// castable list `title` (`resource_create_committed3`), in the host's
// formats.
std::vector<uint32_t> formatviews_casts_for(uint32_t format, uint32_t flags, uint32_t samples, const uint32_t* title,
                                            size_t n) {
    constexpr uint32_t DEPTH = 0x2, UNORDERED = 0x4;
    std::vector<uint32_t> casts;
    if ((flags & UNORDERED) != 0 && (flags & DEPTH) == 0 && samples <= 1)
        for (auto [written, read] : CASTS)
            if (written == format) casts.push_back(read);
    for (size_t i = 0; i < n; i++) {
        uint32_t f = resource_pc_format(title[i]);
        if (f != 0 && f != format && std::find(casts.begin(), casts.end(), f) == casts.end()) casts.push_back(f);
    }
    return casts;
}

void formatviews_add([[maybe_unused]] FormatCount n, [[maybe_unused]] uint64_t by) {
#ifdef VICIOUS_DIAGNOSTICS
    count[size_t(n)].fetch_add(by, std::memory_order_relaxed);
#endif
}

void formatviews_sub([[maybe_unused]] FormatCount n, [[maybe_unused]] uint64_t by) {
#ifdef VICIOUS_DIAGNOSTICS
    count[size_t(n)].fetch_sub(by, std::memory_order_relaxed);
#endif
}

// A command (program `name`) writes a texture and reads it through a cast
// view (`FormatCount::Both`).
void formatviews_both_ways(std::string_view name) {
#ifdef VICIOUS_DIAGNOSTICS
    formatviews_add(FormatCount::Both, 1);
    std::lock_guard g(both_lock);
    auto e = std::find_if(both.begin(), both.end(), [&](const auto& e) { return e.first == name; });
    if (e != both.end())
        e->second += 1;
    else if (both.size() < 16)
        both.push_back({std::string(name), 1});
#else
    (void)name;
#endif
}

// A view of a texture of format `own` in `view`, another format of its
// family, was given the texture's format (`fits`).
void formatviews_same_family(uint32_t own, uint32_t view) {
#ifdef VICIOUS_DIAGNOSTICS
    std::lock_guard g(same_lock);
    auto e = std::find_if(same.begin(), same.end(), [&](const auto& e) { return e.first == std::pair{own, view}; });
    if (e != same.end())
        e->second += 1;
    else if (same.size() < 16)
        same.push_back({{own, view}, 1});
    else
        formatviews_add(FormatCount::SameFamilyOther, 1);
#else
    (void)own;
    (void)view;
#endif
}

// The diagnostics report's line.
void formatviews_report(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    uint64_t c[FORMAT_COUNTS];
    for (size_t i = 0; i < FORMAT_COUNTS; i++) c[i] = count[i].load(std::memory_order_relaxed);
    auto per_frame = [&](FormatCount n) {
        return double(count[size_t(n)].exchange(0, std::memory_order_relaxed)) / std::max(frames, 1.0);
    };
    double copies = per_frame(FormatCount::Copies);
    double both_ways = per_frame(FormatCount::Both);
    std::string programs, pairs;
    {
        std::lock_guard g(both_lock);
        for (const auto& [name, n] : both) {
            if (!programs.empty()) programs += ", ";
            programs += std::format("{} ({})", name, n);
        }
    }
    {
        std::lock_guard g(same_lock);
        for (const auto& [p, n] : same) {
            if (!pairs.empty()) pairs += ", ";
            pairs += std::format("{}->{} ({})", p.first, p.second, n);
        }
    }
    auto at = [&](FormatCount n) { return c[size_t(n)]; };
    logf(Level::Debug, FORMATVIEWS_TARGET,
         "  format views: castable host textures made {}, alive {} ({:.1f} MB), alive with a cast view {}; made not "
         "castable: no host answer {}, creation failed {}; cast views made {}; left to the copy: shape {}, not "
         "castable {}; per frame: alias copies {:.1f}, commands writing a texture and reading its cast view {:.1f} "
         "(since the start, by program: {}); views of another family refused {}; same-family views given the "
         "texture's format, by pair (texture->view): {}, other pairs {}; title castable lists {}",
         at(FormatCount::Made), at(FormatCount::Alive), double(at(FormatCount::AliveBytes)) / 1e6,
         at(FormatCount::AliveViewed), at(FormatCount::NoCap), at(FormatCount::Failed), at(FormatCount::Views),
         at(FormatCount::LeftShape), at(FormatCount::LeftNotCastable), copies, both_ways,
         programs.empty() ? std::string("none") : programs, at(FormatCount::OtherFamily),
         pairs.empty() ? std::string("none") : pairs, at(FormatCount::SameFamilyOther), at(FormatCount::TitleLists));
#else
    (void)frames;
#endif
}

}  // namespace vicious::gpu::resource

extern "C" void vicious_gpu_formatviews_add(size_t n, uint64_t by) {
    using namespace vicious::gpu::resource;
    if (n < FORMAT_COUNTS) formatviews_add(FormatCount(n), by);
}
