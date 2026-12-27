#include "menu/stance_panel.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "common/language.h"
#include "common/stance.h"
#include "core/input.h"
#include "game/menus.h"
#include "menu/party_panel.h"

namespace stance_panel {
namespace {

constexpr float kPi = 3.14159265f;

// Native Midnight Club 3 Garage UI palette (matches shot_22 / shot_49 Garage chrome & cyan/gold highlights).
constexpr ImU32 kBgDark = IM_COL32(8, 10, 14, 224);
constexpr ImU32 kHeaderBg = IM_COL32(16, 22, 30, 240);
constexpr ImU32 kBorderChrome = IM_COL32(175, 188, 202, 185);
constexpr ImU32 kBorderLit = IM_COL32(72, 198, 255, 235);
constexpr ImU32 kCyan = IM_COL32(88, 210, 255, 255);
constexpr ImU32 kGold = IM_COL32(250, 174, 38, 255);
constexpr ImU32 kRedChevron = IM_COL32(214, 32, 26, 255);
constexpr ImU32 kWhite = IM_COL32(244, 246, 248, 255);
constexpr ImU32 kDim = IM_COL32(190, 200, 212, 190);
constexpr ImU32 kBarTrack = IM_COL32(30, 36, 46, 230);
constexpr ImU32 kBarFill = IM_COL32(250, 166, 33, 255);
constexpr ImU32 kBarCenter = IM_COL32(140, 160, 180, 170);
constexpr ImU32 kRowSelBg = IM_COL32(250, 166, 33, 34);
constexpr ImU32 kBlueX = IM_COL32(44, 132, 235, 255);
constexpr ImU32 kGreenA = IM_COL32(108, 196, 62, 255);
constexpr ImU32 kRedB = IM_COL32(218, 56, 46, 255);

bool g_open = false;
int g_row = 0;

bool g_prev_x = false;
bool g_prev_a = false;
bool g_prev_b = false;
bool g_prev_up = false;
bool g_prev_down = false;
float g_repeat_timer = 0.0f;

bool Pt() { return language::g_setting == 9; }

// Row indices depend on whether front & rear axles are linked.
int RowCount(const stance::Tuning& st) { return st.link_axles ? 4 : 6; }

enum class RowKind { Link, CamberF, CamberR, SpaceF, SpaceR, Reset };

RowKind KindOf(const stance::Tuning& st, int row) {
    if (st.link_axles) {
        static constexpr RowKind kLinked[] = {RowKind::Link, RowKind::CamberF, RowKind::SpaceF, RowKind::Reset};
        return kLinked[std::clamp(row, 0, 3)];
    }
    static constexpr RowKind kSplit[] = {RowKind::Link,   RowKind::CamberF, RowKind::CamberR,
                                         RowKind::SpaceF, RowKind::SpaceR,  RowKind::Reset};
    return kSplit[std::clamp(row, 0, 5)];
}

void AdjustRow(stance::Tuning& st, RowKind kind, float dir, bool pressed) {
    bool changed = false;
    switch (kind) {
        case RowKind::Link:
            if (pressed || dir != 0.0f) {
                st.link_axles = !st.link_axles;
                if (st.link_axles) {
                    st.camber_rear = st.camber_front;
                    st.spacing_rear = st.spacing_front;
                }
                changed = true;
            }
            break;
        case RowKind::CamberF:
            if (dir != 0.0f) {
                st.camber_front = std::clamp(st.camber_front + dir * 0.5f, -15.0f, 5.0f);
                if (st.link_axles) st.camber_rear = st.camber_front;
                changed = true;
            }
            break;
        case RowKind::CamberR:
            if (dir != 0.0f) {
                st.camber_rear = std::clamp(st.camber_rear + dir * 0.5f, -15.0f, 5.0f);
                changed = true;
            }
            break;
        case RowKind::SpaceF:
            if (dir != 0.0f) {
                st.spacing_front = std::clamp(st.spacing_front + dir * 0.5f, -8.0f, 15.0f);
                if (st.link_axles) st.spacing_rear = st.spacing_front;
                changed = true;
            }
            break;
        case RowKind::SpaceR:
            if (dir != 0.0f) {
                st.spacing_rear = std::clamp(st.spacing_rear + dir * 0.5f, -8.0f, 15.0f);
                changed = true;
            }
            break;
        case RowKind::Reset:
            if (pressed) {
                st = stance::Tuning{};
                changed = true;
            }
            break;
    }
    if (changed) stance::SetCurrent(st);
}

// Draws a crisp 5-spoke wheel/rim icon matching MC3's Garage wheel tab iconography.
void DrawWheelIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 rim_col, ImU32 tire_col) {
    dl->AddCircleFilled(c, r, tire_col, 24);
    dl->AddCircle(c, r, rim_col, 24, std::max(1.5f, r * 0.14f));
    dl->AddCircle(c, r * 0.68f, rim_col, 20, std::max(1.2f, r * 0.11f));
    dl->AddCircleFilled(c, r * 0.22f, rim_col, 12);
    for (int i = 0; i < 5; ++i) {
        const float a = -kPi * 0.5f + float(i) * (2.0f * kPi / 5.0f);
        const ImVec2 p0{c.x + std::cos(a) * (r * 0.20f), c.y + std::sin(a) * (r * 0.20f)};
        const ImVec2 p1{c.x + std::cos(a) * (r * 0.66f), c.y + std::sin(a) * (r * 0.66f)};
        dl->AddLine(p0, p1, rim_col, std::max(1.4f, r * 0.13f));
    }
}

void DrawButtonBadge(ImDrawList* dl, ImVec2 c, float r, ImU32 col, const char* letter) {
    dl->AddCircleFilled(c, r, col, 16);
    dl->AddCircle(c, r, IM_COL32(255, 255, 255, 170), 16, 1.0f);
    const ImVec2 ts = ImGui::CalcTextSize(letter);
    dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), IM_COL32(255, 255, 255, 255), letter);
}

