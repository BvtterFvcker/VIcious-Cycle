// Command signatures: the record layout of indirect execution. Kept for
// translating it later.
#include "gpu/common.h"

#include <array>
#include <vector>

namespace {

using namespace vicious::gpu;

constexpr Iid SIGNATURE_IIDS[4] = {
    guid(0xc36a797c, 0xec80, 0x4f0a, {0x89, 0x85, 0xa7, 0xb2, 0x47, 0x50, 0x82, 0xd1}),
    PAGEABLE_IIDS[0], PAGEABLE_IIDS[1], PAGEABLE_IIDS[2]};

struct Desc {
    uint32_t stride;
    uint32_t count;
    // Each a type and up to three 32-bit fields.
    const std::array<uint32_t, 4>* arguments;
    uint32_t nodes;
};

struct Signature {
    Object object;
    uint32_t stride = 0;
    std::vector<std::array<uint32_t, 4>> arguments;
};

HRESULT query(const void* self, const uint8_t* iid, const void** out) {
    return answer(COMMAND_SIGNATURE, iid, is(iid, SIGNATURE_IIDS) ? self : nullptr, out);
}
uint32_t release(const void* self) {
    return release_boxed<Signature>(self);
}

// IUnknown 3, object 4, device child 1.
const void* const* functions() {
    static const Table<24> table = [] {
        Table<24> t(COMMAND_SIGNATURE, true);
        t.set(0, &query);
        t.set(2, &release);
        return t;
    }();
    return table.slots;
}

}  // namespace

namespace vicious::gpu {

// Device method.
HRESULT signature_create(const void*, const void* desc_in, const void*, const uint8_t* iid, const void** out) {
    const Desc* desc = static_cast<const Desc*>(desc_in);
    if (!desc) return E_INVALIDARG;
    if (!desc->arguments && desc->count > 0) return E_INVALIDARG;
    auto* signature = new Signature;
    signature->object.functions = functions();
    signature->stride = desc->stride;
    if (desc->count > 0) signature->arguments.assign(desc->arguments, desc->arguments + desc->count);
    if (enabled(Level::Debug, "vicious_gpu::signature")) {
        std::string args = "[";
        for (size_t i = 0; i < signature->arguments.size(); i++) {
            const auto& a = signature->arguments[i];
            args += std::format("{}[{}, {}, {}, {}]", i ? ", " : "", a[0], a[1], a[2], a[3]);
        }
        args += "]";
        logf(Level::Debug, "vicious_gpu::signature", "command signature: created stride={} arguments={}", desc->stride,
             args);
    }
    return hand_out(COMMAND_SIGNATURE, signature, iid, SIGNATURE_IIDS, out);
}

}  // namespace vicious::gpu

extern "C" {

// A signature's record stride and arguments (type, then up to three fields
// each).
const uint32_t* vicious_gpu_signature_layout(const void* signature, uint32_t* stride, size_t* count) {
    if (!signature) return nullptr;
    const auto* s = static_cast<const Signature*>(signature);
    *stride = s->stride;
    *count = s->arguments.size();
    return s->arguments.empty() ? reinterpret_cast<const uint32_t*>(s) : s->arguments.front().data();
}

}  // extern "C"
