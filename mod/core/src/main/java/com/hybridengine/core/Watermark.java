package com.hybridengine.core;

/**
 * 7.6 oyun içi PPL filigranı: ekranın sol alt köşesinde çok küçük, yarı saydam "PPL". Kayıtlara ve canlı yayınlara
 * gömülür (launcher'ın tanıtımı, videonun PPL ile çekildiğinin izi). launcher'da HUD Modülleri kartındaki
 * "PPL filigranı" ile kapatılır (hybridengine.properties hud.watermark=false).
 *
 * <p>Yazı Minecraft yazı tipiyle değil, 3x5 noktalı kendi küçük harfleriyle dikdörtgen doldurarak çizilir: yarım
 * boyutta ölçeklenen Minecraft yazısı örneklemede satır/sütun kaybediyordu ("PPL" "FFL" gibi görünüyordu). Bir nokta
 * = bir GUI birimi, her GUI ölçeğinde keskin. Bütün sürümler aynı dikdörtgenleri kendi fill() çağrısıyla çizer:
 * karede 11 dolgu (1 koyu zemin + 10 harf parçası), başka iş yok. Gölge yerine tek zemin: FPS kapısında 20 dolguluk
 * gölgeli sürüm llvmpipe'de ölçülebilir fark verdi.
 */
public final class Watermark {
    private Watermark() {}

    public static final String TEXT = "PPL";
    /** ARGB yazı ve arkasındaki koyu zemin (1.21.6+ alfası 0 olan çizimi atlar; ikisinin alfası da > 0). */
    public static final int COLOR = 0xD0FFFFFF, BACK = 0x50000000;
    /** Köşeden uzaklık (GUI birimi). */
    public static final int MARGIN = 2;
    /** Nokta harflerin boyu (gölge hariç) ve toplam genişliği (P P L, harf arası 1 nokta). */
    public static final int H = 5, W = 11;
    /** {x, y, genişlik, yükseklik} nokta biriminde, çakışmasız (yarı saydam dolgu iki kez karışmasın). */
    static final int[] RECTS = {
        // P
        0, 0, 3, 1,  0, 1, 1, 4,  2, 1, 1, 1,  1, 2, 2, 1,
        // P
        4, 0, 3, 1,  4, 1, 1, 4,  6, 1, 1, 1,  5, 2, 2, 1,
        // L
        8, 0, 1, 4,  8, 4, 3, 1,
    };

    /** Sürümün dolgu çağrısı: GuiGraphics.fill(x1, y1, x2, y2, argb). */
    public interface Fill {
        void fill(int x1, int y1, int x2, int y2, int argb);
    }

    public static boolean enabled(java.util.Properties p) {
        return !"false".equalsIgnoreCase(p.getProperty("hud.watermark", "true").trim());
    }

    public static int x() {
        return MARGIN;
    }

    /** Harflerin sol üst köşesinin y'si (zemin harflerin 1 nokta çevresinde, o da ekranın içinde kalır). */
    public static int y(int guiHeight) {
        return guiHeight - MARGIN - H - 1;
    }

    /** Önce koyu zemin (harflerin 1 nokta çevresi), sonra yazı. */
    public static void draw(Fill f, int guiHeight) {
        int ox = x(), oy = y(guiHeight);
        f.fill(ox - 1, oy - 1, ox + W + 1, oy + H + 1, BACK);
        for (int i = 0; i < RECTS.length; i += 4) {
            int x = ox + RECTS[i], y = oy + RECTS[i + 1];
            f.fill(x, y, x + RECTS[i + 2], y + RECTS[i + 3], COLOR);
        }
    }
}
