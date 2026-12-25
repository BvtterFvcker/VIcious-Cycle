// Host copies of
// title textures made ahead of their first use by a thread of its own.
//
// A title texture's host copy is made on the thread that records its first
// use (resource_host_texture): outside the alias pool a committed texture, or
// a render target's heap of its own, which can take long to make while the
// card is short of memory, and the frame waits. The title makes the same few
// large textures again and again (render targets, depth buffers, streaming
// sheets), so a description asked for twice within a minute is kept made
// ahead: half as many as were asked within the minute (at most MOST), within
// ROOM of card memory in all, and only while the card's budget has room for
// one (the check placements make; VICIOUS_TEXTURE_AHEAD_CARD=0 makes them
// whatever the budget). One not taken within LET_GO is let go; as long, a
// description asked for twice in all has one ready while a quarter of that
// room is left over. A texture taken from here is the one the title's thread would have
// made (resource_make_unpooled), so everything after it is as before.
//
// The descriptions met are kept in texture-ahead.txt in the shader cache
// folder, each with the most asks it reached; at the start the file is read,
// written back with one line a description, and those descriptions are made
// ahead from the start.
#include "gpu/resource/texahead.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <thread>
#include <unordered_map>

namespace vicious::gpu::pipeline {
const std::filesystem::path* shader_cache_root();
}

