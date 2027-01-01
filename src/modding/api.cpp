#include "modding/api.h"

#include <lua.h>
#include <lauxlib.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/log.h"
#include "modding/screen.h"
#include "modding/script.h"

namespace modding::api {

Turn g_turn;

const std::vector<Car>& Turn::Cars() {
    if (!std::exchange(cars_known_, true)) cars_ = world->Cars();
    return cars_;
}

const std::vector<Person>& Turn::People() {
    if (!std::exchange(people_known_, true)) people_ = world->People();
    return people_;
}

const Car* Turn::FindCar(uint32_t id) {
    const auto at = std::ranges::find(Cars(), id, &Car::id);
    return at == cars_.end() ? nullptr : &*at;
}

const Person* Turn::FindPerson(uint32_t id) {
    const auto at = std::ranges::find(People(), id, &Person::id);
    return at == people_.end() ? nullptr : &*at;
}

Vec3 CheckVec(lua_State* L, int at) {
    Vec3 out;
    for (int i = 0; i < 3; i++) {
        out[size_t(i)] = float(luaL_checknumber(L, at + i));
        if (!std::isfinite(out[size_t(i)]) || std::abs(out[size_t(i)]) > 1e7f)
            luaL_error(L, "a number of this vector is no place in the world");
    }
    return out;
}

void PushVec(lua_State* L, const Vec3& v) {
    for (float f : v) lua_pushnumber(L, double(f));
}

namespace {

int Log(lua_State* L) {
    LOGR("mod %s: %s", Script::Of(L).folder.c_str(), luaL_checkstring(L, 1));
    return 0;
}

int Tell(lua_State* L) {
    screen::Tell(luaL_checkstring(L, 1));
    return 0;
}

int Fail(lua_State* L) {
    Script::Of(L).Failed(luaL_checkstring(L, 1));
    return 0;
}

int Read(lua_State* L) {  // (file, whether the mod starts again when it changes)
    std::string text;
    if (!Script::Of(L).ReadText(luaL_checkstring(L, 1), text, lua_toboolean(L, 2))) return 0;
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}

int Stored(lua_State* L) {
    const std::string text = Script::Of(L).Stored();
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}

int Store(lua_State* L) {
    size_t size;
    const char* text = luaL_checklstring(L, 1, &size);
    Script::Of(L).Store(std::string(text, size));
    return 0;
}

int Mod(lua_State* L) {
    const Script& script = Script::Of(L);
    lua_pushstring(L, script.name.c_str());
    lua_pushstring(L, script.folder.c_str());
    lua_pushboolean(L, script.memory);
    return 3;
}

}  // namespace

int Open(lua_State* L) {
    lua_newtable(L);
    constexpr luaL_Reg kFunctions[] = {{"log", Log},       {"tell", Tell},   {"fail", Fail}, {"read", Read},
                                       {"stored", Stored}, {"store", Store}, {"mod", Mod},   {nullptr, nullptr}};
    luaL_setfuncs(L, kFunctions, 0);
    AddGame(L);
    AddObjects(L);
    AddPlayer(L);
    return 1;
}

}  // namespace modding::api
