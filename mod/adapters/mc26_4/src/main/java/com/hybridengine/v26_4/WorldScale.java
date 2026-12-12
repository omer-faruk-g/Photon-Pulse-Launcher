package com.hybridengine.v26_4;

import com.hybridengine.core.FeatureGate;
import com.hybridengine.core.RenderProps;
import com.hybridengine.v26_4.mixin.RenderTargetAccessor;
import com.mojang.blaze3d.pipeline.RenderPipeline;
import com.mojang.blaze3d.pipeline.RenderTarget;
import com.mojang.blaze3d.pipeline.TextureTarget;
import com.mojang.blaze3d.systems.RenderSystem;
import com.mojang.renderpearl.api.commands.RenderPass;
import com.mojang.renderpearl.api.pipeline.ColorTargetState;
import com.mojang.renderpearl.api.pipeline.CompiledRenderPipeline;
import com.mojang.renderpearl.api.pipeline.PrimitiveTopology;
import com.mojang.renderpearl.api.textures.FilterMode;
import com.mojang.renderpearl.api.textures.GpuTexture;
import com.mojang.renderpearl.api.textures.GpuTextureView;

import java.util.Optional;

import net.fabricmc.loader.api.FabricLoader;
import net.minecraft.client.renderer.BindGroupLayouts;
import net.minecraft.client.renderer.RenderPassLayouts;
import net.minecraft.client.renderer.pipeline.RenderPipelines;
import net.minecraft.resources.Identifier;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

/**
 * 26.4 render ölçeği. Minecraft'ın çiziciden bağımsız API'si kullanılır (ham OpenGL ya da Vulkan çağrısı yok), bu yüzden
 * iki çizicide de aynı kod çalışır. Dünya geçişi boyunca ana hedefin ve 3B el hedefinin dokuları küçük eşleriyle yer
 * değiştirir: LevelRenderer ara hedeflerini de ana hedefin boyutundan türettiği için hepsi birlikte küçülür. Ardından
 * dokular geri konur ve dünya tam boyuta büyütülür (CAS açıksa keskinleştirilerek). Arayüz hep %100.
 *
 * <p>Mixin yalnızca ölçek %100'ün altındayken uygulanır (Scale26MixinPlugin). Yalnızca render thread'i kullanır.
 */
public final class WorldScale {
    private static final Logger LOG = LoggerFactory.getLogger("HybridEngine");
    private static final RenderProps CFG = RenderProps.load(FabricLoader.getInstance().getGameDir());
    private static RenderTarget world, hand;
    private static RenderPipeline cas;
    private static boolean casFailed, failed;

    private WorldScale() {}

    /** Dönüş true ise end() çağrılmalı. Hazırlık başarısızsa özellik kapanır, oyun tam boyutta devam eder. */
    public static boolean begin(RenderTarget main, RenderTarget hud) {
        if (failed || !FeatureGate.allows(FeatureGate.F_RENDER_SCALE)) return false;
        int w = CFG.scaled(main.width), h = CFG.scaled(main.height);
        try {
            if (world == null) {
                world = sized("HybridEngine world", main, w, h);
                hand = sized("HybridEngine hand", hud, w, h);
                LOG.info("Render olcegi: %{} ({}x{} -> {}x{}) | CAS {} {}", CFG.percent(), w, h, main.width, main.height,
                        CFG.cas() ? "acik" : "kapali", CFG.sharpness());
            } else if (world.width != w || world.height != h) {
                world.resize(w, h);
                hand.resize(w, h);
            }
        } catch (RuntimeException e) {
            failed = true;
            LOG.warn("Render olcegi kapatildi: hedef olusturulamadi ({})", e.toString());
            return false;
        }
        swap(main, world);
        swap(hud, hand);
        return true;
    }

    public static void end(RenderTarget main, RenderTarget hud) {
        swap(main, world);
        swap(hud, hand);
        try {
            upscale(world.getColorTextureView(), main.getColorTextureView());
        } catch (RuntimeException e) {  // bu kare eski görüntüyle kalır, sonraki kareler tam boyutta çizilir
            failed = true;
            LOG.warn("Render olcegi kapatildi: buyutme basarisiz ({})", e.toString());
        }
    }

    private static RenderTarget sized(String name, RenderTarget like, int w, int h) {
        RenderTargetAccessor a = (RenderTargetAccessor) like;
        return new TextureTarget(name, w, h, a.he$colorFormat(), a.he$depthFormat());
    }

    private static void swap(RenderTarget a, RenderTarget b) {
        int w = a.width, h = a.height;
        GpuTexture color = a.getColorTexture(), depth = a.getDepthTexture();
        GpuTextureView colorView = a.getColorTextureView(), depthView = a.getDepthTextureView();
        set(a, b.width, b.height, b.getColorTexture(), b.getColorTextureView(), b.getDepthTexture(), b.getDepthTextureView());
        set(b, w, h, color, colorView, depth, depthView);
    }

    private static void set(RenderTarget t, int w, int h, GpuTexture color, GpuTextureView colorView, GpuTexture depth, GpuTextureView depthView) {
        t.width = w;
        t.height = h;
        RenderTargetAccessor a = (RenderTargetAccessor) t;
        a.he$setColor(color);
        a.he$setColorView(colorView);
        a.he$setDepth(depth);
        a.he$setDepthView(depthView);
    }

    private static void upscale(GpuTextureView from, GpuTextureView to) {
        try (RenderPass pass = RenderSystem.getDevice().createCommandEncoder()
                .createRenderPass(() -> "HybridEngine upscale", RenderPassLayouts.COLOR_ONLY, to, Optional.empty())) {
            pass.setPipeline(pipeline(pass));
            pass.setUniform("InSampler", from, RenderSystem.getSamplerCache().getClampToEdge(FilterMode.LINEAR));
            pass.draw(3, 1, 0, 0);
        }
    }

    /** CAS boru hattı; gölgelendirici derlenemezse Minecraft'ın düz (bilinear) kopyalama hattı. */
    private static CompiledRenderPipeline pipeline(RenderPass pass) {
        if (CFG.cas() && !casFailed && FeatureGate.allows(FeatureGate.F_CAS)) {
            try {
                if (cas == null) {
                    cas = RenderPipeline.builder()
                            .withLocation(Identifier.fromNamespaceAndPath("hybridengine", "pipeline/cas"))
                            .withVertexShader("core/screentriangle")
                            .withFragmentShader(Identifier.fromNamespaceAndPath("hybridengine", "core/cas26"))
                            .withShaderDefine("CAS_SHARP", CFG.sharpness())
                            .withBindGroupLayout(BindGroupLayouts.IN_SAMPLER)
                            .withPrimitiveTopology(PrimitiveTopology.TRIANGLES)
                            .withColorTargetState(ColorTargetState.DEFAULT)
                            .build();
                }
                return RenderSystem.getCompiledPipeline(cas, pass.activeSubpass());
            } catch (RuntimeException e) {
                casFailed = true;
                LOG.warn("CAS derlenemedi, duz buyutme kullaniliyor ({})", e.toString());
            }
        }
        return RenderSystem.getCompiledPipeline(RenderPipelines.TRACY_BLIT, pass.activeSubpass());
    }
}
