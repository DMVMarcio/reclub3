#pragma once
#include <array>
#include <cstddef>
#include <vector>

#include "game/scene.h"

// A person who fell: points at the joints, held together by the bones between them, that fall, slide and are pushed by
// cars. It knows nothing of the game but the order of the bones in its people's skeleton.
namespace ragdoll {

using scene::Vec3;

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
};
Quat operator*(const Quat& a, const Quat& b);  // turns by b, then by a
Quat Inverse(const Quat& q);
Vec3 Turn(const Quat& q, const Vec3& v);
Quat Slerp(const Quat& a, Quat b, float t);
Quat FromAxes(const std::array<Vec3, 3>& axes);
std::array<Vec3, 3> Axes(const Quat& q);

// mped01 and fped01, whose parts have these names in their skeletons
enum Bone : size_t {
    kRoot,
    kSpine1,
    kSpine2,
    kNeck,
    kHead,
    kClavicleL,
    kShoulderL,
    kElbowL,
    kWristL,
    kIndexL,
    kClavicleR,
    kShoulderR,
    kElbowR,
    kWristR,
    kIndexR,
    kPelvis,
    kHipL,
    kKneeL,
    kAnkleL,
    kHipR,
    kKneeR,
    kAnkleR,
    kBones
};
constexpr std::array<size_t, kBones> kParents = {
    kRoot,      kRoot,      kSpine1, kSpine2, kNeck, kSpine2, kClavicleL, kShoulderL, kElbowL, kWristL, kSpine2,
    kClavicleR, kShoulderR, kElbowR, kWristR, kRoot, kPelvis, kHipL,      kKneeL,     kPelvis, kHipR,   kKneeR};

struct Pose {
    std::array<Quat, kBones> turns;  // of the world
    std::array<Vec3, kBones> places;
};
// each bone from the one that carries it, standing with the arms down; standing, no bone is turned
using Shape = std::array<Vec3, kBones>;

// from one pose to the other, bone by bone from the hips out
Pose Between(const Pose& from, const Pose& to, const Shape& shape, float t);
// turned about a place, which goes to another
Pose Moved(const Pose& pose, const Quat& turn, const Vec3& from, const Vec3& to);

// a vehicle over a step: where it was and is, and its box in its own axes, across, up and to its rear
struct Vehicle {
    struct At {
        std::array<Vec3, 3> axes;
        Vec3 place;
    } before, now;
    Vec3 low, high;
};
// how deep a ball is in the vehicle's shape and the way out, or a depth of 0
struct Touch {
    float depth = 0;
    Vec3 out{};
};
Touch Touches(const Vehicle& vehicle, const Vehicle::At& at, const Vec3& place, float radius);

struct Plane {
    Vec3 place, normal;
};

enum Point : size_t {
    kHipLp,
    kHipRp,
    kWaist,
    kNeckP,
    kShoulderLp,
    kShoulderRp,
    kTop,  // of the head
    kElbowLp,
    kHandL,
    kElbowRp,
    kHandR,
    kKneeLp,
    kHeelL,
    kToeL,
    kKneeRp,
    kHeelR,
    kToeR,
    kPoints
};

class Body {
public:
    Body(const Pose& pose, const Shape& shape, const Vec3& speed);

    const std::array<Vec3, kPoints>& Places() const { return at_; }
    Vec3 Middle() const { return at_[kWaist]; }
    Vec3 Speed() const;                   // of its middle
    float Rest() const { return rest_; }  // seconds it has lain still
    // `ground` is the height of the road under each point; `walls` stand in its way
    void Step(float seconds, const std::array<float, kPoints>& ground, const std::vector<Plane>& walls,
              const std::vector<Vehicle>& vehicles);
    Pose Now() const;
    bool FaceDown() const;

private:
    struct Link {
        size_t a, b;
        float least, most;
    };
    void Solve(const std::array<float, kPoints>& ground, const std::vector<Plane>& walls);
    void Bend(size_t from, size_t joint, size_t to, const Vec3& way);
    void Settle(float step);  // the body's parts slow down against each other

    Pose first_;
    Shape shape_;
    std::array<Vec3, kPoints> start_{}, at_{}, was_{}, speed_{};
    std::vector<Link> links_;
    std::vector<Link> eases_;  // softly
    int on_ = 0;               // how many of its points lie on the road
    float rest_ = 0;
};

}  // namespace ragdoll
