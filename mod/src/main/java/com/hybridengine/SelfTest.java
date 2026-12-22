package com.hybridengine;

import java.awt.image.BufferedImage;
import java.nio.ByteBuffer;
import java.nio.file.Files;
import java.nio.file.Path;

import javax.imageio.ImageIO;

import com.hybridengine.render.RenderScale;
import com.mojang.blaze3d.opengl.GlTexture;
import com.mojang.blaze3d.pipeline.RenderTarget;

import net.fabricmc.loader.api.FabricLoader;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.player.LocalPlayer;

import org.lwjgl.opengl.GL11;
import org.lwjgl.opengl.GL13;
import org.lwjgl.opengl.GL30;
import org.lwjgl.system.MemoryUtil;

/**
 * Yalnızca -Dhybridengine.selftest=true ile: oyun kendini test eder ve kapanır. Kamera programla döndürülür.
 * Hi-Z: 4 yönde kapalı/kapalı/açık görüntü farkı (ilk fark gürültü tabanı) + 180° hızlı dönüş sonrası pop farkı.
 * Kare üretimi: sabit 1,5°/kare dönüşte gerçek N, ek kare, gerçek N+1 görüntüleri. Çıktı: hybridengine/selftest/*.png
 * ve log ("SELFTEST"). Tahsis yalnızca test modunda.
 */
public final class SelfTest {
    private SelfTest() {}

    public static final boolean ON = Boolean.getBoolean("hybridengine.selftest");
    /** -Dhybridengine.selftest.soft=true: yazılım çizicide (bulut, llvmpipe) kare üretimi yine de sınanabilsin. */
    public static final boolean SOFT = ON && Boolean.getBoolean("hybridengine.selftest.soft");
    private static final float FG_STEP = 1.5f;
    /** Kare üretimi ölçümünde bakış eğimi: oyuncu havadaysa (bench dünyası) yere bakmak için artırılır. */
    private static final float FG_PITCH = Integer.getInteger("hybridengine.selftest.pitch", 10);

    private static int phase, k, wait, seq, benchStep, benchFrames;
    // Kare üretimi yakalaması: ek kare ekrana hiç çıkmazsa test asılı kalmasın (~10 s @60 FPS).
    private static int seqWait, fgCapSaved;
    private static boolean fgVsyncSaved, fgBad, fgDfpsToggled;
    // Sınır / VSync açıkken kare üretimi: ad, VSync, kare üretimi, yapay yük (gerçek kare en az FG_LOAD_NS sürer)
    private static final String[] FP_NAME = {"sinir ekran Hz | yuk yok | kapali", "sinir ekran Hz | yuk yok | acik",
            "VSync | yuk yok | kapali", "VSync | yuk yok | acik", "sinir ekran Hz | yuklu | kapali",
            "sinir ekran Hz | yuklu | acik", "VSync | yuklu | kapali", "VSync | yuklu | acik"};
    private static final boolean[] FP_VSYNC = {false, false, true, true, false, false, true, true},
            FP_ON = {false, true, false, true, false, true, false, true},
            FP_LOAD = {false, false, false, false, true, true, true, true};
    private static final long FG_LOAD_NS = 40_000_000L;
    private static int fpStep, fpBaseReal;
    private static long loadNs, loadLast;
    private static final int SEQ_TIMEOUT = 600;
    private static long benchNs, benchLast;
    private static final boolean[] BENCH = Boolean.getBoolean("hybridengine.selftest.nohiz")
            ? new boolean[6] : new boolean[] {true, false, true, false, true, false};
    // -Dhybridengine.selftest.fg=true: Hi-Z kapali, kare uretimi kapali / x2 / x3 donusumlu, kamera yavasca doner
    private static final boolean FG_BENCH = Boolean.getBoolean("hybridengine.selftest.fg");
    private static final int[] FG_MODES = {1, 2, 3, 1, 2, 3, 1, 2, 3};
    // -Dhybridengine.selftest.cap=true: kare uretimi kapali, sunum siniri kapali / ekran Hz donusumlu
    private static final boolean CAP_BENCH = Boolean.getBoolean("hybridengine.selftest.cap");
    private static final boolean[] CAP_MODES = {false, true, false, true, false, true, false, true};
    // Final kıyas (phase 30): ad, sunum sınırı, kare üretimi çarpanı (1 = kapalı), dönüş °/s, statik sahne kilidi
    private static final String[] FIN_NAME = {"isinma", "sabit kamera | sinir acik", "hizli donus 120°/s | sinir acik",
            "yavas donus 15°/s | sinir acik | kilit acik", "yavas donus 15°/s | sinir acik | kilit kapali",
            "hizli donus 120°/s | sinir kapali | kare uretimi x3", "sabit kamera | sinir kapali | kare uretimi kapali"};
    private static final boolean[] FIN_CAP = {true, true, true, true, true, false, false};
    private static final int[] FIN_FG = {1, 1, 1, 1, 1, 3, 1};
    private static final float[] FIN_SPIN = {120f, 0f, 120f, 15f, 15f, 120f, 0f};
    private static final boolean[] FIN_LOCK = {true, true, true, true, false, true, true};
    private static long[] finBuf;
    private static int finN;
    private static float spinRate;
    private static long spinNs;
    private static long joinedFrames;
    private static float yaw, spin;
    private static boolean wantFinal;
    private static String finalName;
    private static int[] offA, offB, popA;
    private static final java.util.Map<String, int[]> shots = new java.util.HashMap<>();
    private static int shotW, shotH;
    private static final java.util.Map<String, Integer> shotWidths = new java.util.HashMap<>();  // boyut testi: görüntü başına

    private static final String[] RESIZE_STEPS = {"ilk", "max", "geri", "max", "geri", "f11", "f11", "simge", "geri", "1280", "max"};
    private static double resizeRef;
    private static int resizeBad;

    private static boolean quitQueued;

    /**
     * Duraklat > Kaydet ve Çık yolu: önce dünyadan çıkılır (entegre sunucu kaydedip durur), sonra oyun kapanır.
     * Dünya açıkken doğrudan stop() Util yürütücülerini sunucudan önce kapatıyor, sunucu iş parçacığı
     * "Could not schedule ConsecutiveExecutor" yazıyordu. Çizim içinde değil, istemci tick sonunda çalışır.
     */
    private static void quit() {
        phase = 14;
        if (quitQueued) return;
        quitQueued = true;
        boolean[] done = {false};
        ClientTickEvents.END_CLIENT_TICK.register(mc -> {
            if (done[0]) return;
            done[0] = true;
            if (mc.level != null) {
                mc.level.disconnect(ClientLevel.DEFAULT_QUIT_MESSAGE);
                mc.disconnectWithSavingScreen();
            }
            mc.stop();
        });
    }

