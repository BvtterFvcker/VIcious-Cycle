// Tongue turner's carving (emit.h): old cave container to big tribe spell, thru each form of chant tried in turn.
#include "shader/emit/emit.h"

#include <algorithm>
#include <bit>
#include <map>
#include <set>
#include <unordered_set>
#include <variant>

#include "shader/emit/alike.h"
#include "shader/emit/by_hash.h"
#include "shader/emit/front.h"
#include "shader/emit/lower.h"
#include "shader/emit/notes.h"
#include "shader/emit/shader.h"
#include "shader/emit/sites.h"
#include "shader/emit/threading.h"
#include "shader/emit/twin_form.h"

namespace vicious::shader::emit {

std::vector<SigElement> sig_part(const dxbc::Container& c, uint32_t fourcc) {
    const dxbc::Part* part = c.part(fourcc);
    if (!part) return {};
    return read_signature(part->data);
}

// Element's call sound and notch as outputs_unread trails them.
std::string signature_name(const SigElement& e) {
    std::string s = ";";
    for (const char c : e.name) s += char(c >= 'a' && c <= 'z' ? c - 32 : c);
    return s + ":" + std::to_string(e.index) + ";";
}

namespace {

using native::HwStage;
using Formed = std::pair<HostShader, std::optional<uint32_t>>;

// Those stone tables's window holes sniff from root totems grab.
uint32_t direct_dwords(const Lowered& l) {
    return DIRECT_CBV * uint32_t(l.table_cbvs.size()) + DIRECT_SRV * uint32_t(l.table_srvs.size());
}

// Four pebbles of root hand print with chant's own gifts: big tribe's (pipeline/host.cpp) tosses stone table one,
// root totem two.
uint32_t root_dwords(const Lowered& l) {
    uint32_t user = 0;
    for (const auto& u : l.user_data) user = std::max(user, u.index + 1);
    uint32_t n = (user + 3) / 4 * 4;
    n += 2 * uint32_t(l.root_cbvs.size() + l.root_srvs.size() + l.root_uavs.size());
    n -= uint32_t(std::count(l.root_srvs.begin(), l.root_srvs.end(), SLOT_TABLES));  // (stone table)
    if (const uint32_t direct = direct_dwords(l)) n += direct + 1;
    return n;
}

bool is_unsupported(const ir::Error& e) { return e.kind == 2; }

// Form's outcome: spell and herd bigness it requires, or refusal.
struct Tried {
    std::optional<Formed> ok;
    ir::Error err;

