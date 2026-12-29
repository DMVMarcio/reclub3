// PC networking menu overrides: hide the defunct Xbox Live sign-in badge and selector,
// add a native "Connect by IP" row, synchronize host AI opponent vehicle specs and race settings
// deterministically to guests, and launch genuine CareerCruiseMode for Multiplayer Career.
#include "game/net_menu.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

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
constexpr uint32_t kHostJoinScreenId = 0x20;
constexpr uint32_t kNetMode = 0x50F14C;            // 0 = none, 1 = System Link / LAN, 2 = Xbox Live
constexpr uint32_t kGameConfig = 0x53F2E0;         // active game config
constexpr uint32_t kGameConfigNext = 0x53F2E4;     // next game config
constexpr uint32_t kGameConfigEdit = 0x53F2E8;     // menu-edited game config
constexpr uint32_t kGameRules = 0x53F2D4;          // 1 = arcade/net, 2 = career, 3 = menu, 5 = garage
constexpr uint32_t kCareerMgr = 0x557F0C;          // mcCareerMgr singleton
constexpr uint32_t kUseArcade = 0x53F2FC;          // byte[8]: 0 = Career garage (0x53F810), 1 = Arcade (0x541700)
constexpr uint32_t kSelectedCar = 0x53F2FE;        // int16[8]: selected car index per player
constexpr uint32_t kCareerGarageCount = 0x53F80C;  // uint8: cars owned in the active Career save
constexpr uint32_t kCareerSelected = 0x53F80D;     // uint8: active car index in the Career save
constexpr uint32_t kCareerGarage = 0x53F810;       // vehicle[30], stride 0x108
constexpr uint32_t kVehicleStride = 0x108;
constexpr uint32_t kAiVehBlockOff = 0x274;           // 8 * 0x2C bytes of AI opponent vehicle specs
constexpr uint32_t kCopyVehicle = 0x272010;          // thiscall(src_veh) on dst_veh
constexpr uint32_t kSetAllAiVeh = 0x26B110;          // thiscall(veh_id) on GameConfig, ret 4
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

// Session mode tracking: distinguishes Co-op Career from Arcade System Link modes.
bool g_session_is_career = false;
bool g_loading_net_session = false;
uint16_t g_pending_career_event_id = 0;
uint8_t g_pending_career_city = 0;
uint8_t g_pending_career_opponents = 0;
uint16_t g_active_career_event_id = 0;
uint32_t g_last_guest_launch_seq = 0;
uint32_t g_host_launch_seq = 0;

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

bool HasValidAiVehicleBlock(uint32_t cfg) {
    if (!cfg) return false;
    // Check if any of the 8 AI opponent slots has a valid vehicle id (>= 0) or preset name.
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t slot_va = cfg + kAiVehBlockOff + i * 0x2C;
        const int32_t veh_id = G<int32_t>(slot_va);
        const uint8_t preset0 = G<uint8_t>(slot_va + 4);
        if ((veh_id >= 0 && veh_id < 512) || preset0 != 0) return true;
    }
    return false;
}

