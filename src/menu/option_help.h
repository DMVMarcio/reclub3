#pragma once
#include <string>

#include "menu/option_list.h"

// What an option does, by its label in option_list.h, in the languages the port offers.
namespace option_help {

struct Help {
    int cost;  // to the graphics card: 0 nothing worth telling to kCosts - 1 a lot, -1 where it means nothing
    const char* text;
};
Help About(const std::string& label);
const char* PageName(option_list::Page page);

constexpr int kCosts = 4;
const char* CostTitle();
const char* CostName(int cost);

}  // namespace option_help
