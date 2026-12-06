package com.hybridengine;

import net.minecraft.client.resources.sounds.SoundInstance;
import net.minecraft.sounds.SoundSource;

/**
 * Madde 11: aynı ses aynı istemci tick'inde N kereden fazla başlatılırsa fazlası atlanır (ör. 30 tavuk, yağmur,
 * yığılmış item sesleri). Göreli (UI/oyuncunun kendi) sesler, müzik ve plaklar hiç sınırlanmaz.
 * Tablo: 128 yuvalı açık adresleme, anahtar ses konumunun kimliği (registry sabiti). Tahsis yok, render thread'i.
 */
public final class SoundLimiter {
    private SoundLimiter() {}

    private static final int SLOTS = 128, MASK = SLOTS - 1, PROBE = 8;
    private static final int[] LIMIT = {3, 2, 2, 1};  // baskıya göre aynı tick'te izin verilen tekrar
    private static final Object[] keys = new Object[SLOTS];
    private static final int[] ticks = new int[SLOTS];
    private static final int[] counts = new int[SLOTS];

    /** true = bu sesi başlatma. */
    public static boolean drop(SoundInstance s) {
        if (!HybridFlags.soundLimit || s.isRelative()) return false;
        SoundSource src = s.getSource();
        if (src == SoundSource.MUSIC || src == SoundSource.RECORDS || src == SoundSource.MASTER) return false;
        Object key = s.getLocation();
        int now = HybridFlags.tick;
        int pr = HybridFlags.pressure;
        int limit = LIMIT[pr < 0 ? 0 : Math.min(pr, 3)];
        int h = System.identityHashCode(key) & MASK;
        int free = -1;
        for (int i = 0; i < PROBE; i++) {
            int j = (h + i) & MASK;
            if (keys[j] == key && ticks[j] == now) {
                if (++counts[j] > limit) {
                    HybridFlags.soundsDropped++;
                    return true;
                }
                return false;
            }
            if (free < 0 && (keys[j] == null || ticks[j] != now)) free = j;  // boş ya da bu tick'te kullanılmamış
        }
        if (free >= 0) {
            keys[free] = key;
            ticks[free] = now;
            counts[free] = 1;
        }
        return false;  // ilk kez (ya da tablo bu tick'te dolu: sınırlama yapma)
    }
}
