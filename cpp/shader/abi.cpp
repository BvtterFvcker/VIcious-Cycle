// The translator's C interface (bridge/translator.h). Every call catches
// what the translator throws: a translation error comes back as its text, a
// broken invariant as "translator panic: <what>".
#include "bridge/translator.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <variant>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "shader/dxbc/dxbc.h"
#include "shader/emit/by_hash.h"
#include "shader/emit/emit.h"
#include "shader/emit/f16native.h"
#include "shader/emit/interphigh.h"
#include "shader/emit/lower.h"
#include "shader/emit/meshexact.h"
#include "shader/emit/shader.h"
#include "shader/emit/sites.h"
#include "shader/gfx10/isa.h"
#include "shader/native/native.h"
#include "shader/replace/replace.h"
#include "shader/spill/spill.h"
#include "shader/translator.h"

namespace sh = vicious::shader;
using sh::native::HwStage;
using sh::resource::RootType;

namespace {

ViciousBytes give(std::span<const uint8_t> b) {
    ViciousBytes out{nullptr, b.size()};
    if (!b.empty()) {
        out.data = new uint8_t[b.size()];
        std::memcpy(out.data, b.data(), b.size());
    }
    return out;
}
ViciousBytes give(std::string_view s) { return give(std::span(reinterpret_cast<const uint8_t*>(s.data()), s.size())); }

std::span<const uint8_t> view(const uint8_t* p, size_t n) { return p ? std::span(p, n) : std::span<const uint8_t>(); }

// Runs `f`, a translation step; false with `error` set when it threw.
template <class F>
bool guarded(F&& f, std::string& error) {
    try {
        f();
        return true;
    } catch (const sh::ir::Error& e) {
        error = sh::emit::error_text(e);
    } catch (const sh::ir::Panic& p) {
        error = std::string("translator panic: ") + std::string(p.text);
    } catch (const std::exception& e) {
        error = std::string("translator panic: ") + e.what();
    }
    return false;
}

// ---- the shader cache's entry encoding (VSH1) ----

constexpr uint8_t MAGIC[4] = {'V', 'S', 'H', '1'};
constexpr HwStage STAGES[8] = {HwStage::Ls, HwStage::Hs, HwStage::Es, HwStage::Gs,
                               HwStage::Vs, HwStage::Ps, HwStage::Ms, HwStage::Cs};

uint32_t root_code(RootType r, uint32_t other) {
    switch (r) {
        case RootType::Constants: return 0;
        case RootType::Descriptor: return 1;
        case RootType::Table: return 2;
        case RootType::ImmediateSampler: return 3;
        case RootType::ResourceHeap: return 4;
        case RootType::SamplerHeap: return 5;
        default: return 6 + other;
    }
}

void root_type(uint32_t code, RootType& r, uint32_t& other) {
    other = 0;
    switch (code) {
        case 0: r = RootType::Constants; return;
        case 1: r = RootType::Descriptor; return;
        case 2: r = RootType::Table; return;
        case 3: r = RootType::ImmediateSampler; return;
        case 4: r = RootType::ResourceHeap; return;
        case 5: r = RootType::SamplerHeap; return;
        default: r = RootType::Other, other = code - 6; return;
    }
}

uint32_t float_bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
float bits_float(uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

std::vector<uint8_t> encode(const sh::emit::HostShader& s) {
    std::vector<uint8_t> out(MAGIC, MAGIC + 4);
    const auto word = [&](uint32_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i)));
    };
    const auto at = std::find(std::begin(STAGES), std::end(STAGES), s.stage);
    word(at == std::end(STAGES) ? 0 : uint32_t(at - std::begin(STAGES)));
    word(uint32_t(s.dxil.size()));
    out.insert(out.end(), s.dxil.begin(), s.dxil.end());
    word(uint32_t(s.user_data.size()));
    for (const auto& u : s.user_data) {
        word(u.index), word(u.slot), word(root_code(u.root, u.other)), word(u.dword);
    }
    word(uint32_t(s.samplers.size()));
    for (const auto& w : s.samplers)
        for (const uint32_t v : w) word(v);
    word(uint32_t(s.static_samplers.size()));
    for (const auto& t : s.static_samplers) {
        word(t.filter), word(t.address[0]), word(t.address[1]), word(t.address[2]);
        word(float_bits(t.mip_lod_bias)), word(t.max_anisotropy), word(t.comparison), word(t.border);
        word(float_bits(t.min_lod)), word(float_bits(t.max_lod));
    }
    for (const auto* slots : {&s.root_cbvs, &s.root_srvs, &s.root_uavs}) {
        word(uint32_t(slots->size()));
        out.insert(out.end(), slots->begin(), slots->end());
    }
    word(uint32_t(s.root_indexed_views.size()));
    for (const auto& v : s.root_indexed_views) {
        word(v.table_slot), word(v.constant_slot), word(v.constant_dword), word(v.byte_offset), word(v.shift);
    }
    word(uint32_t(s.half_views.size()));
    for (const auto& [slot, dword] : s.half_views) word(slot), word(dword);
    word(s.half_accesses);
    word(s.lds_meetings[0]), word(s.lds_meetings[1]);
    word(uint32_t(s.constant_reads.size()));
    for (const auto& [slot, dword, end, computed] : s.constant_reads) word(slot), word(dword), word(end), word(computed);
    word(uint32_t(s.slot_views.size()));
    for (const auto& [slot, entry] : s.slot_views) word(slot), word(entry);
    return out;
}

