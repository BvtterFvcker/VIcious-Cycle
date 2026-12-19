// cpp/game against the recorded answers (cache\tests\game\sgd5.txt): every
// SGD5 record of the game's shader archive and of the title exe, found and
// unpacked.
//
// test_game <sgd5.txt> <game-dir.txt>
//
//   F <file> <size> <is_sgd5>
//   R <offset> <kind> <name|-> <packed at> <packed len> <unpacked size> <fnv of the unpacked bytes|->
#include "../home_path.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "bridge/game.h"
#include "game/settings.h"

namespace {

int failures = 0;
size_t checked = 0;

void fail(const std::string& what) {
    if (++failures <= 30) std::printf("FAIL %s\n", what.c_str());
}

uint64_t fnv(const uint8_t* p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 0x100000001b3ull;
    }
    return h;
}

std::string line_of(const std::vector<uint8_t>& file, const vicious_game_sgd5_record& r) {
    std::vector<uint8_t> out;
    auto grow = [](void* context, size_t size) -> uint8_t* {
        auto* v = static_cast<std::vector<uint8_t>*>(context);
        v->resize(size);
        return v->data();
    };
    const bool ok = vicious_game_sgd5_unpack(file.data() + r.packed_at, r.packed_len, r.unpacked_size, grow, &out) != 0;
    char hash[32] = "-";
    if (ok) std::snprintf(hash, sizeof hash, "%016llx", (unsigned long long)fnv(out.data(), out.size()));
    std::string name = r.has_name ? std::string(reinterpret_cast<const char*>(file.data() + r.name_at), r.name_len) : "-";
    std::ostringstream s;
    s << "R " << r.offset << ' ' << unsigned(r.kind) << ' ' << name << ' ' << r.packed_at << ' ' << r.packed_len << ' '
      << r.unpacked_size << ' ' << hash;
    return s.str();
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    std::ifstream want_file(argv[1]);
    std::ifstream dir_file(argv[2]);
    if (!want_file || !dir_file) {
        std::printf("skipped: no fixture or no game folder\n");
        return 77;
    }
    std::string game;
    std::getline(dir_file, game);
    while (!game.empty() && (game.back() == '\r' || game.back() == ' ')) game.pop_back();
    game = home_expanded(game);

    // The settings helpers: a size round-trips, the launch-only option has its variable.
    namespace st = vicious::game::settings;
    if (st::size_of(st::size(3840, 2160)) != std::pair<uint32_t, uint32_t>{3840, 2160}) fail("size round trip");
    for (const auto& s : st::all())
        if (st::at_launch(s) && !s.env.some) fail("launch option without a variable: " + std::string(st::text(s.key)));
    ++checked;

    std::vector<std::string> want;
    for (std::string l; std::getline(want_file, l);) want.push_back(l);
    std::vector<std::string> got;
    for (const char* name : {"shaders.rpf", "game_scarlett_master.exe"}) {
        std::ifstream in(game + "\\" + name, std::ios::binary);
        if (!in) {
            std::printf("skipped: no %s\n", name);
            return 77;
        }
        std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        got.push_back(std::string("F ") + name + ' ' + std::to_string(file.size()) + ' ' +
                      std::to_string(vicious_game_is_sgd5(file.data(), file.size())));
        struct Ctx {
            const std::vector<uint8_t>* file;
            std::vector<std::string>* got;
            vicious_game_sgd5_record first{};
            bool have = false;
        } ctx{&file, &got};
        vicious_game_sgd5_records(
            file.data(), file.size(),
            [](void* context, const vicious_game_sgd5_record* r) {
                auto* c = static_cast<Ctx*>(context);
                c->got->push_back(line_of(*c->file, *r));
                if (!c->have && r->unpacked_size > 0 && c->got->back().back() != '-') {
                    c->first = *r;
                    c->have = true;
                }
            },
            &ctx);
        // A record needs exactly its size: one byte short or over, or its
        // stream cut in half, is refused.
        if (ctx.have) {
            const auto& r = ctx.first;
            auto unpacks = [&](size_t len, size_t size) {
                std::vector<uint8_t> out;
                auto grow = [](void* context, size_t n) -> uint8_t* {
                    auto* v = static_cast<std::vector<uint8_t>*>(context);
                    v->resize(n);
                    return v->data();
                };
                return vicious_game_sgd5_unpack(file.data() + r.packed_at, len, size, grow, &out) != 0;
            };
            const std::string at = std::string(name) + " record at " + std::to_string(r.offset);
            if (!unpacks(r.packed_len, r.unpacked_size)) fail(at + ": not unpacked");
            if (unpacks(r.packed_len, r.unpacked_size - 1)) fail(at + ": one byte short accepted");
            if (unpacks(r.packed_len, r.unpacked_size + 1)) fail(at + ": one byte over accepted");
            if (unpacks(r.packed_len / 2, r.unpacked_size)) fail(at + ": cut stream accepted");
            ++checked;
        }
    }
    if (got.size() != want.size()) fail("line count " + std::to_string(got.size()) + " vs " + std::to_string(want.size()));
    for (size_t i = 0; i < got.size() && i < want.size(); ++i) {
        ++checked;
        if (got[i] != want[i]) fail("line " + std::to_string(i + 1) + ": " + got[i] + " / " + want[i]);
    }
    std::printf("%zu checked, %d failed\n", checked, failures);
    return failures ? 1 : 0;
}
