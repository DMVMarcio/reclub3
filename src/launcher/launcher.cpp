#include "launcher/launcher.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <string>
#include <utility>

#include "app/app.h"
#include "common/language.h"
#include "common/launcher_setting.h"
#include "core/input.h"
#include "core/log.h"
#include "input/keyboard.h"
#include "input/rebind.h"
#include "launcher/controls_page.h"
#include "launcher/dlss_panel.h"
#include "launcher/download.h"
#include "launcher/game_check.h"
#include "launcher/hardware.h"
#include "launcher/home_page.h"
#include "launcher/option_page.h"
#include "launcher/profiles.h"
#include "launcher/scene.h"
#include "launcher/script.h"
#include "launcher/ui.h"
#include "launcher/window.h"
#include "launcher/words.h"
#include "menu/menu_text.h"

using namespace launcher::ui;

namespace launcher {

namespace {

enum Tab { kHome, kGraphics, kDisplay, kControls, kSystem, kTabs };
constexpr words::Word kTabNames[] = {words::TabHome, words::TabGraphics, words::TabDisplay, words::TabControls,
                                     words::TabSystem};
constexpr float kSide = 40, kTop = 88, kBar = 92, kTitle = 68;

struct State {
    int tab = kHome, last = kHome;
    float turned = 1;    // how far the page has come in, 0 to 1
    bool fresh = false;  // no settings yet: the profile for this card is taken as it is known
    bool focus = false;  // turned with the keys, which go on from the page's first item
    float leaving = -1;  // seconds since the player started the game
    bool play = false;
};
State g;

void Go(int tab) {
    if (tab == g.tab) return;
    controls_page::Back();
    g.last = g.tab;
    g.tab = tab;
    g.turned = 0;
}

bool CanPlay() { return game_check::Known() && game_check::Get() != app::GameThere::No; }

void Play() {
    if (g.leaving < 0 && CanPlay()) g.leaving = 0;
}

void WindowButtons(ImDrawList* list, float width) {
    constexpr float kSize = 36;
    ImVec2 size = S(kSize, kSize);
    ImVec2 close{width - S(kSize + 14), S(16)}, shrink{close.x - S(kSize + 4), close.y};
    Area a = Touch("##minimize", shrink, size);
    float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f), y = shrink.y + size.y / 2, x = shrink.x + size.x / 2, r = S(6);
    list->AddRectFilled(a.from, a.to, Paint({1, 1, 1, 0.10f * lit}), S(8));
    list->AddLine({x - r, y}, {x + r, y}, Paint(Mix(kDim, kText, lit)), S(1.6f));
    Focus(list, a, S(8));
    if (a.clicked) window::Minimize();
    a = Touch("##close", close, size);
    lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f);
    x = close.x + size.x / 2;
    list->AddRectFilled(a.from, a.to, Paint(kRed, lit), S(8));
    list->AddLine({x - r, y - r}, {x + r, y + r}, Paint(Mix(kDim, kText, lit)), S(1.6f));
    list->AddLine({x - r, y + r}, {x + r, y - r}, Paint(Mix(kDim, kText, lit)), S(1.6f));
    Focus(list, a, S(8));
    if (a.clicked) window::Leave();
}

void TitleBar(ImDrawList* list, float width) {
    list->AddRectFilledMultiColor({0, 0}, {width, S(kTitle + 26)}, Paint({0, 0, 0, 0.62f}), Paint({0, 0, 0, 0.62f}),
                                  Paint({0, 0, 0, 0}), Paint({0, 0, 0, 0}));
    float y = S(34);
    list->AddQuadFilled({S(46), y - S(13)}, {S(94), y - S(13)}, {S(88), y + S(13)}, {S(40), y + S(13)}, Paint(kAmber));
    WriteMiddle(list, kTab, {S(67), y}, Paint({0.08f, 0.05f, 0, 1}), "MC3");
    float x = S(122), left = 0, right = 0;
    for (int i = 0; i < kTabs; i++) {
        std::string name = words::Get(kTabNames[i]);
        float wide = Measure(kTab, name).x + S(28);
        ImGui::PushID(i);
        Area a = Touch("##tab", {x, S(14)}, {wide, S(40)});
        ImGui::PopID();
        float lit = Ease(a.id, i == g.tab ? 1.0f : a.Lit() ? 0.6f : 0.0f);
        WriteLine(list, kTab, {x + S(14), y}, Paint(Mix(kDim, kText, lit)), name);
        Focus(list, a, S(8));
        if (i == g.tab) left = x + S(14), right = x + wide - S(14);
        if (a.clicked) Go(i);
        x += wide;
    }
    // slides over to the open tab, its front end first. Kept in the layout's units, whatever the window's scale
    bool forward = g.tab >= g.last;
    float l = S(Ease("##line-left", left / S(1), forward ? 11.0f : 18.0f));
    float r = S(Ease("##line-right", right / S(1), forward ? 18.0f : 11.0f));
    list->AddRectFilled({l, S(52)}, {r, S(55)}, Paint(kAmber), S(2));
    WindowButtons(list, width);
}

