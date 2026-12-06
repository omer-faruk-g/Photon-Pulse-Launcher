package com.hybridengine.mixin;

import net.minecraft.client.renderer.culling.Frustum;

import org.joml.Matrix4f;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;

/** Frustum'un projeksiyon x görünüm matrisi (kamera-göreli): AVX2 düzlemleri buradan çıkarılır. */
@Mixin(Frustum.class)
public interface FrustumAccessor {
    @Accessor("matrix")
    Matrix4f hybridengine$matrix();
}
