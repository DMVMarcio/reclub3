// Native Garage Visual Shop ("Funilaria -> Rodas") integration for Camber & Wheel Spacing.
// Zero custom overlays / zero ImGui: everything runs inside the game's own Flash UI (vs_vp_<car>.swf).
//
// Navigation (4-wheeled cars only; motorcycles are untouched):
//   depth 1 (WheelUpgradesNames): appends two native slots after the car's own entries:
//     - "Cambagem" / "Camber"  (reuses "Front-Rear Dimensions" icon & native transition into depth 2)
//     - "Espacamento" / "Spacing" (reuses "Rear Dimensions" icon & native transition into depth 2)
//   depth 2 (WheelDimensionNames): temporarily swaps to 3 native axle slots (all routed via "Tire Width"
//     so every car with Stock suspension and $0 can open them cleanly without lock warnings):
//     - Dianteira e Traseira / Front & Rear
//     - Dianteira / Front
//     - Traseira / Rear
//   depth 3 (TiresWidthNames): temporarily swaps to stepped native width icons (tw_195..tw_355) representing
//     the camber angles (-15..+5 deg, 1 deg step) or spacing offsets (-8..+15 cm, 1 cm step). Scrolling previews
//     the car live (right-stick camera orbit stays native); A confirms and saves to stance.toml; B reverts preview.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "common/language.h"
#include "common/stance.h"
#include "core/log.h"
#include "game/menus.h"
#include "xdk/hle.h"

using namespace kernel;
using menus::ThisCall;

