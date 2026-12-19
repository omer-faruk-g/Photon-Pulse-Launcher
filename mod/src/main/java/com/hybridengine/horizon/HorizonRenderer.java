package com.hybridengine.horizon;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.FloatBuffer;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Iterator;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

import com.hybridengine.core.Log;
import com.hybridengine.core.horizon.HorizonMesher;
import com.hybridengine.core.horizon.HorizonStore;
import com.mojang.blaze3d.opengl.GlConst;
import com.mojang.blaze3d.opengl.GlDevice;
import com.mojang.blaze3d.opengl.GlStateManager;
import com.mojang.blaze3d.opengl.GlTexture;
import com.mojang.blaze3d.pipeline.RenderTarget;
import com.mojang.blaze3d.systems.RenderSystem;

import net.minecraft.client.Minecraft;

import org.joml.FrustumIntersection;
import org.joml.Matrix4f;
import org.joml.Matrix4fc;
import org.lwjgl.opengl.GL11;
import org.lwjgl.opengl.GL15;
import org.lwjgl.opengl.GL20;
import org.lwjgl.opengl.GL30;
import org.lwjgl.system.MemoryUtil;

/**
 * Uzak Ufuk çizicisi (render thread). Karo (64x64 blok) başına bir VBO + VAO, ortak dörtgen indeks tamponu; tek
 * küçük GLSL 330 programı (köşe rengi + Minecraft sisi + gün ışığı). Ağlar arka planda üretilir, karede en çok
 * {@link #UPLOADS_PER_FRAME} karo yüklenir.
 *
 * <p>Sıra: Sodium'un opak geçişinden önce ufuk kendi izdüşümüyle (uzak düzlem ufkun ötesinde) derinlik testli çizilir,
 * sonra derinlik temizlenir; gerçek arazi, varlıklar ve saydamlar her zamanki gibi üstüne çizilir. Gerçek görüş
 * mesafesinin içinde kalan ufuk parçaları parça gölgelendiricide atılır (bir chunk bindirme payıyla), yani yüklenmemiş
 * gerçek chunk'ların yeri boş kalmaz. Blaze3D'nin önbelleklediği durumlar GlStateManager'dan değiştirilir; program,
 * VAO ve dizi tamponu bağlamaları sonra eski haline getirilir.
 */
final class HorizonRenderer {
    private HorizonRenderer() {}

    private static final Log LOG = Log.get("HybridEngine/Ufuk");
    private static final int UPLOADS_PER_FRAME = 6, MAX_INFLIGHT = 4, RESCAN_FRAMES = 15;

    private static final class Tile {
        int tx, tz, vao, vbo, quads, step, version = -1, minY, maxY;
        boolean pending;
    }

    private record Built(HorizonStore store, long key, int step, int version, ByteBuffer data, HorizonMesher.Mesh mesh) {}

    private static final Map<Long, Tile> TILES = new HashMap<>();
    private static final ConcurrentLinkedQueue<Built> DONE = new ConcurrentLinkedQueue<>();
    private static ArrayBlockingQueue<ByteBuffer> pool;
    private static ExecutorService worker;
    private static final ThreadLocal<HorizonMesher> MESHER = ThreadLocal.withInitial(HorizonMesher::new);
    private static int inflight;

    private static int prog, ibo, uMvp, uOffset, uFogColor, uFog, uEnv, uInner, uBright;
    private static boolean glFailed;
    private static HorizonStore boundStore;
    private static int frames;
    private static double scanX = Double.NaN, scanZ = Double.NaN;
    private static int scanRd = -1;
    private static boolean drew;
    private static long nextLogNs;
    private static int lastDrawnTiles, lastDrawnQuads;

    private static final Matrix4f PROJ = new Matrix4f(), MVP = new Matrix4f();
    private static final FrustumIntersection FRUSTUM = new FrustumIntersection();
    private static final FloatBuffer MAT = MemoryUtil.memAllocFloat(16);

    static boolean drewLastFrame() {
        return drew;
    }

    /** En az bir karo çizilebilir durumda (sis kararı her karede değişip titremesin diye çizime değil buna bakılır). */
    static boolean hasTiles() {
        for (Tile t : TILES.values()) if (t.quads > 0 && t.vao != 0) return true;
        return false;
    }

