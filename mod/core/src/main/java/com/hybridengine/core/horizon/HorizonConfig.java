package com.hybridengine.core.horizon;

import java.util.Locale;
import java.util.Properties;

/**
 * 7.5 Uzak Ufuk ayarları (hybridengine.properties + JVM özellikleri). Minecraft'tan bağımsız, CoreTest sınar.
 *
 * <ul>
 *   <li>{@code horizon.enabled}: true = gerçek görüş mesafesinin ötesi hafif, renkli bir yükseklik ağıyla çizilir.
 *       Varsayılan kapalı (FPS kapısının ölçtüğü varsayılan sahne değişmez).</li>
 *   <li>{@code horizon.distance}: ufuk yarıçapı, chunk (12-96). Masaüstü 32, Android 20.</li>
 *   <li>{@code horizon.rdCap}: ufuk açıkken gerçek görüş mesafesinin bu oturumdaki üst sınırı (chunk, 0 = dokunma).
 *       FPS kazancı buradan gelir: yakın çevre gerçek bloklarla, uzak ise ucuz ağla çizilir. Masaüstü 8, Android 6.
 *       Kullanıcının kendi değeri çıkışta geri yazılır.</li>
 * </ul>
 * JVM özellikleri (PPL Android kategori anahtarı) dosyayı ezer: {@code -Dhybridengine.horizon=true|false},
 * {@code -Dhybridengine.horizon.distance=N}, {@code -Dhybridengine.horizon.rdCap=N}.
 */
public record HorizonConfig(boolean enabled, int distance, int rdCap) {
    public static final int MIN_DISTANCE = 12, MAX_DISTANCE = 96;

    public static int defaultDistance(boolean android) {
        return android ? 20 : 32;
    }

    public static int defaultRdCap(boolean android) {
        return android ? 6 : 8;
    }

    public static HorizonConfig from(Properties p, Properties sys, boolean android) {
        String on = sys.getProperty("hybridengine.horizon", p.getProperty("horizon.enabled", "false"));
        boolean enabled = "true".equalsIgnoreCase(on.trim());
        int dist = clamp(num(sys.getProperty("hybridengine.horizon.distance", p.getProperty("horizon.distance")),
                defaultDistance(android)), MIN_DISTANCE, MAX_DISTANCE);
        int cap = num(sys.getProperty("hybridengine.horizon.rdCap", p.getProperty("horizon.rdCap")), defaultRdCap(android));
        cap = cap <= 0 ? 0 : clamp(cap, 2, 32);
        if (cap >= dist) cap = 0;  // ufuk gerçek mesafeden kısa: sınır anlamsız
        return new HorizonConfig(enabled, dist, cap);
    }

    /** Ufuk açıkken bu oturumda kullanılacak gerçek görüş mesafesi (kullanıcının değeri daha düşükse o kalır). */
    public int sessionRenderDistance(int userRd) {
        return enabled && rdCap > 0 && userRd > rdCap ? rdCap : userRd;
    }

    private static int num(String s, int def) {
        if (s == null) return def;
        try {
            return Integer.parseInt(s.trim().toLowerCase(Locale.ROOT));
        } catch (NumberFormatException e) {
            return def;
        }
    }

    private static int clamp(int v, int lo, int hi) {
        return Math.max(lo, Math.min(hi, v));
    }
}
