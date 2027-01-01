#pragma once
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <string>
#include <variant>

struct lua_State;
struct lua_Debug;

// The script of one mod: Lua 5.4, by itself in a box. It has no way to the computer's files, programs or network, only to
// what api.cpp gives it; it may hold 256 MB and take a second of the game's time at once, and ends with a message in the
// log and on the screen where it does something wrong, never with the game.
namespace modding {

class Script {
public:
    using Value = std::variant<double, bool, std::string>;

    Script(std::filesystem::path root, std::string folder, std::string name, bool memory);
    ~Script();
    Script(const Script&) = delete;
    Script& operator=(const Script&) = delete;

    bool Start();  // runs scripts/main.lua
    void Call(const char* event, std::initializer_list<Value> args = {});
    bool Changed() const;  // one of its files has, since it was read
    bool Runs() const { return lua_ && !stopped_; }
    void Keep();  // what it stores, when it is another thing than before

    // for api.cpp
    static Script& Of(lua_State* L);
    void Failed(const std::string& what);
    std::filesystem::path Inside(const std::string& rel) const;  // empty when it leads out of the mod
    bool ReadText(const std::string& rel, std::string& out, bool watch);
    std::string Stored() const;
    void Store(std::string text);

    const std::filesystem::path root;
    const std::string folder, name;
    const bool memory;  // it asked for the console's memory in mod.toml

private:
    static void* Allocate(void* self, void* block, size_t old_size, size_t size);
    static void Watch(lua_State* L, lua_Debug*);
    bool Run(int args);  // what lies on the stack, with a limit to its time

    lua_State* lua_ = nullptr;
    size_t used_ = 0;
    int failures_ = 0;
    bool stopped_ = false;
    std::chrono::steady_clock::time_point until_{};
    std::map<std::filesystem::path, std::filesystem::file_time_type> files_;
    std::string stored_;
    bool kept_ = true;
};

}  // namespace modding
