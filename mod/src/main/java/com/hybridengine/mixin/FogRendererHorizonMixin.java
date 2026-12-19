package com.hybridengine.mixin;

import com.hybridengine.horizon.Horizon;
import com.llamalad7.mixinextras.sugar.Local;

import net.minecraft.client.Camera;
import net.minecraft.client.DeltaTracker;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.renderer.fog.FogData;
import net.minecraft.client.renderer.fog.FogRenderer;

import org.joml.Vector4f;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/**
 * 7.5 Uzak Ufuk: görüş mesafesi sisi gerçek mesafenin kenarından ufkun kenarına taşınır (yakın çevre sissiz kalır,
 * ufuk sise yumuşakça karışır). FogData alanları vanilla tamponu VE Sodium'un sis parametreleri okunmadan önce
 * değiştirilir (Sodium aynı yöntemde updateBuffer çağrısında okur). Su/lav/körlük gibi ortam sisi değişmez.
 * Ufuk çiziminin kullandığı sis değerleri de burada yakalanır. Ufuk kapalıyken tek bir dal.
 */
@Mixin(FogRenderer.class)
public abstract class FogRendererHorizonMixin {
    @Inject(method = "setupFog", at = @At(value = "INVOKE",
            target = "Lcom/mojang/blaze3d/systems/RenderSystem;getDevice()Lcom/mojang/blaze3d/systems/GpuDevice;"))
    private void hybridengine$horizonFog(Camera camera, int renderDistance, boolean thick, DeltaTracker delta, float darken,
                                         ClientLevel level, CallbackInfoReturnable<Vector4f> cir, @Local FogData fog,
                                         @Local Vector4f color) {
        if (!Horizon.active()) return;
        float end = Horizon.horizonBlocks();
        if (!thick && Horizon.extendFog() && end > fog.renderDistanceEnd) {
            fog.renderDistanceStart = Math.max(fog.renderDistanceStart, end - Math.max(64f, end * 0.4f));
            fog.renderDistanceEnd = end;
        }
        Horizon.captureFog(color.x, color.y, color.z, color.w, fog.renderDistanceStart, fog.renderDistanceEnd,
                fog.environmentalStart, fog.environmentalEnd);
    }
}