bool IsCareerLobbyOrSession() {
    if (R32(kNetMode) == 0) return false;
    if (g_session_is_career) return true;
    const auto rs = party::GetRaceSettings();
    if (rs.is_career != 0) return true;
    const uint32_t edit = R32(kGameConfigEdit);
    const uint32_t next = R32(kGameConfigNext);
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t mode = edit ? R32(edit + 0x18) : (next ? R32(next + 0x18) : (cfg ? R32(cfg + 0x18) : 99u));
    return (mode == 0 || mode == 1) && party::GetOptions().shared_npcs;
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

party::RaceSettings CaptureRaceSettings(uint32_t cfg, uint32_t edit, bool bump_seq) {
    party::RaceSettings rs = party::GetRaceSettings();
    const uint32_t opt_traffic = R32(kOptTraffic);
    const uint32_t opt_peds = R32(kOptPeds);
    const uint32_t cfg_traffic = cfg ? R32(cfg + 0x0C) : opt_traffic;
    const uint32_t cfg_peds = cfg ? R32(cfg + 0x10) : opt_peds;
    const uint32_t cfg_opp = cfg ? R32(cfg + 0x40) : 0;
    const uint32_t edit_opp = edit ? R32(edit + 0x40) : 0;
    const uint32_t opponents = cfg_opp ? cfg_opp : edit_opp;

    rs.traffic = uint8_t(std::min<uint32_t>(opt_traffic != 4 ? opt_traffic : cfg_traffic, 4u));
    rs.peds = uint8_t(std::min<uint32_t>(opt_peds != 4 ? opt_peds : cfg_peds, 4u));
    rs.opponents = uint8_t(std::min<uint32_t>(opponents, 5u));
    if (cfg) {
        rs.city = uint8_t(R32(cfg));
        rs.mode = uint8_t(R32(cfg + 0x18));
        const std::string rname = ReadCString(cfg + 0x68, rs.race_name.size() - 1);
        rs.race_name.fill('\0');
        std::memcpy(rs.race_name.data(), rname.data(), std::min(rname.size(), rs.race_name.size() - 1));
    }

    // Copy the full 8-slot AI vehicle specification block from whichever config holds it.
    const uint32_t ai_src = HasValidAiVehicleBlock(cfg) ? cfg : (HasValidAiVehicleBlock(edit) ? edit : 0);
    if (ai_src) {
        std::memcpy(rs.ai_vehicle_block.data(), HostPtr(ai_src + kAiVehBlockOff), party::kAiVehicleBlockSize);
        rs.has_ai_block = 1;
    }

    // Determine strictly whether this is Co-op Career or an Arcade System Link race.
    if (g_pending_career_event_id != 0) {
        rs.is_career = 1;
        rs.career_event_id = g_pending_career_event_id;
        if (g_pending_career_opponents > rs.opponents) rs.opponents = g_pending_career_opponents;
    } else if ((rs.mode == 0 || rs.mode == 1) && party::GetOptions().shared_npcs) {
        rs.is_career = 1;
        rs.career_event_id = 0;
    } else {
        // Circuit, Ordered, Unordered, CTF, Paint, Tag, etc. launched from Networking menu = strictly Arcade.
        rs.is_career = 0;
        rs.career_event_id = 0;
    }

    if (bump_seq) rs.launch_seq = ++g_host_launch_seq;
    return rs;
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

void EnsureAiRoadGraph(X86Context& ctx) {
    if (R32(0x5587E0) != 0) return;
    if (const uint32_t mem = CallGuest(ctx, 0x1B3B90, {0x64})) {
        ThisCall(ctx, 0x2B8B20, mem, {});
        if (const uint32_t graph = R32(0x5587E0)) {
            const uint32_t city_name = CallGuest(ctx, 0x2693F0, {});
            ThisCall(ctx, 0x2BA1B0, graph, {city_name, 1});
            LOGI("net_menu: loaded AI road graph (0x%08X)", graph);
        }
    }
}

void RefreshCareerProgression(X86Context& ctx, uint32_t city) {
    const uint32_t mgr = R32(kCareerMgr);
    if (!mgr || city >= 4) return;
    const uint32_t career = R32(mgr + 0x0C);
    const uint32_t next = R32(kGameConfigNext);
    const uint32_t saved_rules = R32(kGameRules);
    std::array<uint8_t, 0x3E0> saved_next{};
    if (next) std::memcpy(saved_next.data(), HostPtr(next), saved_next.size());

    auto count_active_races = [&]() -> uint32_t {
        if (!career) return 0;
        const uint32_t b = R32(career + 0xA5C);
        const uint32_t e = R32(career + 0xA60);
        return (b && e > b) ? (e - b) / 0x4C : 0u;
    };
    const uint32_t before = count_active_races();

    W32(kGameRules, 2);
    // Native Single-Player Career initialization sequence (verified at 0x1848B2..0x1848C6 & 0x278270):
    // Reset -> EnterCity -> evaluate Career trigger/unlock engine (0x27C110 + 0x279210 + 0x279370) so newly
    // unlocked San Diego races, tournaments, and Hookmen populate immediately once the player owns a car.
    ThisCall(ctx, 0x277BF0, mgr, {});
    ThisCall(ctx, 0x277350, mgr, {city});
    if (G<uint8_t>(kCareerGarageCount) > 0 && career) {
        const uint32_t trig = R32(career + 0x10);
        if (trig) {
            for (int iter = 0; iter < 6; ++iter) {
                ThisCall(ctx, 0x27C110, trig, {});
                ThisCall(ctx, 0x279210, trig, {});
                const uint32_t st_before = ThisCall(ctx, 0x2783D0, trig, {}) & 0xFF;
                ThisCall(ctx, 0x279370, trig, {});
                const uint32_t st_after = ThisCall(ctx, 0x2783D0, trig, {}) & 0xFF;
                const uint32_t next_state = R32(mgr + 0x2C);
                // If an intro cutscene (state 5) or forced SP tutorial (state 4) was queued on a brand-new 1-car
                // save, notify the active script that it completed so open-world San Diego rivals unlock cleanly!
                if (next_state == 5 || (next_state == 4 && count_active_races() == 0)) {
                    W32(mgr + 0x2C, 3);
                    ThisCall(ctx, 0x2793C0, trig, {0});
                    continue;
                }
                if (st_before == st_after) break;
            }
        }
    }

    const uint32_t after = count_active_races();
    if (next) std::memcpy(HostPtr(next), saved_next.data(), saved_next.size());
    W32(mgr + 0x24, 3);  // active state = CareerCruise
    W32(mgr + 0x2C, 3);  // next state = CareerCruise (never hijack System Link with SP-only stage jumps)
    if (after > before) {
        G<uint8_t>(mgr + 0x20) = 1;  // mark Career save dirty
        G<uint8_t>(0x557648) = 1;
    }
    W32(kGameRules, saved_rules);
    LOGI("net_menu: RefreshCareerProgression(city=%u, cars=%u) -> active_races %u -> %u", city,
         unsigned(G<uint8_t>(kCareerGarageCount)), before, after);
}

bool IsCareerSession() { return g_session_is_career; }

bool IsLoadingNetworkSession() { return g_loading_net_session; }

void SetPendingCareerRace(uint16_t event_id, uint8_t city, uint8_t opponents) {
    g_pending_career_event_id = event_id;
    g_pending_career_city = city;
    g_pending_career_opponents = opponents;
    g_session_is_career = true;
}

void ClearPendingCareerRace() {
    g_pending_career_event_id = 0;
    g_pending_career_opponents = 0;
}

uint16_t ActiveCareerEventId() { return g_active_career_event_id; }

}  // namespace net_menu

// Xbox Live sign-in status widget on the main menu (thiscall()): hide the defunct "Sign-In Failed" badge.
X86_FUNC(sub_0018CAD0) {
    if (uint32_t list = R32(ctx.ecx + 0x1C0)) {
        if (uint32_t vtbl = R32(list)) ThisCall(ctx, R32(vtbl + 0xB0), list, {1});
    }
    Return(ctx, 0, 0);
}

// ScreenStack::StackContains (0x1612F0, thiscall(uint32_t screen_id), ret 4):
// Screen 0x1E is bypassed in favor of opening 0x20 (MenuNetworkHostJoin) directly, so queries checking
// whether we are inside the Networking menu subtree (0x16352C) check for 0x20 instead.
X86_EXTERN_FUNC(__imp__sub_001612F0);
X86_FUNC(sub_001612F0) {
    if (R32(ctx.esp + 4) == kNetSelectScreenId) {
        W32(ctx.esp + 4, kHostJoinScreenId);
    }
    __imp__sub_001612F0(ctx, base);
}

// ScreenStack::PlayBuildingTransition (0x1614B0, thiscall(uint32_t from_id, uint32_t to_id), ret 8):
// Retail MC3 only plays the Main Menu <-> Networking building camera animation (and switches the Flash
// zone via 0x159B90(4) / 0x159B90(0), which sets Flash "OKforLobby") for 0x14 <-> 0x1E. Map 0x14 <-> 0x20
// onto the exact same single building transition so "Rede" plays ONE clean animation and Lobby works natively.
X86_EXTERN_FUNC(__imp__sub_001614B0);
X86_FUNC(sub_001614B0) {
    const uint32_t from = R32(ctx.esp + 4);
    const uint32_t to = R32(ctx.esp + 8);
    if (from == kMainMenuScreenId && to == kHostJoinScreenId) {
        W32(ctx.esp + 8, kNetSelectScreenId);
    } else if (from == kHostJoinScreenId && to == kMainMenuScreenId) {
        W32(ctx.esp + 4, kNetSelectScreenId);
        W32(kNetMode, 0);
    }
    __imp__sub_001614B0(ctx, base);
}

// ScreenStack::MoveCameraForScreen (0x1634F0, thiscall(uint32_t target_id), ret 4):
// Match retail's 0x14 <-> 0x1E behavior for 0x14 <-> 0x20: skip the intermediate camera sweep so
// sub_001614B0 plays ONE single building transition, and keep sub-screens inside Networking locked to the
// Networking building camera ([all + 0x78]).
X86_EXTERN_FUNC(__imp__sub_001634F0);
X86_FUNC(sub_001634F0) {
    const uint32_t stack = ctx.ecx;
    const uint32_t cur = stack ? R32(stack + menus::kScreenId) : 0u;
    const uint32_t target = R32(ctx.esp + 4);
    if ((cur == kMainMenuScreenId && target == kHostJoinScreenId) ||
        (cur == kHostJoinScreenId && target == kMainMenuScreenId)) {
        Return(ctx, 0, 1);
        return;
    }
    if (stack && cur == kHostJoinScreenId && target != kMainMenuScreenId) {
        W32(stack + menus::kScreenId, kNetSelectScreenId);
        __imp__sub_001634F0(ctx, base);
        W32(stack + menus::kScreenId, kHostJoinScreenId);
        return;
    }
    __imp__sub_001634F0(ctx, base);
}

// ScreenStack::OpenScreen (0x163830, thiscall(uint32_t screen_id), ret 4):
// Clicking "Networking" ("Rede") on the Main Menu requests screen 0x1E (Xbox Live vs System Link selector).
// Redirect 0x1E directly to screen 0x20 (MenuNetworkHostJoin) BEFORE the first camera fly-in starts so the
// building transition animation plays ONCE instead of chaining 0x14 -> 0x1E -> 0x20 (2-3 transitions).
X86_EXTERN_FUNC(__imp__sub_00163830);
X86_FUNC(sub_00163830) {
    const uint32_t target = R32(ctx.esp + 4);
    if (target == kNetSelectScreenId) {
        const uint32_t stack = ctx.ecx;
        const bool popping_back = stack && G<uint8_t>(stack + 0xF2) != 0;
        if (popping_back) {
            W32(ctx.esp + 4, kMainMenuScreenId);
            __imp__sub_00163830(ctx, base);
            return;
        }
        // Perform the exact System Link initialization from MenuNetworkSelect::OnSystemLink (0x1801C0).
        if (const uint32_t flash = R32(menus::kFlash)) G<uint8_t>(flash + 0x44) = 0;
        W32(kNetMode, 1);
        if (const uint32_t net = R32(kNetStack); net && G<uint8_t>(net + 0x9B8) == 0) {
            ThisCall(ctx, kNetInit, net, {});
        }
        UseCareerSaveCar(ctx);
        ctx.ecx = stack;
        W32(ctx.esp + 4, kHostJoinScreenId);
        __imp__sub_00163830(ctx, base);
        if (const uint32_t mgr = R32(kNetManager)) {
            ThisCall(ctx, kNetResetA, mgr, {0});
            ThisCall(ctx, kNetResetB, mgr, {0});
        }
        return;
    }
    __imp__sub_00163830(ctx, base);
}

// ScreenStack::PopScreen (0x163C40, thiscall(uint32_t target_id), ret 4):
// Any caller explicitly popping back to the defunct screen 0x1E returns straight to the Main Menu (0x14).
X86_EXTERN_FUNC(__imp__sub_00163C40);
X86_FUNC(sub_00163C40) {
    if (R32(ctx.esp + 4) == kNetSelectScreenId) {
        W32(ctx.esp + 4, kMainMenuScreenId);
    }
    __imp__sub_00163C40(ctx, base);
}

// MenuNetworkSelect::OnOpen, thiscall(bool show): fallback if anything still opens screen 30 directly.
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
// shared NPCs, street garages, AI bot configs, and Co-op Career work automatically without opening F10 first.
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
    const bool use_career = R32(kNetMode) == 1 && G<uint8_t>(kCareerGarageCount) > 0 &&
                            (IsCareerLobbyOrSession() || G<uint8_t>(kUseArcade) == 0);
    const uint32_t saved_rules = R32(kGameRules);
    if (use_career) {
        W32(kGameRules, 2);
        G<uint8_t>(kUseArcade) = 0;
    }
    __imp__sub_0018BA00(ctx, base);
    if (use_career) W32(kGameRules, saved_rules);
}

