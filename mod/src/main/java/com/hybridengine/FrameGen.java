package com.hybridengine;

import java.io.InputStream;
import java.nio.FloatBuffer;
import java.nio.IntBuffer;
import java.nio.charset.StandardCharsets;

import com.hybridengine.core.FrameGenPacer;
import com.hybridengine.render.RenderScale;
import com.mojang.blaze3d.opengl.GlTexture;
import com.mojang.blaze3d.pipeline.RenderTarget;

import net.minecraft.client.Camera;
import net.minecraft.client.Minecraft;
import net.minecraft.resources.ResourceLocation;
import net.minecraft.util.Mth;

import org.joml.Matrix4f;
import org.joml.Matrix4fc;
import org.lwjgl.glfw.GLFW;
import org.lwjgl.opengl.GL;
import org.lwjgl.opengl.GL11;
import org.lwjgl.opengl.GL12;
import org.lwjgl.opengl.GL13;
import org.lwjgl.opengl.GL20;
import org.lwjgl.opengl.GL30;
import org.lwjgl.opengl.GL33;
import org.lwjgl.opengl.GL42;
import org.lwjgl.opengl.GL43;
import org.lwjgl.opengl.GLCapabilities;
import org.lwjgl.system.MemoryUtil;

/**
 * 6.2 Kare üretimi (varsayılan açık x3, F8). Her gerçek kareden iki kopya alınır: GUI'siz dünya rengi
 * (LevelRenderer.renderLevel sonu) ve ekrana gidecek tam kare (blitToScreen öncesi). Sonraki gerçek kare çizilirken,
 * süresi T/factor katlarına en yakın aday noktada (render başı, opak teren sonrası, dünya sonu) ek kare sunulur:
 * dünya yalnızca dönüşle yeniden yansıtılır, GUI/el bükülmez, sonra glfwSwapBuffers.
 * <p>
 * Çarpan 2..8 (framegen.factor). Aday nokta 3 olduğundan x4'e kadar her noktaya en çok bir ek kare düşer; x5 ve üstünde
 * kalan ek kareler en yakın noktada art arda sunulur (aralarında yalnızca swap süresi kadar zaman geçer, kadans eşit
 * dağılmaz) ve her ek kare gerçek kare süresine bir swap maliyeti ekler.
 * <p>
 * Kaç ek kare: VSync ve sunum sınırı kapalıyken her gerçek karede çarpan - 1. İkisinden biri açıkken ekran saniyede en
 * çok Hz kare gösterir; ek kare yalnızca oyun Hz'in altında kaldığında boş kalan yenilemelere konur (FrameGenPacer).
 * Oyun ekran hızına yetişiyorsa ne kopya alınır ne ek kare sunulur.
 * <p>
 * Ek karenin dönüşü sırasından gelir: n ek karenin j'incisi, iki gerçek kare arasındaki yolun j/(n+1)'ini gösterir.
 * (7.8.0'a kadar CPU'da geçen süreden hesaplanıyordu. CPU çizimi hızlı bitirip swap'ta beklediğinde bu süre ~0 çıkıyor,
 * ek kare önceki karenin kopyası oluyordu.)
 * <p>
 * Dönüş tahmini: GLFW fare olaylarını yalnızca kare sonunda işler (kare ortasında işlemek tuş/ekran olaylarını
 * render'ın ortasında çalıştırır), bu yüzden dönüş hızı son iki gerçek kareden ekstrapole edilir. Giriş gecikmesi
 * düşmez; ani duruşta 1 ek kare kadar aşma olur. Hareket eden entity ve kamera ötelemesi düzeltilmez.
 * <p>
 * Tahsis: GL nesneleri ve tamponlar bir kez; kare döngüsünde yok. Render thread'i.
 */
public final class FrameGen {
    private FrameGen() {}

    private static final ResourceLocation VIGNETTE = ResourceLocation.withDefaultNamespace("textures/misc/vignette.png");
    private static final int POINTS = 3;               // 0: render başı, 1: opak teren sonrası (Sodium), 2: dünya sonu
    private static final float MAX_TURN_DEG = 20f;     // daha hızlı dönüşte ek kare sunulmaz

    // ---- Ayarlar ----
    public static boolean enabled;
    public static final int MIN_FACTOR = 2, MAX_FACTOR = 8;
    public static int factor = 2;

