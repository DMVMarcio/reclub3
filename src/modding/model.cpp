#include "modding/model.h"

#include <cgltf.h>
#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <string_view>
#include <unordered_map>

#include "common/paths.h"

namespace fs = std::filesystem;

namespace model {

namespace {

constexpr size_t kMostCorners = 65000;  // of a part: what rays and shadows take is counted in 16 bits
constexpr size_t kMostTriangles = 2'000'000, kMostBytes = size_t(512) << 20;
constexpr int kMostSide = 8192;

float Dot4(const Quat& a, const Quat& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]; }

Quat Unit(Quat q) {
    const float length = std::sqrt(Dot4(q, q));
    if (length < 1e-8f) return {0, 0, 0, 1};
    for (float& v : q) v /= length;
    return q;
}

Quat Mix(const Quat& a, const Quat& b, float t) {
    const float way = Dot4(a, b) < 0 ? -1.0f : 1.0f;
    Quat out;
    for (size_t i = 0; i < 4; i++) out[i] = a[i] + (b[i] * way - a[i]) * t;
    return Unit(out);
}

Vec3 Mix(const Vec3& a, const Vec3& b, float t) {
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

Vec3 Unit(const Vec3& v) {
    const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    return length > 1e-12f ? Vec3{v[0] / length, v[1] / length, v[2] / length} : Vec3{0, 1, 0};
}

Matrix Of(const Vec3& move, const Quat& q, const Vec3& size) {
    const auto [x, y, z, w] = q;
    const float turn[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)},
                              {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
                              {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}};
    Matrix m;
    for (size_t r = 0; r < 3; r++) {
        for (size_t c = 0; c < 3; c++) m.rows[r][c] = turn[r][c] * size[c];
        m.rows[r][3] = move[r];
    }
    return m;
}

// a node given as a matrix, taken apart
void TakeApart(const float* m, Node& out) {  // columns
    out.move = {m[12], m[13], m[14]};
    float t[3][3];
    for (int c = 0; c < 3; c++) {
        const Vec3 column{m[c * 4], m[c * 4 + 1], m[c * 4 + 2]};
        out.size[size_t(c)] = std::sqrt(column[0] * column[0] + column[1] * column[1] + column[2] * column[2]);
    }
    const float flips =
        m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) + m[8] * (m[1] * m[6] - m[2] * m[5]);
    if (flips < 0) out.size[0] = -out.size[0];
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++) t[r][c] = m[c * 4 + r] / (out.size[size_t(c)] != 0 ? out.size[size_t(c)] : 1.0f);
    const float trace = t[0][0] + t[1][1] + t[2][2];
    Quat q;
    if (trace > 0) {
        const float s = std::sqrt(trace + 1) * 2;
        q = {(t[2][1] - t[1][2]) / s, (t[0][2] - t[2][0]) / s, (t[1][0] - t[0][1]) / s, s / 4};
    } else {
        const int i = t[0][0] > t[1][1] && t[0][0] > t[2][2] ? 0
                      : t[1][1] > t[2][2]                    ? 1
                                                             : 2,
                  j = (i + 1) % 3, k = (i + 2) % 3;
        const float s = std::sqrt(std::max(1 + t[i][i] - t[j][j] - t[k][k], 1e-12f)) * 2;
        q[size_t(i)] = s / 4;
        q[size_t(j)] = (t[j][i] + t[i][j]) / s;
        q[size_t(k)] = (t[k][i] + t[i][k]) / s;
        q[3] = (t[k][j] - t[j][k]) / s;
    }
    out.turn = Unit(q);
}

std::vector<uint8_t> ReadFile(const fs::path& file) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const std::streamoff size = in.tellg();
    if (size <= 0 || size_t(size) > kMostBytes) return {};
    std::vector<uint8_t> out(size_t(size), uint8_t(0));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(out.data()), size);
    return in ? out : std::vector<uint8_t>{};
}

