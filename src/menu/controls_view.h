#pragma once
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "input/controls.h"
#include "input/rebind.h"
#include "menu/canvas.h"
#include "menu/controls_layout.h"

// The picture of the controls screen, by any of its layouts.
namespace controls_view {

using Actions = std::array<std::u16string, controls::kCount>;  // what each control does in the game, may be empty

constexpr int kDeviceRow = -1;

struct View {
    Actions actions;
    rebind::Device device = rebind::Device::Keyboard;
    int selected = kDeviceRow;  // a box, or the device's row
    std::optional<int> part;    // the row in the list of a stick, while it is open
};

enum class Command { Select, Back, Reset, Presets };
struct Prompt {
    char16_t sign;
    const char* text;
    Command command;
};
constexpr Prompt kPrompts[] = {{game_font::kButtonA, "SELECT", Command::Select},
                               {game_font::kButtonB, "GO BACK", Command::Back},
                               {game_font::kButtonX, "RESET", Command::Reset},
                               {game_font::kButtonY, "PRESETS", Command::Presets}};

bool IsStick(const controls_layout::Box& box);
// the controls of a box: one, or a stick's four directions and its click
std::vector<size_t> ControlsOf(const controls_layout::Box& box);
// what a control or a stick does in a race, for when the game does not say; its own name where that is nothing
std::u16string Does(const std::string& id);
// the names of the keys or buttons a box answers to, a stick that moves itself as one
std::vector<std::string> Bindings(rebind::Device device, const controls_layout::Box& box);
bool Listening(rebind::Device device, const controls_layout::Box& box);

void Draw(const Canvas& canvas, const controls_layout::Layout& layout, const View& view);

}  // namespace controls_view
