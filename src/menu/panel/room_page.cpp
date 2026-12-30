#include "menu/panel/room_page.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <utility>
#include <vector>

#include "app/app.h"
#include "app/panel.h"
#include "common/net_words.h"
#include "common/party_career.h"
#include "menu/option_view.h"
#include "menu/ui.h"

using namespace ui;
using net_words::Get;
using net_words::With;

namespace room_page {

namespace {

constexpr const char* kCities[] = {"San Diego", "Atlanta", "Detroit", "Tokyo"};
constexpr ImVec4 kPlayers[party::kCapacity] = {
    {0.98f, 0.64f, 0.13f, 1}, {0.26f, 0.58f, 0.98f, 1}, {0.42f, 0.86f, 0.47f, 1}, {0.80f, 0.45f, 0.95f, 1}};

std::array<char, 16> g_address{};  // of a room to join
int g_city = -1;                   // proposed; the player's own until one is chosen
uint16_t g_event = 0;              // the race proposed there, 0 for driving freely

const char* City(uint8_t city) { return city < std::size(kCities) ? kCities[city] : "-"; }
std::string Player(unsigned slot) { return With(net_words::PlayerN, {std::to_string(slot + 1)}); }
bool Here(const party::Room& room, unsigned slot) { return room.members[slot].presence != party::Presence::Empty; }

std::string Address(uint32_t ipv4) {  // network byte order
    char text[16];
    std::snprintf(text, sizeof(text), "%u.%u.%u.%u", ipv4 & 255, ipv4 >> 8 & 255, ipv4 >> 16 & 255, ipv4 >> 24);
    return text;
}

std::string Doing(party::Presence presence) {
    constexpr net_words::Word kNames[] = {net_words::InMenu,  net_words::InMenu,  net_words::Loading,
                                          net_words::Driving, net_words::InPause, net_words::InGarage};
    return Get(kNames[std::min(size_t(presence), std::size(kNames) - 1)]);
}

std::string Trouble(party::State state) {
    using enum party::State;
    switch (state) {
        case InvalidAddress:
            return Get(net_words::BadAddress);
        case ListenFailed:
            return With(net_words::PortTaken, {std::to_string(party::kPort)});
        case ConnectionFailed:
            return Get(net_words::NoAnswer);
        case Disconnected:
            return Get(net_words::RoomClosed);
        case OtherVersion:
            return Get(net_words::OtherVersion);
        default:
            return {};
    }
}

void AddressField(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    if (!g_address[0] && app::Get().join_ip.size() < g_address.size())
        std::ranges::copy(app::Get().join_ip, g_address.begin());
    if (TextField("##address", from, size, g_address.data(), g_address.size(), ImGuiInputTextFlags_CharsDecimal))
        party::Join(g_address.data());
    if (!g_address[0] && !ImGui::IsItemActive())
        WriteLine(list, kBody, {from.x + S(14), from.y + size.y / 2}, Paint(kFaint), "192.0.2.10");
}

// not in a room: make one, or join. Its height
float Offline(ImVec2 from, float wide, party::State state) {
    constexpr float kHeight = 196;
    ImDrawList* list = ImGui::GetWindowDrawList();
    Panel(list, from, {wide, S(kHeight)});
    const float x = from.x + S(20), room = wide - S(40);
    const bool busy = state == party::State::Starting;
    const std::string trouble = Trouble(state);
    Write(list, kBody, {x, from.y + S(16)}, Paint(kDim), Get(net_words::OfflineText), room);
    const float row = from.y + S(104), field = room - S(196 + 150 + 20);
    if (Button("##host", {x, row}, S(196, 40), Get(net_words::CreateRoom), Look::Main, !busy))
        party::Host(app::Get().bind_ip);
    Write(list, kSmall, {x + S(206), row - S(22)}, Paint(kFaint), Get(net_words::AddressOfRoom));
    ImGui::BeginDisabled(busy);
    AddressField({x + S(206), row}, {field, S(40)});
    ImGui::EndDisabled();
    if (Button("##join", {x + S(216) + field, row}, S(150, 40), Get(net_words::JoinRoom), Look::Plain,
               !busy && g_address[0]))
        party::Join(g_address.data());
    const float line = from.y + S(168);
    if (busy)
        WriteLine(list, kStrong, {x, line}, Paint(kAmber), Get(net_words::Connecting), room);
    else if (!trouble.empty())
        WriteLine(list, kStrong, {x, line}, Paint({1, 0.42f, 0.36f, 1}), trouble, room);
    return S(kHeight);
}

void Member(ImDrawList* list, ImVec2 from, ImVec2 size, const party::Room& room, unsigned slot) {
    const bool here = Here(room, slot);
    list->AddRectFilled(from, from + size, Paint({1, 1, 1, here ? 0.07f : 0.025f}), S(6));
    const float x = from.x + S(16);
    if (!here) {
        WriteLine(list, kSmall, {x, from.y + size.y / 2}, Paint(kFaint), Get(net_words::FreePlace));
        return;
    }
    const party::Member& member = room.members[slot];
    list->AddRectFilled({from.x, from.y + S(8)}, {from.x + S(4), from.y + size.y - S(8)}, Paint(kPlayers[slot]), S(2));
    std::string name = Player(slot);
    if (slot == room.local) name += "  \xC2\xB7  " + Get(net_words::You);
    if (slot == 0) name += "  \xC2\xB7  " + Get(net_words::Host);
    std::string doing = Doing(member.presence);
    if (member.city < std::size(kCities)) doing += "  \xC2\xB7  " + std::string(City(member.city));
    WriteLine(list, kStrong, {x, from.y + S(18)}, Paint(kText), name, size.x - S(80));
    WriteLine(list, kSmall, {x, from.y + S(38)}, Paint(kDim), doing, size.x - S(80));
    if (slot == room.local || !member.rtt_ms) return;
    const std::string delay = std::to_string(member.rtt_ms) + " ms";
    WriteLine(list, kSmall, {from.x + size.x - S(14) - Measure(kSmall, delay).x, from.y + S(18)},
              Paint(member.rtt_ms < 80 ? kGreen : kAmber), delay);
}

float Members(ImVec2 from, float wide, const party::Room& room) {
    constexpr float kHeight = 56, kBetween = 8;
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 size{(wide - S(kBetween)) / 2, S(kHeight)};
    for (unsigned i = 0; i < party::kCapacity; i++)
        Member(list, {from.x + (size.x + S(kBetween)) * float(i % 2), from.y + S(kHeight + kBetween) * float(i / 2)},
               size, room, i);
    return S(kHeight * 2 + kBetween);
}

std::string Name(const party_career::Event& event) {
    std::string name(event.name.data(), strnlen(event.name.data(), event.name.size()));
    if (event.Tournament()) name = Get(net_words::Tournament) + ": " + name;
    if (event.Rival()) name = Get(net_words::Rival) + ": " + name;
    return name;
}

void Propose(const std::vector<party_career::Event>& events) {
    const auto event = std::ranges::find(events, g_event, &party_career::Event::event_id);
    if (event == events.end())
        party::ProposeActivity(party::ActivityKind::ChangeCity, uint8_t(g_city), 0, {});
    else
        party::ProposeActivity(party::ActivityKind::CareerRace, uint8_t(g_city), event->event_id, Name(*event),
                               event->race_idx);
}

// a city and one of the races everyone there can start, or just driving
float Choose(ImVec2 from, float wide, const party::Room& room) {
    if (g_city < 0) g_city = room.members[room.local].city < std::size(kCities) ? room.members[room.local].city : 0;
    std::vector<party_career::Event> events;
    if (party::g_career) events = party_career::Events(room, uint8_t(g_city));
    auto at = std::ranges::find(events, g_event, &party_career::Event::event_id);
    if (at == events.end()) g_event = 0;
    const int count = int(events.size()) + 1, now = at == events.end() ? 0 : int(at - events.begin()) + 1;

    const option_list::Option city{.label = "ROOM CITY", .value = City(uint8_t(g_city)), .step = {}, .several = true};
    if (int way = option_view::Row(city, from, wide)) {
        g_city = app::panel::Wrap(g_city, way, int(std::size(kCities)));
        g_event = 0;
    }
    const option_list::Option race{
        .label = "ROOM RACE", .value = now ? Name(*at) : Get(net_words::FreeRoam), .step = {}, .several = true};
    const ImVec2 under{from.x, from.y + S(option_view::kRowHeight + option_view::kRowGap)};
    if (int way = option_view::Row(race, under, wide)) {
        const int next = app::panel::Wrap(now, way, count);
        g_event = next ? events[size_t(next - 1)].event_id : 0;
    }

    const float row = under.y + S(option_view::kRowHeight + 10), third = (wide - S(20)) / 3;
    const party_career::Answer open = party_career::CanStart(room, uint8_t(g_city), g_event);
    if (Button("##propose", {from.x, row}, {third, S(38)}, Get(net_words::Propose), Look::Main, open.yes))
        Propose(events);
    // the host ends a race for everyone
    const party::Presence me = room.members[room.local].presence;
    const bool racing = room.state == party::State::Hosting && room.race_settings.is_career &&
                        room.race_settings.mode > 1 &&
                        (me == party::Presence::Driving || me == party::Presence::Paused);
    if (Button("##back", {from.x + third + S(10), row}, {third, S(38)}, Get(net_words::BackToCity), Look::Plain,
               racing)) {
        const uint8_t own = room.members[room.local].city;
        party::IssueCareerCommand(party::CareerCmdKind::ReturnToCity,
                                  own < std::size(kCities) ? own : room.race_settings.city, 0, {});
    }
    if (Button("##leave", {from.x + (third + S(10)) * 2, row}, {third, S(38)}, Get(net_words::LeaveRoom), Look::Plain))
        party::Leave();
    return row + S(38) - from.y;
}

// somebody has asked already: the answers
float Answer(ImVec2 from, float wide, const party::Room& room) {
    constexpr float kHeight = 158;
    ImDrawList* list = ImGui::GetWindowDrawList();
    const party::Proposal& p = room.proposal;
    Panel(list, from, {wide, S(kHeight)});
    const float x = from.x + S(20);
    WriteLine(list, kSmall, {x, from.y + S(22)}, Paint(kDim), ProposedBy(p));
    WriteLine(list, kTab, {x, from.y + S(48)}, Paint(kText), Proposed(p), wide - S(40));
    Votes(list, {x, from.y + S(78)}, room);
    const float row = from.y + S(102);
    if (p.votes[room.local] == party::Vote::Pending) {
        if (Button("##yes", {x, row}, S(180, 38), Get(net_words::Accept), Look::Main)) party::VoteProposal(p.id, true);
        if (Button("##no", {x + S(190), row}, S(180, 38), Get(net_words::Decline), Look::Plain))
            party::VoteProposal(p.id, false);
    } else if (p.proposer == room.local) {
        if (Button("##cancel", {x, row}, S(180, 38), Get(net_words::Withdraw), Look::Plain)) party::CancelProposal();
    }
    return S(kHeight);
}

}  // namespace

std::string ProposedBy(const party::Proposal& p) {
    return With(net_words::PlayerProposes, {std::to_string(p.proposer + 1)});
}

std::string Proposed(const party::Proposal& p) {
    const std::string city = City(p.city);
    if (p.kind == party::ActivityKind::ChangeCity) return Get(net_words::FreeRoam) + "  \xC2\xB7  " + city;
    return std::string(p.event_name.data(), strnlen(p.event_name.data(), p.event_name.size())) + "  \xC2\xB7  " + city;
}

void Votes(ImDrawList* list, ImVec2 at, const party::Room& room) {
    for (unsigned i = 0; i < party::kCapacity; i++) {
        if (!Here(room, i)) continue;
        const party::Vote vote = room.proposal.votes[i];
        const ImVec2 mark{at.x + S(7), at.y};
        const ImVec4 colour = vote == party::Vote::Accepted ? kGreen : vote == party::Vote::Declined ? kRed : kFaint;
        if (vote == party::Vote::Accepted)
            Check(list, mark, S(12), Paint(colour));
        else
            list->AddCircle(mark, S(5), Paint(colour), 16, S(1.6f));
        const std::string name = Player(i);
        WriteLine(list, kSmall, {at.x + S(20), at.y}, Paint(vote == party::Vote::Pending ? kDim : kText), name);
        at.x += S(20) + Measure(kSmall, name).x + S(18);
    }
}

bool Draw(ImVec2 from, ImVec2 size) {
    const party::Room room = party::Snapshot();
    float y = from.y;
    if (room.state == party::State::Hosting || room.state == party::State::Joined) {
        ImDrawList* list = ImGui::GetWindowDrawList();
        const std::string address = Address(room.members[0].ipv4);
        WriteLine(list, kSmall, {from.x + S(2), y + S(8)}, Paint(kDim), With(net_words::RoomAt, {address}), size.x);
        y += S(24);
        y += Members({from.x, y}, size.x, room) + S(10);
        const bool asked = room.proposal.active && !room.proposal.committed;
        y += asked ? Answer({from.x, y}, size.x, room) : Choose({from.x, y}, size.x, room);
    } else {
        y += Offline(from, size.x, room.state);
    }
    y += S(12);
    option_view::Rows(option_list::Page::Multiplayer, {from.x, y}, {size.x, from.y + size.y - y});
    static uint32_t launched = 0;
    static int drawn = 0;
    const bool open = std::exchange(drawn, ImGui::GetFrameCount()) + 1 == ImGui::GetFrameCount();
    return std::exchange(launched, room.race_settings.launch_seq) == room.race_settings.launch_seq || !open;
}

}  // namespace room_page
