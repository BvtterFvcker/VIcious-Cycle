// Good paw for mammoth leafs (hle/xmem.cpp digs big beast's ponds of them where man holds it).
#include "app/bigpages.h"

#include <windows.h>
#include <ntsecapi.h>
#include <sddl.h>

#include <cstdio>
#include <vector>

namespace vicious::app {

namespace {

bool holds(HANDLE token) {
    LUID wanted{};
    DWORD size = 0;
    if (!LookupPrivilegeValueW(nullptr, L"SeLockMemoryPrivilege", &wanted)) return false;
    GetTokenInformation(token, TokenPrivileges, nullptr, 0, &size);
    std::vector<uint8_t> room(size);
    if (size == 0 || !GetTokenInformation(token, TokenPrivileges, room.data(), size, &size)) return false;
    const auto& all = *reinterpret_cast<const TOKEN_PRIVILEGES*>(room.data());
    for (DWORD i = 0; i < all.PrivilegeCount; ++i)
        if (all.Privileges[i].Luid.LowPart == wanted.LowPart && all.Privileges[i].Luid.HighPart == wanted.HighPart) return true;
    return false;
}

int held() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return 5;
    int out = holds(token) ? 0 : 5;
    // Administrator's plain grip hides what his full one holds.
    TOKEN_LINKED_TOKEN full{};
    DWORD size = 0;
    if (out != 0 && GetTokenInformation(token, TokenLinkedToken, &full, sizeof full, &size)) {
        if (holds(full.LinkedToken)) out = 4;
        CloseHandle(full.LinkedToken);
    }
    CloseHandle(token);
    return out;
}

}  // Namespace

int big_pages(const std::string& how, const std::string& account) {
    if (how.empty()) return held();
    PSID who = nullptr;
    // (Just man's own tribe tag: no pack, no big tribe's.)
    if (!account.starts_with("S-1-5-21-") && !account.starts_with("S-1-12-1-")) return 2;
    if (!ConvertStringSidToSidA(account.c_str(), &who)) return 2;
    LSA_OBJECT_ATTRIBUTES none{};
    LSA_HANDLE policy = nullptr;
    wchar_t name[] = L"SeLockMemoryPrivilege";
    LSA_UNICODE_STRING right{USHORT(sizeof name - sizeof(wchar_t)), USHORT(sizeof name), name};
    NTSTATUS r = LsaOpenPolicy(nullptr, &none, POLICY_LOOKUP_NAMES | POLICY_CREATE_ACCOUNT, &policy);
    if (r == 0) {
        r = how == "on" ? LsaAddAccountRights(policy, who, &right, 1) : LsaRemoveAccountRights(policy, who, FALSE, &right, 1);
        LsaClose(policy);
    }
    LocalFree(who);
    // (Taken from one that no had it: gone all the same.)
    const ULONG error = LsaNtStatusToWinError(r);
    if (error == ERROR_SUCCESS || (how == "off" && error == ERROR_FILE_NOT_FOUND)) return 0;
    std::printf("Windows refused it (error %lu)\n", error);
    return 1;
}

}  // Namespace vicious::app
