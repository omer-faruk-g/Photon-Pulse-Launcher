package com.hybridengine.mixin;

import com.hybridengine.FrameGen;
import com.hybridengine.SelfTest;
import com.mojang.blaze3d.pipeline.RenderTarget;

import net.minecraft.client.Minecraft;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** 6.2: ana hedef ekrana kopyalanmadan hemen önce tam kare (GUI + el) alınır. */
@Mixin(RenderTarget.class)
public abstract class RenderTargetMixin {
    @Inject(method = "blitToScreen", at = @At("HEAD"))
    private void hybridengine$captureFinal(CallbackInfo ci) {
        RenderTarget self = (RenderTarget) (Object) this;
        if (self == Minecraft.getInstance().getMainRenderTarget()) {
            FrameGen.onFinal(self);
            SelfTest.onFinal(self);
        }
    }
}
