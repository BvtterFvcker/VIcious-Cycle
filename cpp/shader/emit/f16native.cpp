// VICIOUS_F16_NATIVE: the switch and its narrowing tally.
#include "shader/emit/f16native.h"

#include <algorithm>
#include <cstdio>
#include <mutex>
#include <unordered_set>

#include "shader/emit/env.h"

namespace vicious::shader::emit::f16native {

const char* name(F16Native m) {
    switch (m) {
        case F16Native::Off: return "0";
        case F16Native::Report: return "report";
        case F16Native::Live: return "1";
    }
    return "0";
}

std::pair<F16Native, std::optional<std::string>> parse(const std::optional<std::string>& raw) {
    if (!raw) return {F16Native::Off, std::nullopt};
    const std::string v = switch_text(*raw);
    if (v.empty() || v == "0" || v == "off") return {F16Native::Off, std::nullopt};
    if (v == "report") return {F16Native::Report, std::nullopt};
    if (v == "1" || v == "on") return {F16Native::Live, std::nullopt};
    return {F16Native::Off, v};
}

const std::pair<F16Native, std::optional<std::string>>& f16_native_setting() {
    static const std::pair<F16Native, std::optional<std::string>> set = parse(env_var("VICIOUS_F16_NATIVE"));
    return set;
}

F16Native f16_native() { return f16_native_setting().first; }

void Kind::merge(const Kind& k) {
    sites += k.sites;
    exact += k.exact;
    rtz += k.rtz;
    ops += k.ops;
    short_ += k.short_;
    code[0] += k.code[0];
    code[1] += k.code[1];
}

void Sites::add(std::string_view kind, bool exact, bool rtz, bool short_, uint64_t ops) {
    auto it = by_kind.find(kind);
    if (it == by_kind.end()) it = by_kind.emplace(std::string(kind), Kind{}).first;
    Kind& k = it->second;
    k.sites += 1;
    k.exact += exact ? 1 : 0;
    k.rtz += rtz ? 1 : 0;
    k.ops += ops;
    k.short_ += short_ ? 1 : 0;
    k.code[0] += OPS_EMULATED[rtz ? 1 : 0];
    k.code[1] += exact ? OPS_SHORT_EXACT : OPS_SHORT[rtz ? 1 : 0];
}

Kind Sites::total() const {
    Kind t;
    for (const auto& [_, k] : by_kind) t.merge(k);
    return t;
}

namespace {

// The lowerings of the program being emitted on this thread (several forms
// may be tried): by a hash of their DXIL, so the one that stands is the one
// counted.
thread_local std::vector<std::pair<uint64_t, Sites>> attempts;

// A hash of the DXIL bytes (FNV-1a), only to match an attempt to the form
// that stands.
uint64_t dxil_key(std::span<const uint8_t> dxil) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (const uint8_t b : dxil) {
        h ^= b;
        h *= 0x100000001b3ull;
    }
    return h ^ dxil.size();
}

struct Program {
    uint64_t hash;
    native::HwStage stage;
    Sites sites;
};

struct Tally {
    std::unordered_set<uint64_t> seen;
    uint64_t programs = 0;
    Sites total;
    std::vector<Program> with_sites;
    // Programs whose standing form was not found among the attempts (the
    // last one taken).
    uint64_t unmatched = 0;
};

std::mutex tally_lock;
Tally tally;

std::string hex16(uint64_t v) {
    char b[17];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
    return b;
}

std::string kinds_text(const Sites& s) {
    std::vector<std::pair<const std::string*, const Kind*>> kinds;
    for (const auto& [name, k] : s.by_kind) kinds.emplace_back(&name, &k);
    std::stable_sort(kinds.begin(), kinds.end(), [](const auto& a, const auto& b) {
        if (a.second->sites != b.second->sites) return a.second->sites > b.second->sites;
        return *a.first < *b.first;
    });
    std::string out;
    for (size_t i = 0; i < kinds.size(); ++i) {
        if (i) out += ", ";
        out += *kinds[i].first + " " + std::to_string(kinds[i].second->sites);
    }
    return out;
}

// The programs with a narrowing, most narrowings first (then by hash).
std::vector<const Program*> by_most(const Tally& t) {
    std::vector<const Program*> ps;
    for (const auto& p : t.with_sites) ps.push_back(&p);
    std::stable_sort(ps.begin(), ps.end(), [](const Program* a, const Program* b) {
        const uint64_t x = a->sites.total().sites, y = b->sites.total().sites;
        if (x != y) return x > y;
        return a->hash < b->hash;
    });
    return ps;
}

}  // namespace

