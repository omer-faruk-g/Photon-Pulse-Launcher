package com.hybridengine.core;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/**
 * v6.3 PPL Fair-Play engel listesi ve karar (Minecraft'tan bağımsız, CoreTest sınar). Liste fairplay_blocklist.txt
 * kaynağından okunur. Eşleşme: kimlik birebir ya da "~parça" kimliğin içinde. Sonuç yalnızca bağlantının
 * reddedilip reddedilmeyeceğidir; hiçbir dosyaya dokunulmaz.
 */
public final class FairPlayPolicy {
    public record Entry(String pattern, String name, boolean contains) {}

    private final List<Entry> entries;

    public FairPlayPolicy(List<Entry> entries) { this.entries = List.copyOf(entries); }

    public List<Entry> entries() { return entries; }

    public static FairPlayPolicy parse(String text) {
        List<Entry> out = new ArrayList<>();
        for (String raw : text.split("\n")) {
            String line = raw.strip();
            if (line.isEmpty() || line.startsWith("#")) continue;
            int bar = line.indexOf('|');
            if (bar <= 0) continue;
            String p = line.substring(0, bar).strip().toLowerCase(Locale.ROOT), name = line.substring(bar + 1).strip();
            boolean contains = p.startsWith("~");
            if (contains) p = p.substring(1);
            if (!p.isEmpty() && !name.isEmpty()) out.add(new Entry(p, name, contains));
        }
        return new FairPlayPolicy(out);
    }

    public static FairPlayPolicy load() {
        try (InputStream in = FairPlayPolicy.class.getResourceAsStream("/fairplay_blocklist.txt")) {
            if (in == null) return new FairPlayPolicy(List.of());
            StringBuilder sb = new StringBuilder();
            try (BufferedReader r = new BufferedReader(new InputStreamReader(in, StandardCharsets.UTF_8))) {
                for (String l; (l = r.readLine()) != null; ) sb.append(l).append('\n');
            }
            return parse(sb.toString());
        } catch (IOException e) {
            return new FairPlayPolicy(List.of());
        }
    }

    /**
     * Parça eşleşmesi: kimlik "-", "_", "." ile sözcüklere bölünür; parça bir sözcükse ya da 5+ harfli bir alt dizgeyse
     * eşleşir. Kısa parçalar (ör. "esp") yalnızca ayrı sözcük olarak eşleşir: "despawn" gibi kimlikler engellenmesin.
     */
    static boolean matches(Entry e, String id) {
        if (!e.contains()) return id.equals(e.pattern());
        for (String w : id.split("[-_.]"))
            if (w.equals(e.pattern())) return true;
        return e.pattern().length() >= 5 && id.contains(e.pattern());
    }

    /** Bağlanan istemcinin mod kimliklerinden engellenenlerin görünen adları (sıralı, tekrarsız). */
    public List<String> blocked(List<String> modIds) {
        Set<String> names = new LinkedHashSet<>();
        for (String raw : modIds) {
            String id = raw.toLowerCase(Locale.ROOT);
            for (Entry e : entries)
                if (matches(e, id)) names.add(e.name() + " (" + raw + ")");
        }
        return new ArrayList<>(names);
    }

    /**
     * v6.4: konuğun gönderdiği kanonik listeyi (FairPlayProof.canonical) ayrıştırır. Biçim dışı her şey reddedilir (null):
     * en çok MAX_MODS kimlik, her kimlik 1-64 karakter [a-z0-9_.-] (Fabric mod kimliği), son satır "jar:" + boş ya da
     * 64 hex, satırlar sıralı ve tekrarsız. Böylece konuğun metni dünya sahibinin günlüğüne ya da ret mesajına
     * denetim karakteri, ANSI kaçışı ya da sınırsız uzunlukta girmez.
     */
    public static List<String> parseReport(String canonical) {
        if (canonical == null || canonical.length() > 64 * 1024) return null;
        String[] lines = canonical.split("\n", -1);
        if (lines.length < 2 || lines.length > FairPlayProof.MAX_MODS + 1) return null;  // en az bir mod (HybridEngine)
        String jar = lines[lines.length - 1];
        if (!jar.startsWith("jar:") || !(jar.length() == 4 || jar.substring(4).matches("[0-9a-f]{64}"))) return null;
        List<String> ids = new ArrayList<>(lines.length - 1);
        String prev = null;
        for (int i = 0; i < lines.length - 1; i++) {
            String id = lines[i];
            if (!id.matches("[a-z0-9_.-]{1,64}")) return null;
            if (prev != null && prev.compareTo(id) >= 0) return null;  // sıralı + tekrarsız (kanonik biçim)
            ids.add(id);
            prev = id;
        }
        return ids;
    }

    /**
     * v7.7: damgalı kanonik listeyi (FairPlayProof.canonicalStamped) ayrıştırır; parseReport ile aynı kurallar, ek olarak
     * her satırda tek sekme ve geçerli (ya da boş) damga. Eski damgasız biçim de null döner (konuk güncellemeli).
     */
    public static List<FairPlayStamps.ReportMod> parseStampedReport(String canonical) {
        if (canonical == null || canonical.length() > 64 * 1024) return null;
        String[] lines = canonical.split("\n", -1);
        if (lines.length < 2 || lines.length > FairPlayProof.MAX_MODS + 1) return null;
        String jar = lines[lines.length - 1];
        if (!jar.startsWith("jar:") || !(jar.length() == 4 || jar.substring(4).matches("[0-9a-f]{64}"))) return null;
        List<FairPlayStamps.ReportMod> out = new ArrayList<>(lines.length - 1);
        String prev = null;
        for (int i = 0; i < lines.length - 1; i++) {
            int tab = lines[i].indexOf('\t');
            if (tab < 0 || lines[i].indexOf('\t', tab + 1) >= 0) return null;
            String id = lines[i].substring(0, tab), hex = lines[i].substring(tab + 1);
            if (!id.matches("[a-z0-9_.-]{1,64}")) return null;
            if (prev != null && prev.compareTo(id) >= 0) return null;
            ModStamp st = hex.isEmpty() ? null : ModStamp.parse(hex);
            if (!hex.isEmpty() && st == null) return null;
            out.add(new FairPlayStamps.ReportMod(id, st));
            prev = id;
        }
        return out;
    }

    /** Reddetme mesajı (istemcinin bağlantı ekranında görünür): Türkçe + İngilizce. */
    public static String rejectMessage(List<String> names) {
        String list = String.join(", ", names);
        return "Bu LAN dünyasında PPL Fair-Play açık. Devam etmek için şu modları kapat: " + list
                + "\n\nPPL Fair-Play is on in this LAN world. To join, disable: " + list;
    }

    public static final String NO_ENGINE_MESSAGE = "Bu LAN dünyasında PPL Fair-Play açık: katılmak için Photon Pulse Launcher ile"
            + " HybridEngine yüklü bir 1.21.7/1.21.8 kategorisinden bağlan."
            + "\n\nPPL Fair-Play is on in this LAN world: join from Photon Pulse Launcher with HybridEngine (1.21.7/1.21.8).";

    public static final String BAD_PROOF_MESSAGE = "PPL Fair-Play doğrulaması başarısız (bozuk ya da eski el sıkışma). Tekrar bağlan."
            + "\n\nPPL Fair-Play check failed (corrupt or replayed handshake). Reconnect.";
}
