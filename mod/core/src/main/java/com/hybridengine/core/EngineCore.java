package com.hybridengine.core;

import java.nio.ByteBuffer;
import java.nio.file.Path;

import com.hybridengine.NativeBridge;

import net.fabricmc.loader.api.FabricLoader;

/**
 * Yeni adaptörler (1.21.4, 1.21.11, 26.4) için C++ motorunun sürümden bağımsız kısmı: kütüphaneyi yükler ve
 * işletim sistemi ayarlarını (süreç/thread önceliği, zamanlayıcı, güç kısıtlaması) uygular; kapanışta geri bırakır.
 * LOD denetleyicisi ve arka plan kısıcı yalnızca 1.21.7-1.21.8'de (HybridEngineClient). Yükleme başarısızsa oyun
 * motorsuz açılır (ör. Android'de .so yüklenemezse).
 */
public final class EngineCore {
    private static ByteBuffer shared;  // native taraf işaretçi tutar: GC toplamasın
    private static String status = "Motor yuklenmedi";

    private EngineCore() {}

    /** Render thread'inden. Dönüş: motor yüklendi mi. */
    public static boolean start() {
        Path dir = FabricLoader.getInstance().getGameDir().resolve("hybridengine");
        try {
            Path lib = NativeBridge.extractAndLoad(dir);
            ByteBuffer b = NativeBridge.allocateShared();
            int rc = NativeBridge.init(b);
            status = NativeBridge.readHud(b);
            if (rc != 0) {
                ClientBoot.LOG.error("Motor init hata kodu {}: {}", rc, status);
                return false;
            }
            shared = b;
            int m = NativeBridge.hwBoost();
            ClientBoot.LOG.info("{} | {} ({}) | hwBoost 0x{}", Version.PPL_TAG, status, lib, Integer.toHexString(m));
            Runtime.getRuntime().addShutdownHook(new Thread(NativeBridge::shutdown, "HybridEngine-shutdown"));
            return true;
        } catch (Throwable t) {  // UnsatisfiedLinkError dahil
            status = "Motor yuklenemedi: " + t.getMessage();
            ClientBoot.LOG.warn("HybridEngine motoru yuklenemedi, motorsuz devam ediliyor", t);
            return false;
        }
    }

    public static boolean loaded() {
        return shared != null;
    }

    public static String status() {
        return status;
    }
}
