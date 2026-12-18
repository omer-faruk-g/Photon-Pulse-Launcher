// ui_shell.h — v6.3 Pro Client ana çerçevesi: ince dikey ikon menüsü (8 bölüm, üzerine gelince etiket), en altta
// hesap kutusu, içerik üstünde kategori çubuğu, yönlü 150 ms sayfa geçişi ve Ayarlar alt sekmeleri.
// Bölümler: Oyna, Modlar, Katalog Pazarı, Görünüm, LAN ve Fair-Play, Performans, Güvenlik (PPLG), Ayarlar (Genel, Hesaplar).
#pragma once
#include "app.h"

namespace hl {

struct Shell {
    int    section = 0;     // kSections dizini
    int    sub = 0;         // Ayarlar alt sekmesi (0 Genel, 1 Hesaplar)
    int    from = 0;        // geçişin yönü için önceki bölüm
    double at = -1.0;       // son bölüm değişimi (ImGui zamanı)
};

void shell_draw(App& a, Shell& s, bool instant);
// --shot <sekme>: 0 Oyna, 1 Görünüm, 2 Ayarlar, 3 Performans, 4 Modlar, 5 Hesaplar, 6 LAN ve Fair-Play (eski Arkadaşlar),
// 7 Katalog Pazarı, 8 Güvenlik (PPLG), 9 Müzik. Eski numaralar korunur.
void shell_select_shot(Shell& s, int shotTab);
// v5.1: geçerli sayfanın içeriğini yeniden soldurarak getirir (kategori değişimi gibi sayfa içi geçişler için).
void shell_pulse();
// v6.3 test: bölüm sayısı ve adı (menü/sayfa eşlemesi testi).
void shell_open_music();  // v7.3 mini oynatıcı barından Müzik sayfasına
int         shell_section_count();
const char* shell_section_key(int i);  // çevrilmemiş Türkçe ad

} // namespace hl
