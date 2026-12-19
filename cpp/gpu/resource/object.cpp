// What every console graphics object starts with: a function table
// pointer, bookkeeping bits and a reference count. Tables begin with
// IUnknown's three slots. Our objects are static and never destroyed.
//
// The layout is `Object` (cpp\gpu\common.h); here are the methods every table shares, the
// answers to interface queries, the private data and names of objects,
// and the slots no module fills, which say once that they were called.
#include "gpu/resource/resource.h"

#include <algorithm>
#include <array>
#include <map>
#include <unordered_map>
#include <utility>

namespace vicious::gpu::resource {

namespace {

constexpr std::string_view OBJECT_TARGET = "vicious_gpu::object";

constexpr size_t OBJECT_KIND_COUNT = 16;
constexpr const char* OBJECT_KINDS[OBJECT_KIND_COUNT] = {
    "device",
    "DXGI device",
    "adapter",
    "factory",
    "output",
    "heap",
    "resource",
    "fence",
    "command queue",
    "command allocator",
    "command list",
    "descriptor heap",
    "root signature",
    "query heap",
    "command signature",
    "pipeline state",
};

const char* object_kind_text(size_t kind) {
    return OBJECT_KINDS[kind < OBJECT_KIND_COUNT ? kind : COMMAND_SIGNATURE];
}

constexpr size_t OBJECT_SLOTS = 160;

/// Which unwritten slots have been reported; each is logged once.
std::atomic<bool> OBJECT_REPORTED[OBJECT_KIND_COUNT][OBJECT_SLOTS];

/// An interface id as text, as in its registry form (lower case).
std::string iid_text(const uint8_t* g) {
    uint32_t a = uint32_t(g[0]) | uint32_t(g[1]) << 8 | uint32_t(g[2]) << 16 | uint32_t(g[3]) << 24;
    uint32_t b = uint32_t(g[4]) | uint32_t(g[5]) << 8;
    uint32_t c = uint32_t(g[6]) | uint32_t(g[7]) << 8;
    std::string d;
    for (size_t i = 8; i < 16; i++) d += std::format("{:02x}", g[i]);
    return std::format("{:08x}-{:04x}-{:04x}-{}-{}", a, b, c, d.substr(0, 4), d.substr(4));
}

/// UTF-16 as UTF-8, a lone surrogate as U+FFFD.
std::string utf16_text(const uint16_t* s, size_t n) {
    std::string out;
    out.reserve(n);
    auto put = [&out](uint32_t c) {
        if (c < 0x80) {
            out += char(c);
        } else if (c < 0x800) {
            out += char(0xc0 | (c >> 6));
            out += char(0x80 | (c & 0x3f));
        } else if (c < 0x10000) {
            out += char(0xe0 | (c >> 12));
            out += char(0x80 | ((c >> 6) & 0x3f));
            out += char(0x80 | (c & 0x3f));
        } else {
            out += char(0xf0 | (c >> 18));
            out += char(0x80 | ((c >> 12) & 0x3f));
            out += char(0x80 | ((c >> 6) & 0x3f));
            out += char(0x80 | (c & 0x3f));
        }
    };
    for (size_t i = 0; i < n; i++) {
        uint32_t u = s[i];
        if (u >= 0xd800 && u < 0xdc00 && i + 1 < n && s[i + 1] >= 0xdc00 && s[i + 1] < 0xe000) {
            put(0x10000 + ((u - 0xd800) << 10) + (uint32_t(s[i + 1]) - 0xdc00));
            i++;
        } else if (u >= 0xd800 && u < 0xe000) {
            put(0xfffd);
        } else {
            put(u);
        }
    }
    return out;
}

using PrivateKey = std::pair<uintptr_t, std::array<uint8_t, 16>>;

/// Private data of every object, by object address and id.
/// (Made once and never destroyed: objects are still let go while the program ends.)
std::mutex& object_private_lock = *new std::mutex;
std::map<PrivateKey, std::vector<uint8_t>>& OBJECT_PRIVATE = *new std::map<PrivateKey, std::vector<uint8_t>>;

PrivateKey private_key_of(const void* self, const uint8_t* id) {
    PrivateKey k{reinterpret_cast<uintptr_t>(self), {}};
    std::memcpy(k.second.data(), id, 16);
    return k;
}

/// The names the title gave its objects, by object, while host objects are
/// named (`host::names_on`): each is taken by the naming of the
/// object's host copy ([`object_title_name`]).
std::mutex& object_named_lock = *new std::mutex;
std::unordered_map<uintptr_t, std::string>& OBJECT_NAMED = *new std::unordered_map<uintptr_t, std::string>;

/// Whether host objects are named (`host::names_on`, asked once
/// there too).
bool object_names_on() {
    static const bool on = vicious_gpu_object_names_on() != 0;
    return on;
}

/// Logged once per slot, with the caller's offset in its module (the title
/// image for title calls): the return address `skip` frames up from here.
/// Kept a call of its own (never inlined), so that the count holds.
__declspec(noinline) void report_missing_slot(size_t kind, size_t slot, unsigned long skip) {
    if (kind >= OBJECT_KIND_COUNT || slot >= OBJECT_SLOTS) return;
    if (OBJECT_REPORTED[kind][slot].exchange(true, std::memory_order_relaxed)) return;
    if (!enabled(Level::Warn, OBJECT_TARGET)) return;
    std::string caller;
    void* frame = nullptr;
    if (RtlCaptureStackBackTrace(skip, 1, &frame, nullptr) == 1) {
        HMODULE module = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               static_cast<LPCWSTR>(frame), &module) != 0)
            caller = std::format("+{:#x}", reinterpret_cast<uintptr_t>(frame) - reinterpret_cast<uintptr_t>(module));
        else
            caller = std::format("{}", static_cast<const void*>(frame));
    }
    logf(Level::Warn, OBJECT_TARGET, "method: not implemented object=\"{}\" slot={:#x} caller=\"{}\"",
         OBJECT_KINDS[kind], slot * 8, caller);
}

