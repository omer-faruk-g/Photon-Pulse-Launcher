// cache.cpp — VkPipelineCache disk önbelleği (bkz. cache.h).
#include "cache.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

#include "../../../launcher/src/sha256.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace hybrid::vkt {

namespace {

constexpr char kMagic[8] = {'P', 'P', 'L', 'V', 'K', 'P', 'C', '1'};
constexpr std::size_t kHead = 8 + 4 + 4 + 8 + 32;

fs::path upath(const std::string& utf8) {
#ifdef _WIN32
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? static_cast<std::size_t>(n) : 1U, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, w.data(), n);
    w.resize(w.empty() ? 0 : w.size() - 1);
    return fs::path(w);
#else
    return fs::path(utf8);
#endif
}

std::uint32_t rd32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 |
           static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
}
void wr32(std::uint8_t* p, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}

bool read_file(const fs::path& p, std::vector<std::uint8_t>& out, bool& tooBig) {
    tooBig = false;
    std::error_code ec;
    const auto size = fs::file_size(p, ec);
    if (ec) return false;
    if (size > kCacheMaxBytes + kHead) {
        tooBig = true;
        return false;
    }
#ifdef _WIN32
    FILE* f = _wfopen(p.c_str(), L"rb");
#else
    FILE* f = std::fopen(p.c_str(), "rb");
#endif
    if (!f) return false;
    out.resize(static_cast<std::size_t>(size));
    const std::size_t got = out.empty() ? 0 : std::fread(out.data(), 1, out.size(), f);
    std::fclose(f);
    return got == out.size();
}

} // namespace

const char* cache_status_text(int s) {
    switch (s) {
        case kCacheOk: return "ok";
        case kCacheMissing: return "yok";
        case kCacheTooBig: return "cok buyuk";
        case kCacheBadHeader: return "baslik bozuk";
        case kCacheBadHash: return "ozet tutmuyor";
        case kCacheOtherDevice: return "baska surucu";
        case kCacheIoError: return "okuma/yazma hatasi";
        default: return "?";
    }
}

std::string cache_file_name(const CacheKey& k) {
    char b[128];
    std::snprintf(b, sizeof(b), "pc-%04x-%04x-%08x-%02x%02x%02x%02x-e%u.bin", k.vendor, k.device, k.driverVersion,
                  k.uuid[0], k.uuid[1], k.uuid[2], k.uuid[3], k.engineVersion);
    return b;
}

int cache_parse(const std::uint8_t* file, std::size_t n, const CacheKey& k, std::vector<std::uint8_t>& out) {
    out.clear();
    if (n < kHead || std::memcmp(file, kMagic, 8) != 0 || rd32(file + 8) != 1) return kCacheBadHeader;
    std::uint64_t size = 0;
    for (int i = 0; i < 8; ++i) size |= static_cast<std::uint64_t>(file[16 + i]) << (8 * i);
    if (size > kCacheMaxBytes) return kCacheTooBig;
    if (size != n - kHead) return kCacheBadHeader;
    const std::uint8_t* payload = file + kHead;
    hl::Sha256 h;
    h.update(payload, static_cast<std::size_t>(size));
    std::uint8_t d[32];
    h.digest(d);
    if (std::memcmp(d, file + 24, 32) != 0) return kCacheBadHash;
    // VkPipelineCacheHeaderVersionOne: headerSize, headerVersion, vendorID, deviceID, pipelineCacheUUID[16]
    if (size < 32) return kCacheBadHeader;
    const std::uint32_t headerSize = rd32(payload), version = rd32(payload + 4);
    if (headerSize < 32 || headerSize > size || version != 1) return kCacheBadHeader;
    if (rd32(payload + 8) != k.vendor || rd32(payload + 12) != k.device ||
        std::memcmp(payload + 16, k.uuid, 16) != 0)
        return kCacheOtherDevice;
    out.assign(payload, payload + size);
    return kCacheOk;
}

std::vector<std::uint8_t> cache_wrap(const std::uint8_t* payload, std::size_t n) {
    std::vector<std::uint8_t> f(kHead + n);
    std::memcpy(f.data(), kMagic, 8);
    wr32(f.data() + 8, 1);
    wr32(f.data() + 12, 0);
    for (int i = 0; i < 8; ++i) f[16 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(static_cast<std::uint64_t>(n) >> (8 * i));
    hl::Sha256 h;
    h.update(payload, n);
    h.digest(f.data() + 24);
    if (n) std::memcpy(f.data() + kHead, payload, n);
    return f;
}

int cache_load(const char* dir, const CacheKey& k, std::vector<std::uint8_t>& out) {
    out.clear();
    if (!dir || !*dir) return kCacheMissing;
    const fs::path p = upath(dir) / cache_file_name(k);
    std::error_code ec;
    if (!fs::exists(p, ec)) return kCacheMissing;
    std::vector<std::uint8_t> file;
    bool tooBig = false;
    int s;
    if (!read_file(p, file, tooBig)) s = tooBig ? kCacheTooBig : kCacheIoError;
    else s = cache_parse(file.data(), file.size(), k, out);
    if (s != kCacheOk && s != kCacheIoError) fs::remove(p, ec);  // bozuk ya da yabancı: bir daha denenmesin
    return s;
}

int cache_store(const char* dir, const CacheKey& k, const std::uint8_t* payload, std::size_t n) {
    if (!dir || !*dir) return kCacheIoError;
    if (n > kCacheMaxBytes) return kCacheTooBig;
    const fs::path d = upath(dir);
    std::error_code ec;
    fs::create_directories(d, ec);
    const std::vector<std::uint8_t> file = cache_wrap(payload, n);
    const fs::path p = d / cache_file_name(k);
    fs::path tmp = p;
    tmp += ".tmp";
#ifdef _WIN32
    FILE* f = _wfopen(tmp.c_str(), L"wb");
#else
    FILE* f = std::fopen(tmp.c_str(), "wb");
#endif
    if (!f) return kCacheIoError;
    const bool ok = std::fwrite(file.data(), 1, file.size(), f) == file.size();
    if (std::fclose(f) != 0 || !ok) {
        fs::remove(tmp, ec);
        return kCacheIoError;
    }
    fs::rename(tmp, p, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return kCacheIoError;
    }
    // Eski sürücülerin önbelleklerini buda: en yeni kCacheKeep dosya kalır.
    std::vector<std::pair<fs::file_time_type, fs::path>> files;
    for (auto it = fs::directory_iterator(d, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const auto name = it->path().filename().string();
        if (name.rfind("pc-", 0) == 0 && name.size() > 4 && name.compare(name.size() - 4, 4, ".bin") == 0 &&
            it->path().filename() != p.filename()) {  // yeni yazılan her zaman kalır (eşit zaman damgalarında da)
            std::error_code e2;
            files.emplace_back(fs::last_write_time(it->path(), e2), it->path());
        }
    }
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (std::size_t i = static_cast<std::size_t>(kCacheKeep) - 1; i < files.size(); ++i) fs::remove(files[i].second, ec);
    return kCacheOk;
}

} // namespace hybrid::vkt
