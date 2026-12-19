package com.hybridengine.mixin;

import com.hybridengine.BeInstancer;
import com.mojang.blaze3d.vertex.PoseStack;

import net.minecraft.client.renderer.MultiBufferSource;
import net.minecraft.client.renderer.blockentity.ChestRenderer;
import net.minecraft.world.level.block.entity.BlockEntity;
import net.minecraft.world.phys.Vec3;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** 7.5: kapalı sandık / ender sandığı instanced çizime alınır; açık, kırılan ya da hareketli olan vanilla kalır. */
@Mixin(ChestRenderer.class)
public abstract class ChestRendererMixin {
    @Inject(method = "render(Lnet/minecraft/world/level/block/entity/BlockEntity;FLcom/mojang/blaze3d/vertex/PoseStack;Lnet/minecraft/client/renderer/MultiBufferSource;IILnet/minecraft/world/phys/Vec3;)V",
            at = @At("HEAD"), cancellable = true)
    private void hybridengine$instanced(BlockEntity be, float partialTick, PoseStack pose, MultiBufferSource buffers, int light,
                                        int overlay, Vec3 camera, CallbackInfo ci) {
        if (BeInstancer.capture(be, partialTick, pose, buffers, light)) ci.cancel();
    }
}
