package com.hybridengine.mixin;

import com.hybridengine.FrameGen;
import com.hybridengine.render.RenderScale;

import net.minecraft.client.DeltaTracker;
import net.minecraft.client.renderer.GameRenderer;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** 6.2: gerçek karenin başı = kare üretimi aday noktası 0 ve kamera zaman damgası. */
@Mixin(GameRenderer.class)
public abstract class GameRendererMixin {
    @Inject(method = "render", at = @At("HEAD"))
    private void hybridengine$frameStart(DeltaTracker delta, boolean renderLevel, CallbackInfo ci) {
        FrameGen.onRenderStart();
    }

    // renderLevel'in kendi TAIL kancalarından (6.4 büyütme dahil) sonra.
    @Inject(method = "render", at = @At(value = "INVOKE", shift = At.Shift.AFTER,
            target = "Lnet/minecraft/client/renderer/GameRenderer;renderLevel(Lnet/minecraft/client/DeltaTracker;)V"))
    private void hybridengine$levelDone(DeltaTracker delta, boolean renderLevel, CallbackInfo ci) {
        FrameGen.onLevelPassDone();
    }

    /** benchmark.skyOnly: eldeki eşya / el dünyanın parçası sayılır, çizilmez. */
    @Inject(method = "renderItemInHand", at = @At("HEAD"), cancellable = true)
    private void hybridengine$skyOnlyHand(CallbackInfo ci) {
        if (RenderScale.skyOnly) ci.cancel();
    }
}
