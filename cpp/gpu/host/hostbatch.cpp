// A submission's refreshes gathered per copy and done together (spread over
// threads when there are several), the safe reads and writes of title
// memory, the flights said in the log, the waits for the card, the
// read-back and upload buffers, and the small helpers the sends share (the
// card's zones, the bus account, the structure builds' launches).
#include "gpu/host/host.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <thread>

#include "bridge/gpuqueue.h"

namespace vicious::gpu::host {

namespace {

uint64_t micros_since(std::chrono::steady_clock::time_point since) {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - since).count());
}

// A buffer's description: `size` bytes (at least one), row major.
D3D12_RESOURCE_DESC plain_buffer(uint64_t size) {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = std::max<uint64_t>(size, 1);
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return desc;
}

#ifdef VICIOUS_DIAGNOSTICS
// askwhy's end of a unit of `shadow` over [from, to), its members the
// refresh steps it merged, in order (`exact`: an exact unit).
void askwhy_end(const ShadowRef& shadow, size_t from, size_t to,
                const std::vector<std::tuple<size_t, size_t, Ask>>& members, bool exact) {
    if (shadow) mirror::askwhy_end(*shadow.get(), from, to, members, exact);
}
#endif

// A Boundary as the structure builds' bridge takes it; `launches` and `own`
// hold the pointers (borrowed from `b`).
vicious_gpu_buildq_boundary boundary_c(const Boundary& b, std::vector<const void*>& launches,
                                       std::vector<const void*>& own) {
    for (const PendingRef& p : b.launches) launches.push_back(p.get());
    for (const PendingRef& p : b.own) own.push_back(p.get());
    return vicious_gpu_buildq_boundary{launches.data(), launches.size(), own.data(), own.size(), b.wait ? 1 : 0};
}

}  // namespace

// ---- the small helpers of the sends

VmEntered::VmEntered(mirror::Phase p) : was_(mirror::vm_enter(p)) {}
VmEntered::~VmEntered() { mirror::vm_back(was_); }

void vm_set(mirror::Phase p) { (void)mirror::vm_enter(p); }

namespace cardzones {

std::vector<CardLayer> layers_sent(size_t runs, size_t queue) {
    std::vector<CardLayer> out;
    if (!on()) return out;
    const size_t n = vicious_gpu_cardzones_layers_sent(runs, queue);
    for (size_t i = 0; i < n; i++) {
        if (void* at = vicious_gpu_cardzones_layers_take()) out.emplace_back(at);
    }
    return out;
}

void layers_landed(std::vector<CardLayer>& layers, size_t run, Sending sent) {
    if (layers.empty()) return;
    std::vector<void*> at;
    at.reserve(layers.size());
    for (const CardLayer& l : layers) at.push_back(l.get());
    // Layers of ours; those read become the C++ side's spares.
    const size_t n = std::min(vicious_gpu_cardzones_layers_landed(at.data(), at.size(), run, sent), at.size());
    // Their handles are the C++ side's now: forgotten here, not dropped.
    for (size_t i = 0; i < n; i++) ::new (static_cast<void*>(&layers[i])) CardLayer();
    layers.erase(layers.begin(), layers.begin() + ptrdiff_t(n));
}

}  // namespace cardzones

void buildq_boundary(ID3D12CommandQueue* queue, ID3D12Fence* fence, std::optional<uint64_t> mark, const Boundary& b) {
    std::vector<const void*> launches;
    std::vector<const void*> own;
    const vicious_gpu_buildq_boundary c = boundary_c(b, launches, own);
    vicious_gpu_buildq_at_boundary(queue, fence, mark ? 1 : 0, mark.value_or(0), &c);
}

void buildq_sync_sent(ID3D12Fence* fence, uint64_t value, std::span<const std::pair<size_t, Boundary>> boundaries) {
    std::vector<std::vector<const void*>> launches(boundaries.size());
    std::vector<std::vector<const void*>> own(boundaries.size());
    std::vector<vicious_gpu_buildq_boundary> c;
    c.reserve(boundaries.size());
    for (size_t i = 0; i < boundaries.size(); i++) c.push_back(boundary_c(boundaries[i].second, launches[i], own[i]));
    vicious_gpu_buildq_sync_sent(fence, value, c.data(), c.size());
}

// ---- the batch of refreshes

std::atomic<uint64_t> WIDE_REFRESH[6] = {};

