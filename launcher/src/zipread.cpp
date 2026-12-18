// zipread.cpp — bkz. zipread.h
#include "zipread.h"

#include <algorithm>
#include <fstream>

#include "stb_image.h"  // yalnızca zlib çözücü (uygulama skin.cpp'de; testlerde test dosyasında)

namespace hl {
namespace {
std::uint32_t rd16(const std::string& d, std::size_t o) {
    return static_cast<unsigned char>(d[o]) | static_cast<unsigned char>(d[o + 1]) << 8;
}
std::uint32_t rd32(const std::string& d, std::size_t o) { return rd16(d, o) | rd16(d, o + 2) << 16; }
} // namespace

bool ZipReader::open_file(const fs::path& p, std::string& err, std::uintmax_t maxBytes) {
    std::error_code ec;
    const std::uintmax_t n = fs::file_size(p, ec);
    if (ec) return err = "dosya okunamadı: " + U(p), false;
    if (n > maxBytes) return err = "dosya çok büyük: " + U(p), false;
    std::ifstream f(p, std::ios::binary);
    std::string data(static_cast<std::size_t>(n), '\0');
    if (!f || !f.read(data.empty() ? nullptr : &data[0], static_cast<std::streamsize>(n))) return err = "dosya okunamadı: " + U(p), false;
    if (!open(std::move(data))) return err = "zip okunamadı (bozuk ya da Zip64): " + U(p), false;
    return true;
}

bool ZipReader::open(std::string data) {
    d_ = std::move(data);
    ents_.clear();
    if (d_.size() < 22) return false;
    const std::size_t lo = d_.size() > 65557 ? d_.size() - 65557 : 0;
    std::size_t eocd = std::string::npos;
    for (std::size_t i = d_.size() - 22 + 1; i-- > lo;)
        if (rd32(d_, i) == 0x06054b50) {
            eocd = i;
            break;
        }
    if (eocd == std::string::npos) return false;
    const std::uint32_t cnt = rd16(d_, eocd + 10);
    std::size_t o = rd32(d_, eocd + 16);
    for (std::uint32_t k = 0; k < cnt; ++k) {
        if (o + 46 > d_.size() || rd32(d_, o) != 0x02014b50) return false;
        const std::size_t n = rd16(d_, o + 28), e = rd16(d_, o + 30), c = rd16(d_, o + 32);
        if (o + 46 + n > d_.size()) return false;
        std::string name = d_.substr(o + 46, n);
        if (!name.empty() && name.back() != '/')  // klasör girdileri atlanır
            ents_[name] = {rd16(d_, o + 10), rd32(d_, o + 20), rd32(d_, o + 24), rd32(d_, o + 42)};
        o += 46 + n + e + c;
    }
    return true;
}

bool ZipReader::read(const std::string& name, std::string& out, std::uint32_t maxEntry) const {
    const auto it = ents_.find(name);
    if (it == ents_.end()) return false;
    const Ent& en = it->second;
    if (static_cast<std::size_t>(en.off) + 30 > d_.size() || rd32(d_, en.off) != 0x04034b50) return false;
    const std::size_t start = en.off + 30 + rd16(d_, en.off + 26) + rd16(d_, en.off + 28);
    if (start + en.csize > d_.size() || en.usize > maxEntry) return false;
    if (en.method == 0) {
        if (en.csize != en.usize) return false;
        out = d_.substr(start, en.csize);
        return true;
    }
    if (en.method != 8 || en.csize > 0x7fffffffu || en.usize > 0x7fffffffu) return false;
    out.assign(en.usize, '\0');
    if (en.usize == 0) return true;
    const int len = stbi_zlib_decode_noheader_buffer(&out[0], static_cast<int>(en.usize), d_.data() + start,
                                                     static_cast<int>(en.csize));
    if (len < 0 || static_cast<std::uint32_t>(len) != en.usize) return out.clear(), false;
    return true;
}

std::vector<std::string> ZipReader::names() const {
    std::vector<std::string> v;
    v.reserve(ents_.size());
    for (const auto& kv : ents_) v.push_back(kv.first);
    return v;
}

std::uint32_t ZipReader::size(const std::string& name) const {
    const auto it = ents_.find(name);
    return it == ents_.end() ? 0 : it->second.usize;
}

bool zip_safe_name(const std::string& n) {
    if (n.empty() || n.size() > 400 || n[0] == '/' || n.find('\\') != std::string::npos || n.find(':') != std::string::npos)
        return false;
    std::size_t s = 0;
    while (s <= n.size()) {
        const std::size_t e = std::min(n.find('/', s), n.size());
        const std::string part = n.substr(s, e - s);
        if (part.empty() || part == "." || part == "..") return false;
        for (unsigned char ch : part)
            if (ch < 0x20) return false;
        s = e + 1;
    }
    return true;
}

} // namespace hl