void PlayButton(ImDrawList* list, ImVec2 from, ImVec2 size) {
    bool can = CanPlay();
    ImGui::BeginDisabled(!can);
    Area a = Touch("##play", from, size);
    ImGui::SetItemDefaultFocus();
    ImGui::EndDisabled();
    float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f, 12), on = Ease(a.id + 1, can ? 1.0f : 0.0f), lean = S(14);
    float push = a.held ? S(2) : 0, grow = S(3) * lit;
    ImVec2 to{a.to.x + grow, a.to.y + push};
    from = {from.x - grow, from.y + push};
    ImVec2 corners[] = {{from.x + lean, from.y}, {to.x, from.y}, {to.x - lean, to.y}, {from.x, to.y}};
    ImVec4 color = Mix({0.35f, 0.35f, 0.37f, 0.7f}, Mix(kAmber, {1, 0.80f, 0.30f, 1}, lit), on);
    for (int i = 4; i > 0; i--) {  // its light on what is around it
        float s = S(4) * float(i);
        list->AddQuadFilled({corners[0].x - s, corners[0].y - s}, {corners[1].x + s, corners[1].y - s},
                            {corners[2].x + s, corners[2].y + s}, {corners[3].x - s, corners[3].y + s},
                            Paint(kAmber, 0.05f * on * (0.5f + lit)));
    }
    list->AddQuadFilled(corners[0], corners[1], corners[2], corners[3], Paint(color));
    if (can) {  // a glint across it now and then
        float run = float(std::fmod(ImGui::GetTime() * 0.35, 1.0)) * 2.2f * size.x - size.x * 0.4f, wide = S(26);
        float l = std::clamp(run, 0.0f, size.x - lean), r = std::clamp(run + wide, 0.0f, size.x - lean);
        if (r > l)
            list->AddQuadFilled({from.x + lean + l, from.y}, {from.x + lean + r, from.y}, {from.x + r, to.y},
                                {from.x + l, to.y}, Paint({1, 1, 1, 0.28f}));
    }
    ImVec4 ink = Mix(kDim, {0.08f, 0.05f, 0, 1}, on);
    std::string name = words::Get(words::Play);
    ImVec2 middle{(from.x + to.x) / 2, (from.y + to.y) / 2};
    float wide = Measure(kHeading, name).x + S(30), x = middle.x - wide / 2, t = S(9);
    list->AddTriangleFilled({x, middle.y - t}, {x + S(16), middle.y}, {x, middle.y + t}, Paint(ink));
    WriteLine(list, kHeading, {x + S(28), middle.y}, Paint(ink), name);
    if (a.focused) list->AddPolyline(corners, 4, Paint(kText), ImDrawFlags_Closed, S(2));
    if (a.clicked) Play();
}

void BottomBar(ImDrawList* list, float width, float height) {
    float top = height - S(kBar), y = top + S(46);
    list->AddRectFilled({0, top}, {width, height}, Paint({0.02f, 0.021f, 0.027f, 0.86f}));
    list->AddLine({0, top}, {width, top}, Paint(kLine));
    constexpr words::Word kNames[] = {words::Original, words::Light, words::Balanced,
                                      words::Complete, words::Ultra, words::Custom};
    float x = S(kSide);
    Write(list, kSmall, {x, y - S(23)}, Paint(kFaint), words::Get(words::Profile));
    Write(list, kTab, {x, y - S(5)}, Paint(kAmber), words::Get(kNames[profiles::Now()]));
    x += S(170);
    if (game_check::Known()) {
        bool there = CanPlay(), sure = game_check::Get() == app::GameThere::Yes;
        ImVec4 color = sure ? kGreen : there ? kAmber : kRed;
        list->AddCircleFilled({x + S(5), y - (there ? 0 : S(11))}, S(4.5f), Paint(color), 16);
        words::Word word = sure ? words::GameFound : there ? words::GameOther : words::GameMissing;
        WriteLine(list, kStrong, {x + S(20), y - (there ? 0 : S(11))}, Paint(kText), words::Get(word), S(360));
        if (!there) {
            WriteLine(list, kSmall, {x + S(20), y + S(12)}, Paint(kDim), words::Get(words::GameMissingText), S(340));
            if (Button("##open", {x + S(378), y - S(19)}, S(190, 38), words::Get(words::OpenFolder), Look::Plain))
                game_check::OpenFolder();
        }
    }
    if (CanPlay()) dlss_panel::Line(list, {x + S(310), y - S(18)}, S(330));
    PlayButton(list, {width - S(kSide + 210), top + S(17)}, S(210, 58));
}

