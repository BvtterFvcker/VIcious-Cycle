// The sun-tan textures' counts and lines (skinstat.h; diagnostics builds).
#include "gpu/rt/skinstat.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

#include "gpu/common.h"
#include "gpu/mirror/shared.h"

namespace vicious::gpu::rt::skinstat {

namespace {

struct Seen {
    // Since the last line.
    uint64_t reads = 0;
    uint64_t writes = 0;
    // Since the texture was first seen.
    uint64_t all_reads = 0;
    uint64_t all_writes = 0;
    uint64_t unwritten_reads = 0;
    std::optional<uint64_t> first_read;
    std::optional<uint64_t> first_write;
    uint64_t last_read = 0;
    uint64_t last_write = 0;
};

std::mutex SEEN_LOCK;
// (never destroyed: the process's end lets nothing go)
std::unordered_map<size_t, Seen>& SEEN = *new std::unordered_map<size_t, Seen>();

// A stretch of frames with no read (or no write) after which the next one is
// logged as beginning again.
constexpr uint64_t GAP = 16;

// Whether `desc` is a sun-tan texture's: 256x256, one mip, a 10:10:10:2
// format (typeless, unorm or uint), unordered access allowed.
bool is(const D3D12_RESOURCE_DESC& desc) {
    return desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc.Width == 256 && desc.Height == 256 &&
           desc.MipLevels == 1 && int32_t(desc.Format) >= 23 && int32_t(desc.Format) <= 25 &&
           (int32_t(desc.Flags) & int32_t(D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)) != 0;
}

// A field of the log's that is there only with a value (`has`).
std::string field(std::string_view key, bool has, uint64_t v) {
    return has ? std::format(" {}={}", key, v) : std::string();
}

// A frame that may be none, as the lines show it (`Some(n)` or `None`).
std::string debug_frame(const std::optional<uint64_t>& v) {
    return v ? std::format("Some({})", *v) : std::string("None");
}

template <typename F>
void with(size_t resource, const D3D12_RESOURCE_DESC& desc, F&& f) {
    if (!is(desc)) return;
    const uint64_t frame = mirror::frame_current();
    std::lock_guard g(SEEN_LOCK);
    f(SEEN[resource], frame);
}

}  // namespace

void read(size_t resource, const D3D12_RESOURCE_DESC& desc) {
    with(resource, desc, [&](Seen& s, uint64_t frame) {
        if (!s.first_read || frame > s.last_read + GAP) {
            logf(Level::Debug, TARGET, "sun-tan texture: read begins texture={:#x} frame={}{} writes_so_far={}{}",
                 resource, frame, field("frames_since_last_read", s.first_read.has_value(), frame - s.last_read),
                 s.all_writes, field("last_write_frame", s.first_write.has_value(), s.last_write));
        }
        if (s.all_writes == 0) s.unwritten_reads += 1;
        if (!s.first_read) s.first_read = frame;
        s.last_read = frame;
        s.reads += 1;
        s.all_reads += 1;
    });
}

void written(size_t resource, const D3D12_RESOURCE_DESC& desc) {
    with(resource, desc, [&](Seen& s, uint64_t frame) {
        if (!s.first_write || frame > s.last_write + GAP) {
            logf(Level::Debug, TARGET,
                 "sun-tan texture: writes begin texture={:#x} frame={}{} reads_so_far={} reads_before_any_write={}",
                 resource, frame,
                 field("frames_since_last_write", s.first_write.has_value(), frame - s.last_write),
                 s.all_reads, s.unwritten_reads);
        }
        if (!s.first_write) s.first_write = frame;
        s.last_write = frame;
        s.writes += 1;
        s.all_writes += 1;
    });
}

void line(double frames) {
    std::lock_guard g(SEEN_LOCK);
    for (auto& [resource, s] : SEEN) {
        logf(Level::Debug, TARGET,
             "  sun-tan texture {:#x} per frame: read by {:.1f} draws, written by {:.2f} commands; since it was first "
             "seen {} reads and {} writes, {} reads before any write; first read at frame {}, first write at frame {}, "
             "last write at frame {}",
             resource, double(std::exchange(s.reads, 0)) / frames, double(std::exchange(s.writes, 0)) / frames,
             s.all_reads, s.all_writes, s.unwritten_reads, debug_frame(s.first_read), debug_frame(s.first_write),
             s.last_write);
    }
}

}  // namespace vicious::gpu::rt::skinstat

// ---- the C names (bridge/gpurt.h) ----

extern "C" {

void vicious_gpu_skinstat_read(size_t resource, const void* desc) {
    // The caller's description, read now.
    D3D12_RESOURCE_DESC d;
    std::memcpy(&d, desc, sizeof(d));
    vicious::gpu::rt::skinstat::read(resource, d);
}

void vicious_gpu_skinstat_written(size_t resource, const void* desc) {
    D3D12_RESOURCE_DESC d;
    std::memcpy(&d, desc, sizeof(d));
    vicious::gpu::rt::skinstat::written(resource, d);
}

void vicious_gpu_skinstat_line(double frames) { vicious::gpu::rt::skinstat::line(frames); }

}  // extern "C"

#endif
