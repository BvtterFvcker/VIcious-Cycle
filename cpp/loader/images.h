// The title images mapped into this process, as threads.cpp keeps them and
// windows.cpp uses them.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace vicious::loader {

// What the parsed original says of a mapped image (vicious-pe's ImageInfo).
struct ImageInfo {
    uintptr_t base = 0;
    uint32_t size_of_image = 0;
    uint32_t entry_rva = 0;
    bool dll = false;
    bool tls = false;
    std::vector<uint32_t> tls_callbacks;
    struct Section {
        uint32_t rva, virtual_size, characteristics;
    };
    std::vector<Section> sections;
};

// The image mapped at `base`; null if none is.
std::shared_ptr<const ImageInfo> image_at(uintptr_t base);
// threads.cpp's list: mapped, attached (its DLL_PROCESS_ATTACH is done),
// detached, unmapped.
void mapped(std::shared_ptr<const ImageInfo> image);
void attached(uintptr_t base);
void detached(uintptr_t base);
void unmapped(uintptr_t base);
// The image's TLS callbacks with `reason`, then, if `dll_main` and the
// image is a DLL with an entry point, its DllMain, whose result is
// returned. `reserved` is the entry points' third argument. Runs title
// code: imports must be bound first.
std::optional<int32_t> notify(const ImageInfo& image, uint32_t reason, bool dll_main, void* reserved);

constexpr uint32_t kProcessDetach = 0, kProcessAttach = 1, kThreadAttach = 2, kThreadDetach = 3;

}  // namespace vicious::loader