std::optional<sh::emit::HostShader> decode(std::span<const uint8_t> b) {
    size_t at = 0;
    bool ok = true;
    const auto take = [&](size_t n) -> std::span<const uint8_t> {
        if (!ok || b.size() - at < n) {
            ok = false;
            return {};
        }
        auto s = b.subspan(at, n);
        at += n;
        return s;
    };
    const auto word = [&]() -> uint32_t {
        const auto s = take(4);
        return ok ? uint32_t(s[0]) | uint32_t(s[1]) << 8 | uint32_t(s[2]) << 16 | uint32_t(s[3]) << 24 : 0;
    };
    const auto byte = [&]() -> uint8_t {
        const uint32_t v = word();
        if (v > 255) ok = false;
        return uint8_t(v);
    };
    const auto list = [&]() -> std::vector<uint8_t> {
        const auto s = take(word());
        return ok ? std::vector<uint8_t>(s.begin(), s.end()) : std::vector<uint8_t>();
    };
    const auto m = take(4);
    if (!ok || std::memcmp(m.data(), MAGIC, 4) != 0) return std::nullopt;
    sh::emit::HostShader s;
    const uint32_t stage = word();
    if (stage >= 8) return std::nullopt;
    s.stage = STAGES[stage];
    s.dxil = list();
    for (uint32_t n = word(); ok && n > 0; --n) {
        sh::emit::UserData u;
        u.index = word();
        u.slot = byte();
        root_type(word(), u.root, u.other);
        u.dword = word();
        s.user_data.push_back(u);
    }
    for (uint32_t n = word(); ok && n > 0; --n) s.samplers.push_back({word(), word(), word(), word()});
    for (uint32_t n = word(); ok && n > 0; --n) {
        sh::emit::StaticSampler t;
        t.filter = word();
        t.address = {word(), word(), word()};
        t.mip_lod_bias = bits_float(word());
        t.max_anisotropy = word();
        t.comparison = word();
        t.border = word();
        t.min_lod = bits_float(word());
        t.max_lod = bits_float(word());
        s.static_samplers.push_back(t);
    }
    s.root_cbvs = list();
    s.root_srvs = list();
    s.root_uavs = list();
    for (uint32_t n = word(); ok && n > 0; --n) {
        sh::resource::RootIndexedView v;
        v.table_slot = byte();
        v.constant_slot = byte();
        v.constant_dword = word();
        v.byte_offset = word();
        v.shift = byte();
        if (v.shift >= 32) ok = false;
        s.root_indexed_views.push_back(v);
    }
    for (uint32_t n = word(); ok && n > 0; --n) {
        const uint8_t slot = byte();
        s.half_views.emplace_back(slot, word());
    }
    s.half_accesses = word();
    s.lds_meetings = {word(), word()};
    for (uint32_t n = word(); ok && n > 0; --n) {
        const uint8_t slot = byte();
        const uint32_t dword = word(), end = word(), computed = word();
        s.constant_reads.emplace_back(slot, dword, end, computed);
    }
    for (uint32_t n = word(); ok && n > 0; --n) {
        const uint8_t slot = byte();
        s.slot_views.emplace_back(slot, word());
    }
    if (!ok || at != b.size()) return std::nullopt;
    return s;
}

