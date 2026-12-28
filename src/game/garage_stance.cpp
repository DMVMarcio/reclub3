// Native Garage Visual Shop ("Funilaria -> Rodas") integration for Camber & Wheel Spacing.
// Injects a real native item into Flash's WheelUpgradesNames / WheelUpgradesStatus / WheelUpgradesPrice arrays
// inside vs_vp_<car>.swf (reusing the game's native "Rims" wheel icon on the curved Garage carousel), overrides
// its displayed title to "CAMBAGEM" / "STANCE", and opens the native Stance sliders when selected.
// Motorcycles are skipped automatically so Stance only ever appears on 4-wheeled cars.
#include <algorithm>
#include <cstring>
#include <string>

#include "common/language.h"
#include "common/stance.h"
#include "core/log.h"
#include "game/menus.h"
#include "menu/stance_panel.h"
#include "xdk/hle.h"

using namespace kernel;
using menus::ThisCall;

namespace {

constexpr uint32_t kFlashFindVar = 0x00064060;    // thiscall(name_va) on swf -> var_ptr
constexpr uint32_t kFlashValToInt = 0x00063C80;   // thiscall() on FlashVal -> int
constexpr uint32_t kFlashSetStr = 0x001395E0;     // thiscall(name_va, str_va) on flash_wrapper
constexpr uint32_t kFlashLenStr = 0x0044C498;     // static "length" in default.xbe
constexpr uint32_t kFlashIdxTable = 0x0044C4C0;   // static ["0","1","2","3","4",...] table (4-byte stride)
constexpr uint32_t kStaticRimsStr = 0x0045B6B4;   // static "Rims" in default.xbe (reuses native wheel icon!)
constexpr uint32_t kStaticEmptyStr = 0x0045B6B8;  // null terminator of "Rims" (static "")
constexpr uint32_t kStaticNamesVar = 0x0045B09C;  // static "Names" in default.xbe (cyan banner text)

uint32_t g_injected_swf = 0;
std::string g_injected_veh;
int g_injected_idx = -1;
std::string g_last_menu;
int g_last_sel = -1;
int g_last_sel2 = -1;

struct FlashGlobalsGuard {
    uint32_t swf = 0;
    explicit FlashGlobalsGuard(uint32_t s) : swf(s) {
        W32(0x5014D0, swf + 0x10);
        W32(0x5014D8, swf + 0x1C);
        W32(0x5014D4, swf + 0x28);
        W32(0x501410, swf + 0x34);
        W32(0x501420, R32(swf + 0x40));
        W32(0x50142C, R32(swf + 0x44));
    }
    ~FlashGlobalsGuard() {
        W32(0x5014D0, 0);
        W32(0x5014D8, 0);
        W32(0x5014D4, 0);
        W32(0x501410, 0);
        W32(0x501420, 0);
        W32(0x50142C, 0);
    }
};

// Appends a static guest string VA to a Flash Array inside `swf`, returning the new element's 0-based index (or -1).
// If `skip_if_last_eq` is non-null and the last element already matches it, returns the existing last index instead.
int AppendFlashArrayString(X86Context& ctx, uint32_t swf, const char* array_name, uint32_t value_str_va,
                           const char* skip_if_last_eq = nullptr) {
    const uint32_t saved_esp = ctx.esp;
    // CallGuest/ThisCall grows downward from ctx.esp, so lower ctx.esp first to protect scratch buffers.
    const uint32_t scratch = (saved_esp - 96u) & ~15u;
    ctx.esp = scratch - 16u;

    const uint32_t name_va = scratch;
    const uint32_t val_va = scratch + 48u;
    const size_t nlen = std::strlen(array_name);
    if (nlen >= 44) {
        ctx.esp = saved_esp;
        return -1;
    }
    std::memcpy(HostPtr(name_va), array_name, nlen + 1);

    const uint32_t var_ptr = ThisCall(ctx, kFlashFindVar, swf, {name_va});
    if (!var_ptr) {
        ctx.esp = saved_esp;
        return -1;
    }
    const uint32_t arr = R32(var_ptr);
    if (!arr) {
        ctx.esp = saved_esp;
        return -1;
    }
    const uint32_t vt = R32(arr);
    if (!vt) {
        ctx.esp = saved_esp;
        return -1;
    }
    const uint32_t get_member = R32(vt + 0x20);
    const uint32_t set_member = R32(vt + 0x24);
    if (!get_member || !set_member) {
        ctx.esp = saved_esp;
        return -1;
    }

    int len = -1;
    {
        FlashGlobalsGuard guard(swf);
        W32(val_va + 0, 0);
        W32(val_va + 4, 7);  // undefined
        ThisCall(ctx, get_member, arr, {kFlashLenStr, val_va});
        len = int(ThisCall(ctx, kFlashValToInt, val_va, {}));
        if (len > 0 && len < 16) {
            if (skip_if_last_eq) {
                W32(val_va + 0, 0);
                W32(val_va + 4, 7);
                const uint32_t last_key = kFlashIdxTable + uint32_t(len - 1) * 4u;
                ThisCall(ctx, get_member, arr, {last_key, val_va});
                const uint32_t t = R32(val_va + 4);
                if ((t == 0 || t == 1) && ReadCString(R32(val_va + 0), 40) == skip_if_last_eq) {
                    ctx.esp = saved_esp;
                    return len - 1;
                }
            }

            W32(val_va + 0, value_str_va);
            W32(val_va + 4, 1);  // string type
            const uint32_t key_va = kFlashIdxTable + uint32_t(len) * 4u;
            ThisCall(ctx, set_member, arr, {key_va, val_va});

            // Verify length grew; if the AS array didn't auto-bump length, bump it explicitly as int (type 3).
            W32(val_va + 0, 0);
            W32(val_va + 4, 7);
            ThisCall(ctx, get_member, arr, {kFlashLenStr, val_va});
            const int new_len = int(ThisCall(ctx, kFlashValToInt, val_va, {}));
            if (new_len <= len) {
                W32(val_va + 0, uint32_t(len + 1));
                W32(val_va + 4, 3);  // integer type (sub_00063C80 case 3)
                ThisCall(ctx, set_member, arr, {kFlashLenStr, val_va});
            }
        } else {
            len = -1;
        }
    }

    ctx.esp = saved_esp;
    return len;
}

void TryInjectWheelsStance(X86Context& ctx, uint32_t swf, const std::string& veh) {
    if (!swf || (swf == g_injected_swf && veh == g_injected_veh)) return;
    if (!stance::CurrentIsCar()) return;

    const int idx = AppendFlashArrayString(ctx, swf, "WheelUpgradesNames", kStaticRimsStr, "Rims");
    if (idx < 0) return;

    AppendFlashArrayString(ctx, swf, "WheelUpgradesStatus", kStaticEmptyStr);
    AppendFlashArrayString(ctx, swf, "WheelUpgradesPrice", kStaticEmptyStr);
    g_injected_swf = swf;
    g_injected_veh = veh;
    g_injected_idx = idx;
    LOGI("garage_stance: injected native Camber & Spacing item at WheelUpgradesNames[%d] (swf=%08X veh=%s)", idx, swf,
         veh.c_str());
}

void UpdateNativeBanner(X86Context& ctx, uint32_t garage, uint32_t flash_wrap, const char* text) {
    // sub_00064350 stores the raw string pointer without copying it, so write into the game's
    // persistent 200-byte Names buffer at garage + 0x1D (same buffer sub_0014CBF0 passes).
    constexpr uint32_t kNamesBuf = 0x1D;
    const uint32_t txt_va = garage + kNamesBuf;
    const size_t tlen = std::min<size_t>(std::strlen(text), 63);
    std::memcpy(HostPtr(txt_va), text, tlen);
    G<uint8_t>(txt_va + uint32_t(tlen)) = 0;
    ThisCall(ctx, kFlashSetStr, flash_wrap, {kStaticNamesVar, txt_va});
}

}  // namespace

