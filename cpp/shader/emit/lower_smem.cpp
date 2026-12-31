// The lowering's scalar memory reads: constant buffers, descriptors read as
// data, loads from the code, and the heap indices, handles, strides and
// shifts of descriptors (see lower.h).
#include <algorithm>
#include <bit>
#include <unordered_map>

#include "shader/emit/env.h"
#include "shader/emit/lower.h"
#include "shader/emit/notes.h"
#include "shader/spill/spill.h"

namespace vicious::shader::emit {

using ir::Operand;
using resource::RootType;
using resource::Source;
using SK = resource::SourceKind;
using native::ResourceKind;

namespace {

// A constant view's rows of 16 bytes on the host: 64 KiB.
constexpr uint32_t CONSTANT_ROWS = 4096;

const resource::RootParam* layout_at(const native::NativeProgram& n, size_t param) {
    return param < n.layout.size() ? &n.layout[param] : nullptr;
}

bool null_soffset(const Operand& o) { return !ir::present(o) || (is_scalar(o) && o.a == NULL_); }

std::optional<uint32_t> load_count(std::string_view rest) {
    if (rest.empty()) return 1;
    if (rest == "x2") return 2;
    if (rest == "x4") return 4;
    if (rest == "x8") return 8;
    if (rest == "x16") return 16;
    return std::nullopt;
}

bool same_address(const resource::Address& a, const resource::Address& b) {
    return a.param == b.param && a.offset == b.offset && a.dynamic == b.dynamic;
}

bool has_load(const std::vector<Site>& loads, Site s) { return std::find(loads.begin(), loads.end(), s) != loads.end(); }

// Puts `cur` back around a call that may refuse.
struct CurBack {
    size_t& at;
    size_t was;
    ~CurBack() { at = was; }
};

}  // namespace

// Source's equality (every field, args deep).
bool same_source(const Source& a, const Source& b) {
    if (a.kind != b.kind || a.load != b.load || a.first != b.first || !same_address(a.address, b.address) ||
        a.bits != b.bits || a.words[0] != b.words[0] || a.words[1] != b.words[1] || a.constant != b.constant ||
        a.block != b.block || a.value != b.value || a.some != b.some || a.args.size() != b.args.size())
        return false;
    for (size_t k = 0; k < a.args.size(); ++k)
        if (!same_source(a.args[k], b.args[k])) return false;
    return true;
}

void Lower::smem(const ir::Inst& in, Site site) {
    const auto& f = in.fields;
    const std::string_view name = in.name;
    if (const auto a = scalar.find(site); a != scalar.end() && a->second.param == resource::kCode) {
        code_smem(in, a->second);
        return;
    }
    if (const auto a = scalar.find(site); a != scalar.end() && a->second.param == resource::kMemory) {
        memory_smem(in);
        return;
    }
    if (!ir::starts(name, "s_buffer_load_dword")) {
        descriptor_data(in, site);
        return;
    }
    const auto cnt = load_count(name.substr(19));
    if (!cnt) throw Refused{"a scalar buffer load"};
    const uint32_t count = *cnt;
    if (!is_scalar(f.data)) throw Refused{"a scalar buffer load"};
    const uint8_t code = f.data.a;
    const auto d = descriptors.find({site, false});
    if (d == descriptors.end()) throw Refused{"an untracked descriptor"};
    const Source& src = *d->second;
    const native::UsedResource* kind = used_kind(src);
    const size_t c = cur;
    const auto [base, extra] = built_offset(src);
    const int32_t offset = int32_t(uint32_t(f.offset) + base);
    V addr = s.m.i32(uint32_t(offset));
    if (extra) addr = s.m.bin(c, Bin::Add, addr, *extra);
    if (!null_soffset(f.soffset)) {
        const V so = operand(in, f.soffset);
        addr = s.m.bin(c, Bin::Add, addr, so);
    }
    if (src.kind == SK::Built && src.address.param == resource::kCode) {
        for (uint32_t k = 0; k < count; ++k) {
            const V off = s.m.i32(4 * k);
            const V a = s.m.bin(c, Bin::Add, addr, off);
            const V xv = code_dword(a);
            write(in, ir::S(code + k), xv, std::nullopt);
        }
        return;
    }
    std::optional<V> picked;
    if (!kind) picked = slot_stride(src);
    if (picked) {
        const V stride = *picked;
        const V zero = s.m.i32(0);
        const V is_buffer = s.m.cmp(cur, pred::NE, stride, zero);
        // A raw view on one side of the branch, a constant view on the other.
        const size_t head = cur, other = s.m.new_block(), join = s.m.new_block();
        cur = s.m.new_block();
        s.m.terminate(head, Term::cond_br(is_buffer, cur, other));
        const V h = handle(src, false, {11, 0});
        const auto shift = view_shift(src);
        std::vector<V> raw;
        for (uint32_t k = 0; k < count; ++k) {
            const size_t b = cur;
            const V off = s.m.i32(4 * k);
            V a = s.m.bin(b, Bin::Add, addr, off);
            if (shift) a = shifted(a, *shift);
            const V mask = s.m.i8(1);
            const V u = s.m.undef(s.t.i32);
            const V al = s.m.i32(4);
            const V r = s.op(b, "rawBufferLoad.f32", Attr::ReadOnly, s.t.res_ret, 139, {h, a, u, mask, al});
            V xv = s.m.extract(b, r, 0);
            xv = as_int(xv);
            raw.push_back(xv);
        }
        const size_t raw_end = std::exchange(cur, other);
        s.m.terminate(raw_end, Term::br(join));
        const V h2 = handle(src, false, {13, 0x10000});
        std::vector<V> both;
        for (uint32_t k = 0; k < count; ++k) {
            const V a = s.m.bin(cur, Bin::Add, addr, s.m.i32(4 * k));
            const V xv = cbuffer_dword(h2, a);
            const V phi = s.m.phi(join, s.t.i32);
            s.m.set_phi(phi, {{raw[k], raw_end}, {xv, cur}});
            both.push_back(phi);
        }
        s.m.terminate(cur, Term::br(join));
        cur = join;
        for (size_t k = 0; k < both.size(); ++k) write(in, ir::S(code + uint8_t(k)), both[k], std::nullopt);
        return;
    }
    if (kind && kind->kind.kind == ResourceKind::Srv) {
        // The console's range check gives zero for the bytes past the
        // title's view; the whole-heap form of a table entry (BYTES_IN_HEAP)
        // keeps the view's start but not its end. For the programs
        // by_hash's bounded_scalar_reads names (the decoration blur reads
        // seven weight pairs, by a count from its constants, from a view of
        // two), a read at an offset the code computes takes its entry as a
        // slot alone: the host binds a raw view with the title's bounds, and
        // D3D12 gives zero past it, also for single dwords of a wider load
        // across its end. A read at an offset fixed in the code keeps the
        // heap form, as does every other program.
        if (by_hash::current_lowering().bounded_scalar_reads && addr.kind != V::Const) note_slot(src);
        const auto straight = direct_buffer(src);
        const V h = straight ? *straight : handle(src, false, {11, 0});
        const auto shift = straight ? std::nullopt : view_shift(src);
        for (uint32_t k = 0; k < count; ++k) {
            const V off = s.m.i32(4 * k);
            V a = s.m.bin(c, Bin::Add, addr, off);
            if (shift) a = shifted(a, *shift);
            const V mask = s.m.i8(1);
            const V u = s.m.undef(s.t.i32);
            const V al = s.m.i32(4);
            const V r = s.op(c, "rawBufferLoad.f32", Attr::ReadOnly, s.t.res_ret, 139, {h, a, u, mask, al});
            V xv = s.m.extract(c, r, 0);
            xv = as_int(xv);
            write(in, ir::S(code + k), xv, std::nullopt);
        }
        return;
    }
    std::optional<uint32_t> constant;
    if (addr.kind == V::Const && null_soffset(f.soffset) && !extra) constant = uint32_t(offset);
    if (const auto* at = constant ? direct_at(src, false) : nullptr;
        at && uint64_t(*constant) + 4ull * count <= at->end) {
        note_constants(src, *constant + 4 * count);
        const auto [h, first] = s.table_cbv_handle(at->reg);
        std::unordered_map<uint32_t, V> rows;
        for (uint32_t k = 0; k < count; ++k) {
            const uint32_t byte = *constant + 4 * k;
            V row;
            if (const auto it = rows.find(byte >> 4); it != rows.end()) {
                row = it->second;
            } else {
                const V n = s.m.i32(byte >> 4);
                const V ri = s.m.bin(c, Bin::Add, first, n);
                row = s.op(c, "cbufferLoadLegacy.i32", Attr::ReadOnly, s.t.cbuf_ret, 59, {h, ri});
                rows[byte >> 4] = row;
            }
            const V xv = s.m.extract(c, row, (byte >> 2) & 3);
            write(in, ir::S(code + k), xv, std::nullopt);
        }
        return;
    }
    if (const auto tc = table_constants(src)) {
        const auto [h, at] = *tc;
        std::optional<uint32_t> end;
        if (constant) {
            const uint64_t e = uint64_t(*constant) + 4ull * count;
            end = e > UINT32_MAX ? UINT32_MAX : uint32_t(e);
        }
        note_constants(src, end);
        std::unordered_map<uint32_t, V> rows;
        for (uint32_t k = 0; k < count; ++k) {
            V xv;
            if (constant) {
                const uint32_t byte = *constant + 4 * k;
                V row;
                if (const auto it = rows.find(byte >> 4); it != rows.end()) {
                    row = it->second;
                } else {
                    row = constants_row(h, at, byte >> 4);
                    rows[byte >> 4] = row;
                }
                xv = s.m.extract(c, row, (byte >> 2) & 3);
                xv = as_int(xv);
            } else {
                const V off = s.m.i32(4 * k);
                const V a = s.m.bin(c, Bin::Add, addr, off);
                xv = constants_dword(h, at, a);
            }
            write(in, ir::S(code + k), xv, std::nullopt);
        }
        return;
    }
    const V h = handle(src, false, {13, 0x10000});
    std::unordered_map<uint32_t, V> rows;
    for (uint32_t k = 0; k < count; ++k) {
        V xv;
        if (constant) {
            const uint32_t byte = *constant + 4 * k;
            if (byte >> 4 >= CONSTANT_ROWS) {
                write(in, ir::S(code + k), s.m.i32(0), std::nullopt);
                continue;
            }
            V row;
            if (const auto it = rows.find(byte >> 4); it != rows.end()) {
                row = it->second;
            } else {
                const V ri = s.m.i32(byte >> 4);
                row = s.op(c, "cbufferLoadLegacy.i32", Attr::ReadOnly, s.t.cbuf_ret, 59, {h, ri});
                rows[byte >> 4] = row;
            }
            xv = s.m.extract(c, row, (byte >> 2) & 3);
        } else {
            const V off = s.m.i32(4 * k);
            const V a = s.m.bin(c, Bin::Add, addr, off);
            xv = cbuffer_dword(h, a);
        }
        write(in, ir::S(code + k), xv, std::nullopt);
    }
}

void Lower::descriptor_data(const ir::Inst& in, Site site) {
    static constexpr Why OTHER = "a descriptor's address or format read as data";
    const auto& f = in.fields;
    if (f.form != VICIOUS_GFX10_F_SMEM || !is_scalar(f.data)) throw Refused{"a scalar memory read as data"};
    const uint8_t code = f.data.a;
    if (!ir::starts(in.name, "s_load_dword")) throw Refused{"a scalar memory read as data"};
    const auto cnt = load_count(in.name.substr(12));
    if (!cnt) throw Refused{"a scalar memory read as data"};
    const uint32_t count = *cnt;
    const Program& p = x.p;
    auto by_scalar_load = [&](const std::pair<Site, uint8_t>& u) {
        return p.blocks[u.first.first].insts[u.first.second].fields.form == VICIOUS_GFX10_F_SMEM;
    };
    auto use_of = [&](Site of) -> std::optional<std::pair<Site, uint8_t>> {
        const auto all = readers.loaded.find(of);
        if (all == readers.loaded.end()) return std::nullopt;
        for (const auto& u : all->second)
            if (!by_scalar_load(u)) return u;
        return all->second.front();
    };
    std::optional<resource::Address> address;
    if (const auto a = scalar.find(site); a != scalar.end()) address = a->second;
    auto twin = [&]() -> std::optional<std::pair<Site, uint8_t>> {
        if (!address) return std::nullopt;
        for (const auto& [sv, b] : x.res.scalar) {
            if (sv == site || !same_address(b, *address) || p.blocks[sv.first].insts[sv.second].name != in.name)
                continue;
            if (const auto u = use_of(sv)) return u;
        }
        return std::nullopt;
    };
    auto use_at = use_of(site);
    if (!use_at) use_at = twin();
    uint8_t first = 0;
    Source src;
    src.kind = SK::Loaded;
    src.load = site;
    std::pair<uint32_t, uint32_t> props{0, 0};
    std::optional<uint32_t> image;
    bool uav = false;
    const native::UsedResource* used = nullptr;
    auto stale_writes = [&] {
        for (const auto& w : in.writes) stale.insert(w.second);
    };
    if (use_at) {
        const auto [at, fst] = *use_at;
        first = fst;
        src.first = fst;
        used = used_kind(src);
        const ir::Inst& ui = p.blocks[at.first].insts[at.second];
        const std::string_view un = ui.name;
        uav = ir::has(un, "store") || ir::has(un, "atomic") || (used && used->kind.kind == ResourceKind::Uav);
        const uint32_t u = uav ? 0x1000 : 0;
        const auto form = ui.fields.form;
        if (form == VICIOUS_GFX10_F_IMAGE && ir::starts(un, "image_bvh")) {
            props = {11, 0};
        } else if (form == VICIOUS_GFX10_F_IMAGE) {
            uint32_t kind;
            switch (ui.fields.dim) {
            case 0: kind = 1; break;
            case 1: kind = 2; break;
            case 2: kind = 4; break;
            case 4: kind = 6; break;
            case 5: kind = by_hash::array_kind(un, ui.machine.offset); break;
            default: throw Refused{"an image dimension (cube or MSAA)"};
            }
            props = {kind | u, 0x409};
            image = kind;
        } else if (form == VICIOUS_GFX10_F_BUFFER) {
            if (ir::starts(un, "buffer_load_format") || ir::starts(un, "buffer_store_format")) {
                const bool halves_ = half_place(src, ui).has_value();
                props = {10 | u, halves_ ? 0x405u : 0x409u};
            } else {
                props = {11 | u, 0};
            }
            if (used && used->kind.kind == ResourceKind::Cbv) {
                stale_writes();
                throw Refused{"a constant buffer's descriptor read as data"};
            }
        } else if (form == VICIOUS_GFX10_F_SMEM && used && used->kind.kind == ResourceKind::Srv) {
            props = {11, 0};
        } else if (form == VICIOUS_GFX10_F_SMEM) {
            stale_writes();
            throw Refused{"a constant buffer's descriptor read as data"};
        } else {
            throw Refused{"a scalar memory read as data"};
        }
    } else if (const auto* cv = counted_view(site, count)) {
        props = {11, 0};
        used = cv;
    } else {
        if (has_load(x.res.lane_copied, site) && address) {
            for (uint32_t k = 0; k < count; ++k) {
                const V xv = s.m.i32(address->offset / 4 + k);
                write(in, ir::S(code + k), xv, std::nullopt);
            }
            return;
        }
        bool sampler = false;
        for (const auto& d : x.res.descriptors) {
            if (d.role != resource::Role::Sampler) continue;
            for (const Source* l : leaves(d.source)) sampler |= l->kind == SK::Loaded && l->load == site;
            if (sampler) break;
        }
        if (sampler) {
            stale_writes();
            throw Refused{"a sampler's descriptor read as data"};
        }
        if (count <= 4) {
            if (const auto va = view_address(site)) {
                const auto [lo, hi] = *va;
                for (uint32_t k = 0; k < count; ++k) {
                    const Reg reg = ir::S(code + k);
                    if (k == 0) {
                        write(in, reg, lo, std::nullopt);
                    } else if (k == 1) {
                        write(in, reg, hi, std::nullopt);
                    } else if (const auto v = write_of(in, reg)) {
                        vals[*v] = Val::missing(OTHER);
                        stale.insert(*v);
                    }
                }
                return;
            }
        }
        used = used_kind(src);
        if (!switches().measured_descriptors || count != 8 || (used && used->kind.kind != ResourceKind::Srv))
            throw Refused{ONLY_DATA};
        props = {2, 0x409};
        image = 2;
    }
    if (!read_as_numbers(site, in)) {
        for (const auto& w : in.writes) {
            vals[w.second] = Val::missing(OTHER);
            stale.insert(w.second);
        }
        return;
    }
    note_slot(src);
    const V h = size_handle(src, props, !image);
    const size_t c = cur;
    const Ty i32t = s.t.i32;
    const Ty dims = s.m.named_struct("dx.types.Dimensions", {i32t, i32t, i32t, i32t});
    const V mip = (image && !uav) ? s.m.i32(0) : s.m.undef(i32t);
    const V d = s.op(c, "getDimensions", Attr::ReadOnly, dims, 72, {h, mip});
    auto field = [&](uint32_t k) { return s.m.extract(c, d, k); };
    std::vector<std::pair<uint32_t, V>> words;
    if (image) {
        const uint32_t kind = *image;
        const V one = s.m.i32(1);
        V w = field(0);
        V height, depth;
        if (kind == 1) {
            height = one;
            depth = one;
        } else if (kind == 2) {
            height = field(1);
            depth = one;
        } else if (kind == 6) {
            height = one;
            depth = field(1);
        } else {
            height = field(1);
            depth = field(2);
        }
        V levels = uav ? one : field(3);
        w = s.m.bin(c, Bin::Sub, w, one);
        height = s.m.bin(c, Bin::Sub, height, one);
        depth = s.m.bin(c, Bin::Sub, depth, one);
        levels = s.m.bin(c, Bin::Sub, levels, one);
        const V k30 = s.m.i32(30);
        const V k2 = s.m.i32(2);
        const V k14 = s.m.i32(14);
        const V k16 = s.m.i32(16);
        const V mask = s.m.i32(0x3FFF);
        const V d1 = s.m.bin(c, Bin::Shl, w, k30);
        V hi = s.m.bin(c, Bin::LShr, w, k2);
        hi = s.m.bin(c, Bin::And, hi, mask);
        const V ht = s.m.bin(c, Bin::Shl, height, k14);
        const V d2 = s.m.bin(c, Bin::Or, hi, ht);
        static constexpr uint32_t TY[] = {0, 8, 9, 0, 10, 0, 12, 13};
        const V base = s.m.i32(0xFAC | TY[kind] << 28);
        const V last = s.m.bin(c, Bin::Shl, levels, k16);
        const V d3 = s.m.bin(c, Bin::Or, base, last);
        words = {{1, d1}, {2, d2}, {3, d3}, {4, depth}};
    } else {
        V n = field(0);
        if ((props.first & 0xFF) == 11)
            if (const auto shift = view_shift(src)) {
                const V most = s.op(c, "binary.i32", Attr::ReadNone, s.t.i32, 39, {n, *shift});
                n = s.m.bin(c, Bin::Sub, most, *shift);
            }
        const uint32_t stride = used ? used->stride : 0;
        if ((props.first & 0xFF) == 11 && stride > 1) {
            const V k = s.m.i32(stride);
            n = s.m.bin(c, Bin::UDiv, n, k);
        }
        words = {{2, n}};
        bool computed = false;
        for (uint8_t k = 0; k < 2 && !computed; ++k)
            if (const auto v = write_of(in, ir::S(code + first + k))) computed = computed_with(*v, 6);
        if (first == 0 && computed)
            if (const auto va = view_address(site)) {
                words.emplace_back(0, va->first);
                words.emplace_back(1, va->second);
            }
    }
    for (uint32_t k = 0; k < count; ++k) {
        const uint32_t rel = k - uint32_t(first);
        const auto w = std::find_if(words.begin(), words.end(), [&](const auto& e) { return e.first == rel; });
        if (w != words.end()) {
            write(in, ir::S(code + k), w->second, std::nullopt);
        } else if (const auto v = write_of(in, ir::S(code + k))) {
            vals[*v] = Val::missing(OTHER);
            stale.insert(*v);
        }
    }
}

void Lower::code_smem(const ir::Inst& in, const resource::Address& a) {
    const auto& f = in.fields;
    if (!is_scalar(f.data)) throw Refused{"a scalar load"};
    const uint8_t code = f.data.a;
    if (!ir::starts(in.name, "s_load_dword")) throw Refused{"a scalar load from the code"};
    const auto cnt = load_count(in.name.substr(12));
    if (!cnt) throw Refused{"a scalar load from the code"};
    const size_t c = cur;
    V addr = s.m.i32(a.offset);
    if (a.dynamic != ir::kNone) {
        const Value value = a.dynamic;
        V d = i32_of(value);
        if (by_finger(value)) {
            s.flags |= flags::WAVE_OPS;
            const Ty i32t = s.t.i32;
            d = helper_reads_own(d, s.op(c, "waveReadLaneFirst.i32", Attr::NoUnwind, i32t, 118, {d}));
        }
        addr = s.m.bin(c, Bin::Add, addr, d);
    }
    for (uint32_t k = 0; k < *cnt; ++k) {
        const V off = s.m.i32(4 * k);
        const V at = s.m.bin(c, Bin::Add, addr, off);
        const V xv = code_dword(at);
        write(in, ir::S(code + k), xv, std::nullopt);
    }
}

// The dword at byte `a` of a constant view, 0 past its end.
V Lower::cbuffer_dword(V h, V a) {
    const size_t c = cur;
    notes().constants_at = true;
    const V four = s.m.i32(4);
    V ri = s.m.bin(c, Bin::LShr, a, four);
    const V rows = s.m.i32(CONSTANT_ROWS);
    const V first = s.m.i32(0);
    const V inside = s.m.cmp(c, pred::IULT, ri, rows);
    ri = s.m.select(c, inside, ri, first);
    const V r = s.op(c, "cbufferLoadLegacy.i32", Attr::ReadOnly, s.t.cbuf_ret, 59, {h, ri});
    const V two = s.m.i32(2);
    const V three = s.m.i32(3);
    V comp = s.m.bin(c, Bin::LShr, a, two);
    comp = s.m.bin(c, Bin::And, comp, three);
    V xv = s.m.extract(c, r, 0);
    for (uint32_t j = 1; j < 4; ++j) {
        const V e = s.m.extract(c, r, j);
        const V jc = s.m.i32(j);
        const V is = s.m.cmp(c, pred::EQ, comp, jc);
        xv = s.m.select(c, is, e, xv);
    }
    const V zero = s.m.i32(0);
    xv = s.m.select(c, inside, xv, zero);
    return xv;
}

std::vector<V> Lower::format_load(V h, V off, uint8_t format, uint32_t channels) {
    const auto bf = buffer_format(format);
    if (!bf) throw Refused{"a buffer format"};
    const auto& [bits, numeric] = *bf;
    const size_t c = cur;
    uint32_t total = 0;
    for (uint32_t b : bits) total += b;
    const V u = s.m.undef(s.t.i32);
    const V align = s.m.i32(4);
    auto load = [&](V at, uint32_t n) {
        const V mask = s.m.i8(uint8_t((1u << n) - 1));
        const V r = s.op(c, "rawBufferLoad.f32", Attr::ReadOnly, s.t.res_ret, 139, {h, at, u, mask, align});
        std::vector<V> out;
        for (uint32_t k = 0; k < n; ++k) {
            const V xv = s.m.extract(c, r, k);
            out.push_back(as_int(xv));
        }
        return out;
    };
    std::vector<V> words;
    if (total < 32) {
        const V not3 = s.m.i32(~3u);
        const V three = s.m.i32(3);
        const V at = s.m.bin(c, Bin::And, off, not3);
        const V w = load(at, 1)[0];
        const V byte = s.m.bin(c, Bin::And, off, three);
        const V sh = s.m.bin(c, Bin::Shl, byte, three);
        words.push_back(s.m.bin(c, Bin::LShr, w, sh));
    } else {
        words = load(off, total / 32);
    }
    std::vector<V> out;
    uint32_t at = 0;
    for (const uint32_t w : bits) {
        const V word = words[at / 32];
        V field;
        if (w == 32) {
            field = word;
        } else {
            const V sh = s.m.i32(at % 32);
            const V t = s.m.bin(c, Bin::LShr, word, sh);
            const V m = s.m.i32((1u << w) - 1);
            field = s.m.bin(c, Bin::And, t, m);
        }
        at += w;
        auto is_signed = [&]() {
            if (w == 32) return field;
            const V k = s.m.i32(32 - w);
            const V t = s.m.bin(c, Bin::Shl, field, k);
            return s.m.bin(c, Bin::AShr, t, k);
        };
        const Ty f32t = s.t.f32;
        // The whole number `fv` over 2^n - 1: q + q / (2^n - 1) of q = fv / 2^n,
        // which is exact and whose sum rounds to the float nearest to the
        // quotient, with the product rounded before it or not (every code of
        // the fields up to 16 bits wide).
        const auto over = [&](V fv, uint32_t n) {
            const double most = double((uint64_t(1) << n) - 1);
            if (n > 16)
                return s.m.bin(c, Bin::SDiv, fv, s.m.f32(std::bit_cast<uint32_t>(float(most))));
            const V q = s.m.bin(c, Bin::Mul, fv, s.m.f32(uint32_t(127 - n) << 23));
            const V part = s.m.bin(c, Bin::Mul, q, s.m.f32(std::bit_cast<uint32_t>(float(1.0 / most))));
            return s.m.bin(c, Bin::Add, q, part);
        };
        V xv;
        switch (numeric) {
        case Numeric::Unorm: {
            const V fv = s.m.cast(c, Cast::UiToFp, field, f32t);
            const V q = over(fv, w);
            xv = as_int(q);
            break;
        }
        case Numeric::Snorm: {
            const V sv = is_signed();
            const V fv = s.m.cast(c, Cast::SiToFp, sv, f32t);
            V q = over(fv, w - 1);
            const V lo = s.m.f32(std::bit_cast<uint32_t>(-1.0f));
            q = binary(35, q, lo);
            xv = as_int(q);
            break;
        }
        case Numeric::Uscaled: {
            const V fv = s.m.cast(c, Cast::UiToFp, field, f32t);
            xv = as_int(fv);
            break;
        }
        case Numeric::Sscaled: {
            const V sv = is_signed();
            const V fv = s.m.cast(c, Cast::SiToFp, sv, f32t);
            xv = as_int(fv);
            break;
        }
        case Numeric::Uint: xv = field; break;
        case Numeric::Sint: xv = is_signed(); break;
        case Numeric::Float:
            if (w == 32) {
                xv = field;
            } else {
                V hv = field;
                if (const uint32_t k = half_shift(w); k != 0) {
                    const V sh = s.m.i32(k);
                    hv = s.m.bin(c, Bin::Shl, field, sh);
                }
                const V fv = s.op(c, "legacyF16ToF32", Attr::ReadNone, f32t, 131, {hv});
                xv = as_int(fv);
            }
            break;
        }
        out.push_back(xv);
    }
    const uint32_t one = (numeric == Numeric::Uint || numeric == Numeric::Sint) ? 1 : std::bit_cast<uint32_t>(1.0f);
    for (uint32_t k = uint32_t(out.size()); k < channels; ++k) out.push_back(s.m.i32(k == 3 ? one : 0));
    out.resize(std::min<size_t>(out.size(), channels));
    return out;
}

std::pair<uint32_t, std::optional<V>> Lower::built_offset(const Source& src) {
    if (src.kind != SK::Built) return {0, std::nullopt};
    std::optional<V> xv;
    if (src.address.dynamic != ir::kNone) xv = i32_of(src.address.dynamic);
    if (const auto bias = root_bias(src.address.param)) xv = xv ? s.m.bin(cur, Bin::Add, *xv, *bias) : *bias;
    return {src.address.offset, xv};
}

std::optional<V> Lower::root_bias(size_t param) {
    const auto* rp = layout_at(x.native, param);
    if (!rp || rp->root != RootType::Descriptor) return std::nullopt;
    std::optional<native::ResourceType> kind;
    for (const auto& u : x.native.used)
        if (u.user_data == rp->user_data) {
            kind = u.kind;
            break;
        }
    bool biased = false;
    if (kind && kind->kind == ResourceKind::Uav) biased = true;
    else if (kind && kind->kind == ResourceKind::Srv) biased = spill::is_spilled(x.native);
    if (!biased) return std::nullopt;
    return host_word(RootType::Other, USER_VIEW_BIAS, rp->slot, 0);
}

const native::UsedResource* Lower::used_kind(const Source& src) const {
    if (src.kind == SK::Phi || src.kind == SK::Select || src.kind == SK::Lanes) {
        if (src.args.empty()) return nullptr;
        return used_kind(src.args[0]);
    }
    if (src.kind == SK::LanePhi) {
        for (size_t k = 0; k < src.args.size(); ++k) {
            if (k < src.some.size() && !src.some[k]) continue;
            if (const auto* r = used_kind(src.args[k])) return r;
        }
        return nullptr;
    }
    if (src.kind == SK::Built) {
        const auto* rp = layout_at(x.native, src.address.param);
        if (!rp) return nullptr;
        for (const auto& u : x.native.used)
            if (u.root == RootType::Descriptor && u.user_data == rp->user_data) return &u;
        return nullptr;
    }
    if (src.kind != SK::Loaded && src.kind != SK::Fetched) return nullptr;
    const auto a = scalar.find(src.load);
    if (a == scalar.end()) return nullptr;
    const auto* rp = layout_at(x.native, a->second.param);
    if (!rp || rp->root != RootType::Table) return nullptr;
    const uint32_t dword = a->second.offset / 4 + uint32_t(src.first);
    const native::UsedResource* best = nullptr;
    for (const auto& u : x.native.used)
        if (u.root == RootType::Table && u.user_data == rp->user_data && u.table_offset_dwords <= dword &&
            (!best || u.table_offset_dwords >= best->table_offset_dwords))
            best = &u;
    return best;
}

// VICIOUS_STEP_I9=0: caves as clan's chosen finger names them.
static bool helper_caves() {
    static const bool on = switch_on("VICIOUS_STEP_I9");
    return on;
}

bool Lower::lane_leaf(const Source& src) {
    if (!helper_caves()) return false;
    const auto all = leaves(src);
    return std::any_of(all.begin(), all.end(), [&](const Source* l) { return l->kind == SK::Loaded && lane_load(l->load); });
}

bool Lower::lane_load(const Site& load) {
    if (has_load(x.res.waterfall.loads, load)) return true;
    if (!helper_caves() || !s.pixel || helper_own.empty()) return false;
    const auto& blocks = x.p.blocks;
    std::vector<Value> todo;
    std::unordered_set<Value> seen;
    for (const auto& [reg, v] : blocks[load.first].insts[load.second].reads)
        if (!is_v(reg)) todo.push_back(v);
    // Back along lone-number trail: each berry, what made it, and what that ate. Finger berries end trail, for only
    // `helper_own` ones cross from fingers to lone numbers.
    while (!todo.empty()) {
        const Value v = todo.back();
        todo.pop_back();
        if (helper_own.contains(v)) return true;
        if (!seen.insert(v).second) continue;
        if (seen.size() > 4096) return true;
        const auto at = def_block.find(v);
        if (at == def_block.end()) continue;
        const auto& block = blocks[at->second];
        const auto phi = std::find_if(block.phis.begin(), block.phis.end(), [&](const ir::Phi& f) { return f.value == v; });
        if (phi != block.phis.end()) {
            todo.insert(todo.end(), phi->args.begin(), phi->args.end());
            continue;
        }
        for (const ir::Inst& i : block.insts) {
            if (std::none_of(i.writes.begin(), i.writes.end(), [&](const auto& w) { return w.second == v; })) continue;
            if (ir::starts(i.name, "s_"))
                for (const auto& [reg, r] : i.reads)
                    if (!is_v(reg)) todo.push_back(r);
            break;
        }
    }
    return false;
}

// The handle a loaded view's size is asked through: for a buffer's, where AMD's
// forms are on, one of its own (amd_forms, env.h).
V Lower::size_handle(const Source& src, std::pair<uint32_t, uint32_t> props, bool buffer) {
    if (!buffer || src.kind != SK::Loaded || !amd_forms() || lane_load(src.load))
        return handle(src, false, props);
    V index = heap_index(src.load, src.first, false);
    index = listed(src, index, false, props);
    return s.heap_handle(cur, index, false, true, props);
}

V Lower::handle(const Source& src, bool sampler, std::pair<uint32_t, uint32_t> props) {
    switch (src.kind) {
    case SK::Loaded: {
        const auto key = std::tuple{cur, src.load, src.first, sampler, props};
        if (const auto it = handles.find(key); it != handles.end()) return it->second;
        V index = heap_index(src.load, src.first, sampler);
        index = listed(src, index, sampler, props);
        const bool per_lane = lane_load(src.load);
        const V h = s.heap_handle(cur, index, sampler, per_lane, props);
        handles[key] = h;
        return h;
    }
    case SK::Constant: {
        if (!sampler) throw Refused{"a constant resource descriptor"};
        if (src.constant.size() < 4) throw Refused{"a sampler constant"};
        const std::array<uint32_t, 4> words{src.constant[0], src.constant[1], src.constant[2], src.constant[3]};
        const bool cmp = (props.first & 0x8000) != 0;
        const uint64_t cmps = s.cmp_samplers;
        std::optional<size_t> found;
        for (size_t n = 0; n < samplers.size(); ++n)
            if (samplers[n] == words && ((cmps >> n & 1) != 0) == cmp) {
                found = n;
                break;
            }
        size_t n;
        if (found) {
            n = *found;
        } else {
            n = samplers.size();
            if (n >= 64) throw Refused{"more than 64 immediate samplers"};
            samplers.push_back(words);
            if (cmp) s.cmp_samplers |= uint64_t(1) << n;
        }
        return s.sampler_handle(cur, uint32_t(n));
    }
    case SK::Built: {
        const auto* rp = layout_at(x.native, src.address.param);
        if (!rp) throw Refused{"a descriptor built around a table in the code"};
        std::optional<ResourceKind> kind;
        for (const auto& u : x.native.used)
            if (u.user_data == rp->user_data) {
                kind = u.kind.kind;
                break;
            }
        if (rp->root == RootType::Descriptor) {
            if ((!kind || *kind == ResourceKind::Cbv) && props.first == 13) return s.root_cbv_handle(rp->slot);
            if (kind == ResourceKind::Srv && props.first == 11) return s.root_srv_handle(rp->slot);
            if (kind == ResourceKind::Uav && (props.first == 11 || props.first == 0x100b))
                return s.root_uav_handle(rp->slot);
            if (kind == ResourceKind::Srv && props.first == 0x100b) throw Refused{"a write through a root SRV"};
        }
        throw Refused{"a typed root view"};
    }
    case SK::Phi: {
        V phi = descriptor_phi(src.block, src.args, sampler, 8);
        phi = listed(src, phi, sampler, props);
        return s.heap_handle(cur, phi, sampler, lane_leaf(src), props);
    }
    case SK::Select: {
        V index = select_index(src.value, src.args, sampler);
        index = listed(src, index, sampler, props);
        return s.heap_handle(cur, index, sampler, lane_leaf(src), props);
    }
    default: {
        V index = lane_heap_index(src, sampler);
        index = listed(src, index, sampler, props);
        return s.heap_handle(cur, index, sampler, true, props);
    }
    }
}

V Lower::listed(const Source& src, V index, bool sampler, std::pair<uint32_t, uint32_t> props) {
    if (sampler) return index;
    if (props != std::pair<uint32_t, uint32_t>{11, 0}) {
        note_slot(src);
        // (Shift is there for whoever reads nest raw; all others leave it lie, or they jump past the last nest.)
        if (shifts_in_lists() && through_tables(src, false)) {
            const V nest = s.m.i32(LISTED_NEST);
            index = s.m.bin(cur, Bin::And, index, nest);
        }
        return index;
    }
    if (through_tables(src, false)) return std::get<1>(in_heap(index));
    return index;
}

bool Lower::read_as_numbers(Site site, const ir::Inst& in) const {
    const Program& p = x.p;
    const Readers& r = readers;
    std::unordered_set<Value> values;
    for (const auto& w : in.writes) values.insert(w.second);
    std::vector<Value> work(values.begin(), values.end());
    while (!work.empty()) {
        const Value v = work.back();
        work.pop_back();
        if (const auto it = r.phis.find(v); it != r.phis.end())
            for (Value phi : it->second)
                if (values.insert(phi).second) work.push_back(phi);
    }
    static const std::set<Site> none;
    const auto tk = r.taken.find(site);
    const std::set<Site>& takes = tk == r.taken.end() ? none : tk->second;
    for (Value v : values) {
        const auto it = r.insts.find(v);
        if (it == r.insts.end()) continue;
        for (const Site& bi : it->second) {
            if (takes.contains(bi)) continue;
            const ir::Inst& at = p.blocks[bi.first].insts[bi.second];
            const auto operands = ir::operand_reads(at, p.wave64, p.vgprs);
            for (const auto& rd : at.reads)
                if (values.contains(rd.second) &&
                    std::find(operands.begin(), operands.end(), rd.first) != operands.end())
                    return true;
        }
    }
    return false;
}

void Lower::note_slot(const Source& src) {
    for (const Source* leaf : leaves(src)) {
        if (leaf->kind != SK::Loaded && leaf->kind != SK::Fetched) continue;
        const auto a = scalar.find(leaf->load);
        if (a == scalar.end()) continue;
        const auto* rp = layout_at(x.native, a->second.param);
        if (!rp || rp->root != RootType::Table) continue;
        const bool fixed = leaf->kind == SK::Loaded && a->second.dynamic == ir::kNone &&
                           !has_load(x.res.waterfall.loads, leaf->load);
        const uint32_t entry = fixed ? (a->second.offset / 4 + uint32_t(leaf->first)) / 8 : EVERY_ENTRY;
        slot_entries.insert({rp->slot, entry});
    }
}

std::tuple<V, V, V> Lower::in_heap(V entry) {
    const size_t c = cur;
    const V zero = s.m.i32(0);
    const V top = s.m.i32(31);
    const V flag = s.m.bin(c, Bin::LShr, entry, top);
    const V inh = s.m.cmp(c, pred::NE, flag, zero);
    const V heap_view = s.m.i32(heap_view_slot());
    const V nest = shifts_in_lists() ? s.m.bin(c, Bin::And, entry, s.m.i32(LISTED_NEST)) : entry;
    const V slot = s.m.select(c, inh, heap_view, nest);
    const V four = s.m.i32(4);
    const V offset = s.m.bin(c, Bin::Shl, entry, four);
    return {inh, slot, offset};
}

bool Lower::through_tables(const Source& src, bool all) const {
    std::vector<const Source*> lv;
    std::function<void(const Source&)> walk = [&](const Source& sv) {
        if (sv.kind == SK::Phi || sv.kind == SK::Select || sv.kind == SK::Lanes) {
            for (const auto& a : sv.args) walk(a);
        } else if (sv.kind == SK::LanePhi) {
            for (size_t k = 0; k < sv.args.size(); ++k)
                if (k >= sv.some.size() || sv.some[k]) walk(sv.args[k]);
        } else {
            lv.push_back(&sv);
        }
    };
    walk(src);
    auto tabled = [&](const Source* leaf) {
        if (leaf->kind != SK::Loaded && leaf->kind != SK::Fetched) return false;
        const auto a = scalar.find(leaf->load);
        if (a == scalar.end()) return false;
        const auto* rp = layout_at(x.native, a->second.param);
        return rp && rp->root == RootType::Table;
    };
    if (all) return !lv.empty() && std::all_of(lv.begin(), lv.end(), tabled);
    return std::any_of(lv.begin(), lv.end(), tabled);
}

std::optional<std::pair<V, V>> Lower::table_constants(const Source& src) {
    if (!through_tables(src, false)) return std::nullopt;
    if (!through_tables(src, true)) throw Refused{"a constant view chosen between a table's and another descriptor"};
    V entry;
    bool per_lane = false;
    switch (src.kind) {
    case SK::Loaded: {
        const auto key = std::tuple{cur, src.load, src.first};
        if (const auto it = constants.find(key); it != constants.end()) return it->second;
        entry = heap_index(src.load, src.first, false);
        per_lane = lane_load(src.load);
        break;
    }
    case SK::Phi:
        entry = descriptor_phi(src.block, src.args, false, 8);
        per_lane = lane_leaf(src);
        break;
    case SK::Select:
        entry = select_index(src.value, src.args, false);
        per_lane = lane_leaf(src);
        break;
    case SK::Fetched:
    case SK::Lanes:
    case SK::LanePhi:
        entry = lane_heap_index(src, false);
        per_lane = true;
        break;
    default: return std::nullopt;
    }
    const size_t c = cur;
    const V zero = s.m.i32(0);
    const auto [inh, slot, offset] = in_heap(entry);
    const V at = s.m.select(c, inh, offset, zero);
    const V h = s.heap_handle(c, slot, false, per_lane, {11, 0});
    if (src.kind == SK::Loaded) constants[std::tuple{c, src.load, src.first}] = {h, at};
    return std::pair{h, at};
}

V Lower::constants_row(V h, V at, uint32_t row) {
    const size_t c = cur;
    const V k = s.m.i32(row << 4);
    const V byte = s.m.bin(c, Bin::Add, at, k);
    const V iu = s.m.undef(s.t.i32);
    const V mask = s.m.i8(15);
    const V align = s.m.i32(4);
    return s.op(c, "rawBufferLoad.f32", Attr::ReadOnly, s.t.res_ret, 139, {h, byte, iu, mask, align});
}

V Lower::constants_dword(V h, V at, V a) {
    const size_t c = cur;
    const V whole = s.m.i32(~3u);
    const V a2 = s.m.bin(c, Bin::And, a, whole);
    const V byte = s.m.bin(c, Bin::Add, at, a2);
    const V iu = s.m.undef(s.t.i32);
    const V mask = s.m.i8(1);
    const V align = s.m.i32(4);
    const V r = s.op(c, "rawBufferLoad.f32", Attr::ReadOnly, s.t.res_ret, 139, {h, byte, iu, mask, align});
    const V xv = s.m.extract(c, r, 0);
    return as_int(xv);
}

namespace {
thread_local uint32_t DIRECT_ROOM = UINT32_MAX;

// By block, how many loops hold it.
std::vector<uint32_t> loops_round(const std::vector<ir::Block>& blocks) {
    const auto order = ir::reverse_postorder(blocks);
    std::vector<size_t> index(blocks.size(), SIZE_MAX);
    for (size_t n = 0; n < order.size(); ++n) index[order[n]] = n;
    std::vector<uint32_t> depth(blocks.size(), 0);
    for (const size_t header : order) {
        // The blocks that reach a jump back to the header without passing it.
        std::vector<bool> in(blocks.size(), false);
        std::vector<size_t> next;
        for (const size_t q : blocks[header].preds)
            if (index[q] != SIZE_MAX && index[q] >= index[header]) next.push_back(q);
        if (next.empty()) continue;
        in[header] = true;
        while (!next.empty()) {
            const size_t b = next.back();
            next.pop_back();
            if (in[b] || index[b] == SIZE_MAX) continue;
            in[b] = true;
            next.insert(next.end(), blocks[b].preds.begin(), blocks[b].preds.end());
        }
        for (size_t b = 0; b < blocks.size(); ++b) depth[b] += in[b] ? 1 : 0;
    }
    return depth;
}
}  // namespace

DirectRoom::DirectRoom(uint32_t dwords) : was(std::exchange(DIRECT_ROOM, dwords)) {}
DirectRoom::~DirectRoom() { DIRECT_ROOM = was; }

// Which of its tables' views a compute program reads from root descriptors, as
// many as a root signature has room for, those that save it the most for their
// dwords there first. Constant views at a fixed place of a table, read by
// scalar loads at offsets fixed in its code; raw buffer views at a fixed
// place, read at any offset. Every other read goes through the table's list,
// and so do all of a graphics program's: a frame has thousands of draws, and
// binding the views at each costs the processor more than the card saves. The dwords
// read are the same ones either way: the list's word says where the bytes
// lie, and the host binds the root descriptor there.
void Lower::direct_plan() {
    direct.clear();
    if (x.native.stage != native::HwStage::Cs || DIRECT_ROOM < DIRECT_CBV) return;
    // (reads that must end at the title's view, whose list names a slot for it; or listed by name)
    const bool listed_buffers =
        by_hash::current_lowering().bounded_scalar_reads || by_hash::current_lowering().listed_buffers;
    const auto depth = listed_buffers ? std::vector<uint32_t>{} : loops_round(x.p.blocks);
    struct Use {
        uint64_t loads = 0;
        uint32_t dwords = 0, end = 0;
        uint32_t user = 0;  // the table's user-data dword
        bool buffer = false;
        uint32_t room() const { return buffer ? DIRECT_SRV : DIRECT_CBV; }
        // The loads each dword of the root signature saves the look-up for.
        uint64_t worth() const { return loads * (DIRECT_CBV * DIRECT_SRV / room()); }
    };
    std::map<std::pair<uint8_t, uint32_t>, Use> uses;
    for (const auto& [key, src] : descriptors) {
        const auto& [site, sampler] = key;
        if (sampler || !src || src->kind != SK::Loaded) continue;
        const ir::Inst& in = x.p.blocks[site.first].insts[site.second];
        const std::string_view name = in.name;
        const native::UsedResource* kind = used_kind(*src);
        if (!kind || has_load(x.res.waterfall.loads, src->load)) continue;
        const auto place = table_place(*src);
        if (!place || place->second % 8 != 0) continue;
        const bool same = ir::starts(name, "s_buffer_load_dword");  // (one value for the whole wave)
        uint32_t dwords = 1;
        uint64_t end = 0, loads = 1;
        if (kind->kind.kind == native::ResourceKind::Cbv) {
            const auto count = same ? load_count(name.substr(19)) : std::nullopt;
            const auto offset = int32_t(in.fields.offset);
            if (!count || !null_soffset(in.fields.soffset) || offset < 0 || offset % 4 != 0) continue;
            dwords = *count;
            end = uint64_t(offset) + 4ull * dwords;
            if (end > TABLE_CBV_REACH) continue;
        } else if (kind->kind.kind == native::ResourceKind::Srv && !listed_buffers) {
            if (same) dwords = load_count(name.substr(19)).value_or(1);
            else if (!raw_lane_read(in, *kind)) continue;
            // (four dwords are one read of the card's; one in a loop is taken as eight)
            loads = uint64_t((dwords + 3) / 4) << 3 * std::min(depth[site.first], 3u);
        } else {
            continue;
        }
        Use& u = uses[*place];
        u.loads += loads;
        u.dwords += dwords;
        u.end = std::max(u.end, uint32_t(end));
        u.user = uint32_t(x.native.layout[scalar.find(src->load)->second.param].user_data);
        u.buffer = kind->kind.kind == native::ResourceKind::Srv;
    }
    if (uses.empty()) return;
    std::vector<std::pair<std::pair<uint8_t, uint32_t>, Use>> most(uses.begin(), uses.end());
    std::stable_sort(most.begin(), most.end(), [](const auto& a, const auto& b) {
        return std::pair(a.second.worth(), a.second.dwords) > std::pair(b.second.worth(), b.second.dwords);
    });
    // The room its share of a root signature leaves: the program's user data,
    // its root descriptors, the host's own (two lists, the memory directory
    // and its faults, four words) and the rows. What a program turns out to
    // need beyond that is seen once it is lowered (emit).
    uint32_t user = 0, views = 0;
    for (const auto& p : x.native.layout) {
        user = std::max(user, uint32_t(p.user_data) + p.sgprs);
        views += p.root == RootType::Descriptor ? 1 : 0;
    }
    user -= std::min(user, user_first());
    const uint32_t taken = (user + 3) / 4 * 4 + 2 * views + 13;
    uint32_t room = taken < ROOT_DWORDS ? std::min(ROOT_DWORDS - taken, DIRECT_ROOM) : 0;
    uint8_t cbvs = 0, srvs = 0;
    for (const auto& [place, use] : most) {
        uint8_t& regs = use.buffer ? srvs : cbvs;
        if (use.room() > room || regs == (use.buffer ? TABLE_SRVS : TABLE_CBVS)) continue;
        room -= use.room();
        direct.emplace(place, Direct{regs++, use.buffer, use.end});
        // The table's user-data dword and lists stay declared, whatever else
        // the program reads of the table: the host finds the view by them, and
        // a replacement of the program reads it through them.
        const uint32_t index = use.user - std::min(use.user, user_first());
        if (!user_reads.contains(index)) user_reads[index] = UserData{index, place.first, RootType::Table, 0, 0};
        s.user_data = std::max(s.user_data, index + 1);
    }
    if (!direct.empty()) s.root_srv_handle(SLOT_TABLES);
    s.table_words = 1 + srvs;
}

const Lower::Direct* Lower::direct_at(const Source& src, bool buffer) const {
    if (direct.empty()) return nullptr;
    const auto place = table_place(src);
    if (!place || has_load(x.res.waterfall.loads, src.load)) return nullptr;
    const auto it = direct.find(*place);
    return it == direct.end() || it->second.buffer != buffer ? nullptr : &it->second;
}

std::optional<V> Lower::direct_buffer(const Source& src) {
    const Direct* at = direct_at(src, true);
    if (!at) return std::nullopt;
    return s.table_srv_handle(at->reg);
}

void Lower::note_constants(const Source& src, std::optional<uint32_t> end) {
    const auto place = table_place(src);
    if (!place) return;
    auto& e = constant_reads[*place];
    if (end) e.first = std::max(e.first, *end);
    else e.second += 1;
}

V Lower::select_index(Value scc, const std::vector<Source>& args, bool sampler) {
    if (args.size() != 2 || args[0].kind != SK::Loaded || args[1].kind != SK::Loaded)
        throw Refused{"a descriptor chosen by a condition"};
    const Val g = get(scc);
    if (g.kind != Val::Bit) throw Refused{"SCC without a value"};
    const V cond = g.v;
    const V set_ = heap_index(args[0].load, args[0].first, sampler);
    const V clear = heap_index(args[1].load, args[1].first, sampler);
    return s.m.select(cur, cond, set_, clear);
}

V Lower::descriptor_phi(size_t block, const std::vector<Source>& args, bool sampler, uint32_t depth) {
    static constexpr Why WHY = "a descriptor chosen by control flow";
    const Program& p = x.p;
    std::vector<std::pair<V, size_t>> incoming;
    const auto& preds = p.blocks[block].preds;
    for (size_t n = 0; n < preds.size() && n < args.size(); ++n) {
        const size_t q = preds[n];
        const Source& arg = args[n];
        if (!block_[q]) continue;
        if (!tail[q]) throw Refused{WHY};
        size_t at = *tail[q];
        if (const auto e = edges.find({q, block}); e != edges.end()) at = e->second;
        V index;
        if (arg.kind == SK::Loaded) {
            CurBack back{cur, cur};
            cur = at;
            index = heap_index(arg.load, arg.first, sampler);
        } else if (arg.kind == SK::Phi && depth > 0) {
            index = descriptor_phi(arg.block, arg.args, sampler, depth - 1);
        } else {
            throw Refused{WHY};
        }
        incoming.emplace_back(index, at);
    }
    if (!block_[block]) throw Refused{WHY};
    const V phi = s.m.phi(*block_[block], s.t.i32);
    s.m.set_phi(phi, std::move(incoming));
    return phi;
}

std::optional<std::pair<std::vector<V>, V>> Lower::chosen_samplers(const Source& src,
                                                                  std::pair<uint32_t, uint32_t> props) {
    static constexpr Why WHY = "a descriptor chosen by control flow";
    if (src.kind != SK::Phi) return std::nullopt;
    if (!by_hash::current_lowering().chosen_samplers) return std::nullopt;
    for (const auto& a : src.args)
        if (!(a.kind == SK::Constant && a.constant.size() >= 4)) return std::nullopt;
    const Program& p = x.p;
    std::vector<const Source*> kinds;
    std::vector<V> handles_;
    std::vector<std::pair<V, size_t>> incoming;
    const auto& preds = p.blocks[src.block].preds;
    for (size_t k = 0; k < preds.size() && k < src.args.size(); ++k) {
        const size_t q = preds[k];
        const Source& arg = src.args[k];
        if (!block_[q]) continue;
        if (!tail[q]) throw Refused{WHY};
        size_t at = *tail[q];
        if (const auto e = edges.find({q, src.block}); e != edges.end()) at = e->second;
        size_t n = kinds.size();
        for (size_t j = 0; j < kinds.size(); ++j)
            if (same_source(*kinds[j], arg)) {
                n = j;
                break;
            }
        if (n == kinds.size()) {
            handles_.push_back(handle(arg, true, props));
            kinds.push_back(&arg);
        }
        incoming.emplace_back(s.m.i32(uint32_t(n)), at);
    }
    if (handles_.empty()) throw Refused{WHY};
    if (!block_[src.block]) throw Refused{WHY};
    const V phi = s.m.phi(*block_[src.block], s.t.i32);
    s.m.set_phi(phi, std::move(incoming));
    return std::pair{std::move(handles_), phi};
}

std::optional<V> Lower::slot_stride(const Source& src) {
    if (src.kind != SK::Loaded) return std::nullopt;
    const auto a = scalar.find(src.load);
    const resource::RootParam* rp = a == scalar.end() ? nullptr : layout_at(x.native, a->second.param);
    if (!rp || rp->root != RootType::ResourceHeap) return std::nullopt;
    const auto key = std::tuple{cur, src.load, src.first};
    if (const auto it = strides.find(key); it != strides.end()) return it->second;
    const size_t c = cur;
    V slot = heap_index(src.load, src.first, false);
    const V last = s.m.i32(SLOT_STRIDES_COUNT - 1);
    const Ty i32t = s.t.i32;
    slot = s.op(c, "binary.i32", Attr::ReadNone, i32t, 40, {slot, last});
    const V two = s.m.i32(2);
    const V byte = s.m.bin(c, Bin::Shl, slot, two);
    const V h = s.root_srv_handle(SLOT_STRIDES);
    const V iu = s.m.undef(s.t.i32);
    const V mask = s.m.i8(1);
    const V align = s.m.i32(4);
    const V r = s.op(c, "rawBufferLoad.f32", Attr::ReadOnly, s.t.res_ret, 139, {h, byte, iu, mask, align});
    const V f = s.m.extract(c, r, 0);
    const V v = as_int(f);
    strides[key] = v;
    return v;
}

std::optional<V> Lower::view_shift(const Source& src) {
    V index;
    switch (src.kind) {
    case SK::Built:
    case SK::Constant: return std::nullopt;
    case SK::Loaded: {
        const auto key = std::tuple{cur, src.load, src.first};
        if (const auto it = shifts.find(key); it != shifts.end()) return it->second;
        const V idx = heap_index(src.load, src.first, false);
        const V v = listed_shift(src, idx);
        shifts[key] = v;
        return v;
    }
    case SK::Phi: index = descriptor_phi(src.block, src.args, false, 8); break;
    case SK::Select: index = select_index(src.value, src.args, false); break;
    default: index = lane_heap_index(src, false); break;
    }
    return listed_shift(src, index);
}

V Lower::listed_shift(const Source& src, V index) {
    if (!through_tables(src, false)) return shift_at(index);
    const auto [inh, slot, offset] = in_heap(index);
    V shift;
    if (shifts_in_lists() && through_tables(src, true)) {
        const V down = s.m.i32(LISTED_SHIFT_AT);
        const V only = s.m.i32(LISTED_SHIFT);
        shift = s.m.bin(cur, Bin::LShr, index, down);
        shift = s.m.bin(cur, Bin::And, shift, only);
    } else {
        shift = shift_at(shifts_in_lists() ? slot : index);
    }
    return s.m.select(cur, inh, offset, shift);
}

V Lower::shift_at(V index) {
    const size_t c = cur;
    const V last = s.m.i32(SLOT_STRIDES_COUNT - 1);
    const Ty i32t = s.t.i32;
    const V slot = s.op(c, "binary.i32", Attr::ReadNone, i32t, 40, {index, last});
    const V two = s.m.i32(2);
    const V byte = s.m.bin(c, Bin::Shl, slot, two);
    const V h = s.root_srv_handle(SLOT_SHIFTS);
    const V iu = s.m.undef(s.t.i32);
    const V mask = s.m.i8(1);
    const V align = s.m.i32(4);
    const V r = s.op(c, "rawBufferLoad.f32", Attr::ReadOnly, s.t.res_ret, 139, {h, byte, iu, mask, align});
    const V f = s.m.extract(c, r, 0);
    return as_int(f);
}

V Lower::shifted(V off, V shift) {
    const size_t c = cur;
    const V biased = s.m.bin(c, Bin::Add, off, shift);
    const V wrapped = s.m.cmp(c, pred::IULT, biased, shift);
    return s.m.select(c, wrapped, off, biased);
}

V Lower::lane_heap_index(const Source& src, bool sampler) {
    switch (src.kind) {
    case SK::Loaded: return heap_index(src.load, src.first, sampler);
    case SK::Fetched: return fetched_index(src.load, src.first, sampler);
    case SK::Lanes:
    case SK::Select: {
        if (src.args.size() != 2) throw Refused{"a descriptor chosen per lane"};
        V cond;
        if (src.kind == SK::Lanes) {
            const auto m = ix.masks.find(src.value);
            if (m == ix.masks.end()) throw Refused{"a descriptor chosen per lane by an untracked mask"};
            cond = boolean(m->second, cur);
        } else {
            const Val g = get(src.value);
            if (g.kind != Val::Bit) throw Refused{"SCC without a value"};
            cond = g.v;
        }
        const V set_ = lane_heap_index(src.args[0], sampler);
        const V clear = lane_heap_index(src.args[1], sampler);
        return s.m.select(cur, cond, set_, clear);
    }
    case SK::LanePhi: {
        if (!block_[src.block]) throw Refused{"a per-lane descriptor chosen by control flow"};
        const size_t join = *block_[src.block];
        std::vector<std::pair<V, size_t>> incoming;
        const auto& preds = x.p.blocks[src.block].preds;
        for (size_t k = 0; k < preds.size() && k < src.args.size(); ++k) {
            const size_t q = preds[k];
            if (!block_[q]) continue;
            if (!tail[q]) throw Refused{"a per-lane descriptor joined from a later block"};
            size_t at = *tail[q];
            if (const auto e = edges.find({q, src.block}); e != edges.end()) at = e->second;
            V index;
            if (k >= src.some.size() || src.some[k]) {
                CurBack back{cur, cur};
                cur = at;
                index = lane_heap_index(src.args[k], sampler);
            } else {
                index = s.m.i32(0);
            }
            incoming.emplace_back(index, at);
        }
        const V phi = s.m.phi(join, s.t.i32);
        s.m.set_phi(phi, std::move(incoming));
        return phi;
    }
    default: throw Refused{"a per-lane descriptor from neither a heap load nor a choice of them"};
    }
}

V Lower::fetched_index(Site load, uint8_t first, bool sampler) {
    static constexpr Why WHY = "a per-lane descriptor load";
    const auto a = scalar.find(load);
    if (a == scalar.end()) throw Refused{"an untracked descriptor load"};
    const auto* rp = layout_at(x.native, a->second.param);
    if (!rp || !(rp->root == RootType::Table || rp->root == RootType::ResourceHeap || rp->root == RootType::SamplerHeap))
        throw Refused{"a descriptor outside the heaps"};
    const RootType root = rp->root;
    const ir::Inst& li = x.p.blocks[load.first].insts[load.second];
    const auto& f = li.fields;
    if (f.form != VICIOUS_GFX10_F_FLAT || !is_vector(f.addr)) throw Refused{WHY};
    const size_t c = cur;
    const auto av = read_of(li, ir::V(f.addr.a));
    if (!av) throw Refused{WHY};
    V at = i32_of(*av);
    if (is_scalar(f.saddr) && f.saddr.a != NULL_) {
        const auto bv = read_of(li, ir::S(f.saddr.a));
        if (!bv) throw Refused{WHY};
        const V base = i32_of(*bv);
        at = s.m.bin(c, Bin::Add, base, at);
    }
    const V k = s.m.i32(uint32_t(f.offset) + 4 * uint32_t(first));
    at = s.m.bin(c, Bin::Add, at, k);
    return heap_slot(root, at, sampler);
}

V Lower::heap_index(Site load, uint8_t first, bool sampler) {
    const auto a = scalar.find(load);
    if (a == scalar.end()) throw Refused{"an untracked descriptor load"};
    const auto* rp = layout_at(x.native, a->second.param);
    if (!rp || !(rp->root == RootType::Table || rp->root == RootType::ResourceHeap || rp->root == RootType::SamplerHeap))
        throw Refused{"a descriptor outside the heaps"};
    const RootType root = rp->root;
    const ir::Inst& li = x.p.blocks[load.first].insts[load.second];
    const auto& f = li.fields;
    if (f.form != VICIOUS_GFX10_F_SMEM || !is_scalar(f.base)) throw Refused{"a descriptor load"};
    const size_t c = cur;
    const auto base = read_of(li, ir::S(f.base.a));
    if (!base) throw Refused{"a descriptor load"};
    V addr = i32_of(*base);
    const V k = s.m.i32(uint32_t(f.offset) + 4 * uint32_t(first));
    addr = s.m.bin(c, Bin::Add, addr, k);
    if (!null_soffset(f.soffset)) {
        const V so = operand(li, f.soffset);
        addr = s.m.bin(c, Bin::Add, addr, so);
    }
    return heap_slot(root, addr, sampler);
}

V Lower::heap_slot(RootType root, V addr, bool sampler) {
    const size_t c = cur;
    const V shift = s.m.i32(sampler ? 4 : 5);
    const V index = s.m.bin(c, Bin::LShr, addr, shift);
    if (sampler) return index;
    const Ty i32t = s.t.i32;
    if (root == RootType::Table) {
        const V two = s.m.i32(2);
        const V byte = s.m.bin(c, Bin::Shl, index, two);
        const V h = s.root_srv_handle(SLOT_TABLES);
        const V iu = s.m.undef(i32t);
        const V mask = s.m.i8(1);
        const V align = s.m.i32(4);
        const V r = s.op(c, "rawBufferLoad.f32", Attr::ReadOnly, s.t.res_ret, 139, {h, byte, iu, mask, align});
        const V f = s.m.extract(c, r, 0);
        return as_int(f);
    }
    if (root == RootType::ResourceHeap) {
        const uint32_t limit = view_title_limit();
        if (limit == 0) return index;
        const V end = s.m.i32(limit);
        return s.op(c, "binary.i32", Attr::ReadNone, i32t, 40, {index, end});
    }
    return index;
}

}  // namespace vicious::shader::emit
