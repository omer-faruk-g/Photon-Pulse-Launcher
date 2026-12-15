package com.hybridengine.vkt;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.atomic.AtomicLongArray;

import com.hybridengine.GpuProfile;
import com.hybridengine.NativeBridge;
import com.hybridengine.core.CoreConfig;
import com.hybridengine.core.FacePacker;
import com.hybridengine.core.PipelineInfo;
import com.mojang.blaze3d.opengl.GlConst;
import com.mojang.blaze3d.opengl.GlDevice;
import com.mojang.blaze3d.opengl.GlStateManager;
import com.mojang.blaze3d.opengl.GlTexture;
import com.mojang.blaze3d.pipeline.RenderTarget;
import com.mojang.blaze3d.systems.RenderSystem;
import com.mojang.blaze3d.textures.GpuTexture;

import net.caffeinemc.mods.sodium.client.render.chunk.ChunkRenderMatrices;
import net.caffeinemc.mods.sodium.client.render.chunk.terrain.DefaultTerrainRenderPasses;
import net.caffeinemc.mods.sodium.client.util.FogParameters;
import net.minecraft.client.Minecraft;
import net.minecraft.core.Direction;
import net.minecraft.core.SectionPos;

import org.joml.Matrix4f;
import org.lwjgl.glfw.GLFW;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

/**
 * v7.1 hibrit Vulkan arazi hattı (deneysel, 1.21.7-1.21.8 + Sodium 0.7.x, Windows/Linux).
 *
 * <p>Sodium bölüm derlerken tam küp yüzlerini (opak + cutout) yakalarız ({@link CaptureContext}); bunlar Sodium'un
 * köşe tamponuna hiç girmez, 8/16 baytlık paket olarak kendi Vulkan cihazımızdaki havuza yüklenir. Her karede opak
 * katmandan önce Vulkan (GPU'da frustum + Hi-Z eleme, tek drawIndexedIndirectCount) arazi rengini ve derinliğini
 * GL ile paylaşılan görüntülere çizer, GL bunları ana hedefe bindirir; Sodium kalan geometriyi (yarım bloklar,
 * bitkiler, saydamlar, akışkanlar) her zamanki gibi üstüne çizer.
 *
 * <p>Güvenlik: bir şey ters giderse ({@link #fail}) hat kapanır, tüm bölümler yakalamasız yeniden derlenir ve oyun
 * Sodium'un kendi yolundan sürer. Önceki oturum hat açıkken düzgün kapanmadıysa (çökme/sürücü kilitlenmesi) bu
 * oturumda hat hiç açılmaz (Safe-Boot).
 */
public final class VktTerrain {
    private VktTerrain() {}

    private static final Logger LOG = LoggerFactory.getLogger("HybridEngine/VKT");

    private static volatile boolean capturing;
    private static boolean wanted, ready, triedInit, atlasDirty = true;
    private static Path dir, crashFlag;
    private static int atlasGl, atlasW, atlasH, atlasLevels, spritesSent, spriteEpoch = -1;
    private static ByteBuffer params, stats, upload, sprites, initOut;
    private static long nextStatsNs;
    private static final Matrix4f MVP = new Matrix4f();
    /** Havuza sığmayan ya da reddedilen bölümler: bir sonraki derlemede yakalanmaz (Sodium çizer). */
    private static final Set<Long> NO_CAPTURE = ConcurrentHashMap.newKeySet();
    private static final AtomicLongArray REJECTS = new AtomicLongArray(FacePacker.REASONS + 1);

    /** Derleme iş parçacıkları: bu derleme yakalasın mı. */
    public static boolean capturing() {
        return capturing;
    }

    static boolean excluded(long key) {
        return NO_CAPTURE.contains(key);
    }

    static void countRejects(int[] r, int accepted) {
        for (int i = 0; i < r.length; i++) if (r[i] != 0) REJECTS.addAndGet(i, r[i]);
        REJECTS.addAndGet(FacePacker.REASONS, accepted);
    }

