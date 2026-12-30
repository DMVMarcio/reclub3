#include "game/garage_flash.h"

#include <algorithm>
#include <cstring>

#include "game/menus.h"
#include "xdk/hle.h"

using namespace kernel;
using menus::ThisCall;

namespace garage_flash {
namespace {

constexpr uint32_t kFlashFindVar = 0x00064060;   // thiscall(name_va) on swf -> var_ptr
constexpr uint32_t kFlashValToInt = 0x00063C80;  // thiscall() on FlashVal -> int
constexpr uint32_t kFlashSetStr = 0x001395E0;    // thiscall(name_va, str_va) on flash_wrapper
constexpr uint32_t kFlashLenStr = 0x0044C498;    // static "length" in default.xbe
constexpr uint32_t kFlashIdxTable = 0x0044C4C0;  // static ["0","1","2",...] table (4-byte stride)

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

// A clip's movie is at +4: how many frames +8 (u16), the frames +0xC, 8 bytes each with the first of its steps at +4.
// Each step has its class, then the next step at +8.
constexpr uint32_t kIconFrames = 20;  // of every clip of icons
constexpr uint32_t kPlace = 0x44CD0C, kNextStep = 8;

uint32_t Steps(uint32_t movie, uint32_t frame) { return R32(R32(movie + 0xC) + frame * 8 + 4); }

uint32_t FirstPlaced(uint32_t step) {
    while (step && R32(step) != kPlace) step = R32(step + kNextStep);
    return step;
}

}  // namespace

int ArrayLength(X86Context& ctx, uint32_t swf, const char* array_name) {
    const uint32_t saved_esp = ctx.esp;
    const uint32_t scratch = (saved_esp - 96u) & ~15u;
    ctx.esp = scratch - 16u;
    uint32_t arr = 0, get_member = 0, set_member = 0;
    int length = -1;
    if (LookupArray(ctx, swf, array_name, arr, get_member, set_member, scratch)) {
        FlashGlobalsGuard guard(swf);
        const uint32_t val_va = scratch + 48u;
        W32(val_va + 0, 0);
        W32(val_va + 4, 7);
        ThisCall(ctx, get_member, arr, {kFlashLenStr, val_va});
        length = int(ThisCall(ctx, kFlashValToInt, val_va, {}));
    }
    ctx.esp = saved_esp;
    return length;
}

int AppendFlashArrayString(X86Context& ctx, uint32_t swf, const char* array_name, uint32_t value_str_va,
                           int skip_if_len_at_least) {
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

void FillEmptyIcon(uint32_t clip, uint32_t frame, uint32_t like) {
    const uint32_t movie = R32(clip + 4);
    if (!movie || G<uint16_t>(movie + 8) != kIconFrames || frame >= kIconFrames) return;
    uint32_t last = Steps(movie, frame);
    if (!last || FirstPlaced(last)) return;
    while (R32(last + kNextStep)) last = R32(last + kNextStep);
    W32(last + kNextStep, FirstPlaced(Steps(movie, like)));
}

}  // namespace garage_flash