    /** Her gerçek karenin başı (FrameGen.onRenderStart). */
    public static void frame() {
        if (!ON || quitQueued) return;  // çıkışta "kaydediliyor" ekranı kapatılmamalı (setScreen(null) hata atar)
        Minecraft mc = Minecraft.getInstance();
        LocalPlayer p = mc.player;
        if (p == null || mc.level == null) return;
        if (mc.screen != null) mc.setScreen(null);
        mc.getFramerateLimitTracker().onInputReceived();  // test girdisiz: vanilla AFK 30/10 FPS kisitlamasin
        if (spin != 0) look(p, yaw + spin, FG_PITCH);
        if (spinRate != 0) {  // final kıyas: zamana bağlı dönüş (FPS'ten bağımsız)
            long t = System.nanoTime();
            if (spinNs != 0) look(p, yaw + (float) (spinRate * (t - spinNs) / 1e9), 10f);
            spinNs = t;
        }
        if (loadNs != 0) {
            for (long left; (left = loadLast + loadNs - System.nanoTime()) > 0;)  // parkNanos erken dönebilir
                java.util.concurrent.locks.LockSupport.parkNanos(left);
            loadLast = System.nanoTime();
        }
        if (wait > 0) {
            wait--;
            return;
        }
        if (seq == 1 || seq == 2 || seq == 3) {
            if (++seqWait > SEQ_TIMEOUT) {
                log("HATA: kare uretimi yakalamasi {} karede bitmedi (seq {}, gercek/sunulan {}/{}): ek kare ekrana cikmiyor",
                        SEQ_TIMEOUT, seq, FrameGen.realPerSec, FrameGen.shownPerSec);
                seq = 0;
                endFrameGen(mc);
                log("BITTI (kare uretimi testi KALDI)");
                quit();
            }
            return;
        }
        if (wantFinal) return;  // yakalama bekleniyor
        switch (phase) {
            case 0 -> {
                if (++joinedFrames < 600) return;
                mc.options.pauseOnLostFocus = false;
                log("basladi: pencere {}x{}", mc.getWindow().getWidth(), mc.getWindow().getHeight());
                phase = Integer.getInteger("hybridengine.selftest.phase", 1);  // 11: yalnızca kare üretimi
            }
            case 1 -> { look(p, k * 90f, 10f); setHiz(false); wait = 60; capture("hiz_off_a_" + k); phase = 2; }
            case 2 -> { offA = shots.get("hiz_off_a_" + k); wait = 40; capture("hiz_off_b_" + k); phase = 3; }
            case 3 -> { offB = shots.get("hiz_off_b_" + k); setHiz(true); wait = 150; capture("hiz_on_" + k); phase = 4; }
            case 4 -> {
                int[] on = shots.get("hiz_on_" + k);
                log("Hi-Z yon {}: fark kapali/kapali (gurultu) {}% | kapali/acik {}% | test {} gizli {} cizilmeyen {}",
                        k * 90, pct(diff(offA, offB)), pct(diff(offB, on)), HybridFlags.hizTested, HybridFlags.hizHidden,
                        HybridFlags.hizSkipped);
                phase = ++k < 4 ? 1 : 5;
            }
            case 5, 8 -> {  // 180° hızlı dönüş (Hi-Z açık / kapalı), sonra hemen ve 60 kare sonra
                setHiz(phase == 5);
                look(p, 0f, 10f);
                yaw = 0f;
                spin = 18f;
                wait = 10;
                phase++;
            }
            case 6, 9 -> { spin = 0; capture("pop_" + (phase == 6 ? "on" : "off") + "_1"); phase++; }
            case 7, 10 -> {
                String t = phase == 7 ? "on" : "off";
                if (popA == null) { popA = shots.get("pop_" + t + "_1"); wait = 60; capture("pop_" + t + "_60"); return; }
                log("Hi-Z {} hizli donus sonrasi pop farki (1. kare vs 60. kare): {}%", t,
                        pct(diff(popA, shots.get("pop_" + t + "_60"))));
                popA = null;
                phase = phase == 7 ? 8 : 11;
            }
            case 11 -> {
                setHiz(true);
                if (!FrameGen.enabled) FrameGen.toggle();
                // Sınır / VSync açıkken ek kare yalnızca oyun ekran hızının altındaysa çıkar: yakalama için ikisi de kapalı.
                fgCapSaved = PresentCap.limit;
                fgVsyncSaved = mc.options.enableVsync().get();
                mc.options.enableVsync().set(false);
                fgDfpsToggled = dynamicFps(false);  // odak dışında kısma ölçümü bozmasın
                PresentCap.limit = 0;
                PresentCap.reset();
                seqWait = 0;
                look(p, 0f, FG_PITCH);
                yaw = 0f;
                spin = FG_STEP;
                wait = 200;
                phase = 12;
            }
            case 12 -> { seq = 1; phase = 13; }
            case 13 -> {
                log("kare uretimi: gercek/sunulan {}/{} | adim {}°/gercek kare -> ek kare ~{}° beklenir",
                        FrameGen.realPerSec, FrameGen.shownPerSec, FG_STEP, FG_STEP / FrameGen.factor);
                log("kare uretimi farklari: gercek0-ek {}% | ek-gercek1 {}% | gercek0-gercek1 {}%",
                        pct(diff(shots.get("fg_real0"), shots.get("fg_extra"))),
                        pct(diff(shots.get("fg_extra"), shots.get("fg_real1"))),
                        pct(diff(shots.get("fg_real0"), shots.get("fg_real1"))));
                double d0 = diff(shots.get("fg_real0"), shots.get("fg_extra")), d01 = diff(shots.get("fg_real0"), shots.get("fg_real1"));
                fgBad = d01 <= 0 || d0 < d01 * 0.1;
                if (fgBad) log("HATA: ek kare onceki gercek karenin kopyasi (donus uygulanmamis)");
                fpStep = 0;
                phase = 110;
            }
            case 110 -> {
                if (fpStep == 0) {
                    spin = 0;  // sabit görüş: açık/kapalı aynı sahnede karşılaştırılır
                    look(p, 0f, FG_PITCH);
                }
                FrameGen.toggle();  // ölçüm sıfırlanır
                if (FrameGen.enabled != FP_ON[fpStep]) FrameGen.toggle();
                PresentCap.limit = -1;
                PresentCap.reset();
                mc.options.enableVsync().set(FP_VSYNC[fpStep]);
                loadNs = FP_LOAD[fpStep] ? FG_LOAD_NS : 0;
                wait = 240;
                phase = 111;
            }
            case 111 -> {
                int real = FrameGen.realPerSec, shown = FP_VSYNC[fpStep] ? FrameGen.shownPerSec : PresentCap.presentedPerSec;
                int hz = PresentCap.presentHz(mc.getWindow().getWindow());
                log("kare uretimi [{}]: gercek {} | ekrana giden {} | ekran {} Hz | FPS siniri {}{}", FP_NAME[fpStep], real, shown, hz,
                        mc.getFramerateLimitTracker().getFramerateLimit(),  // pil / ısı bekçisi 30'a indirebilir
                        FrameGen.idle() ? " | bekliyor" : "");
                if (!FP_ON[fpStep]) fpBaseReal = real;
                if (!FP_LOAD[fpStep] && FP_ON[fpStep] && real < fpBaseReal * 0.9) {
                    fgBad = true;
                    log("HATA: kare uretimi acikken gercek FPS dustu ({} -> {})", fpBaseReal, real);
                }
                if (FP_LOAD[fpStep] && FP_ON[fpStep]
                        && (real < fpBaseReal * 0.9 || shown < Math.min(hz, real * FrameGen.factor) * 0.85 || shown > hz * 1.05)) {
                    fgBad = true;
                    log("HATA: ek kareler bos ekran yenilemelerini doldurmuyor ya da gercek FPS'i dusuruyor (kapaliyken {})", fpBaseReal);
                }
                if (++fpStep < FP_NAME.length) {
                    phase = 110;
                    return;
                }
                endFrameGen(mc);
                writeAll();
                glErrors("kare uretimi");
                log(fgBad ? "BITTI (kare uretimi testi KALDI)" : "BITTI");
                quit();
            }
            case 40 -> {  // stres: varsayılan ayarlar (sınır auto, kilit açık, kare üretimi açık), sabit kamera
                setHiz(false);
                PresentCap.limit = -1;
                PresentCap.reset();
                GraphLock.enabled = true;
                if (!FrameGen.enabled) FrameGen.toggle();
                look(p, 45f, 10f);
                net.minecraft.world.phys.Vec3 e = p.getEyePosition().add(p.getLookAngle().scale(6));
                stressPos = net.minecraft.core.BlockPos.containing(e);
                glErrors("baslangic");
                wait = 300;
                capture("st_before");
                phase = 41;
            }
            case 41 -> {
                fill(mc, net.minecraft.world.level.block.Blocks.GOLD_BLOCK.defaultBlockState());
                wait = 120;
                capture("st_placed");
                phase = 42;
            }
            case 42 -> {
                log("stres blok koyma: once/sonra fark {}% (kilit atlanan {} / tarama {})",
                        pct(diff(shots.get("st_before"), shots.get("st_placed"))), GraphLock.skipped, GraphLock.done);
                fill(mc, net.minecraft.world.level.block.Blocks.AIR.defaultBlockState());
                wait = 120;
                capture("st_broken");
                phase = 43;
            }
            case 43 -> {
                log("stres blok kirma: koyulu/kirik fark {}% | baslangic/kirik fark {}% (hayalet blok yoksa ~0)",
                        pct(diff(shots.get("st_placed"), shots.get("st_broken"))),
                        pct(diff(shots.get("st_before"), shots.get("st_broken"))));
                glErrors("blok");
                net.minecraft.server.level.ServerLevel sl = server(mc);
                net.minecraft.core.BlockPos w = stressPos.above();
                mc.getSingleplayerServer().execute(() -> sl.setBlockAndUpdate(w,
                        net.minecraft.world.level.block.Blocks.WATER.defaultBlockState()));
                wait = 240;
                capture("st_water");
                phase = 44;
            }
            case 44 -> {
                log("stres su akisi: kirik/su fark {}%", pct(diff(shots.get("st_broken"), shots.get("st_water"))));
                glErrors("su");
                PresentCap.limit = 0;  // kare üretimi gerçekten çalışsın (yeniden boyutlandırmada kopya dokuları)
                PresentCap.reset();
                org.lwjgl.glfw.GLFW.glfwSetWindowSize(mc.getWindow().getWindow(), 1280, 720);
                wait = 150;
                phase = 45;
            }
            case 45 -> {
                log("stres boyut 1280x720: hedef {}x{} | gercek/sunulan {}/{}", mc.getMainRenderTarget().width,
                        mc.getMainRenderTarget().height, FrameGen.realPerSec, FrameGen.shownPerSec);
                glErrors("boyut kucuk");
                org.lwjgl.glfw.GLFW.glfwSetWindowSize(mc.getWindow().getWindow(), 1917, 857);
                wait = 150;
                phase = 46;
            }
            case 46 -> {
                log("stres boyut geri: hedef {}x{} | gercek/sunulan {}/{}", mc.getMainRenderTarget().width,
                        mc.getMainRenderTarget().height, FrameGen.realPerSec, FrameGen.shownPerSec);
                glErrors("boyut geri");
                PresentCap.limit = -1;
                PresentCap.reset();
                org.lwjgl.glfw.GLFW.glfwIconifyWindow(mc.getWindow().getWindow());
                wait = 30;
                phase = 47;
            }
            case 47 -> {
                log("stres simge durumu: geri dondu, hedef {}x{}", mc.getMainRenderTarget().width,
                        mc.getMainRenderTarget().height);
                glErrors("simge");
                long win = mc.getWindow().getWindow();
                org.lwjgl.glfw.GLFW.glfwRestoreWindow(win);
                org.lwjgl.glfw.GLFW.glfwFocusWindow(win);  // Windows odak çalmayı engelleyebilir: 48'de zaman aşımı
                wait = 200;
                focusWaitNs = 0;
                phase = 48;
            }
            case 48 -> {  // simge durumundan sonra: pencere odağa dönünce ölç; 10 s odak gelmezse odaksız ölç
                boolean focused = focused(mc);
                long now = System.nanoTime();
                if (focusWaitNs == 0) focusWaitNs = now;
                if (!focused && now - focusWaitNs < 10_000_000_000L) { benchNs = 0; return; }
                if (benchNs == 0) benchNs = now;
                if (now - benchNs < 2_500_000_000L) return;
                glErrors("son");
                log("stres BITTI | toplam GL hatasi {} | gercek {} FPS | ekrana giden {} /s | odak {}", glErrTotal,
                        FrameGen.realPerSec, PresentCap.presentedPerSec, focused ? "var" : "yok (10 s zaman asimi)");
                writeAll();
                log("BITTI");
                quit();
            }
            case 50 -> {  // matris: kare üretimi gerçekten çalışsın diye sunum sınırı kapalı
                setHiz(false);
                GraphLock.enabled = true;
                PresentCap.limit = 0;
                PresentCap.reset();
                look(p, 45f, 10f);
                int[] ww = new int[1], wh = new int[1];
                org.lwjgl.glfw.GLFW.glfwGetWindowSize(mc.getWindow().getWindow(), ww, wh);
                mxWinW = ww[0];
                mxWinH = wh[0];
                log("matris | {} | VFP hedef {} | pencere {}x{}", GpuProfile.summary, viaTarget(), mxWinW, mxWinH);
                glErrors("matris baslangic");
                System.gc();
                mxHeap0 = heapMb();
                mxVram0 = vramMb();
                finBuf = new long[200_000];
                benchStep = 0;
                phase = 51;
            }
            case 51 -> {
                if (benchStep >= MX_NAME.length) { phase = 55; return; }
                int i = benchStep;
                com.hybridengine.render.RenderScale.percent = MX_SCALE[i];
                com.hybridengine.render.RenderScale.cas = MX_CAS[i];
                com.hybridengine.render.RenderScale.setLodBias(MX_LOD[i]);
                int f = MX_FG[i];
                if (FrameGen.enabled != f > 1) FrameGen.toggle();
                if (f > 1) FrameGen.factor = f;
                wait = 150;
                finN = 0;
                benchNs = 0;
                benchLast = 0;
                phase = 52;
            }
            case 52 -> {  // 2 s ölçüm (odak durumu loglanır; odak dışında Dynamic FPS kısar)
                long now = System.nanoTime();
                if (benchLast != 0 && now - benchLast < 100_000_000L && finN < finBuf.length) {
                    long d = now - benchLast;
                    benchNs += d;
                    finBuf[finN++] = d;
                }
                benchLast = now;
                if (benchNs < 2_000_000_000L) return;
                capture("mx_" + benchStep);
                phase = 53;
            }
            case 53 -> {
                long[] s = java.util.Arrays.copyOf(finBuf, finN);
                java.util.Arrays.sort(s);
                double lum = meanLum(shots.get("mx_" + benchStep));
                if (lum < 6) mxBlack++;
                log("MATRIS {} | gercek {} FPS p99 {} ms | son 1 s gercek/sunulan {}/{} | hedef {}x{} | olcekli {}x{} {}"
                        + " | parlaklik {}{} | yigin {} MB | VRAM bos {} MB | odak {}", MX_NAME[benchStep],
                        Math.round(finN * 1e9 / benchNs), String.format("%.3f", s[(int) (finN * 0.99)] / 1e6),
                        FrameGen.realPerSec, FrameGen.shownPerSec, mc.getMainRenderTarget().width,
                        mc.getMainRenderTarget().height, com.hybridengine.render.WorldTarget.srcW,
                        com.hybridengine.render.WorldTarget.srcH,
                        com.hybridengine.render.WorldTarget.unavailable() ? "(olcek KAPALI)" : "",
                        String.format("%.1f", lum), lum < 6 ? " SIYAH" : "", heapMb(), vramMb(), focused(mc) ? "var" : "yok");
                log("MATRIS HUD {}", HybridEngineClient.hudSnapshot());
                log("MATRIS LOD {}", com.hybridengine.render.RenderScale.lodState(mc));
                glErrors(MX_NAME[benchStep]);
                benchStep++;
                phase = 51;
            }
            case 55 -> {  // LOD 4 + ölçek %50 iken kaynak yenileme: atlas yeniden oluşur, bias yeni dokuya taşınmalı
                if (FrameGen.enabled) FrameGen.toggle();
                com.hybridengine.render.RenderScale.percent = 50;
                com.hybridengine.render.RenderScale.setLodBias("4");
                wait = 30;
                phase = 56;
            }
            case 56 -> {
                log("MATRIS yenileme oncesi LOD {}", com.hybridengine.render.RenderScale.lodState(mc));
                mc.reloadResourcePacks();
                benchNs = System.nanoTime();
                phase = 57;
            }
            case 57 -> {
                if (mc.getOverlay() != null && System.nanoTime() - benchNs < 120_000_000_000L) return;
                log("MATRIS kaynak yenileme {} ms | LOD {}", (System.nanoTime() - benchNs) / 1_000_000,
                        com.hybridengine.render.RenderScale.lodState(mc));
                glErrors("kaynak yenileme");
                mxCycle = 0;
                phase = 58;
            }
            case 58 -> {  // sızıntı turu: ölçek 10/75, kare üretimi aç/kapa, her 10 turda pencere boyutu
                if (mxCycle >= 60) {
                    org.lwjgl.glfw.GLFW.glfwSetWindowSize(mc.getWindow().getWindow(), mxWinW, mxWinH);
                    wait = 120;
                    phase = 59;
                    return;
                }
                com.hybridengine.render.RenderScale.percent = (mxCycle & 1) == 0 ? 10 : 75;
                if (mxCycle % 4 == 0) {
                    FrameGen.factor = 8;
                    FrameGen.toggle();
                }
                if (mxCycle % 10 == 0) org.lwjgl.glfw.GLFW.glfwSetWindowSize(mc.getWindow().getWindow(),
                        (mxCycle / 10 & 1) == 0 ? 1280 : mxWinW, (mxCycle / 10 & 1) == 0 ? 720 : mxWinH);
                mxCycle++;
                wait = 3;
            }
            case 59 -> {
                if (FrameGen.enabled) FrameGen.toggle();
                System.gc();
                glErrors("son");
                log("matris BITTI | toplam GL hatasi {} | siyah kare {} | yigin {} -> {} MB | VRAM bos {} -> {} MB"
                        + " | olcek {} | GPU {}", glErrTotal, mxBlack, mxHeap0, heapMb(), mxVram0, vramMb(),
                        com.hybridengine.render.WorldTarget.unavailable() ? "KAPALI" : "hazir", GpuProfile.summary);
                writeAll();
                log("BITTI");
                quit();
            }
            case 60 -> {  // ViaFabricPlus: settings.json'daki hedef açılışta uygulandı mı
                log("VFP | hedef {} | {}", viaTarget(), GpuProfile.summary);
                glErrors("vfp");
                wait = 240;
                phase = 61;
            }
            case 61 -> {
                glErrors("vfp son");
                log("VFP BITTI | hedef {} | toplam GL hatasi {}", viaTarget(), glErrTotal);
                log("BITTI");
                quit();
            }
            case 80 -> { ultra = true; phase = 70; }  // benchmark.skyOnly: gökyüzü kıyasının akışı, öğle + ufuk
            case 70 -> {  // gökyüzü: gece yarısı, açık hava, yukarı bakış; sunum sınırı ve kare üretimi kapalı
                net.minecraft.server.level.ServerLevel sl = server(mc);
                skyPrevTime = sl.getDayTime();
                skyPrevDaylight = sl.getGameRules().getBoolean(net.minecraft.world.level.GameRules.RULE_DAYLIGHT);
                long tod = ultra ? 6000L : 18000L;  // ultra: öğle (teren aydınlık, kıyas dünyayla)
                mc.getSingleplayerServer().execute(() -> {  // hava durumuna dokunulmaz (yağmur varsa logda görünür)
                    sl.getGameRules().getRule(net.minecraft.world.level.GameRules.RULE_DAYLIGHT).set(false, sl.getServer());
                    sl.setDayTime(tod);
                });
                // Odak dışında Dynamic FPS 1 FPS'e kısar: ölçüm süresince çalışma anı anahtarıyla kapatılır (dosyaya yazmaz).
                skyDfpsToggled = dynamicFps(false);
                org.lwjgl.glfw.GLFW.glfwFocusWindow(mc.getWindow().getWindow());
                skyPrevScale = RenderScale.percent;
                skyPrevStars = RenderScale.disableStars;
                skyPrevUltra = RenderScale.skyOnly;
                RenderScale.percent = 100;  // yıldızlar 1-2 px: düşük ölçekte görüntü kıyası anlamsız olur
                PresentCap.limit = 0;
                if (FrameGen.enabled) FrameGen.toggle();
                setHiz(false);
                spin = 0;
                look(p, 45f, ultra ? 10f : -60f);  // ultra: ufka bakış (teren + gökyüzü)
                finBuf = new long[200_000];
                wait = 240;  // zaman paketi istemciye ulaşsın
                phase = 71;
            }
            case 71 -> {
                log(skyTag() + " kurulum | saat {} (onceki {}, gun dongusu {}) | yagmur {} | yildiz parlakligi {} | ayar sky.disableStars={}"
                        + " | Dynamic FPS kisma {}", mc.level.getDayTime(), skyPrevTime, skyPrevDaylight, mc.level.isRaining(),
                        String.format("%.2f", mc.level.getStarBrightness(1f)), skyPrevStars,
                        skyDfpsToggled ? "test boyunca kapali" : "degismedi");
                if (ultra) log("ULTRA kurulum | ayar benchmark.skyOnly={} | olcek %{} (onceki %{})", skyPrevUltra,
                        RenderScale.percent, skyPrevScale);
                setBenchFlag(true);
                wait = 30;
                capture("sky_off_a");
                phase = 72;
            }
            case 72 -> {
                if (ultra) {
                    log("ULTRA F3 (aktif) {}", HybridEngineClient.hudSnapshot());
                    mc.options.hideGui = true;  // F1: sade "FPS: N" satırı yine çizilmeli (sky_off_b sol üst köşe)
                }
                wait = 30;
                capture("sky_off_b");
                phase = 73;
            }
            case 73 -> {
                mc.options.hideGui = false;
                setBenchFlag(false);
                wait = 30;
                capture("sky_on");
                phase = 74;
            }
            case 74 -> {
                int[] a = shots.get("sky_off_a"), b = shots.get("sky_off_b"), on = shots.get("sky_on");
                log(skyTag() + " goruntu | kapali-kapali fark %{} | kapali-acik fark %{} ({} px / {}) | parlaklik kapali {} acik {}",
                        pct(diff(a, b)), pct(diff(b, on)), on == null ? 0 : Math.round(diff(b, on) * on.length),
                        on == null ? 0 : on.length, String.format("%.2f", meanLum(b)), String.format("%.2f", meanLum(on)));
                if (ultra) log("ULTRA F1 | sol ust HUD yesil piksel: F1+ultra {} | normal {}", hudGreen(b), hudGreen(on));
                glErrors("gokyuzu goruntu");
                writeAll();
                benchStep = 0;
                skyWarmEnd = System.nanoTime() + 8_000_000_000L;  // ilk koşularda kare süresi ısınmayla düşüyor
                phase = 75;
            }
            case 75 -> {  // ABBA blokları (kapalı, açık, açık, kapalı): doğrusal kayma blok içinde sıfırlanır
                if (System.nanoTime() < skyWarmEnd) return;
                if (benchStep >= SKY_RUNS) { phase = 77; return; }
                setBenchFlag(skyOff(benchStep));
                skySkip0 = ultra ? RenderScale.worldSkipped : RenderScale.starsSkipped;
                skyDrawn0 = RenderScale.starsDrawn;
                wait = 120;
                finN = 0;
                benchNs = 0;
                benchLast = 0;
                skyRunStart = 0;
                phase = 76;
            }
            case 76 -> {  // odak koşulu yok (Dynamic FPS kısması kapalı); iki durum aynı koşulda ölçülür
                long now = System.nanoTime();
                if (skyRunStart == 0) skyRunStart = now;
                if (benchLast != 0 && now - benchLast < 100_000_000L && finN < finBuf.length) {
                    long d = now - benchLast;
                    benchNs += d;
                    finBuf[finN++] = d;
                }
                benchLast = now;
                if (benchNs < 2_000_000_000L) {
                    if (now - skyRunStart < 30_000_000_000L) return;
                    log(skyTag() + " kiyas {} zaman asimi: 30 s'de 2 s olculemedi ({} kare, odak {}) | olcum iptal",
                            benchStep + 1, finN, focused(mc));
                    skyAborted = true;
                    phase = 77;
                    return;
                }
                long[] s = java.util.Arrays.copyOf(finBuf, finN);
                java.util.Arrays.sort(s);
                double ms = benchNs / 1e6 / finN;
                skyMs[benchStep] = ms;
                String state = ultra ? (RenderScale.skyOnly ? "ultra AKTIF" : "ultra KAPALI")
                        : RenderScale.disableStars ? "yildizlar KAPALI" : "yildizlar ACIK";
                String count = ultra ? "atlanan ana gecis " + (RenderScale.worldSkipped - skySkip0)
                        : "yildiz cizimi " + (RenderScale.starsDrawn - skyDrawn0) + " atlanan "
                        + (RenderScale.starsSkipped - skySkip0);
                log(skyTag() + " kiyas {} {} | kare ort {} ms p50 {} ms p99 {} ms | {} kare | {} | odak {}", benchStep + 1,
                        state, String.format("%.4f", ms), String.format("%.4f", s[finN / 2] / 1e6),
                        String.format("%.4f", s[(int) (finN * 0.99)] / 1e6), finN, count, focused(mc));
                benchStep++;
                phase = 75;
            }
            case 77 -> {
                if (!skyAborted) {
                    double off = 0, on = 0, dMin = 1e9, dMax = -1e9;
                    StringBuilder blocks = new StringBuilder();
                    for (int i = 0; i < SKY_RUNS; i++) {
                        if (skyOff(i)) off += skyMs[i];
                        else on += skyMs[i];
                    }
                    for (int b = 0; b < SKY_RUNS; b += 4) {  // blok farkı: (açık1 + açık2 - kapalı1 - kapalı2) / 2
                        double d = (skyMs[b + 1] + skyMs[b + 2] - skyMs[b] - skyMs[b + 3]) / 2;
                        dMin = Math.min(dMin, d);
                        dMax = Math.max(dMax, d);
                        blocks.append(blocks.length() == 0 ? "" : " ").append(String.format("%+.4f", d));
                    }
                    off /= SKY_RUNS / 2;
                    on /= SKY_RUNS / 2;
                    log(skyTag() + (ultra ? " ozet | normal {} ms | ultra aktif {} ms" : " ozet | yildizlar acik {} ms | kapali {} ms")
                            + " | fark (normal-atlanan) {} ms (%{}) | blok farklari [{}] ms | aralik {}..{}", String.format("%.4f", on), String.format("%.4f", off),
                            String.format("%.4f", on - off), String.format("%.2f", 100 * (on - off) / on), blocks,
                            String.format("%+.4f", dMin), String.format("%+.4f", dMax));
                }
                if (skyDfpsToggled) dynamicFps(true);
                glErrors("gokyuzu son");
                RenderScale.disableStars = skyPrevStars;
                RenderScale.skyOnly = skyPrevUltra;
                RenderScale.percent = skyPrevScale;
                log(skyTag() + " F3 {}", HybridEngineClient.hudSnapshot());
                net.minecraft.server.level.ServerLevel sl = server(mc);
                long t = skyPrevTime;
                boolean dl = skyPrevDaylight;
                mc.getSingleplayerServer().execute(() -> {  // test dünyası eski haline: saat ve gün döngüsü
                    sl.setDayTime(t);
                    sl.getGameRules().getRule(net.minecraft.world.level.GameRules.RULE_DAYLIGHT).set(dl, sl.getServer());
                });
                log(skyTag() + " BITTI | toplam GL hatasi {}", glErrTotal);
                log("BITTI");
                quit();
            }
            case 100 -> {  // v6.3.1 pencere boyutu: büyüt / geri al / tam ekran / simge durumu sonrası dünya siyah kalmamalı (ölçek < %100)
                if (k == 0) { com.hybridengine.render.RenderScale.percent = 80; look(p, 0f, 10f); resizeBad = 0; }
                long win = mc.getWindow().getWindow();
                switch (RESIZE_STEPS[k]) {
                    case "max" -> org.lwjgl.glfw.GLFW.glfwMaximizeWindow(win);
                    case "geri" -> org.lwjgl.glfw.GLFW.glfwRestoreWindow(win);
                    case "simge" -> org.lwjgl.glfw.GLFW.glfwIconifyWindow(win);
                    case "f11" -> mc.getWindow().toggleFullScreen();
                    case "1280" -> org.lwjgl.glfw.GLFW.glfwSetWindowSize(win, 1280, 720);
                    default -> { }
                }
                wait = 90;
                if (!RESIZE_STEPS[k].equals("simge")) capture("rs_" + k);
                phase = 101;
            }
            case 101 -> {
                int[] px = shots.get("rs_" + k);
                if (px != null) {
                    double lum = meanLum(px);
                    if (k == 0) resizeRef = lum;
                    boolean bad = lum < resizeRef * 0.5;
                    if (bad) resizeBad++;
                    log("boyut {} {}: hedef {}x{} | parlaklik {} {} | {}", k, RESIZE_STEPS[k], mc.getMainRenderTarget().width,
                            mc.getMainRenderTarget().height, String.format("%.1f", lum), bad ? "SIYAH" : "tamam",
                            com.hybridengine.render.WorldTarget.fboState(mc.getMainRenderTarget()));
                }
                if (++k < RESIZE_STEPS.length) { phase = 100; return; }
                glErrors("boyut");
                log("boyut BITTI | siyah kare {}", resizeBad);
                writeAll();
                log("BITTI");
                quit();
            }
            case 90 -> {  // Ultra tavan: benchmark.skyOnly açık, sunum sınırı ekran Hz, kare üretimi kapalı, öğle + ufuk
                net.minecraft.server.level.ServerLevel sl = server(mc);
                skyPrevTime = sl.getDayTime();
                skyPrevDaylight = sl.getGameRules().getBoolean(net.minecraft.world.level.GameRules.RULE_DAYLIGHT);
                mc.getSingleplayerServer().execute(() -> {
                    sl.getGameRules().getRule(net.minecraft.world.level.GameRules.RULE_DAYLIGHT).set(false, sl.getServer());
                    sl.setDayTime(6000L);
                });
                skyDfpsToggled = dynamicFps(false);
                org.lwjgl.glfw.GLFW.glfwFocusWindow(mc.getWindow().getWindow());
                skyPrevScale = RenderScale.percent;
                skyPrevUltra = RenderScale.skyOnly;
                ucPrevLimit = PresentCap.limit;
                PresentCap.limit = -1;
                PresentCap.reset();
                if (FrameGen.enabled) FrameGen.toggle();
                setHiz(false);
                spin = 0;
                look(p, 45f, 10f);
                RenderScale.skyOnly = true;
                finBuf = new long[200_000];
                benchStep = 0;
                skyWarmEnd = System.nanoTime() + 8_000_000_000L;
                log("ULTRA TAVAN kurulum | pencere {}x{} | ayar benchmark.skyOnly={} olcek %{} sinir {} | LWJGL NoChecks {}",
                        mc.getWindow().getWidth(), mc.getWindow().getHeight(), skyPrevUltra, skyPrevScale, ucPrevLimit,
                        System.getProperty("org.lwjgl.util.NoChecks", "false"));
                phase = 91;
            }
            case 91 -> {  // koşu kurulumu: ayna sıralı bloklar (0123 3210) doğrusal kaymayı sıfırlar
                if (System.nanoTime() < skyWarmEnd) return;
                if (benchStep >= UC_ORDER.length) { phase = 94; return; }
                int c = UC_ONLY >= 0 ? UC_ONLY : UC_ORDER[benchStep];
                RenderScale.percent = 10;
                PresentCap.skipBlit = PresentCap.pollDecimate = PresentCap.skipGui = PresentCap.skipClear
                        = PresentCap.dedupeFence = true;
                SharedFence.enabled = PresentCap.skipWorldClear = UltraOverhead.skipOutline = UltraOverhead.skipCounter = true;
                PresentCap.skipUpscale = PresentCap.skipSkyFog = true;
                SharedFence.period = 2;
                PresentCap.skipSaveIndicator = PresentCap.skipLevel = true;
                SodiumFence.enabled = c == 1;
                ucSod0 = SodiumFence.shared;
                ucSky0 = PresentCap.skyFogSkipped;
                ucLevel0 = PresentCap.levelsSkipped;
                ucWorld0 = PresentCap.worldClearsSkipped;
                ucUp0 = PresentCap.upscalesSkipped;
                ucFenceH0 = SharedFence.handles;
                ucFenceS0 = SharedFence.syncs;
                ucSkip0 = PresentCap.blitsSkipped;
                ucGui0 = PresentCap.guisSkipped;
                ucPoll0 = PresentCap.pollsSkipped;
                ucClear0 = PresentCap.clearsSkipped;
                wait = 120;
                finN = 0;
                benchNs = 0;
                benchLast = 0;
                skyRunStart = 0;
                phase = 92;
            }
            case 92 -> {
                long now = System.nanoTime();
                if (skyRunStart == 0) {
                    skyRunStart = now;
                    FrameProfile.reset();
                }
                if (benchLast != 0 && now - benchLast < 100_000_000L && finN < finBuf.length) {
                    long d = now - benchLast;
                    benchNs += d;
                    finBuf[finN++] = d;
                }
                benchLast = now;
                if (benchNs < 2_000_000_000L) {
                    if (now - skyRunStart < 30_000_000_000L) return;
                    log("ULTRA TAVAN kosu {} zaman asimi ({} kare, odak {}) | olcum iptal", benchStep + 1, finN, focused(mc));
                    skyAborted = true;
                    phase = 93;
                    return;
                }
                long[] s = java.util.Arrays.copyOf(finBuf, finN);
                java.util.Arrays.sort(s);
                double ms = benchNs / 1e6 / finN;
                int c = UC_ONLY >= 0 ? UC_ONLY : UC_ORDER[benchStep];
                ucMs[c] += ms;
                ucN[c]++;
                log("ULTRA TAVAN kosu {} | durum {} | kare ort {} ms ({} FPS) p50 {} ms p99 {} ms | {} kare"
                        + " | atlanan blit {} GUI {} yoklama {} temizlik {} dunya temizlik {} buyutme {} gokyuzu/sis {} dunya {} | sodium cit {} | halka cit {} -> GL cit {}"
                        + " | ekrana giden/s {} | odak {}", benchStep + 1, UC_NAME[c],
                        String.format("%.4f", ms), Math.round(1000 / ms),
                        String.format("%.4f", s[finN / 2] / 1e6), String.format("%.4f", s[(int) (finN * 0.99)] / 1e6), finN,
                        PresentCap.blitsSkipped - ucSkip0, PresentCap.guisSkipped - ucGui0,
                        PresentCap.pollsSkipped - ucPoll0, PresentCap.clearsSkipped - ucClear0,
                        PresentCap.worldClearsSkipped - ucWorld0, PresentCap.upscalesSkipped - ucUp0, PresentCap.skyFogSkipped - ucSky0,
                        PresentCap.levelsSkipped - ucLevel0, SodiumFence.shared - ucSod0, SharedFence.handles - ucFenceH0, SharedFence.syncs - ucFenceS0,
                        PresentCap.presentedPerSec, focused(mc));
                log("ULTRA TAVAN profil {} | {}", benchStep + 1, FrameProfile.summary());
                benchStep++;
                phase = 91;
            }
            case 94 -> {  // ekrana giden kare: büyütme, gökyüzü/sis, kayıt göstergesi ve dünya atlaması açıkken (ölçek %10) görüntü ve HUD doğru mu?
                PresentCap.skipUpscale = PresentCap.skipSkyFog = PresentCap.skipSaveIndicator = PresentCap.skipLevel = true;
                SodiumFence.enabled = true;
                wait = 30;
                capture("uc_up_on");
                phase = 95;
            }
            case 95 -> {
                PresentCap.skipUpscale = PresentCap.skipSkyFog = PresentCap.skipSaveIndicator = PresentCap.skipLevel = false;
                SodiumFence.enabled = false;
                wait = 30;
                capture("uc_up_off");
                phase = 96;
            }
            case 96 -> {
                int[] a = shots.get("uc_up_on"), b = shots.get("uc_up_off");
                log("ULTRA TAVAN goruntu | olcek %{} | dunya atlama+sodium cit acik-kapali-atlamasiz fark %{} | parlaklik {} / {} | HUD yesil piksel {} / {}",
                        RenderScale.percent, pct(diff(a, b)), String.format("%.2f", meanLum(a)), String.format("%.2f", meanLum(b)),
                        hudGreen(a), hudGreen(b));
                glErrors("ultra tavan goruntu");
                phase = 93;
            }
            case 93 -> {
                if (!skyAborted) {
                    int nc = UC_NAME.length;
                    double[] m = new double[nc];
                    for (int c = 0; c < nc; c++) m[c] = ucMs[c] / Math.max(1, ucN[c]);
                    StringBuilder o = new StringBuilder(), e = new StringBuilder();
                    for (int c = 0; c < nc; c++) {
                        o.append(" | ").append(UC_NAME[c]).append(' ').append(String.format("%.4f", m[c])).append(" ms (")
                                .append(Math.round(1000 / m[c])).append(" FPS)");
                        if (c > 0) e.append(" | ").append(UC_NAME[c]).append(' ')
                                .append(Math.round((m[c] - m[0]) * 1e6)).append(" ns");
                    }
                    log("ULTRA TAVAN ozet{} | NoChecks {}", o, System.getProperty("org.lwjgl.util.NoChecks", "false"));
                    log("ULTRA TAVAN etki (onceye gore){} | negatif = hizlandi", e);
                }
                if (skyDfpsToggled) dynamicFps(true);
                glErrors("ultra tavan son");
                RenderScale.skyOnly = skyPrevUltra;
                RenderScale.percent = skyPrevScale;
                PresentCap.skipBlit = PresentCap.skipGui = PresentCap.pollDecimate = PresentCap.skipClear = PresentCap.dedupeFence
                        = PresentCap.skipWorldClear = SharedFence.enabled = UltraOverhead.skipOutline = UltraOverhead.skipCounter
                        = PresentCap.skipUpscale = true;
                PresentCap.skipSkyFog = PresentCap.skipSaveIndicator = PresentCap.skipLevel = SodiumFence.enabled = true;
                SharedFence.period = 2;
                PresentCap.limit = ucPrevLimit;
                PresentCap.reset();
                net.minecraft.server.level.ServerLevel sl = server(mc);
                long t = skyPrevTime;
                boolean dl = skyPrevDaylight;
                mc.getSingleplayerServer().execute(() -> {
                    sl.setDayTime(t);
                    sl.getGameRules().getRule(net.minecraft.world.level.GameRules.RULE_DAYLIGHT).set(dl, sl.getServer());
                });
                log("ULTRA TAVAN BITTI | toplam GL hatasi {}", glErrTotal);
                log("BITTI");
                quit();
            }
            case 30 -> { benchStep = 0; finBuf = new long[200_000]; phase = 31; }
            case 31 -> {
                if (benchStep >= FIN_NAME.length) { log("BITTI"); quit(); return; }
                setHiz(false);
                PresentCap.limit = FIN_CAP[benchStep] ? -1 : 0;
                PresentCap.reset();
                int f = FIN_FG[benchStep];
                if (FrameGen.enabled != f > 1) FrameGen.toggle();
                if (f > 1) FrameGen.factor = f;
                GraphLock.enabled = FIN_LOCK[benchStep];
                look(p, 45f, 10f);
                spin = 0;
                spinRate = FIN_SPIN[benchStep];
                spinNs = 0;
                wait = 300;
                finN = 0;
                benchNs = 0;
                benchLast = 0;
                phase = 32;
            }
            case 32 -> {
                long now = System.nanoTime();
                boolean focused = org.lwjgl.glfw.GLFW.glfwGetWindowAttrib(mc.getWindow().getWindow(),
                        org.lwjgl.glfw.GLFW.GLFW_FOCUSED) != 0;
                if (focused && benchLast != 0 && now - benchLast < 100_000_000L && finN < finBuf.length) {
                    long d = now - benchLast;
                    if (finN == 0) GraphLock.skipped = GraphLock.done = 0;
                    benchNs += d;
                    finBuf[finN++] = d;
                }
                benchLast = focused ? now : 0;
                if (benchNs < 5_000_000_000L) return;
                long[] s = java.util.Arrays.copyOf(finBuf, finN);
                java.util.Arrays.sort(s);
                double real = finN * 1e9 / benchNs;
                int f = FIN_FG[benchStep];
                int shown = f > 1 ? FrameGen.shownPerSec : PresentCap.presentedPerSec;
                int lockPct = GraphLock.skipped + GraphLock.done == 0 ? 0
                        : 100 * GraphLock.skipped / (GraphLock.skipped + GraphLock.done);
                log("FINAL {} | gercek {} FPS | kare ort {} ms p50 {} ms p99 {} ms | swap (sunulan) {} /s | tarama atlanan %{}",
                        FIN_NAME[benchStep], Math.round(real), String.format("%.3f", 1000 / real),
                        String.format("%.3f", s[finN / 2] / 1e6), String.format("%.3f", s[(int) (finN * 0.99)] / 1e6),
                        shown, lockPct);
                benchStep++;
                phase = 31;
            }
            case 20 -> { benchStep = 0; phase = 21; }
            case 21 -> {  // kıyas: sabit görüş, Hi-Z açık/kapalı dönüşümlü, her biri 5 s
                int runs = CAP_BENCH ? CAP_MODES.length : FG_BENCH ? FG_MODES.length : BENCH.length;
                if (benchStep >= runs) { log("BITTI"); quit(); return; }
                if (CAP_BENCH) {
                    setHiz(false);
                    if (FrameGen.enabled) FrameGen.toggle();
                    PresentCap.limit = CAP_MODES[benchStep] ? -1 : 0;
                    PresentCap.reset();
                    spin = 0.25f;
                } else if (FG_BENCH) {
                    setHiz(false);
                    int f = FG_MODES[benchStep];
                    if (FrameGen.enabled != f > 1) FrameGen.toggle();
                    if (f > 1) FrameGen.factor = f;
                    spin = 0.25f;
                } else {
                    look(p, 45f, 5f);
                    setHiz(BENCH[benchStep]);
                }
                wait = 200;
                benchFrames = 0;
                benchNs = 0;
                benchLast = 0;
                FrameGen.realSwapNs = FrameGen.realSwapN = FrameGen.extraNs = FrameGen.extraSwapNs = FrameGen.extraN = 0;
                phase = 22;
            }
            case 22 -> {
                // Yalnızca pencere odaktayken sayılır (Dynamic FPS odak dışında 15-30 FPS'e kısar).
                long now = System.nanoTime();
                boolean focused = org.lwjgl.glfw.GLFW.glfwGetWindowAttrib(mc.getWindow().getWindow(),
                        org.lwjgl.glfw.GLFW.GLFW_FOCUSED) != 0;
                if (focused && benchLast != 0 && now - benchLast < 100_000_000L) {
                    benchNs += now - benchLast;
                    benchFrames++;
                }
                benchLast = focused ? now : 0;
                if (benchNs < 5_000_000_000L) return;
                long real = Math.round(benchFrames * 1e9 / benchNs);
                if (CAP_BENCH) {
                    log("kiyas sunum siniri {}: gercek {} FPS | ekrana giden {} /s (5 s odakta)",
                            CAP_MODES[benchStep] ? "ACIK" : "KAPALI", real, PresentCap.presentedPerSec);
                } else if (FG_BENCH) {
                    int f = FG_MODES[benchStep];
                    double ratio = f > 1 && FrameGen.realPerSec > 0 ? (double) FrameGen.shownPerSec / FrameGen.realPerSec : 1;
                    log("kiyas kare uretimi {}: gercek {} FPS | sunulan ~{} FPS (5 s odakta) | gercek swap {} us | ek kare {} us (swap {} us)",
                            f > 1 ? "x" + f : "KAPALI", real, Math.round(real * ratio),
                            FrameGen.realSwapN == 0 ? 0 : FrameGen.realSwapNs / FrameGen.realSwapN / 1000,
                            FrameGen.extraN == 0 ? 0 : FrameGen.extraNs / FrameGen.extraN / 1000,
                            FrameGen.extraN == 0 ? 0 : FrameGen.extraSwapNs / FrameGen.extraN / 1000);
                } else {
                    log("kiyas Hi-Z {}: {} FPS (5 s odakta) | cizilmeyen {}", BENCH[benchStep] ? "ACIK" : "KAPALI",
                            real, HybridFlags.hizSkipped);
                }
                benchStep++;
                phase = 21;
            }
            default -> { }
        }
    }

