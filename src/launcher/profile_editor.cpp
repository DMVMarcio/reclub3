#include "launcher/profile_editor.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "app/app.h"
#include "launcher/profiles.h"
#include "launcher/ui.h"
#include "launcher/words.h"

using namespace launcher::ui;

namespace launcher::profile_editor {

namespace {

struct State {
    bool open = false, fresh = false;  // fresh: a new one
    int id = profiles::kNone;
    char name[40] = {};
    uint32_t color = 0;
    bool type = false;  // the cursor goes to the name
    bool sure = false;  // asked once about deleting
    bool graphics = false;
};
State g;

own_profiles::Own& Edited() { return own_profiles::All()[size_t(g.id - profiles::kReady)]; }

void Begin(bool fresh, int id, const std::string& name, uint32_t color) {
    g = {.open = true, .fresh = fresh, .id = id, .color = color, .type = true};
    // whole letters only: a cut in the middle of one would not be text any more
    size_t length = std::min(name.size(), sizeof(g.name) - 1);
    while (length && length < name.size() && (name[length] & 0xC0) == 0x80) length--;
    std::memcpy(g.name, name.data(), length);
}

std::string FreshName() {
    for (int i = profiles::Count() + 1;; i++) {
        std::string name = std::string(words::Get(words::MyProfile)) + " " + std::to_string(i);
        if (std::ranges::none_of(own_profiles::All(), [&](const auto& own) { return own.name == name; })) return name;
    }
}

std::string Typed() {
    std::string name = g.name;
    while (!name.empty() && name.back() == ' ') name.pop_back();
    return name;
}

void Keep() {
    std::string name = Typed();
    if (name.empty()) name = g.fresh ? FreshName() : NameOf(Edited());
    if (g.fresh) {
        g.id = profiles::Create(name, g.color);
        g.fresh = false;
        return;
    }
    own_profiles::Own& own = Edited();
    own.automatic = own.automatic && name == NameOf(own);  // named, it is not taken for the next unsaved settings
    if (!own.automatic) own.name = name;
    own.color = g.color;
    app::Save();
}

void Copy() {
    Keep();
    own_profiles::Own copy = Edited();
    copy.name = Typed() + " 2";
    copy.automatic = false;
    if (g.id == profiles::Now()) copy.values = own_profiles::Current();
    std::vector<own_profiles::Own>& all = own_profiles::All();
    all.push_back(copy);
    app::Save();
    Edit(profiles::kReady + int(all.size()) - 1);
}

void NameField(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(from, from + size, Paint({1, 1, 1, 0.07f}), S(6));
    ImGui::SetCursorScreenPos({from.x + S(14), from.y + (size.y - ImGui::GetFontSize()) / 2});
    ImGui::PushItemWidth(size.x - S(28));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, kText);
    ImGui::PushStyleColor(ImGuiCol_NavHighlight, ImVec4(0, 0, 0, 0));
    ImVec4 marked = kAmber;
    marked.w = 0.35f;
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, marked);
    if (std::exchange(g.type, false)) ImGui::SetKeyboardFocusHere();
    if (ImGui::InputText("##name", g.name, sizeof(g.name),
                         ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue)) {
        Keep();
        g.open = false;
    }
    bool on = ImGui::IsItemActive() || ImGui::IsItemFocused();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar();
    ImGui::PopItemWidth();
    list->AddRect(from, from + size, Paint(on ? kAmber : kLine), S(6), 0, S(on ? 1.6f : 1));
}

void Swatches(ImVec2 from) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    for (uint32_t i = 0; i < own_profiles::kColors; i++) {
        ImGui::PushID(int(i));
        float r = S(14);
        ImVec2 at{from.x + S(40) * float(i), from.y};
        Area a = Touch("##color", at, {r * 2, r * 2});
        ImGui::PopID();
        ImVec2 middle{at.x + r, at.y + r};
        float on = Ease(a.id, g.color == i ? 1.0f : a.Lit() ? 0.5f : 0.0f, 14);
        list->AddCircleFilled(middle, r * (0.66f + 0.14f * on), Paint(Color(i)), 32);
        list->AddCircle(middle, r, Paint(kText, on), 32, S(1.8f));
        if (a.focused) list->AddCircle(middle, r + S(3), Paint(kAmber), 32, S(2));
        if (a.clicked) g.color = i;
    }
}

}  // namespace

