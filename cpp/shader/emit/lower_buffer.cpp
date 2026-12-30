// The lowering's buffer instructions: raw, typed, byte and 16-bit loads and
// stores, typed-format loads, buffer atomics and constant buffers reached
// through a buffer descriptor (see lower.h).
#include <string>

#include "shader/emit/notes.h"
#include "shader/emit/lower.h"

namespace vicious::shader::emit {

using ir::Operand;
using native::ResourceKind;

bool raw_lane_read(const ir::Inst& in, const native::UsedResource& view) {
    const auto& f = in.fields;
    const std::string_view name = in.name;
    if (f.lds || f.tfe || !(ir::starts(name, "buffer_load_") || ir::starts(name, "tbuffer_load_"))) return false;
    if (ir::has(name, "_format_")) return f.has_format && !f.idxen;
    return !f.idxen || view.stride == 1 || (view.stride >= 4 && view.stride % 4 == 0);
}

void Lower::buffer(const ir::Inst& in, size_t b, size_t i) {
    const auto& f = in.fields;
    const std::string_view name = in.name;
    if (name == "buffer_gl0_inv" || name == "buffer_gl1_inv") return;
    if (f.lds || f.tfe) throw Refused{"a buffer access to LDS or with tfe"};
    if (f.has_format && !ir::starts(name, "tbuffer_load_format_")) throw Refused{in.name.data()};
    const Site site{b, i};
    const auto g = guard(b, i);
    const size_t c = cur;
    const bool store = ir::starts(name, "buffer_store_");
    std::optional<uint32_t> atomic;
    if (ir::starts(name, "buffer_atomic_")) {
        const std::string_view op = name.substr(14);
        if (op == "add") atomic = 0;
        else if (op == "and") atomic = 1;
        else if (op == "or") atomic = 2;
        else if (op == "xor") atomic = 3;
        else if (op == "smin") atomic = 4;
        else if (op == "smax") atomic = 5;
        else if (op == "umin") atomic = 6;
        else if (op == "umax") atomic = 7;
        else if (op == "swap") atomic = 8;
        else if (op == "cmpswap") atomic = UINT32_MAX;
        else throw Refused{in.name.data()};
    }
    std::optional<std::pair<uint32_t, bool>> narrow;
    if (name == "buffer_load_ubyte" || name == "buffer_store_byte") narrow = std::pair{8u, false};
    else if (name == "buffer_load_sbyte") narrow = std::pair{8u, true};
    else if (name == "buffer_load_ushort" || name == "buffer_store_short") narrow = std::pair{16u, false};
    else if (name == "buffer_load_sshort") narrow = std::pair{16u, true};
    const bool d16 = ir::starts(name, "buffer_") && ir::has(name, "_format_d16_");
    // A typed-format load's 16-bit form (below).
    const bool typed_d16 = ir::starts(name, "tbuffer_") && ir::has(name, "_format_d16_");
    std::string plain(name);
    for (size_t at = plain.find("_format_d16_"); at != std::string::npos; at = plain.find("_format_d16_", at))
        plain.replace(at, 12, "_format_");
    const std::string_view pv = plain;
    std::optional<std::string_view> rest;
    if (ir::starts(pv, "buffer_load_")) rest = pv.substr(12);
    else if (ir::starts(pv, "buffer_store_")) rest = pv.substr(13);
    else if (ir::starts(pv, "tbuffer_load_")) rest = pv.substr(13);
    bool typed;
    uint32_t count;
    if (atomic || narrow) typed = false, count = 1;
    else if (rest == "dword") typed = false, count = 1;
    else if (rest == "dwordx2") typed = false, count = 2;
    else if (rest == "dwordx3") typed = false, count = 3;
    else if (rest == "dwordx4") typed = false, count = 4;
    else if (rest == "format_x") typed = true, count = 1;
    else if (rest == "format_xy") typed = true, count = 2;
    else if (rest == "format_xyz") typed = true, count = 3;
    else if (rest == "format_xyzw") typed = true, count = 4;
    else throw Refused{in.name.data()};
    if (!is_vector(f.addr)) throw Refused{"a buffer address"};
    const uint8_t areg = f.addr.a;
    auto vaddr = [&](uint8_t k) {
        const auto v = read_of(in, ir::V(areg + k));
        if (!v) throw Refused{"a buffer address"};
        return i32_of(*v);
    };
    std::optional<V> index;
    if (f.idxen) index = vaddr(0);
    V off = s.m.i32(uint32_t(f.offset));
    if (f.offen) {
        const V o = vaddr(f.idxen ? 1 : 0);
        off = s.m.bin(c, Bin::Add, off, o);
    }
    if (!((is_scalar(f.soffset) && f.soffset.a == NULL_) || (is_const(f.soffset) && f.soffset.a == 128))) {
        const V so = operand(in, f.soffset);
        off = s.m.bin(c, Bin::Add, off, so);
    }
    const auto dsc = descriptors.find({site, false});
    if (dsc == descriptors.end()) throw Refused{"an untracked buffer"};
    const resource::Source& src = *dsc->second;
    const native::UsedResource* used = used_kind(src);
    // A view of 32-bit unsigned words the program's rule names (unsigned_views_table): read and
    // written as unsigned integers through an unsigned handle, the bits as they are.
    const auto unsigned_place = by_hash::current_lowering().unsigned_view;
    const bool scalar_uint = typed && !d16 && used && used->kind.kind == ResourceKind::Uav && unsigned_place &&
                             *unsigned_place == std::pair<uint8_t, uint32_t>{used->user_data, used->table_offset_dwords} &&
                             [&] {
                                 const auto place = table_place(src);
                                 return place && place->second == used->table_offset_dwords;
                             }();
    const auto half = typed && !scalar_uint ? half_place(src, in) : std::nullopt;
    const bool halves_ = half.has_value() || scalar_uint;
    const auto [base, extra] = built_offset(src);
    if (base != 0) {
        const V bv = s.m.i32(base);
        off = s.m.bin(c, Bin::Add, off, bv);
    }
    if (extra) off = s.m.bin(c, Bin::Add, off, *extra);
    if (const auto stride = slot_stride(src); stride && index && !typed && !used) {
        const V at = s.m.bin(c, Bin::Mul, *index, *stride);
        off = s.m.bin(c, Bin::Add, at, off);
        index.reset();
    }
    if (index && used && !typed && used->kind.kind != ResourceKind::Cbv && used->stride >= 4 && used->stride % 4 == 0) {
        const V k = s.m.i32(used->stride);
        const V at = s.m.bin(c, Bin::Mul, *index, k);
        off = s.m.bin(c, Bin::Add, at, off);
        index.reset();
    }
    if (used && used->kind.kind == ResourceKind::Cbv && !typed) {
        V byte = off;
        if (index) {
            const V sixteen = s.m.i32(16);
            const V rows = s.m.bin(c, Bin::Mul, *index, sixteen);
            byte = s.m.bin(c, Bin::Add, rows, off);
        }
        if (!is_vector(f.data)) throw Refused{"a buffer result"};
        const uint8_t reg = f.data.a;
        const auto placed = table_constants(src);
        if (placed) note_constants(src, std::nullopt);
        const V h = placed ? placed->first : handle(src, false, {13, 0x10000});
        if (narrow) {
            // A byte or 16 bits: cut out of the dword, or the two, they lie in.
            if (store) throw Refused{"a store to constants"};
            notes().narrow_constants = true;
            const auto [bits, is_signed] = *narrow;
            auto dword = [&](V at) { return placed ? constants_dword(h, placed->second, at) : cbuffer_dword(h, at); };
            const V k3 = s.m.i32(3);
            const V within = s.m.bin(c, Bin::And, byte, k3);
            V xv = s.m.bin(c, Bin::LShr, dword(byte), s.m.bin(c, Bin::Shl, within, k3));
            if (bits == 16) {
                const V next = dword(s.m.bin(c, Bin::Add, byte, k3));
                const V high = s.m.bin(c, Bin::Shl, next, s.m.i32(8));
                const V straddles = s.m.cmp(c, pred::EQ, within, k3);
                xv = s.m.bin(c, Bin::Or, xv, s.m.select(c, straddles, high, s.m.i32(0)));
            }
            const V up = s.m.i32(32 - bits);
            xv = s.m.bin(c, Bin::Shl, xv, up);
            xv = s.m.bin(c, is_signed ? Bin::AShr : Bin::LShr, xv, up);
            write(in, ir::V(reg), xv, g);
            return;
        }
        for (uint32_t k = 0; k < count; ++k) {
            const V four = s.m.i32(4 * k);
            const V a = s.m.bin(c, Bin::Add, byte, four);
            const V xv = placed ? constants_dword(h, placed->second, a) : cbuffer_dword(h, a);
            write(in, ir::V(reg + uint8_t(k)), xv, g);
        }
        return;
    }
    const bool uav = store || atomic || (used && used->kind.kind == ResourceKind::Uav);
    const uint32_t u = uav ? 0x1000 : 0;
    const V iu = s.m.undef(s.t.i32);
    if (!typed && index && used && used->stride == 1) {
        off = s.m.bin(c, Bin::Add, *index, off);
        index.reset();
    }
    // A raw read of a table's buffer the program has at a root SRV; else through the view of its
    // list, past the bytes that view begins early by.
    const bool raw = (!typed || f.has_format) && !index;
    const auto straight = raw && !uav ? direct_buffer(src) : std::nullopt;
    if (raw && !straight)
        if (const auto shift = view_shift(src)) off = shifted(off, *shift);
    const auto raw_handle = [&] { return straight ? *straight : handle(src, false, {11 | u, 0}); };
    if (narrow) {
        const auto [bits, is_signed] = *narrow;
        if (index) throw Refused{"a byte or 16-bit buffer access by index"};
        const V byte = off;
        const V h = raw_handle();
        const V k3 = s.m.i32(3);
        const V within = s.m.bin(c, Bin::And, byte, k3);
        const V aligned = s.m.bin(c, Bin::Sub, byte, within);
        const V shift = s.m.bin(c, Bin::Shl, within, k3);
        const V four = s.m.i32(4);
        const V next = s.m.bin(c, Bin::Add, aligned, four);
        const V ones = s.m.i32(bits == 8 ? 0xff : 0xffff);
        const V zero = s.m.i32(0);
        const V k8 = s.m.i32(8);
        const V straddles = s.m.cmp(c, pred::EQ, within, k3);
        if (!store) {
            const V mask = s.m.i8(1);
            const V align = s.m.i32(4);
            auto dword = [&](V at) {
                const V r = s.op(c, "rawBufferLoad.f32", Attr::ReadOnly, s.t.res_ret, 139, {h, at, iu, mask, align});
                const V fv = s.m.extract(c, r, 0);
                return as_int(fv);
            };
            const V low = dword(aligned);
            V xv = s.m.bin(c, Bin::LShr, low, shift);
            if (bits == 16) {
                V high = dword(next);
                high = s.m.bin(c, Bin::Shl, high, k8);
                high = s.m.select(c, straddles, high, zero);
                xv = s.m.bin(c, Bin::Or, xv, high);
            }
            xv = s.m.bin(c, Bin::And, xv, ones);
            if (is_signed) {
                const V up = s.m.i32(32 - bits);
                xv = s.m.bin(c, Bin::Shl, xv, up);
                xv = s.m.bin(c, Bin::AShr, xv, up);
            }
            if (!is_vector(f.data)) throw Refused{"a buffer result"};
            write(in, ir::V(f.data.a), xv, g);
            return;
        }
        if (!ir::present(f.data)) throw Refused{"buffer store data"};
        V v = vgprs(in, f.data, 1)[0];
        v = s.m.bin(c, Bin::And, v, ones);
        const V all = s.m.i32(UINT32_MAX);
        const V clear = s.m.bin(c, Bin::Shl, ones, shift);
        const V keep = s.m.bin(c, Bin::Xor, clear, all);
        const V set = s.m.bin(c, Bin::Shl, v, shift);
        const V keep_next = s.m.i32(0xffffff00u);
        const V set_next = s.m.bin(c, Bin::LShr, v, k8);
        const V and_ = s.m.i32(1);
        const V or_ = s.m.i32(2);
        const Ty i32t = s.t.i32;
        const auto at = begin_guarded(g);
        for (const auto& [op, xv] : {std::pair{and_, keep}, std::pair{or_, set}})
            s.op(cur, "atomicBinOp.i32", Attr::NoUnwind, i32t, 78, {h, op, aligned, iu, iu, xv});
        if (bits == 16) {
            const auto second = begin_guarded(straddles);
            for (const auto& [op, xv] : {std::pair{and_, keep_next}, std::pair{or_, set_next}})
                s.op(cur, "atomicBinOp.i32", Attr::NoUnwind, i32t, 78, {h, op, next, iu, iu, xv});
            end_guarded(second, {});
        }
        end_guarded(at, {});
        return;
    }
    if (atomic) {
        const uint32_t op = *atomic;
        if (!ir::present(f.data)) throw Refused{"buffer atomic data"};
        const Operand& d = f.data;
        const auto vals_ = vgprs(in, d, op == UINT32_MAX ? 2 : 1);
        if (index) throw Refused{"a structured buffer of unknown stride"};
        const V h = handle(src, false, {11 | u, 0});
        const std::array<V, 3> coords{off, iu, iu};
        if (!is_vector(d)) throw Refused{"buffer atomic data"};
        const uint8_t reg = d.a;
        const bool returns = f.glc;
        V old;
        const auto rv = read_of(in, ir::V(reg));
        if (rv && returns) old = i32_of(*rv);
        else old = s.m.i32(0);
        const auto at = begin_guarded(g);
        const Ty i32t = s.t.i32;
        V r;
        if (op == UINT32_MAX) {
            std::vector<V> args{h};
            args.insert(args.end(), coords.begin(), coords.end());
            args.push_back(vals_[1]);
            args.push_back(vals_[0]);
            r = s.op(cur, "atomicCompareExchange.i32", Attr::NoUnwind, i32t, 79, std::move(args));
        } else {
            std::vector<V> args{h};
            args.push_back(s.m.i32(op));
            args.insert(args.end(), coords.begin(), coords.end());
            args.push_back(vals_[0]);
            r = s.op(cur, "atomicBinOp.i32", Attr::NoUnwind, i32t, 78, std::move(args));
        }
        r = end_guarded(at, {{r, old}})[0];
        if (returns) write(in, ir::V(reg), r, std::nullopt);
        return;
    }
    if (store) {
        const uint32_t nregs = d16 ? (count + 1) / 2 : count;
        if (!ir::present(f.data)) throw Refused{"buffer store data"};
        auto vals_ = vgprs(in, f.data, uint8_t(nregs));
        if (d16) {
            std::vector<V> wide;
            for (uint32_t k = 0; k < count; ++k) {
                V xv = vals_[k / 2];
                if (k % 2 == 1) {
                    const V k16 = s.m.i32(16);
                    xv = s.m.bin(c, Bin::LShr, xv, k16);
                }
                if (halves_) {
                    const V low = s.m.i32(0xffff);
                    wide.push_back(s.m.bin(c, Bin::And, xv, low));
                    continue;
                }
                const Ty f32t = s.t.f32;
                const V fv = s.op(c, "legacyF16ToF32", Attr::ReadNone, f32t, 131, {xv});
                wide.push_back(as_int(fv));
            }
            vals_ = std::move(wide);
        }
        std::vector<V> args;
        uint32_t op;
        const char* nm;
        if (typed) {
            if (count != 4 || f.offen || f.offset != 0)
                throw Refused{"a typed buffer store of some channels or at an offset"};
            if (scalar_uint) {
                // (DXIL takes a full typed-store mask for a one-channel view too)
                args.push_back(handle(src, false, {10 | u, 0x105}));
                const V zero = s.m.i32(0);
                args.push_back(index ? *index : zero);
                args.push_back(iu);
                args.insert(args.end(), vals_.begin(), vals_.end());
                op = 69, nm = "bufferStore.i32";
            } else if (half) {
                half_views.insert(*half);
                half_accesses += 1;
                args.push_back(handle(src, false, {10 | u, 0x405}));
                const V zero = s.m.i32(0);
                args.push_back(index ? *index : zero);
                args.push_back(iu);
                args.insert(args.end(), vals_.begin(), vals_.end());
                op = 69, nm = "bufferStore.i32";
            } else {
                args.push_back(handle(src, false, {10 | u, 0x409}));
                const V zero = s.m.i32(0);
                args.push_back(index ? *index : zero);
                args.push_back(iu);
                for (const V xv : vals_) args.push_back(as_float(xv));
                op = 69, nm = "bufferStore.f32";
            }
        } else {
            if (index) throw Refused{"a structured buffer of unknown stride"};
            args.push_back(handle(src, false, {11 | u, 0}));
            args.push_back(off);
            args.push_back(iu);
            args.insert(args.end(), vals_.begin(), vals_.end());
            args.resize(3 + 4, iu);
            op = 140, nm = "rawBufferStore.i32";
        }
        args.push_back(s.m.i8(typed ? 0xF : uint8_t((1u << count) - 1)));
        if (!typed) args.push_back(s.m.i32(4));
        const auto at = begin_guarded(g);
        const Ty void_ = s.t.void_;
        s.op(cur, nm, Attr::NoUnwind, void_, op, std::move(args));
        end_guarded(at, {});
        return;
    }
    if (f.has_format) {
        if (index) throw Refused{"a typed-format load by index"};
        const V h = raw_handle();
        if (!is_vector(f.data)) throw Refused{"a buffer result"};
        const uint8_t reg = f.data.a;
        const auto xs = format_load(h, off, f.format, count);
        if (typed_d16) {
            // Two 16-bit channels per VGPR, low half first: an integer
            // format's low 16 bits, any other's value as a half.
            const auto fmt = buffer_format(f.format);
            if (!fmt) throw Refused{"a buffer format"};
            const bool integer = fmt->second == Numeric::Uint || fmt->second == Numeric::Sint;
            const V k16 = s.m.i32(16);
            const V low = s.m.i32(0xffff);
            for (uint32_t k = 0; k < (count + 1) / 2; ++k) {
                std::optional<V> xv;
                for (uint32_t ch = std::min(2 * k + 2, count); ch-- > 2 * k;) {
                    if (ch >= xs.size()) throw Refused{"a channel"};
                    const V v = xs[ch];
                    const V h16 = integer ? s.m.bin(c, Bin::And, v, low) : f16_short(as_float(v), false, false);
                    if (xv) {
                        const V hi = s.m.bin(c, Bin::Shl, *xv, k16);
                        xv = s.m.bin(c, Bin::Or, h16, hi);
                    } else {
                        xv = h16;
                    }
                }
                write(in, ir::V(reg + uint8_t(k)), *xv, g);
            }
            return;
        }
        for (size_t k = 0; k < xs.size(); ++k) write(in, ir::V(reg + uint8_t(k)), xs[k], g);
        return;
    }
    V r;
    if (typed) {
        if (f.offen || off.kind == V::Inst || f.offset != 0) throw Refused{"a typed buffer load at an offset"};
        if (uav) s.flags |= flags::TYPED_UAV_LOADS;
        const V zero = s.m.i32(0);
        const V idx = index ? *index : zero;
        if (half || scalar_uint) {
            if (half) {
                half_views.insert(*half);
                half_accesses += 1;
            }
            const V h = handle(src, false, {10 | u, scalar_uint ? 0x105u : 0x405u});
            const Ty i32t = s.t.i32;
            const Ty ret = s.m.named_struct("dx.types.ResRet.i32", {i32t, i32t, i32t, i32t, i32t});
            r = s.op(c, "bufferLoad.i32", Attr::ReadOnly, ret, 68, {h, idx, iu});
        } else {
            const V h = handle(src, false, {10 | u, 0x409});
            r = s.op(c, "bufferLoad.f32", Attr::ReadOnly, s.t.res_ret, 68, {h, idx, iu});
        }
    } else {
        const V mask = s.m.i8(uint8_t((1u << count) - 1));
        const V align = s.m.i32(4);
        if (index) throw Refused{"a structured buffer of unknown stride"};
        const V h = raw_handle();
        r = s.op(c, "rawBufferLoad.f32", Attr::ReadOnly, s.t.res_ret, 139, {h, off, iu, mask, align});
    }
    if (!is_vector(f.data)) throw Refused{"a buffer result"};
    const uint8_t reg = f.data.a;
    if (d16) {
        const V k16 = s.m.i32(16);
        for (uint32_t k = 0; k < (count + 1) / 2; ++k) {
            std::optional<V> xv;
            for (uint32_t ch = std::min(2 * k + 2, count); ch-- > 2 * k;) {
                const V fv = s.m.extract(c, r, ch);
                V h;
                if (halves_) {
                    const V low = s.m.i32(0xffff);
                    h = s.m.bin(c, Bin::And, fv, low);
                } else {
                    h = f16_short(fv, false, false);
                }
                if (xv) {
                    const V hi = s.m.bin(c, Bin::Shl, *xv, k16);
                    xv = s.m.bin(c, Bin::Or, h, hi);
                } else {
                    xv = h;
                }
            }
            write(in, ir::V(reg + uint8_t(k)), *xv, g);
        }
        return;
    }
    for (uint32_t k = 0; k < count; ++k) {
        V xv = s.m.extract(c, r, k);
        if (!halves_) xv = as_int(xv);
        write(in, ir::V(reg + uint8_t(k)), xv, g);
    }
}

}  // namespace vicious::shader::emit
