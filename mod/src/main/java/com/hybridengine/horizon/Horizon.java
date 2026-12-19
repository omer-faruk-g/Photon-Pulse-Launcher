package com.hybridengine.horizon;

import java.io.Reader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.util.HexFormat;
import java.util.Locale;
import java.util.Properties;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

import com.hybridengine.HybridEngineClient;
import com.hybridengine.NativeBridge;
import com.hybridengine.core.Log;
import com.hybridengine.core.horizon.HorizonConfig;
import com.hybridengine.core.horizon.HorizonRegion;
import com.hybridengine.core.horizon.HorizonStore;

import com.mojang.blaze3d.pipeline.RenderTarget;
import com.mojang.blaze3d.systems.RenderSystem;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientChunkEvents;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientLifecycleEvents;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.fabric.api.client.networking.v1.ClientPlayConnectionEvents;
import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.multiplayer.ServerData;
import net.minecraft.core.BlockPos;
import net.minecraft.server.MinecraftServer;
import net.minecraft.tags.BlockTags;
import net.minecraft.tags.FluidTags;
import net.minecraft.world.level.biome.Biome;
import net.minecraft.world.level.block.Blocks;
import net.minecraft.world.level.block.state.BlockState;
import net.minecraft.world.level.chunk.LevelChunk;
import net.minecraft.world.level.levelgen.Heightmap;
import net.minecraft.world.level.material.MapColor;
import net.minecraft.world.level.storage.LevelResource;

import org.joml.Matrix4f;
import org.joml.Matrix4fc;
import org.joml.Vector3d;

/**
 * 7.5 Uzak Ufuk (HybridEngine'in kendi uzak LOD'u, 1.21.7-1.21.8 + Sodium).
 *
 * <p>Fikir: yakın çevre gerçek bloklarla (Sodium), görüş mesafesinin ötesi ise çok ucuz, renkli, basamaklı bir yükseklik
 * ağıyla çizilir. Oyuncu bir chunk'ı gördüğü anda (istemciye yüklendiğinde) chunk 4x4 blokluk 16 hücreye özetlenir:
 * en üst katı/su/yaprak bloğunun yüksekliği + harita rengi (çimen/yaprak/su biyom rengiyle). Özet diskte saklanır
 * (oyun klasörü/hybridengine/horizon/&lt;dünya&gt;/&lt;boyut&gt;/), bir sonraki girişte uzaklar hemen görünür. Sunucuya ek
 * paket gitmez, dünya üretilmez: ufuk yalnızca daha önce görülen yerleri gösterir.
 *
 * <p>FPS kazancı: ufuk açıkken gerçek görüş mesafesi bu oturumda {@code horizon.rdCap}'e (masaüstü 8, Android 6)
 * çekilir; 12 chunk'lık gerçek çizim yerine 8 chunk gerçek + 32 chunk ufuk. Kullanıcının değeri çıkışta geri yazılır.
 * Sis ufkun kenarına taşınır (FogRendererHorizonMixin), yakın çevre sissiz kalır.
 *
 * <p>Ağ üretimi tek bir arka plan iş parçacığında, dosya G/Ç ayrı bir iş parçacığında; render thread yalnızca
 * örnekleme (chunk başına 16 sütun) ve karede birkaç karo yüklemesi yapar.
 */
public final class Horizon {
    private Horizon() {}

    private static final Log LOG = Log.get("HybridEngine/Ufuk");
    private static final long SAVE_EVERY_TICKS = 20 * 45;

    private static HorizonConfig cfg = new HorizonConfig(false, 32, 8);
    private static Path root;
    private static volatile HorizonStore store;
    private static String storeKey = "";
    private static ExecutorService io;
    private static long ticks;
    private static boolean failed;
    private static final BlockPos.MutableBlockPos POS = new BlockPos.MutableBlockPos();
    static long sampledChunks;
    /** Sodium yüklü mü: çizim Sodium'un opak geçişinden, değilse vanilla'nın opak grubundan çağrılır. */
    public static boolean SODIUM;
    // Bu karenin sis değerleri (FogRendererHorizonMixin yakalar; Sodium da aynı değerleri kullanır).
    static float fogR, fogG, fogB, fogA, fogStart, fogEnd, envStart, envEnd;
    // Vanilla yolu için bu karenin matrisleri ve kamera konumu (LevelRendererMixin, renderLevel başı).
    private static final Matrix4f V_PROJ = new Matrix4f(), V_VIEW = new Matrix4f();
    private static final Vector3d V_CAM = new Vector3d();

