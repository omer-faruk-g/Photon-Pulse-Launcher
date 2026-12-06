package com.hybridengine;

import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.FloatBuffer;
import java.nio.IntBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;

import com.mojang.blaze3d.opengl.GlTexture;
import com.mojang.blaze3d.pipeline.RenderTarget;

import net.fabricmc.loader.api.FabricLoader;
import net.minecraft.client.Minecraft;

import org.joml.Matrix4f;
import org.joml.Matrix4fc;
import org.lwjgl.opengl.GL;
import org.lwjgl.opengl.GLCapabilities;
import org.lwjgl.opengl.GL11;
import org.lwjgl.opengl.GL13;
import org.lwjgl.opengl.GL14;
import org.lwjgl.opengl.GL15;
import org.lwjgl.opengl.GL20;
import org.lwjgl.opengl.GL30;
import org.lwjgl.opengl.GL31;
import org.lwjgl.opengl.GL32;
import org.lwjgl.opengl.GL33;
import org.lwjgl.opengl.GL42;
import org.lwjgl.opengl.GL43;
import org.lwjgl.opengl.GL44;
import org.lwjgl.system.MemoryUtil;

/**
 * 6.1 GPU Hi-Z occlusion (Sodium 0.7.x). Akış:
 * <ol>
 * <li>Sodium grafiği gezerken {@link #visit} her geometrili section'ı listeye yazar (ref + ivec4 köken).</li>
 * <li>Opak teren çizilince {@link #afterOpaque}: ana hedef derinliğinden MAX mip zinciri (compute), sonra listedeki
 * her section'ın kutusu test edilir; sonuç bitleri 3'lü halkada, fence ile.</li>
 * <li>Sonraki karelerde fence hazırsa (bekleme yok) bitler okunur; ardışık 2 kez gizli + taze (≤ 4 kare) section
 * çizim listesine girmez ve rebuild'i ertelenir. Gizli bir section görünür olunca Sodium grafiği yeniden gezilir.</li>
 * </ol>
 * Muhafazakâr: yalnızca opak teren derinliği (entity/yarı saydam yok), 16 blok içi asla, kutu kamera hareketi kadar
 * şişirilir, ekran kenarına taşan ya da yakın düzlemi kesen kutu görünür. Tahsis: listeler ve GL nesneleri bir kez.
 * Yalnızca render thread'i; Sodium visit'i başka thread'den çağırırsa Hi-Z o çağrıda devre dışı kalır.
 */
public final class HiZ {
    private HiZ() {}

    private static final int CAP = 1 << 16;          // kare başına en çok section
    private static final int WORDS = CAP / 32;
    private static final int GENS = 8;               // liste kuşakları (readback gecikmesinden çok büyük)
    private static final int SLOTS = 3;              // sonuç tamponu halkası
    private static final int HIDE_STREAK = 2;
    private static final long FRESH_FRAMES = 6;      // sonuç gecikmesi ~2-3 kare; daha eskisi geçersiz
    private static final double NEAR = 16.0;
    private static final long NEW_HIDE_PERIOD_NS = 250_000_000L;
    private static final int SSBO = GL43.GL_SHADER_STORAGE_BUFFER;

    /** true: sonraki opak geçişte Sodium grafiği yeniden gezilir (ayar değişince / öz test). */
    public static boolean regraph;

    /** onInitializeClient'te yazılır (render thread). */
    public static Thread renderThread;

    // ---- Kayıt (Sodium visit) ----
    private static Object collector, level;
    private static int gen, count;
    private static boolean listDirty;
    private static final HiZSection[][] lists = new HiZSection[GENS][CAP];
    private static ByteBuffer stage;  // CAP * 16 B: ivec4 köken
    private static boolean warnedThread;

    // ---- Kare / kamera ----
    private static long frame, lastWorldFrame;
    private static double camX, camY, camZ;
    private static long lastNewHideNs;

