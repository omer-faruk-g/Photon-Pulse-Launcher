// ui_fx.h — v3.6/v5.1 görsel efektler: organik lekeli zemin ve buzlu cam (ui_backdrop.cpp, önceden bulanıklaştırılmış
// iki küçük doku), çok katmanlı yumuşak gölgeler, cam paneller, 150 ms geçişler, hover yükselmesi, klavye odak halkası
// ve OYNA butonunun ışık geçişi. Ek shader yok.
//
// Boşta sıfır maliyet: animasyonlar yalnızca bir değer hedefine yaklaşırken kare ister (animating()). Zamanlı efektler
// (OYNA ışığı) bir sonraki başlangıç anını wake_in() ile bildirir; ana döngü o ana kadar uyur. Oyun açıkken
// set_paused(true): tüm geçişler anında biter, zamanlı efektler hiç kare istemez.
#pragma once
#include "imgui.h"
#include "ui_icons.h"

namespace hl::ui::fx {

void   begin_frame();          // her karenin başında (NewFrame'den sonra)
bool   animating();            // bu karede süren bir geçiş var: bir sonraki kare beklenmeden çizilmeli
double wake_in();              // bir sonraki zamanlı efekte kalan saniye (yoksa çok büyük)
void   wake_at(double t);      // glfw/ImGui zamanında t anında bir kare iste
void   set_paused(bool p);     // oyun açık / pencere gizli: animasyon yok
bool   paused();
void   set_focused(bool f);    // pencere odakta değilse zamanlı efektler (OYNA ışığı) hiç kare istemez

float ease_out(float t);  // kübik ease-out, t 0..1
// Kimliğe bağlı yumuşak değer: hedefe üstel olarak yaklaşır (ease-out). speed: saniyede ~yakınsama hızı.
float tween(ImGuiID id, float target, float speed = 14.f);
float tween(const char* key, float target, float speed = 14.f);

// Süreli geçiş: `at` anından bu yana geçen sürenin ease-out ilerlemesi (0..1). Sürerken kare ister. Duraklatılmışken 1.
float progress(double at, float seconds);
inline constexpr float kFade = 0.15f;  // v5.1 sayfa, sekme ve kategori geçişi (s)

// Arka plan: tema zemini + yumuşak organik vurgu lekeleri (doku; boyut/tema değişince yeniden üretilir).
void backdrop(ImDrawList* dl, ImVec2 a, ImVec2 b);
void backdrop_invalidate();
// Buzlu cam: zeminin bulanık kopyasından a-b kutusunun altına düşen parça.
void frost(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding);
// Klavye odak halkası (yalnızca klavyeyle gezinirken, son öğe odaktaysa): 2 px, 2 px dış boşluk, vurgu metin tonu.
void focus_ring(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding);
// Çok katmanlı yumuşak gölge (a-b kutusunun altına, aşağı kaydırılmış). lift 0..1: hover'da biraz büyür.
void shadow(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float lift = 0.f);
// Cam panel: yarı saydam dolgu + üst kenarda ince ışık çizgisi + 1 px kenarlık. glow 0..1: kenarlık vurguya döner.
// fill verilmezse kart camı: altına buzlu zemin parçası çizilir.
void glass(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float glow = 0.f, ImVec4 fill = ImVec4(0, 0, 0, -1));

// Hover'da 2 px yükselen, gölgesi büyüyen buton (basınca hafifçe küçülür). accent: dolgu vurgu rengi; icon: metnin solunda vektör ikon.
bool button(const char* label, ImVec2 size, bool accent = false, Icon icon = Icon::None);
// Ana OYNA butonu: vurgu degradesi + ışık geçişi (pencere odaktayken 6 s'de bir, hover'da 2 s) + basınca küçülme.
bool play_button(const char* label, ImVec2 size);
// Bölmeli sekme seçici: cam şerit + seçili sekmeye ease-out ile kayan vurgulu zemin. icons nullptr olabilir.
// Seçim değişirse true döner (sel güncellenir).
bool segmented(const char* id, const char* const* labels, const Icon* icons, int n, int& sel);
// Vurgu rengi örneği (yuvarlak). selected: halka + onay işareti.
bool swatch(const char* id, ImVec4 color, bool selected, float diameter = 34.f);

} // namespace hl::ui::fx
