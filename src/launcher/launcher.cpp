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
#include "launcher/addons/page.h"
#include "launcher/controls_page.h"
#include "launcher/dlss_panel.h"
#include "launcher/download.h"
#include "launcher/game_check.h"
#include "launcher/hardware.h"
#include "launcher/home_page.h"
#include "launcher/hud_preview.h"
#include "launcher/option_page.h"
#include "launcher/addons/cover.h"
#include "launcher/addons/folder_question.h"
#include "launcher/addons/music_install.h"
#include "launcher/addons/music_section.h"
#include "launcher/addons/mod_install.h"
#include "launcher/addons/pack_install.h"
#include "launcher/addons/save_packs.h"
#include "launcher/addons/packs_section.h"
#include "launcher/pad_setup_dialog.h"
#include "launcher/profile_editor.h"
#include "launcher/profiles.h"
#include "launcher/scene.h"
#include "launcher/script.h"
#include "menu/ui.h"
#include "launcher/updater.h"
#include "launcher/window.h"
#include "launcher/words.h"
#include "menu/menu_text.h"

using namespace ui;

namespace launcher {

namespace {

enum Tab { kHome, kGraphics, kDisplay, kControls, kAddons, kSystem, kTabs };
constexpr words::Word kTabNames[] = {words::TabHome,     words::TabGraphics, words::TabDisplay,
                                     words::TabControls, words::TabAddons,   words::TabSystem};
constexpr float kWidest = 1330;  // units a page takes on a wide screen, in its middle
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
    if (g.leaving >= 0 || !CanPlay()) return;
    app::CodeBuildStatus build = app::GameCodeBuildStatus();
    if (build.running) return;
    if (build.needed) {
        app::StartGameCodeBuild();
        return;
    }
    g.leaving = 0;
}

// something is over the pages
bool Covered() {
    return dlss_panel::Open() || profile_editor::Open() || pad_setup_dialog::Open() || folder_question::Open() ||
           update_panel::Open();
}

float Aside(float width) { return std::max((width - S(kWidest)) / 2, 0.0f); }

void WindowButtons(ImDrawList* list, float width) {
    constexpr float kSize = 36;
    ImVec2 size = S(kSize, kSize);
    ImVec2 close{width - S(kSize + 14), S(16)}, fill{close.x - S(kSize + 4), close.y},
        shrink{fill.x - S(kSize + 4), close.y};
    Area a = Touch("##minimize", shrink, size);
    float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f), y = shrink.y + size.y / 2, x = shrink.x + size.x / 2, r = S(6);
    list->AddRectFilled(a.from, a.to, Paint({1, 1, 1, 0.10f * lit}), S(8));
    list->AddLine({x - r, y}, {x + r, y}, Paint(Mix(kDim, kText, lit)), S(1.6f));
    Focus(list, a, S(8));
    if (a.clicked) window::Minimize();
    a = Touch("##fill", fill, size);
    lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f);
    x = fill.x + size.x / 2;
    list->AddRectFilled(a.from, a.to, Paint({1, 1, 1, 0.10f * lit}), S(8));
    // corners that point out, or back in
    float arm = S(4.5f), corner = window::Full() ? S(2.5f) : r, way = window::Full() ? 1.0f : -1.0f;
    for (float sx : {-1.0f, 1.0f})
        for (float sy : {-1.0f, 1.0f}) {
            ImVec2 at{x + sx * corner, y + sy * corner};
            ImVec2 points[] = {{at.x + sx * arm * way, at.y}, at, {at.x, at.y + sy * arm * way}};
            list->AddPolyline(points, 3, Paint(Mix(kDim, kText, lit)), 0, S(1.6f));
        }
    Focus(list, a, S(8));
    if (a.clicked) window::Fill(!window::Full());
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
    list->AddRectFilledMultiColor({0, 0}, {width, S(kTitle + 26)}, Paint({0, 0, 0, 0.72f}), Paint({0, 0, 0, 0.72f}),
                                  Paint({0, 0, 0, 0}), Paint({0, 0, 0, 0}));
    float y = S(34), begin = Aside(width);
    if (cover::Picture logo = cover::Logo(); logo.id) {
        const float sz = S(40);
        list->AddImage(logo.id, {begin + S(42), y - sz / 2}, {begin + S(42) + sz, y + sz / 2});
    } else {
        list->AddRectFilled({begin + S(40), y - S(13)}, {begin + S(48), y + S(13)}, Paint({0.50f, 0.51f, 0.50f, 1}));
        list->AddRectFilled({begin + S(50), y - S(13)}, {begin + S(96), y + S(13)}, Paint({0.50f, 0.03f, 0.035f, 1}));
        Mosaic(list, {begin + S(50), y - S(13)}, {S(46), S(26)}, kRed, 0.7f);
        WriteMiddle(list, kTab, {begin + S(73), y}, Paint(kText), "R3");
    }
    float x = begin + S(104), left = 0, right = 0;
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
    list->AddRectFilled({l, S(52)}, {r, S(55)}, Paint(kRed), S(2));
    WindowButtons(list, width);
}

