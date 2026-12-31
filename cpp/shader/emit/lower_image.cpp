// Lowering's cave wall grunts: one breaths, put aways, bigness askings, hauls, tastes (with derivatives, bias,
// comparison, cube faces) and gathers (spy lower.h).
#include <bit>

#include "shader/emit/by_hash.h"
#include "shader/emit/env.h"
#include "shader/emit/lower.h"
#include "shader/emit/sampler.h"

namespace vicious::shader::emit {

using ir::Operand;
using native::ResourceKind;

namespace {

// If so old cave's immediate taster with grunt words 0 and 2 grabs point taste by rounding scaled coordinate, from
// one height: truncation seed (grunt word 0, seed 27) sweep, point magnification and minification (grunt word 2,
// seeds 20-23), and point mip filter or empty paw (grunt word 2, seeds 26-27): linear one blends two heights, and
// drag sized for one.
bool point_rounds(uint32_t word0, uint32_t word2) {
    return (word0 & (1u << 27)) == 0 && (word2 >> 20 & 0xF) == 0 && (word2 >> 26 & 3) <= 1;
}

}  // Namespace

void Lower::image(const ir::Inst& in, size_t b, size_t i) {
    const auto& f = in.fields;
    if (f.tfe || f.lwe) throw Refused{"an image access with tfe or lwe"};
    const std::string_view name = in.name;
    const uint32_t dmask = f.dmask == 0 ? 1 : f.dmask;
    const bool a16 = f.a16;
    const bool d16 = f.d16;
    const bool unorm = f.unorm;
    const Operand& data = f.data;
    const Site site{b, i};
    const auto g = guard(b, i);
    const size_t c = cur;
    uint32_t kind;
    size_t coords;
    switch (f.dim) {
    case 0: kind = 1, coords = 1; break;
    case 1: kind = 2, coords = 2; break;
    case 2: kind = 4, coords = 3; break;
    case 3:
        if (!(ir::starts(name, "image_sample") || ir::starts(name, "image_gather") || name == "image_get_resinfo"))
            throw Refused{"an image dimension (cube loads or MSAA)"};
        kind = 5, coords = 3;
        break;
    case 4: kind = 6, coords = 2; break;
    case 5: kind = by_hash::array_kind(name, in.machine.offset), coords = 3; break;
    default: throw Refused{"an image dimension (cube loads or MSAA)"};
    }
    std::vector<uint8_t> regs;
    for (uint32_t k = 0; k < f.list_len; ++k)
        if (is_vector(f.list[k]))
            for (uint8_t d = 0; d < f.list[k].b; ++d) regs.push_back(uint8_t(f.list[k].a + d));
    auto addr_u32 = [&](size_t reg_idx) {
        if (reg_idx >= regs.size()) throw Refused{"an image address"};
        const auto v = read_of(in, ir::V(regs[reg_idx]));
        if (!v) throw Refused{"an image address"};
        return i32_of(*v);
    };
    auto addr_packed = [&](size_t base_reg, size_t k) {
        const V xv = addr_u32(base_reg + (a16 ? k / 2 : k));
        if (!a16) return xv;
        const size_t cc = cur;
        const V sh = s.m.i32(16 * uint32_t(k % 2));
        const V mask = s.m.i32(0xFFFF);
        const V t = s.m.bin(cc, Bin::LShr, xv, sh);
        return s.m.bin(cc, Bin::And, t, mask);
    };
    auto addr_val = [&](size_t k) { return addr_packed(0, k); };
    const auto ds = descriptors.find({site, false});
    if (ds == descriptors.end()) throw Refused{"an untracked image"};
    const resource::Source& src = *ds->second;
    const bool store = ir::starts(name, "image_store");
    bool uav = store;
    if (!uav)
        if (const auto* u = used_kind(src)) uav = u->kind.kind == ResourceKind::Uav;
    const std::pair<uint32_t, uint32_t> props{kind | (uav ? 0x1000u : 0u), 0x409};
    if (ir::starts(name, "image_atomic_")) {
        const std::string_view op = name.substr(13);
        uint32_t code;
        if (op == "add" || op == "sub") code = 0;
        else if (op == "and") code = 1;
        else if (op == "or") code = 2;
        else if (op == "xor") code = 3;
        else if (op == "smin") code = 4;
        else if (op == "smax") code = 5;
        else if (op == "umin") code = 6;
        else if (op == "umax") code = 7;
        else if (op == "swap") code = 8;
        else if (op == "cmpswap") code = UINT32_MAX;
        else throw Refused{in.name.data()};
        if (d16 || a16) throw Refused{"a 16-bit image atomic"};
        const bool compare = code == UINT32_MAX;
        bool wide;
        if ((!compare && dmask == 1) || (compare && dmask == 3)) wide = false;
        else if ((!compare && dmask == 3) || (compare && dmask == 15)) wide = true;
        else throw Refused{"an image atomic data mask"};
        const V iu = s.m.undef(s.t.i32);
        std::vector<V> cs(3, iu);
        for (size_t k = 0; k < coords && k < 3; ++k) cs[k] = addr_val(k);
        if (!is_vector(data)) throw Refused{"image atomic data"};
        const uint8_t reg = data.a;
        const uint8_t width = wide ? 2 : 1;
        const auto vals_ = vgprs(in, data, compare ? 2 * width : width);
        Ty ty;
        uint32_t component;
        if (wide) {
            s.flags |= flags::INT64 | flags::ATOMIC_TYPED64 | flags::ATOMIC_HEAP64;
            ty = s.m.int_(64);
            component = 0x107;  // One uint64_t in R32G32_UINT window hole
        } else {
            ty = s.t.i32;
            component = 0x105;
        }
        const V original = wide ? join64(vals_[0], vals_[1]) : vals_[0];
        V value = original;
        if (op == "sub") {
            const V zero = s.m.int_const(ty, 0);
            value = s.m.bin(c, Bin::Sub, zero, original);
        }
        const V h = handle(src, false, {kind | 0x1000, component});
        std::vector<V> args{h};
        const char* intrinsic;
        uint32_t opcode;
        if (compare) {
            const V comparand = wide ? join64(vals_[2], vals_[3]) : vals_[1];
            args.insert(args.end(), cs.begin(), cs.end());
            args.push_back(comparand);
            args.push_back(value);
            intrinsic = wide ? "atomicCompareExchange.i64" : "atomicCompareExchange.i32";
            opcode = 79;
        } else {
            args.push_back(s.m.i32(code));
            args.insert(args.end(), cs.begin(), cs.end());
            args.push_back(value);
            intrinsic = wide ? "atomicBinOp.i64" : "atomicBinOp.i32";
            opcode = 78;
        }
        const auto at = begin_guarded(g);
        const V r = s.op(cur, intrinsic, Attr::NoUnwind, ty, opcode, std::move(args));
        if (f.glc) {
            const V old = end_guarded(at, {{r, original}})[0];
            if (wide) {
                const auto [lo, hi] = split64(old);
                write(in, ir::V(reg), lo, std::nullopt);
                write(in, ir::V(reg + 1), hi, std::nullopt);
            } else {
                write(in, ir::V(reg), old, std::nullopt);
            }
        } else {
            end_guarded(at, {});
        }
        return;
    }
    if (store) {
        if (name != "image_store") throw Refused{"an image store to a mip level"};
        if (dmask != 0xF) throw Refused{"an image store of some channels"};
        const V iu = s.m.undef(s.t.i32);
        std::vector<V> cs(3, iu);
        for (size_t k = 0; k < coords && k < 3; ++k) cs[k] = addr_val(k);
        if (!is_vector(data)) throw Refused{"image store data"};
        const uint8_t reg = data.a;
        std::vector<V> vals_;
        for (uint8_t k = 0; k < 4; ++k) {
            const uint8_t r = d16 ? k / 2 : k;
            const auto v = read_of(in, ir::V(reg + r));
            if (!v) throw Refused{"image store data"};
            if (d16) {
                V xv = i32_of(*v);
                if (k % 2 == 1) {
                    const V k16 = s.m.i32(16);
                    xv = s.m.bin(cur, Bin::LShr, xv, k16);
                }
                const Ty f32t = s.t.f32;
                vals_.push_back(nan_scrub_stored(s.op(cur, "legacyF16ToF32", Attr::ReadNone, f32t, 131, {xv})));
            } else {
                // Hydrogen moon 8.7i: NaN scrubbed.
                const bool known = floats.find(*v) != floats.end();
                const V fv = float_of(*v);
                if (known) vals_.push_back(nan_scrub_stored(fv));
                else if (whole_numbers.holds(*v)) vals_.push_back(fv);
                else vals_.push_back(nan_scrub_bits(fv));
            }
        }
        const V h = handle(src, false, props);
        // (Counted before door: what counted this rock swung at tail of it too.)
        std::optional<Baskets> own;
        if (by_hash::current_lowering().own_baskets && f.dim == 2 && !a16 && regs.size() > 1)
            own = own_baskets(read_of(in, ir::V(regs[0])), read_of(in, ir::V(regs[1])));
        const auto at = begin_guarded(g);
        std::optional<BasketRound> round;
        if (own) {
            round = begin_baskets(s, cur, *own);
            cs[0] = round->x, cs[1] = round->y, cur = round->inside;
        }
        std::vector<V> args{h};
        args.insert(args.end(), cs.begin(), cs.end());
        args.insert(args.end(), vals_.begin(), vals_.end());
        args.push_back(s.m.i8(0xF));
        const Ty void_ = s.t.void_;
        s.op(cur, "textureStore.f32", Attr::NoUnwind, void_, 67, std::move(args));
        if (round) cur = end_baskets(s, *round);
        end_guarded(at, {});
        return;
    }
    const bool has_cl = ir::ends(name, "_cl");
    uint32_t op;
    bool sample;
    if (name == "image_sample" || name == "image_sample_o" || name == "image_sample_cl") op = 60, sample = true;
    else if (name == "image_sample_lz" || name == "image_sample_l" || name == "image_sample_lz_o") op = 62, sample = true;
    else if (name == "image_sample_b" || name == "image_sample_b_cl") op = 61, sample = true;
    else if (name == "image_sample_c_lz") op = 65, sample = true;
    else if (name == "image_sample_d" || name == "image_sample_d_cl") op = 63, sample = true;
    else if (name == "image_get_lod" && s.pixel) op = 81, sample = true;
    else if (name == "image_sample_c" && s.pixel) op = 64, sample = true;
    else if (name == "image_sample_c_cl" && s.pixel) op = 64, sample = true;
    else if (name == "image_gather4" || name == "image_gather4_lz" || name == "image_gather4_lz_o" ||
             name == "image_gather4_l" || name == "image_gather4_l_o")
        op = 73, sample = true;
    else if (name == "image_load" || name == "image_load_mip") op = 66, sample = false;
    else if (name == "image_get_resinfo") op = 72, sample = false;
    else throw Refused{in.name.data()};
    if (op == 72) {
        const V h = handle(src, false, props);
        const V mip = uav ? s.m.undef(s.t.i32) : addr_val(0);
        const Ty i32t = s.t.i32;
        const Ty dims = s.m.named_struct("dx.types.Dimensions", {i32t, i32t, i32t, i32t});
        const V d = s.op(c, "getDimensions", Attr::ReadOnly, dims, 72, {h, mip});
        const V one = s.m.i32(1);
        std::array<bool, 4> present;
        if (kind == 1) present = {true, false, false, true};
        else if (kind == 2 || kind == 5 || kind == 6) present = {true, true, false, true};
        else present = {true, true, true, true};
        if (!is_vector(data)) throw Refused{"an image result"};
        const uint8_t reg = data.a;
        uint8_t k = 0;
        for (uint32_t ch = 0; ch < 4; ++ch) {
            if ((dmask >> ch & 1) == 0) continue;
            const V xv = ((ch == 3 && uav) || !present[ch]) ? one : s.m.extract(c, d, ch);
            write(in, ir::V(reg + k), xv, g);
            ++k;
        }
        return;
    }
    if (uav && op != 66) throw Refused{"sampling a UAV"};
    const V h = handle(src, false, props);
    const V fu = s.m.undef(s.t.f32);
    const V iu = s.m.undef(s.t.i32);
    std::optional<std::array<V, 4>> gathered;
    std::array<std::optional<V>, 3> sharpened;  // Paint, where sniff sharpened
    std::optional<V> chosen;
    std::vector<V> rs;
    if (sample) {
        const auto sd = descriptors.find({site, true});
        if (sd == descriptors.end()) throw Refused{"an untracked sampler"};
        const resource::Source& ss = *sd->second;
        const bool cmp = op == 64 || op == 65;
        if (cmp && (a16 || std::popcount(dmask) != 1))
            throw Refused{"a comparison sample of 16-bit coordinates or several channels"};
        const std::pair<uint32_t, uint32_t> sprops{14u | (cmp ? 0x8000u : 0u), 0};
        std::vector<V> shs;
        if (auto picked = chosen_samplers(ss, sprops)) {
            chosen = picked->second;
            shs = std::move(picked->first);
        } else {
            shs = {handle(ss, true, sprops)};
        }
        const V sh = shs[0];
        const bool offset_word = ir::ends(name, "_o");
        const size_t first =
            size_t(offset_word) + size_t(ir::starts(name, "image_sample_b")) + size_t(cmp);
        const size_t spatial = coords - size_t(kind == 6 || kind == 7);
        const bool cube = kind == 5 || kind == 9;
        const size_t grads = cube ? 2 : spatial;
        const size_t deriv_regs = op == 63 ? (a16 ? (grads + 1) / 2 : grads) : 0;
        const size_t coord_base = first + 2 * deriv_regs;
        auto to_float = [&](V xv) {
            if (a16) {
                const Ty ft = s.t.f32;
                return s.op(cur, "legacyF16ToF32", Attr::ReadNone, ft, 131, {xv});
            }
            return as_float(xv);
        };
        if (cube && (unorm || op == 81)) throw Refused{"a cube sample with texel coordinates or a level query"};
        // Height asking (image_get_lod) grabs spatial coordinates just: chant dances no row of stones slice pocket
        // for it.
        const size_t read_coords = op == 81 ? spatial : coords;
        auto make_coords = [&](const std::vector<V>& raw) {
            std::vector<V> cs(4, fu);
            for (size_t k = 0; k < read_coords && k < 4; ++k) {
                V xv = raw[a16 ? k / 2 : k];
                if (a16) {
                    const size_t cc = cur;
                    const V sh16 = s.m.i32(16 * uint32_t(k % 2));
                    const V mask = s.m.i32(0xFFFF);
                    const V t = s.m.bin(cc, Bin::LShr, xv, sh16);
                    xv = s.m.bin(cc, Bin::And, t, mask);
                }
                cs[k] = to_float(xv);
            }
            if (cube) {
                V slice = fu;
                const auto dir = cube_direction(cs[0], cs[1], cs[2], kind == 9 ? &slice : nullptr);
                std::copy(dir.begin(), dir.end(), cs.begin());
                cs[3] = slice;
            }
            if (unorm) {
                const Ty i32t = s.t.i32;
                const Ty dims = s.m.named_struct("dx.types.Dimensions", {i32t, i32t, i32t, i32t});
                const V z = s.m.i32(0);
                const V d = s.op(c, "getDimensions", Attr::ReadOnly, dims, 72, {h, z});
                for (size_t k = 0; k < spatial && k < 4; ++k) {
                    V n = s.m.extract(c, d, uint32_t(k));
                    n = s.m.cast(c, Cast::UiToFp, n, s.t.f32);
                    cs[k] = s.m.bin(c, Bin::SDiv, cs[k], n);
                }
            }
            return cs;
        };
        const size_t coord_regs = a16 ? (read_coords + 1) / 2 : read_coords;
        std::vector<V> raw;
        for (size_t j = 0; j < coord_regs; ++j) raw.push_back(addr_u32(coord_base + j));
        std::vector<V> cs = make_coords(raw);
        if (op == 81 && shs.size() > 1) throw Refused{"a level query with a sampler chosen by control flow"};
        if (op == 81) {
            if (!is_vector(data)) throw Refused{"an image result"};
            const uint8_t reg = data.a;
            for (size_t k = spatial; k < cs.size(); ++k) cs[k] = fu;
            const Ty f32t = s.t.f32;
            uint8_t k = 0;
            for (uint32_t ch = 0; ch < 2; ++ch) {
                if ((dmask >> ch & 1) == 0) continue;
                const V clamped = s.m.bool_(ch == 0);
                const V lod = s.op(c, "calculateLOD.f32", Attr::ReadOnly, f32t, 81, {h, sh, cs[0], cs[1], cs[2], clamped});
                const V xv = as_int(lod);
                write(in, ir::V(reg + k), xv, g);
                ++k;
            }
            return;
        }
        const size_t offsets = cube ? 0 : std::min<size_t>(coords - size_t(kind == 6 || kind == 7), 3);
        const V zero = s.m.i32(0);
        std::vector<V> os(3, iu);
        for (size_t k = 0; k < offsets; ++k) os[k] = zero;
        if (offset_word && offsets > 0) {
            const V w = addr_u32(0);
            std::optional<std::vector<int32_t>> folded;
            if (const auto wv = s.m.int_value(w)) {
                const uint32_t wu = uint32_t(*wv);
                std::vector<int32_t> fields;
                bool fits = true;
                for (size_t k = 0; k < offsets; ++k) {
                    int32_t xv = int32_t(wu >> (8 * k) & 0x3F);
                    if (xv >= 32) xv -= 64;
                    fields.push_back(xv);
                    fits &= xv >= -8 && xv <= 7;
                }
                if (fits) folded = std::move(fields);
            }
            if (folded) {
                for (size_t k = 0; k < folded->size() && k < os.size(); ++k) os[k] = s.m.i32(uint32_t((*folded)[k]));
            } else {
                static constexpr std::pair<size_t, uint32_t> AT[3] = {{0, 26}, {1, 18}, {2, 10}};
                for (size_t n = 0; n < offsets; ++n) {
                    const auto [k, at] = AT[n];
                    const V amount = s.m.i32(at);
                    const V t = s.m.bin(c, Bin::Shl, w, amount);
                    const V k26 = s.m.i32(26);
                    os[k] = s.m.bin(c, Bin::AShr, t, k26);
                }
            }
        }
        // Point taster of old cave with truncation seed sweep rounds scaled coordinate to nearest-even on grid of
        // texel, next sun lets fall fraction; big tribe's (D3D's) truncates. PC RDNA2 point tastes sniff home grid of
        // 1/256 of texel, D3D's 8 subtexel seeds; on NVIDIA, u = n * (1 / w) few ULPs up hill cliff sniffs texel
        // before it, where old cave rounds to one behind.
        //
        // For chants rounded_point_samples_table call sounds, coordinates drag up by 1/512 of texel of height big
        // tribe sniffs, half hide that grid step. That drags just coordinates within 1/512 of texel down hill cliff,
        // that rounding grid of 1/256 or coarser hurls to texel behind it; coordinate further down hill sniffs what
        // it sniff before. Each other chant truncates as big tribe. Texel coordinates, implicit heights, cubes,
        // gathers, tasters with linear mip filter, and tasters from meat pile or chosen by control flow walked off
        // lone.
        if (op == 62 && by_hash::current_lowering().rounded_points && !unorm && !cube &&
            shs.size() == 1 && ss.kind == resource::SourceKind::Constant && ss.constant.size() >= 4 &&
            point_rounds(ss.constant[0], ss.constant[2])) {
            const Ty i32t = s.t.i32, f32t = s.t.f32;
            const Ty dims = s.m.named_struct("dx.types.Dimensions", {i32t, i32t, i32t, i32t});
            auto fbits_of = [&](float v) { return s.m.f32(std::bit_cast<uint32_t>(v)); };
            const StaticSampler sampler =
                StaticSampler::from_words({ss.constant[0], ss.constant[1], ss.constant[2], ss.constant[3]});
            // Height big tribe's taster sniffs: named one (0 for _lz) plus taster's bias, within taster's heights,
            // rounded half hide up (D3D's point mip filter), within window hole's. Height 0, with empty paw to
            // counting magic, when taster's heights 0 to 0 (as without mip filter) or for _lz with no bias up and no
            // least height up hill 0.
            const bool named_level = name == "image_sample_l";
            V mip = zero;
            std::optional<V> whole;
            if (!(sampler.max_lod == 0.0f && sampler.min_lod == 0.0f) &&
                !(!named_level && sampler.mip_lod_bias <= 0.0f && sampler.min_lod == 0.0f)) {
                const V bias = fbits_of(sampler.mip_lod_bias);
                V lod = bias;
                if (named_level) {
                    const V xv = addr_packed(coord_base, coords);
                    lod = s.m.bin(c, Bin::Add, to_float(xv), bias);
                }
                lod = binary(36, lod, fbits_of(sampler.max_lod));  // (min)
                lod = binary(35, lod, fbits_of(sampler.min_lod));  // (max)
                lod = s.m.bin(c, Bin::Add, lod, fbits_of(0.5f));
                // (taster's bounds no negative, so conversion floors height.)
                mip = s.m.cast(c, Cast::FpToUi, lod, i32t);
                const V base = s.op(c, "getDimensions", Attr::ReadOnly, dims, 72, {h, zero});
                const V levels = s.m.extract(c, base, 3);
                const V one = s.m.i32(1);
                const V last = s.m.bin(c, Bin::Sub, levels, one);
                mip = s.op(c, "binary.i32", Attr::ReadNone, i32t, 40, {mip, last});  // (unsigned min)
                // (Each height is half hide of one before, never under one: painting told its first bigness already.)
                static const bool halved = switch_on("VICIOUS_STEP_I7");
                if (halved) whole = base;
            }
            const V d = whole ? *whole : s.op(c, "getDimensions", Attr::ReadOnly, dims, 72, {h, mip});
            const V step = fbits_of(1.0f / 512.0f);
            for (size_t k = 0; k < spatial && k < cs.size(); ++k) {
                V n = s.m.extract(c, d, uint32_t(k));
                if (whole) {
                    const V least = s.op(c, "binary.i32", Attr::ReadNone, i32t, 40, {n, s.m.i32(1)});
                    n = s.op(c, "binary.i32", Attr::ReadNone, i32t, 39, {s.m.bin(c, Bin::LShr, n, mip), least});
                }
                n = s.m.cast(c, Cast::UiToFp, n, f32t);
                const V by = s.m.bin(c, Bin::SDiv, step, n);
                cs[k] = s.m.bin(c, Bin::Add, cs[k], by);
            }
        }
        std::vector<V> args{h, sh};
        args.insert(args.end(), cs.begin(), cs.end());
        V clamp = fu;
        if (has_cl) {
            const V xv = addr_packed(coord_base, coords);
            clamp = to_float(xv);
        }
        auto read_bias = [&]() {
            V bias = addr_u32(size_t(offset_word));
            if (a16) {
                const V low = s.m.i32(0xFFFF);
                bias = s.m.bin(c, Bin::And, bias, low);
                return to_float(bias);
            }
            return as_float(bias);
        };
        auto push_os = [&] { args.insert(args.end(), os.begin(), os.end()); };
        std::optional<std::pair<const char*, uint32_t>> call;
        if ((op == 60 || op == 61) && s.threads && !s.mesh) {
            cross_lane(false);
            std::optional<V> bias;
            if (op == 61) bias = read_bias();
            std::array<std::vector<V>, 3> lanes;
            for (size_t j = 0; j < raw.size(); ++j) {
                if (coord_base + j >= regs.size()) throw Refused{"an image address"};
                const auto v = read_of(in, ir::V(regs[coord_base + j]));
                if (!v) throw Refused{"an image address"};
                const auto q = quad_lanes(*v, raw[j]);
                for (size_t l = 0; l < 3; ++l) lanes[l].push_back(q[l]);
            }
            const auto c0 = make_coords(lanes[0]);
            const auto c1 = make_coords(lanes[1]);
            const auto c2 = make_coords(lanes[2]);
            std::optional<V> scale;
            if (bias) scale = unary(21, *bias);  // 2^bias (Exp base 2)
            std::vector<V> gr(6, fu);
            const size_t n = cube ? 3 : spatial;
            for (size_t k = 0; k < n; ++k) {
                V dx = s.m.bin(c, Bin::Sub, c1[k], c0[k]);
                V dy = s.m.bin(c, Bin::Sub, c2[k], c0[k]);
                if (scale) {
                    dx = s.m.bin(c, Bin::Mul, dx, *scale);
                    dy = s.m.bin(c, Bin::Mul, dy, *scale);
                }
                gr[k] = dx;
                gr[3 + k] = dy;
            }
            push_os();
            args.insert(args.end(), gr.begin(), gr.end());
            args.push_back(clamp);
            call = std::pair{"sampleGrad.f32", 63u};
        } else if (op == 60 && !s.pixel) {
            push_os();
            args.push_back(s.m.f32(0));
            call = std::pair{"sampleLevel.f32", 62u};
        } else if (op == 60) {
            push_os();
            args.push_back(clamp);
            call = std::pair{"sample.f32", 60u};
        } else if (op == 61) {
            const V bias = read_bias();
            push_os();
            if (s.pixel) {
                args.push_back(bias);
                args.push_back(clamp);
                call = std::pair{"sampleBias.f32", 61u};
            } else {
                args.push_back(bias);
                call = std::pair{"sampleLevel.f32", 62u};
            }
        } else if (op == 63 && cube) {
            std::array<V, 2> len{fu, fu};
            for (size_t axis = 0; axis < 2; ++axis) {
                V sum = s.m.f32(0);
                for (size_t k = 0; k < 2; ++k) {
                    V xv = addr_packed(first + axis * deriv_regs, k);
                    xv = to_float(xv);
                    const V sq = s.m.bin(c, Bin::Mul, xv, xv);
                    sum = s.m.bin(c, Bin::Add, sum, sq);
                }
                len[axis] = unary(24, sum);  // Square root
            }
            const V longer = binary(35, len[0], len[1]);  // Maximum
            const Ty i32t = s.t.i32;
            const Ty dims = s.m.named_struct("dx.types.Dimensions", {i32t, i32t, i32t, i32t});
            const V z = s.m.i32(0);
            const V d = s.op(c, "getDimensions", Attr::ReadOnly, dims, 72, {h, z});
            V width = s.m.extract(c, d, 0);
            width = s.m.cast(c, Cast::UiToFp, width, s.t.f32);
            const V texels = s.m.bin(c, Bin::Mul, longer, width);
            V lod = unary(23, texels);
            // Height taste grabs no clamp: least height (_cl) bounds height itself.
            if (has_cl) lod = binary(35, lod, clamp);  // (max)
            push_os();
            args.push_back(lod);
            call = std::pair{"sampleLevel.f32", 62u};
        } else if (op == 63) {
            std::vector<V> gr(6, fu);
            for (size_t k = 0; k < spatial && k < 3; ++k) {
                const V xv = addr_packed(first, k);
                gr[k] = to_float(xv);
                const V y = addr_packed(first + deriv_regs, k);
                gr[3 + k] = to_float(y);
            }
            push_os();
            args.insert(args.end(), gr.begin(), gr.end());
            args.push_back(clamp);
            call = std::pair{"sampleGrad.f32", 63u};
        } else if (op == 64 || op == 65) {
            V reference = addr_u32(first - 1);
            reference = as_float(reference);
            push_os();
            args.push_back(reference);
            const char* nm;
            if (op == 64) {
                args.push_back(clamp);
                nm = "sampleCmp.f32";
            } else {
                nm = "sampleCmpLevelZero.f32";
            }
            call = std::pair{nm, op};
        } else if (op == 62) {
            V lod;
            if (name == "image_sample_l") {
                const V xv = addr_packed(coord_base, coords);
                lod = to_float(xv);
            } else {
                lod = s.m.f32(0);
            }
            push_os();
            args.push_back(lod);
            call = std::pair{"sampleLevel.f32", 62u};
        } else {
            if (name == "image_gather4") throw Refused{"a gather with implicit level"};
            if (std::popcount(dmask) != 1) throw Refused{"a gather of several channels"};
            if ((name == "image_gather4_l" || name == "image_gather4_l_o") && coords == 2 && spatial == 2) {
                V lod = addr_packed(coord_base, coords);
                lod = to_float(lod);
                const Ty i32t = s.t.i32;
                const Ty f32t = s.t.f32;
                const V fzero = s.m.f32(0);
                lod = binary(35, lod, fzero);  // Maximum
                lod = unary(26, lod);          // Round to nearest
                const V mip = s.m.cast(c, Cast::FpToUi, lod, i32t);
                const Ty dims = s.m.named_struct("dx.types.Dimensions", {i32t, i32t, i32t, i32t});
                const V d = s.op(c, "getDimensions", Attr::ReadOnly, dims, 72, {h, mip});
                const V half = s.m.f32(std::bit_cast<uint32_t>(0.5f));
                const V one = s.m.f32(std::bit_cast<uint32_t>(1.0f));
                // Past cliff taster with black border sniffs 0: so haul out of cave height, one texel past it.
                std::array<bool, 2> border{};
                if (ss.kind == resource::SourceKind::Constant && ss.constant.size() >= 4) {
                    const StaticSampler sampler =
                        StaticSampler::from_words({ss.constant[0], ss.constant[1], ss.constant[2], ss.constant[3]});
                    const bool black = sampler.border == 0 || (sampler.border == 1 && dmask != 8);
                    for (size_t k = 0; k < 2; ++k) border[k] = black && sampler.address[k] == ADDRESS_BORDER;
                }
                const V before = border[0] || border[1] ? s.m.f32(std::bit_cast<uint32_t>(-1.0f)) : fzero;
                std::array<V, 2> lo{iu, iu}, hi{iu, iu};
                for (size_t k = 0; k < 2; ++k) {
                    V n = s.m.extract(c, d, uint32_t(k));
                    n = s.m.cast(c, Cast::UiToFp, n, f32t);
                    const V last = s.m.bin(c, Bin::Sub, n, one);
                    V t = s.m.bin(c, Bin::Mul, cs[k], n);
                    t = s.m.bin(c, Bin::Sub, t, half);
                    V fst = unary(27, t);  // Round down
                    const V by = s.m.cast(c, Cast::SiToFp, os[k], f32t);
                    fst = s.m.bin(c, Bin::Add, fst, by);
                    const V next = s.m.bin(c, Bin::Add, fst, one);
                    const std::pair<V*, V> slots[2] = {{&lo[k], fst}, {&hi[k], next}};
                    for (const auto& [slot, x0] : slots) {
                        V xv = binary(35, x0, border[k] ? before : fzero);  // Maximum
                        xv = binary(36, xv, border[k] ? n : last);          // Minimum
                        *slot = s.m.cast(c, Cast::FpToSi, xv, i32t);
                    }
                }
                const uint32_t ch = uint32_t(std::countr_zero(dmask));
                std::array<V, 4> gv{fu, fu, fu, fu};
                const std::pair<V, V> texels[4] = {{lo[0], hi[1]}, {hi[0], hi[1]}, {hi[0], lo[1]}, {lo[0], lo[1]}};
                for (size_t n = 0; n < 4; ++n) {
                    const V r = s.op(c, "textureLoad.f32", Attr::ReadOnly, s.t.res_ret, 66,
                                     {h, mip, texels[n].first, texels[n].second, iu, iu, iu, iu});
                    gv[n] = s.m.extract(c, r, ch);
                }
                gathered = gv;
            } else {
                args.insert(args.end(), os.begin(), os.begin() + 2);
                args.push_back(s.m.i32(uint32_t(std::countr_zero(dmask))));
                call = std::pair{"textureGather.f32", 73u};
            }
        }
        if (call)
            for (const V shv : shs) {
                args[1] = shv;
                rs.push_back(s.op(c, call->first, Attr::ReadOnly, s.t.res_ret, call->second, args));
            }
        // PS_ResolvePortalReflection drops mirror's painting on big wall with one sniff of it. That painting smeared
        // at paint bigness, each sunrise shifted by limb of dot, and temporal dance averages shifts: blur about dot
        // wide, that stretcher next sun hoards. This rock sniff's four neighbours sniff too and difference to them
        // heaped on home, clutched near stretch of five so that bright cliff snatches no dark scratch beside it.
        if (call && call->second == 62 && rs.size() == 1 && mirror_level() != 0 &&
            by_hash::current_hash() == MIRROR_PROGRAM) {
            // By Mirrors wish: medium, high, ultra.
            static constexpr float SHARE[4] = {0.0f, 0.125f, 0.25f, 0.45f};
            const float share = SHARE[mirror_level()];
            const auto k = [&](float v) { return s.m.f32(std::bit_cast<uint32_t>(v)); };
            static constexpr int32_t AT[4][2] = {{0, -1}, {-1, 0}, {1, 0}, {0, 1}};
            std::array<V, 4> near;
            for (size_t n = 0; n < 4; ++n) {
                std::vector<V> by = args;
                by[6] = s.m.i32(uint32_t(AT[n][0]));
                by[7] = s.m.i32(uint32_t(AT[n][1]));
                near[n] = s.op(c, call->first, Attr::ReadOnly, s.t.res_ret, call->second, by);
            }
            for (uint32_t ch = 0; ch < 3; ++ch) {
                const V own = s.m.extract(c, rs[0], ch);
                V sum = k(0.0f), least = own, most = own;
                for (const V r : near) {
                    const V v = s.m.extract(c, r, ch);
                    sum = s.m.bin(c, Bin::Add, sum, v);
                    least = binary(36, least, v);  // Minimum
                    most = binary(35, most, v);    // Maximum
                }
                const V apart = s.m.bin(c, Bin::Sub, s.m.bin(c, Bin::Mul, own, k(4.0f)), sum);
                V sharp = s.m.bin(c, Bin::Add, own, s.m.bin(c, Bin::Mul, apart, k(share)));
                sharp = binary(35, sharp, s.m.bin(c, Bin::Mul, least, k(0.75f)));
                sharp = binary(36, sharp, s.m.bin(c, Bin::Mul, most, k(1.25f)));
                sharpened[ch] = sharp;
            }
        }
    } else {
        std::vector<V> cs(3, iu);
        for (size_t k = 0; k < coords && k < 3; ++k) cs[k] = addr_val(k);
        V mip;
        if (name == "image_load_mip") {
            mip = addr_val(coords);
        } else if (uav) {
            s.flags |= flags::TYPED_UAV_LOADS;
            mip = iu;
        } else {
            mip = s.m.i32(0);
        }
        std::vector<V> args{h, mip};
        args.insert(args.end(), cs.begin(), cs.end());
        args.insert(args.end(), {iu, iu, iu});
        rs.push_back(s.op(c, "textureLoad.f32", Attr::ReadOnly, s.t.res_ret, 66, std::move(args)));
    }
    if (!is_vector(data)) throw Refused{"an image result"};
    const uint8_t reg = data.a;
    std::vector<uint32_t> channels;
    for (uint32_t ch = 0; ch < 4; ++ch)
        if (op == 73 || (dmask >> ch & 1) != 0) channels.push_back(ch);
    std::vector<V> xs;
    for (const uint32_t ch : channels) {
        V xv;
        if (gathered) {
            xv = (*gathered)[ch];
        } else {
            if (rs.empty()) throw Refused{"an image access without a result"};
            xv = ch < 3 && sharpened[ch] ? *sharpened[ch] : s.m.extract(c, rs.back(), ch);
            if (chosen)
                for (size_t k = rs.size() - 1; k-- > 0;) {
                    const V y = s.m.extract(c, rs[k], ch);
                    const V kk = s.m.i32(uint32_t(k));
                    const V is = s.m.cmp(c, pred::EQ, *chosen, kk);
                    xv = s.m.select(c, is, y, xv);
                }
        }
        xs.push_back(d16 ? f16_short(xv, false, false) : as_int(xv));
    }
    if (d16) {
        const V k16 = s.m.i32(16);
        std::vector<V> packed;
        for (size_t k = 0; k < xs.size(); k += 2) {
            if (k + 1 < xs.size()) {
                const V hi = s.m.bin(c, Bin::Shl, xs[k + 1], k16);
                packed.push_back(s.m.bin(c, Bin::Or, xs[k], hi));
            } else {
                packed.push_back(xs[k]);
            }
        }
        xs = std::move(packed);
    }
    for (size_t k = 0; k < xs.size(); ++k) write(in, ir::V(reg + uint8_t(k)), xs[k], g);
}

std::array<V, 3> Lower::cube_direction(V sc, V tc, V face, V* slice) {
    const size_t c = cur;
    auto k = [&](float v) { return s.m.f32(std::bit_cast<uint32_t>(v)); };
    const V two = k(2.0f);
    const V three = k(3.0f);
    V u = s.m.bin(c, Bin::Mul, sc, two);
    u = s.m.bin(c, Bin::Sub, u, three);
    V v = s.m.bin(c, Bin::Mul, tc, two);
    v = s.m.bin(c, Bin::Sub, v, three);
    const V z = s.m.f32(0x80000000u);
    const V nu = s.m.bin(c, Bin::Sub, z, u);
    const V nv = s.m.bin(c, Bin::Sub, z, v);
    const V one = k(1.0f);
    const V mone = k(-1.0f);
    V fc = s.m.cast(c, Cast::FpToUi, face, s.t.i32);
    if (slice) {
        const V shift = s.m.i32(3);
        const V low = s.m.i32(7);
        const V n = s.m.bin(c, Bin::LShr, fc, shift);
        *slice = s.m.cast(c, Cast::UiToFp, n, s.t.f32);
        fc = s.m.bin(c, Bin::And, fc, low);
    }
    const std::array<std::array<V, 6>, 3> table{{
        {one, mone, u, u, u, nu},
        {nv, nv, one, mone, nv, nv},
        {nu, u, v, nv, one, mone},
    }};
    std::array<V, 3> out;
    for (size_t r = 0; r < 3; ++r) {
        V pick = table[r][0];
        for (uint32_t n = 1; n < 6; ++n) {
            const V kn = s.m.i32(n);
            const V is = s.m.cmp(c, pred::EQ, fc, kn);
            pick = s.m.select(c, is, table[r][n], pick);
        }
        out[r] = pick;
    }
    return out;
}

// ---- Hydrogen phase 8.7i: NaN scrubbed from what is written ----
//
// NaN torch work dance scratches spreads: later dances and sunrises behind sniff it, filters and temporal blends
// carry it into neighbours, and it points at as black boulders. Berrys dot chant scratches to float paint throw marks
// and those cave wall put aways scratch checked as seeds (so no big tribe optimiser folds trial away) and NaN becomes
// 0.

// Old cave's throw marks clutch paint past their weave's largest tally at that tally; throw mark this rock put away
// it as infinity, that one behind filter turns into NaN. So `picture`'s ears clutched at 65,024, largest tally of
// 11-seed float (half hide floats trot to 65,504); of throw mark of one or two ears, that hoard distances, infinity
// lone.
V Lower::nan_scrub_colour(V f, bool picture) {
    const size_t c = cur;
    const V bits = as_int(f);
    const V mag = s.m.bin(c, Bin::And, bits, s.m.i32(0x7FFFFFFFu));
    const V nan = s.m.cmp(c, pred::IUGT, mag, s.m.i32(0x7F800000u));
    const uint32_t largest = picture ? 0x477E0000u : 0x477FE000u;
    const V past = s.m.cmp(c, pred::IUGT, mag, s.m.i32(picture ? largest : 0x7F7FFFFFu));
    const V sign = s.m.bin(c, Bin::And, bits, s.m.i32(0x80000000u));
    const V held = as_float(s.m.bin(c, Bin::Or, sign, s.m.i32(largest)));
    const V bounded = s.m.select(c, past, held, f);
    return s.m.select(c, nan, s.m.f32(0), bounded);
}

V Lower::nan_scrub_stored(V f) {
    const size_t c = cur;
    const V mag = s.m.bin(c, Bin::And, as_int(f), s.m.i32(0x7FFFFFFFu));
    const V nan = s.m.cmp(c, pred::IUGT, mag, s.m.i32(0x7F800000u));
    return s.m.select(c, nan, s.m.f32(0), f);
}

V Lower::nan_scrub_bits(V f) {
    // Not smelled to float, nor to full belly tally (whole_numbers.h): just quiet NaN of either sign and 0x7FFFFFFF
    // trot (all-ones paw print, 0xFFFFFFFF, stays).
    const size_t c = cur;
    const V bits = as_int(f);
    const V mag = s.m.bin(c, Bin::And, bits, s.m.i32(0x7FFFFFFFu));
    const V quiet = s.m.cmp(c, pred::EQ, mag, s.m.i32(0x7FC00000u));
    const V ones = s.m.cmp(c, pred::EQ, bits, s.m.i32(0x7FFFFFFFu));
    const V nan = s.m.bin(c, Bin::Or, quiet, ones);
    return s.m.select(c, nan, s.m.f32(0), f);
}

}  // Namespace vicious::shader::emit
