// Static data of the title's moved out of its image, with room behind it
// (cpp\loader\relocate.h, cpp\bridge\loader.h).
//
// A table the title's code indexes has the size its build gave it, and its
// neighbours in .data begin where it ends. To give it more elements it is
// moved: a block of ours near the image takes its bytes, zeroes follow
// them, and every instruction that addresses the table is aimed at the
// block. The elements the title knows keep their places relative to each
// other, so code that names one of them by its own address (an unrolled
// loop over all of them) is as right as it was.
//
// What addresses a table is found in the code itself, not listed by the
// caller: x86-64 code reaches static data through a RIP-relative operand,
// so every 32-bit field of the code that, read as such a displacement,
// lands in a moved range is a candidate, and the instruction around it
// (decoded from the start of its function, which the image's function
// table gives) says whether it is one. The caller says how many references
// each range has in the build it was written for; with another count
// nothing is moved. The same holds if anything else could reach a range: an
// absolute pointer the image's relocations name, or an operand that carries
// the range's offset from the image base as a displacement.
//
// What this cannot see is a range reached from an address outside it (a
// member of a larger object, addressed from the object's start), and
// pointers the title computes at run time and keeps: the caller answers for
// those (`extra` takes the first kind, site by site).
#include "loader/relocate.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <optional>
#include <tuple>

#include "loader/decode.h"
#include "loader/log.h"

