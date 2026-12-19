// What the draw state says of a draw or dispatch: the device-removed
// report's text of what it runs, and, in diagnostics builds, the pass
// recorder's views, the frame dump's grids and bytes, the watched picks, and
// the timing run's report of everything a command binds.
#include <windows.h>
#include <d3d12.h>

#include <algorithm>
#include <charconv>
#include <cstring>
#include <format>
#include <map>

#include "bridge/gpudrawtables.h"
#include "bridge/gpumirror.h"
#include "bridge/gpurender.h"
#include "bridge/gpuresource.h"
#include "gpu/common.h"
#include "gpu/draw/draw.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"
#include "shader/emit/shader.h"
#include "shader/emit/sites.h"

namespace vicious::gpu::draw {

#ifdef VICIOUS_DIAGNOSTICS
namespace {

namespace emit = vicious::shader::emit;
using shader::resource::RootType;

// The root code `State::user_value` takes for a user data's root (not
// `Other`, which the host's own words give).
uint32_t root_code(RootType root) { return uint32_t(root); }

// A float as the lines print it: the shortest text that
// reads back the same, never with an exponent.
std::string f32_display(float v) {
    if (std::isnan(v)) return "NaN";
    if (std::isinf(v)) return v < 0 ? "-inf" : "inf";
    char buf[96];
    const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed);
    return std::string(buf, r.ptr);
}

// The heap a resource was made in (`host::heap_kind`).
std::string heap_kind(ID3D12Resource* resource) {
    return mirror::sink_to_string([&](vicious_gpu_text_sink sink, void* ctx) {
        vicious_gpu_host_heap_kind(static_cast<void*>(resource), sink, ctx);
    });
}

// A title text's ASCII letters in lower case.
std::string ascii_lower(std::string_view text) {
    std::string out(text);
    for (char& ch : out)
        if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
    return out;
}

// An optional text as the lines print it (`Some("...")` or `None`).
std::string debug_option(const std::optional<std::string>& text) {
    return text ? std::format("Some({})", pipeline::debug_str(*text)) : "None";
}

// Where the host holds a view's bytes, or why none is read: the buffer, the
// offset in it, what it is, and the bytes of it from there that hold the
// view's memory.
struct HostBytes {
    std::optional<std::string> refused;
    Com<ID3D12Resource> buffer;
    uint64_t offset = 0;
    std::string what;
    uint64_t left = 0;

    static HostBytes ok(Com<ID3D12Resource> buffer, uint64_t offset, std::string what, uint64_t left) {
        HostBytes h;
        h.buffer = std::move(buffer);
        h.offset = offset;
        h.what = std::move(what);
        h.left = left;
        return h;
    }
    static HostBytes err(std::string why) {
        HostBytes h;
        h.refused = std::move(why);
        return h;
    }
};

// A host copy at a title address: its buffer and the address's offset there.
HostBytes copy_at(mirror::Shadow* s, uint64_t address) {
    // A live buffer.
    const uint64_t base = s->buffer.get()->GetGPUVirtualAddress();
    return HostBytes::ok(Com<ID3D12Resource>::share(s->buffer.get()), s->gpu(address) - base,
                         std::format("copy {} {}", s->id, s->placement()), s->left(address));
}

// A buffer view's title range and host bytes: the copy the slot's making
// finds.
struct BufferBytes {
    uint64_t address = 0;
    uint64_t len = 0;
    HostBytes host;
};
std::optional<BufferBytes> buffer_view(const View& view) {
    const auto range = descriptor::host_buffer_range(view);
    if (!range) return std::nullopt;
    const auto [address, len] = *range;
    HostBytes host;
    if (auto copy = descriptor::host_buffer_copy_by(view))
        host = copy_at(copy->copy.get(), copy->at);
    else if (len == 0)
        host = HostBytes::err("an empty view");
    else
        host = HostBytes::err("no host copy");
    return BufferBytes{address, len, std::move(host)};
}

// The host side of the bytes `by` past a view's first.
HostBytes shift(const HostBytes& host, uint64_t by) {
    if (host.refused) return host;
    if (by >= host.left)
        return HostBytes::err(std::format("{}: {:#x} is past the bytes it holds ({:#x})", host.what, by, host.left));
    return HostBytes::ok(host.buffer, host.offset + by, host.what, host.left - by);
}

ByteView byte_view(std::string label, uint64_t address, uint64_t len, std::string note, const HostBytes& host) {
    ByteView v;
    v.label = std::move(label);
    v.address = address;
    v.len = len;
    v.note = std::move(note);
    if (host.refused) {
        v.refused = host.refused;
    } else {
        v.buffer = host.buffer.get();
        v.at = host.offset;
        v.copy = host.what;
        v.host_len = host.left;
        v.keep = host.buffer;
    }
    return v;
}

// An entry of `VICIOUS_DUMP_DRAW_BYTES` (`capture_BytesWanted`).
struct Wanted {
    std::string hash;
    std::vector<Follow> follows;
};

// `capture_bytes_wanted`: none unless the switch is set and the frame's
// targets are dumped.
bool bytes_wanted(std::vector<Wanted>& out) {
    auto sink = [](void* ctx, const uint8_t* hash, size_t hash_len, const vicious_gpu_capture_follow* follows,
                   size_t n) {
        Wanted w;
        w.hash.assign(reinterpret_cast<const char*>(hash), hash_len);
        for (size_t i = 0; i < n; i++) {
            const vicious_gpu_capture_follow& c = follows[i];
            Follow f;
            f.target.assign(reinterpret_cast<const char*>(c.target), c.target_len);
            f.source.assign(reinterpret_cast<const char*>(c.source), c.source_len);
            f.word = c.word;
            f.shift = c.shift;
            f.mask = c.mask;
            f.scale = c.scale;
            f.len = c.len;
            f.count = c.count;
            f.stride = c.stride;
            if (c.has_pick != 0) f.pick = Pick{c.pick_user, c.pick_slot_mask, c.pick_shift, c.pick_element_mask};
            w.follows.push_back(std::move(f));
        }
        static_cast<std::vector<Wanted>*>(ctx)->push_back(std::move(w));
    };
    return vicious_gpu_capture_bytes_wanted(sink, &out) != 0;
}

// The texts as the bridge reads them.
vicious_gpu_draw_text c_text(const std::string& text) {
    return vicious_gpu_draw_text{reinterpret_cast<const uint8_t*>(text.data()), text.size()};
}

// `capture_draw_bytes` of `stage`'s views before line `op` of the frame.
void capture_draw_bytes(const HostList& list, uint64_t op, const std::string& stage,
                        const std::vector<std::string>& notes, const std::vector<ByteView>& views) {
    std::vector<vicious_gpu_draw_text> c_notes;
    c_notes.reserve(notes.size());
    for (const auto& n : notes) c_notes.push_back(c_text(n));
    std::vector<vicious_gpu_byte_view> c_views;
    c_views.reserve(views.size());
    for (const auto& v : views) {
        vicious_gpu_byte_view c{};
        c.label = c_text(v.label);
        c.note = c_text(v.note);
        c.address = v.address;
        c.len = v.len;
        if (v.refused) {
            c.text = c_text(*v.refused);
        } else {
            c.text = c_text(v.copy);
            c.buffer = static_cast<void*>(v.buffer);
            c.offset = v.at;
            c.held = v.host_len;
        }
        c_views.push_back(c);
    }
    vicious_gpu_capture_draw_bytes(list.host, op, reinterpret_cast<const uint8_t*>(stage.data()), stage.size(),
                                        c_notes.data(), c_notes.size(), c_views.data(), c_views.size());
}

// `pickwatch_peek`: a value of title memory at `at`, if it is readable.
template <typename T>
std::optional<T> peek(uint64_t at) {
    if (at == 0) return std::nullopt;
    T v{};
    if (!mirror::read_title(reinterpret_cast<const uint8_t*>(uintptr_t(at)), reinterpret_cast<uint8_t*>(&v), sizeof v))
        return std::nullopt;
    return v;
}

}  // namespace

