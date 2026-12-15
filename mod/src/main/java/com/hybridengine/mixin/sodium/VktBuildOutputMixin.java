package com.hybridengine.mixin.sodium;

import com.hybridengine.vkt.CapturedFaces;
import com.hybridengine.vkt.VktOutput;

import net.caffeinemc.mods.sodium.client.render.chunk.compile.ChunkBuildOutput;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Unique;

/** v7.1: derleme çıktısına yakalanan yüzler alanı. */
@Mixin(value = ChunkBuildOutput.class, remap = false)
public abstract class VktBuildOutputMixin implements VktOutput {
    @Unique
    private CapturedFaces hybridengine$faces;

    @Override
    public CapturedFaces hybridengine$faces() {
        return hybridengine$faces;
    }

    @Override
    public void hybridengine$setFaces(CapturedFaces faces) {
        hybridengine$faces = faces;
    }
}