// a file that the model names, which has to lie beside it or below
fs::path Beside(const fs::path& file, const char* uri) {
    std::string name = uri;
    cgltf_decode_uri(name.data());
    name.resize(std::strlen(name.c_str()));
    const fs::path rel = paths::From(name).lexically_normal();
    if (rel.empty() || rel.has_root_path() || *rel.begin() == L"..") return {};
    return file.parent_path() / rel;
}

struct Data {
    cgltf_data* d = nullptr;
    ~Data() { cgltf_free(d); }
};

Picture Decode(const uint8_t* bytes, size_t size) {
    Picture out;
    int w = 0, h = 0, n = 0;
    if (!stbi_info_from_memory(bytes, int(size), &w, &h, &n) || w > kMostSide || h > kMostSide) return out;
    uint8_t* px = stbi_load_from_memory(bytes, int(size), &w, &h, &n, 4);
    if (!px) return out;
    out.w = uint32_t(w), out.h = uint32_t(h);
    out.rgba.assign(px, px + size_t(w) * size_t(h) * 4);
    stbi_image_free(px);
    return out;
}

Picture ReadPicture(const fs::path& file, const cgltf_image& image) {
    if (image.buffer_view) {
        const uint8_t* bytes = cgltf_buffer_view_data(image.buffer_view);
        return bytes ? Decode(bytes, image.buffer_view->size) : Picture{};
    }
    if (!image.uri) return {};
    if (!std::strncmp(image.uri, "data:", 5)) {
        const char* comma = std::strchr(image.uri, ',');
        if (!comma) return {};
        const std::string_view letters = comma + 1;
        size_t size = letters.size() / 4 * 3;
        if (letters.ends_with("=="))
            size -= 2;
        else if (letters.ends_with('='))
            size -= 1;
        void* bytes = nullptr;
        cgltf_options options{};
        if (cgltf_load_buffer_base64(&options, size, comma + 1, &bytes) != cgltf_result_success) return {};
        Picture out = Decode(static_cast<const uint8_t*>(bytes), size);
        std::free(bytes);
        return out;
    }
    const fs::path from = Beside(file, image.uri);
    const std::vector<uint8_t> bytes = from.empty() ? std::vector<uint8_t>{} : ReadFile(from);
    return bytes.empty() ? Picture{} : Decode(bytes.data(), bytes.size());
}

// glTF's colours count light, the game's and the pictures' what a screen is told
float Shown(float light) { return std::pow(std::max(light, 0.0f), 1 / 2.2f); }

uint32_t Argb(const float c[4]) {
    const auto byte = [](float f) { return uint32_t(std::clamp(f, 0.0f, 1.0f) * 255 + 0.5f); };
    return byte(c[3]) << 24 | byte(c[0]) << 16 | byte(c[1]) << 8 | byte(c[2]);
}

const cgltf_accessor* Find(const cgltf_primitive& p, cgltf_attribute_type type) {
    for (size_t i = 0; i < p.attributes_count; i++)
        if (p.attributes[i].type == type && p.attributes[i].index == 0) return p.attributes[i].data;
    return nullptr;
}