/// A slot no module fills, of kind `K` at `SLOT`: logged once and fails.
/// Wrong for a slot that returns a value instead of an `HRESULT`. Its
/// caller is two frames up from the report (the report, this).
template <size_t K, size_t SLOT>
__declspec(noinline) HRESULT missing_slot() {
    report_missing_slot(K, SLOT, 2);
    return E_NOTIMPL;
}

using MissingSlot = HRESULT (*)();

template <size_t K, size_t... S>
constexpr std::array<MissingSlot, sizeof...(S)> missing_slot_row(std::index_sequence<S...>) {
    return {{&missing_slot<K, S>...}};
}

template <size_t... K>
constexpr std::array<std::array<MissingSlot, OBJECT_SLOTS>, sizeof...(K)> missing_slot_rows(
    std::index_sequence<K...>) {
    return {{missing_slot_row<K>(std::make_index_sequence<OBJECT_SLOTS>{})...}};
}

/// Every kind's slots that log and fail; constant, so that tables made
/// while the program starts (`Table`) find them filled.
constexpr std::array<std::array<MissingSlot, OBJECT_SLOTS>, OBJECT_KIND_COUNT> MISSING_SLOTS =
    missing_slot_rows(std::make_index_sequence<OBJECT_KIND_COUNT>{});

}  // namespace

uint32_t object_add_ref(const Object* self) {
    return const_cast<Object*>(self)->refs.fetch_add(1, std::memory_order_relaxed) + 1;
}

uint32_t object_release(const Object* self) {
    auto& refs = const_cast<Object*>(self)->refs;
    uint32_t n = refs.load(std::memory_order_relaxed);
    while (n != 0 && !refs.compare_exchange_weak(n, n - 1, std::memory_order_relaxed, std::memory_order_relaxed)) {
    }
    return refs.load(std::memory_order_relaxed);
}

uint32_t object_let_go(const Object* self) {
    auto& refs = const_cast<Object*>(self)->refs;
    uint32_t n = refs.load(std::memory_order_acquire);
    while (n != 0 && !refs.compare_exchange_weak(n, n - 1, std::memory_order_acq_rel, std::memory_order_acquire)) {
    }
    return n;
}

