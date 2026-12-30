// XUser: one offline local user, signed in, never a guest, with every
// privilege. Served as the user provider's objects from QueryApiImpl;
// adding a user completes through XAsync like any other async call. No
// input device is associated with the user (there are none, gameinput).
#include <windows.h>

#include <string>
#include <vector>

#include "hle/common.h"
#include "hle/registry.h"
#include "hle/xasync.h"
#include "hle/xgameruntime.h"

namespace vicious::hle {
namespace {

constexpr std::string_view kTarget = "xuser";

// The user provider.
constexpr Guid kProvider{0x01acd177, 0x91f9, 0x4763, {0xa3, 0x8e, 0xcc, 0xbb, 0x55, 0xce, 0x32, 0xe0}};
// Its main interface.
constexpr Guid kIid{0xeb9bf948, 0x18dc, 0x4d82, {0xbb, 0xcc, 0x40, 0xe0, 0xa8, 0x09, 0xc4, 0xc0}};
// The interface titles ask for to read a gamertag.
constexpr Guid kGamertagIid{0xcef4fac0, 0x7676, 0x4a94, {0xa1, 0x19, 0x4c, 0x43, 0xf9, 0xeb, 0x5b, 0x74}};
// The user's devices and audio endpoints.
constexpr Guid kDeviceProvider{0x7d824997, 0x10dc, 0x45ab, {0x86, 0xb7, 0x27, 0x37, 0x76, 0x7c, 0x0b, 0xf1}};
// The device interface as Minecraft (2022) asks for it.
constexpr Guid kDeviceIid{0x0cc6a956, 0xe7e1, 0x4fdf, {0x93, 0x41, 0x9d, 0x5d, 0xa6, 0x49, 0xeb, 0xc8}};

// The documented "no such user" error.
constexpr HRESULT kUserNotFound = int32_t(0x89245104u);
// The documented "failed to get token": tokens come from the service.
constexpr HRESULT kFailedToGetToken = int32_t(0x89245111u);

constexpr uint64_t kXuid = 0x0009000000000001ull;
constexpr uint64_t kLocalId = 1;
constexpr std::string_view kGamertag = "Player";

// The only user; a handle is its address, duplicating and closing are free.
const char kUser = 0;
using Handle = const void*;
Handle user() { return &kUser; }

HRESULT found(bool found, Handle* out) { return found ? put(out, user()) : kUserNotFound; }

HRESULT WINAPI duplicate(const Object*, Handle, Handle* out) { return put(out, user()); }
void WINAPI close(const Object*, Handle) {}
int32_t WINAPI compare(const Object*, Handle a, Handle b) { return a != b ? 1 : 0; }

// Tells our calls apart from other async calls on the same block.
const char kAdd = 0;
const char kResolve = 0;
const char kToken = 0;

// The async provider for adding a user: done at once, the result is a
// handle.
HRESULT __stdcall add_provider(uint32_t op, const xasync::ProviderData* data) {
    switch (op) {
        case xasync::kBegin:
            xasync::complete(data->block, kOk, sizeof(Handle));
            break;
        case xasync::kGetResult:
            return put(static_cast<Handle*>(data->buffer), user());
        default:
            break;
    }
    return kOk;
}

// Any options add the one user, silently.
HRESULT WINAPI add_async(const Object*, uint32_t options, xasync::AsyncBlock* block) {
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget, "XUserAddAsync: the offline local user options=" + std::to_string(options));
    return xasync::begin(block, nullptr, &kAdd, nullptr, add_provider);
}
HRESULT WINAPI add_result(const Object*, xasync::AsyncBlock* block, Handle* out) {
    return xasync::get_result(block, &kAdd, sizeof(Handle), out, nullptr);
}
HRESULT WINAPI get_local_id(const Object*, Handle, uint64_t* out) { return put(out, kLocalId); }
HRESULT WINAPI find_by_local_id(const Object*, uint64_t id, Handle* out) { return found(id == kLocalId, out); }
HRESULT WINAPI get_id(const Object*, Handle, uint64_t* out) { return put(out, kXuid); }
HRESULT WINAPI find_by_id(const Object*, uint64_t id, Handle* out) { return found(id == kXuid, out); }
HRESULT WINAPI get_is_guest(const Object*, Handle, bool* out) { return put(out, false); }
// 0: signed in (XUserState::SignedIn).
HRESULT WINAPI get_state(const Object*, Handle, uint32_t* out) { return put(out, 0u); }

// The user's gamertag as the component asked for (XUserGamertagComponent):
// it has no suffix, so the modern suffix is empty and every other component
// (classic, modern, unique modern) is the name itself.
HRESULT WINAPI get_gamertag(const Object*, Handle, uint32_t component, size_t size, char* buffer, size_t* used) {
    constexpr uint32_t kModernSuffix = 2;
    return put_string(component == kModernSuffix ? std::string_view() : kGamertag, size, buffer, used);
}

// Granted; deny reason 0 (none).
HRESULT WINAPI check_privilege(const Object*, Handle, uint32_t, uint32_t, bool* has, uint32_t* reason) {
    if (reason) *reason = 0;
    return put(has, true);
}

// 3: adult (XUserAgeGroup::Adult).
HRESULT WINAPI get_age_group(const Object*, Handle, uint32_t* out) { return put(out, 3u); }

// Every privilege is granted, so there is nothing to resolve.
HRESULT WINAPI resolve_privilege_async(const Object*, Handle, uint32_t, uint32_t, xasync::AsyncBlock* block) {
    return xasync::finished(block, &kResolve, kOk);
}
HRESULT WINAPI resolve_privilege_result(const Object*, xasync::AsyncBlock* block) {
    return xasync::get_result(block, &kResolve, 0, nullptr, nullptr);
}

HRESULT WINAPI token_async(const Object*, Handle, uint32_t, const char*, const char* url, size_t, const void*, size_t,
                           const void*, xasync::AsyncBlock* block) {
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget, "token and signature: offline url=" + as_quoted(text(url).value_or("")));
    return xasync::finished(block, &kToken, kFailedToGetToken);
}
HRESULT WINAPI token_size(const Object*, xasync::AsyncBlock* block, size_t* out) {
    return xasync::get_result_size(block, out);
}
// (`answer` always gets a value, none here: a caller that does not look at the
// result's error would read through what its stack held.)
HRESULT WINAPI token_result(const Object*, xasync::AsyncBlock* block, size_t size, void* buffer, const void** answer,
                            size_t* used) {
    const HRESULT result = xasync::get_result(block, &kToken, size, buffer, used);
    if (answer) *answer = SUCCEEDED(result) ? buffer : nullptr;
    return result;
}

