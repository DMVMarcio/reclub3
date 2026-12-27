// The port's settings in the game's own Options menu. The game carries a Video Options screen, translated and with a
// layout of its own, that the Xbox version never offers: here Options leads to it as PC Options, and it shows the pages
// of src/menu/options_rows.cpp.
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "common/party.h"
#include "game/controls_menu.h"
#include "game/menus.h"
#include "menu/options_rows.h"

using namespace kernel;
using menus::ThisCall;

namespace {

// in the menus
constexpr uint32_t kVideoScreen = 0x34;
constexpr uint32_t kOptionsScreen = 0x20;
constexpr uint32_t kList = 0xFC;
constexpr uint32_t kVideoScreenId = 0xA;
constexpr uint32_t kMainMenuScreenId = 0x14;
constexpr uint32_t kNetSelectScreenId = 0x1E;
constexpr uint32_t kNetSelectPicked = 0x1E0;         // MenuNetworkSelect::picked_ (1 when returning from screen 32)
constexpr uint32_t kNetSelectSystemLink = 0x1801C0;  // thiscall() on MenuNetworkSelect
constexpr uint32_t kPopScreen = 0x163C40;            // thiscall(target_screen_id) on the screen stack
constexpr uint32_t kButtonB = 0xC0000BB9;            // an event

constexpr uint32_t kAddRow = 0x348BE0;      // thiscall(row, 0, kind, action[4]) on the list: the row
constexpr uint32_t kSetRowText = 0x348D70;  // thiscall(row, column, wide text) on the list
constexpr uint32_t kSelectRow = 0x348AF0;   // thiscall(row, -1) on the list
constexpr uint32_t kSetTitle = 0x154E40;    // cdecl(key)
constexpr uint32_t kClearList = 0xB0;       // vtable offset, thiscall(1) with the texts
constexpr uint32_t kTextColumn = 2;
constexpr uint32_t kButton = 0, kSelector = 2;  // row kinds: picked, or stepped left and right

// the action of a selector row is a method and its object. Ours borrows the steering sensitivity's (0x18DB10), with
// an object no guest pointer can be: this tag and the row.
constexpr uint32_t kStepMethod = 0x18DB10;
constexpr uint32_t kOurRow = 0x4D430000;
constexpr int32_t kPicked = 0;  // our argument for a picked row, where a step has -1 or 1
constexpr uint32_t kFillVideo = 0x18B6D0;

// a screen's layout: position, row height, text zoom, and the camera of each city
constexpr uint32_t kLayout = 0x60, kLayoutEnd = 0x1B8;
constexpr uint32_t kTextOffset = 0x68, kTextZoom = 0x6C;
constexpr float kFrontEndZoom = 0.8f;    // the rows are longer than those of Options
constexpr int32_t kFrontEndOffset = -5;  // centres text of that size on its row; higher, the list cuts the first one

// the front end's list of buttons under the menu: [[menus::kFlash] + kFlashMovie] shows the set of this number
constexpr uint32_t kFlashMovie = 0xFAC;
constexpr uint32_t kSetFlashValue = 0x139520;    // thiscall(name, value) on the movie
constexpr uint32_t kButtonsVariable = 0x457C1C;  // "MenuOptionScreen"
constexpr uint32_t kOkAndBack = 1;               // that of Options; the 5 of Video Options leaves the last set

constexpr size_t kLongestText = 60;  // the list's own limit is 64

// a string on the guest's stack for as long as this lives
template <class Char>
class GuestString {
public:
    GuestString(X86Context& ctx, const std::basic_string<Char>& text) : ctx_(ctx), esp_(ctx.esp) {
        ctx.esp -= uint32_t((text.size() + 1) * sizeof(Char) + 3) & ~3u;
        std::copy_n(text.c_str(), text.size() + 1, static_cast<Char*>(HostPtr(ctx.esp)));
        address_ = ctx.esp;
    }
    ~GuestString() { ctx_.esp = esp_; }
    GuestString(const GuestString&) = delete;
    GuestString& operator=(const GuestString&) = delete;
    uint32_t Address() const { return address_; }

private:
    X86Context& ctx_;
    uint32_t esp_, address_;
};

struct Action {
    uint32_t object, method;
    int32_t argument;
    uint32_t kind;
};

uint32_t AddRow(X86Context& ctx, uint32_t row, uint32_t kind, const Action& a) {
    return ThisCall(ctx, kAddRow, R32(menus::All() + kList),
                    {row, 0, kind, a.object, a.method, uint32_t(a.argument), a.kind});
}

void SetText(X86Context& ctx, uint32_t added, const std::u16string& text) {
    GuestString<char16_t> guest(ctx, text.substr(0, kLongestText));
    ThisCall(ctx, kSetRowText, R32(menus::All() + kList), {added, kTextColumn, guest.Address()});
}

// a key that stands for a text of ours in the game's table, while the title is set
uint32_t g_lent_key = 0, g_lent_text = 0;

void SetTitle(X86Context& ctx, const std::u16string& title) {
    GuestString<char16_t> text(ctx, title);
    GuestString<char32_t> entry(ctx, {1, 1, char32_t(text.Address())});  // the text's address is the third word
    GuestString<char> key(ctx, "pc_options");
    g_lent_text = entry.Address();
    g_lent_key = key.Address();
    CallGuest(ctx, kSetTitle, {key.Address()});
    g_lent_key = 0;
}

void ShowPage(X86Context& ctx) {
    CallGuest(ctx, kFillVideo, {});
    ThisCall(ctx, kSelectRow, R32(menus::All() + kList), {uint32_t(options_rows::Selected()), 0xFFFFFFFF});
    SetTitle(ctx, options_rows::Title());
}

void ShowButtons(X86Context& ctx) {
    uint32_t flash = R32(menus::kFlash), movie = flash ? R32(flash + kFlashMovie) : 0;
    if (movie) ThisCall(ctx, kSetFlashValue, movie, {kButtonsVariable, kOkAndBack});
}

bool g_under_controls = false;  // the controller screen is open on top of ours

// The front end's menuvideo.ui was left unfinished: the camera looks past the wall and the later cities have none.
// The pause menu's is complete.
void BorrowFrontEndLayout() {
    if (!menus::InFrontEnd()) return;
    uint32_t from = R32(menus::All() + kOptionsScreen), to = R32(menus::All() + kVideoScreen);
    for (uint32_t at = kLayout; at < kLayoutEnd; at += 4) W32(to + at, R32(from + at));
    G<float>(to + kTextZoom) = kFrontEndZoom;
    G<int32_t>(to + kTextOffset) = kFrontEndOffset;
}

}  // namespace