    public static HorizonConfig config() {
        return cfg;
    }

    /** Karede çizilecek mi (ayar açık, dünya uygun, hata yok). */
    public static boolean active() {
        return cfg.enabled() && !failed && store != null;
    }

    /** Sis ufkun kenarına taşınsın mı (FogRendererHorizonMixin). */
    public static boolean extendFog() {
        return active() && HorizonRenderer.hasTiles();
    }

    public static float horizonBlocks() {
        return cfg.distance() * 16f;
    }

    static HorizonStore store() {
        return store;
    }

    static void fail(String why, Throwable t) {
        failed = true;
        LOG.error("Uzak Ufuk kapatildi: " + why, t);
        HorizonRenderer.destroy();
    }

    public static void init(Path hybridDir) {
        Properties p = new Properties();
        Path f = hybridDir.resolve("hybridengine.properties");
        if (Files.isRegularFile(f)) {
            try (Reader r = Files.newBufferedReader(f, StandardCharsets.UTF_8)) {
                p.load(r);
            } catch (Exception e) {
                LOG.warn("hybridengine.properties okunamadi: " + e);
            }
        }
        cfg = HorizonConfig.from(p, System.getProperties(), NativeBridge.isAndroid() || Boolean.getBoolean("ppl.android"));
        LOG.info("Uzak Ufuk | acik " + cfg.enabled() + " | ufuk " + cfg.distance() + " chunk | gercek mesafe siniri "
                + (cfg.rdCap() == 0 ? "yok" : cfg.rdCap() + " chunk"));
        if (!cfg.enabled()) return;  // kapalıyken hiçbir olay kaydedilmez: karede sıfır iş
        SODIUM = net.fabricmc.loader.api.FabricLoader.getInstance().isModLoaded("sodium");
        root = hybridDir.resolve("horizon");
        io = Executors.newSingleThreadExecutor(r -> {
            Thread t = new Thread(r, "HybridEngine-Ufuk-IO");
            t.setDaemon(true);
            t.setPriority(Thread.MIN_PRIORITY);
            return t;
        });
        ClientChunkEvents.CHUNK_LOAD.register(Horizon::onChunkLoad);
        ClientPlayConnectionEvents.JOIN.register((h, s, mc) -> onJoin(mc));
        // Tek oyunculuda DISCONNECT Netty iş parçacığında gelir: GL çağrısı orada JVM'i düşürür (çıkışta çökme).
        // Kapanış render thread'ine taşınır.
        ClientPlayConnectionEvents.DISCONNECT.register((h, mc) -> {
            if (RenderSystem.isOnRenderThread()) closeWorld(false);
            else {
                HorizonStore was = store;  // sıradaki iş geç çalışırsa yeni dünyanın deposunu kapatmasın
                mc.execute(() -> {
                    if (store == was) closeWorld(false);
                });
            }
        });
        ClientTickEvents.END_CLIENT_TICK.register(Horizon::tick);
        // kapanışta G/Ç iş parçacığı (daemon) beklenmez: son değişiklikler burada eşzamanlı yazılır
        ClientLifecycleEvents.CLIENT_STOPPING.register(mc -> closeWorld(true));
    }

    private static void onJoin(Minecraft mc) {
        int user = mc.options.renderDistance().get();
        int rd = cfg.sessionRenderDistance(user);
        if (rd != user) {
            HybridEngineClient.sessionRenderDistance(mc, rd);
            LOG.info("Uzak Ufuk: gercek gorus mesafesi bu oturumda " + user + " -> " + rd + " chunk (ufuk "
                    + cfg.distance() + ")");
        }
    }

