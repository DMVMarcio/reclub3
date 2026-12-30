#pragma once
#include <imgui.h>

#include <string>
#include <utility>
#include <vector>

// The list of what the player has added and can put in order: a row each, with its place, a switch and the arrows
// that move it.
namespace launcher::rows {

constexpr float kListWidth = 640;

struct Row {
    std::string key;  // of its own in the list
    std::string name, facts;
    bool on = true, there = true;
};

enum class Act { None, Up, Down, Switch };
struct Did {
    Act act = Act::None;
    size_t at = 0;
};
// chosen: the key of the one the page tells about; sure is taken back when it changes
Did Draw(const char* id, ImVec2 from, ImVec2 size, const std::vector<Row>& all, std::string& chosen, bool& sure);
void Empty(ImVec2 from, ImVec2 size, const std::string& title, const std::string& text);  // in the place of the rows

// what was done, to the list the rows were made of; true when there was something
template <class Item>
bool Apply(const Did& did, std::vector<Item>& items) {
    if (did.act == Act::Switch) items[did.at].on = !items[did.at].on;
    if (did.act == Act::Up) std::swap(items[did.at], items[did.at - 1]);
    if (did.act == Act::Down) std::swap(items[did.at], items[did.at + 1]);
    return did.act != Act::None;
}

}  // namespace launcher::rows
