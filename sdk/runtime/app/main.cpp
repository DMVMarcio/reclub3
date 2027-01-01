// the host: window, message loop, crash dumps; the game is described by app::kGame
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef _WIN32
#include <dbghelp.h>
#endif
#include <timeapi.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cwchar>
#include <thread>

#include <imgui.h>
#include <backends/imgui_impl_win32.h>

#include "app/app.h"
#include "core/cost.h"
#include "core/input.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "gpu/capture.h"
#include "image_symbols.h"
#include "kernel/kernel.h"
#include "xdk/sound_capture.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace app {

namespace {

HWND g_hwnd = nullptr;
constexpr UINT kApplyDisplay = WM_APP + 1, kOpenWindow = WM_APP + 2;
bool g_mode_changed = false;
std::string g_monitor;  // the monitor setting the window was last placed by
bool g_apply_posted = false;  // a display apply is waiting in the queue or running

#ifdef _WIN32
// crash dump in CrashDumps beside the exe
LONG WINAPI WriteCrashDump(EXCEPTION_POINTERS* e) {
    // the dump holds no guest memory: the guest registers and return addresses go to the log
    if (kernel::Thread* t = kernel::Current(); e && t && t->ctx) {
        auto* r = e->ExceptionRecord;
        LOGE("exception %08lX at %p on guest thread %X", r->ExceptionCode, r->ExceptionAddress, t->id);
        if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
            uint64_t va = r->ExceptionInformation[1], g = uint64_t(reinterpret_cast<uintptr_t>(kernel::g_base));
            LOGE("  %s %llX, guest %08llX", r->ExceptionInformation[0] ? "write" : "read", (unsigned long long)va,
                 (unsigned long long)(va - g));
        }
        kernel::LogGuestStack(*t->ctx, 256);
    } else if (e && e->ExceptionRecord) {
        auto* r = e->ExceptionRecord;
        HMODULE mod = nullptr;
        wchar_t mod_path[MAX_PATH] = {};
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               static_cast<LPCWSTR>(r->ExceptionAddress), &mod)) {
            GetModuleFileNameW(mod, mod_path, MAX_PATH);
        }
        const uint64_t off =
            mod ? uint64_t(reinterpret_cast<uintptr_t>(r->ExceptionAddress) - reinterpret_cast<uintptr_t>(mod)) : 0;
        LOGE("host exception %08lX at %p (%ls+%llX)", r->ExceptionCode, r->ExceptionAddress,
             mod_path[0] ? mod_path : L"unknown", (unsigned long long)off);
        if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
            LOGE("  %s %p", r->ExceptionInformation[0] ? "write" : "read",
                 reinterpret_cast<void*>(r->ExceptionInformation[1]));
        }
    }
    logx::Flush();
    auto dir = ExeDir() / "CrashDumps";
    CreateDirectoryW(dir.c_str(), nullptr);
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[64];
    swprintf(name, 64, L"%ls.%04u.%02u.%02u_%02u.%02u.%02u.dmp", kGame.name, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
             t.wSecond);
    HANDLE f = CreateFileW((dir / name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return EXCEPTION_CONTINUE_SEARCH;
    MINIDUMP_EXCEPTION_INFORMATION info{GetCurrentThreadId(), e, FALSE};
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f,
                      MINIDUMP_TYPE(MiniDumpWithDataSegs | MiniDumpWithHandleData | MiniDumpWithThreadInfo |
                                    MiniDumpWithUnloadedModules | MiniDumpWithIndirectlyReferencedMemory),
                      e ? &info : nullptr, nullptr, nullptr);
    CloseHandle(f);
    logx::Flush();
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

void DumpThreads() {
    // still set from the last F3: the title presents nothing, so no frame will take its state
    if (gpu::g_capture.exchange(true)) kernel::WriteState(gpu::CaptureFolder("hang_"));
    for (auto& t : kernel::Threads()) {
        if (!t->ctx) continue;
        LOGR("thread %X", t->id);
        kernel::LogGuestStack(*t->ctx, 32);
    }
}

MONITORINFOEXW WindowMonitorInfo() {
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
    return mi;
}

RECT MonitorRect(const std::string& device) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(static_cast<HMONITOR>(FindMonitor(device)), &mi);
    return mi.rcMonitor;
}

