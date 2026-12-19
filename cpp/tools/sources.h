// Shader containers in files: as they are, or packed in SGD5 records (the
// offline tools `vicious shader-info` and `vicious translate`).
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vicious::tools {

// Files above this size are skipped (read whole into memory for now).
inline constexpr uint64_t MAX_FILE = 2ull << 30;

// A shader container in a file: as is, or packed in an SGD5 record.
struct Source {
    bool packed = false;
    size_t offset = 0;              // in the file (a packed record: its marker)
    std::span<const uint8_t> data;  // as is: the container; packed: the packed bytes
    std::optional<std::string> name;  // a packed record's name
    size_t unpacked_size = 0;

    // The container bytes; none if a packed record is corrupt.
    std::optional<std::vector<uint8_t>> bytes() const;
    std::string label() const;
};

// The packed records of SGD5 data, and every container stored as is (the
// executable keeps some records uncompressed), found by its magic.
std::vector<Source> sources(std::span<const uint8_t> data);

// The paths given, or the game folder (VICIOUS_GAME_DIR) when none is. False
// with `error` when neither.
bool default_paths(std::vector<std::filesystem::path>& paths, std::string& error);

// Every regular file under `root` (or `root` itself), in walk order; errors
// are skipped.
void each_file(const std::filesystem::path& root, const std::function<void(const std::filesystem::path&)>& f);

// A file's bytes; none if unreadable.
std::optional<std::vector<uint8_t>> read_file(const std::filesystem::path& path);

// `n` as 0x-prefixed lowercase hex.
std::string hex(uint64_t n);

}  // namespace vicious::tools
