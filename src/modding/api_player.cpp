// What scripts play, draw on the screen and learn from the player's hands
#include <lua.h>
#include <lauxlib.h>

#include <algorithm>
#include <cmath>

#include "modding/api.h"
#include "modding/keys.h"
#include "modding/screen.h"
#include "modding/script.h"
#include "modding/sounds.h"

namespace modding::api {

namespace {

// (volume, pitch, near, far, place or nothing) from `at` on
sounds::How CheckHow(lua_State* L, int at) {
    sounds::How how{.volume = std::clamp(float(luaL_optnumber(L, at, 1)), 0.0f, 4.0f),
                    .pitch = std::clamp(float(luaL_optnumber(L, at + 1, 1)), 0.05f, 8.0f),
                    .near = std::max(float(luaL_optnumber(L, at + 2, 8)), 0.1f),
                    .far = std::max(float(luaL_optnumber(L, at + 3, 250)), 1.0f)};
    if (!lua_isnoneornil(L, at + 4)) how.place = CheckVec(L, at + 4);
    return how;
}

int SoundPlay(lua_State* L) {  // (file, loops, how)
    Script& script = Script::Of(L);
    const std::string rel = luaL_checkstring(L, 1);
    const std::filesystem::path file = script.Inside(rel);
    if (file.empty()) return luaL_error(L, "%s is not in the mod's folder", rel.c_str());
    sounds::How how = CheckHow(L, 3);
    how.loop = lua_toboolean(L, 2);
    bool read = true;
    const uint32_t id = sounds::Play(&script, file, how, read);
    if (!read) return luaL_error(L, "the sound %s cannot be read: .wav, .ogg, .mp3 or .flac", rel.c_str());
    lua_pushinteger(L, id);
    return 1;
}

int SoundChange(lua_State* L) {  // (id, how)
    sounds::Change(uint32_t(luaL_checkinteger(L, 1)), CheckHow(L, 2));
    return 0;
}

int SoundStop(lua_State* L) {
    sounds::Stop(uint32_t(luaL_checkinteger(L, 1)));
    return 0;
}

int SoundPlaying(lua_State* L) {
    lua_pushboolean(L, sounds::Playing(uint32_t(luaL_checkinteger(L, 1))));
    return 1;
}

uint32_t CheckColour(lua_State* L, int at) {  // red, green, blue and alpha, 0 to 1
    uint32_t out = 0;
    for (int i = 0; i < 4; i++)
        out |= uint32_t(std::clamp(luaL_optnumber(L, at + i, 1), 0.0, 1.0) * 255 + 0.5) << (i * 8);
    return out;
}

float Number(lua_State* L, int at, double other) {
    const double n = luaL_optnumber(L, at, other);
    return std::isfinite(n) ? float(std::clamp(n, -1e5, 1e5)) : 0;
}

int Text(lua_State* L) {  // (text, x, y, size, align, colour)
    size_t size;
    const char* text = luaL_checklstring(L, 1, &size);
    screen::Add({.what = screen::Mark::kText,
                 .x = Number(L, 2, 0),
                 .y = Number(L, 3, 0),
                 .size = Number(L, 4, 24),
                 .align = Number(L, 5, 0),
                 .colour = CheckColour(L, 6),
                 .text = std::string(text, std::min<size_t>(size, 4000))});
    return 0;
}

int Shape(lua_State* L) {  // (what, x, y, w, h, filled, thickness, colour)
    const std::string_view what = luaL_checkstring(L, 1);
    screen::Add({.what = what == "line"     ? screen::Mark::kLine
                         : what == "circle" ? screen::Mark::kRound
                                            : screen::Mark::kBox,
                 .filled = bool(lua_toboolean(L, 6)),
                 .x = Number(L, 2, 0),
                 .y = Number(L, 3, 0),
                 .w = Number(L, 4, 0),
                 .h = Number(L, 5, 0),
                 .size = Number(L, 7, 2),
                 .colour = CheckColour(L, 8)});
    return 0;
}

int Width(lua_State* L) {
    lua_pushnumber(L, double(screen::Width()));
    return 1;
}

int KeyDown(lua_State* L) {
    lua_pushboolean(L, keys::Down(luaL_checkstring(L, 1)));
    return 1;
}

int Control(lua_State* L) {
    lua_pushnumber(L, double(keys::Control(luaL_checkstring(L, 1))));
    return 1;
}

int Push(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    if (!keys::Push(name, float(luaL_optnumber(L, 2, 1)))) return luaL_error(L, "there is no control \"%s\"", name);
    return 0;
}

int Hold(lua_State* L) {
    keys::Hold(lua_toboolean(L, 1));
    return 0;
}

}  // namespace

void AddPlayer(lua_State* L) {
    constexpr luaL_Reg kFunctions[] = {{"sound_play", SoundPlay},
                                       {"sound_change", SoundChange},
                                       {"sound_stop", SoundStop},
                                       {"sound_playing", SoundPlaying},
                                       {"text", Text},
                                       {"shape", Shape},
                                       {"width", Width},
                                       {"key_down", KeyDown},
                                       {"control", Control},
                                       {"push", Push},
                                       {"hold", Hold},
                                       {nullptr, nullptr}};
    luaL_setfuncs(L, kFunctions, 0);
}

}  // namespace modding::api