void DrawChevron(ImDrawList* dl, ImVec2 tip, float s, ImU32 col) {
    const ImVec2 pts[] = {
        {tip.x - s * 1.1f, tip.y - s * 0.65f},  {tip.x - s * 0.45f, tip.y - s * 0.65f}, {tip.x, tip.y},
        {tip.x - s * 0.45f, tip.y + s * 0.65f}, {tip.x - s * 1.1f, tip.y + s * 0.65f},  {tip.x - s * 0.65f, tip.y},
    };
    dl->AddConvexPolyFilled(pts, 4, col);
    const ImVec2 lower[] = {pts[0], pts[2], pts[3], pts[4], pts[5]};
    (void)lower;
    dl->AddTriangleFilled(pts[0], pts[1], pts[2], col);
    dl->AddTriangleFilled(pts[0], pts[2], pts[5], col);
    dl->AddTriangleFilled(pts[5], pts[2], pts[3], col);
    dl->AddTriangleFilled(pts[5], pts[3], pts[4], col);
}

}  // namespace

bool Open() { return g_open && menus::InGarage(); }

bool Message(uint32_t msg, uintptr_t wp) {
    if (!menus::InGarage() || party_panel::Open()) return false;
    if (msg == WM_KEYDOWN && wp == VK_F7) {
        g_open = !g_open;
        g_row = 0;
        return true;
    }
    if (!g_open) return false;
    if (msg == WM_KEYDOWN) {
        stance::Tuning st = stance::Current();
        const int count = RowCount(st);
        if (wp == VK_ESCAPE || wp == VK_BACK) {
            g_open = false;
            return true;
        }
        if (wp == VK_UP || wp == 'W') {
            g_row = (g_row + count - 1) % count;
            return true;
        }
        if (wp == VK_DOWN || wp == 'S') {
            g_row = (g_row + 1) % count;
            return true;
        }
        if (wp == VK_LEFT || wp == 'A') {
            AdjustRow(st, KindOf(st, g_row), -1.0f, false);
            return true;
        }
        if (wp == VK_RIGHT || wp == 'D') {
            AdjustRow(st, KindOf(st, g_row), +1.0f, false);
            return true;
        }
        if (wp == VK_RETURN || wp == VK_SPACE) {
            AdjustRow(st, KindOf(st, g_row), 0.0f, true);
            g_row = std::min(g_row, RowCount(stance::Current()) - 1);
            return true;
        }
    }
    return false;
}

