// page_lan.cpp — v6.3 "LAN ve Fair-Play" sayfası: dünya sahibi için isteğe bağlı PPL Fair-Play anahtarı, ardından
// v3.4 arkadaşlar ve modsuz LAN paylaşımı kartları. Fair-Play yalnızca LAN'a açılan dünyada, dünya sahibinin
// HybridEngine modu içinde çalışır; tek oyunculuda ve harici sunucularda hiçbir kod yolu devreye girmez.
#include "app.h"
#include "ui_fx.h"

namespace hl {
using namespace hl::ui;

namespace {

void fairplay_card(App& a) {
    const std::string mc = a.cfg.selMc.empty() ? std::string(kHomeMc) : a.cfg.selMc;
    const bool home = (mc == "1.21.7" || mc == "1.21.8") && (active_target(a.cfg).home || !a.cfg.catLegacy);
    card_begin("##fairplay", T("PPL Fair-Play (Adil Oyun Kilidi)"),
               T("LAN'a açtığın dünyada isteğe bağlı koruma. Açıkken bağlanan arkadaşın HybridEngine'i yüklü modlarının listesini gönderir. Listede bilinen bir hile modu varsa bağlantı reddedilir ve hangi modu kapatması gerektiği söylenir. Kimsenin dosyasına dokunulmaz."));
    ImGui::BeginDisabled(!home);
    bool on = a.cfg.fairPlay;
    if (ImGui::Checkbox(T("Fair-Play açık"), &on)) {
        a.cfg.fairPlay = on;
        config_save(a.cfg);
        // Hemen hybridengine.properties'e yazılır: dünya zaten LAN'a açıksa da sonraki bağlantıdan itibaren geçerlidir.
        commit_prop(a, a.eng, a.eng_path(), "fairplay.enabled", on ? "true" : "false");
        a.add(on ? "PPL Fair-Play açıldı (LAN dünyası)" : "PPL Fair-Play kapatıldı");
    }
    ImGui::EndDisabled();
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::BulletText("%s", T("Engellenenler: Wurst, Meteor, Aristois, LiquidBounce, Impact, Future ve bilinen X-Ray, KillAura, Fly, Reach modları."));
    ImGui::BulletText("%s", T("Dünya sahibinin oyunu konukların hızını, uçmasını ve vuruş menzilini hafifçe denetler. İhlalde oyuncu geri çekilir, tekrarlarsa atılır."));
    ImGui::BulletText("%s", T("HybridEngine yüklü olmayan arkadaşlar Fair-Play açıkken katılamaz."));
    // v7.7 hile damgası: modun içeriğinden parmak izi; ad değişse de tanınır.
    ImGui::BulletText("%s", T("Hile damgası: her modun içeriğinden bir parmak izi çıkar. Adı, kimliği ya da dosya adı değiştirilmiş bir hile de damgasından tanınır ve konuk bu dünyadan doğrudan yasaklanır."));
    ImGui::BulletText("%s", T("Bilinmeyen bir modla gelen olursa oyunda sana tek soru sorulur: Hile mi? HİLE dersen mod damgalanır ve oyuncu yasaklanır, DEĞİL dersen bir daha sorulmaz. Kararlar: /pplfp liste, geri almak: /pplfp sil ve /pardon."));
    muted_wrapped(T("Fair-Play caydırıcıdır, kusursuz bir hile önleyici değildir: modu değiştirilmiş bir istemci sahte liste gönderebilir. Kaynak paketiyle yapılan X-Ray bu yolla görülemez. Yalnızca 1.21.7 HybridEngine kategorilerinde çalışır."));
    if (!home) muted_wrapped(T("Bu kategorinin sürümünde Fair-Play yok. Fair-Play için 1.21.7 ya da 1.21.8 HybridEngine kategorisi seç."));
    card_end();
}

} // namespace

void page_lan(App& a) {
    page_header(T("LAN ve Fair-Play"),
                T("Dünyanı arkadaşlarınla paylaş, istersen PPL Fair-Play ile hile modlarını kapıda durdur."));
    fairplay_card(a);
    friends_body(a);
}

} // namespace hl
