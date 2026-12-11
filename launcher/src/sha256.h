// sha256.h — FIPS 180-4 SHA-256 (ek bağımlılık yok). Modpack kilidi için dosya özeti.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "platform.h"

namespace hl {

class Sha256 {
public:
    Sha256() { reset(); }
    void        reset();
    void        update(const void* data, std::size_t len);
    std::string hex();  // küçük harf, 64 karakter; sonrasında reset() gerekir
    void        digest(std::uint8_t out[32]);  // ham özet; sonrasında reset() gerekir

private:
    void          block(const std::uint8_t* p);
    std::uint32_t h_[8];
    std::uint8_t  buf_[64];
    std::uint64_t bits_ = 0;
    std::size_t   used_ = 0;
};

// Dosyanın SHA-256'sı; okunamazsa boş dize.
std::string sha256_file(const fs::path& p);

// SHA-1 (FIPS 180-4): yalnızca Mojang/Modrinth indirme doğrulaması için (güvenlik amaçlı değil).
class Sha1 {
public:
    Sha1() { reset(); }
    void        reset();
    void        update(const void* data, std::size_t len);
    std::string hex();  // küçük harf, 40 karakter

private:
    void          block(const std::uint8_t* p);
    std::uint32_t h_[5];
    std::uint8_t  buf_[64];
    std::uint64_t bits_ = 0;
    std::size_t   used_ = 0;
};
std::string sha1_file(const fs::path& p);  // okunamazsa boş

// PBKDF2-HMAC-SHA256 (RFC 8018): yerel hesap şifresi özeti.
void pbkdf2_sha256(const std::string& pass, const std::string& salt, int iterations, std::uint8_t* out, std::size_t outLen);
std::string to_hex(const std::uint8_t* p, std::size_t n);

} // namespace hl
