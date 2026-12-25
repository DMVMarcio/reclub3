#include "launcher/pad_setup_dialog.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <string>

#include "input/pad_setup.h"
#include "launcher/ui.h"
#include "launcher/words.h"
#include "menu/gamepad_art.h"

using namespace launcher::ui;
using pad_setup::Phase;
using pad_setup::Way;

namespace launcher::pad_setup_dialog {

namespace {

// a ring around the part that is asked for, and an arrow for a stick
void Mark(ImDrawList* list, ImVec2 middle, float scale, const pad_setup::View& view) {
    ImVec2 part = gamepad_art::PartOf(view.id);
    ImVec2 at{middle.x + part.x * scale, middle.y + part.y * scale};
    float beat = 0.5f + 0.5f * std::sin(float(ImGui::GetTime()) * 6);
    bool stick = std::string_view(view.id).ends_with("stick") || std::string_view(view.id).ends_with("thumb");
    float radius = (stick ? gamepad_art::kStickRing + 2 : gamepad_art::kButtonRadius + 3 + 2 * beat) * scale;
    list->AddCircleFilled(at, radius, Paint(kAmber, 0.16f + 0.14f * beat), 48);
    list->AddCircle(at, radius, Paint(kAmber), 48, S(2.6f));
    if (view.way == Way::Press) return;
    ImVec2 way = view.way == Way::Up ? ImVec2{0, -1} : ImVec2{1, 0}, side{-way.y, way.x};
    float from = radius + S(5) + S(5) * beat, size = S(14);
    ImVec2 base{at.x + way.x * from, at.y + way.y * from};
    list->AddTriangleFilled({base.x + way.x * size, base.y + way.y * size},
                            {base.x + side.x * size * 0.8f, base.y + side.y * size * 0.8f},
                            {base.x - side.x * size * 0.8f, base.y - side.y * size * 0.8f}, Paint(kAmber));
}

words::Word Asks(const pad_setup::View& view) {
    switch (view.phase) {
        case Phase::Choosing:
            return words::SetUpChoose;
        case Phase::Done:
            return words::SetUpDone;
        default:
            return view.way == Way::Up      ? words::SetUpPushUp
                   : view.way == Way::Right ? words::SetUpPushRight
                                            : words::SetUpPress;
    }
}

}  // namespace

void Start() { pad_setup::Start(); }
bool Open() { return pad_setup::Active(); }

void Dialog() {
    if (!Open()) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) return pad_setup::Stop();
    const pad_setup::View view = pad_setup::Update();
    const bool asking = view.phase == Phase::Asking, done = view.phase == Phase::Done;
    ImVec2 whole = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(whole);
    ImGui::SetNextWindowFocus();
    // the buttons it hears must not press those of the window too
    ImGui::Begin("##pad_setup", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                     (done ? 0 : ImGuiWindowFlags_NoNav));
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled({0, 0}, whole, Paint({0, 0, 0, 0.72f}));
    ImVec2 size = S(660, 580), from{(whole.x - size.x) / 2, (whole.y - size.y) / 2};
    list->AddRectFilled(from, from + size, Paint({0.040f, 0.040f, 0.046f, 1}), S(8));
    Heading(list, from, size.x, words::Get(words::SetUpController));
    list->AddRect(from, from + size, Paint(kLine), S(8));
    const float middle = from.x + size.x / 2, room = size.x - S(60);
    WriteWrapped(list, kHeading, {middle, from.y + S(68)}, Paint(done ? kGreen : kText), words::Get(Asks(view)), room);
    if (!view.name.empty()) WriteWrapped(list, kSmall, {middle, from.y + S(108)}, Paint(kDim), view.name, room);
    ImVec2 art{middle, from.y + S(302)};
    float scale = S(1.18f);
    gamepad_art::Draw(list, art, scale);
    if (asking) Mark(list, art, scale, view);
    float foot = from.y + size.y - S(62);
    ImVec2 left{from.x + S(30), foot};
    if (asking) {
        WriteWrapped(list, kSmall, {middle, foot - S(48)}, Paint(kDim), words::Get(words::SetUpSkipHint), room);
        Progress(list, {from.x + S(30), foot - S(20)}, {size.x - S(60), S(5)}, float(view.step) / float(view.steps));
        if (Button("##back", left, S(150, 42), words::Get(words::SetUpBack), Look::Plain, view.step > 0))
            pad_setup::Back();
        if (Button("##skip", {left.x + S(160), foot}, S(150, 42), words::Get(words::SetUpSkip), Look::Plain))
            pad_setup::Skip();
    }
    const bool closing = done && ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
    if (Button("##close", {from.x + size.x - S(180), foot}, S(150, 42), words::Get(done ? words::Done : words::Cancel),
               done ? Look::Main : Look::Quiet) ||
        closing)
        pad_setup::Stop();
    ImGui::End();
}

}  // namespace launcher::pad_setup_dialog