// only when the setting changed, so a window dragged to another monitor stays there
void FollowMonitorSetting() {
    std::string monitor;
    {
        std::lock_guard lock(UiLock());
        monitor = Get().monitor;
    }
    if (monitor == g_monitor) return;
    g_monitor = monitor;
    RECT r = MonitorRect(monitor);
    SetWindowPos(g_hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

// window thread only
void ApplyNow() {
    const Settings& s = Get();
    if (g_mode_changed) {
        ChangeDisplaySettingsExW(WindowMonitorInfo().szDevice, nullptr, nullptr, 0, nullptr);
        g_mode_changed = false;
    }
    FollowMonitorSetting();
    MONITORINFOEXW mi = WindowMonitorInfo();
    Mode out = Output();
    LONG_PTR visible = IsWindowVisible(g_hwnd) ? WS_VISIBLE : 0;  // a window held back for a splash or handover stays so
    DEVMODEW desktop{};
    desktop.dmSize = sizeof(desktop);
    EnumDisplaySettingsW(mi.szDevice, ENUM_REGISTRY_SETTINGS, &desktop);
    // the desktop's own size is no mode change: switching to it anyway blanks the screen for nothing
    if (s.display_mode == DisplayMode::Fullscreen && s.width && s.height &&
        (s.width != desktop.dmPelsWidth || s.height != desktop.dmPelsHeight)) {
        DEVMODEW dm{};
        dm.dmSize = sizeof(dm);
        dm.dmPelsWidth = s.width;
        dm.dmPelsHeight = s.height;
        dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
        g_mode_changed = ChangeDisplaySettingsExW(mi.szDevice, &dm, nullptr, CDS_FULLSCREEN, nullptr) == DISP_CHANGE_SUCCESSFUL;
        mi = WindowMonitorInfo();
    }
    if (s.display_mode == DisplayMode::Windowed) {
        RECT r{0, 0, LONG(out.width), LONG(out.height)};
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        int w = r.right - r.left, h = r.bottom - r.top;
        const RECT& a = mi.rcWork;
        // a size the desktop has no room for, its own above all, would leave the frame and part of the picture outside
        if (int frame_w = w - int(out.width), frame_h = h - int(out.height); w > a.right - a.left || h > a.bottom - a.top) {
            float fit = std::min(float(a.right - a.left - frame_w) / float(out.width),
                                 float(a.bottom - a.top - frame_h) / float(out.height)) * 0.94f;
            w = int(float(out.width) * fit) + frame_w;
            h = int(float(out.height) * fit) + frame_h;
        }
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | visible);
        SetWindowPos(g_hwnd, HWND_NOTOPMOST, a.left + (a.right - a.left - w) / 2, a.top + (a.bottom - a.top - h) / 2, w, h,
                     SWP_FRAMECHANGED);
    } else {
        const RECT& m = mi.rcMonitor;
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_POPUP | visible);
        SetWindowPos(g_hwnd, HWND_NOTOPMOST, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED);
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    {
        std::lock_guard lock(UiLock());
        if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 1;
    }
    if (intptr_t result = 0; kGame.message && kGame.message(hwnd, msg, wp, lp, &result)) return result;
    switch (msg) {
        case WM_KEYDOWN:
            if (HIWORD(lp) & KF_REPEAT) return 0;
            if (wp == VK_F3) DumpThreads();
            if (wp == VK_F4 && dsound::g_toggle_capture) {
                dsound::g_toggle_capture();
                if (dsound::g_capture) kernel::WriteState(dsound::g_capture.Folder());
            }
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) {
                // a changed display mode steps aside for the desktop, minimized, and comes back on return; not while
                // handing over to the next instance, which runs in the same mode
                if (g_mode_changed && !kernel::g_relaunching) {
                    ChangeDisplaySettingsExW(WindowMonitorInfo().szDevice, nullptr, nullptr, 0, nullptr);
                    g_mode_changed = false;
                    ShowWindow(hwnd, SW_MINIMIZE);
                }
            } else if (Get().display_mode == DisplayMode::Fullscreen && Get().width && Get().height && !g_mode_changed &&
                       IsWindowVisible(hwnd) && !g_apply_posted) {
                // once: restoring the window activates it again from inside the apply, and a second apply switched
                // the mode back and forth, after which presents were not taken for a while (the game stood still
                // until the next alt-tab)
                g_apply_posted = true;
                PostMessageW(hwnd, kApplyDisplay, 0, 0);
            }
            break;
        case kApplyDisplay:
            if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
            ApplyNow();
            g_apply_posted = false;
            return 0;
        case kOpenWindow:
            CloseSplash();
            if (wp) ApplyNow();
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

#ifndef _WIN32
void CatchCrashes();  // linux/main.cpp
#endif

std::filesystem::path ExeDir() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return std::filesystem::path(p).parent_path();
}

int Instance() {
    static const int n = [] {
        const wchar_t* p = std::wcsstr(GetCommandLineW(), L"--instance");
        return p ? std::max(0, std::min(8, _wtoi(p + 10))) : 0;
    }();
    return n;
}

void* Window() { return g_hwnd; }

std::recursive_mutex& UiLock() {
    static std::recursive_mutex m;
    return m;
}

void ApplyDisplay() { PostMessageW(g_hwnd, kApplyDisplay, 0, 0); }
void OpenGameWindow(bool apply) { SendMessageW(g_hwnd, kOpenWindow, apply, 0); }

// the game window's monitor's refresh rate, read again each second (a mode change, a move to another monitor); 0
// when unreadable
uint32_t RefreshRate() {
    static std::atomic<uint32_t> rate = 0;
    static std::atomic<ULONGLONG> next = 0;
    if (ULONGLONG now = GetTickCount64(); now >= next) {
        next = now + 1000;
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        DEVMODEW mode{};
        mode.dmSize = sizeof(mode);
        rate = GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi) &&
                       EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1
                   ? mode.dmDisplayFrequency
                   : 0;
    }
    return rate;
}

