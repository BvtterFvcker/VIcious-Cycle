// The descriptor tables' lists of a draw state (drawtables.h `Built`): a
// table's list of host view slots built at the first bind that reads it and
// found at later ones, the work of making its entries' memory readable, and
// where a table's constant views read their constants.
#include <windows.h>
#include <d3d12.h>
#include <immintrin.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstring>
#include <format>
#include <mutex>

#include "bridge/gpuhost.h"
#include "bridge/gpu.h"
#include "bridge/gpudrawtables.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpumirror.h"
#include "bridge/gpuresource.h"
#include "bridge/gpurt.h"
#include "bridge/gputexevents.h"
#include "gpu/common.h"
#include "gpu/draw/draw.h"
#include "gpu/diag/cutcheck.h"
#ifdef VICIOUS_DIAGNOSTICS
#include <set>
#include "core/tally.h"
#endif
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"
#include "gpu/resource/views.h"
#include "shader/emit/shader.h"

namespace vicious::gpu::draw {

#ifdef VICIOUS_DIAGNOSTICS
namespace drawstat = descriptor::drawstat;
#endif
using descriptor::Described;
using descriptor::FillCount;
using descriptor::tablefill_add;
using mirror::Who;

namespace {


// Whether a stage with one view table whose list needs entries' views put in
// (`view_entry`) reuses, within the same host list, the list of its own an
// earlier bind made from the same copy of the table for the same program: its
// views are not made again. (Not with the diagnostics, which follow each.)
#ifdef VICIOUS_DIAGNOSTICS
constexpr bool OWN_TABLES_KEPT = false;
#else
constexpr bool OWN_TABLES_KEPT = true;
#endif

// Whether two records (32 bytes) are the same.
bool same_record(const std::array<uint64_t, 4>& a, const std::array<uint64_t, 4>& b) {
    const __m256i differs = _mm256_xor_si256(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(a.data())),
                                             _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b.data())));
    return _mm256_testz_si256(differs, differs) != 0;
}

#ifdef VICIOUS_DIAGNOSTICS
// A D3D12 resource description as a log field shows it.
std::string desc_text(const D3D12_RESOURCE_DESC& d) {
    return std::format(
        "D3D12_RESOURCE_DESC {{ Dimension: D3D12_RESOURCE_DIMENSION({}), Alignment: {}, Width: {}, Height: {}, "
        "DepthOrArraySize: {}, MipLevels: {}, Format: DXGI_FORMAT({}), SampleDesc: DXGI_SAMPLE_DESC {{ Count: {}, "
        "Quality: {} }}, Layout: D3D12_TEXTURE_LAYOUT({}), Flags: D3D12_RESOURCE_FLAGS({}) }}",
        int32_t(d.Dimension), d.Alignment, d.Width, d.Height, d.DepthOrArraySize, d.MipLevels, int32_t(d.Format),
        d.SampleDesc.Count, d.SampleDesc.Quality, int32_t(d.Layout), int32_t(d.Flags));
}
#endif

// `halves::looked`: the unsigned twin of the view at a half place
// (none: the view is used as it is, or there is none).
std::optional<View> halves_twin(const std::optional<View>& view) {
    std::optional<vicious_gpu_view_words> words;
    if (view) words = descriptor::view_words_of(*view);
    const uint32_t unsigned_format = resource::halves_looked(words ? &*words : nullptr);
    if (unsigned_format == 0 || !view) return std::nullopt;
    View twin = *view;
    switch (twin.kind) {
        case ViewKind::Shader:
        case ViewKind::Unordered:
            if (!twin.has_desc()) return std::nullopt;
            twin.words[0] = unsigned_format;
            break;
        case ViewKind::Placed:
            twin.words[14] = unsigned_format;
            break;
        default:
            return std::nullopt;
    }
    return twin;
}

}  // namespace

// ---- helpers

std::string kind_name(uint32_t kind) {
    switch (kind) {
        case used_kind::SRV:
            return "Srv";
        case used_kind::SAMPLER:
            return "Sampler";
        case used_kind::CBV:
            return "Cbv";
        case used_kind::UAV:
            return "Uav";
        default:
            return std::format("Other({})", kind - 4);
    }
}

ID3D12Resource* host_made_of(size_t resource) {
    ID3D12Resource* const* made = resource::resource_host_made(object_at(resource));
    return made ? *made : nullptr;
}

bool flights_write(uint64_t from, uint64_t to) {
    return vicious_gpu_flights_write(size_t(from), size_t(to)) != 0;
}

bool flights_write_only(mirror::Shadow* copy, uint64_t from, uint64_t to) {
    return vicious_gpu_hostdev_flights_write_only(copy, size_t(from), size_t(to)) != 0;
}

std::string debug_strings(const std::vector<std::string>& texts) {
    std::string out = "[";
    for (size_t i = 0; i < texts.size(); i++) {
        if (i != 0) out += ", ";
        out += pipeline::debug_str(texts[i]);
    }
    out += "]";
    return out;
}

std::optional<Staged> staged_record(uint64_t handle) {
    auto r = descriptor::descriptor_staged_record(handle);
    if (!r) return std::nullopt;
    Staged s;
    s.record = *r;
    s.quick = descriptor::stage_quick(*r);
    s.bytes = descriptor::stage_carried_bytes(*r);
    return s;
}

// ---- State: the lists given back

void State::tables_done() {
    memo.clear();
    inputs_drop();
    // The staged slots its lists named may be given back.
    live.end();
    if (tables_gone && dynamic.empty()) return;
    if (tables_gone) {
        static std::once_flag once;
        std::call_once(once, [] {
            logf(Level::Warn, TARGET, "descriptor tables: a list ran again after they were given back");
        });
    }
    descriptor::descriptor_release_dynamic(dynamic);
    dynamic.clear();
    held.clear();
    root_uav_slots.clear();
    // The lists name the slots given back: built again at their next bind
    // (the tables stay described).
    for (auto& slots : table_slots)
        for (auto& s : slots) s.built->reuse();
    for (auto& [key, b] : persistent) {
        b->reuse();
        if (built_pool.size() < BUILT_POOL_MOST) built_pool.push_back(std::move(b));
    }
    // Emptied; a map grown past the bytes a reset keeps is let go
    // (`host::Reuse`, 256 KiB).
    if (persistent.bucket_count() * sizeof(std::pair<uint32_t, void*>) > (256u << 10))
        persistent = decltype(persistent){};
    else
        persistent.clear();
    singles.second.clear();
    list_views.clear();
    word_room = {};
    constant_slots.clear();
#ifdef VICIOUS_DIAGNOSTICS
    seen_kept.clear();
#endif
    own_cache_list = 0;
    own_tables.clear();
    slot_views.forget();
    tables_gone = true;
}

// ---- the lists' types

void Built::reuse() {
    made = false;
    prior = false;
    owed = 0;
    reuse_built_vec(entries);
    reuse_built_vec(owing);
    reuse_built_vec(at);
    reuse_built_vec(words);
    reuse_built_vec(bytes);
    reuse_built_vec(records);
    reuse_built_vec(before);
    reuse_built_vec(before_bytes);
    reuse_built_vec(found);
}

size_t Built::room() const {
    const auto of = [](const auto& v) { return v.capacity() * sizeof(v[0]); };
    return of(entries) + of(owing) + of(at) + of(words) + of(bytes) + of(records) + of(before) + of(before_bytes) +
           of(found);
}

void Built::owe() {
    owing.assign((words.size() + 63) / 64, 0);
    owed = 0;
    loose = false;
    for (uint32_t e : entries) {
        const size_t k = e & descriptor::TABLE_INDEX;
        if ((e & OWED) != 0) {
            owing[k / 64] |= 1ull << (k % 64);
            owed += 1;
        }
        // (Bytes named by their place have the same bit in their word.)
        loose |= own_in(e) == Own::Place && (words[k] & shader::emit::CONSTANTS_IN_HEAP) == 0;
    }
}

bool Built::owes(uint32_t k) const {
    return k / 64 < owing.size() && (owing[k / 64] & 1ull << (k % 64)) != 0;
}

bool Reads::has(uint32_t k) const { return names(k) || std::binary_search(picks.begin(), picks.end(), k); }

void SlotTable::forget() {
    table = 0;
    described = Described{};
    built->reuse();
}

// The table as the flush has it now: its entries, and each one's record read
// where its view keeps it (the title's own fill copies the same 32 bytes into
// a table, for the card to read there).
void BoundTable::take(const vicious_gpu_flush_table& flushed) {
    const std::span given(flushed.entries, flushed.n);
    bool changed = layout != flushed.layout || count != flushed.count || blocks.empty() ||
                   !std::equal(entries.begin(), entries.end(), given.begin(), given.end(),
                               [](uint32_t e, const vicious_gpu_flush_entry& now) { return e == now.entry; });
    if (changed) {
        layout = flushed.layout;
        count = flushed.count;
        entries.clear();
        for (const auto& e : given) entries.push_back(e.entry);
        if (blocks.empty() || room < count) {
            room = std::max<size_t>({count, 2 * room, 64});
            blocks.push_back(std::make_unique<Record[]>(room));
        } else {
            std::fill_n(blocks.back().get(), count, Record{});
        }
    }
    Record* const records = blocks.back().get();
    for (const auto& e : given) {
        const Record now = std::bit_cast<Record>(descriptor::read_record<8>(e.record));
        Record& had = records[e.entry & descriptor::TABLE_INDEX];
        if (same_record(had, now)) continue;
        had = now;
        changed = true;
    }
    changes += changed ? 1 : 0;
}

void BoundTable::forget() {
    layout = 0;
    count = 0;
    entries.clear();
    if (blocks.size() > 1) blocks.erase(blocks.begin(), blocks.end() - 1);
}

void Bits::set(size_t n) {
    const size_t at = n / 64;
    if (at >= words.size()) words.resize(at + 1, 0);
    if (words[at] == 0) set_words.push_back(uint32_t(at));
    words[at] |= 1ull << (n % 64);
}

void Bits::clear() {
    for (uint32_t at : set_words) words[at] = 0;
    set_words.clear();
}

Lasts Steady::lasts() const {
    switch (kind) {
        case Held:
            return Lasts::List;
        case Object:
            return Lasts::Opening;
        default:
            return Lasts::Counts;
    }
}

void Seen::clear() {
    live = 0;
    list = 0;
    refresh = 0;
    textures = 0;
    named.clear();
    empty_list_bits();
}

void Seen::empty_list_bits() {
    read.clear();
    write.clear();
    texture.clear();
    owned_read.clear();
    owned_write.clear();
    object_read.clear();
    buffers_emptied += 1;
    textures_emptied += 1;
    objects_emptied += 1;
}

void Seen::begin(const HostList& host_list, uint64_t serial) {
    if (live != serial) {
        clear();
        live = serial;
    }
    const uint64_t id = host_list.id();
    if (list != id) {
        list = id;
        empty_list_bits();
        refresh = list_refresh_key(host_list).second;
        textures = list_texture_writes(host_list);
    }
}

std::optional<Lasts> Seen::ready(const HostList& host_list, size_t n, uint32_t kind, bool is_texture) {
    if (is_texture) {
        if (kind == used_kind::SRV) {
            if (owned_read.test(n)) return Lasts::List;
            textures_now(host_list);
            if (texture.test(n)) return Lasts::Counts;
        }
        return std::nullopt;
    }
    if (kind == used_kind::UAV) {
        if (owned_write.test(n)) return Lasts::List;
        refreshes_now(host_list);
        if (write.test(n)) return Lasts::Counts;
        return std::nullopt;
    }
    if (owned_read.test(n)) return Lasts::List;
    if (object_read.test(n)) return Lasts::Opening;
    refreshes_now(host_list);
    if (read.test(n)) return Lasts::Counts;
    return std::nullopt;
}

void Seen::made_ready(const HostList& host_list, size_t n, Steady steady) {
    switch (steady.kind) {
        case Steady::Held:
            owned_read.set(n);
            if (steady.writes) owned_write.set(n);
            break;
        case Steady::Object:
            object_read.set(n);
            break;
        case Steady::Read:
        case Steady::Any:
            refreshes_now(host_list);
            read.set(n);
            if (steady.kind == Steady::Any) {
                // (A view of nothing is a texture view to `quick` too.)
                textures_now(host_list);
                write.set(n);
                texture.set(n);
            }
            break;
        case Steady::Texture:
            textures_now(host_list);
            texture.set(n);
            break;
    }
}

void Seen::refreshes_now(const HostList& host_list) {
    const uint64_t epoch = list_refresh_key(host_list).second;
    if (epoch != refresh) {
        refresh = epoch;
        read.clear();
        write.clear();
        buffers_emptied += 1;
    }
}

void Seen::textures_now(const HostList& host_list) {
    const uint64_t writes = list_texture_writes(host_list);
    if (writes != textures) {
        textures = writes;
        texture.clear();
        textures_emptied += 1;
    }
}

void Seen::objects_now() {
    const uint64_t now = resource::bufobj_opened();
    if (now != opened) {
        opened = now;
        object_read.clear();
        objects_emptied += 1;
    }
}

void count_view([[maybe_unused]] Sight sight) {
#ifdef VICIOUS_DIAGNOSTICS
    drawstat::add(drawstat::SIGHTS + size_t(sight), 1);
#endif
}

uint32_t entries_in(const descriptor::Heap& heap, uint64_t table) {
    const uint64_t end = heap.end();
    const uint64_t bytes = end > table ? end - table : 0;
    const uint64_t k = bytes / 32 + (bytes % 32 != 0 ? 1 : 0);
    return k > UINT32_MAX ? UINT32_MAX : uint32_t(k);
}

// ---- where a table's constant views read their constants

