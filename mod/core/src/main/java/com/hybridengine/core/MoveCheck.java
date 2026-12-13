package com.hybridengine.core;

/**
 * v6.3 Fair-Play hafif hareket denetimi (dünya sahibinin entegre sunucusunda, konuk başına; Minecraft'tan bağımsız).
 * Her sunucu tick'inde oyuncunun konum değişimi ve durumu verilir; sonuç OK, SETBACK (son geçerli konuma çek) ya da
 * KICK'tir. Kurallar bilerek cömerttir: yanlış alarm, kaçırılan hileden daha kötüdür.
 *
 *  - Hız: 20 tick'lik pencerede yatay yol, durumun izin verdiği bütçeyi (%35 pay + 2 blok) aşarsa.
 *  - Uçma: uçma izni yokken 40 tick'ten uzun havada kalıp bu sürede alçalmamak (süzülme/yükselme).
 *  - Menzil: hayatta kalma modunda göz-kutu mesafesi 3 blok + 0,9 gecikme payını aşan vuruş (reach()).
 * 3 ihlal 30 saniye içinde olursa KICK.
 */
public final class MoveCheck {
    public enum Result { OK, SETBACK, KICK }

    /** Bir tick'in girdisi. exempt: yaratıcı/izleyici, uçma izni, elytra, binek, riptide, sıvı, tırmanma, yakın zamanda hasar. */
    public record Tick(double dx, double dy, double dz, boolean onGround, boolean exempt, double speedAttr, boolean ice,
                       boolean levitating) {}

    public static final int WINDOW = 20, AIR_LIMIT = 40, VIOLATIONS_TO_KICK = 3, VIOLATION_MEMORY_TICKS = 600;
    public static final double REACH = 3.0, REACH_SLACK = 0.9, TELEPORT_JUMP = 16.0;

    private final double[] hist = new double[WINDOW];
    private int idx, filled, airTicks, sinceViolation = Integer.MAX_VALUE / 2, violations;
    private double airStartY, airMinDy, relY;

    /** Bir tick için en fazla yatay yol (blok). Koşarak zıplama ~0,36; hız iksiri ve buz payı eklenir. */
    static double budget(Tick t) {
        double base = 0.36 * Math.max(1.0, t.speedAttr() / 0.1);  // speedAttr: hareket hızı özniteliği (temel 0,1)
        if (t.ice()) base *= 2.8;  // mavi buzda koşarak zıplama
        return base;
    }

    public Result tick(Tick t) {
        sinceViolation++;
        if (sinceViolation > VIOLATION_MEMORY_TICKS) violations = 0;
        double h = Math.hypot(t.dx(), t.dz());
        // v6.4: sonlu olmayan değer (NaN/sonsuz) pencereyi kalıcı olarak NaN yapıp denetimi susturamaz.
        if (!Double.isFinite(h) || !Double.isFinite(t.dy())) {
            reset();
            return Result.OK;
        }
        if (t.exempt() || h > TELEPORT_JUMP) {  // muaf durum ya da ışınlanma (inci, komut, boyut geçişi): pencere sıfırlanır
            reset();
            return Result.OK;
        }
        hist[idx] = h;
        idx = (idx + 1) % WINDOW;
        if (filled < WINDOW) filled++;
        double sum = 0;
        for (int i = 0; i < filled; i++) sum += hist[i];
        boolean speed = filled == WINDOW && sum > budget(t) * WINDOW * 1.35 + 2.0;

        // Uçma: havadayken yükseklik değişimi izlenir; alçalmadan uzun süre kalmak şüphelidir.
        boolean fly = false;
        if (t.onGround() || t.levitating()) {
            airTicks = 0;
            relY = 0;
        } else {
            if (airTicks == 0) {
                airStartY = 0;
                airMinDy = 0;
            }
            airTicks++;
            relY += t.dy();
            airMinDy = Math.min(airMinDy, relY);
            fly = airTicks > AIR_LIMIT && relY >= airStartY - 0.5 && airMinDy > -1.0;
        }
        if (!speed && !fly) return Result.OK;
        violations++;
        sinceViolation = 0;
        reset();
        return violations >= VIOLATIONS_TO_KICK ? Result.KICK : Result.SETBACK;
    }

    /** Vuruş menzili: true = izin ver. dist: oyuncunun göz noktasından hedefin kutusuna en kısa mesafe. */
    public boolean reach(double dist, boolean creative) {
        if (creative || dist <= REACH + REACH_SLACK) return true;
        violations++;
        sinceViolation = 0;
        return false;
    }

    public boolean shouldKick() { return violations >= VIOLATIONS_TO_KICK; }

    public void reset() {
        java.util.Arrays.fill(hist, 0);
        filled = 0;
        idx = 0;
        airTicks = 0;
        relY = 0;
    }
}
