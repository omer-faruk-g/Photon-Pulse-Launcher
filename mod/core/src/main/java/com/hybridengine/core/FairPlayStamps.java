package com.hybridengine.core;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collection;
import java.util.List;
import java.util.Locale;

/**
 * v7.7 PPL Fair-Play damga defteri ve karar (Minecraft'tan bağımsız, CoreTest sınar).
 *
 * Her satır bir karardır: "hile|Görünen ad|damga" ya da "temiz|Görünen ad|damga" (damga = ModStamp.hex()). İki kaynak
 * birleşir: jar içindeki yerleşik fairplay_stamps.txt ve dünya sahibinin kendi kararları (hybridengine klasöründe
 * fairplay_stamps.txt). Dünya sahibine bilinmeyen bir mod için tek soru sorulur: "Hile mi, değil mi?". Cevap bu deftere
 * yazılır; o damgayı taşıyan mod adı/kimliği ne olursa olsun bir daha sorulmaz.
 */
public final class FairPlayStamps {
    public enum Verdict { CHEAT, CLEAN, UNKNOWN }

    public record Entry(boolean cheat, String name, ModStamp stamp) {
        public String line() { return (cheat ? "hile" : "temiz") + "|" + name + "|" + stamp.hex(); }
    }

    public record Match(Verdict verdict, String name) {}

    /** Konuğun bildirdiği bir mod: kimlik + damga (damga null olabilir: çok küçük mod ya da okunamadı). */
    public record ReportMod(String id, ModStamp stamp) {}

    /**
     * Bir konuk için toplu karar.
     * @param ban       damgası hile kaydıyla eşleşen modların adları: konuk yasaklanır (ban)
     * @param reject    kimliği engel listesinde olan modlar (eski davranış: yalnız reddedilir)
     * @param learn     engel listesine takılan modların damgaları: hile olarak öğrenilir, adı değişse de tanınır
     * @param ask       bilinmeyen modlar: dünya sahibine "Hile mi?" diye sorulur
     */
    public record Decision(List<String> ban, List<String> reject, List<ReportMod> learn, List<ReportMod> ask) {}

    private final List<Entry> entries = new ArrayList<>();

    public List<Entry> entries() { return List.copyOf(entries); }

    /** Görünen ad: tek satır, '|' yok, denetim karakteri yok, en çok 64 karakter. */
    public static String cleanName(String s) {
        if (s == null) return "?";
        StringBuilder b = new StringBuilder();
        s.codePoints().filter(c -> c >= 0x20 && c != 0x7f && c != '|' && !Character.isISOControl(c))
                .limit(64).forEach(b::appendCodePoint);
        String out = b.toString().strip();
        return out.isEmpty() ? "?" : out;
    }

    public static FairPlayStamps parse(String text) {
        FairPlayStamps s = new FairPlayStamps();
        s.merge(text);
        return s;
    }

    /** Metindeki geçerli satırları ekler (biçim dışı satırlar sessizce atlanır). */
    public void merge(String text) {
        if (text == null) return;
        for (String raw : text.split("\n")) {
            String line = raw.strip();
            if (line.isEmpty() || line.startsWith("#")) continue;
            String[] f = line.split("\\|", -1);
            if (f.length != 3) continue;
            String v = f[0].strip().toLowerCase(Locale.ROOT);
            ModStamp st = ModStamp.parse(f[2].strip());
            if (st == null || !st.usable() || !(v.equals("hile") || v.equals("temiz"))) continue;
            entries.add(new Entry(v.equals("hile"), cleanName(f[1]), st));
        }
    }

    public static FairPlayStamps loadBuiltin() {
        FairPlayStamps s = new FairPlayStamps();
        try (InputStream in = FairPlayStamps.class.getResourceAsStream("/fairplay_stamps.txt")) {
            if (in == null) return s;
            StringBuilder sb = new StringBuilder();
            try (BufferedReader r = new BufferedReader(new InputStreamReader(in, StandardCharsets.UTF_8))) {
                for (String l; (l = r.readLine()) != null; ) sb.append(l).append('\n');
            }
            s.merge(sb.toString());
        } catch (IOException ignored) {
            // yerleşik liste yoksa yalnızca dünya sahibinin kararları kullanılır
        }
        return s;
    }

