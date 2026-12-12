package com.hybridengine.hud;

import java.util.List;
import java.util.Set;

import org.objectweb.asm.tree.ClassNode;
import org.slf4j.LoggerFactory;
import org.spongepowered.asm.mixin.extensibility.IMixinConfigPlugin;
import org.spongepowered.asm.mixin.extensibility.IMixinInfo;

/**
 * v3.3 PvP HUD mixin'leri (hybridengine.hud.mixins.json): yalnızca launcher'da işaretlenen modülün mixin'i
 * uygulanır. İşaretsiz modül Minecraft bayt koduna hiç girmez. Minecraft sınıflarına dokunmamalı (mixin aşaması).
 */
public final class HudMixinPlugin implements IMixinConfigPlugin {
    private static final String PKG = "com.hybridengine.mixin.hud.";

    @Override
    public void onLoad(String mixinPackage) {
        HudConfig c = HudConfig.get();
        LoggerFactory.getLogger("HybridEngine").info("PvP HUD modulleri | FPS {} CPS {} Ping {} Zoom {} (tus {}, {}x)",
                c.fps, c.cps, c.ping, c.zoom, c.zoomKeyName, c.zoomFactor);
    }

    @Override
    public String getRefMapperConfig() {
        return null;
    }

    @Override
    public boolean shouldApplyMixin(String targetClassName, String mixinClassName) {
        // v4.0 evrensel jar: bu mixin'ler yalnızca 1.21.7-1.21.8 için derlendi; diğer sürümlerde hiç uygulanmaz.
        if (!com.hybridengine.core.Adapters.is(com.hybridengine.core.Adapters.V1_21_8)) return false;
        HudConfig c = HudConfig.get();
        boolean on = switch (mixinClassName.substring(mixinClassName.lastIndexOf('.') + 1)) {
            case "CpsMouseMixin" -> c.cps;
            case "PingPongMixin" -> c.ping;
            case "ZoomMouseMixin", "ZoomFovMixin" -> c.zoom;
            default -> false;
        };
        if (on) {  // SelfTestHud farklı sınıf yükleyicisinden okur: sistem özelliği ortak alan
            String prev = System.getProperty("hybridengine.hud.applied", "");
            System.setProperty("hybridengine.hud.applied", prev.isEmpty() ? mixinClassName : prev + "," + mixinClassName);
        }
        return on && mixinClassName.startsWith(PKG);
    }

    @Override
    public void acceptTargets(Set<String> myTargets, Set<String> otherTargets) {}

    @Override
    public List<String> getMixins() {
        return null;
    }

    @Override
    public void preApply(String targetClassName, ClassNode targetClass, String mixinClassName, IMixinInfo mixinInfo) {}

    @Override
    public void postApply(String targetClassName, ClassNode targetClass, String mixinClassName, IMixinInfo mixinInfo) {}
}
