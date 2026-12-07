package com.hybridengine;

import com.mojang.blaze3d.buffers.GpuFence;

import org.lwjgl.opengl.GL32C;

/**
 * Ultra Benchmark: MappableRingBuffer döndürmelerinin (sis, dinamik uniform, bulut, GUI halkaları) her biri kendi
 * glFenceSync'ini koyar; bu sürücüde her çit onlarca µs. Aynı kare içindeki döndürmeler tek bir paylaşılan çite
 * bağlanır; çit kare sonunda (RenderSystem.flipFrame sonu) bir kez konur. Daha sonra konan çit, önceki komutların
 * tamamlandığını da garanti eder; bu yüzden her halka eskisi kadar güvenli bekler, GPU işi değişmez.
 * Çit konmadan beklenirse (aynı karede) o an konur. Kapatma referans sayımıyla: son tutan kapatınca silinir.
 * Yalnızca çizim iş parçacığı.
 */
public final class SharedFence {
    private SharedFence() {}

    /** SelfTest A/B anahtarı (yalnızca Ultra Benchmark'ta etkili). */
    public static boolean enabled = true;
    /**
     * Çit kaç karede bir konur. Halkalar 3 tamponlu ve karede bir döner: k. karede kullanılan tampon k+3'te beklenir,
     * çit en geç k+1 sonunda konmuş olur (2 için). Daha sık döndürmede bekleme konmamış çite düşerse o an konur.
     */
    public static int period = 2;
    public static long handles, syncs;
    private static Slot open;
    private static int frames;  // açık dilimin kapsadığı kare sayısı

    public static boolean use() {
        return enabled && PresentCap.ultra();
    }

    /** MappableRingBuffer.rotate: yeni çit yerine bu karenin paylaşılan çiti. */
    public static GpuFence handle() {
        Slot s = open;
        if (s == null) {
            open = s = new Slot();
            frames = 0;
        }
        s.refs++;
        handles++;
        return s;
    }

    /** RenderSystem.flipFrame sonu: son {@link #period} karenin döndürmelerini kapsayan tek çit. */
    public static void seal() {
        Slot s = open;
        if (s == null) return;
        if (++frames < period) return;
        frames = 0;
        open = null;
        if (s.refs > 0) s.place();  // tutan kalmadıysa çite gerek yok
    }

    private static final class Slot implements GpuFence {
        private long sync;
        private int refs;

        private void place() {
            if (sync != 0) return;
            sync = GL32C.glFenceSync(GL32C.GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
            syncs++;
        }

        @Override
        public boolean awaitCompletion(long timeoutNs) {
            if (sync == 0) {  // aynı karede bekleniyor: çiti şimdi koy
                if (open == this) open = null;
                place();
            }
            int r = GL32C.glClientWaitSync(sync, GL32C.GL_SYNC_FLUSH_COMMANDS_BIT, timeoutNs);
            if (r == GL32C.GL_TIMEOUT_EXPIRED) return false;
            if (r == GL32C.GL_WAIT_FAILED) throw new IllegalStateException("Failed to complete gpu fence");
            return true;
        }

        @Override
        public void close() {
            if (--refs > 0) return;
            // Henüz konmamış (açık) dilim yeniden kullanılır; konmuş olan silinir.
            if (sync != 0) {
                GL32C.glDeleteSync(sync);
                sync = 0;
            }
        }
    }
}