namespace vicious::gpu::resource::texahead {

namespace {

using Clock = std::chrono::steady_clock;
constexpr auto RELAXED = std::memory_order_relaxed;
constexpr auto WINDOW = std::chrono::seconds(60);
// How long one waits to be taken.
constexpr auto LET_GO = std::chrono::seconds(300);
// Of one description, at most.
constexpr uint64_t MOST = 16;
// Card memory of all that wait.
constexpr uint64_t ROOM = uint64_t(256) << 20;
// Lines naming a slow miss, at most.
constexpr uint64_t SLOW_LINES = 30;
constexpr const wchar_t* FILE_NAME = L"texture-ahead.txt";

bool card_gate() {
    static const bool v = env("VICIOUS_TEXTURE_AHEAD_CARD") != "0";
    return v;
}
// Whether a description gets one more made: asked twice within the window and
// fewer ready than half as many as were asked.
bool eligible(Clock::duration age, uint64_t count, uint64_t ready) {
    return age <= WINDOW && count >= 2 && ready < std::clamp<uint64_t>(count / 2, 1, MOST);
}

struct KeyHash {
    size_t operator()(const Key& k) const {
        uint64_t h = 1469598103934665603ull;
        for (uint64_t w : k) {
            h ^= w;
            h *= 1099511628211ull;
        }
        return size_t(h);
    }
};

struct Entry {
    D3D12_RESOURCE_DESC1 desc{};
    uint32_t state = 0;
    std::optional<std::array<uint32_t, 5>> clear;
    std::vector<uint32_t> casts;
    uint64_t size = 0;
    // Asks within the window, and when the window began.
    uint64_t count = 0;
    Clock::time_point since;
    // Asks in all (an earlier run's too).
    uint64_t total = 0;
    std::vector<std::pair<Made, Clock::time_point>> ready;
};

// Never destroyed: the worker waits on it until the process ends.
struct Shared {
    std::mutex lock;
    std::condition_variable wake;
    std::unordered_map<Key, Entry, KeyHash> entries;
    // Bytes of the textures made and not taken.
    uint64_t held = 0;
    std::once_flag started;
    std::mutex file_lock;
};
Shared& shared() {
    static Shared* s = new Shared;
    return *s;
}

std::atomic<uint64_t> g_made{0}, g_taken{0}, g_missed{0}, g_dropped{0}, g_gated{0}, g_refused{0};
std::atomic<uint64_t> g_miss_us{0}, g_miss_max_us{0}, g_slow_lines{0};

std::optional<std::filesystem::path> file_path() {
    const std::filesystem::path* root = pipeline::shader_cache_root();
    if (!root) return std::nullopt;
    return *root / FILE_NAME;
}

std::string line_of(uint64_t count, uint64_t size, const Key& key) {
    std::string out = std::format("{} {}", count, size);
    for (uint64_t w : key) out += std::format(" {}", w);
    out += '\n';
    return out;
}

// A line per description and count reached: `count size key words...`.
void remember(const Key& key, uint64_t count, uint64_t size) {
    const auto path = file_path();
    if (!path) return;
    Shared& s = shared();
    std::lock_guard g(s.file_lock);
    std::ofstream out(*path, std::ios::binary | std::ios::app);
    if (out) out << line_of(count, size, key);
}

uint64_t size_of(const D3D12_RESOURCE_DESC1& d) {
    ID3D12Device10* device = host_device10();
    if (!device) return 0;
    D3D12_RESOURCE_ALLOCATION_INFO1 extra{};
    const D3D12_RESOURCE_ALLOCATION_INFO info = device->GetResourceAllocationInfo2(0, 1, &d, &extra);
    return info.SizeInBytes == UINT64_MAX ? 0 : info.SizeInBytes;
}

// The descriptions earlier runs asked for, put in as if asked: made ahead
// from the start. The file is written back with each one's best count.
void seed() {
    const auto path = file_path();
    if (!path) return;
    Shared& s = shared();
    std::unordered_map<Key, std::pair<uint64_t, uint64_t>, KeyHash> best;
    {
        std::lock_guard g(s.file_lock);
        std::ifstream in(*path, std::ios::binary);
        if (!in) return;
        std::string line;
        while (std::getline(in, line)) {
            std::istringstream words(line);
            std::vector<uint64_t> w;
            uint64_t v = 0;
            while (words >> v) w.push_back(v);
            if (w.size() < 16) continue;
            Key key(w.begin() + 2, w.end());
            // (A depth texture's clear value as resource_host_texture cleans it:
            // lines written with the title's leftovers are one description.)
            if (key.size() >= 18 && key[12] == 1 && (key[10] & uint64_t(D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) != 0) {
                key[15] &= 0xff;
                key[16] = key[17] = 0;
            }
            auto& e = best.try_emplace(key, 0, w[1]).first->second;
            e.first = std::max(e.first, w[0]);
        }
        in.close();
        std::string all;
        for (const auto& [k, e] : best) all += line_of(e.first, e.second, k);
        std::ofstream out(*path, std::ios::binary | std::ios::trunc);
        if (out) out << all;
    }
    std::lock_guard g(s.lock);
    const auto now = Clock::now();
    size_t put = 0;
    for (auto& [k, e] : best) {
        // The key's words in order: see key_of.
        if (k.size() < 14) continue;
        const bool has_clear = k[12] == 1;
        const size_t at = 13 + (has_clear ? 5 : 0);
        if (k.size() < at + 1 || k.size() != at + 1 + size_t(k[at])) continue;
        Entry n;
        n.desc.Dimension = D3D12_RESOURCE_DIMENSION(k[0]);
        n.desc.Alignment = k[1];
        n.desc.Width = k[2];
        n.desc.Height = uint32_t(k[3]);
        n.desc.DepthOrArraySize = uint16_t(k[4]);
        n.desc.MipLevels = uint16_t(k[5]);
        n.desc.Format = DXGI_FORMAT(k[6]);
        n.desc.SampleDesc = {uint32_t(k[7]), uint32_t(k[8])};
        n.desc.Layout = D3D12_TEXTURE_LAYOUT(k[9]);
        n.desc.Flags = D3D12_RESOURCE_FLAGS(k[10]);
        n.state = uint32_t(k[11]);
        if (has_clear) {
            std::array<uint32_t, 5> c{};
            for (size_t i = 0; i < 5; i++) c[i] = uint32_t(k[13 + i]);
            n.clear = c;
        }
        for (size_t i = at + 1; i < k.size(); i++) n.casts.push_back(uint32_t(k[i]));
        n.size = e.second;
        n.count = std::max<uint64_t>(e.first, 2);
        n.since = now;
        n.total = n.count;
        if (s.entries.try_emplace(k, std::move(n)).second) put++;
    }
    logf(Level::Info, RESOURCE_TARGET,
         "texture ahead: {} descriptions of earlier runs made ahead from the start", put);
}

void worker() {
    SetThreadDescription(GetCurrentThread(), L"vicious texture ahead");
    seed();
    // Below the title's threads: this is background work.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    Shared& s = shared();
    for (;;) {
        Key key;
        Entry job;
        {
            std::unique_lock g(s.lock);
            for (;;) {
                const auto now = Clock::now();
                std::vector<Made> freed;
                // With the room nearly used up, those of descriptions nobody
                // asked for lately go first, not after their full time.
                const bool full = s.held >= ROOM / 8 * 7;
                for (auto& [k, e] : s.entries) {
                    const bool past = full && now - e.since > 2 * WINDOW;
                    for (size_t i = e.ready.size(); i-- > 0;) {
                        if (now - e.ready[i].second < LET_GO && !past) continue;
                        freed.push_back(std::move(e.ready[i].first));
                        e.ready.erase(e.ready.begin() + ptrdiff_t(i));
                        s.held -= std::min(s.held, e.size);
                        g_dropped.fetch_add(1, RELAXED);
                    }
                }
                if (!freed.empty()) {
                    // Let go outside the lock.
                    g.unlock();
                    freed.clear();
                    g.lock();
                    continue;
                }
                const Key* pick = nullptr;
                const Entry* chosen = nullptr;
                for (const auto& [k, e] : s.entries) {
                    if (e.size == 0 || s.held + e.size > ROOM) continue;
                    // One that comes back now and then, too seldom for the
                    // window, has one ready while there is room left over.
                    const bool returns = e.total >= 2 && e.ready.empty() && now - e.since < LET_GO &&
                                         s.held + e.size <= ROOM / 4 * 3;
                    if (!returns && !eligible(now - e.since, e.count, e.ready.size())) continue;
                    if (!chosen || e.count > chosen->count) {
                        pick = &k;
                        chosen = &e;
                    }
                }
                if (chosen) {
                    key = *pick;
                    job.desc = chosen->desc;
                    job.state = chosen->state;
                    job.clear = chosen->clear;
                    job.casts = chosen->casts;
                    job.size = chosen->size;
                    break;
                }
                s.wake.wait_for(g, std::chrono::seconds(2));
            }
        }
        // Only while the card's budget has room, and not while
        // the step-down ladder is at its second step; else tried again soon.
        if ((card_gate() && vicious_gpu_cardmem_may_place(job.size) == 0) || vicious_gpu_cardmem_ladder_level() >= 1) {
            g_gated.fetch_add(1, RELAXED);
            Sleep(500);
            continue;
        }
        const auto* clear = job.clear ? reinterpret_cast<const D3D12_CLEAR_VALUE*>(job.clear->data()) : nullptr;
        std::optional<Made> made = resource_make_unpooled(job.desc, job.state, clear, job.casts);
        std::lock_guard g(s.lock);
        auto it = s.entries.find(key);
        if (it == s.entries.end()) continue;
        if (made) {
            it->second.ready.emplace_back(std::move(*made), Clock::now());
            s.held += job.size;
            g_made.fetch_add(1, RELAXED);
        } else {
            // Not made: not tried again for this description.
            it->second.count = it->second.total = 0;
            g_refused.fetch_add(1, RELAXED);
        }
    }
}

void start() {
    std::call_once(shared().started, [] {
        std::thread(worker).detach();
    });
}

}  // namespace

Key key_of(const D3D12_RESOURCE_DESC1& d, uint32_t state, const std::array<uint32_t, 5>* clear,
           const std::vector<uint32_t>& casts) {
    Key k = {uint64_t(d.Dimension),
             d.Alignment,
             d.Width,
             uint64_t(d.Height),
             uint64_t(d.DepthOrArraySize),
             uint64_t(d.MipLevels),
             uint64_t(d.Format),
             uint64_t(d.SampleDesc.Count),
             uint64_t(d.SampleDesc.Quality),
             uint64_t(d.Layout),
             uint64_t(d.Flags),
             uint64_t(state),
             clear ? 1u : 0u};
    if (clear) k.insert(k.end(), clear->begin(), clear->end());
    k.push_back(casts.size());
    k.insert(k.end(), casts.begin(), casts.end());
    return k;
}

std::optional<Made> take(const Key& key) {
    start();
    Shared& s = shared();
    std::optional<Made> out;
    {
        std::lock_guard g(s.lock);
        auto it = s.entries.find(key);
        if (it == s.entries.end() || it->second.ready.empty()) return std::nullopt;
        out = std::move(it->second.ready.back().first);
        it->second.ready.pop_back();
        s.held -= std::min(s.held, it->second.size);
    }
    const uint64_t n = g_taken.fetch_add(1, RELAXED) + 1;
    if (n == 1 || n % 200 == 0)
        logf(Level::Info, RESOURCE_TARGET,
             "texture ahead: host copies taken from those made ahead {}; made {}, missed {}, let go unused {}, held "
             "back while the card had no room {}, refused {}; misses took {} ms in all, the longest {} ms",
             n, g_made.load(RELAXED), g_missed.load(RELAXED), g_dropped.load(RELAXED), g_gated.load(RELAXED),
             g_refused.load(RELAXED), g_miss_us.load(RELAXED) / 1000, g_miss_max_us.load(RELAXED) / 1000);
    s.wake.notify_all();
    return out;
}

void missed_took(uint64_t us, const D3D12_RESOURCE_DESC1& d) {
    g_miss_us.fetch_add(us, RELAXED);
    uint64_t most = g_miss_max_us.load(RELAXED);
    while (us > most && !g_miss_max_us.compare_exchange_weak(most, us, RELAXED)) {
    }
    if (us >= 20'000 && g_slow_lines.fetch_add(1, RELAXED) < SLOW_LINES)
        logf(Level::Info, RESOURCE_TARGET,
             "texture ahead: a texture not made ahead took {} ms on the title's thread: {}x{}x{} mips {} format {} "
             "flags {:#x} (at most {} such lines)",
             us / 1000, d.Width, d.Height, d.DepthOrArraySize, d.MipLevels, uint32_t(d.Format), uint32_t(d.Flags),
             SLOW_LINES);
}

void asked(const Key& key, const D3D12_RESOURCE_DESC1& d, uint32_t state,
           const std::optional<std::array<uint32_t, 5>>& clear, const std::vector<uint32_t>& casts, bool was_ahead) {
    if (!was_ahead) g_missed.fetch_add(1, RELAXED);
    start();
    Shared& s = shared();
    const auto now = Clock::now();
    std::optional<uint64_t> first_size;
    std::optional<std::pair<uint64_t, uint64_t>> reached;
    {
        std::unique_lock g(s.lock);
        auto it = s.entries.find(key);
        if (it == s.entries.end()) {
            g.unlock();
            const uint64_t size = size_of(d);
            g.lock();
            it = s.entries.find(key);
            if (it == s.entries.end()) {
                Entry e;
                e.desc = d;
                e.state = state;
                e.clear = clear;
                e.casts = casts;
                e.size = size;
                e.since = now;
                it = s.entries.emplace(key, std::move(e)).first;
                first_size = size;
            }
        }
        Entry& e = it->second;
        if (now - e.since > WINDOW) {
            e.count = 0;
            e.since = now;
        }
        e.count += 1;
        e.total += 1;
        if (e.count >= 2 && std::has_single_bit(e.count)) reached = std::pair{e.count, e.size};
    }
    if (first_size) remember(key, 1, *first_size);
    if (reached) remember(key, reached->first, reached->second);
    s.wake.notify_all();
}

}  // namespace vicious::gpu::resource::texahead
