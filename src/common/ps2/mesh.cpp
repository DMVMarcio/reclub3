#include "common/ps2/mesh.h"

#include <algorithm>
#include <array>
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
constexpr uint32_t kSkinned = 0x02;  // in a mesh's flags: it bends with the bones of a rider

// All that a vertex may have. The buffers hold a part of it, by the layout.
struct Vertex {
    float x, y, z;
    float weights[2];        // of the two bones
    uint32_t bones;          // where their matrices are, in bits 16 to 23 and 8 to 15
    uint32_t normal_packed;  // D3DVSDT_NORMPACKED3 (11-bit X, 11-bit Y, 10-bit Z)
    uint32_t color;          // ARGB
    float u, v;
    float u2, v2;
};
static_assert(sizeof(Vertex) == 48);  // no gaps, for they are compared as bytes

// The Xbox's kinds of vertices: the size, the words in each packet that tell them to the game, and the numbers of 32
// bits of a Vertex that they hold.
struct Layout {
    uint32_t stride, words[4];
    std::array<uint8_t, 11> from;
};
constexpr Layout kPlain = {0x1C, {0x00805EC1, 0x001C0059, 0x00044A02, 0}, {0, 1, 2, 6, 7, 8, 9}};
constexpr Layout kBent = {0x24, {0x008071F1, 0x0024004F, 0x00040B0A, 0x01000000}, {0, 1, 2, 3, 4, 5, 6, 8, 9}};
constexpr Layout kBentTwice = {
    0x2C, {0x008075B1, 0x002C00CF, 0x00240B0A, 0x01000000}, {0, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11}};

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

// A bone's matrix takes four places in the PS2's vector unit and three among the constants of the Xbox's vertex
// shaders, which skip two stretches that hold something else.
uint32_t MatrixOf(int32_t place) {
    const uint32_t bone = uint32_t(place) / 4;
    if (place < 0 || bone > 33) throw Broken("a mesh with an unknown bone");
    return bone * 3 + (bone > 30 ? 57 : bone > 18 ? 3 : 0);
}

