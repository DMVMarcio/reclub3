#include "launcher/addons/foot.h"

#include "launcher/ui.h"
#include "launcher/words.h"

using namespace launcher::ui;

namespace launcher::foot {

namespace {

constexpr float kBar = 50, kSide = 180;  // the side holds the button

bool Answer(ImVec2 from, float width, words::Word word) {
    return Button("##foot", {from.x + width - S(140), from.y + S(7)}, S(128, 36), words::Get(word), Look::Plain);
}

}  // namespace

bool Installing(ImVec2 from, float width, const std::string& name, uint64_t done, uint64_t whole) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(from, {from.x + width, from.y + S(kBar)}, Paint(kPanel), S(8));
    const float part = whole ? float(double(done) / double(whole)) : 0, room = width - S(kSide), x = from.x + S(18);
    const std::string percent = std::to_string(int(part * 100)) + "%";
    WriteLine(list, kSmall, {x, from.y + S(17)}, Paint(kText), words::With(words::PackInstalling, name), room - S(50));
    WriteLine(list, kSmall, {x + room - Measure(kSmall, percent).x, from.y + S(17)}, Paint(kDim), percent);
    Progress(list, {x, from.y + S(33)}, {room, S(6)}, part);
    return Answer(from, width, words::Cancel);
}

bool Fault(ImVec2 from, float width, const std::string& text) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(from, {from.x + width, from.y + S(kBar)}, Paint({0.36f, 0.025f, 0.03f, 0.75f}), S(8));
    const float room = width - S(kSide), high = Measure(kSmall, text, room).y;
    Write(list, kSmall, {from.x + S(18), from.y + (S(kBar) - high) / 2}, Paint(kText), text, room);
    return Answer(from, width, words::Close);
}

}  // namespace launcher::foot
