// The resource modules' plain rules (cpp\gpu\resource\): formats,
// families, sizes, upload footprints, placement, the host's description of
// a title texture, placed descriptions, the texts the logs carry, the
// format views' pair table, the counters read with no call, and the
// object, planes and texlevels modules. Only the rules library is linked
// (vicious_gpu_resource_rules); its calls into the host, the device and the
// heap tracker are stubbed (no host: every query of the host answers none).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "gpu/resource/resource.h"
#include "gpu/resource/mipdrop.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

using vicious::gpu::resource::ResourceDesc;

// A 2D texture's description (dimension 3), the layout field `layout`.
ResourceDesc texture2d(uint64_t width, uint32_t height, uint16_t mips, uint32_t format, uint32_t layout,
                       uint32_t flags = 0, uint32_t samples = 1) {
    return ResourceDesc{3, 0, width, height, 1, mips, format, samples, 0, layout, flags};
}

ResourceDesc buffer(uint64_t width) { return ResourceDesc{1, 0, width, 1, 1, 1, 0, 1, 0, 1, 0}; }

}  // namespace

void test_formats() {
    using namespace vicious::gpu::resource;
    auto element = [](uint32_t f, uint64_t e, uint64_t b) {
        auto got = resource_element(f);
        return got && got->first == e && got->second == b;
    };
    check(element(2, 16, 1) && element(6, 12, 1) && element(10, 8, 1) && element(28, 4, 1),
          "resource: 128-, 96-, 64- and 32-bit elements");
    check(element(67, 4, 1) && element(116, 4, 1) && element(189, 4, 1) && element(191, 4, 1),
          "resource: the shared exponent and the console's 32-bit colours");
    check(element(118, 3, 1) && element(120, 3, 1), "resource: the console's 16-bit depth with stencil: 3 bytes");
    check(element(56, 2, 1) && element(115, 2, 1) && element(61, 1, 1) && element(190, 1, 1),
          "resource: 16- and 8-bit elements");
    check(element(71, 8, 4) && element(80, 8, 4) && element(77, 16, 4) && element(98, 16, 4),
          "resource: block compression: 4 texels wide");
    check(!resource_element(0) && !resource_element(66) && !resource_element(100),
          "resource: unknown, 1-bit and video formats have no element");

    check(resource_family(28) == 27 && resource_family(29) == 27 && resource_family(40) == 39,
          "resource: a format's family is its typeless first");
    check(resource_family(87) == 90 && resource_family(91) == 90 && resource_family(88) == 92,
          "resource: BGRA formats join their typeless family");
    check(resource_family(116) == 116 && resource_family(0) == 0, "resource: a format of no family is its own");

    check(resource_pc_format(118) == 45 && resource_pc_format(119) == 46 && resource_pc_format(120) == 47,
          "resource: the console's 16-bit depth with stencil: the 24-bit ones stand in");
    check(resource_pc_format(28) == 28, "resource: other formats are the host's as they are");
    check(resource_target_format(86) == 86 && resource_target_format(115) == 115 && resource_target_format(67) == 67,
          "resource: without a host no stand-in is taken");
    check(resource_target_format(28) == 28, "resource: a format the host renders to stays");
}

