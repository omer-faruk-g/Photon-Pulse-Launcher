package com.hybridengine.mixin;

import com.hybridengine.BeInstancer;

import net.minecraft.client.renderer.MultiBufferSource;
import net.minecraft.client.renderer.RenderType;
import net.minecraft.client.renderer.Sheets;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** 7.5: vanilla sandık partisinin çizildiği anda (LevelRenderer ana geçişi) instanced sandıklar da çizilir. */
@Mixin(MultiBufferSource.BufferSource.class)
public abstract class BufferSourceMixin {
    @Inject(method = "endBatch(Lnet/minecraft/client/renderer/RenderType;)V", at = @At("HEAD"))
    private void hybridengine$flushChests(RenderType type, CallbackInfo ci) {
        if (type == Sheets.chestSheet()) BeInstancer.flush();
    }
}