    bool unsupported() const { return !ok && is_unsupported(err); }
    bool unsupported_as(std::string_view what) const { return unsupported() && err.text == what; }
    // Done: tongue turned, and not walked off at 64 fingers.
    bool done() const { return ok && ok->second != std::optional<uint32_t>(64); }
    Formed get() const {
        if (!ok) throw err;
        return *ok;
    }
};

template <class F>
Tried attempt(F&& f) {
    Tried t;
    try {
        t.ok = f();
    } catch (const ir::Error& e) {
        t.err = e;
    }
    return t;
}

thread_local std::optional<ir::Error> fell_back;

using PsvKey = std::tuple<bool, uint32_t, uint8_t, uint8_t>;

// Per-element interpolation modes from old cave container's PSV0 limb, keyed by (dug, row, col, unallocated_kind).
std::optional<std::map<PsvKey, uint8_t>> psv_interps(dxbc::Bytes d, bool inputs) {
    const auto info = dxbc::try_u32_at(d, 0);
    if (!info) return std::nullopt;
    const uint64_t info_sz = *info;
    if (info_sz < 36 || 4 + info_sz > d.size()) return std::nullopt;
    if (4 + 29 >= d.size()) return std::nullopt;
    const uint64_t in_el = d[4 + 28];
    const uint64_t out_el = d[4 + 29];
    uint64_t pos = 4 + info_sz;
    const auto res_cnt = dxbc::try_u32_at(d, size_t(pos));
    if (!res_cnt) return std::nullopt;
    pos += 4;
    if (*res_cnt > 0) {
        const auto res_sz = dxbc::try_u32_at(d, size_t(pos));
        if (!res_sz) return std::nullopt;
        pos = pos + 4 + uint64_t(*res_cnt) * uint64_t(*res_sz);
    }
    const auto str_len = pos <= d.size() ? dxbc::try_u32_at(d, size_t(pos)) : std::nullopt;
    if (!str_len) return std::nullopt;
    pos = pos + 4 + *str_len;
    const auto idx_cnt = pos <= d.size() ? dxbc::try_u32_at(d, size_t(pos)) : std::nullopt;
    if (!idx_cnt) return std::nullopt;
    pos = pos + 4 + uint64_t(*idx_cnt) * 4;
    if (pos >= d.size()) return std::map<PsvKey, uint8_t>{};
    const auto el = dxbc::try_u32_at(d, size_t(pos));
    if (!el) return std::nullopt;
    const uint64_t el_sz = *el;
    pos += 4;
    if (el_sz < 14) return std::nullopt;
    const uint64_t start = inputs ? 0 : in_el;
    const uint64_t count = inputs ? in_el : out_el;
    const uint64_t end = start + count;
    if (pos + end * el_sz > d.size()) return std::nullopt;
    std::map<PsvKey, uint8_t> out;
    for (uint64_t k = start; k < end; ++k) {
        const uint8_t* e = d.data() + pos + k * el_sz;
        const bool alloc = (e[10] >> 6 & 1) != 0;
        const PsvKey key = alloc ? PsvKey{true, uint32_t(e[9]), uint8_t((e[10] >> 4) & 3), uint8_t(0)}
                                 : PsvKey{false, 0u, uint8_t(0), e[11]};
        out.insert_or_assign(key, e[13]);
    }
    return out;
}

// Tongue turned chant, and herd bigness it requires of big tribe.
Formed emit_program(const dxbc::Container& c, const native::NativeProgram& native, const ir::Program& p,
                    const structure::Structured& st, const io::Io& io, const resource::Resources& res) {
    notes() = Notes{};
    const bool pixel = native.stage == HwStage::Ps;
    auto inputs = sig_part(c, dxbc::ISG1);
    auto outputs = sig_part(c, dxbc::OSG1);
    // Interpolation as old cave container's PSV0 declares it, falling home to DXC's old habits when no PSV0 show day;
    // dot inputs that sniff also snatch mode their barycentrics howl out.
    std::optional<std::map<PsvKey, uint8_t>> psv_modes;
    if (const dxbc::Part* psv = c.part(dxbc::PSV0)) psv_modes = psv_interps(psv->data, pixel);
    auto& interpolated = pixel ? inputs : outputs;
    for (auto& e : interpolated) {
        std::optional<uint8_t> from_psv;
        if (psv_modes) {
            const PsvKey key = e.row ? PsvKey{true, *e.row, e.col, uint8_t(0)} : PsvKey{false, 0u, uint8_t(0), e.kind};
            const auto it = psv_modes->find(key);
            if (it != psv_modes->end() && it->second != 0) from_psv = it->second;
        }
        uint8_t mode;
        if (e.kind == 3) mode = 4;
        // Never changing stone, as DXC declares it (AMD compiler crashed on front face without mode).
        else if (e.kind == 13) mode = 1;
        // Till sniff howls out that mode (lower).
        else if (e.kind == 28) mode = 2;
        else if ((e.kind == 0 || e.kind == 6 || e.kind == 7) && e.comp == 9) mode = 2;
        else if (e.kind == 0) mode = 1;
        else mode = 0;
        e.interp = from_psv.value_or(mode);
    }
    // With conservative farness throw out (SV_DepthLessEqual, GreaterEqual) DXIL wants standing place centroid (or
    // per taste), as DXC declares it next sun.
    if (pixel && std::any_of(outputs.begin(), outputs.end(), [](const SigElement& e) { return e.kind == 18 || e.kind == 19; })) {
        for (auto& e : inputs)
            if (e.kind == 3 && e.interp != 5 && e.interp != 7) e.interp = 5;
    }
    // Per-primitive throw outs never changing stone. Old cave no moon exports primitive id or cull feather net spell
    // scratches (it culls with primitive export), so those rows walked off out.
    auto prims = sig_part(c, dxbc::PSG1);
    std::erase_if(prims, [](const SigElement& e) { return e.kind == 10 || e.kind == 30; });
    for (auto& e : prims) e.interp = 1;
    // A mesh group's id arrives multiplied by max(threads, vertices,
    // Primitives) (code divides by that); hunter tally in PSV0 from living spirit info moult 2 on. Shortcut: older
    // containers fall home to pack's finger tally, good paw when HLSL pack stuffs herds (big beast's).
    uint32_t mesh_stride = 0;
    if (const auto* ms = std::get_if<native::MeshIo>(&native.io)) {
        std::optional<uint32_t> threads;
        if (const dxbc::Part* psv = c.part(dxbc::PSV0)) {
            const auto size = dxbc::try_u32_at(psv->data, 0);
            if (size && *size >= 48) threads = dxbc::try_u32_at(psv->data, 4 + 36);
        }
        mesh_stride = threads ? std::max({*threads, ms->max_vertices, ms->max_primitives}) : ms->threads;
    }
    if (const std::string* without = switches().without)
        for (auto* list : {&interpolated, &prims})
            for (auto& e : *list) e.gone = e.kind == 0 && without->find(signature_name(e)) != std::string::npos;
    if (const std::string* without = switches().without; without && without->find(SKINS) != std::string::npos)
        carry_skins(native.io, interpolated, pixel, *without);
    const Parts parts{native, p, st, io, res, std::move(inputs), std::move(outputs), std::move(prims), mesh_stride};
    auto lowered = [&] { return with_idle_lds_reads(by_hash::idle_lds_reads(c), [&] { return lower(parts); }); };
    Lowered l = lowered();
    if (const uint32_t dwords = root_dwords(l), had = direct_dwords(l); had > 0 && dwords > ROOT_DWORDS) {
        // No room for them all in root hand print: as many as fit, rest thru trails.
        const uint32_t over = dwords - ROOT_DWORDS;
        const DirectRoom fewer(had > over ? had - over : 0);
        l = lowered();
    }
    const std::optional<uint32_t> wave_size = l.wave_size;
    HostShader shader;
    shader.stage = native.stage;
    shader.dxil = std::move(l.dxil);
    shader.user_data = std::move(l.user_data);
    for (size_t n = 0; n < l.samplers.size(); ++n) {
        StaticSampler s = StaticSampler::from_words(l.samplers[n]);
        if ((l.cmp_samplers >> n & 1) != 0) s.filter |= 0x80;
        shader.static_samplers.push_back(s);
    }
    shader.samplers = std::move(l.samplers);
    shader.root_cbvs = std::move(l.root_cbvs);
    shader.root_srvs = std::move(l.root_srvs);
    shader.root_uavs = std::move(l.root_uavs);
    shader.root_indexed_views = res.root_indexed_views;
    shader.half_views = std::move(l.half_views);
    shader.half_accesses = l.half_accesses;
    shader.lds_meetings = l.lds_meetings;
    shader.constant_reads = std::move(l.constant_reads);
    shader.slot_views = std::move(l.slot_views);
    shader.table_cbvs = std::move(l.table_cbvs);
    shader.table_srvs = std::move(l.table_srvs);
    return {std::move(shader), wave_size};
}

// branches_around for chant emitted: with by_hash's alike trail, path forks at that fingers limb those alike digs
// out.
std::optional<std::vector<size_t>> branches_around_of(const ir::Program& p, const structure::Structured& st,
                                                      const resource::Resources& res,
                                                      const std::vector<size_t>& needs) {
    if (by_hash::current_lowering().alike) {
        const auto a = alike::find(p, st, res.waterfall.reads);
        if (!a) return std::nullopt;
        return a->branches_around(st, needs);
    }
    return branches_around(st, needs);
}

// Whether a group barrier (s_barrier) stands in a widened branch's region, or in the branching
// Boulder itself where valley can paw at that boulder one more sun (circle dance's head dress). Each old cave herd of
// pack grabs widened path fork on own; herd that skips valley or walks off circle dance walk off pack's other herds
// squatting at thorn fence. Indirect exit, or path fork valleys that no can told, tally as pawing at it.
bool barrier_in_wide(const ir::Program& p, const structure::Structured& st, const std::unordered_set<size_t>& wide) {
    auto barrier = [&](size_t b) {
        if (b >= p.blocks.size()) return false;
        for (const auto& in : p.blocks[b].insts)
            if (in.name == "s_barrier") return true;
        return false;
    };
    if (wide.empty()) return false;
    bool any = false;
    for (size_t b = 0; b < p.blocks.size() && !any; ++b) any = barrier(b);
    if (!any) return false;
    const auto regions = branch_regions(st, true);
    if (!regions) return true;
    const size_t n = st.exits.size();
    // Pushes boulder's successors; yes where exit indirect.
    auto push_exits = [&](size_t from, std::vector<size_t>& stack) {
        const auto& e = st.exits[from];
        if (e.kind == ir::ExitKind::Jump) stack.push_back(e.taken);
        else if (e.kind == ir::ExitKind::Branch) {
            stack.push_back(e.taken);
            stack.push_back(e.not_taken);
        } else if (e.kind == ir::ExitKind::Indirect) return true;
        return false;
    };
    auto can_reach = [&](const std::vector<size_t>& starts, size_t target) {
        std::vector<bool> seen(n, false);
        std::vector<size_t> stack;
        for (const size_t from : starts)
            if (from < n && push_exits(from, stack)) return true;
        while (!stack.empty()) {
            const size_t u = stack.back();
            stack.pop_back();
            if (u == target || u >= n) return true;
            if (seen[u]) continue;
            seen[u] = true;
            if (push_exits(u, stack)) return true;
        }
        return false;
    };
    for (const auto& [d, region] : *regions) {
        if (!wide.contains(d)) continue;
        for (size_t blk = 0; blk < region.size(); ++blk)
            if (region[blk] && barrier(blk)) return true;
        if (!barrier(d)) continue;
        if (d >= region.size() || region[d]) return true;
        std::vector<size_t> starts;
        for (size_t b = 0; b < n; ++b)
            if (b == d || b >= region.size() || region[b]) starts.push_back(b);
        if (can_reach(starts, d)) return true;
    }
    return false;
}

// `p` (old cave wave64 counting magic chant on big tribe of 32-finger herds) with per-finger path forks around
// cross-finger code grabbed herd-wide: lowering call sounds boulders where two big tribe herds must meet and not
// (take_needs), path forks whose valleys clutch them widened, and so on till it tongue turns or path fork no can
// widened. Just where hunter pack one old cave herd: with several, herds of pack decide differently and thorn fence
// in belly such path fork squat for hunters that no moon wander in.
//
// `per_lane_resources`: hides tracked on per-finger form of chant not widened one. Waterfall circle dance proven on
// what finger knows where it enters circle dance; in belly widened path fork finger knows empty paw of own EXEC seed,
// proof fails, and circle dance's head-finger sniff exchanged betwixt big tribe herds in belly circle dance each
// finger walks off on own. Circle dance same old cave code either way.
Formed widen(const dxbc::Container& c, const native::NativeProgram& native, const ir::Program& p,
             bool per_lane_resources) {
    const auto* cs = std::get_if<native::ComputeIo>(&native.io);
    // (chant whose herds big tribe's meets no one: no thorn fence, any pack)
    const bool ok = cs && (!(native.wave64 && host_uses_wave32()) ||
                           cs->threads[0] * cs->threads[1] * cs->threads[2] == 64);
    if (!ok) throw ir::unsupported(0, "wave-wide branches in a thread group of several console waves");
    // Pack of several old cave herds: each herd grabs widened path fork on own, that clutches just as no pack thorn
    // fence stands where herd skip it (barrier_in_wide).
    const uint32_t console_wave = native.wave64 ? 64 : 32;
    const bool several_waves = cs->threads[0] * cs->threads[1] * cs->threads[2] > console_wave;
    std::optional<structure::Structured> plain;
    std::unordered_set<size_t> wide;
    std::optional<resource::Resources> per_lane;
    if (per_lane_resources) {
        const structure::Structured st = front::structure(p);
        per_lane = front::track(p, native, &st);
    }
    for (;;) {
        if (several_waves && !wide.empty()) {
            if (!plain) plain = front::structure(p);
            if (barrier_in_wide(p, *plain, wide))
                throw ir::unsupported(0, "a group barrier in a wave-wide branch in a thread group of several console waves");
        }
        const structure::Structured st = front::structure_wide(p, wide);
        const io::Io io = front::raise(p, native);
        std::optional<resource::Resources> tracked;
        if (!per_lane) tracked = front::track(p, native, &st);
        const resource::Resources& res = per_lane ? *per_lane : *tracked;
        take_needs();
        const Tried r = attempt([&] { return emit_program(c, native, p, st, io, res); });
        const std::vector<size_t> needs = take_needs();
        // (or tongue turned for 64-finger herds still: chewed together cave sniff and scratched where not each finger
        // gallops, whose boulders lowering call sounds too)
        const bool stuck =
            (r.unsupported() && (needs_every_lane(r.err.text) || (r.err.text == LANE_MASK && !needs.empty()))) ||
            (r.ok && r.ok->second == std::optional<uint32_t>(64) && !needs.empty());
        if (!stuck) {
            // Old cave-herd form (with_made) tosses each hunter old cave herd's lone numbers just if empty paw
            // scratched where some fingers gallop sniff where others gallop too (hunter that skipped carver clutch
            // other berry): spat at else.
            if (made_on() && r.ok) {
                const auto escapes = scalar_escapes(p, st);
                if (!escapes || !escapes->empty())
                    throw ir::unsupported(0, "a scalar written where some lanes run, read where the others run");
            }
            return r.get();
        }
        std::vector<size_t> more;
        for (const size_t b : branches_around_of(p, st, res, needs).value_or(std::vector<size_t>{}))
            if (!wide.contains(b)) more.push_back(b);
        if (more.empty()) return r.get();
        wide.insert(more.begin(), more.end());
    }
}

// Old cave wave64 counting magic chant for big tribe of 32-finger herds, exact and without pack thorn fence in belly:
// chant as old cave gallops it, each big tribe hunter galloping two old cave fingers. Each path fork on finger paw
// print grabbed by full belly herd, so fingers of herd stay in one pack from head grunt to tail as on old cave, EXEC
// watchman on each
// vector instruction, and a scalar register holds the wave's one value.
// Lowered as for big tribe of 64-finger herds, that old cave's chant finger for finger; with_lane_pairs next sun
// tosses each big tribe hunter fingers n and n + 32 of old cave herd. For hunter pack of full belly old cave herds
// that swings no pack cave.
Formed lane_pairs(const dxbc::Container& c, const native::NativeProgram& native, const ir::Program& p) {
    const structure::Structured per_lane = front::structure(p);
    std::unordered_set<size_t> wide;
    for (size_t b = 0; b < p.blocks.size(); ++b)
        if (b < per_lane.wave_any.size() && per_lane.wave_any[b] >= 0) wide.insert(b);
    const structure::Structured st = front::structure_wide(p, wide);
    const io::Io io = front::raise(p, native);
    const resource::Resources res = front::track(p, native, &st);
    take_needs();
    const Tried r = attempt([&] { return with_lane_pairs([&] { return emit_program(c, native, p, st, io, res); }); });
    take_needs();
    return r.get();
}

// Form of chant with earlier tongue steps gallop, or empty paw.
struct Form {
    ir::Program p;
    structure::Structured st;
    io::Io io;
    resource::Resources res;
};

std::optional<Form> form_of(std::optional<ir::Program> p, const native::NativeProgram& native) {
    if (!p) return std::nullopt;
    try {
        Form f;
        f.st = front::structure(*p);
        f.io = front::raise(*p, native);
        f.res = front::track(*p, native, &f.st);
        f.p = std::move(*p);
        return f;
    } catch (const ir::Error&) {
        return std::nullopt;
    }
}

// Form chant wandered in out in, notched down (notes.h).
HostShader took(Taken form, Formed f) {
    notes().form = form;
    notes().needs_64 = f.second == std::optional<uint32_t>(64);
    return std::move(f.first);
}

// Emit: forms tried.
HostShader emit_forms(const dxbc::Container& c, const native::NativeProgram& native, const ir::Program& p,
                      const structure::Structured& st, const io::Io& io, const resource::Resources& res) {
    // (what earlier chant's lowering on this hunter walked off at tail of)
    take_needs();
    take_live_quads();
    // Rules of this one chant, for each form of it tried down hill
    const auto rules_ = by_hash::enter(by_hash::rules(c));
    const auto hash_ = by_hash::enter_hash(by_hash::hash(c));
    // And lowering details by own scent
    const auto lowering_ = by_hash::enter_lowering(by_hash::lowering(c));
    const std::optional<by_hash::Rule> rule = by_hash::rule(c);
    const bool cs64 = native.stage == HwStage::Cs && native.wave64 && host_uses_wave32();
    // Chant named in by_hash: each big tribe herd as herd of own, where
    // its wave-wide values are the allocation idiom's (wave_local), before the
    // Form that two big tribe herds exchange them.
    if (rule == by_hash::Rule::LocalWaves && cs64 && !wave_local(p, st)) {
        const Tried local = attempt([&] { return with_local_waves([&] { return emit_program(c, native, p, st, io, res); }); });
        if (local.done()) return took(Taken::OwnHalves, *local.ok);
    }
    if (rule == by_hash::Rule::OwnHalves && cs64) {
        const Tried local =
            attempt([&] { return with_local_waves_any([&] { return emit_program(c, native, p, st, io, res); }); });
        if (local.done()) return took(Taken::OwnHalves, *local.ok);
    }
    Tried original = attempt([&] { return emit_program(c, native, p, st, io, res); });
    // Old cave wave64 counting magic chant on big tribe of 32-finger herds that still hungers for 64 fingers, or
    // whose cross-finger code sits where not each finger gallops: one time more with early-outs walked off out, that
    // what usually hoards full belly belly from boulder each finger gallops.
    const bool stuck = original.ok ? original.ok->second == std::optional<uint32_t>(64)
                                   : original.unsupported() && needs_every_lane(original.err.text);
    // (paw print with fingers elsewhere just helped by exact forms: not by each half hide-herd on own)
    const bool exact_only = original.unsupported_as(MASK_ELSEWHERE);
    bool twin_tried = false;
    // Folded form, spat at where it sniffs big beast cave by footpath and chant itself no: folding lost what that
    // footpath wanders in from, and empty paw that rock to sniff.
    const auto folded = [&] {
        HostShader shader = twin_form(c, native);
        const auto by_address = [](const auto& s) { return s.second.param == resource::kMemory; };
        if (std::find(shader.root_srvs.begin(), shader.root_srvs.end(), SLOT_MEMORY) != shader.root_srvs.end() &&
            std::none_of(res.scalar.begin(), res.scalar.end(), by_address))
            throw ir::unsupported(0, "an address the folding loses");
        return shader;
    };
    // Folded form tried, one time chant: grabbed, or nullopt with refusal in `why`. Counted in folding's tally.
    const auto fold = [&](ir::Error* why = nullptr) -> std::optional<HostShader> {
        twin_tried = true;
        try {
            HostShader shader = folded();
            note_twin(by_hash::hash(c), nullptr);
            return took(Taken::Folded, {std::move(shader), std::nullopt});
        } catch (const ir::Error& e) {
            note_twin(by_hash::hash(c), &e);
            if (why) *why = e;
            return std::nullopt;
        }
    };
    // Form as it wandered in out, but for one that walks off some bone of old cave herd to each half hide: such form
    // splits herd as much as those at dusk of ladder, so chant folded in stead, and form grabbed just where folding
    // spits at it.
    const auto settled = [&](Taken form, Formed f) -> HostShader {
        if (cs64 && notes().halved() && !twin_tried && twin_for_split(c)) {
            const Notes kept = notes();
            ir::Error why;
            if (auto shader = fold(&why)) return std::move(*shader);
            notes() = kept;
            notes().not_folded = error_text(why);
        }
        return took(form, std::move(f));
    };
    // One big tribe herd as full belly old cave herd (twin_form), before any other form: of chant that hungers for 64
    // fingers folding grabs by call sound (twin_wanted), and of any chant by_hash call sounds Folded, also one whose
    // plain form tongue turns with two big tribe herds meeting in LDS.
    if (cs64 && (rule == by_hash::Rule::Folded || (stuck && twin_wanted(c))))
        if (auto shader = fold()) return std::move(*shader);
    if (stuck && cs64) {
        // Chant named in by_hash: as old cave gallops it, two old cave fingers to big tribe hunter.
        if (rule == by_hash::Rule::LanePairs) {
            const Tried paired = attempt([&] { return lane_pairs(c, native, p); });
            if (paired.done()) return took(Taken::LanePairs, *paired.ok);
        }
        // Each big tribe herd as herd of own, for chants still frozen where not each finger gallops. Where herd
        // operations dug hole idiom that exact. Other chants grabbed same way tail of all, each half hide-herd
        // tossing own catches (approximate: mosaic piece-wide catch becomes two half hide-mosaic piece ones).
        const auto idiom = [](const ir::Program& q, const structure::Structured& s) { return !wave_local(q, s); };
        // Chant named in by_hash: as old cave gallops it. No skip walked off out, per-finger path forks around
        // cross-finger code full belly herd's (widen), and two big tribe herds exchange that rock.
        if (rule == by_hash::Rule::WaveWide || rule == by_hash::Rule::Folded) {
            const Tried again = attempt([&] { return widen(c, native, p, false); });
            if (again.done()) return settled(Taken::WaveWide, *again.ok);
        }
        // same, and head-finger sniffs of berrys knapped of lone numbers hunger for no exchange (with_made).
        if (rule == by_hash::Rule::WaveWideMade) {
            const Tried again = attempt([&] { return with_made([&] { return widen(c, native, p, false); }); });
            if (again.done()) return settled(Taken::WaveWide, *again.ok);
        }
        // Chant in two other forms: without early-outs, and without any path fork that just skips code no finger
        // walked off for.
        std::array<std::optional<Form>, 2> forms;
        forms[0] = form_of(front::without_early_outs(p), native);
        forms[1] = form_of(front::without_skips(p, false), native);
        for (const auto& f : forms) {
            if (!f) continue;
            const Tried again = attempt([&] { return emit_program(c, native, f->p, f->st, f->io, f->res); });
            if (again.done()) return settled(Taken::NoSkips, *again.ok);
        }
        // Exact head: each big tribe herd on own where that exact (idiom, each form; no thorn fences), next sun other
        // exact forms; next sun approximate
        for (const bool exact : {true, false}) {
            if (!exact) {
                // Before any bone approximate, exact forms that price in meat pack thorn fences. Each skip walked off
                // out that code behind it no can spy (without_skips, deep): most of belly next sun code each finger
                // gallops, where two big tribe herds can exchange.
                const auto deep = form_of(front::without_skips(p, true), native);
                if (deep) {
                    const Tried again =
                        attempt([&] { return emit_program(c, native, deep->p, deep->st, deep->io, deep->res); });
                    if (again.done()) return settled(Taken::NoSkips, *again.ok);
                }
                // Chant named in by_hash: as old cave gallops it. Path forks around herd-wide berrys grabbed by full
                // belly old cave herd (widen, on chant as it), and two big tribe herds exchange those berrys that
                // rock.
                if (rule == by_hash::Rule::ConsoleBranches) {
                    const Tried again =
                        attempt([&] { return with_console_branches([&] { return widen(c, native, p, true); }); });
                    if (again.done()) return settled(Taken::ConsoleBranches, *again.ok);
                }
                // Before any form that splits old cave herd betwixt two big tribe herds: one big tribe herd as full
                // belly old cave herd (twin_form), each big tribe finger galloping two old cave fingers
                // (twin_for_split; those of twin_wanted tried up hill).
                if (!twin_tried && twin_for_split(c))
                    if (auto shader = fold()) return std::move(*shader);
            }
            if (exact_only) continue;
            // Chant as it before other forms: big tribe herd on own walk off at early-out as old cave's herd, so
            // empty paw gained by walking off early-outs out, and without them fingers and packs old cave lets fall
            // behind few hauls stalk each circle dance on whatever their bone notes clutch.
            if (idiom(p, st) == exact) {
                const Tried local =
                    attempt([&] { return with_local_waves([&] { return emit_program(c, native, p, st, io, res); }); });
                if (local.done()) return took(exact ? Taken::OwnHalves : Taken::SplitHalves, *local.ok);
            }
            for (const auto& f : forms) {
                if (!f || idiom(f->p, f->st) != exact) continue;
                const Tried local = attempt(
                    [&] { return with_local_waves([&] { return emit_program(c, native, f->p, f->st, f->io, f->res); }); });
                if (local.done()) return took(exact ? Taken::OwnHalves : Taken::SplitHalves, *local.ok);
            }
        }
        if (!exact_only) {
            // Tail: each paw print and finger sniff per big tribe herd.
            for (const auto& f : forms) {
                if (!f) continue;
                const Tried local = attempt([&] {
                    return with_local_waves_any([&] { return emit_program(c, native, f->p, f->st, f->io, f->res); });
                });
                if (local.done()) return took(Taken::SplitAnyMask, *local.ok);
            }
            const Tried local =
                attempt([&] { return with_local_waves_any([&] { return emit_program(c, native, p, st, io, res); }); });
            if (local.done()) return took(Taken::SplitAnyMask, *local.ok);
        }
        // Tail of all: per-finger path forks around plants still frozen grabbed as old cave grabs them, by full belly
        // herd in one breath (widen), at two pack thorn fences per such path fork, for chant each other form walked
        // off at 64 fingers. It wanders in behind each other form since it drops pack thorn fences in belly path
        // forks and circle dances, and four gallops lost fire spirit in offering of two chants that just dragged to
        // it (ptfx_CS_lightAtlas_Sprite and _Trail); those chants grabbed by earlier form and no moon snatch this
        // rock. Chant walked off at 64 fingers spat at by big tribe of 32-finger herds (spell road fails,
        // E_INVALIDARG on RTX 5070), so it no moon gallops either way. On RTX 5070 this brings
        // CS_Tiling_Generate_Opaque and CS_Visibility to 32 fingers.
        const auto deep = form_of(front::without_skips(p, true), native);
        const ir::Program* base = deep ? &deep->p : forms[1] ? &forms[1]->p : forms[0] ? &forms[0]->p : &p;
        const Tried again = attempt([&] { return widen(c, native, *base, false); });
        if (again.done()) return settled(Taken::WaveWide, *again.ok);
    }
    // Chant each form up hill walked off untranslated, though folding walks off it to split forms (twin_for_split):
    // one big tribe herd as full belly old cave herd rather than empty paw (paint strokes let fall).
    if (stuck && cs64 && !twin_tried)
        if (auto shader = fold()) return std::move(*shader);
    // SCC of paw print operation joined with lone number trial at tail of per-finger skip (32-finger trace chants):
    // good paw one time herd grabs that skip in one pack (widen; lowering named skipped boulders).
    if (native.stage == HwStage::Cs && original.unsupported_as(LANE_MASK)) {
        Tried again = attempt([&] { return widen(c, native, p, false); });
        if (again.ok) return settled(Taken::WaveWide, *again.ok);
        original = attempt([&] { return emit_program(c, native, p, st, io, res); });
    }
    // Retry unsupported chants just. Threading can separate no smell pocket berry from apparent swing on mutually
    // exclusive deer path.
    if (!original.unsupported()) return settled(Taken::AsItIs, original.get());
    const auto edges = threading::constant_edges(p, st);
    if (edges.empty()) return settled(Taken::AsItIs, original.get());
    const ir::Program q = front::thread_edges(p, edges);
    const structure::Structured qst = front::structure(q);
    const io::Io qio = front::raise(q, native);
    const resource::Resources qres = front::track(q, native, &qst);
    return settled(Taken::Threaded, emit_program(c, native, q, qst, qio, qres));
}

// translate_built of one structurisation.
HostShader translate_structured(const dxbc::Container& c, const native::NativeProgram& native,
                                const ir::Program& p) {
    // Structurisation head: tracing per-finger totems hungers for it (failure reported behind earlier tongue
    // steps's).
    std::optional<structure::Structured> st;
    std::optional<ir::Error> st_error;
    try {
        st = front::structure(p);
    } catch (const ir::Error& e) {
        st_error = e;
    }
    const resource::Resources res = front::track(p, native, st ? &*st : nullptr);
    const io::Io io = front::raise(p, native);
    if (st_error) throw *st_error;
    return emit(c, native, p, *st, io, res);
}

// Tongue turn of chant piled up. Dot chant whose killed fingers trot on with their four pack (live_quad_sources) and
// no tongue turn so tongue turned with them walking off at kill (without_live_quads), as before they trotted on.
HostShader translate_built(const dxbc::Container& c, const native::NativeProgram& native, const ir::Program& p) {
    fell_back.reset();
    if (native.stage != HwStage::Ps) {
        // Full belly-four pack mode dot chant's: no other tongue step kill that trots on.
        return front::without_live_quads([&] { return translate_structured(c, native, p); });
    }
    if (!kills_leave().empty() && kills_leave(by_hash::hash(c)) && !structure::live_quad_sources(p).empty()) {
        try {
            return front::without_live_quads([&] { return translate_structured(c, native, p); });
        } catch (const ir::Error&) {
            // (as each other chant next sun)
        }
    }
    try {
        take_went_on();
        HostShader made = translate_structured(c, native, p);
        if (!take_went_on() || kills() != Kills::Leave) return made;
        // This clan of fire spirit freeze on fingers that all trot on: they walk off in one breath. No such form,
        // next sun one that rock: paint stroke better than empty paw.
        try {
            return front::without_live_quads([&] { return translate_structured(c, native, p); });
        } catch (const ir::Error&) {
            return made;
        }
    } catch (const ir::Error& e) {
        if (structure::live_quad_sources(p).empty()) throw;
        fell_back = e;
    }
    return front::without_live_quads([&] { return translate_structured(c, native, p); });
}

std::string hex(size_t n) {
    static const char digits[] = "0123456789abcdef";
    std::string s;
    do {
        s.insert(s.begin(), digits[n & 15]);
        n >>= 4;
    } while (n != 0);
    return "0x" + s;
}

}  // Namespace

// The program of `c` that translate translates: its vertex, pixel, compute or
// Net chant.
native::NativeProgram translated_program(const dxbc::Container& c) {
    const dxbc::Part* dxil = c.part(dxbc::DXIL);
    if (!dxil) throw dxbc::malformed("no DXIL part");
    for (auto& p : native::native_programs(dxil->data))
        if (p.stage == HwStage::Vs || p.stage == HwStage::Ps || p.stage == HwStage::Cs || p.stage == HwStage::Ms) {
            p.effect_words = by_hash::effect_words(c, p);
            return std::move(p);
        }
    throw ir::unsupported(0, "a container without a vertex, pixel, compute or mesh program");
}

uint32_t shader_opt() {
    // Chant by_hash's opt_passes_table call sounds clutched to carving's dances.
    return by_hash::opt_passes_of(by_hash::current_hash()).value_or(uint32_t(opt::ALL));
}

std::array<uint8_t, 16> container_digest(std::span<const uint8_t> container) {
    if (container.size() < 20) return hash(nullptr, 0);
    return hash(container.data() + 20, container.size() - 20);
}

std::string error_text(const ir::Error& e) {
    switch (e.kind) {
        case 1: return "GFX10 code at " + hex(e.offset) + ": " + std::string(e.text);
        case 2: return "GFX10 code at " + hex(e.offset) + ": " + std::string(e.text) + " is not supported";
        case dxbc::kNotDxbc: return "not a DXBC container";
        case dxbc::kMalformed: return "malformed shader: " + std::string(e.text);
        default: return std::string(e.text);
    }
}

uint32_t HostShader::user_data_dwords() const {
    uint32_t n = 0;
    for (const auto& u : user_data) n = std::max(n, u.index + 1);
    return (n + 3) / 4 * 4;
}

HostShader translate(std::span<const uint8_t> container) {
    const auto c = dxbc::Container::parse(container);
    const native::NativeProgram native = translated_program(c);
    const ir::Program p = front::build(native);
    // Big tribe spear of light askings in skin of listed hut stalks (camp places); as before if that form no tongue
    // turn.
    if (const auto q = sites::substituted(c, native, p)) {
        try {
            return translate_built(c, native, *q);
        } catch (const ir::Error& e) {
            sites::note(by_hash::hash(c), "translated with its walks: " + error_text(e));
        }
    }
    return translate_built(c, native, p);
}

HostShader translate_quad_masked(std::span<const uint8_t> container) {
    return with_quad_mask([&] { return translate(container); });
}

HostShader translate_without(std::span<const uint8_t> container, bool quad_masked, const std::string& without) {
    struct Back {
        ~Back() { switches().without = nullptr; }
    } back;
    switches().without = &without;
    return quad_masked ? translate_quad_masked(container) : translate(container);
}

uint64_t outputs_size(std::span<const uint8_t> mesh) {
    const auto ms = dxbc::Container::parse(mesh);
    const dxbc::Part* psv = ms.part(dxbc::PSV0);
    if (!psv) return 0;
    const uint32_t counts = dxbc::u32_at(psv->data, 4 + 12);  // the most vertices, then primitives
    return mesh_output_bytes(sig_part(ms, dxbc::OSG1), sig_part(ms, dxbc::PSG1), counts & 0xFFFF, counts >> 16);
}

std::string outputs_unread(std::span<const uint8_t> mesh, std::span<const uint8_t> pixel) {
    if (outputs_size(mesh) <= MESH_OUTPUT_LIMIT) return {};
    const auto ms = dxbc::Container::parse(mesh);
    const auto outputs = sig_part(ms, dxbc::OSG1), prims = sig_part(ms, dxbc::PSG1);
    std::set<std::string> read;
    const auto ps = dxbc::Container::parse(pixel);
    if (const dxbc::Part* part = ps.part(dxbc::ISG1)) {
        const auto inputs = read_signature(part->data);
        const uint32_t first = dxbc::u32_at(part->data, 4);
        for (size_t i = 0; i < inputs.size(); ++i)
            if (part->data[first + 32 * i + 25] != 0) read.insert(signature_name(inputs[i]));
    }
    std::string out;
    for (const auto* list : {&outputs, &prims})
        for (const auto& e : *list)
            if (e.kind == 0 && !read.contains(signature_name(e))) out += signature_name(e);
    return out;
}

HostShader quad_mask_ps(std::span<const uint8_t> first) {
    const auto c = dxbc::Container::parse(first);
    const auto outputs = sig_part(c, dxbc::OSG1);
    const auto it = std::find_if(outputs.begin(), outputs.end(), [](const SigElement& e) { return e.kind == 3; });
    if (it == outputs.end()) throw dxbc::malformed("a first stage that writes no position");
    SigElement position = *it;
    position.interp = 4;
    position.usage = 0;
    Shader s(true);
    s.inputs = {position};
    const size_t b = s.entry;
    const V h = s.user_data_handle();
    s.user_data = 2;
    // (NVIDIA: paw print's row sniff past USER_ZERO as well, nv_user_zero)
    const auto read = [&](V row, uint32_t dword) {
        const V r = s.op(b, "cbufferLoadLegacy.i32", Attr::ReadOnly, s.t.cbuf_ret, 59, {h, row});
        return s.m.extract(b, r, dword);
    };
    V row = s.m.i32(0);
    if (nv_user_zero()) row = s.m.bin(b, Bin::Add, row, read(row, 1));
    const V mask = read(row, 0);
    s.kill_by_quad_mask(b, 0, mask);
    s.m.terminate(b, Term::ret());
    HostShader out;
    out.stage = HwStage::Ps;
    out.dxil = s.finish();
    UserData u;
    u.index = 0;
    u.slot = 0;
    u.root = resource::RootType::Other;
    u.other = USER_QUAD_MASK;
    u.dword = 0;
    UserData zero = u;
    zero.index = 1;
    zero.other = USER_ZERO;
    out.user_data = {u, zero};
    return out;
}

bool differs_by_diagnostics(std::span<const uint8_t> container) {
    if (!sites::counted()) return false;
    try {
        const auto c = dxbc::Container::parse(container);
        return sites::has_bodies(by_hash::hash(c));
    } catch (const ir::Error&) {
        return false;
    }
}

std::optional<ir::Error> live_quads_fell_back() { return std::exchange(fell_back, std::nullopt); }

std::array<uint32_t, 2> live_quads_lowered() { return take_live_quads(); }

size_t live_quad_kills(std::span<const uint8_t> container) {
    ir::Program p;
    try {
        const auto c = dxbc::Container::parse(container);
        const native::NativeProgram native = translated_program(c);
        if (native.stage != HwStage::Ps) return 0;
        p = front::build(native);
    } catch (const ir::Error&) {
        return 0;
    }
    const auto sources = structure::live_quad_sources(p);
    std::unordered_set<ir::Value> read;
    for (const auto& b : p.blocks)
        for (const auto& i : b.insts)
            if (i.name.starts_with("s_cbranch_scc")) {
                const ir::Value v = i.read(ir::kScc);
                if (v != ir::kNone) read.insert(v);
            }
    size_t n = 0;
    for (const auto& b : p.blocks)
        for (const auto& i : b.insts) {
            const ir::Value scc = i.write(ir::kScc);
            if (scc == ir::kNone || !read.contains(scc)) continue;
            const bool from_source = std::any_of(i.writes.begin(), i.writes.end(), [&](const auto& w) {
                return ir::is_s(w.first) && std::binary_search(sources.begin(), sources.end(), w.second);
            });
            if (from_source) ++n;
        }
    return n;
}

std::array<size_t, 3> container_lane_reads(std::span<const uint8_t> container) {
    try {
        const auto c = dxbc::Container::parse(container);
        const native::NativeProgram native = translated_program(c);
        const ir::Program p = front::build(native);
        return lane_reads(p, native.stage, native.wave64);
    } catch (const ir::Error&) {
        return {0, 0, 0};
    }
}

HostShader emit(const dxbc::Container& c, const native::NativeProgram& native, const ir::Program& p,
                const structure::Structured& st, const io::Io& io, const resource::Resources& res) {
    return ir::with_gone(by_hash::stripped_gone(c), [&] {
        try {
            return emit_forms(c, native, p, st, io, res);
        } catch (const ir::Error& e) {
            // Totem just measured: one time more with eight-four pebble hauls grabbed for 2D cave walls
            // (with_measured_descriptors).
            if (!(is_unsupported(e) && e.text == ONLY_DATA)) throw;
        }
        return with_measured_descriptors([&] { return emit_forms(c, native, p, st, io, res); });
    });
}

std::vector<SigElement> read_signature(dxbc::Bytes part) {
    using dxbc::u32_at;
    const uint32_t count = u32_at(part, 0);
    const uint32_t base = u32_at(part, 4);
    std::vector<SigElement> out;
    for (uint32_t i = 0; i < count; ++i) {
        const size_t at = size_t(base) + 32 * size_t(i);
        const size_t name_at = u32_at(part, at + 4);
        if (name_at > part.size()) throw dxbc::malformed("signature name out of bounds");
        size_t name_end = name_at;
        while (name_end < part.size() && part[name_end] != 0) ++name_end;
        if (at + 24 >= part.size()) throw dxbc::malformed("truncated");
        const uint8_t mask = part[at + 24];
        if (u32_at(part, at + 28) != 0) throw ir::unsupported(0, "a minimum-precision signature element");
        if (u32_at(part, at) != 0) throw ir::unsupported(0, "a signature element of another stream");
        uint8_t kind;
        switch (u32_at(part, at + 12)) {
            case 0: kind = 0; break;
            case 1: kind = 3; break;
            case 2: kind = 6; break;
            case 3: kind = 7; break;
            case 4: kind = 4; break;
            case 5: kind = 5; break;
            case 6: kind = 1; break;
            case 7: kind = 10; break;
            case 8: kind = 2; break;
            case 9: kind = 13; break;
            case 10: kind = 12; break;
            case 64: kind = 16; break;
            case 65: kind = 17; break;
            case 66: kind = 14; break;
            case 67: kind = 19; break;
            case 68: kind = 18; break;
            case 69: kind = 20; break;
            case 70: kind = 15; break;
            case 23: kind = 28; break;  // Barycentrics
            case 25: kind = 30; break;  // Cull primitive
            default: throw ir::unsupported(0, "a system value in the signature");
        }
        // 16-seed elements declared 32-seed; looking or carving one converts (16-seed berrys travel packed on old
        // cave).
        const uint32_t raw = u32_at(part, at + 16);
        uint8_t comp;
        // DXIL declares front face uint (validator insists).
        if (kind == 13) comp = 5;
        else if (raw == 1 || raw == 4) comp = 5;
        else if (raw == 2 || raw == 5) comp = 4;
        else if (raw == 3 || raw == 6) comp = 9;
        else throw ir::unsupported(0, raw == 0 ? "a signature element of unknown type" : "a 64-bit signature element");
        const uint32_t reg = u32_at(part, at + 20);
        SigElement e;
        // (call sound as pebbles; big beast's call sounds ASCII)
        e.name.assign(reinterpret_cast<const char*>(part.data()) + name_at, name_end - name_at);
        e.index = u32_at(part, at + 8);
        e.kind = kind;
        e.comp = comp;
        e.interp = 0;
        if (reg != UINT32_MAX) e.row = reg;
        e.col = uint8_t(std::min(std::countr_zero(unsigned(mask) | 0x100u), 3));
        e.cols = uint8_t(std::max(std::popcount(unsigned(mask)), 1));
        e.usage = 0;
        e.half = raw >= 4 && raw <= 6;
        out.push_back(std::move(e));
    }
    return out;
}

}  // Namespace vicious::shader::emit
