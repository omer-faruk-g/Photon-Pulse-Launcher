package com.hybridengine;

import java.util.List;

import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.player.AbstractClientPlayer;
import net.minecraft.world.entity.Entity;
import net.minecraft.world.entity.player.Player;
import net.minecraft.world.phys.AABB;

/**
 * Oyuncu kaynaklı parçacık kesici ve pelerin/elytra dondurma. Yalnızca görsel: hiçbir paket düşürülmez ya da
 * değiştirilmez, sunucuya giden hiçbir şeye dokunulmaz; parçacık nesnesi hiç oluşturulmaz.
 * <ul>
 * <li>Oyuncunun kendi tick'i (koşu tozu, iksir girdabı, yeme/kırılan eşya) ve entity olayları sırasında istenen
 * parçacıklar ParticleEngine.createParticle girişinde iptal edilir.</li>
 * <li>Oyuncuya bağlı izleyen yayıcılar (kritik vuruş, büyülü vuruş, totem) eklenmez.</li>
 * <li>İsteğe bağlı: sunucunun bir oyuncu kutusunun 1 blok yakınına gönderdiği parçacık paketi işlenirken
 * parçacıklar üretilmez (sunucu kozmetikleri, iz efektleri). Paketin kendisi normal şekilde alınır.</li>
 * </ul>
 * Kapsam sayacı yalnızca istemci dünyasında artar (tek oyunculu modda sunucu thread'i Player.tick'i paylaşır).
 * Yalnızca render thread'i.
 */
public final class PlayerFx {
    private PlayerFx() {}

    private static final double PACKET_MARGIN = 1.0;
    private static int depth;
    private static Player owner;

    /** Player.tick / LivingEntity.handleEntityEvent başı. */
    public static void enter(Entity e) {
        if (!(e instanceof Player p) || !(p.level() instanceof ClientLevel)) return;
        if (depth++ == 0) owner = p;
    }

    /** Aynı yöntemlerin dönüşü. */
    public static void exit(Entity e) {
        if (!(e instanceof Player p) || !(p.level() instanceof ClientLevel) || depth == 0) return;
        if (--depth == 0) owner = null;
    }

    /** Her istemci tick'i sonunda: bir istisna kapsamı açık bıraktıysa kendini toparlar. */
    static void reset() {
        depth = 0;
        owner = null;
    }

    private static boolean cut(Entity e) {
        if (!(e instanceof Player)) return false;
        return HybridFlags.playerParticlesSelf || e != Minecraft.getInstance().player;
    }

    /** ParticleEngine.createParticle başı: true = parçacık oluşturulmaz. */
    public static boolean dropParticle() {
        if (!HybridFlags.playerParticles || owner == null || !cut(owner)) return false;
        HybridFlags.playerParticlesDropped++;
        return true;
    }

    /** ParticleEngine.createTrackingEmitter başı: oyuncuya bağlı yayıcı (crit, büyülü vuruş, totem) eklenmez. */
    public static boolean dropEmitter(Entity e) {
        if (!HybridFlags.playerParticles || !cut(e)) return false;
        HybridFlags.playerParticlesDropped++;
        return true;
    }

    /** ClientPacketListener.handleParticleEvent başı (yalnızca render thread'inde çağrılır). */
    public static boolean dropPacket(double x, double y, double z) {
        if (!HybridFlags.playerParticles || !HybridFlags.playerParticlesPackets) return false;
        Minecraft mc = Minecraft.getInstance();
        ClientLevel level = mc.level;
        if (level == null) return false;
        List<AbstractClientPlayer> players = level.players();
        for (int i = 0, n = players.size(); i < n; i++) {
            AbstractClientPlayer p = players.get(i);
            if (!HybridFlags.playerParticlesSelf && p == mc.player) continue;
            AABB b = p.getBoundingBox();
            if (x >= b.minX - PACKET_MARGIN && x <= b.maxX + PACKET_MARGIN
                    && y >= b.minY - PACKET_MARGIN && y <= b.maxY + PACKET_MARGIN
                    && z >= b.minZ - PACKET_MARGIN && z <= b.maxZ + PACKET_MARGIN) {
                HybridFlags.playerParticlesDropped++;
                return true;
            }
        }
        return false;
    }
}