namespace {

constexpr uint32_t kFlashFindVar = 0x00064060;   // thiscall(name_va) on swf -> var_ptr
constexpr uint32_t kFlashValToInt = 0x00063C80;  // thiscall() on FlashVal -> int
constexpr uint32_t kFlashSetInt = 0x00139520;    // thiscall(name_va, int_val) on flash_wrapper
constexpr uint32_t kFlashSetStr = 0x001395E0;    // thiscall(name_va, str_va) on flash_wrapper
constexpr uint32_t kFlashLenStr = 0x0044C498;    // static "length" in default.xbe
constexpr uint32_t kFlashIdxTable = 0x0044C4C0;  // static ["0","1","2",...] table (4-byte stride)

constexpr uint32_t kStaticFrontRearDim = 0x0045B69C;  // "Front-Rear Dimensions"
constexpr uint32_t kStaticTireWidth = 0x0045B650;     // "Tire Width"
constexpr uint32_t kStaticEmptyStr = 0x0045B6B8;      // ""
constexpr uint32_t kStaticStatusOne = 0x0044C4C4;     // "1" (unlocked/selectable status in Flash)

constexpr uint32_t kStaticNamesVar = 0x0045B09C;   // "Names" (cyan banner)
constexpr uint32_t kStaticDescVar = 0x0045A1D4;    // "Description" (description box)
constexpr uint32_t kStaticLevel2Var = 0x0045B030;  // "namesLevel2" (breadcrumb level 2)
constexpr uint32_t kStaticLevel3Var = 0x0045B024;  // "namesLevel3" (breadcrumb level 3)
constexpr uint32_t kStaticLevel4Var = 0x0045B018;  // "namesLevel4" (breadcrumb level 4)
constexpr uint32_t kStaticSelected4 = 0x004599BC;  // "selected4" (depth 3 index, 1-based)

// Persistent guest string buffers inside the Garage object (sub_0014CBF0 / sub_00148A08).
constexpr uint32_t kNamesBuf = 0x1D;    // 200 bytes
constexpr uint32_t kLevel2Buf = 0x2F4;  // 60 bytes
constexpr uint32_t kLevel3Buf = 0x330;  // 60 bytes
constexpr uint32_t kLevel4Buf = 0x36C;  // 60 bytes
constexpr uint32_t kDescBuf = 0xD1F;    // 250 bytes

// Value steps for depth 3 carousels (kept well inside kFlashIdxTable range).
constexpr int kCamberMinDeg = -15;
constexpr int kCamberMaxDeg = 5;
constexpr int kCamberCount = kCamberMaxDeg - kCamberMinDeg + 1;  // 21 steps: -15..+5 deg

constexpr int kSpacingMinCm = -8;
constexpr int kSpacingMaxCm = 15;
constexpr int kSpacingCount = kSpacingMaxCm - kSpacingMinCm + 1;  // 24 steps: -8..+15 cm

enum class Mode { None, Camber, Spacing };
enum class Axle { Both, Front, Rear };

struct FlashVal {
    uint32_t value = 0;
    uint32_t type = 7;  // undefined
};

struct ArrayBackup {
    bool valid = false;
    uint32_t swf = 0;
    std::string name;
    std::vector<FlashVal> items;
};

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

// State
uint32_t g_injected_swf = 0;
std::string g_injected_veh;
int g_camber_idx = -1;
int g_spacing_idx = -1;

Mode g_mode = Mode::None;
Axle g_axle = Axle::Both;
uint32_t g_prev_depth = 0;
int g_prev_sel2 = -1;
int g_prev_sel3 = -1;
int g_prev_sel4 = -1;
bool g_preview_active = false;
bool g_committed_in_depth3 = false;
stance::Tuning g_backup_tuning{};

ArrayBackup g_bak_wd_names, g_bak_wd_status, g_bak_wd_price;
ArrayBackup g_bak_d3_names, g_bak_d3_status, g_bak_d3_price;
std::vector<uint32_t> g_d3_icon_ptrs;  // original icon string VAs (smallest -> largest)

// The menu's texts, in the order of language::Column. The numbers of a line come in the same order in all of them
using Text = const char* const[language::kColumns];
constexpr Text kCamberName = {"Camber", "Caída", "Carrossage", "Sturz", "Campanatura", "Cambagem"};
constexpr Text kSpacingName = {"Spacing", "Separación", "Écartement", "Spurweite", "Carreggiata", "Espaçamento"};
constexpr Text kFrontName = {"Front", "Delanteras", "Avant", "Vorne", "Anteriori", "Dianteira"};
constexpr Text kRearName = {"Rear", "Traseras", "Arrière", "Hinten", "Posteriori", "Traseira"};
constexpr Text kBothName = {"Front & Rear",     "Delanteras y traseras",  "Avant et arrière",
                            "Vorne und hinten", "Anteriori e posteriori", "Dianteira e Traseira"};
constexpr Text kStockName = {"Stock", "De serie", "Origine", "Serie", "Di serie", "Padrão"};
constexpr Text kCamberHelp = {
    "Adjust wheel camber angle. Current: F %.1f / R %.1f deg", "Inclinación de las ruedas. Actual: D %.1f / T %.1f deg",
    "Inclinaison des roues. Actuel : AV %.1f / AR %.1f deg",   "Neigung der Räder. Aktuell: V %.1f / H %.1f deg",
    "Inclinazione delle ruote. Attuale: A %.1f / P %.1f deg",  "Inclinação das rodas. Atual: D %.1f / T %.1f deg"};
constexpr Text kSpacingHelp = {"Adjust lateral wheel spacing. Current: F %+.0f / R %+.0f cm",
                               "Distancia lateral de las ruedas. Actual: D %+.0f / T %+.0f cm",
                               "Distance latérale des roues. Actuel : AV %+.0f / AR %+.0f cm",
                               "Seitlicher Abstand der Räder. Aktuell: V %+.0f / H %+.0f cm",
                               "Distanza laterale delle ruote. Attuale: A %+.0f / P %+.0f cm",
                               "Distância lateral das rodas. Atual: D %+.0f / T %+.0f cm"};
constexpr Text kCamberNow = {
    "Current: Front %.1f deg / Rear %.1f deg",           "Actual: Delanteras %.1f deg / Traseras %.1f deg",
    "Actuel : Avant %.1f deg / Arrière %.1f deg",        "Aktuell: Vorne %.1f deg / Hinten %.1f deg",
    "Attuale: Anteriori %.1f deg / Posteriori %.1f deg", "Atual: Dianteira %.1f deg / Traseira %.1f deg"};
constexpr Text kSpacingNow = {
    "Current: Front %+.0f cm / Rear %+.0f cm",           "Actual: Delanteras %+.0f cm / Traseras %+.0f cm",
    "Actuel : Avant %+.0f cm / Arrière %+.0f cm",        "Aktuell: Vorne %+.0f cm / Hinten %+.0f cm",
    "Attuale: Anteriori %+.0f cm / Posteriori %+.0f cm", "Atual: Dianteira %+.0f cm / Traseira %+.0f cm"};
constexpr Text kChoose = {"A confirm, B cancel.",       "A confirma, B cancela.", "A confirmer, B annuler.",
                          "A bestätigen, B abbrechen.", "A conferma, B annulla.", "A confirma, B cancela."};

const char* Said(const Text& text) { return text[language::Column(language::Get())]; }

bool IsWheelsMenu(uint32_t garage) { return garage && ReadCString(garage + 0x1C8, 48) == "Wheels"; }

bool LookupArray(X86Context& ctx, uint32_t swf, const char* array_name, uint32_t& out_arr, uint32_t& out_get,
                 uint32_t& out_set, uint32_t scratch) {
    const size_t nlen = std::strlen(array_name);
    if (nlen >= 44) return false;
    std::memcpy(HostPtr(scratch), array_name, nlen + 1);
    const uint32_t var_ptr = ThisCall(ctx, kFlashFindVar, swf, {scratch});
    if (!var_ptr) return false;
    const uint32_t arr = R32(var_ptr);
    if (!arr) return false;
    const uint32_t vt = R32(arr);
    if (!vt) return false;
    out_arr = arr;
    out_get = R32(vt + 0x20);
    out_set = R32(vt + 0x24);
    return out_get && out_set;
}

int AppendFlashArrayString(X86Context& ctx, uint32_t swf, const char* array_name, uint32_t value_str_va,
                           int skip_if_len_at_least = -1) {
    const uint32_t saved_esp = ctx.esp;
    const uint32_t scratch = (saved_esp - 96u) & ~15u;
    ctx.esp = scratch - 16u;

    uint32_t arr = 0, get_member = 0, set_member = 0;
    if (!LookupArray(ctx, swf, array_name, arr, get_member, set_member, scratch)) {
        ctx.esp = saved_esp;
        return -1;
    }

    const uint32_t val_va = scratch + 48u;
    int idx = -1;
    {
        FlashGlobalsGuard guard(swf);
        W32(val_va + 0, 0);
        W32(val_va + 4, 7);
        ThisCall(ctx, get_member, arr, {kFlashLenStr, val_va});
        const int len = int(ThisCall(ctx, kFlashValToInt, val_va, {}));
        if (len > 0 && len < 32) {
            if (skip_if_len_at_least > 0 && len >= skip_if_len_at_least) {
                ctx.esp = saved_esp;
                return len - 1;
            }
            W32(val_va + 0, value_str_va);
            W32(val_va + 4, 1);  // string
            ThisCall(ctx, set_member, arr, {kFlashIdxTable + uint32_t(len) * 4u, val_va});

            W32(val_va + 0, 0);
            W32(val_va + 4, 7);
            ThisCall(ctx, get_member, arr, {kFlashLenStr, val_va});
            const int new_len = int(ThisCall(ctx, kFlashValToInt, val_va, {}));
            if (new_len <= len) {
                W32(val_va + 0, uint32_t(len + 1));
                W32(val_va + 4, 3);  // integer
                ThisCall(ctx, set_member, arr, {kFlashLenStr, val_va});
            }
            idx = len;
        }
    }

    ctx.esp = saved_esp;
    return idx;
}

bool BackupFlashArray(X86Context& ctx, uint32_t swf, const char* array_name, ArrayBackup& bak) {
    if (bak.valid && bak.swf == swf && bak.name == array_name) return true;
    const uint32_t saved_esp = ctx.esp;
    const uint32_t scratch = (saved_esp - 96u) & ~15u;
    ctx.esp = scratch - 16u;

    uint32_t arr = 0, get_member = 0, set_member = 0;
    if (!LookupArray(ctx, swf, array_name, arr, get_member, set_member, scratch)) {
        ctx.esp = saved_esp;
        return false;
    }

    const uint32_t val_va = scratch + 48u;
    bak.items.clear();
    bak.valid = false;
    {
        FlashGlobalsGuard guard(swf);
        W32(val_va + 0, 0);
        W32(val_va + 4, 7);
        ThisCall(ctx, get_member, arr, {kFlashLenStr, val_va});
        const int len = int(ThisCall(ctx, kFlashValToInt, val_va, {}));
        if (len >= 0 && len < 64) {
            bak.items.reserve(size_t(len));
            for (int i = 0; i < len; ++i) {
                W32(val_va + 0, 0);
                W32(val_va + 4, 7);
                ThisCall(ctx, get_member, arr, {kFlashIdxTable + uint32_t(i) * 4u, val_va});
                bak.items.push_back({R32(val_va + 0), R32(val_va + 4)});
            }
            bak.swf = swf;
            bak.name = array_name;
            bak.valid = true;
        }
    }

    ctx.esp = saved_esp;
    return bak.valid;
}

void RestoreFlashArray(X86Context& ctx, uint32_t swf, ArrayBackup& bak) {
    if (!bak.valid) return;
    if (!swf || swf != bak.swf) {
        bak = {};
        return;
    }
    const uint32_t saved_esp = ctx.esp;
    const uint32_t scratch = (saved_esp - 96u) & ~15u;
    ctx.esp = scratch - 16u;

    uint32_t arr = 0, get_member = 0, set_member = 0;
    if (LookupArray(ctx, swf, bak.name.c_str(), arr, get_member, set_member, scratch)) {
        const uint32_t val_va = scratch + 48u;
        FlashGlobalsGuard guard(swf);
        for (size_t i = 0; i < bak.items.size(); ++i) {
            W32(val_va + 0, bak.items[i].value);
            W32(val_va + 4, bak.items[i].type);
            ThisCall(ctx, set_member, arr, {kFlashIdxTable + uint32_t(i) * 4u, val_va});
        }
        W32(val_va + 0, uint32_t(bak.items.size()));
        W32(val_va + 4, 3);
        ThisCall(ctx, set_member, arr, {kFlashLenStr, val_va});
    }

    ctx.esp = saved_esp;
    bak = {};
}

void WriteFlashArrayStrings(X86Context& ctx, uint32_t swf, const char* array_name, const std::vector<uint32_t>& ptrs) {
    const uint32_t saved_esp = ctx.esp;
    const uint32_t scratch = (saved_esp - 96u) & ~15u;
    ctx.esp = scratch - 16u;

    uint32_t arr = 0, get_member = 0, set_member = 0;
    if (LookupArray(ctx, swf, array_name, arr, get_member, set_member, scratch)) {
        const uint32_t val_va = scratch + 48u;
        FlashGlobalsGuard guard(swf);
        for (size_t i = 0; i < ptrs.size(); ++i) {
            W32(val_va + 0, ptrs[i]);
            W32(val_va + 4, 1);  // string
            ThisCall(ctx, set_member, arr, {kFlashIdxTable + uint32_t(i) * 4u, val_va});
        }
        W32(val_va + 0, uint32_t(ptrs.size()));
        W32(val_va + 4, 3);  // integer
        ThisCall(ctx, set_member, arr, {kFlashLenStr, val_va});
    }

    ctx.esp = saved_esp;
}

void SetPersistentFlashStr(X86Context& ctx, uint32_t garage, uint32_t flash_wrap, uint32_t var_name_va,
                           uint32_t buf_off, size_t buf_cap, const char* text) {
    if (!garage || !flash_wrap || !text) return;
    const uint32_t dst_va = garage + buf_off;
    const size_t n = std::min<size_t>(std::strlen(text), buf_cap - 1);
    std::memcpy(HostPtr(dst_va), text, n);
    G<uint8_t>(dst_va + uint32_t(n)) = 0;
    ThisCall(ctx, kFlashSetStr, flash_wrap, {var_name_va, dst_va});
}

void RestoreDepth2Arrays(X86Context& ctx, uint32_t swf) {
    RestoreFlashArray(ctx, swf, g_bak_wd_names);
    RestoreFlashArray(ctx, swf, g_bak_wd_status);
    RestoreFlashArray(ctx, swf, g_bak_wd_price);
}

void RestoreDepth3Arrays(X86Context& ctx, uint32_t swf) {
    RestoreFlashArray(ctx, swf, g_bak_d3_names);
    RestoreFlashArray(ctx, swf, g_bak_d3_status);
    RestoreFlashArray(ctx, swf, g_bak_d3_price);
    g_d3_icon_ptrs.clear();
}

void ResetAllState(X86Context& ctx, uint32_t swf) {
    if (g_preview_active && !g_committed_in_depth3) {
        stance::SetCurrent(g_backup_tuning, /*persist=*/false);
    }
    g_preview_active = false;
    g_committed_in_depth3 = false;
    RestoreDepth3Arrays(ctx, swf);
    RestoreDepth2Arrays(ctx, swf);
    g_mode = Mode::None;
    g_axle = Axle::Both;
    g_prev_depth = 0;
    g_prev_sel2 = -1;
    g_prev_sel3 = -1;
    g_prev_sel4 = -1;
}

void TryInjectWheelsStance(X86Context& ctx, uint32_t swf, const std::string& veh) {
    if (!swf || (swf == g_injected_swf && veh == g_injected_veh)) return;
    if (!stance::CurrentIsCar()) return;

    // Count existing entries so we only ever append once per loaded SWF.
    const uint32_t saved_esp = ctx.esp;
    const uint32_t scratch = (saved_esp - 96u) & ~15u;
    ctx.esp = scratch - 16u;
    uint32_t arr = 0, get_m = 0, set_m = 0;
    int cur_len = -1;
    if (LookupArray(ctx, swf, "WheelUpgradesNames", arr, get_m, set_m, scratch)) {
        FlashGlobalsGuard guard(swf);
        const uint32_t val_va = scratch + 48u;
        W32(val_va + 0, 0);
        W32(val_va + 4, 7);
        ThisCall(ctx, get_m, arr, {kFlashLenStr, val_va});
        cur_len = int(ThisCall(ctx, kFlashValToInt, val_va, {}));
    }
    ctx.esp = saved_esp;

    if (cur_len < 1 || cur_len > 6) return;

    // Re-use native "Front-Rear Dimensions" icon & transition into depth 2 for both Camber and Spacing
    // ("Rear Dimensions" lacks a dedicated icon frame in WheelUpgrades on several vehicles).
    const int c_idx = AppendFlashArrayString(ctx, swf, "WheelUpgradesNames", kStaticFrontRearDim);
    if (c_idx < 0) return;
    AppendFlashArrayString(ctx, swf, "WheelUpgradesStatus", kStaticStatusOne);
    AppendFlashArrayString(ctx, swf, "WheelUpgradesPrice", kStaticEmptyStr);

    const int s_idx = AppendFlashArrayString(ctx, swf, "WheelUpgradesNames", kStaticFrontRearDim);
    if (s_idx >= 0) {
        AppendFlashArrayString(ctx, swf, "WheelUpgradesStatus", kStaticStatusOne);
        AppendFlashArrayString(ctx, swf, "WheelUpgradesPrice", kStaticEmptyStr);
    }

    g_injected_swf = swf;
    g_injected_veh = veh;
    g_camber_idx = c_idx;
    g_spacing_idx = s_idx;
    LOGI("garage_stance: injected native Camber[%d] & Spacing[%d] into WheelUpgradesNames (swf=%08X veh=%s)", c_idx,
         s_idx, swf, veh.c_str());
}

void SetupDepth2Axles(X86Context& ctx, uint32_t swf) {
    if (!BackupFlashArray(ctx, swf, "WheelDimensionNames", g_bak_wd_names)) return;
    BackupFlashArray(ctx, swf, "WheelDimensionStatus", g_bak_wd_status);
    BackupFlashArray(ctx, swf, "WheelDimensionPrice", g_bak_wd_price);

    // Route all 3 axle choices through "Tire Width" with status "1" (unlocked) so every car opens depth 3 cleanly.
    const std::vector<uint32_t> names{kStaticTireWidth, kStaticTireWidth, kStaticTireWidth};
    const std::vector<uint32_t> status{kStaticStatusOne, kStaticStatusOne, kStaticStatusOne};
    const std::vector<uint32_t> empty{kStaticEmptyStr, kStaticEmptyStr, kStaticEmptyStr};
    WriteFlashArrayStrings(ctx, swf, "WheelDimensionNames", names);
    WriteFlashArrayStrings(ctx, swf, "WheelDimensionStatus", status);
    WriteFlashArrayStrings(ctx, swf, "WheelDimensionPrice", empty);
}

int ValueCount(Mode mode) { return mode == Mode::Camber ? kCamberCount : kSpacingCount; }

float ValueAt(Mode mode, int zero_based_idx) {
    if (mode == Mode::Camber) {
        return float(std::clamp(kCamberMinDeg + zero_based_idx, kCamberMinDeg, kCamberMaxDeg));
    }
    return float(std::clamp(kSpacingMinCm + zero_based_idx, kSpacingMinCm, kSpacingMaxCm));
}

int IndexForCurrent(Mode mode, Axle axle, const stance::Tuning& st) {
    float cur = 0.0f;
    if (mode == Mode::Camber) {
        cur = (axle == Axle::Rear) ? st.camber_rear : st.camber_front;
        return std::clamp(int(std::lround(cur)) - kCamberMinDeg, 0, kCamberCount - 1);
    }
    cur = (axle == Axle::Rear) ? st.spacing_rear : st.spacing_front;
    return std::clamp(int(std::lround(cur)) - kSpacingMinCm, 0, kSpacingCount - 1);
}

// Flash maps WheelDimensionNames indices by position (not string):
//   sel3==1 -> RimSize*, sel3==2 -> TiresProfile*, sel3==3 -> TiresWidth*.
const char* Depth3ArrayPrefix(Axle axle) {
    switch (axle) {
        case Axle::Front:
            return "TiresProfile";
        case Axle::Rear:
            return "TiresWidth";
        default:
            return "RimSize";
    }
}

void StageDepth3Arrays(X86Context& ctx, uint32_t swf, Mode mode, Axle axle) {
    const std::string pfx = Depth3ArrayPrefix(axle);
    const std::string n_key = pfx + "Names";
    const std::string s_key = pfx + "Status";
    const std::string p_key = pfx + "Price";

    if (g_bak_d3_names.valid && (g_bak_d3_names.swf != swf || g_bak_d3_names.name != n_key)) {
        RestoreDepth3Arrays(ctx, swf);
    }
    if (!BackupFlashArray(ctx, swf, n_key.c_str(), g_bak_d3_names)) return;
    BackupFlashArray(ctx, swf, s_key.c_str(), g_bak_d3_status);
    BackupFlashArray(ctx, swf, p_key.c_str(), g_bak_d3_price);

    // Collect the vehicle's existing native icon string VAs (smallest -> largest).
    g_d3_icon_ptrs.clear();
    for (const auto& fv : g_bak_d3_names.items) {
        if ((fv.type == 0 || fv.type == 1) && fv.value != 0) {
            g_d3_icon_ptrs.push_back(fv.value);
        }
    }
    if (g_d3_icon_ptrs.size() >= 2) {
        const std::string first = ReadCString(g_d3_icon_ptrs.front(), 16);
        const std::string last = ReadCString(g_d3_icon_ptrs.back(), 16);
        if (first > last) std::reverse(g_d3_icon_ptrs.begin(), g_d3_icon_ptrs.end());
    }
    if (g_d3_icon_ptrs.empty()) g_d3_icon_ptrs.push_back(kStaticEmptyStr);

    const int count = ValueCount(mode);
    std::vector<uint32_t> names;
    std::vector<uint32_t> status;
    std::vector<uint32_t> empty;
    names.reserve(size_t(count));
    status.reserve(size_t(count));
    empty.reserve(size_t(count));
    const size_t n_icons = g_d3_icon_ptrs.size();
    for (int i = 0; i < count; ++i) {
        const size_t icon_i = (count > 1) ? (size_t(i) * (n_icons - 1)) / size_t(count - 1) : 0;
        names.push_back(g_d3_icon_ptrs[icon_i]);
        status.push_back(kStaticStatusOne);
        empty.push_back(kStaticEmptyStr);
    }

    WriteFlashArrayStrings(ctx, swf, n_key.c_str(), names);
    WriteFlashArrayStrings(ctx, swf, s_key.c_str(), status);
    WriteFlashArrayStrings(ctx, swf, p_key.c_str(), empty);
}

void BeginDepth3Preview(X86Context& ctx, uint32_t garage, uint32_t flash_wrap, uint32_t swf, Mode mode, Axle axle) {
    StageDepth3Arrays(ctx, swf, mode, axle);

    g_backup_tuning = stance::Current();
    g_preview_active = true;
    g_committed_in_depth3 = false;

    const int init_idx = IndexForCurrent(mode, axle, g_backup_tuning);
    g_prev_sel4 = init_idx + 1;
    W32(garage + 0x498, uint32_t(init_idx + 1));
    ThisCall(ctx, kFlashSetInt, flash_wrap, {kStaticSelected4, uint32_t(init_idx + 1)});
}

void ApplyPreview(Mode mode, Axle axle, int sel4) {
    if (mode == Mode::None || sel4 < 1) return;
    const int count = ValueCount(mode);
    const int idx = std::clamp(sel4 - 1, 0, count - 1);
    const float v = ValueAt(mode, idx);
    stance::Tuning t = g_backup_tuning;
    if (mode == Mode::Camber) {
        if (axle == Axle::Both || axle == Axle::Front) t.camber_front = v;
        if (axle == Axle::Both || axle == Axle::Rear) t.camber_rear = v;
    } else {
        if (axle == Axle::Both || axle == Axle::Front) t.spacing_front = v;
        if (axle == Axle::Both || axle == Axle::Rear) t.spacing_rear = v;
    }
    stance::SetCurrent(t, /*persist=*/false);
}

const char* ModeTitle(Mode mode) { return Said(mode == Mode::Camber ? kCamberName : kSpacingName); }

const char* AxleTitle(Axle axle) {
    return Said(axle == Axle::Front ? kFrontName : axle == Axle::Rear ? kRearName : kBothName);
}

void ApplyNativeFlashTexts(X86Context& ctx, uint32_t garage) {
    const uint32_t flash_wrap = R32(garage + 0x18);
    if (!flash_wrap) return;
    const uint8_t state = G<uint8_t>(garage + 0x774);
    const uint32_t depth = R32(garage + 0x448);
    const int sel2 = int(R32(garage + 0x490));
    const int sel3 = int(R32(garage + 0x494));
    const int sel4 = int(R32(garage + 0x498));
    if (state != 1 || !stance::CurrentIsCar() || !IsWheelsMenu(garage)) return;

    const stance::Tuning st = stance::Current();
    char desc[160];

    if (depth == 1 && (sel2 == g_camber_idx + 1 || sel2 == g_spacing_idx + 1)) {
        const Mode m = (sel2 == g_camber_idx + 1) ? Mode::Camber : Mode::Spacing;
        SetPersistentFlashStr(ctx, garage, flash_wrap, kStaticNamesVar, kNamesBuf, 200, ModeTitle(m));
        if (m == Mode::Camber)
            std::snprintf(desc, sizeof(desc), Said(kCamberHelp), st.camber_front, st.camber_rear);
        else
            std::snprintf(desc, sizeof(desc), Said(kSpacingHelp), st.spacing_front, st.spacing_rear);
        SetPersistentFlashStr(ctx, garage, flash_wrap, kStaticDescVar, kDescBuf, 250, desc);
        return;
    }

    if (g_mode == Mode::None) return;

    if (depth == 2) {
        const Axle ax = (sel3 == 2) ? Axle::Front : (sel3 == 3) ? Axle::Rear : Axle::Both;
        SetPersistentFlashStr(ctx, garage, flash_wrap, kStaticLevel2Var, kLevel2Buf, 60, ModeTitle(g_mode));
        SetPersistentFlashStr(ctx, garage, flash_wrap, kStaticLevel3Var, kLevel3Buf, 60, ModeTitle(g_mode));
        SetPersistentFlashStr(ctx, garage, flash_wrap, kStaticNamesVar, kNamesBuf, 200, AxleTitle(ax));
        if (g_mode == Mode::Camber)
            std::snprintf(desc, sizeof(desc), Said(kCamberNow), st.camber_front, st.camber_rear);
        else
            std::snprintf(desc, sizeof(desc), Said(kSpacingNow), st.spacing_front, st.spacing_rear);
        SetPersistentFlashStr(ctx, garage, flash_wrap, kStaticDescVar, kDescBuf, 250, desc);
    } else if (depth == 3) {
        const int idx = std::clamp(sel4 - 1, 0, ValueCount(g_mode) - 1);
        const float val = ValueAt(g_mode, idx);
        char name_buf[64];
        const char* unit = g_mode == Mode::Camber ? "deg" : "cm";
        if (val == 0.0f)
            std::snprintf(name_buf, sizeof(name_buf), "0 %s (%s)", unit, Said(kStockName));
        else
            std::snprintf(name_buf, sizeof(name_buf), "%+.0f %s", val, unit);
        std::snprintf(desc, sizeof(desc), "%s: %s. %s", ModeTitle(g_mode), AxleTitle(g_axle), Said(kChoose));
        SetPersistentFlashStr(ctx, garage, flash_wrap, kStaticLevel2Var, kLevel2Buf, 60, ModeTitle(g_mode));
        SetPersistentFlashStr(ctx, garage, flash_wrap, kStaticLevel3Var, kLevel3Buf, 60, AxleTitle(g_axle));
        SetPersistentFlashStr(ctx, garage, flash_wrap, kStaticLevel4Var, kLevel4Buf, 60, AxleTitle(g_axle));
        SetPersistentFlashStr(ctx, garage, flash_wrap, kStaticNamesVar, kNamesBuf, 200, name_buf);
        SetPersistentFlashStr(ctx, garage, flash_wrap, kStaticDescVar, kDescBuf, 250, desc);
    }
}

void SyncStateAndTexts(X86Context& ctx, uint32_t garage) {
    const uint32_t flash_wrap = R32(garage + 0x18);
    const uint32_t swf = flash_wrap ? R32(flash_wrap + 0x08) : 0;
    const uint8_t state = G<uint8_t>(garage + 0x774);
    const uint32_t depth = R32(garage + 0x448);
    const int sel2 = int(R32(garage + 0x490));
    const int sel3 = int(R32(garage + 0x494));
    const int sel4 = int(R32(garage + 0x498));
    const std::string veh = ReadCString(garage + 0x7C4, 48);

    if (state != 1 || !stance::CurrentIsCar() || !IsWheelsMenu(garage)) {
        if (g_mode != Mode::None) ResetAllState(ctx, swf);
        g_prev_depth = depth;
        g_prev_sel2 = sel2;
        g_prev_sel3 = sel3;
        g_prev_sel4 = sel4;
        return;
    }

    if (depth != g_prev_depth || sel2 != g_prev_sel2 || sel3 != g_prev_sel3 || sel4 != g_prev_sel4) {
        LOGI("garage_stance: state=%u depth=%u->%u sel2=%d sel3=%d sel4=%d mode=%d axle=%d veh=%s", state, g_prev_depth,
             depth, sel2, sel3, sel4, int(g_mode), int(g_axle), veh.c_str());

        if (depth == 1 && swf) {
            if (g_prev_depth >= 2) {
                if (g_preview_active && !g_committed_in_depth3) {
                    stance::SetCurrent(g_backup_tuning, /*persist=*/false);
                }
                g_preview_active = false;
                g_committed_in_depth3 = false;
                RestoreDepth3Arrays(ctx, swf);
            }
            const bool on_camber = g_camber_idx >= 0 && sel2 == g_camber_idx + 1;
            const bool on_spacing = g_spacing_idx >= 0 && sel2 == g_spacing_idx + 1;
            if (on_camber || on_spacing) {
                // Pre-stage WheelDimension arrays while hovering Camber/Spacing so Flash reads them on frame 0 when entering depth 2.
                g_mode = on_camber ? Mode::Camber : Mode::Spacing;
                SetupDepth2Axles(ctx, swf);
            } else {
                RestoreDepth2Arrays(ctx, swf);
                g_mode = Mode::None;
            }
        } else if (g_prev_depth == 1 && depth == 2 && swf) {
            if (g_camber_idx >= 0 && sel2 == g_camber_idx + 1) {
                g_mode = Mode::Camber;
                SetupDepth2Axles(ctx, swf);
                g_axle = (sel3 == 2) ? Axle::Front : (sel3 == 3) ? Axle::Rear : Axle::Both;
                StageDepth3Arrays(ctx, swf, g_mode, g_axle);
            } else if (g_spacing_idx >= 0 && sel2 == g_spacing_idx + 1) {
                g_mode = Mode::Spacing;
                SetupDepth2Axles(ctx, swf);
                g_axle = (sel3 == 2) ? Axle::Front : (sel3 == 3) ? Axle::Rear : Axle::Both;
                StageDepth3Arrays(ctx, swf, g_mode, g_axle);
            } else {
                RestoreDepth2Arrays(ctx, swf);
                g_mode = Mode::None;
            }
        } else if (depth == 2 && g_mode != Mode::None && swf) {
            // Keep the target depth-3 value array pre-staged for the currently highlighted axle
            // so Flash reads the full 21/24-step length on frame 0 when entering depth 3.
            g_axle = (sel3 == 2) ? Axle::Front : (sel3 == 3) ? Axle::Rear : Axle::Both;
            if (g_preview_active && !g_committed_in_depth3) {
                stance::SetCurrent(g_backup_tuning, /*persist=*/false);
            }
            g_preview_active = false;
            g_committed_in_depth3 = false;
            StageDepth3Arrays(ctx, swf, g_mode, g_axle);
        } else if (g_prev_depth == 2 && depth == 3 && g_mode != Mode::None && swf && flash_wrap) {
            g_axle = (sel3 == 2) ? Axle::Front : (sel3 == 3) ? Axle::Rear : Axle::Both;
            BeginDepth3Preview(ctx, garage, flash_wrap, swf, g_mode, g_axle);
        } else if (g_prev_depth == 3 && depth <= 2 && g_mode != Mode::None) {
            if (g_preview_active && !g_committed_in_depth3) {
                stance::SetCurrent(g_backup_tuning, /*persist=*/false);
            }
            g_preview_active = false;
            g_committed_in_depth3 = false;
            RestoreDepth3Arrays(ctx, swf);
        } else if (depth == 3 && g_mode != Mode::None && g_preview_active && sel4 != g_prev_sel4) {
            g_committed_in_depth3 = false;
            ApplyPreview(g_mode, g_axle, sel4);
        }

        g_prev_depth = depth;
        g_prev_sel2 = sel2;
        g_prev_sel3 = sel3;
        g_prev_sel4 = sel4;
    }

    ApplyNativeFlashTexts(ctx, garage);
}

}  // namespace

