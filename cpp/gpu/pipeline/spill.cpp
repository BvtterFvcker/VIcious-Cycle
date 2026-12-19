// Bytes the RAM manager may let go and read again (memman.cpp): shader
// containers and the host code of their translations.
//
// With VICIOUS_MEM unset a Spillable is a plain vector, read by borrow:
// nothing differs from before. With it set (any mode) the bytes are shared
// by count behind a short lock, stamped at each read (Slot::last_s); in
// verify and 1 the manager's worker may write them to a spill file keyed by
// their BLAKE3 and drop them (Slot::release); the next read, on whatever
// thread asks, reads the file back and checks its BLAKE3 against the key
// before anything uses it (Spillable::get).
//
// A release never takes bytes a reader holds: the worker only try-locks the
// slot, and lets the bytes go only while the slot's count is the only one
// (a reader takes a count under the lock, so none can appear meanwhile).
#include "gpu/pipeline/shared.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::memman::spill";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;
using Key = std::array<uint8_t, 32>;

std::atomic<uint64_t> stats_[2][S_N];

thread_local bool worker_ = false;

uint32_t saturating_sub(uint32_t a, uint32_t b) { return a > b ? a - b : 0; }

// ---- files

// The system's temporary folder.
fs::path temp_dir() {
    using GetTempPath2 = DWORD(WINAPI*)(DWORD, LPWSTR);
    static const auto get2 = reinterpret_cast<GetTempPath2>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetTempPath2W")));
    wchar_t buf[MAX_PATH + 1];
    const DWORD n = get2 ? get2(DWORD(std::size(buf)), buf) : GetTempPathW(DWORD(std::size(buf)), buf);
    return fs::path(std::wstring(buf, n < std::size(buf) ? n : 0));
}

// The run's spill folder: VICIOUS_MEM_SPILL or the system's temporary
// folder, then vicious-mem-<process id>; removed at exit.
const fs::path* dir() {
    static const std::optional<fs::path> d = []() -> std::optional<fs::path> {
        const auto set = env_os("VICIOUS_MEM_SPILL");
        const fs::path base = set ? fs::path(*set) : temp_dir();
        const fs::path dir = base / std::format(L"vicious-mem-{}", GetCurrentProcessId());
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (ec) {
            logf(Level::Warn, TARGET,
                 "VICIOUS_MEM: no spill folder, nothing is let go that would need one error={} dir={}",
                 os_error_text(uint32_t(ec.value())), display(dir));
            return std::nullopt;
        }
        return dir;
    }();
    return d ? &*d : nullptr;
}

// A pack's open file.
struct File {
    HANDLE h;
    explicit File(HANDLE handle) : h(handle) {}
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    ~File() { CloseHandle(h); }
};

struct KeyHash {
    size_t operator()(const Key& k) const {
        size_t v;
        std::memcpy(&v, k.data(), sizeof v);
        return v;
    }
};

// One pack file a kind, appended to: every spilled item once, by its key
// (content-addressed, so an item let go again is not written again). One
// open handle, positional reads and writes: no file made per item (the
// first build wrote one file an item: 15 ms each in flight F7).
struct Pack {
    std::shared_ptr<File> file;
    uint64_t end = 0;
    std::unordered_map<Key, uint64_t, KeyHash> at;
};

std::mutex packs_lock_[2];
std::optional<Pack> packs_[2];

// Where the item lies in its pack, and the pack's handle.
std::optional<std::pair<std::shared_ptr<File>, uint64_t>> find(MemKind kind, const Key& key) {
    const size_t k = size_t(kind);
    std::lock_guard g(packs_lock_[k]);
    if (!packs_[k]) return std::nullopt;
    const auto it = packs_[k]->at.find(key);
    if (it == packs_[k]->at.end()) return std::nullopt;
    return std::pair{packs_[k]->file, it->second};
}