    /** Dünya/boyut değişti: karolar silinir (render thread'inde çağrılır). */
    static void reset() {
        for (Tile t : TILES.values()) free(t);
        TILES.clear();  // üretimdeki karolar dönünce upload() tamponu havuza geri koyar
        boundStore = null;
        scanX = Double.NaN;
        drew = false;
    }

    static void destroy() {
        reset();
        if (prog != 0) GL20.glDeleteProgram(prog);
        if (ibo != 0) GlStateManager._glDeleteBuffers(ibo);
        prog = ibo = 0;
    }

    private static void free(Tile t) {
        if (t.vao != 0) GL30.glDeleteVertexArrays(t.vao);
        if (t.vbo != 0) GlStateManager._glDeleteBuffers(t.vbo);
        t.vao = t.vbo = 0;
    }

    static void frame(HorizonStore store, Matrix4fc projection, Matrix4fc modelView, double cx, double cy, double cz,
                      RenderTarget target, Minecraft mc) {
        drew = false;
        if (glFailed || store == null) return;
        if (prog == 0 && !initGl()) return;
        if (store != boundStore) {
            reset();
            boundStore = store;
        }
        int rd = mc.options.getEffectiveRenderDistance();
        float horizon = Horizon.horizonBlocks();
        float inner = Math.max(0, rd * 16 - 24);

        upload(store);
        frames++;
        if (frames % RESCAN_FRAMES == 0 || rd != scanRd || Double.isNaN(scanX)
                || Math.abs(cx - scanX) > 16 || Math.abs(cz - scanZ) > 16) {
            scan(store, cx, cz, horizon, inner);
            scanX = cx;
            scanZ = cz;
            scanRd = rd;
        }

        // izdüşüm: oyunun yakın/uzak düzlemi yerine ufka uygun olanı (derinlik sonra temizlenir)
        PROJ.set(projection);
        if (PROJ.m23() == -1f) {
            float n = PROJ.m32() / (PROJ.m22() - 1f), f = PROJ.m32() / (PROJ.m22() + 1f);
            float nn = Math.min(Math.max(n, 2f), Math.max(2f, inner * 0.5f)), ff = Math.max(f, horizon * 1.8f);
            PROJ.m22((ff + nn) / (nn - ff));
            PROJ.m32(2f * ff * nn / (nn - ff));
        }
        MVP.set(PROJ).mul(modelView);
        FRUSTUM.set(MVP);

        int tw = target.getColorTexture().getWidth(0), th = target.getColorTexture().getHeight(0);
        int prevProg = GL11.glGetInteger(GL20.GL_CURRENT_PROGRAM);
        int prevVao = GL11.glGetInteger(GL30.GL_VERTEX_ARRAY_BINDING);
        int drawnTiles = 0, drawnQuads = 0;
        try {
            GlStateManager._viewport(0, 0, tw, th);
            GlStateManager._glBindFramebuffer(GlConst.GL_FRAMEBUFFER, ((GlTexture) target.getColorTexture())
                    .getFbo(((GlDevice) RenderSystem.getDevice()).directStateAccess(), target.getDepthTexture()));
            GlStateManager._enableDepthTest();
            GlStateManager._depthFunc(GL11.GL_LEQUAL);
            GlStateManager._depthMask(true);
            GlStateManager._disableBlend();
            GlStateManager._disableCull();
            GlStateManager._disableScissorTest();
            GlStateManager._colorMask(true, true, true, true);
            GlStateManager._glUseProgram(prog);
            MVP.get(MAT);
            GL20.glUniformMatrix4fv(uMvp, false, MAT);
            GL20.glUniform4f(uFogColor, Horizon.fogR, Horizon.fogG, Horizon.fogB, Horizon.fogA);
            GL20.glUniform2f(uFog, Horizon.fogStart, Horizon.fogEnd);
            GL20.glUniform2f(uEnv, Horizon.envStart, Horizon.envEnd);
            GL20.glUniform1f(uInner, inner);
            float pt = mc.getDeltaTracker().getGameTimeDeltaPartialTick(false);
            GL20.glUniform1f(uBright, mc.level.getSkyDarken(pt));
            double maxD = horizon + 96;
            for (Tile t : TILES.values()) {
                if (t.quads == 0 || t.vao == 0) continue;
                double ox = t.tx * (double) HorizonStore.TILE_BLOCKS - cx, oz = t.tz * (double) HorizonStore.TILE_BLOCKS - cz;
                if (Math.abs(ox + 32) > maxD || Math.abs(oz + 32) > maxD) continue;
                float fx = (float) ox, fz = (float) oz, fy = (float) -cy;
                if (!FRUSTUM.testAab(fx, t.minY + fy, fz, fx + HorizonStore.TILE_BLOCKS, t.maxY + fy, fz + HorizonStore.TILE_BLOCKS))
                    continue;
                GL20.glUniform3f(uOffset, fx, fy, fz);
                GlStateManager._glBindVertexArray(t.vao);
                GlStateManager._drawElements(GL11.GL_TRIANGLES, t.quads * 6, GL11.GL_UNSIGNED_SHORT, 0L);
                drawnTiles++;
                drawnQuads += t.quads;
            }
            if (drawnTiles > 0) GlStateManager._clear(GL11.GL_DEPTH_BUFFER_BIT);  // gerçek arazi her zaman önde
            drew = drawnTiles > 0;
        } finally {
            GlStateManager._glBindVertexArray(prevVao);
            GlStateManager._glUseProgram(prevProg);
        }
        lastDrawnTiles = drawnTiles;
        lastDrawnQuads = drawnQuads;
        long now = System.nanoTime();
        if (now - nextLogNs >= 0) {
            nextLogNs = now + 10_000_000_000L;
            LOG.info("Uzak Ufuk | cizilen karo " + drawnTiles + " / " + TILES.size() + " | dortgen " + drawnQuads
                    + " | gercek mesafe " + rd + " | ornekenen chunk " + Horizon.sampledChunks + " | bolge " + store.regionCount());
        }
    }

