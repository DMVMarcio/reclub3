// The start of the program, and its crashes: the log says where, in the game and in the host
#include <windows.h>

#include <dlfcn.h>
#include <signal.h>
#include <unistd.h>
#include <unwind.h>

#include <clocale>
#include <cstdlib>
#include <thread>

#include "app/app.h"
#include "core/log.h"
#include "kernel/kernel.h"

int wWinMain(HINSTANCE, HINSTANCE, PWSTR, int);  // app/main.cpp

namespace {

// where a host address is, as file+offset for llvm-symbolizer
void LogAddress(const char* what, void* address) {
    Dl_info in{};
    bool known = dladdr(address, &in) && in.dli_fname;
    LOGE("  %s %s+%zX %s", what, known ? in.dli_fname : "?", known ? size_t(static_cast<char*>(address) - static_cast<char*>(in.dli_fbase)) : size_t(address),
         known && in.dli_sname ? in.dli_sname : "");
}

_Unwind_Reason_Code Frame(_Unwind_Context* context, void* left) {
    LogAddress("from", reinterpret_cast<void*>(_Unwind_GetIP(context)));
    return --*static_cast<int*>(left) > 0 ? _URC_NO_REASON : _URC_END_OF_STACK;
}

void Crashed(int signal, siginfo_t* info, void* context) {
    static std::atomic<bool> once{false};
    if (once.exchange(true)) _exit(1);
    auto* at = static_cast<ucontext_t*>(context);
    LOGE("signal %d (%s), address %p", signal, sigabbrev_np(signal), info->si_addr);
    LogAddress("at", reinterpret_cast<void*>(at->uc_mcontext.gregs[REG_RIP]));
    kernel::Thread* t = kernel::Current();
    if (t && t->ctx) {
        LOGE("  guest thread %X, guest address %08llX", t->id, static_cast<unsigned long long>(uintptr_t(info->si_addr) - uintptr_t(kernel::g_base)));
        kernel::LogGuestStack(*t->ctx, 256);
    }
    logx::Flush();
    int left = 40;
    _Unwind_Backtrace(Frame, &left);
    logx::Flush();
    ::signal(signal, SIG_DFL);
    raise(signal);
}

}  // namespace

namespace app {

void CatchCrashes() {
    struct sigaction act{};
    act.sa_sigaction = Crashed;
    act.sa_flags = SA_SIGINFO;
    for (int signal : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGABRT}) sigaction(signal, &act, nullptr);
    signal(SIGPIPE, SIG_IGN);  // a socket closed at the other end is an error of the send
}

// the window opens at once: nothing shows before it
bool OpenSplash() { return false; }
void SplashFirstFrame() {}
void CloseSplash() {}

}  // namespace app

int main(int count, char** args) {
    // paths and names are UTF-8 whatever the player's language, and numbers keep their point
    if (!std::setlocale(LC_CTYPE, "C.UTF-8")) std::setlocale(LC_CTYPE, "en_US.UTF-8");
    SetArguments(count, args);
    return wWinMain(nullptr, nullptr, nullptr, 0);
}
