// Spell under construction (spy shader.h).
#include "shader/emit/shader.h"

#include "shader/emit/emit.h"
#include "shader/emit/env.h"
#include "shader/emit/lower.h"

#include <algorithm>
#include <string>

namespace vicious::shader::emit {

namespace {

std::atomic<uint32_t> VIEW_LIMIT{0};
std::atomic<uint32_t> TITLE_LIMIT{0};

}  // Namespace

void set_view_heap_limit(uint32_t null_slot) { VIEW_LIMIT.store(null_slot, std::memory_order_relaxed); }
uint32_t view_heap_limit() { return VIEW_LIMIT.load(std::memory_order_relaxed); }
void set_view_title_limit(uint32_t null_slot) { TITLE_LIMIT.store(null_slot, std::memory_order_relaxed); }
uint32_t view_title_limit() { return TITLE_LIMIT.load(std::memory_order_relaxed); }

Shader::Shader(bool pixel_) : pixel(pixel_) {
    const Ty void_ = m.void_();
    const Ty i1 = m.int_(1);
    const Ty i8 = m.int_(8);
    const Ty i32 = m.int_(32);
    const Ty f32 = m.float_();
    const Ty i8p = m.ptr(i8);
    const Ty handle = m.named_struct("dx.types.Handle", {i8p});
    const Ty props = m.named_struct("dx.types.ResourceProperties", {i32, i32});
    const Ty bind = m.named_struct("dx.types.ResBind", {i32, i32, i32, i8});
    const Ty cbuf_ret = m.named_struct("dx.types.CBufRet.i32", {i32, i32, i32, i32});
    const Ty res_ret = m.named_struct("dx.types.ResRet.f32", {f32, f32, f32, f32, i32});
    const Ty main_ty = m.func_ty(void_, {});
    m.ptr(main_ty);
    main_ = m.function("main", main_ty, std::nullopt, true);
    entry = m.new_block();
    t = {void_, i1, i32, f32, handle, props, bind, cbuf_ret, res_ret};
}

bool Shader::flat_group() const {
    if (!threads || !wave_size || mesh) return false;
    const auto& th = *threads;
    const uint32_t wave = *wave_size;
    return wave != 0 && th[0] % wave != 0 && (th[0] * th[1] * th[2]) % wave == 0;
}

void Shader::tell_group() {
    m.group_threads = host_threads().value_or(std::array<uint32_t, 3>{});
    m.wave_lanes = wave_size.value_or(0);
}

std::optional<std::array<uint32_t, 3>> Shader::host_threads() const {
    if (!threads) return std::nullopt;
    const auto& th = *threads;
    if (flat_group()) return std::array<uint32_t, 3>{th[0] * th[1] * th[2], 1, 1};
    return th;
}

Why Shader::pair_lanes(uint32_t mode) {
    std::optional<uint32_t> g;
    if (threads) g = (*threads)[0] * (*threads)[1] * (*threads)[2];
    if (!(g && wave_size == 64u && !mesh && *g % 64 == 0 && lds_dwords == 0 && !lds_))
        return "lane pairs: not a compute program of whole 64-lane waves without group memory";
    const uint32_t group = *g;
    std::optional<std::pair<V, std::pair<uint32_t, uint32_t>>> counter;
    if (group > 64) {
        lds_dwords = 1;
        counter = std::pair{lds(), std::pair{0u, mode}};
    }
    if (Why w = m.pair_lanes(counter)) return w;
    threads = std::array<uint32_t, 3>{group / 2, 1, 1};
    wave_size = 32;
    flags |= flags::WAVE_OPS;
    return nullptr;
}

V Shader::lds() {
    if (lds_) return *lds_;
    const Ty arr = m.array(lds_dwords, t.i32);
    const V g = m.global("lds", arr, 3);
    lds_ = g;
    return g;
}

V Shader::op(size_t block, std::string_view name, Attr attr, Ty ret, uint32_t opcode, std::vector<V> args) {
    // Basket step count or element notch stays down hill 2 GiB of pebbles: step counts big beast counting magics from
    // data wrap to near 2^32, and one big tribe heaps on such step count to basket's footpath without bounding it.
    switch (opcode) {
    case 139: case 140: case 68: case 69: case 79: case 78: {
        const size_t at = opcode == 78 ? 2 : 1;
        // (Words asked of card's maker: number its counter gave goes in as it came.)
        if (told_ && args[0] == told_->second) break;
        const uint32_t most = (opcode == 68 || opcode == 69) ? 0x07ff'ffffu : BUFFER_REACH;
        const Ty i32t = t.i32;
        if (args.size() > at && m.type_of(args[at]) == i32t) {
            // (stone table's basket at root SRV: by window hole's pebbles, that no more)
            V last = m.i32(most);
            for (const auto& [reg, h, bytes] : table_srvs)
                if (args[0] == h) last = bytes;
            const V v = op(block, "binary.i32", Attr::ReadNone, i32t, 40, {args[at], last});
            args[at] = v;
        }
        break;
    }
    default: break;
    }
    std::vector<Ty> params{t.i32};
    for (V a : args) params.push_back(m.type_of(a));
    const Ty fty = m.func_ty(ret, std::move(params));
    m.ptr(fty);
    const V f = m.function("dx.op." + std::string(name), fty, attr, false);
    std::vector<V> all{m.i32(opcode)};
    all.insert(all.end(), args.begin(), args.end());
    return m.call(block, f, std::move(all));
}

V Shader::user_data_handle() {
    const V bind = m.aggregate(t.bind, std::vector<V>{m.i32(0), m.i32(0), m.i32(USER_DATA_SPACE), m.i8(2)});
    const size_t block = entry;
    const V i = m.i32(0);
    const V f = m.bool_(false);
    const V h = op(block, "createHandleFromBinding", Attr::ReadNone, t.handle, 217, {bind, i, f});
    // Bigness smelled in finish, that splints this placeholder.
    return annotate(block, h, 13, UINT32_MAX);
}

V Shader::handle_from_binding(uint8_t slot, uint8_t kind) {
    const V r = m.i32(slot);
    const V bind = m.aggregate(t.bind, std::vector<V>{r, r, m.i32(ROOT_CBV_SPACE), m.i8(kind)});
    const V f = m.bool_(false);
    return op(entry, "createHandleFromBinding", Attr::ReadNone, t.handle, 217, {bind, r, f});
}

V Shader::root_cbv_handle(uint8_t slot) {
    for (const auto& [s, h] : root_cbvs)
        if (s == slot) return h;
    V h = handle_from_binding(slot, 2);
    h = annotate(entry, h, 13, 65536);
    root_cbvs.emplace_back(slot, h);
    return h;
}

V Shader::table_word(uint32_t n) {
    if (!table_words_) table_words_ = table_binding(TABLE_CBV_ROWS, 2, 13, (table_words + 3) / 4 * 16);
    const V row = op(entry, "cbufferLoadLegacy.i32", Attr::ReadOnly, t.cbuf_ret, 59, {*table_words_, m.i32(n / 4)});
    return m.extract(entry, row, n % 4);
}

V Shader::table_binding(uint32_t n, uint8_t kind, uint32_t shape, uint32_t size) {
    const V r = m.i32(n);
    const V bind = m.aggregate(t.bind, std::vector<V>{r, r, m.i32(TABLE_CBV_SPACE), m.i8(kind)});
    const V f = m.bool_(false);
    const V h = op(entry, "createHandleFromBinding", Attr::ReadNone, t.handle, 217, {bind, r, f});
    return annotate(entry, h, shape, size);
}

V Shader::table_srv_handle(uint8_t reg) {
    for (const auto& [r, h, bytes] : table_srvs)
        if (r == reg) return h;
    const V h = table_binding(reg, 0, 11, 0);
    flags |= flags::RAW_BUFFERS;
    table_srvs.emplace_back(reg, h, table_word(1 + reg));
    return h;
}

std::pair<V, V> Shader::table_cbv_handle(uint8_t reg) {
    for (const auto& [r, h, first] : table_cbvs)
        if (r == reg) return {h, first};
    const V h = table_binding(reg, 2, 13, 65536);
    V first = table_word(0);
    const V shift = m.i32(4u * reg);
    const V mask = m.i32(15);
    first = m.bin(entry, Bin::LShr, first, shift);
    first = m.bin(entry, Bin::And, first, mask);
    table_cbvs.emplace_back(reg, h, first);
    return {h, first};
}

V Shader::root_srv_handle(uint8_t slot) {
    for (const auto& [s, h] : root_srvs)
        if (s == slot) return h;
    V h = handle_from_binding(slot, 0);
    h = annotate(entry, h, 11, 0);
    flags |= flags::RAW_BUFFERS;
    root_srvs.emplace_back(slot, h);
    return h;
}

V Shader::rtas_handle(uint8_t slot) {
    for (const auto& [s, h] : root_srvs)
        if (s == slot) return h;
    V h = handle_from_binding(slot, 0);
    // (shape 16: spear of light-tracing hut)
    h = annotate(entry, h, 16, 0);
    flags |= flags::RAW_BUFFERS | flags::RAYTRACING_TIER_1_1;
    root_srvs.emplace_back(slot, h);
    return h;
}

V Shader::root_uav_handle(uint8_t slot) {
    for (const auto& [s, h] : root_uavs)
        if (s == slot) return h;
    V h = handle_from_binding(slot, 1);
    h = annotate(entry, h, 11 | 0x1000, 0);
    flags |= flags::RAW_BUFFERS;
    root_uavs.emplace_back(slot, h);
    return h;
}

std::pair<V, V> Shader::told_handles() {
    if (told_) return *told_;
    const V h = handle_from_binding(SLOT_TOLD, 1);
    // (kind 12, on 4 pebbles, scratched: seed 15 says whose counter is asked)
    const V counter = annotate(entry, h, 0x920C, 256);
    const V words = annotate(entry, h, 0x120C, 256);
    root_uavs.emplace_back(SLOT_TOLD, h);
    told_ = std::pair{counter, words};
    return *told_;
}

V Shader::sampler_handle(size_t block, uint32_t n) {
    const V bind = m.aggregate(t.bind, std::vector<V>{m.i32(n), m.i32(n), m.i32(SAMPLER_SPACE), m.i8(3)});
    const V i = m.i32(n);
    const V f = m.bool_(false);
    const V h = op(block, "createHandleFromBinding", Attr::ReadNone, t.handle, 217, {bind, i, f});
    const uint32_t cmp = (cmp_samplers >> n & 1) != 0 ? 0x8000 : 0;
    return annotate(block, h, 14 | cmp, 0);
}

V Shader::annotate(size_t block, V h, uint32_t props0, uint32_t props1) {
    const V p = m.aggregate(t.props, std::vector<V>{m.i32(props0), m.i32(props1)});
    return op(block, "annotateHandle", Attr::ReadNone, t.handle, 216, {h, p});
}

V Shader::heap_handle(size_t block, V index, bool sampler, bool nonuniform, std::pair<uint32_t, uint32_t> props) {
    if (pixel && !nonuniform && index.kind != V::Const && amd_forms()) {
        flags |= flags::WAVE_OPS;
        index = op(block, "waveReadLaneFirst.i32", Attr::NoUnwind, t.i32, 118, {index});
    }
    // Window hole notch past big tribe meat pile sniffs empty paw nest in stead (as dx.op.binary UMin: sniff side by
    // side and select this rock knapped bitcode invalid)
    const uint32_t limit = VIEW_LIMIT.load(std::memory_order_relaxed);
    if (!sampler && limit != 0) {
        const V null = m.i32(limit);
        index = op(block, "binary.i32", Attr::ReadNone, t.i32, 40, {index, null});
    } else if (sampler) {
        // Taster meat pile no more than 2,048 tasters on any big tribe
        const V last = m.i32(2047);
        index = op(block, "binary.i32", Attr::ReadNone, t.i32, 40, {index, last});
    }
    flags |= sampler ? flags::SAMPLER_HEAP : flags::RESOURCE_HEAP;
    const V s = m.bool_(sampler);
    const V n = m.bool_(nonuniform);
    const V h = op(block, "createHandleFromHeap", Attr::ReadNone, t.handle, 218, {index, s, n});
    // UAV (seed 12) of chant of ordered window holes: rasterizer ordered (seed 13)
    uint32_t props0 = props.first;
    if (ordered_views && (props.first & 0x1000) != 0) {
        flags |= flags::ROVS;
        props0 = props.first | 0x2000;
    }
    // (seed 14: globally coherent)
    if (coherent_views && (props.first & 0x1000) != 0) props0 |= 0x4000;
    return annotate(block, h, props0, props.second);
}

void Shader::kill_by_quad_mask(size_t block, size_t position, V mask) {
    inputs[position].usage |= 0b11;
    const V one = m.i32(1);
    auto parity = [&](uint8_t col) {
        std::vector<V> args{m.i32(kept_id(inputs, position)), m.i32(0), m.i8(col), m.undef(t.i32)};
        const V f = op(block, "loadInput.f32", Attr::ReadNone, t.f32, 4, std::move(args));
        const V i = m.cast(block, Cast::FpToUi, f, t.i32);
        return m.bin(block, Bin::And, i, one);
    };
    const V x = parity(0);
    V y = parity(1);
    y = m.bin(block, Bin::Shl, y, one);
    const V bit = m.bin(block, Bin::Or, x, y);
    const V shifted = m.bin(block, Bin::LShr, mask, bit);
    const V keep = m.bin(block, Bin::And, shifted, one);
    const V zero = m.i32(0);
    const V kill = m.cmp(block, pred::EQ, keep, zero);
    op(block, "discard", Attr::NoUnwind, t.void_, 82, {kill});
}

void Shader::fix_user_data_size(uint32_t size) {
    const V old = m.aggregate(t.props, std::vector<V>{m.i32(13), m.i32(UINT32_MAX)});
    const V now = m.aggregate(t.props, std::vector<V>{m.i32(13), m.i32(size)});
    m.replace_const(old, now);
}

std::optional<Md> Shader::signature_md(const std::vector<SigElement>& elements) {
    if (elements.empty()) return std::nullopt;
    auto c32 = [&](uint32_t v) -> std::optional<Md> {
        const V c = m.i32(v);
        return m.md_value(c);
    };
    auto c8 = [&](uint8_t v) -> std::optional<Md> {
        const V c = m.i8(v);
        return m.md_value(c);
    };
    std::vector<std::optional<Md>> list;
    for (size_t id = 0; id < elements.size(); ++id) {
        const SigElement& e = elements[id];
        const auto idx = c32(e.index);
        const std::optional<Md> indices = m.md_node({idx});
        std::optional<Md> usage;
        if (e.usage != 0) {
            const auto tag = c32(3);
            const auto mask = c32(e.usage);
            usage = m.md_node({tag, mask});
        }
        std::vector<std::optional<Md>> ops{c32(uint32_t(id)),
                                           m.md_str(e.name),
                                           c8(e.comp),
                                           c8(e.kind),
                                           indices,
                                           c8(e.interp),
                                           c32(1),
                                           c8(e.cols),
                                           c32(e.row.value_or(UINT32_MAX)),
                                           c8(e.row ? e.col : uint8_t(0xff)),
                                           usage};
        list.push_back(m.md_node(std::move(ops)));
    }
    return m.md_node(std::move(list));
}

std::vector<uint8_t> Shader::finish() {
    const uint32_t ud_size = (user_data * 4 + 15) / 16 * 16;
    fix_user_data_size(ud_size);
    for (auto* list : {&inputs, &outputs, &prims}) std::erase_if(*list, [](const SigElement& e) { return e.gone; });
    // Clean-up, before any bone declared about code: feature whose tail swing it removed must not declared.
    const uint32_t passes = shader_opt() & opt::MODULE;
    tell_group();
#ifdef VICIOUS_DIAGNOSTICS
    m.passes_begin();
#endif
    if (passes != 0) {
        m.optimise(passes);
        // Sniffs dragged out of circle dances, next sun those knapped more than one time on way knapped one time:
        // over cleaned-up hut part, clean-up one more sun behind each for what it walks off.
        if (m.pass("hoist", [&] { return m.hoist(); })) m.optimise(passes);
        if (m.pass("gather", [&] { return m.gather(); })) m.optimise(passes);
        if (copy_joins_on() && m.pass("copy joins", [&] { return m.copy_joins(); })) m.optimise(passes);
    }
    // (Two packs, one square: first looks at both halves. If it can't, chant stays as it came.)
    if (by_hash::both_halves_of(by_hash::current_hash())) {
        Module whole = m;
        const Why why = m.both_halves();
        if (why)
            m = std::move(whole);
        else
            m.optimise(passes);
        if (both_halves_seen) both_halves_seen(why);
    }
    // Dusks of stone tables's baskets at root SRVs, over joined sniffs.
    if (!table_srvs.empty() && m.fence_reads() && passes != 0) m.optimise(passes);
    if (switch_on("VICIOUS_STEP_B5") && m.pass("empty heaps", [&] { return m.empty_heaps(); }) && passes != 0) m.optimise(passes);
    if (passes != 0) {
        // Tail, over what walked off of path forks and coordinates.
        if (pixel && m.pass("quad steps", [&] { return m.quad_steps(); })) m.optimise(passes);
        if (pixel) m.name_steps();
        if (mesh && threads && !amd_forms() && m.pass("early vertices", [&] { return m.mesh_early((*threads)[0], mesh->max_vertices) != 0; })) m.optimise(passes);
        if (mesh_fold_on() && !(switches().without && switches().without->find(ALL_HUNTERS) != std::string::npos)) fold_mesh(passes);
        // (Pack of more than one old cave herd, each herd two halves that squat to trade.)
        if (static const bool even = switch_on("VICIOUS_STEP_I6"); even && threads && !mesh && uint64_t((*threads)[0]) * (*threads)[1] * (*threads)[2] > 64 &&
            wave_size.value_or(64) < 64 && m.pass("even waits", [&] { return m.even_waits() != 0; }))
            m.optimise(passes & opt::DEAD);
        if (by_hash::reads_late_of(by_hash::current_hash())) m.pass("late inputs", [&] { return m.sink_inputs(); });
        // (Fire spirit's flag for herd's talk goes up here if just gates ask, and falls below if none does.)
        if (threads && !mesh && !pixel && by_hash::work_gates_of(by_hash::current_hash()) && work_gates_on() && m.pass("work gates", [&] {
                const auto made = m.work_gates();
                if (made[1]) flags |= flags::WAVE_OPS;
                return made[0] + made[1] != 0;
            }))
            m.optimise(passes & opt::DEAD);
        // Very tail: shapes up hill squinted for by other dances.
        if ((passes & opt::FOLD) && m.pass("clean nothings", [&] { return m.clean_nothings(); })) m.optimise(passes & opt::DEAD);
        // (What was asked for but walked off since is no longer eaten: hunter who makes it may leave it at home.)
        if (static const bool lean = switch_on("VICIOUS_STEP_I3"); lean && pixel)
            if (const auto read = m.gifts_read(inputs.size()))
                for (size_t k = 0; k < inputs.size(); ++k) inputs[k].usage = (*read)[k];
        const Usage used = m.usage();
        const std::pair<uint64_t, bool> pairs[] = {
            {flags::WAVE_OPS, used.wave_ops},
            {flags::INT64, used.int64},
            {flags::TYPED_UAV_LOADS, used.typed_uav_loads},
            {flags::RESOURCE_HEAP, used.heap_views},
            {flags::SAMPLER_HEAP, used.heap_samplers},
            {flags::ATOMIC_TYPED64 | flags::ATOMIC_HEAP64, used.atomic64},
        };
        for (const auto& [flag, u] : pairs)
            if (!u) flags &= ~flag;
    }
    std::optional<Md> resources;
    std::vector<Binding> bindings;
    auto i32c = [&](uint32_t v) {
        const V c = m.i32(v);
        return m.md_value(c);
    };
    if (user_data > 0 || samplers > 0 || !root_cbvs.empty() || !root_srvs.empty() || !root_uavs.empty()) {
        const Md empty = m.md_str("");
        std::optional<Md> cbvs;
        std::vector<std::optional<Md>> cbv_list;
        if (user_data > 0) {
            const Ty arr = m.array((user_data + 3) / 4 * 4, t.i32);
            const Ty ty = m.named_struct("UserData", {arr});
            const Ty p = m.ptr(ty);
            const V u = m.undef(p);
            std::vector<std::optional<Md>> ops{i32c(0), m.md_value(u), empty, i32c(USER_DATA_SPACE),
                                               i32c(0), i32c(1),        i32c(ud_size), std::nullopt};
            cbv_list.push_back(m.md_node(std::move(ops)));
            bindings.push_back({2, USER_DATA_SPACE, 0, 13});
        }
        {
            const Ty blob = m.array(16384, t.i32);
            const Ty ty = m.named_struct("RootCbv", {blob});
            const Ty p = m.ptr(ty);
            const V u = m.undef(p);
            for (const auto& [slot, h] : std::vector(root_cbvs)) {
                std::vector<std::optional<Md>> ops{i32c(uint32_t(cbv_list.size())), m.md_value(u), empty,
                                                   i32c(ROOT_CBV_SPACE), i32c(slot), i32c(1), i32c(65536),
                                                   std::nullopt};
                cbv_list.push_back(m.md_node(std::move(ops)));
                bindings.push_back({2, ROOT_CBV_SPACE, slot, 13});
            }
            std::vector<std::pair<uint32_t, uint32_t>> tables;
            for (const auto& c : table_cbvs) tables.emplace_back(std::get<0>(c), 65536u);
            if (table_words_) tables.emplace_back(TABLE_CBV_ROWS, (table_words + 3) / 4 * 16);
            for (const auto& [reg, size] : tables) {
                std::vector<std::optional<Md>> ops{i32c(uint32_t(cbv_list.size())), m.md_value(u), empty,
                                                   i32c(TABLE_CBV_SPACE), i32c(reg), i32c(1), i32c(size),
                                                   std::nullopt};
                cbv_list.push_back(m.md_node(std::move(ops)));
                bindings.push_back({2, TABLE_CBV_SPACE, reg, 13});
            }
        }
        if (!cbv_list.empty()) cbvs = m.md_node(std::move(cbv_list));
        std::optional<Md> srvs;
        if (!root_srvs.empty() || !table_srvs.empty()) {
            const Ty ty = m.named_struct("struct.ByteAddressBuffer", {t.i32});
            const Ty p = m.ptr(ty);
            const V u0 = m.undef(p);
            std::vector<std::optional<Md>> list;
            const auto all = root_srvs;
            for (size_t n = 0; n < all.size(); ++n) {
                const uint8_t slot = all[n].first;
                const bool rtas = is_rtas_slot(slot);
                V u = u0;
                uint32_t shape = 11;
                std::optional<Md> extra;
                if (rtas) {
                    const Ty rty = m.named_struct("struct.RaytracingAccelerationStructure", {t.i32});
                    const Ty rp = m.ptr(rty);
                    std::vector<std::optional<Md>> ex{i32c(0), i32c(4)};
                    u = m.undef(rp);
                    shape = 16;
                    extra = m.md_node(std::move(ex));
                }
                std::vector<std::optional<Md>> ops{i32c(uint32_t(n)), m.md_value(u), empty, i32c(ROOT_CBV_SPACE),
                                                   i32c(slot),        i32c(1),       i32c(shape), i32c(0),
                                                   extra};
                list.push_back(m.md_node(std::move(ops)));
                bindings.push_back({4, ROOT_CBV_SPACE, slot, shape});
            }
            for (const auto& [reg, h, bytes] : table_srvs) {
                std::vector<std::optional<Md>> ops{i32c(uint32_t(list.size())), m.md_value(u0), empty,
                                                   i32c(TABLE_CBV_SPACE), i32c(reg), i32c(1), i32c(11), i32c(0),
                                                   std::nullopt};
                list.push_back(m.md_node(std::move(ops)));
                bindings.push_back({4, TABLE_CBV_SPACE, reg, 11});
            }
            srvs = m.md_node(std::move(list));
        }
        std::optional<Md> uavs;
        if (!root_uavs.empty()) {
            const Ty ty = m.named_struct("struct.RWByteAddressBuffer", {t.i32});
            const Ty p = m.ptr(ty);
            const V u = m.undef(p);
            const V no0 = m.bool_(false);
            const Md no = m.md_value(no0);
            std::vector<std::optional<Md>> list;
            const auto all = root_uavs;
            for (size_t n = 0; n < all.size(); ++n) {
                const uint8_t slot = all[n].first;
                if (slot == SLOT_TOLD) {
                    const Ty rows = m.named_struct("class.RWStructuredBuffer", {m.named_struct("struct.Asked", {m.array(64, t.i32)})});
                    const V nothing = m.undef(m.ptr(rows));
                    const Md yes = m.md_value(m.bool_(true));
                    const Md stride = m.md_node({i32c(1), i32c(256)});
                    list.push_back(m.md_node({i32c(uint32_t(n)), m.md_value(nothing), empty, i32c(ROOT_CBV_SPACE), i32c(slot),
                                              i32c(1), i32c(12), no, yes, no, stride}));
                    bindings.push_back({9, ROOT_CBV_SPACE, slot, 12});
                    continue;
                }
                std::vector<std::optional<Md>> ops{i32c(uint32_t(n)), m.md_value(u), empty, i32c(ROOT_CBV_SPACE),
                                                   i32c(slot),        i32c(1),       i32c(11), no,
                                                   no,                no,            std::nullopt};
                list.push_back(m.md_node(std::move(ops)));
                bindings.push_back({7, ROOT_CBV_SPACE, slot, 11});
            }
            uavs = m.md_node(std::move(list));
        }
        std::optional<Md> smps;
        if (samplers > 0) {
            const Ty ty = m.named_struct("struct.SamplerState", {t.i32});
            const Ty p = m.ptr(ty);
            const V u = m.undef(p);
            std::vector<std::optional<Md>> list;
            for (uint32_t n = 0; n < samplers; ++n) {
                const uint32_t kind = uint32_t(cmp_samplers >> n & 1);
                std::vector<std::optional<Md>> ops{i32c(n), m.md_value(u), empty,      i32c(SAMPLER_SPACE),
                                                   i32c(n), i32c(1),       i32c(kind), std::nullopt};
                list.push_back(m.md_node(std::move(ops)));
                bindings.push_back({1, SAMPLER_SPACE, n, 14});
            }
            smps = m.md_node(std::move(list));
        }
        resources = m.md_node({srvs, uavs, cbvs, smps});
        auto rank = [](const Binding& b) {
            switch (b.kind) {
            case 2: return 0;
            case 1: return 1;
            case 7: return 3;
            default: return 2;
            }
        };
        std::stable_sort(bindings.begin(), bindings.end(),
                         [&](const Binding& a, const Binding& b) { return rank(a) < rank(b); });
    }
    if (resources) m.named_md("dx.resources", {*resources});
    const bool graphics = !threads || mesh;
    auto scalars = [](const std::vector<SigElement>& els) {
        uint32_t mx = 0;
        for (const auto& e : els)
            if (e.row) mx = std::max(mx, *e.row * 4 + uint32_t(uint8_t(e.col + e.cols)));
        return mx;
    };
    if (graphics) {
        const uint32_t ni = scalars(inputs), no = scalars(outputs);
        std::vector<uint32_t> view{ni, no};
        if (mesh) view.push_back(scalars(prims));
        for (uint32_t i = 0; i < ni; ++i)
            for (uint32_t k = 0; k < (no + 31) / 32; ++k) {
                const uint32_t bits = std::min(no - 32 * k, 32u);
                view.push_back(bits == 32 ? UINT32_MAX : (1u << bits) - 1);
            }
        if (geometry) view.insert(view.end(), {0, 0, 0});
        const Ty arr_ty = m.array(uint32_t(view.size()), t.i32);
        std::vector<V> elems;
        for (uint32_t v : view) elems.push_back(m.i32(v));
        const V arr = m.aggregate(arr_ty, elems);
        const Md arr_md = m.md_value(arr);
        const Md view_node = m.md_node({arr_md});
        m.named_md("dx.viewIdState", {view_node});
    }
    std::optional<Md> sigs;
    if (graphics) {
        const auto ins = signature_md(inputs);
        const auto outs = signature_md(outputs);
        const auto ps = signature_md(prims);
        sigs = m.md_node({ins, outs, ps});
    }
    if (pixel && std::any_of(outputs.begin(), outputs.end(), [](const SigElement& o) { return o.kind == 20; }))
        flags |= flags::STENCIL_REF;
    std::vector<Md> props;
    if (flags != 0) {
        props.push_back(i32c(0));
        const Ty i64t = m.int_(64);
        const V f = m.int_const(i64t, int64_t(flags));
        props.push_back(m.md_value(f));
    }
    if (geometry) {
        props.push_back(i32c(1));
        std::vector<std::optional<Md>> state;
        for (uint32_t n : {3u, geometry->max_vertices, 1u, 5u, 1u}) state.push_back(i32c(n));
        props.push_back(m.md_node(std::move(state)));
    }
    if (const auto ht = host_threads()) {
        std::vector<std::optional<Md>> tl;
        for (uint32_t n : *ht) tl.push_back(i32c(n));
        const Md tn = m.md_node(std::move(tl));
        if (mesh) {
            props.push_back(i32c(9));
            std::vector<std::optional<Md>> node{tn};
            for (uint32_t n : {mesh->max_vertices, mesh->max_primitives, uint32_t(mesh->topology), 0u})
                node.push_back(i32c(n));
            props.push_back(m.md_node(std::move(node)));
        } else {
            props.push_back(i32c(4));
            props.push_back(tn);
        }
    }
    if (wave_size) {
        props.push_back(i32c(11));
        const std::optional<Md> n = i32c(*wave_size);
        props.push_back(m.md_node({n}));
    }
    std::optional<Md> props_md;
    if (!props.empty()) {
        std::vector<std::optional<Md>> ops(props.begin(), props.end());
        props_md = m.md_node(std::move(ops));
    }
    const Md main_md = m.md_value(main_);
    const Md name_md = m.md_str("main");
    const Md entry_md = m.md_node({main_md, name_md, sigs, resources, props_md});
    const Md ident_s = m.md_str("vicious");
    const Md ident = m.md_node({ident_s});
    m.named_md("llvm.ident", {ident});
    const Md one = i32c(1);
    const Md six = i32c(6);
    const Md version = m.md_node({one, six});
    m.named_md("dx.version", {version});
    m.named_md("dx.valver", {version});
    const char* sm_name;
    uint32_t kind;
    if (mesh) {
        sm_name = "ms";
        kind = 13;
    } else if (geometry) {
        sm_name = "gs";
        kind = 2;
    } else if (threads) {
        sm_name = "cs";
        kind = 5;
    } else if (pixel) {
        sm_name = "ps";
        kind = 0;
    } else {
        sm_name = "vs";
        kind = 1;
    }
    const Md sm_s = m.md_str(sm_name);
    const Md sm = m.md_node({sm_s, six, six});
    m.named_md("dx.shaderModel", {sm});
    m.named_md("dx.entryPoints", {entry_md});
    m.single_latches();
    m.mark_as_told();
    const std::vector<uint8_t> bitcode = m.write();
    std::vector<uint8_t> dxil;
    dxil.reserve(24 + bitcode.size());
    auto put32 = [](std::vector<uint8_t>& out, uint32_t v) {
        for (int k = 0; k < 4; ++k) out.push_back(uint8_t(v >> (8 * k)));
    };
    put32(dxil, kind << 16 | 0x66);
    put32(dxil, uint32_t((24 + bitcode.size()) / 4));
    dxil.insert(dxil.end(), {'D', 'X', 'I', 'L'});
    put32(dxil, 0x106);
    put32(dxil, 16);
    put32(dxil, uint32_t(bitcode.size()));
    dxil.insert(dxil.end(), bitcode.begin(), bitcode.end());
    uint64_t features = 0;
    const std::pair<uint64_t, uint64_t> feature_bits[] = {
        {flags::DOUBLES, 0x1},           {flags::STENCIL_REF, 0x200},       {flags::TYPED_UAV_LOADS, 0x800},
        {flags::ROVS, 0x1000},           {flags::WAVE_OPS, 0x4000},         {flags::INT64, 0x8000},
        {flags::BARYCENTRICS, 0x2'0000}, {flags::RESOURCE_HEAP, 0x200'0000}, {flags::SAMPLER_HEAP, 0x400'0000},
        {flags::ATOMIC_TYPED64, 0x40'0000}, {flags::ATOMIC_HEAP64, 0x1000'0000},
        {flags::RAYTRACING_TIER_1_1, 0x10'0000}, {flags::HALVES, 0x4'0000},
    };
    for (const auto& [flag, bit] : feature_bits)
        if (flags & flag) features |= bit;
    std::vector<uint8_t> sfi0(8);
    for (int k = 0; k < 8; ++k) sfi0[k] = uint8_t(features >> (8 * k));
    const std::vector<uint8_t> isg1 = signature(inputs, true);
    const std::vector<uint8_t> osg1 = signature(outputs, false);
    bool flag;
    if (pixel)
        flag = std::any_of(outputs.begin(), outputs.end(), [](const SigElement& o) { return o.kind >= 17 && o.kind <= 19; });
    else
        flag = std::any_of(outputs.begin(), outputs.end(), [](const SigElement& o) { return o.kind == 3; });
    Psv pv;
    pv.stage = uint8_t(kind);
    pv.flag = flag && !threads;
    pv.inputs = &inputs;
    pv.outputs = &outputs;
    pv.prims = &prims;
    if (mesh) pv.mesh = std::pair{*mesh, lds_dwords * 4};
    if (geometry) pv.geometry = geometry->max_vertices;
    pv.bindings = &bindings;
    pv.threads = host_threads().value_or(std::array<uint32_t, 3>{});
    pv.wave_size = wave_size;
    const std::vector<uint8_t> psv0 = psv(pv);
    const std::vector<uint8_t> hash0(20, 0);
    const std::vector<uint8_t> psg1 = signature(prims, false);
    std::vector<Part> parts{{{'S', 'F', 'I', '0'}, &sfi0}, {{'I', 'S', 'G', '1'}, &isg1}, {{'O', 'S', 'G', '1'}, &osg1}};
    if (mesh) parts.push_back({{'P', 'S', 'G', '1'}, &psg1});
    parts.push_back({{'P', 'S', 'V', '0'}, &psv0});
    parts.push_back({{'H', 'A', 'S', 'H'}, &hash0});
    parts.push_back({{'D', 'X', 'I', 'L'}, &dxil});
    return build(parts);
}

}  // Namespace vicious::shader::emit