    /** F3/HUD satırı. */
    static String line() {
        return "Uzak Ufuk: " + lastDrawnTiles + " karo, " + lastDrawnQuads + " dortgen";
    }

    // Ufuk halkasındaki karoları bulur, eski/eksik olanları üretime gönderir, uzaktakileri siler.
    private static void scan(HorizonStore store, double cx, double cz, float horizon, float inner) {
        int span = HorizonStore.TILE_BLOCKS;
        int n = (int) Math.ceil(horizon / span) + 1;
        int ctx = (int) Math.floor(cx / span), ctz = (int) Math.floor(cz / span);
        List<long[]> want = new ArrayList<>();
        for (Iterator<Tile> it = TILES.values().iterator(); it.hasNext(); ) {
            Tile t = it.next();
            double[] d = dist(t.tx, t.tz, cx, cz);
            if (d[0] > horizon + span || d[1] < inner - span) {
                if (t.pending) continue;  // üretim bitince düşer
                free(t);
                it.remove();
            }
        }
        for (int dz = -n; dz <= n; dz++) {
            for (int dx = -n; dx <= n; dx++) {
                int tx = ctx + dx, tz = ctz + dz;
                double[] d = dist(tx, tz, cx, cz);
                if (d[0] > horizon || d[1] < inner) continue;
                int version = store.tileVersion(tx, tz);
                if (version == 0) continue;  // hiç veri yok
                int step = HorizonMesher.stepFor(d[2]);
                Tile t = TILES.get(HorizonStore.key(tx, tz));
                if (t != null && (t.pending || (t.version == version && t.step == step))) continue;
                want.add(new long[] {HorizonStore.key(tx, tz), (long) d[2], step, version});
            }
        }
        want.sort((a, b) -> Long.compare(a[1], b[1]));
        for (long[] w : want) {
            if (inflight >= MAX_INFLIGHT) break;
            ByteBuffer buf = pool.poll();
            if (buf == null) break;
            long key = w[0];
            Tile t = TILES.computeIfAbsent(key, k -> {
                Tile nt = new Tile();
                nt.tx = (int) (k >> 32);
                nt.tz = (int) (long) k;
                return nt;
            });
            t.pending = true;
            inflight++;
            int step = (int) w[2], version = (int) w[3];
            worker.execute(() -> {
                HorizonMesher.Mesh mesh;
                try {
                    mesh = MESHER.get().build(store, t.tx, t.tz, step, buf);
                } catch (Throwable e) {
                    buf.clear().limit(0);
                    mesh = new HorizonMesher.Mesh(0, 0, 0);
                }
                DONE.add(new Built(store, key, step, version, buf, mesh));
            });
        }
    }

