package lfake;

import java.util.ArrayList;
import java.util.List;

/** LiteTest: Legacy (1.8.9) sahte istemcisi; resmi adlar ("ave", "S"...) test eşleyicisiyle bu adlara çevrilir. */
public final class LegacyMc {
    public static final List<String> LOG = new ArrayList<>();
    static LegacyMc instance = new LegacyMc();
    static int fps = 144;
    Font font = new Font();
    Object screen;
    Object player = new Object();
    Opts options = new Opts();

    public static final class Font {
        int drawWithShadow(String s, float x, float y, int color) {
            LOG.add("ciz " + s + " " + (int) x + "," + (int) y);
            return 0;
        }
    }

    public static final class Opts {
        boolean debug;
    }
}
