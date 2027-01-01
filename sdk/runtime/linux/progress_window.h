#pragma once
#include <memory>
#include <filesystem>
#include <string>

// A small window that tells how far some work is, before there is any other. On the thread that made it.
class ProgressWindow {
public:
    explicit ProgressWindow(const std::filesystem::path& title);
    ~ProgressWindow();
    bool Show(const std::wstring& line, float part);  // false: the player closed it

private:
    struct State;
    std::unique_ptr<State> state_;
};