namespace {

// XBE_PERF=seconds: the frames of each such stretch, and the time the title and its drawing took of them before the wait
void MeasureFrame(std::chrono::steady_clock::time_point waits, std::chrono::steady_clock::time_point done) {
    using ms = std::chrono::duration<double, std::milli>;
    static const double stretch = [] {
        const char* v = std::getenv("XBE_PERF");
        return v ? std::max(std::atof(v), 1.0) * 1000 : 0;
    }();
    if (!stretch) return;
    static std::chrono::steady_clock::time_point since = done, last = done;
    static std::vector<double> work, whole;
    work.push_back(ms(waits - last).count());
    whole.push_back(ms(done - last).count());
    last = done;
    double t = ms(done - since).count();
    if (t < stretch) return;
    std::sort(work.begin(), work.end());
    std::sort(whole.begin(), whole.end());
    auto at = [](const std::vector<double>& v, double part) { return v[size_t(double(v.size() - 1) * part)]; };
    LOGR("perf: %.2f fps, work median %.2f ms, 99%% %.2f, max %.2f; frame median %.2f ms, 99%% %.2f, max %.2f",
         double(whole.size()) * 1000 / t, at(work, 0.5), at(work, 0.99), work.back(), at(whole, 0.5), at(whole, 0.99),
         whole.back());
    since = done;
    work.clear();
    whole.clear();
}

}  // namespace

void Pace(uint32_t blanks) {
    using clock = std::chrono::steady_clock;
    static clock::time_point next = clock::now();
    uint32_t cap = Get().fps_cap;
    if (cap == kFpsCapRefresh) cap = RefreshRate();
    auto now = clock::now();
    constexpr uint64_t kSecond = 1000000000ull, kBlankRate = 60;
    uint64_t ns = cap ? kSecond / cap : 0;
    if (blanks > 1) ns = std::max(ns, blanks * kSecond / kBlankRate);
    if (!ns) {
        next = now;
        MeasureFrame(now, now);
        return;
    }
    auto period = std::chrono::nanoseconds(ns);
    next += period;
    if (next < now - period) next = now;
    cost::Scope waits(cost::kTitle, cost::kWaits);
    while (clock::now() + std::chrono::milliseconds(2) < next) Sleep(1);
    while (clock::now() < next) std::this_thread::yield();
    MeasureFrame(now, clock::now());
}

}  // namespace app