    private static net.minecraft.core.BlockPos stressPos;
    private static int glErrTotal;

    // Matris (phase 50): ölçek / CAS / kare üretimi / LOD bias sınır değerleri. Her adım: 150 kare oturma, 2 s ölçüm,
    // yakalama; GL hatası, hedef boyutu, siyah kare, yığın, VRAM (NVX varsa) ve HUD/F3 satırları loglanır.
    private static final String[] MX_NAME = {"olcek %100", "olcek %50", "olcek %10", "olcek %10 CAS kapali",
            "olcek %100 geri", "kare uretimi x2", "kare uretimi x4", "kare uretimi x8", "x8 + olcek %50",
            "LOD 0", "LOD 2", "LOD 4", "LOD oto"};
    private static final int[] MX_SCALE = {100, 50, 10, 10, 100, 100, 100, 100, 50, 100, 100, 100, 100};
    private static final boolean[] MX_CAS = {true, true, true, false, true, true, true, true, true, true, true, true, true};
    private static final int[] MX_FG = {1, 1, 1, 1, 1, 2, 4, 8, 8, 1, 1, 1, 1};
    private static final String[] MX_LOD = {"0", "0", "0", "0", "0", "0", "0", "0", "0", "0", "2", "4", "auto"};
    private static int mxBlack, mxHeap0, mxVram0, mxCycle, mxWinW, mxWinH;
    private static final int SKY_RUNS = 16;  // 4 ABBA bloğu
    private static final double[] skyMs = new double[SKY_RUNS];
    private static long skyPrevTime, skySkip0, skyDrawn0, skyWarmEnd;

