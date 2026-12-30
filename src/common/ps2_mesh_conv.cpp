#include "common/ps2_mesh_conv.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <string>

#include "common/paths.h"
#include "core/log.h"

namespace fs = std::filesystem;

namespace ps2_mesh_conv {
namespace {

constexpr uint32_t kResourceHeaderSize = 0x80;
constexpr uint32_t kModStaticVersion = 22;
constexpr uint32_t kPs2ModStaticVtable = 0x007A0F98;
constexpr uint32_t kXboxModStaticVtable = 0x005DB670;
constexpr uint32_t kXboxBaseVa = 0x829E9A00;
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
uint16_t ReadU16(const uint8_t* p, size_t off) {
    uint16_t v;
    std::memcpy(&v, p + off, 2);
    return v;
}
int16_t ReadI16(const uint8_t* p, size_t off) {
    int16_t v;
    std::memcpy(&v, p + off, 2);
    return v;
}
void WriteU32(std::vector<uint8_t>& buf, size_t off, uint32_t v) { std::memcpy(buf.data() + off, &v, 4); }
void WriteU16(std::vector<uint8_t>& buf, size_t off, uint16_t v) { std::memcpy(buf.data() + off, &v, 2); }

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
constexpr uint8_t kVifAdd = 0x05;        // STMOD: how the numbers that follow are added to the row registers
constexpr uint8_t kVifStart = 0x14;      // MSCAL: a batch is complete
constexpr uint8_t kVifMask = 0x20;       // STMASK, one word of data
constexpr uint8_t kVifRow = 0x30;        // STROW, four words
constexpr uint8_t kVifColumn = 0x31;     // STCOL, four words
constexpr uint8_t kVifUnpack = 0x60;     // and above: data, in the format of the low four bits
constexpr uint32_t kAddDifferences = 2;  // STMOD: every number is the step from the one before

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

// Decodes a VIF packet (one or more batches) into vertices and one triangle strip.
bool DecodeVifPacket(const uint8_t* pay, size_t pay_len, size_t at, size_t end, DecodedPacket& out) {
    end = std::min(end, pay_len);
    Batch batch;
    int32_t row[2] = {};
    uint32_t add = 0;

    while (at + 4 <= end) {
        const uint32_t word = ReadU32(pay, at);
        if (word == 0xCDCDCDCDu) break;
        at += 4;
        const uint8_t command = uint8_t((word >> 24) & 0x7Fu);

        if (command < kVifUnpack) {
            if (command == kVifStart) {
                AddBatch(batch, out);
                batch = Batch{};
            } else if (command == kVifAdd) {
                add = word & 3u;
            } else if (command == kVifMask) {
                at += 4;
            } else if (command == kVifRow || command == kVifColumn) {
                if (at + 16 > end) break;
                if (command == kVifRow) std::memcpy(row, pay + at, sizeof(row));
                at += 16;
            }
            continue;
        }

        static constexpr uint32_t kBits[4] = {32, 16, 8, 16};
        const uint32_t named = (word >> 16) & 0xFFu;
        const uint32_t n = named ? named : 256u;
        const uint32_t numbers = (((command >> 2) & 3u) + 1) * n;
        const size_t bytes = (numbers * kBits[command & 3u] + 31u) / 32u * 4u;
        if (at + bytes > end) break;
        const uint8_t* data = pay + at;
        at += bytes;

        // Bit 4 only says that a mask applies.
        switch (command & ~0x10u) {
            case kStep: {
                float step;
                std::memcpy(&step, data, 4);
                if (step > 0.0f && step < 1.0f) batch.step = step;
                break;
            }
            case kPositions:
                for (size_t i = 0; i < numbers; ++i) batch.positions.push_back(ReadI16(data, i * 2));
                break;
            case kNormals:
                for (size_t i = 0; i < numbers; ++i) batch.normals.push_back(int8_t(data[i]));
                break;
            case kColors:
                batch.colors.insert(batch.colors.end(), data, data + numbers);
                break;
            case kUv32:
            case kUv16:
            case kUv8:
                for (size_t i = 0; i < numbers; ++i) {
                    int32_t value = command == kUv8    ? int8_t(data[i])
                                    : command == kUv16 ? ReadI16(data, i * 2)
                                                       : int32_t(ReadU32(data, i * 4));
                    if (add) value += row[i & 1];
                    if (add == kAddDifferences) row[i & 1] = value;
                    batch.uvs.push_back(value);
                }
                break;
            default:
                break;
        }
    }
    AddBatch(batch, out);
    return !out.verts.empty() && !out.indices.empty();
}

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}

size_t Align16(size_t v) { return (v + 15u) & ~size_t(15u); }

}  // namespace