void test_sizes() {
    using namespace vicious::gpu::resource;
    check(resource_mip_count(texture2d(256, 64, 0, 28, 0)) == 9, "resource: a full chain from the widest side");
    ResourceDesc volume{4, 0, 4, 4, 1024, 0, 28, 1, 0, 0, 0};
    check(resource_mip_count(volume) == 11, "resource: a volume's chain counts its depth");
    check(resource_mip_count(texture2d(256, 64, 5, 28, 0)) == 5 && resource_mip_count(texture2d(1, 1, 0, 28, 0)) == 1,
          "resource: levels asked are kept; a texel has one");

    check(resource_footprint_bytes(PlacedFootprint{0, 28, 10, 4, 1, 256}) == 808u,
          "resource: every row pitched but the last");
    check(resource_footprint_bytes(PlacedFootprint{0, 71, 16, 16, 1, 256}) == 800u,
          "resource: block rows of block compression");
    check(resource_footprint_bytes(PlacedFootprint{0, 28, 10, 4, 2, 256}) == 1832u, "resource: depth slices too");
    check(resource_footprint_bytes(PlacedFootprint{0, 28, 10, 0, 1, 256}) == 40u, "resource: no rows: the last only");
    check(!resource_footprint_bytes(PlacedFootprint{0, 0, 10, 4, 1, 256}), "resource: an unknown format has none");

    auto rows = resource_footprint_host_rows(PlacedFootprint{512, 28, 10, 4, 2, 40});
    check(rows && rows->first.offset == 0 && rows->first.row_pitch == 256 && rows->first.width == 10 &&
              rows->first.depth == 2,
          "resource: a host read back pitches rows by 256 from offset 0");
    check(rows && rows->second == std::array<uint64_t, 4>{2048, 40, 8, 40},
          "resource: the buffer's bytes, a row's, the rows and the title's pitch");
    check(!resource_footprint_host_rows(PlacedFootprint{0, 0, 10, 4, 1, 256}),
          "resource: none for an unknown format");

    // Footprints the layout library does not lay out (layout 7): the plain
    // chain, in 64 KiB steps.
    auto f = resource_footprint(texture2d(256, 256, 1, 28, 7));
    check(f && f->size == 262144 && f->alignment == 65536, "resource: a plain texture's size and alignment");
    f = resource_footprint(texture2d(256, 256, 1, 28, 7, 0, 4));
    check(f && f->size == 1048576 && f->alignment == (4u << 20), "resource: samples multiply; 4 MiB alignment");
    f = resource_footprint(texture2d(4, 4, 0, 28, 7));
    check(f && f->size == 65536, "resource: a full chain of a small texture is one step");
    check(!resource_footprint(texture2d(4, 4, 1, 0, 7)), "resource: no size without an element");
    f = resource_footprint(buffer(100));
    check(f && f->size == 65536 && f->alignment == 65536, "resource: a buffer in 64 KiB steps");
    check(!resource_footprint(buffer(0)), "resource: an empty buffer has no size");
    ResourceDesc odd = buffer(100);
    odd.alignment = 0x30000;
    check(!resource_footprint(odd), "resource: an alignment not a power of two has no size");
    f = resource_footprint(texture2d(256, 256, 1, 28, 0x105));
    check(f && f->size >= 262144 && f->alignment != 0 && f->size % f->alignment == 0,
          "resource: a laid out texture's size is whole steps of its alignment");

    // Upload footprints.
    ResourceDesc two = texture2d(10, 4, 2, 28, 0);
    PlacedFootprint layouts[2];
    uint32_t row_counts[2];
    uint64_t row_sizes[2], total = 0;
    resource_copyable_footprints(nullptr, &two, 0, 2, 0, layouts, row_counts, row_sizes, &total);
    check(layouts[0].offset == 0 && layouts[0].row_pitch == 256 && row_counts[0] == 4 && row_sizes[0] == 40,
          "resource: level 0's rows pitched by 256");
    check(layouts[1].offset == 1024 && layouts[1].width == 5 && layouts[1].height == 2 && layouts[1].format == 28 &&
              row_counts[1] == 2 && row_sizes[1] == 20,
          "resource: the next level 512-byte aligned");
    check(total == 1300, "resource: the total ends at the last row of the last level");
    ResourceDesc bytes = buffer(100);
    resource_copyable_footprints(nullptr, &bytes, 0, 1, 0, layouts, row_counts, row_sizes, &total);
    check(layouts[0].width == 100 && layouts[0].row_pitch == 256 && layouts[0].format == 0 && row_counts[0] == 1 &&
              total == 100,
          "resource: a buffer is one row");
    resource_copyable_footprints(nullptr, &two, 2, 1, 0, layouts, row_counts, row_sizes, &total);
    check(layouts[0].offset == UINT64_MAX && row_counts[0] == UINT32_MAX && row_sizes[0] == UINT64_MAX &&
              total == UINT64_MAX,
          "resource: a subresource past the last: the all-ones values");

    // Placement.
    ResourceDesc buffers[2] = {buffer(100), buffer(70000)};
    AllocationInfo info{};
    resource_allocation_info(&info, nullptr, 0, 2, buffers);
    check(info.size == 196608 && info.alignment == 65536, "resource: resources placed one after another");
    ResourceDesc1 newer[2] = {{buffer(100), {}}, {buffer(70000), {}}};
    AllocationInfo1 each[2]{};
    resource_allocation_info2(&info, nullptr, 0, 2, newer, each);
    check(each[1].offset == 65536 && each[1].alignment == 65536 && each[1].size == 131072 &&
              info.size == 196608,
          "resource: newer descriptions: where each goes");
    ResourceDesc none[1] = {buffer(0)};
    resource_allocation_info(&info, nullptr, 0, 1, none);
    check(info.size == UINT64_MAX && info.alignment == 0, "resource: a resource of no size: the documented size");

    HeapProperties p{};
    resource_custom_heap_properties(&p, nullptr, 0, 2);
    check(p.kind == 4 && p.cpu_pages == 3 && p.pool == 1 && p.creation_nodes == 1 && p.visible_nodes == 1,
          "resource: an upload heap is write-back in L0, on node 1");
    resource_custom_heap_properties(&p, nullptr, 0, 1);
    check(p.cpu_pages == 1, "resource: a default heap is not CPU-visible");
}

