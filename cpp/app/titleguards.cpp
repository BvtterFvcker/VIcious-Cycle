// Plants where big beast freezes or sniffs thru empty paw, grunted back in stead.
//
// Each few grunts of big beast's that grab for granted what foot race, teleport or haul can undo: thing old news
// trotted, hollow trail, fat pond. What stands that rock hide swapped by same grunts with that one path fork tested;
// in that path fork big beast trots way own code trots when that rock empty paw to. With path fork not met empty paw
// differs.
//
// Each watchman sniffs side by side big beast's pebbles head, and one whose pebbles other ones walked off out on own
// feet. How many moons each stepped in howled out in smoke scroll when it grows.
#include "app/titleguards.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstring>
#include <format>
#include <initializer_list>
#include <malloc.h>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "app/afterwish.h"
#include "app/glowskins.h"
#include "app/place.h"
#include "app/mapmark.h"
#include "app/onehand.h"
#include "app/soundbus.h"
#include "app/rainheights.h"
#include "app/steadymirrors.h"
#include "app/steadyplaces.h"
#include "app/steplocks.h"
#include "app/worldloader.h"
#include "bridge/gpumem.h"
#include "bridge/hle.h"
#include "bridge/loader.h"
#include "core/pc.h"
#include "core/steps.h"

namespace vicious::app::titleguards {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_titleguards";

enum Guard : size_t { GONE_OBJECT, NO_CONTACTS, NO_BOUNDS, NO_TABLE, NO_DESCRIPTOR, NO_MODEL, LEAVING, UNSUBSCRIBED, GONE_JOB, LOST_PART,
                      FULL_TABLE, NO_KIND, NO_LINK, NO_WAIT_SLOT, NOT_THIS_FRAME, BROKEN_OFF,
                      NO_HEIGHT, MANY_POINTS, BODY_GONE, NO_EVENT, NO_JOB, NO_RECORDS,
                      LIST_OVER, REQUEST_EMPTY, NO_EFFECT, NO_HIT_PART, NO_PASS, FULL_PATH, NO_LOOKS, NO_FADE,
                      NO_ASKING, NO_PEN, PIECE_KEPT, GUARDS };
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
    "a draw whose set of records is empty",
    "a list of work gone round once more after its last one", "a request emptied while it was worked on",
    "a sound with an effect that is not made yet", "a deadly hit on one without the part that remembers it",
    "a pass made again with its target or its effect missing", "more things in a frame than the scene's queue has room for",
    "a thing asked for looks it does not have", "a fade taken from a thing that has no looks",
    "files asked for with no room to note it, asked again later", "an object of the world with no room for its record",
    "a piece of an object still in use when it was let go"};

std::array<std::atomic<uint32_t>, GUARDS> g_times{};
uintptr_t g_base = 0;
// Where hunting ground's waiting row lies this sun.
uintptr_t g_queue = 0;
uint32_t g_queue_room = 47'500;

// Stub's code. It shouted at in skin of grunts it stands for: bring home footpath on stone stack till `leave`, and
// `ret` trots on at tail of them.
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
    // For `here`.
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
    // Bring home footpath asleep stone stack.
    Code& leave() { return op({0x48, 0x83, 0xC4, 0x08}); }
    // On to big beast+`rva`, each pocket as it.
    Code& go(uintptr_t rva) { return op({0xFF, 0x25, 0, 0, 0, 0}).address(g_base + rva); }
    Code& ret() { return op({0xC3}); }
    const std::vector<uint8_t>& bytes() const { return code_; }
    // If so each jump paws at plant.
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

// Direct shout of big beast's to trick that digs out bone note by id and echos empty paw for empty paw; `Ours`
// shouted at in plant.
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

