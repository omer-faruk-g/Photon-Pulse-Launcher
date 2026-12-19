package com.hybridengine.render;

import java.io.InputStream;
import java.nio.IntBuffer;
import java.nio.charset.StandardCharsets;

import com.hybridengine.FrameProfile;
import com.hybridengine.GpuProfile;
import com.hybridengine.HybridEngineClient;
import com.mojang.blaze3d.opengl.GlTexture;
import com.mojang.blaze3d.pipeline.RenderTarget;
import com.mojang.blaze3d.pipeline.TextureTarget;

import org.lwjgl.opengl.GL;
import org.lwjgl.opengl.GL11;
import org.lwjgl.opengl.GL12;
import org.lwjgl.opengl.GL13;
import org.lwjgl.opengl.GL15;
import org.lwjgl.opengl.GL20;
import org.lwjgl.opengl.GL30;
import org.lwjgl.opengl.GL33;
import org.lwjgl.opengl.GLCapabilities;
import org.lwjgl.system.MemoryUtil;

/**
 * 6.4 dünya hedefi: ölçek < %100 iken GameRenderer.renderLevel süresince {@code Minecraft.getMainRenderTarget()}
 * ölçekli hedefi döndürür (vanilla dünya, Sodium terrain, el, ekran efektleri). Ardından CAS (ya da yalnızca bilinear)
 * ile ana hedefe büyütülür; entity outline, post efekt ve GUI tam çözünürlükte çizilir.
 * <p>
 * Ortak katman notu: 6.2 (FrameGen) ölçek aktifken dünya kopyasını GameRenderer.render içinde renderLevel çağrısından
 * hemen sonra alır, yani {@link #end} (büyütme + ana hedef geri yüklemesi) bittikten sonra, tam boyutta. Bu yüzden
 * {@link #end} renderLevel sarmalayıcısı içinde kalmalı; swap/restore noktası değişirse FrameGen tarafı da değişmeli.
 * <p>
 * Tahsis: hedef yalnızca pencere boyutu / ölçek değişince yeniden boyutlanır; GL nesneleri bir kez. Render thread'i.
 */
public final class WorldTarget {
    private WorldTarget() {}

    /** Mixin okur: true iken getMainRenderTarget ölçekli hedefi döndürür. */
    public static boolean active;
    public static RenderTarget scaled;
    /** begin'deki gerçek ana hedef (active iken getMainRenderTarget ölçekli hedefi döndürür). */
    public static RenderTarget main;

    private static int state;  // 0 kurulmadı, 1 hazır, -1 kapalı (ölçek devre dışı)
    private static int checks;  // kalan GL hata denetimi (FBO her yeniden bağlanınca GpuProfile.CHECKS)
    private static int prog, vao, sampler, fbo, uTexel, uSharp;
    // Kimlik nesneyle tutulur, glId ile değil: pencere büyüyünce silinen dokunun numarası yeni dokuya verilebilir.
    private static GlTexture fboTex;
    private static IntBuffer viewport;
    // GPU süresi: 2 kare x (başlangıç, bitiş) zaman damgası; sonuç bekleme olmadan bir sonraki turda okunur.
    private static final int[] queries = new int[4];
    private static int qFrame;
    private static boolean timer;  // ARB_timer_query (yoksa CAS süresi ölçülmez)
    private static final boolean[] qPending = new boolean[2];
    public static double casGpuMs;  // EMA
    public static int srcW, srcH, dstW, dstH;

    /** GameRenderer.render içinde renderLevel'dan hemen önce. false: ölçekleme yok, vanilla yol. */
    public static boolean begin(RenderTarget main, int percent) {
        if (percent >= 100 || state < 0) return false;
        if (state == 0 && !init()) return false;
        int w = Math.max(1, Math.round(main.width * percent / 100f));
        int h = Math.max(1, Math.round(main.height * percent / 100f));
        if (scaled == null) scaled = new TextureTarget("hybridengine_world", w, h, true);
        else if (scaled.width != w || scaled.height != h) scaled.resize(w, h);
        srcW = w;
        srcH = h;
        dstW = main.width;
        dstH = main.height;
        WorldTarget.main = main;
        active = true;
        return true;
    }

