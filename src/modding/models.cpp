#include "modding/models.h"

#include <future>
#include <map>
#include <utility>

#include "core/log.h"
#include "common/paths.h"

namespace fs = std::filesystem;

namespace modding::models {

namespace {

using Read = std::pair<std::shared_ptr<const model::Model>, std::string>;
std::map<fs::path, std::shared_future<Read>> g_models;  // the game's thread

const std::shared_future<Read>& Start(const fs::path& file) {
    const fs::path key = file.lexically_normal();
    if (const auto known = g_models.find(key); known != g_models.end()) return known->second;
    return g_models[key] = std::async(std::launch::async, [key] {
                               Read out;
                               out.first = model::Load(key, out.second);
                               if (out.first)
                                   LOGI("modding: %s: %u triangles in %zu parts, %zu animations",
                                        paths::Utf8(key.filename()).c_str(), out.first->triangles,
                                        out.first->parts.size(), out.first->clips.size());
                               return out;
                           }).share();
}

}  // namespace

void Begin(const fs::path& mod) {
    std::error_code ec;
    for (fs::recursive_directory_iterator it(mod, ec), end; !ec && it != end; it.increment(ec))
        if (const fs::path ending = it->path().extension(); ending == L".glb" || ending == L".gltf") Start(it->path());
}

std::shared_ptr<const model::Model> Find(const fs::path& file, std::string& why) {
    const Read& read = Start(file).get();
    why = read.second;
    return read.first;
}

void Forget(const fs::path& mod) {
    const fs::path root = mod.lexically_normal();
    std::erase_if(g_models, [&](const auto& known) {
        const fs::path rel = known.first.lexically_relative(root);
        return !rel.empty() && *rel.begin() != L"..";
    });
}

}  // namespace modding::models
