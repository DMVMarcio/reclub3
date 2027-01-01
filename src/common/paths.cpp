#include "common/paths.h"

#include <cwchar>

namespace fs = std::filesystem;

namespace paths {

std::string Utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

fs::path From(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())).make_preferred(); }

bool Same(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (fs::equivalent(a, b, ec) && !ec) return true;
    auto plain = [](const fs::path& p) {
        std::wstring text = p.lexically_normal().make_preferred().wstring();
        while (text.ends_with(wchar_t(fs::path::preferred_separator))) text.pop_back();
        return text;
    };
    return !_wcsicmp(plain(a).c_str(), plain(b).c_str());
}

}  // namespace paths
