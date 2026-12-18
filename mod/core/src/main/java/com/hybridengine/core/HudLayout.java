package com.hybridengine.core;

import java.io.Reader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.Properties;

/**
 * v7.4 genişletilmiş HUD: modül listesi, konumları ve metin biçimleri. Minecraft'tan bağımsızdır; her sürümün
 * adaptörü (ve 1.21.7-1.21.8 sürükle-bırak düzenleyicisi) aynı ayar anahtarlarını kullanır.
 *
 * <p>Anahtarlar (hybridengine.properties): {@code hud.<id>=true|false} launcher'ın HUD kartından,
 * {@code hud.<id>.x / .y} (ekranın 0..1 kesri, modül kutusunun sol üstü; yoksa otomatik sol sütun) ve
 * {@code hud.<id>.scale} (0.5..3) oyun içi düzenleyiciden (varsayılan tuş: sağ Shift). Launcher dosyayı yazarken
 * bilmediği anahtarlara dokunmaz; konumlar korunur.
 */
public final class HudLayout {
    /** Metin modülleri (her sürümde çizilebilir) ve grafik modülleri (yalnızca 1.21.7-1.21.8 tam adaptör). */
    public static final String[] TEXT = {"coords", "dir", "clock", "day", "speed", "mem"};
    public static final String[] GRAPHIC = {"armor", "potions", "keys"};
    /** Düzenleyicide taşınabilen eski modüller (FPS/CPS/Ping satırı = "main" bloğu). */
    public static final String MAIN = "main";

    public static final class Module {
        public final String id;
        public boolean on;
        /** NaN: otomatik (sol sütunda sıradaki boş satır). */
        public float x = Float.NaN, y = Float.NaN;
        public float scale = 1f;

        Module(String id) {
            this.id = id;
        }

        public boolean placed() {
            return !Float.isNaN(x) && !Float.isNaN(y);
        }
    }

    private final List<Module> modules = new ArrayList<>();
    public final String editKeyName;
    public final int editKey;

    private HudLayout(Properties p) {
        modules.add(read(p, MAIN, true));
        for (String id : TEXT) modules.add(read(p, id, false));
        for (String id : GRAPHIC) modules.add(read(p, id, false));
        String k = p.getProperty("hud.editKey", "RIGHT_SHIFT").trim().toUpperCase(Locale.ROOT);
        int c = KeyNames.code(k);
        if (c == Integer.MIN_VALUE) {
            k = "RIGHT_SHIFT";
            c = KeyNames.code(k);
        }
        editKeyName = k;
        editKey = c;
    }

    private static Module read(Properties p, String id, boolean defOn) {
        Module m = new Module(id);
        m.on = id.equals(MAIN) || Boolean.parseBoolean(p.getProperty("hud." + id, Boolean.toString(defOn)).trim());
        float x = frac(p.getProperty("hud." + id + ".x")), y = frac(p.getProperty("hud." + id + ".y"));
        if (!Float.isNaN(x) && !Float.isNaN(y)) {
            m.x = x;
            m.y = y;
        }
        float s = parse(p.getProperty("hud." + id + ".scale"));
        m.scale = Float.isNaN(s) ? 1f : clampScale(s);
        return m;
    }

    private static float parse(String s) {
        if (s == null) return Float.NaN;
        try {
            float f = Float.parseFloat(s.trim());
            return Float.isFinite(f) ? f : Float.NaN;
        } catch (NumberFormatException e) {
            return Float.NaN;
        }
    }

    private static float frac(String s) {
        float f = parse(s);
        return Float.isNaN(f) ? f : Math.max(0f, Math.min(1f, f));
    }

    public static float clampScale(float s) {
        return Math.max(0.5f, Math.min(3f, Math.round(s * 10f) / 10f));
    }

    public static HudLayout from(Properties p) {
        return new HudLayout(p);
    }

    public static HudLayout load(Path cfg) {
        return new HudLayout(readProps(cfg));
    }

