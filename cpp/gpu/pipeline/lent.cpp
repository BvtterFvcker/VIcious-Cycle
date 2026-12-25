// The host code of translated shaders in memory Windows may take.
//
// Every listed pipeline is named by its stages' code, so the code of all the
// title's programs, some 800 MB, is read at the start; afterwards only the
// making of a pipeline reads its own stages' again, and play makes few. Once
// the start's pipelines are made (lent_rest) code nobody reads is offered to
// the system: it leaves the working set, is never written to the page file and
// stays as it is while the PC has memory to spare. A reader takes it back. If
// the system took it meanwhile, its bytes are read from the shader cache again
// and compared with the first ones by their BLAKE3.
//
// Each code has an allocation of its own: taking back a part of a large one
// walks all of it.
#include "gpu/pipeline/shared.h"

#include <windows.h>

#include <cstring>

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::lent";
constexpr auto RELAXED = std::memory_order_relaxed;
constexpr size_t PAGE = 4096;

std::atomic<bool> resting_{false};
std::atomic<uint64_t> offered_{0};

size_t pages(size_t len) { return (len + PAGE - 1) / PAGE * PAGE; }

}  // namespace

uint64_t lent_offered() { return offered_.load(RELAXED); }

void lent_rest() { resting_.store(true, RELAXED); }

Lent::Lent(uint8_t* at, size_t len, const std::array<uint8_t, 32>& key, Again again)
    : at_(at), len_(len), key_(key), again_(std::move(again)) {}

Lent::~Lent() {
    if (offered_now_) offered_.fetch_sub(pages(len_), RELAXED);
    VirtualFree(at_, 0, MEM_RELEASE);
}

std::unique_ptr<Lent> Lent::make(std::span<const uint8_t> bytes, Again again) {
    if (bytes.size() < PAGE || !again) return nullptr;
    auto* at = static_cast<uint8_t*>(VirtualAlloc(nullptr, pages(bytes.size()), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!at) return nullptr;
    std::memcpy(at, bytes.data(), bytes.size());
    return std::unique_ptr<Lent>(new Lent(at, bytes.size(), blake3_hash(bytes), std::move(again)));
}

Code Lent::get() {
    std::lock_guard g(lock_);
    if (offered_now_) {
        const DWORD back = ReclaimVirtualMemory(at_, pages(len_));
        if (back != ERROR_SUCCESS && back != ERROR_BUSY) {
            // (still offered: the memory is not read)
            logf(Level::Warn, TARGET, "shader code: not given back by the system error={}", back);
            return Code::owned(again_());
        }
        offered_now_ = false;
        offered_.fetch_sub(pages(len_), RELAXED);
        taken_ |= back == ERROR_BUSY;
    }
    if (taken_) {
        std::vector<uint8_t> bytes = again_();
        if (bytes.size() != len_ || blake3_hash(bytes) != key_) {
            logf(Level::Error, TARGET, "shader code: read again and not the bytes kept first size={} was={}",
                 bytes.size(), len_);
            return Code::owned(std::move(bytes));
        }
        std::memcpy(at_, bytes.data(), len_);
        taken_ = false;
    }
    readers_ += 1;
    return Code::lent(this, {at_, len_});
}

void Lent::offer_held() {
    if (readers_ != 0 || offered_now_ || taken_) return;
    if (OfferVirtualMemory(at_, pages(len_), VmOfferPriorityLow) != ERROR_SUCCESS) return;
    offered_now_ = true;
    offered_.fetch_add(pages(len_), RELAXED);
}

void Lent::offer() {
    std::lock_guard g(lock_);
    offer_held();
}

void Lent::read() {
    std::lock_guard g(lock_);
    readers_ -= 1;
    if (resting_.load(RELAXED)) offer_held();
}

}  // namespace vicious::gpu::pipeline