    // ---- GL ----
    private static int state;  // 0: kurulmadı, 1: hazır, -1: kapalı
    private static int reduceProg, testProg, listBuf, depthSampler, hizSampler;
    private static int hizTex, hizLevels, srcW, srcH;
    private static final int[] resultBuf = new int[SLOTS], slotGen = new int[SLOTS], slotCount = new int[SLOTS];
    private static final long[] fence = new long[SLOTS], slotFrame = new long[SLOTS];
    private static int nextSlot;
    private static IntBuffer words;
    // Kalıcı eşlemli okuma tamponları (ARB_buffer_storage): sonuç GPU'da kopyalanır, CPU sürücü çağrısı olmadan okur.
    // Profil: glGetBufferSubData NVIDIA'da fence hazır olsa bile render thread'inin ~%20'sini bekliyordu.
    private static boolean persistent;
    private static final int[] readBuf = new int[SLOTS];
    private static final IntBuffer[] mapped = new IntBuffer[SLOTS];
    private static FloatBuffer mat;
    private static final Matrix4f vp = new Matrix4f();
    private static int uFirst, uSrcSize, uDstSize, uVP, uCamI, uCamF, uCount, uScreen, uMaxLod, uPad, uNear2;

    /** Sodium SectionCollector.visit, ChunkRenderList.add yerine. false: bu section bu gezintide çizilmez. */
    public static boolean visit(Object coll, HiZSection s, int ox, int oy, int oz) {
        if (state < 0 || !HybridFlags.hiz) return true;
        if (Thread.currentThread() != renderThread) {
            if (!warnedThread) {
                warnedThread = true;
                HybridEngineClient.LOG.warn("Hi-Z: Sodium section ziyareti render thread disinda; Hi-Z bu cagrilarda devre disi");
            }
            return true;
        }
        if (coll != collector) {  // yeni gezinti: Sodium her gezintide yeni toplayıcı kurar
            collector = coll;
            Object lv = Minecraft.getInstance().level;
            if (lv != level) {  // dünya değişti: eski section referansları bırakılsın
                level = lv;
                for (HiZSection[] l : lists) Arrays.fill(l, null);
            }
            gen++;
            count = 0;
        }
        if (count < CAP) {
            if (stage == null) stage = MemoryUtil.memAlloc(CAP * 16);
            lists[gen & (GENS - 1)][count] = s;
            int b = count << 4;
            stage.putInt(b, ox).putInt(b + 4, oy).putInt(b + 8, oz);
            count++;
            listDirty = true;
        }
        if (!hidden(s, ox, oy, oz)) return true;
        HybridFlags.hizSkipped++;
        return false;
    }

    /** getPendingUpdate: gizli ve daha önce derlenmiş (flags != 0) section'ın rebuild'i görünür olana dek ertelenir. */
    public static int pendingUpdate(int original, HiZSection s, int ox, int oy, int oz, int flags) {
        if (original == 0 || flags == 0 || state < 0 || !HybridFlags.hiz || Thread.currentThread() != renderThread) {
            return original;
        }
        if (!hidden(s, ox, oy, oz)) return original;
        HybridFlags.hizDeferred++;
        return 0;
    }

    private static boolean hidden(HiZSection s, int ox, int oy, int oz) {
        if (s.hybridengine$streak() < HIDE_STREAK || frame - s.hybridengine$testedFrame() > FRESH_FRAMES) return false;
        double dx = Math.max(0, Math.max(ox - camX, camX - (ox + 16)));
        double dy = Math.max(0, Math.max(oy - camY, camY - (oy + 16)));
        double dz = Math.max(0, Math.max(oz - camZ, camZ - (oz + 16)));
        return dx * dx + dy * dy + dz * dz > NEAR * NEAR;
    }