    static Properties readProps(Path cfg) {
        Properties p = new Properties();
        if (Files.isRegularFile(cfg)) {
            try (Reader r = Files.newBufferedReader(cfg, StandardCharsets.UTF_8)) {
                p.load(r);
            } catch (Exception ignored) {
                // okunamazsa varsayılanlar
            }
        }
        return p;
    }

    public List<Module> modules() {
        return modules;
    }

    public Module get(String id) {
        for (Module m : modules)
            if (m.id.equals(id)) return m;
        return null;
    }

    public boolean on(String id) {
        Module m = get(id);
        return m != null && m.on;
    }

    /** Açık metin ya da grafik modülü var mı ("main" hariç). */
    public boolean anyExtra() {
        for (Module m : modules)
            if (m.on && !m.id.equals(MAIN)) return true;
        return false;
    }

    /**
     * Konumları dosyaya yazar. Satır bazlıdır: diğer satırlar (launcher'ın anahtarları, yorumlar) bayt bayt aynı
     * kalır; yalnızca hud.<id>.x/.y/.scale satırları yenilenir. Geçici dosya + taşıma: yarım dosya kalmaz.
     */
    public boolean save(Path cfg) {
        try {
            List<String> out = new ArrayList<>();
            if (Files.isRegularFile(cfg))
                for (String line : Files.readAllLines(cfg, StandardCharsets.UTF_8))
                    if (!ownedKey(line)) out.add(line);
            for (Module m : modules) {
                String b = "hud." + m.id;
                if (m.placed()) {
                    out.add(b + ".x=" + fmt(m.x));
                    out.add(b + ".y=" + fmt(m.y));
                }
                if (m.scale != 1f) out.add(b + ".scale=" + fmt(m.scale));
            }
            Files.createDirectories(cfg.toAbsolutePath().getParent());
            Path tmp = cfg.resolveSibling(cfg.getFileName() + ".tmp");
            Files.write(tmp, out, StandardCharsets.UTF_8);
            try {
                Files.move(tmp, cfg, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
            } catch (java.nio.file.AtomicMoveNotSupportedException e) {
                Files.move(tmp, cfg, StandardCopyOption.REPLACE_EXISTING);
            }
            return true;
        } catch (Exception e) {
            return false;
        }
    }

    /** Bu sınıfın yazdığı satır mı (hud.<bilinen id>.x|.y|.scale). */
    private boolean ownedKey(String line) {
        int eq = line.indexOf('=');
        if (eq < 0) return false;
        String k = line.substring(0, eq).trim();
        for (Module m : modules) {
            String b = "hud." + m.id;
            if (k.equals(b + ".x") || k.equals(b + ".y") || k.equals(b + ".scale")) return true;
        }
        return false;
    }

    static String fmt(float f) {
        return String.format(Locale.ROOT, "%.4f", f);
    }

    /** Hepsi otomatik konuma ve 1x ölçeğe. */
    public void reset() {
        for (Module m : modules) {
            m.x = m.y = Float.NaN;
            m.scale = 1f;
        }
    }

    // ---- Konum hesabı (ekran pikseli <-> kesir). Kutu ekranın dışına taşmaz. ----

    /** Kesirden piksele: kutu (w genişlik) ekran içinde kalır. */
    public static int toPx(float frac, int screen, int size) {
        int max = Math.max(0, screen - size);
        return Math.max(0, Math.min(max, Math.round(frac * screen)));
    }

    /** Pikselden kesre (sürüklemenin sonunda), yine ekran içinde tutulur. */
    public static float toFrac(int px, int screen, int size) {
        if (screen <= 0) return 0f;
        int max = Math.max(0, screen - size);
        return Math.max(0, Math.min(max, px)) / (float) screen;
    }

    /** Ekran kenarına ve ortasına 6 px içinde yapışma. */
    public static int snap(int px, int screen, int size) {
        final int d = 6;
        if (Math.abs(px) <= d) return 0;
        if (Math.abs(px + size - screen) <= d) return screen - size;
        int mid = (screen - size) / 2;
        if (Math.abs(px - mid) <= d) return mid;
        return px;
    }

    // ---- Metin biçimleri (adaptörler ve 1.21.8 aynı metni üretir) ----

    public static String coords(double x, double y, double z) {
        return "XYZ: " + (long) Math.floor(x) + " / " + (long) Math.floor(y) + " / " + (long) Math.floor(z);
    }

    private static final String[] DIRS = {"Güney (+Z)", "Güneybatı", "Batı (-X)", "Kuzeybatı", "Kuzey (-Z)", "Kuzeydoğu", "Doğu (+X)", "Güneydoğu"};

    /** Minecraft yaw: 0 = güney (+Z), 90 = batı, 180 = kuzey, 270 = doğu. */
    public static String facing(float yaw) {
        float w = ((yaw % 360f) + 360f) % 360f;
        int i = Math.round(w / 45f) & 7;
        return "Yön: " + DIRS[i];
    }

    public static String clock(int hour, int minute) {
        return "Saat: " + two(hour) + ":" + two(minute);
    }

    /** Oyun günü (dayTime 0 = 1. gün 06:00) ve oyun saati. dayTime < 0: bilinmiyor. */
    public static String day(long dayTime) {
        if (dayTime < 0) return "Gün: -";
        long day = dayTime / 24000 + 1;
        int t = (int) ((dayTime + 6000) % 24000);
        int h = t / 1000, m = (t % 1000) * 60 / 1000;
        return "Gün " + day + " | " + two(h) + ":" + two(m);
    }

    /** Yatay hız (blok/saniye), 1 ondalık. */
    public static String speed(double bps) {
        long c = Math.round(Math.max(0, bps) * 10);
        return "Hız: " + c / 10 + "." + c % 10 + " b/s";
    }

    public static String mem(long used, long max) {
        long u = used >> 20, m = max >> 20;
        int pct = max > 0 ? (int) (used * 100 / max) : 0;
        return "RAM: " + u + " / " + m + " MB (%" + pct + ")";
    }

    /** İksir süresi: tik -> m:ss (1 saatten uzun: s:dd:ss); negatif (sonsuz etki): "**:**". */
    public static String duration(int ticks) {
        if (ticks < 0) return "**:**";
        int s = ticks / 20;
        if (s >= 3600) return s / 3600 + ":" + two(s / 60 % 60) + ":" + two(s % 60);
        return s / 60 + ":" + two(s % 60);
    }

    /** Dayanıklılık yüzdesi; hasar alamayan eşya: -1. */
    public static int durabilityPct(int damage, int max) {
        if (max <= 0) return -1;
        return Math.max(0, Math.min(100, (int) Math.round((max - damage) * 100.0 / max)));
    }

    /** Dayanıklılık rengi (ARGB): yeşil > %50, sarı > %20, kırmızı. */
    public static int durabilityColor(int pct) {
        if (pct < 0) return 0xFFFFFFFF;
        return pct > 50 ? 0xFF55FF55 : pct > 20 ? 0xFFFFFF55 : 0xFFFF5555;
    }

    private static String two(int v) {
        return v < 10 ? "0" + v : Integer.toString(v);
    }

    /** Hız ölçer: konum örneklerinden yatay hız (0.5 s pencere). Karede tahsis yok. */
    public static final class Speedometer {
        private double lx, lz;
        private long lt;
        private double bps;

        public double sample(double x, double z, long nowNs) {
            if (lt == 0) {
                lx = x;
                lz = z;
                lt = nowNs;
                return 0;
            }
            long dt = nowNs - lt;
            if (dt >= 500_000_000L) {
                double dx = x - lx, dz = z - lz;
                double d = Math.sqrt(dx * dx + dz * dz);
                bps = d > 100 ? 0 : d * 1e9 / dt;  // ışınlanma: sıfırla
                lx = x;
                lz = z;
                lt = nowNs;
            }
            return bps;
        }
    }
}
