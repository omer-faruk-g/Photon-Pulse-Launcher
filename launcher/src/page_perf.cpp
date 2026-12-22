// page_perf.cpp — Performans, Skin ve Ayarlar sayfaları.
#include "app.h"
#include "ui_fx.h"

namespace hl {
using namespace hl::ui;
namespace {

// Oyun penceresi boyutu: launcher.json'a (gameWidth/gameHeight) yazılır, başlatırken --width/--height olur.
struct ResOption {
    const char* label;
    int w, h;
};
constexpr ResOption kResOptions[] = {
    {"Varsayılan (1280x720)", 1280, 720}, {"1920x1080", 1920, 1080}, {"1280x720", 1280, 720},
    {"800x600", 800, 600},                {"640x480", 640, 480},
};
constexpr int kResCount = static_cast<int>(sizeof(kResOptions) / sizeof(kResOptions[0]));

void res_combo(App& a) {
    int cur = -1;  // 1280x720 ilk eşleşen "Varsayılan" olarak görünür (aynı değer)
    for (int i = 0; i < kResCount && cur < 0; ++i)
        if (a.cfg.gameWidth == kResOptions[i].w && a.cfg.gameHeight == kResOptions[i].h) cur = i;
    const std::string other = std::to_string(a.cfg.gameWidth) + "x" + std::to_string(a.cfg.gameHeight);
    row(T("Oyun çözünürlüğü"));
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::BeginCombo("##cozunurluk", cur == 0 ? T("Varsayılan (1280x720)") : cur > 0 ? kResOptions[cur].label : other.c_str())) {
        for (int i = 0; i < kResCount; ++i) {
            if (ImGui::Selectable(i == 0 ? T("Varsayılan (1280x720)") : kResOptions[i].label, i == cur) && i != cur) {
                a.cfg.gameWidth = kResOptions[i].w;
                a.cfg.gameHeight = kResOptions[i].h;
                a.add(config_save(a.cfg) ? std::string("Oyun çözünürlüğü: ") + kResOptions[i].label +
                                               " (sonraki başlatmada geçerli)"
                                         : "launcher.json yazılamadı");
            }
        }
        ImGui::EndCombo();
    }
    hint(T("Oyun penceresinin açılış boyutu. Oyun tam ekran ayarındaysa pencere boyutu kullanılmaz."));
}

} // namespace

