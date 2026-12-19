package com.hybridengine;

import java.io.InputStream;
import java.nio.FloatBuffer;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

import com.hybridengine.mixin.GlBufferAccessor;
import com.mojang.blaze3d.buffers.GpuBufferSlice;
import com.mojang.blaze3d.opengl.GlTexture;
import com.mojang.blaze3d.pipeline.RenderTarget;
import com.mojang.blaze3d.systems.RenderSystem;
import com.mojang.blaze3d.vertex.PoseStack;
import com.mojang.blaze3d.vertex.VertexConsumer;

import net.minecraft.client.Minecraft;
import net.minecraft.client.model.ChestModel;
import net.minecraft.client.model.geom.ModelLayerLocation;
import net.minecraft.client.model.geom.ModelLayers;
import net.minecraft.client.renderer.LevelRenderer;
import net.minecraft.client.renderer.Sheets;
import net.minecraft.client.renderer.texture.TextureAtlasSprite;
import net.minecraft.client.resources.model.Material;
import net.minecraft.core.BlockPos;
import net.minecraft.core.Direction;
import net.minecraft.world.level.Level;
import net.minecraft.world.level.block.ChestBlock;
import net.minecraft.world.level.block.entity.BlockEntity;
import net.minecraft.world.level.block.entity.LidBlockEntity;
import net.minecraft.world.level.block.state.BlockState;
import net.minecraft.world.level.block.state.properties.ChestType;

import org.joml.Matrix4f;
import org.lwjgl.opengl.GL;
import org.lwjgl.opengl.GL11;
import org.lwjgl.opengl.GL13;
import org.lwjgl.opengl.GL14;
import org.lwjgl.opengl.GL15;
import org.lwjgl.opengl.GL20;
import org.lwjgl.opengl.GL30;
import org.lwjgl.opengl.GL31;
import org.lwjgl.opengl.GL33;
import org.lwjgl.system.MemoryStack;
import org.lwjgl.system.MemoryUtil;

/**
 * 7.5 blok varlığı instancing. Vanilla her sandığı her karede ayrı çizer: çift sandık komşu araması, 3 küp x 6 yüz x 4
 * köşenin CPU'da dönüştürülmesi ve tampona yazılması. Çok sandıklı depolarda (yüzlerce-binlerce) bu, karenin en
 * pahalı CPU işlerinden biridir. Burada kapağı kapalı ve kırılmayan sandık/ender sandığı yalnızca bir örnek kaydı olur
 * (konum, yön, sprite, ışık: 11 float); tümü sandık türü başına (tek / çift sol / çift sağ) TEK glDrawArraysInstanced
 * ile çizilir. Model bir kez, vanilla ChestModel'den (kaynak paketlerinin dokularıyla) pişirilir.
 * <p>
 * Açılan/kapanan, kırılan ya da animasyondaki sandık vanilla yoldan çizilir (görünüm farkı yok). Gölgelendirme vanilla
 * entity_cutout ile aynı formüller ve aynı UBO'lar (Projection/Lighting/Fog) + ışık haritası. Kare çizimi
 * BufferSource.endBatch(Sheets.chestSheet()) anında (vanilla sandık partisinin çizildiği yer) yapılır; o an gelmezse
 * (başka bir mod sırayı değiştirdiyse) bir sonraki karede özellik kendini kapatır ve vanilla'ya döner: sandık asla
 * görünmez kalmaz. Iris/Oculus gibi gölgelendirici paketi modlarında kapalı. Render thread'i.
 */
public final class BeInstancer {
    private BeInstancer() {}

    private static final int SINGLE = 0, LEFT = 1, RIGHT = 2, KINDS = 3;
    private static final int FLOATS = 11;  // pos(3) rot(1) sprite(4) light(2) + 1 dolgu
    private static final ModelLayerLocation[] LAYERS = {ModelLayers.CHEST, ModelLayers.DOUBLE_CHEST_LEFT, ModelLayers.DOUBLE_CHEST_RIGHT};

    private static int state;  // 0 kurulmadı, 1 hazır, -1 kapalı
    private static int prog, vao, meshVbo, instVbo, fbo, sampler;
    private static int uModelView;
    private static final int[] first = new int[KINDS], count = new int[KINDS];
    private static float[][] inst = new float[KINDS][FLOATS * 256];
    private static final int[] n = new int[KINDS];
    private static long captureFrame = -1;
    private static int pending;
    private static GlTexture fboColor, fboDepth;
    private static boolean shaderMod;
    private static int checks;
    public static String status = "kurulmadi";

