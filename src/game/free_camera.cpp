// The player turns the camera around the car, with the right stick, which the console's game left unused in its own
// layout, or the mouse. The game's camera goes on by itself underneath: its view is turned only on its way to the
// picture, so that coming back means turning it less and less.
#include "common/free_camera.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <numbers>
#include <optional>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "app/app.h"
#include "app/panel.h"
#include "game/city_rays.h"
#include "game/menus.h"
#include "game/mod_world.h"
#include "game/scene.h"
#include "game/test_views.h"
#include "input/look.h"
#include "menu/panel/game_panel.h"

using namespace kernel;
using scene::operator+, scene::operator-, scene::operator*;
using scene::Vec3;

namespace {

// a player's cameras: whose they are, the view that shows one of them, all of them by number and that number. 0 is the
// one inside the car, 1 to 4 follow it, and the rest are the game's for crashes, pursuits and the ends of races
constexpr uint32_t kOwner = 0x4, kView = 0xC, kCameras = 0x28, kNumber = 0x4C, kPlayer = 0x5C;
constexpr uint32_t kFirstBehind = 1, kLastBehind = 4;
// one more, for what happens to the car, and what that is
constexpr uint32_t kEvents = 0x50, kEvent = 0x270, kNoEvent = 0xFFFFFFFF;
constexpr uint32_t kBurnout = 4;  // wheels spinning on the spot: farther behind and higher
// what a car's suspension does, seen from its side: it dances, and stands lowered for as long as it is parked. The
// numbers before these are stunts: 0 a motorcycle's rider tucked in, 1 on the rear wheel, 2 on the front one, 3 a car on
// two wheels, 5 in the air, 6 a motorcycle turning, 7 one going backwards
constexpr uint32_t kHydraulics = 8, kLowered = 9;
// of the view: the camera shown, and its own, which goes from one camera to another
constexpr uint32_t kShown = 0x2C, kBetween = 0x34, kFrom = 0x98, kTo = 0x9C;
// of a camera: rows across, up, back and place, then the point of the car it follows, and what it takes for a wall
constexpr uint32_t kMatrix = 0xC, kTarget = 0xDC, kWalls = 0x244, kWallsToo = 0x248, kCarOf = 0x130;
constexpr uint32_t kPushed = 0x78, kPushedMatrix = 0x3C;  // out of a wall, not 0 then, and its view after it

constexpr uint32_t kRace = 0x558814, kPlayers = 0x28, kFirstPlayer = 0x8, kPlayerCameras = 0x54;

// [[owner] + kCar]: the controls and the body of its car, and what the game leaves out when it looks for walls
constexpr uint32_t kCar = 0x14, kControls = 0x4, kBody = 0x8, kSelf = 0x1C;
constexpr uint32_t kPort = 0xA, kThrottle = 0xC;  // of the controls
constexpr uint32_t kSpeed = 0xB0;                 // of the body, in metres a second

// what the buttons do, see src/game/controls_menu.cpp
constexpr uint32_t kPlayerData = 0x2693D0, kLayout = 0x18, kLayouts = 0x558848, kLayoutSize = 0x140, kActions = 40;
constexpr uint32_t kStick = 9;

constexpr float kPi = std::numbers::pi_v<float>, kDegree = kPi / 180;
constexpr float kLowest = -26 * kDegree, kHighest = 65 * kDegree;  // the camera, seen from the car

struct Player {
    float yaw = 0, pitch = 0;  // what the game's camera is turned by, in radians
    float yaw_speed = 0, pitch_speed = 0;
    float reach = 1;              // of its distance, less with a wall behind
    float idle = 0;               // seconds since the mouse last moved
    std::optional<float> ground;  // the height of the road under it
    Vec3 before{};                // from the car to the game's camera, a frame ago
    std::chrono::steady_clock::time_point last{};

    bool burnout = false;  // the last event was one: it is over before the way back from its camera is
    uint32_t leaving = 0;  // the camera of the game's own that it goes to, still turned

