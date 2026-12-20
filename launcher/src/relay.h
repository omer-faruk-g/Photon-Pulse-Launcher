// relay.h — v7.8 PPL Röle: LAN dünyasını port açmadan internette paylaşma (pplrelay/1, docs/ppl-relay.md).
// Sunucu tarafı relay/ klasöründeki Cloudflare Worker + Durable Object'tir (ücretsiz plan yeter).
//
// Dünya sahibi (RelayHost): röleye bir denetim WebSocket'i açar, 16 karakterlik davet kodunu alır. Bir arkadaş
// bağlandığında röle "open" der; launcher bu bilgisayardaki LAN dünyasına (127.0.0.1:port) TCP açar ve onu yeni bir
// veri WebSocket'ine bağlar. Konuk (RelayGuest): 127.0.0.1 üzerinde rastgele bir portu dinler, oyun oraya bağlanır,
// her TCP bağlantısı röle üzerinden dünya sahibine taşınır. Minecraft protokolü (ve Microsoft hesaplarında kendi
// şifrelemesi) değişmeden boru içinden geçer. CGNAT, UPnP'siz modem ve mobil veri arkasında da çalışır; IP
// adresi kimseye gösterilmez.
#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace hl {

constexpr const char* kRelayDefaultUrl = "https://ppl-relay.ppl-build-bridge.workers.dev";
constexpr int         kRelayCodeLen = 16;

// ---- Davet kodu ----
// Alfabe 32 simge (0/O/1/I yok), 16 karakter = 80 bit. Girişte "PPL-", tire, boşluk ve küçük harf kabul edilir.
bool        relay_code_parse(const std::string& input, std::string& code);
std::string relay_code_format(const std::string& code);  // "PPL-ABCD-EFGH-JKLM-NPQR"
// Arkadaş sunucusuna duyurulan adres biçimi ("ppl:KOD"); join() bunu tanır.
std::string relay_address(const std::string& code);
// relay URL (https://...) -> WebSocket tabanı (wss://...). Geçersizse "".
std::string relay_ws_base(const std::string& httpUrl);

// TCP okumalarını birleştirme penceresi: ilk okumadan sonra 2 ms'lik aralarla en çok 10 ms (ya da 48 KB) daha
// beklenir. Tek paket ~2 ms gecikir; bir oyun tikinin paketleri tek WebSocket iletisi olur (ücretsiz plan iletiyi sayar).
constexpr int         kRelayCoalesceStepMs = 2;
constexpr int         kRelayCoalesceMaxMs = 10;
constexpr std::size_t kRelayCoalesceBytes = 48 * 1024;

struct RelayConn;  // relay.cpp

class RelayHost {
public:
    enum class State { Idle, Connecting, Live, Failed };
    struct Status {
        State       state = State::Idle;
        std::string code;  // Live iken
        int         guests = 0;     // şu an açık bağlantı (sunucu listesi yoklamaları da kısa süre sayılır)
        int         totalConns = 0;
        std::string err;
    };
    ~RelayHost() { stop(); }
    // relayUrl: https://... (ya da test için http://127.0.0.1:port). lanPort: bu bilgisayardaki LAN dünyası.
    void   start(const std::string& relayUrl, int lanPort);
    void   stop();
    Status status() const;

private:
    void run(std::string base, int lanPort);
    void set_state(State s, const std::string& err = {}, const std::string& code = {});

    mutable std::mutex m_;
    Status             st_;
    std::thread        th_, ping_;
    std::atomic<bool>  stop_{false};
    std::shared_ptr<class WsClient> ctl_;
    std::list<std::shared_ptr<RelayConn>> conns_;
    std::condition_variable cv_;
};

class RelayGuest {
public:
    ~RelayGuest() { stop(); }
    // Kodu rölede doğrular (oda var mı), 127.0.0.1'de bir port açar. Başarılıysa localPort dolar, oyun oraya bağlanır.
    bool start(const std::string& relayUrl, const std::string& code, int& localPort, std::string& err);
    void stop();
    bool        active() const { return listening_.load(); }
    std::string code() const;
    int         port() const { return port_.load(); }
    int         conns() const { return open_.load(); }
    std::string last_error() const;

private:
    void accept_loop();
    void serve(std::intptr_t s);

    mutable std::mutex m_;
    std::string        base_, code_, err_;
    std::intptr_t      lsock_ = -1;
    std::thread        th_;
    std::atomic<bool>  stop_{false}, listening_{false};
    std::atomic<int>   port_{0}, open_{0};
    std::list<std::shared_ptr<RelayConn>> conns_;
};

// Rölede bu kodla açık bir oda var mı (GET /v1/room/<kod>). 1 = var, 0 = yok, -1 = röleye ulaşılamadı (err dolu).
int relay_room_exists(const std::string& relayUrl, const std::string& code, std::string& err);

} // namespace hl
