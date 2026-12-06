package com.hybridengine.render.mixin;

import com.hybridengine.render.WorldTarget;
import com.llamalad7.mixinextras.injector.ModifyReturnValue;
import com.mojang.blaze3d.pipeline.RenderTarget;

import net.minecraft.client.Minecraft;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/** 6.4: dünya çizilirken (yalnızca WorldTarget.active) ana hedef yerine ölçekli hedef döner. */
@Mixin(Minecraft.class)
public abstract class MinecraftMainTargetMixin {
    @ModifyReturnValue(method = "getMainRenderTarget", at = @At("RETURN"))
    private RenderTarget hybridengine$scaledTarget(RenderTarget original) {
        return WorldTarget.active ? WorldTarget.scaled : original;
    }
}
