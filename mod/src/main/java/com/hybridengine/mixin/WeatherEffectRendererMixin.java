package com.hybridengine.mixin;

import com.hybridengine.HybridFlags;
import com.llamalad7.mixinextras.injector.v2.WrapWithCondition;

import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.renderer.WeatherEffectRenderer;
import net.minecraft.core.particles.ParticleOptions;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/** Madde 7: baskı >= 2'de yağmur sıçrama/duman parçacıkları kesilir; yağmur sesi ve yağmur çizimi korunur. */
@Mixin(WeatherEffectRenderer.class)
public abstract class WeatherEffectRendererMixin {
    @WrapWithCondition(method = "tickRainParticles", at = @At(value = "INVOKE",
            target = "Lnet/minecraft/client/multiplayer/ClientLevel;addParticle(Lnet/minecraft/core/particles/ParticleOptions;DDDDDD)V"))
    private boolean hybridengine$rainSplash(ClientLevel level, ParticleOptions options, double x, double y, double z,
                                            double dx, double dy, double dz) {
        return !(HybridFlags.particles && HybridFlags.pressure >= 2);
    }
}
