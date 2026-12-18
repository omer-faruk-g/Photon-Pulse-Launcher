package com.hybridengine.core;

import java.io.IOException;
import java.net.InetSocketAddress;
import java.net.StandardProtocolFamily;
import java.nio.ByteBuffer;
import java.nio.channels.DatagramChannel;
import java.nio.charset.StandardCharsets;
import java.util.Properties;

/**
 * v7.3 Müzik Merkezi: oyun tarafı köprü. Müzik launcher sürecinde çalar; bu sınıf yalnızca 127.0.0.1 üzerinde
 * launcher'la UDP konuşur (launcher/src/music_link.h ile aynı biçim):
 * <pre>
 *   mod -> launcher : "PPLM1 &lt;anahtar&gt; HELLO"  |  "PPLM1 &lt;anahtar&gt; CMD toggle|next|prev|volup|voldown"
 *   launcher -> mod : "PPLM1 NP &lt;seri&gt;\t&lt;durum&gt;\t&lt;kaynak&gt;\t&lt;sanatçı&gt;\t&lt;şarkı&gt;\t&lt;ses&gt;\t&lt;oyun müziği&gt;"
 * </pre>
 * Minecraft'a bağımlı değildir (CoreTest). Thread açmaz: {@link #tick(long)} istemci tick'inde (20 Hz) çağrılır,
 * soket bloklamaz. Port/anahtar yoksa (launcher müzik köprüsü kapalı) hiçbir şey yapmaz.
 */
public final class MusicLink {
    /** HUD kutusu modu. */
    public enum Hud { OFF, TOAST, PINNED }

    /** Son bilinen çalan parça. */
    public record Now(int serial, String state, String source, String artist, String title, int volume, String gameMusic) {
        public boolean playing() { return "playing".equals(state); }
        public boolean active() { return !"idle".equals(state); }
    }

    public static final long HELLO_MS = 2000, STALE_MS = 6000, TOAST_MS = 4000;

    public final int port;
    public final String key;
    public final Hud hud;
    public final String corner;  // tl | tr | bl | br
    public final boolean keys;
    public final String gameMusicPref;  // mute | duck | keep (launcher NP satırındaki değer önceliklidir)

    private DatagramChannel ch;
    private InetSocketAddress dst;
    private final ByteBuffer rx = ByteBuffer.allocate(1024);
    private long lastHello = Long.MIN_VALUE / 2, lastNp = Long.MIN_VALUE / 2, shownAt = Long.MIN_VALUE / 2;
    private Now now;
    private int lastSerial = Integer.MIN_VALUE;

    /** Oyunun MUSIC kanalı çarpanı (OptionsMusicMixin okur): 1 = dokunma. */
    public static volatile float gameMusicFactor = 1f;

    public MusicLink(Properties p) {
        int pt = 0;
        try {
            pt = Integer.parseInt(p.getProperty("music.port", "0").trim());
        } catch (NumberFormatException ignored) {
            // köprü yok
        }
        String k = p.getProperty("music.key", "").trim();
        port = pt > 0 && pt < 65536 && k.matches("[0-9a-f]{32}") ? pt : 0;
        key = port > 0 ? k : "";
        hud = switch (p.getProperty("music.hud", "toast").trim()) {
            case "off" -> Hud.OFF;
            case "pinned" -> Hud.PINNED;
            default -> Hud.TOAST;
        };
        String c = p.getProperty("music.corner", "tr").trim();
        corner = c.equals("tl") || c.equals("bl") || c.equals("br") ? c : "tr";
        keys = !"false".equalsIgnoreCase(p.getProperty("music.keys", "true").trim());
        String g = p.getProperty("music.gameMusic", "duck").trim();
        gameMusicPref = g.equals("mute") || g.equals("keep") ? g : "duck";
    }

    public boolean enabled() { return port > 0; }

