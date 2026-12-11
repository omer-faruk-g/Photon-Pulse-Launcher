package com.hybridengine;

import java.nio.ByteBuffer;
import java.util.function.Consumer;

import com.hybridengine.mixin.ClientLevelAccessor;
import com.hybridengine.mixin.EntityLookupAccessor;
import com.hybridengine.mixin.EntitySectionManagerAccessor;
import com.hybridengine.mixin.FrustumAccessor;

import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.renderer.culling.Frustum;
import net.minecraft.world.entity.Entity;
import net.minecraft.world.entity.ExperienceOrb;
import net.minecraft.world.entity.Leashable;
import net.minecraft.world.entity.LivingEntity;
import net.minecraft.world.entity.animal.HappyGhast;
import net.minecraft.world.entity.animal.sniffer.Sniffer;
import net.minecraft.world.entity.boss.enderdragon.EnderDragon;
import net.minecraft.world.entity.item.ItemEntity;
import net.minecraft.world.entity.monster.Illusioner;
import net.minecraft.world.entity.player.Player;
import net.minecraft.world.entity.projectile.AbstractArrow;
import net.minecraft.world.phys.AABB;

import org.joml.Matrix4f;
import org.joml.Vector4f;

/**
 * Madde 3 + 4: kare başında tüm uygun entity kutuları tek SoA buffer'a yazılır, engine.dll AVX2 ile tek çağrıda
 * frustum testi yapar; EntityRenderer.shouldRender gizli entity'ler için vanilla yolunu (AABB tahsisi dahil) atlar.
 * Aynı görünürlük bilgisi, görüş dışındaki entity'lerin istemci tick'ini dondurmak için de kullanılır.
 * Tahsis yok: buffer'lar başlangıçta bir kez ayrılır; entity'ler fastutil map'in tahsissiz forEach'i ile gezilir.
 */
public final class EntityCuller {
    private EntityCuller() {}

    /** Kare başına en fazla kutu (16'nın katı). Fazlası vanilla yoluyla test edilir. */
    static final int CAPACITY = 8192;
    /** Kutu payı (blok): vanilla 0.5 şişirir, ejderha kafası takan canlılar +0.5. Fazlası güvenli tarafta kalır. */
    private static final double MARGIN = 1.0;
    private static final double FREEZE_NEAR_SQ = 16.0 * 16.0;  // bu mesafenin içi hiç dondurulmaz
    private static final double FREEZE_FAR_SQ = 64.0 * 64.0;   // bunun ötesi görünürlükten bağımsız dondurulur
    private static final long UNSEEN_FRAMES = 10;              // bu kadar kare görülmeyen entity dondurulabilir

    private static ByteBuffer frustumBuf, boxes, mask;
    private static int count;
    private static boolean ready;
    private static final Vector4f plane = new Vector4f();
    private static final Consumer<Entity> COLLECT = EntityCuller::collect;

    /** engine.dll yüklendikten sonra bir kez. */
    static void init() {
        frustumBuf = NativeBridge.allocateAligned(NativeBridge.FRUSTUM_BYTES);
        boxes = NativeBridge.allocateAligned(NativeBridge.boxesBytes(CAPACITY));
        mask = NativeBridge.allocateAligned(CAPACITY / 8);
        for (int p = 0; p < 8; p++) frustumBuf.putFloat((24 + p) * 4, 1f);  // kullanılmayan düzlem d=1 (her zaman içeride)
        ready = true;
    }

    /** LevelRenderer.collectVisibleEntities başı: frustum hazır, entity görünürlük döngüsü henüz başlamadı. */
    public static void beginFrame(Frustum f, ClientLevel level) {
        Matrix4f m = ((FrustumAccessor) f).hybridengine$matrix();
        HybridFlags.camX = f.getCamX();
        HybridFlags.camY = f.getCamY();
        HybridFlags.camZ = f.getCamZ();
        float[] pl = HybridFlags.planes;
        for (int p = 0; p < 6; p++) {
            m.frustumPlane(p, plane);  // JOML: normalize edilmiş, normal içeri bakar
            pl[p * 4] = plane.x;
            pl[p * 4 + 1] = plane.y;
            pl[p * 4 + 2] = plane.z;
            pl[p * 4 + 3] = plane.w;
            if (ready) {  // Frustum yerleşimi: nx[8] ny[8] nz[8] d[8]
                frustumBuf.putFloat(p * 4, plane.x);
                frustumBuf.putFloat((8 + p) * 4, plane.y);
                frustumBuf.putFloat((16 + p) * 4, plane.z);
                frustumBuf.putFloat((24 + p) * 4, plane.w);
            }
        }
        HybridFlags.planesValid = true;

        if (!ready || !HybridFlags.entityCull || level == null) return;
        PlayerCuller.beginFrame();
        count = 0;
        ((EntityLookupAccessor) ((EntitySectionManagerAccessor) ((ClientLevelAccessor) level)
                .hybridengine$entityStorage()).hybridengine$lookup()).hybridengine$byId().values().forEach(COLLECT);
        HybridFlags.cullValid = count > 0 && NativeBridge.cull(frustumBuf, boxes, count, mask) >= 0;
        if (HybridFlags.cullValid) HybridFlags.cullBoxes += count;
    }