    /** renderLevel'dan hemen sonra (hata olsa da): ölçekli rengi ana hedefe büyütür. */
    public static void end(RenderTarget main, boolean cas, float sharpness) {
        active = false;
        if (TemporalUpscale.resolved) {  // 7.5: el çizilmeden önce temporal yolla çözüldü
            TemporalUpscale.resolved = false;
            return;
        }
        if (!(scaled.getColorTexture() instanceof GlTexture src)) return;
        blit(main, src.glId(), srcW, srcH, cas ? sharpness : -1f);
    }

    /** Kaydedilen GL durumu (tam ekran geçişleri arasında Minecraft/Sodium'un durumu bozulmasın). */
    static final class GlState {
        int drawFb, prog, vao, active, tex0, smp0;
        final int[] vp = new int[4];
        boolean depth, blend, cull, scissor, stencil;
    }

    private static final GlState saved = new GlState();

    static GlState saveState() {
        GlState s = saved;
        s.drawFb = GL11.glGetInteger(GL30.GL_DRAW_FRAMEBUFFER_BINDING);
        s.prog = GL11.glGetInteger(GL20.GL_CURRENT_PROGRAM);
        s.vao = GL11.glGetInteger(GL30.GL_VERTEX_ARRAY_BINDING);
        s.active = GL11.glGetInteger(GL13.GL_ACTIVE_TEXTURE);
        GL13.glActiveTexture(GL13.GL_TEXTURE0);
        s.tex0 = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D);
        s.smp0 = GL11.glGetInteger(GL33.GL_SAMPLER_BINDING);
        GL11.glGetIntegerv(GL11.GL_VIEWPORT, viewport);
        viewport.get(0, s.vp);
        s.depth = GL11.glIsEnabled(GL11.GL_DEPTH_TEST);
        s.blend = GL11.glIsEnabled(GL11.GL_BLEND);
        s.cull = GL11.glIsEnabled(GL11.GL_CULL_FACE);
        s.scissor = GL11.glIsEnabled(GL11.GL_SCISSOR_TEST);
        s.stencil = GL11.glIsEnabled(GL11.GL_STENCIL_TEST);
        return s;
    }

    static void fullscreenState() {
        GL11.glDisable(GL11.GL_DEPTH_TEST);
        GL11.glDisable(GL11.GL_BLEND);
        GL11.glDisable(GL11.GL_CULL_FACE);
        GL11.glDisable(GL11.GL_SCISSOR_TEST);
        GL11.glDisable(GL11.GL_STENCIL_TEST);
    }

    static void restoreState(GlState s) {
        GL13.glActiveTexture(GL13.GL_TEXTURE0);
        GL33.glBindSampler(0, s.smp0);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, s.tex0);
        GL13.glActiveTexture(s.active);
        GL30.glBindVertexArray(s.vao);
        GL20.glUseProgram(s.prog);
        GL11.glViewport(s.vp[0], s.vp[1], s.vp[2], s.vp[3]);
        if (s.depth) GL11.glEnable(GL11.GL_DEPTH_TEST);
        if (s.blend) GL11.glEnable(GL11.GL_BLEND);
        if (s.cull) GL11.glEnable(GL11.GL_CULL_FACE);
        if (s.scissor) GL11.glEnable(GL11.GL_SCISSOR_TEST);
        if (s.stencil) GL11.glEnable(GL11.GL_STENCIL_TEST);
        GL30.glBindFramebuffer(GL30.GL_DRAW_FRAMEBUFFER, s.drawFb);
    }

    static int vao() {
        return vao;
    }

    /**
     * Kaynak dokuyu (texW x texH) ana hedefin rengine çizer: sharp >= 0 CAS, < 0 yalnızca bilinear. false: FBO eksik
     * ya da kurulum yok (ölçek kalkanı devreye girdi).
     */
    static boolean blit(RenderTarget main, int srcTex, int texW, int texH, float sharp) {
        if (state != 1 || !(main.getColorTexture() instanceof GlTexture dst)) return false;
        long t0 = FrameProfile.ON ? System.nanoTime() : 0;
        GlState s = saveState();
        if (FrameProfile.ON) FrameProfile.nested(FrameProfile.STATE, FrameProfile.POST, t0);

        boolean check = checks > 0;  // GpuProfile kalkanı: ilk kullanımlarda GL hata denetimi
        if (check) GpuProfile.drainErrors();
        GL30.glBindFramebuffer(GL30.GL_DRAW_FRAMEBUFFER, fbo);
        if (fboTex != dst) {  // ana hedef yeniden oluşturuldu (pencere boyutu)
            GL30.glFramebufferTexture2D(GL30.GL_DRAW_FRAMEBUFFER, GL30.GL_COLOR_ATTACHMENT0, GL11.GL_TEXTURE_2D, dst.glId(), 0);
            fboTex = dst;
            int st = GL30.glCheckFramebufferStatus(GL30.GL_DRAW_FRAMEBUFFER);
            if (st != GL30.GL_FRAMEBUFFER_COMPLETE) {
                restoreState(s);
                shield("FBO eksik, durum 0x" + Integer.toHexString(st));
                return false;
            }
            checks = GpuProfile.CHECKS;
            check = true;
        }
        int q = qFrame * 2;
        if (timer) {
            readTimer();
            GL33.glQueryCounter(queries[q], GL33.GL_TIMESTAMP);
        }
        GL11.glViewport(0, 0, main.width, main.height);
        fullscreenState();
        GL20.glUseProgram(prog);
        GL30.glBindVertexArray(vao);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, srcTex);
        GL33.glBindSampler(0, sampler);
        GL20.glUniform2f(uTexel, 1f / texW, 1f / texH);
        GL20.glUniform1f(uSharp, sharp);
        GL11.glDrawArrays(GL11.GL_TRIANGLES, 0, 3);
        if (timer) {
            GL33.glQueryCounter(queries[q + 1], GL33.GL_TIMESTAMP);
            qPending[qFrame] = true;
            qFrame ^= 1;
        }
        restoreState(s);
        if (check) {
            checks--;
            int err = GpuProfile.error();
            if (err != GL11.GL_NO_ERROR) {
                shield("GL hatasi 0x" + Integer.toHexString(err));
                return false;
            }
        }
        return true;
    }

    private static void shield(String why) {
        disable(why);
        GpuProfile.fallback("Render olcegi", why);
    }

    // Bu turun sorgu çifti iki kare önce yazıldı; hazırsa okunur (bekleme yok), değilse atlanır.
    private static void readTimer() {
        int q = qFrame * 2;
        if (!qPending[qFrame]) return;
        if (GL15.glGetQueryObjecti(queries[q + 1], GL15.GL_QUERY_RESULT_AVAILABLE) == GL11.GL_FALSE) return;
        long t0 = GL33.glGetQueryObjecti64(queries[q], GL15.GL_QUERY_RESULT);
        long t1 = GL33.glGetQueryObjecti64(queries[q + 1], GL15.GL_QUERY_RESULT);
        double ms = (t1 - t0) / 1e6;
        casGpuMs = casGpuMs == 0 ? ms : casGpuMs * 0.95 + ms * 0.05;
        qPending[qFrame] = false;
    }

    private static boolean init() {
        try {
            // Minecraft 3.2 core context açar: 3.3 özellikleri ARB uzantısı olarak aranır (Hi-Z ile aynı yaklaşım).
            GLCapabilities c = GL.getCapabilities();
            if (!c.OpenGL33 && !c.GL_ARB_sampler_objects) return disable("sampler nesnesi destegi yok");
            timer = c.OpenGL33 || c.GL_ARB_timer_query;
            prog = program("cas.vsh", "cas.fsh");
            uTexel = GL20.glGetUniformLocation(prog, "uTexel");
            uSharp = GL20.glGetUniformLocation(prog, "uSharp");
            int prevProg = GL11.glGetInteger(GL20.GL_CURRENT_PROGRAM);
            GL20.glUseProgram(prog);
            GL20.glUniform1i(GL20.glGetUniformLocation(prog, "uSrc"), 0);
            GL20.glUseProgram(prevProg);
            vao = GL30.glGenVertexArrays();
            fbo = GL30.glGenFramebuffers();
            sampler = GL33.glGenSamplers();
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_MIN_FILTER, GL11.GL_LINEAR);
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_MAG_FILTER, GL11.GL_LINEAR);
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_WRAP_S, GL12.GL_CLAMP_TO_EDGE);
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_WRAP_T, GL12.GL_CLAMP_TO_EDGE);
            if (timer) GL15.glGenQueries(queries);
            viewport = MemoryUtil.memAllocInt(4);
            state = 1;
            HybridEngineClient.LOG.info("Render olcegi hazir (dunya olcekli hedef + CAS, GUI %100)");
            return true;
        } catch (Throwable t) {
            return disable(t.toString());
        }
    }

    private static boolean disable(String why) {
        state = -1;
        active = false;
        HybridEngineClient.LOG.warn("Render olcegi kapali: {}", why);
        return false;
    }

    /** GL kurulumu başarısız olduysa true. */
    public static boolean unavailable() {
        return state < 0;
    }

    /** SelfTest: FBO'ya bağlı doku ile ana hedefin şu anki dokusu aynı mı? */
    public static String fboState(RenderTarget main) {
        if (fbo == 0 || !(main.getColorTexture() instanceof GlTexture t)) return "fbo yok";
        int prev = GL11.glGetInteger(GL30.GL_DRAW_FRAMEBUFFER_BINDING);
        GL30.glBindFramebuffer(GL30.GL_DRAW_FRAMEBUFFER, fbo);
        int st = GL30.glCheckFramebufferStatus(GL30.GL_DRAW_FRAMEBUFFER);
        int att = GL30.glGetFramebufferAttachmentParameteri(GL30.GL_DRAW_FRAMEBUFFER, GL30.GL_COLOR_ATTACHMENT0,
                GL30.GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME);
        GL30.glBindFramebuffer(GL30.GL_DRAW_FRAMEBUFFER, prev);
        return "fbo dokusu " + att + " | ana doku " + t.glId() + " | durum 0x" + Integer.toHexString(st);
    }

    /** vs + fs'den program (çıkış "color"); bağlanamazsa istisna. */
    static int program(String vsName, String fsName) throws Exception {
        int p = GL20.glCreateProgram();
        int vs = shader(GL20.GL_VERTEX_SHADER, vsName), fs = shader(GL20.GL_FRAGMENT_SHADER, fsName);
        GL20.glAttachShader(p, vs);
        GL20.glAttachShader(p, fs);
        GL30.glBindFragDataLocation(p, 0, "color");
        GL20.glLinkProgram(p);
        GL20.glDetachShader(p, vs);
        GL20.glDetachShader(p, fs);
        GL20.glDeleteShader(vs);
        GL20.glDeleteShader(fs);
        if (GL20.glGetProgrami(p, GL20.GL_LINK_STATUS) == GL11.GL_FALSE) {
            String log = GL20.glGetProgramInfoLog(p);
            GL20.glDeleteProgram(p);
            throw new IllegalStateException(fsName + " baglanamadi: " + log);
        }
        return p;
    }

    private static int shader(int type, String name) throws Exception {
        String src;
        try (InputStream in = WorldTarget.class.getResourceAsStream("/assets/hybridengine/shaders/" + name)) {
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
}
