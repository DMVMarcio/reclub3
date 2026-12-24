// The port's settings in the game's own Options menu. The game carries a Video Options screen, translated and with a
// layout of its own, that the Xbox version never offers: here Options leads to it as PC Options, and it shows the pages
// of src/menu/options_rows.cpp.
#include <algorithm>
#include <string>
#include <vector>

#include "game/controls_menu.h"
#include "menu/options_rows.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// the menus: [[kMenus] + 0xC] holds the screen stack, each screen and the list they all fill
constexpr uint32_t kMenus = 0x50F148;
constexpr uint32_t kScreenStack = 0x0C;
constexpr uint32_t kVideoScreen = 0x34;
constexpr uint32_t kOptionsScreen = 0x20;
constexpr uint32_t kList = 0xFC;
constexpr uint32_t kVideoScreenId = 0xA, kControllerScreenId = 0xC;
constexpr uint32_t kButtonB = 0xC0000BB9;  // an event

constexpr uint32_t kOpenScreen = 0x163830;  // thiscall(screen id) on the screen stack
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

constexpr uint32_t kFlags = 0x44;  // of a screen
constexpr uint32_t kVisible = 1;

// a screen's layout: position, row height, text zoom, and the camera of each city
constexpr uint32_t kLayout = 0x60, kLayoutEnd = 0x1B8;
constexpr uint32_t kTextOffset = 0x68, kTextZoom = 0x6C;
constexpr float kFrontEndZoom = 0.8f;    // the rows are longer than those of Options
constexpr int32_t kFrontEndOffset = -5;  // centres text of that size on its row; higher, the list cuts the first one

constexpr uint32_t kGameState = 0x557ED0;  // [[kGameState] + 4]
constexpr uint32_t kFrontEnd = 7;

// the front end's list of buttons under the menu: [[kFlash] + kFlashMovie] shows the set of this number
constexpr uint32_t kFlash = 0x50F15C, kFlashMovie = 0xFAC;
constexpr uint32_t kSetFlashValue = 0x139520;    // thiscall(name, value) on the movie
constexpr uint32_t kButtonsVariable = 0x457C1C;  // "MenuOptionScreen"
constexpr uint32_t kOkAndBack = 1;               // that of Options; the 5 of Video Options leaves the last set

constexpr size_t kLongestText = 60;  // the list's own limit is 64

uint32_t ThisCall(X86Context& ctx, uint32_t fn, uint32_t self, std::initializer_list<uint32_t> args) {
    uint32_t ecx = ctx.ecx;
    ctx.ecx = self;
    uint32_t result = CallGuest(ctx, fn, args);
    ctx.ecx = ecx;
    return result;
}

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

uint32_t Menus() { return R32(R32(kMenus) + kScreenStack); }

struct Action {
    uint32_t object, method;
    int32_t argument;
    uint32_t kind;
};

uint32_t AddRow(X86Context& ctx, uint32_t row, uint32_t kind, const Action& a) {
    return ThisCall(ctx, kAddRow, R32(Menus() + kList),
                    {row, 0, kind, a.object, a.method, uint32_t(a.argument), a.kind});
}

void SetText(X86Context& ctx, uint32_t added, const std::u16string& text) {
    GuestString<char16_t> guest(ctx, text.substr(0, kLongestText));
    ThisCall(ctx, kSetRowText, R32(Menus() + kList), {added, kTextColumn, guest.Address()});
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
    ThisCall(ctx, kSelectRow, R32(Menus() + kList), {uint32_t(options_rows::Selected()), 0xFFFFFFFF});
    SetTitle(ctx, options_rows::Title());
}

void ShowButtons(X86Context& ctx) {
    uint32_t flash = R32(kFlash), movie = flash ? R32(flash + kFlashMovie) : 0;
    if (movie) ThisCall(ctx, kSetFlashValue, movie, {kButtonsVariable, kOkAndBack});
}

bool g_in_presets = false;  // the game's controller screen is open on top of ours

// The front end's menuvideo.ui was left unfinished: the camera looks past the wall and the later cities have none.
// The pause menu's is complete.
void BorrowFrontEndLayout() {
    if (R32(R32(kGameState) + 4) != kFrontEnd) return;
    uint32_t from = R32(Menus() + kOptionsScreen), to = R32(Menus() + kVideoScreen);
    for (uint32_t at = kLayout; at < kLayoutEnd; at += 4) W32(to + at, R32(from + at));
    G<float>(to + kTextZoom) = kFrontEndZoom;
    G<int32_t>(to + kTextOffset) = kFrontEndOffset;
}

}  // namespace

// Options (0x18D610) has added Camera and is about to add the main menu's own rows; edi is the next row
void AddVideoOptions(X86Context& ctx, uint8_t*) {
    BorrowFrontEndLayout();
    uint32_t stack = R32(Menus() + kScreenStack);
    options_rows::Open();
    SetText(ctx, AddRow(ctx, ctx.edi++, kButton, {stack, kOpenScreen, kVideoScreenId, 2}), options_rows::Title());
}

// Video Options fills its list, thiscall(): its own only had a way back to the pause menu
X86_FUNC(sub_0018B6D0) {
    uint32_t list = R32(Menus() + kList);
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
    bool visible = R32(ctx.ecx + kFlags) & kVisible;
    // the controller screen leaves its title and buttons behind, a frame after this one is back
    if (visible && g_in_presets && !controls_menu::PresetsInView()) {
        g_in_presets = false;
        ShowPage(ctx);
        ShowButtons(ctx);
    }
    if (visible && controls_screen::PresetsAsked()) {
        controls_menu::ShowPresets();
        g_in_presets = true;
        ThisCall(ctx, kOpenScreen, R32(Menus() + kScreenStack), {kControllerScreenId});
    }
    __imp__sub_0018B620(ctx, base);
}

// Video Options opens or closes, thiscall(bool)
X86_EXTERN_FUNC(__imp__sub_0018B660);
X86_FUNC(sub_0018B660) {
    if (!g_in_presets) options_rows::Open();
    __imp__sub_0018B660(ctx, base);
    SetTitle(ctx, options_rows::Title());
}

// a menu text by its key, thiscall(key)
X86_EXTERN_FUNC(__imp__sub_000EA750);
X86_FUNC(sub_000EA750) {
    if (g_lent_key && R32(ctx.esp + 4) == g_lent_key) return Return(ctx, g_lent_text, 1);
    __imp__sub_000EA750(ctx, base);
}

// what happens on a screen of the menus, thiscall(sender, event, data)
X86_EXTERN_FUNC(__imp__sub_00160310);
X86_FUNC(sub_00160310) {
    bool ours = ctx.ecx == R32(Menus() + kVideoScreen) && (R32(ctx.ecx + kFlags) & kVisible);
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
        if (then == options_rows::Then::Controls) controls_menu::Open(ctx, controls_screen::From::Options);
    }
    Return(ctx, 0, 1);
}
