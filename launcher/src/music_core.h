// music_core.h — v7.3 Müzik Merkezi'nin saf (ses aygıtı ve ağ gerektirmeyen) parçaları: istasyon listesi, ICY ayırıcı,
// iş parçacıkları arası bayt kuyruğu, yeniden bağlanma gecikmesi. Birim testleri: tests/music_test.cpp.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "platform.h"

namespace hl::music {

// Hazır radyo istasyonu. url her zaman https:// ve MP3 akışıdır (AAC çözülemez).
struct Station {
    std::string id;        // kalıcı kimlik (launcher.json musicStation), [a-z0-9-]
    std::string name;      // görünen ad
    std::string vibe;      // lofi | synthwave | gaming | focus
    std::string url;       // akış adresi
    std::string homepage;  // kaynağa kredi bağlantısı (arayüzde gösterilir)
};

// Launcher ile gelen liste (her kurulumda aynı). data_dir()/music-stations.json varsa onunla birleştirilir.
const std::vector<Station>& builtin_stations();
// {"stations":[{id,name,vibe,url,homepage}...]} okur. Geçersiz kayıtlar (https olmayan adres, boş ad, kötü kimlik)
// atlanır; hiç geçerli kayıt yoksa ya da JSON bozuksa false.
bool parse_stations(const std::string& json, std::vector<Station>& out, std::string& err);
// extra'daki istasyonları base'e ekler; aynı kimlik varsa extra kazanır. Sıra: base sırası, sonra yeni olanlar.
std::vector<Station> merge_stations(const std::vector<Station>& base, const std::vector<Station>& extra);
const Station* find_station(const std::vector<Station>& list, const std::string& id);
bool valid_station_id(const std::string& id);

// "StreamTitle='Sanatçı - Şarkı';StreamUrl='';" -> "Sanatçı - Şarkı". Başlık yoksa "".
// Başlık içinde tek tırnak olabilir: değer, sonraki "';" dizisine kadar okunur. Kontrol karakterleri atılır, en çok 200 bayt.
std::string icy_title(const std::string& meta);
// "Sanatçı - Şarkı" -> {sanatçı, şarkı}; ayraç yoksa sanatçı boş.
void split_artist_title(const std::string& t, std::string& artist, std::string& title);

// ICY (Shoutcast/Icecast) akışında her metaint bayt sesten sonra 1 uzunluk baytı (x16) ve o kadar meta veri gelir.
// feed() ses baytlarını out'a ekler; yeni bir başlık geldiyse true döner (title()).
class IcyDemux {
public:
    explicit IcyDemux(std::size_t metaint = 0) : metaint_(metaint), left_(metaint) {}
    bool feed(const std::uint8_t* p, std::size_t n, std::vector<std::uint8_t>& out);
    const std::string& title() const { return title_; }

private:
    std::size_t metaint_;
    std::size_t left_;           // sonraki meta bloğuna kadar kalan ses baytı
    int         metaLeft_ = -1;  // -1: ses okunuyor, -2: uzunluk baytı bekleniyor, >=0: kalan meta baytı
    std::string meta_;
    std::string title_;
};

// Tek yazar / tek okur bayt kuyruğu (ağ -> çözücü). write() yer açılana kadar, read() en az 1 bayt gelene kadar bekler.
// close() iki tarafı da uyandırır: write false döner, read kalan veriyi verdikten sonra 0 döner.
class ByteFifo {
public:
    explicit ByteFifo(std::size_t cap) : buf_(cap ? cap : 1) {}
    bool        write(const std::uint8_t* p, std::size_t n);
    std::size_t read(std::uint8_t* p, std::size_t n);
    void        close();
    bool        closed() const;
    std::size_t size() const;

private:
    mutable std::mutex      mu_;
    std::condition_variable cv_;
    std::vector<std::uint8_t> buf_;
    std::size_t head_ = 0, len_ = 0;
    bool closed_ = false;
};

// Kopan akış için bekleme: 1, 2, 4, 8, 16, 30, 30 ... sn (attempt 0'dan başlar).
int reconnect_delay_ms(int attempt);
// Ses kaydırıcısı (0-100) -> kazanç: algıya yakın olsun diye küp eğrisi (50 -> 0.125).
float volume_gain(int percent);
// Yerel müzik klasöründe çalınabilen uzantı mı (mp3, flac, wav; büyük/küçük harf fark etmez).
bool playable_ext(const std::string& filename);

// Kaynak sırasıyla sonraki/önceki indeks (n öğe, döngüsel). n == 0 ise -1.
int step_index(int cur, int n, int dir);
// Bir klasördeki çalınabilir dosyalar, ada göre sıralı (alt klasörler 2 düzeye kadar, en çok 2000 dosya).
std::vector<fs::path> scan_folder(const fs::path& dir);
// Yalnızca YouTube / YouTube Music adresleri tarayıcıda açılır.
bool youtube_url_ok(const std::string& url);

} // namespace hl::music
