#include "common/game_disc.h"

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <iterator>

#include "app/app.h"
#include "common/paths.h"

namespace fs = std::filesystem;

GameDisc::GameDisc() : folder_(app::AssetsFolder()) {
    std::error_code ec;
    if (folder_.empty() || fs::exists(folder_ / L"default.xbe", ec)) return;
    for (const auto& entry : fs::directory_iterator(folder_, ec)) {
        std::wstring ending = entry.path().extension().wstring();
        std::ranges::transform(ending, ending.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
        if (ending != L".iso") continue;
        auto image = std::make_unique<kernel::Disc>();
        std::string error;
        if (!image->Open(entry.path(), error)) continue;
        image_ = std::move(image);
        return;
    }
}

bool GameDisc::Load(const std::string& path, std::vector<uint8_t>& out) const {
    if (image_) {
        std::string name = path;
        std::ranges::replace(name, '/', '\\');
        return image_->Load(name, out);
    }
    if (folder_.empty()) return false;
    std::ifstream in(folder_ / paths::From(path), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), {});
    return true;
}
