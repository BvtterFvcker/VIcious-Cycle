// The title's images on the program's side (image.h).
#include "app/image.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>

#include "bridge/hle.h"
#include "bridge/loader.h"
#include "bridge/core.h"
#include "bridge/pe.h"
#include "core/log.h"
#include "hle/common.h"

namespace vicious::app::image {

namespace {

constexpr std::string_view TARGET = "windows";

// The PE reader's answer: a status byte, then the fields in order.
struct Reader {
    const uint8_t* p;
    size_t n;
    template <class T>
    T take() {
        if (n < sizeof(T)) fail("pe blob ends early");
        T v;
        std::memcpy(&v, p, sizeof(T));
        p += sizeof(T);
        n -= sizeof(T);
        return v;
    }
    uint8_t u8() { return take<uint8_t>(); }
    uint16_t u16() { return take<uint16_t>(); }
    uint32_t u32() { return take<uint32_t>(); }
    uint64_t u64() { return take<uint64_t>(); }
    std::string str() {
        const uint32_t len = u32();
        if (n < len) fail("pe blob ends early");
        std::string s(reinterpret_cast<const char*>(p), len);
        p += len;
        n -= len;
        return s;
    }
    template <class F>
    auto list(F item) {
        const uint32_t count = u32();
        std::vector<decltype(item())> out;
        out.reserve(count);
        for (uint32_t i = 0; i < count; ++i) out.push_back(item());
        return out;
    }
};

template <class T, class F>
T call(vicious_pe_blob_t (*parse)(const uint8_t*, size_t), const std::vector<uint8_t>& data, F decode) {
    const vicious_pe_blob_t blob = parse(data.data(), data.size());
    struct Free {
        vicious_pe_blob_t b;
        ~Free() { vicious_pe_free(b); }
    } freed{blob};
    Reader r{static_cast<const uint8_t*>(blob.data), blob.len};
    switch (r.u8()) {
        case 0: return decode(r);
        case 1: fail("unsupported image: " + r.str());
        default: fail("malformed image: " + r.str());
    }
}

Symbol symbol_from(Reader& r) {
    Symbol s;
    if (r.u8() == 0) {
        s.hint = r.u16();
        s.name = r.str();
    } else {
        s.by_ordinal = true;
        s.ordinal = r.u16();
    }
    return s;
}

std::vector<ImportModule> modules(Reader& r) {
    return r.list([&] {
        ImportModule m;
        m.dll = r.str();
        m.entries = r.list([&] {
            ImportEntry e;
            e.symbol = symbol_from(r);
            e.iat_slot_rva = r.u32();
            return e;
        });
        return m;
    });
}

std::wstring wide(const fs::path& p) { return p.native(); }

void slot_result(int32_t code, uint32_t rva, uint32_t os_error) {
    switch (code) {
        case 0: return;
        case 1: fail(hle::hex(rva) + " is outside the image");
        case 2: fail("the pointer slot at " + hle::hex(rva) + " is not 8-byte aligned");
        case 3: fail("the pointer slot at " + hle::hex(rva) + " is not in a data section");
        case 4: fail(hle::hex(rva) + " is not in a code section");
        default:
            fail("the page of the slot at " + hle::hex(rva) + " could not be made writable: " + wide_error(os_error));
    }
}

void attach_result(int32_t code) {
    if (code == 0) return;
    fail(code == 1 ? "DllMain returned FALSE" : "not a mapped title image");
}

void write_if_changed(const fs::path& path, const std::vector<uint8_t>& bytes) {
    fs::path tmp = path;
    tmp.replace_extension(".tmp");
    const std::wstring to = wide(path), beside = wide(tmp);
    uint32_t step = 0;
    const uint32_t error = vicious_loader_write_if_changed(reinterpret_cast<const uint16_t*>(to.data()), to.size(),
                                                           reinterpret_cast<const uint16_t*>(beside.data()),
                                                           beside.size(), bytes.data(), bytes.size(), &step);
    if (error == 0) return;
    if (step == 2) fail("renaming to " + utf8(path) + ": " + wide_error(error));
    fail("writing " + utf8(tmp) + ": " + wide_error(error));
}

// A DLL indexes its TLS properly; only an exe assumes index 0.
void tls_redirect(uintptr_t base, const Info& info) {
    if (!info.tls) return;
    constexpr uint32_t SCN_MEM_EXECUTE = 0x20000000;
    constexpr size_t TLS64_ADDRESS_OF_INDEX = 16;
    auto* index_at = *reinterpret_cast<uint32_t* const*>(base + info.tls->directory_rva + TLS64_ADDRESS_OF_INDEX);
    std::vector<uint32_t> code;
    for (const Section& s : info.sections) {
        if (s.characteristics & SCN_MEM_EXECUTE) {
            code.push_back(s.rva);
            code.push_back(s.virtual_size);
        }
    }
    size_t patched = 0;
    uint32_t step = 0;
    const uint32_t error =
        vicious_loader_tls_redirect(base, info.size_of_image, index_at, code.data(), code.size() / 2, &patched, &step);
    if (error == 0) return;
    switch (step) {
        case 1:
            fail(info.size_of_image >= (1u << 30) ? "image too large for a page of ours within rel32 reach"
                                                  : "no free page near the image");
        case 2: fail("VirtualProtect(code) failed: " + wide_error(error));
        default: fail("VirtualProtect(TLS thunks) failed: " + wide_error(error));
    }
}

void register_image(const Loaded& image) {
    const std::vector<uint32_t> none;
    const std::vector<uint32_t>& callbacks = image.info.tls ? image.info.tls->callback_rvas : none;
    vicious_loader_info_t info{};
    info.size_of_image = image.info.size_of_image;
    info.entry_rva = image.info.entry_rva;
    info.is_dll = image.info.is_dll() ? 1 : 0;
    info.has_tls = image.info.tls ? 1 : 0;
    info.tls_callbacks = callbacks.data();
    info.tls_callback_count = callbacks.size();
    info.sections = image.info.sections.data();
    info.section_count = image.info.sections.size();
    info.section_stride = sizeof(Section);
    vicious_loader_mapped(image.base, &info);
}

void map_imports(const Info& info, const fs::path& title_dir, const fs::path& cache_dir, const Wanted& wanted,
                 std::set<std::string>& seen, Named& loaded);

void map_dll(const std::string& name_in, const fs::path& title_dir, const fs::path& cache_dir, const Wanted& wanted,
             std::set<std::string>& seen, Named& loaded) {
    const std::string name = lower(name_in);
    const fs::path path = title_dir / fs::path(name);
    std::error_code ec;
    if (!seen.insert(name).second || !wanted(name) || !fs::is_regular_file(path, ec)) return;
    const std::vector<uint8_t> original = read_file(path);
    const Prepared prepared = with_context("preparing " + utf8(path), [&] { return prepare(original); });
    Loaded image = with_context("loading " + utf8(path), [&] { return load(prepared, cache_dir); });
    map_imports(image.info, title_dir, cache_dir, wanted, seen, loaded);
    loaded.emplace_back(name, std::move(image));
}

void map_imports(const Info& info, const fs::path& title_dir, const fs::path& cache_dir, const Wanted& wanted,
                 std::set<std::string>& seen, Named& loaded) {
    for (const auto* list : {&info.imports, &info.delay_imports}) {
        for (const ImportModule& m : *list) map_dll(m.dll, title_dir, cache_dir, wanted, seen, loaded);
    }
}

std::string_view text_of(const char* p, size_t n) { return p ? std::string_view(p, n) : std::string_view(); }

}  // namespace

void fail(const std::string& text) { throw Error(text); }

std::string wide_error(uint32_t code) {
    wchar_t* text = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                       FORMAT_MESSAGE_IGNORE_INSERTS,
                                   nullptr, code, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::wstring w = n && text ? std::wstring(text, n) : std::wstring();
    if (text) LocalFree(text);
    while (!w.empty() && (w.back() == L'\r' || w.back() == L'\n' || w.back() == L' ')) w.pop_back();
    std::string out = utf8(fs::path(w));
    return out + " (os error " + std::to_string(code) + ")";
}

std::string utf8(const fs::path& p) {
    const std::wstring& w = p.native();
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

fs::path path_of(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(size_t(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return fs::path(out);
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool same_name(std::string_view a, std::string_view b) { return a.size() == b.size() && lower(a) == lower(b); }

std::string hex(const uint8_t* bytes, size_t n) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) {
        out.push_back(digits[bytes[i] >> 4]);
        out.push_back(digits[bytes[i] & 15]);
    }
    return out;
}

std::string CodeView::symbol_key() const {
    char out[41] = {};
    const size_t n = vicious_pe_symbol_key(guid, age, out);
    return std::string(out, std::min<size_t>(n, 41));
}

size_t Info::import_count() const {
    size_t n = 0;
    for (const ImportModule& m : imports) n += m.entries.size();
    return n;
}

const char* Info::subsystem_name() const {
    switch (subsystem) {
        case 2: return "windows-gui";
        case 3: return "windows-cui";
        case 14: return "xbox";
        case 15: return "xbox-code-catalog";
        default: return "other";
    }
}

Info parse(const std::vector<uint8_t>& data) {
    return call<Info>(vicious_pe_image_parse, data, [](Reader& r) {
        Info i;
        i.machine = r.u16();
        i.characteristics = r.u16();
        i.timestamp = r.u32();
        i.subsystem = r.u16();
        i.dll_characteristics = r.u16();
        i.image_base = r.u64();
        i.size_of_image = r.u32();
        i.entry_rva = r.u32();
        i.stack_reserve = r.u64();
        i.stack_commit = r.u64();
        i.sections = r.list([&] {
            Section s;
            s.name = r.str();
            s.rva = r.u32();
            s.virtual_size = r.u32();
            s.file_offset = r.u32();
            s.file_size = r.u32();
            s.characteristics = r.u32();
            return s;
        });
        i.imports = modules(r);
        i.delay_imports = modules(r);
        i.exports = r.list([&] {
            Export e;
            const uint8_t flags = r.u8();
            if (flags & 1) e.name = r.str();
            e.ordinal = r.u16();
            if (flags & 2) e.rva = r.u32();
            if (flags & 4) e.forward = r.str();
            return e;
        });
        if (r.u8() != 0) {
            Tls t;
            t.directory_rva = r.u32();
            t.callbacks_va = r.u64();
            t.callback_rvas = r.list([&] { return r.u32(); });
            i.tls = std::move(t);
        }
        i.has_relocations = r.u8() != 0;
        i.has_exception_table = r.u8() != 0;
        i.has_load_config = r.u8() != 0;
        if (r.u8() != 0) {
            CodeView cv;
            cv.pdb_path = r.str();
            for (uint8_t& g : cv.guid) g = r.u8();
            cv.age = r.u32();
            i.codeview = std::move(cv);
        }
        return i;
    });
}

Library parse_library(const std::vector<uint8_t>& data) {
    return call<Library>(vicious_pe_library_parse, data, [](Reader& r) {
        Library lib;
        lib.imports = r.list([&] {
            LibImport i;
            i.dll = r.str();
            i.symbol = symbol_from(r);
            r.u8();  // code, data or const
            return i;
        });
        lib.other_members = r.u64();
        return lib;
    });
}

std::vector<uint8_t> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) fail("reading " + utf8(path) + ": " + wide_error(GetLastError()));
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

Prepared prepare(const std::vector<uint8_t>& original) {
    Prepared out;
    out.info = parse(original);
    out.bytes.assign(original.size(), 0);
    const Info& info = out.info;
    vicious_loader_image_t image{};
    image.characteristics = info.characteristics;
    image.dll_characteristics = info.dll_characteristics;
    image.import_count = uint32_t(std::min<size_t>(info.imports.size(), UINT32_MAX));
    image.has_tls = info.tls ? 1 : 0;
    image.tls_directory_rva = info.tls ? info.tls->directory_rva : 0;
    image.tls_callbacks_va = info.tls ? info.tls->callbacks_va : 0;
    image.sections = info.sections.data();
    image.section_count = info.sections.size();
    image.section_stride = sizeof(Section);
    const int r = vicious_loader_prepare(original.data(), original.size(), &image, out.bytes.data(), out.hash);
    static const char* const WHY[] = {nullptr,
                                      "no file header",
                                      "no optional header",
                                      "no import RVA",
                                      "import terminator RVA overflow",
                                      "TLS directory is not file-backed",
                                      "header field outside of file"};
    if (r != 0) fail(std::string("cannot patch image: ") + WHY[(r >= 1 && r <= 5) ? r : 6]);
    return out;
}

Loaded load(const Prepared& prepared, const fs::path& dir) {
    {
        const std::string text = utf8(dir);
        char why[1024];
        size_t why_len = 0;
        if (vicious_core_outside_repo(text.data(), text.size(), why, sizeof why, &why_len) != 1)
            fail(std::string(why, why_len));
    }
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) fail("creating " + utf8(dir) + ": " + ec.message());
    const fs::path path = dir / fs::path(prepared.file_name());
    write_if_changed(path, prepared.bytes);
    const std::wstring name = wide(path);
    uintptr_t base = 0;
    // The image has no entry point and no imports, so loading it runs no title code.
    const uint32_t error = vicious_loader_map(reinterpret_cast<const uint16_t*>(name.data()), name.size(), &base);
    if (error != 0) {
        fail("LoadLibraryExW(" + utf8(path) + ") failed: " + wide_error(error) +
             (prepared.info.has_relocations ? "" : " (image has no relocations; its preferred base may be taken)"));
    }
    Loaded loaded{base, path, prepared.info};
    if (!loaded.info.is_dll()) tls_redirect(loaded.base, loaded.info);
    core::log_line(core::Area::Loader, int32_t(hle::Level::Debug), TARGET,
             "image mapped base=" + hle::hex(loaded.base) + " preferred=" + hle::hex(loaded.info.image_base) +
                 " path=" + utf8(loaded.path));
    register_image(loaded);
    return loaded;
}

std::optional<uintptr_t> Loaded::export_named(const std::string& name) const {
    const uintptr_t at = vicious_loader_export(base, name.c_str(), 0);
    return at ? std::optional<uintptr_t>(at) : std::nullopt;
}

std::optional<uintptr_t> Loaded::export_symbol(const Symbol& symbol) const {
    if (!symbol.by_ordinal) return export_named(symbol.name);
    const uintptr_t at = vicious_loader_export(base, nullptr, symbol.ordinal);
    return at ? std::optional<uintptr_t>(at) : std::nullopt;
}

BindReport Loaded::bind_imports(const Resolver& resolver, Unimplemented policy) const {
    BindReport report;
    std::vector<std::pair<uint32_t, uintptr_t>> slots;
    slots.reserve(info.import_count());
    struct Unresolved {
        uint32_t slot;
        const std::string* dll;
        const Symbol* symbol;
    };
    std::vector<Unresolved> unresolved;
    // Delay-load slots are bound eagerly too, so the title's own delay-load
    // helper (which would ask the host) never runs.
    for (const auto* list : {&info.imports, &info.delay_imports}) {
        for (const ImportModule& m : *list) {
            for (const ImportEntry& e : m.entries) {
                if (const auto found = resolver(m.dll, e.symbol)) {
                    switch (found->provenance) {
                        case Provenance::Hle: ++report.hle; break;
                        case Provenance::Host: ++report.host; break;
                        case Provenance::Title: ++report.title; break;
                    }
                    slots.emplace_back(e.iat_slot_rva, found->address);
                } else {
                    unresolved.push_back({e.iat_slot_rva, &m.dll, &e.symbol});
                }
            }
        }
    }
    if (!unresolved.empty()) {
        uint32_t error = 0;
        vicious_loader_thunks_t* block = vicious_loader_thunks_new(unresolved.size(), &error);
        if (!block) fail("VirtualAlloc for import stubs failed: " + wide_error(error));
        try {
            for (const Unresolved& u : unresolved) {
                const std::string symbol = u.symbol->text();
                uintptr_t at = 0;
                if (vicious_loader_thunks_emit(block, u.dll->data(), u.dll->size(), symbol.data(), symbol.size(),
                                               uint32_t(policy), &at) == 0)
                    fail("import stub block is full");
                slots.emplace_back(u.slot, at);
                report.missing.push_back({*u.dll, symbol});
            }
        } catch (...) {
            vicious_loader_thunks_drop(block);
            throw;
        }
        if (const uint32_t sealed = vicious_loader_thunks_seal(block); sealed != 0) {
            vicious_loader_thunks_drop(block);
            fail("VirtualProtect for import stubs failed: " + wide_error(sealed));
        }
    }
    write_slots(slots);
    return report;
}

std::optional<std::pair<uint32_t, uintptr_t>> Loaded::bound_import(std::string_view dll,
                                                                    std::string_view symbol) const {
    const std::string want = lower(dll);
    for (const ImportModule& m : info.imports) {
        if (lower(m.dll).find(want) == std::string::npos) continue;
        for (const ImportEntry& e : m.entries) {
            if (e.symbol.by_ordinal || e.symbol.name.find(symbol) == std::string::npos) continue;
            const uint64_t bound = vicious_loader_read_slot(base, e.iat_slot_rva);
            return std::make_pair(e.iat_slot_rva, uintptr_t(bound));
        }
    }
    return std::nullopt;
}

uintptr_t Loaded::code_address(uint32_t rva) const {
    uintptr_t at = 0;
    slot_result(vicious_loader_code_address(base, rva, &at), rva, 0);
    return at;
}

uintptr_t Loaded::read_pointer(uint32_t rva) const {
    uintptr_t pointer = 0;
    slot_result(vicious_loader_read_pointer(base, rva, &pointer), rva, 0);
    return pointer;
}

void Loaded::write_pointer(uint32_t rva, uintptr_t pointer) const {
    uint32_t os_error = 0;
    slot_result(vicious_loader_write_pointer(base, rva, pointer, &os_error), rva, os_error);
}

void Loaded::write_slots(const std::vector<std::pair<uint32_t, uintptr_t>>& slots) const {
    std::vector<uint32_t> rvas;
    std::vector<uintptr_t> values;
    rvas.reserve(slots.size());
    values.reserve(slots.size());
    for (const auto& [rva, value] : slots) {
        rvas.push_back(rva);
        values.push_back(value);
    }
    uint32_t failed = 0;
    const uint32_t error = vicious_loader_write_slots(base, rvas.data(), values.data(), slots.size(), &failed);
    if (error != 0) fail("VirtualProtect(IAT slot " + hle::hex(failed) + ") failed: " + wide_error(error));
}

void Loaded::attach() const { attach_result(vicious_loader_attach(base)); }
void Loaded::detach() const { vicious_loader_detach(base); }
void Loaded::unload() const { vicious_loader_unload(base); }

Named load_title_dlls(const Info& main, const fs::path& title_dir, const fs::path& cache_dir, const Wanted& wanted) {
    Named loaded;
    std::set<std::string> seen;
    map_imports(main, title_dir, cache_dir, wanted, seen, loaded);
    return loaded;
}

Named load_title_dll(const std::string& name, const fs::path& title_dir, const fs::path& cache_dir,
                     const Wanted& wanted) {
    Named loaded;
    std::set<std::string> seen;
    map_dll(name, title_dir, cache_dir, wanted, seen, loaded);
    return loaded;
}

Resolver with_title_dlls(Resolver inner, const Named* dlls) {
    return [inner = std::move(inner), dlls](const std::string& dll, const Symbol& symbol) -> std::optional<Found> {
        if (auto found = inner(dll, symbol)) return found;
        for (const auto& [name, image] : *dlls) {
            if (!same_name(name, dll)) continue;
            if (const auto at = image.export_symbol(symbol))
                return Found{symbol.by_ordinal ? *at : movie_skip_wrap(dll, symbol.name, *at), Provenance::Title};
            return std::nullopt;
        }
        return std::nullopt;
    };
}

HostPolicy HostPolicy::defaults() {
    const char* names[64] = {};
    size_t lens[64] = {};
    const size_t n = vicious_hle_host_default(names, lens, 64);
    HostPolicy p;
    for (size_t i = 0; i < std::min<size_t>(n, 64); ++i) p.allow.emplace_back(text_of(names[i], lens[i]));
    return p;
}

bool HostPolicy::allows(std::string_view dll) const {
    if (allow.empty()) return false;
    std::vector<const char*> patterns;
    std::vector<size_t> lens;
    for (const std::string& a : allow) {
        patterns.push_back(a.data());
        lens.push_back(a.size());
    }
    return vicious_hle_host_allows(patterns.data(), lens.data(), patterns.size(), dll.data(), dll.size()) != 0;
}

std::optional<uintptr_t> HostPolicy::resolve(const std::string& dll, const Symbol& symbol) const {
    if (!allows(dll)) return std::nullopt;
    const uintptr_t f = symbol.by_ordinal
                            ? vicious_hle_host_function(dll.data(), dll.size(), nullptr, 0, symbol.ordinal)
                            : vicious_hle_host_function(dll.data(), dll.size(), symbol.name.data(),
                                                        symbol.name.size(), 0);
    return f ? std::optional<uintptr_t>(f) : std::nullopt;
}

Resolver hle_resolver(HostPolicy host) {
    return [host = std::move(host)](const std::string& dll, const Symbol& symbol) -> std::optional<Found> {
        // Ordinal imports look up `#n`.
        const std::string name = symbol.text();
        uintptr_t address = 0;
        if (vicious_hle_lookup(dll.data(), dll.size(), name.data(), name.size(), &address) != 0)
            return Found{address, Provenance::Hle};
        if (const auto at = host.resolve(dll, symbol)) return Found{*at, Provenance::Host};
        return std::nullopt;
    };
}

std::optional<Provenance> classify(const Resolver& resolver, const std::string& dll, const Symbol& symbol) {
    if (const auto found = resolver(dll, symbol)) return found->provenance;
    return std::nullopt;
}

bool hle_serves(std::string_view dll) {
    const std::string want = lower(dll);
    size_t count = 0;
    const vicious_hle_module* table = vicious_hle_modules(&count);
    for (size_t i = 0; i < count; ++i) {
        for (size_t d = 0; d < table[i].dll_count; ++d) {
            const std::string_view pattern = table[i].dlls[d] ? table[i].dlls[d] : "";
            if (!pattern.empty() && pattern.back() == '*') {
                if (want.compare(0, pattern.size() - 1, pattern.substr(0, pattern.size() - 1)) == 0) return true;
            } else if (want == pattern) {
                return true;
            }
        }
    }
    return false;
}

std::vector<std::pair<uintptr_t, std::string_view>> hle_export_names() {
    std::vector<std::pair<uintptr_t, std::string_view>> out;
    size_t count = 0;
    const vicious_hle_module* table = vicious_hle_modules(&count);
    for (size_t i = 0; i < count; ++i) {
        for (size_t e = 0; e < table[i].export_count; ++e)
            out.emplace_back(table[i].exports[e].address, text_of(table[i].exports[e].name, table[i].exports[e].name_len));
    }
    return out;
}

}  // namespace vicious::app::image
