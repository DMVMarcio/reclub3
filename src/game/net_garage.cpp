#include "game/net_garage.h"

#include <array>
#include <cmath>
#include <cstring>
#include <optional>

#include "common/party.h"
#include "core/log.h"
#include "game/city_parts.h"
#include "game/menus.h"
#include "game/net_menu.h"
#include "game/net_new_cars.h"
#include "game/net_reload.h"
#include "game/net_session.h"

using namespace net_session;
using menus::ThisCall;
using net_motion::Pose;
using net_motion::Vec3;

namespace {

constexpr uint32_t kGarageCars = 0x53F80C;   // uint8: how many the save has
constexpr uint32_t kReturnRules = 0x50F128;  // uint8: the rules to go back to. 3: to the menus
constexpr uint32_t kTryingOne = 0x50F130;    // uint8: the car chosen is not the player's own
// of the garage's screen
constexpr uint32_t kShownCars = 0x71C, kShownCar = 0x72C, kOwnCar = 0x731;  // the first by the second; uint8

// of a way in: the line across the door
constexpr uint32_t kWayInTable = 0x46B8A0, kLineFrom = 0x38, kLineTo = 0x44, kOneWay = 0x50, kWayInCity = 0x54;

constexpr double kPause = 3;                // seconds after coming out before a door is looked at again
constexpr float kNear = 40, kOutside = 12;  // metres

struct Kept {
    Session session;
    std::array<uint8_t, kConfigSize> config{};
    uint32_t rules = 1;
} g_kept;  // the session, as the garage begins a game of one player

struct Approach {
    uint32_t door = 0;
    Pose pose{};
} g_approach;  // the car the last time it was well outside a door

double g_out_since = -kPause;

bool Streets() { return Online() && OpenCity() && party::g_street_garage; }
bool TooSoon() { return net_motion::Now() - g_out_since < kPause; }

Vec3 Middle(uint32_t door) {
    const Vec3 a = ReadVec(door + kLineFrom), b = ReadVec(door + kLineTo);
    return {(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2};
}

// To drive away from the door as it was driven up to
std::optional<Pose> PlaceOutside(uint32_t door) {
    Pose out;
    if (g_approach.door == door) {
        out = g_approach.pose;
    } else if (LocalCar(out)) {
        const Vec3 middle = Middle(door);
        const float x = out.pos[0] - middle[0], z = out.pos[2] - middle[2], far = std::hypot(x, z);
        if (far < 0.5f) return {};
        out.pos[0] = middle[0] + x / far * kOutside;
        out.pos[2] = middle[2] + z / far * kOutside;
    } else {
        return {};
    }
    for (float* axis : {out.right.data(), out.back.data()})
        for (int i = 0; i < 3; i++) axis[i] = -axis[i];
    return out;
}

void GoOut(X86Context& ctx, uint8_t* base, void (*imp)(X86Context&, uint8_t*)) {
    if (!g_kept.session.valid) return imp(ctx, base);
    const uint32_t screen = ctx.ecx, shown = R32(screen + kShownCar), own = G<uint8_t>(screen + kOwnCar);
    const uint32_t car = shown < 2 ? R32(screen + kShownCars + shown * 4) : 0;
    std::optional<std::array<uint8_t, kCarSize>> chosen;
    if (city_parts::Filled(car)) std::memcpy(chosen.emplace().data(), HostPtr(car), kCarSize);

    G<uint8_t>(kReturnRules) = 1;  // straight to the city
    imp(ctx, base);

    const uint32_t next = R32(kGameConfigNext), slot = g_kept.session.local_slot;
    std::array<uint32_t, kSlots> cars;
    for (uint32_t i = 0; i < kSlots; i++) cars[i] = R32(next + kCars + i * kCarStride);
    std::memcpy(HostPtr(next), g_kept.config.data(), kConfigSize);
    for (uint32_t i = 0; i < kSlots; i++) W32(next + kCars + i * kCarStride, cars[i]);
    Restore(next, g_kept.session);
    net_new_cars::Take(next, slot);  // of those who have been in a garage meanwhile
    if (chosen && city_parts::Filled(cars[slot])) {
        std::memcpy(HostPtr(cars[slot]), chosen->data(), kCarSize);
        if (G<uint8_t>(kGarageCars) && !G<uint8_t>(kTryingOne)) {
            G<uint8_t>(kUseArcade + slot) = 0;
            G<int16_t>(kSelectedCar + slot * 2) = int16_t(own);
        }
        if (party::Active())
            party::PublishLocalVehicle(uint8_t(slot), G<uint8_t>(kUseArcade + slot),
                                       G<int16_t>(kSelectedCar + slot * 2), chosen->data());
    }
    G<uint8_t>(kReturnRules) = uint8_t(g_kept.rules);
    g_kept.session.valid = false;
    LOGI("net_garage: back to the city as player %u", slot + 1);
}

}  // namespace

namespace net_garage {

void Tick(X86Context& ctx, uint32_t stage) {
    if (net_reload::Tick(ctx, stage)) g_out_since = net_motion::Now();
    if (stage == menus::kFrontEnd) g_kept.session.valid = false;
}

}  // namespace net_garage

// Hook at 0x1CD838 (on_true = 0x1CD860): the doors and the ways in are made for a network city too
bool AllowMultiplayerGarageDoors(X86Context&, uint8_t*) {
    g_approach = {};
    return Streets();
}

// Whether the career has a city open: thiscall(city). Its garages only stand open then, and a guest may drive in one
// that its own save has not reached
X86_EXTERN_FUNC(__imp__sub_00289CE0);
X86_FUNC(sub_00289CE0) {
    if (Streets() && R32(ctx.esp + 4) == City()) return Return(ctx, 1, 1);
    __imp__sub_00289CE0(ctx, base);
}

// Makes a way in: thiscall(door, city)
X86_EXTERN_FUNC(__imp__sub_001E2DA0);
X86_FUNC(sub_001E2DA0) {
    __imp__sub_001E2DA0(ctx, base);
    if (ctx.eax && Online()) G<uint8_t>(ctx.eax + kOneWay) = 0;  // which it leaves unset
}

// What a city watches the cars for is left out of a network game as it begins: thiscall(). In the open city that is the
// garages, and nothing would ask for them again
X86_EXTERN_FUNC(__imp__sub_001CC820);
X86_FUNC(sub_001CC820) {
    if (Streets()) return Return(ctx, 0, 0);
    __imp__sub_001CC820(ctx, base);
}

// Whether a player drives over the line of something that waits for it: thiscall(player). Of the ways in only the
// player here counts, or anybody's arrival would take us in and use up the way
X86_EXTERN_FUNC(__imp__sub_00364FB0);
X86_FUNC(sub_00364FB0) {
    const uint32_t door = ctx.ecx;
    if (!door || R32(door) != kWayInTable || !Online()) return __imp__sub_00364FB0(ctx, base);
    if (!Streets() || TooSoon() || R32(ctx.esp + 4) != LocalPlayer()) return Return(ctx, 0, 1);
    if (Pose car; LocalCar(car)) {
        const Vec3 middle = Middle(door);
        const float far = std::hypot(car.pos[0] - middle[0], car.pos[2] - middle[2]);
        if (far >= kOutside && far < kNear) g_approach = {door, car};
    }
    __imp__sub_00364FB0(ctx, base);
}

// Whether a player is near a door, which opens: thiscall(player)
X86_EXTERN_FUNC(__imp__sub_001E2D60);
X86_EXTERN_FUNC(sub_00364C30);  // the same without asking for a game of one player
X86_FUNC(sub_001E2D60) {
    if (!Streets()) return __imp__sub_001E2D60(ctx, base);
    if (R32(ctx.esp + 4) != LocalPlayer()) return Return(ctx, 0, 1);
    sub_00364C30(ctx, base);
}

// A player has driven in: thiscall(2 arguments)
X86_EXTERN_FUNC(__imp__sub_001E2F70);
X86_FUNC(sub_001E2F70) {
    if (!Online()) return __imp__sub_001E2F70(ctx, base);
    if (!Streets() || TooSoon()) return Return(ctx, 0, 2);
    const uint32_t door = ctx.ecx, rules = R32(kGameRules), city = R32(door + kWayInCity);
    net_reload::Expect(PlaceOutside(door));
    party::NotifyEnteringGarage();
    LOGI("net_garage: into the garage");
    // the career would first save, and go its own way back: to the menus, or to the city where the garage stands
    W32(kGameRules, 1);
    W32(door + kWayInCity, City());
    __imp__sub_001E2F70(ctx, base);
    W32(door + kWayInCity, city);
    W32(kGameRules, rules);
}

// The garage's stage begins: cdecl(). It makes the config one of a single player
X86_EXTERN_FUNC(__imp__sub_00268F10);
X86_FUNC(sub_00268F10) {
    if (Online()) {
        g_kept.session = Keep();
        std::memcpy(g_kept.config.data(), HostPtr(R32(kGameConfig)), kConfigSize);
        const uint32_t rules = R32(kGameRules), back = G<uint8_t>(kReturnRules);
        g_kept.rules = rules == 1 || rules == 2 ? rules : back == 2 ? 2 : 1;
        if (!net_reload::Underway()) net_reload::Expect({});  // by the pause menu, not through a door
    }
    __imp__sub_00268F10(ctx, base);
}

// The two ways out of the garage: thiscall()
X86_EXTERN_FUNC(__imp__sub_00142E20);
X86_FUNC(sub_00142E20) { GoOut(ctx, base, __imp__sub_00142E20); }
X86_EXTERN_FUNC(__imp__sub_00143160);
X86_FUNC(sub_00143160) { GoOut(ctx, base, __imp__sub_00143160); }

// The instant replay, whose memory a network city with other people's cars needs for itself.
// Its end: cdecl(), after a city that never had one
X86_EXTERN_FUNC(__imp__sub_00023C60);
X86_FUNC(sub_00023C60) {
    constexpr uint32_t kReplay = 0x4CBAE0, kConstantsFrom = 0x447000, kConstantsTo = 0x4B6000;
    const uint32_t replay = R32(kReplay), table = replay ? R32(replay) : kConstantsFrom;
    if (table < kConstantsFrom || table >= kConstantsTo) {
        W32(kReplay, 0);
        return Return(ctx, 0, 0);
    }
    __imp__sub_00023C60(ctx, base);
}
// Its frame: thiscall()
X86_EXTERN_FUNC(__imp__sub_00023D00);
X86_FUNC(sub_00023D00) {
    if (Online()) return Return(ctx, 0, 0);
    __imp__sub_00023D00(ctx, base);
}