// Block Garage part purchase/install side effects while inside Camber/Spacing submenus,
// and commit the previewed stance to stance.toml when the player confirms with A (gotoinstallation = 1).
X86_EXTERN_FUNC(__imp__sub_0014B9C0);
X86_FUNC(sub_0014B9C0) {
    const uint32_t garage = ctx.ecx;
    const uint32_t depth = garage ? R32(garage + 0x448) : 0;
    if (g_mode != Mode::None && depth == 3) {
        const int sel4 = int(R32(garage + 0x498));
        ApplyPreview(g_mode, g_axle, sel4);
        stance::Save();
        g_backup_tuning = stance::Current();
        g_committed_in_depth3 = true;
        LOGI("garage_stance: confirmed %s %s (F=%.1f R=%.1f / %+.0f %+.0f cm)", ModeTitle(g_mode), AxleTitle(g_axle),
             g_backup_tuning.camber_front, g_backup_tuning.camber_rear, g_backup_tuning.spacing_front,
             g_backup_tuning.spacing_rear);
        Return(ctx, 0, 0);
        return;
    }
    __imp__sub_0014B9C0(ctx, base);
}

// Block Garage part preview/apply side effects while browsing Camber/Spacing submenus so the car's
// real Tire Width / Rim Size / Ride Height and player cash are never modified.
X86_EXTERN_FUNC(__imp__sub_0014C830);
X86_FUNC(sub_0014C830) {
    const uint32_t garage = ctx.ecx;
    const uint32_t depth = garage ? R32(garage + 0x448) : 0;
    if (g_mode != Mode::None && depth >= 2) {
        Return(ctx, 0, 6);
        return;
    }
    __imp__sub_0014C830(ctx, base);
}

