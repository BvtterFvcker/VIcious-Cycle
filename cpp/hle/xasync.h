// XTaskQueue and XAsync (xasync.cpp): the runtime's callback queues and
// async-call blocks, and the helpers the other runtime areas finish their
// calls with.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "hle/xgameruntime.h"

namespace vicious::hle::xasync {

inline constexpr HRESULT kPending = int32_t(0x8000000Au);
inline constexpr HRESULT kAbort = int32_t(0x80004004u);
inline constexpr HRESULT kIllegalMethodCall = int32_t(0x8000000Eu);

struct Queue;

// An async block: what the title fills in, then the system area (ours:
// unused, status, result size, unused).
struct AsyncBlock {
    Queue* queue;
    void* context;
    void(__stdcall* callback)(AsyncBlock*);
    uintptr_t internal[4];
};
static_assert(sizeof(AsyncBlock) == 56);  // XAsyncBlock

struct ProviderData {
    AsyncBlock* block;
    size_t buffer_size;
    void* buffer;
    void* context;
};
using Provider = HRESULT(__stdcall*)(uint32_t op, const ProviderData* data);

enum Op : uint32_t { kBegin = 0, kDoWork = 1, kGetResult = 2, kCancel = 3, kCleanup = 4 };

HRESULT begin(AsyncBlock* block, void* context, const void* identity, const char* name, Provider provider);
HRESULT schedule(AsyncBlock* block, uint32_t delay_ms);
void complete(AsyncBlock* block, HRESULT result, size_t required_size);
HRESULT get_status(AsyncBlock* block, bool wait);
HRESULT get_result_size(AsyncBlock* block, size_t* out);
void cancel(AsyncBlock* block);
HRESULT get_result(AsyncBlock* block, const void* identity, size_t size, void* buffer, size_t* used);

// The call on `block` (named by `identity`) is done at once with `hr`; an
// error has no bytes, a success those given. Completes through the block's
// completion port as usual.
HRESULT finished(void* block, const void* identity, HRESULT hr, const void* data = nullptr, size_t len = 0);

// Done with a value's bytes, or with an error.
template <class T>
HRESULT finished_value(void* block, const void* identity, std::optional<T> value, HRESULT error) {
    if (!value) return finished(block, identity, error);
    return finished(block, identity, kOk, &*value, sizeof(T));
}

// What `work` gives back: the result's bytes, or an error.
struct Outcome {
    HRESULT hr = kOk;
    std::vector<uint8_t> bytes;
};
// Like `finished`, but the result comes from `work`, run on a thread of
// ours; the call stays pending until it returns (a dialog, say).
HRESULT pending(void* block, const void* identity, std::function<Outcome()> work);

inline HRESULT get_result(void* block, const void* identity, size_t size, void* out, size_t* used) {
    return get_result(static_cast<AsyncBlock*>(block), identity, size, out, used);
}

// The result as a value of the type the call finished with.
template <class T>
HRESULT result(void* block, const void* identity, T* out) {
    return get_result(block, identity, sizeof(T), out, nullptr);
}

}  // namespace vicious::hle::xasync
