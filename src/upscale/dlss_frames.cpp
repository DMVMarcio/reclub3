#include "upscale/dlss_frames.h"

#ifdef MC3_DLSS_FRAMES

#include "common/library.h"
// NVIDIA's headers want Direct3D's
#include <d3d12.h>
#include <dxgi1_6.h>
#include <sl.h>
#include <sl_dlss_g.h>
#include <sl_reflex.h>
#include <sl_security.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>

#include "core/log.h"

namespace {

using Microsoft::WRL::ComPtr;

constexpr sl::Feature kFeatures[] = {sl::kFeatureDLSS_G, sl::kFeatureReflex, sl::kFeaturePCL};
constexpr char kProject[] = "3b1f5a52-6f0e-4c0e-9d0c-4d43334d4944", kVersion[] = "1.0";  // as in dlss.cpp
const sl::ViewportHandle kView{0};

HMODULE g_library = nullptr;
struct Functions {
    PFun_slInit* Init;
    PFun_slShutdown* Shutdown;
    PFun_slIsFeatureSupported* IsFeatureSupported;
    PFun_slSetFeatureLoaded* SetFeatureLoaded;
    PFun_slSetTagForFrame* SetTagForFrame;
    PFun_slSetConstants* SetConstants;
    PFun_slUpgradeInterface* UpgradeInterface;
    PFun_slGetFeatureFunction* GetFeatureFunction;
    PFun_slGetNewFrameToken* GetNewFrameToken;
    PFun_slSetD3DDevice* SetD3DDevice;
    // of the features, once there is a device
    PFun_slDLSSGGetState* GetState;
    PFun_slDLSSGSetOptions* SetOptions;
    PFun_slReflexSetOptions* ReflexSetOptions;
    PFun_slReflexSleep* ReflexSleep;
    PFun_slReflexGetState* ReflexGetState;
    PFun_slPCLSetMarker* SetMarker;
} f;

ComPtr<ID3D12Device> g_device;           // it was started for; outlives the renderer, which lets go of its own first
ID3D12Device* g_offered = nullptr;       // the renderer's, started on or not
bool g_running = false, g_used = false;  // since it started, showed frames of some renderer
bool g_able = false;                     // on that device
std::atomic<bool> g_shows{false};        // the swap chain is its own
uint32_t g_most = 0;
uint32_t g_asked = 0, g_set = 0;  // pictures, wanted and told to the library
std::atomic<uint32_t> g_count{0};
uint32_t g_drawing = 0;  // the frame of the game the renderer is at
uint32_t g_told = 0;     // the last one whose scene it was given

bool Good(sl::Result done, const char* what) {
    static std::string last;
    if (done == sl::Result::eOk) return true;
    if (last != what) LOGE("DLSS frame generation: %s failed (%d)", what, int(done));
    last = what;
    return false;
}

sl::FrameToken* Token(uint32_t number) {
    sl::FrameToken* token = nullptr;
    f.GetNewFrameToken(token, &number);
    return token;
}

void Mark(sl::PCLMarker marker, uint32_t number) {
    if (sl::FrameToken* token = Token(number)) f.SetMarker(marker, *token);
}

template <class T>
bool Find(T*& to, const char* name) {
    to = reinterpret_cast<T*>(GetProcAddress(g_library, name));
    return to != nullptr;
}

template <class T>
bool FindOf(sl::Feature feature, T*& to, const char* name) {
    void* found = nullptr;
    if (f.GetFeatureFunction(feature, name, found) != sl::Result::eOk) found = nullptr;
    to = reinterpret_cast<T*>(found);
    return to != nullptr;
}

bool Load() {
    static bool tried = false;
    if (std::exchange(tried, true)) return g_library != nullptr;
    const std::filesystem::path file = library::Folder() / dlss_frames::kLibraries[0];
    // NVIDIA asks for this of whoever loads it; it looks at the others itself
    if (!sl::security::verifyEmbeddedSignature(file.c_str())) {
        LOGE("DLSS frame generation: %s is not NVIDIA's", file.filename().string().c_str());
        return false;
    }
    g_library = library::Load(dlss_frames::kLibraries[0]);
    const bool whole = g_library && Find(f.Init, "slInit") && Find(f.Shutdown, "slShutdown") &&
                       Find(f.IsFeatureSupported, "slIsFeatureSupported") &&
                       Find(f.SetFeatureLoaded, "slSetFeatureLoaded") && Find(f.SetTagForFrame, "slSetTagForFrame") &&
                       Find(f.SetConstants, "slSetConstants") && Find(f.UpgradeInterface, "slUpgradeInterface") &&
                       Find(f.GetFeatureFunction, "slGetFeatureFunction") &&
                       Find(f.GetNewFrameToken, "slGetNewFrameToken") && Find(f.SetD3DDevice, "slSetD3DDevice");
    if (!whole) g_library = nullptr;
    return whole;
}

void Log(sl::LogType type, const char* text) {
    if (type == sl::LogType::eError) LOGR("Streamline: %.*s", int(std::strcspn(text, "\n")), text);
}

void Stop() {
    if (std::exchange(g_running, false)) f.Shutdown();
    g_device = nullptr;
    g_able = g_shows = g_used = false;
    g_most = g_set = 0;
}

bool Start(ID3D12Device* device) {
    if (g_device.Get() == device) return g_able;
    Stop();
    g_device = device;  // asked once of each
    if (!dlss_frames::Installed() || !Load()) return false;
    const std::wstring folder = library::Folder().wstring();
    const wchar_t* folders[] = {folder.c_str()};
    sl::Preferences p{};
    p.logLevel = sl::LogLevel::eDefault;
    p.logMessageCallback = Log;
    p.pathsToPlugins = folders;
    p.numPathsToPlugins = 1;
    // no code of others' changed in memory, and no libraries but these: neither newer ones by itself
    p.flags = sl::PreferenceFlags::eDisableCLStateTracking | sl::PreferenceFlags::eUseManualHooking |
              sl::PreferenceFlags::eUseDXGIFactoryProxy | sl::PreferenceFlags::eUseFrameBasedResourceTagging;
    p.featuresToLoad = kFeatures;
    p.numFeaturesToLoad = uint32_t(std::size(kFeatures));
    p.engineVersion = kVersion;
    p.projectId = kProject;
    if (!Good(f.Init(p, sl::kSDKVersion), "starting")) return false;
    g_running = true;
    LUID card = device->GetAdapterLuid();
    sl::AdapterInfo adapter{};
    adapter.deviceLUID = reinterpret_cast<uint8_t*>(&card);
    adapter.deviceLUIDSizeInBytes = sizeof(card);
    const sl::Result supported = f.IsFeatureSupported(sl::kFeatureDLSS_G, adapter);
    if (supported != sl::Result::eOk) {
        LOGR("DLSS frame generation: not on this computer (%s)",
             supported == sl::Result::eErrorOSDisabledHWS     ? "hardware-accelerated GPU scheduling is off in Windows"
             : supported == sl::Result::eErrorDriverOutOfDate ? "an older driver"
             : supported == sl::Result::eErrorOSOutOfDate     ? "an older Windows"
                                                              : "another graphics card");
        return false;
    }
    g_able = Good(f.SetD3DDevice(device), "taking the graphics card") &&
             FindOf(sl::kFeatureDLSS_G, f.GetState, "slDLSSGGetState") &&
             FindOf(sl::kFeatureDLSS_G, f.SetOptions, "slDLSSGSetOptions") &&
             FindOf(sl::kFeatureReflex, f.ReflexSetOptions, "slReflexSetOptions") &&
             FindOf(sl::kFeatureReflex, f.ReflexSleep, "slReflexSleep") &&
             FindOf(sl::kFeatureReflex, f.ReflexGetState, "slReflexGetState") &&
             FindOf(sl::kFeaturePCL, f.SetMarker, "slPCLSetMarker");
    return g_able;
}

void Tell(uint32_t pictures) {
    if (g_set == pictures) return;
    sl::DLSSGOptions options{};
    options.mode = pictures ? sl::DLSSGMode::eOn : sl::DLSSGMode::eOff;
    options.numFramesToGenerate = std::max(pictures, 1u);
    options.flags = sl::DLSSGFlags::eRetainResourcesWhenOff;
    if (Good(f.SetOptions(kView, options), "asking for pictures")) g_set = pictures;
}

// how long the graphics card works on a frame, by its driver's own measure
void Busy() {
    sl::ReflexState state{};
    if (f.ReflexGetState(state) != sl::Result::eOk) return;
    float sum = 0, frames = 0;
    for (const sl::ReflexReport& r : state.frameReport)
        if (r.frameID && r.gpuActiveRenderTimeUs) sum += float(r.gpuActiveRenderTimeUs), frames++;
    if (frames > 0) gpu::g_frame_pairs_busy = sum / frames / 1000;
}

class Shower : public gpu::FramePresenter {
public:
    bool Begin(void** factory) override {
        if (!g_offered || !Start(g_offered)) return false;
        f.SetFeatureLoaded(sl::kFeatureDLSS_G, true);
        if (!Good(f.UpgradeInterface(factory), "taking the window")) return false;
        sl::ReflexOptions reflex{};
        reflex.mode = sl::ReflexMode::eLowLatency;
        Good(f.ReflexSetOptions(reflex), "Reflex");
        g_set = 0;
        return g_shows = g_used = true;
    }
    void End() override {
        g_shows = false;
        if (!g_able) return;
        f.SetFeatureLoaded(sl::kFeatureDLSS_G, false);
        sl::ReflexOptions reflex{};
        f.ReflexSetOptions(reflex);
    }
    void Pause() override { Tell(0); }
    void Presenting(bool begins) override {
        if (begins) {
            // a frame without a scene, such as a menu's or a movie's, has nothing to make a picture from
            Tell(g_told == g_drawing ? g_asked : 0);
            Mark(sl::PCLMarker::eRenderSubmitEnd, g_drawing);
            Mark(sl::PCLMarker::ePresentStart, g_drawing);
            return;
        }
        Mark(sl::PCLMarker::ePresentEnd, g_drawing);
        sl::DLSSGState state{};
        if (f.GetState(kView, state, nullptr) != sl::Result::eOk) return;
        if (state.numFramesToGenerateMax) g_most = state.numFramesToGenerateMax;
        gpu::g_frames_shown += std::max(state.numFramesActuallyPresented, 1u);
        static sl::DLSSGStatus told = sl::DLSSGStatus::eOk;
        if (state.status != std::exchange(told, state.status))
            LOGR("DLSS frame generation: state %u", unsigned(state.status));
        if (g_drawing % 32 == 0) Busy();
        g_drawing = ++g_count;  // until the game's next frame says its own
    }
};
Shower g_shower;

sl::float4x4 Rows(const float (&m)[4][4]) {
    sl::float4x4 out;
    for (uint32_t i = 0; i < 4; i++) out.setRow(i, {m[i][0], m[i][1], m[i][2], m[i][3]});
    return out;
}
sl::float3 Three(const float (&v)[3]) { return {v[0], v[1], v[2]}; }

constexpr uint32_t kRead = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

void Give(const temporal::Frame& s, ID3D12Resource* resource, sl::BufferType type, const sl::Extent& part) {
    sl::Resource r{sl::ResourceType::eTex2d, resource, kRead};
    sl::ResourceTag tag{&r, type, sl::ResourceLifecycle::eValidUntilPresent, &part};
    if (sl::FrameToken* token = Token(g_drawing)) Good(f.SetTagForFrame(*token, kView, &tag, 1, s.list), "a picture");
}

}  // namespace