// The copy's entry, made if it has none.
Batch::Gathered& Batch::entry(const ShadowRef& shadow) {
    const size_t key = size_t(reinterpret_cast<uintptr_t>(shadow.get()));
    auto [it, made] = index_.try_emplace(key, refreshes_.size());
    if (made) {
        Gathered g;
        g.shadow = shadow;
        refreshes_.push_back(std::move(g));
    }
    return refreshes_[it->second];
}

void Batch::add(const ShadowRef& shadow, size_t address, size_t len, Ask ask) {
    const size_t end = address + len;
    Gathered& r = entry(shadow);
    r.from = std::min(r.from, address);
    r.to = std::max(r.to, end);
#ifdef VICIOUS_DIAGNOSTICS
    if (mirror::askwhy_on()) r.members.emplace_back(address, len, ask);
#else
    (void)ask;
#endif
}

// A range of `shadow`'s copy to bring up to date exactly (an exact step).
void Batch::add_exact(const ShadowRef& shadow, size_t address, size_t len, Ask ask) {
    Gathered& r = entry(shadow);
    r.exact.emplace_back(address, address + len);
#ifdef VICIOUS_DIAGNOSTICS
    if (mirror::askwhy_on()) r.exact_members.emplace_back(address, len, ask);
#else
    (void)ask;
#endif
}

// Whether a refresh of `shadow`'s copy is gathered.
bool Batch::has(const ShadowRef& shadow) const {
    return index_.contains(size_t(reinterpret_cast<uintptr_t>(shadow.get())));
}

// Before shaders are given a range of `shadow`'s copy: its pending refresh
// is done, the others stay pending.
void Batch::flush_one(const ShadowRef& shadow) {
    auto it = index_.find(size_t(reinterpret_cast<uintptr_t>(shadow.get())));
    if (it == index_.end()) return;
    const size_t at = it->second;
    index_.erase(it);
    Gathered gathered = std::move(refreshes_[at]);
    if (at + 1 != refreshes_.size()) refreshes_[at] = std::move(refreshes_.back());
    refreshes_.pop_back();
    // The last entry took its place.
    if (at < refreshes_.size()) index_[size_t(reinterpret_cast<uintptr_t>(refreshes_[at].shadow.get()))] = at;
    update(std::move(gathered));
}

// Brings what was gathered for a copy up to date, timed.
void Batch::update(Gathered gathered) {
    const ShadowRef& shadow = gathered.shadow;
    // (Plain refreshes there were: `from` is their lowest address.)
    if (gathered.from <= gathered.to) {
        // Why it asks (askwhy).
#ifdef VICIOUS_DIAGNOSTICS
        const bool why = !gathered.members.empty();
        if (why) mirror::askwhy_begin();
#endif
        const auto started = std::chrono::steady_clock::now();
        const size_t copied = shadow->update(gathered.from, gathered.to - gathered.from);
        bus::refreshed(*shadow, copied);  // VICIOUS_BUS_ACCOUNT
        const uint64_t us = micros_since(started);
#ifdef VICIOUS_DIAGNOSTICS
        if (why) askwhy_end(shadow, gathered.from, gathered.to, gathered.members, false);
        vicious_gpu_copystat_range(gathered.from, gathered.to - gathered.from, us, 0);
#endif
        PREPARING[0].fetch_add(us, std::memory_order_relaxed);
        PREPARING[1].fetch_add(copied, std::memory_order_relaxed);
    }
    if (!gathered.exact.empty()) {
        const auto started = std::chrono::steady_clock::now();
        const auto [ranges, copied, busy] = shadow->take_exact(gathered.exact);
        bus::refreshed(*shadow, copied);  // VICIOUS_BUS_ACCOUNT
        const uint64_t us = micros_since(started);
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_rootsize_taken_exact(ranges, copied, busy, us);
        if (!gathered.exact_members.empty()) {
            size_t low = SIZE_MAX;
            size_t high = 0;
            for (const auto& [a, b] : gathered.exact) {
                low = std::min(low, a);
                high = std::max(high, b);
            }
            askwhy_end(shadow, low, high, gathered.exact_members, true);
        }
#else
        (void)ranges;
        (void)busy;
#endif
        PREPARING[0].fetch_add(us, std::memory_order_relaxed);
        PREPARING[1].fetch_add(copied, std::memory_order_relaxed);
    }
}

// Before a step that writes title memory: pending refreshes are done first.
void Batch::title_written() { flush(); }

