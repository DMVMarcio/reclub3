// Files of the player's mods in the place of those in the game's archives (common/mods.h).
//
// Whatever the game reads goes through fiStream::Open, which asks the device at kDevice: once the archives are open,
// that is the one that looks a name up in them. The streaming of the city and of models first asks that device where
// in an archive a file lies, to read it from there by itself, and takes fiStream::Open when it is in none.
#include <algorithm>
#include <cstring>
#include <string>

#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kDevice = 0x4B26E8;    // the device files are read from
constexpr uint32_t kArchives = 0x4B3B18;  // the one of the archives
constexpr uint32_t kDisc = 0x4B26A0;      // the one of the disc's folders
constexpr uint32_t kOpenOn = 0x1A2320;    // fiStream::Open on a device: name, device, only to read; cdecl
constexpr uint32_t kMostName = 260;

bool Modded(uint32_t name) { return name && HasOverlay(ReadCString(name, kMostName)); }

}  // namespace

// fiStream::Open: name, only to read; cdecl, gives the stream or 0
X86_EXTERN_FUNC(__imp__sub_001A2280);
X86_FUNC(sub_001A2280) {
    const uint32_t name = R32(ctx.esp + 4), read_only = R32(ctx.esp + 8) & 0xFF;
    if (!read_only || R32(kDevice) != kArchives || !Modded(name)) return __imp__sub_001A2280(ctx, base);
    std::string full = ReadCString(name, kMostName);
    std::ranges::replace(full, '/', '\\');
    if (full.size() < 2 || full[1] != ':') full = "D:\\" + full.substr(full.find_first_not_of('\\'));
    // on the guest's stack, under what the caller has there
    const uint32_t esp = ctx.esp, text = (esp - uint32_t(full.size()) - 1) & ~3u;
    std::memcpy(HostPtr(text), full.c_str(), full.size() + 1);
    ctx.esp = text;
    const uint32_t stream = CallGuest(ctx, kOpenOn, {text, kDisc, 1u});
    ctx.esp = esp;
    if (!stream) {
        LOGW("mods: %s could not be opened, the game's own is used", full.c_str());
        return __imp__sub_001A2280(ctx, base);
    }
    LOGI("mods: %s", full.c_str());
    Return(ctx, stream, 0);
}

// where a file lies in an archive: name, place, archive; cdecl, al 0 when in none
X86_EXTERN_FUNC(__imp__sub_002B3BD0);
X86_FUNC(sub_002B3BD0) {
    if (Modded(R32(ctx.esp + 4))) return Return(ctx, 0, 0);
    __imp__sub_002B3BD0(ctx, base);
}
