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
#include "shader/emit/env.h"
#include "shader/emit/lower.h"
#include "shader/emit/shader.h"
#include "shader/emit/sites.h"
#include "shader/gfx10/isa.h"
#include "shader/native/native.h"
#include "shader/replace/replace.h"
#include "shader/spill/spill.h"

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

uint32_t float_bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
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
    word(uint32_t(s.table_cbvs.size()));
    for (const auto& [reg, slot, dword, end] : s.table_cbvs) word(reg), word(slot), word(dword), word(end);
    word(uint32_t(s.table_srvs.size()));
    for (const auto& [reg, slot, dword] : s.table_srvs) word(reg), word(slot), word(dword);
    return out;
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

int32_t vicious_translator_whole(const uint8_t* container, size_t len, ViciousBytes* out) {
    return shader_out([&] { return sh::emit::translate(view(container, len)); }, out);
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

void vicious_translator_set_view_heap_limit(uint32_t null_slot) { sh::emit::set_view_heap_limit(null_slot); }
uint32_t vicious_translator_view_heap_limit(void) { return sh::emit::view_heap_limit(); }
void vicious_translator_set_view_title_limit(uint32_t null_slot) { sh::emit::set_view_title_limit(null_slot); }
uint32_t vicious_translator_view_title_limit(void) { return sh::emit::view_title_limit(); }
uint32_t vicious_translator_heap_view_slot(void) { return sh::emit::heap_view_slot(); }
void vicious_translator_set_host_max_wave(uint32_t lanes) { sh::emit::set_host_max_wave(lanes); }
void vicious_translator_set_host_min_wave(uint32_t lanes) { sh::emit::set_host_min_wave(lanes); }
void vicious_translator_set_host_device(void* device) {
    uint32_t card = 0;
    sh::emit::set_host_vendor(sh::emit::host_device_vendor(device, &card));
    sh::emit::set_host_card(card);
    sh::emit::set_host_halves(sh::emit::host_device_halves(device));
}
uint32_t vicious_translator_host_vendor(void) { return sh::emit::host_vendor(); }
int32_t vicious_translator_amd_forms(void) { return sh::emit::amd_forms() ? 1 : 0; }
int32_t vicious_translator_nv_user_zero(void) { return sh::emit::nv_user_zero() ? 1 : 0; }
int32_t vicious_translator_sites_listed(uint64_t hash) { return sh::emit::sites::listed(hash) ? 1 : 0; }

int32_t vicious_replace_open(ViciousBytes* error) {
    std::optional<std::string> e;
    std::string why;
    if (!guarded([&] { e = sh::replace::open(); }, why)) e = why;
    if (!e) return 1;
    *error = give(*e);
    return 0;
}

int32_t vicious_replace_rects_six(const char* hash, size_t hash_len) {
    return sh::replace::rects_six(text(hash, hash_len)) ? 1 : 0;
}

void vicious_replace_report(void) { sh::replace::report(); }

}  // extern "C"
