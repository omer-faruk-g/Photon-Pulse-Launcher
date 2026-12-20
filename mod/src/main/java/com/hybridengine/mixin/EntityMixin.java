package com.hybridengine.mixin;

import com.hybridengine.CullSlot;

import net.minecraft.world.entity.Entity;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Unique;

/** Her entity'ye AVX2 maske sırası ve son görüldüğü kare eklenir (ilkel alanlar, tahsis yok). */
@Mixin(Entity.class)
public abstract class EntityMixin implements CullSlot, com.hybridengine.ExtractSlot {
    @Unique private int hybridengine$slot;
    @Unique private long hybridengine$slotFrame;
    @Unique private long hybridengine$seenFrame;
    // 7.8 ParallelExtract: bu entity'nin kendi render durumu (yeniden kullanılır), onu üreten renderer, hazırlandığı kare.
    @Unique private Object hybridengine$xState;
    @Unique private Object hybridengine$xRenderer;
    @Unique private long hybridengine$xFrame;

    @Override
    public Object hybridengine$xState() {
        return hybridengine$xState;
    }

    @Override
    public Object hybridengine$xRenderer() {
        return hybridengine$xRenderer;
    }

    @Override
    public long hybridengine$xFrame() {
        return hybridengine$xFrame;
    }

    @Override
    public void hybridengine$xSet(Object state, Object renderer, long frame) {
        hybridengine$xState = state;
        hybridengine$xRenderer = renderer;
        hybridengine$xFrame = frame;
    }

    @Override
    public int hybridengine$slot() {
        return hybridengine$slot;
    }

    @Override
    public long hybridengine$slotFrame() {
        return hybridengine$slotFrame;
    }

    @Override
    public void hybridengine$setSlot(int slot, long frame) {
        hybridengine$slot = slot;
        hybridengine$slotFrame = frame;
    }

    @Override
    public long hybridengine$seenFrame() {
        return hybridengine$seenFrame;
    }

    @Override
    public void hybridengine$setSeenFrame(long frame) {
        hybridengine$seenFrame = frame;
    }
}
