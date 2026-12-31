#include "shader/emit/corners.h"

#include <atomic>
#include <bit>

#include "shader/emit/sites.h"

namespace vicious::shader::emit {

namespace {

std::atomic<bool> TOLD{false};

// Asking 98 of NVIDIA's list: corners of struck triangle. Words of one asking lie 256 pebbles apart, its number at 0,
// ray's flags at 76; answer comes home word by word out of nest's counter.
constexpr uint32_t STRUCK_CORNERS = 98, AT_NUMBER = 0, AT_FLAGS = 76;

}  // Namespace

void set_corners_told() { TOLD.store(true, std::memory_order_relaxed); }
bool corners_told() { return TOLD.load(std::memory_order_relaxed); }

std::array<V, 9> told_corners(Shader& s, size_t block, V rq) {
    const auto [counter, words] = s.told_handles();
    const Ty i32t = s.t.i32;
    const V up = s.m.i8(1);
    const auto next = [&] { return s.op(block, "bufferUpdateCounter", Attr::NoUnwind, i32t, 70, {counter, up}); };
    // (RayFlags)
    const V flags = s.op(block, "rayQuery_StateScalar.i32", Attr::ReadOnly, i32t, 195, {rq});
    const V asking = next();
    const V iu = s.m.undef(i32t), one = s.m.i8(1), align = s.m.i32(4);
    const auto lay = [&](uint32_t at, V word) {
        s.op(block, "rawBufferStore.i32", Attr::NoUnwind, s.t.void_, 140,
             {words, asking, s.m.i32(at), word, iu, iu, iu, one, align});
    };
    lay(AT_NUMBER, s.m.i32(STRUCK_CORNERS));
    lay(AT_FLAGS, flags);
    std::array<V, 9> out;
    for (V& v : out) {
        const V word = next();
        v = s.m.cast(block, Cast::Bitcast, word, s.t.f32);
    }
    return out;
}

std::vector<uint8_t> corners_trial() {
    Shader s(false);
    s.threads = std::array<uint32_t, 3>{1, 1, 1};
    const Ty i1 = s.t.i1, i32t = s.t.i32, void_ = s.t.void_;
    const size_t throwing = s.entry, walk = s.m.new_block(), done = s.m.new_block(), struck = s.m.new_block(),
                 end = s.m.new_block();
    const V hut = s.rtas_handle(sites::SLOT_RTAS);
    const V home = s.root_uav_handle(sites::SLOT_POOL);
    const V none = s.m.i32(0), all = s.m.i32(0xFF);
    const V zero = s.m.f32(0), ahead = s.m.f32(std::bit_cast<uint32_t>(1.0f)), reach = s.m.f32(std::bit_cast<uint32_t>(100.0f));
    const V rq = s.op(throwing, "allocateRayQuery", Attr::NoUnwind, i32t, 178, {none});
    s.op(throwing, "rayQuery_TraceRayInline", Attr::NoUnwind, void_, 179,
         {rq, hut, none, all, zero, zero, zero, zero, zero, zero, ahead, reach});
    s.m.terminate(throwing, Term::br(walk));
    const V more = s.op(walk, "rayQuery_Proceed.i1", Attr::NoUnwind, i1, 180, {rq});
    s.m.terminate(walk, Term::cond_br(more, walk, done));
    const V iu = s.m.undef(i32t), one = s.m.i8(1), align = s.m.i32(4);
    const auto lay = [&](size_t block, uint32_t at, V word) {
        s.op(block, "rawBufferStore.i32", Attr::NoUnwind, void_, 140,
             {home, s.m.i32(at), iu, word, iu, iu, iu, one, align});
    };
    const V status = s.op(done, "rayQuery_StateScalar.i32", Attr::ReadOnly, i32t, 184, {rq});
    lay(done, 0, status);
    const V hit = s.m.cmp(done, pred::EQ, status, s.m.i32(1));
    s.m.terminate(done, Term::cond_br(hit, struck, end));
    const std::array<V, 9> corners = told_corners(s, struck, rq);
    for (uint32_t k = 0; k < 9; ++k) lay(struck, 4 + 4 * k, s.m.cast(struck, Cast::Bitcast, corners[k], i32t));
    s.m.terminate(struck, Term::br(end));
    s.m.terminate(end, Term::ret());
    return s.finish();
}

}  // Namespace vicious::shader::emit
