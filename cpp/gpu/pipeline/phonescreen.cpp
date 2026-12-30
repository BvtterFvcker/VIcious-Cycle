// The phone's picture in bright places (VICIOUS_PHONE_SCREEN=1; without it nothing here is made).
//
// One pixel program draws every lit screen: the phone's, televisions, shop displays. It writes the
// picture times 1/L, L the brightness the frame's light is packed by (up to 256), and the exposure
// falls faster than L rises: in the sun the phone is nearly black. The phone's own form of the program
// takes the larger of 1/L and 1/64: the same up to L = 64, four times as bright at 256.
//
// That form is a container of its own: the title's with a few words of its console code changed. It is
// translated like any other program and kept by its own content, so the title's translation, and every
// other, stays as it is. Each pipeline with the program in it gets a second one with this form. A list
// draws with that one where the phone's body was set at most PHONE_REACH pipelines before; every other
// screen keeps the title's. No draw waits for it: until it is made, the title's is drawn.
#include "gpu/pipeline/shared.h"

#include <cstring>

#include "hle/zlib.h"
#include "shader/dxbc/dxbc.h"

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::phonescreen";
constexpr auto RELAXED = std::memory_order_relaxed;

// The pixel programs of the phone's body and of the lit screens.
constexpr std::string_view BODY = "68cf7088c42fc83f";
constexpr std::string_view SCREEN = "909d7b7af414d9e0";

// A container: its size, its parts' count and their places; a part's data starts behind its name and size.
constexpr size_t TOTAL_AT = 0x18, PARTS_AT = 0x1c, PLACES_AT = 0x20, PART_HEAD = 8;
// In the DXIL part: how many blobs it holds, and their entries (kind, place, size).
constexpr size_t BLOBS_AT = 0x1c, ENTRIES_AT = 0x24, ENTRY_SIZE = 12;
// The kind of the console's programs: a head (its bytes 8 to 15 the packed size, 16 to 23 the whole
// size), then a zlib stream.
constexpr uint32_t NATIVE = 13;
constexpr size_t PACK_HEAD = 24;
constexpr uint32_t MOST_LISTED = 64;
// Where the screen program's code starts in the unpacked bytes.
constexpr size_t CODE_AT = 0xf08;

constexpr uint32_t S_NOP = 0xbf800000;

// A word of the code: its place, what the title has there, what the phone's form has.
struct Word {
    size_t at;
    uint32_t was, now;
};
// The program has two ways to the picture's colours, each with 1/L in a scalar register. The limit of
// 65,000 each colour had in a step of its own is the top of the clamp behind it instead, which leaves
// the room for the maximum.
constexpr Word WORDS[] = {
    // the first way, 1/L in s6
    {0x1648, 0x0e202606, 0x8486ff06},  // s_max_u32 s6, s6, 1/64 (both above 0: as the numbers)
    {0x164c, 0x0e222806, 0x3c800000},
    {0x1650, 0x0e242c06, 0x0e202606},  // v_mul_legacy_f32 v16, s6, v19
    {0x1654, 0x1e2020ff, 0x0e222806},  // v_mul_legacy_f32 v17, s6, v20
    {0x1658, 0x477de800, 0x0e242c06},  // v_mul_legacy_f32 v18, s6, v22
    {0x165c, 0x1e2222ff, S_NOP},
    {0x1660, 0x477de800, S_NOP},
    {0x1664, 0x1e2424ff, S_NOP},
    {0x1668, 0x477de800, S_NOP},
    {0x1674, 0x477f8000, 0x477de800},  // the clamps' top: 65,000
    {0x1680, 0x477f8000, 0x477de800},
    {0x168c, 0x477f8000, 0x477de800},
    // the second way, 1/L in s4
    {0x1770, 0x0e262604, 0x8484ff04},  // s_max_u32 s4, s4, 1/64
    {0x1774, 0x0e282804, 0x3c800000},
    {0x1778, 0x0e2c2c04, 0x0e262604},  // v_mul_legacy_f32 v19, s4, v19
    {0x177c, 0x0e403b1b, 0x0e282804},  // v_mul_legacy_f32 v20, s4, v20
    {0x1780, 0x1e2626ff, 0x0e2c2c04},  // v_mul_legacy_f32 v22, s4, v22
    {0x1784, 0x477de800, 0x0e403b1b},  // v_mul_legacy_f32 v32, v27, v29 (the title's)
    {0x1788, 0x1e2828ff, S_NOP},
    {0x178c, 0x477de800, S_NOP},
    {0x1790, 0x1e2c2cff, S_NOP},
    {0x1794, 0x477de800, S_NOP},
    {0x17b4, 0x477f8000, 0x477de800},
    {0x17c0, 0x477f8000, 0x477de800},
    {0x17cc, 0x477f8000, 0x477de800},
};