HRESULT object_answer(size_t kind, const uint8_t* iid, const void* found, const void** out) {
    if (!out) return E_POINTER;
    if (found) {
        object_add_ref(static_cast<const Object*>(found));
        *out = found;
        return S_OK;
    }
    if (enabled(Level::Warn, OBJECT_TARGET)) {
        std::string text = iid ? iid_text(iid) : std::string();
        log(Level::Warn, OBJECT_TARGET,
            std::format("interface: not known, none is given object=\"{}\" iid={}", object_kind_text(kind), text));
    }
    *out = nullptr;
    return E_NOINTERFACE;
}

bool object_is(const uint8_t* iid, const Iid* known, size_t n) {
    if (!iid) return false;
    for (size_t i = 0; i < n; i++)
        if (std::memcmp(iid, known[i].b, 16) == 0) return true;
    return false;
}

HRESULT object_hand_out(size_t kind, const void* object, const uint8_t* iid, const Iid* known, size_t n,
                        const void** out, bool& taken) {
    taken = false;
    if (!object_is(iid, known, n)) return object_answer(kind, iid, nullptr, out);
    // Asked only whether creation would succeed.
    if (!out) return S_FALSE;
    taken = true;
    return object_answer(kind, iid, object, out);
}

void object_forget(const void* self) {
    std::lock_guard g(object_private_lock);
    PrivateKey from{reinterpret_cast<uintptr_t>(self), {}};
    auto end = reinterpret_cast<uintptr_t>(self) == UINTPTR_MAX
                   ? OBJECT_PRIVATE.end()
                   : OBJECT_PRIVATE.lower_bound(PrivateKey{reinterpret_cast<uintptr_t>(self) + 1, {}});
    OBJECT_PRIVATE.erase(OBJECT_PRIVATE.lower_bound(from), end);
}

HRESULT object_get_private_data(const Object* self, const uint8_t* id, uint32_t* size, uint8_t* data) {
    if (!id || !size) return E_INVALIDARG;
    std::lock_guard g(object_private_lock);
    auto found = OBJECT_PRIVATE.find(private_key_of(self, id));
    if (found == OBJECT_PRIVATE.end()) {
        *size = 0;
        return NOT_FOUND;
    }
    const std::vector<uint8_t>& value = found->second;
    uint32_t len = uint32_t(value.size());
    uint32_t room = std::exchange(*size, len);
    if (!data) return S_OK;
    if (room < len) return MORE_DATA;
    if (!value.empty()) std::memcpy(data, value.data(), value.size());
    return S_OK;
}

HRESULT object_set_private_data(const Object* self, const uint8_t* id, uint32_t size, const uint8_t* data) {
    if (!id) return E_INVALIDARG;
    std::lock_guard g(object_private_lock);
    if (!data)
        OBJECT_PRIVATE.erase(private_key_of(self, id));
    else
        OBJECT_PRIVATE.insert_or_assign(private_key_of(self, id), std::vector<uint8_t>(data, data + size));
    return S_OK;
}

void object_d3d12_object(const void** table, size_t n) {
    if (n > 3) table[3] = reinterpret_cast<const void*>(&vicious_gpu_object_get_private_data);  // 0x18
    if (n > 4) table[4] = reinterpret_cast<const void*>(&vicious_gpu_object_set_private_data);  // 0x20
    if (n > 6) table[6] = reinterpret_cast<const void*>(&vicious_gpu_object_set_name);          // 0x30
}

std::optional<std::string> object_title_name(const void* self) {
    std::lock_guard g(object_named_lock);
    auto found = OBJECT_NAMED.find(reinterpret_cast<uintptr_t>(self));
    if (found == OBJECT_NAMED.end()) return std::nullopt;
    std::string name = std::move(found->second);
    OBJECT_NAMED.erase(found);
    return name;
}

