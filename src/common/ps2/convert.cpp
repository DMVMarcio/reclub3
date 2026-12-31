#include "common/ps2/convert.h"

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "common/paths.h"
#include "common/ps2/image.h"
#include "common/ps2/mesh.h"
#include "common/ps2/shared.h"
#include "common/ps2/vehicle.h"
#include "core/log.h"

namespace fs = std::filesystem;

namespace ps2 {

namespace {

constexpr int kVersion = 3;  // of what is made here: another one makes it all again
constexpr const wchar_t* kVersionFile = L".version";
constexpr std::wstring_view kPart = L".mesh.pck", kPack = L".pck", kXboxPack = L".xbck";
constexpr std::wstring_view kResources = L"resources", kVehicles = L"vehicle";

std::wstring Lower(std::wstring text) {
    std::ranges::transform(text, text.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
    return text;
}

bool IsCar(const std::wstring& name) { return Lower(name).starts_with(L"vp_"); }

// The parts that all vehicles share: catalogs, and the pages that they list.
constexpr std::wstring_view kCatalog = L"decal.pck", kGarageCatalog = L"decal_g.pck", kPages = L".ppf";
bool IsShared(const fs::path& file) {
    const std::wstring name = Lower(file.filename().wstring());
    return Lower(file.parent_path().filename().wstring()) == kVehicles &&
           (name == kCatalog || name == kGarageCatalog || name.ends_with(kPages));
}

// All of them at once, for they refer to each other.
void ConvertShared(const std::vector<fs::path>& files, const fs::path& to, Report& report) {
    if (files.empty()) return;
    const fs::path from = files[0].parent_path(), target = to / kResources / kVehicles;
    std::error_code ec;
    if (!fs::exists(from / kCatalog, ec)) {
        report.failed += uint32_t(files.size());
        LOGW("mods: %s has parts of vehicles without the catalog that tells which they are",
             paths::Utf8(from.filename()).c_str());
        return;
    }
    const auto made = fs::last_write_time(target / kList, ec);
    const bool newest = !ec && std::ranges::all_of(files, [&](const fs::path& file) {
        std::error_code no;
        return fs::last_write_time(file, no) <= made;
    });
    if (newest) {
        report.kept += uint32_t(files.size());
        return;
    }
    try {
        const SharedReport shared = ps2::ConvertShared(from, target);
        report.made += uint32_t(files.size());
        LOGR("mods: %u parts that all vehicles may have made the Xbox's, %u could not be", shared.made, shared.failed);
    } catch (const std::exception& e) {
        report.failed += uint32_t(files.size());
        LOGW("mods: the parts of all vehicles cannot be made the Xbox's: %s", e.what());
    }
}

// where it goes on the disc; empty for one of no use
fs::path Target(const fs::path& file) {
    const std::wstring name = Lower(file.filename().wstring());
    if (!name.ends_with(kPack)) return {};
    std::vector<fs::path> steps(file.begin(), file.end());
    steps.pop_back();
    const auto vehicles =
        std::ranges::find_if(steps, [](const fs::path& step) { return Lower(step.wstring()) == kVehicles; });
    if (vehicles != steps.end()) {
        steps.erase(steps.begin(), vehicles + 1);
    } else if (steps.size() > 1 || (!steps.empty() && !IsCar(steps[0].wstring()))) {
        return {};  // of something else: the menus, the city
    }
    std::wstring stem = file.stem().wstring();
    if (steps.empty()) {  // on its own: a car's folder has the car's name
        const std::wstring low = Lower(stem);
        if (name.ends_with(kPart) || !IsCar(low)) return {};
        steps.emplace_back(low.ends_with(L"_g") || low.ends_with(L"_o") ? stem.substr(0, stem.size() - 2) : stem);
    }
    fs::path out = fs::path(kResources) / kVehicles;
    for (const fs::path& step : steps) out /= step;
    return out / (stem + std::wstring(kXboxPack));
}

void Make(const fs::path& from, const fs::path& to) {
    std::ifstream in(from, std::ios::binary);
    const std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)), {});
    const std::vector<uint8_t> made =
        Lower(from.filename().wstring()).ends_with(kPart) ? ConvertPart(file) : ConvertVehicle(file);
    fs::create_directories(to.parent_path());
    std::ofstream out(to, std::ios::binary);
    out.write(reinterpret_cast<const char*>(made.data()), std::streamsize(made.size()));
    if (!out) throw Broken("it cannot be written");
}

// what another version of this made goes away
void Renew(const fs::path& to) {
    int version = 0;
    if (std::ifstream in(to / kVersionFile); in) in >> version;
    if (version == kVersion) return;
    fs::remove_all(to);
    fs::create_directories(to);
    std::ofstream(to / kVersionFile) << kVersion;
}

}  // namespace

bool Convertible(const fs::path& file) { return IsShared(file) || !Target(file).empty(); }

Report ConvertFolder(const fs::path& mod, const fs::path& to) {
    Report report;
    std::vector<fs::path> shared;
    std::error_code ec;
    try {
        Renew(to);
    } catch (const fs::filesystem_error& e) {
        LOGW("mods: %s", e.what());
    }
    for (fs::recursive_directory_iterator it(mod, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code no;
        if (it->path().filename().wstring().starts_with(L'.')) it.disable_recursion_pending();
        if (!it->is_regular_file(no)) continue;
        if (IsShared(it->path())) {
            shared.push_back(it->path());
            continue;
        }
        const fs::path target = Target(it->path().lexically_relative(mod));
        if (target.empty()) continue;
        const auto made = fs::last_write_time(to / target, no);
        if (!no && made >= it->last_write_time(no)) {
            report.kept++;
            continue;
        }
        try {
            Make(it->path(), to / target);
            report.made++;
        } catch (const std::exception& e) {
            report.failed++;
            LOGW("mods: %s cannot be made the Xbox's: %s", paths::Utf8(it->path().filename()).c_str(), e.what());
        }
    }
    ConvertShared(shared, to, report);
    if (report.made + report.failed)
        LOGR("mods: %s: %u files made the Xbox's, %u already were, %u could not be",
             paths::Utf8(mod.filename()).c_str(), report.made, report.kept, report.failed);
    return report;
}

}  // namespace ps2
