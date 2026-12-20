// handoff.h — v7.7 Dünya Devri ("Kaldığın yerden devam"): tek oyunculu dünyayı PC ile telefondaki PPL arasında taşır.
//
// Bulut yok, hesap yok: PC aynı Wi-Fi'da kısa ömürlü küçük bir HTTP sunucusu açar ve ekranda QR kodu gösterir.
// Telefondaki PPL QR'ı okur (ya da adresi ve kodu elle yazar) ve doğrudan PC'ye bağlanır.
//   send    (PC -> telefon): telefon dünyanın zip'ini indirir, SHA-256'yı doğrular, kendi kategorisine açar.
//   receive (telefon -> PC): telefon dünyayı yükler; PC SHA-256'yı doğrular, aynı adlı dünyanın eski kopyasını önce
//            yedekler (photonpulse/backups) ve .ppl_trash'e taşır, sonra yenisini yerine açar. Yani dünya "kaldığın
//            yerden" devam eder, eski hâli kaybolmaz.
// Güvenlik: 130 bitlik tek kullanımlık kod (QR'ın içinde) her istekte sabit zamanlı karşılaştırılır; 10 yanlış kodda
// sunucu kapanır; 15 dakikada ya da ilk başarılı aktarımda kapanır; yalnızca /ppl/devir/ yolları vardır. Trafik
// şifrelenmez (ev ağı içinde, dünya dosyası gizli veri değil); bütünlüğü SHA-256 korur. Zip açılırken yol dışına
// çıkan girdiler reddedilir (world_restore). Protokol: docs/dunya-devri.md
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "platform.h"

namespace hl {

struct HandoffOffer {
    std::string mode;     // "send" (PC -> telefon) | "receive" (telefon -> PC)
    std::string host;     // PC'nin yerel ağ adresi
    int         port = 0;
    std::string token;    // 26 karakter base32 (130 bit)
    std::string name;     // dünya adı (send) ya da "" (receive)
    std::string version;  // Minecraft sürümü (kategori)
    long long   bytes = 0;
    std::string sha256;   // send: zip özeti
};

// QR içeriği: ppl://devir?m=send&h=192.168.1.5&p=47123&t=...&v=1.21.7&n=Dunyam
std::string handoff_url(const HandoffOffer& o);
bool        handoff_parse_url(const std::string& url, HandoffOffer& o);  // test ve Android ile aynı kurallar
std::string handoff_new_token();                                        // "" = rastgelelik yok
bool        handoff_token_eq(const std::string& a, const std::string& b);  // sabit zamanlı
// Elle yazmak için kısa gösterim: "ABCD-EFGH-..." (QR okunamazsa)
std::string handoff_pretty_token(const std::string& t);

// Gelen zip'i saves altına açar. Aynı adlı (level.dat'taki ad ya da klasör) dünya varsa önce yedeklenir ve çöpe
// taşınır, yeni dünya onun klasör adıyla açılır. folder = açılan klasör.
bool handoff_import(const fs::path& zip, const fs::path& savesDir, const fs::path& backupDir, std::string& folder,
                    std::string& replaced, std::string& err);

class HandoffServer {
public:
    enum class State { Idle, Waiting, Transferring, Done, Failed, Expired };
    struct Status {
        State       state = State::Idle;
        long long   done = 0, total = 0;
        std::string message;  // hata ya da sonuç (açılan klasör)
    };

    ~HandoffServer() { stop(); }
    // send: zip gönderilecek dosya. receive: savesDir/backupDir içe aktarma hedefi. bindAny=false ise yalnızca 127.0.0.1
    // (testler). Başarılıysa offer.port/token doldurulur.
    bool start(HandoffOffer& offer, const fs::path& zip, const fs::path& savesDir, const fs::path& backupDir,
               const fs::path& tempDir, std::string& err, bool bindAny = true, int ttlSeconds = 15 * 60);
    void   stop();
    Status status() const;
    bool   running() const { return st_ && st_->run.load(); }

private:
    struct Shared {
        std::atomic<bool> run{false};
        mutable std::mutex m;
        Status st;
    };
    std::shared_ptr<Shared> st_;
    std::thread th_;
};

} // namespace hl
