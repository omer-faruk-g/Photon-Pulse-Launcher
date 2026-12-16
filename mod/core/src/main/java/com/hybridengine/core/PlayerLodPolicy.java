package com.hybridengine.core;

/**
 * Oyuncu LOD kuralları (Minecraft'tan bağımsız, birim testli). Kalabalık sunucuda (KitPvP, lobi) her görünür oyuncu
 * model + zırh + eldeki eşya + pelerin + saplanmış oklar + isim etiketi + gölge olarak çizilir; oyuncu sayısı arttıkça
 * FPS'i düşüren kısım, uzakta zaten seçilemeyen süslerdir. Bu sınıf yalnızca uzaklık eşiklerini hesaplar:
 * <ul>
 * <li>{@link #DETAIL}: pelerin, saplanmış ok/arı iğnesi, omuzdaki papağan çizilmez (PvP bilgisi taşımaz).</li>
 * <li>{@link #NAME}: isim etiketi ve altındaki skor satırı çizilmez.</li>
 * <li>{@link #SHADOW}: oyuncu gölgesi çizilmez (gölge, altındaki blokları tek tek tarar).</li>
 * </ul>
 * Model, zırh ve eldeki eşya hiçbir uzaklıkta kesilmez: rakibin zırhını ve silahını görmek oyun bilgisidir.
 * Baskı (controller.lua 0-3) 2 ve üstündeyse eşikler yarıya iner. Yerel oyuncu üçüncü şahıs kamerada kameraya en çok
 * ~4 blok uzaktadır; en küçük eşik bunun üstünde tutulur, böylece kendi karakterin hiç etkilenmez.
 */
public final class PlayerLodPolicy {
    private PlayerLodPolicy() {}

    public static final int DETAIL = 1, NAME = 2, SHADOW = 4;
    /** En küçük eşik (blok): üçüncü şahıs kamera mesafesinin (4) üstü. */
    public static final double MIN_DIST = 6.0;

    /** Varsayılanlar (blok); hybridengine.properties: playerLod.detail / playerLod.name / playerLod.shadow, 0 = kapalı. */
    public static final double DEFAULT_DETAIL = 24.0, DEFAULT_NAME = 40.0, DEFAULT_SHADOW = 12.0;

    private static double detailSq = sq(DEFAULT_DETAIL), nameSq = sq(DEFAULT_NAME), shadowSq = sq(DEFAULT_SHADOW);

    /** Ayarları uygular; 0 ya da negatif = o kural kapalı, MIN_DIST altı MIN_DIST'e yükseltilir. */
    public static void configure(double detail, double name, double shadow) {
        detailSq = limitSq(detail);
        nameSq = limitSq(name);
        shadowSq = limitSq(shadow);
    }

    /** Ayar metnini blok sayısına çevirir: "off"/"false"/"0" = 0, geçersiz = varsayılan. */
    public static double parse(String s, double def) {
        if (s == null) return def;
        String t = s.trim();
        if (t.equalsIgnoreCase("off") || t.equalsIgnoreCase("false")) return 0;
        try {
            double v = Double.parseDouble(t);
            return Double.isFinite(v) ? Math.max(0, v) : def;
        } catch (NumberFormatException e) {
            return def;
        }
    }

    /** Kameraya uzaklığın karesi ve baskıya göre kesilecek parçaların bit maskesi (DETAIL | NAME | SHADOW). */
    public static int cuts(double distSq, int pressure) {
        double k = pressure >= 2 ? 0.25 : 1.0;  // eşik yarıya = kare dörtte bire
        double floor = MIN_DIST * MIN_DIST;
        int m = 0;
        if (detailSq > 0 && distSq > Math.max(floor, detailSq * k)) m |= DETAIL;
        if (nameSq > 0 && distSq > Math.max(floor, nameSq * k)) m |= NAME;
        if (shadowSq > 0 && distSq > Math.max(floor, shadowSq * k)) m |= SHADOW;
        return m;
    }

    private static double limitSq(double d) {
        return d <= 0 ? 0 : sq(Math.max(MIN_DIST, d));
    }

    private static double sq(double d) {
        return d * d;
    }
}