std::optional<Constants> piece_constants(const HostList& list, uint64_t address, uint32_t size) {
    auto from = mirror::pieces_readable_unwritten(address, mirror::PieceReader::Constants);
    if (!from) {
        vicious_gpu_card_constants_add(10);
        return std::nullopt;
    }
    auto to = list_constant_view(list, size);
    if (!to) {
        vicious_gpu_card_constants_add(11);
        return std::nullopt;
    }
    // `size` bytes of the list's scratch memory, which it holds until its
    // reset.
    if (!mirror::read_title(reinterpret_cast<const uint8_t*>(uintptr_t(*from)), to->data, size)) return std::nullopt;
    return Constants::at(Com<ID3D12Resource>::share(to->buffer), to->offset);
}

std::optional<Constants> table_constants(const HostList& list, descriptor::HostHeap& host, Memo& memo,
                                         FilledBlocks& filled, uint64_t address, uint32_t size) {
    const uint64_t len = size;
    // Fed in the card's memory (heapfeed): read where it is, at its offset in
    // the heap view. Its bytes are complete before the list is closed
    // (announced before, and the list's submission goes behind their
    // copies). The ask for its refresh moves no bytes: the submission reads
    // it as the list's read of that memory.
    if (mirror::heapfeed_holds(address, len)) {
        mirror::ShadowRef shadow = memo.find(address, len, Asker::Constants);
        if (shadow && shadow->fed) {
            if (auto units = host.heap_view(address, size)) {
                shadow_refresh(list, shadow.get(), address, len, ask_sized(Who::TableCbv, len));
                vicious_gpu_constants_in_place_add();
#ifdef VICIOUS_DIAGNOSTICS
                drawstat::add(drawstat::CONSTANTS_OFF_256, address % 256 != 0 ? 1 : 0);
#endif
                return Constants::in_heap(*units);
            }
            // No heap view: on 256 bytes with the view's room, bound in the
            // card buffer where it is, as a root view is; else filled from
            // title memory below.
            if (shadow->room(address) >= round_256(len)) {
                auto offset = shadow->offset_in(address);
                if (offset && *offset % 256 == 0) {
                    shadow_refresh(list, shadow.get(), address, len, ask_sized(Who::TableCbv, len));
                    return Constants::at(Com<ID3D12Resource>::share(shadow->buffer.get()), *offset);
                }
            }
#ifdef VICIOUS_DIAGNOSTICS
            drawstat::add(drawstat::CONSTANTS_NOT_VIEWED, 1);
#endif
        }
    }
    // Memory whose bytes are in a buffer on the card (what flights' shaders
    // write, or memory the GPU owns): read there. On 256 bytes with the
    // view's room they are read where they are, as the console reads them
    // and as a root view is (`root_view`): the title's barriers order the
    // read behind the write. Elsewhere the bytes are copied on the card into
    // the list's constants buffer, a copy between two transitions behind a
    // wait for every earlier store; or, inside a piece no program writes,
    // read on the CPU from its system copy.
    auto on_card = [&](mirror::Shadow* shadow, size_t which) -> std::optional<Constants> {
        shadow_refresh(list, shadow, address, len, ask_sized(Who::TableCbv, len));
        const uint64_t gpu = shadow->gpu(address);
        const char* reason = nullptr;
        if (gpu % 256 != 0) {
            if (address % 256 == 0) vicious_gpu_card_constants_add(7);
            // Inside a piece: its system copy's bytes, read on the CPU with
            // no copy on the card where no program writes the piece
            // (`piece_constants`).
            if (shadow->pieces) {
                vicious_gpu_card_constants_add(8);
                if (auto at = piece_constants(list, address, size)) {
                    vicious_gpu_card_constants_add(9);
                    return at;
                }
            }
            vicious_gpu_card_constants_add(which + 1);
            reason = "not on 256 bytes of the host buffer";
        } else if (shadow->room(address) < round_256(len)) {
            vicious_gpu_card_constants_add(which + 2);
            reason = "no room for the view in the host buffer";
        } else if (auto offset = shadow->offset_in(address); offset && *offset % 256 == 0) {
            vicious_gpu_card_constants_add(which);
            return Constants::at(Com<ID3D12Resource>::share(shadow->buffer.get()), *offset);
        } else {
            reason = "not on 256 bytes of the host buffer's own bytes";
        }
#ifdef VICIOUS_DIAGNOSTICS
        // The first copies in each 64 KiB of title memory, named: what the
        // title keeps there says what would let the view be bound.
        static std::mutex named_lock;
        static std::vector<uint64_t> named;
        {
            std::lock_guard g(named_lock);
            if (named.size() < 32 && std::find(named.begin(), named.end(), address >> 16) == named.end()) {
                named.push_back(address >> 16);
                const uint64_t start = shadow->start;
                const uint64_t span = shadow->len;
                logf(Level::Debug, TARGET,
                     "constant view: copied on the card ({}): title {:#x}, {} bytes, {:#x} bytes into the copy of "
                     "{:#x}+{:#x}",
                     reason, address, size, address - start, start, span);
            }
        }
#else
        (void)reason;
#endif
        auto got = list_card_constants_at(list, shadow, address, len);
        if (!got) return std::nullopt;
        return Constants::at(std::move(got->first), got->second);
    };
    if (vicious_gpu_host_late() != 0 && flights_write(address, address + size)) {
        mirror::ShadowRef shadow = memo.find(address, len, Asker::Constants);
        if (shadow && !shadow->fed && flights_write_only(shadow.get(), address, address + size)) {
            if (auto at = on_card(shadow.get(), 0)) return at;
        }
    }
    const mirror::Owned owned = mirror::regions_owned_of(size_t(address), size);
    if (owned == mirror::Owned::All || mirror::pieces_holds(address)) {
        mirror::ShadowRef shadow = memo.find(address, len, Asker::Constants);
        if (shadow && shadow->owned_only()) {
            if (auto at = on_card(shadow.get(), 3)) return at;
        }
    }
    if (owned != mirror::Owned::None)
        mirror::regions_refused(mirror::RegionRefused::Constants, size_t(address), size);
    const auto now = list_refresh_key(list);
    FilledBlocks::Block& block = filled.at(address, size);
    if (block.buffer && block.list == now && block.address == address && block.size == size) {
        Constants again = Constants::at(Com<ID3D12Resource>::share(block.buffer), block.offset);
        again.scratch = true;
        return again;
    }
    auto to = list_constant_view(list, len);
    if (!to) return std::nullopt;
    list_defer_fill(list, to->data, reinterpret_cast<const uint8_t*>(uintptr_t(address)), size, StepFrom::FillTable);
#ifdef VICIOUS_DIAGNOSTICS
    drawstat::add(drawstat::CONSTANTS_FILLED, 1);
#endif
    block = FilledBlocks::Block{now, address, to->offset, size, to->buffer};
    Constants at = Constants::at(Com<ID3D12Resource>::share(to->buffer), to->offset);
    at.scratch = true;
    return at;
}

// ---- the constants read from root CBVs

namespace {
// Root CBVs set to a table's constants since the last line: in the fed heap
// where they are; at a slot's own buffer; zeros (a view of nothing); filled
// into scratch memory again, as the program reads past what the slot shows;
// left as zeros for want of a place.
enum DirectCount : size_t { DirectHeap, DirectSlot, DirectZeros, DirectFilled, DirectRefused, DIRECT_COUNTS };
#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uint64_t> DIRECT_STATS[DIRECT_COUNTS];
std::atomic<uint64_t> DIRECT_NEXT{0};
#endif

void direct_line() {
#ifdef VICIOUS_DIAGNOSTICS
    const uint64_t now = GetTickCount64();
    uint64_t next = DIRECT_NEXT.load(std::memory_order_relaxed);
    if (now < next || !DIRECT_NEXT.compare_exchange_strong(next, now + 30000, std::memory_order_relaxed)) return;
    if (next == 0) return;
    uint64_t n[DIRECT_COUNTS];
    for (size_t i = 0; i < DIRECT_COUNTS; i++) n[i] = DIRECT_STATS[i].exchange(0, std::memory_order_relaxed);
    logf(Level::Info, TARGET,
         "tables' constants read from root constant buffers, about 30 s: {} where they are "
         "in the fed heap, {} in a buffer of the list's, {} of a view of nothing (zeros), {} filled again for a read "
         "past the view, {} left as zeros for want of a place",
         n[DirectHeap], n[DirectSlot], n[DirectZeros], n[DirectFilled], n[DirectRefused]);
#endif
}
}  // namespace

// Where the constants that a program reads from root CBVs lie, for
// the table at `table`, whose list is `listed`: at each entry the bytes the
// entry's word names for a raw read. The fed heap's are bound from the 256
// bytes they begin in, with the rows past it; a slot's own begin on 256. Where
// a program reads past the bytes a slot shows, where a raw read gives zeros,
// the list's scratch memory gets the view's bytes with zeros behind them.
void State::direct_constants(const HostList& list, const descriptor::HostHeap& host, Records records,
                             const pipeline::TablePlan& plan, const Built& listed) {
    const auto [heap_gpu, heap_len] = host.heap_view_place();
    // (For the diagnostics report's line alone: counted at every table by
    // every recording thread.)
    auto count = []([[maybe_unused]] DirectCount c) {
#ifdef VICIOUS_DIAGNOSTICS
        DIRECT_STATS[c].fetch_add(1, std::memory_order_relaxed);
#endif
    };
    // The view's bytes, then zeros, in the list's scratch memory.
    auto filled = [&](uint32_t k, uint32_t end) -> std::optional<uint64_t> {
        const auto view = descriptor::descriptor_view(records.at(k));
        if (!view || view->kind != ViewKind::Constant || view->a == 0) return std::nullopt;
        const uint32_t size = view->constant_size();
        const uint64_t room = round_256(std::max(size, end));
        auto to = list_scratch_view(list, room);
        if (!to || to->gpu % 256 != 0) return std::nullopt;
        std::memset(to->data, 0, size_t(room));
        if (size != 0)
            list_defer_fill(list, to->data, reinterpret_cast<const uint8_t*>(uintptr_t(view->a)), size,
                            StepFrom::FillTable);
        return to->gpu;
    };
    for (const auto& [k, reg, end] : plan.direct) {
        if (reg >= direct_cbv.size()) continue;
        const uint32_t word = k < listed.words.size() ? listed.words[k] : host.title_null();
        uint64_t gpu = 0;
        uint32_t rows = 0;
        if ((word & shader::emit::CONSTANTS_IN_HEAP) != 0) {
            const uint64_t offset = uint64_t(word & ~shader::emit::CONSTANTS_IN_HEAP) * 16;
            if (heap_gpu != 0 && offset + end <= heap_len) {
                const uint64_t at = heap_gpu + offset;
                gpu = at & ~uint64_t(255);
                rows = uint32_t(at & 255) / 16;
                count(DirectHeap);
            } else if (const auto at = filled(k, end)) {
                gpu = *at;
                count(DirectFilled);
            }
        } else if (const auto it = constant_slots.find(word); it != constant_slots.end()) {
            const ConstantSlot& slot = it->second;
            if (end <= slot.bytes) {
                gpu = slot.gpu;
                count(DirectSlot);
            } else if (slot.scratch) {
                if (const auto at = filled(k, end)) {
                    gpu = *at;
                    count(DirectFilled);
                }
            }
        } else {
            count(DirectZeros);
            continue;
        }
        if (gpu == 0) {
            count(DirectRefused);
            const uint32_t entry = k, last = end;
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                                   "tables' constants: a program reads past a view whose bytes are the card's own, or "
                                   "past the fed heap: it reads zeros entry={} end={} word={:#x}",
                                   entry, last, word));
            continue;
        }
        direct_cbv[reg] = gpu;
        direct_words[0] |= rows << (4 * reg);
    }
    direct_line();
}

