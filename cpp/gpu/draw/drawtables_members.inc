// The draw state's member functions of drawtables.cpp and drawtext.cpp,
// included inside `struct State` (draw.h). Declarations only.

// ---- drawtables.cpp: the descriptor tables' lists

// The list's submission has run (submissions are waited for): the dynamic
// slots its lists and root views took, and what those slots show, are given
// back, not kept until the title resets the list. shortcut: a list the title
// runs a second time without a reset then reads slots others may have taken
// (logged once).
void tables_done();
// The host slot of the title's slot that the table entry `u` names, made
// from the title's record, and the memory of its view made readable for the
// draw.
void table_entry(const HostList& list, const UsedResource& u, bool compute) const;
// Whether the table entry `u` names lies at or past the host heap's count:
// the title's slot there has no host slot of its own.
bool past_host(const UsedResource& u, bool compute) const;
// For a stage that reads no table through lists: the host slots of the
// entries `used` names in sampler tables, made from the title's records.
void sampler_tables(const HostList& list, const std::vector<UsedResource>& used, bool compute) const;
// The view tables the stage of `t` reads, as lists of host view slots in the
// host list's scratch memory (`Built`). Returns the GPU handle of the raw
// view of the scratch chunk that holds them (`t<SLOT_TABLES>`) and puts into
// `made`, by root parameter, each table's user-data dword: its list's byte
// offset in the chunk times 8. None if the stage cannot run (no view heap, a
// table nothing described, no scratch memory, no single slot); `made` is
// then as it was. `plan`: the stage's tables, as its host pipeline laid them
// out.
std::optional<D3D12_GPU_DESCRIPTOR_HANDLE> table_lists(const HostList& list, const pipeline::Translated& t,
                                                       const pipeline::Plan& plan, bool compute,
                                                       std::vector<std::pair<uint8_t, uint32_t>>& made);
// `table_lists`, with the bind's vectors: the words of the stage's own
// lists, where it reads each table's list, the entries a table selects.
std::optional<D3D12_GPU_DESCRIPTOR_HANDLE> stage_lists(const HostList& list, const pipeline::Translated& t,
                                                       const pipeline::Plan& plan, bool compute,
                                                       std::vector<std::pair<uint8_t, uint32_t>>& made,
                                                       std::vector<uint32_t>& words, std::vector<Placed>& starts,
                                                       std::vector<uint32_t>& selected);
// Makes `built` the list of the view table of `records`, as `described` (or
// `views`, the table of the views bound that it is) lays it out, for a bind by
// a stage that reads the entries `reads`, under the counts `now` (`Built`).
// False (and the list not made) if the description gives no layout, an entry
// needs a single slot and none is free, or there is no scratch memory.
bool stand(const HostList& list, descriptor::HostHeap& host, size_t heap_key, bool staged_here, Records records,
           descriptor::Described described, const BoundTable* views, Counts now, Reads reads, Built& built);
#ifdef VICIOUS_DIAGNOSTICS
// The word a build finds for the record at `handle`, against `word`, which
// the list carries for it from the list before as entry `old`.
void carry_checked(const HostList& list, descriptor::HostHeap& host, size_t heap_key, bool staged_here,
                   uint64_t handle, uint32_t old, uint32_t word, bool was_bytes);
#endif
// The memory of a list's entry made readable for a stage that reads it, at a
// bind after the one that took its slot. Whether nothing is owed at its next
// read, and for how long.
std::optional<Lasts> read_entry(const HostList& list, uint32_t word, uint64_t handle, uint32_t kind);
// The list at `at` (a root slot's of graphics or of compute, or a persistent
// table's), made empty where there is none yet.
std::unique_ptr<Built>& built_mut(bool compute, At at);
// The list at `at`, which `built_mut` has made.
const Built& built_ref(bool compute, At at) const;
// Room for `n` words of lists in `list`'s scratch memory: the chunk they lie
// in (its buffer, as a number), their byte offset there and their CPU
// address.
std::optional<std::tuple<size_t, uint64_t, uint32_t*>> place(const HostList& list, size_t heap_key,
                                                             descriptor::HostHeap& host, size_t n);
// `words` written into `list`'s scratch memory (`place`): their chunk and
// byte offset.
std::optional<std::pair<size_t, uint64_t>> put(const HostList& list, size_t heap_key, descriptor::HostHeap& host,
                                               std::span<const uint32_t> words);
