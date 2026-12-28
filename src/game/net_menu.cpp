// PC networking menu overrides: hide the defunct Xbox Live sign-in badge and selector,
// and add a native "Connect by IP" row to the Networking menu using the game's own keyboard.
#include "game/net_menu.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>

#include "app/app.h"
#include "common/language.h"
#include "common/party.h"
#include "core/log.h"
#include "game/menus.h"
#include "xdk/hle.h"

using namespace kernel;
using menus::ThisCall;

namespace {

constexpr uint32_t kMainMenuScreenId = 0x14;
constexpr uint32_t kNetSelectScreenId = 0x1E;
constexpr uint32_t kNetMode = 0x50F14C;              // 0 = none, 1 = System Link / LAN, 2 = Xbox Live
constexpr uint32_t kGameConfig = 0x53F2E0;           // active game config
constexpr uint32_t kGameConfigNext = 0x53F2E4;       // next game config
constexpr uint32_t kGameConfigEdit = 0x53F2E8;       // menu-edited game config
constexpr uint32_t kGameRules = 0x53F2D4;            // 1 = arcade/net, 2 = career, 3 = menu, 5 = garage
constexpr uint32_t kUseArcade = 0x53F2FC;            // byte[8]: 0 = Career garage (0x53F810), 1 = Arcade (0x541700)
constexpr uint32_t kSelectedCar = 0x53F2FE;          // int16[8]: selected car index per player
constexpr uint32_t kCareerGarageCount = 0x53F80C;    // uint8: cars owned in the active Career save
constexpr uint32_t kCareerSelected = 0x53F80D;       // uint8: active car index in the Career save
constexpr uint32_t kCareerGarage = 0x53F810;         // vehicle[30], stride 0x108
constexpr uint32_t kVehicleStride = 0x108;
constexpr uint32_t kCopyVehicle = 0x272010;          // thiscall(src_veh) on dst_veh
constexpr uint32_t kOptTraffic = 0x4B36C8;           // 0=None, 1=Low, 2=Med, 3=High, 4=Default
constexpr uint32_t kOptPeds = 0x4B36CC;              // 0=None, 4=Default
constexpr uint32_t kNetSelectPicked = 0x1E0;         // MenuNetworkSelect::picked_ (1 when returning from screen 32)
constexpr uint32_t kNetSelectSystemLink = 0x1801C0;  // thiscall() on MenuNetworkSelect
constexpr uint32_t kPopScreen = 0x163C40;            // thiscall(target_screen_id) on the screen stack

constexpr uint32_t kHostJoinScreen = 0x7C;       // offset in menus::All()
constexpr uint32_t kPromptWidget = 0x12C;        // offset in menus::All()
constexpr uint32_t kKeyboardWidget = 0x130;      // offset in menus::All()
constexpr uint32_t kKeyboardScreenId = 0x11;     // screen 17
constexpr uint32_t kKeyboardReset = 0x350100;    // thiscall() on keyboard
constexpr uint32_t kKeyboardSetText = 0x34C8F0;  // thiscall(ascii) on keyboard
constexpr uint32_t kKeyboardMaxLen = 0x34D900;   // thiscall(max_chars) on keyboard
constexpr uint32_t kKeyboardScale = 0x44DB28;    // float scale used by Enter Nickname
constexpr uint32_t kJoinGameMethod = 0x16CD00;   // thiscall() on MenuNetworkHostJoin
constexpr uint32_t kNetStack = 0x523994;         // +0x9B8: network stack initialized
constexpr uint32_t kNetManager = 0x557EFC;       // network lobby manager
constexpr uint32_t kNetInit = 0x1B0AD0;          // thiscall() on [kNetStack]
constexpr uint32_t kNetShutdown = 0x1B2340;      // thiscall() on [kNetStack]
constexpr uint32_t kNetResetA = 0x1ADB80;        // thiscall(0) on [kNetManager]
constexpr uint32_t kNetResetB = 0x1AD480;        // thiscall(0) on [kNetManager]
constexpr uint32_t kPromptKeyVa = 0x45E7FC;      // "CM_Networking" (localized "Rede" / "Networking" header)

constexpr uint32_t kAddRow = 0x348BE0;      // thiscall(row, 0, kind, action[4]) on the list
constexpr uint32_t kSetRowText = 0x348D70;  // thiscall(row, column, wide text) on the list
constexpr uint32_t kStepMethod = 0x18DB10;  // hooked in options_menu.cpp for custom rows
constexpr uint32_t kButtonKind = 0;
constexpr uint32_t kTextColumn = 2;

bool g_net_forward = false;  // entering Networking from Main Menu -> jump straight past Xbox Live selector
bool g_entering_ip = false;  // true while screen 17 keyboard is editing join_ip instead of nickname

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

std::string Trim(std::string s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

// Load the active player's Career garage save car (0x53F810[0x53F80D]) into System Link instead of leaving the
// profile default kUseArcade=1 (which spawns stock/reset cars from 0x541700). Falls back safely on empty saves.
void UseCareerSaveCar(X86Context& ctx) {
    const uint8_t count = G<uint8_t>(kCareerGarageCount);
    if (count == 0) return;
    uint8_t sel = G<uint8_t>(kCareerSelected);
    if (sel >= count) sel = 0;
    const uint32_t src_car = kCareerGarage + uint32_t(sel) * kVehicleStride;
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t next = R32(kGameConfigNext);
    const uint32_t edit = R32(kGameConfigEdit);
    const uint32_t local_slot = (cfg && G<uint8_t>(cfg + 0x108)) ? std::min<uint32_t>(R32(cfg + 0x3D8), 7u) : 0u;

    G<uint8_t>(kUseArcade) = 0;
    G<int16_t>(kSelectedCar) = int16_t(sel);
    if (local_slot < 8) {
        G<uint8_t>(kUseArcade + local_slot) = 0;
        G<int16_t>(kSelectedCar + local_slot * 2) = int16_t(sel);
    }
    for (uint32_t c : {next, edit, cfg}) {
        if (!c) continue;
        if (const uint32_t dst0 = R32(c + 0x120)) ThisCall(ctx, kCopyVehicle, dst0, {src_car});
        if (local_slot != 0) {
            if (const uint32_t dst_local = R32(c + 0x120 + local_slot * 0x2C))
                ThisCall(ctx, kCopyVehicle, dst_local, {src_car});
        }
    }
    LOGI("net_menu: loaded local Career save car slot %u (garage count=%u, local_slot=%u)", unsigned(sel),
         unsigned(count), local_slot);
}

std::u16string ConnectByIpLabel() {
    std::string current;
    {
        std::lock_guard<std::recursive_mutex> lock(app::UiLock());
        current = Trim(app::Get().join_ip);
    }
    std::u16string label = language::Translated() ? u"Conectar por IP" : u"Connect by IP";
    if (!current.empty()) {
        label += u": ";
        for (char c : current) label += char16_t(uint8_t(c));
    }
    return label;
}

}  // namespace

namespace net_menu {

void OpenConnectByIp(X86Context& ctx) {
    const uint32_t all = menus::All();
    const uint32_t host_join = all ? R32(all + kHostJoinScreen) : 0;
    const uint32_t keyboard = all ? R32(all + kKeyboardWidget) : 0;
    const uint32_t prompt = all ? R32(all + kPromptWidget) : 0;
    const uint32_t stack = all ? R32(all + menus::kScreenStack) : 0;
    if (!host_join || !keyboard || !stack) return;

    std::string initial;
    {
        std::lock_guard<std::recursive_mutex> lock(app::UiLock());
        initial = Trim(app::Get().join_ip);
    }

    ThisCall(ctx, R32(R32(host_join) + 0xE4), host_join, {});
    ThisCall(ctx, kKeyboardReset, keyboard, {});
    W32(keyboard + 0x78, 0x82);
    W32(keyboard + 0x7C, 0x9F);
    W32(keyboard + 0x84, 0xFFFFFFF5u);
    W32(keyboard + 0x88, 0xFFFFFFEFu);
    W32(keyboard + 0x8C, 0x1E);
    W32(keyboard + 0x90, R32(kKeyboardScale));
    {
        GuestString<char> ascii(ctx, initial);
        ThisCall(ctx, kKeyboardSetText, keyboard, {ascii.Address()});
    }
    ThisCall(ctx, kKeyboardMaxLen, keyboard, {31});
    G<uint8_t>(keyboard + 0x52) = 1;
    G<uint8_t>(keyboard + 0x53) = 0;
    G<uint8_t>(keyboard + 0x4D) = 0;
    if (prompt) {
        W32(prompt + 0xB8, kPromptKeyVa);
        W32(prompt + 0xBC, 0);
    }
    g_entering_ip = true;
    G<uint8_t>(host_join + 0x1E4) = 1;
    ThisCall(ctx, menus::kOpenScreen, stack, {kKeyboardScreenId});
}

}  // namespace net_menu

// Xbox Live sign-in status widget on the main menu (thiscall()): hide the defunct "Sign-In Failed" badge.
X86_FUNC(sub_0018CAD0) {
    if (uint32_t list = R32(ctx.ecx + 0x1C0)) {
        if (uint32_t vtbl = R32(list)) ThisCall(ctx, R32(vtbl + 0xB0), list, {1});
    }
    Return(ctx, 0, 0);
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
        UseCareerSaveCar(ctx);
        ThisCall(ctx, kNetSelectSystemLink, self, {});
    } else if (uint32_t stack = R32(menus::All() + menus::kScreenStack)) {
        ThisCall(ctx, kPopScreen, stack, {kMainMenuScreenId});
    }
}