bool ConvertMeshPckToXbck(const std::vector<uint8_t>& ps2_data, std::vector<uint8_t>& xbox_out) {
    if (ps2_data.size() < kResourceHeaderSize + 0x20) return false;
    const uint32_t ps2_base = ReadU32(ps2_data.data(), 0);
    const uint32_t ver = ReadU32(ps2_data.data(), 4);
    const uint32_t cnt = ReadU32(ps2_data.data(), 8);
    const uint32_t dsz = ReadU32(ps2_data.data(), 12);
    if (ver != kModStaticVersion || cnt != 1 || kResourceHeaderSize + dsz > ps2_data.size()) return false;

    const uint8_t* pay = ps2_data.data() + kResourceHeaderSize;
    const size_t pay_len = dsz;
    const uint32_t vt = ReadU32(pay, 0x00);
    const uint32_t ps2_flags = ReadU32(pay, 0x04);
    const uint32_t num_pkts = ReadU32(pay, 0x08);
    const uint32_t p_mats = ReadU32(pay, 0x0C);
    const uint32_t p_pkts = ReadU32(pay, 0x10);
    if (vt != kPs2ModStaticVtable || num_pkts == 0 || num_pkts > 64) return false;
    if (p_mats < ps2_base || p_pkts < ps2_base) return false;

    const size_t mats_off = p_mats - ps2_base;
    const size_t pkts_off = p_pkts - ps2_base;
    if (mats_off + num_pkts * 2 > pay_len || pkts_off + num_pkts * 8 > pay_len) return false;

    std::vector<uint16_t> mat_ids(num_pkts);
    for (uint32_t i = 0; i < num_pkts; ++i) mat_ids[i] = ReadU16(pay, mats_off + i * 2);

    std::vector<XboxVertex> all_verts;
    std::vector<uint16_t> all_indices;
    struct Slice {
        uint16_t start = 0;
        uint16_t count = 0;
    };
    std::vector<Slice> slices(num_pkts);

    for (uint32_t i = 0; i < num_pkts; ++i) {
        const uint32_t pkt_ptr = ReadU32(pay, pkts_off + i * 8);
        if (pkt_ptr < ps2_base || pkt_ptr - ps2_base + 8 > pay_len) return false;
        const size_t ph_off = pkt_ptr - ps2_base;
        const uint32_t vif_ptr = ReadU32(pay, ph_off);
        const uint16_t qwords = ReadU16(pay, ph_off + 4);
        if (vif_ptr < ps2_base) return false;
        const size_t vif_off = vif_ptr - ps2_base;
        const size_t vif_end = vif_off + size_t(qwords) * 16u;

        DecodedPacket dp;
        if (!DecodeVifPacket(pay, pay_len, vif_off, vif_end, dp)) return false;
        if (all_verts.size() + dp.verts.size() > 65000) return false;

        const uint16_t vbase = uint16_t(all_verts.size());
        slices[i].start = uint16_t(all_indices.size());
        slices[i].count = uint16_t(dp.indices.size());
        for (const auto& v : dp.verts) all_verts.push_back(v);
        for (uint16_t idx : dp.indices) all_indices.push_back(uint16_t(vbase + idx));
    }

    // Layout Xbox payload:
    // +0x00: modStatic header (0x20 bytes)
    // +0x20: uint16_t mat_ids[num_pkts] (padded to 4 bytes with 0xCD)
    // +pkts_out: num_pkts * 0x18 bytes
    // +vb_hdr_off: 20-byte D3DVertexBuffer header + all_verts (28 bytes each)
    // +idx_desc_off: num_pkts * 0x0C bytes (aligned to 4)
    // +idx_data_off: uint16_t all_indices (aligned to 16)
    const size_t mat_off_out = 0x20;
    const size_t mat_bytes = ((num_pkts * 2u) + 3u) & ~size_t(3u);
    const size_t pkts_cookie_off = mat_off_out + mat_bytes;
    const size_t pkts_off_out = pkts_cookie_off + 4u;  // MSVC new[] count cookie before packet array
    const size_t vb_hdr_off = pkts_off_out + size_t(num_pkts) * 0x18u;
    const size_t vb_data_off = vb_hdr_off + 20u;
    const size_t idx_cookie_off = vb_data_off + all_verts.size() * kXboxVertexStride;
    const size_t idx_desc_off = idx_cookie_off + 4u;
    const size_t idx_data_off = Align16(idx_desc_off + size_t(num_pkts) * 0x0Cu);
    const size_t payload_size = Align16(idx_data_off + all_indices.size() * 2u);

    xbox_out.assign(kResourceHeaderSize + payload_size, 0);

    // 128-byte datResource header
    WriteU32(xbox_out, 0x00, kXboxBaseVa);
    WriteU32(xbox_out, 0x04, kModStaticVersion);
    WriteU32(xbox_out, 0x08, 1);
    WriteU32(xbox_out, 0x0C, uint32_t(payload_size));

    const size_t P = kResourceHeaderSize;
    // modStatic header
    WriteU32(xbox_out, P + 0x00, kXboxModStaticVtable);
    WriteU32(xbox_out, P + 0x04, (0x1Cu << 24) | (ps2_flags & 0x00FFFFFFu));
    WriteU32(xbox_out, P + 0x08, num_pkts);
    WriteU32(xbox_out, P + 0x0C, uint32_t(kXboxBaseVa + mat_off_out));
    WriteU32(xbox_out, P + 0x10, uint32_t(kXboxBaseVa + pkts_off_out));
    WriteU32(xbox_out, P + 0x14, 0);
    WriteU32(xbox_out, P + 0x18, uint32_t(kXboxBaseVa + vb_hdr_off));
    WriteU32(xbox_out, P + 0x1C, uint32_t(kXboxBaseVa + idx_data_off));

    // Material indices + MSVC new[] count cookie for packet array
    std::memset(xbox_out.data() + P + mat_off_out, 0xCD, mat_bytes);
    for (uint32_t i = 0; i < num_pkts; ++i) WriteU16(xbox_out, P + mat_off_out + i * 2u, mat_ids[i]);
    WriteU32(xbox_out, P + pkts_cookie_off, num_pkts);

    // Xbox packet descriptors (24 bytes each)
    for (uint32_t i = 0; i < num_pkts; ++i) {
        const size_t po = P + pkts_off_out + size_t(i) * 0x18u;
        WriteU32(xbox_out, po + 0x00, uint32_t(kXboxBaseVa + idx_desc_off + size_t(i) * 0x0Cu));
        WriteU32(xbox_out, po + 0x04, 0x00805EC1u);
        WriteU32(xbox_out, po + 0x08, 0x001C0059u);
        WriteU32(xbox_out, po + 0x0C, 0x00044A02u);
        WriteU32(xbox_out, po + 0x10, 0x00000000u);
        WriteU32(xbox_out, po + 0x14, 0xCDCD0001u);
    }

    // D3D8 D3DVertexBuffer header (20 bytes)
    WriteU32(xbox_out, P + vb_hdr_off + 0x00, 1u);
    WriteU32(xbox_out, P + vb_hdr_off + 0x04, uint32_t(kXboxBaseVa + vb_data_off) & 0x0FFFFFFFu);
    WriteU32(xbox_out, P + vb_hdr_off + 0x08, 0u);
    WriteU32(xbox_out, P + vb_hdr_off + 0x0C, 0xCDCDCDCDu);
    WriteU32(xbox_out, P + vb_hdr_off + 0x10, 0xCDCDCDCDu);

    // Vertices
    std::memcpy(xbox_out.data() + P + vb_data_off, all_verts.data(), all_verts.size() * kXboxVertexStride);
    WriteU32(xbox_out, P + idx_cookie_off, 1u);

    // Index slice descriptors (12 bytes each)
    for (uint32_t i = 0; i < num_pkts; ++i) {
        const size_t io = P + idx_desc_off + size_t(i) * 0x0Cu;
        WriteU16(xbox_out, io + 0x00, slices[i].start);
        WriteU16(xbox_out, io + 0x02, slices[i].count);
        WriteU32(xbox_out, io + 0x04, 0u);
        WriteU32(xbox_out, io + 0x08, (i + 1 < num_pkts) ? 1u : 0xCDCDCDCDu);
    }

    // Index buffer
    std::memcpy(xbox_out.data() + P + idx_data_off, all_indices.data(), all_indices.size() * 2u);
    return true;
}

