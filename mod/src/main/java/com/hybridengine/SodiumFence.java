package com.hybridengine;

import com.mojang.blaze3d.buffers.GpuFence;

import org.lwjgl.opengl.GL32C;

/**
 * Ultra Benchmark: Sodium her karenin sonunda (Minecraft.runTick RETURN) kendi glFenceSync'ini koyar ve kare başında
 * cpuRenderAheadLimit'i aşan en eski çiti bekleyip siler. Bu sürücüde her glFenceSync onlarca µs. Sodium'un bu üç
 * çağrısı HybridMixinPlugin tarafından buraya yönlendirilir; Ultra'da Sodium'a gerçek çit yerine etiketli bir kimlik
 * verilir ve o kimlik {@link SharedFence}'in paylaşılan çitine bağlanır. Böylece halkalar ve Sodium için
 * {@link SharedFence#period} karede bir tek GL çiti konur. Sodium'un bekleme sırası aynen sürer; paylaşılan çit
 * daha geç konabildiği için bekleme en fazla daha temkinli olur. Ultra dışında çağrılar doğrudan GL'ye gider.
 * Kimlikler TAG | dilim biçimindedir: NVIDIA gerçek GLsync için küçük tamsayılar döndürür, işaretçi döndüren
 * sürücülerde de kullanıcı adresleri 2^47'nin altındadır; TAG ikisiyle de çakışmaz.
 * Yalnızca çizim iş parçacığı.
 */
public final class SodiumFence {
    private SodiumFence() {}

    /** SelfTest A/B anahtarı (yalnızca SharedFence.use() iken etkili). */
    public static boolean enabled = true;
    public static long shared;
    private static final int SLOTS = 64;  // kuyruk en çok cpuRenderAheadLimit+1 (Sodium ayarı en çok 9)
    private static final GpuFence[] table = new GpuFence[SLOTS];
    private static final long TAG = 0x7E00_0000_0000_0000L;
    private static long nextId;

    private static boolean fake(long sync) {
        return (sync & ~(SLOTS - 1L)) == TAG;
    }

    public static long fenceSync(int condition, int flags) {
        if (!enabled || !SharedFence.use()) return GL32C.glFenceSync(condition, flags);
        int i = (int) (nextId++ % SLOTS);
        if (table[i] != null) return GL32C.glFenceSync(condition, flags);  // beklenmedik derin kuyruk: gerçek çit
        table[i] = SharedFence.handle();
        shared++;
        return TAG | i;
    }

    public static int clientWaitSync(long sync, int flags, long timeout) {
        if (!fake(sync)) return GL32C.glClientWaitSync(sync, flags, timeout);
        GpuFence f = table[(int) (sync & (SLOTS - 1))];
        if (f == null) return GL32C.GL_ALREADY_SIGNALED;
        return f.awaitCompletion(timeout) ? GL32C.GL_CONDITION_SATISFIED : GL32C.GL_TIMEOUT_EXPIRED;
    }

    public static void deleteSync(long sync) {
        if (!fake(sync)) {
            GL32C.glDeleteSync(sync);
            return;
        }
        int i = (int) (sync & (SLOTS - 1));
        GpuFence f = table[i];
        table[i] = null;
        if (f != null) f.close();
    }
}