// Options (0x18D610) has added Camera and is about to add the main menu's own rows; edi is the next row
void AddVideoOptions(X86Context& ctx, uint8_t*) {
    BorrowFrontEndLayout();
    uint32_t stack = R32(menus::All() + menus::kScreenStack);
    options_rows::Open();
    SetText(ctx, AddRow(ctx, ctx.edi++, kButton, {stack, menus::kOpenScreen, kVideoScreenId, 2}),
            options_rows::Title());
}

// Video Options fills its list, thiscall(): its own only had a way back to the pause menu
X86_FUNC(sub_0018B6D0) {
    uint32_t list = R32(menus::All() + kList);
    ThisCall(ctx, R32(R32(list) + kClearList), list, {1});
    uint32_t row = 0;
    for (const options_rows::Row& r : options_rows::Rows()) {
        Action action{kOurRow | row, kStepMethod, kPicked, 2};
        SetText(ctx, AddRow(ctx, row++, r.picked ? kButton : kSelector, action), r.text);
    }
    Return(ctx, 0, 0);
}

// Video Options each frame, thiscall()
X86_EXTERN_FUNC(__imp__sub_0018B620);
X86_FUNC(sub_0018B620) {
    // the controller screen leaves its title and buttons behind, a frame after this one is back
    if (g_under_controls && menus::Visible(ctx.ecx) && !controls_menu::InView()) {
        g_under_controls = false;
        ShowPage(ctx);
        ShowButtons(ctx);
    }
    if (!g_under_controls && menus::Visible(ctx.ecx) && options_rows::Stale()) CallGuest(ctx, kFillVideo, {});
    __imp__sub_0018B620(ctx, base);
}

// Video Options opens or closes, thiscall(bool)
X86_EXTERN_FUNC(__imp__sub_0018B660);
X86_FUNC(sub_0018B660) {
    if (!g_under_controls) options_rows::Open();
    __imp__sub_0018B660(ctx, base);
    SetTitle(ctx, options_rows::Title());
}