void test_layout_desc() {
    using namespace vicious::gpu::resource;
    vicious_tex_texture_desc_t d{};
    check(resource_texture_desc(texture2d(64, 64, 1, 40, 0, 2), d) && d.swizzle == 24 && d.dimension == VICIOUS_TEX_2D,
          "resource: the library's pick for a depth texture");
    check(resource_texture_desc(texture2d(64, 64, 1, 28, 0, 1), d) && d.swizzle == 27,
          "resource: the library's pick for a render target");
    check(resource_texture_desc(texture2d(64, 64, 1, 28, 0), d) && d.swizzle == 5,
          "resource: the library's pick for a plain texture");
    ResourceDesc line{2, 0, 64, 1, 1, 1, 28, 1, 0, 0, 0};
    check(resource_texture_desc(line, d) && d.swizzle == 0 && d.dimension == VICIOUS_TEX_1D,
          "resource: a 1D texture is linear");
    check(resource_texture_desc(texture2d(64, 64, 1, 28, 1), d) && d.swizzle == 0, "resource: layout 1 is linear");
    check(resource_texture_desc(texture2d(64, 64, 1, 28, 0x10a), d) && d.swizzle == 10,
          "resource: 0x100 and a swizzle mode names it");
    check(!resource_texture_desc(texture2d(64, 64, 1, 28, 7), d), "resource: other layouts are unknown");
    check(!resource_texture_desc(buffer(64), d), "resource: a buffer has no texture layout");
    check(!resource_texture_desc(texture2d(1ull << 33, 64, 1, 28, 0), d), "resource: a width past 32 bits");
    check(resource_texture_desc(texture2d(64, 32, 3, 28, 0, 0, 0), d) && d.samples == 1 && d.width == 64 &&
              d.height == 32 && d.mips == 3 && d.format == 28,
          "resource: no samples is one");
    vicious_tex_texture_desc_t out{};
    check(vicious_gpu_resource_texture_desc_of(&line, &out) == 1 && out.dimension == VICIOUS_TEX_1D,
          "resource: the C export's description of a layout");
}

void test_host_desc() {
    using namespace vicious::gpu::resource;
    ResourceDesc depth = texture2d(64, 64, 1, 40, 0x105, 6);
    depth.alignment = 65536;
    ResourceDesc h = resource_host_desc(depth);
    check(h.layout == 0 && h.alignment == 0, "resource: the host picks layout and alignment");
    check(h.flags == 2 && h.format == 39, "resource: a depth texture loses unordered access and is typeless");
    h = resource_host_desc(texture2d(64, 64, 1, 29, 0, 4));
    check(h.format == 27 && h.flags == 4, "resource: an sRGB texture with unordered access is typeless");
    h = resource_host_desc(texture2d(64, 64, 1, 118, 0, 2));
    check(h.format == 44, "resource: the console's 16-bit depth: the 24-bit family");
    h = resource_host_desc(texture2d(64, 64, 1, 40, 0, 0xa));
    check(h.format == 40 && h.flags == 0xa, "resource: a depth texture shaders never read stays typed");
    h = resource_host_desc(texture2d(64, 64, 1, 28, 0, 0x30));
    check(h.flags == 0, "resource: only the host's flags are kept");
}

