package com.hybridengine.mixin;

import com.hybridengine.FrameGen;
import com.hybridengine.FrameProfile;
import com.hybridengine.PresentCap;
import com.hybridengine.render.RenderScale;

import com.llamalad7.mixinextras.injector.v2.WrapWithCondition;
import com.mojang.blaze3d.buffers.GpuBufferSlice;
import com.mojang.blaze3d.systems.CommandEncoder;
import com.mojang.blaze3d.textures.GpuTexture;

import net.minecraft.client.Camera;
import net.minecraft.client.DeltaTracker;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.Gui;
import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.client.gui.components.toasts.ToastManager;
import net.minecraft.client.gui.render.GuiRenderer;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.renderer.GameRenderer;
import net.minecraft.client.renderer.fog.FogRenderer;

import com.llamalad7.mixinextras.injector.wrapoperation.Operation;
import com.llamalad7.mixinextras.injector.wrapoperation.WrapOperation;
import org.joml.Vector4f;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Unique;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** 6.2: gerçek karenin başı = kare üretimi aday noktası 0 ve kamera zaman damgası. */
@Mixin(GameRenderer.class)
public abstract class GameRendererMixin {
    /** Bu karede GUI atlanacak mı (Ultra Benchmark, ekrana gitmeyen kare). */
    @Unique
    private static boolean hybridengine$skipGui;
    @Inject(method = "render", at = @At("HEAD"))
    private void hybridengine$frameStart(DeltaTracker delta, boolean renderLevel, CallbackInfo ci) {
        if (FrameProfile.ON) FrameProfile.frameStart();
        FrameGen.onRenderStart();
    }

    // renderLevel'in kendi TAIL kancalarından (6.4 büyütme dahil) sonra.
    @Inject(method = "render", at = @At(value = "INVOKE", shift = At.Shift.AFTER,
            target = "Lnet/minecraft/client/renderer/GameRenderer;renderLevel(Lnet/minecraft/client/DeltaTracker;)V"))
    private void hybridengine$levelDone(DeltaTracker delta, boolean renderLevel, CallbackInfo ci) {
        FrameGen.onLevelPassDone();
    }

    /** GUI bölümünün başı: Ultra Benchmark'ta ekrana gitmeyecek karede HUD/tost/GuiRenderer atlanır. */
    @Inject(method = "render", at = @At(value = "INVOKE",
            target = "Lnet/minecraft/client/gui/render/state/GuiRenderState;reset()V"))
    private void hybridengine$decideGui(DeltaTracker delta, boolean renderLevel, CallbackInfo ci) {
        if (FrameProfile.ON) FrameProfile.mark(FrameProfile.LATE);
        hybridengine$skipGui = PresentCap.skipGuiNow(Minecraft.getInstance().getWindow().getWindow());
    }

    /** GUI öncesi ana hedef derinlik temizliği: GUI'si atlanan, ekrana gitmeyen karede gereksiz. */
    @WrapWithCondition(method = "render", at = @At(value = "INVOKE",
            target = "Lcom/mojang/blaze3d/systems/CommandEncoder;clearDepthTexture(Lcom/mojang/blaze3d/textures/GpuTexture;D)V"))
    private boolean hybridengine$guiDepthClear(CommandEncoder enc, GpuTexture depth, double value) {
        return !PresentCap.skipClearNow(Minecraft.getInstance().getWindow().getWindow());
    }

    /** renderLevel'daki el öncesi derinlik temizliği: Ultra Benchmark'ta ekrana gitmeyecek karede atlanır. */
    @WrapWithCondition(method = "renderLevel", at = @At(value = "INVOKE",
            target = "Lcom/mojang/blaze3d/systems/CommandEncoder;clearDepthTexture(Lcom/mojang/blaze3d/textures/GpuTexture;D)V"))
    private boolean hybridengine$handDepthClear(CommandEncoder enc, GpuTexture depth, double value) {
        return !PresentCap.skipWorldClearNow(Minecraft.getInstance().getWindow().getWindow());
    }

    @WrapWithCondition(method = "render", at = @At(value = "INVOKE",
            target = "Lnet/minecraft/client/gui/Gui;render(Lnet/minecraft/client/gui/GuiGraphics;Lnet/minecraft/client/DeltaTracker;)V"))
    private boolean hybridengine$hud(Gui gui, GuiGraphics g, DeltaTracker delta) {
        return !hybridengine$skipGui;
    }

    @WrapWithCondition(method = "render", at = @At(value = "INVOKE",
            target = "Lnet/minecraft/client/gui/Gui;renderSavingIndicator(Lnet/minecraft/client/gui/GuiGraphics;Lnet/minecraft/client/DeltaTracker;)V"))
    private boolean hybridengine$saveIndicator(Gui gui, GuiGraphics g, DeltaTracker delta) {
        return !(hybridengine$skipGui && PresentCap.skipSaveIndicator);
    }

    @WrapWithCondition(method = "render", at = @At(value = "INVOKE",
            target = "Lnet/minecraft/client/gui/components/toasts/ToastManager;render(Lnet/minecraft/client/gui/GuiGraphics;)V"))
    private boolean hybridengine$toasts(ToastManager toasts, GuiGraphics g) {
        return !hybridengine$skipGui;
    }

    @WrapWithCondition(method = "render", at = @At(value = "INVOKE",
            target = "Lnet/minecraft/client/gui/render/GuiRenderer;render(Lcom/mojang/blaze3d/buffers/GpuBufferSlice;)V"))
    private boolean hybridengine$guiDraw(GuiRenderer renderer, GpuBufferSlice fog) {
        return !hybridengine$skipGui;
    }

    @Unique
    private static Vector4f hybridengine$fogColor;

    /** Deneysel (PresentCap.skipSkyFog): ekrana gitmeyecek karede sis kurulumu atlanır, son sis rengi döner. */
    @WrapOperation(method = "renderLevel", at = @At(value = "INVOKE",
            target = "Lnet/minecraft/client/renderer/fog/FogRenderer;setupFog(Lnet/minecraft/client/Camera;IZLnet/minecraft/client/DeltaTracker;FLnet/minecraft/client/multiplayer/ClientLevel;)Lorg/joml/Vector4f;"))
    private Vector4f hybridengine$fog(FogRenderer fog, Camera cam, int rd, boolean thick, DeltaTracker delta, float dist,
            ClientLevel level, Operation<Vector4f> op) {
        Vector4f last = hybridengine$fogColor;
        if (last != null && PresentCap.skipSkyFogNow(Minecraft.getInstance().getWindow().getWindow())) return last;
        return hybridengine$fogColor = op.call(fog, cam, rd, thick, delta, dist, level);
    }

    /** benchmark.skyOnly: eldeki eşya / el dünyanın parçası sayılır, çizilmez. */
    @Inject(method = "renderItemInHand", at = @At("HEAD"), cancellable = true)
    private void hybridengine$skyOnlyHand(CallbackInfo ci) {
        if (RenderScale.skyOnly) ci.cancel();
    }
}
