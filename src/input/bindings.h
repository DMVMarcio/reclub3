#pragma once
#include <array>
#include <string>
#include <vector>

#include "input/controls.h"

// What presses each control on one device: names, comma separated, a control per line of a settings table. Not locked:
// the device that owns it does that.
class Bindings {
public:
    using Texts = std::array<std::string, controls::kCount>;
    // same: whether two names are the same button. kept: a name that never leaves its control, may be empty
    using Same = bool (*)(const std::string&, const std::string&);
    Bindings(Texts defaults, Same same, std::string kept);

    std::vector<std::string> Names(size_t control) const;
    // The control gets the button alone. Another one that had it gets this one's old buttons if it is left without
    // any, so no control is ever lost, those of the menus among them.
    void Rebind(size_t control, const std::string& name);
    void Restore();
    bool Default() const { return texts_ == defaults_; }

    void Load(const void* settings, const char* table);  // toml::table
    void Save(void* settings, const char* table) const;  // into the table, made if missing

    uint32_t Version() const { return version_; }  // grows with each change

private:
    Texts defaults_, texts_;
    Same same_;
    std::string kept_;
    uint32_t version_ = 1;
};
