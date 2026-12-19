// music_ui.h — v7.3 Müzik Merkezi arayüz durumu (App::mus). Çizim ve mantık: page_music.cpp.
//   music_bar  : tüm sayfaların altında sabit mini oynatıcı (kaynak, kapak simgesi, şarkı, kontroller, ses)
//   page_music : Radyo / Vibe istasyonları, Yerel Müzik, YouTube ve Spotify (Evrensel Medya Kontrolü + Spotify Connect),
//                oyun içi ayarlar
//   music_tick : her döngüde (oyun açıkken çizim olmadan da): dosya bitince sonraki, oyun köprüsü, oyun içi kutu
#pragma once
#include <chrono>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "media.h"
#include "music.h"
#include "music_link.h"
#include "platform.h"
#include "spotify.h"

namespace hl {

struct App;

struct MusicUi {
    enum Src { Radio = 0, Local = 1, Media = 2 };
    std::unique_ptr<music::Player> player;  // ilk kullanımda oluşur (ses aygıtı o zaman açılır)
    std::vector<music::Station> stations;
    bool loaded = false;
    int  source = Radio;
    int  vibe = 0;  // 0 lofi, 1 synthwave, 2 gaming, 3 focus
    // Yerel müzik
    char folder[1024] = {};
    std::vector<fs::path> files;
    int  fileIdx = -1;
    bool shuffle = false;
    std::string scanMsg;
    // YouTube / Spotify
    media::Watcher media;
    char ytUrl[512] = {};
    // v7.6 Spotify Connect (spotify.h): bağlıysa YouTube ve Spotify kaynağında Spotify komutları Web API'den gider.
    spotify::Connect sp;
    char spId[64] = {};
    bool spConfigured = false;
    std::chrono::steady_clock::time_point drawnAt{};  // launcher en son ne zaman çizildi (yoklama hızı)
    // Oyun köprüsü
    music::GameLink link;
    std::string lastLine;
    std::chrono::steady_clock::time_point lastSend{};
    bool wasPlaying = false;
};

void music_bar(App& a);   // ui_shell.cpp: içerik alanının altında
void page_music(App& a);
void music_tick(App& a);  // main.cpp döngüsü
bool music_active(App& a);  // çalıyor ya da oyun köprüsü açık: döngü 0,5 sn'de bir uyansın
void music_stop(App& a);  // kapanışta
void music_demo(App& a, const fs::path& folder);
void spotify_demo(App& a, const std::string& mode);  // --shot --spotify-demo setup|connected (ağ yok, örnek durum)  // --shot --music-demo: klasörü tarar, ilk parçayı çalar
// OYNA: hybridengine.properties'e yazılacak music.* anahtarları (köprüyü gerekirse açar).
std::vector<std::pair<const char*, std::string>> music_props(App& a);


} // namespace hl
