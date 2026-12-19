// The lowering's exports: pixel colors and depth, vertex positions, clip and
// cull distances and parameters, a mesh lane's vertex, primitive and indices
// (see lower.h).
#include <algorithm>
#include <cstdlib>
#include <set>
#include <string>
#include <tuple>

#include "shader/emit/env.h"
#include "shader/emit/lower.h"

namespace vicious::shader::emit {

using io::TargetKind;

// The bits of each corner's index in a mesh `exp prim` dword (bits 9 of each
// 10 an edge flag with `VICIOUS_MESH_EDGE_FLAGS=1`).
uint32_t corner_index_mask() {
    static const bool on = [] {
        const auto v = env_var("VICIOUS_MESH_EDGE_FLAGS");
        return v && *v == "1";
    }();
    return on ? 0x1FF : 0x3FF;
}

// The output element of each hardware color export slot (mrt0-7) of a pixel
// program. The full-width export patches can number the exports densely
// across the render targets CB_SHADER_MASK enables (a nonzero nibble each):
// mrt1 then the second enabled target, which need not be target 1. Decided
// for the whole program, as a compact slot can itself be a valid row: the
// compact numbering is taken only when the exports cover exactly mrt0 to
// mrtN-1 for the N enabled targets. A program that exports part of its
// enabled targets (the mask enables rows 0 and 2, only mrt0 is written)
// keeps the direct numbering: such slots fit either, and the direct one is
// what every program had before, so an unclear program translates as it
// did. Direct: slot n is the first color output of row n.
std::array<std::optional<size_t>, 8> color_outputs(const native::StageIo& io, const std::vector<SigElement>& outputs,
                                                   const std::vector<io::Export>& exports) {
    std::array<std::optional<size_t>, 8> direct{};
    const auto* ps = std::get_if<native::PsIo>(&io);
    for (size_t id = 0; id < outputs.size(); ++id)
        if (outputs[id].kind == 16 && outputs[id].row && *outputs[id].row <= 7 && !direct[*outputs[id].row])
            direct[*outputs[id].row] = id;
    if (!ps) return direct;
    std::array<std::optional<size_t>, 8> compact{};
    size_t count = 0;
    for (size_t row = 0; row < 8; ++row) {
        if (((ps->cb_shader_mask >> (4 * row)) & 0xf) == 0) continue;
        if (!direct[row]) return direct;
        compact[count++] = direct[row];
    }
    uint32_t slots = 0;
    for (const io::Export& e : exports)
        if (e.target.kind == TargetKind::Color && e.target.n <= 7) slots |= 1u << e.target.n;
    return slots == (1u << count) - 1 ? compact : direct;
}

void Lower::export_(size_t b, size_t i) {
    const auto found_export = exports.find(Site{b, i});
    if (found_export == exports.end()) throw Refused{"an export I/O raising did not see"};
    const io::Export& e = *found_export->second;
    if (e.compressed) throw Refused{"a compressed export"};
    const std::optional<V> g0 = guard(b, i);
    const bool mesh = s.mesh.has_value();
    const size_t c = cur;
    if (g0 && !mesh) {
        // Also a pixel's export before its last one under the EXEC of the last one: the
        // lanes outside that EXEC are discarded, which the last one does as well (killed
        // lanes that went on with their quad get to them).
        auto before_done = [&] {
            for (size_t k = i + 1; k < x.p.blocks[b].insts.size(); ++k) {
                const auto d = exports.find(Site{b, k});
                if (d != exports.end() && d->second->done && x.st.guards[b][k] == x.st.guards[b][i]) return true;
            }
            return false;
        };
        if (!(s.pixel && (e.done || before_done()))) throw Refused{"a conditional export"};
        const V t = s.m.bool_(true);
        const V kill = s.m.bin(c, Bin::Xor, *g0, t);
        s.op(c, "discard", Attr::NoUnwind, s.t.void_, 82, {kill});
    }
    if (mesh && e.target.kind == TargetKind::Primitive) {
        emit_indices(e, g0);
        return;
    }
    // The 2020 compiler leaves a mesh program's first entry zeroed (usage
    // "position"): its row is the one no other entry names. (Usage::Other(0)
    // is the raw 0.)
    auto param_row = [&](io::Usage usage, uint8_t row) -> std::optional<uint8_t> {
        if (usage == 0 && mesh) return unnamed_row();
        return row;
    };
    // (output element, channel) per exported channel; per-primitive outputs
    // are elements of `prims`.
    std::vector<std::tuple<size_t, uint8_t, Value, std::optional<bool>>> stores;
    const bool primitive = e.target.kind == TargetKind::PrimitiveParam;
    const std::vector<SigElement>& outputs = primitive ? s.prims : s.outputs;
    auto by_kind = [&](uint8_t kind) -> std::optional<size_t> {
        for (size_t id = 0; id < outputs.size(); ++id)
            if (outputs[id].kind == kind) return id;
        return std::nullopt;
    };
    // 16-bit vertex outputs: the halves each dword carries, as (output
    // element, channel, high half) per channel.
    std::optional<std::pair<uint8_t, std::pair<bool, std::optional<uint8_t>>>> half_row;
    if (e.target.kind == TargetKind::Param) {
        if (const auto r = param_row(e.target.usage, e.target.row)) {
            const auto h = half_outputs_.find(*r);
            if (h != half_outputs_.end()) half_row = std::pair{*r, h->second};
        }
    }
    if (half_row) {
        const uint8_t row = half_row->first;
        const bool pack2 = half_row->second.first;
        std::vector<Pack> packs;
        for (const auto& [r, h] : half_outputs_)
            if (h.first) packs.emplace_back(r, h.second);
        for (uint8_t ch = 0; ch < 4; ++ch) {
            const Value value = e.values[ch];
            if (value == ir::kNone) continue;
            for (const bool high : {false, true}) {
                const uint8_t h = uint8_t(2 * ch + uint8_t(high));
                std::optional<std::pair<uint8_t, uint8_t>> src;
                if (pack2) src = packed_half(outputs, packs, row, h);
                else if (!high) src = std::pair{row, ch};
                std::optional<size_t> found;
                if (src) {
                    const auto [r, col] = *src;
                    for (size_t id = 0; id < outputs.size(); ++id) {
                        const auto& o = outputs[id];
                        if (o.row == std::optional<uint32_t>{r} && col >= o.col && col < o.col + o.cols) {
                            found = id;
                            break;
                        }
                    }
                }
                if (found) {
                    const uint8_t col = uint8_t(src->second - outputs[*found].col);
                    stores.emplace_back(*found, col, value, std::optional<bool>{high});
                }
            }
        }
    }
    for (uint8_t ch = 0; ch < 4; ++ch) {
        const Value value = e.values[ch];
        if (value == ir::kNone) continue;
        if (half_row) break;
        std::optional<std::pair<size_t, uint8_t>> found;
        switch (e.target.kind) {
        case TargetKind::Color: {
            // VICIOUS_COMPACT_COLOR_EXPORTS: the slot's output (color_outputs).
            if (compact_color_exports_on()) {
                if (e.target.n < color_outputs_.size() && color_outputs_[e.target.n])
                    found = std::pair{*color_outputs_[e.target.n], ch};
                break;
            }
            for (size_t id = 0; id < outputs.size(); ++id)
                if (outputs[id].kind == 16 && outputs[id].row == std::optional<uint32_t>{e.target.n}) {
                    found = std::pair{id, ch};
                    break;
                }
            break;
        }
        case TargetKind::Position:
            if (e.target.n == 0) {
                if (const auto id = by_kind(3)) found = std::pair{*id, ch};
            } else if (e.target.n <= 2) {
                // shortcut: without the misc vector (point size, render target
                // or viewport index) pos1 and pos2 carry the clip then cull
                // distances, in semantic order.
                for (const auto& o : outputs)
                    if (o.kind == 4 || o.kind == 5) throw Refused{"render-target or viewport index exports"};
                std::vector<size_t> dists;
                for (size_t k = 0; k < outputs.size(); ++k)
                    if (outputs[k].kind == 6 || outputs[k].kind == 7) dists.push_back(k);
                std::stable_sort(dists.begin(), dists.end(), [&](size_t a, size_t z) {
                    return std::pair{outputs[a].kind, outputs[a].index} < std::pair{outputs[z].kind, outputs[z].index};
                });
                std::vector<std::pair<size_t, uint8_t>> flat;
                for (size_t k : dists)
                    for (uint8_t col = 0; col < outputs[k].cols; ++col) flat.emplace_back(k, col);
                // Channels past the distances the signature declares are ones
                // the clipper does not enable (`PA_CL_VS_OUT_CNTL`).
                const size_t k = size_t(e.target.n - 1) * 4 + ch;
                if (k < flat.size()) found = flat[k];
            } else {
                throw Refused{"clip, cull or point-size exports"};
            }
            break;
        case TargetKind::Depth: {
            std::optional<size_t> id;
            if (ch == 0) {
                id = by_kind(17);
                if (!id) id = by_kind(18);
                if (!id) id = by_kind(19);
            } else if (ch == 1) {
                id = by_kind(20);
            } else if (ch == 2) {
                id = by_kind(14);
            }
            if (id) found = std::pair{*id, uint8_t(0)};
            break;
        }
        case TargetKind::Param:
        case TargetKind::PrimitiveParam: {
            const auto row = param_row(e.target.usage, e.target.row);
            for (size_t id = 0; id < outputs.size(); ++id) {
                const auto& o = outputs[id];
                if (row && o.row == std::optional<uint32_t>{*row} && ch >= o.col && ch < o.col + o.cols) {
                    found = std::pair{id, uint8_t(ch - o.col)};
                    break;
                }
            }
            break;
        }
        case TargetKind::Null:
        case TargetKind::Unread:
            break;
        case TargetKind::Primitive:
            throw Refused{"a primitive export"};
        }
        if (found) stores.emplace_back(found->first, found->second, value, std::nullopt);
    }
    auto elements = [&]() -> std::vector<SigElement>& { return primitive ? s.prims : s.outputs; };
    for (const auto& st_ : stores)
        if (!std::get<3>(st_) && elements()[std::get<0>(st_)].half)
            throw Refused{"a 16-bit output the stage data does not mark"};
    // A mesh lane writes its own vertex or primitive, where it exports.
    std::optional<std::pair<size_t, size_t>> at;
    if (mesh) {
        const V flat = mesh_thread();
        uint32_t limit = 0;
        if (s.mesh) limit = primitive ? s.mesh->max_primitives : s.mesh->max_vertices;
        const uint32_t threads = s.threads ? (*s.threads)[0] : UINT32_MAX;
        std::optional<V> mesh_guard;
        if (limit > 0 && threads > limit) {
            const V lim = s.m.i32(limit);
            const V in_bounds = s.m.cmp(cur, pred::IULT, flat, lim);
            if (g0) mesh_guard = s.m.bin(cur, Bin::And, *g0, in_bounds);
            else mesh_guard = in_bounds;
        } else {
            mesh_guard = g0;
        }
        // `VICIOUS_MESH_EXACT=1`: a lane at or past the program's own count
        // writes nothing (a write past the count is undefined on the host).
        if (mesh_counts && mesh_mode == meshexact::MeshExact::Live) {
            const auto [v, p] = *mesh_counts;
            const V inside = s.m.cmp(cur, pred::IULT, flat, primitive ? p : v);
            if (mesh_guard) mesh_guard = s.m.bin(cur, Bin::And, *mesh_guard, inside);
            else mesh_guard = inside;
        }
        at = begin_guarded(mesh_guard);
        if (e.target.kind == TargetKind::Position && e.target.n == 0) mesh_check_vertex(flat);
    }
    std::string_view name;
    uint32_t opcode;
    if (!mesh) name = "storeOutput", opcode = 5;
    else if (!primitive) name = "storeVertexOutput", opcode = 171;
    else name = "storePrimitiveOutput", opcode = 172;
    const bool colour = e.target.kind == TargetKind::Color;
    for (const auto& [id, col, value, half] : stores) {
        V xv = i32_of(value);
        if (half) {
            // An f16 half, declared a 32-bit float on the host.
            const size_t c2 = cur;
            if (*half) {
                const V k16 = s.m.i32(16);
                xv = s.m.bin(c2, Bin::LShr, xv, k16);
            }
            const Ty f32t = s.t.f32;
            V f = s.op(c2, "legacyF16ToF32", Attr::ReadNone, f32t, 131, {xv});
            // Hydrogen phase 8.7i: a colour's NaN scrubbed (VICIOUS_NAN_SCRUB).
            if (colour) f = nan_scrub_colour(f);
            xv = as_int(f);
        }
        SigElement& el = elements()[id];
        el.usage = uint8_t(el.usage | (1u << col));
        const uint8_t comp = el.comp;
        std::string_view suffix;
        V out;
        if (comp == 9 && half) {
            suffix = ".f32";
            out = as_float(xv);
        } else if (comp == 9) {
            const auto fl = floats.find(value);
            if (fl != floats.end()) out = fl->second;
            else out = as_float(xv);
            // Hydrogen phase 8.7i: a colour's NaN scrubbed (VICIOUS_NAN_SCRUB).
            if (colour) out = nan_scrub_colour(out);
            suffix = ".f32";
        } else {
            suffix = ".i32";
            out = xv;
        }
        std::vector<V> args;
        args.push_back(s.m.i32(uint32_t(id)));
        args.push_back(s.m.i32(0));
        args.push_back(s.m.i8(col));
        args.push_back(out);
        if (mesh) {
            const V t = mesh_thread();
            args.push_back(t);
        }
        const Ty void_t = s.t.void_;
        s.op(cur, std::string(name) + std::string(suffix), Attr::NoUnwind, void_t, opcode, args);
        if (mesh) mesh_wrote(uint8_t(primitive));
    }
    end_guarded(at, {});
}

// Mesh: `exp prim` as the lane's primitive. Bit 31 culls it (all indices 0:
// no area).
void Lower::emit_indices(const io::Export& e, std::optional<V> g) {
    const Value v = e.values[0];
    if (v == ir::kNone) throw Refused{"a primitive export without its indices"};
    const V xv = i32_of(v);
    const V flat = mesh_thread();
    std::optional<V> gd = g;
    if (s.mesh) {
        const uint32_t threads = s.threads ? (*s.threads)[0] : UINT32_MAX;
        if (threads > s.mesh->max_primitives) {
            const V p = s.m.i32(s.mesh->max_primitives);
            const V in_bounds = s.m.cmp(cur, pred::IULT, flat, p);
            if (g) gd = s.m.bin(cur, Bin::And, *g, in_bounds);
            else gd = in_bounds;
        }
    }
    // `VICIOUS_MESH_EXACT=1`: a lane at or past the program's own primitive
    // count writes none.
    if (mesh_counts && mesh_mode == meshexact::MeshExact::Live) {
        const V p = mesh_counts->second;
        const V inside = s.m.cmp(cur, pred::IULT, flat, p);
        if (gd) gd = s.m.bin(cur, Bin::And, *gd, inside);
        else gd = inside;
    }
    const auto at = begin_guarded(gd);
    size_t c = cur;
    const V z = s.m.i32(0);
    V culled = s.m.cmp(c, pred::SLT, xv, z);
    // A primitive that names a vertex past the declared count, or one no
    // lane writes (lane n writes vertex n alone), is culled too: the host
    // would read a vertex nothing set, at any position.
    std::optional<uint32_t> written;
    if (s.mesh) written = std::min(s.mesh->max_vertices, s.threads ? (*s.threads)[0] : UINT32_MAX);
    std::array<V, 3> indices{z, z, z};
    for (uint32_t k = 0; k < 3; ++k) {
        const V shift = s.m.i32(10 * k);
        const V mask = s.m.i32(corner_index_mask());
        V i = s.m.bin(c, Bin::LShr, xv, shift);
        i = s.m.bin(c, Bin::And, i, mask);
        if (written) {
            const V n = s.m.i32(*written);
            const V past = s.m.cmp(c, pred::IUGE, i, n);
            culled = s.m.bin(c, Bin::Or, culled, past);
        }
        indices[k] = i;
    }
    // `VICIOUS_MESH_EXACT`: a primitive naming a vertex at or past the
    // program's own vertex count is culled (live), or counted (verify).
    culled = mesh_check_primitive(flat, culled, indices);
    c = cur;
    std::vector<V> args{flat};
    for (const V i : indices) {
        const V picked = s.m.select(c, culled, z, i);
        args.push_back(picked);
    }
    const Ty void_t = s.t.void_;
    s.op(c, "emitIndices", Attr::NoUnwind, void_t, 169, args);
    mesh_wrote(2);
    end_guarded(at, {});
}

// The per-vertex arbitrary row no mesh output entry names but one (the 2020
// compiler's zeroed entry).
std::optional<uint8_t> Lower::unnamed_row() const {
    const auto* ms = std::get_if<native::MeshIo>(&x.native.io);
    if (!ms) return std::nullopt;
    const native::Usage other0{native::Usage::Other, 0};
    auto named = [&](uint32_t r) {
        for (const auto& o : ms->outputs)
            if ((o.param & 0x80) == 0 && o.usage != other0 && uint32_t(o.row) == r) return true;
        return false;
    };
    std::set<uint32_t> free;
    for (const auto& o : s.outputs)
        if (o.kind == 0 && o.row && !named(*o.row)) free.insert(*o.row);
    if (free.size() != 1) return std::nullopt;
    const uint32_t r = *free.begin();
    if (r > 0xFF) return std::nullopt;
    return uint8_t(r);
}

}  // namespace vicious::shader::emit
