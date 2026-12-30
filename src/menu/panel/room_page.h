#pragma once
#include <imgui.h>

#include <string>

#include "common/party.h"

// The panel's page of the room: creating one or joining a friend's, who is in it, and what to do together.
namespace room_page {

bool Draw(ImVec2 from, ImVec2 size);  // false once the player is taken somewhere, to be seen without the panel

// a proposal in words, for the notice over the game too
std::string ProposedBy(const party::Proposal& proposal);
std::string Proposed(const party::Proposal& proposal);
void Votes(ImDrawList* list, ImVec2 at, const party::Room& room);  // at's y is the middle of the line

}  // namespace room_page
