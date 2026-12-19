// The geometry shader that completes the console's rectangle lists (list
// topology 17, pipeline topology type 19). A rectangle comes as three
// vertices, three corners of a screen-aligned rectangle; the hardware draws
// the whole rectangle and continues every vertex shader output linearly into
// the fourth corner. The host has no such topology: the draw goes out as a
// triangle list with this shader behind the translated vertex shader, so
// vertex counts, vertex numbers, indices and indirect arguments stay the
// title's, and each rectangle arrives here as one triangle.
//
// Which vertex is the corner between the other two varies: the title's
// full-screen rectangles come as top left, bottom left, bottom right (the
// second), its tiled lighting as top left, bottom left, top right (the
// first). The corner is the vertex that shares x with one of the others and
// y with the other; the fourth vertex lies opposite it, `a + b - corner` for
// the position and every float output. That holds for three vertices with
// one positive w (then it is the same in clip space and on the screen,
// whatever the interpolation mode); three that differ in w, or are not such
// corners, stay the triangle they make.
//
// Flat values are the first vertex's: both triangles start with it (the
// halves on either side of the diagonal through it, turning as the three
// vertices do), which is the vertex the host takes a flat input from, and the
// fourth vertex's integer outputs are the first vertex's.
//
// shortcut: that the console takes a rectangle's flat values from its first
// vertex follows from the hardware's provoking-vertex setting for triangles;
// it is not measured on a rectangle.
#include <algorithm>
#include <array>
#include <optional>
#include <utility>
#include <vector>

#include "shader/dxbc/dxbc.h"
#include "shader/emit/emit.h"
#include "shader/emit/shader.h"

