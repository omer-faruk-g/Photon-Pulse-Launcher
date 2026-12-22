package com.hybridengine.render;

import com.hybridengine.FrameGen;
import com.hybridengine.HybridEngineClient;
import com.hybridengine.core.DisplayHz;
import com.hybridengine.core.DynResPolicy;

import net.minecraft.client.Minecraft;

import org.lwjgl.glfw.GLFW;
import org.lwjgl.glfw.GLFWVidMode;

/**
 * 7.8 dinamik çözünürlük ({@code render.dynamic=true}, launcher Performans > Görüntü kutucuğu; varsayılan kapalı).
 * Dünya ölçeği kare süresine göre {@code render.dynamicMin} ile elle seçilen ölçek (render.scale, tavan) arasında
 * kendiliğinden oynar; karar {@link DynResPolicy}'de (kapalı döngü: düşüş kazanç getirmezse geri alınır, CPU
 * darboğazında görüntü bulanıklaşmaz). Hedef {@code render.dynamicTarget}: "auto" = FPS sınırı varsa o, yoksa ekran
 * yenileme hızı (kare üretimi açıksa gerçek kare hedefi Hz / çarpan); ya da sayı (FPS).
 * <p>
 * Ölçek değişimi ölçekli hedefin yeniden boyutlanması demektir (WorldTarget); TAAU geçmişi tam çözünürlükte olduğundan
 * geçerli kalır. Render thread'i, kare başına tahsis yok.
 */
public final class DynamicRes {
    private DynamicRes() {}

    public static boolean enabled;
    public static int min = DynResPolicy.DEFAULT_MIN;
    /** 0 = auto. */
    public static int targetFps;

    private static final DynResPolicy P = new DynResPolicy();
    private static long lastNs;
    private static int cfgMax = -1, cfgMin = -1;
    private static double cfgFps = -1;
    private static long nextLogNs;

    /** GameRendererScaleMixin: bu kare kullanılacak ölçek. */
    public static int effective(int manual) {
        return enabled && cfgMax > 0 ? Math.min(manual, P.scale()) : manual;
    }

    /** Her gerçek kare, renderLevel'dan hemen önce (render thread). */
    public static void frame(Minecraft mc, int manual) {
        long now = System.nanoTime();
        if (!enabled || mc.level == null) {
            lastNs = 0;
            cfgMax = -1;
            return;
        }
        double fps = targetFps(mc);
        if (manual != cfgMax || min != cfgMin || Math.abs(fps - cfgFps) > 0.5) {
            P.configure(manual, min, fps);
            P.reset();
            cfgMax = manual;
            cfgMin = min;
            cfgFps = fps;
            lastNs = 0;
        }
        double frameMs = lastNs != 0 ? (now - lastNs) / 1e6 : 0;
        if (lastNs != 0 && P.frame(frameMs, now / 1_000_000L)) {
            if (now >= nextLogNs) {
                nextLogNs = now + 5_000_000_000L;
                HybridEngineClient.LOG.info("7.8 dinamik cozunurluk: %{} (tavan %{}, taban %{}, hedef {} FPS, kare {} ms){}",
                        P.scale(), cfgMax, min, Math.round(fps), String.format("%.2f", frameMs),
                        P.cpuBound(now / 1_000_000L) ? " | CPU darbogazi: dusus beklemede" : "");
            }
        }
        lastNs = now;
    }

    private static double targetFps(Minecraft mc) {
        if (targetFps > 0) return targetFps;
        int limit = mc.options.framerateLimit().get();
        boolean vsync = mc.options.enableVsync().get();
        double hz = hz(mc);
        double t = !vsync && limit > 0 && limit < 260 ? limit : hz;
        if (!vsync && !com.hybridengine.PresentCap.active() && FrameGen.enabled && !FrameGen.unavailable() && FrameGen.factor > 1)
            t = t / FrameGen.factor;  // yalnızca sınırsız sunumda: sınır açıkken hedef gerçek kare = ekran Hz
        return Math.max(30, t);
    }

    private static int cachedHz;
    private static long hzAt;

    private static int hz(Minecraft mc) {
        long now = System.nanoTime();
        if (cachedHz > 0 && now - hzAt < 5_000_000_000L) return cachedHz;
        hzAt = now;
        int forced = DisplayHz.override();
        if (forced > 0) return cachedHz = forced;
        long win = mc.getWindow().getWindow();
        long mon = GLFW.glfwGetWindowMonitor(win);
        if (mon == 0) mon = GLFW.glfwGetPrimaryMonitor();
        GLFWVidMode m = mon == 0 ? null : GLFW.glfwGetVideoMode(mon);
        return cachedHz = m == null || m.refreshRate() <= 0 ? 60 : m.refreshRate();
    }

    /** F3 / SelfTest satırı. */
    public static String status() {
        if (!enabled) return "kapali";
        return "%" + P.scale() + " (tavan %" + cfgMax + ", hedef " + Math.round(cfgFps) + " FPS, dusus " + P.drops
                + ", yukselis " + P.rises + ", geri alma " + P.reverts + ")";
    }
}
