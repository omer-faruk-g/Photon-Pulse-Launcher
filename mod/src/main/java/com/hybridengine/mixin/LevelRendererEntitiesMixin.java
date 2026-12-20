package com.hybridengine.mixin;

import java.util.List;

import com.hybridengine.MobInstancer;
import com.hybridengine.ParallelExtract;
import com.mojang.blaze3d.vertex.PoseStack;

import net.minecraft.client.Camera;
import net.minecraft.client.DeltaTracker;
import net.minecraft.client.Minecraft;
import net.minecraft.client.renderer.LevelRenderer;
import net.minecraft.client.renderer.MultiBufferSource;
import net.minecraft.world.entity.Entity;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * 7.8: dünya varlık geçişinin başı ve sonu. Başta paralel durum çıkarımı (ParallelExtract) ve mob instancing kaydı
 * açılır; sonda instanced gövdeler tek seferde çizilir (MobInstancer.flush).
 */
@Mixin(LevelRenderer.class)
public abstract class LevelRendererEntitiesMixin {
    private static long hybridengine$t0;

    @Inject(method = "renderEntities", at = @At("HEAD"))
    private void hybridengine$entitiesStart(PoseStack pose, MultiBufferSource.BufferSource buffers, Camera camera, DeltaTracker delta,
                                            List<Entity> list, CallbackInfo ci) {
        hybridengine$t0 = System.nanoTime();
        Minecraft mc = Minecraft.getInstance();
        if (mc.level != null) ParallelExtract.prepare(list, camera, delta, mc.level.tickRateManager(), mc.getEntityRenderDispatcher());
        MobInstancer.inWorld = true;
    }

    @Inject(method = "renderEntities", at = @At("RETURN"))
    private void hybridengine$entitiesEnd(PoseStack pose, MultiBufferSource.BufferSource buffers, Camera camera, DeltaTracker delta,
                                          List<Entity> list, CallbackInfo ci) {
        MobInstancer.inWorld = false;
        MobInstancer.flush();
        MobInstancer.entityPass(System.nanoTime() - hybridengine$t0, list.size());
    }
}
