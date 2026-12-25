// The loader's calls with the hook tables' types (place.h).
#include "app/place.h"

#include <cstring>

#include "app/title.h"
#include "bridge/loader.h"

namespace vicious::app::place {

namespace {

std::string why(int32_t code, uintptr_t value) {
    return code == 0 ? std::string() : hle::detour_error_text(code, value);
}

}  // namespace

bool known_build(std::string_view blake3_hex) { return same_hash({BUILD.data(), BUILD.size()}, blake3_hex); }

bool same(uintptr_t at, Code code) {
    return std::memcmp(reinterpret_cast<const void*>(at), code.data(), code.size()) == 0;
}

bool same(uintptr_t base, const vicious_game_hooks_function& f) {
    return same(base + f.rva, Code(f.entry.ptr, f.entry.len));
}

std::string detour(uintptr_t target, Code entry, Hook hook, Original original) {
    uintptr_t value = 0;
    return why(vicious_loader_detour(target, entry.data(), entry.size(), nullptr, 0, hook.at, original.at, &value), value);
}

std::string detour(uintptr_t base, const vicious_game_hooks_function& f, Hook hook, Original original) {
    uintptr_t value = 0;
    return why(vicious_loader_detour(base + f.rva, f.entry.ptr, f.entry.len, f.rip_relative.ptr, f.rip_relative.len,
                                     hook.at, original.at, &value),
               value);
}

std::string detour_within(uintptr_t target, uintptr_t end, Hook hook, Original original) {
    uintptr_t value = 0;
    return why(vicious_loader_detour_found(target, end, hook.at, original.at, &value), value);
}

std::string replace(uintptr_t base, const vicious_game_hooks_function& f, Hook hook) {
    uintptr_t value = 0;
    return why(vicious_loader_replace(base + f.rva, f.entry.ptr, f.entry.len, hook.at, &value), value);
}

std::string call(uintptr_t target, const uint8_t (&old)[5], Hook hook) {
    uintptr_t value = 0;
    return why(vicious_loader_call_site(target, old, hook.at, &value), value);
}

std::string stub(uintptr_t target, Code old, Code stub) {
    uintptr_t value = 0;
    return why(vicious_loader_call_stub(target, old.data(), old.size(), stub.data(), stub.size(), &value), value);
}

std::string patch(uintptr_t at, Code old, Code now) {
    uintptr_t value = 0;
    return why(vicious_loader_patch(at, old.data(), old.size(), now.data(), now.size(), &value), value);
}

std::string at_text(const char* name, uintptr_t rva) { return std::string(name) + " at title+" + hle::hex(rva); }

bool hooked(std::string_view target, uintptr_t base, const char* name, const vicious_game_hooks_function& f, Hook hook,
            Original original, std::string_view purpose, std::string_view without, hle::Level lost) {
    std::string line = "hook: " + at_text(name, f.rva);
    if (const std::string error = detour(base, f, hook, original); !error.empty()) {
        hle::log(lost, target, line + " not placed: " + error + (without.empty() ? "" : "; ") + std::string(without));
        return false;
    }
    hle::log(hle::Level::Debug, target, line + " (" + std::string(purpose) + ")");
    return true;
}

const Function* other_code(uintptr_t base, std::span<const Function> functions) {
    for (const Function& f : functions)
        if (!same(base, *f.title)) return &f;
    return nullptr;
}

std::string replace_all(uintptr_t base, std::span<const Function> functions, std::string_view target,
                        std::string_view piece) {
    for (const Function& f : functions) {
        const std::string where = at_text(f.name, f.title->rva);
        if (const std::string error = replace(base, *f.title, f.hook); !error.empty())
            return where + " not replaced after its entry was compared: " + error;
        hle::log(hle::Level::Debug, target, "hook: " + where + " replaced (" + std::string(piece) + ")");
    }
    return {};
}

}  // namespace vicious::app::place
