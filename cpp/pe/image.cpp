// A PE32+ x86-64 image, read in one pass: headers, sections, imports
// (plain and delay-loaded), exports, TLS callbacks, the CodeView record.
// Every check, and the message each failure carries, is the one the
// image reader has always given, so the loader sees the same answers to
// the byte, broken files included.
#include "bridge/pe.h"
#include "pe/read.h"

#include <algorithm>
#include <new>

namespace vicious::pe {
namespace {

constexpr size_t kDosHeader = 64;
constexpr size_t kNt32 = 4 + 20 + 96;   // signature, file header, optional header (no directories)
constexpr size_t kNt64 = 4 + 20 + 112;
constexpr size_t kOptional64 = 112;
constexpr size_t kSectionHeader = 40;
constexpr uint32_t kPeSignature = 0x00004550;
constexpr uint16_t kMagic32 = 0x10b, kMagic64 = 0x20b;
constexpr uint16_t kAmd64 = 0x8664;
constexpr size_t kMaxTlsCallbacks = 1024;

enum Dir { kExport = 0, kImport = 1, kException = 3, kBaseReloc = 5, kDebug = 6, kTls = 9, kLoadConfig = 10, kDelay = 13 };

// What kind of file the first bytes say this is; only a PE32+ goes on.
// The names are the ones an error message gives.
const char* file_kind(const uint8_t* data, size_t len) {
    if (len < 16) malformed("Could not read file magic");
    const uint8_t* m = data;
    if (std::memcmp(m, "!<arch>\n", 8) == 0 || std::memcmp(m, "!<thin>\n", 8) == 0) return "Archive";
    if (m[0] == 'M' && m[1] == 'Z') {
        bool known = false;
        uint16_t magic = 0;
        if (len >= kDosHeader) {
            const uint32_t nt = le32(data + 0x3C);
            if (nt <= len && kNt32 <= len - nt && le32(data + nt) == kPeSignature) {
                magic = le16(data + nt + 24);
                known = true;
            }
        }
        if (known && magic == kMagic32) return "Pe32";
        if (known && magic == kMagic64) return "Pe64";
        malformed("Unknown MS-DOS file");
    }
    const uint8_t a = m[0], b = m[1];
    if ((a == 0xc4 && b == 0x01) || (a == 0x64 && b == 0xaa) || (a == 0x41 && b == 0xa6) ||
        ((a == 0xf0 || a == 0xf1 || a == 0xf2) && b == 0x01) || (a == 0x4c && b == 0x01) || (a == 0x64 && b == 0x86)) {
        return "Coff";
    }
    if (a == 0 && b == 0 && m[2] == 0xff && m[3] == 0xff && m[4] == 0 && m[5] == 0) return "CoffImport";
    if (a == 0 && b == 0 && m[2] == 0xff && m[3] == 0xff && m[4] == 2 && m[5] == 0) {
        // The big-object class id, at 12 in its 32-byte anonymous header.
        static constexpr uint8_t kBigobj[16] = {0xC7, 0xA1, 0xBA, 0xD1, 0xEE, 0xBA, 0xA9, 0x4B,
                                                0xAF, 0x20, 0xFA, 0xF6, 0x6A, 0xA4, 0xDC, 0xB8};
        if (len >= 32 && std::memcmp(data + 12, kBigobj, 16) == 0) return "CoffBig";
        malformed("Unknown anon object file");
    }
    malformed("Unknown file magic");
}

struct Image {
    const uint8_t* data;
    size_t len;
    const uint8_t* fh;   // file header
    const uint8_t* opt;  // optional header
    Bytes dirs;          // data directories, 8 bytes each
    const uint8_t* sections;
    size_t nsections;

    // ---- sections ------------------------------------------------------------
    static uint32_t s_va(const uint8_t* s) { return le32(s + 12); }
    static uint32_t s_vsize(const uint8_t* s) { return le32(s + 8); }
    static uint32_t s_rawsize(const uint8_t* s) { return le32(s + 16); }
    static uint32_t s_rawptr(const uint8_t* s) { return le32(s + 20); }
    const uint8_t* section(size_t i) const { return sections + i * kSectionHeader; }

