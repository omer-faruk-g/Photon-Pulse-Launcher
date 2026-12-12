package com.hybridengine.render;

import java.util.List;
import java.util.Set;

import com.hybridengine.core.Adapters;
import com.hybridengine.core.RenderProps;

import net.fabricmc.loader.api.FabricLoader;

import org.objectweb.asm.tree.ClassNode;
import org.slf4j.LoggerFactory;
import org.spongepowered.asm.mixin.extensibility.IMixinConfigPlugin;
import org.spongepowered.asm.mixin.extensibility.IMixinInfo;

/**
 * v5.0: 26.4 render ölçeği mixin'leri. Liste burada üretilir, config dosyasında boştur: 26.4 dışında ya da ölçek
 * %100 iken tek bir sınıfa bile dokunulmaz (kare başına maliyet yok). Ölçek değişikliği oyun yeniden açılınca geçerli.
 * Iris kendi çizim hedeflerini yönettiği için Iris varken uygulanmaz.
 */
public final class Scale26MixinPlugin implements IMixinConfigPlugin {
    @Override
    public void onLoad(String mixinPackage) {}

    @Override
    public String getRefMapperConfig() {
        return null;
    }

    @Override
    public boolean shouldApplyMixin(String targetClassName, String mixinClassName) {
        return true;
    }

    @Override
    public void acceptTargets(Set<String> myTargets, Set<String> otherTargets) {}

    @Override
    public List<String> getMixins() {
        if (!Adapters.is(Adapters.V26_4)) return null;
        FabricLoader l = FabricLoader.getInstance();
        if (RenderProps.load(l.getGameDir()).percent() >= RenderProps.MAX_SCALE) return null;
        if (l.isModLoaded("iris")) {
            LoggerFactory.getLogger("HybridEngine").warn("Render olcegi: Iris yuklu, 26.4'te uygulanmadi");
            return null;
        }
        return List.of("RenderTargetAccessor", "GameRendererScaleMixin");
    }

    @Override
    public void preApply(String targetClassName, ClassNode targetClass, String mixinClassName, IMixinInfo mixinInfo) {}

    @Override
    public void postApply(String targetClassName, ClassNode targetClass, String mixinClassName, IMixinInfo mixinInfo) {}
}
