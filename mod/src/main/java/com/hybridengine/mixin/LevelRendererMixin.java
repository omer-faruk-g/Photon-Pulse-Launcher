package com.hybridengine.mixin;

import java.util.List;

import com.hybridengine.EntityCuller;
import com.hybridengine.FrameGen;
import com.hybridengine.PresentCap;
import com.hybridengine.UltraOverhead;
import com.hybridengine.render.RenderScale;
import com.mojang.blaze3d.buffers.GpuBufferSlice;
import com.mojang.blaze3d.resource.GraphicsResourceAllocator;
import com.mojang.blaze3d.systems.CommandEncoder;
import com.mojang.blaze3d.textures.GpuTexture;
import com.llamalad7.mixinextras.injector.v2.WrapWithCondition;

import net.minecraft.client.Camera;
import net.minecraft.client.DeltaTracker;
import net.minecraft.client.Minecraft;
import net.minecraft.client.renderer.LevelRenderer;
import net.minecraft.client.renderer.culling.Frustum;
import net.minecraft.world.entity.Entity;

import org.joml.Matrix4f;
import org.joml.Vector4f;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/**
 * Madde 3: AVX2 toplu frustum testi, vanilla entity görünürlük döngüsünden hemen önce çalışır.
 * (1.21.7'de collectVisibleEntities, Fabric'in AFTER_SETUP olayından ÖNCE çağrılıyor; orada kurulan maske bir kare
 * geç kalıyordu.) Aynı frustum düzlemleri bu karedeki block entity budaması için de saklanır.
 * benchmark.skyOnly: frame graph'a yalnızca "clear" ve gökyüzü geçişleri eklenir. Sodium görünürlük taraması kamera
 * sabitken atlanır (SodiumWorldRendererMixin), derleme ve upload sürer; kapatıldığında dünya bir sonraki karede
 * güncel grafikle çizilir.
 */
@Mixin(LevelRenderer.class)
public abstract class LevelRendererMixin {
    /** 7.5 Uzak Ufuk (Sodium yokken): vanilla opak grubu için bu karenin matrisleri ve kamera konumu. */
    @Inject(method = "renderLevel", at = @At("HEAD"))
    private void hybridengine$horizonView(GraphicsResourceAllocator allocator, DeltaTracker delta, boolean outline,
                                          Camera camera, Matrix4f frustumMatrix, Matrix4f projection, GpuBufferSlice fog,
                                          Vector4f fogColor, boolean sky, CallbackInfo ci) {
        net.minecraft.world.phys.Vec3 p = camera.getPosition();
        com.hybridengine.horizon.Horizon.captureView(frustumMatrix, projection, p.x, p.y, p.z);
    }

    /** 6.2: dünya bitti (el ve GUI'den önce): aday nokta 2, sonra GUI'siz dünya rengi kopyası. */
    @Inject(method = "renderLevel", at = @At("TAIL"))
    private void hybridengine$worldDone(GraphicsResourceAllocator allocator, DeltaTracker delta, boolean outline,
                                        Camera camera, Matrix4f frustumMatrix, Matrix4f projection, GpuBufferSlice fog,
                                        Vector4f fogColor, boolean sky, CallbackInfo ci) {
        FrameGen.onWorldDone(camera, projection);
    }

    // skyOnly: liste boş kalır (renderLevel sonunda zaten temizlenir) ve false = parlayan entity çerçeve
    // post zinciri bu karede eklenmez.
    @Inject(method = "collectVisibleEntities", at = @At("HEAD"), cancellable = true)
    private void hybridengine$batchCull(Camera camera, Frustum frustum, List<Entity> out,
                                        CallbackInfoReturnable<Boolean> cir) {
        if (RenderScale.skyOnly) {
            cir.setReturnValue(false);
            return;
        }
        EntityCuller.beginFrame(frustum, Minecraft.getInstance().level);
    }

    /** skyOnly: teren katmanları, entity, block entity, blok çerçevesi ve kırılma animasyonu (tek "main" geçişi). */
    @Inject(method = "addMainPass", at = @At("HEAD"), cancellable = true)
    private void hybridengine$skyOnlyMain(CallbackInfo ci) {
        if (RenderScale.skyOnly) {
            RenderScale.worldSkipped++;
            ci.cancel();
        }
    }

    /** skyOnly: gökyüzü dışındaki dünya geçişleri. Hepsi main hedefine yazar; atlanınca hedef sky sonrası kalır. */
    @Inject(method = {"addParticlesPass", "addCloudsPass", "addWeatherPass", "addLateDebugPass"}, at = @At("HEAD"),
            cancellable = true)
    private void hybridengine$skyOnlyRest(CallbackInfo ci) {
        if (RenderScale.skyOnly) ci.cancel();
    }

    /** Frame graph "clear" geçişi (dünya hedefi, sis rengi): Ultra Benchmark'ta ekrana gitmeyecek karede atlanır. */
    @WrapWithCondition(method = "method_62218", at = @At(value = "INVOKE",
            target = "Lcom/mojang/blaze3d/systems/CommandEncoder;clearColorAndDepthTextures(Lcom/mojang/blaze3d/textures/GpuTexture;ILcom/mojang/blaze3d/textures/GpuTexture;D)V"))
    private boolean hybridengine$worldClear(CommandEncoder enc, GpuTexture color, int rgba, GpuTexture depth, double value) {
        return !PresentCap.skipWorldClearNow(Minecraft.getInstance().getWindow().getWindow());
    }

    /** Deneysel (PresentCap.skipSkyFog): ekrana gitmeyecek karede gökyüzü geçişi eklenmez. */
    @Inject(method = "addSkyPass", at = @At("HEAD"), cancellable = true)
    private void hybridengine$skipSky(CallbackInfo ci) {
        if (PresentCap.skipSkyFogNow(Minecraft.getInstance().getWindow().getWindow())) ci.cancel();
    }

    /** benchmark.skyOnly: varlık çizilmez, outline hedefi boş; ana hedefe birleştirmesi atlanır. */
    @Inject(method = "doEntityOutline", at = @At("HEAD"), cancellable = true)
    private void hybridengine$skyOnlyOutline(CallbackInfo ci) {
        if (UltraOverhead.skipOutline()) ci.cancel();
    }
}
