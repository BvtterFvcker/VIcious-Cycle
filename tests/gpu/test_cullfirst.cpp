// The culling chain's names (cpp\gpu\commands\cullfirst.h): read from a
// shader container, and known by name. Header only: no commands library is
// linked.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "gpu/commands/cullfirst.h"

using namespace vicious::gpu::commands;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

const uint8_t* bytes(const char* s) { return reinterpret_cast<const uint8_t*>(s); }

}  // namespace

void test_cullfirst_names() {
    const char with[] = "\0\x01"
                        "billboard_nobump:CS_RaytracingResolve_a56bfb9c_Wrapped\0";
    const auto name = cullfirst_program_name(bytes(with), sizeof(with) - 1);
    check(name && *name == "billboard_nobump:CS_RaytracingResolve_a56bfb9c", "cullfirst: the name is read from the container");
    const char none[] = "nothing here";
    check(!cullfirst_program_name(bytes(none), std::strlen(none)), "cullfirst: no name in a container without one");
}

void test_cullfirst_chain() {
    const char* in[] = {
        "g:CS_InitDepthPyramid3x3_0123abcd", "CS_DepthPyramid4", "PS_DownsampleMinDepth",
        "CS_InitBatchCullDispatchArgs", "CS_BatchCullInitArgs", "CS_InitTotalCulledMeshlets",
        "CS_ClearCulledMeshletOffsets", "CS_AllocBatchCSCullOutput", "x:CS_BatchCullMeshlets_Prev_deadbeef",
        "CS_Tree_BatchCull", "CS_Visibility", "CS_CullMaskPass",
    };
    for (const char* n : in) check(cullfirst_in_chain(n), n);
    const char* out[] = {"CS_LodBlend", "CS_RaytracingResolve", "PS_Visibility2", "CS_Tonemap_0123abcd"};
    for (const char* n : out) check(!cullfirst_in_chain(n), n);
    const char tree[] = "a:CS_Tree_BatchCull_0123abcd_Wrapped";
    check(cullfirst_of_container("compute", bytes(tree), sizeof(tree) - 1), "cullfirst: a compute culling program is in the chain");
    check(!cullfirst_of_container("vertex", bytes(tree), sizeof(tree) - 1), "cullfirst: a vertex program is not");
}

int test_cullfirst_failures() { return failures; }