// The word a table's list holds for the record at `handle` (0: none), an
// entry its layout names as `kind`.
std::optional<Entry> list_entry(const HostList& list, descriptor::HostHeap& host, size_t heap_key, bool staged_here,
                                uint64_t handle, uint32_t kind, bool read,
                                std::optional<std::pair<Own, uint32_t>> kept, const std::optional<Staged>* seen_as = nullptr);
// A list's entry for the view whose record is at `handle`, made in a single
// slot of the stage's own list.
std::optional<uint32_t> view_entry(const HostList& list, descriptor::HostHeap& host, size_t heap_key, uint64_t handle,
                                   uint32_t kind);
// A list's entry for `view` shown as `twin`, its unsigned twin.
std::optional<uint32_t> twin_entry(const HostList& list, descriptor::HostHeap& host, size_t heap_key, const View& view,
                                   const View& twin, uint32_t kind);
#ifdef VICIOUS_DIAGNOSTICS
// At an entry of record `r` named with no more work as a staged slot: the
// list has its refresh or holds its copy.
void repeat_checked(const HostList& list, const descriptor::Record& r, bool refreshed) const;
#endif
// The slot of the list's own, in the view heap `heap_key`, that reads zeros
// as a raw view.
std::optional<uint32_t> null_constants(size_t heap_key, descriptor::HostHeap& host);
void direct_constants(const HostList& list, const descriptor::HostHeap& host, Records records,
                      const pipeline::TablePlan& plan, const Built& listed);
void direct_buffers(const HostList& list, const descriptor::HostHeap& host, Records records,
                    const pipeline::TablePlan& plan, const Built& listed, const Counts& now);
// A single dynamic slot of the view heap `heap_key` for this list.
std::optional<uint32_t> single(size_t heap_key, descriptor::HostHeap& host);
#ifdef VICIOUS_DIAGNOSTICS
// The first draws, at debug level: what they bind and read.
void trace(const char* kind, uint32_t count, uint32_t first) const;
// What a draw's shaders read, one line per used resource.
std::vector<std::string> reads(bool compute) const;
#endif

// ---- drawtext.cpp: the diagnostics' text and captures

#ifdef VICIOUS_DIAGNOSTICS
// With the pass recorder on, before an execution of the bound pipeline
// (`what`: the command as recorded): its token for the recorder's `after`,
// null for none.
void* record_before(const HostList& list, bool compute, const std::function<std::string()>& what) const;
// The views the tables of `p`'s stages name, as the title's records have
// them now.
std::vector<PassNamed> record_views(const HostPipeline& p, bool compute) const;
// Before a draw in a frame whose targets are dumped: the grid of pixels of
// its first target, with the draw's line, for `cells_after`.
std::optional<std::tuple<uint64_t, size_t, uint64_t>> cells_before(const HostList& list) const;
// After the draw `cells_before` was called for.
void cells_after(const HostList& list, std::optional<std::tuple<uint64_t, size_t, uint64_t>> before) const;
// With `VICIOUS_DUMP_DRAW_BYTES`: the views the named stages read, to
// `capture::draw_bytes`. `arguments`: an indirect execution's record.
void draw_bytes(const HostList& list, std::optional<ByteView> arguments) const;
// `draw_bytes` for one stage of a draw or dispatch: lines for what is not
// read, and the views to read (`on_compute`: from the compute roots).
std::pair<std::vector<std::string>, std::vector<ByteView>> bytes_of(const pipeline::Stage& stage,
                                                                     const std::vector<const Follow*>& follows,
                                                                     bool on_compute) const;
#else
// What a draw or dispatch runs, for the device-removed report of a build
// without diagnostics (`HostList::note_program`).
std::string program_text(std::string_view kind) const;
#endif
#ifdef VICIOUS_DIAGNOSTICS
// What a draw or dispatch runs, for the device-removed report.
std::string op_text(std::string kind, bool compute) const;
// The pick (cpp\gpu\diag\pick.cpp): in its frame, before a draw, the draw
// cut to its viewport's centre pixel and its query begun (none outside it);
// after the draw, its count kept with what drew and the title's scissors back.
std::optional<uint32_t> pick_begin(const HostList& list) const;
void pick_end(const HostList& list, std::optional<uint32_t> pick, std::string kind) const;
// `VICIOUS_WATCH_PICKS`: the slots the watched program picks by index.
void watch_picks(const HostPipeline& p, bool compute) const;
// The heap of the element stride table of the bound view heap.
std::optional<std::string> strides_heap() const;
// Everything a command binds, for the timing run's report.
std::string where_text(std::string_view kind, bool compute) const;
// Where the buffer memory a command reads lives.
std::vector<const char*> placements(std::string_view kind, bool compute) const;
#endif
