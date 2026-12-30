#include "menu/panel/room_notices.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <string>

#include "common/net_words.h"
#include "common/party.h"
#include "core/input.h"
#include "menu/panel/room_page.h"
#include "menu/ui.h"

using namespace ui;

namespace room_notices {

namespace {

std::atomic<uint32_t> g_asked = 0;  // the proposal that waits for the answer of the player here

void Answer(bool yes) {
    if (const uint32_t asked = g_asked.exchange(0)) party::VoteProposal(asked, yes);
}

// a card with a title; foot is the room left for what comes under the text, whose top it gives back
ImVec2 Card(ImDrawList* list, ImVec2 at, float wide, const std::string& title, const std::string& text, ImVec4 colour,
            float foot = 0) {
    const float pad = S(20), high = S(kHeadingHeight + 30) + Measure(kBody, text, wide - pad * 2).y + foot;
    list->AddRectFilled(at, {at.x + wide, at.y + high}, Paint({0.030f, 0.030f, 0.036f, 0.92f}), S(8));
    Heading(list, at, wide, title);
    Write(list, kBody, {at.x + pad, at.y + S(kHeadingHeight + 14)}, Paint(colour), text, wide - pad * 2);
    return {at.x + pad, at.y + high - foot - S(6)};
}

void Waiting(ImDrawList* list, ImVec2 whole) {
    const party::WaitStatus wait = party::CurrentWaitStatus();
    if (!wait.active) return;
    const float wide = S(440);
    const std::string title =
        wait.launching
            ? net_words::Get(net_words::AllReady)
            : net_words::With(net_words::WaitingFor, {std::to_string(wait.ready), std::to_string(wait.total)});
    Card(list, {(whole.x - wide) / 2, S(24)}, wide, title,
         net_words::Get(wait.launching ? net_words::AllReadyText : net_words::WaitingForText),
         wait.launching ? kGreen : kDim);
}

void Asking(ImDrawList* list, ImVec2 at, float wide, const party::Room& room) {
    const party::Proposal& p = room.proposal;
    const bool mine = p.votes[room.local] == party::Vote::Pending;
    const ImVec2 foot =
        Card(list, at, wide, room_page::ProposedBy(p), room_page::Proposed(p), kText, S(mine ? 66 : 34));
    room_page::Votes(list, {foot.x, foot.y + S(10)}, room);
    if (!mine) return;
    float x = foot.x;
    auto hint = [&](const char* keys, net_words::Word word, ImVec4 colour) {
        const std::string text = net_words::Get(word);
        WriteLine(list, kStrong, {x, foot.y + S(46)}, Paint(kAmber), keys);
        x += Measure(kStrong, keys).x + S(8);
        WriteLine(list, kStrong, {x, foot.y + S(46)}, Paint(colour), text);
        x += Measure(kStrong, text).x + S(26);
    };
    hint("F1 \xC2\xB7 LB+A", net_words::Accept, kGreen);
    hint("F2 \xC2\xB7 LB+B", net_words::Decline, kText);
}

}  // namespace

void Draw(bool panel_open) {
    const ImVec2 whole = ImGui::GetIO().DisplaySize;
    ImDrawList* list = ImGui::GetBackgroundDrawList();  // under the panel
    Waiting(list, whole);
    const float wide = S(420);
    const ImVec2 at{whole.x - wide - S(24), S(24)};
    uint32_t asked = 0;
    if (party::Now().In()) {
        const party::Room room = party::Snapshot();
        if (room.proposal.active && !room.proposal.committed) {
            if (room.proposal.votes[room.local] == party::Vote::Pending) asked = room.proposal.id;
            if (!panel_open) Asking(list, at, wide, room);  // the panel's page has it itself
            g_asked = asked;
            return;
        }
    }
    g_asked = 0;
    const party::Notice notice = party::CurrentNotice();
    if (!notice.title.empty()) Card(list, at, wide, notice.title, notice.detail, notice.positive ? kGreen : kText);
}

void Pad(input::Pad& pad) {
    enum { kA, kB, kWhite = 5 };
    static bool held = false;  // the button that answered stays the port's until it is let go
    const bool a = pad.analog[kA] > 127, b = pad.analog[kB] > 127;
    if (!held && g_asked && pad.analog[kWhite] > 127 && a != b) {
        Answer(a);
        held = true;
    }
    held = held && (a || b);
    if (held) pad.analog[kA] = pad.analog[kB] = 0;
}

bool Message(uint32_t msg, uintptr_t wp) {
    if (msg != WM_KEYDOWN || !g_asked || (wp != VK_F1 && wp != VK_F2)) return false;
    Answer(wp == VK_F1);
    return true;
}

}  // namespace room_notices
