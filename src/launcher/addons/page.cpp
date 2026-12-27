#include "launcher/addons/page.h"

#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

#include "common/language.h"
#include "launcher/addons/folders_section.h"
#include "launcher/addons/mods_section.h"
#include "launcher/addons/music_section.h"
#include "launcher/addons/packs_section.h"
#include "launcher/addons/saves_section.h"
#include "launcher/ui.h"
#include "launcher/window.h"
#include "launcher/words.h"

using namespace launcher::ui;

namespace launcher::addons_page {

namespace {

struct Section {
    const char* pt;
    const char* en;
    words::Word word;
    bool use_word;
    void (*draw)(ImVec2 from, ImVec2 size);
    bool (*take)(const std::filesystem::path& dropped);  // false for what is not of its kind
};
constexpr Section kSections[] = {
    {"Mods", "Mods", words::AddonTextures, false, mods_section::Draw, mods_section::Take},
    {"Saves", "Saves", words::AddonTextures, false, saves_section::Draw, saves_section::Take},
    {nullptr, nullptr, words::AddonTextures, true, packs_section::Draw, packs_section::Take},
    {nullptr, nullptr, words::AddonMusic, true, music_section::Draw, music_section::Take},
    {nullptr, nullptr, words::AddonFolders, true, folders_section::Draw, nullptr}};
// saves zip first (specific check), then music, then texture packs, then mods
constexpr int kTakers[] = {1, 3, 0, 2};
int g_section = 0;

}  // namespace

void Draw(ImVec2 from, ImVec2 size) {
    ImGui::PushID("##addons");
    const bool pt = language::g_setting == 9;
    std::vector<std::string> names;
    for (const Section& s : kSections) names.push_back(s.use_word ? words::Get(s.word) : (pt ? s.pt : s.en));
    g_section = Pills(from, names, g_section);
    kSections[g_section].draw({from.x, from.y + S(kPillsHeight)}, {size.x, size.y - S(kPillsHeight)});
    ImGui::PopID();
}

bool Take() {
    bool any = false;
    for (const std::filesystem::path& path : window::Dropped())
        for (int i : kTakers)
            if (kSections[i].take && kSections[i].take(path)) {
                g_section = i;
                any = true;
                break;
            }
    return any;
}

}  // namespace launcher::addons_page