    /**
     * ChestRenderer.render başında. true: örnek kaydedildi, vanilla çizimi iptal. light: dağıtıcının verdiği paket ışık.
     */
    public static boolean capture(BlockEntity be, float partialTick, PoseStack pose, Object buffers, int light) {
        if (!HybridFlags.beInstancing || state < 0 || shaderMod) return false;
        if (!(buffers instanceof net.minecraft.client.renderer.MultiBufferSource.BufferSource)) return false;  // kırılma katmanı
        if (!(be instanceof LidBlockEntity lid) || lid.getOpenNess(partialTick) > 0f) return false;
        Level level = be.getLevel();
        if (level == null) return false;
        if (HybridFlags.frame != captureFrame) {
            if (pending > 0) {  // önceki karede çizim anı gelmedi: güvenli geri dönüş
                disable("cizim ani gelmedi (baska bir mod BE sirasini degistirmis olabilir)");
                clear();
                return false;
            }
            captureFrame = HybridFlags.frame;
        }
        BlockState st = be.getBlockState();
        ChestType type = st.hasProperty(ChestBlock.TYPE) ? st.getValue(ChestBlock.TYPE) : ChestType.SINGLE;
        int lt = light;
        if (type != ChestType.SINGLE) {
            BlockPos other = be.getBlockPos().relative(ChestBlock.getConnectedDirection(st));
            BlockEntity o = level.getBlockEntity(other);
            if (o instanceof LidBlockEntity ol && ol.getOpenNess(partialTick) > 0f) return false;  // çift kapak birlikte açılır
            int ol2 = LevelRenderer.getLightColor(level, other);
            lt = Math.max(lt & 0xFFFF, ol2 & 0xFFFF) | Math.max(lt >>> 16, ol2 >>> 16) << 16;
        }
        if (state == 0 && !init()) return false;
        Material mat = Sheets.chooseMaterial(be, type, xmas);
        TextureAtlasSprite sp = mat.sprite();
        int kind = type == ChestType.LEFT ? LEFT : type == ChestType.RIGHT ? RIGHT : SINGLE;
        float yRot = st.hasProperty(ChestBlock.FACING) ? st.getValue(ChestBlock.FACING).toYRot() : Direction.SOUTH.toYRot();
        Matrix4f m = pose.last().pose();
        float[] a = inst[kind];
        int i = n[kind] * FLOATS;
        if (i + FLOATS > a.length) inst[kind] = a = java.util.Arrays.copyOf(a, a.length * 2);
        a[i] = m.m30();
        a[i + 1] = m.m31();
        a[i + 2] = m.m32();
        a[i + 3] = (float) Math.toRadians(-yRot);
        a[i + 4] = sp.getU0();
        a[i + 5] = sp.getV0();
        a[i + 6] = sp.getU1();
        a[i + 7] = sp.getV1();
        a[i + 8] = lt & 0xFFFF;
        a[i + 9] = lt >>> 16;
        a[i + 10] = 0f;
        n[kind]++;
        pending++;
        HybridFlags.beInstanced++;
        return true;
    }

    private static final boolean xmas = net.minecraft.client.renderer.blockentity.ChestRenderer.xmasTextures();

    /** BufferSource.endBatch(Sheets.chestSheet()) başında: bu karenin örnekleri çizilir. */
    public static void flush() {
        if (pending == 0) return;
        try {
            draw();
        } catch (Throwable t) {
            disable(t.toString());
        }
        clear();
    }

    private static void clear() {
        pending = 0;
        for (int k = 0; k < KINDS; k++) n[k] = 0;
    }

