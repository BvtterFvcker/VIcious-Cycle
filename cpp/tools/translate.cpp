// The offline batch: every shader found goes through the translator, and
// what it cannot handle yet is tallied (decision 0003).
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#include "pipeline/hash.h"
#include "shader/dxbc/dxbc.h"
#include "shader/emit/emit.h"
#include "shader/emit/front.h"
#include "shader/emit/host.h"
#include "shader/emit/lower.h"
#include "shader/emit/module.h"
#include "shader/emit/sampler.h"
#include "shader/emit/shader.h"
#include "shader/emit/sites.h"
#include "shader/emit/validator.h"
#include "shader/native/native.h"
#include "shader/replace/replace.h"
#include "tools/print.h"
#include "tools/sources.h"

namespace vicious::tools {

namespace {

namespace fs = std::filesystem;
namespace sh = vicious::shader;
using sh::native::HwStage;
using sh::resource::RootType;

struct Tally {
    size_t containers = 0, duplicates = 0, programs = 0, translated = 0, instructions = 0, structured = 0,
           vector = 0, guarded = 0, opaque = 0, lane_branches = 0, uniform_branches = 0, tracked = 0, loaded = 0,
           built = 0, constant = 0, dynamic = 0, scalar = 0, used = 0;
    // Used-resource entries whose root parameter no descriptor traces to, by
    // resource and root type.
    std::map<std::string, size_t> untraced_used;
    // Root parameters descriptors trace to that no used entry names.
    size_t unlisted = 0;
    size_t io_programs = 0, io_raised = 0, interpolated = 0, vertex_values = 0;
    // Exports by target kind.
    std::map<std::string, size_t> exports;
    size_t compressed = 0;
    size_t emit_programs = 0, emitted = 0, validated = 0, pipelines = 0;
    size_t cs_programs = 0, cs_emitted = 0, cs_validated = 0, cs_pipelines = 0;
    size_t ms_programs = 0, ms_emitted = 0, ms_validated = 0, ms_pipelines = 0;
    size_t replaced = 0;
    size_t live_quads = 0;
    std::array<size_t, 2> live_quad_kills{};
    size_t live_quads_before = 0;
    size_t lds_split = 0;
    std::array<size_t, 2> lds_meetings{};
    // Reason -> programs stopped by it, and the first one.
    std::map<std::string, std::pair<size_t, std::string>> failed;
    // With --list: one line per program and outcome.
    bool list = false;
    std::vector<std::string> lines;

    template <class E>
    void fail(const std::string& reason, E&& example) {
        if (list) {
            const std::string e = example();
            lines.push_back(e + "  " + reason);
            auto it = failed.try_emplace(reason, 0, e).first;
            ++it->second.first;
            return;
        }
        auto it = failed.find(reason);
        if (it == failed.end()) it = failed.emplace(reason, std::make_pair(size_t(0), example())).first;
        ++it->second.first;
    }

