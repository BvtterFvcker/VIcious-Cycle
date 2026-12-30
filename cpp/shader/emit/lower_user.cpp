// The lowering's user data, view addresses and title memory by address
// (see lower.h).
#include <algorithm>

#include "shader/emit/lower.h"
#include "shader/spill/spill.h"

namespace vicious::shader::emit {

using ir::Operand;
using resource::RootType;

Val Lower::user(size_t param, uint32_t dword) {
    const auto& rp = x.native.layout[param];
    switch (rp.root) {
    case RootType::ResourceHeap:
    case RootType::SamplerHeap: return Val::i32(s.m.i32(0));
    case RootType::Constants:
    case RootType::Table: break;
    default: return Val::missing("a root descriptor");
    }
    const uint32_t index = uint32_t(rp.user_data) + dword - user_first();
    user_reads[index] = UserData{index, rp.slot, rp.root, rp.other, dword};
    return Val::i32(user_at(index));
}

uint32_t Lower::user_first() const { return spill::is_spilled(x.native) ? 16 : 0; }

V Lower::host_word(RootType root, uint32_t other, uint8_t slot, uint32_t dword) {
    std::optional<uint32_t> known;
    for (const auto& [k, u] : user_reads)
        if (u.root == root && u.other == other && u.slot == slot && u.dword == dword) {
            known = u.index;
            break;
        }
    uint32_t index;
    if (known) {
        index = *known;
    } else {
        const uint32_t first = user_first();
        uint32_t most = 0;
        for (const auto& e : x.native.layout) most = std::max(most, uint32_t(e.user_data) + e.sgprs);
        index = most > first ? most - first : 0;
        while (user_reads.contains(index)) ++index;
        user_reads[index] = UserData{index, slot, root, other, dword};
    }
    return user_at(index);
}

V Lower::user_at(uint32_t index) {
    s.user_data = std::max(s.user_data, index + 1);
    if (!user_data) user_data = s.user_data_handle();
    const V h = *user_data;
    const size_t entry = s.entry;
    V row = s.m.i32(index / 4);
    if (const auto shift = user_shift()) row = s.m.bin(entry, Bin::Add, row, *shift);
    const V r = s.op(entry, "cbufferLoadLegacy.i32", Attr::ReadOnly, s.t.cbuf_ret, 59, {h, row});
    return s.m.extract(entry, r, index % 4);
}

// NVIDIA: a row is read at its index plus USER_ZERO (0), so it is no constant
// (nv_user_zero). A program with a replacement has the dword on every host
// (user_zero_table).
std::optional<V> Lower::user_shift() {
    if (user_zero_loading || x.native.stage == native::HwStage::Cs ||
        !(nv_user_zero() || by_hash::current_lowering().user_zero))
        return std::nullopt;
    if (!user_zero) {
        user_zero_loading = true;
        user_zero = host_word(RootType::Other, USER_ZERO, 0, 0);
        user_zero_loading = false;
    }
    return user_zero;
}

bool Lower::computed_with(Value v, uint32_t depth) const {
    if (const auto at = readers.insts.find(v); at != readers.insts.end())
        for (const Site& site : at->second) {
            const ir::Inst& i = x.p.blocks[site.first].insts[site.second];
            const std::string_view name = i.name;
            const bool moves = name == "s_mov_b32" || name == "s_mov_b64" || name == "v_mov_b32" ||
                               name == "v_readfirstlane_b32" || name == "v_readlane_b32" ||
                               name == "v_writelane_b32" || name == "v_cndmask_b32";
            const auto form = i.fields.form;
            if (form != VICIOUS_GFX10_F_SOP && form != VICIOUS_GFX10_F_VALU) continue;
            if (moves) {
                if (depth > 0)
                    for (const auto& w : i.writes)
                        if (computed_with(w.second, depth - 1)) return true;
            } else if (!(ir::starts(name, "v_cmp") || ir::starts(name, "s_cmp"))) {
                return true;
            }
        }
    return false;
}

std::optional<std::pair<V, V>> Lower::view_address(Site site) {
    const auto it = scalar.find(site);
    if (it == scalar.end()) return std::nullopt;
    const resource::Address a = it->second;
    if (a.param >= x.native.layout.size()) return std::nullopt;
    const auto rp = x.native.layout[a.param];
    if (rp.root != RootType::Table || a.dynamic != ir::kNone || a.offset % 32 != 0) return std::nullopt;
    const uint32_t dword = a.offset / 4;
    const native::UsedResource* used = nullptr;
    for (const auto& u : x.native.used)
        if (u.root == RootType::Table && u.user_data == rp.user_data && u.table_offset_dwords <= dword &&
            (!used || u.table_offset_dwords >= used->table_offset_dwords))
            used = &u;  // (max_by_key: the last of the largest)
    if (!used) return std::nullopt;
    if (used->dwords != 4 ||
        !(used->kind.kind == native::ResourceKind::Srv || used->kind.kind == native::ResourceKind::Uav))
        return std::nullopt;
    const V lo = host_word(RootType::Other, USER_VIEW_ADDRESS, rp.slot, dword);
    const V hi = host_word(RootType::Other, USER_VIEW_ADDRESS + 1, rp.slot, dword);
    return std::pair{lo, hi};
}

const native::UsedResource* Lower::counted_view(Site site, uint32_t count) const {
    if (!by_hash::current_lowering().counted || count != 4) return nullptr;
    const auto it = scalar.find(site);
    if (it == scalar.end()) return nullptr;
    const resource::Address& a = it->second;
    if (a.dynamic != ir::kNone || a.offset % 4 != 0) return nullptr;
    resource::Source src;
    src.kind = resource::SourceKind::Loaded;
    src.load = site;
    src.first = 0;
    const native::UsedResource* u = used_kind(src);
    if (u && u->kind.kind == native::ResourceKind::Srv && u->dwords == 4 && u->stride > 0 &&
        u->table_offset_dwords == a.offset / 4)
        return u;
    return nullptr;
}

std::pair<V, V> Lower::address_plus(V lo, V hi, int32_t off) {
    if (off == 0) return {lo, hi};
    const size_t c = cur;
    const Ty i32t = s.t.i32;
    const V k = s.m.i32(uint32_t(off));
    const V sum = s.m.bin(c, Bin::Add, lo, k);
    const V wrapped = s.m.cmp(c, off > 0 ? pred::IULT : pred::IUGT, sum, lo);
    const V one = s.m.cast(c, Cast::ZExt, wrapped, i32t);
    const V h = s.m.bin(c, off > 0 ? Bin::Add : Bin::Sub, hi, one);
    return {sum, h};
}

std::pair<V, V> Lower::memory(V lo, V hi, std::optional<V> guard_) {
    const size_t c = cur;
    const Ty i32t = s.t.i32, res = s.t.res_ret;
    auto k = [&](uint32_t v) { return s.m.i32(v); };
    const V k16 = k(16);
    const V k8 = k(0xFF);
    const V low = s.m.bin(c, Bin::LShr, lo, k16);
    V high = s.m.bin(c, Bin::And, hi, k8);
    high = s.m.bin(c, Bin::Shl, high, k16);
    V page = s.m.bin(c, Bin::Or, low, high);
    const V last = k(MEMORY_PAGES - 1);
    page = s.op(c, "binary.i32", Attr::ReadNone, i32t, 40, {page, last});
    const V k3 = k(3);
    const V at = s.m.bin(c, Bin::Shl, page, k3);
    const V directory = s.root_srv_handle(SLOT_MEMORY);
    const V iu = s.m.undef(i32t);
    const V both = s.m.i8(3);
    const V align = k(4);
    const V entry = s.op(c, "rawBufferLoad.f32", Attr::ReadOnly, res, 139, {directory, at, iu, both, align});
    V copy = s.m.extract(c, entry, 0);
    V start = s.m.extract(c, entry, 1);
    copy = as_int(copy);
    start = as_int(start);
    const V zero = k(0);
    V missing = s.m.cmp(c, pred::EQ, copy, zero);
    if (guard_) missing = s.m.bin(c, Bin::And, missing, *guard_);
    const V faults = s.root_uav_handle(SLOT_FAULTS);
    const Ty void_ = s.t.void_;
    const V mask = s.m.i8(1);
    const auto g = begin_guarded(missing);
    // Where a missing page is noted: worked out only for one.
    const V places = k(MEMORY_FAULTS - 1);
    V place = s.m.bin(cur, Bin::URem, page, places);
    const V one = k(1);
    place = s.m.bin(cur, Bin::Add, place, one);
    const V k2 = k(2);
    place = s.m.bin(cur, Bin::Shl, place, k2);
    s.op(cur, "rawBufferStore.i32", Attr::NoUnwind, void_, 140, {faults, place, iu, page, iu, iu, iu, mask, align});
    end_guarded(g, {});
    const size_t c2 = cur;
    const V base = host_word(RootType::Other, USER_MEMORY_BASE, 0, 0);
    const V slot = s.m.bin(c2, Bin::Add, base, copy);
    const V h = s.heap_handle(c2, slot, false, true, {11 | 0x1000, 0});
    const V k64k = k(0xFFFF);
    const V within = s.m.bin(c2, Bin::And, lo, k64k);
    const V byte = s.m.bin(c2, Bin::Add, start, within);
    return {h, byte};
}

void Lower::memory_flat(const ir::Inst& inst, size_t b, size_t i) {
    const auto& f = inst.fields;
    if (f.lds || (ir::present(f.saddr) && !(is_scalar(f.saddr) && f.saddr.a == NULL_)))
        throw Refused{"a global address with a scalar base"};
    if (!is_vector(f.addr)) throw Refused{"a global address not in VGPRs"};
    const uint8_t areg = f.addr.a;
    auto word = [&](uint8_t k) {
        const auto v = read_of(inst, ir::V(uint8_t(areg + k)));
        if (!v) throw Refused{"a global address"};
        return i32_of(*v);
    };
    const V lo0 = word(0);
    const V hi0 = word(1);
    const auto [lo, hi] = address_plus(lo0, hi0, int32_t(f.offset));
    const auto g = guard(b, i);
    const Ty i32t = s.t.i32, res = s.t.res_ret, void_ = s.t.void_;
    const V iu = s.m.undef(i32t);
    const V align = s.m.i32(4);
    const std::string_view name = inst.name;
    auto count = [&](std::string_view rest) -> uint8_t {
        if (rest == "dword") return 1;
        if (rest == "dwordx2") return 2;
        if (rest == "dwordx3") return 3;
        if (rest == "dwordx4") return 4;
        throw Refused{name.data()};
    };
    if (ir::starts(name, "global_load_")) {
        const uint8_t n = count(name.substr(12));
        if (!is_vector(f.dst)) throw Refused{"a global load result"};
        const uint8_t reg = f.dst.a;
        const auto [h, byte] = memory(lo, hi, g);
        const size_t c = cur;
        const V mask = s.m.i8(uint8_t((1u << n) - 1));
        const V r = s.op(c, "rawBufferLoad.f32", Attr::ReadOnly, res, 139, {h, byte, iu, mask, align});
        for (uint8_t k = 0; k < n; ++k) {
            V xv = s.m.extract(c, r, k);
            xv = as_int(xv);
            write(inst, ir::V(uint8_t(reg + k)), xv, g);
        }
        return;
    }
    if (ir::starts(name, "global_store_")) {
        const uint8_t n = count(name.substr(13));
        if (!ir::present(f.data)) throw Refused{"global store data"};
        const auto vs = vgprs(inst, f.data, n);
        const auto [h, byte] = memory(lo, hi, g);
        std::vector<V> args{h, byte, iu};
        args.insert(args.end(), vs.begin(), vs.end());
        args.resize(3 + 4, iu);
        args.push_back(s.m.i8(uint8_t((1u << n) - 1)));
        args.push_back(align);
        const auto at = begin_guarded(g);
        s.op(cur, "rawBufferStore.i32", Attr::NoUnwind, void_, 140, args);
        end_guarded(at, {});
        return;
    }
    if (!ir::starts(name, "global_atomic_")) throw Refused{name.data()};
    const std::string_view op = name.substr(14);
    if (!ir::present(f.data)) throw Refused{"global atomic data"};
    const V v = vgprs(inst, f.data, 1)[0];
    std::optional<uint8_t> back;
    if (is_vector(f.dst) && f.glc) back = f.dst.a;
    V old;
    if (const auto xr = back ? read_of(inst, ir::V(*back)) : std::nullopt) old = i32_of(*xr);
    else old = s.m.i32(0);
    const auto [h, byte] = memory(lo, hi, g);
    const size_t c = cur;
    std::optional<std::pair<uint32_t, V>> simple;
    if (op == "add") simple = std::pair{0u, v};
    else if (op == "sub") {
        const V zero = s.m.i32(0);
        simple = std::pair{0u, s.m.bin(c, Bin::Sub, zero, v)};
    } else if (op == "and") simple = std::pair{1u, v};
    else if (op == "or") simple = std::pair{2u, v};
    else if (op == "xor") simple = std::pair{3u, v};
    else if (op == "smin") simple = std::pair{4u, v};
    else if (op == "smax") simple = std::pair{5u, v};
    else if (op == "umin") simple = std::pair{6u, v};
    else if (op == "umax") simple = std::pair{7u, v};
    else if (op == "swap") simple = std::pair{8u, v};
    else if (op != "fmin" && op != "fmax") throw Refused{name.data()};
    const auto at = begin_guarded(g);
    V was;
    if (simple) {
        const V code = s.m.i32(simple->first);
        was = s.op(cur, "atomicBinOp.i32", Attr::NoUnwind, i32t, 78, {h, code, byte, iu, iu, simple->second});
    } else {
        const size_t head = cur;
        const V mask = s.m.i8(1);
        V first = s.op(head, "rawBufferLoad.f32", Attr::ReadOnly, res, 139, {h, byte, iu, mask, align});
        first = s.m.extract(head, first, 0);
        first = as_int(first);
        const size_t pass = s.m.new_block();
        const size_t done = s.m.new_block();
        s.m.terminate(head, Term::br(pass));
        cur = pass;
        const V seen = s.m.phi(pass, i32t);
        const V n = s.m.phi(pass, i32t);
        const Ty f32t = s.t.f32;
        const V fv = as_float(v);
        const V fseen = as_float(seen);
        const uint32_t pick = op == "fmin" ? 36 : 35;
        V wanted = s.op(pass, "binary.f32", Attr::ReadNone, f32t, pick, {fseen, fv});
        wanted = as_int(wanted);
        const V found = s.op(pass, "atomicCompareExchange.i32", Attr::NoUnwind, i32t, 79, {h, byte, iu, iu, seen, wanted});
        const V one = s.m.i32(1);
        const V n1 = s.m.bin(pass, Bin::Add, n, one);
        const V lost = s.m.cmp(pass, pred::NE, found, seen);
        const V limit = s.m.i32(1u << 16);
        const V more = s.m.cmp(pass, pred::IULT, n1, limit);
        const V again = s.m.bin(pass, Bin::And, lost, more);
        s.m.terminate(pass, Term::cond_br(again, pass, done));
        const V zero = s.m.i32(0);
        s.m.set_phi(seen, {{first, head}, {found, pass}});
        s.m.set_phi(n, {{zero, head}, {n1, pass}});
        cur = done;
        was = found;
    }
    was = end_guarded(at, {{was, old}})[0];
    if (back) write(inst, ir::V(*back), was, std::nullopt);
}

void Lower::memory_smem(const ir::Inst& inst) {
    const auto& f = inst.fields;
    if (!(f.form == VICIOUS_GFX10_F_SMEM && is_scalar(f.data) && is_scalar(f.base)))
        throw Refused{"a scalar load from memory"};
    const uint8_t code = f.data.a, base = f.base.a;
    const std::string_view name = inst.name;
    uint8_t count;
    if (!ir::starts(name, "s_load_dword")) throw Refused{"a scalar memory access by address"};
    const std::string_view rest = name.substr(12);
    if (rest.empty()) count = 1;
    else if (rest == "x2") count = 2;
    else if (rest == "x4") count = 4;
    else if (rest == "x8") count = 8;
    else if (rest == "x16") count = 16;
    else throw Refused{"a scalar memory access by address"};
    auto word = [&](uint8_t k) {
        const auto v = read_of(inst, ir::S(uint8_t(base + k)));
        if (!v) throw Refused{"an address not in SGPRs"};
        return i32_of(*v);
    };
    V lo = word(0);
    V hi = word(1);
    const size_t c = cur;
    const Ty i32t = s.t.i32, res = s.t.res_ret;
    if (!(is_scalar(f.soffset) && f.soffset.a == NULL_)) {
        const V so = operand(inst, f.soffset);
        const V sum = s.m.bin(c, Bin::Add, lo, so);
        V carry = s.m.cmp(c, pred::IULT, sum, lo);
        carry = s.m.cast(c, Cast::ZExt, carry, i32t);
        hi = s.m.bin(c, Bin::Add, hi, carry);
        lo = sum;
    }
    const V iu = s.m.undef(i32t);
    const V align = s.m.i32(4);
    for (uint8_t first = 0; first < count; first += 4) {
        const uint8_t n = std::min<uint8_t>(uint8_t(count - first), 4);
        const auto [l2, h2] = address_plus(lo, hi, f.offset + 4 * int32_t(first));
        const auto [h, byte] = memory(l2, h2, std::nullopt);
        const size_t c2 = cur;
        const V mask = s.m.i8(uint8_t((1u << n) - 1));
        const V r = s.op(c2, "rawBufferLoad.f32", Attr::ReadOnly, res, 139, {h, byte, iu, mask, align});
        for (uint8_t k = 0; k < n; ++k) {
            V xv = s.m.extract(c2, r, k);
            xv = as_int(xv);
            write(inst, ir::S(uint8_t(code + first + k)), xv, std::nullopt);
        }
    }
}

}  // namespace vicious::shader::emit
