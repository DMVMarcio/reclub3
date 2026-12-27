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
#include <cstdio>

#include "common/language.h"
#include "common/stance.h"
#include "game/menus.h"

namespace stance_panel {
namespace {

bool g_open = false;

bool Pt() { return language::g_setting == 9; }

}  // namespace

bool Open() { return g_open && menus::InGarage(); }

bool Message(uint32_t msg, uintptr_t wp) {
    if (msg == WM_KEYDOWN && wp == VK_F7 && menus::InGarage()) {
        g_open = !g_open;
        return true;
    }
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE && g_open && menus::InGarage()) {
        g_open = false;
        return true;
    }
    return false;
}

void Draw() {
    if (!menus::InGarage()) {
        g_open = false;
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const float margin = 18.0f;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.06f, 0.06f, 0.08f, 0.90f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.95f, 0.62f, 0.12f, 0.55f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.14f, 0.14f, 0.17f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.20f, 0.20f, 0.24f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.24f, 0.20f, 0.14f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4(0.95f, 0.62f, 0.12f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(1.0f, 0.74f, 0.25f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(0.95f, 0.62f, 0.12f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.18f, 0.22f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.62f, 0.12f, 0.85f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.85f, 0.52f, 0.08f, 1.0f));

    if (!g_open) {
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - margin, margin), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 8.0f));
        if (ImGui::Begin("##stance_pill", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav)) {
            if (ImGui::Button(Pt() ? "F7  Cambagem & Espaçamento" : "F7  Camber & Spacing")) g_open = true;
        }
        ImGui::End();
        ImGui::PopStyleVar();
    } else {
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - margin, margin), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(330.0f, 0.0f), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
        if (ImGui::Begin("##stance_panel", nullptr,
                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse)) {
            ImGui::TextColored(ImVec4(0.95f, 0.62f, 0.12f, 1.0f), "%s",
                               Pt() ? "RODAS: CAMBAGEM & ESPAÇAMENTO" : "WHEELS: CAMBER & SPACING");
            ImGui::SameLine(ImGui::GetContentRegionAvail().x - 10.0f);
            if (ImGui::SmallButton("X")) g_open = false;
            ImGui::Separator();
            ImGui::Spacing();

            stance::Tuning st = stance::Current();
            bool changed = false;

            if (ImGui::Checkbox(Pt() ? "Aplicar igual (Dianteira = Traseira)" : "Link front & rear axles",
                                &st.link_axles)) {
                if (st.link_axles) {
                    st.camber_rear = st.camber_front;
                    st.spacing_rear = st.spacing_front;
                }
                changed = true;
            }
            ImGui::Spacing();

            ImGui::SetNextItemWidth(-1.0f);
            ImGui::TextUnformatted(Pt() ? "Cambagem Dianteira" : "Front Camber");
            if (ImGui::SliderFloat("##cf", &st.camber_front, -15.0f, 5.0f, "%.1f deg")) {
                if (st.link_axles) st.camber_rear = st.camber_front;
                changed = true;
            }

            if (!st.link_axles) {
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::TextUnformatted(Pt() ? "Cambagem Traseira" : "Rear Camber");
                if (ImGui::SliderFloat("##cr", &st.camber_rear, -15.0f, 5.0f, "%.1f deg")) changed = true;
            }

            ImGui::Spacing();
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::TextUnformatted(Pt() ? "Espaçamento Dianteiro" : "Front Spacing");
            if (ImGui::SliderFloat("##sf", &st.spacing_front, -8.0f, 15.0f, "%+.1f cm")) {
                if (st.link_axles) st.spacing_rear = st.spacing_front;
                changed = true;
            }

            if (!st.link_axles) {
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::TextUnformatted(Pt() ? "Espaçamento Traseiro" : "Rear Spacing");
                if (ImGui::SliderFloat("##sr", &st.spacing_rear, -8.0f, 15.0f, "%+.1f cm")) changed = true;
            }

            if (changed) stance::SetCurrent(st);

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            if (ImGui::Button(Pt() ? "Resetar padrão" : "Reset to stock", ImVec2(145.0f, 30.0f)))
                stance::ResetCurrent();
            ImGui::SameLine();
            if (ImGui::Button(Pt() ? "Fechar (F7)" : "Close (F7)", ImVec2(145.0f, 30.0f))) g_open = false;
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }

    ImGui::PopStyleColor(11);
    ImGui::PopStyleVar(3);
}

}  // namespace stance_panel