    // ---- Zamanlama ----
    private static long lastSwapNs;
    private static double frameNs;                      // gerçek kare aralığı EMA
    private static final double[] pointNs = new double[POINTS];
    private static final int[] presentAt = new int[POINTS];  // bu karede noktada sunulacak ek kare sayısı
    private static long renderStartNs;
    private static final FrameGenPacer pacer = new FrameGenPacer();
    private static int extras, issued;                  // bu karede sunulacak / sırası gelmiş ek kare
    private static boolean copying;                     // kare kopyaları alınıyor mu

    // ---- Kamera (son gerçek kare) ----
    private static float yaw, pitch, prevYaw, prevPitch;
    private static long prevCamNs;
    private static double yawRate, pitchRate;           // derece / ns
    private static final Matrix4f proj = new Matrix4f(), projInv = new Matrix4f(), rot = new Matrix4f(), h = new Matrix4f();

    // ---- Sayaçlar (HUD) ----
    private static int realCount, shownCount;
    public static int realPerSec, shownPerSec, skipped;
    private static long secondStartNs;
    // Ölçüm (SelfTest okur, sıfırlar): gerçek swap ve ek kare süreleri
    public static long realSwapNs, realSwapN, extraNs, extraSwapNs, extraN;
    private static long swapStartNs;
    private static int checks;  // kalan GL hata denetimi (bkz. guardStart)

    /** Window.updateDisplay başı. */
    public static void onSwapStart() {
        swapStartNs = System.nanoTime();
    }

    // ---- GL ----
    private static int state;  // 0 kurulmadı, 1 hazır, -1 kapalı
    private static int prog, vao, sampler, worldTex, finalTex, texW, texH, uH, uVigColor, uVigScale, uTol;
    private static int vigColor;                        // bu karede çizilen vignette'in rengi (0: çizilmedi)
    private static float vigU, vigV;                    // GUI alanının ekrana oranı (GUI boyutu yukarı yuvarlanır)
    private static boolean worldValid, finalValid, deferWorld;
    private static FloatBuffer mat;
    private static IntBuffer viewport;

    /** Window.updateDisplay sonu: gerçek kare ekranda. */
    public static void onSwap() {
        long now = System.nanoTime();
        if (swapStartNs != 0) {
            realSwapNs += now - swapStartNs;
            realSwapN++;
        }
        if (lastSwapNs != 0) {
            double d = now - lastSwapNs;
            frameNs = frameNs == 0 ? d : frameNs * 0.9 + d * 0.1;
        }
        lastSwapNs = now;
        realCount++;
        shownCount++;
        if (now - secondStartNs >= 1_000_000_000L) {
            realPerSec = realCount;
            shownPerSec = shownCount;
            realCount = shownCount = 0;
            secondStartNs = now;
        }
    }

    /** GameRenderer.render başı: bu karede hangi noktalarda ek kare sunulacağını seçer, sonra nokta 0. */
    public static void onRenderStart() {
        SelfTest.frame();
        renderStartNs = System.nanoTime();
        for (int i = 0; i < POINTS; i++) presentAt[i] = 0;
        plan(renderStartNs);
        if (extras > 0 && frameNs > 0) {
            for (int j = 1; j <= extras; j++) {
                double target = frameNs * j / (extras + 1);
                int best = nearestPoint(target, true);       // önce boş nokta (x4'e kadar eski davranış)
                if (best < 0) best = nearestPoint(target, false);  // hepsi doluysa en yakına ekle
                if (best >= 0) presentAt[best]++;
            }
        }
        point(0);
    }

    /** VSync ya da sunum sınırı açık: ekrana giden kare Hz ile sınırlı, ek kareler yalnızca boş yenilemelere konur. */
    private static boolean paced(Minecraft mc) {
        return mc.options.enableVsync().get() || PresentCap.active();
    }

    // Bu karede kaç ek kare (extras) ve kopya gerekiyor mu (copying).
    private static void plan(long now) {
        extras = issued = 0;
        Minecraft mc = Minecraft.getInstance();
        // Ultra Benchmark (skyOnly): dünya yok, gösterilecek dönüş de yok.
        if (!enabled || state < 0 || mc.level == null || mc.screen != null || mc.isPaused()
                || (RenderScale.skyOnly && paced(mc))) {
            if (copying) {
                pacer.reset();
                copying = worldValid = finalValid = false;
            }
            return;
        }
        if (paced(mc)) {
            pacer.configure(factor - 1, 1e9 / PresentCap.presentHz(mc.getWindow().getWindow()));
            extras = pacer.begin(now);
            copying = pacer.engaged();
            if (!copying) worldValid = finalValid = false;
        } else {
            extras = factor - 1;
            copying = true;
        }
    }