    /** ABBA: bloktaki 1. ve 4. koşu yıldızlar kapalı. */
    private static boolean skyOff(int run) {
        int r = run & 3;
        return r == 0 || r == 3;
    }
    private static boolean skyPrevDaylight, skyPrevStars, skyDfpsToggled, skyAborted;
    // phase 80: aynı ABBA akışı benchmark.skyOnly için (true koşular = dünya atlanır)
    private static boolean ultra, skyPrevUltra;

    private static void setBenchFlag(boolean skip) {
        if (ultra) RenderScale.skyOnly = skip;
        else RenderScale.disableStars = skip;
    }

    private static String skyTag() {
        return ultra ? "ULTRA" : "GOKYUZU";
    }

    /** Sol üst köşede (HUD satırı bölgesi) HUD yeşiline (0x55FF55) yakın piksel sayısı. */
    private static int hudGreen(int[] px) {
        if (px == null) return -1;
        int n = 0;
        for (int y = 0; y < Math.min(60, shotH); y++)
            for (int x = 0; x < Math.min(320, shotW); x++) {
                int c = px[y * shotW + x], r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
                if (g > 220 && r > 60 && r < 120 && b > 60 && b < 120) n++;
            }
        return n;
    }
    private static int skyPrevScale;
    private static long skyRunStart;
    // phase 90: Ultra tavan kıyası, ölçek %10. Önceki adımların hepsi (blit/GUI/yoklama/ana hedef temizliği/çift çit,
    // paylaşılan halka çiti 2 karede bir, dünya hedefi temizlikleri, outline, Sodium Extra sayacı, büyütme) açık;
    // durumlar öncesine göre tek tek: 0 önce, 1 halka çiti 3 karede bir, 2 ekrana gitmeyen karede gökyüzü/sis atlama
    // (deneysel); sıra 012 210 (ayna bloklar, doğrusal kaymayı sıfırlar), iki kez.
    private static final String[] UC_NAME = {"dunya atla", "+sodium cit"};
    private static final int[] UC_ORDER = {0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0};
    /** Profil (JFR) için tek durum: -Dhybridengine.selftest.ucOnly=N; -1 = ABBA kıyası. */
    private static final int UC_ONLY = Integer.getInteger("hybridengine.selftest.ucOnly", -1);
    private static final double[] ucMs = new double[UC_NAME.length];
    private static final int[] ucN = new int[UC_NAME.length];
    private static int ucPrevLimit;
    private static long ucSkip0, ucGui0, ucPoll0, ucClear0, ucWorld0, ucUp0, ucSky0, ucLevel0, ucSod0, ucFenceH0, ucFenceS0;

