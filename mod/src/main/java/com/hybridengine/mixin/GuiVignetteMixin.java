package com.hybridengine.mixin;

import com.hybridengine.FrameGen;
import com.mojang.blaze3d.pipeline.RenderPipeline;

import net.minecraft.client.gui.Gui;
import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.resources.ResourceLocation;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

import com.llamalad7.mixinextras.injector.wrapoperation.Operation;
import com.llamalad7.mixinextras.injector.wrapoperation.WrapOperation;

/** 7.8.1 kare üretimi: tüm ekranı karartan vignette'in rengi ek kare gölgelendiricisine bildirilir. */
@Mixin(Gui.class)
public abstract class GuiVignetteMixin {
    @WrapOperation(method = "renderVignette", require = 0, at = @At(value = "INVOKE",
            target = "Lnet/minecraft/client/gui/GuiGraphics;blit(Lcom/mojang/blaze3d/pipeline/RenderPipeline;Lnet/minecraft/resources/ResourceLocation;IIFFIIIII)V"))
    private void hybridengine$vignette(GuiGraphics g, RenderPipeline pipeline, ResourceLocation tex, int x, int y, float u,
            float v, int w, int h, int texW, int texH, int color, Operation<Void> op) {
        op.call(g, pipeline, tex, x, y, u, v, w, h, texW, texH, color);
        FrameGen.onVignette(color, w, h);
    }
}
