package com.hybridengine;

import com.hybridengine.core.DisplayHz;
import com.hybridengine.render.RenderScale;

import org.lwjgl.glfw.GLFW;
import org.lwjgl.glfw.GLFWVidMode;
import org.lwjgl.opengl.GL32;

import net.fabricmc.loader.api.FabricLoader;

import net.minecraft.client.Minecraft;

/**
 * Sunum sınırı: oyun her kareyi çizer ama glfwSwapBuffers yalnızca ekran tazeleme hızında çağrılır.
 * Optimus'ta her swap CPU'yu ~0,85 ms bloke eder; atlanan karelerde bu bekleme olmaz. Ekrana giden kare sayısı
 * değişmez (60 Hz panelde 60), yalnızca oyun döngüsü hızlanır. Atlanan karelerde GPU kuyruğu çit (fence) ile
 * en çok 2 kare önde tutulur: swap'ın doğal kısması olmadan sürücü kuyruğu sınırsız büyümesin (gecikme).
 * VSync açıkken devre dışı. Tahsis yok (çit halkası sabit dizi).
 * <p>
 * Ultra Benchmark (benchmark.skyOnly) açıkken ekrana gitmeyecek karede ana hedefin ekran tamponuna kopyası
 * (blitToScreen) da atlanır: swap kararı kopyadan önce verilir ve aynı karenin swap'ında kullanılır.
 * Normal oyunda kopya her karede yapılır.
 * <p>
 * Ultra Benchmark'ta ayrıca (her biri ayrı anahtar, SelfTest A/B için): ekrana gitmeyecek karede GUI (HUD, tost,
 * GuiRenderer), ana hedef temizlikleri (kare başı renk+derinlik, GUI öncesi derinlik) ve dünya hedefi temizlikleri
 * (clear geçişi, el öncesi derinlik) ve ölçekli dünyanın ana hedefe büyütülmesi yapılmaz, glfwPollEvents en
 * çok POLL_NS'de bir çağrılır, Sodium yüklüyse kendi çitimiz konmaz (Sodium her karede çit koyup CPU'yu
 * cpuRenderAheadLimit kare önde tutar; ikinci çit yalnızca glFenceSync maliyeti ekler). Kare üretimi açıkken
 * GUI/temizlik atlanmaz (tam kare kopyası GUI içermeli).
 */
public final class PresentCap {
    private PresentCap() {}

    /** Hz; 0 kapalı, -1 ekranın tazeleme hızı. */
    public static int limit = 0;
    public static int presentedPerSec;
    /** Ultra Benchmark'ta ekrana gitmeyen karenin kopyasını atla (SelfTest A/B için çalışma anı anahtarı). */
    public static boolean skipBlit = true;
    public static long blitsSkipped;
    /** Ultra Benchmark anahtarları (yalnızca skyOnly + sınır açıkken etkili). */
    public static boolean skipGui = true, pollDecimate = true, skipClear = true, dedupeFence = true, skipWorldClear = true,
            skipUpscale = true;
    /**
     * Varsayılan açık (README ve HUD'da etiketli): ekrana gitmeyen karede gökyüzü geçişi ve sis kurulumu da atlanır. skyOnly'de
     * dünya yalnızca gökyüzü olduğundan bu karelerde GPU'ya çizim gitmez; döngü FPS'i boş kare ölçer (SelfTest A/B).
     */
    public static boolean skipSkyFog = true;
    /**
     * Varsayılan açık (README ve HUD'da etiketli): ekrana gitmeyen karede GameRenderer.renderLevel hiç çağrılmaz (kamera,
     * ışık dokusu, nişan hedefi, frustum, sis, gökyüzü). Ekrana giden karede hepsi güncel hâliyle yeniden yapılır.
     */
    public static boolean skipLevel = true;
    /** Ekrana gitmeyen karede kayıt göstergesi (Gui.renderSavingIndicator, metin düzeni) de atlanır. */
    public static boolean skipSaveIndicator = true;
    public static long guisSkipped, pollsSkipped, clearsSkipped, worldClearsSkipped, upscalesSkipped, skyFogSkipped,
            levelsSkipped;
    private static final boolean SODIUM_FENCE = FabricLoader.getInstance().isModLoaded("sodium");
    /** Olay yoklama aralığı (ns): ~125 Hz, 60 Hz sunumdan sık. */
    private static final long POLL_NS = 8_000_000L;
    private static long lastPollNs;