// The word at `at`; 0 past the end.
uint32_t get_word(std::span<const uint8_t> bytes, size_t at) {
    uint32_t v = 0;
    if (at <= bytes.size() && bytes.size() - at >= sizeof v) std::memcpy(&v, bytes.data() + at, sizeof v);
    return v;
}

// (`at` is inside `bytes`)
void put_word(std::vector<uint8_t>& bytes, size_t at, uint32_t v) { std::memcpy(bytes.data() + at, &v, sizeof v); }

// The title's container with WORDS in its code; none if it is not the one known.
std::optional<std::vector<uint8_t>> phone_container(std::span<const uint8_t> title) {
    const uint32_t parts = get_word(title, PARTS_AT);
    if (parts > MOST_LISTED) return std::nullopt;
    size_t dxil = 0;
    for (uint32_t i = 0; i < parts; i++) {
        const size_t at = get_word(title, PLACES_AT + 4 * size_t(i));
        if (get_word(title, at) == vicious::shader::dxbc::DXIL) dxil = at;
    }
    const size_t size = get_word(title, dxil + 4);
    if (dxil == 0 || dxil + PART_HEAD + size > title.size()) return std::nullopt;
    const std::span<const uint8_t> part = title.subspan(dxil + PART_HEAD, size);

    const uint32_t blobs = get_word(part, BLOBS_AT);
    if (blobs > MOST_LISTED) return std::nullopt;
    size_t entry = 0;
    for (uint32_t i = 0; i < blobs && entry == 0; i++) {
        const size_t at = ENTRIES_AT + ENTRY_SIZE * size_t(i);
        if (get_word(part, at) == NATIVE) entry = at;
    }
    if (entry == 0) return std::nullopt;
    const size_t from = get_word(part, entry + 4), packed = get_word(part, entry + 8);
    if (from + packed > part.size() || packed < PACK_HEAD) return std::nullopt;
    const std::span<const uint8_t> pack = part.subspan(from, packed);
    const uint32_t whole = get_word(pack, 16);
    // (one plain block of a stream holds 65,535 bytes)
    if (whole > 0xffff) return std::nullopt;
    std::vector<uint8_t> code(whole);
    const auto got = hle::zlib::inflate(pack.data() + PACK_HEAD, pack.size() - PACK_HEAD, code.data(), code.size());
    if (!got || *got != code.size()) return std::nullopt;
    for (const Word& w : WORDS) {
        if (CODE_AT + w.at + 4 > code.size() || get_word(code, CODE_AT + w.at) != w.was) return std::nullopt;
        put_word(code, CODE_AT + w.at, w.now);
    }

    // The same pack with those bytes, not compressed: a zlib stream of one plain block.
    const auto head = pack.first(PACK_HEAD);
    std::vector<uint8_t> made(head.begin(), head.end());
    const uint32_t not_whole = ~whole;
    for (const uint32_t b : {0x78u, 0x01u, 0x01u, whole, whole >> 8, not_whole, not_whole >> 8}) made.push_back(uint8_t(b));
    made.insert(made.end(), code.begin(), code.end());
    const uint32_t sum = hle::zlib::adler32(1, code.data(), code.size());
    for (int shift = 24; shift >= 0; shift -= 8) made.push_back(uint8_t(sum >> shift));
    put_word(made, 8, uint32_t(made.size() - PACK_HEAD));

    // It goes to the end of the part, whose entry points there; the parts behind move on.
    const size_t part_at = dxil + PART_HEAD;
    const auto before = title.first(part_at + size), after = title.subspan(part_at + size);
    std::vector<uint8_t> out(before.begin(), before.end());
    while (out.size() % 4 != 0) out.push_back(0);
    const uint32_t place = uint32_t(out.size() - part_at);
    out.insert(out.end(), made.begin(), made.end());
    while (out.size() % 4 != 0) out.push_back(0);
    const uint32_t part_size = uint32_t(out.size() - part_at);
    out.insert(out.end(), after.begin(), after.end());
    put_word(out, dxil + 4, part_size);
    put_word(out, part_at + entry + 4, place);
    put_word(out, part_at + entry + 8, uint32_t(made.size()));
    put_word(out, TOTAL_AT, uint32_t(out.size()));
    for (uint32_t i = 0; i < parts; i++) {
        const size_t at = PLACES_AT + 4 * size_t(i);
        const uint32_t was = get_word(title, at);
        if (was > dxil) put_word(out, at, was + part_size - uint32_t(size));
    }
    return out;
}

