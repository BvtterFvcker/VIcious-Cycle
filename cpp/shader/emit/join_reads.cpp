// Neighbouring reads of raw buffers joined: reads of one
// block through one view whose places differ by a constant, all within 16
// bytes and with nothing stored between them, become one read of up to four
// dwords at the first one's place. The console's scalar loads of two to
// sixteen dwords are written as one read a dword each (lower_smem.cpp), and
// its code reads the fields of a record one by one; the card takes each as a
// load of its own.
//
// Exact: a raw view's range check is made a dword at a time, so a joined
// read gives each dword what its own read gave, zero past the view's end; a
// read moves up only over instructions that store to no view and wait for
// nothing. The places of one joined read must not lie on both sides of offset
// zero (a[i - 1] and a[i] at i = 0: the first is past the view, the second its
// first dword): a read at a negative distance from its base is joined only
// where the base's known alignment keeps all of them in one aligned block
// (`crosses`).
#include <algorithm>
#include <atomic>
#include <bit>
#include <map>
#include <unordered_map>

#include "shader/emit/module.h"
#include "shader/emit/shader.h"
#include "shader/ir/ir.h"

namespace vicious::shader::emit {

namespace {

constexpr uint32_t MOST_DWORDS = 4;
// dx.op.binary.i32's lower of two unsigned values: every raw read's offset is
// kept below 2 GiB with it (Shader::op).
constexpr std::string_view BINARY = "dx.op.binary.i32";
constexpr int64_t UMAX = 39, UMIN = 40;
// How deep an address is taken apart.
constexpr int DEEP = 12;

bool raw_read(std::string_view name) { return name == "dx.op.rawBufferLoad.f32" || name == "dx.op.rawBufferLoad.i32"; }

// An address as a sum: its terms (values and the tagged forms below, sorted)
// and a constant, modulo 2^32.
struct Sum {
    std::vector<uint64_t> terms;
    uint32_t c = 0;
};

// The reads looked at and those left after the joining, all programs
// together (the translator's checks print them).
std::atomic<uint64_t> g_seen{0}, g_left{0};

}  // namespace

std::pair<uint64_t, uint64_t> reads_joined() { return {g_seen.load(), g_left.load()}; }

// Takes addresses apart: adds, constant factors, the dword alignment of an
// offset, the bias of a view inside the heap (Lower::shifted) and the bound
// below 2 GiB or by a view's bytes (past which every view reads zero), each with the constant
// moved out where that is exact.
struct ReadJoiner {
    Module& m;
    std::unordered_map<uint64_t, Sum> known;
    std::map<std::vector<uint64_t>, uint64_t> forms;
    // How many low bits of a tagged form are known to be zero.
    std::unordered_map<uint64_t, uint32_t> zeros;

    // A tagged form's term: the number of its description, above every
    // packed value.
    uint64_t form(uint64_t tag, uint64_t with, const Sum& inner, uint32_t low_zeros) {
        std::vector<uint64_t> key{tag, with};
        key.insert(key.end(), inner.terms.begin(), inner.terms.end());
        const uint64_t id = forms.try_emplace(std::move(key), (uint64_t(1) << 63) | forms.size()).first->second;
        zeros.try_emplace(id, low_zeros);
        return id;
    }

    // The low bits known to be zero in the sum of `terms`.
    uint32_t low_zeros(const std::vector<uint64_t>& terms) const {
        uint32_t least = 32;
        for (const uint64_t t : terms) {
            const auto e = zeros.find(t);
            least = std::min(least, e == zeros.end() ? 0u : e->second);
        }
        return least;
    }

    // Whether the bytes from `low` to `end` past a base with `aligned` low
    // zero bits may lie on both sides of offset zero. A base is taken not to
    // be just below zero itself (the console's own reads at a distance from
    // a register count on no wrap either), so places at positive distances
    // do not.
    static bool crosses(uint32_t low, uint32_t end, uint32_t aligned) {
        if (int32_t(low) >= 0) return false;
        return aligned < 2 || (low >> std::min(aligned, 31u)) != ((end - 1) >> std::min(aligned, 31u));
    }

    Sum sum(V v, int deep) {
        if (const auto k = m.word_k(v)) return {{}, *k};
        if (v.kind != V::Inst || deep == 0) return {{v.packed()}, 0};
        if (const auto e = known.find(v.packed()); e != known.end()) return e->second;
        Sum out = apart(v, deep);
        known.emplace(v.packed(), out);
        return out;
    }