// MenuSelectVehicle::FillList (0x18BA50, screen 47): in Co-op Career, lock vehicle selection strictly to the
// player's own unlocked Career garage cars (0x53F810) with all tuning, paint, vinyls, and upgrades intact.
X86_EXTERN_FUNC(__imp__sub_0018BA50);
X86_FUNC(sub_0018BA50) {
    const bool lock_career = IsCareerLobbyOrSession() && G<uint8_t>(kCareerGarageCount) > 0;
    const uint32_t saved_rules = R32(kGameRules);
    if (lock_career) {
        W32(kGameRules, 2);
        UseCareerSaveCar(ctx);
        // Broadcast career flag immediately so guests joining the lobby lock to their own Career garage too.
        if (party::Snapshot().state == party::State::Hosting) {
            const uint32_t edit = R32(kGameConfigEdit);
            const auto rs = CaptureRaceSettings(edit, edit, false);
            party::SetRaceSettings(rs);
        }
    }
    __imp__sub_0018BA50(ctx, base);
    if (lock_career) W32(kGameRules, saved_rules);
}

// CycleVehicle (0x155280, thiscall(bool career_only, int dir, int class_filter, int player_slot, int unused), ret 0x14):
// Called by BOTH Lobby (screen 38, 0x155ED0 hardcodes career_only=0!) and Vehicle Select (screen 47, 0x18BA37).
// In Co-op Career:
// - If the player owns Career garage cars (kCareerGarageCount > 0), force career_only=1 so they ONLY pick their own
//   purchased/tuned Career cars (0x53F810) — never Arcade rentals or unowned cars.
// - If the player has a brand-new save with 0 Career cars (kCareerGarageCount == 0), never block them from playing!
//   Instead restrict selection to Class D starter cars (class_filter = 3) as a fair starter loaner until they drive
//   into the Garage and buy their first real Career car with their starting cash.
X86_EXTERN_FUNC(__imp__sub_00155280);
X86_FUNC(sub_00155280) {
    if (IsCareerLobbyOrSession()) {
        if (G<uint8_t>(kCareerGarageCount) > 0) {
            W32(ctx.esp + 4, 1);  // force career_only = true
            const uint32_t slot = std::min<uint32_t>(R32(ctx.esp + 0x10), 7u);
            G<uint8_t>(kUseArcade + slot) = 0;
        } else {
            W32(ctx.esp + 0x0C, 3);  // Class D starter cars only (0x15368E -> IsClassD && car)
            static bool s_loaner_hint_shown = false;
            if (!s_loaner_hint_shown) {
                s_loaner_hint_shown = true;
                const bool pt = language::Translated();
                party::PostNotice(pt ? "CARRO INICIAL" : "STARTER LOANER",
                                  pt ? "Save novo (0 carros): carro Classe D liberado.\n"
                                       "Visite a Garagem para comprar seu 1o carro."
                                     : "New Career save (0 cars): Class D loaner active.\n"
                                       "Visit the Garage to buy your first car.",
                                  true);
            }
        }
    }
    __imp__sub_00155280(ctx, base);
}