    /**
     * Sodium opak teren grubunu çizdikten hemen sonra (ana hedef bağlı, render thread). true dönerse çağıran
     * Sodium'dan grafiği yeniden gezmesini ister (gizli bir section görünür oldu).
     */
    public static boolean afterOpaque(Matrix4fc proj, Matrix4fc modelView, double x, double y, double z) {
        if (!HybridFlags.hiz || state < 0) return false;
        if (HybridFlags.frame == lastWorldFrame) return false;  // karede bir kez (ek geçişler atlanır)
        lastWorldFrame = HybridFlags.frame;
        if (state == 0 && !init()) return false;
        frame++;
        double moved = Math.sqrt((x - camX) * (x - camX) + (y - camY) * (y - camY) + (z - camZ) * (z - camZ));
        camX = x;
        camY = y;
        camZ = z;
        boolean regraph = poll();
        if (count > 0 && fence[nextSlot] == 0) dispatch(proj, modelView, moved);
        return regraph;
    }

    // Hazır sonuçları uygular (glClientWaitSync zaman aşımı 0: GPU beklenmez).
    private static boolean poll() {
        boolean regraph = false;
        for (int k = 0; k < SLOTS; k++) {
            long f = fence[k];
            if (f == 0) continue;
            int r = GL32.glClientWaitSync(f, 0, 0L);
            if (r != GL32.GL_ALREADY_SIGNALED && r != GL32.GL_CONDITION_SATISFIED) continue;
            GL32.glDeleteSync(f);
            fence[k] = 0;
            if (gen - slotGen[k] >= GENS) continue;  // o kuşağın listesi üzerine yazıldı
            regraph |= apply(k, lists[slotGen[k] & (GENS - 1)], slotCount[k]);
        }
        return regraph;
    }

    private static boolean apply(int k, HiZSection[] list, int n) {
        IntBuffer src;
        if (persistent) {
            src = mapped[k];  // fence geçti: tutarlı eşleme, sürücü çağrısı yok
        } else {
            int prev = GL11.glGetInteger(GL43.GL_SHADER_STORAGE_BUFFER_BINDING);
            GL15.glBindBuffer(SSBO, resultBuf[k]);
            words.clear().limit((n + 31) >>> 5);
            GL15.glGetBufferSubData(SSBO, 0, words);
            GL15.glBindBuffer(SSBO, prev);
            src = words;
        }
        boolean revealed = false, newHidden = false;
        long f = slotFrame[k];
        for (int i = 0; i < n; i++) {
            HiZSection s = list[i];
            if (s == null) continue;
            int st = s.hybridengine$streak();
            if (((src.get(i >>> 5) >>> (i & 31)) & 1) != 0) {
                HybridFlags.hizHidden++;
                if (st == HIDE_STREAK - 1) newHidden = true;
                s.hybridengine$setResult(Math.min(st + 1, 1000), f);
            } else {
                if (st >= HIDE_STREAK) revealed = true;
                s.hybridengine$setResult(0, f);
            }
        }
        if (revealed) return true;  // hemen: çizim listesi yeniden kurulsun
        if (newHidden) {  // kazanç için de yeniden gezinti, ama seyrek (kamera duruyorsa Sodium gezmez)
            long now = System.nanoTime();
            if (now - lastNewHideNs >= NEW_HIDE_PERIOD_NS) {
                lastNewHideNs = now;
                return true;
            }
        }
        return false;
    }

    private static void dispatch(Matrix4fc proj, Matrix4fc modelView, double moved) {
        RenderTarget rt = Minecraft.getInstance().getMainRenderTarget();
        if (!(rt.getDepthTexture() instanceof GlTexture depth)) return;
        int w = rt.width, h = rt.height;

        // Blaze3D/Sodium durumunu koru: program, aktif birim, birim 0 dokusu + sampler'ı, SSBO bağlaması.
        int prevProg = GL11.glGetInteger(GL20.GL_CURRENT_PROGRAM);
        int prevActive = GL11.glGetInteger(GL13.GL_ACTIVE_TEXTURE);
        GL13.glActiveTexture(GL13.GL_TEXTURE0);
        int prevTex = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D);
        int prevSampler = GL11.glGetInteger(GL33.GL_SAMPLER_BINDING);
        int prevSsbo = GL11.glGetInteger(GL43.GL_SHADER_STORAGE_BUFFER_BINDING);
        if (w != srcW || h != srcH) resize(w, h);