// Where the raw buffers that a program reads from root SRVs lie, likewise: a
// view named by its bytes' place in the fed heap goes on to the heap's end, as
// the raw view its list's word is read through does; any other ends where the
// title's view does, on the copy its slot shows. That copy is asked for by the
// list like any other a root view names: the entry's own work may stand for a
// copy that another has replaced since, and only the list's hold keeps the
// memory behind an address the card reads with no view until the list has run.
void State::direct_buffers(const HostList& list, const descriptor::HostHeap& host, Records records,
                           const pipeline::TablePlan& plan, const Built& listed, const Counts& now) {
    const SpringPaths::Key key{reinterpret_cast<size_t>(&plan), listed.chunk, listed.heap, listed.offset, listed.part,
                               listed.list, listed.live, listed.writes, now,
                               InputKey{list_refresh_key(list), descriptor::stage_buffers_seq(), mirror::frame_current()}};
    SpringPaths::Place& place = spring_paths.at(key);
    if (place.whole && place.key == key) {
        for (const SpringPaths::Path& p : place.paths) {
            if (p.copy.shadow)
                shadow_used_by(list, p.copy.shadow.get(), p.copy.address, p.copy.len, ask_sized(Who::TableSrv, p.copy.len));
            direct_srv[p.reg] = p.gpu;
            direct_words[1 + p.reg] = p.words;
        }
        return;
    }
    place.key = key;
    place.whole = true;
    place.paths.clear();
    const auto [heap_gpu, heap_len] = host.heap_view_place();
    for (const auto& [k, reg] : plan.direct_buffers) {
        if (reg >= direct_srv.size()) continue;
        const uint32_t word = k < listed.words.size() ? listed.words[k] : host.title_null();
        if (word == host.title_null()) continue;
        // The view's bytes, and those from its start to its buffer's end.
        uint64_t gpu = 0, bytes = 0, room = 0;
        mirror::ShadowRef copy;
        uint64_t ask_at = 0;
        if ((word & shader::emit::BYTES_IN_HEAP) != 0) {
            const uint64_t offset = uint64_t(word & ~shader::emit::BYTES_IN_HEAP) * 16;
            if (heap_gpu == 0 || offset >= heap_len) {
                place.whole = false;
                continue;
            }
            gpu = heap_gpu + offset;
            bytes = room = heap_len - offset;
        } else {
            const auto view = descriptor::descriptor_view(records.at(k));
            const auto ask = view ? descriptor::host_copy_ask(*view) : std::nullopt;
            if (!ask) {
                place.whole = false;
                continue;
            }
            ask_at = ask->at;
            if (ask->extent) {
                const auto [base, width] = *ask->extent;
                // (The console is lax: a view may begin past its buffer's end.)
                if (ask->at >= base && ask->at - base < std::max<uint64_t>(width, 1))
                    copy = memo.find(base, width, Asker::TableView);
            }
            if (!copy) copy = memo.find(ask->at, ask->len, Asker::TableView);
            if (!copy || !copy->offset_in(ask->at)) {
                place.whole = false;
                continue;
            }
            gpu = copy->gpu(ask->at);
            room = copy->room(ask->at);
            bytes = std::min(ask->len, room);
        }
        // (whole dwords, no more than a read's offset goes to)
        bytes = std::min<uint64_t>((bytes + 3) & ~uint64_t(3), shader::emit::BUFFER_REACH);
        // A read of four dwords begins at the view's first byte at the lowest. A buffer that ends before the fourth
        // goes on to the end of its 64 KiB of the heap.
        const bool four = room >= 16 || (gpu & 0xffff) <= 0x1'0000 - 16;
        if (gpu % 4 != 0 || bytes > room || !four) {
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                                   "tables' buffers: a view that is not of whole dwords, or ends with its heap's page, is "
                                   "read as zeros entry={} bytes={} word={:#x}",
                                   k, bytes, word));
            continue;
        }
        if (copy) shadow_refresh(list, copy.get(), ask_at, bytes, ask_sized(Who::TableSrv, bytes));
        direct_srv[reg] = gpu;
        // (Path ends at cliff: man may look three steps past his last stone, if ground is still there. Ground comes in
        // pieces of 64 KiB, whole or not at all. No look past: he steps back and picks the wrong stones.)
        const uint64_t ground = (0x1'0000 - ((gpu + bytes) & 0xffff)) & 0xffff;
        const uint32_t behind = uint32_t(std::min<uint64_t>(std::max(room - bytes, ground) / 4, 3));
        direct_words[1 + reg] = uint32_t(bytes) - (3 - behind);
        place.paths.push_back({reg, direct_words[1 + reg], gpu, InputCopy{std::move(copy), ask_at, bytes}});
    }
}

// ---- State: a stage's tables

void State::table_entry(const HostList& list, const UsedResource& u, bool is_compute) const {
    const auto& roots = roots_ref(is_compute);
    if (u.slot >= roots.size() || roots[u.slot].kind != Root::Kind::Table) return;
    const uint64_t handle = roots[u.slot].a + uint64_t(u.table_offset_dwords) * 4;
    descriptor::Heap* heap = heap_of(handle);
    if (!heap) return;
    descriptor::HostHeap* host = heap->host();
    const auto at_index = heap->index(handle);
    if (!host || !at_index) return;
#ifdef VICIOUS_DIAGNOSTICS
    resource::nullviews_clear();
#endif
    if (auto view = host->mirror(*at_index, handle, true)) {
        // Why the slot reads nothing: as made now, or as made before.
#ifdef VICIOUS_DIAGNOSTICS
        {
            const uint8_t now = resource::nullviews_last();
            const uint8_t why = now != 0 ? now : host->null_why(*at_index);
            resource::nullviews_note(why, u.slot, u.table_offset_dwords, descriptor::view_words_of(*view));
        }
#endif
        readable(list, u.kind, *view, nullptr);
#ifdef VICIOUS_DIAGNOSTICS
        if (descriptor::host_is_texture_view(*view))
            vicious_gpu_texlevels_bind(reinterpret_cast<size_t>(list.host), handle);
#endif
    }
}

bool State::past_host(const UsedResource& u, bool is_compute) const {
    const auto& roots = roots_ref(is_compute);
    if (u.slot >= roots.size() || roots[u.slot].kind != Root::Kind::Table) return false;
    const uint64_t table = roots[u.slot].a;
    const uint64_t end = table + uint64_t(u.table_offset_dwords) * 4;
    descriptor::Heap* heap = heap_of(table);
    if (!heap) return false;
    descriptor::HostHeap* host = heap->host();
    const auto at_index = heap->index(end);
    if (!host || !at_index) return false;
    return *at_index >= host->count;
}

void State::sampler_tables(const HostList& list, const std::vector<UsedResource>& used, bool is_compute) const {
#ifdef VICIOUS_DIAGNOSTICS
    drawstat::Span whole(drawstat::TABLES, drawstat::TABLES_T);
#endif
    // (The plan's entries read through tables.)
    const auto& roots = roots_ref(is_compute);
    for (const auto& u : used) {
        if (u.slot >= roots.size() || roots[u.slot].kind != Root::Kind::Table) continue;
        descriptor::Heap* heap = heap_of(roots[u.slot].a);
        if (heap && heap->samplers() && !past_host(u, is_compute)) table_entry(list, u, is_compute);
    }
}

std::optional<D3D12_GPU_DESCRIPTOR_HANDLE> State::table_lists(const HostList& list, const pipeline::Translated& t,
                                                              const pipeline::Plan& plan, bool is_compute,
                                                              std::vector<std::pair<uint8_t, uint32_t>>& made) {
#ifdef VICIOUS_DIAGNOSTICS
    drawstat::Span whole(drawstat::TABLES, drawstat::TABLES_T);
    drawstat::Span binds(drawstat::LIST_BINDS, drawstat::LIST_T);
#endif
    std::vector<uint32_t> words = std::move(scratch.words);
    std::vector<Placed> starts = std::move(scratch.starts);
    std::vector<uint32_t> selected = std::move(scratch.selected);
    words.clear();
    starts.clear();
    auto handle = stage_lists(list, t, plan, is_compute, made, words, starts, selected);
    scratch.words = std::move(words);
    scratch.starts = std::move(starts);
    scratch.selected = std::move(selected);
#ifdef VICIOUS_DIAGNOSTICS
    if (!handle) drawstat::add(drawstat::LIST_DROPPED, 1);
#endif
    return handle;
}

// A table's list is built at the first bind that reads it and found at later
// ones (`stand`). The stage reads it as it is, unless it is shown the
// unsigned twin of a view at an entry (resource::halves), reads an entry
// named by its bytes' place that its program does not take so (`bytes_word`),
// or names or selects an entry at or past the table's size: then it reads a
// list of its own, made at this bind, the table's with the twins and those
// entries' views in place and the null slot past the table's end.
//
// The stage reads its lists through one raw view of a scratch chunk: a list
// that lies in another chunk than the bind's is copied into it, its words
// only, and lies there from then on.
std::optional<D3D12_GPU_DESCRIPTOR_HANDLE> State::stage_lists(const HostList& list, [[maybe_unused]] const pipeline::Translated& t,
                                                              const pipeline::Plan& plan, bool is_compute,
                                                              std::vector<std::pair<uint8_t, uint32_t>>& made,
                                                              std::vector<uint32_t>& words,
                                                              std::vector<Placed>& starts,
                                                              std::vector<uint32_t>& selected) {
    if (heaps[0] == 0) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                               "draw: dropped, a stage reads its tables through lists without a bound view heap"));
        return std::nullopt;
    }
    if (plan.direct) {
        // A table that is not set, or a view of nothing: zeros.
        const auto zeros = mirror::shadow_zeros();
        if (!zeros) return std::nullopt;
        direct_cbv.fill(*zeros);
        direct_srv.fill(*zeros);
        direct_words.fill(0);
    }
    descriptor::Heap& heap = descriptor::descriptor_heap(reinterpret_cast<const void*>(heaps[0]));
    descriptor::HostHeap* host = heap.host();
    if (!host) return std::nullopt;
    const size_t heap_key = reinterpret_cast<size_t>(&heap);
    const bool staged_here = descriptor::stage_region_in(host->descriptor_heap());
    // Live from here, before any look at a staged view: what the lists name
    // and made readable stands while the state stays live.
    const uint64_t serial = live.begin();
    seen.begin(list, serial);
    // The counts the lists stand under, before any record's slot is loaded:
    // a count that moves after this is found moved at the next bind.
    Counts now;
    {
        const uint64_t moved = descriptor::stage_moved();
        seen.refreshes_now(list);
        seen.textures_now(list);
        seen.objects_now();
        now = Counts{moved, seen.buffers_emptied, seen.textures_emptied, seen.objects_emptied};
    }
    if (plan.halves) resource::halves_add(resource::HalvesN::Binds, 1);
    // A stage with one table (OWN_TABLES_KEPT); the key of the list of
    // its own made at this bind, to keep once it is placed.
    const bool cache_on = OWN_TABLES_KEPT && plan.tables.size() == 1;
    if (const uint64_t list_id = list.id(); own_cache_list != list_id) {
        own_cache_list = list_id;
        own_tables.clear();
        slot_views.forget();
    }
    std::optional<OwnTableKey> own_key;
    for (const auto& table_plan : plan.tables) {
        const uint8_t slot = table_plan.slot;
        uint64_t table = 0;
        {
            const auto& roots = roots_ref(is_compute);
            if (slot >= roots.size() || roots[slot].kind != Root::Kind::Table) continue;
            table = roots[slot].a;
        }
        Described described{};
        const BoundTable* views = nullptr;
        if (const auto& slots = table_slots[is_compute ? 1 : 0]; slot < slots.size() && slots[slot].table == table) {
            described = slots[slot].described;
            if (described.kind == Described::Bound) {
                views = &bound[is_compute ? 1 : 0][slots[slot].of];
                // (Bound anew since at another root parameter: not this
                // stage's table any more.)
                if (views->changes != slots[slot].changes) described = Described{};
            }
        }
        // A table of another heap (samplers): as without lists, its entries'
        // host slots made from the title's records. (The view heap is the
        // bound heap `heap_of` asks first, and the other is a sampler heap:
        // the table is of the view heap exactly when it lies in it.)
        if (!views && !heap.index(table)) {
            for (const auto& u : table_plan.used)
                if (!past_host(u, is_compute)) table_entry(list, u, is_compute);
            continue;
        }
#ifdef VICIOUS_DIAGNOSTICS
        drawstat::add(drawstat::LIST_TABLES, 1);
#endif
        const Records records{table, views ? views->count : entries_in(heap, table)};
        At at;
        switch (described.kind) {
            case Described::None:
                VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                                       "descriptor table: a draw or dispatch reads one nothing described (not the "
                                       "table of its thread's last fill, not a persistent table), it is dropped "
                                       "slot={} table={:#x}",
                                       slot, table));
                tablefill_add(FillCount::Dropped, 1);
                return std::nullopt;
            case Described::Transient:
            case Described::Bound:
                at = At::slot(slot);
                break;
            case Described::Persistent:
                at = At::persistent(uint32_t(described.value));
                break;
        }
        // The entries the stage reads beside those it names: those it selects
        // by a root constant, those it moves halves through (a range of
        // several views names only its first).
        std::span<const uint32_t> picks;
        if (table_plan.indexed.empty() && (table_plan.halves.empty() || table_plan.halves.back() < LIST_MOST)) {
            picks = table_plan.halves;
        } else {
            selected.clear();
            for (const auto& picked : table_plan.indexed) {
                const uint32_t constant = user_value(is_compute, picked.constant_slot, 0, picked.constant_dword);
                // The shader adds i32 byte offsets and shifts by 5.
                selected.push_back((picked.byte_offset + (constant << (picked.shift & 31))) / 32);
            }
            selected.insert(selected.end(), table_plan.halves.begin(), table_plan.halves.end());
            std::sort(selected.begin(), selected.end());
            selected.erase(std::unique(selected.begin(), selected.end()), selected.end());
            if (!selected.empty() && selected.back() >= LIST_MOST) {
                VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                                       "table entry: one selected past the most a list holds is not written slot={}",
                                       slot));
                std::erase_if(selected, [](uint32_t k) { return k >= LIST_MOST; });
            }
            picks = selected;
        }
        const Reads reads{table_plan.named, table_plan.named_bits, picks};
        std::unique_ptr<Built> standing = lent ? std::move(lent) : std::make_unique<Built>();
        std::unique_ptr<Built> built = std::exchange(built_mut(is_compute, at), std::move(standing));
        const bool stood =
            stand(list, *host, heap_key, staged_here, records, described, views, now, reads, *built);
        lent = std::exchange(built_mut(is_compute, at), std::move(built));
        if (!stood) return std::nullopt;
        const uint32_t reach =
            std::max<uint32_t>(uint32_t(table_plan.named.size()), picks.empty() ? 0 : picks.back() + 1);
#ifdef VICIOUS_DIAGNOSTICS
        if (diag::CUT_GROUP != 0) {
            const std::string program = program_of(pipeline, &t);
            for (uint32_t k = 0; k < std::min(reach, records.count); k++) {
                if (!reads.has(k)) continue;
                const auto view = descriptor::descriptor_view(records.at(k));
                const bool nothing = !view || descriptor::stage_of_nothing(*view) ||
                                     (view->kind == ViewKind::Constant && (view->a == 0 || view->constant_size() == 0));
                diag::cut_note(program, slot, k,
                               nothing ? 0 : descriptor::host_is_texture_view(*view) ? uint64_t(view->a) : 1);
            }
        }
