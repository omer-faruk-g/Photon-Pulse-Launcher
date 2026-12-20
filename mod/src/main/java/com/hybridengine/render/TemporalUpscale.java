package com.hybridengine.render;

import com.hybridengine.GpuProfile;
import com.hybridengine.HybridEngineClient;
import com.hybridengine.core.TemporalMath;
import com.mojang.blaze3d.opengl.GlTexture;
import com.mojang.blaze3d.pipeline.RenderTarget;

import net.minecraft.client.Camera;
import net.minecraft.world.phys.Vec3;

import org.joml.Matrix4f;
import org.lwjgl.opengl.GL;
import org.lwjgl.opengl.GL11;
import org.lwjgl.opengl.GL12;
import org.lwjgl.opengl.GL13;
import org.lwjgl.opengl.GL20;
import org.lwjgl.opengl.GL30;
import org.lwjgl.opengl.GL33;
import org.lwjgl.opengl.GLCapabilities;
import org.lwjgl.system.MemoryStack;

/**
 * 7.5 temporal upscale (TAAU). Ölçek < %100 ve render.upscale=temporal iken:
 * <ol>
 * <li>Dünya projeksiyonuna her karede alt piksel kaydırması (Halton 2,3, 16 adım) eklenir
 * ({@link #jitter}, GameRenderer.renderLevel içindeki levelProjectionMatrixBuffer.getBuffer çağrısı). Kesme (culling)
 * frustumu ayrı ve kaydırmasız kalır.</li>
 * <li>El çizilmeden hemen önce (renderLevel içindeki derinlik temizliği, {@link #resolve}) ölçekli dünya rengi +
 * derinliği taau.fsh ile tam çözünürlüklü geçmişe çözülür, sonra CAS (ya da düz kopya) ile ana hedefe yazılır.</li>
 * <li>El ve ekran efektleri doğrudan ana hedefe, tam çözünürlükte ve kaydırmasız çizilir (hayalet/titreme olmaz).</li>
 * </ol>
 * Blok atlasına ek negatif mip bias'ı ({@link #mipBias}) verilir: düşük çözünürlükte örneklenen dokular tam
 * çözünürlükteki keskinliğini korur. Kamera dışı hareket (entity) için hız tamponu yok; komşuluk kırpması hayaleti
 * sınırlar. Kurulum ya da GL hatasında kendini kapatır ve ölçek CAS yoluna döner. Tahsis: yalnızca boyut değişince.
 * Render thread'i.
 */
public final class TemporalUpscale {
    private TemporalUpscale() {}

    private static final int PHASES = 16;
    private static final double RESET_JUMP_SQ = 16.0 * 16.0;  // blok; ışınlanma / boyut değişimi

    private static int state;  // 0 kurulmadı, 1 hazır, -1 kapalı
    private static int checks;
    private static int prog, fbo, smpLinear, smpNearest;
    private static int uCurSize, uHistSize, uJitter, uReproj, uValid;
    private static final int[] hist = new int[2];
    private static int histW, histH, cur;
    private static boolean valid;
    private static long frame;

    /** Bu karede kaydırma uygulandı mı (resolve yalnızca o zaman çalışır). */
    private static boolean jittered;
    /** Bu karede çözüm yapıldı mı: WorldTarget.end tekrar büyütmez. */
    public static boolean resolved;
    private static float jx, jy;  // dünya pikseli cinsinden

    private static final Matrix4f projNow = new Matrix4f(), viewNow = new Matrix4f();
    private static final Matrix4f prevViewProj = new Matrix4f(), tmp = new Matrix4f(), reproj = new Matrix4f();
    private static double camX, camY, camZ, prevX, prevY, prevZ;
    private static Object prevLevel;

    /** Ayar + ölçek + kurulum: bu karede temporal yol mu? */
    public static boolean wanted() {
        return RenderScale.temporal && RenderScale.effective() < 100 && state >= 0 && !WorldTarget.unavailable();
    }

    /**
     * renderLevel içinde, projeksiyon tamponu yazılmadan hemen önce. proj yerinde kaydırılır (aynı nesne
     * LevelRenderer'a da gider). WorldTarget.active değilse (ölçek yok ya da kapalı) dokunulmaz.
     */
    public static void jitter(Matrix4f proj, Camera camera, Object level) {
        resolved = false;
        jittered = false;
        if (!WorldTarget.active || !wanted() || WorldTarget.srcW <= 0) return;
        projNow.set(proj);
        viewNow.rotation(camera.rotation().conjugate(new org.joml.Quaternionf()));
        Vec3 p = camera.getPosition();
        camX = p.x;
        camY = p.y;
        camZ = p.z;
        if (level != prevLevel) valid = false;
        prevLevel = level;
        int i = (int) (frame++ % PHASES) + 1;
        jx = (float) (TemporalMath.halton(i, 2) - 0.5);
        jy = (float) (TemporalMath.halton(i, 3) - 0.5);
        // Kırpma uzayında kaydırma: x' = x + jx_ndc * w (T * P).
        proj.translateLocal(2f * jx / WorldTarget.srcW, 2f * jy / WorldTarget.srcH, 0f);
        jittered = true;
    }