std::string describe(const View* view) {
    auto texture = [](size_t r) -> std::optional<std::string> {
        ID3D12Resource* t = host_made_of(r);
        if (!t) return std::nullopt;
        // A live resource.
        const D3D12_RESOURCE_DESC d = t->GetDesc();
        return std::format("{}x{} f{} flags {:#x} of {:#x}", d.Width, d.Height, int32_t(d.Format), int32_t(d.Flags), r);
    };
    if (!view) return "no view";
    const View& v = *view;
    switch (v.kind) {
        case ViewKind::Shader: {
            // A ray-tracing structure (dimension 11): its location.
            if (v.a == 0 && v.has_desc() && v.words[1] == 11)
                return std::format("structure at {:#x}", uint64_t(v.words[4]) | uint64_t(v.words[5]) << 32);
            if (auto t = texture(size_t(v.a))) return *t;
            const auto range = descriptor::host_buffer_range(v);
            return std::format("buffer {}",
                               range ? std::format("Some(({}, {}))", range->first, range->second) : "None");
        }
        case ViewKind::Unordered: {
            if (auto t = texture(size_t(v.a))) return std::format("uav texture {}", *t);
            const auto range = descriptor::host_buffer_range(v);
            return std::format("uav resource {:#x} buffer {}", v.a,
                               range ? std::format("Some(({}, {}))", range->first, range->second) : "None");
        }
        case ViewKind::Placed: {
            const uint32_t* r = v.placed_resource();
            return std::format("placed uav={} dim {} {}x{} f{} layout {:#x} at {:#x}", v.placed_unordered(), r[0],
                               uint64_t(r[4]) | uint64_t(r[5]) << 32, r[6], r[8], r[11], v.placed_address());
        }
        case ViewKind::Constant: {
            const uint64_t address = v.a;
            const uint32_t size = v.constant_size();
            // The first four values, as a colour rectangle's constants are.
            if (size >= 16 && resource::texture_committed(reinterpret_cast<const uint8_t*>(uintptr_t(address)), 16)) {
                // Read through the kernel, not in place.
                uint8_t bytes[16] = {};
                mirror::read_into(reinterpret_cast<const uint8_t*>(uintptr_t(address)), bytes, 16, __FILE__, __LINE__);
                float f[4];
                std::memcpy(f, bytes, 16);
                return std::format("Constant({:#x}, {}) [{}, {}, {}, {}]", address, size, pipeline::f32_debug(f[0]),
                                   pipeline::f32_debug(f[1]), pipeline::f32_debug(f[2]), pipeline::f32_debug(f[3]));
            }
            break;
        }
        default:
            break;
    }
    // The first 60 characters of its text.
    const std::string text = descriptor::view_debug(v);
    size_t end = 0;
    for (size_t chars = 0; end < text.size() && chars < 60; chars++) {
        const auto lead = static_cast<unsigned char>(text[end]);
        end += lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    }
    return text.substr(0, std::min(end, text.size()));
}

// ---- the pass recorder