// MenuNetworkHostJoin::FillList, thiscall(): append "Connect by IP" below the 3 LAN rows.
X86_EXTERN_FUNC(__imp__sub_0016D4A0);
X86_FUNC(sub_0016D4A0) {
    uint32_t self = ctx.ecx;
    __imp__sub_0016D4A0(ctx, base);
    if (R32(kNetMode) != 1) return;
    uint32_t list = R32(self + 0x1BC);
    if (!list) return;
    uint32_t added = ThisCall(ctx, kAddRow, list, {3, 0, kButtonKind, net_menu::kConnectByIpRow, kStepMethod, 0, 2});
    GuestString<char16_t> text(ctx, ConnectByIpLabel());
    ThisCall(ctx, kSetRowText, list, {added, kTextColumn, text.Address()});
}

// MenuNetworkHostJoin::OnKeyboardDone, thiscall(): save join_ip and jump into Join Game when editing IP.
X86_EXTERN_FUNC(__imp__sub_0016CF40);
X86_FUNC(sub_0016CF40) {
    if (!g_entering_ip) return __imp__sub_0016CF40(ctx, base);
    g_entering_ip = false;
    uint32_t self = ctx.ecx;
    uint32_t all = menus::All();
    uint32_t keyboard = all ? R32(all + kKeyboardWidget) : 0;
    G<uint8_t>(self + 0x1E4) = 0;
    if (!keyboard) return Return(ctx, 0, 0);

    bool confirmed = G<uint8_t>(keyboard + 0x4B) != 0;
    G<uint8_t>(keyboard + 0x4B) = 0;
    if (!confirmed) {
        G<uint8_t>(keyboard + 0x4C) = 0;
        return Return(ctx, 0, 0);
    }

    uint32_t buf_va = R32(keyboard + 0x23C);
    std::string ip = buf_va ? Trim(ReadCString(buf_va, 64)) : std::string();
    {
        std::lock_guard<std::recursive_mutex> lock(app::UiLock());
        app::Get().join_ip = ip;
        app::Save();
    }
    // Refresh the row label to display the saved IP, then re-init the network stack so XNetGetTitleXnAddr()
    // re-queries the routed VPN adapter for this join_ip before entering Join Game.
    ThisCall(ctx, R32(R32(self) + 0xDC), self, {});
    if (!ip.empty()) {
        if (!party::Active()) party::Join(ip);
        if (uint32_t net = R32(kNetStack)) {
            if (G<uint8_t>(net + 0x9B8)) ThisCall(ctx, kNetShutdown, net, {});
            ThisCall(ctx, kNetInit, net, {});
        }
        if (uint32_t mgr = R32(kNetManager)) {
            ThisCall(ctx, kNetResetA, mgr, {0});
            ThisCall(ctx, kNetResetB, mgr, {0});
        }
        ThisCall(ctx, kJoinGameMethod, self, {});
    }
    Return(ctx, 0, 0);
}

