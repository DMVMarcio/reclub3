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

// Decode a PS2 VIF packet (one or more MSCAL batches) into Xbox vertices and a stitched triangle strip.
bool DecodeVifPacket(const uint8_t* pay, size_t pay_len, size_t start_off, size_t end_off, DecodedPacket& out) {
    if (start_off >= pay_len) return false;
    end_off = std::min(end_off, pay_len);

    std::vector<int16_t> raw_pos;
    std::vector<int16_t> raw_uv;
    std::vector<uint8_t> raw_col;
    std::vector<int8_t> raw_nrm;

    auto flush_batch = [&]() {
        const size_t n = raw_pos.size() / 3;
        if (n < 3) {
            raw_pos.clear();
            raw_uv.clear();
            raw_col.clear();
            raw_nrm.clear();
            return;
        }
        const uint16_t base_idx = uint16_t(out.verts.size());
        for (size_t i = 0; i < n; ++i) {
            XboxVertex v{};
            v.x = float(raw_pos[i * 3 + 0]) / 8192.0f;
            v.y = float(raw_pos[i * 3 + 1]) / 8192.0f;
            v.z = float(raw_pos[i * 3 + 2]) / 8192.0f;
            if (i * 2 + 1 < raw_uv.size()) {
                v.u = float(raw_uv[i * 2 + 0]) / 4096.0f;
                v.v = float(raw_uv[i * 2 + 1]) / 4096.0f;
            }
            if (i * 4 + 3 < raw_col.size()) {
                const uint32_t r = raw_col[i * 4 + 0];
                const uint32_t g = raw_col[i * 4 + 1];
                const uint32_t b = raw_col[i * 4 + 2];
                const uint32_t a = raw_col[i * 4 + 3];
                v.color = (a << 24) | (r << 16) | (g << 8) | b;
            } else {
                v.color = 0x00808080;
            }
            if (i * 3 + 2 < raw_nrm.size()) {
                v.normal_packed = PackNormalXbox(raw_nrm[i * 3 + 0], raw_nrm[i * 3 + 1], raw_nrm[i * 3 + 2]);
            } else {
                v.normal_packed = PackNormalXbox(0, 127, 0);
            }
            out.verts.push_back(v);
        }

        // Stitch to previous batch with degenerate triangles, preserving strip winding parity.
        if (!out.indices.empty()) {
            out.indices.push_back(out.indices.back());
            if ((out.indices.size() & 1u) != 0) out.indices.push_back(out.indices.back());
            out.indices.push_back(base_idx);
        }
        for (size_t i = 0; i < n; ++i) out.indices.push_back(uint16_t(base_idx + i));

        raw_pos.clear();
        raw_uv.clear();
        raw_col.clear();
        raw_nrm.clear();
    };

    size_t o = start_off;
    while (o + 4 <= end_off) {
        const uint32_t w = ReadU32(pay, o);
        if (w == 0xCDCDCDCDu) break;
        const uint8_t cmd = uint8_t((w >> 24) & 0x7Fu);
        const uint8_t num = uint8_t((w >> 16) & 0xFFu);

        if (cmd == 0x00 || cmd == 0x01 || cmd == 0x02 || cmd == 0x03 || cmd == 0x04 || cmd == 0x05 || cmd == 0x06 ||
            cmd == 0x07 || cmd == 0x10 || cmd == 0x11 || cmd == 0x13 || cmd == 0x15 || cmd == 0x17) {
            o += 4;
            continue;
        }
        if (cmd == 0x14) {  // MSCAL -> flush current vertex batch
            flush_batch();
            o += 4;
            continue;
        }
        if (cmd >= 0x60) {
            const uint32_t vn = (cmd >> 2) & 3u;
            const uint32_t vl = cmd & 3u;
            static constexpr uint32_t kBits[4] = {32, 16, 8, 16};
            const uint32_t comps = vn + 1;
            const uint32_t n = num ? uint32_t(num) : 256u;
            const size_t byte_len = ((comps * kBits[vl] * n) + 31u) / 32u * 4u;
            if (o + 4 + byte_len > end_off) break;

            const size_t data_off = o + 4;
            if (cmd == 0x69) {  // V3-16 positions
                raw_pos.resize(n * 3);
                for (size_t i = 0; i < n * 3; ++i) raw_pos[i] = ReadI16(pay, data_off + i * 2);
            } else if (cmd == 0x65) {  // V2-16 UVs
                raw_uv.resize(n * 2);
                for (size_t i = 0; i < n * 2; ++i) raw_uv[i] = ReadI16(pay, data_off + i * 2);
            } else if (cmd == 0x6E) {  // V4-8 colors
                raw_col.assign(pay + data_off, pay + data_off + n * 4);
            } else if (cmd == 0x6A) {  // V3-8 normals
                raw_nrm.resize(n * 3);
                for (size_t i = 0; i < n * 3; ++i) raw_nrm[i] = int8_t(pay[data_off + i]);
            }
            o += 4 + byte_len;
            continue;
        }
        o += 4;
    }
    flush_batch();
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

Report ConvertModFolder(const fs::path& mod_root) {
    Report rep;
    std::error_code ec;
    if (!fs::exists(mod_root, ec) || !fs::is_directory(mod_root, ec)) return rep;

    const fs::path cache_dir = mod_root / L".xbox_cache";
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

        const fs::path dst = cache_dir / paths::From(target_rel);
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

    if (rep.converted + rep.cached > 0) {
        rep.cache_root = cache_dir;
        if (rep.converted > 0) {
            LOGI("ps2_mesh_conv: %s -> converted %u, cached %u, failed %u", paths::Utf8(mod_root.filename()).c_str(),
                 rep.converted, rep.cached, rep.failed);
        }
    }
    return rep;
}

}  // namespace ps2_mesh_conv