    bool turned = false;  // in this frame, and then the camera and the view shown in its place
    uint32_t camera = 0;
    std::array<Vec3, 4> view{};

    void Forget() { yaw = pitch = yaw_speed = pitch_speed = 0, reach = 1, ground.reset(); }
};
std::array<Player, 4> g_players;

struct PhotoState {
    bool active = false;
    Vec3 pos{};
    float yaw = 0, pitch = 0;
    std::chrono::steady_clock::time_point last{};
};
PhotoState g_photo;

Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

Vec3 Normalize(const Vec3& v) {
    const float len = std::sqrt(scene::Dot(v, v));
    return len > 1e-6f ? v * (1.0f / len) : Vec3{0, 0, 1};
}

Vec3 Read(uint32_t va) { return {G<float>(va), G<float>(va + 4), G<float>(va + 8)}; }

float Length(const Vec3& a) { return std::sqrt(scene::Dot(a, a)); }

// `a` turned about an axis of length 1
Vec3 Turned(const Vec3& a, const Vec3& axis, float angle) {
    float s = std::sin(angle), c = std::cos(angle);
    Vec3 side = {axis[1] * a[2] - axis[2] * a[1], axis[2] * a[0] - axis[0] * a[2], axis[0] * a[1] - axis[1] * a[0]};
    return a * c + side * s + axis * (scene::Dot(axis, a) * (1 - c));
}

bool BehindIsChosen(uint32_t cameras) {
    uint32_t number = R32(cameras + kNumber);
    return number >= kFirstBehind && number <= kLastBehind;
}

// one of the four behind the car, or that of a burnout, which is behind it too
bool Follows(const Player& p, uint32_t cameras, uint32_t camera) {
    for (uint32_t i = kFirstBehind; i <= kLastBehind; i++)
        if (R32(cameras + kCameras + i * 4) == camera) return true;
    return camera && camera == R32(cameras + kEvents) && p.burnout;
}

// the camera shown when it is one of those, or on the way between two of them; 0 when the game shows anything else
uint32_t Behind(Player& p, uint32_t cameras) {
    if (!BehindIsChosen(cameras)) return 0;
    uint32_t events = R32(cameras + kEvents), event = events ? R32(events + kEvent) : kNoEvent;
    if (event != kNoEvent) p.burnout = event == kBurnout;
    uint32_t view = R32(cameras + kView), shown = R32(view + kShown);
    if (shown && shown == R32(view + kBetween)
            ? Follows(p, cameras, R32(shown + kFrom)) && Follows(p, cameras, R32(shown + kTo))
            : Follows(p, cameras, shown))
        return shown;
    return 0;
}

// the camera shown when the game has gone from one behind the car to another of its own, gradually and not by a cut
uint32_t Leaving(Player& p, uint32_t cameras) {
    uint32_t view = R32(cameras + kView), shown = R32(view + kShown);
    if (!BehindIsChosen(cameras) || !shown) return 0;
    if (shown == R32(view + kBetween) && Follows(p, cameras, R32(shown + kFrom))) {
        p.leaving = R32(shown + kTo);
        return shown;
    }
    return shown == p.leaving ? shown : 0;
}

// some of the game's layouts drive with the right stick, which is then no camera's
bool StickDrives(X86Context& ctx, uint32_t player) {
    uint32_t layout = kLayouts + R32(CallGuest(ctx, kPlayerData, {player}) + kLayout) * kLayoutSize;
    for (uint32_t i = 0; i < kActions; i++) {
        uint32_t key = R32(layout + i * 8 + 4);
        if (R32(layout + i * 8) == kStick && (key == 2 || key == 3 || (key >= 8 && key <= 11))) return true;
    }
    return false;
}

// what the game's own camera takes for a wall, the road among it: everything but its car
city_rays::Filter Solid(uint32_t camera) {
    return {
        .but = R32(R32(camera + kCarOf) + kSelf), .what = R32(camera + kWalls), .too = G<uint8_t>(camera + kWallsToo)};
}

// how much of the way from the car to the camera is free
float Free(X86Context& ctx, const Vec3& from, const Vec3& way, uint32_t camera) {
    constexpr float kRoom = 0.35f;  // metres kept from a wall
    const float whole = Length(way);
    const auto wall = city_rays::Between(ctx, from, from + way * (1 + kRoom / whole), Solid(camera));
    const float free = wall ? (Length(wall->place - from) - kRoom) / whole : 1;
    // never inside the car: what is closer stays between them, and a wall is not drawn from behind
    constexpr float kNearest = 2.6f;
    return std::clamp(free, std::min(kNearest / whole, 1.0f), 1.0f);
}

// The way from the car to the camera, kept over the road: what would go under it comes closer to the car instead, and
// from beside the car on slides over the road. `back` is the way behind the car
Vec3 OverRoad(X86Context& ctx, Player& p, const Vec3& from, const Vec3& way, const Vec3& back, uint32_t camera,
              float seconds) {
    constexpr float kOver = 0.32f, kDeep = 8;                    // metres
    constexpr float kLong = 2.3f, kWide = 1.0f, kBeside = 1.1f;  // of a car from its middle, and from its body
    const float flat = std::hypot(way[0], way[2]);
    if (flat < 0.1f) return way;
    const Vec3 at = from + Vec3{way[0], 0.5f, way[2]};
    if (const auto road = city_rays::Between(ctx, at, at - Vec3{0, kDeep, 0}, Solid(camera))) {
        const float follow = p.ground ? 1 - std::exp(-seconds / 0.08f) : 1;
        p.ground = p.ground.value_or(0) + (road->place[1] - p.ground.value_or(0)) * follow;
    }
    if (!p.ground) return way;
    const float low = *p.ground + kOver - from[1];
    if (way[1] >= low) return way;
    const float along = std::abs(back[0] * way[0] + back[2] * way[2]) / (flat * std::hypot(back[0], back[2]));
    const float across = std::sqrt(std::max(1 - along * along, 0.0f));
    const float body = std::min(kLong / std::max(along, 1e-3f), kWide / std::max(across, 1e-3f)) + kBeside;
    const float kept = low < 0 ? std::clamp(low / way[1], std::min(body / flat, 1.0f), 1.0f) : 1;
    return {way[0] * kept, low, way[2] * kept};
}

// to 0 with a soft start and a soft end, in about twice `time`
void Settle(float& at, float& speed, float time, float seconds) {
    float rate = 2 / time, x = rate * seconds, left = 1 / (1 + x + 0.48f * x * x + 0.235f * x * x * x);
    float step = (speed + rate * at) * seconds;
    speed = (speed - rate * step) * left;
    at = (at + step) * left;
}

void GoBack(Player& p, float seconds) {
    constexpr float kBack = 0.6f;
    Settle(p.yaw, p.yaw_speed, kBack, seconds);
    Settle(p.pitch, p.pitch_speed, kBack, seconds);
}

// what the player asks for, and the way back while driving
void Steer(X86Context& ctx, Player& p, uint32_t cameras, float seconds) {
    uint32_t car = R32(R32(cameras + kOwner) + kCar), controls = R32(car + kControls);
    uint32_t player = R32(cameras + kPlayer);
    float speed = float(free_camera::g_speed) / 100;
    float over = free_camera::g_invert ? 1.0f : -1.0f;  // to look up, the camera goes down

    look::Turn stick = StickDrives(ctx, player) ? look::Turn{} : look::Stick(int16_t(R16(controls + kPort)));
    look::Turn mouse;
    if (player == 0 && free_camera::g_mouse) {
        look::HoldPointer();
        mouse = look::TakeMouse();
    }
    p.idle = mouse.right || mouse.up ? 0 : p.idle + seconds;

    constexpr float kStickAcross = 170 * kDegree, kStickOver = 100 * kDegree;  // a second
    constexpr float kMouse = 0.09f * kDegree;                                  // a count
    constexpr float kMouseRests = 0.6f;  // it has no middle to go back to: this long still is letting go
    if (stick.right || stick.up || p.idle < kMouseRests) {
        // the stick's speed grows in a moment, and what is left of it goes into the way back
        float follow = 1 - std::exp(-seconds / 0.07f);
        p.yaw_speed += (stick.right * kStickAcross * speed - p.yaw_speed) * follow;
        p.pitch_speed += (stick.up * kStickOver * speed * over - p.pitch_speed) * follow;
        p.yaw += p.yaw_speed * seconds + mouse.right * kMouse * speed;
        p.pitch += p.pitch_speed * seconds + mouse.up * kMouse * speed * over;
        p.yaw = std::remainder(p.yaw, 2 * kPi);  // back by the shorter side
        return;
    }
    constexpr float kMoves = 2, kPressed = 0.1f;
    if (G<float>(controls + kThrottle) > kPressed || std::abs(G<float>(R32(car + kBody) + kSpeed)) > kMoves) {
        GoBack(p, seconds);
    } else {
        p.yaw_speed = p.pitch_speed = 0;
    }
}

// Detached fly/photo camera controlled with WASD, Q/E (or Ctrl/Space), Mouse / Arrows / Right Stick.
bool UpdatePhotoCam(Player& p, uint32_t cameras) {
    const bool wanted = free_camera::g_photo_cam.load(std::memory_order_relaxed);
    if (!wanted) {
        g_photo.active = false;
        return false;
    }
    const uint32_t view = R32(cameras + kView);
    const uint32_t shown = view ? R32(view + kShown) : 0;
    if (!shown) {
        g_photo.active = false;
        return false;
    }
    const auto now = std::chrono::steady_clock::now();
    if (!g_photo.active) {
        const uint32_t matrix = shown + (G<uint8_t>(shown + kPushed) ? kPushedMatrix : kMatrix);
        const Vec3 back0 = Read(matrix + 24);
        const Vec3 fwd0 = Normalize(back0 * -1.0f);
        g_photo.pos = Read(matrix + 36);
        g_photo.yaw = std::atan2(fwd0[0], fwd0[2]);
        g_photo.pitch = std::asin(std::clamp(fwd0[1], -0.995f, 0.995f));
        g_photo.last = now;
        g_photo.active = true;
        // Flush any stale mouse delta from normal driving.
        (void)look::TakeMouse();
    }

    const float dt = std::clamp(std::chrono::duration<float>(now - g_photo.last).count(), 0.0f, 0.1f);
    g_photo.last = now;

    const HWND hwnd = static_cast<HWND>(app::Window());
    const bool interactive =
        hwnd && GetForegroundWindow() == hwnd && !menus::InFront() && !app::panel::IsOpen() && !game_panel::Taking();

    if (interactive) {
        look::HoldPointer();
        const look::Turn mouse = look::TakeMouse();
        const look::Turn stick = look::Stick(0);
        auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };

        const float invert = free_camera::g_invert ? -1.0f : 1.0f;
        constexpr float kMouseSens = 0.0022f;
        constexpr float kStickYaw = 2.0f, kStickPitch = 1.4f;
        constexpr float kArrowYaw = 1.6f, kArrowPitch = 1.15f;

        g_photo.yaw -= mouse.right * kMouseSens + stick.right * kStickYaw * dt;
        g_photo.pitch += (mouse.up * kMouseSens + stick.up * kStickPitch * dt) * invert;
        if (down(VK_LEFT)) g_photo.yaw += kArrowYaw * dt;
        if (down(VK_RIGHT)) g_photo.yaw -= kArrowYaw * dt;
        if (down(VK_UP)) g_photo.pitch += kArrowPitch * dt * invert;
        if (down(VK_DOWN)) g_photo.pitch -= kArrowPitch * dt * invert;

        constexpr float kMaxPitch = 88.0f * kDegree;
        g_photo.pitch = std::clamp(g_photo.pitch, -kMaxPitch, kMaxPitch);
        g_photo.yaw = std::remainder(g_photo.yaw, 2.0f * kPi);
    } else {
        (void)look::TakeMouse();
    }

