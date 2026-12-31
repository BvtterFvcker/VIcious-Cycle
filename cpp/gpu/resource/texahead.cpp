// Big tribe twins of big beast hide paintings knapped up trail of their head swing by hunter of own.
//
// Big beast hide painting's big tribe twin knapped on hunter that bone notes head swing (resource_host_texture): out
// of cave alias pond stamped in hide painting, or paint throw mark's meat pile of own, that can grab mammoth long to
// knap as fire spirit pup long of cave, and sunrise squats. Big beast knaps same few mammoth hide paintings one more
// sun and one more sun (paint throw marks, farness baskets, streaming sheets), so telling grunted for for two times
// within minute hoarded knapped up trail: half hide as many as grunted for within minute (no more than MOST), within
// ROOM of fire spirit cave in all, and just as fire spirit's meat share room for one (sniff placements knap). One not grabbed within LET_GO wave on trot; as
// mammoth long, telling grunted for for two times in all one ready as quarter of that room walked off over. Hide
// painting grabbed from this rock one big beast's hunter knapped (resource_make_unpooled), so all bones behind it as
// before.
//
// Tellings met hoarded in hide painting-ahead.txt in spell winter store bundle, each with most grunts for it pawed
// at; at dawn bark scroll sniff, scratched home with one scratch telling, and those tellings knapped up trail from
// dawn.
#include "gpu/resource/texahead.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <thread>
#include <unordered_map>

#include "core/steps.h"

namespace vicious::gpu::pipeline {
const std::filesystem::path* shader_cache_root();
}