// Model's bone note; one with empty paw of feathers lay for model not smelled.
uint8_t* model_of(uint32_t id) {
    static uint8_t none[0xC0] = {};
    if (uint8_t* found = title_found<0x4ef'6280>(id)) return found;
    g_times[NO_MODEL].fetch_add(1, std::memory_order_relaxed);
    return none;
}

// (Looks of a thing: which hide, which paint. Thing without any gets bare hide, and may scratch on it.)
uint8_t* looks_of(uint32_t id) {
    alignas(16) static uint8_t bare[0x1000] = {};
    if (uint8_t* found = title_found<0x4e6'8150>(id)) return found;
    g_times[NO_LOOKS].fetch_add(1, std::memory_order_relaxed);
    return bare;
}

// Bone note of clan; one whose pebble at +0Eh FFh for clan in no stone table.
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
// That rock empty paw any more. (big beast lays seeds in it, that it.)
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

// Snail way of big beast's knot. Where all plants to squat at grabbed it echos "not yet" with empty paw skin shed,
// and shouter grunts for one more sun in one breath: hunter that turns so for mammoth long grabs sun time from those
// that loose plant, till big beast's watchdog dusks big beast. Behind many such echos in row hunter tosses way
// betwixt two.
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

// Dusk of carving's subscription to book of names (rcx book of names,
// lock at +`lock`; rdx the entry, its registry at +8). The registry's own end
// clears that word under the lock, then frees the registry's lists with no
// Knot: unsubscribe that grabs knot behind that stalks let loose cave. So grunt word squinted at one more sun before
// each try and one time knot clutched.
void unsubscribe(uintptr_t rva, uint8_t lock, std::initializer_list<uint8_t> old) {
    // (as far as big beast's code snatched when it clutches knot)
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

// Big beast's waiting row of what sunrise's hunting ground knapped of: carvings of 32 pebbles, heaped on with no
// squint at dusk, pointing bone good paw at tail of tail of 47,500. Hunting ground with more scratches over pointing
// bone, and what rewritten from that rock big beast's other data. Waiting row dragged to cave of ours with room for
// eight sun times as many.
void scene_queue() {
    constexpr uint32_t AT = 0x940'bff0, LEN = 47'500 * 32, SITES = 30;
    // What reaches it from the pool before it: the field's place, its value;
    // Tail seven grab that distance asleep, for carving's tally.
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
        g_queue_room = LEN / 32 * 8;
        hle::log(Level::Info, TARGET, "guard: the scene's queue has room for 380,000 entries, the title's 47,500");
    }
}

// Thing pond: bone notes of 3,248 pebbles in 64 KB leafs, each leaf that rock from head bone note in it on. Bone
// note's tally tossed out before leafs that rock, and other hunter that trots over all tallys tossed out sniffs bone
// note in betwixt. So big-beast own clutch on bone note's leafs grabbed one time for each when pond knapped: each
// leaf that rock from next sun on, all zeros, and pond's dusk waves on them trot. Walked off as it where leafs big
// beast for ponds gallop pup long by that.
struct Pool {
    uint8_t* records;
    uint32_t size, count;
    uint64_t other;
    // One tally of clutches leaf, at tail of one for pond; empty paw: one boulder of cave.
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

// Dusk of session, before scripts' own ponds trot: one collection walks off breathing what pawed at from thing whose
// finalizer gallops in it, and waiting row of script shouts still to wander in clutches more. Pond that no hollow
// next sun freezes big beast. Waiting row emptied and collection gallop till it digs out empty paw, as at big beast's
// other dusks.
void scripts_collected() {
    constexpr uint32_t MOST = 64;
    reinterpret_cast<void (*)()>(g_base + 0x67'1f60)();
    uint32_t turns = 1;
    while (reinterpret_cast<uint8_t (*)()>(g_base + 0x404'6c20)() && turns < MOST) turns++;
    hle::log(turns == MOST ? Level::Warn : Level::Debug, TARGET,
             std::format("guard: the scripts' objects at a session's end: collected {} times{}", turns,
                         turns == MOST ? ", and there were still some" : ""));
}

// If so all of these big beast's pebbles: for shed skin of several plants that full belly or not at all.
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

// Land swept as people of crowd knapped. Plant of crowd's pond marked as in swing when it grabbed, mammoth long
// before it stuffed; chore that sweeps land trots over all plants in swing and sniff one in betwixt. Mark lay tail
// this sun, at tail of all bones else, and sweeping squats for crowd's chore (branch knot of sunrise's graph lies on
// stone stack of trick that knaps graph, from big beast+2E1DB5Fh on).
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
        // (rcx where plant's tally trots, rdx tally)
        Code c;
        c.op({0x48, 0x89, 0x11, 0x48, 0xB8}).address(g_base + 0xa04'ec10);  // mov [rcx],rdx; mov rax,&pool
        c.op({0x48, 0x8B, 0x00, 0x44, 0x8B, 0x40, 0x30});                   // mov rax,[rax]; mov r8d,[rax+30h]
        c.op({0x48, 0x8B, 0x40, 0x28, 0xF0, 0x44, 0x09, 0x04, 0x90}).ret();  // mov rax,[rax+28h]; lock or [rax+rdx*4],r8d
        if (!put(0xe5'1040, {0xe8, 0xbb, 0x2e, 0x05, 0x04}, c)) return;
    }
    patch(WHAT, 0xe5'0f92, {0x8b, 0x41, 0x30, 0x4c, 0x8b, 0x41, 0x28, 0x43, 0x09, 0x04, 0x88},
          {0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90});
    {
        // (big beast's stone stack one footpath further this rock, next sun 28h for shout)
        Code c;
        c.op({0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x8C, 0x24, 0x80, 0, 0, 0});  // sub rsp,28h; mov rcx,[rsp+80h]
        c.op({0xBA, 0x01, 0, 0, 0, 0x48, 0xB8}).address(g_base + 0x190'2fd0);   // mov edx,1; mov rax,"waits for"
        c.op({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x28}).go(0x12e'c1f0);              // call rax; add rsp,28h; the node in hand
        put(0x2e1'dd38, {0xe8, 0xb3, 0xe4, 0x4c, 0xfe}, c);
    }
}

// If so chore destroyed in one breath: one pebble of big beast's, 0 as chores gallop on several hunters, lay and
// swept by four limbs of sunrise of that just one tallys who still hungers for it at 0. One of them done lays it to 1
// as other still gallops, and chore destroyed in middle of own fresh news. All four grab clutch this rock this sun,
// and pebble 1 just as empty paw clutched.
class TaskHolds {
public:
    void counted(int by) { set([&] { counted_ = by > 0 || counted_ > 0 ? counted_ + by : 0; }); }
    void people(int by) { set([&] { people_ = by > 0 || people_ > 0 ? people_ + by : 0; }); }
    void scope(int by) { set([&] { scope_ = by > 0 || scope_ > 0 ? scope_ + by : 0; }); }
    // Simulation's graph: clutched as it gallops (seed 0) in limb that wants it (seed 1).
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
        // (big-beast own tally of head, that others sniff)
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
    // Tricks that become ours, full belly, and shouts.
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
    // Squint at pebble trots)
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

// Fur and hide: tribesman's trail of what their fur and hides knock against laid out anew as stone table of that of
// them touch still tells of grey one. Stone table marked (seed 40h of pebble at +204h of keeper) wherever trail sheds
// skin, and knapped one more sun when it one behind squinted at, not just where big beast remembers to.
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
    // Squinted at (rcx keeper, rdx and r8 what grunted for): knapped one more sun head where it marked.
    {
        Code c;
        c.leave().op({0x4C, 0x89, 0xC6, 0x48, 0x89, 0xD7});                              // mov rsi,r8; mov rdi,rdx
        c.op({0xF6, 0x81, 0x04, 0x02, 0, 0, 0x40}).jump(0x75, a);                        // test byte [rcx+204h],40h; jne marked
        const size_t made = c.at();
        c.op({0x8B, 0x59, 0x78, 0x4C, 0x8B, 0xB1, 0x80, 0, 0, 0}).go(0x4f0'1517);        // As big beast
        size_t alone;
        c.here(a).op({0x48, 0x89, 0xCB, 0x48, 0x8B, 0x83, 0xE8, 0, 0, 0, 0x48, 0x85, 0xC0});  // mov rbx,rcx; mov rax,[rbx+0E8h]
        c.jump(0x74, alone).op({0x48, 0x05, 0xC8, 0, 0, 0}).here(alone);                 // Child's trail, or empty paw
        c.op({0x48, 0x8D, 0x4B, 0x68, 0x48, 0x8D, 0x93, 0x88, 0, 0, 0});                 // lea rcx,[rbx+68h]; lea rdx,[rbx+88h]
        c.op({0x4C, 0x8D, 0x83, 0x98, 0, 0, 0, 0x4C, 0x8D, 0x8B, 0xA8, 0, 0, 0});        // lea r8,[rbx+98h]; lea r9,[rbx+0A8h]
        c.op({0x4C, 0x8D, 0x93, 0xC8, 0, 0, 0, 0x48, 0x83, 0xEC, 0x30});                 // lea r10,[rbx+0C8h]; sub rsp,30h
        c.op({0x4C, 0x89, 0x54, 0x24, 0x20, 0x48, 0x89, 0x44, 0x24, 0x28});              // Fifth and sixth
        c.op({0x48, 0xB8}).address(g_base + 0x509'0b80).op({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x30});
        c.op({0x80, 0xA3, 0x04, 0x02, 0, 0, 0xBF, 0x48, 0x89, 0xD9}).back(0xEB, made);   // the mark off; mov rcx,rbx
        said(0x4f0'1507, WHAT, place::stub(g_base + 0x4f0'1507, places[0].old, c.bytes()));
    }
    // Trail's cave other (rdi trail, +0C8h of keeper): keeper marked, and keeper's own.
    {
        Code c;
        c.op({0x48, 0x89, 0x5F, 0x08, 0x89, 0x37, 0x80, 0x8F, 0x3C, 0x01, 0, 0, 0x40});  // As big beast; or pebble [rdi+13Ch],40h
        c.op({0x48, 0x8B, 0x4F, 0x28, 0x48, 0x85, 0xC9}).jump(0x74, a);                  // mov rcx,[rdi+28h]; none?
        c.op({0x80, 0x89, 0x04, 0x02, 0, 0, 0x40}).here(a).ret();                        // Or pebble [rcx+204h],40h
        said(0x1fc'9847, WHAT, place::stub(g_base + 0x1fc'9847, places[1].old, c.bytes()));
    }
    // same for shards of hide (rdi their trail, +98h of keeper).
    {
        Code c;
        c.op({0x48, 0x89, 0x47, 0x08, 0x89, 0x37, 0x80, 0x8F, 0x6C, 0x01, 0, 0, 0x40}).ret();
        said(0x1d3'db0b, WHAT, place::stub(g_base + 0x1d3'db0b, places[2].old, c.bytes()));
    }
    // Where trail stuffed (r15 keeper, sniff one more sun by big beast though it that rock): marked.
    for (const uintptr_t at : AGAIN)
        patch(WHAT, at, {0x48, 0x8b, 0x47, 0x08, 0x4c, 0x8b, 0x78, 0x40}, {0x41, 0x80, 0x8f, 0x04, 0x02, 0, 0, 0x40});
    // And where big beast marks just keeper that some bone: each moon.
    for (const uintptr_t at : SKIPS) patch(WHAT, at, {0x74, 0x07}, {0x90, 0x90});
}

// Bone of skeleton by tally, and where it lies in trail of all bones: bones in up to 48 packs (from +18h on, their
// tally at +14h), each with own tally, and big beast trots thru them with no squint at dusk or at pack that no that
// rock. Empty paw: bone in empty paw.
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

// Shards broken asleep thing lay to follow it: thing or shard trotted, or no skeleton (any more). Big beast next sun
// trots on with one behind shard, as it for one that empty paw to follow.
void broken_pieces() {
    constexpr uintptr_t NEXT = 0x131'ab2a;
    size_t a, b;
    {
        // (rcx thing, shard at big beast's [rsp+80h]; stone stack one footpath further this rock)
        Code c;
        c.op({0x48, 0x85, 0xC9}).jump(0x74, a);                                                  // test rcx,rcx; je gone
        c.op({0x48, 0x83, 0xBC, 0x24, 0x88, 0, 0, 0, 0}).jump(0x74, b);                          // cmp qword [rsp+88h],0; je gone
        c.op({0x48, 0x8B, 0x44, 0x24, 0x70, 0x48, 0x89, 0x8C, 0x24, 0x80, 0, 0, 0}).ret();       // mov rax,[rsp+70h]; mov [rsp+80h],rcx
        c.here(a).here(b).counted(BROKEN_OFF).leave().go(NEXT);
        stub(BROKEN_OFF, 0x131'a8b8, {0x48, 0x8b, 0x44, 0x24, 0x68, 0x48, 0x89, 0x4c, 0x24, 0x78}, c);
    }
    {
        // (big beast's squint-up, gifts as they)
        Code c;
        c.op({0x48, 0x83, 0xEC, 0x28, 0x48, 0xB8}).address(reinterpret_cast<uintptr_t>(&bone_of));
        c.op({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x28, 0x48, 0x85, 0xC0}).jump(0x74, a);              // call; test rax,rax; je none
        c.op({0x8B, 0x48, 0x1C}).ret();                                                          // mov ecx,[rax+1Ch]
        c.here(a).counted(BROKEN_OFF).leave().go(NEXT);
        stub(BROKEN_OFF, 0x131'a8fa, {0xe8, 0x91, 0x67, 0xa8, 0x03, 0x8b, 0x48, 0x1c}, c);
    }
    {
        // (rax shard's skeleton)
        Code c;
        c.op({0x48, 0x85, 0xC0}).jump(0x74, a);
        c.op({0x44, 0x8B, 0x84, 0x24, 0x80, 0, 0, 0, 0x48, 0x89, 0xC1}).ret();                   // mov r8d,[rsp+80h]; mov rcx,rax
        c.here(a).counted(BROKEN_OFF).leave().go(NEXT);
        stub(BROKEN_OFF, 0x131'a930, {0x44, 0x8b, 0x44, 0x24, 0x78, 0x48, 0x89, 0xc1}, c);
    }
}

// Paint stroke that scratched down hoards lay of bone notes it smeared with, and tosses it home when it thrown away.
// Both sniff thru lay without squint; one that hollow tallys as empty paw, that what wanders in at tail of them
// grabs.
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

// Tribesman's legs and feet lay to ground: height under them sniff thru pointing stick (+928h of their mood) that no
// that rock yet, or not any more, as tribesman knapped or trots. Where big beast grunts for if so that rock mood at
// all it grunted for too, and big beast trots way it for empty paw; where it sniffs height height 0 next sun.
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
        c.op({0x4D, 0x85, 0xF6, 0x0F, 0x94, 0xC1, 0x08, 0xC1}).jump(0x75, a);    // As big beast
        c.op({0x49, 0x83, 0xBE, 0x28, 0x09, 0, 0, 0}).jump(0x74, b).ret();       // cmp qword [r14+928h],0; je
        c.here(b).counted(NO_HEIGHT, true).here(a).leave().go(0xc'aa93);
        stub(NO_HEIGHT, 0xc'aa2a, {0x4d, 0x85, 0xf6, 0x0f, 0x94, 0xc1, 0x08, 0xc1, 0x75, 0x5f}, c);
    }
    // Height sniff: `first` big beast's grunt betwixt, `with` one that sniffs it, `none` same for 0.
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
        // (rax pointing stick, xmm0 plant, xmm7 plant less height in three tally)
        Code c;
        c.op({0x49, 0x8B, 0x86, 0x28, 0x09, 0, 0, 0xC5, 0xF8, 0x59, 0xC6});      // As big beast
        c.op({0x48, 0x85, 0xC0}).jump(0x74, a).ret();
        c.here(a).counted(NO_HEIGHT).leave().op({0xC5, 0xF8, 0x28, 0xF8, 0xC5, 0xF8, 0x28, 0xC8}).go(0xc'aa91);
        stub(NO_HEIGHT, 0xc'aa76, {0x49, 0x8b, 0x86, 0x28, 0x09, 0, 0, 0xc5, 0xf8, 0x59, 0xc6}, c);
    }
    {
        // (height heaped on to plant that next sun trots into xmm7: walked off as it)
        Code c;
        c.op({0x48, 0x85, 0xC0}).jump(0x74, a);                                  // test rax,rax; je none
        c.op({0x48, 0x8B, 0x80, 0x28, 0x09, 0, 0, 0x48, 0x85, 0xC0}).jump(0x74, b);
        c.op({0xC5, 0xC1, 0xC6, 0xC7, 0x01, 0xC5, 0xFA, 0x58, 0x40, 0x28}).ret();
        c.here(a).here(b).counted(NO_HEIGHT).leave().go(0x202'6fe9);
        stub(NO_HEIGHT, 0x202'6fd2,
             {0x48, 0x8b, 0x80, 0x28, 0x09, 0, 0, 0xc5, 0xc1, 0xc6, 0xc7, 0x01, 0xc5, 0xfa, 0x58, 0x40, 0x28}, c);
    }
}

// Rolling beast's details trot by distance to each eye and to points heaped on in play, toiled out for all of them in
// plant on stone stack for 256 tallys: with seven eyes that fat at 36 points, and big beast heaps on without dusk
// (same point many sun times, where empty paw sweeps trail). Before one more heaped on to 35, trail hoards newest of
// each other point, 34 no more than.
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

// Deer quick bellys, frozen where they dance thru some bone: pairs dug out trotted thru behind step, when one of two
// grabbed out. Big beast squints belly up by tally and age, and sniffs on with empty paw where age differs. Pair with
// one trotted passed over this sun, as one that touches empty paw.
struct Bodies {  // (height's, at title+0xabbf348)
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
// Limb of pair that no moon drags, if one of two such: 0 one trotted, 1 neither, 2 `fixed`.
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
        // Stalk to pair this hunter grabbed: dusks where trail (pair 0) though more counted.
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
        // Both bellys of pair (r14), into r15 and r13; rdx height's bellys, eax two's grip.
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
        // What pair wandered in to (eax; rsi pair): fixed limb in rdx and r8b, height's bellys in rsi.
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
        // Belly hit drags (grip in ecx).
        Code c;
        c.op({0x0F, 0xB7, 0xC1, 0x89, 0xCA, 0x3B, 0x46, 0x24}).jump(0x73, a).ret();   // as the title; cmp eax,[rsi+24h]
        c.here(a).counted(BODY_GONE).leave().go(PAIR_DONE);
        stub(BODY_GONE, 0x51c'3608, {0x0f, 0xb7, 0xc1, 0x89, 0xca}, c);
    }
}

// Big beast's drum beats wander in from two pup lays, 40 of one clan and 16 of other, seed for each that loose. With
// empty paw loose it grabbed one past lay, someone else's cave. Whoever grunts for squats for one to wander in home
// this sun. (Drummers trot round fire, each drum out when it done. If so to trot round one more sun they grunted for
// full belly camp, not own circle: other camp still drums, so they trot on with no drum walked off and step asleep
// cliff. Own circle decides this sun.)
void work_list() {
    size_t more, quiet;
    Code c;
    c.op({0xFF, 0x4E, 0x04, 0x8B, 0x46, 0x04}).jump(0x75, more);                              // dec [rsi+4]; mov eax,[rsi+4]; jnz more
    c.op({0x48, 0xB8}).address(g_base + 0x763'a938).op({0x80, 0x38, 0x00}).jump(0x74, quiet);  // cmp byte [others],0; je quiet
    c.counted(LIST_OVER).here(quiet).leave().go(0x53f'eb85);
    c.here(more).leave().go(0x53f'eb34);
    stub(LIST_OVER, 0x53f'eb7b, {0x8b, 0x46, 0x04, 0xff, 0xc8, 0x89, 0x46, 0x04, 0xeb, 0xaf}, c);
}

// (Man carries wish to elder. Someone took wish out of his hand on the way. Next wish.)
void empty_request() {
    size_t none;
    Code c;
    c.op({0x48, 0x8B, 0x47, 0x10, 0x49, 0xBC, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF});            // mov rax,[rdi+10h]; mov r12,mask
    c.op({0x48, 0x85, 0xC0}).jump(0x74, none).ret();
    c.here(none).counted(REQUEST_EMPTY).leave().go(0x1ec'8d53);
    stub(REQUEST_EMPTY, 0x1ec'8c2f, {0x48, 0x8b, 0x47, 0x10, 0x49, 0xbc, 0, 0, 0, 0, 0xff, 0xff, 0xff, 0xff}, c);
}

// (Singer wears up to 36 charms. One is still bare string: singer keeps mouth shut this breath, sings next one.)
void sound_mixed(uint8_t* sound) {
    constexpr size_t CHARMS = 0x508, MOST = 36;
    const auto* const charm = reinterpret_cast<const uintptr_t* const volatile*>(sound + CHARMS);
    for (size_t i = 0; i < MOST; i++) {
        const auto* const one = reinterpret_cast<const volatile uintptr_t*>(charm[i]);
        if (!one || *one != 0) continue;
        const uint16_t quiet = 0x100;
        std::memcpy(sound + 0x801, &quiet, sizeof quiet);
        sound[0x80A] = 1;
        g_times[NO_EFFECT].fetch_add(1, std::memory_order_relaxed);
        return;
    }
    reinterpret_cast<void (*)(uint8_t*)>(g_base + 0x4e5'9680)(sound);
}

// (Two men lay bones of same beast. Both swept ground first, then looked back to ground for each bone. Each lays his
// row in own hide now, whole row goes down at once.)
using Rows = std::array<uint64_t, 8>;
std::atomic<uintptr_t> g_lay_rows{0};
std::atomic<uint64_t> g_rows_moved{0};
void rows_laid(Rows* rows, uintptr_t beast) {
    Rows own{};
    reinterpret_cast<void (*)(Rows*, uintptr_t)>(g_lay_rows.load(std::memory_order_acquire))(&own, beast);
    // (He came because ground was bare. Not bare any more: somebody was here meanwhile.)
    static constexpr Rows BARE{};
    if (std::memcmp(rows, &BARE, sizeof BARE) != 0) g_rows_moved.fetch_add(1, std::memory_order_relaxed);
    std::memcpy(rows, &own, sizeof own);
}

// (Two ways to bring beast up to this moon, both end in same bones. Two herdsmen came with one beast each and it was same
// beast: bones of both moons in one heap. Now it is in one hand at a time.)
OneHand g_beasts;
std::atomic<uintptr_t> g_beast_ways[2];
template <size_t WAY>
uint64_t beast_led(uintptr_t beast, uintptr_t owner, uint32_t moon, uint64_t how) {
    constexpr uint64_t LONGEST_MS = 100;
    constexpr uint32_t TOLD = 8;
    return g_beasts.alone(
        beast, moon, LONGEST_MS,
        [&] {
            return reinterpret_cast<uint64_t (*)(uintptr_t, uintptr_t, uint32_t, uint64_t)>(
                g_beast_ways[WAY].load(std::memory_order_acquire))(beast, owner, moon, how);
        },
        [](uintptr_t which, uint32_t theirs, uint32_t mine) {
            static std::atomic<uint32_t> times{0};
            if (times.fetch_add(1, std::memory_order_relaxed) < TOLD)
                hle::log(Level::Info, TARGET, std::format("guard: two threads came for the animated object at {:#x}, for the frames {} and {}: one after the other",
                                                          which, theirs, mine));
        });
}
void beasts_told() {
    static uint64_t then = 0;
    const OneHand::Tally t = g_beasts.tally();
    const uint64_t moved = g_rows_moved.load(std::memory_order_relaxed), now = t.met + t.ahead + moved;
    if (now == then) return;
    then = now;
    hle::log(Level::Info, TARGET, std::format("guard: animated objects two threads came for: {} so far, {} of them not waited for any longer; rows laid by "
                                              "another meanwhile: {}", t.met, t.ahead, moved));
}

// (Killing blow wants scar to scratch call sound on. No scar: grunt for for one, squint one more sun. Still empty
// paw: blow no moon fell.)
std::atomic<uintptr_t> g_blow{0}, g_blow_kept{0};
bool has_scar(uint8_t* one) {
    const auto there = [&] { return title_found<0x504'9640>(*reinterpret_cast<const volatile uint32_t*>(one + 0x9C)) != nullptr; };
    if (there()) return true;
    using Ask = void (*)(void*, uint8_t*, uint32_t, uint32_t, uint8_t, uint8_t, uint8_t, uint8_t, int32_t);
    reinterpret_cast<Ask>(g_base + 0x52'a0c0)(*reinterpret_cast<void* const volatile*>(g_base + 0xab5'6e30), one,
                                              *reinterpret_cast<const uint16_t*>(one + 0xC0), 0x15, 1, 1, 1, 1, 5);
    if (there()) return true;
    g_times[NO_HIT_PART].fetch_add(1, std::memory_order_relaxed);
    return false;
}
void blow(uint8_t* one, uint32_t flag, uint8_t* what) {
    if (has_scar(one)) reinterpret_cast<void (*)(uint8_t*, uint32_t, uint8_t*)>(g_blow.load(std::memory_order_acquire))(one, flag, what);
}
void blow_kept(uint8_t** kept) {
    if (has_scar(*kept)) reinterpret_cast<void (*)(uint8_t**)>(g_blow_kept.load(std::memory_order_acquire))(kept);
}

// (Camp is built again. This tent wants pole and hide; one is not there: old tent stands till next time.)
std::atomic<uintptr_t> g_tent{0};
void tent_again() {
    for (const uintptr_t part : {0x7b9'7610, 0x861'5fe8})
        if (*reinterpret_cast<const volatile uintptr_t*>(g_base + part) == 0) {
            g_times[NO_PASS].fetch_add(1, std::memory_order_relaxed);
            return;
        }
    reinterpret_cast<void (*)()>(g_tent.load(std::memory_order_acquire))();
}

// (Village has 16 bowls for scrolls being read. 17th reader: chief falls dead. Now each reader gets own bowl, with mark
// scratched under it; bowl with no mark goes back on village pile.)
constexpr size_t BOWL = 0x1'0030, RIM = 16;
constexpr uint64_t MARK = 0x6C77'6F42'6E77'4F21;
void* bowl_taken(uintptr_t pile, size_t size) {
    auto* const own = size == BOWL ? static_cast<uint8_t*>(_aligned_malloc(RIM + BOWL, RIM)) : nullptr;
    if (!own) return reinterpret_cast<void* (*)(uintptr_t, size_t)>(g_base + 0x13'77e0)(pile, size);
    std::memcpy(own, &MARK, sizeof MARK);
    return own + RIM;
}
void bowl_back(uintptr_t pile, uint8_t* bowl) {
    if (bowl && std::memcmp(bowl - RIM, &MARK, sizeof MARK) == 0) {
        std::memset(bowl - RIM, 0, sizeof MARK);
        _aligned_free(bowl - RIM);
        return;
    }
    reinterpret_cast<void (*)(uintptr_t, uint8_t*)>(g_base + 0x4ea'5b80)(pile, bowl);
}
// (Who gives back must know mark before first bowl is marked. True: each has his own from here on.)
bool bowls() {
    constexpr const char* WHAT = "a block of its own for every open file";
    const std::string no = place::call(g_base + 0x9d'f7c3, {0xe8, 0xb8, 0x63, 0x4c, 0x04}, bowl_back);
    said(0x9d'f7c3, WHAT, no);
    if (!no.empty()) return false;
    const std::string none = place::call(g_base + 0x15d'bed3, {0xe8, 0x08, 0xb9, 0xb5, 0xfe}, bowl_taken);
    said(0x15d'bed3, WHAT, none);
    return none.empty();
}

// (Men past fifth: chief's list names five by name, each with his place in row and his fires. Those behind stand where
// fifth stands.)
uint32_t g_men = 5;
void place_in_row(uint32_t tribe, uint32_t man, int32_t to) {
    const auto put = reinterpret_cast<void (*)(uint32_t, uint32_t, int32_t)>(g_base + 0x57d'7800);
    put(tribe, man, to);
    if (tribe == 1 && man == 4)
        for (uint32_t i = 5; i < g_men; i++) put(tribe, i, to);
}
void fires_of(uint32_t tribe, uint32_t man, uint32_t fires) {
    const auto put = reinterpret_cast<void (*)(uint32_t, uint32_t, uint32_t)>(g_base + 0x57f'5f10);
    put(tribe, man, fires);
    if (tribe == 1 && man == 4)
        for (uint32_t i = 5; i < g_men; i++) put(tribe, i, fires);
}
// (Tribe that stirs paint and opens bags: five men, and beds for eight. Mountain with many fires sends as many as it can
// spare: fires that are his to use are counted, not all on mountain.)
void more_men() {
    size_t theirs = 0;
    const unsigned fires = vicious_hle_record_title_mask(VICIOUS_HLE_THREAD_JOBS, &theirs) != 0 && theirs != 0 ? unsigned(std::popcount(theirs)) : core::processors();
    const uint32_t men = std::clamp(std::max(fires, 2u) - 2, 5u, 8u);
    if (men == 5) return;
    constexpr uint8_t FIVE[] = {0x06, 0, 0, 0, 0x05, 0, 0, 0, 0x02, 0, 0, 0};
    const uint8_t more[] = {0x06, 0, 0, 0, uint8_t(men), 0, 0, 0, 0x02, 0, 0, 0};
    const std::string no = place::patch(g_base + 0x618'8d40, FIVE, more);
    said(0x618'8d40, "more threads for the queue that makes shaders ready and opens files", no);
    if (!no.empty()) return;
    g_men = men;
    constexpr const char* WHAT = "the added threads of that queue ranked as the fifth";
    said(0x224'19a0, WHAT, place::call(g_base + 0x224'19a0, {0xe8, 0x5b, 0x5e, 0x59, 0x03}, place_in_row));
    said(0x224'19c7, WHAT, place::call(g_base + 0x224'19c7, {0xe8, 0x44, 0x45, 0x5b, 0x03}, fires_of));
}

// (Path to painter's fire: every thing seen this moon walks on it. Herds came home and each was noted on wall too: 5,500
// notches, wall nobody looks at; scout at notch 5,501 waited forever, later herd was sent to sleep unseen. Now nobody
// notes, every herd walks. Path itself has an end: who finds no more path stays home one moon.)
std::atomic<uint32_t> g_coming{0}, g_walked_most{0};
constexpr uintptr_t PATH_END = 0x957'f170;
constexpr uint32_t STEP = 32, LONE_ONES = 64;
// (How many walk on it now; below nothing: path is not laid yet.)
int64_t walking() {
    const uint64_t far_off = reinterpret_cast<const std::atomic<uintptr_t>*>(g_base + PATH_END)->load(std::memory_order_acquire) - g_queue;
    return far_off <= uint64_t(g_queue_room) * STEP ? int64_t(far_off / STEP) : -1;
}
void herd_walks(uint8_t** scout, uint8_t* herd) {
    const auto walk = [&] { reinterpret_cast<void (*)(uint8_t**, uint8_t*)>(g_base + 0x4f2'aad0)(scout, herd); };
    auto& many = *reinterpret_cast<uint32_t*>(herd + 4);
    if (many == 0 || *reinterpret_cast<const uintptr_t*>(*scout + 0x2'8578) != g_base + PATH_END || walking() < 0) return walk();
    // (He says how many he brings before he looks. Others look and see his too.)
    uint32_t go = many;
    for (;;) {
        const uint64_t others = g_coming.fetch_add(go, std::memory_order_acq_rel);
        const uint64_t full = uint64_t(std::max<int64_t>(walking(), 0)) + others + LONE_ONES;
        const uint32_t left = full < g_queue_room ? uint32_t(g_queue_room - full) : 0;
        if (left >= go) break;
        g_coming.fetch_sub(go, std::memory_order_acq_rel);
        go = left;
    }
    if (go < many) {
        g_times[FULL_PATH].fetch_add(many - go, std::memory_order_relaxed);
        many = go;
    }
    walk();
    g_coming.fetch_sub(go, std::memory_order_acq_rel);
}
// (Lone one looks only: 64 steps are kept for lone ones, and no more hunters than that are awake.)
std::atomic<uintptr_t> g_lone{0};
uint64_t lone_walks(uintptr_t thing) {
    if (const int64_t now = walking(); now >= 0 && uint64_t(now) + g_coming.load(std::memory_order_acquire) + LONE_ONES >= g_queue_room) {
        g_times[FULL_PATH].fetch_add(1, std::memory_order_relaxed);
        return 0;
    }
    return reinterpret_cast<uint64_t (*)(uintptr_t)>(g_lone.load(std::memory_order_acquire))(thing);
}
// (New moon, path is swept: before that, how far did they reach.)
void* path_swept(void* wall, int with, size_t wide) {
    if (const int64_t now = walking(); now > g_walked_most.load(std::memory_order_relaxed)) g_walked_most.store(uint32_t(now), std::memory_order_relaxed);
    return reinterpret_cast<void* (*)(void*, int, size_t)>(g_base + 0x5f4'0580)(wall, with, wide);
}
void path() {
    if (constexpr const char* WHAT = "every group of things goes to the scene, noted or not";
        all_there(WHAT, {{0x4f2'ab0c, {0x8b, 0x4f, 0x04, 0x48, 0x8b, 0x03}}, {0x4f2'ab32, {0xf0, 0x48, 0x0f, 0xc7, 0x0f}},
                         {0x4f2'ab49, {0xf0, 0xff, 0x00, 0x48, 0x83, 0xc4, 0x20, 0x5b, 0x5f, 0x5e, 0xc3}}}))
        patch(WHAT, 0x4f2'ab0c, {0x8b, 0x4f, 0x04}, {0xeb, 0x3e, 0x90});
    said(0x4f2'aa90, NAMES[FULL_PATH], place::call(g_base + 0x4f2'aa90, {0xe8, 0x3b, 0x00, 0x00, 0x00}, herd_walks));
    said(0x25e'6310, NAMES[FULL_PATH],
         place::detour(g_base + 0x25e'6310, std::initializer_list<uint8_t>{0x56, 0x57, 0x53, 0xb8, 0x20, 0x00, 0x00, 0x00}, lone_walks, g_lone));
    said(0xe4'9d13, "how full the scene's queue gets", place::call(g_base + 0xe4'9d13, {0xe8, 0x68, 0x68, 0x0f, 0x05}, path_swept));
}

// (How high heaps got, looked at when they are about to be thrown back.)
std::atomic<uintptr_t> g_throw{0};
std::atomic<uint32_t> g_bones_most[2]{};
constexpr size_t BONES_ROOM = 1 << 18;
void bones_go() {
    for (size_t h = 0; h < 2; h++)
        if (const uint32_t now = *reinterpret_cast<const volatile uint32_t*>(g_base + 0x8fc'0174 + 4 * h);
            now > g_bones_most[h].load(std::memory_order_relaxed))
            g_bones_most[h].store(now, std::memory_order_relaxed);
    reinterpret_cast<void (*)()>(g_throw.load(std::memory_order_acquire))();
}

// (Two heaps of bones to throw back when hunt is over, 40,000 a heap, two moons of each. Bone 40,001 fell on neighbour's
// fire. New heaps beside cave, 262,144 a moon: eight grunts told where heap lies and how far next moon's is.)
void bones_thrown_back() {
    constexpr size_t OLD = 40'000, ROOM = BONES_ROOM;
    constexpr auto moon = [](size_t bones) { return 8 + 4 * bones; };
    struct Grunt {
        uint32_t at;
        std::array<uint8_t, 3> head;
        bool where;
    };
    struct Heap {
        uint32_t lay;
        Grunt grunts[4];
    };
    static constexpr Heap HEAPS[] = {
        {0x8f2'3d30, {{0xb'44b5, {0x4c, 0x8d, 0x0d}, true}, {0x524'4dc6, {0x48, 0x8d, 0x3d}, true},
                      {0xb'44d3, {0x4d, 0x69, 0xc0}, false}, {0x524'4de6, {0x48, 0x69, 0xc0}, false}}},
        {0x8f7'1f50, {{0xb'4485, {0x4c, 0x8d, 0x05}, true}, {0x524'4ea3, {0x48, 0x8d, 0x35}, true},
                      {0xb'449a, {0x48, 0x69, 0xd2}, false}, {0x524'4ebd, {0x48, 0x69, 0xc0}, false}}}};
    constexpr const char* WHAT = "room for 262,144 returns in a frame";
    const uintptr_t home = vicious_loader_near_block(g_base, 0xb07'0000, std::size(HEAPS) * 2 * moon(ROOM));
    if (home == 0) return said(HEAPS[0].lay, WHAT, "no free room near it");
    std::vector<std::pair<uintptr_t, std::array<std::array<uint8_t, 7>, 2>>> words;
    for (size_t h = 0; h < std::size(HEAPS); h++)
        for (const Grunt& g : HEAPS[h].grunts) {
            const uintptr_t at = g_base + g.at;
            const auto word = [&](int64_t value) {
                std::array<uint8_t, 7> w{g.head[0], g.head[1], g.head[2]};
                const int32_t v = int32_t(value);
                std::memcpy(w.data() + 3, &v, 4);
                return w;
            };
            const int64_t behind = int64_t(at + 7);
            words.push_back({at, {word(g.where ? int64_t(g_base + HEAPS[h].lay) - behind : int64_t(moon(OLD))),
                                  word(g.where ? int64_t(home + h * 2 * moon(ROOM)) - behind : int64_t(moon(ROOM)))}});
        }
    // (All eight, or none: half told, half throws on old heap.)
    for (const auto& [at, w] : words)
        if (std::memcmp(reinterpret_cast<const void*>(at), w[0].data(), 7) != 0) return said(uintptr_t(at - g_base), WHAT, "other code");
    for (size_t i = 0; i < words.size(); i++) {
        const auto& [at, w] = words[i];
        const std::string no = place::patch(at, {w[0].data(), 7}, {w[1].data(), 7});
        if (no.empty()) continue;
        while (i-- > 0) place::patch(words[i].first, {words[i].second[1].data(), 7}, {words[i].second[0].data(), 7});
        return said(uintptr_t(at - g_base), WHAT, no);
    }
    said(HEAPS[0].lay, WHAT, {});
    said(0x524'4d50, "how many returns a frame has",
         place::detour(g_base + 0x524'4d50, std::initializer_list<uint8_t>{0x41, 0x57, 0x41, 0x56, 0x41, 0x54}, bones_go, g_throw));
}

// (Two men walk along same drying rack, both take down same hide, both burn it. One man at rack now, other waits outside.
// Man who waits five suns goes in anyway, and nobody waits after him.)
std::atomic<uintptr_t> g_rack{0};
void rack_walk() {
    static std::atomic<DWORD> inside{0};
    static std::atomic<bool> no_more{false};
    static std::atomic<uint32_t> waited{0};
    const DWORD me = GetCurrentThreadId();
    const auto in = [&] {
        DWORD none = 0;
        return inside.compare_exchange_strong(none, me, std::memory_order_acquire);
    };
    bool mine = in();
    if (!mine && inside.load(std::memory_order_relaxed) != me && !no_more.load(std::memory_order_relaxed)) {
        const uint64_t since = GetTickCount64();
        for (uint32_t i = 0; !(mine = in()) && GetTickCount64() - since < 5'000; i++) i < 64 ? void(SwitchToThread()) : Sleep(1);
        const uint32_t n = waited.fetch_add(1, std::memory_order_relaxed) + 1;
        if (!mine)
            no_more.store(true, std::memory_order_relaxed),
                hle::log(Level::Warn, TARGET, "guard: a pass over the things given back waited 5 s for another; no pass waits any more in this run");
        else if ((n & (n - 1)) == 0)
            hle::log(Level::Info, TARGET, std::format("guard: a pass over the things given back waited for another, {} ms (time {} of the run)",
                                                      GetTickCount64() - since, n));
    }
    reinterpret_cast<void (*)()>(g_rack.load(std::memory_order_acquire))();
    if (mine) inside.store(0, std::memory_order_release);
}

// (Dawn painting on cave wall. Painter comes before paint is stirred, dips in nothing, falls. No paint yet: no painting
// this breath.)
// (Painter of waiting hide also carries. Before each hide he asks "is it time?", and answer came only when it was: he stood
// there most of each beat, load on back. Now he hears "not yet" at once and carries on; sixty hides in a breath stay.)
uint8_t too_soon() {
    constexpr int64_t BEAT_US = 16'600;
    static std::atomic<int64_t> last{0};
    static const int64_t tick = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return std::max<int64_t>(1, f.QuadPart / 1'000'000);
    }();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (now.QuadPart - last.load(std::memory_order_relaxed) >= BEAT_US * tick) {
        last.store(now.QuadPart, std::memory_order_relaxed);
        return 0;
    }
    // (Tenth of a blink of sleep: carriers want fire more. Before land shows elder is woken by it, he looks at once.)
    if (vicious_hle_loading_rest() != 0) return 1;
    static thread_local const HANDLE timer =
        CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_MODIFY_STATE | SYNCHRONIZE);
    LARGE_INTEGER due;
    due.QuadPart = -1'000;
    if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, 20);
    else SwitchToThread();
    return 1;
}

void dawn_painted(uintptr_t wall, uint32_t alive) {
    static std::atomic<uint32_t> early{0};
    if (*reinterpret_cast<const volatile uint8_t*>(g_base + 0x8fc'017c) != 1) {
        if (early.fetch_add(1, std::memory_order_relaxed) == 0)
            hle::log(Level::Info, TARGET, "guard: the loading picture is drawn once the memory its draws take is there");
        return;
    }
    if (early.load(std::memory_order_relaxed) != 0)
        if (const uint32_t n = early.exchange(0, std::memory_order_relaxed))
            hle::log(Level::Info, TARGET, std::format("guard: the loading picture is drawn from here on, {} frames without it", n));
    reinterpret_cast<void (*)(uintptr_t, uint32_t)>(g_base + 0x12'2190)(wall, alive);
}

// (Elder says how many pens for whole beasts, how many pegs for names. Too few when far herds come home: gate falls on
// herdsman. Never fewer than told here; elder may say more.)
template <uint32_t LEAST>
uint32_t pens(uintptr_t book, uint32_t leaves, uint32_t name, uint32_t otherwise) {
    const uint32_t said_by_elder =
        reinterpret_cast<uint32_t (*)(uintptr_t, uint32_t, uint32_t, uint32_t)>(g_base + 0x50c'ef40)(book, leaves, name, otherwise);
    hle::log(Level::Info, TARGET, std::format("guard: a pool of {} places is made with {}", said_by_elder, std::max(said_by_elder, LEAST)));
    return std::max(said_by_elder, LEAST);
}
// (Two rows more, that go with names: who asked, and for what. Four times elder's word, or eight bags of leather more, or
// as many as their marks can tell apart.)
template <uint32_t WIDE, uint32_t MOST>
uint32_t rows(uintptr_t book, uint32_t leaves, uint32_t name, uint32_t otherwise) {
    const uint32_t said_by_elder =
        reinterpret_cast<uint32_t (*)(uintptr_t, uint32_t, uint32_t, uint32_t)>(g_base + 0x50c'ef40)(book, leaves, name, otherwise);
    const uint64_t more = std::min<uint64_t>(uint64_t(said_by_elder) * 3, (8u << 20) / WIDE);
    const uint32_t many = std::max(said_by_elder, uint32_t(std::min<uint64_t>(said_by_elder + more, MOST)));
    hle::log(Level::Info, TARGET, std::format("guard: a pool of {} places is made with {}", said_by_elder, many));
    return many;
}
// (Elder is asked by name just before. Another name: another row, hands off.)
bool asks_elder_for(uintptr_t rva, uint32_t name) {
    uint8_t want[6] = {0x41, 0xB8};
    std::memcpy(want + 2, &name, 4);
    return std::memcmp(reinterpret_cast<const void*>(g_base + rva), want, sizeof want) == 0;
}
void bigger_pools() {
    constexpr const char *OBJECTS = "room for 3,000 whole objects", *NAMED = "room for 60,000 names",
                         *ASKED = "more room to note what files are asked for", *OTHER = "other code";
    const auto grown = [](uintptr_t rva, uintptr_t asks, uint32_t name, const char* what, const uint8_t (&old)[5], place::Hook hook) {
        said(rva, what, asks_elder_for(asks, name) ? place::call(g_base + rva, old, hook) : std::string(OTHER));
    };
    // (All rows lie in one tent, tent is sewn wider first: by sixteen bags. Two tents, one for each kind of winter.)
    struct Tent {
        uintptr_t at;
        uint64_t wide;
    };
    static constexpr Tent TENTS[] = {{0x618'62d0, 0x2540'0000}, {0x618'6280, 0x1020'0000}};
    constexpr uint64_t WIDER = 16 << 20;
    bool sewn = true;
    for (const Tent& t : TENTS) sewn = sewn && std::memcmp(reinterpret_cast<const void*>(g_base + t.at), &t.wide, 8) == 0;
    std::string why = sewn ? "" : OTHER;
    for (size_t i = 0; i < std::size(TENTS) && why.empty(); i++) {
        const uint64_t wide = TENTS[i].wide + WIDER;
        const auto bytes = [](const uint64_t& v) { return place::Code(reinterpret_cast<const uint8_t*>(&v), 8); };
        why = place::patch(g_base + TENTS[i].at, bytes(TENTS[i].wide), bytes(wide));
        if (!why.empty() && i == 1) place::patch(g_base + TENTS[0].at, bytes(TENTS[0].wide + WIDER), bytes(TENTS[0].wide));
    }
    grown(0x5bb'10e0, 0x5bb'10cd, 0x3cf9'06e1, OBJECTS, {0xe8, 0x5b, 0xde, 0x51, 0xff}, pens<3'000>);
    grown(0x5dc'1020, 0x5dc'100d, 0xfd0c'01ef, NAMED, {0xe8, 0x1b, 0xdf, 0x30, 0xff}, pens<60'000>);
    if (!why.empty()) return said(0x618'6280, ASKED, why);
    grown(0x5b1'3b20, 0x5b1'3b0d, 0x7dba'9e3a, ASKED, {0xe8, 0x1b, 0xb4, 0x5b, 0xff}, rows<0x10, 0xfff0>);
    grown(0x1d4'b890, 0x1d4'b87d, 0x77e9'2dfa, ASKED, {0xe8, 0xab, 0x36, 0x38, 0x03}, rows<0x30, 0x3'fff0>);
}

// (Row of pens as big beast keeps it: hide it lies on, how wide one is, how many, how many full.)
struct Pens {
    uintptr_t hide;
    uint32_t wide, many;
    std::atomic<uint32_t> full;
};
static_assert(offsetof(Pens, many) == 0xC && offsetof(Pens, full) == 0x10);
constexpr uintptr_t OBJECT_PENS = 0x98f'1478, NAME_PENS = 0x98d'26a0, ASKING_PENS = 0x98c'c208, WANTED_PENS = 0x98c'c210;
const Pens* pens_at(uintptr_t where) { return *reinterpret_cast<const Pens* const volatile*>(g_base + where); }

// (All pens full, and big beast fell dead at gate. Now gate stays shut: he who came goes home and comes again. Three
// gates have own way home. Fourth one opens in middle of a herd: so herd is counted before, with herds still at gate.)
struct Wanted {
    const uint64_t* names;
    uint32_t many;
};
std::atomic<uintptr_t> g_ask{0};
std::atomic<uint32_t> g_at_gate{0};
uintptr_t asked_for(const Wanted* wanted, uint32_t flags, uint32_t how, uint8_t now) {
    const uint32_t many = wanted->many, all = g_at_gate.fetch_add(many, std::memory_order_acq_rel) + many;
    const Pens* const pens = pens_at(WANTED_PENS);
    uintptr_t made = 0;
    if (!pens || all <= pens->many - std::min(pens->many, pens->full.load(std::memory_order_acquire)))
        made = reinterpret_cast<uintptr_t (*)(const Wanted*, uint32_t, uint32_t, uint8_t)>(g_ask.load(std::memory_order_acquire))(wanted, flags, how, now);
    g_at_gate.fetch_sub(many, std::memory_order_acq_rel);
    if (made == 0 && many != 0) g_times[NO_ASKING].fetch_add(1, std::memory_order_relaxed);
    return made;
}
void penned(uintptr_t what, uint32_t* pen) {
    reinterpret_cast<void (*)(uintptr_t, uint32_t*)>(g_base + 0x515'5340)(what, pen);
    if (pen[0] == 0 && pen[2] == 0x1'fffe) g_times[NO_PEN].fetch_add(1, std::memory_order_relaxed);
}
void shut_gates() {
    constexpr const char* WHAT = "a full list turns away instead of ending the game";
    struct Gate {
        uintptr_t at;
        std::vector<uint8_t> old, now;
    };
    const Gate gates[] = {{0x3e4'25da, {0xcc, 0x48, 0xc7, 0x44, 0x24, 0x20, 0, 0, 0, 0}, {0x31, 0xc0, 0xe9, 0xff, 0x02, 0, 0, 0xcc, 0xcc, 0xcc}},
                          {0x3e4'2a8d, {0xcc, 0x31, 0xf6}, {0xeb, 0xf7, 0xcc}},
                          {0x515'566b, {0xcc, 0x31, 0xff, 0xe9, 0x65, 0xfd, 0xff, 0xff}, {0x31, 0xc9, 0xeb, 0xe5, 0xcc, 0xcc, 0xcc, 0xcc}}};
    for (const Gate& g : gates)
        if (std::memcmp(reinterpret_cast<const void*>(g_base + g.at), g.old.data(), g.old.size()) != 0) return said(g.at, WHAT, "other code");
    for (const Gate& g : gates) said(g.at, WHAT, place::patch(g_base + g.at, g.old, g.now));
    said(0x3e4'29c0, NAMES[NO_ASKING],
         place::detour(g_base + 0x3e4'29c0, std::initializer_list<uint8_t>{0x41, 0x56, 0x56, 0x57, 0x55, 0x53}, asked_for, g_ask));
    said(0x4b'dd74, NAMES[NO_PEN], place::call(g_base + 0x4b'dd74, {0xe8, 0xc7, 0x75, 0xc9, 0x04}, penned));
}
// (How full they were at worst. Said loud at nine tenths and at brim, else once in thirty looks if it grew.)
void pens_watched() {
    struct Row {
        const char* what;
        uintptr_t at;
        uint32_t most, loud;
    };
    static Row pens[] = {{"objects", OBJECT_PENS, 0, 0}, {"names", NAME_PENS, 0, 0}, {"requests", ASKING_PENS, 0, 0}, {"their files", WANTED_PENS, 0, 0}};
    static Row tents[] = {{"main heap", 0x71c'1560, 0, 0}, {"heap of the lists", 0x744'38b0, 0, 0}};
    static Row walked{"things in a frame", 0, 0, 0};
    static Row bones[] = {{"records given back in a frame", 0, 0, 0}, {"constants given back in a frame", 0, 0, 0}};
    static uint32_t looks = 0;
    static bool grew = false;
    std::string line;
    const auto look = [&](Row& r, uint64_t full, uint64_t many, uint64_t brim, const char* unit) {
        if (many == 0) return;
        if (full > r.most) r.most = uint32_t(full), grew = true;
        const uint64_t part = full * 100 / many;
        if (const uint32_t loud = part >= brim ? 2 : part >= 90 ? 1 : 0; loud > r.loud) {
            r.loud = loud;
            hle::log(Level::Warn, TARGET, std::format("guard: the title's {}: {} of {}{} in use", r.what, full, many, unit));
        }
        line += std::format("{}{} {} of {}{}", line.empty() ? "" : ", ", r.what, r.most, many, unit);
    };
    for (Row& r : pens)
        if (const Pens* const p = pens_at(r.at)) look(r, p->full.load(std::memory_order_relaxed), p->many, 100, "");
    look(walked, g_walked_most.load(std::memory_order_relaxed), g_queue_room, 100, "");
    if (g_throw.load(std::memory_order_relaxed))
        for (size_t h = 0; h < 2; h++) look(bones[h], g_bones_most[h].load(std::memory_order_relaxed), BONES_ROOM, 100, "");
    for (Row& r : tents) {
        const auto word = [&](uintptr_t at) { return *reinterpret_cast<const volatile uint64_t*>(g_base + r.at + at); };
        const uint64_t wide = word(0x1230), least = word(0x1248);
        look(r, (wide - std::min(wide, least)) >> 20, wide >> 20, 97, " MB");
    }
    if (++looks % 30 != 0 || !grew) return;
    grew = false;
    hle::log(Level::Info, TARGET, "guard: most in use so far of the title's " + line);
}

// (Cave mouths in sight, at worst. Past old end of counting it is worth a word.)
std::atomic<uint32_t> g_mouths_most{0};
void mouths_seen() {
    if (const uint32_t now = *reinterpret_cast<const volatile uint32_t*>(g_base + 0x753'28b8); now > g_mouths_most.load(std::memory_order_relaxed)) {
        const uint32_t before = g_mouths_most.exchange(now, std::memory_order_relaxed);
        if (now > 255 && before / 50 != now / 50) hle::log(Level::Info, TARGET, std::format("guard: {} doors in sight in one frame, the most so far", now));
    }
    reinterpret_cast<void (*)()>(g_base + 0x4d'b220)();
}

// (Two who go for food ask first how much is eaten, take that from pot, and never look whether it is below none: pot
// eaten past its rim looked like pot without end to them, and they shouted for all of it, in vain. So never more is told
// than pot holds. Third one that asks gives food back: he is told truth.)
uint64_t eaten_told() {
    const auto read = [](uintptr_t rva) { return *reinterpret_cast<const volatile uint64_t*>(g_base + rva); };
    const uint64_t eaten = read(0x98d'26d8);
    return vicious_gpu_pager_lends() ? eaten : std::min(eaten, read(0x9c3'e060));
}

void missing_things() {
    const bool led = core::step_on("A1");
    if (led) work_list(), empty_request();
    const bool own_bowls = bowls();
    if (core::step_on("A3")) bigger_pools(), shut_gates();
    if (core::step_on("A5")) bones_thrown_back();
    // (Each man in row stands from where man before him ends. First man has nobody before him: he looked at far side of
    // world. First one: nothing.)
    if (core::step_on("A7")) {
        size_t out, first;
        Code c;
        c.op({0x80, 0x7C, 0x24, 0x36, 0x00}).jump(0x74, out).op({0x45, 0x85, 0xF6}).jump(0x74, first);  // cmp byte [rsp+36h],0; test r14d,r14d
        c.op({0x45, 0x8D, 0x46, 0xFF, 0x66, 0x47, 0x2B, 0x4C, 0x47, 0x18});                             // lea r8d,[r14-1]; sub r9w,[r15+r8*2+18h]
        c.here(out).ret();
        c.here(first).op({0x66, 0x45, 0x31, 0xC9}).ret();                                               // xor r9w,r9w
        said(0xf'd188, "the first level of a texture has none before it",
             place::stub(g_base + 0xf'd188, std::initializer_list<uint8_t>{0x80, 0x7c, 0x24, 0x2e, 0x00, 0x74, 0x0a, 0x45, 0x8d, 0x46, 0xff, 0x66, 0x47, 0x2b, 0x4c, 0x47, 0x18}, c.bytes()));
    }
    // (Counter of cave mouths has fingers for 255. Mouth 256: back to none, he counts till mountains fall. Now he counts
    // on whole herd's fingers. First grunt alone changes nothing.)
    // (And beside it finger for "was there a mouth with both marks": each such mouth moved it on, 256 of them and it stood
    // at none again. One is enough: up it stays.)
    if (constexpr const char* WHAT = "doors in sight counted past 255";
        core::step_on("A6") && all_there(WHAT, {{0x4d'b3bc, {0x44, 0x8b, 0x25, 0xf5, 0x74, 0x05, 0x07}}, {0x4d'b448, {0x45, 0x31, 0xf6}}, {0x4d'b4e2, {0x41, 0x0f, 0xb6, 0xc6}},
                         {0x4d'b549, {0x44, 0x89, 0x74, 0x24, 0x58}}, {0x4d'bd4e, {0x41, 0xfe, 0xc6, 0x41, 0x0f, 0xb6, 0xc6}},
                         {0x4d'bd7e, {0x41, 0xfe, 0xc0, 0x44, 0x89, 0x84, 0x24, 0x80, 0x00, 0x00, 0x00}}})) {
        patch(WHAT, 0x4d'b4e2, {0x41, 0x0f, 0xb6, 0xc6}, {0x44, 0x89, 0xf0, 0x90});
        patch(WHAT, 0x4d'bd4e, {0x41, 0xfe, 0xc6, 0x41, 0x0f, 0xb6, 0xc6}, {0x41, 0xff, 0xc6, 0x44, 0x89, 0xf0, 0x90});
        patch(WHAT, 0x4d'bd7e, {0x41, 0xfe, 0xc0}, {0x41, 0xb0, 0x01});
        said(0x4d'b077, "how many doors a frame has", place::call(g_base + 0x4d'b077, {0xe8, 0xa4, 0x01, 0x00, 0x00}, mouths_seen));
    }
    if (core::step_on("A4")) path();
    if (core::step_on("C1")) {
        constexpr const char* WHAT = "a pool past its size is not taken for an endless one";
        said(0x1b'2bfc, WHAT, place::call(g_base + 0x1b'2bfc, {0xe8, 0x1f, 0xb9, 0x4c, 0x00}, eaten_told));
        said(0x67'e4ce, WHAT, place::call(g_base + 0x67'e4ce, {0xe8, 0x4d, 0x00, 0x00, 0x00}, eaten_told));
    }
    const auto detour = [](Guard g, uintptr_t rva, std::initializer_list<uint8_t> entry, place::Hook hook, std::atomic<uintptr_t>& kept) {
        said(rva, NAMES[g], place::detour(g_base + rva, {entry.begin(), entry.size()}, hook, kept));
    };
    if (led) {
        said(0x28c'deb8, NAMES[NO_KIND], place::call(g_base + 0x28c'deb8, {0xe8, 0x63, 0xf3, 0xff, 0xff}, kind_of));
        said(0x6d'906d, NAMES[NO_EFFECT], place::call(g_base + 0x6d'906d, {0xe8, 0x0e, 0x06, 0x78, 0x04}, sound_mixed));
        said(0x523'c690, "an animated object's rows laid whole",
             place::detour(g_base + 0x523'c690, std::initializer_list<uint8_t>{0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x45, 0x31, 0xc0}, rows_laid, g_lay_rows));
        for (const auto& [rva, hook, way] : {std::tuple{0x35b'3b30, beast_led<0>, 0}, std::tuple{0x3a'df90, beast_led<1>, 1}})
            said(rva, "an animated object in one thread's hand at a time",
                 place::detour(g_base + rva, std::initializer_list<uint8_t>{0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53}, hook,
                               g_beast_ways[way]));
        detour(NO_HIT_PART, 0x2b8'31e0, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54}, blow, g_blow);
        detour(NO_HIT_PART, 0x3bb'31a0, {0x41, 0x57, 0x41, 0x56, 0x56}, blow_kept, g_blow_kept);
        detour(NO_PASS, 0x577'd3c0, {0x41, 0x56, 0x56, 0x57, 0x55}, tent_again, g_tent);
    }
    if (core::step_on("A8"))
        said(0x9d'cac0, "one thread at a time goes over the things given back",
             place::detour(g_base + 0x9d'cac0, std::initializer_list<uint8_t>{0x41, 0x57, 0x41, 0x56, 0x41, 0x55}, rack_walk, g_rack));
    // (More men open more scrolls at once: only where each has bowl of his own.)
    if (own_bowls && core::step_on("E6")) more_men();
    if (core::step_on("E1"))
        said(0x4fd'1b5f, "the load does not wait for its pictures",
             place::call(g_base + 0x4fd'1b5f, {0xe8, 0xcc, 0xe9, 0x14, 0xfb}, too_soon));
    if (core::step_on("A11"))
        said(0x4fd'1c39, "the loading picture once its memory is there",
             place::call(g_base + 0x4fd'1c39, {0xe8, 0x52, 0x05, 0x15, 0xfb}, dawn_painted));
}

void event_waits() {
    g_times[NO_EVENT].fetch_add(1, std::memory_order_relaxed);
    if (!SwitchToThread()) Sleep(1);
}
void events() {
    const auto one = [](uintptr_t rva, uintptr_t mask, uintptr_t set, const std::vector<uint8_t>& old,
                        std::initializer_list<uint8_t> before, std::initializer_list<uint8_t> after) {
        std::vector<uint8_t> now;
        const auto op = [&](std::initializer_list<uint8_t> bytes) { now.insert(now.end(), bytes); };
        // Grunt whose tail four pebbles how far away big beast+`to`.
        const auto of = [&](std::initializer_list<uint8_t> bytes, uintptr_t to) {
            op(bytes);
            const uint32_t away = uint32_t(to - (rva + now.size() + 4));
            for (int k = 0; k < 4; k++) now.push_back(uint8_t(away >> (8 * k)));
        };
        of({0x48, 0x8B, 0x05}, mask);                                         // mov rax,[free]
        const size_t again = now.size();
        op({0xC4, 0xE2, 0xE8, 0xF3, 0xC8, 0x72, 0});                          // Blsr rdx,rax; jc empty paw
        const size_t none = now.size();
        op({0xF3, 0x48, 0x0F, 0xBC, 0xC8});                                   // Tzcnt rcx,rax
        of({0xF0, 0x48, 0x0F, 0xB1, 0x15}, mask);                             // lock cmpxchg [free],rdx
        op({0x75, 0});
        now.back() = uint8_t(again - now.size());                             // Jne one more sun
        op(before);
        of({0x48, 0x8D, 0x05}, set);                                          // lea rax,[the set]
        op(after);
        op({0xC3});
        const size_t wait = now.size();
        now[none - 1] = uint8_t(wait - none);
        if (wait + 5 > old.size()) return said(rva, NAMES[NO_EVENT], "no room");
        now.resize(old.size(), 0xCC);
        if (std::string why = place::patch(g_base + rva, old, now); !why.empty()) return said(rva, NAMES[NO_EVENT], why);
        // (trick's dawn: shouter's stone stack, less bring home footpath this rock)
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

// Big beast's chores fixed tally of plants. With empty paw loose big beast tries for two thirds of two and freezes
// big beast: when each hunter that toils chores asleep itself grunting for for plant, empty paw ever wanders in home.
// Behind few tries plant of two put away tossed, whose chores wander in home to it.
struct JobPool {
    uint8_t* base;
    uint32_t size, count;
    std::atomic<uint32_t> used;
    uint32_t _14;
    void* watched;
    std::atomic<uint64_t> head;  // (head loose plant, how many moons one wandered in home up hill it)
    uint32_t* next;
    uint32_t taken;
};
static_assert(offsetof(JobPool, used) == 0x10 && offsetof(JobPool, head) == 0x20 && offsetof(JobPool, taken) == 0x30);
class SpareJobs {
public:
    static constexpr size_t SIZE = 0x140, PLACES = 65536, STEP = 256;
    // Room for footpaths lone; cave as it hungered for.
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
        // (chore grunted for for by plant among big beast's can just one of big beast's)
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
        // Tossed home head: without it no other plant tossed out. (rsi chore)
        Code c;
        c.op({0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xF1, 0x48, 0xB8}).address(reinterpret_cast<uintptr_t>(&job_given));
        c.op({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x28, 0x84, 0xC0}).jump(0x75, a);          // One of spare ones
        c.op({0x48, 0xB8}).address(g_base + 0x764'a8f0).op({0x48, 0x8B, 0x08}).ret();  // mov rcx,[the title's]
        c.here(a).leave().go(0x256'fdf5);
        const std::string why = place::stub(g_base + 0x256'fd63, places[1].old, c.bytes());
        said(0x256'fd63, NAMES[NO_JOB], why);
        if (!why.empty()) return;
    }
    {
        // (r12 big beast's chores, rsi what grunted for for)
        Code c;
        c.leave().op({0x48, 0x83, 0xEC, 0x20, 0x4C, 0x89, 0xE1, 0x8B, 0x56, 0x08, 0x48, 0xB8});  // mov rcx,r12; mov edx,[rsi+8]
        c.address(reinterpret_cast<uintptr_t>(&job_taken));
        c.op({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x20, 0x48, 0x89, 0xC3}).go(0x5'4a45);               // mov rbx,rax
        stub(NO_JOB, 0x5'4982, {0x4c, 0x89, 0x74, 0x24, 0x28}, c);
    }
}

// Five plants where big beast lay or sweep one feather one more sun each sunrise, most sun times it stand so old
// news. On leaf clutched sniff-just (PC whose fire spirit no can lie in Camp's cave) each such put away stumble. So:
// squint head, scratch just what other. Same pebbles in cave behind. Feathers of processor cold at all five.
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
    // Grey land's things destroyed one by one from trail: destroying one can grab others with it, and big beast
    // breaks at one that trotted. (Out thru trick's own dusk, with 0.)
    {
        Code c;
        c.op({0x84, 0xC0}).jump(0x74, a).ret();  // test al,al; je gone; ret
        c.here(a).counted(GONE_OBJECT).leave().op({0x31, 0xC0, 0x48, 0x83, 0xC4, 0x30, 0x5B, 0x5F, 0x5E}).ret();
        stub(GONE_OBJECT, 0x81'0bbe, {0x84, 0xc0, 0x75, 0x01, 0xcc}, c);
    }
    // (Piece is given back while somebody still chews on it: it stays with him, chief does not fall over it.)
    if (core::step_on("A9")) {
        Code c;
        c.op({0x84, 0xC0}).jump(0x75, a).counted(PIECE_KEPT).here(a).ret();  // test al,al; jne out
        stub(PIECE_KEPT, 0x1bb'6867, {0x84, 0xc0, 0x75, 0x01, 0xcc}, c);
    }
    // Fat element pond: home to where trick echos 0 for empty paw.
    patch("a full element pool answers none", 0xc3'263b, {0x31, 0xff, 0xe9, 0xa6, 0, 0, 0, 0xcc, 0x31, 0xff},
          {0x31, 0xff, 0xe9, 0xa6, 0, 0, 0, 0xeb, 0xf7, 0xcc});
    said(0x5e8'aea2, "the object pool made", place::call(g_base + 0x5e8'aea2, {0xe8, 0x59, 0x0f, 0x84, 0xfb}, &object_pool_made));
    // Feather lay in thing of thing pond: empty paw for no thing.
    patch("a flag of no object", 0x43'b750, {0x88, 0x11, 0xc3, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc},
          {0x48, 0x85, 0xc9, 0x74, 0x02, 0x88, 0x11, 0xc3});
    // Sunrise watch's breakpoint, met when streaming empty paw to toss home: on to one behind squint, as with
    // debugger.
    patch("the frame watch's stop", 0x227'9daa, {0xcc, 0xeb, 0x94}, {0x90, 0xeb, 0x94});
    // Ground sniff behind teleport: tally that rock, trail trotted.
    {
        // (big beast's jump at tail of trots by feathers this walks off: over trail for tally of 0)
        Code c;
        c.op({0x0F, 0xB7, 0x5E, 0x1E, 0x66, 0x85, 0xDB}).jump(0x74, a);  // movzx ebx,[rsi+1Eh]; test bx,bx; je done
        c.op({0x48, 0x83, 0x3E, 0x00}).jump(0x75, b);                    // cmp qword [rsi],0; jne done
        c.counted(NO_CONTACTS, true).op({0x31, 0xDB});                    // xor ebx,ebx
        c.here(a).here(b).ret();
        stub(NO_CONTACTS, 0x33a'e923, {0x0f, 0xb7, 0x5e, 0x1e, 0x66, 0x85, 0xdb}, c);
    }
    // Pond's scan grunts for carving for bounds: hollow box (least up hill most) for one without, that scan dances
    // over.
    {
        alignas(16) static constexpr float EMPTY[8] = {1, 1, 1, 1, -1, -1, -1, -1};
        Code c;
        c.op({0x48, 0x85, 0xC9}).jump(0x74, a).op({0x48, 0x8D, 0x41, 0x70}).ret();  // lea rax,[rcx+70h]
        c.here(a).counted(NO_BOUNDS).op({0x48, 0xB8}).address(reinterpret_cast<uintptr_t>(EMPTY)).ret();
        stub(NO_BOUNDS, 0x50e'7329, {0xe8, 0xe2, 0x02, 0, 0}, c);
    }
    // Two shouts thru thing's trick stone table: empty paw for no thing or hollow stone table.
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
    // Totem unpacked (rcx, to rdx) that no that rock: hollow one.
    {
        Code c;
        c.op({0x48, 0x85, 0xC9}).jump(0x74, a).op({0x44, 0x0F, 0xB6, 0x49, 0x08}).ret();  // movzx r9d,byte [rcx+8]
        c.here(a).counted(NO_DESCRIPTOR).leave().op({0x31, 0xC0, 0x48, 0x89, 0x02, 0x48, 0x89, 0x42, 0x08, 0x48, 0x89,
                                                     0x42, 0x18, 0x5B, 0x5F, 0x5E, 0x41, 0x5E, 0x41, 0x5F});
        c.ret();
        stub(NO_DESCRIPTOR, 0x10'8557, {0x44, 0x0f, 0xb6, 0x49, 0x08}, c);
    }
    // Queued chore gallop by thing (r15, knot at +10h): one whose thing destroyed meanwhile no trick stone table of
    // big beast's, and knot no moon loose. On at tail of chore.
    {
        Code c;
        c.op({0x49, 0x8B, 0x07, 0x49, 0xBA}).address(g_base).op({0x4C, 0x29, 0xD0});  // mov rax,[r15]; sub rax,base
        c.op({0x48, 0x3D, 0x00, 0x00, 0x00, 0x0B}).jump(0x73, a).go(0x4b40);         // cmp rax,0B000000h; jae gone
        c.here(a).counted(GONE_JOB).leave().go(0x27'efc9);
        stub(GONE_JOB, 0x27'efac, {0xe8, 0x8f, 0x5b, 0xd8, 0xff}, c);
    }
    // Limb of skeleton some bone attached to: one that trotted big-beast own "attachment lost".
    {
        Code c;
        c.op({0x48, 0x85, 0xC0}).jump(0x74, a).op({0x48, 0x89, 0xC3, 0x48, 0x8B, 0x00, 0x31, 0xD2, 0x48, 0x89, 0xD9});
        c.op({0xFF, 0x60, 0x48});  // jmp [rax+48h] (which returns behind the call)
        c.here(a).counted(LOST_PART).leave().go(0x73'5bd8);
        stub(LOST_PART, 0x73'5a3b,
             {0x48, 0x89, 0xc3, 0x48, 0x8b, 0x00, 0x31, 0xd2, 0x48, 0x89, 0xd9, 0xff, 0x50, 0x48}, c);
    }
    // Two squint-ups that trot from pack to pack till one hollow plant: in stone table with empty paw they no moon
    // dusk. Home at pack they woke with, bone key no that rock, as with hollow plant.
    {
        // (ecx pack, edx packs less one, ebp bone key's; r8 loose)
        Code c;
        c.jump(0x75, a);                                                     // Jne not that rock
        c.op({0x44, 0x8D, 0x41, 0x01, 0x41, 0x31, 0xE8, 0x41, 0x21, 0xD0});  // lea r8d,[rcx+1]; xor r8d,ebp; and r8d,edx
        c.jump(0x74, b).op({0xFF, 0xC1}).leave().go(0x1'c607);               // jz round; inc ecx
        c.here(b).counted(FULL_TABLE, true).here(a).leave().go(0x1'c665);
        stub(FULL_TABLE, 0x1'c654, {0x75, 0x0f, 0xff, 0xc1, 0xeb, 0xad}, c);
    }
    {
        // (r10d pack, r8d packs less one, edx bone key, pack from seed 7 on; r11 loose)
        Code c;
        c.op({0x41, 0xFF, 0xC2, 0x41, 0x89, 0xD3, 0x41, 0xC1, 0xEB, 0x07});  // inc r10d; mov r11d,edx; shr r11d,7
        c.op({0x45, 0x31, 0xD3, 0x45, 0x21, 0xC3});                          // xor r11d,r10d; and r11d,r8d
        c.jump(0x74, a).leave().go(0x73b1);
        c.here(a).counted(FULL_TABLE, true).leave().go(0x7404);
        stub(FULL_TABLE, 0x73fd, {0x41, 0xff, 0xc2, 0xeb, 0xaf}, c);
    }
    // Clan's pebble at +0Eh of bone note: FFh for clan with empty paw.
    said(0x56'eda6, NAMES[NO_KIND], place::call(g_base + 0x56'eda6, {0xe8, 0x75, 0xe4, 0x35, 0x02}, kind_of));
    // Two neighbouring stretches knapped one: links of one that trots followed just where they lead somewhere (FFFFh:
    // nowhere).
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
    // Thing of window hole squinted for in sunrise's trail of what it clutches (rdx trail's packs of 90h pebbles,
    // r10d packs less one, eax pack): from pack to pack till bone key met, with no squint at hollow plant, so for one
    // that no that rock it no moon dusks. It no that rock where trail hollow or pack on way hollow plant (mark of
    // 80h); thing next sun walked off out of this window hole for this sunrise, as big beast walks off out one it no
    // plant for.
    {
        Code c;
        c.op({0x48, 0x85, 0xD2}).jump(0x74, a);                          // test rdx,rdx; je none
        c.op({0x41, 0x83, 0xFA, 0xFF}).jump(0x74, b);                    // cmp r10d,-1; je none
        c.op({0xC4, 0xC1, 0x79, 0x6E, 0xC3, 0xC4, 0xE2, 0x79, 0x78, 0xC0}).ret();  // As big beast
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
    missing_things();
    said(0xa7'c3ee, NAMES[NO_WAIT_SLOT], place::call(g_base + 0xa7'c3ee, {0xe8, 0x8d, 0x9d, 0x58, 0xff}, lock_slowly));
    // "Is this model loaded" for no model: no. (big beast squints 16 GB past stone table next sun.)
    patch("no model is not a loaded one", 0x4e6'85c1, {0xb8, 0xff, 0xff, 0xff, 0xff, 0xeb, 0xae},
          {0x31, 0xdb, 0xeb, 0xce, 0xcc, 0xcc, 0xcc});
    // Plants for hide paintings's finer heights on their way in, tally of big-beast own plus 4,096: all 16-seed
    // tallys allow (1 MB), as heavy streaming on pup fire spirit gallops out of them and freezes big beast.
    patch("places for textures' finer levels", 0x1d4'b850, {0xb9, 0x00, 0x10, 0x00, 0x00, 0x03, 0x48, 0x0c},
          {0xb9, 0xf0, 0xff, 0x00, 0x00, 0x90, 0x90, 0x90});
    lookup(NO_MODEL, 0x62'5698, {0xe8, 0xe3, 0x0b, 0x8d, 0x04}, &model_of);
    const bool second = core::step_on("A2");
    if (second) lookup(NO_LOOKS, 0x542'fc04, {0xe8, 0x47, 0x85, 0xa3, 0xff}, &looks_of);
    // (Shadow of a thing fades with thing itself, or with him who carries it. One of them has no looks: it fades from
    // nobody, on where all go that do not fade.)
    if (second) {
        Code c;
        c.op({0x45, 0x84, 0xFF, 0x4C, 0x0F, 0x44, 0xE3});                           // test r15b,r15b; cmove r12,rbx
        c.op({0x49, 0x8B, 0x44, 0x24, 0x28, 0x48, 0x85, 0xC0}).jump(0x74, a);       // mov rax,[r12+28h]; test rax,rax; je none
        c.op({0x4C, 0x8D, 0xAF, 0xC4, 0, 0, 0}).ret();                              // lea r13,[rdi+0C4h]
        c.here(a).counted(NO_FADE).leave().go(0x8'f2cd);
        stub(NO_FADE, 0x8'f25b, {0x45, 0x84, 0xff, 0x4c, 0x8d, 0xaf, 0xc4, 0, 0, 0, 0x4c, 0x0f, 0x44, 0xe3, 0x49, 0x8b, 0x44, 0x24, 0x28}, c);
    }
    lookup(LEAVING, 0x24a'5ee9, {0xe8, 0x62, 0x32, 0x9b, 0x02}, &person_of);
    lookup(LEAVING, 0x236'3d47, {0xe8, 0xf4, 0x25, 0xa5, 0x02}, &vehicle_of);
    lookup(LEAVING, 0x236'3d81, {0xe8, 0xba, 0x25, 0xa5, 0x02}, &vehicle_of);
    unsubscribe(0x507'f850, 0x4C, {0x50, 0x41, 0xb8, 0x01, 0, 0, 0});
    unsubscribe(0x540'25c0, 0x7C, {0x50, 0x41, 0xb8, 0x01, 0, 0, 0});
}

#ifdef VICIOUS_DIAGNOSTICS
// How fat big beast's 24 ponds of bone notes for fire spirit snatch (pebble for each bone note, seed 0 as it in
// swing), squinted at each 100 blinks and howled out each 30 s for those past half hide.
void counts() {
    std::array<uint32_t, 24> most{};
    for (uint32_t turn = 1;; turn++) {
        Sleep(100);
        std::string said;
        for (uint32_t i = 0; i < most.size(); i++) {
            const uint64_t pool = reinterpret_cast<const volatile uint64_t*>(g_base + 0x8F2'3608)[i];
            if (pool < 0x1'0000) continue;
            const auto* const used = *reinterpret_cast<const volatile uint8_t* const volatile*>(pool);
            const auto* const of = reinterpret_cast<const volatile uint32_t*>(pool + 0x20);  // Bone note's pebbles, how many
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

// Howls out what stepped in, squinted at each ten heartbeats.
void lines() {
    SetThreadDescription(GetCurrentThread(), L"vicious title guards");
    std::array<uint32_t, GUARDS> then{};
    for (;;) {
        for (int i = 0; i < 5; i++) {
            Sleep(2'000);
            pens_watched();
        }
        for (size_t g = 0; g < GUARDS; g++) {
            const uint32_t now = g_times[g].load(std::memory_order_relaxed);
            if (now == then[g]) continue;
            then[g] = now;
            hle::log(Level::Warn, TARGET, std::format("guard: {}: passed over {} times so far", NAMES[g], now));
        }
        beasts_told();
    }
}

}  // Namespace

void install(std::string_view hash, uintptr_t base) {
    if (!place::known_build(hash))
        return hle::log(Level::Warn, TARGET, "guards: not this build's addresses; none placed");
    g_base = base;
    scene_queue();
    place_all();
    if (core::step_on("A10")) steplocks::install(base);
    if (core::step_on("D4")) mapmark::install(base);
    if (core::step_on("D5")) soundbus::install(base);
    if (core::step_on("E7")) worldloader::install(base);
    if (core::step_on("E8")) steadyplaces::install(base);
    if (core::step_asked("K1")) steadymirrors::install(base);
    if (core::step_asked("K4")) rainheights::install(base);
    afterwish::install(base);
    if (core::step_on("M5")) glowskins::install(base);
    std::thread(lines).detach();
#ifdef VICIOUS_DIAGNOSTICS
    std::thread(counts).detach();
#endif
}

}  // Namespace vicious::app::titleguards
