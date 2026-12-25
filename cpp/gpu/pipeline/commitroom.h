// The commit Windows still has to give: what is free now, and what the page
// files can still grow by. (make.cpp, commit_short)
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vicious::gpu::pipeline {

// One line of Windows' page file settings: "C:\pagefile.sys 1024 8192" (sizes
// in MB), "D:\pagefile.sys" or "?:\pagefile.sys" (any drive); no sizes, or
// zeros: Windows chooses them.
struct PageFileRule {
    wchar_t drive = L'?';
    uint64_t most_mb = 0;
};

inline std::vector<PageFileRule> page_file_rules(const std::vector<std::wstring>& lines) {
    std::vector<PageFileRule> rules;
    for (const std::wstring& line : lines) {
        if (line.size() < 2 || line[1] != L':') continue;
        PageFileRule r;
        r.drive = line[0] >= L'a' && line[0] <= L'z' ? wchar_t(line[0] - L'a' + L'A') : line[0];
        // The last two words, when both are numbers, are the least and most.
        uint64_t number[2] = {0, 0};
        size_t end = line.size();
        int found = 0;
        for (; found < 2; ++found) {
            while (end > 0 && line[end - 1] == L' ') --end;
            size_t from = end;
            uint64_t v = 0, tens = 1;
            while (from > 0 && line[from - 1] >= L'0' && line[from - 1] <= L'9' && end - from < 12) {
                v += uint64_t(line[from - 1] - L'0') * tens;
                tens *= 10;
                --from;
            }
            if (from == end || from == 0 || line[from - 1] != L' ') break;
            number[found] = v;
            end = from;
        }
        if (found == 2) r.most_mb = number[0];
        rules.push_back(r);
    }
    return rules;
}

// A page file as it is, and its drive.
struct PageFileNow {
    wchar_t drive = 0;
    uint64_t bytes = 0;
    uint64_t drive_bytes = 0;
    uint64_t drive_free = 0;
};

// What of a drive's free room is not counted on: a page file does not get the
// last of a drive, and a drive that full is about to fail in other ways.
constexpr uint64_t PAGE_DRIVE_LEFT = 5ull << 30;

// How much the page files can still grow. One Windows sizes itself goes to
// three times the RAM (at least 4 GB), but not past an eighth of its drive.
inline uint64_t page_file_growth(const std::vector<PageFileRule>& rules, const std::vector<PageFileNow>& files,
                                 uint64_t ram) {
    uint64_t growth = 0;
    for (const PageFileNow& f : files) {
        const auto rule = std::find_if(rules.begin(), rules.end(),
                                       [&](const PageFileRule& r) { return r.drive == f.drive || r.drive == L'?'; });
        if (rule == rules.end()) continue;
        const uint64_t most = rule->most_mb != 0 ? rule->most_mb << 20
                                                 : std::min(std::max(ram * 3, uint64_t(4) << 30), f.drive_bytes / 8);
        const uint64_t room = f.drive_free > PAGE_DRIVE_LEFT ? f.drive_free - PAGE_DRIVE_LEFT : 0;
        if (most > f.bytes) growth += std::min(most - f.bytes, room);
    }
    return growth;
}

}  // namespace vicious::gpu::pipeline
