// The title's images on the program's side: what the PE reader says of a
// file (cpp\pe), the prepared copy and its mapping (cpp\loader), the binding
// of imports to our HLE modules, host DLLs and the title's own DLLs.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vicious::app::image {

namespace fs = std::filesystem;

// An error with its context first: "loading X: the cause".
struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};
[[noreturn]] void fail(const std::string& text);
// Runs `f`; an error from it comes back with `what: ` in front.
template <class F>
auto with_context(const std::string& what, F&& f) -> decltype(f()) {
    try {
        return f();
    } catch (const std::exception& e) {
        fail(what + ": " + e.what());
    }
}

std::string utf8(const fs::path& p);
fs::path path_of(std::string_view utf8_text);
bool same_name(std::string_view a, std::string_view b);  // ASCII, any case

// Section: the five numbers first, as the loader and the PE reader read them
// (rva, virtual size, file offset, file size, characteristics).
struct Section {
    uint32_t rva = 0, virtual_size = 0, file_offset = 0, file_size = 0, characteristics = 0;
    std::string name;
};

// The functions an image's exception table (.pdata) names inside its .text,
// by start.
struct Function {
    uint32_t begin = 0, end = 0;
};
struct Functions {
    uint32_t text_begin = 0, text_end = 0;  // .text; both 0 where there is none
    std::vector<Function> all;
    // The one that holds `rva`; nullptr where none is named.
    const Function* holding(uint32_t rva) const;
};
Functions functions(uintptr_t base, const std::vector<Section>& sections);

struct Symbol {
    bool by_ordinal = false;
    uint16_t hint = 0;
    uint16_t ordinal = 0;
    std::string name;
    std::string text() const { return by_ordinal ? "#" + std::to_string(ordinal) : name; }
    bool operator<(const Symbol& o) const {
        if (by_ordinal != o.by_ordinal) return !by_ordinal;
        if (by_ordinal) return ordinal < o.ordinal;
        if (hint != o.hint) return hint < o.hint;
        return name < o.name;
    }
};
struct ImportEntry {
    Symbol symbol;
    uint32_t iat_slot_rva = 0;
};
struct ImportModule {
    std::string dll;
    std::vector<ImportEntry> entries;
};
struct Export {
    std::optional<std::string> name;
    uint16_t ordinal = 0;
    std::optional<uint32_t> rva;
    std::optional<std::string> forward;
};
struct Tls {
    uint32_t directory_rva = 0;
    uint64_t callbacks_va = 0;
    std::vector<uint32_t> callback_rvas;
};
struct CodeView {
    std::string pdb_path;
    uint8_t guid[16] = {};
    uint32_t age = 0;
    std::string symbol_key() const;
};
struct Info {
    uint16_t characteristics = 0;
    uint16_t subsystem = 0, dll_characteristics = 0;
    uint64_t image_base = 0;
    uint32_t size_of_image = 0, entry_rva = 0;
    uint64_t stack_reserve = 0, stack_commit = 0;
    std::vector<Section> sections;
    std::vector<ImportModule> imports, delay_imports;
    std::vector<Export> exports;
    std::optional<Tls> tls;
    bool has_relocations = false, has_exception_table = false, has_load_config = false;
    std::optional<CodeView> codeview;

    bool is_dll() const { return (characteristics & 0x2000) != 0; }
    size_t import_count() const;
    const char* subsystem_name() const;
};
Info parse(const std::vector<uint8_t>& data);

std::vector<uint8_t> read_file(const fs::path& path);  // "reading X: ..." on failure
std::string hex(const uint8_t* bytes, size_t n);

struct Prepared {
    Info info;
    std::vector<uint8_t> bytes;
    uint8_t hash[32] = {};
    std::string hash_hex() const { return hex(hash, 32); }
    std::string file_name() const { return "vicious-image-" + hash_hex().substr(0, 16) + ".dll"; }
};
Prepared prepare(const std::vector<uint8_t>& original);

enum class Provenance { Hle, Host, Title };
struct Found {
    uintptr_t address = 0;
    Provenance provenance = Provenance::Hle;
};
using Resolver = std::function<std::optional<Found>(const std::string& dll, const Symbol& symbol)>;

enum class Unimplemented : uint32_t { Trap = 0, Zero = 1 };
struct Missing {
    std::string dll, symbol;
};
struct BindReport {
    size_t hle = 0, host = 0, title = 0;
    std::vector<Missing> missing;
};

struct Loaded {
    uintptr_t base = 0;
    fs::path path;
    Info info;

    std::optional<uintptr_t> export_named(const std::string& name) const;
    std::optional<uintptr_t> export_symbol(const Symbol& symbol) const;
    BindReport bind_imports(const Resolver& resolver, Unimplemented policy) const;
    // The import's slot and the address bound into it, by part of the DLL's
    // name (any case) and the exact symbol.
    std::optional<std::pair<uint32_t, uintptr_t>> bound_import(std::string_view dll, std::string_view symbol) const;
    uintptr_t code_address(uint32_t rva) const;
    uintptr_t read_pointer(uint32_t rva) const;
    void write_pointer(uint32_t rva, uintptr_t pointer) const;
    void write_slots(const std::vector<std::pair<uint32_t, uintptr_t>>& slots) const;
    void attach() const;
    void detach() const;
    void unload() const;
};
using Named = std::vector<std::pair<std::string, Loaded>>;

Loaded load(const Prepared& prepared, const fs::path& dir);
using Wanted = std::function<bool(const std::string& dll)>;
Named load_title_dlls(const Info& main, const fs::path& title_dir, const fs::path& cache_dir, const Wanted& wanted);
Named load_title_dll(const std::string& name, const fs::path& title_dir, const fs::path& cache_dir,
                     const Wanted& wanted);
// `inner` first, then the exports of `dlls` (read when called).
Resolver with_title_dlls(Resolver inner, const Named* dlls);
// `VICIOUS_SKIP_LOGO` (movieskip.cpp): the address an import of `dll!name`
// found at `address` is bound to: a wrapper of the movie player's export
// when the opening logo movie is skipped, else `address`.
uintptr_t movie_skip_wrap(const std::string& dll, const std::string& name, uintptr_t address);

// The host DLLs whose imports pass through to Windows.
struct HostPolicy {
    std::vector<std::string> allow;
    static HostPolicy defaults();
    static HostPolicy none() { return {}; }
    bool allows(std::string_view dll) const;
    std::optional<uintptr_t> resolve(const std::string& dll, const Symbol& symbol) const;
};
// Our HLE modules first, then what `host` lets through.
Resolver hle_resolver(HostPolicy host);
std::optional<Provenance> classify(const Resolver& resolver, const std::string& dll, const Symbol& symbol);
// Whether one of our HLE modules serves `dll`.
bool hle_serves(std::string_view dll);
// Every HLE export: its address and name.
std::vector<std::pair<uintptr_t, std::string_view>> hle_export_names();

}  // namespace vicious::app::image