// corners without a normal get that of their triangles, by their size
void MakeNormals(Part& part) {
    for (Vertex& v : part.vertices) v.normal = {};
    for (size_t i = 0; i + 2 < part.indices.size(); i += 3) {
        Vertex* c[3];
        for (size_t k = 0; k < 3; k++) c[k] = &part.vertices[part.indices[i + k]];
        Vec3 a, b;
        for (size_t k = 0; k < 3; k++) a[k] = c[1]->place[k] - c[0]->place[k], b[k] = c[2]->place[k] - c[0]->place[k];
        const Vec3 n{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        for (Vertex* v : c)
            for (size_t k = 0; k < 3; k++) v->normal[k] += n[k];
    }
    for (Vertex& v : part.vertices) v.normal = Unit(v.normal);
}

// one with too many corners as several
void Cut(Part&& whole, std::vector<Part>& out) {
    if (whole.vertices.size() <= kMostCorners) {
        out.push_back(std::move(whole));
        return;
    }
    std::unordered_map<uint32_t, uint32_t> moved;
    Part part;
    const auto begin = [&] {
        part = {};
        part.material = whole.material, part.node = whole.node, part.skin = whole.skin;
        moved.clear();
    };
    begin();
    for (size_t i = 0; i + 2 < whole.indices.size(); i += 3) {
        if (part.vertices.size() + 3 > kMostCorners) {
            out.push_back(std::move(part));
            begin();
        }
        for (size_t k = 0; k < 3; k++) {
            const uint32_t from = whole.indices[i + k];
            const auto [it, fresh] = moved.try_emplace(from, uint32_t(part.vertices.size()));
            if (fresh) {
                part.vertices.push_back(whole.vertices[from]);
                if (!whole.holds.empty()) part.holds.push_back(whole.holds[from]);
            }
            part.indices.push_back(it->second);
        }
    }
    if (!part.indices.empty()) out.push_back(std::move(part));
}

bool ReadPart(const cgltf_data& d, const cgltf_primitive& p, Part& out) {
    const cgltf_accessor* places = Find(p, cgltf_attribute_type_position);
    if (p.type != cgltf_primitive_type_triangles || !places || places->type != cgltf_type_vec3 ||
        p.has_draco_mesh_compression)
        return false;
    const cgltf_accessor *normals = Find(p, cgltf_attribute_type_normal), *uvs = Find(p, cgltf_attribute_type_texcoord),
                         *colours = Find(p, cgltf_attribute_type_color), *bones = Find(p, cgltf_attribute_type_joints),
                         *shares = Find(p, cgltf_attribute_type_weights);
    const size_t count = places->count;
    out.vertices.resize(count);
    for (size_t i = 0; i < count; i++) {
        Vertex& v = out.vertices[i];
        float colour[4] = {1, 1, 1, 1};
        v = {};
        cgltf_accessor_read_float(places, i, v.place.data(), 3);
        if (normals) cgltf_accessor_read_float(normals, i, v.normal.data(), 3);
        if (uvs) cgltf_accessor_read_float(uvs, i, v.uv, 2);
        if (colours) cgltf_accessor_read_float(colours, i, colour, 4);
        for (size_t k = 0; k < 3; k++) colour[k] = Shown(colour[k]);
        v.colour = Argb(colour);
        for (float f : v.place)
            if (!std::isfinite(f)) return false;
    }
    if (p.indices) {
        out.indices.resize(p.indices->count);
        for (size_t i = 0; i < p.indices->count; i++) {
            out.indices[i] = uint32_t(cgltf_accessor_read_index(p.indices, i));
            if (out.indices[i] >= count) return false;
        }
    } else {
        out.indices.resize(count);
        for (size_t i = 0; i < count; i++) out.indices[i] = uint32_t(i);
    }
    out.indices.resize(out.indices.size() / 3 * 3);
    if (!normals) MakeNormals(out);
    if (bones && shares) {
        out.holds.resize(count);
        for (size_t i = 0; i < count; i++) {
            cgltf_uint four[4] = {};
            Hold& hold = out.holds[i];
            cgltf_accessor_read_uint(bones, i, four, 4);
            cgltf_accessor_read_float(shares, i, hold.shares.data(), 4);
            const float all = hold.shares[0] + hold.shares[1] + hold.shares[2] + hold.shares[3];
            if (!(all > 1e-6f)) hold.shares = {1, 0, 0, 0};
            for (size_t k = 0; k < 4; k++) {
                hold.bones[k] = uint16_t(four[k]);
                if (all > 1e-6f) hold.shares[k] /= all;
            }
        }
    }
    if (p.material) out.material = int(p.material - d.materials);
    return !out.indices.empty();
}

int PictureOf(const cgltf_data& d, const cgltf_texture_view& view) {
    return view.texture && view.texture->image ? int(view.texture->image - d.images) : -1;
}

Material ReadMaterial(const cgltf_data& d, const cgltf_material& m) {
    Material out;
    if (m.has_pbr_metallic_roughness) {
        std::copy_n(m.pbr_metallic_roughness.base_color_factor, 4, out.colour.begin());
        out.picture = PictureOf(d, m.pbr_metallic_roughness.base_color_texture);
        out.shine = 1 - std::clamp(m.pbr_metallic_roughness.roughness_factor, 0.0f, 1.0f);
        out.metal = std::clamp(m.pbr_metallic_roughness.metallic_factor, 0.0f, 1.0f);
        // a picture tells them from place to place, which is not read: what it stands for is mostly rough
        if (m.pbr_metallic_roughness.metallic_roughness_texture.texture) out.shine = 0.3f, out.metal = 0;
    } else if (m.has_pbr_specular_glossiness) {
        std::copy_n(m.pbr_specular_glossiness.diffuse_factor, 4, out.colour.begin());
        out.picture = PictureOf(d, m.pbr_specular_glossiness.diffuse_texture);
    }
    for (size_t i = 0; i < 3; i++) out.colour[i] = Shown(out.colour[i]);
    out.glow_picture = PictureOf(d, m.emissive_texture);
    const float strength = m.has_emissive_strength ? m.emissive_strength.emissive_strength : 1;
    for (size_t i = 0; i < 3; i++) out.glow[i] = m.emissive_factor[i] * strength;
    out.blends = m.alpha_mode == cgltf_alpha_mode_blend;
    if (m.alpha_mode == cgltf_alpha_mode_mask) out.cutoff = std::max(m.alpha_cutoff, 1.0f / 255);
    out.two_sided = m.double_sided;
    return out;
}

// of a channel at a time, `size` numbers
void Sample(const Channel& c, size_t size, float at, float* out) {
    const size_t count = c.times.size(), step = c.way == Channel::kCurve ? size * 3 : size;
    const size_t value = c.way == Channel::kCurve ? size : 0;
    const size_t next = size_t(std::ranges::upper_bound(c.times, at) - c.times.begin());
    if (next == 0 || next == count || c.way == Channel::kStep) {
        const size_t key = next == 0 ? 0 : next - 1;
        std::copy_n(&c.values[key * step + value], size, out);
        return;
    }
    const size_t key = next - 1;
    const float long_ = c.times[next] - c.times[key], t = long_ > 0 ? (at - c.times[key]) / long_ : 0;
    const float *a = &c.values[key * step + value], *b = &c.values[next * step + value];
    if (c.way == Channel::kCurve) {
        const float *leaves = a + size, *comes = b - size;
        const float t2 = t * t, t3 = t2 * t;
        for (size_t i = 0; i < size; i++)
            out[i] = (2 * t3 - 3 * t2 + 1) * a[i] + long_ * (t3 - 2 * t2 + t) * leaves[i] + (3 * t2 - 2 * t3) * b[i] +
                     long_ * (t3 - t2) * comes[i];
    } else if (size == 4) {
        const Quat q = Mix(Quat{a[0], a[1], a[2], a[3]}, Quat{b[0], b[1], b[2], b[3]}, t);
        std::ranges::copy(q, out);
    } else {
        for (size_t i = 0; i < size; i++) out[i] = a[i] + (b[i] - a[i]) * t;
    }
}

void Play(const Model& model, const Playing& p, std::vector<Node>& nodes) {
    if (p.clip < 0 || size_t(p.clip) >= model.clips.size()) return;
    for (const Channel& c : model.clips[size_t(p.clip)].channels) {
        Node& n = nodes[size_t(c.node)];
        if (c.what == Channel::kTurn) {
            Sample(c, 4, p.at, n.turn.data());
            n.turn = Unit(n.turn);
        } else {
            Sample(c, 3, p.at, c.what == Channel::kMove ? n.move.data() : n.size.data());
        }
    }
}

}  // namespace

