#pragma once
#include <imgui.h>

// The pages of rows: every option of the port, with what each one does beside them.
namespace launcher::option_page {

enum class Group { Graphics, Display, System };
void Draw(Group group, ImVec2 from, ImVec2 size);

}  // namespace launcher::option_page
