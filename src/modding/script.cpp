#include "modding/script.h"

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <utility>

#include "common/mods.h"
#include "common/paths.h"
#include "core/log.h"
#include "modding/api.h"
#include "modding/prelude.h"
#include "modding/screen.h"

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace modding {

namespace {

constexpr size_t kMostMemory = size_t(256) << 20, kMostText = size_t(32) << 20, kMostStored = size_t(4) << 20;
constexpr int kLook = 50000;  // instructions between two looks at the clock
constexpr auto kLongest = std::chrono::milliseconds(1000), kLongestStart = std::chrono::milliseconds(5000);
constexpr int kMostFailures = 20;
const char kEmit = 0;  // its address names the prelude's way in, in Lua's registry

// the message with the lines it came by, those of the mod alone
int Explain(lua_State* L) {
    const char* what = lua_tostring(L, 1);
    luaL_traceback(L, L, what ? what : "error", 1);
    return 1;
}

bool ReadWhole(const fs::path& file, size_t most, std::string& out) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in || size_t(in.tellg()) > most) return false;
    out.resize(size_t(in.tellg()));
    in.seekg(0);
    in.read(out.data(), std::streamsize(out.size()));
    return bool(in);
}

fs::path StoredFile(const std::string& folder) {
    return mods::Into() / L".saved" / (paths::From(folder).filename().wstring() + L".txt");
}

}  // namespace

Script::Script(fs::path root_, std::string folder_, std::string name_, bool memory_)
    : root(std::move(root_)), folder(std::move(folder_)), name(std::move(name_)), memory(memory_) {
    ReadWhole(StoredFile(folder), kMostStored, stored_);
}

Script::~Script() {
    Keep();
    if (lua_) lua_close(lua_);
}

Script& Script::Of(lua_State* L) { return **static_cast<Script**>(lua_getextraspace(L)); }

void* Script::Allocate(void* self, void* block, size_t old_size, size_t size) {
    Script& script = *static_cast<Script*>(self);
    if (!block) old_size = 0;  // it says the kind of thing in that case
    if (!size) {
        std::free(block);
        script.used_ -= old_size;
        return nullptr;
    }
    if (size > old_size && script.used_ + (size - old_size) > kMostMemory) return nullptr;
    void* out = std::realloc(block, size);
    if (out) script.used_ += size - old_size;
    return out;
}

void Script::Watch(lua_State* L, lua_Debug*) {
    if (Clock::now() < Of(L).until_) return;
    // a pcall would catch this: from now on it comes at every instruction, until the script is out of all of them
    lua_sethook(L, Watch, LUA_MASKCOUNT, 1);
    luaL_error(L, "the script took too long: is there a loop without an end, or without a wait()?");
}

bool Script::Run(int args) {
    const int base = lua_gettop(lua_) - args;
    lua_pushcfunction(lua_, Explain);
    lua_insert(lua_, base);
    lua_sethook(lua_, Watch, LUA_MASKCOUNT, kLook);
    const bool fine = lua_pcall(lua_, args, 1, base) == LUA_OK;
    lua_sethook(lua_, nullptr, 0, 0);
    lua_remove(lua_, base);
    if (!fine) {
        const char* what = lua_tostring(lua_, -1);
        Failed(what ? what : "error");
        lua_pop(lua_, 1);
    }
    return fine;
}

void Script::Failed(const std::string& what) {
    const std::string shown = what.substr(0, what.find("\nstack traceback:"));
    LOGW("mod %s: %s", folder.c_str(), what.c_str());
    screen::Tell(name + ": " + shown);
    if (++failures_ < kMostFailures || stopped_) return;
    stopped_ = true;
    LOGW("mod %s: stopped after %d errors", folder.c_str(), failures_);
    screen::Tell(name + ": stopped after too many errors. It starts again when one of its scripts is saved.");
}

