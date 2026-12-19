package com.hybridengine.mixin;

import com.hybridengine.horizon.Horizon;

import net.minecraft.client.renderer.chunk.ChunkSectionLayerGroup;
import net.minecraft.client.renderer.chunk.ChunkSectionsToRender;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * 7.5 Uzak Ufuk, Sodium'suz yol (ör. PPL Android kategorileri): vanilla opak teren grubundan hemen önce ufuk çizilir.
 * Sodium yüklüyse çizim SodiumWorldRendererMixin'den gelir, burası hiçbir şey yapmaz.
 */
@Mixin(ChunkSectionsToRender.class)
public abstract class ChunkSectionsHorizonMixin {
    @Inject(method = "renderGroup", at = @At("HEAD"))
    private void hybridengine$horizon(ChunkSectionLayerGroup group, CallbackInfo ci) {
        if (group == ChunkSectionLayerGroup.OPAQUE && Horizon.active()) Horizon.frameVanilla(group.outputTarget());
    }
}
