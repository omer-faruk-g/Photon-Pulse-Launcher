package com.hybridengine.mixin;

import com.mojang.blaze3d.opengl.GlBuffer;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;

/** 7.5 BE instancing: vanilla UBO'ları (Projection/Lighting/Fog) kendi programımıza bağlamak için GL adı. */
@Mixin(GlBuffer.class)
public interface GlBufferAccessor {
    @Accessor("handle")
    int hybridengine$handle();
}
