package com.hybridengine.mixin.hud;

import com.hybridengine.hud.OpticZoom;

import net.minecraft.client.MouseHandler;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.ModifyArg;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * v3.3 Akıcı Optik Zoom: yakınlaştırırken fare hassasiyeti yakınlığa göre düşer, tekerlek yakınlığı değiştirir
 * (o sırada hotbar kaymaz). Yalnızca hud.zoom=true iken uygulanır.
 */
@Mixin(MouseHandler.class)
public abstract class ZoomMouseMixin {
    @ModifyArg(method = "turnPlayer", index = 0,
            at = @At(value = "INVOKE", target = "Lnet/minecraft/client/player/LocalPlayer;turn(DD)V"))
    private double hybridengine$zoomYaw(double dx) {
        return dx * OpticZoom.sensitivity();
    }

    @ModifyArg(method = "turnPlayer", index = 1,
            at = @At(value = "INVOKE", target = "Lnet/minecraft/client/player/LocalPlayer;turn(DD)V"))
    private double hybridengine$zoomPitch(double dy) {
        return dy * OpticZoom.sensitivity();
    }

    @Inject(method = "onScroll", at = @At("HEAD"), cancellable = true)
    private void hybridengine$zoomScroll(long window, double xOffset, double yOffset, CallbackInfo ci) {
        if (OpticZoom.onScroll(yOffset)) ci.cancel();
    }
}
