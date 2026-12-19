package com.hybridengine.mixin;

import com.hybridengine.HybridFlags;
import com.hybridengine.core.MobLodPolicy;
import com.llamalad7.mixinextras.injector.ModifyReturnValue;

import net.minecraft.client.renderer.entity.EntityRenderer;
import net.minecraft.client.renderer.entity.state.ArmedEntityRenderState;
import net.minecraft.client.renderer.entity.state.EntityRenderState;
import net.minecraft.client.renderer.entity.state.HumanoidRenderState;
import net.minecraft.client.renderer.entity.state.LivingEntityRenderState;
import net.minecraft.client.renderer.entity.state.PlayerRenderState;
import net.minecraft.world.item.ItemStack;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/**
 * 7.5 mob LOD: render durumu çıkarıldıktan hemen sonra, uzak (oyuncu olmayan) canlıların zırhı, eldeki eşyaları,
 * kafa eşyası ve isim etiketi durumdan silinir; katmanlar boş durum gördüğü için hiç çizim yapmaz. Durum nesnesi
 * entity'ler arasında yeniden kullanıldığından her kare yeniden çıkarılır: yakına gelen mob hemen tam görünür.
 */
@Mixin(EntityRenderer.class)
public abstract class EntityLodMixin {
    @ModifyReturnValue(method = "createRenderState(Lnet/minecraft/world/entity/Entity;F)Lnet/minecraft/client/renderer/entity/state/EntityRenderState;",
            at = @At("RETURN"))
    private EntityRenderState hybridengine$mobLod(EntityRenderState state) {
        if (!HybridFlags.mobLod || !(state instanceof LivingEntityRenderState s) || state instanceof PlayerRenderState) return state;
        int cut = MobLodPolicy.cuts(state.distanceToCameraSq, HybridFlags.pressure);
        if (cut == 0) return state;
        if ((cut & MobLodPolicy.DETAIL) != 0) {
            s.headItem.clear();
            s.wornHeadType = null;
            s.wornHeadProfile = null;
            if (s instanceof ArmedEntityRenderState a) {
                a.rightHandItem.clear();
                a.leftHandItem.clear();
            }
            if (s instanceof HumanoidRenderState h) {
                h.headEquipment = ItemStack.EMPTY;
                h.chestEquipment = ItemStack.EMPTY;
                h.legsEquipment = ItemStack.EMPTY;
                h.feetEquipment = ItemStack.EMPTY;
            }
        }
        if ((cut & MobLodPolicy.NAME) != 0) state.nameTag = null;
        HybridFlags.mobLodCut++;
        return state;
    }
}
