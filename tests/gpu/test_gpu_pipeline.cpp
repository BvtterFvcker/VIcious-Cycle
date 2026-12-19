// The pipeline modules' plain rules (cpp\gpu\pipeline\): the driver's
// shader cache named by its mapped file's path. Header only: no pipeline
// library is linked for it.
#include <cstdio>

#include "gpu/pipeline/shared.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

}  // namespace

void test_drivercache() {
    using vicious::gpu::pipeline::drivercache_is_driver_cache;
    check(drivercache_is_driver_cache(
              LR"(\Device\HarddiskVolume3\Users\x\AppData\Local\NVIDIA\DXCache\408da91c99a368bd.nvph)"),
          "the driver's shader cache");
    check(drivercache_is_driver_cache(LR"(\Device\HarddiskVolume3\Users\x\AppData\Local\NVIDIA\DxCache\0002a91c.nvph)"),
          "the driver's shader cache, its folder in another case");
    check(!drivercache_is_driver_cache(
              LR"(\Device\HarddiskVolume3\Users\x\AppData\Local\D3DSCache\31ef\a.dxcache-shm)"),
          "another cache is not the driver's");
}

// The failures of this file's checks, for main().
int test_gpu_pipeline_failures() { return failures; }
