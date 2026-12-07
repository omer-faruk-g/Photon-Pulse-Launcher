package com.hybridengine.mixin.sodiumextra;

import com.hybridengine.UltraOverhead;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Pseudo;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * Sodium Extra'nın FPS sayacı her karede örnek ekler, 500 ms'de bir son 5 s'nin tüm örneklerini sıralayıp %1/%0,1
 * düşük hesaplar (4000 FPS'de ~20000 örnek). Ultra Benchmark'ta ve Sodium Extra FPS katmanı kapalıyken (sonuç
 * görünmüyor) atlanır. Normal oyunda ya da katman açıkken aynen çalışır.
 */
@Pseudo
@Mixin(targets = "me.flashyreese.mods.sodiumextra.client.FrameCounter", remap = false)
public abstract class FrameCounterMixin {
    @Inject(method = "onFrame", at = @At("HEAD"), cancellable = true, remap = false)
    private void hybridengine$ultraSkip(CallbackInfo ci) {
        if (UltraOverhead.skipSodiumExtraCounter()) ci.cancel();
    }
}
