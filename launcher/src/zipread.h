// zipread.h — v7.4 genel zip okuyucu (modpack içe aktarma, instance taşıma, dünya yedeği doğrulaması).
// Merkezi dizin + stored/deflate (stb_image'ın zlib çözücüsü). Zip64 yok (modpack ve jar'larda gerekmez).
// Güvenlik: her girdi merkezi dizindeki boyuta sınırlı tampona açılır (zip bombası), adlar zip_safe_name ile
// denetlenmeden diske yazılmaz (Zip Slip).
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

class ZipReader {
public:
    // Dosyanın tamamı belleğe okunur (en çok maxBytes).
    bool open_file(const fs::path& p, std::string& err, std::uintmax_t maxBytes = 1024ull << 20);
    bool open(std::string data);
    bool has(const std::string& name) const { return ents_.count(name) != 0; }
    // maxEntry: tek girdinin açılmış en büyük boyutu.
    bool read(const std::string& name, std::string& out, std::uint32_t maxEntry = 512u << 20) const;
    std::vector<std::string> names() const;  // merkezi dizindeki sırayla değil, ada göre sıralı
    std::uint32_t size(const std::string& name) const;
    std::size_t   count() const { return ents_.size(); }

private:
    struct Ent {
        std::uint32_t method = 0, csize = 0, usize = 0, off = 0;
    };
    std::string d_;
    std::map<std::string, Ent> ents_;
};

// Göreli, "/" ayraçlı, ".." / mutlak yol / sürücü harfi / ters bölü / boş parça içermeyen ad.
bool zip_safe_name(const std::string& name);

} // namespace hl
