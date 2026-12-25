// cpp/formats against the recorded answers for the same inputs.
//
// texture <texture.txt>: 6000 synthetic layout descriptions ("L" lines) and
// 3000 texture descriptions ("T"). For each, a FNV-1a 64 hash of everything
// the layout answers: its fields, bytes_from and offsets for every mip,
// tiled copies each way (random bytes from the line's seed) and the
// too-small refusals. The cases are regenerated here in the same order.
//
// bcpack <bcpack.txt> <bcpack-tables.bin> <game-dir.txt>: BCPack streams of
// the game's own files, as the decoded store names them, whole, cut short
// and with one byte changed, with both readings of the BC7 dictionary;
// table files that must be refused. The streams are the machine's own, so
// without them the test skips.
//
// gfx <gfx.txt>: 1500 movies (a hash of everything read from each), 1500
// shapes written from contours, and three headers.
//
// xma <xma.txt> <game-dir.txt>: XMA streams of the game's audio archive,
// decoded frame by frame as recorded, each also as the other channel count
// and with bytes changed. Without the archive the test skips.
#include "../home_path.h"
#include "bridge/formats.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void expect(bool ok, const std::string& what) {
    if (!ok) {
        if (failures < 30) std::printf("FAIL: %s\n", what.c_str());
        ++failures;
    }
}

struct Gen {
    uint64_t s;
    uint64_t next() {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    }
    uint64_t below(uint64_t n) { return next() % n; }
};

struct H {
    uint64_t h = 0xcbf29ce484222325ull;
    void bytes(const uint8_t* p, size_t n) {
        for (size_t i = 0; i < n; ++i) {
            h ^= p[i];
            h *= 0x100000001b3ull;
        }
    }
    void u(uint64_t v) {
        uint8_t b[8];
        std::memcpy(b, &v, 8);
        bytes(b, 8);
    }
};

std::string hex16(uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "%016llx", (unsigned long long)v);
    return b;
}

// ---- texture -------------------------------------------------------------------------------

struct Layout {
    vicious_tex_layout_t l{};
    vicious_tex_pattern_t p{};
    vicious_tex_view_t view() const {
        vicious_tex_view_t v{};
        v.layout = &l;
        v.pattern[0] = p.x;
        v.pattern[1] = p.y;
        v.pattern[2] = p.z;
        for (int k = 0; k < 3; ++k) v.pattern_len[k] = p.len[k];
        return v;
    }
};

void layout_fields(H& h, const Layout& lay) {
    const vicious_tex_layout_t& l = lay.l;
    for (uint32_t v : l.block) h.u(v);
    h.u(l.thick);
    h.u(l.slices);
    h.u(l.slice_size);
    h.u(l.size);
    h.u(l.alignment);
    h.u(l.first_tail_mip);
    h.u(l.mip_count);
    for (uint32_t i = 0; i < l.mip_count; ++i) {
        const vicious_tex_mip_t& m = l.mips[i];
        for (uint32_t v : {m.width, m.height, m.depth, m.pitch, m.rows, m.depth_pitch}) h.u(v);
        h.u(m.offset);
        if (m.tail) {
            h.u(1);
            h.u(m.tail_offset);
            h.u(m.tail_x);
            h.u(m.tail_y);
        } else {
            h.u(0);
        }
    }
    h.u(l.desc.swizzle == 0 || lay.p.len[0] != 0);
}

void fill(Gen& g, std::vector<uint8_t>& buf, size_t n) {
    for (size_t i = 0; i < n; ++i) buf[i] = uint8_t(g.next());
}

