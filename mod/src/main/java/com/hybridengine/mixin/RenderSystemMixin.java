package com.hybridengine.mixin;

import com.hybridengine.PresentCap;
import com.llamalad7.mixinextras.injector.v2.WrapWithCondition;
import com.mojang.blaze3d.systems.RenderSystem;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/** Sunum sınırı: swap yalnızca ekran tazeleme hızında (PresentCap). Olay yoklaması ve kare sonu işleri aynen sürer. */
@Mixin(RenderSystem.class)
public abstract class RenderSystemMixin {
    @WrapWithCondition(method = "flipFrame", at = @At(value = "INVOKE", target = "Lorg/lwjgl/glfw/GLFW;glfwSwapBuffers(J)V"))
    private static boolean hybridengine$capSwap(long window) {
        return PresentCap.shouldSwap(window);
    }
}