    private static long periodNs, nextNs;
    private static int presented;
    private static long secondNs;
    private static final long[] fences = new long[3];
    private static int fenceIdx;
    /** blitToScreen'de önceden verilen karar: 0 yok, 1 swap, 2 atla. */
    private static int predecided;

    public static boolean active() {
        return limit != 0 && !Minecraft.getInstance().options.enableVsync().get();
    }

    /** Ultra Benchmark (skyOnly) ve sunum sınırı açık mı? */
    public static boolean ultra() {
        return RenderScale.skyOnly && active();
    }

    /** RenderTarget.blitToScreen başı (ana hedef): true = bu kare ekrana gitmeyecek, kopyayı atla. */
    public static boolean skipBlitNow(long window) {
        if (!skipBlit || !ultra()) return false;
        if (predecided == 0) predecided = decide(window) ? 1 : 2;
        boolean swap = predecided == 1;
        if (!swap) blitsSkipped++;
        return !swap;
    }

    /**
     * GameRenderer.render, GUI'den önce: true = bu kare ekrana gitmeyecek, GUI çizimini atla. Karar burada verilir ve
     * aynı karenin blit/swap'ında kullanılır. Açık ekran (menü) ya da overlay varken GUI her zaman çizilir.
     */
    public static boolean skipGuiNow(long window) {
        if (!guiSkippable() || !nonPresent(window)) return false;
        guisSkipped++;
        return true;
    }

    /**
     * Minecraft.runTick başındaki ana hedef renk+derinlik temizliği ve GameRenderer.render'daki GUI öncesi derinlik
     * temizliği: true = atla (ekrana gitmeyecek, GUI'si atlanacak kare).
     */
    public static boolean skipClearNow(long window) {
        if (!skipClear || !guiSkippable() || !nonPresent(window)) return false;
        clearsSkipped++;
        return true;
    }

    /**
     * Dünya hedefinin kare başı temizliği (frame graph "clear" geçişi) ve el öncesi derinlik temizliği: true = atla
     * (ekrana gitmeyecek, GUI'si atlanacak kare). Ekrana giden karede ikisi de yapılır.
     */
    public static boolean skipWorldClearNow(long window) {
        if (!skipWorldClear || !guiSkippable() || !nonPresent(window)) return false;
        worldClearsSkipped++;
        return true;
    }

    /**
     * Ölçekli dünya hedefinin ana hedefe büyütülmesi (WorldTarget.end): true = atla (ekrana gitmeyecek, GUI'si ve
     * ekran kopyası atlanacak kare; ana hedefi okuyan olmaz). Dünya yine tam çizilir; ekrana giden karede büyütme yapılır.
     */
    public static boolean skipUpscaleNow(long window) {
        if (!skipUpscale || !guiSkippable() || !nonPresent(window)) return false;
        upscalesSkipped++;
        return true;
    }

    /** LevelRenderer.addSkyPass ve GameRenderer.renderLevel içindeki setupFog: true = atla (yalnızca skipSkyFog açıkken). */
    public static boolean skipSkyFogNow(long window) {
        if (!skipSkyFog || !guiSkippable() || !nonPresent(window)) return false;
        skyFogSkipped++;
        return true;
    }

    /** GameRenderer.render içindeki renderLevel çağrısı: true = hiç çağırma (yalnızca skipLevel açıkken). */
    public static boolean skipLevelNow(long window) {
        if (!skipLevel || !guiSkippable() || !nonPresent(window)) return false;
        levelsSkipped++;
        return true;
    }

    /** Bu kare için "ekrana gitmeyecek" kararı verildi mi (GUI/temizlik atlandı)? SelfTest yakalaması bekler. */
    public static boolean nonPresentDecided() {
        return predecided == 2;
    }

    private static boolean guiSkippable() {
        if (!skipGui || !skipBlit || FrameGen.enabled || !ultra()) return false;
        Minecraft mc = Minecraft.getInstance();
        return mc.screen == null && mc.getOverlay() == null;
    }

