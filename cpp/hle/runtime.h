// Process-wide state the console services need (runtime.cpp).
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vicious::hle {

std::optional<uintptr_t> main_image();
std::optional<std::wstring> image_path(uintptr_t base);
// The title image whose original file is called `file` (any case).
std::optional<uintptr_t> image_named(std::string_view file);
// The program's title DLL loader: 1 mapped (`base`), 0 not the title's,
// -1 mapping failed (`error`).
int32_t load_title_dll(std::string_view file, uintptr_t& base, std::string& error);
// What load_title_dll asks: 1 and the base when it mapped `file`, 0 when
// `file` is not the title's, -1 and the error when mapping failed. The first
// one set stays.
using TitleDllLoader = std::function<int32_t(std::string_view file, uintptr_t& base, std::string& error)>;
void set_title_dll_loader(TitleDllLoader loader);

// What the title's manifest says about it, and where its persistent local
// storage lives (saves and the settings file sit beside it).
struct Title {
    uint32_t id = 0;
    std::string store_id;
    std::wstring storage;
    uint64_t storage_bytes = 0;
};
Title title();
Title from_manifest(std::string_view text);
// `t`, or where it has no id (no manifest beside the program, or one without
// it) that of the build this program is made for, known by its file's name:
// the saves and the settings then stay in their folder.
Title or_known(Title t, std::wstring_view exe_file);
std::vector<std::pair<std::string, std::string>> elements(std::string_view text);

}  // namespace vicious::hle
