// The copy of a title's image the Windows loader maps but does not run:
// pure byte changes on the original (cpp\bridge\loader.h).
//
// * IMAGE_FILE_DLL set, entry point cleared: mapped like a DLL, nothing called;
// * the import directory aimed at its empty terminator, the bound-import
//   directory cleared: the slots are bound by us from the original's list;
// * the TLS callback pointer cleared: the system still gives the image
//   static TLS, but its callbacks run only when we call them; that field's
//   base relocation made a no-op so the 0 survives a rebase;
// * FORCE_INTEGRITY cleared, checksum zeroed: the copy is unsigned.
#include "bridge/loader.h"

#include <cstring>
#include <utility>
#include <vector>

#include "bridge/pe.h"
#include "pipeline/hash.h"

namespace {

// Header field offsets (vicious-pe's layout).
constexpr size_t kFileHeaderCharacteristics = 18;
constexpr size_t kOptAddressOfEntryPoint = 16;
constexpr size_t kOptChecksum = 64;
constexpr size_t kOptDllCharacteristics = 70;
constexpr size_t kDataDirectorySize = 8;
constexpr size_t kTls64AddressOfCallbacks = 24;
constexpr size_t kDirImport = 1;
constexpr size_t kDirBaseReloc = 5;
constexpr size_t kDirBoundImport = 11;
constexpr uint16_t kFileDll = 0x2000;
constexpr uint16_t kForceIntegrity = 0x0080;
// IMAGE_IMPORT_DESCRIPTOR in the file.
constexpr uint32_t kImportDescriptorSize = 20;

struct Writer {
    uint8_t* bytes;
    size_t len;
    // A field that lies outside the file fails the whole copy.
    bool put(size_t at, const void* v, size_t n) {
        if (at > len || n > len - at) return false;
        std::memcpy(bytes + at, v, n);
        return true;
    }
    bool u16(size_t at, uint16_t v) { return put(at, &v, 2); }
    bool u32(size_t at, uint32_t v) { return put(at, &v, 4); }
    bool u64(size_t at, uint64_t v) { return put(at, &v, 8); }
};

bool read_u32(const uint8_t* b, size_t len, size_t at, uint32_t& out) {
    return vicious_pe_read_u32(b, len, at, &out) != 0;
}

bool rva_to_file_offset(const vicious_loader_image_t& image, uint32_t rva, uint32_t& out) {
    return vicious_pe_rva_to_file_offset(image.sections, image.section_count, image.section_stride, rva, &out) != 0;
}

// Every IMAGE_REL_BASED_DIR64 base relocation: (file offset of its entry,
// RVA it patches). Empty when the image has no readable relocation table.
std::vector<std::pair<size_t, uint32_t>> dir64_relocations(const uint8_t* b, size_t len,
                                                           const vicious_loader_image_t& image) {
    constexpr uint16_t kDir64 = 10;
    std::vector<std::pair<size_t, uint32_t>> out;
    size_t d;
    if (!vicious_pe_data_directory_offset(b, len, kDirBaseReloc, &d)) return out;
    uint32_t rva, size;
    if (!read_u32(b, len, d, rva) || !read_u32(b, len, d + 4, size)) return out;
    uint32_t start;
    if (size == 0 || !rva_to_file_offset(image, rva, start)) return out;
    size_t at = start;
    const size_t end = size_t(start) + size;
    while (at + 8 <= end) {
        uint32_t page, block;
        if (!read_u32(b, len, at, page) || !read_u32(b, len, at + 4, block)) break;
        if (block < 8 || at + block > end) break;
        for (size_t entry = at + 8; entry < at + block; entry += 2) {
            if (entry + 2 > len) break;
            const uint16_t e = uint16_t(b[entry] | b[entry + 1] << 8);
            if (e >> 12 == kDir64) out.push_back({entry, page + uint32_t(e & 0xFFF)});
        }
        at += block;
    }
    return out;
}

}  // namespace

extern "C" int vicious_loader_prepare(const uint8_t* original, size_t len, const vicious_loader_image_t* image,
                                      uint8_t* out, uint8_t hash[32]) {
    std::memcpy(out, original, len);
    Writer w{out, len};

    size_t fh, opt;
    if (!vicious_pe_file_header_offset(out, len, &fh)) return VICIOUS_LOADER_NO_FILE_HEADER;
    if (!vicious_pe_optional_header_offset(out, len, &opt)) return VICIOUS_LOADER_NO_OPTIONAL_HEADER;

    if (!w.u16(fh + kFileHeaderCharacteristics, uint16_t(image->characteristics | kFileDll)) ||
        !w.u32(opt + kOptAddressOfEntryPoint, 0) || !w.u32(opt + kOptChecksum, 0) ||
        !w.u16(opt + kOptDllCharacteristics, uint16_t(image->dll_characteristics & ~kForceIntegrity)))
        return VICIOUS_LOADER_FIELD_OUTSIDE;

    // Windows 10 gives the prepared DLL static TLS when its empty import
    // table is there. The parser walked one descriptor per module up to the
    // null terminator, whatever the recorded size.
    size_t at;
    if (vicious_pe_data_directory_offset(out, len, kDirImport, &at)) {
        uint32_t rva;
        if (!read_u32(out, len, at, rva)) return VICIOUS_LOADER_NO_IMPORT_RVA;
        if (rva != 0) {
            const uint64_t terminator = uint64_t(rva) + uint64_t(image->import_count) * kImportDescriptorSize;
            if (uint64_t(image->import_count) * kImportDescriptorSize > UINT32_MAX || terminator > UINT32_MAX)
                return VICIOUS_LOADER_IMPORT_OVERFLOW;
            if (!w.u32(at, uint32_t(terminator)) || !w.u32(at + 4, kImportDescriptorSize))
                return VICIOUS_LOADER_FIELD_OUTSIDE;
        }
    }
    if (vicious_pe_data_directory_offset(out, len, kDirBoundImport, &at)) {
        const uint8_t zero[kDataDirectorySize] = {};
        if (!w.put(at, zero, sizeof zero)) return VICIOUS_LOADER_FIELD_OUTSIDE;
    }

    if (image->has_tls && image->tls_callbacks_va != 0) {
        uint32_t dir;
        if (!rva_to_file_offset(*image, image->tls_directory_rva, dir)) return VICIOUS_LOADER_TLS_NOT_FILE_BACKED;
        if (!w.u64(size_t(dir) + kTls64AddressOfCallbacks, 0)) return VICIOUS_LOADER_FIELD_OUTSIDE;
        // The field's base relocation would turn the 0 into the delta
        // whenever the copy is mapped away from its preferred base (Wine
        // always does for DYNAMIC_BASE images), and callbacks would then be
        // read from there. That entry is made a no-op.
        const uint32_t field = image->tls_directory_rva + uint32_t(kTls64AddressOfCallbacks);
        for (const auto& [entry, target] : dir64_relocations(out, len, *image))
            if (target == field && !w.u16(entry, 0)) return VICIOUS_LOADER_FIELD_OUTSIDE;  // IMAGE_REL_BASED_ABSOLUTE
    }

    vicious::pipeline::Hasher h;
    h.update(original, len);
    const auto digest = h.finish();
    std::memcpy(hash, digest.data(), 32);
    return VICIOUS_LOADER_PREPARE_OK;
}
