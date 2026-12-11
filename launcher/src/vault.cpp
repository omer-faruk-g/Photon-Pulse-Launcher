// vault.cpp — bkz. vault.h
#include "vault.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace hl {
namespace {

constexpr char kMagic[4] = {'P', 'P', 'L', 'V'};
constexpr std::uint8_t kVersion = 1;

std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}
void put_le32(std::uint8_t* p, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = std::uint8_t(v >> (8 * i));
}
std::uint32_t rotl(std::uint32_t x, int c) { return (x << c) | (x >> (32 - c)); }

void chacha_block(const std::uint8_t key[32], std::uint32_t counter, const std::uint8_t nonce[12], std::uint8_t out[64]) {
    std::uint32_t s[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574};
    for (int i = 0; i < 8; ++i) s[4 + i] = le32(key + 4 * i);
    s[12] = counter;
    for (int i = 0; i < 3; ++i) s[13 + i] = le32(nonce + 4 * i);
    std::uint32_t x[16];
    std::memcpy(x, s, sizeof(x));
    auto qr = [&](int a, int b, int c, int d) {
        x[a] += x[b], x[d] = rotl(x[d] ^ x[a], 16);
        x[c] += x[d], x[b] = rotl(x[b] ^ x[c], 12);
        x[a] += x[b], x[d] = rotl(x[d] ^ x[a], 8);
        x[c] += x[d], x[b] = rotl(x[b] ^ x[c], 7);
    };
    for (int i = 0; i < 10; ++i) {
        qr(0, 4, 8, 12), qr(1, 5, 9, 13), qr(2, 6, 10, 14), qr(3, 7, 11, 15);
        qr(0, 5, 10, 15), qr(1, 6, 11, 12), qr(2, 7, 8, 13), qr(3, 4, 9, 14);
    }
    for (int i = 0; i < 16; ++i) put_le32(out + 4 * i, x[i] + s[i]);
}

void chacha_xor(const std::uint8_t key[32], std::uint32_t counter, const std::uint8_t nonce[12], const std::uint8_t* in,
                std::size_t n, std::uint8_t* out) {
    std::uint8_t ks[64];
    for (std::size_t off = 0; off < n; off += 64, ++counter) {
        chacha_block(key, counter, nonce, ks);
        const std::size_t m = n - off < 64 ? n - off : 64;
        for (std::size_t i = 0; i < m; ++i) out[off + i] = in[off + i] ^ ks[i];
    }
}

