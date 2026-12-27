// Non-destructive archive override for mods: intercepts fiStream::Open (0x001A2320) when opening from the Dave
// archive device (0x4B3B18) and redirects to the local disk device ([0x5587D4]) whenever an enabled mod provides
// that file in its overlay directory (including auto-converted PS2 .mesh.xbck caches).
#include <algorithm>
#include <cstring>
#include <string>

#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kDaveDevice = 0x4B3B18;
constexpr uint32_t kDiskDevicePtr = 0x5587D4;

}  // namespace

X86_EXTERN_FUNC(__imp__sub_001A2320);
X86_FUNC(sub_001A2320) {
    const uint32_t path_va = R32(ctx.esp + 4);
    const uint32_t device = R32(ctx.esp + 8);
    const uint32_t read_only = R32(ctx.esp + 12) & 0xFF;

    if (device == kDaveDevice && read_only && path_va) {
        const uint32_t disk_dev = R32(kDiskDevicePtr);
        if (disk_dev) {
            const std::string raw = ReadCString(path_va, 260);
            if (!raw.empty() && HasModOverlay(raw)) {
                std::string full = raw;
                std::replace(full.begin(), full.end(), '/', '\\');
                if (full.size() < 2 || full[1] != ':') {
                    while (!full.empty() && full.front() == '\\') full.erase(full.begin());
                    full = "D:\\" + full;
                }
                const uint32_t saved_esp = ctx.esp;
                const uint32_t alloc = (uint32_t(full.size() + 1) + 15u) & ~15u;
                // Place the temporary path string above a fresh cdecl call frame so the callee's stack cannot clobber
                // it.
                const uint32_t str_va = saved_esp - alloc;
                std::memcpy(HostPtr(str_va), full.c_str(), full.size() + 1);
                ctx.esp = str_va - 16;
                W32(ctx.esp + 0, 0);
                W32(ctx.esp + 4, str_va);
                W32(ctx.esp + 8, disk_dev);
                W32(ctx.esp + 12, read_only);
                LOGI("mod_vfs: overriding archive file -> %s", full.c_str());
                __imp__sub_001A2320(ctx, base);
                if (ctx.eax != 0) {
                    ctx.esp = saved_esp + 4;
                    return;
                }
                LOGW("mod_vfs: disk override failed for %s, falling back to archive", full.c_str());
                ctx.esp = saved_esp;
            }
        }
    }

    __imp__sub_001A2320(ctx, base);
}
