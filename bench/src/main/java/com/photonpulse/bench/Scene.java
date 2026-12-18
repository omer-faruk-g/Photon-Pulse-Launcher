package com.photonpulse.bench;

/**
 * Sabit kamera yolu (Minecraft'tan bağımsız, birim testli). Konum ve açı kareye değil geçen süreye bağlıdır: hızlı ve
 * yavaş makine aynı yolu aynı sürede gider, yalnızca kare sayısı farklıdır. Açılar Minecraft kuralıyla: yaw 0 = +Z
 * (güney), -90 = +X (doğu); pitch pozitif = aşağı bakış.
 */
public final class Scene {
    private Scene() {}

    /** Dünya: her koşuda silinip bu seed ile yeniden kurulur (normal ön ayar). */
    public static final String WORLD = "pplbench";
    public static final long SEED = 20261216L;
    /** Kamera yüksekliği: bu seed'de başlangıç çevresindeki arazinin üstünde, uzak dağlar görüşte. */
    public static final double Y = 140.0;
    public static final double CX = 0.5, CZ = 0.5;
    public static final double ORBIT_R = 48.0, ORBIT_DEG_PER_S = 18.0, FLY_BLOCKS_PER_S = 10.0;

    public static final String[] NAMES = {"sabit", "yorunge", "duz_ucus"};
    public static final double[] SECONDS = {15.0, 20.0, 25.0};

    public static double totalSeconds() {
        double s = 0;
        for (double d : SECONDS) s += d;
        return s;
    }

    /** t saniyedeki bölüm; t toplamı aşınca NAMES.length. */
    public static int segment(double t) {
        double start = 0;
        for (int i = 0; i < SECONDS.length; i++) {
            if (t < start + SECONDS[i]) return i;
            start += SECONDS[i];
        }
        return SECONDS.length;
    }

    public static double segmentStart(int seg) {
        double s = 0;
        for (int i = 0; i < seg; i++) s += SECONDS[i];
        return s;
    }

    /** {x, y, z, yaw, pitch}. Bekleme ve ısınmada (t < 0) başlangıç duruşu. */
    public static double[] pose(double t) {
        if (t < 0) t = 0;
        int seg = Math.min(segment(t), SECONDS.length - 1);
        double u = t - segmentStart(seg);
        switch (seg) {
            case 0:
                return new double[] {CX, Y, CZ, 45.0, 20.0};
            case 1: {
                double a = Math.toRadians(ORBIT_DEG_PER_S * u);
                double x = CX + ORBIT_R * Math.cos(a), z = CZ + ORBIT_R * Math.sin(a);
                return new double[] {x, Y, z, yawTowards(CX - x, CZ - z), 25.0};
            }
            default:
                return new double[] {CX + FLY_BLOCKS_PER_S * Math.min(u, SECONDS[2]), Y, CZ, -90.0, 15.0};
        }
    }

    /** (dx, dz) yönüne bakan yaw (derece, -180..180). */
    public static double yawTowards(double dx, double dz) {
        return Math.toDegrees(Math.atan2(-dx, dz));
    }
}
