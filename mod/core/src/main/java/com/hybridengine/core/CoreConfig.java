package com.hybridengine.core;

import java.io.Reader;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.Properties;

import net.fabricmc.loader.api.FabricLoader;

/**
 * hybridengine.properties içindeki v4.0 anahtarları (launcher OYNA'da yazar, bkz. launcher/src/quickplay.cpp):
 * quick.count, quick.N.key, quick.N.cmd, analysis.enabled, bench.key, ppl.category ve v3.3 HUD anahtarları.
 * Yalnızca açılışta bir kez okunur.
 */
public final class CoreConfig {
    public record Quick(int key, String keyName, String command) {}

    public final List<Quick> quick = new ArrayList<>();
    public final boolean analysis;
    public final int analysisIntervalMs;
    public final int benchKey;  // Integer.MIN_VALUE: kapalı
    public final String category;
    public final boolean hudFps, hudCps, hudPing, hudBackend;
    /** 7.6 sol alttaki küçük PPL filigranı (varsayılan açık). */
    public final boolean watermark;
    /** v5.0 launcher tercihi: "auto", "vulkan" ya da "opengl" (yalnızca rapor için; asıl seçim oyun ayarında). */
    public final String gfxPref;
    /** v7.1 yerleşik grafik motoru: auto | hybridvk | opengl (launcher "Yerleşik Grafik Motoru" seçimi). */
    public final String gfxEngine;
    public final Path dir;
    /** v7.4 genişletilmiş HUD modülleri ve konumları. */
    public final HudLayout hud;

    private static CoreConfig instance;

    private CoreConfig(Path dir, Properties p) {
        this.dir = dir;
        hud = HudLayout.from(p);
        int n = parseInt(p.getProperty("quick.count", "0"), 0);
        for (int i = 1; i <= Math.min(n, 9); i++) {
            String k = p.getProperty("quick." + i + ".key", "").trim();
            String c = p.getProperty("quick." + i + ".cmd", "").trim();
            int code = KeyNames.code(k);
            if (code != Integer.MIN_VALUE && validCommand(c)) quick.add(new Quick(code, k, c.substring(1)));
        }
        analysis = Boolean.parseBoolean(p.getProperty("analysis.enabled", "false").trim());
        analysisIntervalMs = Math.max(2, Math.min(50, parseInt(p.getProperty("analysis.intervalMs", "10"), 10)));
        benchKey = KeyNames.code(p.getProperty("bench.key", "F9").trim());
        category = p.getProperty("ppl.category", "").trim();
        hudFps = Boolean.parseBoolean(p.getProperty("hud.fps", "true").trim());
        hudCps = Boolean.parseBoolean(p.getProperty("hud.cps", "false").trim());
        hudPing = Boolean.parseBoolean(p.getProperty("hud.ping", "false").trim());
        hudBackend = Boolean.parseBoolean(p.getProperty("hud.backend", "true").trim());
        watermark = Watermark.enabled(p);
        String g = p.getProperty("gfx.backend", "auto").trim().toLowerCase(java.util.Locale.ROOT);
        gfxPref = g.equals("vulkan") || g.equals("opengl") ? g : "auto";
        String e = p.getProperty("gfx.engine", "auto").trim().toLowerCase(java.util.Locale.ROOT);
        gfxEngine = e.equals("hybridvk") || e.equals("opengl") ? e : "auto";
    }

    /** "/" + 1-100 yazdırılabilir karakter (launcher valid_quick_cmd ile aynı). */
    static boolean validCommand(String c) {
        if (c.length() < 2 || c.length() > 101 || c.charAt(0) != '/' || c.charAt(1) == ' ') return false;
        for (int i = 0; i < c.length(); i++)
            if (c.charAt(i) < 0x20 || c.charAt(i) == 0x7f) return false;
        return true;
    }

    static int parseInt(String s, int def) {
        try {
            return Integer.parseInt(s.trim());
        } catch (NumberFormatException e) {
            return def;
        }
    }

    public static synchronized CoreConfig get() {
        if (instance == null) {
            Path dir = FabricLoader.getInstance().getGameDir().resolve("hybridengine");
            instance = load(dir);
        }
        return instance;
    }

    static CoreConfig load(Path dir) {
        Properties p = new Properties();
        Path f = dir.resolve("hybridengine.properties");
        if (Files.isRegularFile(f)) {
            try (Reader r = Files.newBufferedReader(f)) {
                p.load(r);
            } catch (Exception ignored) {
                // okunamazsa varsayılanlar: hiçbir v4.0 özelliği açık değil (FPS sayacı hariç)
            }
        }
        return new CoreConfig(dir, p);
    }
}
