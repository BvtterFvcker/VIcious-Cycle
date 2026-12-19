// The title's descriptor tables, heard where the title makes and binds them
// (Hydrogen phase 8.4a; the front end's hooks, retranslated).
//
// - The two functions that fill a transient descriptor table (graphics,
//   async compute): the function fills the table, then the layer is told the
//   table and its layout, for the bind that follows on this thread
//   (cpp\gpu\descriptor\tablefill.cpp). With them the title's array of
//   persistent tables is placed. Without them (another build, or a detour
//   not placed) no transient table is described and every draw or dispatch
//   that reads one is dropped: the layer has no other way to a table's
//   contents.
// - The two functions that bind a global block's shared table (graphics,
//   compute): one thread at a time in them while the block's byte says its
//   table is not written this frame. The first thread rewrites the table and
//   sets the byte; the others wait, find the byte set and bind the address
//   alone, so no thread rewrites a table another already records draws
//   from. A bind that finds the byte set takes no lock: the byte is set
//   after the last entry is written. The title takes no lock here: two
//   threads that find the byte clear both rewrite the table, and a rewrite
//   first writes the entry of the render slot's state as the null view, then
//   a view of a fresh copy there. The console's card reads the entries when
//   the lists run, after every rewrite; the layer reads them as each draw is
//   recorded, where a draw on one thread met another thread's rewrite and
//   read that entry as null for one frame.
#include "app/heapevents.h"

#include <atomic>
#include <bit>
#include <cstdint>
#include <mutex>
#include <string>

#include "app/title.h"
#include "bridge/game.h"
#include "bridge/gpudescriptor.h"
#include "bridge/loader.h"
#include "hle/common.h"