void test_placed() {
    using namespace vicious::gpu::resource;
    Words w = words_of_desc(texture2d(1024, 512, 11, 28, 0));
    Words from = resource_placed_desc_from(w.data(), 3, 11);
    ResourceDesc d = desc_of_words(from.data());
    check(d.width == 128 && d.height == 64 && d.mip_levels == 8, "resource: the levels from 3 on as a texture");
    d = desc_of_words(resource_placed_desc_from(w.data(), 12, 11).data());
    check(d.width == 1 && d.height == 1 && d.mip_levels == 1, "resource: past the last level: one texel, one level");

    Words noisy = w;
    noisy[1] = 0xdeadbeef;
    noisy[13] = 0x12345678;
    Words key = resource_placed_desc_key(noisy.data());
    check(key == resource_placed_desc_key(w.data()) && key[1] == 0 && key[13] == 0,
          "resource: the padding words do not key");
    uint32_t out[14];
    vicious_gpu_resource_placed_desc_key(noisy.data(), out);
    check(std::memcmp(out, key.data(), sizeof out) == 0, "resource: the C export's key is the same");

    Words plain = words_of_desc(texture2d(256, 256, 1, 28, 7));
    check(resource_placed_bytes(plain.data()) == 262144u, "resource: a placed texture's bytes");
    check(resource_placed_bytes_from(plain.data(), 0) == 262144u && resource_placed_bytes_from(plain.data(), 1) == 262144u,
          "resource: without a layout the whole texture");
    Words bytes = words_of_desc(buffer(100));
    check(!resource_placed_bytes(bytes.data()) && !resource_placed_host_desc(bytes.data()),
          "resource: a placed buffer has neither");
    vicious_tex_texture_desc_t td{};
    check(!resource_placed_layout_desc(bytes.data(), td) && resource_placed_layout_desc(w.data(), td) &&
              td.width == 1024 && td.swizzle == 5,
          "resource: a placed texture's layout description");
    auto host = resource_placed_host_desc(words_of_desc(texture2d(64, 64, 1, 40, 0x105, 2)).data());
    check(host && host->Format == DXGI_FORMAT(39) && host->Layout == D3D12_TEXTURE_LAYOUT_UNKNOWN,
          "resource: a placed texture's host description");

    uint32_t view[8] = {0, 4, 0, 0, 3, 0, 0, 0};
    check(resource_first_mip(view, 8) == 3, "resource: a 2D view's first level");
    view[4] = 20;
    check(resource_first_mip(view, 8) == 15, "resource: at most level 15");
    view[1] = 2;
    check(resource_first_mip(view, 8) == 0, "resource: a view kind without levels starts at 0");
    view[1] = 9;
    view[4] = 2;
    check(resource_first_mip(view, 4) == 0 && resource_first_mip(view, 5) == 2, "resource: a short view has none");
    check(vicious_gpu_resource_first_mip(view, 5) == 2, "resource: the C export's first level");
}

void test_texts() {
    using namespace vicious::gpu::resource;
    ResourceDesc d = texture2d(64, 32, 1, 28, 0, 1);
    check(resource_desc_text(d) ==
              "ResourceDesc { dimension: 3, alignment: 0, width: 64, height: 32, depth_or_array_size: 1, mip_levels: 1, "
              "format: 28, sample_count: 1, sample_quality: 0, layout: 0, flags: 1 }",
          "resource: a description as the log has it");
    check(resource_desc_option_text(nullptr) == "None" &&
              resource_desc_option_text(&d) == "Some(" + resource_desc_text(d) + ")",
          "resource: an optional description");
    check(resource_info_text(AllocationInfo{65536, 4096}) == "AllocationInfo { size: 65536, alignment: 4096 }",
          "resource: a size as the log has it");
    check(resource_formats_text({42, 67}) == "[42, 67]" && resource_formats_text({}) == "[]",
          "resource: a format list as the log has it");
    std::string e = resource_error_text(E_INVALIDARG);
    check(e.starts_with("Error { code: HRESULT(0x80070057), message: \"") && e.ends_with("\" }"),
          "resource: an error as the log has it");
    check(resource_error_option_text(std::nullopt) == "None", "resource: no error");
    check(resource_creation_name(Creation::Committed) == "committed", "resource: a creation's name");
    check(resource_creation_name(Creation::PlacedView) == "made for placed views at an object's memory",
          "resource: the placed views' creation");
    check(resource_creation_name(Creation(9)).empty(), "resource: a creation past the last has no name");
}

void test_formatviews() {
    using namespace vicious::gpu::resource;
    check(formatviews_pair(42, 67) && !formatviews_pair(67, 42) && !formatviews_pair(28, 67),
          "formatviews: the one pair the title states");
    check(formatviews_casts_for(42, 4, 1, nullptr, 0) == std::vector<uint32_t>{67},
          "formatviews: a texture shaders write is castable to its pair");
    check(formatviews_casts_for(42, 6, 1, nullptr, 0).empty() && formatviews_casts_for(42, 4, 4, nullptr, 0).empty() &&
              formatviews_casts_for(42, 0, 1, nullptr, 0).empty(),
          "formatviews: not a depth texture, a sampled one or one shaders do not write");
    const uint32_t title[5] = {29, 28, 118, 0, 29};
    check(formatviews_casts_for(28, 0, 1, title, 5) == std::vector<uint32_t>{29, 45},
          "formatviews: the title's list in the host's formats, without its own, none or twice");
    check(formatviews_casting() == nullptr, "formatviews: no host, no casting");
    vicious_gpu_formatviews_add(99, 1);
    formatviews_add(FormatCount::Views, 1);
    formatviews_sub(FormatCount::Views, 1);
}

