// Ray tracing with Vulkan (VK_KHR_acceleration_structure and VK_KHR_ray_query). The shaders are those of Direct3D 12,
// which DXC turns into SPIR-V: each register goes to a binding of its own in kBindings.
#include "gpu/vulkan_api.h"

#include <algorithm>
#include <iterator>
#include <unordered_map>
#include <vector>

#include "core/log.h"
#include "raytracing/card.h"
#include "raytracing/shader_compiler.h"

using namespace gpu;  // the functions of Vulkan

namespace rays {

namespace {

#define VK_RAY_FUNCTIONS(X)                       \
    X(vkCreateAccelerationStructureKHR)           \
    X(vkDestroyAccelerationStructureKHR)          \
    X(vkGetAccelerationStructureBuildSizesKHR)    \
    X(vkGetAccelerationStructureDeviceAddressKHR) \
    X(vkCmdBuildAccelerationStructuresKHR)        \
    X(vkGetBufferDeviceAddress)                   \
    X(vkCmdCopyBuffer)                            \
    X(vkCmdBindDescriptorSets)                    \
    X(vkAllocateDescriptorSets)                   \
    X(vkUpdateDescriptorSets)

struct Functions {
#define VK_MEMBER(name) PFN_##name name = nullptr;
    VK_RAY_FUNCTIONS(VK_MEMBER)
#undef VK_MEMBER
    bool Load(VkDevice device) {
        bool all = true;
#define VK_LOAD(name)                                                        \
    name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name)); \
    all = all && name;
        VK_RAY_FUNCTIONS(VK_LOAD)
#undef VK_LOAD
        return all;
    }
};

static_assert(sizeof(Placed) == sizeof(VkAccelerationStructureInstanceKHR));

// set 0, given with each draw; set 1 holds the textures of the world alone
enum Binding : uint32_t {
    kConstants,
    kPictures,
    kOut = kPictures + 4,
    kSamplers,
    kWorld = kSamplers + 3,
    kRecords,
    kGeometry,
    kExtra
};

// register, space, binding and set
constexpr const wchar_t* kBindings[] = {L"b1", L"0", L"0",  L"0", L"t0", L"0", L"1",  L"0", L"t1", L"0", L"2",  L"0",
                                        L"t2", L"0", L"3",  L"0", L"t3", L"0", L"4",  L"0", L"u0", L"0", L"5",  L"0",
                                        L"s0", L"0", L"6",  L"0", L"s1", L"0", L"7",  L"0", L"s2", L"0", L"8",  L"0",
                                        L"t0", L"1", L"9",  L"0", L"t1", L"1", L"10", L"0", L"t2", L"1", L"11", L"0",
                                        L"t3", L"1", L"12", L"0", L"t0", L"2", L"0",  L"1"};
static_assert(kExtra == 12);

constexpr VkBufferUsageFlags kAddressed = VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
constexpr VkBufferUsageFlags kBuildInput = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
constexpr VkBufferUsageFlags kStructure = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR;
constexpr VkPipelineStageFlags2 kBuild = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
constexpr VkPipelineStageFlags2 kShade = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
constexpr VkAccessFlags2 kBuildWrite = VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
constexpr VkAccessFlags2 kBuildRead = VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;

struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceAddress address = 0;
    uint8_t* bytes = nullptr;
};

VkDeviceAddress Align(VkDeviceAddress n, VkDeviceAddress to) { return (n + to - 1) & ~(to - 1); }

class VulkanCard final : public Card {
public:
    VulkanCard(VkPhysicalDevice physical, VkDevice device, const Functions& call)
        : physical_(physical), device_(device), call_(call) {}

    ~VulkanCard() override {
        for (const Dropped& d : dropped_) call_.vkDestroyAccelerationStructureKHR(device_, d.shape, nullptr);
        for (const auto& [address, shape] : made_) call_.vkDestroyAccelerationStructureKHR(device_, shape, nullptr);
        if (world_) call_.vkDestroyAccelerationStructureKHR(device_, world_, nullptr);
        for (Buffer* b : {&geometry_, &shapes_, &world_bytes_, &scratch_}) Destroy(*b);
        for (Buffer& b : frames_) Destroy(b);
        for (VkSampler s : samplers_) vkDestroySampler(device_, s, nullptr);
        vkDestroyPipelineLayout(device_, layout_, nullptr);
        vkDestroyDescriptorPool(device_, pool_, nullptr);
        for (VkDescriptorSetLayout s : sets_) vkDestroyDescriptorSetLayout(device_, s, nullptr);
    }

