#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// Save pack and individual Xbox save manager (E/UDATA/54540079/<12-hex-id>/).
// The default pack ("") maps directly to <ExeDir>/hdd so existing saves work unchanged;
// additional packs live under <ExeDir>/save_packs/<id>/.
namespace save_packs {

struct SaveEntry {
    std::string id;        // 12-hex Xbox save directory name
    std::string name;      // parsed from SaveMeta.xbx or .mc3R* filename
    uint64_t bytes = 0;    // total size of files in this save folder
    std::string modified;  // YYYY-MM-DD HH:MM local time
    std::filesystem::path path;
};

struct Pack {
    std::string id;    // "" for default hdd, else folder name under save_packs
    std::string name;  // display name
    std::filesystem::path root;
    std::vector<SaveEntry> saves;
    uint64_t total_bytes = 0;
};

std::filesystem::path PacksRoot();
std::filesystem::path PackPath(const std::string& id);
std::vector<Pack> List();

std::string ActiveId();
void SetActive(const std::string& id);

bool CreatePack(const std::string& name, bool clone_active, std::string& out_id);
bool DeletePack(const std::string& id);

bool ExportPackZip(const std::string& pack_id, const std::filesystem::path& zip_path);
bool ImportPackZip(const std::filesystem::path& zip_path, const std::string& pack_name, std::string& out_id);

bool ExportSaveZip(const std::string& pack_id, const std::string& save_id, const std::filesystem::path& zip_path);
bool ImportSaveIntoPack(const std::string& pack_id, const std::filesystem::path& src_zip_or_dir, int& imported_count);
bool CopySaveToPack(const std::string& from_pack, const std::string& save_id, const std::string& to_pack);
bool DeleteSave(const std::string& pack_id, const std::string& save_id);

bool LooksLikeSaveZip(const std::filesystem::path& zip_path);

}  // namespace save_packs
