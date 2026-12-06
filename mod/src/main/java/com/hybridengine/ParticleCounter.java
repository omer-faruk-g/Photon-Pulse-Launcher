package com.hybridengine;

import java.util.Queue;
import java.util.function.BiConsumer;

/**
 * Madde 7: parçacık sınırı. Toplam her tick sonunda ParticleEngine'in kuyruklarından sayılır (Map.forEach + statik,
 * yakalamasız BiConsumer = tahsis yok); tick içinde eklenenler sayaca tek tek eklenir.
 */
public final class ParticleCounter {
    private ParticleCounter() {}

    /** [baskı] -> izin verilen toplam parçacık. Baskı 0'da sınır yok (vanilla 16384/tür). */
    private static final int[] CAP = {Integer.MAX_VALUE, 4000, 1500, 500};

    public static final BiConsumer<Object, Queue<?>> SUM = (type, q) -> HybridFlags.particleCount += q.size();

    /** true = bu parçacığı ekleme. */
    public static boolean drop() {
        if (!HybridFlags.particles) return false;
        int pr = HybridFlags.pressure;
        if (HybridFlags.particleCount >= CAP[pr < 0 ? 0 : Math.min(pr, 3)]) {
            HybridFlags.particlesDropped++;
            return true;
        }
        HybridFlags.particleCount++;
        return false;
    }

    /** Baskı >= 2: blok kırma parçacık patlaması (blok başına ~64 parçacık) hiç üretilmez. */
    public static boolean skipBurst() {
        return HybridFlags.particles && HybridFlags.pressure >= 2;
    }
}
