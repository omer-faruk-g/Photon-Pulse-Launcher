package com.hybridengine.mixin;

import com.hybridengine.PresentCap;
import com.llamalad7.mixinextras.injector.v2.WrapWithCondition;
import com.mojang.blaze3d.systems.CommandEncoder;
import com.mojang.blaze3d.textures.GpuTexture;

import net.minecraft.client.Minecraft;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/** Ultra Benchmark: ekrana gitmeyecek karede kare başı ana hedef temizliği atlanır (PresentCap.skipClearNow). */
@Mixin(Minecraft.class)
public abstract class MinecraftClearMixin {
    @WrapWithCondition(method = "runTick", at = @At(value = "INVOKE",
            target = "Lcom/mojang/blaze3d/systems/CommandEncoder;clearColorAndDepthTextures(Lcom/mojang/blaze3d/textures/GpuTexture;ILcom/mojang/blaze3d/textures/GpuTexture;D)V"))
    private boolean hybridengine$frameClear(CommandEncoder enc, GpuTexture color, int rgba, GpuTexture depth, double value) {
        return !PresentCap.skipClearNow(((Minecraft) (Object) this).getWindow().getWindow());
    }
}
