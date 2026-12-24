#include "menu/controls_view.h"

#include <algorithm>
#include <iterator>

#include "input/controller.h"
#include "input/keyboard.h"
#include "input/rebind.h"
#include "menu/button_label.h"
#include "menu/gamepad_art.h"
#include "menu/menu_text.h"

using controls_layout::Box;
using controls_layout::Layout;
using game_font::Face;
using menu_text::Translate;
using rebind::Device;

namespace controls_view {

namespace {

constexpr const char* kStickParts[] = {"_up", "_down", "_left", "_right"};

constexpr ImU32 kWhite = IM_COL32(224, 224, 218, 255), kGray = IM_COL32(186, 186, 180, 255);
constexpr ImU32 kOrange = IM_COL32(236, 160, 32, 255);  // the game's for the row it is on

std::u16string Bound(Device device, size_t control) {
    if (rebind::Listening(device, control))
        return Translate(device == Device::Controller ? "PRESS A BUTTON" : "PRESS A KEY");
    std::u16string text;
    for (const std::string& name :
         device == Device::Controller ? controller::Buttons(control) : keyboard::Keys(control))
        text += (text.empty() ? u"" : u", ") +
                (device == Device::Controller ? button_label::Controller(name) : button_label::Key(name));
    return text;
}

// a stick's four directions in one line; its own name when it moves itself
std::u16string BoundToStick(Device device, const Box& box) {
    std::u16string text;
    bool itself = device == Device::Controller;
    for (const char* part : kStickParts) {
        std::string id = std::string(box.id) + part;
        size_t control = controls::Index(id);
        text += (text.empty() ? u"" : u", ") + Bound(device, control);
        itself = itself && controller::Buttons(control) == std::vector<std::string>{id};
    }
    return itself ? Translate(box.id) : text;
}

std::u16string Caption(const View& view, const Box& box) {
    size_t control = ControlsOf(box).front();
    if (IsStick(box)) control = controls::Index(std::string(box.id) + "_left");  // steering is from left to right
    return view.actions[control].empty() ? Translate(box.id) : view.actions[control];
}

std::u16string Capitals(std::u16string text) {
    for (char16_t& c : text)
        if ((c >= u'a' && c <= u'z') || (c >= u'à' && c <= u'ü')) c = char16_t(c - 0x20);
    return text;
}

// for the layout's own size of the texts
struct Page {
    const Canvas& canvas;
    const Layout& layout;
    const View& view;
    float Size(float size) const { return size * layout.text; }
};

void DrawTitle(const Page& page) {
    const auto& [from, to] = page.layout.title;
    const float square = (to.y - from.y) / 4, head = to.y - from.y;
    const Canvas& canvas = page.canvas;
    canvas.Fill(from, {from.x + head, to.y}, IM_COL32(128, 132, 128, 255));
    float bar = from.x + head + 4;
    canvas.Fill({bar, from.y}, to, IM_COL32(112, 6, 8, 255));
    // the squares of the game's own title bars
    for (int x = 0; bar + float(x + 1) * square <= to.x; x++)
        for (int y = 0; y < 4; y++)
            if ((x * 7 + y * 13 + x * y * 5) % 9 < 2 && x > 20)
                canvas.Fill({bar + 1 + float(x) * square, from.y + 1 + float(y) * square},
                            {bar - 1 + float(x + 1) * square, from.y - 1 + float(y + 1) * square},
                            IM_COL32(176, 28, 26, 150));
    canvas.Fill({from.x, to.y}, {to.x, to.y + 3}, IM_COL32(190, 190, 186, 255));
    canvas.Text(Face::Title, {bar + 16, to.y - 13 * page.layout.text}, page.Size(1.35f), IM_COL32(230, 230, 224, 255),
                Capitals(Translate("CONTROLS")));
}

void DrawDevice(const Page& page) {
    const auto& [from, to] = page.layout.device;
    bool on = page.view.selected == kDeviceRow;
    ImU32 color = on ? kOrange : kWhite;
    float middle = (from.y + to.y) / 2;
    page.canvas.Fill(from, to, on ? IM_COL32(120, 120, 120, 110) : IM_COL32(0, 0, 0, 120), 3);
    page.canvas.Centered(Face::Menu, {(from.x + to.x) / 2, middle + page.Size(8)}, page.Size(0.8f), color,
                         Translate(page.view.device == Device::Controller ? "CONTROLLER" : "KEYBOARD AND MOUSE"));
    page.canvas.Arrow({from.x + 12, middle}, -page.Size(11), color);
    page.canvas.Arrow({to.x - 12, middle}, page.Size(11), color);
}

// The buttons' signs hang below the line they are written on, out of a box as low as ours: they go by their middle
void DrawBound(const Page& page, ImVec2 at, ImU32 color, std::u16string_view text, float room) {
    constexpr float kCapital = 20;  // the height of the face's capitals
    float size = page.Size(0.74f);
    size = std::min(size, size * room / std::max(1.0f, game_font::Width(Face::Menu, text, size)));
    const Canvas& canvas = page.canvas;
    for (const char16_t& c : text) {
        float width = game_font::Width(Face::Menu, {&c, 1}, size);
        if (game_font::IsButton(c))
            game_font::DrawCentered(canvas.List(), Face::Menu,
                                    canvas.At({at.x + width / 2, at.y - kCapital / 2 * size}), size * canvas.Scale(),
                                    IM_COL32_WHITE, c);
        else
            canvas.Text(Face::Menu, at, size, color, {&c, 1});
        at.x += width;
    }
}

void DrawBox(const Page& page, const Box& box, bool on) {
    const Canvas& canvas = page.canvas;
    const float height = page.layout.box_height;
    ImVec2 to{box.at.x + box.width, box.at.y + height};
    canvas.Fill(box.at, to, on ? IM_COL32(48, 38, 20, 255) : IM_COL32(8, 8, 8, 255), 4);
    canvas.Frame(box.at, to, on ? kOrange : IM_COL32(170, 170, 166, 200), on ? 2.5f : 1.5f, 4);
    float x = box.at.x + page.Size(12);
    if (box.sign) {
        game_font::DrawCentered(canvas.List(), Face::Menu, canvas.At({box.at.x + page.Size(24), box.at.y + height / 2}),
                                page.Size(0.95f) * canvas.Scale(), IM_COL32_WHITE, box.sign);
        x = box.at.x + page.Size(44);
    }
    float room = to.x - x - 8;
    canvas.Text(Face::Menu, {x, box.at.y + height * 0.37f}, page.layout.caption, on ? kWhite : kGray,
                Caption(page.view, box), room);
    std::u16string bound =
        IsStick(box) ? BoundToStick(page.view.device, box) : Bound(page.view.device, ControlsOf(box).front());
    DrawBound(page, {x, box.at.y + height * 0.83f}, on ? kOrange : kWhite, bound, room);
}

void DrawParts(const Page& page) {
    const Canvas& canvas = page.canvas;
    const auto& [from, to] = page.layout.parts;
    const Box& box = page.layout.boxes[size_t(page.view.selected)];
    std::vector<size_t> all = ControlsOf(box);
    const float row = (to.y - from.y) / float(all.size()), head = page.Size(56);
    canvas.Fill({0, page.layout.title.to.y + 4}, page.layout.canvas, IM_COL32(0, 0, 0, 150));
    canvas.Fill({from.x - 10, from.y - head}, {to.x + 10, to.y + 10}, IM_COL32(10, 10, 10, 255), 4);
    canvas.Frame({from.x - 10, from.y - head}, {to.x + 10, to.y + 10}, IM_COL32(170, 170, 166, 255), 2, 4);
    canvas.Text(Face::Menu, {from.x + 12, from.y - head * 0.36f}, page.Size(0.95f), kGray, Translate(box.id));
    const float value = (to.x - from.x) / 2;  // where the keys start
    for (size_t i = 0; i < all.size(); i++) {
        bool on = int(i) == *page.view.part;
        float top = from.y + row * float(i), base = top + row * 0.69f;
        if (on) canvas.Fill({from.x, top}, {to.x, top + row}, IM_COL32(120, 120, 120, 110), 3);
        ImU32 color = on ? kOrange : kWhite;
        const char* id = controls::kAll[all[i]].id;
        canvas.Text(Face::Menu, {from.x + 12, base}, page.Size(0.78f), color, Translate(id), value - 22);
        canvas.Text(Face::Menu, {from.x + value, base}, page.Size(0.78f), color, Bound(page.view.device, all[i]),
                    value - 8);
    }
}

void DrawPrompts(const Page& page) {
    ImVec2 at = page.layout.prompts;
    for (const Prompt& p : kPrompts) {
        page.canvas.Text(Face::Menu, at, page.Size(0.8f), IM_COL32_WHITE, {&p.sign, 1});
        page.canvas.Text(Face::Menu, {at.x + page.Size(34), at.y}, page.Size(0.8f), kWhite, Translate(p.text),
                         page.layout.prompt_step - page.Size(34) - 10);
        at.x += page.layout.prompt_step;
    }
}

}  // namespace

bool IsStick(const Box& box) { return std::string_view(box.id).ends_with("_stick"); }

std::vector<size_t> ControlsOf(const Box& box) {
    if (!IsStick(box)) return {controls::Index(box.id)};
    std::vector<size_t> all;
    for (const char* part : kStickParts) all.push_back(controls::Index(std::string(box.id) + part));
    all.push_back(controls::Index(std::string(box.id) == "left_stick" ? "left_thumb" : "right_thumb"));
    return all;
}

void Draw(const Canvas& canvas, const Layout& layout, const View& view) {
    Page page{canvas, layout, view};
    DrawTitle(page);
    DrawDevice(page);
    gamepad_art::Draw(canvas.List(), canvas.At(layout.art), layout.art_scale * canvas.Scale());
    // the selected line over the others
    for (bool on : {false, true})
        for (size_t i = 0; i < layout.boxes.size(); i++)
            if ((int(i) == view.selected) == on)
                canvas.Line(layout.boxes[i].line, on ? kOrange : IM_COL32(170, 170, 166, 190), on ? 3.0f : 1.8f);
    for (size_t i = 0; i < layout.boxes.size(); i++) DrawBox(page, layout.boxes[i], int(i) == view.selected);
    if (view.part) DrawParts(page);
    DrawPrompts(page);
}

}  // namespace controls_view