void PlayButton(ImDrawList* list, ImVec2 from, ImVec2 size, const app::CodeBuildStatus& build) {
    bool can = CanPlay();
    bool pt = language::g_setting == 9;
    ImGui::BeginDisabled(!can);
    Area a = Touch("##play", from, size);
    ImGui::SetItemDefaultFocus();
    ImGui::EndDisabled();
    float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f, 12), on = Ease(a.id + 1, can ? 1.0f : 0.0f), lean = S(14);
    float push = a.held ? S(2) : 0, grow = S(3) * lit;
    ImVec2 to{a.to.x + grow, a.to.y + push};
    from = {from.x - grow, from.y + push};
    ImVec2 corners[] = {{from.x + lean, from.y}, {to.x, from.y}, {to.x - lean, to.y}, {from.x, to.y}};
    ImVec4 base_lo = build.running  ? ImVec4{0.22f, 0.22f, 0.26f, 1}
                     : build.needed ? ImVec4{0.72f, 0.42f, 0.04f, 1}
                                    : ImVec4{0.62f, 0.04f, 0.04f, 1};
    ImVec4 base_hi = build.running  ? ImVec4{0.34f, 0.22f, 0.24f, 1}
                     : build.needed ? ImVec4{0.88f, 0.56f, 0.08f, 1}
                                    : ImVec4{0.80f, 0.09f, 0.07f, 1};
    ImVec4 accent = build.needed && !build.running ? kAmber : kRed;
    ImVec4 color = Mix({0.30f, 0.30f, 0.32f, 0.7f}, Mix(base_lo, base_hi, lit), on);
    for (int i = 4; i > 0; i--) {  // its light on what is around it
        float s = S(4) * float(i);
        list->AddQuadFilled({corners[0].x - s, corners[0].y - s}, {corners[1].x + s, corners[1].y - s},
                            {corners[2].x + s, corners[2].y + s}, {corners[3].x - s, corners[3].y + s},
                            Paint(accent, 0.06f * on * (0.5f + lit)));
    }
    list->AddQuadFilled(corners[0], corners[1], corners[2], corners[3], Paint(color));
    if (on > 0.02f && !build.running)
        Mosaic(list, {from.x + size.x * 0.40f, from.y}, {size.x * 0.60f - lean * 1.1f, to.y - from.y}, accent,
               0.8f * on);
    if (can && !build.running) {  // a glint across it now and then
        float run = float(std::fmod(ImGui::GetTime() * 0.35, 1.0)) * 2.2f * size.x - size.x * 0.4f, wide = S(26);
        float l = std::clamp(run, 0.0f, size.x - lean), r = std::clamp(run + wide, 0.0f, size.x - lean);
        if (r > l)
            list->AddQuadFilled({from.x + lean + l, from.y}, {from.x + lean + r, from.y}, {from.x + r, to.y},
                                {from.x + l, to.y}, Paint({1, 1, 1, 0.16f}));
    }
    ImVec4 ink = Mix(kDim, kText, on);
    std::string name = build.running  ? (pt ? "CANCELAR" : "CANCEL")
                       : build.needed ? (pt ? "COMPILAR" : "COMPILE")
                                      : words::Get(words::Play);
    ImVec2 middle{(from.x + to.x) / 2, (from.y + to.y) / 2};
    if (!build.running && !build.needed) {
        float wide = Measure(kHeading, name).x + S(30), x = middle.x - wide / 2, t = S(9);
        list->AddTriangleFilled({x, middle.y - t}, {x + S(16), middle.y}, {x, middle.y + t}, Paint(ink));
        WriteLine(list, kHeading, {x + S(28), middle.y}, Paint(ink), name);
    } else {
        WriteMiddle(list, kHeading, middle, Paint(ink), name);
    }
    if (a.focused) list->AddPolyline(corners, 4, Paint(kAmber), ImDrawFlags_Closed, S(2.5f));
    if (a.clicked) {
        if (build.running)
            app::CancelGameCodeBuild();
        else
            Play();
    }
}