    private static void draw() {
        Minecraft mc = Minecraft.getInstance();
        RenderTarget target = mc.getMainRenderTarget();  // ölçek açıkken ölçekli hedef (doğru)
        if (!(target.getColorTexture() instanceof GlTexture color) || !(target.getDepthTexture() instanceof GlTexture depth)) return;
        GpuBufferSlice proj = RenderSystem.getProjectionMatrixBuffer(), fog = RenderSystem.getShaderFog(), lights = RenderSystem.getShaderLights();
        if (proj == null || fog == null || lights == null) return;
        GlTexture atlas = mc.getTextureManager().getTexture(Sheets.CHEST_SHEET).getTexture() instanceof GlTexture g ? g : null;
        GlTexture lightmap = mc.gameRenderer.lightTexture().getTextureView().texture() instanceof GlTexture g2 ? g2 : null;
        if (atlas == null || lightmap == null) return;

        // ---- Durum kaydı (GlStateManager önbelleği gerçek GL değeriyle tutarlı kalsın diye birebir geri yüklenir) ----
        int prevFb = GL11.glGetInteger(GL30.GL_DRAW_FRAMEBUFFER_BINDING);
        int prevProg = GL11.glGetInteger(GL20.GL_CURRENT_PROGRAM);
        int prevVao = GL11.glGetInteger(GL30.GL_VERTEX_ARRAY_BINDING);
        int prevArray = GL11.glGetInteger(GL15.GL_ARRAY_BUFFER_BINDING);
        int prevActive = GL11.glGetInteger(GL13.GL_ACTIVE_TEXTURE);
        int[] prevTex = new int[3], prevSmp = new int[3];
        for (int u = 0; u < 3; u++) {
            GL13.glActiveTexture(GL13.GL_TEXTURE0 + u);
            prevTex[u] = GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D);
            prevSmp[u] = GL11.glGetInteger(GL33.GL_SAMPLER_BINDING);
        }
        int[] vp = new int[4];
        GL11.glGetIntegerv(GL11.GL_VIEWPORT, vp);
        boolean depthTest = GL11.glIsEnabled(GL11.GL_DEPTH_TEST), blend = GL11.glIsEnabled(GL11.GL_BLEND);
        boolean cull = GL11.glIsEnabled(GL11.GL_CULL_FACE), scissor = GL11.glIsEnabled(GL11.GL_SCISSOR_TEST);
        boolean polyOff = GL11.glIsEnabled(GL11.GL_POLYGON_OFFSET_FILL);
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
            GL11.glEnable(GL11.GL_CULL_FACE);
            GL11.glCullFace(GL11.GL_BACK);
            GL11.glDisable(GL11.GL_SCISSOR_TEST);
            GL11.glDisable(GL11.GL_POLYGON_OFFSET_FILL);
            GL20.glUseProgram(prog);
            try (MemoryStack s = MemoryStack.stackPush()) {
                GL20.glUniformMatrix4fv(uModelView, false, RenderSystem.getModelViewMatrix().get(s.mallocFloat(16)));
            }
            bindUbo(0, proj);
            bindUbo(1, lights);
            bindUbo(2, fog);
            GL13.glActiveTexture(GL13.GL_TEXTURE0);
            GL11.glBindTexture(GL11.GL_TEXTURE_2D, atlas.glId());
            GL33.glBindSampler(0, sampler);
            GL13.glActiveTexture(GL13.GL_TEXTURE2);
            GL11.glBindTexture(GL11.GL_TEXTURE_2D, lightmap.glId());
            GL33.glBindSampler(2, sampler);
            GL30.glBindVertexArray(vao);
            GL15.glBindBuffer(GL15.GL_ARRAY_BUFFER, instVbo);
            int total = 0;
            for (int k = 0; k < KINDS; k++) total += n[k];
            GL15.glBufferData(GL15.GL_ARRAY_BUFFER, (long) total * FLOATS * 4, GL15.GL_STREAM_DRAW);  // yetim bırak
            long off = 0;
            for (int k = 0; k < KINDS; k++) {
                if (n[k] == 0) continue;
                FloatBuffer fb = MemoryUtil.memAllocFloat(n[k] * FLOATS);
                try {
                    fb.put(inst[k], 0, n[k] * FLOATS).flip();
                    GL15.glBufferSubData(GL15.GL_ARRAY_BUFFER, off, fb);
                } finally {
                    MemoryUtil.memFree(fb);
                }
                instanceAttribs(off);
                GL31.glDrawArraysInstanced(GL11.GL_TRIANGLES, first[k], count[k], n[k]);
                off += (long) n[k] * FLOATS * 4;
            }
        } finally {
            GL30.glBindVertexArray(prevVao);
            GL15.glBindBuffer(GL15.GL_ARRAY_BUFFER, prevArray);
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
        org.lwjgl.opengl.GL30.glBindBufferRange(org.lwjgl.opengl.GL31.GL_UNIFORM_BUFFER, 12 + index, handle, s.offset(), s.length());
    }

    // Örnek nitelikleri (konum 3..5): bölge başı 'off' (bayt).
    private static void instanceAttribs(long off) {
        int stride = FLOATS * 4;
        GL20.glVertexAttribPointer(3, 4, GL11.GL_FLOAT, false, stride, off);
        GL20.glVertexAttribPointer(4, 4, GL11.GL_FLOAT, false, stride, off + 16);
        GL20.glVertexAttribPointer(5, 2, GL11.GL_FLOAT, false, stride, off + 32);
    }

    private static boolean init() {
        try {
            if (!GL.getCapabilities().OpenGL31 && !GL.getCapabilities().GL_ARB_draw_instanced) return disable("instanced cizim yok");
            net.fabricmc.loader.api.FabricLoader l = net.fabricmc.loader.api.FabricLoader.getInstance();
            if (l.isModLoaded("iris") || l.isModLoaded("oculus") || l.isModLoaded("optifabric")) {
                shaderMod = true;
                status = "kapali (golgelendirici paketi modu var)";
                HybridEngineClient.LOG.info("BE instancing: {}", status);
                return false;
            }
            prog = GL20.glCreateProgram();
            int vs = shader(GL20.GL_VERTEX_SHADER, "be_instanced.vsh"), fs = shader(GL20.GL_FRAGMENT_SHADER, "be_instanced.fsh");
            GL20.glAttachShader(prog, vs);
            GL20.glAttachShader(prog, fs);
            GL20.glBindAttribLocation(prog, 0, "Position");
            GL20.glBindAttribLocation(prog, 1, "UV0");
            GL20.glBindAttribLocation(prog, 2, "Normal");
            GL20.glBindAttribLocation(prog, 3, "iPosRot");
            GL20.glBindAttribLocation(prog, 4, "iSprite");
            GL20.glBindAttribLocation(prog, 5, "iLight");
            GL30.glBindFragDataLocation(prog, 0, "fragColor");
            GL20.glLinkProgram(prog);
            GL20.glDeleteShader(vs);
            GL20.glDeleteShader(fs);
            if (GL20.glGetProgrami(prog, GL20.GL_LINK_STATUS) == GL11.GL_FALSE)
                return disable("program baglanamadi: " + GL20.glGetProgramInfoLog(prog));
            uModelView = GL20.glGetUniformLocation(prog, "uModelView");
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
            GL20.glUseProgram(prevProg);

            float[] mesh = bakeMeshes();
            int prevVao = GL11.glGetInteger(GL30.GL_VERTEX_ARRAY_BINDING), prevArray = GL11.glGetInteger(GL15.GL_ARRAY_BUFFER_BINDING);
            vao = GL30.glGenVertexArrays();
            meshVbo = GL15.glGenBuffers();
            instVbo = GL15.glGenBuffers();
            GL30.glBindVertexArray(vao);
            GL15.glBindBuffer(GL15.GL_ARRAY_BUFFER, meshVbo);
            GL15.glBufferData(GL15.GL_ARRAY_BUFFER, mesh, GL15.GL_STATIC_DRAW);
            int vstride = 8 * 4;
            GL20.glEnableVertexAttribArray(0);
            GL20.glVertexAttribPointer(0, 3, GL11.GL_FLOAT, false, vstride, 0);
            GL20.glEnableVertexAttribArray(1);
            GL20.glVertexAttribPointer(1, 2, GL11.GL_FLOAT, false, vstride, 12);
            GL20.glEnableVertexAttribArray(2);
            GL20.glVertexAttribPointer(2, 3, GL11.GL_FLOAT, false, vstride, 20);
            GL15.glBindBuffer(GL15.GL_ARRAY_BUFFER, instVbo);
            for (int a = 3; a <= 5; a++) {
                GL20.glEnableVertexAttribArray(a);
                GL33.glVertexAttribDivisor(a, 1);
            }
            instanceAttribs(0);
            GL30.glBindVertexArray(prevVao);
            GL15.glBindBuffer(GL15.GL_ARRAY_BUFFER, prevArray);
            fbo = GL30.glGenFramebuffers();
            sampler = GL33.glGenSamplers();
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_MIN_FILTER, GL11.GL_NEAREST);
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_MAG_FILTER, GL11.GL_NEAREST);
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_WRAP_S, org.lwjgl.opengl.GL12.GL_CLAMP_TO_EDGE);
            GL33.glSamplerParameteri(sampler, GL11.GL_TEXTURE_WRAP_T, org.lwjgl.opengl.GL12.GL_CLAMP_TO_EDGE);
            GL33.glSamplerParameterf(sampler, GL14.GL_TEXTURE_LOD_BIAS, 0f);
            state = 1;
            status = "hazir (tek " + count[SINGLE] / 3 + " / cift " + count[LEFT] / 3 + " ucgen)";
            HybridEngineClient.LOG.info("BE instancing {}", status);
            return true;
        } catch (Throwable t) {
            return disable(t.toString());
        }
    }

    /** Üç sandık modelini (kapak kapalı) blok-yerel üçgenlere pişirir: konum(3) uv(2) normal(3). */
    private static float[] bakeMeshes() {
        Minecraft mc = Minecraft.getInstance();
        List<float[]> all = new ArrayList<>();
        int total = 0;
        for (int k = 0; k < KINDS; k++) {
            ChestModel model = new ChestModel(mc.getEntityModels().bakeLayer(LAYERS[k]));
            model.setupAnim(0f);
            Recorder r = new Recorder();
            model.renderToBuffer(new PoseStack(), r, 0xF000F0, 0);
            float[] tri = r.triangles();
            first[k] = total;
            count[k] = tri.length / 8;
            total += count[k];
            all.add(tri);
        }
        float[] out = new float[total * 8];
        int p = 0;
        for (float[] a : all) {
            System.arraycopy(a, 0, out, p, a.length);
            p += a.length;
        }
        return out;
    }

    /** ModelPart çıktısını yakalar (dörtgen -> 2 üçgen). Ham UV 0..1 (dokunun kendi alanı). */
    private static final class Recorder implements VertexConsumer {
        private final List<float[]> verts = new ArrayList<>();
        private float[] cur;

        @Override
        public VertexConsumer addVertex(float x, float y, float z) {
            cur = new float[8];
            cur[0] = x;
            cur[1] = y;
            cur[2] = z;
            verts.add(cur);
            return this;
        }

        @Override
        public VertexConsumer setColor(int r, int g, int b, int a) {
            return this;
        }

        @Override
        public VertexConsumer setUv(float u, float v) {
            cur[3] = u;
            cur[4] = v;
            return this;
        }

        @Override
        public VertexConsumer setUv1(int u, int v) {
            return this;
        }

        @Override
        public VertexConsumer setUv2(int u, int v) {
            return this;
        }

        @Override
        public VertexConsumer setNormal(float x, float y, float z) {
            cur[5] = x;
            cur[6] = y;
            cur[7] = z;
            return this;
        }

        float[] triangles() {
            int quads = verts.size() / 4;
            float[] out = new float[quads * 6 * 8];
            int[] order = {0, 1, 2, 0, 2, 3};
            int p = 0;
            for (int q = 0; q < quads; q++) {
                for (int o : order) {
                    System.arraycopy(verts.get(q * 4 + o), 0, out, p, 8);
                    p += 8;
                }
            }
            return out;
        }
    }

    private static int shader(int type, String name) throws Exception {
        String src;
        try (InputStream in = BeInstancer.class.getResourceAsStream("/assets/hybridengine/shaders/" + name)) {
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
        HybridEngineClient.LOG.warn("BE instancing kapali, vanilla cizime donuldu: {}", why);
        GpuProfile.fallback("BE instancing", why);
        return false;
    }

    /** Kaynak paketi yeniden yüklendi: model ve sprite'lar yeniden alınır (ilk kullanımda). */
    public static void reset() {
        if (state == 1) {
            float[] mesh = bakeMeshes();
            int prevArray = GL11.glGetInteger(GL15.GL_ARRAY_BUFFER_BINDING);
            GL15.glBindBuffer(GL15.GL_ARRAY_BUFFER, meshVbo);
            GL15.glBufferData(GL15.GL_ARRAY_BUFFER, mesh, GL15.GL_STATIC_DRAW);
            GL15.glBindBuffer(GL15.GL_ARRAY_BUFFER, prevArray);
        }
    }
}
