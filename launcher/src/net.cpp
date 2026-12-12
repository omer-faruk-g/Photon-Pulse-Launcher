// net.cpp — bkz. net.h
#include "net.h"

#include <cstdio>
#include <cstring>

#include "sha256.h"

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#else
#include <dlfcn.h>
#endif

namespace hl {
namespace {

constexpr const char* kAgent = "PhotonPulseLauncher/4.1";

// Gövde alıcı: belleğe ya da dosyaya yazar (indirmede SHA-1 akış hâlinde hesaplanır).
struct Sink {
    std::string* mem = nullptr;
    FILE*        file = nullptr;
    Sha1*        sha = nullptr;
    const std::atomic<bool>* cancel = nullptr;
    bool write(const char* p, std::size_t n) {
        if (cancel && cancel->load()) return false;
        if (sha) sha->update(p, n);
        if (mem) mem->append(p, n);
        if (file && std::fwrite(p, 1, n, file) != n) return false;
        return true;
    }
};

#ifdef _WIN32
std::wstring W(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string last_error(const char* what) { return std::string(what) + " (hata " + std::to_string(GetLastError()) + ")"; }

HINTERNET session() {
    static HINTERNET s = WinHttpOpen(W(kAgent).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    return s;
}

int request(const char* method, const std::string& url, const std::string* body, const std::vector<std::string>& headers,
            Sink& sink, std::string& err) {
    const std::wstring wurl = W(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256], path[4096];
    uc.lpszHostName = host, uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path, uc.dwUrlPathLength = 4096;
    wchar_t extra[8192];
    uc.lpszExtraInfo = extra, uc.dwExtraInfoLength = 8192;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
        err = "Gecersiz adres: " + url;
        return 0;
    }
    HINTERNET s = session();
    if (!s) {
        err = last_error("WinHttpOpen");
        return 0;
    }
    WinHttpSetTimeouts(s, 10000, 15000, 30000, 60000);
    HINTERNET c = WinHttpConnect(s, std::wstring(host, uc.dwHostNameLength).c_str(), uc.nPort, 0);
    if (!c) {
        err = last_error("Baglanti kurulamadi");
        return 0;
    }
    const std::wstring obj = std::wstring(path, uc.dwUrlPathLength) + std::wstring(extra, uc.dwExtraInfoLength);
    HINTERNET r = WinHttpOpenRequest(c, W(method).c_str(), obj.c_str(), nullptr, WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES, uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    int status = 0;
    if (!r) {
        err = last_error("Istek acilamadi");
        WinHttpCloseHandle(c);
        return 0;
    }
    std::wstring hdr;
    for (const auto& h : headers) hdr += W(h) + L"\r\n";
    const DWORD blen = body ? static_cast<DWORD>(body->size()) : 0;
    bool ok = WinHttpSendRequest(r, hdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hdr.c_str(),
                                 hdr.empty() ? 0 : static_cast<DWORD>(-1L), body ? const_cast<char*>(body->data()) : nullptr,
                                 blen, blen, 0) &&
              WinHttpReceiveResponse(r, nullptr);
    if (ok) {
        DWORD code = 0, sz = sizeof(code);
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code,
                            &sz, WINHTTP_NO_HEADER_INDEX);
        status = static_cast<int>(code);
        char buf[65536];
        for (;;) {
            DWORD got = 0;
            if (!WinHttpReadData(r, buf, sizeof(buf), &got)) {
                err = last_error("Okuma hatasi");
                status = 0;
                break;
            }
            if (got == 0) break;
            if (!sink.write(buf, got)) {
                err = "iptal edildi ya da yazilamadi";
                status = 0;
                break;
            }
        }
    } else {
        err = last_error("Istek gonderilemedi");
    }
    WinHttpCloseHandle(r);
    WinHttpCloseHandle(c);
    return status;
}
#else
// libcurl yalnızca gerekli birkaç sembolle, çalışma anında yüklenir (libcurl.so.4 çoğu dağıtımda kuruludur).
struct Curl {
    using init_t = void* (*)();
    using setopt_t = int (*)(void*, int, ...);
    using perform_t = int (*)(void*);
    using getinfo_t = int (*)(void*, int, ...);
    using cleanup_t = void (*)(void*);
    using slist_append_t = void* (*)(void*, const char*);
    using slist_free_t = void (*)(void*);
    using strerror_t = const char* (*)(int);
    init_t init = nullptr;
    setopt_t setopt = nullptr;
    perform_t perform = nullptr;
    getinfo_t getinfo = nullptr;
    cleanup_t cleanup = nullptr;
    slist_append_t slist_append = nullptr;
    slist_free_t slist_free = nullptr;
    strerror_t strerror_ = nullptr;
    std::string err;
    bool ok = false;
    Curl() {
        void* h = nullptr;
        for (const char* n : {"libcurl.so.4", "libcurl.so", "libcurl-gnutls.so.4"})
            if ((h = dlopen(n, RTLD_NOW))) break;
        if (!h) {
            err = "libcurl bulunamadi (libcurl4 paketini kurun)";
            return;
        }
        init = reinterpret_cast<init_t>(dlsym(h, "curl_easy_init"));
        setopt = reinterpret_cast<setopt_t>(dlsym(h, "curl_easy_setopt"));
        perform = reinterpret_cast<perform_t>(dlsym(h, "curl_easy_perform"));
        getinfo = reinterpret_cast<getinfo_t>(dlsym(h, "curl_easy_getinfo"));
        cleanup = reinterpret_cast<cleanup_t>(dlsym(h, "curl_easy_cleanup"));
        slist_append = reinterpret_cast<slist_append_t>(dlsym(h, "curl_slist_append"));
        slist_free = reinterpret_cast<slist_free_t>(dlsym(h, "curl_slist_free_all"));
        strerror_ = reinterpret_cast<strerror_t>(dlsym(h, "curl_easy_strerror"));
        ok = init && setopt && perform && getinfo && cleanup && slist_append && slist_free && strerror_;
        if (!ok) err = "libcurl sembolleri eksik";
    }
};
Curl& curl() {
    static Curl c;
    return c;
}
enum : int {
    kOptWriteData = 10001, kOptUrl = 10002, kOptPostFields = 10015, kOptUserAgent = 10018, kOptHttpHeader = 10023,
    kOptCustomRequest = 10036, kOptWriteFunction = 20011, kOptTimeout = 13, kOptFollow = 52, kOptPostFieldSize = 60,
    kOptConnectTimeout = 78, kOptNoSignal = 99, kInfoResponseCode = 0x200002
};
std::size_t on_write(char* p, std::size_t sz, std::size_t n, void* ud) {
    return static_cast<Sink*>(ud)->write(p, sz * n) ? sz * n : 0;
}
int request(const char* method, const std::string& url, const std::string* body, const std::vector<std::string>& headers,
            Sink& sink, std::string& err) {
    Curl& c = curl();
    if (!c.ok) {
        err = c.err;
        return 0;
    }
    void* h = c.init();
    if (!h) {
        err = "curl_easy_init basarisiz";
        return 0;
    }
    void* list = nullptr;
    for (const auto& x : headers) list = c.slist_append(list, x.c_str());
    c.setopt(h, kOptUrl, url.c_str());
    c.setopt(h, kOptUserAgent, kAgent);
    c.setopt(h, kOptFollow, 1L);
    c.setopt(h, kOptNoSignal, 1L);
    c.setopt(h, kOptConnectTimeout, 15L);
    c.setopt(h, kOptTimeout, 600L);
    c.setopt(h, kOptWriteFunction, &on_write);
    c.setopt(h, kOptWriteData, &sink);
    if (list) c.setopt(h, kOptHttpHeader, list);
    if (body) {
        c.setopt(h, kOptPostFieldSize, static_cast<long>(body->size()));
        c.setopt(h, kOptPostFields, body->data());
    }
    if (std::strcmp(method, "GET") != 0 && std::strcmp(method, "POST") != 0) c.setopt(h, kOptCustomRequest, method);
    const int rc = c.perform(h);
    long code = 0;
    if (rc == 0) c.getinfo(h, kInfoResponseCode, &code);
    else err = c.strerror_(rc);
    if (list) c.slist_free(list);
    c.cleanup(h);
    return rc == 0 ? static_cast<int>(code) : 0;
}
#endif

} // namespace

HttpResult http_get(const std::string& url, const std::vector<std::string>& headers) {
    HttpResult r;
    Sink s;
    s.mem = &r.body;
    r.status = request("GET", url, nullptr, headers, s, r.err);
    if (r.status && !r.ok() && r.err.empty()) r.err = "HTTP " + std::to_string(r.status);
    return r;
}

HttpResult http_post(const std::string& url, const std::string& body, const std::string& contentType,
                     const std::vector<std::string>& headers) {
    HttpResult r;
    Sink s;
    s.mem = &r.body;
    std::vector<std::string> h = headers;
    h.push_back("Content-Type: " + contentType);
    r.status = request("POST", url, &body, h, s, r.err);
    if (r.status && !r.ok() && r.err.empty()) r.err = "HTTP " + std::to_string(r.status);
    return r;
}

HttpResult http_send(const std::string& method, const std::string& url, const std::string& body,
                     const std::string& contentType, const std::vector<std::string>& headers) {
    HttpResult r;
    Sink s;
    s.mem = &r.body;
    std::vector<std::string> h = headers;
    const bool hasBody = !body.empty() || !contentType.empty();
    if (!contentType.empty()) h.push_back("Content-Type: " + contentType);
    r.status = request(method.c_str(), url, hasBody ? &body : nullptr, h, s, r.err);
    if (r.status && !r.ok() && r.err.empty()) r.err = "HTTP " + std::to_string(r.status);
    return r;
}

bool http_download(const std::string& url, const fs::path& dst, const std::string& sha1, std::string& err,
                   const std::atomic<bool>* cancel) {
    std::error_code ec;
    fs::create_directories(dst.parent_path(), ec);
    const fs::path tmp = dst.string() + ".part";
#ifdef _WIN32
    FILE* f = _wfopen(tmp.wstring().c_str(), L"wb");
#else
    FILE* f = std::fopen(tmp.c_str(), "wb");
#endif
    if (!f) {
        err = "Yazilamadi: " + U(tmp);
        return false;
    }
    Sha1 sha;
    Sink s;
    s.file = f;
    s.sha = &sha;
    s.cancel = cancel;
    const int st = request("GET", url, nullptr, {}, s, err);
    std::fclose(f);
    if (st < 200 || st >= 300) {
        if (err.empty()) err = "HTTP " + std::to_string(st) + ": " + url;
        fs::remove(tmp, ec);
        return false;
    }
    if (!sha1.empty()) {
        const std::string got = sha.hex();
        if (got != sha1) {
            err = "SHA-1 uyusmuyor: " + U(dst.filename()) + " (" + got + " != " + sha1 + ")";
            fs::remove(tmp, ec);
            return false;
        }
    }
    fs::rename(tmp, dst, ec);
    if (ec) {
        fs::remove(dst, ec);
        fs::rename(tmp, dst, ec);
    }
    if (ec) {
        err = "Tasinamadi: " + U(dst) + " (" + ec.message() + ")";
        return false;
    }
    return true;
}

std::string url_encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~')
            o += static_cast<char>(c);
        else
            o += '%', o += hex[c >> 4], o += hex[c & 15];
    }
    return o;
}

bool net_available(std::string& err) {
#ifdef _WIN32
    (void)err;
    return true;
#else
    err = curl().err;
    return curl().ok;
#endif
}

} // namespace hl
