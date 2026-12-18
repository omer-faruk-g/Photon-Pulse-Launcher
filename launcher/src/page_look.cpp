// page_look.cpp — v3.5 Görünüm (Skin & Pelerin) sekmesi.
//   Stüdyo : PNG yükle, kullanıcı adıyla ara, yerel kütüphane, PPL pelerinleri, 2B/3B önizleme,
//            imzalı doku (MineSkin) ve Microsoft hesabına resmi yükleme.
//   Editör : mevcut 64x64 piksel editörü (skin.cpp).
// Ağ işleri tek seferlik Job içinde; oyun açıkken bu sayfa hiçbir şey çalıştırmaz.
#include <memory>

#include "app.h"
#include "ui_fx.h"
#include "sha256.h"
#include "skinnet.h"

namespace hl {
using namespace ui;
namespace {

// PPL pelerin adları T() tablosunda dursun diye burada da yazılı (skinlib.cpp ile aynı sıra).
const char* cape_label(int i) {
    switch (i) {
    case 0: return T("Photon Nabız");
    case 1: return T("Zümrüt Şerit");
    case 2: return T("Yakut Çapraz");
    case 3: return T("Gece Yıldızı");
    case 4: return T("Obsidyen Çerçeve");
    default: return ppl_cape_name(i);
    }
}

fs::path hybrid_dir(const App& a) { return P(a.cfg.homeGameDir) / "hybridengine"; }

const Account* msa_account(const App& a) {
    const Account* acc = a.accs.active_account();
    return acc && acc->type == AccType::Microsoft ? acc : nullptr;
}

void refresh_library(App& a) {
    a.look.lib = skin_library(a.cfg.mcDir);
    a.look.rawSha.clear();  // imzalı doku durumu yeniden okunsun
}

// Geçerli skinin PNG özeti (kütüphane anahtarı) ve imzalı dokusu; yalnızca pikseller değişince hesaplanır.
const std::string& cur_sha(App& a) {
    Sha256 h;
    h.update(a.skin.px, sizeof(a.skin.px));
    std::string raw = h.hex();
    if (raw != a.look.rawSha) {
        a.look.rawSha = std::move(raw);
        a.look.pngSha = sha256_bytes(a.skin.png_bytes());
        a.look.curSigned = SignedTexture{};
        signed_load(a.cfg.mcDir, a.look.pngSha, a.look.curSigned);
    }
    return a.look.pngSha;
}

// Seçili pelerini önizlemeye yükler.
void apply_cape_preview(App& a) {
    const int i = ppl_cape_index(a.cfg.capeId);
    if (i < 0) return a.skin.clear_cape();
    std::uint8_t px[kCapeW * kCapeH * 4];
    ppl_cape_pixels(i, px);
    a.skin.set_cape(px);
}

void init(App& a) {
    if (a.look.inited) return;
    a.look.inited = true;
    std::snprintf(a.look.keyBuf, sizeof(a.look.keyBuf), "%s", a.accs.mineskinKey.c_str());
    apply_cape_preview(a);
    refresh_library(a);
}

// look.properties: modun okuduğu pelerin + imzalı skin adresi (SkinsRestorer köprüsü).
void write_look(App& a) {
    LookFile f;
    f.cape = a.skin.hasCape;
    f.model = a.skin.slim ? "slim" : "classic";
    f.srBridge = a.cfg.srBridge;
    f.hub = a.cfg.friendHub;
    SignedTexture t;
    if (signed_load(a.cfg.mcDir, sha256_bytes(a.skin.png_bytes()), t)) f.skinUrl = t.url;  // kayıt anında (seyrek)
    if (!write_text(hybrid_dir(a) / "look.properties", look_properties(f))) a.add("look.properties yazılamadı");
}

// Microsoft belirteci yenilenmiş olabilir: hesap dosyasına geri yazılır (OYNA'daki gibi).
void store_account(App& a, const Account& acc) {
    if (Account* cur = a.accs.find(acc.id); cur && (cur->mcToken != acc.mcToken || cur->msRefresh != acc.msRefresh)) {
        *cur = acc;
        a.save_accounts();
    }
}

// Diğer PPL oyuncularının pelerinleri için tüm PPL pelerin dokuları modun okuyacağı yere yazılır (bir kez).
void write_cape_presets(App& a) {
    const fs::path dir = hybrid_dir(a) / "capes";
    std::error_code ec;
    fs::create_directories(dir, ec);
    for (int i = 0; i < ppl_cape_count(); ++i) {
        const fs::path p = dir / (std::string(ppl_cape_key(i)) + ".png");
        if (fs::exists(p, ec)) continue;
        SkinEditor tmp;  // yalnızca PNG kodlayıcısı için
        std::uint8_t px[kCapeW * kCapeH * 4];
        ppl_cape_pixels(i, px);
        tmp.set_cape(px);
        std::string err;
        if (!tmp.save_cape_png(U(p), err)) a.add(err);
    }
}

// Görünüm arkadaş sunucusunda yayınlanır (ya da kapalıysa kaldırılır). Arka plan kuyruğunda, arayüzü bekletmez.
void publish_look(App& a, bool remove) {
    if (a.cfg.friendHub.empty()) return;
    auto h = social_hub(a);
    LookPublish l;
    l.name = a.cfg.username;
    if (!remove) {
        l.model = a.skin.slim ? "slim" : "classic";
        l.png = a.skin.png_bytes();
        const int ci = ppl_cape_index(a.cfg.capeId);
        l.capeId = ci < 0 ? "" : ppl_cape_key(ci);
    }
    a.social.q.post([h, l, &a]() -> BgQueue::Done {
        std::string err;
        const bool ok = h->publish_look(l, err);
        return [&a, ok, err, remove = l.png.empty()] {
            if (!ok) a.look.status = err, a.add("Görünüm yayınlanamadı: " + err);
            else a.add(remove ? "Görünüm PPL sunucusundan kaldırıldı" : "Görünüm PPL oyuncularıyla paylaşıldı");
        };
    });
}

void search_user(App& a) {
    auto png = std::make_shared<std::string>();
    auto slim = std::make_shared<bool>(false);
    auto err = std::make_shared<std::string>();
    const std::string name = a.look.searchName;
    a.job.start(T("Skin aranıyor"), [name, png, slim, err](Job&) { return mojang_skin_by_name(name, *png, *slim, *err); },
                [&a, name, png, slim, err](bool ok) {
                    if (!ok) return a.add("Skin bulunamadı: " + *err), void(a.look.status = *err);
                    std::string e;
                    if (!a.skin.load_png_mem(*png, e)) return a.add(e), void(a.look.status = e);
                    a.skin.slim = *slim;
                    std::snprintf(a.look.label, sizeof(a.look.label), "%s", name.c_str());
                    a.look.status = Ts("Yüklendi: ") + name + Ts(". Kullanmak için 'Oyuna kaydet'.");
                    a.add("Skin indirildi: " + name + (*slim ? " (slim)" : " (classic)"));
                });
}

void make_signed(App& a) {
    look_save(a);  // oyundaki skin ile imzalanan aynı olsun
    const std::string png = a.skin.png_bytes(), sha = sha256_bytes(png);
    SignedTexture cached;
    if (signed_load(a.cfg.mcDir, sha, cached)) return a.add("İmzalı doku zaten hazır: " + cached.url);
    auto out = std::make_shared<SignedTexture>();
    auto err = std::make_shared<std::string>();
    a.job.start(T("İmzalı doku oluşturuluyor (MineSkin)"),
                [png, slim = a.skin.slim, key = a.accs.mineskinKey, name = std::string(a.look.label), out, err](Job& j) {
                    return mineskin_generate(png, slim, key, name, *out, j, *err);
                },
                [&a, sha, out, err](bool ok) {
                    if (!ok) return a.add("MineSkin: " + *err), void(a.look.status = *err);
                    signed_save(a.cfg.mcDir, sha, *out);
                    write_look(a);
                    refresh_library(a);
                    a.look.status = Ts("İmzalı doku hazır: ") + out->url;
                    a.add("İmzalı doku hazır (MineSkin): " + out->url);
                });
}

void msa_upload(App& a) {
    const Account* cur = msa_account(a);
    if (!cur) return;
    look_save(a);
    const std::string png = a.skin.png_bytes(), sha = sha256_bytes(png);
    auto acc = std::make_shared<Account>(*cur);
    auto sig = std::make_shared<SignedTexture>();
    auto err = std::make_shared<std::string>();
    a.job.start(T("Microsoft hesabına yükleniyor"),
                [png, slim = a.skin.slim, cid = ms_client_id(a.cfg.msClientId), acc, sig, err](Job& j) {
                    j.stage("Microsoft oturumu denetleniyor");
                    if (!ms_refresh_if_needed(cid, *acc, *err)) return false;
                    j.stage("Skin yükleniyor");
                    if (!msa_upload_skin(*acc, png, slim, *err)) return false;
                    std::string e2;  // imzalı profil gecikebilir: başarısızlık yüklemeyi bozmaz
                    if (!msa_signed_texture(*acc, *sig, e2)) *sig = SignedTexture{};
                    return true;
                },
                [&a, sha, acc, sig, err](bool ok) {
                    store_account(a, *acc);
                    if (!ok) return a.add("Microsoft skin yüklemesi: " + *err), void(a.look.status = *err);
                    if (sig->valid()) signed_save(a.cfg.mcDir, sha, *sig), write_look(a), refresh_library(a);
                    a.look.status = T("Skin Microsoft hesabına yüklendi. Tüm sunucularda görünür.");
                    a.add("Skin Microsoft hesabına yüklendi (" + acc->name + ")");
                });
}

void msa_capes(App& a, const std::string* setId) {
    const Account* cur = msa_account(a);
    if (!cur) return;
    auto acc = std::make_shared<Account>(*cur);
    auto capes = std::make_shared<std::vector<MsCape>>();
    auto err = std::make_shared<std::string>();
    const bool set = setId != nullptr;
    const std::string id = set ? *setId : "";
    a.job.start(T("Mojang pelerinleri"),
                [cid = ms_client_id(a.cfg.msClientId), acc, capes, err, set, id](Job&) {
                    if (!ms_refresh_if_needed(cid, *acc, *err)) return false;
                    if (set && !msa_set_cape(*acc, id, *err)) return false;
                    std::string url;
                    bool slim = false;
                    return msa_profile(*acc, url, slim, *capes, *err);
                },
                [&a, acc, capes, err, set](bool ok) {
                    store_account(a, *acc);
                    if (!ok) return a.add("Mojang pelerinleri: " + *err), void(a.look.status = *err);
                    a.look.msCapes = *capes;
                    a.look.msCapesLoaded = true;
                    if (set) a.add("Mojang pelerini güncellendi");
                });
}

// ---- Arayüz parçaları ----
void source_card(App& a) {
    LookUi& l = a.look;
    card_begin("##kaynak", T("Skin kaynağı"));
    ImGui::BeginDisabled(a.job.busy());
    muted_wrapped(T("Bilgisayardan PNG (ya da pencereye sürükle-bırak)"));  // v5.1: dar sütunda kırpılmasın
    ImGui::SetNextItemWidth(-90);
    ImGui::InputTextWithHint("##png", T("PNG yolu"), l.pngPath, sizeof(l.pngPath));
    ImGui::SameLine();
    if (ImGui::Button(T("Yükle##png"), ImVec2(-1, 0))) {
        std::string err;
        l.status = a.skin.load_png(l.pngPath, err) ? std::string(T("Yüklendi")) : err;
        if (err.empty()) std::snprintf(l.label, sizeof(l.label), "%s", U(P(l.pngPath).stem()).c_str());
    }
    ImGui::Spacing();
    ImGui::TextDisabled("%s", T("Kullanıcı adıyla ara (Mojang)"));
    ImGui::SetNextItemWidth(-90);
    const bool enter = ImGui::InputTextWithHint("##ara", T("Oyuncu adı"), l.searchName, sizeof(l.searchName),
                                                ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if ((ImGui::Button(T("Ara"), ImVec2(-1, 0)) || enter) && l.searchName[0]) search_user(a);
    ImGui::EndDisabled();

    ImGui::Spacing();
    ImGui::TextDisabled("%s (%d)", T("Kütüphane"), static_cast<int>(l.lib.size()));
    ImGui::BeginChild("##kutuphane", ImVec2(0, 150), ImGuiChildFlags_Borders);
    const std::string curSha = cur_sha(a);
    for (std::size_t i = 0; i < l.lib.size(); ++i) {
        const SkinItem& it = l.lib[i];
        ImGui::PushID(static_cast<int>(i));
        const bool sel = it.sha256 == curSha;
        const float right = ImGui::GetWindowContentRegionMax().x;
        if (ImGui::Selectable(it.label.c_str(), sel, 0, ImVec2(right - 110, 0))) {
            std::string png, err;
            if (read_text(it.png, png) && a.skin.load_png_mem(png, err))
                std::snprintf(l.label, sizeof(l.label), "%s", it.label.c_str()), l.status.clear();
            else l.status = err.empty() ? T("Dosya okunamadı") : err;
        }
        if (it.signedReady) {
            ImGui::SameLine(right - 90);
            ImGui::TextColored(kOk, "%s", T("imzalı"));
        }
        ImGui::SameLine(right - 20);
        if (ImGui::SmallButton("x")) {
            skin_remove(a.cfg.mcDir, it.sha256);
            ImGui::PopID();
            refresh_library(a);
            break;
        }
        ImGui::PopID();
    }
    if (l.lib.empty()) ImGui::TextDisabled("%s", T("Kaydettiğin skinler burada saklanır."));
    ImGui::EndChild();
    card_end();
}

void cape_card(App& a) {
    card_begin("##pelerin", T("Pelerin"), T("PPL pelerinleri yalnızca HybridEngine modu yüklü oyuncularda görünür."));
    int cur = ppl_cape_index(a.cfg.capeId);
    auto choose = [&](int i) {
        a.cfg.capeId = i < 0 ? "" : std::string("ppl:") + ppl_cape_key(i);
        config_save(a.cfg);
        apply_cape_preview(a);
        a.skin.changed = true;  // OYNA öncesi look.properties/cape.png yazılsın
    };
    if (ImGui::RadioButton(T("Pelerin yok"), cur < 0)) choose(-1);
    for (int i = 0; i < ppl_cape_count(); ++i)
        if (ImGui::RadioButton(cape_label(i), cur == i)) choose(i);
    ImGui::Checkbox(T("Önizlemede göster"), &a.skin.showCape);

    if (const Account* acc = msa_account(a)) {
        ImGui::SeparatorText(T("Mojang pelerinlerim"));
        ImGui::BeginDisabled(a.job.busy());
        if (!a.look.msCapesLoaded) {
            if (ImGui::Button(T("Hesabımdaki pelerinleri getir"))) msa_capes(a, nullptr);
        } else {
            if (a.look.msCapes.empty()) ImGui::TextDisabled("%s", T("Bu hesapta Mojang pelerini yok."));
            for (const MsCape& c : a.look.msCapes) {
                ImGui::PushID(c.id.c_str());
                if (ImGui::RadioButton(c.alias.c_str(), c.active) && !c.active) msa_capes(a, &c.id);
                ImGui::PopID();
            }
            if (ImGui::Button(T("Mojang pelerinini gizle"))) {
                const std::string none;
                msa_capes(a, &none);
            }
        }
        ImGui::EndDisabled();
        muted_wrapped((Ts("Hesap: ") + acc->name).c_str());
    }
    card_end();
}

void publish_card(App& a) {
    LookUi& l = a.look;
    card_begin("##yayin", T("Oyunda ve sunucularda"));
    ImGui::SetNextItemWidth(220);
    ImGui::InputTextWithHint("##etiket", T("Kütüphane adı"), l.label, sizeof(l.label));
    ImGui::SameLine();
    ImGui::BeginDisabled(a.job.busy());
    if (accent_button(a.skin.changed ? T("Oyuna kaydet *##lk") : T("Oyuna kaydet##lk"), ImVec2(160, 0))) look_save(a);
    ImGui::EndDisabled();
    muted_wrapped(T("Kendi ekranında her zaman görünür (HybridEngine modu)."));
    ImGui::Spacing();

    const Account* msa = msa_account(a);
    ImGui::BeginDisabled(a.job.busy());
    if (msa) {
        if (ImGui::Button(T("Microsoft hesabıma yükle"), ImVec2(260, 0))) msa_upload(a);
        muted_wrapped(T("Resmi yol: skin Mojang hesabına yüklenir ve her sunucuda, her launcher'da görünür."));
    }
    if (ImGui::Button(T("İmzalı doku oluştur (MineSkin)"), ImVec2(260, 0))) make_signed(a);
    ImGui::EndDisabled();
    cur_sha(a);
    if (l.curSigned.valid()) {
        ImGui::TextColored(kOk, "%s", T("Bu skinin imzalı dokusu hazır"));
        ImGui::TextDisabled("%s", l.curSigned.url.c_str());
    }
    bool pub = a.cfg.lookPublish;
    ImGui::BeginDisabled(a.cfg.friendHub.empty());
    if (ImGui::Checkbox(T("PPL oyuncularına göster"), &pub)) {
        a.cfg.lookPublish = pub;
        config_save(a.cfg);
        publish_look(a, !pub);
    }
    ImGui::EndDisabled();
    muted_wrapped(a.cfg.friendHub.empty()
                      ? T("Arkadaş sunucusu ayarlı değil (Arkadaşlar sekmesi). Ayarlanınca PPL oyuncuları birbirinin skin ve pelerinini her sunucuda görür.")
                      : T("Skin ve pelerinin arkadaş sunucusuna gönderilir. HybridEngine modlu PPL oyuncuları seni her sunucuda bu görünümle görür. Mojang skini olan oyuncuların skini değiştirilmez."));
    bool sr = a.cfg.srBridge;
    if (ImGui::Checkbox(T("SkinsRestorer sunucularında otomatik uygula"), &sr)) {
        a.cfg.srBridge = sr;
        config_save(a.cfg);
        write_look(a);
    }
    muted_wrapped(T("Sunucuda SkinsRestorer varsa mod girişte imzalı skini bir kez uygular, o sunucudaki herkes görür."));
    if (ImGui::CollapsingHeader(T("Nerede görünür?"))) {
        muted_wrapped(T("Microsoft hesabı: resmi yüklemeyle her sunucuda görünür."));
        muted_wrapped(T("Şifresiz/Mail/PhotonChat hesabı: online-mode sunuculara zaten giremez. Eklentisiz offline sunucularda diğer oyuncular skini göremez."));
        muted_wrapped(T("SkinsRestorer olan sunucular (çoğu Aternos/cracked): HybridEngine modlu istemci imzalı skini otomatik uygular."));
        muted_wrapped(T("Pelerinler imzalanamaz: PPL pelerinleri yalnızca HybridEngine modunda görünür."));
    }
    if (ImGui::CollapsingHeader(T("MineSkin API anahtarı (isteğe bağlı)"))) {
        ImGui::SetNextItemWidth(320);
        ImGui::InputTextWithHint("##msk", T("Boş: anahtarsız (yavaş kuyruk)"), l.keyBuf, sizeof(l.keyBuf),
                                 ImGuiInputTextFlags_Password);
        ImGui::SameLine();
        if (ImGui::Button(T("Kaydet##msk"))) {
            a.accs.mineskinKey = l.keyBuf;
            a.save_accounts();
            a.add("MineSkin anahtarı şifreli hesap dosyasına kaydedildi");
        }
        muted_wrapped(T("Skinler MineSkin'e 'unlisted' olarak gönderilir. Aynı skin bir kez dönüştürülüp önbelleğe alınır."));
    }
    if (!l.status.empty()) ImGui::TextWrapped("%s", l.status.c_str());
    card_end();
}

void studio(App& a) {
    ImGui::BeginChild("##lsol", ImVec2(380, 0), ImGuiChildFlags_None);
    source_card(a);
    cape_card(a);
    ImGui::EndChild();
    ImGui::SameLine(0, 20);
    ImGui::BeginChild("##lsag", ImVec2(0, 0), ImGuiChildFlags_None);
    ImGui::RadioButton(T("3B"), &a.look.view, 0);
    ImGui::SameLine();
    ImGui::RadioButton(T("2B"), &a.look.view, 1);
    ImGui::SameLine(0, 20);
    bool s = a.skin.slim;
    if (ImGui::Checkbox(T("İnce kol (slim)##look"), &s)) a.skin.slim = s, a.skin.changed = true;
    const float h = std::max(260.f, ImGui::GetContentRegionAvail().y * 0.48f);
    if (a.look.view == 0) a.skin.draw_preview(ImVec2(ImGui::GetContentRegionAvail().x, h));
    else a.skin.draw_flat(ImVec2(ImGui::GetContentRegionAvail().x, h));
    ImGui::Spacing();
    publish_card(a);
    ImGui::EndChild();
}

} // namespace

void look_save(App& a) {
    a.save_skin();  // skin.png + skin_model.txt (+ launcher.json skinModel)
    std::string sha, err;
    if (!skin_store(a.cfg.mcDir, a.skin.png_bytes(), a.look.label, sha, err)) a.add(err);
    std::error_code ec;
    const fs::path cape = hybrid_dir(a) / "cape.png";
    if (a.skin.hasCape) {
        if (!a.skin.save_cape_png(U(cape), err)) a.add(err);
    } else {
        fs::remove(cape, ec);
    }
    write_cape_presets(a);
    write_look(a);
    refresh_library(a);
    if (a.cfg.lookPublish) publish_look(a, false);
}

void page_look(App& a) {
    init(a);
    page_header(T("Görünüm"), T("Skin ve pelerin stüdyosu: PNG yükle, kullanıcı adıyla ara, PPL pelerini seç ve 3B önizle."));
    // v3.6: ImGui sekme çubuğu yerine kayan vurgulu bölmeli seçici.
    static int tab = 0;
    const char* names[] = {T("Stüdyo"), T("Editör")};
    static const Icon icons[] = {Icon::Appearance, Icon::Settings};
    fx::segmented("##gorunum", names, icons, 2, tab);
    if (tab == 0) {
        studio(a);
    } else {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 14));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 7));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 5));
        bool save = false;
        a.skin.draw_ui(a.cfg.homeGameDir, save);
        ImGui::PopStyleVar(3);
        if (save) look_save(a);
    }
}

} // namespace hl