    const float cp = std::cos(g_photo.pitch), sp = std::sin(g_photo.pitch);
    const Vec3 fwd = {std::sin(g_photo.yaw) * cp, sp, std::cos(g_photo.yaw) * cp};
    const Vec3 back = fwd * -1.0f;
    const Vec3 right = Normalize(Cross(Vec3{0, 1, 0}, back));
    const Vec3 up = Normalize(Cross(back, right));

    if (interactive) {
        auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
        float speed = free_camera::g_photo_speed.load(std::memory_order_relaxed);
        if (down(VK_SHIFT)) speed *= 3.0f;
        if (down(VK_MENU)) speed *= 0.25f;

        Vec3 move{0, 0, 0};
        if (down('W')) move = move + fwd;
        if (down('S')) move = move - fwd;
        if (down('D')) move = move + right;
        if (down('A')) move = move - right;
        if (down('E') || down(VK_SPACE)) move[1] += 1.0f;
        if (down('Q') || down(VK_CONTROL)) move[1] -= 1.0f;
        const float len = Length(move);
        if (len > 1e-4f) g_photo.pos = g_photo.pos + move * ((speed * dt) / len);
    }

    p.camera = shown;
    p.view[0] = right;
    p.view[1] = up;
    p.view[2] = back;
    p.view[3] = g_photo.pos;
    return true;
}

