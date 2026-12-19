package com.hybridengine.core;

/**
 * 7.5 mob LOD (Minecraft'tan bağımsız, birim testli). Oyuncu LOD'unun ({@link PlayerLodPolicy}) moblar için karşılığı:
 * zombi/iskelet gibi zırh giyen ve eşya tutan moblar her karede zırh katmanlarını (4 ek model), eldeki eşyayı ve kafa
 * eşyasını ayrı ayrı çizer. Uzakta bunlar birkaç piksele düşer.
 * <ul>
 * <li>{@link #DETAIL} ({@value #DETAIL_DIST} blok ötesi): zırh, eldeki eşyalar, kafa eşyası/kafatası çizilmez.</li>
 * <li>{@link #NAME} ({@value #NAME_DIST} blok ötesi): isim etiketi (ad verilmiş mob) çizilmez.</li>
 * </ul>
 * Baskı (controller.lua) 2 ve üstündeyse eşikler yarıya iner. Oyuncular bu kurala girmez (PvP bilgisi).
 */
public final class MobLodPolicy {
    private MobLodPolicy() {}

    public static final int DETAIL = 1, NAME = 2;
    public static final double DETAIL_DIST = 32.0, NAME_DIST = 48.0;
    private static final double DETAIL_SQ = DETAIL_DIST * DETAIL_DIST, NAME_SQ = NAME_DIST * NAME_DIST;

    /** Kameraya uzaklığın karesi ve baskıya göre kesilecek parçalar (bit maskesi). */
    public static int cuts(double distSq, int pressure) {
        double k = pressure >= 2 ? 0.25 : 1.0;  // eşik yarı = kare 1/4
        int c = 0;
        if (distSq > DETAIL_SQ * k) c |= DETAIL;
        if (distSq > NAME_SQ * k) c |= NAME;
        return c;
    }
}