void exercise(H& h, const Layout& lay, Gen& g) {
    const vicious_tex_layout_t& l = lay.l;
    const vicious_tex_view_t v = lay.view();
    layout_fields(h, lay);
    const uint32_t mips = l.desc.mips;
    for (uint32_t i = 0; i <= mips; ++i) {
        h.u(vicious_tex_bytes_from(&v, i));
        h.u(i < l.mip_count ? l.mips[i].depth : 0);
    }
    const bool three_d = l.desc.dimension == VICIOUS_TEX_3D;
    for (uint32_t i = 0; i <= mips; ++i) {
        uint32_t w = 1, ht = 1, d = 1;
        if (i < l.mip_count) {
            w = l.mips[i].width;
            ht = l.mips[i].height;
            d = three_d ? l.mips[i].depth : l.slices;
        }
        for (uint32_t k = 0; k < 10; ++k) {
            uint32_t x = 0, y = 0, z = 0;
            switch (k) {
                case 0: break;
                case 1: x = w - 1, y = ht - 1, z = d - 1; break;
                case 2: x = w; break;
                case 3: y = ht; break;
                case 4: z = d; break;
                default:
                    x = uint32_t(g.below(w));
                    y = uint32_t(g.below(ht));
                    z = uint32_t(g.below(d));
            }
            uint64_t off = 0;
            const int r = vicious_tex_offset(&v, i, x, y, z, &off);
            if (r == 0) {
                h.u(0);
                h.u(off);
            } else {
                h.u(100 + uint64_t(r));
            }
        }
    }
    if (l.size > (4u << 20) || l.mip_count == 0) return;
    const size_t size = size_t(l.size);
    std::vector<uint8_t> tiled(size);
    fill(g, tiled, size);
    const uint32_t last = l.mip_count - 1;
    const uint32_t slices = three_d ? 1 : l.slices;
    const uint32_t cases[4][2] = {{0, 0}, {last, slices - 1}, {last / 2, slices / 2}, {0, slices}};
    for (const auto& c : cases) {
        const uint32_t mip = c[0], slice = c[1];
        if (mip >= l.mip_count) continue;
        const vicious_tex_mip_t& m = l.mips[mip];
        const size_t n = l.desc.element_bytes;
        const size_t row_pitch = size_t(m.width) * n + size_t(g.below(3)) * 16;
        const size_t depth_pitch = row_pitch * m.height + size_t(g.below(2)) * 64;
        const size_t need = (size_t(m.depth) - 1) * depth_pitch + (size_t(m.height) - 1) * row_pitch + m.width * n;
        std::vector<uint8_t> linear(need);
        auto walk = [&](const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_len, size_t rp, int detile) {
            return vicious_tex_walk(&v, src, src_len, dst, dst_len, mip, slice, rp, depth_pitch, detile);
        };
        int r = walk(tiled.data(), size, linear.data(), need, row_pitch, 1);
        if (r == 0) {
            h.u(0);
            h.bytes(linear.data(), need);
        } else {
            h.u(100 + uint64_t(r));
        }
        fill(g, linear, need);
        std::vector<uint8_t> back(size);
        r = walk(linear.data(), need, back.data(), size, row_pitch, 0);
        if (r == 0) {
            h.u(0);
            h.bytes(back.data(), size);
        } else {
            h.u(100 + uint64_t(r));
        }
        if (need > 0) h.u(uint64_t(walk(tiled.data(), size, linear.data(), need - 1, row_pitch, 1)));
        h.u(uint64_t(walk(tiled.data(), size - 1, linear.data(), need, row_pitch, 1)));
        h.u(uint64_t(walk(tiled.data(), size, linear.data(), need, row_pitch ? row_pitch - 1 : 0, 1)));
    }
}

constexpr uint32_t kSwizzles[20] = {0, 1, 2, 5, 6, 9, 10, 17, 18, 21, 22, 23, 24, 25, 26, 27, 3, 4, 13, 31};

uint32_t extent(Gen& g) {
    switch (g.below(10)) {
        case 0: return 1;
        case 1: return 0;
        case 2: return 16385;
        case 3: return 1u << g.below(14);
        case 4: case 5: case 6: return uint32_t(g.below(64)) + 1;
        default: return uint32_t(g.below(2048)) + 1;
    }
}