    // The file bytes from `va` to the end of the section holding it.
    std::optional<Bytes> data_at(uint32_t va) const {
        for (size_t i = 0; i < nsections; ++i) {
            const uint8_t* s = section(i);
            if (va < s_va(s)) continue;
            const uint32_t offset = va - s_va(s);
            const uint32_t size = std::min(s_vsize(s), s_rawsize(s));
            if (offset >= size) continue;
            const uint64_t at = uint64_t(s_rawptr(s)) + offset;
            if (at > UINT32_MAX) continue;
            if (auto b = range(data, len, at, size - offset)) return b;
        }
        return std::nullopt;
    }
    // The whole section holding `va`, and the section's own address.
    std::optional<std::pair<Bytes, uint32_t>> data_containing(uint32_t va) const {
        for (size_t i = 0; i < nsections; ++i) {
            const uint8_t* s = section(i);
            if (va < s_va(s)) continue;
            const uint32_t size = std::min(s_vsize(s), s_rawsize(s));
            if (va - s_va(s) >= size) continue;
            if (auto b = range(data, len, s_rawptr(s), size)) return std::pair{*b, s_va(s)};
        }
        return std::nullopt;
    }

    // ---- data directories ------------------------------------------------------
    // Present when listed with a nonzero address (its size is not looked at).
    std::optional<std::pair<uint32_t, uint32_t>> dir(size_t index) const {
        if (index >= dirs.n / 8) return std::nullopt;
        const uint32_t va = le32(dirs.p + index * 8);
        if (va == 0) return std::nullopt;
        return std::pair{va, le32(dirs.p + index * 8 + 4)};
    }
    bool dir_present(size_t index) const {
        auto d = dir(index);
        return d && d->second != 0;
    }
    Bytes dir_data(std::pair<uint32_t, uint32_t> d) const {
        auto at = data_at(d.first);
        if (!at) malformed("Invalid data dir virtual address");
        if (d.second > at->n) malformed("Invalid data dir size");
        return {at->p, d.second};
    }
};

Image open(const uint8_t* data, size_t len) {
    Image im{data, len, nullptr, nullptr, {}, nullptr, 0};
    if (len < kDosHeader) malformed("Invalid DOS header size or alignment");
    if (le16(data) != 0x5A4D) malformed("Invalid DOS magic");
    const uint64_t nt = le32(data + 0x3C);
    auto headers = range(data, len, nt, kNt64);
    if (!headers) malformed("Invalid PE headers offset or size");
    const uint8_t* h = headers->p;
    if (le32(h) != kPeSignature) malformed("Invalid PE magic");
    if (le16(h + 24) != kMagic64) malformed("Invalid PE optional header magic");
    im.fh = h + 4;
    im.opt = h + 24;
    const uint16_t optional_size = le16(im.fh + 16);
    if (optional_size < kOptional64) malformed("PE optional header size is too small");
    const uint64_t rest_at = nt + kNt64;
    auto rest = range(data, len, rest_at, optional_size - kOptional64);
    if (!rest) malformed("Invalid PE optional header size");
    const uint64_t dir_bytes = uint64_t(le32(im.opt + 108)) * 8;
    if (dir_bytes > rest->n) malformed("Invalid PE number of RVA and sizes");
    im.dirs = {rest->p, size_t(dir_bytes)};
    const size_t nsections = le16(im.fh + 2);
    auto table = range(data, len, rest_at + (optional_size - kOptional64), uint64_t(nsections) * kSectionHeader);
    if (!table) malformed("Invalid COFF/PE section headers");
    im.sections = table->p;
    im.nsections = nsections;
    return im;
}

// ---- imports ---------------------------------------------------------------------

// One name table walked against its IAT: each slot must lie in the image.
// `table` holds the section the thunks are in, `names` the one the
// hint/name records are in.
template <typename HintName>
void entries(Blob& out, Bytes thunks, uint32_t iat_rva, uint32_t size_of_image, HintName hint_name) {
    const size_t count_at = out.bytes.size();
    out.u32(0);
    uint32_t count = 0;
    for (;;) {
        Bytes t;
        if (!thunks.take(8, t)) malformed("Missing PE null import thunk");
        const uint64_t raw = le64(t.p);
        if ((uint32_t(raw) & 0x7fffffffu) == 0) break;
        const uint64_t offset = uint64_t(count) * 8;
        const uint64_t slot = uint64_t(iat_rva) + offset;
        if (offset > UINT32_MAX || slot > UINT32_MAX || slot + 8 > size_of_image) {
            malformed("IAT at 0x" + hex(iat_rva) + " runs outside the image");
        }
        if (raw >> 63) {
            out.u8(1);
            out.u16(uint16_t(raw));
        } else {
            const auto [hint, name] = hint_name(uint32_t(raw) & 0x7fffffffu);
            out.u8(0);
            out.u16(hint);
            out.str(lossy(name));
        }
        out.u32(uint32_t(slot));
        ++count;
    }
    std::memcpy(out.bytes.data() + count_at, &count, 4);
}

std::pair<uint16_t, Bytes> hint_name(Bytes section, uint32_t section_va, uint32_t address, const char* bad_address,
                                     const char* no_hint, const char* no_name) {
    Bytes b = section;
    if (!b.skip(address - section_va)) malformed(bad_address);
    Bytes hint, name;
    if (!b.take(2, hint)) malformed(no_hint);
    if (!b.string(name) || name.n == 0) malformed(no_name);
    return {le16(hint.p), name};
}

void imports(Blob& out, const Image& im, uint32_t size_of_image) {
    const size_t count_at = out.bytes.size();
    out.u32(0);
    uint32_t count = 0;
    if (auto d = im.dir(kImport)) {
        const uint32_t import_va = d->first;
        auto found = im.data_containing(import_va);
        if (!found) malformed("Invalid import data dir virtual address");
        const auto [section, section_va] = *found;
        // Names usually share the section; if the first descriptor's name
        // is elsewhere, that section holds the names.
        Bytes names = section;
        uint32_t names_va = section_va;
        {
            Bytes b = section, desc;
            if (b.skip(import_va - section_va) && b.take(20, desc)) {
                const bool null = le32(desc.p) == 0 && le32(desc.p + 4) == 0 && le32(desc.p + 8) == 0 &&
                                  le32(desc.p + 12) == 0 && le32(desc.p + 16) == 0;
                if (!null) {
                    if (auto other = im.data_containing(le32(desc.p + 12))) {
                        names = other->first;
                        names_va = other->second;
                    }
                }
            }
        }
        Bytes descriptors = section;
        if (!descriptors.skip(import_va - section_va)) malformed("Invalid PE import descriptor address");
        for (;;) {
            Bytes desc;
            if (!descriptors.take(20, desc)) malformed("Missing PE null import descriptor");
            const uint32_t original_first_thunk = le32(desc.p), name_rva = le32(desc.p + 12),
                           first_thunk = le32(desc.p + 16);
            if (original_first_thunk == 0 && le32(desc.p + 4) == 0 && le32(desc.p + 8) == 0 && name_rva == 0 &&
                first_thunk == 0) {
                break;
            }
            const uint32_t int_rva = original_first_thunk ? original_first_thunk : first_thunk;
            Bytes dll;
            if (!names.string_at(name_rva - names_va, dll)) malformed("Invalid PE import descriptor name");
            out.str(lossy(dll));
            Bytes thunks = section;
            if (!thunks.skip(int_rva - section_va)) malformed("Invalid PE import thunk table address");
            entries(out, thunks, first_thunk, size_of_image, [&](uint32_t address) {
                return hint_name(names, names_va, address, "Invalid PE import thunk address",
                                 "Missing PE import thunk hint", "Missing PE import thunk name");
            });
            ++count;
        }
    }
    std::memcpy(out.bytes.data() + count_at, &count, 4);
}

void delay_imports(Blob& out, const Image& im, uint32_t size_of_image) {
    const size_t count_at = out.bytes.size();
    out.u32(0);
    uint32_t count = 0;
    if (auto d = im.dir(kDelay)) {
        const uint32_t import_va = d->first;
        auto found = im.data_containing(import_va);
        if (!found) malformed("Invalid import data dir virtual address");
        const auto [section, section_va] = *found;
        Bytes descriptors = section;
        if (!descriptors.skip(import_va - section_va)) malformed("Invalid PE delay-load import descriptor address");
        for (;;) {
            Bytes desc;
            if (!descriptors.take(32, desc)) malformed("Missing PE null delay-load import descriptor");
            bool null = true;
            for (size_t k = 0; k < 32; k += 4) null = null && le32(desc.p + k) == 0;
            if (null) break;
            Bytes dll;
            if (!section.string_at(le32(desc.p + 4) - section_va, dll)) malformed("Invalid PE import descriptor name");
            out.str(lossy(dll));
            Bytes thunks = section;
            if (!thunks.skip(le32(desc.p + 16) - section_va)) {
                malformed("Invalid PE delay load import thunk table address");
            }
            entries(out, thunks, le32(desc.p + 12), size_of_image, [&](uint32_t address) {
                return hint_name(section, section_va, address, "Invalid PE delay load import thunk address",
                                 "Missing PE delay load import thunk hint", "Missing PE delay load import thunk name");
            });
            ++count;
        }
    }
    std::memcpy(out.bytes.data() + count_at, &count, 4);
}

// ---- exports ---------------------------------------------------------------------

struct Export {
    uint16_t ordinal;
    uint32_t address;  // when not forwarded
    bool forwarded;
    Bytes library, name;  // forward target
    bool by_ordinal;
    uint16_t target_ordinal;
    bool named = false;
    Bytes export_name;
};

void exports(Blob& out, const Image& im) {
    std::vector<Export> list;
    if (auto d = im.dir(kExport)) {
        const uint32_t va = d->first;
        const Bytes data = im.dir_data(*d);
        if (data.n < 40) malformed("Invalid PE export dir size");
        const uint8_t* dir = data.p;
        const uint32_t base32 = le32(dir + 16);
        if (base32 > 0xFFFF) malformed("Invalid PE export ordinal base");
        const uint16_t base = uint16_t(base32);
        // A table of `count` entries of `size` bytes at `address` in the export data.
        auto table = [&](uint32_t address, uint64_t count, size_t size, const char* error) {
            Bytes b = data, t;
            if (!b.skip(address - va) || !b.take(size_t(count * size), t)) malformed(error);
            return t;
        };
        Bytes addresses, names, ordinals;
        const uint32_t functions_at = le32(dir + 28);
        if (functions_at != 0) {
            const uint64_t number = le32(dir + 20);
            if (number > uint64_t(0xFFFF - base) + 1) malformed("Invalid PE export number of functions");
            addresses = table(functions_at, number, 4, "Invalid PE export address table");
        }
        const uint32_t names_at = le32(dir + 32), ordinals_at = le32(dir + 36);
        if (names_at != 0) {
            if (ordinals_at == 0) malformed("Missing PE export ordinal table");
            const uint64_t number = le32(dir + 24);
            names = table(names_at, number, 4, "Invalid PE export name pointer table");
            ordinals = table(ordinals_at, number, 2, "Invalid PE export ordinal table");
        }
        for (size_t i = 0; i < addresses.n / 4; ++i) {
            Export e{};
            e.ordinal = uint16_t(base + i);
            e.address = le32(addresses.p + i * 4);
            // An address inside the export data is a forward: "dll.name" or "dll.#ordinal".
            const uint32_t offset = e.address - va;
            if (offset < data.n) {
                Bytes forward;
                if (!data.string_at(offset, forward)) malformed("Invalid PE forwarded export address");
                size_t dot = forward.n;
                while (dot > 0 && forward.p[dot - 1] != '.') --dot;
                if (dot == 0) malformed("Missing PE forwarded export separator");
                e.forwarded = true;
                e.library = {forward.p, dot - 1};
                const Bytes rest{forward.p + dot, forward.n - dot};
                if (rest.n > 0 && rest.p[0] == '#') {
                    uint32_t value = 0;
                    bool ok = rest.n > 1;
                    for (size_t k = 1; ok && k < rest.n; ++k) {
                        const uint8_t c = rest.p[k];
                        ok = c >= '0' && c <= '9' && (value = value * 10 + (c - '0')) <= 0xFFFF;
                    }
                    if (!ok) malformed("Invalid PE forwarded export ordinal");
                    e.by_ordinal = true;
                    e.target_ordinal = uint16_t(value);
                } else if (rest.n == 0) {
                    malformed("Missing PE forwarded export name");
                } else {
                    e.name = rest;
                }
            }
            list.push_back(e);
        }
        for (size_t i = 0; i < names.n / 4; ++i) {
            Bytes name;
            if (!data.string_at(le32(names.p + i * 4) - va, name)) malformed("Invalid PE export name pointer");
            const uint16_t index = le16(ordinals.p + i * 2);
            if (index >= list.size()) malformed("Invalid PE export ordinal");
            list[index].named = true;
            list[index].export_name = name;
        }
    }
    // An address of 0 is an unused slot (a gap in the ordinals), not an export.
    const size_t count_at = out.bytes.size();
    out.u32(0);
    uint32_t count = 0;
    for (const Export& e : list) {
        if (!e.forwarded && e.address == 0) continue;
        out.u8(uint8_t(e.named) | uint8_t(!e.forwarded) << 1 | uint8_t(e.forwarded) << 2);
        if (e.named) out.str(lossy(e.export_name));
        out.u16(e.ordinal);
        if (!e.forwarded) {
            out.u32(e.address);
        } else {
            std::string forward = lossy(e.library) + ".";
            forward += e.by_ordinal ? "#" + std::to_string(e.target_ordinal) : lossy(e.name);
            out.str(forward);
        }
        ++count;
    }
    std::memcpy(out.bytes.data() + count_at, &count, 4);
}

// ---- TLS -----------------------------------------------------------------------------

uint32_t va_to_rva(uint64_t va, uint64_t image_base) {
    if (va < image_base || va - image_base > UINT32_MAX) malformed("VA 0x" + hex(va) + " is outside the image");
    return uint32_t(va - image_base);
}

void tls(Blob& out, const Image& im, uint64_t image_base) {
    auto d = im.dir(kTls);
    if (!d) {
        out.u8(0);
        return;
    }
    const uint32_t directory_rva = d->first;
    auto directory = im.data_at(directory_rva);
    if (!directory) malformed("TLS directory outside of sections");
    if (directory->n < 32) malformed("truncated TLS directory");
    const uint64_t callbacks_va = le64(directory->p + 24);
    std::vector<uint32_t> callbacks;
    if (callbacks_va != 0) {
        const uint32_t array_rva = va_to_rva(callbacks_va, image_base);
        auto array = im.data_at(array_rva);
        if (!array) malformed("TLS callback array outside of sections");
        const size_t slots = std::min(array->n / 8, kMaxTlsCallbacks);
        for (size_t i = 0; i < slots; ++i) {
            const uint64_t va = le64(array->p + i * 8);
            if (va == 0) break;
            callbacks.push_back(va_to_rva(va, image_base));
        }
    }
    out.u8(1);
    out.u32(directory_rva);
    out.u64(callbacks_va);
    out.u32(uint32_t(callbacks.size()));
    for (uint32_t c : callbacks) out.u32(c);
}

// ---- CodeView ------------------------------------------------------------------------

void codeview(Blob& out, const Image& im) {
    if (auto d = im.dir(kDebug)) {
        const Bytes debug = im.dir_data(*d);
        if (debug.n % 28 != 0) malformed("Invalid PE debug dir size");
        for (size_t at = 0; at < debug.n; at += 28) {
            const uint8_t* e = debug.p + at;
            if (le32(e + 12) != 2) continue;  // IMAGE_DEBUG_TYPE_CODEVIEW
            auto info = range(im.data, im.len, le32(e + 24), le32(e + 16));
            if (!info) malformed("Invalid CodeView Info address");
            Bytes b = *info, sig, guid, age, path;
            if (!b.take(4, sig)) malformed("Invalid CodeView signature");
            if (std::memcmp(sig.p, "RSDS", 4) != 0) continue;
            if (!b.take(16, guid)) malformed("Invalid CodeView GUID");
            if (!b.take(4, age)) malformed("Invalid CodeView Age");
            if (!b.string(path)) malformed("Invalid CodeView file path");
            out.u8(1);
            out.str(lossy(path));
            out.put(guid.p, 16);
            out.u32(le32(age.p));
            return;
        }
    }
    out.u8(0);
}

void parse_image(Blob& out, const uint8_t* data, size_t len) {
    const char* kind = file_kind(data, len);
    if (std::strcmp(kind, "Pe64") != 0) unsupported(std::string("expected PE32+, found ") + kind);
    const Image im = open(data, len);
    const uint16_t machine = le16(im.fh);
    if (machine != kAmd64) {
        std::string m = hex(machine);
        unsupported("machine 0x" + std::string(m.size() < 4 ? 4 - m.size() : 0, '0') + m + " is not AMD64");
    }
    const uint16_t characteristics = le16(im.fh + 18);
    const uint64_t image_base = le64(im.opt + 24);
    const uint32_t size_of_image = le32(im.opt + 56);
    out.u8(VICIOUS_PE_OK);
    out.u16(machine);
    out.u16(characteristics);
    out.u32(le32(im.fh + 4));
    out.u16(le16(im.opt + 68));
    out.u16(le16(im.opt + 70));
    out.u64(image_base);
    out.u32(size_of_image);
    out.u32(le32(im.opt + 16));
    out.u64(le64(im.opt + 72));
    out.u64(le64(im.opt + 80));
    out.u32(uint32_t(im.nsections));
    for (size_t i = 0; i < im.nsections; ++i) {
        const uint8_t* s = im.section(i);
        const size_t name_len = size_t(std::find(s, s + 8, uint8_t(0)) - s);
        out.str(lossy(s, name_len));
        out.u32(Image::s_va(s));
        out.u32(Image::s_vsize(s));
        out.u32(Image::s_rawptr(s));
        out.u32(Image::s_rawsize(s));
        out.u32(le32(s + 36));
    }
    imports(out, im, size_of_image);
    delay_imports(out, im, size_of_image);
    exports(out, im);
    tls(out, im, image_base);
    out.u8(im.dir_present(kBaseReloc) && !(characteristics & 0x0001));
    out.u8(im.dir_present(kException));
    out.u8(im.dir_present(kLoadConfig));
    codeview(out, im);
}

}  // namespace

std::string lossy(const uint8_t* p, size_t n) {
    static constexpr char kReplacement[] = "\xEF\xBF\xBD";
    // Plain ASCII up to `i`, as nearly every name is throughout.
    size_t i = 0;
    while (i < n && p[i] < 0x80) ++i;
    std::string s(reinterpret_cast<const char*>(p), i);
    if (i == n) return s;
    s.reserve(n);
    while (i < n) {
        const uint8_t b = p[i];
        if (b < 0x80) {
            s.push_back(char(b));
            ++i;
            continue;
        }
        // How long the sequence `b` starts is, and the range its second byte must be in.
        size_t width = 0;
        uint8_t lo = 0x80, hi = 0xBF;
        if (b >= 0xC2 && b <= 0xDF) {
            width = 2;
        } else if (b >= 0xE0 && b <= 0xEF) {
            width = 3;
            if (b == 0xE0) lo = 0xA0;
            if (b == 0xED) hi = 0x9F;
        } else if (b >= 0xF0 && b <= 0xF4) {
            width = 4;
            if (b == 0xF0) lo = 0x90;
            if (b == 0xF4) hi = 0x8F;
        }
        size_t good = 1;  // bytes of a valid start seen
        if (width) {
            while (good < width && i + good < n) {
                const uint8_t c = p[i + good];
                const bool fits = good == 1 ? (c >= lo && c <= hi) : (c >= 0x80 && c <= 0xBF);
                if (!fits) break;
                ++good;
            }
        }
        if (width && good == width) {
            s.append(reinterpret_cast<const char*>(p + i), width);
        } else {
            s += kReplacement;
        }
        i += good;
    }
    return s;
}

std::string hex(uint64_t v) {
    static constexpr char digits[] = "0123456789abcdef";
    char buf[16];
    size_t n = 0;
    do {
        buf[n++] = digits[v & 15];
        v >>= 4;
    } while (v);
    return std::string(std::make_reverse_iterator(buf + n), std::make_reverse_iterator(buf));
}

// A failure, or a reader's record, as the blob the bridge hands back.
vicious_pe_blob_t finish(Blob& out) {
    uint8_t* bytes = static_cast<uint8_t*>(::operator new(out.bytes.size()));
    std::memcpy(bytes, out.bytes.data(), out.bytes.size());
    return {bytes, out.bytes.size()};
}

vicious_pe_blob_t failed(const Failure& f) {
    Blob out;
    out.u8(f.status);
    out.str(f.message);
    return finish(out);
}

}  // namespace vicious::pe

