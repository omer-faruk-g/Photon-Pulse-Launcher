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

private:
    void          block(const std::uint8_t* p);
    std::uint32_t h_[8];
    std::uint8_t  buf_[64];
    std::uint64_t bits_ = 0;
    std::size_t   used_ = 0;
};

// Dosyanın SHA-256'sı; okunamazsa boş dize.
std::string sha256_file(const fs::path& p);

} // namespace hl
