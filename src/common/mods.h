#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// Full Mod Manager: priority-ordered, toggleable, non-destructive VFS overlays over D:\ plus automatic texture
// replacement mounting. Mods live in <ExeDir>/mods/<folder>/ (or linked external folders) and are persisted in
// settings.toml under [mods].
namespace mods {

struct Mod {
    std::string folder;  // UTF-8: folder name under mods\ or absolute path if linked
    bool on = true;
    bool linked = false;
    bool there = true;
    std::string name, author, version, text;
    uint64_t bytes = 0;
    uint32_t file_count = 0;
    bool has_assets = false;
    bool has_textures = false;
    bool has_ps2_meshes = false;
    bool has_ps2_only = false;
    uint32_t ps2_mesh_count = 0;
    std::string assets_rel;    // relative subpath overlaid onto D:\ (e.g. "" or "assets")
    std::string textures_rel;  // relative subpath containing replacement .png/.dds textures
};

struct InstallProgress {
    bool running = false;
    std::string name;
    uint64_t done = 0;
    uint64_t total = 0;
    std::string last_error;
    std::string last_installed;
};

std::vector<Mod>& All();
std::filesystem::path Into();
std::filesystem::path Of(const Mod& mod);

void Load(const void* settings);  // toml::table
void Save(void* settings);
void Look();
void Apply();
void Changed();

std::vector<std::filesystem::path> EnabledTextureFolders();
std::string Link(const std::filesystem::path& folder);

// Background installation from .zip or folder (unwraps single wrapper folders automatically).
void Install(const std::filesystem::path& src);
void CancelInstall();
InstallProgress Progress();
bool TakeInstalled(std::string& out_folder);

}  // namespace mods