struct DecodedPacket {
    std::vector<Vertex> verts;
    std::vector<uint16_t> indices;  // local indices into `verts`
    bool twice = false;             // has a second place on its textures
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
// A mesh with bones: what the numbers are is told by where they go, from the place of the step on, which is one of two
// in turns. The positions have the first bone's matrix with them; the weights, of 128, that of the second.
constexpr uint32_t kPlaceBits = 0x3FF, kStepPlaces[] = {0x98, 0x1C5};
constexpr uint32_t kNormalsFrom = 0x02, kUvsFrom = 0x2C, kPositionsFrom = 0x56, kWeightsFrom = 0x80;

struct Batch {
    float step = 1.0f / 8192.0f;
    std::vector<int16_t> positions;
    std::vector<int32_t> uvs;
    std::vector<uint8_t> colors;
    std::vector<int8_t> normals;
    // with bones
    uint32_t uv_width = 2;
    std::vector<int32_t> first_bones, weights;  // of the latter four each: both weights, the second's matrix, nothing
};

// Joins a batch to the packet's strip. Where the PS2 leaves a triangle out, the vertex before is repeated twice: the
// triangles in between have no area, and the ones after keep the side they face.
void AddBatch(const Batch& batch, DecodedPacket& out) {
    const size_t count = batch.positions.size() / 3;
    if (count < 3) return;

    out.twice |= batch.uv_width == 4;
    const uint16_t first = uint16_t(out.verts.size());
    if (!out.indices.empty()) {
        out.indices.push_back(out.indices.back());
        out.indices.push_back(first);
        if (out.indices.size() & 1u) out.indices.push_back(first);
    }
    for (size_t i = 0; i < count; ++i) {
        Vertex v{};
        v.x = float(batch.positions[i * 3 + 0]) * batch.step;
        v.y = float(batch.positions[i * 3 + 1]) * batch.step;
        v.z = float(batch.positions[i * 3 + 2]) * batch.step;
        if (const size_t uv = i * batch.uv_width; uv + batch.uv_width <= batch.uvs.size()) {
            v.u = float(batch.uvs[uv + 0]) / 4096.0f;
            v.v = float(batch.uvs[uv + 1]) / 4096.0f;
            if (batch.uv_width == 4) {
                v.u2 = float(batch.uvs[uv + 2]) / 4096.0f;
                v.v2 = float(batch.uvs[uv + 3]) / 4096.0f;
            }
        }
        if (i < batch.first_bones.size()) {
            v.weights[0] = 1.0f;
            uint32_t second = 0;
            if (i * 4 + 2 < batch.weights.size()) {
                const int32_t* w = &batch.weights[i * 4];
                v.weights[0] = float(uint8_t(w[0])) / 128.0f;
                v.weights[1] = float(uint8_t(w[1])) / 128.0f;
                second = MatrixOf(uint8_t(w[2]));
            }
            v.bones = 0xFF000000u | MatrixOf(batch.first_bones[i]) << 16 | second << 8;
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

// The numbers of a mesh with bones, by where they go.
void AddBent(Batch& batch, uint32_t place, const std::vector<int32_t>& all, uint32_t width) {
    if (place >= kWeightsFrom) {
        batch.weights.insert(batch.weights.end(), all.begin(), all.end());
    } else if (place >= kPositionsFrom) {
        for (size_t i = 0; i + width <= all.size(); i += width) {
            for (size_t k = 0; k < 3; ++k) batch.positions.push_back(int16_t(all[i + k]));
            batch.first_bones.push_back(width > 3 ? all[i + 3] : 0);
        }
    } else if (place >= kUvsFrom) {
        batch.uv_width = width;
        batch.uvs.insert(batch.uvs.end(), all.begin(), all.end());
    } else if (place >= kNormalsFrom) {
        for (const int32_t value : all) batch.normals.push_back(int8_t(value));
    }
}

// Decodes a VIF packet (one or more batches) into vertices and one triangle strip.
bool DecodeVifPacket(std::span<const uint8_t> packet, bool skinned, DecodedPacket& out) {
    const uint8_t* pay = packet.data();
    size_t at = 0;
    const size_t end = packet.size();
    Batch batch;
    Vif vif;
    uint32_t base = 0;  // of the batch in the unit's memory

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
        if (skinned) {
            const uint32_t place = word & kPlaceBits;
            if (std::ranges::find(kStepPlaces, place) == std::end(kStepPlaces)) {
                AddBent(batch, place - base, all, width);
                continue;
            }
            base = place;
        }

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
    std::vector<Vertex> vertices;
    std::vector<uint16_t> indices;
    const Layout* layout = &kPlain;
};

// The PS2 repeats a vertex wherever two of its batches meet; here it is kept once.
class Vertices {
public:
    explicit Vertices(std::vector<Vertex>& all) : all_(all) {}
    uint16_t Of(const Vertex& vertex) {
        const std::string_view bytes(reinterpret_cast<const char*>(&vertex), sizeof(vertex));
        const auto [it, fresh] = known_.try_emplace(std::string(bytes), uint16_t(all_.size()));
        if (fresh) {
            if (all_.size() >= 0xFFFF) throw Broken("a mesh with too many corners");
            all_.push_back(vertex);
        }
        return it->second;
    }

private:
    std::vector<Vertex>& all_;
    std::unordered_map<std::string, uint16_t> known_;
};

// PS2: class, flags, packets, their materials, {packet, ...} of 8 bytes; a packet: its commands, how many 16 bytes.
Mesh Read(const Image& image, uint32_t at, std::vector<std::pair<uint32_t, uint32_t>>* used) {
    Mesh out;
    out.flags = image.Get(at + 4);
    const uint32_t packets = image.Get(at + 8);
    if (!packets || packets > kMostPackets) throw Broken("a mesh of no known kind");
    const uint32_t materials = image.Follow(at + 0xC), table = image.Follow(at + 0x10);
    const bool skinned = (out.flags & kSkinned) != 0;
    if (skinned) out.layout = &kBent;
    Vertices vertices(out.vertices);
    for (uint32_t i = 0; i < packets; ++i) {
        out.materials.push_back(image.Get<uint16_t>(materials + i * 2));
        const uint32_t packet = image.Follow(table + i * 8), commands = image.Follow(packet);
        const uint32_t size = std::min(image.Get<uint16_t>(packet + 4) * 16u, image.Size() - commands);
        if (used) used->emplace_back(commands, size);

        DecodedPacket decoded;
        // some hold nothing to draw, and stay as a triangle without area
        if (!DecodeVifPacket({image.At(commands, size), size}, skinned, decoded)) decoded = {{Vertex{}}, {0, 0, 0}};
        if (decoded.twice) out.layout = &kBentTwice;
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
    const Layout& layout = *mesh.layout;
    const uint32_t vertex_bytes = uint32_t(mesh.vertices.size()) * layout.stride;
    const uint32_t index_bytes = uint32_t(mesh.indices.size()) * 2;
    const uint32_t at = image.Add(slices + packets * 0xC);
    const uint32_t buffer = image.Add(20), vertices = image.AddPlain(vertex_bytes);
    const uint32_t indices = image.AddPlain(index_bytes);

    image.Set(at, kXboxClass);
    image.Set(at + 0x04, (layout.stride << 24) | (mesh.flags & 0x00FFFFFFu));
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
        std::memcpy(image.At(packet + 0x04, sizeof(layout.words)), layout.words, sizeof(layout.words));
        image.Set(packet + 0x14, 0xCDCD0001u);
        image.Set(slice, mesh.slices[i]);
        image.Set(slice + 8, 1u);
    }
    image.Set(buffer, 1u);
    image.Set(buffer + 4, (image.Base() + vertices) & 0x0FFFFFFFu);  // by its place in the console's memory
    uint8_t* to = image.At(vertices, vertex_bytes);
    for (const Vertex& vertex : mesh.vertices)
        for (uint32_t i = 0; i < layout.stride / 4; ++i, to += 4)
            std::memcpy(to, reinterpret_cast<const uint8_t*>(&vertex) + layout.from[i] * 4, 4);
    std::memcpy(image.At(indices, index_bytes), mesh.indices.data(), index_bytes);
    return at;
}

Vertex Scaled(Vertex vertex, float scale) {
    vertex.x *= scale;
    vertex.y *= scale;
    vertex.z *= scale;
    return vertex;
}

}  // namespace

void ConvertMesh(Image& image, uint32_t at, float scale) {
    std::vector<std::pair<uint32_t, uint32_t>> used;
    Mesh mesh = Read(image, at, &used);
    for (Vertex& vertex : mesh.vertices) vertex = Scaled(vertex, scale);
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