// the game's camera of a player turned as asked, and what to show in its place; false for the game's own
bool Turn(X86Context& ctx, Player& p, uint32_t cameras) {
    if (R32(cameras + kPlayer) == 0 && UpdatePhotoCam(p, cameras)) return true;
    if (const auto asked = mod_world::Camera(); asked && R32(cameras + kPlayer) == 0) {
        const uint32_t view = R32(cameras + kView), shown = view ? R32(view + kShown) : 0;
        if (shown) {
            p.camera = shown;
            p.view = *asked;
            return true;
        }
    }
    auto now = std::chrono::steady_clock::now();
    float seconds = std::min(std::chrono::duration<float>(now - p.last).count(), 0.1f);
    p.last = now;
    uint32_t shown = free_camera::g_enabled ? Behind(p, cameras) : 0;
    if (shown) p.leaving = 0;
    bool leaving = !shown && free_camera::g_enabled && (shown = Leaving(p, cameras));
    if (!shown) {
        p.Forget();
        p.leaving = 0;
        return false;
    }
    uint32_t follower = R32(cameras + kCameras + R32(cameras + kNumber) * 4);
    uint32_t matrix = shown + (G<uint8_t>(shown + kPushed) ? kPushedMatrix : kMatrix);
    Vec3 target = Read(follower + kTarget), way = Read(matrix + 36) - target;
    // the game looks back, or put the car elsewhere: its view first
    bool cut = scene::Dot(way, p.before) < 0.5f * Length(way) * Length(p.before);
    p.before = way;
    if (cut) p.Forget();
    test_views::Hurt(ctx);
    if (test_views::Look(target, p.view)) {
        p.camera = shown;
        return true;
    }
    if (!menus::InFront()) {
        if (leaving) {
            GoBack(p, seconds);
        } else {
            Steer(ctx, p, cameras, seconds);
        }
    }
    if (Length(way) < 0.5f || (std::abs(p.yaw) < 1e-4f && std::abs(p.pitch) < 1e-4f)) {
        p.reach = 1;
        return false;
    }

    float height = std::asin(std::clamp(way[1] / Length(way), -1.0f, 1.0f));
    p.pitch = std::clamp(p.pitch, std::min(kLowest - height, 0.0f), std::max(kHighest - height, 0.0f));
    const Vec3 up = {0, 1, 0};
    Vec3 across = Read(matrix);
    across = Vec3{across[0], 0, across[2]};
    across = across * (1 / std::max(Length(across), 1e-3f));
    // with little room it looks over the car, which would fill the picture
    float over = std::min(p.pitch + (1 - p.reach) * 30 * kDegree, std::max(kHighest - height, 0.0f));
    auto turn = [&](const Vec3& a) { return Turned(Turned(a, across, -over), up, -p.yaw); };
    Vec3 turned = OverRoad(ctx, p, target, turn(way), way, follower, seconds);
    float free = Free(ctx, target, turned, follower);
    p.reach = free < p.reach ? free : p.reach + (free - p.reach) * (1 - std::exp(-seconds / 0.25f));

    p.camera = shown;
    for (uint32_t row = 0; row < 3; row++) p.view[row] = turn(Read(matrix + row * 12));
    p.view[3] = target + turned * p.reach;
    return true;
}

