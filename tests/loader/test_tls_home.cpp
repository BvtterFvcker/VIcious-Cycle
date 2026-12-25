// The title's thread-locals at the start of our own block
// (cpp/loader/tls_home.cpp).
//
// test_tls_home              a block of values given to threads that ran
//                            before, to ones that start meanwhile and to
//                            ones that start after, with our own
//                            thread-locals as they were
// test_tls_home <image.dll>  the title's prepared exe mapped as the runtime
//                            maps it: its code byte for byte as in the file,
//                            and its own code finding the block
#include <windows.h>
#include <intrin.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "bridge/loader.h"

namespace {

std::atomic<int> failures{0};

void check(bool ok, const char* what) {
    if (ok) return;
    if (failures.fetch_add(1) < 20) std::printf("FAIL %s\n", what);
}

// Thread-locals of our own: a plain one with a value, one made at first use.
thread_local uint64_t plain = 0x1122334455667788;
thread_local std::string made = "made on this thread";

// What the title's code does: entry 0 of the thread's array.
uint8_t* block() { return *reinterpret_cast<uint8_t**>(__readgsqword(0x58)); }

bool holds(const std::vector<uint8_t>& want) { return std::memcmp(block(), want.data(), want.size()) == 0; }

bool ours_as_new() { return plain == 0x1122334455667788 && made == "made on this thread"; }

int blocks() {
    constexpr size_t kRaw = 0x1480, kZero = 0x40;
    std::vector<uint8_t> want(kRaw + kZero, 0);
    for (size_t i = 0; i < kRaw; ++i) want[i] = uint8_t(i * 7 + 1);
    check(reinterpret_cast<uint8_t*>(&plain) >= block() + vicious_loader_tls_room(), "a thread-local of ours in the room");
    check(reinterpret_cast<uint8_t*>(&made) >= block() + vicious_loader_tls_room(), "a thread-local of ours in the room");
    bool empty = true;
    for (size_t i = 0; i < vicious_loader_tls_room(); ++i) empty = empty && block()[i] == 0;
    check(empty, "the room is not empty at the start");

    size_t others = 0;
    const char* why = "";
    check(!vicious_loader_tls_home(want.data(), vicious_loader_tls_room() + 1, 0, 16, &others, &why), "too large a block taken");
    check(!vicious_loader_tls_home(want.data(), kRaw, kZero, 4096, &others, &why), "too large an alignment taken");
    check(block()[0] == 0, "a refused block written");

    // Threads that run before, with values of their own in our thread-locals.
    constexpr int kBefore = 24, kDuring = 400, kAfter = 24;
    std::atomic<int> ready{0};
    std::atomic<bool> done{false};
    std::vector<std::thread> threads;
    for (int i = 0; i < kBefore; ++i)
        threads.emplace_back([&, i] {
            check(ours_as_new(), "our thread-locals before");
            plain = uint64_t(i);
            made = std::to_string(i);
            ready.fetch_add(1);
            while (!done.load()) Sleep(0);
            check(holds(want), "a thread that ran before lacks the values");
            check(plain == uint64_t(i) && made == std::to_string(i), "our thread-locals on a thread that ran before");
        });
    while (ready.load() != kBefore) Sleep(0);
    // Threads that start while the values are being given out.
    std::vector<std::thread> during;
    std::thread starter([&] {
        for (int i = 0; i < kDuring; ++i)
            during.emplace_back([&] {
                while (!done.load()) Sleep(0);
                check(holds(want), "a thread that started meanwhile lacks the values");
                check(ours_as_new(), "our thread-locals on a thread that started meanwhile");
            });
    });
    Sleep(5);
    const int32_t taken = vicious_loader_tls_home(want.data(), kRaw, kZero, 16, &others, &why);
    if (!taken) std::printf("not taken: %s\n", why);
    check(taken == 1, "the block is not taken");
    const size_t given = others;
    done.store(true);
    check(others >= size_t(kBefore), "threads that ran before not counted");
    check(holds(want), "the calling thread lacks the values");
    check(ours_as_new(), "our thread-locals on the calling thread");
    starter.join();
    for (std::thread& t : during) t.join();
    for (std::thread& t : threads) t.join();
    // Threads that start later have the values, each its own copy.
    for (int i = 0; i < kAfter; ++i)
        std::thread([&, i] {
            check(holds(want), "a thread that started after lacks the values");
            check(ours_as_new(), "our thread-locals on a thread that started after");
            std::memset(block(), i, want.size());
            check(ours_as_new(), "our thread-locals after the block was written");
        }).join();
    check(holds(want), "another thread's writes in this thread's block");
    check(!vicious_loader_tls_home(want.data(), kRaw, kZero, 16, &others, &why), "a second block taken");
    std::printf("%d threads before, %d meanwhile, %d after; %zu given; %d failures\n", kBefore, kDuring, kAfter, given,
                failures.load());
    return failures ? 1 : 0;
}

int image(const char* path) {
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(f)), {});
    if (file.empty()) {
        std::printf("no prepared image: skipped\n");
        return 77;
    }
    const HMODULE module = LoadLibraryExA(path, nullptr, 0);
    if (!module) {
        std::printf("the image was not loaded: %lu\n", GetLastError());
        return 1;
    }
    const uintptr_t base = reinterpret_cast<uintptr_t>(module);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + size_t(reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew));
    const auto& tls = *reinterpret_cast<const IMAGE_TLS_DIRECTORY64*>(
        base + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS].VirtualAddress);
    auto* index = reinterpret_cast<uint32_t*>(tls.AddressOfIndex);
    std::vector<const IMAGE_SECTION_HEADER*> sections;
    const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
        if (s[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) sections.push_back(&s[i]);
    const uint32_t given = *index;
    check(given != 0, "Windows gave the image our index");
    const char* why = "";
    check(vicious_loader_tls_redirect(base, index, &why) == 1, "the redirect failed");
    check(vicious_loader_title_tls_index() == 0, "the title's index");
    check(*index == 0, "the index is not 0");
    for (const IMAGE_SECTION_HEADER* c : sections)
        check(std::memcmp(reinterpret_cast<const void*>(base + c->VirtualAddress), file.data() + c->PointerToRawData,
                          c->Misc.VirtualSize < c->SizeOfRawData ? c->Misc.VirtualSize : c->SizeOfRawData) == 0,
              "the code differs from the file's");
    const size_t size = size_t(tls.EndAddressOfRawData - tls.StartAddressOfRawData);
    const std::vector<uint8_t> want(reinterpret_cast<const uint8_t*>(tls.StartAddressOfRawData),
                                    reinterpret_cast<const uint8_t*>(tls.EndAddressOfRawData));
    // `mov eax, [_tls_index]; mov rcx, gs:[0x58]; mov rax, [rcx + rax*8];
    // cmp byte [rax + 8], 0; je initializer; ret`: with the byte set it only
    // returns the block.
    const auto find = reinterpret_cast<uint8_t* (*)()>(base + 0x9f4920);
    const auto on_a_thread = [&] {
        uint8_t* const its = reinterpret_cast<uint8_t**>(__readgsqword(0x58))[0];
        check(std::memcmp(its, want.data(), want.size()) == 0, "a thread lacks the image's values");
        its[8] = 1;
        check(find() == its, "the image's code finds another block");
    };
    on_a_thread();
    std::thread(on_a_thread).join();
    std::printf("the image's %zu bytes; %d failures\n", size, failures.load());
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) { return argc > 1 ? image(argv[1]) : blocks(); }