void Batch::flush() {
    VICIOUS_GPU_ZONE("flush: refreshes");
    index_.clear();
    VmEntered phase(refreshes_.size() >= WIDE_FROM ? mirror::Phase::RefreshWide : mirror::Phase::RefreshSmall);
    // One write-watch asking for the copies that lie close together, not one
    // per copy.
    const bool ahead = refreshes_.size() > 1;
    if (ahead) {
        const auto started = std::chrono::steady_clock::now();
        std::vector<Range> ranges;
        for (const Gathered& r : refreshes_) {
            if (r.from <= r.to && !r.shadow->unwatched()) ranges.emplace_back(r.from, r.to);
        }
        mirror::watch_ask_ahead(ranges);
        PREPARING[0].fetch_add(micros_since(started), std::memory_order_relaxed);
    }
    if (refreshes_.size() >= WIDE_FROM) {
        // Each copy on its own, several at a time: a copy's refresh writes
        // that copy and reads title memory, nothing of another's. The time
        // counted is the time it took, not the threads' sum.
        const auto started = std::chrono::steady_clock::now();
        const uint64_t before = PREPARING[0].load(std::memory_order_relaxed);
        // Diagnostics (WIDE_REFRESH): each job's time, the longest, and the
        // submitting thread's own share.
        const std::thread::id me = std::this_thread::get_id();
        auto times = std::make_shared<std::array<std::atomic<uint64_t>, 3>>();
        const uint64_t n = refreshes_.size();
        std::vector<mirror::WideJob> jobs;
        jobs.reserve(refreshes_.size());
        for (Gathered& gathered : refreshes_) {
            jobs.push_back([times, me, gathered = std::move(gathered)]() mutable {
                const auto at = std::chrono::steady_clock::now();
                update(std::move(gathered));
                const uint64_t us = micros_since(at);
                (*times)[0].fetch_add(us, std::memory_order_relaxed);
                atomic_raise((*times)[1], us);
                if (std::this_thread::get_id() == me) (*times)[2].fetch_add(us, std::memory_order_relaxed);
            });
        }
        refreshes_.clear();
        mirror::shadow_wide(std::move(jobs));
        const uint64_t wall = micros_since(started);
        const uint64_t values[6] = {1,
                                    wall,
                                    n,
                                    (*times)[0].load(std::memory_order_relaxed),
                                    (*times)[1].load(std::memory_order_relaxed),
                                    (*times)[2].load(std::memory_order_relaxed)};
        for (size_t i = 0; i < 6; i++) WIDE_REFRESH[i].fetch_add(values[i], std::memory_order_relaxed);
        const uint64_t now = PREPARING[0].load(std::memory_order_relaxed);
        const uint64_t summed = now > before ? now - before : 0;
        const uint64_t took = micros_since(started);
        PREPARING[0].fetch_sub(summed > took ? summed - took : 0, std::memory_order_relaxed);
    } else {
        for (Gathered& gathered : refreshes_) update(std::move(gathered));
        refreshes_.clear();
    }
    if (ahead) mirror::watch_ask_ahead_done();
}

// ---- title memory's reads and writes that must not fault (a page the
// title unmapped fails the read or reads as zeros): titlemem.cpp

// Copies title memory at submission; a title destination (`title_dst`) that
// is not all mapped is left alone.
void copy_mapped(uint8_t* dst, const uint8_t* src, size_t len, bool title_dst) {
    const std::source_location at = std::source_location::current();
    const std::string_view file = at.file_name();
    vicious_gpu_titlemem_copy_mapped(dst, src, len, title_dst ? 1 : 0, reinterpret_cast<const uint8_t*>(file.data()),
                                     file.size(), at.line());
}

// Reads title memory at `src` into `dst`; false if a page of it is not
// readable.
bool read_into(const uint8_t* src, std::span<uint8_t> dst) {
    const std::source_location at = std::source_location::current();
    const std::string_view file = at.file_name();
    return vicious_gpu_titlemem_read_into(src, dst.data(), dst.size(), reinterpret_cast<const uint8_t*>(file.data()),
                                          file.size(), at.line()) != 0;
}

// read_into with no count of reads inside buffers the GPU owns: for the one
// reader that is meant to read them, the upload of a taken buffer's bytes to
// its copy on the card (shadow).
bool read_title(const uint8_t* src, std::span<uint8_t> dst) {
    return vicious_gpu_titlemem_read_title(src, dst.data(), dst.size()) != 0;
}