    /** VSync / sunum sınırı açıkken ek kare şu an gereksiz mi (oyun ekran hızında ya da sürücü ek kareyi bekletiyor)? */
    public static boolean idle() {
        return enabled && !copying;
    }

    private static int nearestPoint(double target, boolean onlyFree) {
        int best = -1;
        double bestErr = Double.MAX_VALUE;
        for (int i = 0; i < POINTS; i++) {
            if (pointNs[i] <= 0 || (onlyFree && presentAt[i] > 0)) continue;
            double err = Math.abs(pointNs[i] - target);
            if (err < bestErr) {
                bestErr = err;
                best = i;
            }
        }
        return best;
    }

    /** Aday nokta: son swap'tan geçen süre ölçülür; seçildiyse ek kare(ler) sunulur. */
    public static void point(int i) {
        long now = System.nanoTime();
        if (lastSwapNs != 0) {
            double t = now - lastSwapNs;
            pointNs[i] = pointNs[i] == 0 ? t : pointNs[i] * 0.9 + t * 0.1;
        }
        for (int k = 0; k < presentAt[i]; k++) {
            issued++;
            if (ready()) present(k == 0 ? now : System.nanoTime(), (double) issued / (extras + 1));
        }
    }

    /** LevelRenderer.renderLevel sonu: önce nokta 2 (eski kopyalarla), sonra bu karenin dünya rengi kopyalanır. */
    public static void onWorldDone(Camera camera, Matrix4fc projection) {
        point(2);
        if (!copying) {
            worldValid = finalValid = false;
            return;
        }
        if (state == 0 && !init()) return;
        if (state < 0) return;
        Minecraft mc = Minecraft.getInstance();
        RenderTarget rt = mc.getMainRenderTarget();
        vigColor = 0;
        finalValid = false;  // bu karenin son hali blitToScreen'de gelecek
        // 6.4 render scale (Adım 7) açıkken dünya küçük hedefe çizilir: kopya, büyütme bittikten sonra alınır.
        deferWorld = rt.width != mc.getWindow().getWidth() || rt.height != mc.getWindow().getHeight();
        if (!deferWorld) copyWorld(rt);

        float y = camera.getYRot(), p = camera.getXRot();
        long t = renderStartNs;
        if (prevCamNs != 0 && t > prevCamNs && t - prevCamNs < 100_000_000L) {
            double dt = t - prevCamNs;
            yawRate = yawRate * 0.5 + Mth.wrapDegrees(y - prevYaw) / dt * 0.5;
            pitchRate = pitchRate * 0.5 + (p - prevPitch) / dt * 0.5;
        } else {
            yawRate = pitchRate = 0;
        }
        prevYaw = yaw = y;
        prevPitch = pitch = p;
        prevCamNs = t;
        proj.set(projection);
        proj.invert(projInv);
    }

    /** GameRenderer.render içinde renderLevel çağrısından hemen sonra: ertelenen dünya kopyası (tam boyut, el dahil). */
    public static void onLevelPassDone() {
        if (!deferWorld) return;
        deferWorld = false;
        if (copying && state == 1) copyWorld(Minecraft.getInstance().getMainRenderTarget());
    }

    /** Gui.renderVignette: tüm ekranı karartan vignette'in rengi (gölgelendirici bu karartmayı GUI saymasın). */
    public static void onVignette(int argb, int guiW, int guiH) {
        if (!copying) return;
        var win = Minecraft.getInstance().getWindow();
        vigColor = argb & 0xFFFFFF;
        vigU = (float) (win.getWidth() / ((double) guiW * win.getGuiScale()));
        vigV = (float) (win.getHeight() / ((double) guiH * win.getGuiScale()));
    }

    private static int vignetteTexture() {
        if (vigColor == 0) return 0;
        return Minecraft.getInstance().getTextureManager().getTexture(VIGNETTE).getTexture() instanceof GlTexture t ? t.glId() : 0;
    }

