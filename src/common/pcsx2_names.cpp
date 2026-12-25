#include "common/pcsx2_names.h"

#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <iterator>
#include <string>

namespace pcsx2_names {

namespace {

struct Row {
    uint64_t theirs, ours;
    uint32_t after;  // how many of their pictures suit ours better
};
constexpr Row kRows[] = {
#include "common/pcsx2_names.inc"
};

// The two hashes in <texture>-<palette>-<format>, or in <texture>-<format> for one without a palette, as one number:
// tools/pcsx2_names.py makes the table with the same. 0 for any other name
uint64_t Ident(const std::wstring& stem) {
    uint64_t parts[3] = {};
    size_t count = 0, start = 0;
    while (start <= stem.size()) {
        const size_t end = std::min(stem.find(L'-', start), stem.size()), length = end - start;
        if (count == std::size(parts) || !length || length > 16) return 0;
        if (stem.find_first_not_of(L"0123456789abcdefABCDEF", start) < end) return 0;
        parts[count++] = std::wcstoull(stem.substr(start, length).c_str(), nullptr, 16);
        start = end + 1;
    }
    if (count < 2) return 0;
    return count == 2 ? parts[0] : parts[0] ^ parts[1] * 0x9E3779B97F4A7C15;
}

// where PCSX2 itself looks. Packs keep other choices beside it, under the same names
bool InPlace(const std::filesystem::path& file) {
    return std::ranges::any_of(file, [](const auto& part) { return !_wcsicmp(part.c_str(), L"replacements"); });
}

}  // namespace

void Find(const std::filesystem::path& file, std::vector<gpu::texturedumper::Use>& uses) {
    const uint64_t theirs = Ident(file.stem().wstring());
    if (!theirs) return;
    constexpr uint32_t kAside = 100;  // after every one that is in its place
    const uint32_t aside = InPlace(file) ? 0 : kAside;
    for (auto row = std::ranges::lower_bound(kRows, theirs, {}, &Row::theirs);
         row != std::end(kRows) && row->theirs == theirs; row++)
        uses.push_back({row->ours, row->after + aside, true});
}

}  // namespace pcsx2_names
