#include "menu/panel/game_panel.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <atomic>
#include <iterator>
#include <mutex>
#include <vector>

#include "app/app.h"
#include "common/close_game.h"
#include "common/free_camera.h"
#include "common/net_words.h"
#include "common/ray_tracing.h"
#include "common/sandbox.h"
#include "common/utf8.h"
#include "core/input.h"
#include "menu/menu_text.h"
#include "menu/option_help.h"
#include "menu/option_view.h"
#include "menu/panel/room_notices.h"
#include "menu/panel/room_page.h"
#include "menu/ui.h"

using namespace ui;
using option_list::Page;

namespace game_panel {

namespace {

constexpr float kWide = 1180, kHigh = 700, kSide = 18, kGap = 16, kPagesWide = 196, kHelpWide = 330, kFoot = 40;
constexpr Page kPages[] = {Page::Multiplayer, Page::Video,   Page::Graphics, Page::Light, Page::Colour,
                           Page::Surfaces,    Page::Effects, Page::Weather,  Page::Lens,  Page::Rays,
                           Page::Display,     Page::Sound,   Page::General,  Page::Tools};

std::atomic<bool> g_open = false;
std::atomic<bool> g_taking = false;  // stays until the key that closed it is let go, or the game would hear it too
bool g_pad_held = false;             // the same for the controller

struct State {
    size_t page = 0;
    float shown = 0;     // how far it has come in, 0 to 1
    bool focus = false;  // the keyboard goes to the page's first item
    double leave = 0;    // until when a second press of its button closes the game
} g;

// the window of the game changes its size as the player likes
void FitScale(ImVec2 whole) { SetScale(std::max(std::min(whole.y / 900, whole.x / 1280), 0.5f)); }

bool Shown(Page page) { return page != Page::Rays || ray_tracing::g_available; }

void Turn(int way) {
    const size_t count = std::size(kPages);
    do g.page = (g.page + count + size_t(way + int(count))) % count;
    while (!Shown(kPages[g.page]));
    g.focus = true;
}

void Keys() {
    // Escape leaves the field that is written in first
    if (!ImGui::GetActiveID() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) g_open = false;
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)) g_open = false;
    if (ImGui::GetIO().WantTextInput) return;
    // Page Up and Down also move ImGui's focus, and again while held
    if (ImGui::IsKeyDown(ImGuiKey_PageDown) || ImGui::IsKeyDown(ImGuiKey_PageUp)) ImGui::NavMoveRequestCancel();
    const int way =
        int(ImGui::IsKeyPressed(ImGuiKey_PageDown, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) -
        int(ImGui::IsKeyPressed(ImGuiKey_PageUp, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false));
    if (way) Turn(way);
}

// The names of the pages. The keys turn them from anywhere, so that the arrows stay with the options
void Pages(ImDrawList* list, ImVec2 from) {
    constexpr float kHeight = 38, kBetween = 5;
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    float y = from.y;
    for (size_t i = 0; i < std::size(kPages); i++) {
        if (!Shown(kPages[i])) continue;
        ImGui::PushID(int(i));
        Area a = Touch("##page", {from.x, y}, S(kPagesWide, kHeight));
        ImGui::PopID();
        const bool here = i == g.page;
        const float lit = Ease(a.id, here ? 1.0f : a.Lit() ? 0.5f : 0.0f, 16);
        if (lit > 0.01f) list->AddRectFilled(a.from, a.to, Paint({1, 1, 1, 0.10f * lit}), S(6));
        if (here)
            list->AddRectFilled({a.from.x, a.from.y + S(8)}, {a.from.x + S(3), a.to.y - S(8)}, Paint(kAmber), S(2));
        WriteLine(list, kStrong, {a.from.x + S(16), (a.from.y + a.to.y) / 2}, Paint(Mix(kDim, kText, lit)),
                  option_help::PageName(kPages[i]), S(kPagesWide - 24));
        if (a.clicked) g.page = i;
        y += S(kHeight + kBetween);
    }
    ImGui::PopItemFlag();
}

void CloseButton(ImDrawList* list, ImVec2 middle) {
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    Area a = Touch("##close", {middle.x - S(16), middle.y - S(16)}, S(32, 32));
    ImGui::PopItemFlag();
    const float lit = Ease(a.id, a.Lit() ? 1.0f : 0.0f), r = S(6);
    list->AddRectFilled(a.from, a.to, Paint({0, 0, 0, 0.35f + 0.3f * lit}), S(6));
    const ImU32 ink = Paint(Mix(kDim, kText, lit));
    list->AddLine({middle.x - r, middle.y - r}, {middle.x + r, middle.y + r}, ink, S(1.8f));
    list->AddLine({middle.x - r, middle.y + r}, {middle.x + r, middle.y - r}, ink, S(1.8f));
    if (a.clicked) g_open = false;
}

void Foot(ImDrawList* list, ImVec2 from) {
    auto hint = [&](const char* keys, net_words::Word word) {
        WriteLine(list, kSmall, from, Paint(kAmber), keys);
        from.x += Measure(kSmall, keys).x + S(8);
        const std::string text = net_words::Get(word);
        WriteLine(list, kSmall, from, Paint(kDim), text);
        from.x += Measure(kSmall, text).x + S(28);
    };
    hint("PgUp / PgDn  \xC2\xB7  LB / RB", net_words::KeysPages);
    hint("Esc  \xC2\xB7  B", net_words::KeysClose);
}

// Closes the game when pressed twice; right is its right edge and middle
void LeaveButton(ImVec2 right) {
    const double now = ImGui::GetTime();
    const bool asked = now < g.leave;
    const std::string text = utf8::From(menu_text::Translate(asked ? "PRESS AGAIN TO CLOSE" : "CLOSE GAME"));
    const ImVec2 size{Measure(kStrong, text).x + S(32), S(28)};
    if (!Button("##leave", {right.x - size.x, right.y - size.y / 2}, size, text, asked ? Look::Main : Look::Plain))
        return;
    if (asked) CloseGame();
    g.leave = now + 4;
}

void Window(ImVec2 whole) {
    const float ease = 1 - (1 - g.shown) * (1 - g.shown);
    const ImVec2 size = S(kWide, kHigh), from{(whole.x - size.x) / 2, (whole.y - size.y) / 2 + S(16) * (1 - ease)};
    ImGui::SetNextWindowPos(from);
    ImGui::SetNextWindowSize(size);
    if (g.shown < 0.2f) ImGui::SetNextWindowFocus();
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ease);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##game_panel", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove);
    Keys();
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(from, from + size, Paint({0.030f, 0.030f, 0.036f, 0.95f}), S(8));
    const Page page = kPages[g.page];
    Heading(list, from, size.x, option_help::PageName(page));
    list->AddRect(from, from + size, Paint(kLine), S(8));

