#include "launcher/addons/page.h"

#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

#include "launcher/addons/folders_section.h"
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
    bool (*take)(const std::filesystem::path& dropped);  // false for what is not of its kind; may be null
};
constexpr Section kSections[] = {{words::AddonTextures, packs_section::Draw, packs_section::Take},
                                 {words::AddonFolders, folders_section::Draw, nullptr}};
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
        for (int i = 0; i < int(std::size(kSections)); i++)
            if (kSections[i].take && kSections[i].take(path)) {
                g_section = i;
                any = true;
                break;
            }
    return any;
}

}  // namespace launcher::addons_page
