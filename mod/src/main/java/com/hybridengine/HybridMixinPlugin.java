package com.hybridengine;

import java.io.Reader;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Properties;
import java.util.Set;

import net.fabricmc.loader.api.FabricLoader;

import org.objectweb.asm.Opcodes;
import org.objectweb.asm.tree.AbstractInsnNode;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.MethodInsnNode;
import org.objectweb.asm.tree.MethodNode;
import org.slf4j.LoggerFactory;
import org.spongepowered.asm.mixin.extensibility.IMixinConfigPlugin;
import org.spongepowered.asm.mixin.extensibility.IMixinInfo;

/**
 * Aynı işi yapan bir mod yüklüyse çakışan mixin'imizi hiç uygulamaz (ör. MoreCulling / Cull Leaves yaprak eleme).
 * EntityCulling, Sodium ve Lithium ile kalan mixin'ler zincirlenebilir (koşullu HEAD iptali, ModifyReturnValue,
 * ModifyExpressionValue, WrapWithCondition); @Overwrite / @Redirect kullanılmaz.
 */
public final class HybridMixinPlugin implements IMixinConfigPlugin {
    // Bu sınıf mixin'ler uygulanmadan yüklenir: Minecraft sınıflarına (HybridEngineClient dahil) dokunmamalı.
    private static final String PKG = "com.hybridengine.mixin.";

    @Override
    public void onLoad(String mixinPackage) {}

    @Override
    public String getRefMapperConfig() {
        return null;
    }

    @Override
    public boolean shouldApplyMixin(String targetClassName, String mixinClassName) {
        // v4.0 evrensel jar: bu mixin'ler yalnızca 1.21.7-1.21.8 için derlendi; diğer sürümlerde hiç uygulanmaz.
        if (!com.hybridengine.core.Adapters.is(com.hybridengine.core.Adapters.V1_21_8)) return false;
        // v5.0: VulkanMod varken GL bağlamı yok; ham GL kullanan mixin'ler hiç uygulanmaz (ClientBoot da pasif kalır).
        if (FabricLoader.getInstance().isModLoaded("vulkanmod")) return false;
        if (mixinClassName.startsWith(PKG + "sodium.")) {
            // Sodium iç sınıfları: yalnızca derlendiği sürüm ailesinde (0.7.x) uygula; yoksa/uyumsuzsa sessizce atla.
            boolean ok = FabricLoader.getInstance().getModContainer("sodium")
                    .map(c -> c.getMetadata().getVersion().getFriendlyString().startsWith("0.7."))
                    .orElse(false);
            if (!ok) LoggerFactory.getLogger("HybridEngine").info("Sodium 0.7.x yok: {} uygulanmadi", mixinClassName);
            return ok;
        }
        if (mixinClassName.startsWith(PKG + "sodiumextra.")) return FabricLoader.getInstance().isModLoaded("sodium-extra");
        if (mixinClassName.equals(PKG + "LeavesBlockMixin")) {
            FabricLoader l = FabricLoader.getInstance();
            if (l.isModLoaded("moreculling") || l.isModLoaded("cullleaves")) {
                LoggerFactory.getLogger("HybridEngine").info("Yaprak eleme: MoreCulling/Cull Leaves yuklu, HybridEngine mixin'i kapali");
                return false;
            }
            // Kapalıysa hiç uygulanmaz: Sodium'un kendi skipRendering'i (yalnızca hızlı yaprakta eleme) aynen çalışır.
            if (!leafCullEnabled(l.getGameDir().resolve("hybridengine").resolve("hybridengine.properties"))) return false;
            if (l.isModLoaded("sodium")) {
                LoggerFactory.getLogger("HybridEngine").info("Yaprak eleme: Sodium'un LeavesBlock.skipRendering'i yerine"
                        + " HybridEngine'inki kullaniliyor (her yaprak kalitesinde ic yuzey elenir). Sodium'un"
                        + " 'Method overwrite conflict' uyarisi bu yuzden beklenir.");
            }
        }
        return true;
    }

    // Config henüz yüklenmedi (mixin aşaması): yalnızca bu anahtar okunur. Dosya yoksa varsayılan açık.
    private static boolean leafCullEnabled(Path cfg) {
        if (!Files.isRegularFile(cfg)) return true;
        Properties p = new Properties();
        try (Reader r = Files.newBufferedReader(cfg)) {
            p.load(r);
        } catch (Exception e) {
            return true;
        }
        return !"false".equalsIgnoreCase(p.getProperty("feature.leafCull", "true").trim());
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
    public void postApply(String targetClassName, ClassNode targetClass, String mixinClassName, IMixinInfo mixinInfo) {
        if (mixinClassName.equals(PKG + "sodium.SodiumFenceMixin")) rerouteSodiumFences(targetClass);
    }

    // Sodium'un birleştirilmiş runTick işleyicileri (handler$...$sodium$preRender / postRender): GL32C çit çağrıları
    // aynı imzalı SodiumFence yöntemlerine gider. Bulunamazsa hiçbir şey değişmez (Sodium yolu aynen çalışır).
    private static void rerouteSodiumFences(ClassNode cls) {
        int n = 0;
        for (MethodNode m : cls.methods) {
            if (!m.name.endsWith("$sodium$preRender") && !m.name.endsWith("$sodium$postRender")) continue;
            for (AbstractInsnNode insn : m.instructions) {
                if (!(insn instanceof MethodInsnNode c) || c.getOpcode() != Opcodes.INVOKESTATIC
                        || !c.owner.equals("org/lwjgl/opengl/GL32C")) continue;
                boolean hit = switch (c.name + c.desc) {
                    case "glFenceSync(II)J" -> true;
                    case "glClientWaitSync(JIJ)I" -> true;
                    case "glDeleteSync(J)V" -> true;
                    default -> false;
                };
                if (!hit) continue;
                c.owner = "com/hybridengine/SodiumFence";
                c.name = c.name.substring(2, 3).toLowerCase() + c.name.substring(3);
                n++;
            }
        }
        LoggerFactory.getLogger("HybridEngine").info("Sodium cit yonlendirme: {} cagri (beklenen 3)", n);
    }
}
