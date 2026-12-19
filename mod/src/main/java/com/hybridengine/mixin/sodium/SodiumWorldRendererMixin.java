package com.hybridengine.mixin.sodium;

import com.hybridengine.FrameGen;
import com.hybridengine.GraphLock;
import com.hybridengine.HiZ;
import com.hybridengine.render.RenderScale;
import com.llamalad7.mixinextras.injector.v2.WrapWithCondition;
import com.llamalad7.mixinextras.sugar.Local;

import net.caffeinemc.mods.sodium.client.render.SodiumWorldRenderer;
import net.caffeinemc.mods.sodium.client.render.chunk.ChunkRenderMatrices;
import net.caffeinemc.mods.sodium.client.render.chunk.RenderSectionManager;
import net.caffeinemc.mods.sodium.client.render.viewport.Viewport;
import net.caffeinemc.mods.sodium.client.util.FogParameters;
import net.minecraft.client.Camera;
import net.minecraft.client.renderer.chunk.ChunkSectionLayerGroup;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * 6.1 Hi-Z: opak teren çizilince (entity ve yarı saydamdan önce) derinlikten Hi-Z kurulur ve section'lar test edilir.
 * Gizli bir section görünür olduysa Sodium'dan grafiği yeniden gezmesi istenir.
 * benchmark.skyOnly: kamera sabitken görünürlük/occlusion taraması (update) ve görünür section sprite animasyonu
 * (tickVisibleRenders) atlanır; derleme sonuçlarının işlenmesi ve upload (updateChunks/uploadChunks) aynen sürer.
 */
@Mixin(value = SodiumWorldRenderer.class, remap = false)
public abstract class SodiumWorldRendererMixin {
    @Shadow
    private FogParameters lastFogParameters;

    // v7.1 hibrit Vulkan arazi: Sodium'un opak geçişinden önce Vulkan'ın çizdiği tam küp yüzleri ana hedefe bindirilir
    // (renk + derinlik); Sodium kalan geometriyi aynı derinliğe karşı üstüne çizer. Hat kapalıyken tek bir dal.
    @Inject(method = "drawChunkLayer", at = @At("HEAD"))
    private void hybridengine$vktFrame(ChunkSectionLayerGroup group, ChunkRenderMatrices m, double x, double y, double z,
                                       CallbackInfo ci) {
        if (group != ChunkSectionLayerGroup.OPAQUE) return;
        // 7.5 Uzak Ufuk: gerçek mesafenin ötesi, gerçek araziden önce kendi derinliğiyle (sonra derinlik temizlenir)
        com.hybridengine.horizon.Horizon.frame(m.projection(), m.modelView(), x, y, z,
                net.caffeinemc.mods.sodium.client.render.chunk.terrain.DefaultTerrainRenderPasses.SOLID.getTarget());
        com.hybridengine.vkt.VktTerrain.frame(m, x, y, z, lastFogParameters);
    }

    @Inject(method = "drawChunkLayer", at = @At("TAIL"))
    private void hybridengine$hiz(ChunkSectionLayerGroup group, ChunkRenderMatrices m, double x, double y, double z,
                                  CallbackInfo ci) {
        if (group != ChunkSectionLayerGroup.OPAQUE) return;
        boolean regraph = HiZ.afterOpaque(m.projection(), m.modelView(), x, y, z);
        if (regraph || HiZ.regraph) {
            HiZ.regraph = false;
            ((SodiumWorldRenderer) (Object) this).scheduleTerrainUpdate();
        }
        FrameGen.point(1);  // 6.2 aday noktası: kare ortasına yakın
    }

    // Statik sahne kilidi: kamera değişimi eşiğin altındaysa grafik yeniden taranmaz (GraphLock).
    @WrapWithCondition(method = "setupTerrain", at = @At(value = "INVOKE",
            target = "Lnet/caffeinemc/mods/sodium/client/render/chunk/RenderSectionManager;markGraphDirty()V"))
    private boolean hybridengine$graphLock(RenderSectionManager manager, @Local(argsOnly = true) Camera camera,
                                           @Local(argsOnly = true) FogParameters fog,
                                           @Local(argsOnly = true) ChunkRenderMatrices matrices) {
        return GraphLock.allow(manager, camera, fog.renderEnd(), matrices.projection());
    }

    @WrapWithCondition(method = "setupTerrain", at = @At(value = "INVOKE",
            target = "Lnet/caffeinemc/mods/sodium/client/render/chunk/RenderSectionManager;update"))
    private boolean hybridengine$skyOnlyGraph(RenderSectionManager manager, Camera camera, Viewport viewport,
                                              FogParameters fog, boolean spectator,
                                              @Local(argsOnly = true) ChunkRenderMatrices matrices) {
        return !RenderScale.skyOnly || !GraphLock.skyStatic(manager, camera, fog.renderEnd(), matrices.projection());
    }

    @WrapWithCondition(method = "setupTerrain", at = @At(value = "INVOKE",
            target = "Lnet/caffeinemc/mods/sodium/client/render/chunk/RenderSectionManager;tickVisibleRenders()V"))
    private boolean hybridengine$skyOnlySprites(RenderSectionManager manager) {
        return !RenderScale.skyOnly;
    }
}
