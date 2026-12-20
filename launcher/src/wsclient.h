// wsclient.h — v7.8 PPL Röle için küçük WebSocket istemcisi (RFC 6455, yalnızca istemci tarafı).
// Windows: WinHTTP'nin yerleşik WebSocket API'si (sistem vekil sunucusu ve sertifika deposu).
// Linux/macOS: çalışma anında yüklenen libcurl yalnızca TCP+TLS bağlantısı için (CURLOPT_CONNECT_ONLY, eski libcurl
// sürümlerinde de var); el sıkışma ve çerçeveleme burada yapılır, bu yüzden libcurl'ün WebSocket desteği gerekmez.
// Bir okuyucu iş parçacığı recv() çağırır; send() ve close() başka iş parçacıklarından güvenle çağrılabilir.
// close() bekleyen recv()'i uyandırır.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace hl {

// ---- Saf çerçeveleme (test edilebilir) ----
namespace ws {
enum Op : std::uint8_t { kCont = 0, kText = 1, kBinary = 2, kClose = 8, kPing = 9, kPong = 10 };
constexpr std::size_t kMaxMessage = 4u << 20;  // sunucudan gelen tek ileti en çok 4 MB

// İstemci çerçevesi (her zaman maskeli, FIN=1).
std::string encode(Op op, const void* p, std::size_t n, const std::uint8_t mask[4]);
// Sunucu çerçevelerini toplar; parçalı iletileri birleştirir. Denetim çerçeveleri (ping/pong/close) araya girebilir.
class Parser {
public:
    enum Result { kNeedMore, kMessage, kError };
    void   feed(const char* p, std::size_t n) { buf_.append(p, n); }
    // kMessage: op (kText/kBinary/kClose/kPing/kPong) ve payload dolu. kError: err dolu.
    Result next(Op& op, std::string& payload, std::string& err);
private:
    std::string buf_, frag_;
    Op          fragOp_ = kCont;
    bool        inFrag_ = false;
};
std::string base64(const std::uint8_t* p, std::size_t n);
std::string accept_key(const std::string& secKey);  // base64(SHA-1(key + RFC 6455 GUID))
} // namespace ws

class WsClient {
public:
    WsClient();
    ~WsClient();
    WsClient(const WsClient&) = delete;
    WsClient& operator=(const WsClient&) = delete;

    // url: ws:// (yalnızca localhost/özel ağ, testler için) ya da wss://. httpStatus: yükseltme reddedildiyse HTTP kodu
    // (ör. 404, 429), bağlantı kurulamadıysa 0.
    bool connect(const std::string& url, std::string& err, int* httpStatus = nullptr, int timeoutMs = 15000);
    bool send_binary(const void* p, std::size_t n);
    bool send_text(const std::string& s);
    enum class Rx { Binary, Text, Closed };
    // Bloklar. Ping'leri kendisi yanıtlar. Closed: karşı taraf kapattı, hata ya da close() çağrıldı.
    Rx   recv(std::string& out);
    void close();
    bool open() const;

    struct Impl;
private:
    std::unique_ptr<Impl> d_;
};

} // namespace hl