void* State::record_before(const HostList& list, bool c, const std::function<std::string()>& what) const {
    if (vicious_gpu_passrec_on() == 0) return nullptr;
    const HostPipeline* p = pipeline::pipeline_host_pipeline(reinterpret_cast<const void*>(pipeline));
    if (!p) return nullptr;
    std::vector<vicious_gpu_passrec_stage> stages;
    stages.reserve(p->stages.size());
    for (const auto& s : p->stages) {
        const char* stage = s.shader->stage;
        stages.push_back(vicious_gpu_passrec_stage{reinterpret_cast<const uint8_t*>(stage), std::strlen(stage),
                                                   reinterpret_cast<const uint8_t*>(s.shader->hash.data()),
                                                   s.shader->hash.size()});
    }
    int32_t full = 0;
    void* begun = vicious_gpu_passrec_begin(stages.data(), stages.size(), &full);
    if (!begun) return nullptr;
    const std::string what_text = what();
    std::vector<PassNamed> recorded_views;
    if (full != 0) recorded_views = record_views(*p, c);
    std::vector<vicious_gpu_passrec_named> named;
    named.reserve(recorded_views.size());
    for (const auto& n : recorded_views)
        named.push_back(vicious_gpu_passrec_named{reinterpret_cast<const uint8_t*>(n.stage), std::strlen(n.stage),
                                                  n.entry, n.slot, descriptor::c_view(n.view)});
    static const std::vector<size_t> no_targets;
    const std::vector<size_t>& drawn = c ? no_targets : targets;
    const size_t d = c ? 0 : depth;
    const bool written = c ? false : depth_state != DEPTH_READ;
    vicious_gpu_host_list h{list.host, list.list, list.list7, list.queries, list.marks};
    return vicious_gpu_passrec_before(&h, begun, reinterpret_cast<const uint8_t*>(what_text.data()), what_text.size(),
                                      named.data(), named.size(), drawn.data(), drawn.size(), d, written ? 1 : 0);
}

std::vector<PassNamed> State::record_views(const HostPipeline& p, bool c) const {
    const auto& roots = roots_ref(c);
    std::vector<PassNamed> out;
    for (const auto& stage : p.stages) {
        for (const auto& table_plan : stage.plan.tables) {
            if (table_plan.slot >= roots.size() || roots[table_plan.slot].kind != Root::Kind::Table) continue;
            const uint64_t table = roots[table_plan.slot].a;
            std::vector<uint32_t> entries;
            for (size_t k = 0; k < table_plan.named.size(); k++)
                if (table_plan.named[k] != pipeline::NO_KIND) entries.push_back(uint32_t(k));
            for (const auto& picked : table_plan.indexed) {
                const uint32_t constant = user_value(c, picked.constant_slot, root_code(RootType::Constants),
                                                     picked.constant_dword);
                entries.push_back((picked.byte_offset + (constant << (picked.shift & 31))) / 32);
            }
            std::sort(entries.begin(), entries.end());
            entries.erase(std::unique(entries.begin(), entries.end()), entries.end());
            for (uint32_t k : entries) {
                if (k >= LIST_MOST) continue;
                if (auto view = descriptor::descriptor_view(table + uint64_t(k) * 32))
                    out.push_back(PassNamed{stage.shader->stage, table_plan.slot, k, *view});
            }
        }
    }
    return out;
}

// ---- the frame dump

std::optional<std::tuple<uint64_t, size_t, uint64_t>> State::cells_before(const HostList& list) const {
    if (targets.empty()) return std::nullopt;
    const size_t target = targets.front();
    ID3D12Resource* texture = host_made_of(target);
    if (!texture) return std::nullopt;
    const CellsRead read = CELLS_READ;
    uint64_t before = 0;
    if (read.list == reinterpret_cast<size_t>(list.host) && read.target == target) {
        before = read.slot;
    } else if (vicious_gpu_capture_probe_cells(static_cast<void*>(list.list), static_cast<void*>(texture),
                                                    &before) == 0) {
        return std::nullopt;
    }
    return std::tuple{vicious_gpu_capture_last_op(), target, before};
}

void State::cells_after(const HostList& list, std::optional<std::tuple<uint64_t, size_t, uint64_t>> before) const {
    CELLS_READ = CellsRead{};
    if (!before) return;
    const auto [op, target, slot] = *before;
    ID3D12Resource* texture = host_made_of(target);
    if (!texture) return;
    uint64_t after = 0;
    if (vicious_gpu_capture_probe_cells(static_cast<void*>(list.list), static_cast<void*>(texture), &after) == 0)
        return;
    vicious_gpu_capture_cells_of_draw(op, target, slot, after);
    CELLS_READ = CellsRead{reinterpret_cast<size_t>(list.host), target, after};
}

void State::draw_bytes(const HostList& list, std::optional<ByteView> arguments) const {
    std::vector<Wanted> wanted;
    if (!bytes_wanted(wanted)) return;
    const HostPipeline* p = pipeline::pipeline_host_pipeline(reinterpret_cast<const void*>(pipeline));
    if (!p) return;
    // (The draw's line: the dump's own wait adds one.)
    const uint64_t op = vicious_gpu_capture_last_op();
    for (const auto& stage : p->stages) {
        const std::string hash = ascii_lower(stage.shader->hash);
        std::vector<const Follow*> follows;
        bool any = false;
        for (const auto& w : wanted) {
            if (!hash.starts_with(w.hash)) continue;
            any = true;
            for (const auto& f : w.follows) follows.push_back(&f);
        }
        if (!any) continue;
        std::vector<std::string> notes;
        std::vector<ByteView> read_views;
        // A dispatch's views come from the compute roots, a draw's from the
        // graphics roots.
        std::tie(notes, read_views) = bytes_of(stage, follows, p->compute);
        if (arguments) {
            read_views.insert(read_views.begin(), std::move(*arguments));
            arguments.reset();
        }
        capture_draw_bytes(list, op, stage.shader->hash, notes, read_views);
    }
}