    // [en yakın nokta, en uzak köşe, merkez] yatay uzaklıkları
    private static double[] dist(int tx, int tz, double cx, double cz) {
        double s = HorizonStore.TILE_BLOCKS, x0 = tx * s, z0 = tz * s, x1 = x0 + s, z1 = z0 + s;
        double nx = Math.max(Math.max(x0 - cx, 0), cx - x1), nz = Math.max(Math.max(z0 - cz, 0), cz - z1);
        double fx = Math.max(Math.abs(cx - x0), Math.abs(cx - x1)), fz = Math.max(Math.abs(cz - z0), Math.abs(cz - z1));
        double mx = x0 + s / 2 - cx, mz = z0 + s / 2 - cz;
        return new double[] {Math.sqrt(nx * nx + nz * nz), Math.sqrt(fx * fx + fz * fz), Math.sqrt(mx * mx + mz * mz)};
    }

    private static void upload(HorizonStore store) {
        int prevArray = -1;
        for (int i = 0; i < UPLOADS_PER_FRAME; i++) {
            Built b = DONE.poll();
            if (b == null) break;
            inflight--;
            try {
                if (b.store() != store) continue;
                Tile t = TILES.get(b.key());
                if (t == null) continue;
                t.pending = false;
                t.version = b.version();
                t.step = b.step();
                t.quads = b.mesh().quads();
                t.minY = b.mesh().minY();
                t.maxY = b.mesh().maxY();
                if (t.quads == 0) {
                    free(t);
                    continue;
                }
                if (prevArray < 0) prevArray = GL11.glGetInteger(GL15.GL_ARRAY_BUFFER_BINDING);
                if (t.vbo == 0) {
                    int prevVao = GL11.glGetInteger(GL30.GL_VERTEX_ARRAY_BINDING);
                    t.vbo = GlStateManager._glGenBuffers();
                    t.vao = GlStateManager._glGenVertexArrays();
                    GlStateManager._glBindVertexArray(t.vao);
                    GlStateManager._glBindBuffer(GL15.GL_ARRAY_BUFFER, t.vbo);
                    GlStateManager._glBindBuffer(GL15.GL_ELEMENT_ARRAY_BUFFER, ibo);
                    GlStateManager._enableVertexAttribArray(0);
                    GlStateManager._vertexAttribPointer(0, 3, GL11.GL_FLOAT, false, HorizonMesher.VERTEX_BYTES, 0L);
                    GlStateManager._enableVertexAttribArray(1);
                    GlStateManager._vertexAttribPointer(1, 4, GL11.GL_UNSIGNED_BYTE, true, HorizonMesher.VERTEX_BYTES, 12L);
                    GlStateManager._glBindVertexArray(prevVao);
                }
                GlStateManager._glBindBuffer(GL15.GL_ARRAY_BUFFER, t.vbo);
                GlStateManager._glBufferData(GL15.GL_ARRAY_BUFFER, b.data(), GL15.GL_STATIC_DRAW);
            } finally {
                b.data().clear();
                pool.offer(b.data());
            }
        }
        if (prevArray >= 0) GlStateManager._glBindBuffer(GL15.GL_ARRAY_BUFFER, prevArray);
    }

    private static final String VS = """
            #version 330 core
            in vec3 aPos;
            in vec4 aColor;
            uniform mat4 uMvp;
            uniform vec3 uOffset;
            out vec4 vColor;
            out vec3 vRel;
            void main() {
                vec3 p = aPos + uOffset;
                vRel = p;
                vColor = aColor;
                gl_Position = uMvp * vec4(p, 1.0);
            }
            """;

    private static final String FS = """
            #version 330 core
            in vec4 vColor;
            in vec3 vRel;
            uniform vec4 uFogColor;
            uniform vec2 uFog;
            uniform vec2 uEnv;
            uniform float uInner;
            uniform float uBright;
            out vec4 fragColor;
            float lin(float d, float s, float e) {
                if (d <= s) return 0.0;
                if (d >= e) return 1.0;
                return (d - s) / (e - s);
            }
            void main() {
                float cyl = max(length(vRel.xz), abs(vRel.y));
                if (length(vRel.xz) < uInner) discard;
                float f = max(lin(cyl, uFog.x, uFog.y), lin(length(vRel), uEnv.x, uEnv.y));
                vec3 c = vColor.rgb * uBright;
                fragColor = vec4(mix(c, uFogColor.rgb, f * uFogColor.a), 1.0);
            }
            """;

