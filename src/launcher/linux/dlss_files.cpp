#include "launcher/dlss_files.h"

#ifdef MC3_DLSS

#include <array>
#include <bit>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "common/library.h"
#include "core/log.h"
#include "upscale/dlss.h"
#include "upscale/dlss_pictures.h"

namespace launcher::dlss_files {

namespace {

// FIPS 180-4, of a whole file
std::string Sha256(const std::filesystem::path& file) {
    constexpr uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    std::array<uint32_t, 8> h = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    const auto block = [&](const uint8_t* p) {
        uint32_t w[64];
        for (int i = 0; i < 16; i++)
            w[i] = uint32_t(p[i * 4]) << 24 | uint32_t(p[i * 4 + 1]) << 16 | uint32_t(p[i * 4 + 2]) << 8 | p[i * 4 + 3];
        for (int i = 16; i < 64; i++)
            w[i] = w[i - 16] + w[i - 7] + (std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ w[i - 15] >> 3) +
                   (std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ w[i - 2] >> 10);
        auto v = h;
        for (int i = 0; i < 64; i++) {
            const uint32_t a = v[0], e = v[4];
            const uint32_t one = v[7] + (std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25)) +
                                 ((e & v[5]) ^ (~e & v[6])) + k[i] + w[i];
            const uint32_t two =
                (std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22)) + ((a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]));
            v = {one + two, a, v[1], v[2], v[3] + one, e, v[5], v[6]};
        }
        for (int i = 0; i < 8; i++) h[i] += v[i];
    };
    std::ifstream in(file, std::ios::binary);
    std::vector<uint8_t> data(1 << 20);
    uint64_t all = 0;
    for (;;) {
        in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size()));
        const size_t got = size_t(in.gcount()), whole = got / 64 * 64;
        all += got;
        for (size_t i = 0; i < whole; i += 64) block(&data[i]);
        if (got == data.size()) continue;
        uint8_t last[128] = {};  // what is left, a bit, and the length in bits at the end of a block
        const size_t left = got - whole, size = left < 56 ? 64 : 128;
        std::memcpy(last, &data[whole], left);
        last[left] = 0x80;
        for (int i = 0; i < 8; i++) last[size - 1 - i] = uint8_t(all * 8 >> (i * 8));
        for (size_t i = 0; i < size; i += 64) block(&last[i]);
        break;
    }
    std::string hex;
    for (uint32_t part : h)
        for (int i = 28; i >= 0; i -= 4) hex += "0123456789abcdef"[part >> i & 15];
    return hex;
}

bool Get(const char* name, const char* sha256, Work& work) {
    const std::filesystem::path to = library::Folder() / name, part = to.string() + ".part";
    work.done = work.whole = 0;
    work.phase = download::Phase::Loading;
    bool ok = https::Download(std::string("https://github.com/NVIDIA/DLSS/raw/v310.9.16/lib/Linux_x86_64/rel/") + name,
                              "launcher", part, work);
    std::error_code ec;
    if (ok) {
        work.phase = download::Phase::Checking;
        ok = Sha256(part) == sha256;
        if (!ok) LOGR("launcher: DLSS, not the file expected");
    }
    if (ok) std::filesystem::rename(part, to, ec);
    if (!ok || ec) std::filesystem::remove(part, ec);
    return ok && std::filesystem::exists(to, ec);
}

}  // namespace

bool GetEnlarging(Work& work) {
    return Get(dlss::kLibrary, "30982c937afed85c96b8d313323de9a650a2eec6de1bb0f714b21750f4ce98f6", work);
}

bool FramesThere() { return dlss_pictures::Installed(); }

bool GetFrames(Work& work) {
    return Get(dlss_pictures::kLibrary, "574839cae01c835de4d5845c36ca9cf75361f8160bd52397142c36a24e29e6f7", work);
}

}  // namespace launcher::dlss_files

#endif