#endif
        // The entries at which the shader is shown the unsigned twin of a
        // 16-bit float or signed view (resource::halves).
        std::vector<std::tuple<uint32_t, View, View>> twins;
        if (!table_plan.half_dwords.empty()) twins = half_twins(live.serial(), records, table_plan.half_dwords);
        const Built& listed = built_ref(is_compute, at);
        if (!table_plan.direct.empty()) direct_constants(list, *host, records, table_plan, listed);
        if (!table_plan.direct_buffers.empty()) direct_buffers(list, *host, records, table_plan, listed, now);
        const size_t len = listed.words.size();
        // The entries named by their bytes' place that the stage reads and
        // whose word its program takes as a slot alone (`slot_views`): each
        // with the class the layout names it as.
        auto& viewed = scratch.viewed;
        viewed.clear();
        for (uint32_t k : listed.bytes) {
            const bool slot_bit =
                k / 64 < table_plan.slot_bits.size() && (table_plan.slot_bits[k / 64] & 1ull << (k % 64)) != 0;
            if (!((table_plan.every_slot || slot_bit) && reads.has(k))) continue;
            if (k >= listed.at.size() || listed.at[k] == 0) continue;
            const size_t i = size_t(listed.at[k]) - 1;
            if (i >= listed.entries.size()) continue;
            viewed.emplace_back(k, entry_kind(listed.entries[i]));
        }
        // The same copy of the table for the same program in this host list:
        // the list of its own an earlier bind made.
        std::optional<OwnTableKey> cache_key;
        if (cache_on && twins.empty() && !viewed.empty() && picks.empty() && reach <= len)
            cache_key = OwnTableKey{heap_key, listed.chunk, listed.offset, reinterpret_cast<size_t>(&table_plan)};
        const auto cached = cache_key ? own_tables.find(*cache_key) : own_tables.end();
        if (twins.empty() && viewed.empty() && reach <= len) {
            starts.push_back(Placed{slot, Source::table(at), len, listed.chunk, listed.offset});
        } else if (cached != own_tables.end()) {
            const auto [own_chunk, own_offset, own_len] = cached->second;
            starts.push_back(Placed{slot, Source::table(at), own_len, own_chunk, own_offset});
        } else {
            own_key = cache_key;
            if (reach > listed.count) {
                VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                                       "table entry: a stage names or selects one at or past the table's size, it "
                                       "reads the null slot slot={} reach={} count={}",
                                       slot, reach, listed.count));
            }
            const size_t start = words.size();
            words.insert(words.end(), listed.words.begin(), listed.words.end());
            words.resize(start + std::max<size_t>(len, reach), host->title_null());
            // Each twin made readable as the kind the layout names its entry
            // as. A place the layout does not name has no twin: the title
            // wrote no record there, and it reads the null slot as in the
            // table's list.
            std::vector<std::optional<uint32_t>> kinds;
            kinds.reserve(twins.size());
            for (const auto& twin : twins) {
                std::optional<uint32_t> named_as;
                for (uint32_t e : listed.entries) {
                    if ((e & descriptor::TABLE_INDEX) == std::get<0>(twin)) {
                        named_as = entry_kind(e);
                        break;
                    }
                }
                kinds.push_back(named_as);
            }
            if (!twins.empty()) resource::halves_add(resource::HalvesN::Fresh, 1);
            for (size_t i = 0; i < twins.size(); i++) {
                if (!kinds[i]) continue;
                const auto& [k, view, twin] = twins[i];
                auto word = twin_entry(list, *host, heap_key, view, twin, *kinds[i]);
                if (!word) return std::nullopt;
                if (start + k < words.size()) words[start + k] = *word;
            }
            if (table_plan.every_slot) tablefill_add(FillCount::ByteViewsEvery, viewed.size());
            for (const auto& [k, named_as] : viewed) {
                auto word = view_entry(list, *host, heap_key, records.at(k), named_as);
                if (!word) return std::nullopt;
                if (start + k < words.size()) words[start + k] = *word;
            }
            starts.push_back(Placed{slot, Source::own(start), words.size() - start, 0, 0});
        }
        // Diagnostics: the constant views in the heap view this stage reads
        // past their size (constcheck).
#ifdef VICIOUS_DIAGNOSTICS
        if (!starts.empty()) {
            const Placed placed = starts.back();
            for (const auto& [dword, end, computed] : table_plan.constant_reads) {
                const size_t k = dword / 8;
                std::optional<uint32_t> word;
                if (placed.source.kind == Source::Table) {
                    const auto& w = built_ref(is_compute, placed.source.at).words;
                    if (k < w.size()) word = w[k];
                } else if (k < placed.len) {
                    word = words[placed.source.start + k];
                }
                if (!word || (*word & shader::emit::CONSTANTS_IN_HEAP) == 0) continue;
                auto view = descriptor::descriptor_view(records.at(uint32_t(k)));
                if (!view || view->kind != ViewKind::Constant) continue;
                const vicious::gpu::pipeline::ConstPlace place{reinterpret_cast<size_t>(&t), slot, dword};
                vicious::gpu::pipeline::constcheck_read_past(place, view->a, view->constant_size(), end, computed,
                                                             [&] { return program_of(pipeline, &t); });
            }
        }
#endif
    }
    // A stage that reads no view table here still reads its view.
    const bool lone = starts.empty();
    if (lone) {
        words.push_back(host->title_null());
        starts.push_back(Placed{0, Source::own(0), 1, 0, 0});
    }
    // The stage's own lists, together.
    if (!words.empty()) {
        auto put_at = put(list, heap_key, *host, words);
        if (!put_at) return std::nullopt;
        const auto [chunk, offset] = *put_at;
        for (auto& p : starts) {
            if (p.source.kind == Source::Own) {
                p.chunk = chunk;
                p.offset = offset + uint64_t(p.source.start) * 4;
            }
        }
        if (own_key && starts.size() == 1 && starts[0].source.kind == Source::Own)
            own_tables.insert_or_assign(*own_key, std::tuple{starts[0].chunk, starts[0].offset, starts[0].len});
    }
    // One chunk: that of the stage's own lists, written just now, else that
    // of the first table's list. Lists elsewhere are copied into room taken
    // for them together; if that room is in another chunk (the list's scratch
    // memory has gone on to its next), that chunk is the bind's and the rest
    // follow: three rounds at most, the lists in the first chunk, then those
    // in the second.
    size_t target = starts[0].chunk;
    for (const auto& p : starts) {
        if (p.source.kind == Source::Own) {
            target = p.chunk;
            break;
        }
    }
    for (int round = 0; round < 3; round++) {
        size_t away = 0;
        for (const auto& p : starts)
            if (p.chunk != target) away += p.len;
        if (away == 0) break;
        auto room = place(list, heap_key, *host, away);
        if (!room) return std::nullopt;
        const auto [chunk, offset, to] = *room;
        size_t at = 0;
        for (auto& p : starts) {
            if (p.chunk == target) continue;
            // Room for `away` words at `to`, of the list's scratch memory,
            // which nothing else writes; `at` and the list's length are
            // within it.
            const uint32_t* from = p.source.kind == Source::Table ? built_ref(is_compute, p.source.at).words.data()
                                                                  : words.data() + p.source.start;
            std::memcpy(to + at, from, p.len * 4);
            p.chunk = chunk;
            p.offset = offset + uint64_t(at) * 4;
            if (p.source.kind == Source::Table) {
                Built& b = *built_mut(is_compute, p.source.at);
                b.chunk = p.chunk;
                b.offset = p.offset;
                tablefill_add(FillCount::Copied, 1);
            }
            at += p.len;
        }
        target = chunk;
    }
    // Diagnostics: the lists' slots that show a destroyed object (shows).
#ifdef VICIOUS_DIAGNOSTICS
    if (vicious_gpu_shows_stale_any() != 0) {
        for (const auto& p : starts) {
            const uint32_t* list_words = p.source.kind == Source::Table
                                             ? built_ref(is_compute, p.source.at).words.data()
                                             : words.data() + p.source.start;
            auto program = [&] { return program_of(pipeline, &t); };
            vicious_gpu_shows_listed(list_words, p.len, host->cpu, host->step,
                                     &commands::detail::make_text<decltype(program)>, &program);
        }
    }
#endif
    auto found = list_views.find(std::pair{heap_key, target});
    const bool together = std::all_of(starts.begin(), starts.end(), [&](const Placed& p) { return p.chunk == target; });
    if (found == list_views.end() || !together) {
        VICIOUS_DRAW_ONCE(
            logf(Level::Warn, TARGET, "draw: dropped, a stage's table lists could not be put in one scratch chunk"));
        return std::nullopt;
    }
    const uint32_t view = found->second;
    if (!lone) {
        for (const auto& p : starts) made.emplace_back(p.slot, uint32_t(p.offset * 8));
    }
    return D3D12_GPU_DESCRIPTOR_HANDLE{host->gpu_handle(view)};
}

// ---- the entries found by their record ----

#ifdef VICIOUS_DIAGNOSTICS
namespace {
// Resolved, found by record, carried from the list before; the report's
// last time.
std::atomic<uint64_t> ENTRY_CACHE_STATS[3];
std::atomic<uint64_t> ENTRY_CACHE_BUILDS{0};
std::mutex ENTRY_CACHE_REPORT_LOCK;
std::optional<std::chrono::steady_clock::time_point> ENTRY_CACHE_REPORTED;
}  // namespace
#endif

void entry_cache_counted([[maybe_unused]] uint64_t resolved, [[maybe_unused]] uint64_t found,
                         [[maybe_unused]] uint64_t carried) {
    // (The line is the diagnostics report's alone.)
#ifdef VICIOUS_DIAGNOSTICS
    ENTRY_CACHE_STATS[0].fetch_add(resolved, std::memory_order_relaxed);
    ENTRY_CACHE_STATS[1].fetch_add(found, std::memory_order_relaxed);
    ENTRY_CACHE_STATS[2].fetch_add(carried, std::memory_order_relaxed);
    if (ENTRY_CACHE_BUILDS.fetch_add(1, std::memory_order_relaxed) % 4096 != 0) return;
    std::unique_lock g(ENTRY_CACHE_REPORT_LOCK, std::try_to_lock);
    if (!g.owns_lock()) return;
    const auto now = std::chrono::steady_clock::now();
    if (!ENTRY_CACHE_REPORTED) {
        ENTRY_CACHE_REPORTED = now;
        return;
    }
    if (now - *ENTRY_CACHE_REPORTED < std::chrono::seconds(5)) return;
    ENTRY_CACHE_REPORTED = now;
    const uint64_t r = ENTRY_CACHE_STATS[0].exchange(0, std::memory_order_relaxed);
    const uint64_t f = ENTRY_CACHE_STATS[1].exchange(0, std::memory_order_relaxed);
    const uint64_t c = ENTRY_CACHE_STATS[2].exchange(0, std::memory_order_relaxed);
    const uint64_t total = std::max<uint64_t>(r + f + c, 1);
    logf(Level::Info, TARGET,
         "entry cache, about 5 s: resolved {}, found by record {} ({:.1f}%), carried {}", r, f,
         double(f) * 100.0 / double(total), c);
#endif
}

size_t EntryCache::set_of(const std::array<uint64_t, 4>& record, uint8_t kind) {
    uint64_t h = record[0] ^ std::rotl(record[1], 13) ^ std::rotl(record[2], 29) ^ std::rotl(record[3], 47) ^
                 uint64_t(kind) * 0x9e3779b97f4a7c15ull;
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdull;
    h ^= h >> 33;
    return size_t(h) & (SETS - 1);
}

void EntryCache::forget() {
    // (The epoch has 24 bits of a slot's tag; 0 is a slot never filled.)
    if (++epoch == 1u << 24) {
        epoch = 1;
        if (slots) slots->fill(Slot{});
    }
    key = Key{};
}

void SlotViews::forget() {
    // (0 is a place never filled.)
    if (++epoch == 0) {
        epoch = 1;
        if (slots) slots->fill(Slot{});
    }
}

SlotViews::Slot& SlotViews::at(const std::array<uint64_t, 4>& record) {
    static_assert(PLACES == EntryCache::SETS);
    if (!slots) slots = std::make_unique<std::array<Slot, PLACES>>();
    return (*slots)[EntryCache::set_of(record, 0)];
}

void EntryCache::under(const Key& k) {
    if (epoch == 0 || !(key == k)) {
        forget();
        key = k;
    }
}

std::optional<std::pair<Entry, bool>> EntryCache::find(size_t set, const std::array<uint64_t, 4>& record, uint8_t kind,
                                                       const Counts& now, bool read) const {
    if (!slots) return std::nullopt;
    const Slot* s = &(*slots)[set * 2];
    const uint32_t named = epoch << 8 | kind;
    if ((s->tag & NAMED) != named || !same_record(s->record, record)) {
        ++s;
        if ((s->tag & NAMED) != named || !same_record(s->record, record)) return std::nullopt;
    }
    const Lasts lasts = Lasts(s->tag >> LASTS_AT & 3);
    bool ready = (s->tag & WAS_OWED) == 0;
    switch (lasts) {
        case Lasts::List: break;
        case Lasts::Counts: ready = ready && s->buffers == now.buffers && s->textures == now.textures; break;
        default: ready = ready && s->objects == now.objects; break;
    }
    if (!ready && read) return std::nullopt;
    return std::pair{Entry{s->word, !ready, lasts, Own(s->tag >> OWN_AT & 3)}, (s->tag & PLACE) != 0};
}

void EntryCache::keep(size_t set, const std::array<uint64_t, 4>& record, uint8_t kind, const Entry& entry, bool bytes,
                      const Counts& now) {
    if (!slots) slots = std::make_unique<std::array<Slot, SETS * 2>>();
    Slot* const two = &(*slots)[set * 2];
    const uint32_t named = epoch << 8 | kind;
    auto same = [&](const Slot& s) { return (s.tag & NAMED) == named && same_record(s.record, record); };
    size_t way;
    if (same(two[0])) way = 0;
    else if (same(two[1])) way = 1;
    else if (two[0].tag >> 8 != epoch) way = 0;
    else if (two[1].tag >> 8 != epoch) way = 1;
    else way = next_way ^= 1;
    two[way] = Slot{record, now.buffers, now.textures, now.objects, entry.word,
                    named | uint32_t(entry.lasts) << LASTS_AT | uint32_t(entry.own) << OWN_AT | (bytes ? PLACE : 0) |
                        (entry.owed ? WAS_OWED : 0)};
}

