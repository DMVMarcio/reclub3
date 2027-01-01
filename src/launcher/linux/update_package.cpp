#include "launcher/update_package.h"

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <iterator>
#include <string>

#include "app/app.h"
#include "core/log.h"

extern char** environ;

namespace fs = std::filesystem;

namespace launcher::update_package {

const wchar_t* const kFile = L"update.tar.gz";

Fit FitOf(const std::string& name) {
    return name.ends_with(".tar.gz") && name.find("linux") != std::string::npos ? Fit::Yes : Fit::None;
}

// by the system's tar, which puts nothing outside of the folder
bool Extract(const fs::path& package, const fs::path& to, const std::atomic<bool>&) {
    std::error_code ec;
    fs::create_directories(to, ec);
    std::string file = package.string(), folder = to.string();
    char tar[] = "tar", what[] = "-xzf", where[] = "-C", owner[] = "--no-same-owner";
    char* args[] = {tar, what, file.data(), where, folder.data(), owner, nullptr};
    pid_t child = 0;
    int status = 0;
    return posix_spawnp(&child, "tar", nullptr, nullptr, args, environ) == 0 && waitpid(child, &status, 0) == child &&
           WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

bool Apply(const fs::path& extracted, const fs::path& work) {
    constexpr const char* kTheirs[] = {"assets",   "hdd",  "save_packs", "addons",       "mods",
                                       "textures", "logs", "CrashDumps", "settings.toml"};
    const fs::path home = app::ExeDir();
    const fs::path program = fs::read_symlink("/proc/self/exe");
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(extracted, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        const fs::path name = it->path().lexically_relative(extracted);
        if (std::ranges::find(kTheirs, name.begin()->string()) != std::end(kTheirs)) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        const fs::path to = home / name;
        if (it->is_directory(ec)) {
            fs::create_directories(to, ec);
        } else {
            // a file in use is not written over but takes its name: this program goes on with the old one
            fs::path fresh = to;
            fresh += ".new";
            fs::copy_file(it->path(), fresh, fs::copy_options::overwrite_existing, ec);
            if (!ec) fs::rename(fresh, to, ec);
        }
        if (ec) break;
    }
    if (ec) {
        LOGE("updater: %s", ec.message().c_str());
        return false;
    }
    fs::remove_all(work, ec);
    // the same process, which is how Steam still takes it for the game it started
    std::string path = program.string();
    char* args[] = {path.data(), nullptr};
    execv(path.c_str(), args);
    LOGE("updater: it did not start again");
    return false;
}

}  // namespace launcher::update_package
