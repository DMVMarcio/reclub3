#include "menu/panel_settings.h"

#include <algorithm>
#include <string>
#include <vector>

#include "common/ray_tracing.h"
#include "menu/menu_text.h"
#include "menu/option_list.h"

namespace panel_settings {
namespace {

constexpr ImU32 kAmber = IM_COL32(250, 163, 33, 255);
constexpr ImU32 kAmberSoft = IM_COL32(250, 163, 33, 46);
constexpr ImU32 kText = IM_COL32(242, 242, 240, 255);
constexpr ImU32 kDarkText = IM_COL32(14, 14, 16, 255);
constexpr ImU32 kDim = IM_COL32(242, 242, 240, 160);
constexpr ImU32 kCard = IM_COL32(20, 20, 24, 224);
constexpr ImU32 kCardHover = IM_COL32(34, 31, 30, 238);
constexpr ImU32 kLine = IM_COL32(255, 255, 255, 24);
constexpr ImU32 kLineLit = IM_COL32(250, 163, 33, 180);

std::string Utf8(const std::u16string& s) {
    std::string out;
    out.reserve(s.size());
    for (char16_t c : s) {
        if (c < 0x80) {
            out.push_back(char(c));
        } else if (c < 0x800) {
            out.push_back(char(0xC0 | (c >> 6)));
            out.push_back(char(0x80 | (c & 0x3F)));
        } else {
            out.push_back(char(0xE0 | (c >> 12)));
            out.push_back(char(0x80 | ((c >> 6) & 0x3F)));
            out.push_back(char(0x80 | (c & 0x3F)));
        }
    }
    return out;
}

std::string Localized(const std::string& key) { return Utf8(menu_text::Translate(key)); }

std::vector<option_list::Option> Gather(int tab) {
    using option_list::Page;
    std::vector<option_list::Option> out;
    auto add = [&](Page p) {
        auto items = option_list::List(p);
        out.insert(out.end(), std::make_move_iterator(items.begin()), std::make_move_iterator(items.end()));
    };
    switch (tab) {
        case 1:
            add(Page::Video);
            break;
        case 2:
            add(Page::Graphics);
            if (ray_tracing::g_available) add(Page::Rays);
            break;
        case 3:
            add(Page::Light);
            add(Page::Colour);
            break;
        case 4:
            add(Page::Surfaces);
            break;
        case 5:
            add(Page::Effects);
            break;
        case 6:
            add(Page::Weather);
            add(Page::Lens);
            break;
        case 7:
            add(Page::Display);
            add(Page::General);
            break;
        default:
            break;
    }
    return out;
}

bool DrawToggle(int idx, float width, const std::string& label, bool on, bool restart, bool focused, float u, bool pt,
                ImFont* body, ImFont* strong) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float h = 38.0f * u;
    ImGui::PushID(idx);
    bool clicked = ImGui::InvisibleButton("##opt_tog", ImVec2(width, h));
    const bool hov = ImGui::IsItemHovered();
    ImGui::PopID();

    dl->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + h), hov || focused ? kCardHover : kCard, 6.0f * u);
    dl->AddRect(pos, ImVec2(pos.x + width, pos.y + h), focused ? kLineLit : kLine, 6.0f * u, 0,
                focused ? 1.5f * u : 1.0f);
    if (on || focused) {
        dl->AddRectFilled(ImVec2(pos.x, pos.y + 6.0f * u), ImVec2(pos.x + 3.0f * u, pos.y + h - 6.0f * u), kAmber,
                          1.5f * u);
    }

    ImFont* font = body ? body : ImGui::GetFont();
    const float fsz = 14.5f * u;
    dl->AddText(font, fsz, ImVec2(pos.x + 12.0f * u, pos.y + (h - fsz) * 0.5f), kText, label.c_str());

    if (restart) {
        const char* tag = pt ? "REINICIE" : "RESTART";
        const float tsz = 10.5f * u;
        ImFont* sf = strong ? strong : font;
        const ImVec2 ts = sf->CalcTextSizeA(tsz, FLT_MAX, 0.0f, tag);
        const float rx = pos.x + width - 58.0f * u - ts.x - 16.0f * u;
        const float ry = pos.y + (h - (ts.y + 6.0f * u)) * 0.5f;
        dl->AddRectFilled(ImVec2(rx, ry), ImVec2(rx + ts.x + 10.0f * u, ry + ts.y + 6.0f * u), kAmberSoft, 4.0f * u);
        dl->AddText(sf, tsz, ImVec2(rx + 5.0f * u, ry + 3.0f * u), kAmber, tag);
    }

    const float pw = 40.0f * u;
    const float ph = 20.0f * u;
    const float px = pos.x + width - pw - 12.0f * u;
    const float py = pos.y + (h - ph) * 0.5f;
    dl->AddRectFilled(ImVec2(px, py), ImVec2(px + pw, py + ph), on ? kAmber : IM_COL32(255, 255, 255, 32), ph * 0.5f);
    const float kr = ph * 0.38f;
    const float kx = on ? (px + pw - ph * 0.5f) : (px + ph * 0.5f);
    dl->AddCircleFilled(ImVec2(kx, py + ph * 0.5f), kr, on ? kDarkText : kText, 16);
    return clicked;
}

