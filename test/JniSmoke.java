import com.hybridengine.NativeBridge;
import com.hybridengine.SpscRing;

import java.nio.ByteBuffer;
import java.nio.file.Path;

/** Minecraft'sız duman testi: engine.dll yüklenir, LuaJIT boot.lua'yı çalıştırır, HUD metni doğrulanır. */
public final class JniSmoke {
    public static void main(String[] args) {
        System.load(Path.of(args[0]).toAbsolutePath().toString());
        ByteBuffer shared = NativeBridge.allocateShared();

        int rc = NativeBridge.init(shared);
        String hud = NativeBridge.readHud(shared);
        int rc2 = NativeBridge.init(shared);  // ikinci init yeni durum açmamalı
        NativeBridge.shutdown();

        System.out.println("[JniSmoke] rc=" + rc + " rc2=" + rc2 + " hud=\"" + hud + "\"");
        if (rc != 0 || rc2 != 0 || !hud.startsWith("Hibrit Motor Aktif!")) {
            System.out.println("[JniSmoke] BASARISIZ");
            System.exit(1);
        }
        int mask = cullCheck();
        System.out.println("[JniSmoke] cpuPath=" + NativeBridge.cpuPath() + " cullMask=0b" + Integer.toBinaryString(mask));
        if (mask != 0b0101) {
            System.out.println("[JniSmoke] CULL BASARISIZ (beklenen 0b101)");
            System.exit(1);
        }
        if (!hwCheck(shared)) {
            System.out.println("[JniSmoke] HW BASARISIZ");
            System.exit(1);
        }
        if (!ringCheck()) {
            System.out.println("[JniSmoke] RING BASARISIZ");
            System.exit(1);
        }
        if (!controllerCheck(shared)) {
            System.out.println("[JniSmoke] KONTROLCU BASARISIZ");
            System.exit(1);
        }
        System.out.println("[JniSmoke] BASARILI");
    }

    // hwBoost en az öncelik + zamanlayıcı adımlarını başarmalı; GL bağlamı yokken renderProbe çökmeden -1 dönmeli.
    private static boolean hwCheck(ByteBuffer shared) {
        int mask = NativeBridge.hwBoost();
        int probe = NativeBridge.renderProbe(shared, true);
        NativeBridge.shutdown();  // öncelik ve zamanlayıcı geri bırakılır
        System.out.println("[JniSmoke] hwBoost maske=0b" + Integer.toBinaryString(mask) + " renderProbe(GL yok)=" + probe);
        int need = NativeBridge.HW_PRIORITY | NativeBridge.HW_THREAD | NativeBridge.HW_TIMER;
        return (mask & need) == need && probe == -1;
    }

    // Java üretici (bu thread) + native worker (controller.lua). 40 ms x 400 = 16 s -> LOD 5'e çıkmalı, kayıt kaybı olmamalı.
    // Zero-GC: push + lod/frames okuma döngüsünde bu thread'in tahsisi 0 B olmalı.
    private static boolean controllerCheck(ByteBuffer shared) {
        if (NativeBridge.init(shared) != 0) return false;
        SpscRing ring = new SpscRing(1024);
        ByteBuffer state = NativeBridge.allocateAligned(NativeBridge.CTL_BYTES);
        int rc = NativeBridge.controllerStart(ring.buffer(), state);
        if (rc != 0) {
            System.out.println("[JniSmoke] controllerStart hata kodu " + rc);
            return false;
        }
        var mx = (com.sun.management.ThreadMXBean) java.lang.management.ManagementFactory.getThreadMXBean();
        long tid = Thread.currentThread().threadId();
        // JIT ısınması: tüketilmeyen ayrı halka/durum üzerinde aynı yollar (dolu halka yolu dahil).
        SpscRing warmRing = new SpscRing(1024);
        ByteBuffer warmState = NativeBridge.allocateAligned(NativeBridge.CTL_BYTES);
        float[] stats = new float[NativeBridge.STAT_COUNT];
        warmState.putInt(NativeBridge.CTL_STAT_SEQ, 2);  // readStats'ın kopya yolu da ısınsın (seq 0 erken döner)
        int warmSum = 0, warmSeq = 0;
        for (int i = 0; i < 200_000; i++) {
            warmRing.push(NativeBridge.REC_FRAME_MS, i, 40.0);
            warmSum += NativeBridge.lod(warmState) + NativeBridge.frames(warmState) + NativeBridge.pressure(warmState);
            warmSeq += NativeBridge.readStats(warmState, stats);
            if ((i & 4095) == 0) LockSupportPark.ms(0);
        }
        if (warmSum != 0 || warmSeq != 400_000) return false;
        final int n = 400;
        int lodSum = 0;
        long before = mx.getThreadAllocatedBytes(tid);
        for (int i = 0; i < n; ) {
            if (ring.push(NativeBridge.REC_FRAME_MS, i, 40.0)) i++;
            lodSum += NativeBridge.lod(state) + NativeBridge.pressure(state);  // render thread'in kare başı okumaları
            NativeBridge.readStats(state, stats);  // HUD okuması (seqlock) da tahsissiz olmalı
            if ((i & 31) == 0) LockSupportPark.ms(1);
        }
        long allocated = mx.getThreadAllocatedBytes(tid) - before;
        for (int w = 0; w < 200 && NativeBridge.frames(state) < n; w++) LockSupportPark.ms(5);
        int lod = NativeBridge.lod(state), frames = NativeBridge.frames(state), err = NativeBridge.controllerError(state);
        double ema = NativeBridge.emaMs(state);
        int seq = NativeBridge.readStats(state, stats);  // 40 ms x 400 = 16 s -> 8 pencere, seq 16
        NativeBridge.shutdown();  // worker'ı durdurur
        System.out.printf("[JniSmoke] kontrolcu: lod=%d ema=%.1f ms kayit=%d hata=%d uretici tahsisi=%d B (lodSum=%d)%n",
                lod, ema, frames, err, allocated, lodSum);
        int pressure = NativeBridge.pressure(state);
        System.out.printf("[JniSmoke] istatistik: seq=%d p50=%.2f p99=%.2f max=%.2f ms fps=%.2f low1=%.2f baski=%d%n", seq,
                stats[NativeBridge.STAT_P50], stats[NativeBridge.STAT_P99], stats[NativeBridge.STAT_MAX],
                stats[NativeBridge.STAT_FPS], stats[NativeBridge.STAT_LOW1], pressure);
        boolean statsOk = seq == 16 && stats[NativeBridge.STAT_P50] == 40f && stats[NativeBridge.STAT_MAX] == 40f
                && stats[NativeBridge.STAT_LOW1] == 40f && pressure == 0 && Math.abs(stats[NativeBridge.STAT_FPS] - 25f) < 0.01f;
        return lod == 5 && frames == n && err == 0 && allocated == 0 && statsOk;
    }