    /** Dünya/boyut değişince doğru depoyu seçer (render thread). */
    private static HorizonStore storeFor(ClientLevel level) {
        if (level.dimensionType().hasCeiling()) {  // Nether: üst sınır tavan, ufuk anlamsız
            // Önceki boyutun (Overworld) deposu bırakılır; yoksa Nether'da Overworld ufku ve uzatılmış sis çizilirdi.
            if (store != null) closeWorld(false);
            return null;
        }
        String key = worldId(Minecraft.getInstance()) + "/" + level.dimension().location().toString().replaceAll("[^a-zA-Z0-9._-]", "_");
        if (store != null && key.equals(storeKey)) return store;
        closeWorld(false);
        storeKey = key;
        store = new HorizonStore(root.resolve(key));
        HorizonRenderer.reset();
        LOG.info("Uzak Ufuk deposu: " + key);
        return store;
    }

    private static String worldId(Minecraft mc) {
        MinecraftServer sp = mc.getSingleplayerServer();
        if (sp != null) {
            Path w = sp.getWorldPath(LevelResource.ROOT).toAbsolutePath().normalize();
            return "tek-" + safe(w.getFileName() == null ? "dunya" : w.getFileName().toString());
        }
        ServerData sd = mc.getCurrentServer();
        // sunucu adresi dosya adında açık yazılmaz (kısa özet)
        return "sunucu-" + hash(sd == null ? "bilinmeyen" : sd.ip.toLowerCase(Locale.ROOT));
    }

    private static String safe(String s) {
        String t = s.replaceAll("[^a-zA-Z0-9._-]", "_");
        return (t.length() > 40 ? t.substring(0, 40) : t) + "-" + hash(s).substring(0, 6);
    }

    private static String hash(String s) {
        try {
            byte[] d = MessageDigest.getInstance("SHA-256").digest(s.getBytes(StandardCharsets.UTF_8));
            return HexFormat.of().formatHex(d, 0, 6);
        } catch (Exception e) {
            return Integer.toHexString(s.hashCode());
        }
    }

    private static void closeWorld(boolean sync) {
        HorizonStore s = store;
        store = null;
        storeKey = "";
        HorizonRenderer.reset();
        if (s == null || io == null) return;
        if (sync) save(s, true);
        else io.execute(() -> save(s, true));
    }

    private static void save(HorizonStore s, boolean log) {
        try {
            int n = s.saveDirty();
            if (log && n > 0) LOG.info("Uzak Ufuk: " + n + " bolge kaydedildi (" + s.dir().getFileName() + ")");
        } catch (Exception e) {
            LOG.warn("Uzak Ufuk kaydedilemedi: " + e);
        }
    }

    private static void tick(Minecraft mc) {
        if (failed || mc.level == null) return;
        HorizonStore s = storeFor(mc.level);
        if (s == null || mc.player == null) return;
        ticks++;
        if (ticks % SAVE_EVERY_TICKS == 0) io.execute(() -> save(s, false));
        if (ticks % 20 == 0) requestRegions(s, mc.player.getBlockX(), mc.player.getBlockZ());
    }

    // Ufuk yarıçapındaki bölgeleri diskten bir kez yükler; uzaktakileri bellekten atar.
    private static void requestRegions(HorizonStore s, int bx, int bz) {
        int span = HorizonRegion.CELLS * HorizonRegion.CELL_BLOCKS;  // 512 blok
        int r = (int) Math.ceil(horizonBlocks() / span);
        int crx = Math.floorDiv(bx, span), crz = Math.floorDiv(bz, span);
        for (int dz = -r; dz <= r; dz++) {
            for (int dx = -r; dx <= r; dx++) {
                int rx = crx + dx, rz = crz + dz;
                if (!s.requestLoad(rx, rz)) continue;
                io.execute(() -> {
                    if (store == s) s.load(rx, rz);
                });
            }
        }
        if (ticks % 600 == 0) io.execute(() -> {
            save(s, false);
            s.evictBeyond(crx, crz, r + 2);
        });
    }

