package com.hybridengine.mixin;

import com.hybridengine.CullSlot;
import com.hybridengine.EntityCuller;
import com.hybridengine.HybridFlags;
import com.hybridengine.ItemClump;
import com.hybridengine.PlayerCuller;
import com.hybridengine.core.PlayerLodPolicy;
import com.llamalad7.mixinextras.injector.ModifyReturnValue;
import com.llamalad7.mixinextras.sugar.Local;

import net.minecraft.client.renderer.culling.Frustum;
import net.minecraft.client.renderer.entity.EntityRenderer;
import net.minecraft.client.renderer.entity.state.EntityRenderState;
import net.minecraft.client.renderer.entity.state.ItemEntityRenderState;
import net.minecraft.client.renderer.entity.state.PlayerRenderState;
import net.minecraft.world.entity.Entity;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/**
 * Madde 3: AVX2 maskesi gizli diyorsa vanilla testi (AABB şişirme tahsisi + JOML testi) hiç çalışmaz.
 * Oyuncu kesme: diğer oyuncular AVX2 frustum toplu testine girer; frustum içindekiler için bulundukları 16³ section'ların
 * Sodium görünürlük grafiğinde (mağara/occlusion) görünür olup olmadığına bakılır. false = model, zırh, eldeki eşya,
 * pelerin, isim etiketi ve gölge bu karede hiç çizilmez.
 * Madde 4 için: vanilla'nın görünür dediği her entity'nin karesi işaretlenir.
 * Madde 6: yer item gölgesi kapalı; baskı >= 2'de 8 bloktan uzak tüm gölgeler kapalı.
 * 7.1.1 oyuncu LOD: uzak oyuncunun gölgesi (altındaki blokları tek tek tarar) kapalı, eşik {@link PlayerLodPolicy}.
 */
@Mixin(EntityRenderer.class)
public abstract class EntityRendererMixin {
    @Inject(method = "shouldRender", at = @At("HEAD"), cancellable = true)
    private void hybridengine$batchCull(Entity entity, Frustum frustum, double x, double y, double z,
                                        CallbackInfoReturnable<Boolean> cir) {
        if (EntityCuller.hidden(entity) || PlayerCuller.occluded(entity)) cir.setReturnValue(false);
    }

    @ModifyReturnValue(method = "shouldRender", at = @At("RETURN"))
    private boolean hybridengine$markSeen(boolean visible, @Local(argsOnly = true) Entity entity) {
        if (visible) ((CullSlot) entity).hybridengine$setSeenFrame(HybridFlags.frame);
        // 7.5 yığın sınırı: görünür sayılıp (tick dondurma işareti alır) ama çizilmez.
        return visible && !ItemClump.skip(entity);
    }

    @ModifyReturnValue(method = "getShadowRadius", at = @At("RETURN"))
    private float hybridengine$shadow(float radius, @Local(argsOnly = true) EntityRenderState state) {
        if (radius <= 0f) return radius;
        if (HybridFlags.playerLod && state instanceof PlayerRenderState
                && (PlayerLodPolicy.cuts(state.distanceToCameraSq, HybridFlags.pressure) & PlayerLodPolicy.SHADOW) != 0) return 0f;
        if (!HybridFlags.itemShadow) return radius;
        if (state instanceof ItemEntityRenderState) return 0f;
        return HybridFlags.pressure >= 2 && state.distanceToCameraSq > 64.0 ? 0f : radius;
    }
}
