package com.hybridengine.mixin;

import com.hybridengine.SoundLimiter;

import net.minecraft.client.resources.sounds.SoundInstance;
import net.minecraft.client.sounds.SoundEngine;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/** Madde 11: aynı tick'te tekrarlanan aynı ses başlatılmaz (OpenAL kanalı ve miksaj yükü). */
@Mixin(SoundEngine.class)
public abstract class SoundEngineMixin {
    @Inject(method = "play", at = @At("HEAD"), cancellable = true)
    private void hybridengine$limit(SoundInstance sound, CallbackInfoReturnable<SoundEngine.PlayResult> cir) {
        if (SoundLimiter.drop(sound)) cir.setReturnValue(SoundEngine.PlayResult.NOT_STARTED);
    }
}