    /** Client init (render thread). Seçim, Safe-Boot ve platform kapıları. */
    public static void init(Path hybridDir) {
        dir = hybridDir;
        crashFlag = dir.resolve("vkt_running.flag");
        String mode = CoreConfig.get().gfxEngine;
        if (Boolean.getBoolean("hybridengine.safeBoot")) {
            off("Guvenli acilis (launcher)");
        } else if (Files.exists(crashFlag)) {
            off("Guvenli acilis: onceki oturum hibrit hat acikken duzgun kapanmadi");
            LOG.warn("Safe-Boot: {} bulundu, hibrit Vulkan bu oturumda kapali (bir sonraki acilista yeniden denenir)", crashFlag);
            try {
                Files.deleteIfExists(crashFlag);
            } catch (Exception ignored) {
            }
        } else if (mode.equals("opengl")) {
            off("secim: OpenGL");
        } else if (mode.equals("auto")) {
            // Otomatik: bu sürümde ölçülmüş kazanç yok -> Sodium. Yerleşik Vulkan launcher'dan seçilerek açılır.
            off("Otomatik: olculmus kazanc yok, Yerlesik Vulkan secilerek acilir");
        } else {
            wanted = true;
            PipelineInfo.reason = "baslatiliyor";
        }
        PipelineInfo.rebuildHud();
    }

    private static void off(String why) {
        wanted = false;
        PipelineInfo.label = PipelineInfo.LABEL_GL;
        PipelineInfo.reason = why;
        PipelineInfo.rebuildHud();
    }

    private static ByteBuffer direct(int bytes) {
        return ByteBuffer.allocateDirect(bytes).order(ByteOrder.nativeOrder());
    }

    private static void tryInit() {
        triedInit = true;
        params = direct(NativeBridge.VKT_FRAME_BYTES);
        stats = direct(NativeBridge.VKT_STATS_BYTES);
        initOut = direct(2048);
        String cache = System.getProperty("hybridengine.vkcache", dir.resolve("vk_shader_cache").toString());
        int flags = Boolean.getBoolean("hybridengine.vkt.fence") ? NativeBridge.VKT_FENCE : 0;
        int rc;
        try {
            rc = NativeBridge.vktInit(GLFW.Functions.GetProcAddress, cache, flags, initOut);
        } catch (Throwable t) {  // eski engine.dll (sembol yok) dahil
            LOG.warn("Hibrit Vulkan baslatilamadi: {}", t.toString());
            off("motor kutuphanesi bu hatti icermiyor");
            return;
        }
        String json = cString(initOut);
        if (rc != 0) {
            LOG.info("Hibrit Vulkan kapali (kod {}): {}", rc, json);
            off(rc == NativeBridge.VKT_UNSUPPORTED ? "bu platformda yok" : "desteklenmiyor: " + field(json, "why", "gl"));
            return;
        }
        LOG.info("Hibrit Vulkan hazir: {}", json);
        try {
            Files.writeString(crashFlag, "hibrit Vulkan acik\n");
        } catch (Exception ignored) {
        }
        ready = true;
        capturing = true;
        PipelineInfo.label = PipelineInfo.LABEL_HYBRID;
        PipelineInfo.reason = field(json, "device", null);
        PipelineInfo.vramBudget = longField(json, "vramBudget");
        PipelineInfo.rebuildHud();
        // Var olan bölümler yakalamasız derlendi: yakalamayla yeniden derlensin.
        Minecraft.getInstance().levelRenderer.allChanged();
    }

    /** Bir şey ters gitti: hattı kapat, her şeyi Sodium'a geri ver. */
    public static void fail(String why) {
        if (!ready && !capturing) return;
        LOG.error("Hibrit Vulkan kapatiliyor: {}", why);
        GpuProfile.fallback("hibrit Vulkan arazi", why);
        capturing = false;
        ready = false;
        try {
            NativeBridge.vktShutdown();
        } catch (Throwable ignored) {
        }
        try {
            Files.deleteIfExists(crashFlag);
        } catch (Exception ignored) {
        }
        off("hata: " + why);
        Minecraft.getInstance().levelRenderer.allChanged();
    }

    public static void shutdown() {
        if (ready) {
            capturing = false;
            ready = false;
            try {
                NativeBridge.vktShutdown();  // pipeline önbelleği diske yazılır
            } catch (Throwable ignored) {
            }
        }
        try {
            if (crashFlag != null) Files.deleteIfExists(crashFlag);
        } catch (Exception ignored) {
        }
    }

    // ---------------------------------------------------------------- bölümler (render thread)

    private static long key(int cx, int cy, int cz) {
        return SectionPos.asLong(cx, cy, cz);
    }

