// What copyback.cpp (textures the card writes and the title reads, and the
// list behind a submission) and readbacks.cpp (readback objects) share.
#pragma once

#include "gpu/mirror/shadow.h"

namespace vicious::gpu::mirror {

using Hash = std::array<uint8_t, 32>;

// A copy that only compares (the check): title memory's hash at a read, with
// the object's seq and sent then.
struct Verify {
    Hash hash{};
    uint64_t seq = 0, sent = 0;
};

// A copy of a readback object's range, recorded behind a submission.
struct ReadbackSpan {
    std::shared_ptr<Readback> rb;
    ShadowRef shadow;
    Com<ID3D12Resource> buffer;
    // The range copied, as offsets in the object.
    size_t from = 0, to = 0;
    // VICIOUS_READBACK_LOCK on: the declared ranges inside it, as offsets in
    // the object, sorted and joined (empty otherwise).
    std::vector<std::pair<size_t, size_t>> ranges;
    std::optional<Verify> verify;
};

// A copy recorded behind a submission, landed once it has run.
struct ReadbackBack {
    std::shared_ptr<Readback> rb;
    // Holds the card buffer until the copy has run.
    ShadowRef shadow;
    Com<ID3D12Resource> buffer;
    size_t from = 0, to = 0;
    std::vector<std::pair<size_t, size_t>> ranges;
    // The frame it was sent in.
    uint64_t frame = 0;
    std::optional<Verify> verify;
};

// ---- readbacks.cpp, for copyback.cpp
std::vector<ReadbackSpan> readbacks_copies(const void* const* runs, size_t n_runs, uint64_t number);
void readbacks_record(ID3D12GraphicsCommandList* list, const std::vector<ReadbackSpan>& copies);
void readbacks_not_recorded(const std::vector<ReadbackSpan>& copies);
void readbacks_recorded(const void* last, std::vector<ReadbackSpan> copies, uint64_t frame);
#ifdef VICIOUS_DIAGNOSTICS
void readbacks_report(double frames);
#endif

}  // namespace vicious::gpu::mirror