void begin() {
    if (f16_native() != F16Native::Off) attempts.clear();
}

void attempt(std::span<const uint8_t> dxil, Sites sites) {
    if (f16_native() != F16Native::Off) attempts.emplace_back(dxil_key(dxil), std::move(sites));
}

void settle(uint64_t hash, native::HwStage stage, std::span<const uint8_t> dxil) {
    if (f16_native() == F16Native::Off) return;
    const uint64_t key = dxil_key(dxil);
    Sites sites;
    bool matched = false;
    {
        // The last attempt with this key, else the last attempt made.
        size_t found = attempts.size();
        for (size_t i = attempts.size(); i-- > 0;) {
            if (attempts[i].first == key) {
                found = i;
                break;
            }
        }
        if (found != attempts.size()) {
            sites = std::move(attempts[found].second);
            matched = true;
        } else if (!attempts.empty()) {
            sites = std::move(attempts.back().second);
        }
        attempts.clear();
    }
    std::lock_guard g(tally_lock);
    if (!tally.seen.insert(hash).second) return;
    tally.programs += 1;
    tally.unmatched += matched ? 0 : 1;
    for (const auto& [name, k] : sites.by_kind) tally.total.by_kind[name].merge(k);
    if (!sites.by_kind.empty()) tally.with_sites.push_back(Program{hash, stage, std::move(sites)});
}

std::optional<std::string> summary() {
    const F16Native mode = f16_native();
    if (mode == F16Native::Off) return std::nullopt;
    std::lock_guard g(tally_lock);
    const Tally& t = tally;
    const Kind total = t.total.total();
    const uint64_t emulated = total.code[0], short_ = total.code[1];
    const auto ordered = by_most(t);
    std::string top;
    for (size_t i = 0; i < ordered.size() && i < 20; ++i) {
        if (i) top += "; ";
        top += hex16(ordered[i]->hash) + " " + native::stage_name(ordered[i]->stage) + " " +
               std::to_string(ordered[i]->sites.total().sites);
    }
    std::string out = "f16 narrowing (VICIOUS_F16_NATIVE=";
    out += name(mode);
    out += ", ";
    out += mode == F16Native::Live ? "short exact form emitted" : "count only, output unchanged";
    out += "): programs translated this run " + std::to_string(t.programs) + " (" +
           std::to_string(t.with_sites.size()) + " with a narrowing";
    if (t.unmatched > 0) out += ", " + std::to_string(t.unmatched) + " counted from their last form tried";
    out += "); narrowings " + std::to_string(total.sites) + " (exact-valued " + std::to_string(total.exact) +
           ", toward zero " + std::to_string(total.rtz) + "); would be replaced " + std::to_string(total.sites) +
           ", replaced " + std::to_string(total.short_) +
           ", kept in the emulation 0 (no reason left: every kind has an exact short form); operations at them "
           "emitted " +
           std::to_string(total.ops) + " (emulation " + std::to_string(emulated) + " / short form " +
           std::to_string(short_) + " by the per-site code count); by producing operation: " +
           (t.total.by_kind.empty() ? std::string("none") : kinds_text(t.total)) +
           "; top 20 programs by narrowings (hash stage count): " + (top.empty() ? std::string("none") : top);
    return out;
}

std::vector<std::string> program_lines() {
    if (f16_native() == F16Native::Off) return {};
    std::lock_guard g(tally_lock);
    std::vector<std::string> out;
    for (const Program* p : by_most(tally)) {
        const Kind k = p->sites.total();
        out.push_back("f16 narrowing  " + hex16(p->hash) + " " + native::stage_name(p->stage) + ": " +
                      std::to_string(k.sites) + " (exact-valued " + std::to_string(k.exact) + ", toward zero " +
                      std::to_string(k.rtz) + ", short " + std::to_string(k.short_) + ", ops " +
                      std::to_string(k.ops) + "): " + kinds_text(p->sites));
    }
    return out;
}

}  // namespace vicious::shader::emit::f16native
