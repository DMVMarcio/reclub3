// The objects and lights of mods, for their scripts
#include <lua.h>
#include <lauxlib.h>

#include <algorithm>
#include <cmath>
#include <string_view>

#include "modding/api.h"
#include "modding/models.h"
#include "modding/objects.h"
#include "modding/script.h"
#include "modding/solids.h"

namespace modding::api {

namespace {

constexpr size_t kMostObjects = 2000, kMostLights = 200;

Object* Mine(lua_State* L) {
    Object* o = FindObject(uint32_t(luaL_checkinteger(L, 1)));
    return o && o->owner == &Script::Of(L) ? o : nullptr;
}

int New(lua_State* L) {
    const std::string rel = luaL_checkstring(L, 1);
    Script& script = Script::Of(L);
    const std::filesystem::path file = script.Inside(rel);
    if (file.empty()) return luaL_error(L, "%s is not in the mod's folder", rel.c_str());
    std::string why;
    auto model = models::Find(file, why);
    if (!model) return luaL_error(L, "the model %s: %s", rel.c_str(), why.c_str());
    if (All().size() >= kMostObjects) return luaL_error(L, "there are %d objects already", int(kMostObjects));
    Object& o = Spawn(&script, std::move(model));
    o.Step(0);
    lua_pushinteger(L, o.id);
    return 1;
}

int Remove(lua_State* L) {
    if (const Object* o = Mine(L)) RemoveObject(o->id);
    return 0;
}

int Vec(lua_State* L, const Vec3& v) {
    PushVec(L, v);
    return 3;
}

int Get(lua_State* L) {
    const Object* o = Mine(L);
    const std::string_view key = luaL_checkstring(L, 2);
    if (!o) return 0;
    const auto number = [&](double n) { return lua_pushnumber(L, n), 1; };
    const auto flag = [&](bool b) { return lua_pushboolean(L, b), 1; };
    if (key == "position") return Vec(L, o->place);
    if (key == "angles") return Vec(L, o->angles);
    if (key == "scale") return Vec(L, o->size);
    if (key == "velocity") return Vec(L, o->velocity);
    if (key == "low") return Vec(L, o->model->low);
    if (key == "high") return Vec(L, o->model->high);
    if (key == "color") return Vec(L, {o->tint[0], o->tint[1], o->tint[2]});
    if (key == "alpha") return number(double(o->tint[3]));
    if (key == "glow") return number(double(o->glow));
    if (key == "push") return number(double(o->push));
    if (key == "draw_distance") return number(double(o->far));
    if (key == "visible") return flag(o->shown);
    if (key == "shadow") return flag(o->shadow);
    if (key == "alive") return flag(true);
    if (key == "finished") return flag(o->ended);
    if (key == "animation") {
        const int clip = o->next.clip >= 0 ? o->next.clip : o->clip.clip;
        if (clip < 0) return 0;
        return lua_pushstring(L, o->model->clips[size_t(clip)].name.c_str()), 1;
    }
    if (key == "animation_time") return number(double(o->next.clip >= 0 ? o->next.at : o->clip.at));
    if (key == "animation_speed") return number(double(o->speed));
    return 0;
}

int Set(lua_State* L) {
    Object* o = Mine(L);
    const std::string_view key = luaL_checkstring(L, 2);
    if (!o) return 0;
    const auto number = [&] { return float(luaL_checknumber(L, 3)); };
    if (key == "position")
        o->place = CheckVec(L, 3);
    else if (key == "angles")
        o->angles = CheckVec(L, 3);
    else if (key == "scale")
        o->size = CheckVec(L, 3);
    else if (key == "color")
        std::ranges::copy(CheckVec(L, 3), o->tint.begin());
    else if (key == "alpha")
        o->tint[3] = std::clamp(number(), 0.0f, 1.0f);
    else if (key == "glow")
        o->glow = std::max(number(), 0.0f);
    else if (key == "push")
        o->push = std::max(number(), 0.0f);
    else if (key == "draw_distance")
        o->far = std::max(number(), 0.0f);
    else if (key == "visible")
        o->shown = lua_toboolean(L, 3);
    else if (key == "shadow")
        o->shadow = lua_toboolean(L, 3);
    else if (key == "animation_time")
        (o->next.clip >= 0 ? o->next : o->clip).at = number();
    else if (key == "animation_speed")
        o->speed = number();
    else
        return luaL_error(L, "an object has no %s", lua_tostring(L, 2));
    return 0;
}

int MakeSolid(lua_State* L) {  // (id, shape[, low, high])
    Object* o = Mine(L);
    if (!o) return 0;
    const std::string_view shape = luaL_optstring(L, 2, "none");
    if (shape == "none")
        o->solid.shape = Solid::kNone;
    else if (shape == "box")
        o->solid.shape = Solid::kBox;
    else if (shape == "capsule")
        o->solid.shape = Solid::kRound;
    else if (shape == "mesh")
        o->solid.shape = Solid::kMesh, o->solid.mesh = MeshOf(o->model);
    else
        return luaL_error(L, "solid is \"box\", \"capsule\", \"mesh\" or false");
    const bool given = !lua_isnoneornil(L, 3) && o->solid.shape != Solid::kMesh;
    o->solid.low = given ? CheckVec(L, 3) : o->model->low;
    o->solid.high = given ? CheckVec(L, 6) : o->model->high;
    for (size_t i = 0; i < 3; i++)
        if (o->solid.low[i] > o->solid.high[i]) std::swap(o->solid.low[i], o->solid.high[i]);
    return 0;
}

int ClipOf(lua_State* L, const Object& o, int at) {
    if (lua_type(L, at) == LUA_TNUMBER) {
        const lua_Integer n = luaL_checkinteger(L, at);
        if (n >= 1 && size_t(n) <= o.model->clips.size()) return int(n) - 1;
        return luaL_error(L, "the model has %d animations", int(o.model->clips.size()));
    }
    const char* name = luaL_checkstring(L, at);
    const int clip = o.model->ClipNamed(name);
    if (clip < 0) return luaL_error(L, "the model has no animation \"%s\"", name);
    return clip;
}

int Play(lua_State* L) {  // (id, clip or nil, fade, loops, speed)
    Object* o = Mine(L);
    if (!o) return 0;
    const int clip = lua_isnil(L, 2) ? -1 : ClipOf(L, *o, 2);
    o->Play(clip, float(luaL_optnumber(L, 3, 0.25)), lua_isnoneornil(L, 4) || lua_toboolean(L, 4),
            float(luaL_optnumber(L, 5, 1)));
    return 0;
}

int Clips(lua_State* L) {
    lua_newtable(L);
    if (const Object* o = Mine(L))
        for (size_t i = 0; i < o->model->clips.size(); i++) {
            lua_newtable(L);
            lua_pushstring(L, o->model->clips[i].name.c_str());
            lua_setfield(L, -2, "name");
            lua_pushnumber(L, double(o->model->clips[i].length));
            lua_setfield(L, -2, "length");
            lua_rawseti(L, -2, lua_Integer(i + 1));
        }
    return 1;
}

int Bone(lua_State* L) {  // where a node of the model is in the city
    const Object* o = Mine(L);
    if (!o) return 0;
    const int node = o->model->NodeNamed(luaL_checkstring(L, 2));
    if (node < 0 || size_t(node) >= o->nodes.size()) return 0;
    return Vec(L, model::Apply(o->World() * o->nodes[size_t(node)], {0, 0, 0}));
}

int NewLight(lua_State* L) {
    static uint32_t last = 0;
    if (Lights().size() >= kMostLights) return luaL_error(L, "there are %d lights already", int(kMostLights));
    OwnedLight& light = Lights().emplace_back();
    light.id = ++last;
    light.owner = &Script::Of(L);
    lua_pushinteger(L, light.id);
    return 1;
}

int SetLight(lua_State* L) {  // (id, place, colour, reach)
    const auto at = std::ranges::find(Lights(), uint32_t(luaL_checkinteger(L, 1)), &OwnedLight::id);
    if (at == Lights().end() || at->owner != &Script::Of(L)) return 0;
    at->place = CheckVec(L, 2);
    at->colour = CheckVec(L, 5);
    at->reach = std::clamp(float(luaL_checknumber(L, 8)), 0.5f, 300.0f);
    return 0;
}

int RemoveLight(lua_State* L) {
    const uint32_t id = uint32_t(luaL_checkinteger(L, 1));
    std::erase_if(Lights(), [&](const OwnedLight& l) { return l.id == id && l.owner == &Script::Of(L); });
    return 0;
}

}  // namespace

void AddObjects(lua_State* L) {
    constexpr luaL_Reg kFunctions[] = {{"object_new", New},     {"object_remove", Remove},     {"object_get", Get},
                                       {"object_set", Set},     {"object_solid", MakeSolid},   {"object_play", Play},
                                       {"object_clips", Clips}, {"object_bone", Bone},         {"light_new", NewLight},
                                       {"light_set", SetLight}, {"light_remove", RemoveLight}, {nullptr, nullptr}};
    luaL_setfuncs(L, kFunctions, 0);
}

}  // namespace modding::api