// The user never changes and no device is ever associated, so these
// callbacks are never called.
HRESULT WINAPI register_callback(const Object*, const void*, void*, const void*, uint64_t* out) {
    return put(out, token());
}
bool WINAPI unregister_callback(const Object*, uint64_t, bool) { return true; }

// No input device belongs to a user.
HRESULT WINAPI find_for_device(const Object*, const void*, Handle*) { return kUserNotFound; }

template <class F>
const void* m(F* f) {
    return reinterpret_cast<const void*>(f);
}

// Unset slots (no title seen calls them): maximum users, gamer pictures,
// the UTF-16 token calls, issue resolution.
const void* const kMethods[] = {
    m(&missing_at<0>),              // 0x00 QueryInterface
    m(&add_ref),                    // 0x08 AddRef
    m(&add_ref),                    // 0x10 Release: the object is static
    m(&duplicate),                  // 0x18
    m(&close),                      // 0x20
    m(&compare),                    // 0x28
    m(&missing_at<6>),              // 0x30 maximum users
    m(&add_async),                  // 0x38
    m(&add_result),                 // 0x40
    m(&get_local_id),               // 0x48
    m(&find_by_local_id),           // 0x50
    m(&get_id),                     // 0x58
    m(&find_by_id),                 // 0x60
    m(&get_is_guest),               // 0x68
    m(&get_state),                  // 0x70
    m(&get_gamertag),               // 0x78 older gamertag slot
    m(&missing_at<16>),             // 0x80 gamer picture: begin
    m(&missing_at<17>),             // 0x88 result size
    m(&missing_at<18>),             // 0x90 result
    m(&get_age_group),              // 0x98
    m(&check_privilege),            // 0xa0
    m(&resolve_privilege_async),    // 0xa8 with UI
    m(&resolve_privilege_result),   // 0xb0
    m(&token_async),                // 0xb8 token and signature
    m(&token_size),                 // 0xc0
    m(&token_result),               // 0xc8
    m(&missing_at<26>),             // 0xd0 the same, UTF-16: begin
    m(&missing_at<27>),             // 0xd8 result size
    m(&missing_at<28>),             // 0xe0 result
    m(&missing_at<29>),             // 0xe8 resolve issue with UI: begin
    m(&missing_at<30>),             // 0xf0 result
    m(&missing_at<31>),             // 0xf8 the same, UTF-16: begin
    m(&missing_at<32>),             // 0x100 result
    m(&register_callback),          // 0x108 change event
    m(&unregister_callback),        // 0x110
};
static_assert(sizeof kMethods / sizeof *kMethods == 35);

const void* const kGamertagMethods[] = {
    m(&missing_at<0>),
    m(&add_ref),
    m(&add_ref),
    m(&get_gamertag),  // 0x18
};

const void* const kDeviceMethods[] = {
    m(&missing_at<0>),
    m(&add_ref),
    m(&add_ref),
    m(&find_for_device),      // 0x18
    m(&register_callback),    // 0x20 device association changed
    m(&unregister_callback),  // 0x28
};

const Object kObject{kMethods, "user"};
const Object kGamertagObject{kGamertagMethods, "user gamertag"};
const Object kDeviceObject{kDeviceMethods, "user devices"};

}  // namespace

std::vector<vicious_hle_interface> xuser_interfaces() {
    return {
        {kProvider, kIid, &kObject},
        // The title (2026) asks with the provider's id; its thunks call the
        // same slots with the same arguments (0x108/0x110 change events).
        {kProvider, kProvider, &kObject},
        {kProvider, kGamertagIid, &kGamertagObject},
        {kDeviceProvider, kDeviceIid, &kDeviceObject},
    };
}

}  // namespace vicious::hle
