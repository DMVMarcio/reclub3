#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>

// Files over HTTPS, by what the system has for it: WinHTTP (windows/https.cpp) or libcurl (linux/https.cpp).
namespace launcher::https {

// of at most 2 MB; status: HTTP's, 0 when nothing answered. False for any but 200
bool Get(const wchar_t* host, const wchar_t* path, const std::string& agent, std::string& out, uint32_t& status);

struct Transfer {
    std::atomic<uint64_t> done = 0, whole = 0;  // bytes, whole 0 while unknown
    std::atomic<float> speed = 0;               // bytes a second
    std::atomic<bool> cancel = false;
};
bool Download(const std::string& url, const std::string& agent, const std::filesystem::path& to, Transfer& transfer);

}  // namespace launcher::https
