// What scripts ask of the game itself: where it is, its cars and people, the camera, money and memory
#include <lua.h>
#include <lauxlib.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "modding/api.h"
#include "modding/objects.h"
#include "modding/script.h"
#include "modding/solids.h"

namespace modding::api {

namespace {

World& Game() { return *g_turn.world; }

int Number(lua_State* L, double n) {
    lua_pushnumber(L, n);
    return 1;
}

int Vec(lua_State* L, const Vec3& v) {
    PushVec(L, v);
    return 3;
}

int State(lua_State* L) {  // place, city, seconds, paused, hour, weather
    constexpr const char* kPlaces[] = {"menu", "garage", "city", "race"};
    lua_pushstring(L, kPlaces[size_t(Game().Where())]);
    lua_pushinteger(L, Game().City());
    lua_pushnumber(L, Game().Seconds());
    lua_pushboolean(L, Game().InMenu());
    lua_pushinteger(L, Game().Hour());
    lua_pushinteger(L, Game().Weather());
    return 6;
}

int NextSky(lua_State* L) {
    Game().NextSky(int(luaL_checkinteger(L, 1)), int(luaL_checkinteger(L, 2)));
    return 0;
}

int Pace(lua_State* L) {
    Game().SetPace(std::clamp(float(luaL_checknumber(L, 1)), 0.05f, 4.0f));
    return 0;
}

// the first thing on the way: its place, its side and the object it is, if one of ours
int Ray(lua_State* L) {
    const Vec3 from = CheckVec(L, 1), to = CheckVec(L, 4);
    const uint32_t but = uint32_t(luaL_optinteger(L, 7, 0));
    std::optional<Hit> hit = Game().Between(from, to);
    const Vec3 way = to - from;
    const float length = Dot(way, way);
    float share = hit && length > 0 ? Dot(hit->place - from, way) / length : 2;
    uint32_t object = 0;
    for (const Object& o : All()) {
        Vec3 normal{};
        if (o.id == but) continue;
        if (const float at = Meets(o, from, to, normal); at < share)
            share = at, object = o.id, hit = Hit{from + way * at, normal};
    }
    if (!hit) return 0;
    PushVec(L, hit->place);
    PushVec(L, hit->normal);
    lua_pushinteger(L, object);
    return 7;
}

int Cars(lua_State* L) {
    lua_newtable(L);
    lua_Integer i = 0;
    for (const Car& car : g_turn.Cars()) {
        lua_pushinteger(L, car.id);
        lua_rawseti(L, -2, ++i);
    }
    return 1;
}

int CarGet(lua_State* L) {
    const Car* car = g_turn.FindCar(uint32_t(luaL_checkinteger(L, 1)));
    const std::string_view key = luaL_checkstring(L, 2);
    if (!car) return 0;
    if (key == "position") return Vec(L, car->place);
    if (key == "velocity") return Vec(L, car->velocity);
    if (key == "spin") return Vec(L, car->spin);
    if (key == "forward") return Vec(L, car->ahead);
    if (key == "up") return Vec(L, car->up);
    if (key == "right") return Vec(L, car->across);
    if (key == "low") return Vec(L, car->low);
    if (key == "high") return Vec(L, car->high);
    if (key == "kind") {
        constexpr const char* kKinds[] = {"player", "other", "rival", "traffic"};
        lua_pushstring(L, kKinds[car->kind]);
        return 1;
    }
    if (key == "alive") {
        lua_pushboolean(L, true);
        return 1;
    }
    return 0;
}

int CarMove(lua_State* L) {  // (id, velocity, spin)
    if (const Car* car = g_turn.FindCar(uint32_t(luaL_checkinteger(L, 1)))) {
        Vec3 velocity = CheckVec(L, 2), spin = CheckVec(L, 5);
        constexpr float kFastest = 300, kFastestSpin = 40;  // metres and radians a second: past that the physics break
        const auto cap = [](Vec3& v, float most) {
            if (const float fast = std::sqrt(Dot(v, v)); fast > most) v = v * (most / fast);
        };
        cap(velocity, kFastest), cap(spin, kFastestSpin);
        Game().SetVelocity(*car, velocity, spin);
        g_turn.Forget();
    }
    return 0;
}

int CarPut(lua_State* L) {  // (id, place, ahead, up)
    if (const Car* car = g_turn.FindCar(uint32_t(luaL_checkinteger(L, 1)))) {
        Game().Put(*car, CheckVec(L, 2), CheckVec(L, 5), CheckVec(L, 8));
        g_turn.Forget();
    }
    return 0;
}

int CarHurt(lua_State* L) {
    if (const Car* car = g_turn.FindCar(uint32_t(luaL_checkinteger(L, 1))))
        Game().Hurt(*car, std::clamp(float(luaL_checknumber(L, 2)), 0.0f, 2.0f),
                    std::clamp(float(luaL_checknumber(L, 3)), 0.0f, 2.0f));
    return 0;
}

int CarShow(lua_State* L) {
    if (const Car* car = g_turn.FindCar(uint32_t(luaL_checkinteger(L, 1)))) Game().Show(*car, lua_toboolean(L, 2));
    return 0;
}

int CarRemove(lua_State* L) {
    const Car* car = g_turn.FindCar(uint32_t(luaL_checkinteger(L, 1)));
    lua_pushboolean(L, car && Game().Remove(*car));
    g_turn.Forget();
    return 1;
}

int CarSpawn(lua_State* L) {  // (model from 1 on or 0 for any, place, ahead)
    const uint32_t models = Game().Models(), which = uint32_t(luaL_checkinteger(L, 1));
    if (!models) return 0;
    const auto made =
        Game().Spawn(which ? std::optional((which - 1) % models) : std::nullopt, CheckVec(L, 2), CheckVec(L, 5));
    g_turn.Forget();
    if (!made) return 0;
    lua_pushinteger(L, *made);
    return 1;
}

int CarModels(lua_State* L) { return Number(L, Game().Models()); }

int People(lua_State* L) {
    lua_newtable(L);
    lua_Integer i = 0;
    for (const Person& person : g_turn.People()) {
        lua_pushinteger(L, person.id);
        lua_rawseti(L, -2, ++i);
    }
    return 1;
}

int PersonGet(lua_State* L) {
    const Person* person = g_turn.FindPerson(uint32_t(luaL_checkinteger(L, 1)));
    const std::string_view key = luaL_checkstring(L, 2);
    if (!person) return 0;
    if (key == "position") return Vec(L, person->place);
    if (key == "forward") return Vec(L, person->ahead);
    if (key == "alive") {
        lua_pushboolean(L, true);
        return 1;
    }
    return 0;
}

int PersonKnock(lua_State* L) {
    if (const Person* person = g_turn.FindPerson(uint32_t(luaL_checkinteger(L, 1))))
        Game().Knock(*person, CheckVec(L, 2));
    return 0;
}

int CameraGet(lua_State* L) {  // place, ahead, up, across, degrees from top to bottom
    const View view = Game().Camera();
    for (const Vec3& v : {view.place, view.ahead, view.up, view.across}) PushVec(L, v);
    lua_pushnumber(L, double(std::atan(view.high) * 2 * 57.29578f));
    return 13;
}

Vec3 Unit(const Vec3& v, const Vec3& other) {
    const float length = std::sqrt(Dot(v, v));
    return length > 1e-5f ? v * (1 / length) : other;
}

Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

int CameraSet(lua_State* L) {  // (place, ahead, degrees it leans), or nothing to give it back
    if (lua_isnoneornil(L, 1)) {
        Game().SetCamera({});
        return 0;
    }
    View view;
    view.place = CheckVec(L, 1);
    view.ahead = Unit(CheckVec(L, 4), {0, 0, 1});
    const Vec3 flat = Unit(Cross({0, 1, 0}, view.ahead), {1, 0, 0}), over = Cross(view.ahead, flat);
    const float lean = float(luaL_optnumber(L, 7, 0)) / 57.29578f;
    view.across = flat * -std::cos(lean) + over * std::sin(lean);  // to the right as it is seen
    view.up = Cross(view.across, view.ahead);
    Game().SetCamera(view);
    return 0;
}

int Money(lua_State* L) { return Number(L, double(Game().Money())); }

int Give(lua_State* L) {
    Game().Give(int32_t(std::clamp(luaL_checknumber(L, 1), -999999999.0, 999999999.0)));
    return 0;
}

void AskMemory(lua_State* L) {
    if (!Script::Of(L).memory) luaL_error(L, "the game's memory needs the line  memory = true  in mod.toml");
}

int Peek(lua_State* L) {  // (address, kind)
    AskMemory(L);
    const uint32_t address = uint32_t(luaL_checkinteger(L, 1));
    const std::string_view kind = luaL_checkstring(L, 2);
    uint8_t bytes[4] = {};
    const uint32_t size = kind == "u8" || kind == "i8" ? 1 : kind == "u16" || kind == "i16" ? 2 : 4;
    if (!Game().Read(address, bytes, size)) return 0;
    const auto as = [&]<typename T>(T value) {
        std::memcpy(&value, bytes, sizeof(T));
        return value;
    };
    if (kind == "float") return Number(L, double(as(0.0f)));
    lua_pushinteger(L, kind == "i8"    ? lua_Integer(as(int8_t(0)))
                       : kind == "u8"  ? lua_Integer(as(uint8_t(0)))
                       : kind == "i16" ? lua_Integer(as(int16_t(0)))
                       : kind == "u16" ? lua_Integer(as(uint16_t(0)))
                       : kind == "i32" ? lua_Integer(as(int32_t(0)))
                                       : lua_Integer(as(uint32_t(0))));
    return 1;
}

int Poke(lua_State* L) {  // (address, kind, value)
    AskMemory(L);
    const uint32_t address = uint32_t(luaL_checkinteger(L, 1));
    const std::string_view kind = luaL_checkstring(L, 2);
    bool done;
    if (kind == "float") {
        const float value = float(luaL_checknumber(L, 3));
        done = Game().Write(address, &value, 4);
    } else {
        const uint32_t value = uint32_t(luaL_checkinteger(L, 3));
        done = Game().Write(address, &value, kind == "u8" || kind == "i8" ? 1 : kind == "u16" || kind == "i16" ? 2 : 4);
    }
    lua_pushboolean(L, done);
    return 1;
}

}  // namespace

void AddGame(lua_State* L) {
    constexpr luaL_Reg kFunctions[] = {{"state", State},
                                       {"next_sky", NextSky},
                                       {"pace", Pace},
                                       {"ray", Ray},
                                       {"cars", Cars},
                                       {"car_get", CarGet},
                                       {"car_move", CarMove},
                                       {"car_put", CarPut},
                                       {"car_hurt", CarHurt},
                                       {"car_show", CarShow},
                                       {"car_remove", CarRemove},
                                       {"car_spawn", CarSpawn},
                                       {"car_models", CarModels},
                                       {"people", People},
                                       {"person_get", PersonGet},
                                       {"person_knock", PersonKnock},
                                       {"camera_get", CameraGet},
                                       {"camera_set", CameraSet},
                                       {"money", Money},
                                       {"give", Give},
                                       {"peek", Peek},
                                       {"poke", Poke},
                                       {nullptr, nullptr}};
    luaL_setfuncs(L, kFunctions, 0);
}

}  // namespace modding::api
