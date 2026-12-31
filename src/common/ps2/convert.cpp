#include "common/ps2/convert.h"

#include <algorithm>
#include <cwctype>
#include <execution>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "common/game_disc.h"
#include "common/paths.h"
#include "common/ps2/image.h"
#include "common/ps2/mesh.h"
#include "common/ps2/movie.h"
#include "common/ps2/print.h"
#include "common/ps2/shared.h"
#include "common/ps2/sounds.h"
#include "common/ps2/vehicle.h"
#include "core/log.h"

namespace fs = std::filesystem;

namespace ps2 {

namespace {

constexpr int kVersion = 6;  // of what is made here: another one makes it all again
constexpr const wchar_t* kVersionFile = L".version";
constexpr std::wstring_view kPart = L".mesh.pck", kPack = L".pck", kXboxPack = L".xbck";
constexpr const wchar_t* kOriginalsFile = L".originals";
constexpr std::wstring_view kResources = L"resources", kVehicles = L"vehicle", kMovies = L"flash";
constexpr std::wstring_view kTexture = L".tex", kTextures = L"texture", kXboxTextures = L"texture_x";
constexpr std::wstring_view kOfVehicle = L"_vp_";
constexpr const wchar_t *kSoundList = L".td", *kXboxSounds = L"audio/xbanks";
constexpr const char* kAnyVehicle = "_vp_350z_04.xbck";

// The files of the PS2 version's own disc by their fingerprints, in order: a whole game as a mod repeats almost all of
// them, and for those the Xbox's disc has better ones already. Their places count too, for a mod may have one car of the
// game in the place of another.
constexpr uint32_t kOriginalFiles[] = {
#include "common/ps2/original_files.inc"
};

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

enum class Kind { None, Vehicle, Part, Movie, Texture, Sounds };
struct Target {
    Kind kind = Kind::None;  // of no use
    fs::path to;             // on the disc
};

using Steps = std::vector<fs::path>;
Steps::iterator Step(Steps& steps, std::wstring_view name) {
    return std::ranges::find_if(steps, [&](const fs::path& step) { return Lower(step.wstring()) == name; });
}

// A menu's movie outside of its folder is known by its name: ds_vp_..., reward_vp_...
Target MovieTarget(Steps steps, const std::wstring& stem) {
    const auto flash = Step(steps, kMovies);
    if (flash == steps.end() && Lower(stem).find(kOfVehicle) == std::wstring::npos) return {};
    fs::path out = fs::path(kMovies);
    if (flash != steps.end())
        for (auto step = flash + 1; step != steps.end(); ++step) out /= *step;
    return {Kind::Movie, out / (stem + std::wstring(kXboxPack))};
}

Target PackTarget(Steps steps, const std::wstring& stem, bool part) {
    if (const auto vehicles = Step(steps, kVehicles); vehicles != steps.end()) {
        steps.erase(steps.begin(), vehicles + 1);
    } else if (Step(steps, kMovies) != steps.end() || steps.size() > 1 ||
               (steps.empty() ? part || !IsCar(stem) : !IsCar(steps[0].wstring()))) {
        return part ? Target{} : MovieTarget(std::move(steps), stem);  // or of the city, which nothing here makes
    }
    if (steps.empty()) {  // on its own: a car's folder has the car's name
        const std::wstring low = Lower(stem);
        if (part || !IsCar(low)) return {};
        steps.emplace_back(low.ends_with(L"_g") || low.ends_with(L"_o") ? stem.substr(0, stem.size() - 2) : stem);
    }
    fs::path out = fs::path(kResources) / kVehicles;
    for (const fs::path& step : steps) out /= step;
    return {part ? Kind::Part : Kind::Vehicle, out / (stem + std::wstring(kXboxPack))};
}

// The same file on both, in another folder.
Target TextureTarget(Steps steps, const fs::path& name) {
    const auto folder = Step(steps, kTextures);
    if (folder == steps.end()) return {};
    *folder = kXboxTextures;
    if (Lower(steps[0].wstring()) == L"assets") steps.erase(steps.begin());
    fs::path out;
    for (const fs::path& step : steps) out /= step;
    return {Kind::Texture, out / name};
}

Target TargetOf(const fs::path& file) {
    const std::wstring name = Lower(file.filename().wstring());
    Steps steps(file.begin(), file.end());
    steps.pop_back();
    if (IsEngineBank(file)) return {Kind::Sounds, fs::path(kXboxSounds) / file.stem().concat(L".xsb")};
    if (name.ends_with(kTexture)) return TextureTarget(std::move(steps), file.filename());
    if (name.ends_with(kPack)) return PackTarget(std::move(steps), file.stem().wstring(), name.ends_with(kPart));
    return {};
}

std::vector<uint8_t> Load(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void Save(const fs::path& file, const void* data, size_t size) {
    std::ofstream out(file, std::ios::binary);
    out.write(static_cast<const char*>(data), std::streamsize(size));
    if (!out) throw Broken("it cannot be written");
}

// A bank is three files on the Xbox. The one that tells whether it is made comes last.
std::vector<uint8_t> MakeSounds(const fs::path& from, const std::vector<uint8_t>& file, const fs::path& target) {
    const std::vector<uint8_t> list = Load(fs::path(from).replace_extension(kSoundList));
    XboxBank bank = ConvertEngineBank(file, {list.begin(), list.end()}, paths::Utf8(from.stem()));
    Save(fs::path(target).replace_extension(L".xwb"), bank.waves.data(), bank.waves.size());
    Save(fs::path(target).replace_extension(kSoundList), bank.list.data(), bank.list.size());
    return std::move(bank.sounds);
}

// Of a new vehicle's menu, the pictures are mostly those of any other's.
DiscPictures PicturesFor(const GameDisc& disc, const fs::path& movie) {
    DiscPictures out;
    std::string name = paths::Utf8(movie);
    std::ranges::replace(name, '\\', '/');
    std::vector<uint8_t> file;
    if (!disc.Load(name, file)) {
        const size_t vehicle = name.find("_vp_");
        if (vehicle == std::string::npos || !disc.Load(name.substr(0, vehicle) + kAnyVehicle, file)) return out;
    }
    out.Add(file);
    return out;
}

struct Job {
    fs::path from;
    Target target;
    enum { ToDo, Original, Made, Failed } state = ToDo;
};

uint32_t PrintOf(const fs::path& target, const std::vector<uint8_t>& file) {
    const std::string place = paths::Utf8(fs::path(Lower(target.generic_wstring())));
    Print print;
    print.Add(reinterpret_cast<const uint8_t*>(place.data()), place.size());
    print.Add(file);
    return print.value;
}

// Any number of these at once.
void Make(Job& job, const fs::path& to, const GameDisc& disc) {
    try {
        const std::vector<uint8_t> file = Load(job.from);
        if (std::ranges::binary_search(kOriginalFiles, PrintOf(job.target.to, file))) {
            job.state = Job::Original;
            return;
        }
        const fs::path target = to / job.target.to;
        fs::create_directories(target.parent_path());
        std::vector<uint8_t> made;
        switch (job.target.kind) {
            case Kind::Vehicle:
                made = ConvertVehicle(file);
                break;
            case Kind::Part:
                made = ConvertPart(file);
                break;
            case Kind::Movie:
                made = ConvertMovie(file, PicturesFor(disc, job.target.to));
                break;
            case Kind::Sounds:
                made = MakeSounds(job.from, file, target);
                break;
            default:
                made = file;
        }
        Save(target, made.data(), made.size());
        job.state = Job::Made;
    } catch (const std::exception& e) {
        job.state = Job::Failed;
        LOGW("mods: %s cannot be made the Xbox's: %s", paths::Utf8(job.from.filename()).c_str(), e.what());
    }
}

// The files that the PS2 version's own disc has too, one path in a line, so that they are not read at every start.
class KnownOriginals {
public:
    explicit KnownOriginals(const fs::path& to) : file_(to / kOriginalsFile) {
        std::error_code ec;
        when_ = fs::last_write_time(file_, ec);
        std::ifstream in(file_);
        for (std::string line; std::getline(in, line);) all_.insert(line);
    }
    bool Has(const fs::path& target, fs::file_time_type changed) const {
        return changed <= when_ && all_.contains(paths::Utf8(target));
    }
    void Add(const std::vector<Job>& jobs) {
        const size_t before = all_.size();
        for (const Job& job : jobs)
            if (job.state == Job::Original) all_.insert(paths::Utf8(job.target.to));
        if (jobs.empty() || (all_.size() == before && all_.empty())) return;
        std::ofstream out(file_);
        for (const std::string& line : all_) out << line << '\n';
    }

private:
    fs::path file_;
    fs::file_time_type when_;
    std::set<std::string> all_;
};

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

bool Convertible(const fs::path& file) { return IsShared(file) || TargetOf(file).kind != Kind::None; }

Report ConvertFolder(const fs::path& mod, const fs::path& to) {
    Report report;
    std::vector<fs::path> shared;
    std::error_code ec;
    try {
        Renew(to);
    } catch (const fs::filesystem_error& e) {
        LOGW("mods: %s", e.what());
    }
    KnownOriginals originals(to);
    std::vector<Job> jobs;
    for (fs::recursive_directory_iterator it(mod, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code no;
        if (it->path().filename().wstring().starts_with(L'.')) it.disable_recursion_pending();
        if (!it->is_regular_file(no)) continue;
        if (IsShared(it->path())) {
            shared.push_back(it->path());
            continue;
        }
        Target target = TargetOf(it->path().lexically_relative(mod));
        if (target.kind == Kind::None) continue;
        const auto changed = it->last_write_time(no);
        const auto made = fs::last_write_time(to / target.to, no);
        if ((!no && made >= changed) || originals.Has(target.to, changed)) {
            report.kept++;
            continue;
        }
        jobs.push_back({it->path(), std::move(target)});
    }
    g_progress.done = 0;
    g_progress.all = uint32_t(jobs.size());
    if (!jobs.empty()) {
        const GameDisc disc;
        std::for_each(std::execution::par, jobs.begin(), jobs.end(), [&](Job& job) {
            Make(job, to, disc);
            ++g_progress.done;
        });
        for (const Job& job : jobs)
            ++(job.state == Job::Made ? report.made : job.state == Job::Failed ? report.failed : report.kept);
        originals.Add(jobs);
    }
    ConvertShared(shared, to, report);
    if (report.made + report.failed)
        LOGR("mods: %s: %u files made the Xbox's, %u already were, %u could not be", paths::Utf8(to.filename()).c_str(),
             report.made, report.kept, report.failed);
    return report;
}

}  // namespace ps2