    /**
     * Dynamic FPS'in çalışma anı anahtarı (kısayol tuşunun yaptığı; ayar dosyasına yazılmaz). want=false: kısmayı kapat.
     * Durum değiştiyse true döner. Mod yoksa ya da API değiştiyse hiçbir şey yapmaz.
     */
    private static boolean dynamicFps(boolean want) {
        try {
            Class<?> c = Class.forName("dynamic_fps.impl.DynamicFPSMod");
            boolean active = !(boolean) c.getMethod("disabledByUser").invoke(null);
            if (active == want) return false;
            c.getMethod("toggleDisabled").invoke(null);
            return true;
        } catch (Throwable t) {
            log("Dynamic FPS anahtari yok: {}", t.toString());
            return false;
        }
    }
    private static long focusWaitNs;

    private static boolean focused(Minecraft mc) {
        return org.lwjgl.glfw.GLFW.glfwGetWindowAttrib(mc.getWindow().getWindow(), org.lwjgl.glfw.GLFW.GLFW_FOCUSED) != 0;
    }

    private static int heapMb() {
        Runtime r = Runtime.getRuntime();
        return (int) ((r.totalMemory() - r.freeMemory()) >> 20);
    }

    // GL_GPU_MEMORY_INFO_CURRENT_AVAILABLE_VIDMEM_NVX (KB); NVIDIA dışında -1
    private static int vramMb() {
        if (!org.lwjgl.opengl.GL.getCapabilities().GL_NVX_gpu_memory_info) return -1;
        return GL11.glGetInteger(0x9049) >> 10;
    }