bool Script::Start() {
    until_ = Clock::now() + kLongestStart;
    lua_ = lua_newstate(Allocate, this);
    if (!lua_) return false;
    *static_cast<Script**>(lua_getextraspace(lua_)) = this;
    const lua_CFunction libraries = [](lua_State* L) {
        constexpr luaL_Reg kLibraries[] = {{LUA_GNAME, luaopen_base},       {LUA_COLIBNAME, luaopen_coroutine},
                                           {LUA_TABLIBNAME, luaopen_table}, {LUA_STRLIBNAME, luaopen_string},
                                           {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8}};
        for (const luaL_Reg& library : kLibraries) {
            luaL_requiref(L, library.name, library.func, 1);
            lua_pop(L, 1);
        }
        // files and compiled code, which Lua does not check
        for (const char* gone : {"dofile", "loadfile", "collectgarbage"}) {
            lua_pushnil(L);
            lua_setglobal(L, gone);
        }
        lua_getglobal(L, LUA_STRLIBNAME);
        lua_pushnil(L);
        lua_setfield(L, -2, "dump");
        return 0;
    };
    lua_pushcfunction(lua_, libraries);
    if (!Run(0)) return false;
    lua_pop(lua_, 1);
    const std::string_view prelude = prelude::kText;
    if (luaL_loadbufferx(lua_, prelude.data(), prelude.size(), "=ReClub", "t") != LUA_OK) {
        Failed(lua_tostring(lua_, -1));
        return false;
    }
    lua_pushcfunction(lua_, api::Open);
    if (!Run(0) || !Run(1)) return false;  // the prelude with our functions; it gives back its way in
    lua_rawsetp(lua_, LUA_REGISTRYINDEX, &kEmit);

    std::string text;
    if (!ReadText("scripts/main.lua", text, true)) {
        Failed("scripts/main.lua cannot be read");
        return false;
    }
    if (luaL_loadbufferx(lua_, text.data(), text.size(), "@scripts/main.lua", "t") != LUA_OK) {
        Failed(lua_tostring(lua_, -1));
        lua_pop(lua_, 1);
        return false;
    }
    if (!Run(0)) return false;
    lua_pop(lua_, 1);
    return true;
}

void Script::Call(const char* event, std::initializer_list<Value> args) {
    if (!Runs()) return;
    until_ = Clock::now() + kLongest;
    lua_rawgetp(lua_, LUA_REGISTRYINDEX, &kEmit);
    lua_pushstring(lua_, event);
    for (const Value& value : args) {
        if (const auto* number = std::get_if<double>(&value))
            lua_pushnumber(lua_, *number);
        else if (const auto* flag = std::get_if<bool>(&value))
            lua_pushboolean(lua_, *flag);
        else
            lua_pushstring(lua_, std::get<std::string>(value).c_str());
    }
    if (Run(int(args.size()) + 1)) lua_pop(lua_, 1);
}

bool Script::Changed() const {
    for (const auto& [file, when] : files_) {
        std::error_code ec;
        const auto now = fs::last_write_time(file, ec);
        if (!ec && now != when) return true;
    }
    return false;
}

fs::path Script::Inside(const std::string& rel) const {
    const fs::path path = paths::From(rel).lexically_normal();
    if (path.empty() || path.has_root_path() || path.wstring().find(L':') != std::wstring::npos) return {};
    std::error_code ec;
    // a link in the folder may lead elsewhere
    const fs::path base = fs::weakly_canonical(root, ec), whole = fs::weakly_canonical(base / path, ec);
    const fs::path back = whole.lexically_relative(base);
    return ec || back.empty() || *back.begin() == L".." ? fs::path{} : whole;
}

bool Script::ReadText(const std::string& rel, std::string& out, bool watch) {
    const fs::path file = Inside(rel);
    if (file.empty()) return false;
    std::error_code ec;
    if (watch) files_[file] = fs::last_write_time(file, ec);
    return ReadWhole(file, kMostText, out);
}

std::string Script::Stored() const { return stored_; }

void Script::Store(std::string text) {
    if (text == stored_ || text.size() > kMostStored) return;
    stored_ = std::move(text);
    kept_ = false;
}

void Script::Keep() {
    if (std::exchange(kept_, true)) return;
    const fs::path file = StoredFile(folder), fresh = file.wstring() + L".new";
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    {
        std::ofstream out(fresh, std::ios::binary);
        out.write(stored_.data(), std::streamsize(stored_.size()));
        if (!out) return;
    }
    fs::rename(fresh, file, ec);
    if (ec) LOGW("mod %s: what it stores cannot be written", folder.c_str());
}

}  // namespace modding