int32_t shader_out(const std::function<sh::emit::HostShader()>& f, ViciousBytes* out) {
    std::string error;
    sh::emit::HostShader shader;
    if (!guarded([&] { shader = f(); }, error)) {
        *out = give(error);
        return 0;
    }
    *out = give(encode(shader));
    return 1;
}

std::optional<std::vector<sh::native::NativeProgram>> programs_of(std::span<const uint8_t> container) {
    try {
        const auto c = sh::dxbc::Container::parse(container);
        const sh::dxbc::Part* part = c.part(sh::dxbc::DXIL);
        if (!part) return std::nullopt;
        return sh::native::native_programs(part->data);
    } catch (...) {
        return std::nullopt;
    }
}

// Whether a console program can store to buffer memory: a buffer,
// typed-buffer, scalar-memory, flat or global store or atomic, or code that is
// not all known (an instruction of those kinds outside the table, an indirect
// jump, code that does not decode). Stores to textures and to the program's
// own scratch memory do not count.
// Whether it can store through a raw address: the same without the buffer
// kinds. Whether it can store to a texture: an image store or atomic.
struct Stores {
    bool buffers = true, by_address = true, images = true;
};
Stores stores_of(const sh::native::NativeProgram& p) {
    using sh::gfx10::Encoding;
    std::vector<sh::gfx10::Instruction> code;
    sh::gfx10::Refusal refusal;
    if (!sh::gfx10::decode(p.code.data(), p.code.size(), code, refusal)) return Stores{};
    Stores s{false, false, false};
    for (const auto& i : code) {
        const std::string_view n = sh::gfx10::opcode_name(i.encoding, i.opcode);
        const bool known = !n.empty();
        const bool writes = !known || ((n.find("store") != n.npos || n.find("atomic") != n.npos) &&
                                       n.find("scratch") == n.npos);
        const bool jumps = !known || n == "s_setpc_b64" || n == "s_swappc_b64";
        switch (i.encoding) {
            case Encoding::Mubuf:
            case Encoding::Mtbuf: s.buffers |= writes; break;
            case Encoding::Smem:
            case Encoding::Flat:
            case Encoding::Global:
                s.buffers |= writes;
                s.by_address |= writes;
                break;
            case Encoding::Sop1:
                s.buffers |= jumps;
                s.by_address |= jumps;
                break;
            case Encoding::Mimg:
                s.images |= !known || n.find("store") != n.npos || n.find("atomic") != n.npos;
                break;
            default: break;
        }
    }
    return s;
}

bool translated_stage(HwStage s) {
    return s == HwStage::Vs || s == HwStage::Ps || s == HwStage::Ms || s == HwStage::Cs;
}

uint32_t kind_code(sh::native::ResourceType k) {
    switch (k.kind) {
        case sh::native::ResourceKind::Srv: return 0;
        case sh::native::ResourceKind::Sampler: return 1;
        case sh::native::ResourceKind::Cbv: return 2;
        case sh::native::ResourceKind::Uav: return 3;
        default: return 4 + k.n;
    }
}

std::string_view text(const char* p, size_t n) { return p ? std::string_view(p, n) : std::string_view(); }

}  // namespace