// Override native Flash Names / Description / breadcrumbs immediately after the game refreshes them.
X86_EXTERN_FUNC(__imp__sub_0014CBF0);
X86_FUNC(sub_0014CBF0) {
    const uint32_t garage = ctx.ecx;
    __imp__sub_0014CBF0(ctx, base);
    if (garage && menus::InGarage()) SyncStateAndTexts(ctx, garage);
}

// Garage per-frame update (0x00152420), thiscall(), ret 0.
X86_EXTERN_FUNC(__imp__sub_00152420);
X86_FUNC(sub_00152420) {
    const uint32_t garage = ctx.ecx;
    __imp__sub_00152420(ctx, base);

    if (!garage || !menus::InGarage()) {
        ResetAllState(ctx, g_injected_swf);
        g_injected_swf = 0;
        g_injected_veh.clear();
        g_camber_idx = -1;
        g_spacing_idx = -1;
        return;
    }

    const std::string veh = ReadCString(garage + 0x7C4, 48);
    if (veh.rfind("vp_", 0) == 0) stance::SetCurrentVehicle(veh);

    const uint32_t flash_wrap = R32(garage + 0x18);
    const uint32_t swf = flash_wrap ? R32(flash_wrap + 0x08) : 0;
    if (swf != g_injected_swf || veh != g_injected_veh) {
        ResetAllState(ctx, g_injected_swf);
        g_injected_swf = 0;
        g_injected_veh.clear();
        g_camber_idx = -1;
        g_spacing_idx = -1;
        TryInjectWheelsStance(ctx, swf, veh);
    }

    SyncStateAndTexts(ctx, garage);
}