    /** Chunk istemciye yüklendi (render thread): 4x4 blokluk 16 hücreye özetlenir. */
    private static void onChunkLoad(ClientLevel level, LevelChunk chunk) {
        if (failed) return;
        try {
            HorizonStore s = storeFor(level);
            if (s == null) return;
            int bx0 = chunk.getPos().getMinBlockX(), bz0 = chunk.getPos().getMinBlockZ();
            int minY = level.getMinY();
            for (int cz = 0; cz < 4; cz++) {
                for (int cx = 0; cx < 4; cx++) {
                    int lx = cx * 4 + 2, lz = cz * 4 + 2;
                    int y = chunk.getHeight(Heightmap.Types.MOTION_BLOCKING, lx, lz);
                    if (y < minY) continue;  // boş sütun ya da yükseklik haritası yok
                    BlockState st = chunk.getBlockState(POS.set(bx0 + lx, y, bz0 + lz));
                    if (st.isAir()) continue;
                    int rgb = colorOf(level, chunk, st, y);
                    if (rgb < 0) continue;
                    s.setCell((bx0 >> 2) + cx, (bz0 >> 2) + cz, y, rgb);
                }
            }
            sampledChunks++;
        } catch (Throwable t) {
            fail("ornekleme", t);
        }
    }

    // Harita rengi; çimen, yaprak ve su biyom rengiyle. Doku ortalamasına yaklaşsın diye hafif koyultulur.
    private static int colorOf(ClientLevel level, LevelChunk chunk, BlockState st, int y) {
        BlockState above = chunk.getBlockState(POS.setY(y + 1));
        POS.setY(y);
        if (above.is(Blocks.SNOW)) return 0xF0F4F8;
        if (st.getFluidState().is(FluidTags.WATER) && !st.isSolidRender()) {
            Biome b = level.getBiome(POS).value();
            return scale(b.getWaterColor(), 0.80f);
        }
        if (st.is(Blocks.GRASS_BLOCK)) {
            Biome b = level.getBiome(POS).value();
            return scale(b.getGrassColor(POS.getX(), POS.getZ()), 0.66f);
        }
        if (st.is(BlockTags.LEAVES)) {
            Biome b = level.getBiome(POS).value();
            return scale(b.getFoliageColor(), 0.60f);
        }
        MapColor mc = st.getMapColor(chunk, POS);
        if (mc == MapColor.NONE) return -1;
        return scale(mc.col, 0.86f);
    }

    private static int scale(int rgb, float f) {
        int r = (int) (((rgb >> 16) & 255) * f), g = (int) (((rgb >> 8) & 255) * f), b = (int) ((rgb & 255) * f);
        return (r << 16) | (g << 8) | b;
    }

    /** FogRendererHorizonMixin: bu karenin sis rengi ve mesafeleri (uzatılmış hali). */
    public static void captureFog(float r, float g, float b, float a, float start, float end, float eStart, float eEnd) {
        fogR = r;
        fogG = g;
        fogB = b;
        fogA = a;
        fogStart = start;
        fogEnd = end;
        envStart = eStart;
        envEnd = eEnd;
    }

    /** LevelRendererMixin (renderLevel başı): vanilla yolu için matrisler. */
    public static void captureView(Matrix4fc view, Matrix4fc projection, double x, double y, double z) {
        if (!active() || SODIUM) return;
        V_VIEW.set(view);
        V_PROJ.set(projection);
        V_CAM.set(x, y, z);
    }

    /** Vanilla opak grup (ChunkSectionsToRender.renderGroup başı), yalnız Sodium yokken (ör. PPL Android). */
    public static void frameVanilla(RenderTarget target) {
        if (SODIUM) return;
        frame(V_PROJ, V_VIEW, V_CAM.x, V_CAM.y, V_CAM.z, target);
    }

    /** Opak teren geçişinden hemen önce (Sodium: SodiumWorldRendererMixin, vanilla: frameVanilla). */
    public static void frame(Matrix4fc projection, Matrix4fc modelView, double x, double y, double z, RenderTarget target) {
        if (!active()) return;
        Minecraft mc = Minecraft.getInstance();
        if (mc.level == null) return;
        try {
            HorizonRenderer.frame(store, projection, modelView, x, y, z, target, mc);
        } catch (Throwable t) {
            fail("cizim", t);
        }
    }
}