    private static double meanLum(int[] px) {
        if (px == null || px.length == 0) return -1;
        long sum = 0;
        for (int c : px) sum += ((c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255)) / 10;
        return (double) sum / px.length;
    }

    // ViaFabricPlus API (yansıma: derleme bağımlılığı yok). Yüklü değilse "yok".
    private static String viaTarget() {
        try {
            Object impl = Class.forName("com.viaversion.viafabricplus.ViaFabricPlus").getMethod("getImpl").invoke(null);
            Object v = impl.getClass().getMethod("getTargetVersion").invoke(impl);
            String active = String.valueOf(v.getClass().getMethod("getName").invoke(v));
            // Tek oyunculuda VFP hedefi bilerek NATIVE'e çeker; seçili sürüm previousVersion'da saklanır.
            java.lang.reflect.Field pf = Class.forName("com.viaversion.viafabricplus.protocoltranslator.ProtocolTranslator")
                    .getDeclaredField("previousVersion");
            pf.setAccessible(true);
            Object prev = pf.get(null);
            String selected = prev == null ? active : String.valueOf(prev.getClass().getMethod("getName").invoke(prev));
            return "secili " + selected + " / aktif " + active;
        } catch (Throwable t) {
            return "yok (" + t.getClass().getSimpleName() + ")";
        }
    }