// Poly1305 (26 bit uzuvlar, poly1305-donna 32 bit düzeni).
struct Poly1305 {
    std::uint32_t r[5], h[5] = {0, 0, 0, 0, 0}, pad[4];
    explicit Poly1305(const std::uint8_t key[32]) {
        r[0] = le32(key) & 0x3ffffff;
        r[1] = (le32(key + 3) >> 2) & 0x3ffff03;
        r[2] = (le32(key + 6) >> 4) & 0x3ffc0ff;
        r[3] = (le32(key + 9) >> 6) & 0x3f03fff;
        r[4] = (le32(key + 12) >> 8) & 0x00fffff;
        for (int i = 0; i < 4; ++i) pad[i] = le32(key + 16 + 4 * i);
    }
    void block(const std::uint8_t* m, std::uint32_t hibit) {
        const std::uint32_t s1 = r[1] * 5, s2 = r[2] * 5, s3 = r[3] * 5, s4 = r[4] * 5;
        h[0] += le32(m) & 0x3ffffff;
        h[1] += (le32(m + 3) >> 2) & 0x3ffffff;
        h[2] += (le32(m + 6) >> 4) & 0x3ffffff;
        h[3] += (le32(m + 9) >> 6) & 0x3ffffff;
        h[4] += (le32(m + 12) >> 8) | hibit;
        using u64 = std::uint64_t;
        const u64 d0 = u64(h[0]) * r[0] + u64(h[1]) * s4 + u64(h[2]) * s3 + u64(h[3]) * s2 + u64(h[4]) * s1;
        u64 d1 = u64(h[0]) * r[1] + u64(h[1]) * r[0] + u64(h[2]) * s4 + u64(h[3]) * s3 + u64(h[4]) * s2;
        u64 d2 = u64(h[0]) * r[2] + u64(h[1]) * r[1] + u64(h[2]) * r[0] + u64(h[3]) * s4 + u64(h[4]) * s3;
        u64 d3 = u64(h[0]) * r[3] + u64(h[1]) * r[2] + u64(h[2]) * r[1] + u64(h[3]) * r[0] + u64(h[4]) * s4;
        u64 d4 = u64(h[0]) * r[4] + u64(h[1]) * r[3] + u64(h[2]) * r[2] + u64(h[3]) * r[1] + u64(h[4]) * r[0];
        std::uint32_t c = std::uint32_t(d0 >> 26);
        h[0] = std::uint32_t(d0) & 0x3ffffff;
        d1 += c, c = std::uint32_t(d1 >> 26), h[1] = std::uint32_t(d1) & 0x3ffffff;
        d2 += c, c = std::uint32_t(d2 >> 26), h[2] = std::uint32_t(d2) & 0x3ffffff;
        d3 += c, c = std::uint32_t(d3 >> 26), h[3] = std::uint32_t(d3) & 0x3ffffff;
        d4 += c, c = std::uint32_t(d4 >> 26), h[4] = std::uint32_t(d4) & 0x3ffffff;
        h[0] += c * 5, c = h[0] >> 26, h[0] &= 0x3ffffff, h[1] += c;
    }
    // 16'nın katına sıfırla doldurulmuş veri (AEAD düzeni).
    void padded(const std::uint8_t* p, std::size_t n) {
        for (; n >= 16; p += 16, n -= 16) block(p, 1u << 24);
        if (n) {
            std::uint8_t b[16] = {0};
            std::memcpy(b, p, n);
            block(b, 1u << 24);
        }
    }
    void finish(std::uint8_t tag[16]) {
        std::uint32_t c = h[1] >> 26;
        h[1] &= 0x3ffffff;
        h[2] += c, c = h[2] >> 26, h[2] &= 0x3ffffff;
        h[3] += c, c = h[3] >> 26, h[3] &= 0x3ffffff;
        h[4] += c, c = h[4] >> 26, h[4] &= 0x3ffffff;
        h[0] += c * 5, c = h[0] >> 26, h[0] &= 0x3ffffff;
        h[1] += c;
        std::uint32_t g[5];
        g[0] = h[0] + 5, c = g[0] >> 26, g[0] &= 0x3ffffff;
        g[1] = h[1] + c, c = g[1] >> 26, g[1] &= 0x3ffffff;
        g[2] = h[2] + c, c = g[2] >> 26, g[2] &= 0x3ffffff;
        g[3] = h[3] + c, c = g[3] >> 26, g[3] &= 0x3ffffff;
        g[4] = h[4] + c - (1u << 26);
        const std::uint32_t mask = (g[4] >> 31) - 1;  // g >= p ise tümü 1
        for (int i = 0; i < 5; ++i) h[i] = (h[i] & ~mask) | (g[i] & mask);
        const std::uint32_t w0 = h[0] | (h[1] << 26), w1 = (h[1] >> 6) | (h[2] << 20), w2 = (h[2] >> 12) | (h[3] << 14),
                            w3 = (h[3] >> 18) | (h[4] << 8);
        std::uint64_t f = std::uint64_t(w0) + pad[0];
        put_le32(tag, std::uint32_t(f));
        f = std::uint64_t(w1) + pad[1] + (f >> 32);
        put_le32(tag + 4, std::uint32_t(f));
        f = std::uint64_t(w2) + pad[2] + (f >> 32);
        put_le32(tag + 8, std::uint32_t(f));
        f = std::uint64_t(w3) + pad[3] + (f >> 32);
        put_le32(tag + 12, std::uint32_t(f));
    }
};

void aead_tag(const std::uint8_t key[32], const std::uint8_t nonce[12], const std::uint8_t* aad, std::size_t aadLen,
              const std::uint8_t* ct, std::size_t n, std::uint8_t tag[16]) {
    std::uint8_t block0[64];
    chacha_block(key, 0, nonce, block0);
    Poly1305 p(block0);
    p.padded(aad, aadLen);
    p.padded(ct, n);
    std::uint8_t lens[16];
    for (int i = 0; i < 8; ++i) lens[i] = std::uint8_t(std::uint64_t(aadLen) >> (8 * i));
    for (int i = 0; i < 8; ++i) lens[8 + i] = std::uint8_t(std::uint64_t(n) >> (8 * i));
    p.block(lens, 1u << 24);
    p.finish(tag);
}

#ifndef _WIN32
std::filesystem::path key_path() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    std::filesystem::path base = xdg && *xdg ? std::filesystem::path(xdg) : std::filesystem::path(home ? home : ".") / ".config";
    return base / "photonpulse" / "vault.key";
}

bool load_key(std::uint8_t key[32], bool create, std::string& err) {
    const auto p = key_path();
    std::ifstream in(p, std::ios::binary);
    if (in.read(reinterpret_cast<char*>(key), 32) && in.gcount() == 32) return true;
    if (!create) {
        err = "Anahtar dosyasi yok ya da bozuk: " + p.string();
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    if (!random_bytes(key, 32)) {
        err = "Rastgele anahtar uretilemedi";
        return false;
    }
    const int fd = ::open(p.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0 || ::write(fd, key, 32) != 32) {
        if (fd >= 0) ::close(fd);
        err = "Anahtar yazilamadi: " + p.string();
        return false;
    }
    ::close(fd);
    return true;
}
#endif

} // namespace

void chacha20_poly1305_seal(const std::uint8_t key[32], const std::uint8_t nonce[12], const std::uint8_t* aad,
                            std::size_t aadLen, const std::uint8_t* in, std::size_t n, std::uint8_t* out) {
    chacha_xor(key, 1, nonce, in, n, out);
    aead_tag(key, nonce, aad, aadLen, out, n, out + n);
}

