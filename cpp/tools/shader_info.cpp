// `vicious shader-info`: survey shader containers: bitcode, console additions
// and native code.
#include <cstdio>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "shader/dxbc/dxbc.h"
#include "shader/emit/by_hash.h"
#include "shader/emit/emit.h"
#include "shader/gfx10/isa.h"
#include "shader/native/native.h"
#include "tools/print.h"
#include "tools/sources.h"

namespace vicious::tools {

namespace {

namespace fs = std::filesystem;
using namespace vicious::shader;

struct Totals {
    size_t containers = 0, with_dxil_part = 0, with_bitcode = 0, standard_layout = 0, xdat = 0, xbop = 0;
    std::map<std::string, size_t> kinds;
    size_t with_native = 0;
    std::map<native::HwStage, size_t> native_stages;
    std::map<std::string, size_t> native_errors;
    size_t decoded = 0, instructions = 0;
    std::map<std::string, size_t> unnamed;
    std::map<std::string, size_t> decode_errors;
    size_t files_with_shaders = 0;
};

std::string format_instruction(const gfx10::Instruction& i, bool wave64) {
    std::string words;
    for (size_t k = 0; k < i.words.size(); ++k) {
        char w[12];
        std::snprintf(w, sizeof w, "%s%08X", k ? " " : "", i.words[k]);
        words += w;
    }
    const std::string text = gfx10::opcode_name(i.encoding, i.opcode).empty()
                                 ? "<" + std::string(encoding_name(i.encoding)) + " " + hex(i.opcode) + ">"
                                 : gfx10::text(gfx10::view_of(i), wave64);
    char head[16];
    std::snprintf(head, sizeof head, "    %06zx: ", i.offset);
    if (words.size() < 44) words.resize(44, ' ');
    return head + words + " " + text;
}

}  // namespace

int shader_info(std::vector<fs::path> paths, bool verbose, bool disasm) {
    std::string error;
    if (!default_paths(paths, error)) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return 1;
    }
    Totals t;
    for (const auto& root : paths) {
        each_file(root, [&](const fs::path& path) {
            std::error_code ec;
            if (fs::file_size(path, ec) > MAX_FILE && !ec) {
                std::fprintf(stderr, "skipping large file %s\n", path.string().c_str());
                return;
            }
            const auto data = read_file(path);
            if (!data) return;
            size_t found_here = 0;
            for (const Source& source : sources(*data)) {
                const auto bytes = source.bytes();
                if (!bytes) {
                    std::fprintf(stderr, "corrupt record %s%s\n", path.string().c_str(), source.label().c_str());
                    continue;
                }
                std::optional<dxbc::Container> container;
                try {
                    container = dxbc::Container::parse(*bytes);
                } catch (const ir::Error&) {
                    continue;
                }
                ++found_here;
                ++t.containers;
                const dxbc::Part* dxil = container->part(dxbc::DXIL);
                t.with_dxil_part += dxil ? 1 : 0;
                std::optional<dxbc::DxilProgram> program;
                if (dxil) {
                    try {
                        program = dxbc::DxilProgram::parse(dxil->data);
                    } catch (const ir::Error&) {
                    }
                }
                std::vector<std::string> listing;
                // Independent of the bitcode: titles may strip it.
                std::string native_text;
                if (dxil) {
                    std::vector<native::NativeProgram> programs;
                    std::optional<ir::Error> failed;
                    try {
                        programs = native::native_programs(dxil->data);
                    } catch (const ir::Error& e) {
                        failed = e;
                    }
                    if (failed) {
                        const std::string e = emit::error_text(*failed);
                        ++t.native_errors[e];
                        native_text = ", native: " + e;
                    } else if (!programs.empty()) {
                        ++t.with_native;
                        std::string list;
                        for (const auto& n : programs) {
                            ++t.native_stages[n.stage];
                            if (!list.empty()) list += " ";
                            list += std::string(stage_debug(n.stage)) + " " + std::to_string(n.code.size()) + " B";
                            std::vector<gfx10::Instruction> insts;
                            gfx10::Refusal refusal;
                            if (gfx10::decode(n.code.data(), n.code.size(), insts, refusal)) {
                                ++t.decoded;
                                t.instructions += insts.size();
                                for (const auto& i : insts)
                                    if (gfx10::opcode_name(i.encoding, i.opcode).empty())
                                        ++t.unnamed[std::string(encoding_name(i.encoding)) + " " + hex(i.opcode)];
                                if (disasm) {
                                    // What a rule that replaces code is keyed by.
                                    char key[64];
                                    std::snprintf(key, sizeof key, "%#018llx",
                                                  (unsigned long long)emit::by_hash::code_key(n.code));
                                    listing.push_back("    code " + std::to_string(n.code.size()) + " B, FNV-1a " +
                                                      key);
                                    for (const auto& p : n.layout) listing.push_back("    " + debug(p));
                                    for (const auto& u : n.used) listing.push_back("    " + debug(u));
                                    for (const auto& i : insts) listing.push_back(format_instruction(i, n.wave64));
                                }
                            } else {
                                ++t.decode_errors[refusal.reason];
                                list += " (" + emit::error_text(ir::isa(refusal.offset, refusal.reason)) + ")";
                            }
                        }
                        native_text = ", native " + list;
                    }
                }
                std::string line;
                if (program) {
                    ++t.with_bitcode;
                    const auto x = program->xbox_extras();
                    t.standard_layout += program->is_standard_layout() ? 1 : 0;
                    t.xdat += x.xdat ? 1 : 0;
                    t.xbop += x.xbop ? 1 : 0;
                    const std::string kind = kind_debug(*program);
                    ++t.kinds[kind];
                    line = kind + " sm" + std::to_string(program->shader_model.first) + "." +
                           std::to_string(program->shader_model.second) + " bitcode " +
                           std::to_string(program->bitcode.size()) + " B, xdat " + (x.xdat ? "true" : "false") +
                           ", xbop " + (x.xbop ? "true" : "false");
                } else {
                    line = "no parsable DXIL program";
                }
                line += native_text;
                if (verbose) {
                    std::printf("%s%s: %s\n", path.string().c_str(), source.label().c_str(), line.c_str());
                    for (const auto& l : listing) std::printf("%s\n", l.c_str());
                }
            }
            t.files_with_shaders += found_here > 0 ? 1 : 0;
        });
    }
    std::printf("containers found       %zu (in %zu files)\n", t.containers, t.files_with_shaders);
    std::printf("  with DXIL part       %zu\n", t.with_dxil_part);
    std::printf("  with LLVM bitcode    %zu\n", t.with_bitcode);
    std::printf("  PC-standard layout   %zu\n", t.standard_layout);
    std::printf("  XDAT prefix          %zu\n", t.xdat);
    std::printf("  xbop trailer         %zu\n", t.xbop);
    for (const auto& [k, n] : t.kinds) std::printf("  %-20s %zu\n", k.c_str(), n);
    std::printf("  with native code     %zu\n", t.with_native);
    for (const auto& [stage, n] : t.native_stages) std::printf("    %-18s %zu\n", stage_debug(stage), n);
    for (const auto& [e, n] : t.native_errors) std::printf("  native unreadable    %zu: %s\n", n, e.c_str());
    if (t.with_native > 0) {
        std::printf("  decoded programs     %zu (%zu instructions)\n", t.decoded, t.instructions);
        for (const auto& [e, n] : t.decode_errors) std::printf("  decode failed        %zu: %s\n", n, e.c_str());
        std::vector<std::pair<std::string, size_t>> unnamed(t.unnamed.begin(), t.unnamed.end());
        std::stable_sort(unnamed.begin(), unnamed.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        for (size_t k = 0; k < unnamed.size() && k < 10; ++k)
            std::printf("  opcode not in table  %s x%zu\n", unnamed[k].first.c_str(), unnamed[k].second);
    }
    if (t.containers == 0) std::printf("(none found: shaders may sit in compressed or encrypted archives)\n");
    return 0;
}

}  // namespace vicious::tools
