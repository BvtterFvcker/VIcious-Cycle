// COFF import libraries (.lib): the archive's members, and in each
// short-format import object the dll!export pair it describes. Archives
// are read in every layout the old reader took (GNU, COFF, BSD, thin, AIX
// big, z/OS), with its checks and messages.
#include "bridge/pe.h"
#include "pe/read.h"

#include <algorithm>
#include <tuple>

namespace vicious::pe {

vicious_pe_blob_t finish(Blob& out);
vicious_pe_blob_t failed(const Failure& f);

namespace {

constexpr size_t kHeader = 60;       // name 16, date 12, uid 6, gid 6, mode 8, size 10, terminator 2
constexpr size_t kAixFile = 128;     // magic 8, then six 20-digit offsets
constexpr size_t kAixHeader = 112;   // size 20, next 20, prev 20, date 12, uid 12, gid 12, mode 12, namlen 4
constexpr uint8_t kEbcdicSpace = 0x40;

// A decimal number in a space-padded field: a leading space is no number,
// the first space ends it.
std::optional<uint64_t> digits(const uint8_t* p, size_t n, uint8_t space, uint8_t zero) {
    if (n && p[0] == space) return std::nullopt;
    uint64_t v = 0;
    for (size_t i = 0; i < n; ++i) {
        if (p[i] == space) return v;
        if (p[i] < zero || p[i] > zero + 9) return std::nullopt;
        if (v > (UINT64_MAX - (p[i] - zero)) / 10) return std::nullopt;
        v = v * 10 + (p[i] - zero);
    }
    return v;
}
std::optional<uint64_t> ascii_digits(const uint8_t* p, size_t n) { return digits(p, n, ' ', '0'); }
std::optional<uint64_t> ebcdic_digits(const uint8_t* p, size_t n) { return digits(p, n, kEbcdicSpace, 0xF0); }

struct Member {
    Bytes name;
    uint64_t offset = 0, size = 0;  // offset 0: a thin member, its data outside the archive
};

enum class Layout { Common, Aix, Zos };

struct Archive {
    const uint8_t* data;
    size_t len;
    Layout layout = Layout::Common;
    bool thin = false;
    Bytes names;  // the GNU/COFF long-name table
    uint64_t offset = 0, end = 0;  // Common and Zos: the members still to read
    Bytes index;  // Aix: 20-digit member offsets still to read

    // `size` bytes at `*offset`, the offset moving past them (wrapping, as read).
    std::optional<Bytes> read(uint64_t& at, uint64_t size) const {
        auto b = range(data, len, at, size);
        if (b) at += size;
        return b;
    }

    Member common(uint64_t& at) const {
        auto h = read(at, kHeader);
        if (!h) malformed("Invalid archive member header");
        const uint8_t* header = h->p;
        if (header[58] != '`' || header[59] != '\n') malformed("Invalid archive terminator");
        auto size = ascii_digits(header + 48, 10);
        if (!size) malformed("Invalid archive member size");
        Member m;
        m.offset = at;
        m.size = *size;
        const uint8_t* n = header;
        if (n[0] == '/' && n[1] >= '0' && n[1] <= '9') {
            // "/123": an offset into the long-name table, the name ending at
            // "/\n" (GNU) or NUL (COFF).
            auto off = ascii_digits(n + 1, 15);
            bool ok = off && *off <= names.n;
            if (ok) {
                Bytes rest{names.p + *off, names.n - size_t(*off)};
                size_t stop = 0;
                while (stop < rest.n && rest.p[stop] != '\n' && rest.p[stop] != 0) ++stop;
                ok = stop < rest.n;
                if (ok && rest.p[stop] == '\n') {
                    ok = stop >= 1 && rest.p[stop - 1] == '/';
                    --stop;
                }
                if (ok) m.name = {rest.p, stop};
            }
            if (!ok) malformed("Invalid archive extended name offset");
        } else if (n[0] == '#' && n[1] == '1' && n[2] == '/' && n[3] >= '0' && n[3] <= '9') {
            // "#1/12": BSD, the name is the data's first 12 bytes.
            auto name_len = ascii_digits(n + 3, 13);
            std::optional<Bytes> name;
            if (name_len && *name_len <= m.size) {
                m.size -= *name_len;
                name = read(m.offset, *name_len);
            }
            if (!name) malformed("Invalid archive extended name length");
            const void* nul = name->n ? std::memchr(name->p, 0, name->n) : nullptr;
            m.name = {name->p, nul ? size_t(static_cast<const uint8_t*>(nul) - name->p) : name->n};
        } else if (n[0] == '/') {
            const void* sp = std::memchr(n, ' ', 16);
            m.name = {n, sp ? size_t(static_cast<const uint8_t*>(sp) - n) : 16};
        } else {
            const void* cut = std::memchr(n, '/', 16);
            if (!cut) cut = std::memchr(n, ' ', 16);
            m.name = {n, cut ? size_t(static_cast<const uint8_t*>(cut) - n) : 16};
        }
        const std::string_view name = m.name.view();
        if (thin && name != "/" && name != "//" && name != "/SYM64/") {
            m.offset = 0;
            return m;
        }
        if (at > UINT64_MAX - *size) malformed("Archive member size is too large");
        at += *size;
        if (*size & 1) at = at == UINT64_MAX ? at : at + 1;
        return m;
    }