    /** Blok atlası için ek mip bias'ı: log2(ölçek), yalnızca temporal etkinken (ör. %50 -> -1). */
    public static float mipBias() {
        if (!wanted()) return 0f;
        return (float) Math.max(-2.0, Math.log(RenderScale.effective() / 100.0) / Math.log(2.0));
    }

    /**
     * El çizilmeden hemen önce (ölçekli hedef hâlâ aktifken). true: çözüldü ve ana hedef geri yüklendi; çağıran
     * derinlik temizliğini ana hedefe yapar.
     */
    public static boolean resolve(RenderTarget main, boolean cas, float sharpness) {
        if (!jittered || !WorldTarget.active) return false;
        jittered = false;
        if (state == 0 && !init()) return false;
        if (state < 0) return false;
        RenderTarget scaled = WorldTarget.scaled;
        if (!(scaled.getColorTexture() instanceof GlTexture src) || !(scaled.getDepthTexture() instanceof GlTexture depth)
                || !(main.getColorTexture() instanceof GlTexture)) return false;

        int w = main.width, h = main.height;
        if (w != histW || h != histH) allocHistory(w, h);
        double dx = camX - prevX, dy = camY - prevY, dz = camZ - prevZ;
        if (dx * dx + dy * dy + dz * dz > RESET_JUMP_SQ) valid = false;

        // reproj = Pprev*Vprev * T(cam - prevCam) * (P*V)^-1 (jittersiz P)
        tmp.set(projNow).mul(viewNow).invert();
        reproj.set(prevViewProj).translate((float) dx, (float) dy, (float) dz).mul(tmp);

        WorldTarget.GlState s = WorldTarget.saveState();
        boolean check = checks > 0;
        if (check) GpuProfile.drainErrors();
        int next = cur ^ 1;
        GL30.glBindFramebuffer(GL30.GL_DRAW_FRAMEBUFFER, fbo);
        GL30.glFramebufferTexture2D(GL30.GL_DRAW_FRAMEBUFFER, GL30.GL_COLOR_ATTACHMENT0, GL11.GL_TEXTURE_2D, hist[next], 0);
        GL11.glViewport(0, 0, w, h);
        WorldTarget.fullscreenState();
        GL20.glUseProgram(prog);
        GL30.glBindVertexArray(WorldTarget.vao());
        GL13.glActiveTexture(GL13.GL_TEXTURE0);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, src.glId());
        GL33.glBindSampler(0, smpNearest);
        GL13.glActiveTexture(GL13.GL_TEXTURE1);
        int prevTex1 = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D), prevSmp1 = GL11.glGetInteger(GL33.GL_SAMPLER_BINDING);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, depth.glId());
        GL33.glBindSampler(1, smpNearest);
        GL13.glActiveTexture(GL13.GL_TEXTURE2);
        int prevTex2 = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D), prevSmp2 = GL11.glGetInteger(GL33.GL_SAMPLER_BINDING);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, hist[cur]);
        GL33.glBindSampler(2, smpLinear);
        GL20.glUniform2f(uCurSize, WorldTarget.srcW, WorldTarget.srcH);
        GL20.glUniform2f(uHistSize, w, h);
        GL20.glUniform2f(uJitter, jx, jy);
        try (MemoryStack st = MemoryStack.stackPush()) {
            GL20.glUniformMatrix4fv(uReproj, false, reproj.get(st.mallocFloat(16)));
        }
        GL20.glUniform1f(uValid, valid ? 1f : 0f);
        GL11.glDrawArrays(GL11.GL_TRIANGLES, 0, 3);
        GL33.glBindSampler(2, prevSmp2);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, prevTex2);
        GL13.glActiveTexture(GL13.GL_TEXTURE1);
        GL33.glBindSampler(1, prevSmp1);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, prevTex1);
        GL13.glActiveTexture(GL13.GL_TEXTURE0);
        WorldTarget.restoreState(s);

        // Geçmiş -> ana hedef (CAS ya da 1:1 kopya). WorldTarget.end ile aynı program; durum onun içinde korunur.
        WorldTarget.active = false;
        boolean ok = WorldTarget.blit(main, hist[next], w, h, cas ? sharpness : -1f);
        if (check) {
            checks--;
            int err = GpuProfile.error();
            if (err != GL11.GL_NO_ERROR) {
                shield("GL hatasi 0x" + Integer.toHexString(err));
                return ok;
            }
        }
        cur = next;
        valid = true;
        prevViewProj.set(projNow).mul(viewNow);
        prevX = camX;
        prevY = camY;
        prevZ = camZ;
        resolved = ok;
        return ok;
    }

    /** Ayar değişti (F7 / dosya): geçmiş geçersiz. */
    public static void invalidate() {
        valid = false;
    }

    private static void allocHistory(int w, int h) {
        int prevActive = GL11.glGetInteger(GL13.GL_ACTIVE_TEXTURE);
        GL13.glActiveTexture(GL13.GL_TEXTURE0);
        int prevTex = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D);
        for (int t : hist) {
            GL11.glBindTexture(GL11.GL_TEXTURE_2D, t);
            GL11.glTexImage2D(GL11.GL_TEXTURE_2D, 0, GL30.GL_RGBA16F, w, h, 0, GL11.GL_RGBA, GL11.GL_FLOAT, (java.nio.ByteBuffer) null);
            GL11.glTexParameteri(GL11.GL_TEXTURE_2D, GL11.GL_TEXTURE_MIN_FILTER, GL11.GL_LINEAR);
            GL11.glTexParameteri(GL11.GL_TEXTURE_2D, GL11.GL_TEXTURE_MAG_FILTER, GL11.GL_LINEAR);
            GL11.glTexParameteri(GL11.GL_TEXTURE_2D, GL12.GL_TEXTURE_MAX_LEVEL, 0);
        }
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, prevTex);
        GL13.glActiveTexture(prevActive);
        histW = w;
        histH = h;
        valid = false;
        checks = GpuProfile.CHECKS;
    }

    private static boolean init() {
        try {
            GLCapabilities c = GL.getCapabilities();
            if (!c.OpenGL30 || (!c.OpenGL33 && !c.GL_ARB_sampler_objects)) return disable("GL 3.0 + sampler nesnesi gerekli");
            prog = WorldTarget.program("cas.vsh", "taau.fsh");
            uCurSize = GL20.glGetUniformLocation(prog, "uCurSize");
            uHistSize = GL20.glGetUniformLocation(prog, "uHistSize");
            uJitter = GL20.glGetUniformLocation(prog, "uJitter");
            uReproj = GL20.glGetUniformLocation(prog, "uReproj");
            uValid = GL20.glGetUniformLocation(prog, "uValid");
            int prevProg = GL11.glGetInteger(GL20.GL_CURRENT_PROGRAM);
            GL20.glUseProgram(prog);
            GL20.glUniform1i(GL20.glGetUniformLocation(prog, "uCur"), 0);
            GL20.glUniform1i(GL20.glGetUniformLocation(prog, "uDepth"), 1);
            GL20.glUniform1i(GL20.glGetUniformLocation(prog, "uHist"), 2);
            GL20.glUseProgram(prevProg);
            fbo = GL30.glGenFramebuffers();
            GL11.glGenTextures(hist);
            smpLinear = sampler(GL11.GL_LINEAR);
            smpNearest = sampler(GL11.GL_NEAREST);
            state = 1;
            HybridEngineClient.LOG.info("Temporal upscale hazir (Halton {} adim, gecmis RGBA16F)", PHASES);
            return true;
        } catch (Throwable t) {
            return disable(t.toString());
        }
    }

    private static int sampler(int filter) {
        int s = GL33.glGenSamplers();
        GL33.glSamplerParameteri(s, GL11.GL_TEXTURE_MIN_FILTER, filter);
        GL33.glSamplerParameteri(s, GL11.GL_TEXTURE_MAG_FILTER, filter);
        GL33.glSamplerParameteri(s, GL11.GL_TEXTURE_WRAP_S, GL12.GL_CLAMP_TO_EDGE);
        GL33.glSamplerParameteri(s, GL11.GL_TEXTURE_WRAP_T, GL12.GL_CLAMP_TO_EDGE);
        GL33.glSamplerParameteri(s, GL30.GL_TEXTURE_COMPARE_MODE, GL11.GL_NONE);
        return s;
    }

    private static void shield(String why) {
        disable(why);
        GpuProfile.fallback("Temporal upscale", why);
    }

    private static boolean disable(String why) {
        state = -1;
        jittered = false;
        HybridEngineClient.LOG.warn("Temporal upscale kapali, CAS yoluna donuldu: {}", why);
        return false;
    }

    /** Durum satırı (SelfTest / log). */
    public static String status() {
        return state < 0 ? "kapali (hata)" : state == 0 ? "kurulmadi" : "hazir " + histW + "x" + histH + (valid ? " gecmis var" : " gecmis yok");
    }
}
