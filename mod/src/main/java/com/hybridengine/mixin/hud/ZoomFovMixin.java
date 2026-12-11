package com.hybridengine.mixin.hud;

import com.hybridengine.hud.OpticZoom;

import net.minecraft.client.Camera;
import net.minecraft.client.renderer.GameRenderer;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/** v3.3 Akıcı Optik Zoom: dünya FOV'u (el modeli FOV'u değişmez). Yalnızca hud.zoom=true iken uygulanır. */
@Mixin(GameRenderer.class)
public abstract class ZoomFovMixin {
    @Inject(method = "getFov", at = @At("RETURN"), cancellable = true)
    private void hybridengine$zoomFov(Camera camera, float partialTick, boolean useFovSetting, CallbackInfoReturnable<Float> cir) {
        if (!useFovSetting) return;
        float z = OpticZoom.update();
        if (z > 1.0005f) cir.setReturnValue(cir.getReturnValueF() / z);
    }
}
