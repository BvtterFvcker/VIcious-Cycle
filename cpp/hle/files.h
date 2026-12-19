// Virtual drives over host folders (files.cpp).
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "hle/registry.h"

namespace vicious::hle::files {

// Gives the host folder `root` a drive letter (the same one if it has one):
// the highest letter neither the host nor another mount uses.
std::optional<wchar_t> mount(const std::wstring& root);
// Gives `root` a letter the console fixes (G: the package, T: temporary
// files); a host drive of that letter is hidden from the title.
void mount_at(wchar_t letter, const std::wstring& root);
// The host path, NUL-terminated, for `path` (no NUL) on a virtual drive.
std::optional<std::wstring> translate(std::wstring_view path);

const Module& module();

}  // namespace vicious::hle::files