Matrix operator*(const Matrix& a, const Matrix& b) {
    Matrix out;
    for (size_t r = 0; r < 3; r++)
        for (size_t c = 0; c < 4; c++)
            out.rows[r][c] = a.rows[r][0] * b.rows[0][c] + a.rows[r][1] * b.rows[1][c] + a.rows[r][2] * b.rows[2][c] +
                             (c == 3 ? a.rows[r][3] : 0);
    return out;
}

Vec3 Turn(const Matrix& m, const Vec3& v) {
    Vec3 out;
    for (size_t r = 0; r < 3; r++) out[r] = m.rows[r][0] * v[0] + m.rows[r][1] * v[1] + m.rows[r][2] * v[2];
    return out;
}

Vec3 Apply(const Matrix& m, const Vec3& v) {
    const Vec3 t = Turn(m, v);
    return {t[0] + m.rows[0][3], t[1] + m.rows[1][3], t[2] + m.rows[2][3]};
}

int Model::ClipNamed(const std::string& name) const {
    for (size_t i = 0; i < clips.size(); i++)
        if (clips[i].name == name) return int(i);
    return -1;
}

int Model::NodeNamed(const std::string& name) const {
    for (size_t i = 0; i < nodes.size(); i++)
        if (nodes[i].name == name) return int(i);
    return -1;
}