// a view written over the game's for as long as this lives
class Shown {
public:
    Shown(uint32_t matrix, const std::array<Vec3, 4>& view) : at_(static_cast<uint8_t*>(HostPtr(matrix))) {
        std::memcpy(kept_, at_, sizeof(kept_));
        std::memcpy(at_, &view, sizeof(kept_));
    }
    ~Shown() { std::memcpy(at_, kept_, sizeof(kept_)); }
    Shown(const Shown&) = delete;
    Shown& operator=(const Shown&) = delete;

private:
    uint8_t* at_;
    uint8_t kept_[sizeof(std::array<Vec3, 4>)];
};

}  // namespace

// cdecl(): finds what of the city each player's camera sees, before a frame is drawn. The drawing takes the cameras it
// keeps of them
X86_EXTERN_FUNC(__imp__sub_0001DD90);
X86_FUNC(sub_0001DD90) {
    std::deque<Shown> views;
    uint32_t race = R32(kRace);
    for (uint32_t i = 0; i < g_players.size(); i++) {
        Player& p = g_players[i];
        uint32_t player = race && i < R32(race + kPlayers) ? R32(race + kFirstPlayer + i * 4) : 0;
        uint32_t cameras = player ? R32(player + kPlayerCameras) : 0;
        p.turned = cameras && Turn(ctx, p, cameras);
        if (!p.turned) continue;
        views.emplace_back(p.camera + kMatrix, p.view);
        views.emplace_back(p.camera + kPushedMatrix, p.view);
    }
    __imp__sub_0001DD90(ctx, base);
}

