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
#include <cstring>
#include <format>
#include <initializer_list>
#include <mutex>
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
                      FULL_TABLE, NO_KIND, NO_LINK, NO_WAIT_SLOT, NOT_THIS_FRAME, BROKEN_OFF,
                      NO_HEIGHT, MANY_POINTS, BODY_GONE, NO_EVENT, NO_JOB, NO_RECORDS, GUARDS };
constexpr std::array<const char*, GUARDS> NAMES = {
    "an object of the old world already gone", "a ground check with contacts counted and none there",
    "a pool's entry without bounds",           "an object with no function table",
    "a descriptor that is not there",          "a model that is not known",
    "a person or vehicle already leaving",     "a subscriber let go by its list meanwhile",
    "a queued job whose object is gone",      "a part something is attached to that is gone",
    "a key looked for in a table with no empty place", "a kind that is in no table",
    "a merge of ranges along an empty link",  "a lock with no free place to wait at",
    "an object this frame's list does not hold", "a piece broken off something that is gone",
    "a person's legs with no ground height yet",  "a car with more points to measure than there is room for",
    "a fast body that is gone", "every event of the title in use at once",
    "more jobs waiting than the title has places for",
    "a draw whose set of records is empty"};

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
        short_ = short_ && code_.size() - from <= 0x7F;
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
    // Whether every jump reaches its place.
    bool reaches() const { return short_; }

private:
    bool short_ = true;
    std::vector<uint8_t> code_;
};

void said(uintptr_t rva, const char* what, const std::string& why) {
    if (why.empty())
        hle::log(Level::Debug, TARGET, std::format("guard: title+{:#x} ({})", rva, what));
    else
        hle::log(Level::Warn, TARGET, std::format("guard: title+{:#x} ({}) not placed: {}", rva, what, why));
}