void Pad(input::Pad& pad) {
    if (!menus::InGarage() || party_panel::Open()) {
        g_open = false;
        g_prev_x = g_prev_a = g_prev_b = g_prev_up = g_prev_down = false;
        return;
    }

    const bool x_btn = pad.analog[2] > 0;
    const bool a_btn = pad.analog[0] > 0;
    const bool b_btn = pad.analog[1] > 0;
    const bool up = (pad.buttons & 0x0001) != 0 || pad.ly > 16000;
    const bool down = (pad.buttons & 0x0002) != 0 || pad.ly < -16000;
    const bool left = (pad.buttons & 0x0004) != 0 || pad.lx < -14000;
    const bool right = (pad.buttons & 0x0008) != 0 || pad.lx > 14000;

    // X toggles the native Garage Stance tab.
    if (x_btn && !g_prev_x) {
        g_open = !g_open;
        g_row = 0;
        pad.analog[2] = 0;
    }

    if (g_open) {
        stance::Tuning st = stance::Current();
        const int count = RowCount(st);
        g_row = std::clamp(g_row, 0, count - 1);

        if (up && !g_prev_up) g_row = (g_row + count - 1) % count;
        if (down && !g_prev_down) g_row = (g_row + 1) % count;
        if (a_btn && !g_prev_a) {
            AdjustRow(st, KindOf(st, g_row), 0.0f, true);
            g_row = std::min(g_row, RowCount(stance::Current()) - 1);
        }
        if (b_btn && !g_prev_b) g_open = false;

        const float dt = ImGui::GetIO().DeltaTime > 0.0f ? ImGui::GetIO().DeltaTime : (1.0f / 60.0f);
        if (left || right) {
            g_repeat_timer -= dt;
            if (g_repeat_timer <= 0.0f) {
                AdjustRow(st, KindOf(st, g_row), right ? 1.0f : -1.0f, false);
                g_repeat_timer = 0.065f;
            }
        } else {
            g_repeat_timer = 0.0f;
        }

        // Preserve right-stick camera orbit so the player can inspect wheel camber/spacing live from any angle.
        const int16_t rx = pad.rx, ry = pad.ry;
        const bool connected = pad.connected;
        pad = input::Pad{.connected = connected, .rx = rx, .ry = ry};
    }

    g_prev_x = x_btn;
    g_prev_a = a_btn;
    g_prev_b = b_btn;
    g_prev_up = up;
    g_prev_down = down;
}

