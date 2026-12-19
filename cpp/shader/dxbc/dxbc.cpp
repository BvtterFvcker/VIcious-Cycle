#include "shader/dxbc/dxbc.h"

#include <algorithm>
#include <cstring>

namespace vicious::shader::dxbc {

namespace {

constexpr size_t HEADER_SIZE = 0x20;
constexpr size_t MAX_PARTS = 256;
constexpr uint8_t BITCODE_MAGIC[4] = {0x42, 0x43, 0xC0, 0xDE};

// data[from, to) when it lies inside `data`.
std::optional<Bytes> range(Bytes data, size_t from, size_t to) {
    if (from > to || to > data.size()) return std::nullopt;
    return data.subspan(from, to - from);
}

bool same(Bytes a, const uint8_t* b, size_t n) { return a.size() == n && std::memcmp(a.data(), b, n) == 0; }

}  // namespace

uint16_t u16_at(Bytes data, size_t at) {
    const auto b = range(data, at, at + 2);
    if (!b) throw malformed("truncated");
    return uint16_t((*b)[0] | (*b)[1] << 8);
}

std::optional<uint32_t> try_u32_at(Bytes data, size_t at) {
    const auto b = range(data, at, at + 4);
    if (!b) return std::nullopt;
    return uint32_t((*b)[0]) | uint32_t((*b)[1]) << 8 | uint32_t((*b)[2]) << 16 | uint32_t((*b)[3]) << 24;
}

uint32_t u32_at(Bytes data, size_t at) {
    const auto v = try_u32_at(data, at);
    if (!v) throw malformed("truncated");
    return *v;
}

uint64_t u64_at(Bytes data, size_t at) {
    const auto b = range(data, at, at + 8);
    if (!b) throw malformed("truncated");
    uint64_t v = 0;
    for (size_t i = 0; i < 8; ++i) v |= uint64_t((*b)[i]) << (8 * i);
    return v;
}

Container Container::parse(Bytes data) {
    if (data.size() < HEADER_SIZE || std::memcmp(data.data(), "DXBC", 4) != 0) throw not_dxbc();
    Container c;
    std::copy_n(data.data() + 4, 16, c.digest.begin());
    c.version = {u16_at(data, 0x14), u16_at(data, 0x16)};
    const size_t total = u32_at(data, 0x18);
    if (total > data.size() || total < HEADER_SIZE) throw malformed("container size disagrees with data");
    data = data.first(total);
    const size_t count = u32_at(data, 0x1C);
    if (count > MAX_PARTS) throw malformed("implausible part count");
    c.parts.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const size_t offset = u32_at(data, HEADER_SIZE + 4 * i);
        const auto code = range(data, offset, offset + 4);
        if (!code) throw malformed("part header out of bounds");
        const uint32_t cc = uint32_t((*code)[0]) | uint32_t((*code)[1]) << 8 | uint32_t((*code)[2]) << 16 |
                            uint32_t((*code)[3]) << 24;
        const size_t size = u32_at(data, offset + 4);
        const auto body = range(data, offset + 8, offset + 8 + size);
        if (!body) throw malformed("part data out of bounds");
        c.parts.push_back(Part{cc, offset, *body});
    }
    c.size = total;
    c.raw = data;
    return c;
}

const Part* Container::part(uint32_t code) const {
    for (const Part& p : parts)
        if (p.fourcc == code) return &p;
    return nullptr;
}

DxilProgram DxilProgram::parse(Bytes part) {
    const uint32_t version = u32_at(part, 0);
    const uint64_t words = u32_at(part, 4);
    const uint64_t size = words * 4;
    if (!(size <= part.size() && size >= 24)) throw malformed("program size disagrees with part size");
    part = part.first(size_t(size));
    if (!same(range(part, 8, 12).value_or(Bytes{}), reinterpret_cast<const uint8_t*>("DXIL"), 4))
        throw malformed("missing DXIL magic");
    DxilProgram p;
    p.dxil_version = u32_at(part, 12);
    const uint32_t offset = u32_at(part, 16);
    const size_t len = u32_at(part, 20);
    const size_t start = 8 + size_t(offset);
    const auto bitcode = range(part, start, start + len);
    if (!bitcode) throw malformed("bitcode out of bounds");
    if (!same(range(*bitcode, 0, 4).value_or(Bytes{}), BITCODE_MAGIC, 4)) throw malformed("bitcode lacks LLVM magic");
    const auto prefix = range(part, 24, start);
    if (!prefix) throw malformed("bitcode offset too small");
    p.raw_kind = uint16_t(version >> 16);
    p.kind = p.raw_kind <= 15 ? ShaderKind(p.raw_kind) : ShaderKind::Unknown;
    p.shader_model = {uint8_t((version >> 4) & 0xF), uint8_t(version & 0xF)};
    p.bitcode = *bitcode;
    p.prefix = *prefix;
    p.trailer = part.subspan(start + len);
    return p;
}

XboxExtras DxilProgram::xbox_extras() const {
    XboxExtras x;
    x.xdat = prefix.size() >= 4 && std::memcmp(prefix.data(), "XDAT", 4) == 0;
    for (size_t i = 0; i + 4 <= trailer.size() && !x.xbop; ++i) x.xbop = std::memcmp(trailer.data() + i, "xbop", 4) == 0;
    return x;
}

}  // namespace vicious::shader::dxbc