// Where the list does not stand it is built: every entry's slot taken, the
// memory of those the stage reads made readable, but for the entries carried
// from the list of the fill before (`Built`), whose owed work is then done as
// a standing list's (and theirs alone: the build did the work of the entries
// it found). Where it stands, a staged slot that may have moved has every
// entry taken again, and a count moved leaves owed the work of the entries
// whose work lasted until it (`Lasts`); then, if any entry is owed, the work
// owed by the entries the stage reads is done, and nothing else is read.
bool State::stand(const HostList& list, descriptor::HostHeap& host, size_t heap_key, bool staged_here,
                  Records records, Described described, const BoundTable* views, Counts now, Reads reads,
                  Built& built) {
    const uint64_t writes =
        described.kind == Described::Persistent ? descriptor::tablefill_writes(uint32_t(described.value)) : 0;
    const uint64_t id = list.id();
    const bool stands = built.made && built.part == part && built.list == id && built.live == live.serial() &&
                        built.heap == heap_key && built.writes == writes;
    if (!stands) {
        // Built from the list of the fill before at this root slot (`Built`),
        // where that list would stand now but for the new fill: it stood when
        // this fill was bound, in the same part of the title's list, host
        // list, live serial and view heap, with no staged slot moved since its
        // words were taken, and the layout is the same one and, read now,
        // names the same entries.
        const uint64_t layout = described.kind == Described::Persistent ? 0 : described.value;
        bool from_before = std::exchange(built.prior, false) && layout != 0 && built.layout == layout &&
                           built.part == part && built.list == id && built.live == live.serial() &&
                           built.heap == heap_key && built.counts.moved == now.moved;
        built.made = false;
        std::swap(built.entries, built.before);
        std::swap(built.bytes, built.before_bytes);
        built.entries.clear();
        built.bytes.clear();
        uint32_t count = 0;
        if (views) {
            built.entries.assign(views->entries.begin(), views->entries.end());
            count = views->count;
        } else {
            const auto counted = descriptor::tablefill_entries(described, built.entries);
            if (!counted) return false;
            count = *counted;
        }
        constexpr uint32_t SHAPE = descriptor::TABLE_INDEX | 3u << descriptor::TABLE_CLASS_SHIFT;
        from_before = from_before && count == built.count && built.entries.size() == built.before.size() &&
                      std::equal(built.entries.begin(), built.entries.end(), built.before.begin(),
                                 [](uint32_t e, uint32_t old) { return ((e ^ old) & SHAPE) == 0; });
        // The build below reads and
        // writes the list before's records by an entry's place and its words
        // and places by an entry's index, so a list before that is not sized
        // as a whole build sizes it (a record for every entry, a word and a
        // place for every slot, one of each for an empty table) is built
        // whole: built from it, a record past its end was read and written.
        if (from_before &&
            (built.records.size() != built.entries.size() ||
             built.words.size() != size_t(std::max<uint32_t>(count, 1)) || built.at.size() != built.words.size())) {
            from_before = false;
            const size_t entries = built.entries.size(), had = built.records.size(), words = built.words.size(),
                         at = built.at.size();
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                                   "descriptor tables: the list before is short of a record, a word or a place for "
                                   "some entry; built whole (said once) entries={} "
                                   "records={} words={} places={} count={}",
                                   entries, had, words, at, count));
        }
        if (!from_before) {
            built.words.assign(std::max<uint32_t>(count, 1), host.title_null());
            built.at.assign(built.words.size(), 0);
            built.records.assign(built.entries.size(), std::nullopt);
        }
        // What lasted until a count that moved is owed again by a carried
        // entry, as by a standing list's below.
        const bool emptied = built.counts.buffers != now.buffers || built.counts.textures != now.textures;
        const bool opened = built.counts.objects != now.objects;
        // Whether a word is another than the list before had there (the
        // draws recorded before read that list where it lies).
        bool changed = !from_before;
        uint64_t carried = 0;
        size_t next_bytes = 0;
        uint64_t resolved = 0, found_by_record = 0;
        entry_cache.under(EntryCache::Key{id, part, live.serial(), heap_key, now.moved, staged_here});
        built.found.clear();
        if (from_before) built.found.resize((built.words.size() + 63) / 64, 0);
        for (size_t i = 0; i < built.entries.size(); i++) {
            const uint32_t e = built.entries[i];
            const uint32_t k = e & descriptor::TABLE_INDEX;
            // The entry's record, 32 bytes.
            const uint64_t handle = records.at(k);
            std::optional<std::array<uint64_t, 4>> record;
            if (handle != 0) {
                std::array<uint64_t, 4> bytes32;
                std::memcpy(bytes32.data(), reinterpret_cast<const void*>(uintptr_t(handle)), 32);
                record = bytes32;
            }
            // The entry of the list before, if its word was found from this
            // very record; and whether its word names bytes by their place
            // (the slots of those are in the entries' order).
            std::optional<uint32_t> before;
            if (from_before && record && built.records[i] && same_record(*built.records[i], *record))
                before = built.before[i];
            const bool was_bytes =
                from_before && next_bytes < built.before_bytes.size() && built.before_bytes[next_bytes] == k;
            next_bytes += was_bytes ? 1 : 0;
            // Carried: a staged view's slot or the null slot, bytes' place,
            // the place of constants the card reads in place.
            auto carries = [&](uint32_t old) {
                switch (own_in(old)) {
                    case Own::None:
                        return true;
                    case Own::Place:
                        return was_bytes || (built.words[k] & shader::emit::CONSTANTS_IN_HEAP) != 0;
                    default:
                        return false;
                }
            };
            std::optional<std::pair<Own, uint32_t>> kept;
            if (before && carries(*before)) {
                const uint32_t old = *before;
#ifdef VICIOUS_DIAGNOSTICS
                if (drawstat::sampled())
                    carry_checked(list, host, heap_key, staged_here, handle, old, built.words[k], was_bytes);
#endif
                switch (lasts_in(old)) {
                    case Lasts::Counts:
                        built.entries[i] = emptied ? old | OWED : old;
                        break;
                    case Lasts::Opening:
                        built.entries[i] = opened ? old | OWED : old;
                        break;
                    default:
                        built.entries[i] = old;
                        break;
                }
                if (was_bytes) built.bytes.push_back(k);
                carried += 1;
                continue;
            }
            // A single slot of the list's own with a view of the record:
            // taken again for the same record, as at a walk again. (A
            // constant view's bytes are taken anew.)
            if (before && own_in(*before) != Own::Place) kept = std::pair{own_in(*before), built.words[k]};
            // Found by its record in another slot or fill of this list
            // (`EntryCache`): its word, with its work done or owed as
            // for a carried entry.
            const uint8_t cls = uint8_t((e >> descriptor::TABLE_CLASS_SHIFT) & 3);
            const size_t set = record ? EntryCache::set_of(*record, cls) : 0;
            if (!kept && record) {
                if (auto hit = entry_cache.find(set, *record, cls, now, reads.has(k))) {
                    const auto& [found_entry, was_place] = *hit;
                    found_by_record += 1;
                    if (was_place) built.bytes.push_back(k);
                    if (from_before && !found_entry.owed) built.found[k / 64] |= 1ull << (k % 64);
                    changed |= found_entry.word != built.words[k];
                    built.words[k] = found_entry.word;
                    built.at[k] = uint16_t(i + 1);
                    built.records[i] = record;
                    built.entries[i] = walked(e, found_entry);
                    continue;
                }
            }
            if (from_before) built.found[k / 64] |= 1ull << (k % 64);
            std::optional<uint32_t> place_word;
            // (Stone turned once, both sides looked at.)
            std::optional<Staged> turned;
            if (handle != 0) {
                turned = staged_record(handle);
                place_word = bytes_word(list, host, turned);
            }
            Entry entry;
            bool is_place = false;
            if (place_word) {
                built.bytes.push_back(k);
                is_place = true;
                entry = Entry{*place_word, false, Lasts::List, Own::Place};
            } else {
                auto got =
                    list_entry(list, host, heap_key, staged_here, handle, entry_kind(e), reads.has(k), kept, &turned);
                if (!got) return false;
                entry = *got;
            }
            resolved += 1;
            // Kept only what a list carries by record (`carries`): a staged
            // view's slot or the null slot, bytes' place, constants read in
            // place.
            if (record && (entry.own == Own::None ||
                           (entry.own == Own::Place &&
                            (is_place || (entry.word & shader::emit::CONSTANTS_IN_HEAP) != 0))))
                entry_cache.keep(set, *record, cls, entry, is_place, now);
            changed |= entry.word != built.words[k];
            built.words[k] = entry.word;
            built.at[k] = uint16_t(i + 1);
            built.records[i] = record;
            built.entries[i] = walked(e, entry);
        }
        entry_cache_counted(resolved, found_by_record, carried);
        built.owe();
        if (changed) {
            auto at = put(list, heap_key, host, built.words);
            if (!at) return false;
            built.chunk = at->first;
            built.offset = at->second;
        }
        built.part = part;
        built.list = id;
        built.live = live.serial();
        built.heap = heap_key;
        built.writes = writes;
        built.counts = now;
        built.count = count;
        built.layout = layout;
        built.made = true;
        tablefill_add(described.kind == Described::Persistent ? FillCount::BuiltPersistent : FillCount::BuiltTransient,
                      1);
        tablefill_add(FillCount::Entries, built.entries.size());
        tablefill_add(FillCount::Bytes, built.bytes.size());
        if (!from_before) return true;
        tablefill_add(FillCount::Carries, 1);
        tablefill_add(FillCount::Carried, carried);
        tablefill_add(FillCount::CarriesInPlace, changed ? 0 : 1);
        // (The work owed by the carried entries this stage reads: below, as
        // a standing list's; not that of the entries found anew, whose work
        // this build did.)
    }
    if (built.counts.moved != now.moved) {
        // Taken again by the function that built it: a word that changed (a
        // staged view's slot moved) is written with the rest anew, as the
        // draws recorded before read the list where it lies.
        tablefill_add(FillCount::Retaken, 1);
        bool changed = false;
        for (uint32_t& e : built.entries) {
            const uint32_t k = e & descriptor::TABLE_INDEX;
            // (Bytes named by their place lie there for the run.)
            if (std::find(built.bytes.begin(), built.bytes.end(), k) != built.bytes.end()) continue;
            uint32_t& word = built.words[k];
            std::optional<std::pair<Own, uint32_t>> kept;
            if (own_in(e) != Own::None) kept = std::pair{own_in(e), word};
            auto entry =
                list_entry(list, host, heap_key, staged_here, records.at(k), entry_kind(e), reads.has(k), kept);
            if (!entry) {
                built.made = false;
                return false;
            }
            changed |= entry->word != word;
            word = entry->word;
            e = walked(e, *entry);
        }
        built.owe();
        if (changed) {
            auto at = put(list, heap_key, host, built.words);
            if (!at) {
                built.made = false;
                return false;
            }
            built.chunk = at->first;
            built.offset = at->second;
        }
        built.counts = now;
        return true;
    }
    if (built.counts != now) {
        // What lasted until a count that moved is owed again: bits emptied, a
        // write lock on a buffer object opened.
        const bool emptied = built.counts.buffers != now.buffers || built.counts.textures != now.textures;
        const bool opened = built.counts.objects != now.objects;
        if (emptied) tablefill_add(FillCount::Emptied, 1);
        if (opened) tablefill_add(FillCount::Opened, 1);
        for (uint32_t& e : built.entries) {
            switch (lasts_in(e)) {
                case Lasts::Counts:
                    if (emptied) e |= OWED;
                    break;
                case Lasts::Opening:
                    if (opened) e |= OWED;
                    break;
                default:
                    break;
            }
        }
        built.owe();
        built.counts = now;
    }
    // Nothing owed by any entry: nothing to read.
    if (built.owed == 0) {
        built.found.clear();
        if (stands) {
            tablefill_add(FillCount::Found, 1);
            tablefill_add(FillCount::Skipped, 1);
        }
        return true;
    }
    // The work owed by the entries this stage reads: those it names, then
    // those the bind selects beside them.
    uint64_t worked = 0;
    auto work = [&](uint32_t k) {
        const size_t i = size_t(built.at[k]) - 1;
        const uint32_t e = built.entries[i];
        worked += 1;
        if (auto lasts = read_entry(list, built.words[k], records.at(k), entry_kind(e))) {
            built.entries[i] = (e & ~(OWED | 3u << LASTS_SHIFT)) | uint32_t(*lasts) << LASTS_SHIFT;
            built.owed -= 1;
            built.owing[k / 64] &= ~(1ull << (k % 64));
        }
    };
    const size_t words_of_bits = std::min(built.owing.size(), reads.bits.size());
    for (size_t at = 0; at < words_of_bits; at++) {
        uint64_t both = built.owing[at] & reads.bits[at] & ~(at < built.found.size() ? built.found[at] : 0);
        while (both != 0) {
            work(uint32_t(at) * 64 + uint32_t(std::countr_zero(both)));
            both &= both - 1;
        }
    }
    for (uint32_t k : reads.picks) {
        const bool found_now = k / 64 < built.found.size() && (built.found[k / 64] & 1ull << (k % 64)) != 0;
        if (!reads.names(k) && built.owes(k) && !found_now) work(k);
    }
    built.found.clear();
    if (!stands) {
        // (A list just built: not a bind of a standing list.)
    } else if (worked == 0) {
        tablefill_add(FillCount::Found, 1);
    } else {
        tablefill_add(FillCount::Worked, 1);
        tablefill_add(FillCount::WorkedEntries, worked);
    }
    return true;
}

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics builds: the word a build finds for the record at `handle`,
// against `word`, which the list carries for it from the list before as entry
// `old`. Found as a build finds it for a stage that does not read the entry
// (a view not staged yet is made, nothing is made readable). The first
// differences are said.
void State::carry_checked(const HostList& list, descriptor::HostHeap& host, size_t heap_key, bool staged_here,
                          uint64_t handle, uint32_t old, uint32_t word, bool was_bytes) {
    std::optional<uint32_t> found;
    if (was_bytes) {
        found = bytes_word(list, host, staged_record(handle));
    } else {
        auto e = list_entry(list, host, heap_key, staged_here, handle, entry_kind(old), false, std::nullopt);
        if (e && e->own == own_in(old)) found = e->word;
    }
    tablefill_add(FillCount::CarryCompared, 1);
    if (found == word) return;
    // A slot of a set of views of per-frame memory that ended (a new frame
    // began, or the set was full): a build makes the view again in the
    // thread's new set, and the list's word shows the same view until the
    // list ends (`stage_moved`), as a standing list's does.
    auto record = staged_record(handle);
    if (!was_bytes && own_in(old) == Own::None && descriptor::stage_of_ended_set(word)) {
        tablefill_add(FillCount::CarrySetEnded, 1);
        return;
    }
    tablefill_add(FillCount::CarryDifferent, 1);
    static std::atomic<uint32_t> said{0};
    if (said.fetch_add(1, std::memory_order_relaxed) < 8) {
        const std::string found_text =
            found ? std::format("Some({})", pipeline::debug_str(std::format("{:#x}", *found))) : "None";
        std::string record_text = "None";
        std::string quick_text = "None";
        if (record) {
            const auto& c = record->record.carried;
            record_text = std::format(
                "Some({})", pipeline::debug_str(std::format("i {:#x} generation {:#x} carried [{:x}, {:x}, {:x}, {:x}, {:x}]",
                                                            record->record.i, record->record.generation, c[0], c[1],
                                                            c[2], c[3], c[4])));
            if (const auto& q = record->quick)
                quick_text =
                    std::format("Some({})", pipeline::debug_str(std::format("{:#x} carried {}", q->index, q->carried)));
        }
        logf(Level::Warn, TARGET,
             "table lists: a list carries for a record another word than a build finds (the first 8 are said) "
             "handle={:#x} word={:#x} found={} was_bytes={} own={} record={} quick={}",
             handle, word, found_text, was_bytes, uint32_t(own_in(old)), record_text, quick_text);
    }
}
#endif

