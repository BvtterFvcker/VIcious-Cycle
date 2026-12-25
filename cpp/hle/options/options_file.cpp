// The settings file: an ini of `key = value` lines under `[section]`
// headers, with `;` or `#` comments, kept as its lines.
#include <charconv>

#include "hle/options/options.h"

namespace vicious::hle::options {
namespace {

bool space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

std::string_view trim(std::string_view s) {
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

// A line's key and value, if it is a `key = value` line.
std::optional<std::pair<std::string_view, std::string_view>> entry(std::string_view line) {
    const std::string_view t = trim(line);
    if (t.empty() || t[0] == ';' || t[0] == '#' || t[0] == '[') return std::nullopt;
    const size_t eq = t.find('=');
    if (eq == std::string_view::npos) return std::nullopt;
    std::string_view value = t.substr(eq + 1);
    const size_t cut = value.find_first_of(";#");
    if (cut != std::string_view::npos) value = value.substr(0, cut);
    return std::pair{trim(t.substr(0, eq)), trim(value)};
}

std::optional<int64_t> parse_i64(std::string_view s) {
    if (!s.empty() && s[0] == '+') s.remove_prefix(1);
    if (s.empty() || s[0] == '+') return std::nullopt;
    int64_t v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc() || r.ptr != s.data() + s.size()) return std::nullopt;
    return v;
}

}  // namespace

std::string_view section(int32_t page) { return page == VICIOUS_GAME_SETTINGS_PAGE_PICTURE ? "picture" : "untested"; }

File File::parse(std::string_view text) {
    File f;
    while (!text.empty()) {
        const size_t nl = text.find('\n');
        std::string_view line = text.substr(0, nl);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        f.lines_.emplace_back(line);
        if (nl == std::string_view::npos) break;
        text.remove_prefix(nl + 1);
    }
    return f;
}

std::vector<size_t> File::strays() const {
    std::vector<size_t> out;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const std::string_view t = trim(lines_[i]);
        const bool plain = t.empty() || t[0] == ';' || t[0] == '#' || (t.front() == '[' && t.back() == ']');
        if (!plain && !entry(lines_[i])) out.push_back(i + 1);
    }
    return out;
}

std::vector<File::Entry> File::entries() const {
    std::vector<Entry> out;
    for (size_t i = 0; i < lines_.size(); ++i)
        if (const auto e = entry(lines_[i])) out.push_back({i + 1, std::string(e->first), std::string(e->second)});
    return out;
}

void File::set(std::string_view key, std::string_view value, int32_t page) {
    std::string line = std::string(key) + " = " + std::string(value);
    for (size_t i = lines_.size(); i-- > 0;) {
        const auto e = entry(lines_[i]);
        if (e && e->first == key) {
            lines_[i] = std::move(line);
            return;
        }
    }
    const std::string header = "[" + std::string(section(page)) + "]";
    size_t start = lines_.size();
    for (size_t i = 0; i < lines_.size(); ++i)
        if (trim(lines_[i]) == header) {
            start = i;
            break;
        }
    if (start == lines_.size()) {
        lines_.emplace_back();
        lines_.push_back(header);
        lines_.push_back(std::move(line));
        return;
    }
    // After the section's last entry, or its header.
    size_t end = lines_.size();
    for (size_t i = start + 1; i < lines_.size(); ++i)
        if (!trim(lines_[i]).empty() && trim(lines_[i])[0] == '[') {
            end = i;
            break;
        }
    size_t after = start;
    for (size_t i = end; i-- > start + 1;)
        if (entry(lines_[i])) {
            after = i;
            break;
        }
    lines_.insert(lines_.begin() + ptrdiff_t(after + 1), std::move(line));
}

void File::drop(std::string_view key) {
    for (size_t i = lines_.size(); i-- > 0;) {
        const auto e = entry(lines_[i]);
        if (!e || e->first != key) continue;
        size_t from = i;
        while (from > 0 && !trim(lines_[from - 1]).empty() && trim(lines_[from - 1])[0] == ';') --from;
        // (and the blank line that set them apart)
        if (from > 0 && from < i && trim(lines_[from - 1]).empty()) --from;
        lines_.erase(lines_.begin() + ptrdiff_t(from), lines_.begin() + ptrdiff_t(i + 1));
        i = from;
    }
}

std::string File::text() const {
    std::string out;
    for (size_t i = 0; i < lines_.size(); ++i) {
        if (i) out += '\n';
        out += lines_[i];
    }
    out += '\n';
    return out;
}

std::string values(const Setting& s) {
    const size_t n = s.choices.len;
    bool consecutive = n > 4;
    std::optional<int64_t> last;
    for (size_t i = 0; consecutive && i < n; ++i) {
        const auto v = parse_i64(choice_text(s, i));
        if (!v || double(*v) != choice_value(s, i) || (last && *v != *last + 1)) consecutive = false;
        last = v;
    }
    if (consecutive)
        return "default, " + std::string(choice_text(s, 0)) + " to " + std::string(choice_text(s, n - 1));
    std::string out = "default";
    for (size_t i = 0; i < n; ++i) out += ", " + std::string(choice_text(s, i));
    return out;
}

std::string when_text(const When& w) {
    switch (w.kind) {
    case WhenKind::Now: return "Takes effect at once.";
    case WhenKind::Reset: return "Takes effect at once: the title makes its renderer's resources again.";
    default: return "Takes effect at the next start (" + std::string(w.why) + ").";
    }
}

std::string default_text() {
    std::string out =
        "; The compatibility layer's settings for this title: the title's graphics settings, which the\n"
        "; console build has no menu for, and the layer's own options.\n"
        ";\n"
        "; `default` leaves the title's own value (the layer's, for one of the layer's options): with every key at\n"
        "; default this file changes nothing. The launcher's settings tabs and the menu over the game (F3)\n"
        "; show the same options and write each change here, keeping these comments. An environment variable\n"
        "; that sets the same thing (each option's comment names it) wins over this file. Unknown keys and\n"
        "; values not listed are reported in the log and ignored.\n";
    for (const int32_t page : {VICIOUS_GAME_SETTINGS_PAGE_PICTURE, VICIOUS_GAME_SETTINGS_PAGE_UNTESTED}) {
        out += '\n';
        if (page == VICIOUS_GAME_SETTINGS_PAGE_PICTURE)
            out += "; Settings whose effect was read in the title's code.\n";
        else
            out += "; Untested: settings the title reads whose effect on this host is not known. Quality levels:\n"
                   "; low, medium, high, ultra.\n";
        out += "[" + std::string(section(page)) + "]\n";
        for (const Setting& s : gs::all()) {
            if (s.page != page || gs::at_launch(s)) continue;
            out += "\n; " + std::string(label_of(s)) + ". " + std::string(about_of(s)) + "\n";
            std::string tail = "Values: " + values(s) + ". " + when_text(when_of(s));
            if (const auto var = env_of(s)) tail += " " + std::string(*var) + " wins over it.";
            out += "; " + tail + "\n";
            out += std::string(key_of(s)) + " = default\n";
        }
    }
    return out;
}

}  // namespace vicious::hle::options