namespace vicious::loader::relocate {
namespace {

// What the image's headers say that the search needs.
struct Layout {
    // Executable sections, as offsets in the image.
    std::vector<std::pair<uint32_t, uint32_t>> code;
    // The function table: (begin, end), sorted.
    std::vector<std::pair<uint32_t, uint32_t>> functions;
    // Offsets in the image of its absolute 64-bit pointers.
    std::vector<uint32_t> pointers;
};

uint16_t u16_at(uintptr_t base, size_t at) {
    uint16_t v;
    std::memcpy(&v, reinterpret_cast<const void*>(base + at), 2);
    return v;
}
uint32_t u32_at(uintptr_t base, size_t at) {
    uint32_t v;
    std::memcpy(&v, reinterpret_cast<const void*>(base + at), 4);
    return v;
}

// `base` is a mapped PE32+ image: its headers, each read inside its first
// page or where the headers say a directory lies.
bool layout(uintptr_t base, Layout& out) {
    if (u16_at(base, 0) != 0x5A4D) return false;
    const size_t pe = u32_at(base, 0x3C);
    if (u32_at(base, pe) != 0x4550 || u16_at(base, pe + 24) != 0x20B) return false;
    const size_t sections = u16_at(base, pe + 6);
    const size_t optional = pe + 24;
    const size_t first = optional + u16_at(base, pe + 20);
    auto directory = [&](size_t i) {
        return std::pair{u32_at(base, optional + 112 + 8 * i), u32_at(base, optional + 112 + 8 * i + 4)};
    };
    for (size_t s = 0; s < sections; ++s) {
        const size_t at = first + 40 * s;
        if (u32_at(base, at + 36) & 0x20000000)
            out.code.emplace_back(u32_at(base, at + 12), u32_at(base, at + 12) + u32_at(base, at + 8));
    }
    const auto [table, table_size] = directory(3);
    for (size_t i = 0; i < table_size / 12; ++i) {
        const uint32_t b = u32_at(base, size_t(table) + 12 * i), e = u32_at(base, size_t(table) + 12 * i + 4);
        if (b < e) out.functions.emplace_back(b, e);
    }
    std::sort(out.functions.begin(), out.functions.end());
    const auto [relocations, reloc_size] = directory(5);
    size_t at = relocations;
    const size_t end = at + reloc_size;
    while (at + 8 <= end) {
        const uint32_t page = u32_at(base, at);
        const size_t block = u32_at(base, at + 4);
        if (block < 8) break;
        for (size_t e = at + 8; e < at + block; e += 2) {
            const uint16_t entry = u16_at(base, e);
            // IMAGE_REL_BASED_DIR64
            if (entry >> 12 == 10) out.pointers.push_back(page + (entry & 0xFFF));
        }
        at += block;
    }
    return true;
}

// The range of `ranges` (sorted by offset: begin, length, index) that holds `rva`.
using Ranges = std::vector<std::tuple<uint32_t, uint32_t, size_t>>;
std::optional<size_t> holder(const Ranges& ranges, uint32_t rva) {
    const size_t i = size_t(std::partition_point(ranges.begin(), ranges.end(),
                                                 [&](const auto& r) { return std::get<0>(r) <= rva; }) -
                            ranges.begin());
    if (i == 0) return std::nullopt;
    const auto& [begin, len, index] = ranges[i - 1];
    if (rva - begin < len) return index;
    return std::nullopt;
}

// Decodes [begin, end) of the image and calls `each` with every
// instruction. Padding between functions is skipped, and after bytes that
// are no instruction the decoding goes on one byte further (code outside the
// function table lies between its functions with nothing to say where it
// starts).
template <class F>
void decode_range(uintptr_t base, uint32_t begin, uint32_t end, F&& each) {
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(base + begin);
    const size_t n = end - begin;
    size_t at = 0;
    while (at < n) {
        if (bytes[at] == 0xCC) {
            ++at;
            continue;
        }
        size_t pos = at, good = 0;
        while (pos < n) {
            const Insn ins = decode(bytes + pos, n - pos, uint64_t(base) + begin + pos);
            if (!ins.ok()) break;
            each(ins);
            pos += ins.len();
            good = pos - at;
        }
        at += std::max<size_t>(good, 1);
    }
}

void fail(vicious_loader_move_error& e, int32_t kind, uint32_t at = 0, size_t range = 0, uint32_t count = 0,
          uint32_t expected = 0, size_t bytes = 0) {
    e = {kind, at, range, count, expected, bytes};
}

}  // namespace

bool search(uintptr_t base, const vicious_loader_moved* moved, size_t count, Found& found,
            vicious_loader_move_error& error) {
    Layout lay;
    if (!layout(base, lay)) {
        fail(error, VICIOUS_LOADER_MOVE_HEADERS);
        return false;
    }
    Ranges ranges;
    for (size_t i = 0; i < count; ++i) ranges.emplace_back(moved[i].rva, moved[i].len, i);
    std::sort(ranges.begin(), ranges.end());
    found.code = lay.code;
    if (ranges.empty()) return true;
    const uint32_t lowest = std::get<0>(ranges.front());
    const uint32_t highest = std::get<0>(ranges.back()) + std::get<1>(ranges.back());
    found.lowest = lowest;
    found.highest = highest;

    for (const uint32_t at : lay.pointers) {
        uint64_t to;
        std::memcpy(&to, reinterpret_cast<const void*>(base + at), 8);
        if (to >= base && to - base <= UINT32_MAX)
            if (const auto range = holder(ranges, uint32_t(to - base))) {
                fail(error, VICIOUS_LOADER_MOVE_POINTER, at, *range);
                return false;
            }
    }

    // Candidates: fields that as a RIP-relative displacement (with the 0,
    // 1, 2 or 4 bytes of an immediate behind them) or as an offset from the
    // image base land in a range.
    std::vector<uint32_t> candidates;
    for (const auto& [start, end] : lay.code) {
        const uint8_t* code = reinterpret_cast<const uint8_t*>(base + start);
        const size_t len = end - start;
        for (size_t i = 0; i + 4 <= len; ++i) {
            uint32_t value;
            std::memcpy(&value, code + i, 4);
            const uint32_t next = start + uint32_t(i) + 4 + value;
            // One compare for the common case: nowhere near.
            if (next - (lowest - 4) >= highest - lowest + 4 && value - lowest >= highest - lowest) continue;
            bool hit = holder(ranges, value).has_value();
            for (const uint32_t tail : {0u, 1u, 2u, 4u}) hit = hit || holder(ranges, next + tail).has_value();
            if (hit) candidates.push_back(start + uint32_t(i));
        }
    }

    // The instructions around them, function by function.
    std::vector<uint32_t> counts(count, 0);
    uint32_t done_until = 0;
    for (size_t c = 0; c < candidates.size(); ++c) {
        const uint32_t at = candidates[c];
        if (at < done_until) continue;
        const auto section = std::find_if(lay.code.begin(), lay.code.end(),
                                          [&](const auto& s) { return s.first <= at && at < s.second; });
        if (section == lay.code.end()) continue;
        const size_t i = size_t(std::partition_point(lay.functions.begin(), lay.functions.end(),
                                                     [&](const auto& f) { return f.first <= at; }) -
                                lay.functions.begin());
        uint32_t begin, end;
        if (i > 0 && at < lay.functions[i - 1].second) {
            begin = lay.functions[i - 1].first;
            end = lay.functions[i - 1].second;
        } else {
            begin = i > 0 ? std::max(lay.functions[i - 1].second, section->first) : section->first;
            end = i < lay.functions.size() ? std::min(lay.functions[i].first, section->second) : section->second;
        }
        std::optional<std::pair<uint32_t, size_t>> image_relative;
        decode_range(base, begin, end, [&](const Insn& ins) {
            const uint32_t rva = uint32_t(ins.ip - base);
            const ZydisDecodedOperand* m = ins.memory();
            if (!m) return;
            if (ins.ip_rel()) {
                const uint64_t to = ins.ip_rel_address() - base;
                if (to <= UINT32_MAX)
                    if (const auto range = holder(ranges, uint32_t(to)))
                        if (ins.disp_size() == 4) {
                            found.sites.push_back({rva + uint32_t(ins.disp_offset()), *range});
                            ++counts[*range];
                        }
            } else if (m->mem.base != ZYDIS_REGISTER_NONE || m->mem.index != ZYDIS_REGISTER_NONE) {
                const uint64_t displacement = uint64_t(m->mem.disp.value);
                if (ins.disp_size() == 4)
                    if (const auto range = holder(ranges, uint32_t(displacement)))
                        if (!image_relative) image_relative = std::pair{rva, *range};
            }
        });
        if (image_relative) {
            fail(error, VICIOUS_LOADER_MOVE_IMAGE_RELATIVE, image_relative->first, image_relative->second);
            return false;
        }
        done_until = end;
    }

    for (size_t i = 0; i < count; ++i)
        if (counts[i] != moved[i].sites) {
            fail(error, VICIOUS_LOADER_MOVE_SITES, moved[i].rva, i, counts[i], moved[i].sites);
            return false;
        }

    // The instructions that reach a range from outside it, as the caller
    // names them.
    std::vector<Site> outside;
    for (size_t range = 0; range < count; ++range) {
        const vicious_loader_moved& m = moved[range];
        for (size_t k = 0; k < m.extra_count; ++k) {
            const uint32_t at = m.extra[k];
            const Insn ins = decode(reinterpret_cast<const uint8_t*>(base + at), 15, uint64_t(base) + at);
            if (!(ins.ok() && ins.ip_rel() && ins.disp_size() == 4)) {
                fail(error, VICIOUS_LOADER_MOVE_EXTRA, at, range);
                return false;
            }
            outside.push_back({at + uint32_t(ins.disp_offset()), range});
        }
        for (size_t k = 0; k < m.field_count; ++k) {
            const uint32_t field = m.fields[2 * k];
            const int32_t value = int32_t(m.fields[2 * k + 1]);
            int32_t held;
            std::memcpy(&held, reinterpret_cast<const void*>(base + field), 4);
            if (held != value) {
                fail(error, VICIOUS_LOADER_MOVE_EXTRA, field, range);
                return false;
            }
            outside.push_back({field, range});
        }
    }
    found.sites.insert(found.sites.end(), outside.begin(), outside.end());
    return true;
}

}  // namespace vicious::loader::relocate