// MenuRaceOptions::FillList (0x1662F0): expose Pedestrians, Traffic Density, AI Opponents (Bots), and Opponent
// Vehicle Class in Multiplayer Custom Options (the original Xbox build hid them whenever kNetMode != 0).
X86_EXTERN_FUNC(__imp__sub_001662F0);
X86_FUNC(sub_001662F0) {
    const uint32_t saved_net = R32(kNetMode);
    if (saved_net != 0) W32(kNetMode, 0);
    __imp__sub_001662F0(ctx, base);
    if (saved_net != 0) W32(kNetMode, saved_net);
}

// MenuRaceOptions::OnAccept (0x166230): capture host-selected traffic, peds, AI opponents, and AI vehicle specs
// immediately so TCP_NODELAY delivers them to guests before the host even clicks Start.
X86_EXTERN_FUNC(__imp__sub_00166230);
X86_FUNC(sub_00166230) {
    __imp__sub_00166230(ctx, base);
    if (R32(kNetMode) != 0) {
        const uint32_t edit = R32(kGameConfigEdit);
        const auto rs = CaptureRaceSettings(edit, edit, false);
        party::SetRaceSettings(rs);
        LOGI("net_menu: race options saved (traffic=%u peds=%u opponents=%u ai_block=%u)", unsigned(rs.traffic),
             unsigned(rs.peds), unsigned(rs.opponents), unsigned(rs.has_ai_block));
    }
}

