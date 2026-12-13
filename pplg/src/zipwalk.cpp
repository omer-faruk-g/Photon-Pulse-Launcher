// zipwalk.cpp — zipwalk.h. Deflate çözücü: stb_image'in zlib'i (third_party/stb, kamu malı).
#include "zipwalk.h"

#include <vector>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_FAILURE_STRINGS
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace pplg {
namespace {

std::uint32_t rd16(const std::string& d, std::size_t o) {
    return static_cast<unsigned char>(d[o]) | static_cast<std::uint32_t>(static_cast<unsigned char>(d[o + 1])) << 8;
}
std::uint32_t rd32(const std::string& d, std::size_t o) { return rd16(d, o) | rd16(d, o + 2) << 16; }

ZipStatus worse(ZipStatus a, ZipStatus b) { return static_cast<int>(a) > static_cast<int>(b) ? a : b; }

struct Walker {
    const ZipLimits& lim;
    const ZipVisitor& fn;
    std::uint64_t total = 0;
    std::uint32_t entries = 0;

    ZipStatus walk(const std::string& d, const std::string& prefix, int depth) {
        if (d.size() < 22) return ZipStatus::NotZip;
        const std::size_t lo = d.size() > 65557 ? d.size() - 65557 : 0;
        std::size_t eocd = std::string::npos;
        for (std::size_t i = d.size() - 22 + 1; i-- > lo;)
            if (rd32(d, i) == 0x06054b50) {
                eocd = i;
                break;
            }
        if (eocd == std::string::npos) return ZipStatus::NotZip;
        const std::uint32_t count = rd16(d, eocd + 10);
        std::size_t o = rd32(d, eocd + 16);
        ZipStatus st = ZipStatus::Ok;
        for (std::uint32_t k = 0; k < count; ++k) {
            if (++entries > lim.maxEntries) return ZipStatus::Bomb;
            if (o + 46 > d.size() || rd32(d, o) != 0x02014b50) return worse(st, ZipStatus::Corrupt);
            const std::uint32_t method = rd16(d, o + 10), csize = rd32(d, o + 20), usize = rd32(d, o + 24);
            const std::uint32_t off = rd32(d, o + 42);
            const std::size_t n = rd16(d, o + 28), e = rd16(d, o + 30), c = rd16(d, o + 32);
            if (o + 46 + n > d.size()) return worse(st, ZipStatus::Corrupt);
            const std::string name = d.substr(o + 46, n);
            o += 46 + n + e + c;
            if (!name.empty() && name.back() == '/') continue;  // klasör
            if (usize > lim.maxEntryBytes) {
                st = worse(st, ZipStatus::Bomb);
                continue;
            }
            if (usize > (1u << 20) && csize > 0 && static_cast<double>(usize) / csize > lim.maxRatio) {
                st = worse(st, ZipStatus::Bomb);
                continue;
            }
            if (total + usize > lim.maxTotalBytes) return worse(st, ZipStatus::Bomb);
            if (static_cast<std::size_t>(off) + 30 > d.size() || rd32(d, off) != 0x04034b50) {
                st = worse(st, ZipStatus::Corrupt);
                continue;
            }
            const std::size_t start = off + 30 + rd16(d, off + 26) + rd16(d, off + 28);
            if (start + csize > d.size()) {
                st = worse(st, ZipStatus::Corrupt);
                continue;
            }
            std::string out;
            if (method == 0) {
                if (csize != usize) {
                    st = worse(st, ZipStatus::Corrupt);
                    continue;
                }
                out = d.substr(start, csize);
            } else if (method == 8 && csize <= 0x7fffffffu) {
                // Çıktı merkezi dizindeki boyuta sınırlı tampona açılır; fazlası ya da eksiği bozuk sayılır.
                out.assign(usize, '\0');
                const int len = stbi_zlib_decode_noheader_buffer(out.empty() ? nullptr : &out[0], static_cast<int>(usize),
                                                                 d.data() + start, static_cast<int>(csize));
                if (len < 0 || static_cast<std::uint32_t>(len) != usize) {
                    st = worse(st, ZipStatus::Corrupt);
                    continue;
                }
            } else {
                continue;  // desteklenmeyen yöntem (şifreli ya da bzip2): girdi atlanır
            }
            total += usize;
            const std::string inner = prefix + name;
            fn(inner, out, depth);
            if (depth < lim.maxDepth && looks_zip(out)) {
                const ZipStatus s = walk(out, inner + "!/", depth + 1);
                if (s != ZipStatus::NotZip) st = worse(st, s);
            }
        }
        return st;
    }
};

} // namespace

const char* zip_status_name(ZipStatus s) {
    switch (s) {
    case ZipStatus::Ok: return "ok";
    case ZipStatus::NotZip: return "not-zip";
    case ZipStatus::Corrupt: return "corrupt";
    default: return "bomb";
    }
}

bool looks_zip(const std::string& d) {
    return d.size() >= 4 && d[0] == 'P' && d[1] == 'K' &&
           ((d[2] == 3 && d[3] == 4) || (d[2] == 5 && d[3] == 6));
}

ZipStatus zip_walk(const std::string& data, const ZipLimits& lim, const ZipVisitor& fn) {
    Walker w{lim, fn};
    return w.walk(data, "", 1);
}

} // namespace pplg
