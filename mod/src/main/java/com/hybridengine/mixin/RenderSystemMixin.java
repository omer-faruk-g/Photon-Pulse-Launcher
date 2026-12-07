package com.hybridengine.mixin;

import com.hybridengine.PresentCap;
import com.hybridengine.SharedFence;
import com.llamalad7.mixinextras.injector.v2.WrapWithCondition;
import com.mojang.blaze3d.systems.RenderSystem;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * Sunum sınırı: swap yalnızca ekran tazeleme hızında (PresentCap). Kare sonu işleri aynen sürer; olay yoklaması
 * yalnızca Ultra Benchmark'ta seyreltilir (PresentCap.shouldPoll), normal oyunda her karede iki kez çalışır.
 */
@Mixin(RenderSystem.class)
public abstract class RenderSystemMixin {
    @WrapWithCondition(method = "flipFrame", at = @At(value = "INVOKE", target = "Lorg/lwjgl/glfw/GLFW;glfwSwapBuffers(J)V"))
    private static boolean hybridengine$capSwap(long window) {
        return PresentCap.shouldSwap(window);
    }

    @WrapWithCondition(method = "flipFrame", at = @At(value = "INVOKE",
            target = "Lcom/mojang/blaze3d/systems/RenderSystem;pollEvents()V"))
    private static boolean hybridengine$decimatePoll() {
        return PresentCap.shouldPoll();
    }

    /** Kare sonu (DynamicUniforms/bulut döndürmelerinden sonra): bu karenin paylaşılan halka çiti (SharedFence). */
    @Inject(method = "flipFrame", at = @At("TAIL"))
    private static void hybridengine$sealFence(CallbackInfo ci) {
        SharedFence.seal();
    }
}