int DrawStepper(int idx, float width, const std::string& label, const std::string& value, bool restart, bool focused,
                float u, bool pt, ImFont* body, ImFont* strong) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float h = 38.0f * u;
    int delta = 0;

    dl->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + h), focused ? kCardHover : kCard, 6.0f * u);
    dl->AddRect(pos, ImVec2(pos.x + width, pos.y + h), focused ? kLineLit : kLine, 6.0f * u, 0,
                focused ? 1.5f * u : 1.0f);
    if (focused) {
        dl->AddRectFilled(ImVec2(pos.x, pos.y + 6.0f * u), ImVec2(pos.x + 3.0f * u, pos.y + h - 6.0f * u), kAmber,
                          1.5f * u);
    }

    ImFont* font = body ? body : ImGui::GetFont();
    ImFont* sf = strong ? strong : font;
    const float fsz = 14.5f * u;
    dl->AddText(font, fsz, ImVec2(pos.x + 12.0f * u, pos.y + (h - fsz) * 0.5f), kText, label.c_str());

    const float val_w = 186.0f * u;
    const float vx = pos.x + width - val_w - 10.0f * u;
    const float btn_w = 26.0f * u;

    if (restart) {
        const char* tag = pt ? "REINICIE" : "RESTART";
        const float tsz = 10.5f * u;
        const ImVec2 ts = sf->CalcTextSizeA(tsz, FLT_MAX, 0.0f, tag);
        const float rx = vx - ts.x - 16.0f * u;
        const float ry = pos.y + (h - (ts.y + 6.0f * u)) * 0.5f;
        dl->AddRectFilled(ImVec2(rx, ry), ImVec2(rx + ts.x + 10.0f * u, ry + ts.y + 6.0f * u), kAmberSoft, 4.0f * u);
        dl->AddText(sf, tsz, ImVec2(rx + 5.0f * u, ry + 3.0f * u), kAmber, tag);
    }

    ImGui::PushID(idx);
    ImGui::SetCursorScreenPos(ImVec2(vx, pos.y));
    if (ImGui::InvisibleButton("##prev", ImVec2(btn_w, h))) delta = -1;
    const bool hov_l = ImGui::IsItemHovered();

    ImGui::SetCursorScreenPos(ImVec2(vx + val_w - btn_w, pos.y));
    if (ImGui::InvisibleButton("##next", ImVec2(btn_w, h))) delta = 1;
    const bool hov_r = ImGui::IsItemHovered();
    ImGui::PopID();

    dl->AddText(sf, 15.0f * u, ImVec2(vx + 7.0f * u, pos.y + (h - 15.0f * u) * 0.5f), hov_l ? kAmber : kDim, "<");
    dl->AddText(sf, 15.0f * u, ImVec2(vx + val_w - btn_w + 9.0f * u, pos.y + (h - 15.0f * u) * 0.5f),
                hov_r ? kAmber : kDim, ">");

    const ImVec2 vs = sf->CalcTextSizeA(14.0f * u, FLT_MAX, 0.0f, value.c_str());
    dl->AddText(sf, 14.0f * u, ImVec2(vx + (val_w - vs.x) * 0.5f, pos.y + (h - vs.y) * 0.5f), kAmber, value.c_str());
    ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + h));
    return delta;
}

}  // namespace

const char* TabName(int tab, bool pt) {
    constexpr const char* kEn[kTabCount] = {"Party",    "Video",   "Graphics", "Lighting",
                                            "Surfaces", "Effects", "Weather",  "HUD & General"};
    constexpr const char* kPt[kTabCount] = {"Party",       "Video",   "Graficos", "Luz e Cor",
                                            "Superficies", "Efeitos", "Clima",    "HUD e Geral"};
    const int i = std::clamp(tab, 0, kTabCount - 1);
    return pt ? kPt[i] : kEn[i];
}

int DrawPage(int tab, float width, float max_height, int focus_row, float u, bool pt, ImFont* body, ImFont* strong) {
    const auto opts = Gather(tab);
    const int count = int(opts.size());
    const float row_h = 44.0f * u;
    const float height = std::min(max_height, std::max(row_h * 2.0f, float(count) * row_h + 6.0f * u));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    if (ImGui::BeginChild("##f10_settings_scroll", ImVec2(width, height), false, ImGuiWindowFlags_NoBackground)) {
        const float inner = width - 10.0f * u;
        for (int i = 0; i < count; ++i) {
            const auto& opt = opts[size_t(i)];
            const bool focused = (i == focus_row);
            const std::string label = Localized(opt.label);
            if (opt.OnOff()) {
                if (DrawToggle(i, inner, label, opt.value == "ON", opt.restart, focused, u, pt, body, strong) &&
                    opt.step)
                    opt.step(1);
            } else {
                const std::string val = Localized(opt.value);
                if (int d = DrawStepper(i, inner, label, val, opt.restart, focused, u, pt, body, strong);
                    d != 0 && opt.step)
                    opt.step(d);
            }
            if (focused && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY(0.5f);
            ImGui::Dummy(ImVec2(0, 6.0f * u));
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    return count;
}

void HandlePadAction(int tab, int focus_row, int delta, bool confirm) {
    const auto opts = Gather(tab);
    if (focus_row < 0 || focus_row >= int(opts.size())) return;
    const auto& opt = opts[size_t(focus_row)];
    if (!opt.step) return;
    if (delta != 0)
        opt.step(delta);
    else if (confirm)
        opt.step(1);
}

}  // namespace panel_settings