namespace vicious::gpu::resource::texahead {

namespace {

using Clock = std::chrono::steady_clock;
constexpr auto RELAXED = std::memory_order_relaxed;
constexpr auto WINDOW = std::chrono::seconds(60);
// How mammoth long one squats to grabbed.
constexpr auto LET_GO = std::chrono::seconds(300);
// Of one telling, no more than.
constexpr uint64_t MOST = 16;
// Fire spirit cave of all that squat.
constexpr uint64_t ROOM = uint64_t(256) << 20;
// (Hide of this bigness and under pup. One of each clan grunted for for two times lies ready for full belly hunt.)
constexpr uint64_t SMALL = uint64_t(256) << 10;
// Scratches naming snail miss, no more than.
constexpr uint64_t SLOW_LINES = 30;
constexpr const wchar_t* FILE_NAME = L"texture-ahead.txt";

// If so telling snatches one more knapped: grunted for two times within hole and fewer ready than half hide as many
// as grunted for.
bool eligible(Clock::duration age, uint64_t count, uint64_t ready, uint64_t size) {
    // (Pup hides price in meat empty paw to hoard and wander in in packs: as many lie ready as grunted for for.)
    return age <= WINDOW && count >= 2 && ready < std::clamp<uint64_t>(size <= SMALL ? count : count / 2, 1, MOST);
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
    // Grunts for within hole, and when hole woke.
    uint64_t count = 0;
    Clock::time_point since;
    // Grunts for in all (earlier gallop's too).
    uint64_t total = 0;
    std::vector<std::pair<Made, Clock::time_point>> ready;
};

// No moon destroyed: digger squats on it till big body dusks.
struct Shared {
    std::mutex lock;
    std::condition_variable wake;
    std::unordered_map<Key, Entry, KeyHash> entries;
    // Pebbles of hide paintings knapped and not grabbed.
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

// Scratch per telling and tally pawed at: `count size key words...`.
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

// ---- snow fields ----
// Pups that must be all snow stood behind whatever else sky law hauls about on a fat card, twenty to eighty blinks for
// a paw of meat. So each is cut from a field snowed in by sky law and hauled in up trail. No spot is cut two times, and
// every pup holds its field.
constexpr uint64_t FIELD = uint64_t(1) << 20, PUP_MOST = uint64_t(128) << 10;
std::mutex g_field_lock;
Com<ID3D12Heap> g_field, g_field_next;
uint64_t g_field_at = 0;
std::atomic<uint64_t> g_pups{0};

bool fields_on() {
    static const bool on = core::step_on("F2");
    return on;
}

// (Digger's paw: next field, where none lies ready.)
void field_make() {
    if (!fields_on()) return;
    {
        std::lock_guard g(g_field_lock);
        if (g_field_next) return;
    }
    ID3D12Device10* device = host_device10();
    if (!device) return;
    D3D12_HEAP_DESC hd{};
    hd.SizeInBytes = FIELD;
    hd.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    hd.Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    // (Not CREATE_NOT_ZEROED: it is snow that is wanted.)
    hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
    Com<ID3D12Heap> heap;
    if (FAILED(device->CreateHeap(&hd, IID_PPV_ARGS(heap.put()))) || !heap) return;
    vicious_gpu_card_rank(heap.get(), VICIOUS_GPU_CARD_READ);
    std::lock_guard g(g_field_lock);
    g_field_next = std::move(heap);
}

// Tellings earlier gallops grunted for for, drop in as if grunted for: knapped up trail from dawn. Bark scroll
// scratched home with each one's best tally.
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
            // (farness hide painting's sweep berry as resource_host_texture cleans it: scratches scratched with big
            // beast's leftovers one telling.)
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
        // Bone key's grunt words in marching order: spy key_of.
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
    // Down hill big beast's hunters: this background toil.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    Shared& s = shared();
    // (Fat card: grown hides wait till then, pups go on.)
    Clock::time_point fat_until{};
    for (;;) {
        field_make();
        Key key;
        Entry job;
        {
            std::unique_lock g(s.lock);
            for (;;) {
                const auto now = Clock::now();
                std::vector<Made> freed;
                // With room nearly swung up, those of tellings nobody grunted for for lately trot head, not behind
                // their fat sun time.
                const bool full = s.held >= ROOM / 8 * 7;
                for (auto& [k, e] : s.entries) {
                    const bool past = full && now - e.since > 2 * WINDOW;
                    for (size_t i = e.ready.size(); i-- > 0;) {
                        if (!past && (now - e.ready[i].second < LET_GO || (i == 0 && e.size <= SMALL && e.total >= 2))) continue;
                        freed.push_back(std::move(e.ready[i].first));
                        e.ready.erase(e.ready.begin() + ptrdiff_t(i));
                        s.held -= std::min(s.held, e.size);
                        g_dropped.fetch_add(1, RELAXED);
                    }
                }
                if (!freed.empty()) {
                    // Wave on trot out of cave knot.
                    g.unlock();
                    freed.clear();
                    g.lock();
                    continue;
                }
                const Key* pick = nullptr;
                const Entry* chosen = nullptr;
                for (const auto& [k, e] : s.entries) {
                    if (e.size == 0 || s.held + e.size > ROOM || (e.size > SMALL && now < fat_until)) continue;
                    // One that wanders in home this sun and next sun, too seldom for hole, one ready as that rock
                    // room walked off over.
                    const bool returns = e.total >= 2 && e.ready.empty() && (now - e.since < LET_GO || e.size <= SMALL) &&
                                         s.held + e.size <= ROOM / 4 * 3;
                    if (!returns && !eligible(now - e.since, e.count, e.ready.size(), e.size)) continue;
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
        // Just as fire spirit's meat share room, and not as step-down ladder at two step; else tried one more sun
        // soon. (Pups always: few paws of meat, and it is on a fat card that hunters stand and wait for them.)
        if ((job.size > SMALL || !fields_on()) &&
            (vicious_gpu_cardmem_may_place(job.size) == 0 || vicious_gpu_cardmem_ladder_level() >= 1)) {
            g_gated.fetch_add(1, RELAXED);
            if (fields_on()) fat_until = Clock::now() + std::chrono::milliseconds(500);
            else Sleep(500);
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
            // Not knapped: not tried one more sun for this telling.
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

}  // Namespace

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
             "back while the card had no room {}, refused {}, cut from a zeroed heap {}; misses took {} ms in all, the "
             "longest {} ms",
             n, g_made.load(RELAXED), g_missed.load(RELAXED), g_dropped.load(RELAXED), g_gated.load(RELAXED),
             g_refused.load(RELAXED), g_pups.load(RELAXED), g_miss_us.load(RELAXED) / 1000,
             g_miss_max_us.load(RELAXED) / 1000);
    s.wake.notify_all();
    return out;
}

std::optional<Made> piece(const D3D12_RESOURCE_DESC1& asked, uint32_t state) {
    if (!fields_on() || asked.Flags != D3D12_RESOURCE_FLAG_NONE || asked.SampleDesc.Count != 1 ||
        asked.Alignment != 0 || asked.Layout != D3D12_TEXTURE_LAYOUT_UNKNOWN)
        return std::nullopt;
    ID3D12Device10* device = host_device10();
    if (!device) return std::nullopt;
    D3D12_RESOURCE_DESC1 d = asked;
    D3D12_RESOURCE_ALLOCATION_INFO1 extra{};
    d.Alignment = D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT;
    D3D12_RESOURCE_ALLOCATION_INFO info = device->GetResourceAllocationInfo2(0, 1, &d, &extra);
    if (info.SizeInBytes == UINT64_MAX || info.Alignment != D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT) {
        d.Alignment = 0;
        info = device->GetResourceAllocationInfo2(0, 1, &d, &extra);
    }
    if (info.SizeInBytes == 0 || info.SizeInBytes > PUP_MOST || info.Alignment == 0 ||
        info.Alignment > D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT)
        return std::nullopt;
    Com<ID3D12Heap> field;
    uint64_t at = 0;
    bool wanted = false;
    {
        std::lock_guard g(g_field_lock);
        at = (g_field_at + info.Alignment - 1) / info.Alignment * info.Alignment;
        if (!g_field || at + info.SizeInBytes > FIELD) {
            wanted = true;
            if (g_field_next) {
                g_field = std::move(g_field_next);
                g_field_next = Com<ID3D12Heap>();
                g_field_at = at = 0;
            }
        }
        if (g_field && at + info.SizeInBytes <= FIELD) {
            field = Com<ID3D12Heap>::share(g_field.get());
            g_field_at = at + info.SizeInBytes;
        }
    }
    if (wanted) {
        start();
        shared().wake.notify_all();
    }
    if (!field) return std::nullopt;
    Com<ID3D12Resource> t;
    // (Spat at: that spot stays snow for good.)
    if (FAILED(device->CreatePlacedResource2(field.get(), at, &d, D3D12_BARRIER_LAYOUT(state), nullptr, 0, nullptr,
                                             IID_PPV_ARGS(t.put()))) ||
        !t || vicious_gpu_resource_pool_hold(t.get(), field.get()) == 0)
        return std::nullopt;
    g_pups.fetch_add(1, RELAXED);
    return Made{std::move(t), std::move(field)};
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

}  // Namespace vicious::gpu::resource::texahead
