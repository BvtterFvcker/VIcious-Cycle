// A call whose faults in other modules' code become a refusal (guarded.cpp:
// a pipeline's creation, in the driver's shader compiler).
#pragma once

#include <windows.h>

#include <cstdint>

namespace vicious::gpu::pipeline {

struct Fault {
    uint32_t code = 0;    // 0: none taken
    uintptr_t at = 0;     // the instruction
    HMODULE in = nullptr;  // its module
    uintptr_t with = 0;   // the address read or written, where it was that
};

inline constexpr DWORD CPP_THROWN = 0xE06D7363;

// Whether a fault is one to take: a bad read, write or jump, a page that
// could not be read in, an instruction there is none of, a division by zero
// or an error thrown and caught by nobody, in a module that is not `own`. (A
// stack that ran over is not: there is no room left to go on in.)
inline int fault_taken(const EXCEPTION_POINTERS* info, HMODULE own, Fault* fault) {
    const EXCEPTION_RECORD& r = *info->ExceptionRecord;
    HMODULE in = nullptr;
    switch (r.ExceptionCode) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
        if (!GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                static_cast<const wchar_t*>(r.ExceptionAddress), &in))
            return EXCEPTION_CONTINUE_SEARCH;
        break;
    case CPP_THROWN:
        // (raised in the system's code; the thrower's module is with it)
        if (r.NumberParameters < 4) return EXCEPTION_CONTINUE_SEARCH;
        in = reinterpret_cast<HMODULE>(r.ExceptionInformation[3]);
        break;
    default: return EXCEPTION_CONTINUE_SEARCH;
    }
    if (!in || in == own) return EXCEPTION_CONTINUE_SEARCH;
    fault->code = r.ExceptionCode;
    fault->at = reinterpret_cast<uintptr_t>(r.ExceptionAddress);
    fault->in = in;
    const bool address = r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION || r.ExceptionCode == EXCEPTION_IN_PAGE_ERROR;
    fault->with = address && r.NumberParameters >= 2 ? r.ExceptionInformation[1] : 0;
    return EXCEPTION_EXECUTE_HANDLER;
}

// `make(with)`; E_FAIL, and `fault` filled, when it ended in a fault taken.
// (Nothing with a destructor in here: the fault's unwinding passes it.)
inline HRESULT fault_guarded(HRESULT (*make)(void*), void* with, HMODULE own, Fault* fault) {
    __try {
        return make(with);
    } __except (fault_taken(GetExceptionInformation(), own, fault)) {
        return E_FAIL;
    }
}

}  // namespace vicious::gpu::pipeline
