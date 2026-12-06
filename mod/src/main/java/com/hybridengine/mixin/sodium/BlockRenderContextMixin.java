package com.hybridengine.mixin.sodium;

import com.hybridengine.HybridFlags;

import net.caffeinemc.mods.sodium.client.model.light.LightMode;
import net.caffeinemc.mods.sodium.client.render.frapi.render.AbstractBlockRenderContext;
import net.minecraft.core.BlockPos;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * 6.3 Uzak düz ışık: Sodium blok başına AO/ışık modunu prepareAoInfo'da seçer. Baskı >= 2 iken kameradan 24 bloktan
 * uzak section'lardaki bloklar FLAT ışıkla derlenir (yumuşak ışık köşe örneklemesi atlanır). Yalnızca o an derlenen
 * section'ları etkiler; zorunlu yeniden derleme yok. Sodium yoksa ya da 0.7.x değilse HybridMixinPlugin uygulamaz.
 */
@Mixin(value = AbstractBlockRenderContext.class, remap = false)
public abstract class BlockRenderContextMixin {
    @Shadow protected boolean useAmbientOcclusion;
    @Shadow protected LightMode defaultLightMode;
    @Shadow protected BlockPos pos;

    @Inject(method = "prepareAoInfo", at = @At("TAIL"))
    private void hybridengine$farFlatLight(boolean modelAo, CallbackInfo ci) {
        BlockPos p = pos;
        if (p != null && HybridFlags.farFlat(p.getX(), p.getY(), p.getZ())) {
            useAmbientOcclusion = false;
            defaultLightMode = LightMode.FLAT;
        }
    }
}
