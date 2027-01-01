#include "modding/objects.h"

#include <algorithm>
#include <cmath>

#include "modding/solids.h"

namespace modding {

namespace {

constexpr float kDegree = 3.14159265f / 180;

Objects g_objects;
std::list<OwnedLight> g_lights;
uint32_t g_last = 0;

float Wrap(float at, float length, bool loops) {
    if (length <= 0) return 0;
    if (!loops) return std::clamp(at, 0.0f, length);
    at = std::fmod(at, length);
    return at < 0 ? at + length : at;
}

template <class F>
void EraseIf(const F& goes) {
    std::erase_if(g_objects, [&](const Object& o) {
        if (!goes(o)) return false;
        ForgetSolid(o);
        return true;
    });
}

}  // namespace

std::array<Vec3, 3> Object::Axes() const {
    const float yaw = angles[0] * kDegree, pitch = angles[1] * kDegree, roll = angles[2] * kDegree;
    const float sy = std::sin(yaw), cy = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch), sr = std::sin(roll),
                cr = std::cos(roll);
    const Vec3 flat{cy, 0, -sy}, over{-sy * sp, cp, -cy * sp};  // across and up before it rolls
    return {flat * cr + over * sr, over * cr - flat * sr, {sy * cp, sp, cy * cp}};
}

model::Matrix Object::World() const {
    const std::array<Vec3, 3> axes = Axes();
    model::Matrix m;
    for (size_t r = 0; r < 3; r++) {
        for (size_t c = 0; c < 3; c++) m.rows[r][c] = axes[c][r] * size[c];
        m.rows[r][3] = place[r];
    }
    return m;
}

void Object::Play(int which, float fade_seconds, bool loop, float pace) {
    speed = pace;
    loops = loop;
    ended = false;
    const model::Playing start{which, pace < 0 && which >= 0 ? model->clips[size_t(which)].length : 0.0f};
    if (fade_seconds <= 0) {
        clip = start;
        next = {};
        fade = fades = 0;
        return;
    }
    if (next.clip >= 0 && fade > fades * 0.5f) clip = next;  // the one shown most is left behind
    next = start;
    fade = 0;
    fades = fade_seconds;
}

void Object::Step(float seconds) {
    const auto step = [&](model::Playing& p, bool loop) {
        if (p.clip < 0) return false;
        const float length = model->clips[size_t(p.clip)].length, to = p.at + seconds * speed;
        p.at = Wrap(to, length, loop);
        return !loop && (to >= length || to <= 0) && speed != 0;
    };
    if (next.clip >= 0 || fades > 0) {
        fade += seconds;
        step(clip, true);
        const bool end = step(next, loops);
        if (fade >= fades) {
            clip = next;
            next = {};
            fade = fades = 0;
            ended |= end;
        }
    } else {
        ended |= step(clip, loops);
    }
    if (seconds > 0) velocity = (place - was) * (1 / seconds);
    if (Dot(velocity, velocity) > 200 * 200) velocity = {};  // it was put somewhere else
    was = place;
    if (nodes.empty() || clip.clip >= 0 || next.clip >= 0) {
        nodes = model::Pose(*model, clip, next, fades > 0 ? fade / fades : 0);
        moved++;
    }
}

Objects& All() { return g_objects; }
std::list<OwnedLight>& Lights() { return g_lights; }

Object& Spawn(const void* owner, std::shared_ptr<const model::Model> model) {
    Object& o = g_objects.emplace_back();
    o.id = ++g_last;
    o.owner = owner;
    o.solid = {Solid::kNone, model->low, model->high};
    o.model = std::move(model);
    return o;
}

Object* FindObject(uint32_t id) {
    const auto at = std::ranges::find(g_objects, id, &Object::id);
    return at == g_objects.end() ? nullptr : &*at;
}

void RemoveObject(uint32_t id) {
    EraseIf([&](const Object& o) { return o.id == id; });
}

void RemoveObjectsOf(const void* owner) {
    EraseIf([&](const Object& o) { return o.owner == owner; });
    std::erase_if(g_lights, [&](const OwnedLight& l) { return l.owner == owner; });
}

}  // namespace modding