int textures(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("no %s\n", path.c_str());
        return 1;
    }
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    expect(lines.size() == 9000, "texture.txt has " + std::to_string(lines.size()) + " lines");
    Gen g{0x123456789abcdef1ull};
    size_t at = 0;
    for (uint32_t c = 0; c < 6000; ++c) {
        const uint32_t dim = uint32_t(g.below(3));
        const uint32_t swz = kSwizzles[g.below(20)];
        uint32_t w = extent(g);
        uint32_t ht = dim == 0 ? 1 : extent(g);
        uint32_t d = g.below(3) == 0 ? extent(g) : uint32_t(g.below(8)) + 1;
        if (c % 4 != 0) {
            w = std::min(w, 512u);
            ht = std::min(ht, 512u);
            d = std::min(d, 8u);
        }
        uint32_t mips;
        switch (g.below(6)) {
            case 0: mips = 1; break;
            case 1: mips = 0; break;
            case 2: mips = 17; break;
            default: mips = uint32_t(g.below(12)) + 1;
        }
        const uint64_t choices = g.below(10) == 0 ? 7 : 5;
        static constexpr uint32_t kEb[7] = {1, 2, 4, 8, 16, 3, 32};
        const uint32_t eb = kEb[g.below(choices)];
        const uint32_t block = g.below(3) == 0 ? 4 : (g.below(20) == 0 ? 2 : 1);
        static constexpr uint32_t kSamples[8] = {1, 1, 1, 2, 4, 8, 3, 16};
        const uint32_t samples = kSamples[g.below(8)];
        const uint64_t seed = g.next() | 1;
        vicious_tex_desc_t desc{dim, w, ht, d, mips, eb, block, samples, swz};
        H h;
        Layout lay;
        const int r = vicious_tex_layout_new(&desc, &lay.l, &lay.p);
        if (r == 0) {
            h.u(0);
            Gen lg{seed};
            exercise(h, lay, lg);
        } else {
            h.u(100 + uint64_t(r));
        }
        char want[160];
        std::snprintf(want, sizeof want, "L %u %u %u %u %u %u %u %u %u %llx %s", dim, w, ht, d, mips, eb, block, samples,
                      swz, (unsigned long long)seed, hex16(h.h).c_str());
        if (at < lines.size()) expect(lines[at] == want, "case " + std::to_string(c) + ": " + want + " vs " + lines[at]);
        ++at;
    }
    std::vector<vicious_tex_texture_t> scratch(1);
    for (uint32_t c = 0; c < 3000; ++c) {
        const uint32_t dim = uint32_t(g.below(3));
        const uint32_t swz = kSwizzles[g.below(20)];
        const uint32_t w = std::min(extent(g), 4096u);
        const uint32_t ht = dim == 0 ? 1 : std::min(extent(g), 4096u);
        const uint32_t d = dim == 2 ? uint32_t(g.below(16)) + 1 : uint32_t(g.below(6)) + 1;
        const uint32_t mips = g.below(2) == 0 ? 0 : uint32_t(g.below(14));
        const uint32_t format = uint32_t(g.below(135));
        static constexpr uint32_t kSamples[6] = {0, 1, 1, 2, 4, 8};
        const uint32_t samples = kSamples[g.below(6)];
        vicious_tex_texture_desc_t desc{dim, w, ht, d, mips, format, samples, swz};
        vicious_tex_texture_t& t = scratch[0];
        H h;
        const int r = vicious_tex_texture_new(&desc, &t);
        if (r == 0) {
            h.u(0);
            h.u(t.planes);
            for (uint32_t p = 0; p < t.planes; ++p) {
                h.u(t.offset[p]);
                h.u(t.stencil[p]);
                h.u(t.layout[p].desc.mips);
                h.u(t.layout[p].desc.element_bytes);
                h.u(t.layout[p].desc.block);
                h.u(t.layout[p].desc.samples);
                Layout lay;
                lay.l = t.layout[p];
                lay.p = t.pattern[p];
                layout_fields(h, lay);
            }
            h.u(t.size);
            h.u(t.alignment);
        } else {
            h.u(100 + uint64_t(r));
        }
        char want[160];
        std::snprintf(want, sizeof want, "T %u %u %u %u %u %u %u %u %s", dim, w, ht, d, mips, format, samples, swz,
                      hex16(h.h).c_str());
        if (at < lines.size()) expect(lines[at] == want, "texture " + std::to_string(c) + ": " + want + " vs " + lines[at]);
        ++at;
    }
    std::printf("texture: %zu cases, %d failures\n", at, failures);
    return failures ? 1 : 0;
}

// ---- BCPack --------------------------------------------------------------------------------

const char* kMessages[] = {"",
                           "table_file_has_the_wrong_size",
                           "a_model_has_an_empty_bucket",
                           "a_model_does_not_tile_65536",
                           "unsupported_BC_format",
                           "destination_is_not_a_whole_number_of_blocks",
                           "the_stream_ends_early_or_is_corrupt",
                           "unused_BC7_control_code",
                           "BC6H_mode_out_of_range",
                           "a_lane_does_not_end_where_its_run_began"};

std::string decode_once(uint8_t bc, const uint8_t* src, size_t len, size_t size, const vicious_bcpack_tables_t* t,
                        bool counting) {
    std::vector<uint8_t> dst(size);
    uint64_t counts[3] = {};
    const int r = vicious_bcpack_decode(bc, src, len, dst.data(), size, t, counting ? counts : nullptr);
    if (r != 0) return std::string("err ") + kMessages[r];
    H h;
    h.bytes(dst.data(), size);
    return "ok " + hex16(h.h);
}

