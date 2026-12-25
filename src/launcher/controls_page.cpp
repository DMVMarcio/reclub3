#include "launcher/controls_page.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "app/app.h"
#include "common/utf8.h"
#include "core/input.h"
#include "input/controller.h"
#include "input/controls.h"
#include "input/keyboard.h"
#include "input/pad_signs.h"
#include "input/rebind.h"
#include "launcher/pad_setup_dialog.h"
#include "launcher/ui.h"
#include "launcher/words.h"
#include "menu/button_label.h"
#include "menu/controls_layout.h"
#include "menu/controls_view.h"
#include "menu/gamepad_art.h"

using namespace launcher::ui;
using controls_layout::Box;
using rebind::Device;

namespace launcher::controls_page {

namespace {

std::optional<Device> g_device;  // the first time, by whether a controller is there
int g_stick = -1;                // whose list is open

// from the layout's own canvas, whose title and prompts are left out, to the page
struct Fit {
    ImVec2 from;
    float scale;
    static constexpr ImVec2 kPart{34, 94}, kPartSize{1212, 534};
    ImVec2 At(ImVec2 p) const { return {from.x + (p.x - kPart.x) * scale, from.y + (p.y - kPart.y) * scale}; }
};

std::string Name(Device device, const std::string& name) {
    if (device == Device::Keyboard) return utf8::From(button_label::Key(name));
    if (name.size() == 1 && !pad_signs::PlayStation())
        return std::string(1, char(std::toupper(name[0])));  // the game's font has signs for these
    return utf8::From(button_label::Controller(name));
}

std::string Does(const std::string& id) { return utf8::From(controls_view::Does(id)); }

float Opacity() { return float(Paint({1, 1, 1, 1}) >> IM_COL32_A_SHIFT) / 255; }  // the page's own, while it fades

std::string Bound(size_t control) {
    if (rebind::Listening(*g_device, control))
        return words::Translate(*g_device == Device::Controller ? "PRESS A BUTTON" : "PRESS A KEY");
    std::string text;
    for (const std::string& name :
         *g_device == Device::Controller ? controller::Buttons(control) : keyboard::Keys(control))
        text += (text.empty() ? "" : ", ") + Name(*g_device, name);
    return text;
}

// what it is bound to: keys as caps, buttons as their signs, smaller when they are many
void DrawBindings(ImDrawList* list, const Box& box, ImVec2 at, float room) {
    constexpr float kGap = 5, kPad = 7;
    std::vector<std::string> names = controls_view::Bindings(*g_device, box);
    const bool pad = *g_device == Device::Controller;
    float high = S(19), total = -S(kGap);
    auto wide = [&](const std::string& name) {
        return pad ? high * 1.35f : std::max(Measure(kSmall, Name(*g_device, name)).x + S(2 * kPad), high);
    };
    for (const std::string& name : names) total += wide(name) + S(kGap);
    float part = std::min(1.0f, room / std::max(total, 1.0f)), x = at.x;
    for (const std::string& name : names) {
        float w = wide(name) * part, half = high / 2;
        if (pad) {
            gamepad_art::Sign(list, name, {x + w / 2, at.y}, high * 1.2f, Opacity());
        } else {
            ImVec2 from{x, at.y - half}, to{x + w, at.y + half};
            list->AddRectFilled(from, to, Paint({1, 1, 1, 0.13f}), S(4));
            list->AddRect(from, to, Paint({1, 1, 1, 0.24f}), S(4));
            std::string text = Name(*g_device, name);
            float inside = w - S(2 * kPad) * part, is = std::min(Measure(kSmall, text).x, inside);
            WriteLine(list, kSmall, {x + (w - is) / 2, at.y}, Paint(kText), text, inside);
        }
        x += w + S(kGap) * part;
    }
}

void DrawBox(const Box& box, int index, const Fit& fit, float height) {
    ImVec2 from = fit.At(box.at), size{box.width * fit.scale, height * fit.scale};
    ImGui::PushID(index);
    Area a = Touch("##box", from, size);
    ImGui::PopID();
    bool waits = controls_view::Listening(*g_device, box);
    float lit = Ease(a.id, waits || a.Lit() ? 1.0f : 0.0f, 16);
    ImDrawList* list = ImGui::GetWindowDrawList();
    std::vector<ImVec2> line;
    for (ImVec2 p : box.line) line.push_back(fit.At(p));
    ImU32 color = Paint(Mix({1, 1, 1, 0.26f}, kAmber, lit));
    list->AddPolyline(line.data(), int(line.size()), color, 0, S(1.2f + 0.8f * lit));
    list->AddCircleFilled(line.front(), S(3.2f), color);
    list->AddRectFilled(a.from, a.to, Paint(Mix({0.05f, 0.052f, 0.064f, 0.96f}, {0.15f, 0.12f, 0.06f, 0.98f}, lit)),
                        S(7));
    list->AddRect(a.from, a.to, color, S(7), 0, S(1 + 0.6f * lit));
    float x = a.from.x + size.y * 0.92f, room = a.to.x - x - S(10);
    gamepad_art::Sign(list, box.id, {a.from.x + size.y * 0.47f, a.from.y + size.y / 2}, size.y * 0.58f, Opacity());
    WriteLine(list, kStrong, {x, a.from.y + size.y * 0.30f}, Paint(Mix(kText, kAmber, lit)), Does(box.id), room);
    ImVec2 below{x, a.from.y + size.y * 0.71f};
    if (waits)
        WriteLine(list, kSmall, below, Paint(kAmber, 0.7f + 0.3f * std::sin(float(ImGui::GetTime()) * 7)),
                  words::Translate(*g_device == Device::Controller ? "PRESS A BUTTON" : "PRESS A KEY"), room);
    else
        DrawBindings(list, box, below, room);
    Focus(list, a, S(7));
    if (!a.clicked) return;
    std::vector<size_t> all = controls_view::ControlsOf(box);
    if (all.size() > 1)
        g_stick = index;
    else
        rebind::Start(*g_device, all[0]);
}

void Devices(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(from, from + size, Paint({0.05f, 0.052f, 0.064f, 0.96f}), size.y / 2);
    float half = size.x / 2, at = Ease("##device", *g_device == Device::Controller ? 1.0f : 0.0f, 14) * half;
    list->AddRectFilled({from.x + at, from.y}, {from.x + at + half, from.y + size.y}, Paint(kAmber), size.y / 2);
    const char* kNames[] = {"KEYBOARD AND MOUSE", "CONTROLLER"};
    constexpr Device kDevices[] = {Device::Keyboard, Device::Controller};
    for (int i = 0; i < 2; i++) {
        ImVec2 part{from.x + half * float(i), from.y};
        Area a = Touch(kNames[i], part, {half, size.y});
        std::string name = words::Translate(kNames[i]);
        float room = half - S(20), wide = std::min(Measure(kStrong, name).x, room);
        bool on = *g_device == kDevices[i];
        WriteLine(list, kStrong, {part.x + (half - wide) / 2, part.y + size.y / 2},
                  on ? Paint({0.08f, 0.05f, 0, 1}) : Paint(a.Lit() ? kText : kDim), name, room);
        Focus(list, a, size.y / 2);
        if (a.clicked) g_device = kDevices[i];
    }
}

void Stick(const Box& box, ImVec2 middle) {
    std::vector<size_t> all = controls_view::ControlsOf(box);
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImVec2 size = S(520, 84 + 50 * float(all.size())), from{middle.x - size.x / 2, middle.y - size.y / 2};
    list->AddRectFilled({0, 0}, ImGui::GetIO().DisplaySize, Paint({0, 0, 0, 0.6f}));
    list->AddRectFilled(from, from + size, Paint({0.055f, 0.057f, 0.068f, 1}), S(12));
    list->AddRect(from, from + size, Paint(kLine), S(12));
    WriteLine(list, kHeading, {from.x + S(24), from.y + S(36)}, Paint(kText),
              Does(box.id) + " - " + words::Translate(box.id), size.x - S(170));
    if (Button("##close", {from.x + size.x - S(124), from.y + S(18)}, S(104, 34), words::Get(words::Close),
               Look::Quiet))
        g_stick = -1;
    for (size_t i = 0; i < all.size(); i++) {
        ImVec2 at{from.x + S(18), from.y + S(68) + S(50) * float(i)};
        const char* id = controls::kAll[all[i]].id;
        Area a = Touch(id, at, {size.x - S(36), S(44)});
        bool waits = rebind::Listening(*g_device, all[i]);
        float lit = Ease(a.id, waits || a.Lit() ? 1.0f : 0.0f, 16), y = at.y + S(22);
        list->AddRectFilled(a.from, a.to, Paint({1, 1, 1, 0.04f + 0.07f * lit}), S(7));
        WriteLine(list, kBody, {at.x + S(16), y}, Paint(kText), Does(id), S(250));
        WriteLine(list, kStrong, {at.x + S(282), y}, Paint(waits ? kAmber : kText), Bound(all[i]), S(186));
        Focus(list, a, S(7));
        if (a.clicked) rebind::Start(*g_device, all[i]);
    }
}

}  // namespace

void Draw(ImVec2 from, ImVec2 size) {
    if (!g_device) g_device = input::AnyController() ? Device::Controller : Device::Keyboard;
    if (rebind::Active()) input::Poll(0);  // the hook on it hears the key (src/common/game_info.cpp)
    const controls_layout::Layout& layout = controls_layout::OnWindow();
    constexpr float kFoot = 46;
    float scale = std::min(size.x / Fit::kPartSize.x, (size.y - S(kFoot)) / Fit::kPartSize.y);
    Fit fit{{from.x + (size.x - Fit::kPartSize.x * scale) / 2, from.y}, scale};
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImGui::BeginDisabled(g_stick >= 0);
    gamepad_art::Draw(list, fit.At(layout.art), layout.art_scale * scale);
    for (size_t i = 0; i < layout.boxes.size(); i++) DrawBox(layout.boxes[i], int(i), fit, layout.box_height);
    ImVec2 device = fit.At(layout.device.from), device_to = fit.At(layout.device.to);
    Devices(device, {device_to.x - device.x, device_to.y - device.y});
    float foot = from.y + size.y - S(18);
    const bool pad = *g_device == Device::Controller;
    WriteLine(list, kSmall, {fit.from.x, foot}, Paint(kDim), words::Get(words::ControlsHint),
              size.x - S(pad ? 470 : 260));
    if (pad && Button("##setup", {from.x + size.x - S(410), foot - S(18)}, S(200, 36),
                      words::Get(words::SetUpController), Look::Plain))
        pad_setup_dialog::Start();
    if (Button("##restore", {from.x + size.x - S(200), foot - S(18)}, S(200, 36), words::Get(words::RestoreControls),
               Look::Plain)) {
        if (pad)
            controller::RestoreDefaults();
        else
            keyboard::RestoreDefaults();
        app::Save();
    }
    ImGui::EndDisabled();
    if (g_stick >= 0) Stick(layout.boxes[size_t(g_stick)], {from.x + size.x / 2, from.y + size.y / 2});
}

bool Back() {
    if (g_stick < 0) return false;
    g_stick = -1;
    return true;
}

}  // namespace launcher::controls_page