void test_counters() {
    check(vicious_gpu_resource_counter(1, 2, 2, 5) == 0 && vicious_gpu_resource_counter(1, 2, 0, 0) == 5,
          "resource: a counter adds and reads");
    check(vicious_gpu_resource_counter(1, 2, 1, 0) == 5 && vicious_gpu_resource_counter(1, 2, 0, 0) == 0,
          "resource: a counter swaps");
    check(vicious_gpu_resource_counter(9, 0, 2, 1) == 0 && vicious_gpu_resource_counter(2, 4, 2, 1) == 0 &&
              vicious_gpu_resource_counter(4, 1, 2, 1) == 0,
          "resource: no counter past the last");
    uint64_t element = 0, block = 0;
    check(vicious_gpu_resource_element(71, &element, &block) == 1 && element == 8 && block == 4 &&
              vicious_gpu_resource_element(0, &element, &block) == 0,
          "resource: the C export's element");
    uint64_t bytes = 0;
    vicious::gpu::resource::PlacedFootprint f{0, 28, 10, 4, 1, 256};
    check(vicious_gpu_resource_footprint_bytes(&f, &bytes) == 1 && bytes == 808, "resource: the C export's bytes");
}

// ---- object, planes and texlevels (cpp\gpu\resource\object.cpp,
// planes.cpp, texlevels.cpp) ----
// Assumes: `check(bool, const char*)`; the test's vicious_gpu_finished
// returns 0; vicious_gpu_log_enabled may say off (nothing here reads a
// line). vicious_gpu_table, vicious_gpu_answer and
// vicious_gpu_object_gone are object.cpp's own: no stub of them.

