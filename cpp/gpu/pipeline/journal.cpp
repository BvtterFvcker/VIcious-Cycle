// The pipelines the driver's compiler is at, kept where a run that ends badly
// leaves them.
//
// Every making notes its pipeline in a small file mapped into memory before
// the driver is asked and takes the note away after: two short writes and no
// call, and Windows keeps them when the process is gone. What still stands
// there at the next start was being compiled when the last run ended. A
// pipeline found so twice (once can be a player ending the program just then),
// or one a Prepare gave up waiting for, is made no more ahead of a draw: the
// run gets past it, and the log names it. A draw that asks for it still has
// it made. One the compiler came back from is off the list: only the times in a
// row count, or every program ended by hand would leave more of them to be made
// in play.
//
// compiling.bin: the notes. compile-ends.txt: "key times", a line each.
#include "gpu/pipeline/shared.h"

#include <fstream>
#include <map>

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::journal";
constexpr const wchar_t* NOTES_FILE = L"compiling.bin";
constexpr const char* ENDS_FILE = "compile-ends.txt";
// A pipeline's key: 32 hex digits.
constexpr size_t KEY = 32;
// (more than threads that make pipelines; one past them goes unnoted)
constexpr size_t NOTES = 256;
// The times from which one is left out of what is made ahead.
constexpr uint32_t LEFT_OUT_FROM = 2;

struct Journal {
    char* notes = nullptr;
    std::atomic<bool> taken[NOTES] = {};
    // Under `lock`; what this run reads at a making is `left_out`, which
    // changes at the start and when a Prepare gives up.
    std::mutex lock;
    std::map<std::string, uint32_t> ends;
    std::atomic<size_t> left_out{0};
    // How many `ends` holds: with none, a making looks no further.
    std::atomic<size_t> listed{0};
    std::optional<std::filesystem::path> dir;
};

void read_ends(Journal& j) {
    std::ifstream f(*j.dir / ENDS_FILE);
    std::string key;
    uint32_t times = 0;
    while (f >> key >> times)
        if (key.size() == KEY) j.ends[key] = times;
}

// (under the lock)
void write_ends(Journal& j) {
    std::string text;
    size_t left_out = 0;
    for (const auto& [key, times] : j.ends) {
        text += std::format("{} {}\n", key, times);
        left_out += times >= LEFT_OUT_FROM;
    }
    j.left_out.store(left_out, std::memory_order_release);
    j.listed.store(j.ends.size(), std::memory_order_release);
    std::string error;
    const std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t*>(text.data()), text.size());
    if (!write_file(*j.dir / ENDS_FILE, {bytes}, error))
        logf(Level::Warn, TARGET, "pipelines a run ended in: their list is not written error={}", error);
}

char* map_notes(const std::filesystem::path& path) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return nullptr;
    const HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READWRITE, 0, DWORD(NOTES * KEY), nullptr);
    void* const at = mapping ? MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, NOTES * KEY) : nullptr;
    if (mapping) CloseHandle(mapping);
    CloseHandle(file);
    return static_cast<char*>(at);
}

Journal& journal() {
    static Journal& it = []() -> Journal& {
        auto& j = *new Journal;
        const auto* dir = blobs_dir();
        if (!dir) return j;
        j.dir = *dir;
        read_ends(j);
        // (another program of ours at it: this one keeps no notes)
        j.notes = map_notes(*j.dir / NOTES_FILE);
        if (j.notes) {
            for (size_t i = 0; i < NOTES; ++i) {
                char* const note = j.notes + i * KEY;
                if (note[0] == 0) continue;
                const std::string key(note, KEY);
                std::memset(note, 0, KEY);
                if (key.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) continue;
                const uint32_t times = ++j.ends[key];
                logf(Level::Warn, TARGET,
                     "a pipeline was being compiled when the last run ended key={} times={}{}", key, times,
                     times >= LEFT_OUT_FROM ? ": made only when a draw asks for it" : "");
            }
        }
        if (!j.ends.empty()) write_ends(j);
        return j;
    }();
    return it;
}

}  // namespace

Compiling::Compiling(const std::string& key) {
    Journal& j = journal();
    if (!j.notes || key.size() != KEY) return;
    static thread_local size_t first = std::hash<std::thread::id>{}(std::this_thread::get_id()) % NOTES;
    for (size_t k = 0; k < NOTES; ++k) {
        const size_t i = (first + k) % NOTES;
        if (j.taken[i].exchange(true, std::memory_order_acquire)) continue;
        first = i;
        at = i + 1;
        std::memcpy(j.notes + i * KEY, key.data(), KEY);
        return;
    }
}

Compiling::~Compiling() {
    if (at == 0) return;
    Journal& j = journal();
    char* const note = j.notes + (at - 1) * KEY;
    // (Hunter who came home is not dead. Scratch his mark off the death stone.)
    const std::string key = j.listed.load(std::memory_order_acquire) != 0 ? std::string(note, KEY) : std::string();
    std::memset(note, 0, KEY);
    j.taken[at - 1].store(false, std::memory_order_release);
    if (key.empty()) return;
    std::lock_guard g(j.lock);
    if (j.ends.erase(key) != 0) write_ends(j);
}

bool compile_left_out(const std::string& key) {
    Journal& j = journal();
    if (j.left_out.load(std::memory_order_acquire) == 0) return false;
    std::lock_guard g(j.lock);
    const auto it = j.ends.find(key);
    return it != j.ends.end() && it->second >= LEFT_OUT_FROM;
}

size_t compile_give_up() {
    Journal& j = journal();
    if (!j.notes) return 0;
    std::lock_guard g(j.lock);
    size_t n = 0;
    for (size_t i = 0; i < NOTES; ++i) {
        if (!j.taken[i].load(std::memory_order_acquire) || j.notes[i * KEY] == 0) continue;
        const std::string key(j.notes + i * KEY, KEY);
        std::memset(j.notes + i * KEY, 0, KEY);
        j.ends[key] = LEFT_OUT_FROM;
        logf(Level::Error, TARGET, "a pipeline the driver's compiler does not come back from key={}", key);
        ++n;
    }
    if (n != 0) write_ends(j);
    return n;
}

}  // namespace vicious::gpu::pipeline
