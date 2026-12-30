#include "common/sandbox.h"

#include <cstdlib>

#include "core/log.h"
#include "game/menus.h"
#include "xdk/hle.h"

using namespace kernel;

namespace sandbox {
namespace {

constexpr uint32_t kUnlockAllA = 0x53F2EC;  // Rockstar's built-in unlock-all flags (see 0x0019264B / 0x00289CC0)
constexpr uint32_t kUnlockAllB = 0x53F2ED;
constexpr uint32_t kCareerMgr = 0x557F0C;      // +0xC career data, +0x20 dirty flag
constexpr uint32_t kCareerCashOffset = 0xACC;  // int32_t cash inside [[0x557F0C] + 0xC]
constexpr uint32_t kStageMgr = 0x557ED0;
constexpr uint32_t kSaveReturnMode = 0x144180;
constexpr uint32_t kGameRules = 0x53F2D4;
constexpr uint32_t kCityStage = 2;
constexpr uint32_t kStageGarageReq = 0x12;

bool g_env_inited = false;
int32_t g_env_money = 0;
bool g_env_garage = false;  // the first city leads straight on to the garage
bool g_prev_unlock = false;

void InitEnv() {
    if (g_env_inited) return;
    g_env_inited = true;
    if (const char* u = std::getenv("MC3_UNLOCK_ALL"); u && u[0] == '1') {
        g_unlock_all.store(true, std::memory_order_relaxed);
        LOGI("sandbox: MC3_UNLOCK_ALL=1 enabled");
    }
    if (const char* m = std::getenv("MC3_MONEY"); m && m[0] != '\0') {
        g_env_money = std::atoi(m);
        if (g_env_money > 0) LOGI("sandbox: MC3_MONEY=%d requested", g_env_money);
    }
    g_env_garage = std::getenv("MC3_GARAGE") != nullptr;
}

}  // namespace

void Tick(X86Context& ctx, uint32_t stage) {
    InitEnv();

    const bool unlock = g_unlock_all.load(std::memory_order_relaxed);
    if (unlock) {
        G<uint8_t>(kUnlockAllA) = 1;
        G<uint8_t>(kUnlockAllB) = 1;
        if (!g_prev_unlock) {
            LOGI("sandbox: Unlock All enabled (all cars, bikes, parts & cities)");
            g_prev_unlock = true;
        }
    } else if (g_prev_unlock) {
        G<uint8_t>(kUnlockAllA) = 0;
        G<uint8_t>(kUnlockAllB) = 0;
        LOGI("sandbox: Unlock All disabled");
        g_prev_unlock = false;
    }

    const uint32_t mgr = R32(kCareerMgr);
    const uint32_t career = mgr ? R32(mgr + 0xC) : 0;
    if (career) {
        if (g_env_money > 0) {
            const int32_t cur = int32_t(R32(career + kCareerCashOffset));
            if (cur < g_env_money) {
                W32(career + kCareerCashOffset, uint32_t(g_env_money));
                G<uint8_t>(mgr + 0x20) = 1;
                LOGI("sandbox: set career cash to $%d", g_env_money);
            }
        }
        const int32_t delta = g_pending_cash.exchange(0, std::memory_order_relaxed);
        if (delta != 0) {
            const int32_t cur = int32_t(R32(career + kCareerCashOffset));
            const int32_t next = (cur > 999999999 - delta) ? 999999999 : (cur + delta);
            W32(career + kCareerCashOffset, uint32_t(next));
            G<uint8_t>(mgr + 0x20) = 1;
            LOGI("sandbox: added $%d -> $%d", delta, next);
        }
    }

    if (g_env_garage && stage == kCityStage) {
        g_env_garage = false;
        RequestGarage();
    }
    if (g_pending_garage.exchange(false, std::memory_order_relaxed) && stage == kCityStage) {
        const uint32_t smgr = R32(kStageMgr);
        const uint32_t rules = R32(kGameRules);
        if (smgr) {
            if (rules) CallGuest(ctx, kSaveReturnMode, {rules});
            const uint32_t vt = R32(smgr);
            if (vt) {
                const uint32_t req_fn = R32(vt + 4);
                if (req_fn) {
                    LOGI("sandbox: transitioning directly to Garage");
                    menus::ThisCall(ctx, req_fn, smgr, {kStageGarageReq});
                }
            }
        }
    }
}

}  // namespace sandbox

// Master unlock query: thiscall(int category, int item_id, int flag), ret 0x0C.
// Only unlock all garage categories while inside the Garage stage so Career city VehHeap is never affected.
X86_EXTERN_FUNC(__imp__sub_00292CD0);
X86_FUNC(sub_00292CD0) {
    if (sandbox::g_unlock_all.load(std::memory_order_relaxed) && menus::InGarage()) {
        Return(ctx, 1, 3);
        return;
    }
    __imp__sub_00292CD0(ctx, base);
}