    /** Kare sonu: maske geçersizleşir, kare sayacı ilerler. */
    static void endFrame() {
        HybridFlags.cullValid = false;
        HybridFlags.frame++;
    }

    private static void collect(Entity e) {
        if (count >= CAPACITY || !(cullable(e) || PlayerCuller.batchable(e))) return;
        AABB b = e.getBoundingBox();
        if (Double.isNaN(b.minX) || b.getSize() == 0) return;  // vanilla bu durumda başka kutu kullanır
        int i = count++;
        ByteBuffer bx = boxes;
        int axis = CAPACITY * 4;  // bir eksen dizisinin bayt uzunluğu
        bx.putFloat(i * 4, (float) (b.minX - MARGIN - HybridFlags.camX));
        bx.putFloat(axis + i * 4, (float) (b.minY - MARGIN - HybridFlags.camY));
        bx.putFloat(2 * axis + i * 4, (float) (b.minZ - MARGIN - HybridFlags.camZ));
        bx.putFloat(3 * axis + i * 4, (float) (b.maxX + MARGIN - HybridFlags.camX));
        bx.putFloat(4 * axis + i * 4, (float) (b.maxY + MARGIN - HybridFlags.camY));
        bx.putFloat(5 * axis + i * 4, (float) (b.maxZ + MARGIN - HybridFlags.camZ));
        ((CullSlot) e).hybridengine$setSlot(i, HybridFlags.frame);
    }

    /** Özel kültür kutusu olmayan, sık görülen türler. Oyuncular dahil değil (isim etiketi, kendi kamerası). */
    static boolean cullable(Entity e) {
        if (e instanceof ItemEntity || e instanceof ExperienceOrb || e instanceof AbstractArrow) return true;
        return e instanceof LivingEntity && !(e instanceof Player) && !(e instanceof EnderDragon)
                && !(e instanceof HappyGhast) && !(e instanceof Illusioner) && !(e instanceof Sniffer);
    }

    /**
     * shouldRender başında: true = bu karede kesin görünmez (vanilla testi atlanabilir).
     * Tasması bağlı entity'ler hariç: vanilla, tasma tutucusu görünürse entity'yi yine çizer.
     */
    public static boolean hidden(Entity e) {
        if (!HybridFlags.cullValid) return false;
        CullSlot s = (CullSlot) e;
        if (s.hybridengine$slotFrame() != HybridFlags.frame) return false;
        int i = s.hybridengine$slot();
        if ((mask.get(i >>> 3) & (1 << (i & 7))) != 0) return false;
        if (e instanceof Leashable l && l.isLeashed()) return false;
        HybridFlags.cullHidden++;
        return true;
    }

    /**
     * Madde 4: istemci tick'i atlanabilir mi? Yalnızca görsel durum (lerp, animasyon) donar; sunucu paketleri işlenmeye
     * devam eder ve entity görünür olunca lerp ile yetişir. Oyuncuyla ilişkili hiçbir şey dondurulmaz.
     */
    public static boolean shouldFreeze(Entity e) {
        if (!HybridFlags.tickFreeze || !cullable(e)) return false;
        Player p = Minecraft.getInstance().player;
        if (p == null || e.isVehicle() || e.isPassenger() || e == p.getVehicle()) return false;
        if (e instanceof Leashable l && l.isLeashed()) return false;
        if (e instanceof AbstractArrow a && a.getOwner() == p) return false;
        double d = e.distanceToSqr(p);
        if (d <= FREEZE_NEAR_SQ) return false;
        if (d <= FREEZE_FAR_SQ && HybridFlags.frame - ((CullSlot) e).hybridengine$seenFrame() <= UNSEEN_FRAMES) return false;
        HybridFlags.frozen++;
        return true;
    }
}
