#pragma once
#include <filesystem>
#include <string>
#include <vector>

// Windows' own windows and services for files.
namespace launcher::files {

enum class Kind { Zip, Folder, Music };
std::vector<std::filesystem::path> Choose(Kind kind);             // by the player, none when they leave
std::filesystem::path SaveZip(const std::wstring& default_name);  // empty when cancelled
void Show(const std::filesystem::path& folder);                   // in the Explorer; made when it is not there
bool Recycle(const std::filesystem::path& folder);                // into the recycle bin; false when it is still there
std::string NameOf(const std::filesystem::path& path);            // a folder's, or a file's without its ending; UTF-8
// with only the letters of the system's code page: the runtime keeps the paths of what the game opens in it
std::wstring Plain(const std::wstring& name);
// a name in this folder that Windows takes and nothing has yet: as wanted, or with a number after it
std::filesystem::path Free(const std::filesystem::path& folder, const std::wstring& wanted,
                           const std::wstring& ending = {});

}  // namespace launcher::files
