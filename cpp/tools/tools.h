// The offline shader tools of vicious.exe: `shader-info` and `translate`.
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <vector>

namespace vicious::tools {

// `vicious shader-info [paths] [--verbose] [--disasm]`: what the shaders found
// hold (--disasm implies --verbose).
int shader_info(std::vector<std::filesystem::path> paths, bool verbose, bool disasm);

// `vicious translate [paths] [--validate] [--pipelines] [--list] [--jobs N]`:
// every shader found through the translator, and what it cannot handle yet.
int translate_tool(std::vector<std::filesystem::path> paths, bool validate, bool pipelines, bool list,
                   std::optional<size_t> jobs);

// The command line when it names one of the tools: its exit code; none for
// every other command (the parts run it).
std::optional<int> run_tool(int argc, wchar_t** argv);

}  // namespace vicious::tools