    /** Damga için karar. Hem hile hem temiz kaydıyla eşleşirse (ortak kütüphane gibi) emin olunamaz: UNKNOWN, sorulur. */
    public Match judge(ModStamp s) {
        if (s == null || !s.usable()) return new Match(Verdict.UNKNOWN, null);
        String cheat = null, clean = null;
        double bestCheat = 0, bestClean = 0;
        for (Entry e : entries) {
            double sim = s.similarity(e.stamp());
            if (sim < ModStamp.SAME_THRESHOLD) continue;
            if (e.cheat() && sim > bestCheat) { bestCheat = sim; cheat = e.name(); }
            if (!e.cheat() && sim > bestClean) { bestClean = sim; clean = e.name(); }
        }
        if (cheat != null && clean == null) return new Match(Verdict.CHEAT, cheat);
        if (clean != null && cheat == null) return new Match(Verdict.CLEAN, clean);
        return new Match(Verdict.UNKNOWN, null);
    }

    /** Yeni karar: aynı moda (benzer damgaya) ait eski kararların yerini alır. */
    public void record(boolean cheat, String name, ModStamp s) {
        if (s == null || !s.usable()) return;
        entries.removeIf(e -> e.stamp().sameAs(s));
        entries.add(new Entry(cheat, cleanName(name), s));
    }

    /** Sıra numarasıyla (1'den) kararı siler. */
    public boolean remove(int oneBased) {
        if (oneBased < 1 || oneBased > entries.size()) return false;
        entries.remove(oneBased - 1);
        return true;
    }

    public String serialize() {
        StringBuilder sb = new StringBuilder("# PPL Fair-Play damga kararları (hile|ad|damga ya da temiz|ad|damga). Elle düzenlenebilir.\n");
        for (Entry e : entries) sb.append(e.line()).append('\n');
        return sb.toString();
    }

    /**
     * Konuğun mod listesi için karar. Sıra: (1) dünya sahibinde de birebir aynı damgalı mod varsa temiz (aynı modpack),
     * (2) damga defteri, (3) kimlik engel listesi. Engel listesine takılan modun damgası öğrenilir; bir dahaki sefere
     * adı değiştirilmiş olsa bile damgasından tanınır ve konuk yasaklanır.
     */
    public static Decision decide(List<ReportMod> mods, FairPlayStamps book, FairPlayPolicy policy, Collection<ModStamp> hostStamps) {
        List<String> ban = new ArrayList<>(), reject = new ArrayList<>();
        List<ReportMod> learn = new ArrayList<>(), ask = new ArrayList<>();
        for (ReportMod m : mods) {
            if (m.id().equals("hybridengine") || m.id().equals("fabricloader") || m.id().equals("pplbench")) continue;
            boolean hostHas = false;
            if (m.stamp() != null && m.stamp().usable())
                for (ModStamp h : hostStamps) if (m.stamp().sameAs(h)) { hostHas = true; break; }
            Match match = book.judge(m.stamp());
            List<String> byId = policy.blocked(List.of(m.id()));
            if (!byId.isEmpty()) {
                reject.addAll(byId);
                if (m.stamp() != null && m.stamp().usable() && match.verdict() != Verdict.CHEAT) learn.add(m);
                continue;
            }
            if (match.verdict() == Verdict.CHEAT && !hostHas) {
                ban.add(match.name() + " (" + m.id() + ")");
                continue;
            }
            if (hostHas || match.verdict() == Verdict.CLEAN) continue;
            if (m.stamp() != null && m.stamp().usable()) ask.add(m);
        }
        return new Decision(ban, reject, learn, ask);
    }

    public static String banMessage(List<String> names) {
        String list = String.join(", ", names);
        return "PPL Fair-Play: bu dünyada hile olarak damgalanmış bir mod tespit edildi (adı değiştirilmiş olsa bile): " + list
                + ". Bu dünyadan yasaklandın."
                + "\n\nPPL Fair-Play: a mod stamped as a cheat was detected (even if renamed): " + list + ". You are banned from this world.";
    }

    public static final String OLD_CLIENT_MESSAGE = "Bu LAN dünyasında PPL Fair-Play hile damgası açık: katılmak için PPL'i ve HybridEngine'i"
            + " güncelle (7.7.0 ya da üstü).\n\nPPL Fair-Play cheat stamps are on in this LAN world: update PPL and HybridEngine (7.7.0+) to join.";
}
