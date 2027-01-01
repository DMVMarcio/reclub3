#include "launcher/dlss_panel.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "app/app.h"
#include "common/launcher_setting.h"
#include "common/upscaling.h"
#include "gpu/backend.h"
#include "launcher/download.h"
#include "launcher/hardware.h"
#include "menu/ui.h"
#include "launcher/words.h"

using namespace ui;

namespace launcher::dlss_panel {

namespace {

using download::Phase;

bool g_open = false;
bool g_telling = false;  // open by itself: the terms come with what DLSS is

std::string State(const download::Progress& p) {
    if (p.phase == Phase::Connecting) return words::Get(words::Connecting);
    if (p.phase == Phase::Checking) return words::Get(words::Checking);
    char text[96];
    constexpr double kMega = 1 << 20;
    std::snprintf(text, sizeof(text), "%.0f / %.0f MB   %.1f MB/s", double(p.done) / kMega, double(p.whole) / kMega,
                  double(p.speed) / kMega);
    return text;
}

// a text with the size of the download in it
std::string Sized(words::Word word) {
    std::string text = words::Get(word);
    if (const size_t at = text.find("{}"); at != std::string::npos)
        text.replace(at, 2, std::to_string(download::Megabytes()));
    return text;
}

float Part(const download::Progress& p) {
    if (p.phase == Phase::Checking) return 1;
    return p.whole ? float(double(p.done) / double(p.whole)) : 0;
}

bool InUse() { return upscaling::Usable() == upscaling::kDlss; }

void Use() {
    if (gpu::Renderer(app::Get().renderer) == app::Renderer::D3D11) app::Get().renderer = app::Renderer::D3D12;
    hardware::Offer();
    upscaling::g_method = upscaling::kDlss;
    app::Save();
}

// Whoever plays with the other of the two that gather frames gets this one as soon as it is here: until then
// upscaling::Usable falls back to the other
void Accept() {
    if (upscaling::g_method == upscaling::kFsr3) {
        upscaling::g_method = upscaling::kDlss;
        app::Save();
    }
    download::Start();
}

}  // namespace

bool Offered() { return hardware::Get().dlss && !download::Installed(); }

bool Busy() {
    Phase p = download::Now().phase;
    return p == Phase::Connecting || p == Phase::Loading || p == Phase::Checking;
}

void Ask() {
    g_open = true;
    g_telling = false;
}

void Tell() {
    if (g_dlss_told || !Offered() || Busy()) return;
    g_dlss_told = g_open = g_telling = true;
    app::Save();
}

bool Open() { return g_open; }

void Card(ImVec2 from, ImVec2 size) {
    if (!hardware::Get().dlss) return;
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImVec2 to = from + size;
    list->AddRectFilled(from, to, Paint({0.46f, 0.73f, 0.0f, 0.07f}), S(8));
    list->AddRect(from, to, Paint({0.46f, 0.73f, 0.0f, 0.45f}), S(8));
    float x = from.x + S(18), wrap = size.x - S(36);
    Write(list, kTab, {x, from.y + S(12)}, Paint(kText), words::Get(words::DlssOffer));
    ImVec2 text{x, from.y + S(42)}, button{x, to.y - S(52)}, wide = S(200, 36);
    download::Progress p = download::Now();
    if (Busy()) {
        std::string state = State(p);
        Write(list, kSmall, text, Paint(kDim), state);
        Progress(list, {x, from.y + S(70)}, {wrap, S(8)}, Ease("##part", Part(p), 8));
        if (Button("##cancel", button, wide, words::Get(words::Cancel), Look::Plain)) download::Cancel();
    } else if (download::Installed() && !download::Complete()) {
        const bool failed = p.phase == Phase::Failed;
        Write(list, kSmall, text, Paint(failed ? kRed : kDim),
              failed ? std::string(words::Get(words::Failed)) : Sized(words::FramesOfferText), wrap);
        if (Button("##frames", button, wide, words::Get(failed ? words::TryAgain : words::FramesGet), Look::Main))
            Ask();
    } else if (download::Installed()) {
        Write(list, kSmall, text, Paint(kDim), words::Get(words::DlssReady), wrap);
        if (InUse()) {
            Check(list, {x + S(8), button.y + S(18)}, S(14), Paint(kGreen));
            WriteLine(list, kStrong, {x + S(26), button.y + S(18)}, Paint(kGreen), words::Get(words::DlssInUse));
        } else if (Button("##use", button, wide, words::Get(words::DlssUse), Look::Main)) {
            Use();
        }
    } else {
        bool failed = p.phase == Phase::Failed;
        Write(list, kSmall, text, Paint(failed ? kRed : kDim),
              failed ? std::string(words::Get(words::Failed)) : Sized(words::DlssOfferText), wrap);
        if (Button("##get", button, wide, words::Get(failed ? words::TryAgain : words::DlssGet), Look::Main)) Ask();
    }
}

void Line(ImDrawList* list, ImVec2 from, float width) {
    float shown = Ease("##line", Busy() ? 1.0f : 0.0f, 9);
    if (shown < 0.01f) return;
    download::Progress p = download::Now();
    std::string title = words::Get(words::Downloading), state = State(p);
    Write(list, kSmall, from, Paint(kText, shown), title);
    Write(list, kSmall, {from.x + width - Measure(kSmall, state).x, from.y}, Paint(kDim, shown), state);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * shown);
    Progress(list, {from.x, from.y + S(24)}, {width, S(6)}, Ease("##linepart", Part(p), 8));
    ImGui::PopStyleVar();
}