    const float top = from.y + S(kHeadingHeight + 14), high = from.y + size.y - S(kFoot) - top;
    const ImVec2 at{from.x + S(kSide + kPagesWide + kGap), top};
    const float rows = size.x - S(kSide * 2 + kPagesWide + kHelpWide + kGap * 2);
    if (std::exchange(g.focus, false)) FocusNext();
    if (page == Page::Multiplayer) {
        if (!room_page::Draw(at, {rows, high})) g_open = false;
    } else {
        option_view::Rows(page, at, {rows, high});
        // these two show in the game itself
        if (page == Page::Tools && (sandbox::g_pending_garage || free_camera::g_photo_cam)) g_open = false;
    }
    option_view::About({at.x + rows + S(kGap), top}, {S(kHelpWide), high});
    Pages(list, {from.x + S(kSide), top});
    CloseButton(list, {from.x + size.x - S(28), from.y + S(kHeadingHeight / 2)});
    Foot(list, {at.x, from.y + size.y - S(kFoot / 2)});
    LeaveButton({from.x + size.x - S(kSide), from.y + size.y - S(kFoot / 2)});
    ImGui::End();
    ImGui::PopStyleVar(2);
}

bool KeyHeld() {
    constexpr int kLeaving[] = {VK_ESCAPE, VK_RETURN, VK_SPACE, VK_LBUTTON};
    return std::ranges::any_of(kLeaving, [](int vk) { return GetAsyncKeyState(vk) & 0x8000; });
}