    private static boolean initGl() {
        try {
            int vs = compile(GL20.GL_VERTEX_SHADER, VS), fs = compile(GL20.GL_FRAGMENT_SHADER, FS);
            int p = GL20.glCreateProgram();
            GL20.glAttachShader(p, vs);
            GL20.glAttachShader(p, fs);
            GL20.glBindAttribLocation(p, 0, "aPos");
            GL20.glBindAttribLocation(p, 1, "aColor");
            GL30.glBindFragDataLocation(p, 0, "fragColor");
            GL20.glLinkProgram(p);
            GL20.glDeleteShader(vs);
            GL20.glDeleteShader(fs);
            if (GL20.glGetProgrami(p, GL20.GL_LINK_STATUS) == 0) {
                String log = GL20.glGetProgramInfoLog(p);
                GL20.glDeleteProgram(p);
                throw new IllegalStateException("baglama: " + log);
            }
            prog = p;
            uMvp = GL20.glGetUniformLocation(p, "uMvp");
            uOffset = GL20.glGetUniformLocation(p, "uOffset");
            uFogColor = GL20.glGetUniformLocation(p, "uFogColor");
            uFog = GL20.glGetUniformLocation(p, "uFog");
            uEnv = GL20.glGetUniformLocation(p, "uEnv");
            uInner = GL20.glGetUniformLocation(p, "uInner");
            uBright = GL20.glGetUniformLocation(p, "uBright");

            // ortak dörtgen indeksleri (0-1-2, 2-3-0), en çok HorizonMesher.MAX_QUADS
            ByteBuffer idx = MemoryUtil.memAlloc(HorizonMesher.MAX_QUADS * 6 * 2).order(ByteOrder.nativeOrder());
            for (int q = 0; q < HorizonMesher.MAX_QUADS; q++) {
                int v = q * 4;
                idx.putShort((short) v).putShort((short) (v + 1)).putShort((short) (v + 2))
                        .putShort((short) (v + 2)).putShort((short) (v + 3)).putShort((short) v);
            }
            idx.flip();
            int prevVao = GL11.glGetInteger(GL30.GL_VERTEX_ARRAY_BINDING);
            GlStateManager._glBindVertexArray(0);  // ELEMENT_ARRAY bağlaması başka bir VAO'ya yazılmasın
            ibo = GlStateManager._glGenBuffers();
            GlStateManager._glBindBuffer(GL15.GL_ELEMENT_ARRAY_BUFFER, ibo);
            GlStateManager._glBufferData(GL15.GL_ELEMENT_ARRAY_BUFFER, idx, GL15.GL_STATIC_DRAW);
            GlStateManager._glBindBuffer(GL15.GL_ELEMENT_ARRAY_BUFFER, 0);
            GlStateManager._glBindVertexArray(prevVao);
            MemoryUtil.memFree(idx);

            pool = new ArrayBlockingQueue<>(MAX_INFLIGHT + UPLOADS_PER_FRAME);
            for (int i = 0; i < MAX_INFLIGHT + UPLOADS_PER_FRAME; i++) pool.add(HorizonMesher.allocate());
            worker = Executors.newSingleThreadExecutor(r -> {
                Thread t = new Thread(r, "HybridEngine-Ufuk-Ag");
                t.setDaemon(true);
                t.setPriority(Thread.MIN_PRIORITY + 1);
                return t;
            });
            LOG.info("Uzak Ufuk cizicisi hazir (GLSL 330)");
            return true;
        } catch (Throwable t) {
            glFailed = true;
            Horizon.fail("GL hazirlanamadi", t);
            return false;
        }
    }

    private static int compile(int type, String src) {
        int s = GL20.glCreateShader(type);
        GL20.glShaderSource(s, src);
        GL20.glCompileShader(s);
        if (GL20.glGetShaderi(s, GL20.GL_COMPILE_STATUS) == 0) {
            String log = GL20.glGetShaderInfoLog(s);
            GL20.glDeleteShader(s);
            throw new IllegalStateException("derleme: " + log);
        }
        return s;
    }
}
