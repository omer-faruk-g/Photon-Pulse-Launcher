package com.hybridengine.mixin;

import com.hybridengine.FrameGen;
import com.hybridengine.FrameProfile;
import com.mojang.blaze3d.TracyFrameCapture;
import com.mojang.blaze3d.platform.Window;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** 6.2: gerçek swap anı (kare aralığı ve gerçek/sunulan sayaçları). */
@Mixin(Window.class)
public abstract class WindowMixin {
    @Inject(method = "updateDisplay", at = @At("HEAD"))
    private void hybridengine$swapStart(TracyFrameCapture capture, CallbackInfo ci) {
        if (FrameProfile.ON) FrameProfile.mark(FrameProfile.BLIT);
        FrameGen.onSwapStart();
    }

    @Inject(method = "updateDisplay", at = @At("TAIL"))
    private void hybridengine$swapped(TracyFrameCapture capture, CallbackInfo ci) {
        FrameGen.onSwap();
        if (FrameProfile.ON) FrameProfile.mark(FrameProfile.SWAP);
    }
}