// Whether we run under Wine (ntdll exports wine_get_version).
bool on_wine() { return vicious_gpu_titlemem_on_wine() != 0; }

// ---- the flights said, and the waits for the card

// The flights in `line`, oldest first.
std::vector<const Flight*> flights_of(const Line& line) {
    std::vector<const Flight*> out;
    for (const Late& item : line.line) {
        if (const Flight* flight = std::get_if<Flight>(&item)) out.push_back(flight);
    }
    return out;
}

// Says `flights` (oldest first, the order they land in; each host queue runs
// its own in that order): their numbers, then each one's lists in the order
// they run, each with its pipelines (the title's programs it binds, and of
// the layer's own passes the host ray-tracing builds and position copies)
// and, for the first `noted` flights in a diagnostics build, the commands it
// noted (VICIOUS_D3D12_DRED). `what` heads every line; `error` says them as
// errors, else as warnings.
void say_flights(std::span<const Flight* const> flights, std::string_view what, size_t noted, bool error) {
    const Level level = error ? Level::Error : Level::Warn;
    std::vector<uint64_t> numbers;
    numbers.reserve(flights.size());
    for (const Flight* f : flights) numbers.push_back(f->number);
    logf(level, TARGET, "{}: {} flights, oldest first (the order they land in): submissions {}", what, flights.size(),
         debug_list(numbers));
    for (size_t i = 0; i < flights.size(); i++) {
        const Flight* f = flights[i];
#ifndef VICIOUS_DIAGNOSTICS
        (void)noted;
#endif
        for (size_t k = 0; k < f->order.size(); k++) {
            const size_t n = f->order[k];
            if (n >= f->lists.size()) continue;
            const HostList* list = host_of(f->lists[n]);
            const std::set<std::string> pipelines = *list->pipelines.lock();
#ifdef VICIOUS_DIAGNOSTICS
            auto notes = list->notes.lock();
            const std::string count = std::format("{} commands noted, ", notes->size());
#else
            const std::string count;
#endif
            logf(level, TARGET, "{}, submission {} ({} queue, fence {}), list {} ({} of {} as they run): {}pipelines {}",
                 what, f->number, queues::name(f->queue), f->fence, n, k + 1, f->order.size(), count,
                 debug_str_set(pipelines));
#ifdef VICIOUS_DIAGNOSTICS
            if (i < noted) {
                size_t said = 0;
                for (const Note& note : *notes) {
                    if (said++ == 400) break;
                    logf(level, TARGET, "{}, submission {}, list {} command: {}", what, f->number, n,
                         first_chars(note.first, 6000));
                }
            }
#endif
        }
    }
}

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: the flights the card has not finished, as the line holds them
// now, each with its lists' pipelines and host queue, and the first one's
// noted commands (each host queue runs its flights in order, so the card
// stands in that one or in the first of the other queue's). Said when a wait
// for the card does not end (wait_card).
void unfinished_flights() {
    auto held = line();
    const std::vector<const Flight*> flights = flights_of(*held);
    if (flights.empty()) {
        logf(Level::Warn, TARGET, "unfinished: no flight in the line");
        return;
    }
    say_flights(flights, "unfinished", 1, false);
}

// Diagnostics: the rest of a wait for the card that already took long, in
// 1 s slices; a removed host device ends the run here. With vkd3d-proton's
// fault report or breadcrumbs on (VKD3D_CONFIG=fault, breadcrumbs) a removed
// device's fences stay where they were (its command.c,
// d3d12_device_removed_unblocks_fences), so the wait would never end.
void wait_long(HANDLE event, std::string_view what) {
    for (;;) {
        if (WaitForSingleObject(event, 1000) != WAIT_TIMEOUT) return;
        if (const Host* h = host(); h && FAILED(h->device->GetDeviceRemovedReason())) {
            fail(std::format("host GPU device removed while {} waited for the card", what));
        }
    }
}
#endif