    /**
     * Sodium bir derleme sonucunu işlerken. faces null: bu derleme yakalamadı. Dönüş false: bölüm yakalamasız yeniden
     * derlenmeli (havuz dolu ya da paket reddedildi; çağıran scheduleRebuild yapar).
     */
    public static boolean onBuilt(int cx, int cy, int cz, CapturedFaces faces) {
        if (!ready) return true;
        long k = key(cx, cy, cz);
        if (faces == null || faces.faces() == 0) {
            NativeBridge.vktRemove(k);
            return true;
        }
        flushSprites();
        int bytes = FacePacker.uploadBytes(faces.nPal(), faces.nCompact(), faces.nWide());
        if (upload == null || upload.capacity() < bytes) upload = direct(Math.max(bytes, upload == null ? 1 << 16 : upload.capacity() * 2));
        FacePacker.writeUpload(upload, faces.palette(), faces.nPal(), faces.compact(), faces.nCompact(), faces.wide(), faces.nWide());
        int rc = NativeBridge.vktUpload(k, faces.originX(), faces.originY(), faces.originZ(), upload, faces.nPal(),
                faces.nCompact(), faces.nWide());
        if (rc == 0) {
            NO_CAPTURE.remove(k);
            return true;
        }
        // -6 havuz dolu, -10 paket reddedildi (ör. sprite tablosu yeni yüklendi): bu bölüm Sodium'a kalsın.
        NativeBridge.vktRemove(k);
        NO_CAPTURE.add(k);
        if (rc != -6 && rc != -10) fail("bolum yuklenemedi (kod " + rc + ")");
        return false;
    }

    public static void onRemoved(int cx, int cy, int cz) {
        if (!ready) return;
        long k = key(cx, cy, cz);
        NativeBridge.vktRemove(k);
        NO_CAPTURE.remove(k);
    }

    /** RenderSectionManager yok edildi (dünya değişti, görüş mesafesi, F3+A). */
    public static void onManagerDestroyed() {
        NO_CAPTURE.clear();
        if (ready) NativeBridge.vktClear();
    }

    private static void flushSprites() {
        int epoch = SpriteTable.epoch();
        int n = SpriteTable.count();
        if (epoch == spriteEpoch && n == spritesSent) return;
        if (n == 0) return;
        if (sprites == null || sprites.capacity() < n * 16) sprites = direct(Math.max(n * 16, 1 << 14) * 2);
        sprites.clear();
        n = SpriteTable.copyTo(sprites);
        // Sodium TexCoordShrink karşılığı: atlas teksel / alt-teksel hassasiyeti (8 bit).
        float su = atlasW > 0 ? 1.0F / atlasW / 256.0F : 0, sv = atlasH > 0 ? 1.0F / atlasH / 256.0F : 0;
        int rc = NativeBridge.vktSprites(sprites, n, su, sv);
        if (rc != 0) {
            fail("sprite tablosu (kod " + rc + ")");
            return;
        }
        spritesSent = n;
        spriteEpoch = epoch;
    }

    // ---------------------------------------------------------------- kare (render thread)

    /** SodiumWorldRenderer.drawChunkLayer(OPAQUE) başında: Vulkan arazisini ana hedefe bindirir. */
    public static void frame(ChunkRenderMatrices m, double x, double y, double z, FogParameters fog) {
        if (!wanted) return;
        if (!triedInit) {
            tryInit();
            return;  // bölümler yeniden derleniyor
        }
        if (!ready) return;
        Minecraft mc = Minecraft.getInstance();
        if (mc.level == null) return;

        // Blok atlası (kaynak paketi değişince yeniden kurulur) ve ışık haritası.
        GpuTexture atlas = DefaultTerrainRenderPasses.SOLID.getAtlas().texture();
        int gl = ((GlTexture) atlas).glId(), w = atlas.getWidth(0), h = atlas.getHeight(0), lv = atlas.getMipLevels();
        if (gl != atlasGl || w != atlasW || h != atlasH || lv != atlasLevels) {
            boolean reload = atlasGl != 0;
            int rc = NativeBridge.vktAtlas(w, h, lv);
            if (rc != 0) {
                fail("atlas (kod " + rc + ")");
                return;
            }
            atlasGl = gl;
            atlasW = w;
            atlasH = h;
            atlasLevels = lv;
            atlasDirty = true;
            spritesSent = -1;  // içe çekme değeri atlas boyuna bağlı
            if (reload) {  // kaynak paketi: sprite kimlikleri geçersiz
                SpriteTable.reset();
                NativeBridge.vktClear();
                NO_CAPTURE.clear();
                mc.levelRenderer.allChanged();
                return;
            }
        }
        flushSprites();
        if (!ready) return;
        int light = ((GlTexture) mc.gameRenderer.lightTexture().getTextureView().texture()).glId();

        // Hedef: Sodium'un opak geçişiyle aynı FBO ve görüntü alanı.
        RenderTarget target = DefaultTerrainRenderPasses.SOLID.getTarget();
        int tw = target.getColorTexture().getWidth(0), th = target.getColorTexture().getHeight(0);
        GlStateManager._viewport(0, 0, tw, th);
        GlStateManager._glBindFramebuffer(GlConst.GL_FRAMEBUFFER, ((GlTexture) target.getColorTexture())
                .getFbo(((GlDevice) RenderSystem.getDevice()).directStateAccess(), target.getDepthTexture()));

        ByteBuffer p = params;
        MVP.set(m.projection()).mul(m.modelView());
        MVP.get(0, p);
        p.putDouble(64, x).putDouble(72, y).putDouble(80, z);
        p.putFloat(88, fog.red()).putFloat(92, fog.green()).putFloat(96, fog.blue()).putFloat(100, fog.alpha());
        p.putFloat(104, fog.environmentalStart()).putFloat(108, fog.environmentalEnd());
        p.putFloat(112, fog.renderStart()).putFloat(116, fog.renderEnd());
        Direction[] dirs = DIRS;
        for (int i = 0; i < 6; i++) p.putFloat(120 + 4 * i, mc.level.getShade(dirs[i], true));
        p.putInt(144, tw).putInt(148, th);
        p.putInt(152, (HIZ ? 1 : 0) | (GPU_CULL ? 2 : 0));
        int rc = NativeBridge.vktFrame(p, gl, light, atlasDirty);
        if (rc != 0) {
            fail("kare (kod " + rc + ")");
            return;
        }
        atlasDirty = false;
        long now = System.nanoTime();
        if (now - nextStatsNs >= 0) {
            nextStatsNs = now + 500_000_000L;
            readStats();
        }
    }