// Garage per-frame update (0x00152420), thiscall(), ret 0.
// Runs every frame across toplevel_x.swf and all shop SWFs (including vs_vp_<car>.swf for Funilaria -> Rodas).
X86_EXTERN_FUNC(__imp__sub_00152420);
X86_FUNC(sub_00152420) {
    const uint32_t garage = ctx.ecx;
    __imp__sub_00152420(ctx, base);

    if (!garage || !menus::InGarage()) {
        stance_panel::SetNativeSlotFocused(false);
        g_injected_swf = 0;
        g_injected_veh.clear();
        g_injected_idx = -1;
        return;
    }

    // Track exact current vehicle name (e.g. "vp_skyline_02") for per-car stance persistence.
    const std::string veh = ReadCString(garage + 0x7C4, 48);
    if (veh.rfind("vp_", 0) == 0) stance::SetCurrentVehicle(veh);

    const uint32_t flash_wrap = R32(garage + 0x18);
    const uint32_t swf = flash_wrap ? R32(flash_wrap + 0x08) : 0;
    if (swf != g_injected_swf || veh != g_injected_veh) {
        g_injected_swf = 0;
        g_injected_veh.clear();
        g_injected_idx = -1;
        TryInjectWheelsStance(ctx, swf, veh);
    }

    const uint8_t state = G<uint8_t>(garage + 0x774);
    const std::string cur_menu = ReadCString(garage + 0x1F0, 48);
    const uint32_t depth = R32(garage + 0x448);
    const int sel0 = int(R32(garage + 0x474));
    const int sel1 = int(R32(garage + 0x48C));
    const int sel2 = int(R32(garage + 0x490));
    if (cur_menu != g_last_menu || sel1 != g_last_sel || sel2 != g_last_sel2) {
        LOGI("garage_stance: state=%u menu='%s' depth=%u sel0=%d sel1=%d sel2=%d injected=%d car=%s names='%s'", state,
             cur_menu.c_str(), depth, sel0, sel1, sel2, g_injected_idx, veh.c_str(),
             ReadCString(garage + 0x1D, 48).c_str());
        g_last_menu = cur_menu;
        g_last_sel = sel1;
        g_last_sel2 = sel2;
    }

    // Inside Funilaria -> Rodas (state==1, depth==1), sel2 is the 1-based carousel index.
    // Our injected 5th slot sits at index g_injected_idx (4), so Flash reports sel2 == g_injected_idx + 1 (5).
    const bool on_stance_slot =
        (state == 1) && (depth == 1) && g_injected_idx >= 0 && stance::CurrentIsCar() && (sel2 == g_injected_idx + 1);
    stance_panel::SetNativeSlotFocused(on_stance_slot);

    if (on_stance_slot && flash_wrap) {
        UpdateNativeBanner(ctx, garage, flash_wrap,
                           language::g_setting == 9 ? "Cambagem e Espa\xC3\xA7o" : "Camber & Spacing");
    }
}
