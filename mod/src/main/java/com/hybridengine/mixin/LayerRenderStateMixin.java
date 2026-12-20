package com.hybridengine.mixin;

import com.hybridengine.HybridFlags;

import net.minecraft.client.renderer.item.ItemStackRenderState;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.ModifyVariable;

/** Madde 10: uzak entity'nin elindeki / üstündeki eşyaların büyü parlaması (glint) kapatılır. Tahsis yok. */
@Mixin(ItemStackRenderState.LayerRenderState.class)
public abstract class LayerRenderStateMixin {
    @ModifyVariable(method = "setFoilType", at = @At("HEAD"), argsOnly = true)
    private ItemStackRenderState.FoilType hybridengine$noFarGlint(ItemStackRenderState.FoilType type) {
        return (HybridFlags.farEntity || com.hybridengine.ParallelExtract.workerFar()) ? ItemStackRenderState.FoilType.NONE : type;
    }
}
