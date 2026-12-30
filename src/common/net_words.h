#pragma once
#include <initializer_list>
#include <string>
#include <string_view>

// What the port tells of the room and its races, in the languages the game ships.
namespace net_words {

enum Word {
    PlayerN,
    RaceLocked,
    RaceLockedBy,
    RaceLockedText,
    ToLobby,
    ToLobbyText,
    ToCity,
    ToCityText,
    TeamWon,
    TeamWonPrize,
    TeamWonText,
    TeamWonLocked,
    NewCar,
    NewCarText,
    NewRivals,
    NewRivalsText,
    FirstCar,
    FirstCarText,
    ConnectByIp,
    BackToRoam,
    FreeRoam,
    Tournament,
    Rival,
    RaceN,
    OfflineText,
    CreateRoom,
    AddressOfRoom,
    JoinRoom,
    LeaveRoom,
    Connecting,
    BadAddress,
    PortTaken,
    NoAnswer,
    RoomClosed,
    OtherVersion,
    RoomAt,
    FreePlace,
    You,
    Host,
    InMenu,
    Loading,
    Driving,
    InPause,
    InGarage,
    Propose,
    BackToCity,
    PlayerProposes,
    Accept,
    Decline,
    Withdraw,
    WaitingFor,
    WaitingForText,
    AllReady,
    AllReadyText,
    KeysPages,
    KeysClose,
    CountWords
};

std::string Get(Word word);
std::string With(Word word, std::initializer_list<std::string_view> parts);  // each in the place of a #, in order

}  // namespace net_words
