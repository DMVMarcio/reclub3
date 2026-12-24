#include "input/active_device.h"

#include <atomic>

#include "core/input.h"
#include "input/controller.h"

namespace active_device {

namespace {

enum class Device { Unknown, Controller, Keyboard };
std::atomic<Device> g_device = Device::Unknown;

}  // namespace

void Seen(const input::Pad& controller, bool key_pressed) {
    if (key_pressed)
        g_device = Device::Keyboard;
    else if (!controller::PressedButton(controller).empty())
        g_device = Device::Controller;
}

bool Keyboard() {
    Device device = g_device;
    return device == Device::Unknown ? !input::AnyController() : device == Device::Keyboard;
}

}  // namespace active_device
