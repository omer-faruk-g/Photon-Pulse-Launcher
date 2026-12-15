package com.hybridengine.mixin.sodium;

import com.hybridengine.vkt.VktOutput;
import com.hybridengine.vkt.VktTerrain;
import com.llamalad7.mixinextras.sugar.Local;

import net.caffeinemc.mods.sodium.client.render.chunk.RenderSection;
import net.caffeinemc.mods.sodium.client.render.chunk.RenderSectionManager;
import net.caffeinemc.mods.sodium.client.render.chunk.compile.BuilderTaskOutput;
import net.caffeinemc.mods.sodium.client.render.chunk.compile.ChunkBuildOutput;
import net.caffeinemc.mods.sodium.client.render.chunk.data.BuiltSectionInfo;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

import java.util.ArrayList;

/** v7.1 hibrit Vulkan: Sodium'un derleme sonucu, bölüm silme ve yönetici yok etme olaylarını Vulkan havuzuna yansıtır. */
@Mixin(value = RenderSectionManager.class, remap = false)
public abstract class VktSectionManagerMixin {
    @Inject(method = "processChunkBuildResults", at = @At(value = "INVOKE", ordinal = 0,
            target = "Lnet/caffeinemc/mods/sodium/client/render/chunk/RenderSectionManager;updateSectionInfo(Lnet/caffeinemc/mods/sodium/client/render/chunk/RenderSection;Lnet/caffeinemc/mods/sodium/client/render/chunk/data/BuiltSectionInfo;)Z"))
    private void hybridengine$vktUpload(ArrayList<BuilderTaskOutput> results, CallbackInfoReturnable<Boolean> cir,
                                        @Local ChunkBuildOutput output) {
        RenderSection r = output.render;
        if (!VktTerrain.onBuilt(r.getChunkX(), r.getChunkY(), r.getChunkZ(), ((VktOutput) output).hybridengine$faces()))
            ((RenderSectionManager) (Object) this).scheduleRebuild(r.getChunkX(), r.getChunkY(), r.getChunkZ(), false);
    }

    @Inject(method = "onSectionRemoved", at = @At("HEAD"))
    private void hybridengine$vktRemoved(int x, int y, int z, CallbackInfo ci) {
        VktTerrain.onRemoved(x, y, z);
    }

    @Inject(method = "destroy", at = @At("HEAD"))
    private void hybridengine$vktDestroy(CallbackInfo ci) {
        VktTerrain.onManagerDestroyed();
    }
}