Report ConvertModFolder(const fs::path& mod_root, const fs::path& to) {
    Report rep;
    std::error_code ec;
    if (!fs::exists(mod_root, ec) || !fs::is_directory(mod_root, ec)) return rep;

    for (const auto& entry : fs::recursive_directory_iterator(mod_root, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const fs::path p = entry.path();
        const std::string rel_str = paths::Utf8(p.lexically_relative(mod_root));
        if (Lower(rel_str).rfind(".xbox_cache", 0) == 0) continue;

        const std::string fname_low = Lower(paths::Utf8(p.filename()));
        if (fname_low.size() <= 9 || fname_low.substr(fname_low.size() - 9) != ".mesh.pck") continue;

        // Determine target relative path under resources/vehicle/<veh_folder>/<name>.mesh.xbck
        std::string norm = rel_str;
        std::replace(norm.begin(), norm.end(), '\\', '/');
        std::string norm_low = Lower(norm);
        std::string target_rel;
        if (const auto pos = norm_low.find("resources/"); pos != std::string::npos) {
            target_rel = norm.substr(pos);
        } else {
            // Bare vehicle folder at mod root (e.g. vp_skyline_02/vroot_bumf_...mesh.pck)
            target_rel = "resources/vehicle/" + norm;
        }
        // Replace .pck -> .xbck
        target_rel.replace(target_rel.size() - 4, 4, ".xbck");

        const fs::path dst = to / paths::From(target_rel);
        if (fs::exists(dst, ec) && fs::last_write_time(dst, ec) >= fs::last_write_time(p, ec)) {
            rep.cached++;
            continue;
        }

        std::ifstream in(p, std::ios::binary);
        std::vector<uint8_t> ps2_bytes((std::istreambuf_iterator<char>(in)), {});
        std::vector<uint8_t> xbox_bytes;
        if (ConvertMeshPckToXbck(ps2_bytes, xbox_bytes)) {
            fs::create_directories(dst.parent_path(), ec);
            std::ofstream out(dst, std::ios::binary);
            out.write(reinterpret_cast<const char*>(xbox_bytes.data()), std::streamsize(xbox_bytes.size()));
            if (out)
                rep.converted++;
            else
                rep.failed++;
        } else {
            rep.failed++;
        }
    }

    if (rep.converted + rep.failed)
        LOGR("ps2_mesh_conv: %s: %u models converted, %u already were, %u could not be",
             paths::Utf8(mod_root.filename()).c_str(), rep.converted, rep.cached, rep.failed);
    return rep;
}

}  // namespace ps2_mesh_conv
