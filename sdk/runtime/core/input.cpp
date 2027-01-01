// controllers through SDL: Xbox, PlayStation and Switch pads read into the console controller's report
#include "core/input.h"

#include <algorithm>
#include <atomic>
#include <iterator>
#include <map>
#include <mutex>
#include <utility>

#include <SDL3/SDL.h>

#include "app/app.h"
#include "core/log.h"

namespace input {

namespace {

// a controller takes the lowest free port when it is plugged in and keeps it until it is unplugged
std::mutex g_lock;
bool g_sdl = false;
SDL_Gamepad* g_pads[4] = {};
std::atomic<Kind> g_kinds[4] = {};
std::map<SDL_JoystickID, SDL_Joystick*> g_devices;  // every one, open

Kind MakeOf(SDL_Gamepad* pad) {
    switch (SDL_GetRealGamepadType(pad)) {
    case SDL_GAMEPAD_TYPE_PS3: return Kind::PlayStation3;
    case SDL_GAMEPAD_TYPE_PS4: return Kind::PlayStation4;
    case SDL_GAMEPAD_TYPE_PS5: return Kind::PlayStation5;
    default: return Kind::Xbox;
    }
}

Device Describe(SDL_JoystickID id, SDL_Joystick* joystick) {
    Device d;
    d.id = id;
    char model[33];
    SDL_GUIDToString(SDL_GetJoystickGUID(joystick), model, sizeof(model));
    d.model = model;
    if (const char* name = SDL_GetJoystickName(joystick)) d.name = name;
    d.vendor = SDL_GetJoystickVendor(joystick);
    d.product = SDL_GetJoystickProduct(joystick);
    SDL_JoystickType type = SDL_GetJoystickType(joystick);
    d.wheel = type != SDL_JOYSTICK_TYPE_UNKNOWN && type != SDL_JOYSTICK_TYPE_GAMEPAD &&
              type != SDL_JOYSTICK_TYPE_ARCADE_STICK && type != SDL_JOYSTICK_TYPE_ARCADE_PAD;
    for (int i = 0; i < SDL_GetNumJoystickButtons(joystick); i++) d.buttons.push_back(SDL_GetJoystickButton(joystick, i));
    for (int i = 0; i < SDL_GetNumJoystickAxes(joystick); i++) d.axes.push_back(SDL_GetJoystickAxis(joystick, i));
    for (int i = 0; i < SDL_GetNumJoystickHats(joystick); i++) d.hats.push_back(SDL_GetJoystickHat(joystick, i));
    return d;
}

bool MapLocked(SDL_JoystickID id, const std::string& mapping) {
    if (SDL_SetGamepadMapping(id, ("none,*," + mapping).c_str())) return true;
    LOGR("input: a mapping was refused, %s: %s", SDL_GetError(), mapping.c_str());
    return false;
}

void AskMapping(SDL_JoystickID id, bool used) {
    auto found = g_devices.find(id);
    if (found == g_devices.end() || !app::kGame.mapping) return;
    std::string mapping = app::kGame.mapping(Describe(id, found->second), used);
    if (!mapping.empty()) MapLocked(id, mapping);
}

void AddDevice(SDL_JoystickID id) {
    if (g_devices.contains(id)) return;
    SDL_Joystick* joystick = SDL_OpenJoystick(id);
    if (!joystick) return;
    g_devices[id] = joystick;
    Device d = Describe(id, joystick);
    LOGI("input: %s, %04x:%04x, %zu buttons, %zu axes, %zu hats%s", d.name.c_str(), d.vendor, d.product, d.buttons.size(),
         d.axes.size(), d.hats.size(), SDL_IsGamepad(id) ? "" : ", unknown");
    AskMapping(id, false);
}

void RemoveDevice(SDL_JoystickID id) {
    auto found = g_devices.find(id);
    if (found == g_devices.end()) return;
    SDL_CloseJoystick(found->second);
    g_devices.erase(found);
}

void AddPad(SDL_JoystickID id) {
    for (SDL_Gamepad* pad : g_pads)
        if (pad && SDL_GetGamepadID(pad) == id) return;
    SDL_Gamepad** slot = std::find(std::begin(g_pads), std::end(g_pads), nullptr);
    if (slot == std::end(g_pads)) return;
    *slot = SDL_OpenGamepad(id);
    const char* name = *slot ? SDL_GetGamepadName(*slot) : SDL_GetError();
    if (*slot) g_kinds[slot - g_pads] = MakeOf(*slot);
    LOGI("input: controller %d %s: %s", int(slot - g_pads) + 1, *slot ? "plugged in" : "failed to open", name ? name : "");
}

void RemovePad(SDL_JoystickID id) {
    for (int i = 0; i < 4; i++) {
        if (!g_pads[i] || SDL_GetGamepadID(g_pads[i]) != id) continue;
        SDL_CloseGamepad(g_pads[i]);
        g_pads[i] = nullptr;
        g_kinds[i] = Kind::Xbox;
        LOGI("input: controller %d unplugged", i + 1);
    }
}

// once a millisecond at most, however many ports and threads read
void UpdatePads() {
    static uint64_t last = 0;
    uint64_t now = SDL_GetTicks();
    if (!g_sdl || now == last) return;
    last = now;
#ifdef _WIN32
    SDL_PumpEvents();
#else
    SDL_UpdateJoysticks();  // the other events are the window's (linux/window.cpp), on its own thread
#endif
    SDL_Event e;
    while (SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_FINGER_DOWN - 1) == 1) {
        if (e.type == SDL_EVENT_JOYSTICK_ADDED) AddDevice(e.jdevice.which);
        else if (e.type == SDL_EVENT_JOYSTICK_REMOVED) RemoveDevice(e.jdevice.which);
        else if (e.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN && !SDL_IsGamepad(e.jbutton.which)) AskMapping(e.jbutton.which, true);
        else if (e.type == SDL_EVENT_GAMEPAD_ADDED) AddPad(e.gdevice.which);
        else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) RemovePad(e.gdevice.which);
    }
}

}  // namespace

