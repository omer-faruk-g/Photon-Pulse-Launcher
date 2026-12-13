// sha256.h — pplg'nin kendi SHA-256'sı (FIPS 180-4). Launcher ya da motorla kod paylaşımı yok.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace pplg {

class Sha256 {
public:
    Sha256() { reset(); }
    void        reset();
    void        update(const void* data, std::size_t len);
    std::string hex();  // küçük harf, 64 karakter; sonrasında reset() gerekir
    void        digest(std::uint8_t out[32]);

private:
    void          block(const std::uint8_t* p);
    std::uint32_t h_[8];
    std::uint8_t  buf_[64];
    std::uint64_t bits_ = 0;
    std::size_t   used_ = 0;
};

std::string sha256_hex(const std::string& data);

} // namespace pplg
