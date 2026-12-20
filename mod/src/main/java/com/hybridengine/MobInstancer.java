package com.hybridengine;

import java.io.InputStream;
import java.nio.FloatBuffer;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.WeakHashMap;

import com.hybridengine.mixin.GlBufferAccessor;
import com.hybridengine.mixin.ModelPartAccessor;
import com.mojang.blaze3d.buffers.GpuBufferSlice;
import com.mojang.blaze3d.opengl.GlTexture;
import com.mojang.blaze3d.pipeline.RenderTarget;
import com.mojang.blaze3d.systems.RenderSystem;
import com.mojang.blaze3d.vertex.PoseStack;

import net.minecraft.client.Minecraft;
import net.minecraft.client.model.Model;
import net.minecraft.client.model.geom.ModelPart;
import net.minecraft.client.renderer.RenderType;
import net.minecraft.client.renderer.texture.AbstractTexture;
import net.minecraft.client.renderer.texture.OverlayTexture;
import net.minecraft.resources.ResourceLocation;

import org.joml.Matrix4f;
import org.joml.Vector3f;
import org.lwjgl.opengl.GL;
import org.lwjgl.opengl.GL11;
import org.lwjgl.opengl.GL13;
import org.lwjgl.opengl.GL15;
import org.lwjgl.opengl.GL20;
import org.lwjgl.opengl.GL30;
import org.lwjgl.opengl.GL31;
import org.lwjgl.opengl.GL33;
import org.lwjgl.system.MemoryStack;
import org.lwjgl.system.MemoryUtil;

/**
 * 7.8 mob instancing. Vanilla her mobun gövde modelini her karede CPU'da çizer: model ağacındaki her küpün her köşesi
 * PoseStack matrisiyle dönüştürülüp tampona yazılır (bir zombi ~300 köşe; yüzlerce mobda karenin büyük CPU işi).
 * Burada gövde modeli bir kez, model türü başına GPU'ya pişirilir (köşe başına parça numarasıyla). Her karede mob
 * başına yalnızca parça matrisleri (vanilla setupAnim + translateAndRotate ile birebir aynı hesap, köşe yok) bir doku
 * tamponuna yazılır; aynı model + dokudaki bütün moblar TEK glDrawArraysInstanced ile çizilir.
 * <p>
 * Yalnızca gövde geçişi: zırh, eldeki eşya, göz/meslek katmanları, isim etiketi, gölge, alev vanilla yolda kalır.
 * Katmanlar aynı geometriyi tam vanilla derinliğiyle yeniden çizebildiğinden instanced gövde çok küçük bir polygon
 * offset ile geriye itilir (katman her zaman üstte kalır, titreşme olmaz). Vanilla yola dönen durumlar: oyuncular,
 * görünmez / parlayan (outline) / hasar kırmızısı ya da beyaz yanıp sönen (overlay) / renk tonlu moblar, standart
 * entity_cutout(_no_cull) / entity_solid dışı render tipi, GUI'deki varlık çizimleri, gölgelendirici paketi ya da model
 * değiştiren modlar (Iris, Oculus, OptiFabric, EMF/ETF, Figura). Çizim LevelRenderer.renderEntities sonunda; bir GL hatası
 * görülürse özellik kendini kapatır ve vanilla'ya döner. Render thread'i.
 */
public final class MobInstancer {
    private MobInstancer() {}

    private static final int VFLOATS = 9;      // pos(3) uv(2) normal(3) parça(1)
    private static final int IFLOATS = 4;      // texel tabanı, blok ışığı, gök ışığı, dolgu
    private static final int MAT_FLOATS = 12;  // 3 satır x vec4 (mat3x4)
    private static final int FLAG_CULL = 1, FLAG_CUTOUT = 2;

    private static int state;  // 0 kurulmadı, 1 hazır, -1 kapalı
    private static boolean blocked;
    private static int prog, vao, meshVbo, instVbo, matBuf, matTex, fbo, sampler;
    private static int uModelView, uCutout;
    private static GlTexture fboColor, fboDepth;
    private static int checks;
    public static String status = "kurulmadi";
    /** Render thread: LevelRenderer.renderEntities içindeyiz (GUI'deki varlık çizimleri hariç tutulur). */
    public static boolean inWorld;
    public static int lastFrameInstances, lastFrameDraws;
    /**
     * Az mobda (önceki karede {@link #MIN_CANDIDATES} altı uygun gövde) instancing'in sabit maliyeti (GL durum kaydı,
     * tampon yüklemesi) kazancı aşar: o karede vanilla yol. FPS kapısının mobsuz sahnesinde ek iş sıfır kalır.
     */
    public static final int MIN_CANDIDATES = 8;
    private static int candidates, lastCandidates;
    public static long totalInstances;

