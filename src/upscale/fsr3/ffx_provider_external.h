#pragma once

// AMD's interface can pass its work on to an effect inside the graphics driver, through a class of this name that is not
// in the SDK's source. Here it always answers that there is none, so that what runs is what was built.
class ffxProviderExternal : public ffxProvider {
    static constexpr ffxReturnCode_t kNone = FFX_API_RETURN_NO_PROVIDER;

public:
    ffxProviderExternal(void* /*device*/, ffxStructType_t) : ffxProvider(0, 0, "") {}
    bool Valid() const { return false; }

    ffxReturnCode_t CreateContext(ffxContext*, ffxCreateContextDescHeader*, Allocator&) override { return kNone; }
    ffxReturnCode_t DestroyContext(ffxContext*, Allocator&) override { return kNone; }
    ffxReturnCode_t Configure(ffxContext*, const ffxConfigureDescHeader*) const override { return kNone; }
    ffxReturnCode_t Query(ffxContext*, ffxQueryDescHeader*) const override { return kNone; }
    ffxReturnCode_t Dispatch(ffxContext*, const ffxDispatchDescHeader*) const override { return kNone; }
};
