package com.hybridengine.mixin;

import com.hybridengine.MobInstancer;
import com.llamalad7.mixinextras.injector.wrapoperation.Operation;
import com.llamalad7.mixinextras.injector.wrapoperation.WrapOperation;
import com.llamalad7.mixinextras.sugar.Local;
import com.mojang.blaze3d.vertex.PoseStack;
import com.mojang.blaze3d.vertex.VertexConsumer;

import net.minecraft.client.model.EntityModel;
import net.minecraft.client.renderer.MultiBufferSource;
import net.minecraft.client.renderer.RenderType;
import net.minecraft.client.renderer.entity.LivingEntityRenderer;
import net.minecraft.client.renderer.entity.state.LivingEntityRenderState;
import net.minecraft.client.renderer.entity.state.PlayerRenderState;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/**
 * 7.8 mob instancing: gövde modelinin vanilla CPU çizimi (model.renderToBuffer) yerine MobInstancer örnek kaydı.
 * Kayıt reddedilirse (oyuncu, overlay, renk tonu, standart dışı render tipi...) vanilla çağrı aynen yapılır.
 */
@Mixin(LivingEntityRenderer.class)
public abstract class LivingEntityInstancingMixin {
    @WrapOperation(method = "render(Lnet/minecraft/client/renderer/entity/state/LivingEntityRenderState;Lcom/mojang/blaze3d/vertex/PoseStack;Lnet/minecraft/client/renderer/MultiBufferSource;I)V",
            at = @At(value = "INVOKE", target = "Lnet/minecraft/client/model/EntityModel;renderToBuffer(Lcom/mojang/blaze3d/vertex/PoseStack;Lcom/mojang/blaze3d/vertex/VertexConsumer;III)V"))
    private void hybridengine$instanceBody(EntityModel<?> model, PoseStack pose, VertexConsumer vc, int light, int overlay, int color,
                                           Operation<Void> original, @Local(argsOnly = true) LivingEntityRenderState state,
                                           @Local(argsOnly = true) MultiBufferSource buffers, @Local RenderType type) {
        if (!(state instanceof PlayerRenderState) && !state.isInvisible && MobInstancer.inWorld) {
            @SuppressWarnings("unchecked")
            LivingEntityRenderer<?, LivingEntityRenderState, ?> self = (LivingEntityRenderer<?, LivingEntityRenderState, ?>) (Object) this;
            if (MobInstancer.capture(model, pose, type, self.getTextureLocation(state), light, overlay, color, buffers)) return;
        }
        original.call(model, pose, vc, light, overlay, color);
    }
}