// MenuNetworkHostJoin::OnHostGame (0x16CCA0): auto-start the PC Party host in the background so start-line sync,
// shared NPCs, street garages, and co-op rewards work automatically without needing to press F10 first.
X86_EXTERN_FUNC(__imp__sub_0016CCA0);
X86_FUNC(sub_0016CCA0) {
    if (!party::Active()) party::Host(app::Get().bind_ip);
    UseCareerSaveCar(ctx);
    __imp__sub_0016CCA0(ctx, base);
}

// MenuNetworkHostJoin::OnJoinGame (0x16CD00): auto-join the host's PC Party if join_ip is configured.
X86_EXTERN_FUNC(__imp__sub_0016CD00);
X86_FUNC(sub_0016CD00) {
    if (!party::Active()) {
        std::string ip;
        {
            std::lock_guard<std::recursive_mutex> lock(app::UiLock());
            ip = Trim(app::Get().join_ip);
        }
        if (!ip.empty()) party::Join(ip);
    }
    UseCareerSaveCar(ctx);
    __imp__sub_0016CD00(ctx, base);
}

// Lobby vehicle cycle (0x18BA00): checks [kGameRules] == 2 to decide between Career garage (0x53F810) and Arcade
// rentals (0x541700). Let System Link players cycle their own Career save garage when they own vehicles.
X86_EXTERN_FUNC(__imp__sub_0018BA00);
X86_FUNC(sub_0018BA00) {
    const bool use_career = R32(kNetMode) == 1 && G<uint8_t>(kCareerGarageCount) > 0 && G<uint8_t>(kUseArcade) == 0;
    const uint32_t saved_rules = R32(kGameRules);
    if (use_career) W32(kGameRules, 2);
    __imp__sub_0018BA00(ctx, base);
    if (use_career) W32(kGameRules, saved_rules);
}