    // ---- pişmiş modeller
    private static final class Mesh {
        final int id, first, count, parts;
        Mesh(int id, int first, int count, int parts) {
            this.id = id;
            this.first = first;
            this.count = count;
            this.parts = parts;
        }
    }

    private static final Map<ModelPart, Mesh> meshes = new WeakHashMap<>();
    private static float[] meshData = new float[VFLOATS * 4096];
    private static int meshFloats, nextMeshId;
    private static boolean meshDirty;
    private static final int MESH_LIMIT = 4 << 20;  // float; aşılırsa (çok kaynak paketi yeniden yüklemesi) baştan pişir

    // ---- kare verisi
    private static final class Group {
        Mesh mesh;
        int tex, flags, n;
        float[] inst = new float[IFLOATS * 64];
    }

    private static final Map<Long, Group> groups = new HashMap<>();
    private static final List<Group> active = new ArrayList<>();
    private static float[] mats = new float[MAT_FLOATS * 1024];
    private static int matFloats;
    private static int walkIndex;
    private static final Matrix4f ZERO = new Matrix4f().zero();

    /**
     * LivingEntityRenderer.render içinde model.renderToBuffer yerine. true: örnek kaydedildi, vanilla gövde çizimi
     * yapılmamalı. setupAnim çağrılmış, poz yığını vanilla ile aynı durumda.
     */
    public static boolean capture(Model model, PoseStack pose, RenderType type, ResourceLocation texture, int light, int overlay,
                                  int color, Object buffers) {
        if (!HybridFlags.mobInstancing || !inWorld || state < 0 || blocked) return false;
        if (color != -1 || overlay != OverlayTexture.NO_OVERLAY || texture == null) return false;
        Minecraft mc = Minecraft.getInstance();
        if (buffers != mc.renderBuffers().bufferSource()) return false;  // outline / kırılma kaynağı
        int flags;
        if (type == RenderType.entityCutoutNoCull(texture)) flags = FLAG_CUTOUT;
        else if (type == RenderType.entityCutout(texture)) flags = FLAG_CUTOUT | FLAG_CULL;
        else if (type == RenderType.entitySolid(texture)) flags = FLAG_CULL;
        else return false;
        candidates++;
        if (lastCandidates < MIN_CANDIDATES) return false;
        if (state == 0 && !init()) return false;
        AbstractTexture at = mc.getTextureManager().getTexture(texture);
        if (!(at.getTexture() instanceof GlTexture gt)) return false;
        ModelPart root = model.root();
        Mesh mesh = meshes.get(root);
        if (mesh == null) mesh = bake(root);
        if (mesh == null || mesh.count == 0) return false;

        // Parça matrisleri: ModelPart.render ile aynı gezinti (görünmez dal = sıfır matris, köşeler tek noktaya çöker).
        int base = matFloats;
        int need = base + mesh.parts * MAT_FLOATS;
        if (need > mats.length) mats = Arrays.copyOf(mats, Math.max(need, mats.length * 2));
        pose.pushPose();
        walkIndex = 0;
        walk(pose, root, true, base);
        pose.popPose();
        if (walkIndex != mesh.parts) {  // model ağacı pişirmeden sonra değişti: yeniden pişir, bu kare vanilla
            meshes.remove(root);
            return false;
        }
        matFloats = need;

        long key = ((long) mesh.id << 34) | ((long) gt.glId() << 2) | flags;
        Group g = groups.get(key);
        if (g == null) {
            g = new Group();
            groups.put(key, g);
        }
        if (g.n == 0) {
            g.mesh = mesh;
            g.tex = gt.glId();
            g.flags = flags;
            active.add(g);
        }
        int i = g.n * IFLOATS;
        if (i + IFLOATS > g.inst.length) g.inst = Arrays.copyOf(g.inst, g.inst.length * 2);
        g.inst[i] = base / 4f;  // texel (vec4) tabanı
        g.inst[i + 1] = light & 0xFFFF;
        g.inst[i + 2] = light >>> 16;
        g.inst[i + 3] = 0f;
        g.n++;
        return true;
    }