namespace vicious::shader::emit {

namespace {

// Vertices emitted per rectangle: two triangles.
constexpr uint32_t VERTICES = 6;
// The scalars a geometry shader may emit per invocation (vertices times
// output components).
constexpr uint32_t MAX_SCALARS = 1024;

[[noreturn]] void unsupported(std::string_view what) { throw ir::unsupported(0, what); }

// Column `col` of input `id` at vertex `vertex` of the triangle.
V load(Shader& s, size_t id, uint8_t col, uint32_t vertex) {
    const bool f = s.inputs[id].comp == 9;
    const char* name = f ? "loadInput.f32" : "loadInput.i32";
    const Ty ty = f ? s.t.f32 : s.t.i32;
    const V a0 = s.m.i32(uint32_t(id));
    const V a1 = s.m.i32(0);
    const V a2 = s.m.i8(col);
    const V a3 = s.m.i32(vertex);
    return s.op(s.entry, name, Attr::ReadNone, ty, 4, {a0, a1, a2, a3});
}

// Two floats are equal.
V same(Shader& s, V a, V b) { return s.m.cmp(s.entry, pred::OEQ, a, b); }
V both(Shader& s, V a, V b) { return s.m.bin(s.entry, Bin::And, a, b); }
V either(Shader& s, V a, V b) { return s.m.bin(s.entry, Bin::Or, a, b); }
V not_(Shader& s, V a) {
    const V on = s.m.bool_(true);
    return s.m.bin(s.entry, Bin::Xor, a, on);
}

// rect_list_gs from the vertex shader's outputs and the pixel shader's inputs.
std::vector<uint8_t> build(std::vector<SigElement> outputs, const std::vector<SigElement>& ps_inputs) {
    if (std::any_of(outputs.begin(), outputs.end(), [](const SigElement& e) { return !e.row; }))
        unsupported("a rectangle list output without a register");
    const auto pos_it = std::find_if(outputs.begin(), outputs.end(),
                                     [](const SigElement& e) { return e.kind == 3 && e.comp == 9 && e.cols == 4; });
    if (pos_it == outputs.end()) unsupported("a rectangle list without a four-component position");
    const size_t position = size_t(pos_it - outputs.begin());
    for (auto& e : outputs) {
        // Interpolation as emit_program declares a vertex shader's outputs;
        // a geometry shader's inputs carry the same modes.
        if (e.kind == 3) e.interp = 4;
        else if ((e.kind == 0 || e.kind == 6 || e.kind == 7) && e.comp == 9) e.interp = 2;
        else if (e.kind == 0) e.interp = 1;
        else e.interp = 0;
        e.usage = uint8_t((1u << e.cols) - 1);
    }
    Shader s(false);
    s.geometry = Geometry{VERTICES};
    s.inputs = outputs;
    // The primitive id the pixel shader declares, as one more output.
    const SigElement* wanted = nullptr;
    for (const auto& e : ps_inputs)
        if (e.kind == 10 && e.row) {
            wanted = &e;
            break;
        }
    if (wanted && std::any_of(outputs.begin(), outputs.end(), [](const SigElement& o) { return o.kind == 10; }))
        wanted = nullptr;
    std::optional<size_t> primitive;
    if (wanted) {
        const SigElement& e = *wanted;
        // Alone in its columns, and in a row of constant elements.
        const bool clash = std::any_of(outputs.begin(), outputs.end(), [&](const SigElement& o) {
            const bool overlap = o.col < e.col + e.cols && e.col < o.col + o.cols;
            return o.row == e.row && (o.interp != 1 || overlap);
        });
        if (clash) unsupported("a rectangle list whose primitive id shares a register with a vertex output");
        SigElement add = e;
        add.interp = 1;
        add.usage = uint8_t((1u << e.cols) - 1);
        outputs.push_back(std::move(add));
        primitive = outputs.size() - 1;
    }
    uint32_t scalars = 0;
    for (const auto& e : outputs) scalars += e.cols;
    if (scalars * VERTICES > MAX_SCALARS)
        unsupported("a rectangle list with more output components than a geometry shader emits");
    s.outputs = outputs;
    const size_t b = s.entry;

    // Every input of the three vertices: [element][column][vertex].
    std::vector<std::vector<std::array<V, 3>>> corners;
    for (size_t id = 0; id < s.inputs.size(); ++id) {
        std::vector<std::array<V, 3>> columns;
        for (uint8_t col = 0; col < s.inputs[id].cols; ++col) {
            std::array<V, 3> c;
            for (uint32_t vertex = 0; vertex < 3; ++vertex) c[vertex] = load(s, id, col, vertex);
            columns.push_back(c);
        }
        corners.push_back(std::move(columns));
    }

    // One positive w, and no two vertices in one place.
    const auto x = corners[position][0], y = corners[position][1], w = corners[position][3];
    const V zero = s.m.f32(0);
    V plain = s.m.cmp(b, pred::OGT, w[0], zero);
    for (size_t k = 1; k < 3; ++k) {
        const V one_w = same(s, w[k], w[0]);
        plain = both(s, plain, one_w);
    }
    for (const auto [i, j] : std::array<std::pair<int, int>, 3>{{{0, 1}, {0, 2}, {1, 2}}}) {
        const V same_x = same(s, x[i], x[j]);
        const V same_y = same(s, y[i], y[j]);
        const V together = both(s, same_x, same_y);
        const V apart = not_(s, together);
        plain = both(s, plain, apart);
    }
    // corner[i]: vertex i is the corner between the other two (the first
    // that shares x with one of them and y with the other).
    std::vector<V> corner;
    for (int i = 0; i < 3; ++i) {
        const int a = (i + 1) % 3, c = (i + 2) % 3;
        const V xa = same(s, x[i], x[a]);
        const V yc = same(s, y[i], y[c]);
        const V xc = same(s, x[i], x[c]);
        const V ya = same(s, y[i], y[a]);
        const V one = both(s, xa, yc);
        const V other = both(s, xc, ya);
        const V shares = either(s, one, other);
        V here = both(s, shares, plain);
        for (const V found : corner) {
            const V earlier = not_(s, found);
            here = both(s, here, earlier);
        }
        corner.push_back(here);
    }

    // What the six emitted vertices carry: [element][column][vertex].
    std::vector<std::vector<std::array<V, 6>>> emitted;
    for (size_t id = 0; id < corners.size(); ++id) {
        const bool float_ = s.inputs[id].comp == 9;
        std::vector<std::array<V, 6>> out;
        for (const auto& col : corners[id]) {
            const V p0 = col[0], p1 = col[1], p2 = col[2];
            // The fourth vertex: `a + b - corner`. Integers (flat), and three
            // vertices without a corner, keep the first vertex's value; the
            // second triangle of the latter is then empty.
            V fourth = p0;
            if (float_) {
                const std::array<std::array<V, 3>, 3> sets{{{p1, p2, p0}, {p2, p0, p1}, {p0, p1, p2}}};
                for (size_t k = 0; k < 3; ++k) {
                    const V sum = s.m.bin(b, Bin::Add, sets[k][0], sets[k][1]);
                    const V opposite = s.m.bin(b, Bin::Sub, sum, sets[k][2]);
                    fourth = s.m.select(b, corner[k], opposite, fourth);
                }
            }
            // Corner first: (v0, v1, v3), (v0, v3, v2). Second: (v0, v1, v2),
            // (v0, v2, v3). Third: (v0, v1, v2), (v0, v3, v1).
            const V third = s.m.select(b, corner[0], fourth, p2);
            const V fifth = s.m.select(b, corner[1], p2, fourth);
            V sixth = s.m.select(b, corner[0], p2, p1);
            sixth = s.m.select(b, corner[1], fourth, sixth);
            out.push_back({p0, p1, third, p0, fifth, sixth});
        }
        emitted.push_back(std::move(out));
    }

    // The rectangle's number: the triangle's, three vertices a rectangle.
    std::optional<std::pair<size_t, V>> number;
    if (primitive) {
        const V n = s.op(b, "primitiveID.i32", Attr::ReadNone, s.t.i32, 108, {});
        number = std::pair{*primitive, n};
    }
    const V stream = s.m.i8(0);
    for (uint32_t vertex = 0; vertex < VERTICES; ++vertex) {
        for (size_t id = 0; id < emitted.size(); ++id) {
            const char* name = s.outputs[id].comp == 9 ? "storeOutput.f32" : "storeOutput.i32";
            for (size_t col = 0; col < emitted[id].size(); ++col) {
                const V a0 = s.m.i32(uint32_t(id));
                const V a1 = s.m.i32(0);
                const V a2 = s.m.i8(uint8_t(col));
                s.op(b, name, Attr::NoUnwind, s.t.void_, 5, {a0, a1, a2, emitted[id][col][vertex]});
            }
        }
        if (number) {
            const V a0 = s.m.i32(uint32_t(number->first));
            const V a1 = s.m.i32(0);
            const V a2 = s.m.i8(0);
            s.op(b, "storeOutput.i32", Attr::NoUnwind, s.t.void_, 5, {a0, a1, a2, number->second});
        }
        s.op(b, "emitStream", Attr::NoUnwind, s.t.void_, 97, {stream});
        // The strip ends after the first triangle.
        if (vertex == 2) s.op(b, "cutStream", Attr::NoUnwind, s.t.void_, 98, {stream});
    }
    s.m.terminate(b, Term::ret());
    return s.finish();
}

std::vector<SigElement> sig_of(dxbc::Bytes dxil, uint32_t fourcc) {
    const auto c = dxbc::Container::parse(dxil);
    const auto* part = c.part(fourcc);
    if (!part) return {};
    return read_signature(part->data);
}

}  // namespace

// The geometry shader (a DXIL container) for rectangle lists drawn with the
// translated vertex shader `vs` and, if the pipeline has one, the translated
// pixel shader `ps` (both as HostShader::dxil). Its inputs and outputs are
// the vertex shader's outputs, register for register, so it links with both.
// A pixel shader that declares a primitive id gets the rectangle's number,
// which the host leaves to the geometry stage when there is one.
std::vector<uint8_t> rect_list_gs(dxbc::Bytes vs, std::optional<dxbc::Bytes> ps) {
    auto outputs = sig_of(vs, dxbc::OSG1);
    std::vector<SigElement> wanted;
    if (ps) wanted = sig_of(*ps, dxbc::ISG1);
    return build(std::move(outputs), wanted);
}

}  // namespace vicious::shader::emit
