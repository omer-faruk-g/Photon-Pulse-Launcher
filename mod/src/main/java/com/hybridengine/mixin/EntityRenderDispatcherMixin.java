package com.hybridengine.mixin;

import com.hybridengine.HybridFlags;

import net.minecraft.client.renderer.MultiBufferSource;
import net.minecraft.client.renderer.entity.EntityRenderDispatcher;
import net.minecraft.world.entity.Entity;

import com.mojang.blaze3d.vertex.PoseStack;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * Madde 10: entity çizilirken kameraya uzaklığı (x, y, z kamera-göreli) glint budaması için işaretlenir.
 * 1.21.7'de render durumu (eldeki eşyaların foil tipi dahil) ve zırh katmanları bu çağrının içinde üretilir.
 */
@Mixin(EntityRenderDispatcher.class)
public abstract class EntityRenderDispatcherMixin {
    private static final double FAR_SQ = 32.0 * 32.0, FAR_PRESSURE_SQ = 12.0 * 12.0;

    @Inject(method = "render(Lnet/minecraft/world/entity/Entity;DDDFLcom/mojang/blaze3d/vertex/PoseStack;Lnet/minecraft/client/renderer/MultiBufferSource;I)V",
            at = @At("HEAD"))
    private void hybridengine$markFar(Entity entity, double x, double y, double z, float partialTick, PoseStack pose,
                                      MultiBufferSource buffers, int light, CallbackInfo ci) {
        if (!HybridFlags.glint) return;
        double d = x * x + y * y + z * z;
        HybridFlags.farEntity = d > (HybridFlags.pressure >= 2 ? FAR_PRESSURE_SQ : FAR_SQ);
    }

    @Inject(method = "render(Lnet/minecraft/world/entity/Entity;DDDFLcom/mojang/blaze3d/vertex/PoseStack;Lnet/minecraft/client/renderer/MultiBufferSource;I)V",
            at = @At("RETURN"))
    private void hybridengine$clearFar(Entity entity, double x, double y, double z, float partialTick, PoseStack pose,
                                       MultiBufferSource buffers, int light, CallbackInfo ci) {
        HybridFlags.farEntity = false;  // GUI / el eşyaları etkilenmesin
    }
}
