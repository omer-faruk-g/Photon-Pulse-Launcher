package com.hybridengine.mixin.sodium;

import com.hybridengine.HiZSection;

import net.caffeinemc.mods.sodium.client.render.chunk.RenderSection;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Unique;

/** 6.1: her Sodium section'ına Hi-Z sonucu (ardışık gizli sayısı + son test karesi). Yalnızca render thread'i yazar. */
@Mixin(value = RenderSection.class, remap = false)
public abstract class RenderSectionMixin implements HiZSection {
    @Unique private int hybridengine$hizStreak;
    @Unique private long hybridengine$hizFrame = Long.MIN_VALUE / 2;

    @Override
    public int hybridengine$streak() {
        return hybridengine$hizStreak;
    }

    @Override
    public long hybridengine$testedFrame() {
        return hybridengine$hizFrame;
    }

    @Override
    public void hybridengine$setResult(int streak, long frame) {
        hybridengine$hizStreak = streak;
        hybridengine$hizFrame = frame;
    }
}