void test_object() {
    using namespace vicious::gpu;
    using namespace vicious::gpu::resource;

    // A table of a kind: AddRef and Release at 1 and 2, the object methods
    // and the parent device with `d3d12`, every other slot fails.
    const void* t[160] = {};
    vicious_gpu_table(RESOURCE, 1, t, 160);
    check(t[1] == reinterpret_cast<const void*>(&vicious_gpu_object_add_ref), "object: slot 1 is AddRef");
    check(t[2] == reinterpret_cast<const void*>(&vicious_gpu_object_release), "object: slot 2 is Release");
    check(t[3] == reinterpret_cast<const void*>(&vicious_gpu_object_get_private_data) &&
              t[4] == reinterpret_cast<const void*>(&vicious_gpu_object_set_private_data) &&
              t[6] == reinterpret_cast<const void*>(&vicious_gpu_object_set_name),
          "object: a D3D12 table has the object methods at 3, 4 and 6");
    check(t[7] == reinterpret_cast<const void*>(&vicious_gpu_object_parent_device),
          "object: a D3D12 table has the parent device at 7");
    using Slot = HRESULT (*)();
    check(t[5] != nullptr && reinterpret_cast<Slot>(t[5])() == E_NOTIMPL,
          "object: setting an interface as private data stays unwritten");
    check(reinterpret_cast<Slot>(t[159])() == E_NOTIMPL && reinterpret_cast<Slot>(t[159])() == E_NOTIMPL,
          "object: an unfilled slot fails, each call");
    const void* plain[160] = {};
    vicious_gpu_table(RESOURCE, 0, plain, 160);
    check(plain[3] != t[3] && plain[7] != t[7] && plain[40] == t[40],
          "object: without D3D12 the object slots are unfilled ones");
    const void* other[160] = {};
    vicious_gpu_table(HEAP, 0, other, 160);
    check(other[40] != plain[40], "object: each kind has slots of its own");
    const void* past[160] = {};
    const void* signature[160] = {};
    vicious_gpu_table(99, 0, past, 160);
    vicious_gpu_table(COMMAND_SIGNATURE, 0, signature, 160);
    check(past[40] == signature[40], "object: a kind past those known gets the command signature's");
    const void* room[4] = {};
    vicious_gpu_table(DEVICE, 0, room, 2);
    check(room[1] != nullptr && room[2] == nullptr, "object: only the room given is written");

    // Counts.
    Object o;
    check(object_add_ref(&o) == 1 && object_add_ref(&o) == 2, "object: AddRef counts up");
    check(object_release(&o) == 1 && object_release(&o) == 0 && object_release(&o) == 0,
          "object: Release stops at none");
    o.refs = 2;
    check(object_let_go(&o) == 2 && o.refs == 1, "object: a let-go says the count before");
    check(object_let_go(&o) == 1 && o.refs == 0, "object: the last let-go says 1 (the caller frees)");
    check(object_let_go(&o) == 0 && o.refs == 0, "object: none held: 0, no wrap");

    // Answers.
    const void* out = &o;
    check(object_answer(DEVICE, nullptr, &o, nullptr) == E_POINTER, "object: no room for the answer");
    check(object_answer(DEVICE, nullptr, nullptr, &out) == E_NOINTERFACE && out == nullptr,
          "object: nothing found: null and E_NOINTERFACE");
    o.refs = 0;
    check(object_answer(DEVICE, nullptr, &o, &out) == S_OK && out == &o && o.refs == 1,
          "object: found: a new reference");
    constexpr Iid ids[2] = {
        guid(0x63ee58fb, 0x1268, 0x4835, {0x86, 0xda, 0xf0, 0x08, 0xce, 0x62, 0xf0, 0xd6}),
        guid(0x905db94b, 0xa00c, 0x4140, {0x9d, 0xf5, 0x2b, 0x64, 0xca, 0x9e, 0xa3, 0x57}),
    };
    constexpr Iid unknown = guid(0x01234567, 0x89ab, 0xcdef, {0, 1, 2, 3, 4, 5, 6, 7});
    check(object_is(ids[1].b, ids, 2) && !object_is(unknown.b, ids, 2) && !object_is(nullptr, ids, 2),
          "object: an id among the known");
    bool taken = true;
    check(object_hand_out(HEAP, &o, unknown.b, ids, 2, &out, taken) == E_NOINTERFACE && !taken && out == nullptr,
          "object: an unknown id: not handed out");
    taken = true;
    check(object_hand_out(HEAP, &o, ids[0].b, ids, 2, nullptr, taken) == S_FALSE && !taken,
          "object: asked only whether it would be made");
    o.refs = 0;
    check(object_hand_out(HEAP, &o, ids[0].b, ids, 2, &out, taken) == S_OK && taken && out == &o && o.refs == 1,
          "object: handed out with one reference");

    // Private data.
    const uint8_t data[3] = {1, 2, 3};
    uint8_t got[3] = {};
    uint32_t size = 9;
    check(object_get_private_data(&o, ids[0].b, &size, got) == vicious::gpu::NOT_FOUND && size == 0,
          "object: no private data: not found, size 0");
    check(object_set_private_data(&o, ids[0].b, 3, data) == S_OK, "object: private data set");
    size = 0;
    check(object_get_private_data(&o, ids[0].b, &size, nullptr) == S_OK && size == 3,
          "object: private data's size asked");
    size = 2;
    check(object_get_private_data(&o, ids[0].b, &size, got) == vicious::gpu::MORE_DATA && size == 3,
          "object: private data larger than the room");
    size = 3;
    check(object_get_private_data(&o, ids[0].b, &size, got) == S_OK && std::memcmp(got, data, 3) == 0,
          "object: private data read");
    check(object_get_private_data(&o, nullptr, &size, got) == E_INVALIDARG &&
              object_get_private_data(&o, ids[0].b, nullptr, got) == E_INVALIDARG &&
              object_set_private_data(&o, nullptr, 3, data) == E_INVALIDARG,
          "object: private data without an id or size");
    Object p;
    object_set_private_data(&p, ids[1].b, 3, data);
    object_forget(&o);
    size = 3;
    check(object_get_private_data(&o, ids[0].b, &size, got) == vicious::gpu::NOT_FOUND,
          "object: a freed object's private data goes");
    size = 3;
    check(object_get_private_data(&p, ids[1].b, &size, got) == S_OK, "object: another object's stays");
    object_set_private_data(&p, ids[1].b, 0, nullptr);
    check(object_get_private_data(&p, ids[1].b, &size, got) == vicious::gpu::NOT_FOUND,
          "object: null data removes the entry");

    // Names (the test's names_on says on).
    const uint16_t name[] = {'h', 'u', 'd', 0};
    check(object_set_name(&o, name) == S_OK, "object: named");
    std::optional<std::string> taken_name = object_title_name(&o);
    check(taken_name && *taken_name == "hud", "object: the title's name kept");
    check(!object_title_name(&o), "object: a name is taken once");
    const uint16_t lone[] = {0xd800, 'a', 0};
    object_set_name(&o, lone);
    taken_name = object_title_name(&o);
    check(taken_name && *taken_name == "\xEF\xBF\xBD" "a", "object: a lone surrogate is U+FFFD");
    const uint16_t pair[] = {0xd83d, 0xde00, 0};
    object_set_name(&o, pair);
    taken_name = object_title_name(&o);
    check(taken_name && *taken_name == "\xF0\x9F\x98\x80", "object: a surrogate pair is one character");
    object_set_name(&o, nullptr);
    check(!object_title_name(&o), "object: an empty name is not kept");
    check(object_ignore() == S_OK, "object: the ignored settings succeed");
}

