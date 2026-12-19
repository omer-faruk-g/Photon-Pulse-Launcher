package com.hybridengine.mixin;

import com.hybridengine.AtlasCompressor;

import net.minecraft.client.renderer.texture.SpriteLoader;
import net.minecraft.client.renderer.texture.TextureAtlas;
import net.minecraft.resources.ResourceLocation;

import org.spongepowered.asm.mixin.Final;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** 7.5: blok atlası yüklendikten sonra (tüm sprite'lar ilk kareleriyle yazıldı) BC7'ye çevrilir. */
@Mixin(TextureAtlas.class)
public abstract class TextureAtlasMixin {
    @Shadow
    @Final
    private ResourceLocation location;

    @Inject(method = "upload", at = @At("TAIL"))
    private void hybridengine$compress(SpriteLoader.Preparations preparations, CallbackInfo ci) {
        if (TextureAtlas.LOCATION_BLOCKS.equals(location)) AtlasCompressor.onUpload(((TextureAtlas) (Object) this).getTexture());
    }
}
