#include "menu/party_panel.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include <array>
#include <cstdio>
#include <string>
#include <string_view>

#include <imgui.h>

#include "app/app.h"
#include "app/panel.h"
#include "common/party.h"

namespace party_panel {
namespace {

std::array<char, 16> g_host_address{};
int g_selected_city = 0;
int g_selected_kind = 0;  // 0 = Career Race, 1 = Arcade Race, 2 = Arcade Cruise
int g_selected_event = 0;

constexpr const char* kCities[] = {"San Diego", "Atlanta", "Detroit", "Tokyo"};
constexpr const char* kKinds[] = {"Career Race", "Arcade Race", "Arcade Cruise"};
constexpr const char* kEvents[][3] = {
    {"Rites of Passage", "Balboa Park", "Gaslamp Quarter"},
    {"Downtown Loop", "Midtown Dash", "Buckhead Run"},
    {"Woodward Sprint", "Industrial Run", "Riverfront Circuit"},
    {"Shibuya Drift", "Shinjuku Express", "Wangan Highway"},
};

const char* Name(party::Presence presence) {
    using enum party::Presence;
    switch (presence) {
        case Menu:
            return "Menu";
        case Loading:
            return "Loading";
        case Driving:
            return "Driving";
        case Paused:
            return "Paused";
        case Garage:
            return "Garage";
        default:
            return "";
    }
}

const char* Name(party::State state) {
    using enum party::State;
    switch (state) {
        case Starting:
            return "Connecting...";
        case Hosting:
            return "Hosting a party";
        case Joined:
            return "Joined a party";
        case InvalidAddress:
            return "Enter a valid IPv4 address.";
        case ListenFailed:
            return "Could not open the party port on this PC.";
        case ConnectionFailed:
            return "Could not join the party. Check the host address and room availability.";
        case Disconnected:
            return "The connection to the party ended.";
        default:
            return "";
    }
}

const char* Name(party::ActivityKind kind) {
    using enum party::ActivityKind;
    switch (kind) {
        case Cruise:
            return "Cruise";
        case CareerRace:
            return "Career Race";
        case ArcadeRace:
            return "Arcade Race";
        case ArcadeCruise:
            return "Arcade Cruise";
        default:
            return "None";
    }
}

const char* Name(party::Vote vote) {
    using enum party::Vote;
    switch (vote) {
        case Accepted:
            return "Accepted";
        case Declined:
            return "Declined";
        default:
            return "Pending";
    }
}

const char* CityName(uint8_t city) { return city < 4 ? kCities[city] : "-"; }

void DrawOptions() {
    party::Options opts = party::GetOptions();
    bool changed = false;
    changed |= ImGui::Checkbox("Street garage doors in multiplayer", &opts.street_garage);
    changed |= ImGui::Checkbox("Shared traffic and pedestrians", &opts.shared_npcs);
    if (opts.shared_npcs) {
        int traffic = int(opts.traffic_cap);
        int peds = int(opts.ped_cap);
        if (ImGui::SliderInt("Shared traffic cap", &traffic, 4, 24)) {
            opts.traffic_cap = uint8_t(traffic);
            changed = true;
        }
        if (ImGui::SliderInt("Shared pedestrian cap", &peds, 4, 32)) {
            opts.ped_cap = uint8_t(peds);
            changed = true;
        }
    }
    if (changed) party::SetOptions(opts);
}

void DrawActivities(const party::Room& room) {
    ImGui::Separator();
    ImGui::Text("Party Activities (rev %u)", room.membership_rev);

    if (room.activity.id != 0) {
        ImGui::Text("Active: %s - %s (%s)", Name(room.activity.kind), room.activity.event_name.data(),
                    CityName(room.activity.city));
        if (ImGui::Button("Return to shared city")) party::ReturnToCity();
    }

    if (room.proposal.active && !room.proposal.committed) {
        ImGui::Separator();
        ImGui::Text("Proposal #%u by Player %u: %s - %s (%s)", room.proposal.id, unsigned(room.proposal.proposer + 1),
                    Name(room.proposal.kind), room.proposal.event_name.data(), CityName(room.proposal.city));
        for (unsigned i = 0; i < room.members.size(); ++i) {
            if (room.members[i].presence == party::Presence::Empty) continue;
            ImGui::Text("  Player %u: %s", i + 1, Name(room.proposal.votes[i]));
        }
        const auto my_vote = room.proposal.votes[room.local];
        if (my_vote == party::Vote::Pending) {
            if (ImGui::Button("Accept")) party::VoteProposal(room.proposal.id, true);
            ImGui::SameLine();
            if (ImGui::Button("Decline")) party::VoteProposal(room.proposal.id, false);
        } else if (room.proposal.proposer == room.local || room.local == 0) {
            if (ImGui::Button("Cancel proposal")) party::CancelProposal();
        }
        return;
    }

    ImGui::Combo("Activity", &g_selected_kind, kKinds, 3);
    ImGui::Combo("City", &g_selected_city, kCities, 4);
    if (g_selected_kind != 2) ImGui::Combo("Event", &g_selected_event, kEvents[g_selected_city], 3);
    if (ImGui::Button("Propose to party")) {
        const auto kind = g_selected_kind == 0   ? party::ActivityKind::CareerRace
                          : g_selected_kind == 1 ? party::ActivityKind::ArcadeRace
                                                 : party::ActivityKind::ArcadeCruise;
        const std::string label = g_selected_kind == 2 ? std::string(kCities[g_selected_city]) + " Free Cruise"
                                                       : std::string(kCities[g_selected_city]) + " - " +
                                                             kEvents[g_selected_city][g_selected_event];
        party::ProposeActivity(kind, uint8_t(g_selected_city), uint32_t(g_selected_event + 1), label);
    }
    ImGui::TextWrapped(
        "All connected members must accept before launching. Rewards and unlocks stay tied to each "
        "player's local save.");
}

void Draw() {
    const party::Room room = party::Snapshot();
    using enum party::State;
    if (room.state != Idle) ImGui::TextWrapped("%s", Name(room.state));
    if (room.state == Hosting || room.state == Joined) {
        for (unsigned i = 0; i < room.players.size(); ++i) {
            if (room.players[i] == party::Presence::Empty) continue;
            ImGui::Text("Player %u%s%s%s - %s (%s)", i + 1, i == 0 ? " (host)" : "", i == room.local ? " (you)" : "",
                        i == room.city_authority ? " [Authority]" : "", Name(room.players[i]),
                        CityName(room.members[i].city));
        }
        DrawActivities(room);
        ImGui::Separator();
        DrawOptions();
        ImGui::Separator();
    }
    if (room.state == Hosting || room.state == Joined || room.state == Starting) {
        if (ImGui::Button(room.state == Starting ? "Cancel" : "Leave party")) party::Leave();
        return;
    }

    ImGui::InputText("Host IPv4", g_host_address.data(), g_host_address.size());
    if (ImGui::Button("Join party")) party::Join(g_host_address.data());
    ImGui::SameLine();
    if (ImGui::Button("Host party")) party::Host(app::Get().bind_ip);
    ImGui::Separator();
    DrawOptions();
    ImGui::TextWrapped("Join a host on your LAN or VPN. Party uses TCP port %u and UDP port %u for shared NPCs.",
                       unsigned(party::kPort), unsigned(party::kNpcPort));
}

void LaunchParty() {
    int count = 0;
    wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args) return;
    constexpr std::wstring_view join = L"--party-join=";
    for (int i = 1; i < count; ++i) {
        const std::wstring_view arg(args[i]);
        if (arg == L"--party-host") {
            party::Host(app::Get().bind_ip);
            break;
        }
        if (arg.starts_with(join)) {
            const auto address = arg.substr(join.size());
            if (address.find_first_not_of(L"0123456789.") == std::wstring_view::npos)
                party::Join(std::string(address.begin(), address.end()));
            else
                party::Join({});
            break;
        }
    }
    LocalFree(args);
}

}  // namespace

void Init() {
    const auto& configured = app::Get().join_ip;
    if (configured.size() < g_host_address.size())
        std::snprintf(g_host_address.data(), g_host_address.size(), "%s", configured.c_str());
    app::panel::AddTab({"PARTY", Draw, nullptr});
    LaunchParty();
}

}  // namespace party_panel