    Member zos(uint64_t& at) const {
        auto h = read(at, kHeader);
        if (!h) malformed("Invalid z/OS archive member header");
        const uint8_t* header = h->p;
        if (header[58] != 0x79 || header[59] != 0x15) malformed("Invalid z/OS archive header terminator");
        auto size = ebcdic_digits(header + 48, 10);
        if (!size) malformed("Invalid archive member size");
        Member m;
        m.offset = at;
        m.size = *size;
        const uint8_t* n = header;
        if (n[0] == 0x7B && n[1] == 0xF1 && n[2] == 0x61 && n[3] >= 0xF0 && n[3] <= 0xF9) {
            auto name_len = ebcdic_digits(n + 3, 13);
            std::optional<Bytes> name;
            if (name_len && *name_len <= m.size) {
                m.size -= *name_len;
                name = read(m.offset, *name_len);
            }
            if (!name) malformed("Invalid archive extended name length");
            const void* nul = name->n ? std::memchr(name->p, 0, name->n) : nullptr;
            m.name = {name->p, nul ? size_t(static_cast<const uint8_t*>(nul) - name->p) : name->n};
        } else {
            const void* sp = std::memchr(n, kEbcdicSpace, 16);
            m.name = {n, sp ? size_t(static_cast<const uint8_t*>(sp) - n) : 16};
        }
        if (at > UINT64_MAX - *size) malformed("Archive member size is too large");
        at += *size;
        if (*size & 1) at = at == UINT64_MAX ? at : at + 1;
        return m;
    }

    Member aix(uint64_t at) const {
        auto h = read(at, kAixHeader);
        if (!h) malformed("Invalid AIX big archive member header");
        const uint8_t* header = h->p;
        auto name_len = ascii_digits(header + 108, 4);
        if (!name_len) malformed("Invalid AIX big archive member name length");
        auto name = read(at, *name_len);
        if (!name) malformed("Invalid AIX big archive member name");
        if (at & 1) at = at == UINT64_MAX ? at : at + 1;
        auto terminator = read(at, 2);
        if (!terminator || terminator->p[0] != '`' || terminator->p[1] != '\n') {
            malformed("Invalid AIX big archive terminator");
        }
        auto size = ascii_digits(header, 20);
        if (!size) malformed("Invalid archive member size in AIX big archive");
        Member m;
        m.name = *name;
        m.offset = at;
        m.size = *size;
        return m;
    }

    Bytes member_data(const Member& m) const {
        if (m.offset == 0) return {data, 0};
        auto b = range(data, len, m.offset, m.size);
        if (!b) malformed("Archive member size is too large");
        return *b;
    }