std::pair<std::vector<std::string>, std::vector<ByteView>> State::bytes_of(
    const pipeline::Stage& stage, const std::vector<const Follow*>& follows, bool on_compute) const {
    const auto& t = stage.translated();
    std::vector<std::string> notes;
    const auto& root_srvs = t.host.root_srvs;
    if (std::find(root_srvs.begin(), root_srvs.end(), emit::SLOT_MEMORY) != root_srvs.end())
        notes.push_back("reads title memory by address too: those reads are not listed");
    if (std::find(root_srvs.begin(), root_srvs.end(), emit::SLOT_STRIDES) != root_srvs.end())
        notes.push_back("picks buffers from the view heap by index too: only those user data names are listed");
    // (name, title address, view bytes if known, host)
    struct Base {
        std::string name;
        uint64_t address = 0;
        std::optional<uint64_t> len;
        HostBytes host;
    };
    std::vector<Base> base;
    const auto& roots = roots_ref(on_compute);
    const std::pair<const std::vector<std::pair<uint8_t, uint32_t>>*, const char*> root_views[] = {
        {&stage.root_cbvs, "cbv"}, {&stage.root_srvs, "srv"}, {&stage.root_uavs, "uav"}};
    for (const auto& [root_list, what_kind] : root_views) {
        const std::string_view what = what_kind;
        for (const auto& [slot, unused] : *root_list) {
            if (slot >= emit::sites::SLOT_RTAS) continue;
            const std::string name = std::format("root{} {}", slot, what);
            if (slot >= roots.size() || roots[slot].kind != Root::Kind::View) {
                notes.push_back(std::format("{}: not set", name));
                continue;
            }
            const uint64_t address = roots[slot].a;
            const uint64_t size = roots[slot].b;
            if (mirror::shadow_in_null_page(address)) {
                notes.push_back(std::format("{} {:#x}: a null address (a buffer of zeros)", name, address));
                continue;
            }
            const UploadBlock* block = nullptr;
            for (const auto& b : upload_blocks) {
                if (b.start <= address && address - b.start < b.len) {
                    block = &b;
                    break;
                }
            }
            HostBytes host;
            bool settled = false;
            if (block && block->copy && what != "uav" &&
                (what == "srv" || (block->copy->gpu + address - block->start) % 256 == 0)) {
                // A view inside a block the list handed out: the block's
                // bytes in the list's upload memory.
                const uint64_t into = address - block->start;
                host = HostBytes::ok(block->copy->buffer, block->copy->offset + into, "list upload block",
                                     block->len - into);
                settled = true;
            } else if (block && !block->copy && what != "uav") {
                host = HostBytes::err("in a list upload block not yet copied");
                settled = true;
            }
            if (!settled) {
                mirror::ShadowRef s = mirror::shadow_find(address, 1);
                if (!s) {
                    host = HostBytes::err("no host copy");
                } else if (what == "cbv" && s->gpu(address) % 256 != 0 && !s->owned_only()) {
                    // A root constant view not on 256 bytes of a copy the GPU
                    // does not own: filled in scratch (`root_view`).
                    host = HostBytes::err(
                        "constants not on 256 bytes of their copy: filled from title memory into list scratch at "
                        "submission");
                } else {
                    host = copy_at(s.get(), address);
                }
            }
            std::optional<uint64_t> len;
            if (size != 0) len = size;
            base.push_back(Base{name, address, len, std::move(host)});
        }
    }
    for (const auto& u : t.used) {
        if (u.root != pipeline::ROOT_TABLE || u.kind == used_kind::SAMPLER) continue;
        const std::string name =
            std::format("s{}+{} {}", u.slot, u.table_offset_dwords, ascii_lower(kind_name(u.kind)));
        if (u.slot >= roots.size() || roots[u.slot].kind != Root::Kind::Table) {
            notes.push_back(std::format("{}: table not set", name));
            continue;
        }
        const uint64_t table = roots[u.slot].a;
        const auto view = descriptor::descriptor_view(table + uint64_t(u.table_offset_dwords) * 4);
        if (!view) {
            notes.push_back(std::format("{}: no view in the title's slot", name));
            continue;
        }
        if (view->kind == ViewKind::Constant) {
            const uint64_t address = view->a;
            const uint32_t size = view->constant_size();
            const uint64_t len = size;
            mirror::ShadowRef on_card = mirror::shadow_find(address, len);
            if (on_card) {
                mirror::Shadow* s = on_card.get();
                const uint64_t a = address;
                const uint64_t end = address + len;
                const bool card = (vicious_gpu_host_late() != 0 && flights_write(a, end) && !s->fed &&
                                   flights_write_only(s, a, end)) ||
                                  ((mirror::regions_owned(size_t(a), size) || mirror::pieces_holds(address, len)) &&
                                   s->owned_only());
                if (!card) on_card = mirror::ShadowRef{};
            }
            // Copied on the card from its host copy, on the list.
            HostBytes host = on_card ? copy_at(on_card.get(), address)
                                     : HostBytes::err("constants: filled from title memory into list scratch at "
                                                      "submission");
            base.push_back(Base{name, address, len, std::move(host)});
            continue;
        }
        if (auto b = buffer_view(*view)) base.push_back(Base{name, b->address, b->len, std::move(b->host)});
    }
    // User data that names a slot of the view heap holding a buffer view (as
    // the op record reads them).
    descriptor::Heap* heap =
        heaps[0] != 0 ? &descriptor::descriptor_heap(reinterpret_cast<const void*>(heaps[0])) : nullptr;
    for (const auto& u : t.host.user_data) {
        if (u.root == RootType::Other) continue;
        const uint32_t v = user_value(on_compute, u.slot, root_code(u.root), u.dword);
        const uint32_t heap_index = u.root == RootType::Table ? v / 32 : v;
        std::optional<View> view;
        if (heap)
            if (auto handle = heap->handle(heap_index)) view = descriptor::descriptor_view(*handle);
        if (!view) continue;
        if (auto b = buffer_view(*view))
            base.push_back(
                Base{std::format("u{} heap slot {}", u.index, heap_index), b->address, b->len, std::move(b->host)});
    }
    std::vector<ByteView> read_views;
    read_views.reserve(base.size());
    for (const auto& b : base) {
        // A view of unknown length: its first 128 bytes.
        read_views.push_back(byte_view(b.name, b.address, std::min<uint64_t>(b.len.value_or(128), BYTES_SLOT),
                                  b.len ? std::format("view {:#x}", *b.len) : std::string(), b.host));
    }
    auto named = [&](std::string_view n) -> const Base* {
        for (const auto& b : base) {
            const std::string_view first = std::string_view(b.name).substr(0, b.name.find(' '));
            if (first == n) return &b;
        }
        return nullptr;
    };
    // `len` bytes of a view from byte `by`, in pieces of what one read holds.
    auto pieces = [](std::vector<ByteView>& out, const std::string& label, const std::string& note, uint64_t address,
                     const HostBytes& host, uint64_t by, uint64_t len) {
        constexpr uint64_t PIECE = 128;
        for (uint64_t at = 0; at < len; at += PIECE) {
            out.push_back(byte_view(at == 0 ? label : std::format("{} +{:#x}", label, at), address + (by + at),
                                    std::min(len - at, PIECE), at == 0 ? note : std::string(), shift(host, by + at)));
        }
    };
    for (const Follow* fp : follows) {
        const Follow& f = *fp;
        if (f.pick) {
            const Pick& pick = *f.pick;
            const std::string spec = std::format("heap@{}", f.source);
            const shader::emit::UserData* u = nullptr;
            for (const auto& d : t.host.user_data) {
                if (d.index == pick.user && d.root != RootType::Other) {
                    u = &d;
                    break;
                }
            }
            if (!u) {
                notes.push_back(std::format("{}: the program has no such user data", spec));
                continue;
            }
            const uint64_t v = user_value(on_compute, u->slot, root_code(u->root), u->dword);
            const uint64_t slot = v & pick.slot_mask;
            std::optional<BufferBytes> picked;
            if (heap)
                if (auto handle = heap->handle(uint32_t(slot)))
                    if (auto view = descriptor::descriptor_view(*handle)) picked = buffer_view(*view);
            if (!picked) {
                notes.push_back(std::format("{}: value {:#x}, heap slot {} holds no buffer view", spec, v, slot));
                continue;
            }
            const uint64_t by = ((v >> (pick.shift & 63)) & pick.element_mask) * f.scale;
            const std::string note =
                std::format("value {:#x}: heap slot {}, view {:#x} of {:#x} bytes, from byte {:#x}{}", v, slot,
                            picked->address, picked->len, by, by >= picked->len ? ", past its end" : "");
            pieces(read_views, spec, note, picked->address, picked->host, by, f.len);
            continue;
        }
        std::string spec = std::format("{}@{}.{}", f.target, f.source, f.word);
        if (f.shift != 0) spec += std::format(">>{}", f.shift);
        if (f.mask != uint64_t(UINT32_MAX)) spec += std::format("&{}", f.mask);
        spec += std::format("*{}", f.scale);
        if (f.count != 1) spec += std::format("^{}/{}", f.count, f.stride);
        const Base* source = named(f.source);
        if (!source) {
            notes.push_back(std::format("{}: the program reads no such view", spec));
            continue;
        }
        // None: the heap slot the value names (`slot@`).
        const Base* target = nullptr;
        if (f.target != "slot") {
            target = named(f.target);
            if (!target) {
                notes.push_back(std::format("{}: the program reads no such view", spec));
                continue;
            }
        }
        // Per heap slot named, the elements that name it.
        std::map<uint64_t, std::vector<uint64_t>> slots;
        uint64_t spent = 0;
        uint64_t unreadable = 0;
        for (uint64_t e = 0; e < f.count; e++) {
            const uint64_t at = e * f.stride + f.word * 4;
            const bool past = source->len && at + 4 > *source->len;
            if (past && f.count > 1) {
                notes.push_back(std::format("{}: element {} on is past the source view's end", spec, e));
                break;
            }
            if (f.count == 1 && target) {
                read_views.push_back(byte_view(std::format("{} word {}", f.source, f.word), source->address + at, 4,
                                          past ? "past the view's end" : "", shift(source->host, at)));
            }
            uint8_t bytes[4] = {};
            if (!mirror::read_title(reinterpret_cast<const uint8_t*>(uintptr_t(source->address + at)), bytes, 4)) {
                unreadable += 1;
                continue;
            }
            uint32_t word32 = 0;
            std::memcpy(&word32, bytes, 4);
            const uint64_t word = word32;
            const uint64_t by = ((word >> (f.shift & 63)) & f.mask) * f.scale;
            if (!target) {
                slots[by].push_back(e);
                continue;
            }
            if (spent + f.len > FOLLOW_MOST) {
                notes.push_back(
                    std::format("{}: elements from {} on not read (more than the bytes one follow reads)", spec, e));
                break;
            }
            spent += f.len;
            const std::string note = std::format("word {:#x} -> {:#x} into the view{}", word, by,
                                                 target->len && by >= *target->len ? ", past its end" : "");
            const std::string label = f.count == 1 ? std::format("{}@{}.{}", f.target, f.source, f.word)
                                                   : std::format("{}@{}.{}[{}]", f.target, f.source, f.word, e);
            pieces(read_views, label, note, target->address, target->host, by, f.len);
        }
        if (unreadable > 0)
            notes.push_back(std::format("{}: the source's word is unreadable in {} element(s)", spec, unreadable));
        descriptor::Heap* view_heap = nullptr;
        for (size_t h : heaps) {
            if (h == 0) continue;
            descriptor::Heap& candidate = descriptor::descriptor_heap(reinterpret_cast<const void*>(h));
            if (!candidate.samplers()) {
                view_heap = &candidate;
                break;
            }
        }
        for (const auto& [heap_index, elements] : slots) {
            std::vector<std::string> named_by;
            for (size_t i = 0; i < elements.size() && i < 8; i++) named_by.push_back(std::to_string(elements[i]));
            if (elements.size() > 8) named_by.push_back(std::format("and {} more", elements.size() - 8));
            std::string what;
            if (heap_index > UINT32_MAX) {
                what = "past any heap";
            } else if (!view_heap) {
                what = "no view heap set";
            } else if (descriptor::HostHeap* host = view_heap->host()) {
                what = host->describe_pick(uint32_t(heap_index), view_heap->handle(uint32_t(heap_index)));
            } else {
                what = "the view heap has no host heap";
            }
            std::string joined;
            for (size_t i = 0; i < named_by.size(); i++) {
                if (i != 0) joined += ' ';
                joined += named_by[i];
            }
            notes.push_back(std::format("{}: heap slot {} (named by {} element(s): {}): {}", spec, heap_index,
                                        elements.size(), joined, what));
        }
    }
    return {std::move(notes), std::move(read_views)};
}
#else
std::string State::program_text(std::string_view kind) const {
    const HostPipeline* p = pipeline::pipeline_host_pipeline(reinterpret_cast<const void*>(pipeline));
    if (p) return std::format("{} {}", kind, p->name);
    return std::string(kind);
}
#endif

