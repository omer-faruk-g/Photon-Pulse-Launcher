package com.hybridengine.v26_4.mixin;

import com.hybridengine.v26_4.WorldScale;
import com.llamalad7.mixinextras.injector.wrapoperation.Operation;
import com.llamalad7.mixinextras.injector.wrapoperation.WrapOperation;
import com.mojang.blaze3d.pipeline.RenderTarget;

import net.minecraft.client.renderer.GameRenderer;

import org.spongepowered.asm.mixin.Final;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.injection.At;

/** Yalnızca dünya geçişi küçük hedefe çizilir; ekran görüntüsü, varlık ana hatları, efektler ve arayüz tam boyutta kalır. */
@Mixin(GameRenderer.class)
public abstract class GameRendererScaleMixin {
    @Shadow
    @Final
    private RenderTarget mainRenderTarget;
    @Shadow
    @Final
    private RenderTarget hud3DTarget;

    @WrapOperation(method = "render", at = @At(value = "INVOKE", target = "Lnet/minecraft/client/renderer/GameRenderer;renderLevel()V"))
    private void he$scaledLevel(GameRenderer self, Operation<Void> level) {
        if (!WorldScale.begin(mainRenderTarget, hud3DTarget)) {
            level.call(self);
            return;
        }
        try {
            level.call(self);
        } finally {
            WorldScale.end(mainRenderTarget, hud3DTarget);
        }
    }
}
