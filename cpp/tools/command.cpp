// The command lines of the offline shader tools (tools.h), with the words
// and errors the parts' command line had for them.
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>

#include "shader/emit/shader.h"
#include "tools/tools.h"

namespace vicious::tools {

namespace {

// The end of the title's view slots on a host whose view heap has `size`
// slots: the heap less the null slot, the host's own single slots and its
// staged slots (the game's descriptor heap layout).
uint32_t title_end(uint32_t size) {
    constexpr uint32_t singles = 1u << 17, staged = 1u << 18;
    const uint32_t used = 2 + singles + staged;
    return size > used ? size - used : 0;
}

std::optional<uint64_t> parse_number(const wchar_t* s) {
    if (!s || !*s) return std::nullopt;
    uint64_t n = 0;
    for (const wchar_t* p = s; *p; ++p) {
        if (*p < L'0' || *p > L'9') return std::nullopt;
        n = n * 10 + uint64_t(*p - L'0');
        if (n > UINT32_MAX * 4096ull) return std::nullopt;
    }
    return n;
}

int usage(const char* command, const std::wstring& arg) {
    std::fprintf(stderr, "error: unexpected argument '%ls' found\n\nUsage: vicious %s [PATHS]... [OPTIONS]\n",
                 arg.c_str(), command);
    return 2;
}

}  // namespace

std::optional<int> run_tool(int argc, wchar_t** argv) {
    if (argc < 2) return std::nullopt;
    const std::wstring command = argv[1];
    if (command == L"shader-info") {
        std::vector<std::filesystem::path> paths;
        bool verbose = false, disasm = false, options = true;
        for (int i = 2; i < argc; ++i) {
            const std::wstring a = argv[i];
            if (options && a == L"--") options = false;
            else if (options && a == L"--verbose") verbose = true;
            else if (options && a == L"--disasm") disasm = true;
            else if (options && a.size() > 1 && a[0] == L'-') return usage("shader-info", a);
            else paths.emplace_back(a);
        }
        return shader_info(std::move(paths), verbose || disasm, disasm);
    }
    if (command == L"translate") {
        std::vector<std::filesystem::path> paths;
        bool validate = false, pipelines = false, list = false, options = true;
        std::optional<size_t> jobs;
        for (int i = 2; i < argc; ++i) {
            const std::wstring a = argv[i];
            if (options && a == L"--") options = false;
            else if (options && a == L"--validate") validate = true;
            else if (options && a == L"--pipelines") pipelines = true;
            else if (options && a == L"--list") list = true;
            else if (options && (a == L"--jobs" || a.rfind(L"--jobs=", 0) == 0)) {
                const wchar_t* v = a == L"--jobs" ? (i + 1 < argc ? argv[++i] : nullptr) : argv[i] + 7;
                const auto n = parse_number(v);
                if (!n) {
                    std::fprintf(stderr, "error: invalid value for '--jobs <JOBS>'\n");
                    return 2;
                }
                jobs = size_t(*n);
            } else if (options && a.size() > 1 && a[0] == L'-') {
                return usage("translate", a);
            } else {
                paths.emplace_back(a);
            }
        }
        // VICIOUS_VIEW_LIMIT=<null slot>: translate as on a host whose view
        // heap is capped there, with the end of the title's slots that
        // follows from it.
        if (const auto n = parse_number(_wgetenv(L"VICIOUS_VIEW_LIMIT")); n && *n <= UINT32_MAX) {
            const uint32_t null_slot = uint32_t(*n);
            shader::emit::set_view_heap_limit(null_slot);
            shader::emit::set_view_title_limit(title_end(null_slot == UINT32_MAX ? null_slot : null_slot + 1));
        }
        return translate_tool(std::move(paths), validate, pipelines, list, jobs);
    }
    return std::nullopt;
}

}  // namespace vicious::tools