    /** İstemci tick'i: gerekirse HELLO gönderir, gelen paketleri okur. Hata olursa sessizce kapanır. */
    public void tick(long nowMs) {
        if (!enabled()) return;
        try {
            if (ch == null) {
                ch = DatagramChannel.open(StandardProtocolFamily.INET);
                ch.configureBlocking(false);
                ch.bind(new InetSocketAddress("127.0.0.1", 0));
                dst = new InetSocketAddress("127.0.0.1", port);
            }
            if (nowMs - lastHello >= HELLO_MS) {
                send("HELLO");
                lastHello = nowMs;
            }
            for (int i = 0; i < 16; i++) {
                rx.clear();
                if (ch.receive(rx) == null) break;
                rx.flip();
                Now n = parse(StandardCharsets.UTF_8.decode(rx).toString());
                if (n != null) accept(n, nowMs);
            }
        } catch (IOException | RuntimeException e) {
            close();
        }
        if (nowMs - lastNp > STALE_MS) now = null;  // launcher kapandı ya da köprü düştü
        gameMusicFactor = factor();
    }

    void accept(Now n, long nowMs) {
        lastNp = nowMs;
        if (n.serial() != lastSerial && n.active() && !n.title().isEmpty()) shownAt = nowMs;  // şarkı değişti
        lastSerial = n.serial();
        now = n;
    }

    /** Komut gönderir (kısayollar). */
    public void command(String verb) {
        if (!enabled() || ch == null) return;
        try {
            send("CMD " + verb);
        } catch (IOException e) {
            close();
        }
    }

    private void send(String body) throws IOException {
        ch.send(ByteBuffer.wrap(("PPLM1 " + key + " " + body).getBytes(StandardCharsets.UTF_8)), dst);
    }

    public void close() {
        try {
            if (ch != null) ch.close();
        } catch (IOException ignored) {
            // kapanıyor
        }
        ch = null;
        now = null;
        gameMusicFactor = 1f;
    }

    public Now now() { return now; }

    /** Kutu bu anda görünmeli mi (HUD modu, son değişim zamanı, bağlantı). */
    public boolean visible(long nowMs) {
        if (now == null || hud == Hud.OFF || !now.active() || now.title().isEmpty()) return false;
        return hud == Hud.PINNED || nowMs - shownAt < TOAST_MS;
    }

    /** Kutu solma oranı 0..1 (toast'ın son 500 ms'si). */
    public float alpha(long nowMs) {
        if (hud != Hud.TOAST) return 1f;
        long left = TOAST_MS - (nowMs - shownAt);
        return left >= 500 ? 1f : Math.max(0f, left / 500f);
    }

    /** PPL müziği çalarken oyunun MUSIC kanalı çarpanı. */
    public float factor() {
        if (now == null || !now.playing()) return 1f;
        String g = now.gameMusic().isEmpty() ? gameMusicPref : now.gameMusic();
        return switch (g) {
            case "mute" -> 0f;
            case "keep" -> 1f;
            default -> 0.25f;
        };
    }

    /** "PPLM1 NP ..." satırını çözer; geçersizse null. */
    public static Now parse(String s) {
        if (s == null || s.length() > 1024 || !s.startsWith("PPLM1 NP ")) return null;
        String[] f = s.substring(9).split("\t", -1);
        if (f.length < 7) return null;
        try {
            int serial = (int) Long.parseLong(f[0].trim());
            int vol = Math.max(0, Math.min(100, Integer.parseInt(f[5].trim())));
            return new Now(serial, f[1], f[2], f[3], f[4], vol, f[6].trim());
        } catch (NumberFormatException e) {
            return null;
        }
    }

    /** Kutu metni: "Sanatçı - Şarkı" çok uzunsa kısaltılır (karakter sayısıyla; piksel genişliği adaptörde). */
    public static String clip(String s, int max) {
        if (s == null) return "";
        if (s.length() <= max) return s;
        int cut = Math.max(1, max - 3);
        if (Character.isHighSurrogate(s.charAt(cut - 1))) cut--;
        return s.substring(0, cut) + "...";
    }
}
