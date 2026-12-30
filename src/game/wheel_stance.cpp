// Live per-vehicle wheel stance (camber angle + lateral track spacing) applied right before CarDrawing::Update
// (0x000FCF20, which populates the rendered wheel bone matrices for both Garage and City) and restored immediately
// afterward so physics, steering, and collisions stay 100% untouched.
// Strictly applies ONLY to the local player's 4-wheeled car (never rivals, traffic, remote peers, or motorcycles).
#include <array>
#include <cmath>
#include <cstring>
#include <string>

#include "common/stance.h"
#include "game/menus.h"
#include "xdk/hle.h"

using namespace kernel;
using menus::ThisCall;

namespace {

constexpr uint32_t kGameConfig = 0x53F2E0;  // +0x108 isNetworkGame, +0x3D8 local player slot, +0x120 each player's car
constexpr uint32_t kCarStride = 0x2C;
constexpr uint32_t kCarName = 0xE3;         // of a car's data: the model, "vp_eclipse_04"
constexpr uint32_t kPlayerRoot = 0x558814;  // +8 player pointers, 0x2BD910 GetPlayer(i)
constexpr uint32_t kOwner = 0x04;           // vehCar* pointer in CarDrawing::Update (0xFCF20)
constexpr uint32_t kAxes = 0xA0;            // car right (+0xA0), up (+0xAC), rear (+0xB8), place (+0xC4)
constexpr uint32_t kPlace = 0xC4;
constexpr uint32_t kBody = 0x08;      // owner + 0x08 -> body
constexpr uint32_t kWheels = 0xD8;    // body + 0xD8 -> 4 wheel pointers
constexpr uint32_t kWheelMat = 0x10;  // wheel 3x4 matrix: right[3], up[3], forward[3], place[3]
constexpr float kDegToRad = 3.14159265f / 180.0f;

struct Vec3 {
    float x, y, z;
};

Vec3 ReadVec(uint32_t va) { return {G<float>(va), G<float>(va + 4), G<float>(va + 8)}; }
void WriteVec(uint32_t va, Vec3 v) {
    G<float>(va) = v.x;
    G<float>(va + 4) = v.y;
    G<float>(va + 8) = v.z;
}
float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 AddScaled(Vec3 a, Vec3 b, float s) { return {a.x + b.x * s, a.y + b.y * s, a.z + b.z * s}; }

bool IsLocalPlayerCar(X86Context& ctx, uint32_t owner) {
    if (!owner) return false;
    if (menus::InGarage()) return true;
    const uint32_t root = R32(kPlayerRoot);
    if (!root) return false;
    const uint32_t cfg = R32(kGameConfig);
    const uint32_t local_idx = (cfg && G<uint8_t>(cfg + 0x108)) ? R32(cfg + 0x3D8) : 0;
    const uint32_t p = ThisCall(ctx, 0x2BD910, root, {local_idx});
    if (!p) return false;
    const uint32_t player_car = R32(p + 0x14);
    return player_car != 0 && owner == player_car;
}

// In the city the garage may not have been visited yet to say which car this is
void TellCar() {
    const uint32_t config = R32(kGameConfig);
    if (!config || menus::InGarage()) return;
    const uint32_t slot = G<uint8_t>(config + 0x108) ? R32(config + 0x3D8) : 0;
    const uint32_t car = slot < 8 ? R32(config + 0x120 + slot * kCarStride) : 0;
    if (car) stance::SetCurrentVehicle(ReadCString(car + kCarName, 22));
}

struct SavedWheel {
    uint32_t ptr = 0;
    std::array<float, 12> mat{};
};

}  // namespace

X86_EXTERN_FUNC(__imp__sub_000FCF20);
X86_FUNC(sub_000FCF20) {
    const uint32_t drawing = ctx.ecx;
    const uint32_t owner = drawing ? R32(drawing + kOwner) : 0;
    const uint32_t body = owner ? R32(owner + kBody) : 0;

    std::array<SavedWheel, 4> saved{};
    int modified = 0;

    if (body && IsLocalPlayerCar(ctx, owner)) {
        const Vec3 car_right = ReadVec(drawing + kAxes);
        const Vec3 car_rear = ReadVec(drawing + kAxes + 24);
        const Vec3 car_place = ReadVec(drawing + kPlace);

        // Verify this is a 4-wheeled car (motorcycles only have 2 centered wheels with |lateral| < 0.25 m).
        int car_wheels = 0;
        for (uint32_t i = 0; i < 4; ++i) {
            const uint32_t w = R32(body + kWheels + i * 4);
            if (!w) continue;
            const Vec3 rel = Sub(ReadVec(w + kWheelMat + 36), car_place);
            if (Dot(rel, rel) <= 25.0f && std::fabs(Dot(rel, car_right)) > 0.30f) car_wheels++;
        }
        const bool is_car = (car_wheels == 4);
        stance::SetCurrentIsCar(is_car);

        if (is_car) {
            TellCar();
            const stance::Tuning st = stance::Current();
            if (st.Active()) {
                for (uint32_t i = 0; i < 4; ++i) {
                    const uint32_t w = R32(body + kWheels + i * 4);
                    if (!w) continue;
                    const Vec3 w_place = ReadVec(w + kWheelMat + 36);
                    const Vec3 rel = Sub(w_place, car_place);
                    if (Dot(rel, rel) > 25.0f) continue;

                    SavedWheel& sw = saved[size_t(modified++)];
                    sw.ptr = w;
                    std::memcpy(sw.mat.data(), HostPtr(w + kWheelMat), sizeof(sw.mat));

                    const float side = Dot(rel, car_right) >= 0.0f ? 1.0f : -1.0f;
                    const bool is_front = Dot(rel, car_rear) < 0.0f;
                    const float camber_deg = is_front ? st.camber_front : st.camber_rear;
                    const float spacing_m = (is_front ? st.spacing_front : st.spacing_rear) * 0.01f;

                    if (spacing_m != 0.0f) {
                        WriteVec(w + kWheelMat + 36, AddScaled(w_place, car_right, side * spacing_m));
                    }

                    if (camber_deg != 0.0f) {
                        const float a = camber_deg * kDegToRad;
                        const float cs = std::cos(a);
                        const float sn = std::sin(a) * side;
                        const Vec3 wr = ReadVec(w + kWheelMat);
                        const Vec3 wu = ReadVec(w + kWheelMat + 12);
                        const Vec3 new_r{wr.x * cs - wu.x * sn, wr.y * cs - wu.y * sn, wr.z * cs - wu.z * sn};
                        const Vec3 new_u{wu.x * cs + wr.x * sn, wu.y * cs + wr.y * sn, wu.z * cs + wr.z * sn};
                        WriteVec(w + kWheelMat, new_r);
                        WriteVec(w + kWheelMat + 12, new_u);
                    }
                }
            }
        }
    }

    __imp__sub_000FCF20(ctx, base);

    for (int i = 0; i < modified; ++i) {
        std::memcpy(HostPtr(saved[size_t(i)].ptr + kWheelMat), saved[size_t(i)].mat.data(),
                    sizeof(saved[size_t(i)].mat));
    }
}