    Sum scaled(const Sum& inner, uint32_t by) {
        if (inner.terms.empty()) return {{}, inner.c * by};
        const uint32_t low = by == 0 ? 32 : uint32_t(std::countr_zero(by));
        return {{form(1, by, inner, std::min(32u, low + low_zeros(inner.terms)))}, inner.c * by};
    }

    bool bounds(const Op& op) const {
        if (op.kind != Op::Call || m.funcs_[op.n].name != BINARY || op.args.size() != 3) return false;
        const auto k = m.int_k(op.args[0]);
        return k && k->second == UMIN;
    }

    Sum apart(V v, int deep) {
        const Op op = m.insts_[v.i].op;
        const Sum whole{{v.packed()}, 0};
        if (bounds(op)) {
            const Sum a = sum(op.args[1], deep);
            return {{form(4, op.args[2].packed(), a, low_zeros(a.terms))}, a.c};
        }
        if (op.kind == Op::Bin && m.int_bits(m.insts_[v.i].ty) == 32u) {
            const auto kb = m.word_k(op.b);
            switch (Bin(op.code)) {
            case Bin::Add: {
                Sum a = sum(op.a, deep - 1);
                const Sum b = sum(op.b, deep - 1);
                a.terms.insert(a.terms.end(), b.terms.begin(), b.terms.end());
                std::sort(a.terms.begin(), a.terms.end());
                a.c += b.c;
                return a;
            }
            case Bin::Sub: {
                if (!kb) return whole;
                Sum a = sum(op.a, deep - 1);
                a.c -= *kb;
                return a;
            }
            case Bin::Shl:
                if (kb && *kb < 32) return scaled(sum(op.a, deep - 1), 1u << *kb);
                return whole;
            case Bin::Mul:
                if (kb) return scaled(sum(op.a, deep - 1), *kb);
                return whole;
            case Bin::Or: {
                // Bits below a shifted value's lowest are an add.
                if (!kb || op.a.kind != V::Inst) return whole;
                const Op& up = m.insts_[op.a.i].op;
                if (up.kind != Op::Bin || Bin(up.code) != Bin::Shl) return whole;
                const auto by = m.word_k(up.b);
                if (!by || *by >= 32 || *kb >= (1u << *by)) return whole;
                Sum a = sum(op.a, deep - 1);
                a.c += *kb;
                return a;
            }
            case Bin::And: {
                // The dword an offset lies in: whole dwords move out.
                if (kb != 0xffff'fffcu) return whole;
                const Sum a = sum(op.a, deep - 1);
                if (a.terms.empty()) return {{}, a.c & ~3u};
                return {{form(2, a.c & 3, a, std::max(2u, (a.c & 3) == 0 ? low_zeros(a.terms) : 0u))}, a.c & ~3u};
            }
            default: return whole;
            }
        }
        if (op.kind == Op::Select) {
            // Lower::shifted: off + shift, or off where that wraps.
            if (op.a.kind != V::Inst || op.c.kind != V::Inst) return whole;
            const Op& cmp = m.insts_[op.a.i].op;
            const Op& add = m.insts_[op.c.i].op;
            if (cmp.kind != Op::Cmp || cmp.code != pred::IULT || cmp.a != op.c) return whole;
            if (add.kind != Op::Bin || Bin(add.code) != Bin::Add) return whole;
            const V shift = cmp.b;
            if (sums_to(op.c, op.b, shift, deep)) {
                const Sum a = sum(op.b, deep - 1);
                // (the zeros of the offset inside the view: what crosses zero)
                return {{form(3, shift.packed(), a, low_zeros(a.terms))}, a.c};
            }
        }
        return whole;
    }

    // Whether `v` is `a` + `b`, however the adds are nested.
    bool sums_to(V v, V a, V b, int deep) {
        Sum want = sum(a, deep - 1);
        const Sum more = sum(b, deep - 1);
        want.terms.insert(want.terms.end(), more.terms.begin(), more.terms.end());
        std::sort(want.terms.begin(), want.terms.end());
        const Sum got = sum(v, deep - 1);
        return got.terms == want.terms && got.c == want.c + more.c;
    }

    struct Read {
        uint32_t inst = 0;   // its instruction
        size_t at = 0;       // its place in the block
        uint32_t c = 0;      // its address past the terms
        uint32_t dwords = 0;
    };

    // Reads whose values are used only as single dwords.
    std::vector<bool> plain_uses() const {
        std::vector<bool> out(m.insts_.size(), true);
        for (const Block& b : m.blocks_) {
            for (const auto* list : {&b.phis, &b.body})
                for (const uint32_t i : *list) {
                    const Op& op = m.insts_[i].op;
                    for_each_operand(op, [&](V v) {
                        if (v.kind == V::Inst && !(op.kind == Op::Extract && op.n < MOST_DWORDS)) out[v.i] = false;
                    });
                }
        }
        return out;
    }

    bool run() {
        std::vector<Effect> effects = m.effects();
        std::vector<bool> raw(m.funcs_.size(), false);
        bool any = false;
        for (size_t f = 0; f < m.funcs_.size(); ++f) any |= raw[f] = raw_read(m.funcs_[f].name);
        if (!any) return false;
        const std::vector<bool> plain = plain_uses();
        // Per read joined into another: that one, and how many dwords into it.
        std::unordered_map<uint32_t, std::pair<uint32_t, uint32_t>> into;
        bool changed = false;
        uint64_t seen = 0;
        for (Block& blk : m.blocks_) {
            std::map<std::vector<uint64_t>, std::vector<Read>> groups;
            // New addresses: the place in the block each goes before.
            std::vector<std::pair<size_t, uint32_t>> fresh;
            const auto settle = [&] {
                for (auto& [key, reads] : groups)
                    if (reads.size() > 1) join(reads, low_zeros({key.begin() + 3, key.end()}), into, fresh);
                groups.clear();
            };
            for (size_t at = 0; at < blk.body.size(); ++at) {
                const uint32_t i = blk.body[at];
                const Op& op = m.insts_[i].op;
                if (op.kind == Op::Call && raw[op.n]) {
                    ++seen;
                    const std::vector<V> args = op.args;
                    if (args.size() != 6 || !plain[i]) continue;
                    if (args[3].kind != V::Const || m.consts_[args[3].i].second.kind != Const::Undef) continue;
                    const auto mask = m.int_k(args[4]);
                    if (!mask) continue;
                    const uint32_t bits = uint32_t(mask->second) & 0xff;
                    const uint32_t dwords = bits == 1 ? 1 : bits == 3 ? 2 : bits == 7 ? 3 : bits == 15 ? 4 : 0;
                    if (dwords == 0) continue;
                    const uint32_t fn = op.n;
                    const Sum where = sum(args[2], DEEP);
                    std::vector<uint64_t> key{fn, args[1].packed(), args[5].packed()};
                    key.insert(key.end(), where.terms.begin(), where.terms.end());
                    groups[std::move(key)].push_back({i, at, where.c, dwords});
                    continue;
                }
                // (a store into group memory or scratch changes no view)
                if (op.kind == Op::Call && m.klass(effects, i) == Effect::Writes) settle();
            }
            settle();
            if (fresh.empty() && into.empty()) continue;
            std::sort(fresh.begin(), fresh.end());
            std::vector<uint32_t> body;
            body.reserve(blk.body.size() + fresh.size());
            size_t next = 0;
            for (size_t at = 0; at < blk.body.size(); ++at) {
                while (next < fresh.size() && fresh[next].first == at) body.push_back(fresh[next++].second);
                const uint32_t i = blk.body[at];
                const auto gone = into.find(i);
                if (gone != into.end() && gone->second.first != i) continue;
                body.push_back(i);
            }
            changed |= body.size() != blk.body.size();
            blk.body = std::move(body);
        }
        const size_t gone = size_t(std::count_if(into.begin(), into.end(), [](const auto& e) { return e.second.first != e.first; }));
        g_seen.fetch_add(seen, std::memory_order_relaxed);
        g_left.fetch_add(seen - gone, std::memory_order_relaxed);
        if (into.empty()) return changed;
        // The dwords of a joined read are taken from the one it went into.
        for (Block& blk : m.blocks_)
            for (const uint32_t i : blk.body) {
                Op& op = m.insts_[i].op;
                if (op.kind != Op::Extract || op.a.kind != V::Inst) continue;
                const auto e = into.find(op.a.i);
                if (e == into.end()) continue;
                op.a = V::inst(e->second.first);
                op.n += e->second.second;
            }
        return true;
    }

    V made_before(size_t at, Op op, std::vector<std::pair<size_t, uint32_t>>& fresh) {
        const uint32_t i = uint32_t(m.insts_.size());
        m.insts_.push_back({m.int_(32), std::move(op)});
        fresh.emplace_back(at, i);
        return V::inst(i);
    }

    // The reads of one sum joined where they lie within four dwords: the
    // lowest place first, each joined read at the place in the block of its
    // earliest.
    void join(std::vector<Read>& reads, uint32_t aligned, std::unordered_map<uint32_t, std::pair<uint32_t, uint32_t>>& into,
              std::vector<std::pair<size_t, uint32_t>>& fresh) {
        std::sort(reads.begin(), reads.end(), [](const Read& a, const Read& b) {
            if (a.c != b.c) return int32_t(a.c) < int32_t(b.c);
            return a.at < b.at;
        });
        for (size_t k = 0; k < reads.size();) {
            const uint32_t low = reads[k].c;
            uint32_t end = reads[k].dwords;
            size_t n = k + 1;
            size_t first = k;
            std::vector<size_t> in{k};
            std::vector<size_t> left;
            for (; n < reads.size(); ++n) {
                const uint32_t bytes = reads[n].c - low;
                if (int32_t(reads[n].c) < int32_t(low) || bytes >= MOST_DWORDS * 4) break;
                const uint32_t from = bytes / 4;
                // (One dword between two reads is read along.)
                if ((bytes & 3) != 0 || from + reads[n].dwords > MOST_DWORDS || from > end + 1 ||
                    crosses(low, low + 4 * std::max(end, from + reads[n].dwords), aligned)) {
                    left.push_back(n);
                    continue;
                }
                end = std::max(end, from + reads[n].dwords);
                in.push_back(n);
                if (reads[n].at < reads[first].at) first = n;
            }
            if (in.size() > 1) {
                const Read& head = reads[first];
                if (head.c != low) {
                    // The lowest place's address, made before the earliest
                    // read: the bound goes around the sum again.
                    const V was = m.insts_[head.inst].op.args[2];
                    std::optional<Op> bound;
                    if (was.kind == V::Inst && bounds(m.insts_[was.i].op)) bound = m.insts_[was.i].op;
                    Op add{Op::Bin, uint8_t(Bin::Add)};
                    add.a = bound ? bound->args[1] : was;
                    add.b = m.i32(low - head.c);
                    V made = made_before(head.at, std::move(add), fresh);
                    if (bound) {
                        bound->args[1] = made;
                        made = made_before(head.at, std::move(*bound), fresh);
                    }
                    m.insts_[head.inst].op.args[2] = made;
                }
                m.insts_[head.inst].op.args[4] = m.i8(uint8_t((1u << end) - 1));
                for (const size_t r : in) into[reads[r].inst] = {head.inst, (reads[r].c - low) / 4};
            }
            // Those that start in this one's dwords and end past them begin
            // the next.
            if (!left.empty()) {
                std::vector<Read> rest;
                for (const size_t r : left) rest.push_back(reads[r]);
                rest.insert(rest.end(), reads.begin() + ptrdiff_t(n), reads.end());
                reads = std::move(rest);
                k = 0;
            } else {
                k = n;
            }
        }
    }
};

bool Module::join_reads() { return ReadJoiner{*this}.run(); }

// A buffer at a root SRV has no end the card keeps to. What the view's own
// descriptor answers past it is made here: every dword that lies there is zero.
// The word a read is bounded by is the view's bytes less one for each of the
// three dwords behind them its buffer does not hold. Offsets and bytes are
// whole dwords, so an offset lies below the word where it lies below the bytes;
// and a read begins no higher than where its last dword is still the buffer's:
// only one across the end of a view that ends with its buffer is moved by that.
bool Module::fence_reads() {
    const Ty i32t = int_(32), i1t = int_(1);
    struct Read {
        size_t block;
        uint32_t inst, dwords;
        V off, bytes;
        std::array<V, MOST_DWORDS> inside;  // per dword used: it lies inside the view
    };
    std::vector<Read> reads;
    std::unordered_map<uint32_t, size_t> by;  // by the read's instruction
    for (size_t b = 0; b < blocks_.size(); ++b)
        for (const uint32_t i : blocks_[b].body) {
            const Op& op = insts_[i].op;
            if (op.kind != Op::Call || !raw_read(funcs_[op.n].name)) continue;
            const auto view = root_view(op.args[1], TABLE_CBV_SPACE);
            if (!view || view->first != 0) continue;
            const Op* low = op.args[2].kind == V::Inst ? &insts_[op.args[2].i].op : nullptr;
            const auto code = low && low->kind == Op::Call && funcs_[low->n].name == BINARY && low->args.size() == 3
                                  ? int_k(low->args[0])
                                  : std::nullopt;
            if (!code || code->second != UMIN || low->args[2].kind != V::Inst)
                throw ir::unsupported(0, "a read of a root buffer with no bound");
            const auto mask = int_k(op.args[4]);
            by.emplace(i, reads.size());
            reads.push_back({b, i, mask ? uint32_t(std::bit_width(uint32_t(mask->second) & 0xF)) : MOST_DWORDS,
                             low->args[1], low->args[2], {}});
        }
    if (reads.empty()) return false;
    // The dwords each one's values are taken from, and where the views' bytes are read.
    std::vector<std::array<bool, MOST_DWORDS>> used(reads.size());
    std::vector<std::pair<size_t, uint32_t>> parts;
    std::unordered_map<uint32_t, size_t> home;
    for (const Read& r : reads) home.emplace(r.bytes.i, SIZE_MAX);
    for (size_t b = 0; b < blocks_.size(); ++b)
        for (const auto* list : {&blocks_[b].phis, &blocks_[b].body})
            for (const uint32_t i : *list) {
                if (const auto h = home.find(i); h != home.end()) h->second = b;
                const Op& op = insts_[i].op;
                for_each_operand(op, [&](V v) {
                    const auto r = v.kind == V::Inst ? by.find(v.i) : by.end();
                    if (r == by.end()) return;
                    if (op.kind != Op::Extract || op.n >= MOST_DWORDS) throw ir::unsupported(0, "a root buffer's read used whole");
                    used[r->second][op.n] = true;
                    parts.emplace_back(b, i);
                });
            }
    const uint32_t binary = dx_func("binary.i32", Attr::ReadNone, i32t, {i32t, i32t});
    const V none = i32(0);
    const auto put = [&](size_t block, uint32_t at, size_t past, const std::vector<uint32_t>& fresh) {
        auto& body = blocks_[block].body;
        const auto found = std::find(body.begin(), body.end(), at);
        body.insert(found == body.end() ? body.begin() : found + ptrdiff_t(past), fresh.begin(), fresh.end());
    };
    const auto of_two = [&](std::vector<uint32_t>& out, int64_t code, V a, V b) {
        Op op;
        op.kind = Op::Call;
        op.n = binary;
        op.args = {i32(uint32_t(code)), a, b};
        return make(out, i32t, std::move(op));
    };
    const auto bin = [&](std::vector<uint32_t>& out, Bin code, V a, uint32_t b) {
        Op op{Op::Bin, uint8_t(code)};
        op.a = a;
        op.b = i32(b);
        return make(out, i32t, std::move(op));
    };
    // `v` less `by`, no less than none.
    const auto less = [&](std::vector<uint32_t>& out, V v, uint32_t by) {
        return bin(out, Bin::Sub, of_two(out, UMAX, v, i32(by)), by);
    };
    // By a view's word: the offsets below which dword k of a read lies inside.
    std::map<std::pair<uint32_t, uint32_t>, V> ends, starts;
    const auto end_of = [&](V bytes, uint32_t k) {
        if (k == 0) return bytes;
        const auto [it, made] = ends.try_emplace({bytes.i, k});
        if (made) {
            std::vector<uint32_t> fresh;
            it->second = less(fresh, bytes, 4 * k);
            put(home.at(bytes.i), bytes.i, 1, fresh);
        }
        return it->second;
    };
    // And the highest offset a read of n dwords may begin at: with m dwords missing
    // the bytes are the word plus m, and the buffer goes on for 12 - 4m behind them.
    const auto start_of = [&](V bytes, uint32_t n) {
        const auto [it, made] = starts.try_emplace({bytes.i, n});
        if (made) {
            std::vector<uint32_t> fresh;
            Op negated{Op::Bin, uint8_t(Bin::Sub)};
            negated.a = none;
            negated.b = bytes;
            const V missing = bin(fresh, Bin::And, make(fresh, i32t, std::move(negated)), 3);
            Op held{Op::Bin, uint8_t(Bin::Sub)};
            held.a = bin(fresh, Bin::Add, bytes, 12);
            held.b = bin(fresh, Bin::Mul, missing, 3);
            it->second = less(fresh, make(fresh, i32t, std::move(held)), 4 * n);
            put(home.at(bytes.i), bytes.i, 1, fresh);
        }
        return it->second;
    };
    for (size_t n = 0; n < reads.size(); ++n) {
        Read& r = reads[n];
        std::vector<uint32_t> fresh;
        for (uint32_t k = 0; k < MOST_DWORDS; ++k) {
            if (!used[n][k]) continue;
            Op below{Op::Cmp, pred::IULT};
            below.a = r.off;
            below.b = end_of(r.bytes, k);
            r.inside[k] = make(fresh, i1t, std::move(below));
        }
        const V place = of_two(fresh, UMIN, r.off, start_of(r.bytes, r.dwords));
        put(r.block, r.inst, 0, fresh);
        insts_[r.inst].op.args[2] = place;
    }
    for (const auto& [b, i] : parts) {
        const Op part = insts_[i].op;
        const Ty ty = insts_[i].ty;
        std::vector<uint32_t> fresh;
        Op value{Op::Select};
        value.a = reads[by.at(part.a.i)].inside[part.n];
        value.b = make(fresh, ty, part);
        value.c = ty == i32t ? none : f32(0);
        insts_[i].op = std::move(value);
        put(b, i, 0, fresh);
    }
    return true;
}

// Circle dance over heap of `x` things asks at its end "is x less one over i?". Heap with nothing in it: nothing less one
// is most there is, and dance goes on till mountains fall. Same asked other way round, "is i and one under x?": same catch
// for each heap with one thing or more, and home at once from empty one. Just for i that starts at none and goes up by one.
bool Module::empty_heaps() {
    const auto is = [&](V v, uint64_t what) { return int_k(v) == std::pair<uint32_t, uint64_t>{32, what}; };
    const auto sum = [&](V v, uint64_t what) -> std::optional<V> {
        if (v.kind != V::Inst) return std::nullopt;
        const Op& op = insts_[v.i].op;
        if (op.kind != Op::Bin || emit::Bin(op.code) != emit::Bin::Add) return std::nullopt;
        if (is(op.b, what)) return op.a;
        return is(op.a, what) ? std::optional(op.b) : std::nullopt;
    };
    // (Counter of a dance: none at door, one more each time round.)
    const auto counter = [&](V v) {
        if (v.kind != V::Inst || insts_[v.i].op.kind != Op::Phi) return false;
        bool door = false, round = false;
        for (const auto& [from, block] : insts_[v.i].op.incoming) {
            const auto more = sum(from, 1);
            if (is(from, 0)) door = true;
            else if (more && *more == v) round = true;
            else return false;
        }
        return door && round;
    };
    bool any = false;
    for (Block& b : blocks_)
        for (size_t at = 0; at < b.body.size(); at++) {
            const uint32_t id = b.body[at];
            if (insts_[id].op.kind != Op::Cmp) continue;
            uint8_t code = insts_[id].op.code;
            V heap = insts_[id].op.a, i = insts_[id].op.b;
            if (counter(heap)) {
                std::swap(heap, i);
                code = code == pred::IULT ? pred::IUGT : code == pred::IUGE ? pred::IULE : 0;
            }
            if ((code != pred::IUGT && code != pred::IULE) || !counter(i)) continue;
            const auto all = sum(heap, 0xffff'ffff);
            if (!all || int_k(*all)) continue;
            Op more;
            more.kind = Op::Bin;
            more.code = uint8_t(emit::Bin::Add);
            more.a = i;
            more.b = k(insts_[i.i].ty, 32, 1);
            const uint32_t next = uint32_t(insts_.size());
            insts_.push_back({insts_[i.i].ty, std::move(more)});
            b.body.insert(b.body.begin() + at, next);
            Op& ask = insts_[id].op;
            ask.code = code == pred::IUGT ? pred::IULT : pred::IULE;
            ask.a = code == pred::IUGT ? V::inst(next) : *all;
            ask.b = code == pred::IUGT ? *all : V::inst(next);
            at++;
            any = true;
        }
    return any;
}

}  // namespace vicious::shader::emit
