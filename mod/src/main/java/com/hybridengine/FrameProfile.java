package com.hybridengine;

/**
 * Kare içi aşama süreleri (ns). Yalnızca -Dhybridengine.profile=true ya da SelfTest ile açık; kapalıyken ON sabit
 * false olduğundan JIT çağrıları siler (normal oyun etkilenmez). System.nanoTime Windows'ta QueryPerformanceCounter,
 * Linux'ta CLOCK_MONOTONIC. Tahsis yok; yalnızca render thread'i yazar.
 * <p>
 * Aşamalar kare sırasıyla: tick (swap sonundan render başına: istemci tick, girdi, olaylar), pre (render başından
 * dünyaya), world (renderLevel; bridge hariç), bridge (kare sonu Java -> native halka + paylaşımlı durum okuma),
 * post (ölçekli hedef büyütme + CAS), late (dünya sonrası GUI öncesi: outline, post efekt, sis, derinlik temizleme),
 * gui (HUD, ekran, tost, GuiRenderer; runTick'te blit'e kadar), blit (ana hedef -> ekran), swap (flipFrame: olay
 * yoklama + glfwSwapBuffers ya da çit). İç içe: glget (post içinde: büyütme öncesi GL durum okuma, glGet/glIsEnabled),
 * fence (swap içinde: atlanan karede GPU çit beklemesi).
 */
public final class FrameProfile {
    private FrameProfile() {}

    public static final boolean ON = Boolean.getBoolean("hybridengine.profile") || SelfTest.ON;
    private static final boolean LOG = Boolean.getBoolean("hybridengine.profile");
    public static final int TICK = 0, PRE = 1, WORLD = 2, BRIDGE = 3, POST = 4, LATE = 5, GUI = 6, BLIT = 7, SWAP = 8,
            STATE = 9, FENCE = 10, N = 11;
    private static final String[] NAME = {"tick", "pre", "world", "bridge", "post", "late", "gui", "blit", "swap", "glget",
            "fence"};

    private static final long[] sum = new long[N], min = new long[N];
    private static final long[] cur = new long[N];  // bu karenin aşama toplamı
    private static long last, frameStart, frames, totalSum, totalMin = Long.MAX_VALUE, nextLogNs;

    static {
        reset();
    }

    /** GameRenderer.render başı: önceki kareyi kapatır. */
    public static void frameStart() {
        long now = System.nanoTime();
        if (last != 0) cur[TICK] += now - last;
        if (frameStart != 0) {
            long t = now - frameStart;
            totalSum += t;
            if (t < totalMin) totalMin = t;
            for (int i = 0; i < N; i++) {
                sum[i] += cur[i];
                if (cur[i] < min[i]) min[i] = cur[i];
                cur[i] = 0;
            }
            frames++;
        }
        frameStart = now;
        last = now;
        if (LOG && now >= nextLogNs) {
            if (nextLogNs != 0 && frames > 0) HybridEngineClient.LOG.info("Profil (2 s) | {}", summary());
            reset();
            nextLogNs = now + 2_000_000_000L;
        }
    }

    /** Önceki işaretten bu yana geçen süre aşamaya yazılır. */
    public static void mark(int stage) {
        long now = System.nanoTime();
        if (last != 0) cur[stage] += now - last;
        last = now;
    }

    /** İç içe ölçüm (bridge): süre aşamaya eklenir ve kapsayan aşamadan düşülür. */
    public static void nested(int stage, int outer, long t0) {
        long d = System.nanoTime() - t0;
        cur[stage] += d;
        cur[outer] -= d;
    }

    public static void reset() {
        java.util.Arrays.fill(sum, 0);
        java.util.Arrays.fill(min, Long.MAX_VALUE);
        frames = totalSum = 0;
        totalMin = Long.MAX_VALUE;
    }

    /** "tick ort/min ns | ... | toplam ort/min ns (FPS) | N kare". */
    public static String summary() {
        if (frames == 0) return "veri yok";
        StringBuilder sb = new StringBuilder(256);
        for (int i = 0; i < N; i++)
            sb.append(NAME[i]).append(' ').append(sum[i] / frames).append('/').append(min[i]).append(" | ");
        long avg = totalSum / frames;
        return sb.append("toplam ").append(avg).append('/').append(totalMin).append(" ns (")
                .append(Math.round(1e9 / avg)).append(" FPS) | ").append(frames).append(" kare | ns ort/min").toString();
    }
}