namespace {

party::RaceSettings CaptureRaceSettings(uint32_t cfg) {
    party::RaceSettings rs{};
    const uint32_t opt_traffic = R32(kOptTraffic);
    const uint32_t opt_peds = R32(kOptPeds);
    const uint32_t cfg_traffic = cfg ? R32(cfg + 0x0C) : opt_traffic;
    const uint32_t cfg_peds = cfg ? R32(cfg + 0x10) : opt_peds;
    const uint32_t cfg_opponents = cfg ? R32(cfg + 0x40) : 0;
    rs.traffic = uint8_t(std::min<uint32_t>(opt_traffic != 4 ? opt_traffic : cfg_traffic, 4u));
    rs.peds = uint8_t(std::min<uint32_t>(opt_peds != 4 ? opt_peds : cfg_peds, 4u));
    rs.opponents = uint8_t(std::min<uint32_t>(cfg_opponents, 5u));
    return rs;
}

}  // namespace

// MenuRaceOptions::FillList (0x1662F0): expose Pedestrians, Traffic Density, AI Opponents (Bots), and Opponent
// Vehicle Class in Multiplayer Custom Options (the original Xbox build hid them whenever kNetMode != 0).
X86_EXTERN_FUNC(__imp__sub_001662F0);
X86_FUNC(sub_001662F0) {
    const uint32_t saved_net = R32(kNetMode);
    if (saved_net != 0) W32(kNetMode, 0);
    __imp__sub_001662F0(ctx, base);
    if (saved_net != 0) W32(kNetMode, saved_net);
}

// MenuRaceOptions::OnAccept (0x166230): capture host-selected traffic, peds, and AI opponents for party sync.
X86_EXTERN_FUNC(__imp__sub_00166230);
X86_FUNC(sub_00166230) {
    __imp__sub_00166230(ctx, base);
    if (R32(kNetMode) != 0) {
        const auto rs = CaptureRaceSettings(R32(kGameConfigEdit));
        party::SetRaceSettings(rs);
        LOGI("net_menu: race options saved (traffic=%u peds=%u opponents=%u)", unsigned(rs.traffic), unsigned(rs.peds),
             unsigned(rs.opponents));
    }
}

// PrepareRaceOptions (0x13B390, tail-calls 0x13A480): allow AI opponent vehicle assignment in multiplayer races when
// opponents > 0.
X86_EXTERN_FUNC(__imp__sub_0013B390);
X86_FUNC(sub_0013B390) {
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t edit = R32(kGameConfigEdit);
    const bool restore = cfg && edit && G<uint8_t>(cfg + 0x108) != 0 && R32(edit + 0x40) > 0;
    if (restore) G<uint8_t>(cfg + 0x108) = 0;
    __imp__sub_0013B390(ctx, base);
    if (restore) G<uint8_t>(cfg + 0x108) = 1;
}