    private static final Direction[] DIRS = {Direction.DOWN, Direction.UP, Direction.NORTH, Direction.SOUTH,
            Direction.WEST, Direction.EAST};
    private static final boolean HIZ = !Boolean.getBoolean("hybridengine.vkt.noHiz");
    private static final boolean GPU_CULL = !Boolean.getBoolean("hybridengine.vkt.cpuCull");

    private static void readStats() {
        if (NativeBridge.vktStats(stats) != 0) return;
        ByteBuffer s = stats;
        PipelineInfo.sections = s.getInt(0);
        PipelineInfo.visible = s.getInt(4);
        PipelineInfo.frustumCulled = s.getInt(8);
        PipelineInfo.hizCulled = s.getInt(12);
        PipelineInfo.facesCompact = s.getLong(24);
        PipelineInfo.facesWide = s.getLong(32);
        PipelineInfo.terrainGpuMs = s.getDouble(40);
        int used = s.getInt(48), cap = s.getInt(52);
        PipelineInfo.poolUsedPct = cap == 0 ? 0 : 100.0 * used / cap;
        PipelineInfo.vramBudget = s.getLong(56);
        PipelineInfo.vramUsage = s.getLong(64);
        PipelineInfo.rebuildHud();
        // Havuz neredeyse dolu: yeni bölümler yakalanmaz (Sodium çizer), dolu havuzda tutarlılık korunur.
        capturing = ready && PipelineInfo.poolUsedPct < 92.0;
    }

    /** F3 için yakalama oranı: kabul edilen yüzler / denenen dörtgenler ve ret nedenleri. */
    public static String captureLine() {
        long ok = REJECTS.get(FacePacker.REASONS), shape = REJECTS.get(0);
        long other = 0;
        for (int i = 1; i < FacePacker.REASONS; i++) other += REJECTS.get(i);
        long all = ok + shape + other;
        return all == 0 ? "Yakalama: -" : String.format(java.util.Locale.ROOT,
                "Yakalama: %%%.0f yuz Vulkan'da (sekil %d, diger %d Sodium'da)", 100.0 * ok / all, shape, other);
    }

    private static String cString(ByteBuffer b) {
        int n = 0;
        while (n < b.capacity() && b.get(n) != 0) n++;
        byte[] a = new byte[n];
        b.get(0, a);
        return new String(a, StandardCharsets.UTF_8);
    }

    private static String field(String json, String name, String fallbackName) {
        String v = str(json, name);
        if (v.isEmpty() && fallbackName != null) v = str(json, fallbackName);
        return v;
    }

    private static String str(String json, String name) {
        String k = "\"" + name + "\":\"";
        int a = json.indexOf(k);
        if (a < 0) return "";
        int b = json.indexOf('"', a + k.length());
        return b < 0 ? "" : json.substring(a + k.length(), b);
    }

    private static long longField(String json, String name) {
        String k = "\"" + name + "\":";
        int a = json.indexOf(k);
        if (a < 0) return 0;
        int b = a + k.length(), e = b;
        while (e < json.length() && Character.isDigit(json.charAt(e))) e++;
        try {
            return Long.parseLong(json.substring(b, e));
        } catch (NumberFormatException ex) {
            return 0;
        }
    }
}
