#pragma once
#include <memory>

#include "modding/objects.h"

// What of the mods' objects is solid: where a line first meets it and how deep a ball is in it. The game's thread alone.
namespace modding {

// the triangles of a model as it stands without a clip, sorted into boxes within boxes. One for all objects of a model
std::shared_ptr<const Mesh> MeshOf(const std::shared_ptr<const model::Model>& model);

// what lies lower than this is not touched, as wheels climb it: a wall up to `least`, and a slope up to `slope`
struct Above {
    Vec3 place, up;
    float least = 0, slope = 0;
};

// how deep a ball is in the solid part of an object, the way out and where they touch; a depth of 0 for none
struct Touch {
    float depth = 0;
    Vec3 out{}, at{};
};
Touch Touches(const Object& object, const Vec3& place, float radius, const Above* above = nullptr);

// where a line first meets it, as a share of its way, or 2
float Meets(const Object& object, const Vec3& from, const Vec3& to, Vec3& normal);

// the first of all of them, as they stood when the mods' turn ended: for the game, which asks hundreds of times a frame
struct Found {
    float share = 2;
    Vec3 normal{};
    const Object* object = nullptr;  // null for none
};
Found FirstMet(const Vec3& from, const Vec3& to);
void Settle();                           // after that turn
void ForgetSolid(const Object& object);  // it goes

}  // namespace modding
