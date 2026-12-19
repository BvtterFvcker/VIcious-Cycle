// Shader containers in files (sources.h).
#include "tools/sources.h"

#include <cstdlib>
#include <cstring>
#include <fstream>

#include "bridge/game.h"
#include "shader/dxbc/dxbc.h"

namespace vicious::tools {

namespace fs = std::filesystem;

std::string hex(uint64_t n) {
    static const char digits[] = "0123456789abcdef";
    std::string s;
    do {
        s.insert(s.begin(), digits[n & 15]);
        n >>= 4;
    } while (n != 0);
    return "0x" + s;
}

std::optional<std::vector<uint8_t>> Source::bytes() const {
    if (!packed) return std::vector<uint8_t>(data.begin(), data.end());
    std::vector<uint8_t> out;
    const auto grow = [](void* context, size_t size) -> uint8_t* {
        auto* v = static_cast<std::vector<uint8_t>*>(context);
        v->resize(size);
        return v->data();
    };
    if (vicious_game_sgd5_unpack(data.data(), data.size(), unpacked_size, grow, &out) == 0) return std::nullopt;
    return out;
}

std::string Source::label() const {
    if (!packed) return "@" + hex(offset);
    return "@" + hex(offset) + " " + name.value_or("?");
}

std::vector<Source> sources(std::span<const uint8_t> data) {
    std::vector<Source> out;
    if (vicious_game_is_sgd5(data.data(), data.size()) != 0) {
        struct Ctx {
            std::span<const uint8_t> file;
            std::vector<Source>* out;
        } ctx{data, &out};
        vicious_game_sgd5_records(
            data.data(), data.size(),
            [](void* context, const vicious_game_sgd5_record* r) {
                auto* c = static_cast<Ctx*>(context);
                Source s;
                s.packed = true;
                s.offset = r->offset;
                s.data = c->file.subspan(r->packed_at, r->packed_len);
                if (r->has_name)
                    s.name = std::string(reinterpret_cast<const char*>(c->file.data()) + r->name_at, r->name_len);
                s.unpacked_size = r->unpacked_size;
                c->out->push_back(s);
            },
            &ctx);
    }
    // Exactly the bytes the parser checked: what follows a container is not
    // part of it (nor of its hash).
    static const uint8_t magic[4] = {'D', 'X', 'B', 'C'};
    for (size_t at = 0; at + 4 <= data.size(); ++at) {
        const void* hit = std::memchr(data.data() + at, 'D', data.size() - at);
        if (!hit) break;
        at = size_t(static_cast<const uint8_t*>(hit) - data.data());
        if (at + 4 > data.size()) break;
        if (std::memcmp(data.data() + at, magic, 4) != 0) continue;
        try {
            const auto c = shader::dxbc::Container::parse(data.subspan(at));
            Source s;
            s.offset = at;
            s.data = data.subspan(at, c.size);
            out.push_back(s);
        } catch (const shader::ir::Error&) {
        }
    }
    return out;
}

bool default_paths(std::vector<fs::path>& paths, std::string& error) {
    if (!paths.empty()) return true;
    const wchar_t* game = _wgetenv(L"VICIOUS_GAME_DIR");
    if (!game || !*game) {
        error = "no paths given and VICIOUS_GAME_DIR is not set";
        return false;
    }
    paths.emplace_back(game);
    return true;
}

void each_file(const fs::path& root, const std::function<void(const fs::path&)>& f) {
    std::error_code ec;
    if (fs::is_regular_file(root, ec)) {
        f(root);
        return;
    }
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
         it != end; it.increment(ec)) {
        if (ec) {
            ec.clear();
            continue;
        }
        if (it->is_regular_file(ec)) f(it->path());
    }
}

std::optional<std::vector<uint8_t>> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::vector<uint8_t> out((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return out;
}

}  // namespace vicious::tools