bool chacha20_poly1305_open(const std::uint8_t key[32], const std::uint8_t nonce[12], const std::uint8_t* aad,
                            std::size_t aadLen, const std::uint8_t* in, std::size_t n, std::uint8_t* out) {
    if (n < 16) return false;
    const std::size_t m = n - 16;
    std::uint8_t tag[16];
    aead_tag(key, nonce, aad, aadLen, in, m, tag);
    std::uint8_t diff = 0;
    for (int i = 0; i < 16; ++i) diff |= tag[i] ^ in[m + i];
    if (diff) return false;
    chacha_xor(key, 1, nonce, in, m, out);
    return true;
}

bool random_bytes(std::uint8_t* out, std::size_t n) {
#ifdef _WIN32
    return BCryptGenRandom(nullptr, out, static_cast<ULONG>(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#else
    const int fd = ::open("/dev/urandom", O_RDONLY);
    if (fd < 0) return false;
    std::size_t got = 0;
    while (got < n) {
        const ssize_t r = ::read(fd, out + got, n - got);
        if (r <= 0) break;
        got += static_cast<std::size_t>(r);
    }
    ::close(fd);
    return got == n;
#endif
}

bool vault_seal(const std::string& plain, std::string& blob, std::string& err) {
    blob.assign(kMagic, 4);
    blob += static_cast<char>(kVersion);
#ifdef _WIN32
    DATA_BLOB in{static_cast<DWORD>(plain.size()), reinterpret_cast<BYTE*>(const_cast<char*>(plain.data()))}, out{};
    if (!CryptProtectData(&in, L"PhotonPulseLauncher", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        err = "CryptProtectData basarisiz (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    blob.append(reinterpret_cast<const char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return true;
#else
    std::uint8_t key[32], nonce[12];
    if (!load_key(key, true, err)) return false;
    if (!random_bytes(nonce, 12)) {
        err = "Rastgele sayi uretilemedi";
        return false;
    }
    std::vector<std::uint8_t> ct(plain.size() + 16);
    chacha20_poly1305_seal(key, nonce, reinterpret_cast<const std::uint8_t*>(kMagic), 4,
                           reinterpret_cast<const std::uint8_t*>(plain.data()), plain.size(), ct.data());
    blob.append(reinterpret_cast<const char*>(nonce), 12);
    blob.append(reinterpret_cast<const char*>(ct.data()), ct.size());
    return true;
#endif
}

bool vault_open(const std::string& blob, std::string& plain, std::string& err) {
    if (blob.size() < 5 || std::memcmp(blob.data(), kMagic, 4) != 0 || std::uint8_t(blob[4]) != kVersion) {
        err = "Tanimsiz dosya bicimi";
        return false;
    }
#ifdef _WIN32
    DATA_BLOB in{static_cast<DWORD>(blob.size() - 5), reinterpret_cast<BYTE*>(const_cast<char*>(blob.data() + 5))}, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        err = "Dosya bu Windows kullanicisi icin cozulemedi (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    plain.assign(reinterpret_cast<const char*>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return true;
#else
    if (blob.size() < 5 + 12 + 16) {
        err = "Dosya kisa";
        return false;
    }
    std::uint8_t key[32];
    if (!load_key(key, false, err)) return false;
    const auto* nonce = reinterpret_cast<const std::uint8_t*>(blob.data() + 5);
    const std::size_t n = blob.size() - 17;
    std::vector<std::uint8_t> pt(n - 16);
    if (!chacha20_poly1305_open(key, nonce, reinterpret_cast<const std::uint8_t*>(kMagic), 4,
                                reinterpret_cast<const std::uint8_t*>(blob.data() + 17), n, pt.data())) {
        err = "Dosya dogrulanamadi (bozuk ya da baska anahtar)";
        return false;
    }
    plain.assign(reinterpret_cast<const char*>(pt.data()), pt.size());
    return true;
#endif
}

bool vault_write_file(const std::filesystem::path& p, const std::string& plain, std::string& err) {
    std::string blob;
    if (!vault_seal(plain, blob, err)) return false;
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    const std::filesystem::path tmp = p.string() + ".tmp";
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        if (!o.write(blob.data(), static_cast<std::streamsize>(blob.size()))) {
            err = "Yazilamadi: " + tmp.string();
            return false;
        }
    }
    std::filesystem::rename(tmp, p, ec);
    if (ec) {
        std::filesystem::remove(p, ec);
        std::filesystem::rename(tmp, p, ec);
    }
    if (ec) {
        err = "Tasinamadi: " + p.string();
        return false;
    }
    return true;
}

bool vault_read_file(const std::filesystem::path& p, std::string& plain, std::string& err) {
    plain.clear();
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) return true;
    std::ifstream in(p, std::ios::binary);
    std::string blob((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (!in.good() && !in.eof()) {
        err = "Okunamadi: " + p.string();
        return false;
    }
    return vault_open(blob, plain, err);
}

} // namespace hl
