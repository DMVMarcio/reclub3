#pragma once
#include <memory>

#include "common/usage.h"

// Where the figures of usage.h come from: windows/usage_source.cpp and linux/usage_source.cpp
namespace usage {

class Source {
public:
    virtual ~Source() = default;
    virtual void Memory(Reading& now) = 0;  // what the card has in use
    virtual void Loads(Reading& now) = 0;   // since the last time
};
std::unique_ptr<Source> MakeSource(Reading& card);  // with the card's name and memory

}  // namespace usage
