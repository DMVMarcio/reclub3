#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include <string>
#include <string_view>

#include "app/app.h"
#include "common/party.h"

namespace party {

void Launch() {
    int count = 0;
    wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args) return;
    constexpr std::wstring_view kJoin = L"--party-join=";
    for (int i = 1; i < count; i++) {
        const std::wstring_view arg = args[i];
        if (arg == L"--party-host") Host(app::Get().bind_ip);
        if (!arg.starts_with(kJoin)) continue;
        std::string address;
        for (wchar_t c : arg.substr(kJoin.size())) address += c < 0x80 ? char(c) : '?';  // refused by Join
        Join(address);
    }
    LocalFree(args);
}

}  // namespace party
