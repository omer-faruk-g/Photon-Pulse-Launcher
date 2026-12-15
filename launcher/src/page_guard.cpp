// page_guard.cpp — v6.3 "Güvenlik (PPLG)" sekmesi: tarama hedefi, ilerleme, güvenlik raporu kartı ve karantina.
// Tarama ayrı pplg sürecinde yapılır (guard.h); bu sayfa yalnızca başlatır, okur ve kullanıcının tıkladığı işlemi
// (Karantinaya Al / Sil / Geri Yükle) uygular. Hiçbir dosyaya kendiliğinden dokunulmaz.
#include "app.h"
#include "guard.h"
#include "quarantine.h"
#include "ui_fx.h"

namespace hl {
using namespace hl::ui;
namespace {

ImVec4 danger() { return ensure_contrast(hex_color(0xF87171), kBg, 4.5f); }

std::string mb(long long b) {
    char s[32];
    std::snprintf(s, sizeof(s), "%.1f MB", static_cast<double>(b) / (1024.0 * 1024.0));
    return s;
}

std::string elide(const std::string& s, std::size_t n) { return s.size() <= n ? s : "..." + s.substr(s.size() - n + 3); }

bool game_running(App& a) { return a.watch.running() > 0; }

void start(App& a, const std::vector<fs::path>& targets) {
    GuardUi& g = a.guard;
    g.status.clear();
    if (game_running(a)) return void(g.status = T("Oyun açıkken tarama yapılmaz. Oyunu kapatınca tekrar dene."));
    if (!g.scan.start(targets, g.osEngine, a.wakeFn)) g.status = g.scan.snapshot().err;
    else a.add("PPL Guard taraması başladı: " + U(targets.front()));
}

void target_card(App& a) {
    GuardUi& g = a.guard;
    card_begin("##pplg_hedef", T("Tarama hedefi"),
               T("Aktif kategorinin mod klasörünü, İndirilenler klasörünü ya da seçtiğin herhangi bir klasörü veya dosyayı (.jar, .exe, .zip ...) tarat. Klasörü ya da dosyayı bu pencereye sürükleyip bırakabilirsin."));
    const bool busy = g.scan.running(), game = game_running(a);
    ImGui::BeginDisabled(busy || game);
    if (fx::button(T("Aktif kategorinin modları"), ImVec2(0, 0), true, Icon::Mods)) start(a, a.mod_dirs());
    ImGui::SameLine(0, 10);
    if (fx::button(T("İndirilenler klasörü"), ImVec2(0, 0), false, Icon::Download)) start(a, {downloads_dir()});
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::SetNextItemWidth(std::max(220.f, ImGui::GetContentRegionAvail().x - 190.f));
    ImGui::InputTextWithHint("##pplg_yol", T("Klasör ya da dosya yolu"), g.path, sizeof(g.path));
    ImGui::SameLine(0, 10);
    const bool hasPath = g.path[0] != 0;
    ImGui::BeginDisabled(!hasPath);
    if (fx::button(T("Bu yolu tara"), ImVec2(0, 0), false, Icon::Search)) start(a, {P(g.path)});
    ImGui::EndDisabled();
    ImGui::Checkbox(is_windows() ? T("Windows Defender motorunu da kullan") : T("ClamAV motorunu da kullan (yüklüyse)"), &g.osEngine);
    ImGui::EndDisabled();
    if (game) hint(T("Oyun açık: PPL Guard oyun sırasında hiç çalışmaz (0 CPU, 0 RAM). Oyunu kapatınca tarayabilirsin."));
    if (!g.status.empty()) hint(g.status.c_str());
    card_end();
}

void progress_card(App& a, const GuardReport& r) {
    card_begin("##pplg_ilerleme", T("Taranıyor"), nullptr);
    ImGui::TextUnformatted(r.phase == "os" ? (is_windows() ? T("Windows Defender taraması sürüyor") : T("ClamAV taraması sürüyor"))
                                           : T("PPL Guard kuralları (YARA) uygulanıyor"));
    ImGui::TextDisabled("%lld %s  |  %s", r.sum.files, T("dosya"), mb(r.sum.bytes).c_str());
    if (!r.current.empty()) ImGui::TextDisabled("%s", elide(r.current, 90).c_str());
    if (fx::button(T("Durdur"), ImVec2(0, 0), false, Icon::Close)) {
        a.guard.scan.cancel();
        a.add("PPL Guard taraması durduruldu");
    }
    card_end();
}

void finding_card(App& a, const GuardFinding& f, int idx) {
    GuardUi& g = a.guard;
    const bool mal = f.level == "malware";
    ImGui::PushID(idx);
    ImGui::Separator();
    ImGui::TextColored(mal ? danger() : kWarn, "%s", mal ? T("ZARARLI") : T("ŞÜPHELİ"));
    ImGui::SameLine(0, 10);
    ImGui::TextUnformatted(U(P(f.path).filename()).c_str());
    ImGui::TextDisabled("%s", elide(f.path, 100).c_str());
    const bool tr = i18n_lang() == "tr";
    if (!f.threat.empty()) ImGui::BulletText("%s: %s", is_windows() ? "Defender" : "ClamAV", f.threat.c_str());
    for (const GuardRule& r : f.rules) {
        const std::string where = r.inner.empty() ? "" : "  (" + elide(r.inner, 60) + ")";
        ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
        ImGui::BulletText("%s: %s%s", r.family.c_str(), (tr || r.en.empty() ? r.tr : r.en).c_str(), where.c_str());
        ImGui::PopTextWrapPos();
    }
    if (!f.sha256.empty()) ImGui::TextDisabled("SHA-256 %s", f.sha256.c_str());
    if (f.state == GuardFinding::Quarantined) return ImGui::TextColored(kOk, "%s", T("Karantinaya alındı")), ImGui::PopID();
    if (f.state == GuardFinding::Deleted) return ImGui::TextColored(kOk, "%s", T("Silindi")), ImGui::PopID();
    if (fx::button(T("Karantinaya Al"), ImVec2(0, 0), true, Icon::Lock)) {
        std::string id, err;
        const std::string why = f.threat.empty() && !f.rules.empty() ? f.rules.front().family : f.threat;
        if (!guard_path_actionable(g.scan.snapshot(), f.path, &err)) {  // v6.4: hedef dışı / sembolik bağ reddedilir
            g.status = Ts("Karantinaya alınamadı: ") + err;
        } else if (quarantine_add(P(f.path), f.sha256, why, f.level, id, err)) {
            g.scan.set_state(f.path, GuardFinding::Quarantined);
            a.add("Karantinaya alındı: " + f.path);
        } else {
            g.status = Ts("Karantinaya alınamadı: ") + err;
        }
    }
    ImGui::SameLine(0, 8);
    if (fx::button(T("Sil"), ImVec2(0, 0), false, Icon::Close)) g.confirmDelete = f.path;
    if (!guard_vt_url(f.sha256).empty()) {
        ImGui::SameLine(0, 8);
        if (fx::button(T("VirusTotal raporu"), ImVec2(0, 0), false, Icon::Globe)) {
            std::string err;
            if (!open_in_browser(guard_vt_url(f.sha256), err)) g.status = Ts("VirusTotal açılamadı: ") + err;
        }
    }
    ImGui::SameLine(0, 8);
    if (fx::button(T("Klasörde göster"), ImVec2(0, 0), false, Icon::Folder)) reveal_file(P(f.path));
    ImGui::PopID();
}

void delete_popup(App& a) {
    GuardUi& g = a.guard;
    if (!g.confirmDelete.empty() && !ImGui::IsPopupOpen("##pplg_sil")) ImGui::OpenPopup("##pplg_sil");
    if (!ImGui::BeginPopupModal("##pplg_sil", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) return;
    ImGui::TextUnformatted(T("Dosya kalıcı olarak silinsin mi?"));
    ImGui::TextDisabled("%s", elide(g.confirmDelete, 90).c_str());
    hint(T("Silinen dosya geri getirilemez. Emin değilsen Karantinaya Al seçeneğini kullan."));
    if (fx::button(T("Kalıcı olarak sil"), ImVec2(0, 0), true, Icon::Close)) {
        std::error_code ec;
        std::string why;
        // v6.4: silmeden hemen önce yeniden denetlenir (onay penceresi açıkken dosya sembolik bağa dönüşmüş olabilir).
        if (!guard_path_actionable(g.scan.snapshot(), g.confirmDelete, &why)) g.status = Ts("Silinemedi: ") + why;
        else if (fs::remove(P(g.confirmDelete), ec), ec) g.status = Ts("Silinemedi: ") + ec.message();
        else g.scan.set_state(g.confirmDelete, GuardFinding::Deleted), a.add("PPL Guard: silindi " + g.confirmDelete);
        g.confirmDelete.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine(0, 8);
    if (fx::button(T("Vazgeç"), ImVec2(0, 0))) g.confirmDelete.clear(), ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void report_card(App& a, const GuardReport& r) {
    const GuardSummary& s = r.sum;
    const int threats = s.malware + s.suspicious;
    card_begin("##pplg_rapor", T("Güvenlik raporu"), nullptr);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec4 col = s.cancelled ? kMuted : s.malware ? danger() : s.suspicious ? kWarn : kOk;
    draw_icon(dl, s.malware || s.suspicious ? Icon::Warning : Icon::Shield, ImVec2(p.x + 16, p.y + 16), 28.f, ImGui::GetColorU32(col));
    ImGui::SetCursorScreenPos(ImVec2(p.x + 44, p.y));
    ImGui::BeginGroup();
    ImGui::PushFont(g_font.large);
    if (s.cancelled) ImGui::TextColored(col, "%s", T("Tarama durduruldu"));
    else if (threats == 0) ImGui::TextColored(col, "%s", T("Tehdit bulunamadı"));
    else ImGui::TextColored(col, "%d %s  |  %d %s", s.malware, T("zararlı"), s.suspicious, T("şüpheli"));
    ImGui::PopFont();
    ImGui::TextDisabled("%lld %s  |  %s  |  %.1f sn  |  YARA %d %s", s.files, T("dosya"), mb(s.bytes).c_str(), s.seconds, s.rules,
                        T("kural"));
    const char* eng = is_windows() ? "Windows Defender" : "ClamAV";
    if (s.osRan) ImGui::TextDisabled("%s: %s", eng, T("tarandı"));
    else if (!s.osEngine.empty() || !s.osNote.empty()) ImGui::TextDisabled("%s: %s (%s)", eng, T("kullanılamadı"), s.osNote.c_str());
    if (s.skipped > 0) ImGui::TextDisabled("%lld %s", s.skipped, T("dosya 256 MB sınırını aştığı ya da okunamadığı için atlandı"));
    if (s.notes > 0)
        ImGui::TextDisabled("%lld %s", s.notes, T("dosyada zayıf işaret var (ör. program çalıştırma). Tek başına tehdit sayılmaz."));
    ImGui::EndGroup();
    if (!r.err.empty()) ImGui::TextColored(kWarn, "%s", r.err.c_str());
    for (int i = 0; i < static_cast<int>(r.findings.size()); ++i) finding_card(a, r.findings[static_cast<std::size_t>(i)], i);
    if (!r.downloaded.empty()) {  // v7.0 macOS: tehdit değil, yalnızca kaynak bilgisi
        ImGui::Dummy(ImVec2(0, 6));
        ImGui::TextDisabled("%zu %s", r.downloaded.size(),
                            T("dosya internetten indirilmiş (macOS karantina işareti). Tehdit sayılmaz, kaynağını kontrol et."));
        for (std::size_t i = 0; i < r.downloaded.size() && i < 8; ++i)
            ImGui::TextDisabled("  %s  (%s)", fs::path(P(r.downloaded[i].first)).filename().string().c_str(),
                                r.downloaded[i].second.c_str());
    }
    if (threats == 0 && !s.cancelled)
        hint(is_macos() ? T("PPL Guard isteğe bağlı bir tarayıcıdır, gerçek zamanlı koruma sağlamaz. macOS XProtect ve Gatekeeper açık kalsın.")
                        : T("PPL Guard isteğe bağlı bir tarayıcıdır, gerçek zamanlı koruma sağlamaz. Windows Defender'ı açık tut."));
    card_end();
}

void quarantine_card(App& a) {
    const std::vector<QEntry> q = quarantine_list();
    if (q.empty()) return;
    card_begin("##pplg_karantina", T("Karantina"),
               T("Karantinadaki dosyalar şifrelenmiş olarak launcher'ın veri klasöründe durur ve çalıştırılamaz."));
    for (const QEntry& e : q) {
        ImGui::PushID(e.id.c_str());
        ImGui::TextUnformatted(U(P(e.orig).filename()).c_str());
        ImGui::SameLine(0, 10);
        ImGui::TextDisabled("%s  |  %s", e.threat.c_str(), mb(e.size).c_str());
        if (fx::button(T("Geri Yükle"), ImVec2(0, 0), false, Icon::Refresh)) {
            std::string err;
            a.guard.status = quarantine_restore(e.id, err) ? Ts("Geri yüklendi: ") + e.orig : Ts("Geri yüklenemedi: ") + err;
        }
        ImGui::SameLine(0, 8);
        if (fx::button(T("Kalıcı olarak sil"), ImVec2(0, 0), false, Icon::Close)) {
            std::string err;
            if (!quarantine_remove(e.id, err)) a.guard.status = Ts("Silinemedi: ") + err;
        }
        ImGui::PopID();
    }
    card_end();
}

} // namespace

void guard_stop(App& a) {
    if (a.guard.scan.running()) {
        a.guard.scan.cancel();
        a.add("Oyun başlıyor: PPL Guard taraması durduruldu");
    }
}

void guard_drop(App& a, const char* path) {
    std::snprintf(a.guard.path, sizeof(a.guard.path), "%s", path);
}

void page_guard(App& a) {
    a.guard.visible = true;
    page_header(T("Güvenlik (PPLG)"),
                T("PPL Guard isteğe bağlı bir tarayıcıdır: kendi Minecraft kural setini ve işletim sisteminin antivirüs motorunu birlikte kullanır. Oyun motorundan ayrı bir süreçte çalışır ve tarama bitince kapanır."));
    target_card(a);
    const GuardReport r = a.guard.scan.snapshot();
    if (a.guard.scan.running()) progress_card(a, r);
    else if (a.guard.scan.has_report() && (r.sum.done || !r.err.empty())) report_card(a, r);
    quarantine_card(a);
    delete_popup(a);
}

} // namespace hl