    private static void copyWorld(RenderTarget rt) {
        if (!(rt.getColorTexture() instanceof GlTexture color)) return;
        if (rt.width <= 0 || rt.height <= 0) return;  // simge durumu: sıfır boyutlu doku oluşturma
        if (rt.width != texW || rt.height != texH) resize(rt.width, rt.height);
        boolean g = guardStart();
        GL43.glCopyImageSubData(color.glId(), GL11.GL_TEXTURE_2D, 0, 0, 0, 0, worldTex, GL11.GL_TEXTURE_2D, 0, 0, 0, 0,
                texW, texH, 1);
        if (guardEnd(g, "dunya kopyasi")) return;
        worldValid = true;
    }

    /** RenderTarget.blitToScreen başı (yalnızca ana hedef): GUI + el dahil tam kare kopyalanır. */
    public static void onFinal(RenderTarget rt) {
        if (!copying || state != 1 || !worldValid || rt.width != texW || rt.height != texH) return;
        if (!(rt.getColorTexture() instanceof GlTexture color)) return;
        boolean g = guardStart();
        GL43.glCopyImageSubData(color.glId(), GL11.GL_TEXTURE_2D, 0, 0, 0, 0, finalTex, GL11.GL_TEXTURE_2D, 0, 0, 0, 0,
                texW, texH, 1);
        if (guardEnd(g, "tam kare kopyasi")) return;
        finalValid = true;
    }

    private static boolean ready() {
        if (state != 1 || !worldValid || !finalValid) return false;
        Minecraft mc = Minecraft.getInstance();
        return mc.level != null && mc.screen == null && !mc.isPaused();
    }

