// The port's settings in the game's own Options menu. The game carries a Video Options screen, translated and with a
// layout of its own, that the Xbox version never offers: here Options leads to it, and it shows the pages of
// options_rows.cpp.
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "game/options_rows.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// the menus: [[kMenus] + 0xC] holds the screen stack, each screen and the list they all fill
constexpr uint32_t kMenus = 0x50F148;
constexpr uint32_t kScreenStack = 0x0C;
constexpr uint32_t kVideoScreen = 0x34;
constexpr uint32_t kOptionsScreen = 0x20;
constexpr uint32_t kList = 0xFC;
constexpr uint32_t kVideoScreenId = 0xA;

constexpr uint32_t kOpenScreen = 0x163830;  // thiscall(screen id) on the screen stack
constexpr uint32_t kAddRow = 0x348BE0;      // thiscall(row, 0, kind, action[4]) on the list: the row
constexpr uint32_t kSetRowText = 0x348D70;  // thiscall(row, column, wide text) on the list
constexpr uint32_t kFindString = 0xEA750;   // thiscall(key) on kStrings: its text at + 8
constexpr uint32_t kSetTitle = 0x154E40;    // cdecl(key)
constexpr uint32_t kStrings = 0x507E08;
constexpr uint32_t kClearList = 0xB0;  // vtable offset, thiscall(1) with the texts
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

constexpr size_t kLongestText = 60;   // the list's own limit is 64
constexpr size_t kLongestTitle = 14;  // a longer one wraps over the list, as the Spanish and the French would
constexpr const char* kVideoOptions = "CM_Video_Options";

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
    }
    ~GuestString() { ctx_.esp = esp_; }
    GuestString(const GuestString&) = delete;
    GuestString& operator=(const GuestString&) = delete;
    uint32_t Address() const { return ctx_.esp; }

private:
    X86Context& ctx_;
    uint32_t esp_;
};

uint32_t Menus() { return R32(R32(kMenus) + kScreenStack); }

// the address of one of the game's own texts, wide, in the current language
uint32_t GameText(X86Context& ctx, const char* name) {
    GuestString<char> key(ctx, name);
    return R32(ThisCall(ctx, kFindString, kStrings, {key.Address()}) + 8);
}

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
    uint32_t row = AddRow(ctx, ctx.edi++, kButton, {stack, kOpenScreen, kVideoScreenId, 2});
    ThisCall(ctx, kSetRowText, R32(Menus() + kList), {row, kTextColumn, GameText(ctx, kVideoOptions)});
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
    if ((R32(ctx.ecx + kFlags) & kVisible) && options_rows::Update()) ThisCall(ctx, kFillVideo, ctx.ecx, {});
    __imp__sub_0018B620(ctx, base);
}

// Video Options opens, thiscall(bool): the title it asks for has no text
X86_EXTERN_FUNC(__imp__sub_0018B660);
X86_FUNC(sub_0018B660) {
    __imp__sub_0018B660(ctx, base);
    std::u16string_view name = static_cast<const char16_t*>(HostPtr(GameText(ctx, kVideoOptions)));
    GuestString<char> key(ctx, name.size() <= kLongestTitle ? kVideoOptions : "CM_Options");
    CallGuest(ctx, kSetTitle, {key.Address()});
}

// a step of the steering sensitivity, thiscall(-1 or 1), or of one of our rows, which also come here when picked
X86_EXTERN_FUNC(__imp__sub_0018DB10);
X86_FUNC(sub_0018DB10) {
    if ((ctx.ecx & 0xFFFF0000) != kOurRow) return __imp__sub_0018DB10(ctx, base);
    uint32_t row = ctx.ecx & 0xFFFF;
    int32_t step = int32_t(R32(ctx.esp + 4));
    if (step == kPicked)
        options_rows::Pick(row);
    else
        options_rows::Step(row, step < 0 ? -1 : 1);
    CallGuest(ctx, kFillVideo, {});
    Return(ctx, 0, 1);
}