    private static void walk(PoseStack ps, ModelPart part, boolean visible, int base) {
        ModelPartAccessor a = (ModelPartAccessor) (Object) part;
        boolean vis = visible && part.visible && (!a.hybridengine$cubes().isEmpty() || !a.hybridengine$children().isEmpty());
        int idx = walkIndex++;
        if (vis) {
            ps.pushPose();
            part.translateAndRotate(ps);
            putMat(base + idx * MAT_FLOATS, part.skipDraw ? ZERO : ps.last().pose());
        } else {
            putMat(base + idx * MAT_FLOATS, ZERO);
        }
        for (ModelPart c : a.hybridengine$children().values()) walk(ps, c, vis, base);
        if (vis) ps.popPose();
    }

    private static void putMat(int o, Matrix4f m) {
        float[] d = mats;
        d[o] = m.m00(); d[o + 1] = m.m10(); d[o + 2] = m.m20(); d[o + 3] = m.m30();
        d[o + 4] = m.m01(); d[o + 5] = m.m11(); d[o + 6] = m.m21(); d[o + 7] = m.m31();
        d[o + 8] = m.m02(); d[o + 9] = m.m12(); d[o + 10] = m.m22(); d[o + 11] = m.m32();
    }

    /** Model ağacını parça numaralı üçgenlere pişirir (DFS sırası walk ile aynı). */
    private static Mesh bake(ModelPart root) {
        if (meshFloats > MESH_LIMIT) {
            meshes.clear();
            meshFloats = 0;
        }
        int first = meshFloats / VFLOATS;
        int[] counter = {0};
        bakePart(root, counter);
        int count = meshFloats / VFLOATS - first;
        Mesh m = new Mesh(nextMeshId++, first, count, counter[0]);
        meshes.put(root, m);
        meshDirty = true;
        return m;
    }

    private static void bakePart(ModelPart part, int[] counter) {
        ModelPartAccessor a = (ModelPartAccessor) (Object) part;
        int idx = counter[0]++;
        for (ModelPart.Cube cube : a.hybridengine$cubes()) {
            for (ModelPart.Polygon poly : cube.polygons) {
                ModelPart.Vertex[] v = poly.vertices();
                if (v.length != 4) continue;
                Vector3f n = poly.normal();
                int[] order = {0, 1, 2, 0, 2, 3};
                for (int o : order) {
                    if (meshFloats + VFLOATS > meshData.length) meshData = Arrays.copyOf(meshData, meshData.length * 2);
                    float[] d = meshData;
                    int p = meshFloats;
                    d[p] = v[o].pos().x() / 16f;
                    d[p + 1] = v[o].pos().y() / 16f;
                    d[p + 2] = v[o].pos().z() / 16f;
                    d[p + 3] = v[o].u();
                    d[p + 4] = v[o].v();
                    d[p + 5] = n.x();
                    d[p + 6] = n.y();
                    d[p + 7] = n.z();
                    d[p + 8] = idx;
                    meshFloats += VFLOATS;
                }
            }
        }
        for (ModelPart c : a.hybridengine$children().values()) bakePart(c, counter);
    }

    // Varlık geçişinin render thread süresi (çıkarım + çizim kaydı + instanced çizim): EMA, 10 sn'de bir günlüğe.
    public static double passMs;
    private static long nextLogNs;

    public static void entityPass(long ns, int entities) {
        double ms = ns / 1e6;
        passMs = passMs == 0 ? ms : passMs * 0.95 + ms * 0.05;
        long now = System.nanoTime();
        if (now >= nextLogNs && entities > 0) {
            nextLogNs = now + 10_000_000_000L;
            HybridEngineClient.LOG.info("7.8 varlik gecisi {} ms ({} varlik) | mob instancing {} ({} ornek, {} cizim) | paralel hazirlik {} ({} hazir, {} geri donus)",
                    String.format("%.2f", passMs), entities, HybridFlags.mobInstancing ? status : "kapali", lastFrameInstances, lastFrameDraws,
                    ParallelExtract.enabled ? ParallelExtract.status : "kapali", ParallelExtract.prepared, ParallelExtract.fallbacks);
        }
    }