// The phone's form of the screen program, made once; null where the program is not the one known.
ShaderRef phone_form(const Shader& title) {
    static const ShaderRef form = [&title]() -> ShaderRef {
        const Code container = title.container.get();
        const auto bytes = phone_container(container.span());
        if (!bytes) {
            logf(Level::Warn, TARGET, "phone screen: the screens' program is not the one known, the phone keeps it");
            return nullptr;
        }
        ShaderRef made = pipeline_shader("pixel", *bytes);
        logf(Level::Info, TARGET, "phone screen: the phone has a form of its own of the screens' program hash={}", made->hash);
        return made;
    }();
    return form;
}

}  // namespace

bool phone_screens_on() {
    static const bool on = [] {
        const std::string v = env("VICIOUS_PHONE_SCREEN");
        return trim(v) == "1";
    }();
    return on;
}

PhonePart phone_part_of(std::span<const ShaderRef> shaders) {
    for (const ShaderRef& s : shaders) {
        if (std::string_view(s->stage) != "pixel") continue;
        if (s->hash == BODY) return PhonePart::Body;
        if (s->hash == SCREEN) return PhonePart::Screen;
    }
    return PhonePart::None;
}

std::shared_ptr<Pending> phone_own(const Pending& title) {
    if (!phone_screens_on() || title.base || phone_part_of(title.shaders) != PhonePart::Screen) return nullptr;
    std::vector<ShaderRef> shaders = title.shaders;
    for (ShaderRef& s : shaders) {
        if (std::string_view(s->stage) != "pixel") continue;
        s = phone_form(*s);
        if (!s) return nullptr;
    }
    return make_shared_pending(Pending::create(std::move(shaders), title.graphics));
}

std::shared_ptr<Pending> phone_begin(const Pending& title) {
    std::shared_ptr<Pending> own = phone_own(title);
    if (!own) return nullptr;
    // Kept once made: the first draw of the phone finds it there.
    own->wanted.store(true, RELAXED);
    make_start_urgent(own, true);
    PHONE_SCREENS.store(true, RELAXED);
    return own;
}

const HostPipeline* phone_ready(const std::shared_ptr<Pending>& own, const HostPipeline& p) {
    const auto* made = own->made.get();
    if (own->asked.load(RELAXED) == UINT64_MAX) {
        uint64_t none = UINT64_MAX;
        if (own->asked.compare_exchange_strong(none, frame_now(), RELAXED, RELAXED)) {
            // The next start keeps it as one that is drawn.
            keep_first_draw(own->key());
            if (!made) make_start_urgent(own, false);
        }
    }
    if (!made) return nullptr;
    const HostPipeline* h = made->get();
    if (!h || h->rects != p.rects || h->rects_six != p.rects_six || h->mesh != p.mesh) return nullptr;
    static std::atomic<bool> said{false};
    if (!said.load(RELAXED) && !said.exchange(true, RELAXED))
        logf(Level::Info, TARGET, "phone screen: the phone is drawn with its own form frame={}", frame_now());
    return h;
}

}  // namespace vicious::gpu::pipeline
