#include "launcher/addons/folder_question.h"

#include <imgui.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "common/music/library.h"
#include "common/paths.h"
#include "common/texture_packs.h"
#include "launcher/addons/music_install.h"
#include "launcher/addons/pack_install.h"
#include "launcher/ui.h"
#include "launcher/words.h"

using namespace launcher::ui;

namespace launcher::folder_question {

namespace {

struct Asked {
    Kind kind;
    std::filesystem::path folder;
};
std::vector<Asked> g_asked;  // those of the first one's kind are answered together
bool g_fresh = false;

// a wide button with what it means under its name
bool Choice(ImDrawList* list, const char* id, ImVec2 from, ImVec2 size, words::Word name, const std::string& text) {
    Area a = Touch(id, from, size);
    const float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f), x = from.x + S(22), room = size.x - S(80);
    list->AddRectFilled(a.from, a.to, Paint(Mix(kPanel, kPanelHover, lit)), S(8));
    list->AddRect(a.from, a.to, Paint(Mix(kLine, kAmber, lit)), S(8));
    WriteLine(list, kTab, {x, from.y + S(27)}, Paint(kText), words::Get(name), room);
    Write(list, kSmall, {x, from.y + S(48)}, Paint(kDim), text, room);
    Arrow(list, {a.to.x - S(26), from.y + size.y / 2}, S(7), Paint(Mix(kFaint, kAmber, lit)));
    Focus(list, a, S(8));
    return a.clicked;
}

void Take(bool link) {
    const Kind kind = g_asked.front().kind;
    for (const Asked& asked : g_asked) {
        if (asked.kind != kind) continue;
        if (kind == Kind::Music)
            music_install::Add(asked.folder, link);
        else
            pack_install::Add(asked.folder, link ? pack_install::Way::Link : pack_install::Way::Copy);
    }
    std::erase_if(g_asked, [&](const Asked& asked) { return asked.kind == kind; });
}

}  // namespace

void Ask(Kind kind, std::filesystem::path folder) {
    g_asked.push_back({kind, std::move(folder)});
    g_fresh = true;
}

bool Open() { return !g_asked.empty(); }

void Dialog() {
    if (!Open()) return;
    const ImVec2 whole = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(whole);
    ImGui::SetNextWindowFocus();
    ImGui::Begin("##folder_question", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove);
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled({0, 0}, whole, Paint({0, 0, 0, 0.72f}));
    const ImVec2 size = S(640, 392), from{(whole.x - size.x) / 2, (whole.y - size.y) / 2};
    list->AddRectFilled(from, from + size, Paint({0.040f, 0.040f, 0.046f, 1}), S(8));
    Heading(list, from, size.x, words::Get(words::PackFromFolder));
    list->AddRect(from, from + size, Paint(kLine), S(8));
    const float x = from.x + S(30), wide = size.x - S(60);
    const Kind kind = g_asked.front().kind;
    std::string names = paths::Utf8(g_asked.front().folder);
    if (const auto more = std::ranges::count(g_asked, kind, &Asked::kind) - 1; more > 0)
        names += "  +" + std::to_string(more);
    WriteLine(list, kBody, {x, from.y + S(74)}, Paint(kDim), names, wide);
    if (std::exchange(g_fresh, false)) FocusNext();
    const bool music = kind == Kind::Music;
    const std::string into = paths::Utf8(music ? music_library::Into() : texture_packs::Into());
    const words::Word copies = music ? words::SongsCopyText : words::PackCopyText;
    bool chosen = false, link = false;
    if (Choice(list, "##link", {x, from.y + S(98)}, {wide, S(96)}, words::PackLink, words::Get(words::PackLinkText)))
        chosen = link = true;
    if (Choice(list, "##copy", {x, from.y + S(206)}, {wide, S(96)}, words::PackCopy,
               std::string(words::Get(copies)) + "\n" + into))
        chosen = true;
    if (chosen) Take(link);
    if (Button("##cancel", {from.x + size.x - S(180), from.y + size.y - S(62)}, S(150, 42), words::Get(words::Cancel),
               Look::Quiet) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))
        g_asked.clear();
    ImGui::End();
}

}  // namespace launcher::folder_question