    /** Tahsissiz kısa bekleme (Thread.sleep InterruptedException yolu yerine). */
    private static final class LockSupportPark {
        static void ms(long ms) {
            java.util.concurrent.locks.LockSupport.parkNanos(ms * 1_000_000L);
        }
    }

    // Java üretici thread + C++ tüketici (bu thread) aynı anda çalışır. Kayıp/tekrar varsa sayaç ya da son değer tutmaz.
    // Zero-GC: ısınmadan sonraki push döngüsünde üretici thread'in tahsis ettiği bayt 0 olmalı.
    private static boolean ringCheck() {
        final int warm = 1_000_000, n = 5_000_000, type = 3;
        SpscRing ring = new SpscRing(1024);
        long[] allocated = {-1};
        Thread producer = new Thread(() -> {
            var mx = (com.sun.management.ThreadMXBean) java.lang.management.ManagementFactory.getThreadMXBean();
            long tid = Thread.currentThread().threadId();
            for (int i = 0; i < warm; ) if (ring.push(type, i, i)) i++;  // JIT ısınması
            long before = mx.getThreadAllocatedBytes(tid);
            for (int i = warm; i < n; ) if (ring.push(type, i, i)) i++;
            allocated[0] = mx.getThreadAllocatedBytes(tid) - before;
        });

        long t0 = System.nanoTime();
        producer.start();
        long total = 0;
        while (total < n) {
            int got = NativeBridge.ringDrain(ring.buffer());
            if (got < 0) throw new IllegalStateException("ringDrain hata kodu " + got);
            total += got;
        }
        try { producer.join(); } catch (InterruptedException e) { throw new IllegalStateException(e); }
        double nsPer = (System.nanoTime() - t0) / (double) n;
        double last = NativeBridge.ringLast(type);

        System.out.printf("[JniSmoke] ring: %d kayit, son=%.0f, %.1f ns/kayit, uretici tahsisi=%d B%n",
                total, last, nsPer, allocated[0]);
        return total == n && last == n - 1 && allocated[0] == 0;
    }

    // Kamera orijinde, +Z'ye bakıyor, 90° FOV. Kutular: 0 önde, 1 arkada, 2 sol kenarı kesiyor, 3 tamamen solda.
    private static int cullCheck() {
        ByteBuffer f = NativeBridge.allocateAligned(NativeBridge.FRUSTUM_BYTES);
        float[][] planes = { // nx, ny, nz, d — içeride: n·p + d >= 0
                {1, 0, 1, 0}, {-1, 0, 1, 0}, {0, 1, 1, 0}, {0, -1, 1, 0}, {0, 0, 1, -0.05f}, {0, 0, -1, 100},
                {0, 0, 0, 1}, {0, 0, 0, 1}};
        for (int c = 0; c < 4; c++)
            for (int p = 0; p < 8; p++) f.putFloat((c * 8 + p) * 4, planes[p][c]);

        float[][] box = { // minX, minY, minZ, maxX, maxY, maxZ
                {-1, -1, 10, 1, 1, 12}, {-1, -1, -12, 1, 1, -10}, {-50, -1, 5, -4, 1, 6}, {-50, -1, 5, -20, 1, 6}};
        ByteBuffer b = NativeBridge.allocateAligned(NativeBridge.boxesBytes(box.length));
        int stride = b.capacity() / (6 * 4);
        for (int i = 0; i < box.length; i++)
            for (int a = 0; a < 6; a++) b.putFloat((a * stride + i) * 4, box[i][a]);

        ByteBuffer m = NativeBridge.allocateAligned(64);
        int rc = NativeBridge.cull(f, b, box.length, m);
        if (rc != 1) throw new IllegalStateException("cull hata kodu " + rc);
        return m.get(0) & 0xFF;
    }
}