// 6.4 ayarları (mod: render/RenderScale okur; oyunda F6 ölçek, F7 CAS) + 6.2 kare üretimi (F8).
// Değer sürüklenirken bellekte tutulur, bırakılınca (ya da -/+ ile) dosyaya yazılır.
void page_perf(App& a) {
    page_header(T("Performans"), T("Değerler serbestçe ayarlanır ve hemen kaydedilir. Etkisi sahneye ve donanıma bağlıdır. Oyundaki FPS göstergesiyle ölçerek karar ver."));
    analysis_card(a);  // v4.0
    ImGui::Dummy(ImVec2(0, 8));
    gfx_card(a);  // v5.0 Grafik Arka Ucu
    ImGui::Dummy(ImVec2(0, 8));
    gfx_profile_card(a);  // v6.3 donanım profili önerisi
    ImGui::Dummy(ImVec2(0, 8));
    Props& r = a.render;
    Props& e = a.eng;
    bool commit = false;

    card_begin("##goruntu", T("Görüntü"), T("Dünya çözünürlüğü ve doku ayarları. Arayüz her zaman tam çözünürlükte çizilir."));
    int scale = std::clamp(parse_int(r.get("render.scale", "100"), 100), kScaleMin, kScaleMax);
    row(T("Render ölçeği"));
    if (slider_int_step("olcek", &scale, kScaleMin, kScaleMax, "%%%d", commit))
        r.set("render.scale", std::to_string(scale));
    if (commit) commit_prop(a, r, a.render_path(), "render.scale", std::to_string(scale));
    hint(T("Düşük ölçek yalnızca GPU darboğazında kare süresini kısaltır. 1.21.7-1.21.8'de F6 hazır basamaklar arasında geçer. 26.4'te değişiklik oyun yeniden açılınca geçerli olur."));

    // 7.8: render.dynamic (mod: render/DynamicRes + core DynResPolicy). Varsayılan kapalı; tavan yukarıdaki ölçek.
    bool dyn = r.get("render.dynamic", "false") == "true";
    row(T("Dinamik çözünürlük"));
    if (ImGui::Checkbox("##dinamik", &dyn)) commit_prop(a, r, a.render_path(), "render.dynamic", dyn ? "true" : "false");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", dyn ? T("Açık") : T("Kapalı"));
    hint(T("Ekran kartı yetişemediğinde dünya çözünürlüğü kendiliğinden %50'ye kadar düşer, rahatlayınca geri yükselir. Hedef FPS sınırın ya da ekran yenileme hızın. Darboğaz işlemcideyse çözünürlüğe dokunulmaz. Yukarıdaki ölçek tavandır. Temporal upscale ile en net sonucu verir. 1.21.7-1.21.8."));

    bool cas = r.get("render.cas", "true") != "false";
    row(T("CAS keskinleştirme"));
    if (ImGui::Checkbox("##cas", &cas)) commit_prop(a, r, a.render_path(), "render.cas", cas ? "true" : "false");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", cas ? T("Açık") : T("Kapalı"));
    float sharp = std::clamp(parse_float(r.get("render.casSharpness", "0.60"), 0.6f), 0.f, 1.f);
    row(T("Keskinlik"));
    ImGui::BeginDisabled(!cas);
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::SliderFloat("##keskinlik", &sharp, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
        r.set("render.casSharpness", fmt2(sharp));
    if (ImGui::IsItemDeactivatedAfterEdit()) commit_prop(a, r, a.render_path(), "render.casSharpness", fmt2(sharp));
    ImGui::EndDisabled();
    hint(T("CAS, ölçek %100'ün altındayken büyütme adımında uygulanır. 1.21.7-1.21.8'de F7 ile açılıp kapanır."));

    // 7.5: render.upscale=cas|temporal (mod: RenderScale + TemporalUpscale). F7: CAS > Temporal > Bilinear.
    bool temporal = r.get("render.upscale", "cas") == "temporal";
    row(T("Temporal upscale"));
    if (ImGui::Checkbox("##taau", &temporal)) commit_prop(a, r, a.render_path(), "render.upscale", temporal ? "temporal" : "cas");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", temporal ? T("Açık") : T("Kapalı"));
    hint(T("Ölçek %100'ün altındayken dünya her karede alt piksel kaydırılarak çizilir ve önceki karelerle birleştirilerek tam çözünürlüğe büyütülür. Aynı ölçekte CAS'tan çok daha net görüntü verir, bu yüzden ölçeği daha da düşürüp FPS kazanabilirsin. El ve arayüz her zaman tam çözünürlükte. 1.21.7-1.21.8."));

    bool autoBias = r.get("render.lodBias", "0") == "auto";
    float bias = autoBias ? 0.f : std::clamp(parse_float(r.get("render.lodBias", "0"), 0.f), 0.f, kBiasMax);
    row(T("Mipmap LOD bias"));
    ImGui::BeginDisabled(autoBias);
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::SliderFloat("##lod", &bias, 0.f, kBiasMax, "%.2f", ImGuiSliderFlags_AlwaysClamp))
        r.set("render.lodBias", fmt2(bias));
    if (ImGui::IsItemDeactivatedAfterEdit()) commit_prop(a, r, a.render_path(), "render.lodBias", fmt2(bias));
    ImGui::EndDisabled();
    ImGui::SameLine(0, 16);
    if (ImGui::Checkbox(T("Otomatik"), &autoBias))
        commit_prop(a, r, a.render_path(), "render.lodBias", autoBias ? "auto" : "0");
    hint(T("Yüksek değer uzak blok dokularını bulanıklaştırır. Otomatik: yük durumuna göre 0-1 arası."));

    bool noStars = r.get("sky.disableStars", "true") != "false";
    row(T("Yıldızları kapat"));
    if (ImGui::Checkbox("##yildiz", &noStars))
        commit_prop(a, r, a.render_path(), "sky.disableStars", noStars ? "true" : "false");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", noStars ? T("Açık") : T("Kapalı"));
    hint(T("Gece gökyüzündeki yıldızlar çizilmez. Güneş, ay ve gün döngüsü değişmez."));

    // launcher.json (benchmarkSkyOnly) asıl kayıt; mod render.properties'teki benchmark.skyOnly'yi okur.
    bool ultra = a.cfg.benchSkyOnly;
    row(T("Benchmark"));
    if (ImGui::Checkbox(T("Ultra benchmark modu (dünya çizimini atla)##ultra"), &ultra)) {
        a.cfg.benchSkyOnly = ultra;
        if (!config_save(a.cfg)) a.add("launcher.json yazılamadı");
        commit_prop(a, r, a.render_path(), "benchmark.skyOnly", ultra ? "true" : "false");
    }
    hint(T("Yalnızca tavan FPS testi içindir. Dünya ve varlık çizimini atlar. Tek oyunculu dünyada varlık, parçacık ve sunucu tick'leri de durur. Oyuncu hareket edebilir."));

    res_combo(a);
    card_end();

    // 7.5 Uzak Ufuk. Mod varsayılanları (HorizonConfig): horizon.enabled=false, horizon.distance=32, horizon.rdCap=8.
    card_begin("##ufuk", T("Uzak Ufuk"),
               T("Görüş mesafesinin ötesini hafif, renkli bir arazi ağıyla çizer. Açıkken gerçek görüş mesafesi bu oturumda düşürülür, uzak manzara kaybolmaz. Sonuç: daha yüksek FPS."));
    bool hz = e.get("horizon.enabled", "false") == "true";
    row(T("Durum"));
    if (ImGui::Checkbox("##ufukon", &hz)) commit_prop(a, e, a.eng_path(), "horizon.enabled", hz ? "true" : "false");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", hz ? T("Açık") : T("Kapalı"));
    ImGui::BeginDisabled(!hz);
    int hdist = std::clamp(parse_int(e.get("horizon.distance", "32"), 32), 12, 96);
    row(T("Ufuk mesafesi"));
    if (slider_int_step("ufukmesafe", &hdist, 12, 96, "%d chunk", commit)) e.set("horizon.distance", std::to_string(hdist));
    if (commit) commit_prop(a, e, a.eng_path(), "horizon.distance", std::to_string(hdist));
    int hcap = std::clamp(parse_int(e.get("horizon.rdCap", "8"), 8), 0, 16);
    row(T("Gerçek mesafe sınırı"));
    if (slider_int_step("ufuksinir", &hcap, 0, 16, hcap == 0 ? T("Dokunma") : "%d chunk", commit))
        e.set("horizon.rdCap", std::to_string(hcap));
    if (commit) commit_prop(a, e, a.eng_path(), "horizon.rdCap", std::to_string(hcap));
    ImGui::EndDisabled();
    hint(T("Ufuk yalnızca daha önce gördüğün yerleri gösterir, sunucuya ek yük bindirmez. Minecraft 1.21.7-1.21.8 ve Sodium gerekir. Sınır 0 ise görüş mesafene dokunulmaz."));
    card_end();

    // Varsayılanlar modunkiyle aynı (HybridEngineClient: framegen.enabled=true, framegen.factor=3).
    card_begin("##kare", T("Kare üretimi"),
               T("FPS ekran yenileme hızının altına düştüğünde aradaki boşluğu ek karelerle doldurur. Kamera dönüşü daha akıcı görünür. Oyunda F8 ile açılıp kapanır."));
    bool fg = e.get("framegen.enabled", "true") == "true";
    row(T("Durum"));
    if (ImGui::Checkbox("##fg", &fg)) commit_prop(a, e, a.eng_path(), "framegen.enabled", fg ? "true" : "false");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", fg ? T("Açık") : T("Kapalı"));
    int factor = std::clamp(parse_int(e.get("framegen.factor", "3"), 3), kFactorMin, kFactorMax);
    row(T("Çarpan"));
    ImGui::BeginDisabled(!fg);
    if (slider_int_step("carpan", &factor, kFactorMin, kFactorMax, "x%d", commit))
        e.set("framegen.factor", std::to_string(factor));
    if (commit) commit_prop(a, e, a.eng_path(), "framegen.factor", std::to_string(factor));
    ImGui::EndDisabled();
    hint(T("FPS ekran hızına ulaşıyorsa ek kare üretilmez. Yalnızca kamera dönüşünü düzeltir, yürüyüş ve hareket eden varlıklar gerçek karelerle ilerler. Girdi gecikmesini azaltmaz. x4 üstünde ek kareler eşit aralıklı dağıtılamaz."));
    card_end();

    // 7.5 (mod varsayılanları HybridEngineClient ile aynı: texture.compress=auto, feature.beInstancing/itemClump/mobLod=true).
    // 7.8: feature.mobInstancing / feature.parallelExtract (varsayılan true).
    card_begin("##fps75", T("Ek FPS kazançları"),
               T("Görüntüyü bozmadan çizim işini azaltan HybridEngine özellikleri. Değişiklik oyun yeniden açılınca geçerli olur."));
    static const char* tcVals[] = {"auto", "on", "off"};
    const char* tcNames[] = {T("Otomatik (büyük paketler)"), T("Her zaman"), T("Kapalı")};
    const std::string curTc = e.get("texture.compress", "auto");
    int tci = 0;
    for (int i = 0; i < 3; ++i)
        if (curTc == tcVals[i]) tci = i;
    row(T("Doku sıkıştırma (BC7)"));
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::Combo("##bc7", &tci, tcNames, 3)) commit_prop(a, e, a.eng_path(), "texture.compress", tcVals[tci]);
    hint(T("Büyük doku paketlerinde blok atlası BC7 ile 4'te 1 VRAM'e indirilir. VRAM yetmiyorsa en büyük seviye hiç yüklenmez. Vanilla 16x dokular birebir kalır."));
    struct Flag { const char* key; const char* id; const char* label; const char* help; };
    const Flag flags[] = {
        {"feature.beInstancing", "##bei", T("Sandık instancing"), T("Kapalı sandık ve ender sandıkları tek GPU çizimiyle çizilir. Çok sandıklı depolarda büyük fark yapar. Açılan sandık normal çizilir.")},
        {"feature.itemClump", "##clump", T("Eşya yığını sınırı"), T("Aynı blokta yığılmış yer eşyası ve XP kürelerinden yalnızca birkaçı çizilir. Mob çiftliklerinde fark yapar.")},
        {"feature.mobLod", "##moblod", T("Uzak mob ayrıntısı"), T("32 bloktan uzak moblarda zırh ve eldeki eşya, 48 bloktan uzakta isim etiketi çizilmez. Oyunculara dokunulmaz.")},
        {"feature.mobInstancing", "##mobinst", T("Mob instancing"), T("Aynı türdeki mobların gövdeleri tek GPU çizimiyle çizilir. Mob çiftliklerinde ve kalabalık köylerde büyük fark yapar. Zırh, eşya ve diğer katmanlar normal çizilir.")},
        {"feature.parallelExtract", "##paralel", T("Çok çekirdekli hazırlık"), T("Kalabalık sahnelerde mobların çizime hazırlanması birkaç işlemci çekirdeğine paylaştırılır. 2 çekirdekli işlemcilerde kendiliğinden kapalıdır.")},
    };
    for (const Flag& f : flags) {
        bool on = e.get(f.key, "true") != "false";
        row(f.label);
        if (ImGui::Checkbox(f.id, &on)) commit_prop(a, e, a.eng_path(), f.key, on ? "true" : "false");
        ImGui::SameLine();
        ImGui::TextDisabled("%s", on ? T("Açık") : T("Kapalı"));
        hint(f.help);
    }
    card_end();

    // Mod varsayılanı present.limit=auto (HybridEngineClient). Listede olmayan elle yazılmış Hz değeri korunur.
    card_begin("##sinir", T("Ekrana gönderim sınırı"),
               T("VSync kapalıyken ekrana gönderimi ekran yenileme hızıyla sınırlar. Açıkken kare üretimi yalnızca FPS bu sınırın altına düşünce çalışır."));
    static const char* limits[] = {"0", "auto", "60", "120", "144", "240"};
    const char* limitNames[] = {T("Kapalı"), T("Otomatik (ekran Hz)"), "60 Hz", "120 Hz", "144 Hz", "240 Hz"};
    const std::string curLimit = e.get("present.limit", "auto");
    int li = -1;
    for (int i = 0; i < 6; ++i)
        if (curLimit == limits[i]) li = i;
    row(T("Sınır"));
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::Combo("##sinir", &li, limitNames, 6)) commit_prop(a, e, a.eng_path(), "present.limit", limits[li]);
    if (li < 0) hint((Ts("Dosyadaki özel değer: ") + curLimit).c_str());
    card_end();

    // Mod varsayılanları: bg.gameMode=false, bg.whitelist="" (HybridEngineClient). Beyaz liste odak çıkınca yazılır.
    card_begin("##oyunmodu", T("Oyun Modu"),
               T("Oyun öndeyken tarayıcı, başlatıcı ve güncelleyiciler askıya alınır. Ses çalanlar, müzik uygulamaları ve beyaz listedekilere dokunulmaz. Oyundan çıkınca hepsi çözülür."));
    bool gm = e.get("bg.gameMode", "false") == "true";
    row(T("Arka planı dondur"));
    if (ImGui::Checkbox("##gm", &gm)) commit_prop(a, e, a.eng_path(), "bg.gameMode", gm ? "true" : "false");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", gm ? T("Açık") : T("Kapalı"));
    static char wl[512];
    static bool wlInit = false;
    if (!wlInit) std::snprintf(wl, sizeof(wl), "%s", e.get("bg.whitelist", "").c_str()), wlInit = true;
    row(T("Beyaz liste"));
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##wl", "ornek.exe, baska.exe", wl, sizeof(wl));
    if (ImGui::IsItemDeactivatedAfterEdit()) commit_prop(a, e, a.eng_path(), "bg.whitelist", wl);
    if (e.get("bg.enabled", "true") == "false") {
        ImGui::Indent(kLabelW - kCardPadX);
        ImGui::TextColored(kWarn, "%s", T("bg.enabled=false: Oyun Modu etkisiz."));
        ImGui::Unindent(kLabelW - kCardPadX);
    }
    card_end();

    card_begin("##modpack", T("Kilitli modpack"),
               T("OYNA'ya basınca otomatik doğrulanır ve onarılır. Fazla jar'lar silinmez: mods/.hybrid_disabled/"));
    const PackStatus& st = a.pack;
    ImGui::TextColored(st.clean() ? kOk : kWarn, "%s", modpack_summary(st).c_str());
    if (ImGui::Button(T("Doğrula"), ImVec2(110, 0))) a.check_pack();
    ImGui::SameLine();
    ImGui::BeginDisabled(!st.hasManifest || st.clean());
    if (ImGui::Button(T("Onar"), ImVec2(110, 0))) {
        std::string err;
        a.add(modpack_repair(P(a.cfg.gameDir), a.pack, err) ? "Modpack onarıldı: " + modpack_summary(a.pack)
                                                            : "Onarılamadı: " + err);
    }
    ImGui::EndDisabled();
    if (!st.bad.empty() && ImGui::TreeNode("##farkli", "%s (%d)", T("Farklı dosyalar"), static_cast<int>(st.bad.size()))) {
        for (const auto& b : st.bad) ImGui::BulletText("%s", b.c_str());
        ImGui::TreePop();
    }
    card_end();
}