// Decoded with the AVX2 lanes and the fast BC7 blocks and with the plain ones
// (which count): the two must give the same (on a CPU without AVX2 both are
// the plain ones).
size_t avx2_streams = 0, refused_for_ends = 0;
std::string decode_result(uint8_t bc, const uint8_t* src, size_t len, size_t size, const vicious_bcpack_tables_t* t) {
    const int avx2 = vicious_bcpack_avx2(-1);
    const std::string got = decode_once(bc, src, len, size, t, false);
    vicious_bcpack_avx2(0);
    const std::string scalar = decode_once(bc, src, len, size, t, true);
    vicious_bcpack_avx2(avx2);
    avx2_streams += avx2 ? 1 : 0;
    expect(got == scalar, "AVX2 lanes " + got + " vs scalar lanes " + scalar);
    return got;
}

// `n` bytes at `offset` of the file (the game's packs are large: only the stream is read).
bool read_range(const std::string& path, size_t offset, size_t n, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    f.seekg(std::streamoff(offset));
    out.resize(n);
    f.read(reinterpret_cast<char*>(out.data()), std::streamsize(n));
    return size_t(f.gcount()) == n;
}

std::vector<uint8_t> read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int streams(const std::string& fixture, const std::string& tables_path, const std::string& game_dir_file) {
    std::ifstream in(fixture);
    std::ifstream gd(game_dir_file);
    std::string game;
    if (!in || !gd || !std::getline(gd, game)) {
        std::printf("no fixtures (%s) or game folder: skipped\n", fixture.c_str());
        return 77;
    }
    while (!game.empty() && (game.back() == '\r' || game.back() == ' ' || game.back() == '\n')) game.pop_back();
    while (!game.empty() && game.front() == ' ') game.erase(game.begin());
    game = home_expanded(game);
    const std::vector<uint8_t> base = read_file(tables_path);
    vicious_bcpack_tables_t* tables[2] = {};
    for (int fx = 0; fx < 2; ++fx) {
        const int r = vicious_bcpack_tables_new(base.data(), base.size(), fx, &tables[fx]);
        expect(r == 0, "the tables do not parse");
        if (r) return 1;
    }
    size_t checks = 0;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream s(line);
        std::string tag;
        s >> tag;
        ++checks;
        if (tag == "D") {
            size_t d0, a0, d1, a1;
            vicious_bcpack_bc7_differing(tables[0], &d0, &a0);
            vicious_bcpack_bc7_differing(tables[1], &d1, &a1);
            const std::string got = "D " + std::to_string(d0) + " " + std::to_string(a0) + " " + std::to_string(d1) +
                                    " " + std::to_string(a1);
            expect(got == line, got + " vs " + line);
        } else if (tag == "P") {
            std::string name;
            s >> name;
            std::vector<uint8_t> bytes = base;
            if (name == "short") {
                bytes.pop_back();
            } else if (name == "empty") {
                bytes[0] = bytes[1] = 0;
            } else {
                bytes[2] = uint8_t(bytes[2] + 1);
            }
            vicious_bcpack_tables_t* t = nullptr;
            const int r = vicious_bcpack_tables_new(bytes.data(), bytes.size(), 0, &t);
            vicious_bcpack_tables_free(t);
            const std::string got = "P " + name + " " + (r == 0 ? std::string("ok") : "err " + std::string(kMessages[r]));
            expect(got == line, got + " vs " + line);
        } else if (tag == "S") {
            unsigned bc, fx;
            std::string roff_hex, rel, cut, mpos, mval;
            size_t ssz, size;
            s >> bc >> fx >> roff_hex >> ssz >> size >> rel >> cut >> mpos >> mval;
            std::string want;
            std::getline(s >> std::ws, want);
            const size_t roff = std::stoull(roff_hex, nullptr, 16);
            std::vector<uint8_t> src;
            if (!read_range(game + "\\" + rel, roff, ssz, src)) {
                std::printf("missing %s at %s: skipped\n", rel.c_str(), roff_hex.c_str());
                return 77;
            }
            size_t len = src.size();
            if (cut != "-") len = std::stoull(cut);
            if (mpos != "-") src[std::stoull(mpos)] = uint8_t(std::stoul(mval));
            const std::string got = decode_result(uint8_t(bc), src.data(), len, size, tables[fx]);
            // The recorded answers know no lanes' ends: a stream with a byte
            // changed, or one for more blocks than are asked for, may be
            // refused for them. A whole one never is.
            const bool whole = cut == "-" && mpos == "-" && size > 16;
            const bool ends = got == std::string("err ") + kMessages[VICIOUS_BCPACK_ENDS_WRONG];
            if (ends && !whole) {
                ++refused_for_ends;
                continue;
            }
            // (nor does it matter which fault a damaged one is refused for)
            if (!whole && got.starts_with("err ")) continue;
            expect(got == want, line.substr(0, line.size() - want.size()) + ": " + got + " vs " + want);
        } else if (tag == "X") {
            unsigned bc;
            s >> bc;
            std::string want;
            std::getline(s >> std::ws, want);
            const uint8_t src[64] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                                     1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                                     1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
            const std::string got = decode_result(uint8_t(bc), src, 64, 64, tables[0]);
            expect(got == want, "format " + std::to_string(bc) + ": " + got + " vs " + want);
        } else {
            --checks;
        }
    }
    for (auto* t : tables) vicious_bcpack_tables_free(t);
    std::printf("bcpack: %zu results (%zu also through the AVX2 lanes), %zu damaged ones seen by the lanes' ends, %d failures\n",
                checks, avx2_streams, refused_for_ends, failures);
    return failures ? 1 : 0;
}