void test_planes() {
    using namespace vicious::gpu::resource;
    check(!planes_area(1280, 720, 1280, 720), "planes: a plane the target's size is stretched");
    check(!planes_area(640, 360, 1280, 720), "planes: a smaller plane is stretched");
    check(planes_area(1281, 720, 1280, 720) && planes_area(1280, 721, 1280, 720) &&
              planes_area(2560, 360, 1280, 720),
          "planes: a plane larger either way is scaled down by area");
    std::string e = planes_error_text(E_INVALIDARG);
    check(e == "0x80070057" || (e.size() > 13 && e.ends_with(" (0x80070057)")),
          "planes: an error reads as its message and code");
}

void test_texlevels() {
#ifdef VICIOUS_DIAGNOSTICS
    using namespace vicious::gpu::resource;
    check(!texlevels_bound(TEXLEVELS_FULL, false) && !texlevels_bound(TEXLEVELS_NOT_DRAINED, false) &&
              !texlevels_bound(TEXLEVELS_OBJ_FED, false),
          "texlevels: binds with the bytes there are counted, not named");
    check(texlevels_bound(TEXLEVELS_NEVER, false) && texlevels_bound(TEXLEVELS_MISSING, false) &&
              texlevels_bound(TEXLEVELS_OBJ_MISSING, false),
          "texlevels: binds lacking bytes are named");
    check(texlevels_bound(TEXLEVELS_FULL, true), "texlevels: a clamped view is named");
    check(!texlevels_bound(99, false), "texlevels: a kind past the last is counted, not named");
    vicious_gpu_texlevels_tex tex{0x10000, 0x20000, 64, 64, 1, 7, 71, 1};
    texlevels_row(TEXLEVELS_NEVER, false, tex, 0, 7, 0, UINT32_MAX);
    texlevels_row(TEXLEVELS_FULL, true, tex, 0, 7, 2, 0);
    texlevels_report(60.0);

    check(!texlevels_exposed(0, true, 1, 0, true), "texlevels: a hold is counted, never named");
    check(!texlevels_exposed(1, false, -1, 0, false), "texlevels: not in flight: not named");

    texlevels_bind(1, 5);
    texlevels_bind(1, 5);
    texlevels_submitted(1, 10);
    check(texlevels_in_flight(5, 11), "texlevels: bound by a list of submission 10, in flight before 11");
    check(!texlevels_in_flight(5, 10), "texlevels: not before submission 10 itself");
    check(!texlevels_in_flight(6, 11), "texlevels: a slot never bound");
    texlevels_bind(2, 7);
    texlevels_reset(2);
    texlevels_submitted(2, 30);
    check(!texlevels_in_flight(7, 31), "texlevels: a reset list's binds are forgotten");
    texlevels_bind(3, 8);
    texlevels_submitted(3, 40);
    texlevels_submitted(3, 41);
    texlevels_submitted(3, 42);
    texlevels_submitted(3, 42);
    check(!texlevels_in_flight(8, 41) && texlevels_in_flight(8, 42),
          "texlevels: a slot keeps its last two submissions, newest first");
#endif
}

// ---- the stubs of the host's calls for object.cpp and planes.cpp ----
extern "C" {
int32_t vicious_gpu_object_names_on(void) { return 1; }
int32_t vicious_gpu_planes_compile(const char*, size_t, const char*, const char*,
                                        void (*)(void*, const uint8_t*, size_t), void*, int32_t* error) {
    if (error) *error = int32_t(0x80004005u);
    return 0;
}
size_t vicious_gpu_planes_target(const void*, void*) { return 0; }
// The descriptor watch (cpp\gpu\present\shows.cpp), stood in for.
void vicious_gpu_shows_wrote(size_t, void*, const uint8_t*, size_t) {}
}

