package com.hybridengine.v26_4.mixin;

import com.mojang.blaze3d.pipeline.RenderTarget;
import com.mojang.renderpearl.api.GpuFormat;
import com.mojang.renderpearl.api.textures.GpuTexture;
import com.mojang.renderpearl.api.textures.GpuTextureView;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;

/** Render ölçeği: hedefin dokuları dünya çizimi boyunca küçük eşleriyle yer değiştirir (WorldScale.swap). */
@Mixin(RenderTarget.class)
public interface RenderTargetAccessor {
    @Accessor("colorFormat")
    GpuFormat he$colorFormat();

    @Accessor("depthFormat")
    GpuFormat he$depthFormat();

    @Accessor("colorTexture")
    void he$setColor(GpuTexture t);

    @Accessor("colorTextureView")
    void he$setColorView(GpuTextureView v);

    @Accessor("depthTexture")
    void he$setDepth(GpuTexture t);

    @Accessor("depthTextureView")
    void he$setDepthView(GpuTextureView v);
}