extern "C" {

void vicious_translator_free(ViciousBytes bytes) { delete[] bytes.data; }

int32_t vicious_translator_translate(const uint8_t* container, size_t len, int32_t quad_masked, ViciousBytes* out) {
    const auto c = view(container, len);
    return shader_out([&] { return quad_masked ? sh::emit::translate_quad_masked(c) : sh::emit::translate(c); }, out);
}

int32_t vicious_translator_quad_mask_ps(const uint8_t* first, size_t len, ViciousBytes* out) {
    return shader_out([&] { return sh::emit::quad_mask_ps(view(first, len)); }, out);
}

int32_t vicious_translator_rect_list_gs(const uint8_t* vs, size_t vs_len, const uint8_t* ps, size_t ps_len,
                                        int32_t has_ps, ViciousBytes* out) {
    std::string error;
    std::vector<uint8_t> gs;
    const auto p = has_ps ? std::optional<sh::dxbc::Bytes>(view(ps, ps_len)) : std::nullopt;
    if (!guarded([&] { gs = sh::emit::rect_list_gs(view(vs, vs_len), p); }, error)) {
        *out = give(error);
        return 0;
    }
    *out = give(gs);
    return 1;
}

int32_t vicious_translator_differs_by_diagnostics(const uint8_t* container, size_t len) {
    try {
        return sh::emit::differs_by_diagnostics(view(container, len)) ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

void vicious_translator_rules_for(const uint8_t* container, size_t len, uint8_t out[32]) {
    std::array<uint8_t, 32> r{};
    try {
        r = sh::emit::by_hash::rules_for(view(container, len));
    } catch (...) {
    }
    std::memcpy(out, r.data(), 32);
}

int32_t vicious_translator_live_quads_fell_back(ViciousBytes* text) {
    const auto e = sh::emit::live_quads_fell_back();
    if (!e) return 0;
    *text = give(sh::emit::error_text(*e));
    return 1;
}

size_t vicious_translator_live_quad_kills(const uint8_t* container, size_t len) {
    try {
        return sh::emit::live_quad_kills(view(container, len));
    } catch (...) {
        return 0;
    }
}

void vicious_translator_lane_reads(const uint8_t* container, size_t len, size_t out[3]) {
    std::array<size_t, 3> r{};
    try {
        r = sh::emit::container_lane_reads(view(container, len));
    } catch (...) {
    }
    std::copy(r.begin(), r.end(), out);
}

int32_t vicious_translator_facts(const uint8_t* container, size_t len, ViciousProgramFacts* facts, ViciousBytes* used) {
    std::string error;
    std::vector<sh::native::NativeProgram> programs;
    if (!guarded(
            [&] {
                const auto c = sh::dxbc::Container::parse(view(container, len));
                if (const sh::dxbc::Part* part = c.part(sh::dxbc::DXIL)) programs = sh::native::native_programs(part->data);
            },
            error)) {
        *used = give(error);
        return 0;
    }
    *facts = ViciousProgramFacts{1, 1, 1, 0, {0, 0, 0}};
    if (!programs.empty()) {
        facts->stores = facts->stores_by_address = facts->stores_images = 0;
        for (const auto& p : programs) {
            const Stores s = stores_of(p);
            facts->stores |= int32_t(s.buffers);
            facts->stores_by_address |= int32_t(s.by_address);
            facts->stores_images |= int32_t(s.images);
        }
    }
    for (const auto& p : programs) {
        if (const auto* cs = std::get_if<sh::native::ComputeIo>(&p.io)) {
            facts->has_threads = 1;
            std::copy(cs->threads.begin(), cs->threads.end(), facts->threads);
            break;
        }
    }
    std::vector<uint8_t> words;
    const auto word = [&](uint32_t v) {
        for (int i = 0; i < 4; ++i) words.push_back(uint8_t(v >> (8 * i)));
    };
    const auto p = std::find_if(programs.begin(), programs.end(), [](const auto& p) { return translated_stage(p.stage); });
    if (p != programs.end()) {
        for (const auto& u : p->used) {
            word(kind_code(u.kind)), word(root_code(u.root, u.other)), word(u.table_offset_dwords);
            word(u.lower_bound), word(u.stride), word(u.dwords), word(u.user_data), word(u.slot);
        }
    }
    *used = give(words);
    return 1;
}

int32_t vicious_translator_depth_first(const uint8_t* container, size_t len) {
    const auto programs = programs_of(view(container, len));
    if (!programs) return 0;
    for (const auto& p : *programs) {
        const auto* ps = std::get_if<sh::native::PsIo>(&p.io);
        if (p.stage == HwStage::Ps && ps && (ps->db_shader_control & 1u << 12) != 0 &&
            (ps->db_shader_control & (0b111u | 1u << 8)) == 0)
            return 1;
    }
    return 0;
}

int32_t vicious_translator_spilled(const uint8_t* container, size_t len) {
    const auto programs = programs_of(view(container, len));
    if (!programs) return 0;
    return std::any_of(programs->begin(), programs->end(), [](const auto& p) { return sh::spill::is_spilled(p); });
}

uint32_t vicious_translator_loop_limit(void) { return sh::emit::loop_limit(); }
uint32_t vicious_translator_default_loop_limit(void) { return sh::emit::DEFAULT_LOOP_LIMIT; }
void vicious_translator_set_view_heap_limit(uint32_t null_slot) { sh::emit::set_view_heap_limit(null_slot); }
uint32_t vicious_translator_view_heap_limit(void) { return sh::emit::view_heap_limit(); }
void vicious_translator_set_view_title_limit(uint32_t null_slot) { sh::emit::set_view_title_limit(null_slot); }
uint32_t vicious_translator_view_title_limit(void) { return sh::emit::view_title_limit(); }
uint32_t vicious_translator_heap_view_slot(void) { return sh::emit::heap_view_slot(); }
uint32_t vicious_translator_loop_report_slot(void) { return sh::emit::loop_report_slot(); }
uint32_t vicious_translator_mesh_report_slot(void) { return sh::emit::mesh_report_slot(); }
void vicious_translator_set_host_max_wave(uint32_t lanes) { sh::emit::set_host_max_wave(lanes); }
int32_t vicious_translator_host_uses_wave32(void) { return sh::emit::host_uses_wave32() ? 1 : 0; }
void vicious_translator_set_host_device(void* device) {
    sh::emit::set_host_vendor(sh::emit::host_device_vendor(device));
}
int32_t vicious_translator_nv_user_zero(void) { return sh::emit::nv_user_zero() ? 1 : 0; }
uint32_t vicious_translator_shader_opt(void) { return sh::emit::shader_opt_all(); }
int32_t vicious_translator_f16_native_live(void) { return sh::emit::f16native::f16_native_live() ? 1 : 0; }
int32_t vicious_translator_no_vignette(void) { return sh::emit::by_hash::no_vignette() ? 1 : 0; }
int32_t vicious_translator_loop_report(void) { return sh::emit::loop_report() ? 1 : 0; }

uint32_t vicious_translator_setting(uint32_t which, ViciousBytes* unknown) {
    const auto say = [&](const auto& setting) {
        *unknown = give(setting.second ? std::string_view(*setting.second) : std::string_view());
        return uint32_t(setting.first);
    };
    switch (which) {
        case 0: return say(sh::emit::interphigh::interp_high_half_setting());
        case 1: return say(sh::emit::f16native::f16_native_setting());
        default: return say(sh::emit::meshexact::mesh_exact_setting());
    }
}

uint32_t vicious_translator_mesh_exact(void) { return uint32_t(sh::emit::meshexact::mesh_exact()); }

int32_t vicious_translator_summary(uint32_t which, ViciousBytes* line) {
    std::optional<std::string> s;
    switch (which) {
        case 0: s = sh::emit::interphigh::summary(); break;
        case 1: s = sh::emit::f16native::summary(); break;
        case 2: s = sh::emit::by_hash::no_vignette_summary(); break;
        default: s = sh::emit::meshexact::summary(); break;
    }
    if (!s) return 0;
    *line = give(*s);
    return 1;
}

int32_t vicious_translator_loop_report_read(const uint32_t d[4], uint64_t* hash, uint32_t* offset) {
    const auto r = sh::emit::loop_report_read({d[0], d[1], d[2], d[3]});
    if (!r) return 0;
    *hash = r->first;
    *offset = r->second;
    return 1;
}

void vicious_translator_sources_key(uint8_t out[32]) { std::memcpy(out, sh::sources_key().data(), 32); }
size_t vicious_translator_switch_count(void) { return sh::SWITCHES.size(); }
const char* vicious_translator_switch_name(size_t i) { return i < sh::SWITCHES.size() ? sh::SWITCHES[i].data() : ""; }

size_t vicious_translator_constants(uint64_t* out, size_t n) {
    namespace e = sh::emit;
    namespace s = sh::emit::sites;
    const uint64_t all[] = {
        e::SLOT_STRIDES, e::SLOT_SHIFTS, e::SLOT_MEMORY, e::SLOT_TABLES, e::SLOT_FAULTS, e::SLOT_STRIDES_COUNT,
        e::BYTES_IN_HEAP, e::CONSTANTS_IN_HEAP, e::CONSTANTS_REACH, e::USER_VIEW_BIAS, e::USER_GROUP_BASE,
        e::USER_QUAD_MASK, e::USER_ZERO, e::USER_MEMORY_BASE, e::USER_VIEW_ADDRESS, e::MEMORY_FAULTS, e::MEMORY_PAGES,
        e::MESH_REPORT_BUCKETS, e::MESH_REPORT_DWORDS, e::LOOP_REPORT_ENTRIES, e::ROOT_CBV_SPACE, e::SAMPLER_SPACE,
        e::USER_DATA_SPACE, e::EVERY_ENTRY, s::RT_COUNTS, s::SAMPLES_AT, s::SAMPLES, s::SAMPLE_DWORDS,
        s::SAMPLE_SITES, s::SAMPLES_KEPT, s::SITE_SAMPLES, s::programs(), s::SLOT_RTAS, s::RTAS_VIEWS,
        s::SLOT_RT_COUNTS, s::USER_RTAS,
        e::mesh_report_cell::GROUPS, e::mesh_report_cell::USED};
    const size_t count = sizeof all / sizeof all[0];
    std::copy(all, all + std::min(n, count), out);
    return count;
}

int32_t vicious_translator_sites_listed(uint64_t hash) { return sh::emit::sites::listed(hash) ? 1 : 0; }
int32_t vicious_translator_sites_program(uint64_t hash, size_t* k) {
    const auto p = sh::emit::sites::program(hash);
    if (!p) return 0;
    *k = *p;
    return 1;
}
int32_t vicious_translator_sites_program_hash(size_t k, uint64_t* hash) {
    const auto h = sh::emit::sites::program_hash(k);
    if (!h) return 0;
    *hash = *h;
    return 1;
}
size_t vicious_translator_sites_count(void) { return sh::emit::sites::sites_listed(); }
int32_t vicious_translator_sites_counter(size_t n, uint64_t* hash, size_t* place, size_t* count, size_t* entry) {
    const auto c = sh::emit::sites::counter_site(n);
    if (!c) return 0;
    *hash = c->hash, *place = c->place, *count = c->count, *entry = c->entry;
    return 1;
}
int32_t vicious_translator_sites_has_body(size_t n) { return sh::emit::sites::has_body(n) ? 1 : 0; }
int32_t vicious_translator_sites_view_slot(uint32_t n, uint32_t* slot) {
    const auto v = sh::emit::sites::view_slot(n);
    if (!v) return 0;
    *slot = *v;
    return 1;
}

int32_t vicious_replace_open(ViciousBytes* error) {
    std::optional<std::string> e;
    std::string why;
    if (!guarded([&] { e = sh::replace::open(); }, why)) e = why;
    if (!e) return 1;
    *error = give(*e);
    return 0;
}

void vicious_replace_fingerprint(uint8_t out[32]) { std::memcpy(out, sh::replace::fingerprint().data(), 32); }

int32_t vicious_replace_apply(const char* hash, size_t hash_len, const char* stage, size_t stage_len,
                              const uint8_t* host, size_t host_len, ViciousBytes* out, ViciousBytes* path) {
    auto shader = decode(view(host, host_len));
    if (!shader) return 0;
    std::optional<std::filesystem::path> file;
    std::string error;
    if (!guarded([&] { file = sh::replace::apply(text(hash, hash_len), text(stage, stage_len), *shader); }, error) ||
        !file)
        return 0;
    *out = give(encode(*shader));
    const auto u8 = file->u8string();
    *path = give(std::span(reinterpret_cast<const uint8_t*>(u8.data()), u8.size()));
    return 1;
}

void vicious_replace_untranslated(const char* hash, size_t hash_len, const char* stage, size_t stage_len) {
    std::string error;
    guarded([&] { sh::replace::untranslated(text(hash, hash_len), text(stage, stage_len)); }, error);
}

int32_t vicious_replace_without_translation(const uint8_t* container, size_t len, const char* hash, size_t hash_len,
                                            const char* stage, size_t stage_len, ViciousBytes* out) {
    const auto programs = programs_of(view(container, len));
    if (!programs) return 0;
    const auto p = std::find_if(programs->begin(), programs->end(), [](const auto& p) { return translated_stage(p.stage); });
    if (p == programs->end()) return 0;
    std::optional<sh::emit::HostShader> host;
    std::string error;
    if (!guarded([&] { host = sh::replace::without_translation(text(hash, hash_len), text(stage, stage_len), *p); },
                 error) ||
        !host)
        return 0;
    *out = give(encode(*host));
    return 1;
}

int32_t vicious_replace_rects_six(const char* hash, size_t hash_len) {
    return sh::replace::rects_six(text(hash, hash_len)) ? 1 : 0;
}

int32_t vicious_replace_heap_structures(const char* hash, size_t hash_len) {
    return sh::replace::heap_structures(text(hash, hash_len)) ? 1 : 0;
}

void vicious_replace_counts(uint64_t out[3]) {
    const auto c = sh::replace::counts();
    std::copy(c.begin(), c.end(), out);
}

void vicious_replace_report(void) { sh::replace::report(); }

}  // extern "C"
