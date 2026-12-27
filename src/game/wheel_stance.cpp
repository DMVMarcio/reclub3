// Live per-vehicle wheel stance (camber angle + lateral track spacing) applied right before CarDrawing::Update
// (0x000FCF20, which populates the rendered wheel bone matrices for both Garage and City) and restored immediately
// afterward so physics, steering, and collisions stay 100% untouched.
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

constexpr uint32_t kPlayerRoot = 0x558814;  // +0x4 local index, 0x2BD910 GetPlayer(i)
constexpr uint32_t kOwner = 0x04;           // car pointer in CarDrawing::Update (0xFCF20)
constexpr uint32_t kModel = 0x18;           // car model in CarDrawing::Update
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

bool IsLocalOrGarageCar(X86Context& ctx, uint32_t owner) {
    if (menus::InGarage()) return true;
    const uint32_t root = R32(kPlayerRoot);
    if (!root) return false;
    const uint32_t local_idx = R32(root + 4);
    const uint32_t p = ThisCall(ctx, 0x2BD910, root, {local_idx});
    if (!p) return false;
    const uint32_t ctrl = R32(p + 0x54);
    if (!ctrl) return false;
    const uint32_t local_id = R32(ctrl + 0x58);
    const uint32_t car_id = G<uint8_t>(owner + 0x5D);
    return local_id == car_id;
}

std::string VehicleKey(uint32_t drawing) {
    const uint32_t model = R32(drawing + kModel);
    if (model) {
        const uint32_t name_va = R32(model + 0x04);
        if (name_va > 0x10000 && name_va < 0x88000000) {
            std::string s = ReadCString(name_va, 48);
            bool ok = s.size() >= 3;
            for (char c : s) {
                if (c < 0x20 || c > 0x7E) {
                    ok = false;
                    break;
                }
            }
            if (ok) return s;
        }
    }
    return "player_car";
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

    if (body && IsLocalOrGarageCar(ctx, owner)) {
        const std::string key = VehicleKey(drawing);
        stance::SetCurrentVehicle(key);
        const stance::Tuning st = stance::Get(key);

        if (st.Active()) {
            const Vec3 car_right = ReadVec(drawing + kAxes);
            const Vec3 car_rear = ReadVec(drawing + kAxes + 24);
            const Vec3 car_place = ReadVec(drawing + kPlace);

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

    __imp__sub_000FCF20(ctx, base);

    for (int i = 0; i < modified; ++i) {
        std::memcpy(HostPtr(saved[size_t(i)].ptr + kWheelMat), saved[size_t(i)].mat.data(),
                    sizeof(saved[size_t(i)].mat));
    }
}
