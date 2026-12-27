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

void Draw() {
    const party::Room room = party::Snapshot();
    using enum party::State;
    if (room.state != Idle) ImGui::TextWrapped("%s", Name(room.state));
    if (room.state == Hosting || room.state == Joined) {
        for (unsigned i = 0; i < room.players.size(); ++i) {
            if (room.players[i] == party::Presence::Empty) continue;
            ImGui::Text("Player %u%s%s - %s", i + 1, i == 0 ? " (host)" : "", i == room.local ? " (you)" : "",
                        Name(room.players[i]));
        }
    }
    if (room.state == Hosting || room.state == Joined || room.state == Starting) {
        if (ImGui::Button(room.state == Starting ? "Cancel" : "Leave party")) party::Leave();
        return;
    }

    ImGui::InputText("Host IPv4", g_host_address.data(), g_host_address.size());
    if (ImGui::Button("Join party")) party::Join(g_host_address.data());
    ImGui::SameLine();
    if (ImGui::Button("Host party")) party::Host(app::Get().bind_ip);
    ImGui::TextWrapped("Join a host on your LAN or VPN. Party connections use TCP port %u.", unsigned(party::kPort));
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