namespace vicious::app::table_hooks {

namespace {

using hle::hex;
using hle::Level;

constexpr std::string_view TARGET = "app_table_hooks";
constexpr auto RELAXED = std::memory_order_relaxed;

// ---- global tables ----

// The bind functions as they were; the title's byte per block and how many
// blocks there are; the lock one thread holds while a block's table is
// rewritten; first binds that took the lock, and those that found another
// thread holding it.
std::atomic<uintptr_t> g_binds[2];
std::atomic<uintptr_t> g_written{0};
std::atomic<size_t> g_blocks{0};
std::mutex g_table_lock;
std::atomic<uint64_t> g_first_binds{0}, g_waited{0};
// This thread is inside a bind that holds the lock (a block's setter may bind
// another block).
thread_local bool t_inside = false;

template <int N>
uint64_t global_table_bound(uint64_t context, uint64_t block) {
    using Fn = uint64_t (*)(uint64_t, uint64_t);
    const auto original = reinterpret_cast<Fn>(g_binds[N].load(std::memory_order_acquire));
    const size_t index = size_t(uint32_t(block));
    // The title's array of a byte per block, in its image.
    const bool written = index < g_blocks.load(RELAXED) &&
                         (reinterpret_cast<const volatile uint8_t*>(g_written.load(RELAXED))[index] & 1) != 0;
    if (written || t_inside) return original(context, block);
    std::unique_lock held(g_table_lock, std::try_to_lock);
    if (!held.owns_lock()) {
        const uint64_t waited = g_waited.fetch_add(1, RELAXED) + 1;
        if (std::has_single_bit(waited))
            hle::log(Level::Debug, TARGET,
                     "global tables: a frame's first bind found another thread in one " + std::to_string(waited) +
                         " times so far, of " + std::to_string(g_first_binds.load(RELAXED) + 1) + " first binds");
        held.lock();
    }
    g_first_binds.fetch_add(1, RELAXED);
    t_inside = true;
    const uint64_t result = original(context, block);
    t_inside = false;
    return result;
}

// ---- descriptor table fills ----

// The two fill functions as they were (graphics, async compute).
std::atomic<uintptr_t> g_fills[2];

// In place of a fill `fn(binding block, layout, table)`; it returns nothing,
// and rax is passed back as it comes.
template <int N>
uint64_t table_filled(uint64_t block, uint64_t layout, uint64_t table) {
    using Fn = uint64_t (*)(uint64_t, uint64_t, uint64_t);
    const auto original = reinterpret_cast<Fn>(g_fills[N].load(std::memory_order_acquire));
    const uint64_t result = original(block, layout, table);
    vicious_gpu_tablefill_filled(table, layout);
    return result;
}

struct Detour {
    const char* name;
    const vicious_game_hooks_function* f;
    uintptr_t hook;
    std::atomic<uintptr_t>* original;
};

// Places `d` in the image at `base`; false (said, with `without`) if not.
bool place(const Detour& d, size_t base, Level level, const char* what, const char* without) {
    uintptr_t value = 0;
    // The table is for this exact image (its hash), mapped at `base`, and no
    // title code runs yet. The original is stored before the hook can run.
    const int32_t code = vicious_loader_detour(base + d.f->rva, d.f->entry.ptr, d.f->entry.len, d.f->rip_relative.ptr,
                                               d.f->rip_relative.len, d.hook,
                                               reinterpret_cast<uintptr_t*>(d.original), &value);
    if (code != 0) {
        hle::log(level, TARGET,
                 std::string("hook: ") + d.name + " at title+" + hex(d.f->rva) + " not placed: " +
                     hle::detour_error_text(code, value) + "; " + without + " (" + what + ")");
        return false;
    }
    hle::log(Level::Debug, TARGET, std::string("hook: ") + d.name + " at title+" + hex(d.f->rva) + " (" + what + ")");
    return true;
}

}  // namespace

void global_tables(std::string_view blake3_hex, size_t base) {
    constexpr const char* WITHOUT = "threads that record may rewrite a shared table of views while another reads it";
    const vicious_game_hooks_hooks* h = hooks_for(blake3_hex);
    if (!h || !h->global_tables.some) {
        hle::log(Level::Warn, TARGET, std::string("hook: none for this build (global tables): ") + WITHOUT);
        return;
    }
    const vicious_game_hooks_global_tables& t = h->global_tables.value;
    g_written.store(base + t.written, RELAXED);
    g_blocks.store(t.blocks, RELAXED);
    const Detour binds[2] = {
        {"desc_global_table_bind_gfx_q", &t.binds[0], reinterpret_cast<uintptr_t>(&global_table_bound<0>), &g_binds[0]},
        {"desc_global_table_bind_compute_q", &t.binds[1], reinterpret_cast<uintptr_t>(&global_table_bound<1>),
         &g_binds[1]},
    };
    for (const Detour& d : binds) place(d, base, Level::Warn, "global tables", WITHOUT);
}

void descriptor_tables(std::string_view blake3_hex, size_t base) {
    constexpr const char* WITHOUT = "every draw or dispatch that reads a transient descriptor table is dropped";
    const vicious_game_hooks_hooks* h = hooks_for(blake3_hex);
    if (!h || !h->descriptor_tables.some) {
        hle::log(Level::Error, TARGET, std::string("hook: none for this build (descriptor table fills): ") + WITHOUT);
        return;
    }
    const vicious_game_hooks_descriptor_tables& t = h->descriptor_tables.value;
    vicious_gpu_tablefill_persistent_tables(base + t.objects, t.count, base + t.made, t.layout_at, t.table_at);
    const Detour fills[2] = {
        {"descriptor_table_fill", &t.fills[0], reinterpret_cast<uintptr_t>(&table_filled<0>), &g_fills[0]},
        {"cctx_descriptor_table_fill_impl", &t.fills[1], reinterpret_cast<uintptr_t>(&table_filled<1>), &g_fills[1]},
    };
    for (const Detour& d : fills) place(d, base, Level::Error, "descriptor tables", WITHOUT);
}

}  // namespace vicious::app::table_hooks

extern "C" void vicious_app_table_hooks(const char* blake3_hex, size_t hex_len, size_t base) {
    const std::string_view hash(blake3_hex, hex_len);
    vicious::app::table_hooks::global_tables(hash, base);
    vicious::app::table_hooks::descriptor_tables(hash, base);
}