void Init() {
    if (g_sdl) return;  // started already for the game code window
    // HIDAPI takes PlayStation and Switch pads, XInput those of the Xbox and DirectInput every other make: SDL's list
    // of them is by its buttons. WGI is for what is left. Without XInput, DirectInput would take the Xbox ones too and
    // read both triggers as one axis. Reads come from the guest's threads, so SDL's own thread takes the device notices.
    SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_WGI, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
    SDL_SetHint(SDL_HINT_XINPUT_ENABLED, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_DIRECTINPUT, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        LOGE("input: SDL failed to start, no controllers: %s", SDL_GetError());
        return;
    }
    int v = SDL_GetVersion();
    LOGI("input: SDL %d.%d.%d", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v));
    std::lock_guard lock(g_lock);
    g_sdl = true;
    int count = 0;
    if (SDL_JoystickID* ids = SDL_GetJoysticks(&count)) {
        for (int i = 0; i < count; i++) AddDevice(ids[i]);
        SDL_free(ids);
    }
    if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; i++) AddPad(ids[i]);
        SDL_free(ids);
    }
}

Pad Read(int port) {
    Pad p;
    {
        std::lock_guard lock(g_lock);
        UpdatePads();
        if (SDL_Gamepad* pad = port >= 0 && port < 4 ? g_pads[port] : nullptr) {
            p.connected = true;
            constexpr SDL_GamepadButton kButtons[] = {
                SDL_GAMEPAD_BUTTON_DPAD_UP,   SDL_GAMEPAD_BUTTON_DPAD_DOWN,  SDL_GAMEPAD_BUTTON_DPAD_LEFT,
                SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_START,     SDL_GAMEPAD_BUTTON_BACK,
                SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK};
            for (int i = 0; i < 8; i++) p.buttons |= uint16_t(SDL_GetGamepadButton(pad, kButtons[i]) << i);
            // A B X Y black white
            constexpr SDL_GamepadButton kAnalog[] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST,
                                                     SDL_GAMEPAD_BUTTON_WEST,  SDL_GAMEPAD_BUTTON_NORTH,
                                                     SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER};
            for (int i = 0; i < 6; i++) p.analog[i] = SDL_GetGamepadButton(pad, kAnalog[i]) ? 0xFF : 0;
            auto axis = [&](SDL_GamepadAxis a) { return int(SDL_GetGamepadAxis(pad, a)); };
            // 0 to 32767 into 0 to 255
            p.analog[6] = uint8_t(std::max(axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER), 0) >> 7);
            p.analog[7] = uint8_t(std::max(axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER), 0) >> 7);
            // SDL's sticks have y down
            // not plain negation: -32768 has no positive
            p.lx = int16_t(axis(SDL_GAMEPAD_AXIS_LEFTX));
            p.ly = int16_t(-1 - axis(SDL_GAMEPAD_AXIS_LEFTY));
            p.rx = int16_t(axis(SDL_GAMEPAD_AXIS_RIGHTX));
            p.ry = int16_t(-1 - axis(SDL_GAMEPAD_AXIS_RIGHTY));
        }
    }
    return p;
}

Pad Poll(int port) {
    Pad p = Read(port);
    if (app::kGame.pad) app::kGame.pad(port, p);
    return p;
}

bool AnyController() { return SDL_HasGamepad(); }

uint16_t HeldOnAnyController() {
    constexpr std::pair<SDL_GamepadButton, uint16_t> kFaceButtons[] = {
        {SDL_GAMEPAD_BUTTON_SOUTH, 0x1000}, {SDL_GAMEPAD_BUTTON_EAST, 0x2000},
        {SDL_GAMEPAD_BUTTON_WEST, 0x4000},  {SDL_GAMEPAD_BUTTON_NORTH, 0x8000}};
    std::lock_guard lock(g_lock);
    UpdatePads();
    uint16_t held = 0;
    for (SDL_Gamepad* pad : g_pads)
        for (auto [button, mask] : kFaceButtons)
            if (pad && SDL_GetGamepadButton(pad, button)) held |= mask;
    return held;
}

Kind KindOf(int port) { return port >= 0 && port < 4 ? g_kinds[port].load(std::memory_order_relaxed) : Kind::Xbox; }

std::vector<Device> Devices() {
    std::lock_guard lock(g_lock);
    UpdatePads();
    std::vector<Device> out;
    for (auto [id, joystick] : g_devices) out.push_back(Describe(id, joystick));
    return out;
}

bool Map(uint32_t device, const std::string& mapping) {
    std::lock_guard lock(g_lock);
    return MapLocked(device, mapping);
}

// the motors run until set again
void Rumble(int port, uint16_t left, uint16_t right) {
    if (app::kGame.rumble) app::kGame.rumble(port, left, right);
    std::lock_guard lock(g_lock);
    if (port >= 0 && port < 4 && g_pads[port]) SDL_RumbleGamepad(g_pads[port], left, right, 0);
}

}  // namespace input