// The memory of a list's entry made readable for a stage that reads it, at a
// bind after the one that took its slot: `word` is the list's word for the
// record at `handle`, an entry its layout names as `kind`, and stands
// (`Built`). Whether nothing is owed at its next read, and for how long: the
// list's bits say its staged slot is ready (`Seen`), or `readable` gave a
// steady answer. The view is the one the record names, found with nothing
// taken or made: a staged view at the slot the record gives with one load
// (`quick`), else the record's own view.
std::optional<Lasts> State::read_entry(const HostList& list, uint32_t word, uint64_t handle, uint32_t kind) {
    if (handle == 0) return Lasts::List;
    if (auto r = staged_record(handle)) {
        const auto& q = r->quick;
        if (q && q->index == word) {
            if (const auto n = descriptor::stage_numbered(word)) {
                if (seen.named.test(*n)) {
                    if (auto lasts = seen.ready(list, *n, kind, q->texture)) {
#ifdef VICIOUS_DIAGNOSTICS
                        if (drawstat::sampled()) repeat_checked(list, r->record, !q->texture);
#endif
                        count_view(Sight::Repeat);
                        return lasts;
                    }
                }
                if (auto taken = descriptor::stage_find(r->record, live.serial()); taken && taken->index() == word) {
                    auto steady = readable(list, kind, taken->view(), &*taken);
                    if (steady && seen.named.test(*n)) {
                        seen.made_ready(list, *n, *steady);
                        return steady->lasts();
                    }
                    return std::nullopt;
                }
            }
        }
    }
    auto view = descriptor::descriptor_view(handle);
    if (!view || view->kind == ViewKind::Constant) return Lasts::List;
    auto steady = readable(list, kind, *view, nullptr);
    if (!steady) return std::nullopt;
    return steady->lasts();
}

std::unique_ptr<Built>& State::built_mut(bool is_compute, At at) {
    if (at.kind == At::Slot) return table_slots[is_compute ? 1 : 0][at.value].built;
    auto found = persistent.find(at.value);
    if (found == persistent.end()) {
        std::unique_ptr<Built> b;
        if (!built_pool.empty()) {
            b = std::move(built_pool.back());
            built_pool.pop_back();
        }
        if (!b) b = std::make_unique<Built>();
        found = persistent.emplace(at.value, std::move(b)).first;
    }
    return found->second;
}

const Built& State::built_ref(bool is_compute, At at) const {
    if (at.kind == At::Slot) return *table_slots[is_compute ? 1 : 0][at.value].built;
    return *persistent.at(at.value);
}

// The chunk's raw view, what a stage reads its lists through
// (`t<SLOT_TABLES>`), is made at a single slot of the list's own when a list
// first lies in the chunk. None without scratch memory or a free slot.
std::optional<std::tuple<size_t, uint64_t, uint32_t*>> State::place(const HostList& list, size_t heap_key,
                                                                    descriptor::HostHeap& host, size_t n) {
    // A block for many lists (15,000 are put down a frame, most of a few
    // words): the scratch memory, whose lock and 256 byte steps each took,
    // is asked once for all of them.
    constexpr size_t BLOCK = 1024;
    if (word_room.left < n || word_room.heap_key != heap_key) {
        // (The chunk's buffer is lent for this call, not counted: the list
        // holds the chunk until its reset, `HostList::scratch_view`.)
        const size_t block = std::max(n, BLOCK);
        auto got = list_scratch_view(list, uint64_t(block) * 4);
        if (!got) {
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "draw: dropped, no scratch memory for a stage's table lists"));
            return std::nullopt;
        }
        const size_t chunk = reinterpret_cast<size_t>(got->buffer);
        if (!list_views.contains(std::pair{heap_key, chunk})) {
            const auto view = single(heap_key, host);
            if (!view) return std::nullopt;
            const uint64_t width = got->buffer->GetDesc().Width;
            host.raw_at(*view, got->buffer, 0, width);
            list_views.emplace(std::pair{heap_key, chunk}, *view);
        }
        word_room = {heap_key, chunk, got->offset, reinterpret_cast<uint32_t*>(got->data), block};
    }
    const std::tuple room{word_room.chunk, word_room.offset, word_room.to};
    word_room.offset += uint64_t(n) * 4;
    word_room.to += n;
    word_room.left -= n;
    return room;
}

#ifdef VICIOUS_DIAGNOSTICS
static uint64_t hash_of(const void* bytes, size_t n, uint64_t hash) {
    const auto* p = static_cast<const uint8_t*>(bytes);
    for (size_t i = 0; i < n; i++) hash = (hash ^ p[i]) * 0x100000001b3ull;
    return hash;
}
void State::count_seen(size_t what, uint64_t hash) {
    descriptor::drawstat::add(what, 1);
    descriptor::drawstat::add(what + 1, seen_kept.insert(hash * 31 + what).second ? 0 : 1);
}
#endif
std::optional<std::pair<size_t, uint64_t>> State::put(const HostList& list, size_t heap_key,
                                                      descriptor::HostHeap& host, std::span<const uint32_t> words) {
#ifdef VICIOUS_DIAGNOSTICS
    count_seen(descriptor::drawstat::LISTS_PUT, hash_of(words.data(), words.size_bytes(), heap_key));
#endif
    auto room = place(list, heap_key, host, words.size());
    if (!room) return std::nullopt;
    const auto [chunk, offset, to] = *room;
    // Room for these words of the list's scratch memory, which nothing else
    // writes.
    std::memcpy(to, words.data(), words.size() * 4);
    return std::pair{chunk, offset};
}

// The word a table's list holds for the record at `handle` (0: none, past the
// heap's end or the table's), an entry its layout names as `kind`: the host view slot of its staged view; a single
// slot of the list's own for a view not staged here; the null slot for no
// view. For a constant view, where its constants lie: their offset in the
// heap view, or a single slot of the list's own made a raw view of them
// (`table_constants`). `read`: the binding stage reads the entry, and the
// view's memory is made readable for `kind`. The entry says whether that work
// is owed at its next read by a stage: unless the list's bits say its staged
// slot is ready (`Seen`), or `readable` gave a steady answer for a view at a
// slot of the list's own; and how long the work done stands (`Lasts`). A
// constant view's place owes nothing while the list stands: its bytes were
// asked for when it was made. None if a single slot is needed and none is
// free.
//
// `kept`: at a walk again of a list, the entry's word as built when it is
// the list's own (`Own`): taken again where the record still asks for that
// kind of word, with its view's memory made readable again and nothing made.
//
// A staged slot the list named already whose view the list made readable
// with nothing left to do (`Seen`) is named with no more work: its record's
// slot is found with one load (`quick`). Otherwise the view is taken (found,
// or made now; nothing is held for it, `State::live`) and made readable.
std::optional<Entry> State::list_entry(const HostList& list, descriptor::HostHeap& host, size_t heap_key,
                                       bool staged_here, uint64_t handle, uint32_t kind, bool read,
                                       std::optional<std::pair<Own, uint32_t>> kept,
                                       const std::optional<Staged>* seen_as) {
#ifdef VICIOUS_DIAGNOSTICS
    auto count = [](size_t what) { drawstat::add(what, 1); };
    constexpr size_t staged_kind = drawstat::LIST_STAGED, constant_kind = drawstat::LIST_CONSTANT,
                     single_kind = drawstat::LIST_SINGLE, null_kind = drawstat::LIST_NULL,
                     elsewhere_kind = drawstat::LIST_ELSEWHERE, constant_made_kind = drawstat::CONSTANTS_MADE;
#else
    auto count = [](size_t) {};
    constexpr size_t staged_kind = 0, constant_kind = 0, single_kind = 0, null_kind = 0, elsewhere_kind = 0,
                     constant_made_kind = 0;
#endif
    // The word kept for the entry, if it was of this kind.
    auto kept_as = [&](Own own) -> std::optional<uint32_t> {
        if (kept && kept->first == own) return kept->second;
        return std::nullopt;
    };
    // Diagnostics: an entry the layout names as constants whose record is
    // another view's (the stage reads that view's slot as a raw view of
    // constants).
    auto as_constants = [&] {
#ifdef VICIOUS_DIAGNOSTICS
        drawstat::add(drawstat::CONSTANTS_OTHER_RECORD, kind == used_kind::CBV ? 1 : 0);
#endif
    };
    if (handle == 0) {
        count(null_kind);
        return Entry{host.title_null(), false, Lasts::List, Own::None};
    }
    std::optional<Staged> own;
    if (!seen_as) own = staged_record(handle);
    const std::optional<Staged>& record = seen_as ? *seen_as : own;
    // Named by the list already, with nothing left to make readable (or
    // nothing to make readable now: the stage does not read it).
    if (staged_here && record) {
        if (const auto& q = record->quick) {
            if (const auto n = descriptor::stage_numbered(q->index); n && seen.named.test(*n)) {
                const auto ready = seen.ready(list, *n, kind, q->texture);
                if (ready || !read) {
#ifdef VICIOUS_DIAGNOSTICS
                    if (drawstat::sampled()) repeat_checked(list, record->record, read && !q->texture);
#endif
                    count_view(q->carried ? Sight::Carried : Sight::Table);
                    count_view(Sight::Repeat);
                    count(staged_kind);
                    as_constants();
                    return Entry{q->index, !ready, ready.value_or(Lasts::Counts), Own::None};
                }
            }
        }
    }
    // What follows a view's slot: its memory made readable if the stage reads
    // the entry.
    auto after = [&](const View& view, const descriptor::Taken* staged) -> std::optional<Steady> {
        if (read) return readable(list, kind, view, staged);
        return std::nullopt;
    };
    // A buffer view the stage reads left null: counted by why for the
    // stage's program (nullviews).
#ifdef VICIOUS_DIAGNOSTICS
    resource::nullviews_clear();
#endif
    auto null_read = [&]([[maybe_unused]] const View& view) {
#ifdef VICIOUS_DIAGNOSTICS
        if (read)
            resource::nullviews_note(resource::nullviews_buffer_why(resource::nullviews_last()), 0, 0,
                                     descriptor::view_words_of(view));
#endif
    };
    std::optional<View> view;
    if (record && staged_here) {
        descriptor::Got got = descriptor::stage_take(record->record, live.serial());
        switch (got.kind) {
            case descriptor::Got::Staged: {
                const descriptor::Taken& taken = got.taken;
                // What its making noted (a structured view read raw).
#ifdef VICIOUS_DIAGNOSTICS
                const uint8_t why = taken.why();
                if (read)
                    resource::nullviews_note(resource::nullviews_buffer_why(why), 0, 0,
                                             descriptor::view_words_of(taken.view()));
#else
                constexpr uint8_t why = 0;
#endif
                const uint32_t at_index = taken.index();
                const auto n = descriptor::stage_numbered(at_index);
                if (taken.made) {
                    count_view(Sight::Made);
                } else {
                    switch (taken.found) {
                        case descriptor::Found::Table:
                            count_view(Sight::Table);
                            break;
                        case descriptor::Found::Carried:
                            count_view(Sight::Carried);
                            break;
                        case descriptor::Found::Fallback:
                            count_view(Sight::Fallback);
                            break;
                    }
                }
                if (n && seen.named.test(*n)) {
                    count_view(Sight::Repeat);
                } else {
                    count_view(Sight::First);
                    if (n) seen.named.set(*n);
                }
                const bool texture = descriptor::host_is_texture_view(taken.view());
                // (A view whose making noted something is made readable at
                // every use: the note is counted so.)
                if (!(n && seen.ready(list, *n, kind, texture))) {
                    const auto steady = after(taken.view(), &taken);
                    if (steady && n && why == 0) seen.made_ready(list, *n, *steady);
                }
                // Owed at its next read unless the list's bits say the slot
                // is ready for the kind.
                std::optional<Lasts> ready;
                if (n) ready = seen.ready(list, *n, kind, texture);
                count(staged_kind);
                as_constants();
                return Entry{at_index, !ready, ready.value_or(Lasts::Counts), Own::None};
            }
            case descriptor::Got::Direct:
            case descriptor::Got::Other:
                view = got.view;
                break;
            case descriptor::Got::Refused: {
                null_read(got.view);
                uint32_t at_index = 0;
                if (const auto k = kept_as(Own::Refused)) {
                    at_index = *k;
                } else {
                    const auto s = single(heap_key, host);
                    if (!s) return std::nullopt;
                    host.make_null_for(*s, got.view);
                    at_index = *s;
                }
                const auto steady = after(got.view, nullptr);
                count(single_kind);
                as_constants();
                return Entry{at_index, !steady, lasts_of(steady), Own::Refused};
            }
            case descriptor::Got::Gone:
                break;
        }
    } else {
        view = descriptor::descriptor_view(handle);
        if (record && view && view->kind != ViewKind::Constant) count(elsewhere_kind);
    }
    auto constants = [](uint32_t word) { return std::optional<Entry>(Entry{word, false, Lasts::List, Own::Place}); };
    // A constant view's place, kept: its bytes were asked for when it was
    // made.
    if (view && view->kind == ViewKind::Constant) {
        if (const auto word = kept_as(Own::Place)) {
            count(constant_kind);
            return constants(*word);
        }
    }
    if (!view) {
        VICIOUS_DRAW_ONCE(
            logf(Level::Warn, TARGET, "table entry: one its layout names holds no view, it is given the null slot"));
        count(null_kind);
        return Entry{host.title_null(), false, Lasts::List, Own::None};
    }
    if (view->kind == ViewKind::Constant) {
        const uint64_t address = view->a;
        const uint32_t size = view->constant_size();
        // The null constant view (no address, or no bytes): the console's
        // view of no bytes reads zeros, so does the raw view the shader reads
        // it through. (A raw view of its scratch would hold no fewer than four
        // bytes, which no fill writes.)
        if (address == 0 || size == 0) {
            const auto at_index = null_constants(heap_key, host);
            if (!at_index) return std::nullopt;
            count(constant_kind);
#ifdef VICIOUS_DIAGNOSTICS
            drawstat::add(drawstat::CONSTANTS_NULL, 1);
#endif
            return constants(*at_index);
        }
        // A constant view: where its constants lie, for the shader's raw
        // loads (the translator's SLOT_TABLES).
        auto at = table_constants(list, host, memo, filled_blocks, address, size);
        if (!at) {
            count(null_kind);
            return Entry{host.title_null(), false, Lasts::List, Own::None};
        }
        if (at->kind == Constants::InHeap) {
            count(constant_kind);
            // Diagnostics: the bytes kept for the compare once the list has
            // run (constcheck); and an entry the layout names as another kind
            // of view, which reads the null slot for this dword.
#ifdef VICIOUS_DIAGNOSTICS
            list_heap_constants(list, address, size, pipeline);
            drawstat::add(drawstat::CONSTANTS_OTHER_KIND, kind != used_kind::CBV ? 1 : 0);
#endif
            return constants(shader::emit::CONSTANTS_IN_HEAP | at->units);
        }
        // The slot this list made of the same bytes, if it did.
        const std::array<uint64_t, 4> bytes{reinterpret_cast<uintptr_t>(at->buffer.get()), at->offset, size, UINT64_MAX};
        SlotViews::Slot& made = slot_views.at(bytes);
        const bool again = slot_views.holds(made, bytes, heap_key);
#ifdef VICIOUS_DIAGNOSTICS
        drawstat::add(drawstat::OWN_CONSTANTS, 1);
        drawstat::add(drawstat::OWN_CONSTANTS_AGAIN, again ? 1 : 0);
#endif
        if (again) {
            count(constant_kind);
            return constants(made.index);
        }
        const auto at_index = single(heap_key, host);
        if (!at_index) return std::nullopt;
        // (With the room a constant buffer view of them had: each source
        // holds them on 256 bytes.)
        host.raw_at(*at_index, at->buffer.get(), at->offset, round_256(size));
        made = SlotViews::Slot{bytes, heap_key, slot_views.epoch, *at_index};
        constant_slots.insert_or_assign(
            *at_index, ConstantSlot{at->buffer->GetGPUVirtualAddress() + at->offset, round_256(size), at->scratch});
        count(constant_kind);
        count(constant_made_kind);
        return constants(*at_index);
    }
    uint32_t at_index = 0;
    if (const auto k = kept_as(Own::View)) {
        at_index = *k;
    } else {
        const auto s = single(heap_key, host);
        if (!s) return std::nullopt;
        if (auto resource = host.make_held(*s, *view)) held.push_back(std::move(resource));
        at_index = *s;
    }
    null_read(*view);
    const auto steady = after(*view, nullptr);
    count(single_kind);
    as_constants();
    return Entry{at_index, !steady, lasts_of(steady), Own::View};
}

