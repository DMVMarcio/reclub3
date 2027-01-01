// Memory, files, handles, threads and libraries of <windows.h> over Linux's own
#include <windows.h>
#include <d3dcompiler.h>
#include <shellapi.h>

#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/inotify.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include "core/log.h"

namespace {

using Clock = std::chrono::steady_clock;

thread_local DWORD t_error = 0;

// what a HANDLE points to
struct Object {
    virtual ~Object() = default;
    virtual bool Wait(DWORD) { return false; }
};

struct Event final : Object {
    std::mutex lock;
    std::condition_variable changed;
    bool manual = false, set = false;
    bool Wait(DWORD ms) override {
        std::unique_lock held(lock);
        if (ms == INFINITE) changed.wait(held, [&] { return set; });
        else if (!changed.wait_for(held, std::chrono::milliseconds(ms), [&] { return set; })) return false;
        if (!manual) set = false;
        return true;
    }
};

struct Timer final : Object {
    Clock::time_point due{};
    bool Wait(DWORD) override {
        std::this_thread::sleep_until(due);
        return true;
    }
};

struct File final : Object {
    int fd = -1;
    ~File() override { ::close(fd); }
};

struct Thread final : Object {};

struct Mutex final : Object {
    int fd = -1;
    bool Wait(DWORD ms) override { return ::flock(fd, LOCK_EX | (ms == INFINITE ? 0 : LOCK_NB)) == 0; }
    ~Mutex() override { ::close(fd); }
};

// the folder and all in it, which the kernel watches one by one
struct Watch final : Object {
    int fd = -1;
    std::filesystem::path folder;
    bool below = false;
    ~Watch() override { ::close(fd); }
    bool Wait(DWORD ms) override {
        pollfd p{fd, POLLIN, 0};
        return ::poll(&p, 1, ms == INFINITE ? -1 : int(ms)) > 0;
    }
    bool Look() const {
        constexpr uint32_t kChanges = IN_CREATE | IN_DELETE | IN_MOVE | IN_CLOSE_WRITE | IN_DELETE_SELF | IN_MOVE_SELF;
        if (::inotify_add_watch(fd, folder.c_str(), kChanges) < 0) return false;
        std::error_code ec;
        if (below)
            for (auto it = std::filesystem::recursive_directory_iterator(folder, ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
                if (it->is_directory(ec)) ::inotify_add_watch(fd, it->path().c_str(), kChanges);
        return true;
    }
};

File* FileOf(HANDLE h) { return h && h != INVALID_HANDLE_VALUE ? static_cast<File*>(static_cast<Object*>(h)) : nullptr; }

bool Failed() {
    t_error = DWORD(errno);
    return false;
}

struct ThreadEnds {};  // thrown by ExitThread up to where the thread began, past the recompiled code

struct Begin {
    ThreadStart start;
    void* argument;
};

void* Run(void* p) {
    Begin begin = *static_cast<Begin*>(p);
    delete static_cast<Begin*>(p);
    try {
        begin.start(begin.argument);
    } catch (const ThreadEnds&) {
    }
    return nullptr;
}

// reservations by their start, for a release gives no size
std::mutex g_memory_lock;
std::map<uintptr_t, size_t> g_memory;

std::wstring g_line;
constexpr size_t kPage = 4096;

}  // namespace

DWORD GetLastError() { return t_error; }
void SetLastError(DWORD error) { t_error = error; }

// ---- threads and time

HANDLE CreateThread(void*, size_t stack, ThreadStart start, void* argument, DWORD, DWORD*) {
    pthread_attr_t how;
    pthread_attr_init(&how);
    if (stack) pthread_attr_setstacksize(&how, stack);
    pthread_attr_setdetachstate(&how, PTHREAD_CREATE_DETACHED);
    pthread_t made;
    auto* begin = new Begin{start, argument};
    int error = pthread_create(&made, &how, Run, begin);
    pthread_attr_destroy(&how);
    if (!error) return static_cast<Object*>(new Thread);
    delete begin;
    t_error = DWORD(error);
    return nullptr;
}

void ExitThread(DWORD) { throw ThreadEnds{}; }

HANDLE GetCurrentThread() { return HANDLE(intptr_t(-2)); }
HANDLE GetCurrentProcess() { return INVALID_HANDLE_VALUE; }
DWORD GetCurrentThreadId() { return DWORD(::syscall(SYS_gettid)); }
DWORD GetCurrentProcessId() { return DWORD(::getpid()); }

BOOL SetThreadPriority(HANDLE, int priority) {
    int nice = priority >= THREAD_PRIORITY_TIME_CRITICAL ? -15 : -5 * priority;
    return ::setpriority(PRIO_PROCESS, id_t(GetCurrentThreadId()), nice) == 0;
}

HRESULT SetThreadDescription(HANDLE, const wchar_t* name) {
    std::string plain;
    for (; *name && plain.size() < 15; name++) plain += char(*name);
    pthread_setname_np(pthread_self(), plain.c_str());
    return S_OK;
}

HANDLE CreateEventW(void*, BOOL manual, BOOL set, const wchar_t*) {
    auto* e = new Event;
    e->manual = manual;
    e->set = set;
    return static_cast<Object*>(e);
}

HANDLE OpenEventW(DWORD, BOOL, const wchar_t*) { return nullptr; }

HANDLE CreateMutexW(void*, BOOL, const wchar_t* name) {
    const char* folder = std::getenv("XDG_RUNTIME_DIR");
    auto* m = new Mutex;
    m->fd = ::open((std::filesystem::path(folder ? folder : "/tmp") / (std::wstring(name) + L".lock")).c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    return static_cast<Object*>(m);
}

BOOL ReleaseMutex(HANDLE h) { return ::flock(static_cast<Mutex*>(static_cast<Object*>(h))->fd, LOCK_UN) == 0; }

BOOL SetEvent(HANDLE h) {
    auto* e = static_cast<Event*>(static_cast<Object*>(h));
    {
        std::lock_guard held(e->lock);
        e->set = true;
    }
    e->manual ? e->changed.notify_all() : e->changed.notify_one();
    return TRUE;
}

BOOL ResetEvent(HANDLE h) {
    auto* e = static_cast<Event*>(static_cast<Object*>(h));
    std::lock_guard held(e->lock);
    e->set = false;
    return TRUE;
}

DWORD WaitForSingleObject(HANDLE h, DWORD ms) { return static_cast<Object*>(h)->Wait(ms) ? WAIT_OBJECT_0 : WAIT_TIMEOUT; }

BOOL CloseHandle(HANDLE h) {
    if (!h || intptr_t(h) < 0) return FALSE;
    delete static_cast<Object*>(h);
    return TRUE;
}

HANDLE FindFirstChangeNotificationW(const std::filesystem::path& folder, BOOL below, DWORD) {
    auto* watch = new Watch;
    watch->fd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    watch->folder = folder;
    watch->below = below;
    if (watch->fd >= 0 && watch->Look()) return static_cast<Object*>(watch);
    Failed();
    delete watch;
    return INVALID_HANDLE_VALUE;
}

BOOL FindNextChangeNotification(HANDLE h) {
    auto* watch = static_cast<Watch*>(static_cast<Object*>(h));
    char events[4096];
    while (::read(watch->fd, events, sizeof(events)) > 0) {
    }
    return watch->Look();  // with the folders that are new
}

BOOL FindCloseChangeNotification(HANDLE h) { return CloseHandle(h); }

void Sleep(DWORD ms) {
    if (!ms) std::this_thread::yield();
    else std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

uint64_t GetTickCount64() {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count());
}

void GetLocalTime(SYSTEMTIME* out) {
    timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    std::tm t;
    localtime_r(&now.tv_sec, &t);
    *out = {WORD(t.tm_year + 1900), WORD(t.tm_mon + 1), WORD(t.tm_wday), WORD(t.tm_mday), WORD(t.tm_hour), WORD(t.tm_min), WORD(t.tm_sec),
            WORD(now.tv_nsec / 1000000)};
}

BOOL QueryPerformanceCounter(LARGE_INTEGER* count) {
    count->QuadPart = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();
    return TRUE;
}

BOOL QueryPerformanceFrequency(LARGE_INTEGER* rate) {
    rate->QuadPart = 1000000000;
    return TRUE;
}

HANDLE CreateWaitableTimerExW(void*, const wchar_t*, DWORD, DWORD) { return static_cast<Object*>(new Timer); }

BOOL SetWaitableTimer(HANDLE h, const LARGE_INTEGER* due, LONG, void*, void*, BOOL) {
    // below zero: from now, in steps of 100 ns, the only kind asked for
    static_cast<Timer*>(static_cast<Object*>(h))->due = Clock::now() + std::chrono::nanoseconds(-due->QuadPart * 100);
    return TRUE;
}

// ---- memory

void* VirtualAlloc(void* at, size_t size, DWORD how, DWORD) {
    size = (size + kPage - 1) & ~(kPage - 1);
    if (!(how & MEM_RESERVE)) {
        if (::mprotect(at, size, PROT_READ | PROT_WRITE) == 0) return at;
        Failed();
        return nullptr;
    }
    int flags = MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | (at ? MAP_FIXED_NOREPLACE : 0);
    void* made = ::mmap(at, size, how & MEM_COMMIT ? PROT_READ | PROT_WRITE : PROT_NONE, flags, -1, 0);
    if (made == MAP_FAILED) {
        Failed();
        return nullptr;
    }
    // a kernel older than the flag takes the address as a wish
    if (at && made != at) {
        ::munmap(made, size);
        return nullptr;
    }
    std::lock_guard held(g_memory_lock);
    g_memory[uintptr_t(made)] = size;
    return made;
}

BOOL VirtualFree(void* at, size_t size, DWORD how) {
    if (how & MEM_DECOMMIT)  // fresh pages in the place of the old, as Windows gives zeroes the next time
        return ::mmap(at, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0) == at || Failed();
    std::lock_guard held(g_memory_lock);
    auto it = g_memory.find(uintptr_t(at));
    if (it == g_memory.end()) return FALSE;
    ::munmap(at, it->second);
    g_memory.erase(it);
    return TRUE;
}

HANDLE CreateFileMappingW(HANDLE, void*, DWORD, DWORD high, DWORD low, const wchar_t*) {
    int fd = ::memfd_create("memory", MFD_CLOEXEC);
    if (fd < 0 || ::ftruncate(fd, off_t(uint64_t(high) << 32 | low)) != 0) {
        Failed();
        return nullptr;
    }
    auto* f = new File;
    f->fd = fd;
    return static_cast<Object*>(f);
}

void* MapViewOfFileEx(HANDLE mapping, DWORD, DWORD high, DWORD low, size_t size, void* at) {
    void* made = ::mmap(at, size, PROT_READ | PROT_WRITE, MAP_SHARED | (at ? MAP_FIXED_NOREPLACE : 0), FileOf(mapping)->fd,
                        off_t(uint64_t(high) << 32 | low));
    if (made == MAP_FAILED) {
        Failed();
        return nullptr;
    }
    std::lock_guard held(g_memory_lock);
    g_memory[uintptr_t(made)] = size;
    return made;
}

BOOL UnmapViewOfFile(const void* at) { return VirtualFree(const_cast<void*>(at), 0, MEM_RELEASE); }

// ---- files

HANDLE CreateFileW(const std::filesystem::path& name, DWORD access, DWORD, void*, DWORD disposition, DWORD, HANDLE) {
    int flags = O_CLOEXEC | (access & GENERIC_WRITE ? (access & GENERIC_READ ? O_RDWR : O_WRONLY) : O_RDONLY);
    if (disposition == CREATE_ALWAYS) flags |= O_CREAT | O_TRUNC;
    if (disposition == CREATE_NEW) flags |= O_CREAT | O_EXCL;
    if (disposition == OPEN_ALWAYS) flags |= O_CREAT;
    int fd = ::open(name.c_str(), flags, 0644);
    if (fd < 0) {
        Failed();
        return INVALID_HANDLE_VALUE;
    }
    auto* f = new File;
    f->fd = fd;
    return static_cast<Object*>(f);
}

BOOL ReadFile(HANDLE file, void* to, DWORD size, DWORD* got, OVERLAPPED* at) {
    int fd = FileOf(file)->fd;
    off_t from = at ? off_t(uint64_t(at->OffsetHigh) << 32 | at->Offset) : 0;
    size_t done = 0;
    while (done < size) {
        ssize_t n = at ? ::pread(fd, static_cast<char*>(to) + done, size - done, from + off_t(done)) : ::read(fd, static_cast<char*>(to) + done, size - done);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return Failed();
        if (!n) break;
        done += size_t(n);
    }
    if (at) at->InternalHigh = done;
    if (got) *got = DWORD(done);
    return TRUE;
}

BOOL WriteFile(HANDLE file, const void* from, DWORD size, DWORD* put, OVERLAPPED*) {
    size_t done = 0;
    while (done < size) {
        ssize_t n = ::write(FileOf(file)->fd, static_cast<const char*>(from) + done, size - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return Failed();
        done += size_t(n);
    }
    if (put) *put = DWORD(done);
    return TRUE;
}

BOOL GetOverlappedResult(HANDLE, OVERLAPPED* at, DWORD* got, BOOL) {
    *got = DWORD(at->InternalHigh);
    return TRUE;
}

BOOL GetFileAttributesExW(const std::filesystem::path& name, GET_FILEEX_INFO_LEVELS, WIN32_FILE_ATTRIBUTE_DATA* out) {
    struct stat s;
    if (::stat(name.c_str(), &s) != 0) return Failed();
    *out = {};
    out->dwFileAttributes = S_ISDIR(s.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    uint64_t time = uint64_t(s.st_mtim.tv_sec) * 10000000 + uint64_t(s.st_mtim.tv_nsec) / 100;  // from 1970 is as good
    out->ftLastWriteTime = {DWORD(time), DWORD(time >> 32)};
    out->nFileSizeHigh = DWORD(uint64_t(s.st_size) >> 32);
    out->nFileSizeLow = DWORD(s.st_size);
    return TRUE;
}

BOOL CreateDirectoryW(const std::filesystem::path& name, void*) { return ::mkdir(name.c_str(), 0755) == 0 || Failed(); }
BOOL MoveFileExW(const std::filesystem::path& from, const std::filesystem::path& to, DWORD) { return ::rename(from.c_str(), to.c_str()) == 0 || Failed(); }
BOOL DeleteFileW(const std::filesystem::path& name) { return ::unlink(name.c_str()) == 0 || Failed(); }

BOOL GetDiskFreeSpaceExW(const std::filesystem::path& folder, ULARGE_INTEGER* mine, ULARGE_INTEGER* total, ULARGE_INTEGER* free) {
    struct statvfs s;
    if (::statvfs(folder.c_str(), &s) != 0) return Failed();
    if (mine) mine->QuadPart = uint64_t(s.f_bavail) * s.f_frsize;
    if (total) total->QuadPart = uint64_t(s.f_blocks) * s.f_frsize;
    if (free) free->QuadPart = uint64_t(s.f_bfree) * s.f_frsize;
    return TRUE;
}

// ---- libraries, the executable, its arguments

HMODULE LoadLibraryW(const std::filesystem::path& name) {
    std::string file = name.string();
    // by its name alone, wherever asked for
    bool compiler = name.filename() == "dxcompiler.dll";
    if (compiler) file = "libdxcompiler.so";  // the executable's RUNPATH has lib/
    if (file == "vulkan-1.dll") file = "libvulkan.so.1";
    void* library = ::dlopen(file.c_str(), RTLD_LAZY | (name.has_parent_path() && !compiler ? RTLD_GLOBAL : RTLD_LOCAL));
    if (!library) LOGR("library: %s", ::dlerror());
    return library;
}

HMODULE LoadLibraryExW(const std::filesystem::path& name, HANDLE, DWORD) { return LoadLibraryW(name); }
BOOL FreeLibrary(HMODULE library) { return ::dlclose(library) == 0; }
FARPROC GetProcAddress(HMODULE library, const char* name) { return library ? reinterpret_cast<FARPROC>(::dlsym(library, name)) : nullptr; }
HMODULE GetModuleHandleW(const wchar_t* name) { return name ? nullptr : ::dlopen(nullptr, RTLD_LAZY); }

DWORD GetModuleFileNameW(HMODULE, wchar_t* to, DWORD room) {
    std::error_code ec;
    std::wstring path = std::filesystem::read_symlink("/proc/self/exe", ec).wstring();
    size_t n = std::min<size_t>(path.size(), room - 1);
    std::wmemcpy(to, path.data(), n);
    to[n] = 0;
    return DWORD(n);
}

int __argc = 0;
wchar_t** __wargv = nullptr;

void SetArguments(int count, char** args) {
    __argc = count;
    __wargv = new wchar_t*[size_t(count) + 1]();
    for (int i = 0; i < count; i++) {
        auto* text = new std::wstring(std::filesystem::path(args[i]).wstring());
        __wargv[i] = text->data();
        if (i) g_line += L' ';
        bool quote = text->empty() || text->find(L' ') != std::wstring::npos;
        g_line += quote ? L"\"" + *text + L"\"" : *text;
    }
}

const wchar_t* GetCommandLineW() { return g_line.c_str(); }

wchar_t** CommandLineToArgvW(const wchar_t*, int* count) {  // of our own line alone
    *count = __argc;
    size_t size = (size_t(__argc) + 1) * sizeof(wchar_t*);
    return static_cast<wchar_t**>(std::memcpy(std::malloc(size), __wargv, size));
}

void* ShellExecuteW(HWND, const wchar_t*, const std::filesystem::path& what, const wchar_t*, const wchar_t*, int) {
    std::string target = what.string();
    char open[] = "xdg-open";
    char* args[] = {open, target.data(), nullptr};
    pid_t child;
    if (::posix_spawnp(&child, open, nullptr, nullptr, args, environ) != 0) return nullptr;
    std::thread([child] { ::waitpid(child, nullptr, 0); }).detach();
    return reinterpret_cast<void*>(33);  // past 32, as what works
}

// ---- the machine

void GetNativeSystemInfo(SYSTEM_INFO* info) { *info = {DWORD(kPage), std::max(1u, std::thread::hardware_concurrency())}; }
void GetSystemInfo(SYSTEM_INFO* info) { GetNativeSystemInfo(info); }
DWORD GetActiveProcessorCount(WORD) { return std::max(1u, std::thread::hardware_concurrency()); }

BOOL GlobalMemoryStatusEx(MEMORYSTATUSEX* out) {
    std::ifstream f("/proc/meminfo");
    std::string name, unit;
    uint64_t kb;
    while (f >> name >> kb >> unit) {
        if (name == "MemTotal:") out->ullTotalPhys = kb << 10;
        if (name == "MemAvailable:") out->ullAvailPhys = kb << 10;
    }
    out->dwMemoryLoad = out->ullTotalPhys ? DWORD(100 - out->ullAvailPhys * 100 / out->ullTotalPhys) : 0;
    return out->ullTotalPhys != 0;
}

BOOL GetSystemTimes(FILETIME* idle, FILETIME* kernel, FILETIME* user) {
    std::ifstream f("/proc/stat");
    std::string cpu;
    uint64_t t[8] = {};  // user nice system idle iowait irq softirq steal
    f >> cpu;
    for (uint64_t& v : t) f >> v;
    auto put = [](FILETIME* out, uint64_t v) { *out = {DWORD(v), DWORD(v >> 32)}; };
    put(idle, t[3] + t[4]);
    put(kernel, t[2] + t[3] + t[4] + t[5] + t[6] + t[7]);  // with the idle time in it, as Windows has it
    put(user, t[0] + t[1]);
    return bool(f);
}

// ---- the blob of a compiled shader

namespace {

struct Blob final : ID3DBlob {
    std::atomic<ULONG> count{1};
    std::string bytes;
    HRESULT QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
    ULONG AddRef() override { return ++count; }
    ULONG Release() override {
        ULONG left = --count;
        if (!left) delete this;
        return left;
    }
    void* GetBufferPointer() override { return bytes.data(); }
    SIZE_T GetBufferSize() override { return bytes.size(); }
};

}  // namespace

HRESULT D3DCreateBlob(SIZE_T size, ID3DBlob** blob) {
    auto* made = new Blob;
    made->bytes.resize(size);
    *blob = made;
    return S_OK;
}
