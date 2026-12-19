// cpp/pipeline against the recorded keys for the same inputs
// (keys.txt: id, version, input length, key; one line each), then a write
// through the cache's publish.
#include "bridge/pipeline.h"
#include "pipeline/hash.h"

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string hex_of(const uint8_t key[32]) {
    char out[64];
    vicious_pipeline_hex(key, out);
    return std::string(out, 64);
}

// The inputs keys.txt was made with: byte i is (i * 31 + 7) mod 251.
std::vector<uint8_t> input_of(size_t n) {
    std::vector<uint8_t> v(n);
    for (size_t i = 0; i < n; ++i) v[i] = uint8_t((i * 31 + 7) % 251);
    return v;
}

int failures = 0;

void expect(bool ok, const std::string& what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what.c_str());
        ++failures;
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: test_pipeline <keys.txt>\n");
        return 2;
    }

    // The published value for an empty input, with no prefix.
    {
        vicious::pipeline::Hasher h;
        auto k = h.finish();
        expect(hex_of(k.data()) == "af1349b9f5f9a1a6a0404dea36dcc9499bcb25c9adc112b7cc9a93cae41f3262", "empty input");
    }

    std::ifstream file(argv[1], std::ios::binary);
    if (!file) {
        std::printf("FAIL: cannot open %s\n", argv[1]);
        return 1;
    }
    std::string line;
    int cases = 0;
    while (std::getline(file, line)) {
        if (line.empty()) continue;
        std::vector<std::string> f;
        std::stringstream ss(line);
        for (std::string part; std::getline(ss, part, '\t');) f.push_back(part);
        if (f.size() != 4) {
            expect(false, "bad line: " + line);
            continue;
        }
        const uint32_t version = uint32_t(std::stoul(f[1]));
        const auto input = input_of(std::stoull(f[2]));
        uint8_t key[32];
        vicious_pipeline_cache_key(reinterpret_cast<const uint8_t*>(f[0].data()), f[0].size(), version, input.data(),
                                   input.size(), key);
        expect(hex_of(key) == f[3], "key for id '" + f[0] + "' v" + f[1] + " len " + f[2]);
        ++cases;
    }
    expect(cases > 0, "keys.txt has no cases");

    // Fed in uneven pieces, the same key as in one piece.
    {
        const auto input = input_of(70000);
        vicious::pipeline::Hasher whole, pieces;
        whole.update(input.data(), input.size());
        size_t at = 0, step = 1;
        while (at < input.size()) {
            size_t n = std::min(step, input.size() - at);
            pieces.update(input.data() + at, n);
            at += n;
            step = step * 3 + 1;
        }
        expect(whole.finish() == pieces.finish(), "pieces");
    }

    // Eight chunks at a time (AVX2) against one block at a time: sizes
    // around the batch edges, after a lead that starts the input anywhere
    // in a chunk (a cache key's id and version come first).
    {
        const auto input = input_of(310000);
        const size_t leads[] = {0, 1, 5, 63, 64, 1000, 1023, 1024, 4097};
        const size_t sizes[] = {0, 1, 1024, 8191, 8192, 8193, 9216, 9217, 16384, 16385, 17409, 24577,
                                65536, 65537, 102400, 131073, 300000};
        int compared = 0;
        for (size_t lead : leads) {
            for (size_t n : sizes) {
                auto hash_with = [&](bool wide) {
                    vicious::pipeline::hash_wide(wide);
                    vicious::pipeline::Hasher h;
                    h.update(input.data(), lead);
                    h.update(input.data() + lead, n);
                    return h.finish();
                };
                expect(hash_with(true) == hash_with(false),
                       "eight at a time, lead " + std::to_string(lead) + " size " + std::to_string(n));
                ++compared;
            }
        }
        const bool wide = vicious::pipeline::hash_wide(true);
        std::printf("eight chunks at a time: %s, %d inputs compared with one block at a time\n",
                    wide ? "on (AVX2)" : "off (no AVX2: not exercised)", compared);
    }

    // Publish: folder made, bytes whole under the final name, no temporary left.
    {
        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        const auto dir = std::filesystem::path(tmp) / (L"vicious-test-" + std::to_wstring(GetCurrentProcessId()));
        const auto target = dir / L"ab" / L"cdef";
        const auto data = input_of(5000);
        for (int round = 0; round < 2; ++round) {
            const std::wstring p = target.wstring();
            uint32_t err = vicious_pipeline_publish(reinterpret_cast<const uint16_t*>(p.data()), p.size(), data.data(),
                                                    data.size());
            expect(err == 0, "publish returned " + std::to_string(err));
        }
        std::ifstream back(target, std::ios::binary);
        std::vector<uint8_t> got((std::istreambuf_iterator<char>(back)), std::istreambuf_iterator<char>());
        back.close();
        expect(got == data, "published bytes");
        size_t entries = 0;
        for (auto& e : std::filesystem::directory_iterator(target.parent_path())) {
            (void)e;
            ++entries;
        }
        expect(entries == 1, "temporary file left behind");
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }

    std::printf("%d keys checked, %d failures\n", cases, failures);
    return failures == 0 ? 0 : 1;
}
