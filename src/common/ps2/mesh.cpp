#include "common/ps2/mesh.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace ps2 {
namespace {

constexpr uint32_t kVersion = 22;            // of a file with one mesh, on both consoles
constexpr uint32_t kXboxClass = 0x005DB670;  // the game writes its own over it
constexpr uint32_t kXboxBase = 0x829E9A00;
constexpr uint32_t kMostPackets = 1024;
constexpr uint32_t kXboxVertexStride = 28;

#pragma pack(push, 1)
struct XboxVertex {
    float x, y, z;
    uint32_t normal_packed;  // D3DVSDT_NORMPACKED3 (11-bit X, 11-bit Y, 10-bit Z)
    uint32_t color;          // ARGB
    float u, v;
};
#pragma pack(pop)
static_assert(sizeof(XboxVertex) == kXboxVertexStride);

uint32_t ReadU32(const uint8_t* p, size_t off) {
    uint32_t v;
    std::memcpy(&v, p + off, 4);
    return v;
}
int16_t ReadI16(const uint8_t* p, size_t off) {
    int16_t v;
    std::memcpy(&v, p + off, 2);
    return v;
}

uint32_t PackNormalXbox(int8_t nx, int8_t ny, int8_t nz) {
    const int ix = std::clamp(int(std::lround(float(nx) * (1023.0f / 127.0f))), -1023, 1023);
    const int iy = std::clamp(int(std::lround(float(ny) * (1023.0f / 127.0f))), -1023, 1023);
    const int iz = std::clamp(int(std::lround(float(nz) * (511.0f / 127.0f))), -511, 511);
    return (uint32_t(iz & 0x3FF) << 22) | (uint32_t(iy & 0x7FF) << 11) | uint32_t(ix & 0x7FF);
}

struct DecodedPacket {
    std::vector<XboxVertex> verts;
    std::vector<uint16_t> indices;  // local indices into `verts`
};

// What the VIF, the unit that feeds the PS2's vector processor, is told to do. Only what the game's models use.
constexpr uint8_t kVifCycle = 0x01;      // STCYCL: how many are written (upper byte) for how many read (lower byte)
constexpr uint8_t kVifAdd = 0x05;        // STMOD: how the numbers that follow are added to the row registers
constexpr uint8_t kVifStart = 0x14;      // MSCAL: a batch is complete
constexpr uint8_t kVifMask = 0x20;       // STMASK, one word: where each number comes from, two bits each
constexpr uint8_t kVifRow = 0x30;        // STROW, four words
constexpr uint8_t kVifColumn = 0x31;     // STCOL, four words
constexpr uint8_t kVifUnpack = 0x60;     // and above: data, in the format of the low four bits
constexpr uint8_t kVifMasked = 0x10;     // of kVifUnpack: the mask applies
constexpr uint32_t kAddDifferences = 2;  // STMOD: every number is the step from the one before
enum : uint32_t { kFromData, kFromRow, kFromColumn, kNotWritten };  // the mask

constexpr uint8_t kStep = 0x6C;       // V4-32: size of one step of the positions, then the batch's bounds
constexpr uint8_t kPositions = 0x69;  // V3-16
constexpr uint8_t kNormals = 0x6A;    // V3-8; the lowest bit of x says that no triangle ends in this vertex
constexpr uint8_t kColors = 0x6E;     // V4-8
constexpr uint8_t kUv32 = 0x64;       // V2-32, V2-16 and V2-8, one after the other in the same batch
constexpr uint8_t kUv16 = 0x65;
constexpr uint8_t kUv8 = 0x66;

struct Batch {
    float step = 1.0f / 8192.0f;
    std::vector<int16_t> positions;
    std::vector<int32_t> uvs;
    std::vector<uint8_t> colors;
    std::vector<int8_t> normals;
};

// Joins a batch to the packet's strip. Where the PS2 leaves a triangle out, the vertex before is repeated twice: the
// triangles in between have no area, and the ones after keep the side they face.
void AddBatch(const Batch& batch, DecodedPacket& out) {
    const size_t count = batch.positions.size() / 3;
    if (count < 3) return;

    const uint16_t first = uint16_t(out.verts.size());
    if (!out.indices.empty()) {
        out.indices.push_back(out.indices.back());
        out.indices.push_back(first);
        if (out.indices.size() & 1u) out.indices.push_back(first);
    }
    for (size_t i = 0; i < count; ++i) {
        XboxVertex v{};
        v.x = float(batch.positions[i * 3 + 0]) * batch.step;
        v.y = float(batch.positions[i * 3 + 1]) * batch.step;
        v.z = float(batch.positions[i * 3 + 2]) * batch.step;
        if (i * 2 + 1 < batch.uvs.size()) {
            v.u = float(batch.uvs[i * 2 + 0]) / 4096.0f;
            v.v = float(batch.uvs[i * 2 + 1]) / 4096.0f;
        }
        v.color = 0x00808080;
        if (i * 4 + 3 < batch.colors.size()) {
            const uint8_t* c = &batch.colors[i * 4];
            v.color = (uint32_t(c[3]) << 24) | (uint32_t(c[0]) << 16) | (uint32_t(c[1]) << 8) | c[2];
        }
        bool cut = false;
        v.normal_packed = PackNormalXbox(0, 127, 0);
        if (i * 3 + 2 < batch.normals.size()) {
            const int8_t* n = &batch.normals[i * 3];
            v.normal_packed = PackNormalXbox(n[0], n[1], n[2]);
            cut = (n[0] & 1) != 0;
        }
        out.verts.push_back(v);

        if (cut && i >= 2) out.indices.insert(out.indices.end(), 2, uint16_t(first + i - 1));
        out.indices.push_back(uint16_t(first + i));
    }
}

// The registers of the VIF that tell how data is unpacked.
struct Vif {
    int32_t row[4] = {}, column[4] = {};
    uint32_t mask = 0, add = 0, read = 1, written = 1;

