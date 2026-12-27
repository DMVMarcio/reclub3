#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// The player's own profiles, in the settings file's [[profile]] tables. The one in use follows every change of the
// settings, in the launcher and in the game, so there is nothing to save by hand.
namespace launcher::own_profiles {

// settings by their names in the file; what a profile has no value for is left as it is
using Values = std::map<std::string, uint32_t>;

struct Own {
    std::string name;
    uint32_t color = 0;      // one of kColors
    bool automatic = false;  // settings nobody saved, kept when a ready profile took their place
    Values values;
};
constexpr uint32_t kColors = 6;

std::vector<Own>& All();
int Active();  // -1 for none
void SetActive(int own);

Values Shown();    // the settings as they are
Values Current();  // the player's: the same, but while the game shows the console's picture beside theirs
void Apply(const Values& values);

void Load(const void* settings);  // toml::table
void Save(void* settings);        // toml::table, last of all that is written into it

}  // namespace launcher::own_profiles