    private static net.minecraft.server.level.ServerLevel server(Minecraft mc) {
        return mc.getSingleplayerServer().getLevel(mc.level.dimension());
    }

    // 3x3x3 küp (sunucu tarafı, gerçek blok güncellemesi + ışık + Sodium rebuild yolu)
    private static void fill(Minecraft mc, net.minecraft.world.level.block.state.BlockState st) {
        net.minecraft.server.level.ServerLevel sl = server(mc);
        net.minecraft.core.BlockPos c = stressPos;
        mc.getSingleplayerServer().execute(() -> {
            for (int dx = -1; dx <= 1; dx++)
                for (int dy = -1; dy <= 1; dy++)
                    for (int dz = -1; dz <= 1; dz++) sl.setBlockAndUpdate(c.offset(dx, dy, dz), st);
        });
    }

    private static void glErrors(String where) {
        int n = 0, first = 0;
        for (int e; (e = GL11.glGetError()) != GL11.GL_NO_ERROR && n < 100; n++) if (first == 0) first = e;
        glErrTotal += n;
        log("GL hata kontrolu [{}]: {} hata{}", where, n, n > 0 ? " (ilk 0x" + Integer.toHexString(first) + ")" : "");
    }

    private static void look(LocalPlayer p, float y, float pitch) {
        yaw = y;
        p.setYRot(y);
        p.yRotO = y;
        p.setXRot(pitch);
        p.xRotO = pitch;
    }

