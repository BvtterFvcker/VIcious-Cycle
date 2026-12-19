// What the runtime areas share (xgameruntime.cpp): COM-style objects whose
// first word points at their methods, and the helpers their methods use.
#pragma once

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

#include "bridge/hle.h"

namespace vicious::hle {

using HRESULT = int32_t;
inline constexpr HRESULT kOk = 0;
inline constexpr HRESULT kNotSupported = int32_t(0x80070032u);  // HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED)
inline constexpr HRESULT kNotImpl = int32_t(0x80004001u);
inline constexpr HRESULT kInvalidArg = int32_t(0x80070057u);
inline constexpr HRESULT kNotSufficientBuffer = int32_t(0x8007007Au);

using Guid = vicious_hle_guid;
inline bool operator==(const Guid& a, const Guid& b) { return std::memcmp(&a, &b, sizeof a) == 0; }
std::string guid_text(const Guid& g);

// A runtime object as title code calls it. Ours are static, so reference
// counting does nothing. `area` is named in the log when a title calls a
// method we lack.
struct Object {
    const void* const* vtable;
    const char* area;
};

// AddRef and Release.
uint32_t __stdcall add_ref(const Object*);
// A slot nobody has needed yet: logged with its area.
HRESULT missing(const Object* self, size_t slot);
template <size_t Slot>
HRESULT __stdcall missing_at(const Object* self) {
    return missing(self, Slot);
}

// Writes `value` through `out` when it is not null.
template <class T>
HRESULT put(T* out, T value) {
    if (!out) return kInvalidArg;
    *out = value;
    return kOk;
}
// `text` and a NUL into the title's `size`-byte buffer, the bytes used
// reported, as the runtime's string getters do.
HRESULT put_string(std::string_view text, size_t size, char* buffer, size_t* used);
// The title's NUL-terminated string, if any.
std::optional<std::string> text(const char* s);
// A registration token for callbacks nobody raises offline.
uint64_t token();

}  // namespace vicious::hle
