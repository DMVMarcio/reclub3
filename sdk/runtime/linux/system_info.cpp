// the log's opening lines, in the place of app/system_info.cpp
#include <windows.h>
#include <sys/utsname.h>

#include <ctime>
#include <fstream>
#include <string>

#include "app/app.h"
#include "core/log.h"
#include "image_symbols.h"

namespace app {

namespace {

// the value of the first line that starts with name, without quotes
std::string Field(const char* file, const std::string& name) {
    std::ifstream f(file);
    for (std::string line; std::getline(f, line);) {
        if (line.compare(0, name.size(), name)) continue;
        line.erase(0, line.find_first_not_of(" \t:=\"", name.size()));
        while (!line.empty() && (line.back() == '"' || line.back() == ' ')) line.pop_back();
        return line;
    }
    return "unknown";
}

}  // namespace

void LogSystem() {
    std::time_t now = std::time(nullptr);
    char date[32] = {};
    std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
    LOGR("%ls (%s), %s", kGame.title, IMAGE_XBE, date);
    LOGR("Path: %s", ExeDir().c_str());
    utsname kernel{};
    uname(&kernel);
    LOGR("OS: %s, Linux %s", Field("/etc/os-release", "PRETTY_NAME").c_str(), kernel.release);
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    LOGR("CPU: %s (%u threads)", Field("/proc/cpuinfo", "model name").c_str(), si.dwNumberOfProcessors);
    MEMORYSTATUSEX mem{};
    GlobalMemoryStatusEx(&mem);
    LOGR("RAM: %.1f GB", double(mem.ullTotalPhys) / 1073741824.0);
    Mode desk = Desktop();
    LOGR("Desktop: %ux%u", desk.width, desk.height);
    LogSettings();
}

}  // namespace app