void Dialog() {
    static float shown = 0;
    float step = ImGui::GetIO().DeltaTime * 7;
    shown = std::clamp(shown + (g_open ? step : -step), 0.0f, 1.0f);
    if (shown <= 0) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))
        g_open = false;
    ImVec2 whole = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(whole);
    if (shown < 0.2f && g_open) ImGui::SetNextWindowFocus();
    float ease = 1 - (1 - shown) * (1 - shown) * (1 - shown);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ease);
    ImGui::Begin("##dialog", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove);
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled({0, 0}, whole, Paint({0, 0, 0, 0.72f}));
    ImVec2 size = S(600, g_telling ? 290 : 240),
           from{(whole.x - size.x) / 2, (whole.y - size.y) / 2 + S(26) * (1 - ease)};
    list->AddRectFilled(from, from + size, Paint({0.055f, 0.057f, 0.068f, 1}), S(12));
    list->AddRect(from, from + size, Paint(kLine), S(12));
    float x = from.x + S(32);
    Write(list, kHeading, {x, from.y + S(24)}, Paint(kText),
          words::Get(g_telling ? words::DlssFound : words::DlssTitle));
    float wrap = size.x - S(64), terms = from.y + S(76);
    if (g_telling) {
        std::string found = Sized(words::DlssFoundText);
        Write(list, kBody, {x, terms}, Paint(kText), found, wrap);
        terms += Measure(kBody, found, wrap).y + S(16);
    }
    Write(list, kBody, {x, terms}, Paint(kDim), words::Get(words::DlssTerms), wrap);
    ImGui::BeginDisabled(!g_open);
    float y = from.y + size.y - S(66);
    if (Button("##accept", {x, y}, S(210, 42), words::Get(words::DlssAccept), Look::Main)) {
        g_open = false;
        Accept();
    }
    if (Button("##read", {x + S(222), y}, S(170, 42), words::Get(words::DlssRead), Look::Plain))
        download::ShowLicense();
    if (Button("##no", {x + S(404), y}, S(132, 42), words::Get(g_telling ? words::UpdateLater : words::Cancel),
               Look::Quiet))
        g_open = false;
    ImGui::EndDisabled();
    ImGui::End();
    ImGui::PopStyleVar();
}

}  // namespace launcher::dlss_panel