extern "C" vicious_pe_blob_t vicious_pe_image_parse(const uint8_t* data, size_t len) {
    using namespace vicious::pe;
    try {
        Blob out;
        parse_image(out, data, len);
        return finish(out);
    } catch (const Failure& f) {
        return failed(f);
    }
}

extern "C" void vicious_pe_free(vicious_pe_blob_t blob) { ::operator delete(blob.data); }

extern "C" int vicious_pe_rva_to_file_offset(const void* first, size_t count, size_t stride, uint32_t rva,
                                             uint32_t* out) {
    const auto* at = static_cast<const uint8_t*>(first);
    for (size_t i = 0; i < count; ++i, at += stride) {
        uint32_t s[4];  // rva, virtual size, file offset, file size
        std::memcpy(s, at, sizeof s);
        if (rva < s[0]) continue;
        const uint32_t delta = rva - s[0];
        // Raw data may be padded past the virtual size; that padding is
        // not part of the section in memory.
        const uint32_t backed = s[1] == 0 ? s[3] : std::min(s[1], s[3]);
        if (delta >= backed) continue;
        // Header values are untrusted: an offset near 4 GiB overflows,
        // and the next section gets its turn.
        if (uint64_t(s[2]) + delta > UINT32_MAX) continue;
        *out = s[2] + delta;
        return 1;
    }
    return 0;
}

extern "C" size_t vicious_pe_symbol_key(const uint8_t guid[16], uint32_t age, char* out) {
    static constexpr char digits[] = "0123456789ABCDEF";
    size_t n = 0;
    auto put = [&](uint8_t b) {
        out[n++] = digits[b >> 4];
        out[n++] = digits[b & 15];
    };
    // The first three fields as Windows stores them (little-endian), the rest as bytes.
    for (int i : {3, 2, 1, 0, 5, 4, 7, 6}) put(guid[i]);
    for (int i = 8; i < 16; ++i) put(guid[i]);
    char buf[8];
    size_t k = 0;
    do {
        buf[k++] = digits[age & 15];
        age >>= 4;
    } while (age);
    while (k) out[n++] = buf[--k];
    return n;
}
