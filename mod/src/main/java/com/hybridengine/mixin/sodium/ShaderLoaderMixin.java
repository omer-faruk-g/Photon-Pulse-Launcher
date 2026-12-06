package com.hybridengine.mixin.sodium;

import com.hybridengine.HybridEngineClient;
import com.hybridengine.HybridFlags;
import com.llamalad7.mixinextras.injector.ModifyReturnValue;
import com.llamalad7.mixinextras.sugar.Local;

import net.caffeinemc.mods.sodium.client.gl.shader.ShaderLoader;
import net.minecraft.resources.ResourceLocation;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/**
 * Uzak düz doku: Sodium terrain fragment shader'ı yüklenirken yamalanır. Kameradan uzak (küresel mesafe >
 * farFlatTextureDist) ve mipmap'li malzemeler atlasın en küçük mip seviyesinden okunur: 16 px doku mip 4'te 1x1 =
 * dokunun ortalama rengi (düz renk), doku önbelleği ıskası ~0. Cutout (mipsiz) malzemeye dokunulmaz (alfa kesimi
 * bozulmasın). Yalnızca shader yüklemesinde çalışır (F3+T / açılış); kare döngüsünde maliyeti yok.
 */
@Mixin(value = ShaderLoader.class, remap = false)
public abstract class ShaderLoaderMixin {
    private static final String TARGET = "vec4 color = texture(u_BlockTex, v_TexCoord, lodBias);";

    @ModifyReturnValue(method = "getShaderSource", at = @At("RETURN"))
    private static String hybridengine$farFlatTexture(String src, @Local(argsOnly = true) ResourceLocation id) {
        if (!HybridFlags.farFlatTexture || src == null || !"sodium".equals(id.getNamespace())
                || !id.getPath().endsWith("block_layer_opaque.fsh")) {
            return src;
        }
        if (!src.contains(TARGET)) {
            HybridEngineClient.LOG.warn("Uzak duz doku: Sodium shader'i beklenen satiri icermiyor, yama atlandi");
            return src;
        }
        String d = Float.toString(HybridFlags.farFlatTextureDist);
        HybridEngineClient.LOG.info("Uzak duz doku: {} bloktan uzak mipmap'li bloklar en kucuk mip'ten (ortalama renk)", d);
        return src.replace(TARGET, "vec4 color = (v_FragDistance.y > " + d + " && _material_use_mips(v_Material))"
                + " ? textureLod(u_BlockTex, v_TexCoord, 16.0) : texture(u_BlockTex, v_TexCoord, lodBias);");
    }
}
