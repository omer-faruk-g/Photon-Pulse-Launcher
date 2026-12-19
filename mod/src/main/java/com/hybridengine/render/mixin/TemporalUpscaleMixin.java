package com.hybridengine.render.mixin;

import com.hybridengine.render.RenderScale;
import com.hybridengine.render.TemporalUpscale;
import com.hybridengine.render.WorldTarget;
import com.llamalad7.mixinextras.injector.wrapoperation.Operation;
import com.llamalad7.mixinextras.injector.wrapoperation.WrapOperation;
import com.mojang.blaze3d.buffers.GpuBufferSlice;
import com.mojang.blaze3d.systems.CommandEncoder;
import com.mojang.blaze3d.textures.GpuTexture;

import net.minecraft.client.Minecraft;
import net.minecraft.client.renderer.GameRenderer;
import net.minecraft.client.renderer.PerspectiveProjectionMatrixBuffer;

import org.joml.Matrix4f;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/**
 * 7.5 temporal upscale: (1) dünya projeksiyonu tampona yazılmadan önce alt piksel kaydırması (aynı Matrix4f
 * LevelRenderer'a da gider; kesme frustumu ayrı matristir), (2) el için yapılan derinlik temizliğinde ölçekli dünya
 * tam çözünürlüğe çözülür ve temizlik ana hedefe yapılır: el ve ekran efektleri tam çözünürlükte, kaydırmasız çizilir.
 * Temporal kapalıyken iki kanca da yalnızca bir boolean denetimidir.
 */
@Mixin(GameRenderer.class)
public abstract class TemporalUpscaleMixin {
    @WrapOperation(method = "renderLevel", at = @At(value = "INVOKE",
            target = "Lnet/minecraft/client/renderer/PerspectiveProjectionMatrixBuffer;getBuffer(Lorg/joml/Matrix4f;)Lcom/mojang/blaze3d/buffers/GpuBufferSlice;"))
    private GpuBufferSlice hybridengine$jitter(PerspectiveProjectionMatrixBuffer buffer, Matrix4f proj,
                                              Operation<GpuBufferSlice> original) {
        if (WorldTarget.active) {
            Minecraft mc = Minecraft.getInstance();
            TemporalUpscale.jitter(proj, ((GameRenderer) (Object) this).getMainCamera(), mc.level);
        } else {
            TemporalUpscale.resolved = false;
        }
        return original.call(buffer, proj);
    }

    @WrapOperation(method = "renderLevel", at = @At(value = "INVOKE",
            target = "Lcom/mojang/blaze3d/systems/CommandEncoder;clearDepthTexture(Lcom/mojang/blaze3d/textures/GpuTexture;D)V"))
    private void hybridengine$resolveBeforeHand(CommandEncoder encoder, GpuTexture depth, double value,
                                                Operation<Void> original) {
        if (WorldTarget.active && TemporalUpscale.resolve(WorldTarget.main, RenderScale.cas, RenderScale.sharpness)) {
            original.call(encoder, WorldTarget.main.getDepthTexture(), value);
            return;
        }
        original.call(encoder, depth, value);
    }
}