HRESULT object_set_name(const Object* self, const uint16_t* name) {
    std::string text;
    if (name) {
        size_t len = 0;
        while (name[len] != 0) len++;
        text = utf16_text(name, len);
    }
    logf(Level::Trace, OBJECT_TARGET, "object: named object={} name={}", static_cast<const void*>(self), text);
    if (object_names_on() && !text.empty()) {
        static std::atomic<bool> counted{false};
        if (!counted.exchange(true, std::memory_order_relaxed))
            logf(Level::Debug, OBJECT_TARGET, "object names: the title names its objects, the first name={}", text);
        std::lock_guard g(object_named_lock);
        OBJECT_NAMED.insert_or_assign(reinterpret_cast<uintptr_t>(self), std::move(text));
    }
    return S_OK;
}

HRESULT object_parent_device(const Object*, const uint8_t* iid, const void** out) {
    const void* device = vicious_gpu_device();
    return object_answer(DEVICE, iid, vicious_gpu_device_is(iid) != 0 ? device : nullptr, out);
}

HRESULT object_ignore() { return S_OK; }

void object_missing_table(size_t kind, const void** table, size_t n) {
    const auto& row = MISSING_SLOTS[kind < OBJECT_KIND_COUNT ? kind : COMMAND_SIGNATURE];
    for (size_t i = 0; i < n && i < OBJECT_SLOTS; i++) table[i] = reinterpret_cast<const void*>(row[i]);
    if (n > 1) table[1] = reinterpret_cast<const void*>(&vicious_gpu_object_add_ref);
    if (n > 2) table[2] = reinterpret_cast<const void*>(&vicious_gpu_object_release);
}

}  // namespace vicious::gpu::resource

using namespace vicious::gpu::resource;

extern "C" {

// The defaults of a table of kind `kind`: every slot logs and fails, but
// AddRef and Release, and with `d3d12` the object methods and the parent
// device. A kind past those known gets the command signature's.
void vicious_gpu_table(size_t kind, int32_t d3d12, const void** out, size_t n) {
    const void* f[OBJECT_SLOTS];
    object_missing_table(kind, f, OBJECT_SLOTS);
    if (d3d12 != 0) {
        object_d3d12_object(f, OBJECT_SLOTS);
        f[7] = reinterpret_cast<const void*>(&vicious_gpu_object_parent_device);  // 0x38
    }
    std::memcpy(out, f, std::min(n, OBJECT_SLOTS) * sizeof(const void*));
}

vicious_gpu_hresult vicious_gpu_answer(size_t kind, const uint8_t* iid, const void* found, const void** out) {
    return object_answer(kind, iid, found, out);
}

// An object made elsewhere is freed: its private data goes.
void vicious_gpu_object_gone(const void* object) { object_forget(object); }

uint32_t vicious_gpu_object_add_ref(const void* self) { return object_add_ref(static_cast<const Object*>(self)); }

uint32_t vicious_gpu_object_release(const void* self) { return object_release(static_cast<const Object*>(self)); }

uint32_t vicious_gpu_object_let_go(const void* self) { return object_let_go(static_cast<const Object*>(self)); }

vicious_gpu_hresult vicious_gpu_object_get_private_data(const void* self, const uint8_t* id, uint32_t* size,
                                                        uint8_t* data) {
    return object_get_private_data(static_cast<const Object*>(self), id, size, data);
}

// Null data removes the entry.
vicious_gpu_hresult vicious_gpu_object_set_private_data(const void* self, const uint8_t* id, uint32_t size,
                                                        const uint8_t* data) {
    return object_set_private_data(static_cast<const Object*>(self), id, size, data);
}

vicious_gpu_hresult vicious_gpu_object_set_name(const void* self, const uint16_t* name) {
    return object_set_name(static_cast<const Object*>(self), name);
}

vicious_gpu_hresult vicious_gpu_object_parent_device(const void* self, const uint8_t* iid, const void** out) {
    return object_parent_device(static_cast<const Object*>(self), iid, out);
}

vicious_gpu_hresult vicious_gpu_object_ignore(void) { return object_ignore(); }

// The slots of `kind` at `slot` that no module fills (`object` `missing`):
// the caller is three frames up from the report (the report, this, the
// slot).
__declspec(noinline) vicious_gpu_hresult vicious_gpu_object_missing(size_t kind, size_t slot) {
    report_missing_slot(kind, slot, 3);
    return E_NOTIMPL;
}

}  // extern "C"