#ifdef VICIOUS_DIAGNOSTICS
// ---- the device-removed report and the timing run's report

std::string State::op_text(std::string kind, bool c) const {
    const HostPipeline* p = pipeline::pipeline_host_pipeline(reinterpret_cast<const void*>(pipeline));
    if (!p) return kind;
    std::string text = std::format("{} {}", kind, p->name);
    // What it draws into (a dispatch writes through its views below).
    if (!c) {
        auto described = [](size_t t) -> std::optional<std::string> {
            ID3D12Resource* r = host_made_of(t);
            if (!r) return std::nullopt;
            // A live resource.
            const D3D12_RESOURCE_DESC d = r->GetDesc();
            return std::format("{:#x} {}x{} f{}", t, d.Width, d.Height, int32_t(d.Format));
        };
        std::vector<std::string> drawn;
        for (size_t t : targets)
            if (auto d = described(t)) drawn.push_back(*d);
        text += std::format(" targets {} depth {} state [{}]", debug_strings(drawn), debug_option(described(depth)),
                            p->state);
        // The title's scissor and viewport at this draw (the first of each):
        // the title draws what it sees through a portal (a window, from
        // inside a room) under the portal's rectangle, and the listing did
        // not say which draws those are.
        if (!scissors.empty()) {
            const D3D12_RECT& r = scissors.front();
            text += std::format(" scissor [{} {} {} {}]", r.left, r.top, r.right, r.bottom);
        }
        if (!viewports.empty()) {
            const D3D12_VIEWPORT& v = viewports.front();
            text += std::format(" viewport [{} {} {} {} depth {}..{}]", f32_display(v.TopLeftX),
                                f32_display(v.TopLeftY), f32_display(v.Width), f32_display(v.Height),
                                f32_display(v.MinDepth), f32_display(v.MaxDepth));
        }
    }
    descriptor::HostHeap* view_heap =
        heaps[0] != 0 ? descriptor::descriptor_heap(reinterpret_cast<const void*>(heaps[0])).host() : nullptr;
    const auto& roots = roots_ref(c);
    for (const auto& stage : p->stages) {
        const auto& t = stage.translated();
        text += std::format(" | {}:", stage.shader->hash);
        for (const auto& u : t.host.user_data) {
            const uint32_t v = u.root == RootType::Other ? host_word(c, u.other, u.slot, u.dword, nullptr)
                                                         : user_value(c, u.slot, root_code(u.root), u.dword);
            text += std::format(" u{}={:#x}", u.index, v);
            const uint32_t heap_index = u.root == RootType::Table ? v / 32 : v;
            if (view_heap)
                if (auto slot = view_heap->describe_slot(heap_index))
                    text += std::format(" [heap {}: {}]", heap_index, *slot);
        }
        for (const auto* list : {&stage.root_cbvs, &stage.root_srvs, &stage.root_uavs}) {
            for (const auto& [slot, unused] : *list) {
                if (slot >= roots.size() || roots[slot].kind != Root::Kind::View) continue;
                const uint64_t address = roots[slot].a;
                std::string host = "None";
                if (mirror::ShadowRef s = mirror::shadow_find(address, 1))
                    host = std::format("Some(\n    (\n        {:#x},\n        {:#x},\n    ),\n)", s->gpu(address),
                                       s->left(address));
                text += std::format(" root{}={:#x} host {}", slot, address, host);
            }
        }
    }
    text += std::format(" tables {}", debug_strings(reads(c)));
    std::string mem;
    for (const char* place : placements(kind, c)) {
        if (!mem.empty()) mem += ',';
        mem += place;
    }
    text += std::format(" {{mem {}}}", mem);
    // The timing run's slowest programs: everything they bind, said in the
    // report (`copystat::where_wanted`).
    if (vicious_gpu_texture_timing_run() != 0) {
        std::string key(text.size() * 2 + 1, '\0');
        const size_t key_len = vicious_gpu_copystat_where_wanted(reinterpret_cast<const uint8_t*>(text.data()),
                                                                 text.size(), reinterpret_cast<uint8_t*>(key.data()),
                                                                 key.size());
        if (key_len != SIZE_MAX) {
            const std::string where = where_text(kind, c);
            vicious_gpu_copystat_where_note(reinterpret_cast<const uint8_t*>(key.data()), key_len,
                                            reinterpret_cast<const uint8_t*>(where.data()), where.size());
        }
    }
    return text;
}