namespace {

// on the setting's monitor; relaunched, where the previous instance's window was (kernel::Relaunch)
RECT StartRect() {
    RECT r = app::MonitorRect(app::Get().monitor);
    RECT from{};
    const wchar_t* p = std::wcsstr(GetCommandLineW(), L" --window ");
    if (p && swscanf(p + 10, L"%ld,%ld,%ld,%ld", &from.left, &from.top, &from.right, &from.bottom) == 4) r = from;
    return r;
}

// a sound capture dropped on the executable, empty for a normal start
std::filesystem::path DroppedCapture() {
    std::filesystem::path file;
    if (__argc == 2) file = __wargv[1];
    return file.extension() == dsound::kCaptureExtension ? file : std::filesystem::path();
}

int MixDropped(const std::filesystem::path& capture, const app::GameFiles& game) {
    std::filesystem::path mix;
    if (dsound::g_remix) mix = dsound::g_remix(capture, game.xbe);
    std::wstring text = L"The sound capture could not be mixed.";
    if (!mix.empty()) text = L"Saved " + mix.wstring();
    MessageBoxW(nullptr, text.c_str(), app::kGame.short_title, MB_OK);
    return mix.empty();
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
#ifdef _WIN32
    SetUnhandledExceptionFilter(app::WriteCrashDump);
    std::signal(SIGABRT, [](int) { app::WriteCrashDump(nullptr); });
    timeBeginPeriod(1);
    // Load dynamically so Windows 10 builds before 1703 do not fail at process launch.
    using SetDpiCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    if (auto fn = reinterpret_cast<SetDpiCtxFn>(
            reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")))) {
        fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    } else {
        SetProcessDPIAware();
    }
#else
    app::CatchCrashes();
#endif
    // one log a session: a relaunch into another image carries on its predecessor's
    bool relaunched = std::wcsstr(GetCommandLineW(), L"--relaunched") != nullptr;
    std::string log = app::kGame.log;
    if (app::Instance() > 1) log += "-" + std::to_string(app::Instance());
    std::filesystem::path capture = DroppedCapture();
    logx::InitW((app::ExeDir() / L"logs").wstring().c_str(), log.c_str(), relaunched || !capture.empty());
    app::Load();
    if (app::kGame.init) app::kGame.init();
    if (relaunched && !logx::kVerbose) LOGR("Relaunched: %s", IMAGE_XBE);
    else if (capture.empty()) app::LogSystem();
    logx::Flush();

    if (!relaunched && capture.empty() && app::kGame.start && !app::kGame.start()) {
        logx::Flush();
        return 0;
    }

    app::GameFiles game;
    if (!app::FindGame(game)) return 1;
    if (!capture.empty()) return MixDropped(capture, game);
    if (!app::PrepareGameCode(game)) return 1;

    bool splash = app::OpenSplash(), handover = app::StartHandover();

    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = app::WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                               GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = app::kGame.name;
    RegisterClassExW(&wc);
    app::g_monitor = app::Get().monitor;
    RECT start = StartRect();
    app::g_hwnd = CreateWindowExW(0, wc.lpszClassName, app::kGame.title, WS_POPUP, start.left, start.top,
                                  start.right - start.left, start.bottom - start.top, nullptr, nullptr, inst, nullptr);
    // behind a splash the window stays hidden until the game's first frame; handed over, it is set up hidden
    if (handover) {
        app::ApplyNow();
    } else if (!splash) {
        app::ApplyNow();
        ShowWindow(app::g_hwnd, SW_SHOW);
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    ImGui_ImplWin32_Init(app::g_hwnd);

    input::Init();
    if (app::kGame.window) app::kGame.window(app::g_hwnd);
    std::filesystem::path hdd_path;
    if (app::Instance() > 1) {
        std::wstring hdd = app::kGame.hdd ? app::kGame.hdd : L"hdd";
        hdd += std::to_wstring(app::Instance());
        hdd_path = app::ExeDir() / hdd;
    } else if (!app::Get().save_pack.empty()) {
        const std::string& sp = app::Get().save_pack;
        std::wstring wsp;
        int n = MultiByteToWideChar(CP_UTF8, 0, sp.data(), int(sp.size()), nullptr, 0);
        if (n > 0) {
            wsp.resize(size_t(n));
            MultiByteToWideChar(CP_UTF8, 0, sp.data(), int(sp.size()), wsp.data(), n);
        }
        hdd_path = wsp.empty() ? (app::ExeDir() / (app::kGame.hdd ? app::kGame.hdd : L"hdd"))
                               : (app::ExeDir() / L"save_packs" / wsp);
    } else {
        hdd_path = app::ExeDir() / (app::kGame.hdd ? app::kGame.hdd : L"hdd");
    }
    if (app::Instance())
        SetWindowTextW(app::g_hwnd, (std::wstring(app::kGame.title) + L" [" + std::to_wstring(app::Instance()) + L"]").c_str());
    if (!kernel::Boot(std::move(game.xbe), IMAGE_XBE, game.dir.string(), hdd_path.string())) {
        MessageBoxW(app::g_hwnd, L"The game failed to start, see the log in the logs folder.", app::kGame.short_title,
                    MB_ICONERROR);
        return 1;
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (dsound::g_capture) dsound::g_toggle_capture();
    if (app::g_mode_changed) ChangeDisplaySettingsW(nullptr, 0);
    logx::Flush();
    kernel::Shutdown(0);
}