// PrepareRaceOptions (0x13B390, tail-calls 0x13A480): allow AI opponent vehicle assignment in multiplayer races when
// opponents > 0, and immediately push the assigned AI vehicle block to the party.
X86_EXTERN_FUNC(__imp__sub_0013B390);
X86_FUNC(sub_0013B390) {
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t edit = R32(kGameConfigEdit);
    const bool restore = cfg && edit && G<uint8_t>(cfg + 0x108) != 0 && R32(edit + 0x40) > 0;
    if (restore) G<uint8_t>(cfg + 0x108) = 0;
    __imp__sub_0013B390(ctx, base);
    if (restore) G<uint8_t>(cfg + 0x108) = 1;
    if (R32(kNetMode) != 0 && edit) {
        const auto rs = CaptureRaceSettings(edit, edit, false);
        party::SetRaceSettings(rs);
    }
}

// CopyNetworkRaceConfig (0x269080): the retail Xbox build zeroes AI opponents (+0x10D and +0x40) on network race
// launch. Preserve the host's selected traffic, peds, AI opponent count, and full AI vehicle block, bump launch_seq,
// arm the synchronized start barrier for races, and flush immediately over TCP_NODELAY.
X86_EXTERN_FUNC(__imp__sub_00269080);
X86_FUNC(sub_00269080) {
    __imp__sub_00269080(ctx, base);
    const uint32_t src = R32(kGameConfig);
    const uint32_t dst = R32(kGameConfigNext);
    const uint32_t edit = R32(kGameConfigEdit);
    if (!src || !dst) return;

    const auto rs = CaptureRaceSettings(src, edit, true);
    party::SetRaceSettings(rs);
    W32(dst + 0x0C, rs.traffic);
    W32(dst + 0x10, rs.peds);
    W32(dst + 0x40, rs.opponents);
    G<uint8_t>(dst + 0x10B) = rs.traffic != 0 ? 1 : 0;
    G<uint8_t>(dst + 0x10C) = rs.peds != 0 ? 1 : 0;
    G<uint8_t>(dst + 0x10D) = rs.opponents > 0 ? 1 : 0;
    if (rs.opponents > 0 && rs.has_ai_block) {
        std::memcpy(HostPtr(dst + kAiVehBlockOff), rs.ai_vehicle_block.data(), party::kAiVehicleBlockSize);
    }

    const bool is_race = rs.mode != 0 && rs.mode != 1;
    if (is_race && party::Active()) {
        party::BeginRaceBarrier(rs.launch_seq);
    }
    LOGI("net_menu: launching network %s (seq=%u, mode=%u, career=%u, traffic=%u, peds=%u, opponents=%u)",
         is_race ? "race" : "open-city", rs.launch_seq, unsigned(rs.mode), unsigned(rs.is_career), unsigned(rs.traffic),
         unsigned(rs.peds), unsigned(rs.opponents));
}