namespace dlss_frames {

bool Installed() {
    static std::atomic<bool> there{false};  // once they are, they stay
    if (!there)
        there = std::ranges::all_of(kLibraries, [](const wchar_t* name) {
            std::error_code ec;
            return std::filesystem::exists(library::Folder() / name, ec);
        });
    return there;
}

uint32_t Most() { return g_most; }

// It takes a third of a second and a thread or two of its own, which whoever leaves the option off is spared: until it is
// first wanted, that it is installed is all that is known
bool Available(ID3D12Device* device) {
    g_offered = device;
    // a renderer just started has other queues, though Direct3D gives it the same device: what the libraries keep of the
    // last one's would be taken for its own
    if (g_used && !g_shows) Stop();
    return device && Installed() && (g_device.Get() != device || g_able);
}
gpu::FramePresenter* Presenter() { return g_offered && Start(g_offered) ? &g_shower : nullptr; }

void Scene(const temporal::Frame& s, const Camera& c) {
    if (!g_shows) return;
    sl::FrameToken* token = Token(g_drawing);
    if (!token || g_told == g_drawing) return;
    sl::Constants k{};
    k.cameraViewToClip = Rows(c.to_clip);
    k.clipToCameraView = Rows(c.from_clip);
    k.clipToPrevClip = Rows(c.to_last_clip);
    k.prevClipToClip = Rows(c.from_last_clip);
    k.jitterOffset = {s.jitter[0], s.jitter[1]};
    k.mvecScale = {1 / float(s.from.w), 1 / float(s.from.h)};
    k.cameraPinholeOffset = {0, 0};
    k.cameraPos = {0, 0, 0};
    k.cameraUp = Three(c.up);
    k.cameraRight = Three(c.right);
    k.cameraFwd = Three(c.forward);
    k.cameraNear = s.nearest;
    k.cameraFar = s.farthest;
    k.cameraFOV = s.fov;
    k.cameraAspectRatio = c.aspect;
    k.depthInverted = sl::Boolean::eTrue;
    k.cameraMotionIncluded = sl::Boolean::eTrue;
    k.motionVectors3D = sl::Boolean::eFalse;
    k.reset = s.reset ? sl::Boolean::eTrue : sl::Boolean::eFalse;
    if (!Good(f.SetConstants(k, *token, kView), "the camera")) return;
    const sl::Extent from{0, 0, s.from.w, s.from.h};
    Give(s, s.depth, sl::kBufferTypeDepth, from);
    Give(s, s.motion, sl::kBufferTypeMotionVectors, from);
    g_told = g_drawing;
}

void Shown(const temporal::Frame& s, ID3D12Resource* display, Place place) {
    if (!g_shows || g_told != g_drawing) return;
    const sl::Extent whole{0, 0, s.to.w, s.to.h}, window{place.y, place.x, s.to.w, s.to.h};
    Give(s, s.colour, sl::kBufferTypeHUDLessColor, whole);
    Give(s, display, sl::kBufferTypeUIAlpha, whole);
    sl::ResourceTag tag{nullptr, sl::kBufferTypeBackbuffer, sl::ResourceLifecycle{}, &window};
    if (sl::FrameToken* token = Token(g_drawing)) Good(f.SetTagForFrame(*token, kView, &tag, 1, s.list), "the window");
}

void Ask(uint32_t pictures) { g_asked = pictures; }

uint32_t GameFrame() {
    static uint32_t last = 0;
    if (!g_shows) return 0;
    if (last) Mark(sl::PCLMarker::eSimulationEnd, last);
    const uint32_t number = ++g_count;
    sl::FrameToken* token = Token(number);
    if (!token) return 0;
    f.ReflexSleep(*token);
    f.SetMarker(sl::PCLMarker::eSimulationStart, *token);
    return last = number;
}

void Drawing(uint32_t number) {
    if (!number || !g_shows) return;
    g_drawing = number;
    Mark(sl::PCLMarker::eRenderSubmitStart, number);
}

}  // namespace dlss_frames

#else

namespace dlss_frames {
bool Installed() { return false; }
bool Available(ID3D12Device*) { return false; }
uint32_t Most() { return 0; }
gpu::FramePresenter* Presenter() { return nullptr; }
void Scene(const temporal::Frame&, const Camera&) {}
void Shown(const temporal::Frame&, ID3D12Resource*, Place) {}
void Ask(uint32_t) {}
uint32_t GameFrame() { return 0; }
void Drawing(uint32_t) {}
}  // namespace dlss_frames

#endif