void State::watch_picks(const HostPipeline& p, bool c) const {
    vicious_gpu_pickwatch w{};
    if (vicious_gpu_pickwatch_wanted(&w) == 0) return;
    if (heaps[0] == 0) return;
    descriptor::Heap& heap = descriptor::descriptor_heap(reinterpret_cast<const void*>(heaps[0]));
    descriptor::HostHeap* host = heap.host();
    if (!host) return;
    const std::string_view watched(reinterpret_cast<const char*>(w.hash), w.hash_len);
    const auto& roots = roots_ref(c);
    // The view the listing names `s<slot>+<dword>`.
    auto named = [&](uint32_t slot, uint32_t dword) -> std::optional<View> {
        if (slot >= roots.size() || roots[slot].kind != Root::Kind::Table) return std::nullopt;
        return descriptor::descriptor_view(roots[slot].a + uint64_t(dword) * 4);
    };
    for (const auto& stage : p.stages) {
        const std::string& program = stage.shader->hash;
        if (!program.starts_with(watched)) continue;
        const auto& t = stage.translated();
        const shader::emit::UserData* u = nullptr;
        for (const auto& d : t.host.user_data) {
            if (d.index == w.user) {
                u = &d;
                break;
            }
        }
        if (!u) continue;
        const uint32_t offset = u->root == RootType::Other ? host_word(c, u->other, u->slot, u->dword, nullptr)
                                                           : user_value(c, u->slot, root_code(u->root), u->dword);
        const auto heap_view = named(w.heap_slot, w.heap_dword);
        if (!heap_view || heap_view->kind != ViewKind::Placed) continue;
        const uint64_t table = heap_view->placed_address() + uint64_t(offset);
        for (size_t i = 0; i < w.offsets_n; i++) {
            const uint32_t at = w.offsets[i];
            const auto slot = peek<uint32_t>(table + at);
            if (!slot) continue;
            const auto handle = heap.handle(*slot);
            const auto [made, kept, title, ready] = host->pick_key(*slot, handle);
            if (vicious_gpu_pickwatch_pick_changed(table, at, *slot, made, kept, title, ready) != 0) {
                const std::string holds = host->describe_pick(*slot, handle);
                vicious_gpu_pickwatch_say_pick(reinterpret_cast<const uint8_t*>(program.data()), program.size(),
                                                    table, at, *slot, reinterpret_cast<const uint8_t*>(holds.data()),
                                                    holds.size());
            }
        }
        // The floats' view: constants, or a buffer view (the glass reads them
        // from the first record of a buffer view of its draw).
        std::optional<uint64_t> floats_at;
        if (w.has_constants != 0) {
            if (auto view = named(w.constants_slot, w.constants_dword)) {
                std::optional<uint64_t> address;
                if (view->kind == ViewKind::Constant)
                    address = view->a;
                else if (auto range = descriptor::host_buffer_range(*view))
                    address = range->first;
                if (address) floats_at = *address + uint64_t(w.constants_byte);
            }
        }
        if (floats_at) {
            if (auto values = peek<std::array<float, 4>>(*floats_at))
                vicious_gpu_pickwatch_floats(reinterpret_cast<const uint8_t*>(program.data()), program.size(),
                                                  table, values->data());
        }
    }
}

