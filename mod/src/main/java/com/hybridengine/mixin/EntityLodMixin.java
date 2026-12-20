package com.hybridengine.mixin;

import com.hybridengine.MobLod;
import com.llamalad7.mixinextras.injector.ModifyReturnValue;

import net.minecraft.client.renderer.entity.EntityRenderer;
import net.minecraft.client.renderer.entity.state.EntityRenderState;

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
        return MobLod.apply(state);
    }
}