    // The next member, or false at the end; a member that will not read
    // ends the walk with its failure.
    bool next(Member& m) {
        switch (layout) {
            case Layout::Common:
            case Layout::Zos: {
                if (offset >= end) return false;
                try {
                    m = layout == Layout::Common ? common(offset) : zos(offset);
                } catch (const Failure&) {
                    offset = end;
                    throw;
                }
                return true;
            }
            case Layout::Aix: {
                if (index.n < 20) return false;
                Bytes slot;
                index.take(20, slot);
                try {
                    auto at = ascii_digits(slot.p, 20);
                    if (!at) malformed("Invalid AIX big archive file member offset");
                    m = aix(*at);
                } catch (const Failure&) {
                    index = {};
                    throw;
                }
                return true;
            }
        }
        return false;
    }
};

Archive open_aix(const uint8_t* data, size_t len) {
    Archive a{data, len};
    a.layout = Layout::Aix;
    auto h = range(data, len, 0, kAixFile);
    if (!h) malformed("Invalid AIX big archive file header");
    const uint8_t* header = h->p;
    auto symbols64 = ascii_digits(header + 48, 20);
    if (!symbols64) malformed("Invalid offset to 64-bit symbol table in AIX big archive");
    if (*symbols64 > 0) {
        a.aix(*symbols64);
    } else {
        auto symbols = ascii_digits(header + 28, 20);
        if (!symbols) malformed("Invalid offset to symbol table in AIX big archive");
        if (*symbols > 0) a.aix(*symbols);
    }
    auto table_at = ascii_digits(header + 8, 20);
    if (!table_at) malformed("Invalid offset for member table of AIX big archive");
    if (*table_at == 0) return a;
    Bytes table = a.member_data(a.aix(*table_at)), count_field;
    if (!table.take(20, count_field)) malformed("Missing member count in AIX big archive");
    auto count = ascii_digits(count_field.p, 20);
    if (!count) malformed("Invalid member count in AIX big archive");
    if (*count > table.n / 20) malformed("Member count overflow in AIX big archive");
    a.index = {table.p, size_t(*count) * 20};
    return a;
}

Archive open_zos(const uint8_t* data, size_t len) {
    Archive a{data, len};
    a.layout = Layout::Zos;
    uint64_t at = 8;
    a.offset = at;
    a.end = len;
    if (at < len) {
        static constexpr uint8_t kSymdef[9] = {0x6D, 0x6D, 0x4B, 0xE2, 0xE8, 0xD4, 0xC4, 0xC5, 0xC6};  // "__.SYMDEF"
        const Member m = a.zos(at);
        if (m.name.n == 9 && std::memcmp(m.name.p, kSymdef, 9) == 0) a.offset = at;
    }
    return a;
}

Archive open(const uint8_t* data, size_t len) {
    if (len < 8) malformed("Invalid archive size");
    static constexpr uint8_t kZos[8] = {0x5A, 0x4C, 0x81, 0x99, 0x83, 0x88, 0x6E, 0x15};  // "!<arch>\n"
    if (std::memcmp(data, "<bigaf>\n", 8) == 0) return open_aix(data, len);
    if (std::memcmp(data, kZos, 8) == 0) return open_zos(data, len);
    Archive a{data, len};
    if (std::memcmp(data, "!<thin>\n", 8) == 0) {
        a.thin = true;
    } else if (std::memcmp(data, "!<arch>\n", 8) != 0) {
        malformed("Unsupported archive identifier");
    }
    uint64_t at = 8;
    uint64_t members = at;
    // The symbol and long-name tables lead; the members proper follow them.
    auto lead = [&](Member& m) {
        if (at >= len) return false;
        m = a.common(at);
        return true;
    };
    Member m;
    if (lead(m)) {
        const std::string_view name = m.name.view();
        if (name == "/") {
            members = at;
            if (lead(m)) {
                if (m.name.view() == "//") {
                    a.names = a.member_data(m);
                    members = at;
                } else if (m.name.view() == "/") {
                    // COFF: a second symbol table, then maybe names and EC symbols.
                    members = at;
                    bool more = lead(m);
                    if (more && m.name.view() == "//") {
                        a.names = a.member_data(m);
                        members = at;
                        more = lead(m);
                    }
                    if (more && m.name.view() == "/<ECSYMBOLS>/") members = at;
                }
            }
        } else if (name == "/SYM64/") {
            members = at;
            if (lead(m) && m.name.view() == "//") {
                a.names = a.member_data(m);
                members = at;
            }
        } else if (name == "//") {
            a.names = a.member_data(m);
            members = at;
        } else if (name == "__.SYMDEF" || name == "__.SYMDEF SORTED" || name == "__.SYMDEF_64" ||
                   name == "__.SYMDEF_64 SORTED") {
            members = at;
        }
    }
    a.offset = members;
    a.end = len;
    return a;
}

// ---- short import objects ----------------------------------------------------------------

struct Import {
    std::string dll;
    bool ordinal;  // Name sorts before Ordinal
    uint16_t value;  // hint (always 0 from a library) or ordinal
    std::string name;
    uint8_t kind;  // 0 code, 1 data, 2 const

