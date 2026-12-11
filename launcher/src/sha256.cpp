// sha256.cpp — FIPS 180-4 SHA-256.
#include "sha256.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <vector>

namespace hl {
namespace {

constexpr std::uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
    0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
    0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

} // namespace

void Sha256::reset() {
    static constexpr std::uint32_t init[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                              0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::memcpy(h_, init, sizeof(h_));
    bits_ = 0, used_ = 0;
}

void Sha256::block(const std::uint8_t* p) {
    std::uint32_t w[64];
    for (int i = 0; i < 16; ++i)
        w[i] = std::uint32_t(p[4 * i]) << 24 | std::uint32_t(p[4 * i + 1]) << 16 | std::uint32_t(p[4 * i + 2]) << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; ++i) {
        const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4], f = h_[5], g = h_[6], h = h_[7];
    for (int i = 0; i < 64; ++i) {
        const std::uint32_t t1 = h + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        const std::uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
    }
    h_[0] += a, h_[1] += b, h_[2] += c, h_[3] += d, h_[4] += e, h_[5] += f, h_[6] += g, h_[7] += h;
}

void Sha256::update(const void* data, std::size_t len) {
    const auto* p = static_cast<const std::uint8_t*>(data);
    bits_ += std::uint64_t(len) * 8;
    while (len) {
        const std::size_t n = std::min(len, 64 - used_);
        std::memcpy(buf_ + used_, p, n);
        used_ += n, p += n, len -= n;
        if (used_ == 64) block(buf_), used_ = 0;
    }
}

void Sha256::digest(std::uint8_t out[32]) {
    const std::uint64_t bits = bits_;
    const std::uint8_t pad = 0x80, zero = 0;
    update(&pad, 1);
    while (used_ != 56) update(&zero, 1);
    std::uint8_t len[8];
    for (int i = 0; i < 8; ++i) len[i] = std::uint8_t(bits >> (56 - 8 * i));
    update(len, 8);
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 4; ++j) out[i * 4 + j] = std::uint8_t(h_[i] >> (24 - 8 * j));
}

std::string Sha256::hex() {
    std::uint8_t d[32];
    digest(d);
    return to_hex(d, 32);
}

std::string to_hex(const std::uint8_t* p, std::size_t n) {
    static const char* hexd = "0123456789abcdef";
    std::string o;
    for (std::size_t i = 0; i < n; ++i) o += hexd[p[i] >> 4], o += hexd[p[i] & 15];
    return o;
}

// ---- SHA-1 ----
void Sha1::reset() {
    h_[0] = 0x67452301, h_[1] = 0xEFCDAB89, h_[2] = 0x98BADCFE, h_[3] = 0x10325476, h_[4] = 0xC3D2E1F0;
    bits_ = 0, used_ = 0;
}

void Sha1::block(const std::uint8_t* p) {
    auto rotl = [](std::uint32_t x, int c) { return (x << c) | (x >> (32 - c)); };
    std::uint32_t w[80];
    for (int i = 0; i < 16; ++i)
        w[i] = (std::uint32_t(p[i * 4]) << 24) | (std::uint32_t(p[i * 4 + 1]) << 16) | (std::uint32_t(p[i * 4 + 2]) << 8) |
               p[i * 4 + 3];
    for (int i = 16; i < 80; ++i) w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    std::uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4];
    for (int i = 0; i < 80; ++i) {
        std::uint32_t f, k;
        if (i < 20) f = (b & c) | (~b & d), k = 0x5A827999;
        else if (i < 40) f = b ^ c ^ d, k = 0x6ED9EBA1;
        else if (i < 60) f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDC;
        else f = b ^ c ^ d, k = 0xCA62C1D6;
        const std::uint32_t t = rotl(a, 5) + f + e + k + w[i];
        e = d, d = c, c = rotl(b, 30), b = a, a = t;
    }
    h_[0] += a, h_[1] += b, h_[2] += c, h_[3] += d, h_[4] += e;
}

void Sha1::update(const void* data, std::size_t len) {
    const auto* p = static_cast<const std::uint8_t*>(data);
    bits_ += std::uint64_t(len) * 8;
    while (len) {
        const std::size_t n = std::min(len, 64 - used_);
        std::memcpy(buf_ + used_, p, n);
        used_ += n, p += n, len -= n;
        if (used_ == 64) block(buf_), used_ = 0;
    }
}

std::string Sha1::hex() {
    const std::uint64_t bits = bits_;
    const std::uint8_t pad = 0x80, zero = 0;
    update(&pad, 1);
    while (used_ != 56) update(&zero, 1);
    std::uint8_t len[8];
    for (int i = 0; i < 8; ++i) len[i] = std::uint8_t(bits >> (56 - 8 * i));
    update(len, 8);
    std::uint8_t d[20];
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 4; ++j) d[i * 4 + j] = std::uint8_t(h_[i] >> (24 - 8 * j));
    return to_hex(d, 20);
}

std::string sha1_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    Sha1 s;
    std::vector<char> buf(1 << 16);
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        if (in.gcount() > 0) s.update(buf.data(), static_cast<std::size_t>(in.gcount()));
    }
    return s.hex();
}

// ---- HMAC-SHA256 / PBKDF2 ----
static void hmac_sha256(const std::string& key, const std::uint8_t* msg, std::size_t n, std::uint8_t out[32]) {
    std::uint8_t k[64] = {0};
    if (key.size() > 64) {
        Sha256 s;
        s.update(key.data(), key.size());
        s.digest(k);
    } else {
        std::memcpy(k, key.data(), key.size());
    }
    std::uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; ++i) ipad[i] = k[i] ^ 0x36, opad[i] = k[i] ^ 0x5c;
    Sha256 in;
    in.update(ipad, 64);
    in.update(msg, n);
    std::uint8_t ih[32];
    in.digest(ih);
    Sha256 o;
    o.update(opad, 64);
    o.update(ih, 32);
    o.digest(out);
}

void pbkdf2_sha256(const std::string& pass, const std::string& salt, int iterations, std::uint8_t* out, std::size_t outLen) {
    for (std::uint32_t blk = 1; outLen; ++blk) {
        std::string s = salt;
        s += char(blk >> 24), s += char(blk >> 16), s += char(blk >> 8), s += char(blk);
        std::uint8_t u[32], t[32];
        hmac_sha256(pass, reinterpret_cast<const std::uint8_t*>(s.data()), s.size(), u);
        std::memcpy(t, u, 32);
        for (int i = 1; i < iterations; ++i) {
            hmac_sha256(pass, u, 32, u);
            for (int j = 0; j < 32; ++j) t[j] ^= u[j];
        }
        const std::size_t n = std::min<std::size_t>(32, outLen);
        std::memcpy(out, t, n);
        out += n, outLen -= n;
    }
}

std::string sha256_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    Sha256 s;
    std::vector<char> buf(1 << 16);
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        if (in.gcount() > 0) s.update(buf.data(), static_cast<std::size_t>(in.gcount()));
    }
    return s.hex();
}

} // namespace hl