    // Karar karede bir kez verilir; aynı karenin GUI/blit/swap adımları onu kullanır (shouldSwap sıfırlar).
    private static boolean nonPresent(long window) {
        if (predecided == 0) predecided = decide(window) ? 1 : 2;
        return predecided == 2;
    }

    /** RenderSystem.flipFrame içindeki her pollEvents: false = bu çağrıyı atla (en çok POLL_NS'de bir yoklama). */
    public static boolean shouldPoll() {
        if (!pollDecimate || !ultra()) return true;
        long now = System.nanoTime();
        if (now - lastPollNs < POLL_NS) {
            pollsSkipped++;
            return false;
        }
        lastPollNs = now;
        return true;
    }

    /** RenderSystem.flipFrame içindeki glfwSwapBuffers'tan hemen önce: bu kare ekrana gidecek mi? */
    public static boolean shouldSwap(long window) {
        long now = System.nanoTime();
        if (now - secondNs >= 1_000_000_000L) {
            presentedPerSec = presented;
            presented = 0;
            secondNs = now;
        }
        int pre = predecided;
        predecided = 0;
        if (!active()) {
            if (fences[0] != 0 || fences[1] != 0 || fences[2] != 0) drainFences();  // sınır kapatıldı: çitleri bırak
            presented++;
            return true;
        }
        boolean swap = pre != 0 ? pre == 1 : decide(window);
        if (!swap) throttle();
        return swap;
    }

    // Zaman geldiyse swap (sayaç artar, hedef zaman ilerler).
    private static boolean decide(long window) {
        long now = System.nanoTime();
        if (periodNs == 0) periodNs = 1_000_000_000L / Math.max(30, hz(window));
        if (now < nextNs) return false;
        // Hedef zamana kilitlen; çok gerideysek (takılma) yeniden başla.
        nextNs = now - nextNs > periodNs ? now + periodNs : nextNs + periodNs;
        presented++;
        return true;
    }

    // Atlanan kare: bu karenin çitini koy, 2 kare önceki çiti bekle.
    private static void throttle() {
        if (dedupeFence && SODIUM_FENCE && ultra()) return;
        int k = fenceIdx;
        fenceIdx = (k + 1) % fences.length;
        long old = fences[fenceIdx];
        if (old != 0) {
            long t0 = FrameProfile.ON ? System.nanoTime() : 0;
            GL32.glClientWaitSync(old, GL32.GL_SYNC_FLUSH_COMMANDS_BIT, 50_000_000L);
            if (FrameProfile.ON) FrameProfile.nested(FrameProfile.FENCE, FrameProfile.SWAP, t0);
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
        int forced = DisplayHz.override();  // Android: glfwstub her zaman 60 Hz der
        if (forced > 0) {
            HybridEngineClient.LOG.info("Sunum siniri: {} Hz (launcher, {})", forced, DisplayHz.PROPERTY);
            return forced;
        }
        int r = monitorHz(window);
        HybridEngineClient.LOG.info("Sunum siniri: {} Hz (ekran)", r);
        return r;
    }

    private static int screenHz;
    private static long screenHzAt;

    /** Ekrana saniyede en çok kaç kare gider: VSync'te ekran Hz'i, sunum sınırında ayarlanan Hz. 5 sn önbellekli. */
    static int presentHz(long window) {
        if (limit > 0 && active()) return limit;
        long now = System.nanoTime();
        if (screenHz > 0 && now - screenHzAt < 5_000_000_000L) return screenHz;
        screenHzAt = now;
        int r = DisplayHz.override();
        return screenHz = Math.max(30, r > 0 ? r : monitorHz(window));
    }

    private static int monitorHz(long window) {
        long mon = GLFW.glfwGetWindowMonitor(window);
        if (mon == 0) mon = GLFW.glfwGetPrimaryMonitor();
        GLFWVidMode m = mon == 0 ? null : GLFW.glfwGetVideoMode(mon);
        return m == null || m.refreshRate() <= 0 ? 60 : m.refreshRate();  // bazı sürücüler / sanal ekranlar 0 bildirir
    }

    /** Kare üretimi ek kare sundu: yalnızca sayaç, gerçek karelerin zamanlaması değişmez. */
    static void countExtra() {
        presented++;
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
