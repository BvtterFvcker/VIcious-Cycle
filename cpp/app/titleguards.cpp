// Places where the title stops or reads through nothing, answered instead.
//
// Each is a few instructions of the title's that take for granted what a
// race, a teleport or a load can undo: an object already gone, an empty list,
// a full pool. What stands there is replaced by the same instructions with
// that one case tested; in that case the title goes the way its own code goes
// when there is nothing to do. With the case not met nothing differs.
//
// Every guard compares the title's bytes first, and one whose bytes are other
// ones is left out by itself. How often each stepped in is said in the log
// when it grows.
#include "app/titleguards.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <format>
#include <initializer_list>
#include <string>
#include <thread>
#include <vector>

#include "app/place.h"
#include "bridge/loader.h"

namespace vicious::app::titleguards {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_titleguards";

enum Guard : size_t { GONE_OBJECT, NO_CONTACTS, NO_BOUNDS, NO_TABLE, NO_DESCRIPTOR, NO_MODEL, LEAVING, UNSUBSCRIBED, GONE_JOB, LOST_PART,
                      FULL_TABLE, NO_KIND, NO_LINK, NO_WAIT_SLOT, GUARDS };
constexpr std::array<const char*, GUARDS> NAMES = {
    "an object of the old world already gone", "a ground check with contacts counted and none there",
    "a pool's entry without bounds",           "an object with no function table",
    "a descriptor that is not there",          "a model that is not known",
    "a person or vehicle already leaving",     "a subscriber let go by its list meanwhile",
    "a queued job whose object is gone",      "a part something is attached to that is gone",
    "a key looked for in a table with no empty place", "a kind that is in no table",
    "a merge of ranges along an empty link",  "a lock with no free place to wait at"};

std::array<std::atomic<uint32_t>, GUARDS> g_times{};
uintptr_t g_base = 0;
// Where the scene's queue lies now.
uintptr_t g_queue = 0;

// A stub's code. It is called in place of the instructions it stands for: its
// return address is on the stack until `leave`, and `ret` goes on behind them.
class Code {
public:
    Code& op(std::initializer_list<uint8_t> bytes) {
        code_.insert(code_.end(), bytes);
        return *this;
    }
    Code& address(uint64_t value) {
        for (int k = 0; k < 8; k++) code_.push_back(uint8_t(value >> (8 * k)));
        return *this;
    }
    // A short jump by `opcode` (0x74 je, 0x75 jne, 0xEB jmp), its place kept
    // for `here`.
    Code& jump(uint8_t opcode, size_t& from) {
        op({opcode, 0});
        from = code_.size();
        return *this;
    }
    Code& here(size_t from) {
        code_[from - 1] = uint8_t(code_.size() - from);
        return *this;
    }
    Code& back(uint8_t opcode, size_t to) {
        op({opcode, 0});
        code_.back() = uint8_t(to - code_.size());
        return *this;
    }
    size_t at() const { return code_.size(); }
    // One more time of `g`: lock inc dword of it; rax goes, or not (`keep`).
    Code& counted(Guard g, bool keep = false) {
        if (keep) op({0x50});
        op({0x48, 0xB8}).address(reinterpret_cast<uintptr_t>(&g_times[g])).op({0xF0, 0xFF, 0x00});
        return keep ? op({0x58}) : *this;
    }
    // The return address off the stack.
    Code& leave() { return op({0x48, 0x83, 0xC4, 0x08}); }
    // On to title+`rva`, every register as it is.
    Code& go(uintptr_t rva) { return op({0xFF, 0x25, 0, 0, 0, 0}).address(g_base + rva); }
    Code& ret() { return op({0xC3}); }
    const std::vector<uint8_t>& bytes() const { return code_; }

private:
    std::vector<uint8_t> code_;
};

void said(uintptr_t rva, const char* what, const std::string& why) {
    if (why.empty())
        hle::log(Level::Debug, TARGET, std::format("guard: title+{:#x} ({})", rva, what));
    else
        hle::log(Level::Warn, TARGET, std::format("guard: title+{:#x} ({}) not placed: {}", rva, what, why));
}

void stub(Guard g, uintptr_t rva, std::initializer_list<uint8_t> old, const Code& code) {
    said(rva, NAMES[g], place::stub(g_base + rva, {old.begin(), old.size()}, code.bytes()));
}

void patch(const char* what, uintptr_t rva, std::initializer_list<uint8_t> old, std::initializer_list<uint8_t> now) {
    said(rva, what, place::patch(g_base + rva, {old.begin(), old.size()}, {now.begin(), now.size()}));
}

// A direct call of the title's to a function that finds a record by an id and
// answers null for none; `Ours` is called in its place.
template <class Record>
void lookup(Guard g, uintptr_t rva, std::initializer_list<uint8_t> old, Record* (*ours)(uint32_t)) {
    uint8_t bytes[5];
    std::copy(old.begin(), old.end(), bytes);
    said(rva, NAMES[g], place::call(g_base + rva, bytes, ours));
}
template <uintptr_t RVA>
uint8_t* title_found(uint32_t id) {
    return reinterpret_cast<uint8_t* (*)(uint32_t)>(g_base + RVA)(id);
}

// A model's record; one with none of its flags set for a model not known.
uint8_t* model_of(uint32_t id) {
    static uint8_t none[0xC0] = {};
    if (uint8_t* found = title_found<0x4ef'6280>(id)) return found;
    g_times[NO_MODEL].fetch_add(1, std::memory_order_relaxed);
    return none;
}

// The record of a kind; one whose byte at +0Eh is FFh for a kind in no table.
const uint8_t* kind_of(void* table, uint32_t kind) {
    static const std::array<uint8_t, 0x40> none = [] {
        std::array<uint8_t, 0x40> r{};
        r[0x0E] = 0xFF;
        return r;
    }();
    if (const uint8_t* found = reinterpret_cast<const uint8_t* (*)(void*, uint32_t)>(g_base + 0x28c'd220)(table, kind))
        return found;
    g_times[NO_KIND].fetch_add(1, std::memory_order_relaxed);
    return none.data();
}

// A person's or a vehicle's record; one that says "already leaving" where
// there is none any more. (The title sets bits in it, which it has.)
uint8_t* already_leaving() {
    alignas(16) static uint8_t record[0x6B0] = {};
    std::atomic_ref(*reinterpret_cast<uint32_t*>(record + 0x14)).store(1, std::memory_order_relaxed);
    std::atomic_ref(*reinterpret_cast<uint32_t*>(record + 0x6A0)).store(0xA, std::memory_order_relaxed);
    g_times[LEAVING].fetch_add(1, std::memory_order_relaxed);
    return record;
}
uint8_t* person_of(uint32_t id) {
    uint8_t* found = title_found<0x4e5'9150>(id);
    return found ? found : already_leaving();
}
uint8_t* vehicle_of(uint32_t id) {
    uint8_t* found = title_found<0x4db'6340>(id);
    return found ? found : already_leaving();
}

// The slow way of the title's lock. Where all its places to wait at are taken
// it answers "not yet" with nothing changed, and the caller asks again at
// once: a thread that turns so for long takes its time from those that would
// free a place, until the title's watchdog ends the game. After many such
// answers in a row the thread gives way between two.
uint8_t lock_slowly(uint64_t* word, uint32_t count, uint64_t* seen) {
    constexpr uint32_t MANY = 1024;
    static thread_local uint32_t in_a_row = 0;
    static thread_local uint64_t last = 0;
    const uint8_t got = reinterpret_cast<uint8_t (*)(uint64_t*, uint32_t, uint64_t*)>(g_base + 0x6180)(word, count, seen);
    if (got != 0 || *seen != last) {
        in_a_row = 0;
        last = *seen;
    } else if (++in_a_row >= MANY) {
        if (in_a_row == MANY) g_times[NO_WAIT_SLOT].fetch_add(1, std::memory_order_relaxed);
        Sleep(in_a_row < 4 * MANY ? 0 : 1);
    }
    return got;
}

// The end of an entry's subscription to a registry (rcx the registry, its
// lock at +`lock`; rdx the entry, its registry at +8). The registry's own end
// clears that word under the lock, then frees the registry's lists with no
// lock: an unsubscribe that takes the lock after that walks freed memory. So
// the word is looked at again before each try and once the lock is held.
void unsubscribe(uintptr_t rva, uint8_t lock, std::initializer_list<uint8_t> old) {
    // (as far as the title's code has got when it holds the lock)
    constexpr uintptr_t HELD = 0x18;
    size_t gone, gone_held, taken;
    Code c;
    const size_t again = c.at();
    c.op({0x48, 0x39, 0x4A, 0x08}).jump(0x75, gone);              // cmp [rdx+8],rcx; jne gone
    c.op({0x41, 0xB8, 0x01, 0x00, 0x00, 0x00, 0x31, 0xC0});       // mov r8d,1; xor eax,eax
    c.op({0xF0, 0x44, 0x0F, 0xB1, 0x41, lock}).jump(0x74, taken);  // lock cmpxchg [rcx+lock],r8d; je taken
    c.op({0xF3, 0x90}).back(0xEB, again);                         // pause; jmp again
    c.here(taken).op({0x48, 0x39, 0x4A, 0x08}).jump(0x75, gone_held);
    c.leave().op({0x50}).go(rva + HELD);                          // push rax, as the title's first
    c.here(gone_held).op({0xC7, 0x41, lock, 0, 0, 0, 0});         // mov dword [rcx+lock],0
    c.here(gone).counted(UNSUBSCRIBED).leave().ret();
    stub(UNSUBSCRIBED, rva, old, c);
}

// The title's queue of what a frame's scene is made of: entries of 32 bytes,
// added with no look at the end, its cursor right behind the last of 47,500. A
// scene with more writes over the cursor, and what is rewritten from there is
// the title's other data. The queue is moved to memory of ours with room for
// eight times as many.
void scene_queue() {
    constexpr uint32_t AT = 0x940'bff0, LEN = 47'500 * 32, SITES = 30;
    // What reaches it from the pool before it: the field's place, its value;
    // the last seven take that distance off, for an entry's number.
    static constexpr uint32_t FIELDS[] = {
        0x10e0d36, 0x157d0, 0x10e0d3e, 0x157d0, 0x25f5512, 0x157d0, 0x25f551a, 0x157d0, 0x3d75901, 0x157d0,
        0x3d77276, 0x157d0, 0x547c0bf, 0x157d0, 0x220117e, 0x157e8, 0x266b929, 0x157e8, 0x547bff7, 0x157dc,
        0x266b8b4, uint32_t(-0x157d0), 0x3d771db, uint32_t(-0x157d0), 0x2200f32, uint32_t(-0x157d0),
        0x3d758c0, uint32_t(-0x157d0), 0x3d758ed, uint32_t(-0x157d0), 0x546c607, uint32_t(-0x157d0),
        0x547bf87, uint32_t(-0x157d0)};
    const vicious_loader_moved moved{.rva = AT, .len = LEN, .room = LEN * 8, .sites = SITES, .extra = nullptr,
                                     .extra_count = 0, .fields = FIELDS, .field_count = std::size(FIELDS) / 2,
                                     .taken_count = 7};
    uintptr_t home = 0;
    vicious_loader_move_error e{};
    g_queue = g_base + AT;
    if (const int32_t kind = vicious_loader_move_data(g_base, &moved, 1, &home, &e); kind != 0)
        hle::log(Level::Warn, TARGET,
                 std::format("guard: the scene's queue keeps its 47,500 places (kind {} at title+{:#x}, {} of {})", kind,
                             e.at, e.count, e.expected));
    else {
        g_queue = home;
        hle::log(Level::Info, TARGET, "guard: the scene's queue has room for 380,000 entries, the title's 47,500");
    }
}

void place_all() {
    size_t a, b;
    // The old world's objects destroyed one by one from a list: destroying
    // one can take others with it, and the title breaks at one that is gone.
    // (Out through the function's own end, with 0.)
    {
        Code c;
        c.op({0x84, 0xC0}).jump(0x74, a).ret();  // test al,al; je gone; ret
        c.here(a).counted(GONE_OBJECT).leave().op({0x31, 0xC0, 0x48, 0x83, 0xC4, 0x30, 0x5B, 0x5F, 0x5E}).ret();
        stub(GONE_OBJECT, 0x81'0bbe, {0x84, 0xc0, 0x75, 0x01, 0xcc}, c);
    }
    // A full element pool: back to where the function answers 0 for none.
    patch("a full element pool answers none", 0xc3'263b, {0x31, 0xff, 0xe9, 0xa6, 0, 0, 0, 0xcc, 0x31, 0xff},
          {0x31, 0xff, 0xe9, 0xa6, 0, 0, 0, 0xeb, 0xf7, 0xcc});
    // A flag set in an object of the object pool: none for no object.
    patch("a flag of no object", 0x43'b750, {0x88, 0x11, 0xc3, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc},
          {0x48, 0x85, 0xc9, 0x74, 0x02, 0x88, 0x11, 0xc3});
    // The frame watch's breakpoint, met when streaming has nothing to give
    // back: on to its next look, as with a debugger.
    patch("the frame watch's stop", 0x227'9daa, {0xcc, 0xeb, 0x94}, {0x90, 0xeb, 0x94});
    // The ground check after a teleport: the count is there, the list gone.
    {
        // (the title's jump behind goes by the flags this leaves: over the
        // list for a count of 0)
        Code c;
        c.op({0x0F, 0xB7, 0x5E, 0x1E, 0x66, 0x85, 0xDB}).jump(0x74, a);  // movzx ebx,[rsi+1Eh]; test bx,bx; je done
        c.op({0x48, 0x83, 0x3E, 0x00}).jump(0x75, b);                    // cmp qword [rsi],0; jne done
        c.counted(NO_CONTACTS, true).op({0x31, 0xDB});                    // xor ebx,ebx
        c.here(a).here(b).ret();
        stub(NO_CONTACTS, 0x33a'e923, {0x0f, 0xb7, 0x5e, 0x1e, 0x66, 0x85, 0xdb}, c);
    }
    // A pool's scan asks an entry for its bounds: an empty box (least above
    // most) for one without, which the scan passes over.
    {
        alignas(16) static constexpr float EMPTY[8] = {1, 1, 1, 1, -1, -1, -1, -1};
        Code c;
        c.op({0x48, 0x85, 0xC9}).jump(0x74, a).op({0x48, 0x8D, 0x41, 0x70}).ret();  // lea rax,[rcx+70h]
        c.here(a).counted(NO_BOUNDS).op({0x48, 0xB8}).address(reinterpret_cast<uintptr_t>(EMPTY)).ret();
        stub(NO_BOUNDS, 0x50e'7329, {0xe8, 0xe2, 0x02, 0, 0}, c);
    }
    // Two calls through an object's function table: none for no object or an
    // empty table.
    {
        Code c;
        c.op({0x48, 0x85, 0xC9}).jump(0x74, a).op({0x48, 0x8B, 0x01, 0x48, 0x85, 0xC0}).jump(0x74, b);  // mov rax,[rcx]
        c.op({0xBA, 0x01, 0, 0, 0, 0xFF, 0x20});  // mov edx,1; jmp [rax] (which returns behind the call)
        c.here(a).here(b).counted(NO_TABLE).ret();
        stub(NO_TABLE, 0x10'8234, {0x48, 0x8b, 0x01, 0xba, 0x01, 0, 0, 0, 0xff, 0x10}, c);
    }
    {
        Code c;
        c.op({0x48, 0x8B, 0x02, 0x48, 0x89, 0xD1, 0xBA, 0x01, 0, 0, 0});  // mov rax,[rdx]; mov rcx,rdx; mov edx,1
        c.op({0x48, 0x85, 0xC0}).jump(0x74, a).ret();
        c.here(a).counted(NO_TABLE).leave().ret();
        stub(NO_TABLE, 0x10'7d05, {0x48, 0x8b, 0x02, 0x48, 0x89, 0xd1, 0xba, 0x01, 0, 0, 0}, c);
    }
    // A descriptor unpacked (rcx, to rdx) that is not there: an empty one.
    {
        Code c;
        c.op({0x48, 0x85, 0xC9}).jump(0x74, a).op({0x44, 0x0F, 0xB6, 0x49, 0x08}).ret();  // movzx r9d,byte [rcx+8]
        c.here(a).counted(NO_DESCRIPTOR).leave().op({0x31, 0xC0, 0x48, 0x89, 0x02, 0x48, 0x89, 0x42, 0x08, 0x48, 0x89,
                                                     0x42, 0x18, 0x5B, 0x5F, 0x5E, 0x41, 0x5E, 0x41, 0x5F});
        c.ret();
        stub(NO_DESCRIPTOR, 0x10'8557, {0x44, 0x0f, 0xb6, 0x49, 0x08}, c);
    }
    // A queued job run by its object (r15, its lock at +10h): one whose object
    // was destroyed meanwhile has no function table of the title's, and its
    // lock is never free. On behind the job.
    {
        Code c;
        c.op({0x49, 0x8B, 0x07, 0x49, 0xBA}).address(g_base).op({0x4C, 0x29, 0xD0});  // mov rax,[r15]; sub rax,base
        c.op({0x48, 0x3D, 0x00, 0x00, 0x00, 0x0B}).jump(0x73, a).go(0x4b40);         // cmp rax,0B000000h; jae gone
        c.here(a).counted(GONE_JOB).leave().go(0x27'efc9);
        stub(GONE_JOB, 0x27'efac, {0xe8, 0x8f, 0x5b, 0xd8, 0xff}, c);
    }
    // The part of a skeleton something is attached to: one that is gone is the
    // title's own "attachment lost".
    {
        Code c;
        c.op({0x48, 0x85, 0xC0}).jump(0x74, a).op({0x48, 0x89, 0xC3, 0x48, 0x8B, 0x00, 0x31, 0xD2, 0x48, 0x89, 0xD9});
        c.op({0xFF, 0x60, 0x48});  // jmp [rax+48h] (which returns behind the call)
        c.here(a).counted(LOST_PART).leave().go(0x73'5bd8);
        stub(LOST_PART, 0x73'5a3b,
             {0x48, 0x89, 0xc3, 0x48, 0x8b, 0x00, 0x31, 0xd2, 0x48, 0x89, 0xd9, 0xff, 0x50, 0x48}, c);
    }
    // Two look-ups that go from group to group until one has an empty place:
    // in a table with none they never end. Back at the group they began with,
    // the key is not there, as with an empty place.
    {
        // (ecx the group, edx the groups less one, ebp the key's; r8 is free)
        Code c;
        c.jump(0x75, a);                                                     // jne not there
        c.op({0x44, 0x8D, 0x41, 0x01, 0x41, 0x31, 0xE8, 0x41, 0x21, 0xD0});  // lea r8d,[rcx+1]; xor r8d,ebp; and r8d,edx
        c.jump(0x74, b).op({0xFF, 0xC1}).leave().go(0x1'c607);               // jz round; inc ecx
        c.here(b).counted(FULL_TABLE, true).here(a).leave().go(0x1'c665);
        stub(FULL_TABLE, 0x1'c654, {0x75, 0x0f, 0xff, 0xc1, 0xeb, 0xad}, c);
    }
    {
        // (r10d the group, r8d the groups less one, edx the key, its group
        // from bit 7 on; r11 is free)
        Code c;
        c.op({0x41, 0xFF, 0xC2, 0x41, 0x89, 0xD3, 0x41, 0xC1, 0xEB, 0x07});  // inc r10d; mov r11d,edx; shr r11d,7
        c.op({0x45, 0x31, 0xD3, 0x45, 0x21, 0xC3});                          // xor r11d,r10d; and r11d,r8d
        c.jump(0x74, a).leave().go(0x73b1);
        c.here(a).counted(FULL_TABLE, true).leave().go(0x7404);
        stub(FULL_TABLE, 0x73fd, {0x41, 0xff, 0xc2, 0xeb, 0xaf}, c);
    }
    // A kind's byte at +0Eh of its record: FFh for a kind with none.
    said(0x56'eda6, NAMES[NO_KIND], place::call(g_base + 0x56'eda6, {0xe8, 0x75, 0xe4, 0x35, 0x02}, kind_of));
    // Two neighbouring ranges made one: the links of the one that goes are
    // followed only where they lead somewhere (FFFFh: nowhere).
    {
        Code c;
        c.op({0x45, 0x85, 0xDB}).jump(0x78, a);  // test r11d,r11d; js none
        c.op({0x45, 0x89, 0xDB, 0x4F, 0x8D, 0x1C, 0x9B, 0x66, 0x42, 0x89, 0x4C, 0x98, 0x02}).ret();
        c.here(a).counted(NO_LINK, true).ret();
        stub(NO_LINK, 0xad'5335, {0x45, 0x89, 0xdb, 0x4f, 0x8d, 0x1c, 0x9b, 0x66, 0x42, 0x89, 0x4c, 0x98, 0x02}, c);
    }
    {
        Code c;
        c.op({0x85, 0xD2}).jump(0x78, a);  // test edx,edx; js none
        c.op({0x89, 0xD2, 0x48, 0x8D, 0x14, 0x92, 0x66, 0x89, 0x4C, 0x90, 0x06}).ret();
        c.here(a).counted(NO_LINK, true).ret();
        stub(NO_LINK, 0xad'5352, {0x89, 0xd2, 0x48, 0x8d, 0x14, 0x92, 0x66, 0x89, 0x4c, 0x90, 0x06}, c);
    }
    {
        Code c;
        c.op({0x4D, 0x89, 0xC8, 0x85, 0xC9}).jump(0x78, a);  // mov r8,r9; test ecx,ecx; js none
        c.op({0x89, 0xC9, 0x48, 0x8D, 0x0C, 0x89, 0x66, 0x89, 0x14, 0x88}).ret();
        c.here(a).counted(NO_LINK, true).ret();
        stub(NO_LINK, 0xad'5387, {0x89, 0xc9, 0x4d, 0x89, 0xc8, 0x48, 0x8d, 0x0c, 0x89, 0x66, 0x89, 0x14, 0x88}, c);
    }
    said(0xa7'c3ee, NAMES[NO_WAIT_SLOT], place::call(g_base + 0xa7'c3ee, {0xe8, 0x8d, 0x9d, 0x58, 0xff}, lock_slowly));
    // "Is this model loaded" for no model: no. (The title looks 16 GB past its
    // table then.)
    patch("no model is not a loaded one", 0x4e6'85c1, {0xb8, 0xff, 0xff, 0xff, 0xff, 0xeb, 0xae},
          {0x31, 0xdb, 0xeb, 0xce, 0xcc, 0xcc, 0xcc});
    // The places for textures' finer levels on their way in, a count of the
    // title's own plus 4,096: all its 16-bit numbers allow (1 MB), as heavy
    // streaming on a small card runs out of them and stops the game.
    patch("places for textures' finer levels", 0x1d4'b850, {0xb9, 0x00, 0x10, 0x00, 0x00, 0x03, 0x48, 0x0c},
          {0xb9, 0xf0, 0xff, 0x00, 0x00, 0x90, 0x90, 0x90});
    lookup(NO_MODEL, 0x62'5698, {0xe8, 0xe3, 0x0b, 0x8d, 0x04}, &model_of);
    lookup(LEAVING, 0x24a'5ee9, {0xe8, 0x62, 0x32, 0x9b, 0x02}, &person_of);
    lookup(LEAVING, 0x236'3d47, {0xe8, 0xf4, 0x25, 0xa5, 0x02}, &vehicle_of);
    lookup(LEAVING, 0x236'3d81, {0xe8, 0xba, 0x25, 0xa5, 0x02}, &vehicle_of);
    unsubscribe(0x507'f850, 0x4C, {0x50, 0x41, 0xb8, 0x01, 0, 0, 0});
    unsubscribe(0x540'25c0, 0x7C, {0x50, 0x41, 0xb8, 0x01, 0, 0, 0});
}

#ifdef VICIOUS_DIAGNOSTICS
// How full the title's 24 pools of records for the card get (a byte for each
// record, bit 0 while it is in use), looked at every 100 ms and said every 30
// s for those past half.
void counts() {
    std::array<uint32_t, 24> most{};
    for (uint32_t turn = 1;; turn++) {
        Sleep(100);
        std::string said;
        for (uint32_t i = 0; i < most.size(); i++) {
            const uint64_t pool = reinterpret_cast<const volatile uint64_t*>(g_base + 0x8F2'3608)[i];
            if (pool < 0x1'0000) continue;
            const auto* const used = *reinterpret_cast<const volatile uint8_t* const volatile*>(pool);
            const auto* const of = reinterpret_cast<const volatile uint32_t*>(pool + 0x20);  // a record's bytes, how many
            const uint32_t room = of[1];
            if (!used || room == 0 || room > 0x2'0000) continue;
            uint32_t n = 0;
            for (uint32_t r = 0; r < room; r++) n += used[r] & 1u;
            most[i] = std::max(most[i], n);
            if (most[i] > room / 2) said += std::format(" {} ({} bytes): {} of {},", i, uint32_t(of[0]), most[i], room);
        }
        if (turn % 300 == 0)
            hle::log(Level::Info, TARGET, "record pools for the card, most in use at once, those past half:" + (said.empty() ? " none" : said));
    }
}
#endif

// Says what stepped in, looked at every ten seconds.
void lines() {
    SetThreadDescription(GetCurrentThread(), L"vicious title guards");
    std::array<uint32_t, GUARDS> then{};
    for (;;) {
        Sleep(10'000);
        for (size_t g = 0; g < GUARDS; g++) {
            const uint32_t now = g_times[g].load(std::memory_order_relaxed);
            if (now == then[g]) continue;
            then[g] = now;
            hle::log(Level::Warn, TARGET, std::format("guard: {}: passed over {} times so far", NAMES[g], now));
        }
    }
}

}  // namespace

void install(std::string_view hash, uintptr_t base) {
    if (!place::known_build(hash))
        return hle::log(Level::Warn, TARGET, "guards: not this build's addresses; none placed");
    g_base = base;
    scene_queue();
    place_all();
    std::thread(lines).detach();
#ifdef VICIOUS_DIAGNOSTICS
    std::thread(counts).detach();
#endif
}

}  // namespace vicious::app::titleguards