    // how many vectors of the data there are for `count` written
    uint32_t Given(uint32_t count) const {
        if (written <= read) return count;
        return read * (count / written) + std::min(count % written, read);
    }

    // `count` vectors of `width` numbers, each of `bits`
    std::vector<int32_t> Unpack(const uint8_t* data, uint32_t count, uint32_t width, uint32_t bits, bool masked) {
        std::vector<int32_t> out;
        int32_t given[4] = {};  // stays where there is no data for one
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t cycle = i % std::max(written, 1u), of = std::min(cycle, 3u);
            if (written <= read || cycle < read)
                for (uint32_t k = 0; k < width; ++k, data += bits / 8)
                    given[k] = bits == 8 ? int8_t(*data) : bits == 16 ? ReadI16(data, 0) : int32_t(ReadU32(data, 0));
            for (uint32_t k = 0; k < width; ++k) {
                const uint32_t from = masked ? mask >> (of * 8 + k * 2) & 3u : kFromData;
                int32_t value = from == kFromRow ? row[k] : from == kFromColumn ? column[of] : 0;
                if (from == kFromData) {
                    value = given[k];
                    if (add) value += row[k];
                    if (add == kAddDifferences) row[k] = value;
                }
                out.push_back(value);
            }
        }
        return out;
    }
};