void BuildProgressBar(ImDrawList* list, float x, float y, float width, const app::CodeBuildStatus& build) {
    bool pt = language::g_setting == 9;
    std::string status;
    if (build.stage == 0) {
        status = pt ? "Preparando codigo (apenas na 1a vez)..." : "Translating game code (first run only)...";
    } else if (build.stage == 1) {
        int pct = int(build.fraction * 100.0f + 0.5f);
        status = (pt ? "Compilando " : "Compiling ") + std::to_string(build.files_done) + "/" +
                 std::to_string(build.files_total) + "  \xC2\xB7  " + std::to_string(pct) + "%";
    } else {
        status = pt ? "Finalizando executavel..." : "Linking game code...";
    }
    std::string right;
    if (build.stage == 1) {
        if (build.eta_seconds < 0) {
            right = pt ? "Calculando tempo..." : "Estimating time...";
        } else if (build.eta_seconds < 60) {
            right = pt ? "< 1 min" : "< 1 min left";
        } else {
            int mins = (build.eta_seconds + 30) / 60;
            right = "~" + std::to_string(mins) + (pt ? " min" : " min left");
        }
    }
    WriteLine(list, kStrong, {x, y - S(14)}, Paint(kText), status, width - S(120));
    if (!right.empty()) {
        float rw = Measure(kSmall, right).x;
        WriteLine(list, kSmall, {x + width - rw, y - S(14)}, Paint(kDim), right);
    }
    float bar_y = y + S(6), bar_h = S(12), round = S(6);
    list->AddRectFilled({x, bar_y}, {x + width, bar_y + bar_h}, Paint({1, 1, 1, 0.10f}), round);
    float fill_w = std::max(S(12), width * std::clamp(build.fraction, 0.03f, 1.0f));
    list->AddRectFilledMultiColor({x, bar_y}, {x + fill_w, bar_y + bar_h}, Paint(kRed), Paint(kAmber), Paint(kAmber),
                                  Paint(kRed));
    list->AddRect({x, bar_y}, {x + width, bar_y + bar_h}, Paint(kLine), round);
}

void BottomBar(ImDrawList* list, float width, float height) {
    float top = height - S(kBar), y = top + S(46);
    list->AddRectFilled({0, top}, {width, height}, Paint({0.02f, 0.021f, 0.027f, 0.86f}));
    list->AddLine({0, top}, {width, top}, Paint(kLine));
    constexpr words::Word kNames[] = {words::Original, words::Light, words::Balanced, words::Complete, words::Ultra};
    int now = profiles::Now();
    std::string profile = now == profiles::kNone ? words::Get(words::Custom)
                          : now >= profiles::kReady
                              ? profile_editor::NameOf(own_profiles::All()[size_t(now - profiles::kReady)])
                              : words::Get(kNames[now]);
    float x = Aside(width) + S(kSide);
    Write(list, kSmall, {x, y - S(23)}, Paint(kFaint), words::Get(words::Profile));
    WriteLine(list, kTab, {x, y + S(8)}, Paint(kAmber), profile, S(156));
    x += S(170);
    app::CodeBuildStatus build = CanPlay() ? app::GameCodeBuildStatus() : app::CodeBuildStatus{};
    bool pt = language::g_setting == 9;
    float btn_x = width - Aside(width) - S(kSide + 210);
    if (game_check::Known()) {
        bool there = CanPlay(), sure = game_check::Get() == app::GameThere::Yes;
        if (there && build.running) {
            float bar_w = std::max(S(240), btn_x - x - S(28));
            BuildProgressBar(list, x, y, bar_w, build);
        } else if (there && build.needed) {
            list->AddCircleFilled({x + S(5), y - S(11)}, S(4.5f), Paint(kAmber), 16);
            WriteLine(list, kStrong, {x + S(20), y - S(11)}, Paint(kText),
                      pt ? "Compilacao necessaria" : "Compilation required", S(360));
            std::string sub = !build.error.empty()
                                  ? build.error
                                  : (pt ? "Apenas na primeira vez neste PC." : "Only needed once on this PC.");
            WriteLine(list, kSmall, {x + S(20), y + S(12)}, Paint(!build.error.empty() ? kRed : kDim), sub,
                      std::max(S(340), btn_x - x - S(36)));
        } else {
            ImVec4 color = sure ? kGreen : there ? kAmber : kRed;
            list->AddCircleFilled({x + S(5), y - (there ? 0 : S(11))}, S(4.5f), Paint(color), 16);
            words::Word word = sure ? words::GameFound : there ? words::GameOther : words::GameMissing;
            WriteLine(list, kStrong, {x + S(20), y - (there ? 0 : S(11))}, Paint(kText), words::Get(word), S(360));
            if (!there) {
                WriteLine(list, kSmall, {x + S(20), y + S(12)}, Paint(kDim), words::Get(words::GameMissingText),
                          S(340));
                if (Button("##open", {x + S(378), y - S(19)}, S(190, 38), words::Get(words::OpenFolder), Look::Plain))
                    game_check::OpenFolder();
            }
        }
    }
    if (CanPlay() && !build.running && !build.needed) dlss_panel::Line(list, {x + S(310), y - S(18)}, S(330));
    if (!build.running && update_panel::Available()) update_panel::Button(btn_x - S(194), top + S(27));
    PlayButton(list, {btn_x, top + S(17)}, S(210, 58), build);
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
        case kAddons:
            return addons_page::Draw(from, size);
        default:
            return option_page::Draw(option_page::Group::System, from, size);
    }
}