using namespace vicious::loader::relocate;
using vicious::loader::decode;
using vicious::loader::Insn;

// Moves each range of `moved` to memory of ours near the image and aims the
// code that addresses it there; where each range now is in `homes`. On an
// error nothing was changed, but for PROTECT: a code section that cannot be
// made writable after others were, which leaves those aimed.
extern "C" int32_t vicious_loader_move_data(uintptr_t base, const vicious_loader_moved* moved, size_t count,
                                            uintptr_t* homes, vicious_loader_move_error* error) {
    Found found;
    if (!search(base, moved, count, found, *error)) return error->kind;
    if (count == 0) return 0;

    // The block: each range's bytes, zeroes behind them. A range keeps its
    // address modulo 64: the code stores to some of them with instructions
    // that fault on an address not aligned.
    auto span = [](const vicious_loader_moved& m) {
        const size_t n = size_t(m.rva & 63) + std::max(m.room, m.len);
        return (n + 63) / 64 * 64;
    };
    size_t total = 0;
    for (size_t i = 0; i < count; ++i) total += span(moved[i]);
    const uintptr_t block = vicious_loader_near_block(base + found.lowest, found.highest - found.lowest, total);
    if (block == 0) {
        *error = {VICIOUS_LOADER_MOVE_NO_ROOM, 0, 0, 0, 0, total};
        return error->kind;
    }
    uintptr_t next = block;
    for (size_t i = 0; i < count; ++i) {
        homes[i] = next + (moved[i].rva & 63);
        next += span(moved[i]);
    }
    std::vector<std::pair<uint32_t, int32_t>> aimed;
    aimed.reserve(found.sites.size());
    for (const Site& s : found.sites) {
        const int64_t delta = int64_t(homes[s.range]) - int64_t(base + moved[s.range].rva);
        int32_t old;
        std::memcpy(&old, reinterpret_cast<const void*>(base + s.field), 4);
        const int64_t now = int64_t(old) + delta;
        if (now < INT32_MIN || now > INT32_MAX) {
            *error = {VICIOUS_LOADER_MOVE_REACH, s.field, 0, 0, 0, 0};
            return error->kind;
        }
        aimed.emplace_back(s.field, int32_t(now));
    }

    // The image's code, made writable section by section for the fields
    // found in it and given its protection back; the ranges' bytes copied
    // before any instruction can address the block; no title code runs.
    for (size_t i = 0; i < count; ++i)
        std::memcpy(reinterpret_cast<void*>(homes[i]), reinterpret_cast<const void*>(base + moved[i].rva), moved[i].len);
    for (const auto& [start_rva, end_rva] : found.code) {
        void* start = reinterpret_cast<void*>(base + start_rva);
        const size_t len = end_rva - start_rva;
        DWORD old = 0;
        if (VirtualProtect(start, len, PAGE_EXECUTE_READWRITE, &old) == 0) {
            *error = {VICIOUS_LOADER_MOVE_PROTECT, start_rva, 0, 0, 0, 0};
            return error->kind;
        }
        for (const auto& [field, now] : aimed)
            if (field >= start_rva && field < end_rva) std::memcpy(reinterpret_cast<void*>(base + field), &now, 4);
        VirtualProtect(start, len, old, &old);
        FlushInstructionCache(GetCurrentProcess(), start, len);
    }
    vicious::loader::log(vicious::loader::Level::Debug, "relocate",
                         std::format("title data: moved ranges={} references={} block={:#x} bytes={}", count,
                                     aimed.size(), block, total));
    return 0;
}