// Decodes a VIF packet (one or more batches) into vertices and one triangle strip.
bool DecodeVifPacket(std::span<const uint8_t> packet, DecodedPacket& out) {
    const uint8_t* pay = packet.data();
    size_t at = 0;
    const size_t end = packet.size();
    Batch batch;
    Vif vif;

    while (at + 4 <= end) {
        const uint32_t word = ReadU32(pay, at);
        if (word == 0xCDCDCDCDu) break;
        at += 4;
        const uint8_t command = uint8_t((word >> 24) & 0x7Fu);

        if (command < kVifUnpack) {
            if (command == kVifStart) {
                AddBatch(batch, out);
                batch = Batch{};
            } else if (command == kVifCycle) {
                vif.read = word & 0xFFu;
                vif.written = (word >> 8) & 0xFFu;
            } else if (command == kVifAdd) {
                vif.add = word & 3u;
            } else if (command == kVifMask) {
                if (at + 4 > end) break;
                vif.mask = ReadU32(pay, at);
                at += 4;
            } else if (command == kVifRow || command == kVifColumn) {
                if (at + 16 > end) break;
                std::memcpy(command == kVifRow ? vif.row : vif.column, pay + at, 16);
                at += 16;
            }
            continue;
        }

        static constexpr uint32_t kBits[4] = {32, 16, 8, 16};
        const uint32_t named = (word >> 16) & 0xFFu, count = named ? named : 256u;
        const uint32_t width = ((command >> 2) & 3u) + 1, bits = kBits[command & 3u];
        const size_t bytes = (size_t(vif.Given(count)) * width * bits + 31u) / 32u * 4u;
        if (at + bytes > end) break;
        const std::vector<int32_t> all = vif.Unpack(pay + at, count, width, bits, (command & kVifMasked) != 0);
        at += bytes;

        switch (command & ~kVifMasked) {
            case kStep: {
                const float step = std::bit_cast<float>(all[0]);
                if (step > 0.0f && step < 1.0f) batch.step = step;
                break;
            }
            case kPositions:
                for (const int32_t value : all) batch.positions.push_back(int16_t(value));
                break;
            case kNormals:
                for (const int32_t value : all) batch.normals.push_back(int8_t(value));
                break;
            case kColors:
                for (const int32_t value : all) batch.colors.push_back(uint8_t(value));
                break;
            case kUv32:
            case kUv16:
            case kUv8:
                batch.uvs.insert(batch.uvs.end(), all.begin(), all.end());
                break;
            default:
                break;
        }
    }
    AddBatch(batch, out);
    return !out.verts.empty() && !out.indices.empty();
}

struct Slice {
    uint16_t start = 0;
    uint16_t count = 0;
};

// a mesh of either console, as pieces of one strip of triangles, each with its material
struct Mesh {
    uint32_t flags = 0;
    std::vector<uint16_t> materials;
    std::vector<Slice> slices;
    std::vector<XboxVertex> vertices;
    std::vector<uint16_t> indices;
};

// The PS2 repeats a vertex wherever two of its batches meet; here it is kept once.
class Vertices {
public:
    explicit Vertices(std::vector<XboxVertex>& all) : all_(all) {}
    uint16_t Of(const XboxVertex& vertex) {
        const std::string_view bytes(reinterpret_cast<const char*>(&vertex), sizeof(vertex));
        const auto [it, fresh] = known_.try_emplace(std::string(bytes), uint16_t(all_.size()));
        if (fresh) {
            if (all_.size() >= 0xFFFF) throw Broken("a mesh with too many corners");
            all_.push_back(vertex);
        }
        return it->second;
    }

private:
    std::vector<XboxVertex>& all_;
    std::unordered_map<std::string, uint16_t> known_;
};

// PS2: class, flags, packets, their materials, {packet, ...} of 8 bytes; a packet: its commands, how many 16 bytes.
Mesh Read(const Image& image, uint32_t at, std::vector<std::pair<uint32_t, uint32_t>>* used) {
    Mesh out;
    out.flags = image.Get(at + 4);
    const uint32_t packets = image.Get(at + 8);
    if (!packets || packets > kMostPackets) throw Broken("a mesh of no known kind");
    const uint32_t materials = image.Follow(at + 0xC), table = image.Follow(at + 0x10);
    Vertices vertices(out.vertices);
    for (uint32_t i = 0; i < packets; ++i) {
        out.materials.push_back(image.Get<uint16_t>(materials + i * 2));
        const uint32_t packet = image.Follow(table + i * 8), commands = image.Follow(packet);
        const uint32_t size = std::min(image.Get<uint16_t>(packet + 4) * 16u, image.Size() - commands);
        if (used) used->emplace_back(commands, size);

        DecodedPacket decoded;
        // some hold nothing to draw, and stay as a triangle without area
        if (!DecodeVifPacket({image.At(commands, size), size}, decoded)) decoded = {{XboxVertex{}}, {0, 0, 0}};
        const size_t start = out.indices.size();
        if (start + decoded.indices.size() > 0xFFFF) throw Broken("a mesh with too many triangles");
        out.slices.push_back({uint16_t(start), uint16_t(decoded.indices.size())});
        for (const uint16_t index : decoded.indices) out.indices.push_back(vertices.Of(decoded.verts[index]));
    }
    return out;
}