// ---- gfx -----------------------------------------------------------------------------------

std::string hexs(const uint8_t* b, size_t n) {
    if (n == 0) return "-";
    std::string s;
    char t[4];
    for (size_t i = 0; i < n; ++i) {
        std::snprintf(t, sizeof t, "%02x", b[i]);
        s += t;
    }
    return s;
}

std::vector<uint8_t> unhex(const std::string& h) {
    std::vector<uint8_t> b;
    if (h == "-") return b;
    for (size_t i = 0; i + 1 < h.size(); i += 2) b.push_back(uint8_t(std::stoul(h.substr(i, 2), nullptr, 16)));
    return b;
}

uint64_t fnv(const uint8_t* p, size_t n) {
    H h;
    h.bytes(p, n);
    return h.h;
}

std::vector<uint8_t> take(vicious_formats_blob_t b) {
    std::vector<uint8_t> v(b.data, b.data + b.len);
    vicious_formats_free(b);
    return v;
}

uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint64_t le64(const uint8_t* p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}

// One placement as the fixture writes it.
std::string placed(const uint8_t* p) {
    const uint16_t kind = le16(p + 6);
    const uint16_t ch = kind <= VICIOUS_GFX_REPLACE ? le16(p + 4) : 0;
    return "p " + std::to_string(le16(p)) + " " + std::to_string(le16(p + 2)) + " " + std::to_string(kind) + " " +
           std::to_string(ch) + ";";
}

std::vector<uint8_t> shape_body(uint16_t id, const uint8_t rgba[4], const std::vector<vicious_gfx_contour_t>& cs,
                                bool& ok) {
    vicious_formats_blob_t b{};
    ok = vicious_gfx_shape(id, rgba, cs.data(), cs.size(), &b) != 0;
    return ok ? take(b) : std::vector<uint8_t>();
}

uint64_t replaced(const vicious_gfx_movie_t* m, const std::vector<std::vector<uint8_t>>& bodies, bool& ok) {
    std::vector<vicious_gfx_body_t> raw;
    for (const auto& b : bodies) raw.push_back({le16(b.data()), b.data(), b.size()});
    vicious_formats_blob_t out{};
    ok = vicious_gfx_replace_shapes(m, raw.data(), raw.size(), &out) != 0;
    if (!ok) return 0;
    const auto v = take(out);
    return fnv(v.data(), v.size());
}