// Waits for `event`, which the card sets at a fence value. With the
// debugging aids, a wait of more than 10 s is said (once per wait, and again
// when it ends): a title that stops making frames with no other line then
// shows whether the card is what it waits for (a shader that does not end, a
// fence nothing signals) or not; a removed device found after that ends the
// run (wait_long).
void wait_card(HANDLE event, const char* what) {
    mirror::StallNote noted(mirror::Doing::CardWait, 0);
    CardWaitTimed timed;  // VICIOUS_STALL_STACKS: card_wait_*_ms
#ifdef VICIOUS_DIAGNOSTICS
    const auto started = std::chrono::steady_clock::now();
    if (WaitForSingleObject(event, 10'000) != WAIT_TIMEOUT) return;
    logf(Level::Warn, TARGET, "card wait: not ended after 10 s what={}", debug_str(what));
    unfinished_flights();
    wait_long(event, what);
    logf(Level::Warn, TARGET, "card wait: ended after all what={} ms={}", debug_str(what),
         uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started)
                      .count()));
#else
    if (cardwait::mode() == 0) {
        WaitForSingleObject(event, INFINITE);
    } else if (cardwait::wait(event, what) == cardwait::Ended::Removed) {
        fail(std::format("host GPU device removed while {} waited for the card", what));
    }
#endif
}

// ---- read-back and upload buffers

// A buffer of `size` bytes the card writes and we read (a read back), in the
// state copies into it need, counted in `pool` (hostmem).
Com<ID3D12Resource> Host::read_back_buffer(Pool pool, uint64_t size, Here at) const {
    // A piece of a heap of ours (heaps): a copy fills what is read from it.
    const std::string_view file = at.file_name();
    Com<ID3D12Resource> buffer(memory::heaps_buffer(device.get(), memory::HeapKind::ReadBack, pool, size,
                                                    D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE,
                                                    file.data(), file.size(), at.line()));
    if (buffer) {
        note_buffer("read-back", buffer.get(), size);
        return buffer;
    }
    made_at("read-back buffer", size, at);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    const D3D12_RESOURCE_DESC desc = plain_buffer(size);
    // A plain creation of a read-back buffer.
    const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                       D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                       IID_PPV_ARGS(buffer.put()));
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "host buffers: no read-back buffer error={} size={}", error_text(hr), size);
        return {};
    }
    if (buffer) {
        vicious_gpu_hostmem_committed(size_t(pool), &heap, buffer.get());
        note_buffer("read-back", buffer.get(), size);
    }
    return buffer;
}

// A buffer in the upload heap, mapped for writing, counted in `pool`
// (hostmem).
std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> Host::upload_buffer(Pool pool, uint64_t size,
                                                                            Here at) const {
    MADE[0].fetch_add(1, std::memory_order_relaxed);
    MADE[1].fetch_add(size, std::memory_order_relaxed);
    // A piece of a heap of ours (heaps): the CPU fills what it sends, so what
    // the piece held before does not matter.
    const std::string_view file = at.file_name();
    Com<ID3D12Resource> buffer(memory::heaps_buffer(device.get(), memory::HeapKind::Upload, pool, size,
                                                    D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE,
                                                    file.data(), file.size(), at.line()));
    if (buffer) {
        void* data = nullptr;
        // A live upload buffer, mapped whole.
        if (SUCCEEDED(buffer->Map(0, nullptr, &data))) {
            note_buffer("upload", buffer.get(), size);
            return std::make_pair(std::move(buffer), static_cast<uint8_t*>(data));
        }
        buffer = Com<ID3D12Resource>();
    }
    made_at("upload buffer", size, at);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    const D3D12_RESOURCE_DESC desc = plain_buffer(size);
    void* data = nullptr;
    std::string error;
    {
        // VICIOUS_HOST_STALL
        auto timed = commands::hoststall_begin(commands::Kind::Upload, size);
        // A plain creation and mapping of an upload buffer, not zeroed (the
        // CPU writes what the card reads): no clearing of memory the driver
        // takes back for it. A runtime without the flag gets the plain one.
        HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_CREATE_NOT_ZEROED, &desc,
                                                     D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                     IID_PPV_ARGS(buffer.put()));
        if (FAILED(hr))
            hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                 D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                 IID_PPV_ARGS(buffer.put()));
        if (FAILED(hr)) {
            error = error_text(hr);
        } else if (!buffer) {
            error = HostError{S_OK, {}}.text();
        } else {
            hr = buffer->Map(0, nullptr, &data);
            if (FAILED(hr)) error = error_text(hr);
        }
    }
    if (!error.empty()) {
        logf(Level::Warn, TARGET, "host buffers: no upload buffer error={} size={}", error, size);
        return std::nullopt;
    }
    vicious_gpu_hostmem_committed(size_t(pool), &heap, buffer.get());
    note_buffer("upload", buffer.get(), size);
    return std::make_pair(std::move(buffer), static_cast<uint8_t*>(data));
}

}  // namespace vicious::gpu::host
