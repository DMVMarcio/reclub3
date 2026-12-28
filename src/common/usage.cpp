#include "common/usage.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dxgi1_6.h>
#include <pdh.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <thread>
#include <vector>

#include "common/utf8.h"

#pragma comment(lib, "pdh")

using Microsoft::WRL::ComPtr;

namespace usage {

namespace {

using Clock = std::chrono::steady_clock;

struct State {
    std::mutex lock;
    Reading last;
    Clock::time_point asked;
    bool running = false;
};
State g;

// the part of the card every program together uses to draw, as the Task Manager has it
class GraphicsLoad {
public:
    GraphicsLoad() {
        if (PdhOpenQueryW(nullptr, 0, &query_) != ERROR_SUCCESS) query_ = nullptr;
        if (query_) PdhAddEnglishCounterW(query_, L"\\GPU Engine(*engtype_3D)\\Utilization Percentage", 0, &counter_);
        if (query_) PdhCollectQueryData(query_);
    }
    ~GraphicsLoad() {
        if (query_) PdhCloseQuery(query_);
    }
    GraphicsLoad(const GraphicsLoad&) = delete;
    GraphicsLoad& operator=(const GraphicsLoad&) = delete;

    float Read() {
        if (!counter_ || PdhCollectQueryData(query_) != ERROR_SUCCESS) return -1;
        DWORD bytes = 0, count = 0;
        PdhGetFormattedCounterArrayW(counter_, PDH_FMT_DOUBLE, &bytes, &count, nullptr);
        if (!bytes) return -1;
        std::vector<uint8_t> room(bytes);
        auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(room.data());
        if (PdhGetFormattedCounterArrayW(counter_, PDH_FMT_DOUBLE, &bytes, &count, items) != ERROR_SUCCESS) return -1;
        double all = 0;
        for (DWORD i = 0; i < count; i++)
            if (items[i].FmtValue.CStatus == ERROR_SUCCESS) all += items[i].FmtValue.doubleValue;
        return float(std::min(all, 100.0));
    }

private:
    PDH_HQUERY query_ = nullptr;
    PDH_HCOUNTER counter_ = nullptr;
};

class ProcessorLoad {
public:
    ProcessorLoad() { Read(); }
    float Read() {
        FILETIME idle, kernel, user;  // the kernel's has the idle time in it
        if (!GetSystemTimes(&idle, &kernel, &user)) return -1;
        auto number = [](FILETIME t) { return uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime; };
        uint64_t rest = number(idle), all = number(kernel) + number(user);
        float part = all > all_ ? 100 * (1 - float(rest - idle_) / float(all - all_)) : -1;
        idle_ = rest;
        all_ = all;
        return part;
    }

private:
    uint64_t idle_ = 0, all_ = 0;
};

void Watch() {
    constexpr auto kEvery = std::chrono::seconds(1), kForgotten = std::chrono::seconds(5);
    constexpr float kGiga = float(1 << 30);
    GraphicsLoad graphics;
    ProcessorLoad processor;
    // the card the renderer takes, the dedicated one on a laptop with two
    ComPtr<IDXGIFactory6> factory;
    ComPtr<IDXGIFactory1> factory1;
    ComPtr<IDXGIAdapter3> card;
    Reading now;
    bool got_card = false;
    if (SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&card)))) {
        got_card = true;
    } else if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory1)))) {
        ComPtr<IDXGIAdapter1> a1;
        if (SUCCEEDED(factory1->EnumAdapters1(0, &a1)) && SUCCEEDED(a1.As(&card))) got_card = true;
    }
    if (got_card) {
        DXGI_ADAPTER_DESC desc{};
        card->GetDesc(&desc);
        const std::wstring name = desc.Description;
        now.card = utf8::From(std::u16string(name.begin(), name.end()));
        now.memory_all = float(desc.DedicatedVideoMemory) / kGiga;
    }
    for (;;) {
        DXGI_QUERY_VIDEO_MEMORY_INFO memory{};
        if (card && SUCCEEDED(card->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &memory)))
            now.memory = float(memory.CurrentUsage) / kGiga;
        {
            std::lock_guard lock(g.lock);
            g.last = now;
            if (Clock::now() - g.asked > kForgotten) {
                g.running = false;
                return;
            }
        }
        std::this_thread::sleep_for(kEvery);
        now.graphics = graphics.Read();
        now.processor = processor.Read();
    }
}

}  // namespace

Reading Get() {
    std::lock_guard lock(g.lock);
    g.asked = Clock::now();
    if (!g.running) {
        g.running = true;
        std::thread(Watch).detach();
    }
    return g.last;
}

}  // namespace usage
