package com.hybridengine.mixin;

import java.util.Map;
import java.util.Queue;

import com.hybridengine.HybridFlags;
import com.hybridengine.ParticleCounter;
import com.hybridengine.PlayerFx;
import com.hybridengine.render.RenderScale;
import com.hybridengine.render.SkyOnlyLoad;

import net.minecraft.client.particle.Particle;
import net.minecraft.client.particle.ParticleEngine;
import net.minecraft.client.particle.ParticleRenderType;
import net.minecraft.core.BlockPos;
import net.minecraft.core.particles.ParticleOptions;
import net.minecraft.world.entity.Entity;
import net.minecraft.world.level.block.state.BlockState;

import org.spongepowered.asm.mixin.Final;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/**
 * Madde 7: baskı arttığında toplam parçacık sınırı ve blok kırma patlaması kesilir.
 * benchmark.skyOnly: parçacık tick'i durur; yeni parçacık ve izleyen yayıcı eklenmez (kuyruk büyümez).
 * Oyuncu parçacık kesici (PlayerFx): oyuncuya atfedilen parçacık nesnesi hiç oluşturulmaz (GC baskısı yok);
 * oyuncuya bağlı izleyen yayıcılar (kritik, büyülü vuruş, totem) eklenmez.
 */
@Mixin(ParticleEngine.class)
public abstract class ParticleEngineMixin {
    @Shadow @Final private Map<ParticleRenderType, Queue<Particle>> particles;

    @Inject(method = "tick", at = @At("HEAD"), cancellable = true)
    private void hybridengine$skyOnlyTick(CallbackInfo ci) {
        if (RenderScale.skyOnly) {
            SkyOnlyLoad.particleTickSkipped++;
            ci.cancel();
        }
    }

    @Inject(method = "createTrackingEmitter", at = @At("HEAD"), cancellable = true)
    private void hybridengine$skyOnlyEmitter(CallbackInfo ci) {
        if (RenderScale.skyOnly) ci.cancel();
    }

    @Inject(method = "createParticle", at = @At("HEAD"), cancellable = true)
    private void hybridengine$playerParticle(ParticleOptions options, double x, double y, double z, double xSpeed,
                                             double ySpeed, double zSpeed, CallbackInfoReturnable<Particle> cir) {
        if (PlayerFx.dropParticle()) cir.setReturnValue(null);
    }

    @Inject(method = "createTrackingEmitter(Lnet/minecraft/world/entity/Entity;Lnet/minecraft/core/particles/ParticleOptions;)V",
            at = @At("HEAD"), cancellable = true)
    private void hybridengine$playerEmitter(Entity entity, ParticleOptions options, CallbackInfo ci) {
        if (PlayerFx.dropEmitter(entity)) ci.cancel();
    }

    @Inject(method = "createTrackingEmitter(Lnet/minecraft/world/entity/Entity;Lnet/minecraft/core/particles/ParticleOptions;I)V",
            at = @At("HEAD"), cancellable = true)
    private void hybridengine$playerEmitterTimed(Entity entity, ParticleOptions options, int lifetime, CallbackInfo ci) {
        if (PlayerFx.dropEmitter(entity)) ci.cancel();
    }

    @Inject(method = "tick", at = @At("TAIL"))
    private void hybridengine$count(CallbackInfo ci) {
        HybridFlags.particleCount = 0;
        particles.forEach(ParticleCounter.SUM);
    }

    @Inject(method = "add", at = @At("HEAD"), cancellable = true)
    private void hybridengine$cap(Particle particle, CallbackInfo ci) {
        if (RenderScale.skyOnly || ParticleCounter.drop()) ci.cancel();
    }

    @Inject(method = "destroy", at = @At("HEAD"), cancellable = true)
    private void hybridengine$noBurst(BlockPos pos, BlockState state, CallbackInfo ci) {
        if (ParticleCounter.skipBurst()) ci.cancel();
    }
}
