// natives.cpp — bkz. natives.h
#include "natives.h"

#include <cstdint>
#include <map>

#include "json.h"
#include "launch.h"
#include "secure.h"
#include "stb_image.h"  // yalnızca zlib çözücü (uygulama skin.cpp'de)
#include "versions.h"

namespace hl {
namespace {

std::uint32_t rd16(const std::string& d, std::size_t o) {
    return static_cast<unsigned char>(d[o]) | static_cast<unsigned char>(d[o + 1]) << 8;
}
std::uint32_t rd32(const std::string& d, std::size_t o) { return rd16(d, o) | rd16(d, o + 2) << 16; }

struct Ent {
    std::uint32_t method, csize, usize, off;
};

// Merkezi dizini okur (yerel kütüphane jar'ları küçüktür; Zip64 gerekmez).
bool zip_index(const std::string& d, std::map<std::string, Ent>& out) {
    if (d.size() < 22) return false;
    const std::size_t lo = d.size() > 65557 ? d.size() - 65557 : 0;
    std::size_t eocd = std::string::npos;
    for (std::size_t i = d.size() - 22 + 1; i-- > lo;)
        if (rd32(d, i) == 0x06054b50) {
            eocd = i;
            break;
        }
    if (eocd == std::string::npos) return false;
    const std::uint32_t count = rd16(d, eocd + 10);
    std::size_t o = rd32(d, eocd + 16);
    for (std::uint32_t k = 0; k < count; ++k) {
        if (o + 46 > d.size() || rd32(d, o) != 0x02014b50) return false;
        const std::size_t n = rd16(d, o + 28), e = rd16(d, o + 30), c = rd16(d, o + 32);
        if (o + 46 + n > d.size()) return false;
        out[d.substr(o + 46, n)] = {rd16(d, o + 10), rd32(d, o + 20), rd32(d, o + 24), rd32(d, o + 42)};
        o += 46 + n + e + c;
    }
    return true;
}

bool zip_read(const std::string& d, const Ent& en, std::string& out) {
    if (en.off + 30 > d.size() || rd32(d, en.off) != 0x04034b50) return false;
    const std::size_t start = en.off + 30 + rd16(d, en.off + 26) + rd16(d, en.off + 28);
    if (start + en.csize > d.size() || en.usize > (64u << 20)) return false;
    if (en.method == 0) return out = d.substr(start, en.csize), true;
    if (en.method != 8 || en.csize > 0x7fffffffu) return false;
    out.assign(en.usize, '\0');  // zip bombası koruması: merkezi dizindeki boyutla sınırlı
    const int len = stbi_zlib_decode_noheader_buffer(out.empty() ? nullptr : &out[0], static_cast<int>(en.usize),
                                                     d.data() + start, static_cast<int>(en.csize));
    if (len < 0 || static_cast<std::uint32_t>(len) != en.usize) return out.clear(), false;
    return true;
}

} // namespace

bool natives_entry_wanted(const std::string& name, const std::vector<std::string>& exclude) {
    if (name.empty() || name.back() == '/' || name.rfind("META-INF/", 0) == 0) return false;
    for (const auto& x : exclude)
        if (!x.empty() && name.rfind(x, 0) == 0) return false;
    return safe_rel_path(name);
}

bool natives_extract(const fs::path& mcDir, const std::string& mc, const std::string& profileId, int& extracted,
                     std::string& err) {
    extracted = 0;
    std::string text;
    Json vj;
    if (!read_text(mcDir / "versions" / mc / (mc + ".json"), text) || !json_parse(text, vj, &err)) {
        err = "Surum JSON'u okunamadi: " + mc;
        return false;
    }
    const fs::path out = mcDir / "versions" / profileId / "natives";
    std::error_code ec;
    for (const Json& lib : vj["libraries"].a) {
        if (!rules_allow(lib["rules"])) continue;
        const std::string cls = native_classifier(lib, host_os());
        if (cls.empty()) continue;
        const std::string rel = lib["downloads"]["classifiers"][cls.c_str()]["path"].str();
        if (rel.empty() || !safe_rel_path(rel)) continue;
        std::string data;
        if (!read_text(mcDir / "libraries" / P(rel), data)) {
            err = "Yerel kutuphane yok: " + rel;
            return false;
        }
        std::map<std::string, Ent> idx;
        if (!zip_index(data, idx)) {
            err = "Yerel kutuphane arsivi okunamadi: " + rel;
            return false;
        }
        std::vector<std::string> exclude;
        for (const Json& x : lib["extract"]["exclude"].a) exclude.push_back(x.str());
        for (const auto& [name, en] : idx) {
            if (!natives_entry_wanted(name, exclude)) continue;
            const fs::path dst = out / P(name);
            if (fs::exists(dst, ec) && fs::file_size(dst, ec) == en.usize) continue;
            std::string body;
            if (!zip_read(data, en, body)) {
                err = "Arsivden acilamadi: " + rel + " / " + name;
                return false;
            }
            fs::create_directories(dst.parent_path(), ec);
            if (!write_text(dst, body)) {
                err = "Yazilamadi: " + U(dst);
                return false;
            }
            ++extracted;
        }
    }
    return true;
}

} // namespace hl
