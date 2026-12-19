package com.hybridengine.hud;

import java.io.Reader;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Locale;
import java.util.Properties;

import net.fabricmc.loader.api.FabricLoader;

/**
 * v3.3 PvP HUD ayarları: launcher'ın OYNA'da yazdığı hybridengine.properties hud.* anahtarları. Mixin aşamasında
 * (HudMixinPlugin) da okunduğu için Minecraft sınıflarına dokunmaz. Bir kez okunur; değişiklik oyunun bir sonraki
 * açılışında geçerli olur. Kapalı modülün mixin'i uygulanmaz ve sınıfı hiç yüklenmez (0 CPU/GPU).
 */
public final class HudConfig {
    public final boolean fps, cps, ping, zoom;
    /** v7.4 tuş göstergesi: CPS sayacının mixin'ine de ihtiyaç duyar (LMB/RMB tık sayısı). */
    public final boolean keys;
    /** 7.6 sol alttaki küçük PPL filigranı (varsayılan açık). */
    public final boolean watermark;
    public final String zoomKeyName;
    /** GLFW tuş kodu; fare düğmesi -(düğme + 1). */
    public final int zoomKey;
    public final float zoomFactor;

    private static HudConfig instance;

    private HudConfig(Properties p) {
        fps = !"false".equalsIgnoreCase(p.getProperty("hud.fps", "true").trim());
        cps = "true".equalsIgnoreCase(p.getProperty("hud.cps", "false").trim());
        ping = "true".equalsIgnoreCase(p.getProperty("hud.ping", "false").trim());
        zoom = "true".equalsIgnoreCase(p.getProperty("hud.zoom", "false").trim());
        keys = "true".equalsIgnoreCase(p.getProperty("hud.keys", "false").trim());
        watermark = com.hybridengine.core.Watermark.enabled(p);
        String k = p.getProperty("hud.zoomKey", "C").trim().toUpperCase(Locale.ROOT);
        int code = keyCode(k);
        if (code == Integer.MIN_VALUE) {
            k = "C";
            code = keyCode(k);
        }
        zoomKeyName = k;
        zoomKey = code;
        float f = 4f;
        try {
            f = Float.parseFloat(p.getProperty("hud.zoomFactor", "4").trim());
        } catch (NumberFormatException ignored) {
            // varsayılan
        }
        zoomFactor = Float.isFinite(f) ? Math.max(1.5f, Math.min(50f, f)) : 4f;
    }

    public boolean any() {
        return cps || ping || zoom;
    }

    public static synchronized HudConfig get() {
        if (instance == null) instance = load(FabricLoader.getInstance().getGameDir().resolve("hybridengine").resolve("hybridengine.properties"));
        return instance;
    }

    static HudConfig load(Path cfg) {
        Properties p = new Properties();
        if (Files.isRegularFile(cfg)) {
            try (Reader r = Files.newBufferedReader(cfg)) {
                p.load(r);
            } catch (Exception ignored) {
                // okunamazsa hepsi varsayılan (yalnızca FPS açık)
            }
        }
        return new HudConfig(p);
    }

    /** Launcher'daki valid_zoom_key ile aynı adlar. Bilinmeyen ad: Integer.MIN_VALUE. */
    public static int keyCode(String k) {
        if (k.length() == 1) {
            char c = k.charAt(0);
            if (c >= 'A' && c <= 'Z') return c;  // GLFW_KEY_A = 65 ... GLFW_KEY_Z = 90
            if (c >= '0' && c <= '9') return c;  // GLFW_KEY_0 = 48 ... GLFW_KEY_9 = 57
            return Integer.MIN_VALUE;
        }
        if (k.length() <= 3 && k.charAt(0) == 'F') {
            try {
                int n = Integer.parseInt(k.substring(1));
                if (n >= 1 && n <= 12 && k.equals("F" + n)) return 289 + n;  // GLFW_KEY_F1 = 290
            } catch (NumberFormatException ignored) {
                return Integer.MIN_VALUE;
            }
        }
        return switch (k) {
            case "LEFT_SHIFT" -> 340;
            case "LEFT_CONTROL" -> 341;
            case "LEFT_ALT" -> 342;
            case "RIGHT_SHIFT" -> 344;
            case "RIGHT_CONTROL" -> 345;
            case "RIGHT_ALT" -> 346;
            case "TAB" -> 258;
            case "CAPS_LOCK" -> 280;
            case "GRAVE_ACCENT" -> 96;
            case "MOUSE3" -> -3;  // GLFW_MOUSE_BUTTON_3 (orta) = 2
            case "MOUSE4" -> -4;
            case "MOUSE5" -> -5;
            default -> Integer.MIN_VALUE;
        };
    }
}