// a menu text by its key, thiscall(key)
X86_EXTERN_FUNC(__imp__sub_000EA750);
X86_FUNC(sub_000EA750) {
    const uint32_t key_va = R32(ctx.esp + 4);
    if (g_lent_key && key_va == g_lent_key) return Return(ctx, g_lent_text, 1);
    // Present the 1st System Link mode (Cruise) as "Career" ("Carreira" in Portuguese) when co-op features are active.
    const uint32_t screen = menus::InFront();
    if ((screen == 30 || screen == 32 || screen == 38 || screen == 39 || screen == 45 || screen == 46 ||
         screen == 47) &&
        (party::GetOptions().street_garage || party::GetOptions().shared_npcs)) {
        if (const char* key = key_va ? static_cast<const char*>(HostPtr(key_va)) : nullptr) {
            if (std::strstr(key, "Cruise") != nullptr) {
                constexpr uint32_t kCareerKey = 0x4612B0;  // "CM_Career" in mcstrings_x.strtbl (localized by the game)
                G<uint32_t>(ctx.esp + 4) = kCareerKey;
            }
        }
    }
    __imp__sub_000EA750(ctx, base);
}

// what happens on a screen of the menus, thiscall(sender, event, data)
X86_EXTERN_FUNC(__imp__sub_00160310);
X86_FUNC(sub_00160310) {
    bool ours = ctx.ecx == R32(menus::All() + kVideoScreen) && menus::Visible(ctx.ecx);
    if (ours && R32(ctx.esp + 8) == kButtonB && options_rows::Back()) {
        ShowPage(ctx);
        return Return(ctx, 0, 3);
    }
    __imp__sub_00160310(ctx, base);
}

// a step of the steering sensitivity, thiscall(-1 or 1), or of one of our rows, which also come here when picked
X86_EXTERN_FUNC(__imp__sub_0018DB10);
X86_FUNC(sub_0018DB10) {
    if ((ctx.ecx & 0xFFFF0000) != kOurRow) return __imp__sub_0018DB10(ctx, base);
    uint32_t row = ctx.ecx & 0xFFFF;
    int32_t step = int32_t(R32(ctx.esp + 4));
    if (step != kPicked) {
        options_rows::Step(row, step < 0 ? -1 : 1);
        CallGuest(ctx, kFillVideo, {});
    } else {
        options_rows::Then then = options_rows::Pick(row);
        if (then == options_rows::Then::NewPage) ShowPage(ctx);
        if (then == options_rows::Then::Controls) {
            g_under_controls = true;
            controls_menu::Open(ctx);
        }
    }
    Return(ctx, 0, 1);
}

// Xbox Live sign-in status widget on the main menu (thiscall()): hide the defunct "Sign-In Failed" badge.
X86_FUNC(sub_0018CAD0) {
    if (uint32_t list = R32(ctx.ecx + 0x1C0)) {
        if (uint32_t vtbl = R32(list)) ThisCall(ctx, R32(vtbl + 0xB0), list, {1});
    }
    Return(ctx, 0, 0);
}

namespace {
bool g_net_forward = false;  // entering Networking from Main Menu -> jump straight past Xbox Live selector
}

// MenuNetworkSelect::OnOpen, thiscall(bool show): track whether we entered from Main Menu (picked_ == 0)
// or returned via Back from screen 32 (picked_ != 0 before __imp__ clears it).
X86_EXTERN_FUNC(__imp__sub_00180490);
X86_FUNC(sub_00180490) {
    if (R32(ctx.esp + 4) & 0xFF) g_net_forward = (R32(ctx.ecx + kNetSelectPicked) == 0);
    __imp__sub_00180490(ctx, base);
}

// MenuNetworkSelect::FillList, thiscall(): suppress the dead "Xbox Live" / "Xbox System Link" rows.
X86_FUNC(sub_00180220) {
    if (uint32_t list = R32(ctx.ecx + 0x1BC)) {
        if (uint32_t vtbl = R32(list)) ThisCall(ctx, R32(vtbl + 0xB0), list, {1});
    }
    Return(ctx, 0, 0);
}

// MenuNetworkSelect::Update, thiscall(): transparently step through screen 30 into LAN/PC multiplayer (screen 32)
// on entry, and pop back to the Main Menu when returning from screen 32.
X86_EXTERN_FUNC(__imp__sub_00180350);
X86_FUNC(sub_00180350) {
    uint32_t self = ctx.ecx;
    __imp__sub_00180350(ctx, base);
    if (!menus::Visible(self) || menus::InFront() != kNetSelectScreenId) return;
    if (!(ThisCall(ctx, R32(R32(self) + 0xB0), self, {}) & 0xFF)) return;
    if (g_net_forward) {
        g_net_forward = false;
        ThisCall(ctx, kNetSelectSystemLink, self, {});
    } else if (uint32_t stack = R32(menus::All() + menus::kScreenStack)) {
        ThisCall(ctx, kPopScreen, stack, {kMainMenuScreenId});
    }
}