    void merge(Tally&& o) {
        containers += o.containers, duplicates += o.duplicates, programs += o.programs, translated += o.translated;
        instructions += o.instructions, structured += o.structured, vector += o.vector, guarded += o.guarded;
        opaque += o.opaque, lane_branches += o.lane_branches, uniform_branches += o.uniform_branches;
        tracked += o.tracked, loaded += o.loaded, built += o.built, constant += o.constant, dynamic += o.dynamic;
        scalar += o.scalar, used += o.used;
        for (const auto& [k, n] : o.untraced_used) untraced_used[k] += n;
        unlisted += o.unlisted, io_programs += o.io_programs, io_raised += o.io_raised;
        interpolated += o.interpolated, vertex_values += o.vertex_values, compressed += o.compressed;
        emit_programs += o.emit_programs, emitted += o.emitted, validated += o.validated, pipelines += o.pipelines;
        cs_programs += o.cs_programs, cs_emitted += o.cs_emitted, cs_validated += o.cs_validated;
        cs_pipelines += o.cs_pipelines, ms_programs += o.ms_programs, ms_emitted += o.ms_emitted;
        ms_validated += o.ms_validated, ms_pipelines += o.ms_pipelines, replaced += o.replaced;
        live_quads += o.live_quads, live_quad_kills[0] += o.live_quad_kills[0];
        live_quad_kills[1] += o.live_quad_kills[1], live_quads_before += o.live_quads_before;
        lds_split += o.lds_split, lds_meetings[0] += o.lds_meetings[0], lds_meetings[1] += o.lds_meetings[1];
        for (const auto& [k, n] : o.exports) exports[k] += n;
        for (auto& l : o.lines) lines.push_back(std::move(l));
        for (auto& [reason, f] : o.failed) {
            auto it = failed.try_emplace(reason, 0, f.second).first;
            it->second.first += f.first;
        }
    }
};

// The optional checks after emission, one set per thread.
struct Checks {
    std::unique_ptr<sh::emit::Validator> validator;
    std::optional<std::pair<sh::emit::host::Host, sh::emit::HostShader>> host;
};

std::string utf8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

std::string hex_of(const std::array<uint8_t, 32>& h, size_t chars) {
    static const char d[] = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < 32 && s.size() < chars; ++i) {
        s += d[h[i] >> 4];
        s += d[h[i] & 15];
    }
    return s.substr(0, chars);
}

std::array<uint8_t, 32> blake3(std::span<const uint8_t> b) {
    pipeline::Hasher h;
    h.update(b.data(), b.size());
    return h.finish();
}

struct ArrayHash {
    size_t operator()(const std::array<uint8_t, 32>& a) const {
        size_t h;
        std::memcpy(&h, a.data(), sizeof h);
        return h;
    }
};

// A map as the reports print it: {"k": n, ...}.
std::string map_debug(const std::map<std::string, size_t>& m) {
    std::string s = "{";
    for (const auto& [k, n] : m) s += (s.size() > 1 ? ", \"" : "\"") + k + "\": " + std::to_string(n);
    return s + "}";
}

// A list of pairs as the reports print it: [(a, b), ...].
std::string pairs_debug(const std::vector<std::pair<uint8_t, uint32_t>>& v) {
    std::string s = "[";
    for (size_t i = 0; i < v.size(); ++i)
        s += (i ? ", (" : "(") + std::to_string(v[i].first) + ", " + std::to_string(v[i].second) + ")";
    return s + "]";
}

std::string stage(HwStage s) { return stage_debug(s); }

// Emission counts of `stage`'s kind: 0 programs, 1 emitted, 2 validated, 3
// pipelines.
size_t& counter(Tally& t, HwStage s, int k) {
    if (s == HwStage::Cs) {
        size_t* c[] = {&t.cs_programs, &t.cs_emitted, &t.cs_validated, &t.cs_pipelines};
        return *c[k];
    }
    if (s == HwStage::Ms) {
        size_t* c[] = {&t.ms_programs, &t.ms_emitted, &t.ms_validated, &t.ms_pipelines};
        return *c[k];
    }
    size_t* c[] = {&t.emit_programs, &t.emitted, &t.validated, &t.pipelines};
    return *c[k];
}

void tally_io(const sh::io::Io& r, Tally& t) {
    using sh::io::InterpKind, sh::io::TargetKind;
    ++t.io_raised;
    for (const auto& [_, i] : r.interps) {
        if (i.kind == InterpKind::Vertex) ++t.vertex_values;
        else ++t.interpolated;
    }
    for (const auto& e : r.exports) {
        const char* kind = "null";
        switch (e.target.kind) {
            case TargetKind::Color: kind = "color"; break;
            case TargetKind::Depth: kind = "depth"; break;
            case TargetKind::Null: kind = "null"; break;
            case TargetKind::Position: kind = "position"; break;
            case TargetKind::Param: kind = "param"; break;
            case TargetKind::Unread: kind = "unread param"; break;
            case TargetKind::Primitive: kind = "primitive"; break;
            case TargetKind::PrimitiveParam: kind = "primitive param"; break;
        }
        ++t.exports[kind];
        t.compressed += e.compressed ? 1 : 0;
    }
}

void tally_resources(const sh::native::NativeProgram& p, const sh::resource::Resources& r, Tally& t) {
    using sh::resource::SourceKind;
    ++t.tracked;
    t.scalar += r.scalar.size();
    t.dynamic += size_t(std::count_if(r.scalar.begin(), r.scalar.end(),
                                      [](const auto& s) { return s.second.dynamic != sh::ir::kNone; }));
    const auto address = [&](const sh::resource::Site& load) -> std::optional<sh::resource::Address> {
        for (const auto& s : r.scalar)
            if (s.first == load) return s.second;
        return std::nullopt;
    };
    std::set<uint8_t> traced;
    for (const auto& d : r.descriptors) {
        for (const sh::resource::Source* leaf : sh::emit::leaves(d.source)) {
            std::optional<sh::resource::Address> a;
            switch (leaf->kind) {
                case SourceKind::Loaded:
                case SourceKind::Fetched:
                    ++t.loaded;
                    a = address(leaf->load);
                    break;
                case SourceKind::Built:
                    ++t.built;
                    t.dynamic += leaf->address.dynamic != sh::ir::kNone ? 1 : 0;
                    a = leaf->address;
                    break;
                case SourceKind::Constant: ++t.constant; break;
                default: throw sh::ir::Panic{"leaves are no phis, selects or per-lane choices"};
            }
            // Heaps hold dynamic resources, which no used entry lists; code
            // tables are no root parameter.
            if (a && a->param != sh::resource::kCode && a->param != sh::resource::kMemory &&
                p.layout[a->param].root != RootType::ResourceHeap && p.layout[a->param].root != RootType::SamplerHeap)
                traced.insert(p.layout[a->param].user_data);
        }
    }
    // Root constants are listed as a CBV, read straight from the SGPRs.
    for (const auto& [_, param, __] : r.params)
        if (p.layout[param].root == RootType::Constants) traced.insert(p.layout[param].user_data);
    std::set<uint8_t> listed;
    for (const auto& u : p.used) listed.insert(u.user_data);
    t.used += p.used.size();
    // Immediate samplers are literals in the code: the distinct sampler
    // values (decoded) are matched against the listed entries, which do not
    // say which value is whose.
    std::vector<sh::emit::StaticSampler> values;
    for (const auto& d : r.descriptors) {
        if (d.role != sh::resource::Role::Sampler) continue;
        for (const sh::resource::Source* leaf : sh::emit::leaves(d.source)) {
            if (leaf->kind != SourceKind::Constant || leaf->constant.size() < 4) continue;
            const std::array<uint32_t, 4> w{leaf->constant[0], leaf->constant[1], leaf->constant[2], leaf->constant[3]};
            const auto s = sh::emit::StaticSampler::from_words(w);
            if (std::find(values.begin(), values.end(), s) == values.end()) values.push_back(s);
        }
    }
    // Engines often declare equal samplers at several registers, so equal
    // values may stand for several entries, but never more values than
    // entries.
    const size_t immediate = size_t(
        std::count_if(p.used.begin(), p.used.end(), [](const auto& u) { return u.root == RootType::ImmediateSampler; }));
    const bool samplers_match = !values.empty() && values.size() <= immediate;
    for (const auto& u : p.used) {
        const bool matched = u.root == RootType::ImmediateSampler ? samplers_match : traced.count(u.user_data) > 0;
        if (!matched) ++t.untraced_used[resource_debug(u.kind) + " via " + root_debug(u.root, u.other)];
    }
    for (const uint8_t x : traced)
        if (!listed.count(x)) ++t.unlisted;
}

void tally_structured(const sh::ir::Program& program, const sh::structure::Structured& s, Tally& t) {
    using sh::structure::AtomKind;
    ++t.structured;
    for (size_t b = 0; b < program.blocks.size() && b < s.guards.size(); ++b) {
        for (const auto& i : program.blocks[b].insts)
            if (i.read(sh::ir::S(sh::ir::kExec)) != sh::ir::kNone) ++t.vector;
        for (const auto g : s.guards[b]) {
            if (g == sh::structure::kNoBool) continue;
            ++t.guarded;
            const auto support = s.bools.support(g);
            if (std::any_of(support.begin(), support.end(), [](const auto& a) { return a.kind == AtomKind::Opaque; }))
                ++t.opaque;
        }
    }
    for (const auto& exit : s.exits) {
        if (exit.kind != sh::ir::ExitKind::Branch) continue;
        const auto support = s.bools.support(exit.when);
        if (std::all_of(support.begin(), support.end(), [](const auto& a) { return a.kind == AtomKind::Uniform; }))
            ++t.uniform_branches;
        else
            ++t.lane_branches;
    }
}

bool write_file(const std::string& path, std::span<const uint8_t> bytes) {
    std::ofstream out(fs::path(std::u8string(path.begin(), path.end())), std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    return bool(out);
}

// Validates an emitted shader if asked to.
template <class L>
void check(sh::emit::HostShader shader, Tally& t, Checks& checks, L&& label) {
    if (t.list && !shader.half_views.empty())
        t.lines.push_back(label() + "  moves halves as unsigned integers through table places " +
                          pairs_debug(shader.half_views) + " (" + std::to_string(shader.half_accesses) + " accesses)");
    if (t.list && !shader.slot_views.empty())
        t.lines.push_back(label() + "  takes as a view's slot alone the table entries (table, entry) " +
                          pairs_debug(shader.slot_views));
    if (t.list && std::find(shader.root_srvs.begin(), shader.root_srvs.end(), sh::emit::SLOT_SHIFTS) != shader.root_srvs.end())
        t.lines.push_back(label() + "  adds raw view shifts (t253)");
    // VICIOUS_EMIT_DUMP with --list: every emitted shader as a file.
    const char* dump = std::getenv("VICIOUS_EMIT_DUMP");
    if (t.list && dump) {
        std::string name = label();
        for (char& c : name)
            if (!std::isalnum(static_cast<unsigned char>(c)) || static_cast<unsigned char>(c) > 127) c = '_';
        write_file(std::string(dump) + "/" + name.substr(name.size() > 100 ? name.size() - 100 : 0) + ".dxil",
                   shader.dxil);
    }
    if (checks.host) {
        auto& [h, stub_ps] = *checks.host;
        sh::emit::host::Pipeline built;
        std::string error;
        bool ok;
        if (shader.stage == HwStage::Vs) ok = h.pipeline(shader, stub_ps, built, error);
        else if (shader.stage == HwStage::Cs) ok = h.compute_pipeline(shader, built, error);
        else if (shader.stage == HwStage::Ms) ok = h.mesh_pipeline(shader, stub_ps, built, error);
        else {
            sh::emit::HostShader vs;
            ok = sh::emit::host::stub_vs(shader, vs, error) && h.pipeline(vs, shader, built, error);
        }
        if (ok) {
            ++counter(t, shader.stage, 3);
            if (t.list) t.lines.push_back(label() + "  pipeline created");
        } else {
            t.fail("pipeline: " + error, label);
        }
    }
    if (!checks.validator) return;
    std::string text;
    if (checks.validator->validate(shader.dxil.data(), shader.dxil.size(), text)) {
        ++counter(t, shader.stage, 2);
        if (t.list) t.lines.push_back(label() + "  validated");
        return;
    }
    std::vector<std::string> lines;
    {
        std::string line;
        for (const char c : text) {
            if (c == '\n') {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                lines.push_back(line);
                line.clear();
            } else {
                line += c;
            }
        }
        if (!line.empty()) lines.push_back(line);
    }
    std::string first = lines.empty() ? "" : lines[0];
    for (const auto& l : lines)
        if (l.find("error") != std::string::npos) {
            first = l;
            break;
        }
    if (dump) {
        const auto f = t.failed.find("validator: " + first);
        const size_t n = f == t.failed.end() ? 0 : f->second.first;
        if (n < 3) {
            std::string stem;
            for (const char c : first)
                if (std::isalnum(static_cast<unsigned char>(c)) && static_cast<unsigned char>(c) < 128 && stem.size() < 40)
                    stem += c;
            const std::string name = std::string(dump) + "/" + stem + "_" + std::to_string(n);
            write_file(name + ".dxil", shader.dxil);
            const std::string body = label() + "\n" + text;
            write_file(name + ".txt", std::span(reinterpret_cast<const uint8_t*>(body.data()), body.size()));
        }
    }
    t.fail("validator: " + first, label);
}

// translate_programs of one program: whether it was emitted.
template <class X>
bool translate_program(const sh::dxbc::Container& container, const std::string& hash,
                       const sh::native::NativeProgram& p, X&& example, Tally& t, Checks& checks) {
    ++t.programs;
    bool emitted = false;
    const auto with_stage = [&] { return example() + " " + stage(p.stage); };
    try {
        sh::ir::Program program = sh::emit::front::build(p);
        // Listed structure walks as host ray queries, as the layer translates them.
        if (auto s = sh::emit::sites::substituted(container, p, program)) program = std::move(*s);
        ++t.translated;
        for (const auto& b : program.blocks) t.instructions += b.insts.size();
        // Per-lane descriptors are traced on the per-lane form; its failure
        // is listed after the resources' and I/O's.
        std::optional<sh::structure::Structured> structured;
        std::optional<sh::ir::Error> structure_error;
        try {
            structured = sh::emit::front::structure(program);
        } catch (const sh::ir::Error& e) {
            structure_error = e;
        }
        std::optional<sh::resource::Resources> res;
        try {
            res = sh::emit::front::track(program, p, structured ? &*structured : nullptr);
            tally_resources(p, *res, t);
        } catch (const sh::ir::Error& e) {
            if (e.kind == 2)
                t.fail("resources: " + std::string(e.text), [&] { return with_stage() + " at " + hex(e.offset); });
            else
                t.fail(sh::emit::error_text(e), with_stage);
        }
        const bool graphics = p.stage == HwStage::Vs || p.stage == HwStage::Ps;
        const bool compute = p.stage == HwStage::Cs;
        std::optional<sh::io::Io> raised;
        if (graphics || compute || p.stage == HwStage::Ms) {
            t.io_programs += graphics ? 1 : 0;
            try {
                raised = sh::emit::front::raise(program, p);
                if (graphics) tally_io(*raised, t);
            } catch (const sh::ir::Error& e) {
                if (e.kind == 2)
                    t.fail("I/O: " + std::string(e.text), [&] { return with_stage() + " at " + hex(e.offset); });
                else
                    t.fail(sh::emit::error_text(e), with_stage);
            }
        }
        if (structured) {
            tally_structured(program, *structured, t);
        } else {
            const auto& e = *structure_error;
            const std::string reason = e.kind == 2 || e.kind == 1 ? "structure: " + std::string(e.text)
                                                                  : sh::emit::error_text(e);
            t.fail(reason, with_stage);
        }
        if (res && raised && structured) {
            const auto& label = with_stage;
            ++counter(t, p.stage, 0);
            try {
                sh::emit::HostShader shader = sh::emit::emit(container, p, program, *structured, *raised, *res);
                ++counter(t, p.stage, 1);
                emitted = true;
                // Kills whose killed lanes go on with their quad.
                const auto [by_quad, on] = sh::emit::live_quads_lowered();
                if (by_quad + on > 0) {
                    ++t.live_quads;
                    t.live_quad_kills[0] += by_quad;
                    t.live_quad_kills[1] += on;
                    if (t.list)
                        t.lines.push_back(label() + "  killed lanes go on with their quad: " + std::to_string(by_quad) +
                                          " kills a quad without a live lane leaves at, " + std::to_string(on) +
                                          " every lane goes on past");
                }
                const auto [made, left] = shader.lds_meetings;
                if (made + left > 0) {
                    ++t.lds_split;
                    t.lds_meetings[0] += made;
                    t.lds_meetings[1] += left;
                    if (t.list)
                        t.lines.push_back(label() + "  LDS meetings: " + std::to_string(made) + " made, " +
                                          std::to_string(left) + " left out");
                }
                // As the layer does, our own code in place of the
                // translation's; the checks below are then of it.
                if (const char* name = sh::replace::stage_name(shader.stage)) {
                    // (a replacement with an interface of its own in that one)
                    std::optional<sh::emit::HostShader> own;
                    if (sh::replace::own_interface(hash, name)) own = sh::replace::without_translation(hash, name, p);
                    if (const auto file = sh::replace::apply(hash, name, own ? *own : shader)) {
                        if (own) shader = std::move(*own);
                        ++t.replaced;
                        if (t.list) t.lines.push_back(label() + "  replaced by " + utf8(*file));
                    }
                }
                check(std::move(shader), t, checks, label);
            } catch (const sh::ir::Error& e) {
                if (e.kind == 2)
                    t.fail("emit: " + std::string(e.text), [&] { return label() + " at " + hex(e.offset); });
                else
                    t.fail("emit: " + sh::emit::error_text(e), label);
            }
        }
    } catch (const sh::ir::Error& e) {
        const std::string reason = e.kind == 2 ? "unsupported: " + std::string(e.text) : sh::emit::error_text(e);
        t.fail(reason, with_stage);
    }
    if (!emitted) {
        if (const char* name = sh::replace::stage_name(p.stage)) {
            // As the layer does: a replacement with an interface of its own
            // made from the layout.
            std::optional<std::pair<sh::emit::HostShader, fs::path>> replaced;
            if (auto shader = sh::replace::without_translation(hash, name, p))
                if (auto file = sh::replace::apply(hash, name, *shader)) replaced.emplace(std::move(*shader), *file);
            if (replaced) {
                ++t.replaced;
                if (t.list) t.lines.push_back(with_stage() + "  replaced without a translation by " + utf8(replaced->second));
                check(std::move(replaced->first), t, checks, with_stage);
            } else {
                sh::replace::untranslated(hash, name);
            }
        }
    }
    return emitted;
}

template <class X>
void translate_programs(const sh::dxbc::Container& container, const std::string& hash,
                        const std::vector<sh::native::NativeProgram>& programs, X&& example, Tally& t, Checks& checks) {
    for (const auto& p : programs) {
        // A pixel program whose killed lanes go on with their quad and does
        // not translate so: once more with them leaving at the kill, as
        // emit::translate does.
        Tally first;
        first.list = t.list;
        const bool emitted = translate_program(container, hash, p, example, first, checks);
        const auto quads = [&] {
            try {
                return !sh::structure::live_quad_sources(sh::emit::front::build(p)).empty();
            } catch (const sh::ir::Error&) {
                return false;
            }
        };
        if (emitted || !quads()) {
            t.merge(std::move(first));
            continue;
        }
        Tally again;
        again.list = t.list;
        if (sh::emit::front::without_live_quads(
                [&] { return translate_program(container, hash, p, example, again, checks); })) {
            ++again.live_quads_before;
            if (again.list) {
                // (the reason, and where: the example's offset)
                std::string why;
                if (!first.failed.empty()) {
                    const auto& [reason, f] = *first.failed.begin();
                    const size_t at = f.second.rfind(" at 0x");
                    why = reason + (at == std::string::npos ? "" : f.second.substr(at));
                }
                again.lines.push_back(example() + " " + stage(p.stage) +
                                      "  killed lanes leave at the kill, as before (going on with their quad: " + why +
                                      ")");
            }
        }
        t.merge(std::move(again));
    }
}

void translate(const Source& source, const fs::path& path,
               std::mutex& seen_mutex, std::unordered_set<std::array<uint8_t, 32>, ArrayHash>& seen, Tally& t,
               Checks& checks) {
    const std::string where = utf8(path) + source.label();
    const auto bytes = source.bytes();
    if (!bytes) return t.fail("corrupt record", [&] { return where; });
    // The hash a run's log names the shader by.
    const std::string hash = hex_of(blake3(*bytes), 16);
    ++t.containers;
    std::optional<sh::dxbc::Container> container;
    try {
        container = sh::dxbc::Container::parse(*bytes);
    } catch (const sh::ir::Error&) {
    }
    const sh::dxbc::Part* part = container ? container->part(sh::dxbc::DXIL) : nullptr;
    if (!part) return t.fail("no DXIL part (SM5 or older)", [&] { return where + " #" + hash; });
    // ~: the hash of the code alone; containers that differ only around it
    // are translated once, the others listed as duplicates of it.
    const auto code = blake3(part->data);
    const std::string example_text = where + " #" + hash + " ~" + hex_of(code, 8);
    const auto example = [&] { return example_text; };
    {
        std::lock_guard lock(seen_mutex);
        if (!seen.insert(code).second) {
            ++t.duplicates;
            if (t.list) t.lines.push_back(example_text + "  duplicate");
            return;
        }
    }
    std::vector<sh::native::NativeProgram> programs;
    try {
        programs = sh::native::native_programs(part->data);
    } catch (const sh::ir::Error& e) {
        return t.fail(sh::emit::error_text(e), example);
    }
    translate_programs(*container, hash, programs, example, t, checks);
}

}  // namespace

int translate_tool(std::vector<fs::path> paths, bool validate, bool pipelines, bool list, std::optional<size_t> jobs) {
    std::string error;
    if (!default_paths(paths, error)) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return 1;
    }
    // As the layer does, with our replacements.
    if (const auto e = sh::replace::open()) {
        std::fprintf(stderr, "Error: %s\n", e->c_str());
        return 1;
    }
    // VICIOUS_HOST_MAX_WAVE=32: translate as for a host whose waves have at
    // most 32 lanes (as the runtime does on such a card).
    if (const char* v = std::getenv("VICIOUS_HOST_MAX_WAVE")) {
        char* end = nullptr;
        const unsigned long n = std::strtoul(v, &end, 10);
        if (end && *end == 0 && end != v && n <= UINT32_MAX) sh::emit::set_host_max_wave(uint32_t(n));
    }
    const auto dll = validate ? sh::emit::Validator::default_path() : std::nullopt;
    if (validate) {
        if (!sh::emit::Validator::load(dll ? &*dll : nullptr, error)) {
            std::fprintf(stderr, "Error: %s\n", error.c_str());
            return 1;
        }
        std::printf("validator    %s\n", dll ? utf8(*dll).c_str() : "dxil.dll");
    }
    if (pipelines) {
        sh::emit::host::Host h;
        if (!sh::emit::host::Host::make(h, error)) {
            std::fprintf(stderr, "Error: %s\n", error.c_str());
            return 1;
        }
    }
    const size_t threads = jobs ? *jobs : (std::max<size_t>)(1, std::thread::hardware_concurrency() ? std::thread::hardware_concurrency() : 4);
    std::mutex seen_mutex, total_mutex;
    std::unordered_set<std::array<uint8_t, 32>, ArrayHash> seen;
    Tally total;
    for (const auto& root : paths) {
        each_file(root, [&](const fs::path& file) {
            std::error_code ec;
            if (fs::file_size(file, ec) > MAX_FILE || ec) return;
            const auto data = read_file(file);
            if (!data) return;
            const auto list_of_jobs = sources(*data);
            std::atomic<size_t> next{0};
            std::vector<std::thread> workers;
            for (size_t n = 0; n < (std::min)(threads, list_of_jobs.size()); ++n) {
                workers.emplace_back([&] {
                    Tally t;
                    t.list = list;
                    Checks checks;
                    if (validate) {
                        std::string e;
                        checks.validator = sh::emit::Validator::load(dll ? &*dll : nullptr, e);
                    }
                    if (pipelines) {
                        sh::emit::host::Host h;
                        std::string e;
                        if (sh::emit::host::Host::make(h, e)) checks.host.emplace(std::move(h), sh::emit::host::stub_ps());
                    }
                    for (size_t i; (i = next.fetch_add(1)) < list_of_jobs.size();)
                        translate(list_of_jobs[i], file, seen_mutex, seen, t, checks);
                    std::lock_guard lock(total_mutex);
                    total.merge(std::move(t));
                });
            }
            for (auto& w : workers) w.join();
        });
    }
    const Tally& t = total;
    std::printf("containers   %zu (%zu duplicates skipped)\n", t.containers, t.duplicates);
    std::printf("programs     %zu translated of %zu (%zu IR instructions)\n", t.translated, t.programs, t.instructions);
    std::printf("structured   %zu of %zu (%zu vector instructions, %zu guarded, %zu on opaque masks; branches %zu per "
                "lane, %zu uniform)\n",
                t.structured, t.translated, t.vector, t.guarded, t.opaque, t.lane_branches, t.uniform_branches);
    std::printf("resources    %zu of %zu tracked (descriptors %zu loaded, %zu built, %zu constant; %zu scalar accesses; "
                "%zu with a computed term)\n",
                t.tracked, t.translated, t.loaded, t.built, t.constant, t.scalar, t.dynamic);
    size_t untraced = 0;
    for (const auto& [_, n] : t.untraced_used) untraced += n;
    std::printf("  used-resource entries %zu: %zu not traced %s; %zu traced parameters not listed\n", t.used, untraced,
                map_debug(t.untraced_used).c_str(), t.unlisted);
    std::printf("I/O          %zu of %zu vertex and pixel programs raised (%zu interpolations, %zu vertex values; "
                "exports %s, %zu still f16 pairs)\n",
                t.io_raised, t.io_programs, t.interpolated, t.vertex_values, map_debug(t.exports).c_str(), t.compressed);
    std::printf("DXIL         %zu emitted of %zu vertex and pixel programs; %zu validated, %zu pipelines\n", t.emitted,
                t.emit_programs, t.validated, t.pipelines);
    std::printf("             %zu emitted of %zu compute programs; %zu validated, %zu pipelines\n", t.cs_emitted,
                t.cs_programs, t.cs_validated, t.cs_pipelines);
    std::printf("             %zu emitted of %zu mesh programs; %zu validated, %zu pipelines\n", t.ms_emitted,
                t.ms_programs, t.ms_validated, t.ms_pipelines);
    std::printf("live quads   %zu pixel programs whose killed lanes go on with their quad (%zu kills a quad without a "
                "live lane leaves at, %zu every lane goes on past; listed with --list); %zu translated with them "
                "leaving at the kill, as before\n",
                t.live_quads, t.live_quad_kills[0], t.live_quad_kills[1], t.live_quads_before);
    std::printf("LDS meetings %zu compute programs whose console waves are two host waves meeting around their LDS "
                "accesses: %zu meetings made, %zu left out where no LDS write lies since they met (listed with --list)\n",
                t.lds_split, t.lds_meetings[0], t.lds_meetings[1]);
    const auto counts = sh::replace::counts();
    std::printf("replaced     %zu programs by our own code; %llu replacements refused, %llu for programs that do not "
                "translate\n",
                t.replaced, (unsigned long long)counts[1], (unsigned long long)counts[2]);
    const auto plain = sh::emit::plain_mul_counts();
    std::printf("plain mul    %llu legacy multiplies: %llu made plain, %llu left with one zero test\n",
                (unsigned long long)plain[0], (unsigned long long)plain[1], (unsigned long long)plain[2]);
    const auto forms = sh::emit::pc_form_counts();
    std::printf("pc forms     %llu divides made one operation, %llu masks dropped and %llu made one, %llu bounds dropped, "
                "%llu addresses shortened, %llu halves passed on, %llu marks of parted lanes taken back\n",
                (unsigned long long)forms[0], (unsigned long long)forms[1], (unsigned long long)forms[2],
                (unsigned long long)forms[3], (unsigned long long)forms[4], (unsigned long long)forms[5],
                (unsigned long long)forms[6]);
    std::vector<std::string> lines = t.lines;
    std::sort(lines.begin(), lines.end());
    for (const auto& l : lines) std::printf("%s\n", l.c_str());
    std::vector<std::pair<std::string, std::pair<size_t, std::string>>> failed(t.failed.begin(), t.failed.end());
    std::stable_sort(failed.begin(), failed.end(), [](const auto& a, const auto& b) { return a.second.first > b.second.first; });
    for (const auto& [reason, f] : failed) std::printf("  %7zu  %s  (e.g. %s)\n", f.first, reason.c_str(), f.second.c_str());
    return 0;
}

}  // namespace vicious::tools
