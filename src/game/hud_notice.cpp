// The blue notice at the left of a race ("hudIndicator"), which slides in when there is news. The game keeps its display
// a twentieth of the picture away from the sides, the border that televisions cut. There the notice came out of the
// screen's edge, and waited behind it. A monitor shows the border: the notice floats, and its end stays in sight.
#include "common/hud.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

constexpr uint32_t kPictureWidth = 0x4B4D60;
constexpr uint32_t kShownX = 0x58, kFromAnchor = 0x60;  // of the notice: its place, and that from its anchor alone

// The border its anchor keeps to the left, none at the inner side of a split screen
int32_t Border(uint32_t notice) {
    int32_t anchor = int32_t(R32(notice + kShownX) - R32(notice + kFromAnchor));
    return anchor == int32_t(R32(kPictureWidth)) / 20 ? anchor : 0;
}

}  // namespace

// Where the notice's middle is now, on its way too: thiscall(float place[2])
X86_EXTERN_FUNC(__imp__sub_000D0E70);
X86_FUNC(sub_000D0E70) {
    uint32_t notice = ctx.ecx, place = R32(ctx.esp + 4);
    __imp__sub_000D0E70(ctx, base);
    if (hud::g_notice_at_edge) G<float>(place) -= float(Border(notice));
}