// RaceMode Factory (0x1C11E0, thiscall(), ret 0): runs right before RaceManager::LoadRace (0x1C13E0).
// When entering Multiplayer Career open world (System Link Cruise mode 0 with co-op features active), upgrade
// [cfg + 0x18] from 0 (plain CruiseMode) to 1 (genuine CareerCruiseMode 0x1D6D70) and set kGameRules = 2 so
// native street race beacons, tournaments, roaming Hookmen rivals, and Career maps instantiate cleanly.
X86_EXTERN_FUNC(__imp__sub_001C11E0);
X86_FUNC(sub_001C11E0) {
    const uint32_t cfg = R32(kGameConfig);
    const bool is_net = cfg && G<uint8_t>(cfg + 0x108) != 0;
    if (is_net) {
        const uint32_t mode = R32(cfg + 0x18);
        if ((mode == 0 || mode == 1) && party::GetOptions().shared_npcs && R32(kCareerMgr) != 0) {
            // Genuine CareerCruiseMode! Initialize CareerMgr for this city without clobbering network fields.
            W32(cfg + 0x18, 1);
            W32(kGameRules, 2);
            g_session_is_career = true;
            g_active_career_event_id = 0;

            const uint32_t city = R32(cfg);
            if (city < 4) {
                net_menu::RefreshCareerProgression(ctx, city);
            }
            LOGI("net_menu: constructing native CareerCruiseMode (mode=1, rules=2, city=%u) for Co-op Career", city);
        } else if (g_pending_career_event_id != 0) {
            // Launching a Career race/tournament/Hookman inside Multiplayer Career.
            W32(kGameRules, 2);
            g_session_is_career = true;
            g_active_career_event_id = g_pending_career_event_id;
            LOGI("net_menu: constructing Co-op Career Race (mode=%u, event=%u)", mode,
                 unsigned(g_active_career_event_id));
        } else {
            // Pure Arcade System Link mode (Circuit, Ordered, Unordered, CTF, Paint, Tag, etc.).
            W32(kGameRules, 1);
            g_session_is_career = false;
            g_active_career_event_id = 0;
        }
    } else {
        g_session_is_career = false;
        g_active_career_event_id = 0;
    }
    __imp__sub_001C11E0(ctx, base);
}

