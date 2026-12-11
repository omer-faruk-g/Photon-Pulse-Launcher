package com.hybridengine;

import net.fabricmc.loader.api.FabricLoader;
import net.minecraft.client.Minecraft;
import net.minecraft.world.entity.Entity;
import net.minecraft.world.entity.player.Player;
import net.minecraft.world.phys.AABB;

/**
 * Görünmeyen oyuncuların çizimini kapatır (yalnızca istemci çizimi: paket, tick ve oyun durumu aynen işlenir).
 * <ol>
 * <li>Frustum: diğer oyuncular {@link EntityCuller}'ın AVX2 toplu testine eklenir (kamera dışındaysa çizilmez).</li>
 * <li>Sektör (parsel) görünürlüğü: frustum içindeki oyuncunun kutusunun değdiği 16x16x16 section'lardan hiçbiri
 * Sodium'un bu karedeki görünürlük grafiğinde yoksa (duvar, dağ, yer altı arkası) oyuncu çizilmez.</li>
 * </ol>
 * Sodium kendi entity elemesinde isim etiketi olan her entity'yi (yani tüm oyuncuları) her zaman çizer; bu sınıf o
 * istisnayı yalnızca diğer oyuncular için kaldırır. Sonuç: duvar arkasındaki oyuncunun isim etiketi de görünmez.
 * Her zaman çizilenler: yerel oyuncu, kamera entity'si, parlayan (glowing) oyuncular, 6 blok içindekiler ve
 * izleyici (spectator) modundayken herkes. Sodium 0.7.x yoksa yalnızca frustum aşaması çalışır.
 */
public final class PlayerCuller {
    private PlayerCuller() {}

    private static final double NEAR_SQ = 6.0 * 6.0;
    private static final boolean SODIUM = FabricLoader.getInstance().getModContainer("sodium")
            .map(c -> c.getMetadata().getVersion().getFriendlyString().startsWith("0.7."))
            .orElse(false);
    private static boolean sodiumBroken;
    private static Entity self, camera;

    /** EntityCuller.beginFrame içinden (render thread): bu karenin yerel oyuncusu ve kamera entity'si. */
    static void beginFrame() {
        Minecraft mc = Minecraft.getInstance();
        self = mc.player;
        camera = mc.getCameraEntity();
    }

    /** AVX2 frustum toplu testine girecek oyuncu mu? */
    static boolean batchable(Entity e) {
        return HybridFlags.playerCull && e instanceof Player && e != self && e != camera;
    }

    /** EntityRenderer.shouldRender başında: true = bu oyuncu bu karede kesin görünmez (section grafiğinde yok). */
    public static boolean occluded(Entity e) {
        if (!HybridFlags.playerCull || !SODIUM || sodiumBroken || !(e instanceof Player)) return false;
        Minecraft mc = Minecraft.getInstance();
        if (e == mc.player || e == mc.getCameraEntity()) return false;
        if (mc.player != null && mc.player.isSpectator()) return false;  // izleyici duvarların içinden görür
        if (mc.shouldEntityAppearGlowing(e)) return false;              // parlama çerçevesi duvar arkasından görünür
        if (HybridFlags.planesValid && e.distanceToSqr(HybridFlags.camX, HybridFlags.camY, HybridFlags.camZ) <= NEAR_SQ) {
            return false;
        }
        AABB b = e.getBoundingBox();
        if (Double.isNaN(b.minX)) return false;
        boolean visible;
        try {
            visible = SodiumVisibility.boxVisible(b.minX, b.minY, b.minZ, b.maxX, b.maxY, b.maxZ);
        } catch (RuntimeException | LinkageError ex) {
            sodiumBroken = true;  // beklenmeyen Sodium sürümü: özellik sessizce frustum aşamasına düşer
            HybridEngineClient.LOG.warn("Oyuncu kesme: Sodium gorunurluk sorgusu basarisiz, yalnizca frustum kullanilacak", ex);
            return false;
        }
        if (visible) return false;
        HybridFlags.playerHidden++;
        return true;
    }
}
