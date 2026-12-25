#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace input {

// the console controller's report, analog buttons are 0-255
struct Pad {
    bool connected = false;
    uint16_t buttons = 0;  // dpad up/down/left/right, start, back, left thumb, right thumb
    uint8_t analog[8] = {};  // A B X Y black white left trigger right trigger
    int16_t lx = 0, ly = 0, rx = 0, ry = 0;
};

// what a controller has drawn on its buttons
enum class Kind { Xbox, PlayStation3, PlayStation4, PlayStation5 };

// A game controller of any make as Windows gives it, before anything says which button is which
struct Device {
    uint32_t id = 0;   // of this connection
    std::string model;  // the same for every one of its make, for the settings file
    std::string name;
    uint16_t vendor = 0, product = 0;
    bool wheel = false;  // or a flight stick, a throttle: no gamepad
    std::vector<uint8_t> buttons;  // 1 held
    std::vector<int16_t> axes;
    std::vector<uint8_t> hats;  // bits: 1 up, 2 right, 4 down, 8 left
};

void Init();  // window thread, before boot; the game code window starts it earlier
bool AnyController();  // one is connected
uint16_t HeldOnAnyController();  // face buttons as XINPUT_GAMEPAD_A/B/X/Y masks, GameInfo::pad left out
Pad Read(int port);  // the controller on that port alone
Pad Poll(int port);  // then GameInfo::pad
void Rumble(int port, uint16_t left, uint16_t right);
Kind KindOf(int port);  // cheap enough for every draw

std::vector<Device> Devices();  // all that are plugged in, as they are held now
// which button is which, in the notation of SDL's list without its first two fields ("a:b0,dpup:h0.1,leftx:a0,").
// From now on, for every one of that model
bool Map(uint32_t device, const std::string& mapping);

}  // namespace input
