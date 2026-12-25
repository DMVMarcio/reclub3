#include "launcher/addons/pack_question.h"

#include <imgui.h>

#include <algorithm>
#include <string>
#include <utility>

#include "common/paths.h"
#include "common/texture_packs.h"
#include "launcher/addons/pack_install.h"
#include "launcher/ui.h"
#include "launcher/words.h"

using namespace launcher::ui;
using launcher::pack_install::Way;

namespace launcher::pack_question {

namespace {

std::vector<std::filesystem::path> g_folders;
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

void Take(Way way) {
    for (const std::filesystem::path& folder : std::exchange(g_folders, {})) pack_install::Add(folder, way);
}

}  // namespace

void Ask(std::vector<std::filesystem::path> folders) {
    for (std::filesystem::path& folder : folders) g_folders.push_back(std::move(folder));
    g_fresh = true;
}

bool Open() { return !g_folders.empty(); }

void Dialog() {
    if (!Open()) return;
    const ImVec2 whole = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(whole);
    ImGui::SetNextWindowFocus();
    ImGui::Begin("##pack_question", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove);
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled({0, 0}, whole, Paint({0, 0, 0, 0.72f}));
    const ImVec2 size = S(640, 392), from{(whole.x - size.x) / 2, (whole.y - size.y) / 2};
    list->AddRectFilled(from, from + size, Paint({0.040f, 0.040f, 0.046f, 1}), S(8));
    Heading(list, from, size.x, words::Get(words::PackFromFolder));
    list->AddRect(from, from + size, Paint(kLine), S(8));
    const float x = from.x + S(30), wide = size.x - S(60);
    std::string names = paths::Utf8(g_folders.front());
    if (g_folders.size() > 1) names += "  +" + std::to_string(g_folders.size() - 1);
    WriteLine(list, kBody, {x, from.y + S(74)}, Paint(kDim), names, wide);
    if (std::exchange(g_fresh, false)) FocusNext();
    const std::string into = paths::Utf8(texture_packs::Into());
    if (Choice(list, "##link", {x, from.y + S(98)}, {wide, S(96)}, words::PackLink, words::Get(words::PackLinkText)))
        Take(Way::Link);
    if (Choice(list, "##copy", {x, from.y + S(206)}, {wide, S(96)}, words::PackCopy,
               std::string(words::Get(words::PackCopyText)) + "\n" + into))
        Take(Way::Copy);
    if (Button("##cancel", {from.x + size.x - S(180), from.y + size.y - S(62)}, S(150, 42), words::Get(words::Cancel),
               Look::Quiet) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))
        g_folders.clear();
    ImGui::End();
}

}  // namespace launcher::pack_question
