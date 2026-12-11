package com.hybridengine;

import net.caffeinemc.mods.sodium.client.render.SodiumWorldRenderer;

/**
 * Sodium'a dokunan tek yer: yalnızca Sodium 0.7.x yüklüyken çağrılır (PlayerCuller.SODIUM), böylece Sodium'suz
 * kurulumda bu sınıf hiç yüklenmez. isBoxVisible: kutunun değdiği section'lardan biri son grafik taramasında
 * görünür mü (Sodium'un kendi mob elemesiyle aynı test, kutu 0.5 blok şişirilir).
 */
final class SodiumVisibility {
    private SodiumVisibility() {}

    static boolean boxVisible(double x1, double y1, double z1, double x2, double y2, double z2) {
        SodiumWorldRenderer r = SodiumWorldRenderer.instanceNullable();
        return r == null || r.isBoxVisible(x1, y1, z1, x2, y2, z2);
    }
}
