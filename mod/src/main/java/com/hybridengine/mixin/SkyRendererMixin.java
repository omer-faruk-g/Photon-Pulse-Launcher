package com.hybridengine.mixin;

import com.hybridengine.render.RenderScale;
import com.mojang.blaze3d.vertex.PoseStack;

import net.minecraft.client.renderer.SkyRenderer;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * sky.disableStars: gece yıldız geçişi (render pass + dinamik uniform yazımı + 1500 dörtgenlik indeksli çizim)
 * atlanır. Dönüş matrisi güneş ve ayla ortak olduğundan (renderSunMoonAndStars) ona dokunulmaz: güneş/ay
 * hareketi vanilla kalır. Vanilla renderStars'ı yalnızca yıldız parlaklığı > 0 iken (gece) çağırır.
 */
@Mixin(SkyRenderer.class)
public abstract class SkyRendererMixin {
    @Inject(method = "renderStars", at = @At("HEAD"), cancellable = true)
    private void hybridengine$stars(float brightness, PoseStack poseStack, CallbackInfo ci) {
        if (RenderScale.disableStars) {
            RenderScale.starsSkipped++;
            ci.cancel();
        } else {
            RenderScale.starsDrawn++;
        }
    }
}
