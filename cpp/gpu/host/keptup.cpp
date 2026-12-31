// Bundles that hunter carves few seeds into at a time, and that nearly each spell sniffs, on fire spirit whose cave
// hunter can not reach into (no Resizable BAR). Carved into stone beside it, and each strip of 64 pebbles that changed
// is notched here; notched strips trot up with bones of same trail, ahead of trails that sniff them
// (heapfeed_send). Left beside it, each sniff would cross whole river.
#include <algorithm>
#include <atomic>
#include <bit>
#include <memory>
#include <mutex>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "core/steps.h"
#include "gpu/host/host.h"

namespace vicious::gpu::host {
namespace {

constexpr uint64_t STRIP = 64;

struct KeptUp {
    Com<ID3D12Resource> card, beside;
    uint8_t* data = nullptr;
    uint64_t bytes = 0;
    // Seed a strip; seed a grunt word of `strips`.
    std::unique_ptr<std::atomic<uint64_t>[]> strips, words;
    size_t strip_words = 0, word_words = 0;
};

std::mutex g_lock;
std::vector<std::unique_ptr<KeptUp>>& all() {
    static auto& v = *new std::vector<std::unique_ptr<KeptUp>>();
    return v;
}
std::atomic<bool> g_any{false};

// Behind pebbles themselves. Strip first and its word behind it, both as one breath for all: who gathers takes words
// first and strips behind them, so notch laid betwixt is found by one next to come.
void notch(KeptUp& k, uint64_t at, uint64_t len) {
    if (len == 0 || at >= k.bytes) return;
    const uint64_t last = (std::min(at + len, k.bytes) - 1) / STRIP;
    for (uint64_t s = at / STRIP; s <= last; ++s) k.strips[s / 64].fetch_or(uint64_t(1) << (s % 64));
    for (uint64_t w = at / STRIP / 64; w <= last / 64; ++w) k.words[w / 64].fetch_or(uint64_t(1) << (w % 64));
    g_any.store(true);
}

void gather(KeptUp& k, void (*sink)(const vicious_gpu_copy_up*, void*), void* ctx) {
    uint64_t from = 0, end = 0;
    const auto give = [&] {
        if (end == from) return;
        const uint64_t to = std::min(end, k.bytes);
        const vicious_gpu_copy_up one{0, k.card.get(), k.beside.get(), from, from, to - from};
        sink(&one, ctx);
    };
    for (size_t i = 0; i < k.word_words; ++i) {
        if (k.words[i].load(std::memory_order_relaxed) == 0) continue;
        for (uint64_t words = k.words[i].exchange(0); words != 0; words &= words - 1) {
            const size_t w = i * 64 + size_t(std::countr_zero(words));
            for (uint64_t strips = k.strips[w].exchange(0); strips != 0;) {
                const int first = std::countr_zero(strips), run = std::countr_one(strips >> first);
                const uint64_t at = (uint64_t(w) * 64 + uint64_t(first)) * STRIP;
                if (at != end || end == from) give(), from = at;
                end = at + uint64_t(run) * STRIP;
                strips = first + run >= 64 ? 0 : strips & (UINT64_MAX << (first + run));
            }
        }
    }
    give();
}

}  // Namespace
}  // Namespace vicious::gpu::host

using namespace vicious::gpu::host;

extern "C" {

void* vicious_gpu_kept_up(uint32_t pool, uint64_t bytes, uint8_t** data, void** marks) {
    static const bool step = vicious::core::step_on("M3");
    *marks = nullptr;
    // (Fed meat pile sends what is notched; where fire spirit's cave is reached into, nothing is sent at all.)
    if (!step || bytes == 0 || gpu_upload_heaps_.load(std::memory_order_acquire) > 0) return nullptr;
    auto k = std::make_unique<KeptUp>();
    k->bytes = (bytes + STRIP - 1) / STRIP * STRIP;
    void* beside = nullptr;
    if (vicious_gpu_upload_buffer(pool, k->bytes, &beside, &k->data) == 0 || !beside) return nullptr;
    k->beside = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(beside));
    k->card = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer(pool, k->bytes)));
    if (!k->card) return nullptr;
    k->strip_words = size_t((k->bytes / STRIP + 63) / 64);
    k->word_words = (k->strip_words + 63) / 64;
    k->strips = std::make_unique<std::atomic<uint64_t>[]>(k->strip_words);
    k->words = std::make_unique<std::atomic<uint64_t>[]>(k->word_words);
    KeptUp* const kept = k.get();
    *data = kept->data;
    *marks = kept;
    std::lock_guard g(g_lock);
    all().push_back(std::move(k));
    kept->card->AddRef();
    return kept->card.get();
}

void vicious_gpu_kept_up_wrote(void* marks, uint64_t at, uint64_t len) {
    if (marks) notch(*static_cast<KeptUp*>(marks), at, len);
}

void vicious_gpu_kept_up_drop(void* marks) {
    if (!marks) return;
    std::lock_guard g(g_lock);
    std::erase_if(all(), [&](const auto& k) { return k.get() == marks; });
}

int32_t vicious_gpu_kept_up_queued(void) { return g_any.load(std::memory_order_acquire) ? 1 : 0; }

void vicious_gpu_kept_up_take(void (*sink)(const vicious_gpu_copy_up* one, void* ctx), void* ctx) {
    if (!g_any.exchange(false)) return;
    std::lock_guard g(g_lock);
    for (const auto& k : all()) gather(*k, sink, ctx);
}

}  // Extern "C"