std::optional<std::string> State::strides_heap() const {
    for (size_t h : heaps) {
        if (h == 0) continue;
        descriptor::Heap& heap = descriptor::descriptor_heap(reinterpret_cast<const void*>(h));
        if (heap.samplers()) continue;
        descriptor::HostHeap* host = heap.host();
        if (!host) return std::nullopt;
        ID3D12Resource* strides = host->strides_resource();
        if (!strides) return std::nullopt;
        return heap_kind(strides);
    }
    return std::nullopt;
}

std::string State::where_text(std::string_view kind, bool c) const {
    const HostPipeline* p = pipeline::pipeline_host_pipeline(reinterpret_cast<const void*>(pipeline));
    if (!p) return std::format("{}: no host pipeline", kind);
    auto copy = [](mirror::Shadow* s) {
        return std::format("copy {:#x}+{:#x} {} {}{}", s->start, s->len, s->placement(), heap_kind(s->buffer.get()),
                           s->writes_pending() ? " (shader writes pending)" : "");
    };
    auto texture = [](size_t r) -> std::optional<std::string> {
        ID3D12Resource* t = host_made_of(r);
        if (!t) return std::nullopt;
        // A live resource.
        const D3D12_RESOURCE_DESC d = t->GetDesc();
        return std::format("texture dim {} {}x{}x{} mips {} f{} {}", int32_t(d.Dimension), d.Width, d.Height,
                           d.DepthOrArraySize, d.MipLevels, int32_t(d.Format), heap_kind(t));
    };
    const auto& roots = roots_ref(c);
    std::string text = std::format("{} {}", kind, p->name);
    for (const auto& stage : p->stages) {
        const auto& t = stage.translated();
        text += std::format(" | {}: stores {} stores-by-address {}", stage.shader->hash, t.stores, t.stores_by_address);
        const auto& root_srvs = t.host.root_srvs;
        if (std::find(root_srvs.begin(), root_srvs.end(), emit::SLOT_MEMORY) != root_srvs.end())
            text += std::format("; reads title memory by address: {}", mirror::byaddr_where_text());
        if (std::find(root_srvs.begin(), root_srvs.end(), emit::SLOT_STRIDES) != root_srvs.end())
            text += std::format(
                "; picks buffers from the view heap by index (any buffer view of the heap; not listed), stride "
                "table {}",
                strides_heap().value_or("none"));
        const std::pair<const std::vector<std::pair<uint8_t, uint32_t>>*, const char*> root_views[] = {
            {&stage.root_cbvs, "cbv"}, {&stage.root_srvs, "srv"}, {&stage.root_uavs, "uav (written)"}};
        for (const auto& [root_list, what] : root_views) {
            for (const auto& [slot, unused] : *root_list) {
                if (slot >= emit::sites::SLOT_RTAS) continue;
                if (slot < roots.size() && roots[slot].kind == Root::Kind::View) {
                    const uint64_t address = roots[slot].a;
                    const uint64_t size = roots[slot].b;
                    mirror::ShadowRef s = mirror::shadow_find(address, 1);
                    const std::string host = s ? copy(s.get()) : "no copy";
                    text += std::format("; root {} {} {:#x} size {:#x}: {}", slot, what, address, size, host);
                } else {
                    text += std::format("; root {} {} not set", slot, what);
                }
            }
        }
        for (const auto& u : t.used) {
            if (u.root != pipeline::ROOT_TABLE || u.kind == used_kind::SAMPLER) continue;
            if (u.slot >= roots.size() || roots[u.slot].kind != Root::Kind::Table) {
                text += std::format("; table {}+{} {} not set", u.slot, u.table_offset_dwords, kind_name(u.kind));
                continue;
            }
            const uint64_t table = roots[u.slot].a;
            const auto view = descriptor::descriptor_view(table + uint64_t(u.table_offset_dwords) * 4);
            std::string what;
            if (!view) {
                what = "no view";
            } else if (view->kind == ViewKind::Constant) {
                what = std::format("constants {:#x} size {:#x} (scratch: up)", view->a, view->constant_size());
            } else if (auto found = descriptor::host_buffer_copy_by(*view)) {
                what = std::format("buffer {:#x} size {:#x}: {}", found->at, found->len, copy(found->copy.get()));
            } else if (view->kind == ViewKind::Shader || view->kind == ViewKind::Unordered) {
                auto t_text = texture(size_t(view->a));
                what = t_text ? *t_text : describe(&*view);
            } else {
                what = describe(&*view);
            }
            const bool written = view && (view->kind == ViewKind::Unordered ||
                                          (view->kind == ViewKind::Placed && view->placed_unordered()));
            text += std::format("; table {}+{} {}{}: {}", u.slot, u.table_offset_dwords, kind_name(u.kind),
                                written ? " (written)" : "", what);
        }
    }
    if (!c) {
        for (size_t slot = 0; slot < vertex.size(); slot++) {
            const uint64_t address = vertex[slot].address;
            const uint32_t size = vertex[slot].size;
            if ((p->slots & 1u << slot) != 0 && address != 0) {
                mirror::ShadowRef s = mirror::shadow_find(address, std::max<uint32_t>(size, 1));
                const std::string host = s ? copy(s.get()) : "no copy";
                text += std::format("; vertex {} {:#x} size {:#x}: {}", slot, address, size, host);
            }
        }
        if (kind.starts_with("indexed")) {
            const uint64_t address = index.address;
            const uint32_t size = index.size;
            mirror::ShadowRef s = mirror::shadow_find(address, std::max<uint32_t>(size, 1));
            const std::string host = s ? copy(s.get()) : "no copy";
            text += std::format("; index {:#x} size {:#x}: {}", address, size, host);
        }
        for (size_t t : targets)
            if (auto d = texture(t)) text += std::format("; target {}", *d);
        if (auto d = texture(depth)) text += std::format("; depth {}", *d);
    }
    return text;
}