// RaceManager::LoadRace (0x1C13E0): apply party-synced traffic, peds, AI opponents, and exact AI vehicle specs
// on both host and guests. Wait briefly on guests if the host's TCP_NODELAY RaceSettings packet is still in flight,
// load the AI road graph (0x5587E0), and temporarily clear IsNetworkGame (+0x108) so all native AI arrays
// (0x1D239C / 0x1D3A5A / 0x1D2F60 / 0x1CADB0 / 0x1D39D7) and CareerCruiseMode (mode 1) populate cleanly.
X86_EXTERN_FUNC(__imp__sub_001C13E0);
X86_FUNC(sub_001C13E0) {
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t mode = cfg ? R32(cfg + 0x18) : 0;
    const bool is_net = cfg && G<uint8_t>(cfg + 0x108) != 0;
    const bool net_open_city = is_net && (mode == 0 || mode == 1);
    const bool net_race = is_net && !net_open_city && mode != 0xA && mode != 0xF;

    if (net_open_city || net_race) {
        party::RaceSettings rs = party::GetRaceSettings();
        const party::Room room = party::Snapshot();

        // On guests entering a network race, wait briefly (up to 350ms) for the host's freshly bumped launch_seq
        // over TCP_NODELAY so System Link's UDP start packet never outraces the AI bot config packet.
        if (net_race && room.state == party::State::Joined && rs.launch_seq == g_last_guest_launch_seq) {
            using namespace std::chrono;
            const auto deadline = steady_clock::now() + 350ms;
            while (steady_clock::now() < deadline) {
                rs = party::GetRaceSettings();
                if (rs.launch_seq != g_last_guest_launch_seq) break;
                std::this_thread::sleep_for(5ms);
            }
        }
        if (room.state == party::State::Joined) g_last_guest_launch_seq = rs.launch_seq;

        // Keep session career flag aligned with host launch config on guests too.
        if (net_race) {
            if (rs.is_career != 0 || g_pending_career_event_id != 0) {
                g_session_is_career = true;
                g_active_career_event_id = rs.career_event_id ? rs.career_event_id : g_pending_career_event_id;
                W32(kGameRules, 2);
            } else {
                g_session_is_career = false;
                g_active_career_event_id = 0;
                W32(kGameRules, 1);
            }
        }

        if (net_open_city) {
            // In CareerCruiseMode (mode == 1), enable traffic, peds, AND roaming Hookmen AI rivals (+0x10D = 1)!
            W32(cfg + 0x0C, rs.traffic ? rs.traffic : 4u);
            W32(cfg + 0x10, 4u);
            G<uint8_t>(cfg + 0x10B) = 1;
            G<uint8_t>(cfg + 0x10C) = 1;
            G<uint8_t>(cfg + 0x10D) = (mode == 1) ? 1 : 0;
            W32(cfg + 0x40, (mode == 1) ? 3u : 0u);
            net_menu::EnsureAiRoadGraph(ctx);
            if (mode == 1) {
                // Temporarily clear isNetworkGame during CareerCruiseMode LoadRace so Hookmen and beacons load cleanly.
                G<uint8_t>(cfg + 0x108) = 0;
                LOGI("net_menu: loading Co-op Career open world (city=%u, traffic=%u, Hookmen enabled)", R32(cfg),
                     R32(cfg + 0x0C));
            }
        } else if (net_race) {
            W32(cfg + 0x0C, rs.traffic);
            W32(cfg + 0x10, rs.peds);
            G<uint8_t>(cfg + 0x10B) = rs.traffic != 0 ? 1 : 0;
            G<uint8_t>(cfg + 0x10C) = rs.peds != 0 ? 1 : 0;

            // For Career races, keep the event's native AI opponent count if host didn't override it.
            uint32_t eff_opponents = rs.opponents;
            if (g_session_is_career && R32(cfg + 0x40) > eff_opponents) eff_opponents = R32(cfg + 0x40);
            W32(cfg + 0x40, eff_opponents);
            G<uint8_t>(cfg + 0x10D) = eff_opponents > 0 ? 1 : 0;

            if (eff_opponents > 0) {
                if (rs.has_ai_block && !g_session_is_career) {
                    std::memcpy(HostPtr(cfg + kAiVehBlockOff), rs.ai_vehicle_block.data(), party::kAiVehicleBlockSize);
                } else if (!HasValidAiVehicleBlock(cfg)) {
                    // Populate safe valid vehicle IDs for all 8 AI slots so 0x1CADB0 never sees uninitialized slots.
                    ThisCall(ctx, kSetAllAiVeh, cfg, {0});
                }
            }
            if (rs.traffic != 0 || eff_opponents > 0) net_menu::EnsureAiRoadGraph(ctx);

            G<uint8_t>(cfg + 0x108) = 0;
            LOGI("net_menu: loading multiplayer %s race (seq=%u, traffic=%u, peds=%u, opponents=%u, ai_block=%u)",
                 g_session_is_career ? "Career" : "Arcade", rs.launch_seq, unsigned(rs.traffic), unsigned(rs.peds),
                 eff_opponents, unsigned(rs.has_ai_block));
        }
    }

    g_loading_net_session = is_net;
    __imp__sub_001C13E0(ctx, base);
    g_loading_net_session = false;

    if (is_net && cfg) G<uint8_t>(cfg + 0x108) = 1;
    g_pending_career_event_id = 0;
    g_pending_career_opponents = 0;
}