// Xbox: the header with the materials, how many packets and the packets (0x18 each), 1 and the slices (0xC each); the
// vertex buffer's 20 bytes, its vertices, the indices. The counts are those the console's `new[]` left there.
uint32_t Write(Image& image, const Mesh& mesh) {
    const uint32_t packets = uint32_t(mesh.materials.size());
    const uint32_t materials = 0x20, packets_at = materials + ((packets * 2 + 3) & ~3u) + 4;
    const uint32_t slices = packets_at + packets * 0x18 + 4;
    const uint32_t vertex_bytes = uint32_t(mesh.vertices.size()) * kXboxVertexStride;
    const uint32_t index_bytes = uint32_t(mesh.indices.size()) * 2;
    const uint32_t at = image.Add(slices + packets * 0xC);
    const uint32_t buffer = image.Add(20), vertices = image.AddPlain(vertex_bytes);
    const uint32_t indices = image.AddPlain(index_bytes);

    image.Set(at, kXboxClass);
    image.Set(at + 0x04, (kXboxVertexStride << 24) | (mesh.flags & 0x00FFFFFFu));
    image.Set(at + 0x08, packets);
    image.SetPointer(at + 0x0C, at + materials);
    image.SetPointer(at + 0x10, at + packets_at);
    image.SetPointer(at + 0x18, buffer);
    image.SetPointer(at + 0x1C, indices);
    image.Set(at + packets_at - 4, packets);
    image.Set(at + slices - 4, 1u);
    for (uint32_t i = 0; i < packets; ++i) {
        image.Set(at + materials + i * 2, mesh.materials[i]);
        const uint32_t packet = at + packets_at + i * 0x18, slice = at + slices + i * 0xC;
        image.SetPointer(packet, slice);
        image.Set(packet + 0x04, 0x00805EC1u);
        image.Set(packet + 0x08, 0x001C0059u);  // what a vertex holds, and its size
        image.Set(packet + 0x0C, 0x00044A02u);
        image.Set(packet + 0x14, 0xCDCD0001u);
        image.Set(slice, mesh.slices[i]);
        image.Set(slice + 8, 1u);
    }
    image.Set(buffer, 1u);
    image.Set(buffer + 4, (image.Base() + vertices) & 0x0FFFFFFFu);  // by its place in the console's memory
    std::memcpy(image.At(vertices, vertex_bytes), mesh.vertices.data(), vertex_bytes);
    std::memcpy(image.At(indices, index_bytes), mesh.indices.data(), index_bytes);
    return at;
}

}  // namespace

void ConvertMesh(Image& image, uint32_t at) {
    std::vector<std::pair<uint32_t, uint32_t>> used;
    const Mesh mesh = Read(image, at, &used);
    for (const auto& [from, size] : used) image.Free(from, size);
    image.Replace(at, Write(image, mesh));
}

std::vector<uint8_t> ConvertPart(const std::vector<uint8_t>& file) {
    const Image image(file);
    if (image.Version() != kVersion) throw Broken("not a car's part");
    Image out(kXboxBase);
    Write(out, Read(image, 0, nullptr));
    return out.File(kVersion);
}

}  // namespace ps2
