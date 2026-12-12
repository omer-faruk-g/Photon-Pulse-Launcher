// ui_shell.h — v3.6 ana çerçeve: cam sol menü (ikonlu 5 bölüm), yönlü sayfa geçişi ve Ayarlar alt sekmeleri.
// Bölümler: Ana Ekran, Modlar, Katalog Pazarı (v4.1), Görünüm, Arkadaşlar, Ayarlar (Genel, Hesaplar, Performans).
#pragma once
#include "app.h"

namespace hl {

struct Shell {
    int    section = 0;     // kSections dizini
    int    sub = 0;         // Ayarlar alt sekmesi
    int    from = 0;        // geçişin yönü için önceki bölüm
    double at = -1.0;       // son bölüm değişimi (ImGui zamanı)
};

void shell_draw(App& a, Shell& s, bool instant);
// --shot <sekme 0-7> eski numaraları: 0 Oyna, 1 Görünüm, 2 Ayarlar, 3 Performans, 4 Modlar, 5 Hesaplar, 6 Arkadaşlar,
// 7 Katalog Pazarı.
void shell_select_shot(Shell& s, int shotTab);
// v5.1: geçerli sayfanın içeriğini yeniden soldurarak getirir (kategori değişimi gibi sayfa içi geçişler için).
void shell_pulse();

} // namespace hl