    auto key() const { return std::tie(dll, ordinal, value, name, kind); }
};

// The pair one member describes, if it is a short import object.
std::optional<Import> import_object(Bytes b) {
    Bytes header;
    if (!b.take(20, header)) return std::nullopt;
    const uint8_t* h = header.p;
    if (le16(h) != 0 || le16(h + 2) != 0xFFFF || le16(h + 4) != 0) return std::nullopt;
    Bytes data;
    if (!b.take(le32(h + 12), data)) return std::nullopt;
    const uint16_t flags = le16(h + 18);
    const unsigned type = flags & 3, name_type = (flags >> 2) & 7;
    Bytes symbol, dll, exported;
    if (!data.string(symbol) || !data.string(dll)) return std::nullopt;
    if (name_type == 4 && !data.string(exported)) return std::nullopt;
    if (type > 2) return std::nullopt;
    Import i{lossy(dll), false, 0, {}, uint8_t(type)};
    auto strip = [](Bytes s) {
        if (s.n && (s.p[0] == '?' || s.p[0] == '@' || s.p[0] == '_')) return Bytes{s.p + 1, s.n - 1};
        return s;
    };
    switch (name_type) {
        case 0:
            i.ordinal = true;
            i.value = le16(h + 16);
            return i;
        case 1:
            break;
        case 2:
            symbol = strip(symbol);
            break;
        case 3: {
            symbol = strip(symbol);
            const void* at = symbol.n ? std::memchr(symbol.p, '@', symbol.n) : nullptr;
            if (at) symbol.n = size_t(static_cast<const uint8_t*>(at) - symbol.p);
            break;
        }
        case 4:
            symbol = exported;
            break;
        default:
            return std::nullopt;
    }
    i.name = lossy(symbol);
    return i;
}

void parse_library(Blob& out, const uint8_t* data, size_t len) {
    Archive archive = open(data, len);
    std::vector<Import> imports;
    uint64_t other = 0;
    Member m;
    while (archive.next(m)) {
        if (auto i = import_object(archive.member_data(m))) {
            imports.push_back(std::move(*i));
        } else {
            ++other;  // regular objects, long-format import descriptors
        }
    }
    std::sort(imports.begin(), imports.end(), [](const Import& a, const Import& b) { return a.key() < b.key(); });
    imports.erase(std::unique(imports.begin(), imports.end(),
                              [](const Import& a, const Import& b) { return a.key() == b.key(); }),
                  imports.end());
    out.u8(VICIOUS_PE_OK);
    out.u32(uint32_t(imports.size()));
    for (const Import& i : imports) {
        out.str(i.dll);
        out.u8(i.ordinal);
        out.u16(i.value);
        if (!i.ordinal) out.str(i.name);
        out.u8(i.kind);
    }
    out.u64(other);
}

}  // namespace

// ---- UTF-8 -------------------------------------------------------------------------------

std::string lossy(const uint8_t* p, size_t n) {
    static constexpr char kReplacement[] = "\xEF\xBF\xBD";
    std::string s;
    s.reserve(n);
    size_t i = 0;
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

}  // namespace vicious::pe

extern "C" vicious_pe_blob_t vicious_pe_library_parse(const uint8_t* data, size_t len) {
    using namespace vicious::pe;
    try {
        Blob out;
        parse_library(out, data, len);
        return finish(out);
    } catch (const Failure& f) {
        return failed(f);
    }
}
