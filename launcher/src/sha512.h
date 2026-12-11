// sha512.h — FIPS 180-4 SHA-512 (ek bağımlılık yok). Modrinth dosya sorgusu (version_files, algorithm=sha512) için.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "platform.h"

namespace hl {

class Sha512 {
public:
    Sha512() { reset(); }
    void        reset();
    void        update(const void* data, std::size_t len);
    std::string hex();  // küçük harf, 128 karakter; sonrasında reset() gerekir

private:
    void          block(const std::uint8_t* p);
    std::uint64_t h_[8];
    std::uint8_t  buf_[128];
    std::uint64_t bits_ = 0;  // 2^64 bitten büyük dosya yok: uzunluğun üst 64 biti hep 0
    std::size_t   used_ = 0;
};

// Dosyanın SHA-256 ve SHA-512'si tek okumada; okunamazsa false.
bool hash_file_256_512(const fs::path& p, std::string& sha256, std::string& sha512);

} // namespace hl
