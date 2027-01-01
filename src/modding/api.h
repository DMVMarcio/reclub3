#pragma once
#include <functional>
#include <vector>

#include "modding/world.h"

struct lua_State;

// What scripts can ask for, as plain functions of numbers and names: the prelude makes the objects out of them that mods
// use. docs/MODDING.md tells of these.
namespace modding {

class Script;

namespace api {

// the game, for as long as a turn of it lasts, and what was asked of it in this turn already
struct Turn {
    World* world = nullptr;
    const std::vector<Car>& Cars();
    const std::vector<Person>& People();
    const Car* FindCar(uint32_t id);
    const Person* FindPerson(uint32_t id);
    void Forget() { cars_known_ = people_known_ = false; }

private:
    std::vector<Car> cars_;
    std::vector<Person> people_;
    bool cars_known_ = false, people_known_ = false;
};
extern Turn g_turn;

int Open(lua_State* L);  // pushes the table of them all

// by topic, each into the table on top of the stack
void AddGame(lua_State* L);     // api_game.cpp: the city, its cars and people, the camera, money, memory
void AddObjects(lua_State* L);  // api_objects.cpp
void AddPlayer(lua_State* L);   // api_player.cpp: sounds, screen, keys

Vec3 CheckVec(lua_State* L, int at);  // three numbers from there on; an error for what is none
void PushVec(lua_State* L, const Vec3& v);

}  // namespace api
}  // namespace modding
