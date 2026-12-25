// Text made and written while the process fails (crash.cpp): nothing here
// asks for the heap, a C stream or the Windows loader's lock, any of which
// the thread that faulted, or one that will never run again, may hold.
#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace vicious::loader {

// One line, made in place. What does not fit is left out.
class Line {
public:
    Line& add(std::string_view text);
    // `0x` and the value, at least `digits` long.
    Line& hex(uint64_t value, size_t digits = 1);
    // Two hex digits.
    Line& byte(uint8_t value);
    // The value, spaces after it up to `width`.
    Line& dec(uint64_t value, size_t width = 1);
    // An address as `module+rva`, or bare where no image lies.
    Line& place(uintptr_t address);
    std::string_view view() const { return {text_, len_}; }
    void clear() { len_ = 0; }

private:
    static constexpr size_t kRoom = 1024;
    char text_[kRoom];
    size_t len_ = 0;
};

// The file the image at `address` was mapped from, as the kernel names it, into
// `out` (`room` units); its length, 0 for none. Waits for no lock.
size_t mapped_file(uintptr_t address, wchar_t* out, size_t room);

// Whole at once, to `file`; nothing for a handle that is none.
void write_out(HANDLE file, std::string_view text);

}  // namespace vicious::loader
