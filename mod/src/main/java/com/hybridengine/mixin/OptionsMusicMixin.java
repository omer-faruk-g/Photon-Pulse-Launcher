package com.hybridengine.mixin;

import com.hybridengine.core.MusicLink;

import net.minecraft.client.Options;
import net.minecraft.sounds.SoundSource;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/**
 * v7.3 Müzik Merkezi: PPL müziği çalarken oyunun kendi müziği kısılır ya da susturulur. Seçenek değeri değişmez
 * (options.txt'e hiçbir şey yazılmaz); yalnızca hesaplanan son ses çarpılır. Köprü yoksa çarpan 1.
 */
@Mixin(Options.class)
public abstract class OptionsMusicMixin {
    @Inject(method = "getFinalSoundSourceVolume", at = @At("RETURN"), cancellable = true)
    private void hybridengine$pplMusic(SoundSource source, CallbackInfoReturnable<Float> cir) {
        float f = MusicLink.gameMusicFactor;
        if (source == SoundSource.MUSIC && f != 1f) cir.setReturnValue(cir.getReturnValueF() * f);
    }
}