void Draw() {
    if (!menus::InGarage() || party_panel::Open()) {
        g_open = false;
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const float W = io.DisplaySize.x;
    const float H = io.DisplaySize.y;
    const float u = std::max(H / 900.0f, 0.78f);

    // 1. Native Garage header tab (sits directly inside MC3's chrome top header bar with a wheel icon).
    {
        const char* tab_label = Pt() ? "CAMBAGEM" : "STANCE";
        const ImVec2 ts = ImGui::CalcTextSize(tab_label);
        const float tab_h = 34.0f * u;
        const float icon_r = 10.5f * u;
        const float badge_r = 8.5f * u;
        const float tab_w = 14.0f * u + icon_r * 2.0f + 10.0f * u + ts.x + 12.0f * u + badge_r * 2.0f + 12.0f * u;
        // Align vertically with MC3's Garage "MENU PRINCIPAL" header bar (~6.5% from top, right edge ~89.5% of width).
        const float tab_x = W * 0.895f - tab_w;
        const float tab_y = H * 0.064f;

        ImGui::SetNextWindowPos(ImVec2(tab_x, tab_y), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(tab_w, tab_h), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
        if (ImGui::Begin("##garage_stance_tab", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav)) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 p0 = ImGui::GetWindowPos();
            const ImVec2 p1{p0.x + tab_w, p0.y + tab_h};
            if (ImGui::InvisibleButton("##stance_tab_btn", ImVec2(tab_w, tab_h))) {
                g_open = !g_open;
                g_row = 0;
            }
            const bool hov = ImGui::IsItemHovered();
            const bool lit = g_open || hov;

            dl->AddRectFilled(p0, p1, lit ? IM_COL32(18, 28, 40, 238) : kHeaderBg, 8.0f * u);
            dl->AddRect(p0, p1, lit ? kBorderLit : kBorderChrome, 8.0f * u, 0, lit ? 1.8f * u : 1.2f * u);
            if (g_open) {
                dl->AddRectFilled(ImVec2(p0.x + 8.0f * u, p1.y - 3.0f * u), ImVec2(p1.x - 8.0f * u, p1.y), kCyan,
                                  1.5f * u);
            }

            const float cy = (p0.y + p1.y) * 0.5f;
            DrawWheelIcon(dl, ImVec2(p0.x + 14.0f * u + icon_r, cy), icon_r, lit ? kGold : kWhite,
                          IM_COL32(16, 18, 22, 255));
            const float tx = p0.x + 14.0f * u + icon_r * 2.0f + 10.0f * u;
            dl->AddText(ImVec2(tx, cy - ts.y * 0.5f), lit ? kGold : kWhite, tab_label);
            DrawButtonBadge(dl, ImVec2(p1.x - 12.0f * u - badge_r, cy), badge_r, kBlueX, "X");
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }

    if (!g_open) return;

    // 2. Native MC3 Garage-styled Stance sub-menu panel (docked cleanly on the left so the car remains visible).
    stance::Tuning st = stance::Current();
    const int count = RowCount(st);
    g_row = std::clamp(g_row, 0, count - 1);

    const float pw = std::min(420.0f * u, W * 0.40f);
    const float row_h = 44.0f * u;
    const float hdr_h = 44.0f * u;
    const float ftr_h = 34.0f * u;
    const float pad = 16.0f * u;
    const float ph = hdr_h + pad + float(count) * (row_h + 6.0f * u) + 8.0f * u + ftr_h;
    const float px = W * 0.065f;
    const float py = H * 0.145f;

    ImGui::SetNextWindowPos(ImVec2(px, py), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(pw, ph), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));

    if (ImGui::Begin("##garage_stance_menu", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoNav)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p0 = ImGui::GetWindowPos();
        const ImVec2 p1{p0.x + pw, p0.y + ph};

        // Main Garage chrome frame
        dl->AddRectFilled(p0, p1, kBgDark, 10.0f * u);
        dl->AddRectFilled(p0, ImVec2(p1.x, p0.y + hdr_h), kHeaderBg, 10.0f * u, ImDrawFlags_RoundCornersTop);
        dl->AddLine(ImVec2(p0.x, p0.y + hdr_h), ImVec2(p1.x, p0.y + hdr_h), kBorderChrome, 1.2f * u);
        dl->AddRect(p0, p1, kBorderChrome, 10.0f * u, 0, 1.5f * u);

        // Header wheel icon + title
        const float hcy = p0.y + hdr_h * 0.5f;
        DrawWheelIcon(dl, ImVec2(p0.x + 24.0f * u, hcy), 11.0f * u, kCyan, IM_COL32(14, 18, 24, 255));
        const char* title = Pt() ? "RODAS  \\  CAMBAGEM & ESPACAMENTO" : "WHEELS  \\  CAMBER & SPACING";
        const ImVec2 tts = ImGui::CalcTextSize(title);
        dl->AddText(ImVec2(p0.x + 44.0f * u, hcy - tts.y * 0.5f), kWhite, title);

        bool changed = false;
        float y = p0.y + hdr_h + pad;

        for (int i = 0; i < count; ++i) {
            const RowKind kind = KindOf(st, i);
            const ImVec2 r0{p0.x + pad, y};
            const ImVec2 r1{p1.x - pad, y + row_h};
            const bool sel = (i == g_row);

            ImGui::SetCursorScreenPos(r0);
            ImGui::PushID(i);
            const bool clicked = ImGui::InvisibleButton("##row", ImVec2(r1.x - r0.x, row_h));
            const bool hov = ImGui::IsItemHovered();
            const bool held = ImGui::IsItemActive();
            ImGui::PopID();
            if (hov) g_row = i;

            if (sel) {
                dl->AddRectFilled(r0, r1, kRowSelBg, 6.0f * u);
                dl->AddRect(r0, r1, IM_COL32(250, 174, 38, 120), 6.0f * u, 0, 1.0f * u);
                DrawChevron(dl, ImVec2(r0.x + 15.0f * u, (r0.y + r1.y) * 0.5f), 8.5f * u, kRedChevron);
            }

            const float tx = r0.x + 24.0f * u;
            const float cy = (r0.y + r1.y) * 0.5f;

            auto draw_slider_row = [&](const char* label, float& val, float vmin, float vmax, const char* fmt) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), fmt, val);
                const ImVec2 lts = ImGui::CalcTextSize(label);
                const ImVec2 vts = ImGui::CalcTextSize(buf);
                dl->AddText(ImVec2(tx, r0.y + 4.0f * u), sel ? kGold : kWhite, label);
                dl->AddText(ImVec2(r1.x - 10.0f * u - vts.x, r0.y + 4.0f * u), sel ? kCyan : kDim, buf);

                const float bx0 = tx;
                const float bx1 = r1.x - 10.0f * u;
                const float by0 = r0.y + lts.y + 10.0f * u;
                const float by1 = by0 + 10.0f * u;
                dl->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx1, by1), kBarTrack, 4.0f * u);

                const float zero_t = (0.0f - vmin) / (vmax - vmin);
                const float cur_t = std::clamp((val - vmin) / (vmax - vmin), 0.0f, 1.0f);
                const float zx = bx0 + zero_t * (bx1 - bx0);
                const float cx = bx0 + cur_t * (bx1 - bx0);
                dl->AddRectFilled(ImVec2(std::min(zx, cx), by0), ImVec2(std::max(zx, cx), by1), sel ? kBarFill : kCyan,
                                  3.0f * u);
                dl->AddLine(ImVec2(zx, by0 - 2.0f * u), ImVec2(zx, by1 + 2.0f * u), kBarCenter, 1.5f * u);
                dl->AddCircleFilled(ImVec2(cx, (by0 + by1) * 0.5f), 6.0f * u, sel ? kWhite : kDim, 14);

                if (held && ImGui::IsMouseDragging(0, 0.0f) || (clicked && io.MousePos.y >= by0 - 8.0f * u)) {
                    const float t = std::clamp((io.MousePos.x - bx0) / std::max(bx1 - bx0, 1.0f), 0.0f, 1.0f);
                    const float raw = vmin + t * (vmax - vmin);
                    const float snapped = std::round(raw * 2.0f) * 0.5f;
                    if (snapped != val) {
                        val = snapped;
                        changed = true;
                    }
                }
            };

            switch (kind) {
                case RowKind::Link: {
                    const char* lbl = Pt() ? "Eixos Sincronizados" : "Link Front & Rear Axles";
                    const char* val_s = st.link_axles ? (Pt() ? "SIM" : "ON") : (Pt() ? "NAO" : "OFF");
                    const ImVec2 lts = ImGui::CalcTextSize(lbl);
                    const ImVec2 vts = ImGui::CalcTextSize(val_s);
                    dl->AddText(ImVec2(tx, cy - lts.y * 0.5f), sel ? kGold : kWhite, lbl);
                    dl->AddText(ImVec2(r1.x - 10.0f * u - vts.x, cy - vts.y * 0.5f), st.link_axles ? kCyan : kDim,
                                val_s);
                    if (clicked) {
                        st.link_axles = !st.link_axles;
                        if (st.link_axles) {
                            st.camber_rear = st.camber_front;
                            st.spacing_rear = st.spacing_front;
                        }
                        changed = true;
                    }
                    break;
                }
                case RowKind::CamberF: {
                    const char* lbl = st.link_axles ? (Pt() ? "Cambagem (4 Rodas)" : "Camber (All Wheels)")
                                                    : (Pt() ? "Cambagem Dianteira" : "Front Camber");
                    draw_slider_row(lbl, st.camber_front, -15.0f, 5.0f, "%.1f deg");
                    if (changed && st.link_axles) st.camber_rear = st.camber_front;
                    break;
                }
                case RowKind::CamberR:
                    draw_slider_row(Pt() ? "Cambagem Traseira" : "Rear Camber", st.camber_rear, -15.0f, 5.0f,
                                    "%.1f deg");
                    break;
                case RowKind::SpaceF: {
                    const char* lbl = st.link_axles ? (Pt() ? "Espacamento (4 Rodas)" : "Wheel Spacing (All)")
                                                    : (Pt() ? "Espacamento Dianteiro" : "Front Spacing");
                    draw_slider_row(lbl, st.spacing_front, -8.0f, 15.0f, "%+.1f cm");
                    if (changed && st.link_axles) st.spacing_rear = st.spacing_front;
                    break;
                }
                case RowKind::SpaceR:
                    draw_slider_row(Pt() ? "Espacamento Traseiro" : "Rear Spacing", st.spacing_rear, -8.0f, 15.0f,
                                    "%+.1f cm");
                    break;
                case RowKind::Reset: {
                    const char* lbl = Pt() ? "Restaurar Padrao (0.0)" : "Reset to Stock (0.0)";
                    const ImVec2 lts = ImGui::CalcTextSize(lbl);
                    dl->AddText(ImVec2(tx, cy - lts.y * 0.5f), sel ? kGold : kWhite, lbl);
                    if (clicked) {
                        st = stance::Tuning{};
                        changed = true;
                    }
                    break;
                }
            }

            y += row_h + 6.0f * u;
        }

        if (changed) stance::SetCurrent(st);

        // Footer bar with native Xbox A/B prompt badges
        const float fy = p1.y - ftr_h;
        dl->AddLine(ImVec2(p0.x + pad, fy), ImVec2(p1.x - pad, fy), IM_COL32(255, 255, 255, 36), 1.0f);
        const float fcy = fy + ftr_h * 0.5f;
        const float br = 8.0f * u;
        float fx = p0.x + pad;
        const char* adj = Pt() ? "< > AJUSTAR" : "< > ADJUST";
        const ImVec2 ats = ImGui::CalcTextSize(adj);
        dl->AddText(ImVec2(fx, fcy - ats.y * 0.5f), kDim, adj);
        fx += ats.x + 18.0f * u;
        DrawButtonBadge(dl, ImVec2(fx + br, fcy), br, kGreenA, "A");
        const char* ok_s = Pt() ? "ALTERNAR" : "TOGGLE";
        const ImVec2 ots = ImGui::CalcTextSize(ok_s);
        dl->AddText(ImVec2(fx + br * 2.0f + 6.0f * u, fcy - ots.y * 0.5f), kWhite, ok_s);
        fx += br * 2.0f + 6.0f * u + ots.x + 18.0f * u;
        DrawButtonBadge(dl, ImVec2(fx + br, fcy), br, kRedB, "B");
        const char* bk_s = Pt() ? "VOLTAR" : "BACK";
        const ImVec2 bts = ImGui::CalcTextSize(bk_s);
        dl->AddText(ImVec2(fx + br * 2.0f + 6.0f * u, fcy - bts.y * 0.5f), kWhite, bk_s);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

}  // namespace stance_panel
