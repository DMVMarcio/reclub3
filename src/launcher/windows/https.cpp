#include "launcher/https.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <winhttp.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace launcher::https {

namespace {

struct Closer {
    HINTERNET h = nullptr;
    ~Closer() {
        if (h) WinHttpCloseHandle(h);
    }
};

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

bool SplitUrl(const std::string& url, std::wstring& host, std::wstring& path, INTERNET_PORT& port, bool& secure) {
    std::wstring wurl = Utf8ToWide(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host_buf[512] = {};
    wchar_t path_buf[2048] = {};
    uc.lpszHostName = host_buf;
    uc.dwHostNameLength = DWORD(std::size(host_buf));
    uc.lpszUrlPath = path_buf;
    uc.dwUrlPathLength = DWORD(std::size(path_buf));
    if (!WinHttpCrackUrl(wurl.c_str(), DWORD(wurl.size()), 0, &uc)) return false;
    host = host_buf;
    path = path_buf;
    if (uc.lpszExtraInfo && uc.dwExtraInfoLength) path += uc.lpszExtraInfo;
    port = uc.nPort;
    secure = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    return true;
}

}  // namespace

bool Get(const wchar_t* host, const wchar_t* path, const std::string& agent, std::string& out, uint32_t& status_out) {
    status_out = 0;
    constexpr int kTimeout = 8000;
    const std::wstring ua = Utf8ToWide(agent);
    Closer session{WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!session.h) return false;
    WinHttpSetTimeouts(session.h, kTimeout, kTimeout, kTimeout, kTimeout);
    Closer conn{WinHttpConnect(session.h, host, INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!conn.h) return false;
    Closer req{WinHttpOpenRequest(conn.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                  WINHTTP_FLAG_SECURE)};
    if (!req.h) return false;
    const wchar_t* headers = L"Accept: application/vnd.github+json\r\n";
    if (!WinHttpSendRequest(req.h, headers, DWORD(-1), nullptr, 0, 0, 0) || !WinHttpReceiveResponse(req.h, nullptr))
        return false;
    DWORD sz = sizeof(DWORD), status = 0;
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &sz, nullptr);
    status_out = status;
    if (status_out != 200) return false;
    out.clear();
    std::vector<char> buf(1 << 14);
    for (DWORD got = 0;;) {
        if (!WinHttpReadData(req.h, buf.data(), DWORD(buf.size()), &got)) return false;
        if (!got) break;
        out.append(buf.data(), got);
        if (out.size() > (2u << 20)) return false;
    }
    return true;
}

bool Download(const std::string& start_url, const std::string& agent, const std::filesystem::path& dest,
              Transfer& transfer) {
    std::string url = start_url;
    constexpr int kTimeout = 20000;
    const std::wstring ua = Utf8ToWide(agent);
    for (int hops = 0; hops < 6; hops++) {
        std::wstring host, path;
        INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
        bool secure = true;
        if (!SplitUrl(url, host, path, port, secure)) return false;
        Closer session{WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
        if (!session.h) return false;
        WinHttpSetTimeouts(session.h, kTimeout, kTimeout, kTimeout, kTimeout);
        Closer conn{WinHttpConnect(session.h, host.c_str(), port, 0)};
        if (!conn.h) return false;
        DWORD flags = secure ? WINHTTP_FLAG_SECURE : 0;
        Closer req{WinHttpOpenRequest(conn.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES, flags)};
        if (!req.h) return false;
        DWORD opt = WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(req.h, WINHTTP_OPTION_DISABLE_FEATURE, &opt, sizeof(opt));
        if (!WinHttpSendRequest(req.h, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(req.h, nullptr))
            return false;
        DWORD status = 0, sz = sizeof(DWORD);
        WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &sz,
                            nullptr);
        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            DWORD len = 0;
            WinHttpQueryHeaders(req.h, WINHTTP_QUERY_LOCATION, nullptr, nullptr, &len, nullptr);
            if (!len) return false;
            std::wstring loc(len / sizeof(wchar_t), L'\0');
            if (!WinHttpQueryHeaders(req.h, WINHTTP_QUERY_LOCATION, nullptr, loc.data(), &len, nullptr)) return false;
            while (!loc.empty() && loc.back() == L'\0') loc.pop_back();
            int n = WideCharToMultiByte(CP_UTF8, 0, loc.data(), int(loc.size()), nullptr, 0, nullptr, nullptr);
            url.assign(size_t(n), '\0');
            WideCharToMultiByte(CP_UTF8, 0, loc.data(), int(loc.size()), url.data(), n, nullptr, nullptr);
            continue;
        }
        if (status != 200) return false;
        DWORD content_len = 0;
        sz = sizeof(DWORD);
        if (WinHttpQueryHeaders(req.h, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &content_len,
                                &sz, nullptr) &&
            content_len > 0) {
            transfer.whole = content_len;
        }
        std::ofstream file(dest, std::ios::binary);
        if (!file) return false;
        std::vector<char> buf(1 << 16);
        auto t0 = std::chrono::steady_clock::now();
        for (DWORD got = 0;;) {
            if (transfer.cancel || !WinHttpReadData(req.h, buf.data(), DWORD(buf.size()), &got)) return false;
            if (!got) break;
            if (!file.write(buf.data(), got)) return false;
            transfer.done += got;
            float elapsed = std::max(std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count(), 0.1f);
            transfer.speed = float(transfer.done) / elapsed;
        }
        file.close();
        return bool(file);
    }
    return false;
}

}  // namespace launcher::https
