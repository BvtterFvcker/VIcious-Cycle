// Differential test of cpp/loader against the recorded answers
// (cache\tests\loader\prepare.txt):
//
// test_loader <prepare.txt> <game-dir.txt>
//
//   I <name> <len> <blake3>        a file of the game folder
//   R ok <prepared blake3> <original blake3> <chars> <dllchars> <imports>
//        <tls dir:callbacks | -> <sections> <rva:vsize:offset:fsize ...>
//   R pe <message> / R err <message>   the parse / the copy failed
//   M <at:value,...>               the next R is for the file with these bytes changed
//   T <rva> <len> <count> <blake3> TLS loads rewritten in an executable section
//                                  (at 0x140000000 + rva, thunks at 0x13fff0000)
//   K <index> <hex>                the 16 TLS thunks for an index
//
// The image's parse is test_pe's to check (cpp/pe): an `R ok` line gives the
// fields the copy needs, and an `R pe` line has nothing to copy.
#include "../home_path.h"
#include "bridge/loader.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "pipeline/hash.h"

namespace {

std::string hex(const uint8_t* b, size_t n) {
    static const char digits[] = "0123456789abcdef";
    std::string s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) {
        s += digits[b[i] >> 4];
        s += digits[b[i] & 15];
    }
    return s;
}

std::string blake3(const uint8_t* b, size_t n) {
    vicious::pipeline::Hasher h;
    h.update(b, n);
    const auto d = h.finish();
    return hex(d.data(), d.size());
}

bool read_file(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

std::vector<std::string> split(const std::string& s, char by) {
    std::vector<std::string> out;
    std::string part;
    std::istringstream in(s);
    while (std::getline(in, part, by)) out.push_back(part);
    return out;
}

uint64_t x(const std::string& s) { return std::stoull(s, nullptr, 16); }

struct Section {
    uint32_t rva, virtual_size, file_offset, file_size;
};
static_assert(sizeof(Section) == 16);

int failures = 0;
int checked = 0;

void fail(const std::string& what) {
    if (++failures <= 20) std::printf("FAIL %s\n", what.c_str());
}

// An `R ok` line against the C++ copy of `bytes`; the sections it lists
// into `sections`.
void check_ok(const std::vector<std::string>& w, const std::vector<uint8_t>& bytes, const std::string& where,
              std::vector<Section>& sections) {
    // R ok prepared original chars dllchars imports tls n secs...
    if (w.size() < 9) return fail(where + ": short R line");
    sections.clear();
    const size_t n = std::stoul(w[8]);
    if (w.size() != 9 + n) return fail(where + ": section count");
    for (size_t i = 0; i < n; ++i) {
        const auto f = split(w[9 + i], ':');
        sections.push_back({uint32_t(x(f[0])), uint32_t(x(f[1])), uint32_t(x(f[2])), uint32_t(x(f[3]))});
    }
    vicious_loader_image_t image{};
    image.characteristics = uint16_t(x(w[4]));
    image.dll_characteristics = uint16_t(x(w[5]));
    image.import_count = uint32_t(std::stoul(w[6]));
    if (w[7] != "-") {
        const auto t = split(w[7], ':');
        image.has_tls = 1;
        image.tls_directory_rva = uint32_t(x(t[0]));
        image.tls_callbacks_va = x(t[1]);
    }
    image.sections = sections.data();
    image.section_count = sections.size();
    image.section_stride = sizeof(Section);
    std::vector<uint8_t> out(bytes.size());
    uint8_t hash[32];
    const int r = vicious_loader_prepare(bytes.data(), bytes.size(), &image, out.data(), hash);
    ++checked;
    if (r != VICIOUS_LOADER_PREPARE_OK) return fail(where + ": prepare gave error " + std::to_string(r));
    if (blake3(out.data(), out.size()) != w[2]) fail(where + ": prepared bytes differ");
    if (hex(hash, 32) != w[3]) fail(where + ": original hash differs");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: test_loader <prepare.txt> <game-dir.txt>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    std::ifstream gd(argv[2]);
    std::string game;
    if (!in || !gd || !std::getline(gd, game)) {
        std::printf("no fixtures (%s) or game folder: skipped\n", argv[1]);
        return 77;
    }
    while (!game.empty() && (game.back() == '\r' || game.back() == ' ' || game.back() == '\n')) game.pop_back();
    while (!game.empty() && game.front() == ' ') game.erase(game.begin());
    game = home_expanded(game);

    std::vector<uint8_t> original, current;
    std::vector<Section> sections, original_sections;
    std::string name;
    bool mutated = false;
    int skipped_pe = 0;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto w = split(line, ' ');
        if (w.empty()) continue;
        const std::string where = name + (mutated ? " (changed)" : "");
        if (w[0] == "I") {
            name = w[1];
            mutated = false;
            if (!read_file(game + "\\" + name, original) || original.size() != std::stoull(w[2]) ||
                blake3(original.data(), original.size()) != w[3]) {
                std::printf("%s is missing or not the file the fixtures were written from: skipped\n", name.c_str());
                return 77;
            }
            current = original;
        } else if (w[0] == "M") {
            current = original;
            mutated = true;
            for (const auto& c : split(w[1], ',')) {
                const auto av = split(c, ':');
                current[std::stoul(av[0])] = uint8_t(std::stoul(av[1]));
            }
        } else if (w[0] == "R") {
            if (w[1] == "ok") {
                check_ok(w, current, where, sections);
                if (!mutated) original_sections = sections;
            } else if (w[1] == "pe") {
                ++skipped_pe;  // a parse failure: test_pe's
            } else {
                // A copy error the old body gave: the parse succeeded, so the
                // fields are unknown here; recorded runs have none.
                fail(where + ": an R err line, which this test cannot replay");
            }
        } else if (w[0] == "T") {
            const uint32_t rva = uint32_t(x(w[1]));
            const size_t len = size_t(x(w[2]));
            const Section* s = nullptr;
            for (const auto& c : original_sections)
                if (c.rva == rva) s = &c;
            if (!s || size_t(s->file_offset) + len > original.size()) {
                fail(name + ": T section " + w[1] + " not found");
                continue;
            }
            std::vector<uint8_t> code(original.begin() + s->file_offset, original.begin() + s->file_offset + len);
            const size_t count = vicious_loader_tls_patch(code.data(), code.size(), 0x140000000ull + rva, 0x13fff0000ull);
            ++checked;
            if (count != std::stoull(w[3]))
                fail(name + ": T " + w[1] + " patched " + std::to_string(count) + ", old " + w[3]);
            else if (blake3(code.data(), code.size()) != w[4])
                fail(name + ": T " + w[1] + " patched bytes differ");
        } else if (w[0] == "K") {
            uint8_t code[512];
            vicious_loader_tls_thunk_code(uint32_t(x(w[1])), code);
            ++checked;
            if (hex(code, sizeof code) != w[2]) fail("K " + w[1] + ": thunk bytes differ");
        }
    }
    std::printf("%d results checked, %d parse failures left to test_pe, %d failures\n", checked, skipped_pe, failures);
    return failures ? 1 : 0;
}