// The controller speaks with the keyboard's keys. An Xbox controller ImGui hears by itself, unless a script plays
void Feed(const input::Pad& pad) {
    std::lock_guard lock(app::UiLock());
    ImGuiIO& io = ImGui::GetIO();
    if (io.BackendFlags & ImGuiBackendFlags_HasGamepad) return;
    constexpr int kTilt = 16000;
    enum { kA, kB, kBlack = 4, kWhite };
    enum { kUp, kDown, kLeft, kRight };
    auto button = [&](int bit) { return bool(pad.buttons >> bit & 1); };
    io.AddKeyEvent(ImGuiKey_UpArrow, button(kUp) || pad.ly > kTilt);
    io.AddKeyEvent(ImGuiKey_DownArrow, button(kDown) || pad.ly < -kTilt);
    io.AddKeyEvent(ImGuiKey_LeftArrow, button(kLeft) || pad.lx < -kTilt);
    io.AddKeyEvent(ImGuiKey_RightArrow, button(kRight) || pad.lx > kTilt);
    io.AddKeyEvent(ImGuiKey_Space, pad.analog[kA] > 127);
    io.AddKeyEvent(ImGuiKey_Escape, pad.analog[kB] > 127);
    io.AddKeyEvent(ImGuiKey_PageDown, pad.analog[kBlack] > 127);
    io.AddKeyEvent(ImGuiKey_PageUp, pad.analog[kWhite] > 127);
}

bool Pressed(const input::Pad& pad) {
    return pad.buttons || std::ranges::any_of(pad.analog, [](uint8_t value) { return value > 30; });
}

void Toggle() {
    g_open = !g_open;
    if (g_open) g_taking = true;
}

}  // namespace

void LoadFonts() {
    FitScale({float(app::CachedOutput().width), float(app::CachedOutput().height)});
    ui::LoadFonts(kHero);  // all but the launcher's own title
}

void Draw() {
    const ImVec2 whole = ImGui::GetIO().DisplaySize;
    FitScale(whole);
    room_notices::Draw(g_open);
    if (!g_open) {
        g.shown = 0;
        g.focus = true;
        if (g_taking && !KeyHeld()) g_taking = false;
        return;
    }
    g.shown = std::min(g.shown + ImGui::GetIO().DeltaTime * 7, 1.0f);
    Window(whole);
}

bool Taking() { return g_taking; }

void Pad(input::Pad& pad, bool in_menu) {
    static bool both = false, opened = false;
    const bool now = pad.analog[4] > 127 && pad.analog[5] > 127;
    // only in a menu: on the road these are buttons of the game
    if (now && !both && in_menu && !g_open) {
        Toggle();
        opened = true;
    }
    both = now;
    if (g_open) {
        opened = opened && Pressed(pad);  // the buttons that opened it do not turn its page
        Feed(opened ? input::Pad{} : pad);
        g_pad_held = true;
    } else if (g_pad_held) {
        Feed({});
        g_pad_held = Pressed(pad);
    } else {
        room_notices::Pad(pad);
        return;
    }
    pad = input::Pad{.connected = pad.connected};
}

bool Message(uint32_t msg, uintptr_t wp, intptr_t lp) {
    constexpr intptr_t kHeld = 1 << 30;  // the key was down already
    // F10 is Windows' key for a window's menu, and in place of the runtime's own panel
    if (wp == VK_F10 && (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP)) {
        if (msg != WM_SYSKEYUP && !(lp & kHeld)) Toggle();
        return true;
    }
    if (!g_open && room_notices::Message(msg, wp)) return true;
    if (!g_taking) return false;
    // ImGui has heard it already. The port's own keys, F1 to F12, go on working
    const bool key = msg >= WM_KEYFIRST && msg <= WM_KEYLAST, mouse = msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST;
    if (key && msg != WM_CHAR && ((wp >= VK_F1 && wp <= VK_F12) || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP))
        return false;
    return key || mouse || msg == WM_INPUT;
}

}  // namespace game_panel
