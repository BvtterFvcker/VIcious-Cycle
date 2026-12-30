// Reads and writes of title memory that must not fault: a page the title
// (or the runtime for it) has unmapped makes the read fail or reads as
// zeros, never a fault. The host calls them through the C exports: read_into, read_title, copy_mapped,
// write_mapped and their pieces.
#include "gpu/mirror/shadow.h"
#include "core/looks.h"

namespace vicious::gpu::mirror {

bool read_to(const uint8_t* src, uint8_t* dst, size_t len, bool in_place);

namespace {

constexpr const char* TARGET = "vicious_gpu::host";

using NtWriteVirtualMemoryFn = LONG(NTAPI*)(HANDLE process, PVOID base, const void* buffer, SIZE_T size,
                                           SIZE_T* written);

// The kernel's write into a process's memory, (process, address, bytes,
// length, written out): an NTSTATUS, negative when a page of the range is
// not there or not writable. It changes no protection.
NtWriteVirtualMemoryFn nt_write() {
    static const NtWriteVirtualMemoryFn f = reinterpret_cast<NtWriteVirtualMemoryFn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtWriteVirtualMemory")));
    return f;
}

// Calls f with the pieces of [start, start + len) cut at multiples of step.
template <typename F>
void for_pieces(size_t start, size_t len, size_t step, F&& f) {
    size_t end = start + len;
    size_t at = start;
    while (at < end) {
        size_t next = std::min((at / step + 1) * step, end);
        f(at, next - at);
        at = next;
    }
}

void read_pieces(const uint8_t* src, uint8_t* dst, size_t len, bool in_place) {
    // Something is unmapped: page by page (64 KiB, then 4 KiB in a piece that
    // fails), zeros for what cannot be read.
    for_pieces(size_t(src), len, 64 << 10, [&](size_t at, size_t n) {
        uint8_t* to = dst + (at - size_t(src));
        if (read_to(reinterpret_cast<const uint8_t*>(at), to, n, in_place)) return;
        for_pieces(at, n, 4 << 10, [&](size_t at, size_t n) {
            uint8_t* to = dst + (at - size_t(src));
            if (!read_to(reinterpret_cast<const uint8_t*>(at), to, n, in_place)) {
#ifdef VICIOUS_DIAGNOSTICS
                copystat_add(CopyStat::Unmapped, n);
#endif
                // Inside the destination, which is mapped.
                std::memset(to, 0, n);
            }
        });
    });
}

// After a failed bulk read into host memory, skip contiguous holes. Never
// cache the query across copies: the title may remap the same address.
void read_sparse(const uint8_t* src, uint8_t* dst, size_t len) {
    VICIOUS_GPU_ZONE("read around unmapped pages");
    size_t offset = 0;
    while (offset < len) {
        const uint8_t* at = src + offset;
        uint8_t* to = dst + offset;
        size_t remaining = len - offset;
        MEMORY_BASIC_INFORMATION info{};
        SIZE_T size;
        {
            VqTimer vq(VQ_HOST_READ_SPARSE);  // VICIOUS_SUBMIT_SPLIT
            size = VirtualQuery(at, &info, sizeof info);
        }
        size_t region_end = size_t(info.BaseAddress) + info.RegionSize;
        if (region_end < size_t(info.BaseAddress)) region_end = SIZE_MAX;
        size_t n = region_end > size_t(at) ? std::min(region_end - size_t(at), remaining) : 0;
        if (size != sizeof info || n == 0) {
            read_pieces(at, to, remaining, true);
            break;
        }
        bool guard = (info.Protect & PAGE_GUARD) != 0;
#ifdef VICIOUS_DIAGNOSTICS
        // A guard page in a copy's range (a thread's stack beside title
        // memory), said once per region.
        if (info.State == MEM_COMMIT && guard) {
            static std::mutex lock;
            static std::vector<size_t> said;
            std::lock_guard g(lock);
            size_t base = size_t(info.AllocationBase);
            if (said.size() < 64 && std::find(said.begin(), said.end(), base) == said.end()) {
                said.push_back(base);
                logf(Level::Debug, TARGET,
                     "title memory copies: a copy spans a guard page, read as zeros (said once per region, the first "
                     "64) copy={:#x}+{:#x} region={:#x}+{:#x} allocation={:#x}",
                     size_t(src), len, size_t(info.BaseAddress), size_t(info.RegionSize), base);
            }
        }
#endif
        // A guard page (a thread's stack beside title memory) holds nothing
        // of the title's GPU data: zeros, without touching it (reading it
        // takes the guard off, or overflows a stack). Two runs found copies of
        // title memory reaching ten guard pages at the bottom of thread
        // stacks (a window at 0, windows in the low heaps), each read through
        // the kernel.
        if (info.State != MEM_COMMIT || info.Protect == PAGE_NOACCESS || guard) {
#ifdef VICIOUS_DIAGNOSTICS
            copystat_add(CopyStat::Unmapped, n);
#endif
            // This path is only used with a writable host destination.
            std::memset(to, 0, n);
        } else if (!read_to(at, to, n, true)) {
            // A mapping may change between query and read.
            read_pieces(at, to, n, true);
        }
        offset += n;
    }
}

}  // namespace

bool on_wine() {
    static const bool wine = [] {
        HMODULE ntdll = GetModuleHandleA("ntdll.dll");
        return ntdll && GetProcAddress(ntdll, "wine_get_version") != nullptr;
    }();
    return wine;
}

bool read_to(const uint8_t* src, uint8_t* dst, size_t len, bool in_place) {
    // In place, with no call into the system (safecopy_read), where the
    // source is known readable; else the kernel, as before.
    if (in_place && safecopy_read(src, dst, len)) return true;
    if (!in_place) {
        safecopy_not_in_place(0, len);
        safecopy_step_read(HOW_TITLE_DST);
    }
    SIZE_T done = 0;
    // The destination is mapped writable memory of len bytes; the kernel
    // checks the source.
    const uint64_t over = watch_changes_over();
    uint64_t started = vm_clock();
    BOOL ok = ReadProcessMemory(GetCurrentProcess(), src, dst, len, &done);
    // A page that was away only while its mapping was changed: read again.
    if (!ok && in_place && watch_change_met(size_t(src), len, over)) {
        ok = ReadProcessMemory(GetCurrentProcess(), src, dst, len, &done);
        static core::Look met;
        if (ok)
            met.seen(TARGET, "a copy met a change of the title's memory and was read again",
                     [&] { return std::format(" (at {:#x}, {} bytes)", size_t(src), len); });
    }
    vm_count_since(Vm::Read, started);
    if (ok && in_place) safecopy_there(src, len);
    return ok != 0;
}

bool read_title(const uint8_t* src, uint8_t* dst, size_t len) {
#ifdef VICIOUS_DIAGNOSTICS
    regions_read_any(size_t(src), len);
#endif
    return read_to(src, dst, len, true);
}

bool read_into(const uint8_t* src, uint8_t* dst, size_t len, std::string_view file, uint32_t line) {
    // In a buffer the GPU owns (the write-combined heap's): counted by reader.
    if (regions_touches_taken(size_t(src), len)) regions_stale_read(size_t(src), len, file, line);
    return read_title(src, dst, len);
}

void copy_mapped(uint8_t* dst, const uint8_t* src, size_t len, bool title_dst, std::string_view file, uint32_t line) {
    VICIOUS_GPU_ZONE_FINE("copy of title memory");
    // A title copy to or from a piece's address is made on the card (the
    // command list's copy of owned memory); here it is refused.
    if (title_dst && (pieces_holds(uint64_t(dst)) || pieces_holds(uint64_t(src)))) {
        pieces_refused(PieceRefused::TitleCopy, uint64_t(dst), len);
        return;
    }
#ifdef VICIOUS_DIAGNOSTICS
    // Into a live piece's system copy: the piece does not see it (counted).
    if (title_dst) pieces_ours(size_t(dst), len, PieceOurs::TitleCopy);
#endif
    // A source in a buffer the GPU owns: its bytes there are not the GPU's;
    // counted by reader.
    if (regions_touches_taken(size_t(src), len)) regions_stale_read(size_t(src), len, file, line);
    if (len == 0) return;
#ifdef VICIOUS_DIAGNOSTICS
    regions_read_any(size_t(src), len);
    if (title_dst) regions_into(size_t(dst), len);
#endif
    // A title destination that is not all mapped is left alone. Asking
    // Windows first (VirtualQuery) walks the page tables to the end of the
    // destination's region: in the title's big blocks that is milliseconds a
    // copy, and it was a seventh of the submitting thread's time in gameplay
    // (one run: 71 of 500 looks). The kernel's copy below says the same when
    // it fails, so the question is only asked then. The kernel writes the
    // destination: it must not be guarded. Its consumers are told when this
    // is dropped, at the function's end, whichever way below the bytes went
    // in.
    std::optional<WatchWriting> written;
    if (title_dst) {
        // A title copy carried out in title memory: buffer objects of the
        // class there leave it.
        vicious_gpu_bufobj_layer_writes(size_t(dst), len);
        written.emplace(watch_writing(size_t(dst), len));
    }
#ifdef VICIOUS_DIAGNOSTICS
    uint64_t moved = vm_clock();
#endif
    // Into title memory: through the kernel (its protection is the title's,
    // or ours just given back; safecopy reads in place only into memory of
    // ours).
    bool whole = read_to(src, dst, len, !title_dst);
#ifdef VICIOUS_DIAGNOSTICS
    copystat_add(CopyStat::MoveUs, vm_micros_since(moved));
#endif
    if (whole) return;
    // The copy failed: a source page is not there, or the destination is not
    // all mapped. Then the destination stays as it is (the kernel may have
    // written its first pages).
    if (title_dst && !vicious_gpu_texture_committed(size_t(dst), len)) return;
#ifdef VICIOUS_DIAGNOSTICS
    copystat_add(CopyStat::Fallbacks, 1);
    uint64_t sparse = vm_clock();
#endif
    if (!title_dst && len >= (64 << 10)) read_sparse(src, dst, len);
    else read_pieces(src, dst, len, !title_dst);
#ifdef VICIOUS_DIAGNOSTICS
    copystat_add(CopyStat::SparseUs, vm_micros_since(sparse));
#endif
}

void write_mapped(uint8_t* dst, const uint8_t* src, size_t len, std::vector<std::pair<size_t, size_t>>* left) {
    // Under Wine, writes into our own process (NtWriteVirtualMemory,
    // WriteProcessMemory) are wineserver requests, thousands a second in
    // gameplay behind one busy server thread; a read of our own process is
    // copied in place, and checks that its destination is writable first. So
    // there the write is a read from the host copy into the title page.
    bool wine = on_wine();
    auto write = [&](size_t at, size_t n) {
        uint64_t started = vm_clock();
        const uint8_t* from = src + (at - size_t(dst));
        SIZE_T done = 0;
        bool ok;
        if (wine) {
            // The source is our mapped host copy; Wine checks the destination
            // before it copies.
            ok = ReadProcessMemory(GetCurrentProcess(), from, reinterpret_cast<void*>(at), n, &done) != 0;
        } else {
            // Elsewhere with the kernel's own call (NtWriteVirtualMemory) and
            // not WriteProcessMemory, which first asks what the pages are (as
            // VirtualQuery does: about 2 ms a call in the title's big pools,
            // see copy_mapped): putting back what shaders wrote cost 1.2-1.9 s
            // a frame for 430-800 pieces, 2 ms each whatever their size. The
            // source is our mapped host copy; the kernel checks the
            // destination and writes nothing it cannot (the caller opened its
            // guards: watch_writing).
            ok = nt_write()(GetCurrentProcess(), reinterpret_cast<void*>(at), from, n, &done) >= 0;
        }
        vm_count_since(Vm::Write, started);
        return ok;
    };
    if (len == 0 || write(size_t(dst), len)) return;
    for_pieces(size_t(dst), len, 64 << 10, [&](size_t at, size_t n) {
        if (write(at, n)) return;
        for_pieces(at, n, 4 << 10, [&](size_t at, size_t n) {
            if (write(at, n)) return;
            if (left) left->emplace_back(at, n);
            shadow_race(7, [&] { return std::format("our write into title memory at {:#x}+{:#x} failed", at, n); });
        });
    });
}

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

int32_t vicious_gpu_titlemem_on_wine(void) { return on_wine() ? 1 : 0; }

int32_t vicious_gpu_titlemem_read_title(const uint8_t* src, uint8_t* dst, size_t len) {
    return read_title(src, dst, len) ? 1 : 0;
}

int32_t vicious_gpu_titlemem_read_into(const uint8_t* src, uint8_t* dst, size_t len, const uint8_t* file,
                                       size_t file_len, uint32_t line) {
    return read_into(src, dst, len, std::string_view(reinterpret_cast<const char*>(file), file_len), line) ? 1 : 0;
}

void vicious_gpu_titlemem_copy_mapped(uint8_t* dst, const uint8_t* src, size_t len, int32_t title_dst,
                                      const uint8_t* file, size_t file_len, uint32_t line) {
    copy_mapped(dst, src, len, title_dst != 0, std::string_view(reinterpret_cast<const char*>(file), file_len), line);
}

}  // extern "C"