void Keys() {
    if (rebind::Active() || Covered()) return;
    int turn = int(ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || ImGui::IsKeyPressed(ImGuiKey_PageDown, false)) -
               int(ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || ImGui::IsKeyPressed(ImGuiKey_PageUp, false));
    // Page Up and Down also move ImGui's focus, and again while held
    if (ImGui::IsKeyDown(ImGuiKey_PageDown) || ImGui::IsKeyDown(ImGuiKey_PageUp)) ImGui::NavMoveRequestCancel();
    if (turn) {
        Go((g.tab + turn + kTabs) % kTabs);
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
        app::Save();
    }
    if (window::StartAsked()) Play();
    if (addons_page::Take()) Go(kAddons);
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
    ImGui::BeginDisabled(rebind::Active() || Covered() || g.leaving >= 0);
    // drawn on their own colours, not on ImGui's paler ones for what is disabled
    ImGui::GetStyle().DisabledAlpha = 1;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1 - rush);
    TitleBar(list, whole.x);
    BottomBar(list, whole.x, whole.y);
    g.turned = std::min(g.turned + io.DeltaTime * 4.5f, 1.0f);
    float left = (1 - g.turned) * (1 - g.turned) * (1 - g.turned);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, (1 - rush) * (1 - left));
    ImVec2 from{Aside(whole.x) + S(kSide) + S(46) * left * (g.tab >= g.last ? 1.0f : -1.0f), S(kTop)};
    if (std::exchange(g.focus, false)) FocusNext();
    OpenPage(from, {whole.x - Aside(whole.x) * 2 - S(kSide * 2), whole.y - S(kTop + kBar + 16)});
    ImGui::PopStyleVar(2);
    ImGui::EndDisabled();
    if (io.MousePos.y < S(kTitle) && !ImGui::IsAnyItemHovered() && !Covered()) {
        if (ImGui::IsMouseDoubleClicked(0))
            window::Fill(!window::Full());
        else if (ImGui::IsMouseClicked(0))
            window::DragAfterFrame();
    }
    if (rush > 0.55f) list->AddRectFilled({0, 0}, whole, Paint({0, 0, 0, (rush - 0.55f) / 0.45f}));
    ImGui::End();
    dlss_panel::Dialog();
    profile_editor::Dialog();
    pad_setup_dialog::Dialog();
    folder_question::Dialog();
    update_panel::Dialog();
    if (profile_editor::ToGraphics()) Go(kGraphics);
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
    if (g.fresh || !language::g_setting) language::g_setting = words::WindowsLanguage();
    input::Init();
    hardware::Start();
    update_panel::Start();
    game_check::Look();
    mod_install::CleanUp();
    save_packs::CleanUp();
    pack_install::CleanUp();
    music_install::CleanUp();
    scene::Start();
    menu_text::Use(language::g_setting);
    bool shown = window::Open(DrawFrame, [] {
        SetScale(window::Scale());
        ImGui::GetIO().Fonts->Clear();
        LoadFonts();
    });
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
        if (!g.play && !window::Lost()) {
            app::CancelGameCodeBuild();
            download::Cancel();
            update_panel::Cancel();
            mod_install::Cancel();
            pack_install::Cancel();
            music_install::Cancel();
        }
    }
    bool start = !shown || g.play || window::Lost();
    keyboard::Follow(nullptr);
    menu_text::Use(0);
    hardware::TakeBack();
    hud_preview::Stop();
    packs_section::Stop();
    music_section::Stop();
    scene::Stop();
    window::Close();
    LOGR("launcher: %s", start ? "game started" : "closed");
    return start;
}

}  // namespace launcher
