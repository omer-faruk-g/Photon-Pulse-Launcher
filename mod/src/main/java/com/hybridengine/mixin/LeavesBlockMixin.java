package com.hybridengine.mixin;

import com.hybridengine.HybridFlags;

import net.minecraft.core.Direction;
import net.minecraft.world.level.block.Block;
import net.minecraft.world.level.block.LeavesBlock;
import net.minecraft.world.level.block.state.BlockState;

import org.spongepowered.asm.mixin.Mixin;

/**
 * Madde 8: yaprak-yaprak arasındaki iç yüzeyler çizilmez (ağacın içi görünmez yüzeylerle dolu: overdraw + vertex).
 * Vanilla ve Sodium yüz elemede skipRendering'e bakar; LeavesBlock 1.21.7'de bunu tanımlamaz, burada eklenir.
 * Dış yüzeyler aynen kalır. MoreCulling / Cull Leaves yüklüyse bu mixin uygulanmaz (HybridMixinPlugin).
 */
@Mixin(LeavesBlock.class)
public abstract class LeavesBlockMixin extends Block {
    private LeavesBlockMixin(Properties properties) {
        super(properties);
    }

    @Override
    protected boolean skipRendering(BlockState state, BlockState neighbor, Direction direction) {
        if (HybridFlags.leafCull && neighbor.getBlock() instanceof LeavesBlock) return true;
        return super.skipRendering(state, neighbor, direction);
    }
}