// What the fixture's dump() writes for a movie.
std::string dump(const std::vector<uint8_t>& bytes) {
    vicious_gfx_movie_t* m = vicious_gfx_movie_parse(bytes.data(), bytes.size());
    if (!m) return "none";
    std::string s;
    const size_t n = vicious_gfx_shape_counts(m, nullptr, nullptr, 0);
    std::vector<uint16_t> ids(n);
    std::vector<size_t> counts(n);
    vicious_gfx_shape_counts(m, ids.data(), counts.data(), n);
    std::vector<std::pair<uint16_t, size_t>> sorted;
    for (size_t i = 0; i < n; ++i) sorted.push_back({ids[i], counts[i]});
    std::sort(sorted.begin(), sorted.end());
    for (auto& [id, c] : sorted) s += "c " + std::to_string(id) + " " + std::to_string(c) + ";";
    std::vector<uint16_t> probe;
    for (auto& e : sorted) probe.push_back(e.first);
    probe.insert(probe.end(), {0, 7, 0xFFFF});
    for (uint16_t id : probe) {
        vicious_gfx_look_t l{};
        if (vicious_gfx_shape_look(m, id, &l))
            s += "l " + std::to_string(id) + " " + std::to_string(l.low_x) + " " + std::to_string(l.low_y) + " " +
                 std::to_string(l.high_x) + " " + std::to_string(l.high_y) + " " +
                 (l.has_rgba ? hexs(l.rgba, 4) : std::string("-")) + ";";
        else
            s += "l " + std::to_string(id) + " -;";
    }
    s += "b " + std::to_string(vicious_gfx_defines_buttons(m) ? 1 : 0) + ";";
    vicious_formats_blob_t b{};
    if (vicious_gfx_timeline(m, &b)) {
        const auto t = take(b);
        for (size_t i = 0; i + 8 <= t.size(); i += 8) s += placed(&t[i]);
    } else {
        s += "t-;";
    }
    b = {};
    if (vicious_gfx_sprites(m, &b)) {
        const auto t = take(b);
        for (size_t at = 0; at + 6 <= t.size();) {
            uint32_t count;
            std::memcpy(&count, &t[at + 2], 4);
            s += "s " + std::to_string(le16(&t[at])) + " " + std::to_string(count) + ";";
            at += 6;
            for (uint32_t k = 0; k < count && at + 8 <= t.size(); ++k, at += 8) s += placed(&t[at]);
        }
    } else {
        s += "s-;";
    }
    b = {};
    if (vicious_gfx_classes(m, &b)) {
        const auto t = take(b);
        for (size_t at = 0; at + 18 <= t.size(); at += 18)
            s += "k " + std::to_string(le16(&t[at])) + " " +
                 hexs(bytes.data() + le64(&t[at + 2]), size_t(le64(&t[at + 10]))) + ";";
    } else {
        s += "k-;";
    }
    std::vector<std::vector<uint8_t>> bodies;
    for (size_t i = 0; i < sorted.size(); i += 2) {
        const uint16_t id = sorted[i].first;
        const uint8_t rgba[4] = {uint8_t(id), 1, 2, 3};
        bool ok;
        auto body = shape_body(id, rgba, {}, ok);
        if (ok) bodies.push_back(body);
    }
    auto twice = bodies;
    if (!bodies.empty()) twice.push_back(bodies.front());
    const uint8_t zero[4] = {};
    bool ok;
    const std::vector<std::vector<uint8_t>> missing = {shape_body(0xFFFE, zero, {}, ok)};
    using Set = const std::vector<std::vector<uint8_t>>*;
    for (Set set : {Set(&bodies), Set(&twice), Set(&missing)}) {
        const uint64_t h = replaced(m, *set, ok);
        s += ok ? "r " + hex16(h) + ";" : std::string("r-;");
    }
    vicious_gfx_movie_free(m);
    return s;
}

// The body bytes after the id, as the fixture took them out of a one-shape movie.
std::string body_hex(const std::vector<uint8_t>& body) {
    std::vector<uint8_t> m = {'G', 'F', 'X', 0x0b, 0, 0, 0, 0, 0, 0, 30, 1, 0};
    const uint16_t id = le16(body.data());
    constexpr uint16_t kHeader = (32 << 6) | 2;  // DefineShape3, 2 bytes
    m.insert(m.end(), {uint8_t(kHeader & 0xFF), uint8_t(kHeader >> 8), uint8_t(id & 0xFF), uint8_t(id >> 8), 0, 0});
    const uint32_t len = uint32_t(m.size());
    std::memcpy(&m[4], &len, 4);
    vicious_gfx_movie_t* movie = vicious_gfx_movie_parse(m.data(), m.size());
    if (!movie) return "parse failed";
    vicious_gfx_body_t raw{id, body.data(), body.size()};
    vicious_formats_blob_t out{};
    const int r = vicious_gfx_replace_shapes(movie, &raw, 1, &out);
    vicious_gfx_movie_free(movie);
    if (!r) return "replace failed";
    const auto v = take(out);
    return hexs(v.data() + 19, v.size() - 21);
}

