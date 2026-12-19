// Where PE32+ header fields sit in a raw image, for code that patches one.
// Header values are untrusted: every sum is checked.
#include "bridge/pe.h"

#include <cstring>

namespace {

constexpr size_t kDosLfanew = 0x3C;
constexpr size_t kSignatureSize = 4;
constexpr size_t kFileHeaderSize = 20;
constexpr size_t kNumberOfRvaAndSizes = 108;
constexpr size_t kDataDirectory = 112;
constexpr size_t kDataDirectorySize = 8;

bool add(size_t a, size_t b, size_t* out) {
    if (a > SIZE_MAX - b) return false;
    *out = a + b;
    return true;
}

}  // namespace

extern "C" int vicious_pe_read_u32(const uint8_t* data, size_t len, size_t at, uint32_t* out) {
    if (at > len || len - at < 4) return 0;
    std::memcpy(out, data + at, 4);
    return 1;
}

extern "C" int vicious_pe_optional_header_offset(const uint8_t* data, size_t len, size_t* out) {
    uint32_t lfanew;
    return vicious_pe_read_u32(data, len, kDosLfanew, &lfanew) && add(lfanew, kSignatureSize + kFileHeaderSize, out);
}

extern "C" int vicious_pe_file_header_offset(const uint8_t* data, size_t len, size_t* out) {
    uint32_t lfanew;
    return vicious_pe_read_u32(data, len, kDosLfanew, &lfanew) && add(lfanew, kSignatureSize, out);
}

extern "C" int vicious_pe_data_directory_offset(const uint8_t* data, size_t len, size_t index, size_t* out) {
    size_t opt, count_at, first;
    uint32_t count;
    if (!vicious_pe_optional_header_offset(data, len, &opt) || !add(opt, kNumberOfRvaAndSizes, &count_at) ||
        !vicious_pe_read_u32(data, len, count_at, &count) || index >= count || !add(opt, kDataDirectory, &first) ||
        index > SIZE_MAX / kDataDirectorySize) {
        return 0;
    }
    return add(first, index * kDataDirectorySize, out);
}
