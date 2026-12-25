#include "launcher/addons/page.h"

#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

#include "launcher/addons/folders_section.h"
#include "launcher/addons/music_section.h"
#include "launcher/addons/packs_section.h"
#include "launcher/ui.h"
#include "launcher/window.h"
#include "launcher/words.h"

using namespace launcher::ui;

namespace launcher::addons_page {

namespace {

struct Section {
    words::Word name;
    void (*draw)(ImVec2 from, ImVec2 size);
    bool (*take)(const std::filesystem::path& dropped);  // false for what is not of its kind
};
constexpr Section kSections[] = {{words::AddonTextures, packs_section::Draw, packs_section::Take},
                                 {words::AddonMusic, music_section::Draw, music_section::Take},
                                 {words::AddonFolders, folders_section::Draw, nullptr}};
// textures last: they take any folder, music only one that has songs
constexpr int kTakers[] = {1, 0};
int g_section = 0;

}  // namespace

void Draw(ImVec2 from, ImVec2 size) {
    ImGui::PushID("##addons");
    std::vector<std::string> names;
    for (const Section& s : kSections) names.push_back(words::Get(s.name));
    g_section = Pills(from, names, g_section);
    kSections[g_section].draw({from.x, from.y + S(kPillsHeight)}, {size.x, size.y - S(kPillsHeight)});
    ImGui::PopID();
}

bool Take() {
    bool any = false;
    for (const std::filesystem::path& path : window::Dropped())
        for (int i : kTakers)
            if (kSections[i].take(path)) {
                g_section = i;
                any = true;
                break;
            }
    return any;
}

}  // namespace launcher::addons_page
