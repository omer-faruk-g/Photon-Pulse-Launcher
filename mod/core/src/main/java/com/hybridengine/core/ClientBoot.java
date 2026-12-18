package com.hybridengine.core;

import net.fabricmc.api.ClientModInitializer;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

/**
 * Evrensel jar'ın tek istemci giriş noktası. Yalnızca etkin adaptörün sınıflarını yansıma ile yükler: diğer
 * sürümlerin sınıfları hiç yüklenmez (ne hata ne bellek maliyeti).
 */
public final class ClientBoot implements ClientModInitializer {
    static final Logger LOG = LoggerFactory.getLogger("HybridEngine");

    @Override
    public void onInitializeClient() {
        String a = Adapters.id();
        if (a == null) {
            LOG.warn("HybridEngine {} bu Minecraft surumunu desteklemiyor: {} (Fabric 1.14+, Legacy Fabric 1.3.2-1.13.2)",
                    Version.MOD, Adapters.minecraft());
            return;
        }
        LOG.info("HybridEngine {} | Minecraft {} | adaptor {}", Version.MOD, Adapters.minecraft(), a);
        if (a.equals(Adapters.V1_21_8) && GraphicsBackendDetector.vulkanModLoaded()) {
            // 1.21.7-1.21.8 adaptörü ham OpenGL çizer; VulkanMod'un bu sürüm için resmi yapısı yok. Güvenli taraf: pasif.
            LOG.warn("[HybridEngine] VulkanMod yuklu: 1.21.7-1.21.8 adaptoru OpenGL gerektirir, HybridEngine pasif kaldi");
            return;
        }
        String[] entries = switch (a) {
            case Adapters.V1_21_8 -> new String[] {"com.hybridengine.HybridEngineClient", "com.hybridengine.render.RenderScale"};
            case Adapters.V1_21_4 -> new String[] {"com.hybridengine.v1_21_4.Client"};
            case Adapters.V1_21_11 -> new String[] {"com.hybridengine.v1_21_11.Client"};
            case Adapters.LITE -> new String[] {"com.hybridengine.lite.LiteClient"};
            default -> new String[] {"com.hybridengine.v26_4.Client"};
        };
        for (String cls : entries) {
            try {
                Object o = Class.forName(cls).getDeclaredConstructor().newInstance();
                ((ClientModInitializer) o).onInitializeClient();
            } catch (Throwable t) {  // adaptör hatası oyunu çökertmesin
                LOG.error("HybridEngine adaptoru baslatilamadi: {}", cls, t);
            }
        }
    }
}