// The end of each function of `starts` (offsets in the image), from the
// image's function table, or for a leaf function (which the table does not
// have) from its first `ret`; found[i] 0 where neither gives one.
extern "C" void vicious_loader_function_ends(uintptr_t base, const uint32_t* starts, size_t count, uint32_t* ends,
                                             uint8_t* found) {
    std::fill(found, found + count, uint8_t(0));
    std::fill(ends, ends + count, 0u);
    Layout lay;
    if (!layout(base, lay)) return;
    const std::vector<std::pair<uint32_t, uint32_t>>& functions = lay.functions;
    for (size_t k = 0; k < count; ++k) {
        const uint32_t start = starts[k];
        const size_t i = size_t(std::partition_point(functions.begin(), functions.end(),
                                                     [&](const auto& f) { return f.first < start; }) -
                                functions.begin());
        if (i < functions.size() && functions[i].first == start) {
            ends[k] = functions[i].second;
            found[k] = 1;
            continue;
        }
        // A leaf function has no entry: it ends with its first `ret`, if no
        // function of the table lies in between.
        const uint32_t next_begin = i < functions.size() ? functions[i].first : UINT32_MAX;
        const uint32_t limit = std::min(next_begin, start > UINT32_MAX - 256 ? UINT32_MAX : start + 256);
        if (i > 0 && functions[i - 1].second > start) continue;
        // Mapped code of the image, by the caller's word that a function
        // starts here.
        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(base + start);
        const size_t n = limit - start;
        size_t pos = 0;
        while (pos < n) {
            const Insn ins = decode(bytes + pos, n - pos, uint64_t(start) + pos);
            if (!ins.ok()) break;
            if (ins.mnemonic() == ZYDIS_MNEMONIC_RET &&
                (ins.opcode(ZYDIS_OPCODE_MAP_DEFAULT, 0xC3) || ins.opcode(ZYDIS_OPCODE_MAP_DEFAULT, 0xC2))) {
                ends[k] = uint32_t(ins.next());
                found[k] = 1;
                break;
            }
            pos += ins.len();
        }
    }
}
