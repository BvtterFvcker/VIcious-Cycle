// Paint stroke mood's member tricks of drawtables.cpp and drawtext.cpp, included in belly `struct State` (draw.h).
// Declarations just.

// ---- drawtables.cpp: the descriptor tables' lists

// Trail's offering gallop (offerings squatted for): dynamic
// slots its lists and root views took, and what those slots show, are given
// Home, not hoarded till big beast washes clean trail. Shortcut: trail big beast gallops two sun time without wash
// clean next sun sniffs nests others grabbed (logged one time).
void tables_done();
// Big tribe nest of big beast's nest that stone table carving `u` call sounds, knapped from big beast's bone note,
// and cave of window hole knapped readable for paint stroke.
void table_entry(const HostList& list, const UsedResource& u, bool compute) const;
// If so stone table carving `u` call sounds lies at or past big tribe meat pile's tally: big beast's nest that rock
// no big tribe nest of own.
bool past_host(const UsedResource& u, bool compute) const;
// For tongue step that sniffs no stone table thru trails: big tribe nests of carvings `used` call sounds in taster
// stone tables, knapped from big beast's bone notes.
void sampler_tables(const HostList& list, const std::vector<UsedResource>& used, bool compute) const;
// Window hole stone tables tongue step of `t` sniffs, as trails of big tribe window hole nests in big tribe trail's
// sand drawing cave (`Built`). Brings home GPU grip of raw window hole of sand drawing lump that clutches them
// (`t<SLOT_TABLES>`) and drops into `made`, by root gift, each stone table's man-data four pebble: trail's pebble
// step count in lump sun times 8. Empty paw if tongue step no can gallop (no window hole meat pile, stone table empty
// paw described, no sand drawing cave, no single nest); `made` next sun as it. `plan`: tongue step's stone tables, as
// big tribe spell road laid them out.
std::optional<D3D12_GPU_DESCRIPTOR_HANDLE> table_lists(const HostList& list, const pipeline::Translated& t,
                                                       const pipeline::Plan& plan, bool compute,
                                                       std::vector<std::pair<uint8_t, uint32_t>>& made);
// `table_lists`, with tie's arrows: grunt words of tongue step's own trails, where it sniffs each stone table's
// trail, carvings stone table selects.
std::optional<D3D12_GPU_DESCRIPTOR_HANDLE> stage_lists(const HostList& list, const pipeline::Translated& t,
                                                       const pipeline::Plan& plan, bool compute,
                                                       std::vector<std::pair<uint8_t, uint32_t>>& made,
                                                       std::vector<uint32_t>& words, std::vector<Placed>& starts,
                                                       std::vector<uint32_t>& selected);
// Knaps `built` trail of window hole stone table of `records`, as `described` (or
// `views`, the table of the views bound that it is) lays it out, for a bind by
// Tongue step that sniffs carvings `reads`, under tallys `now` (`Built`). No (and trail not knapped) if telling
// tosses no way of lying, carving hungers for single nest and empty paw loose, or that rock no sand drawing cave.
bool stand(const HostList& list, descriptor::HostHeap& host, size_t heap_key, bool staged_here, Records records,
           descriptor::Described described, const BoundTable* views, Counts now, Reads reads, Built& built);
// (One seed's scratch, from its stone: the cave wall's, or carved. Empty paw: no nest.)
struct Seed {
    Entry entry;
    bool place = false;
    bool wall = false;
};
std::optional<Seed> seed_straight(const HostList& list, const std::array<uint64_t, 4>& stone, uint32_t e, bool read);
std::optional<Seed> seed(const HostList& list, descriptor::HostHeap& host, size_t heap_key, bool staged_here,
                         uint64_t handle, const std::optional<std::array<uint64_t, 4>>& stone, uint32_t e, bool read,
                         std::optional<std::pair<Own, uint32_t>> kept, const Counts& now);
// (Snorers this hunter wants shaken.)
bool shake(const HostList& list, descriptor::HostHeap& host, size_t heap_key, bool staged_here, const Records& records,
           const Reads& reads, const Counts& now, Built& built);
#ifdef VICIOUS_DIAGNOSTICS
// Grunt word moult digs out for bone note at `handle`, against `word`, that trail carries for it from trail before as
// carving `old`.
void carry_checked(const HostList& list, descriptor::HostHeap& host, size_t heap_key, bool staged_here,
                   uint64_t handle, uint32_t old, uint32_t word, bool was_bytes);
#endif
// Cave of trail's carving knapped readable for tongue step that sniffs it, at tie behind one that grabbed nest. If so
// empty paw owed at one behind sniff, and for how mammoth long.
std::optional<Lasts> read_entry(const HostList& list, uint32_t word, uint64_t handle, uint32_t kind);
// Trail at `at` (root nest's of picture magic or of counting magic, or persistent stone table's), knapped hollow
// where that rock empty paw yet.
std::unique_ptr<Built>& built_mut(bool compute, At at);
// Trail at `at`, that `built_mut` knapped.
const Built& built_ref(bool compute, At at) const;
// Same, or empty paw where none knapped yet.
const Built* built_at(bool compute, At at) const;
void persistent_away();
// Room for `n` grunt words of trails in `list`'s sand drawing cave: lump they lie in (basket, as tally), their pebble
// step count that rock and their CPU footpath.
std::optional<std::tuple<size_t, uint64_t, uint32_t*>> place(const HostList& list, size_t heap_key,
                                                             descriptor::HostHeap& host, size_t n);
