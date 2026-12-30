#pragma once
#include "common/frame_parts.h"
#include "gpu/render_hooks.h"

struct X86Context;

// Marks what the game and our passes draw as parts of the frame, for the profiler (src/menu/overlay.cpp)
namespace frame_time {

// What the game's thread does from here on, and what it draws, on the renderer's thread and the GPU, too
void Turn(X86Context& ctx, frame_parts::Part part);

class During {
public:
    During(X86Context& ctx, frame_parts::Part part);
    ~During();
    During(const During&) = delete;
    During& operator=(const During&) = delete;

private:
    X86Context& ctx_;
    frame_parts::Part before_;
};

// a pass of ours, on the renderer's thread; kRest changes nothing
class Pass {
public:
    Pass(gpu::RenderContext& context, frame_parts::Part part);
    ~Pass();
    Pass(const Pass&) = delete;
    Pass& operator=(const Pass&) = delete;

private:
    gpu::RenderContext& context_;
    uint8_t before_, card_before_;
    bool on_;
};

void Turned(gpu::RenderContext& context, const float* values, uint32_t count);  // Turn's command
// a draw of the game's, before it goes to the GPU: trees are told from the rest of the city
void BeforeDraw(gpu::RenderContext& context, bool tree);

}  // namespace frame_time
