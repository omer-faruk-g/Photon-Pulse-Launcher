package com.hybridengine.render.mixin;

import com.hybridengine.FrameProfile;
import com.hybridengine.HybridEngineClient;
import com.hybridengine.PresentCap;
import com.hybridengine.render.DynamicRes;
import com.hybridengine.render.RenderScale;
import com.hybridengine.render.WorldTarget;
import com.llamalad7.mixinextras.injector.wrapoperation.Operation;
import com.llamalad7.mixinextras.injector.wrapoperation.WrapOperation;
import com.mojang.blaze3d.pipeline.RenderTarget;

import net.minecraft.client.DeltaTracker;
import net.minecraft.client.Minecraft;
import net.minecraft.client.renderer.GameRenderer;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/**
 * 6.4: render() içindeki renderLevel çağrısı ölçekli dünya hedefine yönlendirilir; sonra CAS ile ana hedefe büyütülür.
 * Ardından gelen entity outline, post efekt ve GUI tam çözünürlükte kalır. Ölçek %100'de vanilla yol (ek iş yok).
 */
@Mixin(GameRenderer.class)
public abstract class GameRendererScaleMixin {
    @WrapOperation(method = "render", at = @At(value = "INVOKE",
            target = "Lnet/minecraft/client/renderer/GameRenderer;renderLevel(Lnet/minecraft/client/DeltaTracker;)V"))
    private void hybridengine$scaledWorld(GameRenderer self, DeltaTracker delta, Operation<Void> original) {
        if (FrameProfile.ON) FrameProfile.mark(FrameProfile.PRE);
        // Ultra Benchmark: ekrana gitmeyecek karede dünya hiç hazırlanmaz; kare süresi telemetrisi yine yazılır.
        if (PresentCap.skipLevelNow(Minecraft.getInstance().getWindow().getWindow())) {
            HybridEngineClient.levelSkipped();
            if (FrameProfile.ON) FrameProfile.mark(FrameProfile.WORLD);
            return;
        }
        RenderTarget main = Minecraft.getInstance().getMainRenderTarget();  // henüz aktif değil: gerçek ana hedef
        DynamicRes.frame(Minecraft.getInstance(), RenderScale.percent);  // 7.8: yalnızca gerçek dünya kareleri
        if (!WorldTarget.begin(main, RenderScale.effective())) {
            original.call(self, delta);
            if (FrameProfile.ON) FrameProfile.mark(FrameProfile.WORLD);
            return;
        }
        try {
            original.call(self, delta);
        } finally {
            if (FrameProfile.ON) FrameProfile.mark(FrameProfile.WORLD);
            // Ultra Benchmark: ekrana gitmeyecek karede büyütme atlanır (ana hedefi okuyan olmaz); hedef yine kapanır.
            if (PresentCap.skipUpscaleNow(Minecraft.getInstance().getWindow().getWindow())) WorldTarget.active = false;
            else WorldTarget.end(main, RenderScale.cas, RenderScale.sharpness);
            if (FrameProfile.ON) FrameProfile.mark(FrameProfile.POST);
        }
    }
}