        // 1) Hi-Z MAX zinciri
        GL20.glUseProgram(reduceProg);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, depth.glId());
        GL33.glBindSampler(0, depthSampler);
        int sw = w, sh = h;
        for (int l = 0; l < hizLevels; l++) {
            int dw = Math.max(1, (sw + 1) >> 1), dh = Math.max(1, (sh + 1) >> 1);
            GL20.glUniform1i(uFirst, l == 0 ? 1 : 0);
            GL20.glUniform2i(uSrcSize, sw, sh);
            GL20.glUniform2i(uDstSize, dw, dh);
            GL42.glBindImageTexture(0, hizTex, Math.max(0, l - 1), false, 0, GL15.GL_READ_ONLY, GL30.GL_R32F);
            GL42.glBindImageTexture(1, hizTex, l, false, 0, GL15.GL_WRITE_ONLY, GL30.GL_R32F);
            GL43.glDispatchCompute((dw + 7) >> 3, (dh + 7) >> 3, 1);
            GL42.glMemoryBarrier(GL42.GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL42.GL_TEXTURE_FETCH_BARRIER_BIT);
            sw = dw;
            sh = dh;
        }

        // 2) Section listesi (yalnızca değiştiyse) + sonuç tamponunu sıfırla
        GL15.glBindBuffer(SSBO, listBuf);
        if (listDirty) {
            stage.position(0).limit(count << 4);
            GL15.glBufferSubData(SSBO, 0, stage);
            stage.clear();
            listDirty = false;
        }
        int k = nextSlot;
        GL15.glBindBuffer(SSBO, resultBuf[k]);
        GL43.glClearBufferSubData(SSBO, GL30.GL_R32UI, 0, (long) ((count + 31) >>> 5) * 4, GL30.GL_RED_INTEGER,
                GL11.GL_UNSIGNED_INT, (ByteBuffer) null);
        GL30.glBindBufferBase(SSBO, 0, listBuf);
        GL30.glBindBufferBase(SSBO, 1, resultBuf[k]);

        // 3) Test
        GL20.glUseProgram(testProg);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, hizTex);
        GL33.glBindSampler(0, hizSampler);
        vp.set(proj).mul(modelView).get(mat);
        GL20.glUniformMatrix4fv(uVP, false, mat);
        int ix = (int) Math.floor(camX), iy = (int) Math.floor(camY), iz = (int) Math.floor(camZ);
        GL20.glUniform3i(uCamI, ix, iy, iz);
        GL20.glUniform3f(uCamF, (float) (camX - ix), (float) (camY - iy), (float) (camZ - iz));
        GL20.glUniform1i(uCount, count);
        GL20.glUniform2f(uScreen, w, h);
        GL20.glUniform1i(uMaxLod, hizLevels - 1);
        GL20.glUniform1f(uPad, (float) Math.min(4.0, 0.5 + 3.0 * moved));
        GL20.glUniform1f(uNear2, (float) (NEAR * NEAR));
        GL43.glDispatchCompute((count + 63) >>> 6, 1, 1);
        GL42.glMemoryBarrier(GL42.GL_BUFFER_UPDATE_BARRIER_BIT);
        if (persistent) {
            int pr = GL11.glGetInteger(GL31.GL_COPY_READ_BUFFER), pw = GL11.glGetInteger(GL31.GL_COPY_WRITE_BUFFER);
            GL15.glBindBuffer(GL31.GL_COPY_READ_BUFFER, resultBuf[k]);
            GL15.glBindBuffer(GL31.GL_COPY_WRITE_BUFFER, readBuf[k]);
            GL31.glCopyBufferSubData(GL31.GL_COPY_READ_BUFFER, GL31.GL_COPY_WRITE_BUFFER, 0, 0, (long) ((count + 31) >>> 5) * 4);
            GL15.glBindBuffer(GL31.GL_COPY_READ_BUFFER, pr);
            GL15.glBindBuffer(GL31.GL_COPY_WRITE_BUFFER, pw);
            GL42.glMemoryBarrier(GL44.GL_CLIENT_MAPPED_BUFFER_BARRIER_BIT);
        }
        fence[k] = GL32.glFenceSync(GL32.GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        slotGen[k] = gen;
        slotCount[k] = count;
        slotFrame[k] = frame;
        nextSlot = (k + 1) % SLOTS;
        HybridFlags.hizTested += count;

        // 4) Durumu geri yükle
        GL33.glBindSampler(0, prevSampler);
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, prevTex);
        GL15.glBindBuffer(SSBO, prevSsbo);
        GL13.glActiveTexture(prevActive);
        GL20.glUseProgram(prevProg);
    }

    // Pencere boyutu değişince (seyrek): R32F mip zinciri, seviye 0 = yarım çözünürlük. Birim 0 aktifken çağrılır.
    private static void resize(int w, int h) {
        if (hizTex != 0) GL11.glDeleteTextures(hizTex);
        srcW = w;
        srcH = h;
        int hw = Math.max(1, (w + 1) >> 1), hh = Math.max(1, (h + 1) >> 1);
        hizLevels = 32 - Integer.numberOfLeadingZeros(Math.max(hw, hh));
        hizTex = GL11.glGenTextures();
        GL11.glBindTexture(GL11.GL_TEXTURE_2D, hizTex);
        GL42.glTexStorage2D(GL11.GL_TEXTURE_2D, hizLevels, GL30.GL_R32F, hw, hh);
    }

    private static boolean init() {
        try {
            if (FabricLoader.getInstance().isModLoaded("iris")) return disable("Iris yuklu (shader paketi derinligi farkli)");
            // Minecraft 3.2 core bağlam ister; NVIDIA tam 3.2 verir ama compute vb. ARB uzantısı olarak sunulur
            // (LWJGL çekirdek ve ARB işlevleri için aynı adresi yükler). GLSL 430 derlenmezse aşağıda kapanır.
            GLCapabilities c = GL.getCapabilities();
            boolean ok = c.OpenGL43 || (c.GL_ARB_compute_shader && c.GL_ARB_shader_storage_buffer_object
                    && c.GL_ARB_shader_image_load_store && c.GL_ARB_texture_storage && c.GL_ARB_clear_buffer_object
                    && (c.OpenGL33 || c.GL_ARB_sampler_objects));
            if (!ok) return disable("compute / SSBO / image load-store destegi yok (GL 4.3 ya da ARB uzantilari)");
            reduceProg = program("hiz_reduce.comp");
            testProg = program("hiz_test.comp");
            uFirst = GL20.glGetUniformLocation(reduceProg, "uFirst");
            uSrcSize = GL20.glGetUniformLocation(reduceProg, "uSrcSize");
            uDstSize = GL20.glGetUniformLocation(reduceProg, "uDstSize");
            uVP = GL20.glGetUniformLocation(testProg, "uVP");
            uCamI = GL20.glGetUniformLocation(testProg, "uCamI");
            uCamF = GL20.glGetUniformLocation(testProg, "uCamF");
            uCount = GL20.glGetUniformLocation(testProg, "uCount");
            uScreen = GL20.glGetUniformLocation(testProg, "uScreen");
            uMaxLod = GL20.glGetUniformLocation(testProg, "uMaxLod");
            uPad = GL20.glGetUniformLocation(testProg, "uPad");
            uNear2 = GL20.glGetUniformLocation(testProg, "uNear2");

            int prevSsbo = GL11.glGetInteger(GL43.GL_SHADER_STORAGE_BUFFER_BINDING);
            listBuf = GL15.glGenBuffers();
            GL15.glBindBuffer(SSBO, listBuf);
            GL15.glBufferData(SSBO, (long) CAP * 16, GL15.GL_DYNAMIC_DRAW);
            for (int k = 0; k < SLOTS; k++) {
                resultBuf[k] = GL15.glGenBuffers();
                GL15.glBindBuffer(SSBO, resultBuf[k]);
                GL15.glBufferData(SSBO, (long) WORDS * 4, GL15.GL_DYNAMIC_READ);
            }
            GL15.glBindBuffer(SSBO, prevSsbo);

            persistent = c.OpenGL44 || c.GL_ARB_buffer_storage;
            if (persistent) {
                int pw = GL11.glGetInteger(GL31.GL_COPY_WRITE_BUFFER);
                int flags = GL30.GL_MAP_READ_BIT | GL44.GL_MAP_PERSISTENT_BIT | GL44.GL_MAP_COHERENT_BIT;
                for (int k = 0; k < SLOTS; k++) {
                    readBuf[k] = GL15.glGenBuffers();
                    GL15.glBindBuffer(GL31.GL_COPY_WRITE_BUFFER, readBuf[k]);
                    GL44.glBufferStorage(GL31.GL_COPY_WRITE_BUFFER, (long) WORDS * 4, flags | GL44.GL_CLIENT_STORAGE_BIT);
                    ByteBuffer b = GL30.glMapBufferRange(GL31.GL_COPY_WRITE_BUFFER, 0, (long) WORDS * 4, flags);
                    if (b == null) throw new IllegalStateException("kalici esleme basarisiz");
                    mapped[k] = b.order(java.nio.ByteOrder.nativeOrder()).asIntBuffer();
                }
                GL15.glBindBuffer(GL31.GL_COPY_WRITE_BUFFER, pw);
            }

            depthSampler = GL33.glGenSamplers();
            GL33.glSamplerParameteri(depthSampler, GL11.GL_TEXTURE_MIN_FILTER, GL11.GL_NEAREST);
            GL33.glSamplerParameteri(depthSampler, GL11.GL_TEXTURE_MAG_FILTER, GL11.GL_NEAREST);
            GL33.glSamplerParameteri(depthSampler, GL14.GL_TEXTURE_COMPARE_MODE, GL11.GL_NONE);
            hizSampler = GL33.glGenSamplers();
            GL33.glSamplerParameteri(hizSampler, GL11.GL_TEXTURE_MIN_FILTER, GL11.GL_NEAREST_MIPMAP_NEAREST);
            GL33.glSamplerParameteri(hizSampler, GL11.GL_TEXTURE_MAG_FILTER, GL11.GL_NEAREST);

            words = MemoryUtil.memAllocInt(WORDS);
            mat = MemoryUtil.memAllocFloat(16);
            if (stage == null) stage = MemoryUtil.memAlloc(CAP * 16);
            state = 1;
            HybridEngineClient.LOG.info("Hi-Z hazir: compute ({}), en cok {} section/kare, 2 ardisik gizli sonucta eleme",
                    c.OpenGL43 ? "GL 4.3" : "ARB uzantilari", CAP);
            return true;
        } catch (Throwable t) {
            return disable(t.toString());
        }
    }

    private static boolean disable(String why) {
        state = -1;
        HybridEngineClient.LOG.warn("Hi-Z kapali: {}", why);
        return false;
    }

    private static int program(String name) throws Exception {
        String src;
        try (InputStream in = HiZ.class.getResourceAsStream("/assets/hybridengine/shaders/" + name)) {
            if (in == null) throw new IllegalStateException(name + " bulunamadi");
            src = new String(in.readAllBytes(), StandardCharsets.UTF_8);
        }
        int sh = GL20.glCreateShader(GL43.GL_COMPUTE_SHADER);
        GL20.glShaderSource(sh, src);
        GL20.glCompileShader(sh);
        if (GL20.glGetShaderi(sh, GL20.GL_COMPILE_STATUS) == GL11.GL_FALSE) {
            String log = GL20.glGetShaderInfoLog(sh);
            GL20.glDeleteShader(sh);
            throw new IllegalStateException(name + " derlenemedi: " + log);
        }
        int p = GL20.glCreateProgram();
        GL20.glAttachShader(p, sh);
        GL20.glLinkProgram(p);
        GL20.glDetachShader(p, sh);
        GL20.glDeleteShader(sh);
        if (GL20.glGetProgrami(p, GL20.GL_LINK_STATUS) == GL11.GL_FALSE) {
            throw new IllegalStateException(name + " baglanamadi: " + GL20.glGetProgramInfoLog(p));
        }
        return p;
    }
}
