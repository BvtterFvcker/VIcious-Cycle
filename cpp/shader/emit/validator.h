// The DXIL validator of dxil.dll (IDxcValidator), for the offline batch.
// Translated shaders do not need it: they carry the container hash the
// emitter computes. The DLL is VICIOUS_DXIL if set, else the newest Windows
// SDK's bin\<version>\x64\dxil.dll, else whatever LoadLibrary finds.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace vicious::shader::emit {

class Validator {
public:
    // Where dxil.dll is looked for.
    static std::optional<std::filesystem::path> default_path();
    // The validator of `path` (or of dxil.dll on the DLL search path); null
    // with `error` set when it cannot be had.
    static std::unique_ptr<Validator> load(const std::filesystem::path* path, std::string& error);
    // Validates `container` and signs it in place; false with `error` (the
    // validator's text) when it is rejected.
    bool validate(uint8_t* container, size_t len, std::string& error);

    Validator(const Validator&) = delete;
    Validator& operator=(const Validator&) = delete;
    ~Validator();

private:
    explicit Validator(void* object) : object_(object) {}
    void* object_;  // the COM object (one reference held)
};

}  // namespace vicious::shader::emit
