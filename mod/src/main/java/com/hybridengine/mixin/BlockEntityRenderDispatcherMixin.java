package com.hybridengine.mixin;

import com.hybridengine.BlockEntityPruner;

import net.minecraft.client.renderer.MultiBufferSource;
import net.minecraft.client.renderer.blockentity.BlockEntityRenderDispatcher;
import net.minecraft.world.level.block.entity.BlockEntity;

import com.mojang.blaze3d.vertex.PoseStack;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** Madde 5: vanilla ve Sodium BE çizimini bu dağıtıcı üzerinden yapar; budanan BE hiç çizilmez. */
@Mixin(BlockEntityRenderDispatcher.class)
public abstract class BlockEntityRenderDispatcherMixin {
    @Inject(method = "render", at = @At("HEAD"), cancellable = true)
    private void hybridengine$prune(BlockEntity be, float partialTick, PoseStack pose, MultiBufferSource buffers,
                                    CallbackInfo ci) {
        if (BlockEntityPruner.skip(be)) ci.cancel();
    }
}