    /** LevelRenderer.renderEntities sonu: bu karenin örnekleri çizilir. */
    public static void flush() {
        lastCandidates = candidates;
        candidates = 0;
        int total = 0;
        for (Group g : active) total += g.n;
        lastFrameInstances = total;
        lastFrameDraws = active.size();
        if (total == 0) {
            clear();
            return;
        }
        try {
            draw();
            totalInstances += total;
        } catch (Throwable t) {
            disable(t.toString());
        }
        clear();
    }

    private static void clear() {
        for (Group g : active) g.n = 0;
        active.clear();
        matFloats = 0;
        if (groups.size() > 512) groups.clear();
    }

    private static void draw() {
        Minecraft mc = Minecraft.getInstance();
        RenderTarget target = mc.getMainRenderTarget();
        if (!(target.getColorTexture() instanceof GlTexture color) || !(target.getDepthTexture() instanceof GlTexture depth)) return;
        GpuBufferSlice proj = RenderSystem.getProjectionMatrixBuffer(), fog = RenderSystem.getShaderFog(), lights = RenderSystem.getShaderLights();
        if (proj == null || fog == null || lights == null) return;
        GlTexture lightmap = mc.gameRenderer.lightTexture().getTextureView().texture() instanceof GlTexture g2 ? g2 : null;
        if (lightmap == null) return;

        int prevFb = GL11.glGetInteger(GL30.GL_DRAW_FRAMEBUFFER_BINDING);
        int prevProg = GL11.glGetInteger(GL20.GL_CURRENT_PROGRAM);
        int prevVao = GL11.glGetInteger(GL30.GL_VERTEX_ARRAY_BINDING);
        int prevArray = GL11.glGetInteger(GL15.GL_ARRAY_BUFFER_BINDING);
        int prevActive = GL11.glGetInteger(GL13.GL_ACTIVE_TEXTURE);
        int[] prevTex = new int[4], prevSmp = new int[4];
        int prevBufTex;
        for (int u = 0; u < 3; u++) {
            GL13.glActiveTexture(GL13.GL_TEXTURE0 + u);
            prevTex[u] = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D);
            prevSmp[u] = GL11.glGetInteger(GL33.GL_SAMPLER_BINDING);
        }
        GL13.glActiveTexture(GL13.GL_TEXTURE3);
        prevBufTex = GL11.glGetInteger(GL31.GL_TEXTURE_BINDING_BUFFER);
        int[] vp = new int[4];
        GL11.glGetIntegerv(GL11.GL_VIEWPORT, vp);
        boolean depthTest = GL11.glIsEnabled(GL11.GL_DEPTH_TEST), blend = GL11.glIsEnabled(GL11.GL_BLEND);
        boolean cull = GL11.glIsEnabled(GL11.GL_CULL_FACE), scissor = GL11.glIsEnabled(GL11.GL_SCISSOR_TEST);
        boolean polyOff = GL11.glIsEnabled(GL11.GL_POLYGON_OFFSET_FILL);
        float offFactor = GL11.glGetFloat(GL11.GL_POLYGON_OFFSET_FACTOR), offUnits = GL11.glGetFloat(GL11.GL_POLYGON_OFFSET_UNITS);
        int depthFunc = GL11.glGetInteger(GL11.GL_DEPTH_FUNC);
        boolean depthMask = GL11.glGetBoolean(GL11.GL_DEPTH_WRITEMASK);
        int cullMode = GL11.glGetInteger(GL11.GL_CULL_FACE_MODE);
        boolean check = checks > 0;
        if (check) GpuProfile.drainErrors();