// `words` scratched into `list`'s sand drawing cave (`place`): their lump and pebble step count.
std::optional<std::pair<size_t, uint64_t>> put(const HostList& list, size_t heap_key, descriptor::HostHeap& host,
                                               std::span<const uint32_t> words, uint32_t** lies = nullptr);
// Grunt word stone table's trail clutches for bone note at `handle` (0: empty paw), carving way of lying call sounds
// as `kind`.
std::optional<Entry> list_entry(const HostList& list, descriptor::HostHeap& host, size_t heap_key, bool staged_here,
                                uint64_t handle, uint32_t kind, bool read,
                                std::optional<std::pair<Own, uint32_t>> kept, const std::optional<Staged>* seen_as = nullptr);
// Trail's carving for window hole whose bone note at `handle`, knapped in single nest of tongue step's own trail.
std::optional<uint32_t> view_entry(const HostList& list, descriptor::HostHeap& host, size_t heap_key, uint64_t handle,
                                   uint32_t kind);
// Trail's carving for `view` pointed at as `twin`, unsigned twin.
std::optional<uint32_t> twin_entry(const HostList& list, descriptor::HostHeap& host, size_t heap_key, const View& view,
                                   const View& twin, uint32_t kind);
#ifdef VICIOUS_DIAGNOSTICS
// At carving of bone note `r` named with no more toil as staged nest: trail refresh or clutches twin.
void repeat_checked(const HostList& list, const descriptor::Record& r, bool refreshed) const;
#endif
// Nest of trail's own, in window hole meat pile `heap_key`, that sniffs zeros as raw window hole.
std::optional<uint32_t> null_constants(size_t heap_key, descriptor::HostHeap& host);
void direct_constants(const HostList& list, const descriptor::HostHeap& host, Records records,
                      const pipeline::TablePlan& plan, const Built& listed);
void direct_buffers(const HostList& list, const descriptor::HostHeap& host, Records records,
                    const pipeline::TablePlan& plan, const Built& listed, const Counts& now);
// Single dynamic nest of window hole meat pile `heap_key` for this trail.
std::optional<uint32_t> single(size_t heap_key, descriptor::HostHeap& host);
#ifdef VICIOUS_DIAGNOSTICS
// Head paint strokes, at lice hunt height: what they tie and sniff.
void trace(const char* kind, uint32_t count, uint32_t first) const;
// What paint stroke's spells sniff, one scratch per swung hide.
std::vector<std::string> reads(bool compute) const;
#endif

// ---- drawtext.cpp: the diagnostics' text and captures

#ifdef VICIOUS_DIAGNOSTICS
// With dance recorder on, before execution of tied spell road (`what`: elder word as bone noted): token for
// recorder's `after`, empty paw for empty paw.
void* record_before(const HostList& list, bool compute, const std::function<std::string()>& what) const;
// The views the tables of `p`'s stages name, as the title's records have
// Them this sun.
std::vector<PassNamed> record_views(const HostPipeline& p, bool compute) const;
// Before paint stroke in sunrise whose throw marks dumped: grid of dots of head throw mark, with paint stroke's
// scratch, for `cells_after`.
std::optional<std::tuple<uint64_t, size_t, uint64_t>> cells_before(const HostList& list) const;
// Behind paint stroke `cells_before` shouted at for.
void cells_after(const HostList& list, std::optional<std::tuple<uint64_t, size_t, uint64_t>> before) const;
// With `VICIOUS_DUMP_DRAW_BYTES`: the views the named stages read, to
// `capture::draw_bytes`. `arguments`: indirect execution's bone note.
void draw_bytes(const HostList& list, std::optional<ByteView> arguments) const;
// `draw_bytes` for one tongue step of paint stroke or great throw: scratches for what no sniff, and window holes to
// sniff (`on_compute`: from counting magic roots).
std::pair<std::vector<std::string>, std::vector<ByteView>> bytes_of(const pipeline::Stage& stage,
                                                                     const std::vector<const Follow*>& follows,
                                                                     bool on_compute) const;
#else
// What paint stroke or great throw gallops, for fire pit-removed smoke sign of moult without lice hunt
// (`HostList::note_program`).
std::string program_text(std::string_view kind) const;
#endif
#ifdef VICIOUS_DIAGNOSTICS
// What paint stroke or great throw gallops, for fire pit-removed smoke sign.
std::string op_text(std::string kind, bool compute) const;
// Pick (cpp\gpu\diag\pick.cpp): in sunrise, before paint stroke, paint stroke
// cut to its viewport's centre pixel and its query begun (none outside it);
// Behind paint stroke, tally hoarded with what smeared and big beast's scissors home.
std::optional<uint32_t> pick_begin(const HostList& list) const;
void pick_end(const HostList& list, std::optional<uint32_t> pick, std::string kind) const;
// `VICIOUS_WATCH_PICKS`: nests watched chant picks by notch.
void watch_picks(const HostPipeline& p, bool compute) const;
// Meat pile of element stride stone table of tied window hole meat pile.
std::optional<std::string> strides_heap() const;
// All bones elder word ties, for timing gallop's smoke sign.
std::string where_text(std::string_view kind, bool compute) const;
// Where basket cave elder word sniffs lives.
std::vector<const char*> placements(std::string_view kind, bool compute) const;
#endif
