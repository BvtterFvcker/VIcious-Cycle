// The DXIL container (see container.h).
#include "shader/emit/container.h"

#include <algorithm>
#include <cstring>
#include <numeric>

namespace vicious::shader::emit {

namespace {

uint32_t system_value(const SigElement& e) {
    switch (e.kind) {
    case 1: return 6;    // vertex id
    case 2: return 8;    // instance id
    case 3: return 1;    // position
    case 4: return 4;    // render target array index
    case 5: return 5;    // viewport array index
    case 6: return 2;    // clip distance
    case 7: return 3;    // cull distance
    case 10: return 7;   // primitive id
    case 12: return 10;
    case 13: return 9;   // front face
    case 14: return 66;
    case 15: return 70;
    case 16: return 64;  // target
    case 17: return 65;  // depth
    case 18: return 68;
    case 19: return 67;
    case 20: return 69;
    case 28: return 23;  // barycentrics
    case 30: return 25;  // cull primitive
    default: return 0;
    }
}

uint32_t sig_comp(const SigElement& e) {
    switch (e.comp) {
    case 1: case 5: return 1;  // bool and u32
    case 4: return 2;
    case 9: return 3;
    default: return 0;
    }
}

uint8_t mask(const SigElement& e) { return uint8_t(((1u << e.cols) - 1) << e.col); }

void put32(std::vector<uint8_t>& out, uint32_t v) {
    for (int k = 0; k < 4; ++k) out.push_back(uint8_t(v >> (8 * k)));
}
void put16_at(uint8_t* at, uint16_t v) {
    at[0] = uint8_t(v);
    at[1] = uint8_t(v >> 8);
}
void put32_at(uint8_t* at, uint32_t v) {
    for (int k = 0; k < 4; ++k) at[k] = uint8_t(v >> (8 * k));
}

std::optional<size_t> find(const std::vector<uint8_t>& hay, const std::vector<uint8_t>& needle) {
    if (needle.size() > hay.size()) return std::nullopt;
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i)
        if (std::equal(needle.begin(), needle.end(), hay.begin() + i)) return i;
    return std::nullopt;
}

uint32_t rotl(uint32_t x, uint32_t n) { return x << n | x >> (32 - n); }

void md5_block(std::array<uint32_t, 4>& state, const uint8_t* block) {
    static constexpr uint32_t S[16] = {7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21};
    // floor(|sin(i + 1)| * 2^32)
    static constexpr uint32_t K[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    uint32_t x[16];
    for (int i = 0; i < 16; ++i)
        x[i] = uint32_t(block[4 * i]) | uint32_t(block[4 * i + 1]) << 8 | uint32_t(block[4 * i + 2]) << 16 |
               uint32_t(block[4 * i + 3]) << 24;
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    for (uint32_t i = 0; i < 64; ++i) {
        uint32_t f, g;
        switch (i / 16) {
        case 0: f = (b & c) | (~b & d); g = i; break;
        case 1: f = (d & b) | (~d & c); g = (5 * i + 1) % 16; break;
        case 2: f = b ^ c ^ d; g = (3 * i + 5) % 16; break;
        default: f = c ^ (b | ~d); g = (7 * i) % 16; break;
        }
        const uint32_t rotated = rotl(a + f + K[i] + x[g], S[(i / 16) * 4 + i % 4]);
        const uint32_t na = d, nb = b + rotated, nc = b, nd = c;
        a = na;
        b = nb;
        c = nc;
        d = nd;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

}  // namespace

std::vector<uint8_t> signature(const std::vector<SigElement>& elements, bool input) {
    std::vector<uint8_t> out;
    put32(out, uint32_t(elements.size()));
    put32(out, 8);
    std::vector<uint32_t> offsets;
    uint32_t next = 8 + 32 * uint32_t(elements.size());
    std::vector<const std::string*> names;
    for (size_t i = 0; i < elements.size(); ++i) {
        const SigElement& e = elements[i];
        std::optional<size_t> shared;
        if (e.kind != 0)
            for (size_t j = 0; j < i; ++j)
                if (elements[j].kind == e.kind) {
                    shared = j;
                    break;
                }
        if (shared) {
            offsets.push_back(offsets[*shared]);
        } else {
            offsets.push_back(next);
            next += uint32_t(e.name.size()) + 1;
            names.push_back(&e.name);
        }
    }
    std::vector<size_t> order(elements.size());
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](size_t x, size_t y) {
        const auto kx = std::pair{elements[x].row.value_or(UINT32_MAX), elements[x].col};
        const auto ky = std::pair{elements[y].row.value_or(UINT32_MAX), elements[y].col};
        return kx < ky;
    });
    for (size_t i : order) {
        const SigElement& e = elements[i];
        const uint8_t used = uint8_t(e.usage << e.col);
        const uint8_t rw = input ? used : uint8_t(~used & 0xf);
        for (uint32_t v : {0u, offsets[i], e.index, system_value(e), sig_comp(e), e.row.value_or(UINT32_MAX)})
            put32(out, v);
        out.insert(out.end(), {mask(e), rw, 0, 0});
        put32(out, 0);
    }
    for (const std::string* name : names) {
        out.insert(out.end(), name->begin(), name->end());
        out.push_back(0);
    }
    return out;
}

uint64_t mesh_output_bytes(const std::vector<SigElement>& vertex, const std::vector<SigElement>& primitive,
                           uint32_t max_vertices, uint32_t max_primitives) {
    auto scalars = [](const std::vector<SigElement>& els) {
        uint64_t n = 0;
        for (const auto& e : els) n += e.cols;
        return n;
    };
    auto align = [](uint32_t n) { return (uint64_t(n) + 31) / 32 * 32; };
    return 4 * (scalars(vertex) * align(max_vertices) + scalars(primitive) * align(max_primitives));
}

std::vector<uint8_t> psv(const Psv& p) {
    auto vectors = [](const std::vector<SigElement>& els) {
        uint32_t m = 0;
        for (const auto& e : els)
            if (e.row) m = std::max(m, *e.row + 1);
        return m;
    };
    const uint32_t in_vectors = vectors(*p.inputs), out_vectors = vectors(*p.outputs);
    std::vector<uint8_t> out;
    put32(out, 48);
    uint8_t info[48] = {};
    info[0] = p.flag;
    if (p.stage == 0) {
        bool any = false;
        for (const auto& e : *p.inputs) any |= e.interp == 6 || e.interp == 7 || e.kind == 12;
        info[1] = any;
    }
    const uint32_t min = p.wave_size ? *p.wave_size : 0, max = p.wave_size ? *p.wave_size : UINT32_MAX;
    put32_at(info + 16, min);
    put32_at(info + 20, max);
    info[24] = p.stage;
    for (int k = 0; k < 3; ++k) put32_at(info + 36 + 4 * k, p.threads[k]);
    info[28] = uint8_t(p.inputs->size());
    info[29] = uint8_t(p.outputs->size());
    info[31] = uint8_t(in_vectors);
    info[32] = uint8_t(out_vectors);
    if (p.mesh) {
        const auto& [mesh, shared] = *p.mesh;
        put32_at(info, shared);
        put16_at(info + 12, uint16_t(mesh.max_vertices));
        put16_at(info + 14, uint16_t(mesh.max_primitives));
        info[26] = uint8_t(vectors(*p.prims));
        info[27] = mesh.topology;
        info[30] = uint8_t(p.prims->size());
    }
    if (p.geometry) {
        put32_at(info, 3);
        put32_at(info + 4, 5);
        put32_at(info + 8, 1);
        info[12] = p.flag;
        put16_at(info + 26, uint16_t(*p.geometry));
    }
    out.insert(out.end(), info, info + 48);
    put32(out, uint32_t(p.bindings->size()));
    if (!p.bindings->empty()) {
        put32(out, 24);
        for (const Binding& b : *p.bindings)
            for (uint32_t v : {b.kind, b.space, b.reg, b.reg, b.dxil_kind, 0u}) put32(out, v);
    }
    std::vector<uint8_t> strings{0};
    std::vector<uint32_t> indices;
    struct El {
        uint32_t name, index;
        uint8_t start, cols;
        const SigElement* e;
    };
    std::vector<El> elements;
    for (const auto* list : {p.inputs, p.outputs, p.prims})
        for (const SigElement& e : *list) {
            size_t name = 0;
            if (e.kind == 0) {
                std::vector<uint8_t> needle(e.name.begin(), e.name.end());
                needle.push_back(0);
                if (const auto at = find(strings, needle)) {
                    name = *at;
                } else {
                    strings.insert(strings.end(), needle.begin(), needle.end());
                    name = strings.size() - needle.size();
                }
            }
            size_t index;
            const auto it = std::find(indices.begin(), indices.end(), e.index);
            if (it != indices.end()) {
                index = size_t(it - indices.begin());
            } else {
                indices.push_back(e.index);
                index = indices.size() - 1;
            }
            uint8_t start = 0, alloc = 0;
            if (e.row) {
                start = uint8_t(*e.row);
                alloc = uint8_t(0x40 | (e.col << 4));
            }
            elements.push_back({uint32_t(name), uint32_t(index), start, uint8_t(e.cols | alloc), &e});
        }
    strings.resize((strings.size() + 3) / 4 * 4, 0);
    put32(out, uint32_t(strings.size()));
    out.insert(out.end(), strings.begin(), strings.end());
    put32(out, uint32_t(indices.size()));
    for (uint32_t i : indices) put32(out, i);
    if (!elements.empty()) {
        put32(out, 16);
        for (const El& el : elements) {
            put32(out, el.name);
            put32(out, el.index);
            out.insert(out.end(), {1, el.start, el.cols, el.e->kind, uint8_t(sig_comp(*el.e)), el.e->interp, 0, 0});
        }
    }
    if (in_vectors > 0 && out_vectors > 0) {
        auto scalars = [](const std::vector<SigElement>& els) {
            uint32_t m = 0;
            for (const auto& e : els)
                if (e.row) m = std::max(m, *e.row * 4 + uint32_t(uint8_t(e.col + e.cols)));
            return m;
        };
        const uint32_t ni = scalars(*p.inputs), no = scalars(*p.outputs);
        const uint32_t per = (out_vectors * 4 + 31) / 32;
        for (uint32_t i = 0; i < in_vectors * 4; ++i)
            for (uint32_t k = 0; k < per; ++k) {
                uint32_t bits = 0;
                if (i < ni) bits = std::min(no > 32 * k ? no - 32 * k : 0u, 32u);
                put32(out, bits == 32 ? UINT32_MAX : (1u << bits) - 1);
            }
    }
    return out;
}

std::vector<uint8_t> build(const std::vector<Part>& parts) {
    const size_t table = 0x20 + 4 * parts.size();
    size_t total = table;
    for (const Part& p : parts) total += 8 + p.data->size();
    std::vector<uint8_t> out;
    out.reserve(total);
    out.insert(out.end(), {'D', 'X', 'B', 'C'});
    out.insert(out.end(), 16, 0);
    out.insert(out.end(), {1, 0, 0, 0});
    put32(out, uint32_t(total));
    put32(out, uint32_t(parts.size()));
    size_t offset = table;
    for (const Part& p : parts) {
        put32(out, uint32_t(offset));
        offset += 8 + p.data->size();
    }
    for (const Part& p : parts) {
        out.insert(out.end(), p.fourcc, p.fourcc + 4);
        put32(out, uint32_t(p.data->size()));
        out.insert(out.end(), p.data->begin(), p.data->end());
    }
    const auto digest = hash(out.data() + 20, out.size() - 20);
    std::memcpy(out.data() + 4, digest.data(), 16);
    return out;
}

std::array<uint8_t, 16> hash(const uint8_t* data, size_t len) {
    const size_t left = len % 64;
    std::vector<uint8_t> tail;
    tail.reserve(128);
    if (left < 56) {
        put32(tail, uint32_t(len) << 3);
        tail.insert(tail.end(), data + len - left, data + len);
        tail.push_back(0x80);
        tail.resize(60, 0);
    } else {
        tail.insert(tail.end(), data + len - left, data + len);
        tail.push_back(0x80);
        tail.resize(64, 0);
        put32(tail, uint32_t(len) << 3);
        tail.resize(124, 0);
    }
    put32(tail, uint32_t(len) << 1 | 1);
    std::array<uint32_t, 4> state{0x6745'2301u, 0xefcd'ab89u, 0x98ba'dcfeu, 0x1032'5476u};
    for (size_t at = 0; at + 64 <= len - left; at += 64) md5_block(state, data + at);
    for (size_t at = 0; at + 64 <= tail.size(); at += 64) md5_block(state, tail.data() + at);
    std::array<uint8_t, 16> out{};
    for (int k = 0; k < 4; ++k) put32_at(out.data() + 4 * k, state[k]);
    return out;
}

}  // namespace vicious::shader::emit