// For a stage whose program takes as a slot alone an entry named by its
// bytes' place (`bytes_word`, `slot_views`): the view's memory made readable
// as `kind`, the layout's class of the entry. The null slot where the record
// names no view; None if no single slot is free.
std::optional<uint32_t> State::view_entry(const HostList& list, descriptor::HostHeap& host, size_t heap_key,
                                          uint64_t handle, uint32_t kind) {
    std::array<uint64_t, 4> record;
    std::memcpy(record.data(), reinterpret_cast<const void*>(uintptr_t(handle)), sizeof record);
    const auto view = descriptor::descriptor_view(handle);
    if (!view) return host.title_null();
    SlotViews::Slot& kept = slot_views.at(record);
    const bool again = slot_views.holds(kept, record, heap_key);
#ifdef VICIOUS_DIAGNOSTICS
    drawstat::add(drawstat::OWN_VIEWS, 1);
    drawstat::add(drawstat::OWN_VIEWS_AGAIN, again ? 1 : 0);
    if (!again) {
        static core::Tally anew;
        thread_local std::pair<uint64_t, std::set<std::array<uint64_t, 5>>> met;
        const uint64_t frame = std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(std::memory_order_relaxed);
        if (met.first != frame) met = {frame, {}};
        const bool first = met.second.insert({record[0], record[1], record[2], record[3], heap_key}).second;
        anew.done(TARGET, "a view made for one list, of them made by this thread this frame already",
                  core::Tally::Clock::now(), first ? 0 : 1);
    }
#endif
    if (!again) {
        const auto at_index = single(heap_key, host);
        if (!at_index) return std::nullopt;
        if (auto resource = host.make_held(*at_index, *view)) held.push_back(std::move(resource));
        kept = SlotViews::Slot{record, heap_key, slot_views.epoch, *at_index};
        tablefill_add(FillCount::ByteViews, 1);
    }
    readable(list, kind, *view, nullptr);
    return kept.index;
}

// At a place the shader moves halves through, shown as `twin`, its unsigned
// twin (resource::halves): a single slot of the stage's own list; the view's
// memory made readable as `kind`, the layout's class of the entry. None if
// no single slot is free.
std::optional<uint32_t> State::twin_entry(const HostList& list, descriptor::HostHeap& host, size_t heap_key,
                                          const View& view, const View& twin, uint32_t kind) {
    const auto at_index = single(heap_key, host);
    if (!at_index) return std::nullopt;
    if (auto resource = host.make_held(*at_index, twin)) held.push_back(std::move(resource));
    readable(list, kind, view, nullptr);
    resource::halves_add(resource::HalvesN::Twins, 1);
    return at_index;
}

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics builds, at an entry of record `r` named with no more work as a
// staged slot: (`refreshed`: a buffer view made readable) the list has its
// refresh, or holds its copy whose card buffer is the layer's; of a buffer
// object's copy, if no write lock on an object opened since the bind's count
// (`Seen`) and one on this object is open, the list noted its use under the
// open lock (the lock was open at the ask the slot's bit stands on).
void State::repeat_checked(const HostList& list, const descriptor::Record& r, bool refreshed) const {
    drawstat::add(drawstat::REPEAT_COMPARED, 1);
    const auto taken = descriptor::stage_find(r, live.serial());
    if (!taken) return;
    const descriptor::Resolved* resolved = taken->resolved();
    if (!resolved || !resolved->copy || !refreshed) return;
    mirror::Shadow* shadow = resolved->copy.get();
    const uint64_t address = resolved->address;
    if (!shadow_refresh_asked(list, shadow, address, resolved->len))
        repeat_differs("a staged buffer view's refresh or its copy's hold", address, list_refresh_key(list).second);
    const mirror::ObjectRef& object = shadow->uploaded;
    if (object && object.in_class() && seen.opened == resource::bufobj_opened() && object.lock_open() &&
        !list_noted_open_use(list, object.get()))
        repeat_differs("a buffer object's use under an open write lock", address, seen.opened);
}
#endif

// What a table's null constant view is read through. Made at the list's first
// such entry, held with its other dynamic slots; kept in `list_views` under
// no chunk.
std::optional<uint32_t> State::null_constants(size_t heap_key, descriptor::HostHeap& host) {
    if (auto found = list_views.find(std::pair{heap_key, size_t(0)}); found != list_views.end()) return found->second;
    const auto at_index = single(heap_key, host);
    if (!at_index) return std::nullopt;
    host.null_raw_at(*at_index);
    list_views.emplace(std::pair{heap_key, size_t(0)}, *at_index);
    return at_index;
}

// Taken `SINGLES_AT_ONCE` at a time and held with the list's other dynamic
// slots until its submission has run.
std::optional<uint32_t> State::single(size_t heap_key, descriptor::HostHeap& host) {
    if (singles.first != heap_key) singles = {heap_key, {}};
    if (!singles.second.empty()) {
        const uint32_t at_index = singles.second.back();
        singles.second.pop_back();
        return at_index;
    }
    uint32_t first = 0;
    uint32_t n = 0;
    if (const auto taken = host.take_dynamic(SINGLES_AT_ONCE)) {
        first = *taken;
        n = SINGLES_AT_ONCE;
    } else {
        const auto one = host.take_dynamic(1);
        if (!one) return std::nullopt;
        first = *one;
        n = 1;
    }
    dynamic.emplace_back(heap_key, first, n);
#ifdef VICIOUS_DIAGNOSTICS
    drawstat::add(drawstat::LIST_SINGLES, n);
#endif
    for (uint32_t i = first + n - 1; i > first; i--) singles.second.push_back(i);
    return first;
}

#ifdef VICIOUS_DIAGNOSTICS
void State::trace(const char* kind, uint32_t count, uint32_t first) const {
    static std::atomic<uint64_t> traced{0};
    if (!enabled(Level::Debug, TARGET)) return;
    const bool listed = vicious_gpu_capture_listed(vicious_gpu_queue_frames.load(std::memory_order_relaxed) + 1) != 0;
    const bool logged = listed || traced.fetch_add(1, std::memory_order_relaxed) < 64;
    std::vector<std::string> target_texts;
    for (size_t t : targets) {
        if (ID3D12Resource* made = host_made_of(t)) {
            const D3D12_RESOURCE_DESC d = made->GetDesc();
            target_texts.push_back(std::format("{}x{} f{}", d.Width, d.Height, int32_t(d.Format)));
        }
    }
    const uint64_t vb = vertex[0].address;
    const uint32_t vb_size = vertex[0].size;
    const uint32_t vb_stride = vertex[0].stride;
    std::string line =
        std::format("{} {} from {} topology {} pipeline {:#x} targets {} vb {:#x}+{} stride {} reads {}", kind, count,
                    first, topology, pipeline, debug_strings(target_texts), vb, vb_size, vb_stride,
                    debug_strings(reads(false)));
    if (logged) logf(Level::Debug, TARGET, "draw {}", line);
    trace_frame(std::move(line));
}

std::vector<std::string> State::reads(bool is_compute) const {
    const HostPipeline* p = vicious::gpu::pipeline::pipeline_host_pipeline(reinterpret_cast<const void*>(pipeline));
    if (!p) return {"no host pipeline"};
    std::vector<std::string> out;
    const auto& roots = roots_ref(is_compute);
    for (const auto& stage : p->stages) {
        const auto& t = stage.translated();
        for (const auto& u : t.used) {
            std::string what;
            if (u.root == vicious::gpu::pipeline::ROOT_TABLE && u.slot < roots.size() &&
                roots[u.slot].kind == Root::Kind::Table) {
                const auto view = table_view(is_compute, u.slot, u.table_offset_dwords);
                what = describe(view ? &*view : nullptr);
            } else {
                what = root_name(u.root);
            }
            out.push_back(std::format("{} {} s{}+{}: {}", stage.shader->hash, kind_name(u.kind), u.slot,
                                      u.table_offset_dwords, what));
        }
    }
    return out;
}
#endif

// ---- free functions of the lists

std::vector<std::tuple<uint32_t, View, View>> half_twins(uint64_t live, Records records,
                                                         std::span<const uint32_t> halves) {
    std::vector<std::tuple<uint32_t, View, View>> twins;
    for (uint32_t dword : halves) {
        const uint32_t k = dword / 8;
        // (An entry with no record: the list names the null slot.)
        std::optional<View> view;
        if (const uint64_t handle = records.at(k)) {
            std::optional<descriptor::Taken> taken;
            if (auto r = staged_record(handle)) taken = descriptor::stage_find(r->record, live);
            if (taken)
                view = taken->view();
            else
                view = descriptor::descriptor_view(handle);
        }
        auto twin = halves_twin(view);
        if (twin && view &&
            std::none_of(twins.begin(), twins.end(), [&](const auto& w) { return std::get<0>(w) == k; }))
            twins.emplace_back(k, *view, *twin);
    }
    return twins;
}