void OpenPage(ImVec2 from, ImVec2 size) {
    switch (g.tab) {
        case kHome:
            return home_page::Draw(from, size);
        case kGraphics:
            return option_page::Draw(option_page::Group::Graphics, from, size);
        case kDisplay:
            return option_page::Draw(option_page::Group::Display, from, size);
        case kControls:
            return controls_page::Draw(from, size);
        default:
            return option_page::Draw(option_page::Group::System, from, size);
    }
}

void Keys() {
    if (rebind::Active() || dlss_panel::Open()) return;
    int turn = int(ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || ImGui::IsKeyPressed(ImGuiKey_PageDown, false)) -
               int(ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || ImGui::IsKeyPressed(ImGuiKey_PageUp, false));
    if (turn) {
        Go((g.tab + turn + kTabs) % kTabs);
        ImGui::NavMoveRequestCancel();  // Page Down also moves ImGui's focus
        g.focus = true;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false)) Play();
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))
        if (!controls_page::Back()) Go(kHome);
}

void DrawFrame() {
    if (!window::Begin()) return;
    const ImGuiIO& io = ImGui::GetIO();
    ImVec2 whole = io.DisplaySize;
    menu_text::Use(language::g_setting);
    hardware::Offer();
    if (g.fresh && hardware::Known()) {
        g.fresh = false;
        profiles::Choose(profiles::Recommended());
        g_custom_flags = 0;  // nothing was set by hand yet
        app::Save();
    }
    if (window::StartAsked()) Play();
    if (g.leaving >= 0) g.leaving += io.DeltaTime;
    constexpr float kLeave = 0.8f;  // seconds
    float rush = std::clamp(g.leaving / kLeave, 0.0f, 1.0f);
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(whole);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##launcher", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
    scene::Draw(whole.x, whole.y, Ease("##behind", g.tab == kHome ? 0.0f : 1.0f, 6), rush * rush);
    Keys();
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImGui::BeginDisabled(rebind::Active() || dlss_panel::Open() || g.leaving >= 0);
    // drawn on their own colours, not on ImGui's paler ones for what is disabled
    ImGui::GetStyle().DisabledAlpha = 1;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1 - rush);
    TitleBar(list, whole.x);
    BottomBar(list, whole.x, whole.y);
    g.turned = std::min(g.turned + io.DeltaTime * 4.5f, 1.0f);
    float left = (1 - g.turned) * (1 - g.turned) * (1 - g.turned);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, (1 - rush) * (1 - left));
    ImVec2 from{S(kSide) + S(46) * left * (g.tab >= g.last ? 1.0f : -1.0f), S(kTop)};
    if (std::exchange(g.focus, false)) FocusNext();
    OpenPage(from, {whole.x - S(kSide * 2), whole.y - S(kTop + kBar + 16)});
    ImGui::PopStyleVar(2);
    ImGui::EndDisabled();
    if (ImGui::IsMouseClicked(0) && io.MousePos.y < S(kTitle) && !ImGui::IsAnyItemHovered() && !dlss_panel::Open())
        window::DragAfterFrame();
    if (rush > 0.55f) list->AddRectFilled({0, 0}, whole, Paint({0, 0, 0, (rush - 0.55f) / 0.45f}));
    ImGui::End();
    dlss_panel::Dialog();
    ImGui::PopStyleVar();
    window::End();
    if (rush >= 1) {
        g.play = true;
        window::Leave();
    }
}

bool Wanted() {
    if (script::LeftOut()) return false;
    if (script::Running()) return true;
    if (std::getenv("MC3_INPUT") || app::Instance() || std::wcsstr(GetCommandLineW(), L"--play")) return false;
    return g_show || GetAsyncKeyState(VK_SHIFT) & 0x8000;
}

}  // namespace

bool Run() {
    if (!Wanted()) return true;
    std::error_code ec;
    g.fresh = !std::filesystem::exists(app::ExeDir() / app::kGame.settings, ec);
    if (g.fresh) language::g_setting = words::WindowsLanguage();
    input::Init();
    hardware::Start();
    game_check::Look();
    scene::Start();
    menu_text::Use(language::g_setting);
    bool shown = window::Open(DrawFrame, LoadFonts);
    if (shown) {
        ImGui::GetCurrentContext()->ConfigNavWindowingKeyNext = ImGuiKey_None;
        ImGui::GetCurrentContext()->ConfigNavWindowingKeyPrev = ImGuiKey_None;
        keyboard::Follow(window::Handle());
        HWND window = static_cast<HWND>(window::Handle());
        for (bool front = true; window::Pump();) {
            // the player may have been putting the game where it goes
            bool now = GetForegroundWindow() == window;
            if (now && !front && !CanPlay()) game_check::Look();
            front = now;
            DrawFrame();
        }
        if (!g.play && !window::Lost()) download::Cancel();
    }
    bool start = !shown || g.play || window::Lost();
    keyboard::Follow(nullptr);
    menu_text::Use(0);
    hardware::TakeBack();
    scene::Stop();
    window::Close();
    LOGR("launcher: %s", start ? "game started" : "closed");
    return start;
}

}  // namespace launcher
