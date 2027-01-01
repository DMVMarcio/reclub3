#include "launcher/linux/canvas_card.h"

#include <cstring>
#include <iterator>
#include <string>

#include "core/log.h"
#include "gpu/spirv.h"

namespace launcher::canvas {

using namespace vulkan;

namespace {

struct Drawn final : Pass {
    VkShaderModule modules[2]{};
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    Buffer constants[kFrames];
    VkDescriptorSet sets[kFrames]{};
    VkDevice device = VK_NULL_HANDLE;
    size_t size = 0;

    ~Drawn() override {
        if (!device || device != g.device) return;
        vkDeviceWaitIdle(device);
        vkDestroyPipeline(device, pipeline, nullptr);
        vkDestroyPipelineLayout(device, pipeline_layout, nullptr);
        vkDestroyDescriptorSetLayout(device, layout, nullptr);
        for (VkShaderModule m : modules) vkDestroyShaderModule(device, m, nullptr);
        for (Buffer& b : constants) Drop(b);
    }
};

std::shared_ptr<void> CompileOne(const std::string& hlsl, const char* entry, const char* profile) {
    std::string errors;
    Microsoft::WRL::ComPtr<ID3DBlob> code = gpu::CompileSpirv(hlsl, entry, profile, errors);
    if (!code) {
        LOGR("launcher: %s", errors.c_str());
        return nullptr;
    }
    return std::shared_ptr<void>(code.Detach(), [](void* p) { static_cast<ID3DBlob*>(p)->Release(); });
}

bool MakePipeline(Drawn& out) {
    VkPipelineShaderStageCreateInfo stages[2]{};
    for (int i = 0; i < 2; i++) {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = out.modules[i];
        stages[i].pName = "main";
    }
    VkPipelineVertexInputStateCreateInfo vertices{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo shape{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    shape.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo views{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    views.viewportCount = views.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState opaque{};
    opaque.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1;
    blend.pAttachments = &opaque;
    const VkDynamicState moving[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = moving;
    VkPipelineRenderingCreateInfo target{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    target.colorAttachmentCount = 1;
    target.pColorAttachmentFormats = &kFormat;
    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    ci.pNext = &target;
    ci.stageCount = 2;
    ci.pStages = stages;
    ci.pVertexInputState = &vertices;
    ci.pInputAssemblyState = &shape;
    ci.pViewportState = &views;
    ci.pRasterizationState = &raster;
    ci.pMultisampleState = &samples;
    ci.pColorBlendState = &blend;
    ci.pDynamicState = &dynamic;
    ci.layout = out.pipeline_layout;
    return vkCreateGraphicsPipelines(g.device, VK_NULL_HANDLE, 1, &ci, nullptr, &out.pipeline) == VK_SUCCESS;
}

}  // namespace

Shaders Compile(const std::string& hlsl, const char* vertex, const char* pixel) {
    return {CompileOne(hlsl, vertex, "vs_6_0"), CompileOne(hlsl, pixel, "ps_6_0")};
}

std::unique_ptr<Pass> Make(const Shaders& shaders, size_t constants) {
    auto out = std::make_unique<Drawn>();
    out->device = g.device;
    out->size = constants;
    const std::shared_ptr<void>* const codes[] = {&shaders.vertex, &shaders.pixel};
    for (int i = 0; i < 2; i++) {
        auto* code = static_cast<ID3DBlob*>(codes[i]->get());
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize = code->GetBufferSize();
        ci.pCode = static_cast<const uint32_t*>(code->GetBufferPointer());
        if (vkCreateShaderModule(g.device, &ci, nullptr, &out->modules[i]) != VK_SUCCESS) return nullptr;
    }
    VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_ALL_GRAPHICS,
                                         nullptr};
    VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    layout.bindingCount = 1;
    layout.pBindings = &binding;
    vkCreateDescriptorSetLayout(g.device, &layout, nullptr, &out->layout);
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &out->layout;
    vkCreatePipelineLayout(g.device, &pl, nullptr, &out->pipeline_layout);
    for (uint32_t i = 0; i < kFrames; i++) {
        out->constants[i] = MakeBuffer(constants, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = g.sets;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &out->layout;
        if (!out->constants[i].at || vkAllocateDescriptorSets(g.device, &ai, &out->sets[i]) != VK_SUCCESS)
            return nullptr;
        VkDescriptorBufferInfo bi{out->constants[i].buffer, 0, VK_WHOLE_SIZE};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = out->sets[i];
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.pBufferInfo = &bi;
        vkUpdateDescriptorSets(g.device, 1, &write, 0, nullptr);
    }
    return MakePipeline(*out) ? std::move(out) : nullptr;
}

void Draw(Pass& pass, const void* constants, float width, float height) {
    const Drawn& drawn = static_cast<Drawn&>(pass);
    const uint32_t frame = g.frame % kFrames;
    std::memcpy(drawn.constants[frame].at, constants, drawn.size);
    const VkCommandBuffer list = Now().list;
    const VkViewport view{0, 0, width, height, 0, 1};
    const VkRect2D all{{0, 0}, g.size};
    vkCmdSetViewport(list, 0, 1, &view);
    vkCmdSetScissor(list, 0, 1, &all);
    vkCmdBindPipeline(list, VK_PIPELINE_BIND_POINT_GRAPHICS, drawn.pipeline);
    vkCmdBindDescriptorSets(list, VK_PIPELINE_BIND_POINT_GRAPHICS, drawn.pipeline_layout, 0, 1, &drawn.sets[frame], 0,
                            nullptr);
    vkCmdDraw(list, 3, 1, 0, 0);
}

}  // namespace launcher::canvas
