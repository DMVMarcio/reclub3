#include "launcher/addons/mods_section.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "common/language.h"
#include "common/mods.h"
#include "common/paths.h"
#include "launcher/addons/foot.h"
#include "launcher/files.h"
#include "launcher/ui.h"

using namespace launcher::ui;

namespace launcher::mods_section {
namespace {

constexpr float kRow = 66, kGap = 6, kListWidth = 640;

struct State {
    bool looked = false;
    std::string chosen;
    bool sure = false;
    std::string fault;
};
State g;

bool Pt() { return language::g_setting == 9; }

void LookAgain() {
    mods::Look();
    mods::Changed();
}

std::string Facts(const mods::Mod& m) {
    if (!m.there) return Pt() ? "Pasta indisponível" : "Folder unavailable";
    std::string out;
    auto add = [&](const std::string& part) {
        if (!part.empty()) out += (out.empty() ? "" : "  \xC2\xB7  ") + part;
    };
    add(m.author);
    add(m.version);
    if (m.file_count > 0) add(std::to_string(m.file_count) + (Pt() ? " arq." : " files"));
    if (m.bytes > 0) add(Bytes(m.bytes));
    if (m.has_assets) add("Assets");
    if (m.has_textures) add(Pt() ? "Texturas" : "Textures");
    if (m.has_ps2_meshes) add("PS2->Xbox");
    if (m.has_ps2_only && !m.has_ps2_meshes) add("PS2");
    return out;
}

bool Mover(ImDrawList* list, const char* id, ImVec2 from, bool up, bool can) {
    ImGui::BeginDisabled(!can);
    Area a = Touch(id, from, S(30, 30));
    ImGui::EndDisabled();
    const float lit = Ease(a.id, can && a.Lit() ? 1.0f : 0.0f), way = up ? -1.0f : 1.0f;
    const ImVec2 m{from.x + S(15), from.y + S(15)};
    list->AddRectFilled(a.from, a.to, Paint({1, 1, 1, 0.10f * lit}), S(6));
    ImVec2 pts[] = {{m.x - S(6), m.y - S(3) * way}, {m.x, m.y + S(3) * way}, {m.x + S(6), m.y - S(3) * way}};
    list->AddPolyline(pts, 3, Paint(Mix(kDim, kAmber, lit), can ? 1.0f : 0.25f), 0, S(2));
    Focus(list, a, S(6));
    return a.clicked && can;
}

enum class Act { None, Up, Down, Switch };

Act Row(const mods::Mod& m, size_t at, size_t count, ImVec2 from, float width) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImGui::PushID(m.folder.c_str());
    ImGui::SetNextItemAllowOverlap();
    Area a = Touch("##mod", from, {width, S(kRow)});
    const bool shown = m.folder == g.chosen;
    const float lit = Ease(a.id, a.Lit() ? 1.0f : shown ? 0.55f : 0.0f, 16);
    const float on = Ease(a.id + 3, m.on ? 1.0f : 0.45f);
    const float y = (a.from.y + a.to.y) / 2, right = a.to.x - S(18);
    list->AddRectFilled(a.from, a.to, Paint(Mix(kPanel, kPanelHover, lit)), S(8));
    if (shown) list->AddRectFilled({a.from.x, y - S(16)}, {a.from.x + S(3), y + S(16)}, Paint(kAmber), S(2));
    WriteMiddle(list, kTab, {a.from.x + S(28), y}, Paint(m.on ? kAmber : kFaint), std::to_string(at + 1));
    const float room = width - S(220);
    WriteLine(list, kStrong, {a.from.x + S(54), y - S(11)}, Paint(kText, on), m.name, room);
    WriteLine(list, kSmall, {a.from.x + S(54), y + S(12)}, Paint(m.there ? kDim : kRed, on), Facts(m), room);
    Focus(list, a, S(8));
    if (a.clicked || a.focused) {
        if (g.chosen != m.folder) g.sure = false;
        g.chosen = m.folder;
    }
    Act act = Act::None;
    if (Mover(list, "##up", {right - S(128), y - S(15)}, true, at > 0)) act = Act::Up;
    if (Mover(list, "##down", {right - S(96), y - S(15)}, false, at + 1 < count)) act = Act::Down;
    Area t = Touch("##on", {right - S(50), y - S(18)}, S(56, 36));
    Toggle(list, t.id, {right, y}, m.on, Ease(t.id, t.Lit() ? 1.0f : 0.0f));
    Focus(list, t, S(16));
    if (t.clicked) act = Act::Switch;
    ImGui::PopID();
    return act;
}

void Rows(ImVec2 from, ImVec2 size) {
    std::vector<mods::Mod>& list_mods = mods::All();
    ImGui::SetCursorScreenPos(from);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild(
        "##mods", size, ImGuiChildFlags_NavFlattened,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const float whole = float(list_mods.size()) * S(kRow + kGap) + S(4);
    Scroll(std::max(whole - size.y, 0.0f));
    const float top = ImGui::GetWindowPos().y - ImGui::GetScrollY() + S(2);
    Act act = Act::None;
    size_t on = 0;
    for (size_t i = 0; i < list_mods.size(); ++i) {
        if (Act a = Row(list_mods[i], i, list_mods.size(), {from.x, top + float(i) * S(kRow + kGap)}, size.x);
            a != Act::None) {
            act = a;
            on = i;
        }
    }
    if (act == Act::Up && on > 0) std::swap(list_mods[on], list_mods[on - 1]);
    if (act == Act::Down && on + 1 < list_mods.size()) std::swap(list_mods[on], list_mods[on + 1]);
    if (act == Act::Switch) list_mods[on].on = !list_mods[on].on;
    if (act != Act::None) mods::Changed();
    ImGui::SetCursorScreenPos({from.x, top + whole});
    ImGui::Dummy({1, 1});
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void Empty(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Panel(list, from, size);
    const float x = from.x + S(28), wide = size.x - S(56);
    Write(list, kHeading, {x, from.y + S(28)}, Paint(kText), Pt() ? "Nenhum mod instalado" : "No mods installed");
    Write(list, kBody, {x, from.y + S(66)}, Paint(kDim),
          Pt() ? "Adicione um arquivo .zip ou uma pasta de mod abaixo, ou arraste diretamente para esta janela.\n\n"
                 "Mods são aplicados em camadas (VFS) sem alterar os arquivos originais do jogo. "
                 "Mods com texturas em .png/.dds também são montados automaticamente."
               : "Add a .zip archive or mod folder below, or drag and drop directly onto this window.\n\n"
                 "Mods are mounted non-destructively over D:\\ without touching original game files. "
                 "Mods with .png/.dds replacement textures are mounted automatically.",
          wide);
}

void About(ImVec2 from, ImVec2 size) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Panel(list, from, size);
    const float x = from.x + S(24), wide = size.x - S(48), foot_y = from.y + size.y - S(56);
    const mods::Mod* mod = nullptr;
    for (const mods::Mod& m : mods::All())
        if (m.folder == g.chosen) mod = &m;

    if (!mod) {
        Write(list, kTab, {x, from.y + S(22)}, Paint(kText), Pt() ? "Como funcionam os Mods" : "How Mods Work");
        Write(list, kBody, {x, from.y + S(56)}, Paint(kDim),
              Pt() ? "1. Ordem de prioridade: mods no topo da lista sobrescrevem mods abaixo deles.\n\n"
                     "2. Ative ou desative qualquer mod instantaneamente sem apagar nada.\n\n"
                     "3. Suporta arquivos de assets Xbox (resources, audio, flash, video, .xbpf, .xsb/.xwb, .dat) "
                     "e texturas de substituição (.png/.dds, inclusive hashes de PCSX2)."
                   : "1. Priority order: mods higher in the list override mods below them.\n\n"
                     "2. Toggle any mod on or off cleanly without modifying base files.\n\n"
                     "3. Supports Xbox asset overlays (resources, audio, flash, video, .xbpf, .xsb/.xwb, .dat) "
                     "and replacement textures (.png/.dds, including PCSX2 hashes).",
              wide);
        return;
    }

    float y = from.y + S(22);
    Write(list, kTab, {x, y}, Paint(kText), mod->name, wide);
    y += Measure(kTab, mod->name, wide).y + S(6);
    Write(list, kSmall, {x, y}, Paint(kAmber), Facts(*mod), wide);
    y += S(28);

    if (!mod->text.empty()) {
        Write(list, kBody, {x, y}, Paint(kDim), mod->text, wide);
        y += Measure(kBody, mod->text, wide).y + S(14);
    }

    // Compatibility badges
    auto badge = [&](const std::string& label, const ImVec4& col) {
        const float h = Measure(kSmall, label, wide - S(24)).y + S(16);
        list->AddRectFilled({x, y}, {x + wide, y + h}, Paint(col, 0.14f), S(6));
        list->AddRect({x, y}, {x + wide, y + h}, Paint(col, 0.45f), S(6), 0, S(1));
        Write(list, kSmall, {x + S(12), y + S(8)}, Paint(col), label, wide - S(24));
        y += h + S(8);
    };

    if (mod->has_assets) {
        badge(Pt() ? "Overlay de assets Xbox ativo (D:\\ virtual não-destrutivo)"
                   : "Xbox asset overlay active (non-destructive D:\\ VFS)",
              {0.35f, 0.85f, 0.48f, 1.0f});
    }
    if (mod->has_textures) {
        badge(Pt() ? "Texturas de substituição (.png/.dds) montadas automaticamente"
                   : "Replacement textures (.png/.dds) mounted automatically",
              {0.35f, 0.85f, 0.48f, 1.0f});
    }
    if (mod->has_ps2_meshes) {
        badge(Pt() ? "Modelos 3D PS2 (" + std::to_string(mod->ps2_mesh_count) +
                         " .mesh.pck) convertidos automaticamente para Xbox (.xbck)"
                   : "PS2 3D meshes (" + std::to_string(mod->ps2_mesh_count) +
                         " .mesh.pck) automatically converted to Xbox (.xbck)",
              {0.35f, 0.85f, 0.48f, 1.0f});
    }
    if (mod->has_ps2_only) {
        badge(Pt() ? "Contém também outros arquivos de PS2 (.pck base/.bnk/.pnach) ainda não convertidos."
                   : "Also contains other PS2-only files (base .pck/.bnk/.pnach) not yet converted.",
              kAmber);
    }

    const float half = (wide - S(10)) / 2;
    if (Button("##open_mod", {x, foot_y}, {half, S(38)}, Pt() ? "Abrir pasta" : "Open folder", Look::Plain, mod->there))
        files::Show(mods::Of(*mod));

    const std::string rm_label =
        g.sure ? (Pt() ? "Confirmar?" : "Confirm?")
               : (mod->linked ? (Pt() ? "Desvincular" : "Unlink") : (Pt() ? "Remover" : "Remove"));
    if (Button("##rm_mod", {x + half + S(10), foot_y}, {half, S(38)}, rm_label, g.sure ? Look::Main : Look::Plain,
               true)) {
        if (!g.sure) {
            g.sure = true;
        } else {
            const std::string target = mod->folder;
            const bool linked = mod->linked;
            const auto path = mods::Of(*mod);
            auto& all = mods::All();
            all.erase(std::remove_if(all.begin(), all.end(), [&](const mods::Mod& m) { return m.folder == target; }),
                      all.end());
            if (!linked) files::Recycle(path);
            g.chosen.clear();
            g.sure = false;
            mods::Changed();
        }
    }
}

void Foot(ImVec2 from, float width) {
    const mods::InstallProgress prog = mods::Progress();
    if (prog.running) {
        if (foot::Installing(from, width, prog.name, prog.done, prog.total)) mods::CancelInstall();
        return;
    }
    if (!g.fault.empty()) {
        if (foot::Fault(from, width, g.fault)) g.fault.clear();
        return;
    }
    if (!prog.last_error.empty()) {
        g.fault = prog.last_error;
    }
    const float w = (width - S(20)) / 3;
    if (Button("##mod_zip", {from.x, from.y + S(18)}, {w, S(38)}, Pt() ? "Adicionar .zip" : "Add .zip", Look::Plain)) {
        for (const auto& p : files::Choose(files::Kind::Zip)) mods::Install(p);
    }
    if (Button("##mod_dir", {from.x + w + S(10), from.y + S(18)}, {w, S(38)}, Pt() ? "Adicionar pasta" : "Add folder",
               Look::Plain)) {
        for (const auto& p : files::Choose(files::Kind::Folder)) mods::Install(p);
    }
    if (Button("##mod_open", {from.x + (w + S(10)) * 2, from.y + S(18)}, {w, S(38)},
               Pt() ? "Pasta de mods" : "Mods folder", Look::Plain)) {
        files::Show(mods::Into());
    }
}

}  // namespace

void Draw(ImVec2 from, ImVec2 size) {
    if (!g.looked) {
        g.looked = true;
        mods::Look();
        mods::Apply();
    }
    std::string installed;
    if (mods::TakeInstalled(installed)) {
        LookAgain();
        g.chosen = installed;
        g.sure = false;
    }
    if (g.chosen.empty() && !mods::All().empty()) g.chosen = mods::All().front().folder;

    const float list_w = std::min(S(kListWidth), size.x * 0.56f);
    const ImVec2 list_size{list_w, size.y - S(foot::kHeight)};
    if (mods::All().empty())
        Empty(from, list_size);
    else
        Rows(from, list_size);
    Foot({from.x, from.y + list_size.y}, list_w);

    const float side_x = from.x + list_w + S(18);
    About({side_x, from.y}, {size.x - list_w - S(18), size.y});
}

bool Take(const std::filesystem::path& dropped) {
    std::error_code ec;
    if (std::filesystem::is_directory(dropped, ec)) {
        mods::Install(dropped);
        return true;
    }
    std::string ext = paths::Utf8(dropped.extension());
    for (char& c : ext) c = char(std::tolower(uint8_t(c)));
    if (ext == ".zip") {
        mods::Install(dropped);
        return true;
    }
    return false;
}

}  // namespace launcher::mods_section