std::vector<const char*> State::placements(std::string_view kind, bool c) const {
    std::vector<const char*> out;
    auto add = [&](const char* what) {
        if (std::none_of(out.begin(), out.end(), [&](const char* o) { return std::strcmp(o, what) == 0; }))
            out.push_back(what);
    };
    const HostPipeline* p = pipeline::pipeline_host_pipeline(reinterpret_cast<const void*>(pipeline));
    if (!p) return {};
    const auto& roots = roots_ref(c);
    for (const auto& stage : p->stages) {
        // Our own buffers of a program that reads title memory by address or
        // picks buffers from the heap by index.
        const auto& host = stage.translated().host;
        if (std::find(host.root_srvs.begin(), host.root_srvs.end(), emit::SLOT_MEMORY) != host.root_srvs.end()) {
            if (const auto in_pc = mirror::byaddr_directory_in_pc()) add(*in_pc ? "dir-pc" : "dir-card");
        }
        if (std::find(host.root_uavs.begin(), host.root_uavs.end(), emit::SLOT_FAULTS) != host.root_uavs.end())
            add("faults-pc");
        if (std::find(host.root_srvs.begin(), host.root_srvs.end(), emit::SLOT_STRIDES) != host.root_srvs.end()) {
            const auto strides = strides_heap();
            if (strides && strides->find("PC memory") != std::string::npos) add("strides-pc");
        }
        for (const auto* list : {&stage.root_cbvs, &stage.root_srvs, &stage.root_uavs}) {
            for (const auto& [slot, unused] : *list) {
                if (slot >= roots.size() || roots[slot].kind != Root::Kind::View) continue;
                if (mirror::ShadowRef s = mirror::shadow_find(roots[slot].a, 1)) add(s->placement());
            }
        }
        for (const auto& u : stage.translated().used) {
            if (u.root != pipeline::ROOT_TABLE || u.kind == used_kind::SAMPLER) continue;
            if (u.slot >= roots.size() || roots[u.slot].kind != Root::Kind::Table) continue;
            const auto view = descriptor::descriptor_view(roots[u.slot].a + uint64_t(u.table_offset_dwords) * 4);
            if (!view) continue;
            if (view->kind == ViewKind::Constant) {
                add("up");
            } else if (auto found = descriptor::host_buffer_copy_by(*view)) {
                add(found->copy->placement());
            }
        }
    }
    if (!c) {
        for (size_t slot = 0; slot < vertex.size(); slot++) {
            const uint64_t address = vertex[slot].address;
            const uint32_t size = vertex[slot].size;
            if ((p->slots & 1u << slot) != 0 && address != 0)
                if (mirror::ShadowRef s = mirror::shadow_find(address, std::max<uint32_t>(size, 1)))
                    add(s->placement());
        }
        if (kind.starts_with("indexed")) {
            const uint64_t address = index.address;
            const uint32_t size = index.size;
            if (mirror::ShadowRef s = mirror::shadow_find(address, std::max<uint32_t>(size, 1))) add(s->placement());
        }
    }
    return out;
}
#endif

}  // namespace vicious::gpu::draw
