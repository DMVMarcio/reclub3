#pragma once
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "modding/model.h"
#include "modding/world.h"

// The things mods put in the city: a model, where it stands and how it moves, and what of it is solid. The game's thread
// alone.
namespace modding {

struct Mesh;  // solids.h

struct Solid {
    // kRound: a pillar with round ends. kMesh: the model's own triangles, as it stands without a clip
    enum Shape : uint8_t { kNone, kBox, kRound, kMesh } shape = kNone;
    Vec3 low{}, high{};  // in the model's metres
    std::shared_ptr<const Mesh> mesh;
};

struct Object {
    uint32_t id = 0;
    const void* owner = nullptr;  // the mod whose it is
    std::shared_ptr<const model::Model> model;
    Vec3 place{}, angles{};  // degrees: about the vertical, up and to its side
    Vec3 size{1, 1, 1};
    std::array<float, 4> tint{1, 1, 1, 1};
    float glow = 0;  // light of its own, over what the street gives it
    bool shown = true, shadow = true;
    float far = 0;  // metres to which it is drawn, 0 by its size
    Solid solid;
    float push = 1;  // how hard it throws what it runs into

    model::Playing clip, next;
    float speed = 1, fade = 0, fades = 0;  // of `next` over `clip`, and in how many seconds
    bool loops = true;
    bool ended = false;  // a clip that does not loop came to its end

    Vec3 velocity{};  // as it moved in the last frame, for what it hits
    Vec3 was{};
    uint32_t moved = 0;                // changes with its bones
    std::vector<model::Matrix> nodes;  // as they stand now

    std::array<Vec3, 3> Axes() const;  // across, up and ahead
    model::Matrix World() const;
    void Play(int which, float fade_seconds, bool loop, float pace);
    void Step(float seconds);
};

using Objects = std::list<Object>;
Objects& All();
Object& Spawn(const void* owner, std::shared_ptr<const model::Model> model);
Object* FindObject(uint32_t id);
void RemoveObject(uint32_t id);
void RemoveObjectsOf(const void* owner);

struct OwnedLight : Light {
    uint32_t id = 0;
    const void* owner = nullptr;
};
std::list<OwnedLight>& Lights();

}  // namespace modding
