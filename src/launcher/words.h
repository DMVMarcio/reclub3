#pragma once
#include <cstdint>
#include <string>

// The launcher's texts, in the languages the port offers (common/language.h). Rows, values and keys have theirs in
// menu/menu_text.h, as in the game.
namespace launcher::words {

enum Word {
    TabHome,
    TabGraphics,
    TabDisplay,
    TabControls,
    TabSystem,
    SubScreen,
    SubQuality,
    SubLight,
    SubEffects,
    SubRays,
    Tagline,
    ChooseProfile,
    Recommended,
    Original,
    OriginalText,
    Light,
    LightText,
    Balanced,
    BalancedText,
    Complete,
    CompleteText,
    Ultra,
    UltraText,
    Custom,
    NewProfile,
    NewProfileText,
    SaveAsProfile,
    MyProfile,
    MySettings,
    EditProfile,
    EditProfileText,
    ProfileName,
    ProfileColor,
    ChangeSettings,
    CreateProfile,
    Duplicate,
    Delete,
    DeleteSure,
    Done,
    NeedsRtx,
    NeedsD3D12,
    Play,
    Profile,
    GameFound,
    GameOther,
    GameMissing,
    GameMissingText,
    OpenFolder,
    LookAgain,
    Cost,
    CostNone,
    CostLow,
    CostMedium,
    CostHigh,
    ThisPc,
    GraphicsCard,
    Memory,
    RayTracing,
    Available,
    Unavailable,
    Installed,
    DlssOffer,
    DlssOfferText,
    DlssGet,
    DlssUse,
    DlssInUse,
    DlssReady,
    DlssTitle,
    DlssTerms,
    DlssAccept,
    DlssRead,
    Cancel,
    Connecting,
    Downloading,
    Checking,
    Failed,
    TryAgain,
    Close,
    RestoreControls,
    ControlsHint,
    SetUpController,
    SetUpChoose,
    SetUpPress,
    SetUpPushUp,
    SetUpPushRight,
    SetUpSkipHint,
    SetUpSkip,
    SetUpBack,
    SetUpDone,
    CountWords
};

const char* Get(Word word);
std::string Translate(const std::string& text);  // menu_text's, as UTF-8

// what an option does, by its label in menu/option_list.h, and how much it asks of the graphics card
struct Help {
    int cost;  // 0 nothing worth telling to 3 a lot, -1 where it means nothing
    const char* text;
};
Help About(const std::string& label);

uint32_t WindowsLanguage();  // the nearest one the port has, a language::Id

}  // namespace launcher::words