    // share: ek karenin iki gerçek kare arasındaki yeri (0..1). frameNs ortalamadır: tek takılma tahmini büyütmez.
    private static void present(long now, double share) {
        double dt = frameNs * share;
        float dy = (float) (yawRate * dt), dp = (float) (pitchRate * dt);
        if (Math.abs(dy) > MAX_TURN_DEG || Math.abs(dp) > MAX_TURN_DEG) {
            skipped++;
            return;
        }
        float p1 = Mth.clamp(pitch + dp, -90f, 90f);
        // H = P * V0 * V1^-1 * P^-1; V(yaw, pitch) = Rx(pitch) * Ry(yaw - 180) -> V0 V1^-1 = Rx(p0) Ry(y0 - y1) Rx(-p1)
        rot.rotationX((float) Math.toRadians(pitch)).rotateY((float) Math.toRadians(-dy))
                .rotateX((float) Math.toRadians(-p1));
        h.set(proj).mul(rot).mul(projInv).get(mat);

        // Blaze3D/Sodium durumunu sakla
        int drawFb = GL11.glGetInteger(GL30.GL_DRAW_FRAMEBUFFER_BINDING);
        int prevProg = GL11.glGetInteger(GL20.GL_CURRENT_PROGRAM);
        int prevVao = GL11.glGetInteger(GL30.GL_VERTEX_ARRAY_BINDING);
        int prevActive = GL11.glGetInteger(GL13.GL_ACTIVE_TEXTURE);
        GL13.glActiveTexture(GL13.GL_TEXTURE0);
        int tex0 = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D), smp0 = GL11.glGetInteger(GL33.GL_SAMPLER_BINDING);
        GL13.glActiveTexture(GL13.GL_TEXTURE1);
        int tex1 = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D), smp1 = GL11.glGetInteger(GL33.GL_SAMPLER_BINDING);
        GL13.glActiveTexture(GL13.GL_TEXTURE2);
        int tex2 = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D), smp2 = GL11.glGetInteger(GL33.GL_SAMPLER_BINDING);
        GL11.glGetIntegerv(GL11.GL_VIEWPORT, viewport);
        boolean depth = GL11.glIsEnabled(GL11.GL_DEPTH_TEST), blend = GL11.glIsEnabled(GL11.GL_BLEND);
        boolean cull = GL11.glIsEnabled(GL11.GL_CULL_FACE), scissor = GL11.glIsEnabled(GL11.GL_SCISSOR_TEST);
        boolean stencil = GL11.glIsEnabled(GL11.GL_STENCIL_TEST);

        boolean g = guardStart();
        GL30.glBindFramebuffer(GL30.GL_DRAW_FRAMEBUFFER, 0);
        GL11.glViewport(0, 0, texW, texH);
        GL11.glDisable(GL11.GL_DEPTH_TEST);
        GL11.glDisable(GL11.GL_BLEND);
        GL11.glDisable(GL11.GL_CULL_FACE);
        GL11.glDisable(GL11.GL_SCISSOR_TEST);
        GL11.glDisable(GL11.GL_STENCIL_TEST);
        GL20.glUseProgram(prog);
        GL30.glBindVertexArray(vao);
        int vig = vignetteTexture();  // birim 2 aktif
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, vig);
        GL33.glBindSampler(2, 0);  // dokunun kendi süzgeci: GUI ile aynı örnekleme
        GL13.glActiveTexture(GL13.GL_TEXTURE1);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, finalTex);
        GL33.glBindSampler(1, sampler);
        GL13.glActiveTexture(GL13.GL_TEXTURE0);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, worldTex);
        GL33.glBindSampler(0, sampler);
        GL20.glUniformMatrix4fv(uH, false, mat);
        int vc = vig == 0 ? 0 : vigColor;
        GL20.glUniform3f(uVigColor, (vc >> 16 & 255) / 255f, (vc >> 8 & 255) / 255f, (vc & 255) / 255f);
        GL20.glUniform2f(uVigScale, vigU, vigV);
        GL20.glUniform1f(uTol, (vc == 0 ? 0.5f : 2.5f) / 255f);  // vignette: 8 bit yuvarlama ve örnekleme payı
        GL11.glDrawArrays(GL11.GL_TRIANGLES, 0, 3);
        SelfTest.onExtra(texW, texH);
        long s0 = System.nanoTime();
        GLFW.glfwSwapBuffers(Minecraft.getInstance().getWindow().getWindow());
        extraSwapNs += System.nanoTime() - s0;
        shownCount++;
        PresentCap.countExtra();

        // Geri yükle (önbellekli GlStateManager değerleri aynı kalır)
        GL33.glBindSampler(0, smp0);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, tex0);
        GL13.glActiveTexture(GL13.GL_TEXTURE1);
        GL33.glBindSampler(1, smp1);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, tex1);
        GL13.glActiveTexture(GL13.GL_TEXTURE2);
        GL33.glBindSampler(2, smp2);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, tex2);
        GL13.glActiveTexture(prevActive);
        GL30.glBindVertexArray(prevVao);
        GL20.glUseProgram(prevProg);
        GL11.glViewport(viewport.get(0), viewport.get(1), viewport.get(2), viewport.get(3));
        if (depth) GL11.glEnable(GL11.GL_DEPTH_TEST);
        if (blend) GL11.glEnable(GL11.GL_BLEND);
        if (cull) GL11.glEnable(GL11.GL_CULL_FACE);
        if (scissor) GL11.glEnable(GL11.GL_SCISSOR_TEST);
        if (stencil) GL11.glEnable(GL11.GL_STENCIL_TEST);
        GL30.glBindFramebuffer(GL30.GL_DRAW_FRAMEBUFFER, drawFb);
        guardEnd(g, "ek kare cizimi");
        extraNs += System.nanoTime() - now;
        extraN++;
    }

    // GpuProfile kalkanı: kurulum / yeniden boyutlanmadan sonraki ilk işlemlerde GL hata denetimi.
    private static boolean guardStart() {
        if (checks <= 0) return false;
        GpuProfile.drainErrors();
        return true;
    }

    // true: GL hatası görüldü, kare üretimi kapatıldı.
    private static boolean guardEnd(boolean guarded, String what) {
        if (!guarded) return false;
        checks--;
        int err = GpuProfile.error();
        if (err == GL11.GL_NO_ERROR) return false;
        String why = what + ": GL hatasi 0x" + Integer.toHexString(err);
        disable(why);
        GpuProfile.fallback("Kare uretimi", why);
        return true;
    }

    // Pencere boyutu değişince (seyrek). Birim 0'ın bağlaması korunur.
    private static void resize(int w, int hgt) {
        int prevActive = GL11.glGetInteger(GL13.GL_ACTIVE_TEXTURE);
        GL13.glActiveTexture(GL13.GL_TEXTURE0);
        int prev = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D);
        if (worldTex != 0) GL11.glDeleteTextures(worldTex);
        if (finalTex != 0) GL11.glDeleteTextures(finalTex);
        worldTex = GL11.glGenTextures();
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, worldTex);
        GL42.glTexStorage2D(GL11.GL_TEXTURE_2D, 1, GL11.GL_RGBA8, w, hgt);
        finalTex = GL11.glGenTextures();
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, finalTex);
        GL42.glTexStorage2D(GL11.GL_TEXTURE_2D, 1, GL11.GL_RGBA8, w, hgt);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, prev);
        GL13.glActiveTexture(prevActive);
        texW = w;
        texH = hgt;
        worldValid = finalValid = false;
        checks = GpuProfile.CHECKS * 3;  // kare başına 3 işlem (iki kopya + ek kare)
    }

    private static boolean init() {
        try {
            GLCapabilities c = GL.getCapabilities();
            if (!(c.OpenGL43 || (c.GL_ARB_copy_image && c.GL_ARB_texture_storage))) {
                return disable("glCopyImageSubData / texture storage destegi yok");
            }
            prog = GL20.glCreateProgram();
            int vs = shader(GL20.GL_VERTEX_SHADER, "reproject.vsh"), fs = shader(GL20.GL_FRAGMENT_SHADER, "reproject.fsh");
            GL20.glAttachShader(prog, vs);
            GL20.glAttachShader(prog, fs);
            GL30.glBindFragDataLocation(prog, 0, "color");
            GL20.glLinkProgram(prog);
            GL20.glDetachShader(prog, vs);
            GL20.glDetachShader(prog, fs);
            GL20.glDeleteShader(vs);
            GL20.glDeleteShader(fs);
            if (GL20.glGetProgrami(prog, GL20.GL_LINK_STATUS) == GL11.GL_FALSE) {
                return disable("reproject baglanamadi: " + GL20.glGetProgramInfoLog(prog));
            }
            uH = GL20.glGetUniformLocation(prog, "uH");
            uVigColor = GL20.glGetUniformLocation(prog, "uVigColor");
            uVigScale = GL20.glGetUniformLocation(prog, "uVigScale");
            uTol = GL20.glGetUniformLocation(prog, "uTol");
            int prevProg = GL11.glGetInteger(GL20.GL_CURRENT_PROGRAM);
            GL20.glUseProgram(prog);
            GL20.glUniform1i(GL20.glGetUniformLocation(prog, "uWorld"), 0);
            GL20.glUniform1i(GL20.glGetUniformLocation(prog, "uFinal"), 1);
            GL20.glUniform1i(GL20.glGetUniformLocation(prog, "uVig"), 2);
            GL20.glUseProgram(prevProg);
            vao = GL30.glGenVertexArrays();
            sampler = GL33.glGenSamplers();
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_MIN_FILTER, GL11.GL_LINEAR);
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_MAG_FILTER, GL11.GL_LINEAR);
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_WRAP_S, GL12.GL_CLAMP_TO_EDGE);
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_WRAP_T, GL12.GL_CLAMP_TO_EDGE);
            mat = MemoryUtil.memAllocFloat(16);
            viewport = MemoryUtil.memAllocInt(4);
            state = 1;
            HybridEngineClient.LOG.info("Kare uretimi hazir: x{} (yalnizca donus reprojeksiyonu)", factor);
            return true;
        } catch (Throwable t) {
            return disable(t.toString());
        }
    }

    private static boolean disable(String why) {
        state = -1;
        enabled = false;
        HybridEngineClient.LOG.warn("Kare uretimi kapali: {}", why);
        return false;
    }

    private static int shader(int type, String name) throws Exception {
        String src;
        try (InputStream in = FrameGen.class.getResourceAsStream("/assets/hybridengine/shaders/" + name)) {
            if (in == null) throw new IllegalStateException(name + " bulunamadi");
            src = new String(in.readAllBytes(), StandardCharsets.UTF_8);
        }
        int sh = GL20.glCreateShader(type);
        GL20.glShaderSource(sh, src);
        GL20.glCompileShader(sh);
        if (GL20.glGetShaderi(sh, GL20.GL_COMPILE_STATUS) == GL11.GL_FALSE) {
            String log = GL20.glGetShaderInfoLog(sh);
            GL20.glDeleteShader(sh);
            throw new IllegalStateException(name + " derlenemedi: " + log);
        }
        return sh;
    }

    /** F8: aç/kapa. Kapalıyken kopyalar ve ek kareler durur. */
    public static boolean toggle() {
        if (state < 0) return false;
        enabled = !enabled;
        pacer.reset();
        copying = worldValid = finalValid = false;
        return enabled;
    }

    /** v5.0 FeatureGate: grafik motoru kare üretimine izin vermiyor (neden log'da). F8 "kullanilamiyor" der. */
    public static void block() {
        enabled = false;
        state = -1;
    }

    /** GL kurulumu başarısız olduysa true (F8 mesajı için). */
    public static boolean unavailable() {
        return state < 0;
    }
}
