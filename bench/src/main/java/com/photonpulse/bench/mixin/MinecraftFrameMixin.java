package com.photonpulse.bench.mixin;

import com.photonpulse.bench.PplBench;

import net.minecraft.client.Minecraft;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** Her gerçek karenin başı: kare süresi burada ölçülür, kamera burada yola oturtulur (çizimden önce). */
@Mixin(Minecraft.class)
public abstract class MinecraftFrameMixin {
    @Inject(method = "runTick", at = @At("HEAD"))
    private void pplbench$frame(boolean tick, CallbackInfo ci) {
        PplBench.frame();
    }
}