std::optional<std::vector<uint8_t>> read_at(const File& file, uint64_t at, size_t len) {
    std::vector<uint8_t> v(len);
    size_t done = 0;
    while (done < len) {
        const uint64_t offset = at + done;
        OVERLAPPED o{};
        o.Offset = DWORD(offset);
        o.OffsetHigh = DWORD(offset >> 32);
        const DWORD want = DWORD(std::min<size_t>(len - done, 0x7fff'ffff));
        DWORD got = 0;
        if (!ReadFile(file.h, v.data() + done, want, &got, &o) || got == 0) return std::nullopt;
        done += got;
    }
    return v;
}

}  // namespace

const char* mem_kind_ext(MemKind kind) { return kind == MemKind::Container ? "container" : "dxil"; }

const char* mem_kind_name(MemKind kind) { return kind == MemKind::Container ? "Container" : "Dxil"; }

// ---- counts

void spill_count(MemKind kind, size_t i, uint64_t n) { stats_[size_t(kind)][i].fetch_add(n, RELAXED); }

std::array<uint64_t, S_N> spill_stats(MemKind kind) {
    std::array<uint64_t, S_N> out{};
    for (size_t i = 0; i < S_N; ++i) out[i] = stats_[size_t(kind)][i].load(RELAXED);
    return out;
}

void spill_worker_thread() { worker_ = true; }

// ---- files

std::optional<std::string> spill_prepare() {
    const fs::path* mine = dir();
    if (!mine) return std::nullopt;
    const fs::path base = mine->parent_path();
    std::error_code ec;
    fs::directory_iterator it(base, ec);
    for (; !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const fs::path p = it->path();
        const std::string name = utf8_lossy(p.filename().native());
        std::error_code type_ec;
        const auto status = it->symlink_status(type_ec);
        if (p != *mine && name.starts_with("vicious-mem-") && !type_ec && status.type() == fs::file_type::directory) {
            std::error_code removed;
            fs::remove_all(p, removed);
        }
    }
    return display(*mine);
}

void spill_clean() {
    for (size_t k = 0; k < 2; ++k) {
        std::lock_guard g(packs_lock_[k]);
        packs_[k].reset();
    }
    if (const fs::path* d = dir()) {
        std::error_code ec;
        fs::remove_all(*d, ec);
    }
}

bool spill_write(MemKind kind, const Key& key, std::span<const uint8_t> bytes, bool verify) {
    const size_t k = size_t(kind);
    uint64_t at = 0;
    if (const auto found = find(kind, key)) {
        at = found->second;
    } else {
        // The handle and the place, under the lock; the write after it.
        std::shared_ptr<File> file;
        {
            std::lock_guard g(packs_lock_[k]);
            if (!packs_[k]) {
                const fs::path* d = dir();
                if (!d) return false;
                const fs::path name = *d / (std::string(mem_kind_ext(kind)) + ".pack");
                const HANDLE h = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE,
                                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (h == INVALID_HANDLE_VALUE) {
                    spill_count(kind, S_FILE_BAD, 1);
                    return false;
                }
                packs_[k].emplace();
                packs_[k]->file = std::make_shared<File>(h);
            }
            Pack& p = *packs_[k];
            at = p.end;
            p.end += bytes.size();
            file = p.file;
        }
        size_t done = 0;
        while (done < bytes.size()) {
            const uint64_t offset = at + done;
            OVERLAPPED o{};
            o.Offset = DWORD(offset);
            o.OffsetHigh = DWORD(offset >> 32);
            const DWORD want = DWORD(std::min<size_t>(bytes.size() - done, 0x7fff'ffff));
            DWORD wrote = 0;
            if (!WriteFile(file->h, bytes.data() + done, want, &wrote, &o) || wrote == 0) {
                spill_count(kind, S_FILE_BAD, 1);
                return false;
            }
            done += wrote;
        }
        {
            std::lock_guard g(packs_lock_[k]);
            if (packs_[k]) packs_[k]->at.insert_or_assign(key, at);
        }
        spill_count(kind, S_FILES, 1);
    }
    if (verify) {
        bool good = false;
        if (const auto found = find(kind, key)) {
            const auto v = read_at(*found->first, at, bytes.size());
            good = v && blake3_hash(*v) == key;
        }
        if (!good) {
            {
                std::lock_guard g(packs_lock_[k]);
                if (packs_[k]) packs_[k]->at.erase(key);
            }
            spill_count(kind, S_FILE_BAD, 1);
            return false;
        }
    }
    return true;
}

SharedBytes* spill_restore(MemKind kind, const Key& key, size_t len, uint32_t out_at) {
    const auto t0 = Clock::now();
    std::optional<std::vector<uint8_t>> read;
    if (const auto found = find(kind, key)) read = read_at(*found->first, found->second, len);
    if (!read) {
        spill_count(kind, S_NO_RESTORE, 1);
        logf(Level::Error, TARGET,
             "VICIOUS_MEM: bytes let go could not be read back (not in the pack): the reader got none kind={}",
             mem_kind_name(kind));
        return nullptr;
    }
    if (blake3_hash(*read) != key) {
        spill_count(kind, S_DIFFER, 1);
        logf(Level::Error, TARGET, "VICIOUS_MEM: bytes read back are not the ones let go: the reader got none kind={} len={}",
             mem_kind_name(kind), len);
        return nullptr;
    }
    const uint64_t us = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t0).count());
    spill_count(kind, S_RESTORED, 1);
    spill_count(kind, S_RESTORED_BYTES, len);
    spill_count(kind, S_RESTORE_US, us);
    atomic_raise(stats_[size_t(kind)][S_RESTORE_US_MAX], us);
    if (out_at != 0 && saturating_sub(memman_now_s(), out_at) < 30) spill_count(kind, S_WITHIN_30S_BYTES, len);
    if (vicious_gpu_frame_thread() != 0) spill_count(kind, S_ON_FRAME, 1);
    if (!worker_) spill_count(kind, S_OFF_WORKER, 1);
    return SharedBytes::make(std::move(*read));
}

// ---- slots

Slot::Slot(size_t len, const std::array<uint8_t, 32>& key, SharedBytes* bytes)
    : len_(len), key_(key), bytes_(bytes), last_(memman_now_s()) {}

Slot::~Slot() {
    if (bytes_) bytes_->release();
}

bool Slot::resident() {
    std::unique_lock g(lock_, std::try_to_lock);
    if (!g.owns_lock()) return true;
    return bytes_ != nullptr;
}

bool Slot::release(MemKind kind, bool verify, uint64_t& released, Skip& why) {
    SharedBytes* bytes = nullptr;
    {
        std::unique_lock g(lock_, std::try_to_lock);
        if (!g.owns_lock()) {
            why = Skip::Busy;
            return false;
        }
        if (!bytes_) {
            why = Skip::Out;
            return false;
        }
        bytes = bytes_;
        bytes->retain();
    }
    // The slot's and ours: more is a reader's.
    if (bytes->count() > 2) {
        spill_count(kind, S_SKIP_HELD, 1);
        bytes->release();
        why = Skip::Held;
        return false;
    }
    if (!spill_write(kind, key_, bytes->bytes(), verify)) {
        bytes->release();
        why = Skip::File;
        return false;
    }
    bytes->release();
    std::unique_lock g(lock_, std::try_to_lock);
    if (!g.owns_lock()) {
        why = Skip::Busy;
        return false;
    }
    if (!bytes_) {
        why = Skip::Out;
        return false;
    }
    if (bytes_->count() > 1) {
        spill_count(kind, S_SKIP_HELD, 1);
        why = Skip::Held;
        return false;
    }
    SharedBytes* a = std::exchange(bytes_, nullptr);
    // Under the slot's lock with no other count: nothing can hold it now.
    // MUST BE ZERO: let go while another holder had the bytes.
    if (a->count() != 1) spill_count(kind, S_HELD_AT_RELEASE, 1);
    out_at_.store(memman_now_s(), RELAXED);
    g.unlock();
    a->release();
    spill_count(kind, S_RELEASED, 1);
    spill_count(kind, S_RELEASED_BYTES, len_);
    released = len_;
    return true;
}

Code Slot::get(MemKind kind) {
    last_.store(memman_now_s(), RELAXED);
    std::lock_guard g(lock_);
    if (bytes_) {
        bytes_->retain();
        return Code::shared(bytes_);
    }
    if (SharedBytes* a = spill_restore(kind, key_, len_, out_at_.load(RELAXED))) {
        // The slot keeps the count made; the reader takes one of its own.
        bytes_ = a;
        a->retain();
        return Code::shared(a);
    }
    return Code::shared(SharedBytes::make({}));
}

// ---- the bytes kept

Spillable Spillable::keyed(std::vector<uint8_t> bytes, const std::array<uint8_t, 32>& key) {
    Spillable s;
    if (!memman_tracks() || bytes.empty()) {
        s.fixed_ = std::move(bytes);
        return s;
    }
    const size_t len = bytes.size();
    s.slot_ = std::make_unique<Slot>(len, key, SharedBytes::make(std::move(bytes)));
    return s;
}

Spillable Spillable::make(std::vector<uint8_t> bytes) {
    if (!memman_tracks() || bytes.empty()) {
        Spillable s;
        s.fixed_ = std::move(bytes);
        return s;
    }
    const auto key = blake3_hash(bytes);
    return keyed(std::move(bytes), key);
}

Code Spillable::get(MemKind kind) const {
    if (!slot_) return Code::borrowed(fixed_);
    return slot_->get(kind);
}

}  // namespace vicious::gpu::pipeline

using namespace vicious::gpu::pipeline;

namespace {

void* hand_out(Spillable s, const uint8_t** at, const void** slot) {
    auto* out = new Spillable(std::move(s));
    *at = out->fixed().data();
    *slot = out->slot();
    return out;
}

std::vector<uint8_t> copy(const uint8_t* bytes, size_t len) {
    return bytes && len ? std::vector<uint8_t>(bytes, bytes + len) : std::vector<uint8_t>();
}

}  // namespace

