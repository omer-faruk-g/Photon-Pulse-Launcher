package com.hybridengine;

import org.lwjgl.glfw.GLFW;
import org.lwjgl.glfw.GLFWVidMode;
import org.lwjgl.opengl.GL32;

import net.minecraft.client.Minecraft;

/**
 * Sunum sınırı: oyun her kareyi çizer ama glfwSwapBuffers yalnızca ekran tazeleme hızında çağrılır.
 * Optimus'ta her swap CPU'yu ~0,85 ms bloke eder; atlanan karelerde bu bekleme olmaz. Ekrana giden kare sayısı
 * değişmez (60 Hz panelde 60), yalnızca oyun döngüsü hızlanır. Atlanan karelerde GPU kuyruğu çit (fence) ile
 * en çok 2 kare önde tutulur: swap'ın doğal kısması olmadan sürücü kuyruğu sınırsız büyümesin (gecikme).
 * VSync açıkken devre dışı. Tahsis yok (çit halkası sabit dizi).
 */
public final class PresentCap {
    private PresentCap() {}

    /** Hz; 0 kapalı, -1 ekranın tazeleme hızı. */
    public static int limit = 0;
    public static int presentedPerSec;

    private static long periodNs, nextNs;
    private static int presented;
    private static long secondNs;
    private static final long[] fences = new long[3];
    private static int fenceIdx;

    public static boolean active() {
        return limit != 0 && !Minecraft.getInstance().options.enableVsync().get();
    }

    /** RenderSystem.flipFrame içindeki glfwSwapBuffers'tan hemen önce: bu kare ekrana gidecek mi? */
    public static boolean shouldSwap(long window) {
        long now = System.nanoTime();
        if (now - secondNs >= 1_000_000_000L) {
            presentedPerSec = presented;
            presented = 0;
            secondNs = now;
        }
        if (!active()) {
            if (fences[0] != 0 || fences[1] != 0 || fences[2] != 0) drainFences();  // sınır kapatıldı: çitleri bırak
            presented++;
            return true;
        }
        if (periodNs == 0) periodNs = 1_000_000_000L / Math.max(30, hz(window));
        boolean swap = now >= nextNs;
        if (swap) {
            // Hedef zamana kilitlen; çok gerideysek (takılma) yeniden başla.
            nextNs = now - nextNs > periodNs ? now + periodNs : nextNs + periodNs;
            presented++;
            return true;
        }
        throttle();
        return false;
    }

    // Atlanan kare: bu karenin çitini koy, 2 kare önceki çiti bekle.
    private static void throttle() {
        int k = fenceIdx;
        fenceIdx = (k + 1) % fences.length;
        long old = fences[fenceIdx];
        if (old != 0) {
            GL32.glClientWaitSync(old, GL32.GL_SYNC_FLUSH_COMMANDS_BIT, 50_000_000L);
            GL32.glDeleteSync(old);
            fences[fenceIdx] = 0;
        }
        fences[k] = GL32.glFenceSync(GL32.GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    }

    private static void drainFences() {
        for (int i = 0; i < fences.length; i++) {
            if (fences[i] != 0) GL32.glDeleteSync(fences[i]);
            fences[i] = 0;
        }
    }

    private static int hz(long window) {
        if (limit > 0) return limit;
        long mon = GLFW.glfwGetWindowMonitor(window);
        if (mon == 0) mon = GLFW.glfwGetPrimaryMonitor();
        GLFWVidMode m = mon == 0 ? null : GLFW.glfwGetVideoMode(mon);
        int r = m == null ? 60 : m.refreshRate();
        HybridEngineClient.LOG.info("Sunum siniri: {} Hz (ekran)", r);
        return r;
    }

    /** Sınır açıkken bir sonraki swap 2 ms içinde mi (bu kare büyük olasılıkla ekrana gidecek)? Kapalıyken false. */
    public static boolean dueSoon() {
        return active() && (periodNs == 0 || System.nanoTime() + 2_000_000L >= nextNs);
    }

    /** Ayar değişince periyot yeniden hesaplanır. */
    public static void reset() {
        periodNs = 0;
        nextNs = 0;
    }
}