std::shared_ptr<const Model> Load(const fs::path& file, std::string& why) {
    const std::vector<uint8_t> bytes = ReadFile(file);
    if (bytes.empty()) return why = "there is no such file, or it is over 512 MB", nullptr;
    Data data;
    cgltf_options options{};
    if (cgltf_parse(&options, bytes.data(), bytes.size(), &data.d) != cgltf_result_success)
        return why = "it is no glTF 2.0 file (.glb or .gltf)", nullptr;
    cgltf_data& d = *data.d;
    // the files it names are read here, for cgltf would follow a path to anywhere
    std::vector<std::vector<uint8_t>> beside(d.buffers_count);
    for (size_t i = 0; i < d.buffers_count; i++) {
        cgltf_buffer& b = d.buffers[i];
        if (!b.uri || !std::strncmp(b.uri, "data:", 5)) continue;
        const fs::path from = Beside(file, b.uri);
        if (!from.empty()) beside[i] = ReadFile(from);
        if (beside[i].size() < b.size) return why = "its file " + std::string(b.uri) + " is not beside it", nullptr;
        b.data = beside[i].data();
        b.data_free_method = cgltf_data_free_method_none;
    }
    if (cgltf_load_buffers(&options, &d, nullptr) != cgltf_result_success || cgltf_validate(&d) != cgltf_result_success)
        return why = "it is damaged", nullptr;
    for (size_t i = 0; i < d.extensions_required_count; i++) {
        const std::string name = d.extensions_required[i];
        if (name.find("draco") != std::string::npos || name.find("meshopt") != std::string::npos ||
            name.find("basisu") != std::string::npos)
            return why = "it is compressed (" + name + "): export it without compression", nullptr;
    }

    auto out = std::make_shared<Model>();
    for (size_t i = 0; i < d.images_count; i++) out->pictures.push_back(ReadPicture(file, d.images[i]));
    for (size_t i = 0; i < d.materials_count; i++) out->materials.push_back(ReadMaterial(d, d.materials[i]));
    for (Material& m : out->materials)
        for (int* picture : {&m.picture, &m.glow_picture})
            if (*picture >= 0 && out->pictures[size_t(*picture)].rgba.empty()) *picture = -1;

    // the nodes of the scene shown, each after its parent
    std::vector<int> number(d.nodes_count, -1);
    std::vector<const cgltf_node*> order;
    const cgltf_scene* scene = d.scene ? d.scene : d.scenes_count ? d.scenes : nullptr;
    if (scene) {
        order.assign(scene->nodes, scene->nodes + scene->nodes_count);
    } else {
        for (size_t i = 0; i < d.nodes_count; i++)
            if (!d.nodes[i].parent) order.push_back(&d.nodes[i]);
    }
    for (size_t i = 0; i < order.size() && order.size() <= d.nodes_count; i++) {
        const cgltf_node& n = *order[i];
        Node node{.parent = n.parent ? number[size_t(n.parent - d.nodes)] : -1, .name = n.name ? n.name : ""};
        if (n.has_matrix) {
            TakeApart(n.matrix, node);
        } else {
            if (n.has_translation) std::copy_n(n.translation, 3, node.move.begin());
            if (n.has_rotation) std::copy_n(n.rotation, 4, node.turn.begin());
            if (n.has_scale) std::copy_n(n.scale, 3, node.size.begin());
            node.turn = Unit(node.turn);
        }
        number[size_t(&n - d.nodes)] = int(out->nodes.size());
        out->nodes.push_back(std::move(node));
        order.insert(order.end(), n.children, n.children + n.children_count);
    }
    for (size_t i = 0; i < d.skins_count; i++) {
        const cgltf_skin& s = d.skins[i];
        Skin skin;
        for (size_t k = 0; k < s.joints_count; k++) {
            skin.nodes.push_back(number[size_t(s.joints[k] - d.nodes)]);
            float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            if (s.inverse_bind_matrices) cgltf_accessor_read_float(s.inverse_bind_matrices, k, m, 16);
            Matrix from;
            for (size_t r = 0; r < 3; r++)
                for (size_t c = 0; c < 4; c++) from.rows[r][c] = m[c * 4 + r];
            skin.from.push_back(from);
        }
        out->skins.push_back(std::move(skin));
    }
    size_t corners = 0;
    for (const cgltf_node* n : order) {
        if (!n->mesh) continue;
        for (size_t i = 0; i < n->mesh->primitives_count; i++) {
            Part part;
            if (!ReadPart(d, n->mesh->primitives[i], part)) continue;
            part.node = number[size_t(n - d.nodes)];
            part.skin = n->skin && !part.holds.empty() ? int(n->skin - d.skins) : -1;
            if (part.skin < 0) part.holds.clear();
            if (part.skin >= 0) {
                const size_t bones = out->skins[size_t(part.skin)].nodes.size();
                for (Hold& hold : part.holds)
                    for (size_t k = 0; k < 4; k++)
                        if (hold.bones[k] >= bones) hold.bones[k] = 0;
            }
            corners += part.indices.size();
            if (corners / 3 > kMostTriangles) return why = "it has over two million triangles", nullptr;
            Cut(std::move(part), out->parts);
        }
    }
    if (out->parts.empty()) return why = "it has no triangles", nullptr;
    out->triangles = uint32_t(corners / 3);
    for (size_t i = 0; i < d.animations_count; i++) {
        const cgltf_animation& a = d.animations[i];
        Clip clip{.name = a.name ? a.name : ""};
        for (size_t k = 0; k < a.channels_count; k++) {
            const cgltf_animation_channel& c = a.channels[k];
            if (!c.target_node || number[size_t(c.target_node - d.nodes)] < 0 || !c.sampler->input->count) continue;
            Channel channel{.node = number[size_t(c.target_node - d.nodes)]};
            if (c.target_path == cgltf_animation_path_type_translation)
                channel.what = Channel::kMove;
            else if (c.target_path == cgltf_animation_path_type_rotation)
                channel.what = Channel::kTurn;
            else if (c.target_path == cgltf_animation_path_type_scale)
                channel.what = Channel::kSize;
            else
                continue;
            channel.way = c.sampler->interpolation == cgltf_interpolation_type_step           ? Channel::kStep
                          : c.sampler->interpolation == cgltf_interpolation_type_cubic_spline ? Channel::kCurve
                                                                                              : Channel::kLinear;
            const size_t size = channel.what == Channel::kTurn ? 4 : 3, times = c.sampler->input->count;
            const size_t values = times * size * (channel.way == Channel::kCurve ? 3 : 1);
            if (c.sampler->output->count * cgltf_num_components(c.sampler->output->type) != values) continue;
            channel.times.resize(times);
            channel.values.resize(values);
            cgltf_accessor_unpack_floats(c.sampler->input, channel.times.data(), times);
            cgltf_accessor_unpack_floats(c.sampler->output, channel.values.data(), values);
            clip.length = std::max(clip.length, channel.times.back());
            clip.channels.push_back(std::move(channel));
        }
        out->clips.push_back(std::move(clip));
    }

    const std::vector<Matrix> nodes = Pose(*out, {}, {}, 0);
    std::vector<Vertex> bent;
    out->low = {1e9f, 1e9f, 1e9f}, out->high = {-1e9f, -1e9f, -1e9f};
    for (const Part& part : out->parts) {
        if (part.skin >= 0) Bend(*out, part, nodes, bent);
        for (const Vertex& v : part.skin >= 0 ? bent : part.vertices) {
            const Vec3 at = part.skin >= 0 ? v.place : Apply(nodes[size_t(part.node)], v.place);
            for (size_t k = 0; k < 3; k++)
                out->low[k] = std::min(out->low[k], at[k]), out->high[k] = std::max(out->high[k], at[k]);
        }
    }
    return out;
}

