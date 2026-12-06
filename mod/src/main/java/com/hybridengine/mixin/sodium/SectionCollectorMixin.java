package com.hybridengine.mixin.sodium;

import com.hybridengine.HiZ;
import com.hybridengine.HiZSection;
import com.llamalad7.mixinextras.injector.ModifyExpressionValue;
import com.llamalad7.mixinextras.injector.v2.WrapWithCondition;
import com.llamalad7.mixinextras.sugar.Local;

import net.caffeinemc.mods.sodium.client.render.chunk.RenderSection;
import net.caffeinemc.mods.sodium.client.render.chunk.lists.ChunkRenderList;
import net.caffeinemc.mods.sodium.client.render.chunk.lists.SectionCollector;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;

/**
 * 6.1 Hi-Z: Sodium'un tek toplama noktası. Hi-Z'nin gizli dediği section çizim listesine girmez ve (daha önce
 * derlenmişse) rebuild'i ertelenir. Diğer modların bu çağrılara bağlanmasını engellemez (koşullu sarma).
 */
@Mixin(value = SectionCollector.class, remap = false)
public abstract class SectionCollectorMixin {
    private static final String VISIT = "visit(Lnet/caffeinemc/mods/sodium/client/render/chunk/RenderSection;)V";

    @WrapWithCondition(method = VISIT, at = @At(value = "INVOKE",
            target = "Lnet/caffeinemc/mods/sodium/client/render/chunk/lists/ChunkRenderList;add(Lnet/caffeinemc/mods/sodium/client/render/chunk/RenderSection;)V"))
    private boolean hybridengine$hiz(ChunkRenderList list, RenderSection section) {
        return HiZ.visit(this, (HiZSection) section, section.getOriginX(), section.getOriginY(), section.getOriginZ());
    }

    @ModifyExpressionValue(method = VISIT, at = @At(value = "INVOKE",
            target = "Lnet/caffeinemc/mods/sodium/client/render/chunk/RenderSection;getPendingUpdate()I"))
    private int hybridengine$deferRebuild(int original, @Local(argsOnly = true) RenderSection section) {
        return HiZ.pendingUpdate(original, (HiZSection) section, section.getOriginX(), section.getOriginY(),
                section.getOriginZ(), section.getFlags());
    }
}
