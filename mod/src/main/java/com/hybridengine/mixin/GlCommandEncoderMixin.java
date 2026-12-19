package com.hybridengine.mixin;

import com.hybridengine.AtlasCompressor;
import com.mojang.blaze3d.opengl.GlCommandEncoder;
import com.mojang.blaze3d.platform.NativeImage;
import com.mojang.blaze3d.textures.GpuTexture;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * 7.5: BC7'ye çevrilmiş blok atlasına yapılan sprite yüklemeleri (animasyon kareleri) sıkıştırılarak yazılır;
 * vanilla'nın glTexSubImage2D'si sıkıştırılmış dokuda GL hatası verirdi. Diğer dokular: yalnızca bir referans karşılaştırması.
 */
@Mixin(GlCommandEncoder.class)
public abstract class GlCommandEncoderMixin {
    @Inject(method = "writeToTexture(Lcom/mojang/blaze3d/textures/GpuTexture;Lcom/mojang/blaze3d/platform/NativeImage;IIIIIIII)V",
            at = @At("HEAD"), cancellable = true)
    private void hybridengine$compressedWrite(GpuTexture tex, NativeImage img, int mip, int depth, int x, int y, int w, int h,
                                              int srcX, int srcY, CallbackInfo ci) {
        if (AtlasCompressor.owns(tex)) {
            AtlasCompressor.write(img, mip, x, y, w, h, srcX, srcY);
            ci.cancel();
        }
    }
}
