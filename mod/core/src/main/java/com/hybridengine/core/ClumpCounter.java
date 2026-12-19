package com.hybridengine.core;

/**
 * 7.5 yığın sınırı (Minecraft'tan bağımsız, birim testli). Mob çiftlikleri ve kırılan sandıklar aynı bloğa yüzlerce
 * yer eşyası ve XP küresi bırakır; vanilla her birini ayrı model olarak çizer (yığın büyüklüğüne göre 1-5 kopya).
 * Bir blok hücresinde bu karede en çok {@code limit} tanesi çizilir; gerisi aynı yerde üst üste olduğu için görünmez.
 * <p>
 * Kare başına sıfırlanan, tahsissiz açık adresli tablo (anahtar = hücre, değer = sayı). Kapasite dolarsa sınır
 * uygulanmaz (her şey çizilir): yanlışlıkla bir şey gizlenmez.
 */
public final class ClumpCounter {
    private final long[] keys;
    private final int[] counts;
    private final long[] stamp;
    private final int mask;
    private long frame = 1;
    private int used;

    public ClumpCounter(int capacityPow2) {
        keys = new long[capacityPow2];
        counts = new int[capacityPow2];
        stamp = new long[capacityPow2];
        mask = capacityPow2 - 1;
    }

    /** Yeni kare: tablo mantıksal olarak boşalır (dizi temizliği yok). */
    public void newFrame(long f) {
        if (f != frame) {
            frame = f;
            used = 0;
        }
    }

    public static long cell(int x, int y, int z, int kind) {
        return ((long) (x & 0x3FFFFFF) << 38) | ((long) (z & 0x3FFFFFF) << 12) | ((long) (y & 0x3FF) << 2) | (kind & 3);
    }

    /** true: bu hücrede sınır aşıldı, bu nesne çizilmesin. */
    public boolean over(long key, int limit) {
        if (used * 2 >= keys.length) return false;  // tablo dolu: güvenli taraf
        int h = (int) (mix(key) & mask);
        while (true) {
            if (stamp[h] != frame) {
                stamp[h] = frame;
                keys[h] = key;
                counts[h] = 1;
                used++;
                return false;
            }
            if (keys[h] == key) return ++counts[h] > limit;
            h = (h + 1) & mask;
        }
    }

    private static long mix(long k) {
        k ^= k >>> 33;
        k *= 0xff51afd7ed558ccdL;
        k ^= k >>> 33;
        return k;
    }
}
