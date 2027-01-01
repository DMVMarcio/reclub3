#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// A mod's 3D model, as Blender and most others write it: glTF 2.0 in one file (.glb) or with its own beside it (.gltf).
// Metres, y up, the front towards +z. Knows nothing of the game.
namespace model {

using Vec3 = std::array<float, 3>;
using Quat = std::array<float, 4>;  // x, y, z, w

// rows across, up and ahead, each with what moves along it: v' = (dot(row, v) + row[3])
struct Matrix {
    float rows[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
};
Matrix operator*(const Matrix& a, const Matrix& b);  // by b, then by a
Vec3 Apply(const Matrix& m, const Vec3& v);
Vec3 Turn(const Matrix& m, const Vec3& v);  // without the moving

struct Vertex {  // as the renderer reads it
    Vec3 place, normal;
    uint32_t colour;  // ARGB
    float uv[2];
};
struct Hold {  // of a vertex: the bones that carry it, and by how much
    std::array<uint16_t, 4> bones;
    std::array<float, 4> shares;
};

struct Picture {
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> rgba;
};
struct Material {
    int picture = -1, glow_picture = -1;
    std::array<float, 4> colour{1, 1, 1, 1};
    Vec3 glow{};      // light of its own, over 1 for a strong one
    float shine = 0;  // 0 rough to 1 a mirror
    float metal = 0;
    float cutoff = 0;  // alpha under which there is a hole, 0 for none
    bool blends = false, two_sided = false;
};
struct Part {  // one draw: no more corners than the console's own may have
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Hold> holds;  // empty for one that bends nowhere
    int material = -1, node = -1, skin = -1;
};
struct Node {
    int parent = -1;
    Vec3 move{};
    Quat turn{0, 0, 0, 1};
    Vec3 size{1, 1, 1};
    std::string name;
};
struct Skin {
    std::vector<int> nodes;
    std::vector<Matrix> from;  // the model into each bone's own axes
};
struct Channel {
    enum What : uint8_t { kMove, kTurn, kSize } what;
    enum Way : uint8_t { kLinear, kStep, kCurve } way;
    int node = 0;
    std::vector<float> times, values;  // 3 or 4 to a time, three times as many on a curve
};
struct Clip {
    std::string name;
    float length = 0;
    std::vector<Channel> channels;
};

struct Model {
    std::vector<Part> parts;
    std::vector<Material> materials;
    std::vector<Picture> pictures;
    std::vector<Node> nodes;  // each after its parent
    std::vector<Skin> skins;
    std::vector<Clip> clips;
    Vec3 low{}, high{};  // as it stands without a clip
    uint32_t triangles = 0;

    int ClipNamed(const std::string& name) const;  // -1 for none; the number of one, from 1 on, does too
    int NodeNamed(const std::string& name) const;
};

// null for one that can't be read, with the reason in words for whoever made it
std::shared_ptr<const Model> Load(const std::filesystem::path& file, std::string& why);

// where each node is in the model at a time of a clip, -1 for none
struct Playing {
    int clip = -1;
    float at = 0;
};
// from one clip to another by `share` of the second
std::vector<Matrix> Pose(const Model& model, const Playing& clip, const Playing& next, float share);
// a part's corners bent by its bones
void Bend(const Model& model, const Part& part, const std::vector<Matrix>& nodes, std::vector<Vertex>& out);

}  // namespace model
