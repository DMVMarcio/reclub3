#pragma once
#include <string>

// Asks for the buttons of a controller one by one, and keeps which is which (input/pad_mapping.h). For one thread.
namespace pad_setup {

enum class Phase {
    Off,
    Choosing,  // the first button pressed tells which controller it is
    Asking,
    Done,
};
enum class Way { Press, Up, Right };  // a stick is pushed two ways, which tells its axes and their directions
struct View {
    Phase phase = Phase::Off;
    std::string name;     // the controller's
    const char* id = "";  // what is asked for: a control, or a stick by "left_stick"
    Way way = Way::Press;
    int step = 0, steps = 0;
};

void Start();
View Update();  // each frame while it is on
void Skip();    // the controller does not have it
void Back();    // asks for the one before again
void Stop();    // before the end it keeps nothing
bool Active();

}  // namespace pad_setup