void New() { Begin(true, profiles::kNone, FreshName(), uint32_t(profiles::Count()) % own_profiles::kColors); }

void Edit(int id) {
    g.id = id;
    const own_profiles::Own& own = Edited();
    Begin(false, id, NameOf(own), own.color);
}

bool Open() { return g.open; }
bool ToGraphics() { return std::exchange(g.graphics, false); }

std::string NameOf(const own_profiles::Own& own) { return own.name.empty() ? words::Get(words::MySettings) : own.name; }

ImVec4 Color(uint32_t color) {
    constexpr ImVec4 kAll[own_profiles::kColors] = {{0.98f, 0.64f, 0.13f, 1}, {0.90f, 0.18f, 0.16f, 1},
                                                    {0.30f, 0.86f, 0.34f, 1}, {0.26f, 0.58f, 0.98f, 1},
                                                    {0.68f, 0.40f, 0.95f, 1}, {0.86f, 0.87f, 0.88f, 1}};
    return kAll[color < own_profiles::kColors ? color : 0];
}

void Dialog() {
    static float shown = 0;
    float step = ImGui::GetIO().DeltaTime * 7;
    shown = std::clamp(shown + (g.open ? step : -step), 0.0f, 1.0f);
    if (shown <= 0) return;
    if (g.open &&
        (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)))
        g.open = false;
    ImVec2 whole = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(whole);
    if (shown < 0.2f && g.open) ImGui::SetNextWindowFocus();
    float ease = 1 - (1 - shown) * (1 - shown) * (1 - shown);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ease);
    ImGui::Begin("##profile", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove);
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled({0, 0}, whole, Paint({0, 0, 0, 0.72f}));
    ImVec2 size = S(600, g.fresh ? 356 : 410),
           from{(whole.x - size.x) / 2, (whole.y - size.y) / 2 + S(26) * (1 - ease)};
    list->AddRectFilled(from, from + size, Paint({0.040f, 0.040f, 0.046f, 1}), S(8));
    Heading(list, from, size.x, words::Get(g.fresh ? words::NewProfile : words::EditProfile));
    list->AddRect(from, from + size, Paint(kLine), S(8));
    ImGui::BeginDisabled(!g.open);
    float x = from.x + S(30), wide = size.x - S(60), y = from.y + S(78);
    Write(list, kSmall, {x, y}, Paint(kDim), words::Get(words::ProfileName));
    NameField({x, y + S(24)}, {wide, S(42)});
    Write(list, kSmall, {x, y + S(82)}, Paint(kDim), words::Get(words::ProfileColor));
    Swatches({x, y + S(106)});
    Write(list, kSmall, {x, y + S(150)}, Paint(kFaint),
          words::Get(g.fresh ? words::NewProfileText : words::EditProfileText), wide);
    float foot = from.y + size.y - S(62);
    if (!g.fresh) {
        float row = foot - S(54);
        if (Button("##graphics", {x, row}, S(196, 38), words::Get(words::ChangeSettings), Look::Plain)) {
            Keep();
            profiles::Choose(g.id);
            g.graphics = true;
            g.open = false;
        }
        if (Button("##copy", {x + S(206), row}, S(150, 38), words::Get(words::Duplicate), Look::Plain)) Copy();
        if (Button("##delete", {x + S(366), row}, {wide - S(366), S(38)},
                   words::Get(g.sure ? words::DeleteSure : words::Delete), g.sure ? Look::Main : Look::Plain)) {
            if (g.sure) {
                profiles::Remove(g.id);
                g = {};
            } else {
                g.sure = true;
            }
        }
    }
    if (Button("##keep", {x, foot}, S(196, 42), words::Get(g.fresh ? words::CreateProfile : words::Done), Look::Main)) {
        if (g.open) Keep();
        g.open = false;
    }
    if (Button("##no", {x + S(206), foot}, S(150, 42), words::Get(words::Cancel), Look::Quiet)) g.open = false;
    ImGui::EndDisabled();
    ImGui::End();
    ImGui::PopStyleVar();
}

}  // namespace launcher::profile_editor
