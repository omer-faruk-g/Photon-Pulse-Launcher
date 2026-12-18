// music.h — v7.3 Müzik Merkezi ses motoru. Müzik launcher sürecinde çalar (oyun sürecine ses yükü binmez).
// Yol: ağ thread'i (HTTPS akışı + ICY ayırıcı) -> bayt kuyruğu -> çözücü thread'i (miniaudio, MP3/FLAC/WAV ->
// 48 kHz stereo float) -> PCM halkası -> ses kartı geri çağrısı (ses seviyesi; veri yoksa sessizlik, asla beklemez).
// Durunca ses aygıtı kapanır, thread'ler biter: müzik kapalıyken maliyet sıfır.
#pragma once
#include <memory>
#include <string>

#include "music_core.h"
#include "platform.h"

namespace hl::music {

enum class State { Idle, Connecting, Buffering, Playing, Paused, Reconnecting, Ended, Error };
enum class Source { None, Radio, File };

struct NowPlaying {
    State       state = State::Idle;
    Source      source = Source::None;
    std::string stationId;   // radyoda istasyon kimliği
    std::string sourceName;  // istasyon adı ya da dosya adı
    std::string artist, title;
    std::string error;       // State::Error ya da Reconnecting nedeni (Türkçe, kısa)
    double      position = 0, duration = 0;  // saniye (radyoda duration 0 = CANLI)
    unsigned    trackSerial = 0;  // şarkı her değiştiğinde artar (HUD "şarkı değişince göster" için)
};

struct PlayerOptions {
    bool nullBackend = false;  // testler: gerçek ses kartı yerine miniaudio "null" aygıtı
};

class Player {
public:
    explicit Player(PlayerOptions opt = {});
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    // Önceki çalmayı durdurur ve başlatır. Hemen döner; bağlantı/tampon arka planda (snapshot().state).
    void play_station(const Station& st);
    void play_url(const std::string& url, const std::string& name);  // testler ve elle eklenen akışlar
    bool play_file(const fs::path& file, std::string& err);
    void stop();
    // Radyoda duraklatma akışı kapatır, devam en canlı noktadan yeniden bağlanır. Dosyada ses aygıtı durur.
    void set_paused(bool paused);
    void set_volume(int percent);  // 0-100
    int  volume() const;
    NowPlaying snapshot() const;

    struct Impl;

private:
    std::unique_ptr<Impl> d_;
};

const char* state_name(State s);  // "Bağlanıyor" gibi arayüz metni (T() ile çevrilir)

} // namespace hl::music