uint32_t entry_kind(uint32_t entry) {
    switch (entry >> descriptor::TABLE_CLASS_SHIFT & 3) {
        case descriptor::TABLE_SRV:
            return used_kind::SRV;
        case descriptor::TABLE_UAV:
            return used_kind::UAV;
        default:
            return used_kind::CBV;
    }
}

std::optional<uint32_t> bytes_word(const HostList& list, descriptor::HostHeap& host, const std::optional<Staged>& r) {
    if (!r || !r->bytes) return std::nullopt;
    const auto [at, len] = *r->bytes;
    const auto units = host.heap_view(at, len);
    if (!units) return std::nullopt;
    mirror::Shadow* copy = mirror::heapfeed_copy_holding(at, len);
    if (!copy) return std::nullopt;
    shadow_refresh(list, copy, at, len, ask_sized(Who::TableSrv, len));
    return shader::emit::BYTES_IN_HEAP | *units;
}

uint32_t walked(uint32_t entry, const Entry& found) {
    return (entry & ~(3u << OWN_SHIFT | OWED | 3u << LASTS_SHIFT)) | uint32_t(found.own) << OWN_SHIFT |
           (found.owed ? OWED : 0) | uint32_t(found.lasts) << LASTS_SHIFT;
}

Lasts lasts_of(std::optional<Steady> steady) { return steady ? steady->lasts() : Lasts::Counts; }

uint32_t depth_state(ID3D12Resource* texture, const D3D12_DEPTH_STENCIL_VIEW_DESC* desc) {
    // D16_UNORM and D32_FLOAT: depth formats without a stencil plane.
    constexpr int32_t ONE_PLANE[2] = {55, 40};
    if (!desc) return DEPTH_WRITE;
    // A view without a format has its texture's own.
    const int32_t format = desc->Format == 0 ? int32_t(texture->GetDesc().Format) : int32_t(desc->Format);
    uint32_t needed = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
    if (format != ONE_PLANE[0] && format != ONE_PLANE[1]) needed |= D3D12_DSV_FLAG_READ_ONLY_STENCIL;
    return (uint32_t(desc->Flags) & needed) == needed ? DEPTH_READ : DEPTH_WRITE;
}

std::optional<Steady> readable(const HostList& list, uint32_t kind, const View& view, const descriptor::Taken* staged) {
#ifdef VICIOUS_DIAGNOSTICS
    drawstat::Span timed(drawstat::READABLE, drawstat::READABLE_T);
    if (drawstat::sampled()) {
        const vicious_gpu_view_words words = descriptor::view_words_of(view);
        vicious_gpu_texevents_picked(&words);
        if (view.kind == ViewKind::Shader && descriptor::host_is_texture_view(view))
            vicious_gpu_texevents_drawn_object(reinterpret_cast<const void*>(uintptr_t(view.a)));
    }
    // Diagnostics: what the ask found.
    size_t found = drawstat::OTHER;
#endif
    constexpr uint32_t UNORDERED_ACCESS = 0x8;
    // A view of nothing: nothing to make readable, now or later.
    if (descriptor::stage_of_nothing(view)) {
#ifdef VICIOUS_DIAGNOSTICS
        drawstat::add(found, 1);
#endif
        return Steady::of(Steady::Any);
    }
    std::optional<Steady> steady;
    // A texture view's resolution, kept by its staged view.
    const descriptor::TextureUse* kept = staged ? staged->texture() : nullptr;
#ifdef VICIOUS_DIAGNOSTICS
    if (kept) drawstat::add(drawstat::TEXTURE_KEPT, 1);
    if (kept && drawstat::sampled()) {
        vicious_gpu_texture_side side{};
        side.cast = kept->side.cast ? 1 : 0;
        side.has_alias = kept->side.alias ? 1 : 0;
        side.copy = kept->copy_arc;
        side.twin = kept->twin_arc;
        side.alias = kept->side.alias.value_or(0);
        descriptor::host_texture_check(view, kept->placed ? &*kept->placed : nullptr, side);
    }
#endif
    std::optional<View> fresh_placed;
    const View* placed = nullptr;
    if (kept) {
        placed = kept->placed ? &*kept->placed : nullptr;
    } else {
        fresh_placed = descriptor::host_placed_texture(view);
        placed = fresh_placed ? &*fresh_placed : nullptr;
    }
    const View& v = placed ? *placed : view;
    // Buffer views read title memory: their range is copied at submission;
    // what shaders write through unordered access goes back to it after.
    std::optional<descriptor::CopyBy> fresh;
    mirror::Shadow* shadow = nullptr;
    uint64_t address = 0;
    uint64_t len = 0;
    const descriptor::Resolved* resolved = staged ? staged->resolved() : nullptr;
    if (resolved && resolved->copy) {
#ifdef VICIOUS_DIAGNOSTICS
        drawstat::add(drawstat::RESOLVED_STAGED, 1);
        if (drawstat::sampled()) {
            const auto now = descriptor::host_buffer_copy_by(v);
            resolved_check(asker_words(Asker::TableView), "the staged view", resolved->address, resolved->len,
                           staged->stamp(), staged->range(), resolved->copy.get(), resolved->address, resolved->len,
                           now ? now->copy.get() : nullptr, now ? now->at : 0, now ? now->len : 0);
        }
#endif
        resolved->copy->used_again();
        shadow = resolved->copy.get();
        address = resolved->address;
        len = resolved->len;
    } else if (kept) {
        // A view of a texture has no buffer copy.
    } else {
#ifdef VICIOUS_DIAGNOSTICS
        if (const auto range = descriptor::host_buffer_range(v); range && range->second > 0)
            drawstat::add(drawstat::FINDS + size_t(Asker::TableView), 1);
#endif
        fresh = descriptor::host_buffer_copy_by(v);
        if (fresh) {
            shadow = fresh->copy.get();
            address = fresh->at;
            len = fresh->len;
        }
    }
    if (shadow) {
        Who who = Who::TableOther;
        switch (kind) {
            case used_kind::SRV:
                who = Who::TableSrv;
                break;
            case used_kind::UAV:
                who = Who::TableUav;
                break;
            case used_kind::CBV:
                who = Who::TableCbv;
                break;
            default:
                break;
        }
        // Shaders' writes through it stay in the buffer, with nothing to
        // declare: the fed heap. Through any other copy they are declared at
        // every use, or at a list's first where the copy is the layer's own
        // and nothing of it goes back.
        const bool declared = kind == used_kind::UAV && !shadow->fed;
        if (shadow->owned) {
            [[maybe_unused]] const bool first = shadow_owned_use(list, shadow, address, len, ask_sized(who, len));
            if (declared)
                steady.reset();
            else if (shadow->uploaded)
                steady = Steady::of(Steady::Object);
            else
                steady = Steady::held(shadow->fed);
#ifdef VICIOUS_DIAGNOSTICS
            found = drawstat::BUFFER_OWNED;
            drawstat::add(first ? drawstat::OWNED_FIRST : drawstat::OWNED_AGAIN, 1);
            drawstat::add(drawstat::OWNED_OBJECT, steady && steady->kind == Steady::Object ? 1 : 0);
#endif
        } else {
            shadow_refresh(list, shadow, address, len, ask_sized(who, len));
            if (!declared) steady = Steady::of(Steady::Read);
#ifdef VICIOUS_DIAGNOSTICS
            found = drawstat::BUFFER_REFRESH;
            drawstat::add(drawstat::REFRESHES, 1);
#endif
        }
#ifdef VICIOUS_DIAGNOSTICS
        drawstat::add(drawstat::UNORDERED_DECLARED, declared ? 1 : 0);
#endif
        if (kind == used_kind::UAV) {
            // A shader that cannot store to buffers leaves the range as the
            // title has it: nothing to find afterwards.
            if (STORES) {
                shadow_gpu_writes(list, shadow, address, len);
                // (Skin is the card's alone, nothing carried back: said once, list knows it till its end.)
                if (declared && shadow->owned_only() && !shadow->readback) steady = Steady::held(true);
            } else {
#ifdef VICIOUS_DIAGNOSTICS
                mirror::copystat_add(mirror::CopyStat::GpuWritesLeftOut, 1);
                mirror::copystat_add(mirror::CopyStat::GpuWritesLeftOutBytes, len);
#endif
            }
        }
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (found == drawstat::OTHER && v.is_buffer()) found = drawstat::BUFFER_NONE;
#endif
    // A texture view's host side, asked by the uses below that read it
    // (`descriptor::TextureSide`) unless it was kept.
    std::optional<descriptor::TextureSide> asked;
    if (v.kind == ViewKind::Shader && kind == used_kind::SRV) {
#ifdef VICIOUS_DIAGNOSTICS
        if (found == drawstat::OTHER) found = drawstat::TEXTURE;
#endif
        const size_t resource = size_t(v.a);
        // Its host side: whether it is a view the title placed in another
        // format that is a view of the texture the host writes there
        // (formatviews), its host copy, and an alias.
        const descriptor::TextureSide* side =
            kept ? &kept->side : &asked.emplace(descriptor::TextureSide::of(v, placed != nullptr));
#ifdef VICIOUS_DIAGNOSTICS
        drawstat::add(drawstat::TEXTURE_RESOLVED, side->copy ? 1 : 0);
#endif
        // A view the title placed, in another format, in the memory of a
        // texture the host writes: that texture's texels, copied on the host
        // (title memory does not have them).
        const std::optional<size_t> alias = side->alias;
        [[maybe_unused]] const bool aliased =
            alias && resource::texture_alias(list.host, list.list, object_at(resource), object_at(*alias));
        // Diagnostics: a use of a texture the title fills.
#ifdef VICIOUS_DIAGNOSTICS
        if (!aliased && side->copy && side->copy->title_written()) resource::texture_used(object_at(resource));
#endif
        if (side->copy) {
            // Read through a view in another format by a command that also
            // writes it: the command's use of it is the write, as the console
            // reads the memory as it is.
            const bool written_here = side->cast && CAST_USE.read_of(resource);
            if (!written_here) {
                constexpr uint32_t SHADER_READ = 0x40 | 0x80;
                list_uses(list, resource, side->copy.get(), SHADER_READ);
            }
            // Read again in the list, the note stands until a texture of the
            // list is written.
            // (Placed one: only from the row of made views. New stone in same place gets new number there, old answer
            // never speaks for it. Deep water: writing it empties the answers like any writing; but one that must be
            // led from its bed each time is asked each time. Two names for one stone, or read and carved by same
            // hand: asked each time.)
            constexpr uint32_t DEPTH_STENCIL = 0x2;
            static const bool once = !says_zero(env("VICIOUS_TEXTURE_ONCE"));
            const bool deep = (side->copy->flags & DEPTH_STENCIL) != 0;
            if (!alias && !written_here && (!placed || (once && kept)) && (!deep || (once && !side->copy->rest)))
                steady = Steady::of(Steady::Texture);
#ifdef VICIOUS_DIAGNOSTICS
            static core::Tally asks[5];
            const auto now = core::Tally::Clock::now();
            asks[0].done(TARGET, "a texture's use asked, of them kept for the list", now, steady ? 1 : 0);
            if (steady) {}
            else if (alias) asks[1].done(TARGET, "a texture's use asked: an alias", now);
            else if (written_here) asks[2].done(TARGET, "a texture's use asked: written by the same command", now);
            else if (placed) asks[3].done(TARGET, "a texture's use asked: a placed view, of them kept records", now, kept ? 1 : 0);
            else if (deep) asks[4].done(TARGET, "a texture's use asked: a depth texture", now);
#endif
        }
#ifdef VICIOUS_DIAGNOSTICS
        if (side->copy) {
            const D3D12_RESOURCE_DESC d = side->copy->texture->GetDesc();
            vicious_gpu_skinstat_read(resource, &d);
            if ((uint32_t(d.Flags) & 7) == 0) {
                logf(Level::Trace, TARGET, "texture read: a shader reads a texture the title fills resource={:#x} d={}",
                     resource, desc_text(d));
            }
        }
#endif
    } else if (v.kind == ViewKind::Unordered && kind == used_kind::UAV) {
#ifdef VICIOUS_DIAGNOSTICS
        if (found == drawstat::OTHER) found = drawstat::TEXTURE_UNORDERED;
        vicious_gpu_capture_note_target(reinterpret_cast<const void*>(uintptr_t(v.a)));
#endif
        const size_t resource = size_t(v.a);
        // Its host side: its host copy and a depth texture's twin.
        const descriptor::TextureSide* side =
            kept ? &kept->side : &asked.emplace(descriptor::TextureSide::of(v, placed != nullptr));
#ifdef VICIOUS_DIAGNOSTICS
        if (side->copy) {
            drawstat::add(drawstat::TEXTURE_RESOLVED, 1);
            const D3D12_RESOURCE_DESC d = side->copy->texture->GetDesc();
            vicious_gpu_skinstat_written(resource, &d);
        }
#endif
        if (side->copy) {
            list_uses(list, resource, side->copy.get(), UNORDERED_ACCESS);
            // Unordered access to a depth texture is its colour twin's, which
            // holds what the texture does from the title's barrier into that
            // layout on (`HostList::twin_in`).
            if (side->twin)
                list_holds_twin(list, side->twin.get());
            else
                CAST_USE.wrote(resource);
        }
    }
    // A texture with no host copy of the layer's and no other texture in its
    // memory (a streamed one, in the title's own place): a read of it notes
    // nothing, now or later, while its staged view answers.
    if (kept && kind == used_kind::SRV && !kept->side.copy && !kept->side.alias) steady = Steady::held(false);
#ifdef VICIOUS_DIAGNOSTICS
    drawstat::add(found, 1);
#endif
    return steady;
}

}  // namespace vicious::gpu::draw