std::vector<Matrix> Pose(const Model& model, const Playing& clip, const Playing& next, float share) {
    std::vector<Node> nodes = model.nodes;
    Play(model, clip, nodes);
    if (share > 0 && next.clip >= 0) {
        std::vector<Node> to = model.nodes;
        Play(model, next, to);
        for (size_t i = 0; i < nodes.size(); i++) {
            nodes[i].move = Mix(nodes[i].move, to[i].move, share);
            nodes[i].turn = Mix(nodes[i].turn, to[i].turn, share);
            nodes[i].size = Mix(nodes[i].size, to[i].size, share);
        }
    }
    std::vector<Matrix> out(nodes.size());
    for (size_t i = 0; i < nodes.size(); i++) {
        out[i] = Of(nodes[i].move, nodes[i].turn, nodes[i].size);
        if (nodes[i].parent >= 0) out[i] = out[size_t(nodes[i].parent)] * out[i];
    }
    return out;
}

void Bend(const Model& model, const Part& part, const std::vector<Matrix>& nodes, std::vector<Vertex>& out) {
    const Skin& skin = model.skins[size_t(part.skin)];
    static thread_local std::vector<Matrix> bones;
    bones.resize(skin.nodes.size());
    for (size_t i = 0; i < bones.size(); i++)
        bones[i] = skin.nodes[i] < 0 ? skin.from[i] : nodes[size_t(skin.nodes[i])] * skin.from[i];
    out.resize(part.vertices.size());
    for (size_t i = 0; i < out.size(); i++) {
        const Hold& hold = part.holds[i];
        Matrix m;
        std::memset(&m, 0, sizeof(m));
        for (size_t k = 0; k < 4; k++) {
            if (hold.shares[k] == 0) continue;
            const float* from = &bones[hold.bones[k]].rows[0][0];
            float* to = &m.rows[0][0];
            for (size_t n = 0; n < 12; n++) to[n] += from[n] * hold.shares[k];
        }
        out[i] = part.vertices[i];
        out[i].place = Apply(m, part.vertices[i].place);
        out[i].normal = Unit(Turn(m, part.vertices[i].normal));
    }
}

}  // namespace model
