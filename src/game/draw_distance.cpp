// Shows the city's objects, the traffic and the people from farther away, and the race's cars in more detail. The
// buildings need nothing: the game knows which can be seen from each place, whatever their distance.
#include "common/draw_distance.h"

#include "xdk/hle.h"

using namespace kernel;

namespace {

// Each kind of object has a distance of its own (cull_dist in tune/prop, mostly 100 to 400 m) and fades over the last
// quarter of it. The game looks for them in cells of 40 m around the camera, as far as the longest of those distances.
constexpr uint32_t kFade = 0x4B2680, kReach = 0x4B2684;  // floats, times each distance
constexpr float kFadeFrom = 0.75f;
constexpr uint32_t kLongest = 0x303C;  // in the object that finds and draws them: the longest distance, a float
constexpr uint32_t kFindPhase = 1;     // the phase that only looks for what to draw

// What it finds goes to a list for each of the four views of a split screen, which lie one after the other. A view
// alone may go on into the others' room: at 400% it finds up to 1500.
constexpr uint32_t kViews = 4, kPerView = 512;
constexpr uint32_t kSplitScreen = 0x510019;                     // a byte
constexpr uint32_t kRenderer = 0x50715C, kCurrentView = 0x454;  // a pointer, and the view's index in it

uint32_t Room() {
    if (G<uint8_t>(kSplitScreen)) return kPerView;
    return kPerView * (kViews - R32(R32(kRenderer) + kCurrentView));
}

// The game keeps up to 50 people walking around the player, as far as about 250 m, but leaves out those farther from the
// camera than this: metres, squared.
constexpr uint32_t kPeopleLimit = 0x4B2F00;
constexpr float kPeopleDistance = 80;  // m, the console's

// A race car's model has four distances, written to its drawing on every pass: up to the first the finest model shows,
// up to the last the simplest. On the console 30, 50, 100 and 110 m, times the camera's zoom.
constexpr uint32_t kCarLevels = 0x10, kLevels = 4;
constexpr float kNever = 1e5f;  // m

// Past this distance the traffic is drawn as bodies without wheels, unless a car was hit and rolls.
constexpr uint32_t kTrafficWheels = 0x4AFD1C;  // a float
constexpr float kWheelDistance = 75;           // m, the console's

}  // namespace

// Finds or draws the objects: thiscall(phase)
X86_EXTERN_FUNC(__imp__sub_0019BF50);
X86_FUNC(sub_0019BF50) {
    if (R32(ctx.esp + 4) != kFindPhase) return __imp__sub_0019BF50(ctx, base);
    uint32_t longest = ctx.ecx + kLongest;
    float console = GF(longest), times = draw_distance::Times();
    G<float>(kFade) = kFadeFrom * times;
    G<float>(kReach) = times;
    G<float>(longest) = console * times;
    __imp__sub_0019BF50(ctx, base);
    G<float>(longest) = console;
}

// Hook where a cell too far for its objects is left out, their distance in xmm0
void ReachCell(X86Context& ctx, uint8_t*) { ctx.xmm[0].f[0] *= draw_distance::Times(); }

// Hooks at the two tests of a full list, its length at esi
bool RoomForObject(X86Context& ctx, uint8_t*) { return R32(ctx.esi) < Room(); }

// How far a car of the traffic is drawn: thiscall(view), a float. On the console 250 m, less its model's DrawDistance,
// more when it is seen from the front or behind. The cars exist up to 500 m away. Farther than the console's they keep
// their wheels as long as they show.
X86_EXTERN_FUNC(__imp__sub_00073490);
X86_FUNC(sub_00073490) {
    __imp__sub_00073490(ctx, base);
    X87_ST(0) *= draw_distance::Times();
    G<float>(kTrafficWheels) = draw_distance::Times() > 1 ? kNever : kWheelDistance;
}

// Sorts a person by the distance from the camera, the last class being the one not drawn: thiscall()
X86_EXTERN_FUNC(__imp__sub_00223A30);
X86_FUNC(sub_00223A30) {
    float distance = kPeopleDistance * draw_distance::PeopleTimes();
    G<float>(kPeopleLimit) = distance * distance;
    __imp__sub_00223A30(ctx, base);
}

// Hook where a race car is about to be drawn, its distances at ecx. Past the last one the console leaves the body out,
// though its lamps still glow; here the simplest model stays.
void KeepCarDetail(X86Context& ctx, uint8_t*) {
    float times = draw_distance::CarTimes();
    if (times <= 1) return;
    for (uint32_t i = 0; i < kLevels - 1; i++) G<float>(ctx.ecx + kCarLevels + 4 * i) *= times;
    G<float>(ctx.ecx + kCarLevels + 4 * (kLevels - 1)) = kNever;
}
