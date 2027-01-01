#include "launcher/https.h"

#include <dlfcn.h>

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <fstream>

#include "core/log.h"

namespace launcher::https {

namespace {

// The system's libcurl, loaded when it is there: every desktop has one, and its certificates are kept current with it.
// The numbers are of curl/curl.h, which never change.
constexpr int kUrl = 10002, kAgent = 10018, kHeaders = 10023, kWriteData = 10001, kProgressData = 10057, kWrite = 20011,
              kProgress = 20219, kFollow = 52, kMostRedirects = 68, kNoProgress = 43, kNoSignal = 99, kConnectTime = 78,
              kLowSpeed = 19, kLowSpeedTime = 20, kProtocols = 181, kRedirectProtocols = 182;
constexpr long kHttpsOnly = 2;
constexpr int kStatus = 0x200002;

struct Curl {
    void* (*init)() = nullptr;
    void (*cleanup)(void*) = nullptr;
    int (*perform)(void*) = nullptr;
    int (*setopt)(void*, int, ...) = nullptr;
    int (*getinfo)(void*, int, ...) = nullptr;
    void* (*append)(void*, const char*) = nullptr;
    void (*free_all)(void*) = nullptr;
    const char* (*strerror)(int) = nullptr;
    bool there = false;
};

const Curl& Library() {
    static const Curl curl = [] {
        Curl c;
        void* library = nullptr;
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"})
            if ((library = dlopen(name, RTLD_LAZY | RTLD_LOCAL))) break;
        if (!library) {
            LOGR("launcher: no libcurl, nothing can be downloaded");
            return c;
        }
        const auto find = [&](auto& to, const char* name) {
            to = reinterpret_cast<std::remove_reference_t<decltype(to)>>(dlsym(library, name));
            return to != nullptr;
        };
        c.there = find(c.init, "curl_easy_init") && find(c.cleanup, "curl_easy_cleanup") &&
                  find(c.perform, "curl_easy_perform") && find(c.setopt, "curl_easy_setopt") &&
                  find(c.getinfo, "curl_easy_getinfo") && find(c.append, "curl_slist_append") &&
                  find(c.free_all, "curl_slist_free_all") && find(c.strerror, "curl_easy_strerror");
        return c;
    }();
    return curl;
}

std::string Narrow(const wchar_t* text) { return std::filesystem::path(text).string(); }

class Request {
public:
    Request(const std::string& url, const std::string& agent)
        : curl_(Library()), handle_(curl_.there ? curl_.init() : nullptr) {
        if (!handle_) return;
        curl_.setopt(handle_, kUrl, url.c_str());
        curl_.setopt(handle_, kAgent, agent.c_str());
        curl_.setopt(handle_, kFollow, 1L);
        curl_.setopt(handle_, kMostRedirects, 6L);
        curl_.setopt(handle_, kProtocols, kHttpsOnly);
        curl_.setopt(handle_, kRedirectProtocols, kHttpsOnly);
        curl_.setopt(handle_, kNoSignal, 1L);
        curl_.setopt(handle_, kConnectTime, 15L);
        curl_.setopt(handle_, kLowSpeed, 1L);
        curl_.setopt(handle_, kLowSpeedTime, 20L);
    }
    ~Request() {
        if (handle_) curl_.cleanup(handle_);
    }
    Request(const Request&) = delete;
    Request& operator=(const Request&) = delete;

    template <class T>
    void Set(int option, T value) {
        if (handle_) curl_.setopt(handle_, option, value);
    }
    bool Run(uint32_t& status) {
        status = 0;
        if (!handle_) return false;
        const int error = curl_.perform(handle_);
        long code = 0;
        curl_.getinfo(handle_, kStatus, &code);
        status = uint32_t(code);
        if (error) LOGR("launcher: %s", curl_.strerror(error));
        return !error && status == 200;
    }

private:
    const Curl& curl_;
    void* handle_;
};

}  // namespace

bool Get(const wchar_t* host, const wchar_t* path, const std::string& agent, std::string& out, uint32_t& status) {
    out.clear();
    Request request("https://" + Narrow(host) + Narrow(path), agent);
    void* headers = Library().there ? Library().append(nullptr, "Accept: application/vnd.github+json") : nullptr;
    request.Set(kHeaders, headers);
    request.Set(kWriteData, &out);
    request.Set(
        kWrite, +[](const char* data, size_t size, size_t count, void* to) -> size_t {
            constexpr size_t kMost = 2u << 20;
            auto& text = *static_cast<std::string*>(to);
            if (text.size() + size * count > kMost) return 0;
            text.append(data, size * count);
            return size * count;
        });
    const bool ok = request.Run(status);
    if (headers) Library().free_all(headers);
    return ok;
}

bool Download(const std::string& url, const std::string& agent, const std::filesystem::path& to, Transfer& transfer) {
    struct Work {
        std::ofstream file;
        Transfer& transfer;
        std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    } work{std::ofstream(to, std::ios::binary), transfer};
    if (!work.file) return false;
    Request request(url, agent);
    request.Set(kWriteData, &work);
    request.Set(
        kWrite, +[](const char* data, size_t size, size_t count, void* at) -> size_t {
            auto& w = *static_cast<Work*>(at);
            if (w.transfer.cancel || !w.file.write(data, std::streamsize(size * count))) return 0;
            w.transfer.done += size * count;
            const std::chrono::duration<float> past = std::chrono::steady_clock::now() - w.start;
            w.transfer.speed = float(w.transfer.done) / std::max(past.count(), 0.1f);
            return size * count;
        });
    request.Set(kNoProgress, 0L);
    request.Set(kProgressData, &work);
    request.Set(
        kProgress, +[](void* at, int64_t whole, int64_t, int64_t, int64_t) -> int {
            auto& w = *static_cast<Work*>(at);
            if (whole > 0) w.transfer.whole = uint64_t(whole);
            return w.transfer.cancel;
        });
    uint32_t status = 0;
    const bool ok = request.Run(status);
    work.file.close();
    return ok && work.file;
}

}  // namespace launcher::https