// ---- the stubs of the host's calls for the resource modules: no host ----
extern "C" {
const void* vicious_gpu_device(void) { return nullptr; }
int32_t vicious_gpu_device_is(const uint8_t*) { return 0; }
int32_t vicious_gpu_heaptrack_on(void) { return 0; }
void vicious_gpu_heaptrack_made(void*, size_t) {}
void vicious_gpu_heaptrack_freed(void*, size_t) {}
int32_t vicious_gpu_log_enabled(int32_t, const char*, size_t) { return 0; }
void vicious_gpu_log(int32_t, const char*, size_t, const char*, size_t) {}
void* vicious_gpu_host_device(void) { return nullptr; }
uint64_t vicious_gpu_finished(void) { return 0; }
void vicious_gpu_name(void*, const char*, size_t) {}
void vicious_gpu_retire_with(void (*f)(void*), void* ctx) { f(ctx); }

void vicious_gpu_resource_note_texture(uint32_t, void*) {}
uint32_t vicious_gpu_resource_texture_state(uint32_t, uint32_t state) { return state; }
uint32_t vicious_gpu_resource_made_in(uint32_t layout, int32_t) { return layout; }
uint32_t vicious_gpu_resource_state_layout(uint32_t) { return 0; }
int32_t vicious_gpu_resource_pool_texture(size_t, const void*, void**, uint64_t*) { return 0; }
int32_t vicious_gpu_resource_pool_hold(void*, void*) { return 0; }
void vicious_gpu_resource_pool_refused(void) {}
void vicious_gpu_resource_pool_member(size_t, size_t, size_t, const void*, const uint32_t*, size_t) {}
void vicious_gpu_resource_pool_member_buffer(size_t, size_t, size_t, uint64_t) {}
void vicious_gpu_resource_pool_gone(size_t, size_t) {}
void vicious_gpu_resource_texture_made(size_t) {}
int32_t vicious_gpu_resource_waits(size_t) { return 0; }
void vicious_gpu_resource_descriptor_forget(size_t) {}
void vicious_gpu_resource_stage_changed(uint64_t, uint64_t) {}
int32_t vicious_gpu_texture_list_uses(const void*, const void*, const void*, uint32_t) { return 0; }
void vicious_gpu_texture_note_op(const void*, const char*, size_t) {}
int32_t vicious_gpu_texture_timing_run(void) { return 0; }
int32_t vicious_gpu_formatviews_casting(void**, int32_t*, int32_t*) { return 0; }
}

// The mip drop's rule (mipdrop.h): which textures leave levels off, and how many.
void test_mip_drop() {
    using namespace vicious::gpu::resource;
    constexpr uint32_t BC1 = 71, BC7 = 98, RGBA8 = 28;
    check(mip_drop_levels(texture2d(2048, 2048, 12, BC1, 0), 1, 1024) == 1, "mip drop: a 2048x2048 BC1 loses one level");
    check(mip_drop_levels(texture2d(2048, 2048, 12, BC7, 0), 3, 1024) == 3, "mip drop: three levels at most asked");
    check(mip_drop_levels(texture2d(2048, 2048, 12, BC1, 0), 5, 1024) == 3, "mip drop: never more than three");
    check(mip_drop_levels(texture2d(2048, 2048, 3, BC1, 0), 3, 1024) == 1, "mip drop: two levels always stay");
    check(mip_drop_levels(texture2d(2048, 2048, 2, BC1, 0), 1, 1024) == 0, "mip drop: two levels keep both");
    check(mip_drop_levels(texture2d(512, 512, 10, BC1, 0), 1, 1024) == 0, "mip drop: smaller than the side keeps all");
    check(mip_drop_levels(texture2d(2048, 512, 12, BC1, 0), 1, 1024) == 0, "mip drop: both sides must be large");
    check(mip_drop_levels(texture2d(2048, 2048, 12, RGBA8, 0), 1, 1024) == 0, "mip drop: plain colour keeps all");
    check(mip_drop_levels(texture2d(2048, 2048, 12, BC1, 0, 0x1), 1, 1024) == 0, "mip drop: render targets keep all");
    check(mip_drop_levels(texture2d(2048, 2048, 12, BC1, 0, 0x4), 1, 1024) == 0, "mip drop: UAV textures keep all");
    check(mip_drop_levels(texture2d(2048, 2048, 12, BC1, 0, 0, 4), 1, 1024) == 0, "mip drop: multisampled keeps all");
    check(mip_drop_levels(texture2d(2048, 2048, 12, BC1, 0), 0, 1024) == 0, "mip drop: 0 turns it off");
    ResourceDesc volume = texture2d(2048, 2048, 12, BC1, 0);
    volume.dimension = 4;
    check(mip_drop_levels(volume, 1, 1024) == 0, "mip drop: 3D textures keep all");
}

int main() {
    test_formats();
    test_mip_drop();
    test_sizes();
    test_layout_desc();
    test_host_desc();
    test_placed();
    test_texts();
    test_formatviews();
    test_counters();
    test_object();
    test_planes();
    test_texlevels();
    if (failures) {
        std::printf("%d failed\n", failures);
        return 1;
    }
    std::printf("resource: all passed\n");
    return 0;
}
