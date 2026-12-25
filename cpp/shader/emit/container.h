// The PC container around emitted DXIL: feature flags (SFI0), the signatures
// (ISG1, OSG1, PSG1), pipeline state validation (PSV0) and the program (DXIL),
// laid out as validator version 1.6 lays them out, plus the container hash
// D3D12 checks.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vicious::shader::emit {

struct SigElement {
    std::string name;
    uint32_t index = 0;
    uint8_t kind = 0;
    uint8_t comp = 0;
    uint8_t interp = 0;
    std::optional<uint32_t> row;
    uint8_t col = 0;
    uint8_t cols = 0;
    uint8_t usage = 0;
    bool half = false;
    // Left out of the program (translate_without): nothing stores or loads it.
    bool gone = false;
    bool operator==(const SigElement&) const = default;
};

// The number of element `id` among those the program keeps.
inline uint32_t kept_id(const std::vector<SigElement>& elements, size_t id) {
    uint32_t n = 0;
    for (size_t k = 0; k < id; ++k) n += !elements[k].gone;
    return n;
}

std::vector<uint8_t> signature(const std::vector<SigElement>& elements, bool input);

inline constexpr uint64_t MESH_OUTPUT_LIMIT = 32 * 1024;
uint64_t mesh_output_bytes(const std::vector<SigElement>& vertex, const std::vector<SigElement>& primitive,
                           uint32_t max_vertices, uint32_t max_primitives);

struct Binding {
    uint32_t kind = 0, space = 0, reg = 0, dxil_kind = 0;
};

// What a mesh shader declares beyond its thread-group size.
struct Mesh {
    uint32_t max_vertices = 0, max_primitives = 0;
    uint8_t topology = 0;  // 1 lines, 2 triangles
};

struct Psv {
    uint8_t stage = 0;
    bool flag = false;
    const std::vector<SigElement>* inputs = nullptr;
    const std::vector<SigElement>* outputs = nullptr;
    const std::vector<SigElement>* prims = nullptr;
    std::optional<std::pair<Mesh, uint32_t>> mesh;
    std::optional<uint32_t> geometry;
    const std::vector<Binding>* bindings = nullptr;
    std::array<uint32_t, 3> threads{};
    std::optional<uint32_t> wave_size;
};

std::vector<uint8_t> psv(const Psv& p);

struct Part {
    char fourcc[4];
    const std::vector<uint8_t>* data;
};
std::vector<uint8_t> build(const std::vector<Part>& parts);
std::array<uint8_t, 16> hash(const uint8_t* data, size_t len);

}  // namespace vicious::shader::emit
