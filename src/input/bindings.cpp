#include "input/bindings.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <toml++/toml.hpp>

namespace {

std::vector<std::string> Split(const std::string& text) {
    std::vector<std::string> names;
    std::stringstream list(text);
    for (std::string name; std::getline(list, name, ',');) {
        std::erase_if(name, [](char c) { return c == ' '; });
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (!name.empty()) names.push_back(name);
    }
    return names;
}

std::string Join(const std::vector<std::string>& names) {
    std::string text;
    for (const std::string& name : names) text += (text.empty() ? "" : ", ") + name;
    return text;
}

}  // namespace

Bindings::Bindings(Texts defaults, Same same, std::string kept)
    : defaults_(defaults), texts_(std::move(defaults)), same_(same), kept_(std::move(kept)) {}

std::vector<std::string> Bindings::Names(size_t control) const { return Split(texts_[control]); }

void Bindings::Rebind(size_t control, const std::string& name) {
    auto same = [&](const std::string& other) { return same_(other, name); };
    std::vector<std::string> old = Names(control), now = {name};
    if (!kept_.empty() && std::erase(old, kept_)) now.push_back(kept_);
    std::erase_if(old, same);
    for (size_t i = 0; i < texts_.size(); i++) {
        std::vector<std::string> names = Names(i);
        if (i == control || !std::erase_if(names, same)) continue;
        if (names.empty()) names = old;
        if (!names.empty()) texts_[i] = Join(names);
    }
    texts_[control] = Join(now);
    version_++;
}

void Bindings::Restore() {
    texts_ = defaults_;
    version_++;
}

void Bindings::Load(const void* settings, const char* table) {
    const auto& t = *static_cast<const toml::table*>(settings);
    for (size_t i = 0; i < texts_.size(); i++)
        if (auto text = t[table][controls::kAll[i].id].value<std::string>()) texts_[i] = *text;
    version_++;
}

void Bindings::Save(void* settings, const char* table) const {
    auto& t = *static_cast<toml::table*>(settings);
    if (!t[table].is_table()) t.insert_or_assign(table, toml::table{});
    for (size_t i = 0; i < texts_.size(); i++) t[table].as_table()->insert_or_assign(controls::kAll[i].id, texts_[i]);
}