    private static void endFrameGen(Minecraft mc) {
        spin = 0;
        if (FrameGen.enabled) FrameGen.toggle();
        loadNs = 0;
        mc.options.enableVsync().set(fgVsyncSaved);
        if (fgDfpsToggled) dynamicFps(true);
        PresentCap.limit = fgCapSaved;
        PresentCap.reset();
        mc.options.pauseOnLostFocus = true;
    }

    private static void setHiz(boolean on) {
        HybridFlags.hiz = on;
        HiZ.regraph = true;
    }

    private static void capture(String name) {
        finalName = name;
        wantFinal = true;
    }

    /** RenderTarget.blitToScreen başı (ana hedef). */
    public static void onFinal(RenderTarget rt) {
        if (!ON) return;
        if (wantFinal && wait == 0 && !PresentCap.nonPresentDecided()) {  // bekleme sonrası ekrana giden ilk kare
            wantFinal = false;
            grabTexture(rt, finalName);
        } else if (seq == 1) {
            grabTexture(rt, "fg_real0");
            seq = 2;
        } else if (seq == 3) {
            grabTexture(rt, "fg_real1");
            seq = 4;
        }
    }

    /** FrameGen.present: ek kare FB 0 arka tamponuna çizildi, swap'tan hemen önce. */
    public static void onExtra(int w, int h) {
        if (!ON || seq != 2) return;
        ByteBuffer b = MemoryUtil.memAlloc(w * h * 4);
        int prevRead = GL11.glGetInteger(GL30.GL_READ_FRAMEBUFFER_BINDING);
        GL30.glBindFramebuffer(GL30.GL_READ_FRAMEBUFFER, 0);
        GL11.glReadBuffer(GL11.GL_BACK);
        GL11.glReadPixels(0, 0, w, h, GL11.GL_RGBA, GL11.GL_UNSIGNED_BYTE, b);
        GL30.glBindFramebuffer(GL30.GL_READ_FRAMEBUFFER, prevRead);
        store("fg_extra", b, w, h);
        MemoryUtil.memFree(b);
        seq = 3;
    }

    private static void grabTexture(RenderTarget rt, String name) {
        if (!(rt.getColorTexture() instanceof GlTexture t)) return;
        int w = rt.width, h = rt.height;
        ByteBuffer b = MemoryUtil.memAlloc(w * h * 4);
        int prevActive = GL11.glGetInteger(GL13.GL_ACTIVE_TEXTURE);
        GL13.glActiveTexture(GL13.GL_TEXTURE0);
        int prev = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, t.glId());
        GL11.glGetTexImage(GL11.GL_TEXTURE_2D, 0, GL11.GL_RGBA, GL11.GL_UNSIGNED_BYTE, b);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, prev);
        GL13.glActiveTexture(prevActive);
        store(name, b, w, h);
        MemoryUtil.memFree(b);
    }

    // Küçültülmüş (en çok ~640 px genişlik) ARGB kopya + PNG.
    private static void store(String name, ByteBuffer b, int w, int h) {
        int s = Math.max(1, (w + 639) / 640);
        int ow = w / s, oh = h / s;
        int[] px = new int[ow * oh];
        for (int y = 0; y < oh; y++) {
            int sy = h - 1 - y * s;  // GL satırları alttan yukarı
            for (int x = 0; x < ow; x++) {
                int i = (sy * w + x * s) * 4;
                px[y * ow + x] = 0xFF000000 | (b.get(i) & 0xFF) << 16 | (b.get(i + 1) & 0xFF) << 8 | (b.get(i + 2) & 0xFF);
            }
        }
        shots.put(name, px);
        shotWidths.put(name, ow);
        shotW = ow;
        shotH = oh;
    }

    // PNG'ler test sonunda yazılır: kodlama süresi ölçülen karelere takılma eklemesin.
    private static void writeAll() {
        Path dir = FabricLoader.getInstance().getGameDir().resolve("hybridengine").resolve("selftest");
        for (var e : shots.entrySet()) {
            try {
                Files.createDirectories(dir);
                int w = shotWidths.get(e.getKey()), h = e.getValue().length / w;
                BufferedImage img = new BufferedImage(w, h, BufferedImage.TYPE_INT_RGB);
                img.setRGB(0, 0, w, h, e.getValue(), 0, w);
                ImageIO.write(img, "png", dir.resolve(e.getKey() + ".png").toFile());
            } catch (Exception ex) {
                log("PNG yazilamadi {}: {}", e.getKey(), ex.toString());
            }
        }
    }

    // Herhangi bir kanalı 32'den fazla değişen piksel oranı.
    private static double diff(int[] a, int[] b) {
        if (a == null || b == null || a.length != b.length) return -1;
        int n = 0;
        for (int i = 0; i < a.length; i++) {
            int x = a[i], y = b[i];
            if (Math.abs((x >> 16 & 255) - (y >> 16 & 255)) > 32 || Math.abs((x >> 8 & 255) - (y >> 8 & 255)) > 32
                    || Math.abs((x & 255) - (y & 255)) > 32) n++;
        }
        return (double) n / a.length;
    }

    private static String pct(double d) {
        return d < 0 ? "yok" : String.format("%.2f", d * 100);
    }

    private static void log(String fmt, Object... args) {
        HybridEngineClient.LOG.info("SELFTEST " + fmt, args);
    }
}