    void Finish() override { vkDeviceWaitIdle(device_); }

    bool Start(const Budget& budget) override {
        const Size world = Sizes(WorldGeometry(0), VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, budget.instances);
        VkPhysicalDeviceAccelerationStructurePropertiesKHR limits{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
        VkPhysicalDeviceProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &limits};
        vkGetPhysicalDeviceProperties2(physical_, &properties);
        const VkDeviceSize scratch_align = std::max(1u, limits.minAccelerationStructureScratchOffsetAlignment);
        if (scratch_align > kUploadAlign) return false;  // the most Vulkan lets it be

        constexpr VkMemoryPropertyFlags kOnCard = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        constexpr VkBufferUsageFlags kStorage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        bool ok =
            Make(budget.geometry, kStorage | kBuildInput | VK_BUFFER_USAGE_TRANSFER_DST_BIT, kOnCard, geometry_) &&
            Make(budget.shapes, kStructure, kOnCard, shapes_) && Make(world.shape, kStructure, kOnCard, world_bytes_) &&
            Make(std::max(budget.scratch, world.scratch) + scratch_align, kStorage, kOnCard, scratch_);
        for (Buffer& f : frames_) {
            ok = ok &&
                 Make(kUploadBytes,
                      kStorage | kBuildInput | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, f);
        }
        if (!ok) return false;
        scratch_at_ = Align(scratch_.address, scratch_align);
        world_ = MakeStructure(world_bytes_.buffer, 0, world.shape, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR);
        return world_ && MakeLayouts();
    }

    bool Open(gpu::RenderContext& context) override {
        context_ = &context;
        list_ = static_cast<VkCommandBuffer>(context.NativeVulkan().list);
        return list_ != nullptr;
    }

    void NewFrame(uint64_t frame) override {
        frame_ = frame;
        std::erase_if(dropped_, [&](const Dropped& d) {
            if (d.frame + kInFlight >= frame) return false;
            call_.vkDestroyAccelerationStructureKHR(device_, d.shape, nullptr);
            return true;
        });
    }
    uint8_t* Upload() override { return Now().bytes; }

    Size SizeOf(uint32_t vertices, uint32_t indices) override {
        return Sizes(Describe({0, vertices, indices}), VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, indices / 3);
    }

    uint64_t MakeShape(uint64_t at, uint64_t bytes) override {
        VkAccelerationStructureKHR shape =
            MakeStructure(shapes_.buffer, at, bytes, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR);
        if (!shape) return 0;
        VkAccelerationStructureDeviceAddressInfoKHR ai{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR,
                                                       nullptr, shape};
        const uint64_t address = call_.vkGetAccelerationStructureDeviceAddressKHR(device_, &ai);
        made_[address] = shape;
        return address;
    }
    void DropShape(uint64_t address) override {
        auto it = made_.find(address);
        if (it == made_.end()) return;
        dropped_.push_back({it->second, frame_});
        made_.erase(it);
    }

