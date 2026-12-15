package com.hybridengine.vkt;

import java.util.concurrent.ConcurrentHashMap;

import net.minecraft.client.renderer.texture.TextureAtlasSprite;

/**
 * Blok atlası sprite'ı -> 15 bitlik kimlik. Kimlikler derleme iş parçacıklarında (yakalama sırasında) tembel verilir,
 * yalnızca sona eklenir; render thread'i değişince tabloyu Vulkan'a gönderir (native yalnızca yeni kuyruğu yazar,
 * GPU beklemez). Kaynak paketi yeniden yüklenince {@link #reset} (tüm bölümler yeniden derlenir).
 */
public final class SpriteTable {
    private SpriteTable() {}

    private static final Object LOCK = new Object();
    // TextureAtlasSprite equals/hashCode'u ezmez: kimlik eşlemesi. get kilitsiz (her dörtgende çağrılır).
    private static volatile ConcurrentHashMap<TextureAtlasSprite, Integer> ids = new ConcurrentHashMap<>(1024);
    private static float[] uv = new float[4 * 1024];
    private static volatile int count;
    private static int epoch;

    /** Kimlik ya da -1 (tablo dolu). Derleme iş parçacıklarından çağrılır. */
    public static int id(TextureAtlasSprite s) {
        Integer fast = ids.get(s);
        if (fast != null) return fast;
        synchronized (LOCK) {
            Integer v = ids.get(s);
            if (v != null) return v;
            int n = count;
            if (n >= com.hybridengine.core.FacePacker.MAX_SPRITES) return -1;
            if (4 * n + 4 > uv.length) uv = java.util.Arrays.copyOf(uv, uv.length * 2);
            uv[4 * n] = s.getU0();
            uv[4 * n + 1] = s.getV0();
            uv[4 * n + 2] = s.getU1();
            uv[4 * n + 3] = s.getV1();
            ids.put(s, n);
            count = n + 1;
            return n;
        }
    }

    public static int count() {
        return count;
    }

    public static int epoch() {
        synchronized (LOCK) {
            return epoch;
        }
    }

    /** Render thread'i: ilk n sprite'ın UV'lerini dst'ye kopyalar (yerel bayt sırası). Dönüş n. */
    public static int copyTo(java.nio.ByteBuffer dst) {
        synchronized (LOCK) {
            int n = count;
            java.nio.FloatBuffer f = dst.order(java.nio.ByteOrder.nativeOrder()).asFloatBuffer();
            f.put(uv, 0, 4 * n);
            return n;
        }
    }

    public static void reset() {
        synchronized (LOCK) {
            ids = new ConcurrentHashMap<>(1024);
            count = 0;
            epoch++;
        }
    }
}
