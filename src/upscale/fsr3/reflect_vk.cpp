#include <cstring>
#include <map>

#include "shader_blob.h"

// SPIR-V's own words tell enough: names, decorations, and the types of its variables
namespace fsr3_shaders {

namespace {

// by the numbers of its specification
enum Op : uint32_t {
    kName = 5,
    kTypeImage = 25,
    kTypeSampler = 26,
    kTypeArray = 28,
    kTypeStruct = 30,
    kTypePointer = 32,
    kConstant = 43,
    kVariable = 59,
    kDecorate = 71,
    kMemberDecorate = 72
};
enum Decoration : uint32_t { kBlock = 2, kBufferBlock = 3, kNonWritable = 24, kBinding = 33, kDescriptorSet = 34 };
enum Storage : uint32_t { kUniformConstant = 0, kUniform = 2, kStorageBuffer = 12 };

struct Thing {
    uint32_t op = 0;
    std::vector<uint32_t> words;  // after the result's number
    std::string name;
    std::map<uint32_t, uint32_t> marks;
    bool read_only = false;  // of a struct: a member is
};

Bindings* Of(Blob& blob, const Thing& variable, const Thing& type) {
    if (type.op == kTypeSampler) return &blob.samplers;
    // sampled type, dimensions, depth, arrayed, multisampled, sampled: 2 for one written without a sampler
    if (type.op == kTypeImage) return type.words[5] == 2 ? &blob.written_textures : &blob.textures;
    if (type.op != kTypeStruct) return nullptr;
    const bool storage = variable.words[0] == kStorageBuffer || type.marks.contains(kBufferBlock);
    if (!storage) return &blob.constants;
    return type.read_only || variable.marks.contains(kNonWritable) ? &blob.buffers : &blob.written_buffers;
}

}  // namespace

bool Reflect(Code code, Blob& blob) {
    std::vector<uint32_t> w(code.size() / 4);
    std::memcpy(w.data(), code.data(), w.size() * 4);
    constexpr uint32_t kMagic = 0x07230203;
    if (w.size() < 5 || w[0] != kMagic) return false;
    std::map<uint32_t, Thing> all;
    for (size_t at = 5; at < w.size();) {
        const uint32_t op = w[at] & 0xFFFF, count = w[at] >> 16;
        if (!count || at + count > w.size()) return false;
        const uint32_t* p = &w[at + 1];
        switch (op) {
            case kName:
                all[p[0]].name = reinterpret_cast<const char*>(p + 1);
                break;
            case kDecorate:
                all[p[0]].marks[p[1]] = count > 3 ? p[2] : 0;
                break;
            case kMemberDecorate:
                if (p[2] == kNonWritable) all[p[0]].read_only = true;
                break;
            case kTypeImage:
            case kTypeSampler:
            case kTypeArray:
            case kTypeStruct:
            case kTypePointer:
                all[p[0]].op = op;
                all[p[0]].words.assign(p + 1, p + count - 1);
                break;
            case kConstant:  // its type comes first
            case kVariable:
                all[p[1]].op = op;
                all[p[1]].words.assign(p + 2, p + count - 1);
                if (op == kVariable) all[p[1]].words.push_back(p[0]);
                break;
        }
        at += count;
    }
    for (auto& [id, v] : all) {
        if (v.op != kVariable || !v.marks.contains(kBinding)) continue;
        const uint32_t storage = v.words[0];
        if (storage != kUniformConstant && storage != kUniform && storage != kStorageBuffer) continue;
        const Thing* type = &all[all[v.words.back()].words[1]];
        uint32_t many = 1;
        if (type->op == kTypeArray) {
            many = all[type->words[1]].words[0];
            type = &all[type->words[0]];
        }
        Bindings* list = Of(blob, v, *type);
        if (!list) return false;
        list->Add(v.name, v.marks[kBinding], many, v.marks[kDescriptorSet]);
    }
    return true;
}

}  // namespace fsr3_shaders