    void BuildShapes(std::span<const Copy> copies, std::span<const ShapeBuild> shapes) override {
        // no frame reads those parts any more
        std::vector<VkBufferCopy> regions;
        regions.reserve(copies.size());
        for (const Copy& c : copies) regions.push_back({c.from, c.to, c.bytes});
        call_.vkCmdCopyBuffer(list_, Now().buffer, geometry_.buffer, uint32_t(regions.size()), regions.data());
        Barrier(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, kBuild | kShade,
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        Barrier(kBuild, kBuildWrite | kBuildRead, kBuild, kBuildWrite | kBuildRead);  // the scratch buffer
        // its parts do not overlap, so the builds need not wait for each other
        std::vector<VkAccelerationStructureGeometryKHR> what(shapes.size());
        std::vector<VkAccelerationStructureBuildGeometryInfoKHR> builds(shapes.size());
        std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges(shapes.size());
        std::vector<const VkAccelerationStructureBuildRangeInfoKHR*> range_of(shapes.size());
        for (size_t i = 0; i < shapes.size(); i++) {
            const ShapeBuild& s = shapes[i];
            what[i] = Describe(s.mesh);
            builds[i] = BuildInfo(what[i], VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR);
            builds[i].dstAccelerationStructure = made_.at(s.shape);
            builds[i].scratchData.deviceAddress = scratch_at_ + s.scratch;
            ranges[i] = {s.mesh.index_count / 3, 0, 0, 0};
            range_of[i] = &ranges[i];
        }
        call_.vkCmdBuildAccelerationStructuresKHR(list_, uint32_t(builds.size()), builds.data(), range_of.data());
        Barrier(kBuild, kBuildWrite, kBuild | kShade, kBuildWrite | kBuildRead);
    }

    void BuildWorld(uint64_t placed_at, uint32_t count) override {
        // the same buffer each time: what reads the last one is done first
        Barrier(kBuild | kShade, kBuildWrite | kBuildRead, kBuild, kBuildWrite | kBuildRead);
        const VkAccelerationStructureGeometryKHR what = WorldGeometry(Now().address + placed_at);
        VkAccelerationStructureBuildGeometryInfoKHR build =
            BuildInfo(what, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR);
        build.dstAccelerationStructure = world_;
        build.scratchData.deviceAddress = scratch_at_;
        const VkAccelerationStructureBuildRangeInfoKHR range{count, 0, 0, 0};
        const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
        call_.vkCmdBuildAccelerationStructuresKHR(list_, 1, &build, &ranges);
        Barrier(kBuild, kBuildWrite, kBuild | kShade, kBuildWrite | kBuildRead);
    }

    void SetTexture(uint32_t slot, void* texture) override {
        const VkDescriptorImageInfo image{VK_NULL_HANDLE, static_cast<VkImageView>(texture),
                                          VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = textures_;
        w.dstArrayElement = slot;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        w.pImageInfo = &image;
        call_.vkUpdateDescriptorSets(device_, 1, &w, 0, nullptr);
    }

    std::shared_ptr<void> MakePipeline(const std::string& hlsl, const std::string& ps) override {
        std::vector<const wchar_t*> args = {L"-spirv", L"-fspv-target-env=vulkan1.2", L"-fvk-use-dx-layout",
                                            L"-fvk-use-dx-position-w"};
        for (size_t i = 0; i < std::size(kBindings); i += 4) {
            args.push_back(L"-fvk-bind-register");
            args.insert(args.end(), kBindings + i, kBindings + i + 4);
        }
        std::string errors;
        auto vertex = Compile(hlsl, "vs", L"vs_6_5", args, errors);
        auto pixel = vertex ? Compile(hlsl, ps.c_str(), L"ps_6_5", args, errors) : nullptr;
        if (!pixel) {
            LOGE("rays: shader %s: %s", ps.c_str(), errors.c_str());
            return nullptr;
        }
        const VkShaderModule modules[] = {Module(vertex.Get()), Module(pixel.Get())};
        VkPipeline made = modules[0] && modules[1] ? MakePipeline(modules, ps.c_str()) : VK_NULL_HANDLE;
        for (VkShaderModule m : modules) vkDestroyShaderModule(device_, m, nullptr);
        if (!made) {
            LOGE("rays: no pipeline for %s", ps.c_str());
            return nullptr;
        }
        return {made, [device = device_](VkPipeline p) { vkDestroyPipeline(device, p, nullptr); }};
    }

    void Draw(const DrawInput& input) override {
        VkDescriptorImageInfo pictures[4], out;
        VkWriteDescriptorSet w[kExtra + 1];
        uint32_t n = 0;
        auto write = [&](uint32_t binding, VkDescriptorType type) -> VkWriteDescriptorSet& {
            w[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w[n].dstBinding = binding;
            w[n].descriptorCount = 1;
            w[n].descriptorType = type;
            return w[n++];
        };
        auto view = [&](gpu::Picture& p, bool written) {
            return static_cast<VkImageView>(context_->NativePicture(p, written));
        };
        for (uint32_t i = 0; i < 4; i++) {
            gpu::Picture* in = input.in[i] ? input.in[i] : nothing_;
            if (!in) in = nothing_ = context_->MakePicture(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
            if (!in) return;
            pictures[i] = {VK_NULL_HANDLE, view(*in, false), VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL};
            write(kPictures + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE).pImageInfo = &pictures[i];
        }
        out = {VK_NULL_HANDLE, view(*input.out, true), VK_IMAGE_LAYOUT_GENERAL};
        write(kOut, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE).pImageInfo = &out;
        VkDescriptorImageInfo samplers[3];
        for (uint32_t i = 0; i < 3; i++) {
            samplers[i] = {samplers_[i], VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
            write(kSamplers + i, VK_DESCRIPTOR_TYPE_SAMPLER).pImageInfo = &samplers[i];
        }
        const VkWriteDescriptorSetAccelerationStructureKHR world{
            VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR, nullptr, 1, &world_};
        write(kWorld, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR).pNext = &world;
        const VkBuffer sent = Now().buffer;
        const VkDescriptorBufferInfo constants{sent, input.constants.at, input.constants.bytes},
            records{sent, input.records.at, input.records.bytes}, extra{sent, input.extra.at, input.extra.bytes},
            geometry{geometry_.buffer, 0, VK_WHOLE_SIZE};
        write(kConstants, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER).pBufferInfo = &constants;
        write(kRecords, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER).pBufferInfo = &records;
        write(kGeometry, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER).pBufferInfo = &geometry;
        write(kExtra, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER).pBufferInfo = &extra;

        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, {input.out->w, input.out->h}};
        ri.layerCount = 1;
        vkCmdBeginRendering(list_, &ri);
        vkCmdBindPipeline(list_, VK_PIPELINE_BIND_POINT_GRAPHICS, static_cast<VkPipeline>(input.pipeline));
        vkCmdPushDescriptorSetKHR(list_, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, n, w);
        call_.vkCmdBindDescriptorSets(list_, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 1, 1, &textures_, 0, nullptr);
        // y flipped, as the renderer's own: Vulkan's clip space points down
        const VkViewport port{0, float(input.out->h), float(input.out->w), -float(input.out->h), 0, 1};
        const VkRect2D rect{{input.rect[0], input.rect[1]},
                            {uint32_t(std::max(0, input.rect[2] - input.rect[0])),
                             uint32_t(std::max(0, input.rect[3] - input.rect[1]))}};
        vkCmdSetViewport(list_, 0, 1, &port);
        vkCmdSetScissor(list_, 0, 1, &rect);
        vkCmdDraw(list_, 3, 1, 0, 0);
        vkCmdEndRendering(list_);
    }

private:
    struct Dropped {
        VkAccelerationStructureKHR shape;
        uint64_t frame;
    };

    Buffer& Now() { return frames_[frame_ % kInFlight]; }

    bool Make(VkDeviceSize bytes, VkBufferUsageFlags usage, VkMemoryPropertyFlags want, Buffer& out) {
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = bytes;
        bi.usage = usage | kAddressed;
        if (vkCreateBuffer(device_, &bi, nullptr, &out.buffer) != VK_SUCCESS) return false;
        VkMemoryRequirements needs;
        vkGetBufferMemoryRequirements(device_, out.buffer, &needs);
        VkPhysicalDeviceMemoryProperties memory;
        vkGetPhysicalDeviceMemoryProperties(physical_, &memory);
        const VkMemoryAllocateFlagsInfo flags{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, nullptr,
                                              VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0};
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &flags};
        ai.allocationSize = needs.size;
        while (ai.memoryTypeIndex < memory.memoryTypeCount &&
               (!(needs.memoryTypeBits >> ai.memoryTypeIndex & 1) ||
                (memory.memoryTypes[ai.memoryTypeIndex].propertyFlags & want) != want))
            ai.memoryTypeIndex++;
        if (ai.memoryTypeIndex == memory.memoryTypeCount ||
            vkAllocateMemory(device_, &ai, nullptr, &out.memory) != VK_SUCCESS ||
            vkBindBufferMemory(device_, out.buffer, out.memory, 0) != VK_SUCCESS)
            return false;
        const VkBufferDeviceAddressInfo di{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, nullptr, out.buffer};
        out.address = call_.vkGetBufferDeviceAddress(device_, &di);
        void* bytes_at = nullptr;
        if ((want & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) &&
            vkMapMemory(device_, out.memory, 0, VK_WHOLE_SIZE, 0, &bytes_at) != VK_SUCCESS)
            return false;
        out.bytes = static_cast<uint8_t*>(bytes_at);
        return true;
    }

    void Destroy(Buffer& b) {
        vkDestroyBuffer(device_, b.buffer, nullptr);
        vkFreeMemory(device_, b.memory, nullptr);
    }

    VkAccelerationStructureKHR MakeStructure(VkBuffer buffer, VkDeviceSize at, VkDeviceSize bytes,
                                             VkAccelerationStructureTypeKHR type) {
        VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
        ci.buffer = buffer;
        ci.offset = at;
        ci.size = bytes;
        ci.type = type;
        VkAccelerationStructureKHR out = VK_NULL_HANDLE;
        const VkResult made = call_.vkCreateAccelerationStructureKHR(device_, &ci, nullptr, &out);
        return made == VK_SUCCESS ? out : VK_NULL_HANDLE;
    }

    VkAccelerationStructureGeometryKHR Describe(const MeshPlace& m) const {
        VkAccelerationStructureGeometryKHR g{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
        g.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
        auto& t = g.geometry.triangles = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR};
        t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
        t.vertexData.deviceAddress = geometry_.address + m.at;
        t.vertexStride = sizeof(Vertex);
        t.maxVertex = m.vertex_count ? m.vertex_count - 1 : 0;
        t.indexType = VK_INDEX_TYPE_UINT32;
        t.indexData.deviceAddress = t.vertexData.deviceAddress + uint64_t(m.vertex_count) * sizeof(Vertex);
        return g;
    }

    static VkAccelerationStructureGeometryKHR WorldGeometry(VkDeviceAddress placed) {
        VkAccelerationStructureGeometryKHR g{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
        g.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
        g.geometry.instances = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR};
        g.geometry.instances.data.deviceAddress = placed;
        return g;
    }

    static VkAccelerationStructureBuildGeometryInfoKHR BuildInfo(const VkAccelerationStructureGeometryKHR& g,
                                                                 VkAccelerationStructureTypeKHR type) {
        VkAccelerationStructureBuildGeometryInfoKHR b{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
        b.type = type;
        b.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
        b.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
        b.geometryCount = 1;
        b.pGeometries = &g;
        return b;
    }

    Size Sizes(const VkAccelerationStructureGeometryKHR& g, VkAccelerationStructureTypeKHR type, uint32_t most) const {
        const VkAccelerationStructureBuildGeometryInfoKHR b = BuildInfo(g, type);
        VkAccelerationStructureBuildSizesInfoKHR size{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
        call_.vkGetAccelerationStructureBuildSizesKHR(device_, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &b,
                                                      &most, &size);
        return {size.accelerationStructureSize, size.buildScratchSize};
    }

    void Barrier(VkPipelineStageFlags2 from, VkAccessFlags2 wrote, VkPipelineStageFlags2 to, VkAccessFlags2 reads) {
        const VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, from, wrote, to, reads};
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.memoryBarrierCount = 1;
        di.pMemoryBarriers = &b;
        vkCmdPipelineBarrier2(list_, &di);
    }

    bool MakeLayouts() {
        for (uint32_t i = 0; i < 3; i++) {
            VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            si.magFilter = si.minFilter = i == 1 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
            si.mipmapMode = i == 1 ? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
            si.addressModeU = si.addressModeV = si.addressModeW =
                i == 2 ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            si.maxLod = VK_LOD_CLAMP_NONE;
            if (vkCreateSampler(device_, &si, nullptr, &samplers_[i]) != VK_SUCCESS) return false;
        }
        VkDescriptorSetLayoutBinding b[kExtra + 1];
        for (uint32_t i = 0; i <= kExtra; i++) {
            VkDescriptorType type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            if (i == kConstants) type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            if (i >= kPictures && i < kOut) type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            if (i == kOut) type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
            if (i >= kSamplers && i < kWorld) type = VK_DESCRIPTOR_TYPE_SAMPLER;
            if (i == kWorld) type = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
            b[i] = {i, type, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        }
        VkDescriptorSetLayoutCreateInfo drawn{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        drawn.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
        drawn.bindingCount = uint32_t(std::size(b));
        drawn.pBindings = b;

        // slots no frame reads change while others are being read
        const VkDescriptorBindingFlags free = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
                                              VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
                                              VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
        const VkDescriptorSetLayoutBindingFlagsCreateInfo flags{
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, nullptr, 1, &free};
        const VkDescriptorSetLayoutBinding images{0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kTextureSlots,
                                                  VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo textures{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &flags};
        textures.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
        textures.bindingCount = 1;
        textures.pBindings = &images;
        if (vkCreateDescriptorSetLayout(device_, &drawn, nullptr, &sets_[0]) != VK_SUCCESS ||
            vkCreateDescriptorSetLayout(device_, &textures, nullptr, &sets_[1]) != VK_SUCCESS)
            return false;

        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        li.setLayoutCount = 2;
        li.pSetLayouts = sets_;
        const VkDescriptorPoolSize room{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kTextureSlots};
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pi.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
        pi.maxSets = 1;
        pi.poolSizeCount = 1;
        pi.pPoolSizes = &room;
        if (vkCreatePipelineLayout(device_, &li, nullptr, &layout_) != VK_SUCCESS ||
            vkCreateDescriptorPool(device_, &pi, nullptr, &pool_) != VK_SUCCESS)
            return false;
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = pool_;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &sets_[1];
        return call_.vkAllocateDescriptorSets(device_, &ai, &textures_) == VK_SUCCESS;
    }

    VkShaderModule Module(IDxcBlob* code) {
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize = code->GetBufferSize();
        ci.pCode = static_cast<const uint32_t*>(code->GetBufferPointer());
        VkShaderModule out = VK_NULL_HANDLE;
        return vkCreateShaderModule(device_, &ci, nullptr, &out) == VK_SUCCESS ? out : VK_NULL_HANDLE;
    }

    VkPipeline MakePipeline(const VkShaderModule modules[2], const char* ps) {
        VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                     {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = modules[0];
        stages[0].pName = "vs";
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = modules[1];
        stages[1].pName = ps;
        VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.lineWidth = 1;
        VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        constexpr VkDynamicState kSet[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount = uint32_t(std::size(kSet));
        dynamic.pDynamicStates = kSet;
        const VkPipelineRenderingCreateInfo targets{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};  // none
        VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &targets};
        ci.stageCount = 2;
        ci.pStages = stages;
        ci.pVertexInputState = &input;
        ci.pInputAssemblyState = &assembly;
        ci.pViewportState = &viewport;
        ci.pRasterizationState = &raster;
        ci.pMultisampleState = &samples;
        ci.pColorBlendState = &blend;
        ci.pDynamicState = &dynamic;
        ci.layout = layout_;
        VkPipeline out = VK_NULL_HANDLE;
        const VkResult made = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &ci, nullptr, &out);
        return made == VK_SUCCESS ? out : VK_NULL_HANDLE;
    }

    VkPhysicalDevice physical_;
    VkDevice device_;
    Functions call_;
    VkCommandBuffer list_ = VK_NULL_HANDLE;
    gpu::RenderContext* context_ = nullptr;
    gpu::Picture* nothing_ = nullptr;  // black, for what a pass goes without; as long lived as the card
    Buffer geometry_, shapes_, world_bytes_, scratch_, frames_[kInFlight];
    VkDeviceAddress scratch_at_ = 0;
    VkAccelerationStructureKHR world_ = VK_NULL_HANDLE;
    std::unordered_map<uint64_t, VkAccelerationStructureKHR> made_;  // by address
    std::vector<Dropped> dropped_;
    VkSampler samplers_[3] = {};
    VkDescriptorSetLayout sets_[2] = {};
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet textures_ = VK_NULL_HANDLE;
    uint64_t frame_ = 0;
};

}  // namespace

std::unique_ptr<Card> MakeVulkanCard(gpu::RenderContext& context) {
    const auto lent = context.NativeVulkan();
    auto device = static_cast<VkDevice>(lent.device);
    Functions call;
    if (!device || !lent.rays || !HasCompiler() || !call.Load(device)) return nullptr;
    return std::make_unique<VulkanCard>(static_cast<VkPhysicalDevice>(lent.physical), device, call);
}

}  // namespace rays
