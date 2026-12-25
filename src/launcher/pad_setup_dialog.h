#pragma once

// The window over the pages that asks for a controller's buttons one by one, on the drawing of one (input/pad_setup.h).
namespace launcher::pad_setup_dialog {

void Start();
bool Open();
void Dialog();  // a window of its own, after the page's

}  // namespace launcher::pad_setup_dialog