void page_settings(App& a) {
    page_header(T("Ayarlar"), T("Arayüz, dil, oyun yolları ve mod güvenliği."));
    theme_card(a);
    update_card(a);  // v6.5
    card_begin("##yollar", T("Yollar"), T("Java ve oyun yolları. Değerler kurulumda otomatik yazılır. Yalnızca gerekirse değiştir."));
    auto path_row = [](const char* label, const char* id, char* buf, std::size_t n) {
        row(label);
        ImGui::SetNextItemWidth(-1);
        ImGui::InputText(id, buf, n);
    };
    path_row("Java", "##java", a.java, sizeof(a.java));
    path_row(".minecraft", "##mc", a.mcDir, sizeof(a.mcDir));
    path_row(T("Oyun klasörü"), "##oyun", a.gameDir, sizeof(a.gameDir));
    ImGui::Dummy(ImVec2(0, 2));
    if (accent_button(T("Kaydet"), ImVec2(120, 0))) {
        const bool mcChanged = a.cfg.mcDir != a.mcDir;
        a.cfg.java = a.java, a.cfg.mcDir = a.mcDir, a.cfg.homeGameDir = a.gameDir;
        category_apply(a.cfg, a.cfg.activeCategory);  // kategori klasörleri .minecraft'a göre yeniden hesaplanır
        a.add(config_save(a.cfg) ? "Ayarlar kaydedildi: " + U(config_path()) : "Ayarlar yazılamadı");
        if (mcChanged) a.load_accounts();  // hesap dosyası .minecraft altında
    }
    muted_wrapped((Ts("Ayar dosyası: ") + U(config_path())).c_str());
    muted_wrapped((Ts("Günlükler ve tanı dosyaları: ") + U(data_dir())).c_str());  // v6.1
    card_end();

    card_begin("##dil", T("Dil"), T("Arayüz dili. Türkçe dışındaki diller ilk seçimde Google çeviri ile bir kez çevrilir ve bu bilgisayarda saklanır."));
    row(T("Arayüz dili"));
    const char* curName = a.cfg.language.c_str();
    for (int i = 0; i < kLangCount; ++i)
        if (a.cfg.language == kLangs[i].code) curName = kLangs[i].name;
    ImGui::SetNextItemWidth(kCtrlW);
    ImGui::BeginDisabled(a.job.busy());
    if (ImGui::BeginCombo("##dil", curName, ImGuiComboFlags_HeightLarge)) {
        for (int i = 0; i < kLangCount; ++i)
            if (ImGui::Selectable(kLangs[i].name, a.cfg.language == kLangs[i].code) && a.cfg.language != kLangs[i].code)
                a.set_language(kLangs[i].code, false);
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (a.cfg.language != "tr" && a.langMissing > 0) {
        hint((std::to_string(a.langMissing) + " " + T("metin henüz çevrilmedi.")).c_str());
        row("");
        ImGui::BeginDisabled(a.job.busy());
        if (ImGui::Button(T("Çeviriyi güncelle"), ImVec2(200, 0))) a.set_language(a.cfg.language, true);
        ImGui::EndDisabled();
    }
    muted_wrapped((Ts("Çeviri dosyası: ") + U(i18n_path(a.cfg.homeGameDir, a.cfg.language))).c_str());
    card_end();

    card_begin("##modguvenlik", T("Mod güvenliği"),
               T("OYNA'dan önce mod klasöründeki jar'lar Modrinth'te SHA-512 ile aranır. Bulunamayan mod için VirusTotal kendi tarayıcında açılır. API anahtarı ya da ara sunucu kullanılmaz."));
    bool ask = a.cfg.askVirusTotal;
    row(T("VirusTotal sorusu"));
    if (ImGui::Checkbox("##vtsor", &ask)) {
        a.cfg.askVirusTotal = ask;
        if (ask) a.vtSkipSession = false;
        a.add(config_save(a.cfg) ? std::string("VirusTotal sorusu: ") + (ask ? "açık" : "kapalı")
                                 : std::string("launcher.json yazılamadı"));
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", ask ? T("Açık") : T("Kapalı"));
    row(T("Onaylı modlar"));
    ImGui::Text("%d", static_cast<int>(a.cfg.approvedMods.size()));
    ImGui::SameLine(0, 16);
    ImGui::BeginDisabled(a.cfg.approvedMods.empty());
    if (ImGui::Button(T("Onayları temizle"))) {
        a.cfg.approvedMods.clear();
        a.add(config_save(a.cfg) ? "Onaylı mod listesi temizlendi. Bir sonraki OYNA'da yeniden sorulur."
                                 : "launcher.json yazılamadı");
    }
    ImGui::EndDisabled();
    card_end();
}

} // namespace hl
