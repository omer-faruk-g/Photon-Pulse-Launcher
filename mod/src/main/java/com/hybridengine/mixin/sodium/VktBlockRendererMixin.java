package com.hybridengine.mixin.sodium;

import com.hybridengine.vkt.QuadCapture;
import com.llamalad7.mixinextras.injector.v2.WrapWithCondition;
import com.llamalad7.mixinextras.sugar.Local;

import net.caffeinemc.mods.sodium.client.render.chunk.compile.pipeline.BlockRenderer;
import net.caffeinemc.mods.sodium.client.render.chunk.terrain.TerrainRenderPass;
import net.caffeinemc.mods.sodium.client.render.chunk.vertex.builder.ChunkMeshBufferBuilder;
import net.caffeinemc.mods.sodium.client.render.chunk.vertex.format.ChunkVertexEncoder;
import net.minecraft.client.renderer.texture.TextureAtlasSprite;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/**
 * v7.1 hibrit Vulkan: tam küp yüzü Vulkan havuzuna gidiyorsa Sodium'un köşe tamponuna yazılmaz. Hat kapalıyken
 * (varsayılan) koşul her zaman true döner; Sodium'un davranışı değişmez.
 */
@Mixin(value = BlockRenderer.class, remap = false)
public abstract class VktBlockRendererMixin {
    @WrapWithCondition(method = "bufferQuad", at = @At(value = "INVOKE",
            target = "Lnet/caffeinemc/mods/sodium/client/render/chunk/vertex/builder/ChunkMeshBufferBuilder;push([Lnet/caffeinemc/mods/sodium/client/render/chunk/vertex/format/ChunkVertexEncoder$Vertex;I)V"))
    private boolean hybridengine$vktCapture(ChunkMeshBufferBuilder buffer, ChunkVertexEncoder.Vertex[] vertices,
                                            int materialBits, @Local(ordinal = 0) TerrainRenderPass pass,
                                            @Local TextureAtlasSprite sprite) {
        return !QuadCapture.capture(vertices, materialBits, pass, sprite);
    }
}
