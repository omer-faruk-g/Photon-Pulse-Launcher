package com.hybridengine.mixin;

import com.mojang.blaze3d.opengl.GlTexture;

import it.unimi.dsi.fastutil.ints.Int2IntMap;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Mutable;
import org.spongepowered.asm.mixin.gen.Accessor;

/** 7.5 doku sıkıştırma: atlasın GL adı BC7 dokuyla değiştirilir (AtlasCompressor). */
@Mixin(GlTexture.class)
public interface GlTextureAccessor {
    @Mutable
    @Accessor("id")
    void hybridengine$setId(int id);

    @Accessor("modesDirty")
    void hybridengine$setModesDirty(boolean dirty);

    @Accessor("fboCache")
    Int2IntMap hybridengine$fboCache();
}