// CopyNetworkRaceConfig (0x269080): the retail Xbox build zeroes AI opponents (+0x10D and +0x40) on network race
// launch. Preserve the host's selected traffic, peds, and AI opponent count instead.
X86_EXTERN_FUNC(__imp__sub_00269080);
X86_FUNC(sub_00269080) {
    __imp__sub_00269080(ctx, base);
    const uint32_t src = R32(kGameConfig);
    const uint32_t dst = R32(kGameConfigNext);
    if (!src || !dst) return;
    const auto rs = CaptureRaceSettings(src);
    party::SetRaceSettings(rs);
    W32(dst + 0x0C, rs.traffic);
    W32(dst + 0x10, rs.peds);
    W32(dst + 0x40, rs.opponents);
    G<uint8_t>(dst + 0x10B) = rs.traffic != 0 ? 1 : 0;
    G<uint8_t>(dst + 0x10C) = rs.peds != 0 ? 1 : 0;
    G<uint8_t>(dst + 0x10D) = rs.opponents > 0 ? 1 : 0;
    LOGI("net_menu: launching network race (traffic=%u peds=%u opponents=%u)", unsigned(rs.traffic), unsigned(rs.peds),
         unsigned(rs.opponents));
}

// RaceManager::LoadRace (0x1C13E0): apply party-synced traffic, peds, and AI opponents on both host and guests.
// Ensure the AI road graph (0x5587E0) is allocated and loaded when traffic or AI bots are requested (retail city
// init at 0x29D21 skipped it for network races), and temporarily clear IsNetworkGame (+0x108) only for ordered
// races (mode != 0) so the loader allocates AI opponent arrays (0x1D239C / 0x1D3A5A / 0x1D2F60).
X86_EXTERN_FUNC(__imp__sub_001C13E0);
X86_FUNC(sub_001C13E0) {
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t mode = cfg ? R32(cfg + 0x18) : 0;
    const bool is_net = cfg && G<uint8_t>(cfg + 0x108) != 0;
    const bool net_cruise = is_net && mode == 0;
    const bool net_race = is_net && mode != 0 && mode != 1 && mode != 0xA && mode != 0xF;
    if (net_cruise || net_race) {
        const auto rs = party::GetRaceSettings();
        W32(cfg + 0x0C, rs.traffic);
        W32(cfg + 0x10, rs.peds);
        G<uint8_t>(cfg + 0x10B) = rs.traffic != 0 ? 1 : 0;
        G<uint8_t>(cfg + 0x10C) = rs.peds != 0 ? 1 : 0;
        if (net_race) {
            W32(cfg + 0x40, rs.opponents);
            G<uint8_t>(cfg + 0x10D) = rs.opponents > 0 ? 1 : 0;
        } else {
            W32(cfg + 0x40, 0);
            G<uint8_t>(cfg + 0x10D) = 0;
        }
        if ((rs.traffic != 0 || (net_race && rs.opponents > 0)) && R32(0x5587E0) == 0) {
            if (const uint32_t mem = CallGuest(ctx, 0x1B3B90, {0x64})) {
                ThisCall(ctx, 0x2B8B20, mem, {});
                if (const uint32_t graph = R32(0x5587E0)) {
                    const uint32_t city_name = CallGuest(ctx, 0x2693F0, {});
                    ThisCall(ctx, 0x2BA1B0, graph, {city_name, 1});
                    LOGI("net_menu: loaded AI road graph (0x%08X) for multiplayer %s", graph,
                         net_cruise ? "cruise" : "race");
                }
            }
        }
        if (net_race) {
            G<uint8_t>(cfg + 0x108) = 0;
            LOGI("net_menu: loading multiplayer race with traffic=%u peds=%u opponents=%u", unsigned(rs.traffic),
                 unsigned(rs.peds), unsigned(rs.opponents));
        }
    }
    __imp__sub_001C13E0(ctx, base);
    if (net_race) G<uint8_t>(cfg + 0x108) = 1;
}