void stub(Guard g, uintptr_t rva, std::initializer_list<uint8_t> old, const Code& code) {
    said(rva, NAMES[g], code.reaches() ? place::stub(g_base + rva, {old.begin(), old.size()}, code.bytes())
                                       : std::string("a jump of its own is too long"));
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

// The object pool: records of 3,248 bytes in 64 KB pages, each page there from
// the first record in it on. A record's number is given out before its pages
// are there, and another thread that goes over all numbers given out reads the
// record in between. So the title's own hold on a record's pages is taken once
// for each when the pool is made: every page is there from then on, all zeros,
// and the pool's end lets them go. Left as it is where the pages the title has
// for its pools would run short by that.
struct Pool {
    uint8_t* records;
    uint32_t size, count;
    uint64_t other;
    // One count of holds a page, behind one for the pool; null: one block of memory.
    std::atomic<uint16_t>* holds;
};
void object_pool_made(Pool* pool, uint32_t count, uint32_t size) {
    constexpr uintptr_t MAKE = 0x16c'be00, HOLD = 0x4'c030, PAGES_FREE = 0x71b'63d8;
    constexpr uint64_t PAGE = 0x1'0000;
    reinterpret_cast<void (*)(Pool*, uint32_t, uint32_t)>(g_base + MAKE)(pool, count, size);
    if (!pool->holds) return;
    const uint64_t pages = (uint64_t(pool->count) * pool->size + PAGE - 1) / PAGE;
    const uint64_t free = *reinterpret_cast<const volatile uint64_t*>(g_base + PAGES_FREE);
    const bool room = free >= 4 * pages;
    if (room)
        for (uint32_t i = 0; i < pool->count; i++)
            reinterpret_cast<void (*)(Pool*, uint8_t*)>(g_base + HOLD)(pool, pool->records + size_t(i) * pool->size);
    hle::log(room ? Level::Info : Level::Warn, TARGET,
             std::format("guard: the object pool's {} records of {} bytes: its {} pages {} ({} free for pools)", pool->count,
                         pool->size, pages, room ? "are held from the start" : "come with their first record", free));
}

// The end of a session, before the scripts' own pools go: one collection leaves alive what is reached from an
// object whose finalizer runs in it, and the queue of script calls still to come holds more. A pool that is not
// empty then stops the game. The queue is emptied and the collection run until it finds nothing, as at the
// title's other ends.
void scripts_collected() {
    constexpr uint32_t MOST = 64;
    reinterpret_cast<void (*)()>(g_base + 0x67'1f60)();
    uint32_t turns = 1;
    while (reinterpret_cast<uint8_t (*)()>(g_base + 0x404'6c20)() && turns < MOST) turns++;
    hle::log(turns == MOST ? Level::Warn : Level::Debug, TARGET,
             std::format("guard: the scripts' objects at a session's end: collected {} times{}", turns,
                         turns == MOST ? ", and there were still some" : ""));
}

// Whether all of these are the title's bytes: for a change of several places that is whole or not at all.
struct Bytes {
    uintptr_t rva;
    std::vector<uint8_t> old;
};
bool all_there(const char* what, const std::vector<Bytes>& places) {
    for (const Bytes& p : places)
        if (!place::same(g_base + p.rva, p.old)) {
            said(p.rva, what, "other bytes there; none of its places changed");
            return false;
        }
    return true;
}

// The world cleared while people of the crowd are made. A place of the crowd's pool is marked as in use when it
// is taken, long before it is filled; the job that clears the world goes over all places in use and may read one
// in between. The mark is set last now, behind everything else, and the clearing waits for the crowd's job (its
// node of the frame's graph lies on the stack of the function that makes the graph, from title+2E1DB5Fh on).
void world_clearing() {
    constexpr const char* WHAT = "the world cleared while the crowd is made";
    if (!all_there(WHAT, {{0xe5'0f92, {0x8b, 0x41, 0x30, 0x4c, 0x8b, 0x41, 0x28, 0x43, 0x09, 0x04, 0x88}},
                          {0xe5'1040, {0xe8, 0xbb, 0x2e, 0x05, 0x04}},
                          {0x4ea'3f00, {0x48, 0x89, 0x11, 0xc3}},
                          {0x2e1'db5f, {0x4c, 0x89, 0x64, 0x24, 0x50, 0xe8, 0x67, 0x54, 0xae, 0xfe}},
                          {0x2e1'dd38, {0xe8, 0xb3, 0xe4, 0x4c, 0xfe}}}))
        return;
    const auto put = [&](uintptr_t rva, std::initializer_list<uint8_t> old, const Code& c) {
        const std::string why = place::stub(g_base + rva, {old.begin(), old.size()}, c.bytes());
        said(rva, WHAT, why);
        return why.empty();
    };
    {
        // (rcx where the place's number goes, rdx the number)
        Code c;
        c.op({0x48, 0x89, 0x11, 0x48, 0xB8}).address(g_base + 0xa04'ec10);  // mov [rcx],rdx; mov rax,&pool
        c.op({0x48, 0x8B, 0x00, 0x44, 0x8B, 0x40, 0x30});                   // mov rax,[rax]; mov r8d,[rax+30h]
        c.op({0x48, 0x8B, 0x40, 0x28, 0xF0, 0x44, 0x09, 0x04, 0x90}).ret();  // mov rax,[rax+28h]; lock or [rax+rdx*4],r8d
        if (!put(0xe5'1040, {0xe8, 0xbb, 0x2e, 0x05, 0x04}, c)) return;
    }
    patch(WHAT, 0xe5'0f92, {0x8b, 0x41, 0x30, 0x4c, 0x8b, 0x41, 0x28, 0x43, 0x09, 0x04, 0x88},
          {0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90});
    {
        // (the title's stack one address further here, then 28h for the call)
        Code c;
        c.op({0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x8C, 0x24, 0x80, 0, 0, 0});  // sub rsp,28h; mov rcx,[rsp+80h]
        c.op({0xBA, 0x01, 0, 0, 0, 0x48, 0xB8}).address(g_base + 0x190'2fd0);   // mov edx,1; mov rax,"waits for"
        c.op({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x28}).go(0x12e'c1f0);              // call rax; add rsp,28h; the node in hand
        put(0x2e1'dd38, {0xe8, 0xb3, 0xe4, 0x4c, 0xfe}, c);
    }
}

// Whether a task may be destroyed at once: one byte of the title's, 0 while tasks run on several threads, set and
// cleared by four parts of the frame of which only one counts who still needs it at 0. One of them done sets it
// to 1 while another still runs, and a task is destroyed in the middle of its own update. All four take a hold
// here now, and the byte is 1 only while none is held.
class TaskHolds {
public:
    void counted(int by) { set([&] { counted_ = by > 0 || counted_ > 0 ? counted_ + by : 0; }); }
    void people(int by) { set([&] { people_ = by > 0 || people_ > 0 ? people_ + by : 0; }); }
    void scope(int by) { set([&] { scope_ = by > 0 || scope_ > 0 ? scope_ + by : 0; }); }
    // The simulation's graph: held while it runs (bit 0) in a part that wants it (bit 1).
    void graph(uint8_t* graph, uint32_t flags) {
        set([&] {
            graph_ = (flags & 3) == 3;
            std::atomic_ref(*reinterpret_cast<uint32_t*>(graph + 0x480)).store(flags, std::memory_order_release);
        });
    }

private:
    template <class F>
    void set(F&& change) {
        const std::lock_guard one(lock_);
        change();
        // (the title's own count of the first, which others read)
        std::atomic_ref(*reinterpret_cast<uint32_t*>(g_base + 0x712'77d8)).store(counted_, std::memory_order_release);
        std::atomic_ref(*reinterpret_cast<uint8_t*>(g_base + 0x6c6'fa55))
            .store(!counted_ && !people_ && !scope_ && !graph_, std::memory_order_release);
    }
    std::mutex lock_;
    uint32_t counted_ = 0, people_ = 0, scope_ = 0;
    bool graph_ = false;
};
TaskHolds g_tasks;
void tasks_counted() { g_tasks.counted(1); }
void tasks_uncounted() { g_tasks.counted(-1); }
void people_begin(uint8_t) { g_tasks.people(1); }
void people_end(uint8_t) { g_tasks.people(-1); }
void scope_begin(uint8_t) { g_tasks.scope(1); }
void scope_end(uint8_t) { g_tasks.scope(-1); }
void graph_flags(uint8_t* graph, uint32_t flags) { g_tasks.graph(graph, flags); }

void task_holds() {
    constexpr const char* WHAT = "tasks destroyed at once only when no part still runs them";
    // The functions that become ours, whole, and the calls.
    struct Whole {
        uintptr_t rva;
        std::vector<uint8_t> old;
        uintptr_t ours;
    };
    const std::array whole{
        Whole{0x51e'e600, {0xb8, 0x01, 0, 0, 0, 0xf0, 0x0f, 0xc1, 0x05, 0xcb, 0x91, 0xf3, 0x01, 0x85, 0xc0, 0x74, 0x01, 0xc3, 0x31,
                           0xc9, 0xe9, 0x07, 0, 0, 0}, reinterpret_cast<uintptr_t>(&tasks_counted)},
        Whole{0x509'8920, {0xf0, 0xff, 0x0d, 0xb1, 0xee, 0x08, 0x02, 0x74, 0x01, 0xc3, 0xb1, 0x01, 0xe9, 0xef, 0x5c, 0x15, 0x00},
              reinterpret_cast<uintptr_t>(&tasks_uncounted)},
        Whole{0x20a'6230, {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x48, 0x89, 0xcf, 0x8b, 0x89, 0x80, 0x04, 0, 0, 0x89, 0xd6, 0x83,
                           0xe1, 0x02, 0xd1, 0xe9, 0x40, 0xf6, 0xc6, 0x02, 0x0f, 0x94, 0xc0, 0x30, 0xc8, 0x75, 0x05, 0xe8, 0xca,
                           0x83, 0x14, 0x03, 0x89, 0xb7, 0x80, 0x04, 0, 0, 0x48, 0x83, 0xc4, 0x28, 0x5f, 0x5e, 0xc3},
              reinterpret_cast<uintptr_t>(&graph_flags)}};
    std::vector<Bytes> places{{0x9'36df, {0xe8, 0x3c, 0xaf, 0x15, 0x05}},
                              {0x9'3846, {0x75, 0x0c, 0x31, 0xc9, 0x48, 0x83, 0xc4, 0x30, 0x5e, 0xe9, 0xcc, 0xad, 0x15, 0x05}},
                              {0x5ba'6ed7, {0x40, 0x8a, 0x2d, 0x77, 0x8b, 0x0c, 0x01}},
                              {0x5ba'6ee6, {0xe8, 0x35, 0x77, 0x64, 0xff}},
                              {0x5ba'6f7f, {0xe8, 0x9c, 0x76, 0x64, 0xff}},
                              {0x51e'e620, {0x88, 0x0d, 0x2f, 0x14, 0xa8, 0x01, 0xc3}}};
    for (const Whole& w : whole) places.push_back({w.rva, w.old});
    if (!all_there(WHAT, places)) return;
    const auto say = [&](uintptr_t rva, const std::string& why) { said(rva, WHAT, why); };
    for (const Whole& w : whole) {
        // jmp [rip]; the address; the rest stays as breakpoints
        std::vector<uint8_t> now(w.old.size(), 0xCC);
        const uint8_t jump[6] = {0xFF, 0x25, 0, 0, 0, 0};
        std::copy(jump, jump + 6, now.begin());
        for (int k = 0; k < 8; k++) now[6 + k] = uint8_t(w.ours >> (8 * k));
        say(w.rva, place::patch(g_base + w.rva, w.old, now));
    }
    say(0x9'36df, place::call(g_base + 0x9'36df, {0xe8, 0x3c, 0xaf, 0x15, 0x05}, &people_end));
    // (the way in of the people's part ends in a jump: a call and a return in its place, one byte longer, for which
    // the look at the byte goes)
    {
        Code c;
        c.leave().op({0x48, 0x83, 0xC4, 0x30, 0x5E, 0xFF, 0x25, 0, 0, 0, 0}).address(reinterpret_cast<uintptr_t>(&people_begin));
        say(0x9'3846, place::stub(g_base + 0x9'3846,
                                  std::vector<uint8_t>{0x75, 0x0c, 0x31, 0xc9, 0x48, 0x83, 0xc4, 0x30, 0x5e, 0xe9, 0xcc, 0xad, 0x15, 0x05},
                                  c.bytes()));
    }
    say(0x5ba'6ed7, place::patch(g_base + 0x5ba'6ed7, std::array<uint8_t, 7>{0x40, 0x8a, 0x2d, 0x77, 0x8b, 0x0c, 0x01},
                                 std::array<uint8_t, 7>{0x40, 0xb5, 0x01, 0x90, 0x90, 0x90, 0x90}));
    say(0x5ba'6ee6, place::call(g_base + 0x5ba'6ee6, {0xe8, 0x35, 0x77, 0x64, 0xff}, &scope_begin));
    say(0x5ba'6f7f, place::call(g_base + 0x5ba'6f7f, {0xe8, 0x9c, 0x76, 0x64, 0xff}, &scope_end));
}

// Hair and cloth: a person's list of what their hair and clothes knock against is laid out anew while a table of
// which of them touch still tells of the old one. The table is marked (bit 40h of the byte at +204h of the owner)
// wherever the list changes, and made again when it is next looked at, not only where the title remembers to.
void hair_and_cloth() {
    constexpr const char* WHAT = "what hair and cloth knock against";
    constexpr uintptr_t AGAIN[] = {0x2b9'9e99, 0x2b9'9f32, 0x2b9'9fb5, 0x2b9'a035}, SKIPS[] = {0x60'46e2, 0x86'95c3, 0x42a'8061, 0x42a'8247};
    std::vector<Bytes> places{{0x4f0'1507, {0x8b, 0x59, 0x78, 0x4c, 0x8b, 0xb1, 0x80, 0, 0, 0, 0x4c, 0x89, 0xc6, 0x48, 0x89, 0xd7}},
                              {0x1fc'9847, {0x48, 0x89, 0x5f, 0x08, 0x89, 0x37}},
                              {0x1d3'db0b, {0x48, 0x89, 0x47, 0x08, 0x89, 0x37}},
                              {0x509'0b80, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xec, 0x78}}};
    for (const uintptr_t at : AGAIN) places.push_back({at, {0x48, 0x8b, 0x47, 0x08, 0x4c, 0x8b, 0x78, 0x40}});
    for (const uintptr_t at : SKIPS) places.push_back({at, {0x74, 0x07}});
    if (!all_there(WHAT, places)) return;
    size_t a;
    // Looked at (rcx the owner, rdx and r8 what is asked): made again first where it is marked.
    {
        Code c;
        c.leave().op({0x4C, 0x89, 0xC6, 0x48, 0x89, 0xD7});                              // mov rsi,r8; mov rdi,rdx
        c.op({0xF6, 0x81, 0x04, 0x02, 0, 0, 0x40}).jump(0x75, a);                        // test byte [rcx+204h],40h; jne marked
        const size_t made = c.at();
        c.op({0x8B, 0x59, 0x78, 0x4C, 0x8B, 0xB1, 0x80, 0, 0, 0}).go(0x4f0'1517);        // as the title
        size_t alone;
        c.here(a).op({0x48, 0x89, 0xCB, 0x48, 0x8B, 0x83, 0xE8, 0, 0, 0, 0x48, 0x85, 0xC0});  // mov rbx,rcx; mov rax,[rbx+0E8h]
        c.jump(0x74, alone).op({0x48, 0x05, 0xC8, 0, 0, 0}).here(alone);                 // its child's list, or none
        c.op({0x48, 0x8D, 0x4B, 0x68, 0x48, 0x8D, 0x93, 0x88, 0, 0, 0});                 // lea rcx,[rbx+68h]; lea rdx,[rbx+88h]
        c.op({0x4C, 0x8D, 0x83, 0x98, 0, 0, 0, 0x4C, 0x8D, 0x8B, 0xA8, 0, 0, 0});        // lea r8,[rbx+98h]; lea r9,[rbx+0A8h]
        c.op({0x4C, 0x8D, 0x93, 0xC8, 0, 0, 0, 0x48, 0x83, 0xEC, 0x30});                 // lea r10,[rbx+0C8h]; sub rsp,30h
        c.op({0x4C, 0x89, 0x54, 0x24, 0x20, 0x48, 0x89, 0x44, 0x24, 0x28});              // the fifth and the sixth
        c.op({0x48, 0xB8}).address(g_base + 0x509'0b80).op({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x30});
        c.op({0x80, 0xA3, 0x04, 0x02, 0, 0, 0xBF, 0x48, 0x89, 0xD9}).back(0xEB, made);   // the mark off; mov rcx,rbx
        said(0x4f0'1507, WHAT, place::stub(g_base + 0x4f0'1507, places[0].old, c.bytes()));
    }
    // The list's memory another (rdi the list, +0C8h of its owner): the owner marked, and the owner's own.
    {
        Code c;
        c.op({0x48, 0x89, 0x5F, 0x08, 0x89, 0x37, 0x80, 0x8F, 0x3C, 0x01, 0, 0, 0x40});  // as the title; or byte [rdi+13Ch],40h
        c.op({0x48, 0x8B, 0x4F, 0x28, 0x48, 0x85, 0xC9}).jump(0x74, a);                  // mov rcx,[rdi+28h]; none?
        c.op({0x80, 0x89, 0x04, 0x02, 0, 0, 0x40}).here(a).ret();                        // or byte [rcx+204h],40h
        said(0x1fc'9847, WHAT, place::stub(g_base + 0x1fc'9847, places[1].old, c.bytes()));
    }
    // The same for the pieces of cloth (rdi their list, +98h of the owner).
    {
        Code c;
        c.op({0x48, 0x89, 0x47, 0x08, 0x89, 0x37, 0x80, 0x8F, 0x6C, 0x01, 0, 0, 0x40}).ret();
        said(0x1d3'db0b, WHAT, place::stub(g_base + 0x1d3'db0b, places[2].old, c.bytes()));
    }
    // Where a list is filled (r15 the owner, read again by the title though it is there): marked.
    for (const uintptr_t at : AGAIN)
        patch(WHAT, at, {0x48, 0x8b, 0x47, 0x08, 0x4c, 0x8b, 0x78, 0x40}, {0x41, 0x80, 0x8f, 0x04, 0x02, 0, 0, 0x40});
    // And where the title marks only an owner that has something: always.
    for (const uintptr_t at : SKIPS) patch(WHAT, at, {0x74, 0x07}, {0x90, 0x90});
}

// A bone of a skeleton by its number, and where it lies in the list of all bones: the bones are in up to 48 groups
// (from +18h on, their number at +14h), each with its own count, and the title goes through them with no look at
// the end or at a group that is not there. Null: the bone is in none.
const uint8_t* bone_of(const uint8_t* skeleton, int32_t bone, uint32_t* place) {
    constexpr uint32_t GROUPS = 48;
    constexpr size_t BONE = 80;
    const auto read = [](const uint8_t* at, auto& value) { std::memcpy(&value, at, sizeof value); };
    *place = 0;
    if (!skeleton || bone < 0) return nullptr;
    uint32_t groups, before = 0;
    read(skeleton + 0x14, groups);
    for (uint32_t g = 0; g < groups && g < GROUPS; g++) {
        const uint8_t *group, *bones;
        read(skeleton + 0x18 + 8 * size_t(g), group);
        if (!group) return nullptr;
        uint16_t count, own;
        read(group + 0x6C, count);
        if (uint32_t(bone) < before + count) {
            read(group + 0x28, bones);
            if (!bones) return nullptr;
            const uint8_t* const found = bones + (uint32_t(bone) - before) * BONE;
            read(found + 0x4E, own);
            *place = own + before;
            return found;
        }
        before += count;
    }
    return nullptr;
}

// Pieces broken off a thing set to follow it: the thing or the piece may be gone, or have no skeleton (any more).
// The title then goes on with the next piece, as it does for one that has nothing to follow.
void broken_pieces() {
    constexpr uintptr_t NEXT = 0x131'ab2a;
    size_t a, b;
    {
        // (rcx the thing, the piece at the title's [rsp+80h]; its stack is one address further here)
        Code c;
        c.op({0x48, 0x85, 0xC9}).jump(0x74, a);                                                  // test rcx,rcx; je gone
        c.op({0x48, 0x83, 0xBC, 0x24, 0x88, 0, 0, 0, 0}).jump(0x74, b);                          // cmp qword [rsp+88h],0; je gone
        c.op({0x48, 0x8B, 0x44, 0x24, 0x70, 0x48, 0x89, 0x8C, 0x24, 0x80, 0, 0, 0}).ret();       // mov rax,[rsp+70h]; mov [rsp+80h],rcx
        c.here(a).here(b).counted(BROKEN_OFF).leave().go(NEXT);
        stub(BROKEN_OFF, 0x131'a8b8, {0x48, 0x8b, 0x44, 0x24, 0x68, 0x48, 0x89, 0x4c, 0x24, 0x78}, c);
    }
    {
        // (the title's look-up, its arguments as they are)
        Code c;
        c.op({0x48, 0x83, 0xEC, 0x28, 0x48, 0xB8}).address(reinterpret_cast<uintptr_t>(&bone_of));
        c.op({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x28, 0x48, 0x85, 0xC0}).jump(0x74, a);              // call; test rax,rax; je none
        c.op({0x8B, 0x48, 0x1C}).ret();                                                          // mov ecx,[rax+1Ch]
        c.here(a).counted(BROKEN_OFF).leave().go(NEXT);
        stub(BROKEN_OFF, 0x131'a8fa, {0xe8, 0x91, 0x67, 0xa8, 0x03, 0x8b, 0x48, 0x1c}, c);
    }
    {
        // (rax the piece's skeleton)
        Code c;
        c.op({0x48, 0x85, 0xC0}).jump(0x74, a);
        c.op({0x44, 0x8B, 0x84, 0x24, 0x80, 0, 0, 0, 0x48, 0x89, 0xC1}).ret();                   // mov r8d,[rsp+80h]; mov rcx,rax
        c.here(a).counted(BROKEN_OFF).leave().go(NEXT);
        stub(BROKEN_OFF, 0x131'a930, {0x44, 0x8b, 0x44, 0x24, 0x78, 0x48, 0x89, 0xc1}, c);
    }
}

// A draw that is written down keeps the set of records it is drawn with, and gives it back when it is thrown away.
// Both read through the set without a look; one that is empty counts as none, which what comes behind them takes.
void record_sets() {
    size_t a;
    {
        Code c;
        c.op({0x49, 0x8B, 0x46, 0x30, 0x31, 0xC9, 0x48, 0x85, 0xC0}).jump(0x74, a);  // mov rax,[r14+30h]; xor ecx,ecx
        c.op({0x48, 0x8B, 0x48, 0x10}).ret();                                        // mov rcx,[rax+10h]
        c.here(a).counted(NO_RECORDS).ret();
        stub(NO_RECORDS, 0x4e4'e055, {0x49, 0x8b, 0x46, 0x30, 0x48, 0x8b, 0x48, 0x10}, c);
    }
    {
        Code c;
        c.op({0x48, 0x8B, 0x41, 0x28, 0x31, 0xC9, 0x48, 0x85, 0xC0}).jump(0x74, a);  // mov rax,[rcx+28h]; xor ecx,ecx
        c.op({0x48, 0x8B, 0x48, 0x30}).ret();                                        // mov rcx,[rax+30h]
        c.here(a).counted(NO_RECORDS).ret();
        stub(NO_RECORDS, 0x4dd'1cc1, {0x48, 0x8b, 0x41, 0x28, 0x48, 0x8b, 0x48, 0x30}, c);
    }
}

// A person's legs and feet set to the ground: the height under them is read through a pointer (+928h of their
// state) that is not there yet, or not any more, while the person is made or goes. Where the title asks whether
// there is a state at all it is asked too, and the title goes the way it has for none; where it reads the height
// the height is 0 then.
void leg_heights() {
    // cmp qword [rsi or rdi+8],0; je without
    const auto asked = [](uintptr_t rva, std::initializer_list<uint8_t> old, uint8_t from, uintptr_t without) {
        size_t a, b;
        Code c;
        c.op({0x48, 0x8B, from, 0x08, 0x48, 0x85, 0xC0}).jump(0x74, a);          // mov rax,[r+8]; test rax,rax; je
        c.op({0x48, 0x83, 0xB8, 0x28, 0x09, 0, 0, 0}).jump(0x74, b).ret();       // cmp qword [rax+928h],0; je
        c.here(b).counted(NO_HEIGHT).here(a).leave().go(without);
        stub(NO_HEIGHT, rva, old, c);
    };
    asked(0x202'15c5, {0x48, 0x83, 0x7e, 0x08, 0, 0x0f, 0x84, 0x0d, 0x01, 0, 0}, 0x46, 0x202'16dd);
    asked(0x340'a363, {0x48, 0x83, 0x7f, 0x08, 0, 0x74, 0x1c}, 0x47, 0x340'a386);
    asked(0xd'6243, {0x48, 0x83, 0x7e, 0x08, 0, 0x74, 0x18}, 0x46, 0xd'6262);
    asked(0xd'16ff, {0x48, 0x83, 0x7f, 0x08, 0, 0x74, 0x19}, 0x47, 0xd'171f);
    size_t a, b;
    {
        Code c;
        c.op({0x4D, 0x85, 0xF6, 0x0F, 0x94, 0xC1, 0x08, 0xC1}).jump(0x75, a);    // as the title
        c.op({0x49, 0x83, 0xBE, 0x28, 0x09, 0, 0, 0}).jump(0x74, b).ret();       // cmp qword [r14+928h],0; je
        c.here(b).counted(NO_HEIGHT, true).here(a).leave().go(0xc'aa93);
        stub(NO_HEIGHT, 0xc'aa2a, {0x4d, 0x85, 0xf6, 0x0f, 0x94, 0xc1, 0x08, 0xc1, 0x75, 0x5f}, c);
    }
    // The height read: `first` the title's instruction between, `with` the one that reads it, `none` the same for 0.
    const auto read = [](uintptr_t rva, std::initializer_list<uint8_t> old, std::initializer_list<uint8_t> first,
                         std::initializer_list<uint8_t> with, std::initializer_list<uint8_t> none) {
        size_t a;
        Code c;
        c.op({0x48, 0x8B, 0x80, 0x28, 0x09, 0, 0}).op(first).op({0x48, 0x85, 0xC0}).jump(0x74, a).op(with).ret();
        c.here(a).counted(NO_HEIGHT, true).op(none).ret();
        stub(NO_HEIGHT, rva, old, c);
    };
    // (vfmsub213ss xmm1,xmm6 or xmm7,xmm0; then vaddss xmm0,xmm1,the height)
    read(0x202'1659, {0x48, 0x8b, 0x80, 0x28, 0x09, 0, 0, 0xc4, 0xe2, 0x49, 0xab, 0xc8, 0xc5, 0xf2, 0x58, 0x40, 0x28},
         {0xC4, 0xE2, 0x49, 0xAB, 0xC8}, {0xC5, 0xF2, 0x58, 0x40, 0x28}, {0xC5, 0xF8, 0x28, 0xC1});
    read(0xd'644c, {0x48, 0x8b, 0x80, 0x28, 0x09, 0, 0, 0xc4, 0xe2, 0x41, 0xab, 0xc8, 0xc5, 0xf2, 0x58, 0x40, 0x28},
         {0xC4, 0xE2, 0x41, 0xAB, 0xC8}, {0xC5, 0xF2, 0x58, 0x40, 0x28}, {0xC5, 0xF8, 0x28, 0xC1});
    // (into xmm11 and xmm10)
    read(0x340'a482, {0x48, 0x8b, 0x80, 0x28, 0x09, 0, 0, 0xc5, 0x7a, 0x10, 0x58, 0x28}, {}, {0xC5, 0x7A, 0x10, 0x58, 0x28},
         {0xC4, 0x41, 0x20, 0x57, 0xDB});
    read(0xd'181c, {0x48, 0x8b, 0x80, 0x28, 0x09, 0, 0, 0xc5, 0x7a, 0x10, 0x50, 0x28}, {}, {0xC5, 0x7A, 0x10, 0x50, 0x28},
         {0xC4, 0x41, 0x28, 0x57, 0xD2});
    {
        // (rax the pointer, xmm0 a place, xmm7 the place less the height in its third number)
        Code c;
        c.op({0x49, 0x8B, 0x86, 0x28, 0x09, 0, 0, 0xC5, 0xF8, 0x59, 0xC6});      // as the title
        c.op({0x48, 0x85, 0xC0}).jump(0x74, a).ret();
        c.here(a).counted(NO_HEIGHT).leave().op({0xC5, 0xF8, 0x28, 0xF8, 0xC5, 0xF8, 0x28, 0xC8}).go(0xc'aa91);
        stub(NO_HEIGHT, 0xc'aa76, {0x49, 0x8b, 0x86, 0x28, 0x09, 0, 0, 0xc5, 0xf8, 0x59, 0xc6}, c);
    }
    {
        // (the height added to a place that then goes into xmm7: left as it is)
        Code c;
        c.op({0x48, 0x85, 0xC0}).jump(0x74, a);                                  // test rax,rax; je none
        c.op({0x48, 0x8B, 0x80, 0x28, 0x09, 0, 0, 0x48, 0x85, 0xC0}).jump(0x74, b);
        c.op({0xC5, 0xC1, 0xC6, 0xC7, 0x01, 0xC5, 0xFA, 0x58, 0x40, 0x28}).ret();
        c.here(a).here(b).counted(NO_HEIGHT).leave().go(0x202'6fe9);
        stub(NO_HEIGHT, 0x202'6fd2,
             {0x48, 0x8b, 0x80, 0x28, 0x09, 0, 0, 0xc5, 0xc1, 0xc6, 0xc7, 0x01, 0xc5, 0xfa, 0x58, 0x40, 0x28}, c);
    }
}

// A car's details go by its distance to every camera and to points added in play, worked out for all of them in a
// place on the stack for 256 numbers: with seven cameras that is full at 36 points, and the title adds without an
// end (the same point many times, where nothing clears the list). Before one more is added to 35, the list keeps
// the newest of each different point, 34 at most.
void points_kept(uint8_t* car) {
    constexpr uint32_t KEEP = 34;
    constexpr size_t POINT = 32, MEANS = 21;
    using Point = std::array<uint8_t, POINT>;
    auto& count = *reinterpret_cast<uint32_t*>(car + 0x4CC);
    auto* const points = *reinterpret_cast<Point**>(car + 0x4D0);
    if (!points || count <= KEEP) return;
    std::array<Point, KEEP> kept;
    uint32_t n = 0;
    for (uint32_t i = count; i-- > 0 && n < KEEP;) {
        const bool there = std::any_of(kept.begin(), kept.begin() + n,
                                       [&](const Point& k) { return std::memcmp(k.data(), points[i].data(), MEANS) == 0; });
        if (!there) kept[n++] = points[i];
    }
    std::reverse_copy(kept.begin(), kept.begin() + n, points);
    count = n;
    g_times[MANY_POINTS].fetch_add(1, std::memory_order_relaxed);
}
void car_points() {
    size_t few;
    Code c;
    c.op({0x8B, 0x85, 0xCC, 0x04, 0, 0, 0x83, 0xF8, 35}).jump(0x72, few);                        // mov eax,[rbp+4CCh]; cmp eax,35; jb few
    c.op({0x52, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xE9, 0x48, 0xB8});                          // push rdx; sub rsp,20h; mov rcx,rbp
    c.address(reinterpret_cast<uintptr_t>(&points_kept)).op({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x20, 0x5A});
    c.op({0x8B, 0x85, 0xCC, 0x04, 0, 0});                                                        // mov eax,[rbp+4CCh]
    c.here(few).op({0x3B, 0x85, 0xC8, 0x04, 0, 0}).ret();                                        // cmp eax,[rbp+4C8h]
    stub(MANY_POINTS, 0x314'bc94, {0x8b, 0x85, 0xcc, 0x04, 0, 0, 0x3b, 0x85, 0xc8, 0x04, 0, 0}, c);
}

// Fast bodies, stopped where they would pass through something: the pairs found are gone through after the step,
// when one of the two may have been taken out. The title looks a body up by its number and its age, and reads on
// with nothing where the age differs. A pair with one gone is passed over now, as one that touches nothing.
struct Bodies {  // (the level's, at title+0xabbf348)
    uint8_t _0[0x24];
    uint32_t count;
    struct Entry {
        const uint8_t* body;
        uint16_t age;
        uint8_t _a[6];
    }* table;
};
static_assert(offsetof(Bodies, table) == 0x28 && sizeof(Bodies::Entry) == 16);
const uint8_t* body_of(const Bodies* all, const uint8_t* handle) {
    uint16_t place, age;
    std::memcpy(&place, handle, 2);
    std::memcpy(&age, handle + 2, 2);
    if (!all || !all->table || place >= all->count || all->table[place].age != age) return nullptr;
    return all->table[place].body;
}
// The part of a pair that never moves, if one of the two is such: 0 one is gone, 1 neither, 2 `fixed`.
uint32_t fixed_of(const uint8_t* pair, const uint8_t** fixed) {
    const Bodies* const all = *reinterpret_cast<const Bodies* const*>(g_base + 0xabb'f348);
    const uint8_t *const second = body_of(all, pair + 4), *const first = body_of(all, pair);
    *fixed = nullptr;
    if (!first || !second) return 0;
    const uint8_t* const other = first[0x156] == 3 ? second : second[0x156] == 3 ? first : nullptr;
    if (!other) return 1;
    std::memcpy(fixed, other + 0x20, sizeof *fixed);
    return 2;
}

void fast_bodies() {
    constexpr uintptr_t PAIR_DONE = 0x51c'3539;
    size_t a, b, c1, d;
    {
        // The walk to the pair this thread took: ends where the list does (pair 0) though more were counted.
        Code c;
        c.op({0x66, 0x85, 0xED}).jump(0x74, a);                                       // test bp,bp; je end
        c.op({0x89, 0xC1, 0x44, 0x29, 0xF1}).jump(0x76, c1);                          // mov ecx,eax; sub ecx,r14d; jbe there
        const size_t next = c.at();
        c.op({0x0F, 0xB7, 0xD5, 0x48, 0x8D, 0x14, 0xD2, 0xC1, 0xE2, 0x04});           // movzx edx,bp; lea rdx,[rdx+rdx*8]; shl edx,4
        c.op({0x0F, 0xB7, 0x6C, 0x13, 0x4E, 0x66, 0x85, 0xED}).jump(0x74, b);         // movzx ebp,word [rbx+rdx+4Eh]; none: end
        c.op({0xFF, 0xC9}).back(0x75, next);                                          // dec ecx; jne next
        c.op({0x41, 0x89, 0xC6}).here(c1).leave().go(0x57'3839);                      // mov r14d,eax
        c.here(a).here(b).leave().go(0x57'386c);
        stub(BODY_GONE, 0x57'381c, {0x89, 0xc1, 0x44, 0x29, 0xf1, 0x76, 0x16}, c);
    }
    {
        // Both bodies of the pair (r14), into r15 and r13; rdx the level's bodies, eax the second's handle.
        Code c;
        c.leave().op({0x4C, 0x89, 0x94, 0x24, 0xF0, 0, 0, 0, 0x45, 0x31, 0xE4});      // mov [rsp+0F0h],r10; xor r12d,r12d
        c.op({0x48, 0x85, 0xD2}).jump(0x74, a);                                       // test rdx,rdx
        c.op({0x44, 0x8B, 0x4A, 0x24, 0x4C, 0x8B, 0x5A, 0x28});                       // mov r9d,[rdx+24h]; mov r11,[rdx+28h]
        size_t gone[6];
        for (const int k : {0, 1}) {
            if (k == 1) c.op({0x41, 0x8B, 0x06});                                     // mov eax,[r14]
            c.op({0x0F, 0xB7, 0xC8, 0x44, 0x39, 0xC9}).jump(0x73, gone[3 * k]);       // movzx ecx,ax; cmp ecx,r9d; jae gone
            c.op({0xC1, 0xE8, 0x10, 0xC1, 0xE1, 0x04});                               // shr eax,16; shl ecx,4
            c.op({0x66, 0x41, 0x39, 0x44, 0x0B, 0x08}).jump(0x75, gone[3 * k + 1]);   // cmp [r11+rcx+8],ax; jne gone
            if (k == 0)
                c.op({0x4D, 0x8B, 0x3C, 0x0B, 0x4D, 0x85, 0xFF});                     // mov r15,[r11+rcx]; test r15,r15
            else
                c.op({0x4D, 0x8B, 0x2C, 0x0B, 0x4D, 0x85, 0xED});                     // mov r13,[r11+rcx]; test r13,r13
            c.jump(0x74, gone[3 * k + 2]);
        }
        c.go(0x2f'eb95).here(a);
        for (const size_t from : gone) c.here(from);
        c.counted(BODY_GONE).go(0x2f'f167);
        stub(BODY_GONE, 0x2f'eb48, {0x0f, 0xb7, 0xc8, 0x41, 0x89, 0xc0}, c);
    }
    {
        // What the pair came to (eax; rsi the pair): its fixed part in rdx and r8b, the level's bodies in rsi.
        Code c;
        c.leave().op({0x48, 0x89, 0xF1, 0x85, 0xC0}).jump(0x75, a).go(0x51c'3534);    // mov rcx,rsi; test eax,eax; 0: as the title
        c.here(a).op({0x48, 0x83, 0xEC, 0x30, 0x89, 0x44, 0x24, 0x20});               // sub rsp,30h; mov [rsp+20h],eax
        c.op({0x48, 0x8D, 0x54, 0x24, 0x28, 0x48, 0xB8}).address(reinterpret_cast<uintptr_t>(&fixed_of));
        c.op({0xFF, 0xD0, 0x41, 0x89, 0xC0, 0x8B, 0x44, 0x24, 0x20});                 // call; mov r8d,eax; mov eax,[rsp+20h]
        c.op({0x48, 0x8B, 0x54, 0x24, 0x28, 0x48, 0x83, 0xC4, 0x30});                 // mov rdx,[rsp+28h]; add rsp,30h
        c.op({0x41, 0xFF, 0xC8}).jump(0x78, d);                                       // dec r8d; js gone
        c.op({0x48, 0x89, 0xF1, 0x48, 0xBE}).address(g_base + 0xabb'f348);            // mov rcx,rsi; mov rsi,the level's
        c.op({0x48, 0x8B, 0x36}).go(0x51c'3556);
        c.here(d).counted(BODY_GONE).go(PAIR_DONE);
        stub(BODY_GONE, 0x51c'34dc, {0x8b, 0x56, 0x04, 0x48, 0x89, 0xf1}, c);
    }
    {
        // The body the hit moves (its handle in ecx).
        Code c;
        c.op({0x0F, 0xB7, 0xC1, 0x89, 0xCA, 0x3B, 0x46, 0x24}).jump(0x73, a).ret();   // as the title; cmp eax,[rsi+24h]
        c.here(a).counted(BODY_GONE).leave().go(PAIR_DONE);
        stub(BODY_GONE, 0x51c'3608, {0x0f, 0xb7, 0xc1, 0x89, 0xca}, c);
    }
}

// The title's events come from two small sets, 40 of one kind and 16 of the other, a bit for each that is free.
// With none free it took one past the set, someone else's memory. Whoever asks waits for one to come back now.
void event_waits() {
    g_times[NO_EVENT].fetch_add(1, std::memory_order_relaxed);
    if (!SwitchToThread()) Sleep(1);
}
void events() {
    const auto one = [](uintptr_t rva, uintptr_t mask, uintptr_t set, const std::vector<uint8_t>& old,
                        std::initializer_list<uint8_t> before, std::initializer_list<uint8_t> after) {
        std::vector<uint8_t> now;
        const auto op = [&](std::initializer_list<uint8_t> bytes) { now.insert(now.end(), bytes); };
        // An instruction whose last four bytes are how far away title+`to` is.
        const auto of = [&](std::initializer_list<uint8_t> bytes, uintptr_t to) {
            op(bytes);
            const uint32_t away = uint32_t(to - (rva + now.size() + 4));
            for (int k = 0; k < 4; k++) now.push_back(uint8_t(away >> (8 * k)));
        };
        of({0x48, 0x8B, 0x05}, mask);                                         // mov rax,[free]
        const size_t again = now.size();
        op({0xC4, 0xE2, 0xE8, 0xF3, 0xC8, 0x72, 0});                          // blsr rdx,rax; jc none
        const size_t none = now.size();
        op({0xF3, 0x48, 0x0F, 0xBC, 0xC8});                                   // tzcnt rcx,rax
        of({0xF0, 0x48, 0x0F, 0xB1, 0x15}, mask);                             // lock cmpxchg [free],rdx
        op({0x75, 0});
        now.back() = uint8_t(again - now.size());                             // jne again
        op(before);
        of({0x48, 0x8D, 0x05}, set);                                          // lea rax,[the set]
        op(after);
        op({0xC3});
        const size_t wait = now.size();
        now[none - 1] = uint8_t(wait - none);
        if (wait + 5 > old.size()) return said(rva, NAMES[NO_EVENT], "no room");
        now.resize(old.size(), 0xCC);
        if (std::string why = place::patch(g_base + rva, old, now); !why.empty()) return said(rva, NAMES[NO_EVENT], why);
        // (a function's start: its caller's stack, less the return address here)
        Code c;
        c.op({0x48, 0x83, 0xEC, 0x20, 0x48, 0xB8}).address(reinterpret_cast<uintptr_t>(&event_waits));
        c.op({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x20}).leave().go(rva);
        stub(NO_EVENT, rva + wait, {0xCC, 0xCC, 0xCC, 0xCC, 0xCC}, c);
    };
    one(0x55d'43a0, 0x9fe'5f00, 0x9fe'5bc0,
        {0x48, 0x8b, 0x05, 0x59, 0x1b, 0xa1, 0x04, 0xf3, 0x48, 0x0f, 0xbc, 0xc8, 0xba, 0xfe, 0xff, 0xff,
         0xff, 0xd3, 0xc2, 0x48, 0x63, 0xd2, 0x48, 0x21, 0xc2, 0xf0, 0x48, 0x0f, 0xb1, 0x15, 0x3e, 0x1b,
         0xa1, 0x04, 0x75, 0xe3, 0x48, 0x8d, 0x05, 0xf5, 0x17, 0xa1, 0x04, 0x48, 0x8d, 0x04, 0xc8, 0xc3},
        {}, {0x48, 0x8D, 0x04, 0xC8});                                        // lea rax,[rax+rcx*8]
    one(0xad'5db0, 0x9fe'5f08, 0x9fe'5bc0,
        {0x48, 0x8b, 0x05, 0x51, 0x01, 0x51, 0x09, 0xf3, 0x48, 0x0f, 0xbc, 0xc8, 0xba, 0xfe,
         0xff, 0xff, 0xff, 0xd3, 0xc2, 0x48, 0x63, 0xd2, 0x48, 0x21, 0xc2, 0xf0, 0x48, 0x0f,
         0xb1, 0x15, 0x36, 0x01, 0x51, 0x09, 0x75, 0xe3, 0xc1, 0xe1, 0x05, 0x48, 0x8d, 0x05,
         0xe2, 0xfd, 0x50, 0x09, 0x48, 0x8d, 0x84, 0x01, 0x40, 0x01, 0x00, 0x00, 0xc3},
        {0xC1, 0xE1, 0x05}, {0x48, 0x8D, 0x84, 0x01, 0x40, 0x01, 0, 0});      // shl ecx,5; lea rax,[rcx+rax+140h]
}

// The title's jobs have a fixed number of places. With none free the title tries for two thirds of a second and
// stops the game: when every thread that works jobs off is itself asking for a place, none ever comes back. After
// a few tries a place of a second store is given, whose jobs come back to it.
struct JobPool {
    uint8_t* base;
    uint32_t size, count;
    std::atomic<uint32_t> used;
    uint32_t _14;
    void* watched;
    std::atomic<uint64_t> head;  // (the first free place, how often one came back above it)
    uint32_t* next;
    uint32_t taken;
};
static_assert(offsetof(JobPool, used) == 0x10 && offsetof(JobPool, head) == 0x20 && offsetof(JobPool, taken) == 0x30);
class SpareJobs {
public:
    static constexpr size_t SIZE = 0x140, PLACES = 65536, STEP = 256;
    // Room for the addresses alone; memory as it is needed.
    void reserve() { base_ = static_cast<uint8_t*>(VirtualAlloc(nullptr, SIZE * PLACES, MEM_RESERVE, PAGE_NOACCESS)); }
    uint8_t* take() {
        const std::lock_guard one(lock_);
        if (!free_.empty()) {
            uint8_t* const job = free_.back();
            free_.pop_back();
            return job;
        }
        if (!base_ || made_ == PLACES) return nullptr;
        if (made_ == there_) {
            if (!VirtualAlloc(base_ + SIZE * there_, SIZE * STEP, MEM_COMMIT, PAGE_READWRITE)) return nullptr;
            there_ += STEP;
        }
        return base_ + SIZE * made_++;
    }
    bool give(uint8_t* job) {
        if (!base_ || job < base_ || job >= base_ + SIZE * PLACES) return false;
        const std::lock_guard one(lock_);
        free_.push_back(job);
        return true;
    }

private:
    uint8_t* base_ = nullptr;
    std::mutex lock_;
    std::vector<uint8_t*> free_;
    size_t made_ = 0, there_ = 0;
};
SpareJobs g_spare_jobs;
uint8_t* job_taken(JobPool* pool, uint32_t flags) {
    constexpr uint32_t END = 0x1'fffe, PLACE = 0x1'ffff, TRIES = 16, BY_PLACE = 0x10;
    for (uint32_t tries = 0;; tries++) {
        for (uint64_t head = pool->head.load(std::memory_order_acquire); uint32_t(head) != END;) {
            const uint32_t place = uint32_t(head);
            const uint64_t then = (head & ~uint64_t(UINT32_MAX)) | (std::atomic_ref(pool->next[place]).load() & PLACE);
            if (!pool->head.compare_exchange_weak(head, then)) continue;
            pool->used.fetch_add(1);
            std::atomic_ref(pool->next[place]).fetch_or(pool->taken);
            uint8_t* const job = pool->base + size_t(place) * pool->size;
            if (pool->watched) reinterpret_cast<void (*)(JobPool*, uint8_t*)>(g_base + 0x4'c030)(pool, job);
            return job;
        }
        // (a job asked for by its place among the title's can only be one of the title's)
        if (tries >= TRIES && !(flags & BY_PLACE))
            if (uint8_t* const job = g_spare_jobs.take()) {
                g_times[NO_JOB].fetch_add(1, std::memory_order_relaxed);
                return job;
            }
        if (tries % TRIES == TRIES - 1)
            Sleep(1);
        else
            _mm_pause();
    }
}
bool job_given(uint8_t* job) { return g_spare_jobs.give(job); }
void jobs() {
    const std::vector<Bytes> places{{0x5'4982, {0x4c, 0x89, 0x74, 0x24, 0x28}},
                                    {0x256'fd63, {0x48, 0x8b, 0x0d, 0x86, 0xab, 0x0d, 0x05}}};
    if (!all_there(NAMES[NO_JOB], places)) return;
    g_spare_jobs.reserve();
    size_t a;
    {
        // Given back first: without it no other place may be given out. (rsi the job)
        Code c;
        c.op({0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xF1, 0x48, 0xB8}).address(reinterpret_cast<uintptr_t>(&job_given));
        c.op({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x28, 0x84, 0xC0}).jump(0x75, a);          // one of the spare ones
        c.op({0x48, 0xB8}).address(g_base + 0x764'a8f0).op({0x48, 0x8B, 0x08}).ret();  // mov rcx,[the title's]
        c.here(a).leave().go(0x256'fdf5);
        const std::string why = place::stub(g_base + 0x256'fd63, places[1].old, c.bytes());
        said(0x256'fd63, NAMES[NO_JOB], why);
        if (!why.empty()) return;
    }
    {
        // (r12 the title's jobs, rsi what is asked for)
        Code c;
        c.leave().op({0x48, 0x83, 0xEC, 0x20, 0x4C, 0x89, 0xE1, 0x8B, 0x56, 0x08, 0x48, 0xB8});  // mov rcx,r12; mov edx,[rsi+8]
        c.address(reinterpret_cast<uintptr_t>(&job_taken));
        c.op({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x20, 0x48, 0x89, 0xC3}).go(0x5'4a45);               // mov rbx,rax
        stub(NO_JOB, 0x5'4982, {0x4c, 0x89, 0x74, 0x24, 0x28}, c);
    }
}

// Five places where the title set or clear one flag again every frame, most times it stand so already. On a
// page held read-only (a PC whose card can not lie in the PC's memory) each such store is a fault. So: look
// first, write only what is another. Same bytes in memory after. Flags of the processor are dead at all five.
void same_flags() {
    constexpr const char* WHAT = "a flag that already stands so, not written again";
    if (hle::env_trimmed("VICIOUS_SAME_FLAGS") == "0") return;
    const auto put = [&](uintptr_t rva, std::initializer_list<uint8_t> old, const Code& c) {
        said(rva, WHAT, place::stub(g_base + rva, {old.begin(), old.size()}, c.bytes()));
    };
    size_t a;
    {
        Code c;  // test byte [r9+9Eh],1; jne out; or byte [r9+9Eh],1; out: ret
        c.op({0x41, 0xF6, 0x81, 0x9E, 0, 0, 0, 0x01}).jump(0x75, a).op({0x41, 0x80, 0x89, 0x9E, 0, 0, 0, 0x01}).here(a).ret();
        put(0x4e9'd2ae, {0x41, 0x80, 0x89, 0x9E, 0, 0, 0, 0x01}, c);
    }
    for (const uintptr_t rva : {0x4e9'd821, 0x4e9'd84f, 0x4e9'd87d}) {
        Code c;  // test byte [r9+31h],80h; jne out; or byte [r9+31h],80h; out: ret
        c.op({0x41, 0xF6, 0x41, 0x31, 0x80}).jump(0x75, a).op({0x41, 0x80, 0x49, 0x31, 0x80}).here(a).ret();
        put(rva, {0x41, 0x80, 0x49, 0x31, 0x80}, c);
    }
    {
        Code c;  // test byte [rax+9Ch],4; je out; and byte [rax+9Ch],0FBh; out: ret
        c.op({0xF6, 0x80, 0x9C, 0, 0, 0, 0x04}).jump(0x74, a).op({0x80, 0xA0, 0x9C, 0, 0, 0, 0xFB}).here(a).ret();
        put(0x4ff'4b68, {0x80, 0xA0, 0x9C, 0, 0, 0, 0xFB}, c);
    }
}

void place_all() {
    size_t a, b;
    same_flags();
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
    said(0x5e8'aea2, "the object pool made", place::call(g_base + 0x5e8'aea2, {0xe8, 0x59, 0x0f, 0x84, 0xfb}, &object_pool_made));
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
    // An object of a view looked for in the frame's list of what it holds (rdx the list's groups of 90h bytes,
    // r10d the groups less one, eax the group): from group to group until its key is met, with no look at an empty
    // place, so for one that is not there it never ends. It is not there where the list is empty or a group on the
    // way has an empty place (a mark of 80h); the object is then left out of this view for this frame, as the
    // title leaves out one it has no place for.
    {
        Code c;
        c.op({0x48, 0x85, 0xD2}).jump(0x74, a);                          // test rdx,rdx; je none
        c.op({0x41, 0x83, 0xFA, 0xFF}).jump(0x74, b);                    // cmp r10d,-1; je none
        c.op({0xC4, 0xC1, 0x79, 0x6E, 0xC3, 0xC4, 0xE2, 0x79, 0x78, 0xC0}).ret();  // as the title
        c.here(a).here(b).counted(NOT_THIS_FRAME).leave().go(0x50e'b910);
        stub(NOT_THIS_FRAME, 0x50e'b805, {0xc4, 0xc1, 0x79, 0x6e, 0xc3, 0xc4, 0xe2, 0x79, 0x78, 0xc0}, c);
    }
    {
        Code c;
        c.op({0x4C, 0x8D, 0x1C, 0xC0, 0x49, 0xC1, 0xE3, 0x04});  // lea r11,[rax+rax*8]; shl r11,4
        c.op({0xC4, 0xA1, 0x7A, 0x6F, 0x0C, 0x1A});              // vmovdqu xmm1,[rdx+r11]
        c.op({0xC4, 0xE2, 0x71, 0x08, 0xC9});                    // vpsignb xmm1,xmm1,xmm1: below 0 for 80h alone
        c.op({0xC5, 0x79, 0xD7, 0xD9, 0x45, 0x85, 0xDB}).jump(0x75, a);  // vpmovmskb r11d,xmm1; test; jne none
        c.op({0xFF, 0xC0}).leave().go(0x50e'b80f);                       // inc eax; on
        c.here(a).counted(NOT_THIS_FRAME).leave().go(0x50e'b910);
        stub(NOT_THIS_FRAME, 0x50e'b9d1, {0xff, 0xc0, 0xe9, 0x37, 0xfe, 0xff, 0xff}, c);
    }
    said(0x29d'fb69, "the scripts' objects at a session's end",
         place::call(g_base + 0x29d'fb69, {0xe8, 0xb2, 0x70, 0x66, 0x01}, &scripts_collected));
    world_clearing();
    task_holds();
    hair_and_cloth();
    record_sets();
    leg_heights();
    broken_pieces();
    car_points();
    fast_bodies();
    events();
    jobs();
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
