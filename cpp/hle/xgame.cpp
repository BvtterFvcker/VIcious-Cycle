// The title's own id (from its manifest), which runtime areas exist, and
// game invites and events. Offline no invite arrives and events go nowhere.
#include <windows.h>

#include "hle/common.h"
#include "hle/lifecycle.h"
#include "hle/registry.h"
#include "hle/runtime.h"
#include "hle/xgameruntime.h"

namespace vicious::hle {
namespace {

constexpr std::string_view kTarget = "xgame";

// Title id and launching another title.
constexpr Guid kTitleProvider{0x973a344e, 0x24bf, 0x4d0f, {0x84, 0x57, 0x56, 0xc5, 0x34, 0x89, 0x2b, 0x29}};
// As an older title (2022) asks for it.
constexpr Guid kTitleIid{0x2549f142, 0x6419, 0x4a06, {0x97, 0xb5, 0x93, 0x1a, 0xab, 0x7c, 0x2f, 0x34}};
// Feature checks, invites and events: each interface id is its provider's.
constexpr Guid kFeatures{0x8836fe87, 0xedb9, 0x4fe3, {0x8d, 0xad, 0x05, 0xf0, 0xd2, 0xcd, 0x5b, 0x40}};
constexpr Guid kInvites{0x0651aae2, 0x4012, 0x4077, {0xbf, 0x84, 0x8b, 0x90, 0x97, 0x09, 0x0e, 0x2c}};
constexpr Guid kEvents{0xbbfbdcc7, 0xbfe7, 0x409b, {0xa5, 0xca, 0xed, 0xf0, 0x54, 0x96, 0x0b, 0x4d}};

HRESULT WINAPI title_id(const Object*, uint32_t* out) { return put(out, title().id); }

// Our process's arguments after the program, split by the command line's
// rules (so a relaunch passes on exactly what this run was given).
std::vector<std::wstring> our_arguments() {
    const wchar_t* p = GetCommandLineW();
    // The program: up to the closing quote, or to white space; no escapes.
    if (*p == L'"') {
        ++p;
        while (*p && *p != L'"') ++p;
        if (*p) ++p;
    } else {
        while (*p && *p != L' ' && *p != L'\t') ++p;
    }
    std::vector<std::wstring> out;
    std::wstring cur;
    bool in_quotes = false, was_quoted = false;
    size_t backslashes = 0;
    while (*p == L' ' || *p == L'\t') ++p;
    for (; *p; ++p) {
        const wchar_t c = *p;
        if (c == L'\\') {
            ++backslashes;
            continue;
        }
        if (c == L'"') {
            cur.append(backslashes / 2, L'\\');
            if (backslashes % 2) {
                cur += L'"';
            } else if (in_quotes && p[1] == L'"') {
                cur += L'"';
                ++p;
            } else {
                in_quotes = !in_quotes;
                was_quoted = true;
            }
            backslashes = 0;
            continue;
        }
        cur.append(backslashes, L'\\');
        backslashes = 0;
        if ((c == L' ' || c == L'\t') && !in_quotes) {
            if (!cur.empty() || was_quoted) out.push_back(std::move(cur));
            cur.clear();
            was_quoted = false;
            continue;
        }
        cur += c;
    }
    cur.append(backslashes, L'\\');
    if (!cur.empty() || was_quoted) out.push_back(std::move(cur));
    return out;
}

bool ascii_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

// Our arguments for the relaunch: the title's executable replaced by `exe`,
// earlier title arguments (after `--`) dropped, `args` after `--`.
std::vector<std::wstring> relaunch_args(std::vector<std::wstring> ours, const std::wstring& current,
                                        const std::string& exe, const std::string& args) {
    std::vector<std::wstring> out;
    for (auto& a : ours) {
        if (a == L"--") break;
        out.push_back(std::move(a));
    }
    if (!exe.empty())
        for (auto& a : out)
            if (a == current) {
                a = utf16(exe);
                break;
            }
    std::vector<std::wstring> words;
    for (size_t i = 0; i < args.size();) {
        while (i < args.size() && ascii_space(args[i])) ++i;
        size_t j = i;
        while (j < args.size() && !ascii_space(args[j])) ++j;
        if (j > i) words.push_back(utf16(std::string_view(args).substr(i, j - i)));
        i = j;
    }
    if (!words.empty()) {
        out.push_back(L"--");
        out.insert(out.end(), words.begin(), words.end());
    }
    return out;
}

// The title ends (suspended first, as any end is) and the game starts again
// in a new process. The title relaunches itself (its own path, from
// GetModuleFileNameA) with arguments from its configuration: the new run
// gets our options, the new executable, and the title's arguments after
// `--` (the title reads the whole command line). Never returns.
void WINAPI launch_new_game(const Object*, const char* exe_text, const char* args_text, const void*) {
    const std::string exe = text(exe_text).value_or(""), args = text(args_text).value_or("");
    log(Level::Info, kTarget, "XLaunchNewGame: relaunching exe=" + as_quoted(exe) + " args=" + as_quoted(args));
    std::wstring current;
    if (const auto base = main_image())
        if (auto p = image_path(*base)) current = std::move(*p);
    auto command = relaunch_args(our_arguments(), current, exe, args);
    end_title("XLaunchNewGame", [command = std::move(command)] { relaunch(command); });
    for (;;) Sleep(INFINITE);
}

// Runtime areas by number, in the public feature list's order, that we
// serve: all of 0 to 20 but threads (17); not game streaming (21).
constexpr uint32_t kAvailable[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 18, 19, 20};

bool WINAPI is_feature_available(const Object*, uint32_t feature) {
    for (const uint32_t f : kAvailable)
        if (f == feature) return true;
    return false;
}

// Nothing raises these events offline: the callback never runs.
HRESULT WINAPI register_invites(const Object*, const void*, void*, const void*, uint64_t* out) {
    return put(out, token());
}
bool WINAPI unregister_invites(const Object*, uint64_t, bool) { return true; }

// Taken and dropped; its name goes to the trace log.
HRESULT WINAPI write_event(const Object*, const void*, const char*, const char*, const char* name, const char*,
                           const char*) {
    if (name && enabled(Level::Trace, kTarget)) log(Level::Trace, kTarget, "game event: dropped name=" + narrow(name));
    return kOk;
}

const void* const kTitleMethods[] = {
    reinterpret_cast<const void*>(&missing_at<0>),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&title_id),         // 0x18
    reinterpret_cast<const void*>(&launch_new_game),  // 0x20
};
const void* const kFeaturesMethods[] = {
    reinterpret_cast<const void*>(&missing_at<0>),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&is_feature_available),  // 0x18
};
const void* const kInvitesMethods[] = {
    reinterpret_cast<const void*>(&missing_at<0>),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&register_invites),    // 0x18
    reinterpret_cast<const void*>(&unregister_invites),  // 0x20
};
const void* const kEventsMethods[] = {
    reinterpret_cast<const void*>(&missing_at<0>),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&write_event),  // 0x18
};
const Object kTitle{kTitleMethods, "title"};
const Object kFeaturesObject{kFeaturesMethods, "features"};
const Object kInvitesObject{kInvitesMethods, "invites"};
const Object kEventsObject{kEventsMethods, "events"};

}  // namespace

std::vector<vicious_hle_interface> xgame_interfaces() {
    return {
        {kTitleProvider, kTitleIid, &kTitle},
        {kFeatures, kFeatures, &kFeaturesObject},
        {kInvites, kInvites, &kInvitesObject},
        {kEvents, kEvents, &kEventsObject},
    };
}

}  // namespace vicious::hle