// a player's camera goes to the picture, thiscall(), as its part of the screen begins
X86_EXTERN_FUNC(__imp__sub_002C4A00);
X86_FUNC(sub_002C4A00) {
    uint32_t cameras = ctx.ecx, player = R32(cameras + kPlayer);
    std::optional<Shown> view;
    if (player < g_players.size() && g_players[player].turned &&
        R32(R32(cameras + kView) + kShown) == g_players[player].camera)
        view.emplace(g_players[player].camera + kMatrix, g_players[player].view);
    __imp__sub_002C4A00(ctx, base);
}

// Something begins to happen to the car, which its own camera shows: thiscall(event, of the view's way there), whether
// it does. It would be taken away from the player who turns it, for as long as a jump lasts or the car is parked. That of
// wheels spinning on the spot is behind the car and turns with the others
X86_EXTERN_FUNC(__imp__sub_002CE310);
X86_FUNC(sub_002CE310) {
    const uint32_t event = R32(ctx.esp + 4);
    const bool suspension = event == kHydraulics || event == kLowered;
    const bool stunt = event < kHydraulics && event != kBurnout && !free_camera::g_stunts;
    if (free_camera::g_enabled && (suspension || stunt)) return Return(ctx, 0, 2);
    __imp__sub_002CE310(ctx, base);
}
