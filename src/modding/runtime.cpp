#include "modding/runtime.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#include "common/mods.h"
#include "core/log.h"
#include "modding/api.h"
#include "modding/keys.h"
#include "modding/models.h"
#include "modding/objects.h"
#include "modding/screen.h"
#include "modding/script.h"
#include "modding/solids.h"
#include "modding/sounds.h"

using Clock = std::chrono::steady_clock;

namespace modding {

namespace {

struct Crash {
    uint32_t object;
    bool person;
    uint32_t other;
    float speed;
};

std::vector<std::unique_ptr<Script>> g_scripts;
std::vector<Crash> g_crashes;
bool g_known = false;
Place g_place = Place::kMenu;
double g_seconds = 0;
Clock::time_point g_last{}, g_looked{};
std::thread::id g_thread;

bool Drives(Place place) { return place == Place::kCity || place == Place::kRace; }

void Begin(Script& script) {
    LOGI("modding: %s starts", script.folder.c_str());
    if (!script.Start()) return;
    script.Call("start");
    if (Drives(g_place)) script.Call("city");
}

void End(Script& script) {
    script.Call("stop");
    RemoveObjectsOf(&script);
    sounds::StopAllOf(&script);
}

// The list of mods does not change while the game runs: only files are looked at again
void LookForMods() {
    if (!g_enabled || std::exchange(g_known, true)) return;
    for (const mods::Mod& mod : mods::All()) {
        if (!mod.on || !mod.there || !mod.has.scripts) continue;
        const auto root = mods::Of(mod) / mod.has.around;
        models::Begin(root);
        g_scripts.push_back(std::make_unique<Script>(root, mod.folder, mod.name, mod.has.memory));
    }
}

// one that failed too often leaves nothing behind that nobody moves any more
void ClearStopped() {
    for (auto& script : g_scripts) {
        if (script->Runs()) continue;
        RemoveObjectsOf(script.get());
        sounds::StopAllOf(script.get());
    }
}

void LookForChanges() {
    if (Clock::now() - g_looked < std::chrono::seconds(1)) return;
    g_looked = Clock::now();
    for (auto& script : g_scripts) {
        script->Keep();
        if (!script->Changed()) continue;
        End(*script);
        const auto root = script->root;
        const std::string folder = script->folder, name = script->name;
        const bool memory = script->memory;
        models::Forget(root);
        script = nullptr;  // writes what it stored, which the next one reads
        script = std::make_unique<Script>(root, folder, name, memory);
        screen::Tell(name + " starts again");
        Begin(*script);
    }
}

}  // namespace

void Collided(uint32_t object, bool person, uint32_t other, float speed) {
    if (g_crashes.size() < 256) g_crashes.push_back({object, person, other, speed});
}

bool Turning() { return std::this_thread::get_id() == g_thread; }

bool Any() {
    LookForMods();
    return !g_scripts.empty();
}

void Turn(World& world) {
    api::g_turn.world = &world;
    api::g_turn.Forget();
    const Place place = world.Where(), before = std::exchange(g_place, place);
    const auto now = Clock::now();
    const float real =
        g_last == Clock::time_point{} ? 0 : std::min(std::chrono::duration<float>(now - g_last).count(), 0.25f);
    g_last = now;
    const double seconds = world.Seconds();
    const bool playing = Drives(place);
    const float dt = playing ? float(std::clamp(seconds - g_seconds, 0.0, 0.25)) : real;
    g_seconds = seconds;

    keys::Begin();
    screen::Begin();
    if (static bool begun = false; !std::exchange(begun, true))
        for (auto& script : g_scripts) Begin(*script);
    else if (Drives(before) && !playing) {
        for (auto& script : g_scripts) {
            script->Call("leave");
            RemoveObjectsOf(script.get());
            sounds::StopAllOf(script.get());
        }
        world.SetCamera({});
        g_crashes.clear();
    } else if (!Drives(before) && playing) {
        for (auto& script : g_scripts) script->Call("city");
    }
    LookForChanges();

    for (const keys::Press& press : keys::Take())
        for (auto& script : g_scripts) script->Call("key", {press.name, press.down});
    for (const Crash& crash : std::exchange(g_crashes, {}))
        if (const Object* o = FindObject(crash.object))
            for (auto& script : g_scripts)
                if (script.get() == o->owner)
                    script->Call("hit", {double(crash.object), std::string(crash.person ? "person" : "car"),
                                         double(crash.other), double(crash.speed)});
    for (auto& script : g_scripts) script->Call("turn", {double(dt), double(real), playing});
    const bool paused = playing && world.InMenu();
    if (!paused)
        for (auto& script : g_scripts) script->Call("draw");
    ClearStopped();
    screen::End();
    for (Object& o : All()) o.Step(playing ? dt : 0);
    Settle();
    g_thread = std::this_thread::get_id();
    sounds::Listen(world.Camera());
    sounds::Pause(paused);
    api::g_turn.world = nullptr;
}

}  // namespace modding
