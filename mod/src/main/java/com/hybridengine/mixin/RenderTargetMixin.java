package com.hybridengine.mixin;

import com.hybridengine.FrameGen;
import com.hybridengine.FrameProfile;
import com.hybridengine.PresentCap;
import com.hybridengine.SelfTest;
import com.mojang.blaze3d.pipeline.RenderTarget;

import net.minecraft.client.Minecraft;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * 6.2: ana hedef ekrana kopyalanmadan hemen önce tam kare (GUI + el) alınır. Ultra Benchmark'ta ekrana gitmeyecek
 * karede kopya atlanır (PresentCap.skipBlitNow); normal oyunda hiç atlanmaz.
 */
@Mixin(RenderTarget.class)
public abstract class RenderTargetMixin {
    @Inject(method = "blitToScreen", at = @At("HEAD"), cancellable = true)
    private void hybridengine$captureFinal(CallbackInfo ci) {
        RenderTarget self = (RenderTarget) (Object) this;
        Minecraft mc = Minecraft.getInstance();
        if (self == mc.getMainRenderTarget()) {
            if (FrameProfile.ON) FrameProfile.mark(FrameProfile.GUI);
            FrameGen.onFinal(self);
            SelfTest.onFinal(self);
            if (PresentCap.skipBlitNow(mc.getWindow().getWindow())) ci.cancel();
        }
    }
}