int movies(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("no fixtures (%s)\n", path.c_str());
        return 1;
    }
    size_t checks = 0;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream s(line);
        std::string tag;
        s >> tag;
        ++checks;
        if (tag == "G") {
            std::string mh, want;
            s >> mh >> want;
            const std::string d = dump(unhex(mh));
            const std::string got = hex16(fnv(reinterpret_cast<const uint8_t*>(d.data()), d.size()));
            expect(got == want, "movie " + mh.substr(0, 40) + ": " + d);
        } else if (tag == "H") {
            unsigned id;
            std::string rgba_hex;
            size_t n;
            s >> id >> rgba_hex >> n;
            std::vector<std::vector<vicious_gfx_edge_t>> edges(n);
            std::vector<vicious_gfx_contour_t> cs(n);
            for (size_t c = 0; c < n; ++c) {
                size_t ne;
                s >> cs[c].x >> cs[c].y >> ne;
                for (size_t e = 0; e < ne; ++e) {
                    vicious_gfx_edge_t ed{};
                    s >> ed.curve;
                    if (ed.curve) {
                        s >> ed.cx >> ed.cy >> ed.x >> ed.y;
                    } else {
                        s >> ed.x >> ed.y;
                        ed.cx = ed.x;
                        ed.cy = ed.y;
                    }
                    edges[c].push_back(ed);
                }
            }
            for (size_t c = 0; c < n; ++c) {
                cs[c].edges = edges[c].data();
                cs[c].count = edges[c].size();
            }
            std::string eq, want;
            s >> eq >> want;
            const auto rgba = unhex(rgba_hex);
            bool ok;
            const auto body = shape_body(uint16_t(id), rgba.data(), cs, ok);
            const std::string got = ok ? body_hex(body) : "none";
            expect(got == want, "shape " + std::to_string(id) + ": " + got.substr(0, 60) + " vs " + want.substr(0, 60));
        } else if (tag == "N") {
            std::string hh, want;
            size_t len;
            s >> hh >> len >> want;
            const auto h = unhex(hh);
            const std::string got = vicious_gfx_names_movie(h.data(), len) ? "1" : "0";
            expect(got == want, "header " + hh + " " + std::to_string(len));
        } else {
            --checks;
        }
    }
    std::printf("gfx: %zu results, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

// ---- xma -----------------------------------------------------------------------------------

const char* const kXmaMessages[13] = {"",
                                      "frame overread",
                                      "channel longer than a frame",
                                      "tile header",
                                      "channel transform bit",
                                      "channel transform type",
                                      "vector coefficients",
                                      "run level coefficients",
                                      "scale factor run",
                                      "no channel in subframe",
                                      "reserved bit",
                                      "vector coefficient count",
                                      "subframe overread"};

// The fixture's walk(): one line per frame, then the flush.
void walk(std::vector<std::string>& out, const std::string& tag, const std::vector<uint8_t>& buf, size_t channels,
          uint32_t rate) {
    vicious_xma_decoder_t* d = vicious_xma_decoder_new(channels, rate);
    vicious_xma_packet_t p{};
    size_t at = vicious_xma_packet(buf.data(), buf.size(), 0, &p) ? 32 + p.first_frame_bit : 32;
    for (int i = 0; i < 48; ++i) {
        vicious_xma_frame_t f{};
        vicious_formats_blob_t b{};
        if (!vicious_xma_read_frame(buf.data(), buf.size(), at, &f, &b)) {
            out.push_back(tag + " " + std::to_string(i) + " " + std::to_string(at) + " -");
            break;
        }
        const auto data = take(b);
        std::vector<int16_t> pcm(VICIOUS_XMA_FRAME_SAMPLES * channels);
        const int r = vicious_xma_decode(d, data.data(), data.size(), f.bits, pcm.data());
        std::string res = r == 0 ? "ok" : (r < 16 ? kXmaMessages[r] : "unknown error");
        std::replace(res.begin(), res.end(), ' ', '_');
        out.push_back(tag + " " + std::to_string(i) + " " + std::to_string(at) + " " + std::to_string(f.bits) + " " +
                      hex16(fnv(data.data(), data.size())) + " " + (f.has_next ? std::to_string(f.next) : "-") +
                      " " + res + " " +
                      hex16(fnv(reinterpret_cast<const uint8_t*>(pcm.data()), pcm.size() * 2)));
        if (i == 20) vicious_xma_decoder_reset(d);
        if (!f.has_next) break;
        at = f.next;
    }
    std::vector<int16_t> tail(VICIOUS_XMA_FRAME_SAMPLES / 2 * channels);
    vicious_xma_flush(d, tail.data());
    out.push_back(tag + " flush " + std::to_string(vicious_xma_decoder_channels(d)) + " " +
                  hex16(fnv(reinterpret_cast<const uint8_t*>(tail.data()), tail.size() * 2)));
    vicious_xma_decoder_free(d);
}

// A frame over two packets whose tail and padding fill the second, a third in
// which none begins either, another stream's, then one with a frame: the next
// frame is that one's.
void empty_packets() {
    constexpr size_t PACKET = 2048;
    std::vector<uint8_t> data(5 * PACKET);
    const auto head = [&](size_t index, uint32_t frames, uint32_t first, uint32_t skip) {
        const uint32_t h = frames << 26 | first << 11 | skip;
        for (int b = 0; b < 4; ++b) data[index * PACKET + size_t(b)] = uint8_t(h >> (24 - 8 * b));
    };
    head(0, 1, 0, 0);
    head(1, 0, 0x7fff, 0);
    head(2, 0, 0x7fff, 1);
    head(3, 3, 7, 0);
    head(4, 1, 100, 0);
    const uint32_t bits = 20000;  // (the frame's length, 15 bits)
    data[4] = uint8_t(bits >> 7);
    data[5] = uint8_t(bits << 1 & 0xFF);
    constexpr size_t WANT = 4 * PACKET * 8 + 32 + 100;
    vicious_xma_frame_t f{};
    vicious_formats_blob_t b{};
    const bool read = vicious_xma_read_frame(data.data(), data.size(), 32, &f, &b) != 0;
    if (read) take(b);
    expect(read && f.has_next && f.next == WANT, "the frame past packets in which none begins");
    size_t first = 0;
    expect(vicious_xma_first_frame(data.data() + PACKET, data.size() - PACKET, &first) && first == WANT - PACKET * 8,
           "an input that starts with packets in which none begins");
    expect(!vicious_xma_first_frame(data.data() + PACKET, PACKET, &first), "an input in which none begins");
}

int audio(const std::string& fixture, const std::string& game_dir_file) {
    empty_packets();
    std::ifstream in(fixture);
    std::ifstream gd(game_dir_file);
    std::string game;
    if (!in || !gd || !std::getline(gd, game)) {
        std::printf("no fixtures (%s) or game folder: skipped\n", fixture.c_str());
        return 77;
    }
    while (!game.empty() && (game.back() == '\r' || game.back() == ' ' || game.back() == '\n')) game.pop_back();
    while (!game.empty() && game.front() == ' ') game.erase(game.begin());
    game = home_expanded(game);
    const std::string rpf = game + "\\audio.rpf";
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    std::vector<std::string> got;
    std::vector<uint8_t> slice;
    size_t channels = 0;
    uint32_t rate = 0;
    for (const auto& line : lines) {
        std::istringstream s(line);
        std::string tag;
        s >> tag;
        if (tag == "S") {
            std::string off;
            s >> off >> channels >> rate;
            if (!read_range(rpf, std::stoull(off, nullptr, 16), 65536, slice)) {
                std::printf("missing audio.rpf at %s: skipped\n", off.c_str());
                return 77;
            }
            got.push_back(line);
            walk(got, "F", slice, channels, rate);
        } else if (tag == "O") {
            got.push_back(line);
            walk(got, "f", slice, 3 - channels, rate);
        } else if (tag == "M") {
            std::string list;
            s >> list;
            auto m = slice;
            if (list != "-") {
                std::istringstream l(list);
                for (std::string c; std::getline(l, c, ',');) {
                    const size_t colon = c.find(':');
                    m[std::stoull(c.substr(0, colon))] = uint8_t(std::stoul(c.substr(colon + 1)));
                }
            }
            got.push_back(line);
            walk(got, "m", m, channels, rate);
        }
    }
    const std::vector<uint8_t> zero(4096);
    vicious_xma_frame_t f{};
    vicious_formats_blob_t b{};
    if (vicious_xma_read_frame(zero.data(), zero.size(), 32, &f, &b)) {
        take(b);
        got.push_back("Z " + std::to_string(f.bits));
    } else {
        got.push_back("Z -");
    }
    vicious_xma_packet_t p{};
    got.push_back(std::string("P ") + (vicious_xma_packet(zero.data(), zero.size(), 5, &p) ? "some" : "-"));
    expect(got.size() == lines.size(), "line count " + std::to_string(got.size()) + " vs " + std::to_string(lines.size()));
    for (size_t i = 0; i < std::min(got.size(), lines.size()); ++i)
        expect(got[i] == lines[i], "line " + std::to_string(i + 1) + ": " + got[i] + " vs " + lines[i]);
    std::printf("xma: %zu lines, %d failures\n", lines.size(), failures);
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 3 && std::strcmp(argv[1], "texture") == 0) return textures(argv[2]);
    if (argc >= 5 && std::strcmp(argv[1], "bcpack") == 0) return streams(argv[2], argv[3], argv[4]);
    if (argc >= 3 && std::strcmp(argv[1], "gfx") == 0) return movies(argv[2]);
    if (argc >= 4 && std::strcmp(argv[1], "xma") == 0) return audio(argv[2], argv[3]);
    std::printf(
        "usage: test_formats texture <texture.txt> | bcpack <bcpack.txt> <tables> <game-dir.txt> | gfx <gfx.txt> | "
        "xma <xma.txt> <game-dir.txt>\n");
    return 2;
}