        try {
            GL30.glBindFramebuffer(GL30.GL_DRAW_FRAMEBUFFER, fbo);
            if (fboColor != color || fboDepth != depth) {
                GL30.glFramebufferTexture2D(GL30.GL_DRAW_FRAMEBUFFER, GL30.GL_COLOR_ATTACHMENT0, GL11.GL_TEXTURE_2D, color.glId(), 0);
                GL30.glFramebufferTexture2D(GL30.GL_DRAW_FRAMEBUFFER, GL30.GL_DEPTH_ATTACHMENT, GL11.GL_TEXTURE_2D, depth.glId(), 0);
                int fst = GL30.glCheckFramebufferStatus(GL30.GL_DRAW_FRAMEBUFFER);
                if (fst != GL30.GL_FRAMEBUFFER_COMPLETE) throw new IllegalStateException("FBO 0x" + Integer.toHexString(fst));
                fboColor = color;
                fboDepth = depth;
                checks = GpuProfile.CHECKS;
                check = true;
            }
            GL11.glViewport(0, 0, target.width, target.height);
            GL11.glEnable(GL11.GL_DEPTH_TEST);
            GL11.glDepthFunc(GL11.GL_LEQUAL);
            GL11.glDepthMask(true);
            GL11.glDisable(GL11.GL_BLEND);
            GL11.glCullFace(GL11.GL_BACK);
            GL11.glDisable(GL11.GL_SCISSOR_TEST);
            // Katmanlar (meslek, göz, giysi) aynı geometriyi vanilla derinliğiyle LEQUAL çizer: gövde azıcık geride.
            GL11.glEnable(GL11.GL_POLYGON_OFFSET_FILL);
            GL11.glPolygonOffset(1f, 2f);
            GL20.glUseProgram(prog);
            try (MemoryStack s = MemoryStack.stackPush()) {
                GL20.glUniformMatrix4fv(uModelView, false, RenderSystem.getModelViewMatrix().get(s.mallocFloat(16)));
            }
            bindUbo(0, proj);
            bindUbo(1, lights);
            bindUbo(2, fog);
            GL13.glActiveTexture(GL13.GL_TEXTURE2);
            GL11.glBindTexture(GL11.GL_TEXTURE_2D, lightmap.glId());
            GL33.glBindSampler(2, sampler);
            GL13.glActiveTexture(GL13.GL_TEXTURE0);
            GL33.glBindSampler(0, sampler);

            // Matrisler -> doku tamponu
            GL15.glBindBuffer(GL31.GL_TEXTURE_BUFFER, matBuf);
            GL15.glBufferData(GL31.GL_TEXTURE_BUFFER, (long) matFloats * 4, GL15.GL_STREAM_DRAW);
            FloatBuffer mb = MemoryUtil.memAllocFloat(matFloats);
            try {
                mb.put(mats, 0, matFloats).flip();
                GL15.glBufferSubData(GL31.GL_TEXTURE_BUFFER, 0, mb);
            } finally {
                MemoryUtil.memFree(mb);
            }
            GL15.glBindBuffer(GL31.GL_TEXTURE_BUFFER, 0);
            GL13.glActiveTexture(GL13.GL_TEXTURE3);
            GL11.glBindTexture(GL31.GL_TEXTURE_BUFFER, matTex);
            GL13.glActiveTexture(GL13.GL_TEXTURE0);

            GL30.glBindVertexArray(vao);
            if (meshDirty) {
                GL15.glBindBuffer(GL15.GL_ARRAY_BUFFER, meshVbo);
                FloatBuffer fb = MemoryUtil.memAllocFloat(meshFloats);
                try {
                    fb.put(meshData, 0, meshFloats).flip();
                    GL15.glBufferData(GL15.GL_ARRAY_BUFFER, fb, GL15.GL_STATIC_DRAW);
                } finally {
                    MemoryUtil.memFree(fb);
                }
                meshDirty = false;
            }
            GL15.glBindBuffer(GL15.GL_ARRAY_BUFFER, instVbo);
            int total = 0;
            for (Group g : active) total += g.n;
            GL15.glBufferData(GL15.GL_ARRAY_BUFFER, (long) total * IFLOATS * 4, GL15.GL_STREAM_DRAW);
            long off = 0;
            int lastTex = -1, lastFlags = -1;
            for (Group g : active) {
                FloatBuffer fb = MemoryUtil.memAllocFloat(g.n * IFLOATS);
                try {
                    fb.put(g.inst, 0, g.n * IFLOATS).flip();
                    GL15.glBufferSubData(GL15.GL_ARRAY_BUFFER, off, fb);
                } finally {
                    MemoryUtil.memFree(fb);
                }
                GL20.glVertexAttribPointer(4, 4, GL11.GL_FLOAT, false, IFLOATS * 4, off);
                if (g.tex != lastTex) {
                    GL11.glBindTexture(GL11.GL_TEXTURE_2D, g.tex);
                    lastTex = g.tex;
                }
                if (g.flags != lastFlags) {
                    set(GL11.GL_CULL_FACE, (g.flags & FLAG_CULL) != 0);
                    GL20.glUniform1f(uCutout, (g.flags & FLAG_CUTOUT) != 0 ? 0.1f : -1f);
                    lastFlags = g.flags;
                }
                GL31.glDrawArraysInstanced(GL11.GL_TRIANGLES, g.mesh.first, g.mesh.count, g.n);
                off += (long) g.n * IFLOATS * 4;
            }
        } finally {
            GL30.glBindVertexArray(prevVao);
            GL15.glBindBuffer(GL15.GL_ARRAY_BUFFER, prevArray);
            GL13.glActiveTexture(GL13.GL_TEXTURE3);
            GL11.glBindTexture(GL31.GL_TEXTURE_BUFFER, prevBufTex);
            for (int u = 2; u >= 0; u--) {
                GL13.glActiveTexture(GL13.GL_TEXTURE0 + u);
                GL11.glBindTexture(GL11.GL_TEXTURE_2D, prevTex[u]);
                GL33.glBindSampler(u, prevSmp[u]);
            }
            GL13.glActiveTexture(prevActive);
            GL20.glUseProgram(prevProg);
            GL11.glViewport(vp[0], vp[1], vp[2], vp[3]);
            GL11.glDepthFunc(depthFunc);
            GL11.glDepthMask(depthMask);
            GL11.glCullFace(cullMode);
            GL11.glPolygonOffset(offFactor, offUnits);
            set(GL11.GL_DEPTH_TEST, depthTest);
            set(GL11.GL_BLEND, blend);
            set(GL11.GL_CULL_FACE, cull);
            set(GL11.GL_SCISSOR_TEST, scissor);
            set(GL11.GL_POLYGON_OFFSET_FILL, polyOff);
            GL30.glBindFramebuffer(GL30.GL_DRAW_FRAMEBUFFER, prevFb);
        }
        if (check) {
            checks--;
            int err = GpuProfile.error();
            if (err != GL11.GL_NO_ERROR) disable("GL hatasi 0x" + Integer.toHexString(err));
        }
    }

    private static void set(int cap, boolean on) {
        if (on) GL11.glEnable(cap);
        else GL11.glDisable(cap);
    }

    private static void bindUbo(int index, GpuBufferSlice s) {
        int handle = ((GlBufferAccessor) (Object) s.buffer()).hybridengine$handle();
        GL30.glBindBufferRange(GL31.GL_UNIFORM_BUFFER, 12 + index, handle, s.offset(), s.length());
    }

    private static boolean init() {
        try {
            var caps = GL.getCapabilities();
            if (!caps.OpenGL31) return disable("OpenGL 3.1 yok (instanced cizim + doku tamponu)");
            net.fabricmc.loader.api.FabricLoader l = net.fabricmc.loader.api.FabricLoader.getInstance();
            for (String id : new String[] {"iris", "oculus", "optifabric", "entity_model_features", "entity_texture_features", "figura"}) {
                if (l.isModLoaded(id)) {
                    blocked = true;
                    status = "kapali (" + id + " yuklu: model/golgelendirici degistiriyor)";
                    HybridEngineClient.LOG.info("Mob instancing: {}", status);
                    return false;
                }
            }
            prog = GL20.glCreateProgram();
            int vs = shader(GL20.GL_VERTEX_SHADER, "mob_instanced.vsh"), fs = shader(GL20.GL_FRAGMENT_SHADER, "mob_instanced.fsh");
            GL20.glAttachShader(prog, vs);
            GL20.glAttachShader(prog, fs);
            GL20.glBindAttribLocation(prog, 0, "Position");
            GL20.glBindAttribLocation(prog, 1, "UV0");
            GL20.glBindAttribLocation(prog, 2, "Normal");
            GL20.glBindAttribLocation(prog, 3, "Part");
            GL20.glBindAttribLocation(prog, 4, "iMeta");
            GL30.glBindFragDataLocation(prog, 0, "fragColor");
            GL20.glLinkProgram(prog);
            GL20.glDeleteShader(vs);
            GL20.glDeleteShader(fs);
            if (GL20.glGetProgrami(prog, GL20.GL_LINK_STATUS) == GL11.GL_FALSE)
                return disable("program baglanamadi: " + GL20.glGetProgramInfoLog(prog));
            uModelView = GL20.glGetUniformLocation(prog, "uModelView");
            uCutout = GL20.glGetUniformLocation(prog, "uCutout");
            String[] blocks = {"Projection", "Lighting", "Fog"};
            for (int i = 0; i < blocks.length; i++) {
                int bi = GL31.glGetUniformBlockIndex(prog, blocks[i]);
                if (bi == GL31.GL_INVALID_INDEX) return disable(blocks[i] + " blogu yok");
                GL31.glUniformBlockBinding(prog, bi, 12 + i);
            }
            int prevProg = GL11.glGetInteger(GL20.GL_CURRENT_PROGRAM);
            GL20.glUseProgram(prog);
            GL20.glUniform1i(GL20.glGetUniformLocation(prog, "Sampler0"), 0);
            GL20.glUniform1i(GL20.glGetUniformLocation(prog, "Sampler2"), 2);
            GL20.glUniform1i(GL20.glGetUniformLocation(prog, "uMats"), 3);
            GL20.glUseProgram(prevProg);

            int prevVao = GL11.glGetInteger(GL30.GL_VERTEX_ARRAY_BINDING), prevArray = GL11.glGetInteger(GL15.GL_ARRAY_BUFFER_BINDING);
            vao = GL30.glGenVertexArrays();
            meshVbo = GL15.glGenBuffers();
            instVbo = GL15.glGenBuffers();
            GL30.glBindVertexArray(vao);
            GL15.glBindBuffer(GL15.GL_ARRAY_BUFFER, meshVbo);
            int vstride = VFLOATS * 4;
            GL20.glEnableVertexAttribArray(0);
            GL20.glVertexAttribPointer(0, 3, GL11.GL_FLOAT, false, vstride, 0);
            GL20.glEnableVertexAttribArray(1);
            GL20.glVertexAttribPointer(1, 2, GL11.GL_FLOAT, false, vstride, 12);
            GL20.glEnableVertexAttribArray(2);
            GL20.glVertexAttribPointer(2, 3, GL11.GL_FLOAT, false, vstride, 20);
            GL20.glEnableVertexAttribArray(3);
            GL20.glVertexAttribPointer(3, 1, GL11.GL_FLOAT, false, vstride, 32);
            GL15.glBindBuffer(GL15.GL_ARRAY_BUFFER, instVbo);
            GL20.glEnableVertexAttribArray(4);
            GL33.glVertexAttribDivisor(4, 1);
            GL20.glVertexAttribPointer(4, 4, GL11.GL_FLOAT, false, IFLOATS * 4, 0);
            GL30.glBindVertexArray(prevVao);
            GL15.glBindBuffer(GL15.GL_ARRAY_BUFFER, prevArray);

            matBuf = GL15.glGenBuffers();
            GL15.glBindBuffer(GL31.GL_TEXTURE_BUFFER, matBuf);
            GL15.glBufferData(GL31.GL_TEXTURE_BUFFER, 16, GL15.GL_STREAM_DRAW);
            GL15.glBindBuffer(GL31.GL_TEXTURE_BUFFER, 0);
            matTex = GL11.glGenTextures();
            int prevActive = GL11.glGetInteger(GL13.GL_ACTIVE_TEXTURE);
            GL13.glActiveTexture(GL13.GL_TEXTURE3);
            int prevBuf = GL11.glGetInteger(GL31.GL_TEXTURE_BINDING_BUFFER);
            GL11.glBindTexture(GL31.GL_TEXTURE_BUFFER, matTex);
            GL31.glTexBuffer(GL31.GL_TEXTURE_BUFFER, GL30.GL_RGBA32F, matBuf);
            GL11.glBindTexture(GL31.GL_TEXTURE_BUFFER, prevBuf);
            GL13.glActiveTexture(prevActive);

            fbo = GL30.glGenFramebuffers();
            sampler = GL33.glGenSamplers();
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_MIN_FILTER, GL11.GL_NEAREST);
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_MAG_FILTER, GL11.GL_NEAREST);
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_WRAP_S, org.lwjgl.opengl.GL12.GL_CLAMP_TO_EDGE);
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_WRAP_T, org.lwjgl.opengl.GL12.GL_CLAMP_TO_EDGE);
            state = 1;
            status = "hazir";
            HybridEngineClient.LOG.info("Mob instancing hazir");
            return true;
        } catch (Throwable t) {
            return disable(t.toString());
        }
    }

    private static int shader(int type, String name) throws Exception {
        String src;
        try (InputStream in = MobInstancer.class.getResourceAsStream("/assets/hybridengine/shaders/" + name)) {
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

    private static boolean disable(String why) {
        state = -1;
        status = "kapali: " + why;
        HybridEngineClient.LOG.warn("Mob instancing kapali, vanilla cizime donuldu: {}", why);
        GpuProfile.fallback("Mob instancing", why);
        return false;
    }
}
