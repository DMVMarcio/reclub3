#include "linux/processes.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include "core/log.h"

namespace {

struct Process {
    pid_t id;
    bool over = false;
    DWORD code = 1;
};

bool Over(Process& p) {
    if (p.over) return true;
    int status = 0;
    if (::waitpid(p.id, &status, WNOHANG) == 0) return false;
    p.over = true;
    p.code = WIFEXITED(status) ? DWORD(WEXITSTATUS(status)) : 1;
    return true;
}

// words apart at spaces, those in double quotes whole
std::vector<std::string> Words(const std::wstring& command) {
    std::vector<std::string> words;
    std::wstring word;
    bool quoted = false, any = false;
    for (wchar_t c : command + L" ") {
        if (c == L'"') {
            quoted = !quoted;
            any = true;
        } else if (c != L' ' || quoted) {
            word += c;
            any = true;
        } else if (any) {
            words.push_back(std::filesystem::path(std::exchange(word, {})).string());
            any = false;
        }
    }
    return words;
}

}  // namespace

HANDLE StartProcess(const std::wstring& command, const std::filesystem::path& folder, int output, int& group) {
    std::vector<std::string> words = Words(command);
    std::vector<char*> args;
    for (std::string& w : words) args.push_back(w.data());
    args.push_back(nullptr);
    pid_t child = ::fork();
    if (child < 0) return nullptr;
    if (!child) {
        // between fork and exec only what is safe there: calls of the system
        ::setpgid(0, group);
        ::setpriority(PRIO_PROCESS, 0, 10);
        if (output >= 0) {
            ::dup2(output, 1);
            ::dup2(output, 2);
        }
        if (::chdir(folder.c_str()) == 0) ::execv(args[0], args.data());
        ::_exit(127);
    }
    ::setpgid(child, group);
    if (!group) group = child;
    return new Process{child};
}

void EndGroup(int group) {
    if (group) ::kill(-group, SIGKILL);
}

DWORD WaitForMultipleObjects(DWORD count, const HANDLE* processes, BOOL all, DWORD ms) {
    for (DWORD waited = 0;; waited += 5) {
        DWORD over = 0;
        for (DWORD i = 0; i < count; i++) {
            if (!Over(*static_cast<Process*>(processes[i]))) continue;
            if (!all) return WAIT_OBJECT_0 + i;
            over++;
        }
        if (over == count) return WAIT_OBJECT_0;
        if (waited >= ms) return WAIT_TIMEOUT;
        Sleep(5);
    }
}

BOOL GetExitCodeProcess(HANDLE process, DWORD* code) {
    auto* p = static_cast<Process*>(process);
    bool over = Over(*p);
    *code = p->code;
    delete p;
    return over;
}
